/*
 * rdcuaufw.c - the host test of the PortCls front end's glue
 * (src/class/audio/rdcuauwg.c; design record 0043, section 12.10): the
 * glue, the audio core's class table and stream engine, the WDM host and
 * the URB adapter (src/adapt) together, on the test's own small kernel and
 * fake bus (tests/host/rdcuclwx.c, which this file includes, as rdcumdwt.c
 * does), with the host's threads made (rdcuclwx.c, "Threads": threads of
 * the build host, one running at a time). The bus below the adapter is a
 * full-speed USB Audio 1.0 function of this file's: an adaptive OUT
 * alternate (endpoint 0x01, with its Sampling Frequency control) and an
 * asynchronous IN one (0x82), each two channels of 16 bits at 48 kHz, 200
 * bytes; the bus keeps every isochronous transfer until the test ends it.
 *
 * Read here, each through the glue's own functions, as the PortCls file
 * calls them: the start (the formats learned on the executor, a setting
 * passed, a function with no audio refused); a RUN, its transfers filled
 * from the ring at the fetch cursor, which is the position,
 * the notifications, a notification that reads the position with no lock
 * of the glue's held; leaving RUN (the position kept) and a RUN again; a
 * start frame refused and the resync's pass of every transfer, wrapping
 * into bytes taken before and sent as silence; the core's end told
 * before RUN publishes the stream, kept, the next RUN reaching the core; capture's writes and notifications; the ring
 * taken away while a callback is inside its notification (the taking
 * away waits for it) and the callbacks after it touching nothing; a ring
 * too small for the engine's queue refused with nothing sent; a suspend
 * and a resume; the device gone; the stop and every call at the closed
 * gate; no memory, thread, lock or DPC left.
 *
 * Not read: PortCls and KS (rdcuauwd.cpp is read by its build alone), two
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

#include "rdcuaufn.h"
#include "rdcuauwg.h"
#define RDCUMD_SHARED_AUDIO
#include "rdcumdht.h"
#undef RDCUMD_SHARED_AUDIO

/* ------------------------------------------------------------------ */
/* The device                                                         */
/* ------------------------------------------------------------------ */

static const UCHAR ACfg[] = {
    9, 2, 174, 0, 3, 1, 0, 0x80, 50,
    /* AudioControl */ 9, 4, 0, 0, 0, 1, 1, 0, 0,
    /* header 1.00, 52 bytes, interfaces 1 and 2 */ 10, 0x24, 1, 0x00, 0x01, 52, 0, 2, 1, 2,
    /* input terminal 1, USB streaming */ 12, 0x24, 2, 1, 0x01, 0x01, 0, 2, 3, 0, 0, 0,
    /* output terminal 2, speaker */ 9, 0x24, 3, 2, 0x01, 0x03, 0, 1, 0,
    /* input terminal 3, microphone */ 12, 0x24, 2, 3, 0x01, 0x02, 0, 2, 3, 0, 0, 0,
    /* output terminal 4, USB streaming */ 9, 0x24, 3, 4, 0x01, 0x01, 0, 3, 0,
    /* playback */ 9, 4, 1, 0, 0, 1, 2, 0, 0,
    9, 4, 1, 1, 1, 1, 2, 0, 0,
    7, 0x24, 1, 1, 1, 1, 0,
    11, 0x24, 2, 1, 2, 2, 16, 1, 0x80, 0xBB, 0x00,
    9, 5, 0x01, 0x09, 200, 0, 1, 0, 0,
    7, 0x25, 1, 0x01, 0, 0, 0,
    /* capture */ 9, 4, 2, 0, 0, 1, 2, 0, 0,
    9, 4, 2, 1, 1, 1, 2, 0, 0,
    7, 0x24, 1, 4, 1, 1, 0,
    11, 0x24, 2, 1, 2, 2, 16, 1, 0x80, 0xBB, 0x00,
    9, 5, 0x82, 0x05, 200, 0, 1, 0, 0,
    7, 0x25, 1, 0x00, 0, 0, 0
};

/* One packet of 1 ms at 48 kHz, two channels of 16 bits. */
#define A_PACKET    192UL
/* Packets of one transfer at full speed (rdcuaupl.h, RdcuUacPlanQueue). */
#define A_PACKETS   4UL

static int AKept(UCHAR addr)
{
    int i, n = 0;

    for (i = 0; i < Bus.PendCount; i++) {
        if (BusPipeOf(Bus.Pend[i].Urb) == BusHandle(1, addr)) {
            n++;
        }
    }
    return n;
}

/* The device ends the first transfer it keeps on addr: every packet run,
   an IN one carrying len bytes of fill. 1 when there was one. */
static int AEnd(UCHAR addr, ULONG len, UCHAR fill)
{
    int i = BusOn(BusHandle(1, addr));
    PURB u;
    ULONG k;

    if (i < 0) {
        return 0;
    }
    u = Bus.Pend[i].Urb;
    for (k = 0; k < u->UrbIsochronousTransfer.NumberOfPackets; k++) {
        u->UrbIsochronousTransfer.IsoPacket[k].Status = USBD_STATUS_SUCCESS;
        if (addr & 0x80) {
            u->UrbIsochronousTransfer.IsoPacket[k].Length = len;
            memset((PUCHAR)u->UrbIsochronousTransfer.TransferBuffer + u->UrbIsochronousTransfer.IsoPacket[k].Offset,
                   fill, len);
        }
    }
    BusEnd(i, USBD_STATUS_SUCCESS, STATUS_SUCCESS, 0);
    return 1;
}

/* ------------------------------------------------------------------ */
/* The front end's side                                               */
/* ------------------------------------------------------------------ */

static RDCUAU_WG W;
static RDCUAU_WG_RING Ring[2];
static UCHAR Buf[2][32768];
static int Notes[2];
static int NoteLocked;          /* a notification asked with a lock held */
static ULONG NotePos[2];        /* the position read from inside the notification */
static int Block;               /* the next notification waits for Unblock */
static int Blocked;
static KEVENT Unblock;

static void ANotify(PVOID context)
{
    RDCUAU_WG_RING *r = (RDCUAU_WG_RING *)context;
    int k = r == &Ring[1] ? 1 : 0;
    KIRQL irql;

    if (LocksHeld != 0) {
        NoteLocked++;
    }
    /* PortCls reads the position from inside its notification */
    KeAcquireSpinLock(&r->Lock, &irql);
    NotePos[k] = RdcuAuFeRingPosition(&r->Ring, (ULONG)k);
    KeReleaseSpinLock(&r->Lock, irql);
    Notes[k]++;
    if (Block) {
        Block = 0;
        Blocked = 1;
        (void)KeWaitForSingleObject(&Unblock, 0, 0, FALSE, NULL);
        Blocked = 2;
    }
}

