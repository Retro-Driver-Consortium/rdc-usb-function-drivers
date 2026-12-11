/*
 * rdcuhdmw.c - this project's HID minidriver, rdcuhdu.sys (design record
 * 0036, section 2.4; record 0023, step 4): the image's DriverEntry, which
 * registers with the HID class, its dispatch on the function device the
 * class makes, and the HID core's USB half for a minidriver
 * (RdcuHidPassClass, rdcuhdco.c) bound over the URB adapter by the WDM host
 * (src/adapt/rdcuclwh.h). A WDM 1.0 file: it imports only what Windows 98
 * first edition and Second Edition both export, and only what both of
 * rdc-winwdm's loaders give, for Windows 95 and NT 3.1 to 4.0, where the
 * HID class is this project's stand-in (src/basic/standin/hidclass).
 *
 * No device-kind logic: the reports are passed up whole by the core and
 * read by the stand-in's report half; which interface the core is given is
 * its class table's match, made by the WDM host (RDCUCL_WH_IF_MATCH).
 *
 * Who owns what (record 0036, section 2.4): the device's spin lock guards
 * the open flag, the read requests held and the count of calls into the
 * core in flight. A call into the core from a dispatch routine is admitted
 * only while the device is open, and counted until the routine has made its
 * last use of the instance and of what the call gave it. A read request is
 * held in the device's queue with a cancel routine until a report, a cancel
 * or the rundown takes it, whichever clears its cancel routine first. A
 * written or feature report's request is the core's from its queuing to its
 * Done. The rundown (stop, surprise removal, removal): the device closed,
 * the counted calls waited for, the WDM host stopped (the core detached:
 * no report and no Done after it), the read requests held ended, the
 * cancels under way waited for, the host freed.
 *
 * Written new here; the minidriver interface is the kit's hidport.h and
 * hidclass.h, as headers of the interface, and rdcupdmd.c's use of them.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <wdm.h>
#include <hidclass.h>
#include "rdcuclwh.h"
#include "rdcuplat.h"
#define RDCUHID_CONTRACT_ONLY
#include "rdcuhdin.h"
#include "rdcuclut.h"

/*
 * The minidriver's interface, declared as rdcupdmd.h declares it, from the
 * kit's hidport.h (WDK 7.1 inc/ddk/hidport.h: the registration 39-74, the
 * device extension 81-116, the attributes 118-133, the requests 192-200),
 * since the Windows 2000 DDK ships no hidport.h. HID_REVISION, HID_CTL_CODE,
 * the feature requests and HID_XFER_PACKET are the kit's hidclass.h's.
 */
#ifndef __HIDPORT_H__
typedef struct _HID_MINIDRIVER_REGISTRATION {
    ULONG Revision;
    PDRIVER_OBJECT DriverObject;
    PUNICODE_STRING RegistryPath;
    ULONG DeviceExtensionSize;
    BOOLEAN DevicesArePolled;
    UCHAR Reserved[3];
} HID_MINIDRIVER_REGISTRATION, *PHID_MINIDRIVER_REGISTRATION;

typedef struct _HID_DEVICE_EXTENSION {
    PDEVICE_OBJECT PhysicalDeviceObject;
    PDEVICE_OBJECT NextDeviceObject;
    PVOID MiniDeviceExtension;
} HID_DEVICE_EXTENSION, *PHID_DEVICE_EXTENSION;

typedef struct _HID_DEVICE_ATTRIBUTES {
    ULONG Size;
    USHORT VendorID;
    USHORT ProductID;
    USHORT VersionNumber;
    USHORT Reserved[11];
} HID_DEVICE_ATTRIBUTES, *PHID_DEVICE_ATTRIBUTES;

NTSTATUS HidRegisterMinidriver(PHID_MINIDRIVER_REGISTRATION MinidriverRegistration);

