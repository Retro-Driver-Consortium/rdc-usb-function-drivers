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
 * Read here through the glue's own functions and the removal path's shared
 * file accounting:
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
 *   - the standalone VMM stop drains transfers and joins both threads
 *     while the interrupt clock is frozen;
 *   - shutdown with streams open in D3, then late power and destructor
 *     calls against the closed gate;
 *   - the standalone removal path's file accounting for a pending
 *     create, matching close and failed create, followed by the pin
 *     state changes, reset order, capture STOP before glue shutdown,
 *     and late capture read results;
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
#include "rdcumdfo.h"
/* The fake runs the closing slot read on one CPU. */
static LONG InterlockedCompareExchange(LONG *slot, LONG exchange, LONG compare)
{
    LONG old = *slot;
    if (old == compare) *slot = exchange;
    return old;
}
#include "rdcumdht.h"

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

static void MStart(BOOLEAN vmm)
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
    if (RdcuMdWgStart(&W, &MLower, values, vmm) != STATUS_SUCCESS) {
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
    MStart(FALSE);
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

    MStart(FALSE);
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
    ULONG t0, before;
    long base = Allocs;
    int aborts;

    MStart(FALSE);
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
    before = Md.OutLen;
    CHECK(RdcuMdWgWrite(&W, 0, NoteOn, 3, &used) == STATUS_SUCCESS && used == 3,
          "a reopened render stream accepts a new note after STOP");
    XLetRun(5);
    CHECK(Md.OutLen == before + 4 && memcmp(Md.Out + before, NoteOnPkt, 4) == 0,
          "reopened render sends the new note after cancelling the old transfer");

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

    MStart(FALSE);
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

static void ReenterMidiPower(RDCUCL_INST *inst, PVOID context)
{
    (void)inst;
    RdcuMdWgPower(&W, *(BOOLEAN *)context);
}

static void ReenterMidiState(RDCUCL_INST *inst, PVOID context)
{
    MSTATE *a = (MSTATE *)context;

    (void)inst;
    a->Result = RdcuMdWgState(&W, a->Capture, a->Port, a->Ks);
}

static NTSTATUS MReenterState(BOOLEAN capture, ULONG port, ULONG ks)
{
    MSTATE a;

    a.Capture = capture;
    a.Port = port;
    a.Ks = ks;
    a.Result = STATUS_UNSUCCESSFUL;
    CHECK(RdcuClWhCall(W.Host, ReenterMidiState, &a) == RDCUCL_OK,
          "MIDI state reentered on the turn owner");
    return a.Result;
}

static void ReenterMidiCycle(RDCUCL_INST *inst, PVOID context)
{
    (void)inst;
    (void)context;
    AllocFailAt = AllocSeen + 1;
    RdcuMdWgPower(&W, FALSE);
    CHECK(!W.Suspended, "MIDI power: failed Suspend post preserves state");
    AllocFailAt = 0;
    RdcuMdWgPower(&W, FALSE);
    CHECK(W.Suspended, "MIDI power: busy Suspend was posted");
    AllocFailAt = AllocSeen + 1;
    RdcuMdWgPower(&W, TRUE);
    CHECK(W.Suspended, "MIDI power: failed Resume post preserves state");
    AllocFailAt = 0;
    RdcuMdWgPower(&W, TRUE);
}

static void TestPostedResume(void)
{
    long base = Allocs;
    BOOLEAN on = TRUE;
    MSTATE run;
    int aborts;

    MStart(FALSE);
    MBindAll();
    RdcuMdWgPower(&W, FALSE);
    CHECK(RdcuClWhCall(W.Host, ReenterMidiPower, &on) == RDCUCL_OK,
          "MIDI power: D0 reentered on the turn owner");
    run.Capture = TRUE;
    run.Port = 0;
    run.Ks = RDCUMD_WG_KS_RUN;
    XCallerJoin(MStaterStart(&run));
    XLetRun(5);
    CHECK(run.Result == STATUS_SUCCESS && !W.Suspended && MKept(0x81) == RDCUMD_SLOTS,
          "MIDI power: posted Resume precedes RUN on another thread");
    aborts = Md.Aborts;
    (void)RdcuClWhCall(W.Host, ReenterMidiCycle, NULL);
    XCallerJoin(MStaterStart(&run));
    XLetRun(5);
    CHECK(Md.Aborts > aborts && !W.Suspended && MKept(0x81) == RDCUMD_SLOTS,
          "MIDI power: posted Suspend runs before posted Resume");
    RdcuMdWgStop(&W);
    CHECK(ThAllGone() && Allocs == base && Md.AbortsOffExec == 0,
          "MIDI power: nothing left");
}

static void TestPostedState(ULONG ks)
{
    MSTATE run;
    ULONG used = 0, before;
    long base = Allocs;
    int aborts;

    MStart(FALSE);
    MBindAll();
    (void)RdcuMdWgState(&W, FALSE, 0, RDCUMD_WG_KS_RUN);
    Md.HoldOut = 1;
    (void)RdcuMdWgWrite(&W, 0, NoteOn, 3, &used);
    XLetRun(5);
    CHECK(MKept(0x01) == 1, "MIDI state: one old OUT transfer in flight");
    before = Md.OutLen;
    aborts = Md.Aborts;
    AllocFailAt = AllocSeen + 1;
    CHECK(MReenterState(FALSE, 0, ks) == STATUS_INSUFFICIENT_RESOURCES &&
          MKept(0x01) == 1, "MIDI state: no memory leaves the old transfer in flight");
    AllocFailAt = 0;
    CHECK(MReenterState(FALSE, 0, RDCUMD_WG_KS_RUN) == STATUS_DEVICE_BUSY,
          "MIDI state: reentrant RUN reports busy");
    CHECK(MReenterState(FALSE, 0, ks) == STATUS_SUCCESS,
          "MIDI state: busy non-RUN state is accepted for posting");
    run.Capture = FALSE;
    run.Port = 0;
    run.Ks = RDCUMD_WG_KS_RUN;
    XCallerJoin(MStaterStart(&run));
    CHECK(run.Result == STATUS_SUCCESS && Md.Aborts > aborts && Md.AbortsOffExec == 0 &&
          MKept(0x01) == 0, "MIDI state: posted drain runs before the next RUN");
    Md.HoldOut = 0;
    XLetRun(5);
    CHECK(Md.OutLen == before, "MIDI state: RUN sends none of the old transfer");
    RdcuMdWgStop(&W);
    CHECK(ThAllGone() && Allocs == base, "MIDI state: nothing left");
}

static void TestGone(void)
{
    ULONG used = 0;
    long base = Allocs;

    MStart(FALSE);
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

static void TestFileOpens(void)
{
    MD_FILE_OPENS opens = { 0 }, otherDevice = { 0 };
    MD_FILE_OPEN pending = { 0 }, render = { 0 }, capture = { 0 };
    MD_FILE_OPEN filter = { 0 }, fallback = { 0 }, failed = { 0 };
    int pendingFile, renderFile, captureFile, filterFile, fallbackFile, failedFile;
    int captureThread, renderThread;

    capture.File = &captureFile;    /* The 98 SE trace never passed CaptureRequest. */
    render.File = &renderFile;
    render.Kind = MdCapturePin;    /* A matching callback overrides the name. */
    filter.File = &filterFile;
    MdFileCreateBegin(&opens, &capture, &captureThread);
    MdFileCreateBegin(&opens, &render, &renderThread);
    MdFileCreateBegin(&opens, &filter, &captureThread);
    CHECK(MdFileClose(&opens, &filterFile, NULL) == &filter,
          "cleanup can retire a file while its create dispatch is active");
    CHECK(MdFileStream(&opens, &captureThread, TRUE) == &filter && capture.Kind == MdUnknownFile,
          "a nested callback belongs to the inner create even during teardown");
    MdFileCreateEnd(&opens, &filter, TRUE);
    CHECK(MdFileStream(&otherDevice, &captureThread, TRUE) == NULL,
          "stream association is local to the FDO");
    CHECK(MdFileStream(&opens, &captureThread, TRUE) == &capture &&
          capture.Kind == MdCapturePin && !capture.Created,
          "capture callback matches the creator's file without a KS name");
    MdFileCreateEnd(&opens, &capture, TRUE);
    CHECK(MdFileStream(&opens, &captureThread, TRUE) == NULL,
          "an unrelated later callback cannot change a completed create");
    CHECK(MdFileStream(&opens, &renderThread, FALSE) == &render &&
          render.Kind == MdRenderPin, "render callback overrides the capture name");
    MdFileCreateEnd(&opens, &render, TRUE);

    filter.Kind = MdUnknownFile;
    MdFileOpen(&opens, &filter);
    MdFileRead(&filter, TRUE, TRUE);
    CHECK(filter.Kind == MdUnknownFile, "a pending read alone cannot identify a filter as a pin");
    fallback.File = &fallbackFile;
    fallback.Kind = MdUnknownPin;
    MdFileCreateBegin(&opens, &fallback, &captureThread);
    MdFileCreateEnd(&opens, &fallback, TRUE);
    pending.File = &pendingFile;
    pending.Kind = MdCapturePin;
    MdFileCreateBegin(&opens, &pending, &captureThread);
    MdFileCreateEnd(&opens, &pending, FALSE);
    CHECK(MdFileClaimReset(&opens, TRUE) == &capture && capture.Resetting,
          "removal resets the confirmed capture before a pin of unknown direction");
    CHECK(MdFileFind(&opens, &captureFile) == &capture,
          "cleanup can find the pin during reset");
    capture.Resetting = FALSE;
    CHECK(MdFileClose(&opens, &captureFile, NULL) == &capture,
          "teardown retires the pin after reset");
    CHECK(MdFileClaimReset(&opens, TRUE) == &fallback && fallback.Resetting,
          "a live pin with unknown direction receives the fallback reset");
    MdFileRead(&render, TRUE, FALSE);
    CHECK(MdFileClaimReset(&opens, TRUE) == NULL && opens.Head == &pending,
          "reset is tried once and skips render, filters and an unconfirmed replay");
    MdFileRead(&pending, TRUE, TRUE);
    CHECK(MdFileClaimReset(&opens, TRUE) == &pending && pending.Resetting,
          "a pending read confirms a name-identified capture replayed by PortCls");
    pending.Resetting = FALSE;
    CHECK(MdFileClose(&opens, NULL, &pending) == &pending && opens.Head == &fallback,
          "teardown retires only the replayed pin");

    failed.File = &failedFile;
    MdFileCreateBegin(&opens, &failed, &captureThread);
    CHECK(MdFileStream(&opens, &captureThread, TRUE) == &failed,
          "a stream can be created before the overall create fails");
    MdFileCreateEnd(&opens, &failed, FALSE);
    CHECK(MdFileClose(&opens, NULL, &failed) == &failed && opens.Head == &fallback &&
          MdFileClaimReset(&opens, TRUE) == NULL, "create failure leaves no reset candidate");
    CHECK(MdFileClose(&opens, &failedFile, NULL) == NULL && opens.Head == &fallback,
          "a later close cannot retire another open");
    CHECK(MdFileClose(&opens, &renderFile, NULL) == &render &&
          MdFileClose(&opens, &filterFile, NULL) == &filter &&
          MdFileClose(&opens, &fallbackFile, NULL) == &fallback && opens.Head == NULL,
          "all the remaining files retire by identity");

    pending.Kind = MdUnknownFile;
    pending.Created = pending.ResetTried = FALSE;
    MdFileCreateBegin(&opens, &pending, &captureThread);
    MdFileCreateEnd(&opens, &pending, FALSE);
    MdFileRead(&pending, FALSE, FALSE);
    CHECK(MdFileClaimReset(&opens, TRUE) == NULL, "an ordinary read does not identify an unknown file");
    MdFileRead(&pending, TRUE, FALSE);
    CHECK(MdFileClaimReset(&opens, TRUE) == &pending && pending.Kind == MdCapturePin,
          "a synchronous KS stream read confirms capture without a name or callback");
}

static void TestSharedFileOpens(void)
{
    MD_FILE_OPENS opens = { 0 };
    MD_FILE_OPEN wave = { 0 }, midi = { 0 }, render = { 0 }, unnamed = { 0 };
    int thread;

    CHECK(MdFileNamedPin(1, TRUE) == MdCapturePin && MdFileNamedPin(3, TRUE) == MdCapturePin &&
          MdFileNamedPin(2, TRUE) == MdCapturePin && MdFileNamedPin(2, FALSE) == MdUnknownPin,
          "shared: MIDI and WaveCyclic capture names, with WaveCyclic only on audio");
    CHECK(MdFileNamedPin(0, TRUE) == MdRenderPin && MdFileNamedPin(4, TRUE) == MdUnknownPin,
          "shared: a render name is distinct from an unclassified KS pin");
    CHECK(MdFileWake(FALSE, TRUE) && !MdFileWake(TRUE, TRUE) && !MdFileWake(FALSE, FALSE),
          "VMM removal requests D0 only when down without prior surprise");

    wave.Kind = MdFileNamedPin(2, TRUE);
    midi.Kind = MdFileNamedPin(3, TRUE);
    render.Kind = MdFileNamedPin(0, TRUE);
    unnamed.Kind = MdUnknownPin;
    MdFileCreateBegin(&opens, &wave, &thread);
    CHECK(MdFileStream(&opens, &thread, TRUE) == &wave, "shared: WaveCyclic matched at NewStream");
    wave.PinState = RDCUMD_WG_KS_RUN;
    MdFileCreateEnd(&opens, &wave, TRUE);
    MdFileCreateBegin(&opens, &midi, &thread);
    MdFileCreateEnd(&opens, &midi, FALSE);
    midi.PinState = MD_PIN_STATE_UNKNOWN;
    MdFileCreateBegin(&opens, &render, &thread);
    MdFileCreateEnd(&opens, &render, TRUE);
    MdFileCreateBegin(&opens, &unnamed, &thread);
    MdFileCreateEnd(&opens, &unnamed, TRUE);

    CHECK(MdFileClaimReset(&opens, FALSE) == &wave &&
          MdRemovePinStart(wave.PinState) == MdSetPause,
          "shared: WaveCyclic capture pauses before STOP even with render and MIDI files open");
    CHECK(MdFileClaimReset(&opens, FALSE) == NULL,
          "shared: no reset for render, unknown direction, or a pending MIDI create");
    MdFileRead(&midi, TRUE, TRUE);
    CHECK(MdFileClaimReset(&opens, FALSE) == &midi &&
          MdRemovePinStart(midi.PinState) == MdQueryState && MdFileClaimReset(&opens, FALSE) == NULL,
          "shared: accepted read confirms replayed MIDI capture and its state must be queried");
}

static void TestCaptureRemoveOrder(void)
{
    UCHAR buf[4] = { 0x55, 0x55, 0x55, 0x55 };
    ULONG used = 9;
    MD_REMOVE_STEP step;
    long base = Allocs;

    MStart(FALSE);
    MBindAll();
    CHECK(RdcuMdWgState(&W, TRUE, 0, RDCUMD_WG_KS_RUN) == STATUS_SUCCESS,
          "remove: the capture stream starts");
    XLetRun(5);
    CHECK(MIn(NoteOnPkt, 4), "remove: the device answers a capture packet");
    XLetRun(5);
    CHECK(Notes[1][0] != 0, "remove: capture has data queued");

    /* Exercise the shared pin step order and the glue calls made by
       the stream when PortCls handles the state requests. */
    RdcuMdWgStop(&W);
    CHECK(W.Host == NULL && MKept(0x81) == 0 && ThAllGone() && Allocs == base,
          "remove: glue shutdown drains capture before the pin pass");
    CHECK(RdcuMdWgRead(&W, 0, buf, sizeof(buf), &used) == STATUS_SUCCESS &&
          used == 0 && buf[0] == 0x55,
          "remove: a capture read succeeds with zero bytes after glue shutdown");

    step = MdRemovePinStart(RDCUMD_WG_KS_RUN);
    CHECK(step == MdSetPause &&
          RdcuMdWgState(&W, TRUE, 0, RDCUMD_WG_KS_PAUSE) == STATUS_SUCCESS,
          "remove: a running capture pin can PAUSE against the closed glue");
    step = MdRemovePinNext(step, MD_PIN_STATE_UNKNOWN);
    CHECK(step == MdSetStop &&
          RdcuMdWgState(&W, TRUE, 0, RDCUMD_WG_KS_STOP) == STATUS_SUCCESS,
          "remove: STOP follows PAUSE against the closed glue");
    step = MdRemovePinNext(step, MD_PIN_STATE_UNKNOWN);
    CHECK(step == MdResetBegin, "remove: STOP precedes reset begin");
    step = MdRemovePinNext(step, MD_PIN_STATE_UNKNOWN);
    CHECK(step == MdResetEnd, "remove: reset begin precedes reset end");
    step = MdRemovePinNext(step, MD_PIN_STATE_UNKNOWN);
    CHECK(step == MdPinDone, "remove: pin teardown can proceed after reset end");

    CHECK(MdRemovePinStart(RDCUMD_WG_KS_STOP) == MdResetBegin &&
          MdRemovePinStart(RDCUMD_WG_KS_PAUSE) == MdSetStop &&
          MdRemovePinStart(RDCUMD_WG_KS_ACQUIRE) == MdSetStop,
          "remove: stopped pins skip state requests and other idle pins go straight to STOP");
    CHECK(MdRemovePinStart(MD_PIN_STATE_UNKNOWN) == MdQueryState &&
          MdRemovePinNext(MdQueryState, RDCUMD_WG_KS_RUN) == MdSetPause &&
          MdRemovePinNext(MdQueryState, RDCUMD_WG_KS_STOP) == MdResetBegin &&
          MdRemovePinNext(MdQueryState, MD_PIN_STATE_UNKNOWN) == MdSetStop,
          "remove: query handles replayed pins and tries STOP if state is unavailable");
}

static void TestLateCloseAfterPowerDown(void)
{
    long base = Allocs;
    int aborts;
    UCHAR buf[4] = { 0x55, 0x55, 0x55, 0x55 };
    ULONG used = 9;

    MStart(FALSE);
    MBindAll();
    CHECK(RdcuMdWgState(&W, FALSE, 0, RDCUMD_WG_KS_RUN) == STATUS_SUCCESS &&
          RdcuMdWgState(&W, TRUE, 0, RDCUMD_WG_KS_RUN) == STATUS_SUCCESS,
          "remove in D3: both streams started");
    RdcuMdWgPower(&W, FALSE);
    CHECK(W.Suspended, "remove in D3: suspended with both streams open");
    RdcuMdWgStop(&W);
    aborts = Md.Aborts;
    CHECK(RdcuMdWgRead(&W, 0, buf, sizeof(buf), &used) == STATUS_SUCCESS &&
          used == 0 && buf[0] == 0x55,
          "remove in D3: capture reads succeed with zero bytes at the closed glue gate");

    RdcuMdWgPower(&W, TRUE);
    CHECK(RdcuMdWgState(&W, FALSE, 0, RDCUMD_WG_KS_STOP) == STATUS_SUCCESS &&
          RdcuMdWgState(&W, TRUE, 0, RDCUMD_WG_KS_STOP) == STATUS_SUCCESS,
          "remove in D3: late stream destruction can STOP both directions");
    CHECK(RdcuMdWgBind(&W, FALSE, 0, NULL, NULL) == STATUS_SUCCESS &&
          RdcuMdWgBind(&W, TRUE, 0, NULL, NULL) == STATUS_SUCCESS,
          "remove in D3: late miniport destruction can unbind both directions");
    CHECK(MKept(0x01) == 0 && MKept(0x81) == 0 && Md.Aborts == aborts && ThAllGone() && Allocs == base,
          "remove in D3: late calls left the stopped host and bus idle");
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

    MStart(FALSE);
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
    EarlyEventWait = 1;
    RdcuMdWgStop(&W);
    CHECK(!EarlyEventWait && a.Result == STATUS_SUCCESS && a.EndMs - t0 >= RDCUMD_OUT_MS,
          "early MIDI gate wait: shutdown waits for the user to leave");
    EarlyEventWait = 0;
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

static void MStopper(PVOID ctx)
{
    (void)ctx;
    RdcuMdWgStop(&W);
    (void)PsTerminateSystemThread(STATUS_SUCCESS);
}

static void TestEarlyUnbindWait(void)
{
    PVOID t;
    NTSTATUS s;
    KIRQL irql;

    MStart(FALSE);
    MBindAll();
    /* The stop closed admission and still owes the unbind. Let its
       thread finish the stop while the caller is waiting. */
    KeAcquireSpinLock(&W.Lock, &irql);
    W.Open = FALSE;
    KeReleaseSpinLock(&W.Lock, irql);
    t = MThreadStart(MStopper, NULL);
    EarlyEventWait = 1;
    s = RdcuMdWgBind(&W, TRUE, 0, NULL, NULL);
    CHECK(!EarlyEventWait && s == STATUS_SUCCESS && Signalled(&W.Unbound, 0),
          "early MIDI gate wait: unbind waits for notifications to be removed");
    EarlyEventWait = 0;
    (void)KeWaitForSingleObject(t, 0, 0, FALSE, NULL);
    ObDereferenceObject(t);
}

static void TestVmmClosing(void)
{
    LONG slot = 2;
    ULONGLONG start = Now;
    int delays = Delays;

    FrozenInterruptClock = 1;
    ForbidClockReads = 1;
    MdWaitClosing(&slot, 2);
    CHECK(slot == 2 && Delays - delays == 200 && LastDelay == -100000 &&
          Now - start == 2000 * 10000UL,
          "VMM reopen: a slot still closing waits 200 relative delays without a clock read");
    slot = 0;
    start = Now;
    delays = Delays;
    MdWaitClosing(&slot, 2);
    CHECK(Now == start && Delays == delays,
          "VMM reopen: an already closed slot needs no wait");
    ForbidClockReads = 0;
    FrozenInterruptClock = 0;
}

static void VmmCloser(PVOID ctx)
{
    LONG *slot = (LONG *)ctx;

    *slot = 0;
    (void)PsTerminateSystemThread(STATUS_SUCCESS);
}

static void TestVmmClosingYields(void)
{
    LONG slot = 2;
    int delays = Delays;
    PVOID closer = MThreadStart(VmmCloser, &slot);

    FrozenInterruptClock = 1;
    ForbidClockReads = 1;
    MdWaitClosing(&slot, 2);
    CHECK(InterlockedCompareExchange(&slot, 1, 0) == 0 && Delays - delays == 1,
          "VMM reopen: the first delay lets the queued closer free the slot for the opener");
    ForbidClockReads = 0;
    FrozenInterruptClock = 0;
    (void)KeWaitForSingleObject(closer, 0, 0, FALSE, NULL);
    ObDereferenceObject(closer);
}

static void TestVmmStop(void)
{
    long base = Allocs;
    int delays;
    ULONG waits;
    ULONGLONG start;

    Wdm98 = 1;
    MStart(TRUE);
    XLetRun(5);
    CHECK(MKept(0x81) == RDCUMD_SLOTS, "VMM: IN transfers pending at stop");
    waits = TimerObjectWaits;
    start = Now;
    CHECK(RdcuClSleep(W.Host, 30) == RDCUCL_WAIT_ELAPSED &&
          Now - start == 30 * 10000UL && TimerObjectWaits == waits + 1,
          "VMM: a normal bounded sleep uses the kernel timer");
    delays = Delays;
    Bus.IgnoreAborts = 2;
    NoTimedWaits = 1;
    RdcuMdWgStop(&W);
    NoTimedWaits = 0;
    Wdm98 = 0;
    CHECK(Delays == delays && Bus.IgnoreAborts == 0 && Bus.PendCount == 0,
          "VMM: retries the drain and joins without timed waits");
    CHECK(!W.Open && W.Host == NULL && ThAllGone() && Allocs == base,
          "VMM: stopped with nothing left");
}

/* A device with no MIDI interface: the start refused, nothing left. */
static void TestNoMidi(void)
{
    long base = Allocs;

    BusReset(CfgFull, sizeof(CfgFull));
    memset(&W, 0, sizeof(W));
    CHECK(RdcuMdWgStart(&W, &MLower, NULL, FALSE) == STATUS_NO_SUCH_DEVICE && W.Host == NULL, "no MIDI interface: refused");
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
    CHECK(RdcuMdWgStart(&W, &MLower, NULL, FALSE) == STATUS_SUCCESS && W.Host != NULL, text);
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
    CHECK(RdcuMdWgStart(&W, &MLower, NULL, FALSE) == STATUS_NO_SUCH_DEVICE && W.Host == NULL,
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
    TestPostedResume();
    TestPostedState(RDCUMD_WG_KS_STOP);
    TestPostedState(RDCUMD_WG_KS_PAUSE);
    TestPostedState(RDCUMD_WG_KS_ACQUIRE);
    TestGone();
    TestFileOpens();
    TestSharedFileOpens();
    TestCaptureRemoveOrder();
    TestRemoveHold();
    TestLateCloseAfterPowerDown();
    TestStopGate();
    TestEarlyUnbindWait();
    TestVmmClosing();
    TestVmmClosingYields();
    TestVmmStop();
    TestNoMidi();
    TestRealShapes();
    TestUmOneAcOnly();
    ThReal = 0;
    CHECK(Allocs == base && LocksHeld == 0 && DpcHead == NULL && ThAllGone(),
          "the whole run: no memory, lock, DPC or thread left");
    printf("rdcumdwt: %d checks, %d failures\n", Checks, Failures);
    return (rc != 0 || Failures != 0) ? 1 : 0;
}