/* A ring of size bytes for capture or playback at 48 kHz, 4 bytes a frame,
   published to the glue. */
static void APublish(BOOLEAN capture, ULONG size)
{
    RDCUAU_WG_RING *r = &Ring[capture ? 1 : 0];
    ULONG i;

    memset(r, 0, sizeof(*r));
    KeInitializeSpinLock(&r->Lock);
    for (i = 0; i < size; i++) {
        Buf[capture ? 1 : 0][i] = (UCHAR)(i + 1);
    }
    r->Buffer = Buf[capture ? 1 : 0];
    RdcuAuFeRingInit(&r->Ring, size, 4, 48000);
    r->Notify = ANotify;
    r->NotifyContext = r;
    RdcuAuWgPublish(&W, capture, r);
}

static void APcm(RDCUAU_FE_PCM *p)
{
    p->Channels = 2;
    p->Bits = 16;
    p->Container = 16;
    p->Rate = 48000;
    p->BlockAlign = 4;
    p->BytesPerSecond = 192000;
    p->Mask = RDCUAU_FE_NO_MASK;
}

static ULONG APos(BOOLEAN capture)
{
    RDCUAU_WG_RING *r = &Ring[capture ? 1 : 0];
    KIRQL irql;
    ULONG p;

    KeAcquireSpinLock(&r->Lock, &irql);
    p = RdcuAuFeRingPosition(&r->Ring, capture);
    KeReleaseSpinLock(&r->Lock, irql);
    return p;
}

static void AStart(const ULONG *values)
{
    BusReset(ACfg, sizeof(ACfg));
    memset(&W, 0, sizeof(W));
    memset(Notes, 0, sizeof(Notes));
    NoteLocked = 0;
    Block = 0;
    Blocked = 0;
    KeInitializeEvent(&Unblock, NotificationEvent, FALSE);
    if (RdcuAuWgStart(&W, &Lower, values, FALSE) != STATUS_SUCCESS) {
        Fatal("AStart: the glue's start");
    }
}

/* A thread of the test's: a ring taken away. */
static ULONG TakenMs;

static void ATaker(PVOID ctx)
{
    RdcuAuWgPublish(&W, (BOOLEAN)(ctx != NULL), NULL);
    TakenMs = RdcuClClockMs();
    (void)PsTerminateSystemThread(STATUS_SUCCESS);
}

static PVOID AThread(PKSTART_ROUTINE routine, PVOID ctx)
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

static void TestStart(void)
{
    const RDCUAU_FE_DIR *d;
    ULONG values[RDCUAU_FN_SETTINGS];
    long base = Allocs;

    ThreadsMade = 0;
    AStart(NULL);
    CHECK(ThreadsMade == 2 && W.Host != NULL && W.Info.Version == 1, "start: the table attached on the host's threads");
    d = RdcuAuWgFormats(&W, FALSE);
    CHECK(d->Count == 1 && d->Terminal == 1 && d->RateCount[0] == 1 && d->Rate[0][0] == 48000 && d->Ranges == 1,
          "start: playback's format learned on the executor");
    d = RdcuAuWgFormats(&W, TRUE);
    CHECK(d->Count == 1 && d->Terminal == 4 && d->Capture == 1, "start: capture's format");
    CHECK(RdcuAuWgQueueMs(&W) == 32, "start: the queue's default");
    RdcuAuWgStop(&W);
    CHECK(W.Host == NULL && ThAllGone() && Allocs == base, "stop: nothing left");
    RdcuAuWgStop(&W);
    CHECK(W.Host == NULL, "a second stop: nothing");

    values[RDCUAU_CL_SET_QUEUE_MS] = 64;
    values[RDCUAU_CL_SET_LOSS] = 0;
    values[RDCUAU_CL_SET_GROW] = 0;
    values[RDCUAU_CL_SET_HOLD_MS] = 200;
    values[RDCUAU_CL_SET_RELEASE_MS] = 2000;
    values[RDCUAU_FN_SET_MIDI_BASE] = 0;
    AStart(values);
    CHECK(RdcuAuWgQueueMs(&W) == 64, "start: a setting passed and read");
    RdcuAuWgStop(&W);

    BusReset(CfgFull, sizeof(CfgFull));
    memset(&W, 0, sizeof(W));
    CHECK(RdcuAuWgStart(&W, &Lower, NULL, FALSE) == STATUS_NO_SUCH_DEVICE && W.Host == NULL, "start: no audio function refused");
    CHECK(ThAllGone() && Allocs == base, "start refused: nothing left");
}

static void ReenterHaltNoMemory(RDCUCL_INST *inst, PVOID context)
{
    ULONG stream = W.Dir[0].Stream;

    (void)inst;
    (void)context;
    AllocFailAt = AllocSeen + 1;
    RdcuAuWgHalt(&W, FALSE);
    AllocFailAt = 0;
    CHECK(W.Dir[0].Running && W.Dir[0].Stream == stream && W.Dir[0].Ended,
          "reentrant halt: no memory marks the old stream ended");
}

static void ReenterPlay(RDCUCL_INST *inst, PVOID context)
{
    ULONG stream = W.Dir[0].Stream;
    RDCUAU_FE_WIRE wire = W.Dir[0].Wire;
    RDCUAU_FE_PCM *pcm = (RDCUAU_FE_PCM *)context;
    RDCUAU_FE_PCM second = *pcm;
    RDCUAU_FE_DIR *formats = &W.Dir[0].Formats;

    (void)inst;
    W.Dir[0].Ended = TRUE;
    CHECK(RdcuAuWgRun(&W, FALSE, pcm) == STATUS_DEVICE_BUSY &&
          W.Dir[0].Running && W.Dir[0].Stream == stream && W.Dir[0].Ended,
          "reentrant restart: a refused stop preserves the ended stream");
    W.Dir[0].Ended = FALSE;
    CHECK(AEnd(0x01, 0, 0), "reentrant halt: completion asks for a refill");
    RdcuAuWgHalt(&W, FALSE);
    CHECK(!W.Dir[0].Running, "reentrant halt: a posted stop marks the stream stopped");
    /* Offer a second format with a different ring frame for the same wire. */
    formats->Format[1] = formats->Format[0];
    formats->Format[1].Subslot = 4;
    formats->RateCount[1] = 1;
    formats->Rate[1][0] = pcm->Rate;
    formats->Count = 2;
    second.Container = 32;
    second.BlockAlign = 8;
    second.BytesPerSecond = second.Rate * second.BlockAlign;
    W.Dir[0].Ended = TRUE;
    W.Dir[0].Why = RDCUCL_E_CANCELLED;
    CHECK(RdcuAuWgRun(&W, FALSE, &second) == STATUS_DEVICE_BUSY,
          "reentrant halt: RUN answers busy before the posted stop");
    CHECK(memcmp(&W.Dir[0].Wire, &wire, sizeof(wire)) == 0 &&
          W.Dir[0].Ended && W.Dir[0].Why == RDCUCL_E_CANCELLED,
          "reentrant halt: busy RUN leaves the old callback state");
}

