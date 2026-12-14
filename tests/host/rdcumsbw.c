/*
 * rdcumsbw.c - the host test of the first proof of the class-driver
 * contract, its WDM half (roadmap task 2.4; design record 0002, section
 * 8; record 0031): the storage unit core (src/basic/storage/rdcumsco.c),
 * with its Bulk-Only transport, over the URB adapter's kernel part
 * (src/adapt/rdcuclaw.c, rdcuclau.c) and the WDM host's services
 * (src/adapt/rdcuclwh.c), on the test's own small kernel and fake bus
 * (tests/host/rdcuclwx.c, which this file includes, and tests/host/
 * urbwdm). The bus below the adapter is a Bulk-Only device of this file's:
 * it takes a command block wrapper, moves the data and answers a status
 * wrapper (USB Mass Storage Class Bulk-Only Transport 1.0, sections 5.1 to
 * 5.3 and 6), one logical unit of 256 blocks, and does as the test arms it
 * to do for one command.
 *
 * Read here, each by the core's own request (RdcuMsExecute, RdcuMsSubmit
 * and the entries of RdcuMsClass called as the WDM host's threads call
 * them) and the bytes the device saw on its endpoints and its control
 * pipe, in order:
 *
 *   - the attach: GET MAX LUN, the unit's INQUIRY, TEST UNIT READY and
 *     READ CAPACITY, the unit given to the host;
 *   - one command: a READ(10) and a WRITE(10) of one wrapper, data stage,
 *     status wrapper each; a command of 64 KB in two data transfers; a
 *     command given by RdcuMsSubmit and completed by the instance's Work;
 *     a command the device fails (CHECK CONDITION) and its sense data;
 *   - less data than the host asked for (section 6.7.2, case 5): the
 *     device ends it with a short packet, or not, and stalls the Bulk-In
 *     pipe; the data received kept and counted, the pipe reset, the status
 *     read (and MODE SENSE's short answer at the attach);
 *   - a stall: the data stage's (the pipe reset, the status read, the
 *     sense), the status wrapper's once (the pipe reset, the status read
 *     again) and twice (reset recovery), and a good command after each;
 *   - reset recovery (section 5.3.4): a phase error, a status wrapper of
 *     another tag and a status wrapper stalled twice, each answered by the
 *     Bulk-Only Mass Storage Reset and both halts cleared, in that order,
 *     the next command good;
 *   - a timeout: a data stage, a status stage and a command block wrapper
 *     the device never answers, the transfer cancelled and waited for,
 *     reset recovery, the request's time the host's bound or the core's;
 *   - a detach: the device gone at the command block wrapper, in the data
 *     stage while the transfer waits, and at the status wrapper; nothing
 *     sent after it, every later request answered as a device gone, the
 *     unit given back to the host at the detach, no memory, lock or DPC
 *     left;
 *   - no call into the adapter with a lock held nor from a completion
 *     (the kernel's own checks, and the adapter's tests of rdcuclwx.c,
 *     which this run repeats);
 *   - the WDM host's own executor (TestExecutor): the host started by
 *     RdcuClWhStart, its executor and deferred thread made by
 *     PsCreateSystemThread as stacks of their own (tests/host/rdcuclfw.c),
 *     each switched to only when it can go on and the test's own stack
 *     waits, so the run is the same at every run; a request given by
 *     RdcuMsSubmit from the test's stack, as the storage side gives it,
 *     reaches the core's Work only through RdcuClWakeWork and the
 *     executor's wait, and its completion comes back on the executor's
 *     stack; the recorded CD request of docs/testing/storage-probe-98-me.md,
 *     reading 14, a REQUEST SENSE with no data buffer and a transfer length
 *     of 0 after a READ DVD STRUCTURE the device refused, so given; the
 *     stop's join of both threads.
 *
 * Not read: threads that run at once (the executor and the deferred thread
 * take turns with the test's stack at its waits alone), the detach begun
 * while a wait is parked, a reset of the device (RdcuClDevReset) with a
 * command in flight, a real stack's answers, the storage side's IOP and its
 * callback (the side's own test, tests/host/rdcumsit.c, over a fake unit
 * core; the callback into the I/O Supervisor only in a guest), any system.
 *
 * A host test's code: it uses the C library. C89.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

/* The test's kernel's thread and wait routines kept under names of their
   own: TestExecutor's threads replace them below, and call them while no
   thread is made. */
#define PsCreateSystemThread WxPsCreateSystemThread
#define PsTerminateSystemThread WxPsTerminateSystemThread
#define ObReferenceObjectByHandle WxObReferenceObjectByHandle
#define ObDereferenceObject WxObDereferenceObject
#define ZwWaitForSingleObject WxZwWaitForSingleObject
#define KeWaitForSingleObject WxKeWaitForSingleObject
#define KeWaitForMultipleObjects WxKeWaitForMultipleObjects
#define main RdcuClWxMain
#include "rdcuclwx.c"
#undef main
#undef PsCreateSystemThread
#undef PsTerminateSystemThread
#undef ObReferenceObjectByHandle
#undef ObDereferenceObject
#undef ZwWaitForSingleObject
#undef KeWaitForSingleObject
#undef KeWaitForMultipleObjects

#include "rdcuclfw.h"

NTSTATUS PsCreateSystemThread(HANDLE *h, ULONG access, PVOID attr, HANDLE process, PVOID client,
                              PKSTART_ROUTINE routine, PVOID ctx);
NTSTATUS PsTerminateSystemThread(NTSTATUS s);
NTSTATUS ObReferenceObjectByHandle(HANDLE h, ULONG access, PVOID type, int mode, PVOID *obj, PVOID info);
void ObDereferenceObject(PVOID obj);
NTSTATUS ZwWaitForSingleObject(HANDLE h, BOOLEAN alertable, LARGE_INTEGER *timeout);
NTSTATUS KeWaitForSingleObject(PVOID o, int reason, int mode, BOOLEAN alertable, LARGE_INTEGER *timeout);
NTSTATUS KeWaitForMultipleObjects(ULONG n, PVOID *o, int type, int reason, int mode, BOOLEAN alertable,
                                  LARGE_INTEGER *timeout, PVOID blocks);

/* ------------------------------------------------------------------ */
/* Threads on stacks of their own                                     */
/* ------------------------------------------------------------------ */

#define XT_MAX 4

typedef struct {
    void *Stack;                /* rdcuclfw.c's */
    PKSTART_ROUTINE Routine;
    PVOID Context;
    int Started;
    int Done;
    KEVENT End;                 /* the thread's object: signalled at its end */
    ULONG WaitCount;            /* parked in a wait on these, 0 not parked */
    PVOID WaitOn[3];
    int Timed;
    ULONGLONG Due;
} XT;

static XT Xt[XT_MAX];
static int XtCount;
static int XtOn;                /* PsCreateSystemThread makes threads */
static XT *XtCur;               /* the thread running; NULL the test's stack */

static void XtEnd(XT *t)
{
    t->Done = 1;
    (void)KeSetEvent(&t->End, IO_NO_INCREMENT, FALSE);
    XtCur = NULL;
    for (;;) {
        ClFwLeave(t->Stack);
    }
}

static void XtBody(void *p)
{
    XT *t = (XT *)p;

    t->Routine(t->Context);
    /* a routine that returns ends as PsTerminateSystemThread ends it */
    XtEnd(t);
}

static XT *XtOf(PVOID p)
{
    int i;

    for (i = 0; i < XtCount; i++) {
        if (p == (PVOID)&Xt[i] || p == (PVOID)&Xt[i].End) {
            return &Xt[i];
        }
    }
    return NULL;
}

NTSTATUS PsCreateSystemThread(HANDLE *h, ULONG access, PVOID attr, HANDLE process, PVOID client,
                              PKSTART_ROUTINE routine, PVOID ctx)
{
    XT *t;

    if (!XtOn) {
        return WxPsCreateSystemThread(h, access, attr, process, client, routine, ctx);
    }
    if (XtCount >= XT_MAX) {
        Fatal("more threads than the test keeps");
    }
    t = &Xt[XtCount];
    memset(t, 0, sizeof(*t));
    t->Routine = routine;
    t->Context = ctx;
    KeInitializeEvent(&t->End, NotificationEvent, FALSE);
    t->Stack = ClFwCreate(XtBody, t);
    if (t->Stack == NULL) {
        Fatal("a thread's stack");
    }
    XtCount++;
    *h = (HANDLE)t;
    return STATUS_SUCCESS;
}

NTSTATUS PsTerminateSystemThread(NTSTATUS s)
{
    if (XtCur == NULL) {
        return WxPsTerminateSystemThread(s);
    }
    XtEnd(XtCur);
    return s;
}

NTSTATUS ObReferenceObjectByHandle(HANDLE h, ULONG access, PVOID type, int mode, PVOID *obj, PVOID info)
{
    XT *t = XtOn ? XtOf((PVOID)h) : NULL;

    if (t == NULL) {
        return WxObReferenceObjectByHandle(h, access, type, mode, obj, info);
    }
    *obj = &t->End;
    return STATUS_SUCCESS;
}

void ObDereferenceObject(PVOID obj)
{
    if (XtOn && XtOf(obj) != NULL) {
        return;
    }
    WxObDereferenceObject(obj);
}

/* 1 when one of the objects is signalled; take as Signalled's. */
static int XtAny(ULONG n, PVOID *o, int take, ULONG *which)
{
    ULONG i;

    for (i = 0; i < n; i++) {
        if (Signalled(o[i], take)) {
            *which = i;
            return 1;
        }
    }
    return 0;
}

/* The earliest time something waited on comes due: the wait's own and the
   timers among its objects; 0 when it has none. */
static ULONGLONG XtDueOf(ULONG n, PVOID *o, int timed, ULONGLONG due)
{
    ULONGLONG best = timed ? due : 0;
    ULONG i;

    for (i = 0; i < n; i++) {
        PKTIMER t = (PKTIMER)o[i];
        if (t->Kind == 2 && t->Set && (best == 0 || t->Due < best)) {
            best = t->Due;
        }
    }
    return best;
}

/* One thread that can go on run until it waits or ends: one not started,
   or parked in a wait that is now satisfied or due; looked for from the
   one after the last that ran, so each has its turn. 1 when one ran. */
static int XtNext;

