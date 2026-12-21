/*
 * rdcusrwt.c - the host test of the serial front end and its NT side
 * (src/class/serial/rdcusrwd.c and rdcusrnt.c; design record 0038,
 * section 7; question 716), with the side's part with no system header
 * (rdcusrnp.c), the core's pure part (rdcusrac.c) and src/common's
 * rdcuclut.c, over the test's small kernel (tests/host/srntk), a WDM host,
 * a platform answer and a serial core of the test's own, by
 * scripts/test-srnt.ps1; and the front end's choice of the VCOMM side
 * under VMM (record 0038, section 10; question 728) with that side's WDM
 * part and its part with no system header (rdcusrvw.c, rdcusrvp.c) over
 * a VMM and VCOMM of the test's. One thread: the DPCs and the timer run when the
 * test runs them; a wait that nothing the test runs can end fails.
 *
 * What the fakes hold to (record 0013, sections 5, 5.1 and 16.2; record
 * 0038, sections 2 and 5): no entry of the core called with a spin lock
 * held, none called during the detach but from a callback, no request
 * completed twice or with its cancel routine still set.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ntddk.h"
#include "ntddser.h"
#include "rdcuclwh.h"
#include "rdcuclaw.h"
#include "rdcuclut.h"
#include "rdcuplat.h"
#include "rdcusrwd.h"
#include "rdcusrnp.h"
#include "rdcusrch.h"
#include "rdcusrvp.h"
#include "rdcusrpd.h"

static int g_fail, g_checks;

static void Check(int ok, const char *file, int line, const char *what)
{
    g_checks++;
    if (!ok) {
        g_fail++;
        printf("FAIL: %s:%d: %s\n", file, line, what);
        fflush(stdout);
    }
}

#define CHECK(c) Check((c) != 0, __FILE__, __LINE__, #c)

NTSTATUS DriverEntry(PDRIVER_OBJECT Driver, PUNICODE_STRING Path);

/* ------------------------------------------------------------------ */
/* The kernel                                                         */
/* ------------------------------------------------------------------ */

static PKEVENT g_numberLock;
static int g_watchChildStop;
static int g_locks;                 /* spin locks held */
static ULONG g_now = 1000;          /* ms */
static int g_sleeps;
static int g_childClose;
static PDEVICE_OBJECT g_pendingLower;
static PIRP g_pendingStart;
static int g_earlyStartWait;
static int g_captureNoHolds, g_holdWaitReturned;
static PKEVENT g_noHolds;
static int g_badwaits;
static void (*g_waithook)(PKEVENT e);

void InsertTailList(PLIST_ENTRY h, PLIST_ENTRY e)
{
    e->Flink = h;
    e->Blink = h->Blink;
    h->Blink->Flink = e;
    h->Blink = e;
}

void RemoveEntryList(PLIST_ENTRY e)
{
    e->Blink->Flink = e->Flink;
    e->Flink->Blink = e->Blink;
    e->Flink = e->Blink = e;
}

void KeInitializeSpinLock(PKSPIN_LOCK l) { l->Held = 0; }

void KeAcquireSpinLock(PKSPIN_LOCK l, KIRQL *irql)
{
    CHECK(l->Held == 0);
    l->Held = 1;
    g_locks++;
    *irql = 0;
}

void KeReleaseSpinLock(PKSPIN_LOCK l, KIRQL irql)
{
    (void)irql;
    CHECK(l->Held == 1);
    l->Held = 0;
    g_locks--;
}

void KeAcquireSpinLockAtDpcLevel(PKSPIN_LOCK l) { KIRQL i; KeAcquireSpinLock(l, &i); }
void KeReleaseSpinLockFromDpcLevel(PKSPIN_LOCK l) { KeReleaseSpinLock(l, 0); }

void KeInitializeEvent(PKEVENT e, int type, BOOLEAN state)
{
    e->Type = type;
    e->Signalled = state;
    if (!g_numberLock && type == SynchronizationEvent && state)
        g_numberLock = e;
    if (g_captureNoHolds && type == NotificationEvent) {
        g_noHolds = e;
        g_captureNoHolds = 0;
    }
}

LONG KeSetEvent(PKEVENT e, LONG inc, BOOLEAN wait)
{
    LONG was = e->Signalled;
    (void)inc;
    (void)wait;
    e->Signalled = 1;
    return was;
}

void KeClearEvent(PKEVENT e) { e->Signalled = 0; }

NTSTATUS KeWaitForSingleObject(PVOID o, int reason, int mode, BOOLEAN alertable, PLARGE_INTEGER timeout)
{
    PKEVENT e = (PKEVENT)o;
    (void)reason;
    (void)mode;
    (void)alertable;
    CHECK(g_locks == 0);
    if (timeout == NULL && !e->Signalled && g_pendingStart != NULL) {
        PIRP irp = g_pendingStart;
        PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(irp);
        PIO_COMPLETION_ROUTINE complete = sl->CompletionRoutine;

        if (g_earlyStartWait) {
            g_earlyStartWait = 0;
            return STATUS_TIMEOUT;
        }
        CHECK(sl->Context == e);
        g_pendingStart = NULL;
        sl->CompletionRoutine = NULL;
        irp->IoStatus.Status = STATUS_SUCCESS;
        CHECK(complete(g_pendingLower, irp, e) == STATUS_MORE_PROCESSING_REQUIRED);
    }
    if (e == g_noHolds && timeout == NULL) {
        if (!g_holdWaitReturned) {
            e->Signalled = 0;
            g_holdWaitReturned = 1;
            return STATUS_UNSUCCESSFUL;
        }
        /* Model the outstanding owner releasing its last hold. */
        e->Signalled = 1;
        g_noHolds = NULL;
    }
    if (!e->Signalled && g_waithook != NULL) {
        g_waithook(e);
    }
    if (!e->Signalled) {
        g_badwaits++;
        printf("FAIL: a wait nothing ends\n");
        g_fail++;
        return STATUS_SUCCESS;
    }
    if (e->Type == SynchronizationEvent) {
        e->Signalled = 0;
    }
    return STATUS_SUCCESS;
}

static void (*g_delayHook)(void);

NTSTATUS KeDelayExecutionThread(int mode, BOOLEAN alertable, PLARGE_INTEGER interval)
{
    (void)mode;
    (void)alertable;
    CHECK(g_locks == 0);
    if (g_childClose) {
        Check(0, __FILE__, __LINE__, "child removal must not wait for the parent from PortClose");
        exit(1);
    }
    if (g_delayHook != NULL) {
        void (*hook)(void) = g_delayHook;
        g_delayHook = NULL;
        hook();
    }
    g_sleeps++;
    g_now += (ULONG)(-interval->QuadPart / 10000);
    return STATUS_SUCCESS;
}

void RdcuClAwWaitSignal(void *object)
{
    while (KeWaitForSingleObject(object, Executive, KernelMode, FALSE, NULL) != STATUS_SUCCESS) {
        g_now++;
    }
}

#define MAX_TIMERS 16
static PKTIMER g_timers[MAX_TIMERS];
static PKDPC g_dpcq[64];
static int g_ndpc;

void KeInitializeTimer(PKTIMER t) { t->Set = 0; t->Dpc = NULL; }

BOOLEAN KeSetTimer(PKTIMER t, LARGE_INTEGER due, PKDPC dpc)
{
    int i, was = t->Set;
    CHECK(due.QuadPart < 0);
    t->Set = 1;
    t->Due = (LONGLONG)g_now + (-due.QuadPart / 10000);
    t->Dpc = dpc;
    for (i = 0; i < MAX_TIMERS && g_timers[i] != t; i++) {
    }
    if (i == MAX_TIMERS) {
        for (i = 0; i < MAX_TIMERS && g_timers[i] != NULL; i++) {
        }
        if (i < MAX_TIMERS) {
            g_timers[i] = t;
        }
    }
    return (BOOLEAN)was;
}

BOOLEAN KeCancelTimer(PKTIMER t)
{
    int was = t->Set;
    t->Set = 0;
    return (BOOLEAN)was;
}

void KeInitializeDpc(PKDPC d, PKDEFERRED_ROUTINE r, PVOID ctx)
{
    d->Routine = r;
    d->Context = ctx;
    d->Queued = 0;
}

BOOLEAN KeInsertQueueDpc(PKDPC d, PVOID a1, PVOID a2)
{
    (void)a1;
    (void)a2;
    if (d->Queued) {
        return FALSE;
    }
    d->Queued = 1;
    g_dpcq[g_ndpc++] = d;
    return TRUE;
}

/* Runs the queued DPCs until none is queued. */
static void RunDpcs(void)
{
    int guard = 0;
    while (g_ndpc > 0 && guard++ < 1000) {
        PKDPC d = g_dpcq[0];
        memmove(g_dpcq, g_dpcq + 1, (size_t)(--g_ndpc) * sizeof(g_dpcq[0]));
        d->Queued = 0;
        CHECK(g_locks == 0);
        d->Routine(d, d->Context, NULL, NULL);
        CHECK(g_locks == 0);
    }
}

/* Queue due timers without running their DPCs. */
static void AdvanceClock(ULONG ms)
{
    int i;
    g_now += ms;
    for (i = 0; i < MAX_TIMERS; i++) {
        PKTIMER t = g_timers[i];
        if (t != NULL && t->Set && t->Due <= (LONGLONG)g_now) {
            t->Set = 0;
            (void)KeInsertQueueDpc(t->Dpc, NULL, NULL);
        }
    }
}

static void Advance(ULONG ms)
{
    AdvanceClock(ms);
    RunDpcs();
}

LONG InterlockedIncrement(LONG *v) { return ++*v; }
LONG InterlockedDecrement(LONG *v) { return --*v; }

PDRIVER_CANCEL SrntkSetCancelRoutine(PIRP irp, PDRIVER_CANCEL r)
{
    PDRIVER_CANCEL was = irp->CancelRoutine;
    irp->CancelRoutine = r;
    return was;
}

static int g_cancelLock;
void IoReleaseCancelSpinLock(KIRQL irql)
{
    (void)irql;
    CHECK(g_cancelLock == 1);
    g_cancelLock = 0;
}

void IofCompleteRequest(PIRP irp, int boost)
{
    (void)boost;
    CHECK(g_locks == 0);
    CHECK(irp->CancelRoutine == NULL);
    if (g_watchChildStop && irp->Stack[0].MajorFunction == IRP_MJ_READ)
        CHECK(g_numberLock && g_numberLock->Signalled);
    irp->Completed++;
    CHECK(irp->Completed == 1);
}

PVOID ExAllocatePoolWithTag(int type, ULONG n, ULONG tag) { (void)type; (void)tag; return calloc(1, n); }
void ExFreePool(PVOID p) { free(p); }

#define MAX_DEVS 320
static PDEVICE_OBJECT g_devs[MAX_DEVS];
static int g_ndevs;

