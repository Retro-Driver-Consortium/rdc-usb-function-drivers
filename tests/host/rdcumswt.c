/*
 * rdcumswt.c - the host test of the storage WDM front end (design record
 * 0029, section 9; question 635): src/basic/storage/rdcumswd.c over a small
 * kernel of the test's own (tests/host/mswdm), with a WDM host, a unit core
 * and a platform helper of the test's in place of rdcuclwh.c, rdcumsco.c
 * and rdcuplat.c, and a driver below of the test's; and
 * src/adapt/rdcuclwm.c, the interface a class table matches, on
 * configurations of the test's own.
 *
 * Read here: DriverEntry's table and side; AddDevice's device and its
 * failures; the start passed down first and the core bound after it, with
 * the settings read from the driver key, the interface left to the match,
 * and its failures (below, at the host's create, at its start) leaving no
 * host; the notices to the side and the units kept; the stop, the surprise
 * removal and the removal detaching before passing down; the queries and
 * cancels; another request passed down untouched; power; a request of the
 * upper sides refused; no memory left; each request passed down keeping
 * its hold until its completion releases it once, its pending mark carried
 * up, and the removal waiting for a request still below (question 757);
 * built with RDCUMS_WD_IOS (the x86 legs), the I/O Supervisor side's two
 * phases over a side of the test's, and a device with no extension
 * refused (questions 1060 and 1061).
 * The reader binding uses descriptors with the real interface matcher:
 * the ordered bases, retry only after E_PARAM, failed-host cleanup, each
 * side table selected by its base and notices from the reader's Attach
 * (record 0022, section 15; question 1230).
 * Not read: a second thread, the stacks' own answers, the real host and
 * core (their own suites).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wdm.h>
#include "rdcuclwh.h"
#include "rdcuclwm.h"
#include "rdcusjcf.h"
#include "rdcumswd.h"
#if defined(RDCUMS_WD_IOS)
#include "rdcumsbl.h"
extern const RDCU_MSBV_DESCRIPTOR RdcuMsBootSys;
#endif
#if defined(RDCUMS_WD_BOOT)
#include <usbdi.h>
#include <usbioctl.h>
#include "rdcumsbr.h"
#endif
#include "rdcuclut.h"
#include "rdcuplat.h"
#if defined(RDCUMS_WD_UAS)
#include "rdcumsuw.h"
#include "rdcuasbw.h"
static ULONG uasSelectedBytes;
static int uasMode;
static RDCUCL_STATUS uasAnswer, unitAnswer;
static RDCUMS_UW *uasGate;
static int drainCall;
static int failUnitCreate;
#endif
#if defined(RDCUMS_WD_IOS)
#include "rdcumsis.h"
#endif

NTSTATUS DriverEntry(PDRIVER_OBJECT Driver, PUNICODE_STRING Path);

static int checks;
static int failures;

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL: %s\n", what);
    }
}

/* ------------------------------------------------------------------ */
/* What happened, in order                                            */
/* ------------------------------------------------------------------ */

static char trail[2048];

static void Note(const char *what)
{
    if (strlen(trail) + strlen(what) + 2 < sizeof(trail)) {
        strcat(trail, what);
        strcat(trail, " ");
    }
}

static void Forget(void)
{
    trail[0] = 0;
}

/* ------------------------------------------------------------------ */
/* The small kernel                                                   */
/* ------------------------------------------------------------------ */

static DEVICE_OBJECT pdo;           /* the bus device */
static PIRP heldIrp;        /* a request the driver below answers later */
static int laterAnswers;    /* requests the driver below completed inside a wait */
static long allocated;      /* pool blocks and devices not freed */
static int heldLocks;
static int failCreate;
static int failAttach;
static int nextRoutines;    /* completion routines run */
static int powerStarts;
static int powerCalls;
static int detached;
static int deleted;
static int laterAtDelete;   /* laterAnswers when the device was deleted */

void KeInitializeSpinLock(KSPIN_LOCK *l)
{
    l->Held = 0;
}

void KeAcquireSpinLock(KSPIN_LOCK *l, KIRQL *irql)
{
    check(!l->Held, "a spin lock taken twice");
    l->Held = 1;
    heldLocks++;
    *irql = 0;
}

void KeReleaseSpinLock(KSPIN_LOCK *l, KIRQL irql)
{
    (void)irql;
    check(l->Held, "a spin lock released that is not held");
    l->Held = 0;
    heldLocks--;
}

void KeInitializeEvent(PKEVENT e, int type, BOOLEAN state)
{
    e->Type = type;
    e->Signalled = state;
}

LONG KeSetEvent(PKEVENT e, LONG inc, BOOLEAN wait)
{
    LONG was = e->Signalled;

    (void)inc;
    (void)wait;
    e->Signalled = 1;
    return was;
}

#if defined(RDCUMS_WD_BOOT)
static WORK_QUEUE_ITEM *bootWork;
static IRP bootBuilt;
static PKEVENT bootBuiltDone;
static IO_STATUS_BLOCK *bootBuiltReply;
static NTSTATUS bootPdoStatus;
static ULONG bootMaxXfer;
static const UCHAR *bootWriteBuffer;
static int bootQuery, bootNullSelect, bootExposed, bootPauses, bootIoBusy;
static int bootMatchUnit, bootIdleMode, bootWaits;
static int bootUrbHeld;

void KeClearEvent(PKEVENT e) { e->Signalled = 0; }
KIRQL KeGetCurrentIrql(void) { return PASSIVE_LEVEL; }

void ExInitializeWorkItem(WORK_QUEUE_ITEM *item, PKSTART_ROUTINE run, PVOID context)
{
    item->Run = run;
    item->Context = context;
}

void ExQueueWorkItem(WORK_QUEUE_ITEM *item, int queue)
{
    check(queue == DelayedWorkQueue && bootWork == NULL, "one queued boot worker");
    bootWork = item;
}

static void PumpBoot(void)
{
    WORK_QUEUE_ITEM *item = bootWork;

    bootWork = NULL;
    if (item != NULL) {
        item->Run(item->Context);
    }
}

PIRP IoBuildDeviceIoControlRequest(ULONG code, PDEVICE_OBJECT dev, PVOID in, ULONG inBytes,
                                  PVOID out, ULONG outBytes, BOOLEAN internal,
                                  PKEVENT done, IO_STATUS_BLOCK *reply)
{
    IO_STACK_LOCATION *sl;

    check(dev == &pdo && in == NULL && inBytes == 0 && internal && heldLocks == 0,
          "boot makes a synchronous internal query at work context");
    memset(&bootBuilt, 0, sizeof(bootBuilt));
    bootBuilt.Cur = MSWDM_STACK - 1;
    bootBuilt.AssociatedIrp.SystemBuffer = out;
    sl = IoGetNextIrpStackLocation(&bootBuilt);
    sl->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    sl->Parameters.DeviceIoControl.IoControlCode = code;
    sl->Parameters.DeviceIoControl.OutputBufferLength = outBytes;
    bootBuiltDone = done;
    bootBuiltReply = reply;
    return &bootBuilt;
}
#endif

#if defined(RDCUMS_WD_UAS)
static PKSTART_ROUTINE powerThread;
static PVOID powerContext;
static jmp_buf powerYield;
static int pumping, powerIrql, failPowerThread, powerRefusal, powerWdm;
static int idMode, idReads;
static int suspends, resumes, powerCallsAtSuspend;
static RDCUCL_STATUS suspendAnswer;
static void PumpPower(void)
{
    if (powerThread == NULL) return;
    pumping = 1;
    powerIrql = 0;
    if (setjmp(powerYield) == 0) powerThread(powerContext);
    pumping = 0;
}
NTSTATUS PsCreateSystemThread(HANDLE *h, ULONG access, PVOID a, PVOID b, PVOID c, PKSTART_ROUTINE fn, PVOID ctx)
{
    (void)access; (void)a; (void)b; (void)c;
    if (failPowerThread) return STATUS_INSUFFICIENT_RESOURCES;
    check(powerThread == NULL, "one power worker per device");
    powerThread = fn; powerContext = ctx;
    *h = (HANDLE)&powerThread;
    return STATUS_SUCCESS;
}
NTSTATUS PsTerminateSystemThread(NTSTATUS status)
{
    (void)status;
    powerThread = NULL;
    longjmp(powerYield, 1);
}
NTSTATUS ObReferenceObjectByHandle(HANDLE h, ULONG access, PVOID type, int mode, PVOID *obj, PVOID info)
{
    (void)access; (void)type; (void)mode; (void)info;
    if (powerRefusal) return STATUS_UNSUCCESSFUL;
    *obj = h;
    return STATUS_SUCCESS;
}
void ObDereferenceObject(PVOID obj) { (void)obj; }
BOOLEAN IoIsWdmVersionAvailable(UCHAR major, UCHAR minor)
{ (void)major; (void)minor; return (BOOLEAN)powerWdm; }
NTSTATUS ZwWaitForSingleObject(HANDLE h, BOOLEAN alertable, PVOID timeout)
{ (void)h; (void)alertable; (void)timeout; check(powerThread == NULL, "handle joined after worker exit"); return STATUS_SUCCESS; }
NTSTATUS KeDelayExecutionThread(int mode, BOOLEAN alertable, LARGE_INTEGER *delay)
{
    (void)mode;
    (void)alertable;
    check(powerThread == NULL && delay->QuadPart == -100000, "ten millisecond pause outside the power worker");
#if defined(RDCUMS_WD_BOOT)
    if (bootExposed) {
        bootPauses++;
        if (bootIdleMode == 1) {
            bootIoBusy = 0;
        }
    }
#endif
    return STATUS_SUCCESS;
}
RDCUCL_STATUS RdcuClWhSuspend(RDCUCL_HOST *host, ULONG *answer)
{
    check(pumping && powerIrql == 0 && heldLocks == 0 && uasGate != NULL && uasGate->Users == 1,
          "Suspend at work context inside engine admission");
    check(host == uasGate->EngHost, "Suspend on engine host");
    *answer = RDCUCL_SUSPEND_QUIET | RDCUCL_SUSPEND_KEEP;
    powerCallsAtSuspend = powerCalls;
    suspends++; Note("suspend"); return suspendAnswer;
}
void RdcuClWhPowerDeclare(RDCUCL_HOST *host, RDCUCL_WH_POWER *power, ULONG answer)
{
    check(host == uasGate->EngHost && pumping && heldLocks == 0,
          "declaration on the power worker outside the locks");
    check(answer == (RDCUCL_SUSPEND_QUIET | RDCUCL_SUSPEND_KEEP),
          "storage passes the engine's answer");
    check(powerCalls == powerCallsAtSuspend, "storage declares before forwarding the power-down");
    power->Declared = TRUE;
}
void RdcuClWhPowerWithdraw(RDCUCL_HOST *host, RDCUCL_WH_POWER *power)
{
    if (power->Declared) {
        check(host == uasGate->EngHost && pumping && powerIrql == 0 && heldLocks == 0,
              "storage worker withdraws before it exits and before engine stop");
        Note("withdraw");
    }
    power->Declared = FALSE;
}
RDCUCL_STATUS RdcuClWhPowerWake(RDCUCL_HOST *host, RDCUCL_WH_POWER *power)
{
    check(pumping && heldLocks == 0 && uasGate->Users == 1, "Resume counted on worker");
    check(host == uasGate->EngHost, "Resume on engine host");
    check(power->Declared, "storage wake carries the declaration");
    power->Declared = FALSE;
    resumes++; Note("resume"); return RDCUCL_OK;
}
#endif

NTSTATUS IoGetDeviceProperty(PDEVICE_OBJECT d, int prop, ULONG size, PVOID buf, PULONG got)
{
#if defined(RDCUMS_WD_UAS)
    const char *text = "usb\\class_08&subclass_06&prot_62";
    WCHAR *w = (WCHAR *)buf;
    ULONG i, off = 0, n;
    check(d == &pdo && prop == DevicePropertyCompatibleIDs, "compatible ids of the PDO");
    idReads++;
    if (idMode == 2) return STATUS_UNSUCCESSFUL;
    if (idMode == 10) text = "USB\\Class_08&SubClass_06&Prot_62extra";
    if (idMode == 0) text = "USB\\Class_08&SubClass_06&Prot_50";
    if (idMode == 3 || idMode == 8 || idMode == 9) off = 140;
    n = off + (ULONG)strlen(text) + 2;
    *got = n * sizeof(WCHAR);
    if (size < *got) return STATUS_BUFFER_TOO_SMALL;
    if (idMode == 4 || idMode == 8) return STATUS_UNSUCCESSFUL;
    if (idMode == 9) { *got += 64; return STATUS_BUFFER_TOO_SMALL; }
    for (i = 0; i < off; i++) w[i] = (WCHAR)(i == off - 1 ? 0 : 'x');
    for (i = 0; text[i] != 0; i++) w[off + i] = (WCHAR)text[i];
    w[off + i] = w[off + i + 1] = 0;
    if (idMode == 5) *got -= 2 * sizeof(WCHAR);
    if (idMode == 6) (*got)--;
    if (idMode == 7) *got = size + sizeof(WCHAR);
    return STATUS_SUCCESS;
#else
    (void)d; (void)prop; (void)size; (void)buf; (void)got;
    return STATUS_UNSUCCESSFUL;
#endif
}

static int earlyWait;

NTSTATUS KeWaitForSingleObject(PVOID o, int reason, int mode, BOOLEAN alertable, PVOID timeout)
{
    PKEVENT e = (PKEVENT)o;

    (void)reason;
    (void)mode;
    (void)alertable;
    (void)timeout;
    check(heldLocks == 0, "a wait with a spin lock held");
    if (earlyWait && timeout == NULL && !e->Signalled) {
        earlyWait = 0;
        return STATUS_UNSUCCESSFUL;
    }
#if defined(RDCUMS_WD_UAS)
    if (pumping && !e->Signalled) longjmp(powerYield, 1);
    if (!pumping && powerThread != NULL && o != (PVOID)&powerThread) PumpPower();
    if (o == (PVOID)&powerThread) return STATUS_SUCCESS;
#endif
#if defined(RDCUMS_WD_UAS)
    if (uasMode && uasGate != NULL && o == &uasGate->NoUsers) {
        check(RdcuMsUwEnter(uasGate) == NULL, "stop refuses entry while draining");
        drainCall++;
        RdcuMsUwLeave(uasGate);
    }
#endif
#if defined(RDCUMS_WD_BOOT)
    bootWaits++;
    if (!e->Signalled && bootWork != NULL) {
        PumpBoot();
    }
#endif
    if (!e->Signalled && heldIrp != NULL) {
        /* the driver below answers while the driver waits, as from
           another processor */
        PIRP h = heldIrp;
        heldIrp = NULL;
        laterAnswers++;
        IofCompleteRequest(h, 0);
    }
    check(e->Signalled, "a wait that would block on one thread");
    if (e->Type == SynchronizationEvent) {
        e->Signalled = 0;
    }
    return STATUS_SUCCESS;
}

/* The adapter is replaced by the front-end suite. */
void RdcuClAwWaitSignal(void *object)
{
    while (KeWaitForSingleObject(object, Executive, KernelMode, FALSE, NULL) != STATUS_SUCCESS) {
    }
}

LONG InterlockedIncrement(LONG *p)
{
    return ++*p;
}

LONG InterlockedDecrement(LONG *p)
{
    return --*p;
}

static int allocFail;                   /* the next allocation refused */
PVOID ExAllocatePoolWithTag(int type, ULONG n, ULONG tag)
{
    (void)type;
    (void)tag;
    if (allocFail) {
        allocFail = 0;
        return NULL;
    }
    allocated++;
    return malloc(n);
}

static int invalidations;
static PDEVICE_OBJECT invalidatedOf;
void IoInvalidateDeviceRelations(PDEVICE_OBJECT d, DEVICE_RELATION_TYPE type)
{
    check(type == BusRelations, "the bus relations invalidated");
    invalidations++;
    invalidatedOf = d;
}

void ExFreePool(PVOID p)
{
    check(p != NULL, "ExFreePool of NULL");
    allocated--;
    free(p);
}

static DRIVER_EXTENSION driverExt;
static DRIVER_OBJECT driver;
static DEVICE_OBJECT *fdo;          /* the front end's, made by AddDevice */