static int XtRun(void)
{
    int k;
    int i;
    ULONG w;
    XT *t;

    for (k = 0; k < XtCount; k++) {
        i = (XtNext + k) % XtCount;
        t = &Xt[i];
        if (t->Done) {
            continue;
        }
        if (t->Started && !XtAny(t->WaitCount, t->WaitOn, 0, &w) && !(t->Timed && Now >= t->Due)) {
            continue;
        }
        t->Started = 1;
        XtNext = i + 1;
        XtCur = t;
        ClFwEnter(t->Stack);
        XtCur = NULL;
        return 1;
    }
    return 0;
}

/* A wait with threads: what is queued runs; a thread whose wait is not
   satisfied parks and gives the test's stack its turn; the test's stack
   runs each thread that can go on; when none can, the time passes to the
   first due, or the wait could never end. */
static NTSTATUS XtWait(ULONG n, PVOID *o, LARGE_INTEGER *timeout)
{
    ULONGLONG due = 0;
    ULONGLONG next;
    ULONGLONG d;
    ULONG w;
    int i;
    XT *t;

    if (LocksHeld != 0) {
        Fatal("a wait with a lock held");
    }
    if (n > 3) {
        Fatal("a wait form the test does not have");
    }
    if (timeout != NULL) {
        if (timeout->QuadPart >= 0) {
            Fatal("an absolute due time");
        }
        due = Now + (ULONGLONG)(-timeout->QuadPart);
    }
    for (;;) {
        if (XtAny(n, o, 1, &w)) {
            return STATUS_WAIT_0 + (NTSTATUS)w;
        }
        if (Pump()) {
            continue;
        }
        if (timeout != NULL && Now >= due) {
            return STATUS_TIMEOUT;
        }
        if (XtCur != NULL) {
            t = XtCur;
            t->WaitCount = n;
            for (w = 0; w < n; w++) {
                t->WaitOn[w] = o[w];
            }
            t->Timed = timeout != NULL;
            t->Due = due;
            XtCur = NULL;
            ClFwLeave(t->Stack);
            XtCur = t;
            t->WaitCount = 0;
            continue;
        }
        if (XtRun()) {
            continue;
        }
        next = XtDueOf(n, o, timeout != NULL, due);
        for (i = 0; i < XtCount; i++) {
            t = &Xt[i];
            if (t->Done) {
                continue;
            }
            d = XtDueOf(t->WaitCount, t->WaitOn, t->Timed, t->Due);
            if (d != 0 && (next == 0 || d < next)) {
                next = d;
            }
        }
        if (next == 0) {
            Fatal("a wait that never ends, no thread able to go on");
        }
        if (next > Now) {
            Now = next;
        }
        if (Now > (ULONGLONG)3600 * 10000000UL) {
            Fatal("a wait still going after an hour");
        }
    }
}

NTSTATUS KeWaitForSingleObject(PVOID o, int reason, int mode, BOOLEAN alertable, LARGE_INTEGER *timeout)
{
    if (!XtOn) {
        return WxKeWaitForSingleObject(o, reason, mode, alertable, timeout);
    }
    return XtWait(1, &o, timeout);
}

NTSTATUS KeWaitForMultipleObjects(ULONG n, PVOID *o, int type, int reason, int mode, BOOLEAN alertable,
                                  LARGE_INTEGER *timeout, PVOID blocks)
{
    if (!XtOn) {
        return WxKeWaitForMultipleObjects(n, o, type, reason, mode, alertable, timeout, blocks);
    }
    if (type != WaitAny) {
        Fatal("a wait form the test does not have");
    }
    return XtWait(n, o, timeout);
}

NTSTATUS ZwWaitForSingleObject(HANDLE h, BOOLEAN alertable, LARGE_INTEGER *timeout)
{
    XT *t = XtOn ? XtOf((PVOID)h) : NULL;
    PVOID o;

    if (t == NULL) {
        return WxZwWaitForSingleObject(h, alertable, timeout);
    }
    o = &t->End;
    return XtWait(1, &o, timeout);
}

/* Every thread's stack given back, once each has ended. */
static void XtReap(void)
{
    int i;

    for (i = 0; i < XtCount; i++) {
        if (!Xt[i].Done) {
            Fatal("a thread left running at the test's end");
        }
        ClFwDestroy(Xt[i].Stack);
        Xt[i].Stack = NULL;
    }
    XtCount = 0;
    XtNext = 0;
}

#include "rdcumsun.h"

/* A failed check also says what the device saw, in order. */
static void BCheck(int ok, const char *what, int line);
#undef CHECK
#define CHECK(c, what) BCheck((c) ? 1 : 0, what, __LINE__)

/* ------------------------------------------------------------------ */
/* The host's notices                                                 */
/* ------------------------------------------------------------------ */

static int Arrived;
static int Left;
static int Changed;
static RDCUMS_UNIT *TheUnit;

void RdcuMsUnitArrived(RDCUCL_HOST *host, RDCUMS_UNIT *unit)
{
    (void)host;
    Arrived++;
    TheUnit = unit;
}

void RdcuMsUnitLeft(RDCUCL_HOST *host, RDCUMS_UNIT *unit)
{
    (void)host;
    if (unit == TheUnit) {
        TheUnit = NULL;
    }
    Left++;
}

void RdcuMsMediumChanged(RDCUCL_HOST *host, RDCUMS_UNIT *unit)
{
    (void)host;
    (void)unit;
    Changed++;
}

/* ------------------------------------------------------------------ */
/* The device                                                         */
/* ------------------------------------------------------------------ */

#define DV_BLOCKS       256UL
#define DV_BLOCK        512UL
#define DV_MAX          0x20000UL

#define ST_IDLE         0
#define ST_DIN          1
#define ST_DOUT         2
#define ST_CSW          3

/* What the device is armed to do to the next command it takes. */
#define F_NONE          0
#define F_STALL_DATA    1   /* the data stage's IN stalls; failed status after the halt is cleared */
#define F_STALL_CSW1    2   /* the status wrapper stalls once */
#define F_STALL_CSW2    3   /* ... and again after the halt is cleared */
#define F_PHASE         4   /* status wrapper: phase error */
#define F_BADTAG        5   /* status wrapper of another tag */
#define F_SILENT_DATA   6   /* the data stage is never answered */
#define F_SILENT_CSW    7   /* the status wrapper is never answered */
#define F_SILENT_CBW    8   /* the command block wrapper is never answered */
#define F_GONE_CBW      9   /* the device is gone at the command block wrapper */
#define F_GONE_DATA     10  /* the device goes while the data stage waits */
#define F_GONE_CSW      11  /* the device goes at the status wrapper */
#define F_FAIL          12  /* CHECK CONDITION with the sense in Sense (no data stage fault) */
#define F_NOSHORT       13  /* less data than asked, not ended by a short packet: the stall ends the transfer */
#define F_UNSUPPORTED   14  /* command fails with ILLEGAL REQUEST 20h */
#define F_PROTECT       15  /* command refused with DATA PROTECT before data */
#define F_PROTECT_MOVED 16  /* WRITE moves all bytes, then fails with full residue */

static UCHAR Disk[DV_BLOCKS * DV_BLOCK];
static UCHAR Pat[DV_BLOCKS * DV_BLOCK];

static struct {
    int Stage;
    int Fault;
    int Gone;
    int HaltIn;
    int HaltOut;
    int CswStalls;
    int StallData;
    ULONG Tag;
    ULONG Dlen;
    UCHAR Dir;
    UCHAR Cdb[16];
    UCHAR Status;
    ULONG Residue;
    UCHAR *Src;
    ULONG SrcLen;
    ULONG SrcAt;
    ULONG WriteAt;
    UCHAR Buf[DV_MAX];
    UCHAR Sense[18];
    UCHAR LastSense[18];
    int Cbws;
    int Csws;
    int Datas;
    int BotResets;
    int FailBotReset;
    int MaxLuns;
    int Held;
    int BadFlags;
    ULONG Cap;
    char Trail[512];
} Mod;

static KDPC GoneDpc;
static int GoneArmed;

static void Trail(const char *s)
{
    size_t n = strlen(Mod.Trail);

    if (n + strlen(s) + 2 < sizeof(Mod.Trail)) {
        strcat(Mod.Trail, s);
        strcat(Mod.Trail, " ");
    }
}

static void BCheck(int ok, const char *what, int line)
{
    Check(ok, what, line);
    if (!ok) {
        printf("   what the device saw: %s\n", Mod.Trail);
    }
}

static void ModClear(void)
{
    Mod.Trail[0] = 0;
}

static void ModReset(void)
{
    ULONG i;

    memset(&Mod, 0, sizeof(Mod));
    for (i = 0; i < DV_BLOCKS * DV_BLOCK; i++) {
        Pat[i] = (UCHAR)((i * 7UL + (i >> 9) * 13UL + 5UL) & 0xFF);
        Disk[i] = Pat[i];
    }
}

static void Sense(UCHAR key, UCHAR asc, UCHAR ascq)
{
    memset(Mod.Sense, 0, sizeof(Mod.Sense));
    Mod.Sense[0] = 0x70;
    Mod.Sense[2] = key;
    Mod.Sense[7] = 10;
    Mod.Sense[12] = asc;
    Mod.Sense[13] = ascq;
}

static ULONG Be32(const UCHAR *p)
{
    return ((ULONG)p[0] << 24) | ((ULONG)p[1] << 16) | ((ULONG)p[2] << 8) | (ULONG)p[3];
}

static void PutBe32(UCHAR *p, ULONG v)
{
    p[0] = (UCHAR)(v >> 24);
    p[1] = (UCHAR)(v >> 16);
    p[2] = (UCHAR)(v >> 8);
    p[3] = (UCHAR)v;
}

static void PutLe32(UCHAR *p, ULONG v)
{
    p[0] = (UCHAR)v;
    p[1] = (UCHAR)(v >> 8);
    p[2] = (UCHAR)(v >> 16);
    p[3] = (UCHAR)(v >> 24);
}

static ULONG GetLe32(const UCHAR *p)
{
    return (ULONG)p[0] | ((ULONG)p[1] << 8) | ((ULONG)p[2] << 16) | ((ULONG)p[3] << 24);
}

/* The command block, run by the device: what it sends back, what it takes,
   its status. */