static void TestPlay(void)
{
    RDCUAU_FE_PCM p;
    ULONG fill, bytes;
    long base = Allocs;
    int aborts;

    AStart(NULL);
    CHECK(!RdcuAuWgMidiRemoval(&W), "audio-only: surprise removal keeps the PortCls rule");
    APcm(&p);
    CHECK(RdcuAuWgRun(&W, FALSE, &p) == STATUS_INVALID_DEVICE_REQUEST, "RUN: no ring published refused");
    APublish(FALSE, 24064);
    CHECK(RdcuAuWgRun(&W, FALSE, &p) == STATUS_SUCCESS && W.Dir[0].Running, "RUN: started on the executor");
    XLetRun(5);
    fill = Ring[0].Ring.Filled;
    CHECK(AKept(0x01) == 8 && fill == 8 * A_PACKETS * A_PACKET && APos(FALSE) == fill,
          "RUN: eight transfers filled at the fetch cursor, which is the position");
    CHECK(Buf[0][0] == 0 && Buf[0][fill - 1] == 0 && Buf[0][fill] == (UCHAR)(fill + 1),
          "RUN: the bytes taken cleared in the ring");
    CHECK(RdcuAuWgRun(&W, FALSE, &p) == STATUS_SUCCESS && AKept(0x01) == 8, "RUN again: nothing more");
    (void)RdcuAuFeRingNotify(&Ring[0].Ring, 48000, 1, &bytes);
    CHECK(AEnd(0x01, 0, 0), "the device runs a transfer");
    XLetRun(5);
    CHECK(Ring[0].Ring.Completed == A_PACKETS * A_PACKET && Notes[0] >= 1 && NotePos[0] == fill && NoteLocked == 0,
          "a completion: counted, a notification with no lock held, reading the position");
    CHECK(AKept(0x01) == 8 && APos(FALSE) == fill + A_PACKETS * A_PACKET, "a completion: the transfer filled and sent again, the position on");
    /* two back at once: one pass refills both */
    (void)AEnd(0x01, 0, 0);
    (void)AEnd(0x01, 0, 0);
    XLetRun(5);
    CHECK(AKept(0x01) == 8 && APos(FALSE) == fill + 3 * A_PACKETS * A_PACKET && Ring[0].Ring.Completed == 3 * A_PACKETS * A_PACKET,
          "two completions in one pass: both refilled, the position on by both");
    aborts = Bus.Aborts;
    RdcuAuWgHalt(&W, FALSE);
    CHECK(!W.Dir[0].Running && Bus.Aborts > aborts && AKept(0x01) == 0 && APos(FALSE) == fill + 3 * A_PACKETS * A_PACKET,
          "leaving RUN: the transfers ended, the position kept at the fetch cursor");
    fill = Ring[0].Ring.Filled;
    CHECK(RdcuAuWgRun(&W, FALSE, &p) == STATUS_SUCCESS, "RUN after a pause");
    XLetRun(5);
    CHECK(AKept(0x01) == 8 && Ring[0].Ring.Filled == fill + 8 * A_PACKETS * A_PACKET, "RUN after a pause: filled on from the cursor");
    fill = Ring[0].Ring.Filled;
    aborts = Bus.Aborts;
    CHECK(RdcuClWhCall(W.Host, ReenterPlay, &p) == RDCUCL_OK,
          "reentrant stream changes exercised on the turn owner");
    XLetRun(5);
    CHECK(AKept(0x01) == 0 && Bus.Aborts > aborts && Ring[0].Ring.Filled == fill,
          "reentrant halt: posted stop prevents another refill after the turn");
    {
        RDCUAU_FE_PCM second = p;
        RDCUAU_FE_WIRE wire = W.Dir[0].Wire;
        RDCUAU_FE_DIR *formats = &W.Dir[0].Formats;

        second.Container = 32;
        second.BlockAlign = 8;
        second.BytesPerSecond = second.Rate * second.BlockAlign;
        /* The glue offers the second format, but the device has no such wire format. */
        formats->Format[1].WireSubslot = 4;
        formats->Format[1].WireBits = 32;
        CHECK(RdcuAuWgRun(&W, FALSE, &second) == STATUS_NOT_SUPPORTED &&
              memcmp(&W.Dir[0].Wire, &wire, sizeof(wire)) == 0 &&
              W.Dir[0].Ended && W.Dir[0].Why == RDCUCL_E_CANCELLED,
              "RUN refused by the core: old callback state restored");
        formats->Format[1].WireSubslot = formats->Format[0].WireSubslot;
        formats->Format[1].WireBits = formats->Format[0].WireBits;
        CHECK(RdcuAuWgRun(&W, FALSE, &second) == STATUS_SUCCESS && W.Dir[0].Running &&
              !W.Dir[0].Ended && W.Dir[0].Why == RDCUCL_OK && W.Dir[0].Wire.RingFrame == second.BlockAlign,
              "RUN after a posted halt: starts the next stream with its new format");
        formats->Count = 1;
    }
    XLetRun(5);
    CHECK(AKept(0x01) == 8, "RUN after a posted halt: the new transfers are in flight");
    aborts = Bus.Aborts;
    CHECK(RdcuClWhCall(W.Host, ReenterHaltNoMemory, NULL) == RDCUCL_OK,
          "reentrant halt: allocation failure exercised on the turn owner");
    CHECK(RdcuAuWgRun(&W, FALSE, &p) == STATUS_SUCCESS && Bus.Aborts > aborts &&
          W.Dir[0].Running && !W.Dir[0].Ended && W.Dir[0].Wire.RingFrame == p.BlockAlign,
          "RUN after a failed halt post: stops the old stream and starts the other format");
    XLetRun(5);
    CHECK(AKept(0x01) == 8, "RUN after a failed halt post: the new transfers are in flight");
    RdcuAuWgHalt(&W, FALSE);
    p.Rate = 44100;
    p.BytesPerSecond = 176400;
    CHECK(RdcuAuWgRun(&W, FALSE, &p) == STATUS_NOT_SUPPORTED, "RUN: a rate the format does not run at refused");
    RdcuAuWgPublish(&W, FALSE, NULL);
    RdcuAuWgStop(&W);
    CHECK(ThAllGone() && Allocs == base && LocksHeld == 0, "stopped: nothing left");
}