NTSTATUS IoCreateDevice(PDRIVER_OBJECT drv, ULONG extension, PUNICODE_STRING name, ULONG type,
                        ULONG characteristics, BOOLEAN exclusive, PDEVICE_OBJECT *out)
{
    DEVICE_OBJECT *d;

    check(drv == &driver, "IoCreateDevice: the driver");
    check(name == NULL, "IoCreateDevice: no name");
    check(type == FILE_DEVICE_MASS_STORAGE, "IoCreateDevice: a mass storage device");
    check(characteristics == 0 && !exclusive, "IoCreateDevice: no characteristics, not exclusive");
    if (failCreate) {
        *out = NULL;
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    d = (DEVICE_OBJECT *)calloc(1, sizeof(DEVICE_OBJECT));
    d->DeviceExtension = malloc(extension);
    memset(d->DeviceExtension, 0xA5, extension);     /* not zeroed, as the kit's is not promised */
    d->DriverObject = drv;
    d->DeviceType = type;
    d->Flags = DO_DEVICE_INITIALIZING;
    d->StackSize = 1;
    allocated++;
    *out = d;
    fdo = d;        /* the test's handle on the device the front end made */
    return STATUS_SUCCESS;
}

PDEVICE_OBJECT IoAttachDeviceToDeviceStack(PDEVICE_OBJECT source, PDEVICE_OBJECT target)
{
    check(target == &pdo, "the stack attached to is the bus's device");
    if (failAttach) {
        return NULL;
    }
    source->AttachedTo = target;
    return target;
}

void IoDetachDevice(PDEVICE_OBJECT target)
{
    check(target == &pdo, "IoDetachDevice of the device below");
    detached++;
    Note("detach");
}

void IoDeleteDevice(PDEVICE_OBJECT d)
{
    check(!d->Deleted, "a device deleted twice");
    d->Deleted = 1;
    deleted++;
    laterAtDelete = laterAnswers;
    Note("delete");
}

static void FreeDevice(DEVICE_OBJECT *d)
{
    if (d != NULL) {
        free(d->DeviceExtension);
        free(d);
        allocated--;
    }
}

NTSTATUS IofCallDriver(PDEVICE_OBJECT d, PIRP irp)
{
    check(irp->Cur > 0, "a call with no stack location left");
    irp->Cur--;
    return d->Below(d, irp);
}

void IofCompleteRequest(PIRP irp, int boost)
{
    IO_STACK_LOCATION *sl;

    (void)boost;
    /* as the kernel walks up: each location's pending mark read into
       PendingReturned before the routine set in it by the driver above
       runs; with no routine, the mark carried to the location above */
    while (irp->Cur < MSWDM_STACK) {
        sl = &irp->Stack[irp->Cur];
        irp->PendingReturned = (BOOLEAN)((sl->Control & SL_PENDING_RETURNED) != 0);
        irp->Cur++;
        if (sl->Routine != NULL) {
            PIO_COMPLETION_ROUTINE r = sl->Routine;
            sl->Routine = NULL;
            nextRoutines++;
            if (r(fdo, irp, sl->Context) == STATUS_MORE_PROCESSING_REQUIRED) {
                return;
            }
        } else if (irp->PendingReturned && irp->Cur < MSWDM_STACK) {
            IoMarkIrpPending(irp);
        }
    }
    irp->Completed++;
#if defined(RDCUMS_WD_BOOT)
    if (irp == &bootBuilt) {
        bootBuiltReply->Status = irp->IoStatus.Status;
        bootBuiltReply->Information = irp->IoStatus.Information;
        (void)KeSetEvent(bootBuiltDone, IO_NO_INCREMENT, FALSE);
    }
#endif
}

void PoStartNextPowerIrp(PIRP irp)
{
    (void)irp;
    powerStarts++;
}

NTSTATUS PoCallDriver(PDEVICE_OBJECT d, PIRP irp)
{
    Note("power-down");
#if defined(RDCUMS_WD_UAS)
    if (uasMode && irp->IoStatus.Information == 0x4321)
        check(irp->IoStatus.Status == (NTSTATUS)0x1234, "power status unchanged before passing below");
#endif
    powerCalls++;
    return IofCallDriver(d, irp);
}

/* The registry: the driver key's values */
typedef struct {
    const char *Name;
    ULONG Type;
    ULONG Length;
    ULONG Value;
} TEST_VALUE;

static TEST_VALUE values[4];
static int valueCount;
static int failKey;
static int keysOpen;
static int queries;

NTSTATUS IoOpenDeviceRegistryKey(PDEVICE_OBJECT d, ULONG which, ULONG access, HANDLE *key)
{
    check(d == &pdo, "the key is the bus device's");
    check(which == PLUGPLAY_REGKEY_DRIVER, "the driver key");
    check(access == KEY_READ, "read only");
    if (failKey) {
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }
    keysOpen++;
    *key = (HANDLE)&keysOpen;
    return STATUS_SUCCESS;
}

NTSTATUS ZwQueryValueKey(HANDLE key, PUNICODE_STRING name, int cls, PVOID info, ULONG length, PULONG got)
{
    char n[80];
    unsigned i;
    int v;
    PKEY_VALUE_PARTIAL_INFORMATION kv = (PKEY_VALUE_PARTIAL_INFORMATION)info;

    queries++;
    check(key == (HANDLE)&keysOpen, "a value of the key opened");
    check(cls == KeyValuePartialInformation, "the partial information");
    check(name->Length == name->MaximumLength && name->Length % 2 == 0 && name->Length / 2 < sizeof(n),
          "the value's name");
    for (i = 0; i < name->Length / 2U && i + 1 < sizeof(n); i++) {
        n[i] = (char)name->Buffer[i];
    }
    n[i] = 0;
    for (v = 0; v < valueCount; v++) {
        if (strcmp(values[v].Name, n) == 0) {
            if (length < (ULONG)offsetof(KEY_VALUE_PARTIAL_INFORMATION, Data) + values[v].Length) {
                *got = (ULONG)offsetof(KEY_VALUE_PARTIAL_INFORMATION, Data) + values[v].Length;
                return (NTSTATUS)0x80000005L;   /* STATUS_BUFFER_OVERFLOW */
            }
            kv->TitleIndex = 0;
            kv->Type = values[v].Type;
            kv->DataLength = values[v].Length;
            kv->Data[0] = (UCHAR)values[v].Value;
            if (values[v].Length >= 4) {
                kv->Data[1] = (UCHAR)(values[v].Value >> 8);
                kv->Data[2] = (UCHAR)(values[v].Value >> 16);
                kv->Data[3] = (UCHAR)(values[v].Value >> 24);
            }
            *got = (ULONG)offsetof(KEY_VALUE_PARTIAL_INFORMATION, Data) + values[v].Length;
            return STATUS_SUCCESS;
        }
    }
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS ZwClose(HANDLE h)
{
#if defined(RDCUMS_WD_UAS)
    if (h == (HANDLE)&powerThread) return STATUS_SUCCESS;
#endif
    check(h == (HANDLE)&keysOpen, "ZwClose of the key");
    keysOpen--;
    return STATUS_SUCCESS;
}

/* ------------------------------------------------------------------ */
/* The driver below                                                   */
/* ------------------------------------------------------------------ */

static NTSTATUS belowStatus;
static int belowPending;        /* answer STATUS_PENDING and complete later, inside the next wait */
static int belowCalls;
static UCHAR belowMinor;
static UCHAR belowMajor;
#if defined(RDCUMS_WD_IOS)
static ULONG belowPdoBytes;
static ULONG belowPdoSerial;
#endif
static NTSTATUS belowSaw;       /* the IRP's status as it reached the driver below */

static NTSTATUS Below(PDEVICE_OBJECT d, PIRP irp)
{
    IO_STACK_LOCATION *sl = IoGetCurrentIrpStackLocation(irp);
    char what[32];

    (void)d;
    belowCalls++;
    belowMinor = sl->MinorFunction;
    belowMajor = sl->MajorFunction;
    belowSaw = irp->IoStatus.Status;
    sprintf(what, "below:%x/%x", (unsigned)belowMajor, (unsigned)belowMinor);
    Note(what);
    if (belowStatus != STATUS_SUCCESS || sl->MajorFunction == IRP_MJ_PNP || sl->MajorFunction == IRP_MJ_POWER ||
        sl->MajorFunction == IRP_MJ_SYSTEM_CONTROL) {
        irp->IoStatus.Status = belowStatus;
    }
#if defined(RDCUMS_WD_IOS)
    if (sl->MajorFunction == IRP_MJ_INTERNAL_DEVICE_CONTROL &&
        sl->Parameters.DeviceIoControl.IoControlCode == RDCU_MSBV_PDO_IOCTL) {
        RDCU_MSBV_PDO *pdo = (RDCU_MSBV_PDO *)irp->AssociatedIrp.SystemBuffer;

        check(sl->Parameters.DeviceIoControl.InputBufferLength == 0 &&
              sl->Parameters.DeviceIoControl.OutputBufferLength == sizeof(*pdo),
              "PDO request shape preserved");
        pdo->Version = RDCU_MSBV_VERSION;
        pdo->Size = sizeof(*pdo);
        pdo->Controller = (struct RdcuCtl *)1;
        pdo->Device = (struct RdcuDev *)2;
        pdo->Serial = belowPdoSerial;
        irp->IoStatus.Status = belowStatus;
        irp->IoStatus.Information = belowPdoBytes;
#if defined(RDCUMS_WD_BOOT)
        if (irp == &bootBuilt) {
            bootQuery++;
            irp->IoStatus.Status = bootPdoStatus;
        }
#endif
    }
#endif
#if defined(RDCUMS_WD_BOOT)
    if (irp == &bootBuilt && sl->MajorFunction == IRP_MJ_INTERNAL_DEVICE_CONTROL &&
        sl->Parameters.DeviceIoControl.IoControlCode == IOCTL_INTERNAL_USB_SUBMIT_URB) {
        struct _URB_SELECT_CONFIGURATION *urb = sl->Parameters.Others.Argument1;

        check(urb != NULL && urb->Hdr.Length == sizeof(*urb) &&
              urb->Hdr.Function == URB_FUNCTION_SELECT_CONFIGURATION &&
              urb->ConfigurationDescriptor == NULL, "rollback sends a correctly shaped null select");
        bootNullSelect++;
        Note("null-select");
        irp->IoStatus.Status = STATUS_SUCCESS;
    }
#endif
    if (belowPending) {
        IoMarkIrpPending(irp);
        heldIrp = irp;
        return STATUS_PENDING;
    }
    IofCompleteRequest(irp, 0);
#if defined(RDCUMS_WD_BOOT)
    if (irp == &bootBuilt) {
        return bootBuiltReply->Status;
    }
#endif
    return belowStatus;
}

/* ------------------------------------------------------------------ */
/* The unit core, the WDM host and the platform helper of the test    */
/* ------------------------------------------------------------------ */

struct _RDCUMS_UNIT {
    UCHAR Number;
};

static RDCUMS_UNIT units[RDCUMS_WD_UNITS + 2];
static int unitsToArrive;       /* how many arrive inside the core's start */
static int arrivedNow;

void RdcuMsSetControlEx(RDCUMS_UNIT *Unit, RDCUMS_CONTROL_EX Control)
{
    (void)Unit;
    (void)Control;
}

RDCUCL_STATUS RdcuClDevControlEx(RDCUCL_DEV *dev, const UCHAR *setup,
                                 PVOID buffer, ULONG length, ULONG timeout_ms, ULONG *bytes,
                                 BOOLEAN *submitted)
{
    (void)dev;
    (void)setup;
    (void)buffer;
    (void)length;
    (void)timeout_ms;
    *bytes = 0;
    *submitted = FALSE;
    return RDCUCL_E_REFUSED;
}

void RdcuMsUnitInfo(RDCUMS_UNIT *Unit, RDCUMS_UNIT_INFO *Out)
{
    memset(Out, 0, sizeof(*Out));
    Out->Number = Unit->Number;
    Out->Type = 0;
    Out->Removable = 0x80;
    Out->MediumReady = 1;
#if defined(RDCUMS_WD_BOOT)
    if (bootMatchUnit) {
        Out->Removable = 0;
        Out->Protocol = 0x50;
        Out->BlockSize = 512;
        Out->LastLbaLow = 4096;
        Out->MaxXfer = bootMaxXfer;
    }
#endif
}

/* Binding through the real descriptor matcher (record 0022, section 15). */
static int bindingMode;
static RDCUCL_DEV_INFO bindingInfo;
static const RDCUCL_CLASS *createdTables[8];
static const RDCUCL_CLASS *askedBases[8];
static int classCalls;
static int msAttaches, rtsxAttaches, rtsxDetaches, rtsxWorks;
static RDCUCL_STATUS msAttachAnswer;

static void AttachUnits(RDCUCL_HOST *host)
{
    int i;

    for (i = 0; i < unitsToArrive; i++) {
        units[i].Number = (UCHAR)i;
        RdcuMsUnitArrived(host, &units[i]);
    }
    arrivedNow = unitsToArrive;
}

static RDCUCL_STATUS TAttach(RDCUCL_HOST *h, RDCUCL_DEV *d, ULONG n, RDCUCL_INST **i)
{
    (void)h;
    (void)d;
    (void)n;
    msAttaches++;
    if (msAttachAnswer != RDCUCL_OK) {
        return msAttachAnswer;
    }
    AttachUnits(h);
    *i = (RDCUCL_INST *)h;
    return RDCUCL_OK;
}

static void TDetach(RDCUCL_INST *i)
{
    (void)i;
}

static ULONG TWork(RDCUCL_INST *i, ULONG *nb)
{
    (void)i;
    (void)nb;
    return RDCUCL_WORK_IDLE;
}

static const RDCUCL_MATCH TMatch[] = { { RDCUCL_MATCH_CLASS, 0x08, 0, 0, 0, 0, 0 } };
static const RDCUCL_SETTING TSettings[] = {
    { "RdcUsbStorageMaxTransferKB", 0, 0, 1024 },
    { "RdcUsbStorageTestSecond", 7, 0, 100 }
};
const RDCUCL_CLASS RdcuMsClass = {
    RDCUCL_CONTRACT_VERSION, "storage", TMatch, 1, TSettings, 2,
    TAttach, TDetach, TWork, NULL, NULL, NULL, NULL, NULL, NULL
};

static RDCUCL_STATUS RAttach(RDCUCL_HOST *h, RDCUCL_DEV *d, ULONG n, RDCUCL_INST **i)
{
    (void)d;
    (void)n;
    rtsxAttaches++;
    AttachUnits(h);
    *i = (RDCUCL_INST *)h;
    return RDCUCL_OK;
}

static void RDetach(RDCUCL_INST *i)
{
    (void)i;
    rtsxDetaches++;
}

static ULONG RWork(RDCUCL_INST *i, ULONG *nb)
{
    (void)i;
    (void)nb;
    rtsxWorks++;
    return RDCUCL_WORK_IDLE;
}

static const RDCUCL_MATCH RMatch[] = {
    { RDCUCL_MATCH_CLASS | RDCUCL_MATCH_VENDOR | RDCUCL_MATCH_PRODUCT, 0xFF, 0, 0, 0, 0x0BDA, 0x0129 }
};
const RDCUCL_CLASS RdcuRtsxClass = {
    RDCUCL_CONTRACT_VERSION, "reader", RMatch, 1, NULL, 0,
    RAttach, RDetach, RWork, NULL, NULL, NULL, NULL, NULL, NULL
};

static const RDCUCL_CLASS *wantClass = &RdcuMsClass;

/* The NT side of the test (rdcumswd.h, the side under NT in an x86 image):
   its own device, its class table, its beginning and what it was given. */
#if !defined(_WIN64)
static const RDCUCL_CLASS TSideClass = {
    RDCUCL_CONTRACT_VERSION, "storage, NT side", TMatch, 1, TSettings, 2,
    TAttach, TDetach, TWork, NULL, NULL, NULL, NULL, NULL, NULL
};
static DEVICE_OBJECT sideDev;
static PVOID sideBeganWith, sideBeginPath;
static long sideBeginAnswer;
static int sideBegins;
static int sideRequests;
static int sideTaken;
static int sideArrived;
static PVOID sideLastFe;

static void TSideArrived(PVOID Fe, RDCUMS_UNIT *Unit)
{
    (void)Fe;
    (void)Unit;
    sideLastFe = Fe;
    sideArrived++;
}

static void TSideOther(PVOID Fe, RDCUMS_UNIT *Unit)
{
    (void)Fe;
    (void)Unit;
}

static long TSideBegin(PVOID Driver, PVOID Path)
{
    sideBegins++;
    sideBeganWith = Driver;
    sideBeginPath = Path;
    return sideBeginAnswer;
}

static long TSideRequest(PVOID Dev, PVOID Irp, int *Taken)
{
    sideRequests++;
    if (Dev != (PVOID)&sideDev) {
        *Taken = 0;
        return 0x5555;
    }
    *Taken = 1;
    sideTaken++;
    ((PIRP)Irp)->IoStatus.Status = 0x1234;
    return 0x1234;
}

static const RDCUCL_CLASS TSideRtsxClass = {
    RDCUCL_CONTRACT_VERSION, "reader, NT side", RMatch, 1, NULL, 0,
    RAttach, RDetach, RWork, NULL, NULL, NULL, NULL, NULL, NULL
};

static const RDCUCL_CLASS *TSideClassOf(const RDCUCL_CLASS *Base)
{
    if (classCalls < 8) {
        askedBases[classCalls] = Base;
    }
    classCalls++;
#if defined(RDCUMS_WD_UAS)
    if (Base == &RdcuMsUwClass) {
        return Base;
    }
#endif
    return Base == &RdcuRtsxClass ? &TSideRtsxClass : &TSideClass;
}

/* The side's children (record 0034, section 2.12): sideKidCount of them,
   each counted as referenced and given when the side is asked. */
static DEVICE_OBJECT sideKids[3];
static unsigned long sideKidCount;
static int childrenAsked;
static PVOID childrenOf;
static int kidRefs;
static int gones;
static PVOID goneOf;

static unsigned long TSideChildren(PVOID Fe, PVOID *Pdos, unsigned long Max)
{
    unsigned long i;

    childrenAsked++;
    childrenOf = Fe;
    for (i = 0; i < sideKidCount && i < Max; i++) {
        Pdos[i] = &sideKids[i];
        kidRefs++;
    }
    return i;
}

static void TSideGone(PVOID Fe)
{
    gones++;
    goneOf = Fe;
}

const RDCUMS_WD_SIDE RdcuMsNtSide = {
    "nt", TSideArrived, TSideOther, TSideOther, TSideBegin, TSideRequest, TSideClassOf, 1,
    TSideChildren, TSideGone
};
#endif

/* The I/O Supervisor side of the test (rdcumsis.h, RdcuMsIvSide; the x86
   image built with RDCUMS_WD_IOS): started in two phases as rdcumsiv.c's is
   (question 1060), RdcuMsIvSide making its holding device, which has no
   extension, left initializing, and the table's Begin opening it; taken
   only when iosOffered. In the first phase, before the front end has
   published the table, the test sends iosWindow's requests to the holding
   device through the driver object's table as it stands (question 1061). */
#if defined(RDCUMS_WD_IOS) && !defined(_WIN64)
static DEVICE_OBJECT iosHold;
static int iosOffered;
static int iosAsked;
static PVOID iosAskedWith;
static const unsigned short *iosAskedPath;
static unsigned int iosAskedBytes;
static int iosBegins;
static int iosBeganPublished;
static int iosRequests;
static int iosWindowSent;
static int iosWindowRefused;
static RDCUMS_WD_SIDE iosSide;      /* its entries below */

/* A request of the test's to Dev through the driver object's table. */
static NTSTATUS SendTo(PDEVICE_OBJECT Dev, PIRP p, UCHAR major, UCHAR minor)
{
    memset(p, 0, sizeof(*p));
    p->Cur = MSWDM_STACK - 1;
    p->IoStatus.Status = STATUS_NOT_SUPPORTED;
    p->Stack[p->Cur].MajorFunction = major;
    p->Stack[p->Cur].MinorFunction = minor;
    return driver.MajorFunction[major](Dev, p);
}

/* An open of Dev by its name, as the system makes one: refused while the
   device is marked initializing, else its create dispatched. */
static NTSTATUS OpenOf(PDEVICE_OBJECT Dev, PIRP p)
{
    if ((Dev->Flags & DO_DEVICE_INITIALIZING) != 0) {
        return STATUS_NO_SUCH_DEVICE;
    }
    return SendTo(Dev, p, IRP_MJ_CREATE, 0);
}

static void IosWindow(void)
{
    static const UCHAR majors[4] = { IRP_MJ_PNP, IRP_MJ_POWER, IRP_MJ_SYSTEM_CONTROL, IRP_MJ_CREATE };
    static IRP w;
    int asked = sideRequests + iosRequests;
    int i;

    for (i = 0; i < 4; i++) {
        int starts = powerStarts;
        int below = belowCalls;
        NTSTATUS s = SendTo(&iosHold, &w, majors[i], 0);

        iosWindowSent++;
        if (s == STATUS_INVALID_DEVICE_REQUEST && w.Completed == 1 && w.IoStatus.Status == STATUS_INVALID_DEVICE_REQUEST &&
            belowCalls == below && sideRequests + iosRequests == asked &&
            powerStarts == starts + (majors[i] == IRP_MJ_POWER ? 1 : 0)) {
            iosWindowRefused++;
        }
    }
}

const RDCUMS_WD_SIDE *RdcuMsIvSide(void *Driver, const unsigned short *Path, unsigned int Bytes)
{
    iosAsked++;
    iosAskedWith = Driver;
    iosAskedPath = Path;
    iosAskedBytes = Bytes;
    if (!iosOffered) {
        return NULL;
    }
    iosHold.DeviceExtension = NULL;
    iosHold.DriverObject = &driver;
    iosHold.Flags = DO_DEVICE_INITIALIZING;
    IosWindow();
    return &iosSide;
}

int RdcuMsIvIsBootSide(const RDCUMS_WD_SIDE *Side)
{
    return Side == &iosSide;
}

static long IosBegin(PVOID Driver, PVOID Path)
{
    static IRP b;

    (void)Driver;
    (void)Path;
    iosBegins++;
    iosBeganPublished = RdcuMsWdSide() == &iosSide && driver.DriverExtension->AddDevice != NULL &&
                        OpenOf(&iosHold, &b) == STATUS_NO_SUCH_DEVICE;
    iosHold.Flags &= ~DO_DEVICE_INITIALIZING;
    return 0;
}

static long IosRequest(PVOID Dev, PVOID Irp, int *Taken)
{
    PIRP p = (PIRP)Irp;

    iosRequests++;
    if (Dev != (PVOID)&iosHold) {
        *Taken = 0;
        return 0;
    }
    *Taken = 1;
    p->IoStatus.Status = STATUS_SUCCESS;
    p->Completed++;
    return STATUS_SUCCESS;
}

static RDCUMS_WD_SIDE iosSide = {
    "ios-test", TSideArrived, TSideOther, TSideOther, IosBegin, IosRequest, NULL, 0, NULL, NULL
};
#endif

struct RdcuClHost {
    int Magic;
    const RDCUCL_CLASS *Cls;
    ULONG Values[4];
    int HadValues;
    int Started;
};

static char logText[4096];

static RDCUCL_STATUS createAnswer;
static RDCUCL_STATUS startAnswer;
static int creates;
static int starts;
static int stops;
static int deletes;
static RDCUCL_HOST *lastHost;
static ULONG lastValues[4];
static int lastHadValues;
static PDEVICE_OBJECT startLower;
static const ULONG *startMask;
static ULONG startIf;
static PVOID imageGiven;            /* RdcuClAwImage's driver object (record 0031, section 14) */

void RdcuClAwImage(struct _DRIVER_OBJECT *drv)
{
    imageGiven = drv;
}

RDCUCL_STATUS RdcuClWhCreate(const RDCUCL_CLASS *cls, const ULONG *v, RDCUCL_HOST **host)
{
    RDCUCL_HOST *h;
    ULONG i;

    if (creates < 8) {
        createdTables[creates] = cls;
    }
    creates++;
    Note("create");
    check(bindingMode
#if defined(RDCUMS_WD_UAS)
          || uasMode
#endif
          || cls == wantClass, "the host is made for the side's class table, the storage core's where it has none");
#if defined(RDCUMS_WD_UAS)
    if (uasMode && failUnitCreate && cls == &RdcuMsUwClass) {
        return RDCUCL_E_NOMEM;
    }
#endif
    lastHadValues = v != NULL;
    for (i = 0; i < cls->SettingCount && v != NULL; i++) {
        lastValues[i] = v[i];
    }
    if (createAnswer != RDCUCL_OK) {
        return createAnswer;
    }
    h = (RDCUCL_HOST *)calloc(1, sizeof(*h));
    h->Magic = 0x5A;
    h->Cls = cls;
    allocated++;
    *host = h;
    lastHost = h;
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuClWhStart(RDCUCL_HOST *host, struct _DEVICE_OBJECT *lower, const ULONG *mask, ULONG ifn)
{
    int i;
    ULONG matched = 99;
    RDCUCL_INST *inst = NULL;
    RDCUCL_STATUS answer;

    starts++;
    Note("start");
    check(host->Magic == 0x5A && !host->Started, "a host made and not started");
    startLower = lower;
    startMask = mask;
    startIf = ifn;
#if defined(RDCUMS_WD_UAS)
    if (uasMode && host->Cls == &RdcuUasClass) {
        Note("engine-start");
        check(lower != NULL && ifn == RDCUCL_WH_IF_MATCH, "UAS engine matches the lower device");
        host->Started = uasAnswer == RDCUCL_OK;
        return uasAnswer;
    }
    if (uasMode && host->Cls == &RdcuMsUwClass) {
        Note("units-start");
        check(lower == NULL && ifn == 0, "UAS unit host has no lower device");
        check(powerThread != NULL, "power worker starts before the unit host");
        check(uasGate != NULL && uasGate->Inst != NULL, "engine published before unit Attach");
        if (unitAnswer != RDCUCL_OK) {
            return unitAnswer;
        }
        answer = host->Cls->Attach(host, NULL, 0, &inst);
        host->Started = answer == RDCUCL_OK;
        return answer;
    }
#endif
    if (bindingMode) {
        check(ifn == RDCUCL_WH_IF_MATCH, "binding: interface selected by the class table");
        answer = RdcuClWmMatch(host->Cls, &bindingInfo, &matched);
        if (answer != RDCUCL_OK) {
            return answer;
        }
        answer = host->Cls->Attach(host, NULL, matched, &inst);
        if (answer != RDCUCL_OK) {
            return answer;
        }
        (void)host->Cls->Work(inst, &matched);
        host->Started = 1;
        return RDCUCL_OK;
    }
    /* the core's Attach shows its units from inside the start */
    for (i = 0; i < unitsToArrive; i++) {
        units[i].Number = (UCHAR)i;
        RdcuMsUnitArrived(host, &units[i]);
    }
    arrivedNow = unitsToArrive;
    if (startAnswer != RDCUCL_OK) {
        /* an Attach that fails shows its units leaving again */
        for (i = 0; i < arrivedNow; i++) {
            RdcuMsUnitLeft(host, &units[i]);
        }
        arrivedNow = 0;
        return startAnswer;
    }
    host->Started = 1;
    return RDCUCL_OK;
}

#if defined(RDCUMS_WD_UAS)
ULONG UasWdmPolicy(PVOID context, const UCHAR *device, ULONG ceiling)
{
    const UAS_WDM_POLICY *p = (const UAS_WDM_POLICY *)context;

    check(p->Lower == startLower, "UAS policy uses the lower device");
    check(p->Pdo != NULL && p->Telemetry == NULL && device[0] == 18 && ceiling == RDCUUAS_COMMAND_MAX,
          "storage gives the shared policy its PDO and descriptor");
    return RdcuPlatIsVmm() ? 65536UL : ceiling;
}

RDCUCL_STATUS RdcuClWhStartSized(RDCUCL_HOST *host, struct _DEVICE_OBJECT *lower,
                                 const ULONG *mask, ULONG ifn,
                                 RDCUCL_AW_SIZE size, PVOID context)
{
    static const UCHAR device[18] = { 18, 1 };

    startLower = lower;
    check(host->Cls == &RdcuUasClass && size == UasWdmPolicy, "the UAS engine selects through the policy callback");
    uasSelectedBytes = size != NULL ? size(context, device, RDCUUAS_COMMAND_MAX) : 0;
    return RdcuClWhStart(host, lower, mask, ifn);
}
#endif

void RdcuClWhStop(RDCUCL_HOST *host)
{
    int i;

    stops++;
    Note("stop");
    check(host->Magic == 0x5A, "a stop of a host");
#if defined(RDCUMS_WD_UAS)
    if (uasMode && host->Cls == &RdcuUasClass) {
        Note("engine-stop");
        if (uasGate != NULL) {
            check(RdcuMsUwEnter(uasGate) == NULL, "engine stop admits no calls");
        }
        host->Started = 0;
        return;
    }
    if (uasMode && host->Cls == &RdcuMsUwClass) {
        Note("units-stop");
    }
#endif
    /* Detach tells every unit it leaves */
    for (i = 0; host->Started && i < arrivedNow; i++) {
        RdcuMsUnitLeft(host, &units[i]);
    }
    arrivedNow = 0;
    if (bindingMode && host->Started) {
        host->Cls->Detach((RDCUCL_INST *)host);
    }
    host->Started = 0;
}

void RdcuClWhDelete(RDCUCL_HOST *host)
{
    deletes++;
    Note("hostdelete");
    check(host->Magic == 0x5A && !host->Started, "a host deleted once stopped");
    if (bindingMode) {
        char before[4096];
#if !defined(_WIN64)
        int notices = sideArrived;
#endif
        strcpy(before, logText);
        RdcuMsUnitArrived(host, &units[RDCUMS_WD_UNITS]);
        check(strcmp(before, logText) == 0, "deleted host: the device host pointer already cleared");
#if !defined(_WIN64)
        check(sideArrived == notices, "deleted host: no notice reaches the side");
#endif
    }
#if defined(RDCUMS_WD_UAS)
    if (uasMode) {
        Note(host->Cls == &RdcuUasClass ? "engine-delete" : "units-delete");
    }
#endif
    host->Magic = 0;
    free(host);
    allocated--;
}

RDCUCL_INST *RdcuClWhInst(const RDCUCL_HOST *host)
{
#if defined(RDCUMS_WD_UAS)
    if (uasMode && host->Cls == &RdcuUasClass) {
        return (RDCUCL_INST *)host;
    }
#endif
    (void)host;
    return NULL;
}

RDCUCL_DEV *RdcuClWhDev(const RDCUCL_HOST *host)
{
    return (RDCUCL_DEV *)host;
}

#if defined(RDCUMS_WD_UAS)
RDCUCL_STATUS RdcuClDevInfo(RDCUCL_DEV *dev, RDCUCL_DEV_INFO *info)
{
    check(dev != NULL && ((RDCUCL_HOST *)dev)->Cls == &RdcuUasClass,
          "descriptor read from the engine host");
    memset(info, 0, sizeof(*info));
    info->Device[8] = 0x34;
    info->Device[9] = 0x12;
    info->Device[10] = 0x78;
    info->Device[11] = 0x56;
    return RDCUCL_OK;
}
#endif

BOOLEAN RdcuClLogLine(const char *text)
{
    if (strlen(logText) + strlen(text) + 2 < sizeof(logText)) {
        strcat(logText, text);
        strcat(logText, "\n");
    }
    return TRUE;
}

static const unsigned short *platPath;
static unsigned int platBytes;
static int platVmm;
static int platNt;

void __stdcall RdcuPlatInit(const unsigned short *path, unsigned int bytes)
{
    platPath = path;
    platBytes = bytes;
}

int __stdcall RdcuPlatIsVmm(void)
{
    return platVmm;
}

int __stdcall RdcuPlatIsNt(void)
{
    return platNt;
}

unsigned long __stdcall RdcuPlatFacts(void)
{
    return 0x00010203UL;
}

/* ------------------------------------------------------------------ */
/* Requests                                                           */
/* ------------------------------------------------------------------ */

static IRP irp;
static IRP irp2;            /* a second request, held below while irp goes */

static NTSTATUS SendOn(PIRP p, UCHAR major, UCHAR minor)
{
    memset(p, 0, sizeof(*p));
    p->Cur = MSWDM_STACK - 1;
    p->IoStatus.Status = STATUS_NOT_SUPPORTED;      /* as a PnP request arrives */
    p->Stack[p->Cur].MajorFunction = major;
    p->Stack[p->Cur].MinorFunction = minor;
    return driver.MajorFunction[major](fdo, p);
}

static NTSTATUS Send(UCHAR major, UCHAR minor)
{
    check(heldIrp == NULL, "no request still held by the bus when the next is sent");
    heldIrp = NULL;
    return SendOn(&irp, major, minor);
}

static NTSTATUS Pnp(UCHAR minor)
{
    return Send(IRP_MJ_PNP, minor);
}

static void Reset(void)
{
    int i;
    Forget();
    belowStatus = STATUS_SUCCESS;
    belowPending = 0;
    belowCalls = 0;
    createAnswer = RDCUCL_OK;
    startAnswer = RDCUCL_OK;
    creates = starts = stops = deletes = 0;
    unitsToArrive = 0;
    logText[0] = 0;
    valueCount = 0;
    failKey = 0;
    queries = 0;
    bindingMode = 0;
    classCalls = 0;
    msAttaches = rtsxAttaches = rtsxDetaches = rtsxWorks = 0;
    msAttachAnswer = RDCUCL_OK;
    for (i = 0; i < 8; i++) {
        createdTables[i] = askedBases[i] = NULL;
    }
}

static NTSTATUS Add(void)
{
    NTSTATUS s;

    fdo = NULL;
    s = driver.DriverExtension->AddDevice(&driver, &pdo);
    return s;
}

/* A device made, started with n units, ready for a stop or removal. */
static void Started(int n)
{
    Reset();
    check(Add() == STATUS_SUCCESS && fdo != NULL, "a device added");
    unitsToArrive = n;
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS, "a device started");
}

static void Removed(void)
{
    DEVICE_OBJECT *d = fdo;

    check(Pnp(IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS, "a removal succeeds");
    check(d->Deleted, "the device is deleted at its removal");
    FreeDevice(d);
    fdo = NULL;
}

static int Count(const char *hay, const char *needle)
{
    int n = 0;
    const char *p = hay;

    while ((p = strstr(p, needle)) != NULL) {
        n++;
        p += strlen(needle);
    }
    return n;
}

/* ------------------------------------------------------------------ */
/* The tests: the front end                                           */
/* ------------------------------------------------------------------ */

static void TestDriverEntry(void)
{
    static unsigned short path[] = { '\\', 'R', 'E', 'G' };
    UNICODE_STRING us;
    int i;
    int refused = 1;

    memset(&driver, 0, sizeof(driver));
    driver.DriverExtension = &driverExt;
    us.Buffer = path;
    us.Length = sizeof(path);
    us.MaximumLength = sizeof(path);
    platVmm = 1;
    imageGiven = NULL;
    check(DriverEntry(&driver, &us) == STATUS_SUCCESS, "DriverEntry succeeds");
    check(imageGiven == (PVOID)&driver, "DriverEntry gives the adapter its driver object, which holds the image");
    check(platPath == path && platBytes == sizeof(path), "the platform helper is given the registry path");
    check(RdcuMsWdSide() != NULL && strcmp(RdcuMsWdSide()->Name, "log") == 0,
          "the log side holds the place of the side under VMM");
    check(driver.DriverExtension->AddDevice != NULL && driver.DriverUnload != NULL, "AddDevice and the unload set");
    check(driver.MajorFunction[IRP_MJ_PNP] != driver.MajorFunction[IRP_MJ_CREATE] &&
          driver.MajorFunction[IRP_MJ_POWER] != driver.MajorFunction[IRP_MJ_CREATE] &&
          driver.MajorFunction[IRP_MJ_SYSTEM_CONTROL] != driver.MajorFunction[IRP_MJ_CREATE],
          "PnP, power and system control have their own dispatch");
    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++) {
        if (driver.MajorFunction[i] == NULL) {
            refused = 0;
        }
    }
    check(refused, "every major function has a dispatch");
    check(strstr(logText, "rdcumswd: platform facts 00010203, upper side log") != NULL, "DriverEntry's log line");
    driver.DriverUnload(&driver);

    /* under NT: the NT side in an x86 image, begun with the driver object
       and pinning the image; the log side in an amd64 image */
    platVmm = 0;
    platNt = 1;
    check(DriverEntry(&driver, NULL) == STATUS_SUCCESS && platPath == NULL && platBytes == 0,
          "DriverEntry with no path");
#if defined(_WIN64)
    check(strcmp(RdcuMsWdSide()->Name, "log") == 0, "the log side under NT in an amd64 image");
#else
    check(strcmp(RdcuMsWdSide()->Name, "nt") == 0, "the NT side under NT in an x86 image");
    check(sideBegins == 1 && sideBeganWith == (PVOID)&driver, "the NT side begun once, with the driver object");
    check(driver.DriverUnload == NULL, "the image pinned once the NT side has begun");
    sideBeginAnswer = (long)STATUS_INSUFFICIENT_RESOURCES;
    logText[0] = 0;
    check(DriverEntry(&driver, &us) == STATUS_INSUFFICIENT_RESOURCES, "DriverEntry fails as the side's beginning fails");
    check(sideBeginPath == &us, "the NT side receives the registry path supplied by the loader");
    check(strstr(logText, "rdcumswd: the nt side did not begin, status c000009a") != NULL, "the side's failure logged");
    sideBeginAnswer = 0;
#endif
    /* under VMM again for the tests that follow: the log side */
    platNt = 0;
    platVmm = 1;
    check(DriverEntry(&driver, &us) == STATUS_SUCCESS && strcmp(RdcuMsWdSide()->Name, "log") == 0 &&
          driver.DriverUnload != NULL, "the log side again under VMM, the image not pinned");
    platVmm = 0;
    pdo.Below = Below;
    pdo.StackSize = 1;
}

static void TestAddDevice(void)
{
    Reset();
    failCreate = 1;
    check(Add() == STATUS_INSUFFICIENT_RESOURCES && fdo == NULL, "AddDevice: IoCreateDevice's failure returned");
    failCreate = 0;
    failAttach = 1;
    check(Add() == STATUS_NO_SUCH_DEVICE, "AddDevice: no stack to attach to");
    check(fdo != NULL && fdo->Deleted, "AddDevice: the device deleted when the attach fails");
    FreeDevice(fdo);
    fdo = NULL;
    failAttach = 0;
    check(Add() == STATUS_SUCCESS && fdo != NULL, "AddDevice succeeds");
    check(fdo->AttachedTo == &pdo, "AddDevice: attached on the bus's device");
    check((fdo->Flags & DO_DEVICE_INITIALIZING) == 0, "AddDevice: the device's initializing flag cleared");
    check((fdo->Flags & DO_POWER_PAGABLE) == 0, "AddDevice: not pageable for power above a device that is not");
    deleted = detached = 0;
    Removed();
    check(detached == 1 && deleted == 1 && stops == 0 && deletes == 0, "a removal never started detaches and deletes alone");
    pdo.Flags = DO_POWER_PAGABLE;
    check(Add() == STATUS_SUCCESS && (fdo->Flags & DO_POWER_PAGABLE) != 0,
          "AddDevice: pageable for power above a device that is");
    Removed();
    pdo.Flags = 0;
}

static void TestStart(void)
{
    Reset();
    check(Add() == STATUS_SUCCESS, "added");
    unitsToArrive = 2;
    valueCount = 2;
    values[0].Name = "RdcUsbStorageMaxTransferKB";
    values[0].Type = REG_DWORD;
    values[0].Length = 4;
    values[0].Value = 0x12345678UL;
    values[1].Name = "RdcUsbStorageTestSecond";
    values[1].Type = 1;     /* REG_SZ */
    values[1].Length = 4;
    values[1].Value = 55;
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS, "the start succeeds");
    check(strcmp(trail, "below:1b/0 create start ") == 0, "the start: down first, then the host made and started");
    check(irp.IoStatus.Status == STATUS_SUCCESS && irp.Completed == 1, "the start completed once, with success");
    check(startLower == &pdo && startMask == NULL && startIf == RDCUCL_WH_IF_MATCH,
          "the core bound on the device below, every interface, the interface by the match");
    check(lastHadValues && lastValues[0] == 0x12345678UL, "a REG_DWORD setting read as stored (the host holds it to Min and Max)");
    check(lastValues[1] == 7, "a setting of another type reads as its Default");
    check(keysOpen == 0 && queries == 2,
          "each setting asked once, the key closed");
    check(Count(logText, "arrived") == 2, "both units passed to the side");
    check(strstr(logText, "rdcumswd: unit 1 arrived, type 00, removable 1, medium ready 1") != NULL,
          "the log side names the unit");

    /* a notice of another host, and a change of a unit not passed up */
    logText[0] = 0;
    RdcuMsMediumChanged((RDCUCL_HOST *)&driver, &units[0]);
    RdcuMsUnitLeft((RDCUCL_HOST *)&driver, &units[0]);
    RdcuMsUnitArrived(NULL, &units[0]);
    RdcuMsMediumChanged(lastHost, &units[5]);
    check(logText[0] == 0, "notices of no device of the front end, or of a unit not passed up, are dropped");
    RdcuMsMediumChanged(lastHost, &units[1]);
    check(strstr(logText, "unit 1 medium changed") != NULL, "a medium's change passed to the side");

    /* the stop: detached before the request goes down */
    Forget();
    logText[0] = 0;
    check(Pnp(IRP_MN_STOP_DEVICE) == STATUS_SUCCESS, "the stop succeeds");
    check(strcmp(trail, "stop hostdelete below:1b/4 ") == 0, "the stop: the core detached, the host freed, then down");
    check(belowSaw == STATUS_SUCCESS, "the stop goes down with success set");
    check(Count(logText, "left") == 2, "the units told to leave at the stop");
    logText[0] = 0;
    RdcuMsUnitArrived(NULL, &units[0]);
    RdcuMsMediumChanged(NULL, &units[0]);
    check(logText[0] == 0, "a notice of no host is dropped while the device has none");

    /* a REG_DWORD of another length reads as its Default */
    Forget();
    values[1].Type = REG_DWORD;
    values[1].Length = 2;
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS && lastValues[1] == 7, "a REG_DWORD of 2 bytes reads as its Default");
    check(Pnp(IRP_MN_STOP_DEVICE) == STATUS_SUCCESS, "stopped again");

    /* a REG_BINARY of 4 bytes, as a Windows 9x installation file may
       write a number, reads as stored; one of 2 bytes as its Default */
    values[1].Type = REG_BINARY;
    values[1].Length = 4;
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS && lastValues[1] == 55, "a REG_BINARY of 4 bytes read as stored");
    check(Pnp(IRP_MN_STOP_DEVICE) == STATUS_SUCCESS, "stopped again");
    values[1].Length = 2;
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS && lastValues[1] == 7, "a REG_BINARY of 2 bytes reads as its Default");
    check(Pnp(IRP_MN_STOP_DEVICE) == STATUS_SUCCESS, "stopped again");

    /* started again after a stop, with no key */
    Forget();
    failKey = 1;
    unitsToArrive = 1;
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS && creates == 5 && starts == 5, "started again after the stop");
    check(lastValues[0] == 0 && lastValues[1] == 7, "with no driver key every setting is its Default");
    failKey = 0;

    /* the removal with the core bound */
    Forget();
    logText[0] = 0;
    deleted = detached = 0;
    Removed();
    check(strcmp(trail, "stop hostdelete below:1b/2 detach delete ") == 0,
          "the removal: the core detached, then down, then detached from the stack and deleted");
    check(Count(logText, "left") == 1, "the unit told to leave at the removal");
}