#define IOCTL_HID_GET_DEVICE_DESCRIPTOR             HID_CTL_CODE(0)
#define IOCTL_HID_GET_REPORT_DESCRIPTOR             HID_CTL_CODE(1)
#define IOCTL_HID_READ_REPORT                       HID_CTL_CODE(2)
#define IOCTL_HID_WRITE_REPORT                      HID_CTL_CODE(3)
#define IOCTL_HID_ACTIVATE_DEVICE                   HID_CTL_CODE(7)
#define IOCTL_HID_DEACTIVATE_DEVICE                 HID_CTL_CODE(8)
#define IOCTL_HID_GET_DEVICE_ATTRIBUTES             HID_CTL_CODE(9)
#endif

#define HM_TAG          0x6D646852UL    /* 'Rhdm' */
#define HM_HIDDESC_MIN  9UL             /* a HID descriptor naming one class descriptor (HID 1.11, 6.2.1) */

typedef struct HmDev {
    PDEVICE_OBJECT  Fdo;                /* the class's function device */
    PDEVICE_OBJECT  Lower;              /* the device below it, which the WDM host binds */
    KSPIN_LOCK      Lock;
    BOOLEAN         Open;               /* the core bound and admitting calls */
    BOOLEAN         Draining;           /* the rundown waits for the cancels under way */
    UCHAR           Reserved[2];
    RDCUCL_HOST    *Host;               /* while the core is bound */
    RDCUCL_INST    *Inst;
    LONG            Calls;              /* calls into the core in flight, under Lock */
    KEVENT          NoCalls;            /* notification: closed, and Calls reached 0 */
    KEVENT          ReadsGone;          /* notification: draining, and the last read request left */
    LIST_ENTRY      Reads;              /* the read requests held, oldest first */
} HM_DEV;

typedef struct HmReq {
    RDCUHID_PASS_REQ    R;              /* first: the core gives it back to HmReqDone */
    PIRP                Irp;
} HM_REQ;

#define HM_OF(fdo) ((HM_DEV *)((PHID_DEVICE_EXTENSION)(fdo)->DeviceExtension)->MiniDeviceExtension)

static NTSTATUS HmComplete(PIRP Irp, NTSTATUS s, ULONG Info)
{
    Irp->IoStatus.Status = s;
    Irp->IoStatus.Information = Info;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return s;
}

/* A core status as the class is told it (record 0036, section 2.4): a stall
   is a report the device does not have, which the stand-in takes as no
   lights or no mode */
static NTSTATUS HmStatus(RDCUCL_STATUS s)
{
    switch (s) {
    case RDCUCL_OK:
        return STATUS_SUCCESS;
    case RDCUCL_E_CANCELLED:
        return STATUS_CANCELLED;
    case RDCUCL_E_REFUSED:
    case RDCUCL_E_GONE:
        return STATUS_DEVICE_NOT_CONNECTED;
    case RDCUCL_E_STALL:
        return STATUS_NOT_SUPPORTED;
    case RDCUCL_E_NOMEM:
        return STATUS_INSUFFICIENT_RESOURCES;
    default:
        return STATUS_UNSUCCESSFUL;
    }
}

/* ------------------------------------------------------------------ */
/* The HID core's host calls (rdcuhdin.h)                             */
/* ------------------------------------------------------------------ */

/* The core's image holds its other half too, which gives its events to its
   host by these names; an instance of RdcuHidPassClass gives none (record
   0036, section 2.1), so no event is made here, and no interface is taken
   as a touchpad. */
void RdcuHidKeys(RDCUCL_HOST *Host, const USB_KEY_EVENT *Events, ULONG Count)
{
    (void)Host;
    (void)Events;
    (void)Count;
}

void RdcuHidPointer(RDCUCL_HOST *Host, const USB_MOUSE_EVENT *Event)
{
    (void)Host;
    (void)Event;
}

BOOLEAN RdcuHidPadAllowed(RDCUCL_HOST *Host)
{
    (void)Host;
    return FALSE;
}

void RdcuHidRepeatBegins(RDCUCL_HOST *Host)
{
    (void)Host;
}

BOOLEAN RdcuHidRepeatAllowed(RDCUCL_HOST *Host)
{
    (void)Host;
    return TRUE;
}

/* ------------------------------------------------------------------ */
/* The calls into the core: admitted while open, counted              */
/* ------------------------------------------------------------------ */

/* The instance, the call counted; NULL when the device is not open. Any
   context up to DISPATCH_LEVEL. */
