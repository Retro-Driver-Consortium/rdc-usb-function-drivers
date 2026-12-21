/*
 * rdcuclfl.h - the fake lower edge: an implementation of the class-driver
 * contract's lower edge (src/include/rdcuclle.h, draft 0.3) on the build
 * host, with no controller and no operating system, for the host tests of
 * the contract and of the cores (design record 0002, section 10; roadmap
 * task 2.1). DRAFT, as rdcuclle.h is.
 *
 * One device with a SuperSpeed configuration made for the tests: interface
 * 0 with a Bulk-Only alternate 0 (endpoints 0x81, 0x02) and a UAS
 * alternate 1 (0x01 command, 0x82 status, 0x83 data in, 0x04 data out,
 * the last three allowing 32 streams); interface 1 with an empty
 * alternate 0 and an isochronous IN endpoint 0x85 at alternate 1;
 * interface 2 with an interrupt IN endpoint 0x86 at alternate 0. The
 * interfaces given to the core are a set the test chooses (FakeLe.IfMask,
 * interfaces 0 and 1 by default), so that a set with a gap can be read.
 *
 * The test sets the context each call is made in (FakeLeSetContext) and
 * whether the core's lock is held; an operation called in a context its
 * comment in rdcuclle.h does not allow, or with the lock held, is refused
 * RDCUCL_E_PARAM (RdcuClXferCancel does nothing) and counted in
 * FakeLe.Violations. Transfers stay queued until the test completes them
 * (FakeLeComplete); completions run in deferred context, never inside the
 * submit nor inside RdcuClXferCancel. Time is virtual (FakeLe.Now,
 * FakeLeAdvance).
 *
 * The configuration the device answers is FakeLeConfig (below) unless a
 * test gives its own in FakeLe.Config after FakeLeReset, as the UAS suite
 * does (tests/host/rdcuasfk.c); RdcuClPipeOpen then takes endpoint
 * descriptors inside that one.
 *
 * Draft 0.3: RDCUCL_PIPE_CAPS.Interval checked against the endpoint's type
 * and the device's speed (FakeLe.Dev.Speed) and kept in the pipe, refused
 * RDCUCL_E_NOBW below FakeLe.NoBwInterval, and not honoured with
 * FakeLe.NoInterval, a layer with no route for it.
 *
 * Draft 0.3's bus frame query (record 0008, section 20): the bus frame is
 * FakeLe.FrameBase + FakeLe.Now, one frame a virtual millisecond, and
 * RdcuClBusFrame answers it, or FakeLe.FrameStatus with *frame 0 when that
 * is not RDCUCL_OK (RDCUCL_E_NOT_SUPPLIED: a layer below with no route).
 * An isochronous transfer is placed when it is submitted: an explicit
 * StartFrame at itself, an ASAP one after the pipe's last transfer
 * (FakeLe.Pipes[].NextFrame), or at the bus frame + 1 when none is
 * running or the pipe's chain was reset (FakeLeIsoRestart); so a chain
 * that the virtual clock overtakes is placed behind the bus, as a stack
 * that fell behind places it. An explicit StartFrame 1,024 frames or more
 * from the bus frame at the submit, either way (USBD_ISO_START_FRAME_RANGE),
 * completes RDCUCL_E_BAD_FRAME whatever the test asks; so does an ASAP one
 * while FakeLe.AsapRefuse is set. One within the range whose first frames
 * are not after the bus frame runs with those packets failed RDCUCL_E_IO
 * (late), and every packet late fails the transfer RDCUCL_E_IO. At the completion StartFrame is set to the frame placed at, each
 * packet takes its own status and length (FakeLeCompleteIso), and a
 * failure of the whole transfer fails every packet with Actual 0.
 * With FakeLe.IsoContract an explicit StartFrame is placed by the rows of
 * the adapter over rdc-usb-core's contract instead (record 0008, section
 * 21; rdc-usb-core record 0063, section 4.4): refused RDCUCL_E_BAD_FRAME
 * more than 900 frames ahead or 1,024 behind, when every packet is late,
 * or when it starts before the pipe's chain's next frame while the chain
 * still has a packet at or after the bus frame + 2; a packet before the
 * bus frame + 2 is late.
 *
 * What draft 0.2 adds, as the fake models it:
 *   - each pipe's RDCUCL_PIPE_CAPS, and the count of its transfers accepted
 *     and not yet completing (Accepted);
 *   - RDCUCL_E_NOBW from RdcuClPipeOpen for the periodic endpoint
 *     FakeLe.NoBwOpen names, of an interface the core has not selected;
 *   - RDCUCL_Q_MAX_CONTROL (FakeLe.MaxControl) and RdcuClDevControl's
 *     limits;
 *   - kept transfers: FakeLeKeep marks a queued transfer as one the layer
 *     below cannot end; a drain, or a cancel's work, completes it once with
 *     RDCUCL_E_KEPT and the pipe is Kept until closed;
 *   - the device reset's three steps, through the reset entries the test
 *     sets on FakeLe (one function), with the gate of each step;
 *   - RdcuClXferCancel in the request form: the call records a cancel on
 *     the transfer's route and closes the route's gate, completing
 *     nothing; the cancel's own work runs when the test calls
 *     FakeLeCancelWork (work context), then the gate opens.
 *
 * A fake host bound to it (FakeLe.Host; rdcuclfb.h) gives the context and
 * the lock in place of FakeLeSetContext and FakeLe.LockHeld, runs each
 * completion in its own deferred context, and serves the operations'
 * waits: RdcuClDevControl's FakeLe.ControlDelay, and FakeLe.OpWait for
 * every other operation that may wait but RdcuClStreamsQuery, which only
 * reads; in a drain, after its pipes are marked and before its transfers
 * end. With none bound, or OpWait 0, nothing of that waits, as before.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUCLFL_H
#define RDCUCLFL_H

#include "rdcuclle.h"

#define FAKE_CTX_DEFERRED       1UL
#define FAKE_CTX_WORK           2UL

#define FAKE_PIPES              16
#define FAKE_IFS                3
#define FAKE_CANCELS            8       /* routes with a cancel recorded at once */
#define FAKE_TARGETS            16      /* submissions in one route's target set */
#define FAKE_PIPE_XFERS_MAX     64      /* the most Transfers a pipe can be given */

