/*
 * rdcumswd.c - the storage WDM front end (design record 0029, section 9;
 * roadmap task 5.1): the image's DriverEntry, its function device on each
 * mass storage interface, its Plug and Play and power, the unit core
 * (rdcumsco.c, RdcuMsClass) bound over the URB adapter by the WDM host
 * (src/adapt/rdcuclwh.h), and the unit core's notices passed to the upper
 * side the platform check chose (rdcumswd.h). A WDM 1.0 file: it imports
 * only what Windows 98 first edition and Second Edition both export.
 *
 * No device-kind logic: what a unit is, its commands and its media are the
 * unit core's; which interface the core is given is its class table's
 * match, made by the WDM host (RDCUCL_WH_IF_MATCH, question 630). A device
 * whose interfaces no row of the unit core's table matches is given to the
 * Realtek card readers' table in its place (RdcuRtsxClass, rdcumswd.h;
 * design record 0022, section 15, question 1230), whose module answers its
 * card's commands as a target unit of the same unit core.
 *
 * Plug and Play (question 632): the start passed down first and the core
 * bound once the bus below has started; the stop, the surprise removal and
 * the removal each detach the core before passing the request down, the
 * removal deleting the side's children that are left; the queries and
 * cancels succeed and pass down; the bus relations carry the side's
 * children (the I/O Supervisor side's, record 0034, section 2.12) and pass
 * down; every other request passes down untouched. On UAS, system power
 * runs the engine's sleep and wake on a thread before sleep passes down
 * and after wake completes below. A request in flight holds the device,
 * and the removal waits for
 * every one before the device goes: a request passed down, other than the
 * removal, keeps its hold until its completion routine releases it, once
 * (question 757).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <wdm.h>
#include "rdcuclwh.h"
#include "rdcumswd.h"

#if defined(RDCUMS_WD_BOOT)
#include "rdcuclaw.h"
#endif

#if defined(RDCUMS_WD_IOS)
#include "rdcumsbl.h"
/* The receipt locates this pointer-free const block in the x86 file. */
const RDCU_MSBV_DESCRIPTOR RdcuMsBootSys = RDCU_MSBV_DESCRIPTOR_INIT(RDCU_MSBV_ROLE_SYS);
#endif
#include "rdcuclut.h"
#include "rdcuplat.h"
#include "rdcuiotr.h"
#if defined(RDCUMS_WD_IOS)
#include "rdcumsis.h"
#endif
#if defined(RDCUMS_WD_BOOT)
#include <usbdi.h>
#include <usbioctl.h>
#include "rdcumsbr.h"
#include "rdcuscmd.h"
#endif

#if defined(RDCUMS_WD_UAS)
#include "rdcumsuw.h"
#if defined(_WDMDDK_)
/* The kits' wdm.h lacks the handle wait, as in rdcuclwh.c. */
NTSYSAPI NTSTATUS NTAPI ZwWaitForSingleObject(IN HANDLE Handle, IN BOOLEAN Alertable,
                                            IN PLARGE_INTEGER Timeout);
#endif
#endif

#define WD_TAG          0x64736D52UL    /* 'Rmsd' */
#define WD_NAME_MAX     64              /* a setting's name, in characters */

#if defined(RDCUMS_WD_UAS)
typedef struct WdPowerJob {
    struct WdPowerJob *Next;
    struct WdDev *Dev;
    PIRP Irp;
    BOOLEAN Wake;
    BOOLEAN LowerOk;
    ULONG Epoch;
} WD_POWER_JOB;
#endif

typedef struct WdDev {
    PDEVICE_OBJECT          Self;
    PDEVICE_OBJECT          Pdo;
    PDEVICE_OBJECT          Lower;
    RDCUCL_HOST            *Host;           /* while the core is bound */
#if defined(RDCUMS_WD_UAS)
    RDCUMS_UW               Uas;            /* the engine host and its call gate */
    KSPIN_LOCK              PowerLock;
    KEVENT                  PowerEvent, PowerEnded;
    PVOID                   PowerObject;
    HANDLE                  PowerHandle;
    WD_POWER_JOB           *PowerHead, *PowerTail;
    BOOLEAN                 PowerEnding, PowerRunning, Asleep, Shutdown;
    RDCUCL_WH_POWER          BusPower;
    BOOLEAN                 PowerJoin;
    ULONG                   PowerJobs, PowerEpoch;
#endif
    struct WdDev           *Next;           /* the front end's list of devices */
    LONG                    Holds;          /* 1 for the device itself, 1 a request until it completes */
    BOOLEAN                 Removed;
    UCHAR                   Reserved[3];
    KEVENT                  NoHolds;        /* notification: Holds reached 0 */
    ULONG                   UnitCount;
    RDCUMS_UNIT            *Units[RDCUMS_WD_UNITS];
} WD_DEV;

#if defined(RDCUMS_WD_BOOT)
static BOOLEAN WdBootReserved(const WD_DEV *d);
#endif

/* The probe build alone (tests/guests/msprobe, RDCUMS_PROBE): a line for
   each Plug and Play request of a function device and for each stage of
   its removal, read at a stick's pull (record 0027, U3); nothing of it in
   an image built without it. */
#ifdef RDCUMS_PROBE
#define WD_P(f, a, b) RdcuClUtLog(RDCUCL_UT_INFO, "msprobe: " f "\n", (unsigned long)(a), (unsigned long)(b))
#else
#define WD_P(f, a, b) ((void)0)
#endif

static KSPIN_LOCK WdListLock;
static WD_DEV *WdList;
static const RDCUMS_WD_SIDE *WdSideNow;
static PDRIVER_OBJECT WdDriverObject;

/* The tables an interface is bound with, tried in this order at each
   start (question 1230): the unit core's, then the Realtek card readers',
   whose rows (vendor 0BDAh, a vendor-specific interface) no row of the
   unit core's (class 08h) matches. */
#define WD_BASES        2
static const RDCUCL_CLASS *const WdBases[WD_BASES] = { &RdcuMsClass, &RdcuRtsxClass };

/* ------------------------------------------------------------------ */
/* The upper sides                                                    */
/* ------------------------------------------------------------------ */

static void WdLogUnit(const char *what, RDCUMS_UNIT *Unit)
{
    RDCUMS_UNIT_INFO u;

    RdcuMsUnitInfo(Unit, &u);
    RdcuClUtLog(RDCUCL_UT_INFO, "rdcumswd: unit %u %s, type %02x, removable %u, medium ready %u\n",
                (unsigned)u.Number, what, (unsigned)u.Type, (unsigned)(u.Removable != 0),
                (unsigned)u.MediumReady);
}

static void WdLogArrived(PVOID Fe, RDCUMS_UNIT *Unit)
{
    (void)Fe;
    WdLogUnit("arrived", Unit);
}

static void WdLogLeft(PVOID Fe, RDCUMS_UNIT *Unit)
{
    (void)Fe;
    WdLogUnit("left", Unit);
}

static void WdLogChanged(PVOID Fe, RDCUMS_UNIT *Unit)
{
    (void)Fe;
    WdLogUnit("medium changed", Unit);
}

/* The log side: the place of each system's side until it is made
   (question 631). */
static const RDCUMS_WD_SIDE WdLogSide = { "log", WdLogArrived, WdLogLeft, WdLogChanged, NULL, NULL, NULL, 0 };

/* The side for the platform DriverEntry found (record 0021): the I/O
   Supervisor side under VMM (tasks 5.3 and 5.4; record 0034, question
   666), in the x86 image built with RDCUMS_WD_IOS; the virtual SCSI port
   under NT (task 5.2; record 0029, section 11, question 658), in an x86
   image; the log side for every other answer, under NT in an amd64 image
   and when the platform is not sure. Under NT the front end is installed
   only where no storage driver is found, NT 3.1 to 4.0 (task 5.1), so NT
   is not asked its version. */
static const RDCUMS_WD_SIDE *WdSideFor(int vmm, int nt, PUNICODE_STRING Path)
{
#if defined(RDCUMS_WD_IOS)
    const RDCUMS_WD_SIDE *ios;

    if (vmm && (ios = RdcuMsIvSide(WdDriverObject, Path != NULL ? (const unsigned short *)Path->Buffer : NULL,
                                   Path != NULL ? (unsigned int)Path->Length : 0U)) != NULL) {
        return ios;
    }
#else
    (void)vmm;
    (void)Path;
#endif
#if !defined(_WIN64)
    if (nt && !vmm) {
        return &RdcuMsNtSide;
    }
#endif
    (void)nt;
    return &WdLogSide;
}

const RDCUMS_WD_SIDE *RdcuMsWdSide(void)
{
    return WdSideNow;
}

void RdcuMsWdRescan(PVOID Fe)
{
    WD_DEV *d = (WD_DEV *)Fe;
#if defined(RDCUMS_WD_BOOT)
    if (WdBootReserved(d)) {
        return;
    }
#endif

    IoInvalidateDeviceRelations(d->Pdo, BusRelations);
}

PVOID RdcuMsWdPdo(PVOID Fe)
{
    return ((WD_DEV *)Fe)->Pdo;
}

PVOID RdcuMsWdFdo(PVOID Fe)
{
    return ((WD_DEV *)Fe)->Self;
}