static void TestStartFails(void)
{
    /* the bus's start fails: nothing bound */
    Reset();
    check(Add() == STATUS_SUCCESS, "added");
    belowStatus = STATUS_UNSUCCESSFUL;
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_UNSUCCESSFUL, "a start the bus fails is failed");
    check(creates == 0 && starts == 0 && irp.Completed == 1, "no host made when the bus's start fails");
    belowStatus = STATUS_SUCCESS;

    /* the host's create fails */
    Forget();
    createAnswer = RDCUCL_E_NOMEM;
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_INSUFFICIENT_RESOURCES, "no memory for the host: the start fails so");
    check(irp.IoStatus.Status == STATUS_INSUFFICIENT_RESOURCES && starts == 0, "no start without a host");
    createAnswer = RDCUCL_OK;

    /* the core's attach fails after showing its units */
    Forget();
    logText[0] = 0;
    unitsToArrive = 2;
    startAnswer = RDCUCL_E_NOMEM;
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_INSUFFICIENT_RESOURCES, "an interface the core refuses fails the start");
    check(strcmp(trail, "below:1b/0 create start hostdelete ") == 0, "the host freed when its start fails");
    check(Count(logText, "arrived") == 2 && Count(logText, "left") == 2, "the units shown and gone again");
    check(strstr(logText, "no storage core was bound, status") != NULL, "the failure logged");
    startAnswer = RDCUCL_E_GONE;
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_NO_SUCH_DEVICE, "a device gone at the start");
    startAnswer = RDCUCL_OK;

    /* a stop after a failed start: no host to stop */
    Forget();
    check(Pnp(IRP_MN_STOP_DEVICE) == STATUS_SUCCESS && strcmp(trail, "below:1b/4 ") == 0, "a stop with no host passes down alone");
    Removed();
}

