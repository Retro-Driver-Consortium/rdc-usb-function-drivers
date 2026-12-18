/*
 * rdcuprwd.c - the printer Windows 98 front end, rdcuprn.sys (design record
 * 0040, section 4.2; roadmap task 11.1): the image's DriverEntry, its
 * function device on each printer class interface, its Plug and Play and
 * power, the printer engine (rdcupren.c, RdcuPrClass) bound over the URB
 * adapter by the WDM host (src/adapt/rdcuclwh.h), the link
 * \DosDevices\USBPRN<n> whose number is kept as the devnode's own PortName
 * (question 791), and the engine's upward interface served to the spooler's
 * port monitor through the IOCTL_USBPRINT_* codes. A WDM 1.0 file: it
 * imports only what Windows 98 first edition and Second Edition both
 * export.
 *
 * No device-kind logic: which interface is a printer, the alternate, the
 * 1284 id, the port names and the status byte are the engine's and its
 * pure part's (rdcuprco.c); the front end holds only what one system gives
 * a printer: the device, the link and port number, the timeouts it last
 * set, and the write's and read's end as the spooler sees them, by
 * usbprn.c's rules (usb-wdm-free at commit 8f8ad83, candidate
 * usb-wdm-free/usbprn/usbprn.c; its line numbers below). The control codes
 * and the WD_INFO and WD_TIMEOUTS forms are those of usb-wdm-free's
 * usbprn.h, kept here for the front end; the port monitor's lane shares
 * them.
 *
 * A write and a read are begun and ended by the engine's callbacks, one of
 * each at a time, the IRP pending until WriteDone or ReadDone and completed
 * with the bytes moved; a cancel of the IRP asks the engine to cancel, and
 * the callback then completes it STATUS_CANCELLED (question 942). Who
 * completes the IRP, and when RdcuPrCancel may name a direction, is the
 * protocol of record 0040, section 10.3 (WD_OP, WdTake). Power
 * requests pass down; a sleep is the front end's own flag, which refuses
 * new writes and reads STATUS_CANCELLED and ends those in flight the same
 * way, the sleep's request passed down once they have ended and a wake's
 * flag cleared once the stack below has come back, the engine's Suspend and
 * Resume not called (question 941; record 0033, question 650).
 *
 * Plug and Play, as rdcumswd.c (record 0029, section 9): the start passed
 * down first and the engine bound once the bus below has started; the
 * stop, the surprise removal and the removal each drop the link, free the
 * port and detach the engine before passing the request down; the queries
 * and cancels succeed and pass down; a request in flight holds the device,
 * and the removal waits for every one before the device goes (question
 * 757). The FDO is deleted at its last close when the removal came with
 * handles open (the port monitor keeps its link open), as usbprn.c
 * (UpRemove, 1360-1401).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <wdm.h>
#include "rdcuclwh.h"
#include "rdcuclaw.h"
#include "rdcuclut.h"
#include "rdcupren.h"
#include "rdcuprwd.h"
#include "rdcuplat.h"

#define WD_TAG          0x64727052UL    /* 'Rprd' */
#define WD_NAME_MAX     32              /* a device or link name, in characters */
#define WD_PORT_UNREAD  0xFFFFFFFFUL

/* One control deferred to the control work item. */
typedef struct WdCtl {
    struct WdCtl *Next;
    PIRP Irp;
} WD_CTL;

/* The write or the read a direction serves, from its dispatch to its
   completion (record 0040, section 10.3). Under the device lock. The IRP is
   completed by WdTake's caller once three things hold: its end is known
   (Ended), no front-end context is inside an engine call for it (Users),
   and its cancel routine will not run or has run (RoutineOff). Each of the
   three contexts that makes one of them true calls WdTake, so whichever is
   last completes it, once. */
typedef struct WdOp {
    PIRP        Irp;            /* NULL: the direction is free */
    LONG        Users;          /* the dispatch inside RdcuPrWrite or RdcuPrRead, the cancel work item inside RdcuPrCancel */
    BOOLEAN     Started;        /* the engine took it: RdcuPrCancel may name it */
    BOOLEAN     Ended;          /* EndStatus and EndInfo are its end */
    BOOLEAN     CancelWanted;   /* a cancel the work item is to make */
    BOOLEAN     RoutineOff;     /* its cancel routine taken back, or run */
    BOOLEAN     AnyCancel;      /* a cancel of the IRP turns every end into STATUS_CANCELLED, not a benign one only */
    UCHAR       Reserved[3];
    NTSTATUS    EndStatus;
    ULONG       EndInfo;
} WD_OP;

typedef struct WdDev {
    PDEVICE_OBJECT          Self;
    PDEVICE_OBJECT          Pdo;
    PDEVICE_OBJECT          Lower;
    RDCUCL_HOST            *Host;           /* while the engine is bound */
    struct WdDev           *Next;           /* the front end's list of devices */
    LONG                    Holds;          /* 1 the device, 1 a request until it ends */
    BOOLEAN                 Removed;
    UCHAR                   Reserved[3];
    KEVENT                  NoHolds;        /* notification: Holds reached 0 */
    KSPIN_LOCK              Lock;           /* Host, Started, Suspended, Gone, OpenCount, Writers, DeletePending, W and R, the cancel and control queues, HostUsers */
    BOOLEAN                 Started;
    BOOLEAN                 Suspended;      /* DevAsleep or SysAsleep */
    BOOLEAN                 Gone;
    BOOLEAN                 DevAsleep;      /* the last device set power left D0 */
    BOOLEAN                 SysAsleep;      /* the last system set power left working */
    UCHAR                   Reserved2[3];
    LONG                    OpenCount;
    LONG                    Writers;
    BOOLEAN                 DeletePending;
    UCHAR                   Reserved3[3];
    WD_OP                   W;              /* the write */
    WD_OP                   R;              /* the read */
    PIRP                    PowerPend[2];   /* a device's, a system's power-down waiting for W and R to end */
    BOOLEAN                 CancelQueued;   /* the cancel work item is queued or running: one at a time */
    UCHAR                   Reserved4[3];
    WORK_QUEUE_ITEM         CancelWork;     /* RdcuPrCancel, and an IRP its cancel routine left, off a DISPATCH_LEVEL path */
    WD_CTL                 *ControlHead;    /* controls waiting on the control work item */
    WD_CTL                 *ControlTail;
    BOOLEAN                 ControlQueued;  /* the control work item is queued */
    UCHAR                   Reserved5[3];
    WORK_QUEUE_ITEM         ControlWork;    /* the waiting controls, one at a time */
    LONG                    HostUsers;      /* callers inside a function that uses the host */
    KEVENT                  NoHostUsers;    /* notification: HostUsers reached 0 */
    ULONG                   Tag;            /* \Device\UsbPrnF<Tag> */
    ULONG                   PortNumber;     /* n of USB00n, 0 before start */
    BOOLEAN                 PortHeld;       /* PortNumber's bit in WdLive is ours */
    BOOLEAN                 LinkMade;
    UCHAR                   Reserved6[2];
    ULONG                   WriteMs, ReadMs;/* the timeouts last set */
    ULONG                   LastWriteBytes;
    BOOLEAN                 LastWriteShort;
    UCHAR                   Reserved7[3];
} WD_DEV;

static KSPIN_LOCK WdListLock;
static WD_DEV *WdList;
static KSPIN_LOCK WdLiveLock;
static UCHAR    WdLive[RDCUPR_PORT_MAX / 8 + 1]; /* port numbers of started printers */
static KEVENT   WdAssignLock;                   /* one port assignment at a time */
static LONG     WdTagCounter;

/* ------------------------------------------------------------------ */
/* Small helpers                                                      */
/* ------------------------------------------------------------------ */

static NTSTATUS WdComplete(PIRP Irp, NTSTATUS s, ULONG info)
{
    Irp->IoStatus.Status = s;
    Irp->IoStatus.Information = info;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return s;
}

static BOOLEAN WdHold(WD_DEV *d)
{
    (void)InterlockedIncrement(&d->Holds);
    if (d->Removed) {
        if (InterlockedDecrement(&d->Holds) == 0) {
            (void)KeSetEvent(&d->NoHolds, IO_NO_INCREMENT, FALSE);
        }
        return FALSE;
    }
    return TRUE;
}

static void WdRelease(WD_DEV *d)
{
    if (InterlockedDecrement(&d->Holds) == 0) {
        (void)KeSetEvent(&d->NoHolds, IO_NO_INCREMENT, FALSE);
    }
}

/* The engine's instance for a caller about to use it, the caller counted so
   that the host is not deleted under it (WdUnbind waits for the count to
   reach 0); NULL when no host is bound. The caller must call WdHostDone
   once it is finished, and only for a non-NULL instance: the count is taken
   only then, so a host that is bound but whose start or bind has not
   finished leaves no leaked count (the host is published only once both
   have, so RdcuClWhInst answers non-NULL whenever a host is bound).
   Context: any; no lock held. */
