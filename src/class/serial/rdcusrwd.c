/*
 * rdcusrwd.c - the serial WDM front end of rdcuser.sys (design record 0038,
 * section 2; record 0013, sections 3 and 7; roadmap tasks 9.1 and 9.2):
 * the image's DriverEntry, its function device on each serial function,
 * its Plug and Play and power, the serial core (RdcuSrClass) bound over
 * the URB adapter by the WDM host (src/adapt/rdcuclwh.h), and the core's
 * ports given to the upper side the platform check chose (rdcusrwd.h). A
 * WDM 1.0 file: it imports only what Windows 98 first edition and Second
 * Edition both export. The storage front end's shape (rdcumswd.c, record
 * 0029, section 9), written for serial's ports.
 *
 * No device-kind logic: which interfaces are serial is the core's to find
 * in the whole set the host bound; the front end binds a copy of its class
 * table whose match list is empty, so that the host attaches at the first
 * interface of the set (rdcuclwm.h) and a bridge's vendor-specific
 * interface is not refused before its module is looked for (record 0038,
 * section 2).
 *
 * Plug and Play: the start passed down first and the core bound once the
 * bus below has started, then each port given to the side; the stop, the
 * surprise removal and the removal each take the ports from the side
 * (Leaving), stop the host (the core's Detach), and tell the side the
 * ports have left (Left) before passing the request down; the queries and
 * cancels succeed and pass down; every other request passes down. Power
 * requests pass down. A request in flight holds the device, and the
 * removal waits for every one before the device goes.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <wdm.h>
#include "rdcuclwh.h"
#include "rdcuclaw.h"
#include "rdcusrwd.h"
#include "rdcuclut.h"
#include "rdcuplat.h"
#include "rdcusrch.h"
#if RDCUSR_HAS_VCOMM
#include "rdcusrvp.h"
#endif

extern const RDCUCL_CLASS RdcuSrClass;
extern BOOLEAN RdcuSrLongBridgeRx;      /* rdcusrpt.h */

#define WD_TAG          0x64727352UL    /* 'Rsrd' */
#define WD_NAME_MAX     64              /* a setting's name, in characters */
#define WD_SET_MINPORT  0               /* RdcuSrClass.Settings[0], RdcUsbSerialMinPort */
#define WD_VCOMM        "RdcUsbSerialVcomm" /* the VCOMM side's switch (record 0013, section 7.1) */

typedef struct WdDev {
    ULONG                   Kind;           /* zero distinguishes the USB FDO from the serial children */
    PDEVICE_OBJECT          Self;
    PDEVICE_OBJECT          Pdo;
    PDEVICE_OBJECT          Lower;
    RDCUCL_HOST            *Host;           /* while the core is bound */
    LONG                    Holds;          /* 1 for the device itself, 1 a request in flight */
    BOOLEAN                 Removed;
    UCHAR                   Reserved[3];
    KEVENT                  NoHolds;        /* notification: Holds reached 0 */
    ULONG                   MinPort;
    ULONG                   Vcomm;          /* RdcUsbSerialVcomm as read at the start */
    BOOLEAN                 ChildPorts;
    BOOLEAN                 VcommRead;      /* a value of the setting's form was read */
    UCHAR                   Reserved2[2];
    const RDCUSR_WD_SIDE   *Side;           /* the side the device's ports are given to */
    ULONG                   PortCount;
    RDCUSR_PORT            *Ports[RDCUSR_WD_PORTS];
#if RDCUSR_HAS_NT_SIDE
    WCHAR                   Identity[RDCUSR_WD_ADAPTER_ID_CHARS];
#endif
} WD_DEV;

static const RDCUSR_WD_SIDE *WdSideNow;
#if RDCUSR_HAS_NT_SIDE
static BOOLEAN WdNtPnp;
#endif
static RDCUCL_CLASS WdClass;                /* RdcuSrClass with no match rows */