static void TestPending(void)
{
    Reset();
    check(Add() == STATUS_SUCCESS, "added");
    belowPending = 1;
    laterAnswers = 0;
    Forget();
    earlyWait = 1;
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS, "a start the bus answers later succeeds");
    check(!earlyWait && laterAnswers == 1, "an early start wait retries before storage uses the IRP");
    if (laterAnswers == 0) exit(1);  /* The completion still names a stack event. */
    check(laterAnswers == 1 && strcmp(trail, "below:1b/0 create start ") == 0,
          "the bus's answer came inside the front end's wait, and the core was bound after it");
    check(starts == 1 && irp.Completed == 1, "bound once the bus completed it, and completed once");
    check(Pnp(IRP_MN_STOP_DEVICE) == STATUS_PENDING && stops == 1 && heldIrp == &irp && irp.Completed == 0,
          "stopped, the stop held by the bus");
    heldIrp = NULL;
    IofCompleteRequest(&irp, 0);
    check(irp.Completed == 1, "the stop completed once when the bus answers it");
    check(irp.PendingReturned, "the stop's pending mark carried up to the front end's location");
    belowStatus = STATUS_UNSUCCESSFUL;
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_UNSUCCESSFUL && starts == 1 && laterAnswers == 2,
          "a start the bus fails later is failed with the bus's answer, nothing bound");
    belowStatus = STATUS_SUCCESS;
    belowPending = 0;
    Removed();
}

static void TestSurprise(void)
{
    Started(3);
    Forget();
    logText[0] = 0;
    check(Pnp(IRP_MN_SURPRISE_REMOVAL) == STATUS_SUCCESS, "a surprise removal succeeds");
    check(strcmp(trail, "stop hostdelete below:1b/17 ") == 0, "the surprise removal: detached first, then down");
    check(Count(logText, "left") == 3, "every unit told to leave");
    Forget();
    Removed();
    check(strcmp(trail, "below:1b/2 detach delete ") == 0, "the removal after it has no host to stop");
}

static void TestQueries(void)
{
    static const UCHAR q[] = { IRP_MN_QUERY_STOP_DEVICE, IRP_MN_CANCEL_STOP_DEVICE,
                               IRP_MN_QUERY_REMOVE_DEVICE, IRP_MN_CANCEL_REMOVE_DEVICE };
    unsigned i;

    Started(1);
    for (i = 0; i < sizeof(q); i++) {
        Forget();
        check(Pnp(q[i]) == STATUS_SUCCESS && belowMinor == q[i] && belowSaw == STATUS_SUCCESS && stops == 0,
              "a query or cancel goes down with success set, the core left bound");
    }
    Forget();
    check(Pnp(IRP_MN_QUERY_CAPABILITIES) == STATUS_SUCCESS && belowMinor == IRP_MN_QUERY_CAPABILITIES &&
          belowSaw == STATUS_NOT_SUPPORTED, "another request goes down untouched");

    /* power */
    Forget();
    powerStarts = powerCalls = 0;
    check(Send(IRP_MJ_POWER, IRP_MN_SET_POWER) == STATUS_SUCCESS && powerStarts == 1 && powerCalls == 1 &&
          belowMajor == IRP_MJ_POWER, "power: the next power request started, this one down by PoCallDriver");
    Forget();
    check(Send(IRP_MJ_SYSTEM_CONTROL, 0) == STATUS_SUCCESS && belowMajor == IRP_MJ_SYSTEM_CONTROL,
          "system control goes down");
    belowCalls = 0;
    check(Send(IRP_MJ_CREATE, 0) == STATUS_INVALID_DEVICE_REQUEST && irp.Completed == 1 && belowCalls == 0,
          "an open is refused until a side takes it");
    check(Send(IRP_MJ_INTERNAL_DEVICE_CONTROL, 0) == STATUS_INVALID_DEVICE_REQUEST && belowCalls == 0,
          "an SRB is refused until a side takes it");
    Removed();
}

static void TestUnits(void)
{
    int i;

    /* more units than a device may have: the rest not passed up */
    Started(RDCUMS_WD_UNITS + 1);
    check(Count(logText, " arrived") == RDCUMS_WD_UNITS, "at most 16 units passed up");
    check(strstr(logText, "a unit past 16 not passed up") != NULL, "the unit past them logged");
    /* a unit leaving from the middle keeps the others */
    logText[0] = 0;
    RdcuMsUnitLeft(lastHost, &units[3]);
    RdcuMsMediumChanged(lastHost, &units[3]);
    RdcuMsMediumChanged(lastHost, &units[15]);
    check(Count(logText, "left") == 1 && Count(logText, "changed") == 1 && strstr(logText, "unit 15 medium changed") != NULL,
          "a unit gone is no longer passed up, the last still is");
    for (i = 0; i < RDCUMS_WD_UNITS; i++) {
        units[i].Number = (UCHAR)i;
    }
    Removed();
}

#if !defined(_WIN64)
/* The NT side chosen: every request on its own device is the side's, a
   function device's requests are asked of it and stay the front end's,
   the host made with the side's class table, the notices passed to it. */
