/* rdcupdwt.c - host test of the game pad driver's front end, rdcupdmd.c and
 * rdcupdub.c (record 0018, sections 8 and 10), on a small kernel and
 * a USB stack of its own (padwdm). One thread: a transfer sent is pending
 * until the test, a cancel or an abort ends it. A spin lock taken twice, a
 * cancel or a completion made with the lock held, and a wait nothing can end
 * are failures.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include "rdcupdmd.h"
#include "rdcuplat.h"

NTSTATUS DriverEntry(PDRIVER_OBJECT driver, PUNICODE_STRING registryPath);

static int Checks, Failures, Locks;
#define CHECK(c) do { Checks++; if (!(c)) { Failures++; printf("FAIL rdcupdwt.c:%d: %s\n", __LINE__, #c); } } while (0)

static KIRQL Irql;
static PUNICODE_STRING RegPath;     /* the registry path DriverEntry is given; NULL for none */
static PIRP Pend;                   /* what the USB stack holds, oldest first */
static PIRP Held;                   /* cancels kept back */
static int HoldCancels;
static int Selects, Unselects, Aborts, PowerSent, PowerBusy, AllocLeft = -1;
static int PoolLive;
static ULONG FirstPoolSize;
static PIRP Finished;
static DRIVER_OBJECT Driver;
static struct { NTSTATUS (*AddDevice)(PDRIVER_OBJECT, PDEVICE_OBJECT); } Ext;
static DEVICE_OBJECT Lower, Pdo, Fdo;
static HID_DEVICE_EXTENSION HidExt;
static XP_DEV Dev;
static void (*OnSend)(PIRP);

static struct {
    char Tag[64];
    ULONG A, B, C, ByteCount;
    UCHAR Bytes[XP_PKT_LEN];
    int IsByteTrace;
} InputTrace[8];
static unsigned InputTraceCount;
static int CaptureInputTrace;

static void Fatal(const char *s)
{
    printf("FAIL rdcupdwt.c:0: %s\n", s);
    exit(1);
}

static unsigned RecordInputTrace(const char *tag)
{
    unsigned i = InputTraceCount++;
    if (i >= sizeof(InputTrace) / sizeof(InputTrace[0]))
        Fatal("too many traces in one input completion");
    if (strlen(tag) >= sizeof(InputTrace[i].Tag))
        Fatal("input trace tag too long");
    strcpy(InputTrace[i].Tag, tag);
    return i;
}

void XpTrace(const char *tag, ULONG a, ULONG b, ULONG c)
{
    if (CaptureInputTrace) {
        unsigned i = RecordInputTrace(tag);
        InputTrace[i].A = a;
        InputTrace[i].B = b;
        InputTrace[i].C = c;
    }
}

void XpTraceBytes(const char *tag, const UCHAR *p, ULONG n)
{
    if (CaptureInputTrace) {
        unsigned i = RecordInputTrace(tag);
        if (n > sizeof(InputTrace[i].Bytes))
            Fatal("input trace byte dump too long");
        InputTrace[i].IsByteTrace = 1;
        InputTrace[i].ByteCount = n;
        if (n)
            memcpy(InputTrace[i].Bytes, p, n);
    }
}

/* ---- the kernel ---- */