/* ------------------------------------------------------------------ */
/* The upper sides                                                    */
/* ------------------------------------------------------------------ */

static void WdLogArrived(void *Fe, const RDCUSR_PORT_INFO *Info, unsigned long MinPort)
{
    (void)Fe;
    RdcuClUtLog(RDCUCL_UT_INFO,
                "rdcusrwd: port arrived, interface %u, family %u, %04x:%04x, caps %04x, lowest COM %u\n",
                (unsigned)Info->Interface, (unsigned)Info->Family, (unsigned)Info->Vendor,
                (unsigned)Info->Product, (unsigned)Info->Caps, (unsigned)MinPort);
}

static void WdLogLeaving(void *Fe, RDCUSR_PORT *Port)
{
    (void)Fe;
    (void)Port;
    RdcuClUtLog(RDCUCL_UT_INFO, "rdcusrwd: port leaving\n");
}

static void WdLogLeft(void *Fe, RDCUSR_PORT *Port)
{
    (void)Fe;
    (void)Port;
}

/* The log side: the place of a system's side until it is made. */
static const RDCUSR_WD_SIDE WdLogSide = { "log", NULL, NULL, WdLogArrived, WdLogLeaving, WdLogLeft, 0 };

/* The side for the platform DriverEntry found (record 0021; record 0038,
   sections 2, 3, 10 and 13): the NT side when the helper answers NT and
   not VMM, in both images; the VCOMM side when it answers VMM and not NT,
   in the x86 image; the log side when the platform is not sure, and under
   VMM in the amd64 image, which no VMM loads. The VCOMM side then serves
   a device only when its switch says so (WdBind). */
static const RDCUSR_WD_SIDE *WdSideFor(int vmm, int nt)
{
#if RDCUSR_HAS_NT_SIDE
    if (nt && !vmm) {
        return &RdcuSrNtSide;
    }
#endif
#if RDCUSR_HAS_VCOMM
    if (vmm && !nt) {
        return &RdcuSrVxSide;
    }
#endif
    (void)nt;
    (void)vmm;
    return &WdLogSide;
}

const RDCUSR_WD_SIDE *RdcuSrWdSide(void)
{
    return WdSideNow;
}

#if RDCUSR_HAS_NT_SIDE
static int WdMosChannels(unsigned long count, const RDCUSR_PORT_INFO *info)
{
    return count > 1 && (info->Family == AC_FAM_MCS78 ||
                         info->Family == AC_FAM_MCS77 || info->Family == AC_FAM_MCS7715);
}

RDCUCL_DEV *RdcuSrWdIdentityContext(void *Fe, PDEVICE_OBJECT *Pdo, PDEVICE_OBJECT *Lower,
                                   const RDCUSR_PORT_INFO *Info, int *MosChannels)
{
    WD_DEV *d = (WD_DEV *)Fe;

    *Pdo = d->Pdo;
    *Lower = d->Lower;
    *MosChannels = WdMosChannels(RdcuSrPortCount(RdcuClWhInst(d->Host)), Info);
    return RdcuClWhDev(d->Host);
}
#endif

/* ------------------------------------------------------------------ */
/* Holds: a request in flight keeps the device                        */
/* ------------------------------------------------------------------ */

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

static NTSTATUS WdComplete(PIRP Irp, NTSTATUS s)
{
    Irp->IoStatus.Status = s;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return s;
}

/* ------------------------------------------------------------------ */
/* The settings                                                       */
/* ------------------------------------------------------------------ */

/* One setting's stored value: a REG_DWORD, or a REG_BINARY of 4 bytes, of
   the setting's name in the device's driver key, which the installation
   file writes (AGENTS.md); FALSE when there is none of that form. As
   rdcumswd.c reads the storage core's. */