static RDCUCL_INST *HmEnter(HM_DEV *d)
{
    RDCUCL_INST *inst = NULL;
    KIRQL irql;

    KeAcquireSpinLock(&d->Lock, &irql);
    if (d->Open) {
        d->Calls++;
        inst = d->Inst;
    }
    KeReleaseSpinLock(&d->Lock, irql);
    return inst;
}

/* The count let go, after the caller's last use of the instance and of what
   it gave; the rundown woken by the last. */
static void HmLeave(HM_DEV *d)
{
    BOOLEAN last;
    KIRQL irql;

    KeAcquireSpinLock(&d->Lock, &irql);
    last = (BOOLEAN)(--d->Calls == 0 && !d->Open);
    KeReleaseSpinLock(&d->Lock, irql);
    if (last) {
        (void)KeSetEvent(&d->NoCalls, IO_NO_INCREMENT, FALSE);
    }
}

/* ------------------------------------------------------------------ */
/* Reads                                                              */
/* ------------------------------------------------------------------ */

static VOID HmCancelRead(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    HM_DEV *d = HM_OF(Fdo);
    BOOLEAN last;
    KIRQL irql;

    IoReleaseCancelSpinLock(Irp->CancelIrql);
    KeAcquireSpinLock(&d->Lock, &irql);
    RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
    InitializeListHead(&Irp->Tail.Overlay.ListEntry);
    last = (BOOLEAN)(d->Draining && IsListEmpty(&d->Reads));
    KeReleaseSpinLock(&d->Lock, irql);
    (void)HmComplete(Irp, STATUS_CANCELLED, 0);
    /* the last touch of the device: the rundown may go on from here */
    if (last) {
        (void)KeSetEvent(&d->ReadsGone, IO_NO_INCREMENT, FALSE);
    }
}

/* The oldest read request held whose cancel routine is cleared here, taken
   out of the queue; NULL when there is none. One whose cancel has begun is
   left to its cancel routine. The lock held. */
static PIRP HmTakeRead(HM_DEV *d)
{
    PLIST_ENTRY e;
    PIRP irp;

    for (e = d->Reads.Flink; e != &d->Reads; e = e->Flink) {
        irp = CONTAINING_RECORD(e, IRP, Tail.Overlay.ListEntry);
        if (IoSetCancelRoutine(irp, NULL) != NULL) {
            RemoveEntryList(e);
            InitializeListHead(e);
            return irp;
        }
    }
    return NULL;
}

/* The core's read given its report (rdcuhdin.h, RDCUHID_PASS_DONE): from a
   transfer's completion, or inside RdcuHidPassRead; the core's lock not
   held. The oldest request held completed with it, cut at its room; the
   next read asked while the device is open and a request is still held.
   A report with no request to take it is dropped. */
static void HmReport(void *Ctx, const UCHAR *Data, ULONG Len)
{
    HM_DEV *d = (HM_DEV *)Ctx;
    RDCUCL_INST *inst = NULL;
    PIRP irp;
    ULONG room, n = 0;
    KIRQL irql;

    KeAcquireSpinLock(&d->Lock, &irql);
    irp = HmTakeRead(d);
    if (d->Open && !IsListEmpty(&d->Reads)) {
        d->Calls++;
        inst = d->Inst;
    }
    KeReleaseSpinLock(&d->Lock, irql);
    if (irp != NULL) {
        room = IoGetCurrentIrpStackLocation(irp)->Parameters.DeviceIoControl.OutputBufferLength;
        n = Len < room ? Len : room;
        RdcuClUtCopy(irp->UserBuffer, Data, n);
        (void)HmComplete(irp, STATUS_SUCCESS, n);
    }
    if (inst != NULL) {
        (void)RdcuHidPassRead(inst, HmReport, d);
        HmLeave(d);
    }
}

/* IOCTL_HID_READ_REPORT: held, and the core asked for a read; a read asked
   already (RDCUCL_E_BUSY) gives the oldest request held. */