static RDCUCL_INST *WdHostUse(WD_DEV *d)
{
    RDCUCL_INST *inst = NULL;
    KIRQL irql;

    KeAcquireSpinLock(&d->Lock, &irql);
    if (d->Host != NULL) {
        inst = RdcuClWhInst(d->Host);
        if (inst != NULL) {
            d->HostUsers++;
        }
    }
    KeReleaseSpinLock(&d->Lock, irql);
    return inst;
}

/* As WdHostUse, for a caller that calls through the host (RdcuClWhCall):
   the host, counted, when its instance is usable; NULL otherwise. */
static RDCUCL_HOST *WdHostTake(WD_DEV *d)
{
    RDCUCL_HOST *host = NULL;
    KIRQL irql;

    KeAcquireSpinLock(&d->Lock, &irql);
    if (d->Host != NULL && RdcuClWhInst(d->Host) != NULL) {
        host = d->Host;
        d->HostUsers++;
    }
    KeReleaseSpinLock(&d->Lock, irql);
    return host;
}

static void WdHostDone(WD_DEV *d)
{
    KIRQL irql;
    LONG left;

    KeAcquireSpinLock(&d->Lock, &irql);
    left = --d->HostUsers;
    KeReleaseSpinLock(&d->Lock, irql);
    if (left == 0) {
        (void)KeSetEvent(&d->NoHostUsers, IO_NO_INCREMENT, FALSE);
    }
}

/* "<prefix><decimal n>" as a counted UNICODE_STRING in buf (cap characters). */
static void WdNameN(UNICODE_STRING *us, WCHAR *buf, ULONG cap, const char *prefix, ULONG n)
{
    char d[12];
    ULONG i = 0;
    ULONG j = 11;

    d[j] = 0;
    do {
        d[--j] = (char)('0' + n % 10);
        n /= 10;
    } while (n != 0 && j > 0);
    while (*prefix != 0 && i + 1 < cap) {
        buf[i++] = (WCHAR)*prefix++;
    }
    while (d[j] != 0 && i + 1 < cap) {
        buf[i++] = (WCHAR)d[j++];
    }
    buf[i] = 0;
    us->Buffer = buf;
    us->Length = (USHORT)(i * sizeof(WCHAR));
    us->MaximumLength = (USHORT)(cap * sizeof(WCHAR));
}

/* ------------------------------------------------------------------ */
/* The engine's callbacks                                             */
/* ------------------------------------------------------------------ */

static NTSTATUS WdWriteStatus(WD_DEV *d, RDCUCL_STATUS status)
{
    switch (status) {
    case RDCUCL_OK:
        return STATUS_SUCCESS;
    case RDCUCL_E_CANCELLED:
        return STATUS_CANCELLED;
    case RDCUCL_E_GONE:
    case RDCUCL_E_KEPT:
        return d->Removed ? STATUS_DEVICE_NOT_CONNECTED : STATUS_DEVICE_NOT_READY;
    default:
        if (RdcuPlatIsNt()) {
            return status == RDCUCL_E_TIMEOUT ? STATUS_IO_TIMEOUT : STATUS_DEVICE_DATA_ERROR;
        }
        /* the write's limit, or a failed transfer after its pipe reset:
           success, short, the monitor reads the status byte (usbprn.c
           UpWrite, 1058-1080) */
        return STATUS_SUCCESS;
    }
}

static NTSTATUS WdReadStatus(WD_DEV *d, RDCUCL_STATUS status)
{
    switch (status) {
    case RDCUCL_OK:
        return STATUS_SUCCESS;
    case RDCUCL_E_CANCELLED:
        return STATUS_CANCELLED;
    case RDCUCL_E_GONE:
    case RDCUCL_E_KEPT:
        return d->Removed ? STATUS_DEVICE_NOT_CONNECTED : STATUS_DEVICE_NOT_READY;
    case RDCUCL_E_NOMEM:
        return STATUS_INSUFFICIENT_RESOURCES;
    case RDCUCL_E_STALL:
    case RDCUCL_E_BABBLE:
    case RDCUCL_E_IO:
        return STATUS_DEVICE_DATA_ERROR;
    case RDCUCL_E_TIMEOUT:
        return STATUS_IO_TIMEOUT;
    default:
        return STATUS_UNSUCCESSFUL;
    }
}

/* ------------------------------------------------------------------ */
/* Who completes a write or a read (record 0040, section 10.3)        */
/* ------------------------------------------------------------------ */

static VOID WdCancelWork(PVOID Context);
static void WdPowerResume(WD_DEV *d);

/* Queues the cancel work item unless it is queued or running; it carries a
   hold of its own, let go at its last access to the device. Device lock
   held; any context. */
static void WdKick(WD_DEV *d)
{
    if (!d->CancelQueued) {
        d->CancelQueued = TRUE;
        (void)InterlockedIncrement(&d->Holds);
        ExInitializeWorkItem(&d->CancelWork, WdCancelWork, d);
        ExQueueWorkItem(&d->CancelWork, DelayedWorkQueue);
    }
}

/* Records op's end, unless one is recorded: the end the engine's callback
   gives (any FALSE: a cancel of the IRP changes only a benign end) or the
   dispatch's own (any TRUE: a cancel of the IRP changes every end). Device
   lock held. */
static void WdEnd(WD_OP *op, NTSTATUS st, ULONG info, BOOLEAN any)
{
    if (op->Ended) {
        return;
    }
    op->Ended = TRUE;
    op->EndStatus = st;
    op->EndInfo = info;
    op->AnyCancel = any;
}

/* The IRP of op when it is the caller's to complete now, op made free; NULL
   when one of the three conditions is still owed, the context that owes it
   to call this again. The cancel routine is taken back here with the
   interlocked exchange of IoSetCancelRoutine: a NULL answer means the I/O
   manager has selected the routine, which reads the IRP's CancelIrql and the
   device, so the IRP waits for the routine to run (it sets RoutineOff and
   has the work item call this). Device lock held; any context. */
static PIRP WdTake(WD_DEV *d, WD_OP *op, NTSTATUS *st, ULONG *info)
{
    PIRP irp = op->Irp;

    if (irp == NULL || !op->Ended || op->Users != 0) {
        return NULL;
    }
    if (!op->RoutineOff) {
        if (IoSetCancelRoutine(irp, NULL) == NULL) {
            return NULL;
        }
        op->RoutineOff = TRUE;
    }
    *st = op->EndStatus;
    *info = op->EndInfo;
    if (irp->Cancel && (op->AnyCancel || *st == STATUS_SUCCESS || *st == STATUS_CANCELLED)) {
        *st = STATUS_CANCELLED;
    }
    /* A failed user write has no defined byte count. Keep accepted bytes
       visible to the spooler, including a gateway deadline cancellation. */
    if (op == &d->W && *info != 0) {
        *st = STATUS_SUCCESS;
    }
    op->Irp = NULL;
    op->Users = 0;
    op->Started = FALSE;
    op->Ended = FALSE;
    op->CancelWanted = FALSE;
    op->RoutineOff = FALSE;
    op->AnyCancel = FALSE;
    if (d->PowerPend[0] != NULL || d->PowerPend[1] != NULL) {
        WdKick(d);              /* a power-down waits for the direction to be free */
    }
    return irp;
}

/* Completes what WdTake gave, and lets go of the request's hold. No lock
   held. */
static void WdFinish(WD_DEV *d, PIRP irp, NTSTATUS st, ULONG info)
{
    if (irp != NULL) {
        (void)WdComplete(irp, st, info);
        WdRelease(d);
    }
}

/* The write or the read has ended, by the engine's callback, exactly once:
   its end recorded, and the IRP completed here unless a dispatch or the
   cancel work item is still inside an engine call for it or its selected
   cancel routine has not yet run (then that one completes it). A cancel
   that arrived as the operation ended benignly still reads STATUS_CANCELLED.
   Context: the engine's work or deferred, no lock held. */
static void WdDone(WD_DEV *d, WD_OP *op, ULONG moved, RDCUCL_STATUS status,
                   BOOLEAN isWrite)
{
    PIRP irp = NULL;
    NTSTATUS st = STATUS_SUCCESS;
    ULONG info = 0;
    KIRQL irql;

    KeAcquireSpinLock(&d->Lock, &irql);
    if (op->Irp != NULL && !op->Ended) {
        WdEnd(op, isWrite ? WdWriteStatus(d, status) : WdReadStatus(d, status), moved, FALSE);
        if (isWrite) {
            d->LastWriteBytes = moved;
            d->LastWriteShort = (BOOLEAN)(status != RDCUCL_OK && status != RDCUCL_E_CANCELLED);
        }
        irp = WdTake(d, op, &st, &info);
    }
    KeReleaseSpinLock(&d->Lock, irql);
    WdFinish(d, irp, st, info);
}

static void WdWriteDone(PVOID Context, ULONG moved, RDCUCL_STATUS status)
{
    WD_DEV *d = (WD_DEV *)Context;

    WdDone(d, &d->W, moved, status, TRUE);
}

static void WdReadDone(PVOID Context, ULONG got, RDCUCL_STATUS status)
{
    WD_DEV *d = (WD_DEV *)Context;

    WdDone(d, &d->R, got, status, FALSE);
}