/* ------------------------------------------------------------------ */
/* The unit core's notices (rdcumsun.h)                               */
/* ------------------------------------------------------------------ */

/* The device whose core runs on Host, or NULL (a device with no core has
   a NULL Host, which no notice names). */
static WD_DEV *WdOfHost(RDCUCL_HOST *Host)
{
    WD_DEV *d;
    KIRQL irql;

    if (Host == NULL) {
        return NULL;
    }
    KeAcquireSpinLock(&WdListLock, &irql);
    for (d = WdList; d != NULL && d->Host != Host; d = d->Next) {
    }
    KeReleaseSpinLock(&WdListLock, irql);
    return d;
}

#if defined(RDCUMS_WD_UAS)
RDCUMS_XPORT *RdcuMsWdTransport(RDCUCL_HOST *Host)
{
    WD_DEV *d = WdOfHost(Host);

    return d != NULL ? &d->Uas.Xport : NULL;
}
#endif

void RdcuMsUnitArrived(RDCUCL_HOST *Host, RDCUMS_UNIT *Unit)
{
    WD_DEV *d = WdOfHost(Host);

    if (d == NULL) {
        return;
    }
    if (d->UnitCount >= RDCUMS_WD_UNITS) {
        /* the core attaches at most 16 (rdcumsco.c, GET MAX LUN under 16) */
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcumswd: a unit past %u not passed up\n", (unsigned)RDCUMS_WD_UNITS);
        return;
    }
    RdcuMsSetControlEx(Unit, RdcuClDevControlEx);
    d->Units[d->UnitCount++] = Unit;
    WdSideNow->Arrived(d, Unit);
}

void RdcuMsUnitLeft(RDCUCL_HOST *Host, RDCUMS_UNIT *Unit)
{
    WD_DEV *d = WdOfHost(Host);
    ULONG i;

    if (d == NULL) {
        return;
    }
    for (i = 0; i < d->UnitCount && d->Units[i] != Unit; i++) {
    }
    if (i == d->UnitCount) {
        return;
    }
    WdSideNow->Left(d, Unit);
    for (; i + 1 < d->UnitCount; i++) {
        d->Units[i] = d->Units[i + 1];
    }
    d->Units[--d->UnitCount] = NULL;
}

void RdcuMsMediumChanged(RDCUCL_HOST *Host, RDCUMS_UNIT *Unit)
{
    WD_DEV *d = WdOfHost(Host);
    ULONG i;

    if (d == NULL) {
        return;
    }
    for (i = 0; i < d->UnitCount; i++) {
        if (d->Units[i] == Unit) {
            WdSideNow->Changed(d, Unit);
            return;
        }
    }
}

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

/* A request passed down keeps its hold until it completes below: the
   release is its completion routine's, once, whether it completed inside
   IoCallDriver or later, so the removal's wait covers it (question 757).
   The pending mark carried up, as a routine that lets completion go on
   must. Context: any, at DISPATCH_LEVEL or below. */
static NTSTATUS WdForwardDone(PDEVICE_OBJECT Fdo, PIRP Irp, PVOID Ctx)
{
    (void)Fdo;
    if (Irp->PendingReturned) {
        IoMarkIrpPending(Irp);
    }
    WdRelease((WD_DEV *)Ctx);
    return STATUS_SUCCESS;
}

/* Readies a held request to go down: this driver's stack location copied
   to the next, the routine that releases the hold set on every outcome. */
static void WdForward(WD_DEV *d, PIRP Irp)
{
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, WdForwardDone, d, TRUE, TRUE, TRUE);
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
   file writes (AGENTS.md; question 634); FALSE when there is none of that
   form. */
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
    /* REG_DWORD, or the REG_BINARY of 4 bytes a Windows 9x installation
       file may write (as rdcupdmd.c reads its settings) */
    if ((kv->Type != REG_DWORD && kv->Type != REG_BINARY) || kv->DataLength != sizeof(ULONG)) {
        return FALSE;
    }
    *Value = (ULONG)kv->Data[0] | ((ULONG)kv->Data[1] << 8) | ((ULONG)kv->Data[2] << 16) |
             ((ULONG)kv->Data[3] << 24);
    return TRUE;
}

/* The values of the core's settings, each its Default where none is
   stored (the WDM host holds each to its Min and Max); NULL when there is
   no memory, and the host then takes every Default. */