static NTSTATUS HmRead(HM_DEV *d, PIRP Irp)
{
    RDCUCL_INST *inst;
    KIRQL irql;

    KeAcquireSpinLock(&d->Lock, &irql);
    if (!d->Open) {
        KeReleaseSpinLock(&d->Lock, irql);
        return HmComplete(Irp, STATUS_DEVICE_NOT_CONNECTED, 0);
    }
    (void)IoSetCancelRoutine(Irp, HmCancelRead);
    if (Irp->Cancel && IoSetCancelRoutine(Irp, NULL) != NULL) {
        KeReleaseSpinLock(&d->Lock, irql);
        return HmComplete(Irp, STATUS_CANCELLED, 0);
    }
    IoMarkIrpPending(Irp);
    InsertTailList(&d->Reads, &Irp->Tail.Overlay.ListEntry);
    d->Calls++;
    inst = d->Inst;
    KeReleaseSpinLock(&d->Lock, irql);
    (void)RdcuHidPassRead(inst, HmReport, d);
    HmLeave(d);
    return STATUS_PENDING;
}

/* ------------------------------------------------------------------ */
/* Written and feature reports                                        */
/* ------------------------------------------------------------------ */

/* The core's Done (rdcuhdin.h): on its executor, or at its detach; the
   request completed once and its record given back. */
static void HmReqDone(RDCUHID_PASS_REQ *R)
{
    HM_REQ *q = (HM_REQ *)R;
    PIRP irp = q->Irp;
    NTSTATUS s = HmStatus(R->Status);
    ULONG info = 0;

    if (R->Status == RDCUCL_OK) {
        info = R->Kind == RDCUHID_PR_FEATURE_GET ? R->Got : R->Len;
    }
    /* the record given back before the request ends, nothing of it read after */
    ExFreePool(q);
    (void)HmComplete(irp, s, info);
}

/* IOCTL_HID_WRITE_REPORT, IOCTL_HID_GET_FEATURE, IOCTL_HID_SET_FEATURE: a
   HID_XFER_PACKET at Irp->UserBuffer, its buffer the report as the
   device's data stage carries it (record 0036, section 1), given to the
   core as a request. */
static NTSTATUS HmXfer(HM_DEV *d, PIRP Irp, ULONG Kind)
{
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(Irp);
    PHID_XFER_PACKET p = (PHID_XFER_PACKET)Irp->UserBuffer;
    ULONG have = Kind == RDCUHID_PR_FEATURE_GET ? sl->Parameters.DeviceIoControl.OutputBufferLength :
                 sl->Parameters.DeviceIoControl.InputBufferLength;
    RDCUCL_INST *inst;
    RDCUCL_STATUS r;
    HM_REQ *q;

    if (p == NULL || have < sizeof(HID_XFER_PACKET) || (p->reportBuffer == NULL && p->reportBufferLen != 0)) {
        return HmComplete(Irp, STATUS_INVALID_PARAMETER, 0);
    }
    q = (HM_REQ *)ExAllocatePoolWithTag(NonPagedPool, sizeof(HM_REQ), HM_TAG);
    if (q == NULL) {
        return HmComplete(Irp, STATUS_INSUFFICIENT_RESOURCES, 0);
    }
    RdcuClUtSet(q, 0, sizeof(HM_REQ));
    q->R.Kind = Kind;
    q->R.Id = p->reportId;
    q->R.Data = p->reportBuffer;
    q->R.Len = p->reportBufferLen;
    q->R.Done = HmReqDone;
    q->Irp = Irp;
    inst = HmEnter(d);
    if (inst == NULL) {
        ExFreePool(q);
        return HmComplete(Irp, STATUS_DEVICE_NOT_CONNECTED, 0);
    }
    /* pending before it is queued: its Done may run on the executor before
       the call returns */
    IoMarkIrpPending(Irp);
    r = RdcuHidPassRequest(inst, &q->R);
    HmLeave(d);
    if (r != RDCUCL_OK) {
        ExFreePool(q);
        (void)HmComplete(Irp, HmStatus(r), 0);
    }
    return STATUS_PENDING;
}

/* ------------------------------------------------------------------ */
/* The descriptors and the attributes                                 */
/* ------------------------------------------------------------------ */

/* From the instance's copies (RdcuHidPassDescs), the count held until they
   are copied. */
