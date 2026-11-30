/*
 * rdcumdwt.c - the host test of the MIDI WDM front end's glue
 * (src/class/midi/rdcumdwg.c; design record 0020, section 7.4): the glue,
 * the MIDI engine (rdcumden.c, rdcumdpk.c, rdcumdds.c), the WDM host and
 * the URB adapter (src/adapt) together, on the test's own small kernel
 * and fake bus (tests/host/rdcuclwx.c, which this file includes, and
 * tests/host/urbwdm), with the host's threads made (rdcuclwx.c,
 * "Threads": threads of the build host, one running at a time). The bus
 * below the adapter is a USB MIDI 1.0 device of this file's: two cables
 * each way on one pair of bulk endpoints, OUT 0x01 and IN 0x81 of 64
 * bytes, after an audio control interface; it takes each OUT transfer at
 * once, or keeps it while the test asks, and keeps every IN transfer
 * until the test gives it a packet.
 *
 * Read here, each through the glue's own functions, as the PortCls file
 * calls them:
 *
 *   - the start: the engine attached on the executor, the filters and
 *     ports found, the names, the IN transfers kept by the device;
 *   - a note sent and one received through RUN, the notifications;
 *   - every request that ends a transfer of the engine's (the pipe's
 *     abort) made on the executor, never on the caller's thread: a STOP
 *     while an OUT transfer is kept (the engine waits 2 s for it, then
 *     cancels), a timeout found by Work (the race of record 0020, section
 *     7.3), a suspend and a resume;
 *   - ACQUIRE and PAUSE keep what is queued, STOP drops it;
 *   - the device gone: writes dropped, RUN refused, leaving RUN taken;
 *   - the stop while a state change is inside the gate: the stop waits
 *     for it; and after the stop, every call answered at the closed gate;
 *   - a start on a device with no MIDI interface: refused, nothing left;
 *   - the functions a real device's composite parent makes (design record
 *     0020, section 9.3): the captured set umtab (a Roland UM-ONE mk2's
 *     configuration, audio control interface 0 and MIDIStreaming
 *     interface 1, OUT 0x02 and IN 0x81), and an audio function with an
 *     audio streaming interface before its MIDIStreaming interface 2, as
 *     a hand-picked install binds one: the MIDIStreaming interface found
 *     by its class, every interface of the function selected at
 *     alternate 0 and none selected again, a note sent on its own OUT
 *     endpoint;
 *   - no memory, no thread, no lock and no DPC left.
 *
 * Not read: PortCls and KS (rdcumdwd.cpp is read by its build alone), two
 * processors truly at once, a real stack's answers, any system.
 *
 * A host test's code: it uses the C library. C89.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#define main RdcuClWxMain
#include "rdcuclwx.c"
#undef main

#include "rdcumdwg.h"

/* ------------------------------------------------------------------ */
/* The device                                                         */
/* ------------------------------------------------------------------ */

/* Two cables each way on one pair of bulk endpoints, full speed, after an
   audio control interface; the jacks' names are strings 4 and 5, which
   the device stalls (as tests/host/rdcumdte.c's TwoCables). */
static const UCHAR MCfg[] = {
    9, 2, 133, 0, 2, 1, 0, 0x80, 50,
    9, 4, 0, 0, 0, 1, 1, 0, 0,
    9, 0x24, 1, 0, 1, 9, 0, 1, 1,
    9, 4, 1, 0, 2, 1, 3, 0, 0,
    7, 0x24, 1, 0, 1, 67, 0,
    6, 0x24, 2, 1, 1, 0, 6, 0x24, 2, 1, 2, 0,
    9, 0x24, 3, 2, 3, 1, 1, 1, 4, 9, 0x24, 3, 2, 4, 1, 2, 1, 5,
    6, 0x24, 2, 2, 5, 4, 6, 0x24, 2, 2, 6, 5,
    9, 0x24, 3, 1, 7, 1, 5, 1, 0, 9, 0x24, 3, 1, 8, 1, 6, 1, 0,
    9, 5, 0x01, 2, 64, 0, 0, 0, 0, 6, 0x25, 1, 2, 1, 2,
    9, 5, 0x81, 2, 64, 0, 0, 0, 0, 6, 0x25, 1, 2, 7, 8
};

/* The device's OUT endpoint: 0x01 but where a case gives another
   configuration (section 9.3's functions). */
static UCHAR MOutEp = 0x01;