static ULONG *WdSettings(WD_DEV *d, const RDCUCL_CLASS *Cls)
{
    ULONG *v;
    HANDLE key = NULL;
    BOOLEAN open;
    ULONG i;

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
        (void)ZwClose(key);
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

static void WdSetHost(WD_DEV *d, RDCUCL_HOST *Host)
{
    KIRQL irql;

    KeAcquireSpinLock(&WdListLock, &irql);
    d->Host = Host;
    KeReleaseSpinLock(&WdListLock, irql);
}

/* One table bound on the started device: Base, or the side's own around
   it; the WDM host's answer. RDCUCL_E_PARAM when no interface of the
   function matches the table (rdcuclwh.h, RDCUCL_WH_IF_MATCH) or its
   Attach refused so, the host deleted either way. Context: as WdBind. */
static RDCUCL_STATUS WdBindWith(WD_DEV *d, const RDCUCL_CLASS *Base)
{
    RDCUCL_HOST *host = NULL;
    ULONG *values;
    RDCUCL_STATUS s;
    const RDCUCL_CLASS *cls = (WdSideNow->Class != NULL) ? WdSideNow->Class(Base) : Base;

    values = WdSettings(d, cls);
    s = RdcuClWhCreate(cls, values, &host);
    if (values != NULL) {
        ExFreePool(values);
    }
    if (s != RDCUCL_OK) {
        return s;
    }
    /* known before the start, since the core's first notices come from
       inside its Attach */
    WdSetHost(d, host);
    s = RdcuClWhStart(host, d->Lower, NULL, RDCUCL_WH_IF_MATCH);
    if (s != RDCUCL_OK) {
        WdSetHost(d, NULL);
        RdcuClWhDelete(host);
    }
    return s;
}

#if defined(RDCUMS_WD_UAS)
/* The binding supplied by the bus, bounded by its returned byte count.
   Context: the start request, PASSIVE_LEVEL. No descriptor policy here. */
static BOOLEAN WdUasIds(WD_DEV *d)
{
#if defined(RDCUMS_READ_ONLY_PROBE)
    (void)d;
    return FALSE;
#else
    static const char match[] = "USB\\Class_08&SubClass_06&Prot_62";
    WCHAR local[128];
    WCHAR *ids = local;
    ULONG size = sizeof(local), got = 0, n, at, j;
    NTSTATUS s;
    BOOLEAN found = FALSE;

    s = IoGetDeviceProperty(d->Pdo, DevicePropertyCompatibleIDs, size, ids, &got);
    if (s == STATUS_BUFFER_TOO_SMALL && got != 0) {
        size = got;
        ids = (WCHAR *)ExAllocatePoolWithTag(PagedPool, size, WD_TAG);
        if (ids == NULL) {
            return FALSE;
        }
        s = IoGetDeviceProperty(d->Pdo, DevicePropertyCompatibleIDs, size, ids, &got);
    }
    if (NT_SUCCESS(s) && got <= size && got % sizeof(WCHAR) == 0) {
        n = got / sizeof(WCHAR);
        for (at = 0; at < n && ids[at] != 0; at += j + 1) {
            for (j = 0; j < n - at && ids[at + j] != 0; j++) {
            }
            if (j == n - at) {
                break;
            }
            if (j == sizeof(match) - 1) {
                ULONG k;
                for (k = 0; k < j; k++) {
                    WCHAR c = ids[at + k];
                    WCHAR m = (WCHAR)(UCHAR)match[k];
                    if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
                    if (m >= 'a' && m <= 'z') m -= 'a' - 'A';
                    if (c != m) break;
                }
                if (k == j) {
                    found = TRUE;
                    break;
                }
            }
        }
    }
    if (ids != local) ExFreePool(ids);
    return found;
#endif
}

static BOOLEAN WdPowerStart(WD_DEV *d);
static void WdPowerEnd(WD_DEV *d);
#endif

#if defined(RDCUMS_WD_IOS)
static BOOLEAN WdPdoAbsent(NTSTATUS Status, ULONG_PTR Bytes)
{
    return (BOOLEAN)(Status == STATUS_INVALID_DEVICE_REQUEST ||
                     Status == STATUS_NOT_SUPPORTED || Status == STATUS_NOT_IMPLEMENTED ||
                     Status == STATUS_INVALID_PARAMETER || (NT_SUCCESS(Status) && Bytes == 0));
}

static BOOLEAN WdPdoValid(const RDCU_MSBV_PDO *Pdo)
{
    return (BOOLEAN)(Pdo->Version == RDCU_MSBV_VERSION && Pdo->Size == sizeof(*Pdo) &&
                     Pdo->Controller != NULL && Pdo->Device != NULL && Pdo->Serial != 0);
}
#endif

#if defined(RDCUMS_WD_BOOT)
typedef struct WdBoot {
    RDCUMS_BR Route;
    WD_DEV *Device;
    RDCUMS_UNIT *Unit;
    RDCUMS_IS_REC *Record;
    const RDCUMS_IB_BOOT *Pdr;
    RDCU_MSBV_PDO Pdo;
    const RDCU_MSBV_LINK *Link;
    KEVENT Idle;
    KEVENT WorkerIdle;
    WORK_QUEUE_ITEM ShutdownWork;
    PIRP ShutdownIrp;
    BOOLEAN ShuttingDown;
    BOOLEAN Serving;
    BOOLEAN Kept;
    BOOLEAN MayHaveSelected;
    ULONG Users;
    BOOLEAN Open;
    BOOLEAN CheckingVolume;
    BOOLEAN Detaching;
} WD_BOOT;

static WD_BOOT WdBoot;
static void WdUnbind(WD_DEV *d);
static VOID WdBootRollback(PVOID Context);

static BOOLEAN WdBootReserved(const WD_DEV *d)
{
    return (BOOLEAN)(WdBoot.Device == d && WdBoot.Route.State == RDCUMS_BR_RESERVED);
}

const RDCU_MSBV_MATCH *RdcuMsWdBootMatch(const RDCUMS_IS_REC *Rec)
{
    if (WdBoot.Device == Rec->Fe && WdBoot.Unit == Rec->Unit && WdBoot.Open &&
        (WdBoot.Route.State == RDCUMS_BR_BOUND || WdBoot.Route.State == RDCUMS_BR_ACTIVE)) {
        return &WdBoot.Route.Match;
    }
    return NULL;
}

/* Called under WdListLock. The faulted route may still serve through WDM. */
static BOOLEAN WdBootProtected(void)
{
    return (BOOLEAN)(!WdBoot.Detaching && (WdBoot.ShuttingDown || WdBoot.Serving));
}

int RdcuMsWdBootKeep(const RDCUMS_IS_REC *Rec)
{
    KIRQL irql;
    int keep;

    KeAcquireSpinLock(&WdListLock, &irql);
    keep = Rec != NULL && WdBoot.Record == Rec && WdBootProtected();
    KeReleaseSpinLock(&WdListLock, irql);
    return keep;
}

int RdcuMsWdBootDcb(RDCUMS_IS_REC *Rec, const RDCUMS_IB_BOOT *Boot)
{
    KIRQL irql;
    WD_DEV *d;

    KeAcquireSpinLock(&WdListLock, &irql);
    if (Rec == NULL || RdcuMsWdBootMatch(Rec) == NULL || WdBoot.Detaching) {
        KeReleaseSpinLock(&WdListLock, irql);
        return 0;
    }
    if (Boot != NULL) {
        Rec->BootPin = 1;
        WdBoot.Record = Rec;
        WdBoot.Pdr = Boot;
        KeReleaseSpinLock(&WdListLock, irql);
        return 1;
    }
    d = WdBoot.Device;
    if (!WdHold(d)) {
        KeReleaseSpinLock(&WdListLock, irql);
        return 0;
    }
    /* IOS cannot wait for detach inside its own DCB configuration. */
    WdBoot.Open = FALSE;
    WdBoot.Route.State = RDCUMS_BR_FAULTED;
    KeClearEvent(&WdBoot.WorkerIdle);
    KeReleaseSpinLock(&WdListLock, irql);
    ExInitializeWorkItem(&WdBoot.ShutdownWork, WdBootRollback, d);
    ExQueueWorkItem(&WdBoot.ShutdownWork, DelayedWorkQueue);
    return 0;
}

void RdcuMsWdBootVolume(const RDCUMS_IS_REC *Rec, const void *Physical,
                       const void *Logical, const void *Owner,
                       unsigned int Drive, unsigned int Designator, ULONG Partition)
{
    KIRQL irql;
    RDCUMS_BR route;
    const RDCU_MSBV_LINK *link;
    int active;

    KeAcquireSpinLock(&WdListLock, &irql);
    if (RdcuMsWdBootMatch(Rec) == NULL || WdBoot.CheckingVolume ||
        WdBoot.Route.State != RDCUMS_BR_BOUND) {
        KeReleaseSpinLock(&WdListLock, irql);
        return;
    }
    WdBoot.CheckingVolume = TRUE;
    route = WdBoot.Route;
    link = WdBoot.Link;
    KeReleaseSpinLock(&WdListLock, irql);
    active = RdcuMsBrVolume(&route, link, Physical, Logical, Owner,
                           Drive, Designator, Partition);
    KeAcquireSpinLock(&WdListLock, &irql);
    if (active && WdBoot.Route.State == RDCUMS_BR_BOUND && RdcuMsWdBootMatch(Rec) != NULL) {
        WdBoot.Route.State = RDCUMS_BR_ACTIVE;
        RdcuMsBrLine(&route.Match, RDCUMS_BR_IOS_ACTIVE, RdcuMsBkByte);
    }
    WdBoot.CheckingVolume = FALSE;
    KeReleaseSpinLock(&WdListLock, irql);
}

typedef struct WdBootIo {
    WD_BOOT *Boot;
    const RDCU_MSBV_REQUEST *Request;
    ULONG Result;
} WD_BOOT_IO;

/* Work on the instance's executor. Use a separate buffer: a kept
   transport must never retain the VxD caller's address. */
static void WdBootWork(RDCUCL_INST *Inst, PVOID Context)
{
    WD_BOOT_IO *io = (WD_BOOT_IO *)Context;
    const RDCU_MSBV_REQUEST *r = io->Request;
    RDCUMS_REQ req;
    UCHAR sense[18];

    RtlZeroMemory(&req, sizeof(req));
    req.Unit = io->Boot->Unit;
    req.Sense = sense;
    req.SenseRoom = sizeof(sense);
    if (r->Operation == RDCU_MSBV_FLUSH) {
        /* Use the device's result. The ordinary disk flush can translate
           some refusals to GOOD, which is insufficient for the handoff. */
        req.Flags = RDCUMS_RQ_QUIET;
        req.CdbLength = (UCHAR)RdcuScmdSyncCache10(req.Cdb, 0, 0, 0);
        RdcuMsExecute((RDCUMS_INST *)Inst, &req);
        if (req.Status == RDCUMS_S_SUCCESS) {
            io->Result = RDCU_MSBV_ACCEPTED;
        } else if ((req.Status & 0x3FU) == RDCUMS_S_KEPT) {
            io->Boot->Kept = TRUE;
        }
        return;
    }
    /* The core splits at its command limit. Only bound the bounce buffer. */
    if (r->Bytes > 0x10000UL) {
        return;
    }
    req.Data = ExAllocatePoolWithTag(NonPagedPool, r->Bytes, WD_TAG);
    if (req.Data == NULL) {
        return;
    }
    req.DataLength = r->Bytes;
    req.Direction = (UCHAR)((r->Operation == RDCU_MSBV_WRITE) ? RDCUMS_DIR_OUT : RDCUMS_DIR_IN);
    req.CdbLength = (UCHAR)RdcuScmdReadWrite(req.Cdb,
        req.Direction == RDCUMS_DIR_OUT ? RDCU_SCMD_WRITE : RDCU_SCMD_READ,
        r->LbaHigh == 0 && r->Blocks <= 0xFFFFUL &&
        r->LbaLow + r->Blocks - 1 >= r->LbaLow ? 10 : 16,
        r->LbaHigh, r->LbaLow, r->Blocks);
    if (req.Direction == RDCUMS_DIR_OUT) {
        RtlCopyMemory(req.Data, r->Buffer, r->Bytes);
    }
    RdcuMsExecute((RDCUMS_INST *)Inst, &req);
    if (req.Status == RDCUMS_S_SUCCESS && req.Transferred == r->Bytes) {
        if (req.Direction == RDCUMS_DIR_IN) {
            RtlCopyMemory(r->Buffer, req.Data, r->Bytes);
        }
        io->Result = RDCU_MSBV_ACCEPTED;
    }
    if ((req.Status & 0x3FU) == RDCUMS_S_KEPT) {
        io->Boot->Kept = TRUE;
    } else {
        ExFreePool(req.Data);
    }
}

static ULONG RDCU_MSBV_CALL WdBootService(void *Context, const RDCU_MSBV_REQUEST *Request)
{
    WD_BOOT *b = (WD_BOOT *)Context;
    WD_BOOT_IO io;
    KIRQL irql;
    RDCUCL_HOST *host;

    if (Request == NULL || KeGetCurrentIrql() != PASSIVE_LEVEL) {
        return RDCU_MSBV_REFUSED;
    }
    if (Request->Operation != RDCU_MSBV_FLUSH &&
        ((Request->Operation != RDCU_MSBV_READ && Request->Operation != RDCU_MSBV_WRITE) ||
         Request->Buffer == NULL || Request->Blocks == 0 || Request->Blocks > 0x7FFFFFUL ||
         Request->Bytes != Request->Blocks * 512UL ||
         (Request->LbaHigh == 0xFFFFFFFFUL &&
          Request->LbaLow + Request->Blocks - 1UL < Request->LbaLow))) {
        return RDCU_MSBV_REFUSED;
    }
    KeAcquireSpinLock(&WdListLock, &irql);
    if (!b->Open) {
        KeReleaseSpinLock(&WdListLock, irql);
        return RDCU_MSBV_REFUSED;
    }
    if (b->Users++ == 0) {
        KeClearEvent(&b->Idle);
    }
    host = b->Device->Host;
    KeReleaseSpinLock(&WdListLock, irql);
    io.Boot = b;
    io.Request = Request;
    io.Result = RDCU_MSBV_REFUSED;
    (void)RdcuClWhCall(host, WdBootWork, &io);
    KeAcquireSpinLock(&WdListLock, &irql);
    if (--b->Users == 0) {
        (void)KeSetEvent(&b->Idle, IO_NO_INCREMENT, FALSE);
    }
    KeReleaseSpinLock(&WdListLock, irql);
    return io.Result;
}

static void WdBootFind(RDCUCL_INST *Inst, PVOID Context)
{
    WD_BOOT *b = (WD_BOOT *)Context;
    WD_DEV *d = b->Device;
    ULONG i;

    (void)Inst;
    if (d->UnitCount != 1) {
        return;
    }
    for (i = 0; i < d->UnitCount; i++) {
        RDCUMS_UNIT_INFO info;
        RdcuMsUnitInfo(d->Units[i], &info);
        if (info.Number == b->Route.Match.Lun && info.Protocol == 0x50 && info.Type == 0 &&
            !info.Removable && info.MediumReady && !info.Gone && info.BlockSize == 512 &&
            (info.LastLbaHigh > b->Route.Match.LbaHigh ||
             (info.LastLbaHigh == b->Route.Match.LbaHigh && info.LastLbaLow >= b->Route.Match.LbaLow))) {
            b->Unit = d->Units[i];
            break;
        }
    }
}

static int WdBootOpen(void *Context, const RDCU_MSBV_MATCH *Match)
{
    WD_BOOT *b = (WD_BOOT *)Context;
    KIRQL irql;

    RDCUCL_STATUS status;

    /* IOS's logical DCB carries a 32-bit partition start. */
    if (Match->LbaHigh != 0) {
        return 0;
    }
    /* Even E_PARAM can be an interface mismatch after the URB adapter
       selected the configuration. */
    b->MayHaveSelected = TRUE;
    status = WdBindWith(b->Device, &RdcuMsClass);
    if (status == RDCUCL_E_KEPT || status == RDCUCL_E_FAILED) {
        b->Kept = TRUE;
    }
    if (status != RDCUCL_OK ||
        RdcuClWhCall(b->Device->Host, WdBootFind, b) != RDCUCL_OK ||
        b->Unit == NULL || !RdcuMsIsBootUnitReady(b->Device, b->Unit)) {
        return 0;
    }
    KeAcquireSpinLock(&WdListLock, &irql);
    b->Open = TRUE;
    KeReleaseSpinLock(&WdListLock, irql);
    return 1;
}

static int WdBootClose(void *Context)
{
    WD_BOOT *b = (WD_BOOT *)Context;
    struct _URB_SELECT_CONFIGURATION urb;
    KEVENT done;
    IO_STATUS_BLOCK reply;
    PIRP irp;
    NTSTATUS status;

    WdUnbind(b->Device);
    b->Unit = NULL;
    if (b->Kept) {
        return 0;
    }
    if (!b->MayHaveSelected) {
        return 1;
    }
    /* The local URB adapter closes its slots. A NULL select also releases
       the bus configuration and its pipe handles before Resume(0). */
    RtlZeroMemory(&urb, sizeof(urb));
    urb.Hdr.Length = sizeof(urb);
    urb.Hdr.Function = URB_FUNCTION_SELECT_CONFIGURATION;
    KeInitializeEvent(&done, NotificationEvent, FALSE);
    irp = IoBuildDeviceIoControlRequest(IOCTL_INTERNAL_USB_SUBMIT_URB, b->Device->Lower,
                                       NULL, 0, NULL, 0, TRUE, &done, &reply);
    if (irp == NULL) {
        return 0;
    }
    IoGetNextIrpStackLocation(irp)->Parameters.Others.Argument1 = &urb;
    status = IoCallDriver(b->Device->Lower, irp);
    if (status == STATUS_PENDING) {
        (void)KeWaitForSingleObject(&done, Executive, KernelMode, FALSE, NULL);
        status = reply.Status;
    }
    b->MayHaveSelected = FALSE;
    return NT_SUCCESS(status) && USBD_SUCCESS(urb.Hdr.Status);
}

static ULONG WdBootBind(WD_DEV *d)
{
    const RDCU_MSBV_LINK *link;
    RDCU_MSBV_PDO pdo;
    IO_STATUS_BLOCK reply;
    KEVENT done;
    PIRP irp;
    NTSTATUS s;
    KIRQL irql;
    ULONG answer;

#if defined(RDCUMS_READ_ONLY_PROBE)
    if (d != NULL) {
        return RDCU_MSBV_NOT_OURS;
    }
#endif
    if (!RdcuMsIvIsBootSide(WdSideNow) || (link = RdcuMsBkLink()) == NULL) {
        return RDCU_MSBV_NOT_OURS;
    }
    RtlZeroMemory(&pdo, sizeof(pdo));
    RtlZeroMemory(&reply, sizeof(reply));
    KeInitializeEvent(&done, NotificationEvent, FALSE);
    irp = IoBuildDeviceIoControlRequest(RDCU_MSBV_PDO_IOCTL, d->Lower, NULL, 0,
                                        &pdo, sizeof(pdo), TRUE, &done, &reply);
    if (irp == NULL) {
        return RDCU_MSBV_REFUSED;
    }
    s = IoCallDriver(d->Lower, irp);
    if (s == STATUS_PENDING) {
        (void)KeWaitForSingleObject(&done, Executive, KernelMode, FALSE, NULL);
        s = reply.Status;
    }
    if (WdPdoAbsent(s, reply.Information)) {
        return RDCU_MSBV_NOT_OURS;
    }
    if (!NT_SUCCESS(s) || reply.Information != sizeof(pdo) || !WdPdoValid(&pdo)) {
        return RDCU_MSBV_REFUSED;
    }
    KeAcquireSpinLock(&WdListLock, &irql);
    if (WdBoot.Device != NULL || WdBoot.Route.State != RDCUMS_BR_NONE) {
        answer = RDCU_MSBV_REFUSED;
        if (WdBoot.Pdo.Controller != pdo.Controller || WdBoot.Pdo.Device != pdo.Device ||
            WdBoot.Pdo.Serial != pdo.Serial) {
            answer = RDCU_MSBV_NOT_OURS;
        }
        KeReleaseSpinLock(&WdListLock, irql);
        return answer;
    }
    WdBoot.Device = d;
    WdBoot.Pdo = pdo;
    WdBoot.Link = link;
    KeInitializeEvent(&WdBoot.Idle, NotificationEvent, TRUE);
    KeInitializeEvent(&WdBoot.WorkerIdle, NotificationEvent, TRUE);
    KeReleaseSpinLock(&WdListLock, irql);
    answer = RdcuMsBrBind(&WdBoot.Route, link, &pdo, WdBootOpen, WdBootClose, WdBootService, &WdBoot);
    if (answer != RDCU_MSBV_ACCEPTED) {
        KeAcquireSpinLock(&WdListLock, &irql);
        WdBoot.Device = NULL;
        KeReleaseSpinLock(&WdListLock, irql);
    } else {
        RdcuMsWdRescan(d);
    }
    return answer;
}

static ULONG RDCU_MSBV_CALL WdBootFlush(void *Context, const RDCU_MSBV_REQUEST *Request)
{
    WD_BOOT *b = (WD_BOOT *)Context;
    WD_BOOT_IO io;

    io.Boot = b;
    io.Request = Request;
    io.Result = RDCU_MSBV_REFUSED;
    if (RdcuClWhCall(b->Device->Host, WdBootWork, &io) != RDCUCL_OK) {
        return RDCU_MSBV_REFUSED;
    }
    return io.Result;
}

/* The worker and removal serialize access to the host. A removal
   that wins before Reverse prevents the ownership change. */
static BOOLEAN WdBootLive(const WD_BOOT *b)
{
    KIRQL irql;
    BOOLEAN live;

    KeAcquireSpinLock(&WdListLock, &irql);
    live = (BOOLEAN)!b->Detaching;
    KeReleaseSpinLock(&WdListLock, irql);
    return live;
}

static VOID WdBootRollback(PVOID Context)
{
    WD_DEV *d = (WD_DEV *)Context;
    WD_BOOT *b = &WdBoot;

    if (WdBootLive(b) && WdBootClose(b) && WdBootLive(b) &&
        b->Link->Resume(&b->Route.Match, 0, NULL, NULL) == RDCU_MSBV_ACCEPTED) {
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcumswd: IOS boot extension missing, previous owner restored\n");
    } else {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcumswd: IOS boot extension missing, owner restoration unconfirmed\n");
    }
    WdRelease(d);
    (void)KeSetEvent(&b->WorkerIdle, IO_NO_INCREMENT, FALSE);
}

static void WdBootDetach(WD_DEV *d)
{
    KIRQL irql;

    KeAcquireSpinLock(&WdListLock, &irql);
    if (WdBoot.Device != d) {
        KeReleaseSpinLock(&WdListLock, irql);
        return;
    }
    WdBoot.Detaching = TRUE;
    WdBoot.Open = FALSE;
    KeReleaseSpinLock(&WdListLock, irql);
    (void)KeWaitForSingleObject(&WdBoot.WorkerIdle, Executive, KernelMode, FALSE, NULL);
    (void)KeWaitForSingleObject(&WdBoot.Idle, Executive, KernelMode, FALSE, NULL);
    KeAcquireSpinLock(&WdListLock, &irql);
    WdBoot.Route.State = RDCUMS_BR_FAULTED;
    WdBoot.ShuttingDown = FALSE;
    WdBoot.Serving = FALSE;
    WdBoot.Unit = NULL;
    WdBoot.Device = NULL;
    KeReleaseSpinLock(&WdListLock, irql);
}

/* Runs after the lower S5 request, while NTKERN and its workers can still
   finish I/O. The PDR holds fresh IOS requests until the outcome is known. */
static VOID WdBootShutdown(PVOID Context)
{
    WD_BOOT *b = (WD_BOOT *)Context;
    WD_DEV *d = b->Device;
    PIRP irp = b->ShutdownIrp;
    const RDCUMS_IB_BOOT *pdr = b->Pdr;
    RDCU_MSBV_SERVICE service = NULL;
    void *context = NULL;
    KIRQL irql;
    ULONG n;
    int idle = 0;
    LARGE_INTEGER tick;

    int draining;
    int held = 0;
    RDCUCL_DEV *dev = RdcuClWhDev(d->Host);

    KeAcquireSpinLock(&WdListLock, &irql);
    draining = pdr != NULL && !b->Detaching && RdcuMsBrDrain(&b->Route, 0);
    if (draining) {
        b->Open = FALSE;
    }
    KeReleaseSpinLock(&WdListLock, irql);
    if (draining) {
        pdr->Hold(1);
        tick.QuadPart = -100000; /* ten milliseconds */
        for (n = 0; n < 500 && WdBootLive(b); n++) {
            ULONG users;

            KeAcquireSpinLock(&WdListLock, &irql);
            users = b->Users;
            KeReleaseSpinLock(&WdListLock, irql);
            /* Hold stops new forwarding. A forwarder can move into the
               IOS counters before it leaves the PDR forwarding count. */
            if (pdr->Idle()) {
                idle = RdcuMsIsBootIdle(b->Record);
                if (idle < 0 || (idle && users == 0)) {
                    break;
                }
            }
            idle = 0;
            (void)KeDelayExecutionThread(KernelMode, FALSE, &tick);
        }
        if (idle > 0 && !b->Kept && WdBootLive(b) &&
            RdcuMsBrFlush(&b->Route, WdBootFlush, b) && WdBootLive(b)) {
            held = RdcuClAwHandoff(dev, 1) == RDCUCL_OK;
        }
        if (held && WdBootLive(b) && RdcuMsBrReverse(&b->Route, b->Link, &service, &context)) {
            pdr->Publish(&b->Route, b->Link, service, context);
        } else {
            BOOLEAN resume;

            KeAcquireSpinLock(&WdListLock, &irql);
            resume = (BOOLEAN)(!b->Detaching && b->Route.State != RDCUMS_BR_FAULTED &&
                               idle >= 0 && !b->Kept);
            KeReleaseSpinLock(&WdListLock, irql);
            if (resume && held) {
                resume = (BOOLEAN)(RdcuClAwHandoff(dev, 0) == RDCUCL_OK);
            }
            KeAcquireSpinLock(&WdListLock, &irql);
            resume = (BOOLEAN)(resume && !b->Detaching);
            b->Route.State = RDCUMS_BR_FAULTED;
            b->Open = resume;
            b->Serving = b->Open;
            b->ShuttingDown = FALSE;
            KeReleaseSpinLock(&WdListLock, irql);
            if (resume) {
                pdr->Hold(0);
            } else {
                /* Fail queued IOPs locally when safe forwarding cannot resume. */
                pdr->Publish(&b->Route, b->Link, NULL, NULL);
            }
        }
    } else {
        KeAcquireSpinLock(&WdListLock, &irql);
        b->Route.State = RDCUMS_BR_FAULTED;
        if (b->Open && !b->Detaching) {
            b->Serving = TRUE;
        }
        b->ShuttingDown = FALSE;
        KeReleaseSpinLock(&WdListLock, irql);
    }
    b->ShutdownIrp = NULL;
    /* Completion can call back into PnP. No route access follows this. */
    (void)KeSetEvent(&b->WorkerIdle, IO_NO_INCREMENT, FALSE);
    PoStartNextPowerIrp(irp);
    (void)WdComplete(irp, irp->IoStatus.Status);
    WdRelease(d);
}

static NTSTATUS WdBootS5Done(PDEVICE_OBJECT Fdo, PIRP Irp, PVOID Context)
{
    WD_DEV *d = (WD_DEV *)Context;
    KIRQL irql;

    (void)Fdo;
    KeAcquireSpinLock(&WdListLock, &irql);
    if (WdBoot.Device == d && !WdBoot.Detaching && NT_SUCCESS(Irp->IoStatus.Status) &&
        (WdBoot.Route.State == RDCUMS_BR_BOUND || WdBoot.Route.State == RDCUMS_BR_ACTIVE)) {
        WdBoot.ShutdownIrp = Irp;
        KeClearEvent(&WdBoot.WorkerIdle);
        KeReleaseSpinLock(&WdListLock, irql);
        ExInitializeWorkItem(&WdBoot.ShutdownWork, WdBootShutdown, &WdBoot);
        ExQueueWorkItem(&WdBoot.ShutdownWork, DelayedWorkQueue);
        return STATUS_MORE_PROCESSING_REQUIRED;
    }
    if (WdBoot.Device == d) {
        WdBoot.ShuttingDown = FALSE;
    }
    KeReleaseSpinLock(&WdListLock, irql);
    PoStartNextPowerIrp(Irp);
    WdRelease(d);
    return STATUS_SUCCESS;
}
#endif

/* The unit core, or the card readers' module, bound on the started
   device: each table of WdBases in turn while the one before answered
   RDCUCL_E_PARAM, so that a device no row of the unit core's matches is
   offered to the next (question 1230); any other answer ends the turn.
   Context: the start request, in the system process (rdcuclwh.h,
   RdcuClWhStart). */
static NTSTATUS WdBind(WD_DEV *d)
{
    RDCUCL_STATUS s = RDCUCL_E_PARAM;
    ULONG i;
#if defined(RDCUMS_WD_UAS)
    ULONG *values;
    RDCUCL_HOST *host = NULL;
    const RDCUCL_CLASS *cls;

#endif

#if defined(RDCUMS_WD_BOOT)
    {
        ULONG boot = WdBootBind(d);

        if (boot != RDCU_MSBV_NOT_OURS) {
            return boot == RDCU_MSBV_ACCEPTED ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
        }
    }
#endif
#if defined(RDCUMS_WD_UAS)
    if (WdUasIds(d)) {
        values = WdSettings(d, &RdcuUasClass);
        s = RdcuMsUwStart(&d->Uas, d->Lower, d->Pdo, values);
        if (values != NULL) {
            ExFreePool(values);
        }
        if (s == RDCUCL_OK) {
            if (!WdPowerStart(d)) {
                RdcuMsUwStop(&d->Uas);
                RdcuMsUwDelete(&d->Uas);
                return STATUS_INSUFFICIENT_RESOURCES;
            }
            cls = WdSideNow->Class != NULL ? WdSideNow->Class(&RdcuMsUwClass) : &RdcuMsUwClass;
            s = RdcuClWhCreate(cls, NULL, &host);
            if (s == RDCUCL_OK) {
                RdcuMsUwUnits(&d->Uas, host);
                WdSetHost(d, host);
                s = RdcuClWhStart(host, NULL, NULL, 0);
                if (s == RDCUCL_OK) {
                    RdcuClUtLog(RDCUCL_UT_INFO, "rdcumswd: UAS path bound\n");
                    return STATUS_SUCCESS;
                }
                WdSetHost(d, NULL);
                RdcuClWhDelete(host);
            }
            RdcuMsUwClose(&d->Uas);
            WdPowerEnd(d);
            RdcuMsUwStop(&d->Uas);
            RdcuMsUwDelete(&d->Uas);
            return WdStatusOf(s);
        }
        if (s != RDCUCL_E_PARAM && s != RDCUCL_E_NOT_SUPPLIED) {
            return WdStatusOf(s);
        }
    }
#endif

    for (i = 0; i < WD_BASES; i++) {
        s = WdBindWith(d, WdBases[i]);
        if (s != RDCUCL_E_PARAM) {
            break;
        }
    }
    if (s != RDCUCL_OK) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcumswd: no storage core was bound, status %d\n", (int)s);
        return WdStatusOf(s);
    }
    return STATUS_SUCCESS;
}