static void WdGone(PVOID Context)
{
    WD_DEV *d = (WD_DEV *)Context;
    KIRQL irql;

    KeAcquireSpinLock(&d->Lock, &irql);
    d->Gone = TRUE;
    KeReleaseSpinLock(&d->Lock, irql);
    RdcuClUtLog(RDCUCL_UT_INFO, "rdcuprwd: printer gone\n");
}

static const RDCUPR_CALLBACKS WdCallbacks = {
    sizeof(RDCUPR_CALLBACKS),
    NULL,                                   /* the context is the device, set at bind */
    WdWriteDone,
    WdReadDone,
    WdGone
};

/* ------------------------------------------------------------------ */
/* The engine bound and detached                                      */
/* ------------------------------------------------------------------ */

static NTSTATUS WdStatusOf(RDCUCL_STATUS s)
{
    switch (s) {
    case RDCUCL_OK:
        return STATUS_SUCCESS;
    case RDCUCL_E_NOMEM:
        return STATUS_INSUFFICIENT_RESOURCES;
    case RDCUCL_E_GONE:
        return STATUS_NO_SUCH_DEVICE;
    default:
        return STATUS_UNSUCCESSFUL;
    }
}

static void WdSetHost(WD_DEV *d, RDCUCL_HOST *Host)
{
    KIRQL irql;

    KeAcquireSpinLock(&d->Lock, &irql);
    d->Host = Host;
    KeReleaseSpinLock(&d->Lock, irql);
}

/* The engine bound on the started device, its callbacks set. The host is
   published only once the start and the callback bind have both succeeded,
   so no external caller sees a host whose instance is not yet usable (an
   I/O control during a restart answers "not ready" instead of leaking a
   host user). Context: the start request, in the system process
   (rdcuclwh.h, RdcuClWhStart). */
/* RdcuPrBind on the instance's executor (record 0040, section 3.1). */
typedef struct WdBindCall {
    const RDCUPR_CALLBACKS *Cb;
    RDCUCL_STATUS           Status;
} WD_BIND_CALL;

static void WdBindFn(RDCUCL_INST *inst, PVOID context)
{
    WD_BIND_CALL *c = (WD_BIND_CALL *)context;

    c->Status = RdcuPrBind(inst, c->Cb);
    if (c->Status == RDCUCL_OK) {
        WD_DEV *d = (WD_DEV *)c->Cb->Context;
        RdcuPrSetTimeouts(inst, d->WriteMs, d->ReadMs);
    }
}

static NTSTATUS WdBind(WD_DEV *d)
{
    RDCUCL_HOST *host = NULL;
    RDCUPR_CALLBACKS cb = WdCallbacks;
    WD_BIND_CALL bc;
    RDCUCL_STATUS s;

    s = RdcuClWhCreate(&RdcuPrClass, NULL, &host);
    if (s != RDCUCL_OK) {
        return WdStatusOf(s);
    }
    s = RdcuClWhStart(host, d->Lower, NULL, RDCUCL_WH_IF_MATCH);
    if (s != RDCUCL_OK) {
        RdcuClWhDelete(host);
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcuprwd: the printer engine was not bound, status %d\n", (int)s);
        return WdStatusOf(s);
    }
    cb.Context = d;
    bc.Cb = &cb;
    bc.Status = RDCUCL_E_CANCELLED;
    s = RdcuClWhCall(host, WdBindFn, &bc);
    if (s == RDCUCL_OK) {
        s = bc.Status;
    }
    if (s != RDCUCL_OK) {
        RdcuClWhStop(host);
        RdcuClWhDelete(host);
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcuprwd: the engine's callbacks were not bound, status %d\n", (int)s);
        return WdStatusOf(s);
    }
    WdSetHost(d, host);
    return STATUS_SUCCESS;
}

/* The link dropped, the port freed, the engine detached, the host freed.
   Nothing when none is bound. Context: the stop or removal request, in the
   system process. */
static void WdUnbind(WD_DEV *d)
{
    RDCUCL_HOST *host;
    UNICODE_STRING link;
    WCHAR lb[WD_NAME_MAX];
    KIRQL irql;

    if (d->LinkMade) {
        WdNameN(&link, lb, WD_NAME_MAX, "\\DosDevices\\USBPRN", d->PortNumber);
        IoDeleteSymbolicLink(&link);
        d->LinkMade = FALSE;
    }
    if (d->PortHeld) {
        d->PortHeld = FALSE;
        KeAcquireSpinLock(&WdLiveLock, &irql);
        WdLive[d->PortNumber >> 3] &= (UCHAR)~(1u << (d->PortNumber & 7));
        KeReleaseSpinLock(&WdLiveLock, irql);
    }
    KeAcquireSpinLock(&d->Lock, &irql);
    host = d->Host;
    d->Host = NULL;
    KeReleaseSpinLock(&d->Lock, irql);
    if (host == NULL) {
        return;
    }
    /* no caller can enter now that the host is gone; wait for those already
       inside a function that uses the host, then stop and free it (the
       event cleared under the lock, so the last one's set is not lost) */
    for (;;) {
        KeAcquireSpinLock(&d->Lock, &irql);
        if (d->HostUsers == 0) {
            KeReleaseSpinLock(&d->Lock, irql);
            break;
        }
        KeClearEvent(&d->NoHostUsers);
        KeReleaseSpinLock(&d->Lock, irql);
        /* Only the next locked count check can end the drain. */
        (void)KeWaitForSingleObject(&d->NoHostUsers, Executive, KernelMode, FALSE, NULL);
    }
    RdcuClWhStop(host);
    RdcuClWhDelete(host);
}

/* ------------------------------------------------------------------ */
/* The port number and the link (usbprn.c, UpReadPortName .. UpDropLink) */
/* ------------------------------------------------------------------ */

static NTSTATUS WdOpenKey(const WCHAR *path, ACCESS_MASK access, HANDLE *h)
{
    UNICODE_STRING us;
    OBJECT_ATTRIBUTES oa;

    RtlInitUnicodeString(&us, path);
    InitializeObjectAttributes(&oa, &us, OBJ_CASE_INSENSITIVE, NULL, NULL);
    return ZwOpenKey(h, access, &oa);
}

static NTSTATUS WdOpenRelKey(HANDLE parent, const WCHAR *name, ULONG nameBytes, HANDLE *h)
{
    UNICODE_STRING us;
    OBJECT_ATTRIBUTES oa;

    us.Buffer = (PWSTR)name;
    us.Length = (USHORT)nameBytes;
    us.MaximumLength = (USHORT)nameBytes;
    InitializeObjectAttributes(&oa, &us, OBJ_CASE_INSENSITIVE, parent, NULL);
    return ZwOpenKey(h, KEY_READ, &oa);
}

/* The port number of a "USBnnn" REG_SZ PortName in the key, 0 when there
   is none (or another value), WD_PORT_UNREAD when it could not be read. */
static ULONG WdReadPortName(HANDLE h, PUCHAR buf, ULONG size)
{
    UNICODE_STRING us;
    PKEY_VALUE_PARTIAL_INFORMATION v = (PKEY_VALUE_PARTIAL_INFORMATION)buf;
    ULONG got = 0;
    ULONG i;
    ULONG n;
    char s[8];
    const WCHAR *w;
    NTSTATUS st;

    RtlInitUnicodeString(&us, L"PortName");
    st = ZwQueryValueKey(h, &us, KeyValuePartialInformation, buf, size, &got);
    if (st == STATUS_OBJECT_NAME_NOT_FOUND) {
        return 0;
    }
    if (st == STATUS_BUFFER_OVERFLOW || st == STATUS_BUFFER_TOO_SMALL) {
        return 0;                   /* longer than any "USBnnn" */
    }
    if (!NT_SUCCESS(st)) {
        return WD_PORT_UNREAD;
    }
    if (v->Type != REG_SZ || v->DataLength < 2 * sizeof(WCHAR)) {
        return 0;
    }
    w = (const WCHAR *)v->Data;
    n = v->DataLength / sizeof(WCHAR);
    for (i = 0; i < n && i < 7 && w[i] != 0; i++) {
        if (w[i] > 0x7F) {
            return 0;
        }
        s[i] = (char)w[i];
    }
    if (i < n && i == 7 && w[i] != 0) {
        return 0;
    }
    return RdcuPrParsePortName(s, i);
}

/* Counts the PortName "USBnnn" values under \Registry\Machine\Enum\USB into
   count[]. FALSE when the scan could not read the whole tree. */
