/*
 * rdcuclwh.c - the WDM host (rdcuclwh.h): the services of
 * src/include/rdcuclsv.h over the kernel, and an instance of a class core
 * bound, run and detached by its class table over the URB adapter
 * (rdcuclaw.h). Design record 0031, sections 5 and 11. A WDM 1.0 file: it
 * imports only what Windows 98 first edition and Second Edition both
 * export (question 617).
 *
 * Each instance (question 616):
 *   - its lock, a spin lock (RDCUCL_TOKEN the IRQL it raised from);
 *   - its executor, a system thread that runs Attach, then Work whenever it
 *     is woken (RdcuClWakeWork) or its time has come, and between two
 *     Works the front end's calls (RdcuClWhCall: a core's upward function
 *     that is not to run beside a work entry, Suspend, Resume; question
 *     775), then Detach, and the reset entries inside RdcuClDevReset of a
 *     Work it runs;
 *   - its deferred thread, a system thread that waits on the instance's
 *     timer, a synchronization timer that RdcuClTimerAt sets, and runs
 *     Deferred; a thread rather than the timer's DPC, so that the detach
 *     waits for its end by an event and nothing of the instance is touched
 *     after (Windows 98 and 2000 have no call that waits for a queued DPC);
 *   - its cancel event, set at the moment the detach begins, which ends
 *     every wait of the instance;
 *   - its events, KEVENTs inside RDCUCL_EVENT's storage; memory from
 *     nonpaged pool, transfer memory contiguous below 4 GB; a millisecond
 *     clock; the log a bounded queue that the executors give
 *     to DbgPrint.
 * A thread's end is waited for on an event the thread sets as its last
 * act, then, on NT with WDM 1.10 or later (2000 and later; NT 3.1 to
 * 4.0 under rdc-winwdm's host), on the thread itself (its object,
 * referenced when it is made; where the reference fails, its handle, kept
 * open until then), so that no code of the driver runs once a stop or a
 * failed start has returned. A thread-object wait can fault
 * on Windows 98 SE and ME, even if WKW120 raises the WDM level.
 * On VMM a pause of 10 ms follows the event instead (record 0031, section
 * 14; question 930, as record 0044's question 894 for the webcam's thread).
 * HostLock guards the host's own state; with the instance's lock held a
 * core may call RdcuClWakeWork and RdcuClTimerAt, so HostLock is taken
 * inside the instance's lock and never the other way round.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <wdm.h>
#include "rdcuclwh.h"
#ifdef RDCU_CLOCK_TICKS
#if defined(_M_IX86)
#define RDCUCL_TICK_LOW() (**(volatile ULONG **)&KeTickCount)
#endif
#include <rdcuclck.h>
#endif
#include "rdcuclwm.h"
#include "rdcuplat.h"
#if defined(RDCU_IOS_INSTRUMENT) || defined(RDCU_IOS_PERF)
#define RDCU_IOTR_ARITHMETIC
#include "rdcuiotr.h"
#include "rdcuclut.h"
#endif
#ifdef RDCU_IOS_PERF
#include "rdcuiprf.h"
#endif
#ifndef RDCU_IOTR
#define RDCUMEM_NO_COPY
#endif
#define RDCUMEM_FILL
#include "rdcumem.h"

#if defined(_WDMDDK_)
/* Calls the kits' wdm.h lacks. The contiguous memory calls: the Windows 2000 DDK declares all three in
   ntddk.h alone (inc/ddk/ntddk.h 12072-12106); WDK 7.1 declares two in
   wdm.h and MmGetPhysicalAddress in ntddk.h alone (9191). Windows 98 first
   edition and Second Edition export all three (scripts/imports). Declared
   here as ntddk.h has them, each where the kit's wdm.h lacks it. */
NTKERNELAPI PHYSICAL_ADDRESS MmGetPhysicalAddress(IN PVOID BaseAddress);
/* The wait on a thread's handle, where its object cannot be referenced:
   exported by both Windows 98 lists, declared by WDK 7.1 in ntifs.h alone
   (18446-18453) and by the Windows 2000 DDK nowhere. */
NTSYSAPI NTSTATUS NTAPI ZwWaitForSingleObject(IN HANDLE Handle, IN BOOLEAN Alertable,
                                              IN PLARGE_INTEGER Timeout);
#if !defined(NTDDI_VERSION)
NTKERNELAPI PVOID MmAllocateContiguousMemory(IN SIZE_T NumberOfBytes,
                                             IN PHYSICAL_ADDRESS HighestAcceptableAddress);
NTKERNELAPI VOID MmFreeContiguousMemory(IN PVOID BaseAddress);
#endif
#endif

#define WH_TAG          0x686C6352UL    /* 'Rclh' */
#define WH_MAGIC        0x48774C43UL

/* An event of the core is a KEVENT in RDCUCL_EVENT's storage, aligned to
   a pointer as the storage is (rdcuclsv.h). */
typedef char WhEventFits[sizeof(KEVENT) <= sizeof(RDCUCL_EVENT) ? 1 : -1];

/* A thread made: its object referenced, or where that fails its handle
   kept, to wait on its end. */
typedef struct WhThreadRef {
    PVOID                   Obj;
    HANDLE                  Handle;
} WH_THREAD;

/* A front end's call (RdcuClWhCall), on its caller's stack until Done is
   set: the executor touches nothing of it after that. */
typedef struct WhCallRec {
    struct WhCallRec       *Next;
    RDCUCL_WH_FN            Fn;
    PVOID                   Context;
    RDCUCL_STATUS           Result;
    KEVENT                  Done;           /* notification: answered */
} WH_CALL;

struct RdcuClHost {
    ULONG                   Magic;
    const RDCUCL_CLASS     *Cls;
    ULONG                  *Values;         /* the settings as the front end read them */
    RDCUCL_DEV             *Dev;
    RDCUCL_INST            *Inst;           /* NULL until Attach has returned RDCUCL_OK */
    ULONG                   Interface;
    RDCUCL_STATUS           AttachResult;
    ULONG                   Refs;           /* owner and bindings, under HostLock */
    BOOLEAN                 LateHandback;
    KSPIN_LOCK              Lock;           /* the instance's (RdcuClLock) */
    KSPIN_LOCK              HostLock;
    KEVENT                  Cancel;         /* notification: the detach has begun */
    KEVENT                  Wake;           /* synchronization: the executor's */
    KEVENT                  Started;        /* notification: Attach has answered */
    KEVENT                  Exited;         /* notification: the executor's end */
    KEVENT                  DefExited;      /* notification: the deferred thread's end */
    KEVENT                  DefIdle;        /* notification: a Deferred admitted has returned */
    KTIMER                  Timer;          /* synchronization: the deferred run asked */
    WH_THREAD               Work;           /* the executor */
    WH_THREAD               Def;            /* the deferred thread */
    WH_CALL                *CallHead;       /* the calls waiting for the executor, in order (HostLock) */
    WH_CALL                *CallTail;
    BOOLEAN                 Running;        /* started and not yet stopped */
    BOOLEAN                 Detaching;      /* the detach has begun */
    BOOLEAN                 Stopping;       /* a stop asked: no Deferred admitted */
    BOOLEAN                 InDeferred;     /* a Deferred admitted and not yet returned */
    BOOLEAN                 Attached;       /* Attach returned RDCUCL_OK: runs may be made */
    BOOLEAN                 DefThread;      /* the deferred thread was started */
    BOOLEAN                 WorkWanted;
    BOOLEAN                 WorkTimed;
    BOOLEAN                 TimerPending;
    volatile BOOLEAN        StallWaits;      /* VMM can lose its timer during removal */
    BOOLEAN                 InlineRetire;
    BOOLEAN                 JoinThread;     /* NT with WDM 1.10: also wait on the thread */
    UCHAR                   Reserved[2];
    ULONG                   WorkDue;
    ULONG                   TimerDue;
};

/* ------------------------------------------------------------------ */
/* Memory                                                             */
/* ------------------------------------------------------------------ */

PVOID RdcuClWhAllocPrefix(ULONG size, ULONG clear)
{
    PVOID p;

    if (size == 0 || clear > size) {
        return NULL;
    }
    p = ExAllocatePoolWithTag(NonPagedPool, size, WH_TAG);
    if (p != NULL) {
        RdcuMemFill(p, 0, clear);
    }
    return p;
}

PVOID RdcuClMemAlloc(ULONG size)
{
    return RdcuClWhAllocPrefix(size, size);
}

void RdcuClMemFree(PVOID p)
{
    if (p != NULL) {
        ExFreePool(p);
    }
}

/* rdcuclsv.h's transfer memory: contiguous, below 4 GB, page aligned
   (so any alignment up to a page), zeroed, its device address the
   physical address of its start. */
PVOID RdcuClDmaAlloc(RDCUCL_HOST *host, ULONG size, ULONG align, ULONG *devaddr)
{
    PHYSICAL_ADDRESS highest;
    PHYSICAL_ADDRESS at;
    PVOID p;

    (void)host;
    if (devaddr != NULL) {
        *devaddr = 0;
    }
    if (devaddr == NULL || size == 0 || size > 0x7FFFFFFFUL || align == 0 ||
        (align & (align - 1)) != 0 || align > PAGE_SIZE) {
        return NULL;
    }
    highest.QuadPart = 0xFFFFFFFF;
    p = MmAllocateContiguousMemory(size, highest);
    if (p == NULL) {
        return NULL;
    }
    RdcuMemFill(p, 0, size);
    at = MmGetPhysicalAddress(p);
    *devaddr = at.LowPart;
    return p;
}

void RdcuClDmaFree(RDCUCL_HOST *host, PVOID p, ULONG size)
{
    (void)host;
    (void)size;
    if (p != NULL) {
        MmFreeContiguousMemory(p);
    }
}

/* ------------------------------------------------------------------ */
/* The lock, the clock                                                */
/* ------------------------------------------------------------------ */