void KeInitializeSpinLock(KSPIN_LOCK *l) { l->Held = 0; }
void KeAcquireSpinLock(KSPIN_LOCK *l, KIRQL *irql)
{
    if (l->Held) Fatal("a spin lock taken twice");
    l->Held = 1; Locks++; *irql = Irql; Irql = DISPATCH_LEVEL;
}
void KeReleaseSpinLock(KSPIN_LOCK *l, KIRQL irql)
{
    if (!l->Held) Fatal("a spin lock released and not held");
    l->Held = 0; Locks--; Irql = irql;
}
KIRQL KeGetCurrentIrql(void) { return Irql; }
void KeInitializeEvent(PKEVENT e, int type, BOOLEAN state) { (void)type; e->Signalled = state; }
LONG KeSetEvent(PKEVENT e, LONG inc, BOOLEAN wait) { (void)inc; (void)wait; e->Signalled = 1; return 0; }
void KeClearEvent(PKEVENT e) { e->Signalled = 0; }
LONG InterlockedIncrement(LONG *v) { return ++*v; }
LONG InterlockedDecrement(LONG *v) { return --*v; }
PLIST_ENTRY RemoveHeadList(PLIST_ENTRY h) { PLIST_ENTRY e = h->Flink; RemoveEntryList(e); return e; }
PVOID ExAllocatePoolWithTag(int type, ULONG n, ULONG tag)
{
    PVOID p;
    (void)type; (void)tag;
    if (!FirstPoolSize) FirstPoolSize = n;
    if (AllocLeft == 0) return NULL;
    if (AllocLeft > 0) AllocLeft--;
    p = malloc(n);
    if (p) PoolLive++;
    return p;
}
void ExFreePool(PVOID p)
{
    if (!p || PoolLive <= 0) Fatal("free without a pool allocation");
    PoolLive--;
    free(p);
}
void IoInitializeIrp(PIRP irp, USHORT size, CCHAR stack)
{
    (void)size;
    memset(irp, 0, sizeof(*irp));
    irp->Cur = irp->Count = stack;
}
PIRP IoAllocateIrp(CCHAR stack, BOOLEAN quota)
{
    PIRP irp = malloc(sizeof(IRP));
    (void)quota;
    IoInitializeIrp(irp, sizeof(IRP), stack);
    return irp;
}
void IoFreeIrp(PIRP irp) { free(irp); }
BOOLEAN IoIsWdmVersionAvailable(UCHAR major, UCHAR minor) { (void)major; (void)minor; return TRUE; }
NTSTATUS IoOpenDeviceRegistryKey(PDEVICE_OBJECT d, ULONG w, ULONG a, HANDLE *k) { (void)d; (void)w; (void)a; (void)k; return STATUS_NOT_SUPPORTED; }
NTSTATUS ZwQueryValueKey(HANDLE k, PUNICODE_STRING n, int c, PVOID v, ULONG l, ULONG *g) { (void)k; (void)n; (void)c; (void)v; (void)l; (void)g; return STATUS_NOT_SUPPORTED; }
NTSTATUS ZwClose(HANDLE h) { (void)h; return STATUS_SUCCESS; }
void RtlInitUnicodeString(PUNICODE_STRING s, PCWSTR p) { s->Buffer = p; s->Length = s->MaximumLength = 0; }
void PoStartNextPowerIrp(PIRP irp) { (void)irp; }
void IoReleaseCancelSpinLock(KIRQL irql) { (void)irql; }
PDRIVER_CANCEL IoSetCancelRoutine(PIRP irp, PDRIVER_CANCEL r) { PDRIVER_CANCEL o = irp->CancelRoutine; irp->CancelRoutine = r; return o; }
NTSTATUS HidRegisterMinidriver(PHID_MINIDRIVER_REGISTRATION r) { (void)r; return STATUS_SUCCESS; }

/* A dispatch routine's IRP finished above us. */
void IoCompleteRequest(PIRP irp, CCHAR boost)
{
    (void)boost;
    if (Locks) Fatal("a request completed with the lock held");
    irp->Completed++;
    Finished = irp;
}

/* Completes an IRP the lower driver has: our completion routine, if any. */
static void Done(PIRP irp, NTSTATUS status)
{
    IO_STACK_LOCATION *s = &irp->Stack[irp->Cur];
    KIRQL old = Irql;
    irp->IoStatus.Status = status;
    irp->Below = 0;
    irp->Cur++;
    irp->PendingReturned = s->Pending;
    Irql = DISPATCH_LEVEL;
    if (s->Routine && s->Routine(NULL, irp, s->Context) == STATUS_MORE_PROCESSING_REQUIRED) { Irql = old; return; }
    irp->Completed++;
    Irql = old;
}

static void Unlink(PIRP *list, PIRP irp)
{
    while (*list && *list != irp) list = &(*list)->Next;
    if (*list) *list = irp->Next;
}

