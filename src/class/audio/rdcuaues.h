/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Copyright (C) 2026 Yeo Kheng Meng
 *
 * rdcuaues.h - the audio core's stream engine: one direction of one
 * streaming interface run over the class-driver contract's lower edge
 * (design record 0043; roadmap task 7.10, step 1). The second copyright
 * line is of usb-wdm-free's uacusb.c, whose stream rules the engine
 * follows (docs/legal-provenance.md); the decisions themselves are the
 * arrived modules' (rdcuaupl.h, rdcuaura.h, rdcuaufb.h, rdcuaupc.h).
 * DRAFT, as the contract is (RDCUCL_CONTRACT_DRAFT).
 *
 * Downward: rdcuclle.h (draft 0.3: the isochronous completion and the bus
 * frame query) and rdcuclsv.h; no operating system's header and no C
 * runtime. Upward: the functions below, called by the audio core's host
 * side (the WDM front end of record 0043, section 8, and the DOS glue,
 * later); the frames go to and from the host's callbacks in the bus's own
 * format.
 *
 * The engine's work is done in two places, as uacusb.c's worker has it:
 * a completion (deferred) only marks its transfer back and asks for the
 * work entry; RdcuAuEsWork (work context) retires the transfers back,
 * feedback first in the order they came back and data in the order they
 * were submitted, fills and submits again, and runs the resync with the
 * bus frame query. Contexts are the contract's words; "lock" is the
 * instance's, which the engine takes itself and never holds across a call
 * to the lower edge or to a callback.
 */

#ifndef RDCUAUES_H
#define RDCUAUES_H

#include "rdcuclle.h"
#include "rdcuclsv.h"
#include "rdcuaura.h"
#include "rdcuaufb.h"
#include "rdcuaupl.h"
#include "rdcuaupc.h"
#include "rdcuaucv.h"

/* The engine's limits. */
#define RDCUAU_ES_DATA_MAX      UAC_QUEUE_MAX_URBS  /* data transfers, the growth included */
#define RDCUAU_ES_FB_SLOTS      2                   /* feedback transfers, as uacusb.c */
#define RDCUAU_ES_FB_PACKETS    8                   /* packets of one feedback transfer, as uacusb.c */
#define RDCUAU_ES_PACKETS_MAX   32                  /* packets of one data transfer (RdcuUacPlanQueue) */

/* The allocated plan, in the pipe's wire format. */
typedef struct RdcuAuEsPlan {
    ULONG Packets, SpanUs, Queue, QueueMax, TransferBytes, MemoryBytes;
    ULONG Interval, Capacity, HighSpeed;
    RDCUCL_PIPE *DataPipe, *FbPipe;
} RDCUAU_ES_PLAN;

/* What a start is given. The endpoints point into the configuration the
   lower edge answered (RDCUCL_DEV_INFO.Config): the data endpoint of
   Alternate, and its explicit feedback endpoint, an Audio 1.0 adaptive source's
   OUT synch endpoint, or NULL (record 0043, section 14). */