RDCUCL_TOKEN RdcuClLock(RDCUCL_HOST *host)
{
    KIRQL irql;

    KeAcquireSpinLock(&host->Lock, &irql);
    return (RDCUCL_TOKEN)(ULONG_PTR)irql;
}

void RdcuClUnlock(RDCUCL_HOST *host, RDCUCL_TOKEN token)
{
    KeReleaseSpinLock(&host->Lock, (KIRQL)(ULONG_PTR)token);
}

/* The interrupt time counts 100 ns from the start, unchanged by the
   clock's setting; its milliseconds wrap at 32 bits as rdcuclsv.h asks. */
ULONG RdcuClClockMs(void)
{
#ifdef RDCU_CLOCK_TICKS
    static ULONG factor;
    ULONG f = factor;
#if defined(_M_IX86)
    static volatile RDCUCL_TICK_STATE tickState;
    ULONG low, high;
#ifndef URBWDM_WDM_H
    ULONG flags;
#endif
#else
    LARGE_INTEGER ticks;
    ULONGLONG count;
#endif

    /* Concurrent first callers can publish the same time increment. */
    if (f == 0) {
        f = RdcuClTickFactor(KeQueryTimeIncrement());
        factor = f;
    }
#if defined(_M_IX86)
    /* Read only the low ULONG through KeTickCount's import slot.
       Read fewer than 2^31 ticks apart (about 248 days at 10 ms or
       388 days at 15.625 ms). After a missed wrap the clock holds at the
       last sample until the low word passes it again, up to half a wrap.
       Deadlines and short pacing windows stay pending during the hold
       and timers re-arm without spinning.
       Masking interrupts protects the sample and carry on one processor
       and preserves a caller's clear IF. On multiprocessor x86 NT the
       mask is local. Each carry has one exchange winner, but a reader
       at the wrap instant can see the new low word before the high word
       advances. A clock value can then be off by 2^32 ticks, about 31
       days in 32-bit milliseconds at 15.625 ms. */
#ifndef URBWDM_WDM_H
    _asm {
        pushfd
        pop eax
        cli
        mov flags, eax
    }
#endif
    high = RdcuClTickHigh(&tickState, &low);
#ifndef URBWDM_WDM_H
    _asm {
        push flags
        popfd
    }
#endif
    return RdcuClTickMs(low, high, f);
#else
    KeQueryTickCount(&ticks);
    count = (ULONGLONG)ticks.QuadPart;
    return RdcuClTickMs((ULONG)count, (ULONG)(count >> 32), f);
#endif
#else
    return (ULONG)(KeQueryInterruptTime() / 10000);
#endif
}

void RdcuClStall(ULONG us)
{
    KeStallExecutionProcessor(us);
}

/* ------------------------------------------------------------------ */
/* Waiting                                                            */
/* ------------------------------------------------------------------ */

/* A relative due time of ms milliseconds, in the kernel's 100 ns. */
static LARGE_INTEGER WhDue(ULONG ms)
{
    LARGE_INTEGER due;

    due.QuadPart = -(LONGLONG)UInt32x32To64(ms, 10000UL);
    if (due.QuadPart == 0) {
        due.QuadPart = -1;
    }
    return due;
}

ULONG RdcuClSleep(RDCUCL_HOST *host, ULONG ms)
{
    LARGE_INTEGER due = WhDue(ms);

    if (host->Detaching) {
        return RDCUCL_WAIT_CANCELLED;
    }
    if (host->StallWaits) {
        return RdcuClAwStallWait(&host->Cancel, NULL, ms) == STATUS_TIMEOUT ?
            RDCUCL_WAIT_ELAPSED : RDCUCL_WAIT_CANCELLED;
    }
    if (KeWaitForSingleObject(&host->Cancel, Executive, KernelMode, FALSE, &due) == STATUS_TIMEOUT) {
        return RDCUCL_WAIT_ELAPSED;
    }
    return RDCUCL_WAIT_CANCELLED;
}

void RdcuClEventInit(RDCUCL_HOST *host, RDCUCL_EVENT *ev, ULONG kind)
{
    (void)host;
    KeInitializeEvent((PKEVENT)(PVOID)ev,
                      kind == RDCUCL_EVENT_SYNCHRONIZATION ? SynchronizationEvent : NotificationEvent,
                      FALSE);
}

void RdcuClEventSet(RDCUCL_HOST *host, RDCUCL_EVENT *ev)
{
    (void)host;
    (void)KeSetEvent((PKEVENT)(PVOID)ev, IO_NO_INCREMENT, FALSE);
}

void RdcuClEventReset(RDCUCL_HOST *host, RDCUCL_EVENT *ev)
{
    (void)host;
    KeClearEvent((PKEVENT)(PVOID)ev);
}

/* The cancel event first, so that cancelled comes before signalled and a
   synchronization event is not consumed by a wait that answers cancelled
   (rdcuclsv.h); the kernel satisfies the lowest index of WaitAny. */
ULONG RdcuClEventWait(RDCUCL_HOST *host, RDCUCL_EVENT *ev, ULONG ms)
{
    PVOID objs[2];
    LARGE_INTEGER due = WhDue(ms);
    NTSTATUS r;

    if (host->Detaching) {
        return RDCUCL_WAIT_CANCELLED;
    }
    objs[0] = &host->Cancel;
    objs[1] = ev;
    r = host->StallWaits ? RdcuClAwStallWait(objs[0], objs[1], ms) :
        KeWaitForMultipleObjects(2, objs, WaitAny, Executive, KernelMode, FALSE, &due, NULL);
    if (r == STATUS_WAIT_0 + 1) {
        return RDCUCL_WAIT_SIGNALLED;
    }
    if (r == STATUS_TIMEOUT) {
        return RDCUCL_WAIT_TIMED_OUT;
    }
    return RDCUCL_WAIT_CANCELLED;
}

/* ------------------------------------------------------------------ */
/* The entries asked for                                              */
/* ------------------------------------------------------------------ */

void RdcuClWakeWork(RDCUCL_HOST *host)
{
    KIRQL irql;

    KeAcquireSpinLock(&host->HostLock, &irql);
    host->WorkWanted = TRUE;
    KeReleaseSpinLock(&host->HostLock, irql);
    (void)KeSetEvent(&host->Wake, IO_NO_INCREMENT, FALSE);
}

/* HostLock held. RdcuClTimerAt keeps the earliest run. With the tick clock,
   elapsed-time checks can be early or late by one KeQueryTimeIncrement step.
   An early wake rechecks TimerDue and re-arms for the positive remainder,
   so equal clock samples neither lose a run nor spin waiting for a tick. */
static void WhArm(RDCUCL_HOST *host)
{
    LONG left;

    if (!host->Attached || host->Detaching || !host->TimerPending) {
        return;
    }
    left = (LONG)(host->TimerDue - RdcuClClockMs());
    (void)KeSetTimer(&host->Timer, WhDue(left > 0 ? (ULONG)left : 0UL), NULL);
}

/* The earliest run kept: a later ask never delays one due earlier. */
void RdcuClTimerAt(RDCUCL_HOST *host, ULONG ms)
{
    KIRQL irql;
    ULONG now;

    if (ms > RDCUCL_TIMER_MAX) {
        return;
    }
    KeAcquireSpinLock(&host->HostLock, &irql);
    now = RdcuClClockMs();
    if (!host->Detaching &&
        (!host->TimerPending || (LONG)(host->TimerDue - now) > (LONG)ms)) {
        host->TimerDue = now + ms;
        host->TimerPending = TRUE;
        WhArm(host);
    }
    KeReleaseSpinLock(&host->HostLock, irql);
}

/* ------------------------------------------------------------------ */
/* Settings, the log                                                   */
/* ------------------------------------------------------------------ */

RDCUCL_STATUS RdcuClConfigGet(RDCUCL_HOST *host, ULONG setting, ULONG *value)
{
    const RDCUCL_SETTING *s;
    ULONG v;

    if (setting >= host->Cls->SettingCount || value == NULL) {
        return RDCUCL_E_PARAM;
    }
    s = &host->Cls->Settings[setting];
    v = host->Values != NULL ? host->Values[setting] : s->Default;
    if (v < s->Min || v > s->Max) {
        v = s->Default;
    }
    *value = v;
    return RDCUCL_OK;
}

/* A bounded enqueue (rdcuclsv.h): a line copied whole into the ring, or
   dropped and counted; the executors give the ring to DbgPrint in work
   context (WhLogDrain), never inside the call. */
#ifdef RDCUAU_START_TRACE
/* WgLearn can enqueue 128 alternates and 32 rates per direction in one
   executor call. Trace lines take at most 96 bytes each, including LF. */
#define WH_LOG_SIZE     32768UL
#elif defined(RDCU_IOS_PERF)
#define WH_LOG_SIZE     8192UL
#else
#define WH_LOG_SIZE     2048UL
#endif
#define WH_LOG_CHUNK    128UL

static KSPIN_LOCK WhLogLock;    /* zero: the state KeInitializeSpinLock gives */
static char WhLogRing[WH_LOG_SIZE];
static ULONG WhLogHead;
static ULONG WhLogUsed;
static ULONG WhLogDropped;

#if defined(RDCU_IOTR_HOST_TEST)
#define WhLogE9 RdcuTestLogE9
#elif defined(RDCUCL_LOG_E9) && defined(_M_IX86)
/* A test build alone (tests/guests/msprobe, scripts/build-msfe.ps1
   -Probe): each line also written whole to port 0xE9, QEMU's debug
   console, at once and with interrupts off for its length, since Windows
   98 and ME drop DbgPrint when no debugger is there. No port is touched in
   an image built without it. */
static void WhLogE9(const char *text, ULONG n)
{
    ULONG i;
    char c;

    _asm pushfd
    _asm cli
    for (i = 0; i <= n; i++) {
        c = (char)(i < n ? text[i] : '\n');
        _asm {
            mov dx, 0E9h
            mov al, c
            out dx, al
        }
    }
    _asm popfd
}
#endif

