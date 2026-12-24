/*
 * rdcuhcwd.c - HIDCLASS.SYS, the HID class stand-in's WDM file (design
 * record 0023, section 10, step 3; record 0032, section 11, step 2): the
 * one file of the image that includes a system header. It exports
 * HidRegisterMinidriver alone, as every system read does (record 0023,
 * section 1), and gives the stand-in's own part (rdcuhcsp.c) what it
 * asks of a system:
 *
 *   - the registration: the minidriver's four entries kept by the part,
 *     the stand-in's own put in their place;
 *   - the function devices, their extension beginning with
 *     HID_DEVICE_EXTENSION, one stack location kept for the stand-in so
 *     that it calls the minidriver's entries with a location of its own;
 *   - RDCUHC_SYS: the part's requests made into internal device control
 *     requests (rdcuhcwm.c's forms), the Plug and Play requests passed to
 *     the minidriver and waited for, the work entry on a work item, the
 *     events, the flush;
 *   - Plug and Play: a start, a stop, a surprise removal and a removal
 *     made the part's (RdcuHcPnpAction), every other request passed;
 *   - the contract's services (rdcuclsv.h) for each device's report half,
 *     and the names of the lower edge the HID core's USB half, in the same
 *     file as the report half, calls: none is reached here, each refuses;
 *   - the settings: RdcUsbHidPollMs from the key the first registering
 *     minidriver's registry path names, the HID core's from each device's
 *     keys (docs/using/hid-class-stand-in.md);
 *   - the status record (rdcuhcsr.h; record 0023, section 13): that path
 *     and the interval applied, on a device of its own made at the first
 *     registration taken;
 *   - the upper side, by the platform helper (record 0021): on NT 3.1 to
 *     4.0 the keyboard and pointer port devices of record 0032 (rdcuhcnp.c);
 *     on Windows 95 under VMM 4.00 or later the keys forced into VKD and
 *     the posts to VMOUSE of record 0035 (rdcuhc9p.c, its VxD calls in
 *     rdcuhc9v.c), with the side's DPC and its 50 ms timer.
 *
 * Its imports are WDM 1.0's, each one Windows 98 first edition and Second
 * Edition export and rdc-winwdm's two loaders give
 * (scripts/imports/hidclass.imports; scripts/build-hidclass.ps1 checks
 * them). Built with MSVC 6.0 and the Windows 2000 DDK's wdm.h.
 *
 * Names are drafts (roadmap task 0.7): rdcu, hc for the HID class
 * stand-in, wd for its WDM file; the image's name is the framework's.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <wdm.h>
#ifndef _NTDEF_
#define _NTDEF_         /* the kit's types stand (rdcutypes.h) */
#endif
#include "rdcuplat.h"
#include "rdcuhcwm.h"
#include "rdcuhcnp.h"
#include "rdcuhc9p.h"
#include "rdcuclut.h"

#define HC_TAG          0x63686452UL    /* 'Rdhc' in a pool dump */
#define HC_KEY_ROOM     128             /* a value's partial information the stand-in reads */

NTSTATUS DriverEntry(PDRIVER_OBJECT Driver, PUNICODE_STRING Path);
NTSTATUS HidRegisterMinidriver(RDCUHC_HIDREG *Reg);

/* ------------------------------------------------------------------ */
/* One function device                                                */
/* ------------------------------------------------------------------ */

typedef struct HcFdoS {
    RDCUHC_HIDEXT   Hid;            /* first: the minidriver reads it (hidport.h 81-116) */
    struct HcFdoS  *Link;           /* the stand-in's list of its function devices, under HcFdoSpin */
    PDEVICE_OBJECT  Self;
    PDEVICE_OBJECT  Next;
    RDCUHC_MINI    *Mini;
    RDCUHC_DEV     *Dev;
    PIRP            Pnp;            /* the Plug and Play request the part is serving, for Mini */
    UCHAR           Stopped;        /* the part stopped by a stop or a surprise removal */
    KSPIN_LOCK      RunLock;        /* Wk, Tm and each request's Sys */
    RDCUHC_RUN      Wk;
    KTIMER          WkTimer;
    KDPC            WkDpc;
    WORK_QUEUE_ITEM WkItem;
    RDCUHC_RUN      Tm;
    KTIMER          TmTimer;
    KDPC            TmDpc;
    KEVENT          Idle;           /* the runs ended after a flush */
    KEVENT          Ev[2];          /* RDCUHC_EV_SYNC, RDCUHC_EV_DRAIN */
    KSPIN_LOCK      InstLock;       /* the report half's lock (RdcuClLock) */
} HC_FDO;

#define HC_HEAD         ((sizeof(HC_FDO) + 15) & ~15)   /* the minidriver's area follows */

/* One request with the minidriver: freed by the last of its completion and a cancel */
typedef struct HcIoS {
    PIRP            Irp;
    HC_FDO         *Fdo;
    RDCUHC_REQ     *Req;
    RDCUHC_XFER     Packet;
    LONG            Refs;           /* under the device's RunLock */
} HC_IO;

/* A request's Sys before it is sent: a cancel asked, so that the send ends it cancelled */
#define HC_CANCEL_ASKED ((void *)1)

/* ------------------------------------------------------------------ */
/* The stand-in                                                       */
/* ------------------------------------------------------------------ */

static RDCUHC       Hc;
static KSPIN_LOCK   HcSpin;
static int          HcReady;        /* RdcuHcInit made, at the first registration */
static HC_FDO      *HcFdos;         /* the function devices the stand-in made, under HcFdoSpin */
static KSPIN_LOCK   HcFdoSpin;

/* The NT upper side (record 0032) */
static RDCUNT_INPUT NtIn;
static KSPIN_LOCK   NtSpin;
static int          NtOn;           /* the upper side is the NT ports' */
static int          NtVersionRead;
static PDEVICE_OBJECT NtDev[2];     /* the keyboard and pointer port devices, by RDCUNT_PORT_* */
static int          NtPortsMade;    /* made, or tried, at the first registration taken */

/* The status record (record 0023, section 13): written at the registrations alone, read by
   the device's requests once shown */
static RDCUHC_STKEEP St;
static PDEVICE_OBJECT StDev;        /* its device, made once, kept for the session */

/* The driver object whose entries the stand-in took (RdcuHcTake), the one of the first
   registration taken, which holds the NT ports and the status device. Written at that
   registration alone, Drv before its entries are taken, so that a request that reaches the
   stand-in by a taken entry finds Prev filled */
static PDRIVER_OBJECT HcTakenDrv;
static const void  *HcTakenPrev[RDCUHC_MJ_COUNT];
static LONG         NtWheels;       /* pointers served that have a wheel, under NtSpin */
static ULONG        NtLost[2];

/* The Windows 95 upper side (record 0035) */
static RDCU95_INPUT In95;
static KDPC         KeyDpc95;       /* the keys to VKD, queued at a key's arrival */
static KDPC         TmDpc95;        /* the timer's: the keys left and the lights */
static KTIMER       Tm95;
static ULONG        Lost95;         /* the lost count last logged, the DPCs' alone */
static int          Tm95Armed;      /* Tm95 set and its DPC not yet begun, under the side's lock */

static VOID HcWorkItem(PVOID Context);

/* ------------------------------------------------------------------ */
/* Small helpers                                                      */
/* ------------------------------------------------------------------ */

static void HcZero(void *P, ULONG N)
{
    UCHAR *b = (UCHAR *)P;

    while (N-- != 0) {
        *b++ = 0;
    }
}

/* A device's extension where the device is a function device the stand-in made, else NULL: a
   device the minidriver made itself is told by the list alone, its extension never read */
static HC_FDO *HcFdoOf(PDEVICE_OBJECT Dev)
{
    HC_FDO *f;
    KIRQL old;

    KeAcquireSpinLock(&HcFdoSpin, &old);
    for (f = HcFdos; f != NULL && f->Self != Dev; f = f->Link) {
    }
    KeReleaseSpinLock(&HcFdoSpin, old);
    return f;
}

static void HcFdoList(HC_FDO *F, int In)
{
    HC_FDO **pp;
    KIRQL old;

    KeAcquireSpinLock(&HcFdoSpin, &old);
    if (In) {
        F->Link = HcFdos;
        HcFdos = F;
    } else {
        for (pp = &HcFdos; *pp != NULL; pp = &(*pp)->Link) {
            if (*pp == F) {
                *pp = F->Link;
                break;
            }
        }
    }
    KeReleaseSpinLock(&HcFdoSpin, old);
}