/* A start frame refused: the engine's resync submits every transfer again
   in one pass once all are back, each filled at the fetch cursor; with a
   ring of ten transfers the pass wraps into bytes taken before, and those
   PortCls has not written again go out as the silence they were cleared to
   (record 0043, section 12.5). */
#define A_XFER      (A_PACKETS * A_PACKET)
#define A_RING10    (10 * A_XFER)

static void TestResync(void)
{
    RDCUAU_FE_PCM p;
    ULONG fill, at, off;
    long base = Allocs;
    int i, k, n, bad, frames;
    PUCHAR b;
    UCHAR want;

    AStart(NULL);
    APcm(&p);
    APublish(FALSE, A_RING10);
    CHECK(RdcuAuWgRun(&W, FALSE, &p) == STATUS_SUCCESS, "resync: RUN");
    XLetRun(5);
    fill = Ring[0].Ring.Filled;
    CHECK(AKept(0x01) == 8 && fill == 8 * A_XFER && APos(FALSE) == fill, "resync: eight transfers filled");
    /* PortCls writes one transfer's worth past the ring's end again */
    for (at = 0; at < A_XFER; at++) {
        Buf[0][at] = 0x5A;
    }
    frames = Bus.FrameReqs;
    i = BusOn(BusHandle(1, 0x01));
    CHECK(i >= 0, "resync: a transfer kept");
    if (i >= 0) {
        BusEnd(i, USBD_STATUS_BAD_START_FRAME, STATUS_UNSUCCESSFUL, 0);
    }
    XLetRun(5);
    CHECK(AKept(0x01) == 7 && APos(FALSE) == fill, "resync: the refused transfer held, nothing filled");
    for (n = 0; n < 7; n++) {
        (void)AEnd(0x01, 0, 0);
    }
    XLetRun(5);
    CHECK(Bus.FrameReqs > frames, "resync: the frame read once every transfer is back");
    CHECK(AKept(0x01) == 8 && APos(FALSE) == (fill + 8 * A_XFER) % A_RING10,
          "resync: every transfer submitted again in one pass, the fetch cursor on by all of them, wrapped");
    /* in submission order: two transfers PortCls wrote before the start,
       the one it wrote again, five taken before and not written: silence */
    k = 0;
    bad = 0;
    for (i = 0; i < Bus.PendCount; i++) {
        if (BusPipeOf(Bus.Pend[i].Urb) != BusHandle(1, 0x01)) {
            continue;
        }
        b = (PUCHAR)Bus.Pend[i].Urb->UrbIsochronousTransfer.TransferBuffer;
        off = (fill + (ULONG)k * A_XFER) % A_RING10;
        for (at = 0; at < A_XFER; at++) {
            want = (UCHAR)(k < 2 ? (UCHAR)(off + at + 1) : k == 2 ? 0x5A : 0);
            if (b == NULL || b[at] != want) {
                bad++;
                break;
            }
        }
        k++;
    }
    CHECK(k == 8 && bad == 0, "resync: the pass wraps; the bytes not written again since taken sent as silence");
    RdcuAuWgHalt(&W, FALSE);
    RdcuAuWgPublish(&W, FALSE, NULL);
    RdcuAuWgStop(&W);
    CHECK(ThAllGone() && Allocs == base && LocksHeld == 0, "resync: stopped, nothing left");
}

/* The core's end told on the executor after the start's work and before
   the RUN caller publishes the stream: the device gone at once, every
   transfer ended as it is submitted. The end and its reason survive the
   publication, and the next RUN reaches the core rather than answering
   success at once. */
static void TestEndAtStart(void)
{
    RDCUAU_FE_PCM p;
    long base = Allocs;
    NTSTATUS nt;
    int submits;

    AStart(NULL);
    APcm(&p);
    APublish(FALSE, 24064);
    Bus.EndAtOnce = 1;
    Bus.AtOnceUsbd = USBD_STATUS_DEV_NOT_RESPONDING;
    Bus.AtOnceNt = STATUS_DEVICE_NOT_CONNECTED;
    nt = RdcuAuWgRun(&W, FALSE, &p);
    CHECK(nt == STATUS_SUCCESS && W.Dir[0].Running, "end at the start: RUN answered, the stream published");
    CHECK(W.Dir[0].Ended && W.Dir[0].Why == RDCUCL_E_GONE, "end at the start: the end and its reason kept by the publication");
    XLetRun(5);
    submits = Bus.Submits;
    nt = RdcuAuWgRun(&W, FALSE, &p);
    CHECK(nt != STATUS_SUCCESS || Bus.Submits != submits, "end at the start: the next RUN reaches the core");
    Bus.EndAtOnce = 0;
    RdcuAuWgHalt(&W, FALSE);
    RdcuAuWgPublish(&W, FALSE, NULL);
    RdcuAuWgStop(&W);
    CHECK(ThAllGone() && Allocs == base && LocksHeld == 0, "end at the start: stopped, nothing left");
}

static void TestCapture(void)
{
    RDCUAU_FE_PCM p;
    ULONG bytes;
    long base = Allocs;

    AStart(NULL);
    APcm(&p);
    APublish(TRUE, 24064);
    (void)RdcuAuFeRingNotify(&Ring[1].Ring, 48000, 1, &bytes);
    CHECK(RdcuAuWgRun(&W, TRUE, &p) == STATUS_SUCCESS, "capture RUN");
    XLetRun(5);
    CHECK(AKept(0x82) == 8 && APos(TRUE) == 0, "capture: its transfers kept by the device");
    CHECK(AEnd(0x82, A_PACKET, 0x33), "the device answers a capture transfer");
    XLetRun(5);
    CHECK(APos(TRUE) == A_PACKETS * A_PACKET && Buf[1][0] == 0x33 && Buf[1][A_PACKETS * A_PACKET - 1] == 0x33 &&
          Notes[1] >= 1 && NoteLocked == 0, "capture: whole frames into the ring at the position, a notification");
    RdcuAuWgHalt(&W, TRUE);
    CHECK(APos(TRUE) == A_PACKETS * A_PACKET && AKept(0x82) == 0, "capture: leaving RUN keeps its position");
    RdcuAuWgPublish(&W, TRUE, NULL);
    RdcuAuWgStop(&W);
    CHECK(ThAllGone() && Allocs == base, "stopped: nothing left");
}