/* A test build alone (RDCUCL_LOG_E9): a line at each stage of a stop and
   of the executor's end, at once on port 0xE9, read at a stick's pull (the
   storage probe's U3). */
#if defined(RDCUCL_LOG_E9) && defined(_M_IX86)
static void WhStopLine(const char *what)
{
    ULONG n;

    for (n = 0; what[n] != 0; n++) {
    }
    WhLogE9(what, n);
}
#else
#define WhStopLine(w) ((void)0)
#endif

#if defined(RDCU_IOTR)
static RDCU_IOTICK WhIoHz;
/* Leaf lock. IOS may hold its side lock when it records a sample. */
static KSPIN_LOCK WhIoLock;
static LONG WhIoDepth;
static RDCU_IOT_ACC WhIoPhase[RDCU_IOT_PHASES];
#if defined(RDCU_IOS_PERF) || defined(RDCUCL_LOG_E9)
static volatile LONG WhIoStopNoted;

void RdcuIoTrStopNote(void)
{
    (void)InterlockedExchange((LONG *)&WhIoStopNoted, 1);
}
#endif
#if !defined(RDCU_IOS_PERF) || defined(RDCUCL_LOG_E9)
#define WH_IO_LEGACY_LOG
static RDCU_IOTICK WhIoReportAt, WhIoMax;
static ULONG WhIoTurns, WhIoDepthTurns, WhIoDepthBudget, WhIoChanged;
#endif

#ifdef RDCU_IOS_PERF
static void WhLogDrain(void);
static void WhIoQuiet(void);
#include "rdcuipwd.h"
#endif

#ifdef RDCUCL_LOG_E9
typedef struct {
    RDCU_IOTICK Max;
    ULONG Turns, Items, Done, Budget;
    ULONG PeakItems, PeakDone;
    ULONG Hist[RDCU_IOT_BUCKETS];
} WH_IO_TURN;

static WH_IO_TURN WhIoWindow[RDCU_IOT_TURNS];
static LONG WhIoUrbDone;
static ULONG WhIoAlloc[2][7]; /* six payload classes and failures */
static KTIMER WhIoTimer;
static KDPC WhIoDpc;
static BOOLEAN WhIoStopped = TRUE;
static RDCU_IOTICK WhIoDue;
static ULONG WhIoLateMax;
static const char WhIoKinds[] = "iawdr";

static void WhIoPrintTurns(const WH_IO_TURN *w, int kind)
{
    static const char hex[] = "0123456789abcdef";
    char hist[RDCU_IOT_BUCKETS * 4 + 1];
    char line[96];
    ULONG v, i, j;

    if (w->Turns == 0) {
        return;
    }
    WhLogE9(line, RdcuClUtFormat(line, sizeof(line),
            "iotr %c n=%08lx i=%08lx c=%08lx b=%08lx pi=%08lx pc=%08lx t=%08lx%08lx",
            WhIoKinds[kind], w->Turns, w->Items, w->Done, w->Budget, w->PeakItems, w->PeakDone,
            (ULONG)(w->Max >> 32), (ULONG)w->Max));
    for (i = 0; i < RDCU_IOT_BUCKETS; i++) {
        v = w->Hist[i] > 0xFFFFUL ? 0xFFFFUL : w->Hist[i];
        for (j = 0; j < 4; j++) {
            hist[i * 4 + j] = hex[(v >> (12 - 4 * j)) & 15];
        }
    }
    hist[RDCU_IOT_BUCKETS * 4] = 0;
    WhLogE9(line, RdcuClUtFormat(line, sizeof(line), "iotr h%c %s", WhIoKinds[kind], hist));
}
#endif

#if defined(RDCUMS_IB_UAS) && defined(RDCU_IOS_PERF) && defined(_M_IX86) && !defined(RDCU_IOT_PERF_TEST)
#define WH_IO_TSC

/* PASSIVE_LEVEL at image start, no lock held. Check for CPUID before
   asking for TSC, since a 486 can load the same binary. */
static int WhIoHasTsc(void)
{
    ULONG features;

    __asm {
        push ebx
        pushfd
        pop ecx
        mov eax, ecx
        xor eax, 200000h
        push eax
        popfd
        pushfd
        pop eax
        push ecx
        popfd
        xor eax, ecx
        test eax, 200000h
        jz no_tsc
        xor eax, eax
        _emit 0x0f
        _emit 0xa2
        test eax, eax
        jz no_tsc
        mov eax, 1
        xor ecx, ecx
        _emit 0x0f
        _emit 0xa2
        and edx, 10h
        mov features, edx
        jmp checked
    no_tsc:
        mov features, 0
    checked:
        pop ebx
    }
    return features != 0;
}

/* Any IRQL after the feature check, no lock required. The bus uses the
   same un-serialized instruction for its fine-clock stamps. */
static RDCU_IOTICK WhIoReadTsc(void)
{
    ULONG lo, hi;

    __asm {
        _emit 0x0f
        _emit 0x31
        mov lo, eax
        mov hi, edx
    }
    return ((RDCU_IOTICK)hi << 32) | lo;
}
#endif

/* Any IRQL allowed by the selected clock, no lock required. */
RDCU_IOTICK RdcuIoTrNow(void)
{
    if (WhIoHz == 0) {
        return 0;
    }
#ifdef WH_IO_TSC
    return WhIoReadTsc();
#else
    return (RDCU_IOTICK)KeQueryPerformanceCounter(NULL).QuadPart;
#endif
}

#if defined(WH_IO_TSC) || defined(RDCU_IOT_PERF_TEST)
/* Pure calibration arithmetic. No lock required. */
static RDCU_IOTICK WhIoCalibratedHz(RDCU_IOTICK ticks, RDCU_IOTICK reference,
                                   ULONG referenceHz)
{
    if (reference == 0 || referenceHz == 0 ||
        ticks > (RDCU_IOTICK)-1 / referenceHz) {
        return 0;
    }
    return ticks * referenceHz / reference;
}
#endif

#ifdef WH_IO_TSC
/* PASSIVE_LEVEL, no lock held, before IOS starts accepting requests. */
static RDCU_IOTICK WhIoCalibrate(void)
{
    LARGE_INTEGER frequency, before, after, delay;
    RDCU_IOTICK start, end;

    if (!WhIoHasTsc()) {
        return 0;
    }
    before = KeQueryPerformanceCounter(&frequency);
    if (frequency.QuadPart <= 0 || frequency.QuadPart > 0xFFFFFFFFUL) {
        return 0;
    }
    start = WhIoReadTsc();
    delay.QuadPart = -500000;
    if (!NT_SUCCESS(KeDelayExecutionThread(KernelMode, FALSE, &delay))) {
        return 0;
    }
    end = WhIoReadTsc();
    after = KeQueryPerformanceCounter(NULL);
    if (end <= start || after.QuadPart <= before.QuadPart) {
        return 0;
    }
    return WhIoCalibratedHz(end - start, after.QuadPart - before.QuadPart,
                            (ULONG)frequency.QuadPart);
}
#endif

#ifdef RDCU_IOT_PERF_TEST
/* Pure calibration check entry for the fake kernel. Takes no lock. */
RDCU_IOTICK RdcuIoPerfTestHz(RDCU_IOTICK ticks, RDCU_IOTICK reference,
                            ULONG referenceHz)
{
    return WhIoCalibratedHz(ticks, reference, referenceHz);
}
#endif

#ifdef RDCUCL_LOG_E9
ULONG RdcuIoTrElapsedUs(RDCU_IOTICK start)
{
    RDCU_IOTICK end = RdcuIoTrNow();

    return start != 0 && end >= start ? IoTrUs(end - start, WhIoHz) : 0;
}

void RdcuIoTrAlloc(int side, RDCU_IOTICK start, ULONG payload, ULONG total,
                   int ok, ULONG id, ULONG attempt, ULONG held)
{
    ULONG us = RdcuIoTrElapsedUs(start);
    ULONG bound = 4096, bucket = 0;
    KIRQL irql;
    char line[96];

    if (WhIoHz == 0) {
        return;
    }
    while (bucket < 5 && payload > bound) {
        bucket++;
        bound *= 2;
    }
    KeAcquireSpinLock(&WhIoLock, &irql);
    WhIoAlloc[side][bucket]++;
    WhIoAlloc[side][6] += !ok;
    KeReleaseSpinLock(&WhIoLock, irql);
    if (!ok || us > 2000UL) {
        WhLogE9(line, RdcuClUtFormat(line, sizeof(line),
            "ioalloc %c req=%lx total=%lx ok=%u id=%lx try=%lx held=%lx us=%lu",
            side ? 's' : 'b', payload, total, (unsigned int)(ok != 0), id, attempt, held, us));
    }
}
#endif

LONG RdcuIoTrDepth(void) { return WhIoDepth; }

void RdcuIoTrIop(int change)
{
#ifdef RDCU_IOS_PERF
    if (WhIoHz == 0) {
        return;
    }
#endif
    if (change > 0) {
        (void)InterlockedIncrement(&WhIoDepth);
    } else {
        (void)InterlockedDecrement(&WhIoDepth);
    }
}

void RdcuIoTrSample(ULONG phase, RDCU_IOTICK ticks)
{
    KIRQL irql;

    if (WhIoHz == 0) {
        return;
    }
    KeAcquireSpinLock(&WhIoLock, &irql);
    IoTrAdd(&WhIoPhase[phase], ticks);
#ifdef RDCU_IOS_PERF
    WhPerfCadence.Changed = 1;
#endif
#ifdef WH_IO_LEGACY_LOG
    WhIoChanged = 1;
#endif
    KeReleaseSpinLock(&WhIoLock, irql);
}

void RdcuIoTrSpan(ULONG phase, RDCU_IOTICK start, RDCU_IOTICK end)
{
    if (start != 0 && end >= start) {
        RdcuIoTrSample(phase, end - start);
    }
}