/* The device reset's steps (rdcuclle.h, RdcuClDevReset). */
#define FAKE_RESET_NONE         0UL
#define FAKE_RESET_BEGIN        1UL     /* step 1: the gate and ResetBegin, then the drains */
#define FAKE_RESET_RESTORE      2UL     /* step 2: ResetRestore, still gated */
#define FAKE_RESET_END          3UL     /* step 3: the gate lifted, ResetEnd */

struct RdcuClPipe {
    BOOLEAN         InUse;          /* open, the handle valid */
    BOOLEAN         Acked;          /* acknowledged at the streams open */
    BOOLEAN         Held;           /* acknowledged and cancelled: runs nothing until reset */
    BOOLEAN         HadStreams;     /* streams were opened on it since it was opened */
    BOOLEAN         Draining;       /* a drain runs: submissions refused (the drain rule) */
    BOOLEAN         Kept;           /* a transfer of it was completed RDCUCL_E_KEPT */
    RDCUCL_DEV     *Dev;
    const UCHAR    *Endpoint;
    ULONG           Interface;
    ULONG           Address;        /* bEndpointAddress */
    ULONG           Type;           /* bmAttributes & 3 */
    ULONG           MaxStreams;     /* from the companion, 0 none */
    ULONG           Streams;        /* open, 0 none */
    RDCUCL_PIPE_CAPS Caps;          /* as stated at the open */
    ULONG           Interval;       /* the bInterval it runs at */
    ULONG           Accepted;       /* accepted, Complete not yet started */
    RDCUCL_XFER    *Head;           /* queued, oldest first, linked through Lower[0] */
    RDCUCL_XFER    *Tail;
    ULONG           Queued;
    BOOLEAN         Chained;        /* isochronous: NextFrame is the chain's */
    ULONG           NextFrame;      /* isochronous: where the next ASAP transfer goes */
    ULONG           NextUf;         /* FakeLe.IsoContract: the microframe of the chain's next position */
    ULONG           LastFrame;      /* FakeLe.IsoContract: the frame of the chain's last packet */
};

struct RdcuClDev {
    ULONG           Speed;
    ULONG           Alt[FAKE_IFS];
    BOOLEAN         Selected[FAKE_IFS]; /* selected by the core since attach */
    BOOLEAN         Gone;
};

/* A cancel recorded on a route (a pipe, or a stream of a pipe with
   streams): its target set, fixed at each RdcuClXferCancel by submission
   (the transfer and its generation, Lower[1]), and the route's gate. */
