/*
 * rdcuvdtw.c - host test of the webcam's WDM file, src/class/video/rdcuvdsm.c
 * (design record 0044, sections 10 and 16), over a small stream class and
 * kernel of the test's own (tests/host/vdsmwdm), with a WDM host, a video
 * core, a format table and a controls map of the test's (RdcuClWh*,
 * RdcuVd*, RdcuVdFm*, UvdPc* here) and the request policy as it is
 * (src/class/video/rdcuvdfl.c). The system threads, executive work items
 * and Low callbacks the file makes run on threads of the host's that take
 * turns with the test (rdcuvdtx.c), so that a wait blocks only its own
 * thread and every run is the same run. It checks, as record 0044,
 * section 10, lists:
 *
 *   - the registration: the class's synchronization on, the entries;
 *   - the start held, its thread made by an executive work item in the
 *     system process, the WDM host made and started there at PASSIVE_LEVEL,
 *     never from a class callback, the Low callback or the work item; the
 *     start completed by the LowToHigh step after the thread's result, not
 *     by the timer, which is armed only then and only on success; a failed
 *     start (no host, a host not started, a camera with no format, no
 *     thread, no memory) completed the same way with the thread ended and
 *     everything made undone; the item's signal its last act, a failed start
 *     completed in its turn and no timed pause after it; the thread's
 *     handle kept for the join where its object is not, the join running
 *     in an item of its own in the system process at PASSIVE_LEVEL and
 *     waiting on the handle, or the object, with the thread held after its
 *     event and the item held after its signal;
 *   - the stream information, the formats as KS ranges (RGB24 before YUY2),
 *     the device's property tables from the controls map, the
 *     intersection, the open, the proposed and set formats; a camera of
 *     NV12 and Y800 (record 0044, section 20.5): their subtypes, bit counts
 *     and bytes, an NV12 frame copied and RGB24 converted from it;
 *   - a read refused in STOP; a read held, mapped on the private thread,
 *     given a frame copied (YUY2, MJPEG) or converted (RGB24), its header,
 *     its frame information, the picture numbers and the drops (a frame
 *     with an error or cut short, frames no read took); a read held across
 *     the waits with no frame; a read cancelled while it waits, its buffer
 *     untouched; a mapping refused; the camera's start failing;
 *   - a property got and set through the core on the private thread, also
 *     while a read waits; a property the camera lacks, a buffer too small;
 *   - the stream's properties; the state changes, the stop and the close
 *     stopping the camera on the private thread before they complete;
 *     power down and up; a stop and a power-down the core refuses as busy
 *     while its recovery holds the stream, pending until the camera stops;
 *   - a surprise removal (the WDM host stopped on the private thread, reads
 *     refused, the state change and the close succeeding), the uninitialize
 *     completed last by the timer that arms no other, the device's storage
 *     untouched after it, the join run by its own item in the system process.
 *     NT joins by object or kept handle. On 9x the join ends at the Exited
 *     signal even if the thread is still in the kernel terminator;
 *     a start again after an uninitialize;
 *   - no wait inside the serialization, no wait with a spin lock held,
 *     every request completed exactly once and inside the serialization,
 *     every allocation given back.
 *
 * A host test's code: it uses the C library.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "wdm.h"
#include "strmini.h"
#include "ksmedia.h"
#include "rdcuclwh.h"
#include "rdcuclaw.h"
#include "rdcuvdco.h"
#include "rdcuvdfl.h"
#include "rdcuvdfm.h"
#include "rdcuvdpc.h"
#include "rdcuvdtx.h"

NTSTATUS DriverEntry(PDRIVER_OBJECT Driver, PUNICODE_STRING Path);

static int Checks;
static int Fails;

static void Check(int Ok, const char *What, int Line)
{
    Checks++;
    if (!Ok) {
        Fails++;
        printf("FAIL line %d: %s\n", Line, What);
    }
}
#define EQ(g, w, what) Check((long)(g) == (long)(w), (what), __LINE__)
#define CHECK(c, what) Check((c) ? 1 : 0, (what), __LINE__)
/* a rule held on every call: only a break of it is counted */
static void Must(int Ok, const char *What, int Line)
{
    if (!Ok) Check(0, What, Line);
}
#define MUST(c, what) Must((c) ? 1 : 0, (what), __LINE__)

/* ------------------------------------------------------------------ */
/* Threads, levels and time                                           */
/* ------------------------------------------------------------------ */

#define KIND_LOW    1
#define KIND_ITEM   2
#define KIND_THREAD 3

typedef struct {
    int Used, Kind, Started, Ended, Irql, Preempted;
    PKEVENT WaitObj;
    int HasDeadline;
    ULONG Deadline;
    PHW_PRIORITY_ROUTINE Low;
    PWORKER_THREAD_ROUTINE Item;
    PKSTART_ROUTINE Thread;
    PWORK_QUEUE_ITEM ItemRec;
    PVOID Ctx;
} CO;

static CO Co[TX_MAX];
static int MainIrql;            /* 2 while a class callback or a completion runs on the test's thread */
static int InClass;             /* inside the stream class's serialization */
static int InHigh;              /* inside the LowToHigh step */
static ULONG Now;               /* milliseconds */
static int LowIrql;             /* the Low callback's level: 0 PASSIVE, 1 APC */
static int PrivTx;              /* the private thread */
static int LowsRun, ItemsRun, ThreadsMade;
static int LocksHeld;

static int CurIrql(void)
{
    int t = TxCurrent();
    return t == 0 ? MainIrql : Co[t].Irql;
}

/* on the private thread at PASSIVE_LEVEL, outside the serialization */
static int OnThread(void)
{
    return TxCurrent() != 0 && TxCurrent() == PrivTx && Co[PrivTx].Kind == KIND_THREAD &&
        CurIrql() == 0 && !InClass && LocksHeld == 0;
}

static void CoEntry(void *p)
{
    CO *c = (CO *)p;
    if (c->Kind == KIND_LOW) c->Low(c->Ctx);
    else if (c->Kind == KIND_ITEM) c->Item(c->Ctx);
    else c->Thread(c->Ctx);
    c->Ended = 1;
}

static void CoEntryById(void *p);

static int CoMake(int kind, PVOID ctx)
{
    int id = TxStart(CoEntryById, NULL);
    if (id == 0) {
        printf("FATAL: out of threads\n");
        exit(2);
    }
    memset(&Co[id], 0, sizeof(Co[id]));
    Co[id].Used = 1;
    Co[id].Kind = kind;
    Co[id].Ctx = ctx;
    return id;
}

/* TxStart's arg is fixed at its call; CoEntry finds its CO by the thread
   holding the turn */
static void CoEntryById(void *p)
{
    (void)p;
    CoEntry(&Co[TxCurrent()]);
}

/* preempted: a thread that gave up its turn by setting an event runs again
   only once no other thread can run and no LowToHigh step waits */
static int Runnable(int id, int preempted)
{
    CO *c = &Co[id];
    if (!c->Used || c->Ended) return 0;
    if (c->Preempted) return preempted;
    if (!c->Started) return 1;
    if (c->WaitObj && c->WaitObj->Signalled) return 1;
    if (c->HasDeadline && (LONG)(Now - c->Deadline) >= 0) return 1;
    return 0;
}

/* the LowToHigh step waiting to run */
static PHW_PRIORITY_ROUTINE PendHigh;
static PVOID PendHighCtx;

static void RunHigh(void);
static void CheckPoison(void);

static void Settle(void)
{
    int guard, id, progress;
    for (guard = 0; guard < 100000; guard++) {
        progress = 0;
        if (PendHigh) {
            RunHigh();
            progress = 1;
        }
        for (id = 1; id < TX_MAX; id++) {
            if (Runnable(id, 0)) {
                Co[id].Started = 1;
                TxRun(id);
                CheckPoison();
                progress = 1;
            }
        }
        if (progress) continue;
        for (id = 1; id < TX_MAX && !progress; id++) {
            if (Runnable(id, 1)) {
                TxRun(id);
                CheckPoison();
                progress = 1;
            }
        }
        if (!progress) return;
    }
    printf("FATAL: threads never settle\n");
    exit(2);
}

/* ------------------------------------------------------------------ */
/* The kernel                                                         */
/* ------------------------------------------------------------------ */

static int Pool, PoolFailAt;
static int Waits, WaitsInClass, ThreadObjWaits, HandleWaits;
static int Wdm110;
static int IsNt = 1;

void __stdcall RdcuPlatInit(const unsigned short *path, unsigned int bytes)
{
    (void)path;
    (void)bytes;
}

int __stdcall RdcuPlatIsNt(void)
{
    return IsNt;
}
static int MapFail, Maps;
static int ObRefs, ObRefsMade, ObRefFail, HandlesOpen;
static int ThreadFail;
static int ItemsSignalled;      /* signals given by items (the start's and the join's) */
static int JoinWaitFail;        /* a number of the join's handle waits that fail */
static int StallItem;           /* the start's item held after its signal */
static int StallEnd;            /* the private thread held after its Exited event */
static KEVENT ItemGate, EndGate, ExitSignalGate;
static int EarlyJobWait, EarlyExitWait;
static int RetryStalls;

typedef struct {
    KEVENT Ev;                  /* first: a wait on the object is a wait on it */
    int Tx;
} FAKE_THREAD;
#define FAKE_THREADS 32        /* one for each private thread of the run */
static FAKE_THREAD Threads[FAKE_THREADS];
static int ThreadsUsed;

static int IsThreadObject(PVOID o)
{
    return (char *)o >= (char *)&Threads[0] && (char *)o < (char *)&Threads[FAKE_THREADS];
}

void KeInitializeSpinLock(KSPIN_LOCK *l) { l->Held = 0; }

static void SetIrql(int v)
{
    int t = TxCurrent();
    if (t == 0) MainIrql = v;
    else Co[t].Irql = v;
}

/* a spin lock raises its taker to DISPATCH_LEVEL until it is let go */
void KeAcquireSpinLock(KSPIN_LOCK *l, KIRQL *irql)
{
    MUST(!l->Held, "a spin lock not taken twice");
    MUST(CurIrql() <= 2, "a spin lock taken at DISPATCH_LEVEL or below");
    l->Held = 1;
    LocksHeld++;
    *irql = (KIRQL)CurIrql();
    SetIrql(2);
}

void KeReleaseSpinLock(KSPIN_LOCK *l, KIRQL irql)
{
    MUST(l->Held, "a spin lock let go once");
    l->Held = 0;
    LocksHeld--;
    SetIrql(irql);
}

void KeInitializeEvent(PKEVENT e, EVENT_TYPE type, BOOLEAN state)
{
    e->Type = (int)type;
    e->Signalled = state;
}

/* A thread waits on an event the test alone sets: its wait is a wait, so
   the others' turns go on until the test lets it run. */
static void GateWait(PKEVENT e)
{
    int t = TxCurrent();
    if (t == 0) return;
    while (!e->Signalled) {
        Co[t].WaitObj = e;
        TxYield();
    }
    Co[t].WaitObj = NULL;
}

/* A thread that sets an event gives up its turn, so that the one waiting
   on it (or any other) may run first, as it may on a real system. The
   start's item, when held, stays in the kernel after its signal, as it does
   when preempted there: the uninitialize must not wait for its return. */
LONG VDSM_STDCALL KeSetEvent(PKEVENT e, LONG inc, BOOLEAN wait)
{
    LONG was = e->Signalled;
    int t = TxCurrent();
    (void)inc;
    (void)wait;
    if (EarlyExitWait && t != 0 && t == PrivTx && e->Type == NotificationEvent) {
        /* The private thread reaches Exited before the join sees its early return. */
        GateWait(&ExitSignalGate);
    }
    e->Signalled = 1;
    if (t != 0 && Co[t].Kind == KIND_ITEM) {
        ItemsSignalled++;
        /* the item's signal is its last act in this image: it may be asked
           again (the join's item, after a refused wait) */
        if (Co[t].ItemRec != NULL) Co[t].ItemRec->Queued = 0;
        if (StallItem) GateWait(&ItemGate);
    }
    if (t != 0 && LocksHeld == 0) {
        Co[t].Preempted = 1;
        TxYield();
        Co[t].Preempted = 0;
    }
    return was;
}

NTSTATUS KeWaitForSingleObject(PVOID o, KWAIT_REASON reason, KPROCESSOR_MODE mode, BOOLEAN alertable,
                               PLARGE_INTEGER timeout)
{
    PKEVENT e = (PKEVENT)o;
    int t = TxCurrent();
    (void)reason;
    (void)mode;
    (void)alertable;
    Waits++;
    if (InClass || CurIrql() > 1) WaitsInClass++;
    MUST(!InClass && CurIrql() <= 1, "no wait inside the serialization or above APC_LEVEL");
    MUST(LocksHeld == 0, "no wait with a spin lock held");
    if (timeout == NULL && EarlyJobWait && t == PrivTx && t != 0 &&
        e->Type == SynchronizationEvent && !e->Signalled) {
        EarlyJobWait = 0;
        return STATUS_UNSUCCESSFUL;
    }
    if (timeout == NULL && EarlyExitWait && t != 0 && Co[t].Kind == KIND_ITEM &&
        !e->Signalled) {
        EarlyExitWait = 0;
        ExitSignalGate.Signalled = 1;
        return STATUS_UNSUCCESSFUL;
    }
    if (IsThreadObject(o)) {
        ThreadObjWaits++;
        MUST(IsNt && Wdm110, "thread objects are only waited on on NT with WDM 1.10");
    }
    if (t == 0) {
        MUST(e->Signalled, "the test's thread never waits");
        return STATUS_SUCCESS;
    }
    if (timeout) {
        LONGLONG ms = -timeout->QuadPart / 10000;
        Co[t].HasDeadline = 1;
        Co[t].Deadline = Now + (ULONG)ms;
    }
    for (;;) {
        if (e->Signalled) {
            if (e->Type == SynchronizationEvent) e->Signalled = 0;
            Co[t].WaitObj = NULL;
            Co[t].HasDeadline = 0;
            return STATUS_SUCCESS;
        }
        if (Co[t].HasDeadline && (LONG)(Now - Co[t].Deadline) >= 0) {
            Co[t].WaitObj = NULL;
            Co[t].HasDeadline = 0;
            return STATUS_TIMEOUT;
        }
        Co[t].WaitObj = e;
        TxYield();
    }
}

NTSTATUS KeDelayExecutionThread(KPROCESSOR_MODE mode, BOOLEAN alertable, PLARGE_INTEGER interval)
{
    int t = TxCurrent();
    (void)mode;
    (void)alertable;
    MUST(t != 0 && !InClass && CurIrql() <= 1, "a pause only on a thread that may wait");
    if (t == 0) return STATUS_SUCCESS;
    Co[t].HasDeadline = 1;
    Co[t].Deadline = Now + (ULONG)(-interval->QuadPart / 10000);
    while ((LONG)(Now - Co[t].Deadline) < 0) TxYield();
    Co[t].HasDeadline = 0;
    return STATUS_SUCCESS;
}

void RdcuClAwWaitSignal(void *object)
{
    while (KeWaitForSingleObject(object, Executive, KernelMode, FALSE, NULL) != STATUS_SUCCESS) {
        Now++;
        RetryStalls++;
    }
}

ULONGLONG KeQueryInterruptTime(void)
{
    return (ULONGLONG)Now * 10000;
}

LARGE_INTEGER RtlExtendedLargeIntegerDivide(LARGE_INTEGER dividend, ULONG divisor, PULONG remainder)
{
    LARGE_INTEGER r;
    r.QuadPart = dividend.QuadPart / divisor;
    r.LowPart = (ULONG)r.QuadPart;
    r.HighPart = (LONG)(r.QuadPart >> 32);
    if (remainder) *remainder = (ULONG)(dividend.QuadPart % divisor);
    return r;
}