/* With UAS, its engine gate closed and calls drained, the engine stopped
   before the unit core, and its host deleted after the unit host (record
   0057, section 3). The core detached, its units told they leave (by its Detach), the host
   freed. Nothing when none is bound. Context: the stop or removal
   request, in the system process. */
static void WdUnbind(WD_DEV *d)
{
    RDCUCL_HOST *host = d->Host;

#if defined(RDCUMS_WD_BOOT)
    KIRQL irql;
    BOOLEAN boot;

    KeAcquireSpinLock(&WdListLock, &irql);
    boot = (BOOLEAN)(WdBoot.Device == d);
    if (boot) {
        WdBoot.Open = FALSE;
    }
    KeReleaseSpinLock(&WdListLock, irql);
    if (boot) {
        (void)KeWaitForSingleObject(&WdBoot.Idle, Executive, KernelMode, FALSE, NULL);
    }
#endif
    if (host == NULL) {
        return;
    }
#if defined(RDCUMS_WD_UAS)
    if (d->Uas.EngHost != NULL) {
        /* Close admission before draining the power worker. */
        RdcuMsUwClose(&d->Uas);
        WdPowerEnd(d);
        RdcuMsUwStop(&d->Uas);
    }
#endif
    RdcuClWhStop(host);
    WdSetHost(d, NULL);
    RdcuClWhDelete(host);
#if defined(RDCUMS_WD_UAS)
    if (d->Uas.EngHost != NULL) {
        RdcuMsUwDelete(&d->Uas);
    }
#endif
}