static BOOLEAN WdScanEnum(UCHAR count[RDCUPR_PORT_MAX + 1])
{
    PUCHAR info;
    PUCHAR val;
    HANDLE h0;
    HANDLE h1;
    HANDLE h2;
    ULONG i0;
    ULONG i1;
    ULONG got;
    ULONG budget = 8192;
    const ULONG infoSize = 512;
    const ULONG valSize = 64;
    BOOLEAN complete = TRUE;
    NTSTATUS st;

    if (!NT_SUCCESS(WdOpenKey(L"\\Registry\\Machine\\Enum\\USB", KEY_READ, &h0))) {
        return FALSE;
    }
    info = (PUCHAR)ExAllocatePoolWithTag(PagedPool, 2 * infoSize + valSize, WD_TAG);
    if (info == NULL) {
        (void)ZwClose(h0);
        return FALSE;
    }
    val = info + 2 * infoSize;
    for (i0 = 0; ; i0++) {
        PKEY_BASIC_INFORMATION k0 = (PKEY_BASIC_INFORMATION)info;
        st = ZwEnumerateKey(h0, i0, KeyBasicInformation, k0, infoSize, &got);
        if (st == STATUS_NO_MORE_ENTRIES) {
            break;
        }
        if (!NT_SUCCESS(st) || !NT_SUCCESS(WdOpenRelKey(h0, k0->Name, k0->NameLength, &h1))) {
            complete = FALSE;
            continue;
        }
        for (i1 = 0; ; i1++) {
            PKEY_BASIC_INFORMATION k1 = (PKEY_BASIC_INFORMATION)(info + infoSize);
            ULONG n;
            st = ZwEnumerateKey(h1, i1, KeyBasicInformation, k1, infoSize, &got);
            if (st == STATUS_NO_MORE_ENTRIES) {
                break;
            }
            if (budget == 0 || !NT_SUCCESS(st)) {
                complete = FALSE;
                break;
            }
            budget--;
            if (!NT_SUCCESS(WdOpenRelKey(h1, k1->Name, k1->NameLength, &h2))) {
                complete = FALSE;
                continue;
            }
            n = WdReadPortName(h2, val, valSize);
            if (n == WD_PORT_UNREAD) {
                complete = FALSE;
            } else if (n != 0 && count[n] < 255) {
                count[n]++;
            }
            (void)ZwClose(h2);
        }
        (void)ZwClose(h1);
        if (budget == 0) {
            complete = FALSE;
            break;
        }
    }
    ExFreePool(info);
    (void)ZwClose(h0);
    return complete;
}

/* Writes PortName "USBnnn" into the devnode's hardware key. */
static NTSTATUS WdWritePortName(WD_DEV *d, ULONG n)
{
    UNICODE_STRING us;
    HANDLE h;
    WCHAR w[8];
    char s[8];
    ULONG i;
    NTSTATUS st;

    st = IoOpenDeviceRegistryKey(d->Pdo, PLUGPLAY_REGKEY_DEVICE, KEY_WRITE, &h);
    if (!NT_SUCCESS(st)) {
        return st;
    }
    (void)RdcuPrPortName(n, s);
    for (i = 0; i < 7; i++) {
        w[i] = (WCHAR)s[i];
    }
    RtlInitUnicodeString(&us, L"PortName");
    st = ZwSetValueKey(h, &us, 0, REG_SZ, w, 7 * sizeof(WCHAR));
    (void)ZwClose(h);
    return st;
}

/* The port number: the one this devnode's PortName already names when no
   started printer holds it and no other devnode names it; else the lowest
   number no started printer holds and no devnode names. A new number is
   written before it is used; a scan that could not read every key gives no
   number of its own (usbprn.c UpAssignPort, 638-685). */
static ULONG WdAssignPort(WD_DEV *d)
{
    UCHAR used[RDCUPR_PORT_MAX / 8 + 1];
    UCHAR count[RDCUPR_PORT_MAX + 1];
    UCHAR vbuf[64];
    KIRQL irql;
    HANDLE h;
    ULONG mine = 0;
    ULONG n = 0;
    ULONG i;
    BOOLEAN complete;

    if (RdcuPlatIsNt()) {
        /* The hosted NT device keys are not the 9x Enum tree. NT uses
           live start-order names, just as the serial upper side does. */
        KeAcquireSpinLock(&WdLiveLock, &irql);
        n = RdcuPrLowestFree(WdLive);
        if (n != 0) {
            WdLive[n >> 3] |= (UCHAR)(1u << (n & 7));
        }
        KeReleaseSpinLock(&WdLiveLock, irql);
        return n;
    }
    RdcuClAwWaitSignal(&WdAssignLock);
    for (i = 0; i <= RDCUPR_PORT_MAX; i++) {
        count[i] = 0;
    }
    complete = WdScanEnum(count);
    if (NT_SUCCESS(IoOpenDeviceRegistryKey(d->Pdo, PLUGPLAY_REGKEY_DEVICE, KEY_READ, &h))) {
        mine = WdReadPortName(h, vbuf, sizeof(vbuf));
        (void)ZwClose(h);
    } else {
        mine = WD_PORT_UNREAD;
    }
    if (mine == WD_PORT_UNREAD) {       /* our own reservation is unknown */
        mine = 0;
        complete = FALSE;
    }
    KeAcquireSpinLock(&WdLiveLock, &irql);
    for (i = 0; i < sizeof(used); i++) {
        used[i] = WdLive[i];
    }
    KeReleaseSpinLock(&WdLiveLock, irql);
    if (complete && mine != 0 && !(used[mine >> 3] & (1u << (mine & 7))) && count[mine] <= 1) {
        n = mine;
    }
    if (n == 0 && complete) {
        for (i = 1; i <= RDCUPR_PORT_MAX; i++) {
            if (count[i] != 0) {
                used[i >> 3] |= (UCHAR)(1u << (i & 7));
            }
        }
        n = RdcuPrLowestFree(used);
        if (n != 0 && !NT_SUCCESS(WdWritePortName(d, n))) {
            n = 0;
        }
    }
    if (n != 0) {
        KeAcquireSpinLock(&WdLiveLock, &irql);
        WdLive[n >> 3] |= (UCHAR)(1u << (n & 7));
        KeReleaseSpinLock(&WdLiveLock, irql);
    }
    (void)KeSetEvent(&WdAssignLock, IO_NO_INCREMENT, FALSE);
    return n;
}

static NTSTATUS WdMakeLink(WD_DEV *d)
{
    UNICODE_STRING link;
    UNICODE_STRING dev;
    WCHAR lb[WD_NAME_MAX];
    WCHAR db[WD_NAME_MAX];
    NTSTATUS st;

    WdNameN(&link, lb, WD_NAME_MAX, "\\DosDevices\\USBPRN", d->PortNumber);
    WdNameN(&dev, db, WD_NAME_MAX, "\\Device\\UsbPrnF", d->Tag);
    st = IoCreateSymbolicLink(&link, &dev);
    d->LinkMade = NT_SUCCESS(st);
    return st;
}

/* ------------------------------------------------------------------ */
/* Dispatch                                                           */
/* ------------------------------------------------------------------ */

/* Why a write or a read is refused; STATUS_SUCCESS when it may begin. */
static NTSTATUS WdWhyNot(WD_DEV *d)
{
    KIRQL irql;
    NTSTATUS st;

    KeAcquireSpinLock(&d->Lock, &irql);
    if (d->Removed) {
        st = STATUS_DEVICE_NOT_CONNECTED;
    } else if (d->Suspended) {
        st = STATUS_CANCELLED;
    } else if (!d->Started || d->Gone) {
        st = STATUS_DEVICE_NOT_READY;
    } else {
        st = STATUS_SUCCESS;
    }
    KeReleaseSpinLock(&d->Lock, irql);
    return st;
}

/* The cancel work item: the one context that calls RdcuPrCancel, and the
   completer of an IRP whose selected cancel routine ran after its end.
   RdcuPrCancel names a direction, not an operation; it is made only for a
   direction whose operation the engine has taken (Started) and not ended,
   with the work item counted in its Users, so that operation cannot be
   completed, its direction freed and a later request begun before
   RdcuPrCancel returns: the cancel always ends the operation it was asked
   for, or nothing when that one has ended meanwhile. One work item at a time
   (CancelQueued), so no two cancels overlap. A cancel asked while the
   dispatch is still inside RdcuPrWrite or RdcuPrRead is left to the dispatch,
   which queues the work item again once the engine has the operation.
   Context: a work item (PASSIVE_LEVEL); no lock held (question 942). */
static VOID WdCancelWork(PVOID Context)
{
    WD_DEV *d = (WD_DEV *)Context;
    WD_OP *op;
    RDCUCL_INST *inst;
    PIRP irp[2];
    NTSTATUS st[2];
    ULONG info[2];
    ULONG which;
    KIRQL irql;
    int k;

    for (;;) {
        which = 0;
        KeAcquireSpinLock(&d->Lock, &irql);
        for (k = 0; k < 2; k++) {
            op = k == 0 ? &d->W : &d->R;
            irp[k] = WdTake(d, op, &st[k], &info[k]);
            if (irp[k] == NULL && op->Irp != NULL && op->CancelWanted && op->Started) {
                op->CancelWanted = FALSE;
                if (!op->Ended) {
                    op->Users++;
                    which |= k == 0 ? RDCUPR_WRITE : RDCUPR_READ;
                }
            }
        }
        if (which == 0 && irp[0] == NULL && irp[1] == NULL) {
            d->CancelQueued = FALSE;
            KeReleaseSpinLock(&d->Lock, irql);
            WdPowerResume(d);
            WdRelease(d);               /* the work item's own hold, last access */
            return;
        }
        KeReleaseSpinLock(&d->Lock, irql);
        WdFinish(d, irp[0], st[0], info[0]);
        WdFinish(d, irp[1], st[1], info[1]);
        if (which == 0) {
            continue;
        }
        inst = WdHostUse(d);
        if (inst != NULL) {
            RdcuPrCancel(inst, which);
            WdHostDone(d);
        }
        /* the host gone: its detach ends every operation by its callback */
        KeAcquireSpinLock(&d->Lock, &irql);
        for (k = 0; k < 2; k++) {
            op = k == 0 ? &d->W : &d->R;
            irp[k] = NULL;
            if ((which & (k == 0 ? RDCUPR_WRITE : RDCUPR_READ)) != 0) {
                op->Users--;
                irp[k] = WdTake(d, op, &st[k], &info[k]);
            }
        }
        KeReleaseSpinLock(&d->Lock, irql);
        WdFinish(d, irp[0], st[0], info[0]);
        WdFinish(d, irp[1], st[1], info[1]);
    }
}