static void EndUsb(PIRP irp, NTSTATUS status, const UCHAR *data, ULONG n)
{
    URB *u;
    if (!irp) Fatal("no transfer to end");
    u = irp->Stack[irp->Cur].Parameters.Others.Argument1;
    Unlink(&Pend, irp);
    Unlink(&Held, irp);
    u->UrbHeader.Status = NT_SUCCESS(status) ? 0 : (LONG)0xC0010000L;
    if (u->UrbHeader.Function == URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER) {
        struct _URB_BULK_OR_INTERRUPT_TRANSFER *t = (struct _URB_BULK_OR_INTERRUPT_TRANSFER *)u;
        if (data) memcpy(t->TransferBuffer, data, n);
        if (t->TransferFlags & USBD_TRANSFER_DIRECTION_IN) t->TransferBufferLength = n;
    }
    Done(irp, status);
}

BOOLEAN IoCancelIrp(PIRP irp)
{
    PIRP p;
    if (Locks) Fatal("a cancel with a lock held");
    irp->Cancel = TRUE;
    for (p = Pend; p && p != irp; p = p->Next) ;
    if (!p) return FALSE;
    if (HoldCancels) { Unlink(&Pend, irp); irp->Next = Held; Held = irp; return TRUE; }
    EndUsb(irp, STATUS_CANCELLED, NULL, 0);
    return TRUE;
}

static void LetCancels(void)
{
    HoldCancels = 0;
    while (Held) EndUsb(Held, STATUS_CANCELLED, NULL, 0);
}

NTSTATUS KeWaitForSingleObject(PVOID e, int reason, int mode, BOOLEAN alertable, LARGE_INTEGER *timeout)
{
    (void)reason; (void)mode; (void)alertable;
    if (Locks) Fatal("a wait with a lock held");
    if (Irql != PASSIVE_LEVEL) Fatal("a wait above PASSIVE_LEVEL");
    if (!((PKEVENT)e)->Signalled) LetCancels();
    if (((PKEVENT)e)->Signalled) return STATUS_SUCCESS;
    if (timeout) return STATUS_TIMEOUT;
    Fatal("a wait nothing ends");
    return STATUS_SUCCESS;
}

/* A wired 360-protocol pad: one interface, an IN and an OUT endpoint. */
static const UCHAR Cfg[] = {
    9, 2, 32, 0, 1, 1, 0, 0x80, 50,
    9, 4, 0, 0, 2, 0xFF, 0x5D, 1, 0,
    7, 5, 0x81, 3, 32, 0, 4,
    7, 5, 0x01, 3, 32, 0, 8
};
static UCHAR CfgReply[65535];
static ULONG CfgSize, CfgRequest[2];
static int CfgReads, CfgShortRead, CfgFailedRead, CfgChange;

static void SetConfigSize(ULONG total)
{
    ULONG pos = 9, left = total - sizeof(Cfg);
    memcpy(CfgReply, Cfg, pos);
    CfgReply[2] = (UCHAR)total;
    CfgReply[3] = (UCHAR)(total >> 8);
    /* Put the interface and endpoints at the end of the descriptor. */
    while (left) {
        ULONG n = left > 255 ? 255 : left;
        if (left - n == 1) n--;
        memset(CfgReply + pos, 0, n);
        CfgReply[pos] = (UCHAR)n;
        CfgReply[pos + 1] = 0x24;      /* class-specific descriptor */
        pos += n;
        left -= n;
    }
    memcpy(CfgReply + pos, Cfg + 9, sizeof(Cfg) - 9);
    CfgSize = total;
}