static struct {
    int HoldOut;                /* OUT transfers kept until the test ends them */
    int Gone;                   /* every transfer answered as a device gone */
    UCHAR Out[1024];            /* the bytes of every OUT transfer, in order */
    ULONG OutLen;
    int OutXfers;
    int Exec;                   /* the thread the engine's Attach asked its strings on */
    int Strings;
    int Aborts;
    int AbortsOffExec;          /* an abort sent on another thread than the executor */
} Md;

static NTSTATUS MGone(PIRP irp, PURB urb)
{
    urb->UrbBulkOrInterruptTransfer.TransferBufferLength = 0;
    BusEndUrb(irp, urb, USBD_STATUS_DEV_NOT_RESPONDING, STATUS_DEVICE_NOT_CONNECTED);
    return STATUS_DEVICE_NOT_CONNECTED;
}

static NTSTATUS MDispatch(PDEVICE_OBJECT d, PIRP irp)
{
    PIO_STACK_LOCATION loc = &irp->Stack[irp->Cur];
    PURB urb;
    ULONG n;

    if (loc->MajorFunction == IRP_MJ_INTERNAL_DEVICE_CONTROL &&
        loc->Parameters.DeviceIoControl.IoControlCode == IOCTL_INTERNAL_USB_SUBMIT_URB) {
        urb = (PURB)loc->Parameters.Others.Argument1;
        switch (urb->UrbHeader.Function) {
        case URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER:
            if (Md.Gone) {
                Bus.Submits++;
                return MGone(irp, urb);
            }
            if (urb->UrbBulkOrInterruptTransfer.PipeHandle == BusHandle(0, MOutEp)) {
                n = urb->UrbBulkOrInterruptTransfer.TransferBufferLength;
                if (Md.OutLen + n <= sizeof(Md.Out)) {
                    memcpy(Md.Out + Md.OutLen, urb->UrbBulkOrInterruptTransfer.TransferBuffer, n);
                    Md.OutLen += n;
                }
                Md.OutXfers++;
                if (!Md.HoldOut) {
                    Bus.Submits++;
                    BusEndUrb(irp, urb, USBD_STATUS_SUCCESS, STATUS_SUCCESS);
                    return STATUS_SUCCESS;
                }
            } else if (urb->UrbBulkOrInterruptTransfer.PipeHandle != BusHandle(0, 0x81)) {
                Fatal("a bulk transfer on a handle the device has not");
            }
            break;
        case URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE:
            if (urb->UrbControlDescriptorRequest.DescriptorType == 3) {
                if (Md.Strings++ == 0) {
                    Md.Exec = ThCur;
                }
            }
            break;
        case URB_FUNCTION_ABORT_PIPE:
            Md.Aborts++;
            if (ThCur != Md.Exec) {
                Md.AbortsOffExec++;
            }
            break;
        default:
            break;
        }
    }
    return BusDispatch(d, irp);
}

static DEVICE_OBJECT MLower = { 2, MDispatch, NULL };

/* The device's answer to the IN transfer it keeps: one packet, or a
   device gone. */
static int MIn(const UCHAR *packet, ULONG n)
{
    int i = BusOn(BusHandle(0, 0x81));

    if (i < 0) {
        return 0;
    }
    memcpy(Bus.Pend[i].Urb->UrbBulkOrInterruptTransfer.TransferBuffer, packet, n);
    BusEnd(i, USBD_STATUS_SUCCESS, STATUS_SUCCESS, n);
    return 1;
}

static int MKept(UCHAR addr)
{
    int i;
    int n = 0;

    for (i = 0; i < Bus.PendCount; i++) {
        if (BusPipeOf(Bus.Pend[i].Urb) == BusHandle(0, addr)) {
            n++;
        }
    }
    return n;
}

/* ------------------------------------------------------------------ */
/* The front end's side                                               */
/* ------------------------------------------------------------------ */

static RDCUMD_WG W;
static int Notes[2][2];         /* [capture][port] */

static void MNotify(PVOID context)
{
    int *n = (int *)context;

    (*n)++;
}

static const UCHAR NoteOn[3] = { 0x90, 0x3C, 0x40 };
static const UCHAR NoteOnPkt[4] = { 0x09, 0x90, 0x3C, 0x40 };

/* A thread of the test's: one state change through the glue. */
typedef struct {
    BOOLEAN Capture;
    ULONG Port;
    ULONG Ks;
    NTSTATUS Result;
    ULONG EndMs;
} MSTATE;