/* The write's or the read's cancel routine, called by the I/O manager with
   the cancel spin lock held at the IRQL it saved in the IRP's CancelIrql.
   It releases that lock at once to that IRQL, as the cancel routine contract
   requires, so a caller of IoCancelIrp below DISPATCH_LEVEL returns at its
   own IRQL. The IRP and the device are still there: the completer never
   completes an IRP whose routine it could not take back until the routine
   has set RoutineOff (WdTake), and the IRP holds the device until then. The
   routine completes nothing itself: it marks the cancel and has the work
   item make it, or complete the IRP when its end came first (question 942).
   Context: the caller of IoCancelIrp, at or below DISPATCH_LEVEL. */
static VOID WdCancelRoutine(PDEVICE_OBJECT Dev, PIRP Irp)
{
    WD_DEV *d = (WD_DEV *)Dev->DeviceExtension;
    WD_OP *op = NULL;
    KIRQL irql;

    IoReleaseCancelSpinLock(Irp->CancelIrql);
    KeAcquireSpinLock(&d->Lock, &irql);
    if (d->W.Irp == Irp) {
        op = &d->W;
    } else if (d->R.Irp == Irp) {
        op = &d->R;
    }
    if (op != NULL) {
        op->RoutineOff = TRUE;
        if (!op->Ended) {
            op->CancelWanted = TRUE;
        }
        WdKick(d);
    }
    KeReleaseSpinLock(&d->Lock, irql);
}

/* A write or a read refused at its dispatch, mapped as usbprn.c answers. */
static NTSTATUS WdRefused(WD_DEV *d, RDCUCL_STATUS status)
{
    switch (status) {
    case RDCUCL_E_NOMEM:
        return STATUS_INSUFFICIENT_RESOURCES;
    case RDCUCL_E_GONE:
    case RDCUCL_E_KEPT:
        return d->Removed ? STATUS_DEVICE_NOT_CONNECTED : STATUS_DEVICE_NOT_READY;
    case RDCUPR_E_NO_DATA:              /* protocol 03 only */
    case RDCUPR_E_NO_IN:                /* no bulk IN pipe */
        return STATUS_INVALID_DEVICE_REQUEST;
    case RDCUCL_E_BUSY:
        return STATUS_DEVICE_BUSY;
    case RDCUCL_E_REFUSED:              /* the instance is asleep */
        return STATUS_CANCELLED;
    default:
        return STATUS_UNSUCCESSFUL;
    }
}

/* A write (isWrite) or a read of len bytes, len not 0, begun on the engine.
   Under the lock the direction is taken for the IRP, the host counted, the
   IRP marked pending and made cancellable, the dispatch counted in Users.
   An IRP already cancelled is not begun. The engine is called with no lock
   held (PASSIVE_LEVEL, work context: record 0040, section 3.1); its callback
   may come before it returns, and is then recorded and left to the dispatch
   (Users). Context: the dispatch, PASSIVE_LEVEL. */
static NTSTATUS WdBegin(WD_DEV *d, PIRP Irp, ULONG len, BOOLEAN isWrite)
{
    WD_OP *op = isWrite ? &d->W : &d->R;
    RDCUCL_INST *inst;
    RDCUCL_STATUS s = RDCUCL_OK;
    BOOLEAN cancelled = FALSE;
    PIRP done;
    NTSTATUS st = STATUS_SUCCESS;
    ULONG info = 0;
    KIRQL irql;

    if (!WdHold(d)) {
        return WdComplete(Irp, STATUS_DEVICE_NOT_CONNECTED, 0);
    }
    KeAcquireSpinLock(&d->Lock, &irql);
    if (op->Irp != NULL) {
        KeReleaseSpinLock(&d->Lock, irql);
        WdRelease(d);
        return WdComplete(Irp, STATUS_DEVICE_BUSY, 0);
    }
    /* WdWhyNot's answer again, under the lock that publishes the IRP: a
       sleep or a removal between the two finds the direction free (and asks
       no cancel), so it must keep the request from beginning here */
    inst = (d->Started && !d->Gone && d->Host != NULL) ? RdcuClWhInst(d->Host) : NULL;
    if (d->Removed || d->Suspended || inst == NULL) {
        st = d->Removed ? STATUS_DEVICE_NOT_CONNECTED :
             d->Suspended ? STATUS_CANCELLED : STATUS_DEVICE_NOT_READY;
        KeReleaseSpinLock(&d->Lock, irql);
        WdRelease(d);
        return WdComplete(Irp, st, 0);
    }
    d->HostUsers++;
    op->Irp = Irp;
    op->Users = 1;
    IoMarkIrpPending(Irp);
    (void)IoSetCancelRoutine(Irp, WdCancelRoutine);
    if (Irp->Cancel) {
        /* cancelled before the routine was installed, or as it was: the
           operation is never begun; the routine, if the I/O manager has
           selected it, still runs before the IRP is completed */
        if (IoSetCancelRoutine(Irp, NULL) != NULL) {
            op->RoutineOff = TRUE;
        }
        cancelled = TRUE;
    }
    KeReleaseSpinLock(&d->Lock, irql);
    if (!cancelled) {
        if (isWrite) {
            s = RdcuPrWrite(inst, (const UCHAR *)Irp->AssociatedIrp.SystemBuffer, len);
        } else {
            s = RdcuPrRead(inst, (UCHAR *)Irp->AssociatedIrp.SystemBuffer, len);
        }
    }
    WdHostDone(d);
    KeAcquireSpinLock(&d->Lock, &irql);
    op->Users--;
    if (cancelled) {
        WdEnd(op, STATUS_CANCELLED, 0, TRUE);
    } else if (s != RDCUCL_OK) {
        WdEnd(op, WdRefused(d, s), 0, TRUE);
    } else {
        op->Started = TRUE;
        if (op->CancelWanted && !op->Ended) {
            WdKick(d);
        }
    }
    done = WdTake(d, op, &st, &info);
    KeReleaseSpinLock(&d->Lock, irql);
    WdFinish(d, done, st, info);
    return STATUS_PENDING;
}

static NTSTATUS WdWrite(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    WD_DEV *d = (WD_DEV *)Fdo->DeviceExtension;
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(Irp);
    ULONG len = sl->Parameters.Write.Length;
    NTSTATUS st;

    st = WdWhyNot(d);
    if (!NT_SUCCESS(st)) {
        return WdComplete(Irp, st, 0);
    }
    if (len == 0) {
        /* a write of nothing sends no transfer and succeeds with 0 bytes
           (usbprn.c UpWrite, 1015; question 843) */
        return WdComplete(Irp, STATUS_SUCCESS, 0);
    }
    return WdBegin(d, Irp, len, TRUE);
}

static NTSTATUS WdRead(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    WD_DEV *d = (WD_DEV *)Fdo->DeviceExtension;
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(Irp);
    ULONG len = sl->Parameters.Read.Length;
    NTSTATUS st;

    st = WdWhyNot(d);
    if (!NT_SUCCESS(st)) {
        return WdComplete(Irp, st, 0);
    }
    if (len == 0) {
        return WdComplete(Irp, STATUS_SUCCESS, 0);
    }
    return WdBegin(d, Irp, len, FALSE);
}

/* GET_INFO from the engine and the front end's own state (usbprn.c
   UpFillInfo, 1144-1174; section 4.2). */