static void TestSide(void)
{
    static const UCHAR majors[5] = {
        IRP_MJ_PNP, IRP_MJ_POWER, IRP_MJ_SYSTEM_CONTROL, IRP_MJ_CREATE, IRP_MJ_INTERNAL_DEVICE_CONTROL
    };
    NTSTATUS s;
    int i;
    int asked;

    platNt = 1;
    check(DriverEntry(&driver, NULL) == STATUS_SUCCESS && strcmp(RdcuMsWdSide()->Name, "nt") == 0,
          "DriverEntry under NT chooses the NT side");
    platNt = 0;
    for (i = 0; i < 5; i++) {
        memset(&irp, 0, sizeof(irp));
        irp.Cur = MSWDM_STACK - 1;
        irp.Stack[irp.Cur].MajorFunction = majors[i];
        sideTaken = 0;
        powerStarts = 0;
        belowCalls = 0;
        s = driver.MajorFunction[majors[i]](&sideDev, &irp);
        check(s == 0x1234 && sideTaken == 1 && irp.Completed == 0 && powerStarts == 0 && belowCalls == 0,
              "a request on the side's device is the side's alone");
    }
    wantClass = &TSideClass;
    sideArrived = 0;
    Started(1);
    check(creates == 1 && sideArrived == 1, "the host made with the side's class table, the unit passed to the side");
    asked = sideRequests;
    check(Send(IRP_MJ_CREATE, 0) == STATUS_INVALID_DEVICE_REQUEST && sideRequests == asked + 1,
          "an open of a function device asked of the side, then refused by the front end");
    asked = sideRequests;
    check(Pnp(IRP_MN_QUERY_STOP_DEVICE) == STATUS_SUCCESS && sideRequests == asked + 1 && belowCalls != 0,
          "a function device's PnP request asked of the side, then the front end's");
    asked = sideRequests;
    check(Send(IRP_MJ_POWER, IRP_MN_SET_POWER) == STATUS_SUCCESS && sideRequests == asked + 1 && powerStarts == 1,
          "a function device's power request asked of the side, then the front end's");
    asked = sideRequests;
    check(Send(IRP_MJ_SYSTEM_CONTROL, 0) == STATUS_SUCCESS && sideRequests == asked + 1,
          "a function device's system control asked of the side, then passed down");

    /* the bus relations with the side's children (record 0034, section 2.12) */
    {
        PDEVICE_RELATIONS rel;
        PDEVICE_RELATIONS above;
        long before;

        sideKidCount = 2;
        childrenAsked = 0;
        kidRefs = 0;
        memset(&irp, 0, sizeof(irp));
        irp.Cur = MSWDM_STACK - 1;
        irp.IoStatus.Status = STATUS_NOT_SUPPORTED;
        irp.Stack[irp.Cur].MajorFunction = IRP_MJ_PNP;
        irp.Stack[irp.Cur].MinorFunction = IRP_MN_QUERY_DEVICE_RELATIONS;
        irp.Stack[irp.Cur].Parameters.QueryDeviceRelations.Type = BusRelations;
        belowCalls = 0;
        s = driver.MajorFunction[IRP_MJ_PNP](fdo, &irp);
        rel = (PDEVICE_RELATIONS)irp.IoStatus.Information;
        check(s == STATUS_SUCCESS && belowCalls == 1 && childrenAsked == 1 && childrenOf == fdo->DeviceExtension &&
              rel != NULL && rel->Count == 2 && rel->Objects[0] == &sideKids[0] && rel->Objects[1] == &sideKids[1] &&
              kidRefs == 2, "bus relations: the side's children given, then passed down");
        ExFreePool(rel);
        /* after the relations a driver above gave, those freed */
        above = (PDEVICE_RELATIONS)ExAllocatePoolWithTag(PagedPool, sizeof(DEVICE_RELATIONS), 0);
        above->Count = 1;
        above->Objects[0] = &sideDev;
        memset(&irp, 0, sizeof(irp));
        irp.Cur = MSWDM_STACK - 1;
        irp.IoStatus.Status = STATUS_SUCCESS;
        irp.IoStatus.Information = (ULONG_PTR)above;
        irp.Stack[irp.Cur].MajorFunction = IRP_MJ_PNP;
        irp.Stack[irp.Cur].MinorFunction = IRP_MN_QUERY_DEVICE_RELATIONS;
        irp.Stack[irp.Cur].Parameters.QueryDeviceRelations.Type = BusRelations;
        before = allocated;
        s = driver.MajorFunction[IRP_MJ_PNP](fdo, &irp);
        rel = (PDEVICE_RELATIONS)irp.IoStatus.Information;
        check(s == STATUS_SUCCESS && rel != NULL && rel->Count == 3 && rel->Objects[0] == &sideDev &&
              rel->Objects[2] == &sideKids[1] && allocated == before, "bus relations: after those above, which are freed");
        ExFreePool(rel);
        /* no memory: refused before the side is asked, nothing given */
        childrenAsked = 0;
        kidRefs = 0;
        allocFail = 1;
        memset(&irp, 0, sizeof(irp));
        irp.Cur = MSWDM_STACK - 1;
        irp.IoStatus.Status = STATUS_NOT_SUPPORTED;
        irp.Stack[irp.Cur].MajorFunction = IRP_MJ_PNP;
        irp.Stack[irp.Cur].MinorFunction = IRP_MN_QUERY_DEVICE_RELATIONS;
        irp.Stack[irp.Cur].Parameters.QueryDeviceRelations.Type = BusRelations;
        belowCalls = 0;
        s = driver.MajorFunction[IRP_MJ_PNP](fdo, &irp);
        check(s == STATUS_INSUFFICIENT_RESOURCES && irp.Completed == 1 && belowCalls == 0 && childrenAsked == 0 &&
              kidRefs == 0, "bus relations: no memory, completed so, no child given");
        /* other relations pass down untouched */
        memset(&irp, 0, sizeof(irp));
        irp.Cur = MSWDM_STACK - 1;
        irp.IoStatus.Status = STATUS_NOT_SUPPORTED;
        irp.Stack[irp.Cur].MajorFunction = IRP_MJ_PNP;
        irp.Stack[irp.Cur].MinorFunction = IRP_MN_QUERY_DEVICE_RELATIONS;
        irp.Stack[irp.Cur].Parameters.QueryDeviceRelations.Type = RemovalRelations;
        belowCalls = 0;
        s = driver.MajorFunction[IRP_MJ_PNP](fdo, &irp);
        check(belowCalls == 1 && childrenAsked == 0 && irp.IoStatus.Information == 0,
              "removal relations: passed down, the side not asked");
        /* the front end asked to query them again */
        invalidations = 0;
        RdcuMsWdRescan(fdo->DeviceExtension);
        check(invalidations == 1 && invalidatedOf == &pdo, "a rescan invalidates the bus device's relations");
    }
    gones = 0;
    goneOf = NULL;
    {
        PVOID fe = fdo->DeviceExtension;
        Removed();
        check(gones == 1 && goneOf == fe, "the removal tells the side its children of the device are left");
    }
    sideKidCount = 0;
    wantClass = &RdcuMsClass;
}
#endif

/* The I/O Supervisor side's two phases (questions 1060 and 1061): a
   request of its holding device before the side is published refused by
   the front end's dispatch, no side asked and nothing passed down, though
   the driver object's table of the load before stands; the side's Begin
   called once, after the side is published and the table set, while the
   holding device is still not open; the device open after DriverEntry, its
   requests the side's; a device with no extension that the side does not
   take refused after publication too. */
#if defined(RDCUMS_WD_IOS) && !defined(_WIN64)
static NTSTATUS PdoQuery(RDCU_MSBV_PDO *Pdo, int Mode, ULONG In, ULONG Out)
{
    IO_STACK_LOCATION *sl;

    memset(&irp, 0, sizeof(irp));
    irp.Cur = MSWDM_STACK - 1;
    irp.IoStatus.Status = STATUS_NOT_SUPPORTED;
    irp.RequestorMode = Mode;
    irp.AssociatedIrp.SystemBuffer = Pdo;
    sl = IoGetCurrentIrpStackLocation(&irp);
    sl->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    sl->Parameters.DeviceIoControl.IoControlCode = RDCU_MSBV_PDO_IOCTL;
    sl->Parameters.DeviceIoControl.InputBufferLength = In;
    sl->Parameters.DeviceIoControl.OutputBufferLength = Out;
    return driver.MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL](fdo, &irp);
}

static void TestBootPdo(void)
{
    RDCU_MSBV_PDO tuple;

    Reset();
    platVmm = 1;
    iosOffered = 1;
    check(DriverEntry(&driver, NULL) == STATUS_SUCCESS, "boot PDO test loads IOS");
    check(driver.DriverExtension->AddDevice(&driver, &pdo) == STATUS_SUCCESS, "boot PDO test attaches");
    belowCalls = 0;
    check(PdoQuery(&tuple, UserMode, 0, sizeof(tuple)) == STATUS_INVALID_DEVICE_REQUEST &&
          irp.Completed == 1 && belowCalls == 0, "boot PDO rejects user request");
    check(PdoQuery(&tuple, KernelMode, 1, sizeof(tuple)) == STATUS_INVALID_DEVICE_REQUEST &&
          belowCalls == 0, "boot PDO rejects input");
    check(PdoQuery(&tuple, KernelMode, 0, sizeof(tuple) + 1) == STATUS_INVALID_DEVICE_REQUEST &&
          belowCalls == 0, "boot PDO requires exact output size");
    check(PdoQuery(NULL, KernelMode, 0, sizeof(tuple)) == STATUS_INVALID_DEVICE_REQUEST &&
          belowCalls == 0, "boot PDO requires a buffered request");
    belowPdoSerial = 31;
    belowPdoBytes = sizeof(tuple);
    check(PdoQuery(&tuple, KernelMode, 0, sizeof(tuple)) == STATUS_SUCCESS &&
          irp.IoStatus.Status == STATUS_SUCCESS && irp.Completed == 1 &&
          irp.IoStatus.Information == sizeof(tuple) && tuple.Serial == 31 && belowCalls == 1,
          "boot PDO relays the current publication");
    belowPending = 1;
    belowPdoSerial++;
    check(PdoQuery(&tuple, KernelMode, 0, sizeof(tuple)) == STATUS_PENDING &&
          heldIrp == &irp && irp.Completed == 0, "pending boot PDO stays with lower stack");
    heldIrp = NULL;
    belowPending = 0;
    IofCompleteRequest(&irp, 0);
    check(irp.IoStatus.Status == STATUS_SUCCESS && irp.Completed == 1 &&
          irp.IoStatus.Information == sizeof(tuple) && tuple.Serial == 32,
          "pending boot PDO completes once with the new publication");
    belowPdoBytes--;
    PdoQuery(&tuple, KernelMode, 0, sizeof(tuple));
    check(irp.IoStatus.Status == STATUS_DEVICE_PROTOCOL_ERROR &&
          irp.IoStatus.Information == 0, "boot PDO rejects short success");
    belowPdoBytes = sizeof(tuple);
    belowPdoSerial = 0;
    PdoQuery(&tuple, KernelMode, 0, sizeof(tuple));
    check(irp.IoStatus.Status == STATUS_DEVICE_PROTOCOL_ERROR &&
          irp.IoStatus.Information == 0, "boot PDO rejects malformed tuple");
    belowPdoBytes = 0;
    PdoQuery(&tuple, KernelMode, 0, sizeof(tuple));
    check(irp.IoStatus.Status == STATUS_NOT_SUPPORTED &&
          irp.IoStatus.Information == 0, "empty boot PDO reply means no producer");
    belowStatus = STATUS_NOT_SUPPORTED;
    PdoQuery(&tuple, KernelMode, 0, sizeof(tuple));
    check(irp.IoStatus.Status == STATUS_NOT_SUPPORTED &&
          irp.IoStatus.Information == 0, "boot PDO propagates missing bus support");
    belowStatus = STATUS_INVALID_PARAMETER;
    belowPdoBytes = sizeof(tuple);
    PdoQuery(&tuple, KernelMode, 0, sizeof(tuple));
    check(irp.IoStatus.Status == STATUS_NOT_SUPPORTED &&
          irp.IoStatus.Information == 0, "boot PDO maps invalid parameter to absent support");
    belowStatus = STATUS_SUCCESS;
    Removed();
    iosOffered = 0;
    platVmm = 0;
}

#if defined(RDCUMS_WD_BOOT)
static RDCUMS_IS_REC bootRecord;
static int bootReserves, bootRestores, bootFlushes, bootReverses, bootPublishes;
static int bootHeld, bootIdleCalls, bootEvents, bootInterleave, bootCommit;
static ULONG bootReserveResult, bootReverseResult;
static unsigned int bootPublishState;
static UCHAR bootStatus;
static PVOID bootKeptData;
static RDCU_MSBV_SERVICE bootService;
static void *bootCookie;

static void BootOther(void)
{
    PDEVICE_OBJECT primary = fdo;
    PDEVICE_OBJECT secondary;
    IRP other;
    int primaryArrived = arrivedNow;

    belowPdoSerial++;
    check(driver.DriverExtension->AddDevice(&driver, &pdo) == STATUS_SUCCESS,
          "second storage device attaches during Reserve");
    unitsToArrive = 0;
    check(SendTo(fdo, &other, IRP_MJ_PNP, IRP_MN_START_DEVICE) == STATUS_SUCCESS,
          "different tuple starts while the first reservation is in flight");
    secondary = fdo;
    check(SendTo(secondary, &other, IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS,
          "ordinary device removes during reservation");
    FreeDevice(secondary);
    unitsToArrive = 1;
    arrivedNow = primaryArrived;
    fdo = primary;
    belowPdoSerial--;
}

static ULONG RDCU_MSBV_CALL BootReserve(const RDCU_MSBV_PDO *pdoInfo, RDCU_MSBV_MATCH *match)
{
    Note("reserve");
    bootReserves++;
    memset(match, 0, sizeof(*match));
    match->Session = 1;
    match->Serial = pdoInfo->Serial;
    match->Bios = 0x80;
    match->Letter = 'C';
    if (bootInterleave) {
        BootOther();
    }
    return bootReserveResult;
}

static ULONG RDCU_MSBV_CALL BootResume(const RDCU_MSBV_MATCH *match, ULONG bound,
                                      RDCU_MSBV_SERVICE service, void *cookie)
{
    check(match->Serial == belowPdoSerial && !heldLocks, "Resume receives the reserved tuple outside the lock");
    if (bound) {
        if (bootInterleave) {
            BootOther();
        }
        Note("commit");
        check(service != NULL && cookie != NULL, "commit gives the previous owner a WDM service");
        if (!bootCommit) {
            return RDCU_MSBV_REFUSED;
        }
        bootService = service;
        bootCookie = cookie;
    } else {
        Note("restore");
        check(service == NULL && cookie == NULL && bootNullSelect == 1,
              "previous owner restored only after null select");
        bootRestores++;
    }
    return RDCU_MSBV_ACCEPTED;
}

static NTSTATUS BootS5(PIRP power);
static int bootActivationRace;

static ULONG RDCU_MSBV_CALL BootActive(const RDCU_MSBV_MATCH *match)
{
    check(match->Letter == 'C' && !heldLocks, "IOS volume activation outside the lock");
    if (bootActivationRace) {
        IRP power;

        check(BootS5(&power) == STATUS_PENDING, "S5 can arrive during IOS activation");
        PumpBoot();
        check(power.Completed == 1 && power.IoStatus.Status == STATUS_SUCCESS,
              "S5 completes while activation is outstanding");
    }
    return RDCU_MSBV_ACCEPTED;
}

static ULONG RDCU_MSBV_CALL BootResident(void *cookie, const RDCU_MSBV_REQUEST *request)
{
    (void)cookie;
    (void)request;
    return RDCU_MSBV_ACCEPTED;
}

RDCUCL_STATUS RdcuClAwHandoff(RDCUCL_DEV *dev, int hold)
{
    check(dev != NULL && !heldLocks, "adapter handoff uses the bound device outside the list lock");
    check(bootFlushes == 1 && bootUrbHeld != hold && bootNullSelect == 0,
          "adapter handoff follows flush and retains the pipes");
    bootUrbHeld = hold;
    return RDCUCL_OK;
}

static ULONG RDCU_MSBV_CALL BootReverse(const RDCU_MSBV_MATCH *match,
                                      RDCU_MSBV_SERVICE *service, void **cookie)
{
    (void)match;
    check(bootHeld && bootUrbHeld && !bootIoBusy && bootFlushes == 1 && heldLocks == 0,
          "Reverse runs only after ingress closes, both counters drain and flush succeeds");
    bootReverses++;
    *service = BootResident;
    *cookie = &bootRecord;
    return bootReverseResult;
}

static const RDCU_MSBV_LINK BootLink = {
    RDCU_MSBV_VERSION, RDCU_MSBV_LINK_SIZE, RDCU_MSBV_BOOT_CAPS,
    NULL, NULL, NULL, NULL, BootReserve, BootResume, BootActive, NULL, BootReverse, NULL
};

const RDCU_MSBV_LINK *RdcuMsBkLink(void) { return bootExposed ? &BootLink : NULL; }
void RDCU_MSBV_CALL RdcuMsBkByte(char value) { (void)value; bootEvents++; }

int RdcuMsIsBootUnitReady(void *fe, const RDCUMS_UNIT *unit)
{
    check(fe == fdo->DeviceExtension && unit == &units[0], "Open checks the matched unit's IOS child");
    return 1;
}

int RdcuMsIsBootIdle(RDCUMS_IS_REC *rec)
{
    check(rec == &bootRecord && bootHeld, "shutdown reads the matched record after Hold");
    return bootIdleMode == 3 ? -1 : !bootIoBusy;
}

RDCUCL_STATUS RdcuClWhCall(RDCUCL_HOST *host, RDCUCL_WH_FN fn, PVOID context)
{
    check(host != NULL && host->Started && heldLocks == 0, "boot uses the live host executor");
    fn((RDCUCL_INST *)host, context);
    return RDCUCL_OK;
}

void RdcuMsExecute(RDCUMS_INST *inst, RDCUMS_REQ *req)
{
    check(inst != NULL && req->Unit == &units[0], "service executes on the reserved unit");
    if (req->Cdb[0] == 0x35) {
        check(req->Data == NULL, "shutdown sends SYNCHRONIZE CACHE without data");
        bootFlushes++;
    } else if (req->Cdb[0] == 0x2A) {
        const UCHAR *data = (const UCHAR *)req->Data;

        check(req->Direction == RDCUMS_DIR_OUT && req->DataLength == 512 &&
              data != NULL && data != bootWriteBuffer && data[0] == 0x7A && data[511] == 0x4B,
              "boot WRITE copies caller data into a separate outgoing bounce buffer");
    } else {
        check(req->Data != NULL && req->DataLength != 0 && req->DataLength <= 65536 &&
              req->Direction == RDCUMS_DIR_IN && req->Cdb[0] == 0x28,
              "boot service issues a bounded READ with a bounce buffer");
        if (req->Data != NULL) {
            memset(req->Data, 0xC5, req->DataLength);
        }
    }
    req->Status = bootStatus;
    req->Transferred = req->DataLength;
    if ((bootStatus & 0x3FU) == RDCUMS_S_KEPT) {
        bootKeptData = req->Data;
    }
}

static void RDCUMS_IB_CALL BootHold(int hold)
{
    bootHeld = hold;
}

static int RDCUMS_IB_CALL BootIdle(void)
{
    if (++bootIdleCalls == 1 && bootIdleMode == 1) {
        /* The forwarder entered the SYS just before losing its PDR count. */
        bootIoBusy = 1;
    }
    return 1;
}

static void RDCUMS_IB_CALL BootPublish(const RDCUMS_BR *route, const RDCU_MSBV_LINK *link,
                                      RDCU_MSBV_SERVICE service, void *cookie)
{
    check(bootHeld && link == &BootLink && heldLocks == 0, "publish holds the PDR and carries the link");
    check((route->State == RDCUMS_BR_POLLED && service == BootResident && cookie == &bootRecord) ||
          (route->State == RDCUMS_BR_FAULTED && service == NULL && cookie == NULL),
          "publish carries the committed resident service or a terminal fault");
    bootPublishState = route->State;
    bootPublishes++;
    bootHeld = 0;
}

static const RDCUMS_IB_BOOT BootPdr = {NULL, NULL, BootHold, BootIdle, BootPublish};

static void BootSetup(void)
{
    Reset();
    bootReserves = bootRestores = bootFlushes = bootReverses = bootPublishes = 0;
    bootQuery = bootNullSelect = bootPauses = bootIoBusy = bootIdleCalls = bootEvents = bootHeld = 0;
    bootInterleave = bootUrbHeld = 0;
    bootExposed = bootMatchUnit = bootCommit = 1;
    bootIdleMode = 0;
    bootPdoStatus = STATUS_SUCCESS;
    bootMaxXfer = 4096;
    bootWriteBuffer = NULL;
    bootReserveResult = bootReverseResult = RDCU_MSBV_ACCEPTED;
    bootPublishState = RDCUMS_BR_NONE;
    bootService = NULL;
    bootKeptData = NULL;
    bootStatus = RDCUMS_S_SUCCESS;
    belowPdoSerial = 31;
    belowPdoBytes = sizeof(RDCU_MSBV_PDO);
    memset(&bootRecord, 0, sizeof(bootRecord));
    platVmm = iosOffered = 1;
    check(DriverEntry(&driver, NULL) == STATUS_SUCCESS && Add() == STATUS_SUCCESS, "boot side starts");
    unitsToArrive = 1;
}

static void BootStart(void)
{
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS && bootService != NULL,
          "matched boot device binds and publishes the WDM service");
    bootRecord.Fe = fdo->DeviceExtension;
    bootRecord.Unit = &units[0];
}