static BOOLEAN WdReadOne(HANDLE Key, const char *Name, ULONG *Value)
{
    WCHAR w[WD_NAME_MAX];
    UNICODE_STRING us;
    ULONG buf[(sizeof(KEY_VALUE_PARTIAL_INFORMATION) + sizeof(ULONG) + sizeof(ULONG) - 1) / sizeof(ULONG)];
    PKEY_VALUE_PARTIAL_INFORMATION kv = (PKEY_VALUE_PARTIAL_INFORMATION)buf;
    ULONG got = 0;
    ULONG n;

    for (n = 0; Name[n] != 0; n++) {
        if (n >= WD_NAME_MAX || (UCHAR)Name[n] >= 0x80) {
            return FALSE;
        }
        w[n] = (WCHAR)(UCHAR)Name[n];
    }
    us.Buffer = w;
    us.Length = (USHORT)(n * sizeof(WCHAR));
    us.MaximumLength = us.Length;
    if (!NT_SUCCESS(ZwQueryValueKey(Key, &us, KeyValuePartialInformation, kv, sizeof(buf), &got))) {
        return FALSE;
    }
    if ((kv->Type != REG_DWORD && kv->Type != REG_BINARY) || kv->DataLength != sizeof(ULONG)) {
        return FALSE;
    }
    *Value = (ULONG)kv->Data[0] | ((ULONG)kv->Data[1] << 8) | ((ULONG)kv->Data[2] << 16) |
             ((ULONG)kv->Data[3] << 24);
    return TRUE;
}

/* The values of the core's settings, each its Default where none is
   stored; NULL when there is no memory, and the host then takes every
   Default. The lowest COM number, the front end's own, is kept in the
   device, held to its Min and Max as the host holds the others. */
static ULONG *WdSettings(WD_DEV *d, const RDCUCL_CLASS *Cls)
{
    ULONG *v;
    HANDLE key = NULL;
    BOOLEAN open;
    ULONG i;

    d->MinPort = Cls->SettingCount > WD_SET_MINPORT ? Cls->Settings[WD_SET_MINPORT].Default : 3;
    d->Vcomm = 0;
    d->VcommRead = FALSE;
    if (Cls->SettingCount == 0) {
        return NULL;
    }
    v = (ULONG *)ExAllocatePoolWithTag(NonPagedPool, Cls->SettingCount * sizeof(ULONG), WD_TAG);
    if (v == NULL) {
        return NULL;
    }
    open = (BOOLEAN)NT_SUCCESS(IoOpenDeviceRegistryKey(d->Pdo, PLUGPLAY_REGKEY_DRIVER, KEY_READ, &key));
    for (i = 0; i < Cls->SettingCount; i++) {
        if (!open || !WdReadOne(key, Cls->Settings[i].Name, &v[i])) {
            v[i] = Cls->Settings[i].Default;
        }
    }
    if (open) {
#if RDCUSR_HAS_VCOMM
        /* the amd64 image has no VCOMM side and asks for no switch of it
           (record 0038, section 13) */
        d->VcommRead = WdReadOne(key, WD_VCOMM, &d->Vcomm);
#endif
        (void)ZwClose(key);
    }
    if (v[WD_SET_MINPORT] >= Cls->Settings[WD_SET_MINPORT].Min &&
        v[WD_SET_MINPORT] <= Cls->Settings[WD_SET_MINPORT].Max) {
        d->MinPort = v[WD_SET_MINPORT];
    }
    return v;
}

/* ------------------------------------------------------------------ */
/* The core bound and detached                                        */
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

static void WdUnbind(WD_DEV *d, int stopping);

/* The serial core bound on the started device and its ports given to the
   side. Context: the start request, in the system process (rdcuclwh.h,
   RdcuClWhStart). */