static void MStater(PVOID ctx)
{
    MSTATE *a = (MSTATE *)ctx;

    a->Result = RdcuMdWgState(&W, a->Capture, a->Port, a->Ks);
    a->EndMs = RdcuClClockMs();
    (void)PsTerminateSystemThread(STATUS_SUCCESS);
}

static PVOID MStaterStart(MSTATE *a)
{
    HANDLE h;
    PVOID obj = NULL;

    a->Result = 0x7777;
    if (PsCreateSystemThread(&h, 0, NULL, NULL, NULL, MStater, a) != STATUS_SUCCESS ||
        ObReferenceObjectByHandle(h, 0, NULL, 0, &obj, NULL) != STATUS_SUCCESS) {
        Fatal("the test's state thread");
    }
    (void)ZwClose(h);
    return obj;
}

/* A thread of the test's: one notification taken away through the glue. */
static NTSTATUS UnbindResult;
static ULONG UnbindEndMs;

static void MUnbinder(PVOID ctx)
{
    (void)ctx;
    UnbindResult = RdcuMdWgBind(&W, TRUE, 0, NULL, NULL);
    UnbindEndMs = RdcuClClockMs();
    (void)PsTerminateSystemThread(STATUS_SUCCESS);
}

static PVOID MThreadStart(PKSTART_ROUTINE routine, PVOID ctx)
{
    HANDLE h;
    PVOID obj = NULL;

    if (PsCreateSystemThread(&h, 0, NULL, NULL, NULL, routine, ctx) != STATUS_SUCCESS ||
        ObReferenceObjectByHandle(h, 0, NULL, 0, &obj, NULL) != STATUS_SUCCESS) {
        Fatal("the test's thread");
    }
    (void)ZwClose(h);
    return obj;
}

static void MStart(void)
{
    ULONG values[1] = { 1 };
    ULONG value = 0;

    BusReset(MCfg, sizeof(MCfg));
    Bus.CtlUsbd = USBD_STATUS_STALL_PID;      /* the strings: stalled */
    Bus.CtlNt = STATUS_UNSUCCESSFUL;
    memset(&Md, 0, sizeof(Md));
    Md.Exec = -1;
    memset(Notes, 0, sizeof(Notes));
    memset(&W, 0, sizeof(W));
    if (RdcuMdWgStart(&W, &MLower, values) != STATUS_SUCCESS) {
        Fatal("MStart: the glue's start");
    }
    CHECK(RdcuMdConfigGet(W.Inst, 0, &value) == RDCUCL_OK && value == 1,
          "the glue passes settings to the host");
}

static void MBindAll(void)
{
    CHECK(RdcuMdWgBind(&W, FALSE, 0, MNotify, &Notes[0][0]) == STATUS_SUCCESS &&
          RdcuMdWgBind(&W, FALSE, 1, MNotify, &Notes[0][1]) == STATUS_SUCCESS &&
          RdcuMdWgBind(&W, TRUE, 0, MNotify, &Notes[1][0]) == STATUS_SUCCESS &&
          RdcuMdWgBind(&W, TRUE, 1, MNotify, &Notes[1][1]) == STATUS_SUCCESS,
          "every port's notification set");
}

static void TestStart(void)
{
    unsigned short name[32];
    long base = Allocs;

    ThreadsMade = 0;
    MStart();
    CHECK(ThreadsMade == 2 && Md.Exec > 0 && Md.Strings > 0, "the start: the engine attached on the executor, its strings asked there");
    CHECK(RdcuMdWgFilters(&W) == 2 && RdcuMdWgHasPort(&W, FALSE, 1) && RdcuMdWgHasPort(&W, TRUE, 1) &&
          !RdcuMdWgHasPort(&W, FALSE, 2) && !RdcuMdWgHasPort(&W, TRUE, 2), "the start: two filters, two ports each way");
    RdcuMdWgName(&W, 0, name);
    CHECK(name[0] != 0 && name[31] == 0, "the start: filter 0's name");
    RdcuMdWgName(&W, 9, name);
    CHECK(name[0] == 0, "the start: no name for a filter not there");
    XLetRun(5);
    CHECK(MKept(0x81) == RDCUMD_SLOTS, "the start: the IN transfers kept by the device");
    CHECK(RdcuMdWgBind(&W, FALSE, 2, MNotify, NULL) == STATUS_INVALID_PARAMETER &&
          RdcuMdWgState(&W, TRUE, 2, RDCUMD_WG_KS_RUN) == STATUS_INVALID_PARAMETER &&
          RdcuMdWgState(&W, TRUE, 0, 4) == STATUS_INVALID_PARAMETER, "the start: no such port or state refused");
    RdcuMdWgStop(&W);
    CHECK(W.Host == NULL && ThAllGone() && Allocs == base && Md.AbortsOffExec == 0, "the stop: nothing left");
    RdcuMdWgStop(&W);
    CHECK(W.Host == NULL, "a second stop: nothing");
}

