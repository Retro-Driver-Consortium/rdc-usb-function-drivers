/*
 * rdcuclwx.c - the host test of the URB adapter's kernel part
 * (src/adapt/rdcuclaw.c) and the WDM host's services (rdcuclwh.c), design
 * record 0031, section 12: both built over the small kernel of
 * tests/host/urbwdm, whose routines are defined here, on one thread, with
 * a fake bus below the adapter that answers each URB and port request as
 * the published USBDI interface describes it and keeps the transfers it
 * is given until the test ends them.
 *
 * What it reads, case by case: the bind's requests and the select's URB;
 * the speed by the bus's answer, by the configuration and by the
 * companions; a pipe's handle taken by its endpoint's address; every
 * submit's URB, its completion in the DPC and never inside the submit or
 * the cancel, no call out with a lock held; the short IN, the stall, the
 * zero-length packet; the cancel of one transfer in each of its races;
 * the drains with ABORT_PIPE sent again; the pipe reset; the select and
 * its refusal for bandwidth; every control form, the refused ones with
 * nothing sent, and the timeout; the device reset's three steps, its gate,
 * a cycle and the failures; the streams' answers; isochronous transfers;
 * the unbind; the WDM host's services; and no memory left at the end.
 *
 * Then the WDM host's executor and deferred thread, and the front end's
 * calls (RdcuClWhCall, RdcuClWhSuspend, RdcuClWhResume; record 0031,
 * section 13), on threads: a thread the host makes is a thread of the
 * build host, but only one runs at a time, and the turn passes only in a
 * wait, to the next in order (below, "Threads"), so each run takes the
 * same course. Read: Attach and Work on the executor; a call run there,
 * after a Work that waits and never beside it, calls in the order made;
 * Suspend and Resume the same way; a call waiting when the detach begins,
 * and one made during it, answered cancelled and not run; calls before a
 * start, after a stop and after an Attach that fails refused; a restart;
 * a thread's end waited for on its object and on its handle; every thread
 * ended.
 *
 * Exit 0 when every check passes. C89; the threads are the build host's
 * (Win32, or POSIX threads elsewhere).
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "wdm.h"
#include "usbdi.h"
#include "usbioctl.h"
#include "rdcuclwh.h"
#include "rdcusjcf.h"
#include "rdcuclau.h"
#ifdef RDCU_CLOCK_TICKS
static ULONG ReadTickLow(void);
#define RDCUCL_TICK_LOW() ReadTickLow()
#include <rdcuclck.h>
#undef RDCUCL_TICK_LOW
#endif
#if defined(RDCU_IOTR_HOST_TEST) || defined(RDCU_IOT_PERF_TEST)
#include "rdcuiotr.h"
#endif
#ifdef RDCU_TEST_UAS
#include "rdcuasif.h"
#include "rdcuasiu.h"
#endif

/* The adapter suite also isolates guards that normally overlap. */
#ifdef RDCU_TEST_AW_INLINE
static const char StreamsQueryPrefix[] = "rdcuclaw: streams extension query ";
static const char *StreamsQueryOutcome;
static unsigned int StreamsQueryLogs;

static BOOLEAN CaptureAdapterLog(const char *text)
{
    if (strncmp(text, StreamsQueryPrefix, sizeof(StreamsQueryPrefix) - 1) == 0) {
        StreamsQueryOutcome = text + sizeof(StreamsQueryPrefix) - 1;
        StreamsQueryLogs++;
    }
    return RdcuClLogLine(text);
}

#define RdcuClLogLine CaptureAdapterLog
#include <rdcuclaw.c>
#undef RdcuClLogLine
#endif

static int Checks;
static int Failures;

#define CHECK(c, what) Check((c) ? 1 : 0, what, __LINE__)

static void Check(int ok, const char *what, int line)
{
    Checks++;
    if (!ok) {
        Failures++;
        printf("FAIL line %d: %s\n", line, what);
    }
}

static void Fatal(const char *what)
{
    printf("FATAL: %s (%d checks, %d failures)\n", what, Checks, Failures);
    exit(1);
}

/* ------------------------------------------------------------------ */
/* The kernel                                                         */
/* ------------------------------------------------------------------ */

static ULONGLONG Now;               /* 100 ns */
static int LocksHeld;
static KIRQL CurrentIrql;

#if defined(RDCU_TEST_AW_INLINE) && RDCU_AW_INLINE_RETIRE
static int TestInterruptsEnabled = 1;

int RdcuAwTestInterruptsEnabled(void)
{
    return TestInterruptsEnabled;
}
#endif

KIRQL KeGetCurrentIrql(void)
{
    return CurrentIrql;
}
#ifdef RDCU_IOT_PERF_TEST
static ULONG PerfLockTakes, PerfTickReads, PerfAtomics;
static ULONG PerfFineOffset, PerfStampStep;
static int PerfInterruptsOff;
static RDCU_IOT_ROUTE *WatchedRoute;
static RDCU_IOT_ROUTE BeforeLock;
static ULONG LockedFirst, LockedUrbs, LockedRetire;
#endif
static int InCompletion;            /* an IRP's completion routine runs */
static int InDpc;                   /* a DPC runs */
static PKDPC DpcHead;
static PKDPC DpcTail;
static long ActiveTimers;

/* Counting the transitions avoids saving addresses of stack wait timers. */
static void TimerDisarm(PKTIMER t)
{
    if (t->Set) {
        --ActiveTimers;
        t->Set = 0;
    }
}

static long Allocs;
static long AllocSeen;
static long AllocFailAt;            /* the allocation, counted from AllocSeen 0, that fails; 0 none */
static int ThreadsMade;
static char LogText[512];
static void (*OnSetEvent)(PKEVENT);
static PKEVENT LastLockedClear;
static void (*OnLetGo)(void);       /* run once, at the next let-go that leaves no lock held */

void KeInitializeSpinLock(KSPIN_LOCK *l)
{
    l->Held = 0;
}

void KeAcquireSpinLock(KSPIN_LOCK *l, KIRQL *irql)
{
    if (l->Held) {
        Fatal("a spin lock taken while held");
    }
    l->Held = 1;
#ifdef RDCU_IOT_PERF_TEST
    if (PerfInterruptsOff) {
        CHECK(0, "perf critical shutdown: interrupts-off note takes no spin lock");
    }
    PerfLockTakes++;
    if (WatchedRoute != NULL && LocksHeld == 0) {
        BeforeLock = *WatchedRoute;
    }
#endif
    LocksHeld++;
    *irql = CurrentIrql;
    CurrentIrql = DISPATCH_LEVEL;
}

void KeReleaseSpinLock(KSPIN_LOCK *l, KIRQL irql)
{
    CurrentIrql = irql;
    if (!l->Held) {
        Fatal("a spin lock let go that is not held");
    }
    l->Held = 0;
    LocksHeld--;
#ifdef RDCU_IOT_PERF_TEST
    if (WatchedRoute != NULL && LocksHeld == 0) {
        LockedFirst += WatchedRoute->First != BeforeLock.First;
        LockedUrbs += WatchedRoute->Urbs - BeforeLock.Urbs;
        LockedRetire += WatchedRoute->QueueSamples - BeforeLock.QueueSamples;
    }
#endif
    if (OnLetGo != NULL && LocksHeld == 0) {
        /* as on another processor, in the gap after a let-go */
        void (*f)(void) = OnLetGo;

        OnLetGo = NULL;
        f();
    }
}

void KeInitializeEvent(PKEVENT e, int type, BOOLEAN state)
{
    e->Kind = 1;
    e->Type = type;
    e->Signalled = state ? 1 : 0;
}

LONG KeSetEvent(PKEVENT e, LONG inc, BOOLEAN wait)
{
    LONG was = e->Signalled;

    (void)inc;
    (void)wait;
#ifdef RDCU_IOT_PERF_TEST
    if (PerfInterruptsOff) {
        CHECK(0, "perf critical shutdown: interrupts-off note signals no event");
    }
#endif
    e->Signalled = 1;
    if (OnSetEvent != NULL) {
        OnSetEvent(e);
    }
    return was;
}

void KeClearEvent(PKEVENT e)
{
    e->Signalled = 0;
    if (LocksHeld != 0) {
        LastLockedClear = e;
    }
}

void KeInitializeDpc(PKDPC d, PKDEFERRED_ROUTINE r, PVOID ctx)
{
    d->Routine = r;
    d->Context = ctx;
    d->Queued = 0;
    d->Next = NULL;
}

BOOLEAN KeInsertQueueDpc(PKDPC d, PVOID a1, PVOID a2)
{
    (void)a1;
    (void)a2;
    if (d->Queued) {
        return FALSE;
    }
    d->Queued = 1;
    d->Next = NULL;
    if (DpcTail != NULL) {
        DpcTail->Next = d;
    } else {
        DpcHead = d;
    }
    DpcTail = d;
    return TRUE;
}

#ifdef RDCU_IOT_PERF_TEST
static int PerfSwitch, PerfNoKey, PerfFailCommit;
static ULONG PerfSwitchOpens, PerfSetCalls, PerfFailedCommits;
static ULONG PerfGiveUpLogs;
static unsigned int PerfGiveUpMatch;
static ULONG PerfSeq, PerfVersion, PerfWrites, PerfRegCalls;
static char PerfLines[71][160];
static ULONG PerfEsp;

ULONG RdcuIoPerfTestEsp(void)
{
    return PerfEsp;
}

void RtlInitUnicodeString(PUNICODE_STRING n, PCWSTR s)
{
    n->Length = (USHORT)(wcslen(s) * sizeof(WCHAR));
    n->MaximumLength = (USHORT)(n->Length + sizeof(WCHAR));
    n->Buffer = (WCHAR *)s;
}

NTSTATUS ZwOpenKey(HANDLE *key, ACCESS_MASK access, OBJECT_ATTRIBUTES *a)
{
    CHECK(CurrentIrql == PASSIVE_LEVEL && LocksHeld == 0,
          "perf registry: open in passive context without a lock");
    CHECK(access == KEY_QUERY_VALUE && a->RootDirectory == NULL &&
          wcscmp(a->ObjectName->Buffer,
          L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\RdcUsb") == 0,
          "perf registry: switch opens the shared key");
    PerfSwitchOpens++;
    *key = (HANDLE)1;
    return STATUS_SUCCESS;
}

NTSTATUS ZwQueryValueKey(HANDLE key, PUNICODE_STRING name, int kind, PVOID data,
                        ULONG room, ULONG *bytes)
{
    PKEY_VALUE_PARTIAL_INFORMATION v = (PKEY_VALUE_PARTIAL_INFORMATION)data;
    *(ULONG *)v->Data = PerfSwitch > 0 ? 1 : 0;
    v->Type = PerfSwitch == 3 ? REG_SZ : PerfSwitch == 2 ? REG_BINARY : REG_DWORD;
    v->DataLength = PerfSwitch == 4 ? 3 : sizeof(ULONG);
    *bytes = 16;
    CHECK(key == (HANDLE)1 && wcscmp(name->Buffer, L"RdcUsbUasPerf") == 0 &&
          kind == KeyValuePartialInformation && room >= *bytes,
          "perf registry: reads the documented DWORD");
    return PerfSwitch < 0 ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS;
}

NTSTATUS ZwCreateKey(HANDLE *key, ACCESS_MASK access, OBJECT_ATTRIBUTES *a,
                     ULONG title, PUNICODE_STRING cls, ULONG options, ULONG *disposition)
{
    (void)title;
    (void)cls;
    (void)options;
    *disposition = 0;
    PerfRegCalls++;
    CHECK(CurrentIrql == PASSIVE_LEVEL && LocksHeld == 0,
          "perf registry: snapshots open keys at PASSIVE_LEVEL");
    if (a->RootDirectory == NULL) {
        CHECK(access == KEY_CREATE_SUB_KEY && key != NULL &&
              wcscmp(a->ObjectName->Buffer,
              L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\RdcUsb") == 0,
              "perf registry: opens shared parent");
        *key = (HANDLE)1;
    } else if (a->RootDirectory == (HANDLE)1) {
        CHECK(access == KEY_CREATE_SUB_KEY && wcscmp(a->ObjectName->Buffer, L"UasPerf") == 0,
              "perf registry: opens common performance key");
        *key = (HANDLE)2;
    } else {
        CHECK(a->RootDirectory == (HANDLE)2 && access == KEY_SET_VALUE &&
              wcscmp(a->ObjectName->Buffer, L"Storage") == 0,
              "perf registry: writes only the storage subkey");
        *key = (HANDLE)3;
    }
    return PerfNoKey ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS;
}

NTSTATUS ZwSetValueKey(HANDLE key, PUNICODE_STRING name, ULONG title, ULONG type,
                       PVOID data, ULONG size)
{
    WCHAR *value = (WCHAR *)data;
    const WCHAR *n = name->Buffer;
    ULONG idx, i, len = size / sizeof(WCHAR);
    int ascii = 1;

    (void)title;
    PerfSetCalls++;
    CHECK(CurrentIrql == PASSIVE_LEVEL && LocksHeld == 0 && key == (HANDLE)3,
          "perf registry: writes only at passive level and to the chosen subkey");
    if (wcscmp(n, L"Version") == 0) {
        CHECK(type == REG_DWORD && size == sizeof(ULONG) && PerfSeq == 0,
              "perf registry: Version is written inside a snapshot");
        PerfVersion = *(ULONG *)data;
    } else if (wcscmp(n, L"Seq") == 0) {
        CHECK(type == REG_DWORD && size == sizeof(ULONG), "perf registry: Seq is a DWORD");
        if (PerfFailCommit && *(ULONG *)data != 0) {
            PerfFailedCommits++;
            return STATUS_UNSUCCESSFUL;
        }
        PerfSeq = *(ULONG *)data;
        if (PerfSeq != 0) {
            PerfWrites++;
        }
    } else {
        idx = (ULONG)(n[4] - L'0') * 10 + (ULONG)(n[5] - L'0');
        CHECK(wcsncmp(n, L"Line", 4) == 0 && wcslen(n) == 6 && idx >= 1 && idx <= sizeof(PerfLines) / sizeof(PerfLines[0]) &&
              PerfSeq == 0 && type == REG_SZ && len != 0 && len <= sizeof(PerfLines[0]) &&
              value[len - 1] == 0, "perf registry: numbered, bounded REG_SZ inside a snapshot");
        if (idx >= 1 && idx <= sizeof(PerfLines) / sizeof(PerfLines[0]) && len != 0 && len <= sizeof(PerfLines[0])) {
            for (i = 0; i + 1 < len; i++) {
                ascii = ascii && value[i] >= 32 && value[i] <= 126;
                PerfLines[idx - 1][i] = (char)value[i];
            }
            PerfLines[idx - 1][i] = 0;
            CHECK(ascii, "perf registry: printable ASCII text");
        }
    }
    return STATUS_SUCCESS;
}

RDCU_IOTICK RdcuIoPerfTestHz(RDCU_IOTICK ticks, RDCU_IOTICK reference,
                            ULONG referenceHz);
void RdcuIoPerfTestReport(void);
int RdcuIoPerfTestHost(int entering);
#endif

#ifdef RDCU_IOTR_HOST_TEST
static PKTIMER HeartbeatTimer;
static PKDPC HeartbeatDpc;
static int HeartbeatCancels, HeartbeatReads;
static int HeartbeatReadLocked, HeartbeatCheckRead;
#endif

#if defined(RDCU_IOTR_HOST_TEST) || defined(RDCU_IOT_PERF_TEST)

BOOLEAN KeRemoveQueueDpc(PKDPC d)
{
    PKDPC *link = &DpcHead, prev = NULL;

    while (*link != NULL && *link != d) {
        prev = *link;
        link = &prev->Next;
    }
    if (*link == NULL) {
        return FALSE;
    }
    *link = d->Next;
    if (DpcTail == d) {
        DpcTail = prev;
    }
    d->Queued = 0;
    return TRUE;
}

LARGE_INTEGER KeQueryPerformanceCounter(LARGE_INTEGER *hz)
{
    LARGE_INTEGER count;

#ifdef RDCU_IOTR_HOST_TEST
    HeartbeatReads++;
    if (HeartbeatCheckRead) {
        HeartbeatReadLocked = LocksHeld != 0;
        HeartbeatCheckRead = 0;
    }
#endif
#ifdef RDCU_IOT_PERF_TEST
    PerfTickReads++;
#endif
    if (hz != NULL) {
        hz->QuadPart = 10000000;
    }
    count.QuadPart = Now;
#ifdef RDCU_IOT_PERF_TEST
    count.QuadPart += PerfFineOffset;
    PerfFineOffset += PerfStampStep;
#endif
    return count;
}

LONG InterlockedExchange(LONG *value, LONG next)
{
    LONG before = *value;

#ifdef RDCU_IOT_PERF_TEST
    PerfAtomics++;
#endif
    *value = next;
    return before;
}

#endif

#ifdef RDCU_CLOCK_TICKS
LONG InterlockedCompareExchange(LONG *value, LONG exchange, LONG comparand)
{
    LONG old = *value;

    if (old == comparand) {
        *value = exchange;
    }
    return old;
}
#endif

LONG InterlockedIncrement(LONG *value)
{
#ifdef RDCU_IOT_PERF_TEST
    PerfAtomics++;
#endif
    return ++*value;
}

LONG InterlockedDecrement(LONG *value)
{
#ifdef RDCU_IOT_PERF_TEST
    PerfAtomics++;
#endif
    return --*value;
}

#ifdef RDCU_IOTR_HOST_TEST
void RdcuTestLogE9(const char *text, ULONG length)
{
    (void)text;
    (void)length;
}

#ifndef RDCU_IOT_PERF_TEST
static void TestHeartbeat(void)
{
    int reads;

    RdcuIoTrStop();
    CHECK(HeartbeatCancels == 0, "heartbeat: stop before start is quiet");
    RdcuIoTrStart();
    CHECK(HeartbeatTimer != NULL && HeartbeatTimer->Set && HeartbeatDpc != NULL,
          "heartbeat: start sets the timer and its DPC");
    if (HeartbeatTimer == NULL || HeartbeatDpc == NULL) {
        return;
    }

    TimerDisarm(HeartbeatTimer);
    HeartbeatCheckRead = 1;
    HeartbeatDpc->Routine(HeartbeatDpc, HeartbeatDpc->Context, NULL, NULL);
    CHECK(HeartbeatTimer->Set && HeartbeatReadLocked,
          "heartbeat: live DPC samples the locked window and re-arms the timer");

    RdcuIoTrStop();
    RdcuIoTrStop();
    CHECK(!HeartbeatTimer->Set && HeartbeatCancels == 1,
          "heartbeat: stop cancels a live timer once");

    reads = HeartbeatReads;
    HeartbeatDpc->Routine(HeartbeatDpc, HeartbeatDpc->Context, NULL, NULL);
    CHECK(HeartbeatReads == reads && !HeartbeatTimer->Set,
          "heartbeat: a DPC delivered after stop does no work and cannot re-arm");

    RdcuIoTrStart();
    TimerDisarm(HeartbeatTimer);
    (void)KeInsertQueueDpc(HeartbeatDpc, NULL, NULL);
    RdcuIoTrStop();
    CHECK(HeartbeatCancels == 2 && !HeartbeatDpc->Queued,
          "heartbeat: stop removes the queued DPC when the timer already expired");
    (void)KeRemoveQueueDpc(HeartbeatDpc);

    RdcuIoTrStart();
    TimerDisarm(HeartbeatTimer);
    OnLetGo = RdcuIoTrStop;
    HeartbeatDpc->Routine(HeartbeatDpc, HeartbeatDpc->Context, NULL, NULL);
    CHECK(HeartbeatCancels == 3 && !HeartbeatTimer->Set,
          "heartbeat: a stop after the DPC's first check still prevents re-arm");
    RdcuIoTrStop();

    RdcuIoTrStart();
    TimerDisarm(HeartbeatTimer);
    OnLetGo = RdcuIoTrStopNote;
    HeartbeatDpc->Routine(HeartbeatDpc, HeartbeatDpc->Context, NULL, NULL);
    CHECK(!HeartbeatTimer->Set,
          "heartbeat: a critical stop note during the DPC prevents re-arm");
    reads = HeartbeatReads;
    HeartbeatDpc->Routine(HeartbeatDpc, HeartbeatDpc->Context, NULL, NULL);
    CHECK(HeartbeatReads == reads && !HeartbeatTimer->Set,
          "heartbeat: a DPC delivered after a critical stop note does no work");
    RdcuIoTrStop();
}
#endif
#endif

void KeInitializeTimerEx(PKTIMER t, int type)
{
    t->Kind = 2;
    t->Type = type;
    t->Signalled = 0;
    t->Set = 0;
    t->Due = 0;
}

/* Timers with a DPC, fired only by FireTimers. */
#define TIMER_DPCS 8
static PKTIMER TimerOf[TIMER_DPCS];
static PKDPC TimerDpc[TIMER_DPCS];

static void TimerNote(PKTIMER t, PKDPC dpc)
{
    int i, free = -1;

    for (i = 0; i < TIMER_DPCS; i++) {
        if (TimerOf[i] == t) {
            TimerDpc[i] = dpc;
            return;
        }
        if (TimerOf[i] == NULL && free < 0) {
            free = i;
        }
    }
    if (free < 0) {
        Fatal("too many timers with a DPC");
    }
    TimerOf[free] = t;
    TimerDpc[free] = dpc;
}

/* A cancelled or fired timer leaves the table, so that a freed one is
   never read. */
static void TimerForget(PKTIMER t)
{
    int i;

    for (i = 0; i < TIMER_DPCS; i++) {
        if (TimerOf[i] == t) {
            TimerOf[i] = NULL;
        }
    }
}

/* The number of set timers with a DPC; with Fire, their DPCs queued as
   at expiry. */
static int FireTimers(int Fire)
{
    int i, n = 0;

    for (i = 0; i < TIMER_DPCS; i++) {
        if (TimerOf[i] != NULL && TimerOf[i]->Set && TimerDpc[i] != NULL) {
            n++;
            if (Fire) {
                TimerDisarm(TimerOf[i]);
                (void)KeInsertQueueDpc(TimerDpc[i], NULL, NULL);
                TimerOf[i] = NULL;
            }
        }
    }
    return n;
}

BOOLEAN KeSetTimer(PKTIMER t, LARGE_INTEGER due, PKDPC dpc)
{
    BOOLEAN was = (BOOLEAN)t->Set;

    if (dpc != NULL) {
        TimerNote(t, dpc);
    }

#ifdef RDCU_IOTR_HOST_TEST
    if (dpc != NULL) {
        HeartbeatTimer = t;
        HeartbeatDpc = dpc;
    }
#else
    (void)dpc;
#endif
    if (!was) {
        ++ActiveTimers;
    }
    t->Set = 1;
    t->Signalled = 0;
    t->Due = due.QuadPart < 0 ? Now + (ULONGLONG)(-due.QuadPart) : (ULONGLONG)due.QuadPart;
    return was;
}

BOOLEAN KeCancelTimer(PKTIMER t)
{
    BOOLEAN was = (BOOLEAN)t->Set;

    TimerForget(t);

#ifdef RDCU_IOTR_HOST_TEST
    HeartbeatCancels++;
#endif
    TimerDisarm(t);
    return was;
}

static int NoTimedWaits, FrozenInterruptClock;
static int FreezeTimers;
static ULONG StalledUs;
static ULONG TimerObjectWaits;
/* A strict model, not an observed kernel: a kernel wait with a Timeout
   that follows one ended by timeout ignores its wake. Waits on a timer
   object do not depend on it (record 0031, section 18). */
static void (*OnPipeReset)(void);
static int TimedWaitLosesWake;
static unsigned LostWakes;
static int ForbidClockReads;
static void RunDpcs(void);

#ifdef RDCU_CLOCK_TICKS
/* A fractional millisecond makes the high word visible in the result. */
#define TEST_TICK_INCREMENT 10001UL
static ULONG InterruptClockReads, TimeIncrementReads;

#if defined(_M_IX86)
static volatile KSYSTEM_TIME TickCount;
volatile ULONG *KeTickCount = &TickCount.LowPart;
#else
void KeQueryTickCount(LARGE_INTEGER *Ticks)
{
    Ticks->QuadPart = Now / TEST_TICK_INCREMENT;
}
#endif

ULONG KeQueryTimeIncrement(void)
{
    TimeIncrementReads++;
    return TEST_TICK_INCREMENT;
}
#endif

static void SetNow(ULONGLONG Time)
{
    Now = Time;
#if defined(RDCU_CLOCK_TICKS) && defined(_M_IX86)
    TickCount.LowPart = (ULONG)(Time / TEST_TICK_INCREMENT);
#endif
}

ULONGLONG KeQueryInterruptTime(void)
{
#ifdef RDCU_CLOCK_TICKS
    InterruptClockReads++;
#endif
#ifdef RDCU_IOT_PERF_TEST
    PerfTickReads++;
#endif
    if (ForbidClockReads) Fatal("an interrupt clock read during VMM reopen");
    return NoTimedWaits || FrozenInterruptClock ? 0 : Now;
}

void KeStallExecutionProcessor(ULONG us)
{
    StalledUs += us;
    SetNow(Now + (ULONGLONG)us * 10);
    if (NoTimedWaits) RunDpcs();
}

/* Each block with a header of the test's: its size, and a mark that a
   second free finds gone. A freed block is given back at once, so a read
   of it is the host's fault (and AddressSanitizer's finding, where it is
   built in). */
typedef struct Blk {
    ULONGLONG Pad;
    ULONG Size;
    ULONG Live;
    ULONGLONG Align;
} BLK;

PVOID ExAllocatePoolWithTag(int type, ULONG n, ULONG tag)
{
    BLK *b;

    (void)type;
    (void)tag;
    if (LocksHeld > 1) {
        Fatal("memory asked with two locks held");
    }
    AllocSeen++;
    if (AllocFailAt != 0 && AllocSeen == AllocFailAt) {
        return NULL;
    }
    b = (BLK *)malloc(sizeof(BLK) + (n != 0 ? n : 1));
    if (b == NULL) {
        Fatal("the host has no memory");
    }
    b->Size = n;
    b->Live = 0x4C495645UL;
    /* not zero: the adapter zeroes what it reads */
    memset(b + 1, 0xA5, n);
    Allocs++;
    return b + 1;
}

void ExFreePool(PVOID p)
{
    BLK *b;

    if (p == NULL) {
        Fatal("ExFreePool(NULL)");
    }
    b = (BLK *)p - 1;
    if (b->Live != 0x4C495645UL) {
        Fatal("a block freed twice, or not the pool's");
    }
    b->Live = 0;
    memset(p, 0xDD, b->Size);
    Allocs--;
    free(b);
}

/* Contiguous memory: a pool block of a page more, its start rounded up to
   a page, the block's address kept just below it; the device address the
   pointer's low 32 bits. */
static long Contig;

PVOID MmAllocateContiguousMemory(ULONG n, PHYSICAL_ADDRESS highest)
{
    UCHAR *raw;
    ULONG_PTR at;

    if (highest.QuadPart != 0xFFFFFFFF) {
        Fatal("contiguous memory asked above 4 GB");
    }
    raw = (UCHAR *)ExAllocatePoolWithTag(NonPagedPool, n + 2 * PAGE_SIZE, 0);
    if (raw == NULL) {
        return NULL;
    }
    at = ((ULONG_PTR)raw + PAGE_SIZE + PAGE_SIZE - 1) & ~(ULONG_PTR)(PAGE_SIZE - 1);
    ((PVOID *)at)[-1] = raw;
    Contig++;
    return (PVOID)at;
}

void MmFreeContiguousMemory(PVOID p)
{
    Contig--;
    ExFreePool(((PVOID *)p)[-1]);
}

PHYSICAL_ADDRESS MmGetPhysicalAddress(PVOID p)
{
    PHYSICAL_ADDRESS a;

    a.LowPart = (ULONG)(ULONG_PTR)p;
    a.HighPart = 0;
    a.QuadPart = (LONGLONG)a.LowPart;
    return a;
}

/* ------------------------------------------------------------------ */
/* Threads                                                            */
/* ------------------------------------------------------------------ */

/* With ThReal 0 (the cases of the adapter and the services) no thread is
   made: PsCreateSystemThread fails, and a call on a thread's object is
   counted as a fault of the whole run. With ThReal 1 (the cases of the
   executor) a thread made is a thread of the build host, but only one
   thread of the test runs at a time, the one that holds the turn; the
   turn passes only inside a wait (Wait, below), to the next thread in
   order, so a run goes the same way at every run and the kernel's fakes
   need no lock of their own. Th[0] is the test's own thread. */

#define TH_MAX      8
#define TH_FREE     0
#define TH_NEW      1
#define TH_LIVE     2
#define TH_DONE     3

#if defined(_WIN32)
__declspec(dllimport) void * __stdcall CreateEventA(void *attr, int manual, int initial, const char *name);
__declspec(dllimport) int __stdcall SetEvent(void *h);
__declspec(dllimport) unsigned long __stdcall WaitForSingleObject(void *h, unsigned long ms);
__declspec(dllimport) void * __stdcall CreateThread(void *attr, size_t stack, unsigned long (__stdcall *start)(void *),
                                                     void *ctx, unsigned long flags, unsigned long *id);
__declspec(dllimport) int __stdcall CloseHandle(void *h);
__declspec(dllimport) void __stdcall ExitThread(unsigned long code);
typedef void *OS_GO;
#else
#include <pthread.h>
#include <semaphore.h>
typedef sem_t OS_GO;
#endif

typedef struct {
    KEVENT Ended;               /* the thread's object, first: a wait reads it as an event */
    int State;
    int Made;                   /* its OS_GO made */
    int Refs;                   /* references to its object */
    int HandleOpen;
    PKSTART_ROUTINE Routine;
    PVOID Context;
    ULONG WaitN;                /* in a wait: its objects and its due time */
    PVOID *WaitO;
    int HasDue;
    int TimedOut;               /* result of the last non-zero Timeout wait */
    ULONGLONG Due;
    OS_GO Go;
} TH;

static TH Th[TH_MAX];
static int ThReal;
static int Wdm98;               /* kernel with the Windows 98 and ME thread objects */
static int Wdm98Raised;         /* WKW120 raises the reported WDM level */
static ULONG VmmVersion = 0x040AUL;

int __stdcall RdcuPlatIsNt(void)
{
    return !Wdm98;
}
int __stdcall RdcuPlatIsVmm(void)
{
    return Wdm98;
}

/* PASSIVE_LEVEL on VMM, no lock held. */
ULONG RdcuTestVmmVersion(void)
{
    CHECK(Wdm98, "VMM version only queried on VMM");
    return VmmVersion;
}

static int ObRefFail;           /* ObReferenceObjectByHandle refuses */
static int ThCur;
static int ThIdle;              /* turns given since the last progress of any thread */

static void OsGoMake(TH *t)
{
    if (t->Made) {
        return;
    }
#if defined(_WIN32)
    t->Go = CreateEventA(NULL, 0, 0, NULL);
    if (t->Go == NULL) {
        Fatal("no event of the host for a thread");
    }
#else
    if (sem_init(&t->Go, 0, 0) != 0) {
        Fatal("no semaphore of the host for a thread");
    }
#endif
    t->Made = 1;
}

static void OsGive(TH *t)
{
#if defined(_WIN32)
    (void)SetEvent(t->Go);
#else
    (void)sem_post(&t->Go);
#endif
}

static void OsTake(TH *t)
{
#if defined(_WIN32)
    (void)WaitForSingleObject(t->Go, 0xFFFFFFFFUL);
#else
    while (sem_wait(&t->Go) != 0) {
    }
#endif
}

/* The threads that may still run: made and not ended. */
static int ThLive(void)
{
    int i;
    int n = 0;

    for (i = 0; i < TH_MAX; i++) {
        if (Th[i].State == TH_NEW || Th[i].State == TH_LIVE) {
            n++;
        }
    }
    return n;
}

/* The turn to the next thread in order that may run; the caller's own
   thread waits for it to come back. */
static void ThPass(int keep)
{
    int me = ThCur;
    KIRQL irql = CurrentIrql;
    int comp = InCompletion, dpc = InDpc;
    int i;
    int n;

    for (i = 1; i <= TH_MAX; i++) {
        n = (me + i) % TH_MAX;
        if (n != me && (Th[n].State == TH_NEW || Th[n].State == TH_LIVE)) {
            CurrentIrql = PASSIVE_LEVEL;
            InCompletion = InDpc = 0;
            ThCur = n;
            OsGive(&Th[n]);
            if (keep) {
                OsTake(&Th[me]);
                CurrentIrql = irql;
                InCompletion = comp;
                InDpc = dpc;
            }
            return;
        }
    }
    if (!keep) {
        Fatal("a thread ended with no other to run");
    }
}

static void ThRun(TH *t)
{
    OsTake(t);
    t->State = TH_LIVE;
    ThIdle = 0;
    t->Routine(t->Context);
    /* a system thread ends in PsTerminateSystemThread, never by returning */
    if (t->State != TH_DONE) {
        Fatal("a thread's routine returned");
    }
}

#if defined(_WIN32)
static unsigned long __stdcall OsStart(void *p)
{
    ThRun((TH *)p);
    return 0;
}
#else
static void *OsStart(void *p)
{
    ThRun((TH *)p);
    return NULL;
}
#endif

static void ThInit(void)
{
    Th[0].State = TH_LIVE;
    OsGoMake(&Th[0]);
    ThCur = 0;
}

/* Every thread made has ended and its object and handle are let go. */
static int ThAllGone(void)
{
    int i;

    for (i = 1; i < TH_MAX; i++) {
        if (Th[i].State == TH_NEW || Th[i].State == TH_LIVE || Th[i].Refs != 0 || Th[i].HandleOpen) {
            return 0;
        }
    }
    return 1;
}

NTSTATUS ZwWaitForSingleObject(HANDLE h, BOOLEAN alertable, LARGE_INTEGER *timeout);

NTSTATUS ObReferenceObjectByHandle(HANDLE h, ULONG access, PVOID type, int mode, PVOID *obj, PVOID info)
{
    TH *t = (TH *)h;

    (void)access;
    (void)type;
    (void)mode;
    (void)info;
    *obj = NULL;
    if (!ThReal) {
        /* never reached: no thread is made here; the whole run checks it */
        ThreadsMade = -1000;
        return STATUS_UNSUCCESSFUL;
    }
    if (t < &Th[1] || t >= &Th[TH_MAX] || !t->HandleOpen) {
        Fatal("ObReferenceObjectByHandle: not a thread's open handle");
    }
    if (ObRefFail) {
        /* the host keeps the handle and waits on it */
        return STATUS_UNSUCCESSFUL;
    }
    t->Refs++;
    *obj = t;
    return STATUS_SUCCESS;
}

void ObDereferenceObject(PVOID obj)
{
    TH *t = (TH *)obj;

    if (!ThReal) {
        ThreadsMade = -1000;
        return;
    }
    if (t < &Th[1] || t >= &Th[TH_MAX] || t->Refs <= 0) {
        Fatal("ObDereferenceObject: not a referenced thread");
    }
    t->Refs--;
}

void IoInitializeIrp(PIRP irp, USHORT size, CCHAR stack)
{
    if (stack < 1 || stack >= URBWDM_STACK || size < sizeof(IRP)) {
        Fatal("IoInitializeIrp: a size or stack the test does not have");
    }
    memset(irp, 0, sizeof(IRP));
    irp->Size = size;
    irp->Cur = stack;
    irp->Magic = 0x1122;
}

/* ThreadFailAt: the thread to make, counted from ThreadsMade 0, that is
   refused when ThReal is 1; 0 none. */
static int ThreadFailAt;

NTSTATUS PsCreateSystemThread(HANDLE *h, ULONG access, PVOID attr, HANDLE process, PVOID client,
                              PKSTART_ROUTINE routine, PVOID ctx)
{
    TH *t = NULL;
    int i;

    (void)access;
    (void)attr;
    (void)process;
    (void)client;
    *h = NULL;
    ThreadsMade++;
    if (!ThReal || (ThreadFailAt != 0 && ThreadsMade == ThreadFailAt)) {
        /* the cases with no thread: a thread refused */
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    if (LocksHeld != 0) {
        Fatal("a thread made with a lock held");
    }
    for (i = 1; i < TH_MAX && t == NULL; i++) {
        if (Th[i].State == TH_FREE ||
            (Th[i].State == TH_DONE && Th[i].Refs == 0 && !Th[i].HandleOpen)) {
            t = &Th[i];
        }
    }
    if (t == NULL) {
        Fatal("more threads than the test keeps");
    }
    OsGoMake(t);
    KeInitializeEvent(&t->Ended, NotificationEvent, FALSE);
    t->State = TH_NEW;
    ThIdle = 0;     /* This thread has not taken its turn in the idle sweep. */
    t->Refs = 0;
    t->HandleOpen = 1;
    t->Routine = routine;
    t->Context = ctx;
    t->WaitN = 0;
    t->HasDue = 0;
    t->TimedOut = 0;
    {
#if defined(_WIN32)
        unsigned long id;
        void *oh = CreateThread(NULL, 0, OsStart, t, 0, &id);

        if (oh == NULL) {
            Fatal("no thread of the host");
        }
        (void)CloseHandle(oh);
#else
        pthread_t pt;

        if (pthread_create(&pt, NULL, OsStart, t) != 0) {
            Fatal("no thread of the host");
        }
        (void)pthread_detach(pt);
#endif
    }
    *h = (HANDLE)t;
    return STATUS_SUCCESS;
}

/* The thread's end: its object signalled, the turn to the next thread,
   the host's thread ended. */
NTSTATUS PsTerminateSystemThread(NTSTATUS s)
{
    TH *t = &Th[ThCur];

    if (!ThReal || ThCur == 0) {
        /* never reached with no thread made, nor on the test's own */
        ThreadsMade = -1000;
        return s;
    }
    if (LocksHeld != 0) {
        Fatal("a thread ended with a lock held");
    }
    t->State = TH_DONE;
    t->WaitN = 0;
    t->HasDue = 0;
    if (!Wdm98) {
        (void)KeSetEvent(&t->Ended, 0, FALSE);
    }
    ThIdle = 0;
    ThPass(0);
#if defined(_WIN32)
    ExitThread(0);
#else
    pthread_exit(NULL);
#endif
    return s;
}

NTSTATUS ZwClose(HANDLE h)
{
    TH *t = (TH *)h;

#ifdef RDCU_IOT_PERF_TEST
    if (h == (HANDLE)1 || h == (HANDLE)2 || h == (HANDLE)3) {
        return STATUS_SUCCESS;
    }
#endif
    if (ThReal && t >= &Th[1] && t < &Th[TH_MAX]) {
        if (!t->HandleOpen) {
            Fatal("ZwClose: a thread's handle closed twice");
        }
        t->HandleOpen = 0;
    }
    return STATUS_SUCCESS;
}

static unsigned BorrowLogs;
static unsigned BorrowLogMatch;

ULONG DbgPrint(const char *format, ...)
{
    static const char borrowed[] = "rdcuclwh: relief serving (turn 1)";
    va_list ap;
    const char *p;

#ifdef RDCU_IOT_PERF_TEST
    static const char giveUp[] = "uasperf: giving up shutdown snapshots\n";
#endif

    va_start(ap, format);
    if (strlen(format) < 8) {
        vsprintf(LogText, format, ap);
        if (strcmp(format, "%s") == 0) {
            for (p = LogText; *p != 0; p++) {
                if (*p == borrowed[BorrowLogMatch]) {
                    if (++BorrowLogMatch == sizeof(borrowed) - 1) {
                        BorrowLogs++;
                        BorrowLogMatch = 0;
                    }
                } else {
                    BorrowLogMatch = *p == borrowed[0] ? 1 : 0;
                }
            }
        }
#ifdef RDCU_IOT_PERF_TEST
        if (strcmp(format, "%s") == 0) {
            /* The log drain may split this line across two chunks. */
            for (p = LogText; *p != 0; p++) {
                if (*p == giveUp[PerfGiveUpMatch]) {
                    if (++PerfGiveUpMatch == sizeof(giveUp) - 1) {
                        PerfGiveUpLogs++;
                        PerfGiveUpMatch = 0;
                    }
                } else {
                    PerfGiveUpMatch = *p == giveUp[0] ? 1 : 0;
                }
            }
        }
#endif
    }
    va_end(ap);
    return 0;
}

/* The completion of an IRP by the driver below: the next location up runs
   its routine. */
static void Complete(PIRP irp, NTSTATUS nt)
{
    PIO_STACK_LOCATION loc;

    if (LocksHeld != 0) {
        Fatal("an IRP completed into the adapter with a lock held");
    }
    irp->IoStatus.Status = nt;
    loc = &irp->Stack[irp->Cur];
    irp->Cur++;
    if (loc->Routine != NULL) {
#ifdef RDCU_TEST_AW_INLINE
        PIO_COMPLETION_ROUTINE routine = loc->Routine;
        NTSTATUS result;
#endif

        InCompletion++;
#ifdef RDCU_TEST_AW_INLINE
        result = routine(NULL, irp, loc->Context);
        if (routine == AwSlotDone) {
            CHECK(result == STATUS_MORE_PROCESSING_REQUIRED,
                  "slot completion: leaves the IRP with the adapter");
        }
#else
        (void)loc->Routine(NULL, irp, loc->Context);
#endif
        InCompletion--;
    }
}

/* The image's holding device (record 0031, section 14, item 4): made and
   deleted at PASSIVE_LEVEL only (no lock held, not in a completion or a
   DPC), on the driver object the test gave, one device of one name at a
   time, as the I/O manager refuses a second of the same name. */
static int BusDescs(void);
static DEVICE_OBJECT HoldDevice;
static int HoldLive;               /* the device made and not deleted */
static int HoldMade;                /* devices made, in the whole run */
static int HoldDeleted;
static int HoldFail;                /* IoCreateDevice refuses this many more times */
static int HoldDescsAtMake;         /* descriptor requests the bus had seen when the device was made */
static PDRIVER_OBJECT HoldDriver;
static WCHAR HoldName[64];
static ULONG HoldNameLength;
static ULONG HoldType;
static ULONG HoldExtension;

NTSTATUS IoCreateDevice(PDRIVER_OBJECT driver, ULONG extension, PUNICODE_STRING name, ULONG type,
                        ULONG characteristics, BOOLEAN exclusive, PDEVICE_OBJECT *device)
{
    ULONG i;

    (void)characteristics;
    (void)exclusive;
    if (LocksHeld != 0 || InCompletion != 0 || InDpc != 0) {
        Fatal("IoCreateDevice above PASSIVE_LEVEL");
    }
    if (driver == NULL || name == NULL || name->Buffer == NULL || device == NULL) {
        Fatal("IoCreateDevice with no driver object, name or answer");
    }
    if (HoldFail > 0) {
        HoldFail--;
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    if (HoldLive) {
        return STATUS_OBJECT_NAME_COLLISION;
    }
    HoldDriver = driver;
    HoldNameLength = name->Length / (ULONG)sizeof(WCHAR);
    for (i = 0; i < HoldNameLength && i < 63; i++) {
        HoldName[i] = name->Buffer[i];
    }
    HoldName[i] = 0;
    HoldType = type;
    HoldExtension = extension;
    HoldDescsAtMake = BusDescs();
    HoldLive = 1;
    HoldMade++;
    *device = &HoldDevice;
    return STATUS_SUCCESS;
}

void IoDeleteDevice(PDEVICE_OBJECT device)
{
    if (LocksHeld != 0 || InCompletion != 0 || InDpc != 0) {
        Fatal("IoDeleteDevice above PASSIVE_LEVEL");
    }
    if (device != &HoldDevice || !HoldLive) {
        Fatal("IoDeleteDevice of a device not made");
    }
    HoldLive = 0;
    HoldDeleted++;
}
static ULONG IrpsCalled;                /* every IoCallDriver, for the host with no lower device */

NTSTATUS IofCallDriver(PDEVICE_OBJECT d, PIRP irp)
{
    IrpsCalled++;
    if (LocksHeld != 0) {
        Fatal("IoCallDriver with a lock held");
    }
    if (irp->Magic != 0x1122) {
        Fatal("an IRP sent that IoInitializeIrp did not make ready");
    }
    irp->Cur--;
    return d->Dispatch(d, irp);
}

static PKEVENT WatchEvent;
static int WatchProbe, WatchSignals;
static ULONGLONG WatchBound;

static int Pump(void);
static int Signalled(PVOID o, int take);

enum BorrowMode {
    BORROW_WAKE, BORROW_WATCHDOG, BORROW_STOP, BORROW_CALL, BORROW_TIMER,
    BORROW_STOP_DEFERRED, BORROW_RETRY, BORROW_STOP_CALL,
    BORROW_SERVING, BORROW_WATCHDOG_WAKE, BORROW_TRANSFER,
    BORROW_REENTER_EXEC, BORROW_REENTER_RELIEF, BORROW_STOP_READY, BORROW_STOP_SELECTED,
    BORROW_HANDBACK
};

static struct {
    RDCUCL_HOST *Host;
    RDCUCL_EVENT Done;
    RDCUCL_EVENT TransferDone;
    PKEVENT TurnFree;
    PKEVENT ReliefEnd;
    PKEVENT DeferredEnd;
    PVOID ExecWake;
    PVOID Cancel;
    int ReliefTimers;
    int TransferEnded;
    int Exec;
    int Armed;
    enum BorrowMode Mode;
    int Entered;
    int Returned;
    int Served;
    int InWork;
    int WorkThread;
    int DeferredThread;
    int DeferredHeld;
    int DeferredRelease;
    int DefJoinSeen;
    int Handback;
    int StopReleases;
    int TransferSelected;
    int Reentered;
    int Works;
    ULONG Elapsed;
    ULONG WaitResult;
    ULONG SleepResult;
    RDCUCL_STATUS CallResult;
} Borrow;

/* The simulated current thread, including code nested in its waits. */
static int NullCurrentThread;

PVOID KeGetCurrentThread(void)
{
    return NullCurrentThread ? NULL : &Th[ThCur];
}

/* PASSIVE_LEVEL on the relief thread, no lock held. */
static void BorrowCall(RDCUCL_INST *inst, PVOID ctx)
{
    (void)inst;
    (void)ctx;
    CHECK(ThCur != Borrow.Exec, "borrow: relief answers the nested call");
    if (Borrow.Mode == BORROW_CALL) {
        CHECK(LogText[0] == 0, "borrow: relief runs the turn before draining the log");
    }
    CHECK(Borrow.TurnFree != NULL && !Signalled(Borrow.TurnFree, 0),
          "borrow: call runs with the turn held");
    Borrow.Served = ThCur;
}

static void XLetRun(ULONG ms);

static void ReenteredCall(RDCUCL_INST *inst, PVOID ctx)
{
    (void)inst;
    (void)ctx;
    CHECK(0, "borrow: same-owner callback must not be admitted");
}

/* The stop thread can run as soon as the admission lock is released. */
static void BorrowStopRelease(void)
{
    ++Borrow.StopReleases;
    CHECK(Signalled(Borrow.Cancel, 0), "borrow: Cancel published with detach admission");
    if (Borrow.Mode == BORROW_STOP_READY) {
        RdcuClEventSet(Borrow.Host, &Borrow.TransferDone);
    }
    ThPass(1);
}

/* Preempt relief after its watchdog check, but before admission.
   Let the idle wait return and park the executor before it takes Work. */
static void BorrowHandback(void)
{
    int switches;

    if (Borrow.Handback == 0 && ThCur != Borrow.Exec) {
        Borrow.Handback = 1;
        RdcuClEventSet(Borrow.Host, &Borrow.Done);
        OnLetGo = BorrowHandback;
        for (switches = 0; Borrow.Handback != 2 && switches < 128; ++switches) {
            ThPass(1);
        }
        CHECK(Borrow.Handback == 2, "borrow: executor left its idle wait before relief admission");
    } else if (Borrow.Handback == 1 && ThCur == Borrow.Exec && Borrow.Returned) {
        Borrow.Handback = 2;
        ThPass(1);
    } else {
        OnLetGo = BorrowHandback;
    }
}

/* PASSIVE_LEVEL, no lock held. The kernel runs the nested request on
   the waiting executor, keeping its original wait on the stack. */
static void BorrowRequest(void)
{
    ULONG since = RdcuClClockMs();

    Borrow.Armed = 0;
    Borrow.Returned = 0;
    if (++Borrow.Entered == 2) {
        RdcuClEventReset(Borrow.Host, &Borrow.Done);
    }
    CHECK(KeGetCurrentThread() == &Th[Borrow.Exec], "borrow: nested request on the executor");
    if (Borrow.Mode == BORROW_CALL ||
        (Borrow.Mode == BORROW_STOP_CALL && Borrow.Entered == 2)) {
        if (Borrow.Mode == BORROW_CALL) {
            LogText[0] = 0;
            CHECK(RdcuClLogLine("borrow: a line waiting for the relief"),
                  "borrow: line queued before relief runs");
        }
        Borrow.CallResult = RdcuClWhCall(Borrow.Host, BorrowCall, NULL);
        if (Borrow.Mode == BORROW_CALL) {
            CHECK(BorrowLogs == 1, "borrow: relief delivers the log before handback");
        }
    } else {
        if (Borrow.Mode == BORROW_TIMER) {
            RdcuClTimerAt(Borrow.Host, 0);
        } else if (Borrow.Mode != BORROW_WATCHDOG && Borrow.Mode != BORROW_WATCHDOG_WAKE) {
            RdcuClWakeWork(Borrow.Host);
        }
        if (Borrow.Mode == BORROW_HANDBACK) {
            OnLetGo = BorrowHandback;
        }
        Borrow.WaitResult = RdcuClEventWait(Borrow.Host, &Borrow.Done, 1200);
    }
    Borrow.Elapsed = RdcuClClockMs() - since;
    Borrow.Returned = 1;
}


/* The earliest time a thread in a wait waits for: its due time, or a
   timer among its objects that is set. 0 when none. */
static int ThEarliest(ULONGLONG *at)
{
    int i;
    ULONG k;
    int found = 0;
    PKTIMER tm;

    for (i = 0; i < TH_MAX; i++) {
        if (Th[i].State != TH_LIVE || Th[i].WaitN == 0) {
            continue;
        }
        if (Th[i].HasDue && (!found || Th[i].Due < *at)) {
            *at = Th[i].Due;
            found = 1;
        }
        for (k = 0; k < Th[i].WaitN; k++) {
            tm = (PKTIMER)Th[i].WaitO[k];
            if (!FreezeTimers && tm->Kind == 2 && tm->Set && (!found || tm->Due < *at)) {
                *at = tm->Due;
                found = 1;
            }
        }
    }
    return found;
}

/* A wait: what is queued runs until the object is signalled; when nothing
   is left, the time passes to the timeout, or the wait could never end.
   With threads (ThReal), the turn goes round the threads first, and the
   time passes only when each has found nothing to do, to the earliest
   time one of them waits for. */
static NTSTATUS Wait(ULONG n, PVOID *o, LARGE_INTEGER *timeout)
{
    ULONGLONG deadline = 0;
    ULONGLONG at = 0;
    ULONG i;
    int lost = 0;
    int timed = 0;
    TH *me = &Th[ThCur];

    if (LocksHeld != 0) {
        Fatal("a wait with a lock held");
    }
    if (timeout != NULL) {
        if (timeout->QuadPart > 0) {
            Fatal("an absolute due time");
        }
        if (timeout->QuadPart == 0) {
            /* a zero time only looks: nothing run, no time passing */
            for (i = 0; i < n; i++) {
                if (Signalled(o[i], 1)) {
                    return STATUS_WAIT_0 + (NTSTATUS)i;
                }
            }
            return STATUS_TIMEOUT;
        }
        if (NoTimedWaits) Fatal("a timed kernel wait during VMM removal");
        timed = 1;
        lost = TimedWaitLosesWake && me->TimedOut;
        deadline = Now + (ULONGLONG)(-timeout->QuadPart);
    }
    for (i = 0; i < n; i++) {
        if (((PKTIMER)o[i])->Kind == 2) {
            ++TimerObjectWaits;
            lost = timed = 0;
            break;
        }
    }
    if (WatchProbe && n == 3 && ((PKEVENT)o[1])->Kind == 1 &&
        ((PKTIMER)o[2])->Kind == 2 && ((PKTIMER)o[2])->Due - Now > 1000000UL) {
        WatchEvent = (PKEVENT)o[1];
        WatchBound = ((PKTIMER)o[2])->Due - Now;
    }
    if (Borrow.InWork && ThCur == Borrow.WorkThread) {
        CHECK(timeout != NULL || i < n, "borrow: a turn uses only bounded waits");
    }
    if (Borrow.InWork && ThCur == Borrow.WorkThread && !Borrow.Reentered &&
        (Borrow.Mode == BORROW_REENTER_EXEC || Borrow.Mode == BORROW_REENTER_RELIEF)) {
        Borrow.Reentered = 1;
        RdcuClWakeWork(Borrow.Host);
        Borrow.CallResult = RdcuClWhCall(Borrow.Host, ReenteredCall, NULL);
    }
    if (Borrow.DeferredHeld && ThCur == Borrow.DeferredThread) {
        CHECK(0, "borrow: Deferred never waits");
    }
    if (Borrow.Mode == BORROW_STOP_DEFERRED && Borrow.DeferredHeld &&
        ThCur == Borrow.Exec && n == 1 && timeout == NULL &&
        Borrow.ReliefEnd != NULL && Th[Borrow.Served].State == TH_DONE &&
        !Signalled(o[0], 0)) {
        /* The executor has reached the deferred thread's end fence. */
        Borrow.DefJoinSeen = 1;
        Borrow.DeferredRelease = 1;
    }
    if (Borrow.Served && ThCur == Borrow.Served && n >= 2) {
        CHECK(o[1] != Borrow.ExecWake, "borrow: relief leaves the executor wake alone");
    }
    if (Borrow.Cancel != NULL && ThCur != Borrow.Exec && n == 3 && o[0] == Borrow.Cancel) {
        Borrow.ReliefTimers++;
    }
    if (Borrow.Armed && ThCur == Borrow.Exec && n >= 2) {
        if (Borrow.Mode == BORROW_TRANSFER) {
            CHECK(o[1] == &Borrow.TransferDone, "borrow: nested request enters during transfer wait");
        } else if (Borrow.Entered == 0) {
            CHECK(Borrow.TurnFree != NULL && Signalled(Borrow.TurnFree, 0),
                  "borrow: executor enters its idle wait with no turn");
            Borrow.Cancel = o[0];
            Borrow.ExecWake = o[1];
        } else if (Borrow.Mode == BORROW_RETRY) {
            CHECK(n == 2 && o[1] != Borrow.ExecWake,
                  "borrow: second request enters during an untimed token wait");
        }
        BorrowRequest();
    }
    for (;;) {
        for (i = 0; i < n; i++) {
            if (Signalled(o[i], 1)) {
                me->WaitN = 0;
                me->HasDue = 0;
                ThIdle = 0;
                if (lost) {
                    ++LostWakes;
                    Fatal("lost-wake model of a timed kernel wait: an object should have ended the wait");
                }
                if (timed) me->TimedOut = 0;
                if (Borrow.Mode == BORROW_STOP_SELECTED && ThCur == Borrow.Served &&
                    o[i] == &Borrow.TransferDone) {
                    /* The dispatcher selected the transfer just before Stop.
                       The relief thread resumes from the wait after detach begins. */
                    Borrow.TransferSelected = 1;
                    while (Borrow.StopReleases == 0) {
                        ThPass(1);
                    }
                }
                return STATUS_WAIT_0 + (NTSTATUS)i;
            }
        }
        if (Pump()) {
            ThIdle = 0;
            continue;
        }
        if (ThReal && ThLive() > 1) {
            if (timeout != NULL && Now >= deadline) {
                me->WaitN = 0;
                me->HasDue = 0;
                if (lost) {
                    ++LostWakes;
                    Fatal("lost-wake model of a timed kernel wait: the timeout should have ended the wait");
                }
                if (timed) me->TimedOut = 1;
                return STATUS_TIMEOUT;
            }
            me->WaitN = n;
            me->WaitO = o;
            me->HasDue = timeout != NULL;
            me->Due = deadline;
            if (ThIdle < ThLive()) {
                ThIdle++;
                ThPass(1);
                continue;
            }
            if (!ThEarliest(&at)) {
                Fatal("a wait that never ends: every thread waits with no time");
            }
            if (at > Now) {
                SetNow(at);
            }
            ThIdle = 0;
            if (Now > (ULONGLONG)3600 * 10000000UL) {
                Fatal("a wait still going after an hour");
            }
            continue;
        }
        at = timeout != NULL ? deadline : ~(ULONGLONG)0;
        for (i = 0; i < n; i++) {
            PKTIMER tm = (PKTIMER)o[i];

            if (!FreezeTimers && tm->Kind == 2 && tm->Set && tm->Due < at) {
                at = tm->Due;
            }
        }
        if (at == ~(ULONGLONG)0) {
            Fatal("a wait that never ends");
        }
        SetNow(at > Now ? at : Now);
        if (Now > (ULONGLONG)3600 * 10000000UL) {
            Fatal("a wait still going after an hour");
        }
        /* On this turn only the wait's deadline or its timer can pass. */
        if (timeout != NULL && Now >= deadline) {
            for (i = 0; i < n; i++) {
                if (Signalled(o[i], 1)) {
                    if (lost) {
                        ++LostWakes;
                        Fatal("lost-wake model of a timed kernel wait: an object should have ended the wait");
                    }
                    if (timed) me->TimedOut = 0;
                    return STATUS_WAIT_0 + (NTSTATUS)i;
                }
            }
            if (lost) {
                ++LostWakes;
                Fatal("lost-wake model of a timed kernel wait: the timeout should have ended the wait");
            }
            if (timed) me->TimedOut = 1;
            return STATUS_TIMEOUT;
        }
    }
}

static RDCUCL_HOST *SwitchWaitHost;
static int SwitchWaitThread;
static int EarlySinglePoll;
static int EarlyPoll;
static KEVENT SwitchedWaits;
static const char *LostRetry;

static void SwitchWaits(const char *failure)
{
    RdcuClWhUseStallWaits(SwitchWaitHost);
    SwitchWaitHost = NULL;
    NoTimedWaits = FreezeTimers = 1;
    LostRetry = failure;
    (void)KeSetEvent(&SwitchedWaits, IO_NO_INCREMENT, FALSE);
}

static int EarlyEventWait;     /* return early once on the test thread */
static int EarlyMultipleWait;  /* return early once on a timer wait by the test thread */
static int EarlyDeferredWait;  /* return early once before the deferred timer is due */

NTSTATUS KeWaitForSingleObject(PVOID o, int reason, int mode, BOOLEAN alertable, LARGE_INTEGER *timeout)
{
    (void)reason;
    (void)mode;
    (void)alertable;
    if (SwitchWaitHost != NULL && SwitchWaitThread == 0 && ThCur == 0 &&
        timeout == NULL && ((PKEVENT)o)->Kind == 1 && !Signalled(o, 0)) {
        SwitchWaits("early call wait: the retry needs no timer during removal");
        return STATUS_UNSUCCESSFUL;
    }
    if (EarlyEventWait && ThCur == 0 && timeout == NULL &&
        ((PKEVENT)o)->Kind == 1 && !Signalled(o, 0)) {
        EarlyEventWait = 0;
        return STATUS_TIMEOUT;
    }
    if (EarlySinglePoll && timeout != NULL && timeout->QuadPart == 0) {
        EarlySinglePoll = 0;
        return STATUS_UNSUCCESSFUL;
    }
    return Wait(1, &o, timeout);
}

NTSTATUS KeWaitForMultipleObjects(ULONG n, PVOID *o, int type, int reason, int mode, BOOLEAN alertable,
                                  LARGE_INTEGER *timeout, PVOID blocks)
{
    (void)reason;
    (void)mode;
    (void)alertable;
    (void)blocks;
    if (type != WaitAny || n > 3) {
        Fatal("a wait form the test does not have");
    }
    if (EarlyPoll && timeout != NULL && timeout->QuadPart == 0) {
        EarlyPoll = 0;
        return STATUS_UNSUCCESSFUL;
    }
    if (SwitchWaitHost != NULL && SwitchWaitThread != 0 && ThCur == SwitchWaitThread &&
        timeout == NULL && n == 3 && ((PKTIMER)o[2])->Kind == 2 &&
        !Signalled(o[0], 0) && !Signalled(o[1], 0)) {
        SwitchWaits("early idle wait: the retry needs no timer during removal");
        return STATUS_UNSUCCESSFUL;
    }
    if (timeout == NULL && ((PKTIMER)o[n - 1])->Kind == 2 &&
        !Signalled(o[n - 1], 0)) {
        if (EarlyMultipleWait && ThCur == 0 && n == 3) {
            EarlyMultipleWait = 0;
            return STATUS_UNSUCCESSFUL;
        }
        if (EarlyDeferredWait && ThCur != 0 && n == 2 && !Signalled(o[0], 0)) {
            EarlyDeferredWait = 0;
            return STATUS_TIMEOUT;
        }
    }
    return Wait(n, o, timeout);
}

/* The wait on a thread's handle, where its object could not be
   referenced. */
NTSTATUS ZwWaitForSingleObject(HANDLE h, BOOLEAN alertable, LARGE_INTEGER *timeout)
{
    TH *t = (TH *)h;
    PVOID o = h;

    (void)alertable;
    if (!ThReal) {
        ThreadsMade = -1000;
        return STATUS_SUCCESS;
    }
    if (t < &Th[1] || t >= &Th[TH_MAX] || !t->HandleOpen) {
        Fatal("ZwWaitForSingleObject: not a thread's open handle");
    }
    return Wait(1, &o, timeout);
}

/* The WDM version the system answers (record 0031, section 14; question
   930): 1.20 and below on XP or with WKW120 enabled; 1.00 alone on
   Windows 98 and ME without WKW120 (record 0013, section 7.1). With
   Wdm98 set, a thread's object is
   never signalled at its end (PsTerminateSystemThread), as reading 13 of
   docs/testing/storage-probe-98-me.md found 98 SE never ending a wait on
   it: such a wait is the test's "a wait that never ends". Wdm98 is
   declared with the threads. */
static int WdmAsks;
static UCHAR WdmAskMajor;
static UCHAR WdmAskMinor;
static int Delays;
static LONGLONG LastDelay;

BOOLEAN IoIsWdmVersionAvailable(UCHAR major, UCHAR minor)
{
    WdmAsks++;
    WdmAskMajor = major;
    WdmAskMinor = minor;
    if (major != 1) {
        return (BOOLEAN)(major < 1);
    }
    return (BOOLEAN)(minor == 0 || ((!Wdm98 || Wdm98Raised) && minor <= 0x20));
}

/* A pause of the thread: the others run meanwhile, the test's time
   passes. */
NTSTATUS KeDelayExecutionThread(int mode, BOOLEAN alertable, LARGE_INTEGER *interval)
{
    KEVENT never;
    PVOID o = &never;

    (void)mode;
    (void)alertable;
    if (LostRetry != NULL) {
        CHECK(0, LostRetry);
        Fatal("the retry delay's timer was lost");
    }
    Delays++;
    LastDelay = interval->QuadPart;
    /* a wait on an event no one sets, so the turn and the time pass as at
       any timed wait */
    KeInitializeEvent(&never, NotificationEvent, FALSE);
    (void)Wait(1, &o, interval);
    return STATUS_SUCCESS;
}

static int Signalled(PVOID o, int take)
{
    PKEVENT e = (PKEVENT)o;
    PKTIMER t = (PKTIMER)o;

    if (!FreezeTimers && e->Kind == 2 && t->Set && Now >= t->Due) {
        TimerForget(t);
        TimerDisarm(t);
        t->Signalled = 1;
    }
    if (!e->Signalled) {
        return 0;
    }
    if (take && e->Type == SynchronizationEvent) {
        e->Signalled = 0;
    }
    return 1;
}

/* ------------------------------------------------------------------ */
/* The bus below the adapter                                          */
/* ------------------------------------------------------------------ */

/* The layout of the bus's USBDI interface version 1, as WDK 7.1's
   usbbusif.h has it (the test's own declaration). */
typedef struct {
    USHORT Size, Version;
    PVOID BusContext;
    PINTERFACE_REFERENCE InterfaceReference;
    PINTERFACE_DEREFERENCE InterfaceDereference;
    PVOID GetUSBDIVersion, QueryBusTime, SubmitIsoOutUrb, QueryBusInformation;
    BOOLEAN (__stdcall *IsDeviceHighSpeed)(PVOID);
} TEST_USBDI_V1;

#define BUS_MAX 64

typedef struct {
    PIRP Irp;
    PURB Urb;
} BUS_PEND;

static struct {
    const UCHAR *Device;
    const UCHAR *Config;
    ULONG ConfigLength;
    int HighSpeed;              /* -1: the query not answered */
    int Queries;
    int Derefs;
    int Gen;                    /* the handles' generation, one more at each select of the configuration */
    BUS_PEND Pend[BUS_MAX];
    int PendCount;
    int CancelSync;             /* IoCancelIrp ends a kept IRP at once */
    int Cancels;
    int IgnoreAborts;
    ULONG AbortMs;              /* the time an abort takes the stack before it is answered */
    int DeafAfterAbort;         /* the bus deaf once an abort is answered */
    int Aborts;
    USBD_PIPE_HANDLE LastAbort;
    int PipeResets;
    USBD_PIPE_HANDLE LastPipeReset;
    int PortResets;
    int Cycles;
    NTSTATUS PortNt;
    int Selects;                /* configurations and interfaces selected */
    int SelInfos;
    ULONG SelMaxTransfer;       /* the least MaximumTransferSize seen */
    int SelBadLength;
    const UCHAR *SelExpect;     /* the configuration a select must carry, else Config */
    UCHAR SelIf[8];
    UCHAR SelAlt[8];
    ULONG SelPipes[8];
    int SelNoBw;
    int SelFail;
    int Reverse;                /* Pipes[] given in the reverse of the descriptors' order */
    int Pack;                   /* a composite function's answer (usbccgp): the request walked by the size its pipe counts give, each interface information answered in its own length (16 with no pipe) and the next one packed behind it */
    int FirstOnly;              /* a composite parent that fills only the first interface of the select's answer, the others' pipe handles left empty */
    int EndAtOnce;
    int OtherCpu;               /* the DPCs run inside IoCallDriver and IoCancelIrp, as on another processor */
    LONG AtOnceUsbd;
    NTSTATUS AtOnceNt;
    ULONG AtOnceBytes;
    int HoldControl;
    LONG CtlUsbd;
    NTSTATUS CtlNt;
    ULONG CtlBytes;             /* 0xFFFFFFFF: as asked */
    int Ctls;
    URB LastCtl;
    int DescFailAt;
    int Descs;
    int Submits;
#if defined(RDCU_TEST_AW_INLINE) && RDCU_AW_INLINE_RETIRE
    void (*OnAbort)(void);
#endif
    void (*OnSubmit)(PURB urb);
    void (*OnCancel)(void);
    int Urbs;                   /* every URB */
    ULONG Frame;                /* what GET_CURRENT_FRAME_NUMBER answers */
    LONG FrameUsbd;             /* its USBD status, success if 0 */
    int FrameReqs;
    int Deaf;                   /* every IRP kept, never ended by a cancel or an abort (record 0031, section 14) */
    ULONG DeafMs;               /* the time the deaf bus takes in IoCallDriver before it returns pending */
    int DeafKept;
} Bus;

static USBD_PIPE_HANDLE BusHandle(ULONG alt, ULONG addr)
{
    return (USBD_PIPE_HANDLE)(ULONG_PTR)(0x10000UL * (ULONG)(Bus.Gen + 1) + 0x100UL * alt + addr);
}

static int BusDescs(void)
{
    return Bus.Descs;
}

static BOOLEAN __stdcall BusIsHigh(PVOID ctx)
{
    return (BOOLEAN)(ctx == (PVOID)&Bus && Bus.HighSpeed == 1);
}

static VOID BusDeref(PVOID ctx)
{
    if (ctx == (PVOID)&Bus) {
        Bus.Derefs++;
    }
}

static const GUID UsbdiGuid = {
    0xb1a96a13, 0x3de0, 0x4574, { 0x9b, 0x01, 0xc0, 0x8f, 0xea, 0xb3, 0x18, 0xd6 }
};

/* The endpoint descriptors of an alternate, in their order. */
static ULONG BusEndpoints(ULONG ifn, ULONG alt, const UCHAR **eps, ULONG max)
{
    const UCHAR *config = Bus.SelExpect != NULL ? Bus.SelExpect : Bus.Config;
    ULONG length = (ULONG)config[2] | ((ULONG)config[3] << 8);
    ULONG at = 0;
    ULONG n = 0;
    int in = 0;

    while (at + 2 <= length && config[at] >= 2) {
        const UCHAR *d = config + at;
        if (d[1] == 4) {
            in = (d[2] == ifn && d[3] == alt);
        } else if (d[1] == 5 && in && n < max) {
            eps[n++] = d;
        }
        at += d[0];
    }
    return n;
}

static void BusFillIf(PUSBD_INTERFACE_INFORMATION info, ULONG alt)
{
    const UCHAR *eps[32];
    ULONG n = BusEndpoints(info->InterfaceNumber, alt, eps, 32);
    ULONG i;
    ULONG want = (ULONG)((PUCHAR)&info->Pipes[0] - (PUCHAR)info) + n * (ULONG)sizeof(USBD_PIPE_INFORMATION);

    if (info->Length != want || info->NumberOfPipes != n) {
        Bus.SelBadLength++;
    }
    if (Bus.SelInfos < 8) {
        Bus.SelIf[Bus.SelInfos] = info->InterfaceNumber;
        Bus.SelAlt[Bus.SelInfos] = info->AlternateSetting;
        Bus.SelPipes[Bus.SelInfos] = info->NumberOfPipes;
    }
    Bus.SelInfos++;
    info->NumberOfPipes = n;
    for (i = 0; i < n; i++) {
        const UCHAR *e = eps[Bus.Reverse ? n - 1 - i : i];
        if (info->Pipes[i].MaximumTransferSize < Bus.SelMaxTransfer) {
            Bus.SelMaxTransfer = info->Pipes[i].MaximumTransferSize;
        }
        info->Pipes[i].EndpointAddress = e[2];
        info->Pipes[i].MaximumPacketSize = (USHORT)(e[4] | (e[5] << 8));
        info->Pipes[i].PipeHandle = BusHandle(alt, e[2]);
    }
}


static void BusEndUrb(PIRP irp, PURB urb, LONG usbd, NTSTATUS nt)
{
    if (urb != NULL) {
        urb->UrbHeader.Status = usbd;
    }
    Complete(irp, nt);
}

/* Ends the kept transfer at i. */
static void BusEnd(int i, LONG usbd, NTSTATUS nt, ULONG bytes)
{
    PIRP irp;
    PURB urb;

    if (i < 0 || i >= Bus.PendCount) {
        Fatal("BusEnd: no such transfer");
    }
    irp = Bus.Pend[i].Irp;
    urb = Bus.Pend[i].Urb;
    memmove(&Bus.Pend[i], &Bus.Pend[i + 1], (size_t)(Bus.PendCount - i - 1) * sizeof(BUS_PEND));
    Bus.PendCount--;
    if (urb == NULL) {
        /* a port or PnP request a deaf bus kept */
    } else if (urb->UrbHeader.Function == URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER) {
        urb->UrbBulkOrInterruptTransfer.TransferBufferLength = bytes;
    } else if (urb->UrbHeader.Function == URB_FUNCTION_CONTROL_TRANSFER) {
        urb->UrbControlTransfer.TransferBufferLength = bytes;
    }
    BusEndUrb(irp, urb, usbd, nt);
}

static int BusFind(PIRP irp)
{
    int i;

    for (i = 0; i < Bus.PendCount; i++) {
        if (Bus.Pend[i].Irp == irp) {
            return i;
        }
    }
    return -1;
}

static USBD_PIPE_HANDLE BusPipeOf(PURB u)
{
    if (u == NULL) {
        return NULL;
    }
    if (u->UrbHeader.Function == URB_FUNCTION_ISOCH_TRANSFER) {
        return u->UrbIsochronousTransfer.PipeHandle;
    }
    return u->UrbBulkOrInterruptTransfer.PipeHandle;
}

/* The first kept transfer on a pipe's handle. */
static int BusOn(USBD_PIPE_HANDLE h)
{
    int i;

    for (i = 0; i < Bus.PendCount; i++) {
        if (BusPipeOf(Bus.Pend[i].Urb) == h) {
            return i;
        }
    }
    return -1;
}

static void BusControl(PIRP irp, PURB urb)
{
    PVOID buf = NULL;
    ULONG len = 0;
    ULONG *plen = NULL;

    Bus.Ctls++;
    Bus.LastCtl = *urb;
    switch (urb->UrbHeader.Function) {
    case URB_FUNCTION_CONTROL_TRANSFER:
        plen = &urb->UrbControlTransfer.TransferBufferLength;
        buf = urb->UrbControlTransfer.TransferBuffer;
        break;
    case URB_FUNCTION_VENDOR_DEVICE: case URB_FUNCTION_VENDOR_INTERFACE: case URB_FUNCTION_VENDOR_ENDPOINT:
    case URB_FUNCTION_VENDOR_OTHER: case URB_FUNCTION_CLASS_DEVICE: case URB_FUNCTION_CLASS_INTERFACE:
    case URB_FUNCTION_CLASS_ENDPOINT: case URB_FUNCTION_CLASS_OTHER:
        plen = &urb->UrbControlVendorClassRequest.TransferBufferLength;
        buf = urb->UrbControlVendorClassRequest.TransferBuffer;
        break;
    case URB_FUNCTION_GET_STATUS_FROM_DEVICE: case URB_FUNCTION_GET_STATUS_FROM_INTERFACE:
    case URB_FUNCTION_GET_STATUS_FROM_ENDPOINT: case URB_FUNCTION_GET_STATUS_FROM_OTHER:
        plen = &urb->UrbControlGetStatusRequest.TransferBufferLength;
        buf = urb->UrbControlGetStatusRequest.TransferBuffer;
        break;
    case URB_FUNCTION_GET_CONFIGURATION:
        plen = &urb->UrbControlGetConfigurationRequest.TransferBufferLength;
        buf = urb->UrbControlGetConfigurationRequest.TransferBuffer;
        break;
    case URB_FUNCTION_GET_INTERFACE:
        plen = &urb->UrbControlGetInterfaceRequest.TransferBufferLength;
        buf = urb->UrbControlGetInterfaceRequest.TransferBuffer;
        break;
    case URB_FUNCTION_SET_FEATURE_TO_DEVICE: case URB_FUNCTION_SET_FEATURE_TO_INTERFACE:
    case URB_FUNCTION_SET_FEATURE_TO_ENDPOINT: case URB_FUNCTION_SET_FEATURE_TO_OTHER:
    case URB_FUNCTION_CLEAR_FEATURE_TO_DEVICE: case URB_FUNCTION_CLEAR_FEATURE_TO_INTERFACE:
    case URB_FUNCTION_CLEAR_FEATURE_TO_ENDPOINT: case URB_FUNCTION_CLEAR_FEATURE_TO_OTHER:
        break;
    default:
        plen = &urb->UrbControlDescriptorRequest.TransferBufferLength;
        buf = urb->UrbControlDescriptorRequest.TransferBuffer;
        break;
    }
    if (plen != NULL) {
        len = *plen;
        if (buf != NULL && len != 0) {
            memset(buf, 0x5A, len);
        }
        if (Bus.CtlBytes != 0xFFFFFFFFUL) {
            *plen = Bus.CtlBytes;
        }
    }
    if (Bus.HoldControl) {
        Bus.Pend[Bus.PendCount].Irp = irp;
        Bus.Pend[Bus.PendCount].Urb = urb;
        Bus.PendCount++;
        return;
    }
    BusEndUrb(irp, urb, Bus.CtlUsbd, Bus.CtlNt);
}

/* ------------------------------------------------------------------ */
/* The bus's streams (record 0031, section 16): the V1 interface, the */
/* capability request, the extension and the stream URBs, as          */
/* rdc-usb-windows record 0011, sections 3 and 5, has them            */
/* ------------------------------------------------------------------ */

#define T_FN_OPEN_STREAMS   0x0035
#define T_FN_CLOSE_STREAMS  0x0036
#define T_IOCTL_CAPABILITY  0x0049104BUL
#define T_IOCTL_SEXT        0x00223E77UL

/* The test's own declarations of the layouts (record 0011, section 3.1). */
typedef struct {
    USHORT Size, Version;
    PVOID Context;
    PINTERFACE_REFERENCE InterfaceReference;
    PINTERFACE_DEREFERENCE InterfaceDereference;
    ULONG ClientContract;
    PVOID BusHandleContext;
    PVOID ClientDeviceObject;
    ULONG ClientPoolTag;
    PVOID ClientHandle;
    ULONG VerifierOn;
    ULONG Verifier[5];
    PVOID Reserved;
    VOID (__stdcall *Unregister)(PVOID);
    PVOID Routines[5];
} TEST_V1;
typedef struct {
    USHORT Version, Size;
    PVOID Context;
    UCHAR Guid[16];
    ULONG OutputLength;
    ULONG ResultLength;
} TEST_CAP;
typedef struct {
    ULONG Signature, Version, Size, Operation;
    PVOID PipeHandle;
    ULONG Flags, Status, Streams, Reserved;
} TEST_SEXT;
typedef struct {
    USBD_PIPE_HANDLE PipeHandle;
    ULONG StreamID, MaximumTransferSize, PipeFlags;
} TEST_SINFO;
typedef struct {
    struct _URB_HEADER Hdr;
    USBD_PIPE_HANDLE PipeHandle;
    ULONG NumberOfStreams;
    USHORT StreamInfoVersion, StreamInfoSize;
    TEST_SINFO *Streams;
} TEST_OPEN;

static const GUID V1Guid = {
    0xdeee98ea, 0xc0a1, 0x42c3, { 0x97, 0x38, 0xa0, 0x46, 0x06, 0xc8, 0x4e, 0x93 }
};
/* {09051e1f-0dc9-4e6b-8b12-960cbd81aa8f} as it lies in memory */
static const UCHAR CapStreamsBytes[16] = {
    0x1f, 0x1e, 0x05, 0x09, 0xc9, 0x0d, 0x6b, 0x4e, 0x8b, 0x12, 0x96, 0x0c, 0xbd, 0x81, 0xaa, 0x8f
};

static struct {
    int V1;                     /* the V1 interface answered */
    int V1Queries;
    int V1Bad;                  /* a query or block not as record 0011 has it */
    int V1Unregs;
    PVOID V1Device;
#ifdef RDCU_TEST_AW_INLINE
    RDCUCL_DEV *Client;
    int NoQueryMemory;
    int GoneBeforeQuery;
    int QueryCalls;
#endif
    int V1Ctx;                  /* its address the bus's context */
    ULONG Cap;                  /* the capability's count; 0: STATUS_NOT_SUPPORTED */
    int CapQueries;
    int Ext;                    /* the extension answered */
    int Flagged;                /* the controller flag */
    int AckOn;                  /* a declaring client's endpoint acknowledged at the open */
    int ExtFailOp;              /* an operation of the extension refused, once */
    ULONG ExtFailStatus;
    NTSTATUS ExtFailNt;
    int ReadWrong;              /* READ answers one stream fewer */
    ULONG Decl[32];             /* the declaration kept per endpoint */
    ULONG Open[32];             /* the streams open per endpoint */
    int OpenFailAt;             /* the nth open (from 1) refused */
    int Opens;
    int OpenBadEntry;           /* an open answered with an entry out of order */
    int OpenLate;               /* an open kept, then ended successfully by its cancel */
    PIRP LateIrp;
    int Closes;
    int CloseFail;
    int PipeResetFail;
    char Log[256];              /* V C Q D O R X A P T: each request in order */
    int LogLen;
} SBus;

static void SLog(char c)
{
    if (SBus.LogLen < (int)sizeof(SBus.Log) - 1) {
        SBus.Log[SBus.LogLen++] = c;
        SBus.Log[SBus.LogLen] = 0;
    }
}

static void __stdcall BusV1Unreg(PVOID ctx)
{
    if (ctx == (PVOID)&SBus.V1Ctx) {
        SBus.V1Unregs++;
    } else {
        SBus.V1Bad++;
    }
}

/* An endpoint's index from its handle, a stream's handle included. */
static ULONG SEp(PVOID h)
{
    ULONG a = (ULONG)((ULONG_PTR)h & 0xFFUL);

    return (a & 0x0FUL) + ((a & 0x80UL) != 0 ? 16UL : 0UL);
}

/* Stream id n's handle on an endpoint's: the endpoint's in the low 24
   bits, so that an abort of the endpoint finds it (BusEpOf). */
static USBD_PIPE_HANDLE SHandle(USBD_PIPE_HANDLE ep, ULONG n)
{
    return (USBD_PIPE_HANDLE)((ULONG_PTR)ep + 0x1000000UL * n);
}

static USBD_PIPE_HANDLE BusEpOf(USBD_PIPE_HANDLE h)
{
    return (USBD_PIPE_HANDLE)((ULONG_PTR)h & 0x00FFFFFFUL);
}

static void SFillOpen(TEST_OPEN *o)
{
    ULONG i;

    for (i = 0; i < o->NumberOfStreams; i++) {
        o->Streams[i].PipeHandle = SHandle(o->PipeHandle, i + 1);
        o->Streams[i].StreamID = (SBus.OpenBadEntry && i == 1) ? 5 : i + 1;
        o->Streams[i].MaximumTransferSize = 0x100000UL;
        o->Streams[i].PipeFlags = 0;
    }
    SBus.Open[SEp(o->PipeHandle)] = o->NumberOfStreams;
}

/* The V1 query: 1 when it was one (answered or not). */
static int BusV1Query(PIRP irp, PIO_STACK_LOCATION loc)
{
    TEST_V1 *v;

    if (loc->MinorFunction != IRP_MN_QUERY_INTERFACE ||
        memcmp(loc->Parameters.QueryInterface.InterfaceType, &V1Guid, sizeof(GUID)) != 0) {
        return 0;
    }
    SBus.V1Queries++;
    SLog('V');
    v = (TEST_V1 *)(PVOID)loc->Parameters.QueryInterface.Interface;
    if (!SBus.V1 || loc->Parameters.QueryInterface.Size != sizeof(TEST_V1) ||
        loc->Parameters.QueryInterface.Version != 0x602) {
        if (loc->Parameters.QueryInterface.Size != sizeof(TEST_V1) || loc->Parameters.QueryInterface.Version != 0x602) {
            SBus.V1Bad++;
        }
        Complete(irp, irp->IoStatus.Status);
        return 1;
    }
    if (v->ClientContract != 0x602 || v->ClientDeviceObject == NULL || v->ClientPoolTag == 0 ||
        v->ClientHandle == NULL) {
        SBus.V1Bad++;
        Complete(irp, STATUS_INVALID_PARAMETER);
        return 1;
    }
    SBus.V1Device = v->ClientDeviceObject;
#ifdef RDCU_TEST_AW_INLINE
    SBus.Client = (RDCUCL_DEV *)v->ClientHandle;
#endif
    v->BusHandleContext = &SBus.V1Ctx;
    v->Unregister = BusV1Unreg;
    Complete(irp, STATUS_SUCCESS);
    return 1;
}

static struct {
    int Supported;
    int Pending;
    int RefuseWithdraw;
    int RefuseDeclare;
    int FailQuery;
    int ExpireQuery;
    NTSTATUS UnsupportedStatus;
    ULONG State;
    ULONG Epoch;
    ULONG Report;
    char Ops[16];
    unsigned Count;
} RBus;

static NTSTATUS BusResume(PIRP irp, PIO_STACK_LOCATION loc)
{
    ULONG *rq = (ULONG *)loc->Parameters.Others.Argument1;
    NTSTATUS nt = STATUS_SUCCESS;

    CHECK(rq != NULL && rq[0] == 0x52383958UL && rq[1] == 1 && rq[2] == 40 &&
          rq[3] <= 3 && rq[5] == 1 && rq[8] == 0 && rq[9] == 0,
          "resume: the bus ABI");
    if (rq == NULL || rq[3] > 3 || RBus.Count + 1 >= sizeof(RBus.Ops)) {
        Fatal("resume request");
    }
    RBus.Ops[RBus.Count++] = "QDWR"[rq[3]];
    if (!RBus.Supported) {
        if (RBus.UnsupportedStatus == STATUS_PENDING) {
            CHECK(irp->IoStatus.Status == STATUS_NOT_SUPPORTED, "resume: unknown IRP has an unsupported preset");
        }
        nt = RBus.UnsupportedStatus == STATUS_PENDING ?
             irp->IoStatus.Status : RBus.UnsupportedStatus;
    } else if ((rq[3] == 2 && RBus.RefuseWithdraw) ||
               (rq[3] == 1 && RBus.RefuseDeclare) ||
               (rq[3] == 0 && RBus.FailQuery && RBus.Pending == 0)) {
        nt = STATUS_UNSUCCESSFUL;
    } else {
        rq[5] = 0;
        rq[6] = RBus.State;
        if (rq[3] == 0 && RBus.Pending > 0) {
            RBus.Pending--;
            rq[6] = RDCUCL_AW_RESUME_PENDING;
        }
        if (rq[3] == 0 && RBus.ExpireQuery && RBus.Pending == 0) {
            SetNow(Now + 300000000UL);
        }
        rq[7] = RBus.Epoch;
        if (rq[3] == 3) {
            RBus.Report = rq[4];
        }
    }
    Complete(irp, nt);
    return nt;
}

static NTSTATUS BusCapability(PIRP irp, PIO_STACK_LOCATION loc)
{
    TEST_CAP *b = (TEST_CAP *)loc->Parameters.Others.Argument1;
    NTSTATUS nt;

    SBus.CapQueries++;
    SLog('C');
    if (b == NULL || b->Version != 1 || b->Size != sizeof(TEST_CAP) || b->Context != (PVOID)&SBus.V1Ctx ||
        memcmp(b->Guid, CapStreamsBytes, 16) != 0 || b->OutputLength != 2 || irp->AssociatedIrp.SystemBuffer == NULL) {
        SBus.V1Bad++;
        nt = STATUS_INVALID_PARAMETER;
    } else if (SBus.Cap == 0) {
        nt = STATUS_NOT_SUPPORTED;
    } else {
        ((PUCHAR)irp->AssociatedIrp.SystemBuffer)[0] = (UCHAR)(SBus.Cap & 0xFF);
        ((PUCHAR)irp->AssociatedIrp.SystemBuffer)[1] = (UCHAR)(SBus.Cap >> 8);
        b->ResultLength = 2;
#ifdef RDCU_TEST_AW_INLINE
        if (SBus.NoQueryMemory) {
            AllocFailAt = AllocSeen + 1;
        }
        if (SBus.GoneBeforeQuery) {
            SBus.Client->Dead = TRUE;
        }
#endif
        nt = STATUS_SUCCESS;
    }
    Complete(irp, nt);
    return nt;
}

/* The extension, as the windows side answers it (record 0031, section
   16.1). */
static NTSTATUS BusSext(PIRP irp, PIO_STACK_LOCATION loc)
{
    TEST_SEXT *e = (TEST_SEXT *)loc->Parameters.Others.Argument1;
    ULONG ep;
    ULONG bus = SBus.Flagged ? 0x00020000UL : 0UL;
    NTSTATUS nt = STATUS_SUCCESS;

#ifdef RDCU_TEST_AW_INLINE
    if (e != NULL && e->Operation == RDCUCL_AU_SEXT_OP_QUERY) {
        SBus.QueryCalls++;
    }
#endif
    if (!SBus.Ext) {
        Complete(irp, STATUS_NOT_SUPPORTED);
        return STATUS_NOT_SUPPORTED;
    }
    if (e == NULL || e->Signature != 0x58434452UL || e->Version != 1 || e->Size != sizeof(TEST_SEXT) ||
        e->Operation < 1 || e->Operation > 3 || (e->Flags & 0xFFFF0000UL) != 0 || e->Status != 0xFFFFFFFFUL ||
        e->Reserved != 0) {
        SBus.V1Bad++;
        if (e != NULL) {
            e->Status = 4;
        }
        Complete(irp, STATUS_INVALID_PARAMETER);
        return STATUS_INVALID_PARAMETER;
    }
    SLog((char)(e->Operation == 1 ? 'Q' : e->Operation == 2 ? 'D' : 'R'));
    ep = SEp(e->PipeHandle);
    e->Status = 0;
    e->Streams = 0;
    if (e->Operation == 1) {
        e->Streams = SBus.Cap;
        e->Flags |= bus;
    } else if (BusEpOf(e->PipeHandle) != e->PipeHandle || e->PipeHandle == NULL) {
        e->Status = 3;
        nt = STATUS_INVALID_PARAMETER;
    } else if (e->Operation == 2) {
        e->Flags |= bus;
        if (SBus.Open[ep] != 0) {
            e->Status = 5;
            nt = STATUS_DEVICE_BUSY;
        } else {
            SBus.Decl[ep] = e->Flags & 0xFFFFUL;
        }
    } else if (SBus.Open[ep] == 0) {
        e->Status = 6;
        nt = STATUS_INVALID_PARAMETER;
    } else {
        e->Streams = SBus.Open[ep] - (SBus.ReadWrong ? 1UL : 0UL);
        if (SBus.AckOn && SBus.Flagged && (SBus.Decl[ep] & 1UL) != 0) {
            e->Flags |= 0x00010000UL;
        }
    }
    if (SBus.ExtFailOp == (int)e->Operation) {
        SBus.ExtFailOp = 0;
        e->Status = SBus.ExtFailStatus;
        e->Streams = 0;
        e->Flags &= ~0x00010000UL;
        nt = SBus.ExtFailNt;
    }
    Complete(irp, nt);
    return nt;
}

/* URB_FUNCTION_OPEN_STATIC_STREAMS and _CLOSE_STATIC_STREAMS. */
static NTSTATUS BusStreamsUrb(PIRP irp, PURB urb)
{
    TEST_OPEN *o = (TEST_OPEN *)(PVOID)urb;

    if (urb->UrbHeader.Function == T_FN_CLOSE_STREAMS) {
        SBus.Closes++;
        SLog('X');
        if (urb->UrbHeader.Length != sizeof(struct _URB_PIPE_REQUEST)) {
            SBus.V1Bad++;
        }
        if (SBus.CloseFail || SBus.Open[SEp(urb->UrbPipeRequest.PipeHandle)] == 0) {
            BusEndUrb(irp, urb, USBD_STATUS_INVALID_PARAMETER, STATUS_UNSUCCESSFUL);
            return STATUS_UNSUCCESSFUL;
        }
        SBus.Open[SEp(urb->UrbPipeRequest.PipeHandle)] = 0;
        BusEndUrb(irp, urb, USBD_STATUS_SUCCESS, STATUS_SUCCESS);
        return STATUS_SUCCESS;
    }
    SBus.Opens++;
    SLog('O');
    if (urb->UrbHeader.Length != sizeof(TEST_OPEN) || o->StreamInfoVersion != 0x100 ||
        o->StreamInfoSize != sizeof(TEST_SINFO) || o->NumberOfStreams < 1 || o->NumberOfStreams > 31 ||
        o->Streams == NULL) {
        SBus.V1Bad++;
        BusEndUrb(irp, urb, USBD_STATUS_INVALID_PARAMETER, STATUS_INVALID_PARAMETER);
        return STATUS_INVALID_PARAMETER;
    }
    if (SBus.OpenFailAt == SBus.Opens) {
        BusEndUrb(irp, urb, USBD_STATUS_INVALID_PARAMETER, STATUS_INVALID_PARAMETER);
        return STATUS_INVALID_PARAMETER;
    }
    if (SBus.OpenLate) {
        /* kept; its cancel ends it, successfully (IoCancelIrp) */
        SBus.OpenLate = 0;
        SBus.LateIrp = irp;
        Bus.Pend[Bus.PendCount].Irp = irp;
        Bus.Pend[Bus.PendCount].Urb = urb;
        Bus.PendCount++;
        return STATUS_PENDING;
    }
    SFillOpen(o);
    BusEndUrb(irp, urb, USBD_STATUS_SUCCESS, STATUS_SUCCESS);
    return STATUS_SUCCESS;
}

static NTSTATUS BusDispatch(PDEVICE_OBJECT d, PIRP irp)
{
    PIO_STACK_LOCATION loc = &irp->Stack[irp->Cur];
    PURB urb;
    PUCHAR at;
    ULONG n, i, total;
    int k;

    (void)d;
    if (Bus.Deaf) {
        /* a stack that ends nothing it is given (the pull on ME,
           docs/testing/storage-probe-98-me.md, reading 12, as inferred
           there): every IRP kept, a cancel and an abort ending none */
        if (Bus.PendCount == BUS_MAX) {
            Fatal("the bus keeps too many transfers");
        }
        Bus.Pend[Bus.PendCount].Irp = irp;
        Bus.Pend[Bus.PendCount].Urb = (loc->MajorFunction == IRP_MJ_INTERNAL_DEVICE_CONTROL &&
                                       loc->Parameters.DeviceIoControl.IoControlCode == IOCTL_INTERNAL_USB_SUBMIT_URB)
                                      ? (PURB)loc->Parameters.Others.Argument1 : NULL;
        Bus.PendCount++;
        Bus.DeafKept++;
        SetNow(Now + (ULONGLONG)Bus.DeafMs * 10000UL);
        return STATUS_PENDING;
    }
    if (loc->MajorFunction == IRP_MJ_PNP) {
        TEST_USBDI_V1 *bi = (TEST_USBDI_V1 *)(PVOID)loc->Parameters.QueryInterface.Interface;
        if (BusV1Query(irp, loc)) {
            return irp->IoStatus.Status;
        }
        Bus.Queries++;
        if (loc->MinorFunction == IRP_MN_QUERY_INTERFACE && Bus.HighSpeed >= 0 &&
            memcmp(loc->Parameters.QueryInterface.InterfaceType, &UsbdiGuid, sizeof(GUID)) == 0 &&
            loc->Parameters.QueryInterface.Version == 1 &&
            loc->Parameters.QueryInterface.Size >= sizeof(TEST_USBDI_V1)) {
            memset(bi, 0, sizeof(*bi));
            bi->Size = (USHORT)sizeof(*bi);
            bi->Version = 1;
            bi->BusContext = &Bus;
            bi->InterfaceDereference = BusDeref;
            bi->IsDeviceHighSpeed = BusIsHigh;
            Complete(irp, STATUS_SUCCESS);
            return STATUS_SUCCESS;
        }
        Complete(irp, irp->IoStatus.Status);
        return irp->IoStatus.Status;
    }
    if (loc->MajorFunction != IRP_MJ_INTERNAL_DEVICE_CONTROL) {
        Fatal("an IRP the bus does not take");
    }
    switch (loc->Parameters.DeviceIoControl.IoControlCode) {
    case T_IOCTL_CAPABILITY:
        return BusCapability(irp, loc);
    case 0x00223E73UL:
        return BusResume(irp, loc);
    case T_IOCTL_SEXT:
        return BusSext(irp, loc);
    case IOCTL_INTERNAL_USB_RESET_PORT:
        SLog('T');
        Bus.PortResets++;
        Complete(irp, Bus.PortNt);
        return Bus.PortNt;
    case IOCTL_INTERNAL_USB_CYCLE_PORT:
        Bus.Cycles++;
        Complete(irp, Bus.PortNt);
        return Bus.PortNt;
    case IOCTL_INTERNAL_USB_SUBMIT_URB:
        break;
    default:
        Fatal("an IOCTL the bus does not take");
    }
    urb = (PURB)loc->Parameters.Others.Argument1;
    Bus.Urbs++;
    switch (urb->UrbHeader.Function) {
    case URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE:
        Bus.Descs++;
        if (Bus.DescFailAt == Bus.Descs) {
            BusEndUrb(irp, urb, USBD_STATUS_STALL_PID, STATUS_UNSUCCESSFUL);
            return STATUS_UNSUCCESSFUL;
        }
        if (urb->UrbControlDescriptorRequest.DescriptorType == 1 &&
            urb->UrbControlDescriptorRequest.Index == 0) {
            n = urb->UrbControlDescriptorRequest.TransferBufferLength;
            n = n > 18 ? 18 : n;
            memcpy(urb->UrbControlDescriptorRequest.TransferBuffer, Bus.Device, n);
            urb->UrbControlDescriptorRequest.TransferBufferLength = n;
        } else if (urb->UrbControlDescriptorRequest.DescriptorType == 2 &&
                   urb->UrbControlDescriptorRequest.Index == 0) {
            n = urb->UrbControlDescriptorRequest.TransferBufferLength;
            n = n > Bus.ConfigLength ? Bus.ConfigLength : n;
            memcpy(urb->UrbControlDescriptorRequest.TransferBuffer, Bus.Config, n);
            urb->UrbControlDescriptorRequest.TransferBufferLength = n;
        } else {
            BusControl(irp, urb);
            return STATUS_SUCCESS;
        }
        BusEndUrb(irp, urb, USBD_STATUS_SUCCESS, STATUS_SUCCESS);
        return STATUS_SUCCESS;
    case URB_FUNCTION_SELECT_CONFIGURATION:
        /* a select closes the endpoints' streams and drops their
           declarations (record 0011, section 4.1; record 0031, 16.1) */
        memset(SBus.Open, 0, sizeof(SBus.Open));
        memset(SBus.Decl, 0, sizeof(SBus.Decl));
        Bus.Selects++;
        if (Bus.SelFail) {
            BusEndUrb(irp, urb, USBD_STATUS_INVALID_PARAMETER, STATUS_UNSUCCESSFUL);
            return STATUS_UNSUCCESSFUL;
        }
        {
            const UCHAR *expected = Bus.SelExpect != NULL ? Bus.SelExpect : Bus.Config;
            ULONG length = (ULONG)expected[2] | ((ULONG)expected[3] << 8);
            if (urb->UrbSelectConfiguration.ConfigurationDescriptor == NULL ||
                memcmp(urb->UrbSelectConfiguration.ConfigurationDescriptor, expected, length) != 0) {
                Bus.SelBadLength++;
            }
        }
        Bus.Gen++;
        Bus.SelInfos = 0;
        at = (PUCHAR)&urb->UrbSelectConfiguration.Interface;
        total = (ULONG)((PUCHAR)&urb->UrbSelectConfiguration.Interface - (PUCHAR)urb);
        {
            UCHAR packed[4096];
            ULONG kept = 0;
            while (total < urb->UrbHeader.Length) {
                PUSBD_INTERFACE_INFORMATION info = (PUSBD_INTERFACE_INFORMATION)(PVOID)at;
                if (info->AlternateSetting != 0) {
                    Bus.SelBadLength++;
                }
                /* usbccgp steps by the size the request's pipe count
                   gives, not by Length */
                n = Bus.Pack ? (ULONG)((PUCHAR)&info->Pipes[0] - (PUCHAR)info) +
                               info->NumberOfPipes * (ULONG)sizeof(USBD_PIPE_INFORMATION)
                             : info->Length;
                BusFillIf(info, 0);
                if (n == 0) {
                    Fatal("an interface information of length 0");
                }
                if (Bus.FirstOnly && at != (PUCHAR)&urb->UrbSelectConfiguration.Interface) {
                    ULONG j;
                    for (j = 0; j < info->NumberOfPipes; j++) {
                        info->Pipes[j].PipeHandle = NULL;
                    }
                }
                if (Bus.Pack) {
                    ULONG head = (ULONG)((PUCHAR)&info->Pipes[0] - (PUCHAR)info);
                    ULONG own = head + info->NumberOfPipes * (ULONG)sizeof(USBD_PIPE_INFORMATION);
                    if (kept + own > sizeof(packed)) {
                        Fatal("the packed answer is too long");
                    }
                    info->Length = (USHORT)own;
                    memcpy(packed + kept, info, own);
                    kept += own;
                }
                at += n;
                total += n;
            }
            if (Bus.Pack) {
                memcpy((PUCHAR)&urb->UrbSelectConfiguration.Interface, packed, kept);
            }
        }
        if (total != urb->UrbHeader.Length) {
            Bus.SelBadLength++;
        }
        urb->UrbSelectConfiguration.ConfigurationHandle = (USBD_CONFIGURATION_HANDLE)(ULONG_PTR)0xC0F;
        BusEndUrb(irp, urb, USBD_STATUS_SUCCESS, STATUS_SUCCESS);
        return STATUS_SUCCESS;
    case URB_FUNCTION_SELECT_INTERFACE:
        memset(SBus.Open, 0, sizeof(SBus.Open));
        memset(SBus.Decl, 0, sizeof(SBus.Decl));
        Bus.Selects++;
        Bus.SelInfos = 0;
        if (urb->UrbSelectInterface.ConfigurationHandle != (USBD_CONFIGURATION_HANDLE)(ULONG_PTR)0xC0F) {
            Bus.SelBadLength++;
        }
        if (urb->UrbHeader.Length != (ULONG)((PUCHAR)&urb->UrbSelectInterface.Interface - (PUCHAR)urb) +
                                     urb->UrbSelectInterface.Interface.Length) {
            Bus.SelBadLength++;
        }
        if (Bus.SelNoBw) {
            BusEndUrb(irp, urb, USBD_STATUS_NO_BANDWIDTH, STATUS_UNSUCCESSFUL);
            return STATUS_UNSUCCESSFUL;
        }
        BusFillIf(&urb->UrbSelectInterface.Interface, urb->UrbSelectInterface.Interface.AlternateSetting);
        BusEndUrb(irp, urb, USBD_STATUS_SUCCESS, STATUS_SUCCESS);
        return STATUS_SUCCESS;
    case T_FN_OPEN_STREAMS:
    case T_FN_CLOSE_STREAMS:
        return BusStreamsUrb(irp, urb);
    case URB_FUNCTION_ABORT_PIPE:
        SLog('A');
        Bus.Aborts++;
        Bus.LastAbort = urb->UrbPipeRequest.PipeHandle;
#if defined(RDCU_TEST_AW_INLINE) && RDCU_AW_INLINE_RETIRE
        if (Bus.OnAbort != NULL) {
            Bus.OnAbort();
        }
#endif
        SetNow(Now + (ULONGLONG)Bus.AbortMs * 10000UL);
        if (Bus.DeafAfterAbort) {
            Bus.DeafAfterAbort = 0;
            Bus.Deaf = 1;
        }
        if (Bus.IgnoreAborts > 0) {
            Bus.IgnoreAborts--;
        } else {
            for (k = 0; k < Bus.PendCount; ) {
                /* the endpoint's abort ends its streams' transfers too
                   (record 0011, section 4.1) */
                if (Bus.Pend[k].Urb != NULL && BusEpOf(BusPipeOf(Bus.Pend[k].Urb)) == urb->UrbPipeRequest.PipeHandle &&
                    Bus.Pend[k].Urb->UrbHeader.Function != T_FN_OPEN_STREAMS) {
                    BusEnd(k, USBD_STATUS_CANCELED, STATUS_CANCELLED, 0);
                } else {
                    k++;
                }
            }
        }
        BusEndUrb(irp, urb, USBD_STATUS_SUCCESS, STATUS_SUCCESS);
        return STATUS_SUCCESS;
    case URB_FUNCTION_RESET_PIPE:
        SLog('P');
        Bus.PipeResets++;
        Bus.LastPipeReset = urb->UrbPipeRequest.PipeHandle;
        if (OnPipeReset != NULL)
            OnPipeReset();
        if (SBus.PipeResetFail) {
            BusEndUrb(irp, urb, USBD_STATUS_STALL_PID, STATUS_UNSUCCESSFUL);
            return STATUS_UNSUCCESSFUL;
        }
        BusEndUrb(irp, urb, USBD_STATUS_SUCCESS, STATUS_SUCCESS);
        return STATUS_SUCCESS;
    case URB_FUNCTION_GET_CURRENT_FRAME_NUMBER:
        Bus.FrameReqs++;
        if (urb->UrbHeader.Length != sizeof(struct _URB_GET_CURRENT_FRAME_NUMBER)) {
            Bus.SelBadLength++;
        }
        if (Bus.FrameUsbd != 0) {
            BusEndUrb(irp, urb, Bus.FrameUsbd, STATUS_UNSUCCESSFUL);
            return STATUS_UNSUCCESSFUL;
        }
        urb->UrbGetCurrentFrameNumber.FrameNumber = Bus.Frame;
        BusEndUrb(irp, urb, USBD_STATUS_SUCCESS, STATUS_SUCCESS);
        return STATUS_SUCCESS;
    case URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER:
    case URB_FUNCTION_ISOCH_TRANSFER:
        Bus.Submits++;
        if (Bus.OnSubmit != NULL) {
            Bus.OnSubmit(urb);
        }
        if (Bus.EndAtOnce) {
            if (urb->UrbHeader.Function == URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER) {
                urb->UrbBulkOrInterruptTransfer.TransferBufferLength = Bus.AtOnceBytes;
            } else {
                for (i = 0; i < urb->UrbIsochronousTransfer.NumberOfPackets; i++) {
                    urb->UrbIsochronousTransfer.IsoPacket[i].Length = 1;
                    urb->UrbIsochronousTransfer.IsoPacket[i].Status = USBD_STATUS_SUCCESS;
                }
            }
            BusEndUrb(irp, urb, Bus.AtOnceUsbd, Bus.AtOnceNt);
            if (Bus.OtherCpu) {
                RunDpcs();
            }
            return Bus.AtOnceNt;
        }
        if (Bus.PendCount == BUS_MAX) {
            Fatal("the bus keeps too many transfers");
        }
        Bus.Pend[Bus.PendCount].Irp = irp;
        Bus.Pend[Bus.PendCount].Urb = urb;
        Bus.PendCount++;
        return STATUS_PENDING;
    default:
        BusControl(irp, urb);
        return STATUS_SUCCESS;
    }
}

BOOLEAN IoCancelIrp(PIRP irp)
{
    int i;

    if (LocksHeld != 0) {
        Fatal("IoCancelIrp with a lock held");
    }
    Bus.Cancels++;
    irp->Cancel = TRUE;
    if (Bus.OnCancel != NULL) {
        Bus.OnCancel();
    }
    i = BusFind(irp);
    if (i >= 0 && irp == SBus.LateIrp && !Bus.Deaf) {
        /* the open kept to its timeout: its cancel comes after the bus
           opened the streams, and it ends successfully */
        TEST_OPEN *o = (TEST_OPEN *)(PVOID)Bus.Pend[i].Urb;
        SBus.LateIrp = NULL;
        SFillOpen(o);
        memmove(&Bus.Pend[i], &Bus.Pend[i + 1], (size_t)(Bus.PendCount - i - 1) * sizeof(BUS_PEND));
        Bus.PendCount--;
        BusEndUrb(irp, (PURB)(PVOID)o, USBD_STATUS_SUCCESS, STATUS_SUCCESS);
        return TRUE;
    }
    if (i >= 0 && Bus.CancelSync && !Bus.Deaf) {
        BusEnd(i, USBD_STATUS_CANCELED, STATUS_CANCELLED, 0);
        if (Bus.OtherCpu) {
            RunDpcs();
        }
    }
    return TRUE;
}

#ifdef RDCU_TEST_UAS
static int SjStage = -1;
static UCHAR SjTag[2];
static int SjPower;
static UCHAR SjSerial;

/* One streamless unit, with standard inquiry, one VPD serial, capacity and LBA 0. */
static int SjPump(void)
{
    static const UCHAR ep[] = { 0x04, 0x83, 0x81, 0x83 };
    static const UCHAR op[] = { 0xA0, 0x12, 0x35, 0x12, 0x12, 0x12, 0x25, 0x28 };
    static const ULONG len[] = { 16, RDCUUAS_INQUIRY_LENGTH, 0, 36, 5, 5, 8, 512 };
    UCHAR *buf;
    ULONG bytes, reply;
    int cmd, phase, i;

    if (SjStage < 0 || SjStage >= (SjPower ? 32 : 8)) {
        return 0;
    }
    cmd = SjStage / 4;
    phase = SjStage % 4;
    i = BusOn(BusHandle(1, ep[phase]));
    if (i < 0) {
        return 0;
    }
    buf = (UCHAR *)Bus.Pend[i].Urb->UrbBulkOrInterruptTransfer.TransferBuffer;
    bytes = Bus.Pend[i].Urb->UrbBulkOrInterruptTransfer.TransferBufferLength;
    switch (phase) {
    case 0:
        CHECK(bytes >= UAS_IU_COMMAND_LENGTH && buf[0] == UAS_IU_COMMAND &&
              buf[16] == op[cmd] && (cmd != 4 || (buf[17] == 1 && buf[18] == 0)) &&
              (cmd != 5 || (buf[17] == 1 && buf[18] == 0x80)) &&
              (cmd != 7 || (buf[18] == 0 && buf[19] == 0 && buf[20] == 0 &&
                            buf[21] == 0 && buf[23] == 0 && buf[24] == 1)),
              "StoreJet: discovery, identity and flush commands on the command pipe");
        SjTag[0] = buf[2];
        SjTag[1] = buf[3];
        reply = bytes;
        if (cmd == 2) {
            SjStage += 2;       /* SYNCHRONIZE CACHE has no data phase */
        }
        break;
    case 2:
        reply = len[cmd];
        if (reply > bytes) {
            Fatal("StoreJet: short data buffer");
        }
        memset(buf, 0, reply);
        if (cmd == 0) {
            buf[3] = 8;         /* one eight-byte LUN address */
        } else if (cmd == 1 || cmd == 3) {
            buf[1] = 0x80;      /* removable medium */
        } else if (cmd == 4) {
            buf[3] = 1;
            buf[4] = 0x80;
        } else if (cmd == 5) {
            buf[1] = 0x80;
            buf[3] = 1;
            buf[4] = SjSerial;
        } else if (cmd == 6) {
            buf[3] = 0xFF;      /* last block */
            buf[6] = 2;         /* 512 bytes per block */
        }
        break;
    default:
        reply = phase == 1 ? UAS_IU_READY_LENGTH : UAS_IU_SENSE_HEADER;
        if (reply > bytes) {
            Fatal("StoreJet: short status buffer");
        }
        memset(buf, 0, reply);
        buf[0] = (UCHAR)(phase == 1 ? UAS_IU_READ_READY : UAS_IU_SENSE);
        buf[2] = SjTag[0];
        buf[3] = SjTag[1];
        break;
    }
    SjStage++;
    BusEnd(i, USBD_STATUS_SUCCESS, STATUS_SUCCESS, reply);
    return 1;
}
#endif

/* One step of what runs by itself: a queued DPC, else a cancelled IRP the
   bus ends. 1 when something ran. */
static int Pump(void)
{
    PKDPC d = DpcHead;
    int i;

    if (d != NULL) {
        KIRQL irql = CurrentIrql;

        DpcHead = d->Next;
        if (DpcHead == NULL) {
            DpcTail = NULL;
        }
        d->Queued = 0;
        InDpc++;
        CurrentIrql = DISPATCH_LEVEL;
        d->Routine(d, d->Context, NULL, NULL);
        CurrentIrql = irql;
        InDpc--;
        return 1;
    }
    for (i = 0; i < Bus.PendCount && !Bus.Deaf; i++) {
        if (Bus.Pend[i].Irp->Cancel) {
            BusEnd(i, USBD_STATUS_CANCELED, STATUS_CANCELLED, 0);
            return 1;
        }
    }
#ifdef RDCU_TEST_UAS
    return SjPump();
#else
    return 0;
#endif
}

static void RunDpcs(void)
{
    while (DpcHead != NULL) {
        (void)Pump();
    }
}

static DEVICE_OBJECT Lower = { 2, BusDispatch, NULL };
static DEVICE_OBJECT Lower2 = { 2, BusDispatch, NULL };

/* ------------------------------------------------------------------ */
/* Descriptors                                                        */
/* ------------------------------------------------------------------ */

static const UCHAR DevDesc[18] = {
    18, 1, 0x00, 0x02, 0, 0, 0, 64, 0x34, 0x12, 0x78, 0x56, 0x00, 0x01, 1, 2, 3, 1
};

/* A high-speed device: interface 0 with two alternates, interface 1 with
   an interrupt endpoint, interface 2 with an empty alternate 0 and an
   isochronous alternate 1. */
static const UCHAR CfgHigh[] = {
    9, 2, 110, 0, 3, 1, 0, 0x80, 50,
    9, 4, 0, 0, 2, 8, 6, 0x50, 0,
    7, 5, 0x81, 2, 0x00, 0x02, 0,
    7, 5, 0x02, 2, 0x00, 0x02, 0,
    9, 4, 0, 1, 3, 8, 6, 0x62, 0,
    7, 5, 0x81, 2, 0x00, 0x02, 0,
    7, 5, 0x02, 2, 0x00, 0x02, 0,
    7, 5, 0x83, 3, 0x08, 0x00, 4,
    9, 4, 1, 0, 1, 3, 1, 1, 0,
    7, 5, 0x84, 3, 0x10, 0x00, 10,
    9, 4, 2, 0, 0, 1, 2, 0, 0,
    9, 4, 2, 1, 2, 1, 2, 0, 0,
    7, 5, 0x85, 1, 0xC0, 0x00, 1,
    7, 5, 0x06, 1, 0xC0, 0x00, 1
};

/* A full-speed device: one interface, bulk at 64. */
static const UCHAR CfgFull[] = {
    9, 2, 32, 0, 1, 1, 0, 0x80, 50,
    9, 4, 0, 0, 2, 8, 6, 0x50, 0,
    7, 5, 0x81, 2, 0x40, 0x00, 0,
    7, 5, 0x02, 2, 0x40, 0x00, 0
};

/* A SuperSpeed device: bulk endpoints with companions (MaxStreams 4). */
static const UCHAR CfgSuper[] = {
    9, 2, 44, 0, 1, 1, 0, 0x80, 50,
    9, 4, 0, 0, 2, 8, 6, 0x62, 0,
    7, 5, 0x81, 2, 0x00, 0x04, 0,
    6, 0x30, 15, 4, 0, 0,
    7, 5, 0x02, 2, 0x00, 0x04, 0,
    6, 0x30, 15, 4, 0, 0
};

static void BusReset(const UCHAR *cfg, ULONG len)
{
    memset(&Bus, 0, sizeof(Bus));
    memset(&SBus, 0, sizeof(SBus));
    Bus.Device = DevDesc;
    Bus.Config = cfg;
    Bus.ConfigLength = len;
    Bus.HighSpeed = -1;
    Bus.SelMaxTransfer = 0xFFFFFFFFUL;
    Bus.CtlBytes = 0xFFFFFFFFUL;
    Bus.PortNt = STATUS_SUCCESS;
    Bus.CtlNt = STATUS_SUCCESS;
    Bus.CtlUsbd = USBD_STATUS_SUCCESS;
    Bus.AtOnceNt = STATUS_SUCCESS;
    Bus.AtOnceUsbd = USBD_STATUS_SUCCESS;
    AllocFailAt = 0;
    AllocSeen = 0;
}

static const UCHAR *Ep(RDCUCL_DEV *dev, ULONG ifn, ULONG alt, UCHAR addr)
{
    RDCUCL_DEV_INFO info;
    ULONG at = 0;
    int in = 0;

    if (RdcuClDevInfo(dev, &info) != RDCUCL_OK) {
        return NULL;
    }
    while (at + 2 <= info.ConfigLength) {
        const UCHAR *d = info.Config + at;
        if (d[0] < 2) {
            return NULL;
        }
        if (d[1] == 4) {
            in = (d[2] == ifn && d[3] == alt);
        } else if (d[1] == 5 && in && d[2] == addr) {
            return d;
        }
        at += d[0];
    }
    return NULL;
}

/* ------------------------------------------------------------------ */
/* The core's side                                                    */
/* ------------------------------------------------------------------ */

typedef struct {
    RDCUCL_XFER X;
    int Done;
    RDCUCL_STATUS St;
    ULONG Actual;
    int Resubmit;               /* submit again from the completion, this many times */
    RDCUCL_STATUS ResubmitSt;
    UCHAR Buf[1024];
} TX;

static int InSubmitCall;
static int InCancelCall;
static int ContextBad;

static void TDone(RDCUCL_XFER *x)
{
    TX *t = (TX *)x;

    if (InSubmitCall || InCancelCall || LocksHeld != 0) {
        ContextBad++;
    }
    t->Done++;
    t->St = x->Status;
    t->Actual = x->Actual;
    if (t->Resubmit) {
        t->Resubmit--;
        t->ResubmitSt = RdcuClXferSubmit(x);
    }
}

static void TxInit(TX *t, RDCUCL_PIPE *p, ULONG length, ULONG flags)
{
    memset(t, 0, sizeof(*t));
    t->X.Pipe = p;
    t->X.Buffer = t->Buf;
    t->X.Length = length;
    t->X.Flags = flags;
    t->X.Complete = TDone;
}

static RDCUCL_STATUS Submit(TX *t)
{
    RDCUCL_STATUS s;

    InSubmitCall++;
    s = RdcuClXferSubmit(&t->X);
    InSubmitCall--;
    return s;
}

static void Cancel(TX *t)
{
    InCancelCall++;
    RdcuClXferCancel(&t->X);
    InCancelCall--;
}

static RDCUCL_PIPE_CAPS Caps(ULONG transfers, ULONG maxlen, ULONG packets, ULONG interval)
{
    RDCUCL_PIPE_CAPS c;

    c.Transfers = transfers;
    c.MaxLength = maxlen;
    c.MaxPackets = packets;
    c.Interval = interval;
    return c;
}

static RDCUCL_DEV *BindHigh(void)
{
    RDCUCL_DEV *dev = NULL;

    BusReset(CfgHigh, sizeof(CfgHigh));
    Bus.HighSpeed = 1;
    if (RdcuClAwBind(&Lower, NULL, &dev) != RDCUCL_OK || dev == NULL) {
        Fatal("BindHigh: the bind failed");
    }
    return dev;
}

static RDCUCL_PIPE *Open(RDCUCL_DEV *dev, ULONG ifn, ULONG alt, UCHAR addr, ULONG transfers, ULONG maxlen)
{
    RDCUCL_PIPE_CAPS c = Caps(transfers, maxlen, 0, 0);
    RDCUCL_PIPE *p = NULL;

    if (RdcuClPipeOpen(dev, Ep(dev, ifn, alt, addr), &c, &p) != RDCUCL_OK) {
        Fatal("Open: the pipe did not open");
    }
    return p;
}

/* ------------------------------------------------------------------ */
/* The bind                                                           */
/* ------------------------------------------------------------------ */

static void TestBind(void)
{
    RDCUCL_DEV *dev = NULL;
    RDCUCL_DEV *dev2 = NULL;
    RDCUCL_DEV_INFO info;
    ULONG mask[8];
    long base = Allocs;
    long n;

    BusReset(CfgHigh, sizeof(CfgHigh));
    Bus.HighSpeed = 1;
    CHECK(RdcuClAwBind(&Lower, NULL, &dev) == RDCUCL_OK && dev != NULL, "bind: RDCUCL_OK");
    CHECK(Bus.Descs == 3, "bind: the device descriptor, the configuration's head, the whole");
    CHECK(Bus.Queries == 1 && Bus.Derefs == 1, "bind: the bus's USBDI interface asked once and let go");
    CHECK(Bus.Selects == 1 && Bus.SelInfos == 3 && Bus.SelBadLength == 0,
          "bind: SELECT_CONFIGURATION with the three interfaces, each of its size and pipes");
    CHECK(Bus.SelIf[0] == 0 && Bus.SelIf[1] == 1 && Bus.SelIf[2] == 2 &&
          Bus.SelAlt[0] == 0 && Bus.SelAlt[1] == 0 && Bus.SelAlt[2] == 0,
          "bind: every interface at alternate 0, in the configuration's order");
    CHECK(Bus.SelPipes[0] == 2 && Bus.SelPipes[1] == 1 && Bus.SelPipes[2] == 0,
          "bind: NumberOfPipes from the alternate's endpoints");
    CHECK(Bus.SelMaxTransfer == RDCUCL_AU_DEFAULT_TRANSFER, "bind: MaximumTransferSize 64 KB on every pipe (q604)");
    CHECK(RdcuClDevInfo(dev, &info) == RDCUCL_OK, "bind: RdcuClDevInfo");
    CHECK(info.Speed == RDCUCL_SPEED_HIGH, "bind: the bus's high speed answered");
    CHECK(memcmp(info.Device, DevDesc, 18) == 0, "bind: the device descriptor kept");
    CHECK(info.ConfigLength == sizeof(CfgHigh) && memcmp(info.Config, CfgHigh, sizeof(CfgHigh)) == 0,
          "bind: the whole configuration kept");
    CHECK(info.FirstInterface == 0 && info.InterfaceCount == 3 && info.InterfaceMask[0] == 7 &&
          info.InterfaceMask[1] == 0, "bind: every interface the set");
    n = Bus.Urbs;
    CHECK(RdcuClAwBind(&Lower, NULL, &dev2) == RDCUCL_E_PARAM && dev2 == NULL,
          "bind: a second bind of the same device object refused (q613)");
    CHECK(Bus.Urbs == n && Bus.Selects == 1, "bind: the refused bind sent nothing, the first's selection kept");
    RdcuClAwUnbind(dev);
    CHECK(Allocs == base, "bind: nothing left after the unbind");

    /* a set given */
    BusReset(CfgHigh, sizeof(CfgHigh));
    memset(mask, 0, sizeof(mask));
    mask[0] = 6;
    CHECK(RdcuClAwBind(&Lower, mask, &dev) == RDCUCL_OK, "bind: the set of interfaces 1 and 2");
    CHECK(Bus.SelInfos == 2 && Bus.SelIf[0] == 1 && Bus.SelIf[1] == 2, "bind: only the set's interfaces selected");
    (void)RdcuClDevInfo(dev, &info);
    CHECK(info.FirstInterface == 1 && info.InterfaceCount == 2 && info.InterfaceMask[0] == 6, "bind: the set answered");
    CHECK(info.Speed == RDCUCL_SPEED_HIGH, "bind: no answer of the bus, the configuration's speed (512-byte bulk)");
    CHECK(Bus.Queries == 1 && Bus.Derefs == 0, "bind: the query asked, unanswered");
    RdcuClAwUnbind(dev);
    mask[0] = 9;
    BusReset(CfgHigh, sizeof(CfgHigh));
    CHECK(RdcuClAwBind(&Lower, mask, &dev) == RDCUCL_E_PARAM && dev == NULL, "bind: a member the configuration lacks refused");
    CHECK(Bus.Selects == 0 && Allocs == base, "bind: nothing selected or left");
    mask[0] = 0;
    CHECK(RdcuClAwBind(&Lower, mask, &dev) == RDCUCL_E_PARAM, "bind: an empty set refused");

    /* failures */
    BusReset(CfgHigh, sizeof(CfgHigh));
    Bus.DescFailAt = 2;
    CHECK(RdcuClAwBind(&Lower, NULL, &dev) == RDCUCL_E_STALL && dev == NULL, "bind: a descriptor stalled, mapped");
    CHECK(Allocs == base, "bind: nothing left after a failed descriptor");
    BusReset(CfgHigh, sizeof(CfgHigh));
    Bus.SelFail = 1;
    CHECK(RdcuClAwBind(&Lower, NULL, &dev) == RDCUCL_E_PARAM && Allocs == base, "bind: a failed select, mapped, nothing left");
    for (n = 1; n <= 8; n++) {
        BusReset(CfgHigh, sizeof(CfgHigh));
        AllocFailAt = n;
        dev = NULL;
        if (RdcuClAwBind(&Lower, NULL, &dev) == RDCUCL_OK) {
            RdcuClAwUnbind(dev);
            CHECK(n > 4, "bind: an allocation that failed not seen");
        } else {
            CHECK(dev == NULL && Allocs == base, "bind: an allocation failed, nothing left");
        }
    }
    AllocFailAt = 0;
    CHECK(RdcuClAwBind(NULL, NULL, &dev) == RDCUCL_E_PARAM, "bind: no device object");
}

/* A configuration with 1024-byte bulk endpoints given at High Speed
   (record 0052, section 5): CfgHigh with its four bulk endpoints at 1024,
   as QEMU's usb-host gives a SuperSpeed drive's on a 480 Mb/s port, less
   the companions. The bus opens what the select carries, so the select
   must carry CfgHigh itself, and the core reads the same. */
static UCHAR CfgHs1024[sizeof(CfgHigh)];
static const ULONG FitAt[4] = { 22, 29, 45, 52 };

static void TestFitHigh(void)
{
    RDCUCL_DEV *dev = NULL;
    RDCUCL_DEV_INFO info;
    ULONG i;
    int ok;

    memcpy(CfgHs1024, CfgHigh, sizeof(CfgHigh));
    for (i = 0; i < 4; i++) {
        CHECK(CfgHs1024[FitAt[i] - 3] == 5 && (CfgHs1024[FitAt[i] - 1] & 3) == 2 &&
              CfgHs1024[FitAt[i]] == 0x00 && CfgHs1024[FitAt[i] + 1] == 0x02,
              "fit: the test's offsets are CfgHigh's bulk endpoints");
        CfgHs1024[FitAt[i] + 1] = 0x04;
    }

    BusReset(CfgHs1024, sizeof(CfgHs1024));
    Bus.HighSpeed = 1;
    Bus.SelExpect = CfgHigh;
    CHECK(RdcuClAwBind(&Lower, NULL, &dev) == RDCUCL_OK, "fit: High Speed bind");
    (void)RdcuClDevInfo(dev, &info);
    CHECK(info.Speed == RDCUCL_SPEED_HIGH, "fit: the bus's high speed over 1024-byte bulk");
    CHECK(Bus.Selects == 1 && Bus.SelBadLength == 0,
          "fit: the configuration selected has its bulk endpoints at 512");
    ok = info.ConfigLength == sizeof(CfgHigh) && memcmp(info.Config, CfgHigh, sizeof(CfgHigh)) == 0;
    CHECK(ok, "fit: the core reads the fitted configuration, every other byte kept");
    RdcuClAwUnbind(dev);

    /* no answer from the bus: full speed by the configuration, nothing fitted */
    BusReset(CfgHs1024, sizeof(CfgHs1024));
    CHECK(RdcuClAwBind(&Lower, NULL, &dev) == RDCUCL_OK, "fit: bind with no answer");
    (void)RdcuClDevInfo(dev, &info);
    CHECK(info.Speed == RDCUCL_SPEED_FULL && Bus.SelBadLength == 0 &&
          memcmp(info.Config, CfgHs1024, sizeof(CfgHs1024)) == 0,
          "fit: not High Speed, the configuration kept as the device gave it");
    RdcuClAwUnbind(dev);
}

static void TestSpeed(void)
{
    RDCUCL_DEV *dev = NULL;
    RDCUCL_DEV_INFO info;

    BusReset(CfgFull, sizeof(CfgFull));
    CHECK(RdcuClAwBind(&Lower, NULL, &dev) == RDCUCL_OK, "speed: full-speed bind");
    (void)RdcuClDevInfo(dev, &info);
    CHECK(info.Speed == RDCUCL_SPEED_FULL, "speed: no answer, 64-byte bulk: full");
    RdcuClAwUnbind(dev);

    BusReset(CfgFull, sizeof(CfgFull));
    Bus.HighSpeed = 1;
    (void)RdcuClAwBind(&Lower, NULL, &dev);
    (void)RdcuClDevInfo(dev, &info);
    CHECK(info.Speed == RDCUCL_SPEED_HIGH, "speed: the bus's answer over the configuration's (q603)");
    RdcuClAwUnbind(dev);

    BusReset(CfgHigh, sizeof(CfgHigh));
    Bus.HighSpeed = 0;
    (void)RdcuClAwBind(&Lower, NULL, &dev);
    (void)RdcuClDevInfo(dev, &info);
    CHECK(info.Speed == RDCUCL_SPEED_FULL, "speed: the bus's not-high over a 512-byte bulk");
    RdcuClAwUnbind(dev);

    BusReset(CfgSuper, sizeof(CfgSuper));
    Bus.HighSpeed = 0;
    (void)RdcuClAwBind(&Lower, NULL, &dev);
    (void)RdcuClDevInfo(dev, &info);
    CHECK(info.Speed == RDCUCL_SPEED_SUPER, "speed: companions answer SuperSpeed");
    CHECK(Bus.Queries == 1, "speed: a negative High Speed answer keeps the SuperSpeed inference");
    CHECK(info.Config[22] == 0x00 && info.Config[23] == 0x04,
          "fit: a SuperSpeed configuration at SuperSpeed keeps its 1024-byte bulk");
    RdcuClAwUnbind(dev);

    TestFitHigh();
}

/* ------------------------------------------------------------------ */
/* Pipes and transfers                                                */
/* ------------------------------------------------------------------ */

static void TestOpen(void)
{
    RDCUCL_DEV *dev = BindHigh();
    RDCUCL_PIPE_CAPS c;
    RDCUCL_PIPE *p = NULL;
    RDCUCL_PIPE *q = NULL;
    TX t;
    long base;

    Bus.Reverse = 1;
    (void)RdcuClIfSelect(dev, 0, 0);
    base = Allocs;
    c = Caps(2, 4096, 0, 0);
    CHECK(RdcuClPipeOpen(dev, Ep(dev, 0, 0, 0x81), &c, &p) == RDCUCL_OK && p != NULL, "open: bulk IN");
    TxInit(&t, p, 512, 0);
    CHECK(Submit(&t) == RDCUCL_OK, "open: a submit");
    CHECK(Bus.PendCount == 1 &&
          Bus.Pend[0].Urb->UrbBulkOrInterruptTransfer.PipeHandle == BusHandle(0, 0x81),
          "open: the handle of the endpoint's address, the bus's Pipes[] reversed (q612)");
    BusEnd(0, USBD_STATUS_SUCCESS, STATUS_SUCCESS, 512);
    RunDpcs();
    CHECK(RdcuClPipeOpen(dev, Ep(dev, 0, 0, 0x81), &c, &q) == RDCUCL_E_PARAM && q == NULL, "open: the same endpoint twice refused");
    CHECK(RdcuClPipeOpen(dev, Ep(dev, 0, 1, 0x83), &c, &q) == RDCUCL_E_PARAM, "open: an alternate not selected refused");
    CHECK(RdcuClPipeOpen(dev, Ep(dev, 0, 0, 0x81) + 1, &c, &q) == RDCUCL_E_PARAM, "open: not an endpoint descriptor's start");
    c = Caps(RDCUCL_AW_SLOTS_MAX + 1, 4096, 0, 0);
    CHECK(RdcuClPipeOpen(dev, Ep(dev, 0, 0, 0x02), &c, &q) == RDCUCL_E_PARAM, "open: Transfers above the slots refused");
    c = Caps(1, RDCUCL_AU_DEFAULT_TRANSFER + 1, 0, 0);
    CHECK(RdcuClPipeOpen(dev, Ep(dev, 0, 0, 0x02), &c, &q) == RDCUCL_E_PARAM, "open: MaxLength above 64 KB refused");
    c = Caps(1, 64, 0, 0);
    CHECK(RdcuClPipeOpen(dev, Ep(dev, 1, 0, 0x84), &c, &q) == RDCUCL_OK, "open: the interrupt endpoint of interface 1");
    CHECK(RdcuClPipeClose(q) == RDCUCL_OK, "open: closed");
    (void)RdcuClIfSelect(dev, 2, 1);
    c = Caps(1, 1024, 1025, 0);
    CHECK(RdcuClPipeOpen(dev, Ep(dev, 2, 1, 0x85), &c, &q) == RDCUCL_E_PARAM, "open: more than 1024 packets refused");
    AllocFailAt = AllocSeen + 3;
    c = Caps(2, 1024, 0, 0);
    CHECK(RdcuClPipeOpen(dev, Ep(dev, 0, 0, 0x02), &c, &q) == RDCUCL_E_NOMEM, "open: an allocation failed");
    AllocFailAt = 0;
    CHECK(RdcuClPipeClose(p) == RDCUCL_OK, "open: closed");
    CHECK(Allocs == base + 2, "open: nothing left of a failed open; of the two closes, their records alone until the unbind");
    CHECK(RdcuClPipeClose(p) == RDCUCL_E_PARAM, "open: a closed handle refused");
    TxInit(&t, p, 1, 0);
    CHECK(Submit(&t) == RDCUCL_E_PARAM, "open: a submit to a closed handle refused");
    RdcuClAwUnbind(dev);
}

static void TestBulk(void)
{
    RDCUCL_DEV *dev = BindHigh();
    RDCUCL_PIPE *in = Open(dev, 0, 0, 0x81, 2, 1024);
    RDCUCL_PIPE *out = Open(dev, 0, 0, 0x02, 2, 1024);
    TX a, b, c;
    PURB u;

    TxInit(&a, in, 1000, 0);
    CHECK(Submit(&a) == RDCUCL_OK, "bulk: IN accepted");
    u = Bus.Pend[0].Urb;
    CHECK(u->UrbHeader.Function == URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER &&
          u->UrbHeader.Length == sizeof(struct _URB_BULK_OR_INTERRUPT_TRANSFER),
          "bulk: BULK_OR_INTERRUPT_TRANSFER");
    CHECK(u->UrbBulkOrInterruptTransfer.TransferFlags == (USBD_TRANSFER_DIRECTION_IN | USBD_SHORT_TRANSFER_OK),
          "bulk: IN with USBD_SHORT_TRANSFER_OK (q604)");
    CHECK(u->UrbBulkOrInterruptTransfer.TransferBufferLength == 1000 &&
          u->UrbBulkOrInterruptTransfer.TransferBuffer == a.Buf, "bulk: the length and buffer");
    BusEnd(0, USBD_STATUS_SUCCESS, STATUS_SUCCESS, 300);
    CHECK(a.Done == 0, "bulk: no completion inside the bus's completion: the DPC runs it");
    RunDpcs();
    CHECK(a.Done == 1 && a.St == RDCUCL_E_SHORT && a.Actual == 300, "bulk: a short IN without SHORT_OK: E_SHORT, the bytes kept");
    TxInit(&a, in, 1000, RDCUCL_XF_SHORT_OK);
    (void)Submit(&a);
    BusEnd(0, USBD_STATUS_SUCCESS, STATUS_SUCCESS, 300);
    RunDpcs();
    CHECK(a.St == RDCUCL_OK && a.Actual == 300, "bulk: a short IN with SHORT_OK: OK");
    TxInit(&a, in, 100, 0);
    (void)Submit(&a);
    BusEnd(0, USBD_STATUS_SUCCESS, STATUS_SUCCESS, 101);
    RunDpcs();
    CHECK(a.St == RDCUCL_E_BABBLE && a.Actual == 100,
          "bulk: over-length successful IN is babble with a clamped count");
    TxInit(&a, in, 100, 0);
    (void)Submit(&a);
    BusEnd(0, USBD_STATUS_STALL_PID, STATUS_UNSUCCESSFUL, 100);
    RunDpcs();
    CHECK(a.St == RDCUCL_E_STALL && a.Actual == 100,
          "bulk: the full reported count does not turn a stall into success");
    TxInit(&a, in, 100, 0);
    (void)Submit(&a);
    BusEnd(0, USBD_STATUS_DEV_NOT_RESPONDING, STATUS_DEVICE_NOT_CONNECTED, 0);
    RunDpcs();
    CHECK(a.St == RDCUCL_E_GONE, "bulk: an error code with a device gone: E_GONE");

    /* the capacity and the resubmit from the completion */
    TxInit(&a, in, 10, 0);
    TxInit(&b, in, 10, 0);
    TxInit(&c, in, 10, 0);
    CHECK(Submit(&a) == RDCUCL_OK && Submit(&b) == RDCUCL_OK, "bulk: two accepted");
    CHECK(Submit(&c) == RDCUCL_E_BUSY, "bulk: a third refused E_BUSY");
    a.Resubmit = 1;
    BusEnd(0, USBD_STATUS_SUCCESS, STATUS_SUCCESS, 10);
    RunDpcs();
    CHECK(a.Done == 1 && a.ResubmitSt == RDCUCL_OK, "bulk: a resubmit from the completion accepted");
    CHECK(Bus.PendCount == 2, "bulk: the resubmit sent");
    BusEnd(0, USBD_STATUS_SUCCESS, STATUS_SUCCESS, 10);
    BusEnd(0, USBD_STATUS_SUCCESS, STATUS_SUCCESS, 10);
    RunDpcs();
    CHECK(a.Done == 2 && b.Done == 1, "bulk: each completed once");

    /* a stack that completes inside IoCallDriver, the DPC on another
       processor at once: the sender's hold keeps it from the submit */
    Bus.EndAtOnce = 1;
    Bus.OtherCpu = 1;
    Bus.AtOnceBytes = 10;
    TxInit(&a, out, 10, 0);
    CHECK(Submit(&a) == RDCUCL_OK && a.Done == 0, "bulk: completed at once by the stack, not inside the submit");
    RunDpcs();
    CHECK(a.Done == 1 && a.St == RDCUCL_OK && a.Actual == 10, "bulk: then completed by the DPC");
    u = (PURB)NULL;
    Bus.EndAtOnce = 0;
    Bus.OtherCpu = 0;

    /* the zero-length packet */
    TxInit(&a, out, 1024, RDCUCL_XF_ZERO_PACKET);
    (void)Submit(&a);
    CHECK(Bus.Pend[0].Urb->UrbBulkOrInterruptTransfer.TransferFlags == 0, "zlp: an OUT with no flags");
    BusEnd(0, USBD_STATUS_SUCCESS, STATUS_SUCCESS, 1024);
    RunDpcs();
    CHECK(a.Done == 0 && Bus.PendCount == 1 &&
          Bus.Pend[0].Urb->UrbBulkOrInterruptTransfer.TransferBufferLength == 0 &&
          Bus.Pend[0].Urb->UrbBulkOrInterruptTransfer.TransferBuffer == NULL,
          "zlp: a second URB of length 0 after a whole number of packets (q604)");
    BusEnd(0, USBD_STATUS_SUCCESS, STATUS_SUCCESS, 0);
    RunDpcs();
    CHECK(a.Done == 1 && a.St == RDCUCL_OK && a.Actual == 1024, "zlp: completed once, after both");
    TxInit(&a, out, 1024, RDCUCL_XF_ZERO_PACKET);
    (void)Submit(&a);
    BusEnd(0, USBD_STATUS_SUCCESS, STATUS_SUCCESS, 1024);
    RunDpcs();
    BusEnd(0, USBD_STATUS_STALL_PID, STATUS_UNSUCCESSFUL, 0);
    RunDpcs();
    CHECK(a.Done == 1 && a.St == RDCUCL_E_STALL && a.Actual == 1024, "zlp: its failure the transfer's, the data's bytes kept");
    TxInit(&a, out, 1000, RDCUCL_XF_ZERO_PACKET);
    (void)Submit(&a);
    BusEnd(0, USBD_STATUS_SUCCESS, STATUS_SUCCESS, 1000);
    RunDpcs();
    CHECK(a.Done == 1 && Bus.PendCount == 0, "zlp: none after a short last packet");
    TxInit(&a, out, 1024, RDCUCL_XF_ZERO_PACKET);
    (void)Submit(&a);
    BusEnd(0, USBD_STATUS_STALL_PID, STATUS_UNSUCCESSFUL, 0);
    RunDpcs();
    CHECK(a.Done == 1 && a.St == RDCUCL_E_STALL && Bus.PendCount == 0, "zlp: none after a failed data URB");
    CHECK(ContextBad == 0, "bulk: every completion outside the submit, the cancel and every lock");
    RdcuClAwUnbind(dev);
}

static void CancelInsideSubmit(PURB urb);
static TX *Racing;

static void CancelInsideSubmit(PURB urb)
{
    (void)urb;
    /* as on another processor, while the submit's IoCallDriver runs */
    RdcuClXferCancel(&Racing->X);
}

static void CancelAtLetGo(void)
{
    RdcuClXferCancel(&Racing->X);
}

static void ArmLetGo(PURB urb)
{
    (void)urb;
    /* the sender's first let-go of the lock after IoCallDriver: the gap
       between its look at CancelAsked and its hold let go */
    OnLetGo = CancelAtLetGo;
}

static void TestCancel(void)
{
    RDCUCL_DEV *dev = BindHigh();
    RDCUCL_PIPE *in = Open(dev, 0, 0, 0x81, 2, 1024);
    RDCUCL_PIPE *out = Open(dev, 0, 0, 0x02, 2, 1024);
    TX a, b;
    int cancels;

    /* a kept transfer, cancelled; the bus ends it later */
    TxInit(&a, in, 100, 0);
    TxInit(&b, in, 100, 0);
    (void)Submit(&a);
    (void)Submit(&b);
    Cancel(&b);
    CHECK(Bus.Cancels == 1 && Bus.Pend[1].Irp->Cancel && !Bus.Pend[0].Irp->Cancel,
          "cancel: the transfer's own IRP cancelled, not the other's (one route a transfer)");
    CHECK(b.Done == 0, "cancel: no completion inside the cancel");
    Cancel(&b);
    CHECK(Bus.Cancels == 1, "cancel: a second cancel of the same submission does nothing");
    RunDpcs();
    (void)Pump();
    RunDpcs();
    CHECK(b.Done == 1 && b.St == RDCUCL_E_CANCELLED, "cancel: 98's CANCELED with STATUS_CANCELLED: E_CANCELLED");
    CHECK(a.Done == 0, "cancel: the other transfer stays");
    Cancel(&b);
    CHECK(Bus.Cancels == 1, "cancel: of a completed transfer does nothing");
    BusEnd(0, USBD_STATUS_SUCCESS, STATUS_SUCCESS, 100);
    RunDpcs();
    CHECK(a.Done == 1 && a.St == RDCUCL_OK, "cancel: the other completes on its own");

    /* the bus ends it inside IoCancelIrp, the DPC on another processor at
       once: the cancel's hold keeps it from the cancel */
    Bus.CancelSync = 1;
    Bus.OtherCpu = 1;
    TxInit(&a, in, 100, 0);
    (void)Submit(&a);
    Cancel(&a);
    CHECK(a.Done == 0 && Bus.PendCount == 0, "cancel: ended inside IoCancelIrp, not completed inside the cancel");
    RunDpcs();
    CHECK(a.Done == 1 && a.St == RDCUCL_E_CANCELLED, "cancel: completed after the cancel let go");
    TxInit(&a, in, 100, 0);
    TxInit(&b, in, 100, 0);
    CHECK(Submit(&a) == RDCUCL_OK && Submit(&b) == RDCUCL_OK, "cancel: the slot a cancel held is free again");
    Cancel(&a);
    RunDpcs();
    Cancel(&b);
    RunDpcs();
    CHECK(a.Done == 1 && b.Done == 1, "cancel: both, each once");
    Bus.CancelSync = 0;
    Bus.OtherCpu = 0;

    /* asked while the submit's IoCallDriver runs: made by the sender */
    TxInit(&a, in, 100, 0);
    Racing = &a;
    Bus.OnSubmit = CancelInsideSubmit;
    cancels = Bus.Cancels;
    CHECK(Submit(&a) == RDCUCL_OK, "cancel: inside the submit, accepted");
    Bus.OnSubmit = NULL;
    CHECK(Bus.Cancels == cancels + 1 && Bus.PendCount == 1 && Bus.Pend[0].Irp->Cancel,
          "cancel: asked during the send, IoCancelIrp made once the IRP is the stack's");
    (void)Pump();
    RunDpcs();
    CHECK(a.Done == 1 && a.St == RDCUCL_E_CANCELLED, "cancel: the raced transfer cancelled");

    /* asked once IoCallDriver has returned, after the sender found no
       cancel asked: made by the canceller, not lost between the two */
    TxInit(&a, in, 100, 0);
    Racing = &a;
    Bus.OnSubmit = ArmLetGo;
    cancels = Bus.Cancels;
    CHECK(Submit(&a) == RDCUCL_OK, "cancel: after the send's look, accepted");
    Bus.OnSubmit = NULL;
    CHECK(OnLetGo == NULL, "cancel: after the send's look, the cancel ran");
    CHECK(Bus.Cancels == cancels + 1 && Bus.PendCount == 1 && Bus.Pend[0].Irp->Cancel,
          "cancel: asked after the send's look, IoCancelIrp made once");
    (void)Pump();
    RunDpcs();
    CHECK(a.Done == 1 && a.St == RDCUCL_E_CANCELLED, "cancel: the transfer raced after the look cancelled");

    /* asked while the data's URB waits for the DPC: no zero-length packet */
    TxInit(&a, out, 1024, RDCUCL_XF_ZERO_PACKET);
    (void)Submit(&a);
    BusEnd(0, USBD_STATUS_SUCCESS, STATUS_SUCCESS, 1024);
    Cancel(&a);
    RunDpcs();
    CHECK(a.Done == 1 && a.St == RDCUCL_E_CANCELLED && a.Actual == 1024 && Bus.PendCount == 0,
          "cancel: before the zero-length packet: none sent, cancelled, the data's bytes kept");
    /* during the zero-length packet */
    TxInit(&a, out, 1024, RDCUCL_XF_ZERO_PACKET);
    (void)Submit(&a);
    BusEnd(0, USBD_STATUS_SUCCESS, STATUS_SUCCESS, 1024);
    RunDpcs();
    Cancel(&a);
    CHECK(Bus.PendCount == 1 && Bus.Pend[0].Irp->Cancel, "cancel: the zero-length packet's IRP cancelled");
    (void)Pump();
    RunDpcs();
    CHECK(a.Done == 1 && a.St == RDCUCL_E_CANCELLED, "cancel: the transfer cancelled with it");

    /* a transfer never submitted, or of another pipe's storage */
    TxInit(&a, in, 100, 0);
    cancels = Bus.Cancels;
    Cancel(&a);
    a.X.Lower[0] = &b;
    Cancel(&a);
    CHECK(Bus.Cancels == cancels && a.Done == 0, "cancel: of a transfer the layer below does not have: nothing");
    CHECK(ContextBad == 0, "cancel: every completion outside the submit, the cancel and every lock");
    RdcuClAwUnbind(dev);
}

static void TestDrains(void)
{
    RDCUCL_DEV *dev = BindHigh();
    RDCUCL_PIPE *in = Open(dev, 0, 0, 0x81, 2, 1024);
    RDCUCL_PIPE *out = Open(dev, 0, 0, 0x02, 1, 1024);
    TX a, b, c;
    long base;

    TxInit(&a, in, 100, 0);
    TxInit(&b, in, 100, 0);
    TxInit(&c, out, 100, 0);
    (void)Submit(&a);
    (void)Submit(&b);
    (void)Submit(&c);
    a.Resubmit = 1;
    CHECK(RdcuClPipeCancel(in) == RDCUCL_OK, "pipe cancel: RDCUCL_OK");
    CHECK(Bus.Aborts == 1 && Bus.LastAbort == BusHandle(0, 0x81), "pipe cancel: ABORT_PIPE on the endpoint's handle");
    CHECK(a.Done == 1 && b.Done == 1 && a.St == RDCUCL_E_CANCELLED && b.St == RDCUCL_E_CANCELLED,
          "pipe cancel: every transfer completed cancelled before it returns");
    CHECK(a.ResubmitSt == RDCUCL_E_REFUSED, "pipe cancel: a resubmit from a completion refused E_REFUSED (the drain rule)");
    CHECK(c.Done == 0, "pipe cancel: another pipe's transfer untouched");
    TxInit(&a, in, 100, 0);
    CHECK(Submit(&a) == RDCUCL_OK, "pipe cancel: the pipe accepts again");
    Bus.IgnoreAborts = 2;
    CHECK(RdcuClPipeCancel(in) == RDCUCL_OK && a.Done == 1, "pipe cancel: ended although two aborts were not answered");
    CHECK(Bus.Aborts == 4, "pipe cancel: ABORT_PIPE sent again each slice (three)");
    CHECK(RdcuClPipeCancel(in) == RDCUCL_OK && Bus.Aborts == 4, "pipe cancel: nothing sent with nothing accepted");

    /* the reset */
    TxInit(&a, in, 100, 0);
    (void)Submit(&a);
    CHECK(RdcuClPipeReset(in) == RDCUCL_OK, "pipe reset: RDCUCL_OK");
    CHECK(a.Done == 1 && a.St == RDCUCL_E_CANCELLED, "pipe reset: the transfers completed first");
    CHECK(Bus.PipeResets == 1 && Bus.LastPipeReset == BusHandle(0, 0x81), "pipe reset: RESET_PIPE on the endpoint's handle");
    TxInit(&a, in, 100, 0);
    CHECK(Submit(&a) == RDCUCL_OK, "pipe reset: the pipe accepts again");
    BusEnd(BusOn(BusHandle(0, 0x81)), USBD_STATUS_SUCCESS, STATUS_SUCCESS, 100);
    RunDpcs();

    /* the close */
    base = Allocs;
    CHECK(RdcuClPipeClose(out) == RDCUCL_OK && c.Done == 1 && c.St == RDCUCL_E_CANCELLED, "pipe close: drained");
    CHECK(Allocs < base, "pipe close: the pipe freed");
    CHECK(RdcuClPipeCancel(out) == RDCUCL_E_PARAM && RdcuClPipeReset(out) == RDCUCL_E_PARAM, "pipe close: the handle invalid");
    CHECK(ContextBad == 0, "drains: every completion outside every lock");
    RdcuClAwUnbind(dev);
}

static void TestSelect(void)
{
    RDCUCL_DEV *dev = BindHigh();
    RDCUCL_PIPE *in = Open(dev, 0, 0, 0x81, 1, 1024);
    RDCUCL_PIPE *irq = Open(dev, 1, 0, 0x84, 1, 16);
    RDCUCL_PIPE *p = NULL;
    RDCUCL_PIPE_CAPS c = Caps(1, 64, 0, 0);
    TX a, b;
    int gen;

    TxInit(&a, in, 100, 0);
    TxInit(&b, irq, 16, 0);
    (void)Submit(&a);
    (void)Submit(&b);
    gen = Bus.Selects;
    CHECK(RdcuClIfSelect(dev, 0, 1) == RDCUCL_OK, "select: alternate 1 of interface 0");
    CHECK(a.Done == 1 && a.St == RDCUCL_E_CANCELLED, "select: the interface's pipe drained first");
    CHECK(b.Done == 0, "select: another interface's pipe untouched");
    CHECK(Bus.Selects == gen + 1 && Bus.SelInfos == 1 && Bus.SelIf[0] == 0 && Bus.SelAlt[0] == 1 &&
          Bus.SelPipes[0] == 3 && Bus.SelBadLength == 0, "select: SELECT_INTERFACE of its size and pipes");
    CHECK(Bus.SelMaxTransfer == RDCUCL_AU_DEFAULT_TRANSFER, "select: MaximumTransferSize 64 KB");
    TxInit(&a, in, 1, 0);
    CHECK(Submit(&a) == RDCUCL_E_PARAM, "select: the old pipe's handle invalid");
    CHECK(RdcuClPipeOpen(dev, Ep(dev, 0, 1, 0x83), &c, &p) == RDCUCL_OK, "select: the new alternate's endpoint opens");
    CHECK(RdcuClPipeOpen(dev, Ep(dev, 0, 0, 0x81), &c, &in) == RDCUCL_E_PARAM, "select: the old alternate's does not");
    Bus.SelNoBw = 1;
    CHECK(RdcuClIfSelect(dev, 0, 0) == RDCUCL_E_NOBW, "select: NO_BANDWIDTH: E_NOBW");
    CHECK(RdcuClPipeOpen(dev, Ep(dev, 0, 1, 0x83), &c, &p) == RDCUCL_OK, "select: the interface stays at the alternate it had");
    Bus.SelNoBw = 0;
    CHECK(RdcuClIfSelect(dev, 5, 0) == RDCUCL_E_PARAM, "select: an interface not of the set");
    CHECK(RdcuClIfSelect(dev, 0, 7) == RDCUCL_E_PARAM, "select: an alternate the interface lacks");
    BusEnd(0, USBD_STATUS_SUCCESS, STATUS_SUCCESS, 16);
    RunDpcs();
    CHECK(b.Done == 1 && b.St == RDCUCL_OK && b.Actual == 16, "select: the interrupt pipe's transfer");
    RdcuClAwUnbind(dev);
}

/* ------------------------------------------------------------------ */
/* Control transfers                                                  */
/* ------------------------------------------------------------------ */

static RDCUCL_STATUS Ctl(RDCUCL_DEV *dev, UCHAR bm, UCHAR rq, USHORT wv, USHORT wi, USHORT wl,
                         PVOID buf, ULONG len, ULONG *bytes)
{
    UCHAR s[8];

    s[0] = bm;
    s[1] = rq;
    s[2] = (UCHAR)wv;
    s[3] = (UCHAR)(wv >> 8);
    s[4] = (UCHAR)wi;
    s[5] = (UCHAR)(wi >> 8);
    s[6] = (UCHAR)wl;
    s[7] = (UCHAR)(wl >> 8);
    return RdcuClDevControl(dev, s, buf, len, 1000, bytes);
}

static void TestHandoff(void)
{
    RDCUCL_DEV *dev = BindHigh();
    RDCUCL_PIPE *pipe = Open(dev, 0, 0, 0x81, 1, 512);
    TX t;
    UCHAR buf[8];
    ULONG got;
    ULONG calls;
    ULONG pass;

    TxInit(&t, pipe, 512, 0);
    CHECK(Submit(&t) == RDCUCL_OK, "handoff: current bulk transfer sent");
    CHECK(RdcuClAwHandoff(dev, 1) == RDCUCL_E_BUSY, "handoff: refuses with a transfer owed");
    BusEnd(0, USBD_STATUS_SUCCESS, STATUS_SUCCESS, 512);
    RunDpcs();
    for (pass = 0; pass < 2; pass++) {
        CHECK(RdcuClAwHandoff(dev, 1) == RDCUCL_OK, "handoff: idle adapter closes admission");
        calls = IrpsCalled;
        TxInit(&t, pipe, 512, 0);
        CHECK(RdcuClXferSubmit(&t.X) == RDCUCL_E_REFUSED && t.Done == 0,
              "handoff: bulk attempt refuses without callback");
        CHECK(Ctl(dev, 0x80, 6, 0x0300, 0x0409, 8, buf, 8, &got) == RDCUCL_E_GONE,
              "handoff: synchronous request refuses locally");
        CHECK(IrpsCalled == calls, "handoff: no request reaches the lower stack");
        if (Bus.PendCount != 0) {
            BusEnd(0, USBD_STATUS_SUCCESS, STATUS_SUCCESS, 512);
            RunDpcs();
        }
        if (pass == 0) {
            CHECK(RdcuClAwHandoff(dev, 0) == RDCUCL_OK, "handoff: rollback reopens admission");
            TxInit(&t, pipe, 512, 0);
            calls = IrpsCalled;
            if (Submit(&t) == RDCUCL_OK) {
                BusEnd(0, USBD_STATUS_SUCCESS, STATUS_SUCCESS, 512);
                RunDpcs();
            }
            CHECK(t.Done == 1 && t.St == RDCUCL_OK && IrpsCalled == calls + 1,
                  "handoff: rollback sends on the same pipe");
        }
    }
    calls = IrpsCalled;
    RdcuClAwUnbind(dev);
    CHECK(IrpsCalled == calls, "handoff: teardown sends no lower request");
}

static void TestControl(void)
{
    RDCUCL_DEV *dev = BindHigh();
    UCHAR buf[64];
    ULONG bytes = 99;
    int ctls;
    ULONG start;

    CHECK(Ctl(dev, 0x80, 6, 0x0300, 0x0409, 64, buf, 64, &bytes) == RDCUCL_OK && bytes == 64, "control: GET_DESCRIPTOR string");
    CHECK(Bus.LastCtl.UrbHeader.Function == URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE &&
          Bus.LastCtl.UrbControlDescriptorRequest.DescriptorType == 3 &&
          Bus.LastCtl.UrbControlDescriptorRequest.Index == 0 &&
          Bus.LastCtl.UrbControlDescriptorRequest.LanguageId == 0x0409 &&
          Bus.LastCtl.UrbControlDescriptorRequest.TransferBufferLength == 64,
          "control: GET_DESCRIPTOR_FROM_DEVICE with its type, index and language (q602)");
    CHECK(Ctl(dev, 0xA1, 0xFE, 0, 0, 1, buf, 64, &bytes) == RDCUCL_OK && bytes == 1, "control: class interface IN");
    CHECK(Bus.LastCtl.UrbHeader.Function == URB_FUNCTION_CLASS_INTERFACE &&
          Bus.LastCtl.UrbControlVendorClassRequest.Request == 0xFE &&
          Bus.LastCtl.UrbControlVendorClassRequest.TransferFlags == (USBD_TRANSFER_DIRECTION_IN | USBD_SHORT_TRANSFER_OK) &&
          Bus.LastCtl.UrbControlVendorClassRequest.Index == 0, "control: CLASS_INTERFACE, IN with SHORT_OK");
    CHECK(Ctl(dev, 0x40, 0x33, 0x1234, 0x5678, 4, buf, 64, &bytes) == RDCUCL_OK, "control: vendor device OUT");
    CHECK(Bus.LastCtl.UrbHeader.Function == URB_FUNCTION_VENDOR_DEVICE &&
          Bus.LastCtl.UrbControlVendorClassRequest.Value == 0x1234 &&
          Bus.LastCtl.UrbControlVendorClassRequest.Index == 0x5678 &&
          Bus.LastCtl.UrbControlVendorClassRequest.TransferFlags == 0, "control: VENDOR_DEVICE, Value and Index");
    CHECK(Ctl(dev, 0x82, 0, 0, 0x81, 2, buf, 64, &bytes) == RDCUCL_OK && bytes == 2, "control: GET_STATUS endpoint");
    CHECK(Bus.LastCtl.UrbHeader.Function == URB_FUNCTION_GET_STATUS_FROM_ENDPOINT &&
          Bus.LastCtl.UrbControlGetStatusRequest.Index == 0x81, "control: GET_STATUS_FROM_ENDPOINT, its index");
    CHECK(Ctl(dev, 0x02, 1, 0, 0x81, 0, NULL, 0, &bytes) == RDCUCL_OK && bytes == 0, "control: CLEAR_FEATURE(ENDPOINT_HALT)");
    CHECK(Bus.LastCtl.UrbHeader.Function == URB_FUNCTION_CLEAR_FEATURE_TO_ENDPOINT &&
          Bus.LastCtl.UrbControlFeatureRequest.FeatureSelector == 0 &&
          Bus.LastCtl.UrbControlFeatureRequest.Index == 0x81, "control: CLEAR_FEATURE_TO_ENDPOINT");
    CHECK(Ctl(dev, 0x80, 8, 0, 0, 1, buf, 64, &bytes) == RDCUCL_OK &&
          Bus.LastCtl.UrbHeader.Function == URB_FUNCTION_GET_CONFIGURATION, "control: GET_CONFIGURATION");
    CHECK(Ctl(dev, 0x81, 10, 0, 2, 1, buf, 64, &bytes) == RDCUCL_OK &&
          Bus.LastCtl.UrbHeader.Function == URB_FUNCTION_GET_INTERFACE &&
          Bus.LastCtl.UrbControlGetInterfaceRequest.Interface == 2, "control: GET_INTERFACE, its interface");
    CHECK(Ctl(dev, 0x82, 12, 0, 0x85, 2, buf, 64, &bytes) == RDCUCL_OK, "control: SYNCH_FRAME");
    CHECK(Bus.LastCtl.UrbHeader.Function == URB_FUNCTION_CONTROL_TRANSFER &&
          Bus.LastCtl.UrbControlTransfer.PipeHandle == NULL &&
          Bus.LastCtl.UrbControlTransfer.TransferFlags == (USBD_TRANSFER_DIRECTION_IN | USBD_SHORT_TRANSFER_OK | 8UL) &&
          Bus.LastCtl.UrbControlTransfer.SetupPacket[0] == 0x82 && Bus.LastCtl.UrbControlTransfer.SetupPacket[1] == 12 &&
          Bus.LastCtl.UrbControlTransfer.SetupPacket[4] == 0x85 && Bus.LastCtl.UrbControlTransfer.SetupPacket[6] == 2,
          "control: CONTROL_TRANSFER on the default pipe with the SETUP packet whole (q614)");
    ctls = Bus.Ctls;
    CHECK(Ctl(dev, 0x00, 5, 9, 0, 0, NULL, 0, &bytes) == RDCUCL_E_NOT_SUPPLIED &&
          Ctl(dev, 0x00, 9, 1, 0, 0, NULL, 0, &bytes) == RDCUCL_E_NOT_SUPPLIED &&
          Ctl(dev, 0x01, 11, 1, 0, 0, NULL, 0, &bytes) == RDCUCL_E_NOT_SUPPLIED,
          "control: SET_ADDRESS, SET_CONFIGURATION, SET_INTERFACE refused");
    CHECK(Ctl(dev, 0xC0, 1, 0, 0, 65, buf, 64, &bytes) == RDCUCL_E_PARAM, "control: wLength above the length refused");
    CHECK(Bus.Ctls == ctls, "control: nothing sent for a refusal");
    {
        UCHAR setup[8] = { 0x21, 0, 0, 0, 0, 0, 12, 0 };
        BOOLEAN submitted = TRUE;

        AllocFailAt = AllocSeen + 1;
        CHECK(RdcuClDevControlEx(dev, setup, buf, 12, 1000, &bytes, &submitted) == RDCUCL_E_NOMEM &&
              !submitted && Bus.Ctls == ctls, "control: allocation refusal occurs before submission");
        AllocFailAt = 0;
        Bus.CtlNt = STATUS_INSUFFICIENT_RESOURCES;
        Bus.CtlUsbd = (LONG)RDCUCL_AU_US_NO_MEMORY;
        CHECK(RdcuClDevControlEx(dev, setup, buf, 12, 1000, &bytes, &submitted) == RDCUCL_E_NOMEM &&
              submitted && Bus.Ctls == ctls + 1, "control: accepted IRP completes with the same NOMEM status");
        Bus.CtlNt = STATUS_SUCCESS;
        Bus.CtlUsbd = USBD_STATUS_SUCCESS;
    }
    Bus.CtlBytes = 17;
    CHECK(Ctl(dev, 0xC0, 1, 0, 0, 16, buf, 64, &bytes) == RDCUCL_E_BABBLE && bytes == 0,
          "control: an IN count above wLength is babble with zero bytes");
    CHECK(Ctl(dev, 0x80, 6, 0x0300, 0x0409, 16, buf, 64, &bytes) == RDCUCL_E_BABBLE && bytes == 0,
          "control: a descriptor IN count above wLength is babble with zero bytes");
    CHECK(Ctl(dev, 0xA1, 0xFE, 0, 0, 16, buf, 64, &bytes) == RDCUCL_E_BABBLE && bytes == 0,
          "control: a class IN count above wLength is babble with zero bytes");
    Bus.CtlNt = STATUS_UNSUCCESSFUL;
    Bus.CtlUsbd = USBD_STATUS_DATA_UNDERRUN;
    CHECK(Ctl(dev, 0xC0, 1, 0, 0, 16, buf, 64, &bytes) == RDCUCL_E_BABBLE && bytes == 0,
          "control: a short IN with an over-length count is babble with zero bytes");
    Bus.CtlBytes = 15;
    CHECK(Ctl(dev, 0xC0, 1, 0, 0, 16, buf, 64, &bytes) == RDCUCL_E_SHORT && bytes == 15,
          "control: an in-range short IN keeps its count");
    Bus.CtlBytes = 17;
    Bus.CtlUsbd = USBD_STATUS_STALL_PID;
    CHECK(Ctl(dev, 0xC0, 1, 0, 0, 16, buf, 64, &bytes) == RDCUCL_E_STALL && bytes == 0,
          "control: an over-length count is zero on other IN errors");
    Bus.CtlNt = STATUS_SUCCESS;
    Bus.CtlUsbd = USBD_STATUS_SUCCESS;
    Bus.CtlBytes = 200;
    CHECK(Ctl(dev, 0x40, 0x33, 0, 0, 16, buf, 64, &bytes) == RDCUCL_OK && bytes == 16,
          "control: an OUT count held at wLength");
    Bus.CtlBytes = 16;
    CHECK(Ctl(dev, 0xC0, 1, 0, 0, 16, buf, 64, &bytes) == RDCUCL_OK && bytes == 16, "control: an IN count at wLength");
    Bus.CtlBytes = 0xFFFFFFFFUL;
    Bus.CtlUsbd = USBD_STATUS_STALL_PID;
    Bus.CtlNt = STATUS_UNSUCCESSFUL;
    CHECK(Ctl(dev, 0xC0, 1, 0, 0, 16, buf, 64, &bytes) == RDCUCL_E_STALL, "control: a stall mapped");
    Bus.CtlUsbd = USBD_STATUS_SUCCESS;
    Bus.CtlNt = STATUS_SUCCESS;
    Bus.HoldControl = 1;
    start = (ULONG)(Now / 10000);
    CHECK(Ctl(dev, 0xC0, 1, 0, 0, 16, buf, 64, &bytes) == RDCUCL_E_TIMEOUT, "control: not answered: E_TIMEOUT (q601)");
    CHECK((ULONG)(Now / 10000) - start == 1000, "control: at the timeout asked");
    CHECK(Bus.PendCount == 0 && Bus.Cancels == 1, "control: its IRP cancelled and waited for");
    Bus.HoldControl = 0;
    RdcuClAwUnbind(dev);
}

/* ------------------------------------------------------------------ */
/* The device reset                                                   */
/* ------------------------------------------------------------------ */

static struct {
    RDCUCL_DEV *Dev;
    RDCUCL_PIPE *In;
    RDCUCL_PIPE *Opened;
    int Begins, Restores, Ends;
    RDCUCL_STATUS EndResult;
    RDCUCL_STATUS RestoreAnswer;
    RDCUCL_STATUS CtlInBegin, CancelInBegin, SelectInRestore, OpenInRestore, SubmitInRestore, ResetInEntry;
    RDCUCL_STATUS FrameInBegin, FrameInRestore, FrameInEnd;
    int PipesAtBegin;
} R;

static void RBegin(PVOID ctx)
{
    ULONG bytes;
    TX t;

    (void)ctx;
    R.Begins++;
    TxInit(&t, R.In, 1, 0);
    R.PipesAtBegin = (RdcuClXferSubmit(&t.X) == RDCUCL_E_REFUSED);
    R.CtlInBegin = Ctl(R.Dev, 0x80, 0, 0, 0, 2, &bytes, 4, &bytes);
    R.CancelInBegin = RdcuClPipeCancel(R.In);
    R.ResetInEntry = RdcuClDevReset(R.Dev, RDCUCL_RESET_PORT);
    R.FrameInBegin = RdcuClBusFrame(R.Dev, &bytes);
}

static RDCUCL_STATUS RRestore(PVOID ctx)
{
    RDCUCL_PIPE_CAPS c = Caps(1, 512, 0, 0);
    TX t;
    ULONG f;

    (void)ctx;
    R.Restores++;
    R.FrameInRestore = RdcuClBusFrame(R.Dev, &f);
    R.SelectInRestore = RdcuClIfSelect(R.Dev, 0, 0);
    R.OpenInRestore = RdcuClPipeOpen(R.Dev, Ep(R.Dev, 0, 0, 0x81), &c, &R.Opened);
    TxInit(&t, R.Opened, 1, 0);
    R.SubmitInRestore = RdcuClXferSubmit(&t.X);
    return R.RestoreAnswer;
}

static void REnd(PVOID ctx, RDCUCL_STATUS result)
{
    ULONG f;

    (void)ctx;
    R.Ends++;
    R.EndResult = result;
    R.FrameInEnd = RdcuClBusFrame(R.Dev, &f);
}

static KEVENT PipeResetEntered, PipeResetRelease, PipeResetReturned;

static NTSTATUS WaitResetOverlap(PVOID object)
{
    LARGE_INTEGER timeout;

    timeout.QuadPart = -10000000;
    return KeWaitForSingleObject(object, Executive, KernelMode, FALSE, &timeout);
}

static void PausePipeReset(void)
{
    KeSetEvent(&PipeResetEntered, 0, FALSE);
    CHECK(WaitResetOverlap(&PipeResetRelease) == STATUS_SUCCESS, "overlap: release the pipe reset");
}

static void RunPipeReset(PVOID ctx)
{
    CHECK(RdcuClPipeReset((RDCUCL_PIPE *)ctx) == RDCUCL_OK, "overlap: pipe reset returns");
    KeSetEvent(&PipeResetReturned, 0, FALSE);
    (void)PsTerminateSystemThread(STATUS_SUCCESS);
}

static void CheckResetDrain(PVOID ctx)
{
    TX t;

    KeSetEvent(&PipeResetRelease, 0, FALSE);
    if (WaitResetOverlap(&PipeResetReturned) != STATUS_SUCCESS) {
        CHECK(0, "overlap: the pipe reset returned during ResetBegin");
        return;
    }
    TxInit(&t, (RDCUCL_PIPE *)ctx, 1, 0);
    if (RdcuClXferSubmit(&t.X) != RDCUCL_E_REFUSED) {
        CHECK(0, "overlap: the old pipe still refuses submissions inside ResetBegin");
        (void)RdcuClPipeCancel(t.X.Pipe);
    }
}

static void TestResetOverlap(void)
{
    static const RDCUCL_AW_RESET_OPS ops = { CheckResetDrain, NULL, NULL };
    RDCUCL_DEV *dev = BindHigh();
    RDCUCL_PIPE *pipe = Open(dev, 0, 0, 0x81, 1, 512);
    HANDLE h;
    PVOID obj = NULL;
    int real = ThReal;

    KeInitializeEvent(&PipeResetEntered, NotificationEvent, FALSE);
    KeInitializeEvent(&PipeResetRelease, NotificationEvent, FALSE);
    KeInitializeEvent(&PipeResetReturned, NotificationEvent, FALSE);
    CHECK(RdcuClAwSetReset(dev, &ops, pipe) == RDCUCL_OK, "overlap: install reset entry");
    ThReal = 1;
    OnPipeReset = PausePipeReset;
    if (PsCreateSystemThread(&h, 0, NULL, NULL, NULL, RunPipeReset, pipe) != STATUS_SUCCESS ||
        ObReferenceObjectByHandle(h, 0, NULL, 0, &obj, NULL) != STATUS_SUCCESS)
        Fatal("overlap: pipe reset thread could not start");
    (void)ZwClose(h);
    if (WaitResetOverlap(&PipeResetEntered) == STATUS_SUCCESS) {
        OnPipeReset = NULL;
        CHECK(RdcuClDevReset(dev, RDCUCL_RESET_PORT) == RDCUCL_OK, "overlap: device reset returns");
    } else {
        OnPipeReset = NULL;
        CHECK(0, "overlap: the pipe reset reached the bus");
    }
    KeSetEvent(&PipeResetRelease, 0, FALSE);
    if (WaitResetOverlap(obj) != STATUS_SUCCESS) {
        CHECK(0, "overlap: join the pipe reset thread");
        Fatal("overlap: the pipe reset thread still owns the pipe");
    }
    ObDereferenceObject(obj);
    ThReal = real;
    RdcuClAwUnbind(dev);
}

static const RDCUCL_AW_RESET_OPS ROps = { RBegin, RRestore, REnd };
static const RDCUCL_AW_RESET_OPS RBad = { RBegin, RRestore, NULL };

static void TestReset(void)
{
    RDCUCL_DEV *dev = BindHigh();
    TX a, b;
    int sel;
    ULONG bytes;

    memset(&R, 0, sizeof(R));
    R.Dev = dev;
    R.In = Open(dev, 0, 0, 0x81, 1, 512);
    CHECK(RdcuClAwSetReset(dev, &RBad, NULL) == RDCUCL_E_PARAM, "reset: a restore without an end refused");
    CHECK(RdcuClAwSetReset(dev, &ROps, NULL) == RDCUCL_OK, "reset: the entries given");
    TxInit(&a, R.In, 100, 0);
    (void)Submit(&a);
    sel = Bus.Selects;
    CHECK(RdcuClDevReset(dev, RDCUCL_RESET_PORT) == RDCUCL_OK, "reset: RDCUCL_OK");
    CHECK(R.Begins == 1 && R.Restores == 1 && R.Ends == 1 && R.EndResult == RDCUCL_OK, "reset: begin, restore, end, once each");
    CHECK(R.PipesAtBegin, "reset: a submit refused E_REFUSED at the begin (the gate)");
    CHECK(R.CtlInBegin == RDCUCL_E_BUSY, "reset: another operation answers E_BUSY inside the begin");
    CHECK(R.CancelInBegin == RDCUCL_OK, "reset: the function's own pipe cancel passes the gate");
    CHECK(R.ResetInEntry == RDCUCL_E_BUSY, "reset: a reset from an entry answers E_BUSY");
    CHECK(R.FrameInBegin == RDCUCL_E_BUSY && R.FrameInRestore == RDCUCL_E_BUSY && R.FrameInEnd == RDCUCL_OK,
          "reset: the frame query E_BUSY in steps 1 and 2, answered in step 3");
    CHECK(a.Done == 1 && a.St == RDCUCL_E_CANCELLED, "reset: every transfer completed first, cancelled");
    CHECK(Bus.PortResets == 1, "reset: IOCTL_INTERNAL_USB_RESET_PORT");
    CHECK(Bus.Selects == sel + 2, "reset: the configuration selected again, then the restore's interface");
    CHECK(R.SelectInRestore == RDCUCL_OK && R.OpenInRestore == RDCUCL_OK, "reset: the restore selects and opens");
    CHECK(R.SubmitInRestore == RDCUCL_E_REFUSED, "reset: a pipe opened by the restore refuses until the end");
    /* the old record stays until the unbind: never the restored pipe */
    TxInit(&b, R.In, 1, 0);
    CHECK(R.In != R.Opened && Submit(&b) == RDCUCL_E_PARAM, "reset: the old pipe invalid after it, never the new one");
    TxInit(&b, R.Opened, 100, 0);
    CHECK(Submit(&b) == RDCUCL_OK, "reset: the restored pipe accepts after the end");
    CHECK(Bus.Pend[0].Urb->UrbBulkOrInterruptTransfer.PipeHandle == BusHandle(0, 0x81) && Bus.Gen == 2,
          "reset: the handle of the new selection");
    BusEnd(0, USBD_STATUS_SUCCESS, STATUS_SUCCESS, 100);
    RunDpcs();
    CHECK(Ctl(dev, 0x80, 0, 0, 0, 2, &bytes, 4, &bytes) == RDCUCL_OK, "reset: operations pass again after it");
    R.In = R.Opened;

    /* a restore that fails */
    R.RestoreAnswer = RDCUCL_E_IO;
    CHECK(RdcuClDevReset(dev, RDCUCL_RESET_PORT) == RDCUCL_E_IO && R.EndResult == RDCUCL_E_IO, "reset: a restore's failure the result");
    R.In = R.Opened;
    R.RestoreAnswer = RDCUCL_OK;
    (void)RdcuClPipeClose(R.Opened);

    /* the port reset fails: no restore */
    R.In = NULL;
    R.Restores = 0;
    Bus.PortNt = STATUS_NO_SUCH_DEVICE;
    CHECK(RdcuClDevReset(dev, RDCUCL_RESET_PORT) == RDCUCL_E_GONE, "reset: the port gone: E_GONE");
    CHECK(R.Restores == 0 && R.EndResult == RDCUCL_E_GONE, "reset: no restore, the end told");
    Bus.PortNt = STATUS_SUCCESS;

    /* a cycle */
    R.Ends = 0;
    CHECK(RdcuClDevReset(dev, RDCUCL_RESET_CYCLE) == RDCUCL_OK && Bus.Cycles == 1, "reset: a cycle: IOCTL_INTERNAL_USB_CYCLE_PORT");
    CHECK(R.Restores == 0 && R.Ends == 1, "reset: a cycle restores nothing, its end told");
    CHECK(RdcuClDevReset(dev, 3) == RDCUCL_E_PARAM, "reset: another kind refused");
    CHECK(RdcuClAwSetReset(dev, NULL, NULL) == RDCUCL_OK, "reset: no entries");
    CHECK(RdcuClDevReset(dev, RDCUCL_RESET_PORT) == RDCUCL_OK, "reset: with no entries");
    CHECK(ContextBad == 0, "reset: every completion outside every lock");
    RdcuClAwUnbind(dev);
}

/* ------------------------------------------------------------------ */
/* Isochronous, streams, values, the unbind                           */
/* ------------------------------------------------------------------ */

static void TestIso(void)
{
    RDCUCL_DEV *dev = BindHigh();
    RDCUCL_PIPE *p = NULL;
    RDCUCL_PIPE_CAPS c = Caps(1, 1024, 4, 0);
    RDCUCL_ISO_PACKET pk[3];
    TX a;
    PURB u;

    (void)RdcuClIfSelect(dev, 2, 1);
    CHECK(RdcuClPipeOpen(dev, Ep(dev, 2, 1, 0x85), &c, &p) == RDCUCL_OK, "iso: IN pipe");
    TxInit(&a, p, 300, RDCUCL_XF_ISO_ASAP);
    pk[0].Offset = 0;
    pk[0].Length = 100;
    pk[1].Offset = 100;
    pk[1].Length = 100;
    pk[2].Offset = 200;
    pk[2].Length = 100;
    a.X.Packets = pk;
    a.X.PacketCount = 3;
    a.X.StartFrame = 77;
    CHECK(Submit(&a) == RDCUCL_OK, "iso: accepted");
    u = Bus.Pend[0].Urb;
    CHECK(u->UrbHeader.Function == URB_FUNCTION_ISOCH_TRANSFER &&
          u->UrbHeader.Length == sizeof(struct _URB_ISOCH_TRANSFER) + 2 * sizeof(USBD_ISO_PACKET_DESCRIPTOR),
          "iso: ISOCH_TRANSFER of its packets' size");
    CHECK(u->UrbIsochronousTransfer.TransferFlags ==
          (USBD_TRANSFER_DIRECTION_IN | USBD_SHORT_TRANSFER_OK | USBD_START_ISO_TRANSFER_ASAP),
          "iso: IN, SHORT_OK, ASAP");
    CHECK(u->UrbIsochronousTransfer.NumberOfPackets == 3 && u->UrbIsochronousTransfer.IsoPacket[1].Offset == 100 &&
          u->UrbIsochronousTransfer.IsoPacket[2].Offset == 200 && u->UrbIsochronousTransfer.StartFrame == 0,
          "iso: the offsets, no start frame with ASAP");
    u->UrbIsochronousTransfer.IsoPacket[0].Length = 100;
    u->UrbIsochronousTransfer.IsoPacket[0].Status = USBD_STATUS_SUCCESS;
    u->UrbIsochronousTransfer.IsoPacket[1].Length = 40;
    u->UrbIsochronousTransfer.IsoPacket[1].Status = USBD_STATUS_SUCCESS;
    u->UrbIsochronousTransfer.IsoPacket[2].Length = 0;
    u->UrbIsochronousTransfer.IsoPacket[2].Status = (LONG)0xC0000001L;
    u->UrbIsochronousTransfer.StartFrame = 4321;
    BusEnd(0, USBD_STATUS_SUCCESS, STATUS_SUCCESS, 0);
    RunDpcs();
    CHECK(a.Done == 1 && a.Actual == 140 && pk[0].Actual == 100 && pk[1].Actual == 40 &&
          pk[0].Status == RDCUCL_OK && pk[2].Status == RDCUCL_E_IO, "iso: each packet's answer, the bytes summed");
    CHECK(a.X.StartFrame == 4321, "iso: the frame the stack placed it at given back (draft 0.3)");
    /* draft 0.3: refused for its start frame, and lost whole */
    TxInit(&a, p, 300, RDCUCL_XF_ISO_ASAP);
    a.X.Packets = pk;
    a.X.PacketCount = 3;
    CHECK(Submit(&a) == RDCUCL_OK, "iso: accepted again");
    u = Bus.Pend[0].Urb;
    u->UrbIsochronousTransfer.IsoPacket[0].Length = 0;
    u->UrbIsochronousTransfer.IsoPacket[0].Status = USBD_STATUS_BAD_START_FRAME;
    u->UrbIsochronousTransfer.IsoPacket[1].Length = 0;
    u->UrbIsochronousTransfer.IsoPacket[1].Status = USBD_STATUS_BAD_START_FRAME;
    u->UrbIsochronousTransfer.IsoPacket[2].Length = 0;
    u->UrbIsochronousTransfer.IsoPacket[2].Status = USBD_STATUS_BAD_START_FRAME;
    u->UrbIsochronousTransfer.StartFrame = 99;
    BusEnd(0, USBD_STATUS_BAD_START_FRAME, STATUS_UNSUCCESSFUL, 0);
    RunDpcs();
    CHECK(a.Done == 1 && a.St == RDCUCL_E_BAD_FRAME && a.Actual == 0 && pk[1].Status == RDCUCL_E_BAD_FRAME &&
          a.X.StartFrame == 99, "iso: a start frame refused, E_BAD_FRAME (draft 0.3)");
    TxInit(&a, p, 300, RDCUCL_XF_ISO_ASAP);
    a.X.Packets = pk;
    a.X.PacketCount = 3;
    CHECK(Submit(&a) == RDCUCL_OK, "iso: accepted a third time");
    u = Bus.Pend[0].Urb;
    u->UrbIsochronousTransfer.IsoPacket[0].Length = 60;
    u->UrbIsochronousTransfer.IsoPacket[0].Status = USBD_STATUS_SUCCESS;
    u->UrbIsochronousTransfer.IsoPacket[1].Length = 0;
    u->UrbIsochronousTransfer.IsoPacket[1].Status = USBD_STATUS_DEV_NOT_RESPONDING;
    u->UrbIsochronousTransfer.IsoPacket[2].Length = 0;
    u->UrbIsochronousTransfer.IsoPacket[2].Status = USBD_STATUS_DEV_NOT_RESPONDING;
    BusEnd(0, USBD_STATUS_ISOCH_REQUEST_FAILED, STATUS_UNSUCCESSFUL, 0);
    RunDpcs();
    CHECK(a.Done == 1 && a.St == RDCUCL_E_IO && a.Actual == 0 && pk[0].Status == RDCUCL_E_IO &&
          pk[0].Actual == 0 && pk[2].Status != RDCUCL_OK,
          "iso: a transfer that did not run delivers no packet (draft 0.3)");
    TxInit(&a, p, 300, 0);
    pk[1].Offset = 120;
    a.X.Packets = pk;
    a.X.PacketCount = 3;
    CHECK(Submit(&a) == RDCUCL_E_PARAM && Bus.PendCount == 0, "iso: packets not back to back refused (q605)");
    pk[1].Offset = 100;
    a.X.StartFrame = 77;
    CHECK(Submit(&a) == RDCUCL_OK && Bus.Pend[0].Urb->UrbIsochronousTransfer.StartFrame == 77 &&
          Bus.Pend[0].Urb->UrbIsochronousTransfer.TransferFlags == (USBD_TRANSFER_DIRECTION_IN | USBD_SHORT_TRANSFER_OK),
          "iso: the start frame without ASAP");
    RdcuClAwUnbind(dev);
    CHECK(a.Done == 1 && a.St == RDCUCL_E_CANCELLED, "iso: the unbind drains it");
}

#ifdef RDCUAU_START_TRACE
static ULONG IsoTraceLines;
static ULONG IsoTraceExpected[9][4];

void RdcuClStartTrace(const char *stage, ULONG a, ULONG b, ULONG c, ULONG d)
{
    const ULONG *expected;
    const char *label;

    if (strncmp(stage, "iso in ", 7) != 0) {
        return;
    }
    CHECK(InDpc && LocksHeld == 0, "iso trace: called in the DPC without a lock");
    if (IsoTraceLines >= 9) {
        Fatal("iso trace: too many lines from one completion");
    }
    label = IsoTraceLines == 0 ? "iso in frame packets bytes errors" :
                                "iso in index offset bytes status";
    expected = IsoTraceExpected[IsoTraceLines++];
    CHECK(strcmp(stage, label) == 0 && a == expected[0] && b == expected[1] &&
          c == expected[2] && d == expected[3], "iso trace: raw header and packet fields");
}
#endif

static void TestIsoCaptureCadence(void)
{
    RDCUCL_DEV *dev = NULL;
    RDCUCL_PIPE *pipe = NULL, *out = NULL;
    RDCUCL_PIPE_CAPS caps = Caps(1, 2048, 8, 0);
    RDCUCL_ISO_PACKET packets[8];
    UCHAR config[sizeof(CfgHigh)], buffer[2048];
    static const ULONG lengths[8] = {92, 100, 96, 96, 100, 92, 96, 100};
    static const struct {
        ULONG Count;
        ULONG Total;
        BOOLEAN AlternateZeros;
        BOOLEAN AllEmpty;
        BOOLEAN Out;
        BOOLEAN Failed;
        ULONG TraceLines;
    } cases[] = {
        {8, 772, FALSE, FALSE, FALSE, FALSE, 9},
        {8, 384, TRUE,  FALSE, FALSE, FALSE, 9},
#ifdef RDCUAU_START_TRACE
        {8,   0, FALSE, TRUE,  FALSE, FALSE, 0},
        {7, 672, FALSE, FALSE, FALSE, FALSE, 0},
        {8, 2048, FALSE, FALSE, TRUE,  FALSE, 0},
        {8,   0, FALSE, FALSE, FALSE, TRUE,  0},
        {8, 772, FALSE, FALSE, FALSE, FALSE, 9},
        {8, 384, TRUE,  FALSE, FALSE, FALSE, 9},
        {8, 772, FALSE, FALSE, FALSE, FALSE, 0},
#endif
    };
    ULONG i, pass;
    TX t;

    memcpy(config, CfgHigh, sizeof(config));
    config[sizeof(config) - 10] = 0;   /* IN maximum packet: 256 bytes */
    config[sizeof(config) - 9] = 1;
    config[sizeof(config) - 8] = 3;    /* two polls each millisecond */
#ifdef RDCUAU_START_TRACE
    config[sizeof(config) - 3] = 0;   /* OUT maximum packet: 256 bytes */
    config[sizeof(config) - 2] = 1;
#endif
    BusReset(config, sizeof(config));
    Bus.HighSpeed = 1;
    if (RdcuClAwBind(&Lower, NULL, &dev) != RDCUCL_OK || dev == NULL) {
        Fatal("iso capture cadence: the bind failed");
    }
    if (RdcuClIfSelect(dev, 2, 1) != RDCUCL_OK ||
        RdcuClPipeOpen(dev, Ep(dev, 2, 1, 0x85), &caps, &pipe) != RDCUCL_OK) {
        Fatal("iso capture cadence: the pipe did not open");
    }
#ifdef RDCUAU_START_TRACE
    if (RdcuClPipeOpen(dev, Ep(dev, 2, 1, 0x06), &caps, &out) != RDCUCL_OK) {
        Fatal("iso trace: the OUT pipe did not open");
    }
#endif

    for (pass = 0; pass < sizeof(cases) / sizeof(cases[0]); pass++) {
        struct _URB_ISOCH_TRANSFER *u;
        ULONG count = cases[pass].Count;
        ULONG frame = 4321 + 4 * pass;
        RDCUCL_STATUS status = cases[pass].Failed ? RDCUCL_E_BAD_FRAME : RDCUCL_OK;
        ULONG actual[8];

        TxInit(&t, cases[pass].Out ? out : pipe, 256 * count, RDCUCL_XF_ISO_ASAP);
        t.X.Buffer = buffer;
        t.X.Packets = packets;
        t.X.PacketCount = count;
        for (i = 0; i < count; i++) {
            packets[i].Offset = 256 * i;
            packets[i].Length = 256;
        }
        if (Submit(&t) != RDCUCL_OK) {
            Fatal("iso capture cadence: the submit failed");
        }
        u = &Bus.Pend[0].Urb->UrbIsochronousTransfer;
        CHECK(u->NumberOfPackets == count && u->TransferBufferLength == 256 * count,
              "iso capture cadence: packet descriptors submitted");
        u->StartFrame = frame;
#ifdef RDCUAU_START_TRACE
        IsoTraceLines = 0;
        u->TransferBufferLength = cases[pass].Total;
        IsoTraceExpected[0][0] = frame;
        IsoTraceExpected[0][1] = count;
        IsoTraceExpected[0][2] = cases[pass].Total;
        IsoTraceExpected[0][3] = 0;
#endif
        for (i = 0; i < count; i++) {
            ULONG length = cases[pass].AllEmpty || (cases[pass].AlternateZeros && (i & 1)) ? 0 : lengths[i];

            CHECK(u->IsoPacket[i].Offset == 256 * i,
                  "iso capture cadence: each poll has its own buffer offset");
            u->IsoPacket[i].Length = length;
            u->IsoPacket[i].Status = USBD_STATUS_SUCCESS;
            actual[i] = cases[pass].Failed ? 0 : (cases[pass].Out ? 256 : length);
#ifdef RDCUAU_START_TRACE
            IsoTraceExpected[i + 1][0] = i;
            IsoTraceExpected[i + 1][1] = 256 * i;
            IsoTraceExpected[i + 1][2] = length;
            IsoTraceExpected[i + 1][3] = USBD_STATUS_SUCCESS;
#endif
        }
        if (cases[pass].Failed) {
            BusEnd(0, USBD_STATUS_BAD_START_FRAME, STATUS_UNSUCCESSFUL, 0);
        } else {
            BusEnd(0, USBD_STATUS_SUCCESS, STATUS_SUCCESS, 0);
        }
        RunDpcs();
#ifdef RDCUAU_START_TRACE
        CHECK(IsoTraceLines == cases[pass].TraceLines, "iso trace: only four successful IN completions with eight packets and payload");
#endif
        for (i = 0; i < count; i++) {
            CHECK(packets[i].Status == status && packets[i].Actual == actual[i],
                  "iso capture cadence: packet result");
        }
        CHECK(t.Done == 1 && t.St == status && t.Actual == cases[pass].Total &&
              t.X.StartFrame == frame, "iso capture cadence: completion carries the expected bytes and frame");
    }
    RdcuClAwUnbind(dev);
}

/* Draft 0.3's bus frame query over GET_CURRENT_FRAME_NUMBER (record 0031,
   section 14). */
static void TestFrame(void)
{
    RDCUCL_DEV *dev = BindHigh();
    ULONG f = 1;
    int urbs;

    Bus.Frame = 0xFFFFFFFEUL;
    CHECK(RdcuClBusFrame(dev, &f) == RDCUCL_OK && f == 0xFFFFFFFEUL && Bus.FrameReqs == 1,
          "frame: GET_CURRENT_FRAME_NUMBER sent, its FrameNumber answered");
    CHECK(Bus.SelBadLength == 0, "frame: the URB of its own length");
    urbs = Bus.Urbs;
    CHECK(RdcuClBusFrame(dev, NULL) == RDCUCL_E_PARAM && Bus.Urbs == urbs, "frame: no place for it, nothing sent");
    f = 1;
    CHECK(RdcuClBusFrame(NULL, &f) == RDCUCL_E_PARAM && f == 0 && Bus.Urbs == urbs,
          "frame: no function, nothing sent");
    Bus.FrameUsbd = USBD_STATUS_INVALID_URB_FUNCTION;
    f = 1;
    CHECK(RdcuClBusFrame(dev, &f) == RDCUCL_E_NOT_SUPPLIED && f == 0,
          "frame: a stack that does not take it: E_NOT_SUPPLIED, the frame 0");
    Bus.FrameUsbd = 0;
    CHECK(Bus.PendCount == 0, "frame: nothing left with the bus");
    RdcuClAwUnbind(dev);
}

static void TestStreamsAndValues(void)
{
    RDCUCL_DEV *dev = BindHigh();
    RDCUCL_PIPE *in = Open(dev, 0, 0, 0x81, 1, 512);
    RDCUCL_PIPE *set[1];
    RDCUCL_STREAMS ans;
    ULONG streams = 9;
    ULONG flags = 9;
    ULONG v = 0;

    set[0] = in;
    CHECK(RdcuClStreamsQuery(set, 1, &streams, &flags) == RDCUCL_OK && streams == 0 && flags == 0,
          "streams: 0 at high speed, the bus not asked (q1073)");
    CHECK(SBus.V1Queries == 0, "streams: no V1 query below SuperSpeed");
    CHECK(RdcuClStreamsOpen(set, 1, 4, 0, &ans) == RDCUCL_E_NOT_SUPPLIED, "streams: the open not supplied at high speed");
    CHECK(RdcuClStreamsClose(set, 1) == RDCUCL_E_PARAM, "streams: none to close");
    CHECK(RdcuClStreamsQuery(set, 0, &streams, &flags) == RDCUCL_E_PARAM, "streams: an empty set refused");
    CHECK(RdcuClDevQuery(dev, RDCUCL_Q_MAX_TRANSFER, &v) == RDCUCL_OK && v == RDCUCL_AU_DEFAULT_TRANSFER, "query: the largest transfer");
    CHECK(RdcuClDevQuery(dev, RDCUCL_Q_MAX_CONTROL, &v) == RDCUCL_OK && v == RDCUCL_AU_MAX_CONTROL, "query: the largest data stage");
    CHECK(RdcuClDevQuery(dev, RDCUCL_Q_RESUME_STATE, &v) == RDCUCL_E_NOT_SUPPLIED, "query: no resume state");
    CHECK(RdcuClVersion() == RDCUCL_CONTRACT_VERSION, "version");
    RdcuClAwUnbind(dev);
}

/* ------------------------------------------------------------------ */
/* Streams through the bus (record 0031, section 16)                  */
/* ------------------------------------------------------------------ */

/* A SuperSpeed UAS device: alternate 0 Bulk-Only (companions with no
   streams), alternate 1 UAS, its command pipe with none and its status,
   data-in and data-out pipes with 2^5. */
static const UCHAR CfgUas[] = {
    9, 2, 105, 0, 1, 1, 0, 0x80, 50,
    9, 4, 0, 0, 2, 8, 6, 0x50, 0,
    7, 5, 0x81, 2, 0x00, 0x04, 0, 6, 0x30, 15, 0, 0, 0,
    7, 5, 0x02, 2, 0x00, 0x04, 0, 6, 0x30, 15, 0, 0, 0,
    9, 4, 0, 1, 4, 8, 6, 0x62, 0,
    7, 5, 0x01, 2, 0x00, 0x04, 0, 6, 0x30, 0, 0, 0, 0,
    7, 5, 0x82, 2, 0x00, 0x04, 0, 6, 0x30, 15, 5, 0, 0,
    7, 5, 0x83, 2, 0x00, 0x04, 0, 6, 0x30, 15, 5, 0, 0,
    7, 5, 0x04, 2, 0x00, 0x04, 0, 6, 0x30, 15, 5, 0, 0
};

/* The same at SuperSpeed with no stream endpoint at all. */
static const UCHAR CfgSuperNone[] = {
    9, 2, 44, 0, 1, 1, 0, 0x80, 50,
    9, 4, 0, 0, 2, 8, 6, 0x50, 0,
    7, 5, 0x81, 2, 0x00, 0x04, 0,
    6, 0x30, 15, 0, 0, 0,
    7, 5, 0x02, 2, 0x00, 0x04, 0,
    6, 0x30, 15, 0, 0, 0
};

static struct {
    RDCUCL_DEV *Dev;
    RDCUCL_PIPE *Cmd;
    RDCUCL_PIPE *Set[3];
} U;

/* The bus as this project's: V1, the capability's count 16, the
   extension, the controller flagged and acknowledging. */
static void UBus(void)
{
    BusReset(CfgUas, sizeof(CfgUas));
    SBus.V1 = 1;
    SBus.Cap = 16;
    SBus.Ext = 1;
    SBus.Flagged = 1;
    SBus.AckOn = 1;
}

static void UOpenPipes(void)
{
    if (RdcuClIfSelect(U.Dev, 0, 1) != RDCUCL_OK) {
        Fatal("UOpenPipes: the select failed");
    }
    U.Cmd = Open(U.Dev, 0, 1, 0x01, 2, 512);
    U.Set[0] = Open(U.Dev, 0, 1, 0x82, 4, 512);
    U.Set[1] = Open(U.Dev, 0, 1, 0x83, 4, 4096);
    U.Set[2] = Open(U.Dev, 0, 1, 0x04, 4, 4096);
}

static void UBind(void)
{
    U.Dev = NULL;
    if (RdcuClAwBind(&Lower, NULL, &U.Dev) != RDCUCL_OK || U.Dev == NULL) {
        Fatal("UBind: the bind failed");
    }
    UOpenPipes();
}

/* The first kept transfer on a handle; -1 none. */
static int UPendOn(USBD_PIPE_HANDLE h)
{
    return BusOn(h);
}

#ifdef RDCU_TEST_AW_INLINE
static void CheckStreamsQueryLog(const char *outcome, int sent)
{
    CHECK(SBus.QueryCalls == sent && StreamsQueryLogs == 1 &&
          strcmp(StreamsQueryOutcome, outcome) == 0,
          "streams: QUERY send and its one diagnostic match the outcome");
}
#endif

static void TestStreamsFind(void)
{
    RDCUCL_STREAMS ans;
    ULONG streams;
    ULONG flags;

    /* nothing asked below SuperSpeed or with no stream endpoint (16.3) */
    BusReset(CfgSuperNone, sizeof(CfgSuperNone));
    SBus.V1 = 1;
    SBus.Cap = 16;
    SBus.Ext = 1;
    U.Dev = NULL;
    CHECK(RdcuClAwBind(&Lower, NULL, &U.Dev) == RDCUCL_OK, "streams: a SuperSpeed bind with no stream endpoint");
    CHECK(SBus.V1Queries == 0 && SBus.LogLen == 0, "streams: nothing asked with no stream endpoint (q1073)");
    RdcuClAwUnbind(U.Dev);
    CHECK(SBus.V1Unregs == 0, "streams: no V1, no Unregister");

    /* this project's bus: V1, the capability, QUERY, in that order */
    UBus();
#ifdef RDCU_TEST_AW_INLINE
    StreamsQueryLogs = 0;
#endif
    UBind();
#ifdef RDCU_TEST_AW_INLINE
    CheckStreamsQueryLog("answered", 1);
#endif
    CHECK(strncmp(SBus.Log, "VCQ", 3) == 0, "streams: the bind asks V1, then the capability, then QUERY (16.3)");
    CHECK(SBus.V1Bad == 0, "streams: V1, the block and QUERY as record 0011 has them");
    CHECK(SBus.V1Device != NULL, "streams: V1's client device object the image's holding device");
    CHECK(RdcuClStreamsQuery(U.Set, 3, &streams, &flags) == RDCUCL_OK && streams == 16 &&
          flags == RDCUCL_STREAMS_HC_FLAGGED, "streams: the query: the smaller of 32 and the count, the flag (16.3)");
    {
        RDCUCL_PIPE *with[2];
        with[0] = U.Set[0];
        with[1] = U.Cmd;
        CHECK(RdcuClStreamsQuery(with, 2, &streams, &flags) == RDCUCL_OK && streams == 0,
              "streams: a pipe with none in the set: 0");
        with[1] = U.Set[0];
        CHECK(RdcuClStreamsQuery(with, 2, &streams, &flags) == RDCUCL_E_PARAM, "streams: a pipe twice in the set refused");
    }
    RdcuClAwUnbind(U.Dev);
    CHECK(SBus.V1Unregs == 1, "streams: Unregister once at the unbind (16.4)");

    /* the count larger than the endpoints': the endpoints' 32 held at 31 */
    UBus();
    SBus.Cap = 31;
    UBind();
    CHECK(RdcuClStreamsQuery(U.Set, 3, &streams, &flags) == RDCUCL_OK && streams == 31, "streams: the limit 31");
    RdcuClAwUnbind(U.Dev);

    /* V1 and no extension: group B, no streams (16.4) */
    UBus();
    SBus.Ext = 0;
#ifdef RDCU_TEST_AW_INLINE
    StreamsQueryLogs = 0;
#endif
    UBind();
#ifdef RDCU_TEST_AW_INLINE
    CheckStreamsQueryLog("refused", 1);
#endif
    CHECK(strncmp(SBus.Log, "VC", 2) == 0, "streams: group B: V1 and the capability asked");
    CHECK(RdcuClStreamsQuery(U.Set, 3, &streams, &flags) == RDCUCL_OK && streams == 0 && flags == 0,
          "streams: group B: 0 (q1074)");
    CHECK(RdcuClStreamsOpen(U.Set, 3, 4, 0, &ans) == RDCUCL_E_NOT_SUPPLIED, "streams: group B: the open not supplied");
    RdcuClAwUnbind(U.Dev);
    CHECK(SBus.V1Unregs == 1, "streams: group B: V1 let go at the unbind");

    /* no V1: nothing more asked */
    UBus();
    SBus.V1 = 0;
    UBind();
    CHECK(strcmp(SBus.Log, "V") == 0, "streams: no V1: neither the capability nor QUERY asked");
    CHECK(RdcuClStreamsQuery(U.Set, 3, &streams, &flags) == RDCUCL_OK && streams == 0, "streams: no V1: 0");
    RdcuClAwUnbind(U.Dev);
    CHECK(SBus.V1Unregs == 0, "streams: no V1: no Unregister");

    /* the capability refused: no QUERY, no streams */
    UBus();
    SBus.Cap = 0;
    UBind();
    CHECK(strcmp(SBus.Log, "VC") == 0, "streams: the capability refused: no QUERY");
    CHECK(RdcuClStreamsQuery(U.Set, 3, &streams, &flags) == RDCUCL_OK && streams == 0, "streams: the capability refused: 0");
    RdcuClAwUnbind(U.Dev);
    CHECK(SBus.V1Unregs == 1, "streams: the capability refused: V1 let go");

#ifdef RDCU_TEST_AW_INLINE
    UBus();
    SBus.NoQueryMemory = 1;
    StreamsQueryLogs = 0;
    UBind();
    CheckStreamsQueryLog("not sent", 0);
    CHECK(AllocSeen >= AllocFailAt, "streams: the QUERY allocation was attempted");
    AllocFailAt = 0;
    RdcuClAwUnbind(U.Dev);

    UBus();
    SBus.GoneBeforeQuery = 1;
    StreamsQueryLogs = 0;
    U.Dev = NULL;
    CHECK(RdcuClAwBind(&Lower, NULL, &U.Dev) == RDCUCL_E_GONE && U.Dev == NULL,
          "streams: a function lost before QUERY cannot finish binding");
    CheckStreamsQueryLog("not sent", 0);
#endif
}

#ifdef RDCU_CLOCK_TICKS
static ULONG TickLow;
static RDCUCL_TICK_STATE *TickOtherReader;
static unsigned int TickOtherReads;

static ULONG ReadTickLow(void)
{
    ULONG sample = TickLow;

    if (TickOtherReader != NULL) {
        RDCUCL_TICK_STATE *state = TickOtherReader;
        ULONG low, high;

        TickOtherReader = NULL;
        TickLow++;
        high = RdcuClTickHigh(state, &low);
        CHECK(low == TickLow && state->Last == low && state->High == high,
              "tick carry: the second reader publishes its sample");
        if (--TickOtherReads != 0) {
            TickLow++;
            TickOtherReader = state;
        }
    }
    return sample;
}

static void TestTickHigh(void)
{
    static const ULONG increments[] = { 10000, 100000, 156001, 156250, 10001 };
    unsigned int i, wrap;

    for (i = 0; i < sizeof(increments) / sizeof(increments[0]); i++) {
        RDCUCL_TICK_STATE state = { 0, 0 };
        ULONGLONG factor = ((ULONGLONG)increments[i] << 16) / 10000UL;
        ULONG f = RdcuClTickFactor(increments[i]);

        for (wrap = 1; wrap <= 2; wrap++) {
            ULONGLONG end = (ULONGLONG)wrap << 32;
            ULONGLONG tick = end - 16;
            ULONG previous = (ULONG)((tick * factor) >> 16);

            ULONG low;

            TickLow = 0x80000000UL;
            CHECK(RdcuClTickHigh(&state, &low) == wrap - 1 && low == TickLow,
                  "tick carry: advances within the low word");
            for (; tick <= end + 16; tick++) {
                ULONG high, ms;

                TickLow = (ULONG)tick;
                high = RdcuClTickHigh(&state, &low);
                ms = RdcuClTickMs(low, high, f);

                CHECK(high == (ULONG)(tick >> 32) && low == TickLow && state.Last == low,
                      "tick carry: extends the low word");
                CHECK(ms == (ULONG)((tick * factor) >> 16),
                      "tick carry: wide reference across rollover");
                CHECK(ms - previous <= (increments[i] + 9999UL) / 10000UL,
                      "tick carry: monotonic modulo 32 bits");
                CHECK(RdcuClTickHigh(&state, &low) == high && low == TickLow,
                      "tick carry: repeated read");
                previous = ms;
            }
            TickLow = 15;
            CHECK(RdcuClTickHigh(&state, &low) == wrap && low == 16 && state.Last == 16,
                  "tick carry: ignores a small backward step");
        }
    }
    {
        RDCUCL_TICK_STATE state = { 0x80000001UL, 0 };
        ULONG low;

        TickLow = 1;
        CHECK(RdcuClTickHigh(&state, &low) == 0 && low == 0x80000001UL &&
              state.Last == low && state.High == 0,
              "tick carry: a half-wrap gap holds the last sample");
        TickLow = 0x80000002UL;
        CHECK(RdcuClTickHigh(&state, &low) == 0 && low == TickLow,
              "tick carry: a missed wrap holds until the low word passes Last");

        state.Last = 0x80000002UL;
        TickLow = 1;
        CHECK(RdcuClTickHigh(&state, &low) == 1 && low == 1 &&
              state.Last == low && state.High == 1,
              "tick carry: a gap one tick short of a half wrap carries");
    }
    {
        RDCUCL_TICK_STATE state = { 0xFFFFFFFEUL, 0 };
        ULONG low;

        TickLow = 0;
        TickOtherReader = &state;
        TickOtherReads = 1;
        CHECK(RdcuClTickHigh(&state, &low) == 1 && low == 1 &&
              TickOtherReader == NULL && state.Last == 1 && state.High == 1,
              "tick carry: interleaved readers count the wrap once");

        state.Last = 0xFFFFFFFEUL;
        state.High = 0;
        TickLow = 0xFFFFFFFFUL;
        TickOtherReader = &state;
        TickOtherReads = 1;
        CHECK(RdcuClTickHigh(&state, &low) == 1 && low == 0 &&
              TickOtherReader == NULL && state.Last == 0 && state.High == 1,
              "tick carry: the losing reader discards its pre-wrap sample");
    }
    {
        RDCUCL_TICK_STATE state = { 0xFFFFFFFCUL, 0 };
        ULONG low, high;

        /* The other reader publishes FFFFFFFE on the first sample
           and carries the wrap on the retry. */
        TickLow = 0xFFFFFFFDUL;
        TickOtherReader = &state;
        TickOtherReads = 2;
        high = RdcuClTickHigh(&state, &low);
        CHECK(TickOtherReads == 0 && state.Last == 0 && state.High == 1,
              "tick carry: the other reader publishes on both samples");
        CHECK(low == state.Last && high == state.High,
              "tick carry: two lost exchanges return the published pair");
        TickOtherReader = NULL;
    }
}

static void TestTickClock(void)
{
    static const ULONG increments[] = { 100000, 156001, 150000, 10000, 550000 };
    static const ULONGLONG ticks[] = {
        0, 1, 65535, 65536, 0xFFFFFFFFUL,
        (ULONGLONG)1 << 32, ((ULONGLONG)0x89ABCDEFUL << 32) | 0xFEDCBA98UL
    };
    ULONGLONG saved = Now;
    ULONG reads = InterruptClockReads;
    unsigned int i, j;

    for (i = 0; i < sizeof(increments) / sizeof(increments[0]); i++) {
        ULONGLONG factor = ((ULONGLONG)increments[i] << 16) / 10000UL;
        ULONG f = RdcuClTickFactor(increments[i]);
        ULONGLONG tick = 0xFFFFFFFFUL - 127;
        ULONG previous = (ULONG)((tick * factor) >> 16);

        CHECK(f == (ULONG)factor, "tick factor: 16.16 milliseconds per tick");
        for (j = 0; j < sizeof(ticks) / sizeof(ticks[0]); j++) {
            tick = ticks[j];
            CHECK(RdcuClTickMs((ULONG)tick, (ULONG)(tick >> 32), f) ==
                  (ULONG)((tick * factor) >> 16), "tick clock: wide reference");
        }
        for (tick = 0xFFFFFFFFUL - 126; tick < ((ULONGLONG)1 << 32) + 128; tick++) {
            ULONG ms = RdcuClTickMs((ULONG)tick, (ULONG)(tick >> 32), f);
            ULONG step = ms - previous;

            CHECK(ms == (ULONG)((tick * factor) >> 16), "tick clock: reference across rollover");
            CHECK(step >= increments[i] / 10000UL && step <= (increments[i] + 9999UL) / 10000UL,
                  "tick clock: monotonic modulo 32 bits");
            previous = ms;
        }
    }
    CHECK(RdcuClTickMs(0xFFFFFFFFUL, 0, 0x10000UL) == 0xFFFFFFFFUL &&
          RdcuClTickMs(0, 1, 0x10000UL) == 0, "tick clock: millisecond wrap");
    FrozenInterruptClock = 1;
    SetNow(12 * TEST_TICK_INCREMENT);
    CHECK(RdcuClClockMs() == 12, "host clock: follows the tick count");
#if defined(_M_IX86)
    TickCount.High1Time = TickCount.High2Time = 0x12345678L;
    CHECK(RdcuClClockMs() == 12, "host clock: ignores poisoned high words");
#endif
    SetNow(13 * TEST_TICK_INCREMENT - 1);
    CHECK(RdcuClClockMs() == 12, "host clock: unchanged within a tick");
    SetNow(13 * TEST_TICK_INCREMENT);
    CHECK(RdcuClClockMs() == 13, "host clock: advances on the next tick");

    SetNow((ULONGLONG)0xFFFFFFFFUL * TEST_TICK_INCREMENT);
    CHECK(RdcuClClockMs() == 393214UL, "host clock: last low tick before wrap");
    SetNow(((ULONGLONG)1 << 32) * TEST_TICK_INCREMENT);
    CHECK(RdcuClClockMs() == 393216UL, "host clock: continuous across low-word wrap");
#if defined(_M_IX86)
    TickCount.High1Time = TickCount.High2Time = -1;
    CHECK(RdcuClClockMs() == 393216UL, "host clock: ignores poisoned high words after wrap");
    TickCount.High1Time = TickCount.High2Time = 0;
#endif
    CHECK(InterruptClockReads == reads, "host clock: no interrupt-time read");
    CHECK(TimeIncrementReads == 1, "host clock: caches the time increment");
    FrozenInterruptClock = 0;
    SetNow(saved);
}
#endif

static ULONG SizedBind(PVOID context, const UCHAR *device, ULONG ceiling)
{
    CHECK(Bus.Descs == 3 && Bus.SelMaxTransfer == 0xFFFFFFFFUL &&
          device[0] == 18 && device[1] == 1 && ceiling == 0x200000UL,
          "bind: descriptors and ceiling given before the first select");
    return *(const ULONG *)context;
}

static void TestSizedStreams(void)
{
    static UCHAR buffer[0x200001];
    static const ULONG sizes[] = { 0x80000, 0x200000, 0x200001, 0 };
    RDCUCL_STREAMS ans;
    RDCUCL_PIPE_CAPS caps;
    RDCUCL_PIPE *over;
    RDCUCL_PIPE *pipe;
    ULONG i, bytes, got, asked;
    TX x;
    int pending;
#ifdef RDCU_CLOCK_TICKS
    ULONG reads;
#endif

    for (i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
        UBus();
        asked = sizes[i];
        bytes = i == 3 ? 0x10000UL : (i == 2 ? 0x200000UL : asked);
        CHECK(RdcuClAwBindSized(&Lower, NULL, SizedBind, &asked, &U.Dev) == RDCUCL_OK && U.Dev != NULL,
              "sized bind succeeds");
        if (U.Dev == NULL) {
            continue;
        }
        CHECK(Bus.SelMaxTransfer == bytes, "configure with the sized same limit");
        CHECK(RdcuClDevQuery(U.Dev, RDCUCL_Q_MAX_TRANSFER, &got) == RDCUCL_OK && got == bytes,
              "query returns the selected size");
        Bus.SelMaxTransfer = 0xFFFFFFFFUL;
        CHECK(RdcuClIfSelect(U.Dev, 0, 1) == RDCUCL_OK && Bus.SelMaxTransfer == bytes,
              "alternate select uses the same size");
        caps = Caps(2, bytes + 1, 0, 0);
        CHECK(RdcuClPipeOpen(U.Dev, Ep(U.Dev, 0, 1, 0x83), &caps, &over) == RDCUCL_E_PARAM,
              "pipe size above this function's limit refused");
        if (over != NULL) {
            (void)RdcuClPipeClose(over);
        }
        pipe = Open(U.Dev, 0, 1, 0x83, 2, bytes);
        CHECK(RdcuClStreamsOpen(&pipe, 1, 4, RDCUCL_STREAMS_CLIENT_RECOVERS, &ans) == RDCUCL_OK,
              "streams open at the configured size");
        TxInit(&x, pipe, bytes + 1, 0);
        x.X.Buffer = buffer;
        x.X.StreamId = 2;
        CHECK(Submit(&x) == RDCUCL_E_PARAM, "a stream transfer one byte above the size is refused");
        x.X.Length = bytes;
#ifdef RDCU_CLOCK_TICKS
        reads = InterruptClockReads;
        (void)RdcuClClockMs();
#endif
        CHECK(Submit(&x) == RDCUCL_OK, "a full-size transfer is accepted on the stream");
        pending = UPendOn(SHandle(BusHandle(1, 0x83), 2));
        CHECK(pending >= 0, "the URB uses the stream handle");
        if (pending >= 0) {
            CHECK(Bus.Pend[pending].Urb->UrbBulkOrInterruptTransfer.TransferBufferLength == bytes,
                  "the full-size stream transfer uses one URB");
            BusEnd(pending, USBD_STATUS_SUCCESS, STATUS_SUCCESS, bytes);
            RunDpcs();
            CHECK(x.Done == 1 && x.Actual == bytes, "the full-size stream transfer completes");
        }
#ifdef RDCU_CLOCK_TICKS
        (void)RdcuClClockMs();
        CHECK(InterruptClockReads == reads, "stream transfer: no interrupt-time read at submit or completion");
#endif
        RdcuClAwUnbind(U.Dev);
        U.Dev = NULL;
    }
}

static void TestStreamsOpen(void)
{
    RDCUCL_STREAMS ans;
    TX a, b, c;
    int i;
    int subs;
    int cancels;

    UBus();
    UBind();
    /* the arguments (16.7) */
    CHECK(RdcuClStreamsOpen(U.Set, 3, 17, 0, &ans) == RDCUCL_E_PARAM, "open: above the query refused");
    CHECK(RdcuClStreamsOpen(U.Set, 3, 0, 0, &ans) == RDCUCL_E_PARAM, "open: 0 refused");
    CHECK(RdcuClStreamsOpen(U.Set, 3, 4, RDCUCL_STREAMS_HC_FLAGGED, &ans) == RDCUCL_E_PARAM, "open: an out flag refused");
    TxInit(&a, U.Set[1], 100, 0);
    (void)Submit(&a);
    CHECK(RdcuClStreamsOpen(U.Set, 3, 4, 0, &ans) == RDCUCL_E_PARAM, "open: a pipe with a transfer refused");
    CHECK(RdcuClPipeCancel(U.Set[1]) == RDCUCL_OK && a.Done == 1, "open: the transfer cancelled");
    CHECK(SBus.Opens == 0 && SBus.Closes == 0, "open: nothing sent for a refused open");

    /* the open: DECLARE, OPEN, READ a pipe at a time */
    SBus.LogLen = 0;
    SBus.Log[0] = 0;
    CHECK(RdcuClStreamsOpen(U.Set, 3, 8, RDCUCL_STREAMS_CLIENT_RECOVERS, &ans) == RDCUCL_OK, "open: 8 streams on three pipes");
    CHECK(strcmp(SBus.Log, "DORDORDOR") == 0, "open: DECLARE, the open, READ, per pipe in order (16.7)");
    CHECK(ans.Granted == 8 && ans.Flags == RDCUCL_STREAMS_HC_FLAGGED && ans.AckMask == 7, "open: the answer");
    CHECK(SBus.Decl[SEp(BusHandle(1, 0x82))] == 1 && SBus.Decl[SEp(BusHandle(1, 0x04))] == 1, "open: the declaration sent");
    CHECK(SBus.V1Bad == 0, "open: every request as record 0011 has it");
    CHECK(RdcuClStreamsOpen(U.Set, 3, 8, 0, &ans) == RDCUCL_E_PARAM, "open: streams already open refused");

    /* a transfer on a stream, on its own handle (16.5) */
    TxInit(&a, U.Set[0], 100, 0);
    CHECK(Submit(&a) == RDCUCL_E_PARAM, "stream: stream 0 on a pipe with streams refused");
    a.X.StreamId = 9;
    CHECK(Submit(&a) == RDCUCL_E_PARAM, "stream: a stream not granted refused");
    a.X.StreamId = 3;
    CHECK(Submit(&a) == RDCUCL_OK, "stream: stream 3 accepted");
    i = UPendOn(SHandle(BusHandle(1, 0x82), 3));
    CHECK(i >= 0, "stream: sent on stream 3's handle");
    TxInit(&b, U.Set[2], 1024, RDCUCL_XF_ZERO_PACKET);
    b.X.StreamId = 2;
    CHECK(Submit(&b) == RDCUCL_OK && UPendOn(SHandle(BusHandle(1, 0x04), 2)) >= 0, "stream: the data-out pipe's stream 2");
    BusEnd(UPendOn(SHandle(BusHandle(1, 0x04), 2)), USBD_STATUS_SUCCESS, STATUS_SUCCESS, 1024);
    RunDpcs();
    i = UPendOn(SHandle(BusHandle(1, 0x04), 2));
    CHECK(i >= 0 && Bus.Pend[i].Urb->UrbBulkOrInterruptTransfer.TransferBufferLength == 0,
          "stream: the zero-length packet on the stream's handle too");
    BusEnd(i, USBD_STATUS_SUCCESS, STATUS_SUCCESS, 0);
    RunDpcs();
    CHECK(b.Done == 1 && b.St == RDCUCL_OK && b.Actual == 1024, "stream: the transfer ends after its packet");

    /* the cancel of one stream's transfer, and the hold (16.5) */
    Bus.CancelSync = 1;
    cancels = Bus.Cancels;
    Cancel(&a);
    RunDpcs();
    CHECK(a.Done == 1 && a.St == RDCUCL_E_CANCELLED && Bus.Cancels == cancels + 1, "hold: the cancel by the transfer's own IRP");
    subs = Bus.Submits;
    TxInit(&c, U.Set[0], 100, 0);
    c.X.StreamId = 1;
    CHECK(Submit(&c) == RDCUCL_OK && Bus.Submits == subs, "hold: an acknowledged pipe held after a cancel: accepted, not sent");
    cancels = Bus.Cancels;
    Cancel(&c);
    RunDpcs();
    CHECK(c.Done == 1 && c.St == RDCUCL_E_CANCELLED && c.Actual == 0 && Bus.Cancels == cancels,
          "hold: a waiting transfer's cancel ends it with no request");
    TxInit(&c, U.Set[0], 100, 0);
    c.X.StreamId = 1;
    (void)Submit(&c);
    TxInit(&b, U.Set[0], 100, 0);
    b.X.StreamId = 2;
    (void)Submit(&b);
    CHECK(Bus.Submits == subs, "hold: two waiting");
    SBus.PipeResetFail = 1;
    CHECK(RdcuClPipeReset(U.Set[0]) == RDCUCL_E_STALL, "hold: a reset that fails");
    RunDpcs();
    CHECK(c.Done == 1 && c.St == RDCUCL_E_CANCELLED && b.Done == 1 && b.St == RDCUCL_E_CANCELLED,
          "hold: the reset's drain ends the waiting transfers as cancelled");
    TxInit(&c, U.Set[0], 100, 0);
    c.X.StreamId = 1;
    (void)Submit(&c);
    CHECK(Bus.Submits == subs, "hold: a failed reset leaves it held");
    SBus.PipeResetFail = 0;
    CHECK(RdcuClPipeReset(U.Set[0]) == RDCUCL_OK && Bus.LastPipeReset == BusHandle(1, 0x82),
          "hold: RESET_PIPE on the endpoint's own handle");
    RunDpcs();
    CHECK(c.Done == 1 && c.St == RDCUCL_E_CANCELLED, "hold: the reset ends what waited");
    TxInit(&c, U.Set[0], 100, 0);
    c.X.StreamId = 1;
    CHECK(Submit(&c) == RDCUCL_OK && Bus.Submits == subs + 1, "hold: lifted by a reset that succeeds");
    BusEnd(UPendOn(SHandle(BusHandle(1, 0x82), 1)), USBD_STATUS_SUCCESS, STATUS_SUCCESS, 100);

    /* the cancel of a transfer whose URB had ended: no request reaches
       the bus, the pipe held all the same */
    TxInit(&a, U.Set[0], 100, 0);
    a.X.StreamId = 4;
    (void)Submit(&a);
    RunDpcs();
    CHECK(c.Done == 1 && c.St == RDCUCL_OK, "hold: the earlier transfer ended");
    BusEnd(UPendOn(SHandle(BusHandle(1, 0x82), 4)), USBD_STATUS_SUCCESS, STATUS_SUCCESS, 100);
    cancels = Bus.Cancels;
    Cancel(&a);
    RunDpcs();
    CHECK(a.Done == 1 && a.St == RDCUCL_OK && Bus.Cancels == cancels, "hold: a cancel after the URB ended reaches no bus");
    subs = Bus.Submits;
    TxInit(&c, U.Set[0], 100, 0);
    c.X.StreamId = 1;
    CHECK(Submit(&c) == RDCUCL_OK && Bus.Submits == subs, "hold: held after it all the same (16.5)");
    CHECK(RdcuClPipeReset(U.Set[0]) == RDCUCL_OK, "hold: reset");
    RunDpcs();

    /* the pipe cancel of an empty pipe holds it too */
    CHECK(RdcuClPipeCancel(U.Set[1]) == RDCUCL_OK, "hold: an empty pipe's cancel");
    subs = Bus.Submits;
    TxInit(&c, U.Set[1], 100, 0);
    c.X.StreamId = 1;
    CHECK(Submit(&c) == RDCUCL_OK && Bus.Submits == subs, "hold: held after an empty pipe's cancel");
    CHECK(RdcuClPipeCancel(U.Set[1]) == RDCUCL_OK, "hold: a pipe cancel with one waiting");
    RunDpcs();
    CHECK(c.Done == 1 && c.St == RDCUCL_E_CANCELLED, "hold: the pipe cancel ends the waiting one");
    CHECK(RdcuClPipeReset(U.Set[1]) == RDCUCL_OK, "hold: reset");

    /* the drain of a pipe with streams: the endpoint's abort ends every
       stream's transfer (16.6) */
    TxInit(&a, U.Set[2], 100, 0);
    a.X.StreamId = 1;
    TxInit(&b, U.Set[2], 100, 0);
    b.X.StreamId = 5;
    (void)Submit(&a);
    (void)Submit(&b);
    Bus.CancelSync = 0;
    CHECK(RdcuClPipeCancel(U.Set[2]) == RDCUCL_OK && Bus.LastAbort == BusHandle(1, 0x04),
          "drain: ABORT_PIPE on the endpoint's own handle");
    CHECK(a.Done == 1 && b.Done == 1 && a.St == RDCUCL_E_CANCELLED && b.St == RDCUCL_E_CANCELLED,
          "drain: every stream's transfer ended");
    CHECK(RdcuClPipeReset(U.Set[2]) == RDCUCL_OK, "drain: reset");

    /* a zero-length packet owed when the pipe becomes held waits with the
       held transfers: no request, its data's bytes kept at its end */
    TxInit(&a, U.Set[2], 100, 0);
    a.X.StreamId = 1;
    TxInit(&b, U.Set[2], 1024, RDCUCL_XF_ZERO_PACKET);
    b.X.StreamId = 2;
    (void)Submit(&a);
    (void)Submit(&b);
    BusEnd(UPendOn(SHandle(BusHandle(1, 0x04), 1)), USBD_STATUS_SUCCESS, STATUS_SUCCESS, 100);
    BusEnd(UPendOn(SHandle(BusHandle(1, 0x04), 2)), USBD_STATUS_SUCCESS, STATUS_SUCCESS, 1024);
    subs = Bus.Submits;
    Cancel(&a);
    RunDpcs();
    CHECK(a.Done == 1 && a.St == RDCUCL_OK, "hold: the cancelled transfer had ended: its own status");
    CHECK(b.Done == 0 && Bus.Submits == subs && Bus.PendCount == 0, "hold: the owed zero-length packet not sent on a held pipe");
    CHECK(RdcuClPipeReset(U.Set[2]) == RDCUCL_OK, "hold: reset with the packet waiting");
    CHECK(b.Done == 1 && b.St == RDCUCL_E_CANCELLED && b.Actual == 1024 && Bus.Submits == subs,
          "hold: the waiting packet's transfer ends cancelled, its data's bytes kept, nothing sent");

    /* the close (16.8) */
    TxInit(&a, U.Set[0], 100, 0);
    a.X.StreamId = 2;
    (void)Submit(&a);
    SBus.LogLen = 0;
    SBus.Log[0] = 0;
    CHECK(RdcuClStreamsClose(U.Set, 3) == RDCUCL_OK, "close: the set closed");
    CHECK(a.Done == 1 && a.St == RDCUCL_E_CANCELLED, "close: its transfers ended first");
    CHECK(strcmp(SBus.Log, "AXXX") == 0, "close: the pipe with a transfer drained, then CLOSE_STATIC_STREAMS for each");
    TxInit(&a, U.Set[0], 100, 0);
    CHECK(Submit(&a) == RDCUCL_E_REFUSED, "close: a closed set's pipe takes no transfer until a select");
    CHECK(RdcuClStreamsClose(U.Set, 3) == RDCUCL_E_PARAM, "close: none open refused");
    CHECK(RdcuClStreamsOpen(U.Set, 3, 4, 0, &ans) == RDCUCL_E_PARAM, "close: a shut pipe opens nothing");

    /* opened again after a select, undeclared: DECLARE with 0 (16.7) */
    (void)RdcuClPipeClose(U.Cmd);
    for (i = 0; i < 3; i++) {
        (void)RdcuClPipeClose(U.Set[i]);
    }
    UOpenPipes();
    CHECK(RdcuClStreamsOpen(U.Set, 3, 4, 0, &ans) == RDCUCL_OK && ans.AckMask == 0, "open: undeclared: no acknowledgment");
    TxInit(&a, U.Set[0], 100, 0);
    a.X.StreamId = 1;
    (void)Submit(&a);
    Bus.CancelSync = 1;
    Cancel(&a);
    RunDpcs();
    subs = Bus.Submits;
    TxInit(&a, U.Set[0], 100, 0);
    a.X.StreamId = 1;
    CHECK(Submit(&a) == RDCUCL_OK && Bus.Submits == subs + 1, "open: a pipe not acknowledged is not held after a cancel");
    BusEnd(UPendOn(SHandle(BusHandle(1, 0x82), 1)), USBD_STATUS_SUCCESS, STATUS_SUCCESS, 100);
    RunDpcs();

    /* a close the bus refuses: answered, the pipes shut all the same */
    SBus.CloseFail = 1;
    CHECK(RdcuClStreamsClose(U.Set, 3) == RDCUCL_E_PARAM, "close: a refused close answered as mapped");
    TxInit(&a, U.Set[0], 100, 0);
    CHECK(Submit(&a) == RDCUCL_E_REFUSED, "close: refused, the pipe shut all the same");
    SBus.CloseFail = 0;

    /* the unbind with streams open: closed first, V1 let go once */
    (void)RdcuClPipeClose(U.Cmd);
    for (i = 0; i < 3; i++) {
        (void)RdcuClPipeClose(U.Set[i]);
    }
    UOpenPipes();
    CHECK(RdcuClStreamsOpen(U.Set, 3, 2, RDCUCL_STREAMS_CLIENT_RECOVERS, &ans) == RDCUCL_OK, "unbind: streams open");
    SBus.Closes = 0;
    CHECK(SBus.V1Unregs == 0, "unbind: V1 kept while bound");
    RdcuClAwUnbind(U.Dev);
    CHECK(SBus.Closes == 3, "unbind: each pipe's streams closed (16.8)");
    CHECK(SBus.V1Unregs == 1, "unbind: Unregister once");
    CHECK(ContextBad == 0, "streams: every completion outside every lock");
}

static void TestStreamsUndo(void)
{
    RDCUCL_STREAMS ans;
    TX a;
    int i;

    /* the second pipe's open refused: the first closed and shut, the
       second and third as they were (16.7) */
    UBus();
    UBind();
    SBus.OpenFailAt = 2;
    CHECK(RdcuClStreamsOpen(U.Set, 3, 4, RDCUCL_STREAMS_CLIENT_RECOVERS, &ans) == RDCUCL_E_PARAM,
          "undo: the second open refused");
    CHECK(strcmp(SBus.Log + 3, "DORDOX") == 0, "undo: the first pipe's streams closed");
    CHECK(ans.Granted == 0 && ans.AckMask == 0, "undo: nothing granted");
    TxInit(&a, U.Set[0], 100, 0);
    CHECK(Submit(&a) == RDCUCL_E_REFUSED, "undo: the pipe whose streams were opened shut");
    TxInit(&a, U.Set[1], 100, 0);
    CHECK(Submit(&a) == RDCUCL_OK, "undo: the pipe whose open was refused as it was");
    BusEnd(UPendOn(BusHandle(1, 0x83)), USBD_STATUS_SUCCESS, STATUS_SUCCESS, 100);
    RunDpcs();
    TxInit(&a, U.Set[2], 100, 0);
    CHECK(Submit(&a) == RDCUCL_OK, "undo: the pipe never tried as it was");
    BusEnd(UPendOn(BusHandle(1, 0x04)), USBD_STATUS_SUCCESS, STATUS_SUCCESS, 100);
    RunDpcs();
    /* the refused pipe's declaration stands in the bus: an undeclared open
       of it sends DECLARE with 0 to withdraw it (16.7) */
    CHECK(SBus.Decl[SEp(BusHandle(1, 0x83))] == 1, "undo: the refused pipe's declaration kept by the bus");
    CHECK(RdcuClStreamsOpen(&U.Set[1], 1, 4, 0, &ans) == RDCUCL_OK && ans.AckMask == 0, "undo: opened again, undeclared");
    CHECK(SBus.Decl[SEp(BusHandle(1, 0x83))] == 0, "undo: DECLARE with 0 withdraws the earlier one");
    RdcuClAwUnbind(U.Dev);

    /* READ refused on the second pipe: both opened pipes closed */
    UBus();
    UBind();
    SBus.LogLen = 0;
    SBus.Log[0] = 0;
    /* a READ answering fewer streams than opened fails the open */
    SBus.ReadWrong = 1;
    CHECK(RdcuClStreamsOpen(U.Set, 3, 4, RDCUCL_STREAMS_CLIENT_RECOVERS, &ans) == RDCUCL_E_IO,
          "undo: READ's count not the grant: E_IO");
    CHECK(strcmp(SBus.Log, "DORX") == 0, "undo: the pipe closed");
    SBus.ReadWrong = 0;
    TxInit(&a, U.Set[0], 100, 0);
    CHECK(Submit(&a) == RDCUCL_E_REFUSED, "undo: its pipe shut");
    RdcuClAwUnbind(U.Dev);

    UBus();
    UBind();
    SBus.LogLen = 0;
    SBus.Log[0] = 0;
    SBus.ExtFailOp = 3;
    SBus.ExtFailStatus = 8;
    SBus.ExtFailNt = STATUS_NO_SUCH_DEVICE;
    CHECK(RdcuClStreamsOpen(U.Set, 3, 4, 0, &ans) == RDCUCL_E_GONE, "undo: READ refused, the device gone");
    CHECK(strcmp(SBus.Log, "DORX") == 0, "undo: a refused READ's pipe closed");
    RdcuClAwUnbind(U.Dev);

    /* DECLARE refused: nothing opened, every pipe as it was */
    UBus();
    UBind();
    SBus.LogLen = 0;
    SBus.Log[0] = 0;
    SBus.ExtFailOp = 2;
    SBus.ExtFailStatus = 5;
    SBus.ExtFailNt = STATUS_DEVICE_BUSY;
    CHECK(RdcuClStreamsOpen(U.Set, 3, 4, RDCUCL_STREAMS_CLIENT_RECOVERS, &ans) == RDCUCL_E_BUSY, "undo: DECLARE refused");
    CHECK(strcmp(SBus.Log, "D") == 0, "undo: nothing more sent");
    TxInit(&a, U.Set[0], 100, 0);
    CHECK(Submit(&a) == RDCUCL_OK, "undo: the pipe as it was");
    BusEnd(UPendOn(BusHandle(1, 0x82)), USBD_STATUS_SUCCESS, STATUS_SUCCESS, 100);
    RunDpcs();
    RdcuClAwUnbind(U.Dev);

    /* a grant not the one asked */
    UBus();
    UBind();
    SBus.LogLen = 0;
    SBus.Log[0] = 0;
    SBus.OpenBadEntry = 1;
    CHECK(RdcuClStreamsOpen(U.Set, 3, 4, 0, &ans) == RDCUCL_E_IO, "undo: an entry out of order: E_IO");
    CHECK(strcmp(SBus.Log, "DOX") == 0, "undo: its streams closed");
    TxInit(&a, U.Set[0], 100, 0);
    CHECK(Submit(&a) == RDCUCL_E_REFUSED, "undo: its pipe shut");
    RdcuClAwUnbind(U.Dev);

    /* an open that ends successfully after its timeout's cancel */
    UBus();
    UBind();
    SBus.LogLen = 0;
    SBus.Log[0] = 0;
    SBus.OpenLate = 1;
    CHECK(RdcuClStreamsOpen(U.Set, 3, 4, 0, &ans) == RDCUCL_OK && ans.Granted == 4,
          "late: an open ended successfully after its timeout's cancel is the success it is");
    CHECK(Bus.Cancels == 1 && strcmp(SBus.Log, "DORDORDOR") == 0, "late: cancelled at its timeout, then checked and READ");
    TxInit(&a, U.Set[0], 100, 0);
    a.X.StreamId = 4;
    CHECK(Submit(&a) == RDCUCL_OK && UPendOn(SHandle(BusHandle(1, 0x82), 4)) >= 0, "late: its streams take transfers");
    BusEnd(UPendOn(SHandle(BusHandle(1, 0x82), 4)), USBD_STATUS_SUCCESS, STATUS_SUCCESS, 100);
    RunDpcs();
    RdcuClAwUnbind(U.Dev);

    /* a late success whose grant is not the one asked: closed, shut */
    UBus();
    UBind();
    SBus.LogLen = 0;
    SBus.Log[0] = 0;
    SBus.OpenLate = 1;
    SBus.OpenBadEntry = 1;
    CHECK(RdcuClStreamsOpen(U.Set, 3, 4, 0, &ans) == RDCUCL_E_IO, "late: a late open with an entry out of order: E_IO");
    CHECK(strcmp(SBus.Log, "DOX") == 0, "late: its streams closed");
    TxInit(&a, U.Set[0], 100, 0);
    CHECK(Submit(&a) == RDCUCL_E_REFUSED, "late: its pipe shut");
    TxInit(&a, U.Set[1], 100, 0);
    CHECK(Submit(&a) == RDCUCL_OK, "late: the next pipe as it was");
    BusEnd(UPendOn(BusHandle(1, 0x83)), USBD_STATUS_SUCCESS, STATUS_SUCCESS, 100);
    RunDpcs();
    RdcuClAwUnbind(U.Dev);

    /* a request left to the stack: the function dead, the set shut */
    UBus();
    UBind();
    Bus.Deaf = 1;
    CHECK(RdcuClStreamsOpen(U.Set, 3, 4, 0, &ans) == RDCUCL_E_GONE, "undo: DECLARE left to the stack: E_GONE");
    Bus.Deaf = 0;
    for (i = 0; i < 3; i++) {
        TxInit(&a, U.Set[i], 100, 0);
        CHECK(Submit(&a) == RDCUCL_E_REFUSED, "undo: every pipe of the set refuses");
    }
    while (Bus.PendCount > 0) {
        BusEnd(0, USBD_STATUS_SUCCESS, STATUS_SUCCESS, 0);
    }
    RunDpcs();
    RdcuClAwUnbind(U.Dev);
    CHECK(SBus.V1Unregs == 1, "undo: a dead function lets V1 go at its unbind");
}

/* The open and close inside a device reset's steps (16.7, 16.8). */
static struct {
    RDCUCL_STATUS CloseInBegin;
    RDCUCL_STATUS OpenInRestore;
    RDCUCL_STATUS SubmitInRestore;
    RDCUCL_STATUS CloseInRestore;
    RDCUCL_STATUS SubmitInEnd;
    ULONG Granted;
} SR;

static void SRBegin(PVOID ctx)
{
    (void)ctx;
    SR.CloseInBegin = RdcuClStreamsClose(U.Set, 3);
}

static RDCUCL_STATUS SRRestore(PVOID ctx)
{
    RDCUCL_STREAMS ans;
    TX t;

    (void)ctx;
    (void)RdcuClIfSelect(U.Dev, 0, 1);
    U.Set[0] = Open(U.Dev, 0, 1, 0x82, 4, 512);
    U.Set[1] = Open(U.Dev, 0, 1, 0x83, 4, 4096);
    U.Set[2] = Open(U.Dev, 0, 1, 0x04, 4, 4096);
    SR.OpenInRestore = RdcuClStreamsOpen(U.Set, 3, 4, RDCUCL_STREAMS_CLIENT_RECOVERS, &ans);
    SR.Granted = ans.Granted;
    TxInit(&t, U.Set[0], 100, 0);
    t.X.StreamId = 1;
    SR.SubmitInRestore = RdcuClXferSubmit(&t.X);
    SR.CloseInRestore = RdcuClStreamsClose(U.Set, 3);
    return RDCUCL_OK;
}

static void SREnd(PVOID ctx, RDCUCL_STATUS result)
{
    (void)ctx;
    (void)result;
}

static const RDCUCL_AW_RESET_OPS SROps = { SRBegin, SRRestore, SREnd };

static void TestStreamsReset(void)
{
    RDCUCL_STREAMS ans;
    TX a;
    char *t;

    UBus();
    UBind();
    CHECK(RdcuClStreamsOpen(U.Set, 3, 4, RDCUCL_STREAMS_CLIENT_RECOVERS, &ans) == RDCUCL_OK, "reset: streams open");
    (void)RdcuClAwSetReset(U.Dev, &SROps, NULL);
    memset(&SR, 0, sizeof(SR));
    SBus.LogLen = 0;
    SBus.Log[0] = 0;
    CHECK(RdcuClDevReset(U.Dev, RDCUCL_RESET_PORT) == RDCUCL_OK, "reset: the device reset");
    t = strchr(SBus.Log, 'T');
    CHECK(t != NULL && strchr(SBus.Log, 'X') != NULL && strchr(SBus.Log, 'X') < t,
          "reset: the streams closed before the port reset, which would restore them (16.8)");
    CHECK(SR.CloseInBegin == RDCUCL_E_BUSY, "reset: the close refused in step 1");
    CHECK(SR.OpenInRestore == RDCUCL_OK && SR.Granted == 4, "reset: the open passes in the restore");
    CHECK(SR.SubmitInRestore == RDCUCL_E_REFUSED, "reset: the restore's pipes gated to the end, streams open or not");
    CHECK(SR.CloseInRestore == RDCUCL_E_BUSY, "reset: the close refused in step 2");
    TxInit(&a, U.Set[0], 100, 0);
    a.X.StreamId = 1;
    CHECK(Submit(&a) == RDCUCL_OK && UPendOn(SHandle(BusHandle(1, 0x82), 1)) >= 0,
          "reset: after the end the restored streams take transfers");
    BusEnd(UPendOn(SHandle(BusHandle(1, 0x82), 1)), USBD_STATUS_SUCCESS, STATUS_SUCCESS, 100);
    RunDpcs();
    RdcuClAwUnbind(U.Dev);
}

static void TestStreamsBus(void)
{
    TestStreamsFind();
    TestSizedStreams();
    TestStreamsOpen();
    TestStreamsUndo();
    TestStreamsReset();
}

static void TestUnbind(void)
{
    RDCUCL_DEV *dev;
    RDCUCL_DEV *dev2 = NULL;
    RDCUCL_PIPE *in;
    RDCUCL_PIPE *out;
    TX a, b;
    long base = Allocs;

    dev = BindHigh();
    in = Open(dev, 0, 0, 0x81, 2, 512);
    out = Open(dev, 0, 0, 0x02, 2, 512);
    TxInit(&a, in, 100, 0);
    TxInit(&b, out, 100, 0);
    (void)Submit(&a);
    (void)Submit(&b);
    RdcuClAwUnbind(dev);
    CHECK(a.Done == 1 && b.Done == 1 && a.St == RDCUCL_E_CANCELLED, "unbind: every transfer completed");
    CHECK(Allocs == base && DpcHead == NULL, "unbind: nothing left, no DPC queued");
    CHECK(RdcuClAwBind(&Lower, NULL, &dev) == RDCUCL_OK, "unbind: the device object bound again");
    Bus.Gen = 0;
    CHECK(RdcuClAwBind(&Lower2, NULL, &dev2) == RDCUCL_OK, "unbind: another device object binds beside it");
    RdcuClAwUnbind(dev2);
    RdcuClAwUnbind(dev);
    CHECK(Allocs == base, "unbind: nothing left of either");
}

/* A stack that completes successfully inside IoCallDriver on this
   processor and a core that submits again from every completion: one
   DPC run retires the slots answered before it began and 32 more, then
   a one-shot timer resumes the list (record 0089, section 17). */
static void TestDpcBudget(void)
{
    RDCUCL_DEV *dev;
    RDCUCL_PIPE *out;
    TX a;
    int runs, before;
    long base = Allocs;

    dev = BindHigh();
    out = Open(dev, 0, 0, 0x02, 2, 512);
    Bus.EndAtOnce = 1;
    Bus.AtOnceBytes = 10;
    TxInit(&a, out, 10, 0);
    a.Resubmit = 99;
    CHECK(Submit(&a) == RDCUCL_OK && a.Done == 0 && DpcHead != NULL,
          "dpc budget: answered inside IoCallDriver, the DPC queued");
    (void)Pump();
    CHECK(a.Done == 33 && DpcHead == NULL && FireTimers(0) == 1,
          "dpc budget: one run retires the answered slot and 32 late ones, then the timer owns the list");
    for (runs = 0; runs < 8 && a.Done < 100; runs++) {
        before = a.Done;
        (void)FireTimers(1);
        (void)Pump();
        CHECK(a.Done - before <= 33 && a.Done - before > 0,
              "dpc budget: each timer run stays inside the budget");
    }
    CHECK(a.Done == 100 && runs == 3 && a.St == RDCUCL_OK && FireTimers(0) == 0 && DpcHead == NULL,
          "dpc budget: three timer runs finish the chain, no timer left");
    CHECK(ContextBad == 0, "dpc budget: every completion outside the submit and every lock");

    /* the unbind of a paused list: the waiter resumes it at once */
    TxInit(&a, out, 10, 0);
    a.Resubmit = 99;
    (void)Submit(&a);
    (void)Pump();
    CHECK(a.Done == 33 && FireTimers(0) == 1, "dpc budget: paused again before the unbind");
    Bus.EndAtOnce = 0;
    RdcuClAwUnbind(dev);
    CHECK(FireTimers(0) == 0 && DpcHead == NULL && Allocs == base,
          "dpc budget: the unbind takes the paused run without its timer and frees everything");
}

/* ------------------------------------------------------------------ */
#ifdef RDCU_TEST_AW_INLINE
static void InlineBusEnd(int index, KIRQL level)
{
    KIRQL irql = CurrentIrql;

    CurrentIrql = level;
    BusEnd(index, USBD_STATUS_SUCCESS, STATUS_SUCCESS, 10);
    CurrentIrql = irql;
}

static void InlineSubmit(TX *t, RDCUCL_PIPE *p)
{
    TxInit(t, p, 10, 0);
    if (Submit(t) != RDCUCL_OK) Fatal("inline: submit failed");
}

#if RDCU_AW_INLINE_RETIRE
static int InlineCalls, InlineDepth, InlineMaxDepth;

static void InlineChainDone(RDCUCL_XFER *x)
{
    InlineDepth++;
    if (InlineDepth > InlineMaxDepth) InlineMaxDepth = InlineDepth;
    CHECK(KeGetCurrentIrql() == DISPATCH_LEVEL, "inline chain: retires at dispatch level");
    InlineCalls += InCompletion != 0;
    TDone(x);
    InlineDepth--;
}

static TX *InlineSecond;

static void InlineBusyDone(RDCUCL_XFER *x)
{
    RDCUCL_DEV *dev = x->Pipe->Dev;

    CHECK(dev->DpcBusy && InCompletion == 1 && DpcHead == NULL,
          "inline busy: retirement holds the DPC's ownership");
    InlineBusEnd(0, DISPATCH_LEVEL);
    CHECK(InlineSecond->Done == 0 && DpcHead == NULL,
          "inline busy: reentrant answer stays queued for the current owner");
    TDone(x);
}

static void InlineOrderDone(RDCUCL_XFER *x)
{
    CHECK(InlineSecond->Done == 1, "inline order: older slot delivered first");
    TDone(x);
}

static void InlineEndOther(void)
{
    InlineBusEnd(0, DISPATCH_LEVEL);
}

static void InlineEndDuringSubmit(PURB urb)
{
    (void)urb;
    InlineEndOther();
}

static void InlineCancelOther(RDCUCL_XFER *x)
{
    int cancels = Bus.Cancels;

    CHECK(InCompletion == 1 && InSubmitCall && InlineSecond->Done == 0,
          "inline cross-submit: A ran inside the sender of B");
    Cancel(InlineSecond);
    CHECK(Bus.Cancels == cancels, "inline cross-submit: B's sender owns the cancel");
    ((TX *)x)->Done++;
}

static void InlineDuringCancel(RDCUCL_XFER *x)
{
    CHECK(InCompletion == 1 && InCancelCall && InlineSecond->Done == 0,
          "inline cross-cancel: A ran inside the cancel of B");
    ((TX *)x)->Done++;
}

static void TestInlineCrossSlot(RDCUCL_DEV *dev, RDCUCL_PIPE *out)
{
    TX a, b;
    int cancels = Bus.Cancels;

    InlineSubmit(&a, out);
    TxInit(&b, out, 10, 0);
    InlineSecond = &b;
    a.X.Complete = InlineCancelOther;
    Bus.OnSubmit = InlineEndDuringSubmit;
    Bus.CancelSync = 1;
    CurrentIrql = DISPATCH_LEVEL;
    CHECK(Submit(&b) == RDCUCL_OK, "inline cross-submit: B submitted");
    CurrentIrql = PASSIVE_LEVEL;
    Bus.OnSubmit = NULL;
    CHECK(a.Done == 1 && b.Done == 0 && Bus.Cancels == cancels + 1 &&
          Bus.PendCount == 0 && DpcHead == &dev->Dpc,
          "inline cross-submit: sender cancelled B and queued its answer");
    RunDpcs();
    CHECK(a.Done == 1 && b.Done == 1 && b.St == RDCUCL_E_CANCELLED && !dev->DpcBusy,
          "inline cross-submit: both slots retired once");

    InlineSubmit(&a, out);
    InlineSubmit(&b, out);
    a.X.Complete = InlineDuringCancel;
    Bus.OnCancel = InlineEndOther;
    CurrentIrql = DISPATCH_LEVEL;
    Cancel(&b);
    CurrentIrql = PASSIVE_LEVEL;
    Bus.OnCancel = NULL;
    Bus.CancelSync = 0;
    CHECK(a.Done == 1 && b.Done == 0 && Bus.PendCount == 0 && DpcHead == &dev->Dpc,
          "inline cross-cancel: B stayed with its canceller until return");
    RunDpcs();
    CHECK(a.Done == 1 && b.Done == 1 && b.St == RDCUCL_E_CANCELLED && !dev->DpcBusy,
          "inline cross-cancel: both slots retired once");
}

static void InlineSubmitFromDone(RDCUCL_XFER *x)
{
    TX *t = (TX *)x;

    InlineDepth++;
    if (InlineDepth > InlineMaxDepth) InlineMaxDepth = InlineDepth;
    InlineCalls += InCompletion != 0;
    TDone(x);
    x->Complete = TDone;
    Bus.OnSubmit = InlineEndDuringSubmit;
    t->ResubmitSt = RdcuClXferSubmit(x);
    Bus.OnSubmit = NULL;
    InlineDepth--;
}

static void InlineCrossBindingAbort(void)
{
    TX *answer = InlineSecond;
    RDCUCL_DEV *dev = answer->X.Pipe->Dev;

    Bus.OnAbort = NULL;
    InlineBusEnd(1, DISPATCH_LEVEL);
    CHECK(answer->Done == 0 && dev->DoneCount == 1 && DpcHead == &dev->Dpc,
          "inline cross-binding drain: answer queued during another binding's abort");
    InlineBusEnd(0, DISPATCH_LEVEL);
}

static void TestInlineCrossBinding(RDCUCL_DEV *dev, RDCUCL_PIPE *out)
{
    RDCUCL_DEV *other = NULL;
    RDCUCL_PIPE *in;
    TX a, b;

    if (RdcuClAwBind(&Lower2, NULL, &other) != RDCUCL_OK || other == NULL) {
        Fatal("inline cross-binding: second bind failed");
    }
    RdcuClAwUseInlineRetire(other);
    in = Open(other, 0, 0, 0x81, 1, 512);
    InlineSubmit(&a, out);
    InlineSubmit(&b, in);
    a.X.Complete = InlineSubmitFromDone;
    b.X.Complete = InlineChainDone;
    InlineCalls = InlineDepth = InlineMaxDepth = 0;

    InlineBusEnd(0, DISPATCH_LEVEL);
    CHECK(a.Done == 1 && a.ResubmitSt == RDCUCL_OK && b.Done == 0 &&
          other->DoneCount == 1 && DpcHead == &other->Dpc,
          "inline cross-binding: nested answer queued on the second binding");
    RunDpcs();
    CHECK(b.Done == 1 && InlineCalls == 1 && InlineMaxDepth == 1,
          "inline cross-binding: at most one callback inline across both bindings");
    InlineBusEnd(0, DISPATCH_LEVEL);
    RunDpcs();
    CHECK(a.Done == 2 && !dev->DpcBusy && !other->DpcBusy,
          "inline cross-binding: resubmission and deferred answer each retired once");

    InlineSubmit(&a, out);
    InlineSubmit(&b, in);
    InlineSecond = &b;
    Bus.OnAbort = InlineCrossBindingAbort;
    CHECK(RdcuClPipeCancel(out) == RDCUCL_OK && Bus.OnAbort == NULL,
          "inline cross-binding drain: pipe cancel reached the lower stack");
    RunDpcs();
    CHECK(a.Done == 1 && b.Done == 1,
          "inline cross-binding drain: both answers delivered after cancel");

    InlineSubmit(&b, in);
    InlineSubmit(&a, out);
    InlineSecond = &a;
    Bus.OnAbort = InlineCrossBindingAbort;
    RdcuClAwUnbind(other);
    RunDpcs();
    CHECK(Bus.OnAbort == NULL && b.Done == 1 && a.Done == 1,
          "inline cross-binding drain: both answers delivered after unbind");
}

static void InlineDuringAbort(void)
{
    Bus.OnAbort = NULL;
    /* Answer the other pipe before the draining pipe can queue a DPC. */
    InlineBusEnd(1, DISPATCH_LEVEL);
    InlineBusEnd(0, DISPATCH_LEVEL);
}

static void InlineResetBegin(PVOID ctx)
{
    TX *t = (TX *)ctx;

    InlineBusEnd(0, DISPATCH_LEVEL);
    CHECK(t->Done == 0 && t->X.Pipe->Dev->DoneCount == 1,
          "inline reset entry: answer queued");
}

static const RDCUCL_AW_RESET_OPS InlineResetOps = { InlineResetBegin, NULL, NULL };

static void TestInlineDrain(RDCUCL_DEV *dev, RDCUCL_PIPE *out)
{
    RDCUCL_PIPE *in = Open(dev, 0, 0, 0x81, 1, 512);
    TX a, b;

    InlineSubmit(&a, out);
    InlineSubmit(&b, in);
    a.X.Complete = InlineChainDone;
    b.X.Complete = InlineChainDone;
    InlineCalls = InlineDepth = InlineMaxDepth = 0;
    Bus.OnAbort = InlineDuringAbort;
    CHECK(RdcuClPipeCancel(out) == RDCUCL_OK && Bus.OnAbort == NULL,
          "inline drain: the lower stack answered both slots during the abort");
    RunDpcs();
    CHECK(a.Done == 1 && b.Done == 1 && InlineCalls == 0,
          "inline drain: both pipes deferred their callbacks during the abort");
    CHECK(AwDrainsActive == 0, "inline drain: count back to zero after the drain");
    CHECK(RdcuClPipeClose(in) == RDCUCL_OK, "inline drain: second pipe closed");

    InlineSubmit(&a, out);
    out->Au.State = RDCUCL_AU_P_DRAINING;
    InlineBusEnd(0, DISPATCH_LEVEL);
    CHECK(a.Done == 0 && dev->DoneCount == 1, "inline draining pipe: answer queued");
    out->Au.State = RDCUCL_AU_P_OPEN;
    RunDpcs();

    InlineSubmit(&a, out);
    out->IdleWait = AW_IDLE_DRAINED;
    InlineBusEnd(0, DISPATCH_LEVEL);
    CHECK(a.Done == 0 && dev->DoneCount == 1, "inline idle wait: answer queued");
    RunDpcs();

    InlineSubmit(&a, out);
    CHECK(RdcuClAwSetReset(dev, &InlineResetOps, &a) == RDCUCL_OK,
          "inline reset entry: begin installed");
    (void)AwEntry(dev, AW_E_BEGIN, RDCUCL_OK);
    CHECK(RdcuClAwSetReset(dev, NULL, NULL) == RDCUCL_OK,
          "inline reset entry: begin removed");
    RunDpcs();
    CHECK(a.Done == 1, "inline reset entry: DPC delivered the answer");
}

static void TestInlineGuards(RDCUCL_DEV *dev, RDCUCL_PIPE *out)
{
    TX a, b;
    KIRQL irql;

    InlineSubmit(&a, out);
    InlineSubmit(&b, out);
    InlineSecond = &b;
    a.X.Complete = InlineBusyDone;
    InlineBusEnd(0, DISPATCH_LEVEL);
    CHECK(a.Done == 1 && b.Done == 0 && DpcHead == &dev->Dpc,
          "inline busy: remainder handed to the DPC after one retire");
    RunDpcs();
    CHECK(b.Done == 1 && !dev->DpcBusy, "inline busy: remainder retired exactly once");

    InlineSubmit(&a, out);
    InlineSubmit(&b, out);
    InlineSecond = &a;
    b.X.Complete = InlineOrderDone;
    InlineBusEnd(0, PASSIVE_LEVEL);
    /* Isolate the list guard from its normal busy owner. */
    dev->DpcBusy = FALSE;
    InlineBusEnd(0, DISPATCH_LEVEL);
    CHECK(a.Done == 0 && b.Done == 0 && dev->DoneCount == 2,
          "inline order: a nonempty list takes the new slot at its tail");
    RunDpcs();
    CHECK(a.Done == 1 && b.Done == 1, "inline order: both callbacks delivered");

    InlineSubmit(&a, out);
    dev->DpcPaused = TRUE;
    InlineBusEnd(0, DISPATCH_LEVEL);
    CHECK(a.Done == 0 && dev->DoneHead != NULL, "inline paused: answer queued");
    RunDpcs();
    CHECK(a.Done == 1 && !dev->DpcPaused, "inline paused: DPC delivered the answer");

    InlineSubmit(&a, out);
    /* Isolate Unbound from the KEPT state that normally accompanies it. */
    dev->Unbound = TRUE;
    InlineBusEnd(0, DISPATCH_LEVEL);
    CHECK(a.Done == 0 && dev->DoneHead != NULL, "inline unbound: answer queued");
    dev->Unbound = FALSE;
    RunDpcs();

    /* Force each state after submission to isolate its retirement guard. */
    InlineSubmit(&a, out);
    dev->Dead = TRUE;
    InlineBusEnd(0, DISPATCH_LEVEL);
    CHECK(a.Done == 0 && dev->DoneHead != NULL, "inline dead: answer queued");
    dev->Dead = FALSE;
    RunDpcs();

    InlineSubmit(&a, out);
    dev->Handoff = TRUE;
    InlineBusEnd(0, DISPATCH_LEVEL);
    CHECK(a.Done == 0 && dev->DoneHead != NULL, "inline handoff: answer queued");
    dev->Handoff = FALSE;
    RunDpcs();

    InlineSubmit(&a, out);
    dev->KeptSlots = 1;
    InlineBusEnd(0, DISPATCH_LEVEL);
    CHECK(a.Done == 0 && dev->DoneHead != NULL, "inline kept: answer queued");
    dev->KeptSlots = 0;
    RunDpcs();

    InlineSubmit(&a, out);
    dev->DpcWait = TRUE;
    InlineBusEnd(0, DISPATCH_LEVEL);
    CHECK(a.Done == 0 && dev->DoneCount == 1, "inline DPC wait: answer queued");
    RunDpcs();

    InlineSubmit(&a, out);
    TestInterruptsEnabled = 0;
    InlineBusEnd(0, DISPATCH_LEVEL);
    TestInterruptsEnabled = 1;
    CHECK(a.Done == 0 && dev->DoneHead != NULL, "inline IF clear: answer queued");
    RunDpcs();
    CHECK(a.Done == 1, "inline IF clear: DPC delivered the answer");

    InlineSubmit(&a, out);
    Bus.CancelSync = 1;
    irql = CurrentIrql;
    CurrentIrql = DISPATCH_LEVEL;
    Cancel(&a);
    CurrentIrql = irql;
    Bus.CancelSync = 0;
    CHECK(a.Done == 0 && DpcHead == &dev->Dpc, "inline cancel: cancel owns the IRP until return");
    RunDpcs();
    CHECK(a.Done == 1 && a.St == RDCUCL_E_CANCELLED && ContextBad == 0,
          "inline cancel: queued callback after the cancel");
}

static void TestInlineChain(RDCUCL_DEV *dev, RDCUCL_PIPE *out)
{
    TX a;
    KIRQL irql = CurrentIrql;
    int turns, before;

    Bus.EndAtOnce = 1;
    Bus.AtOnceBytes = 10;
    TxInit(&a, out, 10, 0);
    CurrentIrql = DISPATCH_LEVEL;
    CHECK(Submit(&a) == RDCUCL_OK && a.Done == 0 && DpcHead == &dev->Dpc,
          "inline submit: completion inside IoCallDriver stays deferred");
    CurrentIrql = irql;
    RunDpcs();
    CHECK(a.Done == 1, "inline submit: sender queued the answer");

    Bus.EndAtOnce = 0;
    InlineSubmit(&a, out);
    a.X.Complete = InlineChainDone;
    a.Resubmit = 99;
    InlineCalls = InlineDepth = InlineMaxDepth = 0;
    Bus.EndAtOnce = 1;
    InlineBusEnd(0, DISPATCH_LEVEL);
    CHECK(a.Done == 1 && InlineCalls == 1 && dev->DoneCount == 1 && DpcHead == &dev->Dpc,
          "inline chain: one retire and one queued answer before the IRP completion returns");
    (void)Pump();
    CHECK(a.Done == 34 && dev->DpcPaused && DpcHead == NULL && FireTimers(0) == 1,
          "inline chain: DPC retires the waiting slot and 32 late ones before the pause");
    for (turns = 0; turns < 8 && a.Done < 100; turns++) {
        before = a.Done;
        (void)FireTimers(1);
        (void)Pump();
        CHECK(a.Done > before && a.Done - before <= 33, "inline chain: bounded timer run");
    }
    CHECK(a.Done == 100 && turns == 2 && InlineCalls == 1 && InlineMaxDepth == 1 &&
          !dev->DpcBusy && DpcHead == NULL && FireTimers(0) == 0,
          "inline chain: ends without nested retirement or leftover work");
    Bus.EndAtOnce = 0;
}

static void TestInlineCredit(RDCUCL_DEV *dev, RDCUCL_PIPE *out)
{
    TX a;
    int turns;

    InlineSubmit(&a, out);
    a.X.Complete = InlineChainDone;
    a.Resubmit = 99;
    InlineCalls = InlineDepth = InlineMaxDepth = 0;
    /* One bus pass: each completion can post another URB, which the bus
       only answers after the previous completion routine has returned. */
    while (Bus.PendCount != 0 && DpcHead == NULL) {
        InlineBusEnd(0, DISPATCH_LEVEL);
    }
    CHECK(InlineCalls == AW_DPC_LATE && a.Done == InlineCalls &&
          dev->DoneCount == 1 && DpcHead == &dev->Dpc,
          "inline credit: the next answer after the limit was queued");
    /* Make the remaining answers available while the DPC owns the run. */
    Bus.EndAtOnce = 1;
    (void)Pump();
    CHECK(a.Done == 2 * AW_DPC_LATE + 1 && dev->DpcPaused &&
          DpcHead == NULL && FireTimers(0) == 1,
          "inline credit: the DPC paused after its waiting slot and 32 late slots");
    for (turns = 0; turns < 4 && dev->DpcPaused; turns++) {
        (void)FireTimers(1);
        (void)Pump();
    }
    Bus.EndAtOnce = 0;
    CHECK(a.Done == 100 && !dev->DpcBusy && InlineCalls == AW_DPC_LATE &&
          InlineMaxDepth == 1 && Bus.PendCount == 0 && FireTimers(0) == 0,
          "inline credit: timer runs retire the rest of the chain");
    InlineSubmit(&a, out);
    InlineBusEnd(0, DISPATCH_LEVEL);
    CHECK(a.Done == 1 && DpcHead == NULL, "inline credit: renewed after the DPC");
    RunDpcs();
}
#endif

static void TestInlineRetire(void)
{
    RDCUCL_DEV *dev;
    RDCUCL_PIPE *out;
    TX a;
    long base = Allocs;

    dev = BindHigh();
    out = Open(dev, 0, 0, 0x02, 2, 512);
    InlineSubmit(&a, out);
    InlineBusEnd(0, DISPATCH_LEVEL);
    CHECK(a.Done == 0 && DpcHead == &dev->Dpc, "inline disabled by default: queued");
    RunDpcs();
    CHECK(a.Done == 1 && !dev->DpcBusy, "inline disabled by default: DPC delivers");

    RdcuClAwUseInlineRetire(dev);
    InlineSubmit(&a, out);
    InlineBusEnd(0, PASSIVE_LEVEL);
    CHECK(a.Done == 0 && DpcHead == &dev->Dpc, "inline passive: queued");
    RunDpcs();
    CHECK(a.Done == 1 && !dev->DpcBusy, "inline passive: DPC delivers");

    InlineSubmit(&a, out);
    InlineBusEnd(0, DISPATCH_LEVEL);
#if RDCU_AW_INLINE_RETIRE
    CHECK(a.Done == 1 && DpcHead == NULL && !dev->DpcBusy,
          "inline dispatch: retired before returning without a DPC");
    InlineSubmit(&a, out);
    InlineBusEnd(0, DISPATCH_LEVEL);
    CHECK(a.Done == 1 && DpcHead == NULL && AwInlineActive == 0,
          "inline guard: released, next answer retires inline");
    RunDpcs();
    TestInlineCrossSlot(dev, out);
    TestInlineCrossBinding(dev, out);
    TestInlineDrain(dev, out);
    TestInlineGuards(dev, out);
    TestInlineChain(dev, out);
    TestInlineCredit(dev, out);
#else
    CHECK(a.Done == 0 && DpcHead == &dev->Dpc, "inline compiled out: opt-in leaves the path queued");
    RunDpcs();
    CHECK(a.Done == 1 && !dev->DpcBusy, "inline compiled out: DPC delivers");
#endif
    RdcuClAwUnbind(dev);
    CHECK(Allocs == base && DpcHead == NULL, "inline: all allocations released");
}

#if RDCU_AW_INLINE_RETIRE
typedef struct {
    TX Transfer;
    TH *Waiter;
    int Unbind;
    int Returned;
    RDCUCL_STATUS Status;
} INLINE_WAIT;

static INLINE_WAIT *InlineWait;

static void InlineRundownThread(PVOID ctx)
{
    INLINE_WAIT *w = (INLINE_WAIT *)ctx;

    CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL, "inline rundown: waiter in work context");
    if (w->Unbind) {
        RdcuClAwUnbind(w->Transfer.X.Pipe->Dev);
    } else {
        w->Status = RdcuClPipeCancel(w->Transfer.X.Pipe);
    }
    w->Returned = 1;
    (void)PsTerminateSystemThread(STATUS_SUCCESS);
}

static void InlineAfterPending(void)
{
    INLINE_WAIT *w = InlineWait;
    RDCUCL_DEV *dev = w->Transfer.X.Pipe->Dev;

    ThPass(1);
    /* If unbind escaped the gate it may already have freed the device. */
    if (w->Returned) Fatal("inline rundown: unbind missed the busy gate");
    CHECK(dev->DpcWait && w->Waiter->WaitN == 1 && w->Waiter->WaitO[0] == &dev->DpcIdle,
          "inline rundown: unbind waits for the last touch after the pipe drained");
}

static void InlineRundownDone(RDCUCL_XFER *x)
{
    INLINE_WAIT *w = (INLINE_WAIT *)x;

    TDone(x);
    if (!InCompletion) return;
    ThPass(1);
    CHECK(!w->Returned && w->Waiter->WaitN == 2 && w->Waiter->WaitO[0] == &x->Pipe->Idle &&
          ((PKTIMER)w->Waiter->WaitO[1])->Kind == 2,
          "inline rundown: pipe drain waits for the running callback");
    if (w->Unbind) {
        InlineWait = w;
        OnLetGo = InlineAfterPending;
    }
}

static void TestInlineRundown(int unbind)
{
    RDCUCL_DEV *dev;
    RDCUCL_PIPE *out;
    INLINE_WAIT w;
    HANDLE h;
    PVOID obj = NULL;
    long base = Allocs;
    int real = ThReal;

    dev = BindHigh();
    out = Open(dev, 0, 0, 0x02, 2, 512);
    RdcuClAwUseInlineRetire(dev);
    memset(&w, 0, sizeof(w));
    w.Unbind = unbind;
    InlineSubmit(&w.Transfer, out);
    w.Transfer.X.Complete = InlineRundownDone;
    ThReal = 1;
    if (PsCreateSystemThread(&h, 0, NULL, NULL, NULL, InlineRundownThread, &w) != STATUS_SUCCESS ||
        ObReferenceObjectByHandle(h, 0, NULL, 0, &obj, NULL) != STATUS_SUCCESS) {
        Fatal("inline rundown: waiter thread could not start");
    }
    w.Waiter = (TH *)obj;
    (void)ZwClose(h);
    InlineBusEnd(0, DISPATCH_LEVEL);
    CHECK(w.Transfer.Done == 1 && DpcHead == NULL, "inline rundown: completion returned without a DPC");
    (void)KeWaitForSingleObject(obj, Executive, KernelMode, FALSE, NULL);
    ObDereferenceObject(obj);
    if (!unbind) {
        CHECK(w.Status == RDCUCL_OK && !dev->DpcBusy, "inline rundown: drain returns after the callback");
        RdcuClAwUnbind(dev);
    }
    CHECK(w.Returned && Allocs == base && DpcHead == NULL,
          "inline rundown: waiter returned and device freed exactly once");
    ThReal = real;
}
#endif
#endif

/* ------------------------------------------------------------------ */
/* The WDM host's services                                            */
/* ------------------------------------------------------------------ */

static RDCUCL_STATUS HAttach(RDCUCL_HOST *h, RDCUCL_DEV *d, ULONG n, RDCUCL_INST **i)
{
    (void)h;
    (void)d;
    (void)n;
    *i = NULL;
    return RDCUCL_OK;
}

static void HDetach(RDCUCL_INST *i)
{
    (void)i;
}

static ULONG HWork(RDCUCL_INST *i, ULONG *nb)
{
    (void)i;
    (void)nb;
    return RDCUCL_WORK_IDLE;
}

static char LongLine[9000];

static RDCUCL_STATUS HRestore(RDCUCL_INST *i)
{
    (void)i;
    return RDCUCL_OK;
}

static const RDCUCL_SETTING HSettings[2] = {
    { "RdcUsbTestA", 5, 1, 10 },
    { "RdcUsbTestB", 0, 0, 1 }
};

static void TestHost(void)
{
    RDCUCL_CLASS cls;
    RDCUCL_HOST *host = NULL;
    RDCUCL_EVENT ev;
    RDCUCL_TOKEN tok;
    ULONG vals[2];
    ULONG v = 0;
    ULONG dev;
    UCHAR *p;
    long base = Allocs;
    ULONG t0;
    int urbs;

    memset(&cls, 0, sizeof(cls));
    cls.Version = RDCUCL_CONTRACT_VERSION;
    cls.Attach = HAttach;
    cls.Detach = HDetach;
    cls.Work = HWork;
    cls.Settings = HSettings;
    cls.SettingCount = 2;
    cls.Version = 0x99;
    CHECK(RdcuClWhCreate(&cls, NULL, &host) == RDCUCL_E_PARAM && host == NULL, "host: another contract version refused");
    cls.Version = RDCUCL_CONTRACT_VERSION;
    cls.Work = NULL;
    CHECK(RdcuClWhCreate(&cls, NULL, &host) == RDCUCL_E_PARAM, "host: no Work refused");
    cls.Work = HWork;
    cls.ResetRestore = HRestore;
    CHECK(RdcuClWhCreate(&cls, NULL, &host) == RDCUCL_E_PARAM, "host: a restore without an end refused");
    cls.ResetRestore = NULL;
    cls.Settings = NULL;
    CHECK(RdcuClWhCreate(&cls, NULL, &host) == RDCUCL_E_PARAM, "host: settings with no table refused");
    cls.Settings = HSettings;

    vals[0] = 7;
    vals[1] = 4;
    CHECK(RdcuClWhCreate(&cls, vals, &host) == RDCUCL_OK && host != NULL, "host: made");
    vals[0] = 1;
    CHECK(RdcuClConfigGet(host, 0, &v) == RDCUCL_OK && v == 7, "host: a setting as read, copied at the make");
    CHECK(RdcuClConfigGet(host, 1, &v) == RDCUCL_OK && v == 0, "host: a value outside Min..Max reads Default");
    v = 3;
    CHECK(RdcuClConfigGet(host, 2, &v) == RDCUCL_E_PARAM && v == 3, "host: no such index, untouched");
    CHECK(RdcuClWhInst(host) == NULL && RdcuClWhDev(host) == NULL, "host: no instance, no function");

    tok = RdcuClLock(host);
    CHECK(LocksHeld == 1, "host: the instance's lock a spin lock");
    RdcuClWakeWork(host);
    RdcuClTimerAt(host, 5);
    CHECK(LocksHeld == 1, "host: wake and timer with the lock held");
    RdcuClUnlock(host, tok);
    CHECK(LocksHeld == 0, "host: let go");

    RdcuClEventInit(host, &ev, RDCUCL_EVENT_SYNCHRONIZATION);
    t0 = RdcuClClockMs();
    CHECK(RdcuClEventWait(host, &ev, 30) == RDCUCL_WAIT_TIMED_OUT && RdcuClClockMs() - t0 == 30, "host: a wait times out at its time");
    RdcuClEventSet(host, &ev);
    CHECK(RdcuClEventWait(host, &ev, 30) == RDCUCL_WAIT_SIGNALLED, "host: signalled");
    CHECK(RdcuClEventWait(host, &ev, 1) == RDCUCL_WAIT_TIMED_OUT, "host: a synchronization event consumed");
    RdcuClEventInit(host, &ev, RDCUCL_EVENT_NOTIFICATION);
    RdcuClEventSet(host, &ev);
    CHECK(RdcuClEventWait(host, &ev, 1) == RDCUCL_WAIT_SIGNALLED && RdcuClEventWait(host, &ev, 1) == RDCUCL_WAIT_SIGNALLED,
          "host: a notification event stays set");
    RdcuClEventReset(host, &ev);
    CHECK(RdcuClEventWait(host, &ev, 1) == RDCUCL_WAIT_TIMED_OUT, "host: until reset");
    t0 = RdcuClClockMs();
    CHECK(RdcuClSleep(host, 250) == RDCUCL_WAIT_ELAPSED && RdcuClClockMs() - t0 == 250, "host: a sleep elapses");
    t0 = RdcuClClockMs();
    RdcuClStall(3000);
    CHECK(RdcuClClockMs() - t0 == 3, "host: a stall, the clock in milliseconds");

    p = (UCHAR *)RdcuClMemAlloc(40);
    CHECK(p != NULL && p[0] == 0 && p[39] == 0, "host: memory zeroed");
    RdcuClMemFree(p);
    RdcuClMemFree(NULL);
    p = (UCHAR *)RdcuClWhAllocPrefix(40, 19);
    CHECK(p != NULL && p[0] == 0 && p[18] == 0 && p[19] == 0xA5 && p[39] == 0xA5,
          "host: prefix clear leaves the pool payload untouched");
    RdcuClMemFree(p);
    CHECK(RdcuClWhAllocPrefix(19, 40) == NULL, "host: rejects clear beyond allocation");
    dev = 7;
    p = (UCHAR *)RdcuClDmaAlloc(host, 100, 256, &dev);
    CHECK(p != NULL && ((ULONG_PTR)p & (PAGE_SIZE - 1)) == 0 && p[0] == 0 && p[99] == 0 && Contig == 1,
          "host: transfer memory contiguous, page aligned, zeroed");
    CHECK(dev == (ULONG)(ULONG_PTR)p, "host: its device address, the physical address of its start");
    RdcuClDmaFree(host, p, 100);
    CHECK(Contig == 0, "host: given back as contiguous memory");
    dev = 7;
    CHECK(RdcuClDmaAlloc(host, 100, 3, &dev) == NULL && dev == 0, "host: an alignment not a power of two refused");
    CHECK(RdcuClDmaAlloc(host, 100, 2 * PAGE_SIZE, &dev) == NULL, "host: an alignment above a page refused");
    CHECK(RdcuClDmaAlloc(host, 0x80000000UL, 0x80000000UL, &dev) == NULL &&
          RdcuClDmaAlloc(host, 0xFFFFFFFFUL, 4096, &dev) == NULL && Contig == 0,
          "host: sizes past the bound refused before anything is allocated");
    LogText[0] = 0;
    CHECK(RdcuClLogLine("rdcuclwx line") && LogText[0] == 0, "host: a line queued, not given to the sink inside the call");
    memset(LongLine, 'x', sizeof(LongLine) - 1);
    LongLine[sizeof(LongLine) - 1] = 0;
    CHECK(!RdcuClLogLine(LongLine), "host: a line with no room dropped");

    /* the start: the bind, then the executor that the test's kernel does
       not make */
    BusReset(CfgHigh, sizeof(CfgHigh));
    ThreadsMade = 0;
    CHECK(RdcuClWhStart(host, &Lower, NULL, 0) == RDCUCL_E_NOMEM && ThreadsMade == 1,
          "host: no thread: E_NOMEM");
    CHECK(Bus.Selects == 1 && RdcuClWhDev(host) == NULL, "host: bound, then unbound");
    RdcuClWhStop(host);
    BusReset(CfgHigh, sizeof(CfgHigh));
    Bus.DescFailAt = 1;
    urbs = Bus.Urbs;
    CHECK(RdcuClWhStart(host, &Lower, NULL, 0) == RDCUCL_E_STALL && ThreadsMade == 1, "host: a bind that fails, no thread");
    CHECK(Bus.Urbs == urbs + 1, "host: one request sent");
    RdcuClWhDelete(host);
    CHECK(Allocs == base, "host: nothing left");
}

/* ------------------------------------------------------------------ */
/* The executor and the front end's calls (record 0031, section 13)    */
/* ------------------------------------------------------------------ */

/* A core of the test's: its Work waits as long as XSleepMs asks, and
   every entry and call notes the thread it ran on and whether a Work was
   running then. */
static struct {
    RDCUCL_HOST *Host;
    int Exec;                   /* the executor's thread, as Attach saw it */
    int InWork;
    int Works;
    int Attaches;
    int Detaches;
    int Deferreds;
    int Suspends;
    int Resumes;
    ULONG SuspendFlags;
    RDCUCL_STATUS ResumeResult;
    ULONG ResumeHint;           /* the hint the last Resume was given */
    int Beside;                /* an entry or call that ran beside a Work, or off the executor */
    int AttachFail;
    ULONG AgainMs;              /* the next due time requested by Work */
    ULONG SleepMs;              /* the next Work's wait */
    ULONG SleepGot;
    int Order;
    RDCUCL_DEV *AttachDev;      /* the device Attach was given */
    ULONG AttachIfn;            /* and the interface number */
} X;

static int XMark;

typedef struct {
    int Ran;
    int Thread;
    int InWork;
    int Order;
    RDCUCL_INST *Inst;
    RDCUCL_STATUS Result;       /* a caller thread's answer */
    RDCUCL_HOST *Host;
} XCALL;

static RDCUCL_STATUS XAttach(RDCUCL_HOST *h, RDCUCL_DEV *d, ULONG n, RDCUCL_INST **i)
{
    X.AttachDev = d;
    X.AttachIfn = n;
    X.Attaches++;
    X.Exec = ThCur;
    if (X.AttachFail) {
        return RDCUCL_E_STALL;
    }
    X.Host = h;
    *i = (RDCUCL_INST *)(PVOID)&XMark;
    return RDCUCL_OK;
}

static void XDetach(RDCUCL_INST *i)
{
    (void)i;
    X.Detaches++;
    if (X.InWork || ThCur != X.Exec) {
        X.Beside++;
    }
}

static ULONG XWork(RDCUCL_INST *i, ULONG *nb)
{
    ULONG ms = X.SleepMs;

    (void)i;
    if (X.InWork || ThCur != X.Exec) {
        X.Beside++;
    }
    X.Works++;
    X.InWork = 1;
    X.SleepMs = 0;
    if (ms != 0) {
        X.SleepGot = RdcuClSleep(X.Host, ms);
    }
    X.InWork = 0;
    if (X.AgainMs != 0) {
        *nb = RdcuClClockMs() + X.AgainMs;
        return RDCUCL_WORK_PASS_DONE;
    }
    return RDCUCL_WORK_IDLE;
}

static void XDeferred(RDCUCL_INST *i)
{
    (void)i;
    X.Deferreds++;
}

static ULONG XSuspend(RDCUCL_INST *i)
{
    if (X.InWork || ThCur != X.Exec || i != (RDCUCL_INST *)(PVOID)&XMark) {
        X.Beside++;
    }
    X.Suspends++;
    return X.SuspendFlags;
}

static RDCUCL_STATUS XResume(RDCUCL_INST *i, ULONG hint)
{
    if (X.InWork || ThCur != X.Exec || i != (RDCUCL_INST *)(PVOID)&XMark) {
        X.Beside++;
    }
    X.Resumes++;
    X.ResumeHint = hint;
    return X.ResumeResult;
}

static void XCallFn(RDCUCL_INST *inst, PVOID ctx)
{
    XCALL *c = (XCALL *)ctx;

    c->Ran++;
    c->Thread = ThCur;
    c->InWork = X.InWork;
    c->Order = ++X.Order;
    c->Inst = inst;
}

/* A thread of the test's that makes one call. */
static void XCaller(PVOID ctx)
{
    XCALL *c = (XCALL *)ctx;

    c->Result = RdcuClWhCall(c->Host, XCallFn, c);
    (void)PsTerminateSystemThread(STATUS_SUCCESS);
}

/* The test's thread waits ms of the test's time, letting the others run. */
static void XLetRun(ULONG ms)
{
    KEVENT ev;
    KTIMER timer;
    LARGE_INTEGER due;

    due.QuadPart = -(LONGLONG)ms * 10000;
    if (TimedWaitLosesWake) {
        KeInitializeTimerEx(&timer, NotificationTimer);
        (void)KeSetTimer(&timer, due, NULL);
        (void)KeWaitForSingleObject(&timer, 0, 0, FALSE, NULL);
        (void)KeCancelTimer(&timer);
        return;
    }
    KeInitializeEvent(&ev, NotificationEvent, FALSE);
    if (KeWaitForSingleObject(&ev, 0, 0, FALSE, &due) != STATUS_TIMEOUT) {
        Fatal("the test's own wait ended early");
    }
}

static PVOID XCallerStart(XCALL *c, RDCUCL_HOST *host)
{
    HANDLE h;
    PVOID obj = NULL;

    memset(c, 0, sizeof(*c));
    c->Host = host;
    c->Result = 99;
    if (PsCreateSystemThread(&h, 0, NULL, NULL, NULL, XCaller, c) != STATUS_SUCCESS ||
        ObReferenceObjectByHandle(h, 0, NULL, 0, &obj, NULL) != STATUS_SUCCESS) {
        Fatal("the test's caller thread");
    }
    (void)ZwClose(h);
    return obj;
}

static void XCallerJoin(PVOID obj)
{
    (void)KeWaitForSingleObject(obj, 0, 0, FALSE, NULL);
    ObDereferenceObject(obj);
}

static void TestPowerResume(RDCUCL_HOST *host)
{
    static const NTSTATUS Unsupported[] = {
        STATUS_INVALID_DEVICE_REQUEST, STATUS_PENDING,
        STATUS_INVALID_PARAMETER, STATUS_SUCCESS
    };
    RDCUCL_WH_POWER power;
    RDCUCL_DEV *dev = RdcuClWhDev(host);
    ULONG flags = 0;
    unsigned i;

    memset(&power, 0, sizeof(power));
    memset(&RBus, 0, sizeof(RBus));
    X.SuspendFlags = RDCUCL_SUSPEND_QUIET;
    CHECK(RdcuClWhSuspend(host, &flags) == RDCUCL_OK && flags == X.SuspendFlags,
          "resume: QUIET carried out of the executor");
    RdcuClWhPowerDeclare(host, &power, flags);
    CHECK(RdcuClWhPowerWake(host, &power) == RDCUCL_OK &&
          X.ResumeHint == RDCUCL_RESUME_SAME && RBus.Count == 0,
          "resume: a core without KEEP uses SAME and never talks to the bus");

    X.SuspendFlags |= RDCUCL_SUSPEND_KEEP;
    CHECK(RdcuClWhSuspend(host, &flags) == RDCUCL_OK && flags == X.SuspendFlags,
          "resume: KEEP carried out of the executor");
    for (i = 0; i < sizeof(Unsupported) / sizeof(Unsupported[0]); i++) {
        memset(&RBus, 0, sizeof(RBus));
        RBus.UnsupportedStatus = Unsupported[i];
        CHECK(RdcuClAwResumeState(dev, RDCUCL_AW_RESUME_QUERY, 0, NULL, NULL) ==
              RDCUCL_E_NOT_SUPPLIED, "resume: unsupported completion supplies no answer");
        RBus.Count = 0;
        RdcuClWhPowerDeclare(host, &power, flags);
        CHECK(!power.Declared && RdcuClWhPowerWake(host, &power) == RDCUCL_OK &&
              X.ResumeHint == RDCUCL_RESUME_SAME && RBus.Count == 1 && RBus.Ops[0] == 'W',
              "resume: bus without the request falls back to SAME");
    }

    for (i = 0; i < 2; i++) {
        memset(&RBus, 0, sizeof(RBus));
        RBus.Supported = 1;
        RBus.RefuseWithdraw = (i == 0);
        RBus.RefuseDeclare = (i == 1);
        RdcuClWhPowerDeclare(host, &power, flags);
        CHECK(!power.Declared && RdcuClWhPowerWake(host, &power) == RDCUCL_OK &&
              X.ResumeHint == RDCUCL_RESUME_SAME &&
              strcmp(RBus.Ops, i == 0 ? "W" : "WD") == 0,
              "resume: failure before the declaration leaves the old SAME path");
    }

    memset(&RBus, 0, sizeof(RBus));
    RBus.Supported = 1;
    RBus.Epoch = 5;
    (void)RdcuClWhSuspend(host, &flags);
    RdcuClWhPowerDeclare(host, &power, flags);
    CHECK(RdcuClWhPowerWake(host, &power) == RDCUCL_OK &&
          X.ResumeHint == RDCUCL_RESUME_SAME && strcmp(RBus.Ops, "WDQWR") == 0 &&
          RBus.Report == RDCUCL_AW_RESUME_RPT_SAME, "resume: unchanged epoch and SAME report");

    memset(RBus.Ops, 0, sizeof(RBus.Ops));
    RBus.Count = 0;
    (void)RdcuClWhSuspend(host, &flags);
    RdcuClWhPowerDeclare(host, &power, flags);
    RBus.Epoch++;
    RBus.Pending = 1;
    CHECK(RdcuClWhPowerWake(host, &power) == RDCUCL_OK &&
          X.ResumeHint == RDCUCL_RESUME_KEPT && strcmp(RBus.Ops, "WDQQWR") == 0 &&
          RBus.Report == RDCUCL_AW_RESUME_RPT_VERIFIED, "resume: pending, then changed epoch and verified report");

    (void)RdcuClWhSuspend(host, &flags);
    RBus.Count = 0;
    RdcuClWhPowerDeclare(host, &power, flags);
    RBus.Epoch++;
    X.ResumeResult = RDCUCL_E_GONE;
    CHECK(RdcuClWhPowerWake(host, &power) == RDCUCL_E_GONE &&
          X.ResumeHint == RDCUCL_RESUME_KEPT && RBus.Report == RDCUCL_AW_RESUME_RPT_FAILED,
          "resume: a failed identity check reaches the front end and the bus");

    (void)RdcuClWhSuspend(host, &flags);
    RBus.Count = 0;
    RdcuClWhPowerDeclare(host, &power, flags);
    RBus.RefuseWithdraw = 1;
    CHECK(RdcuClWhPowerWake(host, &power) == RDCUCL_E_GONE &&
          X.ResumeHint == RDCUCL_RESUME_LOST && RBus.Count == 5 &&
          RBus.Report == RDCUCL_AW_RESUME_RPT_FAILED, "resume: a refused withdrawal gives LOST");

    for (i = 0; i < 3; i++) {
        memset(&RBus, 0, sizeof(RBus));
        RBus.Supported = 1;
        RdcuClWhPowerDeclare(host, &power, flags);
        if (i == 0) {
            RBus.State = 2;    /* RDCU_RESUME_FAILED */
        } else if (i == 1) {
            RBus.Pending = 1;
            RBus.FailQuery = 1;
        } else {
            RBus.ExpireQuery = 1;
        }
        CHECK(RdcuClWhPowerWake(host, &power) == RDCUCL_E_GONE &&
              X.ResumeHint == RDCUCL_RESUME_LOST &&
              strcmp(RBus.Ops, i == 1 ? "WDQQWR" : "WDQWR") == 0 &&
              RBus.Report == RDCUCL_AW_RESUME_RPT_FAILED && !power.Declared,
              "resume: failed bus state, query error or expired deadline gives LOST");
    }

    memset(&RBus, 0, sizeof(RBus));
    RBus.Supported = 1;
    (void)RdcuClWhSuspend(host, &flags);
    RdcuClWhPowerDeclare(host, &power, flags);
    RdcuClWhPowerWithdraw(host, &power);
    CHECK(strcmp(RBus.Ops, "WDW") == 0 && !power.Declared,
          "resume: stop while held withdraws without resuming");
    X.SuspendFlags = X.ResumeHint = 0;
    X.ResumeResult = RDCUCL_OK;
}

typedef struct PostTest {
    RDCUCL_HOST *Host;
    KEVENT Ready;
    int Order;
    int Hold;
} POST_TEST;

typedef struct PostValue {
    POST_TEST *Test;
    int Value;
} POST_VALUE;

static void PostRead(RDCUCL_INST *inst, PVOID ctx)
{
    POST_VALUE *a = (POST_VALUE *)ctx;

    (void)inst;
    a->Test->Order = 10 * a->Test->Order + a->Value;
}

static void PostFromTurn(RDCUCL_INST *inst, PVOID ctx)
{
    POST_TEST *p = (POST_TEST *)ctx;
    POST_VALUE a;
    long base = Allocs;

    (void)inst;
    a.Test = p;
    a.Value = 9;
    AllocFailAt = AllocSeen + 1;
    CHECK(RdcuClWhPost(p->Host, PostRead, &a, sizeof(a)) == RDCUCL_E_NOMEM &&
          Allocs == base, "post: no memory leaves nothing queued");
    AllocFailAt = 0;
    a.Value = 1;
    CHECK(RdcuClWhPost(p->Host, PostRead, &a, sizeof(a)) == RDCUCL_OK,
          "post: the owner can post to its own queue");
    a.Value = 2;
    CHECK(RdcuClWhPost(p->Host, PostRead, &a, sizeof(a)) == RDCUCL_OK,
          "post: a second record is queued");
    a.Value = 9;
    CHECK(p->Order == 0 && Allocs == base + 2, "post: one allocation per pending record");
    if (p->Hold) {
        (void)KeSetEvent(&p->Ready, IO_NO_INCREMENT, FALSE);
        CHECK(RdcuClSleep(p->Host, 1000) == RDCUCL_WAIT_CANCELLED,
              "post: stop closes admission while the owner holds the turn");
    }
}

static VOID PostCaller(PVOID ctx)
{
    POST_TEST *p = (POST_TEST *)ctx;

    (void)RdcuClWhCall(p->Host, PostFromTurn, p);
    (void)PsTerminateSystemThread(STATUS_SUCCESS);
}

static void TestPost(void)
{
    RDCUCL_CLASS cls;
    POST_TEST p;
    POST_VALUE a;
    HANDLE caller;
    PVOID obj = NULL;
    long base = Allocs;

    memset(&cls, 0, sizeof(cls));
    memset(&X, 0, sizeof(X));
    memset(&p, 0, sizeof(p));
    cls.Version = RDCUCL_CONTRACT_VERSION;
    cls.Attach = XAttach;
    cls.Detach = XDetach;
    cls.Work = XWork;
    ThReal = 1;
    CHECK(RdcuClWhCreate(&cls, NULL, &p.Host) == RDCUCL_OK, "post: host created");
    CHECK(RdcuClWhPost(p.Host, PostRead, NULL, 0) == RDCUCL_E_CANCELLED &&
          RdcuClWhPost(p.Host, PostRead, NULL, 1) == RDCUCL_E_PARAM,
          "post: closed admission and invalid arguments");
    CHECK(RdcuClWhStart(p.Host, NULL, NULL, 0) == RDCUCL_OK, "post: host started");
    (void)RdcuClWhCall(p.Host, PostFromTurn, &p);
    a.Test = &p;
    a.Value = 3;
    (void)RdcuClWhCall(p.Host, PostRead, &a);
    CHECK(p.Order == 123, "post: copied arguments and FIFO order with a later call");

    p.Hold = 1;
    p.Order = 0;
    KeInitializeEvent(&p.Ready, NotificationEvent, FALSE);
    if (PsCreateSystemThread(&caller, 0, NULL, NULL, NULL, PostCaller, &p) != STATUS_SUCCESS ||
        ObReferenceObjectByHandle(caller, 0, NULL, 0, &obj, NULL) != STATUS_SUCCESS) {
        Fatal("post: making the caller thread");
    }
    (void)ZwClose(caller);
    (void)KeWaitForSingleObject(&p.Ready, Executive, KernelMode, FALSE, NULL);
    RdcuClWhStop(p.Host);
    XCallerJoin(obj);
    CHECK(p.Order == 0, "post: stop drops queued functions");
    RdcuClWhDelete(p.Host);
    CHECK(Allocs == base && ThAllGone(), "post: stop frees all queued records");
    ThReal = 0;
}

static void TestWaitTimer(void)
{
    KEVENT event;
    PVOID obj = &event;

    KeInitializeEvent(&event, NotificationEvent, TRUE);
    CHECK(ActiveTimers == 0 && RdcuClAwWaitMs(1, &obj, 100) == STATUS_WAIT_0 &&
          ActiveTimers == 0, "timer: an event-ended wait leaves no active timer");
}

static void TestHostCall(void)
{
    RDCUCL_CLASS cls;
    RDCUCL_HOST *host = NULL;
    XCALL c1;
    XCALL c2;
    XCALL c3;
    PVOID t1;
    PVOID t2;
    ULONG t0;
    long base = Allocs;

    memset(&X, 0, sizeof(X));
    memset(&cls, 0, sizeof(cls));
    cls.Version = RDCUCL_CONTRACT_VERSION;
    cls.Attach = XAttach;
    cls.Detach = XDetach;
    cls.Work = XWork;
    cls.Deferred = XDeferred;
    cls.Suspend = XSuspend;
    cls.Resume = XResume;
    ThReal = 1;
    ThreadsMade = 0;
    CHECK(RdcuClWhCreate(&cls, NULL, &host) == RDCUCL_OK, "call: host made");
    memset(&c1, 0, sizeof(c1));
    CHECK(RdcuClWhCall(host, XCallFn, &c1) == RDCUCL_E_CANCELLED && c1.Ran == 0,
          "call: before the start, cancelled and not run");
    NullCurrentThread = 1;
    CHECK(RdcuClWhCall(host, XCallFn, &c1) == RDCUCL_E_CANCELLED && c1.Ran == 0,
          "call: a null thread cannot own an unheld turn");
    NullCurrentThread = 0;
    CHECK(RdcuClWhCall(NULL, XCallFn, &c1) == RDCUCL_E_PARAM && RdcuClWhCall(host, NULL, &c1) == RDCUCL_E_PARAM &&
          RdcuClWhSuspend(NULL, NULL) == RDCUCL_E_PARAM && RdcuClWhResume(NULL, RDCUCL_RESUME_SAME) == RDCUCL_E_PARAM,
          "call: no host, no function refused");
    CHECK(RdcuClWhSuspend(host, NULL) == RDCUCL_E_CANCELLED && X.Suspends == 0, "call: a suspend before the start, cancelled");

    /* the start: the executor runs Attach, the deferred thread is made */
    BusReset(CfgHigh, sizeof(CfgHigh));
    CHECK(RdcuClWhStart(host, &Lower, NULL, 0) == RDCUCL_OK && ThreadsMade == 2 && X.Attaches == 1 &&
          X.Exec != 0, "call: started, Attach on the executor, two threads");
    CHECK(RdcuClWhInst(host) == (RDCUCL_INST *)(PVOID)&XMark, "call: the instance");
#if defined(RDCU_TEST_AW_INLINE) && RDCU_AW_INLINE_RETIRE
    CHECK(!RdcuClWhDev(host)->InlineRetire, "inline host: a new binding defaults to queued retirement");
    RdcuClWhUseInlineRetire(host);
    CHECK(RdcuClWhDev(host)->InlineRetire, "inline host: opt-in reaches the existing binding");
#endif
    XLetRun(10);
    CHECK(X.Works >= 1 && X.Beside == 0, "call: Work run after Attach, on the executor");

    /* a call with the executor idle */
    memset(&c1, 0, sizeof(c1));
    CHECK(RdcuClWhCall(host, XCallFn, &c1) == RDCUCL_OK && c1.Ran == 1 && c1.Thread == X.Exec &&
          c1.Inst == (RDCUCL_INST *)(PVOID)&XMark && c1.InWork == 0,
          "call: run on the executor with its instance, and answered");

    /* a call made while a Work waits: run after that Work returns */
    X.SleepMs = 50;
    RdcuClWakeWork(host);
    XLetRun(10);
    CHECK(X.InWork == 1, "call: a Work is parked in its wait");
    t0 = RdcuClClockMs();
    memset(&c2, 0, sizeof(c2));
    CHECK(RdcuClWhCall(host, XCallFn, &c2) == RDCUCL_OK && c2.Ran == 1 && c2.InWork == 0 && c2.Thread == X.Exec,
          "call: not beside the Work, on the executor");
    CHECK(RdcuClClockMs() - t0 >= 40 && X.SleepGot == RDCUCL_WAIT_ELAPSED, "call: answered once the Work's wait had elapsed");

    /* two calls queued behind a Work: run in the order made */
    X.SleepMs = 50;
    RdcuClWakeWork(host);
    XLetRun(10);
    t1 = XCallerStart(&c1, host);
    XLetRun(5);
    CHECK(c1.Result == 99 && c1.Ran == 0, "call: the first waits behind the Work");
    memset(&c2, 0, sizeof(c2));
    CHECK(RdcuClWhCall(host, XCallFn, &c2) == RDCUCL_OK, "call: the second answered");
    XCallerJoin(t1);
    CHECK(c1.Result == RDCUCL_OK && c1.Ran == 1 && c2.Ran == 1 && c1.Order < c2.Order && c1.InWork == 0 && c2.InWork == 0,
          "call: both run, in the order made, neither beside the Work");

    /* the class table's Suspend and Resume, through the executor */
    X.SleepMs = 50;
    RdcuClWakeWork(host);
    XLetRun(10);
    CHECK(RdcuClWhSuspend(host, NULL) == RDCUCL_OK && X.Suspends == 1, "call: Suspend run");
    X.SleepMs = 50;
    RdcuClWakeWork(host);
    XLetRun(10);
    X.ResumeHint = 99UL;
    CHECK(RdcuClWhResume(host, RDCUCL_RESUME_SAME) == RDCUCL_OK && X.Resumes == 1 && X.Beside == 0,
          "call: Resume run; neither beside a Work nor off the executor");
    CHECK(X.ResumeHint == RDCUCL_RESUME_SAME, "call: Resume given the hint SAME (record 0033)");
    cls.Suspend = NULL;
    cls.Resume = NULL;
    CHECK(RdcuClWhSuspend(host, NULL) == RDCUCL_OK && RdcuClWhResume(host, RDCUCL_RESUME_SAME) == RDCUCL_OK && X.Suspends == 1 && X.Resumes == 1,
          "call: a table with no Suspend or Resume, nothing run");
    cls.Suspend = XSuspend;
    cls.Resume = XResume;

    TestPowerResume(host);

    /* a call waiting when the detach begins: answered cancelled, not run;
       one asked once the detach has begun: answered cancelled at once */
    X.SleepMs = 500;
    RdcuClWakeWork(host);
    XLetRun(10);
    t1 = XCallerStart(&c1, host);
    XLetRun(5);
    CHECK(c1.Result == 99 && X.InWork == 1, "call: one waits behind a long Work");
    t2 = XCallerStart(&c2, host);
    RdcuClWhStop(host);
    XCallerJoin(t1);
    XCallerJoin(t2);
    CHECK(c1.Result == RDCUCL_E_CANCELLED && c1.Ran == 0, "call: waiting at the detach, cancelled and not run");
    CHECK(c2.Result == RDCUCL_E_CANCELLED && c2.Ran == 0, "call: asked during the detach, cancelled and not run");
    CHECK(X.SleepGot == RDCUCL_WAIT_CANCELLED && X.Detaches == 1 && X.Beside == 0,
          "call: the Work's wait cancelled, Detach on the executor after it");
    memset(&c3, 0, sizeof(c3));
    CHECK(RdcuClWhCall(host, XCallFn, &c3) == RDCUCL_E_CANCELLED && c3.Ran == 0 && RdcuClWhResume(host, RDCUCL_RESUME_SAME) == RDCUCL_E_CANCELLED,
          "call: after the stop, cancelled");
    CHECK(ThAllGone(), "call: both threads ended, their objects let go");

    /* started again, the handle kept where the object cannot be
       referenced: calls run again */
    ObRefFail = 1;
    BusReset(CfgHigh, sizeof(CfgHigh));
    CHECK(RdcuClWhStart(host, &Lower, NULL, 0) == RDCUCL_OK && X.Attaches == 2, "call: started again");
#if defined(RDCU_TEST_AW_INLINE) && RDCU_AW_INLINE_RETIRE
    CHECK(RdcuClWhDev(host)->InlineRetire, "inline host: the next binding gets the saved opt-in");
#endif
    memset(&c3, 0, sizeof(c3));
    CHECK(RdcuClWhCall(host, XCallFn, &c3) == RDCUCL_OK && c3.Ran == 1 && c3.Thread == X.Exec, "call: run after a restart");
    RdcuClWhStop(host);
    ObRefFail = 0;
    CHECK(X.Detaches == 2 && ThAllGone(), "call: stopped, each thread's end waited for on its handle");

    /* an Attach that fails: no call taken */
    X.AttachFail = 1;
    BusReset(CfgHigh, sizeof(CfgHigh));
    CHECK(RdcuClWhStart(host, &Lower, NULL, 0) == RDCUCL_E_STALL, "call: an Attach that fails");
    memset(&c3, 0, sizeof(c3));
    CHECK(RdcuClWhCall(host, XCallFn, &c3) == RDCUCL_E_CANCELLED && c3.Ran == 0, "call: none taken after it");
    X.AttachFail = 0;

    /* the deferred thread made last refused: the instance detached */
    ThreadFailAt = ThreadsMade + 2;
    BusReset(CfgHigh, sizeof(CfgHigh));
    CHECK(RdcuClWhStart(host, &Lower, NULL, 0) == RDCUCL_E_NOMEM && X.Detaches == 3, "call: no deferred thread, detached");
    ThreadFailAt = 0;
    CHECK(RdcuClWhCall(host, XCallFn, &c3) == RDCUCL_E_CANCELLED && c3.Ran == 0, "call: none taken after it");
    RdcuClWhDelete(host);
    CHECK(ThAllGone() && Allocs == base && X.Beside == 0, "call: nothing left");
    CHECK(WdmAsks >= 1 && WdmAskMajor == 1 && WdmAskMinor == 0x10 && Delays == 2,
          "call: WDM 1.10 asked at each start; answered, each thread's end waited on the thread, only the bus poll paused");
    ThReal = 0;
}

/* ------------------------------------------------------------------ */
/* A host with no lower device (design record 0047, section 6)         */
/* ------------------------------------------------------------------ */

/* An instance over no function of its own, as the storage unit core over
   the UAS engine: no bind and no IRP, Attach given no device and the
   interface number as given, no interface to match refused, Work and the
   front end's calls run on the executor, the stop as for any instance. */
static RDCUCL_STATUS SjAttach(RDCUCL_HOST *h, RDCUCL_DEV *d, ULONG n, RDCUCL_INST **i)
{
    RDCUCL_STATUS st;
    CHECK(n == 0 && Bus.Selects == 1 && Bus.SelInfos == 1 &&
          Bus.SelIf[0] == 0 && Bus.SelAlt[0] == 0 && Bus.SelPipes[0] == 2,
          "StoreJet: SELECT_CONFIGURATION alternate 0 before Attach");
    st = RdcuClIfSelect(d, n, 1);
    CHECK(st == RDCUCL_OK && Bus.Selects == 2 && Bus.SelInfos == 1 &&
          Bus.SelIf[0] == 0 && Bus.SelAlt[0] == 1 && Bus.SelPipes[0] == 4,
          "StoreJet: SELECT_INTERFACE alternate 1 with four pipes");
    if (st != RDCUCL_OK)
        return st;
    return XAttach(h, d, n, i);
}

static void TestStoreJet(void)
{
    RDCUCL_CLASS cls;
    RDCUCL_MATCH row;
    RDCUCL_HOST *host = NULL;
    int leg;
    long base = Allocs;

    memset(&cls, 0, sizeof(cls));
    memset(&row, 0, sizeof(row));
    row.Fields = RDCUCL_MATCH_CLASS | RDCUCL_MATCH_SUBCLASS | RDCUCL_MATCH_PROTOCOL;
    row.Class = 0x08;
    row.SubClass = 0x06;
    row.Protocol = 0x62;
    cls.Version = RDCUCL_CONTRACT_VERSION;
    cls.Match = &row;
    cls.MatchCount = 1;
    cls.Attach = SjAttach;
    cls.Detach = XDetach;
    cls.Work = XWork;
    ThReal = 1;
    for (leg = 0; leg < 3; leg++) {
        RDCUCL_DEV_INFO info;
        const UCHAR *expected = leg == 1 ? SjSuper : SjHigh;
        ULONG length = leg == 1 ? sizeof(SjSuper) : sizeof(SjHigh);

        memset(&X, 0, sizeof(X));
        ThreadsMade = 0;
        BusReset(leg != 0 ? SjSuper : SjHigh, leg != 0 ? sizeof(SjSuper) : sizeof(SjHigh));
        Bus.Device = SjDevice;
        Bus.SelExpect = expected;
        Bus.HighSpeed = leg == 2 ? 1 : -1;
        CHECK(RdcuClWhCreate(&cls, NULL, &host) == RDCUCL_OK, "StoreJet: host made");
        CHECK(RdcuClWhStart(host, &Lower, NULL, RDCUCL_WH_IF_MATCH) == RDCUCL_OK &&
              X.Attaches == 1 && X.AttachIfn == 0, "StoreJet: match gives interface 0 and Attach runs");
        CHECK(RdcuClDevInfo(RdcuClWhDev(host), &info) == RDCUCL_OK &&
              info.Speed == (leg == 1 ? RDCUCL_SPEED_SUPER : RDCUCL_SPEED_HIGH) &&
              info.ConfigLength == length && memcmp(info.Config, expected, length) == 0 &&
              Bus.SelBadLength == 0, "StoreJet: speed and descriptor sent to both bus and core");
        RdcuClWhStop(host);
        RdcuClWhDelete(host);
        CHECK(Allocs == base && ThAllGone(), "StoreJet: no host or thread left");
    }
    ThReal = 0;
}

#ifdef RDCU_TEST_UAS
static void TestStoreJetPower(RDCUCL_HOST *host)
{
    RDCUCL_WH_POWER power;
    ULONG flags;
    int wake;

    memset(&power, 0, sizeof(power));
    SjPower = 1;
    SjSerial = 'A';
    for (wake = 0; wake < 3; wake++) {
        memset(&RBus, 0, sizeof(RBus));
        RBus.Supported = 1;
        RBus.Epoch = (ULONG)wake;
        SjStage = 8;
        CHECK(RdcuClWhSuspend(host, &flags) == RDCUCL_OK &&
              flags == (RDCUCL_SUSPEND_QUIET | RDCUCL_SUSPEND_KEEP) && SjStage == 32,
              "StoreJet: the real engine flushes, reads identity, and promises KEEP");
        RdcuClWhPowerDeclare(host, &power, flags);
        SjStage = 12;
        if (wake != 0) {
            RBus.Epoch++;
        }
        if (wake == 2) {
            SjSerial = 'B';
        }
        CHECK(RdcuClWhPowerWake(host, &power) == (wake == 2 ? RDCUCL_E_GONE : RDCUCL_OK),
              "StoreJet: the wake answers from the engine");
        CHECK(SjStage == (wake == 0 ? 12 : 32) && RBus.Report == (ULONG)(wake + 2),
              "StoreJet: only changed epochs read identity, and a changed serial fails");
    }
    CHECK(Bus.Cycles == 1, "StoreJet: an identity mismatch cycles the port");
    SjPower = 0;
}

static void TestStoreJetUas(void)
{
    RDCUCL_HOST *host = NULL;
    RDCUUAS_LUN_INFO luns;
    RDCUCL_STATUS st;
    UCHAR config[sizeof(SjSuper)];
    long base = Allocs;
    int high;

    memcpy(config, SjSuper, sizeof(config));
    /* The XP EHCI capture has bMaxBurst 0 on the 0x04 command pipe. */
    config[113] = 0;
    ThReal = 1;
    for (high = 0; high <= 1; high++) {
        BusReset(config, sizeof(config));
        Bus.Device = SjDevice;
        Bus.HighSpeed = high ? 1 : -1;
        Bus.SelExpect = high ? SjHigh : config;
        SjStage = 0;
        if (RdcuClWhCreate(&RdcuUasClass, NULL, &host) != RDCUCL_OK) {
            Fatal("StoreJet UAS: host creation failed");
        }
        st = RdcuClWhStart(host, &Lower, NULL, RDCUCL_WH_IF_MATCH);
        if (high) {
            CHECK(st == RDCUCL_OK, "StoreJet UAS: the engine attaches at High Speed");
            if (st == RDCUCL_OK) {
                RdcuUasLunInfo(RdcuClWhInst(host), &luns);
                CHECK(!luns.Streamed && luns.Count == 1, "StoreJet UAS: one LUN bound streamless");
            }
            CHECK(SjStage == 8 && SBus.V1Queries == 0,
                  "StoreJet UAS: discovery commands ran without asking for streams");
            if (st == RDCUCL_OK) {
                TestStoreJetPower(host);
            }
        } else {
            CHECK(st == RDCUCL_E_NOT_SUPPLIED && SjStage == 0 && SBus.V1Queries == 1,
                  "StoreJet UAS: no speed answer preserves the streams requirement");
        }
        CHECK(Bus.SelBadLength == 0, "StoreJet UAS: the expected configuration was selected");
        SjStage = -1;
        RdcuClWhStop(host);
        RdcuClWhDelete(host);
        CHECK(Allocs == base && ThAllGone(), "StoreJet UAS: no host or thread left");
    }
    ThReal = 0;
}
#endif

static void TestHostBare(void)
{
    RDCUCL_CLASS cls;
    RDCUCL_HOST *host = NULL;
    XCALL c1;
    ULONG irps;
    long base = Allocs;

    memset(&X, 0, sizeof(X));
    memset(&cls, 0, sizeof(cls));
    cls.Version = RDCUCL_CONTRACT_VERSION;
    cls.Attach = XAttach;
    cls.Detach = XDetach;
    cls.Work = XWork;
    cls.Deferred = XDeferred;
    ThReal = 1;
    ThreadsMade = 0;
    CHECK(RdcuClWhCreate(&cls, NULL, &host) == RDCUCL_OK, "bare: host made");
    irps = IrpsCalled;
    CHECK(RdcuClWhStart(host, NULL, NULL, RDCUCL_WH_IF_MATCH) == RDCUCL_E_PARAM && ThreadsMade == 0 && X.Attaches == 0,
          "bare: no interface to match with no lower device, refused, no thread made");
    X.AttachIfn = 0xFFFFUL;
    X.AttachDev = (RDCUCL_DEV *)(PVOID)&XMark;
    CHECK(RdcuClWhStart(host, NULL, NULL, 7) == RDCUCL_OK && ThreadsMade == 2 && X.Attaches == 1,
          "bare: started with no lower device, two threads, Attach run");
    CHECK(X.AttachDev == NULL && X.AttachIfn == 7 && RdcuClWhDev(host) == NULL &&
          RdcuClWhInst(host) == (RDCUCL_INST *)(PVOID)&XMark, "bare: Attach given no device and the number as given");
    XLetRun(10);
    CHECK(X.Works >= 1 && X.Beside == 0, "bare: Work run on the executor");
    memset(&c1, 0, sizeof(c1));
    CHECK(RdcuClWhCall(host, XCallFn, &c1) == RDCUCL_OK && c1.Ran == 1 && c1.Thread == X.Exec,
          "bare: a front end's call run on the executor");
    RdcuClWhStop(host);
    CHECK(X.Detaches == 1 && X.Beside == 0 && ThAllGone(), "bare: stopped, Detach on the executor, both threads ended");
    CHECK(IrpsCalled == irps, "bare: no IRP sent below, no function bound or unbound");
    X.AttachFail = 1;
    CHECK(RdcuClWhStart(host, NULL, NULL, 7) == RDCUCL_E_STALL && ThAllGone(), "bare: an Attach that fails, no thread left");
    X.AttachFail = 0;
    RdcuClWhDelete(host);
    CHECK(Allocs == base && IrpsCalled == irps, "bare: nothing left, still no IRP");
    ThReal = 0;
}

/* The test's thread wakes the executor 10 ms into its second idle turn,
   after the first 100 ms turn ran out and well before Work is due. */
static void TestTimedWaitLosesWake(void)
{
    RDCUCL_CLASS cls;
    RDCUCL_HOST *host = NULL;

    memset(&X, 0, sizeof(X));
    memset(&cls, 0, sizeof(cls));
    cls.Version = RDCUCL_CONTRACT_VERSION;
    cls.Attach = XAttach;
    cls.Detach = XDetach;
    cls.Work = XWork;
    cls.Deferred = XDeferred;
    X.AgainMs = 1000;
    ThReal = 1;
    TimedWaitLosesWake = 1;
    LostWakes = 0;
    CHECK(RdcuClWhCreate(&cls, NULL, &host) == RDCUCL_OK, "lost-wake model: host created");
    CHECK(RdcuClWhStart(host, NULL, NULL, 0) == RDCUCL_OK, "lost-wake model: Attach");
    XLetRun(110);
    CHECK(X.Works == 1 && Th[X.Exec].WaitN != 0, "lost-wake model: waiting again after an idle turn");
    RdcuClWakeWork(host);
    XLetRun(1);
    CHECK(X.Works == 2 && LostWakes == 0, "lost-wake model of a timed kernel wait: Work ran on the wake");
    RdcuClWhStop(host);
    RdcuClWhDelete(host);
    TimedWaitLosesWake = 0;
    ThReal = 0;
}

static void CountWatchSignal(PKEVENT event)
{
    if (event == WatchEvent) {
        ++WatchSignals;
    }
}

static void TestWatch(void)
{
    RDCUCL_CLASS cls;
    RDCUCL_HOST *host = NULL;
    int before, i;

    memset(&X, 0, sizeof(X));
    memset(&cls, 0, sizeof(cls));
    cls.Version = RDCUCL_CONTRACT_VERSION;
    cls.Attach = XAttach;
    cls.Detach = XDetach;
    cls.Work = XWork;
    X.AgainMs = 1000;
    ThReal = 1;
    Wdm98 = 1;
    WatchProbe = 1;
    CHECK(RdcuClWhCreate(&cls, NULL, &host) == RDCUCL_OK &&
          RdcuClWhStart(host, NULL, NULL, 0) == RDCUCL_OK, "watch: host started");
    XLetRun(5);
    CHECK(WatchEvent != NULL && WatchBound <= 2500000UL,
          "watch: relief caps the timed Work watch at one poll period");
    CHECK(WatchEvent != NULL && !Signalled(WatchEvent, 0),
          "watch: relief has taken its initial signal");
    WatchSignals = 0;
    OnSetEvent = CountWatchSignal;
    before = X.Works;
    for (i = 0; i < 20; ++i) {
        RdcuClWakeWork(host);
        XLetRun(1);
    }
    CHECK(X.Works == before + 20 && WatchSignals <= 1,
          "watch: external wakes served by executor signal relief at most once");
    X.AgainMs = 0;
    RdcuClWakeWork(host);
    XLetRun(300);
    WatchSignals = 0;
    RdcuClWakeWork(host);
    CHECK(WatchSignals == 1, "watch: a wake signals relief after it goes dormant");
    OnSetEvent = NULL;
    RdcuClWhStop(host);
    RdcuClWhDelete(host);
    WatchProbe = 0;
    WatchEvent = NULL;
    Wdm98 = 0;
    ThReal = 0;
}

/* The fake bus returns the transfer independently of the nested request. */
static void BorrowTransferDone(RDCUCL_XFER *x)
{
    TDone(x);
    RdcuClEventSet(Borrow.Host, &Borrow.TransferDone);
}

/* PASSIVE_LEVEL on either executor, with no lock held. */
static ULONG BorrowWork(RDCUCL_INST *inst, ULONG *when)
{
    (void)inst;
    CHECK(!Borrow.InWork, "borrow: Work never overlaps");
    Borrow.Works++;
    if (Borrow.Works == 1) {
        Borrow.TurnFree = LastLockedClear;
        Borrow.Host = X.Host;
        Borrow.Exec = X.Exec;
        Borrow.Armed = 1;
        Borrow.WorkThread = ThCur;
        RdcuClEventInit(X.Host, &Borrow.Done, RDCUCL_EVENT_NOTIFICATION);
        if (Borrow.Mode == BORROW_REENTER_EXEC) {
            Borrow.Armed = 0;
            Borrow.InWork = 1;
            (void)RdcuClSleep(X.Host, 10);
            Borrow.InWork = 0;
            Borrow.Returned = 1;
        } else if (Borrow.Mode == BORROW_TRANSFER) {
            RdcuClEventInit(X.Host, &Borrow.TransferDone, RDCUCL_EVENT_NOTIFICATION);
            Borrow.InWork = 1;
            CHECK(RdcuClEventWait(X.Host, &Borrow.TransferDone, 1500) == RDCUCL_WAIT_SIGNALLED,
                  "borrow: outer transfer wait ends on completion");
            Borrow.TransferEnded = 1;
            Borrow.InWork = 0;
        } else if (Borrow.Mode == BORROW_STOP_READY || Borrow.Mode == BORROW_STOP_SELECTED) {
            RdcuClEventInit(X.Host, &Borrow.TransferDone, RDCUCL_EVENT_SYNCHRONIZATION);
        }
        if (Borrow.Mode == BORROW_WATCHDOG || Borrow.Mode == BORROW_TIMER) {
            *when = RdcuClClockMs() + 40;
            return RDCUCL_WORK_PASS_DONE;
        }
    } else if (!Borrow.Returned) {
        CHECK(ThCur != Borrow.Exec, "borrow: relief serves the nested request");
        Borrow.Served = ThCur;
        Borrow.WorkThread = ThCur;
        Borrow.InWork = 1;
        if (Borrow.Mode == BORROW_STOP_DEFERRED) {
            RdcuClTimerAt(X.Host, 0);
        } else if (Borrow.Mode == BORROW_REENTER_RELIEF) {
            (void)RdcuClSleep(X.Host, 10);
        } else if (Borrow.Mode == BORROW_STOP_READY || Borrow.Mode == BORROW_STOP_SELECTED) {
            Borrow.SleepResult = RdcuClEventWait(X.Host, &Borrow.TransferDone, 1000);
        }
        if (Borrow.Mode == BORROW_SERVING && Borrow.Works <= 3) {
            if (Borrow.Works == 2) {
                Borrow.Elapsed = RdcuClClockMs();
                *when = Borrow.Elapsed + 40;
            } else {
                CHECK(RdcuClClockMs() - Borrow.Elapsed == 40,
                      "borrow: serving relief runs timed Work when due");
            }
            Borrow.InWork = 0;
            return Borrow.Works == 2 ? RDCUCL_WORK_PASS_DONE : RDCUCL_WORK_IDLE;
        }
        RdcuClEventSet(X.Host, &Borrow.Done);
        if ((Borrow.Mode == BORROW_RETRY || Borrow.Mode == BORROW_STOP_CALL) && Borrow.Works == 2) {
            Borrow.Armed = 1;
        }
        if (Borrow.Mode != BORROW_SERVING &&
            Borrow.Mode != BORROW_STOP_READY && Borrow.Mode != BORROW_STOP_SELECTED &&
            (Borrow.Mode != BORROW_RETRY || Borrow.Works == 2)) {
            RdcuClWakeWork(X.Host);
            Borrow.SleepResult = RdcuClSleep(X.Host,
                Borrow.Mode == BORROW_STOP || Borrow.Mode == BORROW_STOP_CALL ||
                Borrow.Mode == BORROW_STOP_DEFERRED ? 1000 : 40);
        }
        Borrow.InWork = 0;
    } else {
        CHECK(ThCur == Borrow.Exec, "borrow: executor resumes after relief");
        if (Borrow.Mode == BORROW_TRANSFER) {
            CHECK(Borrow.TransferEnded, "borrow: queued Work runs after the transfer wait");
        }
    }
    CHECK(Borrow.TurnFree != NULL && !Signalled(Borrow.TurnFree, 0),
          "borrow: Work holds the turn through its return");
    return RDCUCL_WORK_IDLE;
}

static void BorrowRecordEnd(PKEVENT event)
{
    /* The last signal before each thread exits is its end event. */
    if (ThCur == Borrow.DeferredThread) {
        Borrow.DeferredEnd = event;
    } else if (ThCur == Borrow.Served) {
        Borrow.ReliefEnd = event;
    }
}

/* Preempt Deferred between instructions. Only the fake scheduler yields.
   Bound the number of switches so a broken teardown can finish the test. */
static void ThDeferredCheckpoint(void)
{
    int switches;

    Borrow.DeferredThread = ThCur;
    Borrow.DeferredHeld = 1;
    for (switches = 0; !Borrow.DeferredRelease && switches < 128; ++switches) {
        ThPass(1);
    }
    CHECK(Borrow.DeferredRelease, "borrow: Stop joins the preempted Deferred");
    Borrow.DeferredHeld = 0;
}

/* PASSIVE_LEVEL on the deferred thread, with no lock held. */
static void BorrowDeferred(RDCUCL_INST *inst)
{
    if (Borrow.Mode == BORROW_STOP_DEFERRED) {
        ThDeferredCheckpoint();
    }
    XDeferred(inst);
}

/* PASSIVE_LEVEL on the executor, with no lock held. */
static void BorrowDetach(RDCUCL_INST *inst)
{
    CHECK(!Borrow.InWork && (!Borrow.Served || Th[Borrow.Served].State == TH_DONE),
          "borrow: relief ended before Detach");
    if (Borrow.Mode == BORROW_STOP_DEFERRED) {
        CHECK(Borrow.DefJoinSeen && Borrow.DeferredThread != 0 &&
              Th[Borrow.DeferredThread].State == TH_DONE && Borrow.DeferredEnd != NULL &&
              Signalled(Borrow.DeferredEnd, 0) && Borrow.ReliefEnd != NULL &&
              Signalled(Borrow.ReliefEnd, 0),
              "borrow: both thread exit events are signalled before Detach");
        Borrow.DeferredRelease = 1;
    }
    XDetach(inst);
}

/* PASSIVE_LEVEL on the test thread, with no lock held. */
static void TestBorrow(enum BorrowMode mode)
{
    RDCUCL_CLASS cls;
    RDCUCL_HOST *host = NULL;
    RDCUCL_DEV *dev = NULL;
    TX transfer;
    ULONG since;

    memset(&transfer, 0, sizeof(transfer));
    memset(&X, 0, sizeof(X));
    memset(&Borrow, 0, sizeof(Borrow));
    memset(&cls, 0, sizeof(cls));
    Borrow.Mode = mode;
    BorrowLogs = BorrowLogMatch = 0;
    cls.Version = RDCUCL_CONTRACT_VERSION;
    cls.Attach = XAttach;
    cls.Detach = BorrowDetach;
    cls.Work = BorrowWork;
    cls.Deferred = BorrowDeferred;
    ThReal = 1;
    Wdm98 = 1;
    CHECK(RdcuClWhCreate(&cls, NULL, &host) == RDCUCL_OK, "borrow: host created");
    if (mode == BORROW_TRANSFER) {
        dev = BindHigh();
        TxInit(&transfer, Open(dev, 0, 0, 0x02, 2, 512), 10, 0);
        transfer.X.Complete = BorrowTransferDone;
        CHECK(Submit(&transfer) == RDCUCL_OK, "borrow: outer transfer submitted");
    }
    CHECK(RdcuClWhStart(host, NULL, NULL, 0) == RDCUCL_OK, "borrow: Attach");
    if (mode == BORROW_TRANSFER) {
        XLetRun(1210);
        CHECK(Borrow.Entered == 1 && Borrow.Returned && Borrow.Elapsed == 1200 &&
              Borrow.WaitResult == RDCUCL_WAIT_TIMED_OUT && Borrow.InWork && Borrow.Works == 1,
              "borrow: nested request times out inside Work, without a second turn");
        BusEnd(0, USBD_STATUS_SUCCESS, STATUS_SUCCESS, 10);
        XLetRun(10);
        CHECK(transfer.Done == 1 && Borrow.TransferEnded && Borrow.Works == 2,
              "borrow: queued Work runs once the outer transfer finishes");
        RdcuClAwUnbind(dev);
    } else if (mode == BORROW_SERVING) {
        XLetRun(60);
        CHECK(Borrow.Works == 3 && !Borrow.Returned,
              "borrow: relief runs timed Work while executor stays borrowed");
        since = RdcuClClockMs();
        RdcuClWakeWork(host);
        XLetRun(10);
        CHECK(Borrow.Returned && Borrow.Works == 4 && RdcuClClockMs() - since == 10,
              "borrow: external wake alerts the already serving relief");
    } else if (mode == BORROW_WATCHDOG_WAKE) {
        XLetRun(310);
        CHECK(Borrow.Entered == 1 && Borrow.ReliefTimers == 0,
              "borrow: watchdog is dormant without pending work");
        RdcuClWakeWork(host);
        XLetRun(400);
        CHECK(!Borrow.Served, "borrow: watchdog ages pending work, not idle time");
        XLetRun(200);
        CHECK(Borrow.ReliefTimers != 0 && Borrow.Returned,
              "borrow: external wake starts the dormant watchdog");
    } else if (mode == BORROW_STOP_DEFERRED) {
        int switches;

        for (switches = 0; !Borrow.DeferredHeld && switches < 128; ++switches) {
            ThPass(1);
        }
    } else {
        XLetRun(mode == BORROW_STOP ||
                mode == BORROW_STOP_CALL || mode == BORROW_STOP_READY ||
                mode == BORROW_STOP_SELECTED || mode == BORROW_REENTER_EXEC ||
                mode == BORROW_REENTER_RELIEF ? 20 : 1300);
    }
    if (mode == BORROW_STOP || mode == BORROW_STOP_DEFERRED || mode == BORROW_STOP_CALL) {
        CHECK(Borrow.InWork && Borrow.Served, "borrow: stop while relief is in Work");
    }
    if (mode == BORROW_STOP_DEFERRED) {
        CHECK(Borrow.DeferredHeld, "borrow: stop also waits for Deferred");
        OnSetEvent = BorrowRecordEnd;
        OnLetGo = BorrowStopRelease;
    }
    if (mode == BORROW_STOP_SELECTED) {
        RdcuClEventSet(host, &Borrow.TransferDone);
        ThPass(1);
        CHECK(Borrow.TransferSelected, "borrow: dispatcher selected transfer before stop");
    }
    if (mode == BORROW_STOP_READY || mode == BORROW_STOP_SELECTED) {
        CHECK(Borrow.InWork && Borrow.Served, "borrow: stop races a blocked relief turn");
        OnLetGo = BorrowStopRelease;
    }
    RdcuClWhStop(host);
    OnSetEvent = NULL;
    OnLetGo = NULL;
    if (mode == BORROW_STOP_READY || mode == BORROW_STOP_SELECTED) {
        CHECK(Borrow.StopReleases == 1 && Borrow.SleepResult == RDCUCL_WAIT_CANCELLED,
              "borrow: stop cancels the ready transfer wait");
        CHECK(Signalled(&Borrow.TransferDone, 0),
              "borrow: a cancelled wait leaves the synchronization event set");
    } else if (mode == BORROW_REENTER_EXEC || mode == BORROW_REENTER_RELIEF) {
        CHECK(Borrow.Reentered && Borrow.CallResult == RDCUCL_E_BUSY,
              "borrow: same-owner call refused before enqueue");
        if (mode == BORROW_REENTER_EXEC) {
            CHECK(Borrow.Works == 2, "borrow: owner wake runs after the turn returns");
        }
    } else if (mode == BORROW_HANDBACK) {
        CHECK(Borrow.Handback == 2 && Borrow.Works == 2 && Borrow.Served == 0,
              "borrow: relief cannot admit Work after handback");
    } else if (mode == BORROW_TRANSFER) {
        CHECK(Borrow.Served == 0, "borrow: no relief turn while executor owns the token");
    } else if (mode == BORROW_CALL) {
        CHECK(Borrow.Returned && Borrow.Served && Borrow.CallResult == RDCUCL_OK,
              "borrow: nested call answered");
    } else {
        CHECK(Borrow.Entered && Borrow.Returned && Borrow.Served &&
              Borrow.WaitResult == RDCUCL_WAIT_SIGNALLED, "borrow: nested request completed by relief");
    }
    if (mode == BORROW_WATCHDOG) {
        CHECK(Borrow.Elapsed >= 500 && Borrow.Elapsed < 850, "borrow: watchdog serves due Work");
    } else if (mode == BORROW_CALL) {
        CHECK(Borrow.Elapsed < 250, "borrow: nested call alerts relief immediately");
    } else if (mode == BORROW_TIMER) {
        CHECK(Borrow.Elapsed < 250 && X.Deferreds == 1, "borrow: nested timer arm alerts relief immediately");
    } else if (mode != BORROW_TRANSFER && mode != BORROW_WATCHDOG_WAKE) {
        CHECK(Borrow.Elapsed < 250, "borrow: nested Work wake alerts relief immediately");
    }
    if (mode == BORROW_STOP) {
        CHECK(Borrow.SleepResult == RDCUCL_WAIT_CANCELLED && Borrow.Works == 2,
              "borrow: stop cancels active relief Work without another turn");
    } else if (mode == BORROW_STOP_DEFERRED) {
        CHECK(Borrow.StopReleases == 1 && Borrow.Works == 2 &&
              Borrow.SleepResult == RDCUCL_WAIT_CANCELLED,
              "borrow: Stop cancels the relief turn while Deferred is preempted");
    } else if (mode == BORROW_STOP_CALL) {
        CHECK(Borrow.Entered == 2 && Borrow.CallResult == RDCUCL_E_CANCELLED && Borrow.Works == 2,
              "borrow: stop answers a queued nested call");
    } else if (mode == BORROW_RETRY) {
        CHECK(Borrow.Entered == 2 && Borrow.Works == 3,
              "borrow: relief serves again while the executor waits for the turn");
    } else if (mode != BORROW_CALL && mode != BORROW_SERVING && mode != BORROW_TRANSFER &&
               mode != BORROW_REENTER_EXEC && mode != BORROW_REENTER_RELIEF &&
               mode != BORROW_STOP_READY && mode != BORROW_STOP_SELECTED && mode != BORROW_HANDBACK) {
        CHECK(Borrow.Works == 3, "borrow: queued Work survives handback");
    }
    CHECK(BorrowLogs == (mode == BORROW_TRANSFER || mode == BORROW_REENTER_EXEC || mode == BORROW_HANDBACK ? 0U : 1U),
          "borrow: one takeover log with the first turn count");
    CHECK(X.Detaches == 1 && X.Beside == 0 && ThAllGone(), "borrow: executor detaches once, all threads joined");
    if (mode == BORROW_WAKE) {
        memset(&Borrow, 0, sizeof(Borrow));
        CHECK(RdcuClWhStart(host, NULL, NULL, 0) == RDCUCL_OK, "borrow: host restarted");
        XLetRun(100);
        RdcuClWhStop(host);
        CHECK(Borrow.Served && BorrowLogs == 1 && ThAllGone(), "borrow: takeover logged once across restart");
    }
    RdcuClWhDelete(host);
    Wdm98 = 0;
    ThReal = 0;
}

/* ------------------------------------------------------------------ */
/* The threads' ends on Windows 98 and ME (record 0031, section 14)    */
/* ------------------------------------------------------------------ */

static void BindUnbind(void);

/* PASSIVE_LEVEL on the test thread, with no lock held. */
static void TestHostWin95(void)
{
    RDCUCL_CLASS cls;
    RDCUCL_HOST *host = NULL;
    int made = ThreadsMade;

    memset(&X, 0, sizeof(X));
    memset(&cls, 0, sizeof(cls));
    cls.Version = RDCUCL_CONTRACT_VERSION;
    cls.Attach = XAttach;
    cls.Detach = XDetach;
    cls.Work = XWork;
    ThReal = 1;
    Wdm98 = 1;
    VmmVersion = 0x0400UL;
    CHECK(RdcuClWhCreate(&cls, NULL, &host) == RDCUCL_OK, "join95: host created");
    CHECK(RdcuClWhStart(host, NULL, NULL, 0) == RDCUCL_OK &&
          ThreadsMade == made + 2, "join95: one executor and one deferred thread");
    RdcuClWhStop(host);
    CHECK(X.Detaches == 1 && X.Beside == 0 && ThAllGone(), "join95: stopped");
    RdcuClWhDelete(host);
    VmmVersion = 0x040AUL;
    Wdm98 = 0;
    ThReal = 0;
}

/* PASSIVE_LEVEL on the executor, with no lock held. */
static void EarlyWaitDetach(RDCUCL_INST *inst)
{
    CHECK(ThLive() == 2, "early wait: relief and deferred ended before Detach");
    XDetach(inst);
}

/* PASSIVE_LEVEL on the test thread, with no lock held. */
static void TestHostEarlyWait(int stall)
{
    RDCUCL_CLASS cls;
    RDCUCL_HOST *host = NULL;
    XCALL call;
    RDCUCL_EVENT event;
    RDCUCL_STATUS status;
    ULONG result;
    int delays;
    ULONG stalled;
    ULONGLONG before;

    memset(&X, 0, sizeof(X));
    memset(&call, 0, sizeof(call));
    memset(&cls, 0, sizeof(cls));
    cls.Version = RDCUCL_CONTRACT_VERSION;
    cls.Attach = XAttach;
    cls.Detach = EarlyWaitDetach;
    cls.Work = XWork;
    cls.Deferred = XDeferred;
    ThReal = 1;
    Wdm98 = 1;
    CHECK(RdcuClWhCreate(&cls, NULL, &host) == RDCUCL_OK, "early wait: host created");

    if (!stall) EarlyDeferredWait = 1;
    stalled = StalledUs;
    EarlyEventWait = 1;
    status = RdcuClWhStart(host, NULL, NULL, 0);
    CHECK(!EarlyEventWait && status == RDCUCL_OK && X.Attaches == 1,
          "early wait: start waits for Attach");
    if (X.Attaches == 0) {
        Fatal("start returned while Attach was still pending");
    }
    CHECK(StalledUs - stalled == 1000, "early wait: start retries after 1 ms");

    stalled = StalledUs;
    EarlyEventWait = 1;
    status = RdcuClWhCall(host, XCallFn, &call);
    CHECK(!EarlyEventWait && status == RDCUCL_OK && call.Ran == 1 && call.Inst == RdcuClWhInst(host),
          "early wait: call keeps its record until answered");
    if (!call.Ran) {
        Fatal("call returned with its stack record still queued");
    }
    CHECK(StalledUs - stalled == 1000, "early wait: call retries after 1 ms");

    if (!stall) {
        RdcuClEventInit(host, &event, RDCUCL_EVENT_NOTIFICATION);
        EarlyMultipleWait = 1;
        before = Now;
        result = RdcuClEventWait(host, &event, 5);
        CHECK(!EarlyMultipleWait && result == RDCUCL_WAIT_TIMED_OUT && Now - before == 50000,
              "early wait: an unnamed result neither cancels nor shortens the finite wait");
        CHECK(!EarlyDeferredWait && X.Deferreds == 0,
              "early wait: the deferred wait returned before a timer was due");
        RdcuClTimerAt(host, 5);
        (void)RdcuClSleep(host, 30);
        CHECK(X.Deferreds == 1, "early wait: the later timer still runs Deferred");
    }
    if (stall) {
        RdcuClWhUseStallWaits(host);
        NoTimedWaits = 1;
    }
    delays = Delays;
    before = Now;
    EarlyEventWait = 1;
    RdcuClWhStop(host);
    NoTimedWaits = 0;
    CHECK(!EarlyEventWait && (stall ? Delays == delays && Now - before == 310000 :
                             Delays == delays + 3 && Now - before == 310000),
          "early wait: stop retries before joining the executor");
    CHECK(X.Detaches == 1 && X.Beside == 0 && ThAllGone(), "early wait: stop detaches once and joins all threads");
    RdcuClWhDelete(host);
    Wdm98 = 0;
    ThReal = 0;
}

static void TestWaitModeSwitch(int caller)
{
    RDCUCL_CLASS cls;
    RDCUCL_HOST *host = NULL;
    XCALL call;
    ULONG stalled;

    memset(&X, 0, sizeof(X));
    memset(&cls, 0, sizeof(cls));
    memset(&call, 0, sizeof(call));
    cls.Version = RDCUCL_CONTRACT_VERSION;
    cls.Attach = XAttach;
    cls.Detach = XDetach;
    cls.Work = XWork;
    ThReal = Wdm98 = 1;
    if (RdcuClWhCreate(&cls, NULL, &host) != RDCUCL_OK ||
        RdcuClWhStart(host, NULL, NULL, 0) != RDCUCL_OK) {
        Fatal("wait mode switch: host startup");
    }
    KeInitializeEvent(&SwitchedWaits, NotificationEvent, FALSE);
    SwitchWaitThread = caller ? 0 : X.Exec;
    SwitchWaitHost = host;
    stalled = StalledUs;
    if (caller) {
        CHECK(RdcuClWhCall(host, XCallFn, &call) == RDCUCL_OK && call.Ran == 1 &&
              call.Thread == X.Exec && SwitchedWaits.Signalled && StalledUs - stalled == 1000,
              "early call wait: the retry needs no timer during removal");
    } else {
        (void)KeWaitForSingleObject(&SwitchedWaits, Executive, KernelMode, FALSE, NULL);
        CHECK(StalledUs - stalled == 1000 && X.Works == 1,
              "early idle wait: the retry needs no timer during removal");
    }
    RdcuClWhStop(host);
    CHECK(X.Detaches == 1 && X.Beside == 0 && ThAllGone(),
          "wait mode switch: Stop finishes and joins every thread");
    LostRetry = NULL;
    NoTimedWaits = FreezeTimers = 0;
    RdcuClWhDelete(host);
    Wdm98 = ThReal = 0;
}

static void TestWaitZero(void)
{
    KEVENT event;
    PVOID object = &event;

    KeInitializeEvent(&event, NotificationEvent, FALSE);
    EarlyPoll = 1;
    CHECK(RdcuClAwWaitMs(1, &object, 0) == STATUS_TIMEOUT && !EarlyPoll,
          "zero-bound wait: an unnamed status is reported as timeout");
}

static void TestStallWaitUnnamed(void)
{
    KEVENT event, other;
    ULONG stalled;

    KeInitializeEvent(&event, NotificationEvent, FALSE);
    KeInitializeEvent(&other, NotificationEvent, FALSE);
    stalled = StalledUs;
    EarlySinglePoll = 1;
    CHECK(RdcuClAwStallWait(&event, NULL, 5) == STATUS_TIMEOUT &&
          !EarlySinglePoll && StalledUs - stalled == 5000,
          "single-object stall wait: an unnamed status leaves the full bound");

    stalled = StalledUs;
    EarlyPoll = 1;
    CHECK(RdcuClAwStallWait(&event, &other, 5) == STATUS_TIMEOUT &&
          !EarlyPoll && StalledUs - stalled == 5000,
          "two-object stall wait: an unnamed status leaves the full bound");
}

static void TestHostJoin98(int raised)
{
    RDCUCL_CLASS cls;
    RDCUCL_HOST *host = NULL;
    long base = Allocs;
    int made;

    memset(&X, 0, sizeof(X));
    memset(&cls, 0, sizeof(cls));
    cls.Version = RDCUCL_CONTRACT_VERSION;
    cls.Attach = XAttach;
    cls.Detach = XDetach;
    cls.Work = XWork;
    cls.Deferred = XDeferred;
    ThReal = 1;
    Wdm98 = 1;
    Wdm98Raised = raised;
    VmmVersion = raised ? 0x045AUL : 0x040AUL;
    Delays = 0;
    WdmAsks = 0;
    CHECK(RdcuClWhCreate(&cls, NULL, &host) == RDCUCL_OK, "join98: host made");

    /* the image's hold not made: nothing bound, no thread made */
    RdcuClAwTestUnhold();
    BusReset(CfgHigh, sizeof(CfgHigh));
    HoldFail = 1;
    CHECK(RdcuClWhStart(host, &Lower, NULL, 0) == RDCUCL_E_NOMEM && X.Attaches == 0 && Bus.Descs == 0 &&
          HoldLive == 0 && ThAllGone(), "join98: the image's hold not made: refused, nothing bound, no thread");
    HoldFail = 0;
    WdmAsks = 0;

    /* a thread's object never signalled at its end, as on 98 SE: a wait on
       it would never end (the test's kernel stops the run) */
    BusReset(CfgHigh, sizeof(CfgHigh));
    CHECK(RdcuClWhStart(host, &Lower, NULL, 0) == RDCUCL_OK && X.Attaches == 1 && WdmAsks == 0,
          "join98: started, WDM level not used to select a thread-object wait");
    CHECK(HoldLive == 1 && HoldDescsAtMake == 0, "join98: the image held before the bind's first request");
    XLetRun(10);
    CHECK(X.Works >= 1, "join98: Work run");
    RdcuClWhStop(host);
    CHECK(X.Detaches == 1 && X.Beside == 0 && Delays == 3 && LastDelay == -100000,
          "join98: stopped: each thread's end by its event, then 10 ms in place of its object");
    CHECK(ThAllGone(), "join98: all three threads ended, their objects let go");
    CHECK(HoldLive == 1, "join98: the image held for the session after the stop (q930)");

    /* the handle kept where the object is not referenced: closed, not
       waited on */
    ObRefFail = 1;
    BusReset(CfgHigh, sizeof(CfgHigh));
    CHECK(RdcuClWhStart(host, &Lower, NULL, 0) == RDCUCL_OK && X.Attaches == 2, "join98: started again");
    XLetRun(10);
    RdcuClWhStop(host);
    ObRefFail = 0;
    CHECK(X.Detaches == 2 && Delays == 6 && ThAllGone(), "join98: the handles closed, not waited on");

    /* an Attach that fails: the executor's end joined the same way */
    X.AttachFail = 1;
    BusReset(CfgHigh, sizeof(CfgHigh));
    CHECK(RdcuClWhStart(host, &Lower, NULL, 0) == RDCUCL_E_STALL && Delays == 7 && ThAllGone(),
          "join98: an Attach that fails, the executor's end joined");
    X.AttachFail = 0;
    ThreadFailAt = ThreadsMade + 3;
    BusReset(CfgHigh, sizeof(CfgHigh));
    CHECK(RdcuClWhStart(host, &Lower, NULL, 0) == RDCUCL_E_NOMEM &&
          X.Detaches == 3 && Delays == 9 && ThAllGone(),
          "join98: failure to start relief joins deferred and detaches");
    ThreadFailAt = 0;
    RdcuClWhDelete(host);
    CHECK(ThAllGone() && Allocs == base, "join98: nothing left");
    made = HoldMade;
    BindUnbind();
    CHECK(HoldLive == 1 && HoldMade == made, "join98: a bind and unbind after it change nothing: held for the session");
    Wdm98 = 0;
    Wdm98Raised = 0;
    VmmVersion = 0x040AUL;
    ThReal = 0;
}

/* ------------------------------------------------------------------ */
/* A stack that ends nothing (record 0031, section 14)                 */
/* ------------------------------------------------------------------ */

/* Blocks the adapter keeps for the run, by design (question 932): the
   whole run's count of memory left allows them. */
static long KeptAllocs;

static int HandbackInside;

static void HandbackDuringKeep(RDCUCL_XFER *x)
{
    TX *t = (TX *)x;

    TDone(x);
    if (x->Status == RDCUCL_E_KEPT_PENDING && HandbackInside) {
        BusEnd(0, USBD_STATUS_SUCCESS, STATUS_DEVICE_NOT_CONNECTED, 0);
        RunDpcs();
        CHECK(t->Done == 1, "handback: the provisional callback must return first");
    }
}

static void HandbackRelease(PVOID context)
{
    int *released = (int *)context;

    ++*released;
}

static void TestHandback(void)
{
    RDCUCL_DEV *dev;
    RDCUCL_PIPE *p;
    TX t;
    long base = Allocs;
    int released;
    int early;

    for (early = 0; early != 2; ++early) {
        released = 0;
        HandbackInside = early;
        dev = BindHigh();
        RdcuClAwKeepHandbacks(dev, HandbackRelease, &released);
        p = Open(dev, 0, 0, 0x81, 1, 512);
        TxInit(&t, p, 512, RDCUCL_XF_SHORT_OK);
        t.X.Complete = HandbackDuringKeep;
        CHECK(Submit(&t) == RDCUCL_OK && Bus.PendCount == 1, "handback: lower IRP accepted");
        Bus.Deaf = 1;
        CHECK(RdcuClPipeCancel(p) == RDCUCL_E_KEPT, "handback: bounded drain reports kept");
        RdcuClAwUnbind(dev);
        if (!early) {
            CHECK(t.Done == 1 && t.St == RDCUCL_E_KEPT_PENDING && released == 0,
                  "handback: unbind retains a transfer the stack still owns");
            BusEnd(0, USBD_STATUS_SUCCESS, STATUS_DEVICE_NOT_CONNECTED, 0);
        }
        while (Bus.PendCount != 0) {
            BusEnd(0, USBD_STATUS_CANCELED, STATUS_CANCELLED, 0);
        }
        RunDpcs();
        CHECK(t.Done == 2 && t.St == RDCUCL_E_HANDBACK_GONE && t.Actual == 0 &&
              ContextBad == 0, "handback: exactly one ownership return, no data, outside locks");
        CHECK(released == 1 && Allocs == base, "handback: all adapter storage and binding released");
    }
}

/* Kept transfers on a closed pipe whose late handbacks arrive while the
   DPC runs: each handback's callback lets the stack end the next one, so
   the run pauses on its budget with only handbacks queued. The unbind
   finds no pipe to drain and must resume the run itself, with the timer
   still armed (Expired 0) or its expiry already queued (Expired 1). */
#define HB_CHAIN 40
static TX HbTx[HB_CHAIN];
static int HbLeft;
static int HbCalls;

static void HbChainDone(RDCUCL_XFER *x)
{
    TDone(x);
    if (x->Status == RDCUCL_E_HANDBACK || x->Status == RDCUCL_E_HANDBACK_GONE) {
        HbCalls++;
        if (HbLeft > 0) {
            HbLeft--;
            BusEnd(0, USBD_STATUS_SUCCESS, STATUS_DEVICE_NOT_CONNECTED, 0);
        }
    }
}

static void TestDpcHandbackPause(void)
{
    RDCUCL_DEV *dev;
    RDCUCL_PIPE *p;
    RDCUCL_PIPE *q;
    long base = Allocs;
    int released, expired, i, once;

    for (expired = 0; expired != 2; ++expired) {
        released = 0;
        HbCalls = 0;
        dev = BindHigh();
        RdcuClAwKeepHandbacks(dev, HandbackRelease, &released);
        p = Open(dev, 0, 0, 0x81, HB_CHAIN / 2, 512);
        q = Open(dev, 0, 0, 0x02, HB_CHAIN / 2, 512);
        for (i = 0; i < HB_CHAIN; i++) {
            TxInit(&HbTx[i], i < HB_CHAIN / 2 ? p : q, 512, i < HB_CHAIN / 2 ? RDCUCL_XF_SHORT_OK : 0);
            HbTx[i].X.Complete = HbChainDone;
            (void)Submit(&HbTx[i]);
        }
        CHECK(Bus.PendCount == HB_CHAIN, "dpc handback pause: every transfer with the stack");
        Bus.Deaf = 1;
        CHECK(RdcuClPipeClose(p) == RDCUCL_E_KEPT && RdcuClPipeClose(q) == RDCUCL_E_KEPT,
              "dpc handback pause: the closed pipes keep their transfers");
        HbLeft = HB_CHAIN - 1;
        BusEnd(0, USBD_STATUS_SUCCESS, STATUS_DEVICE_NOT_CONNECTED, 0);
        (void)Pump();
        CHECK(HbCalls == 33 && FireTimers(0) == 1 && DpcHead == NULL,
              "dpc handback pause: the run pauses on its budget with only handbacks queued");
        if (expired) {
            (void)FireTimers(1);
            CHECK(DpcHead != NULL && FireTimers(0) == 0, "dpc handback pause: the expiry already queued the run");
        }
        RdcuClAwUnbind(dev);
        while (Bus.PendCount != 0) {
            BusEnd(0, USBD_STATUS_CANCELED, STATUS_CANCELLED, 0);
        }
        RunDpcs();
        once = 1;
        for (i = 0; i < HB_CHAIN; i++) {
            once &= HbTx[i].Done == 2;
        }
        CHECK(once && HbCalls == HB_CHAIN && ContextBad == 0,
              "dpc handback pause: one callback for each handback, outside every lock");
        CHECK(released == 1 && FireTimers(0) == 0 && DpcHead == NULL && Allocs == base,
              "dpc handback pause: one final release, no timer or DPC left, nothing kept");
        Bus.Deaf = 0;
    }
}

static void TestStallDrain(void)
{
    long base = Allocs;
    RDCUCL_DEV *dev = BindHigh();
    RDCUCL_PIPE *p = Open(dev, 0, 0, 0x81, 2, 512);
    TX t;
    ULONGLONG started;

    RdcuClAwUseStallWaits(dev);
    TxInit(&t, p, 512, RDCUCL_XF_SHORT_OK);
    CHECK(Submit(&t) == RDCUCL_OK && Bus.PendCount == 1, "VMM drain: transfer outstanding");
    Bus.Deaf = 1;
    started = Now;
    NoTimedWaits = 1;
    CHECK(RdcuClPipeCancel(p) == RDCUCL_E_KEPT && t.Done == 1 &&
          t.St == RDCUCL_E_KEPT && t.Actual == 0, "VMM drain: an unanswered abort still retires the transfer");
    CHECK(Now - started == 10500000 && Bus.PendCount == 2,
          "VMM drain: one 50 ms abort wait and 1 s cancel wait with a stopped clock");
    RdcuClAwUnbind(dev);
    NoTimedWaits = 0;

    Bus.Deaf = 0;
    while (Bus.PendCount != 0) {
        BusEnd(0, USBD_STATUS_CANCELED, STATUS_CANCELLED, 0);
    }
    RunDpcs();
    CHECK(t.Done == 1 && LocksHeld == 0 && Allocs - base == 8,
          "VMM drain: late bus completions do not answer the transfer twice");
    KeptAllocs += Allocs - base;
}

static void TestDeaf(void)
{
    RDCUCL_DEV *dev;
    RDCUCL_DEV *dev2 = NULL;
    RDCUCL_PIPE *p;
    RDCUCL_PIPE *q;
    TX t1;
    TX t2;
    TX t3;
    UCHAR buf[8];
    ULONG got = 0;
    ULONGLONG t0;
    long base = Allocs;
    int urbs;
    int i;
    int ok;

    /* a transfer the stack holds through its cancel and its abort: kept
       once the drain's bound has passed */
    dev = BindHigh();
    p = Open(dev, 0, 0, 0x81, 2, 512);
    q = Open(dev, 0, 0, 0x02, 1, 512);
    TxInit(&t1, p, 512, RDCUCL_XF_SHORT_OK);
    CHECK(Submit(&t1) == RDCUCL_OK && Bus.PendCount == 1, "deaf: a transfer the stack holds");
    Bus.Deaf = 1;
    t0 = Now;
    CHECK(RdcuClPipeCancel(p) == RDCUCL_E_KEPT, "deaf: the cancel's drain answers kept");
    CHECK(t1.Done == 1 && t1.St == RDCUCL_E_KEPT && t1.Actual == 0 && ContextBad == 0,
          "deaf: the transfer completed once, kept, no bytes, outside every lock");
    CHECK(Now - t0 >= (ULONGLONG)60000000UL && Now - t0 <= (ULONGLONG)70000000UL,
          "deaf: bounded: the abort left after its 5 s and the cancel's 1 s, the transfer kept then");
    CHECK(Bus.PendCount == 2 && Bus.Aborts == 0 && Bus.DeafKept == 1, "deaf: one abort sent, held by the stack");
    TxInit(&t2, p, 512, 0);
    TxInit(&t3, q, 512, 0);
    CHECK(Submit(&t2) == RDCUCL_E_REFUSED && Submit(&t3) == RDCUCL_E_REFUSED,
          "deaf: nothing admitted on any pipe of the function after");
    CHECK(RdcuClPipeCancel(p) == RDCUCL_E_KEPT && RdcuClPipeReset(p) == RDCUCL_E_KEPT, "deaf: the pipe held, kept");
    urbs = Bus.Urbs;
    got = 99;
    CHECK(Ctl(dev, 0xC0, 1, 0, 0, 8, buf, 8, &got) == RDCUCL_E_GONE && got == 0 &&
          RdcuClPipeReset(q) == RDCUCL_E_GONE && Bus.Urbs == urbs && Bus.DeafKept == 1,
          "deaf: the function dead: a control transfer and a reset gone, nothing sent");
    CHECK(RdcuClIfSelect(dev, 0, 1) == RDCUCL_E_KEPT, "deaf: a select over a kept transfer answers kept");
    RdcuClAwUnbind(dev);
    CHECK(Bus.PendCount == 2 && t1.Done == 1, "deaf: unbound; the stack still holds the transfer and the abort");
    /* the stack ends them late: the abort's block freed by its own
       completion, the kept slot marked and nothing completed again */
    Bus.Deaf = 0;
    while (Bus.PendCount != 0) {
        BusEnd(0, USBD_STATUS_CANCELED, STATUS_CANCELLED, 0);
    }
    RunDpcs();
    CHECK(t1.Done == 1 && ContextBad == 0 && LocksHeld == 0, "deaf: the late ends complete nothing again");
    CHECK(Allocs - base == 8,
          "deaf: kept for the run: the function and its configuration, the pipe's record, its slots, their IRPs and URBs");
    KeptAllocs += Allocs - base;
    base = Allocs;

    /* an isochronous transfer the stack holds: kept like the others, and each
       of its packets kept with no bytes, whatever it held before */
    dev = BindHigh();
    (void)RdcuClIfSelect(dev, 2, 1);
    {
        RDCUCL_PIPE_CAPS ic = Caps(1, 1024, 4, 0);
        RDCUCL_ISO_PACKET pk[2];

        p = NULL;
        CHECK(RdcuClPipeOpen(dev, Ep(dev, 2, 1, 0x85), &ic, &p) == RDCUCL_OK, "deaf: an isochronous pipe");
        TxInit(&t1, p, 200, RDCUCL_XF_ISO_ASAP);
        pk[0].Offset = 0;
        pk[0].Length = 100;
        pk[0].Status = RDCUCL_OK;
        pk[0].Actual = 55;
        pk[1].Offset = 100;
        pk[1].Length = 100;
        pk[1].Status = RDCUCL_OK;
        pk[1].Actual = 66;
        t1.X.Packets = pk;
        t1.X.PacketCount = 2;
        CHECK(Submit(&t1) == RDCUCL_OK && Bus.PendCount == 1, "deaf: an isochronous transfer the stack holds");
        Bus.Deaf = 1;
        CHECK(RdcuClPipeCancel(p) == RDCUCL_E_KEPT, "deaf: its cancel's drain answers kept");
        CHECK(t1.Done == 1 && t1.St == RDCUCL_E_KEPT && t1.Actual == 0 && pk[0].Status == RDCUCL_E_KEPT &&
              pk[1].Status == RDCUCL_E_KEPT && pk[0].Actual == 0 && pk[1].Actual == 0,
              "deaf: the transfer and each packet kept, no bytes");
        RdcuClAwUnbind(dev);
        Bus.Deaf = 0;
        while (Bus.PendCount != 0) {
            BusEnd(0, USBD_STATUS_CANCELED, STATUS_CANCELLED, 0);
        }
        RunDpcs();
        CHECK(t1.Done == 1 && ContextBad == 0 && LocksHeld == 0, "deaf: the late ends complete nothing again");
        KeptAllocs += Allocs - base;
        base = Allocs;
    }

    /* a control transfer the stack holds: gone after its time and a second
       after its cancel; the core's buffer not reached after */
    dev = BindHigh();
    Bus.Deaf = 1;
    memset(buf, 0x11, sizeof(buf));
    t0 = Now;
    got = 99;
    CHECK(Ctl(dev, 0xC0, 1, 0, 0, 8, buf, 8, &got) == RDCUCL_E_GONE && got == 0, "deaf: a control transfer left: gone, no bytes");
    CHECK(Now - t0 >= (ULONGLONG)20000000UL && Now - t0 < (ULONGLONG)21000000UL && Bus.Cancels == 1 && Bus.PendCount == 1,
          "deaf: its 1 s, its cancel and 1 s more; its IRP still the stack's");
    memset(Bus.Pend[0].Urb->UrbControlVendorClassRequest.TransferBuffer, 0x77, 8);
    for (ok = 1, i = 0; i < 8; i++) {
        ok &= (buf[i] == 0x11);
    }
    CHECK(ok, "deaf: what the stack writes later lands in the request's block, not the core's buffer");
    urbs = Bus.Urbs;
    CHECK(RdcuClIfSelect(dev, 0, 1) == RDCUCL_E_GONE && Bus.Urbs == urbs, "deaf: a select of a dead function: gone, nothing sent");
    RdcuClAwUnbind(dev);
    Bus.Deaf = 0;
    BusEnd(0, USBD_STATUS_CANCELED, STATUS_CANCELLED, 0);
    CHECK(Allocs == base, "deaf: the left request's block freed by its late completion; the function freed");

    /* a bind the stack does not answer: gone after 6 s, nothing bound */
    BusReset(CfgHigh, sizeof(CfgHigh));
    Bus.Deaf = 1;
    t0 = Now;
    CHECK(RdcuClAwBind(&Lower, NULL, &dev2) == RDCUCL_E_GONE && dev2 == NULL &&
          Now - t0 >= (ULONGLONG)60000000UL && Now - t0 < (ULONGLONG)61000000UL,
          "deaf: a bind left after its descriptor's 5 s and 1 s: gone, nothing bound");
    Bus.Deaf = 0;
    BusEnd(0, USBD_STATUS_CANCELED, STATUS_CANCELLED, 0);
    CHECK(Allocs == base && Bus.PendCount == 0, "deaf: its block freed late; nothing left");
    dev = BindHigh();
    RdcuClAwUnbind(dev);
    CHECK(Allocs == base, "deaf: the device object bound again after it");

    /* an abort answered just before the drain's bound, ending nothing, and
       the stack deaf after it: the next abort waits only what is left of
       the bound, so the drain still ends within 5 s, 1 s and a slice */
    dev = BindHigh();
    p = Open(dev, 0, 0, 0x81, 2, 512);
    TxInit(&t1, p, 512, RDCUCL_XF_SHORT_OK);
    CHECK(Submit(&t1) == RDCUCL_OK && Bus.PendCount == 1, "deaf late: a transfer the stack holds");
    Bus.IgnoreAborts = 1;
    Bus.AbortMs = 4900;
    Bus.DeafAfterAbort = 1;
    t0 = Now;
    CHECK(RdcuClPipeCancel(p) == RDCUCL_E_KEPT && t1.Done == 1 && t1.St == RDCUCL_E_KEPT,
          "deaf late: the drain answers kept");
    CHECK(Now - t0 >= (ULONGLONG)60000000UL && Now - t0 <= (ULONGLONG)61500000UL,
          "deaf late: the second abort bounded by what was left of the drain's 5 s, then its cancel's 1 s");
    CHECK(Bus.Aborts == 1 && Bus.PendCount == 2, "deaf late: one abort answered, the second held by the stack");
    Bus.AbortMs = 0;
    RdcuClAwUnbind(dev);
    Bus.Deaf = 0;
    while (Bus.PendCount != 0) {
        BusEnd(0, USBD_STATUS_CANCELED, STATUS_CANCELLED, 0);
    }
    RunDpcs();
    CHECK(t1.Done == 1 && ContextBad == 0 && LocksHeld == 0, "deaf late: the late ends complete nothing again");
    KeptAllocs += Allocs - base;
    base = Allocs;

    /* the stack deaf and slow to take an abort: 4.9 s in IoCallDriver,
       then pending; the abort's wait counts that time, so the drain still
       ends within 5 s, 1 s and a slice */
    dev = BindHigh();
    p = Open(dev, 0, 0, 0x81, 2, 512);
    TxInit(&t1, p, 512, RDCUCL_XF_SHORT_OK);
    CHECK(Submit(&t1) == RDCUCL_OK && Bus.PendCount == 1, "deaf slow: a transfer the stack holds");
    Bus.Deaf = 1;
    Bus.DeafMs = 4900;
    t0 = Now;
    CHECK(RdcuClPipeCancel(p) == RDCUCL_E_KEPT && t1.Done == 1 && t1.St == RDCUCL_E_KEPT,
          "deaf slow: the drain answers kept");
    CHECK(Now - t0 >= (ULONGLONG)60000000UL && Now - t0 <= (ULONGLONG)61500000UL,
          "deaf slow: the abort's 4.9 s in IoCallDriver counted in its bound, then its cancel's 1 s");
    Bus.DeafMs = 0;
    RdcuClAwUnbind(dev);
    Bus.Deaf = 0;
    while (Bus.PendCount != 0) {
        BusEnd(0, USBD_STATUS_CANCELED, STATUS_CANCELLED, 0);
    }
    RunDpcs();
    CHECK(t1.Done == 1 && ContextBad == 0 && LocksHeld == 0, "deaf slow: the late ends complete nothing again");
    KeptAllocs += Allocs - base;
    base = Allocs;

    /* an abort that takes the stack longer than the drain's whole bound in
       IoCallDriver: answered there, the wait only looks and finds it ended
       (no cancel); held there, the wait only looks, then the cancel's 1 s */
    dev = BindHigh();
    p = Open(dev, 0, 0, 0x81, 2, 512);
    TxInit(&t1, p, 512, RDCUCL_XF_SHORT_OK);
    CHECK(Submit(&t1) == RDCUCL_OK && Bus.PendCount == 1, "slow abort: a transfer the stack holds");
    Bus.AbortMs = 6000;
    i = Bus.Cancels;
    t0 = Now;
    CHECK(RdcuClPipeCancel(p) == RDCUCL_OK && t1.Done == 1 && t1.St != RDCUCL_E_KEPT && Bus.Cancels == i &&
          Now - t0 >= (ULONGLONG)60000000UL && Now - t0 < (ULONGLONG)60100000UL,
          "slow abort: answered inside IoCallDriver after the bound: ended, no cancel, nothing kept");
    Bus.AbortMs = 0;
    TxInit(&t1, p, 512, RDCUCL_XF_SHORT_OK);
    CHECK(Submit(&t1) == RDCUCL_OK && Bus.PendCount == 1, "slow deaf: a transfer the stack holds");
    Bus.Deaf = 1;
    Bus.DeafMs = 6000;
    t0 = Now;
    CHECK(RdcuClPipeCancel(p) == RDCUCL_E_KEPT && t1.Done == 1 && t1.St == RDCUCL_E_KEPT && Bus.Cancels == i + 1,
          "slow deaf: held inside IoCallDriver past the bound: cancelled at once, the transfer kept");
    CHECK(Now - t0 >= (ULONGLONG)70000000UL && Now - t0 <= (ULONGLONG)71500000UL,
          "slow deaf: the 6 s in IoCallDriver, then only the cancel's 1 s and a slice");
    Bus.DeafMs = 0;
    RdcuClAwUnbind(dev);
    Bus.Deaf = 0;
    while (Bus.PendCount != 0) {
        BusEnd(0, USBD_STATUS_CANCELED, STATUS_CANCELLED, 0);
    }
    RunDpcs();
    CHECK(ContextBad == 0 && LocksHeld == 0, "slow deaf: the late ends complete nothing again");
    KeptAllocs += Allocs - base;
    base = Allocs;

    /* a request the adapter sends of its own with nothing to drain first:
       RESET_PIPE left after the adapter's 5 s and the cancel's 1 s */
    dev = BindHigh();
    p = Open(dev, 0, 0, 0x81, 2, 512);
    Bus.Deaf = 1;
    t0 = Now;
    CHECK(RdcuClPipeReset(p) == RDCUCL_E_GONE && Now - t0 >= (ULONGLONG)60000000UL &&
          Now - t0 < (ULONGLONG)61000000UL && Bus.PendCount == 1,
          "deaf reset: RESET_PIPE left after its 5 s and 1 s: gone, its IRP the stack's");
    RdcuClAwUnbind(dev);
    Bus.Deaf = 0;
    BusEnd(0, USBD_STATUS_CANCELED, STATUS_CANCELLED, 0);
    CHECK(Allocs == base && Bus.PendCount == 0, "deaf reset: its block freed late; the function freed");
}

/* ------------------------------------------------------------------ */
/* The image's hold (record 0031, section 14, item 4)                 */
/* ------------------------------------------------------------------ */

static DRIVER_OBJECT Drv;

/* Before any driver object is given: a bind refused, nothing sent or
   made. Run first. */
static void TestNoImage(void)
{
    RDCUCL_DEV *dev = (RDCUCL_DEV *)&Drv;

    BusReset(CfgHigh, sizeof(CfgHigh));
    CHECK(RdcuClAwBind(&Lower, NULL, &dev) == RDCUCL_E_PARAM && dev == NULL && Bus.Descs == 0 &&
          HoldMade == 0, "hold: no driver object given: the bind refused, nothing sent, no device made");
    RdcuClAwImage(NULL);
    BusReset(CfgHigh, sizeof(CfgHigh));
    CHECK(RdcuClAwBind(&Lower, NULL, &dev) == RDCUCL_E_PARAM && Bus.Descs == 0 && HoldMade == 0,
          "hold: a NULL driver object changes nothing");
    RdcuClAwImage(&Drv);
}

/* The name the device must have: \Device\RdcuClHold and the driver
   object's address, upper-case hexadecimal, every digit of a pointer. */
static int HoldNameIs(PDRIVER_OBJECT d)
{
    static const char head[] = "\\Device\\RdcuClHold";
    static const char hex[] = "0123456789ABCDEF";
    ULONG_PTR v = (ULONG_PTR)d;
    ULONG i;
    ULONG n;

    for (i = 0; head[i] != 0; i++) {
        if (HoldName[i] != (WCHAR)head[i]) {
            return 0;
        }
    }
    for (n = (ULONG)sizeof(ULONG_PTR) * 2; n != 0; n--, i++) {
        if (HoldName[i] != (WCHAR)hex[(v >> ((n - 1) * 4)) & 0xF]) {
            return 0;
        }
    }
    return HoldName[i] == 0 && HoldNameLength == i;
}

/* A bind and its unbind on a stack that answers: the passive point at which
   a hold let go in a completion is seen to end. */
static void BindUnbind(void)
{
    RDCUCL_DEV *dev = BindHigh();

    RdcuClAwUnbind(dev);
}

static void TestHold(void)
{
    RDCUCL_DEV *dev;
    RDCUCL_DEV *dev2 = NULL;
    RDCUCL_PIPE *p;
    TX t1;
    UCHAR buf[8];
    ULONG got = 0;
    long base;
    int made;

    /* every bind before this one held the image: the device stands, and
       the test's hook deletes it */
    CHECK(HoldLive == 1 && HoldMade == 1, "hold: made once, by the run's first bind, and standing since");
    RdcuClAwTestUnhold();
    CHECK(HoldLive == 0, "hold: the device deleted by the test's hook");
    base = Allocs;

    /* a bind: the device made before its first request, on the driver
       object given, by its name; standing after the unbind */
    made = HoldMade;
    dev = BindHigh();
    CHECK(HoldLive == 1 && HoldMade == made + 1 && HoldDescsAtMake == 0 && HoldDriver == &Drv,
          "hold: the device made at the bind, before its first request, on the driver object given");
    CHECK(HoldNameIs(&Drv) && HoldType == FILE_DEVICE_UNKNOWN && HoldExtension == 0,
          "hold: named \\Device\\RdcuClHold and the driver object's address, no extension");
    BusReset(CfgHigh, sizeof(CfgHigh));
    CHECK(RdcuClAwBind(&Lower2, NULL, &dev2) == RDCUCL_OK && HoldMade == made + 1 && HoldLive == 1,
          "hold: a second function bound: the same device, none made");
    RdcuClAwUnbind(dev);
    RdcuClAwUnbind(dev2);
    BindUnbind();
    CHECK(HoldLive == 1 && HoldMade == made + 1 && HoldDeleted == made && Allocs == base,
          "hold: held for the session: the unbinds and a later bind delete nothing, make nothing");

    /* a bind that fails at its second descriptor: the device made before
       its first request and left standing */
    RdcuClAwTestUnhold();
    BusReset(CfgHigh, sizeof(CfgHigh));
    Bus.DescFailAt = 2;
    made = HoldMade;
    CHECK(RdcuClAwBind(&Lower, NULL, &dev) == RDCUCL_E_STALL && HoldMade == made + 1 && HoldLive == 1 &&
          HoldDescsAtMake == 0 && Allocs == base, "hold: a failed bind held the image from before its first request");

    /* the device not made: the bind refused, nothing sent or left; made
       by the next bind */
    RdcuClAwTestUnhold();
    BusReset(CfgHigh, sizeof(CfgHigh));
    HoldFail = 1;
    dev = (RDCUCL_DEV *)&Drv;
    CHECK(RdcuClAwBind(&Lower, NULL, &dev) == RDCUCL_E_NOMEM && dev == NULL && Bus.Descs == 0 && HoldLive == 0 &&
          Allocs == base, "hold: no device made: the bind answers no memory, nothing sent or left");
    HoldFail = 0;
    BindUnbind();
    CHECK(HoldLive == 1, "hold: the next bind makes it");

    /* a request left to the stack and a kept slot: the image held all
       through, their completions running later */
    dev = BindHigh();
    p = Open(dev, 0, 0, 0x81, 1, 512);
    TxInit(&t1, p, 512, RDCUCL_XF_SHORT_OK);
    CHECK(Submit(&t1) == RDCUCL_OK, "hold kept: a transfer the stack holds");
    Bus.Deaf = 1;
    CHECK(RdcuClPipeCancel(p) == RDCUCL_E_KEPT && t1.St == RDCUCL_E_KEPT, "hold kept: kept by the drain, its abort left");
    CHECK(Ctl(dev, 0xC0, 1, 0, 0, 8, buf, 8, &got) == RDCUCL_E_GONE, "hold kept: a control transfer gone, nothing sent");
    RdcuClAwUnbind(dev);
    Bus.Deaf = 0;
    while (Bus.PendCount != 0) {
        BusEnd(0, USBD_STATUS_CANCELED, STATUS_CANCELLED, 0);
    }
    RunDpcs();
    CHECK(HoldLive == 1 && t1.Done == 1 && ContextBad == 0 && LocksHeld == 0,
          "hold kept: the late completions ran with the image held, nothing completed again");
    KeptAllocs += Allocs - base;
    RdcuClAwTestUnhold();
}

#ifdef RDCU_IOT_PERF_TEST
static void TestPerfOff(int setting, const char *label)
{
    RDCU_IOT_SPLIT split = {{0, 0, 0, 0}, 0};
    ULONG locks = PerfLockTakes, ticks = PerfTickReads, atomics = PerfAtomics;
    ULONG opens = PerfSwitchOpens, sets = PerfSetCalls, creates = PerfRegCalls;
#ifdef RDCU_IOTR_HOST_TEST
    PKTIMER before = HeartbeatTimer;
    int cancels = HeartbeatCancels;
#endif

    PerfSwitch = setting;
    RdcuIoTrStart();
    RdcuIoTrIop(1);
    RdcuIoTrIop(-1);
    RdcuIoPerfEvent(RDCU_IP_BUSY);
    RdcuIoPerfEvent(RDCU_IP_KICK);
    RdcuIoPerfEvent(RDCU_IP_RELAY);
    RdcuIoPerfAdapter(99);
    RdcuIoPerfPiece(1, 4096);
    RdcuIoPerfPieceDone(1, 1, &split);
    RdcuIoPerfLeg(1);
    RdcuIoPerfUrb(RDCU_IP_URB_COMMAND, 1, 2, 3, 0);
    RdcuIoTrSample(RDCU_IOT_ENGINE, 1000);
    RdcuIoTrTurn(RDCU_IOT_WORK, 1, 1, 0, 0, 0);
#ifdef RDCUCL_LOG_E9
    RdcuIoTrUrb();
#endif
    CHECK(!RdcuIoPerfActive() && RdcuIoTrNow() == 0 &&
          PerfLockTakes == locks && PerfTickReads == ticks && PerfAtomics == atomics,
          label);
    RdcuIoPerfStopRequest();
    RdcuIoTrStop();
#ifdef RDCU_IOTR_HOST_TEST
    CHECK(HeartbeatTimer == before && HeartbeatCancels == cancels,
          "perf: LogE9 does not start or cancel the disabled heartbeat");
#endif
    CHECK(PerfSwitchOpens == opens + 1 && PerfRegCalls == creates &&
          PerfSetCalls == sets && PerfWrites == 0,
          "perf: disabled service does one switch lookup and no snapshot registry I/O");
}

static void PerfStackResubmit(RDCUCL_XFER *x)
{
    PerfEsp = 0x1000;
    TDone(x);
}

static void TestPerfStack(void)
{
    RDCU_IP_STACK_SCOPE direct, turn;
    RDCUCL_DEV *dev;
    RDCUCL_PIPE *pipe;
    TX a, b;
    int restored;

    PerfSwitch = 1;
    RdcuIoTrStart();
    (void)RdcuIoPerfTestHost(1);
    dev = BindHigh();
    pipe = Open(dev, 0, 0, 0x02, 2, 512);
    /* Retire one queued completion inside a live outer scope. Check the
       restored link before another send could follow a dangling DPC scope. */
    InlineSubmit(&a, pipe);
    InlineBusEnd(0, PASSIVE_LEVEL);
    RdcuIoPerfStackBegin(&direct, RDCU_IP_STACK_DIRECT, 0x1800);
    PerfEsp = 0x1500;
    RunDpcs();
    RdcuIoPerfStackBegin(&turn, RDCU_IP_STACK_INLINETURN, 0x1400);
    restored = turn.Outer == &direct;
    RdcuIoPerfStackEnd(&turn);
    RdcuIoPerfStackEnd(&direct);
    PerfEsp = 0;
    CHECK(restored, "perf stack: DPC return restores the enclosing scope");
    if (!restored) {
        RdcuClAwUnbind(dev);
        (void)RdcuIoPerfTestHost(0);
        RdcuIoTrStop();
        return;
    }

    RdcuClAwUseInlineRetire(dev);
    InlineSubmit(&a, pipe);
    a.X.Complete = PerfStackResubmit;
    a.Resubmit = 1;
    PerfEsp = 0x1800;
    InlineBusEnd(0, DISPATCH_LEVEL);
    /* The compiled-out leg retires A here, so the same send measures DPC. */
    RunDpcs();
    InlineBusEnd(0, DISPATCH_LEVEL);
    RunDpcs();

    InlineSubmit(&a, pipe);
    a.X.Complete = PerfStackResubmit;
    a.Resubmit = 1;
    InlineBusEnd(0, PASSIVE_LEVEL);
    PerfEsp = 0x1500;
    RunDpcs();
    InlineBusEnd(0, PASSIVE_LEVEL);
    RunDpcs();

    CurrentIrql = DISPATCH_LEVEL;
    RdcuIoPerfStackBegin(&direct, RDCU_IP_STACK_DIRECT, 0x1400);
    RdcuIoPerfStackBegin(&turn, RDCU_IP_STACK_INLINETURN, 0x1300);
    PerfEsp = 0x1100;
    InlineSubmit(&a, pipe);
    RdcuIoPerfStackEnd(&turn);
    PerfEsp = 0x1200;
    InlineSubmit(&b, pipe);
    RdcuIoPerfStackEnd(&direct);
    CurrentIrql = PASSIVE_LEVEL;
    InlineBusEnd(0, PASSIVE_LEVEL);
    InlineBusEnd(0, PASSIVE_LEVEL);
    RunDpcs();
    PerfEsp = 0;

    RdcuClAwUnbind(dev);
    (void)RdcuIoPerfTestHost(0);
    RdcuIoPerfTestReport();
#if RDCU_AW_INLINE_RETIRE
    CHECK(strcmp(PerfLines[38], "stack inline=2048 dpc=1280 direct=768 inlineturn=512") == 0 &&
          strcmp(PerfLines[39], "stack-samples inline=1 dpc=1 direct=2 inlineturn=1") == 0,
          "perf stack: real sends sample each scope and keep its largest delta");
#else
    CHECK(strcmp(PerfLines[38], "stack inline=0 dpc=2048 direct=768 inlineturn=512") == 0 &&
          strcmp(PerfLines[39], "stack-samples inline=0 dpc=2 direct=2 inlineturn=1") == 0,
          "perf stack: compiled-out inline collects no inline samples");
#endif
    RdcuIoTrStop();

    PerfSwitch = 0;
    RdcuIoTrStart();
    CurrentIrql = DISPATCH_LEVEL;
    RdcuIoPerfStackBegin(&direct, RDCU_IP_STACK_DIRECT, 0x1400);
    RdcuIoPerfStackSend(0x1000);
    RdcuIoPerfStackEnd(&direct);
    CurrentIrql = PASSIVE_LEVEL;
    RdcuIoTrStop();

    PerfSwitch = 1;
    RdcuIoTrStart();
    (void)RdcuIoPerfTestHost(1);
    (void)RdcuIoPerfTestHost(0);
    RdcuIoPerfTestReport();
    CHECK(strcmp(PerfLines[38], "stack inline=0 dpc=0 direct=0 inlineturn=0") == 0 &&
          strcmp(PerfLines[39], "stack-samples inline=0 dpc=0 direct=0 inlineturn=0") == 0,
          "perf stack: reset clears maxima and counts");
    RdcuIoTrStop();
}

static void TestPerf(void)
{
    RDCUCL_DEV *dev;
    RDCUCL_PIPE *pipe;
    TX a, b, status;
    RDCU_IOT_ROUTE route;
    RDCU_IOT_SPLIT split = {{0, 0, 0, 0}, 0};
    ULONG calls, i, writes;
    static const char *const families[] = {
        "ioperf image=rdcumsc.sys", "read pieces=", "write pieces=",
        "ios turns=", "continue arms=", "adapter runs=", "worker turns=",
        "retry busy10=", "hops-per-piece ", "read-data-urbs ", "write-data-urbs ",
        "read-size <=4k=", "write-size <=4k=", "read-size <=32k=",
        "write-size <=32k=", "hcd-split n/a", "in n=", "p n=", "x n=",
        "d n=", "s n=", "cb n=", "g n=", "reserve n=", "refill n=",
        "pause n=", "lateness n=", "h n=", "d-return n=", "submit-send n=",
        "send-irp n=", "irp-dpc n=", "dpc-engine n=", "idle n=", "ios-turn n=",
        "data-leg-us lt250=",
        "data-leg-us lt2000=", "registry open-fail=", "stack inline=", "stack-samples inline="
    };

    SetNow(100000);
    TestPerfOff(-1, "perf: absent switch leaves locks, clocks and atomics untouched");
    TestPerfOff(0, "perf: zero switch leaves locks, clocks and atomics untouched");
    TestPerfOff(3, "perf: unsupported switch type stays off");
    TestPerfOff(4, "perf: switch with the wrong size stays off");

    PerfSwitch = 1;
    RdcuIoTrStart();
    (void)RdcuIoPerfTestHost(1);
    dev = BindHigh();
    pipe = Open(dev, 0, 0, 0x81, 2, 1024);
    memset(&route, 0, sizeof(route));
    RdcuIoPerfPiece(0, 1024);
    route.Start = RdcuIoTrNow();
    WatchedRoute = &route;
    SetNow(Now + 1000);
    TxInit(&a, pipe, 512, 0);
    TxInit(&b, pipe, 512, 0);
    CHECK(RdcuIoPerfSubmit(&a.X, &route, 1) == RDCUCL_OK &&
          RdcuIoPerfSubmit(&b.X, &route, 1) == RDCUCL_OK,
          "perf: two real data URBs are submitted for one READ");
    SetNow(Now + 2000);
    BusEnd(0, USBD_STATUS_SUCCESS, STATUS_SUCCESS, 512);
    SetNow(Now + 2000);
    BusEnd(0, USBD_STATUS_SUCCESS, STATUS_SUCCESS, 512);
    SetNow(Now + 1000);
    RunDpcs();
    TxInit(&status, pipe, 16, 0);
    CHECK(RdcuIoPerfSubmit(&status.X, &route, 0) == RDCUCL_OK,
          "perf: a protocol URB shares the piece route");
    SetNow(Now + 3000);
    BusEnd(0, USBD_STATUS_SUCCESS, STATUS_SUCCESS, 16);
    SetNow(Now + 1000);
    RunDpcs();
    SetNow(Now + 500);
    WatchedRoute = NULL;
    CHECK(LockedFirst == 1 && LockedUrbs == 2,
          "perf: route first-send and data URB count change under the device lock");
    CHECK(LockedRetire == 3,
          "perf: each retiring leg updates the route under the device lock");
    RdcuIoPerfAccumulate(&split, &route, RdcuIoTrNow());
    RdcuIoPerfPieceDone(0, route.Urbs, &split);
    memset(&split, 0, sizeof(split));
    CHECK(route.Urbs == 2 && route.DataTicks == 6000 && route.QueueTicks == 5000,
          "perf: only data sends count, two coalesced slots retain distinct IRP wait times");
    RdcuIoPerfEvent(RDCU_IP_BUSY);
    RdcuIoPerfEvent(RDCU_IP_KICK);
    RdcuIoPerfEvent(RDCU_IP_ARM);
    RdcuIoPerfEvent(RDCU_IP_EXPIRE);
    RdcuIoPerfEvent(RDCU_IP_INLINE);
    RdcuIoPerfEvent(RDCU_IP_INLINE);
    RdcuIoPerfEvent(RDCU_IP_DIRECT);
    RdcuIoTrContinue(1, 15001);
    /* A gap of 100 ms or more is the workload's idle time, left out. */
    RdcuIoTrGap(RDCU_IOT_IDLE, 1, 7001);
    RdcuIoTrGap(RDCU_IOT_IDLE, 1, 1000001);
    RdcuIoTrGap(RDCU_IOT_IDLE, 0, 5000);
    RdcuIoTrGap(RDCU_IOT_TURN, 1000001, 1);
    RdcuIoTrGap(RDCU_IOT_TURN, 1, 1000000);
    RdcuIoTrSample(RDCU_IOT_ENGINE, ((RDCU_IOTICK)1 << 32) - 10);
    RdcuIoTrSample(RDCU_IOT_ENGINE, 20);
    SetNow(4999 * (RDCU_IOTICK)10000 + 100000);
    RdcuIoPerfPiece(1, 8192);
    RdcuIoPerfPieceDone(1, 0, &split);
    RdcuIoPerfTestReport();
    CHECK(PerfWrites == 0, "perf cadence: active rewrite waits five seconds");
    SetNow(Now + 10000);
    CurrentIrql = DISPATCH_LEVEL;
    RdcuIoPerfTestReport();
    CHECK(PerfRegCalls == 0, "perf cadence: a DPC cannot even open the dump key");
    CurrentIrql = PASSIVE_LEVEL;
    RdcuIoPerfTestReport();
    CHECK(PerfWrites == 1 && PerfSeq == 1 && PerfVersion == 5,
          "perf cadence: first active write commits a complete snapshot");
    for (i = 0; i < sizeof(families) / sizeof(families[0]); i++) {
        CHECK(strncmp(PerfLines[i], families[i], strlen(families[i])) == 0,
              "perf snapshot: every counter family present");
    }
    CHECK(strcmp(PerfLines[1], "read pieces=1 bytes=1024") == 0 &&
          strcmp(PerfLines[2], "write pieces=1 bytes=8192") == 0 &&
          strcmp(PerfLines[3], "ios turns=0 kicks=1 relay=0") == 0 &&
          strcmp(PerfLines[5], "adapter runs=2 slots=3 max-slots=2") == 0 &&
          strcmp(PerfLines[4], "continue arms=1 expires=1 inline=2 direct=1") == 0 &&
          strcmp(PerfLines[7], "retry busy10=1 retry10=0 bridge10=0") == 0 &&
          strstr(PerfLines[9], "min=2 max=2 avg1000=2000 pieces=1") != NULL &&
          strstr(PerfLines[18], "sum-us=429496730") != NULL &&
          strstr(PerfLines[26], "sum-us=500 max-us=500") != NULL &&
          strstr(PerfLines[30], "n=1 sum-us=600 max-us=600") != NULL &&
          strstr(PerfLines[33], "idle n=1 sum-us=700 max-us=700") != NULL &&
          strstr(PerfLines[34], "ios-turn n=1 sum-us=99999 max-us=99999") != NULL &&
          strstr(PerfLines[35], "lt250=1 lt500=1 lt1000=0") != NULL,
          "perf snapshot: enabled events, data, cadence and wrap counters are decimal");
    SetNow(Now + 1998 * (RDCU_IOTICK)10000);
    RdcuIoPerfTestReport();
    CHECK(PerfWrites == 1, "perf cadence: no idle rewrite before two seconds");
    SetNow(Now + 10000);
    PerfNoKey = 1;
    calls = PerfRegCalls;
    RdcuIoPerfTestReport();
    CHECK(PerfRegCalls == calls + 1 && PerfWrites == 1,
          "perf registry: a failed key open writes nothing");
    PerfNoKey = 0;
    SetNow(Now + 1000 * (RDCU_IOTICK)10000);
    RdcuIoPerfTestReport();
    CHECK(PerfWrites == 1, "perf cadence: idle rewrite is attempted once");
    RdcuIoPerfPiece(0, 512);
    RdcuIoPerfPieceDone(0, 0, &split);
    RdcuIoPerfTestReport();
    CHECK(PerfWrites == 1, "perf cadence: renewed activity respects the active interval");
    SetNow(Now + 2000 * (RDCU_IOTICK)10000);
    RdcuIoPerfTestReport();
    CHECK(PerfWrites == 2 && strstr(PerfLines[37], "open-fail=1") != NULL,
          "perf cadence: the next idle snapshot records the key failure");
    CHECK(RdcuIoPerfTestHost(0), "perf cadence: last executor asks to flush");
    RdcuIoPerfTestReport();
    CHECK(PerfWrites == 3, "perf cadence: last executor flushes");
    SetNow(Now + 3000 * (RDCU_IOTICK)10000);
    (void)RdcuIoPerfTestHost(1);
    RdcuIoPerfPiece(0, 512);
    SetNow(Now + 2000 * (RDCU_IOTICK)10000);
    RdcuIoPerfTestReport();
    CHECK(PerfWrites == 3, "perf cadence: re-add starts a fresh active interval");
    RdcuIoPerfPieceDone(0, 0, &split);
    (void)RdcuIoPerfTestHost(0);
    RdcuIoPerfTestReport();
    CHECK(PerfWrites == 4 && strcmp(PerfLines[1], "read pieces=3 bytes=2048") == 0,
          "perf cadence: totals survive removal and re-add");
    RdcuClAwUnbind(dev);
    RdcuIoTrStop();
    RdcuIoTrStop();
    CHECK(PerfWrites == 5 && !RdcuIoPerfActive() && RdcuIoTrNow() == 0,
          "perf cadence: stop publishes exactly once and clears timing");
    RdcuIoTrStart();
    RdcuIoPerfPiece(1, 512);
    RdcuIoPerfPieceDone(1, 1, &split);
    RdcuIoPerfTestReport();
    CHECK(PerfWrites == 5, "perf cadence: restart clears the stop request");
    SetNow(Now + 2000 * (RDCU_IOTICK)10000);
    RdcuIoPerfTestReport();
    CHECK(PerfWrites == 6 && strcmp(PerfLines[2], "write pieces=2 bytes=8704") == 0,
          "perf cadence: restart can publish again and keeps cumulative totals");
    RdcuIoTrStop();

    PerfSwitch = 2;
    RdcuIoTrStart();
    CHECK(RdcuIoPerfActive(), "perf: nonzero four-byte binary enables collection");
    (void)RdcuIoPerfTestHost(1);
    RdcuIoPerfPiece(0, 256);
    writes = PerfWrites;
    RdcuIoPerfStopRequest();
    RdcuIoPerfTestReport();
    CHECK(PerfWrites == writes + 1, "perf shutdown: early snapshot is written");
    RdcuIoPerfPieceDone(0, 3, &split);
    RdcuIoPerfEvent(RDCU_IP_RELAY);
    (void)RdcuIoPerfTestHost(0);
    RdcuIoPerfTestReport();
    CHECK(PerfWrites == writes + 2 && strstr(PerfLines[3], "relay=1") != NULL &&
          strstr(PerfLines[9], "max=3") != NULL,
          "perf shutdown: last executor publishes late completions after early flush");
    RdcuIoTrStop();
    CHECK(PerfWrites == writes + 2, "perf shutdown: successful final is not repeated");

    RdcuIoTrStart();
    (void)RdcuIoPerfTestHost(1);
    RdcuIoPerfStopRequest();
    (void)RdcuIoPerfTestHost(0);
    writes = PerfWrites;
    PerfFailCommit = 1;
    RdcuIoPerfTestReport();
    CHECK(PerfWrites == writes && PerfSeq == 0,
          "perf shutdown: failed final commit leaves the sequence invalid");
    PerfFailCommit = 0;
    RdcuIoTrStop();
    CHECK(PerfWrites == writes + 1 && strstr(PerfLines[37], "write-fail=1") != NULL,
          "perf shutdown: passive unload retries the failed final write");

}

/* Completion at DISPATCH_LEVEL, without the adapter lock. */
static void PerfAdvanceRetire(RDCUCL_XFER *x)
{
    SetNow(10000055);
    TDone(x);
}

/* Fake PASSIVE_LEVEL with no lock held, except bus and DPC entries. */
static void TestPerfUasStamps(void)
{
    RDCUCL_DEV *dev;
    RDCUCL_PIPE *pipe;
    TX command, data, status;
    RDCU_IOT_ROUTE route = {0};
    RDCU_IOTICK final = 0;

    CHECK(RdcuIoPerfTestHz(250000000, 500000, 10000000) == ((RDCU_IOTICK)500000000UL * 10) &&
          RdcuIoPerfTestHz(1, 0, 1) == 0 &&
          RdcuIoPerfTestHz((RDCU_IOTICK)-1, 1, 2) == 0,
          "perf clock: calibration uses the reference ratio and rejects invalid counts");
    PerfSwitch = 1;
    SetNow(10000000);
    PerfStampStep = 17;
    RdcuIoTrStart();
    PerfStampStep = PerfFineOffset = 0;
    (void)RdcuIoPerfTestHost(1);
    dev = BindHigh();
    pipe = Open(dev, 0, 0, 0x81, 2, 1024);
    route.Start = 10000000;
    route.PreviousStatus = 9999990;
    TxInit(&command, pipe, 32, 0);
    command.X.Complete = PerfAdvanceRetire;
    TxInit(&data, pipe, 512, 0);
    TxInit(&status, pipe, 16, 0);
    SetNow(10000010);
    CHECK(RdcuIoPerfUasSubmit(&command.X, &route, RDCU_IP_URB_COMMAND, NULL) == RDCUCL_OK,
          "perf URB: command sent");
    SetNow(10000020);
    CHECK(RdcuIoPerfUasSubmit(&data.X, &route, RDCU_IP_URB_DATA, NULL) == RDCUCL_OK,
          "perf URB: data sent");
    SetNow(10000030);
    BusEnd(0, USBD_STATUS_SUCCESS, STATUS_SUCCESS, 32);
    SetNow(10000040);
    BusEnd(0, USBD_STATUS_SUCCESS, STATUS_SUCCESS, 512);
    SetNow(10000050);
    RunDpcs();
    RdcuClAwUseInlineRetire(dev);
    SetNow(10000060);
    CHECK(RdcuIoPerfUasSubmit(&status.X, &route, RDCU_IP_URB_STATUS, &final) == RDCUCL_OK,
          "perf URB: status sent");
    SetNow(10000070);
    InlineBusEnd(0, DISPATCH_LEVEL);
    SetNow(10000080);
    RunDpcs();
    CHECK(final == 10000070, "perf URB: status returns IRP entry time");
    RdcuIoPerfNext(route.PreviousStatus, route.First);
    RdcuIoPerfNext(route.First - 1000000, route.First);
    RdcuIoPerfNext(route.First + 1, route.First);
    RdcuIoPerfUrb(RDCU_IP_URB_COMMAND, 30, 20, 40, 0);
    RdcuIoPerfUrb(RDCU_IP_URB_DATA, 10, 30, 20, 0);
    RdcuClAwUnbind(dev);
    CHECK(RdcuIoPerfTestHost(0), "perf URB: last host flushes the sample");
    RdcuIoPerfTestReport();
    CHECK(strcmp(PerfLines[40], "clock unit=performance-counter-ticks hz=10000000 stamp-avg-ticks=17") == 0,
          "perf clock: snapshot reports the measured average stamp cost");
    CHECK(strcmp(PerfLines[41], "completion-to-next-submit n=1 sum-ticks=20 max-ticks=20") == 0,
          "perf gap: use first send and reject idle and reversed spans");
    CHECK(strcmp(PerfLines[42], "command n=1 inline=0 send-irp-ticks=20 irp-retire-ticks=20") == 0 &&
          strcmp(PerfLines[43], "command last sent=10000010 irp=10000030 retired=10000050") == 0 &&
          strcmp(PerfLines[44], "data n=1 inline=0 send-irp-ticks=20 irp-retire-ticks=15") == 0 &&
          strcmp(PerfLines[45], "data last sent=10000020 irp=10000040 retired=10000055") == 0,
          "perf URB: command and data keep distinct ordered stamp triples");
#if RDCU_AW_INLINE_RETIRE
    CHECK(strcmp(PerfLines[46], "status n=1 inline=1 send-irp-ticks=10 irp-retire-ticks=0") == 0 &&
          strcmp(PerfLines[47], "status last sent=10000060 irp=10000070 retired=10000070") == 0,
          "perf URB: inline status reports actual retirement");
#else
    CHECK(strcmp(PerfLines[46], "status n=1 inline=0 send-irp-ticks=10 irp-retire-ticks=10") == 0 &&
          strcmp(PerfLines[47], "status last sent=10000060 irp=10000070 retired=10000080") == 0,
          "perf URB: deferred status reports actual retirement");
#endif
    RdcuIoTrStop();
}

static void TestPerfPreamble(void)
{
    RDCU_IOT_PREAMBLE first = {10, 12, 22, 52, 57, 60, {26, 40}, 3, 64, RDCU_IP_PRE_INLINE};
    RDCU_IOT_PREAMBLE second = {100, 103, 109, 120, 122, 126, {0, 0}, 0, 0, RDCU_IP_PRE_INLINE};
    RDCU_IOT_PREAMBLE dpc = {30, 32, 34, 36, 38, 40, {0, 0}, 0, 0, RDCU_IP_PRE_DPC};
    RDCU_IOT_PREAMBLE direct = {30, 31, 32, 33, 34, 35, {0, 0}, 0, 0, RDCU_IP_PRE_DIRECT};
    RDCU_IOT_PREAMBLE invalid = {100, 110, 109, 120, 122, 126, {0, 0}, 0, 0, RDCU_IP_PRE_INLINE};
    RDCU_IOT_SPLIT split = {{0, 0, 0, 0}, 0};
    ULONG locks, ticks, reads = 0, writes = 0, commands = 0;
    char expected[160];

    PerfSwitch = 0;
    RdcuIoTrStart();
    locks = PerfLockTakes;
    ticks = PerfTickReads;
    RdcuIoPerfPreamble(&first);
    CHECK(locks == PerfLockTakes && ticks == PerfTickReads,
          "preamble off: the hook takes no timing lock and reads no clock");

    PerfSwitch = 1;
    RdcuIoTrStart();
    (void)RdcuIoPerfTestHost(1);
    RdcuIoPerfPiece(0, 512);
    RdcuIoPerfPieceDone(0, 1, &split);
    RdcuIoPerfUrb(RDCU_IP_URB_COMMAND, 10, 20, 30, 0);
    RdcuIoPerfPreamble(&first);
    RdcuIoPerfPreamble(&second);
    RdcuIoPerfPreamble(&dpc);
    RdcuIoPerfPreamble(&direct);
    RdcuIoPerfPreamble(&invalid);
    invalid = direct;
    invalid.Kind = RDCU_IP_PRE_KINDS;
    RdcuIoPerfPreamble(&invalid);
    CHECK(RdcuIoPerfTestHost(0), "preamble: last host flushes the sample");
    RdcuIoPerfTestReport();
    CHECK(PerfVersion == 5 &&
          strcmp(PerfLines[53], "preamble inline total n=2 sum-ticks=76 mean-ticks=38 max-ticks=50") == 0 &&
          strcmp(PerfLines[60], "preamble dpc total n=1 sum-ticks=10 mean-ticks=10 max-ticks=10") == 0 &&
          strcmp(PerfLines[66], "preamble direct total n=1 sum-ticks=5 mean-ticks=5 max-ticks=5") == 0,
          "preamble: each turn kind has its own bucket");
    CHECK(strcmp(PerfLines[48], "preamble inline register n=2 sum-ticks=16 mean-ticks=8 max-ticks=10") == 0 &&
          strcmp(PerfLines[49], "preamble inline watch n=2 sum-ticks=41 mean-ticks=20 max-ticks=30") == 0 &&
          strcmp(PerfLines[51], "preamble inline stopped-pop n=2 sum-ticks=7 mean-ticks=3 max-ticks=5") == 0 &&
          strcmp(PerfLines[52], "preamble inline rest n=2 sum-ticks=12 mean-ticks=6 max-ticks=7") == 0,
          "preamble: split ticks add up and invalid turns are dropped");
    CHECK(strcmp(PerfLines[50], "preamble inline timer-set n=1 sum-ticks=14 mean-ticks=7 max-ticks=14") == 0,
          "preamble: timer-set mean uses all timed turns");
    CHECK(strcmp(PerfLines[67], "inline-d entry n=1 sum-ticks=7 mean-ticks=7 max-ticks=7") == 0 &&
          strcmp(PerfLines[68], "inline-d preamble n=1 sum-ticks=50 mean-ticks=50 max-ticks=50") == 0 &&
          strcmp(PerfLines[69], "inline-d async-pop n=1 sum-ticks=4 mean-ticks=4 max-ticks=4") == 0 &&
          strcmp(PerfLines[70], "inline-d total n=1 sum-ticks=61 mean-ticks=61 max-ticks=61") == 0,
          "preamble: a paired DONE splits into entry, preamble and async pop");
    (void)sscanf(PerfLines[1], "read pieces=%lu", &reads);
    (void)sscanf(PerfLines[2], "write pieces=%lu", &writes);
    (void)sscanf(PerfLines[42], "command n=%lu", &commands);
    (void)sprintf(expected, "preamble turns=4 commands=%lu pieces=%lu turns-per-command-x1000=%lu",
                  commands, reads + writes, commands != 0 ? 4000UL / commands : 0);
    CHECK(commands != 0 && commands != reads + writes && strcmp(PerfLines[54], expected) == 0,
          "preamble: turns per command use the command URB sample count");
    RdcuIoTrStop();
}

static RDCUCL_HOST *PerfBindExecutor(void)
{
    static RDCUCL_CLASS cls;
    RDCUCL_HOST *host = NULL;

    RdcuIoTrStart();
    memset(&X, 0, sizeof(X));
    memset(&cls, 0, sizeof(cls));
    cls.Version = RDCUCL_CONTRACT_VERSION;
    cls.Attach = XAttach;
    cls.Detach = XDetach;
    cls.Work = XWork;
    cls.Deferred = XDeferred;
    ThReal = 1;
    BusReset(CfgHigh, sizeof(CfgHigh));
    if (RdcuClWhCreate(&cls, NULL, &host) != RDCUCL_OK ||
        RdcuClWhStart(host, &Lower, NULL, 0) != RDCUCL_OK)
        Fatal("perf poweroff: start the bound executor");
    return host;
}

static void TestPerfBoundShutdown(void)
{
    RDCUCL_HOST *host = PerfBindExecutor();
    RDCU_IOT_SPLIT split = {{0, 0, 0, 0}, 0};
    ULONG writes, sets, start;

    RdcuIoPerfPiece(1, 512);
    XLetRun(1);
    writes = PerfWrites;
    start = RdcuClClockMs();
    RdcuIoPerfStopRequest();
    XLetRun(1);
    CHECK(PerfWrites == writes + 1 && RdcuClClockMs() - start < 100,
          "perf poweroff: stop wakes the bound executor before its timeout");

    start = RdcuClClockMs();
    CurrentIrql = DISPATCH_LEVEL;
    RdcuIoPerfPieceDone(1, 1, &split);
    CurrentIrql = PASSIVE_LEVEL;
    XLetRun(1);
    CHECK(PerfWrites == writes + 2 && PerfSeq != 0 && RdcuClClockMs() - start < 100 &&
          strstr(PerfLines[10], "max=1") != NULL,
          "perf poweroff: a late completion wakes the bound executor before its timeout");

    RdcuIoPerfPiece(1, 512);
    writes = PerfWrites;
    sets = PerfSetCalls;
    PerfFailCommit = 1;
    RdcuIoPerfPieceDone(1, 2, &split);
    XLetRun(100);
    CHECK(PerfWrites == writes && PerfSeq == 0 && PerfSetCalls > sets,
          "perf poweroff: a failed settle commit invalidates Seq");
    PerfFailCommit = 0;
    XLetRun(101);
    CHECK(PerfWrites == writes + 1 && PerfSeq != 0 &&
          strstr(PerfLines[10], "max=2") != NULL,
          "perf poweroff: the next executor turn retries the failed settle commit");
    writes = PerfWrites;
    XLetRun(101);
    CHECK(PerfWrites == writes, "perf poweroff: a quiet point with nothing new writes nothing");
    RdcuClWhStop(host);
    CHECK(PerfWrites == writes + 1, "perf poweroff: the final after the drain is still due");
    RdcuClWhDelete(host);
    ThReal = 0;
    RdcuIoTrStop();
    CHECK(PerfWrites == writes + 1, "perf poweroff: the final is not repeated");
}

static void TestPerfCriticalShutdown(void)
{
    RDCUCL_HOST *host = PerfBindExecutor();
    RDCU_IOT_SPLIT split = {{0, 0, 0, 0}, 0};
    ULONG writes = PerfWrites;

    RdcuIoPerfPiece(1, 512);
    XLetRun(1);
    PerfInterruptsOff = 1;
    RdcuIoTrStopNote();
    PerfInterruptsOff = 0;
    XLetRun(100);
    CHECK(PerfWrites == writes + 1 && PerfSeq != 0,
          "perf critical shutdown: the bound executor commits a flush by its timeout");
    RdcuIoPerfPieceDone(1, 1, &split);
    XLetRun(1);
    CHECK(PerfWrites == writes + 2 && PerfSeq != 0,
          "perf critical shutdown: completion after the flush makes a settle due");
    RdcuClWhStop(host);
    RdcuClWhDelete(host);
    ThReal = 0;
    RdcuIoTrStop();

    writes = PerfWrites;
    host = PerfBindExecutor();
    RdcuIoPerfPiece(1, 512);
    XLetRun(1);
    CHECK(PerfWrites == writes, "perf critical shutdown: image restart clears the stop note");
    RdcuIoTrStopNote();
    RdcuIoPerfPieceDone(1, 1, &split);
    XLetRun(1);
    CHECK(PerfWrites == writes + 1 && PerfSeq != 0,
          "perf critical shutdown: a piece ending before the timed turn still wakes the executor");
    RdcuClWhStop(host);
    RdcuClWhDelete(host);
    ThReal = 0;
    RdcuIoTrStop();
}

static void TestPerfStopWriteRetry(void)
{
    RDCUCL_HOST *host = PerfBindExecutor();
    ULONG writes = PerfWrites, failures = PerfFailedCommits;

    XLetRun(1);
    PerfFailCommit = 1;
    RdcuIoPerfStopRequest();
    XLetRun(1);
    CHECK(PerfFailedCommits == failures + 1 && PerfSeq == 0 && PerfWrites == writes,
          "perf poweroff: a failed initial stop flush waits for another turn");
    PerfFailCommit = 0;
    XLetRun(100);
    CHECK(PerfWrites == writes + 1 && PerfSeq != 0,
          "perf poweroff: the next timed turn retries the failed stop flush without a late piece");
    RdcuClWhStop(host);
    RdcuClWhDelete(host);
    ThReal = 0;
    RdcuIoTrStop();
}

static void TestPerfStopWriteLimit(void)
{
    RDCUCL_HOST *host = PerfBindExecutor();
    RDCU_IOT_SPLIT split = {{0, 0, 0, 0}, 0};
    ULONG failures = PerfFailedCommits, opens, logs = PerfGiveUpLogs;

    RdcuIoPerfPiece(1, 512);
    XLetRun(1);
    PerfFailCommit = 1;
    RdcuIoPerfStopRequest();
    XLetRun(1);
    XLetRun(100);
    XLetRun(100);
    CHECK(PerfFailedCommits == failures + 3 && PerfSeq == 0,
          "perf poweroff: exactly three failed writes exhaust the shutdown budget");
    opens = PerfRegCalls;
    RdcuIoPerfPieceDone(1, 1, &split);
    XLetRun(400);
    CHECK(PerfRegCalls == opens,
          "perf poweroff: later turns and a late completion cannot write after the limit");
    RdcuClWhStop(host);
    RdcuClWhDelete(host);
    ThReal = 0;
    RdcuIoTrStop();
    CHECK(PerfRegCalls == opens && PerfFailedCommits == failures + 3,
          "perf poweroff: detach and passive unload cannot write after the limit");
    CHECK(PerfGiveUpLogs == logs + 1,
          "perf poweroff: hitting the failure limit logs giving up once");
    PerfFailCommit = 0;
}
static void TestPerfStopSharedFailureLimit(void)
{
    RDCU_IOT_SPLIT split = {{0, 0, 0, 0}, 0};
    ULONG failures = PerfFailedCommits, writes = PerfWrites, logs = PerfGiveUpLogs;

    RdcuIoTrStart();
    (void)RdcuIoPerfTestHost(1);
    RdcuIoPerfPiece(1, 512);
    RdcuIoPerfStopRequest();
    PerfFailCommit = 1;
    RdcuIoPerfTestReport();
    PerfFailCommit = 0;
    RdcuIoPerfTestReport();
    CHECK(PerfFailedCommits == failures + 1 && PerfWrites == writes + 1,
          "perf poweroff: a successful flush retry follows one failure");

    RdcuIoPerfPieceDone(1, 1, &split);
    PerfFailCommit = 1;
    RdcuIoPerfTestReport();
    CHECK(PerfFailedCommits == failures + 2,
          "perf poweroff: the settle failure shares the shutdown budget");
    (void)RdcuIoPerfTestHost(0);
    RdcuIoPerfTestReport();
    CHECK(PerfFailedCommits == failures + 3 && PerfGiveUpLogs == logs + 1,
          "perf poweroff: a failed final exhausts the budget despite an earlier success");
    PerfFailCommit = 0;
    RdcuIoTrStop();
    CHECK(PerfWrites == writes + 1 && PerfSeq == 0,
          "perf poweroff: passive unload skips the final retry at the shared limit");
}
#endif

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuclwxBody)
{
    long base = Allocs;


#if defined(RDCU_IOTR_HOST_TEST) && !defined(RDCU_IOT_PERF_TEST)
    TestHeartbeat();
#endif
    ThInit();
#ifdef RDCU_CLOCK_TICKS
    TestTickHigh();
    TestTickClock();
#endif
    TestNoImage();
    TestBind();
    TestSpeed();
    TestOpen();
    TestBulk();
    TestCancel();
    TestDrains();
    TestSelect();
    TestControl();
    TestHandoff();
    TestReset();
    TestResetOverlap();
    TestIso();
    TestIsoCaptureCadence();
    TestFrame();
    TestStreamsAndValues();
    TestStreamsBus();
    TestUnbind();
    TestDpcBudget();
#ifdef RDCU_TEST_AW_INLINE
    TestInlineRetire();
#if RDCU_AW_INLINE_RETIRE
    TestInlineRundown(0);
    TestInlineRundown(1);
#endif
#endif
    TestHandback();
    TestDpcHandbackPause();
    TestStallDrain();
    TestDeaf();
    TestHold();
    TestHost();
    TestWaitTimer();
    TestHostCall();
    TestPost();
    CHECK(HoldLive == 1, "hold: the hosts' runs where WDM 1.10 is answered held the image too");
    TestStoreJet();
#ifdef RDCU_TEST_UAS
    TestStoreJetUas();
#endif
    TestHostBare();
    TestTimedWaitLosesWake();
    TestWatch();
    TestBorrow(BORROW_WAKE);
    TestBorrow(BORROW_WATCHDOG);
    TestBorrow(BORROW_STOP);
    TestBorrow(BORROW_CALL);
    TestBorrow(BORROW_TIMER);
    TestBorrow(BORROW_STOP_DEFERRED);
    TestBorrow(BORROW_RETRY);
    TestBorrow(BORROW_STOP_CALL);
    TestBorrow(BORROW_SERVING);
    TestBorrow(BORROW_WATCHDOG_WAKE);
    TestBorrow(BORROW_TRANSFER);
    TestBorrow(BORROW_REENTER_EXEC);
    TestBorrow(BORROW_REENTER_RELIEF);
    TestBorrow(BORROW_STOP_READY);
    TestBorrow(BORROW_STOP_SELECTED);
    TestBorrow(BORROW_HANDBACK);
    TestHostWin95();
    TestHostEarlyWait(0);
    TestHostEarlyWait(1);
    TestWaitModeSwitch(0);
    TestWaitModeSwitch(1);
    TestWaitZero();
    TestHostJoin98(0);
    TestHostJoin98(1);
#ifdef RDCU_IOT_PERF_TEST
    TestPerf();
    TestPerfBoundShutdown();
    TestPerfCriticalShutdown();
    TestPerfStopWriteRetry();
    TestPerfStopWriteLimit();
    TestPerfStopSharedFailureLimit();
    TestPerfStack();
    TestPerfUasStamps();
    TestPerfPreamble();
#endif
    TestStallWaitUnnamed();
    CHECK(HoldLive == 1 && HoldMade == HoldDeleted + 1, "hold: the session's device stands at the run's end");
    CHECK(Allocs == base + KeptAllocs, "the whole run: no memory left but what a drain kept for the run");
    CHECK(LocksHeld == 0 && DpcHead == NULL, "the whole run: no lock held, no DPC queued");
    CHECK(ThreadsMade >= 0 && ThAllGone(), "the whole run: no thread object asked where none was made; every thread ended");
    printf("rdcuclwx: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0 ? 1 : 0;
}