static int WEq(const WCHAR *a, const WCHAR *b)
{
    while (*a != 0 && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

static void WSet(WCHAR *d, const char *s)
{
    while ((*d++ = (WCHAR)(UCHAR)*s++) != 0) {
    }
}

static int WIs(const WCHAR *w, const char *s)
{
    WCHAR t[80];
    WSet(t, s);
    return WEq(w, t);
}

static void (*g_vcommUnload)(PDRIVER_OBJECT);
static int g_noChildDevice;
static int g_childFailAt;

NTSTATUS IoCreateDevice(PDRIVER_OBJECT driver, ULONG extension, PUNICODE_STRING name, ULONG type,
                        ULONG characteristics, BOOLEAN exclusive, PDEVICE_OBJECT *out)
{
    PDEVICE_OBJECT d;
    int i;
    (void)exclusive;
    if (characteristics == FILE_AUTOGENERATED_DEVICE_NAME &&
        (g_noChildDevice || (g_childFailAt && --g_childFailAt == 0)))
        return STATUS_INSUFFICIENT_RESOURCES;
    if (name != NULL) {
        for (i = 0; i < g_ndevs; i++) {
            if (!g_devs[i]->Deleted && WEq(g_devs[i]->Name, name->Buffer)) {
                return STATUS_OBJECT_NAME_COLLISION;
            }
        }
    }
    if (g_ndevs == MAX_DEVS) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    d = (PDEVICE_OBJECT)calloc(1, sizeof(DEVICE_OBJECT));
    d->DeviceExtension = calloc(1, extension);
    d->DriverObject = driver;
    d->DeviceType = type;
    d->Flags = DO_DEVICE_INITIALIZING;
    if (name != NULL) {
        if (WIs(name->Buffer, "\\Device\\RdcuSerialVcomm"))
            g_vcommUnload = driver->DriverUnload;
        memcpy(d->Name, name->Buffer, name->Length);
    }
    g_devs[g_ndevs++] = d;
    *out = d;
    return STATUS_SUCCESS;
}

void IoDeleteDevice(PDEVICE_OBJECT d) { CHECK(!d->Deleted); d->Deleted = 1; }

static int g_invalidations;
/* The parent's devnodes: one for each socket, Enum\\USB\\<device>\\<instance>,
   and the driver key each holds. g_instanceForm: the hub instance the system
   put before the port, or Windows 98's own counter. */
static int g_locationPort[2] = { 1, 2 };
static int g_queryParentId;
static int g_noLocation, g_legacyBus;
static ULONG g_bus;                    /* another value at every read, as on 98 and ME */
static int g_locationText;             /* 0: none stored yet */
static const char *g_instanceForm = "5&Hub1&0&%d", *g_rawInstance;
static ULONG g_rawSequence;
static int g_enumOpen, g_enumFail, g_driverValueType = 1;
#define ENUM_DEVICE_KEY ((HANDLE)0x2000)
#define ENUM_SOCKETS 12

void IoInvalidateDeviceRelations(PDEVICE_OBJECT pdo, DEVICE_RELATION_TYPE type)
{
    CHECK(!pdo->Deleted && type == BusRelations);
    g_invalidations++;
}

void ObDereferenceObject(PVOID object)
{
    PDEVICE_OBJECT device = (PDEVICE_OBJECT)object;
    CHECK(device->References > 0);
    device->References--;
}

void ObReferenceObject(PVOID object)
{
    PDEVICE_OBJECT device = (PDEVICE_OBJECT)object;
    CHECK(!device->Deleted);
    device->References++;
}

NTSTATUS IoGetDeviceProperty(PDEVICE_OBJECT pdo, DEVICE_REGISTRY_PROPERTY property,
                             ULONG size, PVOID data, PULONG bytes)
{
    WCHAR *location = (WCHAR *)data;

    if (g_noLocation) {
        if (g_legacyBus && property == DevicePropertyLegacyBusType) {
            CHECK(size >= sizeof(ULONG));
            *(ULONG *)data = pdo->Adapter ? 5 : 1;
            *bytes = sizeof(ULONG);
            return STATUS_SUCCESS;
        }
        return STATUS_NOT_SUPPORTED;
    }
    if (property == DevicePropertyBusNumber) {
        CHECK(size >= sizeof(ULONG));
        *(ULONG *)data = g_bus += 0x40;
        *bytes = sizeof(ULONG);
        return STATUS_SUCCESS;
    }
    if (property == DevicePropertyDriverKeyName) {
        CHECK(size >= 11 * sizeof(WCHAR));
        WSet(location, "Ports\\0001");
        location[8] = (WCHAR)('0' + g_locationPort[pdo->Adapter] / 10);
        location[9] = (WCHAR)('0' + g_locationPort[pdo->Adapter] % 10);
        *bytes = 11 * sizeof(WCHAR);
        return STATUS_SUCCESS;
    }
    /* The product string, the same for every adapter of a model. */
    if (property != DevicePropertyLocationInformation || !g_locationText)
        return STATUS_NOT_SUPPORTED;
    CHECK(size >= 22);
    WSet(location, "USB Serial");
    *bytes = 11 * sizeof(WCHAR);
    return STATUS_SUCCESS;
}

#define MAX_LINKS 16
static WCHAR g_links[MAX_LINKS][40];
static WCHAR g_linkTo[MAX_LINKS][40];
static int g_failSavedLink, g_vanishingLink;

NTSTATUS IoCreateSymbolicLink(PUNICODE_STRING link, PUNICODE_STRING target)
{
    int i, free_at = -1;
    CHECK(g_locks == 0);
    for (i = 0; i < MAX_LINKS; i++) {
        if (g_links[i][0] == 0) {
            if (free_at < 0) {
                free_at = i;
            }
        } else if (WEq(g_links[i], link->Buffer)) {
            if (g_vanishingLink == i + 1) {
                g_links[i][0] = 0;
                g_vanishingLink = 0;
            }
            return STATUS_OBJECT_NAME_COLLISION;
        }
    }
    if (g_failSavedLink && WEq(link->Buffer, L"\\DosDevices\\COM29")) {
        g_failSavedLink = 0;
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    memcpy(g_links[free_at], link->Buffer, link->Length);
    g_links[free_at][link->Length / 2] = 0;
    memcpy(g_linkTo[free_at], target->Buffer, target->Length);
    g_linkTo[free_at][target->Length / 2] = 0;
    return STATUS_SUCCESS;
}

NTSTATUS IoDeleteSymbolicLink(PUNICODE_STRING link)
{
    int i;
    for (i = 0; i < MAX_LINKS; i++) {
        if (g_links[i][0] != 0 && WEq(g_links[i], link->Buffer)) {
            g_links[i][0] = 0;
            return STATUS_SUCCESS;
        }
    }
    Check(0, __FILE__, __LINE__, "a link deleted that was not made");
    return STATUS_UNSUCCESSFUL;
}

/* The link of COMn, or -1. */
static int LinkOf(const char *com)
{
    char full[40];
    int i;
    sprintf(full, "\\DosDevices\\%s", com);
    for (i = 0; i < MAX_LINKS; i++) {
        if (g_links[i][0] != 0 && WIs(g_links[i], full)) {
            return i;
        }
    }
    return -1;
}

void RtlInitUnicodeString(PUNICODE_STRING s, const WCHAR *text)
{
    USHORT n = 0;
    while (text[n] != 0) {
        n++;
    }
    s->Buffer = (PWSTR)text;
    s->Length = (USHORT)(n * 2);
    s->MaximumLength = (USHORT)(n * 2 + 2);
}

#define MAX_VALUES 64
static WCHAR g_valName[MAX_VALUES][RDCUSR_VX_DEVICE_ID_BYTES];
static WCHAR g_valData[MAX_VALUES][300];

/* The levels of HARDWARE\\DEVICEMAP\\SERIALCOMM that exist (a clean Windows 95
   has the first only): the write reports the missing one until ZwCreateKey,
   asked parent first, makes it. */
#define MAP_HARDWARE 1
#define MAP_DEVICEMAP 2
#define MAP_SERIALCOMM 4
static int g_mapHave = 7, g_keyCreates, g_createFails, g_createCollides, g_keyOpen, g_keyOrder;
static int g_failWrite, g_writes, g_failLevel = -1;
static ULONG g_createOptions;

NTSTATUS ZwCreateKey(PHANDLE key, ULONG access, OBJECT_ATTRIBUTES *attrs, ULONG title,
                     PUNICODE_STRING cls, ULONG options, PULONG disposition)
{
    static const char *const level[] = {
        "\\Registry\\Machine\\Hardware", "\\Registry\\Machine\\Hardware\\DeviceMap",
        "\\Registry\\Machine\\Hardware\\DeviceMap\\SerialComm" };
    int n;

    for (n = 0; n < 3 && !WIs(attrs->ObjectName->Buffer, level[n]); n++) {
    }
    CHECK(n < 3 && access == KEY_SET_VALUE && !attrs->RootDirectory && !title && !cls && !disposition);
    CHECK(options == 0);
    g_keyCreates++;
    g_createOptions = options;
    if (n >= 3 || g_createFails || n == g_failLevel)
        return STATUS_ACCESS_DENIED;
    CHECK(n == 0 || (g_mapHave & (1 << (n - 1))));
    g_keyOrder = g_keyOrder * 4 + n + 1;
    if (g_createCollides && n == 2) {
        g_mapHave |= 4;
        return STATUS_OBJECT_NAME_COLLISION;
    }
    g_mapHave |= 1 << n;
    g_keyOpen++;
    *key = (HANDLE)(0x1800 + n);
    return STATUS_SUCCESS;
}

NTSTATUS RtlWriteRegistryValue(ULONG rel, const WCHAR *path, const WCHAR *name, ULONG type, PVOID data, ULONG len)
{
    int i, n;
    g_writes++;
    if ((g_failWrite == 1 && g_writes == 1) || (g_failWrite == 2 && g_mapHave == 7 && g_writes > 1))
        return STATUS_UNSUCCESSFUL;
    if (g_mapHave != 7)
        return (g_mapHave & MAP_DEVICEMAP) ? STATUS_OBJECT_NAME_NOT_FOUND : STATUS_OBJECT_PATH_NOT_FOUND;
    CHECK(rel == RTL_REGISTRY_DEVICEMAP && WIs(path, "SERIALCOMM") && type == REG_SZ);
    CHECK(len <= sizeof(g_valData[0]));
    for (i = 0; i < MAX_VALUES && g_valName[i][0] != 0 && !WEq(g_valName[i], name); i++) {
    }
    for (n = 0; name[n]; n++) {
    }
    CHECK(i < MAX_VALUES && (n + 1) * sizeof(WCHAR) <= sizeof(g_valName[0]));
    if (i == MAX_VALUES || (n + 1) * sizeof(WCHAR) > sizeof(g_valName[0]))
        return STATUS_INSUFFICIENT_RESOURCES;
    memcpy(g_valName[i], name, (n + 1) * sizeof(WCHAR));
    memcpy(g_valData[i], data, len);
    return STATUS_SUCCESS;
}

NTSTATUS RtlDeleteRegistryValue(ULONG rel, const WCHAR *path, const WCHAR *name)
{
    int i;
    CHECK(rel == RTL_REGISTRY_DEVICEMAP && WIs(path, "SERIALCOMM"));
    for (i = 0; i < MAX_VALUES; i++) {
        if (g_valName[i][0] != 0 && WEq(g_valName[i], name)) {
            g_valName[i][0] = 0;
            return STATUS_SUCCESS;
        }
    }
    Check(0, __FILE__, __LINE__, "a value deleted that was not written");
    return STATUS_UNSUCCESSFUL;
}

/* The SERIALCOMM value of a device name, or NULL. */
static const WCHAR *ValueOf(const char *dev)
{
    int i;
    for (i = 0; i < MAX_VALUES; i++) {
        if (g_valName[i][0] != 0 && WIs(g_valName[i], dev)) {
            return g_valData[i];
        }
    }
    return NULL;
}

static ULONG g_minPortStored;       /* 0: none stored */
#define VCOMM_NONE 0xFFFFFFFFUL
static ULONG g_vcommStored = VCOMM_NONE;
static int g_adapter;
static int g_serialIndex[2];
static int g_interfaceBase[2];

typedef struct ChildKey {
    WCHAR Id[52], Port[16], Friendly[80];
    NTSTATUS OpenStatus, PortStatus, FriendlyStatus;
    int UnterminatedPort;
} CHILD_KEY;

static CHILD_KEY g_hw[128];
static const CHILD_KEY *g_foreignTwin;
static int g_rwBeforeStart;
static NTSTATUS (*g_portWrite)(void);
static int g_failFriendlyWrite, g_failPortRestore;

NTSTATUS ZwSetValueKey(HANDLE key, PUNICODE_STRING name, ULONG index, ULONG type, PVOID data, ULONG bytes)
{
    CHILD_KEY *hw = &g_hw[(ULONG)key - 2];
    WCHAR *out = WEq(name->Buffer, L"PortName") ? hw->Port : hw->Friendly;

    CHECK(index == 0 && type == REG_SZ);
    CHECK(out == hw->Port || WEq(name->Buffer, L"FriendlyName"));
    CHECK(bytes <= (out == hw->Port ? sizeof(hw->Port) : sizeof(hw->Friendly)));
    if (g_portWrite && out == hw->Port) {
        NTSTATUS (*probe)(void) = g_portWrite;
        g_portWrite = NULL;
        return probe();
    }
    if (out == hw->Friendly && g_failFriendlyWrite) {
        g_failFriendlyWrite = 0;
        return STATUS_UNSUCCESSFUL;
    }
    if (out == hw->Port && g_failPortRestore && WIs((const WCHAR *)data, "COM4")) {
        g_failPortRestore = 0;
        return STATUS_ACCESS_DENIED;
    }
    memcpy(out, data, bytes);
    g_rwBeforeStart++;
    return STATUS_SUCCESS;
}

NTSTATUS IoOpenDeviceRegistryKey(PDEVICE_OBJECT pdo, ULONG which, ULONG access, PHANDLE key)
{
    if (which == PLUGPLAY_REGKEY_DEVICE) {
        CHECK(access == KEY_READ || access == (KEY_READ | KEY_SET_VALUE));
        if (!pdo->HardwareKey)
            return STATUS_OBJECT_NAME_NOT_FOUND;
        if (g_hw[pdo->HardwareKey - 1].OpenStatus)
            return g_hw[pdo->HardwareKey - 1].OpenStatus;
        *key = (HANDLE)(pdo->HardwareKey + 1);
        return STATUS_SUCCESS;
    }
    CHECK(which == PLUGPLAY_REGKEY_DRIVER && access == KEY_READ);
    g_adapter = pdo->Adapter;
    *key = (HANDLE)1;
    return STATUS_SUCCESS;
}

NTSTATUS ZwQueryValueKey(HANDLE key, PUNICODE_STRING name, int cls, PVOID info, ULONG len, PULONG got)
{
    PKEY_VALUE_PARTIAL_INFORMATION kv = (PKEY_VALUE_PARTIAL_INFORMATION)info;
    WCHAR n[64];
    CHECK(cls == KeyValuePartialInformation);
    if (key > ENUM_DEVICE_KEY) {
        ULONG socket = (ULONG)key - (ULONG)ENUM_DEVICE_KEY - 1;

        CHECK(WEq(name->Buffer, L"Driver"));
        if (!socket)                    /* a devnode with no driver */
            return STATUS_OBJECT_NAME_NOT_FOUND;
        kv->Type = g_driverValueType;
        /* Each earlier socket's text begins like the one looked for. */
        WSet((WCHAR *)kv->Data, "PORTS\\0001");
        ((WCHAR *)kv->Data)[8] = (WCHAR)('0' + socket / 10);
        ((WCHAR *)kv->Data)[9] = (WCHAR)('0' + socket % 10);
        kv->DataLength = 11 * sizeof(WCHAR);
        *got = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + kv->DataLength;
        CHECK(len >= *got);
        return STATUS_SUCCESS;
    }
    if (key != (HANDLE)1) {
        CHILD_KEY *hw = &g_hw[(ULONG)key - 2];
        UNICODE_STRING text;
        int port = WEq(name->Buffer, L"PortName");
        NTSTATUS status = port ? hw->PortStatus : hw->FriendlyStatus;
        ULONG bytes;

        CHECK(port || WEq(name->Buffer, L"FriendlyName"));
        if (status)
            return status;
        RtlInitUnicodeString(&text, port ? hw->Port : hw->Friendly);
        if (!text.Length)
            return STATUS_OBJECT_NAME_NOT_FOUND;
        bytes = port && hw->UnterminatedPort ? text.Length : text.MaximumLength;
        *got = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + bytes;
        if (len < *got)
            return STATUS_BUFFER_TOO_SMALL;
        kv->Type = REG_SZ;
        kv->DataLength = bytes;
        memcpy(kv->Data, text.Buffer, bytes);
        return STATUS_SUCCESS;
    }
    memset(n, 0, sizeof(n));
    memcpy(n, name->Buffer, name->Length);
    if (g_vcommStored != VCOMM_NONE && WIs(n, "RdcUsbSerialVcomm")) {
        CHECK(len >= FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + 4);
        kv->Type = REG_DWORD;
        kv->DataLength = 4;
        kv->Data[0] = (UCHAR)g_vcommStored;
        kv->Data[1] = kv->Data[2] = kv->Data[3] = 0;
        *got = 16;
        return STATUS_SUCCESS;
    }
    if (g_minPortStored == 0 || !WIs(n, "RdcUsbSerialMinPort")) {
        return STATUS_UNSUCCESSFUL;
    }
    CHECK(len >= FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + 4);
    kv->Type = REG_DWORD;
    kv->DataLength = 4;
    kv->Data[0] = (UCHAR)g_minPortStored;
    kv->Data[1] = kv->Data[2] = kv->Data[3] = 0;
    *got = 16;
    return STATUS_SUCCESS;
}

NTSTATUS ZwClose(HANDLE h)
{
    if (h >= ENUM_DEVICE_KEY)
        g_enumOpen--;
    if ((ULONG_PTR)h >= 0x1800 && (ULONG_PTR)h < 0x1803)
        g_keyOpen--;
    return STATUS_SUCCESS;
}

static DEVICE_OBJECT g_lower;
static int g_nativeNt, g_hostedNt;
PDEVICE_OBJECT IoAttachDeviceToDeviceStack(PDEVICE_OBJECT self, PDEVICE_OBJECT target)
{
    (void)self;
    if (g_nativeNt && target->DriverObject == self->DriverObject)
        return target;
    return &g_lower;
}

void IoDetachDevice(PDEVICE_OBJECT target) { (void)target; }

void SrntkCopyToNext(PIRP irp) { (void)irp; }
void SrntkSkip(PIRP irp) { (void)irp; }

void SrntkSetCompletion(PIRP irp, PIO_COMPLETION_ROUTINE r, PVOID ctx)
{
    IoGetCurrentIrpStackLocation(irp)->CompletionRoutine = r;
    IoGetCurrentIrpStackLocation(irp)->Context = ctx;
}

void IoInitializeIrp(PIRP irp, USHORT size, CHAR stackSize)
{
    (void)stackSize;
    CHECK(size == sizeof(*irp));
    memset(irp, 0, size);
    irp->CurrentLocation = 1;
}

static int g_passedDown;
NTSTATUS IoCallDriver(PDEVICE_OBJECT d, PIRP irp)
{
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(irp);
    if (g_nativeNt && d != &g_lower)
        return d->DriverObject->MajorFunction[sl->MajorFunction](d, irp);
    CHECK(d == &g_lower);
    g_passedDown++;
    if (sl->MajorFunction == IRP_MJ_PNP && sl->MinorFunction == IRP_MN_QUERY_ID) {
        char text[64];
        WCHAR *instance;
        CHECK(sl->Parameters.QueryId.IdType == BusQueryInstanceID ||
              sl->Parameters.QueryId.IdType == BusQueryDeviceID);
        if (sl->Parameters.QueryId.IdType == BusQueryDeviceID) {
            strcpy(text, "USB\\Vid_1a86&Pid_7523");
        } else if (g_queryParentId) {
            sprintf(text, "%d-0000:00:04.0-%lu", g_locationPort[g_adapter], ++g_rawSequence);
        } else if (g_rawInstance) {
            strcpy(text, g_rawInstance);
        } else {
            irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
            return STATUS_NOT_SUPPORTED;
        }
        instance = (WCHAR *)calloc(strlen(text) + 1, sizeof(WCHAR));
        WSet(instance, text);
        irp->IoStatus.Information = (ULONG_PTR)instance;
    }
    if (g_earlyStartWait && sl->MajorFunction == IRP_MJ_PNP &&
        sl->MinorFunction == IRP_MN_START_DEVICE && sl->CompletionRoutine != NULL) {
        g_pendingLower = d;
        g_pendingStart = irp;
        irp->IoStatus.Status = STATUS_PENDING;
        return STATUS_PENDING;
    }
    irp->IoStatus.Status = STATUS_SUCCESS;
    if (sl->CompletionRoutine != NULL) {
        PIO_COMPLETION_ROUTINE r = sl->CompletionRoutine;
        sl->CompletionRoutine = NULL;
        if (r(d, irp, sl->Context) == STATUS_MORE_PROCESSING_REQUIRED) {
            return STATUS_SUCCESS;
        }
    }
    irp->Completed++;
    return STATUS_SUCCESS;
}

void PoStartNextPowerIrp(PIRP irp) { (void)irp; }
NTSTATUS PoCallDriver(PDEVICE_OBJECT d, PIRP irp) { return IoCallDriver(d, irp); }

/* ------------------------------------------------------------------ */
/* The platform, the log and the clock                                */
/* ------------------------------------------------------------------ */

static int g_vmm, g_nt = 1;
BOOLEAN IoIsWdmVersionAvailable(UCHAR major, UCHAR minor)
{
    return (BOOLEAN)(g_nativeNt && major == 1 && minor == 0x10);
}
void __stdcall RdcuPlatInit(const unsigned short *path, unsigned int bytes) { (void)path; (void)bytes; }
int __stdcall RdcuPlatIsVmm(void) { return g_vmm; }
int __stdcall RdcuPlatIsNt(void) { return g_nt; }
unsigned long __stdcall RdcuPlatFacts(void) { return 0; }
static int g_childFailureLogs;

BOOLEAN RdcuClLogLine(const char *text)
{
    if (strstr(text, "Ports child was not made"))
        g_childFailureLogs++;
    return TRUE;
}
ULONG RdcuClClockMs(void) { return g_now; }

/* ------------------------------------------------------------------ */
/* VMM and VCOMM, for the VCOMM side                                  */
/* ------------------------------------------------------------------ */

#include "rdcusrvx-host.h"

static AC_U8 g_controlBytes[32];
static AC_U32 g_identityWords[3] = { RDCUSR_VX_ENTRY_MAGIC, VX_CONTROL_ADDRESS };
static RDCUSR_VX_ENTRY g_published;
static AC_U32 g_registryTag;
static int g_haveEntry, g_haveTag, g_entryKey, g_entryHandles, g_failSetType;

AC_U8 *RdcuVpHostBytes(AC_U32 address)
{
    CHECK(address == VX_CONTROL_ADDRESS || address == VX_IDENTITY_ADDRESS);
    return address == VX_CONTROL_ADDRESS ? g_controlBytes : (AC_U8 *)g_identityWords;
}

AC_U32 RdcuPdRegOpen(AC_U32 root, const char *path)
{
    return g_entryKey && root == RDCUSR_VX_HKLM &&
           !strcmp(path, "Software\\Retro Driver Consortium\\RdcUsbSerial");
}

int RdcuPdRegQuery(AC_U32 key, const char *name, AC_U32 *kind, void *data, AC_U32 *bytes)
{
    CHECK(key == 1);
    if (g_haveTag && !strcmp(name, RDCUSR_VX_BOOT_VALUE) && *bytes == sizeof(AC_U32)) {
        *kind = RDCUSR_PD_DWORD;
        memcpy(data, &g_registryTag, *bytes);
        return 1;
    }
    if (g_haveEntry && !strcmp(name, RDCUSR_VX_ENTRY_VALUE) && *bytes == sizeof(g_published)) {
        *kind = RDCUSR_PD_BINARY;
        memcpy(data, &g_published, *bytes);
        return 1;
    }
    return 0;
}

void RdcuPdRegClose(AC_U32 key) { CHECK(key == 1); }
void RdcuPdLogRefusal(const RDCUSR_VX_WHY *why) { (void)why; CHECK(0); }

static int g_vxPublishes, g_vxAdds, g_vxIrq, g_vxKeys, g_vxScans, g_vxAddCalls;
static char g_vxName[48][8];
static const char *g_vxNamePointer[48];

unsigned long RDCUSR_VXCC RdcuVxHeapAlloc(unsigned long bytes) { return (unsigned long)calloc(1, bytes); }
void RDCUSR_VXCC RdcuVxHeapFree(unsigned long block) { free((void *)block); }
unsigned long RDCUSR_VXCC RdcuVxSystemTime(void) { return g_now; }
int RDCUSR_VXCC RdcuVxPagePresent(unsigned long page)
{
    if (page >= 0xc0000UL)
        return page == (VX_CONTROL_ADDRESS >> 12) || page == (VX_IDENTITY_ADDRESS >> 12);
    return 1;
}
unsigned long RDCUSR_VXCC RdcuVxScheduleEvent(unsigned long ref) { (void)ref; return 1; }
void RDCUSR_VXCC RdcuVxCancelEvent(unsigned long handle) { (void)handle; }
unsigned long RDCUSR_VXCC RdcuVxSetTimeout(unsigned long ms, unsigned long ref) { (void)ms; (void)ref; return 1; }
void RDCUSR_VXCC RdcuVxCancelTimeout(unsigned long handle) { (void)handle; }
void RDCUSR_VXCC RdcuVxWin32ToRing0(void *win32, void *ring0) { (void)win32; (void)ring0; }
void RDCUSR_VXCC RdcuVxRing0ToWin32(void *ring0, void *win32) { (void)ring0; (void)win32; }
unsigned long RDCUSR_VXCC RdcuVxIrqOff(void) { g_vxIrq++; return 0x200; }
void RDCUSR_VXCC RdcuVxIrqRestore(unsigned long flags) { (void)flags; g_vxIrq--; }

static const CHILD_KEY *g_devnodeKeys[32];

int RDCUSR_VXCC RdcuVxDeviceId(unsigned long devnode, char *id)
{
    const CHILD_KEY *hw;
    unsigned i;
    const char prefix[] = "RDCUSER\\PORT\\";

    if (devnode >= sizeof(g_devnodeKeys) / sizeof(g_devnodeKeys[0]) ||
        (hw = g_devnodeKeys[devnode]) == NULL)
        return 0;
    strcpy(id, prefix);
    for (i = 0; hw->Id[i]; i++)
        id[sizeof(prefix) - 1 + i] = (char)hw->Id[i];
    id[sizeof(prefix) - 1 + i] = 0;
    return 1;
}

KIRQL KeGetCurrentIrql(void) { return PASSIVE_LEVEL; }

void RdcuWtSetBootTag(AC_U32 tag)
{
    Check(!g_haveEntry && !g_haveTag, __FILE__, __LINE__,
          "Begin clears both stale values before publication");
    g_identityWords[2] = tag;
}

ULONGLONG KeQueryInterruptTime(void)
{
    return (ULONGLONG)g_now * 10000;
}

static LONGLONG g_fixedSystemTime;

void KeQuerySystemTime(PLARGE_INTEGER now)
{
    now->QuadPart = g_fixedSystemTime ? g_fixedSystemTime : g_now;
}

DWORD VMM_RegOpenKey(VMMHKEY root, const char *path, VMMHKEY *key)
{
    if (!RdcuPdRegOpen(root, path))
        return ERROR_FILE_NOT_FOUND;
    *key = 1;
    g_entryHandles++;
    return ERROR_SUCCESS;
}

DWORD VMM_RegCreateKey(VMMHKEY root, const char *path, VMMHKEY *key)
{
    g_entryKey = 1;
    return VMM_RegOpenKey(root, path, key);
}

DWORD VMM_RegDeleteValue(VMMHKEY key, const char *name)
{
    int *have;

    CHECK(key == 1 && g_entryHandles == 1 && !g_vxIrq);
    CHECK(!strcmp(name, RDCUSR_VX_ENTRY_VALUE) || !strcmp(name, RDCUSR_VX_BOOT_VALUE));
    have = !strcmp(name, RDCUSR_VX_ENTRY_VALUE) ? &g_haveEntry : &g_haveTag;
    if (!*have)
        return ERROR_FILE_NOT_FOUND;
    *have = 0;
    return ERROR_SUCCESS;
}

DWORD VMM_RegSetValueEx(VMMHKEY key, const char *name, DWORD reserved,
                      DWORD type, PBYTE data, DWORD bytes)
{
    CHECK(key == 1 && g_entryHandles == 1 && reserved == 0 && !g_vxIrq);
    if (type == (DWORD)g_failSetType)
        return 5;
    if (type == REG_DWORD && !strcmp(name, RDCUSR_VX_BOOT_VALUE) &&
        bytes == sizeof(g_registryTag)) {
        CHECK(!g_haveEntry);
        memcpy(&g_registryTag, data, bytes);
        g_haveTag = 1;
    } else if (type == REG_BINARY && !strcmp(name, RDCUSR_VX_ENTRY_VALUE) &&
               bytes == sizeof(g_published)) {
        CHECK(g_haveTag);
        memcpy(&g_published, data, bytes);
        g_haveEntry = 1;
        g_vxPublishes++;
    } else {
        CHECK(0);
        return 5;
    }
    return ERROR_SUCCESS;
}

DWORD VMM_RegCloseKey(VMMHKEY key)
{
    CHECK(key == 1 && g_entryHandles == 1);
    g_entryHandles--;
    return ERROR_SUCCESS;
}

int RDCUSR_VXCC RdcuVxRegKeyState(unsigned long parent, const char *path)
{
    static const char prefix[] = "Enum\\RDCUSER\\PORT\\";
    unsigned i;

    CHECK(parent == RDCUSR_VX_HKLM && strncmp(path, prefix, sizeof(prefix) - 1) == 0);
    for (i = 0; i < sizeof(g_hw) / sizeof(g_hw[0]); i++)
        if (WIs(g_hw[i].Id, path + sizeof(prefix) - 1))
            return 1;
    return 0;
}

#define SERIALCOMM_KEY ((HANDLE)0x1000)

NTSTATUS ZwEnumerateValueKey(HANDLE key, ULONG index, int cls, PVOID info, ULONG len, PULONG got)
{
    PKEY_VALUE_PARTIAL_INFORMATION value = (PKEY_VALUE_PARTIAL_INFORMATION)info;
    UNICODE_STRING text;
    ULONG i;

    CHECK(key == SERIALCOMM_KEY && cls == KeyValuePartialInformation);
    for (i = 0; i < MAX_VALUES; i++) {
        if (!g_valName[i][0])
            continue;
        if (index-- != 0)
            continue;
        RtlInitUnicodeString(&text, g_valData[i]);
        *got = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + text.MaximumLength;
        if (*got > len)
            return STATUS_BUFFER_OVERFLOW;
        value->Type = REG_SZ;
        value->DataLength = text.MaximumLength;
        memcpy(value->Data, text.Buffer, text.MaximumLength);
        return STATUS_SUCCESS;
    }
    return STATUS_NO_MORE_ENTRIES;
}

/* Socket 0 is a devnode without a driver; the names of sockets 1 and up
   follow one with a name longer than any instance id. */
NTSTATUS ZwEnumerateKey(HANDLE key, ULONG index, int cls, PVOID info, ULONG len, PULONG got)
{
    KEY_BASIC_INFORMATION *basic = (KEY_BASIC_INFORMATION *)info;
    char text[64];

    CHECK(key == ENUM_DEVICE_KEY && cls == KeyBasicInformation && g_enumOpen == 1);
    if (g_enumFail == 2 && index == 2)
        return STATUS_INSUFFICIENT_RESOURCES;
    if (index == 1) {
        *got = len + 2;
        return STATUS_BUFFER_OVERFLOW;
    }
    if (index > ENUM_SOCKETS)
        return STATUS_NO_MORE_ENTRIES;
    sprintf(text, g_instanceForm, index ? index - 1 : 0);
    basic->NameLength = (ULONG)strlen(text) * sizeof(WCHAR);
    *got = FIELD_OFFSET(KEY_BASIC_INFORMATION, Name) + basic->NameLength;
    CHECK(len > *got);
    memset(basic->Name, 'x', len - FIELD_OFFSET(KEY_BASIC_INFORMATION, Name));
    for (index = 0; text[index]; index++)       /* a registry name has no terminator */
        basic->Name[index] = (WCHAR)text[index];
    return STATUS_SUCCESS;
}

static NTSTATUS OpenEnumKey(PHANDLE key, const WCHAR *name)
{
    static const char device[] = "USB\\Vid_1a86&Pid_7523";
    char ascii[300], text[64];
    unsigned i, base;

    for (i = 0; name[i] && i < sizeof(ascii) - 1; i++)
        ascii[i] = (char)name[i];
    ascii[i] = 0;
    base = g_nt ? sizeof("\\Registry\\Machine\\System\\CurrentControlSet\\Enum\\") - 1 :
                  sizeof("\\Registry\\Machine\\Enum\\") - 1;
    if (strncmp(ascii, g_nt ? "\\Registry\\Machine\\System\\CurrentControlSet\\Enum\\USB" :
                              "\\Registry\\Machine\\Enum\\USB", base + 3) != 0)
        return STATUS_UNSUCCESSFUL;
    CHECK(strncmp(ascii + base, device, sizeof(device) - 1) == 0);
    if (g_enumFail == 1)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    base += sizeof(device) - 1;
    if (!ascii[base]) {
        *key = ENUM_DEVICE_KEY;
        g_enumOpen++;
        return STATUS_SUCCESS;
    }
    for (i = 0; i < ENUM_SOCKETS; i++) {
        sprintf(text, g_instanceForm, i);
        if (ascii[base] == '\\' && strcmp(ascii + base + 1, text) == 0) {
            *key = (HANDLE)((ULONG)ENUM_DEVICE_KEY + 1 + i);
            g_enumOpen++;
            return STATUS_SUCCESS;
        }
    }
    CHECK(0);
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS ZwOpenKey(PHANDLE key, ULONG access, OBJECT_ATTRIBUTES *attrs)
{
    static const WCHAR prefix[] =
        L"\\Registry\\Machine\\System\\CurrentControlSet\\Enum\\RDCUSER\\PORT\\";
    const WCHAR *name = attrs->ObjectName->Buffer;
    unsigned i;

    CHECK(access == KEY_READ && !attrs->RootDirectory && attrs->Attributes == OBJ_CASE_INSENSITIVE);
    if (WIs(name, "\\Registry\\Machine\\Hardware\\DeviceMap\\SerialComm")) {
        *key = SERIALCOMM_KEY;
        return STATUS_SUCCESS;
    }
    {
        NTSTATUS status = OpenEnumKey(key, name);

        if (status != STATUS_UNSUCCESSFUL)
            return status;
    }
    for (i = 0; prefix[i]; i++)
        CHECK(prefix[i] == name[i]);
    for (i = 0; i < sizeof(g_hw) / sizeof(g_hw[0]); i++) {
        if (WEq(g_hw[i].Id, name + sizeof(prefix) / sizeof(prefix[0]) - 1)) {
            *key = (HANDLE)(i + 2);
            return STATUS_SUCCESS;
        }
    }
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

static int g_noPortScan;

unsigned long RDCUSR_VXCC RdcuVxRegOpen(unsigned long parent, const char *path)
{
    unsigned long key = 0;

    CHECK(!g_vxIrq);
    if (g_noPortScan && parent == RDCUSR_VX_HKLM)
        return 0;
    if (parent == RDCUSR_VX_HKLM && strcmp(path, "HARDWARE\\DEVICEMAP\\SERIALCOMM") == 0) {
        key = 1;
        g_vxScans++;
    } else if (parent == RDCUSR_VX_HKLM && strncmp(path, "Enum\\RDCUSER\\PORT\\", 18) == 0) {
        unsigned i;

        for (i = 0; i < sizeof(g_hw) / sizeof(g_hw[0]); i++)
            if (WIs(g_hw[i].Id, path + 18))
                key = 8 + i;
    } else if (parent == RDCUSR_VX_HKLM && strcmp(path, "Enum") == 0)
        key = 2;
    else if (parent == 2 && strcmp(path, "MODEM") == 0)
        key = 3;
    else if (parent == 3 && strcmp(path, "Device") == 0)
        key = 4;
    else if (parent == 4 && (g_foreignTwin ? WIs(g_foreignTwin->Id, path) :
                             strcmp(path, "Instance") == 0))
        key = 5;
    else if (parent == 2 && strcmp(path, "RDCUSER") == 0)
        key = 6;
    else if (parent == 6 && strcmp(path, "PORT") == 0)
        key = 7;
    else if (parent == 7) {
        int i;

        for (i = 0; i < (int)(sizeof(g_hw) / sizeof(g_hw[0])); i++)
            if (WIs(g_hw[i].Id, path))
                key = 8 + i;
    }
    if (key)
        g_vxKeys++;
    return key;
}

void RDCUSR_VXCC RdcuVxRegClose(unsigned long key)
{
    CHECK(key >= 1 && key < 8 + sizeof(g_hw) / sizeof(g_hw[0]) && g_vxKeys > 0);
    g_vxKeys--;
}

unsigned long RDCUSR_VXCC RdcuVxRegEnumKey(unsigned long key, unsigned long index, char *name)
{
    static const char *names[] = { "MODEM", "Device", "Instance" };

    CHECK(g_vxIrq == 0 && key >= 2 && key <= 7 && key != 5);
    if (key == 7) {
        unsigned long i;

        if (index >= sizeof(g_hw) / sizeof(g_hw[0]) || !g_hw[index].Id[0])
            return 259;
        for (i = 0; g_hw[index].Id[i]; i++)
            name[i] = (char)g_hw[index].Id[i];
        name[i] = 0;
        return 0;
    }
    if (key == 6 || (key == 2 && index == 1)) {
        if (key == 6 && index)
            return 259;
        strcpy(name, key == 6 ? "PORT" : "RDCUSER");
        return 0;
    }
    if (index)
        return 259;
    if (key == 4 && g_foreignTwin) {
        unsigned i;

        for (i = 0; g_foreignTwin->Id[i]; i++)
            name[i] = (char)g_foreignTwin->Id[i];
        name[i] = 0;
    } else {
        strcpy(name, names[key - 2]);
    }
    return 0;
}

void RDCUSR_VXCC RdcuVxRegDeleteValue(unsigned long key, const char *name)
{
    CHILD_KEY *hw = &g_hw[key - 8];

    CHECK(key >= 8 && key < 8 + sizeof(g_hw) / sizeof(g_hw[0]));
    if (strcmp(name, "PortName") == 0)
        hw->Port[0] = 0;
    else {
        CHECK(strcmp(name, "FriendlyName") == 0);
        hw->Friendly[0] = 0;
    }
}

unsigned long RDCUSR_VXCC RdcuVxRegString(unsigned long key, const char *name,
                                         char *data, unsigned long *bytes)
{
    CHECK(g_vxIrq == 0 && *bytes >= 5);
    if (key >= 8) {
        unsigned long i;
        const CHILD_KEY *hw = &g_hw[key - 8];
        const WCHAR *value = hw->Port;

        CHECK(strcmp(name, "PortName") == 0);
        if (!value[0])
            return 2;
        for (i = 0; value[i]; i++)
            data[i] = (char)value[i];
        data[i] = 0;
        *bytes = i + 1;
        return 0;
    }
    CHECK(key == 5 && strcmp(name, "PortName") == 0);
    strcpy(data, g_foreignTwin ? "COM40" : "COM4");
    *bytes = (unsigned long)strlen(data) + 1;
    return 0;
}

unsigned long RDCUSR_VXCC RdcuVxRegEnumValue(unsigned long key, unsigned long index,
                                          char *name, char *data, unsigned long *bytes)
{
    CHECK(g_vxIrq == 0 && key == 1 && (!data || *bytes >= 5));
    if (index > 3) {
        int j, n;

        index -= 4;
        for (j = 0; j < MAX_VALUES; j++) {
            if (!g_valName[j][0])
                continue;
            if (index-- != 0)
                continue;
            for (n = 0; g_valName[j][n]; n++)
                name[n] = (char)g_valName[j][n];
            name[n] = 0;
            for (n = 0; g_valData[j][n]; n++) {
            }
            if (!data) {
                *bytes = n + 1;
                return 0;
            }
            if (*bytes < (unsigned long)n + 1) {
                *bytes = n + 1;
                return RDCUSR_VX_MORE_DATA;
            }
            for (n = 0; g_valData[j][n]; n++)
                data[n] = (char)g_valData[j][n];
            data[n] = 0;
            *bytes = n + 1;
            return 0;
        }
        return 259;
    }
    strcpy(name, "Port");
    if (!data) {
        *bytes = 5;
        return 0;
    }
    if (index == 2) {
        strcpy(data, "COM000005");
        *bytes = 10;
    } else if (index == 3) {
        memcpy(data, "COM6", 4);
        *bytes = 4;
    } else {
        strcpy(data, index ? "LPT5" : "COM3");
        *bytes = 5;
    }
    return 0;
}

unsigned long RDCUSR_VXCC RdcuVxAddPort(unsigned long ref, char *name)
{
    CHECK(ref == 0x0C && g_vxAdds < 48 && g_vxIrq == 0);
    g_vxAddCalls++;
    if (!name[0])
        return 0;
    g_vxNamePointer[g_vxAdds] = name;
    strcpy(g_vxName[g_vxAdds++], name);
    return 1;
}

/* ------------------------------------------------------------------ */
/* The WDM host and the serial core                                   */
/* ------------------------------------------------------------------ */

struct RdcuClHost { int Started; };
struct RdcuClInst { int Unused; };
struct RdcuSrPort { int Index; };

static struct RdcuClHost g_host[2];
static struct RdcuClInst g_inst[2];
static ULONG g_createMatchCount = 99, g_createMinPort, g_startIf;
static int g_detaching, g_incb, g_violations, g_stops;

#define NPORTS 4
#define DEFAULT_PORTS 2
typedef struct {
    struct RdcuSrPort Handle;
    ULONG Caps;
    int Open, Opens, Closes, BusyLeft, FullLeft, Gone, ClosedAfterDetach;
    UCIF_CALLBACKS Cb;
    UCIF_RX_FILTER Filter;
    long (*Packet)(void *, unsigned long, unsigned short, int, const unsigned char *, unsigned long);
    unsigned long (*FilterPacket)(void *, unsigned long, unsigned short, unsigned char *, unsigned long);
    AC_DCB LastDcb;
    unsigned long LastMask;
    int SetStates;
    long SetStateRc;
    unsigned long Kicks;
    int Ops;
    UCIF_OP Op[64];
} FAKE_PORT;
static FAKE_PORT g_port[NPORTS * 2];
static ULONG g_firstFamily = AC_FAM_FTDI;
static ULONG g_nports = DEFAULT_PORTS;

static const RDCUCL_SETTING g_Settings[] = {
    { "RdcUsbSerialMinPort", 3, 1, 255 }, { "RdcUsbSerialRxTransfers", 8, 1, 16 }, { "RdcUsbSerialRxSize", 4096, 64, 16384 }
};
static const RDCUCL_MATCH g_Match[] = { { RDCUCL_MATCH_CLASS | RDCUCL_MATCH_SUBCLASS, 0x02, 0x02, 0, 0, 0, 0 } };
const RDCUCL_CLASS RdcuSrClass = { RDCUCL_CONTRACT_VERSION, "serial", g_Match, 1, g_Settings, 3 };
BOOLEAN RdcuSrLongBridgeRx;            /* the core's (rdcusrpt.h), set by DriverEntry */

static FAKE_PORT *FakeOf(RDCUSR_PORT *p) { return &g_port[p->Index]; }

/* An entry of the core: no spin lock held, and none during the detach but
   from a callback (record 0013, section 16.2). */
static void Entry(void)
{
    if (g_watchChildStop)
        CHECK(g_numberLock && g_numberLock->Signalled);
    if (g_locks != 0) {
        g_violations++;
        printf("FAIL: an entry called with a spin lock held\n");
    }
    if (g_detaching && !g_incb) {
        g_violations++;
        printf("FAIL: an entry called during the detach\n");
    }
}

static PVOID g_image;               /* RdcuClAwImage's driver object (record 0031, section 14) */

void RdcuClAwImage(struct _DRIVER_OBJECT *drv)
{
    g_image = drv;
}

RDCUCL_STATUS RdcuClWhCreate(const RDCUCL_CLASS *cls, const ULONG *values, RDCUCL_HOST **host)
{
    g_createMatchCount = cls->MatchCount;
    g_createMinPort = values != NULL ? values[0] : 0;
    *host = &g_host[g_adapter];
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuClWhStart(RDCUCL_HOST *host, struct _DEVICE_OBJECT *lower, const ULONG *mask, ULONG ifn)
{
    (void)mask;
    CHECK(lower == &g_lower);
    g_startIf = ifn;
    host->Started = 1;
    return RDCUCL_OK;
}

static void (*g_detachHook)(void);

/* The links the side made and the SERIALCOMM values standing (the COM5
   of another port, made by the test, has no target here). */
static int NamesStanding(void)
{
    int i, n = 0;
    for (i = 0; i < MAX_LINKS; i++) {
        n += g_links[i][0] != 0 && g_linkTo[i][0] != 0;
    }
    for (i = 0; i < MAX_VALUES; i++) {
        n += g_valName[i][0] != 0;
    }
    return n;
}

/* the names standing when the last Gone was given, or -1 */
static int g_namesAtGone = -1;

/* The core's Detach: Gone to every session open (from a callback). */
void RdcuClWhStop(RDCUCL_HOST *host)
{
    int i;
    g_stops++;
    g_detaching = 1;
    for (i = (host - g_host) * NPORTS; i < (host - g_host + 1) * NPORTS; i++) {
        g_port[i].Gone = 1;
        if (g_port[i].Open) {
            g_namesAtGone = NamesStanding();
            g_incb = 1;
            g_port[i].Cb.Gone(g_port[i].Cb.Context, 1);
            g_incb = 0;
        }
    }
    if (g_detachHook != NULL) {
        g_detachHook();
    }
    g_detaching = 0;
    host->Started = 0;
}

void RdcuClWhDelete(RDCUCL_HOST *host) { (void)host; }
RDCUCL_INST *RdcuClWhInst(const RDCUCL_HOST *host) { return &g_inst[host - g_host]; }
RDCUCL_DEV *RdcuClWhDev(const RDCUCL_HOST *host) { return (RDCUCL_DEV *)host; }

static int g_serialReads, g_serialFailures, g_emptySerial;
static UCHAR g_serialUnit;

RDCUCL_STATUS RdcuClDevControl(RDCUCL_DEV *dev, const UCHAR *setup, PVOID buffer, ULONG length,
                              ULONG timeout, ULONG *bytes)
{
    static const UCHAR langs[] = { 4, 3, 9, 4 };
    static const UCHAR empty[] = { 2, 3 };
    static const UCHAR serial[] = { 8, 3, 'A', 0, '1', 0, 'X', 0 };
    int adapter = (RDCUCL_HOST *)dev - g_host;

    CHECK(setup[0] == 0x80 && setup[1] == 6 && setup[3] == 3 && length == 255 && timeout != 0);
    if (setup[2] == 0) {
        memcpy(buffer, langs, sizeof(langs));
        *bytes = sizeof(langs);
    } else {
        g_serialReads++;
        CHECK(setup[2] == g_serialIndex[adapter] && setup[4] == 9 && setup[5] == 4);
        if (g_serialFailures) {
            g_serialFailures--;
            return RDCUCL_E_STALL;
        }
        if (g_emptySerial) {
            memcpy(buffer, empty, sizeof(empty));
            *bytes = sizeof(empty);
            return RDCUCL_OK;
        }
        memcpy(buffer, serial, sizeof(serial));
        ((UCHAR *)buffer)[6] = (UCHAR)(serial[6] + g_serialUnit);
        *bytes = sizeof(serial);
    }
    return RDCUCL_OK;
}

static void (*g_betweenChildren)(void);

unsigned long RdcuSrPortCount(struct RdcuClInst *inst) { (void)inst; return g_nports; }

long RdcuSrPortInfo(struct RdcuClInst *inst, unsigned long n, RDCUSR_PORT_INFO *info)
{
    int adapter = inst - g_inst;
    FAKE_PORT *port = &g_port[adapter * NPORTS + n];

    memset(info, 0, sizeof(*info));
    if (n == 1 && g_betweenChildren)
        g_betweenChildren();
    info->Port = &port->Handle;
    info->Caps = port->Caps;
    info->Vendor = 0x0403;
    info->Product = 0x6001;
    info->SerialIndex = g_serialIndex[adapter];
    info->Limits.MinBaud = 300;
    info->Limits.MaxBaud = 115200;
    info->Limits.DataBits = 0x180;
    info->Limits.StopBits = 0x05;
    info->Limits.Parity = 0x07;
    info->Interface = g_interfaceBase[adapter];
    if (g_firstFamily == AC_FAM_MCS78) {
        info->Vendor = 0x9710;
        info->Product = 0x7840;
    } else {
        info->Interface += n;
    }
    info->PortIndex = n;
    info->Family = (n == 0 || g_firstFamily == AC_FAM_MCS78) ? g_firstFamily : AC_FAM_CDC;
    return 0;
}

long RdcuSrOpen(RDCUSR_PORT *port, const UCIF_CALLBACKS *cb)
{
    FAKE_PORT *f = FakeOf(port);
    Entry();
    if (f->Gone) {
        return RDCUCL_E_GONE;
    }
    if (f->BusyLeft > 0) {
        f->BusyLeft--;
        return RDCUSR_E_BUSY;
    }
    if (f->Open) {
        return RDCUSR_E_BUSY;
    }
    CHECK(cb->Size >= sizeof(UCIF_FILTERED_RX) && cb->RxData != NULL && cb->TxPull != NULL &&
          cb->TxDone != NULL && cb->SerialState != NULL && cb->Gone != NULL &&
          ((const UCIF_FILTERED_RX *)cb)->Filter != NULL);
    f->Cb = *cb;
    f->Filter = ((const UCIF_FILTERED_RX *)cb)->Filter;
    f->Packet = cb->Size >= sizeof(UCIF_PACKET_RX) ? ((const UCIF_PACKET_RX *)cb)->Packet : NULL;
    f->FilterPacket = cb->Size >= sizeof(UCIF_PACKET_RX) ? ((const UCIF_PACKET_RX *)cb)->FilterPacket : NULL;
    f->Open = 1;
    f->Opens++;
    return 0;
}

long RdcuSrClose(RDCUSR_PORT *port, unsigned long run)
{
    FAKE_PORT *f = FakeOf(port);
    CHECK(run == RDCUSR_RUN_NONE);
    Entry();
    if (g_watchChildStop) {
        /* A status callback still in flight when the core is asked to close. */
        f->Cb.SerialState(f->Cb.Context, 1, AC_MSR_CTS);
        CHECK(g_numberLock && g_numberLock->Signalled);
    }
    if (f->Gone) {
        f->ClosedAfterDetach++;
    }
    f->Open = 0;
    f->Closes++;
    return 0;
}

long RdcuSrKick(RDCUSR_PORT *port, unsigned long flags)
{
    Entry();
    if (flags & (UCK_TX_HOLD | UCK_TX_RESUME))
        FakeOf(port)->Kicks &= ~(UCK_TX_HOLD | UCK_TX_RESUME);
    FakeOf(port)->Kicks |= flags;
    return 0;
}

static unsigned long g_flowSerial, g_pauseFlow, g_flowBefore;
static unsigned char g_flowReply;

long RdcuSrKickOrdered(RDCUSR_PORT *port, unsigned long flags, unsigned long serial)
{
    FAKE_PORT *f = FakeOf(port);

    if (g_pauseFlow) {
        CHECK((flags & (UCK_TX_HOLD | UCK_TX_RESUME)) == g_pauseFlow);
        g_pauseFlow = 0;
        g_flowBefore = serial;
        CHECK(f->Filter(f->Cb.Context, 1, &g_flowReply, 1) == 0);
        CHECK(g_flowSerial == serial + 1);
        CHECK(!!(f->Kicks & UCK_TX_HOLD) == (g_flowReply == 0x13));
    } else if (g_flowBefore) {
        CHECK(serial == g_flowBefore + 1);
        CHECK((flags & (UCK_TX_HOLD | UCK_TX_RESUME)) ==
              (g_flowReply == 0x13 ? (unsigned long)UCK_TX_HOLD : (unsigned long)UCK_TX_RESUME));
    }
    if (g_flowBefore && serial <= g_flowSerial)
        return 0;
    g_flowSerial = serial;
    return RdcuSrKick(port, flags);
}

long RdcuSrControl(RDCUSR_PORT *port, const UCIF_OP *op)
{
    FAKE_PORT *f = FakeOf(port);
    Entry();
    if (f->FullLeft > 0) {
        f->FullLeft--;
        return RDCUSR_E_FULL;
    }
    if (f->Ops < 64) {
        f->Op[f->Ops++] = *op;
    }
    return 0;
}

long RdcuSrSetState(RDCUSR_PORT *port, const struct AC_DCB *dcb, unsigned long mask)
{
    FAKE_PORT *f = FakeOf(port);
    Entry();
    f->SetStates++;
    if (f->SetStateRc != 0) {
        return f->SetStateRc;
    }
    f->LastDcb = *dcb;
    f->LastMask = mask;
    return 0;
}

/* ------------------------------------------------------------------ */
/* Requests                                                           */
/* ------------------------------------------------------------------ */

static DRIVER_OBJECT g_drv;
static DRIVER_EXTENSION g_drvx;
static DEVICE_OBJECT g_pdo;
static PDEVICE_OBJECT g_fdo;

static PIRP NewIrp(UCHAR major, UCHAR minor)
{
    PIRP irp = (PIRP)calloc(1, sizeof(IRP));
    irp->CurrentLocation = 1;
    irp->Stack[0].MajorFunction = major;
    irp->Stack[0].MinorFunction = minor;
    irp->AssociatedIrp.SystemBuffer = calloc(1, 8192);
    return irp;
}

static NTSTATUS Send(PDEVICE_OBJECT d, PIRP irp)
{
    NTSTATUS s;
    CHECK(g_locks == 0);
    s = g_drv.MajorFunction[irp->Stack[0].MajorFunction](d, irp);
    CHECK(g_locks == 0);
    return s;
}

static NTSTATUS Simple(PDEVICE_OBJECT d, UCHAR major)
{
    PIRP irp = NewIrp(major, 0);
    NTSTATUS s = Send(d, irp);
    CHECK(irp->Completed == 1 && irp->IoStatus.Status == s);
    return s;
}

static PIRP Ioctl(PDEVICE_OBJECT d, ULONG code, const void *in, ULONG inLen, ULONG outLen, NTSTATUS *s)
{
    PIRP irp = NewIrp(IRP_MJ_DEVICE_CONTROL, 0);
    irp->Stack[0].Parameters.DeviceIoControl.IoControlCode = code;
    irp->Stack[0].Parameters.DeviceIoControl.InputBufferLength = inLen;
    irp->Stack[0].Parameters.DeviceIoControl.OutputBufferLength = outLen;
    if (in != NULL) {
        memcpy(irp->AssociatedIrp.SystemBuffer, in, inLen);
    }
    *s = Send(d, irp);
    return irp;
}

static NTSTATUS Ctl(PDEVICE_OBJECT d, ULONG code, const void *in, ULONG inLen)
{
    NTSTATUS s;
    PIRP irp = Ioctl(d, code, in, inLen, 0, &s);
    CHECK(irp->Completed == 1);
    return s;
}

static PIRP Rw(PDEVICE_OBJECT d, UCHAR major, ULONG len, const char *data, NTSTATUS *s)
{
    PIRP irp = NewIrp(major, 0);
    if (major == IRP_MJ_READ) {
        irp->Stack[0].Parameters.Read.Length = len;
    } else {
        irp->Stack[0].Parameters.Write.Length = len;
        memcpy(irp->AssociatedIrp.SystemBuffer, data, len);
    }
    *s = Send(d, irp);
    return irp;
}

static NTSTATUS Pnp(UCHAR minor)
{
    PIRP irp = NewIrp(IRP_MJ_PNP, minor);
    return Send(g_fdo, irp);
}

/* The cancel of a queued request, as the I/O manager makes it: the flag
   set, the routine taken; called now or by the test later. */
static PDRIVER_CANCEL TakeCancel(PIRP irp)
{
    irp->Cancel = TRUE;
    return SrntkSetCancelRoutine(irp, NULL);
}

static void CallCancel(PDRIVER_CANCEL r, PDEVICE_OBJECT d, PIRP irp)
{
    g_cancelLock = 1;
    r(d, irp);
    CHECK(g_cancelLock == 0);
}

/* The port device made for port i: the device whose name is its link's
   target. */
static PDEVICE_OBJECT DevOfLink(const char *com)
{
    int l = LinkOf(com), i;
    if (l < 0) {
        return NULL;
    }
    for (i = 0; i < g_ndevs; i++) {
        if (WEq(g_devs[i]->Name, g_linkTo[l])) {
            return g_devs[i];
        }
    }
    return NULL;
}

/* The core's callbacks, as the core makes them. */
static unsigned long Rx(int i, const char *data, unsigned long len)
{
    unsigned long n = g_port[i].Cb.RxData(g_port[i].Cb.Context, 1, (const unsigned char *)data, len);
    RunDpcs();
    return n;
}

static unsigned long Pull(int i, unsigned char *buf, unsigned long max)
{
    return g_port[i].Cb.TxPull(g_port[i].Cb.Context, 1, buf, max);
}

static void Sent(int i, unsigned long n)
{
    g_port[i].Cb.TxDone(g_port[i].Cb.Context, 1, n, 1);
    RunDpcs();
}

static void State(int i, unsigned short st)
{
    g_port[i].Cb.SerialState(g_port[i].Cb.Context, 1, st);
    RunDpcs();
}

/* ------------------------------------------------------------------ */
/* The tests                                                          */
/* ------------------------------------------------------------------ */

static void StartDriver(int vmm, int nt)
{
    UNICODE_STRING path;
    WCHAR p[96];
    WSet(p, g_hostedNt
         ? "\\Registry\\Machine\\System\\CurrentControlSet\\Services\\WDMHOST\\Drivers\\rdcuser"
         : "\\Registry\\Machine\\System\\CurrentControlSet\\Services\\rdcuser");
    RtlInitUnicodeString(&path, p);
    memset(&g_drv, 0, sizeof(g_drv));
    g_drv.DriverExtension = &g_drvx;
    g_vmm = vmm;
    g_nt = nt;
    g_image = NULL;
    RdcuSrLongBridgeRx = (BOOLEAN)!nt;
    CHECK(DriverEntry(&g_drv, &path) == STATUS_SUCCESS);
    CHECK(g_image == (PVOID)&g_drv);
    Check(RdcuSrLongBridgeRx == (BOOLEAN)(nt != 0), __FILE__, __LINE__,
          "DriverEntry gives the bridges long reads on NT only");
}

static void TestEarlyStartWait(void)
{
    NTSTATUS s;
    ULONG before = g_now;

    CHECK(g_drv.DriverExtension->AddDevice(&g_drv, &g_pdo) == STATUS_SUCCESS);
    g_fdo = g_devs[g_ndevs - 1];
    g_earlyStartWait = 1;
    s = Pnp(IRP_MN_START_DEVICE);
    Check(s == STATUS_SUCCESS && !g_earlyStartWait && g_pendingStart == NULL && g_now - before == 1,
          __FILE__, __LINE__, "early start wait: the serial driver waits for the lower completion");
    /* A broken wait leaves a completion whose stack event has gone. */
    g_pendingStart = NULL;
    g_earlyStartWait = 0;
    CHECK(Pnp(IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
}

static void TestEarlyRemoveWait(void)
{
    NTSTATUS status;

    g_captureNoHolds = 1;
    CHECK(g_drv.DriverExtension->AddDevice(&g_drv, &g_pdo) == STATUS_SUCCESS);
    g_fdo = g_devs[g_ndevs - 1];
    CHECK(g_noHolds != NULL);
    g_holdWaitReturned = 0;
    status = Pnp(IRP_MN_REMOVE_DEVICE);
    Check(status == STATUS_SUCCESS && g_holdWaitReturned && g_noHolds == NULL && g_fdo->Deleted,
          __FILE__, __LINE__, "early serial removal wait: wait for the last hold before deleting the device");
    g_noHolds = NULL;
}

static PDEVICE_OBJECT StartAdapter(PDEVICE_OBJECT pdo)
{
    PDEVICE_OBJECT fdo;

    CHECK(g_drvx.AddDevice(&g_drv, pdo) == STATUS_SUCCESS);
    fdo = g_devs[g_ndevs - 1];
    CHECK(Send(fdo, NewIrp(IRP_MJ_PNP, IRP_MN_START_DEVICE)) == STATUS_SUCCESS);
    return fdo;
}

static PDEVICE_RELATIONS BusChildren(PDEVICE_OBJECT fdo)
{
    PIRP irp = NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_DEVICE_RELATIONS);

    irp->Stack[0].Parameters.QueryDeviceRelations.Type = BusRelations;
    CHECK(Send(fdo, irp) == STATUS_SUCCESS);
    return (PDEVICE_RELATIONS)irp->IoStatus.Information;
}

static WCHAR *ChildId(PDEVICE_OBJECT child, BUS_QUERY_ID_TYPE type, NTSTATUS expected)
{
    PIRP irp = NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_ID);

    irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    irp->Stack[0].Parameters.QueryId.IdType = type;
    CHECK(Send(child, irp) == expected);
    return (WCHAR *)irp->IoStatus.Information;
}

static CHILD_KEY *ChildKey(PDEVICE_OBJECT child)
{
    WCHAR *id = ChildId(child, BusQueryInstanceID, STATUS_SUCCESS);
    unsigned len = 0;
    int i;

    if (!id)
        return NULL;
    while (id[len])
        len++;
    CHECK((id[0] == RDCUSR_WD_SESSION_ID && (len == 43 || len == 51)) ||
          (id[0] != RDCUSR_WD_SESSION_ID && (len == 18 || len == 26)));
    for (i = 0; i < (int)(sizeof(g_hw) / sizeof(g_hw[0])); i++) {
        if (!g_hw[i].Id[0] || WEq(g_hw[i].Id, id)) {
            memcpy(g_hw[i].Id, id, (len + 1) * sizeof(WCHAR));
            child->HardwareKey = i + 1;
            ExFreePool(id);
            return &g_hw[i];
        }
    }
    ExFreePool(id);
    CHECK(0);
    return NULL;
}

static const WCHAR *ChildMap(const CHILD_KEY *hw)
{
    char name[RDCUSR_VX_DEVICE_ID_BYTES] = "RDCUSER\\PORT\\";
    unsigned i, prefix = (unsigned)strlen(name);

    for (i = 0; hw->Id[i]; i++)
        name[prefix + i] = (char)hw->Id[i];
    name[prefix + i] = 0;
    return ValueOf(name);
}

static void CheckChildCapabilities(PDEVICE_OBJECT child)
{
    DEVICE_CAPABILITIES caps;
    PIRP irp;

    memset(&caps, 0, sizeof(caps));
    caps.Size = sizeof(caps);
    caps.Version = 1;
    irp = NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_CAPABILITIES);
    irp->Stack[0].Parameters.DeviceCapabilities.Capabilities = &caps;
    CHECK(Send(child, irp) == STATUS_SUCCESS && caps.Removable && caps.SurpriseRemovalOK);
    Check(caps.UniqueID, __FILE__, __LINE__, "a serial child qualifies its own instance id");
    Check(caps.SilentInstall, __FILE__, __LINE__, "a serial child requests silent installation");
}

static CHILD_KEY *EnumerateChild(PDEVICE_OBJECT child)
{
    CHILD_KEY *hw = ChildKey(child);
    PIRP irp;
    WCHAR *id, *friendly;
    int writes = g_rwBeforeStart;
    int passed = g_passedDown;

    if (!hw)
        return NULL;
    id = ChildId(child, BusQueryDeviceID, STATUS_SUCCESS);
    CHECK(id && WIs(id, "RDCUSER\\PORT"));
    ExFreePool(id);
    id = ChildId(child, BusQueryHardwareIDs, STATUS_SUCCESS);
    CHECK(id && WIs(id, "RDCUSER\\PORT") && id[13] == 0);
    ExFreePool(id);
    CHECK(ChildId(child, BusQueryCompatibleIDs, STATUS_NOT_SUPPORTED) == NULL);
    CheckChildCapabilities(child);
    irp = NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_DEVICE_TEXT);
    irp->Stack[0].Parameters.QueryDeviceText.DeviceTextType = DeviceTextDescription;
    CHECK(Send(child, irp) == STATUS_SUCCESS);
    friendly = (WCHAR *)irp->IoStatus.Information;
    CHECK(friendly && WEq(friendly, hw->Friendly));
    ExFreePool(friendly);
    Check(g_rwBeforeStart == writes + 2 && hw->Port[0], __FILE__, __LINE__,
          "enumeration writes the child's names before START");
    CHECK(ChildMap(hw) && WEq(ChildMap(hw), hw->Port));
    CHECK(Send(child, NewIrp(IRP_MJ_PNP, IRP_MN_START_DEVICE)) == STATUS_SUCCESS);
    CHECK(Send(child, NewIrp(IRP_MJ_POWER, IRP_MN_SET_POWER)) == STATUS_SUCCESS);
    CHECK(g_rwBeforeStart == writes + 2 && passed == g_passedDown);
    return hw;
}

static void DeleteMissingChild(PDEVICE_OBJECT child)
{
    int stops = g_stops;

    CHECK(child->References == 1);
    child->References--;
    CHECK(Send(child, NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
    CHECK(child->Deleted && g_stops == stops);
}

static void RemoveChild(PDEVICE_OBJECT child)
{
    CHILD_KEY *key = child->HardwareKey ? &g_hw[child->HardwareKey - 1] : NULL;
    int named = (key && ChildMap(key));

    CHECK(Send(child, NewIrp(IRP_MJ_PNP, IRP_MN_SURPRISE_REMOVAL)) == STATUS_SUCCESS);
    Check(!named || !ChildMap(key), __FILE__, __LINE__,
          "child removal unpublishes SERIALCOMM while the core session lives");
    DeleteMissingChild(child);
}

/* VCOMM takes the name from the enumerated devnode's hardware key. */
static const char *InitChildPort(const CHILD_KEY *hw, unsigned long devnode, int nameLast)
{
    char name[AC_COM_NAME_BYTES];
    unsigned i;
    int adds = g_vxAdds;

    for (i = 0; i < sizeof(name) - 1 && hw->Port[i]; i++)
        name[i] = (char)hw->Port[i];
    name[i] = 0;
    g_devnodeKeys[devnode] = hw;
    if (nameLast)
        RdcuVpDriverControl(RDCUSR_VX_DC_INITIALIZE, devnode, 0x0C, 0, 0, (unsigned long)name);
    else
        RdcuVpDriverControl(RDCUSR_VX_DC_INITIALIZE, devnode, 0x0C, (unsigned long)name, 0, 0);
    Check(g_vxAdds == adds + 1, __FILE__, __LINE__, "VCOMM adds the name written on this devnode");
    if (g_vxAdds != adds + 1)
        return NULL;
    CHECK(g_vxNamePointer[adds] != name && strcmp(g_vxName[adds], name) == 0);
    return g_vxNamePointer[adds];
}

static void TestUnreadableSerial(int nt)
{
    PDEVICE_OBJECT parent, child;
    PDEVICE_RELATIONS children;
    CHILD_KEY *location = NULL, *key;
    NTSTATUS status;
    int pass, reads;

    g_nports = 1;
    for (pass = 0; pass < 3; pass++) {
        memset(&g_port[0], 0, sizeof(g_port[0]));
        g_port[0].Caps = UCIF_CAP_LINE;
        g_serialIndex[0] = pass != 0;
        g_serialFailures = pass == 1 ? 2 : 0;
        g_emptySerial = pass == 2;
        reads = g_serialReads;
        status = g_drvx.AddDevice(&g_drv, &g_pdo);
        CHECK(status == STATUS_SUCCESS);
        if (status != STATUS_SUCCESS)
            break;
        parent = g_devs[g_ndevs - 1];
        status = Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_START_DEVICE));
        Check(status == STATUS_SUCCESS, __FILE__, __LINE__,
              "an unreadable USB serial string allows parent START");
        CHECK(g_serialReads == reads + (pass ? 2 : 0));
        children = BusChildren(parent);
        Check(children && children->Count == 1, __FILE__, __LINE__,
              "an unreadable USB serial string still publishes the child");
        if (children && children->Count == 1) {
            child = children->Objects[0];
            key = nt ? ChildKey(child) : EnumerateChild(child);
            CHECK(key != NULL);
            if (!pass)
                location = key;
            else
                Check(key && key == location, __FILE__, __LINE__,
                      "an unreadable USB serial string uses the serial-less location ID");
            if (nt) {
                CHECK(g_drvx.AddDevice(&g_drv, child) == STATUS_SUCCESS);
                child = g_devs[g_ndevs - 1];
                CHECK(Send(child, NewIrp(IRP_MJ_PNP, IRP_MN_START_DEVICE)) == STATUS_SUCCESS);
                CHECK(key && key->Port[0]);
            } else {
                RemoveChild(child);
            }
            CHECK(Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
            if (nt)
                CHECK(Send(child, NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
        } else {
            CHECK(Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
        }
        ExFreePool(children);
    }
    g_serialIndex[0] = g_emptySerial = g_serialFailures = 0;
}

static void TestSessionIdentity(int nt)
{
    DEVICE_OBJECT second;
    PDEVICE_OBJECT parent[2], child[2];
    PDEVICE_RELATIONS children;
    CHILD_KEY *key[3], *beforeReboot[3] = { NULL, NULL, NULL };
    RDCUSR_PORT_INFO info;
    WCHAR first[RDCUSR_WD_ADAPTER_ID_CHARS], next[RDCUSR_WD_ADAPTER_ID_CHARS];
    ULONG bootTick;
    unsigned comDb = 0;                   /* Ports installer bitmap for COM1 through COM8. */
    int pass, serial, adapter, index, installed, writes;

    memset(&second, 0, sizeof(second));
    second.Adapter = 1;
    g_nports = 1;
    g_noLocation = 1;
    g_minPortStored = 110;
    bootTick = g_now;
    g_fixedSystemTime = ((LONGLONG)123456789 * 100000000);
    memset(&info, 0, sizeof(info));
    RdcuSrVwInit();
    RdcuSrVwIdentity(&g_pdo, &g_lower, NULL, &info, 0, nt, first);
    g_now = bootTick;
    RdcuSrVwIdentity(&g_pdo, &g_lower, NULL, &info, 0, nt, next);
    Check(!WEq(first, next), __FILE__, __LINE__,
          "the counter distinguishes equal absolute times for the same parent");
    g_now = bootTick;
    g_fixedSystemTime += 10000;
    RdcuSrVwInit();
    RdcuSrVwIdentity(&g_pdo, &g_lower, NULL, &info, 0, nt, next);
    Check(!WEq(first, next), __FILE__, __LINE__,
          "absolute time distinguishes reboots with the same uptime and parent address");

    g_now = bootTick;
    RdcuSrVwInit();
    for (serial = 0; serial <= 1; serial++) {
        g_serialIndex[0] = g_serialIndex[1] = serial;
        for (pass = 0; pass < 3; pass++) {
            adapter = pass == 1;
            index = adapter * NPORTS;
            memset(&g_port[index], 0, sizeof(g_port[index]));
            g_port[index].Handle.Index = index;
            g_port[index].Caps = UCIF_CAP_LINE;
            g_serialFailures = 2 * serial;
            installed = nt && pass == 0;
            g_minPortStored = installed ? 3 : 110;
            parent[adapter] = StartAdapter(adapter ? &second : &g_pdo);
            children = BusChildren(parent[adapter]);
            CHECK(children && children->Count == 1);
            if (!children || children->Count != 1)
                return;
            child[adapter] = children->Objects[0];
            key[pass] = nt ? ChildKey(child[adapter]) : EnumerateChild(child[adapter]);
            Check(key[pass] && (!pass || key[pass] != key[0]) &&
                  (pass != 2 || key[pass] != key[1]), __FILE__, __LINE__,
                  "adapters without stable location never reuse a removed or live child identity");
            Check(key[pass] && key[pass] != beforeReboot[0] &&
                  key[pass] != beforeReboot[1] && key[pass] != beforeReboot[2], __FILE__, __LINE__,
                  "a matching persistent session key is never reused");
            if (nt) {
                CHECK(key[pass] && !key[pass]->Port[0]);
                if (installed) {
                    CHECK(LinkOf("COM3") < 0 && LinkOf("COM4") < 0);
                    WSet(key[pass]->Port, "COM4");
                    comDb |= 1u << (4 - 1);     /* The installer claims the number before START. */
                    if (serial)
                        CHECK(RtlWriteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"SERIALCOMM",
                                                   L"OtherPort", REG_SZ, L"com4",
                                                   sizeof(L"com4")) == STATUS_SUCCESS);
                }
                CHECK(g_drvx.AddDevice(&g_drv, child[adapter]) == STATUS_SUCCESS);
                child[adapter] = g_devs[g_ndevs - 1];
                writes = g_rwBeforeStart;
                CHECK(Send(child[adapter], NewIrp(IRP_MJ_PNP, IRP_MN_START_DEVICE)) == STATUS_SUCCESS);
                CHECK(g_rwBeforeStart == writes + (installed && serial ? 2 : 0));
                if (installed) {
                    if (serial)
                        Check(DevOfLink("COM3") == child[adapter] && LinkOf("COM4") < 0,
                              __FILE__, __LINE__, "a foreign SERIALCOMM claim defeats installer COM4");
                    else
                        Check(DevOfLink("COM4") == child[adapter] && LinkOf("COM3") < 0,
                              __FILE__, __LINE__, "native session publishes the installer's COM4 assignment");
                    CHECK(comDb == (1u << (4 - 1)));
                    if (serial)
                        Check(WIs(key[pass]->Port, "COM3") &&
                              WIs(key[pass]->Friendly, "USB Serial Port (RDC) (COM3)"),
                              __FILE__, __LINE__, "native session fallback rewrites the installer names");
                    else
                        CHECK(WIs(key[pass]->Port, "COM4"));
                } else {
                    Check(key[pass] && !key[pass]->Port[0], __FILE__, __LINE__,
                          "native NT does not save the session COM number");
                    CHECK(LinkOf(pass == 2 ? "COM111" : "COM110") >= 0);
                }
            } else {
                CHECK(key[pass] && WIs(key[pass]->Port, pass == 2 ? "COM111" : "COM110"));
            }
            ExFreePool(children);
            if (pass == 1)
                continue;
            if (!nt)
                RemoveChild(child[adapter]);
            CHECK(Send(parent[adapter], NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
            if (nt)
                CHECK(Send(child[adapter], NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
            if (installed) {
                CHECK(WIs(key[pass]->Port, serial ? "COM3" : "COM4"));
                comDb &= ~(1u << (4 - 1));      /* The fixture removes the installer's claim. */
                if (serial)
                    CHECK(RtlDeleteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"SERIALCOMM",
                                                 L"OtherPort") == STATUS_SUCCESS);
            } else {
                Check(key[pass] && !key[pass]->Port[0], __FILE__, __LINE__,
                      "the session COM number is absent after final PDO removal");
            }
            if (!nt && pass == 0 && key[pass])
                WSet(key[pass]->Port, "COM110"); /* An unclean shutdown can leave an Enum value. */
        }
        if (!nt)
            RemoveChild(child[1]);
        CHECK(Send(parent[1], NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
        if (nt)
            CHECK(Send(child[1], NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
        CHECK(key[1] && !key[1]->Port[0]);
        if (!serial) {
            /* Reproduce the whole first session tuple with the old keys present. */
            memcpy(beforeReboot, key, sizeof(beforeReboot));
            g_now = bootTick;
            RdcuSrVwInit();
        }
    }
    g_fixedSystemTime = 0;
    g_serialIndex[0] = g_serialIndex[1] = g_serialFailures = g_noLocation = 0;
}

static void TestSessionPortClaims(void)
{
    static const WCHAR reserved[] = L"\\DosDevices\\COM4";
    PDEVICE_OBJECT parent, port[2];
    PDEVICE_RELATIONS children;
    CHILD_KEY *key = NULL;
    const char *expected, *friendly;
    int pass, i, count, link, value, serial;
    NTSTATUS status;

    g_noLocation = 1;
    g_minPortStored = 4;
    for (pass = 0; pass < 8; pass++) {
        serial = pass != 1 && pass != 2;
        expected = pass >= 3 && pass <= 5 ? "COM6" : "COM5";
        friendly = pass >= 3 && pass <= 5 ? "USB Serial Port (RDC) (COM6)" :
                                           "USB Serial Port (RDC) (COM5)";
        g_nports = count = pass == 1 || pass == 3 || pass == 5 ? 2 : 1;
        for (i = 0; i < count; i++) {
            memset(&g_port[i], 0, sizeof(g_port[i]));
            g_port[i].Handle.Index = i;
            g_port[i].Caps = UCIF_CAP_LINE;
        }
        parent = StartAdapter(&g_pdo);
        children = BusChildren(parent);
        CHECK(children && children->Count == (ULONG)count);
        if (!children || children->Count != (ULONG)count)
            return;
        for (i = 0; i < count; i++) {
            key = ChildKey(children->Objects[i]);
            CHECK(key && !key->Port[0]);
            if (!key)
                return;
            WSet(key->Port, i == 0 && pass == 3 ? "COM5" : "COM4");
            WSet(key->Friendly, i == 0 && pass == 5 ? "USB Serial Port (COM5)" :
                                                      "USB Serial Port (COM4)");
            CHECK(g_drvx.AddDevice(&g_drv, children->Objects[i]) == STATUS_SUCCESS);
            port[i] = g_devs[g_ndevs - 1];
        }
        if (serial)
            CHECK(RtlWriteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"SERIALCOMM",
                                       L"OtherPort", REG_SZ, L"COM4", sizeof(L"COM4")) == STATUS_SUCCESS);
        if (pass == 4)
            CHECK(RtlWriteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"SERIALCOMM",
                                       L"SecondPort", REG_SZ, L"COM5", sizeof(L"COM5")) == STATUS_SUCCESS);
        if (pass == 2) {
            memcpy(g_links[MAX_LINKS - 1], reserved, sizeof(reserved));
            g_vanishingLink = MAX_LINKS;
        } else {
            CHECK(LinkOf("COM4") < 0);
        }
        CHECK(LinkOf("COM5") < 0);

        g_failFriendlyWrite = pass >= 6;
        g_failPortRestore = pass == 7;
        status = Send(port[count - 1], NewIrp(IRP_MJ_PNP, IRP_MN_START_DEVICE));
        if (pass >= 6) {
            CHECK(status == (pass == 7 ? STATUS_ACCESS_DENIED : STATUS_UNSUCCESSFUL));
            CHECK(!g_failFriendlyWrite && !g_failPortRestore);
            CHECK(WIs(key->Port, pass == 7 ? "COM5" : "COM4"));
            CHECK(WIs(key->Friendly, "USB Serial Port (COM4)"));
            CHECK(LinkOf("COM4") < 0 && LinkOf("COM5") < 0);
            for (value = 0; value < MAX_VALUES; value++)
                CHECK(!g_valName[value][0] || !WIs(g_valData[value], "COM5"));
            CHECK(!NT_SUCCESS(Simple(port[0], IRP_MJ_CREATE)));
            status = Send(port[0], NewIrp(IRP_MJ_PNP, IRP_MN_START_DEVICE));
        }
        CHECK(status == STATUS_SUCCESS);
        if (pass == 0) {
            const WCHAR *other = ValueOf("OtherPort");

            Check(DevOfLink("COM5") == port[0] && LinkOf("COM4") < 0 &&
                  other && WIs(other, "COM4"), __FILE__, __LINE__,
                  "native fallback skips installer COM4 claimed in SERIALCOMM");
        } else if (pass == 1)
            Check(DevOfLink("COM5") == port[1] && LinkOf("COM4") < 0,
                  __FILE__, __LINE__, "native fallback skips COM4 held by an unstarted RDC child");
        else if (pass == 2)
            Check(!g_vanishingLink && DevOfLink("COM5") == port[0] && LinkOf("COM4") < 0,
                  __FILE__, __LINE__, "native fallback skips the rejected installer number after the DOS link disappears");
        else if (pass == 3)
            Check(DevOfLink("COM6") == port[1] && LinkOf("COM5") < 0, __FILE__, __LINE__,
                  "native fallback skips COM5 held by an unstarted RDC child");
        else if (pass == 4)
            Check(DevOfLink("COM6") == port[0] && LinkOf("COM5") < 0 &&
                  ValueOf("SecondPort") && WIs(ValueOf("SecondPort"), "COM5"), __FILE__, __LINE__,
                  "native fallback skips a second foreign SERIALCOMM claim");
        else if (pass == 5)
            Check(DevOfLink("COM6") == port[1] && LinkOf("COM5") < 0, __FILE__, __LINE__,
                  "native fallback skips COM5 held in an unstarted RDC child's FriendlyName");
        CHECK(WIs(key->Port, expected) && WIs(key->Friendly, friendly));
        link = LinkOf(expected);
        for (value = 0; value < MAX_VALUES && link >= 0; value++) {
            if (g_valName[value][0] && WEq(g_valName[value], g_linkTo[link]))
                break;
        }
        CHECK(link >= 0 && value < MAX_VALUES && WIs(g_valData[value], expected));

        CHECK(Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
        for (i = 0; i < count; i++)
            CHECK(Send(port[i], NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
        ExFreePool(children);
        if (serial)
            CHECK(RtlDeleteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"SERIALCOMM",
                                         L"OtherPort") == STATUS_SUCCESS);
        if (pass == 4)
            CHECK(RtlDeleteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"SERIALCOMM",
                                         L"SecondPort") == STATUS_SUCCESS);
    }
    g_noLocation = 0;
}

static void TestSessionPeerReads(void)
{
    static const struct {
        NTSTATUS Status;
        const char *Check;
    } cases[] = {
        { STATUS_ACCESS_DENIED, "native fallback refuses a failed peer key open" },
        { STATUS_UNSUCCESSFUL, "native fallback refuses a failed peer PortName query" },
        { STATUS_ACCESS_DENIED, "native fallback refuses a failed peer FriendlyName query" },
        { STATUS_BUFFER_TOO_SMALL, "native fallback refuses an oversized peer FriendlyName" },
        { STATUS_SUCCESS, "native fallback starts with an absent peer key" },
        { STATUS_SUCCESS, "native fallback starts with absent peer names" }
    };
    PDEVICE_OBJECT parent, port[2];
    PDEVICE_RELATIONS children;
    CHILD_KEY *peer, *key;
    unsigned pass;
    int i, writes;
    NTSTATUS status;

    g_noLocation = 1;
    g_minPortStored = 4;
    g_nports = 2;
    for (pass = 0; pass < sizeof(cases) / sizeof(cases[0]); pass++) {
        for (i = 0; i < 2; i++) {
            memset(&g_port[i], 0, sizeof(g_port[i]));
            g_port[i].Handle.Index = i;
            g_port[i].Caps = UCIF_CAP_LINE;
        }
        parent = StartAdapter(&g_pdo);
        children = BusChildren(parent);
        CHECK(children && children->Count == 2);
        if (!children || children->Count != 2)
            return;
        key = ChildKey(children->Objects[1]);
        CHECK(key);
        if (!key)
            return;
        if (pass == 4) {
            CHECK(!children->Objects[0]->HardwareKey);
        } else {
            peer = ChildKey(children->Objects[0]);
            CHECK(peer && !peer->Port[0] && !peer->Friendly[0]);
            if (!peer)
                return;
            if (pass < 2)
                WSet(peer->Port, "COM5");
            else if (pass < 4)
                WSet(peer->Friendly, pass == 2 ? "USB Serial Port (COM5)" :
                     "USB Serial Port with a name longer than the registry query buffer (COM5)");
            if (pass == 0)
                peer->OpenStatus = cases[pass].Status;
            if (pass == 1)
                peer->PortStatus = cases[pass].Status;
            if (pass == 2)
                peer->FriendlyStatus = cases[pass].Status;
        }
        WSet(key->Port, "COM4");
        WSet(key->Friendly, "USB Serial Port (COM4)");
        for (i = 0; i < 2; i++) {
            CHECK(g_drvx.AddDevice(&g_drv, children->Objects[i]) == STATUS_SUCCESS);
            port[i] = g_devs[g_ndevs - 1];
        }
        CHECK(RtlWriteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"SERIALCOMM",
                                   L"OtherPort", REG_SZ, L"COM4", sizeof(L"COM4")) == STATUS_SUCCESS);
        writes = g_rwBeforeStart;
        status = Send(port[1], NewIrp(IRP_MJ_PNP, IRP_MN_START_DEVICE));
        Check(status == cases[pass].Status, __FILE__, __LINE__, cases[pass].Check);
        CHECK(LinkOf("COM4") < 0 && LinkOf("COM6") < 0);
        CHECK(ValueOf("OtherPort") && WIs(ValueOf("OtherPort"), "COM4"));
        if (cases[pass].Status == STATUS_SUCCESS) {
            int link = LinkOf("COM5");

            CHECK(DevOfLink("COM5") == port[1]);
            for (i = 0; i < MAX_VALUES && link >= 0; i++) {
                if (g_valName[i][0] && WEq(g_valName[i], g_linkTo[link]))
                    break;
            }
            CHECK(link >= 0 && i < MAX_VALUES && WIs(g_valData[i], "COM5"));
            CHECK(WIs(key->Port, "COM5") && WIs(key->Friendly, "USB Serial Port (RDC) (COM5)"));
        } else {
            CHECK(LinkOf("COM5") < 0);
            for (i = 0; i < MAX_VALUES; i++)
                CHECK(!g_valName[i][0] || WIs(g_valName[i], "OtherPort"));
            CHECK(g_rwBeforeStart == writes && WIs(key->Port, "COM4") &&
                  WIs(key->Friendly, "USB Serial Port (COM4)"));
            CHECK(!NT_SUCCESS(Simple(port[1], IRP_MJ_CREATE)));
        }

        CHECK(Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
        for (i = 0; i < 2; i++)
            CHECK(Send(port[i], NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
        ExFreePool(children);
        CHECK(RtlDeleteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"SERIALCOMM",
                                     L"OtherPort") == STATUS_SUCCESS);
    }
    g_noLocation = 0;
}

static void TestMosVcommAllocationFailure(void)
{
    PDEVICE_OBJECT parent;
    PDEVICE_RELATIONS children;
    int calls = g_vxAddCalls, logs = g_childFailureLogs, pass, i;

    g_nports = NPORTS;
    g_firstFamily = AC_FAM_MCS78;
    g_noChildDevice = 1;
    g_minPortStored = 70;
    g_vcommStored = 1;
    for (pass = 0; pass < 2; pass++) {
        for (i = 0; i < NPORTS; i++) {
            memset(&g_port[i], 0, sizeof(g_port[i]));
            g_port[i].Handle.Index = i;
            g_port[i].Caps = UCIF_CAP_LINE;
        }
        parent = StartAdapter(&g_pdo);
        children = BusChildren(parent);
        CHECK(children && children->Count == 0);
        ExFreePool(children);
        Check(g_vxAddCalls == calls, __FILE__, __LINE__,
              "repeated PDO allocation failure makes no VCOMM registration attempt");
        CHECK(g_childFailureLogs == logs + (pass + 1) * NPORTS);
        CHECK(Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
    }
    g_noChildDevice = 0;
    g_firstFamily = AC_FAM_FTDI;
}

static void PlaceId(const RDCUSR_PORT_INFO *info, int nt, WCHAR *id)
{
    RdcuSrVwIdentity(&g_pdo, &g_lower, (RDCUCL_DEV *)g_host, info, 0, nt, id);
    CHECK(g_enumOpen == 0);
}

/* The identity of an adapter without a serial string: its form is fixed
   once released, so each source's hash is held to a value worked out
   apart from the driver (32-bit tag, then the UTF-16 text). */
static void TestPlaceIdentity(int nt)
{
    WCHAR a[RDCUSR_WD_ADAPTER_ID_CHARS], b[RDCUSR_WD_ADAPTER_ID_CHARS];
    RDCUSR_PORT_INFO info;
    int location = g_locationPort[0], wasNt = g_nt, i;

    memset(&info, 0, sizeof(info));
    info.Vendor = 0x1A86;
    info.Product = 0x7523;
    g_nt = nt;
    g_adapter = 0;

    /* The bus's id is the port alone; the system's holds the hub too. */
    g_rawInstance = "3";
    g_locationPort[0] = 3;
    PlaceId(&info, nt, a);
    Check(WIs(a, "50CF01C512D5E8DE"), __FILE__, __LINE__, "the devnode identity keeps its released form");
    g_locationText = 1;
    PlaceId(&info, nt, b);
    Check(WEq(a, b), __FILE__, __LINE__, "a location text stored after the first start does not change the identity");
    g_locationText = 0;
    PlaceId(&info, nt, b);
    Check(WEq(a, b), __FILE__, __LINE__, "a bus number that changes at each arrival does not change the identity");
    g_locationPort[0] = 4;
    PlaceId(&info, nt, b);
    Check(!WEq(a, b) && b[0] != RDCUSR_WD_SESSION_ID, __FILE__, __LINE__, "another socket gives another identity");
    g_locationPort[0] = 3;
    g_instanceForm = "5&Hub2&0&%d";
    PlaceId(&info, nt, b);
    Check(!WEq(a, b) && b[0] != RDCUSR_WD_SESSION_ID, __FILE__, __LINE__,
          "the same port id on another controller gives another identity");
    info.Product = 0x5523;
    g_instanceForm = "5&hub1&0&%d";
    PlaceId(&info, nt, b);
    Check(!WEq(a, b), __FILE__, __LINE__, "another model in the socket gives another identity");
    info.Product = 0x7523;
    PlaceId(&info, nt, b);
    Check(WEq(a, b), __FILE__, __LINE__, "the case of the devnode's name does not change the identity");
    g_instanceForm = "5&Hub1&0&%d";

    /* Windows' own hub driver on 98 and ME. */
    g_rawInstance = "Inst 0";
    g_instanceForm = "INST_%d";
    for (i = 1; i <= 2; i++) {
        /* INST_0 is the devnode without a driver here, so ask for INST_1. */
        g_locationPort[0] = i;
        PlaceId(&info, nt, i == 1 ? a : b);
    }
    Check(WIs(a, "FCDDCD45BCC64CCE"), __FILE__, __LINE__, "Windows' own instance keeps its released form");
    Check(!WEq(a, b), __FILE__, __LINE__, "two adapters on Windows' own stack have two identities");
    g_instanceForm = "5&Hub1&0&%d";

    /* rdc-winwdm's loaders qualify the bus's id themselves. */
    g_locationPort[0] = 3;
    g_rawInstance = "3-0000:00:04.0-7";
    PlaceId(&info, nt, a);
    Check(WIs(a, "5E3D52BE35F48D45"), __FILE__, __LINE__, "the route identity keeps its released form");
    g_rawInstance = "3-0000:00:04.0-12";
    g_locationPort[0] = 4;
    PlaceId(&info, nt, b);
    Check(WEq(a, b), __FILE__, __LINE__, "a qualified route alone is hashed, without its sequence");
    g_noLocation = 1;
    PlaceId(&info, nt, b);
    Check(WEq(a, b), __FILE__, __LINE__, "a qualified route needs no devnode");
    g_noLocation = 0;
    g_rawInstance = "3-0000:00:05.0-7";
    PlaceId(&info, nt, b);
    Check(!WEq(a, b), __FILE__, __LINE__, "the same route on another controller gives another identity");
    g_locationPort[0] = 3;
    PlaceId(&info, nt, a);
    for (i = 0; i < 5; i++) {
        static const char *raw[] = { "3-4-7", "-0000:00:04.0-7", "3-0000:00:04.0-", "3-0000:00:04.0", "7" };

        g_rawInstance = raw[i];
        PlaceId(&info, nt, b);
        Check(WIs(b, "50CF01C512D5E8DE"), __FILE__, __LINE__, "an id that is no qualified route is not hashed");
    }

    /* A serial string this driver cannot read, but the hub could. */
    g_rawInstance = "SN-A:B-1";
    g_emptySerial = 1;
    info.SerialIndex = g_serialIndex[0] = 1;
    PlaceId(&info, nt, b);
    Check(WIs(b, "50CF01C512D5E8DE"), __FILE__, __LINE__, "the bus's id of an adapter with a serial string is not a route");
    info.SerialIndex = g_serialIndex[0] = 0;
    g_emptySerial = 0;

    /* No source: never a guess that another adapter could share. */
    g_rawInstance = "3";
    for (i = 0; i < 4; i++) {
        g_noLocation = i == 0;
        g_enumFail = i == 1 || i == 2 ? i : 0;
        g_driverValueType = i == 3 ? 3 : 1;
        PlaceId(&info, nt, b);
        Check(b[0] == RDCUSR_WD_SESSION_ID, __FILE__, __LINE__, "an adapter whose devnode is not read gets a session identity");
    }
    g_noLocation = g_enumFail = 0;
    g_driverValueType = 1;
    g_locationPort[0] = location;
    g_rawInstance = NULL;
    g_nt = wasNt;
}

static void TestVcommUpgradeIdentity(void)
{
    static const unsigned char serial[] = { 'A', 0, '1', 0, 'X', 0 };
    static const unsigned families[] = { AC_FAM_FTDI, AC_FAM_MCS78, AC_FAM_FTDI };
    unsigned long fnv = 2166136261UL, djb = 5381;
    unsigned i, pass, slot;
    char expected[19];
    PDEVICE_OBJECT parent, child;
    PDEVICE_RELATIONS children;
    CHILD_KEY *hw;
    unsigned family = g_firstFamily;
    ULONG minimum = g_minPortStored;

    for (i = 0; i < sizeof(serial); i++) {
        fnv = (fnv ^ serial[i]) * 16777619UL;
        djb = (djb * 33) ^ serial[i];
    }
    for (slot = 0; g_hw[slot].Id[0]; slot++) {
    }
    g_nports = 1;
    g_serialIndex[0] = 2;
    for (pass = 0; pass < sizeof(families) / sizeof(families[0]); pass++) {
        g_firstFamily = families[pass];
        g_minPortStored = pass == 2 ? 3 : 90;
        g_interfaceBase[0] = 7 + pass;
        sprintf(expected, "%08lX%08lX%02X", fnv, djb, (unsigned)g_interfaceBase[0]);
        WSet(g_hw[slot + pass].Id, expected);
        WSet(g_hw[slot + pass].Port, pass == 1 ? "COM42" : "COM2");
        g_hw[slot + pass].UnterminatedPort = pass == 2;
        parent = StartAdapter(&g_pdo);
        children = BusChildren(parent);
        CHECK(children && children->Count == 1);
        if (!children || children->Count != 1)
            return;
        child = children->Objects[0];
        /* Isolate the saved-name check from the fixture's foreign COM3. */
        g_noPortScan = pass == 2;
        hw = EnumerateChild(child);
        g_noPortScan = 0;
        Check(hw && WIs(hw->Id, expected), __FILE__, __LINE__,
              "single-channel child ID matches the pre-upgrade serial hash and interface");
        CHECK(hw == &g_hw[slot + pass]);
        if (pass == 2)
            Check(hw && WIs(hw->Port, "COM3"), __FILE__, __LINE__,
                  "VCOMM naming rejects an unterminated saved COM2");
        else
            CHECK(hw && WIs(hw->Port, pass ? "COM42" : "COM2"));
        ExFreePool(children);
        RemoveChild(child);
        CHECK(Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
    }
    g_serialIndex[0] = g_interfaceBase[0] = 0;
    g_firstFamily = family;
    g_minPortStored = minimum;
}

static void TestMosVcomm(int serialized)
{
    static char names[2][NPORTS][AC_COM_NAME_BYTES] = {
        { "COM50", "COM51", "COM52", "COM53" },
        { "COM54", "COM55", "COM56", "COM57" }
    };
    char (*com)[AC_COM_NAME_BYTES] = names[serialized];
    PDEVICE_OBJECT parent;
    PDEVICE_RELATIONS children;
    CHILD_KEY *hw;
    const char *registered;
    RDCUSR_VX_PORT *peer, *port;
    unsigned long err = 0;
    int i, pass, adds = g_vxAdds, location = g_locationPort[0];
    int interfaceBase = g_interfaceBase[0];

    g_serialIndex[0] = serialized;
    g_serialUnit = (UCHAR)serialized;
    g_nports = NPORTS;
    g_interfaceBase[0] = 7;
    g_firstFamily = AC_FAM_MCS78;
    g_locationPort[0] = 3;
    g_minPortStored = serialized ? 54 : 50;
    for (pass = 0; pass < 2; pass++) {
        for (i = 0; i < NPORTS; i++) {
            memset(&g_port[i], 0, sizeof(g_port[i]));
            g_port[i].Handle.Index = i;
            g_port[i].Caps = UCIF_CAP_LINE;
        }
        parent = StartAdapter(&g_pdo);
        CHECK(g_vxAdds == adds + pass * NPORTS);
        children = BusChildren(parent);
        CHECK(children && children->Count == NPORTS);
        if (!children || children->Count != NPORTS)
            return;
        for (i = 0; i < NPORTS; i++) {
            hw = EnumerateChild(children->Objects[i]);
            CHECK(hw && WIs(hw->Port, com[i]));
            Check(hw && hw->Id[16] == '0' && hw->Id[17] == '0' + i && !hw->Id[18],
                  __FILE__, __LINE__, "MosChip siblings use distinct channel suffixes");
            if (hw) {
                registered = InitChildPort(hw, 20 + i, 0);
                CHECK(registered != NULL && registered == g_vxNamePointer[adds + i]);
            }
        }
        CHECK(g_vxAdds == adds + (pass + 1) * NPORTS);
        peer = RdcuVpPortOpen(com[0], 1, &err);
        CHECK(peer && g_port[0].Opens == 1);
        port = RdcuVpPortOpen(com[1], 1, &err);
        CHECK(port && g_port[1].Opens == 1 && g_port[1].SetStates == 1);
        if (port)
            CHECK(((RDCUSR_VX_PD *)port)->PDfunctions->Close(port) == 1);
        CHECK(g_port[1].Closes == 1 && !g_port[1].Open && g_port[0].Open);
        CHECK(Send(children->Objects[1], NewIrp(IRP_MJ_PNP, IRP_MN_STOP_DEVICE)) == STATUS_SUCCESS);
        CHECK(RdcuVpPortOpen(com[1], 1, &err) == NULL && g_port[0].Open);
        port = RdcuVpPortOpen(com[2], 1, &err);
        CHECK(port && g_port[2].Open);
        if (port)
            CHECK(((RDCUSR_VX_PD *)port)->PDfunctions->Close(port) == 1);
        CHECK(Send(children->Objects[0], NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_REMOVE_DEVICE)) == STATUS_UNSUCCESSFUL);
        CHECK(Send(children->Objects[1], NewIrp(IRP_MJ_PNP, IRP_MN_START_DEVICE)) == STATUS_SUCCESS);
        port = RdcuVpPortOpen(com[1], 1, &err);
        CHECK(port && g_port[1].Open);
        CHECK(Send(children->Objects[1], NewIrp(IRP_MJ_PNP, IRP_MN_SURPRISE_REMOVAL)) == STATUS_SUCCESS);
        CHECK(g_port[0].Open && g_port[1].Open);
        if (port)
            CHECK(((RDCUSR_VX_PD *)port)->PDfunctions->Close(port) == 1);
        CHECK(g_port[1].Open && g_port[1].Closes == 1);
        if (peer)
            CHECK(((RDCUSR_VX_PD *)peer)->PDfunctions->Close(peer) == 1);
        for (i = 0; i < NPORTS; i++) {
            RemoveChild(children->Objects[i]);
            g_devnodeKeys[20 + i] = NULL;
        }
        ExFreePool(children);
        CHECK(Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
        CHECK(RdcuVpPortOpen(com[0], 1, &err) == NULL && err == (unsigned long)RDCUSR_VX_IE_HARDWARE);
        g_minPortStored = 60;
        g_locationPort[0] += serialized;
    }
    g_serialIndex[0] = 0;
    g_serialUnit = 0;
    CHECK(g_vxIrq == 0 && g_vxKeys == 0);
    g_locationPort[0] = location;
    g_interfaceBase[0] = interfaceBase;
    g_firstFamily = AC_FAM_FTDI;
}

static void TestMosVcommReservations(void)
{
    static char names[2][NPORTS][AC_COM_NAME_BYTES] = {
        { "COM80", "COM81", "COM82", "COM83" },
        { "COM84", "COM85", "COM86", "COM87" }
    };
    DEVICE_OBJECT second;
    PDEVICE_OBJECT parent[2], child;
    PDEVICE_RELATIONS children[2];
    RDCUSR_VX_PORT *live[2][NPORTS];
    CHILD_KEY *hw;
    unsigned long err = 0;
    int adapter, i, index;

    memset(&second, 0, sizeof(second));
    second.Adapter = 1;
    g_nports = NPORTS;
    g_minPortStored = 80;
    g_firstFamily = AC_FAM_MCS78;
    for (adapter = 0; adapter < 2; adapter++) {
        for (i = 0; i < NPORTS; i++) {
            index = adapter * NPORTS + i;
            memset(&g_port[index], 0, sizeof(g_port[index]));
            g_port[index].Handle.Index = index;
            g_port[index].Caps = UCIF_CAP_LINE;
        }
        parent[adapter] = StartAdapter(adapter ? &second : &g_pdo);
        children[adapter] = BusChildren(parent[adapter]);
        CHECK(children[adapter] && children[adapter]->Count == NPORTS);
        if (!children[adapter] || children[adapter]->Count != NPORTS)
            return;
        for (i = 0; i < NPORTS; i++) {
            index = adapter * NPORTS + i;
            child = children[adapter]->Objects[i];
            /* The child can write its key, but the allocator can only
               see other ports through the live reservations. */
            g_noPortScan = 1;
            hw = EnumerateChild(child);
            g_noPortScan = 0;
            Check(hw && WIs(hw->Port, names[adapter][i]), __FILE__, __LINE__,
                  "VCOMM publication honors the live COM reservation");
            if (hw && WIs(hw->Port, names[adapter][i]))
                CHECK(InitChildPort(hw, 20 + index, 0) != NULL);
            live[adapter][i] = RdcuVpPortOpen(names[adapter][i], 1, &err);
            CHECK(live[adapter][i] && g_port[index].Open);
        }
    }
    for (adapter = 1; adapter >= 0; adapter--) {
        for (i = 0; i < NPORTS; i++) {
            if (live[adapter][i])
                CHECK(((RDCUSR_VX_PD *)live[adapter][i])->PDfunctions->Close(live[adapter][i]) == 1);
            RemoveChild(children[adapter]->Objects[i]);
            g_devnodeKeys[20 + adapter * NPORTS + i] = NULL;
            if (adapter)
                CHECK(g_port[i].Open);
        }
        ExFreePool(children[adapter]);
        CHECK(Send(parent[adapter], NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
    }
    g_firstFamily = AC_FAM_FTDI;
}

static void TestVcommStart(void)
{
    static const ULONG stored[] = { VCOMM_NONE, 0, 2 };
    DEVICE_OBJECT other;
    PDEVICE_OBJECT parent, second, child;
    PDEVICE_RELATIONS children, more;
    CHILD_KEY *kept, *moved, *secondPort, *serial;
    char first[] = "COM5", next[] = "COM6", edited[] = "COM40";
    const char *stable, *otherName;
    WCHAR labelBefore[sizeof(((CHILD_KEY *)0)->Friendly) / sizeof(WCHAR)];
    void *vp;
    unsigned long err = 0;
    int i, scans = g_vxScans, invalidations = g_invalidations, closes, sleeps;

    memset(&other, 0, sizeof(other));
    other.Adapter = 1;
    g_port[0].Caps = g_port[1].Caps = UCIF_CAP_LINE;
    g_port[NPORTS].Handle.Index = NPORTS;
    g_port[NPORTS + 1].Handle.Index = NPORTS + 1;
    for (i = 0; i < 3; i++) {
        g_vcommStored = stored[i];
        parent = StartAdapter(&g_pdo);
        CHECK(g_devs[g_ndevs - 1] == parent);
        CHECK(g_vxPublishes == 1 && g_vxAdds == 0 && g_vxKeys == 0 && g_vxScans == scans);
        CHECK(Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
    }

    g_vcommStored = 1;
    g_port[0].Gone = g_port[1].Gone = 0;
    g_locationPort[1] = g_locationPort[0];
    for (i = 0; i < 8; i++) {
        /* have: levels standing; deny: every create refused; fail: the level
           whose create is refused; write: 1 the first write, 2 the retry. */
        static const struct { int have, deny, collide, write, level, creates; NTSTATUS status; } scene[] = {
            { 3, 0, 0, 0, -1, 3, STATUS_SUCCESS },          /* the leaf missing */
            { 1, 0, 0, 0, -1, 3, STATUS_SUCCESS },          /* DeviceMap and the leaf missing */
            { 1, 1, 0, 0, -1, 1, STATUS_ACCESS_DENIED },    /* the first create refused */
            { 3, 0, 1, 0, -1, 3, STATUS_SUCCESS },          /* the leaf made by another driver */
            { 3, 1, 0, 0, -1, 1, STATUS_ACCESS_DENIED },    /* the leaf create refused */
            { 3, 0, 0, 1, -1, 0, STATUS_UNSUCCESSFUL },     /* a hard first write error: no create */
            { 1, 0, 0, 2, -1, 3, STATUS_UNSUCCESSFUL },     /* the write after the creates fails */
            { 1, 0, 0, 0, 2, 3, STATUS_ACCESS_DENIED }      /* a later level refused */
        };
        CHILD_KEY *made;
        NTSTATUS first;
        PIRP irp = NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_DEVICE_TEXT);

        g_mapHave = scene[i].have;
        g_createFails = scene[i].deny;
        g_createCollides = scene[i].collide;
        g_failWrite = scene[i].write;
        g_failLevel = scene[i].level;
        g_writes = g_keyCreates = g_keyOpen = g_keyOrder = 0;
        parent = StartAdapter(&g_pdo);
        children = BusChildren(parent);
        irp->Stack[0].Parameters.QueryDeviceText.DeviceTextType = DeviceTextDescription;
        made = children && children->Count ? ChildKey(children->Objects[0]) : NULL;
        g_writes = g_keyCreates = g_keyOpen = g_keyOrder = 0;
        first = made ? Send(children->Objects[0], irp) : STATUS_UNSUCCESSFUL;
        if (scene[i].status == STATUS_SUCCESS) {
            Check(first == STATUS_SUCCESS && made && ChildMap(made) && g_mapHave == 7,
                  __FILE__, __LINE__, "a port is named at once after the missing SERIALCOMM levels are made");
            Check(g_keyOrder == 27, __FILE__, __LINE__, "the levels are made parent first");
        } else {
            Check(made && first == scene[i].status && !ChildMap(made), __FILE__, __LINE__,
                  "a failed SERIALCOMM publication leaves the child unnamed with the failing status");
        }
        Check(g_keyCreates == scene[i].creates && g_keyOpen == 0, __FILE__, __LINE__,
              "the keys asked for are as many as the missing levels and every handle is closed");
        CHECK(Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
        while (children && children->Count)
            DeleteMissingChild(children->Objects[--children->Count]);
        ExFreePool(children);
        g_mapHave = 7;
        g_createFails = g_createCollides = g_failWrite = 0;
        g_failLevel = -1;
        memset(g_hw, 0, sizeof(g_hw));
    }

    for (i = 0; i < 4; i++) {
        WCHAR *a, *b;

        g_locationPort[1] = g_locationPort[0] + (i == 0);
        g_noLocation = i >= 2;
        g_legacyBus = i == 2;
        parent = StartAdapter(&g_pdo);
        second = StartAdapter(&other);
        children = BusChildren(parent);
        more = BusChildren(second);
        a = children && children->Count ? ChildId(children->Objects[0], BusQueryInstanceID, STATUS_SUCCESS) : NULL;
        b = more && more->Count ? ChildId(more->Objects[0], BusQueryInstanceID, STATUS_SUCCESS) : NULL;
        Check(a && b && !WEq(a, b) &&
              (i >= 2 ? b[0] == RDCUSR_WD_SESSION_ID && b[43] == 0 :
                        (b[18] != 0) == (i == 1)), __FILE__, __LINE__,
              i == 0 ? "equal bus ids in different sockets need no suffix" :
              i == 1 ? "duplicate identity receives an instance suffix" :
              i == 2 ? "legacy bus type alone uses distinct session identities" :
                       "identical parents without properties get distinct session identities");
        if (i && a && b) {
            CHILD_KEY *one = EnumerateChild(children->Objects[0]);
            CHILD_KEY *two = EnumerateChild(more->Objects[0]);

            Check(one && two && one != two && ChildMap(one) && ChildMap(two) &&
                  !WEq(ChildMap(one), ChildMap(two)), __FILE__, __LINE__,
                  "simultaneous adapters have separate hardware keys and COM numbers");
        }
        ExFreePool(a);
        ExFreePool(b);
        CHECK(Send(second, NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
        CHECK(Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
        while (more && more->Count)
            DeleteMissingChild(more->Objects[--more->Count]);
        while (children && children->Count)
            DeleteMissingChild(children->Objects[--children->Count]);
        ExFreePool(more);
        ExFreePool(children);
    }
    memset(g_hw, 0, sizeof(g_hw));
    g_noLocation = g_legacyBus = 0;
    g_locationPort[1] = 2;
    invalidations = g_invalidations;
    g_port[0].Gone = g_port[1].Gone = g_port[NPORTS].Gone = g_port[NPORTS + 1].Gone = 0;
    parent = StartAdapter(&g_pdo);
    Check(g_devs[g_ndevs - 1] != parent && g_invalidations == invalidations + 2,
          __FILE__, __LINE__, "VCOMM start creates a child before BusRelations");
    children = BusChildren(parent);
    Check(children && children->Count == 2, __FILE__, __LINE__, "BusRelations reports both ports");
    if (!children || children->Count != 2)
        return;
    kept = EnumerateChild(children->Objects[0]);
    secondPort = EnumerateChild(children->Objects[1]);
    CHECK(kept && secondPort && kept != secondPort);
    if (!kept || !secondPort)
        return;
    CHECK(WIs(kept->Port, first) && WIs(secondPort->Port, next));
    child = children->Objects[0];
    Check(Send(child, NewIrp(IRP_MJ_POWER, IRP_MN_WAIT_WAKE)) == STATUS_NOT_SUPPORTED,
          __FILE__, __LINE__, "serial child refuses WAIT_WAKE");
    CHECK(Send(child, NewIrp(IRP_MJ_POWER, IRP_MN_SET_POWER)) == STATUS_SUCCESS);

    i = g_vxAdds;
    WSet(kept->Port, next);
    g_devnodeKeys[11] = kept;
    RdcuVpDriverControl(RDCUSR_VX_DC_INITIALIZE, 11, 0x0C, (unsigned long)next, 0, 0);
    Check(g_vxAdds == i, __FILE__, __LINE__, "swapped first name cannot bind a different child");
    g_devnodeKeys[11] = NULL;
    i = g_vxAdds;
    RdcuVpDriverControl(RDCUSR_VX_DC_INITIALIZE, 11, 0x0C, (unsigned long)first, 0, 0);
    Check(g_vxAdds == i, __FILE__, __LINE__, "an unidentified devnode cannot bind by COM name");
    WSet(kept->Port, first);
    stable = InitChildPort(kept, 11, 1);
    CHECK(stable && InitChildPort(kept, 11, 0) == stable);
    CHECK(InitChildPort(secondPort, 12, 0) != NULL);
    WSet(kept->Port, "COM4");
    i = g_vxAdds;
    RdcuVpDriverControl(RDCUSR_VX_DC_INITIALIZE, 11, 0x0C, (unsigned long)"COM4", 0, 0);
    Check(g_vxAdds == i && WIs(ChildMap(kept), first), __FILE__, __LINE__,
          "an edit cannot take a modem's PortName");
    WSet(kept->Port, "COM3");
    i = g_vxAdds;
    RdcuVpDriverControl(RDCUSR_VX_DC_INITIALIZE, 11, 0x0C, (unsigned long)"COM3", 0, 0);
    Check(g_vxAdds == i && WIs(ChildMap(kept), first), __FILE__, __LINE__,
          "an edit cannot take a foreign SERIALCOMM name");
    WSet(kept->Port, edited);
    i = g_vxAdds;
    RdcuVpDriverControl(RDCUSR_VX_DC_INITIALIZE, 11, 0x0C, (unsigned long)"COM41", 0, 0);
    Check(g_vxAdds == i && WIs(ChildMap(kept), first), __FILE__, __LINE__,
          "VCOMM rename must match the hardware key's PortName");
    kept->UnterminatedPort = 1;
    RdcuVpDriverControl(RDCUSR_VX_DC_INITIALIZE, 11, 0x0C, (unsigned long)edited, 0, 0);
    Check(g_vxAdds == i && WIs(ChildMap(kept), first), __FILE__, __LINE__,
          "VCOMM rename rejects an unterminated PortName");
    kept->UnterminatedPort = 0;
    g_foreignTwin = kept;
    RdcuVpDriverControl(RDCUSR_VX_DC_INITIALIZE, 11, 0x0C, (unsigned long)edited, 0, 0);
    Check(g_vxAdds == i && WIs(ChildMap(kept), first), __FILE__, __LINE__,
          "the same instance name under another enumerator owns its PortName");
    g_foreignTwin = NULL;
    g_mapHave = 1;
    g_createFails = 1;
    memcpy(labelBefore, kept->Friendly, sizeof(labelBefore));
    RdcuVpDriverControl(RDCUSR_VX_DC_INITIALIZE, 11, 0x0C, (unsigned long)edited, 0, 0);
    Check(g_vxAdds == i && WIs(ChildMap(kept), first) &&
          memcmp(labelBefore, kept->Friendly, sizeof(labelBefore)) == 0,
          __FILE__, __LINE__,
          "a rename whose SERIALCOMM level cannot be made keeps the old label and map and registers nothing");
    g_createFails = 0;
    g_keyOrder = 0;
    CHECK(InitChildPort(kept, 11, 0) != NULL);
    Check(g_mapHave == 7 && g_keyOrder == 27 && g_keyOpen == 0, __FILE__, __LINE__,
          "a rename recreates missing SERIALCOMM levels, parent first, and closes them");
    Check(ChildMap(kept) && WIs(ChildMap(kept), edited) &&
          WIs(kept->Friendly, "USB Serial Port (RDC) (COM40)"), __FILE__, __LINE__,
          "an edited number updates SERIALCOMM and FriendlyName");
    CHECK(RdcuVpPortOpen(first, 1, &err) == NULL);
    WSet(kept->Port, first);
    CHECK(InitChildPort(kept, 11, 0) == stable);

    CHECK(Send(child, NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_REMOVE_DEVICE)) == STATUS_SUCCESS);
    CHECK(Send(child, NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
    more = BusChildren(parent);
    Check(!child->Deleted && more && more->Count == 2 && more->Objects[0] == child,
          __FILE__, __LINE__, "remove retains the child while its parent reports it");
    if (more) {
        for (i = 0; i < (int)more->Count; i++)
            more->Objects[i]->References--;
        ExFreePool(more);
    }
    if (!child->Deleted) {
        CHECK(RdcuVpPortOpen(first, 1, &err) == NULL);
        CHECK(Send(child, NewIrp(IRP_MJ_PNP, IRP_MN_START_DEVICE)) == STATUS_SUCCESS);
        CHECK(InitChildPort(kept, 11, 0) == stable);
    }

    g_nports = 1;
    second = StartAdapter(&other);
    more = BusChildren(second);
    CHECK(more && more->Count == 1);
    if (!more || more->Count != 1)
        return;
    moved = EnumerateChild(more->Objects[0]);
    Check(moved && moved != kept && !WEq(moved->Port, kept->Port), __FILE__, __LINE__,
          "simultaneous serial-less adapters get separate instances and COM numbers");
    if (moved) {
        otherName = InitChildPort(moved, 13, 0);
        CHECK(otherName && otherName != stable);
        if (otherName) {
            vp = RdcuVpPortOpen((char *)otherName, 1, &err);
            CHECK(vp != NULL && !g_port[0].Open);
            if (vp)
                CHECK(((RDCUSR_VX_PD *)vp)->PDfunctions->Close((RDCUSR_VX_PORT *)vp) == 1);
        }
    }
    RemoveChild(more->Objects[0]);
    ExFreePool(more);
    CHECK(Send(second, NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
    if (moved) {
        WSet(moved->Port, "COM41");
        WSet(kept->Port, "COM41");
        i = g_vxAdds;
        RdcuVpDriverControl(RDCUSR_VX_DC_INITIALIZE, 11, 0x0C, (unsigned long)"COM41", 0, 0);
        Check(g_vxAdds == i && WIs(ChildMap(kept), first), __FILE__, __LINE__,
              "an edit cannot take an unplugged adapter's PortName");
        WSet(kept->Port, first);
    }

    child = children->Objects[0];
    vp = RdcuVpPortOpen(first, 1, &err);
    CHECK(vp != NULL && g_port[0].Open);
    WSet(kept->Port, edited);
    i = g_vxAdds;
    RdcuVpDriverControl(RDCUSR_VX_DC_INITIALIZE, 11, 0x0C, (unsigned long)edited, 0, 0);
    Check(g_vxAdds == i && WIs(ChildMap(kept), first), __FILE__, __LINE__,
          "VCOMM cannot rename an open port");
    WSet(kept->Port, first);
    Check(Send(child, NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_REMOVE_DEVICE)) == STATUS_UNSUCCESSFUL,
          __FILE__, __LINE__, "an open port vetoes child query-remove");
    Check(Send(child, NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_STOP_DEVICE)) == STATUS_UNSUCCESSFUL,
          __FILE__, __LINE__, "an open port vetoes child query-stop");
    if (vp)
        CHECK(((RDCUSR_VX_PD *)vp)->PDfunctions->Close((RDCUSR_VX_PORT *)vp) == 1);
    CHECK(g_port[0].Closes == 1 && !g_port[0].Open);
    CHECK(Send(child, NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_STOP_DEVICE)) == STATUS_SUCCESS);
    vp = RdcuVpPortOpen(first, 1, &err);
    Check(vp == NULL, __FILE__, __LINE__, "child query-stop prevents new opens");
    if (vp)
        CHECK(((RDCUSR_VX_PD *)vp)->PDfunctions->Close((RDCUSR_VX_PORT *)vp) == 1);
    CHECK(Send(child, NewIrp(IRP_MJ_PNP, IRP_MN_CANCEL_STOP_DEVICE)) == STATUS_SUCCESS);
    CHECK(Send(child, NewIrp(IRP_MJ_PNP, IRP_MN_STOP_DEVICE)) == STATUS_SUCCESS);
    vp = RdcuVpPortOpen(first, 1, &err);
    Check(vp == NULL, __FILE__, __LINE__, "child stop prevents opens until start");
    if (vp)
        CHECK(((RDCUSR_VX_PD *)vp)->PDfunctions->Close((RDCUSR_VX_PORT *)vp) == 1);
    CHECK(Send(child, NewIrp(IRP_MJ_PNP, IRP_MN_START_DEVICE)) == STATUS_SUCCESS);
    CHECK(InitChildPort(kept, 11, 0) == stable);
    CHECK(Send(child, NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_REMOVE_DEVICE)) == STATUS_SUCCESS);
    CHECK(RdcuVpPortOpen(first, 1, &err) == NULL);
    i = g_vxAdds;
    RdcuVpDriverControl(RDCUSR_VX_DC_INITIALIZE, 11, 0x0C, (unsigned long)first, 0, 0);
    Check(g_vxAdds == i, __FILE__, __LINE__, "VCOMM cannot initialise during query-remove");
    CHECK(Send(child, NewIrp(IRP_MJ_PNP, IRP_MN_CANCEL_REMOVE_DEVICE)) == STATUS_SUCCESS);

    vp = RdcuVpPortOpen(first, 1, &err);
    CHECK(vp != NULL && g_port[0].Open);
    closes = g_port[0].Closes;
    sleeps = g_sleeps;
    CHECK(Send(child, NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
    g_childClose = 1;
    if (vp)
        CHECK(((RDCUSR_VX_PD *)vp)->PDfunctions->Close((RDCUSR_VX_PORT *)vp) == 1);
    g_childClose = 0;
    Check(g_port[0].Closes == closes && g_sleeps == sleeps, __FILE__, __LINE__,
          "a reported child REMOVE defers PortClose");
    CHECK(Send(child, NewIrp(IRP_MJ_PNP, IRP_MN_START_DEVICE)) == STATUS_SUCCESS);
    Check(RdcuVpPortOpen(first, 1, &err) == NULL && g_port[0].Closes == closes,
          __FILE__, __LINE__, "child start leaves a deferred close for parent detach");
    child = children->Objects[1];
    vp = RdcuVpPortOpen(next, 1, &err);
    CHECK(vp != NULL && g_port[1].Open);
    CHECK(ChildMap(secondPort) != NULL);
    CHECK(Send(child, NewIrp(IRP_MJ_PNP, IRP_MN_SURPRISE_REMOVAL)) == STATUS_SUCCESS);
    Check(!ChildMap(secondPort), __FILE__, __LINE__,
          "child removal unpublishes SERIALCOMM while the core session lives");
    g_childClose = 1;
    if (vp)
        CHECK(((RDCUSR_VX_PD *)vp)->PDfunctions->Close((RDCUSR_VX_PORT *)vp) == 1);
    g_childClose = 0;
    Check(g_port[1].Open, __FILE__, __LINE__, "child removal defers close until the core detaches");
    more = BusChildren(parent);
    Check(more && more->Count == 1 && more->Objects[0] == children->Objects[0],
          __FILE__, __LINE__, "a surprise removed child is absent from BusRelations");
    if (more) {
        for (i = 0; i < (int)more->Count; i++)
            more->Objects[i]->References--;
        ExFreePool(more);
    }
    DeleteMissingChild(child);
    child = children->Objects[0];
    child->References--;
    ExFreePool(children);
    CHECK(Send(child, NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
    CHECK(!child->Deleted);
    Check(!ChildMap(secondPort), __FILE__, __LINE__,
          "child removal unpublishes SERIALCOMM while the core session lives");
    CHECK(Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
    Check(child->Deleted && !ChildMap(kept), __FILE__, __LINE__,
          "final parent REMOVE deletes the already removed serial-less child");
    Check(g_port[0].Closes == closes + 1 && !g_port[0].Open && g_namesAtGone == 0, __FILE__, __LINE__,
          "child removal defers close until the core detaches");

    /* A kept number can be below the current minimum. Only the child
       key can tell this replug from an allocation of a fresh number. */
    g_minPortStored = 9;
    g_port[0].Gone = 0;
    parent = StartAdapter(&g_pdo);
    children = BusChildren(parent);
    CHECK(children && children->Count == 1);
    if (!children || children->Count != 1)
        return;
    Check(EnumerateChild(children->Objects[0]) == kept && WIs(kept->Port, first) && !kept->Id[18], __FILE__, __LINE__,
          "a serial-less replug keeps its hardware key and COM number");
    CHECK(InitChildPort(kept, 14, 1) == stable && stable != NULL);
    vp = RdcuVpPortOpen(first, 1, &err);
    CHECK(vp != NULL && g_port[0].Open);
    if (vp)
        CHECK(((RDCUSR_VX_PD *)vp)->PDfunctions->Close((RDCUSR_VX_PORT *)vp) == 1);
    child = children->Objects[0];
    CHECK(Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_STOP_DEVICE)) == STATUS_SUCCESS);
    CHECK(Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_START_DEVICE)) == STATUS_SUCCESS);
    more = BusChildren(parent);
    Check(more && more->Count == 1 && more->Objects[0] == child, __FILE__, __LINE__,
          "parent restart reclaims its reported child before final REMOVE");
    if (more && more->Count == 1) {
        Check(ChildMap(kept) && WIs(ChildMap(kept), first) && WIs(kept->Port, first), __FILE__, __LINE__,
              "parent restart keeps the same COM number");
        CHECK(ChildKey(more->Objects[0]) != NULL);
        CHECK(Send(more->Objects[0], NewIrp(IRP_MJ_PNP, IRP_MN_START_DEVICE)) == STATUS_SUCCESS);
        if (more->Objects[0] != child)
            DeleteMissingChild(child);
        else
            child->References--;
        RemoveChild(more->Objects[0]);
    }
    ExFreePool(more);
    ExFreePool(children);
    CHECK(Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);

    g_serialIndex[0] = 2;
    parent = StartAdapter(&g_pdo);
    children = BusChildren(parent);
    CHECK(children && children->Count == 1);
    if (!children || children->Count != 1)
        return;
    serial = EnumerateChild(children->Objects[0]);
    CHECK(serial && serial != kept);
    child = children->Objects[0];
    child->References--;
    ExFreePool(children);
    CHECK(Send(child, NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
    CHECK(!child->Deleted);
    CHECK(Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
    Check(child->Deleted, __FILE__, __LINE__, "final parent REMOVE deletes the already removed child");

    g_locationPort[0] = 2;
    g_serialIndex[0] = 4;
    g_minPortStored = 20;
    parent = StartAdapter(&g_pdo);
    children = BusChildren(parent);
    CHECK(children && children->Count == 1);
    if (!children || children->Count != 1)
        return;
    Check(EnumerateChild(children->Objects[0]) == serial && WIs(serial->Port, "COM9") && !serial->Id[18], __FILE__, __LINE__,
          "the serial string keeps the number at a new location and descriptor index");

    /* A split adapter presents the same serial string to both FDOs.
       Each core's first port still has its own adapter interface. */
    g_serialIndex[1] = g_serialIndex[0];
    g_interfaceBase[1] = 2;
    second = StartAdapter(&other);
    more = BusChildren(second);
    CHECK(more && more->Count == 1);
    if (!more || more->Count != 1)
        return;
    secondPort = EnumerateChild(more->Objects[0]);
    Check(secondPort && secondPort != serial && secondPort->Id[17] == '2', __FILE__, __LINE__,
          "functions of the same adapter keep distinct port indices");
    RemoveChild(more->Objects[0]);
    ExFreePool(more);
    CHECK(Send(second, NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
    g_serialIndex[1] = g_interfaceBase[1] = 0;
    RemoveChild(children->Objects[0]);
    ExFreePool(children);
    CHECK(Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);

    g_serialIndex[0] = 0;
    g_queryParentId = 1;
    parent = StartAdapter(&g_pdo);
    children = BusChildren(parent);
    CHECK(children && children->Count == 1);
    if (!children || children->Count != 1)
        return;
    child = children->Objects[0];
    kept = EnumerateChild(child);
    CHECK(kept != NULL);
    ExFreePool(children);
    CHECK(Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
    CHECK(!child->Deleted);
    parent = StartAdapter(&g_pdo);
    children = BusChildren(parent);
    CHECK(children && children->Count == 1);
    if (!children || children->Count != 1)
        return;
    Check(EnumerateChild(children->Objects[0]) != kept && kept && !kept->Id[18], __FILE__, __LINE__,
          "a retired PDO waiting for REMOVE reserves the instance");
    DeleteMissingChild(child);
    CHECK(kept && !ChildMap(kept));
    g_queryParentId = 0;
    RemoveChild(children->Objects[0]);
    ExFreePool(children);
    CHECK(Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
    CHECK(g_vxIrq == 0 && g_vxKeys == 0);

    TestMosVcomm(0);
    TestMosVcomm(1);
    TestMosVcommAllocationFailure();
    TestVcommUpgradeIdentity();
    TestMosVcommReservations();
    TestUnreadableSerial(0);
    TestSessionIdentity(0);
    TestPlaceIdentity(0);

    /* The NT tests begin from fresh ports. */
    g_vcommStored = VCOMM_NONE;
    g_minPortStored = 0;
    g_nports = DEFAULT_PORTS;
    g_stops = 0;
    for (i = 0; i < NPORTS; i++) {
        memset(&g_port[i], 0, sizeof(g_port[i]));
        g_port[i].Handle.Index = i;
    }
}

static void TestSides(void)
{
    int ndevs = g_ndevs;

    WCHAR stale[] = L"COM5", large[280];
    int i;

    for (i = 0; i < 279; i++)
        large[i] = 'X';
    large[i] = 0;
    CHECK(RtlWriteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"SERIALCOMM",
          L"RDCUSER\\PORT\\0123456789ABCDEF01", REG_SZ, large, sizeof(large)) == STATUS_SUCCESS);

    CHECK(RtlWriteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"SERIALCOMM",
          L"RDCUSER\\PORT\\0123456789ABCDEF00", REG_SZ, stale, sizeof(stale)) == STATUS_SUCCESS);
    CHECK(RtlWriteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"SERIALCOMM",
          L"OtherPort", REG_SZ, stale, sizeof(stale)) == STATUS_SUCCESS);
    CHECK(RtlWriteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"SERIALCOMM",
          L"RDCUSER\\PORT\\012AB", REG_SZ, stale, sizeof(stale)) == STATUS_SUCCESS);
    g_entryKey = g_haveEntry = g_haveTag = 1;
    g_published.BootTag = g_registryTag = g_now - 1;
    StartDriver(1, 0);
    CHECK(g_ndevs == ndevs + 1 && g_published.BootTag == g_now && g_registryTag == g_now);
    CHECK(!g_drv.DriverStart && !g_drv.DriverSize && !g_drv.DriverSection);
    CHECK(RdcuPdLoadEntry() == VX_CONTROL_ADDRESS);
    Check(ValueOf("RDCUSER\\PORT\\012AB") != NULL, __FILE__, __LINE__,
          "Begin preserves a foreign value with a short hex name");
    if (ValueOf("RDCUSER\\PORT\\012AB"))
        CHECK(RtlDeleteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"SERIALCOMM",
                                     L"RDCUSER\\PORT\\012AB") == STATUS_SUCCESS);
    Check(!ValueOf("RDCUSER\\PORT\\0123456789ABCDEF00") && ValueOf("OtherPort"), __FILE__, __LINE__,
          "Begin clears stale serial child values and preserves foreign entries");
    Check(!ValueOf("RDCUSER\\PORT\\0123456789ABCDEF01"), __FILE__, __LINE__,
          "Begin clears a stale child mapping with oversized data");
    if (ValueOf("RDCUSER\\PORT\\0123456789ABCDEF01"))
        (void)RtlDeleteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"SERIALCOMM", L"RDCUSER\\PORT\\0123456789ABCDEF01");
    CHECK(RtlDeleteRegistryValue(RTL_REGISTRY_DEVICEMAP, L"SERIALCOMM", L"OtherPort") == STATUS_SUCCESS);
    CHECK(strcmp(RdcuSrWdSide()->Name, "vcomm") == 0);
    CHECK(g_drv.DriverUnload == NULL);
    /* the named device that keeps the image, made at DriverEntry */
    CHECK(g_ndevs == ndevs + 1 && WIs(g_devs[ndevs]->Name, "\\Device\\RdcuSerialVcomm") &&
          !(g_devs[ndevs]->Flags & DO_DEVICE_INITIALIZING));
    TestEarlyStartWait();
    TestEarlyRemoveWait();
    TestVcommStart();
    /* a second copy of the image finds the name taken and does not begin */
    {
        UNICODE_STRING path;
        WCHAR pp[64];
        WSet(pp, "System\\CurrentControlSet\\Services\\Class\\Ports\\0003");
        RtlInitUnicodeString(&path, pp);
        memset(&g_drv, 0, sizeof(g_drv));
        g_drv.DriverExtension = &g_drvx;
        g_vmm = 1;
        g_nt = 0;
        CHECK(DriverEntry(&g_drv, &path) == STATUS_OBJECT_NAME_COLLISION);
    }
    CHECK(RdcuPdLoadEntry() == VX_CONTROL_ADDRESS);
    CHECK(g_vcommUnload != NULL);
    if (g_vcommUnload)
        g_vcommUnload(&g_drv);
    Check(!g_haveEntry && !g_haveTag && RdcuPdLoadEntry() == 0, __FILE__, __LINE__,
          "Unload removes both hand-over values");
    g_failSetType = REG_DWORD;
    CHECK(!RdcuVxPublishEntry(++g_now));
    CHECK(!g_haveEntry && !g_haveTag && !g_entryHandles);
    g_failSetType = REG_BINARY;
    CHECK(!RdcuVxPublishEntry(++g_now));
    Check(!g_haveEntry && !g_haveTag && !g_entryHandles, __FILE__, __LINE__,
          "Failed callback write removes the partial tag");
    g_failSetType = 0;
    StartDriver(0, 0);
    CHECK(strcmp(RdcuSrWdSide()->Name, "log") == 0);
    CHECK(g_drv.DriverUnload != NULL);
    StartDriver(1, 1);
    CHECK(strcmp(RdcuSrWdSide()->Name, "log") == 0);
    StartDriver(0, 1);
    CHECK(strcmp(RdcuSrWdSide()->Name, "nt") == 0);
    CHECK(g_drv.DriverUnload == NULL);
}

static void TestStart(void)
{
    int devsBefore;
    WCHAR t[40];

    /* COM5 is taken by another port; the stored lowest number is 5 */
    WSet(t, "\\DosDevices\\COM5");
    memcpy(g_links[MAX_LINKS - 1], t, sizeof(t));
    g_minPortStored = 5;
    g_port[0].Caps = UCIF_CAP_LINE | UCIF_CAP_BREAK | UCIF_CAP_FLOW | UCIF_CAP_CTSNOW | UCIF_CAP_PAIRFLOW;
    g_port[1].Caps = UCIF_CAP_LINE | UCIF_CAP_BREAK;
    CHECK(g_drvx.AddDevice(&g_drv, &g_pdo) == STATUS_SUCCESS);
    CHECK(g_ndevs >= 1);
    g_fdo = g_devs[g_ndevs - 1];
    devsBefore = g_ndevs;
    CHECK(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS);
    /* bound with no match rows, at the first interface of the set */
    CHECK(g_createMatchCount == 0 && g_startIf == RDCUCL_WH_IF_MATCH && g_createMinPort == 5);
    CHECK(g_ndevs == devsBefore + 2);
    CHECK(WIs(g_devs[devsBefore]->Name, "\\Device\\RdcuSerial0") && WIs(g_devs[devsBefore + 1]->Name, "\\Device\\RdcuSerial1"));
    CHECK(DevOfLink("COM6") == g_devs[devsBefore] && DevOfLink("COM7") == g_devs[devsBefore + 1]);
    CHECK(ValueOf("\\Device\\RdcuSerial0") != NULL && WIs(ValueOf("\\Device\\RdcuSerial0"), "COM6"));
    CHECK(ValueOf("\\Device\\RdcuSerial1") != NULL && WIs(ValueOf("\\Device\\RdcuSerial1"), "COM7"));
    CHECK((g_devs[devsBefore]->Flags & DO_BUFFERED_IO) && !(g_devs[devsBefore]->Flags & DO_DEVICE_INITIALIZING));
    /* the function device's own opens are refused */
    CHECK(Simple(g_fdo, IRP_MJ_CREATE) == STATUS_INVALID_DEVICE_REQUEST);
}

static void TestOpenAndSettings(PDEVICE_OBJECT d)
{
    SERIAL_BAUD_RATE b;
    SERIAL_LINE_CONTROL lc;
    SERIAL_HANDFLOW hf;
    SERIAL_CHARS ch;
    NTSTATUS s;
    PIRP irp;
    int sleeps;

    g_port[0].BusyLeft = 2;
    sleeps = g_sleeps;
    CHECK(Simple(d, IRP_MJ_CREATE) == STATUS_SUCCESS);
    CHECK(g_sleeps == sleeps + 2 && g_port[0].Opens == 1);
    CHECK(Simple(d, IRP_MJ_CREATE) == STATUS_ACCESS_DENIED);
    /* before any SERIAL_STATE: CTS on */
    irp = Ioctl(d, IOCTL_SERIAL_GET_MODEMSTATUS, NULL, 0, sizeof(ULONG), &s);
    CHECK(s == STATUS_SUCCESS && *(ULONG *)irp->AssociatedIrp.SystemBuffer == SERIAL_CTS_STATE);
    /* the whole default settings, DTR and RTS on */
    CHECK(g_port[0].SetStates == 1 && g_port[0].LastDcb.BaudRate == 9600 && g_port[0].LastDcb.ByteSize == 8);
    CHECK((g_port[0].LastMask & (AC_mBaudRate | AC_mBitMask | AC_mByteSize | AC_mXonChar)) ==
          (AC_mBaudRate | AC_mBitMask | AC_mByteSize | AC_mXonChar));
    CHECK(!(g_port[0].LastDcb.BitMask & (AC_fDTRDisable | AC_fRTSDisable)));

    b.BaudRate = 115200;
    CHECK(Ctl(d, IOCTL_SERIAL_SET_BAUD_RATE, &b, sizeof(b)) == STATUS_SUCCESS);
    CHECK(g_port[0].LastMask == AC_mBaudRate && g_port[0].LastDcb.BaudRate == 115200);
    /* refused by the core: the copy stays */
    g_port[0].SetStateRc = AC_IE_BAUDRATE;
    b.BaudRate = 7;
    CHECK(Ctl(d, IOCTL_SERIAL_SET_BAUD_RATE, &b, sizeof(b)) == STATUS_INVALID_PARAMETER);
    g_port[0].SetStateRc = 0;
    irp = Ioctl(d, IOCTL_SERIAL_GET_BAUD_RATE, NULL, 0, sizeof(b), &s);
    CHECK(s == STATUS_SUCCESS && ((SERIAL_BAUD_RATE *)irp->AssociatedIrp.SystemBuffer)->BaudRate == 115200);
    CHECK(irp->IoStatus.Information == sizeof(SERIAL_BAUD_RATE));
    CHECK(Ctl(d, IOCTL_SERIAL_SET_BAUD_RATE, &b, 2) == STATUS_BUFFER_TOO_SMALL);

    /* the line: refused by the side before the core */
    lc.WordLength = 9;
    lc.Parity = 0;
    lc.StopBits = 0;
    sleeps = g_port[0].SetStates;
    CHECK(Ctl(d, IOCTL_SERIAL_SET_LINE_CONTROL, &lc, sizeof(lc)) == STATUS_INVALID_PARAMETER);
    CHECK(g_port[0].SetStates == sleeps);
    lc.WordLength = 7;
    lc.Parity = 2;
    lc.StopBits = 2;
    CHECK(Ctl(d, IOCTL_SERIAL_SET_LINE_CONTROL, &lc, sizeof(lc)) == STATUS_SUCCESS);
    CHECK(g_port[0].LastDcb.ByteSize == 7 && g_port[0].LastDcb.Parity == 2 && g_port[0].LastDcb.StopBits == 2);
    irp = Ioctl(d, IOCTL_SERIAL_GET_LINE_CONTROL, NULL, 0, sizeof(lc), &s);
    CHECK(s == STATUS_SUCCESS && ((SERIAL_LINE_CONTROL *)irp->AssociatedIrp.SystemBuffer)->WordLength == 7);

    /* the handflow, kept whole and read back */
    hf.ControlHandShake = SERIAL_DTR_CONTROL | SERIAL_DSR_SENSITIVITY;
    hf.FlowReplace = SERIAL_RTS_CONTROL | SERIAL_AUTO_TRANSMIT;
    hf.XonLimit = 100;
    hf.XoffLimit = 200;
    CHECK(Ctl(d, IOCTL_SERIAL_SET_HANDFLOW, &hf, sizeof(hf)) == STATUS_SUCCESS);
    CHECK((g_port[0].LastDcb.BitMask & AC_fOutX) && g_port[0].LastDcb.XoffLim == 200);
    irp = Ioctl(d, IOCTL_SERIAL_GET_HANDFLOW, NULL, 0, sizeof(hf), &s);
    CHECK(s == STATUS_SUCCESS && memcmp(irp->AssociatedIrp.SystemBuffer, &hf, sizeof(hf)) == 0);
    hf.ControlHandShake = SERIAL_DTR_MASK;
    CHECK(Ctl(d, IOCTL_SERIAL_SET_HANDFLOW, &hf, sizeof(hf)) == STATUS_INVALID_PARAMETER);

    memset(&ch, 0, sizeof(ch));
    ch.XonChar = 0x11;
    ch.XoffChar = 0x11;
    CHECK(Ctl(d, IOCTL_SERIAL_SET_CHARS, &ch, sizeof(ch)) == STATUS_INVALID_PARAMETER);
    ch.XoffChar = 0x13;
    ch.EventChar = 0x0D;
    CHECK(Ctl(d, IOCTL_SERIAL_SET_CHARS, &ch, sizeof(ch)) == STATUS_SUCCESS);
    irp = Ioctl(d, IOCTL_SERIAL_GET_CHARS, NULL, 0, sizeof(ch), &s);
    CHECK(s == STATUS_SUCCESS && ((SERIAL_CHARS *)irp->AssociatedIrp.SystemBuffer)->EventChar == 0x0D);
    /* back to plain handflow for the rest */
    hf.ControlHandShake = SERIAL_DTR_CONTROL;
    hf.FlowReplace = SERIAL_RTS_CONTROL;
    CHECK(Ctl(d, IOCTL_SERIAL_SET_HANDFLOW, &hf, sizeof(hf)) == STATUS_SUCCESS);
}

static void TestLines(PDEVICE_OBJECT d)
{
    NTSTATUS s;
    PIRP irp;
    ULONG v;
    int ops = g_port[0].Ops, sleeps;

    CHECK(Ctl(d, IOCTL_SERIAL_CLR_DTR, NULL, 0) == STATUS_SUCCESS);
    CHECK(Ctl(d, IOCTL_SERIAL_CLR_RTS, NULL, 0) == STATUS_SUCCESS);
    g_port[0].FullLeft = 2;
    sleeps = g_sleeps;
    CHECK(Ctl(d, IOCTL_SERIAL_SET_DTR, NULL, 0) == STATUS_SUCCESS);
    CHECK(g_sleeps == sleeps + 2);
    CHECK(g_port[0].Ops == ops + 3);
    CHECK(g_port[0].Op[ops].Op == UCOP_CONTROL && g_port[0].Op[ops].Value == 2);
    CHECK(g_port[0].Op[ops + 1].Op == UCOP_CONTROL && g_port[0].Op[ops + 1].Value == 0);
    CHECK(g_port[0].Op[ops + 2].Op == UCOP_CONTROL && g_port[0].Op[ops + 2].Value == 1);
    irp = Ioctl(d, IOCTL_SERIAL_GET_DTRRTS, NULL, 0, sizeof(ULONG), &s);
    CHECK(s == STATUS_SUCCESS && *(ULONG *)irp->AssociatedIrp.SystemBuffer == SERIAL_DTR_STATE);
    irp = Ioctl(d, IOCTL_SERIAL_GET_MODEM_CONTROL, NULL, 0, sizeof(ULONG), &s);
    CHECK(s == STATUS_SUCCESS && *(ULONG *)irp->AssociatedIrp.SystemBuffer == (SERIAL_DTR_STATE | 0x08));
    v = 3;
    CHECK(Ctl(d, IOCTL_SERIAL_SET_MODEM_CONTROL, &v, sizeof(v)) == STATUS_SUCCESS);
    CHECK(g_port[0].Op[ops + 3].Op == UCOP_CONTROL && g_port[0].Op[ops + 3].Value == 3);
    /* a queue full past one second */
    g_port[0].FullLeft = 1000;
    CHECK(Ctl(d, IOCTL_SERIAL_SET_BREAK_ON, NULL, 0) == STATUS_DEVICE_BUSY);
    g_port[0].FullLeft = 0;
    CHECK(Ctl(d, IOCTL_SERIAL_SET_BREAK_ON, NULL, 0) == STATUS_SUCCESS);
    CHECK(Ctl(d, IOCTL_SERIAL_SET_BREAK_OFF, NULL, 0) == STATUS_SUCCESS);
    CHECK(g_port[0].Op[ops + 4].Op == UCOP_BREAK && g_port[0].Op[ops + 4].Value == 0xFFFF);
    CHECK(g_port[0].Op[ops + 5].Op == UCOP_BREAK && g_port[0].Op[ops + 5].Value == 0);
}

static void SetTo(PDEVICE_OBJECT d, ULONG iv, ULONG m, ULONG c, ULONG wm, ULONG wc)
{
    SERIAL_TIMEOUTS t;
    t.ReadIntervalTimeout = iv;
    t.ReadTotalTimeoutMultiplier = m;
    t.ReadTotalTimeoutConstant = c;
    t.WriteTotalTimeoutMultiplier = wm;
    t.WriteTotalTimeoutConstant = wc;
    CHECK(Ctl(d, IOCTL_SERIAL_SET_TIMEOUTS, &t, sizeof(t)) == STATUS_SUCCESS);
}

static void TestReads(PDEVICE_OBJECT d)
{
    NTSTATUS s;
    PIRP r;
    SERIAL_TIMEOUTS t;
    static char big[9000];

    t.ReadIntervalTimeout = t.ReadTotalTimeoutMultiplier = t.ReadTotalTimeoutConstant = 0xFFFFFFFFUL;
    t.WriteTotalTimeoutMultiplier = t.WriteTotalTimeoutConstant = 0;
    CHECK(Ctl(d, IOCTL_SERIAL_SET_TIMEOUTS, &t, sizeof(t)) == STATUS_INVALID_PARAMETER);

    /* a total of 100 ms */
    SetTo(d, 0, 0, 100, 0, 0);
    g_port[0].Kicks = 0;
    r = Rw(d, IRP_MJ_READ, 10, NULL, &s);
    CHECK(s == STATUS_PENDING && r->Pending);
    RunDpcs();
    CHECK(r->Completed == 0);
    CHECK(Rx(0, "abcd", 4) == 4);
    CHECK(r->Completed == 0 && (g_port[0].Kicks & UCK_RX));
    CHECK(Rx(0, "efghij", 6) == 6);
    CHECK(r->Completed == 1 && r->IoStatus.Status == STATUS_SUCCESS && r->IoStatus.Information == 10);
    CHECK(memcmp(r->AssociatedIrp.SystemBuffer, "abcdefghij", 10) == 0);

    /* the total runs out with 3 bytes */
    r = Rw(d, IRP_MJ_READ, 10, NULL, &s);
    RunDpcs();
    CHECK(Rx(0, "xyz", 3) == 3);
    Advance(60);
    CHECK(r->Completed == 0);
    Advance(50);
    CHECK(r->Completed == 1 && r->IoStatus.Status == STATUS_TIMEOUT && r->IoStatus.Information == 3);

    /* what is there at once: nothing */
    SetTo(d, 0xFFFFFFFFUL, 0, 0, 0, 0);
    r = Rw(d, IRP_MJ_READ, 10, NULL, &s);
    RunDpcs();
    CHECK(r->Completed == 1 && r->IoStatus.Status == STATUS_SUCCESS && r->IoStatus.Information == 0);

    /* a read of 0 */
    r = Rw(d, IRP_MJ_READ, 0, NULL, &s);
    CHECK(s == STATUS_SUCCESS && r->Completed == 1);

    /* the ring takes 8192; the rest stays with the core */
    CHECK(Rx(0, big, sizeof(big)) == RDCUSR_NT_RXRING);
    r = Ioctl(d, IOCTL_SERIAL_GET_COMMSTATUS, NULL, 0, sizeof(SERIAL_STATUS), &s);
    CHECK(s == STATUS_SUCCESS && ((SERIAL_STATUS *)r->AssociatedIrp.SystemBuffer)->AmountInInQueue == RDCUSR_NT_RXRING);
    {
        ULONG p = SERIAL_PURGE_RXCLEAR;
        g_port[0].Kicks = 0;
        CHECK(Ctl(d, IOCTL_SERIAL_PURGE, &p, sizeof(p)) == STATUS_SUCCESS);
        RunDpcs();
        CHECK((g_port[0].Kicks & (UCK_PURGE_RX | UCK_RX)) == (UCK_PURGE_RX | UCK_RX));
    }
    r = Ioctl(d, IOCTL_SERIAL_GET_COMMSTATUS, NULL, 0, sizeof(SERIAL_STATUS), &s);
    CHECK(((SERIAL_STATUS *)r->AssociatedIrp.SystemBuffer)->AmountInInQueue == 0);

    /* the first byte ends it */
    SetTo(d, 0xFFFFFFFFUL, 0xFFFFFFFFUL, 500, 0, 0);
    r = Rw(d, IRP_MJ_READ, 10, NULL, &s);
    RunDpcs();
    CHECK(r->Completed == 0);
    CHECK(Rx(0, "Q", 1) == 1);
    CHECK(r->Completed == 1 && r->IoStatus.Status == STATUS_SUCCESS && r->IoStatus.Information == 1);
}

static void TestWrites(PDEVICE_OBJECT d)
{
    NTSTATUS s;
    PIRP w, w2;
    unsigned char buf[64];
    ULONG m;
    UCHAR c;

    SetTo(d, 0, 0, 0, 0, 0);
    m = SERIAL_EV_TXEMPTY;
    CHECK(Ctl(d, IOCTL_SERIAL_SET_WAIT_MASK, &m, sizeof(m)) == STATUS_SUCCESS);
    g_port[0].Kicks = 0;
    w = Rw(d, IRP_MJ_WRITE, 5, "hello", &s);
    CHECK(s == STATUS_PENDING);
    RunDpcs();
    CHECK(g_port[0].Kicks & UCK_TX);
    CHECK(Pull(0, buf, sizeof(buf)) == 5 && memcmp(buf, "hello", 5) == 0);
    CHECK(Pull(0, buf, sizeof(buf)) == 0);             /* one OUT in flight */
    CHECK(w->Completed == 0);                           /* not before the device has it */
    Sent(0, 5);
    CHECK(w->Completed == 1 && w->IoStatus.Status == STATUS_SUCCESS && w->IoStatus.Information == 5);
    {
        PIRP wt = Ioctl(d, IOCTL_SERIAL_WAIT_ON_MASK, NULL, 0, sizeof(ULONG), &s);
        RunDpcs();
        CHECK(wt->Completed == 1 && *(ULONG *)wt->AssociatedIrp.SystemBuffer == SERIAL_EV_TXEMPTY);
    }

    /* an immediate character ahead of the write; a short TxDone fails it */
    c = 'Z';
    CHECK(Ctl(d, IOCTL_SERIAL_IMMEDIATE_CHAR, &c, 1) == STATUS_SUCCESS);
    CHECK(Ctl(d, IOCTL_SERIAL_IMMEDIATE_CHAR, &c, 1) == STATUS_INVALID_PARAMETER);
    w = Rw(d, IRP_MJ_WRITE, 3, "abc", &s);
    RunDpcs();
    CHECK(Pull(0, buf, sizeof(buf)) == 4 && memcmp(buf, "Zabc", 4) == 0);
    Sent(0, 2);
    CHECK(w->Completed == 1 && w->IoStatus.Status == STATUS_IO_DEVICE_ERROR && w->IoStatus.Information == 1);

    /* a write in pieces: max 4 a pull */
    w = Rw(d, IRP_MJ_WRITE, 10, "0123456789", &s);
    RunDpcs();
    CHECK(Pull(0, buf, 4) == 4 && memcmp(buf, "0123", 4) == 0);
    Sent(0, 4);
    CHECK(w->Completed == 0);
    CHECK(Pull(0, buf, 4) == 4 && memcmp(buf, "4567", 4) == 0);
    Sent(0, 4);
    CHECK(Pull(0, buf, 4) == 2 && memcmp(buf, "89", 2) == 0);
    Sent(0, 2);
    CHECK(w->Completed == 1 && w->IoStatus.Status == STATUS_SUCCESS && w->IoStatus.Information == 10);

    /* a write whose total runs out with a pull in flight: orphaned and
       purged; the next is not pulled until that pull's TxDone */
    SetTo(d, 0, 0, 0, 0, 50);
    g_port[0].Kicks = 0;
    w = Rw(d, IRP_MJ_WRITE, 6, "AAAAAA", &s);
    RunDpcs();
    CHECK(Pull(0, buf, sizeof(buf)) == 6);
    w2 = Rw(d, IRP_MJ_WRITE, 2, "BB", &s);
    RunDpcs();
    Advance(60);
    CHECK(w->Completed == 1 && w->IoStatus.Status == STATUS_TIMEOUT && w->IoStatus.Information == 0);
    CHECK(g_port[0].Kicks & UCK_PURGE_TX);
    CHECK(w2->Completed == 0);
    CHECK(Pull(0, buf, sizeof(buf)) == 0);
    Sent(0, 6);                                         /* the orphan's: credited to none */
    CHECK(w2->Completed == 0);
    CHECK(Pull(0, buf, sizeof(buf)) == 2 && memcmp(buf, "BB", 2) == 0);
    Sent(0, 2);
    CHECK(w2->Completed == 1 && w2->IoStatus.Status == STATUS_SUCCESS && w2->IoStatus.Information == 2);
    SetTo(d, 0, 0, 0, 0, 0);
}

static void TestCts(PDEVICE_OBJECT d)
{
    SERIAL_HANDFLOW hf;
    NTSTATUS s;
    PIRP w;
    unsigned char buf[16];

    /* port 0 is FTDI-like (one mode for both): CTS flow alone is the side's */
    hf.ControlHandShake = SERIAL_DTR_CONTROL | SERIAL_CTS_HANDSHAKE;
    hf.FlowReplace = SERIAL_RTS_CONTROL;
    hf.XonLimit = 100;
    hf.XoffLimit = 100;
    State(0, AC_SS_NOCTS);
    CHECK(Ctl(d, IOCTL_SERIAL_SET_HANDFLOW, &hf, sizeof(hf)) == STATUS_SUCCESS);
    w = Rw(d, IRP_MJ_WRITE, 2, "ok", &s);
    RunDpcs();
    CHECK(Pull(0, buf, sizeof(buf)) == 0);              /* held by CTS */
    {
        PIRP st = Ioctl(d, IOCTL_SERIAL_GET_COMMSTATUS, NULL, 0, sizeof(SERIAL_STATUS), &s);
        CHECK((((SERIAL_STATUS *)st->AssociatedIrp.SystemBuffer)->HoldReasons & SERIAL_TX_WAITING_FOR_CTS) != 0);
        CHECK(((SERIAL_STATUS *)st->AssociatedIrp.SystemBuffer)->AmountInOutQueue == 2);
    }
    g_port[0].Kicks = 0;
    State(0, 0);
    CHECK(g_port[0].Kicks & UCK_TX);
    CHECK(Pull(0, buf, sizeof(buf)) == 2);
    Sent(0, 2);
    CHECK(w->Completed == 1 && w->IoStatus.Status == STATUS_SUCCESS);
    {
        PIRP ms = Ioctl(d, IOCTL_SERIAL_GET_MODEMSTATUS, NULL, 0, sizeof(ULONG), &s);
        CHECK(s == STATUS_SUCCESS && (*(ULONG *)ms->AssociatedIrp.SystemBuffer & SERIAL_CTS_STATE));
    }
    hf.ControlHandShake = SERIAL_DTR_CONTROL;
    CHECK(Ctl(d, IOCTL_SERIAL_SET_HANDFLOW, &hf, sizeof(hf)) == STATUS_SUCCESS);
}

static void TestCancel(PDEVICE_OBJECT d)
{
    NTSTATUS s;
    PIRP r, wt;
    PDRIVER_CANCEL c;
    ULONG m;

    SetTo(d, 0, 0, 0, 0, 0);
    /* a cancel of a waiting read */
    r = Rw(d, IRP_MJ_READ, 4, NULL, &s);
    RunDpcs();
    CHECK(Rx(0, "12", 2) == 2);
    c = TakeCancel(r);
    CHECK(c != NULL);
    CallCancel(c, d, r);
    CHECK(r->Completed == 1 && r->IoStatus.Status == STATUS_CANCELLED && r->IoStatus.Information == 2);
    RunDpcs();

    /* a cancel landing before an ender's look: the ender leaves it */
    r = Rw(d, IRP_MJ_READ, 2, NULL, &s);
    RunDpcs();
    c = TakeCancel(r);
    CHECK(Rx(0, "34", 2) == 2);                         /* full: the DPC would end it */
    CHECK(r->Completed == 0);
    CallCancel(c, d, r);
    CHECK(r->Completed == 1 && r->IoStatus.Status == STATUS_CANCELLED);
    RunDpcs();

    /* cancelled before it was queued */
    r = NewIrp(IRP_MJ_READ, 0);
    r->Stack[0].Parameters.Read.Length = 4;
    r->Cancel = TRUE;
    CHECK(Send(d, r) == STATUS_PENDING);
    CHECK(r->Completed == 1 && r->IoStatus.Status == STATUS_CANCELLED && r->Pending);

    /* the wait on a mask: one at a time, cancelled */
    m = SERIAL_EV_RXCHAR;
    CHECK(Ctl(d, IOCTL_SERIAL_SET_WAIT_MASK, &m, sizeof(m)) == STATUS_SUCCESS);
    wt = Ioctl(d, IOCTL_SERIAL_WAIT_ON_MASK, NULL, 0, sizeof(ULONG), &s);
    CHECK(s == STATUS_PENDING);
    {
        PIRP second = Ioctl(d, IOCTL_SERIAL_WAIT_ON_MASK, NULL, 0, sizeof(ULONG), &s);
        CHECK(s == STATUS_INVALID_PARAMETER && second->Completed == 1);
    }
    c = TakeCancel(wt);
    CallCancel(c, d, wt);
    CHECK(wt->Completed == 1 && wt->IoStatus.Status == STATUS_CANCELLED);
    /* and answered by a byte */
    wt = Ioctl(d, IOCTL_SERIAL_WAIT_ON_MASK, NULL, 0, sizeof(ULONG), &s);
    CHECK(Rx(0, "x", 1) == 1);
    CHECK(wt->Completed == 1 && wt->IoStatus.Status == STATUS_SUCCESS && *(ULONG *)wt->AssociatedIrp.SystemBuffer == SERIAL_EV_RXCHAR);
    {
        ULONG p = SERIAL_PURGE_RXCLEAR;
        CHECK(Ctl(d, IOCTL_SERIAL_PURGE, &p, sizeof(p)) == STATUS_SUCCESS);
        RunDpcs();
    }
    /* a purge ends the reads */
    r = Rw(d, IRP_MJ_READ, 4, NULL, &s);
    RunDpcs();
    {
        ULONG p = SERIAL_PURGE_RXABORT;
        CHECK(Ctl(d, IOCTL_SERIAL_PURGE, &p, sizeof(p)) == STATUS_SUCCESS);
    }
    CHECK(r->Completed == 1 && r->IoStatus.Status == STATUS_CANCELLED);
    RunDpcs();
}

static void TestMisc(PDEVICE_OBJECT d)
{
    NTSTATUS s;
    PIRP irp;
    SERIAL_COMMPROP *cp;

    irp = Ioctl(d, IOCTL_SERIAL_GET_PROPERTIES, NULL, 0, sizeof(SERIAL_COMMPROP), &s);
    cp = (SERIAL_COMMPROP *)irp->AssociatedIrp.SystemBuffer;
    CHECK(s == STATUS_SUCCESS && cp->MaxRxQueue == RDCUSR_NT_RXRING && (cp->ProvCapabilities & SERIAL_PCF_RTSCTS));
    CHECK(cp->SettableData == 0x000C);
    CHECK(Ctl(d, IOCTL_SERIAL_SET_QUEUE_SIZE, NULL, 0) == STATUS_SUCCESS);
    CHECK(Ctl(d, IOCTL_SERIAL_SET_XON, NULL, 0) == STATUS_SUCCESS);
    CHECK(Ctl(d, 0x001B07FCUL, NULL, 0) == STATUS_INVALID_PARAMETER);
    irp = Ioctl(d, IOCTL_SERIAL_GET_STATS, NULL, 0, sizeof(SERIALPERF_STATS), &s);
    CHECK(s == STATUS_SUCCESS && ((SERIALPERF_STATS *)irp->AssociatedIrp.SystemBuffer)->TransmittedCount > 0);
}

static unsigned long RxCounted(unsigned char ch)
{
    FAKE_PORT *f = &g_port[0];

    CHECK(f->Filter(f->Cb.Context, 1, &ch, 1) == 1);
    return Rx(0, (const char *)&ch, 1);
}

static void TestXoffCounter(PDEVICE_OBJECT d)
{
    SERIAL_XOFF_COUNTER xc = { 50, 2, 0x13 };
    ULONG purge = SERIAL_PURGE_RXCLEAR;
    NTSTATUS s;
    PIRP irp, wr, next;
    unsigned char tx[4];
    PDRIVER_CANCEL cancel;

    CHECK(Ctl(d, IOCTL_SERIAL_XOFF_COUNTER, NULL, 0) == STATUS_BUFFER_TOO_SMALL);
    wr = Rw(d, IRP_MJ_WRITE, 1, "w", &s);
    RunDpcs();
    irp = Ioctl(d, IOCTL_SERIAL_XOFF_COUNTER, &xc, sizeof(xc), 0, &s);
    CHECK(s == STATUS_PENDING && !irp->Completed);
    xc.XoffChar = 0x14;
    next = Ioctl(d, IOCTL_SERIAL_XOFF_COUNTER, &xc, sizeof(xc), 0, &s);
    CHECK(s == STATUS_PENDING && !next->Completed);
    xc.XoffChar = 0x13;
    CHECK(RxCounted('a') == 1 && RxCounted('b') == 1 && !irp->Completed);
    CHECK(Pull(0, tx, sizeof(tx)) == 1 && tx[0] == 'w');
    Sent(0, 1);
    CHECK(wr->Completed && !irp->Completed);
    CHECK(Pull(0, tx, sizeof(tx)) == 1 && tx[0] == 0x13);
    Sent(0, 1);
    CHECK(irp->Completed && irp->IoStatus.Status == STATUS_SERIAL_MORE_WRITES);
    CHECK(Pull(0, tx, sizeof(tx)) == 1 && tx[0] == 0x14);
    Sent(0, 1);
    CHECK(RxCounted('c') == 1 && !next->Completed);
    CHECK(RxCounted('d') == 1 && next->Completed == 1 &&
          next->IoStatus.Status == STATUS_SUCCESS && next->IoStatus.Information == 0);

    tx[0] = 'i';
    CHECK(Ctl(d, IOCTL_SERIAL_IMMEDIATE_CHAR, tx, 1) == STATUS_SUCCESS);
    irp = Ioctl(d, IOCTL_SERIAL_XOFF_COUNTER, &xc, sizeof(xc), 0, &s);
    RunDpcs();
    CHECK(s == STATUS_PENDING && Pull(0, tx, sizeof(tx)) == 1 && tx[0] == 'i');
    Sent(0, 1);
    CHECK(Pull(0, tx, sizeof(tx)) == 1 && tx[0] == 0x13);
    Sent(0, 1);
    Advance(49);
    CHECK(!irp->Completed);
    Advance(1);
    CHECK(irp->Completed == 1 && irp->IoStatus.Status == STATUS_SERIAL_COUNTER_TIMEOUT);

    {
        ULONG now = g_now;

        g_now = 0;
        xc.Timeout = 0xFFFFFFFFUL;
        irp = Ioctl(d, IOCTL_SERIAL_XOFF_COUNTER, &xc, sizeof(xc), 0, &s);
        RunDpcs();
        RunDpcs();
    CHECK(s == STATUS_PENDING && Pull(0, tx, sizeof(tx)) == 1);
        Sent(0, 1);
        Advance(0x7FFFFFFFUL);
        CHECK(!irp->Completed);
        Advance(0x7FFFFFFFUL);
        CHECK(!irp->Completed);
        Advance(1);
        CHECK(irp->Completed == 1 && irp->IoStatus.Status == STATUS_SERIAL_COUNTER_TIMEOUT);
        if (!irp->Completed) {
            cancel = TakeCancel(irp);
            if (cancel)
                CallCancel(cancel, d, irp);
        }
        g_now = now;
    }

    xc.Timeout = 50;
    irp = Ioctl(d, IOCTL_SERIAL_XOFF_COUNTER, &xc, sizeof(xc), 0, &s);
    RunDpcs();
    CHECK(s == STATUS_PENDING && Pull(0, tx, sizeof(tx)) == 1 && tx[0] == xc.XoffChar);
    Sent(0, 1);
    AdvanceClock(xc.Timeout + 1);
    CHECK(g_ndpc > 0 && !irp->Completed);
    /* The queued timeout DPC must win even when enough bytes arrive first. */
    tx[0] = 'g';
    tx[1] = 'h';
    CHECK(g_port[0].Filter(g_port[0].Cb.Context, 1, tx, 2) == 2);
    CHECK(!irp->Completed);
    CHECK(Rx(0, (const char *)tx, 2) == 2);
    Check(irp->Completed == 1 && irp->IoStatus.Status == STATUS_SERIAL_COUNTER_TIMEOUT,
          __FILE__, __LINE__, "XOFF counter times out despite bytes received before the timeout DPC");

    xc.Timeout = 0;
    irp = Ioctl(d, IOCTL_SERIAL_XOFF_COUNTER, &xc, sizeof(xc), 0, &s);
    RunDpcs();
    CHECK(s == STATUS_PENDING && Pull(0, tx, sizeof(tx)) == 1);
    Sent(0, 1);
    Advance(100);
    CHECK(!irp->Completed);
    wr = Rw(d, IRP_MJ_WRITE, 1, "w", &s);
    RunDpcs();
    CHECK(irp->Completed == 1 && irp->IoStatus.Status == STATUS_SERIAL_MORE_WRITES);
    CHECK(Pull(0, tx, sizeof(tx)) == 1 && tx[0] == 'w');
    Sent(0, 1);
    CHECK(wr->Completed == 1);

    irp = Ioctl(d, IOCTL_SERIAL_XOFF_COUNTER, &xc, sizeof(xc), 0, &s);
    CHECK(s == STATUS_PENDING);
    RunDpcs();
    wr = Rw(d, IRP_MJ_WRITE, 1, "w", &s);
    RunDpcs();
    CHECK(!irp->Completed && Pull(0, tx, sizeof(tx)) == 1 && tx[0] == 0x13);
    g_port[0].Kicks = 0;
    cancel = TakeCancel(wr);
    CHECK(cancel != NULL);
    if (cancel)
        CallCancel(cancel, d, wr);
    RunDpcs();
    CHECK(wr->Completed && wr->IoStatus.Status == STATUS_CANCELLED);
    CHECK(!(g_port[0].Kicks & UCK_PURGE_TX));
    Sent(0, 1);
    CHECK(RxCounted('e') == 1 && !irp->Completed);
    CHECK(RxCounted('f') == 1 && irp->Completed &&
          irp->IoStatus.Status == STATUS_SUCCESS);

    irp = Ioctl(d, IOCTL_SERIAL_XOFF_COUNTER, &xc, sizeof(xc), 0, &s);
    RunDpcs();
    CHECK(s == STATUS_PENDING && Pull(0, tx, sizeof(tx)) == 1);
    Sent(0, 1);
    purge = SERIAL_PURGE_TXABORT;
    CHECK(Ctl(d, IOCTL_SERIAL_PURGE, &purge, sizeof(purge)) == STATUS_SUCCESS);
    CHECK(irp->Completed && irp->IoStatus.Status == STATUS_CANCELLED);
    if (!irp->Completed) {
        cancel = TakeCancel(irp);
        if (cancel)
            CallCancel(cancel, d, irp);
    }
    purge = SERIAL_PURGE_RXCLEAR;

    irp = Ioctl(d, IOCTL_SERIAL_XOFF_COUNTER, &xc, sizeof(xc), 0, &s);
    CHECK(s == STATUS_PENDING);
    cancel = TakeCancel(irp);
    CHECK(cancel != NULL);
    if (cancel)
        CallCancel(cancel, d, irp);
    RunDpcs();
    CHECK(irp->Completed == 1 && irp->IoStatus.Status == STATUS_CANCELLED);
    CHECK(Pull(0, tx, sizeof(tx)) == 0);
    CHECK(Ctl(d, IOCTL_SERIAL_PURGE, &purge, sizeof(purge)) == STATUS_SUCCESS);
}

static void TestXoffReceive(PDEVICE_OBJECT d)
{
    SERIAL_XOFF_COUNTER xc = { 0, 5, 0x13 };
    SERIAL_HANDFLOW hf, saved;
    UCHAR flow[] = { 0x13, 0x11 }, tx, escape = 0x7E;
    ULONG purge = SERIAL_PURGE_RXCLEAR;
    NTSTATUS s;
    PIRP irp;
    FAKE_PORT *f = &g_port[0];

    irp = Ioctl(d, IOCTL_SERIAL_GET_HANDFLOW, NULL, 0, sizeof(saved), &s);
    CHECK(s == STATUS_SUCCESS);
    memcpy(&saved, irp->AssociatedIrp.SystemBuffer, sizeof(saved));
    hf = saved;
    hf.FlowReplace |= SERIAL_AUTO_TRANSMIT;
    CHECK(Ctl(d, IOCTL_SERIAL_SET_HANDFLOW, &hf, sizeof(hf)) == STATUS_SUCCESS);
    g_pauseFlow = UCK_TX_HOLD;
    g_flowReply = flow[1];
    CHECK(Ctl(d, IOCTL_SERIAL_SET_XOFF, NULL, 0) == STATUS_SUCCESS);
    CHECK(g_pauseFlow == 0 && g_flowBefore != 0 && !(f->Kicks & UCK_TX_HOLD));
    g_flowBefore = 0;
    CHECK(f->Filter(f->Cb.Context, 1, &flow[0], 1) == 0);
    g_pauseFlow = UCK_TX_RESUME;
    g_flowReply = flow[0];
    CHECK(Ctl(d, IOCTL_SERIAL_SET_XON, NULL, 0) == STATUS_SUCCESS);
    CHECK(g_pauseFlow == 0 && g_flowBefore != 0 && (f->Kicks & UCK_TX_HOLD));
    g_flowBefore = 0;
    CHECK(Ctl(d, IOCTL_SERIAL_SET_XON, NULL, 0) == STATUS_SUCCESS);
    RunDpcs();
    CHECK(Ctl(d, IOCTL_SERIAL_LSRMST_INSERT, &escape, 1) == STATUS_SUCCESS);
    irp = Ioctl(d, IOCTL_SERIAL_XOFF_COUNTER, &xc, sizeof(xc), 0, &s);
    RunDpcs();
    CHECK(s == STATUS_PENDING && Pull(0, &tx, 1) == 1);
    Sent(0, 1);
    CHECK(f->Filter(f->Cb.Context, 1, flow, sizeof(flow)) == 0);
    RunDpcs();
    CHECK(!irp->Completed);
    State(0, AC_SS_OVERRUN | UCIF_SS_RX_LOST);
    CHECK(!irp->Completed); /* three inserted status bytes */
    CHECK(RxCounted(escape) == 1 && irp->Completed &&
          irp->IoStatus.Status == STATUS_SUCCESS); /* two escaped bytes */
    CHECK(f->FilterPacket != NULL && f->Packet != NULL);
    if (f->FilterPacket != NULL && f->Packet != NULL) {
        UCHAR data = 'x';

        irp = Ioctl(d, IOCTL_SERIAL_XOFF_COUNTER, &xc, sizeof(xc), 0, &s);
        RunDpcs();
        CHECK(s == STATUS_PENDING && Pull(0, &tx, 1) == 1 && tx == xc.XoffChar);
        Sent(0, 1);
        CHECK(f->FilterPacket(f->Cb.Context, 1, AC_SS_PARITY, &data, 1) == 1);
        CHECK(f->Packet(f->Cb.Context, 1, AC_SS_PARITY, 1, &data, 1) == 1);
        RunDpcs();
        Check(!irp->Completed, __FILE__, __LINE__,
              "XOFF counter waits after one errored byte and three inserted status bytes");
        CHECK(RxCounted('y') == 1 && irp->Completed == 1 &&
              irp->IoStatus.Status == STATUS_SUCCESS);
    }
    escape = 0;
    CHECK(Ctl(d, IOCTL_SERIAL_LSRMST_INSERT, &escape, 1) == STATUS_SUCCESS);
    CHECK(Ctl(d, IOCTL_SERIAL_SET_HANDFLOW, &saved, sizeof(saved)) == STATUS_SUCCESS);
    CHECK(Ctl(d, IOCTL_SERIAL_PURGE, &purge, sizeof(purge)) == STATUS_SUCCESS);
}

static void TestInsert(PDEVICE_OBJECT d, PDEVICE_OBJECT plain)
{
    static const unsigned char expected[] = { 'a', 0x7E, 3, 0x32,
                                              0x7E, 2, 4, 0x7E, 3, 0x70, 0x7E, 0, 'b' };
    UCHAR ch = 0x7E;
    NTSTATUS s;
    PIRP irp;

    CHECK(Simple(plain, IRP_MJ_CREATE) == STATUS_SUCCESS);
    State(1, 0);
    CHECK(Ctl(plain, IOCTL_SERIAL_LSRMST_INSERT, &ch, sizeof(ch)) == STATUS_SUCCESS);
    CHECK(Rx(1, "a", 1) == 1);
    State(1, AC_SS_DSR);
    State(1, AC_SS_DSR | AC_SS_PARITY);
    State(1, AC_SS_DSR | AC_SS_RING);
    CHECK(Rx(1, "~b", 2) == 2);
    irp = Rw(plain, IRP_MJ_READ, sizeof(expected), NULL, &s);
    RunDpcs();
    CHECK(irp->Completed == 1 && irp->IoStatus.Information == sizeof(expected) &&
          memcmp(irp->AssociatedIrp.SystemBuffer, expected, sizeof(expected)) == 0);
    CHECK(Simple(plain, IRP_MJ_CLEANUP) == STATUS_SUCCESS);
    CHECK(Simple(plain, IRP_MJ_CLOSE) == STATUS_SUCCESS);
    CHECK(Ctl(d, IOCTL_SERIAL_LSRMST_INSERT, &ch, sizeof(ch)) == STATUS_SUCCESS);
    {
        SERIAL_CHARS chars = { 0, 0, 0, 0, 0x7E, 0x13 };
        CHECK(Ctl(d, IOCTL_SERIAL_SET_CHARS, &chars, sizeof(chars)) == STATUS_INVALID_PARAMETER);
        chars.XonChar = 0x11;
        chars.XoffChar = ch;
        CHECK(Ctl(d, IOCTL_SERIAL_SET_CHARS, &chars, sizeof(chars)) == STATUS_INVALID_PARAMETER);
    }

    {
        static const unsigned char packet[] = { 0x7E, 3, 0x32, 0x7E, 1, 5, 'x',
                                                0x7E, 1, 5, 'y',
                                                0x7E, 3, 0x12, 'z', 'q',
                                                0x7E, 1, 0x11, 0 };
        FAKE_PORT *f = &g_port[0];

        CHECK(f->Packet != NULL);
        if (f->Packet != NULL) {
            State(0, AC_SS_DSR | AC_SS_PARITY);
            State(0, 0);
            CHECK(f->Packet(f->Cb.Context, 1, AC_SS_DSR | AC_SS_PARITY, 1,
                            (const unsigned char *)"xy", 2) == 2);
            CHECK(f->Packet(f->Cb.Context, 1, 0, 1, (const unsigned char *)"z", 1) == 1);
            CHECK(f->Packet(f->Cb.Context, 1, AC_SS_BREAK, 1,
                            (const unsigned char *)"q", 1) == 1);
            CHECK(f->Packet(f->Cb.Context, 1, AC_SS_BREAK, 1,
                            (const unsigned char *)"", 1) == 1);
            irp = Rw(d, IRP_MJ_READ, sizeof(packet), NULL, &s);
            RunDpcs();
            CHECK(irp->Completed == 1 && irp->IoStatus.Information == sizeof(packet) &&
                  memcmp(irp->AssociatedIrp.SystemBuffer, packet, sizeof(packet)) == 0);
            if (!irp->Completed) {
                PDRIVER_CANCEL cancel = TakeCancel(irp);
                if (cancel)
                    CallCancel(cancel, d, irp);
            }
            {
                ULONG purge = SERIAL_PURGE_RXCLEAR;
                CHECK(Ctl(d, IOCTL_SERIAL_PURGE, &purge, sizeof(purge)) == STATUS_SUCCESS);
            }
        }
    }
    {
        static const unsigned char overrun[] = { 0x7E, 2, 2 };

        State(0, AC_SS_OVERRUN | UCIF_SS_RX_LOST);
        irp = Rw(d, IRP_MJ_READ, sizeof(overrun), NULL, &s);
        RunDpcs();
        CHECK(irp->Completed == 1 && irp->IoStatus.Information == sizeof(overrun) &&
              memcmp(irp->AssociatedIrp.SystemBuffer, overrun, sizeof(overrun)) == 0);
        if (!irp->Completed) {
            PDRIVER_CANCEL cancel = TakeCancel(irp);
            if (cancel)
                CallCancel(cancel, d, irp);
        }
    }
    ch = 0;
    CHECK(Ctl(d, IOCTL_SERIAL_LSRMST_INSERT, &ch, sizeof(ch)) == STATUS_SUCCESS);
}

static void TestSerialControls(PDEVICE_OBJECT d)
{
    static char data[RDCUSR_NT_RXRING];
    SERIAL_HANDFLOW hf;
    SERIALPERF_STATS *stats;
    NTSTATUS s;
    PIRP wait, irp, wr;
    ULONG mask = 0x1C00UL, invalid = 0x2000UL, purge = SERIAL_PURGE_RXCLEAR;
    ULONG pulled, threshold = RDCUSR_NT_RXRING * 4 / 5;
    unsigned char tx[8];

    CHECK(Ctl(d, IOCTL_SERIAL_SET_WAIT_MASK, &mask, sizeof(mask)) == STATUS_SUCCESS);
    wait = Ioctl(d, IOCTL_SERIAL_WAIT_ON_MASK, NULL, 0, sizeof(ULONG), &s);
    CHECK(s == STATUS_PENDING && wait->Completed == 0);
    State(0, AC_SS_NOCTS | AC_SS_DSR | AC_SS_DCD | AC_SS_RING);
    CHECK(wait->Completed == 0);
    CHECK(Ctl(d, IOCTL_SERIAL_SET_WAIT_MASK, &invalid, sizeof(invalid)) == STATUS_INVALID_PARAMETER);
    CHECK(wait->Completed == 0);
    memset(data, 'z', sizeof(data));
    CHECK(Rx(0, data, threshold) == threshold && wait->Completed == 0);
    CHECK(Rx(0, data, 1) == 1 && wait->Completed == 1 &&
          *(ULONG *)wait->AssociatedIrp.SystemBuffer == 0x0400UL);
    wait = Ioctl(d, IOCTL_SERIAL_WAIT_ON_MASK, NULL, 0, sizeof(ULONG), &s);
    CHECK(Rx(0, data, 1) == 1 && wait->Completed == 0);
    CHECK(Ctl(d, IOCTL_SERIAL_PURGE, &purge, sizeof(purge)) == STATUS_SUCCESS);
    RunDpcs();

    CHECK(Ctl(d, IOCTL_SERIAL_CLEAR_STATS, NULL, 0) == STATUS_SUCCESS);
    mask = SERIAL_EV_ERR | SERIAL_EV_PERR;
    CHECK(Ctl(d, IOCTL_SERIAL_SET_WAIT_MASK, &mask, sizeof(mask)) == STATUS_SUCCESS);
    wait = Ioctl(d, IOCTL_SERIAL_WAIT_ON_MASK, NULL, 0, sizeof(ULONG), &s);
    State(0, AC_SS_FRAMING | AC_SS_OVERRUN);
    CHECK(wait->Completed == 1 && *(ULONG *)wait->AssociatedIrp.SystemBuffer == SERIAL_EV_ERR);
    wait = Ioctl(d, IOCTL_SERIAL_WAIT_ON_MASK, NULL, 0, sizeof(ULONG), &s);
    State(0, AC_SS_PARITY);
    CHECK(wait->Completed == 1 && *(ULONG *)wait->AssociatedIrp.SystemBuffer == SERIAL_EV_ERR);
    mask = SERIAL_EV_PERR;
    CHECK(Ctl(d, IOCTL_SERIAL_SET_WAIT_MASK, &mask, sizeof(mask)) == STATUS_SUCCESS);
    wait = Ioctl(d, IOCTL_SERIAL_WAIT_ON_MASK, NULL, 0, sizeof(ULONG), &s);
    State(0, AC_SS_PARITY);
    CHECK(wait->Completed == 0);
    irp = Ioctl(d, IOCTL_SERIAL_GET_STATS, NULL, 0, sizeof(*stats), &s);
    stats = (SERIALPERF_STATS *)irp->AssociatedIrp.SystemBuffer;
    CHECK(s == STATUS_SUCCESS && stats->FrameErrorCount == 1 &&
          stats->SerialOverrunErrorCount == 1 && stats->ParityErrorCount == 2);
    CHECK(Ctl(d, IOCTL_SERIAL_CLEAR_STATS, NULL, 0) == STATUS_SUCCESS);
    irp = Ioctl(d, IOCTL_SERIAL_GET_STATS, NULL, 0, sizeof(*stats), &s);
    stats = (SERIALPERF_STATS *)irp->AssociatedIrp.SystemBuffer;
    CHECK(s == STATUS_SUCCESS && stats->FrameErrorCount == 0 &&
          stats->SerialOverrunErrorCount == 0 && stats->ParityErrorCount == 0);

    mask = SERIAL_EV_RXCHAR;
    CHECK(Ctl(d, IOCTL_SERIAL_SET_WAIT_MASK, &mask, sizeof(mask)) == STATUS_SUCCESS);
    wait = Ioctl(d, IOCTL_SERIAL_WAIT_ON_MASK, NULL, 0, sizeof(ULONG), &s);
    CHECK(Rx(0, "xy", 2) == 2 && wait->Completed == 1);
    irp = Ioctl(d, IOCTL_SERIAL_GET_STATS, NULL, 0, sizeof(*stats), &s);
    CHECK(s == STATUS_SUCCESS && ((SERIALPERF_STATS *)irp->AssociatedIrp.SystemBuffer)->ReceivedCount == 2);
    irp = Rw(d, IRP_MJ_READ, 2, NULL, &s);
    RunDpcs();
    CHECK(irp->Completed == 1 && irp->IoStatus.Information == 2);
    irp = Ioctl(d, IOCTL_SERIAL_GET_STATS, NULL, 0, sizeof(*stats), &s);
    CHECK(s == STATUS_SUCCESS && ((SERIALPERF_STATS *)irp->AssociatedIrp.SystemBuffer)->ReceivedCount == 2);

    CHECK(Ctl(d, IOCTL_SERIAL_SET_XOFF, NULL, 0) == STATUS_SUCCESS);
    wr = Rw(d, IRP_MJ_WRITE, 1, "v", &s);
    RunDpcs();
    pulled = Pull(0, tx, sizeof(tx));
    CHECK(pulled == 0);
    if (pulled != 0) {
        Sent(0, pulled);
    }
    CHECK(wr->Completed == 0);
    g_port[0].Kicks = 0;
    CHECK(Ctl(d, IOCTL_SERIAL_SET_XON, NULL, 0) == STATUS_SUCCESS);
    RunDpcs();
    CHECK(g_port[0].Kicks & UCK_TX);
    if (wr->Completed == 0) {
        CHECK(Pull(0, tx, sizeof(tx)) == 1 && tx[0] == 'v');
        Sent(0, 1);
    }
    CHECK(wr->Completed == 1 && wr->IoStatus.Status == STATUS_SUCCESS);

    memset(&hf, 0, sizeof(hf));
    hf.ControlHandShake = SERIAL_DTR_HANDSHAKE;
    hf.FlowReplace = SERIAL_RTS_HANDSHAKE;
    CHECK(Ctl(d, IOCTL_SERIAL_SET_HANDFLOW, &hf, sizeof(hf)) == STATUS_SUCCESS);
    CHECK(Ctl(d, IOCTL_SERIAL_SET_DTR, NULL, 0) == STATUS_INVALID_PARAMETER);
    CHECK(Ctl(d, IOCTL_SERIAL_CLR_DTR, NULL, 0) == STATUS_INVALID_PARAMETER);
    CHECK(Ctl(d, IOCTL_SERIAL_SET_RTS, NULL, 0) == STATUS_INVALID_PARAMETER);
    CHECK(Ctl(d, IOCTL_SERIAL_CLR_RTS, NULL, 0) == STATUS_INVALID_PARAMETER);
    hf.FlowReplace = SERIAL_TRANSMIT_TOGGLE;
    CHECK(Ctl(d, IOCTL_SERIAL_SET_HANDFLOW, &hf, sizeof(hf)) == STATUS_SUCCESS);
    CHECK(Ctl(d, IOCTL_SERIAL_SET_RTS, NULL, 0) == STATUS_INVALID_PARAMETER);
    CHECK(Ctl(d, IOCTL_SERIAL_CLR_RTS, NULL, 0) == STATUS_INVALID_PARAMETER);
}

/* A close during the detach: held until Left. */
static RDCUSR_PORT *g_heldPort;
static int g_heldLefts;
static PDEVICE_OBJECT g_heldDev;
static PIRP g_heldClose;

static void HeldLeftHook(PKEVENT e)
{
    (void)e;
    g_detaching = 0;                    /* the detach has returned */
    g_heldLefts++;
    RdcuSrNtSide.Left(NULL, g_heldPort);
}

static void CloseDuringDetach(void)
{
    g_waithook = HeldLeftHook;
    g_heldClose = NewIrp(IRP_MJ_CLOSE, 0);
    CHECK(Send(g_heldDev, g_heldClose) == STATUS_SUCCESS);
    g_waithook = NULL;
}

static void TestCleanupAdmission(PDEVICE_OBJECT d)
{
    SERIAL_XOFF_COUNTER xc = { 0, 1, 0x13 };
    ULONG mask = SERIAL_EV_RXCHAR;
    NTSTATUS s;
    PIRP irp;

    CHECK(Ctl(d, IOCTL_SERIAL_SET_WAIT_MASK, &mask, sizeof(mask)) == STATUS_SUCCESS);
    CHECK(Simple(d, IRP_MJ_CLEANUP) == STATUS_SUCCESS);
    irp = Ioctl(d, IOCTL_SERIAL_XOFF_COUNTER, &xc, sizeof(xc), 0, &s);
    CHECK(s == STATUS_CANCELLED && irp->Completed == 1);
    irp = Ioctl(d, IOCTL_SERIAL_WAIT_ON_MASK, NULL, 0, sizeof(mask), &s);
    CHECK(s == STATUS_CANCELLED && irp->Completed == 1);
    irp = Rw(d, IRP_MJ_READ, 1, NULL, &s);
    CHECK(s == STATUS_CANCELLED && irp->Completed == 1);
    irp = Rw(d, IRP_MJ_WRITE, 1, "w", &s);
    CHECK(s == STATUS_CANCELLED && irp->Completed == 1);
    CHECK(Simple(d, IRP_MJ_CLEANUP) == STATUS_SUCCESS);
    CHECK(Simple(d, IRP_MJ_CLOSE) == STATUS_SUCCESS);
    CHECK(Simple(d, IRP_MJ_CREATE) == STATUS_SUCCESS);
    irp = Ioctl(d, IOCTL_SERIAL_XOFF_COUNTER, &xc, sizeof(xc), 0, &s);
    CHECK(s == STATUS_PENDING && !irp->Completed);
    CHECK(Simple(d, IRP_MJ_CLEANUP) == STATUS_SUCCESS);
    CHECK(irp->Completed == 1 && irp->IoStatus.Status == STATUS_CANCELLED);
    CHECK(Simple(d, IRP_MJ_CLOSE) == STATUS_SUCCESS);
    CHECK(Simple(d, IRP_MJ_CREATE) == STATUS_SUCCESS);
}

static void TestFintekInsert(PDEVICE_OBJECT d)
{
    static const UCHAR expected[] = { 'a', 0x7E, 1, 5, 'b', 'c',
                                      0x7E, 1, 9, 'd', 0x7E, 1, 0x11, 'e' };
    static const AC_U16 errors[] = { AC_SS_PARITY, AC_SS_FRAMING, AC_SS_BREAK };
    static const UCHAR data[] = { 'b', 'd', 'e' };
    FAKE_PORT *f = &g_port[0];
    UCHAR escape = 0x7E;
    NTSTATUS status;
    PIRP read;
    unsigned i;

    CHECK(Ctl(d, IOCTL_SERIAL_LSRMST_INSERT, &escape, sizeof(escape)) == STATUS_SUCCESS);
    CHECK(f->Packet != NULL);
    if (f->Packet == NULL)
        return;
    for (i = 0; i < sizeof(data); i++)
        State(0, errors[i]);
    CHECK(Rx(0, "a", 1) == 1);
    for (i = 0; i < sizeof(data); i++) {
        CHECK(f->Packet(f->Cb.Context, 1, errors[i], 1, &data[i], 1) == 1);
        if (i == 0)
            CHECK(Rx(0, "c", 1) == 1);
    }
    read = Rw(d, IRP_MJ_READ, sizeof(expected), NULL, &status);
    RunDpcs();
    CHECK(read->Completed == 1 && read->IoStatus.Information == sizeof(expected) &&
          memcmp(read->AssociatedIrp.SystemBuffer, expected, sizeof(expected)) == 0);
}

static void TestRemoval(PDEVICE_OBJECT d0, PDEVICE_OBJECT d1)
{
    NTSTATUS s;
    PIRP r, wt, xoff;
    SERIAL_XOFF_COUNTER xc = { 0, 1, 0x13 };
    ULONG m;
    int ndevs;

    /* port 0 open with a read and a wait waiting; port 1 open, closed
       during the detach */
    SetTo(d0, 0, 0, 0, 0, 0);
    m = SERIAL_EV_DSR;
    CHECK(Ctl(d0, IOCTL_SERIAL_SET_WAIT_MASK, &m, sizeof(m)) == STATUS_SUCCESS);
    r = Rw(d0, IRP_MJ_READ, 4, NULL, &s);
    wt = Ioctl(d0, IOCTL_SERIAL_WAIT_ON_MASK, NULL, 0, sizeof(ULONG), &s);
    xoff = Ioctl(d0, IOCTL_SERIAL_XOFF_COUNTER, &xc, sizeof(xc), 0, &s);
    CHECK(s == STATUS_PENDING);
    RunDpcs();
    CHECK(Simple(d1, IRP_MJ_CREATE) == STATUS_SUCCESS);
    g_heldPort = &g_port[1].Handle;
    g_heldDev = d1;
    g_detachHook = CloseDuringDetach;
    CHECK(Pnp(IRP_MN_SURPRISE_REMOVAL) == STATUS_SUCCESS);
    g_detachHook = NULL;
    CHECK(g_stops == 1);
    CHECK(r->Completed == 1 && r->IoStatus.Status == STATUS_NO_SUCH_DEVICE);
    CHECK(wt->Completed == 1 && wt->IoStatus.Status == STATUS_NO_SUCH_DEVICE);
    CHECK(xoff->Completed == 1 && xoff->IoStatus.Status == STATUS_NO_SUCH_DEVICE);
    /* the names were gone before Gone ended the waiting requests */
    CHECK(g_namesAtGone == 0);
    /* port 1's close waited for Left and then closed, after the detach */
    CHECK(g_heldLefts == 1 && g_heldClose->Completed == 1 && g_port[1].ClosedAfterDetach == 1);
    /* the names are gone; port 0 still has its handle */
    CHECK(LinkOf("COM6") < 0 && LinkOf("COM7") < 0);
    CHECK(ValueOf("\\Device\\RdcuSerial0") == NULL && ValueOf("\\Device\\RdcuSerial1") == NULL);
    r = Rw(d0, IRP_MJ_READ, 4, NULL, &s);
    CHECK(s == STATUS_NO_SUCH_DEVICE && r->Completed == 1);
    /* after Gone: a request that changes the port refused, one that reads it answered */
    {
        SERIAL_TIMEOUTS t;
        UCHAR c = 'x';
        memset(&t, 0, sizeof(t));
        CHECK(Ctl(d0, IOCTL_SERIAL_SET_TIMEOUTS, &t, sizeof(t)) == STATUS_NO_SUCH_DEVICE);
        CHECK(Ctl(d0, IOCTL_SERIAL_IMMEDIATE_CHAR, &c, 1) == STATUS_NO_SUCH_DEVICE);
        CHECK(Ctl(d0, IOCTL_SERIAL_SET_DTR, NULL, 0) == STATUS_NO_SUCH_DEVICE);
        r = Ioctl(d0, IOCTL_SERIAL_GET_TIMEOUTS, NULL, 0, sizeof(t), &s);
        CHECK(s == STATUS_SUCCESS && r->Completed == 1);
    }
    CHECK(Simple(d0, IRP_MJ_CLEANUP) == STATUS_SUCCESS);
    CHECK(Simple(d0, IRP_MJ_CLOSE) == STATUS_SUCCESS);
    CHECK(g_port[0].ClosedAfterDetach == 1 && g_port[0].Open == 0);
    /* a new start: the devices are taken from the free list, none made */
    ndevs = g_ndevs;
    g_port[0].Gone = g_port[1].Gone = 0;
    g_minPortStored = 0;
    g_firstFamily = AC_FAM_FINTEK;
    CHECK(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS);
    CHECK(g_ndevs == ndevs);
    CHECK(DevOfLink("COM3") != NULL && DevOfLink("COM4") != NULL);
    CHECK(Simple(DevOfLink("COM3"), IRP_MJ_CREATE) == STATUS_SUCCESS);
    TestFintekInsert(DevOfLink("COM3"));
    CHECK(Simple(DevOfLink("COM3"), IRP_MJ_CLOSE) == STATUS_SUCCESS);
    CHECK(Pnp(IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    CHECK(g_fdo->Deleted == 1);
    CHECK(LinkOf("COM3") < 0 && LinkOf("COM4") < 0);
    /* a device with no port refuses an open */
    CHECK(Simple(d0, IRP_MJ_CREATE) == STATUS_NO_SUCH_DEVICE);
}

/* The existing named-object NT path can publish four channels from one FDO. */
static void MosPortPublication(void)
{
    static const char *const names[] = { "COM4", "COM5", "COM6", "COM7" };
    static const WCHAR reserved[] = L"\\DosDevices\\COM3";
    PDEVICE_OBJECT ports[4];
    int i;

    g_nativeNt = 1;
    g_hostedNt = 1;
    StartDriver(0, 1);
    g_nports = 4;
    g_firstFamily = AC_FAM_MCS78;
    g_minPortStored = 3;
    memcpy(g_links[MAX_LINKS - 1], reserved, sizeof(reserved));
    g_linkTo[MAX_LINKS - 1][0] = 0;
    for (i = 0; i < 4; i++) {
        memset(&g_port[i], 0, sizeof(g_port[i]));
        g_port[i].Handle.Index = i;
        g_port[i].Caps = UCIF_CAP_LINE | UCIF_CAP_BREAK;
    }
    CHECK(g_drvx.AddDevice(&g_drv, &g_pdo) == STATUS_SUCCESS);
    g_fdo = g_devs[g_ndevs - 1];
    CHECK(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS);
    for (i = 0; i < 4; i++) {
        ports[i] = DevOfLink(names[i]);
        Check(ports[i] != NULL, __FILE__, __LINE__,
              "the NT shim keeps its named COM objects at WDM 1.10");
        if (ports[i] != NULL) {
            CHECK(Simple(ports[i], IRP_MJ_CREATE) == STATUS_SUCCESS);
            CHECK(g_port[i].Open && g_port[i].Opens == 1);
        }
    }
    CHECK(Pnp(IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    for (i = 0; i < 4; i++) {
        CHECK(LinkOf(names[i]) < 0);
        if (ports[i] != NULL) {
            CHECK(Simple(ports[i], IRP_MJ_CLOSE) == STATUS_SUCCESS);
            CHECK(!g_port[i].Open);
        }
    }
    g_links[MAX_LINKS - 1][0] = 0;
}

static void MosNtLocation(void)
{
    static const char *const names[2][NPORTS] = {
        { "COM70", "COM71", "COM72", "COM73" },
        { "COM74", "COM75", "COM76", "COM77" }
    };
    DEVICE_OBJECT other;
    PDEVICE_OBJECT parent[2], port[2][NPORTS], retired[NPORTS];
    PDEVICE_RELATIONS oldChildren = NULL;
    PDEVICE_RELATIONS children[2];
    CHILD_KEY *keys[2][NPORTS], *key;
    int adapter, i, pass;

    memset(&other, 0, sizeof(other));
    other.Adapter = 1;
    g_locationPort[0] = 6;
    g_locationPort[1] = 7;
    g_serialIndex[0] = g_serialIndex[1] = 0;
    g_minPortStored = 70;
    for (pass = 0; pass < 4; pass++) {
        for (adapter = 0; adapter < (pass ? 1 : 2); adapter++) {
            for (i = 0; i < NPORTS; i++) {
                int at = adapter * NPORTS + i;
                memset(&g_port[at], 0, sizeof(g_port[at]));
                g_port[at].Handle.Index = at;
                g_port[at].Caps = UCIF_CAP_LINE;
            }
            parent[adapter] = StartAdapter(adapter ? &other : &g_pdo);
            children[adapter] = BusChildren(parent[adapter]);
            CHECK(children[adapter] && children[adapter]->Count == NPORTS);
            if (!children[adapter] || children[adapter]->Count != NPORTS)
                return;
            for (i = 0; i < NPORTS; i++) {
                PDEVICE_OBJECT pdo = children[adapter]->Objects[i];

                key = ChildKey(pdo);
                CHECK(key != NULL);
                if (!key)
                    return;
                if (!pass) {
                    keys[adapter][i] = key;
                    if (adapter)
                        CHECK(key != keys[0][i] && !key->Id[18]);
                } else if (pass == 1) {
                    CHECK(key != keys[0][i] && key->Id[18] != 0 && !key->Port[0]);
                    CHECK(!oldChildren->Objects[i]->Deleted &&
                          ChildKey(oldChildren->Objects[i]) == keys[0][i]);
                } else if (pass == 2) {
                    CHECK(key == keys[0][i]);
                } else {
                    CHECK(key != keys[0][i] && key != keys[1][i]);
                }
                CHECK(g_drvx.AddDevice(&g_drv, pdo) == STATUS_SUCCESS);
                port[adapter][i] = g_devs[g_ndevs - 1];
                CHECK(Send(port[adapter][i], NewIrp(IRP_MJ_PNP, IRP_MN_START_DEVICE)) == STATUS_SUCCESS);
                if (pass < 3)
                    CHECK(WIs(key->Port, names[adapter][i]) &&
                          DevOfLink(names[adapter][i]) == port[adapter][i]);
                CHECK(Simple(port[adapter][i], IRP_MJ_CREATE) == STATUS_SUCCESS);
            }
        }
        if (!pass) {
            for (i = 0; i < NPORTS; i++)
                CHECK(g_port[i].Open && g_port[NPORTS + i].Open);
        }
        if (pass == 1) {
            for (i = 0; i < NPORTS; i++) {
                PIRP read = NewIrp(IRP_MJ_READ, 0);
                read->Stack[0].Parameters.Read.Length = 1;
                CHECK(Send(retired[i], read) == STATUS_NO_SUCH_DEVICE);
                CHECK(Simple(retired[i], IRP_MJ_CLOSE) == STATUS_SUCCESS);
                CHECK(g_port[i].Open);
                CHECK(Send(retired[i], NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
                CHECK(oldChildren->Objects[i]->Deleted &&
                      DevOfLink(names[0][i]) == port[0][i]);
            }
            ExFreePool(oldChildren);
        }
        for (adapter = 0; adapter < (pass ? 1 : 2); adapter++) {
            CHECK(Send(parent[adapter], NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
            if (!pass && !adapter) {
                oldChildren = children[adapter];
                for (i = 0; i < NPORTS; i++)
                    retired[i] = port[adapter][i];
                continue;
            }
            for (i = 0; i < NPORTS; i++) {
                CHECK(Simple(port[adapter][i], IRP_MJ_CLOSE) == STATUS_SUCCESS);
                CHECK(Send(port[adapter][i], NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
                CHECK(children[adapter]->Objects[i]->Deleted);
            }
            ExFreePool(children[adapter]);
        }
        if (pass == 2)
            g_locationPort[0] = 8;
    }
}

static PDEVICE_OBJECT g_retryChild;

static void StopDuringCreate(void)
{
    CHECK(Send(g_retryChild, NewIrp(IRP_MJ_PNP, IRP_MN_STOP_DEVICE)) == STATUS_SUCCESS);
    CHECK(Send(g_retryChild, NewIrp(IRP_MJ_PNP, IRP_MN_START_DEVICE)) == STATUS_SUCCESS);
}

static PDEVICE_OBJECT g_preparingParent;

static void ProbeUnpublishedChildren(void)
{
    PDEVICE_RELATIONS children = BusChildren(g_preparingParent);

    g_betweenChildren = NULL;
    Check(children && children->Count == 0, __FILE__, __LINE__,
          "BusRelations hides serial children during parent START");
    ExFreePool(children);
}

static NTSTATUS OpenDuringPortWrite(void)
{
    PDEVICE_OBJECT port = DevOfLink("COM29");
    int opens = g_port[0].Opens;
    NTSTATUS status = port ? Simple(port, IRP_MJ_CREATE) : STATUS_SUCCESS;

    Check(port && status == STATUS_NO_SUCH_DEVICE && g_port[0].Opens == opens,
          __FILE__, __LINE__, "CREATE is closed during the PortName write");
    if (port && status == STATUS_SUCCESS)
        CHECK(Simple(port, IRP_MJ_CLOSE) == STATUS_SUCCESS);
    return STATUS_IO_DEVICE_ERROR;
}

static void MosNtChildAllocation(void)
{
    int count, stops, first, i;
    PDEVICE_OBJECT parent;
    PDEVICE_RELATIONS children;
    NTSTATUS status;

    for (count = 1; count <= NPORTS; count += NPORTS - 1) {
        g_nports = count;
        CHECK(g_drvx.AddDevice(&g_drv, &g_pdo) == STATUS_SUCCESS);
        parent = g_devs[g_ndevs - 1];
        first = g_ndevs;
        stops = g_stops;
        g_childFailAt = count == 1 ? 1 : 2;
        g_preparingParent = parent;
        if (count > 1)
            g_betweenChildren = ProbeUnpublishedChildren;
        status = Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_START_DEVICE));
        Check(status == STATUS_INSUFFICIENT_RESOURCES, __FILE__, __LINE__,
              "PDO allocation failure fails parent START");
        CHECK(g_childFailAt == 0 && g_stops == stops + 1 && !g_betweenChildren);
        children = BusChildren(parent);
        CHECK(children && children->Count == 0);
        ExFreePool(children);
        for (i = first; i < g_ndevs; i++)
            CHECK(g_devs[i]->Deleted);
        if (status == STATUS_SUCCESS) {
            CHECK(Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
            continue;
        }
        CHECK(Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_START_DEVICE)) == STATUS_SUCCESS);
        children = BusChildren(parent);
        CHECK(children && children->Count == (ULONG)count);
        if (count > 1 && children && children->Count == (ULONG)count) {
            PDEVICE_RELATIONS restarted;
            PDEVICE_OBJECT reclaimed = children->Objects[0];

            CHECK(Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_STOP_DEVICE)) == STATUS_SUCCESS);
            RemoveChild(children->Objects[1]);
            for (i = 0; i < count; i++)
                if (i != 1)
                    ObDereferenceObject(children->Objects[i]);
            g_childFailAt = 1;
            g_betweenChildren = ProbeUnpublishedChildren;
            CHECK(Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_START_DEVICE)) ==
                  STATUS_INSUFFICIENT_RESOURCES);
            CHECK(!g_betweenChildren && !g_childFailAt && !reclaimed->Deleted);
            restarted = BusChildren(parent);
            CHECK(restarted && restarted->Count == 0);
            ExFreePool(restarted);
            ExFreePool(children);
            CHECK(Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_START_DEVICE)) == STATUS_SUCCESS);
            children = BusChildren(parent);
            CHECK(children && children->Count == (ULONG)count &&
                  children->Objects[0] == reclaimed);
        }
        if (children) {
            for (i = 0; i < (int)children->Count; i++)
                RemoveChild(children->Objects[i]);
            ExFreePool(children);
        }
        CHECK(Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
    }
}

static void MosNtChildren(void)
{
    static const char *const names[] = { "COM24", "COM25", "COM26", "COM27" };
    static const WCHAR reserved[] = L"\\DosDevices\\COM30";
    PDEVICE_OBJECT parent, ports[NPORTS];
    PDEVICE_RELATIONS children, missing;
    CHILD_KEY *keys[NPORTS], *key;
    int i, pass, stops, reads;
    PIRP read;
    NTSTATUS status;

    g_hostedNt = 0;
    StartDriver(0, 1);
    g_nports = NPORTS;
    g_interfaceBase[0] = 7;
    g_serialIndex[0] = 1;
    g_minPortStored = 24;
    memcpy(g_links[MAX_LINKS - 1], reserved, sizeof(reserved));
    for (pass = 0; pass < 2; pass++) {
        for (i = 0; i < NPORTS; i++) {
            memset(&g_port[i], 0, sizeof(g_port[i]));
            g_port[i].Handle.Index = i;
            g_port[i].Caps = UCIF_CAP_LINE;
        }
        reads = g_serialReads;
        g_serialFailures = pass;
        parent = StartAdapter(&g_pdo);
        Check(g_serialReads == reads + 1 + pass, __FILE__, __LINE__,
              "the USB serial string is read once per binding");
        children = BusChildren(parent);
        CHECK(children && children->Count == NPORTS);
        if (!children || children->Count != NPORTS)
            return;
        for (i = 0; i < NPORTS; i++) {
            key = ChildKey(children->Objects[i]);
            CHECK(key && key->Id[16] == '0' && key->Id[17] == '0' + i && !key->Id[18]);
            if (!key)
                return;
            if (!pass) {
                keys[i] = key;
                if (i == 0)
                    WSet(key->Port, "COM29");
                if (i == 1)
                    WSet(key->Port, "COM29");
                if (i == 2)
                    WSet(key->Port, "COM30");
            } else {
                CHECK(key == keys[i]);
            }
            CheckChildCapabilities(children->Objects[i]);
            CHECK(g_drvx.AddDevice(&g_drv, children->Objects[i]) == STATUS_SUCCESS);
            ports[i] = g_devs[g_ndevs - 1];
            CHECK(LinkOf(i ? names[i - 1] : "COM29") < 0);
            if (!pass && !i) {
                g_portWrite = OpenDuringPortWrite;
                CHECK(Send(ports[i], NewIrp(IRP_MJ_PNP, IRP_MN_START_DEVICE)) ==
                      STATUS_IO_DEVICE_ERROR);
                CHECK(!g_portWrite && !g_port[i].Open && LinkOf("COM29") < 0 &&
                      LinkOf("COM24") < 0 && WIs(key->Port, "COM29"));
                g_failSavedLink = 1;
                status = Send(ports[i], NewIrp(IRP_MJ_PNP, IRP_MN_START_DEVICE));
                Check(status == STATUS_INSUFFICIENT_RESOURCES && WIs(key->Port, "COM29") &&
                      LinkOf("COM29") < 0 && LinkOf("COM24") < 0 && !g_failSavedLink,
                      __FILE__, __LINE__, "a link allocation error preserves the saved COM number");
                if (status == STATUS_SUCCESS) {
                    CHECK(Send(ports[i], NewIrp(IRP_MJ_PNP, IRP_MN_STOP_DEVICE)) ==
                          STATUS_SUCCESS);
                    WSet(key->Port, "COM29");
                }
            }
            CHECK(Send(ports[i], NewIrp(IRP_MJ_PNP, IRP_MN_START_DEVICE)) == STATUS_SUCCESS);
            CHECK(WIs(key->Port, i ? names[i - 1] : "COM29"));
            Check(DevOfLink(i ? names[i - 1] : "COM29") == ports[i] &&
                  DevOfLink("COM29") == ports[0], __FILE__, __LINE__,
                  "NT publication honors the live COM link");
            CHECK(Simple(ports[i], IRP_MJ_CREATE) == STATUS_SUCCESS);
            CHECK(g_port[i].Open);
        }
        read = NewIrp(IRP_MJ_READ, 0);
        read->Stack[0].Parameters.Read.Length = 1;
        CHECK(Send(ports[0], read) == STATUS_PENDING);
        g_watchChildStop = 1;
        CHECK(Send(ports[0], NewIrp(IRP_MJ_PNP, IRP_MN_STOP_DEVICE)) == STATUS_SUCCESS);
        g_watchChildStop = 0;
        CHECK(read->Completed == 1);
        CHECK(LinkOf("COM29") < 0 && !g_port[0].Open);
        for (i = 1; i < NPORTS; i++)
            CHECK(DevOfLink(names[i - 1]) == ports[i] && g_port[i].Open);
        CHECK(Send(ports[0], NewIrp(IRP_MJ_PNP, IRP_MN_START_DEVICE)) == STATUS_SUCCESS);
        CHECK(DevOfLink("COM29") == ports[0]);
        read = NewIrp(IRP_MJ_READ, 0);
        read->Stack[0].Parameters.Read.Length = 1;
        CHECK(Send(ports[0], read) == STATUS_NO_SUCH_DEVICE);
        CHECK(!g_port[0].Open);
        CHECK(Simple(ports[0], IRP_MJ_CLOSE) == STATUS_SUCCESS);
        CHECK(DevOfLink("COM29") == ports[0]);
        CHECK(Send(ports[0], NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_STOP_DEVICE)) == STATUS_SUCCESS);
        status = Simple(ports[0], IRP_MJ_CREATE);
        CHECK(status == STATUS_NO_SUCH_DEVICE);
        if (status == STATUS_SUCCESS)
            CHECK(Simple(ports[0], IRP_MJ_CLOSE) == STATUS_SUCCESS);
        CHECK(Simple(ports[1], IRP_MJ_CLOSE) == STATUS_SUCCESS);
        CHECK(Simple(ports[1], IRP_MJ_CREATE) == STATUS_SUCCESS);
        CHECK(Send(ports[0], NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_REMOVE_DEVICE)) == STATUS_SUCCESS);
        CHECK(Send(ports[0], NewIrp(IRP_MJ_PNP, IRP_MN_CANCEL_STOP_DEVICE)) == STATUS_SUCCESS);
        status = Simple(ports[0], IRP_MJ_CREATE);
        CHECK(status == STATUS_NO_SUCH_DEVICE);
        if (status == STATUS_SUCCESS)
            CHECK(Simple(ports[0], IRP_MJ_CLOSE) == STATUS_SUCCESS);
        CHECK(Send(ports[0], NewIrp(IRP_MJ_PNP, IRP_MN_CANCEL_REMOVE_DEVICE)) == STATUS_SUCCESS);
        g_retryChild = ports[0];
        g_port[0].BusyLeft = 1;
        g_delayHook = StopDuringCreate;
        status = Simple(ports[0], IRP_MJ_CREATE);
        Check(status == STATUS_NO_SUCH_DEVICE && !g_port[0].Open, __FILE__, __LINE__,
              "old CREATE retry cannot open the restarted child");
        CHECK(g_delayHook == NULL && DevOfLink("COM29") == ports[0]);
        if (status == STATUS_SUCCESS)
            CHECK(Simple(ports[0], IRP_MJ_CLOSE) == STATUS_SUCCESS);
        CHECK(Simple(ports[0], IRP_MJ_CREATE) == STATUS_SUCCESS);
        CHECK(Simple(ports[0], IRP_MJ_CLOSE) == STATUS_SUCCESS);
        if (!pass) {
            int passed = g_passedDown;

            Check(Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_STOP_DEVICE)) == STATUS_DEVICE_BUSY,
                  __FILE__, __LINE__, "native NT vetoes parent query-stop with a started child");
            CHECK(g_passedDown == passed);
            CHECK(Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_CANCEL_STOP_DEVICE)) == STATUS_SUCCESS);
            CHECK(DevOfLink("COM29") == ports[0]);
            for (i = 1; i < NPORTS; i++)
                CHECK(DevOfLink(names[i - 1]) == ports[i] && g_port[i].Open);
            for (i = 1; i < NPORTS; i++)
                CHECK(Simple(ports[i], IRP_MJ_CLOSE) == STATUS_SUCCESS);
            CHECK(Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_STOP_DEVICE)) == STATUS_DEVICE_BUSY);
            for (i = 0; i < NPORTS; i++)
                CHECK(Send(ports[i], NewIrp(IRP_MJ_PNP, IRP_MN_STOP_DEVICE)) == STATUS_SUCCESS);
            CHECK(Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_STOP_DEVICE)) == STATUS_SUCCESS);
        }
        stops = g_stops;
        CHECK(Send(parent, NewIrp(IRP_MJ_PNP, (UCHAR)(pass ? IRP_MN_SURPRISE_REMOVAL :
                                           IRP_MN_STOP_DEVICE))) == STATUS_SUCCESS);
        CHECK(g_stops == stops + 1);
        missing = BusChildren(parent);
        CHECK(missing && missing->Count == 0);
        ExFreePool(missing);
        if (!pass) {
            PDEVICE_RELATIONS restarted;

            for (i = 0; i < NPORTS; i++)
                g_port[i].Gone = 0;
            CHECK(Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_START_DEVICE)) == STATUS_SUCCESS);
            restarted = BusChildren(parent);
            CHECK(restarted && restarted->Count == NPORTS);
            if (!restarted || restarted->Count != NPORTS)
                return;
            for (i = 0; i < NPORTS; i++) {
                CHECK(restarted->Objects[i] == children->Objects[i]);
                CHECK(LinkOf(i ? names[i - 1] : "COM29") < 0);
                CHECK(!g_port[i].Open);
            }
            ExFreePool(restarted);
            CHECK(Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_STOP_DEVICE)) == STATUS_SUCCESS);
            stops++;
        }
        CHECK(Send(parent, NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
        CHECK(g_stops == stops + 1);
        for (i = 0; i < NPORTS; i++) {
            CHECK(LinkOf(i ? names[i - 1] : "COM29") < 0 && !g_port[i].Open);
            if (pass && i)
                CHECK(Simple(ports[i], IRP_MJ_CLOSE) == STATUS_SUCCESS);
            CHECK(Send(ports[i], NewIrp(IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE)) == STATUS_SUCCESS);
            CHECK(ports[i]->Deleted && children->Objects[i]->Deleted);
        }
        ExFreePool(children);
        g_locationPort[0]++;
    }
    g_links[MAX_LINKS - 1][0] = 0;
    g_serialIndex[0] = 0;
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcusrwtBody)
{
    PDEVICE_OBJECT d0, d1;

    g_port[0].Handle.Index = 0;
    g_port[1].Handle.Index = 1;
    TestSides();
    TestStart();
    d0 = DevOfLink("COM6");
    d1 = DevOfLink("COM7");
    CHECK(d0 != NULL && d1 != NULL);
    if (d0 != NULL && d1 != NULL) {
        TestOpenAndSettings(d0);
        TestLines(d0);
        TestReads(d0);
        TestWrites(d0);
        TestCts(d0);
        TestCancel(d0);
        TestMisc(d0);
        TestSerialControls(d0);
        TestXoffCounter(d0);
        TestXoffReceive(d0);
        TestInsert(d0, d1);
        TestCleanupAdmission(d0);
        TestRemoval(d0, d1);
    }
    MosPortPublication();
    MosNtChildren();
    MosNtChildAllocation();
    MosNtLocation();
    g_interfaceBase[0] = 0;
    TestUnreadableSerial(1);
    TestSessionIdentity(1);
    TestPlaceIdentity(1);
    TestSessionPortClaims();
    TestSessionPeerReads();
    CHECK(g_violations == 0);
    CHECK(g_badwaits == 0);
    CHECK(g_locks == 0);
    printf("rdcusrwt: %d checks, %d failures\n", g_checks, g_fail);
    return g_fail != 0;
}