void RdcuIoTrGap(ULONG phase, RDCU_IOTICK start, RDCU_IOTICK end)
{
    if (start != 0 && end >= start &&
        end - start < (RDCU_IOTICK)WhIoHz * RDCU_IOT_GAP_MS / 1000UL) {
        RdcuIoTrSample(phase, end - start);
    }
}

void RdcuIoTrContinue(RDCU_IOTICK start, RDCU_IOTICK end)
{
    if (start != 0 && end >= start) {
        RDCU_IOTICK nominal = ((RDCU_IOTICK)WhIoHz + 999) / 1000UL;
        RDCU_IOTICK elapsed = end - start;

        RdcuIoTrSample(RDCU_IOT_PAUSE, elapsed);
        RdcuIoTrSample(RDCU_IOT_LATE, elapsed > nominal ? elapsed - nominal : 0);
    }
}

void RdcuIoTrTurn(ULONG kind, RDCU_IOTICK start, ULONG items, ULONG done, ULONG budget, int depthOne)
{
#ifdef WH_IO_LEGACY_LOG
    RDCU_IOTICK end, elapsed;
    KIRQL irql;
#ifdef RDCUCL_LOG_E9
    WH_IO_TURN *w;
    ULONG us;
    char line[96];
#else
    (void)items;
    (void)done;
#endif
#endif

#ifdef RDCU_IOS_PERF
    if (kind == RDCU_IOT_WORK && items != 0) {
        RdcuIoPerfEvent(RDCU_IP_WORK);
    } else if (kind == RDCU_IOT_DEFER) {
        RdcuIoPerfEvent(RDCU_IP_DEFER);
    } else if (kind == RDCU_IOT_REPLENISH) {
        RdcuIoPerfEvent(RDCU_IP_REFILL);
    }
#endif
#ifdef WH_IO_LEGACY_LOG
    end = RdcuIoTrNow();
    if (start == 0 || end < start) {
        return;
    }
    elapsed = end - start;
#ifdef RDCUCL_LOG_E9
    us = IoTrUs(elapsed, WhIoHz);
#endif
    KeAcquireSpinLock(&WhIoLock, &irql);
    if (kind == RDCU_IOT_IOS) {
        WhIoTurns++;
        if (depthOne) {
            WhIoDepthTurns++;
            WhIoDepthBudget += budget;
        }
        if (elapsed > WhIoMax) {
            WhIoMax = elapsed;
        }
        WhIoChanged = 1;
    }
#ifdef RDCUCL_LOG_E9
    w = &WhIoWindow[kind];
    w->Turns++;
    w->Items += items;
    w->Done += done;
    w->Budget += budget;
    if (items > w->PeakItems) {
        w->PeakItems = items;
    }
    if (done > w->PeakDone) {
        w->PeakDone = done;
    }
    w->Hist[IoTrBucket(us)]++;
    if (elapsed > w->Max) {
        w->Max = elapsed;
    }
#endif
    KeReleaseSpinLock(&WhIoLock, irql);
#ifdef RDCUCL_LOG_E9
    if (us > 20000UL) {
        WhLogE9(line, RdcuClUtFormat(line, sizeof(line),
                "iotr long %c us=%lu i=%lu c=%lu b=%lu", WhIoKinds[kind], us, items, done, budget));
    }
#endif
#else
    (void)start;
    (void)done;
    (void)budget;
    (void)depthOne;
#endif
}

#ifdef WH_IO_LEGACY_LOG
static void WhIoPhaseLine(const char *line, ULONG len)
{
#ifdef RDCUCL_LOG_E9
    WhLogE9(line, len);
#else
    (void)len;
    (void)RdcuClLogLine(line);
#endif
}

static void WhIoReport(void)
{
    RDCU_IOT_ACC phase[RDCU_IOT_PHASES];
    RDCU_IOTICK now = RdcuIoTrNow();
    RDCU_IOTICK max, hz;
    ULONG turns, depthTurns, depthBudget, us[RDCU_IOT_PHASES], i;
    KIRQL irql;
    char line[96];
#ifdef RDCUCL_LOG_E9
    WH_IO_TURN window[RDCU_IOT_TURNS];
    ULONG late, irps, alloc[2][7];
#endif

    if (now == 0) {
        return;
    }
    KeAcquireSpinLock(&WhIoLock, &irql);
    if (now < WhIoReportAt || now - WhIoReportAt < WhIoHz
#ifndef RDCUCL_LOG_E9
        || !WhIoChanged
#endif
       ) {
        KeReleaseSpinLock(&WhIoLock, irql);
        return;
    }
    WhIoReportAt = now;
    hz = WhIoHz;
    RdcuMemCopy(phase, WhIoPhase, sizeof(phase));
    max = WhIoMax;
    turns = WhIoTurns;
    depthTurns = WhIoDepthTurns;
    depthBudget = WhIoDepthBudget;
    WhIoChanged = 0;
#ifdef RDCUCL_LOG_E9
    RdcuMemCopy(window, WhIoWindow, sizeof(window));
    RdcuMemCopy(alloc, WhIoAlloc, sizeof(alloc));
    RdcuMemFill(WhIoAlloc, 0, sizeof(WhIoAlloc));
    RdcuMemFill(WhIoWindow, 0, sizeof(WhIoWindow));
    late = WhIoLateMax;
    WhIoLateMax = 0;
    irps = (ULONG)InterlockedExchange(&WhIoUrbDone, 0);
#endif
    KeReleaseSpinLock(&WhIoLock, irql);
    for (i = 0; i < RDCU_IOT_PHASES; i++) {
        us[i] = IoTrAverage(&phase[i], hz);
    }
    if (turns != 0 || phase[RDCU_IOT_ENGINE].Count != 0) {
        WhIoPhaseLine(line, RdcuClUtFormat(line, sizeof(line),
            "iotr phase us in=%lu p=%lu x=%lu d=%lu s=%lu cb=%lu",
            us[0], us[1], us[2], us[3], us[4], us[5]));
        WhIoPhaseLine(line, RdcuClUtFormat(line, sizeof(line),
            "iotr ios n=%lu maxus=%lu hz=0x%08lx%08lx d1=%lu b1=%lu",
            turns, IoTrUs(max, hz), (ULONG)(hz >> 32), (ULONG)hz,
            depthTurns, depthBudget));
        WhIoPhaseLine(line, RdcuClUtFormat(line, sizeof(line),
            "iotr wait us g=%lu r=%lu f=%lu p=%lu l=%lu",
            us[6], us[7], us[8], us[9], us[10]));
        WhIoPhaseLine(line, RdcuClUtFormat(line, sizeof(line),
            "iotr samples x=%lu g=%lu r=%lu f=%lu p=%lu",
            (ULONG)phase[2].Count, (ULONG)phase[6].Count, (ULONG)phase[7].Count,
            (ULONG)phase[8].Count, (ULONG)phase[9].Count));
        WhIoPhaseLine(line, RdcuClUtFormat(line, sizeof(line),
            "iotr return us h=%lu d=%lu", us[RDCU_IOT_HANDOFF], us[RDCU_IOT_DELIVERY]));
    }
#ifdef RDCUCL_LOG_E9
    for (i = 0; i < RDCU_IOT_TURNS; i++) {
        WhIoPrintTurns(&window[i], i);
    }
    for (i = 0; i < 2; i++) {
        const ULONG *a = alloc[i];

        WhLogE9(line, RdcuClUtFormat(line, sizeof(line),
            "ioalloc h%c %lu %lu %lu %lu %lu %lu fail=%lu",
            i ? 's' : 'b', a[0], a[1], a[2], a[3], a[4], a[5], a[6]));
    }
    WhLogE9(line, RdcuClUtFormat(line, sizeof(line), "iotr timer lateus=%lu irp=%lu", late, irps));
#endif
}

#endif

#ifdef RDCUCL_LOG_E9
void RdcuIoTrUrb(void)
{
    if (WhIoHz != 0) {
        (void)InterlockedIncrement(&WhIoUrbDone);
    }
}

/* WhIoLock pairs re-arm with cancellation. */
static void WhIoArm(RDCU_IOTICK now)
{
    LARGE_INTEGER due;
    KIRQL irql;

    KeAcquireSpinLock(&WhIoLock, &irql);
    if (!WhIoStopped && !WhIoStopNoted) {
        WhIoDue = now + ((RDCU_IOTICK)WhIoHz + 99) / 100UL;
        due.QuadPart = -100000;
        (void)KeSetTimer(&WhIoTimer, due, &WhIoDpc);
    }
    KeReleaseSpinLock(&WhIoLock, irql);
}

static VOID WhIoHeartbeat(PKDPC dpc, PVOID ctx, PVOID a1, PVOID a2)
{
    RDCU_IOTICK now, max, hz;
    ULONG us, done, turns;
    WH_IO_TURN *ios = &WhIoWindow[RDCU_IOT_IOS], *urb = &WhIoWindow[RDCU_IOT_URB];
    char line[96];
    KIRQL irql;

    (void)dpc;
    (void)ctx;
    (void)a1;
    (void)a2;
    KeAcquireSpinLock(&WhIoLock, &irql);
    if (WhIoStopped || WhIoStopNoted) {
        KeReleaseSpinLock(&WhIoLock, irql);
        return;
    }
    hz = WhIoHz;
    now = RdcuIoTrNow();
    us = now > WhIoDue ? IoTrUs(now - WhIoDue, hz) : 0;
    max = ios->Max > urb->Max ? ios->Max : urb->Max;
    done = ios->Done + urb->Done;
    turns = ios->Turns + urb->Turns;
    if (us > WhIoLateMax) {
        WhIoLateMax = us;
    }
    KeReleaseSpinLock(&WhIoLock, irql);
    if (us > 50000UL) {
        WhLogE9(line, RdcuClUtFormat(line, sizeof(line),
                "iotr late us=%lu maxus=%lu c=%lu n=%lu irp=%lu",
                us, IoTrUs(max, hz), done, turns, (ULONG)WhIoUrbDone));
    }
    WhIoReport();
    WhIoArm(RdcuIoTrNow());
}
#endif