/* ------------------------------------------------------------------ */
/* Dispatch                                                           */
/* ------------------------------------------------------------------ */

/* A request on a device of the side's own (the NT side's port device) is
   the side's: TRUE with its status in *s. Asked first by every dispatch
   routine, since the side's devices are on this driver object beside the
   function devices. A device with no extension that the side has not
   taken is refused after it, its extension never read: the I/O Supervisor
   side's holding device, should a request reach it before the side is
   published or opened (question 1061). */
static BOOLEAN WdSideTakes(PDEVICE_OBJECT Dev, PIRP Irp, NTSTATUS *s)
{
    int taken = 0;

    if (WdSideNow == NULL || WdSideNow->Request == NULL) {
        return FALSE;
    }
    *s = (NTSTATUS)WdSideNow->Request(Dev, Irp, &taken);
    return (BOOLEAN)(taken != 0);
}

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
        (void)KeWaitForSingleObject(&done, Executive, KernelMode, FALSE, NULL);
        s = Irp->IoStatus.Status;
    }
    return s;
}

/* The removal: no request of the device admitted from here; the core
   detached (98 sends no surprise removal), the side's children that are
   left deleted, the removal passed down with no completion routine, as a
   function driver passes it, so no code of this image runs for it once the
   device is gone; then its hold and the device's own dropped and every
   request still below waited for, the drivers below able to end them at
   the removal (question 757). */