/* The ring taken away while a callback is inside its notification: the
   taking away waits for it; the callbacks after it touch no ring. */
static void TestTakeAway(void)
{
    RDCUAU_FE_PCM p;
    RDCUAU_FE_RING was;
    ULONG bytes, t0;
    PVOID t;
    long base = Allocs;

    AStart(NULL);
    APcm(&p);
    APublish(FALSE, 24064);
    (void)RdcuAuFeRingNotify(&Ring[0].Ring, 48000, 1, &bytes);
    (void)RdcuAuWgRun(&W, FALSE, &p);
    XLetRun(5);
    Block = 1;
    (void)AEnd(0x01, 0, 0);
    XLetRun(5);
    CHECK(Blocked == 1, "a notification waiting inside the callback");
    TakenMs = 0;
    t0 = RdcuClClockMs();
    t = AThread(ATaker, NULL);
    XLetRun(20);
    CHECK(TakenMs == 0 && W.Dir[0].Ring == NULL && W.Dir[0].Calls == 1, "the taking away waits for the callback inside");
    KeSetEvent(&Unblock, 0, FALSE);
    (void)KeWaitForSingleObject(t, 0, 0, FALSE, NULL);
    ObDereferenceObject(t);
    CHECK(Blocked == 2 && TakenMs >= t0 + 20 && W.Dir[0].Calls == 0, "the taking away returned once the callback left");
    was = Ring[0].Ring;
    (void)AEnd(0x01, 0, 0);
    (void)AEnd(0x01, 0, 0);
    XLetRun(5);
    CHECK(memcmp(&was, &Ring[0].Ring, sizeof(was)) == 0 && AKept(0x01) == 8,
          "after it: Fill and Progress touch no ring, the stream runs on silence");
    /* the device gone, every transfer ended so: Ended with no ring */
    {
        int i;

        CHECK(BusOn(BusHandle(1, 0x01)) >= 0, "transfers to end");
        while ((i = BusOn(BusHandle(1, 0x01))) >= 0) {
            BusEnd(i, USBD_STATUS_DEV_NOT_RESPONDING, STATUS_DEVICE_NOT_CONNECTED, 0);
        }
    }
    XLetRun(20);
    CHECK(W.Dir[0].Ended && memcmp(&was, &Ring[0].Ring, sizeof(was)) == 0, "gone: Ended told, no ring touched");
    APublish(FALSE, 24064);
    CHECK(RdcuAuWgRun(&W, FALSE, &p) == STATUS_DEVICE_NOT_READY, "gone: RUN refused");
    RdcuAuWgHalt(&W, FALSE);
    RdcuAuWgPublish(&W, FALSE, NULL);
    RdcuAuWgStop(&W);
    CHECK(ThAllGone() && Allocs == base, "stopped: nothing left");
}

static void AUnblocker(PVOID ctx)
{
    (void)ctx;
    KeSetEvent(&Unblock, 0, FALSE);
    (void)PsTerminateSystemThread(STATUS_SUCCESS);
}

/* Capture's ring taken away while its Data is inside the notification:
   the taking away waits; later capture transfers touch no ring. */
static void TestCaptureTakeAway(void)
{
    RDCUAU_FE_PCM p;
    RDCUAU_FE_RING was;
    ULONG bytes;
    PVOID t;
    long base = Allocs;

    AStart(NULL);
    APcm(&p);
    APublish(TRUE, 24064);
    (void)RdcuAuFeRingNotify(&Ring[1].Ring, 48000, 1, &bytes);
    (void)RdcuAuWgRun(&W, TRUE, &p);
    XLetRun(5);
    Block = 1;
    (void)AEnd(0x82, A_PACKET, 0x44);
    XLetRun(5);
    CHECK(Blocked == 1, "capture: a notification waiting inside Data");
    t = AThread(AUnblocker, NULL);
    EarlyEventWait = 1;
    RdcuAuWgPublish(&W, TRUE, NULL);
    CHECK(!EarlyEventWait && Blocked == 2 && W.Dir[1].Calls == 0,
          "early audio gate wait: ring release waits for the callback");
    EarlyEventWait = 0;
    XLetRun(1);
    (void)KeWaitForSingleObject(t, 0, 0, FALSE, NULL);
    ObDereferenceObject(t);
    was = Ring[1].Ring;
    (void)AEnd(0x82, A_PACKET, 0x55);
    XLetRun(5);
    CHECK(memcmp(&was, &Ring[1].Ring, sizeof(was)) == 0 && Buf[1][0] == 0x44 && W.Dir[1].Calls == 0,
          "capture: after it, Data touches no ring");
    RdcuAuWgHalt(&W, TRUE);
    RdcuAuWgStop(&W);
    CHECK(ThAllGone() && Allocs == base, "stopped: nothing left");
}

static void ALeaveGate(PVOID ctx)
{
    RDCUAU_WG *w = (RDCUAU_WG *)ctx;

    w->Users--;
    (void)KeSetEvent(&w->Idle, IO_NO_INCREMENT, FALSE);
    (void)PsTerminateSystemThread(STATUS_SUCCESS);
}

static void TestEarlyIdleWait(void)
{
    PVOID thread;
    ULONG stalled;

    AStart(NULL);
    W.Users = 1;
    thread = AThread(ALeaveGate, &W);
    stalled = StalledUs;
    EarlyEventWait = 1;
    RdcuAuWgStop(&W);
    CHECK(!EarlyEventWait && StalledUs - stalled == 1000 && W.Users == 0 && W.Host == NULL,
          "early audio idle wait: the gate drains before shutdown");
    EarlyEventWait = 0;
    (void)KeWaitForSingleObject(thread, Executive, KernelMode, FALSE, NULL);
    ObDereferenceObject(thread);
}

/* A thread of the test's: the shutdown. */
static int StopDone;

static void AStopper(PVOID ctx)
{
    (void)ctx;
    RdcuAuWgStop(&W);
    StopDone = 1;
    (void)PsTerminateSystemThread(STATUS_SUCCESS);
}