static NTSTATUS HmDesc(HM_DEV *d, PIRP Irp, ULONG Code)
{
    ULONG room = IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.OutputBufferLength;
    RDCUHID_PASS_DESCS ds;
    PHID_DEVICE_ATTRIBUTES a;
    RDCUCL_INST *inst;
    NTSTATUS s = STATUS_SUCCESS;
    ULONG n = 0;

    inst = HmEnter(d);
    if (inst == NULL) {
        return HmComplete(Irp, STATUS_DEVICE_NOT_CONNECTED, 0);
    }
    RdcuHidPassDescs(inst, &ds);
    if (Irp->UserBuffer == NULL) {
        s = STATUS_INVALID_PARAMETER;
    } else if (Code == IOCTL_HID_GET_DEVICE_DESCRIPTOR) {
        /* the HID descriptor as the configuration holds it: the first class
           descriptor whole, any further ones as the room allows */
        if (room < HM_HIDDESC_MIN || ds.HidLen < HM_HIDDESC_MIN) {
            s = STATUS_BUFFER_TOO_SMALL;
        } else {
            n = ds.HidLen < room ? ds.HidLen : room;
            RdcuClUtCopy(Irp->UserBuffer, ds.Hid, n);
        }
    } else if (Code == IOCTL_HID_GET_REPORT_DESCRIPTOR) {
        if (room < ds.ReportLen) {
            s = STATUS_BUFFER_TOO_SMALL;
        } else {
            n = ds.ReportLen;
            RdcuClUtCopy(Irp->UserBuffer, ds.Report, n);
        }
    } else {
        if (room < sizeof(HID_DEVICE_ATTRIBUTES)) {
            s = STATUS_BUFFER_TOO_SMALL;
        } else {
            a = (PHID_DEVICE_ATTRIBUTES)Irp->UserBuffer;
            RdcuClUtSet(a, 0, sizeof(HID_DEVICE_ATTRIBUTES));
            a->Size = sizeof(HID_DEVICE_ATTRIBUTES);
            a->VendorID = ds.Vendor;
            a->ProductID = ds.Product;
            a->VersionNumber = ds.Version;
            n = sizeof(HID_DEVICE_ATTRIBUTES);
        }
    }
    HmLeave(d);
    return HmComplete(Irp, s, n);
}

static NTSTATUS HmIoctl(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    HM_DEV *d = HM_OF(Fdo);
    ULONG code = IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.IoControlCode;
    RDCUCL_INST *inst;

    switch (code) {
    case IOCTL_HID_READ_REPORT:
        return HmRead(d, Irp);
    case IOCTL_HID_WRITE_REPORT:
        return HmXfer(d, Irp, RDCUHID_PR_OUTPUT);
    case IOCTL_HID_GET_FEATURE:
        return HmXfer(d, Irp, RDCUHID_PR_FEATURE_GET);
    case IOCTL_HID_SET_FEATURE:
        return HmXfer(d, Irp, RDCUHID_PR_FEATURE_SET);
    case IOCTL_HID_GET_DEVICE_DESCRIPTOR:
    case IOCTL_HID_GET_REPORT_DESCRIPTOR:
    case IOCTL_HID_GET_DEVICE_ATTRIBUTES:
        return HmDesc(d, Irp, code);
    case IOCTL_HID_ACTIVATE_DEVICE:
    case IOCTL_HID_DEACTIVATE_DEVICE:
        inst = HmEnter(d);
        if (inst == NULL) {
            return HmComplete(Irp, STATUS_DEVICE_NOT_CONNECTED, 0);
        }
        HmLeave(d);
        return HmComplete(Irp, STATUS_SUCCESS, 0);
    default:
        /* a string, the idle notification and every other code, as rdcupad
           answers them; the stand-in asks none of them */
        return HmComplete(Irp, STATUS_NOT_SUPPORTED, 0);
    }
}

/* ------------------------------------------------------------------ */
/* The core bound, and the rundown                                    */
/* ------------------------------------------------------------------ */

/* The core bound on the started device. Context: the start request, in
   the system process (rdcuclwh.h, RdcuClWhStart). */