static NTSTATUS BootS5(PIRP power)
{
    PIO_STACK_LOCATION sl;

    memset(power, 0, sizeof(*power));
    power->Cur = MSWDM_STACK - 1;
    sl = IoGetCurrentIrpStackLocation(power);
    sl->MajorFunction = IRP_MJ_POWER;
    sl->MinorFunction = IRP_MN_SET_POWER;
    sl->Parameters.Power.Type = SystemPowerState;
    sl->Parameters.Power.State.SystemState = PowerSystemShutdown;
    return driver.MajorFunction[IRP_MJ_POWER](fdo, power);
}

static void BootCheckServing(void)
{
    IRP power;
    PIO_STACK_LOCATION sl;
    int below = belowCalls;

    memset(&power, 0, sizeof(power));
    power.Cur = MSWDM_STACK - 1;
    sl = IoGetCurrentIrpStackLocation(&power);
    sl->MajorFunction = IRP_MJ_POWER;
    sl->MinorFunction = IRP_MN_SET_POWER;
    sl->Parameters.Power.Type = DevicePowerState;
    sl->Parameters.Power.State.DeviceState = PowerDeviceD3;
    check(driver.MajorFunction[IRP_MJ_POWER](fdo, &power) == STATUS_SUCCESS &&
          power.Completed == 1 && belowCalls == below, "WDM serving excludes lower D3");
    check(RdcuMsWdBootKeep(&bootRecord), "WDM serving keeps the IOS record and child");
    check(Pnp(IRP_MN_QUERY_STOP_DEVICE) == STATUS_DEVICE_BUSY &&
          Pnp(IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_DEVICE_BUSY, "WDM serving refuses PnP queries");
    check(Pnp(IRP_MN_STOP_DEVICE) == STATUS_SUCCESS &&
          Pnp(IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS && stops == 0 && belowCalls == below,
          "WDM serving excludes ordinary STOP and REMOVE");
    check(Pnp(IRP_MN_SURPRISE_REMOVAL) == STATUS_SUCCESS && stops == 1 &&
          !RdcuMsWdBootKeep(&bootRecord), "surprise removal clears the serving exclusion");
}

static void TestBoot(void)
{
    RDCU_MSBV_REQUEST request;
    static UCHAR data[65536 + 512];
    IRP power;
    int n;
    long pool;
    int keptRetained, waits;

    for (n = 0; n < 6; n++) {
        BootSetup();
        if (n == 0) bootPdoStatus = STATUS_INVALID_PARAMETER;
        if (n == 1) belowPdoBytes = 0;
        if (n == 2) bootReserveResult = RDCU_MSBV_NOT_OURS;
        if (n == 3) bootPdoStatus = STATUS_DEVICE_PROTOCOL_ERROR;
        if (n == 4) belowPdoBytes--;
        if (n == 5) bootExposed = 0;
        check(Pnp(IRP_MN_START_DEVICE) == (n == 3 || n == 4 ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS),
              "only no link or no producer/claim falls through to ordinary binding");
        check(starts == (n == 3 || n == 4 ? 0 : 1) && bootReserves == (n == 2) &&
              bootQuery == (n != 5), "PDO fallback neither reserves nor binds an invalid reply");
        Removed();
    }

    BootSetup();
    bootCommit = 0;
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_UNSUCCESSFUL && bootRestores == 1 &&
          strstr(trail, "stop hostdelete below:f/0 null-select restore") != NULL,
          "refused commit detaches before restoration");
    Removed();

    BootSetup();
    startAnswer = RDCUCL_E_PARAM;
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_UNSUCCESSFUL && bootRestores == 1 &&
          bootNullSelect == 1, "unmatched interface releases a possibly selected configuration");
    Removed();

    BootSetup();
    bootInterleave = 1;
    BootStart();
    check(bootReserves == 1 && strstr(trail, "reserve") < strstr(trail, "start "),
          "reservation precedes a configuration-selecting bind");
    check(RdcuMsWdBootDcb(&bootRecord, NULL) == 0 && bootWork != NULL && bootRestores == 0,
          "missing PDR extension queues a rollback instead of publishing a calldown");
    PumpBoot();
    check(bootRestores == 1 && bootNullSelect == 1 && !bootRecord.BootPin &&
          RdcuMsWdBootMatch(&bootRecord) == NULL, "missing-extension rollback releases WDM and disables handoff");
    check(BootS5(&power) == STATUS_SUCCESS && power.Completed == 1 && bootWork == NULL,
          "the missing-extension route leaves S5 on the ordinary path");
    Removed();

    BootSetup();
    BootStart();
    check(RdcuMsWdBootDcb(&bootRecord, &BootPdr), "IOS installs the paired PDR");
    bootActivationRace = 1;
    RdcuMsWdBootVolume(&bootRecord, &bootRecord, &request, &bootRecord, 2, 2, 0);
    bootActivationRace = 0;
    check(bootEvents == 0 && RdcuMsWdBootMatch(&bootRecord) == NULL,
          "late activation cannot overwrite abandoned S5 or emit success");
    BootCheckServing();
    Removed();

    for (n = 0; n < 2; n++) {
        BootSetup();
        if (n == 0) bootMaxXfer = 0;
        BootStart();
        memset(&request, 0, sizeof(request));
        request.Operation = RDCU_MSBV_READ;
        request.Blocks = 128;
        request.Bytes = 65536;
        request.Buffer = data;
        check(bootService(bootCookie, &request) == RDCU_MSBV_ACCEPTED && data[65535] == 0xC5,
              "boot read accepts 64 KiB with an unspecified or smaller command limit");
        request.Blocks++;
        request.Bytes += 512;
        check(bootService(bootCookie, &request) == RDCU_MSBV_REFUSED,
              "boot service refuses more than 64 KiB");
        request.Operation = RDCU_MSBV_WRITE;
        request.Blocks = 1;
        request.Bytes = 512;
        data[0] = 0x7A;
        data[511] = 0x4B;
        bootWriteBuffer = data;
        check(bootService(bootCookie, &request) == RDCU_MSBV_ACCEPTED &&
              data[0] == 0x7A && data[511] == 0x4B, "boot write uses copy-in only");
        Removed();
    }

    for (n = 0; n < 9; n++) {
        BootSetup();
        idMode = 1;
        BootStart();
        idMode = 0;
        check(strstr(trail, "engine-start") == NULL, "claimed disk bypasses the UAS bind");
        check(RdcuMsWdBootDcb(&bootRecord, &BootPdr) && bootRecord.BootPin,
              "paired PDR pins only the matched record");
        RdcuMsWdBootVolume(&bootRecord, &bootRecord, &request, &bootRecord, 2, 2, 0);
        check(bootEvents > 0, "matched physical and logical volume activates once");
        memset(&request, 0, sizeof(request));
        request.Operation = RDCU_MSBV_READ;
        request.Blocks = 1;
        request.Bytes = 512;
        request.Buffer = data;
        pool = allocated;
        if (n == 4) bootStatus = RDCUMS_S_KEPT | RDCUMS_S_SENSE_VALID;
        check(bootService(bootCookie, &request) == (n == 4 ? RDCU_MSBV_REFUSED : RDCU_MSBV_ACCEPTED),
              "boot service answers read with strict transport status");
        keptRetained = allocated == pool + 1 && bootKeptData != NULL;
        check(n == 4 ? keptRetained :
              (allocated == pool && data[0] == 0xC5), "masked kept retains only the bounce buffer");
        if (n == 0) bootIdleMode = 1;
        if (n == 1) bootIoBusy = 1;
        if (n == 2) bootStatus = RDCUMS_S_NO_DEVICE;
        if (n == 3) bootReverseResult = RDCU_MSBV_REFUSED;
        if (n == 5) bootReverseResult = RDCU_MSBV_NOT_OURS;
        if (n == 6) bootIdleMode = 3;
        if (n == 8) bootStatus = RDCUMS_S_KEPT | RDCUMS_S_SENSE_VALID;
        check(BootS5(&power) == STATUS_PENDING && power.Completed == 0 && bootWork != NULL,
              "successful lower S5 defers completion to the boot worker");
        if (n == 7) {
            check(Pnp(IRP_MN_SURPRISE_REMOVAL) == STATUS_SUCCESS && stops == 1,
                  "surprise removal waits for queued S5 and detaches the host");
            check(RdcuMsWdBootMatch(&bootRecord) == NULL &&
                  bootService(bootCookie, &request) == RDCU_MSBV_REFUSED &&
                  Pnp(IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_SUCCESS,
                  "removed boot identity and service gate are cleared");
        } else {
            PumpBoot();
        }
        check(power.Completed == 1 && power.IoStatus.Status == STATUS_SUCCESS,
              "all lower-success S5 cases complete successfully once");
        check(bootPauses == (n == 0 ? 1 : n == 1 ? 500 : 0), "forwarding crosses into IOS accounting before the sample");
        check(bootFlushes == (n == 0 || n == 2 || n == 3 || n == 5 || n == 8) &&
              bootReverses == (n == 0 || n == 3 || n == 5),
              "drain variants gate flush and reverse");
        check(bootPublishState == (n == 0 ? RDCUMS_BR_POLLED : (n == 4 || n == 5 || n == 6 || n == 8) ?
              RDCUMS_BR_FAULTED : RDCUMS_BR_NONE) && !bootHeld, "PDR commits, faults locally, or resumes forwarding");
        if (n == 1 || n == 2 || n == 3) {
            request.Blocks = 1;
            request.Bytes = 512;
            bootStatus = RDCUMS_S_SUCCESS;
            check(!bootUrbHeld && bootService(bootCookie, &request) == RDCU_MSBV_ACCEPTED,
                  "abandoned S5 leaves the WDM service open with its owner intact");
            BootCheckServing();
        } else if (n != 0) {
            check(!RdcuMsWdBootKeep(&bootRecord), "lost ownership or removal releases the exclusion");
            check(bootUrbHeld == (n == 5), "unknown Reverse ownership keeps lower admission closed");
        } else {
            check(bootUrbHeld && bootService(bootCookie, &request) == RDCU_MSBV_REFUSED,
                  "committed Reverse keeps both WDM gates closed");
            check(Pnp(IRP_MN_SURPRISE_REMOVAL) == STATUS_SUCCESS && bootUrbHeld && bootNullSelect == 0,
                  "surprise removal after Reverse detaches with lower admission closed");
        }
        waits = bootWaits;
        Removed();
        if (n == 0 || n == 7) {
            check(bootWaits == waits + 1, "ordinary removal after surprise does not revisit the boot route");
        }
        if (keptRetained) {
            ExFreePool(bootKeptData);
        }
    }
    bootExposed = bootMatchUnit = 0;
    iosOffered = platVmm = 0;
}
#endif

static void TestIosSide(void)
{
    static const UCHAR majors[3] = { IRP_MJ_PNP, IRP_MJ_POWER, IRP_MJ_SYSTEM_CONTROL };
    static DEVICE_OBJECT bare;
    NTSTATUS s;
    int i;
    int asked;

    /* the load before: the NT side, whose Request would answer for any
       device the front end passed it */
    platNt = 1;
    check(DriverEntry(&driver, NULL) == STATUS_SUCCESS && strcmp(RdcuMsWdSide()->Name, "nt") == 0,
          "the load before: the NT side");
    platNt = 0;
    platVmm = 1;
    iosOffered = 1;
    iosAsked = iosBegins = iosBeganPublished = iosRequests = iosWindowSent = iosWindowRefused = 0;
    asked = sideRequests;
    driver.DriverExtension->AddDevice = NULL;
    check(DriverEntry(&driver, NULL) == STATUS_SUCCESS && RdcuMsWdSide() == &iosSide,
          "DriverEntry under VMM takes the I/O Supervisor side");
    check(iosAsked == 1 && iosAskedWith == (PVOID)&driver && iosAskedPath == NULL && iosAskedBytes == 0,
          "the side's first phase asked once, with the driver object and no path");
    {
        static WCHAR key[] = L"System\\CurrentControlSet\\Services\\Class\\USB\\0003";
        UNICODE_STRING kp;

        kp.Buffer = key;
        kp.Length = (USHORT)(sizeof(key) - sizeof(WCHAR));
        kp.MaximumLength = (USHORT)sizeof(key);
        iosAsked = 0;
        check(DriverEntry(&driver, &kp) == STATUS_SUCCESS && iosAsked == 1 &&
              iosAskedPath == (const unsigned short *)key && iosAskedBytes == kp.Length,
              "the side's first phase given the registry path DriverEntry was given (record 0034, section 2.16)");
        iosAsked = iosBegins = iosBeganPublished = iosRequests = iosWindowSent = iosWindowRefused = 0;
        asked = sideRequests;
        check(DriverEntry(&driver, NULL) == STATUS_SUCCESS && RdcuMsWdSide() == &iosSide, "DriverEntry again");
    }
    check(iosWindowSent == 4 && iosWindowRefused == 4 && sideRequests == asked,
          "a request of the holding device before the side is published: refused, no side asked, nothing passed down");
    check(iosBegins == 1 && iosBeganPublished == 1,
          "the side's second phase once, after the side is published and the table set, the device not yet open");
    check((iosHold.Flags & DO_DEVICE_INITIALIZING) == 0, "the holding device open after DriverEntry");
    memset(&irp, 0, sizeof(irp));
    asked = iosRequests;
    s = OpenOf(&iosHold, &irp);
    check(s == STATUS_SUCCESS && iosRequests == asked + 1 && irp.Completed == 1,
          "an open of the holding device after DriverEntry: the side's");
    for (i = 0; i < 3; i++) {
        int starts = powerStarts;

        bare.DeviceExtension = NULL;
        belowCalls = 0;
        asked = iosRequests;
        s = SendTo(&bare, &irp, majors[i], 0);
        check(s == STATUS_INVALID_DEVICE_REQUEST && irp.Completed == 1 && irp.IoStatus.Status == STATUS_INVALID_DEVICE_REQUEST &&
              belowCalls == 0 && iosRequests == asked + 1 &&
              powerStarts == starts + (majors[i] == IRP_MJ_POWER ? 1 : 0),
              "a device with no extension the side does not take: refused after the side was asked");
    }
    /* the side not taken: the log side, no second phase */
    iosOffered = 0;
    iosBegins = 0;
    check(DriverEntry(&driver, NULL) == STATUS_SUCCESS && strcmp(RdcuMsWdSide()->Name, "log") == 0 && iosBegins == 0,
          "under VMM with no I/O Supervisor side: the log side, no Begin");
    platVmm = 0;
}
#endif

/* ------------------------------------------------------------------ */
/* The tests: the interface a class table matches                     */
/* ------------------------------------------------------------------ */

static UCHAR cfg[128];
static ULONG cfgLen;

static void CfgStart(void)
{
    static const UCHAR c[9] = { 9, 2, 0, 0, 0, 1, 0, 0x80, 50 };

    memcpy(cfg, c, 9);
    cfgLen = 9;
}

static void CfgIf(UCHAR n, UCHAR alt, UCHAR cls, UCHAR sub, UCHAR proto)
{
    UCHAR d[9];

    d[0] = 9;
    d[1] = 4;
    d[2] = n;
    d[3] = alt;
    d[4] = 2;
    d[5] = cls;
    d[6] = sub;
    d[7] = proto;
    d[8] = 0;
    memcpy(cfg + cfgLen, d, 9);
    cfgLen += 9;
}

static void CfgEp(void)
{
    static const UCHAR e[7] = { 7, 5, 0x81, 2, 0, 2, 0 };

    memcpy(cfg + cfgLen, e, 7);
    cfgLen += 7;
}

static void Info(RDCUCL_DEV_INFO *info, ULONG mask0)
{
    memset(info, 0, sizeof(*info));
    info->Device[8] = 0x34;
    info->Device[9] = 0x12;
    info->Device[10] = 0x78;
    info->Device[11] = 0x56;
    info->Config = cfg;
    info->ConfigLength = cfgLen;
    info->InterfaceMask[0] = mask0;
}

static RDCUCL_CLASS cls;
static RDCUCL_MATCH rows[3];

static void Cls(ULONG count)
{
    memset(&cls, 0, sizeof(cls));
    cls.Match = rows;
    cls.MatchCount = count;
}

static void TestMatch(void)
{
    RDCUCL_DEV_INFO info;
    ULONG n = 99;

    memset(rows, 0, sizeof(rows));
    rows[0].Fields = RDCUCL_MATCH_CLASS;
    rows[0].Class = 0x08;

    /* one Bulk-Only interface */
    CfgStart();
    CfgIf(0, 0, 0x08, 0x06, 0x50);
    CfgEp();
    CfgEp();
    Info(&info, 1);
    Cls(1);
    check(RdcuClWmMatch(&cls, &info, &n) == RDCUCL_OK && n == 0, "match: a lone mass storage interface");

    /* a composite: HID 0, mass storage 2 */
    CfgStart();
    CfgIf(0, 0, 0x03, 0x01, 0x01);
    CfgEp();
    CfgIf(2, 0, 0x08, 0x06, 0x50);
    CfgEp();
    CfgEp();
    Info(&info, 0x5);
    check(RdcuClWmMatch(&cls, &info, &n) == RDCUCL_OK && n == 2, "match: the mass storage interface of a composite");
    Info(&info, 0x1);
    check(RdcuClWmMatch(&cls, &info, &n) == RDCUCL_E_PARAM, "match: an interface outside the set is not taken");
    Info(&info, 0x4);
    check(RdcuClWmMatch(&cls, &info, &n) == RDCUCL_OK && n == 2, "match: the set of one interface");

    /* an alternate other than 0 is read: a real UAS drive carries its
       Bulk-Only interface at alternate 0 and its UAS interface at
       alternate 1, so a class table naming 08h/06h/62h reaches the
       alternate 1 (class 08h alone would stop at the Bulk-Only 0) */
    CfgStart();
    CfgIf(0, 0, 0x08, 0x06, 0x50);
    CfgIf(0, 1, 0x08, 0x06, 0x62);
    rows[0].Fields = RDCUCL_MATCH_CLASS | RDCUCL_MATCH_SUBCLASS | RDCUCL_MATCH_PROTOCOL;
    rows[0].SubClass = 0x06;
    rows[0].Protocol = 0x62;
    Info(&info, 1);
    check(RdcuClWmMatch(&cls, &info, &n) == RDCUCL_OK && n == 0, "match: the UAS alternate 1 under a Bulk-Only alternate 0");

    info.Config = SjSuper;
    info.ConfigLength = sizeof(SjSuper);
    memcpy(info.Device, SjDevice, sizeof(SjDevice));
    check(RdcuClWmMatch(&cls, &info, &n) == RDCUCL_OK && n == 0,
          "match: StoreJet UAS at alternate 1");
    info.Config = SjHigh;
    info.ConfigLength = sizeof(SjHigh);
    check(RdcuClWmMatch(&cls, &info, &n) == RDCUCL_OK && n == 0,
          "match: StoreJet at High Speed, UAS at alternate 1");
    info.Config = SjSuper;
    info.ConfigLength = sizeof(SjSuper);
    rows[0].Fields = RDCUCL_MATCH_CLASS;
    check(RdcuClWmMatch(&cls, &info, &n) == RDCUCL_OK && n == 0,
          "match: StoreJet storage at alternate 0");
    rows[0].Fields |= RDCUCL_MATCH_SUBCLASS | RDCUCL_MATCH_PROTOCOL;
    CfgStart();
    CfgIf(0, 0, 0x08, 0x06, 0x50);
    CfgIf(0, 1, 0x08, 0x06, 0x62);
    CfgIf(2, 0, 0x08, 0x06, 0x62);
    Info(&info, 5);
    check(RdcuClWmMatch(&cls, &info, &n) == RDCUCL_OK && n == 2,
          "match: alternate 0 preferred over earlier alternate 1");
    Info(&info, 4);
    info.ConfigLength -= 9;
    check(RdcuClWmMatch(&cls, &info, &n) == RDCUCL_E_PARAM,
          "match: alternate 1 outside the set");
    Info(&info, 1);
    cfg[18] = 1;
    check(RdcuClWmMatch(&cls, &info, &n) == RDCUCL_E_PARAM,
          "match: malformed descriptor before alternate 1");

    /* among non-zero alternates, the first in configuration order */
    CfgStart();
    CfgIf(3, 0, 0xFF, 0x00, 0x00);
    CfgIf(3, 1, 0x08, 0x06, 0x62);
    CfgIf(1, 0, 0xFF, 0x00, 0x00);
    CfgIf(1, 1, 0x08, 0x06, 0x62);
    Info(&info, 0xA);
    check(RdcuClWmMatch(&cls, &info, &n) == RDCUCL_OK && n == 3,
          "match: first non-zero alternate in configuration order");
    Info(&info, 0x2);
    check(RdcuClWmMatch(&cls, &info, &n) == RDCUCL_OK && n == 1,
          "match: a later non-zero alternate within the set");

    /* no rows and no alternate 0 in the set: the first non-zero alternate */
    CfgStart();
    CfgIf(0, 0, 0xFF, 0x00, 0x00);
    CfgIf(1, 1, 0x08, 0x06, 0x62);
    Cls(0);
    Info(&info, 0x2);
    check(RdcuClWmMatch(&cls, &info, &n) == RDCUCL_OK && n == 1,
          "match: no rows, a non-zero alternate when no alternate 0 is in the set");
    Info(&info, 0x3);
    check(RdcuClWmMatch(&cls, &info, &n) == RDCUCL_OK && n == 0,
          "match: no rows, alternate 0 first");
    Cls(1);

    /* each field */
    CfgStart();
    CfgIf(0, 0, 0x08, 0x06, 0x62);
    CfgIf(1, 0, 0x08, 0x06, 0x50);
    CfgIf(3, 0, 0x08, 0x04, 0x00);
    Info(&info, 0xB);
    rows[0].Fields = RDCUCL_MATCH_CLASS | RDCUCL_MATCH_SUBCLASS | RDCUCL_MATCH_PROTOCOL;
    rows[0].SubClass = 0x06;
    rows[0].Protocol = 0x50;
    check(RdcuClWmMatch(&cls, &info, &n) == RDCUCL_OK && n == 1, "match: the protocol compared");
    rows[0].Fields = RDCUCL_MATCH_CLASS | RDCUCL_MATCH_SUBCLASS;
    rows[0].SubClass = 0x04;
    check(RdcuClWmMatch(&cls, &info, &n) == RDCUCL_OK && n == 3, "match: the subclass compared");
    rows[0].Fields = RDCUCL_MATCH_CLASS | RDCUCL_MATCH_VENDOR | RDCUCL_MATCH_PRODUCT;
    rows[0].Vendor = 0x1234;
    rows[0].Product = 0x5678;
    check(RdcuClWmMatch(&cls, &info, &n) == RDCUCL_OK && n == 0, "match: the vendor and product compared");
    rows[0].Product = 0x5679;
    check(RdcuClWmMatch(&cls, &info, &n) == RDCUCL_E_PARAM, "match: another product");
    rows[0].Fields = RDCUCL_MATCH_VENDOR;
    rows[0].Vendor = 0x1235;
    check(RdcuClWmMatch(&cls, &info, &n) == RDCUCL_E_PARAM, "match: another vendor");
    rows[0].Fields = RDCUCL_MATCH_CLASS;
    rows[0].Class = 0x09;
    check(RdcuClWmMatch(&cls, &info, &n) == RDCUCL_E_PARAM, "match: another class");

    /* a second row */
    rows[1].Fields = RDCUCL_MATCH_PROTOCOL;
    rows[1].Protocol = 0x00;
    Cls(2);
    check(RdcuClWmMatch(&cls, &info, &n) == RDCUCL_OK && n == 3, "match: a later row");

    /* no rows: the first of the set */
    Cls(0);
    Info(&info, 0xA);
    check(RdcuClWmMatch(&cls, &info, &n) == RDCUCL_OK && n == 1, "match: a table with no rows takes the first of the set");
    cls.MatchCount = 1;
    cls.Match = NULL;
    check(RdcuClWmMatch(&cls, &info, &n) == RDCUCL_E_PARAM, "match: rows counted and none given");

    /* malformed configurations */
    rows[0].Fields = RDCUCL_MATCH_CLASS;
    rows[0].Class = 0x08;
    Cls(1);
    CfgStart();
    CfgIf(0, 0, 0x08, 0x06, 0x50);
    Info(&info, 1);
    info.ConfigLength = cfgLen - 1;
    check(RdcuClWmMatch(&cls, &info, &n) == RDCUCL_E_PARAM, "match: an interface descriptor past the length");
    CfgStart();
    cfg[cfgLen] = 0;
    cfg[cfgLen + 1] = 4;
    cfgLen += 2;
    CfgIf(0, 0, 0x08, 0x06, 0x50);
    Info(&info, 1);
    check(RdcuClWmMatch(&cls, &info, &n) == RDCUCL_E_PARAM, "match: nothing read past a descriptor of length 0");
    /* an interface descriptor of 6 bytes, interface 0 of class 08h in its
       own bytes, its subclass and protocol past its end */
    CfgStart();
    cfg[cfgLen] = 6;
    cfg[cfgLen + 1] = 4;
    cfg[cfgLen + 2] = 0;
    cfg[cfgLen + 3] = 0;
    cfg[cfgLen + 4] = 2;
    cfg[cfgLen + 5] = 0x08;
    cfgLen += 6;
    CfgIf(1, 0, 0x08, 0x06, 0x50);
    Info(&info, 3);
    check(RdcuClWmMatch(&cls, &info, &n) == RDCUCL_OK && n == 1, "match: a short interface descriptor passed over");
    /* interface 255 in the last word */
    CfgStart();
    CfgIf(255, 0, 0x08, 0x06, 0x50);
    Info(&info, 0);
    info.InterfaceMask[7] = 0x80000000UL;
    check(RdcuClWmMatch(&cls, &info, &n) == RDCUCL_OK && n == 255, "match: interface 255");
    info.Config = NULL;
    check(RdcuClWmMatch(&cls, &info, &n) == RDCUCL_E_PARAM, "match: no configuration");
    check(RdcuClWmMatch(NULL, &info, &n) == RDCUCL_E_PARAM && RdcuClWmMatch(&cls, NULL, &n) == RDCUCL_E_PARAM,
          "match: no table or no information");
}

/* Each attempt uses descriptors, not a scripted match answer. */
static void BindingDevice(UCHAR deviceClass)
{
    Reset();
    bindingMode = 1;
    CfgStart();
    CfgIf(0, 0, deviceClass, 0, 0);
    CfgEp();
    CfgEp();
    Info(&bindingInfo, 1);
    bindingInfo.Device[8] = 0xDA;
    bindingInfo.Device[9] = 0x0B;
    bindingInfo.Device[10] = 0x29;
    bindingInfo.Device[11] = 0x01;
    check(Add() == STATUS_SUCCESS, "binding: device added");
}

static void TestBinding(void)
{
    long before = allocated;

    /* Log side: the unwrapped bases in their required order. */
    platNt = platVmm = 0;
    check(DriverEntry(&driver, NULL) == STATUS_SUCCESS, "binding: log side loaded");
    BindingDevice(0xFF);
    unitsToArrive = 1;
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS, "reader-only descriptors: start succeeds");
    check(creates == 2 && starts == 2 && deletes == 1 && msAttaches == 0 && rtsxAttaches == 1,
          "reader-only: storage mismatch deleted, reader attached once");
    check(createdTables[0] == &RdcuMsClass && createdTables[1] == &RdcuRtsxClass,
          "binding: storage before reader");
    check(strcmp(trail, "below:1b/0 create start hostdelete create start ") == 0,
          "binding: failed host deleted before the next is created");
    check(Count(logText, "arrived") == 1 && rtsxWorks == 1, "reader host: unit notice reaches the log side, Work runs");
    Removed();
    check(rtsxDetaches == 1 && allocated == before, "reader detached, no host left");

    BindingDevice(0x08);
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS, "mass storage: start succeeds");
    check(creates == 1 && createdTables[0] == &RdcuMsClass && msAttaches == 1 && rtsxAttaches == 0,
          "mass storage: reader never created");
    Removed();

    BindingDevice(0x08);
    msAttachAnswer = RDCUCL_E_NOMEM;
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_INSUFFICIENT_RESOURCES &&
          irp.IoStatus.Status == STATUS_INSUFFICIENT_RESOURCES, "storage Attach: no memory mapped to the request");
    check(creates == 1 && starts == 1 && deletes == 1 && msAttaches == 1 && rtsxAttaches == 0,
          "storage Attach: non-parameter failure ends the turn");
    check(Pnp(IRP_MN_STOP_DEVICE) == STATUS_SUCCESS && stops == 0, "failed Attach: no host to stop");
    Removed();
    check(allocated == before, "failed Attach: no host left");

    BindingDevice(0x03);
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_UNSUCCESSFUL, "neither table: start fails");
    check(creates == 2 && starts == 2 && deletes == 2 && msAttaches == 0 && rtsxAttaches == 0,
          "neither table: both tried and deleted, neither Attach run");
    check(Pnp(IRP_MN_STOP_DEVICE) == STATUS_SUCCESS && stops == 0, "neither table: no host pointer left");
    Removed();
    check(allocated == before, "neither table: no host left");