static void TestNotes(void)
{
    UCHAR buf[16];
    ULONG used = 0;
    long base = Allocs;
    RDCUMD_STATS st;

    MStart();
    MBindAll();
    CHECK(RdcuMdWgWrite(&W, 0, NoteOn, 3, &used) == STATUS_SUCCESS && used == 0, "a write before RUN takes nothing");
    CHECK(RdcuMdWgState(&W, FALSE, 0, RDCUMD_WG_KS_RUN) == STATUS_SUCCESS &&
          RdcuMdWgState(&W, TRUE, 0, RDCUMD_WG_KS_RUN) == STATUS_SUCCESS, "RUN each way, on the executor");
    CHECK(RdcuMdWgWrite(&W, 0, NoteOn, 3, &used) == STATUS_SUCCESS && used == 3, "a note written");
    XLetRun(5);
    CHECK(Md.OutXfers == 1 && Md.OutLen == 4 && memcmp(Md.Out, NoteOnPkt, 4) == 0, "the note sent as one packet of cable 0");
    CHECK(Notes[0][0] >= 1, "the output port told of room");
    CHECK(MIn(NoteOnPkt, 4), "the device answers a packet");
    XLetRun(5);
    CHECK(Notes[1][0] >= 1, "the input port told of data");
    CHECK(RdcuMdWgRead(&W, 0, buf, sizeof(buf), &used) == STATUS_SUCCESS && used == 3 && memcmp(buf, NoteOn, 3) == 0,
          "the note read");
    CHECK(RdcuMdWgRead(&W, 0, buf, sizeof(buf), &used) == STATUS_SUCCESS && used == 0, "nothing more");
    CHECK(RdcuMdWgRead(&W, 2, buf, sizeof(buf), &used) == STATUS_INVALID_PARAMETER &&
          RdcuMdWgWrite(&W, 2, NoteOn, 3, &used) == STATUS_INVALID_PARAMETER, "no such port refused");
    RdcuMdGetStats(W.Inst, &st);
    CHECK(st.TxXfers == 1 && st.RxXfers == 1, "the engine counted one transfer each way");
    RdcuMdWgStop(&W);
    CHECK(ThAllGone() && Allocs == base && Md.AbortsOffExec == 0, "stopped: nothing left, every abort on the executor");
}

/* A STOP while the device keeps the OUT transfer: the engine waits for it
   (2 s), then cancels it, on the executor. ACQUIRE and PAUSE keep what is
   queued, STOP drops it. */