NTSTATUS IoCallDriver(PDEVICE_OBJECT d, PIRP irp)
{
    IO_STACK_LOCATION *s;
    URB *u;
    (void)d;
    if (Locks) Fatal("a driver called with a lock held");
    s = &irp->Stack[--irp->Cur];
    irp->Below = 1;
    if (s->MajorFunction != IRP_MJ_INTERNAL_DEVICE_CONTROL) {
        Done(irp, STATUS_SUCCESS);
        return STATUS_SUCCESS;
    }
    u = s->Parameters.Others.Argument1;
    u->UrbHeader.Status = 0;
    switch (u->UrbHeader.Function) {
    case URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE: {
        struct _URB_CONTROL_DESCRIPTOR_REQUEST *r = (struct _URB_CONTROL_DESCRIPTOR_REQUEST *)u;
        if (r->DescriptorType == USB_DEVICE_DESCRIPTOR_TYPE) {
            USB_DEVICE_DESCRIPTOR *dd = r->TransferBuffer;
            memset(dd, 0, sizeof(*dd));
            dd->idVendor = 0x2DC8;
            dd->idProduct = 0x3106;
            CfgReads = 0;
        } else {
            ULONG n = r->TransferBufferLength;
            if (CfgReads >= 2) Fatal("more than two configuration reads");
            CfgRequest[CfgReads++] = n;
            if (CfgReads == CfgFailedRead) {
                Done(irp, STATUS_NOT_SUPPORTED);
                return STATUS_NOT_SUPPORTED;
            }
            if (n > CfgSize) n = CfgSize;
            if (CfgReads == CfgShortRead && n) n--;
            memcpy(r->TransferBuffer, CfgReply, n);
            r->TransferBufferLength = n;
            if (CfgReads == 2 && CfgChange >= 0 && (ULONG)CfgChange < n)
                ((PUCHAR)r->TransferBuffer)[CfgChange] ^= 1;
        }
        break;
    }
    case URB_FUNCTION_SELECT_CONFIGURATION: {
        struct _URB_SELECT_CONFIGURATION *c = (struct _URB_SELECT_CONFIGURATION *)u;
        if (c->ConfigurationDescriptor) {
            Selects++;
            c->ConfigurationHandle = (PVOID)3;
            c->Interface.Pipes[0].EndpointAddress = 0x81;
            c->Interface.Pipes[0].PipeHandle = (PVOID)1;
            c->Interface.Pipes[1].EndpointAddress = 0x01;
            c->Interface.Pipes[1].PipeHandle = (PVOID)2;
        } else {
            Unselects++;
        }
        break;
    }
    case URB_FUNCTION_ABORT_PIPE: {
        struct _URB_PIPE_REQUEST *a = (struct _URB_PIPE_REQUEST *)u;
        PIRP p = Pend;
        Aborts++;
        while (p) {
            struct _URB_BULK_OR_INTERRUPT_TRANSFER *t = p->Stack[p->Cur].Parameters.Others.Argument1;
            PIRP n = p->Next;
            if (t->Hdr.Function == URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER && t->PipeHandle == a->PipeHandle) {
                EndUsb(p, STATUS_CANCELLED, NULL, 0);
                n = Pend;
            }
            p = n;
        }
        break;
    }
    default: {          /* pending until the test ends it */
        PIRP *l = &Pend;
        irp->Next = NULL;
        while (*l) l = &(*l)->Next;
        *l = irp;
        if (OnSend) OnSend(irp);
        return STATUS_PENDING;
    }
    }
    Done(irp, STATUS_SUCCESS);
    return STATUS_SUCCESS;
}

static int InFlight(void)
{
    int n = 0;
    PIRP p;
    for (p = Pend; p; p = p->Next) n++;
    for (p = Held; p; p = p->Next) n++;
    return n;
}

NTSTATUS PoCallDriver(PDEVICE_OBJECT d, PIRP irp)
{
    (void)d;
    if (Locks) Fatal("a power call with a lock held");
    PowerSent++;
    PowerBusy += InFlight();
    irp->Cur--;
    Done(irp, STATUS_SUCCESS);
    return STATUS_SUCCESS;
}

/* ---- the test ---- */

static int InCount(void)
{
    int n = 0;
    PIRP p;
    for (p = Pend; p; p = p->Next) {
        struct _URB_BULK_OR_INTERRUPT_TRANSFER *t = p->Stack[p->Cur].Parameters.Others.Argument1;
        if (t->Hdr.Function == URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER && (t->TransferFlags & USBD_TRANSFER_DIRECTION_IN)) n++;
    }
    return n;
}

static PIRP FirstIn(void)
{
    PIRP p;
    for (p = Pend; p; p = p->Next) {
        struct _URB_BULK_OR_INTERRUPT_TRANSFER *t = p->Stack[p->Cur].Parameters.Others.Argument1;
        if (t->Hdr.Function == URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER && (t->TransferFlags & USBD_TRANSFER_DIRECTION_IN)) return p;
    }
    return NULL;
}