static NTSTATUS WdRemove(WD_DEV *d, PDEVICE_OBJECT Fdo, PIRP Irp)
{
    NTSTATUS s;
    KIRQL irql;
    WD_DEV **at;

    WD_P("fdo-remove unbind fdo=%08lx holds=%ld", Fdo, d->Holds);
    d->Removed = TRUE;
#if defined(RDCUMS_WD_BOOT)
    WdBootDetach(d);
#endif
    WdUnbind(d);
    WD_P("fdo-remove unbound fdo=%08lx", Fdo, 0);
    if (WdSideNow->Gone != NULL) {
        WdSideNow->Gone(d);
    }
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoSkipCurrentIrpStackLocation(Irp);
    s = IoCallDriver(d->Lower, Irp);
    WdRelease(d);
    WdRelease(d);
    WD_P("fdo-remove down fdo=%08lx status=%08lx", Fdo, s);
    (void)KeWaitForSingleObject(&d->NoHolds, Executive, KernelMode, FALSE, NULL);
    WD_P("fdo-remove no holds fdo=%08lx", Fdo, 0);
    KeAcquireSpinLock(&WdListLock, &irql);
    for (at = &WdList; *at != NULL && *at != d; at = &(*at)->Next) {
    }
    if (*at != NULL) {
        *at = d->Next;
    }
    KeReleaseSpinLock(&WdListLock, irql);
    IoDetachDevice(d->Lower);
    IoDeleteDevice(Fdo);
    return s;
}

/* The bus relations (record 0034, section 2.12): the side's children of
   the device after any relations a driver above gave, each referenced, the
   request then passed down; a side with no children leaves the request as
   it is. The answer's memory is taken before the side is asked, so that a
   child the side marks given is given. FALSE when no memory: the request
   is completed with that. */
static BOOLEAN WdRelations(WD_DEV *d, PIRP Irp)
{
    PDEVICE_RELATIONS old = (PDEVICE_RELATIONS)Irp->IoStatus.Information;
    PDEVICE_RELATIONS rel;
    PVOID kids[RDCUMS_WD_UNITS];
    ULONG have = (NT_SUCCESS(Irp->IoStatus.Status) && old != NULL) ? old->Count : 0;
    ULONG n;
    ULONG i;

#if defined(RDCUMS_WD_BOOT)
    if (WdBootReserved(d)) {
        return TRUE;
    }
#endif
    if (WdSideNow->Children == NULL) {
        return TRUE;
    }
    rel = (PDEVICE_RELATIONS)ExAllocatePoolWithTag(PagedPool, sizeof(DEVICE_RELATIONS) +
                                                   (have + RDCUMS_WD_UNITS) * sizeof(PDEVICE_OBJECT), WD_TAG);
    if (rel == NULL) {
        return FALSE;
    }
    n = (ULONG)WdSideNow->Children(d, kids, RDCUMS_WD_UNITS);
    rel->Count = 0;
    for (i = 0; i < have; i++) {
        rel->Objects[rel->Count++] = old->Objects[i];
    }
    for (i = 0; i < n; i++) {
        rel->Objects[rel->Count++] = (PDEVICE_OBJECT)kids[i];
    }
    if (old != NULL && NT_SUCCESS(Irp->IoStatus.Status)) {
        ExFreePool(old);
    }
    Irp->IoStatus.Information = (ULONG_PTR)rel;
    Irp->IoStatus.Status = STATUS_SUCCESS;
    return TRUE;
}

static NTSTATUS WdPnp(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    WD_DEV *d = (WD_DEV *)Fdo->DeviceExtension;
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS s;

    if (WdSideTakes(Fdo, Irp, &s)) {
        return s;
    }
    if (d == NULL) {
        return WdComplete(Irp, STATUS_INVALID_DEVICE_REQUEST);
    }
    if (!WdHold(d)) {
        return WdComplete(Irp, STATUS_DELETE_PENDING);
    }
    WD_P("fdo-pnp fdo=%08lx minor=%lu", Fdo, sl->MinorFunction);
#if defined(RDCUMS_WD_BOOT)
    {
        KIRQL irql;
        BOOLEAN protect, refuseQuery;

        KeAcquireSpinLock(&WdListLock, &irql);
        protect = (BOOLEAN)(WdBoot.Device == d && WdBootProtected());
        refuseQuery = (BOOLEAN)(protect || (WdBoot.Device == d && !WdBoot.Detaching &&
                       WdBoot.Route.State >= RDCUMS_BR_BOUND && WdBoot.Route.State <= RDCUMS_BR_DONE));
        KeReleaseSpinLock(&WdListLock, irql);
        if (refuseQuery && (sl->MinorFunction == IRP_MN_QUERY_STOP_DEVICE ||
                            sl->MinorFunction == IRP_MN_QUERY_REMOVE_DEVICE)) {
            WdRelease(d);
            return WdComplete(Irp, STATUS_DEVICE_BUSY);
        }
        if (protect && (sl->MinorFunction == IRP_MN_STOP_DEVICE ||
                        sl->MinorFunction == IRP_MN_REMOVE_DEVICE)) {
            WdRelease(d);
            return WdComplete(Irp, STATUS_SUCCESS);
        }
    }
#endif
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
#if defined(RDCUMS_WD_BOOT)
        WdBootDetach(d);
#endif
        WdUnbind(d);
        Irp->IoStatus.Status = STATUS_SUCCESS;
        break;

    case IRP_MN_QUERY_STOP_DEVICE:
    case IRP_MN_CANCEL_STOP_DEVICE:
    case IRP_MN_QUERY_REMOVE_DEVICE:
    case IRP_MN_CANCEL_REMOVE_DEVICE:
        Irp->IoStatus.Status = STATUS_SUCCESS;
        break;

    case IRP_MN_QUERY_DEVICE_RELATIONS:
        if (sl->Parameters.QueryDeviceRelations.Type == BusRelations && !WdRelations(d, Irp)) {
            s = WdComplete(Irp, STATUS_INSUFFICIENT_RESOURCES);
            WdRelease(d);
            return s;
        }
        break;

    case IRP_MN_REMOVE_DEVICE:
        return WdRemove(d, Fdo, Irp);

    default:
        break;
    }
    /* a Plug and Play request down, held until it completes */
    WdForward(d, Irp);
    return IoCallDriver(d->Lower, Irp);
}

#if defined(RDCUMS_WD_UAS)
/* Power requests are queued from any IRQL <= DISPATCH_LEVEL. Only this
   thread makes the blocking engine calls. Its queue and ending flag are
   protected independently of the engine's admission gate. */
static void WdPowerQueue(WD_POWER_JOB *job)
{
    WD_DEV *d = job->Dev;
    KIRQL irql;

    job->Next = NULL;
    KeAcquireSpinLock(&d->PowerLock, &irql);
    if (d->PowerTail != NULL) d->PowerTail->Next = job;
    else d->PowerHead = job;
    d->PowerTail = job;
    KeReleaseSpinLock(&d->PowerLock, irql);
    (void)KeSetEvent(&d->PowerEvent, IO_NO_INCREMENT, FALSE);
}

/* A wake still below must not hold stop waiting for the lower driver's
   completion. Once ending begins, complete it normally without queuing
   a resume. Its request hold keeps the device and this lock alive. */