static NTSTATUS WdBind(WD_DEV *d)
{
    RDCUCL_HOST *host = NULL;
    RDCUCL_INST *inst;
    RDCUSR_PORT_INFO info;
    ULONG *values;
    RDCUCL_STATUS s;
    ULONG n, i;
#if RDCUSR_HAS_VCOMM
    int k;
#endif
#if RDCUSR_HAS_NT_SIDE
    NTSTATUS status;
#endif

    values = WdSettings(d, &WdClass);
    s = RdcuClWhCreate(&WdClass, values, &host);
    if (values != NULL) {
        ExFreePool(values);
    }
    if (s != RDCUCL_OK) {
        return WdStatusOf(s);
    }
    s = RdcuClWhStart(host, d->Lower, NULL, RDCUCL_WH_IF_MATCH);
    if (s != RDCUCL_OK) {
        RdcuClWhDelete(host);
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcusrwd: the serial core was not bound, status %d\n", (int)s);
        return WdStatusOf(s);
    }
    d->Host = host;
    d->Side = WdSideNow;
    d->ChildPorts = FALSE;
#if RDCUSR_HAS_VCOMM
    /* the VCOMM side only with RdcUsbSerialVcomm 1 under VMM; under NT the
       value is ignored, whatever it holds (record 0013, section 7.1) */
    k = RdcuSrVxDecide(RdcuPlatIsVmm(), RdcuPlatIsNt(), d->VcommRead, d->Vcomm);
    if (k == RDCUSR_VX_OFF_NT && d->VcommRead) {
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcusrwd: RdcUsbSerialVcomm %lu ignored under NT\n",
                    (unsigned long)d->Vcomm);
    }
    if (d->Side == &RdcuSrVxSide && k != RDCUSR_VX_ON) {
        if (d->VcommRead) {
            RdcuClUtLog(RDCUCL_UT_INFO, "rdcusrwd: RdcUsbSerialVcomm %lu: the VCOMM side stays off\n",
                        (unsigned long)d->Vcomm);
        } else {
            RdcuClUtLog(RDCUCL_UT_INFO, "rdcusrwd: no RdcUsbSerialVcomm: the VCOMM side stays off\n");
        }
        d->Side = &WdLogSide;
    }
    d->ChildPorts = (BOOLEAN)(d->Side == &RdcuSrVxSide);
#endif
#if RDCUSR_HAS_NT_SIDE
    if (d->Side == &RdcuSrNtSide && WdNtPnp)
        d->ChildPorts = TRUE;
#endif
    inst = RdcuClWhInst(host);
    n = RdcuSrPortCount(inst);
    d->PortCount = 0;
    for (i = 0; i < n && d->PortCount < RDCUSR_WD_PORTS; i++) {
        if (RdcuSrPortInfo(inst, i, &info) == 0 && info.Port != NULL) {
            d->Ports[d->PortCount++] = info.Port;
#if RDCUSR_HAS_NT_SIDE
            if (d->ChildPorts) {
                int mosChannels = WdMosChannels(n, &info);

                /* Read the USB identity before any child can open and
                   start a control sequence on the shared binding. */
                if (d->PortCount == 1) {
                    if (d->Identity[0] != RDCUSR_WD_SESSION_ID)
                        RdcuSrVwIdentity(d->Pdo, d->Lower, RdcuClWhDev(host), &info, mosChannels,
                                         d->Side == &RdcuSrNtSide, d->Identity);
                }
                status = RdcuSrVwArrived(d, d->Self, d->Pdo, d->Identity, &info, mosChannels,
                                         d->MinPort, d->Side == &RdcuSrNtSide);
                if (!NT_SUCCESS(status)) {
                    WdUnbind(d, 1);
                    return status;
                }
                continue;
            }
#endif
            d->Side->Arrived(d, &info, d->MinPort);
        }
    }
#if RDCUSR_HAS_NT_SIDE
    if (d->ChildPorts && d->Side == &RdcuSrNtSide)
        RdcuSrVwPublishNt(d, d->Pdo);
#endif
    return STATUS_SUCCESS;
}

/* The ports taken from the side, the core detached, the side told, the
   host freed. Nothing when none is bound. Context: the stop or removal
   request, in the system process. */