static void TestStates(void)
{
    ULONG used = 0;
    ULONG t0;
    long base = Allocs;
    int aborts;

    MStart();
    MBindAll();
    (void)RdcuMdWgState(&W, FALSE, 0, RDCUMD_WG_KS_RUN);
    Md.HoldOut = 1;
    CHECK(RdcuMdWgWrite(&W, 0, NoteOn, 3, &used) == STATUS_SUCCESS && used == 3, "a note written, its transfer kept");
    XLetRun(5);
    CHECK(MKept(0x01) == 1, "the OUT transfer is the device's");
    CHECK(RdcuMdWgWrite(&W, 0, NoteOn, 3, &used) == STATUS_SUCCESS && used == 3, "a second note queued behind it");
    aborts = Md.Aborts;
    t0 = RdcuClClockMs();
    CHECK(RdcuMdWgState(&W, FALSE, 0, RDCUMD_WG_KS_ACQUIRE) == STATUS_SUCCESS, "ACQUIRE taken");
    CHECK(RdcuClClockMs() - t0 >= RDCUMD_OUT_MS && Md.Aborts > aborts && MKept(0x01) == 0,
          "ACQUIRE: the kept transfer given its time, then cancelled");
    CHECK(Md.AbortsOffExec == 0, "ACQUIRE: the cancel made on the executor");
    Md.HoldOut = 0;
    (void)RdcuMdWgState(&W, FALSE, 0, RDCUMD_WG_KS_RUN);
    XLetRun(5);
    CHECK(Md.OutLen >= 8 && memcmp(Md.Out + Md.OutLen - 4, NoteOnPkt, 4) == 0, "ACQUIRE kept the queued note: sent at RUN");

    /* STOP drops what is queued */
    Md.HoldOut = 1;
    (void)RdcuMdWgWrite(&W, 0, NoteOn, 3, &used);
    XLetRun(5);
    (void)RdcuMdWgWrite(&W, 0, NoteOn, 3, &used);
    CHECK(RdcuMdWgState(&W, FALSE, 0, RDCUMD_WG_KS_STOP) == STATUS_SUCCESS && Md.AbortsOffExec == 0,
          "STOP taken, its cancel on the executor");
    Md.HoldOut = 0;
    used = Md.OutLen;
    (void)RdcuMdWgState(&W, FALSE, 0, RDCUMD_WG_KS_RUN);
    XLetRun(5);
    CHECK(Md.OutLen == used, "STOP dropped the queued note");

    /* a transfer past its time, found by Deferred and cancelled by Work,
       then a STOP: both on the executor */
    Md.HoldOut = 1;
    (void)RdcuMdWgWrite(&W, 0, NoteOn, 3, &used);
    aborts = Md.Aborts;
    XLetRun(RDCUMD_OUT_MS + 200);
    CHECK(Md.Aborts > aborts && MKept(0x01) == 0, "a transfer past its time cancelled by Work");
    CHECK(RdcuMdWgState(&W, FALSE, 0, RDCUMD_WG_KS_STOP) == STATUS_SUCCESS && Md.AbortsOffExec == 0,
          "the STOP after it, and every cancel, on the executor");
    Md.HoldOut = 0;
    RdcuMdWgStop(&W);
    CHECK(ThAllGone() && Allocs == base, "stopped: nothing left");
}

static void TestPower(void)
{
    long base = Allocs;
    int aborts;

    MStart();
    MBindAll();
    (void)RdcuMdWgState(&W, TRUE, 0, RDCUMD_WG_KS_RUN);
    XLetRun(5);
    aborts = Md.Aborts;
    RdcuMdWgPower(&W, FALSE);
    XLetRun(5);
    CHECK(W.Suspended && Md.Aborts > aborts && MKept(0x81) == 0, "D3: the engine's Suspend ended the IN transfers");
    CHECK(Md.AbortsOffExec == 0, "D3: on the executor");
    RdcuMdWgPower(&W, FALSE);
    CHECK(W.Suspended, "D3 again: nothing");
    RdcuMdWgPower(&W, TRUE);
    XLetRun(5);
    CHECK(!W.Suspended && MKept(0x81) == RDCUMD_SLOTS, "D0: the engine's Resume, the IN transfers kept again");
    RdcuMdWgStop(&W);
    CHECK(ThAllGone() && Allocs == base && Md.AbortsOffExec == 0, "stopped: nothing left");
}

static void TestGone(void)
{
    ULONG used = 0;
    long base = Allocs;

    MStart();
    MBindAll();
    (void)RdcuMdWgState(&W, FALSE, 0, RDCUMD_WG_KS_RUN);
    (void)RdcuMdWgState(&W, TRUE, 0, RDCUMD_WG_KS_RUN);
    XLetRun(5);
    Md.Gone = 1;
    {
        int i = BusOn(BusHandle(0, 0x81));

        CHECK(i >= 0, "an IN transfer to end");
        if (i >= 0) {
            BusEnd(i, USBD_STATUS_DEV_NOT_RESPONDING, STATUS_DEVICE_NOT_CONNECTED, 0);
        }
    }
    XLetRun(5);
    CHECK(RdcuMdWgWrite(&W, 0, NoteOn, 3, &used) == STATUS_SUCCESS && used == 3, "gone: a write's bytes dropped");
    CHECK(RdcuMdWgState(&W, FALSE, 1, RDCUMD_WG_KS_RUN) == STATUS_DEVICE_NOT_READY, "gone: RUN refused");
    CHECK(RdcuMdWgState(&W, FALSE, 0, RDCUMD_WG_KS_PAUSE) == STATUS_SUCCESS &&
          RdcuMdWgState(&W, FALSE, 0, RDCUMD_WG_KS_STOP) == STATUS_SUCCESS, "gone: leaving RUN taken");
    RdcuMdWgStop(&W);
    CHECK(ThAllGone() && Allocs == base, "stopped: nothing left");
}

/* The stop while a state change is inside the gate: the stop waits for
   it to leave; then every call is answered at the closed gate. */