static NTSTATUS WdPowerDone(PDEVICE_OBJECT dev, PIRP irp, PVOID ctx)
{
    WD_POWER_JOB *job = (WD_POWER_JOB *)ctx;
    WD_DEV *d = job->Dev;
    KIRQL irql;
    BOOLEAN take;

    KeAcquireSpinLock(&d->PowerLock, &irql);
    take = (BOOLEAN)(d->PowerRunning && !d->PowerEnding && job->Epoch == d->PowerEpoch);
    if (take) {
        job->LowerOk = (BOOLEAN)NT_SUCCESS(irp->IoStatus.Status);
        job->Irp = NULL;
        d->PowerJobs++;
        job->Next = NULL;
        if (d->PowerTail != NULL) d->PowerTail->Next = job;
        else d->PowerHead = job;
        d->PowerTail = job;
    }
    KeReleaseSpinLock(&d->PowerLock, irql);
    if (take) {
        (void)KeSetEvent(&d->PowerEvent, IO_NO_INCREMENT, FALSE);
        PoStartNextPowerIrp(irp);
        if (irp->PendingReturned) IoMarkIrpPending(irp);
        return STATUS_SUCCESS;
    }
    ExFreePool(job);
    PoStartNextPowerIrp(irp);
    return WdForwardDone(dev, irp, d);
}

static VOID WdPowerThread(PVOID ctx)
{
    WD_DEV *d = (WD_DEV *)ctx;
    WD_POWER_JOB *job;
    KIRQL irql;
    BOOLEAN ending;
    ULONG answer;

    for (;;) {
        (void)KeWaitForSingleObject(&d->PowerEvent, Executive, KernelMode, FALSE, NULL);
        for (;;) {
            KeAcquireSpinLock(&d->PowerLock, &irql);
            job = d->PowerHead;
            if (job != NULL) {
                d->PowerHead = job->Next;
                if (d->PowerHead == NULL) d->PowerTail = NULL;
            }
            KeReleaseSpinLock(&d->PowerLock, irql);
            if (job == NULL) break;
            if (RdcuMsUwEnter(&d->Uas) != NULL) {
                if (job->Wake) {
                    if (job->LowerOk && d->Asleep && !d->Shutdown) {
                        d->Asleep = FALSE;
                        (void)RdcuClWhPowerWake(d->Uas.EngHost, &d->BusPower);
                    }
                } else {
                    if (IoGetCurrentIrpStackLocation(job->Irp)->Parameters.Power.State.SystemState == PowerSystemShutdown)
                        d->Shutdown = TRUE;
                    if (!d->Asleep && RdcuClWhSuspend(d->Uas.EngHost, &answer) == RDCUCL_OK) {
                        RdcuClWhPowerDeclare(d->Uas.EngHost, &d->BusPower, answer);
                        d->Asleep = TRUE;
                    }
                }
                RdcuMsUwLeave(&d->Uas);
            }
            if (job->Wake) {
                WdRelease(d);
            } else {
                PoStartNextPowerIrp(job->Irp);
                WdForward(d, job->Irp);
                (void)PoCallDriver(d->Lower, job->Irp);
            }
            ExFreePool(job);
            KeAcquireSpinLock(&d->PowerLock, &irql);
            d->PowerJobs--;
            KeReleaseSpinLock(&d->PowerLock, irql);
        }
        KeAcquireSpinLock(&d->PowerLock, &irql);
        ending = (BOOLEAN)(d->PowerEnding && d->PowerJobs == 0);
        KeReleaseSpinLock(&d->PowerLock, irql);
        if (ending) break;
    }
    RdcuClWhPowerWithdraw(d->Uas.EngHost, &d->BusPower);
    (void)KeSetEvent(&d->PowerEnded, IO_NO_INCREMENT, FALSE);
    (void)PsTerminateSystemThread(STATUS_SUCCESS);
}

/* Start/stop use the host's thread lifetime rule, including the WDM 1.0
   event and pause route. The adapter already pins the image for the
   session before this thread is created. Context: system process. */
static BOOLEAN WdPowerStart(WD_DEV *d)
{
    HANDLE h;
    KIRQL irql;

    KeAcquireSpinLock(&d->PowerLock, &irql);
    d->PowerEpoch++;
    KeReleaseSpinLock(&d->PowerLock, irql);
    KeInitializeEvent(&d->PowerEvent, SynchronizationEvent, FALSE);
    KeInitializeEvent(&d->PowerEnded, NotificationEvent, FALSE);
    d->PowerHead = d->PowerTail = NULL;
    d->PowerJobs = 0;
    RdcuClUtSet(&d->BusPower, 0, sizeof(d->BusPower));
    d->PowerEnding = d->Asleep = d->Shutdown = FALSE;
    d->PowerObject = NULL;
    d->PowerHandle = NULL;
    d->PowerJoin = (BOOLEAN)(RdcuPlatIsNt() && IoIsWdmVersionAvailable(1, 0x10));
    if (!NT_SUCCESS(PsCreateSystemThread(&h, THREAD_ALL_ACCESS, NULL, NULL, NULL, WdPowerThread, d)))
        return FALSE;
    if (NT_SUCCESS(ObReferenceObjectByHandle(h, THREAD_ALL_ACCESS, NULL, KernelMode, &d->PowerObject, NULL)))
        (void)ZwClose(h);
    else d->PowerHandle = h;
    KeAcquireSpinLock(&d->PowerLock, &irql);
    d->PowerRunning = TRUE;
    KeReleaseSpinLock(&d->PowerLock, irql);
    return TRUE;
}

static void WdPowerEnd(WD_DEV *d)
{
    KIRQL irql;
    LARGE_INTEGER pause;

    /* Only the serialised start/stop paths write PowerRunning. */
    if (!d->PowerRunning) return;
    KeAcquireSpinLock(&d->PowerLock, &irql);
    d->PowerEnding = TRUE;
    KeReleaseSpinLock(&d->PowerLock, irql);
    (void)KeSetEvent(&d->PowerEvent, IO_NO_INCREMENT, FALSE);
    (void)KeWaitForSingleObject(&d->PowerEnded, Executive, KernelMode, FALSE, NULL);
    if (d->PowerJoin) {
        if (d->PowerObject != NULL)
            (void)KeWaitForSingleObject(d->PowerObject, Executive, KernelMode, FALSE, NULL);
        else (void)ZwWaitForSingleObject(d->PowerHandle, FALSE, NULL);
    } else {
        pause.QuadPart = -100000;
        (void)KeDelayExecutionThread(KernelMode, FALSE, &pause);
    }
    if (d->PowerObject != NULL) ObDereferenceObject(d->PowerObject);
    else (void)ZwClose(d->PowerHandle);
    d->PowerObject = NULL;
    d->PowerHandle = NULL;
    KeAcquireSpinLock(&d->PowerLock, &irql);
    d->PowerRunning = FALSE;
    KeReleaseSpinLock(&d->PowerLock, irql);
}
#endif

static NTSTATUS WdPower(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    WD_DEV *d = (WD_DEV *)Fdo->DeviceExtension;
    NTSTATUS s;

    if (WdSideTakes(Fdo, Irp, &s)) {
        return s;
    }
    if (d == NULL) {
        PoStartNextPowerIrp(Irp);
        return WdComplete(Irp, STATUS_INVALID_DEVICE_REQUEST);
    }
    if (!WdHold(d)) {
        PoStartNextPowerIrp(Irp);
        return WdComplete(Irp, STATUS_DELETE_PENDING);
    }
#if defined(RDCUMS_WD_BOOT)
    {
        PIO_STACK_LOCATION boot = IoGetCurrentIrpStackLocation(Irp);
        KIRQL irql;
        BOOLEAN protect, shutdown;

        KeAcquireSpinLock(&WdListLock, &irql);
        protect = (BOOLEAN)(WdBoot.Device == d && WdBootProtected());
        shutdown = (BOOLEAN)(boot->MinorFunction == IRP_MN_SET_POWER &&
            boot->Parameters.Power.Type == SystemPowerState &&
            boot->Parameters.Power.State.SystemState == PowerSystemShutdown &&
            WdBoot.Device == d && !WdBoot.Detaching && !protect && WdBoot.Pdr != NULL &&
            (WdBoot.Route.State == RDCUMS_BR_BOUND || WdBoot.Route.State == RDCUMS_BR_ACTIVE));
        if (shutdown) {
            WdBoot.ShuttingDown = TRUE;
        }
        KeReleaseSpinLock(&WdListLock, irql);
        if (protect && boot->MinorFunction == IRP_MN_SET_POWER &&
            boot->Parameters.Power.Type == DevicePowerState &&
            boot->Parameters.Power.State.DeviceState > PowerDeviceD0) {
            PoStartNextPowerIrp(Irp);
            WdRelease(d);
            return WdComplete(Irp, STATUS_SUCCESS);
        }
        if (shutdown) {
            IoMarkIrpPending(Irp);
            IoCopyCurrentIrpStackLocationToNext(Irp);
            IoSetCompletionRoutine(Irp, WdBootS5Done, d, TRUE, TRUE, TRUE);
            (void)PoCallDriver(d->Lower, Irp);
            return STATUS_PENDING;
        }
    }
#endif
#if defined(RDCUMS_WD_UAS)
    {
        PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(Irp);
        WD_POWER_JOB *job;
        KIRQL irql;
        BOOLEAN take;

        KeAcquireSpinLock(&d->PowerLock, &irql);
        take = (BOOLEAN)(d->PowerRunning && !d->PowerEnding);
        KeReleaseSpinLock(&d->PowerLock, irql);
        if (take && sl->MinorFunction == IRP_MN_SET_POWER &&
            sl->Parameters.Power.Type == SystemPowerState &&
            sl->Parameters.Power.State.SystemState >= PowerSystemWorking) {
            job = (WD_POWER_JOB *)ExAllocatePoolWithTag(NonPagedPool, sizeof(*job), WD_TAG);
            if (job == NULL) {
                PoStartNextPowerIrp(Irp);
                WdForward(d, Irp);
                return PoCallDriver(d->Lower, Irp);
            }
            KeAcquireSpinLock(&d->PowerLock, &irql);
            take = (BOOLEAN)(d->PowerRunning && !d->PowerEnding);
            if (take) {
                job->Epoch = d->PowerEpoch;
                if (sl->Parameters.Power.State.SystemState > PowerSystemWorking)
                    d->PowerJobs++;
            }
            KeReleaseSpinLock(&d->PowerLock, irql);
            if (!take) {
                ExFreePool(job);
                PoStartNextPowerIrp(Irp);
                WdForward(d, Irp);
                return PoCallDriver(d->Lower, Irp);
            }
            job->Dev = d;
            job->Irp = Irp;
            job->Wake = (BOOLEAN)(sl->Parameters.Power.State.SystemState == PowerSystemWorking);
            IoMarkIrpPending(Irp);
            if (job->Wake) {
                IoCopyCurrentIrpStackLocationToNext(Irp);
                IoSetCompletionRoutine(Irp, WdPowerDone, job, TRUE, TRUE, TRUE);
                (void)PoCallDriver(d->Lower, Irp);
            } else WdPowerQueue(job);
            return STATUS_PENDING;
        }
    }
#endif
    PoStartNextPowerIrp(Irp);
    WdForward(d, Irp);
    return PoCallDriver(d->Lower, Irp);
}