#if !defined(_WIN64)
    platNt = 1;
    check(DriverEntry(&driver, NULL) == STATUS_SUCCESS, "binding: NT test side loaded");
    platNt = 0;
    BindingDevice(0xFF);
    unitsToArrive = 1;
    sideArrived = 0;
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS, "side: reader starts");
    check(classCalls == 2 && askedBases[0] == &RdcuMsClass && askedBases[1] == &RdcuRtsxClass,
          "side: Class asked once per base in order");
    check(createdTables[0] == &TSideClass && createdTables[1] == &TSideRtsxClass,
          "side: each returned table used to create its host");
    check(sideArrived == 1 && rtsxAttaches == 1 && msAttaches == 0, "reader notice: reaches the upper side during Attach");
    Removed();
    BindingDevice(0x08);
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS && classCalls == 1 && askedBases[0] == &RdcuMsClass &&
          creates == 1 && createdTables[0] == &TSideClass, "side: storage asks Class once and creates its returned table");
    Removed();
#endif
    bindingMode = 0;
    check(allocated == before, "binding: all hosts released");
    check(DriverEntry(&driver, NULL) == STATUS_SUCCESS, "binding: log side restored");
}

/* A request passed down and held below while the device is removed: its
   hold kept until its completion, the removal waiting for it
   (question 757). */
static void HeldAcrossRemoval(UCHAR major, UCHAR minor, const char *what)
{
    char m[160];
    DEVICE_OBJECT *d;
    NTSTATUS s;

    Started(1);
    /* requests completed inside the call first: each hold released once */
    check(Pnp(IRP_MN_QUERY_CAPABILITIES) == STATUS_SUCCESS && irp.Completed == 1, "a request completed at once");
    check(Send(IRP_MJ_SYSTEM_CONTROL, 0) == STATUS_SUCCESS && irp.Completed == 1, "system control completed at once");
    check(Send(IRP_MJ_POWER, IRP_MN_SET_POWER) == STATUS_SUCCESS && irp.Completed == 1, "power completed at once");
    check(Pnp(IRP_MN_QUERY_REMOVE_DEVICE) == STATUS_SUCCESS && irp.Completed == 1, "a query completed at once");
    check(!irp.PendingReturned, "a request completed at once is not marked pending");

    belowPending = 1;
    laterAnswers = 0;
    laterAtDelete = -1;
    s = SendOn(&irp2, major, minor);
    belowPending = 0;
    sprintf(m, "%s: held below, the dispatch answers pending", what);
    check(s == STATUS_PENDING && heldIrp == &irp2 && irp2.Completed == 0, m);

    d = fdo;
    s = SendOn(&irp, IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE);
    sprintf(m, "%s: the removal succeeds and deletes the device", what);
    check(s == STATUS_SUCCESS && d->Deleted && irp.Completed == 1, m);
    sprintf(m, "%s: the removal waited for the request still below before the device went", what);
    check(laterAnswers == 1 && laterAtDelete == 1 && heldIrp == NULL && irp2.Completed == 1, m);
    sprintf(m, "%s: the held request's pending mark carried up", what);
    check(irp2.PendingReturned, m);
    heldIrp = NULL;
    FreeDevice(d);
    fdo = NULL;
}