struct FakeLeCancel {
    BOOLEAN         InUse;
    RDCUCL_PIPE    *Pipe;
    ULONG           Stream;         /* 0 on a pipe without streams */
    ULONG           Count;
    RDCUCL_XFER    *Target[FAKE_TARGETS];
    ULONG           Gen[FAKE_TARGETS];
    RDCUCL_XFER    *Doomed;         /* taken from the gate by a cancel, linked through Lower[0] */
    RDCUCL_XFER    *HeldHead;       /* accepted while the gate is closed, in order */
    RDCUCL_XFER    *HeldTail;
};

/* The reset entries of the one function bound on the fake device. */
typedef void (*FAKE_RESET_BEGIN_FN)(PVOID context);
typedef RDCUCL_STATUS (*FAKE_RESET_RESTORE_FN)(PVOID context);
typedef void (*FAKE_RESET_END_FN)(PVOID context, RDCUCL_STATUS result);

/* The host an operation runs on, when one is bound (rdcuclfb.h). */
typedef struct FakeLeHost {
    ULONG (*Call)(BOOLEAN *lock_held);  /* an operation called: FAKE_CTX_*, 0 for neither */
    int   (*Deferred)(void);            /* into deferred context, for a completion */
    void  (*Restore)(int saved);        /* back to what Deferred answered */
    /* ms milliseconds waited in work context; TRUE when cut short because
       the instance is being detached (only where cancellable). */
    BOOLEAN (*Wait)(ULONG ms, BOOLEAN cancellable);
} FAKE_LE_HOST;

struct FakeLeState {
    ULONG           Context;        /* FAKE_CTX_* of the call being made */
    BOOLEAN         LockHeld;       /* the core's lock, as the test says */
    BOOLEAN         InCallback;     /* a completion is running */
    BOOLEAN         InCancel;       /* RdcuClXferCancel is running */
    ULONG           Violations;     /* calls refused for their context or the lock */
    const char     *LastViolation;
    ULONG           Now;            /* virtual milliseconds */
    const FAKE_LE_HOST *Host;       /* the fake host bound, NULL none */
    ULONG           OpWait;         /* ms each other operation that may wait takes, host bound */

    /* What the test sets. */
    const UCHAR    *Device;         /* the device descriptor RdcuClDevInfo answers, 18 bytes; NULL the fake's own */
    ULONG           StreamsLimit;   /* the layer below's streams limit, 0 none */
    BOOLEAN         LateKeep;       /* report provisional ownership */
    BOOLEAN         HcFlagged;      /* the controller's restriction */
    RDCUCL_STATUS   RefuseNext;     /* the next submit refused with this status, if not OK */
    ULONG           NoBwInterface;  /* if_select of this interface ... */
    ULONG           NoBwAlt;        /* ... to this alternate fails NOBW (0 none) */
    ULONG           NoBwInterval;   /* a stated Interval below it fails NOBW (0 none) */
    ULONG           SelectFails;    /* the next if_selects this many fail NOMEM before anything is done (0 none) */
    BOOLEAN         NoInterval;     /* no route for an Interval: the descriptor's */
    ULONG           NoBwOpen;       /* pipe_open of this periodic endpoint fails NOBW (0 none) */
    RDCUCL_STATUS   RefuseControl;  /* the next control refused before sending, if not OK */
    RDCUCL_STATUS   ControlStatus;  /* what the next RdcuClDevControl answers */
    /* When set, the device's answer to every control transfer that
       reaches it, in place of ControlStatus and ControlIn: its status and,
       for an IN, the bytes it writes into buffer (*bytes, want at most),
       so that a suite answers each request by its SETUP packet. */
    RDCUCL_STATUS (*ControlAnswer)(const UCHAR *setup, PVOID buffer,
                                   ULONG want, ULONG *bytes);
    ULONG           OpenSkip;       /* successful opens before OpenStatus is used */
    RDCUCL_STATUS   OpenStatus;     /* the next RdcuClPipeOpen answers this, nothing opened,
                                       if not OK (then OK again) */
    /* When set, run once at the next RdcuClXferSubmit, as it is entered,
       before the transfer is accepted: what another context does while a
       core is in its submit. */
    void          (*SubmitHook)(RDCUCL_XFER *xfer);
    /* When set, run once as an RdcuClXferSubmit has accepted its transfer,
       before it returns: what another context does at once after the
       submit (a completion on another processor). */
    void          (*AcceptedHook)(RDCUCL_XFER *xfer);
    RDCUCL_STATUS   PipeCancelStatus;   /* the next RdcuClPipeCancel answers this, nothing
                                       drained, if not OK (then OK again) */
    ULONG           ControlDelay;   /* virtual ms it takes */
    UCHAR           ControlIn[64];  /* the IN data it returns */
    ULONG           ControlInLength;
    ULONG           MaxTransfer;    /* RDCUCL_Q_MAX_TRANSFER */
    BOOLEAN NoMaxTransfer;     /* the bus declines a maximum-transfer query */
    ULONG           MaxControl;     /* RDCUCL_Q_MAX_CONTROL */
    ULONG           IfMask;         /* the interfaces given to the core, bit n for interface n */
    BOOLEAN         CancelCollateral;   /* a cancel also ends what was accepted on its route before */
    const UCHAR    *Config;         /* the configuration answered: FakeLeConfig after FakeLeReset */
    ULONG           ConfigLength;
    RDCUCL_STATUS   PortResetStatus;    /* what the port reset itself answers (GONE: the device left) */
    RDCUCL_STATUS   PipeResetStatus;    /* the next RdcuClPipeReset answers this after its drain,
                                       nothing sent, if not OK (then OK again) */
    RDCUCL_STATUS   CycleStatus;    /* what a cycle answers: RDCUCL_OK (the device leaves), or a
                                       failure with nothing done (NOT_SUPPLIED: no route, NOMEM) */
    FAKE_RESET_BEGIN_FN   ResetBegin;   /* the function's entries; each may be NULL */
    FAKE_RESET_RESTORE_FN ResetRestore;
    FAKE_RESET_END_FN     ResetEnd;
    PVOID           ResetContext;
    ULONG           FrameBase;      /* the bus frame at Now 0 */
    RDCUCL_STATUS   FrameStatus;    /* RdcuClBusFrame answers this, if not OK */
    BOOLEAN         AsapRefuse;     /* an ASAP isochronous transfer completes RDCUCL_E_BAD_FRAME */
    BOOLEAN         IsoContract;    /* an explicit StartFrame placed by the contract adapter's rules
                                       (record 0008, section 21), not the URB interface's */