static void ModCommand(void)
{
    const UCHAR *c = Mod.Cdb;
    ULONG lba, n;

    Mod.Status = 0;
    Mod.Src = NULL;
    Mod.SrcLen = 0;
    Mod.SrcAt = 0;
    Mod.WriteAt = 0;
    memset(Mod.Buf, 0, 64);
    if (Mod.Fault == F_FAIL || Mod.Fault == F_UNSUPPORTED || Mod.Fault == F_PROTECT) {
        if (Mod.Fault == F_UNSUPPORTED) {
            Sense(5, 0x20, 0x00);
        } else if (Mod.Fault == F_PROTECT) {
            Sense(7, 0x27, 0);
        } else {
            Sense(3, 0x11, 0x00);
        }
        Mod.Fault = F_NONE;
        Mod.Status = 1;
        goto done;
    }
    switch (c[0]) {
    case 0x00:                      /* TEST UNIT READY */
    case 0x1E:                      /* PREVENT ALLOW MEDIUM REMOVAL */
    case 0x35:                      /* SYNCHRONIZE CACHE(10) */
        break;
    case 0x12:                      /* INQUIRY */
        memset(Mod.Buf, ' ', 36);
        Mod.Buf[0] = 0;
        Mod.Buf[1] = 0;
        Mod.Buf[2] = 4;
        Mod.Buf[3] = 2;
        Mod.Buf[4] = 31;
        memcpy(Mod.Buf + 8, "RDCTEST ", 8);
        memcpy(Mod.Buf + 16, "BULK ONLY PROOF ", 16);
        memcpy(Mod.Buf + 32, "1.0 ", 4);
        Mod.Src = Mod.Buf;
        Mod.SrcLen = c[4] < 36 ? c[4] : 36;
        break;
    case 0x25:                      /* READ CAPACITY(10) */
        PutBe32(Mod.Buf, DV_BLOCKS - 1);
        PutBe32(Mod.Buf + 4, DV_BLOCK);
        Mod.Src = Mod.Buf;
        Mod.SrcLen = 8;
        break;
    case 0x1A:                      /* MODE SENSE(6): no write protection */
        Mod.Buf[0] = 3;
        Mod.Src = Mod.Buf;
        Mod.SrcLen = 4;
        break;
    case 0x5A:                      /* MODE SENSE(10) */
        Mod.Buf[1] = 6;
        Mod.Src = Mod.Buf;
        Mod.SrcLen = 8;
        break;
    case 0x03:                      /* REQUEST SENSE */
        memcpy(Mod.Buf, Mod.LastSense, 18);
        Mod.Src = Mod.Buf;
        Mod.SrcLen = 18;
        break;
    case 0x28:                      /* READ(10) */
        lba = Be32(c + 2);
        n = ((ULONG)c[7] << 8) | c[8];
        if (lba + n > DV_BLOCKS) {
            Mod.Status = 1;
            Sense(5, 0x21, 0x00);
            break;
        }
        Mod.Src = Disk + lba * DV_BLOCK;
        Mod.SrcLen = n * DV_BLOCK;
        break;
    case 0x2A:                      /* WRITE(10) */
        lba = Be32(c + 2);
        n = ((ULONG)c[7] << 8) | c[8];
        if (lba + n > DV_BLOCKS) {
            Mod.Status = 1;
            Sense(5, 0x21, 0x00);
            break;
        }
        Mod.WriteAt = lba * DV_BLOCK;
        break;
    default:
        Mod.Status = 1;
        Sense(5, 0x20, 0x00);
        break;
    }
done:
    if (Mod.Status == 1) {
        memcpy(Mod.LastSense, Mod.Sense, 18);
        Mod.Src = NULL;
        Mod.SrcLen = 0;
        Mod.WriteAt = 0;
    }
    if (Mod.Cap != 0) {
        /* the test's cap of the device's data for one command */
        if (Mod.SrcLen > Mod.Cap) {
            Mod.SrcLen = Mod.Cap;
        }
        Mod.Cap = 0;
    }
    Mod.Residue = Mod.Status == 1 ? Mod.Dlen : 0;
}

static NTSTATUS ModEnd(PIRP irp, PURB urb, LONG usbd, NTSTATUS nt, ULONG bytes)
{
    if (urb->UrbHeader.Function == URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER) {
        urb->UrbBulkOrInterruptTransfer.TransferBufferLength = bytes;
    }
    BusEndUrb(irp, urb, usbd, nt);
    return nt;
}

static NTSTATUS ModOk(PIRP irp, PURB urb, ULONG bytes)
{
    return ModEnd(irp, urb, USBD_STATUS_SUCCESS, STATUS_SUCCESS, bytes);
}

static NTSTATUS ModStall(PIRP irp, PURB urb, int in)
{
    if (in) {
        Mod.HaltIn = 1;
    } else {
        Mod.HaltOut = 1;
    }
    return ModEnd(irp, urb, USBD_STATUS_STALL_PID, STATUS_UNSUCCESSFUL, 0);
}

static NTSTATUS ModGone(PIRP irp, PURB urb)
{
    return ModEnd(irp, urb, USBD_STATUS_DEV_NOT_RESPONDING, STATUS_DEVICE_NOT_CONNECTED, 0);
}

static void GoneRoutine(PKDPC dpc, PVOID ctx, PVOID a1, PVOID a2)
{
    (void)dpc;
    (void)ctx;
    (void)a1;
    (void)a2;
    Mod.Gone = 1;
    GoneArmed = 0;
    Trail("gone");
    while (Bus.PendCount > 0) {
        BusEnd(0, USBD_STATUS_DEV_NOT_RESPONDING, STATUS_DEVICE_NOT_CONNECTED, 0);
    }
}

/* The transfer is kept: it ends when the test says (a cancel, an abort, the
   device gone). */
static NTSTATUS ModHold(PIRP irp, PURB urb, int gone_later)
{
    if (Bus.PendCount == BUS_MAX) {
        Fatal("the bus keeps too many transfers");
    }
    Bus.Pend[Bus.PendCount].Irp = irp;
    Bus.Pend[Bus.PendCount].Urb = urb;
    Bus.PendCount++;
    Mod.Held++;
    if (gone_later && !GoneArmed) {
        GoneArmed = 1;
        KeInitializeDpc(&GoneDpc, GoneRoutine, NULL);
        (void)KeInsertQueueDpc(&GoneDpc, NULL, NULL);
    }
    return STATUS_PENDING;
}

static NTSTATUS ModBulkOut(PIRP irp, PURB urb)
{
    ULONG len = urb->UrbBulkOrInterruptTransfer.TransferBufferLength;
    UCHAR *buf = (UCHAR *)urb->UrbBulkOrInterruptTransfer.TransferBuffer;

    if ((urb->UrbBulkOrInterruptTransfer.TransferFlags & USBD_TRANSFER_DIRECTION_IN) != 0) {
        Mod.BadFlags++;
    }
    if (Mod.HaltOut) {
        Trail("o!");
        return ModEnd(irp, urb, USBD_STATUS_STALL_PID, STATUS_UNSUCCESSFUL, 0);
    }
    if (Mod.Stage == ST_DOUT) {
        ULONG n = len;

        if (n > Mod.Dlen - Mod.SrcAt) {
            n = Mod.Dlen - Mod.SrcAt;
        }
        memcpy(Disk + Mod.WriteAt + Mod.SrcAt, buf, n);
        Mod.SrcAt += n;
        Mod.Datas++;
        Trail("D");
        if (Mod.SrcAt >= Mod.Dlen) {
            Mod.Stage = ST_CSW;
            if (Mod.Fault == F_PROTECT_MOVED) {
                Mod.Status = 1;
                Mod.Residue = Mod.Dlen;
                Sense(7, 0x27, 0);
                memcpy(Mod.LastSense, Mod.Sense, 18);
            }
        }
        return ModOk(irp, urb, n);
    }
    if (Mod.Stage == ST_CSW && Mod.Dir == 0 && Mod.Dlen != 0 && Mod.Status == 1) {
        Trail("D!");
        return ModStall(irp, urb, 0);
    }
    if (Mod.Stage != ST_IDLE || len != 31 || GetLe32(buf) != 0x43425355UL) {
        /* a wrapper the device does not take: it stalls (section 6.6.1) */
        Trail("C?");
        return ModStall(irp, urb, 0);
    }
    if (Mod.Fault == F_GONE_CBW) {
        Mod.Fault = F_NONE;
        Mod.Gone = 1;
        Trail("C-gone");
        return ModGone(irp, urb);
    }
    if (Mod.Fault == F_SILENT_CBW) {
        Mod.Fault = F_NONE;
        Trail("C?");
        return ModHold(irp, urb, 0);
    }
    Trail("C");
    Mod.Cbws++;
    Mod.Tag = GetLe32(buf + 4);
    Mod.Dlen = GetLe32(buf + 8);
    Mod.Dir = (UCHAR)(buf[12] & 0x80);
    memset(Mod.Cdb, 0, sizeof(Mod.Cdb));
    memcpy(Mod.Cdb, buf + 15, buf[14] < 16 ? buf[14] : 16);
    ModCommand();
    if (Mod.Dlen != 0 && Mod.Dir == 0 && Mod.Status == 0) {
        Mod.SrcAt = 0;
        Mod.Stage = ST_DOUT;
    } else if (Mod.Dlen != 0 && Mod.Dir != 0) {
        Mod.Stage = ST_DIN;
        Mod.SrcAt = 0;
    } else {
        Mod.Stage = ST_CSW;
    }
    return ModOk(irp, urb, 31);
}

