/*
 * rdcuhmwt.c - host test of this project's HID minidriver's WDM file,
 * src/basic/hid/rdcuhdmw.c (design record 0036, section 2.4), over a small
 * kernel of the test's own (tests/host/hmwdm), with a WDM host and a HID
 * core's USB half for a minidriver of the test's (RdcuClWh* and
 * RdcuHidPass* here), one thread. It checks, as record 0036, section 3,
 * lists:
 *
 *   - the registration (revision, driver object, registry path, the
 *     device extension, not polled) and the entries; the class's device
 *     taken at AddDevice, its area at MiniDeviceExtension;
 *   - requests before a start and after a stop refused not connected; the
 *     codes not supported refused so at any time;
 *   - the start passed down first and the host made and started after it,
 *     on the device below, with the class table's match; a start the bus
 *     fails, pending or not; a host not made; a host not started, deleted;
 *   - the HID descriptor, the report descriptor and the attributes from the
 *     instance's copies, each room checked;
 *   - a read held and the core asked for one; its report completing it,
 *     cut at its room; a second read held while the core's is asked, the
 *     core's answer busy taken as asked, the next asked from the report's
 *     call while one is held; a read cancelled; a read whose cancel has
 *     begun passed over, the next held taking the report; a read cancelled
 *     before it is held; a report with no read held dropped;
 *   - a written report and a feature read and write given to the core with
 *     their packet's ID, buffer and length, completed from its Done with
 *     the bytes read, each status as section 2.4 maps it; a request refused
 *     by the core, a packet too short, no memory;
 *   - a stop, a surprise removal and a removal: the host stopped and
 *     deleted, the reads held ended not connected, the request passed down
 *     with success, nothing deleted; a call into the core in flight (a
 *     descriptor being copied) waited for by the rundown; a cancel under
 *     way waited for; a start again after a stop;
 *   - power passed down after PoStartNextPowerIrp; the queries succeeding;
 *     no spin lock held over a call into the core or a completion; every
 *     allocation given back.
 *
 * A host test's code: it uses the C library.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wdm.h>
#include <hidclass.h>
#include "rdcuclwh.h"
#define RDCUHID_CONTRACT_ONLY
#include "rdcuhdin.h"
#include "rdcuclut.h"
#include "rdcuplat.h"

void __stdcall RdcuPlatInit(const unsigned short *path, unsigned int bytes)
{
    (void)path;
    (void)bytes;
}

NTSTATUS DriverEntry(PDRIVER_OBJECT Driver, PUNICODE_STRING Path);

/* The minidriver's interface as the file under test declares it (from the kit's hidport.h,
   WDK 7.1 inc/ddk/hidport.h 39-133), in the same order and types */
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

#define IOCTL_HID_GET_DEVICE_DESCRIPTOR     HID_CTL_CODE(0)
#define IOCTL_HID_GET_REPORT_DESCRIPTOR     HID_CTL_CODE(1)
#define IOCTL_HID_READ_REPORT               HID_CTL_CODE(2)
#define IOCTL_HID_WRITE_REPORT              HID_CTL_CODE(3)
#define IOCTL_HID_GET_DEVICE_ATTRIBUTES     HID_CTL_CODE(9)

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
    if (!Ok) {
        Check(0, What, Line);
    }
}
#define MUST(c, what) Must((c) ? 1 : 0, (what), __LINE__)

/* the order of what happened, for the checks of order */
static char Order[512];

static void Note(const char *What)
{
    if (strlen(Order) + strlen(What) + 2 < sizeof(Order)) {
        strcat(Order, What);
        strcat(Order, " ");
    }
}

/* ---- the kernel ---- */

static int LocksHeld;
static int HeldAtCall;          /* a call into the core, or a completion, with a spin lock held */
static int Pool;                /* pool blocks not given back */
static int PoolFailAt;
static void (*WaitHook)(void);  /* another thread's work, run when a wait would block */
static int Waits;               /* waits that found their event not signalled */
static int BlockOk;             /* the next such wait stands for one that blocks until a call below returns */
static int CancelLockReleases;
static int PowerStarts, PowerCalls;

void KeInitializeSpinLock(KSPIN_LOCK *l)
{
    l->Held = 0;
}

void KeAcquireSpinLock(KSPIN_LOCK *l, KIRQL *irql)
{
    MUST(!l->Held, "a spin lock not taken twice");
    l->Held = 1;
    LocksHeld++;
    *irql = 2;
}