typedef struct RdcuAuEsCfg {
    RDCUCL_HOST    *Host;
    RDCUCL_DEV     *Dev;
    ULONG           Interface;
    ULONG           Alternate;          /* not 0 */
    const UCHAR    *DataEp;
    const UCHAR    *FbEp;               /* asynchronous playback feedback or adaptive 1.0 capture synch */
    ULONG           Version;            /* 1 enables Audio 1.0 forms; 0: existing direct callers */
    ULONG           EpControls;         /* class-specific endpoint bmAttributes (D7: MPO) */
    ULONG           FormatTag;          /* Audio 1.0 wire format, for MPO IN validation */
    ULONG           Capture;            /* 0 playback (OUT), 1 capture (IN) */
    ULONG           HighSpeed;          /* the device's speed is high or above */
    ULONG           Rate;               /* frames a second */
    ULONG           FrameBytes;         /* bytes of one frame on the bus, every channel */
    ULONG           QueueMs;            /* RdcUsbAudioQueueMs as read, UAC_QUEUE_NONE: its default */
    ULONG           LossPolicy;         /* UAC_LOSS_END or UAC_LOSS_PLAY (question 351) */
    ULONG           Detect;             /* feedback in another format looked for (question 440) */
    ULONG           Grow;               /* WINUSB 1.4-pre's growing queue (record 0043, section 5) */
    /* Playback: n bytes for the bus into bytes, every one written; capture:
       n bytes of whole frames from the bus. Each called in work context,
       outside the lock, from RdcuAuEsStart or RdcuAuEsWork. */
    void          (*Fill)(PVOID context, UCHAR *bytes, ULONG n);
    void          (*Data)(PVOID context, const UCHAR *bytes, ULONG n);
    /* A data transfer back that ran or was lost, in the order submitted:
       playback, its audio bytes excluding MPO padding (position moves whether the
       interval was heard or lost); capture, 0; errors, its packets that
       failed. Work context, outside the lock. May be NULL. */
    void          (*Progress)(PVOID context, ULONG bytes, ULONG errors);
    /* The stream ended by itself (why: the failure); called once, in work
       context, from RdcuAuEsWork, once every transfer has completed.
       May be NULL. */
    void          (*Ended)(PVOID context, RDCUCL_STATUS why);
    PVOID           Context;
    /* The host's ring in bytes on the bus, 0 for none: the queue planned
       and the growth stay at the transfers it holds with one transfer's
       room left over, each counted as RdcuUacPlanQueue counts one; a ring
       that holds fewer than three refuses the start (record 0043,
       section 12.5; question 1047). */
    ULONG           RingBytes;
    ULONG           TargetMs, GrowMs, LimitMs;
    /* Work context, outside the lock, after opening pipes and before submit. Never waits.
       The host may lower Queue and QueueMax to fit its controller's packet
       budget and may never raise them. A Queue below three transfers (or
       below the plan's own Queue when it is smaller), or a QueueMax below
       Queue, is refused with RDCUCL_E_PARAM. */
    RDCUCL_STATUS (*Admit)(PVOID context, RDCUAU_ES_PLAN *plan);
} RDCUAU_ES_CFG;

/* Counted since the start. */
typedef struct RdcuAuEsStats {
    ULONG           DataXfers;          /* data transfers back */
    ULONG           FbXfers;            /* feedback transfers back */
    ULONG           Bytes;              /* playback: bytes sent in transfers that ran; capture: bytes delivered */
    ULONG           PacketErrors;       /* packets that failed in transfers that ran */
    ULONG           Lost;               /* data transfers lost whole */
    ULONG           Refused;            /* data transfers refused for their start frame */
    ULONG           Resyncs;
    ULONG           Behind;             /* resyncs begun by a transfer placed behind the bus */
    ULONG           FrameQueries;       /* RdcuClBusFrame answered */
    ULONG           FrameFailed;        /* RdcuClBusFrame failed */
    ULONG           StartFrame;         /* the bus frame at the start, RDCUCL_FRAME_UNKNOWN when not answered */
    ULONG           Grown;              /* transfers added to the queue */
    ULONG           Queue;              /* data transfers kept now */
    ULONG           Packets;            /* packets of one data transfer */
    ULONG           SpanUs;             /* one data transfer's span */
    ULONG           FbOff;              /* feedback polls stopped for the stream */
    ULONG           FbGood;             /* usable feedback packets; Ff: transfers with a delivery */
    ULONG           FbBad;              /* refused feedback packets; Ff: failed synch transfers */
    ULONG           Losses;             /* feedback losses said */
    LONG            Why;                /* the failure that ended it, RDCUCL_OK none */
    ULONG           LastFrame;          /* last data completion's start frame, RDCUCL_FRAME_UNKNOWN if failed or unknown */
    ULONG           FrameStep;          /* frames between adjacent successful completions, 0 if either frame is unknown */
    ULONG           Delivered;          /* capture: packets passed to the data callback with bytes */
} RDCUAU_ES_STATS;

struct RdcuAuEs;