static NTSTATUS ModBulkIn(PIRP irp, PURB urb)
{
    ULONG len = urb->UrbBulkOrInterruptTransfer.TransferBufferLength;
    UCHAR *buf = (UCHAR *)urb->UrbBulkOrInterruptTransfer.TransferBuffer;

    if ((urb->UrbBulkOrInterruptTransfer.TransferFlags & (USBD_TRANSFER_DIRECTION_IN | USBD_SHORT_TRANSFER_OK)) !=
        (USBD_TRANSFER_DIRECTION_IN | USBD_SHORT_TRANSFER_OK)) {
        Mod.BadFlags++;
    }
    if (Mod.HaltIn) {
        Trail("i!");
        return ModEnd(irp, urb, USBD_STATUS_STALL_PID, STATUS_UNSUCCESSFUL, 0);
    }
    if (Mod.Stage == ST_DIN) {
        ULONG n;

        if (Mod.Fault == F_SILENT_DATA) {
            Mod.Fault = F_NONE;
            Trail("D?");
            return ModHold(irp, urb, 0);
        }
        if (Mod.Fault == F_GONE_DATA) {
            Mod.Fault = F_NONE;
            Trail("D?");
            return ModHold(irp, urb, 1);
        }
        if (Mod.Fault == F_STALL_DATA) {
            Mod.Fault = F_NONE;
            Mod.Status = 1;
            Sense(3, 0x11, 0x00);
            memcpy(Mod.LastSense, Mod.Sense, 18);
            Mod.Residue = Mod.Dlen;
            Mod.Stage = ST_CSW;
            Trail("D!");
            return ModStall(irp, urb, 1);
        }
        if (Mod.Src == NULL || Mod.SrcLen == 0) {
            /* the host asked for data the command has none of (a failed
               command, Hi > Dn): the device stalls the pipe (section 6.7.2) */
            Mod.Residue = Mod.Dlen;
            Mod.Stage = ST_CSW;
            Trail("D!");
            return ModStall(irp, urb, 1);
        }
        n = Mod.SrcLen - Mod.SrcAt;
        if (n > len) {
            n = len;
        }
        memcpy(buf, Mod.Src + Mod.SrcAt, n);
        Mod.SrcAt += n;
        Mod.Datas++;
        if (n < len || Mod.SrcAt >= Mod.SrcLen) {
            Mod.Residue = Mod.Dlen - Mod.SrcAt;
            Mod.Stage = ST_CSW;
            if (Mod.SrcAt < Mod.Dlen) {
                /* less data than the host asked for (case 5, Hi > Di, section
                   6.7.2): the device may end the transfer with a short packet
                   and shall stall the Bulk-In pipe, which stays halted until
                   the host clears it */
                Mod.HaltIn = 1;
                if (Mod.Fault == F_NOSHORT && n < len) {
                    /* no short packet: the stall ends the host's transfer,
                       the data moved before it counted */
                    Mod.Fault = F_NONE;
                    Trail("D!");
                    return ModEnd(irp, urb, USBD_STATUS_STALL_PID, STATUS_UNSUCCESSFUL, n);
                }
            }
        }
        Trail("D");
        return ModOk(irp, urb, n);
    }
    if (Mod.Stage == ST_CSW) {
        if (Mod.Fault == F_SILENT_CSW) {
            Mod.Fault = F_NONE;
            Trail("S?");
            return ModHold(irp, urb, 0);
        }
        if (Mod.Fault == F_GONE_CSW) {
            Mod.Fault = F_NONE;
            Mod.Gone = 1;
            Trail("S-gone");
            return ModGone(irp, urb);
        }
        if (Mod.Fault == F_STALL_CSW1 || (Mod.Fault == F_STALL_CSW2 && Mod.CswStalls < 2)) {
            Mod.CswStalls++;
            if (Mod.Fault == F_STALL_CSW1) {
                Mod.Fault = F_NONE;
            }
            Trail("S!");
            return ModStall(irp, urb, 1);
        }
        if (len < 13) {
            Trail("S?");
            return ModStall(irp, urb, 1);
        }
        Mod.Fault = (Mod.Fault == F_PHASE || Mod.Fault == F_BADTAG) ? Mod.Fault : F_NONE;
        PutLe32(buf, 0x53425355UL);
        PutLe32(buf + 4, Mod.Fault == F_BADTAG ? Mod.Tag + 1 : Mod.Tag);
        PutLe32(buf + 8, Mod.Residue);
        buf[12] = (UCHAR)(Mod.Fault == F_PHASE ? 2 : Mod.Status);
        if (Mod.Fault == F_PHASE || Mod.Fault == F_BADTAG) {
            Mod.Fault = F_NONE;
        }
        Mod.CswStalls = 0;
        Mod.Csws++;
        Mod.Stage = ST_IDLE;
        Trail("S");
        return ModOk(irp, urb, 13);
    }
    /* IN with no command to answer: the device stalls */
    Trail("i?");
    return ModStall(irp, urb, 1);
}

static NTSTATUS ModDispatch(PDEVICE_OBJECT d, PIRP irp)
{
    PIO_STACK_LOCATION loc = &irp->Stack[irp->Cur];
    PURB urb;

    if (Bus.Deaf) {
        /* the stick pulled, the stack ending nothing after it */
        return BusDispatch(d, irp);
    }
    if (loc->MajorFunction == IRP_MJ_INTERNAL_DEVICE_CONTROL &&
        loc->Parameters.DeviceIoControl.IoControlCode == IOCTL_INTERNAL_USB_SUBMIT_URB) {
        urb = (PURB)loc->Parameters.Others.Argument1;
        if (Mod.Gone && urb->UrbHeader.Function != URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE) {
            Trail("gone?");
            return ModGone(irp, urb);
        }
        switch (urb->UrbHeader.Function) {
        case URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER:
            Bus.Submits++;
            if (urb->UrbBulkOrInterruptTransfer.PipeHandle == BusHandle(0, 0x81)) {
                return ModBulkIn(irp, urb);
            }
            if (urb->UrbBulkOrInterruptTransfer.PipeHandle == BusHandle(0, 0x02)) {
                return ModBulkOut(irp, urb);
            }
            Fatal("a bulk transfer on a handle the device has not");
            break;
        case URB_FUNCTION_CLASS_INTERFACE:
            if (urb->UrbControlVendorClassRequest.Request == 0xFE) {
                Trail("M");
                if ((urb->UrbControlVendorClassRequest.TransferFlags & USBD_TRANSFER_DIRECTION_IN) == 0 ||
                    urb->UrbControlVendorClassRequest.TransferBufferLength != 1 ||
                    urb->UrbControlVendorClassRequest.Index != 0) {
                    Fatal("GET MAX LUN of another form");
                }
                *(UCHAR *)urb->UrbControlVendorClassRequest.TransferBuffer = (UCHAR)Mod.MaxLuns;
                urb->UrbControlVendorClassRequest.TransferBufferLength = 1;
                BusEndUrb(irp, urb, USBD_STATUS_SUCCESS, STATUS_SUCCESS);
                return STATUS_SUCCESS;
            }
            if (urb->UrbControlVendorClassRequest.Request == 0xFF) {
                Trail("X");
                Mod.BotResets++;
                if (Mod.FailBotReset) {
                    BusEndUrb(irp, urb, USBD_STATUS_STALL_PID, STATUS_UNSUCCESSFUL);
                    return STATUS_UNSUCCESSFUL;
                }
                if ((urb->UrbControlVendorClassRequest.TransferFlags & USBD_TRANSFER_DIRECTION_IN) != 0 ||
                    urb->UrbControlVendorClassRequest.TransferBufferLength != 0 ||
                    urb->UrbControlVendorClassRequest.Index != 0) {
                    Fatal("the Bulk-Only Mass Storage Reset of another form");
                }
                Mod.Stage = ST_IDLE;
                Mod.Fault = F_NONE;
                Mod.CswStalls = 0;
                BusEndUrb(irp, urb, USBD_STATUS_SUCCESS, STATUS_SUCCESS);
                return STATUS_SUCCESS;
            }
            Fatal("a class request the device has not");
            break;
        case URB_FUNCTION_RESET_PIPE:
            if (urb->UrbPipeRequest.PipeHandle == BusHandle(0, 0x81)) {
                Trail("ri");
                Mod.HaltIn = 0;
            } else if (urb->UrbPipeRequest.PipeHandle == BusHandle(0, 0x02)) {
                Trail("ro");
                Mod.HaltOut = 0;
            } else {
                Trail("r?");
            }
            break;
        case URB_FUNCTION_ABORT_PIPE:
            Trail(urb->UrbPipeRequest.PipeHandle == BusHandle(0, 0x81) ? "ai" : "ao");
            break;
        default:
            break;
        }
    }
    return BusDispatch(d, irp);
}

static DEVICE_OBJECT ModLower = { 2, ModDispatch, NULL };

/* ------------------------------------------------------------------ */
/* The core's side                                                    */
/* ------------------------------------------------------------------ */

static RDCUCL_HOST *CoreHost;
static RDCUCL_DEV *CoreDev;
static RDCUCL_INST *CoreInst;
static int Completed;

static void ReqDone(RDCUMS_REQ *r)
{
    (void)r;
    Completed++;
}

static void QueueDone(RDCUMS_REQ *r)
{
    *(int *)r->Context = ++Completed;
}

typedef struct {
    RDCUMS_REQ R;
    UCHAR Sense[18];
    UCHAR Data[DV_MAX];
} REQ;

static REQ Rq;

static void Rw(UCHAR op, ULONG lba, ULONG n, ULONG timeout)
{
    memset(&Rq, 0, sizeof(Rq));
    Rq.R.Unit = TheUnit;
    Rq.R.Cdb[0] = op;
    PutBe32(Rq.R.Cdb + 2, lba);
    Rq.R.Cdb[7] = (UCHAR)(n >> 8);
    Rq.R.Cdb[8] = (UCHAR)n;
    Rq.R.CdbLength = 10;
    Rq.R.Direction = (UCHAR)(op == 0x2A ? RDCUMS_DIR_OUT : RDCUMS_DIR_IN);
    Rq.R.SenseRoom = 18;
    Rq.R.Sense = Rq.Sense;
    Rq.R.Data = Rq.Data;
    Rq.R.DataLength = n * DV_BLOCK;
    Rq.R.TimeoutMs = timeout;
    Rq.R.Complete = ReqDone;
}

/* A command with no data. */
static void Plain(UCHAR op)
{
    memset(&Rq, 0, sizeof(Rq));
    Rq.R.Unit = TheUnit;
    Rq.R.Cdb[0] = op;
    Rq.R.CdbLength = 6;
    Rq.R.Direction = RDCUMS_DIR_NONE;
    Rq.R.SenseRoom = 18;
    Rq.R.Sense = Rq.Sense;
    Rq.R.Complete = ReqDone;
}

static int Verbose;

static void Show(const char *what)
{
    if (Verbose) {
        printf("  %s: %s\n", what, Mod.Trail);
    }
}

static void Exec(void)
{
    ModClear();
    RdcuMsExecute(CoreInst, &Rq.R);
    Show("request");
}

#define TRAIL(s) (strcmp(Mod.Trail, s " ") == 0)

static void ReadOk(const char *why)
{
    char what[160];

    Rw(0x28, 3, 1, 0);
    Exec();
    sprintf(what, "%s: a READ(10) after it is good", why);
    CHECK(Rq.R.Status == RDCUMS_S_SUCCESS && Rq.R.Transferred == DV_BLOCK &&
          memcmp(Rq.Data, Pat + 3 * DV_BLOCK, DV_BLOCK) == 0, what);
    sprintf(what, "%s: that READ(10) is one wrapper, one data transfer and one status", why);
    CHECK(TRAIL("C D S"), what);
}