static void Make(PIRP irp, UCHAR major, UCHAR minor)
{
    IoInitializeIrp(irp, sizeof(IRP), 2);
    irp->Cur = 1;
    irp->Stack[1].MajorFunction = major;
    irp->Stack[1].MinorFunction = minor;
}

static NTSTATUS Pnp(UCHAR minor)
{
    IRP irp;
    Make(&irp, IRP_MJ_PNP, minor);
    irp.IoStatus.Status = STATUS_SUCCESS;
    return Driver.MajorFunction[IRP_MJ_PNP](&Fdo, &irp);
}

static NTSTATUS Power(PIRP irp, int state)
{
    Make(irp, IRP_MJ_POWER, IRP_MN_SET_POWER);
    irp->Stack[1].Parameters.Power.Type = DevicePowerState;
    irp->Stack[1].Parameters.Power.State.DeviceState = state;
    return Driver.MajorFunction[IRP_MJ_POWER](&Fdo, irp);
}

static NTSTATUS Ioctl(PIRP irp, ULONG code, PVOID buf, ULONG n)
{
    Make(irp, IRP_MJ_INTERNAL_DEVICE_CONTROL, 0);
    irp->Stack[1].Parameters.DeviceIoControl.IoControlCode = code;
    irp->Stack[1].Parameters.DeviceIoControl.OutputBufferLength = n;
    irp->UserBuffer = buf;
    return Driver.MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL](&Fdo, irp);
}

static void Add(void)
{
    Pend = Held = NULL;
    HoldCancels = Selects = Unselects = Aborts = PowerSent = PowerBusy = 0;
    Irql = PASSIVE_LEVEL;
    if (PoolLive) Fatal("pool allocations left from a previous start");
    AllocLeft = -1;
    FirstPoolSize = 0;
    CfgShortRead = CfgFailedRead = 0;
    CfgChange = -1;
    SetConfigSize(sizeof(Cfg));
    OnSend = NULL;
    memset(&Driver, 0, sizeof(Driver));
    Driver.DriverExtension = (void *)&Ext;
    DriverEntry(&Driver, RegPath);
    Lower.StackSize = 1;
    HidExt.NextDeviceObject = &Lower;
    HidExt.PhysicalDeviceObject = &Pdo;
    HidExt.MiniDeviceExtension = &Dev;
    Fdo.DeviceExtension = &HidExt;
    Driver.DriverExtension->AddDevice(&Driver, &Fdo);
}

static void Begin(void)
{
    Add();
    CHECK(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS);
    CHECK(InCount() == 2 && Selects == 1);
}

static void End(void)
{
    CHECK(Pnp(IRP_MN_REMOVE_DEVICE) == STATUS_SUCCESS);
    CHECK(InFlight() == 0 && Dev.Outstanding == 0);
    CHECK(PoolLive == 0);
    Driver.DriverUnload(&Driver);
}

static const UCHAR Press[20] = { 0, 20, 0, 0x10 };

static void CheckInputTrace(const UCHAR *packet, ULONG length)
{
    memset(InputTrace, 0, sizeof(InputTrace));
    InputTraceCount = 0;
    CaptureInputTrace = 1;
    EndUsb(FirstIn(), STATUS_SUCCESS, packet, length);
    CaptureInputTrace = 0;
    CHECK(InputTraceCount == 1);
    CHECK(!strcmp(InputTrace[0].Tag, "in-len"));
    CHECK(InputTrace[0].A == length);
    CHECK(InputTrace[0].B == 0 && InputTrace[0].C == 0);
    CHECK(!InputTrace[0].IsByteTrace && InputTrace[0].ByteCount == 0);
}

static void TestInputTrace(void)
{
    UCHAR packet[4 + sizeof(Press)] = { 0, 1 };
    Begin();
    Dev.Family = XP_FAM_X360W;
    memcpy(packet + 4, Press, sizeof(Press));
    /* The receiver drops a pad-shaped packet until the slot has a pad. */
    CHECK(!Dev.Chan[0].Pad.Present);
    CheckInputTrace(packet, sizeof(packet));
    CHECK(Dev.Chan[0].Pad.Buttons == 0);
    Dev.Chan[0].Pad.Present = 1;
    CheckInputTrace(packet, sizeof(packet));
    CHECK(Dev.Chan[0].Pad.Buttons == XP_B_A);
    End();
}