    /* A device the test answers itself, each NULL for the fake's own (the video
       suite's camera, tests/host/rdcuvdtc.c): Answer answers every control
       transfer the gate and the limits let through, in place of
       ControlStatus and ControlIn, *n the bytes moved; IsoPackets sets an
       isochronous transfer's packets, their data in its buffer, after a
       completion with RDCUCL_OK has given each its whole length. */
    RDCUCL_STATUS (*Answer)(const UCHAR *setup, PVOID buffer, ULONG *n);
    void          (*IsoPackets)(RDCUCL_XFER *xfer);

    /* What the fake saw. */
    UCHAR           LastSetup[8];
    UCHAR           LastOut[64];
    ULONG           LastOutLength;
    ULONG           Controls;       /* control transfers sent */
    ULONG           PipeOpenCount;  /* successful opens */
    ULONG           PipeCloseCount; /* completed explicit closes */
    ULONG           InvalidPipeCloses; /* close calls with an invalid handle */
    ULONG           PipeResets;     /* halts cleared (sent) */
    ULONG           DevResets;      /* ports reset (or cycled) */
    ULONG           CyclesAsked;    /* RdcuClDevReset of kind CYCLE called, whatever it answered */
    ULONG           LastResetKind;
    RDCUCL_STATUS   LastResetResult;
    ULONG           ResetPhase;     /* FAKE_RESET_* of the reset running */
    ULONG           LastStartFrame;
    ULONG           FrameQueries;   /* RdcuClBusFrame calls answered RDCUCL_OK */
    ULONG           Generation;     /* of the last accepted submit */
    ULONG           CancelWorks;    /* routes whose cancel work was done */

    struct RdcuClDev  Dev;
    struct RdcuClPipe Pipes[FAKE_PIPES];
    struct FakeLeCancel Cancels[FAKE_CANCELS];
};

extern struct FakeLeState FakeLe;

/* The configuration descriptor the fake device answers, and offsets of
   its endpoint descriptors within it. */