static NTSTATUS HmBind(HM_DEV *d)
{
    RDCUCL_HOST *host = NULL;
    RDCUCL_STATUS s;
    KIRQL irql;

    s = RdcuClWhCreate(&RdcuHidPassClass, NULL, &host);
    if (s != RDCUCL_OK) {
        return HmStatus(s);
    }
    s = RdcuClWhStart(host, d->Lower, NULL, RDCUCL_WH_IF_MATCH);
    if (s != RDCUCL_OK) {
        RdcuClWhDelete(host);
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcuhdmw: the HID core was not bound, status %d\n", (int)s);
        return HmStatus(s);
    }
    KeInitializeEvent(&d->NoCalls, NotificationEvent, FALSE);
    KeAcquireSpinLock(&d->Lock, &irql);
    d->Host = host;
    d->Inst = RdcuClWhInst(host);
    d->Calls = 0;
    d->Open = TRUE;
    KeReleaseSpinLock(&d->Lock, irql);
    return STATUS_SUCCESS;
}

/* The read requests held ended with s, then the cancels under way waited
   for. Context: the rundown, the device closed and the core detached. */
static void HmEndReads(HM_DEV *d, NTSTATUS s)
{
    LIST_ENTRY ended;
    PLIST_ENTRY e;
    PIRP irp;
    BOOLEAN wait;
    KIRQL irql;

    InitializeListHead(&ended);
    KeAcquireSpinLock(&d->Lock, &irql);
    while ((irp = HmTakeRead(d)) != NULL) {
        InsertTailList(&ended, &irp->Tail.Overlay.ListEntry);
    }
    wait = (BOOLEAN)!IsListEmpty(&d->Reads);
    if (wait) {
        KeInitializeEvent(&d->ReadsGone, NotificationEvent, FALSE);
        d->Draining = TRUE;
    }
    KeReleaseSpinLock(&d->Lock, irql);
    while (!IsListEmpty(&ended)) {
        e = RemoveHeadList(&ended);
        irp = CONTAINING_RECORD(e, IRP, Tail.Overlay.ListEntry);
        (void)HmComplete(irp, s, 0);
    }
    if (wait) {
        (void)KeWaitForSingleObject(&d->ReadsGone, Executive, KernelMode, FALSE, NULL);
        KeAcquireSpinLock(&d->Lock, &irql);
        d->Draining = FALSE;
        KeReleaseSpinLock(&d->Lock, irql);
    }
}

/* The rundown of a stop, a surprise removal or a removal (record 0036,
   section 2.4). Nothing to stop where no core is bound. Context: the
   request, in the system process (rdcuclwh.h, RdcuClWhStop). */
static void HmRundown(HM_DEV *d)
{
    RDCUCL_HOST *host;
    BOOLEAN wait;
    KIRQL irql;

    KeAcquireSpinLock(&d->Lock, &irql);
    d->Open = FALSE;
    wait = (BOOLEAN)(d->Calls != 0);
    host = d->Host;
    KeReleaseSpinLock(&d->Lock, irql);
    if (wait) {
        (void)KeWaitForSingleObject(&d->NoCalls, Executive, KernelMode, FALSE, NULL);
    }
    if (host != NULL) {
        RdcuClWhStop(host);
    }
    HmEndReads(d, STATUS_DEVICE_NOT_CONNECTED);
    if (host != NULL) {
        KeAcquireSpinLock(&d->Lock, &irql);
        d->Host = NULL;
        d->Inst = NULL;
        KeReleaseSpinLock(&d->Lock, irql);
        RdcuClWhDelete(host);
    }
}

/* ------------------------------------------------------------------ */
/* Plug and Play and power                                            */
/* ------------------------------------------------------------------ */