void KeReleaseSpinLock(KSPIN_LOCK *l, KIRQL irql)
{
    MUST(l->Held && irql == 2, "a spin lock let go once, at its level");
    l->Held = 0;
    LocksHeld--;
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

static int EarlyWait;
static int SignalWaits;

NTSTATUS KeWaitForSingleObject(PVOID o, int reason, int mode, BOOLEAN alertable, PVOID timeout)
{
    PKEVENT e = (PKEVENT)o;
    void (*hook)(void) = WaitHook;

    (void)reason;
    (void)mode;
    (void)alertable;
    (void)timeout;
    MUST(LocksHeld == 0, "no wait with a spin lock held");
    if (EarlyWait && timeout == NULL) {
        EarlyWait = 0;
        return STATUS_UNSUCCESSFUL;
    }
    if (!e->Signalled) {
        Waits++;
        Note("wait");
        WaitHook = NULL;
        if (hook != NULL) {
            hook();
        }
        if (BlockOk) {
            /* the caller of the call in flight is below on this one stack: the wait is
               recorded as one that would block until it returns */
            BlockOk = 0;
            return STATUS_SUCCESS;
        }
    }
    MUST(e->Signalled, "a wait that nothing else ends");
    SignalWaits++;
    return STATUS_SUCCESS;
}

/* The adapter is replaced by the front-end suite. */
void RdcuClAwWaitSignal(void *object)
{
    while (KeWaitForSingleObject(object, Executive, KernelMode, FALSE, NULL) != STATUS_SUCCESS) {
    }
}

PVOID ExAllocatePoolWithTag(int type, ULONG n, ULONG tag)
{
    (void)type;
    (void)tag;
    if (PoolFailAt != 0 && --PoolFailAt == 0) {
        return NULL;
    }
    Pool++;
    return calloc(1, n);
}

void ExFreePool(PVOID p)
{
    Pool--;
    free(p);
}

PLIST_ENTRY RemoveHeadList(PLIST_ENTRY h)
{
    PLIST_ENTRY e = h->Flink;

    RemoveEntryList(e);
    return e;
}

static DEVICE_OBJECT Fdo;       /* the class's function device */
static DEVICE_OBJECT Lower;     /* the device below it */

NTSTATUS IofCallDriver(PDEVICE_OBJECT d, PIRP irp)
{
    MUST(irp->Cur > 0, "a call with a stack location left");
    irp->Cur--;
    return d->Below(d, irp);
}

void IofCompleteRequest(PIRP irp, int boost)
{
    IO_STACK_LOCATION *sl;

    (void)boost;
    MUST(LocksHeld == 0, "no request completed with a spin lock held");
    if (LocksHeld != 0) {
        HeldAtCall++;
    }
    while (irp->Cur < HMWDM_STACK) {
        sl = &irp->Stack[irp->Cur];
        irp->Cur++;
        if (sl->Routine != NULL) {
            PIO_COMPLETION_ROUTINE r = sl->Routine;
            sl->Routine = NULL;
            if (r(&Fdo, irp, sl->Context) == STATUS_MORE_PROCESSING_REQUIRED) {
                return;
            }
        }
    }
    irp->Completed++;
}

void IoReleaseCancelSpinLock(KIRQL irql)
{
    (void)irql;
    CancelLockReleases++;
}

PDRIVER_CANCEL IoSetCancelRoutine(PIRP irp, PDRIVER_CANCEL routine)
{
    PDRIVER_CANCEL was = irp->CancelRoutine;

    irp->CancelRoutine = routine;
    return was;
}

/* IoCancelIrp as the kernel does it: Cancel set, the routine taken, then called */
static void Cancel(PIRP irp)
{
    PDRIVER_CANCEL r;

    irp->Cancel = TRUE;
    r = IoSetCancelRoutine(irp, NULL);
    if (r != NULL) {
        r(&Fdo, irp);
    }
}

void PoStartNextPowerIrp(PIRP irp)
{
    (void)irp;
    PowerStarts++;
}

NTSTATUS PoCallDriver(PDEVICE_OBJECT d, PIRP irp)
{
    PowerCalls++;
    return IofCallDriver(d, irp);
}

/* ---- the driver below ---- */

static NTSTATUS BelowStart;     /* its answer to the start */
static int BelowPending;        /* the start completed, STATUS_PENDING returned */
static UCHAR BelowMinor[16];
static int NBelow;

static NTSTATUS Below(PDEVICE_OBJECT d, PIRP irp)
{
    IO_STACK_LOCATION *sl = IoGetCurrentIrpStackLocation(irp);

    (void)d;
    if (sl->MajorFunction == IRP_MJ_PNP && NBelow < 16) {
        BelowMinor[NBelow++] = sl->MinorFunction;
    }
    if (sl->MajorFunction == IRP_MJ_PNP && sl->MinorFunction == IRP_MN_START_DEVICE) {
        Note("below-start");
        irp->IoStatus.Status = BelowStart;
        IofCompleteRequest(irp, 0);
        return BelowPending ? STATUS_PENDING : BelowStart;
    }
    if (sl->MajorFunction == IRP_MJ_PNP) {
        Note(sl->MinorFunction == IRP_MN_STOP_DEVICE ? "below-stop" :
             sl->MinorFunction == IRP_MN_REMOVE_DEVICE ? "below-remove" :
             sl->MinorFunction == IRP_MN_SURPRISE_REMOVAL ? "below-surprise" : "below-pnp");
    }
    {
        NTSTATUS s = irp->IoStatus.Status;
        IofCompleteRequest(irp, 0);
        return s;
    }
}

/* ---- the HID class's registration ---- */

static HID_MINIDRIVER_REGISTRATION Reg;
static int Registrations;
static NTSTATUS RegAnswer;

NTSTATUS HidRegisterMinidriver(PHID_MINIDRIVER_REGISTRATION r)
{
    Registrations++;
    Reg = *r;
    return RegAnswer;
}

/* ---- the WDM host, the test's ---- */

struct RdcuClHost {
    int Magic;
    int Started;
};
struct RdcuClInst {
    int Magic;
};
static struct RdcuClInst Inst;
static RDCUCL_STATUS CreateAnswer, StartAnswer;
static int Creates, Starts, Stops, Deletes;
static PDEVICE_OBJECT StartLower;
static const ULONG *StartMask;
static ULONG StartIf;
static int Bound;               /* the instance attached: between a start and a stop */

const RDCUCL_CLASS RdcuHidPassClass = {
    RDCUCL_CONTRACT_VERSION, "hid-pass", NULL, 0, NULL, 0, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL
};

static PVOID ImageGiven;            /* RdcuClAwImage's driver object (record 0031, section 14) */

void RdcuClAwImage(struct _DRIVER_OBJECT *drv)
{
    ImageGiven = drv;
}

RDCUCL_STATUS RdcuClWhCreate(const RDCUCL_CLASS *cls, const ULONG *v, RDCUCL_HOST **host)
{
    RDCUCL_HOST *h;

    Creates++;
    Note("create");
    CHECK(cls == &RdcuHidPassClass && v == NULL, "the host made for the minidriver's table, no settings");
    if (CreateAnswer != RDCUCL_OK) {
        return CreateAnswer;
    }
    h = (RDCUCL_HOST *)calloc(1, sizeof(*h));
    h->Magic = 0x48;
    Pool++;
    *host = h;
    return RDCUCL_OK;
}

static void PassDetach(void);

RDCUCL_STATUS RdcuClWhStart(RDCUCL_HOST *host, struct _DEVICE_OBJECT *lower, const ULONG *mask, ULONG ifn)
{
    Starts++;
    Note("start");
    MUST(host->Magic == 0x48 && !host->Started, "a host made and not started");
    StartLower = lower;
    StartMask = mask;
    StartIf = ifn;
    if (StartAnswer != RDCUCL_OK) {
        return StartAnswer;
    }
    host->Started = 1;
    Inst.Magic = 0x49;
    Bound = 1;
    return RDCUCL_OK;
}

void RdcuClWhStop(RDCUCL_HOST *host)
{
    Stops++;
    Note("stop");
    MUST(host->Magic == 0x48, "a stop of a host");
    if (host->Started) {
        PassDetach();
    }
    host->Started = 0;
    Bound = 0;
    Inst.Magic = 0;
}

void RdcuClWhDelete(RDCUCL_HOST *host)
{
    Deletes++;
    Note("delete");
    MUST(host->Magic == 0x48 && !host->Started, "a host deleted once stopped");
    host->Magic = 0;
    free(host);
    Pool--;
}

RDCUCL_INST *RdcuClWhInst(const RDCUCL_HOST *host)
{
    return host->Started ? &Inst : NULL;
}

RDCUCL_DEV *RdcuClWhDev(const RDCUCL_HOST *host)
{
    (void)host;
    return NULL;
}

BOOLEAN RdcuClLogLine(const char *text)
{
    (void)text;
    return TRUE;
}

/* ---- the core's USB half for a minidriver, the test's ---- */

static UCHAR HidDesc[12] = { 9, 0x21, 0x11, 0x01, 0, 1, 0x22, 20, 0, 0, 0, 0 };
static ULONG HidLen = 9;
static UCHAR RepDesc[20] = { 0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 0xC0 };
static void (*DescsHook)(void);     /* run inside RdcuHidPassDescs's caller's use: after it returns */
static int DescsInUse;              /* the descriptors handed out, not yet seen given back */
static int Asked;
static RDCUHID_PASS_DONE AskedDone;
static void *AskedCtx;
static int ReadCalls;
static RDCUCL_STATUS ReadAnswer;
static const UCHAR *Left;           /* a report left: given inside RdcuHidPassRead */
static ULONG LeftLen;
static RDCUHID_PASS_REQ *Queued[8];
static int NQueued;
static RDCUCL_STATUS RequestAnswer;

static void Inside(void)
{
    MUST(LocksHeld == 0, "no call into the core with a spin lock held");
    if (LocksHeld != 0) {
        HeldAtCall++;
    }
    MUST(Bound && Inst.Magic == 0x49, "a call into a bound instance");
}

void RdcuHidPassDescs(RDCUCL_INST *i, RDCUHID_PASS_DESCS *Out)
{
    MUST(i == &Inst, "the descriptors of the instance");
    Inside();
    Out->Hid = HidDesc;
    Out->HidLen = HidLen;
    Out->Report = RepDesc;
    Out->ReportLen = sizeof(RepDesc);
    Out->Vendor = 0x1234;
    Out->Product = 0x5678;
    Out->Version = 0x0321;
    Out->Pad = 0;
    DescsInUse = 1;
    if (DescsHook != NULL) {
        void (*h)(void) = DescsHook;
        DescsHook = NULL;
        h();
    }
}

static void Give(const UCHAR *Data, ULONG Len)
{
    RDCUHID_PASS_DONE d = AskedDone;
    void *c = AskedCtx;

    MUST(Asked, "a report given to a read asked");
    if (!Asked) {
        return;
    }
    Asked = 0;
    AskedDone = NULL;
    MUST(LocksHeld == 0, "no report given with a spin lock held");
    d(c, Data, Len);
}

RDCUCL_STATUS RdcuHidPassRead(RDCUCL_INST *i, RDCUHID_PASS_DONE Done, void *Ctx)
{
    MUST(i == &Inst, "a read of the instance");
    Inside();
    ReadCalls++;
    if (ReadAnswer != RDCUCL_OK) {
        return ReadAnswer;
    }
    if (Asked) {
        return RDCUCL_E_BUSY;
    }
    Asked = 1;
    AskedDone = Done;
    AskedCtx = Ctx;
    if (Left != NULL) {
        const UCHAR *l = Left;
        Left = NULL;
        Give(l, LeftLen);
    }
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuHidPassRequest(RDCUCL_INST *i, RDCUHID_PASS_REQ *Req)
{
    MUST(i == &Inst, "a request of the instance");
    Inside();
    MUST(Req->Done != NULL, "a request with its Done");
    if (RequestAnswer != RDCUCL_OK) {
        return RequestAnswer;
    }
    if (NQueued < 8) {
        Queued[NQueued++] = Req;
    }
    return RDCUCL_OK;
}

/* the core's Work: the queued requests done, the first with Status and Got */
static void RunRequests(RDCUCL_STATUS Status, ULONG Got)
{
    int i, n = NQueued;

    NQueued = 0;
    for (i = 0; i < n; i++) {
        Queued[i]->Status = Status;
        Queued[i]->Got = Got;
        Queued[i]->Done(Queued[i]);
    }
}

/* the core's detach: the queued requests done cancelled, the read forgotten */
static void PassDetach(void)
{
    Asked = 0;
    AskedDone = NULL;
    Left = NULL;
    RunRequests(RDCUCL_E_CANCELLED, 0);
}

/* ---- the driver under test ---- */

static DRIVER_OBJECT Drv;
static DRIVER_EXTENSION DrvExt;
static UNICODE_STRING Path;
static struct {
    HID_DEVICE_EXTENSION Hid;
    ULONG Mini[64];
} FdoExt;

static void Init(PIRP Irp, UCHAR Major, UCHAR Minor)
{
    memset(Irp, 0, sizeof(*Irp));
    Irp->Cur = HMWDM_STACK - 1;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Irp->Stack[Irp->Cur].MajorFunction = Major;
    Irp->Stack[Irp->Cur].MinorFunction = Minor;
    InitializeListHead(&Irp->Tail.Overlay.ListEntry);
}

static NTSTATUS Pnp(UCHAR Minor, PIRP Irp)
{
    Init(Irp, IRP_MJ_PNP, Minor);
    return Drv.MajorFunction[IRP_MJ_PNP](&Fdo, Irp);
}

static NTSTATUS Ioctl(PIRP Irp, ULONG Code, PVOID Buf, ULONG In, ULONG Out)
{
    Init(Irp, IRP_MJ_INTERNAL_DEVICE_CONTROL, 0);
    Irp->UserBuffer = Buf;
    Irp->Stack[Irp->Cur].Parameters.DeviceIoControl.IoControlCode = Code;
    Irp->Stack[Irp->Cur].Parameters.DeviceIoControl.InputBufferLength = In;
    Irp->Stack[Irp->Cur].Parameters.DeviceIoControl.OutputBufferLength = Out;
    return Drv.MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL](&Fdo, Irp);
}

static void Setup(void)
{
    memset(&Drv, 0, sizeof(Drv));
    Drv.DriverExtension = &DrvExt;
    memset(&FdoExt, 0, sizeof(FdoExt));
    FdoExt.Hid.PhysicalDeviceObject = NULL;
    FdoExt.Hid.NextDeviceObject = &Lower;
    FdoExt.Hid.MiniDeviceExtension = FdoExt.Mini;
    Fdo.DeviceExtension = &FdoExt;
    Fdo.Flags = DO_DEVICE_INITIALIZING;
    Lower.Below = Below;
    Order[0] = 0;
    Creates = Starts = Stops = Deletes = 0;
    CreateAnswer = StartAnswer = RDCUCL_OK;
    BelowStart = STATUS_SUCCESS;
    BelowPending = 0;
    NBelow = 0;
    Asked = 0;
    Left = NULL;
    NQueued = 0;
    ReadAnswer = RequestAnswer = RDCUCL_OK;
    ReadCalls = 0;
    Bound = 0;
}

static NTSTATUS Start(void)
{
    IRP irp;
    NTSTATUS s = Pnp(IRP_MN_START_DEVICE, &irp);

    EQ(irp.Completed, 1, "the start completed once");
    return s;
}

/* ---- the tests ---- */

static void TestRegistration(void)
{
    NTSTATUS s;

    Setup();
    RegAnswer = STATUS_SUCCESS;
    ImageGiven = NULL;
    s = DriverEntry(&Drv, &Path);
    EQ(s, STATUS_SUCCESS, "DriverEntry answers the registration's status");
    CHECK(ImageGiven == (PVOID)&Drv, "DriverEntry gives the adapter its driver object, which holds the image");
    EQ(Registrations, 1, "one registration");
    EQ(Reg.Revision, HID_REVISION, "the revision");
    CHECK(Reg.DriverObject == &Drv && Reg.RegistryPath == &Path, "its driver object and registry path");
    CHECK(Reg.DeviceExtensionSize != 0 && Reg.DeviceExtensionSize <= sizeof(FdoExt.Mini), "a device extension of its own");
    EQ(Reg.DevicesArePolled, FALSE, "not polled");
    CHECK(Drv.MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] != NULL && Drv.MajorFunction[IRP_MJ_PNP] != NULL &&
          Drv.MajorFunction[IRP_MJ_POWER] != NULL && DrvExt.AddDevice != NULL, "the entries filled");
    RegAnswer = STATUS_UNSUCCESSFUL;
    EQ(DriverEntry(&Drv, &Path), STATUS_UNSUCCESSFUL, "a registration refused is DriverEntry's answer");
    RegAnswer = STATUS_SUCCESS;
    EQ(DrvExt.AddDevice(&Drv, &Fdo), STATUS_SUCCESS, "AddDevice");
    EQ(Fdo.Flags & DO_DEVICE_INITIALIZING, 0, "the device ready for requests");
}