static void TestHolds(void)
{
    DEVICE_OBJECT *d;
    NTSTATUS s;
    int routinesBefore;

    HeldAcrossRemoval(IRP_MJ_POWER, IRP_MN_SET_POWER, "power");
    HeldAcrossRemoval(IRP_MJ_SYSTEM_CONTROL, 0, "system control");
    HeldAcrossRemoval(IRP_MJ_PNP, IRP_MN_QUERY_CAPABILITIES, "another PnP request");
    HeldAcrossRemoval(IRP_MJ_PNP, IRP_MN_QUERY_REMOVE_DEVICE, "a query");
    HeldAcrossRemoval(IRP_MJ_PNP, IRP_MN_SURPRISE_REMOVAL, "a surprise removal");

    /* the removal itself answered later below: passed down with no routine
       of the front end's, so its completion after the device is gone runs
       none of the front end's code */
    Started(1);
    d = fdo;
    belowPending = 1;
    laterAnswers = 0;
    laterAtDelete = -1;
    s = Pnp(IRP_MN_REMOVE_DEVICE);
    belowPending = 0;
    check(s == STATUS_PENDING && d->Deleted && laterAtDelete == 0 && heldIrp == &irp && irp.Completed == 0,
          "a removal answered later below: pending, the device gone without waiting for the removal itself");
    routinesBefore = nextRoutines;
    heldIrp = NULL;
    IofCompleteRequest(&irp, 0);
    check(irp.Completed == 1 && nextRoutines == routinesBefore && irp.PendingReturned,
          "the removal completed below after the device went: no routine of the front end's run, its mark carried up");
    FreeDevice(d);
    fdo = NULL;
}

#if defined(RDCUMS_WD_UAS)
static const RDCUCL_SETTING USettings[] = {
    { "RdcUsbUasNoAtaPassThrough", 0, 0, 1 },
    { "RdcUsbUasFastReset", 1, 0, 1 }
};
const RDCUCL_CLASS RdcuUasClass = {
    RDCUCL_CONTRACT_VERSION, "uas", NULL, 0, USettings, 2,
    NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL
};

void RdcuUasLunInfo(RDCUCL_INST *inst, RDCUUAS_LUN_INFO *info)
{
    check(inst != NULL, "unit list from the bound engine");
    memset(info, 0, sizeof(*info));
    info->Count = 1;
    info->Lun[0] = 7;
    info->MaxTransfer = uasSelectedBytes;
}

void RdcuUasMuInit(RDCUUAS_MU *mu, RDCUCL_HOST *host, RDCUCL_INST *(*enter)(PVOID),
                   void (*leave)(PVOID), PVOID fe, const RDCUUAS_LUN_INFO *info, RDCUMS_XPORT *xport)
{
    RDCUCL_INST *inst;

    (void)mu;
    (void)host;
    uasGate = (RDCUMS_UW *)fe;
    check(info->Count == 1 && info->Lun[0] == 7, "transport receives the engine unit list");
    inst = enter(fe);
    check(inst != NULL, "engine admission before unit attach");
    leave(fe);
    memset(xport, 0, sizeof(*xport));
    xport->Units = info->Count;
    xport->MaxXfer = info->MaxTransfer;
}

RDCUCL_STATUS RdcuMsAttachOver(RDCUCL_HOST *host, const RDCUMS_XPORT *xport, RDCUCL_INST **inst)
{
    check(xport != NULL && xport == &uasGate->Xport, "Attach finds the published device transport");
    check(xport->Vendor == 0x1234 && xport->Product == 0x5678,
          "transport identity from descriptor before unit Attach");
    check(xport->MaxXfer == (RdcuPlatIsVmm() ? 65536UL : RDCUUAS_COMMAND_MAX),
          "Windows 95 and NT receive their respective UAS limits before unit attach");
    return TAttach(host, NULL, 0, inst);
}

static void UasDevice(ULONG use)
{
    Reset();
    uasMode = 1;
    uasAnswer = unitAnswer = RDCUCL_OK;
    uasGate = NULL;
    drainCall = 0;
    failUnitCreate = 0;
    failPowerThread = powerRefusal = 0;
    powerWdm = 1;
    idMode = (int)use;
    idReads = suspends = resumes = 0;
    suspendAnswer = RDCUCL_OK;
    valueCount = 0;
    check(Add() == STATUS_SUCCESS, "UAS device added");
}

static void UasPower(int state, int uas)
{
    IRP irp;
    int before = powerCalls;
    int next = powerStarts;
    memset(&irp, 0, sizeof(irp));
    irp.Cur = MSWDM_STACK - 1;
    IoGetCurrentIrpStackLocation(&irp)->MajorFunction = IRP_MJ_POWER;
    IoGetCurrentIrpStackLocation(&irp)->MinorFunction = IRP_MN_SET_POWER;
    IoGetCurrentIrpStackLocation(&irp)->Parameters.Power.Type = SystemPowerState;
    IoGetCurrentIrpStackLocation(&irp)->Parameters.Power.State.SystemState = state;
    Forget();
    irp.IoStatus.Status = (NTSTATUS)0x1234;
    irp.IoStatus.Information = 0x4321;
    powerIrql = 2;
    (void)driver.MajorFunction[IRP_MJ_POWER](fdo, &irp);
    powerIrql = 0;
    if (uas && state > PowerSystemWorking)
        check(powerCalls == before && powerStarts == next && !irp.Completed,
              "sleep waits for passive worker before passing down or starting next power IRP");
    PumpPower();
    check(irp.Completed == 1 && powerStarts == next + 1, "power request completes and starts next exactly once");
}

static void TestUas(void)
{
    int k;
    int a;
    static const UCHAR endings[] = { IRP_MN_STOP_DEVICE, IRP_MN_SURPRISE_REMOVAL, IRP_MN_REMOVE_DEVICE };
    static const RDCUCL_STATUS refusals[] = { RDCUCL_E_PARAM, RDCUCL_E_NOT_SUPPLIED };

    for (k = 0; k < 11; k++) {
        if (k == 1 || k == 3) continue;
        UasDevice((ULONG)k);
        check(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS && creates == 1 &&
              createdTables[0] == &RdcuMsClass, "absent, unreadable or malformed ids: no engine host");
        Removed();
    }
    UasDevice(3);
    allocFail = 1;
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS && creates == 1 && idReads == 1,
          "compatible-id allocation failure tries only existing tables");
    Removed();
    UasDevice(1);
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS, "failed Suspend device starts");
    UasPower(PowerSystemWorking, 1);
    check(resumes == 0, "initial working power does not Resume");
    suspendAnswer = RDCUCL_E_CANCELLED;
    UasPower(PowerSystemSleeping3, 1);
    check(suspends == 1 && resumes == 0, "failed Suspend still passes sleep below");
    UasPower(PowerSystemWorking, 1);
    check(resumes == 0, "failed Suspend needs no Resume");
    Removed();
    UasDevice(1);
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS, "job allocation failure device starts");
    allocFail = 1;
    UasPower(PowerSystemSleeping3, 0);
    check(suspends == 0, "sleep job allocation failure passes down without Suspend");
    Removed();
    UasDevice(1);
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS, "failed wake device starts");
    UasPower(PowerSystemSleeping3, 1);
    belowStatus = STATUS_UNSUCCESSFUL;
    UasPower(PowerSystemWorking, 1);
    check(resumes == 0, "failed lower set-power does not Resume");
    belowStatus = STATUS_SUCCESS;
    UasPower(PowerSystemWorking, 1);
    check(resumes == 1, "successful wake after failed wake still resumes");
    Removed();
    UasDevice(3);
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS && idReads == 2 && creates == 2,
          "long multi-string read once more, later mixed-case UAS id matched");
    UasPower(PowerSystemSleeping3, 1);
    check(suspends == 1 && resumes == 0 && strstr(trail, "suspend") < strstr(trail, "power-down"),
          "Suspend before sleep passes down");
    UasPower(PowerSystemSleeping3, 1);
    check(suspends == 1, "Suspend once per sleep");
    UasPower(PowerSystemWorking, 1);
    check(resumes == 1 && strstr(trail, "power-down") < strstr(trail, "resume"), "Resume after completion below");
    UasPower(PowerSystemShutdown, 1);
    check(suspends == 2 && resumes == 1, "shutdown suspends");
    UasPower(PowerSystemWorking, 1);
    check(resumes == 1, "no Resume after shutdown");
    Removed();
    UasDevice(0);
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS, "Bulk-Only starts");
    UasPower(PowerSystemSleeping3, 0);
    UasPower(PowerSystemWorking, 0);
    UasPower(PowerSystemShutdown, 0);
    check(suspends == 0 && resumes == 0, "Bulk-Only power unchanged");
    Removed();
    UasDevice(1);
    failPowerThread = 1;
    unitsToArrive = 1;
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_INSUFFICIENT_RESOURCES && creates == 1 && deletes == 1 && stops == 1,
          "power thread failure stops and deletes only the engine");
    Removed();
    UasDevice(1);
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS, "queued power stop starts");
    memset(&irp2, 0, sizeof(irp2));
    irp2.Cur = MSWDM_STACK - 1;
    irp2.Stack[irp2.Cur].MajorFunction = IRP_MJ_POWER;
    irp2.Stack[irp2.Cur].MinorFunction = IRP_MN_SET_POWER;
    irp2.Stack[irp2.Cur].Parameters.Power.Type = SystemPowerState;
    irp2.Stack[irp2.Cur].Parameters.Power.State.SystemState = PowerSystemSleeping3;
    check(driver.MajorFunction[IRP_MJ_POWER](fdo, &irp2) == STATUS_PENDING, "sleep queued before stop");
    check(Pnp(IRP_MN_STOP_DEVICE) == STATUS_SUCCESS && suspends == 0 && irp2.Completed == 1,
          "stop closes admission before queued sleep, worker drained before engine deletion");
    Removed();
    UasDevice(1);
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS, "pending wake stop starts");
    UasPower(PowerSystemSleeping3, 1);
    belowPending = 1;
    memset(&irp2, 0, sizeof(irp2));
    irp2.Cur = MSWDM_STACK - 1;
    irp2.Stack[irp2.Cur].MajorFunction = IRP_MJ_POWER;
    irp2.Stack[irp2.Cur].MinorFunction = IRP_MN_SET_POWER;
    irp2.Stack[irp2.Cur].Parameters.Power.Type = SystemPowerState;
    irp2.Stack[irp2.Cur].Parameters.Power.State.SystemState = PowerSystemWorking;
    check(driver.MajorFunction[IRP_MJ_POWER](fdo, &irp2) == STATUS_PENDING && heldIrp == &irp2,
          "wake remains below before stop");
    belowPending = 0;
    Forget();
    check(SendOn(&irp, IRP_MJ_PNP, IRP_MN_STOP_DEVICE) == STATUS_SUCCESS && resumes == 0, "stop need not wait for wake still below");
    check(strstr(trail, "withdraw stop engine-stop") != NULL,
          "stop withdraws the storage declaration before engine detach");
    check(SendOn(&irp, IRP_MJ_PNP, IRP_MN_START_DEVICE) == STATUS_SUCCESS, "restart before old wake completes");
    UasPower(PowerSystemSleeping3, 1);
    heldIrp = NULL;
    IofCompleteRequest(&irp2, 0);
    PumpPower();
    check(irp2.Completed == 1 && resumes == 0, "old wake completion cannot resume a new engine");
    UasPower(PowerSystemWorking, 1);
    check(resumes == 1, "new engine resumes only for its own wake");
    Removed();
    for (k = 0; k < 2; k++) {
        UasDevice(1);
        powerWdm = k;
        powerRefusal = 1;
        check(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS, "worker handle fallback starts");
        UasPower(PowerSystemSleeping3, 1);
        UasPower(PowerSystemWorking, 1);
        Removed();
        check(suspends == 1 && resumes == 1 && powerThread == NULL,
              "worker handle and WDM 1.0 lifetime routes drain power and end");
    }
    for (k = 0; k < 2; k++) {
        UasDevice(1);
        uasAnswer = refusals[k];
        check(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS && creates == 2 && deletes == 1 &&
              createdTables[0] == &RdcuUasClass && createdTables[1] == &RdcuMsClass,
              "engine refusal deletes its host then binds Bulk-Only");
        Removed();
    }
    UasDevice(1);
    uasAnswer = RDCUCL_E_GONE;
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_NO_SUCH_DEVICE && creates == 1 && deletes == 1,
          "other engine failure ends bind without fallback");
    Removed();
    UasDevice(1);
    createAnswer = RDCUCL_E_NOMEM;
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_INSUFFICIENT_RESOURCES && creates == 1 && deletes == 0,
          "engine host allocation failure ends bind");
    Removed();
    UasDevice(1);
    failUnitCreate = 1;
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_INSUFFICIENT_RESOURCES && creates == 2 && deletes == 1 && stops == 1,
          "unit host allocation failure stops and deletes the engine");
    check(powerThread == NULL, "unit host allocation failure ends the worker");
    Removed();
    UasDevice(1);
    unitAnswer = RDCUCL_E_PARAM;
    check(!NT_SUCCESS(Pnp(IRP_MN_START_DEVICE)) && creates == 2 && deletes == 2 && stops == 1,
          "failed unit host unwinds both hosts without fallback");
    check(powerThread == NULL, "failed unit start ends the worker");
    Removed();
    for (k = 0; k < 3; k++) {
        platNt = (k != 1);
        check(DriverEntry(&driver, NULL) == STATUS_SUCCESS, "UAS side chosen before add");
        platNt = 0;
        UasDevice(1);
        values[0].Name = "RdcUsbUasFastReset";
        values[0].Type = REG_DWORD;
        values[0].Length = 4;
        values[0].Value = 0;
        valueCount = 1;
        /* The log side is already chosen; notices still identify its device. */
        unitsToArrive = 1;
        check(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS && creates == 2 &&
              strstr(trail, "engine-start") < strstr(trail, "units-start"), "engine starts before units");
        check(lastValues[0] == 0 && lastValues[1] == 0 && keysOpen == 0,
              "engine settings read from the driver key, other setting defaulted");
        check(strstr(logText, "UAS path bound") != NULL && (strcmp(RdcuMsWdSide()->Name, "log") == 0 ? strstr(logText, "arrived") != NULL :
               sideLastFe == fdo->DeviceExtension),
              "UAS choice logged and unit notice reaches the side with the front end device");
        if (strcmp(RdcuMsWdSide()->Name, "nt") == 0) {
            check(classCalls == 1 && askedBases[0] == &RdcuMsUwClass,
                  "side wraps the UAS unit table, never the engine table");
        }
        check(uasGate != NULL && RdcuMsUwEnter(uasGate) != NULL, "count a call in flight at stop");
        a = allocated;
        Forget();
        check(Pnp(endings[k]) == STATUS_SUCCESS, "UAS stop request succeeds");
        check(drainCall == 1 && strstr(trail, "engine-stop") < strstr(trail, "units-stop") &&
              strstr(trail, "units-delete") < strstr(trail, "engine-delete"), "drain then engine stop, units stop, reverse deletion");
        check(deletes == 2 && stops == 2, "both hosts stopped and deleted once");
        if (endings[k] == IRP_MN_REMOVE_DEVICE) {
            check(allocated == a - 2, "removal releases both hosts and device");
            FreeDevice(fdo);
            fdo = NULL;
        } else {
            Removed();
        }
    }
    platVmm = 1;
    iosOffered = 1;
    check(DriverEntry(&driver, NULL) == STATUS_SUCCESS && RdcuMsWdSide() == &iosSide,
          "Windows 95 UAS uses the I/O Supervisor side");
    UasDevice(1);
    check(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS && uasGate != NULL &&
          uasGate->Xport.MaxXfer == 65536UL, "Windows 95 UAS gives its upper side 64 KiB");
    Removed();
    iosOffered = platVmm = 0;
    uasMode = 0;
    idMode = 0;
    check(DriverEntry(&driver, NULL) == STATUS_SUCCESS, "UAS test restores the log side");
}
#endif

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcumswtBody)
{
    TestMatch();
    TestDriverEntry();
    TestAddDevice();
    TestStart();
    TestStartFails();
#if defined(RDCUMS_WD_UAS)
    TestUas();
#endif
    TestPending();
    TestSurprise();
    TestQueries();
    TestUnits();
    TestBinding();
    TestHolds();
#if !defined(_WIN64)
    TestSide();
#endif
#if defined(RDCUMS_WD_IOS) && !defined(_WIN64)
    check(RdcuMsBootSys.Bridge == 1, "storage SYS publishes bridge version 1");
    check(RdcuMsBootSys.Handoff == 1, "storage SYS publishes handoff version 1");
    TestIosSide();
    TestBootPdo();
#if defined(RDCUMS_WD_BOOT)
    TestBoot();
#endif
#endif
    check(allocated == 0, "no memory or device left");
    check(heldLocks == 0, "no lock left held");
    printf("rdcumswt: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