static void Fresh(void)
{
    RDCUCL_STATUS s;
    RDCUMS_UNIT_INFO info;

    BusReset(CfgHigh, sizeof(CfgHigh));
    Bus.HighSpeed = 1;
    Bus.CtlUsbd = USBD_STATUS_STALL_PID;      /* the strings the core asks for: stalled */
    Bus.CtlNt = STATUS_UNSUCCESSFUL;
    ModReset();
    Arrived = Left = Changed = Completed = 0;
    TheUnit = NULL;
    GoneArmed = 0;
    ModClear();
    CoreHost = NULL;
    CoreDev = NULL;
    CoreInst = NULL;
    if (RdcuClWhCreate(&RdcuMsClass, NULL, &CoreHost) != RDCUCL_OK) {
        Fatal("Fresh: the host");
    }
    if (RdcuClAwBind(&ModLower, NULL, &CoreDev) != RDCUCL_OK) {
        Fatal("Fresh: the bind");
    }
    s = RdcuMsClass.Attach(CoreHost, CoreDev, 0, &CoreInst);
    if (s != RDCUCL_OK || CoreInst == NULL) {
        printf("Fresh: Attach answered %d, trail %s\n", (int)s, Mod.Trail);
        Fatal("Fresh: the attach");
    }
    RdcuMsUnitInfo(TheUnit, &info);
    (void)info;
    Show("attach");
}

static void Done(void)
{
    CHECK(Mod.BadFlags == 0, "every transfer on IN carried the IN direction and short-transfer-ok, none on OUT the IN direction");
    if (CoreInst != NULL) {
        RdcuMsClass.Detach(CoreInst);
        CoreInst = NULL;
    }
    if (CoreDev != NULL) {
        RdcuClAwUnbind(CoreDev);
        CoreDev = NULL;
    }
    if (CoreHost != NULL) {
        RdcuClWhDelete(CoreHost);
        CoreHost = NULL;
    }
}

/* ------------------------------------------------------------------ */
/* The proofs                                                         */
/* ------------------------------------------------------------------ */

static void TestAttach(void)
{
    RDCUMS_UNIT_INFO info;
    long base = Allocs;

    Fresh();
    CHECK(TRAIL("M C D S C S C D i! ri S C D S"),
          "attach: GET MAX LUN, then INQUIRY, TEST UNIT READY, MODE SENSE and READ CAPACITY, each a wrapper, its data stage (not TEST UNIT READY's) and its status wrapper; MODE SENSE's short data followed by the Bulk-In stall, the IN pipe reset, the status read");
    CHECK(Arrived == 1 && TheUnit != NULL, "attach: one unit given to the host");
    RdcuMsUnitInfo(TheUnit, &info);
    CHECK(info.Number == 0 && info.Protocol == 0x50 && info.BlockSize == DV_BLOCK &&
          info.LastLba == DV_BLOCKS - 1 && info.MediumReady == 1 && info.WriteProtect == 0 && info.Type == 0,
          "attach: the unit as the device answered: Bulk-Only, 512-byte blocks, 256 of them, ready, not protected");
    CHECK(memcmp(info.Inquiry + 8, "RDCTEST ", 8) == 0, "attach: the INQUIRY's answer kept");
    CHECK(info.MaxXfer == 240UL * 512UL, "attach: the largest command of a high-speed device, 240 blocks");
    CHECK(Mod.Cbws == Mod.Csws && Mod.Cbws >= 3, "attach: every wrapper had its status wrapper, at least INQUIRY, TEST UNIT READY and READ CAPACITY");
    CHECK(Mod.BotResets == 0 && !strstr(Mod.Trail, "?") && !strstr(Mod.Trail, "D!") && !strstr(Mod.Trail, "S!"),
          "attach: no Bulk-Only reset and no stall other than the one after MODE SENSE's short data");
    CHECK(Bus.Selects >= 1 && LocksHeld == 0, "attach: the configuration selected, no lock held");
    Done();
    CHECK(Left == 1 && TheUnit == NULL, "detach: the unit given back to the host");
    CHECK(Allocs == base && LocksHeld == 0 && DpcHead == NULL, "detach: no memory, lock or DPC left");
}

static void TestOneCommand(void)
{
    int i;
    long base = Allocs;
    int submits;

    Fresh();

    /* one command: a read of one block */
    submits = Bus.Submits;
    Rw(0x28, 5, 1, 0);
    Exec();
    CHECK(Rq.R.Status == RDCUMS_S_SUCCESS && Rq.R.ScsiStatus == 0 && Rq.R.Transferred == DV_BLOCK,
          "one command: READ(10) of a block succeeds with the block's bytes counted");
    CHECK(memcmp(Rq.Data, Pat + 5 * DV_BLOCK, DV_BLOCK) == 0, "one command: the block is the device's block 5");
    CHECK(TRAIL("C D S") && Bus.Submits - submits == 3, "one command: wrapper, data and status, three transfers, nothing else");
    CHECK(Mod.Tag != 0 && Mod.Dlen == DV_BLOCK && Mod.Dir == 0x80, "one command: the wrapper's tag, length and direction as the command's");

    /* a write of four blocks, read back */
    Rw(0x2A, 20, 4, 0);
    for (i = 0; i < (int)(4 * DV_BLOCK); i++) {
        Rq.Data[i] = (UCHAR)(i * 3 + 1);
    }
    Exec();
    CHECK(Rq.R.Status == RDCUMS_S_SUCCESS && Rq.R.Transferred == 4 * DV_BLOCK && TRAIL("C D S"),
          "one command: WRITE(10) of four blocks, one data transfer, status good");
    for (i = 0; i < (int)(4 * DV_BLOCK); i++) {
        if (Disk[20 * DV_BLOCK + (ULONG)i] != (UCHAR)(i * 3 + 1)) {
            break;
        }
    }
    CHECK(i == (int)(4 * DV_BLOCK), "one command: the four blocks are on the device's medium");
    Rw(0x28, 20, 4, 0);
    Exec();
    CHECK(Rq.R.Status == RDCUMS_S_SUCCESS && memcmp(Rq.Data, Disk + 20 * DV_BLOCK, 4 * DV_BLOCK) == 0,
          "one command: and read back");

    /* 64 KB, the data stage in the pipe's parts of 32 KB */
    Rw(0x28, 64, 128, 0);
    Exec();
    CHECK(Rq.R.Status == RDCUMS_S_SUCCESS && Rq.R.Transferred == 65536UL &&
          memcmp(Rq.Data, Pat + 64 * DV_BLOCK, 65536UL) == 0, "one command: 64 KB read whole");
    CHECK(TRAIL("C D D S") && Mod.BotResets == 0, "one command: 64 KB is two data transfers of 32 KB between one wrapper and one status");

    Rw(0x2A, 64, 192, 0);
    for (i = 0; i < 192; i++) {
        memset(Rq.Data + (ULONG)i * DV_BLOCK, i, DV_BLOCK);
    }
    Exec();
    CHECK(Rq.R.Status == RDCUMS_S_SUCCESS && Rq.R.Transferred == 192UL * DV_BLOCK &&
          memcmp(Rq.Data, Disk + 64 * DV_BLOCK, 192UL * DV_BLOCK) == 0,
          "large write: the 64 KiB command and the remaining 32 KiB both reach the medium");
    CHECK(TRAIL("C D D S C D S") && Mod.BotResets == 0,
          "large write: two commands each receive a status wrapper");

    /* given by RdcuMsSubmit, completed in Work, not before */
    Rw(0x28, 9, 2, 0);
    ModClear();
    {
        ULONG nb = 0;
        CHECK(RdcuMsSubmit(CoreInst, &Rq.R) == RDCUCL_OK && Completed == 0 && Mod.Trail[0] == 0,
              "one command: RdcuMsSubmit queues it; nothing sent, nothing completed");
        (void)RdcuMsClass.Work(CoreInst, &nb);
        CHECK(Completed == 1 && Rq.R.Status == RDCUMS_S_SUCCESS && Rq.R.Transferred == 2 * DV_BLOCK &&
              memcmp(Rq.Data, Pat + 9 * DV_BLOCK, 2 * DV_BLOCK) == 0 && TRAIL("C D S"),
              "one command: Work runs it and completes it once");
    }

    /* New commands remain FIFO behind a continuation of the running I/O. */
    {
        RDCUMS_REQ next;
        RDCUMS_REQ continued;
        RDCUMS_REQ last;
        int nextOrder = 0, continuedOrder = 0, lastOrder = 0;
        ULONG nb = 0;

        Rw(0x28, 9, 2, 0);
        next = Rq.R;
        next.Complete = QueueDone;
        next.Context = &nextOrder;
        continued = next;
        continued.Flags = RDCUMS_RQ_CONTINUE_IO;
        continued.Context = &continuedOrder;
        last = next;
        last.Context = &lastOrder;
        Completed = 0;
        CHECK(RdcuMsSubmit(CoreInst, &next) == RDCUCL_OK &&
              RdcuMsSubmit(CoreInst, &continued) == RDCUCL_OK &&
              RdcuMsSubmit(CoreInst, &last) == RDCUCL_OK, "continuation: all three commands queued");
        (void)RdcuMsClass.Work(CoreInst, &nb);
        CHECK(continuedOrder == 1 && nextOrder == 2 && lastOrder == 3,
              "continuation: finish the current I/O, then resume FIFO order");

        continuedOrder = nextOrder = Completed = 0;
        CHECK(RdcuMsSubmit(CoreInst, &continued) == RDCUCL_OK &&
              RdcuMsSubmit(CoreInst, &next) == RDCUCL_OK, "continuation: queue into empty queue, then append");
        (void)RdcuMsClass.Work(CoreInst, &nb);
        CHECK(continuedOrder == 1 && nextOrder == 2,
              "continuation: appending to a formerly empty queue keeps both commands");
    }

    /* a command the device fails: CHECK CONDITION and its sense */
    Rw(0x28, 7, 1, 0);
    Mod.Fault = F_FAIL;
    ModClear();
    RdcuMsExecute(CoreInst, &Rq.R);
    CHECK((Rq.R.Status & 0x7F) == RDCUMS_S_ERROR && Rq.R.ScsiStatus == 2, "failed command: error, SCSI status CHECK CONDITION");
    CHECK((Rq.R.Status & RDCUMS_S_SENSE_VALID) != 0 && Rq.R.SenseLength >= 14 && Rq.Sense[2] == 3 &&
          Rq.Sense[12] == 0x11, "failed command: the device's sense data, MEDIUM ERROR 11h, given to the host");
    CHECK(TRAIL("C D! ri S C D S") && Mod.BotResets == 0,
          "failed command: a failed status is no reason for a reset");
    ReadOk("failed command");

    /* a command past the medium's end */
    Rw(0x28, 255, 2, 0);
    Exec();
    CHECK((Rq.R.Status & 0x7F) == RDCUMS_S_ERROR && Rq.Sense[2] == 5 && Rq.Sense[12] == 0x21 && Mod.BotResets == 0,
          "failed command: a read past the last block, ILLEGAL REQUEST 21h, no reset");
    ReadOk("a read past the end");

    Done();
    CHECK(Allocs == base && LocksHeld == 0 && DpcHead == NULL, "one command: no memory, lock or DPC left");
}