static void TestBeforeStart(void)
{
    IRP irp;
    UCHAR buf[64];
    HID_XFER_PACKET p;

    EQ(Ioctl(&irp, IOCTL_HID_READ_REPORT, buf, 0, 8), STATUS_DEVICE_NOT_CONNECTED, "a read before the start");
    EQ(irp.Completed, 1, "completed");
    EQ(Ioctl(&irp, IOCTL_HID_GET_REPORT_DESCRIPTOR, buf, 0, 64), STATUS_DEVICE_NOT_CONNECTED, "a descriptor before the start");
    memset(&p, 0, sizeof(p));
    p.reportBuffer = buf;
    p.reportBufferLen = 1;
    EQ(Ioctl(&irp, IOCTL_HID_WRITE_REPORT, &p, sizeof(p), 0), STATUS_DEVICE_NOT_CONNECTED, "a write before the start");
    EQ(irp.Pending, 0, "not marked pending");
    EQ(irp.Completed, 1, "completed");
    EQ(Ioctl(&irp, HID_CTL_CODE(7), NULL, 0, 0), STATUS_DEVICE_NOT_CONNECTED, "an activation before the start");
    EQ(Ioctl(&irp, HID_CTL_CODE(4), buf, 0, 64), STATUS_NOT_SUPPORTED, "a string: not supported");
    EQ(Ioctl(&irp, HID_CTL_CODE(10), buf, 0, 64), STATUS_NOT_SUPPORTED, "the idle notification: not supported");
    EQ(Ioctl(&irp, IOCTL_HID_GET_INPUT_REPORT, &p, 0, sizeof(p)), STATUS_NOT_SUPPORTED, "an input report read: not supported");
    EQ(Pool, 0, "nothing kept");
}