/* Activated on the NTKERN IOS side before it publishes any disk. HAL's
   frequency avoids a calibration wait or assuming an invariant TSC. */
void RdcuIoTrStart(void)
{
#ifndef WH_IO_TSC
    LARGE_INTEGER hz;
#endif
#ifdef WH_IO_LEGACY_LOG
    RDCU_IOTICK now;
#endif
#ifdef RDCU_IOS_PERF
    static const ULONG limitUs[] = { 250, 500, 1000, 2000, 5000 };
    ULONG i;
#ifdef IP_UAS_STAMPS
    RDCU_IOTICK first, last;
#endif
#endif

#if defined(RDCU_IOS_PERF) || defined(RDCUCL_LOG_E9)
    WhIoStopNoted = 0;
#endif
    KeInitializeSpinLock(&WhIoLock);
#ifdef RDCU_IOS_PERF
    /* This is the image boundary, with no IOS requests or executors live. */
    WhIoHz = 0;
    WhIoDepth = 0;
    WhPerfCountEvents = WhPerfActive = FALSE;
    WhPerfStopping = WhPerfWriting = WhPerfFlushing = FALSE;
    WhPerfSettle = FALSE;
    WhPerfStopFailures = 0;
    WhPerfHosts = 0;
    RdcuMemFill(&WhPerfCadence, 0, sizeof(WhPerfCadence));
    RdcuMemFill(WhPerf.StackMax, 0, sizeof(WhPerf.StackMax));
    RdcuMemFill(WhPerf.StackSamples, 0, sizeof(WhPerf.StackSamples));
    KeInitializeEvent(&WhPerfIdle, NotificationEvent, TRUE);
    KeInitializeEvent(&WhPerfWake, SynchronizationEvent, FALSE);
    if (KeGetCurrentIrql() != PASSIVE_LEVEL || !WhPerfReadSwitch()) {
        return;
    }
#endif
#ifdef WH_IO_TSC
    WhIoHz = WhIoCalibrate();
    if (WhIoHz == 0) {
        return;
    }
    WhPerf.Tsc = 1;
#else
#ifdef WH_IO_LEGACY_LOG
    now = (RDCU_IOTICK)KeQueryPerformanceCounter(&hz).QuadPart;
#else
    (void)KeQueryPerformanceCounter(&hz);
#endif
    if (hz.QuadPart <= 0 || hz.QuadPart > 0xFFFFFFFFUL) {
        return;
    }
    WhIoHz = (ULONG)hz.QuadPart;
#endif
#ifdef IP_UAS_STAMPS
    last = first = RdcuIoTrNow();
    for (i = 0; i < 128; i++) {
        last = RdcuIoTrNow();
    }
    WhPerf.StampCost = last >= first ? (last - first) / 128 : 0;
#endif
#ifdef WH_IO_LEGACY_LOG
#ifdef WH_IO_TSC
    now = RdcuIoTrNow();
#endif
    WhIoReportAt = now;
#endif
#ifdef RDCU_IOS_PERF
    for (i = 0; i < 5; i++) {
        WhPerfLimits[i] = ((RDCU_IOTICK)WhIoHz * limitUs[i] + 999999UL) / 1000000UL;
    }
    WhPerfCadence.LastWrite = RdcuClClockMs();
    WhPerfCountEvents = WhPerfActive = TRUE;
#endif
#ifdef RDCUCL_LOG_E9
    KeInitializeTimerEx(&WhIoTimer, NotificationTimer);
    KeInitializeDpc(&WhIoDpc, WhIoHeartbeat, NULL);
    WhIoStopped = FALSE;
    WhIoArm(now);
#endif
}

static void WhIoQuiet(void)
{
#ifdef RDCUCL_LOG_E9
    KIRQL irql;

#ifdef RDCU_IOS_PERF
    if (!WhPerfActive) {
        return;
    }
#endif
    KeAcquireSpinLock(&WhIoLock, &irql);
    if (!WhIoStopped) {
        WhIoStopped = TRUE;
        (void)KeCancelTimer(&WhIoTimer);
        /* Only NTKERN starts this timer. On its single processor the
           lock's raised IRQL also keeps a queued DPC from running here. */
        (void)KeRemoveQueueDpc(&WhIoDpc);
    }
    KeReleaseSpinLock(&WhIoLock, irql);
#endif
}

void RdcuIoTrStop(void)
{
#ifdef RDCU_IOS_PERF
    RdcuIoPerfStopRequest();
    if (WhPerfActive && KeGetCurrentIrql() == PASSIVE_LEVEL) {
        (void)KeWaitForSingleObject(&WhPerfIdle, Executive, KernelMode, FALSE, NULL);
        WhLogDrain();
    }
    WhPerfCountEvents = WhPerfActive = FALSE;
    WhIoHz = 0;
#else
    WhIoQuiet();
#endif
}
#endif

#ifdef RDCU_IOT_PERF_TEST
void RdcuIoPerfTestReport(void)
{
    WhLogDrain();
}

int RdcuIoPerfTestHost(int entering)
{
    return WhPerfHost(entering);
}
#endif

BOOLEAN RdcuClLogLine(const char *text)
{
    KIRQL irql;
    ULONG n;
    ULONG i;
    BOOLEAN kept = FALSE;

    if (text == NULL) {
        return FALSE;
    }
    for (n = 0; n < WH_LOG_SIZE && text[n] != 0; n++) {
    }
#if defined(RDCUCL_LOG_E9) && defined(_M_IX86)
    WhLogE9(text, n);
#endif
    KeAcquireSpinLock(&WhLogLock, &irql);
    if (n < WH_LOG_SIZE - WhLogUsed) {
        for (i = 0; i <= n; i++) {
            WhLogRing[(WhLogHead + WhLogUsed) % WH_LOG_SIZE] = (char)(i < n ? text[i] : '\n');
            WhLogUsed++;
        }
        kept = TRUE;
    } else {
        WhLogDropped++;
    }
    KeReleaseSpinLock(&WhLogLock, irql);
    return kept;
}

#if defined(RDCUMD_START_TRACE) || defined(RDCUAU_START_TRACE)
void RdcuClStartTrace(const char *stage, ULONG a, ULONG b, ULONG c, ULONG d)
{
#ifdef RDCUAU_START_TRACE
#define WH_TRACE_PREFIX "rdcuaud: "
#else
#define WH_TRACE_PREFIX "rdcumidi: "
#endif
    char line[96] = WH_TRACE_PREFIX;
    char *p = line + sizeof(WH_TRACE_PREFIX) - 1;
#undef WH_TRACE_PREFIX
    ULONG values[4];
    ULONG i;
    int shift;

    values[0] = a;
    values[1] = b;
    values[2] = c;
    values[3] = d;
    while (*stage != 0 && p < line + sizeof(line) - 37) {
        *p++ = *stage++;
    }
    for (i = 0; i < 4; i++) {
        *p++ = ' ';
        for (shift = 28; shift >= 0; shift -= 4) {
            *p++ = "0123456789abcdef"[(values[i] >> shift) & 15];
        }
    }
    *p = 0;
    (void)RdcuClLogLine(line);
}
#endif

/* What the ring holds, to DbgPrint, a chunk at a time with no lock held;
   at most one ring's worth a call. Context: work. */
static void WhLogDrain(void)
{
    char chunk[WH_LOG_CHUNK + 1];
    ULONG left = WH_LOG_SIZE;
    ULONG n;
    ULONG dropped;
    KIRQL irql;

#if defined(RDCU_IOS_PERF)
    WhPerfReport();
#elif defined(RDCU_IOTR) && !defined(RDCUCL_LOG_E9)
    WhIoReport();
#endif
    for (;;) {
        dropped = 0;
        KeAcquireSpinLock(&WhLogLock, &irql);
        for (n = 0; n < WH_LOG_CHUNK && WhLogUsed != 0; n++) {
            chunk[n] = WhLogRing[WhLogHead];
            WhLogHead = (WhLogHead + 1) % WH_LOG_SIZE;
            WhLogUsed--;
        }
        if (WhLogUsed == 0) {
            dropped = WhLogDropped;
            WhLogDropped = 0;
        }
        KeReleaseSpinLock(&WhLogLock, irql);
        if (n != 0) {
            chunk[n] = 0;
            (void)DbgPrint("%s", chunk);
        }
        if (dropped != 0) {
            (void)DbgPrint("rdcuclwh: %lu lines dropped\n", dropped);
        }
        if (n < WH_LOG_CHUNK || left <= WH_LOG_CHUNK) {
            return;
        }
        left -= WH_LOG_CHUNK;
    }
}

/* ------------------------------------------------------------------ */
/* The reset entries, for the adapter                                  */
/* ------------------------------------------------------------------ */

static void WhResetBegin(PVOID ctx)
{
    RDCUCL_HOST *host = (RDCUCL_HOST *)ctx;

    if (host->Cls->ResetBegin != NULL) {
        host->Cls->ResetBegin(host->Inst);
    }
}

static RDCUCL_STATUS WhResetRestore(PVOID ctx)
{
    RDCUCL_HOST *host = (RDCUCL_HOST *)ctx;

    return host->Cls->ResetRestore != NULL ? host->Cls->ResetRestore(host->Inst) : RDCUCL_OK;
}

static void WhResetEnd(PVOID ctx, RDCUCL_STATUS result)
{
    RDCUCL_HOST *host = (RDCUCL_HOST *)ctx;

    if (host->Cls->ResetEnd != NULL) {
        host->Cls->ResetEnd(host->Inst, result);
    }
}

static const RDCUCL_AW_RESET_OPS WhResetOps = { WhResetBegin, WhResetRestore, WhResetEnd };

/* ------------------------------------------------------------------ */
/* The threads                                                        */
/* ------------------------------------------------------------------ */

/* The deferred thread: one run of Deferred each time the timer fires and
   a run is due, none once the detach has begun. Its end is signalled last
   and nothing of the host is touched after it. */