/* A stream closed while the shutdown is still running: RUN refused at the
   closed gate, leaving RUN taken with no stop sent, the ring taken away
   with no callback left using it. */
static void TestStopRace(void)
{
    RDCUAU_FE_PCM p;
    RDCUAU_FE_RING was;
    PVOID t;
    long base = Allocs;

    AStart(NULL);
    APcm(&p);
    APublish(FALSE, 24064);
    (void)RdcuAuWgRun(&W, FALSE, &p);
    XLetRun(5);
    StopDone = 0;
    /* the detach's first abort not answered: its drain waits and sends it again */
    Bus.IgnoreAborts = 1;
    t = AThread(AStopper, NULL);
    XLetRun(1);
    CHECK(!W.Open && !StopDone, "the shutdown has closed the gate and is still running");
    CHECK(RdcuAuWgRun(&W, FALSE, &p) == STATUS_DEVICE_NOT_READY, "RUN while the shutdown runs: refused");
    RdcuAuWgHalt(&W, FALSE);
    RdcuAuWgPublish(&W, FALSE, NULL);
    was = Ring[0].Ring;
    CHECK(W.Dir[0].Ring == NULL && W.Dir[0].Calls == 0, "the close during the shutdown: its ring taken away, no callback inside");
    (void)KeWaitForSingleObject(t, 0, 0, FALSE, NULL);
    ObDereferenceObject(t);
    CHECK(StopDone && W.Host == NULL && !W.Dir[0].Running && memcmp(&was, &Ring[0].Ring, sizeof(was)) == 0,
          "the shutdown ended: the stream stopped, the ring taken away untouched");
    CHECK(RdcuAuWgRun(&W, FALSE, &p) == STATUS_INVALID_DEVICE_REQUEST, "after it: no ring, refused");
    CHECK(ThAllGone() && Allocs == base, "stopped: nothing left");
}

/* A ring too small for three transfers: refused by the table before
   anything is sent. */
static void TestSmall(void)
{
    RDCUAU_FE_PCM p;
    int ctls, selects;
    long base = Allocs;

    AStart(NULL);
    APcm(&p);
    APublish(FALSE, 24064);
    RdcuAuFeRingSetUsed(&Ring[0].Ring, 2 * 880);
    ctls = Bus.Ctls;
    selects = Bus.Selects;
    CHECK(RdcuAuWgRun(&W, FALSE, &p) == STATUS_NOT_SUPPORTED && Bus.Ctls == ctls && Bus.Selects == selects &&
          AKept(0x01) == 0, "a ring under three transfers: refused, nothing sent");
    RdcuAuFeRingSetUsed(&Ring[0].Ring, 24064);
    CHECK(RdcuAuWgRun(&W, FALSE, &p) == STATUS_SUCCESS && Bus.Selects > selects, "the whole ring: started");
    RdcuAuWgHalt(&W, FALSE);
    RdcuAuWgPublish(&W, FALSE, NULL);
    RdcuAuWgStop(&W);
    CHECK(ThAllGone() && Allocs == base, "stopped: nothing left");
}

static void TestPower(void)
{
    RDCUAU_FE_PCM p;
    long base = Allocs;

    AStart(NULL);
    APcm(&p);
    APublish(FALSE, 24064);
    (void)RdcuAuWgRun(&W, FALSE, &p);
    XLetRun(5);
    RdcuAuWgPower(&W, FALSE);
    XLetRun(5);
    CHECK(W.Suspended && W.Dir[0].Ended && W.Dir[0].Why == RDCUCL_E_CANCELLED && AKept(0x01) == 0,
          "D3: the table's Suspend ended the stream and told it");
    CHECK(RdcuAuWgRun(&W, FALSE, &p) == STATUS_DEVICE_NOT_READY, "D3: RUN refused while suspended");
    RdcuAuWgPower(&W, FALSE);
    CHECK(W.Suspended, "D3 again: nothing");
    RdcuAuWgPower(&W, TRUE);
    CHECK(!W.Suspended && AKept(0x01) == 0, "D0: the Resume starts nothing");
    CHECK(RdcuAuWgRun(&W, FALSE, &p) == STATUS_SUCCESS && !W.Dir[0].Ended, "D0: the next RUN starts it again");
    XLetRun(5);
    CHECK(AKept(0x01) == 8, "D0: its transfers");
    RdcuAuWgHalt(&W, FALSE);
    RdcuAuWgPublish(&W, FALSE, NULL);
    RdcuAuWgStop(&W);
    CHECK(ThAllGone() && Allocs == base, "stopped: nothing left");
}

static void ReenterAudioPower(RDCUCL_INST *inst, PVOID context)
{
    (void)inst;
    RdcuAuWgPower(&W, *(BOOLEAN *)context);
}

static void ReenterAudioCycle(RDCUCL_INST *inst, PVOID context)
{
    (void)inst;
    (void)context;
    AllocFailAt = AllocSeen + 1;
    RdcuAuWgPower(&W, FALSE);
    CHECK(!W.Suspended, "audio power: failed Suspend post preserves state");
    AllocFailAt = 0;
    RdcuAuWgPower(&W, FALSE);
    CHECK(W.Suspended, "audio power: busy Suspend was posted");
    AllocFailAt = AllocSeen + 1;
    RdcuAuWgPower(&W, TRUE);
    CHECK(W.Suspended, "audio power: failed Resume post preserves state");
    AllocFailAt = 0;
    RdcuAuWgPower(&W, TRUE);
}

static void TestPostedResume(void)
{
    RDCUAU_FE_PCM p;
    long base = Allocs;
    BOOLEAN on = TRUE;
    int aborts;

    AStart(NULL);
    APcm(&p);
    APublish(FALSE, 24064);
    RdcuAuWgPower(&W, FALSE);
    CHECK(RdcuClWhCall(W.Host, ReenterAudioPower, &on) == RDCUCL_OK,
          "audio power: D0 reentered on the turn owner");
    CHECK(RdcuAuWgRun(&W, FALSE, &p) == STATUS_SUCCESS && !W.Suspended && W.Dir[0].Running,
          "audio power: posted Resume precedes RUN");
    XLetRun(5);
    aborts = Bus.Aborts;
    (void)RdcuClWhCall(W.Host, ReenterAudioCycle, NULL);
    XLetRun(5);
    CHECK(Bus.Aborts > aborts && !W.Suspended && AKept(0x01) == 0,
          "audio power: posted Suspend runs before posted Resume");
    CHECK(RdcuAuWgRun(&W, FALSE, &p) == STATUS_SUCCESS,
          "audio power: RUN after the posted power cycle");
    RdcuAuWgStop(&W);
    CHECK(ThAllGone() && Allocs == base, "audio power: nothing left");
}