static void TestStart(void)
{
    NTSTATUS s;
    IRP irp;

    /* the bus fails the start: no host */
    Order[0] = 0;
    BelowStart = STATUS_UNSUCCESSFUL;
    s = Start();
    EQ(s, STATUS_UNSUCCESSFUL, "a start the bus fails");
    EQ(Creates, 0, "no host made when the bus fails the start");
    BelowPending = 1;
    s = Start();
    EQ(s, STATUS_UNSUCCESSFUL, "a start the bus fails after pending");
    EQ(Creates, 0, "still no host");
    BelowStart = STATUS_SUCCESS;

    /* no host made */
    CreateAnswer = RDCUCL_E_NOMEM;
    EQ(Start(), STATUS_INSUFFICIENT_RESOURCES, "a host not made: no memory");
    CreateAnswer = RDCUCL_OK;
    /* a host not started: deleted */
    StartAnswer = RDCUCL_E_PARAM;
    EQ(Start(), STATUS_UNSUCCESSFUL, "a host whose core refused: the start fails");
    EQ(Deletes, 1, "the host not started deleted");
    StartAnswer = RDCUCL_OK;
    EQ(Ioctl(&irp, IOCTL_HID_READ_REPORT, NULL, 0, 8), STATUS_DEVICE_NOT_CONNECTED, "still not open");

    /* the start: down first, pending, then the host */
    Order[0] = 0;
    EarlyWait = 1;
    SignalWaits = 0;
    s = Start();
    CHECK(!EarlyWait && SignalWaits == 1, "an early start wait retries before HID uses the IRP");
    EQ(s, STATUS_SUCCESS, "the start");
    CHECK(strcmp(Order, "below-start create start ") == 0, "the start passed down first, the host made and started after");
    CHECK(StartLower == &Lower, "the host started on the device below the class's");
    CHECK(StartMask == NULL && StartIf == RDCUCL_WH_IF_MATCH, "every interface of the function, the class table's match");
    BelowPending = 0;
}