static VOID WhDeferredThread(PVOID ctx)
{
    RDCUCL_HOST *host = (RDCUCL_HOST *)ctx;
    PVOID objs[2];
    KIRQL irql;
    BOOLEAN run;
    NTSTATUS r;

    objs[0] = &host->Cancel;
    objs[1] = &host->Timer;
    for (;;) {
        r = KeWaitForMultipleObjects(2, objs, WaitAny, Executive, KernelMode, FALSE, NULL, NULL);
        if (r != STATUS_WAIT_0 + 1) {
            break;
        }
        /* admitted under the lock, never once a stop is asked: the stop
           waits for one admitted before it, then begins the detach */
        KeAcquireSpinLock(&host->HostLock, &irql);
        run = (BOOLEAN)(!host->Detaching && !host->Stopping && host->TimerPending &&
                        (LONG)(RdcuClClockMs() - host->TimerDue) >= 0);
        if (run) {
            host->TimerPending = FALSE;
            host->InDeferred = TRUE;
        } else {
            /* early by the tick, or a later ask moved it: set again */
            WhArm(host);
        }
        KeReleaseSpinLock(&host->HostLock, irql);
        if (run) {
#if defined(RDCU_IOTR) && (defined(RDCUCL_LOG_E9) || defined(RDCU_IOS_PERF))
            RDCU_IOTICK start = RdcuIoTrNow();
#endif
            if (host->Cls->Deferred != NULL) {
                host->Cls->Deferred(host->Inst);
            }
            KeAcquireSpinLock(&host->HostLock, &irql);
            host->InDeferred = FALSE;
            (void)KeSetEvent(&host->DefIdle, IO_NO_INCREMENT, FALSE);
            KeReleaseSpinLock(&host->HostLock, irql);
#if defined(RDCU_IOTR) && (defined(RDCUCL_LOG_E9) || defined(RDCU_IOS_PERF))
            RdcuIoTrTurn(RDCU_IOT_DEFER, start, 1, 0, 0, 0);
#endif
        }
    }
    (void)KeSetEvent(&host->DefExited, IO_NO_INCREMENT, FALSE);
    (void)PsTerminateSystemThread(STATUS_SUCCESS);
}

/* A thread made, its object referenced so that its end can be waited
   for; where the reference fails, its handle kept open for that wait
   instead. Context: the system process (rdcuclwh.h, RdcuClWhStart). */
static BOOLEAN WhThread(RDCUCL_HOST *host, PKSTART_ROUTINE routine, WH_THREAD *t)
{
    HANDLE h;

    t->Obj = NULL;
    t->Handle = NULL;
    if (!NT_SUCCESS(PsCreateSystemThread(&h, THREAD_ALL_ACCESS, NULL, NULL, NULL, routine, host))) {
        return FALSE;
    }
    if (NT_SUCCESS(ObReferenceObjectByHandle(h, THREAD_ALL_ACCESS, NULL, KernelMode, &t->Obj, NULL))) {
        (void)ZwClose(h);
    } else {
        t->Obj = NULL;
        t->Handle = h;
    }
    return TRUE;
}

/* Waits for a thread's end, then lets its object or handle go: the event
   the thread sets as its last act first; then, on NT with WDM 1.10 or later,
   the thread itself, so that it has left the driver's code; elsewhere a
   pause of 10 ms in its place, for the few instructions the thread runs
   after its event (question 930: 98 SE never ended the wait on the
   thread's object, docs/testing/storage-probe-98-me.md, reading 13); a
   pause does not show that the thread has left the image, which the
   adapter's bind has held for the session before the thread was made
   (rdcuclaw.h).
   Context: work, in the system process when a handle is kept. */
static void WhJoin(RDCUCL_HOST *host, WH_THREAD *t, PKEVENT ended)
{
    LARGE_INTEGER pause;

    if (t->Obj == NULL && t->Handle == NULL) {
        return;
    }
    (void)KeWaitForSingleObject(ended, Executive, KernelMode, FALSE, NULL);
    if (host->JoinThread) {
        if (t->Obj != NULL) {
            (void)KeWaitForSingleObject(t->Obj, Executive, KernelMode, FALSE, NULL);
        } else {
            (void)ZwWaitForSingleObject(t->Handle, FALSE, NULL);
        }
    } else if (host->StallWaits) {
        ULONG i;

        for (i = 0; i < 1000; ++i) {
            KeStallExecutionProcessor(10);
        }
    } else {
        pause.QuadPart = -100000;   /* 10 ms, relative, in 100 ns */
        (void)KeDelayExecutionThread(KernelMode, FALSE, &pause);
    }
    if (t->Obj != NULL) {
        ObDereferenceObject(t->Obj);
        t->Obj = NULL;
    } else {
        (void)ZwClose(t->Handle);
        t->Handle = NULL;
    }
}

/* The interface Attach is given: the front end's number, or for
   RDCUCL_WH_IF_MATCH the first of the bound set that the class table
   matches (rdcuclwm.h). Context: the executor, before Attach. */
static RDCUCL_STATUS WhInterface(RDCUCL_HOST *host, ULONG *ifn)
{
    RDCUCL_DEV_INFO info;
    RDCUCL_STATUS s;

    if (host->Interface != RDCUCL_WH_IF_MATCH) {
        *ifn = host->Interface;
        return RDCUCL_OK;
    }
    s = RdcuClDevInfo(host->Dev, &info);
    if (s != RDCUCL_OK) {
        return s;
    }
    return RdcuClWmMatch(host->Cls, &info, ifn);
}

/* A call answered: its result first, its event last, nothing of it
   touched after (it is on its caller's stack). */
static void WhAnswer(WH_CALL *c, RDCUCL_STATUS result)
{
    c->Result = result;
    (void)KeSetEvent(&c->Done, IO_NO_INCREMENT, FALSE);
}

/* The executor: Attach; then the front end's calls and Work, a call
   before the next Work, whenever one is asked or Work is wanted or due,
   until the detach begins; then every call still waiting answered
   cancelled; then, once the deferred thread has ended, Detach; the
   function unbound. Its end is signalled last. */
static VOID WhWorkThread(PVOID ctx)
{
    RDCUCL_HOST *host = (RDCUCL_HOST *)ctx;
    RDCUCL_INST *inst = NULL;
#ifdef RDCU_IOS_PERF
    PVOID objs[3];
#else
    PVOID objs[2];
#endif
    ULONG waitCount = 2;
    LARGE_INTEGER due;
    KIRQL irql;
    RDCUCL_STATUS s;
    WH_CALL *call;
    WH_CALL *next;
    BOOLEAN wanted;
    BOOLEAN timed;
    LONG left;
    ULONG when;
    ULONG r;
    ULONG ifn = 0;
#if defined(RDCU_IOTR) && (defined(RDCUCL_LOG_E9) || defined(RDCU_IOS_PERF))
    RDCU_IOTICK start;
#endif

    s = WhInterface(host, &ifn);
    RdcuClStartTrace("match status interface", s, ifn, 0, 0);
    if (s == RDCUCL_OK) {
        s = host->Cls->Attach(host, host->Dev, ifn, &inst);
        RdcuClStartTrace("attach status interface", s, ifn, 0, 0);
    }
    if (s == RDCUCL_OK) {
        /* the reset entries only now: before it there is no instance; none
           with no function bound (design record 0047, section 6) */
        if (host->Dev != NULL) {
            s = RdcuClAwSetReset(host->Dev, &WhResetOps, host);
        }
        if (s == RDCUCL_OK) {
            host->Inst = inst;
            if (!WhThread(host, WhDeferredThread, &host->Def)) {
                s = RDCUCL_E_NOMEM;
            } else {
                host->DefThread = TRUE;
            }
        }
        if (s != RDCUCL_OK) {
            /* the detach begun as at a stop, then Detach */
            KeAcquireSpinLock(&host->HostLock, &irql);
            host->Detaching = TRUE;
            host->TimerPending = FALSE;
            KeReleaseSpinLock(&host->HostLock, irql);
            (void)KeSetEvent(&host->Cancel, IO_NO_INCREMENT, FALSE);
            host->Cls->Detach(inst);
            host->Inst = NULL;
        }
    }
    if (s == RDCUCL_OK) {
        /* runs asked inside Attach are made only now (rdcuclen.h) */
#ifdef RDCU_IOS_PERF
        (void)WhPerfHost(1);
#endif
        KeAcquireSpinLock(&host->HostLock, &irql);
        host->Attached = TRUE;
        host->WorkWanted = TRUE;
        WhArm(host);
        KeReleaseSpinLock(&host->HostLock, irql);
    }
    RdcuClStartTrace("executor start status", s, 0, 0, 0);
    host->AttachResult = s;
    (void)KeSetEvent(&host->Started, IO_NO_INCREMENT, FALSE);

    objs[0] = &host->Cancel;
    objs[1] = &host->Wake;
#ifdef RDCU_IOS_PERF
    if (WhPerfActive) {
        objs[waitCount++] = &WhPerfWake;
    }
#endif
    while (s == RDCUCL_OK) {
#if defined(RDCU_IOTR) && (defined(RDCUCL_LOG_E9) || defined(RDCU_IOS_PERF))
        start = RdcuIoTrNow();
#endif
        /* the log's lines given at every turn, a Work's included, and an
           idle wait never longer than 100 ms; a line may wait longer while
           a Work runs or waits */
        WhLogDrain();
        KeAcquireSpinLock(&host->HostLock, &irql);
        if (host->Detaching) {
            KeReleaseSpinLock(&host->HostLock, irql);
            break;
        }
        /* a front end's call, between two work entries: one at a time,
           in order, before the next Work */
        call = host->CallHead;
        if (call != NULL) {
            host->CallHead = call->Next;
            if (host->CallHead == NULL) {
                host->CallTail = NULL;
            }
            KeReleaseSpinLock(&host->HostLock, irql);
            call->Fn(host->Inst, call->Context);
            WhAnswer(call, RDCUCL_OK);
#if defined(RDCU_IOTR) && (defined(RDCUCL_LOG_E9) || defined(RDCU_IOS_PERF))
            RdcuIoTrTurn(RDCU_IOT_WORK, start, 1, 0, 0, 0);
#endif
            continue;
        }
        /* the wake taken before Work runs, so one asked while it runs
           brings the next call forward */
        wanted = host->WorkWanted;
        timed = host->WorkTimed;
        left = timed ? (LONG)(host->WorkDue - RdcuClClockMs()) : 0;
        if (wanted || (timed && left <= 0)) {
            host->WorkWanted = FALSE;
            host->WorkTimed = FALSE;
        }
        KeReleaseSpinLock(&host->HostLock, irql);
        if (wanted || (timed && left <= 0)) {
            when = RdcuClClockMs();
            r = host->Cls->Work(host->Inst, &when);
            if (r != RDCUCL_WORK_IDLE) {
                KeAcquireSpinLock(&host->HostLock, &irql);
                host->WorkDue = when;
                host->WorkTimed = TRUE;
                KeReleaseSpinLock(&host->HostLock, irql);
            }
#if defined(RDCU_IOTR) && (defined(RDCUCL_LOG_E9) || defined(RDCU_IOS_PERF))
            RdcuIoTrTurn(RDCU_IOT_WORK, start, 1, 0, 0, 0);
#endif
            continue;
        }
        if (!timed || left > 100) {
            left = 100;
        }
        due = WhDue((ULONG)left);
#if defined(RDCU_IOTR) && defined(RDCUCL_LOG_E9)
        RdcuIoTrTurn(RDCU_IOT_WORK, start, 0, 0, 0, 0);
#endif
        (void)KeWaitForMultipleObjects(waitCount, objs, WaitAny, Executive, KernelMode, FALSE, &due, NULL);
    }
    WhStopLine("msprobe: whwork loop left");
    /* the detach has begun, so no call is queued from here (RdcuClWhCall
       looks under the same lock): those waiting are answered before
       Detach, none of them run */
    KeAcquireSpinLock(&host->HostLock, &irql);
    call = host->CallHead;
    host->CallHead = NULL;
    host->CallTail = NULL;
    KeReleaseSpinLock(&host->HostLock, irql);
    while (call != NULL) {
        next = call->Next;
        WhAnswer(call, RDCUCL_E_CANCELLED);
        call = next;
    }
    if (host->DefThread) {
        /* the deferred thread ended before Detach is entered */
        WhJoin(host, &host->Def, &host->DefExited);
        WhStopLine("msprobe: whwork deferred joined");
    }
    if (host->Inst != NULL) {
        WhStopLine("msprobe: whwork detach");
        host->Cls->Detach(host->Inst);
        host->Inst = NULL;
        WhStopLine("msprobe: whwork detached");
    }
    if (host->Dev != NULL) {
        RdcuClAwUnbind(host->Dev);
    }
    host->Dev = NULL;
#ifdef RDCU_IOS_PERF
    if (s == RDCUCL_OK && WhPerfHost(0)) {
        (void)KeWaitForSingleObject(&WhPerfIdle, Executive, KernelMode, FALSE, NULL);
    }
#endif
    WhLogDrain();
    (void)KeSetEvent(&host->Exited, IO_NO_INCREMENT, FALSE);
    (void)PsTerminateSystemThread(STATUS_SUCCESS);
}