extern const UCHAR FakeLeConfig[];
extern const ULONG FakeLeConfigLength;
#define FAKE_EP_BOT_IN          18      /* 0x81, interface 0 alternate 0 */
#define FAKE_EP_BOT_OUT         31      /* 0x02 */
#define FAKE_EP_UAS_CMD         53      /* 0x01, interface 0 alternate 1 */
#define FAKE_EP_UAS_STATUS      66      /* 0x82 */
#define FAKE_EP_UAS_IN          79      /* 0x83 */
#define FAKE_EP_UAS_OUT         92      /* 0x04 */
#define FAKE_EP_ISO_IN          123     /* 0x85, interface 1 alternate 1 */
#define FAKE_EP_INT_IN          145     /* 0x86, interface 2 alternate 0 */

void FakeLeReset(void);
RDCUCL_DEV *FakeLeDev(void);
void FakeLeSetContext(ULONG context);
void FakeLeAdvance(ULONG ms);

/* Completes the oldest transfer queued on pipe with status and actual
   bytes (for isochronous, every packet gets status and its whole length
   when status is OK), its Complete run in deferred context. Returns
   FALSE when the pipe is not open, nothing was queued, the pipe is held
   (acknowledged and cancelled, not yet reset), or the oldest transfer is
   kept (FakeLeKeep). A transfer held at a cancel's gate is not queued. */
BOOLEAN FakeLeComplete(RDCUCL_PIPE *pipe, RDCUCL_STATUS status, ULONG actual);

/* Completes the oldest isochronous transfer queued on pipe, under
   FakeLeComplete's refusals. status RDCUCL_OK: the transfer ran, packet i
   answering pkt_status[i] (RDCUCL_OK when pkt_status is NULL) and moving
   pkt_actual[i] bytes, at most its Length (its whole Length when
   pkt_actual is NULL and its status is RDCUCL_OK, else 0); a failure: the
   transfer did not run, every packet that status, Actual 0. A transfer
   whose start frame the fake refused completes RDCUCL_E_BAD_FRAME however
   it is asked. The transfer's Actual is the packets' sum; its StartFrame
   the frame placed at. */
BOOLEAN FakeLeCompleteIso(RDCUCL_PIPE *pipe, RDCUCL_STATUS status,
                          const RDCUCL_STATUS *pkt_status, const ULONG *pkt_actual);

/* The bus frame now (FrameBase + Now). */
ULONG FakeLeFrame(void);

/* Forgets where pipe's ASAP chain stands: its next ASAP transfer goes at
   the bus frame + 1, as after a stack's restart of the endpoint. */
void FakeLeIsoRestart(RDCUCL_PIPE *pipe);

/* The oldest transfer queued on one route of pipe: its stream (1..n) on a
   pipe with streams open, 0 on a pipe without. NULL when there is none or
   the pipe is not open. A transfer held at a cancel's gate is not queued.
   FakeLeCompleteStream completes that transfer as FakeLeComplete does
   the pipe's oldest, under the same refusals; so a device on streams
   answers each stream in its own order (the UAS suite's fake device). */
RDCUCL_XFER *FakeLeQueuedOn(RDCUCL_PIPE *pipe, ULONG stream);
BOOLEAN FakeLeCompleteStream(RDCUCL_PIPE *pipe, ULONG stream,
                             RDCUCL_STATUS status, ULONG actual);

/* Marks the oldest queued transfer of pipe not yet marked as one the
   layer below cannot end (record 0008, section 4.1): it is not completed
   by FakeLeComplete, and the drain or cancel work that ends it completes
   it with RDCUCL_E_KEPT. FALSE when there is none or the pipe is not
   open. */
BOOLEAN FakeLeKeep(RDCUCL_PIPE *pipe);
void FakeLeNotify(RDCUCL_XFER *xfer, RDCUCL_STATUS status);

/* The hardware part of every cancel recorded (record 0012, section 4.4,
   steps 4 and 5), run as the layer below's work: in work context, each
   target still in flight completed as cancelled (kept, if marked kept),
   in deferred context; an acknowledged pipe held; then the gate opens and
   what it held joins the pipe's queue in the order accepted. Returns the
   number of routes whose cancel was done. */
ULONG FakeLeCancelWork(void);

/* Routes with a cancel recorded and its work not yet done. */
ULONG FakeLeCancelsPending(void);

/* Transfers held at the gate of pipe's cancels, all routes. */
ULONG FakeLeGateHeld(RDCUCL_PIPE *pipe);

RDCUCL_STATUS FakeLeControlEx(RDCUCL_DEV *dev, const UCHAR *setup, PVOID buffer,
                               ULONG length, ULONG timeout_ms, ULONG *bytes, BOOLEAN *submitted);

#endif /* RDCUCLFL_H */