static void TestStopGate(void)
{
    MSTATE a;
    PVOID t;
    PVOID u;
    ULONG used = 7;
    ULONG t0;
    UCHAR buf[4];
    unsigned short name[32];
    long base = Allocs;

    MStart();
    MBindAll();
    (void)RdcuMdWgState(&W, FALSE, 0, RDCUMD_WG_KS_RUN);
    Md.HoldOut = 1;
    (void)RdcuMdWgWrite(&W, 0, NoteOn, 3, &used);
    XLetRun(5);
    t0 = RdcuClClockMs();
    a.Capture = FALSE;
    a.Port = 0;
    a.Ks = RDCUMD_WG_KS_STOP;
    t = MStaterStart(&a);
    XLetRun(5);
    CHECK(a.Result == 0x7777 && W.Users == 1, "a STOP inside the gate, waiting for the kept transfer");
    /* a taking away that first runs once the stop has closed the gate */
    UnbindResult = 0x7777;
    u = MThreadStart(MUnbinder, NULL);
    RdcuMdWgStop(&W);
    CHECK(a.Result == STATUS_SUCCESS && a.EndMs - t0 >= RDCUMD_OUT_MS,
          "the stop waited for it: the STOP gave the transfer its time");
    (void)KeWaitForSingleObject(t, 0, 0, FALSE, NULL);
    ObDereferenceObject(t);
    (void)KeWaitForSingleObject(u, 0, 0, FALSE, NULL);
    ObDereferenceObject(u);
    CHECK(UnbindResult == STATUS_SUCCESS && UnbindEndMs - t0 >= RDCUMD_OUT_MS,
          "a taking away at the closed gate returned only once the stop had taken every notification away");
    CHECK(Md.AbortsOffExec == 0 && ThAllGone() && Allocs == base, "stopped: every abort on the executor, nothing left");
    used = 0;
    CHECK(RdcuMdWgWrite(&W, 0, NoteOn, 3, &used) == STATUS_SUCCESS && used == 3, "closed: a write's bytes dropped");
    used = 9;
    CHECK(RdcuMdWgRead(&W, 0, buf, sizeof(buf), &used) == STATUS_SUCCESS && used == 0, "closed: a read gives none");
    CHECK(RdcuMdWgState(&W, FALSE, 0, RDCUMD_WG_KS_RUN) == STATUS_DEVICE_NOT_READY &&
          RdcuMdWgState(&W, FALSE, 0, RDCUMD_WG_KS_STOP) == STATUS_SUCCESS, "closed: RUN refused, STOP taken");
    CHECK(RdcuMdWgBind(&W, TRUE, 0, MNotify, NULL) == STATUS_DEVICE_NOT_READY &&
          RdcuMdWgBind(&W, TRUE, 0, NULL, NULL) == STATUS_SUCCESS, "closed: a notification refused, taking one away taken");
    RdcuMdWgPower(&W, FALSE);
    RdcuMdWgName(&W, 0, name);
    CHECK(name[0] == 0 && !W.Suspended, "closed: no name, no suspend");
}

/* A device with no MIDI interface: the start refused, nothing left. */
static void TestNoMidi(void)
{
    long base = Allocs;

    BusReset(CfgFull, sizeof(CfgFull));
    memset(&W, 0, sizeof(W));
    CHECK(RdcuMdWgStart(&W, &MLower, NULL) == STATUS_NO_SUCH_DEVICE && W.Host == NULL, "no MIDI interface: refused");
    CHECK(ThAllGone() && Allocs == base, "no MIDI interface: nothing left");
    RdcuMdWgStop(&W);
}

/* The captured set umtab's configuration (tests/host/captured/umtab-
   config0.hex, 101 bytes): audio control interface 0 with no endpoint,
   MIDIStreaming interface 1 with bulk OUT 0x02 and IN 0x81 of 64 bytes,
   one cable each way. */
static const UCHAR UmtabCfg[] = {
    0x09, 0x02, 0x65, 0x00, 0x02, 0x01, 0x00, 0x80, 0x23, 0x09, 0x04, 0x00, 0x00, 0x00, 0x01, 0x01,
    0x00, 0x00, 0x09, 0x24, 0x01, 0x00, 0x01, 0x09, 0x00, 0x01, 0x01, 0x09, 0x04, 0x01, 0x00, 0x02,
    0x01, 0x03, 0x00, 0x00, 0x07, 0x24, 0x01, 0x00, 0x01, 0x41, 0x00, 0x06, 0x24, 0x02, 0x01, 0x40,
    0x00, 0x06, 0x24, 0x02, 0x02, 0x80, 0x00, 0x09, 0x24, 0x03, 0x01, 0x20, 0x01, 0x80, 0x01, 0x00,
    0x09, 0x24, 0x03, 0x02, 0x10, 0x01, 0x40, 0x01, 0x00, 0x09, 0x05, 0x02, 0x02, 0x40, 0x00, 0x00,
    0x00, 0x00, 0x05, 0x25, 0x01, 0x01, 0x40, 0x09, 0x05, 0x81, 0x02, 0x40, 0x00, 0x00, 0x00, 0x00,
    0x05, 0x25, 0x01, 0x01, 0x20
};