static void WdUnbind(WD_DEV *d, int stopping)
{
    RDCUCL_HOST *host = d->Host;
    ULONG i;

#if RDCUSR_HAS_NT_SIDE
    if (d->ChildPorts) {
        RdcuSrVwGone(d, d->Pdo, stopping);
    }
#else
    (void)stopping;
#endif
    if (host == NULL) {
        return;
    }
    for (i = 0; i < d->PortCount; i++) {
        d->Side->Leaving(d, d->Ports[i]);
    }
    RdcuClWhStop(host);
    for (i = 0; i < d->PortCount; i++) {
        d->Side->Left(d, d->Ports[i]);
        d->Ports[i] = NULL;
    }
    d->PortCount = 0;
    d->Host = NULL;
    RdcuClWhDelete(host);
}

/* ------------------------------------------------------------------ */
/* Dispatch                                                           */
/* ------------------------------------------------------------------ */

static NTSTATUS WdStarted(PDEVICE_OBJECT Fdo, PIRP Irp, PVOID Ctx)
{
    (void)Fdo;
    (void)Irp;
    (void)KeSetEvent((PKEVENT)Ctx, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

/* The request passed down and waited for; it stays this driver's to
   complete. */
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

static NTSTATUS WdDown(WD_DEV *d, PIRP Irp)
{
    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(d->Lower, Irp);
}

/* A request the side takes (on a device of its own), else NULL. */
static BOOLEAN WdSideTakes(PDEVICE_OBJECT Dev, PIRP Irp, NTSTATUS *s)
{
    long st = 0;

#if RDCUSR_HAS_NT_SIDE
    if (WdSideNow == &RdcuSrNtSide && RdcuSrVwRequest(Dev, Irp, &st)) {
        *s = (NTSTATUS)st;
        return TRUE;
    }
#endif
    if (WdSideNow->Request != NULL && WdSideNow->Request(Dev, Irp, &st)) {
        *s = (NTSTATUS)st;
        return TRUE;
    }
    return FALSE;
}

static NTSTATUS WdPnp(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    WD_DEV *d;
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS s;

    if (WdSideTakes(Fdo, Irp, &s)) {
        return s;
    }
    d = (WD_DEV *)Fdo->DeviceExtension;
    if (!WdHold(d)) {
        return WdComplete(Irp, STATUS_DELETE_PENDING);
    }
    switch (sl->MinorFunction) {
    case IRP_MN_START_DEVICE:
        s = WdDownWait(d, Irp);
        if (NT_SUCCESS(s)) {
            s = WdBind(d);
        }
        (void)WdComplete(Irp, s);
        WdRelease(d);
        return s;

    case IRP_MN_STOP_DEVICE:
    case IRP_MN_SURPRISE_REMOVAL:
        WdUnbind(d, sl->MinorFunction == IRP_MN_STOP_DEVICE);
        Irp->IoStatus.Status = STATUS_SUCCESS;
        s = WdDown(d, Irp);
        WdRelease(d);
        return s;

#if RDCUSR_HAS_NT_SIDE
    case IRP_MN_QUERY_DEVICE_RELATIONS:
        if (sl->Parameters.QueryDeviceRelations.Type == BusRelations && d->ChildPorts) {
            s = RdcuSrVwRelations(d, Irp);
            if (!NT_SUCCESS(s)) {
                WdRelease(d);
                return WdComplete(Irp, s);
            }
        }
        s = WdDown(d, Irp);
        WdRelease(d);
        return s;
#endif

    case IRP_MN_QUERY_STOP_DEVICE:
#if RDCUSR_HAS_NT_SIDE
        if (d->ChildPorts && d->Side == &RdcuSrNtSide && RdcuSrVwNtChildStarted(d)) {
            (void)WdComplete(Irp, STATUS_DEVICE_BUSY);
            WdRelease(d);
            return STATUS_DEVICE_BUSY;
        }
        /* fall through */
#endif
    case IRP_MN_CANCEL_STOP_DEVICE:
    case IRP_MN_QUERY_REMOVE_DEVICE:
    case IRP_MN_CANCEL_REMOVE_DEVICE:
        Irp->IoStatus.Status = STATUS_SUCCESS;
        s = WdDown(d, Irp);
        WdRelease(d);
        return s;

    case IRP_MN_REMOVE_DEVICE:
        /* no request of the device is admitted from here; the core
           detached (98 sends no surprise removal), then the requests in
           flight waited for: this one's hold and the device's own */
        d->Removed = TRUE;
        WdUnbind(d, 0);
        Irp->IoStatus.Status = STATUS_SUCCESS;
        s = WdDown(d, Irp);
        WdRelease(d);
        WdRelease(d);
        RdcuClAwWaitSignal(&d->NoHolds);
        IoDetachDevice(d->Lower);
        IoDeleteDevice(Fdo);
        return s;

    default:
        s = WdDown(d, Irp);
        WdRelease(d);
        return s;
    }
}

static NTSTATUS WdPower(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    WD_DEV *d;
    NTSTATUS s;

    if (WdSideTakes(Fdo, Irp, &s)) {
        return s;
    }
    d = (WD_DEV *)Fdo->DeviceExtension;
    PoStartNextPowerIrp(Irp);
    if (!WdHold(d)) {
        return WdComplete(Irp, STATUS_DELETE_PENDING);
    }
    IoSkipCurrentIrpStackLocation(Irp);
    s = PoCallDriver(d->Lower, Irp);
    WdRelease(d);
    return s;
}

static NTSTATUS WdPassDown(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    WD_DEV *d;
    NTSTATUS s;

    if (WdSideTakes(Fdo, Irp, &s)) {
        return s;
    }
    d = (WD_DEV *)Fdo->DeviceExtension;
    if (!WdHold(d)) {
        return WdComplete(Irp, STATUS_DELETE_PENDING);
    }
    s = WdDown(d, Irp);
    WdRelease(d);
    return s;
}

/* What the side takes on its own devices (opens, reads, writes, controls)
   is asked of it first; on the function device they are refused. */
static NTSTATUS WdOther(PDEVICE_OBJECT Dev, PIRP Irp)
{
    NTSTATUS s;

    if (WdSideTakes(Dev, Irp, &s)) {
        return s;
    }
    return WdComplete(Irp, STATUS_INVALID_DEVICE_REQUEST);
}

static NTSTATUS WdAddDevice(PDRIVER_OBJECT Driver, PDEVICE_OBJECT Pdo)
{
    PDEVICE_OBJECT fdo = NULL;
    WD_DEV *d;
    NTSTATUS s;
    UCHAR *b;
    ULONG n;

#if RDCUSR_HAS_NT_SIDE
    if (WdSideNow == &RdcuSrNtSide && RdcuSrVwIsNtChild(Pdo))
        return (NTSTATUS)RdcuSrVwAddChild(Driver, Pdo);
#endif
    s = IoCreateDevice(Driver, sizeof(WD_DEV), NULL, FILE_DEVICE_SERIAL_PORT, 0, FALSE, &fdo);
    if (!NT_SUCCESS(s)) {
        return s;
    }
    d = (WD_DEV *)fdo->DeviceExtension;
    for (b = (UCHAR *)d, n = sizeof(WD_DEV); n != 0; n--) {
        *b++ = 0;
    }
    d->Self = fdo;
    d->Pdo = Pdo;
    d->Holds = 1;
    KeInitializeEvent(&d->NoHolds, NotificationEvent, FALSE);
    d->Lower = IoAttachDeviceToDeviceStack(fdo, Pdo);
    if (d->Lower == NULL) {
        IoDeleteDevice(fdo);
        return STATUS_NO_SUCH_DEVICE;
    }
    fdo->Flags |= d->Lower->Flags & DO_POWER_PAGABLE;
    fdo->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

static VOID WdUnload(PDRIVER_OBJECT Driver)
{
    (void)Driver;
#if RDCUSR_HAS_VCOMM
    if (WdSideNow == &RdcuSrVxSide)
        RdcuVxClearEntry();
#endif
}

#if RDCUSR_HAS_WDMHOST
/* NT 3.1 to 4.0 under WDMHOST.SYS get the named COM devices; Windows 2000
   and later native Plug and Play children. */
static BOOLEAN WdNativeNtPnp(PUNICODE_STRING path)
{
    static const WCHAR hostKey[] = L"\\DRIVERS\\";
    ULONG end, i;
    WCHAR ch;

    if (!path || !path->Buffer || !IoIsWdmVersionAvailable(1, 0x10))
        return FALSE;

    /* WDMHOST gives a hosted driver its Services\WDMHOST\Drivers\name
       key, even when it advertises WDM 1.10 or higher. Native PnP gives
       the image its service key directly. */
    end = path->Length / sizeof(WCHAR);
    while (end && path->Buffer[end - 1] != L'\\')
        end--;
    if (end < (sizeof(hostKey) / sizeof(hostKey[0])) - 1)
        return TRUE;
    end -= (sizeof(hostKey) / sizeof(hostKey[0])) - 1;
    for (i = 0; hostKey[i]; i++) {
        ch = path->Buffer[end + i];
        if (ch >= L'a' && ch <= L'z')
            ch = (WCHAR)(ch - L'a' + L'A');
        if (ch != hostKey[i])
            return TRUE;
    }
    return FALSE;
}
#else
/* No WDMHOST runs a 64-bit image, and every system that loads one has
   native Plug and Play (record 0038, section 13). */
#define WdNativeNtPnp(path) ((void)(path), (BOOLEAN)TRUE)
#endif

NTSTATUS DriverEntry(PDRIVER_OBJECT Driver, PUNICODE_STRING Path)
{
    ULONG i;
    long st;

    /* the image held while anything of it can be called back (rdcuclaw.h;
       record 0031, section 14, questions 930 and 933) */
    RdcuClAwImage(Driver);
    RdcuPlatInit(Path != NULL ? (const unsigned short *)Path->Buffer : NULL,
                 Path != NULL ? (unsigned int)Path->Length : 0U);
    WdSideNow = WdSideFor(RdcuPlatIsVmm(), RdcuPlatIsNt());
    /* 95, 98 and ME read one packet a request; NT keeps the long request
       (record 0013, section 21). */
    RdcuSrLongBridgeRx = (BOOLEAN)(RdcuPlatIsNt() != 0);
    RdcuClUtLog(RDCUCL_UT_INFO, "rdcusrwd: platform facts %08lx, upper side %s\n",
                (unsigned long)RdcuPlatFacts(), WdSideNow->Name);
    WdClass = RdcuSrClass;
    WdClass.Match = NULL;
    WdClass.MatchCount = 0;
    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++) {
        Driver->MajorFunction[i] = WdOther;
    }
    Driver->MajorFunction[IRP_MJ_PNP] = WdPnp;
    Driver->MajorFunction[IRP_MJ_POWER] = WdPower;
    Driver->MajorFunction[IRP_MJ_SYSTEM_CONTROL] = WdPassDown;
    Driver->DriverExtension->AddDevice = WdAddDevice;
    Driver->DriverUnload = WdUnload;
#if RDCUSR_HAS_NT_SIDE
    if (WdSideNow == &RdcuSrNtSide) {
        WdNtPnp = WdNativeNtPnp(Path);
        RdcuSrVwInit();
    }
#endif
    if (WdSideNow->Begin != NULL) {
        st = WdSideNow->Begin(Driver, Path);
        if (st != 0) {
            RdcuClUtLog(RDCUCL_UT_ERR, "rdcusrwd: the %s side did not begin, status %08lx\n",
                        WdSideNow->Name, (unsigned long)st);
            return (NTSTATUS)st;
        }
        if (WdSideNow->Pinned) {
            Driver->DriverUnload = NULL;
        }
    }
    return STATUS_SUCCESS;
}