static void TestDescs(void)
{
    IRP irp;
    UCHAR buf[64];
    HID_DEVICE_ATTRIBUTES a;

    memset(buf, 0xEE, sizeof(buf));
    EQ(Ioctl(&irp, IOCTL_HID_GET_DEVICE_DESCRIPTOR, buf, 0, 9), STATUS_SUCCESS, "the HID descriptor");
    EQ(irp.IoStatus.Information, 9, "its 9 bytes");
    CHECK(memcmp(buf, HidDesc, 9) == 0, "as the instance has it");
    EQ(Ioctl(&irp, IOCTL_HID_GET_DEVICE_DESCRIPTOR, buf, 0, 8), STATUS_BUFFER_TOO_SMALL, "the HID descriptor: no room");
    HidLen = 12;
    EQ(Ioctl(&irp, IOCTL_HID_GET_DEVICE_DESCRIPTOR, buf, 0, 9), STATUS_SUCCESS, "a longer HID descriptor in 9 bytes");
    EQ(irp.IoStatus.Information, 9, "cut at the room");
    EQ(Ioctl(&irp, IOCTL_HID_GET_DEVICE_DESCRIPTOR, buf, 0, 64), STATUS_SUCCESS, "a longer HID descriptor with room");
    EQ(irp.IoStatus.Information, 12, "whole");
    HidLen = 9;
    memset(buf, 0xEE, sizeof(buf));
    EQ(Ioctl(&irp, IOCTL_HID_GET_REPORT_DESCRIPTOR, buf, 0, sizeof(RepDesc)), STATUS_SUCCESS, "the report descriptor");
    EQ(irp.IoStatus.Information, sizeof(RepDesc), "its bytes");
    CHECK(memcmp(buf, RepDesc, sizeof(RepDesc)) == 0 && buf[sizeof(RepDesc)] == 0xEE, "as the instance has it, no more");
    EQ(Ioctl(&irp, IOCTL_HID_GET_REPORT_DESCRIPTOR, buf, 0, sizeof(RepDesc) - 1), STATUS_BUFFER_TOO_SMALL,
       "the report descriptor: no room");
    EQ(irp.IoStatus.Information, 0, "nothing given");
    memset(&a, 0xEE, sizeof(a));
    EQ(Ioctl(&irp, IOCTL_HID_GET_DEVICE_ATTRIBUTES, &a, 0, sizeof(a)), STATUS_SUCCESS, "the attributes");
    EQ(irp.IoStatus.Information, sizeof(a), "their size");
    EQ(a.Size, sizeof(a), "Size");
    CHECK(a.VendorID == 0x1234 && a.ProductID == 0x5678 && a.VersionNumber == 0x0321, "the ids and the version");
    EQ(a.Reserved[0], 0, "the rest zero");
    EQ(Ioctl(&irp, IOCTL_HID_GET_DEVICE_ATTRIBUTES, &a, 0, sizeof(a) - 1), STATUS_BUFFER_TOO_SMALL, "the attributes: no room");
    EQ(Ioctl(&irp, HID_CTL_CODE(7), NULL, 0, 0), STATUS_SUCCESS, "the activation");
    EQ(Ioctl(&irp, HID_CTL_CODE(8), NULL, 0, 0), STATUS_SUCCESS, "the deactivation");
}