typedef struct RdcuAuEsSlot {
    struct RdcuAuEs    *Es;
    RDCUCL_XFER         X;
    RDCUCL_ISO_PACKET   Pk[RDCUAU_ES_PACKETS_MAX];
    UCHAR              *Buf;
    ULONG               BufBytes;
    ULONG               Packets;
    ULONG               AudioBytes;     /* playback audio, excluding MPO wire padding */
    ULONG               Audio[RDCUAU_ES_PACKETS_MAX];
    ULONG               Seq;            /* data: its submission's number */
    ULONG               Stamp;          /* the order it came back in */
    ULONG               SubmitFrame;    /* data, ASAP: the bus frame read before it */
    UCHAR               Feedback;
    UCHAR               Used;
    UCHAR               Phase;          /* RDCUAU_ES_P_* */
    UCHAR               CancelAsked;
    UCHAR               SubmitFrameValid;
    UCHAR               Reserved[3];
} RDCUAU_ES_SLOT;

#define RDCUAU_ES_P_IDLE    0       /* the core's, free */
#define RDCUAU_ES_P_OUT     1       /* the layer below's */
#define RDCUAU_ES_P_BACK    2       /* back, not yet retired */

/* The engine's states. */
#define RDCUAU_ES_S_IDLE    0UL     /* not started, or stopped */
#define RDCUAU_ES_S_RUN     1UL
#define RDCUAU_ES_S_ENDING  2UL     /* ended by itself: what is out is being taken back */
#define RDCUAU_ES_S_ENDED   3UL     /* ended by itself, Ended told; RdcuAuEsStop still owed */

typedef struct RdcuAuEs {
    RDCUAU_ES_CFG       Cfg;
    UAC_PACE           *Pace;
    UAC_PACE_ALT       *Alt;
    ULONG               State;
    BOOLEAN             Stop;           /* under the lock: no transfer submitted from now */
    BOOLEAN             Kept;           /* a transfer stays the layer below's: its memory kept */
    BOOLEAN             FbOffNow;
    BOOLEAN             HoldOn;         /* a resync's hold began at HoldAt */
    RDCUCL_PIPE        *DataPipe;
    RDCUCL_PIPE        *FbPipe;
    UCHAR              *Memory;         /* every slot's buffer, one block */
    ULONG               Interval;       /* the data endpoint's bInterval */
    ULONG               Capacity;       /* its payload a packet */
    ULONG               FbInterval;
    ULONG               FbStride;       /* bytes a feedback packet is given */
    ULONG               FbPacketUs;
    ULONG               Queue;          /* data slots in use */
    ULONG               QueueMax;       /* data slots allocated */
    ULONG               NextSeq;
    ULONG               DoneSeq;
    ULONG               Stamp;          /* completions, in the order they came back */
    ULONG               FbStamp;        /* the newest feedback retired */
    BOOLEAN             GrowRun;       /* a late restart was counted in this failure run */
    ULONG               LostRun;
    ULONG               LostLimit;
    ULONG               FbRefusedRun;
    ULONG               HoldAt;
    ULONG               LastMs;
    UAC_WATCH_TICK      Tick;           /* 100 ns, from RdcuClClockMs */
    BOOLEAN             Feedforward, MpoOut, MpoIn, FfDelivered;
    ULONG               FfValue, FfRun;
    UAC_CONV_CADENCE     Cadence;
    UAC_RATE            Rate;
    UAC_LOSS            Loss;
    UAC_DETECT          Detect;
    UAC_RECOVERY        Rec;
    RDCUAU_ES_STATS     Stats;
    RDCUAU_ES_SLOT      Slot[RDCUAU_ES_FB_SLOTS + RDCUAU_ES_DATA_MAX];
    BOOLEAN             Gone;           /* a retired transfer reported device removal */
} RDCUAU_ES;