/* Less data than the host asked for (case 5, Hi > Di, section 6.7.2): the
   device ends the data with a short packet, or not, and stalls the Bulk-In
   pipe; the host keeps the data received, clears the pipe and reads the
   status wrapper, which says how much of the data counts. */
static void TestShort(void)
{
    long base = Allocs;

    Fresh();

    /* 100 bytes of a block's 512, ended by a short packet, then the stall */
    Rw(0x28, 6, 1, 0);
    Mod.Cap = 100;
    Exec();
    CHECK(TRAIL("C D i! ri S") && Mod.BotResets == 0,
          "short data: after the short packet the status read stalls, the IN pipe is reset, the status read again; no Bulk-Only reset");
    CHECK((Rq.R.Status & 0x7F) == RDCUMS_S_ERROR && Rq.R.ScsiStatus == 0 && Rq.R.Transferred == 100 &&
          memcmp(Rq.Data, Pat + 6 * DV_BLOCK, 100) == 0,
          "short data: a READ(10) short of its blocks is an error, the 100 bytes received counted and kept");
    ReadOk("short data");

    /* 512 bytes of two blocks' 1024, no short packet: the stall ends the transfer */
    Rw(0x28, 10, 2, 0);
    Mod.Cap = DV_BLOCK;
    Mod.Fault = F_NOSHORT;
    Exec();
    CHECK(TRAIL("C D! ri S") && Mod.BotResets == 0,
          "short data, no short packet: the data stage stalled, the IN pipe reset, the status read; no Bulk-Only reset");
    CHECK((Rq.R.Status & 0x7F) == RDCUMS_S_ERROR && Rq.R.ScsiStatus == 0 && Rq.R.Transferred == DV_BLOCK &&
          memcmp(Rq.Data, Pat + 10 * DV_BLOCK, DV_BLOCK) == 0,
          "short data, no short packet: the 512 bytes moved before the stall counted and kept (section 6.7.2, the host accepts the data received)");
    ReadOk("short data, no short packet");

    /* 32 KB of 64 KB: the device's data ends with the first of the pipe's parts, the second stalls */
    Rw(0x28, 64, 128, 0);
    Mod.Cap = 32768UL;
    Exec();
    CHECK(TRAIL("C D i! ri S") && Mod.BotResets == 0,
          "short data at a part's end: the next part stalls, the IN pipe is reset, the status read; no Bulk-Only reset");
    CHECK((Rq.R.Status & 0x7F) == RDCUMS_S_ERROR && Rq.R.Transferred == 32768UL &&
          memcmp(Rq.Data, Pat + 64 * DV_BLOCK, 32768UL) == 0,
          "short data at a part's end: the 32 KB received counted and kept");
    ReadOk("short data at a part's end");

    CHECK(Mod.HaltIn == 0 && Mod.HaltOut == 0, "short data: no halt left on the device");
    Done();
    CHECK(Allocs == base && LocksHeld == 0 && DpcHead == NULL, "short data: no memory, lock or DPC left");
}

static void TestStall(void)
{
    long base = Allocs;
    int resets;

    Fresh();

    /* the data stage stalls: the pipe is reset, the status read, the sense taken */
    Rw(0x28, 11, 1, 0);
    Mod.Fault = F_STALL_DATA;
    resets = Bus.PipeResets;
    ModClear();
    RdcuMsExecute(CoreInst, &Rq.R);
    Show("data stall");
    CHECK((Rq.R.Status & 0x7F) == RDCUMS_S_ERROR && (Rq.R.Status & RDCUMS_S_SENSE_VALID) != 0 &&
          Rq.Sense[2] == 3, "stall: a data stage stalled fails the request with the device's sense");
    CHECK(TRAIL("C D! ri S C D S"), "stall: after the stalled data, the IN pipe reset, the status read, then REQUEST SENSE");
    CHECK(Bus.PipeResets - resets == 1 && Mod.BotResets == 0 && strchr(Mod.Trail, 'X') == NULL,
          "stall: one pipe reset, no Bulk-Only reset");
    CHECK(strstr(Mod.Trail, "ri S C") != NULL, "stall: the core read the sense data by a command of its own (REQUEST SENSE) next");
    ReadOk("data stall");

    /* the status wrapper stalls once: reset the pipe and read it again */
    Rw(0x28, 12, 1, 0);
    Mod.Fault = F_STALL_CSW1;
    Exec();
    CHECK(Rq.R.Status == RDCUMS_S_SUCCESS && Rq.R.Transferred == DV_BLOCK && memcmp(Rq.Data, Pat + 12 * DV_BLOCK, DV_BLOCK) == 0,
          "stall: a status wrapper stalled once, read again, the command a success");
    CHECK(TRAIL("C D S! ri S") && Mod.BotResets == 0, "stall: the pipe reset between the two reads, no Bulk-Only reset");
    ReadOk("status stall");

    /* the status wrapper stalls twice: reset recovery */
    Rw(0x28, 13, 1, 0);
    Mod.Fault = F_STALL_CSW2;
    Exec();
    CHECK((Rq.R.Status & 0x7F) == RDCUMS_S_ERROR, "stall: a status wrapper stalled twice fails the request");
    CHECK(TRAIL("C D S! ri S! ri X ri ro"),
          "stall: each stall of the status wrapper answered by the IN pipe's reset, then reset recovery: the Bulk-Only reset, both halts cleared");
    ReadOk("two status stalls");

    Done();
    CHECK(Allocs == base && LocksHeld == 0 && DpcHead == NULL, "stall: no memory, lock or DPC left");
}

static void TestRecovery(void)
{
    long base = Allocs;

    Fresh();

    /* a phase error: reset recovery, in the order of section 5.3.4 */
    Rw(0x28, 14, 1, 0);
    Mod.Fault = F_PHASE;
    Exec();
    CHECK((Rq.R.Status & 0x7F) == RDCUMS_S_ERROR && Rq.R.Transferred == 0, "recovery: a phase error fails the request");
    CHECK(TRAIL("C D S X ri ro") && Mod.BotResets == 1,
          "recovery: phase error: the Bulk-Only reset, then the IN pipe, then the OUT pipe cleared");
    ReadOk("a phase error");

    /* a status wrapper of another tag */
    Rw(0x28, 15, 1, 0);
    Mod.Fault = F_BADTAG;
    Exec();
    CHECK((Rq.R.Status & 0x7F) == RDCUMS_S_ERROR, "recovery: a status wrapper of another tag fails the request");
    CHECK(TRAIL("C D S X ri ro"), "recovery: the tag mismatch: reset, then both halts cleared");
    ReadOk("a wrong tag");

    /* a wrapper the device stalls (the OUT pipe halted): cleared by recovery */
    Mod.HaltOut = 1;
    Rw(0x28, 16, 1, 0);
    Exec();
    CHECK((Rq.R.Status & 0x7F) == RDCUMS_S_ERROR && TRAIL("o! X ri ro") && Mod.HaltOut == 0,
          "recovery: a command block wrapper stalled: the Bulk-Only reset, both halts cleared, the halt gone");
    ReadOk("a stalled wrapper");

    Done();
    CHECK(Allocs == base && LocksHeld == 0 && DpcHead == NULL, "recovery: no memory, lock or DPC left");
}

static unsigned long QualifiedBot;

static void BotQualified(RDCUMS_INST *Inst, ULONG Gen)
{
    CHECK(Inst == CoreInst && Gen == 71, "BOT qualifier reports the current device generation");
    QualifiedBot++;
}

static void TestQualification(void)
{
    ULONG nb;
    int fail;
    long base = Allocs;

    for (fail = 0; fail <= 1; fail++) {
        Fresh();
        Mod.FailBotReset = fail;
        QualifiedBot = 0;
        ModClear();
        CHECK(RdcuMsStartQualification(CoreInst, 71, BotQualified),
              "BOT qualification arms one private generation");
        (void)RdcuMsClass.Work(CoreInst, &nb);
        if (fail) {
            CHECK(QualifiedBot == 0 && Mod.BotResets == 1 && TRAIL("X ri ro"),
                  "failed BOT reset leaves the fence set even with both pipe clears");
            Rw(0x28, 3, 1, 0);
            Exec();
            CHECK(Rq.R.Status != RDCUMS_S_SUCCESS && Mod.Trail[0] == 0,
                  "ordinary command cannot send on an unqualified transport");
        } else {
            CHECK(QualifiedBot == 1 && Mod.BotResets == 1 && TRAIL("X ri ro C S C D S"),
                  "successful BOT reset and complete probes release the gate");
            ReadOk("qualified Bulk-Only");
        }
        Done();
        CHECK(Allocs == base && LocksHeld == 0 && DpcHead == NULL,
              "BOT qualification releases its work on detach");
    }
}