/* ------------------------------------------------------------------ */
/* For the front end                                                   */
/* ------------------------------------------------------------------ */

RDCUCL_STATUS RdcuClWhCreate(const RDCUCL_CLASS *cls, const ULONG *values, RDCUCL_HOST **out)
{
    RDCUCL_HOST *host;
    ULONG i;

    if (out == NULL) {
        return RDCUCL_E_PARAM;
    }
    *out = NULL;
    if (cls == NULL || cls->Version != RDCUCL_CONTRACT_VERSION || cls->Attach == NULL ||
        cls->Detach == NULL || cls->Work == NULL ||
        (cls->SettingCount != 0 && cls->Settings == NULL) ||
        (cls->ResetRestore != NULL && cls->ResetEnd == NULL)) {
        return RDCUCL_E_PARAM;
    }
    host = (RDCUCL_HOST *)RdcuClMemAlloc(sizeof(*host));
    if (host == NULL) {
        return RDCUCL_E_NOMEM;
    }
    if (values != NULL && cls->SettingCount != 0) {
        host->Values = (ULONG *)RdcuClMemAlloc(cls->SettingCount * (ULONG)sizeof(ULONG));
        if (host->Values == NULL) {
            RdcuClMemFree(host);
            return RDCUCL_E_NOMEM;
        }
        for (i = 0; i < cls->SettingCount; i++) {
            host->Values[i] = values[i];
        }
    }
    host->Magic = WH_MAGIC;
    host->Refs = 1;
    host->Cls = cls;
    KeInitializeSpinLock(&host->Lock);
    KeInitializeSpinLock(&host->HostLock);
    KeInitializeEvent(&host->Cancel, NotificationEvent, FALSE);
    KeInitializeEvent(&host->Wake, SynchronizationEvent, FALSE);
    KeInitializeEvent(&host->Started, NotificationEvent, FALSE);
    KeInitializeEvent(&host->Exited, NotificationEvent, FALSE);
    KeInitializeEvent(&host->DefExited, NotificationEvent, FALSE);
    KeInitializeEvent(&host->DefIdle, NotificationEvent, FALSE);
    KeInitializeTimerEx(&host->Timer, SynchronizationTimer);
    *out = host;
    return RDCUCL_OK;
}

/* Every flag of a run cleared, so that a host stopped, or whose start
   failed, may be started again. */
static void WhReset(RDCUCL_HOST *host)
{
    KIRQL irql;

    /* under HostLock, as RdcuClWhCall reads them: a caller sees the run
       ended (not attached) or still detaching, never a mix */
    KeAcquireSpinLock(&host->HostLock, &irql);
    host->Detaching = FALSE;
    host->Attached = FALSE;
    KeReleaseSpinLock(&host->HostLock, irql);
    host->Running = FALSE;
    host->Stopping = FALSE;
    host->InDeferred = FALSE;
    host->DefThread = FALSE;
    host->WorkWanted = FALSE;
    host->WorkTimed = FALSE;
    host->TimerPending = FALSE;
    host->Inst = NULL;
    host->Dev = NULL;
    host->CallHead = NULL;
    host->CallTail = NULL;
    KeClearEvent(&host->Cancel);
    KeClearEvent(&host->Wake);
    KeClearEvent(&host->Started);
    KeClearEvent(&host->Exited);
    KeClearEvent(&host->DefExited);
    KeClearEvent(&host->DefIdle);
    (void)KeCancelTimer(&host->Timer);
}

RDCUCL_STATUS RdcuClWhStart(RDCUCL_HOST *host, struct _DEVICE_OBJECT *lower,
                            const ULONG *mask, ULONG interface_number)
{
    return RdcuClWhStartSized(host, lower, mask, interface_number, NULL, NULL);
}

void RdcuClWhUseStallWaits(RDCUCL_HOST *host)
{
    if (host->Dev != NULL) RdcuClAwUseStallWaits(host->Dev);
    host->StallWaits = TRUE;
}

void RdcuClWhUseInlineRetire(RDCUCL_HOST *host)
{
    host->InlineRetire = TRUE;
    if (host->Dev != NULL) RdcuClAwUseInlineRetire(host->Dev);
}

void RdcuClWhEnableHandback(RDCUCL_HOST *host)
{
    host->LateHandback = TRUE;
}

static void WhPut(PVOID context)
{
    RDCUCL_HOST *host = (RDCUCL_HOST *)context;
    KIRQL irql;
    BOOLEAN freeIt;

    KeAcquireSpinLock(&host->HostLock, &irql);
    freeIt = (BOOLEAN)(--host->Refs == 0);
    KeReleaseSpinLock(&host->HostLock, irql);
    if (freeIt) {
        host->Magic = 0;
        RdcuClMemFree(host->Values);
        RdcuClMemFree(host);
    }
}

RDCUCL_STATUS RdcuClWhStartSized(RDCUCL_HOST *host, struct _DEVICE_OBJECT *lower,
                                 const ULONG *mask, ULONG interface_number,
                                 RDCUCL_AW_SIZE size, PVOID context)
{
    RDCUCL_STATUS s;
    KIRQL irql;

    if (host == NULL || host->Magic != WH_MAGIC) {
        return RDCUCL_E_PARAM;
    }
    if (host->Running) {
        return RDCUCL_E_BUSY;
    }
    WhReset(host);
    host->Interface = interface_number;
    /* asked here, at PASSIVE_LEVEL, for every join of the run (question
       930): 2000 and later, and NT under rdc-winwdm's host, answer 1.10;
       98 and ME answer 1.00 alone (record 0013, section 7.1) */
    host->JoinThread = (BOOLEAN)(RdcuPlatIsNt() && IoIsWdmVersionAvailable(1, 0x10));
    if (lower == NULL) {
        /* an instance over no function of its own (design record 0047,
           section 6): no interface to match */
        if (interface_number == RDCUCL_WH_IF_MATCH) {
            return RDCUCL_E_PARAM;
        }
        host->Dev = NULL;
    } else {
        /* the bind holds the image for the session before its first
           request, so before any thread is made (rdcuclaw.h; question
           930, maintainers: "hold images") */
        s = RdcuClAwBindSized(lower, mask, size, context, &host->Dev);
        RdcuClStartTrace("bind status", s, 0, 0, 0);
        if (s != RDCUCL_OK) {
            host->Dev = NULL;
            return s;
        }
        if (host->StallWaits) RdcuClAwUseStallWaits(host->Dev);
        if (host->InlineRetire) RdcuClAwUseInlineRetire(host->Dev);
        if (host->LateHandback) {
            KeAcquireSpinLock(&host->HostLock, &irql);
            ++host->Refs;
            KeReleaseSpinLock(&host->HostLock, irql);
            RdcuClAwKeepHandbacks(host->Dev, WhPut, host);
        }
    }
    host->Running = TRUE;
    if (!WhThread(host, WhWorkThread, &host->Work)) {
        if (host->Dev != NULL) {
            RdcuClAwUnbind(host->Dev);
        }
        WhReset(host);
        return RDCUCL_E_NOMEM;
    }
    (void)KeWaitForSingleObject(&host->Started, Executive, KernelMode, FALSE, NULL);
    s = host->AttachResult;
    if (s != RDCUCL_OK) {
        /* the executor unbinds and ends by itself */
        WhJoin(host, &host->Work, &host->Exited);
        WhReset(host);
    }
    return s;
}