static void TestReads(void)
{
    static const UCHAR r1[4] = { 1, 2, 3, 4 };
    static const UCHAR r2[6] = { 9, 8, 7, 6, 5, 4 };
    IRP a, b, c;
    UCHAR ba[8], bb[8], bc[8];

    ReadCalls = 0;
    memset(ba, 0, sizeof(ba));
    EQ(Ioctl(&a, IOCTL_HID_READ_REPORT, ba, 0, 8), STATUS_PENDING, "a read held");
    EQ(a.Pending, 1, "marked pending");
    EQ(ReadCalls, 1, "the core asked for a read");
    EQ(a.Completed, 0, "not completed yet");
    Give(r1, 4);
    EQ(a.Completed, 1, "the report completes the read");
    EQ(a.IoStatus.Status, STATUS_SUCCESS, "success");
    EQ(a.IoStatus.Information, 4, "its bytes");
    CHECK(memcmp(ba, r1, 4) == 0, "the report copied");
    EQ(ReadCalls, 1, "no read held: nothing asked again");

    /* two held, the core's read asked once; the report's call asks the next */
    EQ(Ioctl(&a, IOCTL_HID_READ_REPORT, ba, 0, 4), STATUS_PENDING, "a read held");
    EQ(Ioctl(&b, IOCTL_HID_READ_REPORT, bb, 0, 8), STATUS_PENDING, "a second read held");
    EQ(ReadCalls, 3, "the core asked twice");
    Give(r2, 6);
    EQ(a.Completed, 1, "the oldest read completed");
    EQ(a.IoStatus.Information, 4, "cut at its room");
    CHECK(memcmp(ba, r2, 4) == 0, "the report's first bytes");
    EQ(b.Completed, 0, "the second still held");
    EQ(ReadCalls, 4, "the next read asked from the report's call");
    CHECK(Asked, "the core's read asked again");
    Give(r1, 4);
    EQ(b.Completed, 1, "the second read completed");
    EQ(b.IoStatus.Information, 4, "its bytes");

    /* a read cancelled */
    EQ(Ioctl(&a, IOCTL_HID_READ_REPORT, ba, 0, 8), STATUS_PENDING, "a read held");
    Cancel(&a);
    EQ(a.Completed, 1, "a cancelled read completed");
    EQ(a.IoStatus.Status, STATUS_CANCELLED, "cancelled");
    EQ(CancelLockReleases, 1, "the cancel's lock let go");
    /* the core's read is still asked; its report has no read to take: dropped */
    Give(r1, 4);
    EQ(a.Completed, 1, "the dropped report completes nothing");

    /* a read whose cancel has begun is passed over; the next held takes the report */
    EQ(Ioctl(&a, IOCTL_HID_READ_REPORT, ba, 0, 8), STATUS_PENDING, "a read held");
    EQ(Ioctl(&b, IOCTL_HID_READ_REPORT, bb, 0, 8), STATUS_PENDING, "a second read held");
    {
        PDRIVER_CANCEL r;
        a.Cancel = TRUE;
        r = IoSetCancelRoutine(&a, NULL);     /* the cancel has begun: its routine not yet run */
        Give(r1, 4);
        EQ(a.Completed, 0, "the read being cancelled not taken");
        EQ(b.Completed, 1, "the next held takes the report");
        CHECK(r != NULL, "a cancel routine was set");
        if (r != NULL) {
            r(&Fdo, &a);
        }
        EQ(a.Completed, 1, "its cancel routine completes it");
        EQ(a.IoStatus.Status, STATUS_CANCELLED, "cancelled");
    }

    /* a read cancelled before it is held */
    Init(&c, IRP_MJ_INTERNAL_DEVICE_CONTROL, 0);
    c.Cancel = TRUE;
    c.UserBuffer = bc;
    c.Stack[c.Cur].Parameters.DeviceIoControl.IoControlCode = IOCTL_HID_READ_REPORT;
    c.Stack[c.Cur].Parameters.DeviceIoControl.OutputBufferLength = 8;
    EQ(Drv.MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL](&Fdo, &c), STATUS_CANCELLED, "a read cancelled before held");
    EQ(c.Completed, 1, "completed at once");

    /* a report left: given inside the core's read call */
    Left = r2;
    LeftLen = 6;
    Asked = 0;
    EQ(Ioctl(&c, IOCTL_HID_READ_REPORT, bc, 0, 8), STATUS_PENDING, "a read with a report left");
    EQ(c.Completed, 1, "completed inside its own call");
    EQ(c.IoStatus.Information, 6, "with the report left");
    /* the core answers busy: the read held stays for the core's asked read */
    Asked = 0;
    ReadAnswer = RDCUCL_E_BUSY;
    EQ(Ioctl(&c, IOCTL_HID_READ_REPORT, bc, 0, 8), STATUS_PENDING, "a read the core answers busy");
    EQ(c.Completed, 0, "held");
    ReadAnswer = RDCUCL_OK;
    /* the core's read asked by the next call: its report takes the oldest held */
    {
        IRP d;
        UCHAR bd[8];
        Asked = 0;
        EQ(Ioctl(&d, IOCTL_HID_READ_REPORT, bd, 0, 8), STATUS_PENDING, "a second held: the core asked");
        Give(r1, 4);
        EQ(c.Completed, 1, "the oldest held takes the report");
        EQ(d.Completed, 0, "the newer still held");
        Give(r1, 4);
        EQ(d.Completed, 1, "the newer next");
    }
}