static void TestTimeout(void)
{
    long base = Allocs;
    ULONGLONG t0;
    int aborts;

    Fresh();

    /* a data stage never answered, the host's bound of 3 s */
    Rw(0x28, 17, 1, 3000);
    Mod.Fault = F_SILENT_DATA;
    aborts = Bus.Aborts;
    t0 = Now;
    Exec();
    CHECK((Rq.R.Status & 0x7F) == RDCUMS_S_ERROR, "timeout: a data stage never answered fails the request");
    CHECK(Now - t0 >= (ULONGLONG)3000 * 10000UL && Now - t0 < (ULONGLONG)6000 * 10000UL,
          "timeout: it waited the 3 s the host asked, not the core's 20 s");
    CHECK(Bus.Aborts >= 1, "timeout: the transfer kept was ended by the pipe's abort");
    CHECK(Bus.PendCount == 0, "timeout: none is left on the bus");
    CHECK(Mod.Held == 1, "timeout: the device kept one transfer");
    CHECK(TRAIL("C D? ai X ri ro") && Mod.BotResets == 1,
          "timeout: reset recovery after it: the Bulk-Only reset, both halts cleared");
    (void)aborts;
    ReadOk("a data stage timed out");

    /* a status wrapper never answered */
    Rw(0x28, 18, 1, 3000);
    Mod.Fault = F_SILENT_CSW;
    Mod.Held = 0;
    t0 = Now;
    Exec();
    CHECK((Rq.R.Status & 0x7F) == RDCUMS_S_ERROR && Now - t0 >= (ULONGLONG)3000 * 10000UL &&
          Now - t0 < (ULONGLONG)9000 * 10000UL, "timeout: a status wrapper never answered fails the request after the 3 s");
    CHECK(TRAIL("C D S? ai X ri ro") && Bus.PendCount == 0,
          "timeout: the status read cancelled, then reset recovery");
    ReadOk("a status wrapper timed out");

    /* a command block wrapper never answered (the core's own 5 s) */
    Rw(0x28, 19, 1, 0);
    Mod.Fault = F_SILENT_CBW;
    t0 = Now;
    Exec();
    CHECK((Rq.R.Status & 0x7F) == RDCUMS_S_ERROR && Now - t0 >= (ULONGLONG)5000 * 10000UL &&
          Now - t0 < (ULONGLONG)15000 * 10000UL, "timeout: a command block wrapper never answered fails the request after the core's 5 s");
    CHECK(TRAIL("C? ao X ri ro") && Bus.PendCount == 0,
          "timeout: the wrapper cancelled, then reset recovery");
    ReadOk("a command block wrapper timed out");

    /* with no bound of the host's, the core's own 20 s for a stage */
    Rw(0x28, 21, 1, 0);
    Mod.Fault = F_SILENT_DATA;
    t0 = Now;
    Exec();
    CHECK((Rq.R.Status & 0x7F) == RDCUMS_S_ERROR && Now - t0 >= (ULONGLONG)20000 * 10000UL &&
          Now - t0 < (ULONGLONG)40000 * 10000UL, "timeout: with no bound asked, the core's 20 s for a stage");
    CHECK(TRAIL("C D? ai X ri ro"), "timeout: the same recovery after the 20 s");
    ReadOk("the core's own bound");

    Done();
    CHECK(Allocs == base && LocksHeld == 0 && DpcHead == NULL, "timeout: no memory, lock or DPC left");
}