static void WdFillInfo(WD_DEV *d, RDCUCL_INST *inst, UP_INFO *o)
{
    RDCUPR_INFO info;
    UCHAR status;
    BOOLEAN have;
    KIRQL irql;
    ULONG i;

    for (i = 0; i < sizeof(*o); i++) {
        ((UCHAR *)o)[i] = 0;
    }
    o->Version = UP_INFO_VERSION;
    KeAcquireSpinLock(&d->Lock, &irql);
    if (d->Started && !d->Removed) {
        o->Flags |= UP_F_PRESENT;
    }
    KeReleaseSpinLock(&d->Lock, irql);
    o->PortNumber = d->PortNumber;
    o->LastWriteBytes = d->LastWriteBytes;
    o->WriteMs = d->WriteMs;
    o->ReadMs = d->ReadMs;
    if (d->LastWriteShort) {
        o->Flags |= UP_F_WRITE_SHORT;
    }
    if (inst == NULL) {
        return;
    }
    RdcuPrGetInfo(inst, &info);
    if ((info.Flags & RDCUPR_F_BIDI) != 0) {
        o->Flags |= UP_F_BIDI;
    }
    if ((info.Flags & RDCUPR_F_1284_4) != 0) {
        o->Flags |= UP_F_1284_4;
    }
    if ((info.Flags & RDCUPR_F_RESET_OTHER) != 0) {
        o->Flags |= UP_F_RESET_OTHER;
    }
    if ((info.Flags & RDCUPR_F_STATUS_VALID) != 0) {
        o->Flags |= UP_F_STATUS_VALID;
    }
    o->Vid = info.Vendor;
    o->Pid = info.Product;
    o->Interface = (UCHAR)info.Interface;
    o->Alternate = (UCHAR)info.Alternate;
    o->Protocol = (UCHAR)info.Protocol;
    have = RdcuPrLastStatus(inst, &status);
    o->LastStatus = have ? status : (UCHAR)0;
    for (i = 0; i + 1 < sizeof(o->Description) && info.Description[i] != 0; i++) {
        o->Description[i] = info.Description[i];
    }
}

/* Queues one of the three waiting controls to the control work item, which
   makes its engine call one at a time, off the dispatch thread (record
   0040, section 3.1: the three class requests run in work context, never
   beside another of them). The IRP stays pending until the work item ends
   it. */
static VOID WdControlWork(PVOID Context);

static NTSTATUS WdControlQueue(WD_DEV *d, PIRP Irp)
{
    WD_CTL *ctl;
    KIRQL irql;

    if (!WdHold(d)) {
        return WdComplete(Irp, STATUS_DEVICE_NOT_CONNECTED, 0);
    }
    ctl = (WD_CTL *)ExAllocatePoolWithTag(NonPagedPool, sizeof(*ctl), WD_TAG);
    if (ctl == NULL) {
        WdRelease(d);
        return WdComplete(Irp, STATUS_INSUFFICIENT_RESOURCES, 0);
    }
    ctl->Next = NULL;
    ctl->Irp = Irp;
    IoMarkIrpPending(Irp);
    KeAcquireSpinLock(&d->Lock, &irql);
    if (d->ControlTail != NULL) {
        d->ControlTail->Next = ctl;
    } else {
        d->ControlHead = ctl;
    }
    d->ControlTail = ctl;
    if (!d->ControlQueued) {
        d->ControlQueued = TRUE;
        /* the work item's own hold, released only at its last device access,
           so a removal cannot take the device while the worker still loops */
        (void)InterlockedIncrement(&d->Holds);
        ExInitializeWorkItem(&d->ControlWork, WdControlWork, d);
        ExQueueWorkItem(&d->ControlWork, DelayedWorkQueue);
    }
    KeReleaseSpinLock(&d->Lock, irql);
    return STATUS_PENDING;
}

/* One waiting control, made on the instance's executor by RdcuClWhCall, so
   that it never runs beside another work entry of the instance (record 0040,
   section 3.1): its code, the IRP's buffer and room, and its answer. */
typedef struct WdCtlCall {
    ULONG           Code;
    PUCHAR          Sys;
    ULONG           OutLen;
    RDCUCL_STATUS   Status;
    ULONG           Info;
} WD_CTL_CALL;

static void WdCtlFn(RDCUCL_INST *inst, PVOID context)
{
    WD_CTL_CALL *c = (WD_CTL_CALL *)context;
    UCHAR status = 0;
    ULONG got = 0;

    switch (c->Code) {
    case IOCTL_USBPRINT_GET_LPT_STATUS:
        c->Status = RdcuPrPortStatus(inst, &status);
        if (c->Status == RDCUCL_OK) {
            c->Sys[0] = status;
            c->Info = 1;
        }
        break;
    case IOCTL_USBPRINT_GET_1284_ID:
        c->Status = RdcuPrDeviceId(inst, c->Sys,
                                   c->OutLen < RDCUPR_ID_MAX + 2 ? c->OutLen : RDCUPR_ID_MAX + 2, &got);
        if (c->Status == RDCUCL_OK) {
            c->Info = got;
        }
        break;
    default:                            /* IOCTL_USBPRINT_SOFT_RESET */
        c->Status = RdcuPrSoftReset(inst);
        break;
    }
}

/* The control work item: runs every waiting control queued on it, one at a
   time, each on the instance's executor, the host counted until the call
   has returned. Context: a work item; no lock held. */
static VOID WdControlWork(PVOID Context)
{
    WD_DEV *d = (WD_DEV *)Context;
    WD_CTL *ctl;

    for (;;) {
        PIO_STACK_LOCATION sl;
        RDCUCL_HOST *host;
        WD_CTL_CALL c;
        RDCUCL_STATUS s;
        NTSTATUS st;
        KIRQL irql;

        KeAcquireSpinLock(&d->Lock, &irql);
        ctl = d->ControlHead;
        if (ctl == NULL) {
            d->ControlQueued = FALSE;
            KeReleaseSpinLock(&d->Lock, irql);
            WdRelease(d);               /* the work item's own hold, last access */
            return;
        }
        d->ControlHead = ctl->Next;
        if (d->ControlHead == NULL) {
            d->ControlTail = NULL;
        }
        KeReleaseSpinLock(&d->Lock, irql);

        sl = IoGetCurrentIrpStackLocation(ctl->Irp);
        c.Code = sl->Parameters.DeviceIoControl.IoControlCode;
        c.OutLen = sl->Parameters.DeviceIoControl.OutputBufferLength;
        c.Sys = (PUCHAR)ctl->Irp->AssociatedIrp.SystemBuffer;
        c.Status = RDCUCL_E_CANCELLED;
        c.Info = 0;
        host = WdHostTake(d);
        s = RDCUCL_E_CANCELLED;
        if (host != NULL) {
            s = RdcuClWhCall(host, WdCtlFn, &c);
            WdHostDone(d);
        }
        if (s == RDCUCL_E_BUSY) {
            /* A call on the turn owner's thread cannot enter the executor. */
            st = STATUS_DEVICE_BUSY;
            c.Info = 0;
        } else if (s != RDCUCL_OK) {
            /* No host, or the call was cancelled before the executor took it. */
            st = d->Removed ? STATUS_DEVICE_NOT_CONNECTED : STATUS_DEVICE_NOT_READY;
            c.Info = 0;
        } else if (c.Status != RDCUCL_OK) {
            st = WdRefused(d, c.Status);
            c.Info = 0;
        } else {
            st = STATUS_SUCCESS;
        }
        (void)WdComplete(ctl->Irp, st, c.Info);
        ExFreePool(ctl);
        WdRelease(d);
    }
}