/* C1: nothing of the driver's is in the USB stack when the IRP goes down. */
static void TestPowerPassive(void)
{
    IRP irp, read;
    UCHAR buf[16];
    Begin();
    CHECK(InFlight() >= 3);                 /* IN twice, the start request, the LED */
    HoldCancels = 1;                        /* ended by the wait */
    CHECK(Power(&irp, PowerDeviceD3) == STATUS_SUCCESS);
    CHECK(PowerSent == 1 && PowerBusy == 0 && InFlight() == 0 && irp.Completed == 1);
    CHECK(Power(&irp, PowerDeviceD3) == STATUS_SUCCESS && PowerSent == 2);
    CHECK(Power(&irp, PowerDeviceD0) == STATUS_SUCCESS);
    CHECK(InCount() == 2);
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, buf, 16) == STATUS_SUCCESS);  /* the state at rest */
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, buf, 16) == STATUS_PENDING);
    EndUsb(FirstIn(), STATUS_SUCCESS, Press, 20);
    CHECK(read.Completed == 1 && InCount() == 2);
    End();
}

/* Above PASSIVE_LEVEL the IRP is held until the last transfer ends. */
static void TestPowerDispatch(void)
{
    IRP irp;
    Begin();
    HoldCancels = 1;
    Irql = DISPATCH_LEVEL;
    CHECK(Power(&irp, PowerDeviceD3) == STATUS_PENDING);
    CHECK(PowerSent == 0 && irp.Completed == 0 && irp.Stack[1].Pending);
    while (Held && Held->Next) EndUsb(Held, STATUS_CANCELLED, NULL, 0);
    CHECK(PowerSent == 0);
    LetCancels();
    CHECK(PowerSent == 1 && PowerBusy == 0 && irp.Completed == 1);
    Irql = PASSIVE_LEVEL;
    End();
    /* Stopped while the IRP is held. */
    Begin();
    HoldCancels = 1;
    Irql = DISPATCH_LEVEL;
    CHECK(Power(&irp, PowerDeviceD3) == STATUS_PENDING);
    Irql = PASSIVE_LEVEL;
    CHECK(Pnp(IRP_MN_STOP_DEVICE) == STATUS_SUCCESS);
    CHECK(PowerSent == 1 && PowerBusy == 0 && irp.Completed == 1);
    End();
}

/* A power-down before the device is started, and one while it is stopped. */
static void TestPowerIdle(void)
{
    IRP irp;
    Add();
    CHECK(Power(&irp, PowerDeviceD3) == STATUS_SUCCESS && PowerSent == 1);
    Irql = DISPATCH_LEVEL;
    CHECK(Power(&irp, PowerDeviceD3) == STATUS_PENDING && PowerSent == 2);
    Irql = PASSIVE_LEVEL;
    Begin();
    CHECK(Pnp(IRP_MN_STOP_DEVICE) == STATUS_SUCCESS && InFlight() == 0 && Unselects == 1);
    CHECK(Power(&irp, PowerDeviceD3) == STATUS_SUCCESS && PowerSent == 1);
    End();
}

/* A power-down lost between a transfer's decision and its sending: the
 * cancel is made again after it is sent. */
static IRP RaceIrp;
static int RaceLeft;
static void Race(PIRP irp)
{
    (void)irp;
    if (RaceLeft && --RaceLeft == 0) {
        OnSend = NULL;
        Dev.PoweredDown = TRUE;     /* its cancel came before the IRP was set up */
    }
}
static void TestLostCancel(void)
{
    Begin();
    RaceLeft = 1;
    OnSend = Race;
    EndUsb(FirstIn(), STATUS_SUCCESS, Press, 20);
    CHECK(InCount() == 1);      /* the one sent was cancelled; the other is not touched */
    CHECK(Power(&RaceIrp, PowerDeviceD3) == STATUS_SUCCESS && PowerBusy == 0);
    End();
}