static void TestCacheFlush(void)
{
    static const UCHAR sync10[10] = { 0x35, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    long base = Allocs;
    ULONGLONG t0;
    RDCUCL_STATUS status;

    Fresh();
    ModClear();
    status = RdcuMsFlush(TheUnit);
    CHECK(status == RDCUCL_OK && TRAIL("C S") && memcmp(Mod.Cdb, sync10, sizeof(sync10)) == 0,
          "flush: SYNCHRONIZE CACHE(10), IMMED clear, no data stage");

    ModClear();
    Mod.Fault = F_UNSUPPORTED;
    status = RdcuMsFlush(TheUnit);
    CHECK(status == RDCUCL_OK && TRAIL("C S C D S") && Mod.BotResets == 0,
          "flush: unsupported is success after REQUEST SENSE, with no reset");

    ModClear();
    Mod.Fault = F_SILENT_CSW;
    t0 = Now;
    status = RdcuMsFlush(TheUnit);
    CHECK(status == RDCUCL_E_IO && Now - t0 >= (ULONGLONG)20000 * 10000UL &&
          Now - t0 < (ULONGLONG)40000 * 10000UL, "flush: an unanswered status fails within the transport bound");
    CHECK(TRAIL("C S? ai X ri ro") && Bus.PendCount == 0,
          "flush: the timeout cancels the status read and recovers the pipes");
    ReadOk("a flush status timed out");

    ModClear();
    Mod.Fault = F_GONE_CSW;
    status = RdcuMsFlush(TheUnit);
    CHECK(status == RDCUCL_E_GONE && TRAIL("C S-gone") && Bus.PendCount == 0,
          "flush: unplug at status reports a gone device and leaves no transfer");

    Done();
    CHECK(Allocs == base && LocksHeld == 0 && DpcHead == NULL, "flush: no memory, lock or DPC left");
}

static void TestWriteProtectFlush(void)
{
    long base = Allocs;
    int datas;
    int moved;
    RDCUCL_STATUS status;

    Fresh();
    for (moved = 0; moved <= 1; moved++) {
        Rw(0x2A, 3, 1, 0);
        memset(Rq.Data, 0xA5, DV_BLOCK);
        Mod.Fault = moved ? F_PROTECT_MOVED : F_PROTECT;
        datas = Mod.Datas;
        Exec();
        CHECK(Rq.R.Status == (RDCUMS_S_ERROR | RDCUMS_S_SENSE_VALID) &&
              Rq.R.Transferred == 0 && Rq.Sense[2] == 7 && Rq.Sense[12] == 0x27,
              "full-residue WRITE reports zero bytes and DATA PROTECT");
        CHECK(Mod.Datas == datas + moved + 1 &&
              (memcmp(Disk + 3 * DV_BLOCK, Rq.Data, DV_BLOCK) == 0) == moved,
              "the fake bus completed only sense data or both write and sense data");

        ModClear();
        Mod.Fault = F_PROTECT;
        status = RdcuMsFlush(TheUnit);
        CHECK(status == (moved ? RDCUCL_E_IO : RDCUCL_OK) &&
              TRAIL("C S C D S") && Mod.BotResets == 0,
              moved ? "write-protected flush fails after the data phase moved bytes" :
                      "write-protected flush succeeds after a clean refusal");
    }
    Done();
    CHECK(Allocs == base && LocksHeld == 0 && DpcHead == NULL,
          "write-protected flush: no memory, lock or DPC left");
}

static void TestDetach(void)
{
    long base = Allocs;
    int submits;

    /* gone at the command block wrapper */
    Fresh();
    Rw(0x28, 22, 1, 0);
    Mod.Fault = F_GONE_CBW;
    Exec();
    CHECK(Rq.R.Status == RDCUMS_S_NO_DEVICE && Rq.R.Transferred == 0, "detach: a device gone at the wrapper: the request answered as no device");
    CHECK(TRAIL("C-gone") && Mod.BotResets == 0 && strstr(Mod.Trail, "ri") == NULL,
          "detach: nothing sent after the answer that said gone: no reset, no halt cleared");
    submits = Bus.Submits;
    Rw(0x28, 23, 1, 0);
    Exec();
    CHECK(Rq.R.Status == RDCUMS_S_NO_DEVICE && Bus.Submits == submits && Mod.Trail[0] == 0,
          "detach: a later request answered as no device with nothing sent");
    Done();
    CHECK(Left == 1 && TheUnit == NULL, "detach: the unit given back at the detach");
    CHECK(Allocs == base && LocksHeld == 0 && DpcHead == NULL && Bus.PendCount == 0,
          "detach: no memory, lock, DPC or transfer left");

    /* the device goes while the data stage waits */
    Fresh();
    Rw(0x28, 24, 1, 0);
    Mod.Fault = F_GONE_DATA;
    Exec();
    CHECK(Rq.R.Status == RDCUMS_S_NO_DEVICE, "detach: the device gone while the data stage waits: the request answered as no device");
    CHECK(TRAIL("C D? gone") && Mod.BotResets == 0 && strstr(Mod.Trail, "ri") == NULL &&
          strstr(Mod.Trail, " X") == NULL, "detach: the waiting transfer ended with the device, no recovery tried");
    submits = Bus.Submits;
    Plain(0x00);
    Exec();
    CHECK(Rq.R.Status == RDCUMS_S_NO_DEVICE && Bus.Submits == submits, "detach: the next request, a TEST UNIT READY, no device, nothing sent");
    Done();
    CHECK(Left == 1 && Allocs == base && LocksHeld == 0 && DpcHead == NULL && Bus.PendCount == 0,
          "detach: the unit back, no memory, lock, DPC or transfer left");

    /* gone at the status wrapper */
    Fresh();
    Rw(0x28, 25, 1, 0);
    Mod.Fault = F_GONE_CSW;
    Exec();
    CHECK(Rq.R.Status == RDCUMS_S_NO_DEVICE && TRAIL("C D S-gone"), "detach: gone at the status wrapper: no device, no recovery");
    Done();
    CHECK(Left == 1 && Allocs == base && LocksHeld == 0 && DpcHead == NULL, "detach: and nothing left");

    /* a detach with the device still there: every pipe closed, nothing left */
    Fresh();
    ReadOk("before a detach");
    Done();
    CHECK(Left == 1 && Allocs == base && LocksHeld == 0 && DpcHead == NULL && Bus.PendCount == 0,
          "detach: the device still there: the unit back, nothing left");
}

/* The pull on a stack that ends nothing after it (record 0031, section
   14; docs/testing/storage-probe-98-me.md, reading 12, the requests left
   unanswered on ME): every request answered in bounded time, and none
   waits after the first. */
static void TestPull(void)
{
    long base = Allocs;
    ULONGLONG t0;
    int urbs;

    Fresh();
    ReadOk("before the pull");
    Bus.Deaf = 1;
    Rw(0x28, 26, 1, 0);
    t0 = Now;
    Exec();
    CHECK(Rq.R.Status == RDCUMS_S_KEPT && Rq.R.Transferred == 0,
          "pull: the request answered kept: its wrapper kept by the stack, no bytes");
    CHECK(Now - t0 >= (ULONGLONG)11000 * 10000UL && Now - t0 < (ULONGLONG)12000 * 10000UL,
          "pull: in bounded time: the wrapper's 5 s, then the cancel's drain, its abort left after 6 s");
    urbs = Bus.Urbs;
    t0 = Now;
    Rw(0x28, 27, 1, 0);
    Exec();
    CHECK(Rq.R.Status == RDCUMS_S_NO_DEVICE && Now == t0 && Bus.Urbs == urbs && Bus.DeafKept == 2,
          "pull: the next request answered as no device at once, nothing sent");
    Plain(0x00);
    Exec();
    CHECK(Rq.R.Status == RDCUMS_S_NO_DEVICE && Now == t0, "pull: so is a TEST UNIT READY");
    Done();
    CHECK(Left == 1 && TheUnit == NULL && LocksHeld == 0 && DpcHead == NULL,
          "pull: detached and unbound with nothing waiting; the unit given back");
    /* the stack ends what it held, late: nothing completed again */
    Bus.Deaf = 0;
    while (Bus.PendCount != 0) {
        BusEnd(0, USBD_STATUS_CANCELED, STATUS_CANCELLED, 0);
    }
    RunDpcs();
    CHECK(Completed == 0 && LocksHeld == 0 && DpcHead == NULL && Allocs > base,
          "pull: the late ends complete nothing; the kept transfer's memory stays for the run");
}

/* ------------------------------------------------------------------ */
/* The WDM host's own executor                                        */
/* ------------------------------------------------------------------ */

typedef struct {
    RDCUMS_REQ R;
    UCHAR Sense[18];
    UCHAR Data[2052];
} XE_REQ;

static KEVENT XeDone;
static RDCUMS_REQ *XeLast;
static XT *XeOn;
static int XeCount;

static void XeComplete(RDCUMS_REQ *r)
{
    XeLast = r;
    XeOn = XtCur;
    XeCount++;
    (void)KeSetEvent(&XeDone, IO_NO_INCREMENT, FALSE);
}

/* A request as the storage side gives it (rdcumsis.c, IsReq and
   IsSubmit): its CDB, no data where it moves none, its sense room. */
static void XeReq(XE_REQ *q, const UCHAR *cdb, UCHAR cdbLength, UCHAR dir, ULONG bytes)
{
    memset(q, 0, sizeof(*q));
    q->R.Unit = TheUnit;
    memcpy(q->R.Cdb, cdb, cdbLength);
    q->R.CdbLength = cdbLength;
    q->R.Direction = dir;
    q->R.SenseRoom = 18;
    q->R.Sense = q->Sense;
    q->R.Data = bytes != 0 ? q->Data : NULL;
    q->R.DataLength = bytes;
    q->R.TimeoutMs = 10000;
    q->R.Complete = XeComplete;
}

/* Given by RdcuMsSubmit from the test's stack; the test's stack then waits
   for its completion for up to 30 s of the test's time, which only the
   executor's run of Work can give. 1 when it came, once, on the executor. */
static int XeSubmit(XE_REQ *q)
{
    LARGE_INTEGER t;
    RDCUCL_INST *inst = CoreInst;
    NTSTATUS w;
    int before = XeCount;

    XeLast = NULL;
    XeOn = NULL;
    ModClear();
    if (RdcuMsSubmit(inst, &q->R) != RDCUCL_OK) {
        return 0;
    }
    if (XeCount != before) {
        return 0;               /* completed inside the submission */
    }
    t.QuadPart = -(LONGLONG)30000 * 10000;
    w = KeWaitForSingleObject(&XeDone, Executive, KernelMode, FALSE, &t);
    Show("request on the executor");
    return w == STATUS_WAIT_0 && XeCount == before + 1 && XeLast == &q->R && XeOn == &Xt[0];
}

static void TestExecutor(void)
{
    static const UCHAR dvdCdb[12] = { 0xAD, 0, 0, 0, 0, 0, 0, 0, 0x08, 0x04, 0, 0 };
    static const UCHAR senseCdb18[6] = { 0x03, 0, 0, 0, 18, 0 };
    static const UCHAR senseCdb0[6] = { 0x03, 0, 0, 0, 0, 0 };
    static XE_REQ q;
    RDCUCL_HOST *host = NULL;
    long base = Allocs;
    int ok;

    BusReset(CfgHigh, sizeof(CfgHigh));
    Bus.HighSpeed = 1;
    Bus.CtlUsbd = USBD_STATUS_STALL_PID;
    Bus.CtlNt = STATUS_UNSUCCESSFUL;
    ModReset();
    Arrived = Left = Changed = Completed = 0;
    TheUnit = NULL;
    GoneArmed = 0;
    ModClear();
    XtOn = 1;
    XtCount = 0;
    XeCount = 0;
    KeInitializeEvent(&XeDone, SynchronizationEvent, FALSE);

    if (RdcuClWhCreate(&RdcuMsClass, NULL, &host) != RDCUCL_OK) {
        Fatal("TestExecutor: the host");
    }
    ok = RdcuClWhStart(host, &ModLower, NULL, 0) == RDCUCL_OK;
    CHECK(ok, "executor: the host started, Attach run on its executor");
    if (!ok) {
        RdcuClWhDelete(host);
        XtOn = 0;
        return;
    }
    CoreInst = RdcuClWhInst(host);
    CHECK(XtCount == 2 && Xt[0].Started && !Xt[0].Done && !Xt[1].Done,
          "executor: two threads made, the executor running Attach, the deferred thread made by it");
    CHECK(Arrived == 1 && TheUnit != NULL && CoreInst != NULL, "executor: the unit given to the host by Attach");

    /* READ DVD STRUCTURE, which the device refuses: CHECK CONDITION, the
       sense read and kept by the core, as in reading 14 */
    XeReq(&q, dvdCdb, 12, RDCUMS_DIR_IN, 2052);
    CHECK(XeSubmit(&q), "executor: READ DVD STRUCTURE completed once, on the executor, after its wake");
    CHECK((q.R.Status & 0x3F) == RDCUMS_S_ERROR && (q.R.Status & RDCUMS_S_SENSE_VALID) != 0 &&
          q.R.ScsiStatus == 2 && q.Sense[2] == 5 && q.Sense[12] == 0x20,
          "executor: READ DVD STRUCTURE refused: CHECK CONDITION, ILLEGAL REQUEST 20h");

    /* the recorded request: REQUEST SENSE, an allocation length of 18, no
       data buffer and a transfer length of 0 */
    XeReq(&q, senseCdb18, 6, RDCUMS_DIR_NONE, 0);
    CHECK(XeSubmit(&q), "executor: the recorded REQUEST SENSE with no data completed once, on the executor");
    CHECK(q.R.Status == RDCUMS_S_SUCCESS && q.R.ScsiStatus == 0 && q.R.Transferred == 0,
          "executor: the recorded REQUEST SENSE: GOOD, no data moved");
    CHECK(Mod.Trail[0] == 0, "executor: the recorded REQUEST SENSE answered by the core, nothing sent to the device");

    /* the kept sense went with it: a REQUEST SENSE with a buffer says none */
    XeReq(&q, senseCdb18, 6, RDCUMS_DIR_IN, 18);
    CHECK(XeSubmit(&q) && q.R.Status == RDCUMS_S_SUCCESS && q.R.Transferred == 18 && q.Data[0] == 0x70 &&
          (q.Data[2] & 0x0F) == 0 && q.Data[12] == 0,
          "executor: the sense kept from READ DVD STRUCTURE cleared by the request with no data");

    /* the same with an allocation length of 0 */
    XeReq(&q, dvdCdb, 12, RDCUMS_DIR_IN, 2052);
    CHECK(XeSubmit(&q) && (q.R.Status & 0x3F) == RDCUMS_S_ERROR, "executor: READ DVD STRUCTURE refused again");
    XeReq(&q, senseCdb0, 6, RDCUMS_DIR_NONE, 0);
    CHECK(XeSubmit(&q) && q.R.Status == RDCUMS_S_SUCCESS && q.R.Transferred == 0 && Mod.Trail[0] == 0,
          "executor: REQUEST SENSE of allocation length 0 and no data: GOOD on the executor, nothing sent");

    /* the kept sense stays for a request that asks for it */
    XeReq(&q, dvdCdb, 12, RDCUMS_DIR_IN, 2052);
    CHECK(XeSubmit(&q) && (q.R.Status & 0x3F) == RDCUMS_S_ERROR, "executor: READ DVD STRUCTURE refused a third time");
    XeReq(&q, senseCdb18, 6, RDCUMS_DIR_IN, 18);
    CHECK(XeSubmit(&q) && q.R.Transferred == 18 && (q.Data[2] & 0x0F) == 5 && q.Data[12] == 0x20,
          "executor: a REQUEST SENSE with a buffer after it is given the kept ILLEGAL REQUEST 20h");

    /* a good read on the executor after them */
    XeReq(&q, dvdCdb, 0, RDCUMS_DIR_IN, DV_BLOCK);
    q.R.Cdb[0] = 0x28;
    PutBe32(q.R.Cdb + 2, 4);
    q.R.Cdb[8] = 1;
    q.R.CdbLength = 10;
    CHECK(XeSubmit(&q) && q.R.Status == RDCUMS_S_SUCCESS && q.R.Transferred == DV_BLOCK &&
          memcmp(q.Data, Pat + 4 * DV_BLOCK, DV_BLOCK) == 0 && TRAIL("C D S"),
          "executor: a READ(10) after them good, on the executor");

    /* the stop: Detach on the executor, both threads ended and joined */
    CHECK(Xt[1].Started && !Xt[1].Done, "executor: the deferred thread ran to its wait");
    RdcuClWhStop(host);
    CHECK(Xt[0].Done && Xt[1].Done, "executor: the stop ended both threads");
    CHECK(Left == 1 && TheUnit == NULL, "executor: the unit given back at the detach");
    RdcuClWhDelete(host);
    CoreInst = NULL;
    XtReap();
    XtOn = 0;
    CHECK(Allocs == base && LocksHeld == 0 && DpcHead == NULL, "executor: no memory, lock or DPC left");
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_ARGS(rdcumsbwBody)
{
    int wx;

    Verbose = argc > 1 && strcmp(argv[1], "-v") == 0;
    /* the adapter's own tests, as rdcuclwx.c runs them, first: the same
       kernel and bus below this file's device */
    wx = RdcuClWxMain();
    if (wx != 0) {
        printf("FAIL: rdcuclwx.c's own checks failed first\n");
    }
    printf("-- the Bulk-Only proof --\n");
    TestAttach();
    TestOneCommand();
    TestShort();
    TestStall();
    TestRecovery();
    TestQualification();
    TestTimeout();
    TestCacheFlush();
    TestWriteProtectFlush();
    TestDetach();
    TestPull();
    TestExecutor();
    printf("rdcumsbw: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0 ? 1 : 0;
}