static NTSTATUS WdDeviceControl(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    WD_DEV *d = (WD_DEV *)Fdo->DeviceExtension;
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(Irp);
    ULONG code = sl->Parameters.DeviceIoControl.IoControlCode;
    ULONG inLen = sl->Parameters.DeviceIoControl.InputBufferLength;
    ULONG outLen = sl->Parameters.DeviceIoControl.OutputBufferLength;
    PUCHAR sys = (PUCHAR)Irp->AssociatedIrp.SystemBuffer;
    RDCUCL_INST *inst;

    switch (code) {
    case IOCTL_USBPRN_WRITE_DATA:
    case IOCTL_USBPRN_READ_DATA:
        {
            BOOLEAN writing = code == IOCTL_USBPRN_WRITE_DATA;
            ULONG len = writing ? inLen : outLen;
            NTSTATUS why;
            if (len > RDCUPR_DATA_MAX || (writing && outLen < len)) {
                return WdComplete(Irp, STATUS_INVALID_PARAMETER, 0);
            }
            why = WdWhyNot(d);
            if (!NT_SUCCESS(why)) {
                return WdComplete(Irp, why, 0);
            }
            if (len == 0) {
                return WdComplete(Irp, STATUS_SUCCESS, 0);
            }
            if (sys == NULL) {
                return WdComplete(Irp, STATUS_INVALID_PARAMETER, 0);
            }
            return WdBegin(d, Irp, len, writing);
        }
    case IOCTL_USBPRINT_GET_LPT_STATUS:
        if (outLen < 1) {
            return WdComplete(Irp, STATUS_BUFFER_TOO_SMALL, 0);
        }
        return WdControlQueue(d, Irp);

    case IOCTL_USBPRINT_GET_1284_ID:
        if (outLen < 2) {
            return WdComplete(Irp, STATUS_BUFFER_TOO_SMALL, 0);
        }
        return WdControlQueue(d, Irp);

    case IOCTL_USBPRINT_SOFT_RESET:
        return WdControlQueue(d, Irp);

    case IOCTL_USBPRINT_VENDOR_SET_COMMAND:
    case IOCTL_USBPRINT_VENDOR_GET_COMMAND:
        return WdComplete(Irp, STATUS_NOT_SUPPORTED, 0);

    case IOCTL_USBPRN_SET_TIMEOUTS:
        if (inLen < sizeof(UP_TIMEOUTS)) {
            return WdComplete(Irp, STATUS_BUFFER_TOO_SMALL, 0);
        }
        d->WriteMs = ((UP_TIMEOUTS *)sys)->WriteMs;
        d->ReadMs = ((UP_TIMEOUTS *)sys)->ReadMs;
        if (!WdHold(d)) {
            return WdComplete(Irp, STATUS_DEVICE_NOT_CONNECTED, 0);
        }
        inst = WdHostUse(d);
        if (inst != NULL) {
            RdcuPrSetTimeouts(inst, d->WriteMs, d->ReadMs);
            WdHostDone(d);
        }
        WdRelease(d);
        return WdComplete(Irp, STATUS_SUCCESS, 0);

    case IOCTL_USBPRN_GET_INFO:
        if (outLen < sizeof(UP_INFO)) {
            return WdComplete(Irp, STATUS_BUFFER_TOO_SMALL, 0);
        }
        if (!WdHold(d)) {
            return WdComplete(Irp, STATUS_DEVICE_NOT_CONNECTED, 0);
        }
        inst = WdHostUse(d);
        WdFillInfo(d, inst, (UP_INFO *)sys);
        if (inst != NULL) {
            WdHostDone(d);
        }
        WdRelease(d);
        return WdComplete(Irp, STATUS_SUCCESS, sizeof(UP_INFO));
    }
    return WdComplete(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
}

/* Whether a create asks to write (FILE_WRITE_DATA); FALSE when unknown. */
static BOOLEAN WdWantsWrite(PIO_STACK_LOCATION sl)
{
    if (sl->Parameters.Create.SecurityContext == NULL) {
        return FALSE;
    }
    return (sl->Parameters.Create.SecurityContext->DesiredAccess & FILE_WRITE_DATA) != 0;
}

static NTSTATUS WdCreate(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    WD_DEV *d = (WD_DEV *)Fdo->DeviceExtension;
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(Irp);
    BOOLEAN writer = WdWantsWrite(sl);
    KIRQL irql;

    KeAcquireSpinLock(&d->Lock, &irql);
    if (d->Removed || !d->Started) {
        KeReleaseSpinLock(&d->Lock, irql);
        return WdComplete(Irp, STATUS_DEVICE_NOT_CONNECTED, 0);
    }
    if (writer && d->Writers != 0) {
        KeReleaseSpinLock(&d->Lock, irql);
        return WdComplete(Irp, STATUS_SHARING_VIOLATION, 0);
    }
    if (writer) {
        d->Writers++;
    }
    d->OpenCount++;
    KeReleaseSpinLock(&d->Lock, irql);
    if (sl->FileObject != NULL) {
        sl->FileObject->FsContext2 = (PVOID)(ULONG)(writer ? 1 : 0);
    }
    return WdComplete(Irp, STATUS_SUCCESS, 0);
}

static NTSTATUS WdCleanup(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    (void)Fdo;
    return WdComplete(Irp, STATUS_SUCCESS, 0);
}

static NTSTATUS WdClose(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    WD_DEV *d = (WD_DEV *)Fdo->DeviceExtension;
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(Irp);
    BOOLEAN last;
    KIRQL irql;

    KeAcquireSpinLock(&d->Lock, &irql);
    if (sl->FileObject != NULL && sl->FileObject->FsContext2 != NULL && d->Writers != 0) {
        d->Writers--;
    }
    if (d->OpenCount != 0) {
        d->OpenCount--;
    }
    last = (BOOLEAN)(d->OpenCount == 0 && d->DeletePending);
    KeReleaseSpinLock(&d->Lock, irql);
    (void)WdComplete(Irp, STATUS_SUCCESS, 0);
    if (last) {
        IoDeleteDevice(Fdo);
    }
    return STATUS_SUCCESS;
}

/* ------------------------------------------------------------------ */
/* Plug and Play and power                                            */
/* ------------------------------------------------------------------ */

static NTSTATUS WdStarted(PDEVICE_OBJECT Fdo, PIRP Irp, PVOID Ctx)
{
    (void)Fdo;
    (void)Irp;
    (void)KeSetEvent((PKEVENT)Ctx, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static NTSTATUS WdDownWait(WD_DEV *d, PIRP Irp)
{
    KEVENT done;
    NTSTATUS s;

    KeInitializeEvent(&done, NotificationEvent, FALSE);
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, WdStarted, &done, TRUE, TRUE, TRUE);
    s = IoCallDriver(d->Lower, Irp);
    if (s == STATUS_PENDING) {
        RdcuClAwWaitSignal(&done);
        s = Irp->IoStatus.Status;
    }
    return s;
}

static NTSTATUS WdForwardDone(PDEVICE_OBJECT Fdo, PIRP Irp, PVOID Ctx)
{
    (void)Fdo;
    if (Irp->PendingReturned) {
        IoMarkIrpPending(Irp);
    }
    WdRelease((WD_DEV *)Ctx);
    return STATUS_SUCCESS;
}

static void WdForward(WD_DEV *d, PIRP Irp)
{
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, WdForwardDone, d, TRUE, TRUE, TRUE);
}

static void WdStopDevice(WD_DEV *d)
{
    KIRQL irql;

    KeAcquireSpinLock(&d->Lock, &irql);
    d->Started = FALSE;
    d->Suspended = FALSE;
    d->DevAsleep = FALSE;
    d->SysAsleep = FALSE;
    KeReleaseSpinLock(&d->Lock, irql);
    WdUnbind(d);
}

static NTSTATUS WdRemove(WD_DEV *d, PDEVICE_OBJECT Fdo, PIRP Irp)
{
    NTSTATUS s;
    KIRQL irql;
    WD_DEV **at;
    BOOLEAN del;

    KeAcquireSpinLock(&d->Lock, &irql);
    d->Removed = TRUE;
    KeReleaseSpinLock(&d->Lock, irql);
    WdStopDevice(d);
    WdRelease(d);
    WdRelease(d);
    /* every request of this device ended first, a held power-down among
       them (passed below by the cancel work item), so nothing follows the
       removal down the stack */
    RdcuClAwWaitSignal(&d->NoHolds);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoSkipCurrentIrpStackLocation(Irp);
    s = IoCallDriver(d->Lower, Irp);
    KeAcquireSpinLock(&WdListLock, &irql);
    for (at = &WdList; *at != NULL && *at != d; at = &(*at)->Next) {
    }
    if (*at != NULL) {
        *at = d->Next;
    }
    KeReleaseSpinLock(&WdListLock, irql);
    IoDetachDevice(d->Lower);
    KeAcquireSpinLock(&d->Lock, &irql);
    del = (BOOLEAN)(d->OpenCount == 0);
    if (!del) {
        d->DeletePending = TRUE;
    }
    KeReleaseSpinLock(&d->Lock, irql);
    if (del) {
        IoDeleteDevice(Fdo);
    }
    return s;
}

static NTSTATUS WdPnp(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    WD_DEV *d = (WD_DEV *)Fdo->DeviceExtension;
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(Irp);
    KIRQL irql;
    NTSTATUS s;

    if (!WdHold(d)) {
        return WdComplete(Irp, STATUS_DELETE_PENDING, 0);
    }
    switch (sl->MinorFunction) {
    case IRP_MN_START_DEVICE:
        s = WdDownWait(d, Irp);
        if (NT_SUCCESS(s)) {
            s = WdBind(d);
            if (NT_SUCCESS(s)) {
                d->PortNumber = WdAssignPort(d);
                if (d->PortNumber == 0) {
                    WdUnbind(d);
                    s = STATUS_INSUFFICIENT_RESOURCES;
                } else {
                    d->PortHeld = TRUE;
                    s = WdMakeLink(d);
                    if (!NT_SUCCESS(s)) {
                        WdUnbind(d);
                    } else {
                        KeAcquireSpinLock(&d->Lock, &irql);
                        d->Started = TRUE;
                        KeReleaseSpinLock(&d->Lock, irql);
                        s = STATUS_SUCCESS;
                    }
                }
            }
        }
        (void)WdComplete(Irp, s, 0);
        WdRelease(d);
        return s;

    case IRP_MN_STOP_DEVICE:
    case IRP_MN_SURPRISE_REMOVAL:
        WdStopDevice(d);
        Irp->IoStatus.Status = STATUS_SUCCESS;
        WdForward(d, Irp);
        return IoCallDriver(d->Lower, Irp);

    case IRP_MN_QUERY_STOP_DEVICE:
    case IRP_MN_CANCEL_STOP_DEVICE:
    case IRP_MN_QUERY_REMOVE_DEVICE:
    case IRP_MN_CANCEL_REMOVE_DEVICE:
        Irp->IoStatus.Status = STATUS_SUCCESS;
        WdForward(d, Irp);
        return IoCallDriver(d->Lower, Irp);

    case IRP_MN_REMOVE_DEVICE:
        return WdRemove(d, Fdo, Irp);

    default:
        WdForward(d, Irp);
        return IoCallDriver(d->Lower, Irp);
    }
}

/* A power request passed down: the next one let in, the request's hold let
   go by its completion (WdForwardDone, or WdPowerUpDone for a wake).
   Context: PASSIVE_LEVEL or DISPATCH_LEVEL; no lock held. */
static NTSTATUS WdPowerDown(WD_DEV *d, PIRP Irp, PIO_COMPLETION_ROUTINE done)
{
    PoStartNextPowerIrp(Irp);
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, done, d, TRUE, TRUE, TRUE);
    return PoCallDriver(d->Lower, Irp);
}