/* An audio function with MIDI, as a hand-picked install binds one: audio
   control interface 0 (its header naming interfaces 1 and 2), audio
   streaming interface 1 with no endpoint at alternate 0 and an
   isochronous IN at alternate 1, MIDIStreaming interface 2 with bulk OUT
   0x01 and IN 0x81, one cable each way (USB Audio 1.0, 4.3.2 and 4.5.1;
   USB MIDI 1.0, 6.1 and 6.2). */
static const UCHAR AcAsMsCfg[] = {
    9, 2, 129, 0, 3, 1, 0, 0x80, 50,
    9, 4, 0, 0, 0, 1, 1, 0, 0,
    10, 0x24, 1, 0, 1, 10, 0, 2, 1, 2,
    9, 4, 1, 0, 0, 1, 2, 0, 0,
    9, 4, 1, 1, 1, 1, 2, 0, 0,
    9, 5, 0x83, 5, 0xC0, 0, 1, 0, 0,
    9, 4, 2, 0, 2, 1, 3, 0, 0,
    7, 0x24, 1, 0, 1, 37, 0,
    6, 0x24, 2, 1, 1, 0, 6, 0x24, 2, 2, 2, 0,
    9, 0x24, 3, 1, 3, 1, 2, 1, 0, 9, 0x24, 3, 2, 4, 1, 1, 1, 0,
    9, 5, 0x01, 2, 64, 0, 0, 0, 0, 5, 0x25, 1, 1, 1,
    9, 5, 0x81, 2, 64, 0, 0, 0, 0, 5, 0x25, 1, 1, 3
};

/* One function of a real device's shape: the start, the MIDIStreaming
   interface found by its class whatever its number, every interface of
   the function at alternate 0 and no interface selected again, one port
   each way, a note sent on the function's own OUT endpoint, the stop. */
static void MRealShape(const char *what, const UCHAR *cfg, ULONG len, UCHAR out,
                       int interfaces, int pack, int firstonly)
{
    ULONG used = 0;
    int i;
    int alts = 1;
    long base = Allocs;
    char text[200];

    BusReset(cfg, len);
    Bus.Pack = pack;
    Bus.FirstOnly = firstonly;
    Bus.CtlUsbd = USBD_STATUS_STALL_PID;
    Bus.CtlNt = STATUS_UNSUCCESSFUL;
    memset(&Md, 0, sizeof(Md));
    Md.Exec = -1;
    memset(Notes, 0, sizeof(Notes));
    memset(&W, 0, sizeof(W));
    MOutEp = out;
    sprintf(text, "%s: started", what);
    CHECK(RdcuMdWgStart(&W, &MLower, NULL) == STATUS_SUCCESS && W.Host != NULL, text);
    if (W.Host == NULL) {
        MOutEp = 0x01;
        return;
    }
    for (i = 0; i < interfaces && i < 8; i++) {
        if (Bus.SelIf[i] != (UCHAR)i || Bus.SelAlt[i] != 0) {
            alts = 0;
        }
    }
    if (firstonly) {
        /* the MIDIStreaming interface, the last, left unfilled and
           selected again at alternate 0; an interface with no pipe at
           alternate 0 is not */
        sprintf(text, "%s: SELECT_CONFIGURATION, then SELECT_INTERFACE of interface %d at alternate 0",
                what, interfaces - 1);
        CHECK(Bus.Selects == 2 && Bus.SelInfos == 1 && Bus.SelIf[0] == (UCHAR)(interfaces - 1) &&
              Bus.SelAlt[0] == 0 && Bus.SelBadLength == 0, text);
    } else {
        sprintf(text, "%s: one SELECT_CONFIGURATION with its %d interfaces at alternate 0, none selected again",
                what, interfaces);
        CHECK(Bus.Selects == 1 && Bus.SelInfos == interfaces && alts && Bus.SelBadLength == 0, text);
    }
    sprintf(text, "%s: one filter, one port each way", what);
    CHECK(RdcuMdWgFilters(&W) == 1 && RdcuMdWgHasPort(&W, FALSE, 0) && RdcuMdWgHasPort(&W, TRUE, 0) &&
          !RdcuMdWgHasPort(&W, FALSE, 1) && !RdcuMdWgHasPort(&W, TRUE, 1), text);
    XLetRun(5);
    sprintf(text, "%s: the IN transfers kept on 0x81", what);
    CHECK(MKept(0x81) == RDCUMD_SLOTS, text);
    sprintf(text, "%s: RUN, a note written", what);
    CHECK(RdcuMdWgState(&W, FALSE, 0, RDCUMD_WG_KS_RUN) == STATUS_SUCCESS &&
          RdcuMdWgWrite(&W, 0, NoteOn, 3, &used) == STATUS_SUCCESS && used == 3, text);
    XLetRun(5);
    sprintf(text, "%s: the note sent on OUT 0x%02X", what, (unsigned)out);
    CHECK(Md.OutXfers == 1 && Md.OutLen == 4 && memcmp(Md.Out, NoteOnPkt, 4) == 0, text);
    RdcuMdWgStop(&W);
    sprintf(text, "%s: stopped, nothing left", what);
    CHECK(W.Host == NULL && ThAllGone() && Allocs == base && Md.AbortsOffExec == 0, text);
    MOutEp = 0x01;
}