static void TestRequests(void)
{
    static UCHAR led[2] = { 0x05, 0x02 };
    static UCHAR feat[8];
    HID_XFER_PACKET p;
    IRP irp;
    int pool0 = Pool;

    memset(&p, 0, sizeof(p));
    p.reportBuffer = led;
    p.reportBufferLen = 2;
    p.reportId = 5;
    EQ(Ioctl(&irp, IOCTL_HID_WRITE_REPORT, &p, sizeof(p), 0), STATUS_PENDING, "a written report: pending");
    EQ(irp.Pending, 1, "marked pending");
    EQ(NQueued, 1, "given to the core");
    CHECK(Queued[0]->Kind == RDCUHID_PR_OUTPUT && Queued[0]->Id == 5 && Queued[0]->Data == led && Queued[0]->Len == 2,
          "an output report: its ID, its buffer, its length");
    EQ(irp.Completed, 0, "not done yet");
    RunRequests(RDCUCL_OK, 0);
    EQ(irp.Completed, 1, "completed from its Done");
    EQ(irp.IoStatus.Status, STATUS_SUCCESS, "success");
    EQ(irp.IoStatus.Information, 2, "its bytes written");

    p.reportBuffer = feat;
    p.reportBufferLen = 8;
    p.reportId = 3;
    EQ(Ioctl(&irp, IOCTL_HID_GET_FEATURE, &p, 0, sizeof(p)), STATUS_PENDING, "a feature read");
    CHECK(NQueued == 1 && Queued[0]->Kind == RDCUHID_PR_FEATURE_GET && Queued[0]->Id == 3 && Queued[0]->Len == 8,
          "a feature read: its ID and room");
    RunRequests(RDCUCL_OK, 3);
    EQ(irp.IoStatus.Status, STATUS_SUCCESS, "success");
    EQ(irp.IoStatus.Information, 3, "the bytes read");

    EQ(Ioctl(&irp, IOCTL_HID_SET_FEATURE, &p, sizeof(p), 0), STATUS_PENDING, "a feature write");
    CHECK(NQueued == 1 && Queued[0]->Kind == RDCUHID_PR_FEATURE_SET, "a feature write given");
    RunRequests(RDCUCL_E_STALL, 0);
    EQ(irp.IoStatus.Status, STATUS_NOT_SUPPORTED, "a stall: not supported");
    EQ(irp.IoStatus.Information, 0, "nothing");

    EQ(Ioctl(&irp, IOCTL_HID_SET_FEATURE, &p, sizeof(p), 0), STATUS_PENDING, "a feature write");
    RunRequests(RDCUCL_E_GONE, 0);
    EQ(irp.IoStatus.Status, STATUS_DEVICE_NOT_CONNECTED, "gone: not connected");
    EQ(Ioctl(&irp, IOCTL_HID_SET_FEATURE, &p, sizeof(p), 0), STATUS_PENDING, "a feature write");
    RunRequests(RDCUCL_E_NOMEM, 0);
    EQ(irp.IoStatus.Status, STATUS_INSUFFICIENT_RESOURCES, "no memory");
    EQ(Ioctl(&irp, IOCTL_HID_SET_FEATURE, &p, sizeof(p), 0), STATUS_PENDING, "a feature write");
    RunRequests(RDCUCL_E_TIMEOUT, 0);
    EQ(irp.IoStatus.Status, STATUS_UNSUCCESSFUL, "any other: unsuccessful");
    EQ(Ioctl(&irp, IOCTL_HID_SET_FEATURE, &p, sizeof(p), 0), STATUS_PENDING, "a feature write");
    RunRequests(RDCUCL_E_CANCELLED, 0);
    EQ(irp.IoStatus.Status, STATUS_CANCELLED, "cancelled");

    RequestAnswer = RDCUCL_E_REFUSED;
    EQ(Ioctl(&irp, IOCTL_HID_WRITE_REPORT, &p, sizeof(p), 0), STATUS_PENDING, "a request the core refuses: pending");
    EQ(irp.IoStatus.Status, STATUS_DEVICE_NOT_CONNECTED, "refused: not connected");
    EQ(irp.Completed, 1, "completed at once");
    RequestAnswer = RDCUCL_OK;
    EQ(Ioctl(&irp, IOCTL_HID_WRITE_REPORT, &p, sizeof(p) - 1, 0), STATUS_INVALID_PARAMETER, "a packet too short");
    EQ(Ioctl(&irp, IOCTL_HID_GET_FEATURE, &p, 0, sizeof(p) - 1), STATUS_INVALID_PARAMETER, "a feature read's packet too short");
    EQ(Ioctl(&irp, IOCTL_HID_WRITE_REPORT, NULL, sizeof(p), 0), STATUS_INVALID_PARAMETER, "no packet");
    p.reportBuffer = NULL;
    EQ(Ioctl(&irp, IOCTL_HID_WRITE_REPORT, &p, sizeof(p), 0), STATUS_INVALID_PARAMETER, "bytes with no buffer");
    p.reportBuffer = led;
    PoolFailAt = 1;
    EQ(Ioctl(&irp, IOCTL_HID_WRITE_REPORT, &p, sizeof(p), 0), STATUS_INSUFFICIENT_RESOURCES, "no memory for the request");
    PoolFailAt = 0;
    EQ(NQueued, 0, "nothing given to the core by the refusals");
    EQ(Pool, pool0, "every request's record given back");
}

static IRP HookIrp;

static void StopNow(void)
{
    (void)Pnp(IRP_MN_STOP_DEVICE, &HookIrp);
}

static PIRP CancelIrp;
static PDRIVER_CANCEL CancelRoutine;

static void RunCancel(void)
{
    if (CancelRoutine != NULL) {
        CancelRoutine(&Fdo, CancelIrp);
    }
}