static NTSTATUS WdPassDown(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    WD_DEV *d = (WD_DEV *)Fdo->DeviceExtension;
    NTSTATUS s;

    if (WdSideTakes(Fdo, Irp, &s)) {
        return s;
    }
    if (d == NULL) {
        return WdComplete(Irp, STATUS_INVALID_DEVICE_REQUEST);
    }
    if (!WdHold(d)) {
        return WdComplete(Irp, STATUS_DELETE_PENDING);
    }
    /* system control down, held until it completes */
    WdForward(d, Irp);
    return IoCallDriver(d->Lower, Irp);
}

/* What the upper sides take (opens, controls, SRBs): the side's on a
   device of its own; refused on a function device, which no side opens. */
static NTSTATUS WdRefuse(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    NTSTATUS s;

    if (WdSideTakes(Fdo, Irp, &s)) {
        return s;
    }
    return WdComplete(Irp, STATUS_INVALID_DEVICE_REQUEST);
}

#if defined(RDCUMS_WD_IOS)
/* Only the bus PDO can identify a current publication. Keep the FDO
   alive while its stack answers, without caching the borrowed tuple. */
static NTSTATUS WdPdoDone(PDEVICE_OBJECT Fdo, PIRP Irp, PVOID Ctx)
{
    const RDCU_MSBV_PDO *pdo = (const RDCU_MSBV_PDO *)Irp->AssociatedIrp.SystemBuffer;

    if (WdPdoAbsent(Irp->IoStatus.Status, Irp->IoStatus.Information)) {
        Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    } else if (NT_SUCCESS(Irp->IoStatus.Status) &&
               (Irp->IoStatus.Information != sizeof(*pdo) || !WdPdoValid(pdo))) {
        Irp->IoStatus.Status = STATUS_DEVICE_PROTOCOL_ERROR;
    }
    if (!NT_SUCCESS(Irp->IoStatus.Status)) {
        Irp->IoStatus.Information = 0;
    }
    return WdForwardDone(Fdo, Irp, Ctx);
}

static NTSTATUS WdInternal(PDEVICE_OBJECT Fdo, PIRP Irp)
{
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(Irp);
    WD_DEV *d;
    NTSTATUS s;

    if (!RdcuMsIvIsBootSide(WdSideNow) ||
        sl->Parameters.DeviceIoControl.IoControlCode != RDCU_MSBV_PDO_IOCTL) {
        return WdRefuse(Fdo, Irp);
    }
    if (WdSideTakes(Fdo, Irp, &s)) {
        return s;
    }
    Irp->IoStatus.Information = 0;
    d = (WD_DEV *)Fdo->DeviceExtension;
    if (d == NULL || Irp->RequestorMode != KernelMode ||
        sl->Parameters.DeviceIoControl.InputBufferLength != 0 ||
        sl->Parameters.DeviceIoControl.OutputBufferLength != sizeof(RDCU_MSBV_PDO) ||
        Irp->AssociatedIrp.SystemBuffer == NULL) {
        return WdComplete(Irp, STATUS_INVALID_DEVICE_REQUEST);
    }
    if (!WdHold(d)) {
        return WdComplete(Irp, STATUS_DELETE_PENDING);
    }
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, WdPdoDone, d, TRUE, TRUE, TRUE);
    return IoCallDriver(d->Lower, Irp);
}
#endif

static NTSTATUS WdAddDevice(PDRIVER_OBJECT Driver, PDEVICE_OBJECT Pdo)
{
    PDEVICE_OBJECT fdo = NULL;
    WD_DEV *d;
    NTSTATUS s;
    KIRQL irql;
    UCHAR *b;
    ULONG n;

    s = IoCreateDevice(Driver, sizeof(WD_DEV), NULL, FILE_DEVICE_MASS_STORAGE, 0, FALSE, &fdo);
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
#if defined(RDCUMS_WD_UAS)
    KeInitializeSpinLock(&d->PowerLock);
#endif
    KeInitializeEvent(&d->NoHolds, NotificationEvent, FALSE);
    d->Lower = IoAttachDeviceToDeviceStack(fdo, Pdo);
    if (d->Lower == NULL) {
        IoDeleteDevice(fdo);
        return STATUS_NO_SUCH_DEVICE;
    }
    KeAcquireSpinLock(&WdListLock, &irql);
    d->Next = WdList;
    WdList = d;
    KeReleaseSpinLock(&WdListLock, irql);
    /* the device below's power flag, never pageable above a stack that is
       not (a filter or function driver sets the flag as the driver below
       it has it) */
    fdo->Flags |= d->Lower->Flags & DO_POWER_PAGABLE;
    fdo->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

static VOID WdUnload(PDRIVER_OBJECT Driver)
{
    (void)Driver;
#ifdef RDCU_IOTR
    RdcuIoTrStop();
#endif
}

NTSTATUS DriverEntry(PDRIVER_OBJECT Driver, PUNICODE_STRING Path)
{
    ULONG i;
    long s;

    /* the image held while anything of it can be called back (rdcuclaw.h;
       record 0031, section 14, questions 930 and 933) */
    RdcuClAwImage(Driver);
    KeInitializeSpinLock(&WdListLock);
    WdList = NULL;
#if defined(RDCUMS_WD_BOOT)
    RtlZeroMemory(&WdBoot, sizeof(WdBoot));
#endif
    WdDriverObject = Driver;
    RdcuPlatInit(Path != NULL ? (const unsigned short *)Path->Buffer : NULL,
                 Path != NULL ? (unsigned int)Path->Length : 0U);
    /* no side published while WdSideFor makes it (question 1061) */
    WdSideNow = NULL;
    WdSideNow = WdSideFor(RdcuPlatIsVmm(), RdcuPlatIsNt(), Path);
    RdcuClUtLog(RDCUCL_UT_INFO, "rdcumswd: platform facts %08lx, upper side %s\n",
                (unsigned long)RdcuPlatFacts(), WdSideNow->Name);
    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++) {
        Driver->MajorFunction[i] = WdRefuse;
    }
    Driver->MajorFunction[IRP_MJ_PNP] = WdPnp;
    Driver->MajorFunction[IRP_MJ_POWER] = WdPower;
    Driver->MajorFunction[IRP_MJ_SYSTEM_CONTROL] = WdPassDown;
#if defined(RDCUMS_WD_IOS)
    Driver->MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] = WdInternal;
#endif
    Driver->DriverExtension->AddDevice = WdAddDevice;
    Driver->DriverUnload = WdUnload;
    /* the side's own devices, made once the dispatch table stands, since a
       request may reach one as soon as it exists */
    if (WdSideNow->Begin != NULL) {
        s = WdSideNow->Begin(Driver, Path);
        if (s != 0) {
            RdcuClUtLog(RDCUCL_UT_ERR, "rdcumswd: the %s side did not begin, status %08lx\n", WdSideNow->Name,
                        (unsigned long)s);
            return (NTSTATUS)s;
        }
        if (WdSideNow->Pinned) {
            /* a device or a thread of the side's stands until the system ends */
            Driver->DriverUnload = NULL;
        }
    }
    return STATUS_SUCCESS;
}