static void TestConfigSizes(void)
{
    static const ULONG totals[] = { 1024, 1025, 65535 };
    unsigned i;
    for (i = 0; i < sizeof(totals) / sizeof(totals[0]); i++) {
        Add();
        SetConfigSize(totals[i]);
        CHECK(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS);
        CHECK(CfgReads == 2 && CfgRequest[0] == 9 && CfgRequest[1] == totals[i]);
        CHECK(FirstPoolSize == totals[i]);
        CHECK(Selects == 1 && InCount() == 2);
        CHECK(PoolLive == XP_IN_PER_CHAN + 2);  /* only the transfer IRPs */
        End();
    }

    Add();
    memmove(CfgReply + 10, CfgReply + 9, CfgSize - 9);
    CfgReply[0] = 10;
    CfgReply[9] = 0;
    CfgReply[2] = (UCHAR)++CfgSize;
    CHECK(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS);
    CHECK(CfgReads == 2 && CfgRequest[0] == 9 && CfgRequest[1] == CfgSize);
    CHECK(FirstPoolSize == CfgSize);
    CHECK(Selects == 1 && InCount() == 2);
    CHECK(PoolLive == XP_IN_PER_CHAN + 2);
    End();
}

static void CheckConfigFailure(NTSTATUS status, int reads, ULONG allocation)
{
    CHECK(Pnp(IRP_MN_START_DEVICE) == status);
    CHECK(CfgReads == reads && CfgRequest[0] == 9);
    if (reads == 2)
        CHECK(CfgRequest[1] == CfgSize);
    CHECK(FirstPoolSize == allocation);
    CHECK(PoolLive == 0 && Selects == 0 && !Dev.Started);
    End();
}

static void TestConfigFailures(void)
{
    static const struct { unsigned Byte; UCHAR Value; } bad[] = {
        { 0, 8 }, { 0, 33 }, { 1, 4 }, { 2, 8 }
    };
    unsigned i;
    for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        Add();
        CfgReply[bad[i].Byte] = bad[i].Value;
        CheckConfigFailure(STATUS_DEVICE_CONFIGURATION_ERROR, 1, 0);
    }

    /* The header can span the whole reply, leaving no interface to parse. */
    Add();
    CfgReply[0] = 32;
    CheckConfigFailure(STATUS_DEVICE_CONFIGURATION_ERROR, 2, 32);

    Add();
    CfgShortRead = 1;
    CheckConfigFailure(STATUS_DEVICE_CONFIGURATION_ERROR, 1, 0);
    Add();
    CfgFailedRead = 1;
    CheckConfigFailure(STATUS_NOT_SUPPORTED, 1, 0);

    Add();
    SetConfigSize(1025);
    AllocLeft = 0;
    CheckConfigFailure(STATUS_INSUFFICIENT_RESOURCES, 1, 1025);
    Add();
    SetConfigSize(1025);
    AllocLeft = 1;
    CheckConfigFailure(STATUS_INSUFFICIENT_RESOURCES, 2, 1025);
    Add();
    SetConfigSize(1025);
    CfgFailedRead = 2;
    CheckConfigFailure(STATUS_NOT_SUPPORTED, 2, 1025);
    Add();
    SetConfigSize(1025);
    CfgShortRead = 2;
    CheckConfigFailure(STATUS_DEVICE_CONFIGURATION_ERROR, 2, 1025);
    Add();
    SetConfigSize(1025);
    CfgChange = 5;     /* bConfigurationValue */
    CheckConfigFailure(STATUS_DEVICE_CONFIGURATION_ERROR, 2, 1025);
    Add();
    SetConfigSize(1025);
    CfgChange = 2;     /* wTotalLength */
    CheckConfigFailure(STATUS_DEVICE_CONFIGURATION_ERROR, 2, 1025);
}

/* C2: a start that fails after SELECT_CONFIGURATION takes it back. */
static void TestStartUnwind(void)
{
    int n, seen = 0;
    for (n = 3; n < 3 + XP_IN_PER_CHAN + 2; n++) {   /* fail each transfer allocation */
        Add();
        AllocLeft = n;
        if (Pnp(IRP_MN_START_DEVICE) != STATUS_INSUFFICIENT_RESOURCES) break;
        if (Selects) {
            seen++;
            CHECK(Unselects == Selects);
            CHECK(!Dev.ConfigHandle && !Dev.Chan[0].InPipe && !Dev.Chan[0].OutPipe);
        }
        CHECK(InFlight() == 0 && PoolLive == 0);
        AllocLeft = -1;
        CHECK(Pnp(IRP_MN_START_DEVICE) == STATUS_SUCCESS && InCount() == 2);
        End();
    }
    CHECK(seen == 4);
}