static void TestRundown(void)
{
    IRP a, b, w, stop;
    UCHAR ba[8], bb[8], buf[64];
    HID_XFER_PACKET p;
    int waits0;

    /* a stop: the reads held ended, the queued request done cancelled, the host stopped and deleted */
    EQ(Ioctl(&a, IOCTL_HID_READ_REPORT, ba, 0, 8), STATUS_PENDING, "a read held");
    EQ(Ioctl(&b, IOCTL_HID_READ_REPORT, bb, 0, 8), STATUS_PENDING, "a second read held");
    memset(&p, 0, sizeof(p));
    p.reportBuffer = buf;
    p.reportBufferLen = 1;
    EQ(Ioctl(&w, IOCTL_HID_WRITE_REPORT, &p, sizeof(p), 0), STATUS_PENDING, "a request queued");
    Order[0] = 0;
    NBelow = 0;
    (void)Pnp(IRP_MN_STOP_DEVICE, &stop);
    CHECK(strcmp(Order, "stop delete below-stop ") == 0, "the host stopped and deleted before the stop goes down");
    EQ(stop.IoStatus.Status, STATUS_SUCCESS, "the stop passed down with success");
    EQ(stop.Completed, 1, "completed below");
    EQ(w.IoStatus.Status, STATUS_CANCELLED, "the request queued: cancelled at the detach");
    EQ(a.IoStatus.Status, STATUS_DEVICE_NOT_CONNECTED, "the first read held: not connected");
    EQ(b.IoStatus.Status, STATUS_DEVICE_NOT_CONNECTED, "the second: not connected");
    CHECK(a.Completed == 1 && b.Completed == 1 && w.Completed == 1, "each completed once");
    EQ(Ioctl(&a, IOCTL_HID_READ_REPORT, ba, 0, 8), STATUS_DEVICE_NOT_CONNECTED, "a read after the stop");
    EQ(Ioctl(&a, IOCTL_HID_GET_REPORT_DESCRIPTOR, buf, 0, 64), STATUS_DEVICE_NOT_CONNECTED, "a descriptor after the stop");
    (void)Pnp(IRP_MN_STOP_DEVICE, &stop);
    EQ(Stops, 1, "a second stop: nothing to stop");

    /* a start again; then a stop begun while a descriptor is being copied waits for the copy */
    EQ(Start(), STATUS_SUCCESS, "a start again after the stop");
    waits0 = Waits;
    DescsHook = StopNow;
    BlockOk = 1;
    Order[0] = 0;
    EQ(Ioctl(&a, IOCTL_HID_GET_REPORT_DESCRIPTOR, buf, 0, 64), STATUS_SUCCESS, "a descriptor copied across a stop");
    EQ(Waits - waits0, 1, "the stop waited for the call in flight");
    CHECK(strncmp(Order, "wait ", 5) == 0, "the wait came before the host was stopped");
    EQ(Stops, 2, "the host stopped after the wait");
    EQ(HookIrp.IoStatus.Status, STATUS_SUCCESS, "that stop passed down");

    /* a cancel under way at a removal is waited for */
    EQ(Start(), STATUS_SUCCESS, "a start again");
    EQ(Ioctl(&a, IOCTL_HID_READ_REPORT, ba, 0, 8), STATUS_PENDING, "a read held");
    /* the cancel begun, its routine to run on another thread while the removal waits */
    a.Cancel = TRUE;
    CancelIrp = &a;
    CancelRoutine = IoSetCancelRoutine(&a, NULL);
    CHECK(CancelRoutine != NULL, "a cancel routine was set");
    WaitHook = RunCancel;
    waits0 = Waits;
    Order[0] = 0;
    (void)Pnp(IRP_MN_REMOVE_DEVICE, &stop);
    if (WaitHook != NULL) {
        /* the removal did not wait: the cancel routine run now, so that the read leaves the
           queue before its storage is used again */
        CHECK(0, "the cancel routine ran inside the removal's wait");
        WaitHook = NULL;
        RunCancel();
    }
    EQ(Waits - waits0, 1, "the removal waited for the cancel under way");
    EQ(a.Completed, 1, "the read completed once, by its cancel routine");
    EQ(a.IoStatus.Status, STATUS_CANCELLED, "cancelled");
    CHECK(strcmp(Order, "stop wait delete below-remove ") == 0, "the cancel waited for before the host is freed");
    EQ(stop.IoStatus.Status, STATUS_SUCCESS, "the removal passed down with success");

    /* a surprise removal */
    EQ(Start(), STATUS_SUCCESS, "a start again");
    EQ(Ioctl(&a, IOCTL_HID_READ_REPORT, ba, 0, 8), STATUS_PENDING, "a read held");
    Order[0] = 0;
    (void)Pnp(IRP_MN_SURPRISE_REMOVAL, &stop);
    CHECK(strcmp(Order, "stop delete below-surprise ") == 0, "a surprise removal: the rundown, then down");
    EQ(a.IoStatus.Status, STATUS_DEVICE_NOT_CONNECTED, "its read: not connected");
    (void)Pnp(IRP_MN_REMOVE_DEVICE, &stop);
    EQ(Stops, 4, "the removal after it: nothing more to stop");
}

static void TestOthers(void)
{
    IRP irp;

    EQ(Start(), STATUS_SUCCESS, "a start");
    Init(&irp, IRP_MJ_POWER, 2);
    PowerStarts = PowerCalls = 0;
    (void)Drv.MajorFunction[IRP_MJ_POWER](&Fdo, &irp);
    EQ(PowerStarts, 1, "power: the next power request started");
    EQ(PowerCalls, 1, "power: passed down by PoCallDriver");
    EQ(irp.Completed, 1, "power: completed below");
    NBelow = 0;
    (void)Pnp(IRP_MN_QUERY_REMOVE_DEVICE, &irp);
    EQ(irp.IoStatus.Status, STATUS_SUCCESS, "a query of removal: success, passed down");
    (void)Pnp(IRP_MN_CANCEL_STOP_DEVICE, &irp);
    EQ(irp.IoStatus.Status, STATUS_SUCCESS, "a cancel of a stop: success");
    (void)Pnp(IRP_MN_QUERY_CAPABILITIES, &irp);
    EQ(irp.IoStatus.Status, STATUS_NOT_SUPPORTED, "another request passed down untouched");
    EQ(NBelow, 3, "each passed down");
    EQ(Stops, 4, "no rundown for them");
    (void)Pnp(IRP_MN_REMOVE_DEVICE, &irp);
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuhmwtBody)
{
    /* each line out at once, so that a run ended at its bound still shows its failures */
    setvbuf(stdout, NULL, _IONBF, 0);
    RdcuClUtLevel = 0;
    TestRegistration();
    TestBeforeStart();
    TestStart();
    TestDescs();
    TestReads();
    TestRequests();
    TestRundown();
    TestOthers();
    EQ(HeldAtCall, 0, "no call into the core and no completion with a spin lock held");
    EQ(LocksHeld, 0, "every spin lock let go");
    EQ(Pool, 0, "every allocation given back");
    printf("rdcuhmwt: %d checks, %d failures\n", Checks, Fails);
    return Fails ? 1 : 0;
}