/* Record 0020, section 9.3: the functions a real device's composite parent
   makes, and one a hand-picked install binds. */
static void TestRealShapes(void)
{
    MRealShape("umtab (audio control 0, MIDIStreaming 1)", UmtabCfg, sizeof(UmtabCfg), 0x02, 2, 0, 0);
    MRealShape("audio control 0, audio streaming 1, MIDIStreaming 2", AcAsMsCfg, sizeof(AcAsMsCfg), 0x01, 3, 0, 0);
    /* usbccgp's answer on Windows 2000 (the real UM-ONE mk2): the audio
       control interface has no pipe and its information is 16 bytes, the
       next interface's information packed behind it */
    MRealShape("umtab, the composite parent's packed answer", UmtabCfg, sizeof(UmtabCfg), 0x02, 2, 1, 0);
    MRealShape("audio control 0, audio streaming 1, MIDIStreaming 2, the composite parent's packed answer",
               AcAsMsCfg, sizeof(AcAsMsCfg), 0x01, 3, 1, 0);
    /* a composite parent that fills only the first interface of the
       answer: the others selected again at alternate 0 */
    MRealShape("umtab, only the first interface filled", UmtabCfg, sizeof(UmtabCfg), 0x02, 2, 1, 1);
    MRealShape("audio control 0, audio streaming 1, MIDIStreaming 2, only the first interface filled",
               AcAsMsCfg, sizeof(AcAsMsCfg), 0x01, 3, 1, 1);
}

/* A function PDO returning only AC0 cannot supply a MIDI interface.
   This is a diagnostic hypothesis for F5, not an observed bus answer. */
static void TestUmOneAcOnly(void)
{
    UCHAR ac[18];
    long base = Allocs;

    memcpy(ac, UmtabCfg, sizeof(ac));
    ac[2] = sizeof(ac); ac[4] = 1;
    BusReset(ac, sizeof(ac));
    memset(&W, 0, sizeof(W));
    CHECK(RdcuMdWgStart(&W, &MLower, NULL) == STATUS_NO_SUCH_DEVICE && W.Host == NULL,
          "UM-ONE AC-only answer: no MIDI interface");
    CHECK(ThAllGone() && Allocs == base, "UM-ONE AC-only answer: nothing left");
    RdcuMdWgStop(&W);
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcumdwtBody)
{
    long base;
    int rc;

    rc = RdcuClWxMain();
    printf("-- the MIDI front end's glue --\n");
    base = Allocs;
    ThReal = 1;
    TestStart();
    TestNotes();
    TestStates();
    TestPower();
    TestGone();
    TestStopGate();
    TestNoMidi();
    TestRealShapes();
    TestUmOneAcOnly();
    ThReal = 0;
    CHECK(Allocs == base && LocksHeld == 0 && DpcHead == NULL && ThAllGone(),
          "the whole run: no memory, lock, DPC or thread left");
    printf("rdcumdwt: %d checks, %d failures\n", Checks, Failures);
    return (rc != 0 || Failures != 0) ? 1 : 0;
}