void RdcuClWhStop(RDCUCL_HOST *host)
{
    KIRQL irql;
    BOOLEAN busy;

    if (host == NULL || host->Magic != WH_MAGIC || !host->Running) {
        return;
    }
    WhStopLine("msprobe: whstop begin");
    /* no Deferred admitted from here; one admitted before has returned
       before the detach begins (rdcuclen.h) */
    KeAcquireSpinLock(&host->HostLock, &irql);
    host->Stopping = TRUE;
    busy = host->InDeferred;
    if (busy) {
        KeClearEvent(&host->DefIdle);
    }
    KeReleaseSpinLock(&host->HostLock, irql);
    if (busy) {
        WhStopLine("msprobe: whstop deferred busy");
        (void)KeWaitForSingleObject(&host->DefIdle, Executive, KernelMode, FALSE, NULL);
    }
    WhStopLine("msprobe: whstop detach");
    /* the one moment the detach begins: no run made from here, every wait
       of the instance answers cancelled */
    KeAcquireSpinLock(&host->HostLock, &irql);
    host->Detaching = TRUE;
    host->TimerPending = FALSE;
    KeReleaseSpinLock(&host->HostLock, irql);
    (void)KeSetEvent(&host->Cancel, IO_NO_INCREMENT, FALSE);
    (void)KeCancelTimer(&host->Timer);
    (void)KeWaitForSingleObject(&host->Exited, Executive, KernelMode, FALSE, NULL);
    WhStopLine("msprobe: whstop executor ended");
    WhJoin(host, &host->Work, &host->Exited);
    WhStopLine("msprobe: whstop joined");
    WhLogDrain();
    WhReset(host);
    WhStopLine("msprobe: whstop end");
}

void RdcuClWhDelete(RDCUCL_HOST *host)
{
    if (host == NULL || host->Magic != WH_MAGIC || host->Running) {
        return;
    }
    WhPut(host);
}

RDCUCL_INST *RdcuClWhInst(const RDCUCL_HOST *host)
{
    return host->Inst;
}

RDCUCL_DEV *RdcuClWhDev(const RDCUCL_HOST *host)
{
    return host->Dev;
}

/* Queued under HostLock only while runs may be made and the detach has
   not begun, the same lock under which the executor takes its calls and,
   once the detach has begun, answers those left; so every call queued is
   answered. The record is on this stack until its answer. */
RDCUCL_STATUS RdcuClWhCall(RDCUCL_HOST *host, RDCUCL_WH_FN fn, PVOID context)
{
    WH_CALL call;
    KIRQL irql;

    if (host == NULL || host->Magic != WH_MAGIC || fn == NULL) {
        return RDCUCL_E_PARAM;
    }
    call.Next = NULL;
    call.Fn = fn;
    call.Context = context;
    call.Result = RDCUCL_E_CANCELLED;
    KeInitializeEvent(&call.Done, NotificationEvent, FALSE);
    KeAcquireSpinLock(&host->HostLock, &irql);
    if (!host->Attached || host->Detaching) {
        KeReleaseSpinLock(&host->HostLock, irql);
        return RDCUCL_E_CANCELLED;
    }
    if (host->CallTail != NULL) {
        host->CallTail->Next = &call;
    } else {
        host->CallHead = &call;
    }
    host->CallTail = &call;
    KeReleaseSpinLock(&host->HostLock, irql);
    (void)KeSetEvent(&host->Wake, IO_NO_INCREMENT, FALSE);
    (void)KeWaitForSingleObject(&call.Done, Executive, KernelMode, FALSE, NULL);
    return call.Result;
}

typedef struct WhPowerCall {
    RDCUCL_HOST *Host;
    ULONG Flags;
    RDCUCL_STATUS Result;
} WH_POWER_CALL;

static void WhSuspendFn(RDCUCL_INST *inst, PVOID context)
{
    WH_POWER_CALL *call = (WH_POWER_CALL *)context;

    call->Flags = call->Host->Cls->Suspend(inst);
}

static void WhResumeFn(RDCUCL_INST *inst, PVOID context)
{
    WH_POWER_CALL *call = (WH_POWER_CALL *)context;

    call->Result = call->Host->Cls->Resume(inst, call->Flags);
}

RDCUCL_STATUS RdcuClWhSuspend(RDCUCL_HOST *host, ULONG *answer)
{
    WH_POWER_CALL call;
    RDCUCL_STATUS s = RDCUCL_OK;

    call.Host = host;
    call.Flags = 0;
    if (host == NULL || host->Magic != WH_MAGIC) {
        s = RDCUCL_E_PARAM;
    } else if (host->Cls->Suspend != NULL) {
        s = RdcuClWhCall(host, WhSuspendFn, &call);
    }
    if (answer != NULL) {
        *answer = call.Flags;
    }
    return s;
}

RDCUCL_STATUS RdcuClWhResume(RDCUCL_HOST *host, ULONG hint)
{
    WH_POWER_CALL call;
    RDCUCL_STATUS s;

    if (host == NULL || host->Magic != WH_MAGIC) {
        return RDCUCL_E_PARAM;
    }
    if (host->Cls->Resume == NULL) {
        return RDCUCL_OK;
    }
    call.Host = host;
    call.Flags = hint;
    s = RdcuClWhCall(host, WhResumeFn, &call);
    return s == RDCUCL_OK ? call.Result : s;
}

void RdcuClWhPowerDeclare(RDCUCL_HOST *host, RDCUCL_WH_POWER *power, ULONG answer)
{
    RDCUCL_DEV *dev = RdcuClWhDev(host);
    RDCUCL_STATUS s;

    if ((answer & (RDCUCL_SUSPEND_QUIET | RDCUCL_SUSPEND_KEEP)) !=
        (RDCUCL_SUSPEND_QUIET | RDCUCL_SUSPEND_KEEP)) {
        return;
    }
    s = RdcuClAwResumeState(dev, RDCUCL_AW_RESUME_WITHDRAW, 0, NULL,
                            &power->SleepEpoch);
    /* With no accepted declaration, the bus owns any removal and the
       class can resume as it did without the resume request. */
    if (s == RDCUCL_OK) {
        power->Declared = (BOOLEAN)(RdcuClAwResumeState(dev, RDCUCL_AW_RESUME_DECLARE,
                                                         0, NULL, NULL) == RDCUCL_OK);
    }
}

#define WH_RESUME_BOUND 300000000UL   /* 30 s in interrupt-time units */

static ULONG WhWakeHint(RDCUCL_DEV *dev, const RDCUCL_WH_POWER *power)
{
    ULONGLONG start = KeQueryInterruptTime();
    LARGE_INTEGER pause;
    ULONG state;
    ULONG epoch;
    ULONG hint = RDCUCL_RESUME_LOST;

    /* A pending pass may still need the mark. Withdraw before releasing
       the seal, even if the bus never slept. */
    pause.QuadPart = -100000;    /* 10 ms between queries while the bus is pending */
    while (KeQueryInterruptTime() - start < WH_RESUME_BOUND) {
        if (RdcuClAwResumeState(dev, RDCUCL_AW_RESUME_QUERY, 0, &state, &epoch) != RDCUCL_OK ||
            KeQueryInterruptTime() - start >= WH_RESUME_BOUND) {
            break;
        }
        if (state == RDCUCL_AW_RESUME_RUNNING) {
            hint = epoch == power->SleepEpoch ? RDCUCL_RESUME_SAME : RDCUCL_RESUME_KEPT;
            break;
        }
        if (state != RDCUCL_AW_RESUME_PENDING) {
            break;
        }
        (void)KeDelayExecutionThread(KernelMode, FALSE, &pause);
    }
    if (RdcuClAwResumeState(dev, RDCUCL_AW_RESUME_WITHDRAW, 0, NULL, NULL) != RDCUCL_OK) {
        /* The UAS core's LOST path cycles the port, voiding the mark. */
        hint = RDCUCL_RESUME_LOST;
    }
    return hint;
}

RDCUCL_STATUS RdcuClWhPowerWake(RDCUCL_HOST *host, RDCUCL_WH_POWER *power)
{
    RDCUCL_DEV *dev = RdcuClWhDev(host);
    RDCUCL_STATUS s;
    ULONG hint;
    ULONG report;

    if (!power->Declared) {
        return RdcuClWhResume(host, RDCUCL_RESUME_SAME);
    }
    hint = WhWakeHint(dev, power);
    s = RdcuClWhResume(host, hint);
    report = RDCUCL_AW_RESUME_RPT_FAILED;
    if (s == RDCUCL_OK && hint == RDCUCL_RESUME_SAME) {
        report = RDCUCL_AW_RESUME_RPT_SAME;
    } else if (s == RDCUCL_OK && hint == RDCUCL_RESUME_KEPT) {
        report = RDCUCL_AW_RESUME_RPT_VERIFIED;
    }
    (void)RdcuClAwResumeState(dev, RDCUCL_AW_RESUME_REPORT, report, NULL, NULL);
    power->Declared = FALSE;
    return s;
}

void RdcuClWhPowerWithdraw(RDCUCL_HOST *host, RDCUCL_WH_POWER *power)
{
    if (power->Declared) {
        (void)RdcuClAwResumeState(RdcuClWhDev(host), RDCUCL_AW_RESUME_WITHDRAW,
                                 0, NULL, NULL);
        power->Declared = FALSE;
    }
}