static NTSTATUS HmStarted(PDEVICE_OBJECT Fdo, PIRP Irp, PVOID Ctx)
{
    (void)Fdo;
    (void)Irp;
    (void)KeSetEvent((PKEVENT)Ctx, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

/* The request passed down and waited for; it stays this driver's to
   complete. */
static NTSTATUS HmDownWait(HM_DEV *d, PIRP Irp)
{
    KEVENT done;
    NTSTATUS s;

    KeInitializeEvent(&done, NotificationEvent, FALSE);
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, HmStarted, &done, TRUE, TRUE, TRUE);
    s = IoCallDriver(d->Lower, Irp);
    if (s == STATUS_PENDING) {
        (void)KeWaitForSingleObject(&done, Executive, KernelMode, FALSE, NULL);
        s = Irp->IoStatus.Status;
    }
    return s;
}

static NTSTATUS HmDown(HM_DEV *d, PIRP Irp)
{
    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(d->Lower, Irp);
}

static NTSTATUS HmPnp(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    HM_DEV *d = HM_OF(Fdo);
    NTSTATUS s;

    switch (IoGetCurrentIrpStackLocation(Irp)->MinorFunction) {
    case IRP_MN_START_DEVICE:
        s = HmDownWait(d, Irp);
        if (NT_SUCCESS(s)) {
            s = HmBind(d);
        }
        return HmComplete(Irp, s, 0);

    case IRP_MN_STOP_DEVICE:
    case IRP_MN_SURPRISE_REMOVAL:
    case IRP_MN_REMOVE_DEVICE:
        /* the device is the class's: it detaches and deletes it at the removal */
        HmRundown(d);
        Irp->IoStatus.Status = STATUS_SUCCESS;
        return HmDown(d, Irp);

    case IRP_MN_QUERY_STOP_DEVICE:
    case IRP_MN_CANCEL_STOP_DEVICE:
    case IRP_MN_QUERY_REMOVE_DEVICE:
    case IRP_MN_CANCEL_REMOVE_DEVICE:
        Irp->IoStatus.Status = STATUS_SUCCESS;
        return HmDown(d, Irp);

    default:
        return HmDown(d, Irp);
    }
}

static NTSTATUS HmPower(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    HM_DEV *d = HM_OF(Fdo);

    PoStartNextPowerIrp(Irp);
    IoSkipCurrentIrpStackLocation(Irp);
    return PoCallDriver(d->Lower, Irp);
}

/* ------------------------------------------------------------------ */
/* Registration                                                       */
/* ------------------------------------------------------------------ */

static NTSTATUS HmAddDevice(PDRIVER_OBJECT Driver, PDEVICE_OBJECT Fdo)
{
    PHID_DEVICE_EXTENSION hid = (PHID_DEVICE_EXTENSION)Fdo->DeviceExtension;
    HM_DEV *d = (HM_DEV *)hid->MiniDeviceExtension;

    (void)Driver;
    RdcuClUtSet(d, 0, sizeof(HM_DEV));
    d->Fdo = Fdo;
    d->Lower = hid->NextDeviceObject;
    KeInitializeSpinLock(&d->Lock);
    KeInitializeEvent(&d->NoCalls, NotificationEvent, FALSE);
    KeInitializeEvent(&d->ReadsGone, NotificationEvent, FALSE);
    InitializeListHead(&d->Reads);
    Fdo->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

static VOID HmUnload(PDRIVER_OBJECT Driver)
{
    (void)Driver;
}

NTSTATUS DriverEntry(PDRIVER_OBJECT Driver, PUNICODE_STRING Path)
{
    HID_MINIDRIVER_REGISTRATION reg;

    RdcuPlatInit(Path != NULL ? (const unsigned short *)Path->Buffer : NULL,
                 Path != NULL ? (unsigned int)Path->Length : 0);
    /* the image held while anything of it can be called back (rdcuclaw.h;
       record 0031, section 14, questions 930 and 933) */
    RdcuClAwImage(Driver);
    Driver->MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] = HmIoctl;
    Driver->MajorFunction[IRP_MJ_PNP] = HmPnp;
    Driver->MajorFunction[IRP_MJ_POWER] = HmPower;
    Driver->DriverExtension->AddDevice = HmAddDevice;
    Driver->DriverUnload = HmUnload;
    RdcuClUtSet(&reg, 0, sizeof(reg));
    reg.Revision = HID_REVISION;
    reg.DriverObject = Driver;
    reg.RegistryPath = Path;
    reg.DeviceExtensionSize = sizeof(HM_DEV);
    reg.DevicesArePolled = FALSE;   /* an interrupt IN endpoint, not polled by the class */
    return HidRegisterMinidriver(&reg);
}