/* The stop with a stream running; then every call at the closed gate, the
   stream closed after it. */
static void TestClosed(void)
{
    RDCUAU_FE_PCM p;
    long base = Allocs;

    AStart(NULL);
    APcm(&p);
    APublish(FALSE, 24064);
    (void)RdcuAuWgRun(&W, FALSE, &p);
    XLetRun(5);
    RdcuAuWgStop(&W);
    CHECK(W.Host == NULL && AKept(0x01) == 0 && !W.Dir[0].Running, "the stop: the detach ended the stream's transfers");
    CHECK(RdcuAuWgRun(&W, FALSE, &p) == STATUS_DEVICE_NOT_READY, "closed: RUN refused");
    RdcuAuWgHalt(&W, FALSE);
    RdcuAuWgPower(&W, FALSE);
    CHECK(!W.Suspended && APos(FALSE) == 8 * A_PACKETS * A_PACKET, "closed: leaving RUN taken, the position kept, no suspend");
    RdcuAuWgPublish(&W, FALSE, NULL);
    CHECK(W.Dir[0].Ring == NULL && ThAllGone() && Allocs == base, "closed: the ring taken away, nothing left");
}

static void ReenterMixer(RDCUCL_INST *inst, PVOID context)
{
    LONG value = 0;

    (void)inst;
    (void)context;
    CHECK(RdcuAuWgMixer(&W, 0, RDCUAU_CL_VOLUME, 0, 0, &value, NULL) == STATUS_DEVICE_BUSY,
          "mixer glue: a reentrant call answers busy");
}

static void TestMixerGlue(void)
{
    LONG value;
    UAC_VOL_RANGE range;
    long base = Allocs;
    AStart(NULL);
    CHECK(W.Mixer.Volume[0] && W.Mixer.Mute[0] && !W.Mixer.Volume[1], "mixer glue: software render controls only without Feature Units");
    value = 0;
    CHECK(RdcuAuWgMixer(&W, 0, RDCUAU_CL_VOLUME, 0, 0, &value, &range) == STATUS_SUCCESS &&
          range.KsMin == UAC_VOL_SW_MIN, "mixer glue: GET and range through the executor");
    value = -12L * 65536;
    CHECK(RdcuAuWgMixer(&W, 0, RDCUAU_CL_VOLUME, -1, 1, &value, NULL) == STATUS_SUCCESS,
          "mixer glue: SET through the executor");
    XLetRun(5); value = 0;
    CHECK(RdcuAuWgMixer(&W, 0, RDCUAU_CL_VOLUME, 0, 0, &value, NULL) == STATUS_SUCCESS &&
          value == -12L * 65536, "mixer glue: SET retained");
    CHECK(RdcuAuWgMixer(&W, 0, RDCUAU_CL_VOLUME, 99, 0, &value, NULL) == STATUS_INVALID_PARAMETER,
          "mixer glue: bad channel refused");
    CHECK(RdcuClWhCall(W.Host, ReenterMixer, NULL) == RDCUCL_OK,
          "mixer glue: reentrant call exercised on the turn owner");
    RdcuAuWgStop(&W);
    CHECK(RdcuAuWgMixer(&W, 0, RDCUAU_CL_VOLUME, 0, 0, &value, NULL) == STATUS_DEVICE_NOT_READY,
          "mixer glue: closed gate refused");
    CHECK(Allocs == base && ThAllGone(), "mixer glue: no resources left");
}