/* C3: deactivation stops the polling and gives the reads back. */
static void TestActivate(void)
{
    IRP io, read, irp;
    UCHAR buf[16];
    int before;
    Begin();
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, buf, 16) == STATUS_SUCCESS);
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, buf, 16) == STATUS_PENDING);
    before = InFlight();
    CHECK(Ioctl(&io, IOCTL_HID_DEACTIVATE_DEVICE, NULL, 0) == STATUS_SUCCESS);
    CHECK(InCount() == 0 && InFlight() == before - 2);      /* the OUT and control transfers go on */
    CHECK(read.Completed == 1 && read.IoStatus.Status == STATUS_CANCELLED);
    if (!read.Completed) Fatal("a read still queued");  /* its IRP is used again */
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, buf, 16) == STATUS_DEVICE_NOT_READY);
    CHECK(Power(&irp, PowerDeviceD3) == STATUS_SUCCESS && Power(&irp, PowerDeviceD0) == STATUS_SUCCESS);
    CHECK(InCount() == 0);
    CHECK(Ioctl(&io, IOCTL_HID_ACTIVATE_DEVICE, NULL, 0) == STATUS_SUCCESS);
    CHECK(InCount() == 2);
    CHECK(Ioctl(&io, IOCTL_HID_ACTIVATE_DEVICE, NULL, 0) == STATUS_SUCCESS);
    CHECK(InCount() == 2);
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, buf, 16) == STATUS_PENDING || read.Completed);
    if (!read.Completed) { EndUsb(FirstIn(), STATUS_SUCCESS, Press, 20); CHECK(read.Completed == 1); }
    /* Activated again while the cancels are still under way. */
    HoldCancels = 1;
    CHECK(Ioctl(&io, IOCTL_HID_DEACTIVATE_DEVICE, NULL, 0) == STATUS_SUCCESS);
    CHECK(Ioctl(&io, IOCTL_HID_ACTIVATE_DEVICE, NULL, 0) == STATUS_SUCCESS);
    LetCancels();
    CHECK(InCount() == 2);
    /* A cancel of another's, as an unplug's, still ends the polling. */
    EndUsb(FirstIn(), STATUS_CANCELLED, NULL, 0);
    CHECK(InCount() == 1);
    End();
}

/* Win9x is asked of the platform answer (design record 0021), not of the WDM
 * version, which this kernel always reports as 1.10: a path in VMM's form under
 * VMM's selector gives it, NT's form under NT's selector and no path do not. */
static void TestPlatform(void)
{
    static const WCHAR vmmPath[] = L"System\\CurrentControlSet\\Services\\Class\\HID\\0000";
    static const WCHAR ntPath[] = L"\\REGISTRY\\MACHINE\\SYSTEM\\ControlSet001\\Services\\rdcupad";
    UNICODE_STRING us;

    us.Buffer = vmmPath;
    us.Length = us.MaximumLength = (USHORT)(sizeof(vmmPath) - sizeof(WCHAR));
    RegPath = &us;
    RdcuPlatHostSelector = 0x0028U;
    Begin();
    CHECK(Dev.Options.Win9x == 1);
    End();

    us.Buffer = ntPath;
    us.Length = us.MaximumLength = (USHORT)(sizeof(ntPath) - sizeof(WCHAR));
    RdcuPlatHostSelector = RDCU_PLAT_CS_NT;
    Begin();
    CHECK(Dev.Options.Win9x == 0);
    End();

    RegPath = NULL;
    Begin();
    CHECK(Dev.Options.Win9x == 0);
    End();
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcupdwtBody)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    TestInputTrace();
    TestPowerPassive();
    TestPowerDispatch();
    TestPowerIdle();
    TestLostCancel();
    TestStartUnwind();
    TestConfigSizes();
    TestConfigFailures();
    TestActivate();
    TestPlatform();
    printf("%s: %d checks, %d failures\n", Failures ? "FAIL" : "PASS", Checks, Failures);
    return Failures ? 1 : 0;
}