/* The minidriver's entry run with the request at the location below the stand-in's: the
   location the stand-in filled (or copied) is made current, as IoCallDriver would make it */
static NTSTATUS HcCallMini(PDEVICE_OBJECT Fdo, const void *Entry, PIRP Irp)
{
    PIO_STACK_LOCATION s;

    IoSetNextIrpStackLocation(Irp);
    s = IoGetCurrentIrpStackLocation(Irp);
    s->DeviceObject = Fdo;
    return ((PDRIVER_DISPATCH)Entry)(Fdo, Irp);
}

static NTSTATUS HcComplete(PIRP Irp, NTSTATUS Status)
{
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

/* A request the stand-in answers itself at its own location: a power request lets the next one
   start first, as every driver that completes one does */
static NTSTATUS HcRefuse(PIRP Irp, NTSTATUS Status)
{
    if (IoGetCurrentIrpStackLocation(Irp)->MajorFunction == IRP_MJ_POWER) {
        PoStartNextPowerIrp(Irp);
    }
    return HcComplete(Irp, Status);
}

/* A key opened by its full path, for reading */
static int HcOpenPath(PUNICODE_STRING Path, HANDLE *Key)
{
    OBJECT_ATTRIBUTES oa;

    if (Path == NULL || Path->Buffer == NULL || Path->Length == 0) {
        return 0;
    }
    InitializeObjectAttributes(&oa, Path, OBJ_CASE_INSENSITIVE, NULL, NULL);
    return NT_SUCCESS(ZwOpenKey(Key, KEY_READ, &oa));
}

static int HcOpenText(PCWSTR Text, HANDLE *Key)
{
    UNICODE_STRING u;

    RtlInitUnicodeString(&u, Text);
    return HcOpenPath(&u, Key);
}

/* A value's partial information, into Room bytes */
static int HcQuery(HANDLE Key, PCWSTR Name, KEY_VALUE_PARTIAL_INFORMATION *Info, ULONG Room)
{
    UNICODE_STRING u;
    ULONG got = 0;

    RtlInitUnicodeString(&u, Name);
    return NT_SUCCESS(ZwQueryValueKey(Key, &u, KeyValuePartialInformation, Info, Room, &got));
}

static int HcQueryNumber(HANDLE Key, PCWSTR Name, ULONG *Value)
{
    ULONG room[HC_KEY_ROOM / sizeof(ULONG)];
    KEY_VALUE_PARTIAL_INFORMATION *info = (KEY_VALUE_PARTIAL_INFORMATION *)room;

    if (!HcQuery(Key, Name, info, sizeof(room))) {
        return 0;
    }
    return RdcuHcRegNumber(info->Type, info->Data, info->DataLength, Value);
}

/* ------------------------------------------------------------------ */
/* RDCUHC_SYS                                                         */
/* ------------------------------------------------------------------ */

static RDCUCL_TOKEN SysLock(void *Ctx)
{
    KIRQL old;

    (void)Ctx;
    KeAcquireSpinLock(&HcSpin, &old);
    return (RDCUCL_TOKEN)(ULONG_PTR)old;
}

static void SysUnlock(void *Ctx, RDCUCL_TOKEN Token)
{
    (void)Ctx;
    KeReleaseSpinLock(&HcSpin, (KIRQL)(ULONG_PTR)Token);
}

static NTSTATUS HcPnpDone(PDEVICE_OBJECT Unused, PIRP Irp, PVOID Context)
{
    (void)Unused;
    (void)Irp;
    KeSetEvent((PKEVENT)Context, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

/* The minidriver's AddDevice, or its Plug and Play entry with the request being served, waited
   for; the request comes back to the stand-in, which completes it */
static LONG SysMini(void *DevSys, const void *Entry, ULONG Op)
{
    HC_FDO *f = (HC_FDO *)DevSys;
    KEVENT done;
    NTSTATUS st;
    PIRP irp = f->Pnp;

    if (Entry == NULL) {
        return STATUS_INVALID_DEVICE_STATE;
    }
    if (Op == RDCUHC_MO_ADD) {
        return ((PDRIVER_ADD_DEVICE)Entry)(f->Self->DriverObject, f->Self);
    }
    if (irp == NULL) {
        return STATUS_INVALID_DEVICE_STATE;
    }
    KeInitializeEvent(&done, NotificationEvent, FALSE);
    IoCopyCurrentIrpStackLocationToNext(irp);
    IoSetCompletionRoutine(irp, HcPnpDone, &done, TRUE, TRUE, TRUE);
    st = HcCallMini(f->Self, Entry, irp);
    if (st == STATUS_PENDING) {
        KeWaitForSingleObject(&done, Executive, KernelMode, FALSE, NULL);
    }
    return irp->IoStatus.Status;
}

static void HcIoPut(HC_FDO *F, HC_IO *Io)
{
    KIRQL old;
    LONG left;

    KeAcquireSpinLock(&F->RunLock, &old);
    left = --Io->Refs;
    KeReleaseSpinLock(&F->RunLock, old);
    if (left == 0) {
        IoFreeIrp(Io->Irp);
        ExFreePool(Io);
    }
}

static NTSTATUS HcIoDone(PDEVICE_OBJECT Unused, PIRP Irp, PVOID Context)
{
    HC_IO *io = (HC_IO *)Context;
    RDCUHC_REQ *req = io->Req;
    HC_FDO *f = io->Fdo;
    NTSTATUS st = Irp->IoStatus.Status;
    ULONG info = (ULONG)Irp->IoStatus.Information;
    KIRQL old;

    (void)Unused;
    KeAcquireSpinLock(&f->RunLock, &old);
    req->Sys = NULL;
    KeReleaseSpinLock(&f->RunLock, old);
    HcIoPut(f, io);
    /* the part may give the request back inside; nothing of it is touched after */
    RdcuHcDone(req, st, info);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static void SysSend(void *DevSys, const void *Entry, RDCUHC_REQ *Req)
{
    HC_FDO *f = (HC_FDO *)DevSys;
    RDCUHC_FORM form;
    PIO_STACK_LOCATION s;
    HC_IO *io;
    PIRP irp = NULL;
    KIRQL old;

    io = (HC_IO *)ExAllocatePoolWithTag(NonPagedPool, sizeof(HC_IO), HC_TAG);
    if (io != NULL) {
        HcZero(io, sizeof(HC_IO));
        irp = IoAllocateIrp(f->Self->StackSize, FALSE);
    }
    if (irp == NULL || Entry == NULL || !RdcuHcFormOf(Req, &io->Packet, &form)) {
        if (irp != NULL) {
            IoFreeIrp(irp);
        }
        if (io != NULL) {
            ExFreePool(io);
        }
        KeAcquireSpinLock(&f->RunLock, &old);
        Req->Sys = NULL;
        KeReleaseSpinLock(&f->RunLock, old);
        RdcuHcDone(Req, irp == NULL ? STATUS_INSUFFICIENT_RESOURCES : STATUS_NOT_SUPPORTED, 0);
        return;
    }
    io->Irp = irp;
    io->Fdo = f;
    io->Req = Req;
    io->Refs = 1;                   /* the completion's */
    KeAcquireSpinLock(&f->RunLock, &old);
    if (Req->Sys == HC_CANCEL_ASKED) {
        /* cancelled before it reached the minidriver: it ends cancelled now */
        Req->Sys = NULL;
        KeReleaseSpinLock(&f->RunLock, old);
        IoFreeIrp(irp);
        ExFreePool(io);
        RdcuHcDone(Req, STATUS_CANCELLED, 0);
        return;
    }
    Req->Sys = io;
    KeReleaseSpinLock(&f->RunLock, old);

    irp->UserBuffer = form.UserBuffer;
    irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    irp->IoStatus.Information = 0;
    s = IoGetNextIrpStackLocation(irp);
    s->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    s->MinorFunction = 0;
    s->Parameters.DeviceIoControl.IoControlCode = form.Code;
    s->Parameters.DeviceIoControl.InputBufferLength = form.InLength;
    s->Parameters.DeviceIoControl.OutputBufferLength = form.OutLength;
    s->Parameters.DeviceIoControl.Type3InputBuffer = NULL;
    IoSetCompletionRoutine(irp, HcIoDone, io, TRUE, TRUE, TRUE);
    (void)HcCallMini(f->Self, Entry, irp);
}

static void SysCancel(void *DevSys, RDCUHC_REQ *Req)
{
    HC_FDO *f = (HC_FDO *)DevSys;
    HC_IO *io;
    KIRQL old;

    KeAcquireSpinLock(&f->RunLock, &old);
    io = (HC_IO *)Req->Sys;
    if (io == NULL) {
        /* not sent yet, or ended: a send that follows ends it cancelled */
        Req->Sys = HC_CANCEL_ASKED;
        KeReleaseSpinLock(&f->RunLock, old);
        return;
    }
    if (io == (HC_IO *)HC_CANCEL_ASKED) {
        KeReleaseSpinLock(&f->RunLock, old);
        return;
    }
    io->Refs++;
    KeReleaseSpinLock(&f->RunLock, old);
    (void)IoCancelIrp(io->Irp);
    HcIoPut(f, io);
}

/* The work entry and the timer: the runs' lock held */
static void HcRunAct(HC_FDO *F, KTIMER *Timer, KDPC *Dpc, RDCUHC_RUN *R, ULONG Act, ULONG Ms)
{
    LARGE_INTEGER due;

    due.QuadPart = -(LONGLONG)Int32x32To64(Ms, 10000);
    if (Act == RDCUHC_RN_ARM) {
        (void)KeSetTimer(Timer, due, Dpc);
    } else if (Act == RDCUHC_RN_REARM) {
        if (KeCancelTimer(Timer)) {
            (void)KeSetTimer(Timer, due, Dpc);
        }
        /* else it has fired: its deferred call, due at once, is to run, and R stays armed
           until it does */
    } else if (Act == RDCUHC_RN_QUEUE) {
        ExQueueWorkItem(&F->WkItem, DelayedWorkQueue);
    }
    (void)R;
}

static void HcRunSettle(HC_FDO *F)
{
    if (F->Wk.Flushed && RdcuHcRunIdle(&F->Wk) && RdcuHcRunIdle(&F->Tm)) {
        KeSetEvent(&F->Idle, IO_NO_INCREMENT, FALSE);
    }
}

static void SysWake(void *DevSys, ULONG Ms)
{
    HC_FDO *f = (HC_FDO *)DevSys;
    ULONG act, arm = 0;
    KIRQL old;

    KeAcquireSpinLock(&f->RunLock, &old);
    act = RdcuHcWkAsk(&f->Wk, RdcuClClockMs(), Ms, &arm);
    HcRunAct(f, &f->WkTimer, &f->WkDpc, &f->Wk, act, arm);
    KeReleaseSpinLock(&f->RunLock, old);
}

static VOID HcWkDpc(PKDPC Dpc, PVOID Context, PVOID A1, PVOID A2)
{
    HC_FDO *f = (HC_FDO *)Context;

    (void)Dpc;
    (void)A1;
    (void)A2;
    KeAcquireSpinLockAtDpcLevel(&f->RunLock);
    HcRunAct(f, NULL, NULL, &f->Wk, RdcuHcWkFired(&f->Wk), 0);
    HcRunSettle(f);
    KeReleaseSpinLockFromDpcLevel(&f->RunLock);
}

static void HcNtTurn(void);

static VOID HcWorkItem(PVOID Context)
{
    HC_FDO *f = (HC_FDO *)Context;
    ULONG act;
    KIRQL old;

    KeAcquireSpinLock(&f->RunLock, &old);
    act = RdcuHcWkBegin(&f->Wk);
    HcRunSettle(f);
    KeReleaseSpinLock(&f->RunLock, old);
    if (act != RDCUHC_RN_RUN) {
        return;
    }
    RdcuHcWork(f->Dev);
    if (NtOn) {
        HcNtTurn();
    }
    KeAcquireSpinLock(&f->RunLock, &old);
    HcRunAct(f, NULL, NULL, &f->Wk, RdcuHcWkEnd(&f->Wk), 0);
    HcRunSettle(f);
    KeReleaseSpinLock(&f->RunLock, old);
}

static VOID HcTmDpc(PKDPC Dpc, PVOID Context, PVOID A1, PVOID A2)
{
    HC_FDO *f = (HC_FDO *)Context;
    ULONG act, arm = 0;

    (void)Dpc;
    (void)A1;
    (void)A2;
    KeAcquireSpinLockAtDpcLevel(&f->RunLock);
    act = RdcuHcTmBegin(&f->Tm);
    HcRunSettle(f);
    KeReleaseSpinLockFromDpcLevel(&f->RunLock);
    if (act != RDCUHC_RN_RUN) {
        return;
    }
    RdcuHcTimer(f->Dev);
    KeAcquireSpinLockAtDpcLevel(&f->RunLock);
    act = RdcuHcTmEnd(&f->Tm, RdcuClClockMs(), &arm);
    HcRunAct(f, &f->TmTimer, &f->TmDpc, &f->Tm, act, arm);
    HcRunSettle(f);
    KeReleaseSpinLockFromDpcLevel(&f->RunLock);
}

static void SysFlush(void *DevSys)
{
    HC_FDO *f = (HC_FDO *)DevSys;
    KIRQL old;
    int idle;

    KeAcquireSpinLock(&f->RunLock, &old);
    RdcuHcRunFlush(&f->Wk);
    RdcuHcRunFlush(&f->Tm);
    if (KeCancelTimer(&f->WkTimer)) {
        RdcuHcRunCancelled(&f->Wk);
    }
    if (KeCancelTimer(&f->TmTimer)) {
        RdcuHcRunCancelled(&f->Tm);
    }
    KeReleaseSpinLock(&f->RunLock, old);
    for (;;) {
        KeAcquireSpinLock(&f->RunLock, &old);
        idle = RdcuHcRunIdle(&f->Wk) && RdcuHcRunIdle(&f->Tm);
        if (!idle) {
            KeClearEvent(&f->Idle);
        }
        KeReleaseSpinLock(&f->RunLock, old);
        if (idle) {
            break;
        }
        /* the last run sets it under the lock, after this clear */
        KeWaitForSingleObject(&f->Idle, Executive, KernelMode, FALSE, NULL);
    }
}

static void SysSignal(void *DevSys, ULONG Which)
{
    HC_FDO *f = (HC_FDO *)DevSys;

    KeSetEvent(&f->Ev[Which & 1], IO_NO_INCREMENT, FALSE);
}

static ULONG SysWait(void *DevSys, ULONG Which, ULONG Ms)
{
    HC_FDO *f = (HC_FDO *)DevSys;
    LARGE_INTEGER t;
    NTSTATUS st;

    if (Ms == RDCUHC_WAIT_FOREVER) {
        st = KeWaitForSingleObject(&f->Ev[Which & 1], Executive, KernelMode, FALSE, NULL);
    } else {
        t.QuadPart = -(LONGLONG)Int32x32To64(Ms, 10000);
        st = KeWaitForSingleObject(&f->Ev[Which & 1], Executive, KernelMode, FALSE, &t);
    }
    return st == STATUS_TIMEOUT ? RDCUHC_W_TIMED_OUT : RDCUHC_W_SIGNALLED;
}

static const RDCUHC_SYS HcSys = {
    SysLock, SysUnlock, SysMini, SysSend, SysCancel, SysWake, SysFlush, SysSignal, SysWait
};

/* ------------------------------------------------------------------ */
/* The contract's services, for each device's report half             */
/* ------------------------------------------------------------------ */

PVOID RdcuClMemAlloc(ULONG size)
{
    PVOID p = ExAllocatePoolWithTag(NonPagedPool, size != 0 ? size : 1, HC_TAG);

    if (p != NULL) {
        HcZero(p, size);
    }
    return p;
}

void RdcuClMemFree(PVOID p)
{
    if (p != NULL) {
        ExFreePool(p);
    }
}

RDCUCL_TOKEN RdcuClLock(RDCUCL_HOST *host)
{
    HC_FDO *f = (HC_FDO *)RdcuHcSysOf(host);
    KIRQL old;

    KeAcquireSpinLock(&f->InstLock, &old);
    return (RDCUCL_TOKEN)(ULONG_PTR)old;
}

void RdcuClUnlock(RDCUCL_HOST *host, RDCUCL_TOKEN token)
{
    HC_FDO *f = (HC_FDO *)RdcuHcSysOf(host);

    KeReleaseSpinLock(&f->InstLock, (KIRQL)(ULONG_PTR)token);
}

/* Milliseconds from the tick count: ticks times the increment (100 ns units) over 10,000, as a
   16.16 fixed-point factor, so that no 64-bit division (a run-time library call) is made */
ULONG RdcuClClockMs(void)
{
    static ULONG factor;            /* ms per tick, 16.16 */
    LARGE_INTEGER ticks;
    ULARGE_INTEGER p;
    ULONG f = factor;

    if (f == 0) {
        ULONG inc = KeQueryTimeIncrement();

        f = ((inc / 10000UL) << 16) + (((inc % 10000UL) << 16) / 10000UL);
        factor = f;
    }
    KeQueryTickCount(&ticks);
    p.QuadPart = UInt32x32To64(ticks.LowPart, f);
    return (p.HighPart << 16) + (p.LowPart >> 16) + (((ULONG)ticks.HighPart * f) << 16);
}

void RdcuClStall(ULONG us)
{
    KeStallExecutionProcessor(us);
}

ULONG RdcuClSleep(RDCUCL_HOST *host, ULONG ms)
{
    LARGE_INTEGER t;

    (void)host;
    t.QuadPart = -(LONGLONG)Int32x32To64(ms, 10000);
    (void)KeDelayExecutionThread(KernelMode, FALSE, &t);
    return RDCUCL_WAIT_ELAPSED;
}

void RdcuClWakeWork(RDCUCL_HOST *host)
{
    SysWake(RdcuHcSysOf(host), 0);
}

void RdcuClTimerAt(RDCUCL_HOST *host, ULONG ms)
{
    HC_FDO *f = (HC_FDO *)RdcuHcSysOf(host);
    ULONG act, arm = 0;
    KIRQL old;

    if (ms > RDCUCL_TIMER_MAX) {
        return;
    }
    KeAcquireSpinLock(&f->RunLock, &old);
    act = RdcuHcTmAt(&f->Tm, RdcuClClockMs(), ms, &arm);
    HcRunAct(f, &f->TmTimer, &f->TmDpc, &f->Tm, act, arm);
    KeReleaseSpinLock(&f->RunLock, old);
}

/* A number of the device's keys: its Device Parameters key first, then its driver key, as the
   game pad driver reads its own (docs/using/game-pad-driver.md) */
static int HcDeviceNumber(PDEVICE_OBJECT Pdo, const char *Name, ULONG *Value)
{
    static const ULONG which[2] = { PLUGPLAY_REGKEY_DEVICE, PLUGPLAY_REGKEY_DRIVER };
    WCHAR wide[64];
    HANDLE key;
    ULONG i;
    int have = 0;

    for (i = 0; Name[i] != 0 && i < 63; i++) {
        wide[i] = (WCHAR)(UCHAR)Name[i];
    }
    wide[i] = 0;
    for (i = 0; i < 2 && !have; i++) {
        if (NT_SUCCESS(IoOpenDeviceRegistryKey(Pdo, which[i], KEY_READ, &key))) {
            have = HcQueryNumber(key, wide, Value);
            ZwClose(key);
        }
    }
    return have;
}

RDCUCL_STATUS RdcuClConfigGet(RDCUCL_HOST *host, ULONG setting, ULONG *value)
{
    HC_FDO *f = (HC_FDO *)RdcuHcSysOf(host);
    const RDCUCL_SETTING *s;
    ULONG raw = 0;
    int have;

    if (setting >= RdcuHidClass.SettingCount || RdcuHidClass.Settings == NULL) {
        return RDCUCL_E_PARAM;
    }
    s = &RdcuHidClass.Settings[setting];
    have = HcDeviceNumber((PDEVICE_OBJECT)f->Hid.PhysicalDeviceObject, s->Name, &raw);
    *value = RdcuHcSettingOf(s, have, raw);
    return RDCUCL_OK;
}

/* The line with its end (RdcuHcLogText): without it the debugger runs the next line, the
   host's among them, on after this one */
BOOLEAN RdcuClLogLine(const char *text)
{
    char line[RDCUCL_UT_LINE + 1];

    if (text == NULL) {
        return FALSE;
    }
    (void)RdcuHcLogText(line, sizeof(line), text);
    DbgPrint("%s", line);
    return TRUE;
}

/* The lower edge: the HID core's USB half is in the image beside its report half and calls these
   names; the stand-in has no USB below it, and no call of them is made (record 0023, section 9) */
RDCUCL_STATUS RdcuClDevInfo(RDCUCL_DEV *dev, RDCUCL_DEV_INFO *info)
{
    (void)dev;
    (void)info;
    return RDCUCL_E_PARAM;
}

RDCUCL_STATUS RdcuClDevControl(RDCUCL_DEV *dev, const UCHAR *setup, PVOID buffer, ULONG length, ULONG timeout_ms,
                               ULONG *bytes)
{
    (void)dev;
    (void)setup;
    (void)buffer;
    (void)length;
    (void)timeout_ms;
    (void)bytes;
    return RDCUCL_E_PARAM;
}

RDCUCL_STATUS RdcuClDevQuery(RDCUCL_DEV *dev, ULONG name, ULONG *value)
{
    (void)dev;
    (void)name;
    (void)value;
    return RDCUCL_E_PARAM;
}

RDCUCL_STATUS RdcuClPipeOpen(RDCUCL_DEV *dev, const UCHAR *endpoint, const RDCUCL_PIPE_CAPS *caps, RDCUCL_PIPE **pipe)
{
    (void)dev;
    (void)endpoint;
    (void)caps;
    (void)pipe;
    return RDCUCL_E_PARAM;
}

RDCUCL_STATUS RdcuClPipeClose(RDCUCL_PIPE *pipe)
{
    (void)pipe;
    return RDCUCL_E_PARAM;
}

RDCUCL_STATUS RdcuClPipeReset(RDCUCL_PIPE *pipe)
{
    (void)pipe;
    return RDCUCL_E_PARAM;
}

RDCUCL_STATUS RdcuClXferSubmit(RDCUCL_XFER *xfer)
{
    (void)xfer;
    return RDCUCL_E_PARAM;
}

/* ------------------------------------------------------------------ */
/* The NT upper side (record 0032, section 5)                         */
/* ------------------------------------------------------------------ */

static ULONG NtLock(void *Ctx)
{
    KIRQL old;

    (void)Ctx;
    KeAcquireSpinLock(&NtSpin, &old);
    return (ULONG)old;
}

static void NtUnlock(void *Ctx, ULONG Saved)
{
    (void)Ctx;
    KeReleaseSpinLock(&NtSpin, (KIRQL)Saved);
}

static ULONG NtRaise(void *Ctx)
{
    KIRQL old;

    (void)Ctx;
    KeRaiseIrql(DISPATCH_LEVEL, &old);
    return (ULONG)old;
}

static void NtLower(void *Ctx, ULONG Saved)
{
    (void)Ctx;
    KeLowerIrql((KIRQL)Saved);
}

/* KEYBOARD_INDICATOR_PARAMETERS' bits are the HID core's ULED_* bits: Scroll Lock 1, Num Lock 2,
   Caps Lock 4 (rdcuhcnp.h, rdcuhdin.h) */
static void NtSetLeds(void *Ctx, ULONG NtIndicators)
{
    (void)Ctx;
    RdcuHcSetLeds(&Hc, NtIndicators & (ULED_SCROLL | ULED_NUM | ULED_CAPS));
}

static void NtSetTypematic(void *Ctx, ULONG DelayMs, ULONG RateCps)
{
    (void)Ctx;
    RdcuHcSetTypematic(&Hc, DelayMs, RateCps);
}

static const RDCUNT_HOST NtHost = {
    NULL, NtLock, NtUnlock, NtRaise, NtLower, NtSetLeds, NtSetTypematic
};

/* One device the upper side serves: its keyboard's modifiers, whether it has a wheel */
typedef struct HcUpS {
    RDCUNT_KBD_STATE Kbd;
    UCHAR            Wheel;
} HC_UP;

/* Setup of other packages finds a precision touch pad or a touch screen by a value of its
   device's key. Called inside the device's start, at PASSIVE_LEVEL; a write that
   fails changes nothing, and the next start writes it again */
static void HcMarkTouch(RDCUHC_DEV *Dev, const RDCUHID_INFO *Took, ULONG NTook)
{
    HC_FDO *f = (HC_FDO *)RdcuHcSysOf(Dev);
    UNICODE_STRING name;
    ULONG which;
    ULONG mark;
    HANDLE key;

    /* one that is a keyboard on the same interface too gets 0, as a driver taking it over
       serves the pad or the screen alone; a 1 from an earlier start does not stay */
    which = RdcuHcMarkOf(Took, NTook, &mark);
    if (which == RDCUHC_MARK_NONE ||
        !NT_SUCCESS(IoOpenDeviceRegistryKey((PDEVICE_OBJECT)f->Hid.PhysicalDeviceObject,
                                            PLUGPLAY_REGKEY_DEVICE, KEY_SET_VALUE, &key))) {
        return;
    }
    RtlInitUnicodeString(&name, which == RDCUHC_MARK_PAD ? L"RdcUsbHidTouchPad" : L"RdcUsbHidTouchScreen");
    (void)ZwSetValueKey(key, &name, 0, REG_DWORD, &mark, sizeof(mark));
    ZwClose(key);
}

static void *UpArrive(void *Ctx, RDCUHC_DEV *Dev, const RDCUHID_INFO *Took, ULONG NTook)
{
    HC_UP *u = (HC_UP *)RdcuClMemAlloc(sizeof(HC_UP));
    KIRQL old;
    ULONG i;

    (void)Ctx;
    HcMarkTouch(Dev, Took, NTook);
    if (u == NULL) {
        RdcuClUtLog(RDCUCL_UT_ERR, "hidclass: no memory for a device's upper side; its events are not given\n");
        return NULL;
    }
    for (i = 0; i < NTook; i++) {
        if (Took[i].Kind != RDCUHID_KEYBOARD && (Took[i].Flags & RDCUHID_F_WHEEL) != 0) {
            u->Wheel = 1;
        }
    }
    if (u->Wheel) {
        /* the count and what the port says changed together, so that a leaving device never
           says no wheel after an arriving one has said one */
        KeAcquireSpinLock(&NtSpin, &old);
        NtWheels++;
        RdcuNtPointerWheel(&NtIn, 1);
        KeReleaseSpinLock(&NtSpin, old);
    }
    return u;
}

static void UpLeave(void *Ctx, void *Up)
{
    HC_UP *u = (HC_UP *)Up;
    KIRQL old;

    (void)Ctx;
    if (u->Wheel) {
        KeAcquireSpinLock(&NtSpin, &old);
        NtWheels--;
        RdcuNtPointerWheel(&NtIn, NtWheels > 0);
        KeReleaseSpinLock(&NtSpin, old);
    }
    RdcuClMemFree(u);
}

static void UpKeys(void *Ctx, void *Up, const USB_KEY_EVENT *Events, ULONG Count)
{
    (void)Ctx;
    RdcuNtKeys(&NtIn, &((HC_UP *)Up)->Kbd, Events, Count);
}

static void UpPointer(void *Ctx, void *Up, const USB_MOUSE_EVENT *Event)
{
    (void)Ctx;
    (void)Up;
    RdcuNtPointer(&NtIn, Event);
}

static const RDCUHC_UP NtUp = { UpArrive, UpLeave, UpKeys, UpPointer };

/* ------------------------------------------------------------------ */
/* The Windows 95 upper side (record 0035, section 2.8)               */
/* ------------------------------------------------------------------ */

static void W95SetLeds(void *Ctx, ULONG Leds)
{
    (void)Ctx;
    RdcuHcSetLeds(&Hc, Leds);
}

static void W95AskKeys(void *Ctx)
{
    (void)Ctx;
    (void)KeInsertQueueDpc(&KeyDpc95, NULL, NULL);
}

/* Ctx is the side: Rdcu95VAskMouse gives it to the System VM event */
static const RDCU95_VXD Vxd95 = {
    &In95, Rdcu95VLock, Rdcu95VUnlock, Rdcu95VInitState, Rdcu95VSysVm, Rdcu95VFocusVm, Rdcu95VVmStatus,
    Rdcu95VBiosShift, Rdcu95VForceKeys, W95SetLeds, W95AskKeys, Rdcu95VAskMouse, Rdcu95VMouseType,
    Rdcu95VMouseData, Rdcu95VPostRel, Rdcu95VPostAbs
};

/* Any context: the timer set, RDCU95_LED_MS from now, where it is not set already. A set timer is
   left as it is, so that keys arriving more often than the timer's period never push the lights'
   reading out; the timer's DPC clears the mark before it runs and sets the timer again through
   here. The mark is under the side's lock (the interrupt flag), so that no import is added */
static void W95Arm(void)
{
    LARGE_INTEGER due;
    ULONG f;
    int set;

    f = Rdcu95VLock(NULL);
    set = !Tm95Armed;
    Tm95Armed = 1;
    Rdcu95VUnlock(NULL, f);
    if (set) {
        due.QuadPart = -(LONGLONG)Int32x32To64(RDCU95_LED_MS, 10000);
        (void)KeSetTimer(&Tm95, due, &TmDpc95);
    }
}

/* The DPCs': a log line when the keys lost have grown */
static void W95Lost(void)
{
    ULONG n = Rdcu95KeysLost(&In95);

    if (n != Lost95) {
        Lost95 = n;
        RdcuClUtLog(RDCUCL_UT_INFO, "hidclass: %lu keys lost to a full queue so far\n", (unsigned long)n);
    }
}

static VOID W95KeyDpc(PKDPC Dpc, PVOID Context, PVOID A1, PVOID A2)
{
    (void)Dpc;
    (void)Context;
    (void)A1;
    (void)A2;
    if (Rdcu95KeyTurn(&In95)) {
        W95Arm();
    }
    W95Lost();
}

static VOID W95TmDpc(PKDPC Dpc, PVOID Context, PVOID A1, PVOID A2)
{
    ULONG f;
    int more;
    int kbd;

    (void)Dpc;
    (void)Context;
    (void)A1;
    (void)A2;
    f = Rdcu95VLock(NULL);
    Tm95Armed = 0;
    Rdcu95VUnlock(NULL, f);
    more = Rdcu95KeyTurn(&In95);
    kbd = Rdcu95LedTurn(&In95);
    W95Lost();
    if (more || kbd) {
        W95Arm();
    }
}

/* One device the side serves: a keyboard's keys given down, a pointer's buttons */
typedef struct Hc95UpS {
    RDCU95_KBD Kbd;
    RDCU95_PTR Ptr;
    UCHAR      IsKbd;
    UCHAR      IsPtr;
} HC95_UP;

static void *Up95Arrive(void *Ctx, RDCUHC_DEV *Dev, const RDCUHID_INFO *Took, ULONG NTook)
{
    HC95_UP *u = (HC95_UP *)RdcuClMemAlloc(sizeof(HC95_UP));
    ULONG buttons = 0;
    ULONG i;

    (void)Ctx;
    HcMarkTouch(Dev, Took, NTook);
    if (u == NULL) {
        RdcuClUtLog(RDCUCL_UT_ERR, "hidclass: no memory for a device's upper side; its events are not given\n");
        return NULL;
    }
    for (i = 0; i < NTook; i++) {
        if (Took[i].Kind == RDCUHID_KEYBOARD) {
            u->IsKbd = 1;
        } else {
            u->IsPtr = 1;
            if (Took[i].Buttons > buttons) {
                buttons = Took[i].Buttons;
            }
        }
    }
    if (u->IsKbd) {
        Rdcu95KbdArrive(&In95, &u->Kbd);
        W95Arm();
    }
    if (u->IsPtr) {
        Rdcu95PtrArrive(&In95, &u->Ptr, buttons);
    }
    return u;
}

static void Up95Leave(void *Ctx, void *Up)
{
    HC95_UP *u = (HC95_UP *)Up;

    (void)Ctx;
    if (u->IsKbd) {
        Rdcu95KbdLeave(&In95, &u->Kbd);
    }
    if (u->IsPtr) {
        Rdcu95PtrLeave(&In95, &u->Ptr);
    }
    RdcuClMemFree(u);
}

static void Up95Keys(void *Ctx, void *Up, const USB_KEY_EVENT *Events, ULONG Count)
{
    HC95_UP *u = (HC95_UP *)Up;

    (void)Ctx;
    if (u->IsKbd) {
        Rdcu95Keys(&In95, &u->Kbd, Events, Count);
    }
}

static void Up95Pointer(void *Ctx, void *Up, const USB_MOUSE_EVENT *Event)
{
    HC95_UP *u = (HC95_UP *)Up;

    (void)Ctx;
    if (u->IsPtr) {
        Rdcu95Pointer(&In95, &u->Ptr, Event);
    }
}

static const RDCUHC_UP Up95 = { Up95Arrive, Up95Leave, Up95Keys, Up95Pointer };

/* At the first registration, where the platform helper said VMM: the side where VMM is 4.00 or
   later, its pointer where VMOUSE answers (record 0035, section 2.7); NULL below 4.00 */
static const RDCUHC_UP *W95Setup(void)
{
    ULONG v = Rdcu95VmmVersion();
    ULONG on = Rdcu95Choose(v, v >= 0x0400 ? Rdcu95VmdAnswers() : 0);

    if (on == 0) {
        RdcuClUtLog(RDCUCL_UT_INFO, "hidclass: VMM %u.%02u: no upper side below 4.00; devices read, nothing given upward\n",
                    (unsigned)(v >> 8), (unsigned)(v & 0xFF));
        return NULL;
    }
    Rdcu95Init(&In95, &Vxd95, on);
    if (on & RDCU95_ON_POINTER) {
        /* WINWDM keeps its imported libraries locked until Windows exits.
           The hooks belong to that library, not to a removable minidriver. */
        int hooks = Rdcu95VInstallMiddle();
        if (hooks == RDCU95_HOOKS_NONE) {
            RdcuClUtLog(RDCUCL_UT_INFO, "hidclass: VMOUSE middle-button hooks unavailable\n");
        } else if (hooks == RDCU95_HOOKS_MIDDLE_ONLY) {
            RdcuClUtLog(RDCUCL_UT_INFO, "hidclass: VMOUSE mapper hook unavailable; middle hook passes through\n");
        }
    }
    KeInitializeDpc(&KeyDpc95, W95KeyDpc, NULL);
    KeInitializeDpc(&TmDpc95, W95TmDpc, NULL);
    KeInitializeTimer(&Tm95);
    if ((on & RDCU95_ON_POINTER) == 0) {
        RdcuClUtLog(RDCUCL_UT_INFO, "hidclass: VMOUSE does not answer; the pointers' events are not given\n");
    }
    return &Up95;
}

/* The version, from CurrentVersion (question 637): the Software hive is read until it can be,
   3.10 standing until then */
static void HcNtVersion(void)
{
    ULONG room[HC_KEY_ROOM / sizeof(ULONG)];
    KEY_VALUE_PARTIAL_INFORMATION *info = (KEY_VALUE_PARTIAL_INFORMATION *)room;
    HANDLE key;
    ULONG v = 0;

    if (NtVersionRead) {
        return;
    }
    if (HcOpenText(L"\\Registry\\Machine\\Software\\Microsoft\\Windows NT\\CurrentVersion", &key)) {
        if (HcQuery(key, L"CurrentVersion", info, sizeof(room)) && info->Type == REG_SZ) {
            v = RdcuHcNtVersion((const USHORT *)info->Data, info->DataLength);
        }
        ZwClose(key);
    }
    if (v != 0) {
        NtIn.OsVersion = v;
        NtVersionRead = 1;
        RdcuClUtLog(RDCUCL_UT_INFO, "hidclass: NT %u.%02u\n", (unsigned)(v >> 8), (unsigned)(v & 0xFF));
    }
}

/* At each turn of a device's work entry: the records the class drivers did not take offered
   again, a growth of the losses logged, the version read while it is not */
static void HcNtTurn(void)
{
    ULONG p, lost;

    for (p = 0; p < 2; p++) {
        if (NtDev[p] == NULL) {
            continue;
        }
        lost = RdcuNtRetry(&NtIn, p);
        if (lost != NtLost[p]) {
            NtLost[p] = lost;
            RdcuClUtLog(RDCUCL_UT_INFO, "hidclass: %s port: %u records lost to a full queue so far\n",
                        p == RDCUNT_PORT_KEYBOARD ? "keyboard" : "pointer", (unsigned)lost);
        }
    }
    HcNtVersion();
}

/* ConnectMultiplePorts of a class driver, read and logged when not 1 (question 608) */
static void HcNtMultiple(PCWSTR Path, const char *Name)
{
    HANDLE key;
    ULONG v = 0;
    int have = 0;

    if (HcOpenText(Path, &key)) {
        have = HcQueryNumber(key, L"ConnectMultiplePorts", &v);
        ZwClose(key);
    }
    if (!have || v != 1) {
        RdcuClUtLog(RDCUCL_UT_INFO, "hidclass: %s ConnectMultiplePorts is not 1: the port gets a class device of its own\n",
                    Name);
    }
}

static NTSTATUS HcPortDispatch(PDEVICE_OBJECT Dev, PIRP Irp)
{
    PIO_STACK_LOCATION s = IoGetCurrentIrpStackLocation(Irp);
    ULONG port = Dev == NtDev[RDCUNT_PORT_KEYBOARD] ? RDCUNT_PORT_KEYBOARD : RDCUNT_PORT_POINTER;
    ULONG info = 0;
    NTSTATUS st;

    switch (s->MajorFunction) {
    case IRP_MJ_CREATE:
    case IRP_MJ_CLEANUP:
    case IRP_MJ_CLOSE:
        st = STATUS_SUCCESS;
        break;
    case IRP_MJ_DEVICE_CONTROL:
        /* a regular request is taken from kernel mode alone, and none whose buffers are passed
           as they are (METHOD_NEITHER: the connect, the disconnect, the enable, the disable),
           so that no caller of user mode gives the port a class service callback to call */
        if (Irp->RequestorMode != KernelMode ||
            (s->Parameters.DeviceIoControl.IoControlCode & 3) == RDCUNT_METHOD_NEITHER) {
            st = STATUS_INVALID_DEVICE_REQUEST;
            break;
        }
        /* fall through */
    case IRP_MJ_INTERNAL_DEVICE_CONTROL:
        st = (NTSTATUS)RdcuNtRequest(&NtIn, port, s->Parameters.DeviceIoControl.IoControlCode,
                                     s->Parameters.DeviceIoControl.Type3InputBuffer, Irp->AssociatedIrp.SystemBuffer,
                                     s->Parameters.DeviceIoControl.InputBufferLength,
                                     s->Parameters.DeviceIoControl.OutputBufferLength, &info);
        break;
    default:
        st = STATUS_INVALID_DEVICE_REQUEST;
        break;
    }
    Irp->IoStatus.Information = info;
    return HcRefuse(Irp, st);
}

static NTSTATUS HcDispatch(PDEVICE_OBJECT Dev, PIRP Irp);
static int HcTakeDriver(PDRIVER_OBJECT Driver);

/* The two port devices on the driver object of the first registration taken (question 606;
   record 0023, section 13), the first free name of eight each, written into DEVICEMAP with that
   minidriver's registry path; the object's entries taken first */
static void HcNtPorts(PDRIVER_OBJECT Driver, PUNICODE_STRING Path)
{
    static const PCWSTR base[2] = { L"\\Device\\KeyboardPort", L"\\Device\\PointerPort" };
    static const PCWSTR map[2] = { L"KEYBOARDPORT", L"POINTERPORT" };
    WCHAR name[32];
    WCHAR *data = NULL;
    UNICODE_STRING u;
    PDEVICE_OBJECT d;
    NTSTATUS st;
    ULONG p, n, i;

    if (Path != NULL && Path->Buffer != NULL) {
        data = (WCHAR *)RdcuClMemAlloc(Path->Length + sizeof(WCHAR));
        if (data != NULL) {
            for (i = 0; i < Path->Length / sizeof(WCHAR); i++) {
                data[i] = Path->Buffer[i];
            }
        }
    }
    for (p = 0; p < 2; p++) {
        st = STATUS_OBJECT_NAME_COLLISION;
        d = NULL;
        for (n = 0; n < 8 && st == STATUS_OBJECT_NAME_COLLISION; n++) {
            for (i = 0; base[p][i] != 0 && i < 29; i++) {
                name[i] = base[p][i];
            }
            name[i++] = (WCHAR)(L'0' + n);
            name[i] = 0;
            RtlInitUnicodeString(&u, name);
            st = IoCreateDevice(Driver, sizeof(ULONG), &u, FILE_DEVICE_8042_PORT, 0, FALSE, &d);
        }
        if (!NT_SUCCESS(st)) {
            RdcuClUtLog(RDCUCL_UT_ERR, "hidclass: the %s port device not made (%08lx)\n", p == 0 ? "keyboard" : "pointer",
                        (unsigned long)st);
            continue;
        }
        /* known as a port, and the object's entries taken, before it is ready to be opened; the
           entries taken only once a device holds the object for the session */
        NtDev[p] = d;
        if (!HcTakeDriver(Driver)) {
            NtDev[p] = NULL;
            IoDeleteDevice(d);
            continue;
        }
        d->Flags |= DO_BUFFERED_IO;
        d->Flags &= ~DO_DEVICE_INITIALIZING;
        if (data != NULL) {
            (void)RtlWriteRegistryValue(RTL_REGISTRY_DEVICEMAP, map[p], name, REG_SZ, data, Path->Length + sizeof(WCHAR));
        }
    }
    RdcuClMemFree(data);
}

/* The entries of Driver taken, once (record 0023, section 13): every request of the object
   reaches HcDispatch, the minidriver's own entries kept for its own devices. After a device of
   the stand-in's own is made on it, which holds the object for the session, and before that
   device is ready to be opened, so that no request of it reaches the minidriver. 0 where
   another object was taken */
static int HcTakeDriver(PDRIVER_OBJECT Driver)
{
    const void *entries[RDCUHC_MJ_COUNT];
    ULONG m;

    if (HcTakenDrv != NULL) {
        return HcTakenDrv == Driver;    /* one object: the first registration taken's */
    }
    for (m = 0; m < RDCUHC_MJ_COUNT; m++) {
        entries[m] = (const void *)Driver->MajorFunction[m];
    }
    RdcuHcTake(entries, HcTakenPrev, (const void *)HcDispatch);
    HcTakenDrv = Driver;
    for (m = 0; m < RDCUHC_MJ_COUNT; m++) {
        Driver->MajorFunction[m] = (PDRIVER_DISPATCH)entries[m];
    }
    return 1;
}

/* The entry the minidriver set on the taken object for Major, NULL where there is none */
static PDRIVER_DISPATCH HcPrevOf(PDRIVER_OBJECT Driver, UCHAR Major)
{
    if (Driver == NULL || Driver != HcTakenDrv || Major >= RDCUHC_MJ_COUNT) {
        return NULL;
    }
    return (PDRIVER_DISPATCH)HcTakenPrev[Major];
}

/* The status device's requests: an open and a close of any caller, the one control code,
   buffered; nothing written but the caller's output */
static NTSTATUS HcStDispatch(PIRP Irp)
{
    PIO_STACK_LOCATION s = IoGetCurrentIrpStackLocation(Irp);
    ULONG info = 0;
    NTSTATUS st;

    switch (s->MajorFunction) {
    case IRP_MJ_CREATE:
    case IRP_MJ_CLEANUP:
    case IRP_MJ_CLOSE:
        st = STATUS_SUCCESS;
        break;
    case IRP_MJ_DEVICE_CONTROL:
        st = (NTSTATUS)RdcuHcStAnswer(&St, s->Parameters.DeviceIoControl.IoControlCode,
                                      Irp->AssociatedIrp.SystemBuffer,
                                      s->Parameters.DeviceIoControl.OutputBufferLength, &info);
        break;
    default:
        st = STATUS_INVALID_DEVICE_REQUEST;
        break;
    }
    Irp->IoStatus.Information = info;
    return HcRefuse(Irp, st);
}

/* The status device on Driver, the driver object of a registration taken, with its link; its
   requests reach the stand-in by the object's entries, all taken, the minidriver's own kept for
   its devices.
   Kept for the session: the loaders keep the image, and the minidriver's unload is not served
   (section 10). Tried once, at the first registration taken; 1 where made with its link */
static int HcStDevice(PDRIVER_OBJECT Driver)
{
    UNICODE_STRING name, link;
    PDEVICE_OBJECT d = NULL;
    NTSTATUS st;

    RtlInitUnicodeString(&name, RDCUHC_ST_DEVICE);
    RtlInitUnicodeString(&link, RDCUHC_ST_LINK);
    st = IoCreateDevice(Driver, 0, &name, FILE_DEVICE_UNKNOWN, 0, FALSE, &d);
    if (!NT_SUCCESS(st)) {
        RdcuClUtLog(RDCUCL_UT_ERR, "hidclass: the status device not made (%08lx)\n", (unsigned long)st);
        return 0;
    }
    /* known as the status device, and the object's entries taken, before it is ready to be
       opened, and kept so: a device ready is never deleted, so that no request of it, by its own
       name, ever reaches another entry, and the object it holds stays for the session. The
       entries are taken only once a device holds the object */
    StDev = d;
    if (!HcTakeDriver(Driver)) {
        StDev = NULL;
        IoDeleteDevice(d);              /* never ready: nothing can have opened it */
        return 0;
    }
    d->Flags |= DO_BUFFERED_IO;
    d->Flags &= ~DO_DEVICE_INITIALIZING;
    st = IoCreateSymbolicLink(&link, &name);
    if (!NT_SUCCESS(st)) {
        RdcuClUtLog(RDCUCL_UT_ERR, "hidclass: the status device's link not made (%08lx)\n", (unsigned long)st);
        return 0;
    }
    return 1;
}

/* ------------------------------------------------------------------ */
/* The entries put in a minidriver's driver object                    */
/* ------------------------------------------------------------------ */

static NTSTATUS HcPnp(HC_FDO *F, PIRP Irp)
{
    PIO_STACK_LOCATION s = IoGetCurrentIrpStackLocation(Irp);
    const void *entry = RdcuHcEntry(F->Mini, RDCUHC_EN_PNP);
    PDEVICE_OBJECT self = F->Self, next = F->Next;
    NTSTATUS st;

    switch (RdcuHcPnpAction(s->MinorFunction, F->Stopped)) {
    case RDCUHC_PA_START:
        F->Pnp = Irp;
        st = RdcuHcStart(F->Dev);
        F->Pnp = NULL;
        if (NT_SUCCESS(st)) {
            F->Stopped = 0;
        }
        return HcComplete(Irp, st);
    case RDCUHC_PA_STOP:
        F->Pnp = Irp;
        RdcuHcStop(F->Dev);
        F->Pnp = NULL;
        F->Stopped = 1;
        return HcComplete(Irp, Irp->IoStatus.Status);
    case RDCUHC_PA_REMOVE:
        F->Pnp = Irp;
        RdcuHcRemove(F->Dev);
        F->Dev = NULL;
        F->Pnp = NULL;
        st = HcComplete(Irp, Irp->IoStatus.Status);
        HcFdoList(F, 0);
        IoDetachDevice(next);
        IoDeleteDevice(self);
        return st;
    default:
        if (entry == NULL) {
            st = Irp->IoStatus.Status;
            return HcComplete(Irp, st);
        }
        IoCopyCurrentIrpStackLocationToNext(Irp);
        return HcCallMini(self, entry, Irp);
    }
}

static NTSTATUS HcDispatch(PDEVICE_OBJECT Dev, PIRP Irp)
{
    PIO_STACK_LOCATION s = IoGetCurrentIrpStackLocation(Irp);
    HC_FDO *f = NULL;
    RDCUHC_MINI *mini;
    const void *entry = NULL;
    ULONG kind;

    if (Dev == NtDev[0] || Dev == NtDev[1]) {
        kind = RDCUHC_DV_PORT;
    } else if (Dev == StDev && StDev != NULL) {
        kind = RDCUHC_DV_STATUS;
    } else {
        f = HcFdoOf(Dev);
        kind = f != NULL ? RDCUHC_DV_FDO : RDCUHC_DV_OWN;
    }
    switch (RdcuHcRoute(kind, s->MajorFunction)) {
    case RDCUHC_RT_PORT:
        return HcPortDispatch(Dev, Irp);
    case RDCUHC_RT_STATUS:
        return HcStDispatch(Irp);
    case RDCUHC_RT_FDO_PNP:
        return HcPnp(f, Irp);
    case RDCUHC_RT_FDO_POWER:
        /* passed: the stand-in asks no power change of its own (record 0023, section 2.7) */
        entry = RdcuHcEntry(f->Mini, RDCUHC_EN_POWER);
        if (entry == NULL) {
            PoStartNextPowerIrp(Irp);
            return HcComplete(Irp, Irp->IoStatus.Status);
        }
        IoCopyCurrentIrpStackLocationToNext(Irp);
        return HcCallMini(f->Self, entry, Irp);
    case RDCUHC_RT_MINI:
        /* a device of the minidriver's own: its own entry, as it set it */
        mini = RdcuHcMiniOf(&Hc, Dev->DriverObject);
        if (mini != NULL) {
            entry = RdcuHcEntry(mini, s->MajorFunction == IRP_MJ_PNP ? RDCUHC_EN_PNP
                                      : s->MajorFunction == IRP_MJ_POWER ? RDCUHC_EN_POWER : RDCUHC_EN_IOCTL);
        }
        break;
    case RDCUHC_RT_PREV:
        /* an entry the stand-in took from the object: the minidriver's own, for its device */
        entry = (const void *)HcPrevOf(Dev->DriverObject, s->MajorFunction);
        break;
    default:
        break;
    }
    if (entry == NULL) {
        return HcRefuse(Irp, STATUS_INVALID_DEVICE_REQUEST);
    }
    return ((PDRIVER_DISPATCH)entry)(Dev, Irp);
}

/* The stand-in's AddDevice: the function device, its extension HID_DEVICE_EXTENSION first and
   the minidriver's area behind the stand-in's, attached; then the part's add, which runs the
   minidriver's AddDevice */
static NTSTATUS HcAddDevice(PDRIVER_OBJECT Driver, PDEVICE_OBJECT Pdo)
{
    RDCUHC_MINI *mini = RdcuHcMiniOf(&Hc, Driver);
    PDEVICE_OBJECT fdo = NULL, next;
    HC_FDO *f;
    NTSTATUS st;

    if (mini == NULL) {
        return STATUS_NO_SUCH_DEVICE;
    }
    st = IoCreateDevice(Driver, HC_HEAD + mini->ExtSize, NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &fdo);
    if (!NT_SUCCESS(st)) {
        return st;
    }
    f = (HC_FDO *)fdo->DeviceExtension;
    HcZero(f, HC_HEAD + mini->ExtSize);
    next = IoAttachDeviceToDeviceStack(fdo, Pdo);
    if (next == NULL) {
        IoDeleteDevice(fdo);
        return STATUS_NO_SUCH_DEVICE;
    }
    /* one location more than the stack below and the minidriver use: the stand-in's own */
    fdo->StackSize = (CCHAR)(next->StackSize + 2);
    fdo->Flags |= (next->Flags & DO_POWER_PAGABLE);
    f->Hid.PhysicalDeviceObject = Pdo;
    f->Hid.NextDeviceObject = next;
    f->Hid.MiniDeviceExtension = (UCHAR *)f + HC_HEAD;
    f->Self = fdo;
    f->Next = next;
    f->Mini = mini;
    KeInitializeSpinLock(&f->RunLock);
    KeInitializeSpinLock(&f->InstLock);
    KeInitializeTimer(&f->WkTimer);
    KeInitializeDpc(&f->WkDpc, HcWkDpc, f);
    ExInitializeWorkItem(&f->WkItem, HcWorkItem, f);
    KeInitializeTimer(&f->TmTimer);
    KeInitializeDpc(&f->TmDpc, HcTmDpc, f);
    KeInitializeEvent(&f->Idle, NotificationEvent, FALSE);
    KeInitializeEvent(&f->Ev[0], SynchronizationEvent, FALSE);
    KeInitializeEvent(&f->Ev[1], SynchronizationEvent, FALSE);
    HcFdoList(f, 1);
    st = RdcuHcAdd(mini, f, &f->Dev);
    if (!NT_SUCCESS(st)) {
        HcFdoList(f, 0);
        IoDetachDevice(next);
        IoDeleteDevice(fdo);
        return st;
    }
    fdo->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

/* ------------------------------------------------------------------ */
/* The registration, the image's one export                           */
/* ------------------------------------------------------------------ */

/* At the first registration (each a minidriver's DriverEntry, at PASSIVE_LEVEL; the loaders run
   them one at a time): the platform from that minidriver's registry path, RdcUsbHidPollMs from
   its key, the upper side; the status record filled, shown at the first registration taken */
static void HcSetup(PUNICODE_STRING Path)
{
    const RDCUHC_UP *up = NULL;
    HANDLE key;
    ULONG poll = 0, flags = 0;

    KeInitializeSpinLock(&HcSpin);
    KeInitializeSpinLock(&NtSpin);
    KeInitializeSpinLock(&HcFdoSpin);
    RdcuPlatInit(Path != NULL ? Path->Buffer : NULL, Path != NULL ? Path->Length : 0);
    if (HcOpenPath(Path, &key)) {
        flags |= RDCUHC_STF_KEY;
        if (HcQueryNumber(key, L"RdcUsbHidPollMs", &poll)) {
            flags |= RDCUHC_STF_READ;
        } else {
            poll = 0;
        }
        ZwClose(key);
    }
    if (RdcuPlatIsNt()) {
        RdcuNtInit(&NtIn, &NtHost, 0x030A);
        NtOn = 1;
        HcNtVersion();
        HcNtMultiple(L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Kbdclass\\Parameters", "kbdclass");
        HcNtMultiple(L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Mouclass\\Parameters", "mouclass");
        up = &NtUp;
    } else if (RdcuPlatIsVmm()) {
        up = W95Setup();
    } else {
        RdcuClUtLog(RDCUCL_UT_INFO, "hidclass: no upper side on this system (platform %08lx): devices read, nothing given upward\n",
                    (unsigned long)RdcuPlatFacts());
    }
    RdcuHcInit(&Hc, &HcSys, NULL, up, NULL, poll);
    (void)RdcuHcStSet(&St, Path != NULL ? (const USHORT *)Path->Buffer : NULL, Path != NULL ? Path->Length : 0,
                      flags, poll, Hc.PollMs);
    HcReady = 1;
}

NTSTATUS HidRegisterMinidriver(RDCUHC_HIDREG *Reg)
{
    PDRIVER_OBJECT drv;
    const void *entries[RDCUHC_ENTRIES];
    RDCUHC_MINI *mini;
    LONG st;
    int making;

    /* refused as the part refuses them (record 0023, section 9), before anything is read */
    if (Reg == NULL) {
        return STATUS_INVALID_PARAMETER;
    }
    if (Reg->Revision != RDCUHC_REVISION) {
        return STATUS_REVISION_MISMATCH;
    }
    if (Reg->DriverObject == NULL) {
        return STATUS_INVALID_PARAMETER;
    }
    drv = (PDRIVER_OBJECT)Reg->DriverObject;
    making = !HcReady;
    if (making) {
        HcSetup((PUNICODE_STRING)Reg->RegistryPath);
    }
    entries[RDCUHC_EN_IOCTL] = (const void *)drv->MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL];
    entries[RDCUHC_EN_PNP] = (const void *)drv->MajorFunction[IRP_MJ_PNP];
    entries[RDCUHC_EN_POWER] = (const void *)drv->MajorFunction[IRP_MJ_POWER];
    entries[RDCUHC_EN_ADD] = (const void *)drv->DriverExtension->AddDevice;
    st = RdcuHcRegister(&Hc, Reg->Revision, drv, entries, Reg->DeviceExtensionSize, Reg->DevicesArePolled, &mini);
    if (!RDCUHC_OK(st)) {
        return st;
    }
    drv->MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] = HcDispatch;
    drv->MajorFunction[IRP_MJ_PNP] = HcDispatch;
    drv->MajorFunction[IRP_MJ_POWER] = HcDispatch;
    drv->DriverExtension->AddDevice = HcAddDevice;
    /* the stand-in's own devices on a registration taken, whose driver object stays: the one
       that made the stand-in may be refused after it, and its driver object then goes (record
       0023, section 13) */
    if (NtOn && !NtPortsMade) {
        NtPortsMade = 1;
        HcNtPorts(drv, (PUNICODE_STRING)Reg->RegistryPath);
    }
    if (RdcuHcStAfter(&St, making, 1)) {
        (void)HcStDevice(drv);
    }
    return STATUS_SUCCESS;
}

/* WINWDM maps the library for the session without calling DriverEntry (R3).
   If opened as a driver, this image has no unload callback or devices. */
NTSTATUS DriverEntry(PDRIVER_OBJECT Driver, PUNICODE_STRING Path)
{
    (void)Path;
    Driver->DriverUnload = NULL;
    return STATUS_SUCCESS;
}