static const UCHAR FnMidi[] = {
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
typedef struct SharedRun {
    RDCUMD_WG *Midi;
    NTSTATUS Result;
} SHARED_RUN;

static VOID SharedMidiRun(PVOID context)
{
    SHARED_RUN *run = (SHARED_RUN *)context;

    run->Result = RdcuMdWgState(run->Midi, TRUE, 0, RDCUMD_WG_KS_RUN);
    (void)PsTerminateSystemThread(STATUS_SUCCESS);
}

static void TestFunction(int audio, int power, int vmm)
{
    UCHAR cfg[512], note[3] = {0x90,60,100};
    ULONG n = 0, off, len, used;
    LONG value = 0;
    int delays;
    ULONGLONG beforeStop;
    RDCUMD_WG *m;
    RDCUAU_FE_PCM pcm;
    long base = Allocs;

    if (!audio) {
        memcpy(cfg, FnMidi, sizeof(FnMidi)); n = sizeof(FnMidi);
    } else {
        /* The VMM case keeps both wave directions and adds MIDI. */
        off = sizeof(ACfg);
        if (!vmm) {
            for (off = 9; off < sizeof(ACfg); off += len) {
                len = ACfg[off];
                if (ACfg[off + 1] == 4 && ACfg[off + 2] == 2) break;
            }
        }
        memcpy(cfg, ACfg, off); n = off;
        if (vmm) {
            /* Add interface 3 to the UAC1 AudioControl collection. */
            memmove(cfg + 29, cfg + 28, n - 28);
            cfg[4] = 4;
            cfg[18]++;
            cfg[23]++;
            cfg[25]++;
            cfg[28] = 3;
            n++;
        }
        off = n;
        memcpy(cfg + n, FnMidi + 27, sizeof(FnMidi) - 27); n += sizeof(FnMidi) - 27;
        cfg[off + 2] = (UCHAR)(vmm ? 3 : 2);
        for (; off < n; off += len) {
            len = cfg[off];
            if (cfg[off + 1] == 5) cfg[off + 2] = (UCHAR)((cfg[off + 2] & 0x80) | (vmm ? 3 : 2));
        }
        cfg[2] = (UCHAR)n; cfg[3] = (UCHAR)(n >> 8);
    }
    BusReset(cfg,n); memset(&W,0,sizeof(W));
    Wdm98 = vmm;
    CHECK(RdcuAuWgStart(&W, &Lower, NULL, (BOOLEAN)vmm) == STATUS_SUCCESS, "function: shared host starts");
    if (W.Host == NULL) { Wdm98 = 0; return; }
    CHECK(W.MidiCount == 1 && W.Midi != NULL, "function: one MIDI child gate");
    if (W.Midi == NULL) {
        RdcuAuWgRelease(&W);
        Wdm98 = 0;
        return;
    }
    CHECK(W.Mixer.Volume[0] == (ULONG)audio && !W.Mixer.Volume[1],
          "function: mixer only on the audio child");
    CHECK(RdcuAuWgMixer(&W, 0, RDCUAU_CL_VOLUME, 0, 0, &value, NULL) ==
          (audio ? STATUS_SUCCESS : STATUS_INVALID_DEVICE_REQUEST),
          "function: mixer dispatch reaches audio or refuses MIDI-only");
    CHECK(RdcuAuWgMidiRemoval(&W), "with MIDI: surprise removal bypasses PortCls");
    m = &W.Midi[0];
    CHECK(m->Shared && m->Host == W.Host && m->Inst != W.Inst, "MIDI borrows the host and its own child instance");
    CHECK((W.Dir[0].Formats.Count != 0) == audio && (W.Dir[1].Formats.Count != 0) == vmm,
          "function: wave directions match the installed interfaces");
    CHECK(RdcuMdWgState(m,FALSE,0,RDCUMD_WG_KS_RUN) == STATUS_SUCCESS, "MIDI RUN on the shared executor");
    CHECK(RdcuMdWgWrite(m,0,note,3,&used) == STATUS_SUCCESS && used == 3, "MIDI write through its gate");
    if (audio) {
        APcm(&pcm); APublish(FALSE,24064);
        CHECK(RdcuAuWgRun(&W,FALSE,&pcm) == STATUS_SUCCESS, "combined: audio RUN through the same executor");
    }
    if (vmm) {
        APublish(TRUE, 24064);
        CHECK(RdcuAuWgRun(&W, TRUE, &pcm) == STATUS_SUCCESS &&
              RdcuMdWgState(m, TRUE, 0, RDCUMD_WG_KS_RUN) == STATUS_SUCCESS,
              "VMM: WaveCyclic and MIDI capture running before removal");
    }
    if (power) {
        BOOLEAN on = TRUE;
        SHARED_RUN run;
        USBD_PIPE_HANDLE midiIn = BusHandle(0, audio ? 0x82 : 0x81);

        XLetRun(5);
        CHECK(BusOn(midiIn) >= 0, "function: shared MIDI IN transfers before D3");
        RdcuAuWgPower(&W, FALSE);
        CHECK(W.Suspended && BusOn(midiIn) < 0, "function: outer Suspend also ends MIDI transfers");
        (void)RdcuClWhCall(W.Host, ReenterAudioPower, &on);
        run.Midi = m;
        run.Result = STATUS_UNSUCCESSFUL;
        XCallerJoin(AThread(SharedMidiRun, &run));
        XLetRun(5);
        CHECK(run.Result == STATUS_SUCCESS && !W.Suspended && BusOn(midiIn) >= 0,
              "function: posted outer Resume precedes shared MIDI RUN");
    }
    if (vmm) {
        RDCUCL_EVENT event;
        ULONG waits = TimerObjectWaits;
        ULONGLONG start = Now;

        RdcuClEventInit(W.Host, &event, RDCUCL_EVENT_NOTIFICATION);
        CHECK(RdcuClEventWait(W.Host, &event, 30) == RDCUCL_WAIT_TIMED_OUT &&
              Now - start == 30 * 10000UL && TimerObjectWaits == waits + 1,
              "VMM audio: normal operation uses the kernel timer in normal operation");
    }
    CHECK(m->Open && m->Host == W.Host, "shared MIDI gate is live immediately before audio stop");
    delays = Delays;
    beforeStop = Now;
    if (vmm) Bus.IgnoreAborts = 2;
    NoTimedWaits = vmm;
    RdcuAuWgStop(&W);
    NoTimedWaits = 0;
    if (vmm) {
        CHECK(Delays == delays && Now - beforeStop >= 1200000 && Bus.IgnoreAborts == 0,
              "VMM: the drain retries and both thread joins work without timed waits");
    }
    Wdm98 = 0;
    CHECK(!W.Open && !m->Open && m->Host == NULL && W.Host == NULL, "stop closes both gates before outer detach");
    fflush(stdout);
    if (m->Host != NULL) return; /* failed stop: never call the stale host */
    CHECK(RdcuAuWgMidiRemoval(&W), "MIDI removal rule remembered after stop");
    CHECK(RdcuMdWgWrite(m,0,note,3,&used) == STATUS_SUCCESS && used == 3, "closed MIDI gate drops writes");
    CHECK(RdcuMdWgState(m,FALSE,0,RDCUMD_WG_KS_RUN) == STATUS_DEVICE_NOT_READY, "closed MIDI gate refuses RUN");
    CHECK(RdcuMdWgState(m,FALSE,0,RDCUMD_WG_KS_STOP) == STATUS_SUCCESS, "closed MIDI gate takes STOP");
    CHECK(RdcuMdWgBind(m,FALSE,0,NULL,NULL) == STATUS_SUCCESS, "closed MIDI gate has unbound notifications");
    if (vmm) {
        RdcuAuWgHalt(&W, TRUE);
        CHECK(RdcuMdWgState(m, TRUE, 0, RDCUMD_WG_KS_PAUSE) == STATUS_SUCCESS &&
              RdcuMdWgState(m, TRUE, 0, RDCUMD_WG_KS_STOP) == STATUS_SUCCESS,
              "VMM: the capture state changes can follow shutdown");
        RdcuAuWgPublish(&W, TRUE, NULL);
    }
    if (audio) RdcuAuWgPublish(&W,FALSE,NULL);
    RdcuAuWgRelease(&W);
    CHECK(ThAllGone() && Allocs == base, "shared stop and final release: nothing left");
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuaufwBody)
{
    long base;
    int rc;

    rc = RdcuClWxMain();
    printf("-- the audio front end's glue --\n");
    base = Allocs;
    ThReal = 1;
    TestStart();
    TestMixerGlue();
    TestPlay();
    TestResync();
    TestEndAtStart();
    TestCapture();
    TestTakeAway();
    TestCaptureTakeAway();
    TestEarlyIdleWait();
    TestRemoveHold();
    TestStopRace();
    TestSmall();
    TestPower();
    TestPostedResume();
    TestClosed();
    TestFunction(0,0,0);
    TestFunction(1,0,0);
    TestFunction(0,1,0);
    TestFunction(1,1,0);
    TestFunction(1,0,1);
    ThReal = 0;
    CHECK(Allocs == base && LocksHeld == 0 && DpcHead == NULL && ThAllGone(),
          "the whole run: no memory, lock, DPC or thread left");
    printf("rdcuaufw: %d checks, %d failures\n", Checks, Failures);
    return (rc != 0 || Failures != 0) ? 1 : 0;
}