/* A set to D0 or to the working state, completed below: on success its sleep
   flag is cleared, and I/O is let in again once neither state sleeps; on a
   failure the flag stays (the device did not come back). */
static NTSTATUS WdPowerUpDone(PDEVICE_OBJECT Fdo, PIRP Irp, PVOID Ctx)
{
    WD_DEV *d = (WD_DEV *)Ctx;
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(Irp);
    KIRQL irql;

    (void)Fdo;
    if (Irp->PendingReturned) {
        IoMarkIrpPending(Irp);
    }
    if (NT_SUCCESS(Irp->IoStatus.Status)) {
        KeAcquireSpinLock(&d->Lock, &irql);
        if (sl->Parameters.Power.Type == DevicePowerState) {
            d->DevAsleep = FALSE;
        } else {
            d->SysAsleep = FALSE;
        }
        d->Suspended = (BOOLEAN)(d->DevAsleep || d->SysAsleep);
        KeReleaseSpinLock(&d->Lock, irql);
    }
    WdRelease(d);
    return STATUS_SUCCESS;
}

/* Passes down the power-downs that waited for the write and the read to end
   (WdPower), once both directions are free. Context: the cancel work item,
   PASSIVE_LEVEL; no lock held. */
static void WdPowerResume(WD_DEV *d)
{
    PIRP pend[2];
    KIRQL irql;
    int k;

    KeAcquireSpinLock(&d->Lock, &irql);
    for (k = 0; k < 2; k++) {
        pend[k] = NULL;
        if (d->W.Irp == NULL && d->R.Irp == NULL) {
            pend[k] = d->PowerPend[k];
            d->PowerPend[k] = NULL;
        }
    }
    KeReleaseSpinLock(&d->Lock, irql);
    for (k = 0; k < 2; k++) {
        if (pend[k] != NULL) {
            (void)WdPowerDown(d, pend[k], WdForwardDone);
        }
    }
}

static NTSTATUS WdPower(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    WD_DEV *d = (WD_DEV *)Fdo->DeviceExtension;
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(Irp);
    KIRQL irql;
    BOOLEAN dev;
    BOOLEAN down;

    if (!WdHold(d)) {
        PoStartNextPowerIrp(Irp);
        return WdComplete(Irp, STATUS_DELETE_PENDING, 0);
    }
    /* only a set of the device's or the system's state changes the flags,
       each kept apart so that one coming back to work does not wake I/O
       while the other still sleeps; a query, a wait-wake and the rest pass
       down and change nothing */
    if (sl->MinorFunction != IRP_MN_SET_POWER ||
        (sl->Parameters.Power.Type != DevicePowerState &&
         sl->Parameters.Power.Type != SystemPowerState)) {
        return WdPowerDown(d, Irp, WdForwardDone);
    }
    dev = (BOOLEAN)(sl->Parameters.Power.Type == DevicePowerState);
    down = dev ? (BOOLEAN)(sl->Parameters.Power.State.DeviceState != PowerDeviceD0)
               : (BOOLEAN)(sl->Parameters.Power.State.SystemState != PowerSystemWorking);
    if (!down) {
        /* a wake: I/O let in only once the stack below has come back
           (WdPowerUpDone) */
        return WdPowerDown(d, Irp, WdPowerUpDone);
    }
    /* a sleep: no new write or read from now; one in flight is cancelled,
       and the request goes down only once it has ended, so the stack below
       never sleeps under a transfer */
    KeAcquireSpinLock(&d->Lock, &irql);
    if (dev) {
        d->DevAsleep = TRUE;
    } else {
        d->SysAsleep = TRUE;
    }
    d->Suspended = TRUE;
    if ((d->W.Irp != NULL || d->R.Irp != NULL) && d->PowerPend[dev ? 0 : 1] == NULL) {
        d->PowerPend[dev ? 0 : 1] = Irp;
        IoMarkIrpPending(Irp);
        if (d->W.Irp != NULL && !d->W.Ended) {
            d->W.CancelWanted = TRUE;
        }
        if (d->R.Irp != NULL && !d->R.Ended) {
            d->R.CancelWanted = TRUE;
        }
        WdKick(d);
        KeReleaseSpinLock(&d->Lock, irql);
        return STATUS_PENDING;
    }
    KeReleaseSpinLock(&d->Lock, irql);
    return WdPowerDown(d, Irp, WdForwardDone);
}
static NTSTATUS WdPassDown(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    WD_DEV *d = (WD_DEV *)Fdo->DeviceExtension;

    if (!WdHold(d)) {
        return WdComplete(Irp, STATUS_DELETE_PENDING, 0);
    }
    WdForward(d, Irp);
    return IoCallDriver(d->Lower, Irp);
}

static NTSTATUS WdRefuse(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    (void)Fdo;
    return WdComplete(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
}

/* ------------------------------------------------------------------ */
/* DriverEntry and AddDevice                                          */
/* ------------------------------------------------------------------ */

static NTSTATUS WdAddDevice(PDRIVER_OBJECT Driver, PDEVICE_OBJECT Pdo)
{
    PDEVICE_OBJECT fdo = NULL;
    UNICODE_STRING name;
    WCHAR nb[WD_NAME_MAX];
    WD_DEV *d;
    ULONG tag = (ULONG)InterlockedIncrement(&WdTagCounter);
    KIRQL irql;
    UCHAR *b;
    ULONG n;
    NTSTATUS s;

    WdNameN(&name, nb, WD_NAME_MAX, "\\Device\\UsbPrnF", tag);
    s = IoCreateDevice(Driver, sizeof(WD_DEV), &name, FILE_DEVICE_UNKNOWN, 0, FALSE, &fdo);
    if (!NT_SUCCESS(s)) {
        return s;
    }
    d = (WD_DEV *)fdo->DeviceExtension;
    for (b = (UCHAR *)d, n = sizeof(WD_DEV); n != 0; n--) {
        *b++ = 0;
    }
    d->Self = fdo;
    d->Pdo = Pdo;
    d->Tag = tag;
    d->Holds = 1;
    d->ReadMs = RDCUPR_READ_MS;
    if (RdcuPlatIsNt()) d->WriteMs = 20000;
    KeInitializeSpinLock(&d->Lock);
    KeInitializeEvent(&d->NoHolds, NotificationEvent, FALSE);
    KeInitializeEvent(&d->NoHostUsers, NotificationEvent, FALSE);
    d->Lower = IoAttachDeviceToDeviceStack(fdo, Pdo);
    if (d->Lower == NULL) {
        IoDeleteDevice(fdo);
        return STATUS_NO_SUCH_DEVICE;
    }
    KeAcquireSpinLock(&WdListLock, &irql);
    d->Next = WdList;
    WdList = d;
    KeReleaseSpinLock(&WdListLock, irql);
    fdo->Flags |= DO_BUFFERED_IO;
    fdo->Flags |= d->Lower->Flags & DO_POWER_PAGABLE;
    fdo->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

static VOID WdUnload(PDRIVER_OBJECT Driver)
{
    (void)Driver;
}

NTSTATUS DriverEntry(PDRIVER_OBJECT Driver, PUNICODE_STRING Path)
{
    ULONG i;

    RdcuClAwImage(Driver);
    RdcuPlatInit(Path != NULL ? (const unsigned short *)Path->Buffer : NULL,
                 Path != NULL ? (unsigned int)Path->Length : 0U);
    KeInitializeSpinLock(&WdListLock);
    KeInitializeSpinLock(&WdLiveLock);
    KeInitializeEvent(&WdAssignLock, SynchronizationEvent, TRUE);
    WdList = NULL;
    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++) {
        Driver->MajorFunction[i] = WdRefuse;
    }
    Driver->MajorFunction[IRP_MJ_CREATE] = WdCreate;
    Driver->MajorFunction[IRP_MJ_CLOSE] = WdClose;
    Driver->MajorFunction[IRP_MJ_CLEANUP] = WdCleanup;
    Driver->MajorFunction[IRP_MJ_READ] = WdRead;
    Driver->MajorFunction[IRP_MJ_WRITE] = WdWrite;
    Driver->MajorFunction[IRP_MJ_DEVICE_CONTROL] = WdDeviceControl;
    Driver->MajorFunction[IRP_MJ_SYSTEM_CONTROL] = WdPassDown;
    Driver->MajorFunction[IRP_MJ_PNP] = WdPnp;
    Driver->MajorFunction[IRP_MJ_POWER] = WdPower;
    Driver->DriverExtension->AddDevice = WdAddDevice;
    Driver->DriverUnload = WdUnload;
    return STATUS_SUCCESS;
}