/* Starts a stream: the alternate selected under the pacing of question 360
   (pace, alt: the device's and the interface's, the caller's, serialised
   by it), its pipes opened, the transfers allocated, the bus frame read for
   the record, every transfer submitted ASAP, feedback first. es is the
   caller's, zeroed or stopped. RDCUCL_E_PARAM, nothing sent: a
   configuration it cannot run, cfg->RingBytes among them when the ring
   holds fewer than three transfers. RDCUCL_E_NOBW: the alternate's bandwidth
   refused, nothing running (record 0008, section 20). RDCUCL_E_TIMEOUT:
   the device was found not to answer (the pacing's silence); nothing sent.
   On any other failure nothing stays open, nothing stays allocated but
   what a kept transfer holds, and the alternate kept by the pacing is
   released by RdcuAuEsRelease. RDCUCL_E_KEPT: a transfer of this engine
   is the layer below's for the rest of the run (rdcuclle.h, the drain
   rule), now or from an earlier run: its descriptor is in es and its
   buffer in es->Memory, so the caller keeps es allocated and never starts
   it again; every later start answers RDCUCL_E_KEPT.
   Context: work; lock not held. May wait. */
RDCUCL_STATUS RdcuAuEsStart(RDCUAU_ES *es, const RDCUAU_ES_CFG *cfg,
                            UAC_PACE *pace, UAC_PACE_ALT *alt);

/* Whether RdcuAuEsStart could plan cfg's queue: RDCUCL_E_PARAM where it
   would answer so before sending anything (a configuration it cannot run,
   a ring bound under three transfers of the packets and span it would
   run), else RDCUCL_OK. No effect and no request, so a caller can check a
   start before its own requests (record 0043, section 12.5).
   Context: work, deferred; lock not held. Never waits. */
RDCUCL_STATUS RdcuAuEsCheck(const RDCUAU_ES_CFG *cfg);

/* A transfer's completion: marks it back and asks for the work entry.
   Context: deferred; lock not held. Never waits. */
void RdcuAuEsDone(RDCUCL_XFER *xfer);

/* One pass: what came back retired, the transfers submitted again, a
   resync run, the feedback deadline read. Returns the milliseconds after
   which a pass is owed though nothing comes back (a hold's deadline, the
   feedback deadline), 0xFFFFFFFF when none; a completion asks for the
   work entry itself.
   Context: work; lock not held. May wait (RdcuClBusFrame). */
ULONG RdcuAuEsWork(RDCUAU_ES *es);

/* Stops the stream: no transfer submitted from now, the pipes closed (each
   transfer completed first), what came back retired, the memory freed
   unless a transfer is kept (then es and its memory held for the rest of
   the run, the contract's rule, see RdcuAuEsStart), the alternate marked stopped for the pacing. Returns
   the failure that had ended the stream, RDCUCL_E_KEPT when a transfer is
   kept or when a device reset's gate refused the close of a pipe (the
   buffers held as for a kept transfer; the reset's own lifecycle is the
   front end's, a later step), else RDCUCL_OK. Idempotent.
   Context: work; lock not held. May wait. */
RDCUCL_STATUS RdcuAuEsStop(RDCUAU_ES *es);

/* The pacing's release of the alternate (question 360): alternate 0
   selected once the stream has been stopped ReleaseMs and the alternate
   held HoldMs. RDCUCL_OK with *wait_ms 0: done, or nothing to do;
   RDCUCL_OK with *wait_ms: call again after it; else the select's
   failure. Context: work; lock not held. May wait. */
RDCUCL_STATUS RdcuAuEsRelease(RDCUAU_ES *es, ULONG *wait_ms);

/* The counts. Context: work, serialised with the engine's other calls;
   lock not held. Never waits. */
void RdcuAuEsGetStats(RDCUAU_ES *es, RDCUAU_ES_STATS *stats);

/* After a device reset of the function (record 0043, section 11.5): the
   layer below has drained and closed the pipes, so their handles are
   forgotten and RdcuAuEsStop, which must follow, closes nothing (a handle
   the reset made invalid may already name a pipe opened since). Called
   once the reset has ended, every transfer back. Context: work,
   serialised with the engine's other calls; lock not held. Never
   waits. */
void RdcuAuEsForget(RDCUAU_ES *es);

#endif /* RDCUAUES_H */