PVOID ExAllocatePoolWithTag(POOL_TYPE type, ULONG n, ULONG tag)
{
    (void)type;
    (void)tag;
    if (PoolFailAt != 0 && --PoolFailAt == 0) return NULL;
    Pool++;
    return calloc(1, n);
}

void ExFreePool(PVOID p)
{
    Pool--;
    free(p);
}

void ExQueueWorkItem(PWORK_QUEUE_ITEM item, WORK_QUEUE_TYPE type)
{
    int id;
    (void)type;
    MUST(CurIrql() <= 2, "a work item queued at DISPATCH_LEVEL or below");
    MUST(!item->Queued, "a work item queued once");
    item->Queued = 1;
    id = CoMake(KIND_ITEM, item->Parameter);
    Co[id].Item = item->WorkerRoutine;
    Co[id].ItemRec = item;
    ItemsRun++;
}

NTSTATUS PsCreateSystemThread(HANDLE *h, ACCESS_MASK access, PVOID attributes, HANDLE process,
                              PVOID client, PKSTART_ROUTINE routine, PVOID context)
{
    int t = TxCurrent(), id;
    FAKE_THREAD *f;
    (void)access;
    (void)client;
    MUST(t != 0 && Co[t].Kind == KIND_ITEM && CurIrql() == 0, "the private thread made by the executive work item at PASSIVE_LEVEL");
    MUST(attributes == NULL && process == NULL, "the private thread in the system process");
    if (ThreadFail) return STATUS_INSUFFICIENT_RESOURCES;
    if (ThreadsUsed >= FAKE_THREADS) {
        MUST(0, "room for the thread's object in the test");
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    f = &Threads[ThreadsUsed++];
    KeInitializeEvent(&f->Ev, NotificationEvent, FALSE);
    id = CoMake(KIND_THREAD, context);
    Co[id].Thread = routine;
    f->Tx = id;
    PrivTx = id;
    ThreadsMade++;
    HandlesOpen++;
    *h = (HANDLE)f;
    return STATUS_SUCCESS;
}

/* The thread's end: its event signalled, then the thread gone. Held by the
   test after its Exited event, it stays in the kernel: the join must wait
   for the thread itself, not a pause after the event. */
NTSTATUS VDSM_STDCALL PsTerminateSystemThread(NTSTATUS status)
{
    int t = TxCurrent(), i;
    (void)status;
    MUST(t != 0 && Co[t].Kind == KIND_THREAD, "a system thread ends itself");
    if (StallEnd) GateWait(&EndGate);
    for (i = 0; i < ThreadsUsed; i++)
        if (Threads[i].Tx == t) Threads[i].Ev.Signalled = 1;
    Co[t].Ended = 1;
    TxExit();
    return STATUS_SUCCESS;
}

NTSTATUS ObReferenceObjectByHandle(HANDLE h, ACCESS_MASK access, PVOID type, KPROCESSOR_MODE mode,
                                   PVOID *object, PVOID info)
{
    (void)access;
    (void)type;
    (void)mode;
    (void)info;
    MUST(IsNt && Wdm110, "thread objects are only referenced on NT with WDM 1.10");
    ObRefsMade++;
    if (ObRefFail) return STATUS_INSUFFICIENT_RESOURCES;    /* the handle kept for the join */
    ObRefs++;
    *object = (PVOID)h;
    return STATUS_SUCCESS;
}

void ObDereferenceObject(PVOID object)
{
    MUST(IsThreadObject(object), "a thread object let go");
    ObRefs--;
}

/* The handle closed in the system process at PASSIVE_LEVEL: by the start's
   item where the thread's object is referenced, else by the join's item. */
NTSTATUS ZwClose(HANDLE h)
{
    int t = TxCurrent();
    (void)h;
    MUST(t != 0 && Co[t].Kind == KIND_ITEM && CurIrql() == 0,
         "the thread's handle closed by an item in the system process at PASSIVE_LEVEL");
    MUST(HandlesOpen > 0, "an open handle closed");
    HandlesOpen--;
    return STATUS_SUCCESS;
}

/* The join's wait on the thread's handle, where its object is not waited
   on: the handle is the system process's own, so the wait runs in the
   join's item at PASSIVE_LEVEL, never in a Low callback, whose process and
   level STRMINI.H leaves open. JoinWaitFail forces a number of these waits
   to fail, as a wrong process would resolve the handle. */
NTSTATUS ZwWaitForSingleObject(HANDLE h, BOOLEAN alertable, PLARGE_INTEGER timeout)
{
    FAKE_THREAD *f = (FAKE_THREAD *)h;
    int t = TxCurrent();
    (void)alertable;
    (void)timeout;
    Waits++;
    if (InClass || CurIrql() > 1) WaitsInClass++;
    MUST(!InClass && CurIrql() <= 1, "no wait inside the serialization or above APC_LEVEL");
    MUST(LocksHeld == 0, "no wait with a spin lock held");
    MUST(t != 0 && Co[t].Kind == KIND_ITEM && CurIrql() == 0,
         "the thread's handle waited on by the join's item in the system process at PASSIVE_LEVEL");
    MUST(IsThreadObject((PVOID)f) && f->Tx != 0 && f->Tx != t,
         "the private thread's handle waited on from another thread");
    MUST(IsNt, "9x never waits on a thread handle");
    HandleWaits++;
    if (JoinWaitFail > 0) {
        JoinWaitFail--;
        return STATUS_INVALID_HANDLE;
    }
    for (;;) {
        if (f->Ev.Signalled) {
            Co[t].WaitObj = NULL;
            Co[t].HasDeadline = 0;
            return STATUS_SUCCESS;
        }
        Co[t].WaitObj = &f->Ev;
        TxYield();
    }
}

BOOLEAN IoIsWdmVersionAvailable(UCHAR major, UCHAR minor)
{
    MUST(major == 1 && minor == 0x10, "the WDM version asked is 1.10");
    return (BOOLEAN)Wdm110;
}

static PIRP CancelOnMap;        /* an IRP the next mapping finds cancelled under it */

PVOID MmMapLockedPages(PMDL mdl, KPROCESSOR_MODE mode)
{
    (void)mode;
    MUST(OnThread(), "a read's buffer mapped on the private thread");
    MUST(mdl->Pages != NULL, "an MDL mapped already not mapped again");
    Maps++;
    if (CancelOnMap) {
        CancelOnMap->Cancel = TRUE;
        CancelOnMap = NULL;
    }
    return MapFail ? NULL : mdl->Pages;
}

LONG InterlockedExchange(PLONG target, LONG value)
{
    LONG was = *target;
    *target = value;
    return was;
}

LONG InterlockedCompareExchange(PLONG target, LONG exchange, LONG comparand)
{
    LONG was = *target;
    if (was == comparand) *target = exchange;
    return was;
}

/* ------------------------------------------------------------------ */
/* The stream class                                                   */
/* ------------------------------------------------------------------ */

static HW_INITIALIZATION_DATA Init;
static int Registered;
static UCHAR *Ext;
static ULONG ExtSize;
static DEVICE_OBJECT Fdo, Pdo;
static HW_STREAM_OBJECT Stream;

static PHW_TIMER_ROUTINE TimerFn;
static PVOID TimerCtx;
static int TimerArmed, TimerArms;
static ULONG TimerDue;
static int Final, Poison, Poisoned, PoisonSeen;
static void AfterFinal(void);
static void CheckPoison(void);

/* the requests: each completion counted */
typedef struct {
    HW_STREAM_REQUEST_BLOCK S;
    int Completed;
    NTSTATUS St;
    int InHighAtDone;
    int TimerArmsAtDone;
    int StreamingAtDone;
    int ThreadEndedAtDone;
    struct { KSSTREAM_HEADER H; KS_FRAME_INFO F; } Hdr;
    MDL Mdl, Mdl2;
    IRP Irp;
    UCHAR *Buf;
    STREAM_PROPERTY_DESCRIPTOR Spd;
    KSPROPERTY_VIDEOPROCAMP_S Pa;
    LONG Pa2;                   /* with Pa, KSPROPERTY_VIDEOPROCAMP_S2's layout: Value2 */
    KSPROPERTY Kp;
    KSALLOCATOR_FRAMING Fr;
    KSPROPERTY_DROPPEDFRAMES_CURRENT_S Dr;
} TSRB;

#define NSRB 240
static TSRB *Srbs[NSRB];
static int Streaming;           /* the core's: the camera started */
static int SrbsUsed;

static TSRB *Find(PHW_STREAM_REQUEST_BLOCK s)
{
    int i;
    for (i = 0; i < SrbsUsed; i++)
        if (&Srbs[i]->S == s) return Srbs[i];
    return NULL;
}

VOID STREAMAPI StreamClassScheduleTimer(PHW_STREAM_OBJECT stream, PVOID ext, ULONG us,
                                        PHW_TIMER_ROUTINE routine, PVOID context)
{
    MUST(InClass, "the class timer armed inside the serialization");
    MUST(stream == NULL && ext == (PVOID)Ext, "the device's timer");
    MUST(!TimerArmed, "one class timer armed at a time");
    MUST(us == 10000, "the class timer of 10 ms");
    TimerFn = routine;
    TimerCtx = context;
    TimerArmed = 1;
    TimerArms++;
    TimerDue = Now + us / 1000;
}

VOID STREAMAPI StreamClassCallAtNewPriority(PHW_STREAM_OBJECT stream, PVOID ext, STREAM_PRIORITY priority,
                                            PHW_PRIORITY_ROUTINE routine, PVOID context)
{
    int t = TxCurrent();
    (void)stream;
    MUST(ext == (PVOID)Ext, "the device's priority call");
    if (priority == Low) {
        int id;
        MUST(InClass, "Low asked from inside the serialization");
        id = CoMake(KIND_LOW, context);
        Co[id].Low = routine;
        Co[id].Irql = LowIrql;
        LowsRun++;
    } else if (priority == LowToHigh) {
        MUST(t != 0 && Co[t].Kind == KIND_LOW, "LowToHigh asked from the Low callback");
        MUST(PendHigh == NULL, "one LowToHigh step at a time");
        if (IsNt && Wdm110 && t != 0) {
            /* on Windows 2000's form the class runs the step at once,
               inside this call, on the caller's thread; on 98's later */
            int was = Co[t].Irql;
            MUST(!InClass, "the serialization entered one at a time");
            InClass = 1;
            Co[t].Irql = 2;
            InHigh = 1;
            routine(context);
            InHigh = 0;
            Co[t].Irql = was;
            InClass = 0;
            AfterFinal();
        } else {
            PendHigh = routine;
            PendHighCtx = context;
        }
    } else {
        MUST(0, "only Low and LowToHigh are asked");
    }
}

NTSTATUS STREAMAPI StreamClassRegisterAdapter(PVOID argument1, PVOID argument2, PHW_INITIALIZATION_DATA init)
{
    (void)argument1;
    (void)argument2;
    Init = *init;
    Registered++;
    return STATUS_SUCCESS;
}

VOID STREAMAPI StreamClassCompleteRequestAndMarkQueueReady(PHW_STREAM_REQUEST_BLOCK s)
{
    TSRB *r = Find(s);
    MUST(InClass, "a request completed inside the serialization");
    MUST(LocksHeld == 0, "no request completed with a spin lock held");
    MUST(r != NULL, "a request of the test's completed");
    if (!r) return;
    r->Completed++;
    MUST(r->Completed == 1, "a request completed once");
    r->St = s->Status;
    r->InHighAtDone = InHigh;
    r->TimerArmsAtDone = TimerArms;
    r->StreamingAtDone = Streaming;
    r->ThreadEndedAtDone = PrivTx == 0 || Co[PrivTx].Ended;
    if (s->Command == SRB_UNINITIALIZE_DEVICE) {
        Final = 1;
        /* the device's storage overwritten now, before the minidriver goes
           on: a later read finds nothing of it, a later write is seen */
        if (Poison) {
            memset(Ext, 0xA5, ExtSize);
            Poisoned = 1;
        }
    }
}

/* a call of the class into the minidriver, inside its serialization */
static void Enter(void)
{
    MUST(!InClass, "the serialization entered one at a time");
    InClass = 1;
    MainIrql = 2;
}

/* the storage overwritten at the last completion still as it was left: run
   when the class's call returns and whenever a thread has had its turn */
static void CheckPoison(void)
{
    ULONG i;
    if (!Poisoned || PoisonSeen) return;
    for (i = 0; i < ExtSize; i++)
        if (Ext[i] != 0xA5) {
            Check(0, "nothing written to the device's storage after the last completion", __LINE__);
            PoisonSeen = 1;
            return;
        }
}

static void AfterFinal(void)
{
    if (Final) {
        MUST(!TimerArmed, "no class timer armed after the last completion");
        Final = 0;
    }
    CheckPoison();
}

static void Leave(void)
{
    InClass = 0;
    MainIrql = 0;
    AfterFinal();
}

static void RunHigh(void)
{
    PHW_PRIORITY_ROUTINE fn = PendHigh;
    PVOID ctx = PendHighCtx;
    PendHigh = NULL;
    Enter();
    InHigh = 1;
    fn(ctx);
    InHigh = 0;
    Leave();
}

static void FireTimer(void)
{
    TimerArmed = 0;
    Enter();
    TimerFn(TimerCtx);
    Leave();
}

/* the time passes, a millisecond at a time */
static void Advance(ULONG ms)
{
    ULONG i;
    for (i = 0; i < ms; i++) {
        Now++;
        Settle();
        if (TimerArmed && (LONG)(Now - TimerDue) >= 0) {
            FireTimer();
            Settle();
        }
    }
}

static TSRB *NewSrb(SRB_COMMAND command)
{
    TSRB *r = (TSRB *)calloc(1, sizeof(TSRB));
    if (!r || SrbsUsed >= NSRB) {
        printf("FATAL: out of requests\n");
        exit(2);
    }
    Srbs[SrbsUsed++] = r;
    r->S.SizeOfThisPacket = sizeof(r->S);
    r->S.Command = command;
    r->S.HwDeviceExtension = Ext;
    r->S.TimeoutCounter = r->S.TimeoutOriginal = 15;
    r->S.Status = STATUS_PENDING;
    r->St = STATUS_PENDING;
    return r;
}

static void Device(TSRB *r)
{
    Enter();
    Init.HwReceivePacket(&r->S);
    Leave();
    Settle();
}

static void Data(TSRB *r)
{
    r->S.StreamObject = &Stream;
    Enter();
    Stream.ReceiveDataPacket(&r->S);
    Leave();
    Settle();
}

static void Control(TSRB *r)
{
    r->S.StreamObject = &Stream;
    Enter();
    Stream.ReceiveControlPacket(&r->S);
    Leave();
    Settle();
}

static void CancelSrb(TSRB *r)
{
    Enter();
    Init.HwCancelPacket(&r->S);
    Leave();
    Settle();
}

/* a request run until it completes, at most ms */
static int Wait(TSRB *r, ULONG ms)
{
    ULONG i;
    for (i = 0; i < ms && !r->Completed; i++) Advance(1);
    return r->Completed;
}

/* ------------------------------------------------------------------ */
/* The WDM host, the video core, the formats and the controls         */
/* ------------------------------------------------------------------ */

struct RdcuClHost { int Started; };
struct RdcuClInst { int Tag; };
static struct RdcuClHost TheHost;
static struct RdcuClInst TheInst;
const RDCUCL_CLASS RdcuVdClass = { 0 };

static int HostCreates, HostDeletes, HostStarts, HostStops;
static int CreateFail, StartFail, NoFormats;
static int TimerArmsAtHostStart = -1;
static WINUSB_CAMERA Cam;

/* the image's hold (rdcuclaw.h): the driver object DriverEntry gives */
static int AwImages;
static struct _DRIVER_OBJECT *AwDriver;
void RdcuClAwImage(struct _DRIVER_OBJECT *driver)
{
    AwImages++;
    AwDriver = driver;
}

RDCUCL_STATUS RdcuClWhCreate(const RDCUCL_CLASS *cls, const ULONG *values, RDCUCL_HOST **host)
{
    MUST(OnThread(), "the WDM host made on the private thread at PASSIVE_LEVEL");
    MUST(cls == &RdcuVdClass && values == NULL, "the video core's class table, no settings");
    if (CreateFail) return RDCUCL_E_NOMEM;
    HostCreates++;
    TheHost.Started = 0;
    *host = &TheHost;
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuClWhStart(RDCUCL_HOST *host, struct _DEVICE_OBJECT *lower, const ULONG *mask,
                            ULONG interface_number)
{
    MUST(OnThread(), "the WDM host started on the private thread at PASSIVE_LEVEL");
    MUST(host == &TheHost && lower == &Pdo, "started on the device the class attached to");
    MUST(mask == NULL && interface_number == RDCUCL_WH_IF_MATCH, "the class table's match");
    TimerArmsAtHostStart = TimerArms;
    if (StartFail) return RDCUCL_E_PARAM;
    HostStarts++;
    host->Started = 1;
    return RDCUCL_OK;
}

void RdcuClWhStop(RDCUCL_HOST *host)
{
    MUST(OnThread(), "the WDM host stopped on the private thread at PASSIVE_LEVEL");
    MUST(host == &TheHost && host->Started, "a started host stopped");
    host->Started = 0;
    HostStops++;
}

void RdcuClWhDelete(RDCUCL_HOST *host)
{
    MUST(OnThread(), "the WDM host deleted on the private thread");
    MUST(host == &TheHost && !host->Started, "a host deleted once stopped");
    HostDeletes++;
}

RDCUCL_INST *RdcuClWhInst(const RDCUCL_HOST *host)
{
    return host->Started ? &TheInst : NULL;
}

RDCUCL_DEV *RdcuClWhDev(const RDCUCL_HOST *host)
{
    (void)host;
    return NULL;
}

/* the core */
static int CoreStarts, CoreStops, CoreStartFail, Streaming, GetFrames, CoreGone;
static int CoreStopAsks;        /* asks of the core's stop, taken or refused */
static int StopBusy;            /* answers busy: a count, or -1 for always */
static WINUSB_VID_START LastStart;
static ULONG CommitInterval = 333333;
static ULONG StartFourCC, StartWidth, StartHeight;   /* the camera's answer, 0 = the opened entry's own */

typedef struct {
    ULONG Seq, FourCC, Bytes, Flags;
    USHORT Width, Height;
} QFRAME;
static QFRAME Queue[16];
static int Queued;

void RdcuVdInfo(RDCUCL_INST *inst, WINUSB_CAMERA *out)
{
    MUST(OnThread() && inst == &TheInst, "the camera read on the private thread");
    *out = Cam;
}

RDCUCL_STATUS RdcuVdStart(RDCUCL_INST *inst, const WINUSB_VID_START *In, WINUSB_VID_STATUS *Out)
{
    MUST(OnThread() && inst == &TheInst, "the core's start on the private thread");
    MUST(!Streaming, "the camera started once");
    LastStart = *In;
    CoreStarts++;
    if (CoreStartFail) return RDCUCL_E_IO;
    Streaming = 1;
    Out->Result = 0;
    Out->Interval = CommitInterval;
    /* the camera's own answer: the opened entry's source format and size,
       which the front end holds the start to (question 1119) */
    Out->FourCC = StartFourCC ? StartFourCC : Cam.Format[In->Format].FourCC;
    Out->Width = (USHORT)(StartWidth ? StartWidth : Cam.Format[In->Format].Frame[In->Frame].Width);
    Out->Height = (USHORT)(StartHeight ? StartHeight : Cam.Format[In->Format].Frame[In->Frame].Height);
    return RDCUCL_OK;
}

/* The core's stop: refused busy while its work holds the instance, as a
   deferred reset recovery does, the stream then left started (question
   922). The counts are the test's: StopBusy a number of refusals, or -1 for
   every ask. */
RDCUCL_STATUS RdcuVdStop(RDCUCL_INST *inst)
{
    MUST(OnThread() && inst == &TheInst, "the core's stop on the private thread");
    CoreStopAsks++;
    if (StopBusy) {
        if (StopBusy > 0) StopBusy--;
        return RDCUCL_E_BUSY;
    }
    CoreStops++;
    Streaming = 0;
    Queued = 0;
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuVdControl(RDCUCL_INST *inst, WINUSB_VID_CONTROL *Ctl)
{
    (void)Ctl;
    MUST(OnThread() && inst == &TheInst, "the core's control on the private thread");
    return RDCUCL_OK;
}

LONG RdcuVdGetFrame(RDCUCL_INST *inst, const WINUSB_VID_GET *Get, UCHAR *Out, ULONG Size)
{
    WINUSB_VID_FRAME_HDR *h = (WINUSB_VID_FRAME_HDR *)Out;
    int i, newest = -1;
    MUST(OnThread() && inst == &TheInst, "the frame read on the private thread");
    MUST(Streaming, "frames read only from a started camera");
    GetFrames++;
    if (CoreGone) return RDCUCL_E_GONE;
    for (i = 0; i < Queued; i++)
        if (Queue[i].Seq > Get->LastSequence) newest = i;
    if (newest < 0) return 0;
    MUST(Size >= sizeof(*h) + Queue[newest].Bytes, "a staging buffer the frame fits");
    h->Sequence = Queue[newest].Seq;
    h->Bytes = Queue[newest].Bytes;
    h->FourCC = Queue[newest].FourCC;
    h->Width = Queue[newest].Width;
    h->Height = Queue[newest].Height;
    h->TimeMs = 0;
    h->Flags = Queue[newest].Flags;
    memset(Out + sizeof(*h), (int)(Queue[newest].Seq & 0xFF), Queue[newest].Bytes);
    for (i = newest + 1; i < Queued; i++) Queue[i - newest - 1] = Queue[i];
    Queued -= newest + 1;
    return (LONG)(sizeof(*h) + h->Bytes);
}

/* a frame of the camera's, and the core's word that it is ready, from a
   completion at DISPATCH_LEVEL */
static void Frame(ULONG seq, ULONG fourcc, USHORT w, USHORT h, ULONG bytes, ULONG flags)
{
    Queue[Queued].Seq = seq;
    Queue[Queued].FourCC = fourcc;
    Queue[Queued].Width = w;
    Queue[Queued].Height = h;
    Queue[Queued].Bytes = bytes;
    Queue[Queued].Flags = flags;
    Queued++;
    MainIrql = 2;
    RdcuVdFrameReady(&TheHost);
    MainIrql = 0;
    Settle();
}

/* the format table, as the step 3 part makes it (record 0044, section 6) */
static int Builds, Converts;
static ULONG BuildStage;

static void FmAdd(RDCUVDFM *t, ULONG fourcc, ULONG bpp, ULONG fb, const WINUSB_VID_FRAME *fr, ULONG fmt, ULONG frame,
                  ULONG src)
{
    RDCUVDFM_ENTRY *e = &t->Entry[t->Count++];
    e->FourCC = fourcc;
    e->BitsPerPixel = bpp;
    e->Width = fr->Width;
    e->Height = fr->Height;
    e->FrameBytes = fb;
    e->SourceBytes = fr->MaxFrameSize;
    e->MinInterval = fr->Interval[0];
    e->MaxInterval = fr->Interval[fr->NumIntervals - 1];
    e->FormatInterval = fr->Interval[0];
    e->Format = fmt;
    e->Frame = frame;
    e->SourceFourCC = src;
}

/* an uncompressed format's bits for a pixel, 0 for any other (record 0044,
   section 20.3) */
static ULONG FmBits(ULONG fourcc)
{
    if (fourcc == WINUSB_FCC_YUY2 || fourcc == WINUSB_FCC_UYVY) return 16;
    if (fourcc == WINUSB_FCC_NV12 || fourcc == WINUSB_FCC_I420 || fourcc == WINUSB_FCC_M420) return 12;
    if (fourcc == WINUSB_FCC_GREY) return 8;
    return 0;
}

ULONG RdcuVdFmBuild(const WINUSB_CAMERA *cam, ULONG maxStage, RDCUVDFM *table)
{
    ULONG f, i;
    MUST(OnThread(), "the formats built on the private thread");
    Builds++;
    BuildStage = maxStage;
    table->Count = 0;
    if (NoFormats) return 0;
    for (f = 0; f < cam->NumFormats; f++) {
        const WINUSB_VID_FORMAT *F = &cam->Format[f];
        for (i = 0; i < F->NumFrames; i++) {
            const WINUSB_VID_FRAME *fr = &F->Frame[i];
            if (FmBits(F->FourCC)) {
                FmAdd(table, WINUSB_FCC_RGB24, 24, RdcuVdFmRgbStride(fr->Width) * fr->Height, fr, f, i, F->FourCC);
                FmAdd(table, F->FourCC, FmBits(F->FourCC), fr->MaxFrameSize, fr, f, i, F->FourCC);
            } else FmAdd(table, WINUSB_FCC_MJPG, 0, fr->MaxFrameSize, fr, f, i, WINUSB_FCC_MJPG);
        }
    }
    return table->Count;
}

int RdcuVdFmMatch(const RDCUVDFM *table, ULONG fourcc, ULONG width, ULONG height, ULONG frameBytes)
{
    ULONG i;
    for (i = 0; i < table->Count; i++) {
        const RDCUVDFM_ENTRY *e = &table->Entry[i];
        if (e->FourCC == fourcc && e->Width == width && e->Height == height &&
            (!frameBytes || frameBytes == e->FrameBytes))
            return (int)i;
    }
    return -1;
}

ULONG RdcuVdFmStageBytes(const RDCUVDFM *table)
{
    ULONG i, max = 0;
    for (i = 0; i < table->Count; i++)
        if (table->Entry[i].SourceBytes > max) max = table->Entry[i].SourceBytes;
    return max;
}

ULONG RdcuVdFmRgbStride(ULONG width)
{
    return (width * 3u + 3u) & ~3ul;
}

static ULONG ConvSrc, ConvDst, ConvW, ConvH, ConvFcc;

ULONG RdcuVdFmYuy2ToRgb24(const UCHAR *src, ULONG srcBytes, UCHAR *dst, ULONG dstBytes, ULONG width, ULONG height)
{
    ULONG need = RdcuVdFmRgbStride(width) * height;
    MUST(OnThread(), "the conversion on the private thread");
    Converts++;
    ConvSrc = srcBytes;
    ConvDst = dstBytes;
    ConvW = width;
    ConvH = height;
    if (srcBytes < width * height * 2 || dstBytes < need) return 0;
    memset(dst, (int)(src[0] ^ 0xFF), need);
    return need;
}

/* the conversion the WDM file asks, by the source's code (record 0044,
   section 20.5): as the YUY2 one above, the source's bytes its format's */
ULONG RdcuVdFmToRgb24(ULONG fourcc, const UCHAR *src, ULONG srcBytes, UCHAR *dst, ULONG dstBytes,
                      ULONG width, ULONG height)
{
    ULONG need = RdcuVdFmRgbStride(width) * height;
    MUST(OnThread(), "the conversion on the private thread");
    Converts++;
    ConvFcc = fourcc;
    ConvSrc = srcBytes;
    ConvDst = dstBytes;
    ConvW = width;
    ConvH = height;
    if (!FmBits(fourcc) || srcBytes < width * height * FmBits(fourcc) / 8 || dstBytes < need) return 0;
    memset(dst, (int)(src[0] ^ 0xFF), need);
    return need;
}

/* the controls map */
static int PcInits, PcGets, PcSets;
static ULONG BigUnsigned;       /* contrast and gamma get values above 32767 */
static RDCUCL_STATUS PcStatus = RDCUCL_OK;
static LONG PcValue[16], PcValue2[16];
static ULONG PcSetFlags;

/* the map's ten (record 0044, section 18.2): white balance component (12) of two values, power
   line frequency (13) answered as one the camera says it cannot set, contrast with both modes */
static const struct { ULONG Prop, Sel; } PcTable[10] = {
    { 0, 0x02 }, { 1, 0x03 }, { 2, 0x06 }, { 3, 0x07 }, { 4, 0x08 }, { 5, 0x09 }, { 7, 0x0A }, { 9, 0x04 },
    { 12, 0x0C }, { 13, 0x05 }
};

void UvdPcInit(UVDPC_MAP *Map, RDCUCL_INST *Inst, ULONG Controls)
{
    ULONG i;
    MUST(OnThread() && Inst == &TheInst, "the controls read on the private thread");
    PcInits++;
    Map->Id = 0;
    Map->Count = 0;
    for (i = 0; i < 10; i++) {
        UVDPC_ITEM *it;
        if (!(Controls & (1UL << PcTable[i].Sel))) continue;
        it = &Map->Item[Map->Count++];
        it->Property = PcTable[i].Prop;
        it->Selector = PcTable[i].Sel;
        it->Auto = PcTable[i].Prop == 1 ? 0x13 : 0;
        it->Capabilities = PcTable[i].Prop == 13 ? 0 :
                           PcTable[i].Prop == 1 ? UVDPC_FLAGS_AUTO | UVDPC_FLAGS_MANUAL : UVDPC_FLAGS_MANUAL;
        it->Values = PcTable[i].Prop == 12 ? 2 : 1;
        it->Step = i + 1;
        it->Min = -(LONG)(10 * (i + 1));
        it->Max = 100 + (LONG)i;
        it->Default = (LONG)i;
        if (BigUnsigned && (PcTable[i].Prop == 1 || PcTable[i].Prop == 5)) {
            it->Step = 60000 + (ULONG)i;
            it->Min = 40000 + (LONG)i;
            it->Max = 65000 + (LONG)i;
            it->Default = 50000 + (LONG)i;
        }
        it->Step2 = it->Values == 2 ? 50 : 0;
        it->Min2 = it->Values == 2 ? 51 : 0;
        it->Max2 = it->Values == 2 ? 52 : 0;
        it->Default2 = it->Values == 2 ? 53 : 0;
    }
}

const UVDPC_ITEM *UvdPcFind(const UVDPC_MAP *Map, ULONG Property)
{
    ULONG i;
    for (i = 0; i < Map->Count; i++)
        if (Map->Item[i].Property == Property) return &Map->Item[i];
    return NULL;
}

RDCUCL_STATUS UvdPcGet(const UVDPC_MAP *Map, RDCUCL_INST *Inst, ULONG Property, UVDPC_VALUE *Out)
{
    MUST(OnThread() && Inst == &TheInst, "a control read on the private thread");
    MUST(UvdPcFind(Map, Property) != NULL, "a control of the camera's read");
    PcGets++;
    if (PcStatus != RDCUCL_OK) return PcStatus;
    Out->Value = PcValue[Property & 15];
    Out->Value2 = PcValue2[Property & 15];
    Out->Flags = Property == 1 ? UVDPC_FLAGS_AUTO : UVDPC_FLAGS_MANUAL;
    Out->Capabilities = UvdPcFind(Map, Property)->Capabilities;
    return RDCUCL_OK;
}

RDCUCL_STATUS UvdPcSet(const UVDPC_MAP *Map, RDCUCL_INST *Inst, ULONG Property, LONG Value, LONG Value2,
                       ULONG Flags)
{
    MUST(OnThread() && Inst == &TheInst, "a control set on the private thread");
    MUST(UvdPcFind(Map, Property) != NULL, "a control of the camera's set");
    PcSets++;
    PcSetFlags = Flags;
    if (PcStatus != RDCUCL_OK) return PcStatus;
    PcValue[Property & 15] = Value;
    PcValue2[Property & 15] = Value2;
    return RDCUCL_OK;
}

/* ------------------------------------------------------------------ */
/* The camera and the requests the test makes                         */
/* ------------------------------------------------------------------ */

static const GUID TypeVideo = { STATIC_KSDATAFORMAT_TYPE_VIDEO };
static const GUID VideoInfo = { STATIC_KSDATAFORMAT_SPECIFIER_VIDEOINFO };
static const GUID SubYuy2 = { 0x32595559, 0, 0x10, { 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71 } };
static const GUID SubMjpg = { 0x47504A4D, 0, 0x10, { 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71 } };
static const GUID SubRgb24 = { 0xe436eb7d, 0x524f, 0x11ce, { 0x9f, 0x53, 0x00, 0x20, 0xaf, 0x0b, 0xa7, 0x70 } };
static const GUID SubNv12 = { 0x3231564E, 0, 0x10, { 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71 } };
static const GUID SubY800 = { 0x30303859, 0, 0x10, { 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71 } };
static const GUID SubM420 = { 0x3032344D, 0, 0x10, { 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71 } };
/* the table's own code for RGB24, 'RGB3', in a four character code's subtype */
static const GUID SubRgb3 = { 0x33424752, 0, 0x10, { 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71 } };
static const GUID ProcAmp = { STATIC_PROPSETID_VIDCAP_VIDEOPROCAMP };
static const GUID CatVideo = { STATIC_KSCATEGORY_VIDEO };
static const GUID CatCapture = { STATIC_KSCATEGORY_CAPTURE };
static const GUID GeneralType = { STATIC_KSPROPTYPESETID_General };
static const GUID PinCapture = { STATIC_PINNAME_VIDEO_CAPTURE };

/* YUY2 64x48 and 32x24, MJPEG 64x48; brightness, contrast, white balance,
   gain, white balance component and power line frequency, no hue */
static void MakeCamera(void)
{
    memset(&Cam, 0, sizeof(Cam));
    Cam.Id = 1;
    Cam.NumFormats = 2;
    Cam.Controls = (1UL << 0x02) | (1UL << 0x03) | (1UL << 0x0A) | (1UL << 0x04) | (1UL << 0x0C) | (1UL << 0x05);
    Cam.Format[0].FourCC = WINUSB_FCC_YUY2;
    Cam.Format[0].BitsPerPixel = 16;
    Cam.Format[0].NumFrames = 2;
    Cam.Format[0].Frame[0].Width = 64;
    Cam.Format[0].Frame[0].Height = 48;
    Cam.Format[0].Frame[0].MaxFrameSize = 64 * 48 * 2;
    Cam.Format[0].Frame[0].NumIntervals = 2;
    Cam.Format[0].Frame[0].Interval[0] = 333333;
    Cam.Format[0].Frame[0].Interval[1] = 666666;
    Cam.Format[0].Frame[1].Width = 32;
    Cam.Format[0].Frame[1].Height = 24;
    Cam.Format[0].Frame[1].MaxFrameSize = 32 * 24 * 2;
    Cam.Format[0].Frame[1].NumIntervals = 1;
    Cam.Format[0].Frame[1].Interval[0] = 333333;
    Cam.Format[1].FourCC = WINUSB_FCC_MJPG;
    Cam.Format[1].NumFrames = 1;
    Cam.Format[1].Frame[0].Width = 64;
    Cam.Format[1].Frame[0].Height = 48;
    Cam.Format[1].Frame[0].MaxFrameSize = 4000;
    Cam.Format[1].Frame[0].NumIntervals = 1;
    Cam.Format[1].Frame[0].Interval[0] = 500000;
}

/* the expected table: 0 RGB24 64x48, 1 YUY2 64x48, 2 RGB24 32x24, 3 YUY2 32x24, 4 MJPG 64x48 */
#define RGB64   (192UL * 48)
#define YUY64   (64UL * 48 * 2)

static KS_DATAFORMAT_VIDEOINFOHEADER Fmt;

static PKSDATAFORMAT Format(const GUID *sub, ULONG comp, USHORT bits, LONG w, LONG h, ULONG size, LONGLONG interval)
{
    memset(&Fmt, 0, sizeof(Fmt));
    Fmt.DataFormat.FormatSize = sizeof(Fmt);
    Fmt.DataFormat.SampleSize = size;
    Fmt.DataFormat.MajorFormat = TypeVideo;
    Fmt.DataFormat.SubFormat = *sub;
    Fmt.DataFormat.Specifier = VideoInfo;
    Fmt.VideoInfoHeader.AvgTimePerFrame = interval;
    Fmt.VideoInfoHeader.bmiHeader.biSize = sizeof(KS_BITMAPINFOHEADER);
    Fmt.VideoInfoHeader.bmiHeader.biWidth = w;
    Fmt.VideoInfoHeader.bmiHeader.biHeight = h;
    Fmt.VideoInfoHeader.bmiHeader.biPlanes = 1;
    Fmt.VideoInfoHeader.bmiHeader.biBitCount = bits;
    Fmt.VideoInfoHeader.bmiHeader.biCompression = comp;
    Fmt.VideoInfoHeader.bmiHeader.biSizeImage = size;
    return &Fmt.DataFormat;
}

static PORT_CONFIGURATION_INFORMATION Ci;

/* a new device: its extension as the class gives it, zeroed */
static void NewDevice(void)
{
    int id;
    /* every thread of the last device ended; one left is a failure, and is
       not run again, since its storage goes now */
    for (id = 1; id < TX_MAX; id++) {
        if (Co[id].Used && !Co[id].Ended) {
            Check(0, "every thread of the last device ended", __LINE__);
            Co[id].Used = 0;
        }
    }
    free(Ext);
    Poisoned = PoisonSeen = 0;
    ExtSize = Init.DeviceExtensionSize;
    Ext = (UCHAR *)calloc(1, ExtSize);
    memset(&Stream, 0, sizeof(Stream));
    Stream.HwDeviceExtension = Ext;
}

static TSRB *Initialize(void)
{
    TSRB *r = NewSrb(SRB_INITIALIZE_DEVICE);
    memset(&Ci, 0, sizeof(Ci));
    Ci.HwDeviceExtension = Ext;
    Ci.ClassDeviceObject = &Fdo;
    Ci.PhysicalDeviceObject = &Pdo;
    r->S.CommandData.ConfigInfo = &Ci;
    Device(r);
    return r;
}

static TSRB *Open(const GUID *sub, ULONG comp, USHORT bits, LONG w, LONG h, ULONG size, LONGLONG interval)
{
    TSRB *r = NewSrb(SRB_OPEN_STREAM);
    r->S.StreamObject = &Stream;
    r->S.CommandData.OpenFormat = Format(sub, comp, bits, w, h, size, interval);
    Device(r);
    Wait(r, 50);
    return r;
}

static TSRB *State(KSSTATE st)
{
    TSRB *r = NewSrb(SRB_SET_STREAM_STATE);
    r->S.CommandData.StreamState = st;
    Control(r);
    Wait(r, 50);
    return r;
}

#define RD_PLAIN        0
#define RD_CANCELLED    1   /* its IRP cancelled before it is sent */
#define RD_MAPPED       2   /* its MDL mapped already */
#define RD_CHAINED      3   /* a second MDL after the first */
#define RD_MDL_SHORT    4   /* the MDL shorter than the extent */
#define RD_CANCEL_MAP   5   /* its IRP cancelled while it is mapped */

static TSRB *ReadAs(ULONG extent, int kind)
{
    TSRB *r = NewSrb(SRB_READ_DATA);
    r->Buf = (UCHAR *)malloc(extent + 16);
    memset(r->Buf, 0xEE, extent + 16);
    r->Hdr.H.Size = sizeof(r->Hdr);
    r->Hdr.H.FrameExtent = extent;
    r->Mdl.ByteCount = kind == RD_MDL_SHORT ? extent - 1 : extent;
    r->Mdl.Pages = r->Buf;
    if (kind == RD_MAPPED) {
        r->Mdl.MdlFlags = MDL_MAPPED_TO_SYSTEM_VA;
        r->Mdl.MappedSystemVa = r->Buf;
        r->Mdl.Pages = NULL;
    }
    if (kind == RD_CHAINED) r->Mdl.Next = &r->Mdl2;
    r->Irp.MdlAddress = &r->Mdl;
    r->Irp.Cancel = (BOOLEAN)(kind == RD_CANCELLED);
    if (kind == RD_CANCEL_MAP) CancelOnMap = &r->Irp;
    r->S.Irp = &r->Irp;
    r->S.NumberOfBuffers = 1;
    r->S.CommandData.DataBufferArray = &r->Hdr.H;
    Data(r);
    return r;
}

static TSRB *Read(ULONG extent)
{
    return ReadAs(extent, RD_PLAIN);
}

static LONG PropPa2;            /* the next property request's Value2 */

static TSRB *Prop(int set, ULONG id, LONG value, ULONG flags, ULONG size)
{
    TSRB *r = NewSrb(set ? SRB_SET_DEVICE_PROPERTY : SRB_GET_DEVICE_PROPERTY);
    r->Pa.Property.Set = ProcAmp;
    r->Pa.Property.Id = id;
    r->Pa.Property.Flags = set ? KSPROPERTY_TYPE_SET : KSPROPERTY_TYPE_GET;
    r->Pa.Value = value;
    r->Pa.Flags = flags;
    r->Pa2 = PropPa2;
    r->Spd.Property = &r->Pa.Property;
    r->Spd.PropertySetID = 0;
    r->Spd.PropertyInfo = &r->Pa;
    r->Spd.PropertyInputSize = size;
    r->Spd.PropertyOutputSize = size;
    r->S.CommandData.PropertyInfo = &r->Spd;
    Device(r);
    return r;
}

static TSRB *Simple(SRB_COMMAND c)
{
    TSRB *r = NewSrb(c);
    r->S.StreamObject = &Stream;
    Device(r);
    return r;
}

static int AllBytes(const UCHAR *p, ULONG n, UCHAR v)
{
    ULONG i;
    for (i = 0; i < n; i++)
        if (p[i] != v) return 0;
    return 1;
}

/* the device up to its start completed: the start's result */
static TSRB *Start(void)
{
    TSRB *r;
    NewDevice();
    r = Initialize();
    Wait(r, 50);
    return r;
}

/* its uninitialize, run to its completion */
static TSRB *Stop(void)
{
    TSRB *r = Simple(SRB_UNINITIALIZE_DEVICE);
    Wait(r, 500);
    return r;
}

static void ResetCounts(void)
{
    HostCreates = HostDeletes = HostStarts = HostStops = 0;
    CoreStarts = CoreStops = CoreStartFail = Streaming = 0;
    CoreStopAsks = StopBusy = 0;
    StartFourCC = StartWidth = StartHeight = 0;
    BigUnsigned = 0;
    CreateFail = StartFail = NoFormats = ThreadFail = MapFail = 0;
    PoolFailAt = 0;
    Queued = 0;
    TimerArms = 0;
    TimerArmsAtHostStart = -1;
    ThreadObjWaits = HandleWaits = 0;
    ObRefsMade = ObRefFail = 0;
    ItemsSignalled = 0;
    JoinWaitFail = 0;
    StallItem = StallEnd = 0;
    CoreGone = 0;
}

/* ------------------------------------------------------------------ */
/* The cases                                                          */
/* ------------------------------------------------------------------ */

static void Registration(void)
{
    UNICODE_STRING path;
    DRIVER_OBJECT drv;
    memset(&path, 0, sizeof(path));
    EQ(DriverEntry(&drv, &path), STATUS_SUCCESS, "DriverEntry registers");
    EQ(Registered, 1, "registered once");
    CHECK(AwImages == 1 && AwDriver == &drv, "the driver object given to the adapter for the image's hold");
    EQ(Init.HwInitializationDataSize, sizeof(HW_INITIALIZATION_DATA), "the registration's size");
    CHECK(Init.HwReceivePacket && Init.HwCancelPacket && Init.HwRequestTimeoutHandler, "the request, cancel and timeout entries");
    CHECK(Init.HwInterrupt == NULL, "no interrupt");
    EQ(Init.TurnOffSynchronization, FALSE, "the class's synchronization on");
    CHECK(Init.DeviceExtensionSize >= sizeof(UVFLOW), "a device extension that holds the policy");
}

static void StartFailures(void)
{
    TSRB *r;
    int which;
    for (which = 0; which < 6; which++) {
        ResetCounts();
        Wdm110 = which & 1;
        if (which == 0) CreateFail = 1;
        if (which == 1) StartFail = 1;
        if (which == 2) NoFormats = 1;
        if (which == 3) ThreadFail = 1;
        if (which == 4) PoolFailAt = 1;     /* the camera's copy */
        if (which == 5) PoolFailAt = 2;     /* the stage */
        r = Start();
        EQ(r->Completed, 1, "a failed start completed");
        CHECK(!NT_SUCCESS(r->St), "a failed start completed with its failure");
        EQ(r->InHighAtDone, 1, "a failed start completed by the LowToHigh step");
        EQ(TimerArms, 0, "no class timer after a failed start");
        EQ(HostCreates, HostDeletes, "the host made is deleted");
        EQ(HostStarts, HostStops, "the host started is stopped");
        EQ(r->ThreadEndedAtDone, 1, "the private thread ended when the failed start completes");
        EQ(ItemsSignalled, which == 3 ? 1 : 2, "the start's item signalled its end, and the join's item where a thread was made");
        EQ(Pool, 0, "everything made undone");
        EQ(ObRefs, 0, "no thread object kept");
        EQ(HandlesOpen, 0, "no thread handle kept");
        if (which == 0) EQ(r->St, STATUS_INSUFFICIENT_RESOURCES, "no host: no memory");
        if (which == 1) EQ(r->St, STATUS_UNSUCCESSFUL, "a host not started");
        if (which == 2) EQ(r->St, STATUS_NOT_SUPPORTED, "a camera with no format to offer");
        if (which == 3) EQ(r->St, STATUS_INSUFFICIENT_RESOURCES, "no thread");
        if (which == 3) EQ(HostCreates, 0, "no host without a thread");
        /* the uninitialize of a device that never started succeeds at once */
        Poison = 0;
        {
            TSRB *u = Simple(SRB_UNINITIALIZE_DEVICE);
            EQ(u->Completed, 1, "an uninitialize after a failed start completed at once");
            EQ(u->St, STATUS_SUCCESS, "with success");
        }
        PrivTx = 0;
    }
    ResetCounts();
}

static ULONG StreamFormats;
static PKSDATAFORMAT *HeldRanges;   /* the class keeps the stream information it was given */

static void StartAndInfo(int wdm110, int lowAtApc)
{
    TSRB *r, *info, *ix;
    HW_STREAM_DESCRIPTOR desc;
    PKS_DATAFORMAT_VIDEOINFOHEADER out;
    STREAM_DATA_INTERSECT_INFO ii;
    KS_DATARANGE_VIDEO range;
    ULONG need;
    const KSPROPERTY_ITEM *it;
    const KSPROPERTY_STEPPING_LONG *st;
    ResetCounts();
    Wdm110 = wdm110;
    LowIrql = lowAtApc;
    r = Start();
    EQ(r->Completed, 1, "the start completed");
    EQ(r->St, STATUS_SUCCESS, "the start succeeded");
    EQ(r->InHighAtDone, 1, "the start completed by the LowToHigh step, not by the timer");
    EQ(TimerArmsAtHostStart, 0, "no class timer armed before the host's start");
    EQ(TimerArms, 1, "the class timer armed once the start succeeded");
    EQ(HostStarts, 1, "the WDM host started once");
    CHECK(Builds > 0, "the formats built at the start");
    EQ(r->TimerArmsAtDone, 1, "the class timer armed in the step that completes the start");
    EQ(BuildStage, 0x400000, "the staging bound of 4 MiB");
    EQ(PcInits > 0, 1, "the controls read at the start");
    EQ(ObRefs, wdm110 ? 1 : 0, "the thread object referenced only where WDM 1.10 is available");
    EQ(HandlesOpen, wdm110 ? 0 : 1, "the thread's handle closed where its object is waited on, else kept for the join");
    CHECK(PrivTx != 0 && !Co[PrivTx].Ended, "the private thread runs");

    info = NewSrb(SRB_GET_STREAM_INFO);
    memset(&desc, 0, sizeof(desc));
    info->S.CommandData.StreamBuffer = &desc;
    Device(info);
    EQ(info->St, STATUS_SUCCESS, "the stream information");
    EQ(desc.StreamHeader.NumberOfStreams, 1, "one stream");
    CHECK(desc.StreamHeader.Topology && desc.StreamHeader.Topology->CategoriesCount == 2 &&
        !memcmp(&desc.StreamHeader.Topology->Categories[0], &CatVideo, sizeof(GUID)) &&
        !memcmp(&desc.StreamHeader.Topology->Categories[1], &CatCapture, sizeof(GUID)), "the video and capture categories");
    CHECK(desc.StreamInfo.Name && !memcmp(desc.StreamInfo.Name, &PinCapture, sizeof(GUID)), "the capture pin");
    EQ(desc.StreamInfo.DataFlow, KSPIN_DATAFLOW_OUT, "a capture pin flows out");
    EQ(desc.StreamInfo.NumberOfPossibleInstances, 1, "one stream at a time");
    StreamFormats = desc.StreamInfo.NumberOfFormatArrayEntries;
    HeldRanges = desc.StreamInfo.StreamFormatsArray;
    EQ(StreamFormats, 5, "five formats: RGB24 and YUY2 of two frames, MJPEG of one");
    out = (PKS_DATAFORMAT_VIDEOINFOHEADER)0;
    {
        PKS_DATARANGE_VIDEO r0 = (PKS_DATARANGE_VIDEO)desc.StreamInfo.StreamFormatsArray[0];
        PKS_DATARANGE_VIDEO r1 = (PKS_DATARANGE_VIDEO)desc.StreamInfo.StreamFormatsArray[1];
        PKS_DATARANGE_VIDEO r4 = (PKS_DATARANGE_VIDEO)desc.StreamInfo.StreamFormatsArray[4];
        CHECK(!memcmp(&r0->DataRange.SubFormat, &SubRgb24, sizeof(GUID)) &&
            r0->VideoInfoHeader.bmiHeader.biCompression == KS_BI_RGB &&
            r0->VideoInfoHeader.bmiHeader.biBitCount == 24 &&
            r0->VideoInfoHeader.bmiHeader.biSizeImage == RGB64 &&
            r0->VideoInfoHeader.bmiHeader.biHeight == 48, "RGB24 first, bottom-up, its stride times height");
        CHECK(!memcmp(&r1->DataRange.SubFormat, &SubYuy2, sizeof(GUID)) &&
            r1->VideoInfoHeader.bmiHeader.biBitCount == 16 &&
            r1->VideoInfoHeader.bmiHeader.biSizeImage == YUY64, "YUY2 after it");
        EQ(r1->ConfigCaps.MinFrameInterval, 333333, "the frame's shortest interval");
        EQ(r1->ConfigCaps.MaxFrameInterval, 666666, "the frame's longest interval");
        EQ(r1->VideoInfoHeader.AvgTimePerFrame, 333333, "the format's interval the shortest");
        EQ(r1->DataRange.FormatSize, sizeof(KS_DATARANGE_VIDEO), "a video range");
        CHECK(!memcmp(&r4->DataRange.SubFormat, &SubMjpg, sizeof(GUID)) && !r4->bFixedSizeSamples &&
            r4->VideoInfoHeader.bmiHeader.biSizeImage == 4000, "MJPEG last, its largest frame");
        CHECK(r1->bFixedSizeSamples, "raw formats of fixed size");
    }
    EQ(desc.StreamInfo.NumStreamPropArrayEntries, 2, "the framing and the dropped frames");
    EQ(desc.StreamHeader.NumDevPropArrayEntries, 1, "one device property set");
    CHECK(!memcmp(desc.StreamHeader.DevicePropertiesArray->Set, &ProcAmp, sizeof(GUID)), "the VideoProcAmp set");
    EQ(desc.StreamHeader.DevicePropertiesArray->PropertiesCount, 6, "the camera's six controls");
    it = desc.StreamHeader.DevicePropertiesArray->PropertyItem;
    EQ(it[0].PropertyId, 0, "brightness first");
    EQ(it[2].PropertyId, 7, "white balance");
    EQ(it[3].PropertyId, 9, "gain at the later kits' number");
    EQ(it[1].MinData, sizeof(KSPROPERTY_VIDEOPROCAMP_S), "the property's data");
    CHECK(it[1].GetPropertyHandler && it[1].SetPropertyHandler, "got and set");
    CHECK(it[1].Values && it[1].Values->MembersListCount == 2, "a range and a default");
    st = (const KSPROPERTY_STEPPING_LONG *)it[1].Values->MembersList[0].Members;
    EQ(it[1].Values->MembersList[0].MembersHeader.MembersFlags, KSPROPERTY_MEMBER_STEPPEDRANGES, "a stepped range");
    EQ(st->SteppingDelta, 2, "contrast's step from the map");
    EQ(st->Bounds.SignedMinimum, -20, "its minimum");
    EQ(st->Bounds.SignedMaximum, 101, "its maximum");
    EQ(*(const LONG *)it[1].Values->MembersList[1].Members, 1, "its default");
    EQ(it[1].Values->MembersList[1].MembersHeader.Flags, KSPROPERTY_MEMBER_FLAG_DEFAULT, "marked the default");
    {
        /* every control's range and default, from the map's table row */
        static const int row[6] = { 0, 1, 6, 7, 8, 9 };
        int k;
        for (k = 0; k < 6; k++) {
            const KSPROPERTY_VALUES *v = it[k].Values;
            const KSPROPERTY_MEMBERSLIST *ml;
            const KSPROPERTY_STEPPING_LONG *sk;
            if (!v || v->MembersListCount != 2 || !v->MembersList || !v->MembersList[0].Members ||
                !v->MembersList[1].Members) {
                CHECK(0, "each control's two member lists");
                continue;
            }
            ml = v->MembersList;
            sk = (const KSPROPERTY_STEPPING_LONG *)ml[0].Members;
            CHECK(it[k].PropertyId == PcTable[row[k]].Prop &&
                !memcmp(&v->PropTypeSet.Set, &GeneralType, sizeof(GUID)) && v->PropTypeSet.Id == 3 &&
                ml[0].MembersHeader.MembersFlags == KSPROPERTY_MEMBER_STEPPEDRANGES &&
                ml[0].MembersHeader.MembersSize == sizeof(KSPROPERTY_STEPPING_LONG) &&
                ml[0].MembersHeader.MembersCount == (ULONG)(row[k] == 8 ? 2 : 1) && ml[0].MembersHeader.Flags == 0 &&
                ml[1].MembersHeader.MembersFlags == KSPROPERTY_MEMBER_VALUES &&
                ml[1].MembersHeader.MembersSize == sizeof(LONG) && ml[1].MembersHeader.MembersCount == (ULONG)(row[k] == 8 ? 2 : 1) &&
                ml[1].MembersHeader.Flags == KSPROPERTY_MEMBER_FLAG_DEFAULT &&
                sk->SteppingDelta == (ULONG)(row[k] + 1) && sk->Bounds.SignedMinimum == -10 * (row[k] + 1) &&
                sk->Bounds.SignedMaximum == 100 + row[k] && *(const LONG *)ml[1].Members == row[k],
                "each control's number, its value type, its stepped range and its default, each list's header");
            CHECK(it[k].MinData == (row[k] == 8 ? sizeof(KSPROPERTY_VIDEOPROCAMP_S) + sizeof(LONG) :
                                    sizeof(KSPROPERTY_VIDEOPROCAMP_S)) && it[k].MinProperty == it[k].MinData,
                  "each control's data: S2's for component, S's for the others");
            CHECK((it[k].SetPropertyHandler != NULL) == (row[k] != 9), "a set offered but where the map gives no mode");
        }
        /* white balance component: red's range and default, then blue's (question 1067) */
        if (it[4].Values && it[4].Values->MembersListCount == 2) {
            const KSPROPERTY_MEMBERSLIST *ml = it[4].Values->MembersList;
            const KSPROPERTY_STEPPING_LONG *sk = (const KSPROPERTY_STEPPING_LONG *)ml[0].Members;
            const LONG *df = (const LONG *)ml[1].Members;
            CHECK(ml[0].MembersHeader.MembersCount == 2 && ml[1].MembersHeader.MembersCount == 2 &&
                  sk[0].SteppingDelta == 9 && sk[0].Bounds.SignedMinimum == -90 && sk[0].Bounds.SignedMaximum == 108 &&
                  sk[1].SteppingDelta == 50 && sk[1].Bounds.SignedMinimum == 51 && sk[1].Bounds.SignedMaximum == 52 &&
                  df[0] == 8 && df[1] == 53, "component: two stepped ranges and two defaults, red's first");
        } else CHECK(0, "component's member lists");
    }

    /* the intersection */
    memset(&range, 0, sizeof(range));
    range.DataRange.FormatSize = sizeof(range);
    range.DataRange.MajorFormat = TypeVideo;
    range.DataRange.SubFormat = SubYuy2;
    range.DataRange.Specifier = VideoInfo;
    range.VideoInfoHeader.bmiHeader.biWidth = 32;
    range.VideoInfoHeader.bmiHeader.biHeight = 24;
    range.VideoInfoHeader.bmiHeader.biCompression = 0x32595559;
    memset(&ii, 0, sizeof(ii));
    ii.DataRange = &range.DataRange;
    ii.DataFormatBuffer = &need;
    ii.SizeOfDataFormatBuffer = sizeof(ULONG);
    ix = NewSrb(SRB_GET_DATA_INTERSECTION);
    ix->S.CommandData.IntersectInfo = &ii;
    Device(ix);
    EQ(ix->St, STATUS_SUCCESS, "the size asked");
    EQ(need, sizeof(KS_DATAFORMAT_VIDEOINFOHEADER), "the size of a video format");
    out = (PKS_DATAFORMAT_VIDEOINFOHEADER)calloc(1, sizeof(*out));
    ii.DataFormatBuffer = out;
    ii.SizeOfDataFormatBuffer = sizeof(*out);
    ix = NewSrb(SRB_GET_DATA_INTERSECTION);
    ix->S.CommandData.IntersectInfo = &ii;
    Device(ix);
    EQ(ix->St, STATUS_SUCCESS, "the intersection");
    CHECK(out->VideoInfoHeader.bmiHeader.biWidth == 32 && out->DataFormat.SampleSize == 32 * 24 * 2, "the YUY2 32x24 format");
    ii.SizeOfDataFormatBuffer = sizeof(*out) - 1;
    ix = NewSrb(SRB_GET_DATA_INTERSECTION);
    ix->S.CommandData.IntersectInfo = &ii;
    Device(ix);
    EQ(ix->St, STATUS_BUFFER_TOO_SMALL, "a format buffer too small");
    range.VideoInfoHeader.bmiHeader.biWidth = 33;
    ii.SizeOfDataFormatBuffer = sizeof(*out);
    ix = NewSrb(SRB_GET_DATA_INTERSECTION);
    ix->S.CommandData.IntersectInfo = &ii;
    Device(ix);
    EQ(ix->St, STATUS_NO_MATCH, "a size the camera has not");
    free(out);
}

static void Streams(void)
{
    TSRB *op, *rd, *rd2, *st, *pr, *sp;
    UCHAR v;
    int startsBefore, i;

    /* reads refused before the open's RUN */
    op = Open(&SubYuy2, 0x32595559, 16, 64, 48, YUY64, 666666);
    EQ(op->St, STATUS_SUCCESS, "the YUY2 64x48 stream opened");
    CHECK(Stream.ReceiveDataPacket && Stream.ReceiveControlPacket, "the stream's entries set");
    EQ(Stream.StreamHeaderMediaSpecific, sizeof(KS_FRAME_INFO), "a KS_FRAME_INFO after each header");
    sp = NewSrb(SRB_SET_DATA_FORMAT);
    sp->S.CommandData.OpenFormat = Format(&SubYuy2, 0x32595559, 16, 64, 48, YUY64, 0);
    Control(sp);
    EQ(sp->St, STATUS_SUCCESS, "the open format set again");
    sp = NewSrb(SRB_SET_DATA_FORMAT);
    sp->S.CommandData.OpenFormat = Format(&SubRgb24, KS_BI_RGB, 24, 64, 48, RGB64, 0);
    Control(sp);
    EQ(sp->St, STATUS_NOT_SUPPORTED, "no change of format while open");
    sp = NewSrb(SRB_PROPOSE_DATA_FORMAT);
    sp->S.CommandData.OpenFormat = Format(&SubRgb24, KS_BI_RGB, 24, 64, 48, 0, 0);
    Control(sp);
    EQ(sp->St, STATUS_SUCCESS, "an RGB24 format proposed, its size left 0");
    sp = NewSrb(SRB_PROPOSE_DATA_FORMAT);
    sp->S.CommandData.OpenFormat = Format(&SubYuy2, 0x32595559, 16, 64, 48, YUY64 + 2, 0);
    Control(sp);
    EQ(sp->St, STATUS_NO_MATCH, "a size not the frame's");
    sp = NewSrb(SRB_PROPOSE_DATA_FORMAT);
    sp->S.CommandData.OpenFormat = Format(&SubYuy2, 0x32595559, 16, 64, -48, YUY64, 0);
    Control(sp);
    EQ(sp->St, STATUS_NO_MATCH, "a top-down height refused");

    rd = Read(YUY64);
    Advance(30);
    EQ(rd->Completed, 1, "a read in STOP completed at once");
    EQ(rd->St, STATUS_DEVICE_NOT_READY, "refused not ready");

    st = State(KSSTATE_PAUSE);
    EQ(st->St, STATUS_SUCCESS, "PAUSE");
    st = State(KSSTATE_RUN);
    EQ(st->St, STATUS_SUCCESS, "RUN");

    /* a read held, mapped, filled from a frame */
    rd = Read(YUY64);
    Advance(40);
    EQ(rd->Completed, 0, "a read held while no frame comes");
    EQ(Maps, 1, "its buffer mapped");
    EQ(CoreStarts, 1, "the camera started by the first read");
    EQ(LastStart.Format, 0, "the YUY2 format");
    EQ(LastStart.Frame, 0, "its 64x48 frame");
    EQ(LastStart.Interval, 666666, "the interval the open asked");
    Frame(1, WINUSB_FCC_YUY2, 64, 48, YUY64, 0);
    Wait(rd, 30);
    EQ(rd->St, STATUS_SUCCESS, "the read completed with the frame");
    EQ(rd->S.ActualBytesTransferred, YUY64, "its bytes");
    EQ(rd->Hdr.H.DataUsed, YUY64, "the header's bytes");
    CHECK(AllBytes(rd->Buf, YUY64, 1) && rd->Buf[YUY64] == 0xEE, "the frame copied, nothing past it");
    EQ(rd->Hdr.F.PictureNumber, 1, "the first picture");
    EQ(rd->Hdr.F.DropCount, 0, "no drop");
    EQ(rd->Hdr.F.ExtendedHeaderSize, sizeof(KS_FRAME_INFO), "the frame information");
    EQ((long)rd->Hdr.H.Duration, (long)CommitInterval, "its duration the camera's interval");
    EQ(rd->Hdr.H.OptionsFlags, KSSTREAM_HEADER_OPTIONSF_DURATIONVALID, "the duration valid");

    /* frames with an error, cut short, and missed */
    rd = Read(YUY64);
    Frame(2, WINUSB_FCC_YUY2, 64, 48, YUY64, 1);
    Advance(20);
    EQ(rd->Completed, 0, "a frame with an error not given");
    Frame(3, WINUSB_FCC_YUY2, 64, 48, YUY64, 2);
    Advance(20);
    EQ(rd->Completed, 0, "a frame cut short not given");
    Frame(6, WINUSB_FCC_YUY2, 64, 48, YUY64, 0);
    Wait(rd, 30);
    EQ(rd->St, STATUS_SUCCESS, "the next whole frame given");
    CHECK(AllBytes(rd->Buf, YUY64, 6), "frame 6");
    EQ(rd->Hdr.F.DropCount, 4, "two bad frames and two missed counted as drops");
    EQ(rd->Hdr.F.PictureNumber, 6, "the picture number counts the drops");
    Frame(7, WINUSB_FCC_YUY2, 64, 32, YUY64, 0);

    /* a read held across waits, then cancelled, its buffer untouched */
    rd = Read(YUY64);
    Advance(350);
    EQ(rd->Completed, 0, "a read held across the waits with no frame (question 895)");
    CancelSrb(rd);
    Wait(rd, 50);
    EQ(rd->St, STATUS_CANCELLED, "a read cancelled while it waits");
    EQ(rd->S.ActualBytesTransferred, 0, "with no bytes");
    CHECK(AllBytes(rd->Buf, YUY64, 0xEE), "its buffer not touched");

    /* a property while a read waits */
    rd = Read(YUY64);
    Advance(30);
    pr = Prop(0, 0, 0, 0, sizeof(KSPROPERTY_VIDEOPROCAMP_S));
    PcValue[0] = 42;
    Wait(pr, 60);
    EQ(pr->St, STATUS_SUCCESS, "brightness read while a read waits");
    EQ(pr->Pa.Value, 42, "its value");
    EQ(pr->Pa.Flags, UVDPC_FLAGS_MANUAL, "manual");
    EQ(pr->S.ActualBytesTransferred, sizeof(KSPROPERTY_VIDEOPROCAMP_S), "its size");
    EQ(rd->Completed, 0, "the read still held");
    Frame(8, WINUSB_FCC_YUY2, 64, 48, YUY64, 0);
    Wait(rd, 30);
    EQ(rd->St, STATUS_SUCCESS, "the read given the next frame after the property");
    CHECK(AllBytes(rd->Buf, YUY64, 8), "frame 8");
    pr = Prop(1, 1, -5, UVDPC_FLAGS_MANUAL, sizeof(KSPROPERTY_VIDEOPROCAMP_S));
    Wait(pr, 60);
    EQ(pr->St, STATUS_SUCCESS, "contrast set");
    EQ(PcValue[1], -5, "through the map");
    EQ(PcSetFlags, UVDPC_FLAGS_MANUAL, "its flags passed");
    pr = Prop(0, 2, 0, 0, sizeof(KSPROPERTY_VIDEOPROCAMP_S));
    EQ(pr->Completed, 1, "hue, which the camera lacks, refused at once");
    EQ(pr->St, STATUS_NOT_SUPPORTED, "not supported");
    pr = Prop(0, 0, 0, 0, sizeof(KSPROPERTY_VIDEOPROCAMP_S) - 1);
    EQ(pr->St, STATUS_BUFFER_TOO_SMALL, "a property buffer too small");
    PcStatus = RDCUCL_E_STALL;
    pr = Prop(0, 9, 0, 0, sizeof(KSPROPERTY_VIDEOPROCAMP_S));
    Wait(pr, 60);
    EQ(pr->St, STATUS_UNSUCCESSFUL, "a control the camera refuses");
    PcStatus = RDCUCL_OK;
    pr = Prop(0, 1, 0, 0, sizeof(KSPROPERTY_VIDEOPROCAMP_S));
    PcValue[1] = 12;
    Wait(pr, 60);
    EQ(pr->St, STATUS_SUCCESS, "contrast read");
    CHECK(pr->Pa.Flags == UVDPC_FLAGS_AUTO && pr->Pa.Capabilities == (UVDPC_FLAGS_AUTO | UVDPC_FLAGS_MANUAL),
          "the map's flags and capabilities answered");
    pr = Prop(1, 1, 0, UVDPC_FLAGS_AUTO, sizeof(KSPROPERTY_VIDEOPROCAMP_S));
    Wait(pr, 60);
    CHECK(pr->St == STATUS_SUCCESS && PcSetFlags == UVDPC_FLAGS_AUTO, "an automatic set passed to the map");

    /* white balance component: KSPROPERTY_VIDEOPROCAMP_S2, Value1 red and Value2 blue */
    PcValue[12] = 0x123; PcValue2[12] = 0x456;
    pr = Prop(0, 12, 0, 0, sizeof(KSPROPERTY_VIDEOPROCAMP_S) + sizeof(LONG));
    Wait(pr, 60);
    CHECK(pr->St == STATUS_SUCCESS && pr->Pa.Value == 0x123 && pr->Pa2 == 0x456 &&
          pr->S.ActualBytesTransferred == sizeof(KSPROPERTY_VIDEOPROCAMP_S) + sizeof(LONG),
          "component read: red in Value1, blue in Value2, S2's size");
    pr = Prop(0, 12, 0, 0, sizeof(KSPROPERTY_VIDEOPROCAMP_S));
    EQ(pr->St, STATUS_BUFFER_TOO_SMALL, "component: a buffer of S's size too small");
    PropPa2 = 0x88;
    pr = Prop(1, 12, 0x77, UVDPC_FLAGS_MANUAL, sizeof(KSPROPERTY_VIDEOPROCAMP_S) + sizeof(LONG));
    PropPa2 = 0;
    Wait(pr, 60);
    CHECK(pr->St == STATUS_SUCCESS && PcValue[12] == 0x77 && PcValue2[12] == 0x88, "component set: both values passed");

    /* power line frequency: read; its set refused where the map gives no mode */
    PcValue[13] = 2;
    pr = Prop(0, 13, 0, 0, sizeof(KSPROPERTY_VIDEOPROCAMP_S));
    Wait(pr, 60);
    CHECK(pr->St == STATUS_SUCCESS && pr->Pa.Value == 2 && pr->Pa.Capabilities == 0, "power line read");
    {
        int sets = PcSets;
        pr = Prop(1, 13, 1, UVDPC_FLAGS_MANUAL, sizeof(KSPROPERTY_VIDEOPROCAMP_S));
        CHECK(pr->Completed == 1 && pr->St == STATUS_NOT_SUPPORTED && PcSets == sets,
              "a set of a control that cannot be set refused at once");
    }

    /* the stream's properties */
    pr = NewSrb(SRB_GET_STREAM_PROPERTY);
    pr->Kp.Id = KSPROPERTY_CONNECTION_ALLOCATORFRAMING;
    pr->Spd.Property = &pr->Kp;
    pr->Spd.PropertySetID = 0;
    pr->Spd.PropertyInfo = &pr->Fr;
    pr->Spd.PropertyOutputSize = sizeof(pr->Fr);
    pr->S.CommandData.PropertyInfo = &pr->Spd;
    Control(pr);
    EQ(pr->St, STATUS_SUCCESS, "the framing");
    EQ(pr->Fr.FrameSize, YUY64, "the open format's frame");
    EQ(pr->Fr.Frames, 3, "three frames");
    pr = NewSrb(SRB_GET_STREAM_PROPERTY);
    pr->Kp.Id = KSPROPERTY_DROPPEDFRAMES_CURRENT;
    pr->Spd.Property = &pr->Kp;
    pr->Spd.PropertySetID = 1;
    pr->Spd.PropertyInfo = &pr->Dr;
    pr->Spd.PropertyOutputSize = sizeof(pr->Dr);
    pr->S.CommandData.PropertyInfo = &pr->Spd;
    Control(pr);
    EQ(pr->St, STATUS_SUCCESS, "the dropped frames");
    EQ((long)pr->Dr.DropCount, 5, "four, and frame 7 of another size");
    EQ((long)pr->Dr.PictureNumber, 8, "three given and five dropped");

    /* the camera's start failing: reads fail until a stop */
    st = State(KSSTATE_STOP);
    EQ(st->St, STATUS_SUCCESS, "STOP");
    EQ(CoreStops, 1, "the camera stopped by STOP on the private thread");
    EQ(st->StreamingAtDone, 0, "before STOP completed");
    State(KSSTATE_RUN);
    CoreStartFail = 1;
    startsBefore = CoreStarts;
    rd = Read(YUY64);
    Wait(rd, 50);
    EQ(rd->St, STATUS_DEVICE_NOT_READY, "a read failed by the camera's start");
    rd = Read(YUY64);
    Wait(rd, 50);
    EQ(rd->St, STATUS_DEVICE_NOT_READY, "the next read too");
    EQ(CoreStarts, startsBefore + 1, "the start not tried again until a stop (question 924)");
    CoreStartFail = 0;
    State(KSSTATE_STOP);
    State(KSSTATE_RUN);

    /* the mapping refused: the core's MmMapLockedPages, a buffer too short */
    MapFail = 1;
    rd = Read(YUY64);
    Wait(rd, 50);
    EQ(rd->St, STATUS_INVALID_BUFFER_SIZE, "a buffer not mapped");
    MapFail = 0;
    rd = Read(YUY64 - 1);
    Wait(rd, 50);
    EQ(rd->St, STATUS_INVALID_BUFFER_SIZE, "a buffer too short for the frame");
    CHECK(AllBytes(rd->Buf, YUY64 - 1, 0xEE), "not touched");

    /* the core's frame call failing: that read fails, the next is filled */
    rd = Read(YUY64);
    Advance(30);
    CoreGone = 1;
    Frame(9, WINUSB_FCC_YUY2, 64, 48, YUY64, 0);
    Wait(rd, 30);
    EQ(rd->St, STATUS_DEVICE_NOT_READY, "a read the core's frame call fails (question 924)");
    CoreGone = 0;
    Queued = 0;
    rd = Read(YUY64);
    Advance(20);
    Frame(10, WINUSB_FCC_YUY2, 64, 48, YUY64, 0);
    Wait(rd, 30);
    EQ(rd->St, STATUS_SUCCESS, "the next read filled");

    /* the mapping: a read cancelled before it is mapped and while it is,
       a chained MDL, an MDL shorter than the extent, an MDL mapped already */
    i = Maps;
    rd = ReadAs(YUY64, RD_CANCELLED);
    Wait(rd, 50);
    EQ(rd->St, STATUS_CANCELLED, "a read whose IRP was cancelled before its mapping");
    CHECK(AllBytes(rd->Buf, YUY64, 0xEE), "not touched");
    rd = ReadAs(YUY64, RD_CANCEL_MAP);
    Wait(rd, 50);
    EQ(rd->St, STATUS_CANCELLED, "a read whose IRP was cancelled while it was mapped");
    CHECK(AllBytes(rd->Buf, YUY64, 0xEE), "not touched");
    rd = ReadAs(YUY64, RD_CHAINED);
    Wait(rd, 50);
    EQ(rd->St, STATUS_INVALID_BUFFER_SIZE, "a chained MDL refused");
    rd = ReadAs(YUY64, RD_MDL_SHORT);
    Wait(rd, 50);
    EQ(rd->St, STATUS_INVALID_BUFFER_SIZE, "an extent past its MDL refused");
    CHECK(AllBytes(rd->Buf, YUY64, 0xEE), "not touched");
    EQ(Maps, i + 2, "only the two whole buffers mapped");
    rd = ReadAs(YUY64, RD_MAPPED);
    Advance(20);
    Frame(11, WINUSB_FCC_YUY2, 64, 48, YUY64, 0);
    Wait(rd, 30);
    EQ(rd->St, STATUS_SUCCESS, "a read whose MDL was mapped already filled");
    CHECK(AllBytes(rd->Buf, YUY64, 11), "through its own mapping");
    EQ(Maps, i + 2, "its MDL not mapped again");

    /* the close stops the camera first, the stream running and a read held */
    rd = Read(YUY64);
    Advance(30);
    i = CoreStops;
    st = Simple(SRB_CLOSE_STREAM);
    Wait(st, 50);
    EQ(st->St, STATUS_SUCCESS, "the stream closed while running");
    EQ(rd->St, STATUS_CANCELLED, "a read held cancelled by the close");
    EQ(CoreStops, i + 1, "the camera stopped by the close on the private thread");
    EQ(st->StreamingAtDone, 0, "before the close completed");

    /* RGB24 converted from the camera's YUY2 */
    op = Open(&SubRgb24, KS_BI_RGB, 24, 64, 48, RGB64, 0);
    EQ(op->St, STATUS_SUCCESS, "the RGB24 stream opened");
    State(KSSTATE_RUN);
    rd = Read(RGB64);
    Advance(20);
    EQ(LastStart.Format, 0, "the camera started with its YUY2 format");
    EQ(LastStart.Interval, 0, "the fastest when the open asked none");
    Frame(20, WINUSB_FCC_YUY2, 64, 48, YUY64, 0);
    Wait(rd, 30);
    EQ(rd->St, STATUS_SUCCESS, "an RGB24 frame given");
    EQ(rd->S.ActualBytesTransferred, RGB64, "its stride times height");
    EQ(ConvSrc, YUY64, "converted from the camera's frame");
    EQ(ConvDst, RGB64, "into the read's room");
    CHECK(ConvW == 64 && ConvH == 48, "at its size");
    v = (UCHAR)(20 ^ 0xFF);
    CHECK(AllBytes(rd->Buf, RGB64, v), "the converted bytes");
    State(KSSTATE_STOP);
    st = Simple(SRB_CLOSE_STREAM);
    Wait(st, 50);

    /* MJPEG copied as it comes */
    op = Open(&SubMjpg, 0x47504A4D, 24, 64, 48, 4000, 500000);
    EQ(op->St, STATUS_SUCCESS, "the MJPEG stream opened");
    State(KSSTATE_RUN);
    rd = Read(4000);
    Advance(20);
    EQ(LastStart.Format, 1, "the MJPEG format");
    Frame(30, WINUSB_FCC_MJPG, 64, 48, 4001, 0);
    Advance(20);
    EQ(rd->Completed, 0, "an MJPEG frame larger than its largest not given");
    Frame(31, WINUSB_FCC_MJPG, 32, 24, 1000, 0);
    Advance(20);
    EQ(rd->Completed, 0, "an MJPEG frame of another size not given");
    Frame(32, WINUSB_FCC_MJPG, 64, 48, 1234, 0);
    Wait(rd, 30);
    EQ(rd->St, STATUS_SUCCESS, "an MJPEG frame given");
    EQ(rd->S.ActualBytesTransferred, 1234, "its own size");
    CHECK(AllBytes(rd->Buf, 1234, 32) && rd->Buf[1234] == 0xEE, "copied");

    /* power down and up while running */
    rd2 = Read(4000);
    Advance(20);
    st = NewSrb(SRB_CHANGE_POWER_STATE);
    st->S.CommandData.DeviceState = PowerDeviceD3;
    Device(st);
    Wait(st, 50);
    EQ(st->St, STATUS_SUCCESS, "powered down");
    EQ(rd2->St, STATUS_CANCELLED, "a read held cancelled by the power-down");
    EQ(Streaming, 0, "the camera stopped by it");
    st = NewSrb(SRB_CHANGE_POWER_STATE);
    st->S.CommandData.DeviceState = PowerDeviceD0;
    Device(st);
    Wait(st, 50);
    EQ(st->St, STATUS_SUCCESS, "powered up");
}

static void Removal(int wdm110, ULONG extent)
{
    TSRB *rd, *rm, *x, *u, *cl;
    int stopsBefore = HostStops;
    State(KSSTATE_RUN);
    rd = Read(extent);
    Advance(30);
    EQ(rd->Completed, 0, "a read held at the removal");
    rm = Simple(SRB_SURPRISE_REMOVAL);
    Wait(rm, 100);
    EQ(rm->St, STATUS_SUCCESS, "the surprise removal completed");
    EQ(rd->St, STATUS_CANCELLED, "a read held cancelled by the removal");
    EQ(HostStops, stopsBefore + 1, "the WDM host stopped on the private thread by the removal");
    EQ(rm->StreamingAtDone, 0, "the camera stopped before the removal completed");
    x = Read(extent);
    EQ(x->St, STATUS_DEVICE_REMOVED, "a read after the removal fails removed");
    x = NewSrb(SRB_SET_STREAM_STATE);
    x->S.CommandData.StreamState = KSSTATE_STOP;
    Control(x);
    EQ(x->St, STATUS_SUCCESS, "a state change after the removal succeeds at once");
    x = Prop(0, 0, 0, 0, sizeof(KSPROPERTY_VIDEOPROCAMP_S));
    EQ(x->St, STATUS_DEVICE_REMOVED, "a property after the removal");
    Poison = 0;
    u = Simple(SRB_UNINITIALIZE_DEVICE);
    Wait(u, 500);
    EQ(u->St, STATUS_SUCCESS, "the uninitialize completed");
    EQ(u->ThreadEndedAtDone, 1, "the private thread ended when the uninitialize completes");
    EQ(u->InHighAtDone, 1, "completed by the end's LowToHigh step");
    EQ(HostDeletes, 1, "the host deleted");
    EQ(ThreadObjWaits, IsNt && wdm110 && !ObRefFail ? 1 : 0,
        "the thread object waited on only where WDM 1.10 is available and referenced");
    EQ(HandleWaits, IsNt && (!wdm110 || ObRefFail) ? 1 : 0, "only NT waits on a kept handle");
    EQ(HandlesOpen, 0, "the thread's handle closed by the join");
    EQ(ObRefs, 0, "the thread object let go");
    CHECK(HeldRanges && HeldRanges[4]->FormatSize == sizeof(KS_DATARANGE_VIDEO),
        "the ranges the class was given still there after the uninitialize");
    Advance(50);
    EQ(TimerArmed, 0, "no timer after the last completion");
    /* the class reopened the queue: the client's close of its stream */
    cl = NewSrb(SRB_CLOSE_STREAM);
    cl->S.StreamObject = &Stream;
    Device(cl);
    EQ(cl->St, STATUS_SUCCESS, "the stream's close after the uninitialize succeeds");
    EQ(Pool, 0, "every allocation given back");
}

/* The camera's start answer differs from the opened entry (question 1119): the
   triggering read and every later read of the open fail at once, the core is
   stopped through its busy answer, and STOP then RUN tries again. Kind 0 a
   different format, 1 a different width, 2 a different height. */
static void MismatchOne(int kind)
{
    TSRB *rd, *st, *u;
    ResetCounts();
    Wdm110 = 1;
    LowIrql = 0;
    st = Start();
    EQ(st->St, STATUS_SUCCESS, "started for a mismatch");
    Open(&SubYuy2, 0x32595559, 16, 64, 48, YUY64, 0);
    State(KSSTATE_PAUSE);
    State(KSSTATE_RUN);

    if (kind == 0) StartFourCC = WINUSB_FCC_MJPG;
    else if (kind == 1) StartWidth = 32;
    else StartHeight = 24;
    StopBusy = 1;
    rd = Read(YUY64);
    Wait(rd, 60);
    EQ(rd->St, STATUS_DEVICE_NOT_READY, "a read whose camera answered another start fails at once");
    EQ(CoreStarts, 1, "the camera started");
    EQ(CoreStops, 1, "and stopped by the mismatch");
    EQ(CoreStopAsks, 2, "its stop asked twice: busy then OK");
    EQ(Streaming, 0, "the camera no longer streaming");

    /* every later read of the open fails too, with no second start */
    rd = Read(YUY64);
    Wait(rd, 60);
    EQ(rd->St, STATUS_DEVICE_NOT_READY, "every later read of the open fails");
    EQ(CoreStarts, 1, "no second start");

    /* STOP clears the latch; RUN and a matching answer stream again */
    st = State(KSSTATE_STOP);
    EQ(st->St, STATUS_SUCCESS, "STOP");
    StartFourCC = StartWidth = StartHeight = 0;
    State(KSSTATE_RUN);
    rd = Read(YUY64);
    Advance(30);
    EQ(rd->Completed, 0, "a read held while the matching camera starts");
    EQ(CoreStarts, 2, "the camera started again");
    Frame(1, WINUSB_FCC_YUY2, 64, 48, YUY64, 0);
    Wait(rd, 30);
    EQ(rd->St, STATUS_SUCCESS, "the read given the frame");
    EQ((long)rd->Hdr.H.Duration, (long)CommitInterval, "its duration the camera's committed interval");

    State(KSSTATE_STOP);
    u = Stop();
    EQ(u->St, STATUS_SUCCESS, "the uninitialize completed");
    EQ(Pool, 0, "every allocation given back");
}

static void Mismatch(void)
{
    MismatchOne(0);         /* a different format */
    MismatchOne(1);         /* a different width */
    MismatchOne(2);         /* a different height */
}

/* A stop or a power-down the core refuses while its recovery holds the
   stream (question 922): the teardown stays pending, the core's stop asked
   again, and it completes only once the camera is stopped. */
static void StopRefused(void)
{
    TSRB *rd, *st;
    int stops;
    ResetCounts();
    Wdm110 = 1;
    LowIrql = 0;
    st = Start();
    EQ(st->St, STATUS_SUCCESS, "started for a held stop");
    Open(&SubYuy2, 0x32595559, 16, 64, 48, YUY64, 0);
    State(KSSTATE_PAUSE);
    State(KSSTATE_RUN);
    rd = Read(YUY64);
    Advance(30);
    EQ(rd->Completed, 0, "a read held while the camera runs");
    stops = CoreStops;
    CoreStopAsks = 0;
    StopBusy = 20;
    st = State(KSSTATE_STOP);       /* 50 ms of asks, all refused */
    EQ(st->Completed, 0, "a stop the core's recovery holds stayed pending");
    CHECK(CoreStopAsks >= 3, "the core's stop asked again while it held the stream");
    EQ(Streaming, 1, "the camera still streaming while the stop was held");
    StopBusy = 0;
    Wait(st, 100);
    EQ(st->Completed, 1, "STOP completed once the core took its stop");
    EQ(st->St, STATUS_SUCCESS, "with success");
    EQ(CoreStops, stops + 1, "the camera stopped once");
    EQ(st->StreamingAtDone, 0, "before STOP completed");
    EQ(rd->St, STATUS_CANCELLED, "the read held cancelled by the stop");

    /* a power-down held the same way */
    State(KSSTATE_RUN);
    rd = Read(YUY64);
    Advance(30);
    EQ(rd->Completed, 0, "a read held again");
    StopBusy = 15;
    st = NewSrb(SRB_CHANGE_POWER_STATE);
    st->S.CommandData.DeviceState = PowerDeviceD3;
    Device(st);
    Advance(40);
    EQ(st->Completed, 0, "a power-down the core's recovery holds stayed pending");
    EQ(Streaming, 1, "the camera still streaming while it was held");
    StopBusy = 0;
    Wait(st, 100);
    EQ(st->Completed, 1, "the power-down completed once the core took its stop");
    EQ(st->St, STATUS_SUCCESS, "with success");
    EQ(st->StreamingAtDone, 0, "with the camera stopped before it completed");
    EQ(rd->St, STATUS_CANCELLED, "the read held cancelled");
    st = NewSrb(SRB_CHANGE_POWER_STATE);
    st->S.CommandData.DeviceState = PowerDeviceD0;
    Device(st);
    Wait(st, 300);
    EQ(st->St, STATUS_SUCCESS, "powered up");
    Poison = 0;
    st = Stop();
    EQ(st->St, STATUS_SUCCESS, "uninitialized after the held stops");
    EQ(HandlesOpen, 0, "no thread handle left open");
    PrivTx = 0;
}

/* The private thread held after its Exited event (question 894): the
   uninitialize waits for the thread itself, on its object or the handle the
   start kept, not a pause after the event. */
static void EndStall(int wdm110, int refFail)
{
    TSRB *r, *u;
    ResetCounts();
    Wdm110 = wdm110;
    LowIrql = wdm110 ? 0 : 1;
    ObRefFail = refFail;
    r = Start();
    EQ(r->St, STATUS_SUCCESS, "started for a held end");
    Open(&SubYuy2, 0x32595559, 16, 64, 48, YUY64, 0);
    EndGate.Signalled = 0;
    StallEnd = 1;
    u = Simple(SRB_UNINITIALIZE_DEVICE);
    Advance(60);
    EQ(u->Completed, 0, "the uninitialize not completed while the thread runs after its Exited event");
    StallEnd = 0;
    KeSetEvent(&EndGate, IO_NO_INCREMENT, FALSE);
    Wait(u, 500);
    EQ(u->Completed, 1, "the uninitialize completed once the thread ended");
    EQ(u->St, STATUS_SUCCESS, "with success");
    EQ(u->ThreadEndedAtDone, 1, "the private thread ended when it completes");
    EQ(HandlesOpen, 0, "the thread's handle closed by the join");
    EQ(ObRefs, 0, "the thread object let go");
    EQ(Pool, 0, "every allocation given back");
    PrivTx = 0;
}

/* On 9x the thread may still be in the kernel terminator when the
   last request completes. Exercise both exits at each reported level. */
static void VmmEnd(int wdm110, int failStart)
{
    TSRB *r;
    int early = !wdm110 && !failStart;
    int before = RetryStalls;

    ResetCounts();
    IsNt = 0;
    Wdm110 = wdm110;
    LowIrql = 1;
    if (!failStart) {
        EarlyJobWait = early;
        r = Start();
        if (early) {
            Advance(1);
            CHECK(!EarlyJobWait && RetryStalls == before + 1,
                  "early video job wait: retry before using the job slot");
            EarlyJobWait = 0;
        }
        EQ(r->St, STATUS_SUCCESS, "9x started");
        EQ(HandlesOpen, 0, "9x closes the creation handle before the join");
    }
    StallEnd = 1;
    EndGate.Signalled = 0;
    if (failStart) {
        StartFail = 1;
        NewDevice();
        r = Initialize();
    } else {
        EarlyExitWait = early;
        ExitSignalGate.Signalled = 0;
        before = RetryStalls;
        r = Simple(SRB_UNINITIALIZE_DEVICE);
    }
    Advance(60);
    if (early) {
        CHECK(!EarlyExitWait && RetryStalls == before + 1,
              "early video exit wait: retry before accepting the exit fence");
        EarlyExitWait = 0;
        ExitSignalGate.Signalled = 1;
    }
    EQ(r->Completed, 1, "9x joins while the thread is in the kernel terminator");
    EQ(r->St, failStart ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS, "9x join status");
    EQ(r->ThreadEndedAtDone, 0, "9x join does not need the kernel terminator to return");
    EQ(HandleWaits, 0, "9x never waits on the creation handle");
    EQ(HandlesOpen, 0, "9x leaves no creation handle open");
    EQ(ObRefsMade, 0, "9x never references the thread object");
    EQ(ThreadObjWaits, 0, "9x never waits on the thread object");
    EQ(Pool, 0, "9x join releases all allocations");
    StallEnd = 0;
    KeSetEvent(&EndGate, IO_NO_INCREMENT, FALSE);
    Settle();
    PrivTx = 0;
    IsNt = 1;
}

/* The join's wait on the thread's handle refused once (question 894): the
   uninitialize is not completed until a join takes the thread's end, the
   handle kept and the join's item asked again. */
static void JoinRefused(void)
{
    TSRB *r, *u;
    ResetCounts();
    Wdm110 = 0;
    LowIrql = 1;            /* exercise Low at APC_LEVEL */
    JoinWaitFail = 1;       /* the join's first wait on the handle fails */
    r = Start();
    EQ(r->St, STATUS_SUCCESS, "started for a refused join");
    Open(&SubYuy2, 0x32595559, 16, 64, 48, YUY64, 0);
    u = Simple(SRB_UNINITIALIZE_DEVICE);
    Wait(u, 500);
    EQ(u->Completed, 1, "the uninitialize completed once the join took the thread's end");
    EQ(u->St, STATUS_SUCCESS, "with success");
    EQ(HandleWaits, 2, "the join's wait asked again after it failed");
    EQ(HandlesOpen, 0, "the thread's handle closed by the join");
    EQ(ObRefs, 0, "the thread object let go");
    EQ(Pool, 0, "every allocation given back");
    PrivTx = 0;
}

/* A failed start whose join's wait on the thread's handle is refused twice,
   the thread held after its Exited event: the failure is not answered until
   a join takes the thread's end, the join asked again after each refusal;
   then the handle closed and nothing kept. */
static void StartJoinRefused(void)
{
    TSRB *r, *u;
    ResetCounts();
    Wdm110 = 0;
    LowIrql = 1;            /* exercise Low at APC_LEVEL */
    StartFail = 1;          /* the thread made, the host not started */
    JoinWaitFail = 2;
    EndGate.Signalled = 0;
    StallEnd = 1;
    NewDevice();
    r = Initialize();
    Advance(60);
    EQ(r->Completed, 0, "a failed start not answered while its thread runs after its Exited event");
    StallEnd = 0;
    KeSetEvent(&EndGate, IO_NO_INCREMENT, FALSE);
    Wait(r, 500);
    EQ(r->Completed, 1, "the failed start completed once a join took the thread's end");
    EQ(r->St, STATUS_UNSUCCESSFUL, "with its failure");
    EQ(r->ThreadEndedAtDone, 1, "the private thread ended when the failed start completes");
    EQ(HandleWaits, 3, "the join's wait asked again after each refusal");
    EQ(HandlesOpen, 0, "the thread's handle closed by the join");
    EQ(ObRefs, 0, "no thread object kept");
    EQ(Pool, 0, "everything made undone");
    Poison = 0;
    u = Simple(SRB_UNINITIALIZE_DEVICE);
    EQ(u->Completed, 1, "the uninitialize after it completed at once");
    EQ(u->St, STATUS_SUCCESS, "with success");
    PrivTx = 0;
}

/* The start's item held after its signal: nothing of the image runs after
   it, so a failed start completes in the turn the signal is given, and no
   timed pause stands in for the item's return. */
static void BootStall(void)
{
    TSRB *r, *u;
    ResetCounts();
    Wdm110 = 1;
    LowIrql = 0;
    CreateFail = 1;             /* the start fails: no host */
    ItemGate.Signalled = 0;
    StallItem = 1;
    NewDevice();
    r = Initialize();
    EQ(r->Completed, 1, "a failed start completed in the turn its item signalled, no timed pause");
    EQ(r->St, STATUS_INSUFFICIENT_RESOURCES, "with its failure");
    EQ(ItemsSignalled, 2, "the start's and the join's items each signalled their end");
    StallItem = 0;
    KeSetEvent(&ItemGate, IO_NO_INCREMENT, FALSE);
    Settle();
    Poison = 0;
    u = Simple(SRB_UNINITIALIZE_DEVICE);
    EQ(u->Completed, 1, "the uninitialize after it completed at once");
    EQ(u->St, STATUS_SUCCESS, "with success");
    PrivTx = 0;
}

static void OrdinaryEnd(void)
{
    TSRB *u, *r;
    /* a start again after an uninitialize, on the same storage */
    ResetCounts();
    Wdm110 = 1;
    r = Start();
    EQ(r->St, STATUS_SUCCESS, "started");
    Open(&SubYuy2, 0x32595559, 16, 32, 24, 32 * 24 * 2, 0);
    State(KSSTATE_RUN);
    Poison = 0;
    u = Stop();
    EQ(u->St, STATUS_SUCCESS, "uninitialized with the stream open");
    r = Initialize();
    Wait(r, 50);
    EQ(r->St, STATUS_SUCCESS, "started again on the same storage");
    EQ(HostStarts, 2, "the host started again");
    Poison = 1;
    u = Stop();
    EQ(u->St, STATUS_SUCCESS, "uninitialized again");
    EQ(u->ThreadEndedAtDone, 1, "its private thread ended when it completes");
    EQ(HostDeletes, 2, "both hosts deleted");
    EQ(Pool, 0, "every allocation given back");
}

/* the other uncompressed formats (record 0044, section 20.5): a camera of
   NV12 at 64x48 and 32x24 and Y800 at 16x12, its table RGB24 and NV12 of
   each NV12 frame, then RGB24 and Y800; the native formats' subtypes and
   bit counts, a native frame copied and a frame of another format not
   given, RGB24 converted from NV12, the table's own code for RGB24 never
   taken from a subtype */
#define NV64    (64UL * 48 * 3 / 2)
static void OtherFormats(void)
{
    TSRB *r, *op, *rd, *st, *info;
    HW_STREAM_DESCRIPTOR desc;
    ResetCounts();
    PrivTx = 0;             /* the last case's thread ended */
    Wdm110 = 1;
    LowIrql = 0;
    MakeCamera();
    Cam.Format[0].FourCC = WINUSB_FCC_NV12;
    Cam.Format[0].BitsPerPixel = 12;
    Cam.Format[0].Frame[0].MaxFrameSize = NV64;
    Cam.Format[0].Frame[1].MaxFrameSize = 32 * 24 * 3 / 2;
    Cam.Format[1].FourCC = WINUSB_FCC_GREY;
    Cam.Format[1].BitsPerPixel = 8;
    Cam.Format[1].Frame[0].Width = 16;
    Cam.Format[1].Frame[0].Height = 12;
    Cam.Format[1].Frame[0].MaxFrameSize = 16 * 12;
    r = Start();
    EQ(r->St, STATUS_SUCCESS, "other formats: started");
    info = NewSrb(SRB_GET_STREAM_INFO);
    memset(&desc, 0, sizeof(desc));
    info->S.CommandData.StreamBuffer = &desc;
    Device(info);
    EQ(info->St, STATUS_SUCCESS, "other formats: the stream information");
    EQ(desc.StreamInfo.NumberOfFormatArrayEntries, 6, "other formats: six formats");
    if (desc.StreamInfo.NumberOfFormatArrayEntries == 6) {
        PKS_DATARANGE_VIDEO r0 = (PKS_DATARANGE_VIDEO)desc.StreamInfo.StreamFormatsArray[0];
        PKS_DATARANGE_VIDEO r1 = (PKS_DATARANGE_VIDEO)desc.StreamInfo.StreamFormatsArray[1];
        PKS_DATARANGE_VIDEO r5 = (PKS_DATARANGE_VIDEO)desc.StreamInfo.StreamFormatsArray[5];
        CHECK(!memcmp(&r0->DataRange.SubFormat, &SubRgb24, sizeof(GUID)) &&
            r0->VideoInfoHeader.bmiHeader.biCompression == KS_BI_RGB &&
            r0->VideoInfoHeader.bmiHeader.biBitCount == 24, "other formats: RGB24 first");
        CHECK(!memcmp(&r1->DataRange.SubFormat, &SubNv12, sizeof(GUID)) &&
            r1->VideoInfoHeader.bmiHeader.biCompression == 0x3231564E &&
            r1->VideoInfoHeader.bmiHeader.biBitCount == 12 &&
            r1->VideoInfoHeader.bmiHeader.biSizeImage == NV64 &&
            r1->DataRange.SampleSize == NV64 && r1->bFixedSizeSamples,
            "other formats: NV12 by its code's subtype, 12 bits, its frame's bytes");
        CHECK(!memcmp(&r5->DataRange.SubFormat, &SubY800, sizeof(GUID)) &&
            r5->VideoInfoHeader.bmiHeader.biCompression == 0x30303859 &&
            r5->VideoInfoHeader.bmiHeader.biBitCount == 8 &&
            r5->VideoInfoHeader.bmiHeader.biSizeImage == 16 * 12,
            "other formats: Y800 by its code's subtype, 8 bits");
    }

    op = Open(&SubNv12, 0x3231564E, 16, 64, 48, NV64, 0);
    CHECK(op->St != STATUS_SUCCESS, "other formats: NV12 with 16 bits refused");
    op = Open(&SubRgb3, 0x33424752, 24, 64, 48, RGB64, 0);
    CHECK(op->St != STATUS_SUCCESS, "other formats: the code RGB3 not taken from a subtype");
    op = Open(&SubNv12, KS_BI_RGB, 12, 64, 48, NV64, 0);
    CHECK(op->St != STATUS_SUCCESS, "other formats: a compression not the subtype's refused");

    /* NV12 copied as it comes */
    op = Open(&SubNv12, 0x3231564E, 12, 64, 48, NV64, 0);
    EQ(op->St, STATUS_SUCCESS, "other formats: the NV12 stream opened");
    State(KSSTATE_RUN);
    rd = Read(NV64);
    Advance(20);
    EQ(LastStart.Format, 0, "other formats: the camera started with its NV12 format");
    Frame(40, WINUSB_FCC_YUY2, 64, 48, NV64, 0);
    Advance(20);
    EQ(rd->Completed, 0, "other formats: a frame of another format not given");
    Frame(41, WINUSB_FCC_NV12, 64, 48, NV64, 0);
    Wait(rd, 30);
    EQ(rd->St, STATUS_SUCCESS, "other formats: an NV12 frame given");
    EQ(rd->S.ActualBytesTransferred, NV64, "other formats: its own bytes");
    CHECK(AllBytes(rd->Buf, NV64, 41) && rd->Buf[NV64] == 0xEE, "other formats: copied");
    State(KSSTATE_STOP);
    st = Simple(SRB_CLOSE_STREAM);
    Wait(st, 50);

    /* RGB24 converted from NV12 */
    op = Open(&SubRgb24, KS_BI_RGB, 24, 64, 48, RGB64, 0);
    EQ(op->St, STATUS_SUCCESS, "other formats: the RGB24 stream opened");
    State(KSSTATE_RUN);
    rd = Read(RGB64);
    Advance(20);
    Frame(42, WINUSB_FCC_NV12, 64, 48, NV64, 0);
    Wait(rd, 30);
    EQ(rd->St, STATUS_SUCCESS, "other formats: an RGB24 frame given");
    EQ(ConvFcc, WINUSB_FCC_NV12, "other formats: converted from NV12");
    EQ(ConvSrc, NV64, "other formats: the camera's frame");
    EQ(rd->S.ActualBytesTransferred, RGB64, "other formats: its stride times height");
    CHECK(AllBytes(rd->Buf, RGB64, (UCHAR)(42 ^ 0xFF)), "other formats: the converted bytes");
    State(KSSTATE_STOP);
    st = Simple(SRB_CLOSE_STREAM);
    Wait(st, 50);

    /* Y800 opened at its 8 bits */
    op = Open(&SubY800, 0x30303859, 8, 16, 12, 16 * 12, 0);
    EQ(op->St, STATUS_SUCCESS, "other formats: the Y800 stream opened");
    st = Simple(SRB_CLOSE_STREAM);
    Wait(st, 50);

    r = Stop();
    EQ(r->St, STATUS_SUCCESS, "other formats: uninitialized");
    EQ(Pool, 0, "other formats: every allocation given back");
    PrivTx = 0;
    MakeCamera();
}

/* M420 offered natively and as RGB24 (record 0044, section 22; question 1115) */
#define M464    (64UL * 48 * 3 / 2)
static void M420Format(void)
{
    TSRB *r, *op, *rd, *st, *info;
    HW_STREAM_DESCRIPTOR desc;
    ResetCounts();
    PrivTx = 0;
    Wdm110 = 1;
    LowIrql = 0;
    MakeCamera();
    Cam.NumFormats = 1;
    Cam.Format[0].FourCC = WINUSB_FCC_M420;
    Cam.Format[0].BitsPerPixel = 12;
    Cam.Format[0].NumFrames = 1;
    Cam.Format[0].Frame[0].Width = 64;
    Cam.Format[0].Frame[0].Height = 48;
    Cam.Format[0].Frame[0].MaxFrameSize = M464;
    Cam.Format[0].Frame[0].NumIntervals = 1;
    Cam.Format[0].Frame[0].Interval[0] = 333333;
    r = Start();
    EQ(r->St, STATUS_SUCCESS, "m420: started");
    info = NewSrb(SRB_GET_STREAM_INFO);
    memset(&desc, 0, sizeof(desc));
    info->S.CommandData.StreamBuffer = &desc;
    Device(info);
    EQ(info->St, STATUS_SUCCESS, "m420: the stream information");
    EQ(desc.StreamInfo.NumberOfFormatArrayEntries, 2, "m420: RGB24 and M420");
    if (desc.StreamInfo.NumberOfFormatArrayEntries == 2) {
        PKS_DATARANGE_VIDEO r1 = (PKS_DATARANGE_VIDEO)desc.StreamInfo.StreamFormatsArray[1];
        CHECK(!memcmp(&r1->DataRange.SubFormat, &SubM420, sizeof(GUID)) &&
              r1->VideoInfoHeader.bmiHeader.biCompression == 0x3032344D &&
              r1->VideoInfoHeader.bmiHeader.biBitCount == 12 &&
              r1->VideoInfoHeader.bmiHeader.biSizeImage == M464,
              "m420: by its code's subtype, 12 bits, its frame's bytes");
    }
    op = Open(&SubM420, 0x3032344D, 12, 64, 48, M464, 0);
    EQ(op->St, STATUS_SUCCESS, "m420: the M420 stream opened");
    State(KSSTATE_RUN);
    rd = Read(M464);
    Advance(20);
    Frame(50, WINUSB_FCC_M420, 64, 48, M464, 0);
    Wait(rd, 30);
    EQ(rd->St, STATUS_SUCCESS, "m420: an M420 frame given");
    EQ(rd->S.ActualBytesTransferred, M464, "m420: its own bytes");
    CHECK(AllBytes(rd->Buf, M464, 50) && rd->Buf[M464] == 0xEE, "m420: copied");
    State(KSSTATE_STOP);
    st = Simple(SRB_CLOSE_STREAM);
    Wait(st, 50);
    r = Stop();
    EQ(r->St, STATUS_SUCCESS, "m420: uninitialized");
    EQ(Pool, 0, "m420: every allocation given back");
    PrivTx = 0;
    MakeCamera();
}

/* The unsigned controls' values above 32767 reach the KS answers positive
   (record 0044, section 22; question 1117) */
static void UnsignedKS(void)
{
    TSRB *r, *info;
    HW_STREAM_DESCRIPTOR desc;
    ResetCounts();
    PrivTx = 0;
    Wdm110 = 1;
    LowIrql = 0;
    MakeCamera();
    Cam.Controls |= (1UL << 0x09);       /* gamma */
    BigUnsigned = 1;
    r = Start();
    EQ(r->St, STATUS_SUCCESS, "unsigned ks: started");
    info = NewSrb(SRB_GET_STREAM_INFO);
    memset(&desc, 0, sizeof(desc));
    info->S.CommandData.StreamBuffer = &desc;
    Device(info);
    EQ(info->St, STATUS_SUCCESS, "unsigned ks: the stream information");
    {
        const KSPROPERTY_ITEM *it = desc.StreamHeader.DevicePropertiesArray->PropertyItem;
        ULONG k;
        int seenContrast = 0, seenGamma = 0;
        for (k = 0; k < desc.StreamHeader.DevicePropertiesArray->PropertiesCount; k++) {
            const KSPROPERTY_VALUES *v = it[k].Values;
            const KSPROPERTY_STEPPING_LONG *sk;
            if (!v || v->MembersListCount != 2 || !v->MembersList || !v->MembersList[0].Members ||
                !v->MembersList[1].Members) {
                CHECK(0, "unsigned ks: each control's two member lists");
                continue;
            }
            sk = (const KSPROPERTY_STEPPING_LONG *)v->MembersList[0].Members;
            if (it[k].PropertyId == 1) {
                CHECK(sk->Bounds.SignedMinimum == 40001 && sk->Bounds.SignedMaximum == 65001 &&
                      sk->SteppingDelta == 60001 && *(const LONG *)v->MembersList[1].Members == 50001,
                      "unsigned ks: contrast's range, step and default above 32767");
                seenContrast = 1;
            } else if (it[k].PropertyId == 5) {
                CHECK(sk->Bounds.SignedMinimum == 40005 && sk->Bounds.SignedMaximum == 65005 &&
                      sk->SteppingDelta == 60005 && *(const LONG *)v->MembersList[1].Members == 50005,
                      "unsigned ks: gamma's range, step and default above 32767");
                seenGamma = 1;
            }
        }
        CHECK(seenContrast && seenGamma, "unsigned ks: contrast and gamma both present");
    }
    PcValue[1] = 50001;
    r = Prop(0, 1, 0, 0, sizeof(KSPROPERTY_VIDEOPROCAMP_S));
    Wait(r, 60);
    EQ(r->St, STATUS_SUCCESS, "unsigned ks: contrast's high value read");
    EQ(r->Pa.Value, 50001, "unsigned ks: contrast's high value stays positive");
    PcValue[5] = 50005;
    r = Prop(0, 5, 0, 0, sizeof(KSPROPERTY_VIDEOPROCAMP_S));
    Wait(r, 60);
    EQ(r->St, STATUS_SUCCESS, "unsigned ks: gamma's high value read");
    EQ(r->Pa.Value, 50005, "unsigned ks: gamma's high value stays positive");
    r = Stop();
    EQ(r->St, STATUS_SUCCESS, "unsigned ks: uninitialized");
    EQ(Pool, 0, "unsigned ks: every allocation given back");
    PrivTx = 0;
    MakeCamera();
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuvdtwBody)
{
    int i, open = 0;
    /* each line out at once, so that a crash of an altered copy keeps what
       was found before it */
    setvbuf(stdout, NULL, _IONBF, 0);
    KeInitializeEvent(&ItemGate, NotificationEvent, FALSE);
    KeInitializeEvent(&EndGate, NotificationEvent, FALSE);
    MakeCamera();
    Registration();
    StartFailures();
    StartAndInfo(0, 1);         /* WDM 1.0, Low at APC_LEVEL */
    Streams();
    Removal(0, 4000);
    Mismatch();
    StopRefused();
    StartAndInfo(1, 0);         /* Windows 2000: WDM 1.10 */
    Open(&SubYuy2, 0x32595559, 16, 64, 48, YUY64, 0);
    Removal(1, YUY64);
    EndStall(0, 0);             /* NT below WDM 1.10: the handle kept */
    EndStall(1, 0);             /* Windows 2000: the thread object */
    EndStall(1, 1);             /* its reference failing: the handle kept */
    VmmEnd(0, 0);
    VmmEnd(0, 1);
    VmmEnd(1, 0);
    VmmEnd(1, 1);
    JoinRefused();              /* NT: the handle wait refused once */
    StartJoinRefused();         /* a failed start's join refused twice, the thread held */
    BootStall();
    OrdinaryEnd();
    OtherFormats();
    M420Format();
    UnsignedKS();
    for (i = 0; i < SrbsUsed; i++)
        if (Srbs[i]->Completed != 1) open++;
    EQ(open, 0, "every request completed exactly once");
    EQ(WaitsInClass, 0, "no wait inside the serialization");
    EQ(LocksHeld, 0, "no spin lock left held");
    printf("rdcuvdtw: %d checks, %d failures\n", Checks, Fails);
    for (i = 0; i < SrbsUsed; i++) {
        free(Srbs[i]->Buf);
        free(Srbs[i]);
    }
    free(Ext);
    return Fails ? 1 : 0;
}
