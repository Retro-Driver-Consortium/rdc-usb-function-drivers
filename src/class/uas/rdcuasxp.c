/*
 * rdcuasxp.c - the UAS core's transport engine (design record 0012,
 * sections 3 to 8), over the class-driver contract's lower edge
 * (src/include/rdcuclle.h) and beside edge (rdcuclsv.h).
 *
 * Written here after src/uas/uas_xport.c and the core's part of
 * src/uas/uas_fdo.c (the selection, REPORT LUNS, INQUIRY, the start)
 * from the xHCI98 3.6.0.0 snapshot, function by
 * function: a function here that carries one of the candidate's has its
 * name, or is the one the correspondence map
 * scripts/arrival-uas/uas-engine-map.json names (record 0012, section 11;
 * roadmap question 127), and the map places every function of the
 * candidate's six C files once. The others are this file's own: the
 * refused submit, the queues, the walk of one interface, the endpoint
 * lookup, the close of the pipes, the streams' set and start,
 * the instance's memory, the logical unit list, the two reads, the hold of
 * a unit's queue, an internal command against a deadline, the
 * instance's turn (uasTurnTake, uasTurnGive) and the completion of the
 * requests answered with no device contact (uasLocalDone). The candidate in
 * candidate/xhci98/uas is the comparison base. The map holds nothing
 * pending: every core row has its carrier here (roadmap question 487).
 *
 * This is record 0012, section 14, step 4, to its fifth sub-step:
 * streamless first, then streamed and the contract recovery, then the
 * device reset, with its restore, the recovery phase, the cycle and the
 * give-up, and the close of one logical unit, then the power entries of
 * record 0033 with the hold of a logical unit's queue, then a drive's own
 * settings (rdcuasif.h says what it carries).
 *
 * THE RULES, xHCI98's (uas_xport.c 1-79), kept:
 *
 * A COMMAND. Under the instance's lock (cls_lock) a queued request is
 * given a tag and a slot (uasPump); its transfers are built and marked
 * busy; the lock is dropped and they are submitted. Streamed (SuperSpeed
 * and faster): the status read and the data transfer are posted on stream
 * <tag> before the COMMAND IU, so the device may answer in any order;
 * tags 1 to the streams granted, one kept for task management (queue
 * depth granted - 1). Streamless (below SuperSpeed): one shared status
 * read stays posted while a command is in flight; a READ READY or WRITE
 * READY naming the tag releases the data transfer on the shared data
 * pipe; one command is in flight at a time (two tags, queue depth 1: the
 * second tag is task management's). The command ends on its SENSE IU or
 * a RESPONSE IU (uasStatusIu).
 *
 * OWNERSHIP. A slot is finished (uasFinish: the tag returned, the request
 * completed) only when it is idle: no transfer busy and no cancel call on
 * one still running (uasSlotIdle, uasCheckDone). Nothing waits out a
 * cancellation in order to free.
 *
 * TAGS AND THE DEVICE. A tag goes back to the allocator only when the
 * device has ended the command itself (its final IU), confirmed its end
 * (ABORT TASK or LOGICAL UNIT RESET answered), or lost it to a port reset
 * or a new configuration; a slot ended any other way is quarantined, its
 * tag held, and a quarantine is a reason for the device reset.
 *
 * CANCELLATION. RdcuClXferCancel is called with the lock dropped, on a
 * transfer marked under it (Cancelling, CancelRefs); until the call has
 * returned the transfer is not built again (uasActCancel, uasActRun).
 * Streamed, the status and data transfers of one tag are alone on their
 * stream; streamless, one command is in flight, so each data pipe and the
 * shared status read hold one transfer each: either way a cancel of one
 * of them ends no other; a COMMAND IU, which may share the command pipe
 * with other IUs, is cancelled only when its slot is ended (record 0012,
 * section 4.4).
 *
 * THE STREAM RECOVERY (record 0012, sections 4.7 and 6). On a contract
 * device (every stream pipe acknowledged at the open), a stream transfer's
 * cancel, in the same hold of the lock, owes the device the stream
 * recovery: the barrier the pump stops at (StreamOwed) and its pipe gated
 * (StreamGated), the layer below holding that pipe until it is reset
 * (UasStreamOnCancel). The recovery pass proves nothing is live
 * (uasStreamProofLocked, polled every 10 ms within one budget of 5 s) and
 * resets each gated pipe (uasResetPipe), or gives the device to the
 * device reset (uasStreamRecover). A device that is not a contract device
 * runs on after a stream's cancel.
 *
 * A REFUSED SUBMIT runs no completion (rdcuclle.h): it is that transfer's
 * failed end at once, in the act run, as uasXferDone faults a slot, and
 * RDCUCL_E_GONE marks the instance gone (record 0012, section 3; new code
 * with no counterpart in the candidate).
 *
 * RECOVERY (uasWork, the class table's Work, in work context): asked by a
 * timeout (the one-second tick, uasDeferred), a transfer failing, an abort
 * or reset request. Escalating: ABORT TASK (uasAbortTask), LOGICAL UNIT
 * RESET (uasResetLun), the device reset (uasResetDevice: every command
 * ended BUS_RESET, every pipe cancelled, RdcuClDevReset with the reset
 * entries, on a contract device the recovery phase). A reset or restore
 * that fails, or a phase with no answer, ends the instance (Dead) and owes
 * the cycle (uasCycleOwed); three resets for commands answered whose data
 * never came give the drive up (uasGiveUp).
 *
 * THE WAITS (record 0012, section 5) are RdcuClEventWait on an event in
 * the slot or the internal command, in work context only: a task
 * management function (3,000 ms), an internal command (its deadline) and
 * the close of a logical unit (its unit's requests, in steps of 1 s); and
 * RdcuClSleep, the stream recovery's 10 ms polls and the recovery phase's
 * 100 ms before a try made again. No work entry waits on another work
 * entry: the close of a logical unit does its recovery inline. A wait answered
 * RDCUCL_WAIT_CANCELLED means the host has begun the detach (rdcuclsv.h),
 * which comes before a signal: an answer that came with it is not taken.
 * The waiter closes admission under the lock (Stopping), leaves the slot's
 * transfers and tag to the cleanup it already has, and starts nothing
 * more: the pump and the recovery pass stop, no further function is sent,
 * a completion posts no data or status transfer, and an internal command
 * answers RDCUCL_E_CANCELLED, which REPORT LUNS, INQUIRY and Attach pass
 * up at once.
 *
 * Contexts are rdcuclle.h's words. "Lock held" names cls_lock: with it
 * held this file calls only what rdcuclsv.h allows (RdcuClUnlock,
 * RdcuClEventSet, RdcuClEventReset, RdcuClWakeWork, RdcuClTimerAt), and no
 * operation of the lower edge.
 *
 * C89, ASCII. No C library.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "rdcuasif.h"
#include "rdcuasdc.h"

/* xHCI98's uas.h 52-60. */
#define UAS_STATUS_BUFFER       288     /* a SENSE IU with all 252 sense bytes (16 + 252) */
#define UAS_MAX_TRANSFER        0x10000UL   /* the command size when the layer below answers none */
#define UAS_DEFAULT_TIMEOUT     30      /* seconds, a request that names none */
#define UAS_TMF_TIMEOUT_MS      3000UL
#define UAS_TICK_MS             1000UL

/* An internal command's own timeout, xHCI98's srb->TimeOutValue of 10 s
   (uas_xport.c 3346), here also the bound of its wait: inside Attach no
   tick runs (rdcuclen.h), so the wait is what ends it (question 490). */
#define UAS_ICMD_TIMEOUT_S      10UL
#define UAS_ICMD_SENSE          32UL
/* An internal command's data: a vital product data page read whole
   (UAS_ID_PAGE_BYTES), the largest; REPORT LUNS takes 8 + 8 per unit. */
#define UAS_ICMD_BUFFER         255UL

/* The sleep hold and the wake check (uas_xport.c 3445-3454): each phase's
   deadline, the drain's poll, the wait for a unit becoming ready, the
   tries of one identity read, a page's bytes. */
#define UAS_POWER_PHASE_MS      30000UL
#define UAS_POWER_POLL_MS       10UL
#define UAS_POWER_READY_MS      500UL
#define UAS_ID_TRIES            4UL
#define UAS_ID_PAGE_BYTES       255UL

/* The transfers a slot owns (uas.h 81-84). */
#define UAS_XFER_COMMAND        0
#define UAS_XFER_STATUS         1
#define UAS_XFER_DATA           2
#define UAS_XFERS               3

/* The stream pipes, as StreamGated's bits (xHCI98's UAS_STREAM_STATUS,
   _DATA_IN and _DATA_OUT, uas_streams.h), and as the set the stream
   operations take. */
#define UAS_SG_STATUS           0UL
#define UAS_SG_DATA_IN          1UL
#define UAS_SG_DATA_OUT         2UL
#define UAS_SG_PIPES            3UL

/* The stream recovery's proof: 10 ms polls, one budget of five seconds for
   the whole step, which no intermediate answer restarts (uas_xport.c
   2210-2211). */
#define UAS_STREAM_POLL_MS      10UL
#define UAS_STREAM_POLLS        500UL

/* Slot states (uas.h 106-109). */
#define UAS_SLOT_FREE           0UL
#define UAS_SLOT_ACTIVE         1UL
#define UAS_SLOT_FINAL          2UL

/* What a held recovery request asks: Core[3] of a ctl request points at
   one of these two markers (their addresses, not their values). */
static const UCHAR uasAskAbort = 1;
static const UCHAR uasAskResetLun = 2;
static const UCHAR uasAskResetDevice = 4;
/* Core[3] of a host's request that RdcuUasSubmit accepted: counted in its
   unit's LunRequests until its completion has run (uasRequestDone). */
static const UCHAR uasCounted = 3;
/* Core[2] of a host's request RdcuUasSubmit took to be answered with no
   device contact (uasSrbNoAta): ATA PASS-THROUGH for a drive set so, or a
   drive's own refusal replayed. */
static const UCHAR uasLocalNoAta = 5;
static const UCHAR uasLocalReplay = 6;

/* The class table's settings, by their index (uasSettings; record 0012,
   section 11, question 129). */
#define UAS_SET_NO_ATA          0UL     /* RdcUsbUasNoAtaPassThrough */
#define UAS_SET_FAST_RESET      1UL     /* RdcUsbUasFastReset */
#define UAS_SETTINGS            2UL

/* The recovery phase (uas_xport.c 2351-2353): each TEST UNIT READY's own
   deadline, and the wait before a try made again. */
#define UAS_PHASE_DEADLINE_MS   5000UL
#define UAS_PHASE_RETRY_MS      100UL

/* The close of a logical unit waits for its requests in steps of this
   length, until none is left or the wait is cancelled. */
#define UAS_CLOSE_WAIT_MS       1000UL

/* What a recovery pass does next (uasRecoveryNext). */
#define UAS_RECOVER_NONE        0UL
#define UAS_RECOVER_RESET       1UL
#define UAS_RECOVER_REQUEST     2UL
#define UAS_RECOVER_TIMEOUT     3UL
#define UAS_RECOVER_STREAM      4UL     /* StreamOwed */

/* uasTmf's answer when its wait was cancelled: not a response code (those
   are a byte), so never uasTmfOk. */
#define UAS_RC_TMF_CANCELLED    0x100UL

/* An internal command's state (uas_xport.c 98-100). */
#define UAS_ICMD_WAITING        0UL
#define UAS_ICMD_ABANDONED      1UL
#define UAS_ICMD_DONE           2UL

struct RdcuClInst;
struct UasSlot;

/* One bulk transfer (UAS_XFER, uas.h 87-104): the lower edge's
   description with the engine's own fields beside it. */
typedef struct UasXfer {
    RDCUCL_XFER         X;
    struct RdcuClInst  *Inst;
    struct UasSlot     *Slot;           /* NULL: the shared status read */
    ULONG               Kind;
    BOOLEAN             Busy;           /* accepted, Complete not yet run */
    BOOLEAN             Cancelling;     /* this engine cancelled it */
    BOOLEAN             Kept;           /* completed RDCUCL_E_KEPT: the layer below's for the run */
    UCHAR               Reserved;
    LONG                CancelRefs;     /* RdcuClXferCancel calls not yet returned */
} UAS_XFER;

/* One command or task management function in flight, indexed by its tag
   (UAS_SLOT, uas.h 114-163, with the request in place of the IRP and SRB). */
typedef struct UasSlot {
    ULONG               Tag;
    ULONG               State;
    BOOLEAN             Tmf;
    BOOLEAN             DataIn;
    BOOLEAN             DataPosted;
    BOOLEAN             NeedsData;
    BOOLEAN             TimedOut;
    BOOLEAN             Failed;
    BOOLEAN             Aborted;
    BOOLEAN             ResponseOnly;
    BOOLEAN             TmfSignalled;
    BOOLEAN             TmfWaiting;     /* a waiter on TmfDone, the TmfDone pointer's place */
    BOOLEAN             Finishing;
    BOOLEAN             Quarantine;
    BOOLEAN             FinalReset;
    BOOLEAN             Kept;           /* a transfer of it kept: its tag held for the run */
    UCHAR               Reserved[2];
    RDCUUAS_REQ        *Request;
    RDCUUAS_REQ        *AbortReq;       /* AbortIrp's place */
    ULONG               Lun;
    LONG                TimeLeft;       /* seconds */
    ULONG               DataLength;
    ULONG               Transferred;
    ULONG               ScsiStatus;
    ULONG               SenseLength;
    ULONG               ResponseCode;
    ULONG               FinalSrbStatus;
    ULONG               StartedAt;
    ULONG               FinalAt;
    ULONG               AgedMs;         /* RdcuClClockMs to which its timeout has been aged */
    ULONG               FinalMs;        /* RdcuClClockMs when its final IU came */
    RDCUCL_EVENT        TmfDone;        /* in the slot, not on a stack (record 0012, section 4.6) */
    UCHAR               Iu[UAS_IU_COMMAND_LENGTH];
    UCHAR               Stat[UAS_STATUS_BUFFER];    /* its status read's, streamed */
    UAS_XFER            Xfer[UAS_XFERS];
} UAS_SLOT;

/* An internal command (UAS_ICMD, uas_xport.c 102-113): its own request,
   buffer and sense, and how its waiter and its finish meet. */
typedef struct UasIcmd {
    RDCUCL_EVENT        Done;
    ULONG               State;          /* the lock's */
    BOOLEAN             Own;            /* the recovery command, given back and not freed (uasIcmdTake) */
    BOOLEAN             Recovery;       /* the recovery phase's: the pump starts it past the barrier */
    BOOLEAN             Answered;       /* it ended on a final IU of the device's */
    UCHAR               Reserved;
    RDCUUAS_REQ         Req;
    UCHAR               Sense[UAS_ICMD_SENSE];
    UCHAR               Buffer[UAS_ICMD_BUFFER];
} UAS_ICMD;

/* The instance: UAS_FDO's engine part (uas.h 219-402). */
struct RdcuClInst {
    RDCUCL_HOST        *Host;
    RDCUCL_DEV         *Dev;
    ULONG               Speed;
    UAS_CONFIG_INFO     Info;
    const UCHAR        *Ep[UAS_PIPES];      /* by pipe id - 1, inside the configuration */
    RDCUCL_PIPE        *Pipe[UAS_PIPES];
    BOOLEAN             Selected;           /* the UAS alternate selected */
    BOOLEAN             Started;
    BOOLEAN             Stopping;
    BOOLEAN             Gone;
    BOOLEAN             Dead;
    BOOLEAN             Streamed;
    BOOLEAN             Recovering;
    BOOLEAN             RecoveryQueued;
    BOOLEAN             TickArmed;
    BOOLEAN             Kept;               /* a transfer or a close answered RDCUCL_E_KEPT */
    BOOLEAN             FastProgress;
    BOOLEAN             StreamsOpen;        /* RdcuClStreamsOpen answered OK, not yet closed */
    BOOLEAN             StreamContract;     /* every stream pipe acknowledged */
    BOOLEAN             StreamOwed;         /* the stream recovery owed: the pump's barrier */
    BOOLEAN             StreamTmfFailed;    /* a function answered, not a success: no proof */
    BOOLEAN             Attaching;          /* inside Attach: no reset entry can be given the instance yet */
    BOOLEAN             InReset;            /* between ResetBegin and ResetEnd: nothing posted, the pump held */
    BOOLEAN             OwnReset;           /* the reset running is this instance's own (uasResetDevice) */
    BOOLEAN             CycleOwed;          /* a failed reset owes the cycle (uasCycleOwed) */
    BOOLEAN             RecoveryCommands;   /* the recovery phase: its own commands alone pass the barrier */
    BOOLEAN             RecoveryIcmdBusy;   /* RecoveryIcmd taken */
    BOOLEAN             Holding;            /* a Suspend's hold: the pump starts only internal commands */
    BOOLEAN             Sealed;             /* QUIET answered: no recovery queued or run until unsealed */
    BOOLEAN             NoAtaPt;            /* RdcUsbUasNoAtaPassThrough as Attach read it */
    BOOLEAN             FastReset;          /* RdcUsbUasFastReset as Attach read it */
    BOOLEAN             FastArmed;          /* an ABORT TASK answered at FastAt, no progress since */
    UCHAR               Reserved2[3];
    ULONG               FastAt;             /* Seconds at that answer */
    ULONG               AtaRefused[RDCUUAS_MAX_LUNS];   /* UAS_ATA_REFUSED_* the drive answered, by place */
    RDCUUAS_REQ        *LHead;              /* answered with no device contact, for uasLocalDone */
    RDCUUAS_REQ        *LTail;
    ULONG               StreamGated;        /* bit UAS_SG_*: a pipe held until reset */
    ULONG               Granted;            /* streams open on each stream pipe, streamed */
    ULONG               StreamCounters[RDCUUAS_SCTRS];
    ULONG               CommandBytes;
    UAS_TAGS            Tags;
    ULONG               Quarantined;        /* bit (tag - 1) */
    ULONG               QueueDepth;
    ULONG               Active;
    RDCUUAS_REQ        *QHead;              /* queued, linked through Core[0] */
    RDCUUAS_REQ        *QTail;
    RDCUUAS_REQ        *RHead;              /* held recovery requests */
    RDCUUAS_REQ        *RTail;
    UAS_SLOT            Slots[UAS_MAX_TAGS + 1];
    UAS_XFER            SharedStatus;
    UCHAR               SharedBuffer[UAS_STATUS_BUFFER];
    ULONG               Counters[RDCUUAS_CTRS];
    ULONG               Seconds;
    /* the telemetry's counts (uasTeleCount) and the failure ring
       (uasFailNote; record 0037, sections 17.3 and 17.4), all under the
       lock */
    ULONG               ActiveMax;
    ULONG               DataCommands;
    ULONG               DataLo;
    ULONG               DataHi;
    ULONG               LengthMax;
    ULONG               Hist[UAS_TELE_BUCKETS];
    ULONG               DepthHist[UAS_TELE_DEPTHS];
    ULONG               FailCount;
    RDCUUAS_FAIL        Fail[RDCUUAS_FAIL_RECORDS];
    ULONG               TickMs;             /* RdcuClClockMs of the last second counted */
    ULONG               FinalResets[UAS_FINAL_DIRS];
    ULONG               PipeStreams;        /* the streams the pipes were opened for (uasOpenPipes) */
    ULONG               LunCount;
    ULONG               Lun[RDCUUAS_MAX_LUNS];
    UCHAR               Inquiry[RDCUUAS_MAX_LUNS][RDCUUAS_INQUIRY_LENGTH];
    BOOLEAN             LunOpen[RDCUUAS_MAX_LUNS];      /* a unit's admission (UasEngineOpenLun) */
    BOOLEAN             LunHeld[RDCUUAS_MAX_LUNS];      /* its queue held (RdcuUasHoldLun; QueueLocked) */
    UAS_LUN_ID          Id[RDCUUAS_MAX_LUNS];           /* its identity as the last sleep read it (the PDO's Id) */
    ULONG               Flushed;            /* the last Suspend's flushes answered */
    ULONG               FlushRefused;       /* and refused with CHECK CONDITION */
    ULONG               LunRequests[RDCUUAS_MAX_LUNS];  /* its requests not yet completed (uasRequestDone) */
    RDCUCL_EVENT        LunIdle[RDCUUAS_MAX_LUNS];      /* set when that count reaches 0 */
    UAS_ICMD            RecoveryIcmd;       /* the recovery phase's own command (uasIcmdTake) */
    RDCUCL_EVENT        Turn;               /* set: no turn taken (uasTurnTake) */
    struct UasDeadline *Bound;              /* Suspend's deadline over its passes; NULL otherwise (the turn's holder) */
};

/* A deadline over RdcuClClockMs (UAS_DEADLINE): the clock is monotonic
   (rdcuclsv.h), so the time spent is the difference of two reads. */
typedef struct UasDeadline {
    ULONG               Start;
    ULONG               Budget;
} UAS_DEADLINE;

/* What one locked section decided, run after it (UAS_ACT, uas_xport.c
   81-89). */
typedef struct UasAct {
    UAS_XFER           *Submit[4];
    ULONG               SubmitCount;
    UAS_XFER           *Cancel[UAS_XFERS + 1];
    ULONG               CancelCount;
    UAS_SLOT           *Finish[2];
    ULONG               FinishCount;
    BOOLEAN             Recover;
    UCHAR               Reserved[3];
} UAS_ACT;

static void uasPump(RDCUCL_INST *u);
static void uasFinish(RDCUCL_INST *u, UAS_SLOT *slot);
static void uasIcmdDone(RDCUCL_INST *u, UAS_ICMD *ic);
static void uasXferDone(RDCUCL_XFER *xx);
static void uasActRun(RDCUCL_INST *u, UAS_ACT *a);

/* ------------------------------------------------------------------ */
/* Small helpers                                                      */
/* ------------------------------------------------------------------ */

/* UasZero and UasCopy (uas_entry.c 55-77): no C library in a core. */
static void UasZero(PVOID p, ULONG n)
{
    PUCHAR b = (PUCHAR)p;

    while (n-- != 0) {
        *b++ = 0;
    }
}

static void UasCopy(PVOID dst, const void *src, ULONG n)
{
    PUCHAR d = (PUCHAR)dst;
    const UCHAR *s = (const UCHAR *)src;

    while (n-- != 0) {
        *d++ = *s++;
    }
}

static void uasActInit(UAS_ACT *a)
{
    UasZero(a, sizeof(*a));
}

/* Lock held. */
static void uasActSubmit(UAS_ACT *a, UAS_XFER *x)
{
    if (a->SubmitCount < 4) {
        a->Submit[a->SubmitCount++] = x;
    }
}

/* Lock held. A busy transfer this engine means to cancel: marked, and
   held against reuse until the RdcuClXferCancel call has returned. On a
   contract device a stream transfer's cancel also owes the device the
   stream recovery, in this same hold, before the transfer is cancelled or
   its slot finished: the barrier the pump stops at, its pipe gated, and
   the recovery asked unless one is running, to which a cancel made during
   it belongs (uasActCancel, 150-188; UasStreamOnCancel). */
static void uasActCancel(UAS_ACT *a, UAS_XFER *x)
{
    RDCUCL_INST *u;
    ULONG which;
    ULONG so;

    if (x->Busy && !x->Cancelling && a->CancelCount < UAS_XFERS + 1) {
        x->Cancelling = TRUE;
        x->CancelRefs++;
        a->Cancel[a->CancelCount++] = x;
        u = x->Inst;
        so = UasStreamOnCancel((ULONG)(u->StreamContract && u->Started),
                               (u->Streamed && x->Slot != NULL &&
                                (x->Kind == UAS_XFER_STATUS ||
                                 x->Kind == UAS_XFER_DATA)) ? 1UL : 0UL,
                               (ULONG)u->Recovering);
        if ((so & UAS_SO_OWE) != 0) {
            which = (x->Kind == UAS_XFER_STATUS) ? UAS_SG_STATUS
                    : x->Slot->DataIn            ? UAS_SG_DATA_IN
                                                 : UAS_SG_DATA_OUT;
            u->StreamOwed = TRUE;
            u->StreamGated |= 1UL << which;
        }
        if ((so & UAS_SO_ASK) != 0) {
            a->Recover = TRUE;
        }
    }
}

/* Lock held. Whether a recovery pass needs asking for; marks it asked.
   While a Suspend's seal stands, only the removal rundown may run.
   uasUnseal asks for the recovery that waited (uasWantRecovery, 192-202). */
static BOOLEAN uasWantRecovery(RDCUCL_INST *u)
{
    if (!u->Started || u->RecoveryQueued || (u->Sealed && !u->Gone)) {
        return FALSE;
    }
    u->RecoveryQueued = TRUE;
    return TRUE;
}

/* Lock held. No transfer of the slot's busy or under a cancel call. */
static BOOLEAN uasSlotIdle(UAS_SLOT *slot)
{
    ULONG i;

    for (i = 0; i < UAS_XFERS; i++) {
        if (slot->Xfer[i].Busy || slot->Xfer[i].CancelRefs != 0) {
            return FALSE;
        }
    }
    return TRUE;
}

/* Lock held. Whether any slot still waits on a status IU: the condition
   for keeping the streamless shared read posted. */
static BOOLEAN uasNeedShared(RDCUCL_INST *u)
{
    ULONG t;
    UAS_SLOT *slot;

    for (t = 1; t <= u->Tags.Count; t++) {
        slot = &u->Slots[t];
        if (slot->State == UAS_SLOT_ACTIVE && !slot->Aborted &&
            !slot->Failed) {
            return TRUE;
        }
    }
    return FALSE;
}

/* Lock held. The one place a slot is let go, and only when it is idle (uasCheckDone, 242-273). */
static void uasCheckDone(RDCUCL_INST *u, UAS_SLOT *slot, UAS_ACT *a)
{
    if (slot->State == UAS_SLOT_FREE || !uasSlotIdle(slot)) {
        return;
    }
    if (slot->Tmf) {
        if (slot->Aborted) {
            if (slot->Quarantine || slot->Kept) {
                u->Quarantined |= 1UL << (slot->Tag - 1);
            } else {
                (void)UasTagFree(&u->Tags, slot->Tag);
            }
            slot->Tmf = FALSE;
            slot->State = UAS_SLOT_FREE;
        } else if ((slot->State == UAS_SLOT_FINAL || slot->Failed) &&
                   !slot->TmfSignalled && slot->TmfWaiting) {
            slot->TmfSignalled = TRUE;
            RdcuClEventSet(u->Host, &slot->TmfDone);
        }
        return;
    }
    if (slot->Finishing) {
        return;
    }
    if ((slot->Aborted && slot->FinalSrbStatus != 0) ||
        (slot->State == UAS_SLOT_FINAL && !slot->Failed && !slot->Aborted)) {
        if (a->FinishCount < 2) {
            slot->Finishing = TRUE;
            a->Finish[a->FinishCount++] = slot;
        }
    }
}

/* Lock held. Builds one bulk transfer and marks it busy; the caller has
   checked it is neither busy nor under a cancel. The direction is the
   endpoint's; an IN allows a short transfer (uasXferBuild, 279-303). */
static void uasXferBuild(UAS_XFER *x, RDCUCL_PIPE *pipe, PVOID buffer,
                         ULONG length, BOOLEAN in)
{
    x->X.Pipe = pipe;
    x->X.Buffer = buffer;
    x->X.Length = length;
    x->X.Flags = in ? RDCUCL_XF_SHORT_OK : 0;
    x->X.StreamId = 0;
    x->X.Packets = NULL;
    x->X.PacketCount = 0;
    x->X.StartFrame = 0;
    x->X.Complete = uasXferDone;
    x->X.Context = x;
    x->X.Status = RDCUCL_OK;
    x->X.Actual = 0;
    x->Busy = TRUE;
    x->Cancelling = FALSE;
}

/* Lock held. The status read for a slot (uasPostStatus, 305-327): on its
   own stream when streamed, the slot's own buffer; streamless, the shared
   read, posted only if not already. Never once admission is closed (a
   cancelled wait or the stop): a completion after that submits nothing. */
static void uasPostStatus(RDCUCL_INST *u, UAS_SLOT *slot, UAS_ACT *a)
{
    UAS_XFER *x;

    if (u->Streamed) {
        if (slot == NULL) {
            return;
        }
        x = &slot->Xfer[UAS_XFER_STATUS];
    } else {
        x = &u->SharedStatus;
    }
    if (u->Stopping || u->InReset || x->Busy || x->CancelRefs != 0 ||
        x->Kept) {
        return;
    }
    if (u->Streamed) {
        uasXferBuild(x, u->Pipe[UAS_PIPE_STATUS - 1], slot->Stat,
                     UAS_STATUS_BUFFER, TRUE);
        x->X.StreamId = slot->Tag;
    } else {
        uasXferBuild(x, u->Pipe[UAS_PIPE_STATUS - 1], u->SharedBuffer,
                     UAS_STATUS_BUFFER, TRUE);
    }
    uasActSubmit(a, x);
}

/* Lock held. On the tag's stream when streamed. Never once admission is
   closed, as uasPostStatus. */
static void uasPostData(RDCUCL_INST *u, UAS_SLOT *slot, UAS_ACT *a)
{
    UAS_XFER *x;

    x = &slot->Xfer[UAS_XFER_DATA];
    if (u->Stopping || u->InReset || x->Busy || x->CancelRefs != 0 ||
        x->Kept || slot->DataPosted || !slot->NeedsData) {
        return;
    }
    uasXferBuild(x, u->Pipe[slot->DataIn ? UAS_PIPE_DATA_IN - 1
                                         : UAS_PIPE_DATA_OUT - 1],
                 slot->Request->Buffer, slot->DataLength, slot->DataIn);
    if (u->Streamed) {
        x->X.StreamId = slot->Tag;
    }
    slot->DataPosted = TRUE;
    uasActSubmit(a, x);
}

/* Lock held. */
static void uasPostIu(RDCUCL_INST *u, UAS_SLOT *slot, ULONG length,
                      UAS_ACT *a)
{
    UAS_XFER *x;

    x = &slot->Xfer[UAS_XFER_COMMAND];
    uasXferBuild(x, u->Pipe[UAS_PIPE_COMMAND - 1], slot->Iu, length, FALSE);
    uasActSubmit(a, x);
}

/* Lock held. Marks a slot failed and asks for recovery. */
static void uasSlotFault(UAS_SLOT *slot, UAS_ACT *a)
{
    if (slot->State == UAS_SLOT_FREE || slot->Aborted) {
        return;
    }
    slot->Failed = TRUE;
    if (!slot->Tmf) {
        a->Recover = TRUE;
    }
}

/* Lock held. A transfer that ended in failure and that this engine did
   not cancel: its slot faulted, or, for the shared status read, every
   slot waiting on it (uasXferDone, 1196-1208). */
static void uasXferFault(RDCUCL_INST *u, UAS_XFER *x, UAS_ACT *a)
{
    ULONG t;

    if (x->Slot != NULL) {
        uasSlotFault(x->Slot, a);
        return;
    }
    for (t = 1; t <= u->Tags.Count; t++) {
        if (u->Slots[t].State != UAS_SLOT_FREE) {
            uasSlotFault(&u->Slots[t], a);
        }
    }
}

/* No lock held. A submit the layer below refused: no completion will
   run, so the transfer is the engine's at once and its refusal is its
   failed end (record 0012, section 3, "A refused submit"); RDCUCL_E_GONE
   also marks the instance gone. */
static void uasXferRefused(RDCUCL_INST *u, UAS_XFER *x, RDCUCL_STATUS st)
{
    UAS_ACT a;
    RDCUCL_TOKEN tok;
    ULONG t;

    uasActInit(&a);
    tok = RdcuClLock(u->Host);
    x->Busy = FALSE;
    x->Cancelling = FALSE;
    if (st == RDCUCL_E_GONE) {
        u->Gone = TRUE;
        a.Recover = TRUE;
    }
    uasXferFault(u, x, &a);
    if (x->Slot != NULL) {
        uasCheckDone(u, x->Slot, &a);
    } else {
        for (t = 1; t <= u->Tags.Count; t++) {
            uasCheckDone(u, &u->Slots[t], &a);
        }
    }
    RdcuClUnlock(u->Host, tok);
    uasActRun(u, &a);
}

/*
 * No lock held: runs what a locked section decided (uasActRun, 371-410).
 * Each RdcuClXferCancel is followed, under the lock, by dropping that
 * transfer's CancelRefs and looking again at what the cancel was holding
 * back: the slot, which may now be idle, or the shared read, which may be
 * wanted again.
 */
static void uasActRun(RDCUCL_INST *u, UAS_ACT *a)
{
    UAS_ACT after;
    UAS_XFER *x;
    RDCUCL_STATUS st;
    RDCUCL_TOKEN tok;
    BOOLEAN queue;
    ULONG i;

    for (i = 0; i < a->SubmitCount; i++) {
        x = a->Submit[i];
        st = RdcuClXferSubmit(&x->X);
        if (st != RDCUCL_OK) {
            uasXferRefused(u, x, st);
        }
    }
    for (i = 0; i < a->CancelCount; i++) {
        x = a->Cancel[i];
        RdcuClXferCancel(&x->X);
        uasActInit(&after);
        tok = RdcuClLock(u->Host);
        x->CancelRefs--;
        if (x->Slot != NULL) {
            uasCheckDone(u, x->Slot, &after);
        } else if (!u->Gone && uasNeedShared(u)) {
            uasPostStatus(u, NULL, &after);
        }
        RdcuClUnlock(u->Host, tok);
        uasActRun(u, &after);
    }
    for (i = 0; i < a->FinishCount; i++) {
        uasFinish(u, a->Finish[i]);
    }
    if (a->Recover) {
        tok = RdcuClLock(u->Host);
        queue = uasWantRecovery(u);
        RdcuClUnlock(u->Host, tok);
        if (queue) {
            RdcuClWakeWork(u->Host);
        }
    }
    if (a->FinishCount != 0) {
        uasPump(u);
    }
}

/* ------------------------------------------------------------------ */
/* Completing a request                                               */
/* ------------------------------------------------------------------ */

/* Lock held. The place of a logical unit in the list, RDCUUAS_MAX_LUNS
   when it is not listed. */
static ULONG uasLunIndex(RDCUCL_INST *u, ULONG lun)
{
    ULONG i;

    for (i = 0; i < u->LunCount; i++) {
        if (u->Lun[i] == lun) {
            return i;
        }
    }
    return RDCUUAS_MAX_LUNS;
}

/* No lock held. A unit's request has completed: its count drops, and at 0
   the close waiting on it is told (uasRequestDone, 425-439). */
static void uasRequestDone(RDCUCL_INST *u, ULONG lun)
{
    RDCUCL_TOKEN tok;
    ULONG i;

    tok = RdcuClLock(u->Host);
    i = uasLunIndex(u, lun);
    if (i < RDCUUAS_MAX_LUNS) {
        if (u->LunRequests[i] != 0) {
            u->LunRequests[i]--;
        }
        if (u->LunRequests[i] == 0) {
            RdcuClEventSet(u->Host, &u->LunIdle[i]);
        }
    }
    RdcuClUnlock(u->Host, tok);
}

/* No lock held. The request's end: an internal command's waiter told, or
   the host's completion run, then its unit's count dropped
   (uasCompleteRequest, 442-497). What the count needs is read first: the
   request is the host's again once its completion has started. */
static void uasCompleteRequest(RDCUCL_INST *u, RDCUUAS_REQ *req)
{
    UAS_ICMD *ic;
    BOOLEAN counted;
    ULONG lun;

    ic = (UAS_ICMD *)req->Core[1];
    if (ic != NULL) {
        uasIcmdDone(u, ic);
        return;
    }
    counted = (BOOLEAN)(req->Core[3] == (PVOID)&uasCounted);
    lun = req->Lun;
    req->Complete(req);
    if (counted) {
        uasRequestDone(u, lun);
    }
}

/* A request that never reached a slot, or a held recovery request. */
static void uasFailRequest(RDCUCL_INST *u, RDCUUAS_REQ *req, ULONG srbStatus)
{
    req->SrbStatus = srbStatus;
    req->ScsiStatus = 0;
    req->SenseLength = 0;
    req->Transferred = 0;
    uasCompleteRequest(u, req);
}

/* Lock held. Whether a request is admitted (uasAdmit, 576-595). */
static BOOLEAN uasAdmit(RDCUCL_INST *u)
{
    return (BOOLEAN)(u->Started && !u->Stopping && !u->Gone && !u->Dead);
}

/* The queue and the held recovery requests, linked through Core[0].
   Lock held. */
static void uasQueuePut(RDCUUAS_REQ **head, RDCUUAS_REQ **tail,
                        RDCUUAS_REQ *req)
{
    req->Core[0] = NULL;
    if (*tail != NULL) {
        (*tail)->Core[0] = req;
    } else {
        *head = req;
    }
    *tail = req;
}

static BOOLEAN uasQueueTake(RDCUUAS_REQ **head, RDCUUAS_REQ **tail,
                            RDCUUAS_REQ *req)
{
    RDCUUAS_REQ *prev = NULL;
    RDCUUAS_REQ *at;

    for (at = *head; at != NULL; prev = at, at = (RDCUUAS_REQ *)at->Core[0]) {
        if (at == req) {
            if (prev != NULL) {
                prev->Core[0] = at->Core[0];
            } else {
                *head = (RDCUUAS_REQ *)at->Core[0];
            }
            if (*tail == at) {
                *tail = prev;
            }
            at->Core[0] = NULL;
            return TRUE;
        }
    }
    return FALSE;
}

/* The response codes a COMMAND IU can be refused with, as the answer's
   status (uasResponseStatus, 597-612). */
static ULONG uasResponseStatus(ULONG code)
{
    switch (code) {
    case UAS_RC_OVERLAPPED_TAG:
        return RDCUUAS_SRB_BUSY;
    case UAS_RC_INCORRECT_LUN:
        return RDCUUAS_SRB_INVALID_LUN;
    default:
        return RDCUUAS_SRB_ERROR;
    }
}

/* The upward interface's numbers are the decisions' and the slots' own
   (rdcuasif.h): the buckets, the slot states the ring carries, and the
   sense an answer with no device contact writes. */
typedef char uasCheckTele[(UAS_TELE_BUCKETS == RDCUUAS_TELE_BUCKETS &&
                           UAS_TELE_DEPTHS == RDCUUAS_TELE_DEPTHS &&
                           UAS_SLOT_ACTIVE == 1 && UAS_SLOT_FINAL == 2 &&
                           UAS_INVALID_CDB_SENSE <= RDCUUAS_FAIL_SENSE) ? 1 : -1];

/* The failure ring (record 0037, section 17.3; uasFailOrigin,
   uasFailXfers and uasFailNoteLocked, 610-679): which kind of request,
   and what a command's transfers were doing when it was noted. Lock
   held. */
static ULONG uasFailOrigin(const RDCUUAS_REQ *req)
{
    if (req == NULL || req->Core[1] != NULL) {
        return (req == NULL) ? RDCUUAS_FAIL_O_CLASS : RDCUUAS_FAIL_O_INTERNAL;
    }
    if ((req->Flags & RDCUUAS_RF_PROGRAM) != 0) {
        return RDCUUAS_FAIL_O_PROGRAM;
    }
    return RDCUUAS_FAIL_O_CLASS;
}

static ULONG uasFailXfers(const UAS_SLOT *slot)
{
    ULONG m;
    ULONG i;

    m = 0;
    if (slot->Xfer[UAS_XFER_STATUS].Busy) {
        m |= RDCUUAS_FAIL_X_STATUS;
    }
    if (slot->Xfer[UAS_XFER_DATA].Busy) {
        m |= RDCUUAS_FAIL_X_DATA;
    }
    if (slot->Xfer[UAS_XFER_COMMAND].Busy) {
        m |= RDCUUAS_FAIL_X_COMMAND;
    }
    for (i = 0; i < UAS_XFERS; i++) {
        if (slot->Xfer[i].Cancelling || slot->Xfer[i].CancelRefs != 0) {
            m |= RDCUUAS_FAIL_X_CANCELLING;
        }
    }
    if (slot->State == UAS_SLOT_FINAL) {
        m |= RDCUUAS_FAIL_X_FINAL;
    }
    if (slot->DataPosted) {
        m |= RDCUUAS_FAIL_X_DATA_POSTED;
    }
    return m;
}

/* One entry, the oldest overwritten: slot, when there is one, gives the
   tag, state, transfers and data length; req the origin, the operation
   code, the timeout and, with no slot, the length. Lock held. */
static void uasFailNote(RDCUCL_INST *u, const UAS_SLOT *slot,
                        const RDCUUAS_REQ *req, ULONG event, ULONG srbStatus,
                        ULONG scsiStatus, const UCHAR *sense,
                        ULONG senseLength)
{
    RDCUUAS_FAIL *f;
    ULONG n;

    f = &u->Fail[u->FailCount % RDCUUAS_FAIL_RECORDS];
    f->Event = event;
    f->Origin = uasFailOrigin(req);
    f->Tag = (slot != NULL) ? slot->Tag : 0;
    f->Opcode = (req != NULL && req->CdbLength != 0) ? req->Cdb[0] : 0;
    f->SrbStatus = RDCUUAS_SRB_STATUS(srbStatus);
    f->ScsiStatus = scsiStatus;
    f->SlotState = (slot != NULL) ? slot->State : 0;
    f->Xfers = (slot != NULL) ? uasFailXfers(slot) : 0;
    f->TimeoutS = (req != NULL && slot != NULL) ? req->TimeoutS : 0;
    f->Length = (slot != NULL) ? slot->DataLength
                               : ((req != NULL) ? req->Length : 0);
    f->At = u->Seconds;
    n = (sense != NULL) ? senseLength : 0;
    if (n > RDCUUAS_FAIL_SENSE) {
        n = RDCUUAS_FAIL_SENSE;
    }
    UasZero(f->Sense, sizeof(f->Sense));
    if (n != 0) {
        UasCopy(f->Sense, sense, n);
    }
    f->SenseLength = n;
    u->FailCount++;
}

/* An ATA PASS-THROUGH RdcuUasSubmit takes for an answer with no device
   contact (UasEngineNoteLocal and UasEngineNoteReplay, 681-720): event 5
   or 9, the answer's own whole sense whatever the request has room for,
   no slot and no timeout. Lock held. */
static void uasFailNoteLocal(RDCUCL_INST *u, const RDCUUAS_REQ *req,
                             BOOLEAN replay)
{
    UCHAR sense[RDCUUAS_FAIL_SENSE];
    ULONG n;

    n = replay ? UasInvalidOpcodeSense(sense, sizeof(sense))
               : UasInvalidCdbSense(sense, sizeof(sense));
    uasFailNote(u, NULL, req,
                replay ? RDCUUAS_FAIL_E_REPLAYED : RDCUUAS_FAIL_E_LOCAL,
                RDCUUAS_SRB_ERROR, UAS_SCSI_CHECK_CONDITION, sense, n);
}

/*
 * No lock held. A command slot uasCheckDone handed over: idle, ended by
 * its final IU or by recovery or teardown. The request gets its answer,
 * the tag goes back (or is quarantined), the request completes
 * (uasFinish, 724-816). A status other than SUCCESS or DATA_OVERRUN is
 * noted in the failure ring (uasFailNote) before the slot is freed.
 */
static void uasFinish(RDCUCL_INST *u, UAS_SLOT *slot)
{
    RDCUUAS_REQ *req;
    RDCUCL_TOKEN tok;
    ULONG st;
    BOOLEAN sense;
    BOOLEAN busy;

    req = slot->Request;
    sense = FALSE;
    busy = FALSE;
    req->SenseLength = 0;
    if (slot->Kept) {
        /* Its buffer stays the layer below's for the run (roadmap
           question 126): a status of its own, which the host must not take
           for an ordinary failure. */
        st = RDCUUAS_SRB_KEPT;
        req->ScsiStatus = 0;
    } else if (slot->FinalSrbStatus != 0) {
        st = slot->FinalSrbStatus;
        req->ScsiStatus = 0;
    } else if (slot->ResponseOnly) {
        st = uasResponseStatus(slot->ResponseCode);
        req->ScsiStatus = 0;
    } else {
        st = UasSrbStatus(slot->ScsiStatus, slot->DataLength,
                          slot->Transferred);
        req->ScsiStatus = slot->ScsiStatus;
        sense = (BOOLEAN)(slot->ScsiStatus == UAS_SCSI_CHECK_CONDITION);
        if (st == RDCUUAS_SRB_ERROR && slot->SenseLength != 0) {
            st |= RDCUUAS_SRB_AUTOSENSE_VALID;
            req->SenseLength = slot->SenseLength;
        }
        busy = (BOOLEAN)(st == RDCUUAS_SRB_BUSY);
    }
    req->Transferred = (slot->NeedsData && !slot->Kept) ? slot->Transferred : 0;
    req->SrbStatus = st;

    tok = RdcuClLock(u->Host);
    if (req->Core[1] != NULL) {
        /* An internal command: whether the device itself ended it, the
           recovery phase's question (uasInternalCommandAs's answered). */
        ((UAS_ICMD *)req->Core[1])->Answered =
            (BOOLEAN)(!slot->Kept && slot->FinalSrbStatus == 0);
    }
    if (RDCUUAS_SRB_STATUS(st) == RDCUUAS_SRB_SUCCESS ||
        RDCUUAS_SRB_STATUS(st) == RDCUUAS_SRB_DATA_OVERRUN) {
        u->FastProgress = TRUE;
    } else {
        /* a KEPT answer is ENDED with this core's status 38h: its
           command did not end GOOD (question 1093) */
        uasFailNote(u, slot, req,
                    (slot->Kept || slot->FinalSrbStatus != 0) ? RDCUUAS_FAIL_E_ENDED
                    : slot->ResponseOnly ? RDCUUAS_FAIL_E_REFUSED
                    : sense ? RDCUUAS_FAIL_E_SENSE : RDCUUAS_FAIL_E_OTHER,
                    st, req->ScsiStatus, req->Sense,
                    ((st & RDCUUAS_SRB_AUTOSENSE_VALID) != 0) ? req->SenseLength : 0);
    }
    if (sense) {
        u->Counters[RDCUUAS_CTR_SENSE]++;
    }
    if (busy) {
        u->Counters[RDCUUAS_CTR_BUSY]++;
    }
    if (slot->Quarantine || slot->Kept) {
        u->Quarantined |= 1UL << (slot->Tag - 1);
    } else {
        (void)UasTagFree(&u->Tags, slot->Tag);
    }
    if (u->Active != 0) {
        u->Active--;
    }
    slot->State = UAS_SLOT_FREE;
    slot->Request = NULL;
    RdcuClUnlock(u->Host, tok);

    uasCompleteRequest(u, req);
}

/* ------------------------------------------------------------------ */
/* Starting commands                                                  */
/* ------------------------------------------------------------------ */

/* Lock held. A command started, counted by the commands in flight with it
   and by its data length (uasTeleCount, 911-925; record 0037, section
   17.4). */
static void uasTeleCount(RDCUCL_INST *u, const UAS_SLOT *slot)
{
    if (u->Active > u->ActiveMax) {
        u->ActiveMax = u->Active;
    }
    u->DepthHist[UasTeleDepthBucket(u->Active)]++;
    if (!slot->NeedsData) {
        return;
    }
    u->DataCommands++;
    UasTeleAdd64(&u->DataLo, &u->DataHi, slot->DataLength);
    if (slot->DataLength > u->LengthMax) {
        u->LengthMax = slot->DataLength;
    }
    u->Hist[UasTeleBucket(slot->DataLength)]++;
}

/* Lock held. A slot's flags for a new command or TMF (uasSlotReset, 818-848). */
static void uasSlotReset(UAS_SLOT *slot)
{
    slot->Tmf = FALSE;
    slot->DataIn = FALSE;
    slot->DataPosted = FALSE;
    slot->NeedsData = FALSE;
    slot->TimedOut = FALSE;
    slot->Failed = FALSE;
    slot->Aborted = FALSE;
    slot->ResponseOnly = FALSE;
    slot->TmfSignalled = FALSE;
    slot->TmfWaiting = FALSE;
    slot->Finishing = FALSE;
    slot->Quarantine = FALSE;
    slot->FinalReset = FALSE;
    slot->AbortReq = NULL;
    slot->Request = NULL;
    slot->DataLength = 0;
    slot->Transferred = 0;
    slot->ScsiStatus = 0;
    slot->SenseLength = 0;
    slot->ResponseCode = 0;
    slot->FinalSrbStatus = 0;
    slot->FinalAt = 0;
}

/* The data direction of a request (uasSlotPrepare's, 850-909): the
   host's, or for UAS_DIR_NONE with a data phase the CDB's own. */
static ULONG uasDirection(const RDCUUAS_REQ *req)
{
    if (req->Length == 0) {
        return UAS_DIR_NONE;
    }
    if (req->Direction == UAS_DIR_IN || req->Direction == UAS_DIR_OUT) {
        return req->Direction;
    }
    return UasCdbDataDirection(req->Cdb, req->CdbLength);
}

/*
 * Lock held. Fills a free slot from a request. Returns 0 when it is ready
 * to go, or the status to fail the request with. RdcuUasSubmit has
 * refused what this would refuse, so for a host's request it answers 0.
 */
static ULONG uasSlotPrepare(UAS_SLOT *slot, RDCUUAS_REQ *req)
{
    ULONG dir;

    uasSlotReset(slot);
    slot->Request = req;
    slot->Lun = req->Lun;
    /* Clamped, so a timeout from 0x80000000 up is not a negative count
       that ends the request at the first tick. */
    if (req->TimeoutS == 0) {
        slot->TimeLeft = UAS_DEFAULT_TIMEOUT;
    } else if (req->TimeoutS > 0x7FFFFFFFUL) {
        slot->TimeLeft = 0x7FFFFFFFL;
    } else {
        slot->TimeLeft = (LONG)req->TimeoutS;
    }
    if (req->Length != 0) {
        dir = uasDirection(req);
        if (dir == UAS_DIR_NONE) {
            return RDCUUAS_SRB_INVALID_REQUEST;
        }
        slot->NeedsData = TRUE;
        slot->DataIn = (BOOLEAN)(dir == UAS_DIR_IN);
        slot->DataLength = req->Length;
    }
    if (UasIuBuildCommand(slot->Iu, sizeof(slot->Iu), slot->Tag, req->Lun,
                          req->Attribute, req->Cdb, req->CdbLength) == 0) {
        return RDCUUAS_SRB_INVALID_REQUEST;
    }
    return 0;
}

/*
 * No lock held. Starts queued requests while the queue depth and the tags
 * allow (uasPump, 936-1050). Context: deferred or work. The stream
 * recovery owed is a barrier as a running recovery is (UasPumpBarrier);
 * the recovery phase (RecoveryCommands) lets its own commands alone past
 * both (uasPump, 958-1000). A device reset running holds it (InReset).
 * It takes the first request that may start, not only the head (uasPump,
 * 986-1001): while a Suspend's hold stands only an internal command, and a
 * held unit's request only with RDCUUAS_RF_PAST_HOLD.
 */
static void uasPump(RDCUCL_INST *u)
{
    RDCUUAS_REQ *req;
    RDCUUAS_REQ *failReq;
    UAS_SLOT *slot;
    UAS_ACT a;
    RDCUCL_TOKEN tok;
    ULONG tag;
    ULONG fail;

    for (;;) {
        uasActInit(&a);
        failReq = NULL;
        fail = 0;
        tok = RdcuClLock(u->Host);
        if (!u->Started || u->Stopping || u->InReset ||
            UasPumpBarrier(u->Recovering, u->StreamOwed,
                           (ULONG)u->RecoveryCommands,
                           (ULONG)(u->Dead || u->Gone))) {
            RdcuClUnlock(u->Host, tok);
            return;
        }
        if (u->Dead || u->Gone) {
            req = u->QHead;
            if (req == NULL) {
                RdcuClUnlock(u->Host, tok);
                return;
            }
            (void)uasQueueTake(&u->QHead, &u->QTail, req);
            RdcuClUnlock(u->Host, tok);
            uasFailRequest(u, req, RDCUUAS_SRB_NO_DEVICE);
            continue;
        }
        if (u->Active >= u->QueueDepth) {
            RdcuClUnlock(u->Host, tok);
            return;
        }
        for (req = u->QHead; req != NULL;
             req = (RDCUUAS_REQ *)req->Core[0]) {
            if ((!u->Holding || req->Core[1] != NULL) &&
                (!u->RecoveryCommands ||
                 (req->Core[1] != NULL &&
                  ((UAS_ICMD *)req->Core[1])->Recovery)) &&
                (req->Core[1] != NULL ||
                 !u->LunHeld[uasLunIndex(u, req->Lun)] ||
                 (req->Flags & RDCUUAS_RF_PAST_HOLD) != 0)) {
                break;
            }
        }
        if (req == NULL) {
            RdcuClUnlock(u->Host, tok);
            return;
        }
        tag = UasTagAlloc(&u->Tags);
        if (tag == 0) {
            RdcuClUnlock(u->Host, tok);
            return;
        }
        (void)uasQueueTake(&u->QHead, &u->QTail, req);
        slot = &u->Slots[tag];
        fail = uasSlotPrepare(slot, req);
        if (fail != 0) {
            (void)UasTagFree(&u->Tags, tag);
            uasSlotReset(slot);
            failReq = req;
        } else {
            slot->State = UAS_SLOT_ACTIVE;
            slot->StartedAt = u->Seconds;
            slot->AgedMs = RdcuClClockMs();
            u->Active++;
            u->Counters[RDCUUAS_CTR_COMMANDS]++;
            uasTeleCount(u, slot);
            uasPostStatus(u, slot, &a);
            if (u->Streamed) {
                uasPostData(u, slot, &a);
            }
            uasPostIu(u, slot, UAS_IU_COMMAND_LENGTH, &a);
        }
        RdcuClUnlock(u->Host, tok);
        if (failReq != NULL) {
            uasFailRequest(u, failReq, fail);
            continue;
        }
        uasActRun(u, &a);
    }
}

/* ------------------------------------------------------------------ */
/* Completions                                                        */
/* ------------------------------------------------------------------ */

/* Lock held. One status IU read: dispatch it by tag (uasStatusIu,
   1069-1165). A drive's refusal of ATA PASS-THROUGH (UasAtaRefusal) is
   recorded for its unit from the IU itself, whatever sense the request
   asked for, until the unit is opened again (RdcuUasOpenLun). */
static void uasStatusIu(RDCUCL_INST *u, UAS_XFER *x, UAS_ACT *a)
{
    UAS_IU_INFO iu;
    UAS_SLOT *target;
    RDCUUAS_REQ *req;
    PUCHAR buffer;
    ULONG parsed;
    ULONG copy;
    ULONG refused;
    ULONG i;

    buffer = (x->Slot != NULL) ? x->Slot->Stat : u->SharedBuffer;
    parsed = UasIuParse(buffer, x->X.Actual, &iu);
    target = NULL;
    if (parsed == UAS_PARSE_OK && iu.Tag >= 1 && iu.Tag <= u->Tags.Count &&
        u->Slots[iu.Tag].State == UAS_SLOT_ACTIVE &&
        !u->Slots[iu.Tag].Aborted) {
        target = &u->Slots[iu.Tag];
    }
    if (target == NULL || (x->Slot != NULL && target != x->Slot)) {
        u->Counters[RDCUUAS_CTR_PROTOCOL]++;
        if (x->Slot != NULL) {
            uasSlotFault(x->Slot, a);
        }
        return;
    }

    switch (iu.Id) {
    case UAS_IU_SENSE:
        if (target->Tmf) {
            u->Counters[RDCUUAS_CTR_PROTOCOL]++;
            uasSlotFault(target, a);
            return;
        }
        target->ScsiStatus = iu.Status;
        target->SenseLength = 0;
        req = target->Request;
        /* Read from the IU before any cancel or recovery can replace the
           request's outcome (uasStatusIu, 1110-1116). */
        refused = UasAtaRefusal(req->Cdb, req->CdbLength, iu.Status,
                                buffer + UAS_IU_SENSE_HEADER, iu.SenseLength);
        i = uasLunIndex(u, target->Lun);
        if (refused != 0 && i < RDCUUAS_MAX_LUNS) {
            u->AtaRefused[i] |= refused;
        }
        if (iu.SenseLength != 0 && req->Sense != NULL &&
            req->SenseRoom != 0 && (req->Flags & RDCUUAS_RF_NO_SENSE) == 0) {
            copy = iu.SenseLength;
            if (copy > req->SenseRoom) {
                copy = req->SenseRoom;
            }
            UasCopy(req->Sense, buffer + UAS_IU_SENSE_HEADER, copy);
            target->SenseLength = copy;
        }
        target->State = UAS_SLOT_FINAL;
        target->FinalAt = u->Seconds;
        target->FinalMs = RdcuClClockMs();
        if (iu.Status != UAS_SCSI_GOOD) {
            uasActCancel(a, &target->Xfer[UAS_XFER_DATA]);
        }
        break;

    case UAS_IU_RESPONSE:
        target->ResponseCode = iu.ResponseCode;
        target->State = UAS_SLOT_FINAL;
        target->FinalAt = u->Seconds;
        target->FinalMs = RdcuClClockMs();
        if (!target->Tmf) {
            target->ResponseOnly = TRUE;
            u->Counters[RDCUUAS_CTR_PROTOCOL]++;
            uasActCancel(a, &target->Xfer[UAS_XFER_DATA]);
        }
        break;

    case UAS_IU_READ_READY:
    case UAS_IU_WRITE_READY:
        if (target->Tmf || !target->NeedsData ||
            target->DataIn != (BOOLEAN)(iu.Id == UAS_IU_READ_READY)) {
            u->Counters[RDCUUAS_CTR_PROTOCOL]++;
            uasSlotFault(target, a);
            return;
        }
        /* Streamed, the data transfer went out with the command and the
           READY is only the device catching up; streamless, it releases
           the data phase. */
        uasPostData(u, target, a);
        break;

    default:
        u->Counters[RDCUUAS_CTR_PROTOCOL]++;
        uasSlotFault(target, a);
        break;
    }
}

/*
 * The completion of every transfer (uasXferDone, 1172-1246), in deferred
 * context (or a host's stall and poll), outside every lock. A short IN
 * completes RDCUCL_OK with Actual below Length (RDCUCL_XF_SHORT_OK), and
 * Actual is what the IU parse and the request read (record 0012, section
 * 7). RDCUCL_E_CANCELLED after this engine's cancel is no fault; any
 * other failure on a transfer it did not cancel faults its slot.
 */
static void uasXferDone(RDCUCL_XFER *xx)
{
    UAS_XFER *x;
    RDCUCL_INST *u;
    UAS_SLOT *slot;
    UAS_ACT a;
    RDCUCL_TOKEN tok;
    BOOLEAN ok;
    BOOLEAN cancelled;
    ULONG t;

    x = (UAS_XFER *)xx->Context;
    u = x->Inst;
    slot = x->Slot;
    uasActInit(&a);
    ok = (BOOLEAN)(xx->Status == RDCUCL_OK);

    tok = RdcuClLock(u->Host);
    x->Busy = FALSE;
    cancelled = x->Cancelling;
    x->Cancelling = FALSE;
    if (xx->Status == RDCUCL_E_GONE) {
        u->Gone = TRUE;
        a.Recover = TRUE;
    }
    if (xx->Status == RDCUCL_E_KEPT) {
        /* Kept by the layer below for the run (rdcuclle.h, the drain
           rule): never built again, its slot's tag held and the request
           answered RDCUUAS_SRB_KEPT (uasFinish), the instance's memory never
           freed (uasFreeInstance). */
        x->Kept = TRUE;
        u->Kept = TRUE;
        if (slot != NULL) {
            slot->Kept = TRUE;
        }
    }

    if (!ok) {
        if (!cancelled) {
            uasXferFault(u, x, &a);
        }
    } else if (x->Kind == UAS_XFER_STATUS) {
        uasStatusIu(u, x, &a);
    } else if (x->Kind == UAS_XFER_DATA) {
        slot->Transferred = xx->Actual;
        if (UasDataDelivered(1, xx->Actual)) {
            UasFinalClear(u->FinalResets,
                          slot->DataIn ? UAS_FINAL_DIR_IN : UAS_FINAL_DIR_OUT);
        }
    }

    /* Keep reading status while something still waits for it: streamed,
       the slot whose stream it is, after a READY; streamless, any. */
    if (x->Kind == UAS_XFER_STATUS && !u->Gone && slot == NULL &&
        uasNeedShared(u)) {
        uasPostStatus(u, NULL, &a);
    }
    if (x->Kind == UAS_XFER_STATUS && !u->Gone && slot != NULL &&
        u->Streamed && slot->State == UAS_SLOT_ACTIVE && !slot->Failed &&
        !slot->Aborted) {
        uasPostStatus(u, slot, &a);
    }

    if (slot != NULL) {
        uasCheckDone(u, slot, &a);
    } else {
        for (t = 1; t <= u->Tags.Count; t++) {
            uasCheckDone(u, &u->Slots[t], &a);
        }
    }
    RdcuClUnlock(u->Host, tok);

    uasActRun(u, &a);
}

/* ------------------------------------------------------------------ */
/* The tick                                                           */
/* ------------------------------------------------------------------ */

/* Lock held. The next run of the tick asked of the host's one deadline
   service (uasArmTimer, 1428-1435), once (record 0012, section 4.5). */
static void uasArmTimer(RDCUCL_INST *u)
{
    if (!u->Stopping && !u->TickArmed) {
        u->TickArmed = TRUE;
        RdcuClTimerAt(u->Host, UAS_TICK_MS);
    }
}

/*
 * The class table's Deferred, once a second (uasTick, 1437-1537): the
 * seconds counted, each command's timeout aged, the final-timeout rules
 * applied, recovery asked. The host enters no Deferred once a detach has
 * begun and lets none run into Detach (rdcuclen.h, draft 0.3), which is
 * what section 4.5's counted arming had to give; TickArmed keeps one run
 * asked at a time (roadmap question 489). With RdcUsbUasFastReset, a
 * command whose final IU is in and whose data transfer's cancel has not
 * come back counts the seconds since its final IU by the clock instead of
 * its timeout, and at UAS_FAST_CANCEL_WAIT asks the device reset
 * (Failed), not an ABORT TASK the device has no task for (uasTick,
 * 1469-1488; UasFinalCancelDue);
 * each timeout and faster reset noted in the failure ring as it is found
 * (uasFailNote), the bus's records being the front end's. While a cycle is
 * owed each run asks a pass.
 */
static void uasDeferred(RDCUCL_INST *u)
{
    UAS_SLOT *slot;
    RDCUCL_TOKEN tok;
    BOOLEAN queue;
    BOOLEAN expired;
    ULONG now;
    ULONG elapsed;
    ULONG aged;
    ULONG final;
    ULONG t;

    queue = FALSE;
    expired = FALSE;
    tok = RdcuClLock(u->Host);
    u->TickArmed = FALSE;
    if (!u->Started || u->Stopping) {
        RdcuClUnlock(u->Host, tok);
        return;
    }
    /* The seconds that have passed by the clock, not the runs: a run may
       come late (rdcuclsv.h, RdcuClTimerAt). The instance's count and each
       command's timeout are aged each from its own mark, the remainder
       kept for the next run, so a command started just before a late run
       is charged only its own time. */
    now = RdcuClClockMs();
    elapsed = (now - u->TickMs) / UAS_TICK_MS;
    u->TickMs += elapsed * UAS_TICK_MS;
    u->Seconds += elapsed;
    for (t = 1; t <= u->Tags.Count; t++) {
        slot = &u->Slots[t];
        if (slot->State == UAS_SLOT_FREE || slot->Tmf || slot->TimedOut ||
            slot->Failed || slot->Aborted || slot->Finishing) {
            continue;
        }
        aged = (now - slot->AgedMs) / UAS_TICK_MS;
        if (aged == 0) {
            continue;
        }
        if (aged > 0x7FFFFFFFUL) {
            aged = 0x7FFFFFFFUL;
        }
        slot->AgedMs += aged * UAS_TICK_MS;
        if (u->FastReset && slot->State == UAS_SLOT_FINAL &&
            ((slot->Xfer[UAS_XFER_DATA].Busy &&
              slot->Xfer[UAS_XFER_DATA].Cancelling) ||
             slot->Xfer[UAS_XFER_DATA].CancelRefs != 0)) {
            /* The wait from the final IU by the clock: its data transfer's
               cancel was asked in the hold that read it (uasStatusIu), so
               no time before the cancel counts, however late this run. */
            if (UasFinalCancelDue(1, 1, 1,
                                  (now - slot->FinalMs) / UAS_TICK_MS)) {
                uasFailNote(u, slot, slot->Request, RDCUUAS_FAIL_E_FAST_RESET, 0,
                            slot->ScsiStatus, NULL, 0);
                slot->Failed = TRUE;
                expired = TRUE;
            }
            continue;
        }
        slot->TimeLeft -= (LONG)aged;
        if (slot->TimeLeft <= 0) {
            final = UasFinalTimeoutDue(
                (ULONG)(slot->State == UAS_SLOT_FINAL),
                (ULONG)(slot->Xfer[UAS_XFER_DATA].Busy ||
                        slot->Xfer[UAS_XFER_DATA].Cancelling ||
                        slot->Xfer[UAS_XFER_DATA].CancelRefs != 0),
                (now - slot->FinalMs) / UAS_TICK_MS);
            if (final == UAS_FINAL_TIMEOUT_WAIT) {
                slot->TimeLeft = 0;
                continue;
            }
            slot->TimedOut = TRUE;
            u->Counters[RDCUUAS_CTR_TIMEOUTS]++;
            /* what was still outstanding when it ran out */
            uasFailNote(u, slot, slot->Request, RDCUUAS_FAIL_E_TIMEOUT, 0,
                        slot->ScsiStatus, NULL, 0);
            if (final == UAS_FINAL_TIMEOUT_RESET) {
                slot->FinalReset = TRUE;
                slot->Failed = TRUE;
            }
            expired = TRUE;
        }
    }
    /* A cycle refused for want of resources is asked again each second
       while it is owed (uasTick, 1522-1524). */
    if (expired || u->CycleOwed) {
        queue = uasWantRecovery(u);
    }
    uasArmTimer(u);
    RdcuClUnlock(u->Host, tok);
    if (queue) {
        RdcuClWakeWork(u->Host);
    }
}

/* ------------------------------------------------------------------ */
/* Ending slots                                                       */
/* ------------------------------------------------------------------ */

/* Lock held. Ends one command slot with srbStatus: marked aborted, its
   busy transfers (and the shared read, when nothing else needs it) put up
   for cancelling, and finished here if it is already idle, otherwise by
   the completion that makes it idle (uasEndSlotLocked, 1547-1566). */
static void uasEndSlotLocked(RDCUCL_INST *u, UAS_SLOT *slot, ULONG srbStatus,
                             BOOLEAN quarantine, UAS_ACT *a)
{
    ULONG i;

    if (slot->State == UAS_SLOT_FREE || slot->Tmf || slot->Finishing ||
        slot->Aborted) {
        return;
    }
    slot->Aborted = TRUE;
    slot->Quarantine = (BOOLEAN)(quarantine || slot->Kept);
    slot->FinalSrbStatus = srbStatus;
    for (i = 0; i < UAS_XFERS; i++) {
        uasActCancel(a, &slot->Xfer[i]);
    }
    if (!u->Streamed && !uasNeedShared(u)) {
        uasActCancel(a, &u->SharedStatus);
    }
    uasCheckDone(u, slot, a);
}

/* Every command of one logical unit (all when lun is ~0), the test and
   the end in one hold of the lock per slot (uasEndLun, 1570-1587). */
static void uasEndLun(RDCUCL_INST *u, ULONG lun, ULONG srbStatus,
                      BOOLEAN quarantine)
{
    UAS_ACT a;
    RDCUCL_TOKEN tok;
    ULONG t;

    for (t = 1; t <= UAS_MAX_TAGS; t++) {
        uasActInit(&a);
        tok = RdcuClLock(u->Host);
        if (lun == (ULONG)~0UL || u->Slots[t].Lun == lun) {
            uasEndSlotLocked(u, &u->Slots[t], srbStatus, quarantine, &a);
        }
        RdcuClUnlock(u->Host, tok);
        uasActRun(u, &a);
    }
}

/* Every command ended with srbStatus, and every task management
   function's transfers cancelled so its waiter returns (uasAbortAll,
   1589-1613). */
static void uasAbortAll(RDCUCL_INST *u, ULONG srbStatus, BOOLEAN quarantine)
{
    UAS_ACT a;
    RDCUCL_TOKEN tok;
    ULONG t;
    ULONG i;

    uasEndLun(u, (ULONG)~0UL, srbStatus, quarantine);
    for (t = 0; t <= UAS_MAX_TAGS; t++) {
        uasActInit(&a);
        tok = RdcuClLock(u->Host);
        if (t == 0) {
            uasActCancel(&a, &u->SharedStatus);
        } else if (u->Slots[t].State != UAS_SLOT_FREE && u->Slots[t].Tmf) {
            u->Slots[t].Failed = TRUE;
            for (i = 0; i < UAS_XFERS; i++) {
                uasActCancel(&a, &u->Slots[t].Xfer[i]);
            }
            uasCheckDone(u, &u->Slots[t], &a);
        }
        RdcuClUnlock(u->Host, tok);
        uasActRun(u, &a);
    }
}

/* ------------------------------------------------------------------ */
/* The turn of the functions that recover                             */
/* ------------------------------------------------------------------ */

/*
 * Work, Suspend, Resume and RdcuUasCloseLun each drive the device's
 * recovery (Recovering, the slots' functions, the device reset), and none
 * may run beside another. The host runs the class table's entries one at
 * a time, but a host may call RdcuUasCloseLun from a thread of its own (a
 * WDM front end's stop or removal of a unit) while its executor runs Work.
 * So each takes the instance's turn first, a synchronization event set
 * when no turn is taken, and gives it back when it returns: a call that
 * finds the turn taken waits for the one holding it, which waits on
 * nothing of the caller's (completions, deadlines, the lower edge), so the
 * wait ends. On a host whose calls all run on one executor the turn is
 * always free when taken, so no work entry waits on another (record 0012,
 * section 5). The turn is new code with no counterpart in the candidate,
 * where the worker and the close met by the FDO's lock and events.
 */

/* TRUE with the turn taken; FALSE when the wait was cancelled (the detach
   begun), admission then closed. Work context; lock not held. */
static BOOLEAN uasTurnTake(RDCUCL_INST *u)
{
    RDCUCL_TOKEN tok;

    for (;;) {
        switch (RdcuClEventWait(u->Host, &u->Turn, UAS_CLOSE_WAIT_MS)) {
        case RDCUCL_WAIT_SIGNALLED:
            return TRUE;
        case RDCUCL_WAIT_CANCELLED:
            tok = RdcuClLock(u->Host);
            u->Stopping = TRUE;
            RdcuClUnlock(u->Host, tok);
            return FALSE;
        default:
            break;
        }
    }
}

static void uasTurnGive(RDCUCL_INST *u)
{
    RdcuClEventSet(u->Host, &u->Turn);
}

/* ------------------------------------------------------------------ */
/* Recovery (work context)                                            */
/* ------------------------------------------------------------------ */

static BOOLEAN uasTmfOk(ULONG code)
{
    return (BOOLEAN)(code == UAS_RC_TMF_COMPLETE ||
                     code == UAS_RC_TMF_SUCCEEDED);
}

/*
 * One task management function, waited for (uasTmf, 1662-1736). Returns
 * the response code, or UAS_RC_TMF_FAILED when it could not be sent or no
 * answer came. The answer is decided from the slot under the lock, not
 * from the wait: a RESPONSE parsed after the timeout still counts. When
 * the waiter gives up the slot is marked aborted, its transfers
 * cancelled, and it releases its own tag once idle, quarantined when
 * unanswered (uasCheckDone). A cancelled wait (the detach begun) closes
 * admission and answers UAS_RC_TMF_CANCELLED, even when a RESPONSE came
 * with it; the slot is let go as above.
 */
static ULONG uasTmf(RDCUCL_INST *u, ULONG function, ULONG lun, ULONG taskTag)
{
    UAS_SLOT *slot;
    UAS_ACT a;
    RDCUCL_TOKEN tok;
    BOOLEAN answered;
    ULONG tag;
    ULONG code;
    ULONG length;
    ULONG wait;
    ULONG i;

    uasActInit(&a);
    tok = RdcuClLock(u->Host);
    tag = UasTagAlloc(&u->Tags);
    if (tag == 0 || u->Gone) {
        if (tag != 0) {
            (void)UasTagFree(&u->Tags, tag);
        }
        RdcuClUnlock(u->Host, tok);
        return UAS_RC_TMF_FAILED;
    }
    slot = &u->Slots[tag];
    uasSlotReset(slot);
    UasZero(slot->Iu, sizeof(slot->Iu));
    length = UasIuBuildTaskMgmt(slot->Iu, sizeof(slot->Iu), tag, function,
                                taskTag, lun);
    slot->Tmf = TRUE;
    slot->TmfWaiting = TRUE;
    RdcuClEventReset(u->Host, &slot->TmfDone);
    slot->ResponseCode = UAS_RC_TMF_FAILED;
    slot->Lun = lun;
    slot->State = UAS_SLOT_ACTIVE;
    /* Counted as sent: one that found no tag (above) is not. */
    u->Counters[function == UAS_TMF_LOGICAL_UNIT_RESET
                    ? RDCUUAS_CTR_LUN_RESETS : RDCUUAS_CTR_ABORTS]++;
    uasPostStatus(u, slot, &a);
    uasPostIu(u, slot, length, &a);
    RdcuClUnlock(u->Host, tok);
    uasActRun(u, &a);

    wait = RdcuClEventWait(u->Host, &slot->TmfDone, UAS_TMF_TIMEOUT_MS);

    uasActInit(&a);
    tok = RdcuClLock(u->Host);
    answered = (BOOLEAN)(slot->State == UAS_SLOT_FINAL && !slot->Failed);
    code = answered ? slot->ResponseCode : UAS_RC_TMF_FAILED;
    /* No proof of an ended task for the stream recovery (uasTmf,
       1716-1719). */
    if (answered && !uasTmfOk(code) && u->StreamContract) {
        u->StreamTmfFailed = TRUE;
    }
    if (wait == RDCUCL_WAIT_CANCELLED) {
        u->Stopping = TRUE;
        code = UAS_RC_TMF_CANCELLED;
    }
    /* An unanswered function may still be live in the device under its
       tag. */
    slot->TmfWaiting = FALSE;
    slot->Quarantine = (BOOLEAN)!answered;
    if (slot->Kept) {
        slot->Quarantine = TRUE;    /* a kept transfer: its tag held for the run */
    }
    slot->Aborted = TRUE;
    slot->State = UAS_SLOT_FINAL;
    for (i = 0; i < UAS_XFERS; i++) {
        uasActCancel(&a, &slot->Xfer[i]);
    }
    if (!u->Streamed && !uasNeedShared(u)) {
        uasActCancel(&a, &u->SharedStatus);
    }
    uasCheckDone(u, slot, &a);
    RdcuClUnlock(u->Host, tok);
    uasActRun(u, &a);
    return code;
}

/* Lock held. Every quarantined tag back to the allocator: a port reset has
   taken every task the device held (uasReleaseQuarantine, 1745-1755). */
static void uasReleaseQuarantine(RDCUCL_INST *u)
{
    ULONG t;

    for (t = 1; t <= u->Tags.Count; t++) {
        if ((u->Quarantined & (1UL << (t - 1))) != 0) {
            (void)UasTagFree(&u->Tags, t);
        }
    }
    u->Quarantined = 0;
}

/*
 * The cycle a failed reset owes (uasCycleOwed, 1774-1806):
 * RdcuClDevReset of kind RDCUCL_RESET_CYCLE (record 0012, section 4.7,
 * step 5), in place of the bus's resume request and CYCLE_PORT. Refused
 * for want of resources (RDCUCL_E_NOMEM), it stays owed and the tick asks
 * a pass each second while it is (uasDeferred); any other answer ends the
 * debt, RDCUCL_E_NOT_SUPPLIED (a layer below with no cycle) leaving the
 * device Dead until it is unplugged. Nothing is owed once the engine has
 * stopped or the device is gone; while a Suspend's seal stands it waits
 * for the seal to be lifted. Work context.
 */
static void uasCycleOwed(RDCUCL_INST *u)
{
    RDCUCL_TOKEN tok;
    RDCUCL_STATUS st;
    BOOLEAN owed;

    tok = RdcuClLock(u->Host);
    if (!u->Started || u->Stopping || u->Gone) {
        u->CycleOwed = FALSE;
    }
    owed = (BOOLEAN)(u->CycleOwed && !u->Sealed);
    RdcuClUnlock(u->Host, tok);
    if (!owed) {
        return;
    }
    st = RdcuClDevReset(u->Dev, RDCUCL_RESET_CYCLE);
    if (st == RDCUCL_E_NOMEM) {
        return;
    }
    tok = RdcuClLock(u->Host);
    u->CycleOwed = FALSE;
    RdcuClUnlock(u->Host, tok);
}

static BOOLEAN uasRecoveryPhase(RDCUCL_INST *u);

/* The four pipes, those open, each RdcuClPipeCancel'd: it returns once
   every transfer of its pipe has completed, as cancelled or kept (record
   0012, section 4.7, step 2), in place of uasWaitAllFree's 5 s poll. TRUE
   when none answered RDCUCL_E_KEPT. Work context. */
static BOOLEAN uasCancelPipes(RDCUCL_INST *u)
{
    BOOLEAN drained;
    ULONG id;

    drained = TRUE;
    for (id = 0; id < UAS_PIPES; id++) {
        if (u->Pipe[id] != NULL &&
            RdcuClPipeCancel(u->Pipe[id]) == RDCUCL_E_KEPT) {
            drained = FALSE;
        }
    }
    return drained;
}

/*
 * The last resort (uasResetDevice, 1818-1880; record 0012, section 4.7):
 * every command ended BUS_RESET (NO_DEVICE when the device has gone) and
 * every function's waiter released (uasAbortAll), every transfer back
 * (uasCancelPipes), then RdcuClDevReset of kind RDCUCL_RESET_PORT, inside
 * which the adapter runs this instance's reset entries (uasResetBegin,
 * uasResetRestore, uasResetEnd: the quarantine released, the stream
 * obligations cleared, the alternate, pipes and streams restored). On a
 * contract device the recovery phase follows. TRUE when the device is
 * back. FALSE with the instance Dead and the cycle owed (step 5) when the
 * reset or its restore failed or the phase had no answer; FALSE with
 * nothing more done when the device has gone or the phase's wait was
 * cancelled (the detach begun).
 *
 * Inside Attach the host has no instance to give the reset entries until
 * Attach returns, so no reset is asked there: the instance ends as a
 * failed reset ends it, with no cycle, and the attach fails (roadmap
 * question 644). Work context; Recovering held, or inside Attach.
 */
static BOOLEAN uasResetDevice(RDCUCL_INST *u)
{
    RDCUCL_TOKEN tok;
    RDCUCL_STATUS st;
    BOOLEAN attaching;
    BOOLEAN gone;
    BOOLEAN contract;
    BOOLEAN stopped;

    tok = RdcuClLock(u->Host);
    attaching = u->Attaching;
    if (attaching) {
        u->Dead = TRUE;
    }
    RdcuClUnlock(u->Host, tok);
    if (attaching) {
        uasAbortAll(u, RDCUUAS_SRB_NO_DEVICE, TRUE);
        return FALSE;
    }
    tok = RdcuClLock(u->Host);
    gone = u->Gone;
    RdcuClUnlock(u->Host, tok);
    uasAbortAll(u, gone ? RDCUUAS_SRB_NO_DEVICE : RDCUUAS_SRB_BUS_RESET,
                FALSE);
    tok = RdcuClLock(u->Host);
    gone = u->Gone;
    RdcuClUnlock(u->Host, tok);
    if (gone) {
        return FALSE;
    }
    (void)uasCancelPipes(u);
    tok = RdcuClLock(u->Host);
    u->Counters[RDCUUAS_CTR_PORT_RESETS]++;
    u->OwnReset = TRUE;
    RdcuClUnlock(u->Host, tok);
    st = RdcuClDevReset(u->Dev, RDCUCL_RESET_PORT);
    tok = RdcuClLock(u->Host);
    u->OwnReset = FALSE;
    if (st != RDCUCL_OK) {
        u->Dead = TRUE;
        if (st == RDCUCL_E_GONE) {
            u->Gone = TRUE;
        }
        u->CycleOwed = (BOOLEAN)(u->Started && !u->Gone);
        RdcuClUnlock(u->Host, tok);
        uasCycleOwed(u);
        return FALSE;
    }
    contract = u->StreamContract;
    RdcuClUnlock(u->Host, tok);
    if (contract && !uasRecoveryPhase(u)) {
        /* No device answer after a successful reset: Dead, the cycle owed;
           a phase ended by a cancelled wait owes nothing, the detach
           having begun. */
        tok = RdcuClLock(u->Host);
        stopped = u->Stopping;
        if (!stopped) {
            u->Dead = TRUE;
            u->CycleOwed = (BOOLEAN)(u->Started && !u->Gone);
        }
        RdcuClUnlock(u->Host, tok);
        if (!stopped) {
            uasCycleOwed(u);
        }
        return FALSE;
    }
    return TRUE;
}

/*
 * The give-up, before a device reset (uasGiveUp, 1894-1953): for the
 * commands still live whose timeout asked the reset after their final IU
 * (FinalReset), with fewer than three such resets in their direction since
 * data last moved, the reset goes ahead, counted once (FALSE). With three,
 * the drive is given up (TRUE): every command ended NO_DEVICE, the
 * instance Dead with no cycle, unless its transfers did not all come back
 * (a pipe's cancel answered kept), when the cycle is owed. No such command
 * (a reset for another cause): FALSE, nothing counted. Each marked command
 * is noted in the failure ring as event 8 when the reset goes ahead, the
 * first as event 10 when the drive is given up (record 0037, section 17.3).
 * Work context.
 */
static BOOLEAN uasGiveUp(RDCUCL_INST *u)
{
    UAS_SLOT *slot;
    UAS_SLOT *first;
    RDCUCL_TOKEN tok;
    BOOLEAN drained;
    ULONG dirs;
    ULONG t;

    tok = RdcuClLock(u->Host);
    first = NULL;
    dirs = 0;
    for (t = 1; t <= u->Tags.Count; t++) {
        slot = &u->Slots[t];
        if (slot->State != UAS_SLOT_FREE && !slot->Tmf && slot->Failed &&
            !slot->Aborted && slot->FinalReset) {
            if (first == NULL) {
                first = slot;
            }
            dirs |= slot->DataIn ? UAS_FINAL_DIR_IN : UAS_FINAL_DIR_OUT;
        }
    }
    if (first == NULL) {
        RdcuClUnlock(u->Host, tok);
        return FALSE;
    }
    if (!UasFinalDue(u->FinalResets, dirs)) {
        for (t = 1; t <= u->Tags.Count; t++) {
            slot = &u->Slots[t];
            if (slot->State != UAS_SLOT_FREE && !slot->Tmf &&
                slot->Failed && !slot->Aborted && slot->FinalReset) {
                slot->FinalReset = FALSE;
                uasFailNote(u, slot, slot->Request, RDCUUAS_FAIL_E_FINAL_TIMEOUT,
                            0, slot->ScsiStatus, NULL, 0);
            }
        }
        UasFinalCount(u->FinalResets, dirs);
        RdcuClUnlock(u->Host, tok);
        return FALSE;
    }
    first->FinalReset = FALSE;
    uasFailNote(u, first, first->Request, RDCUUAS_FAIL_E_GIVEN_UP, 0,
                first->ScsiStatus, NULL, 0);
    u->Dead = TRUE;
    RdcuClUnlock(u->Host, tok);
    uasAbortAll(u, RDCUUAS_SRB_NO_DEVICE, FALSE);
    drained = uasCancelPipes(u);
    tok = RdcuClLock(u->Host);
    u->CycleOwed = (BOOLEAN)(!drained && u->Started && !u->Gone);
    RdcuClUnlock(u->Host, tok);
    uasCycleOwed(u);
    return TRUE;
}

static ULONG uasDeadlineLeft(UAS_DEADLINE *d);

/* Whether an escalation may still begin: always, but inside a Suspend's
   passes once its deadline has run out (Bound, set by uasRecover only for
   Suspend). An escalation not begun leaves its command owed to a later
   pass. Turn held. */
static BOOLEAN uasBoundLeft(RDCUCL_INST *u)
{
    return (BOOLEAN)(u->Bound == NULL || uasDeadlineLeft(u->Bound) != 0);
}

/* Recovery after a LOGICAL UNIT RESET was wanted: the function, then the
   device reset if it fails, unless its wait was cancelled or a Suspend's
   time has run out (uasResetLun, 1958-1965). */
static BOOLEAN uasResetLun(RDCUCL_INST *u, ULONG lun)
{
    ULONG code;

    code = uasTmf(u, UAS_TMF_LOGICAL_UNIT_RESET, lun, 0);
    if (uasTmfOk(code)) {
        uasEndLun(u, lun, RDCUUAS_SRB_BUS_RESET, FALSE);
        return TRUE;
    }
    if (code == UAS_RC_TMF_CANCELLED || !uasBoundLeft(u)) {
        return FALSE;
    }
    return uasResetDevice(u);
}

/* ABORT TASK for one command, escalating unless its wait was cancelled.
   TRUE when the command is gone, aborted with abortStatus (uasAbortTask,
   1969-2001). With RdcUsbUasFastReset an answered ABORT TASK arms the
   faster reset: a timeout before any command ends GOOD then goes straight
   to the device reset (uasFastDue). */
static BOOLEAN uasAbortTask(RDCUCL_INST *u, UAS_SLOT *slot, ULONG abortStatus)
{
    UAS_ACT a;
    RDCUUAS_REQ *req;
    RDCUCL_TOKEN tok;
    ULONG lun;
    ULONG tag;
    ULONG code;

    tok = RdcuClLock(u->Host);
    req = slot->Request;
    lun = slot->Lun;
    tag = slot->Tag;
    RdcuClUnlock(u->Host, tok);
    code = uasTmf(u, UAS_TMF_ABORT_TASK, lun, tag);
    if (uasTmfOk(code)) {
        /* Ended only if it is still the same command (one hold). */
        uasActInit(&a);
        tok = RdcuClLock(u->Host);
        if (u->FastReset) {
            u->FastArmed = TRUE;
            u->FastProgress = FALSE;
            u->FastAt = u->Seconds;
        }
        if (slot->Request == req) {
            uasEndSlotLocked(u, slot, abortStatus, FALSE, &a);
        }
        RdcuClUnlock(u->Host, tok);
        uasActRun(u, &a);
        return TRUE;
    }
    if (code == UAS_RC_TMF_CANCELLED || !uasBoundLeft(u)) {
        return FALSE;
    }
    return uasResetLun(u, lun);
}

/* Whether a timed-out command goes straight to the device reset
   (UasFastResetDue; uasFastDue, 2010-2027): never at the setting's
   default. When it does, the arming is spent, so the reset's own
   aftermath starts afresh, and the command is noted in the failure ring.
   Work context; lock not held. */
static BOOLEAN uasFastDue(RDCUCL_INST *u, UAS_SLOT *slot)
{
    RDCUCL_TOKEN tok;
    BOOLEAN due;

    tok = RdcuClLock(u->Host);
    due = (BOOLEAN)UasFastResetDue((ULONG)u->FastReset, (ULONG)u->FastArmed,
                                   (ULONG)u->FastProgress, u->Seconds,
                                   u->FastAt, slot->StartedAt);
    if (due) {
        uasFailNote(u, slot, slot->Request, RDCUUAS_FAIL_E_FAST_RESET, 0,
                    slot->ScsiStatus, NULL, 0);
        u->FastArmed = FALSE;
    }
    RdcuClUnlock(u->Host, tok);
    return due;
}

/* Lock held. The live command carrying a request (uasFindSrb, 2143-2155). */
static UAS_SLOT *uasFindSrb(RDCUCL_INST *u, const RDCUUAS_REQ *victim)
{
    ULONG t;
    UAS_SLOT *slot;

    for (t = 1; t <= UAS_MAX_TAGS; t++) {
        slot = &u->Slots[t];
        if (slot->State != UAS_SLOT_FREE && !slot->Tmf && !slot->Aborted &&
            !slot->Finishing && slot->Request == victim) {
            return slot;
        }
    }
    return NULL;
}

/* Lock held. The command the abort ctl was admitted against, still that
   command (uasFindVictim, 2165-2173). */
static UAS_SLOT *uasFindVictim(RDCUCL_INST *u, const RDCUUAS_REQ *victim,
                               const RDCUUAS_REQ *ctl)
{
    UAS_SLOT *slot;

    slot = uasFindSrb(u, victim);
    return (slot != NULL && slot->AbortReq == ctl) ? slot : NULL;
}

/* One held abort or reset request, completed with its outcome
   (uasRecoveryRequest, 2175-2205): a reset of the device (xHCI98's
   SRB_FUNCTION_RESET_BUS) by the device reset itself. */
static void uasRecoveryRequest(RDCUCL_INST *u, RDCUUAS_REQ *ctl)
{
    UAS_SLOT *slot;
    RDCUCL_TOKEN tok;
    ULONG st;

    if (ctl->Core[3] == (PVOID)&uasAskAbort) {
        tok = RdcuClLock(u->Host);
        slot = uasFindVictim(u, (RDCUUAS_REQ *)ctl->Core[2], ctl);
        RdcuClUnlock(u->Host, tok);
        if (slot == NULL) {
            st = RDCUUAS_SRB_ABORT_FAILED;  /* it had already completed */
        } else {
            st = uasAbortTask(u, slot, RDCUUAS_SRB_ABORTED)
                     ? RDCUUAS_SRB_SUCCESS : RDCUUAS_SRB_ABORT_FAILED;
        }
    } else if (ctl->Core[3] == (PVOID)&uasAskResetDevice) {
        st = uasResetDevice(u) ? RDCUUAS_SRB_SUCCESS : RDCUUAS_SRB_ERROR;
    } else {
        st = uasResetLun(u, ctl->Lun) ? RDCUUAS_SRB_SUCCESS
                                      : RDCUUAS_SRB_ERROR;
    }
    uasFailRequest(u, ctl, st);
}

/* ------------------------------------------------------------------ */
/* The close of one logical unit (record 0012, section 5)             */
/* ------------------------------------------------------------------ */

/* Lock held. Whether a slot is a live command of the unit's from the host
   (uasSlotOfPdo, 2030-2038): an internal command is no unit's. */
static BOOLEAN uasSlotOfPdo(UAS_SLOT *slot, ULONG lun)
{
    return (BOOLEAN)(slot->State != UAS_SLOT_FREE && !slot->Tmf &&
                     !slot->Aborted && !slot->Finishing &&
                     slot->Request != NULL &&
                     slot->Request->Core[1] == NULL && slot->Lun == lun);
}

/* Every live command of a closing unit ended with its close status, each
   test and end in one hold of the lock, so a slot used again in between is
   not taken for the unit's; with quarantine their tags are held, no answer
   of the device having confirmed their end (uasEndPdoSlots, 2045-2065). */
static void uasEndPdoSlots(RDCUCL_INST *u, ULONG lun, ULONG srbStatus,
                           BOOLEAN quarantine)
{
    UAS_ACT a;
    RDCUCL_TOKEN tok;
    ULONG t;

    for (t = 1; t <= UAS_MAX_TAGS; t++) {
        uasActInit(&a);
        tok = RdcuClLock(u->Host);
        if (uasSlotOfPdo(&u->Slots[t], lun)) {
            uasEndSlotLocked(u, &u->Slots[t], srbStatus, quarantine, &a);
        }
        RdcuClUnlock(u->Host, tok);
        uasActRun(u, &a);
    }
}

/*
 * The close's recovery, done inline in the close's own entry and not by a
 * pass of Work, which cannot start while the close runs (record 0012,
 * section 5; uasCloseLun, 2085-2128): ABORT TASK for each of the unit's
 * commands in flight, each ended with the close status once the device has
 * answered; the first not answered escalates to LOGICAL UNIT RESET and to
 * the device reset (uasResetLun), the rest then ended, their tags held
 * unless the reset succeeded. A wait cancelled (the detach begun) ends the
 * rest with their tags held and sends nothing more. The caller holds
 * Recovering, so no new command starts and the slots looked at stay the
 * unit's; each is still tested again by its request.
 */
static void uasCloseLun(RDCUCL_INST *u, ULONG lun, ULONG srbStatus)
{
    UAS_ACT a;
    UAS_SLOT *slot;
    RDCUUAS_REQ *req;
    RDCUCL_TOKEN tok;
    ULONG t;
    ULONG tag;
    ULONG code;

    code = UAS_RC_TMF_COMPLETE;
    for (t = 1; t <= UAS_MAX_TAGS; t++) {
        tok = RdcuClLock(u->Host);
        slot = &u->Slots[t];
        req = uasSlotOfPdo(slot, lun) ? slot->Request : NULL;
        tag = slot->Tag;
        RdcuClUnlock(u->Host, tok);
        if (req == NULL) {
            continue;
        }
        code = uasTmf(u, UAS_TMF_ABORT_TASK, lun, tag);
        if (!uasTmfOk(code)) {
            break;
        }
        uasActInit(&a);
        tok = RdcuClLock(u->Host);
        if (uasSlotOfPdo(slot, lun) && slot->Request == req) {
            uasEndSlotLocked(u, slot, srbStatus, FALSE, &a);
        }
        RdcuClUnlock(u->Host, tok);
        uasActRun(u, &a);
    }
    if (uasTmfOk(code)) {
        return;
    }
    if (code != UAS_RC_TMF_CANCELLED && uasResetLun(u, lun)) {
        /* uasResetLun ended the unit's commands BUS_RESET; any left close
           too. */
        uasEndPdoSlots(u, lun, srbStatus, FALSE);
    } else {
        uasEndPdoSlots(u, lun, srbStatus, TRUE);
    }
}

/* ------------------------------------------------------------------ */
/* The stream recovery (record 0012, sections 4.7 and 6)              */
/* ------------------------------------------------------------------ */

/* Lock held. The proof's inputs, read from the slots, and its verdict
   (uasStreamProofLocked, 2213-2256). */
static ULONG uasStreamProofLocked(RDCUCL_INST *u, ULONG budgetGone)
{
    UAS_SLOT *slot;
    UAS_XFER *x;
    ULONG active;
    ULONG tmf;
    ULONG quarantined;
    ULONG back;
    ULONG finalBusy;
    ULONG t;
    ULONG i;

    active = 0;
    tmf = 0;
    quarantined = (u->Quarantined != 0) ? 1UL : 0UL;
    back = (u->SharedStatus.CancelRefs == 0 &&
            !(u->SharedStatus.Cancelling && u->SharedStatus.Busy))
               ? 1UL : 0UL;
    finalBusy = 0;
    for (t = 1; t <= u->Tags.Count; t++) {
        slot = &u->Slots[t];
        if (slot->State == UAS_SLOT_FREE) {
            continue;
        }
        if (slot->Quarantine) {
            quarantined = 1;
        }
        if (slot->Tmf) {
            tmf = 1;
        } else if (slot->State == UAS_SLOT_ACTIVE && !slot->Aborted) {
            active++;
        }
        for (i = 0; i < UAS_XFERS; i++) {
            x = &slot->Xfer[i];
            if (x->CancelRefs != 0 || (x->Cancelling && x->Busy)) {
                back = 0;
            } else if (x->Busy && slot->State == UAS_SLOT_FINAL) {
                finalBusy = 1;
            }
        }
    }
    return UasStreamProof(active, tmf, quarantined,
                          u->StreamTmfFailed ? 1UL : 0UL, back, finalBusy,
                          budgetGone);
}

/* Work context. One gated pipe's reset (uasResetPipe, 2263-2273):
   RdcuClPipeReset, which on a pipe with streams is the whole endpoint's,
   its streams kept (record 0012, section 4.7), in place of RESET_PIPE on
   the endpoint's own handle. */
static RDCUCL_STATUS uasResetPipe(RDCUCL_INST *u, ULONG which)
{
    ULONG id;

    id = (which == UAS_SG_STATUS)  ? UAS_PIPE_STATUS
         : (which == UAS_SG_DATA_IN) ? UAS_PIPE_DATA_IN
                                     : UAS_PIPE_DATA_OUT;
    return RdcuClPipeReset(u->Pipe[id - 1]);
}

/*
 * The pass's step while StreamOwed is set, Recovering held
 * (uasStreamRecover, 2281-2337): the bounded proof, then the reset of
 * every gated pipe (serially, the pump closed throughout, a pipe gated
 * meanwhile met by the same proof) or the device reset. Either success
 * ends the obligation. A poll whose sleep was cancelled (the detach
 * begun) closes admission and ends the step with the obligation still
 * owed: the pass then ends (record 0012, section 5). Inside a Suspend
 * whose time has run out (uasBoundLeft) no further poll, pipe reset or
 * device reset is begun: the obligation and the pipes not yet reset stay
 * owed, for Work. Work context.
 */
static void uasStreamRecover(RDCUCL_INST *u)
{
    RDCUCL_TOKEN tok;
    ULONG polls;
    ULONG verdict;
    ULONG gated;
    ULONG which;

    polls = 0;
    for (;;) {
        tok = RdcuClLock(u->Host);
        verdict = uasStreamProofLocked(u,
                                       polls >= UAS_STREAM_POLLS ? 1UL : 0UL);
        gated = 0;
        if (verdict == UAS_SP_RECYCLE) {
            gated = u->StreamGated;
            u->StreamGated = 0;
            if (gated == 0) {
                /* Every gated pipe reset, nothing gated since. */
                u->StreamOwed = FALSE;
                u->StreamTmfFailed = FALSE;
                RdcuClUnlock(u->Host, tok);
                return;
            }
        }
        RdcuClUnlock(u->Host, tok);
        if (verdict == UAS_SP_RESET) {
            break;
        }
        if (verdict == UAS_SP_WAIT) {
            if (!uasBoundLeft(u)) {
                /* A Suspend's time run out: the recovery stays owed. */
                return;
            }
            if (RdcuClSleep(u->Host, UAS_STREAM_POLL_MS) ==
                RDCUCL_WAIT_CANCELLED) {
                tok = RdcuClLock(u->Host);
                u->Stopping = TRUE;
                RdcuClUnlock(u->Host, tok);
                return;
            }
            polls++;
            continue;
        }
        for (which = 0; which < UAS_SG_PIPES; which++) {
            if ((gated & (1UL << which)) == 0) {
                continue;
            }
            if (!uasBoundLeft(u)) {
                /* The pipes not yet reset stay gated and owed. */
                tok = RdcuClLock(u->Host);
                u->StreamGated |= gated & ~((1UL << which) - 1UL);
                RdcuClUnlock(u->Host, tok);
                return;
            }
            if (uasResetPipe(u, which) != RDCUCL_OK) {
                /* The failed pipe and those after it stay gated until the
                   device reset ends the obligation, so a pass that does
                   not reach it (a Suspend's time run out, below) leaves
                   them for the next before the barrier drops. */
                tok = RdcuClLock(u->Host);
                u->StreamGated |= gated & ~((1UL << which) - 1UL);
                RdcuClUnlock(u->Host, tok);
                verdict = UAS_SP_RESET;
                break;
            }
            tok = RdcuClLock(u->Host);
            u->StreamCounters[RDCUUAS_SCTR_RECYCLES]++;
            RdcuClUnlock(u->Host, tok);
        }
        if (verdict == UAS_SP_RESET) {
            break;
        }
        /* Again: a pipe gated meanwhile is reset by the same proof before
           the barrier drops. */
    }
    if (!uasBoundLeft(u)) {
        return;
    }
    tok = RdcuClLock(u->Host);
    u->StreamCounters[RDCUUAS_SCTR_RESETS]++;
    RdcuClUnlock(u->Host, tok);
    (void)uasResetDevice(u);
}

/* Lock held. What the pass does next, in xHCI98's order (uasRecoveryNext,
   2459-2498): a failed slot, a quarantine, a held request, the stream
   recovery owed (taken even when the command that owed it has long gone),
   a timed-out command. The close of a logical unit is none of the pass's:
   it does its own recovery in its own entry (RdcuUasCloseLun; record
   0012, section 5), where xHCI98's worker took it second. */
static ULONG uasRecoveryNext(RDCUCL_INST *u, UAS_SLOT **slotOut,
                             RDCUUAS_REQ **reqOut)
{
    UAS_SLOT *slot;
    ULONG t;

    for (t = 1; t <= UAS_MAX_TAGS; t++) {
        slot = &u->Slots[t];
        if (slot->State != UAS_SLOT_FREE && !slot->Tmf && slot->Failed &&
            !slot->Aborted) {
            return UAS_RECOVER_RESET;
        }
    }
    if (u->Quarantined != 0) {
        return UAS_RECOVER_RESET;
    }
    if (u->RHead != NULL) {
        *reqOut = u->RHead;
        (void)uasQueueTake(&u->RHead, &u->RTail, *reqOut);
        return UAS_RECOVER_REQUEST;
    }
    if (u->StreamOwed) {
        return UAS_RECOVER_STREAM;
    }
    for (t = 1; t <= UAS_MAX_TAGS; t++) {
        slot = &u->Slots[t];
        if (slot->State != UAS_SLOT_FREE && !slot->Tmf && slot->TimedOut &&
            !slot->Aborted && !slot->Finishing) {
            *slotOut = slot;
            return UAS_RECOVER_TIMEOUT;
        }
    }
    return UAS_RECOVER_NONE;
}

/*
 * The class table's Work: the recovery worker (uasRecoveryWorker,
 * 2505-2589), passes in work context until nothing is owed. A stopped
 * engine, a gone device, a Dead one or admission closed by a cancelled
 * wait ends the pass: the held recovery requests are then failed
 * NO_DEVICE. A gone device's in-flight commands are also ended without
 * sending task management. A cycle owed is asked first; before a device
 * reset the give-up decides (uasGiveUp). A timed-out command the faster
 * reset takes (uasFastDue) goes to the device reset with no ABORT TASK
 * and no give-up, as xHCI98's worker sends it. While a Suspend's seal
 * stands, device recovery and its held requests wait for uasUnseal to
 * ask for a pass again. The passes are uasRecover,
 * which Suspend also runs itself while it drains (uasSuspend), inside its
 * own turn, with its deadline: no further action is begun once it has run
 * out (one begun runs to its own bound), what is still owed is left
 * queued and a pass of Work asked for it. Work takes the turn around them,
 * with no deadline (NULL). The deadline also bounds the escalations inside
 * an action (Bound, uasBoundLeft).
 */
static void uasRecover(RDCUCL_INST *u, UAS_DEADLINE *deadline)
{
    UAS_SLOT *slot;
    RDCUUAS_REQ *req;
    RDCUUAS_REQ *dHead;
    RDCUUAS_REQ *dTail;
    RDCUCL_TOKEN tok;
    ULONG what;
    ULONG rounds;
    BOOLEAN gone;

    dHead = NULL;
    dTail = NULL;
    u->Bound = deadline;
    uasCycleOwed(u);
    for (rounds = 0;; rounds++) {
        slot = NULL;
        req = NULL;
        tok = RdcuClLock(u->Host);
        u->Recovering = TRUE;
        gone = (BOOLEAN)(u->Started && !u->Stopping && u->Gone);
        if (!u->Started || u->Stopping || u->Gone || u->Dead) {
            while (u->RHead != NULL) {
                req = u->RHead;
                (void)uasQueueTake(&u->RHead, &u->RTail, req);
                uasQueuePut(&dHead, &dTail, req);
            }
            what = UAS_RECOVER_NONE;
        } else if (u->Sealed) {
            what = UAS_RECOVER_NONE;
        } else if (deadline != NULL && uasDeadlineLeft(deadline) == 0) {
            /* Suspend's time has run out: what is owed is a later pass's,
               asked of Work now. Nothing is taken off a queue first. */
            u->Recovering = FALSE;
            RdcuClUnlock(u->Host, tok);
            RdcuClWakeWork(u->Host);
            break;
        } else {
            what = uasRecoveryNext(u, &slot, &req);
        }
        if (what == UAS_RECOVER_NONE) {
            /* Decided under the same hold that ends the pass, so a fault
               flagged after this sees RecoveryQueued FALSE and asks for
               another pass. */
            u->Recovering = FALSE;
            u->RecoveryQueued = FALSE;
            RdcuClUnlock(u->Host, tok);
            break;
        }
        RdcuClUnlock(u->Host, tok);

        if (rounds >= 16 && what == UAS_RECOVER_TIMEOUT) {
            what = UAS_RECOVER_RESET;
        }
        switch (what) {
        case UAS_RECOVER_TIMEOUT:
            if (uasFastDue(u, slot)) {
                (void)uasResetDevice(u);
                break;
            }
            (void)uasAbortTask(u, slot, RDCUUAS_SRB_TIMEOUT);
            break;
        case UAS_RECOVER_REQUEST:
            uasRecoveryRequest(u, req);
            break;
        case UAS_RECOVER_STREAM:
            uasStreamRecover(u);
            break;
        default:
            if (uasGiveUp(u)) {
                break;
            }
            (void)uasResetDevice(u);
            break;
        }
    }
    while (dHead != NULL) {
        req = dHead;
        (void)uasQueueTake(&dHead, &dTail, req);
        uasFailRequest(u, req, RDCUUAS_SRB_NO_DEVICE);
    }
    u->Bound = NULL;
    if (gone) {
        /* The disk class can wait for these I/Os before it lets PnP
           reach Detach. The lower edge still owns any busy transfers. */
        uasAbortAll(u, RDCUUAS_SRB_NO_DEVICE, TRUE);
    }
    uasPump(u);
}

/*
 * A request RdcuUasSubmit took to answer with no device contact, completed
 * (uasSrbNoAta, uas_pdo.c 510-530): CHECK CONDITION, nothing moved, the
 * sense as the request allows it: ILLEGAL REQUEST, INVALID FIELD IN CDB for
 * a drive set so (UasInvalidCdbSense), INVALID COMMAND OPERATION CODE, the
 * drive's own earlier answer, when replayed (UasInvalidOpcodeSense). No
 * lock held; work context (uasLocalDone).
 */
static void uasSrbNoAta(RDCUCL_INST *u, RDCUUAS_REQ *req, BOOLEAN replay)
{
    ULONG st;

    st = RDCUUAS_SRB_ERROR;
    req->ScsiStatus = UAS_SCSI_CHECK_CONDITION;
    req->Transferred = 0;
    req->SenseLength = 0;
    if (req->Sense != NULL && req->SenseRoom != 0 &&
        (req->Flags & RDCUUAS_RF_NO_SENSE) == 0) {
        req->SenseLength = replay ? UasInvalidOpcodeSense(req->Sense,
                                                          req->SenseRoom)
                                  : UasInvalidCdbSense(req->Sense,
                                                       req->SenseRoom);
        st |= RDCUUAS_SRB_AUTOSENSE_VALID;
    }
    req->SrbStatus = st;
    uasCompleteRequest(u, req);
}

/* Every request answered with no device contact, completed in its turn
   of Work, never inside the RdcuUasSubmit that took it (question 491):
   whatever the device's state, since none reaches it. Each is taken off
   its list under the lock, so a close or the detach that fails it first
   completes it once. Work context; lock not held. */
static void uasLocalDone(RDCUCL_INST *u)
{
    RDCUUAS_REQ *req;
    RDCUCL_TOKEN tok;

    for (;;) {
        tok = RdcuClLock(u->Host);
        req = u->LHead;
        if (req != NULL) {
            (void)uasQueueTake(&u->LHead, &u->LTail, req);
        }
        RdcuClUnlock(u->Host, tok);
        if (req == NULL) {
            return;
        }
        uasSrbNoAta(u, req, (BOOLEAN)(req->Core[2] == (PVOID)&uasLocalReplay));
    }
}

/* The class table's Work: the requests answered with no device contact
   completed, then the passes in the instance's turn. A turn's wait
   cancelled (the detach begun) runs no pass. */
static ULONG uasWork(RDCUCL_INST *u, ULONG *not_before)
{
    *not_before = 0;
    uasLocalDone(u);
    if (uasTurnTake(u)) {
        uasRecover(u, NULL);
        uasTurnGive(u);
    }
    return RDCUCL_WORK_IDLE;
}

/* ------------------------------------------------------------------ */
/* Internal commands (work context)                                   */
/* ------------------------------------------------------------------ */

/* No lock held. An internal command's storage given back: the recovery
   command to the instance, any other freed (uasIcmdFree, 3142-3161). */
static void uasIcmdFree(RDCUCL_INST *u, UAS_ICMD *ic)
{
    RDCUCL_TOKEN tok;

    if (ic->Own) {
        tok = RdcuClLock(u->Host);
        u->RecoveryIcmdBusy = FALSE;
        RdcuClUnlock(u->Host, tok);
        return;
    }
    RdcuClMemFree(ic);
}

/* The recovery phase's own command, made with the instance, so that the
   phase needs no allocation; its fields as a fresh one's. NULL while it is
   taken: its last use abandoned to a finish not yet come (uasIcmdTake,
   3163-3189). No lock held. */
static UAS_ICMD *uasIcmdTake(RDCUCL_INST *u)
{
    UAS_ICMD *ic;
    RDCUCL_TOKEN tok;

    tok = RdcuClLock(u->Host);
    if (u->RecoveryIcmdBusy) {
        RdcuClUnlock(u->Host, tok);
        return NULL;
    }
    u->RecoveryIcmdBusy = TRUE;
    RdcuClUnlock(u->Host, tok);
    ic = &u->RecoveryIcmd;
    UasZero(ic, sizeof(UAS_ICMD));
    ic->Own = TRUE;
    return ic;
}

/* No lock held. The finish of an internal command (uasIcmdDone,
   3191-3205): DONE set and its waiter signalled, or, when the waiter gave
   up first, its storage given back here. */
static void uasIcmdDone(RDCUCL_INST *u, UAS_ICMD *ic)
{
    RDCUCL_TOKEN tok;
    ULONG was;

    tok = RdcuClLock(u->Host);
    was = ic->State;
    ic->State = UAS_ICMD_DONE;
    if (was != UAS_ICMD_ABANDONED) {
        RdcuClEventSet(u->Host, &ic->Done);
    }
    RdcuClUnlock(u->Host, tok);
    /* A kept buffer (RDCUUAS_SRB_KEPT) is the layer below's for the run. */
    if (was == UAS_ICMD_ABANDONED &&
        RDCUUAS_SRB_STATUS(ic->Req.SrbStatus) != RDCUUAS_SRB_KEPT) {
        uasIcmdFree(u, ic);
    }
}

/*
 * One SCSI command of the engine's own, data in or none, queued as a
 * host's request is and waited for (uasInternalCommandAs, 3266-3427).
 * With sense, the sense that came is copied out (*senseLength bytes, 0
 * when none). The command's own timeout and the wait are timeoutMs: a
 * command still owned then is abandoned to its own finish, which gives it
 * back, and RDCUCL_E_TIMEOUT answered (question 490). recovery marks the
 * recovery phase's: the recovery command (uasIcmdTake; RDCUCL_E_NOMEM
 * while it is taken), carrying no data, which alone the pump starts while
 * the phase stands. A cancelled wait (the detach begun) closes admission
 * and answers RDCUCL_E_CANCELLED, before a timeout and before an answer
 * that came with it: a command still owned is abandoned the same way, one
 * ended is given back unless kept. RDCUCL_OK when it ended SUCCESS or
 * DATA_OVERRUN; RDCUCL_E_IO when it ended otherwise; RDCUCL_E_GONE when it
 * was not admitted; *transferred bytes copied into buffer; *answered TRUE
 * when the device ended it with a final IU of its own.
 */
static RDCUCL_STATUS uasInternalCommandAs(RDCUCL_INST *u, ULONG lun,
                                          const UCHAR *cdb, ULONG cdbLength,
                                          PVOID buffer, ULONG length,
                                          ULONG *transferred,
                                          ULONG *scsiStatus, UCHAR *sense,
                                          ULONG *senseLength,
                                          ULONG timeoutMs, BOOLEAN recovery,
                                          BOOLEAN *answered)
{
    UAS_ICMD *ic;
    RDCUUAS_REQ *req;
    RDCUCL_TOKEN tok;
    RDCUCL_STATUS status;
    BOOLEAN queued;
    BOOLEAN done;
    BOOLEAN owed;
    ULONG got;
    ULONG wait;

    *transferred = 0;
    *scsiStatus = 0;
    if (senseLength != NULL) {
        *senseLength = 0;
    }
    if (answered != NULL) {
        *answered = FALSE;
    }
    if (cdbLength == 0 || cdbLength > RDCUUAS_CDB_MAX ||
        length > UAS_ICMD_BUFFER || (recovery && length != 0)) {
        return RDCUCL_E_PARAM;
    }
    /* The stream recovery an earlier command of attach left owed (its data
       transfer cancelled after CHECK CONDITION on a contract device) holds
       the pump at its barrier, and no pass of Work runs inside Attach
       (rdcuclen.h): it is done here, inline, as a pass would do it, so
       that no work entry waits on another (record 0012, section 5). */
    tok = RdcuClLock(u->Host);
    owed = (BOOLEAN)(u->StreamOwed && !u->Recovering);
    if (owed) {
        u->Recovering = TRUE;
    }
    RdcuClUnlock(u->Host, tok);
    if (owed) {
        uasStreamRecover(u);
        tok = RdcuClLock(u->Host);
        u->Recovering = FALSE;
        owed = u->Stopping;         /* its poll's sleep cancelled: the detach begun */
        RdcuClUnlock(u->Host, tok);
        if (owed) {
            return RDCUCL_E_CANCELLED;
        }
    }
    if (recovery) {
        ic = uasIcmdTake(u);
    } else {
        ic = (UAS_ICMD *)RdcuClMemAlloc(sizeof(UAS_ICMD));
    }
    if (ic == NULL) {
        return RDCUCL_E_NOMEM;
    }
    RdcuClEventInit(u->Host, &ic->Done, RDCUCL_EVENT_NOTIFICATION);
    ic->State = UAS_ICMD_WAITING;
    ic->Recovery = recovery;
    ic->Answered = FALSE;
    req = &ic->Req;
    req->Lun = lun;
    UasCopy(req->Cdb, cdb, cdbLength);
    req->CdbLength = cdbLength;
    req->Buffer = (length != 0) ? ic->Buffer : NULL;
    req->Length = length;
    req->Direction = (length != 0) ? UAS_DIR_IN : UAS_DIR_NONE;
    req->Attribute = UAS_TASK_SIMPLE;
    req->TimeoutS = (timeoutMs < 1000UL) ? 1UL : timeoutMs / 1000UL;
    if (sense != NULL) {
        req->Flags = 0;
        req->Sense = ic->Sense;
        req->SenseRoom = UAS_ICMD_SENSE;
    } else {
        req->Flags = RDCUUAS_RF_NO_SENSE;
        req->Sense = NULL;
        req->SenseRoom = 0;
    }
    req->SrbStatus = RDCUUAS_SRB_PENDING;
    req->Core[1] = ic;

    tok = RdcuClLock(u->Host);
    queued = uasAdmit(u);
    if (queued) {
        uasQueuePut(&u->QHead, &u->QTail, req);
    }
    RdcuClUnlock(u->Host, tok);
    if (!queued) {
        uasIcmdFree(u, ic);
        return RDCUCL_E_GONE;
    }
    uasPump(u);
    wait = RdcuClEventWait(u->Host, &ic->Done, timeoutMs);
    tok = RdcuClLock(u->Host);
    done = (BOOLEAN)(ic->State == UAS_ICMD_DONE);
    if (!done) {
        ic->State = UAS_ICMD_ABANDONED;
    }
    if (wait == RDCUCL_WAIT_CANCELLED) {
        u->Stopping = TRUE;
    }
    RdcuClUnlock(u->Host, tok);
    if (!done) {
        /* Its finish frees it. */
        return (wait == RDCUCL_WAIT_CANCELLED) ? RDCUCL_E_CANCELLED
                                               : RDCUCL_E_TIMEOUT;
    }
    if (wait == RDCUCL_WAIT_CANCELLED) {
        if (RDCUUAS_SRB_STATUS(req->SrbStatus) != RDCUUAS_SRB_KEPT) {
            uasIcmdFree(u, ic);
        }
        return RDCUCL_E_CANCELLED;
    }
    if (RDCUUAS_SRB_STATUS(req->SrbStatus) == RDCUUAS_SRB_KEPT) {
        return RDCUCL_E_KEPT;       /* its storage kept, not given back */
    }
    *scsiStatus = req->ScsiStatus;
    if (answered != NULL) {
        *answered = ic->Answered;
    }
    got = req->Transferred;
    if (got > length) {
        got = length;
    }
    if (got != 0) {
        UasCopy(buffer, ic->Buffer, got);
    }
    *transferred = got;
    if (sense != NULL && senseLength != NULL &&
        (req->SrbStatus & RDCUUAS_SRB_AUTOSENSE_VALID) != 0) {
        *senseLength = req->SenseLength;
        if (*senseLength > UAS_ICMD_SENSE) {
            *senseLength = UAS_ICMD_SENSE;
        }
        UasCopy(sense, ic->Sense, *senseLength);
    }
    status = (RDCUUAS_SRB_STATUS(req->SrbStatus) == RDCUUAS_SRB_SUCCESS ||
              RDCUUAS_SRB_STATUS(req->SrbStatus) == RDCUUAS_SRB_DATA_OVERRUN)
                 ? RDCUCL_OK : RDCUCL_E_IO;
    uasIcmdFree(u, ic);
    return status;
}

/* The commands of attach (REPORT LUNS, INQUIRY): no sense, the bound of
   UAS_ICMD_TIMEOUT_S (UasInternalCommand, 3429-3436). */
static RDCUCL_STATUS uasInternalCommand(RDCUCL_INST *u, ULONG lun,
                                        const UCHAR *cdb, ULONG cdbLength,
                                        PVOID buffer, ULONG length,
                                        ULONG *transferred, ULONG *scsiStatus)
{
    return uasInternalCommandAs(u, lun, cdb, cdbLength, buffer, length,
                                transferred, scsiStatus, NULL, NULL,
                                UAS_ICMD_TIMEOUT_S * 1000UL, FALSE, NULL);
}

/* REPORT LUNS on LUN 0, retried past a failure up to three times; LUN 0
   alone when the device cannot answer (uasReportLuns, uas_fdo.c 543-583).
   RDCUCL_E_TIMEOUT when a try was not answered within its bound,
   RDCUCL_E_CANCELLED when its wait was cancelled, at once. */
static RDCUCL_STATUS uasReportLuns(RDCUCL_INST *u, UCHAR *luns, ULONG *count)
{
    UCHAR cdb[12];
    UCHAR buf[UAS_ICMD_BUFFER];
    RDCUCL_STATUS st;
    ULONG length;
    ULONG got;
    ULONG n;
    ULONG tries;
    ULONG scsi;

    n = 0;
    length = 8 + 8 * RDCUUAS_MAX_LUNS;
    UasZero(cdb, sizeof(cdb));
    cdb[0] = 0xA0;
    cdb[9] = (UCHAR)length;
    for (tries = 0; tries < 3 && n == 0; tries++) {
        st = uasInternalCommand(u, 0, cdb, 12, buf, length, &got, &scsi);
        if (st == RDCUCL_E_TIMEOUT || st == RDCUCL_E_GONE ||
            st == RDCUCL_E_KEPT || st == RDCUCL_E_CANCELLED) {
            return st;
        }
        if (st == RDCUCL_OK) {
            n = UasParseReportLuns(buf, got, luns, RDCUUAS_MAX_LUNS);
            break;
        }
    }
    if (n == 0) {
        luns[0] = 0;
        n = 1;
    }
    *count = n;
    return RDCUCL_OK;
}

/* INQUIRY of one logical unit, three tries (uasInquiry, uas_fdo.c
   585-614); RDCUCL_E_CANCELLED passed up at once. */
static RDCUCL_STATUS uasInquiry(RDCUCL_INST *u, ULONG lun, UCHAR *inquiry)
{
    UCHAR cdb[6];
    UCHAR buf[RDCUUAS_INQUIRY_LENGTH];
    RDCUCL_STATUS status;
    ULONG got;
    ULONG tries;
    ULONG scsi;

    UasZero(cdb, sizeof(cdb));
    cdb[0] = 0x12;
    cdb[4] = RDCUUAS_INQUIRY_LENGTH;
    status = RDCUCL_E_FAILED;
    for (tries = 0; tries < 3; tries++) {
        UasZero(buf, sizeof(buf));
        status = uasInternalCommand(u, lun, cdb, 6, buf,
                                    RDCUUAS_INQUIRY_LENGTH, &got, &scsi);
        if (status == RDCUCL_E_TIMEOUT || status == RDCUCL_E_GONE ||
            status == RDCUCL_E_KEPT || status == RDCUCL_E_CANCELLED) {
            return status;
        }
        if (status == RDCUCL_OK && got >= 5) {
            UasCopy(inquiry, buf, RDCUUAS_INQUIRY_LENGTH);
            return RDCUCL_OK;
        }
        status = RDCUCL_E_FAILED;
    }
    return status;
}

/*
 * After the engine's own successful port reset of a contract device
 * (record 0012, section 4.7, step 4; uasRecoveryPhase, 2362-2449): one
 * TEST UNIT READY per open logical unit, read past UNIT ATTENTION up to
 * four device answers, each with its own deadline of 5 s, on the recovery
 * command and through the phase's own admission (RecoveryCommands) while
 * Recovering holds every other request (UasRecoveryPhaseNext decides each
 * step). FALSE when a unit gave no device answer, the caller's failed
 * reset, or when a wait was cancelled (the detach begun: admission closed,
 * nothing more sent). Work context.
 */
static BOOLEAN uasRecoveryPhase(RDCUCL_INST *u)
{
    UCHAR sense[UAS_ICMD_SENSE];
    UCHAR cdb[6];
    ULONG luns[RDCUUAS_MAX_LUNS];
    RDCUCL_TOKEN tok;
    RDCUCL_STATUS status;
    BOOLEAN ok;
    BOOLEAN answered;
    ULONG senseLength;
    ULONG scsi;
    ULONG got;
    ULONG count;
    ULONG answer;
    ULONG tries;
    ULONG fails;
    ULONG next;
    ULONG i;

    tok = RdcuClLock(u->Host);
    u->RecoveryCommands = TRUE;
    count = 0;
    for (i = 0; i < u->LunCount; i++) {
        if (u->LunOpen[i]) {
            luns[count++] = u->Lun[i];
        }
    }
    RdcuClUnlock(u->Host, tok);
    ok = TRUE;
    for (i = 0; ok && i < count; i++) {
        tries = 0;
        fails = 0;
        for (;;) {
            UasZero(cdb, sizeof(cdb));          /* TEST UNIT READY */
            status = uasInternalCommandAs(u, luns[i], cdb, 6, NULL, 0, &got,
                                          &scsi, sense, &senseLength,
                                          UAS_PHASE_DEADLINE_MS, TRUE,
                                          &answered);
            if (status == RDCUCL_E_CANCELLED) {
                ok = FALSE;
                break;
            }
            if (status == RDCUCL_E_NOMEM || status == RDCUCL_E_GONE) {
                answer = UAS_RP_A_RESOURCE;     /* never submitted */
            } else if (status == RDCUCL_E_TIMEOUT) {
                answer = UAS_RP_A_DEADLINE;
            } else if (!answered) {
                answer = UAS_RP_A_TRANSPORT;    /* ended with no final IU */
            } else if (status == RDCUCL_OK) {
                answer = UAS_RP_A_GOOD;
            } else if (scsi == UAS_SCSI_CHECK_CONDITION &&
                       (UasSenseClass(sense, senseLength) == UAS_SENSE_UA ||
                        UasSenseClass(sense, senseLength) ==
                            UAS_SENSE_UA_MEDIUM)) {
                answer = UAS_RP_A_ATTENTION;
            } else {
                answer = UAS_RP_A_OTHER;        /* SENSE or RESPONSE IU */
            }
            if (answer == UAS_RP_A_RESOURCE) {
                fails++;
            } else if (answer != UAS_RP_A_DEADLINE &&
                       answer != UAS_RP_A_TRANSPORT) {
                tries++;
            }
            if (answer == UAS_RP_A_ATTENTION) {
                tok = RdcuClLock(u->Host);
                u->StreamCounters[RDCUUAS_SCTR_ATTENTIONS]++;
                RdcuClUnlock(u->Host, tok);
            }
            next = UasRecoveryPhaseNext(answer, tries, fails);
            if (next == UAS_RP_RETRY) {
                if (RdcuClSleep(u->Host, UAS_PHASE_RETRY_MS) ==
                    RDCUCL_WAIT_CANCELLED) {
                    tok = RdcuClLock(u->Host);
                    u->Stopping = TRUE;
                    RdcuClUnlock(u->Host, tok);
                    ok = FALSE;
                    break;
                }
                continue;
            }
            if (next == UAS_RP_AGAIN) {
                continue;
            }
            ok = (BOOLEAN)(next == UAS_RP_DONE);
            break;
        }
    }
    tok = RdcuClLock(u->Host);
    u->RecoveryCommands = FALSE;
    RdcuClUnlock(u->Host, tok);
    return ok;
}

/* ------------------------------------------------------------------ */
/* Attach and detach                                                  */
/* ------------------------------------------------------------------ */

/* The endpoint descriptor of the UAS alternate with this address, inside
   the configuration (RdcuClPipeOpen takes it there). */
static const UCHAR *uasFindEndpoint(const UCHAR *cfg, ULONG length,
                                    ULONG ifn, ULONG alt, ULONG address)
{
    ULONG at;
    BOOLEAN inside;

    inside = FALSE;
    for (at = 0; at + 2 <= length && cfg[at] >= 2 &&
                 at + cfg[at] <= length; at += cfg[at]) {
        if (cfg[at + 1] == 4 && cfg[at] >= 9) {
            inside = (BOOLEAN)(cfg[at + 2] == ifn && cfg[at + 3] == alt);
        } else if (inside && cfg[at + 1] == 5 && cfg[at] >= 7 &&
                   cfg[at + 2] == address) {
            return cfg + at;
        }
    }
    return NULL;
}

/*
 * The configuration walk of UasParseConfig (rdcuasiu.c) over the
 * descriptors of one interface: a copy of the configuration's header and
 * of that interface's descriptors alone, so that the walk, which takes the
 * first UAS alternate it meets, finds the given interface's and not an
 * earlier one's (record 0012, section 4.1, item 1). The endpoint
 * descriptors are looked for afterwards in the configuration itself
 * (uasFindEndpoint). UAS_CFG_MALFORMED when the copy cannot be made.
 */
static ULONG uasParseInterface(const UCHAR *cfg, ULONG length, ULONG ifn,
                               UAS_CONFIG_INFO *info)
{
    UCHAR *copy;
    ULONG at;
    ULONG n;
    ULONG result;
    BOOLEAN inside;

    if (length < 9 || cfg[0] < 9 || cfg[0] > length) {
        return UAS_CFG_MALFORMED;
    }
    copy = (UCHAR *)RdcuClMemAlloc(length);
    if (copy == NULL) {
        return UAS_CFG_MALFORMED;
    }
    UasCopy(copy, cfg, cfg[0]);
    n = cfg[0];
    inside = FALSE;
    for (at = cfg[0]; at + 2 <= length && cfg[at] >= 2 &&
                      at + cfg[at] <= length; at += cfg[at]) {
        if (cfg[at + 1] == 4 && cfg[at] >= 9) {
            inside = (BOOLEAN)(cfg[at + 2] == ifn);
        }
        if (inside) {
            UasCopy(copy + n, cfg + at, cfg[at]);
            n += cfg[at];
        }
    }
    copy[2] = (UCHAR)n;
    copy[3] = (UCHAR)(n >> 8);
    result = UasParseConfig(copy, n, info);
    RdcuClMemFree(copy);
    return result;
}

/* The stream pipes as the stream operations take them (status, data in,
   data out: StreamGated's bit order). */
static void uasStreamSet(RDCUCL_INST *u, RDCUCL_PIPE **set)
{
    set[UAS_SG_STATUS] = u->Pipe[UAS_PIPE_STATUS - 1];
    set[UAS_SG_DATA_IN] = u->Pipe[UAS_PIPE_DATA_IN - 1];
    set[UAS_SG_DATA_OUT] = u->Pipe[UAS_PIPE_DATA_OUT - 1];
}

/* The streams closed where open (UasStreamsClose's place), then the four
   pipes, those open; RDCUCL_E_KEPT seen marks the instance's memory
   kept. */
static void uasClosePipes(RDCUCL_INST *u)
{
    RDCUCL_PIPE *set[UAS_SG_PIPES];
    ULONG id;

    if (u->StreamsOpen) {
        uasStreamSet(u, set);
        if (RdcuClStreamsClose(set, UAS_SG_PIPES) == RDCUCL_E_KEPT) {
            u->Kept = TRUE;
        }
        u->StreamsOpen = FALSE;
    }
    for (id = 0; id < UAS_PIPES; id++) {
        if (u->Pipe[id] != NULL) {
            if (RdcuClPipeClose(u->Pipe[id]) == RDCUCL_E_KEPT) {
                u->Kept = TRUE;
            }
            u->Pipe[id] = NULL;
        }
    }
}

/*
 * Every command ended with srbStatus, every queued and held request
 * failed with it, the four pipes closed (each returns once every transfer
 * of it has completed), and the interface left at alternate 0 when asked
 * (UasEngineStop, 2769-2842, and uasFdoQuiesce, without the timer's
 * cancel, the telemetry and the rundown, which rdcuclen.h and the
 * closes' drains replace).
 */
static void uasStop(RDCUCL_INST *u, ULONG srbStatus, BOOLEAN altZero)
{
    RDCUUAS_REQ *req;
    RDCUCL_TOKEN tok;

    tok = RdcuClLock(u->Host);
    u->Started = FALSE;
    u->Stopping = TRUE;
    RdcuClUnlock(u->Host, tok);
    uasAbortAll(u, srbStatus, FALSE);
    for (;;) {
        tok = RdcuClLock(u->Host);
        req = u->QHead;
        if (req != NULL) {
            (void)uasQueueTake(&u->QHead, &u->QTail, req);
        } else if (u->RHead != NULL) {
            req = u->RHead;
            (void)uasQueueTake(&u->RHead, &u->RTail, req);
        } else {
            /* Answered with no device contact, not yet completed by
               Work: failed with the stop's status as a queued one. */
            req = u->LHead;
            if (req != NULL) {
                (void)uasQueueTake(&u->LHead, &u->LTail, req);
            }
        }
        RdcuClUnlock(u->Host, tok);
        if (req == NULL) {
            break;
        }
        uasFailRequest(u, req, srbStatus);
    }
    uasClosePipes(u);
    if (altZero && u->Selected) {
        (void)RdcuClIfSelect(u->Dev, u->Info.InterfaceNumber, 0);
        u->Selected = FALSE;
    }
}

/* The streams the status and both data pipes all support by their
   companions, capped at the tags (uasStreamsWanted, uas_fdo.c 527-541). */
static ULONG uasStreamsWanted(RDCUCL_INST *u)
{
    ULONG wanted;
    ULONG id;

    wanted = UAS_MAX_TAGS;
    for (id = UAS_PIPE_STATUS; id <= UAS_PIPE_DATA_OUT; id++) {
        if (u->Info.MaxStreams[id - 1] < wanted) {
            wanted = u->Info.MaxStreams[id - 1];
        }
    }
    return wanted;
}

/*
 * The transport at SuperSpeed and faster (record 0012, section 4.1, item
 * 4; uasFdoStart, uas_fdo.c 695-717): the streams the layer below can
 * open on the three stream pipes, the smaller of that and the
 * companions' with the tags; fewer than 2, UAS cannot run here. Opened
 * with the declaration, always (section 6); the controller's restriction
 * counted, binding nothing; the acknowledgments over the three pipes
 * decide the contract (UasStreamsContract), and acknowledgments that
 * disagree fail the attach as fewer than 2 streams do (question 124).
 * Work context. RDCUCL_OK with Streamed and StreamsOpen set.
 */
static RDCUCL_STATUS uasStreamsStart(RDCUCL_INST *u)
{
    RDCUCL_PIPE *set[UAS_SG_PIPES];
    RDCUCL_STREAMS answer;
    RDCUCL_STATUS st;
    ULONG wanted;
    ULONG can;
    ULONG flags;
    ULONG acked;
    ULONG i;

    uasStreamSet(u, set);
    wanted = uasStreamsWanted(u);
    can = 0;
    flags = 0;
    st = RdcuClStreamsQuery(set, UAS_SG_PIPES, &can, &flags);
    if (st != RDCUCL_OK) {
        return st;
    }
    if (can < wanted) {
        wanted = can;
    }
    if (wanted < 2) {
        return RDCUCL_E_NOT_SUPPLIED;
    }
    st = RdcuClStreamsOpen(set, UAS_SG_PIPES, wanted,
                           RDCUCL_STREAMS_CLIENT_RECOVERS, &answer);
    if (st != RDCUCL_OK) {
        return st;
    }
    u->StreamsOpen = TRUE;
    if (((flags | answer.Flags) & RDCUCL_STREAMS_HC_FLAGGED) != 0) {
        u->StreamCounters[RDCUUAS_SCTR_FLAGGED]++;
    }
    acked = 0;
    for (i = 0; i < UAS_SG_PIPES; i++) {
        if ((answer.AckMask & (1UL << i)) != 0) {
            acked++;
        }
    }
    switch (UasStreamsContract(acked, UAS_SG_PIPES)) {
    case UAS_SC_CONTRACT:
        u->StreamContract = TRUE;
        break;
    case UAS_SC_LEGACY:
        u->StreamContract = FALSE;
        break;
    default:
        return RDCUCL_E_NOT_SUPPLIED;
    }
    /* The grant is exact (rdcuclle.h); a smaller one is not taken. */
    if (answer.Granted != wanted) {
        return RDCUCL_E_NOT_SUPPLIED;
    }
    u->Streamed = TRUE;
    u->Granted = answer.Granted;
    return RDCUCL_OK;
}

/*
 * The four pipes opened (record 0012, section 4.1, item 3), each stated
 * for what it will hold. Streamless: two tags, so the command pipe holds a
 * COMMAND IU and a TASK MANAGEMENT IU at most; the shared status read and
 * each data pipe one transfer. Streamed: one IU per tag on the command
 * pipe and one transfer per tag on each stream pipe, the tags at most
 * u->PipeStreams, the streams the companions allow (the grant, not yet
 * known at attach, is no more). The attach's and the restore's. Work
 * context. A failure leaves the pipes opened before it open.
 */
static RDCUCL_STATUS uasOpenPipes(RDCUCL_INST *u)
{
    RDCUCL_PIPE_CAPS caps;
    RDCUCL_STATUS st;
    ULONG streams;
    ULONG id;

    streams = u->PipeStreams;
    for (id = 0; id < UAS_PIPES; id++) {
        caps.MaxPackets = 0;
        caps.Interval = 0;
        switch (id + 1) {
        case UAS_PIPE_COMMAND:
            caps.Transfers = (streams >= 2) ? streams : 2;
            caps.MaxLength = UAS_IU_COMMAND_LENGTH;
            break;
        case UAS_PIPE_STATUS:
            caps.Transfers = (streams >= 2) ? streams : 1;
            caps.MaxLength = UAS_STATUS_BUFFER;
            break;
        default:
            caps.Transfers = (streams >= 2) ? streams : 1;
            caps.MaxLength = u->CommandBytes;
            break;
        }
        st = RdcuClPipeOpen(u->Dev, u->Ep[id], &caps, &u->Pipe[id]);
        if (st != RDCUCL_OK) {
            u->Pipe[id] = NULL;
            return st;
        }
    }
    return RDCUCL_OK;
}

/* A drive's own settings, read from the host by the class table's indices
   (uasReadNoAta, uas_fdo.c 377-404): RdcUsbUasNoAtaPassThrough and
   RdcUsbUasFastReset, per drive, 0 or 1, default 0 (record 0012, section
   11). A value the host cannot give reads as 0. The faster reset starts
   unarmed. Work context, inside Attach before any command; lock not held. */
static void uasReadNoAta(RDCUCL_INST *u)
{
    RDCUCL_TOKEN tok;
    ULONG noAta;
    ULONG fast;

    noAta = 0;
    fast = 0;
    if (RdcuClConfigGet(u->Host, UAS_SET_NO_ATA, &noAta) != RDCUCL_OK) {
        noAta = 0;
    }
    if (RdcuClConfigGet(u->Host, UAS_SET_FAST_RESET, &fast) != RDCUCL_OK) {
        fast = 0;
    }
    tok = RdcuClLock(u->Host);
    u->NoAtaPt = (BOOLEAN)(noAta != 0);
    u->FastReset = (BOOLEAN)(fast != 0);
    u->FastArmed = FALSE;
    u->FastProgress = FALSE;
    RdcuClUnlock(u->Host, tok);
}

/* The instance's memory, unless a transfer of it was kept (record 0012,
   section 7: the memory that holds a kept transfer is not freed). */
static void uasFreeInstance(RDCUCL_INST *u)
{
    if (!u->Kept) {
        RdcuClMemFree(u);
    }
}

/*
 * The class table's Attach (record 0012, section 4.1; uasFdoStart,
 * uas_fdo.c 616-775, with uasSelect, UasEngineInit and UasEngineStart):
 * the configuration walk, the alternate selected, the four pipes opened,
 * at SuperSpeed and faster the streams opened (uasStreamsStart), the
 * engine started with its tick asked, then REPORT LUNS and INQUIRY.
 * RDCUCL_E_NOT_SUPPLIED: section 4.8's cases, no UAS alternate on this
 * interface, fewer than 2 streams, or acknowledgments that disagree, and
 * a bulk pipe above 512 bytes at High Speed (record 0052, section 5); the
 * host then offers the interface to the storage core (question 124). Any
 * failure closes what was opened, in reverse, and leaves nothing.
 */
static RDCUCL_STATUS uasAttach(RDCUCL_HOST *host, RDCUCL_DEV *dev,
                               ULONG interface_number, RDCUCL_INST **inst)
{
    RDCUCL_DEV_INFO info;
    RDCUCL_INST *u;
    RDCUCL_STATUS st;
    RDCUCL_TOKEN tok;
    UCHAR luns[RDCUUAS_MAX_LUNS];
    UCHAR inquiry[RDCUUAS_INQUIRY_LENGTH];
    ULONG count;
    ULONG value;
    ULONG id;
    ULONG t;
    ULONG i;
    ULONG j;
    BOOLEAN known;

    *inst = NULL;
    if ((RdcuClVersion() >> 16) != RDCUCL_CONTRACT_MAJOR) {
        return RDCUCL_E_NOT_SUPPLIED;
    }
    st = RdcuClDevInfo(dev, &info);
    if (st != RDCUCL_OK) {
        return st;
    }
    u = (RDCUCL_INST *)RdcuClMemAlloc(sizeof(RDCUCL_INST));
    if (u == NULL) {
        return RDCUCL_E_NOMEM;
    }
    u->Host = host;
    u->Dev = dev;
    u->Speed = info.Speed;
    u->Attaching = TRUE;
    if (uasParseInterface(info.Config, info.ConfigLength, interface_number,
                          &u->Info) != UAS_CFG_OK ||
        u->Info.InterfaceNumber != interface_number) {
        RdcuClMemFree(u);
        return RDCUCL_E_NOT_SUPPLIED;
    }
    for (id = 0; id < UAS_PIPES; id++) {
        u->Ep[id] = uasFindEndpoint(info.Config, info.ConfigLength,
                                    u->Info.InterfaceNumber,
                                    u->Info.AlternateSetting,
                                    u->Info.EndpointAddress[id]);
        if (u->Ep[id] == NULL) {
            RdcuClMemFree(u);
            return RDCUCL_E_NOT_SUPPLIED;
        }
        /* At High Speed every bulk pipe is opened at 512 bytes, the one
           size USB 2.0 allows there (5.8.3, 9.6.6). A pipe above it is a
           SuperSpeed configuration given at High Speed that the layer
           below did not fit to the link before its select (the URB
           adapter fits it, RdcuClAuFitHighBulk): not attached, so that no
           pipe is opened larger, the interface left at alternate 0
           (record 0052, section 5; question 1179). */
        if (info.Speed == RDCUCL_SPEED_HIGH &&
            ((u->Ep[id][3] & 3U) == 2U) &&
            ((((ULONG)u->Ep[id][4] | ((ULONG)u->Ep[id][5] << 8)) & 0x7FFUL) > 512)) {
            RdcuClMemFree(u);
            return RDCUCL_E_NOT_SUPPLIED;
        }
    }
    /* The largest command (record 0012, section 4.1, item 6): the layer
       below's where it answers, else 64 KiB; the drive's own limit, which
       the WDM front end reads from Windows's registry (section 11), is the
       front end's half of task 4.5. */
    u->CommandBytes = UAS_MAX_TRANSFER;
    if (RdcuClDevQuery(dev, RDCUCL_Q_MAX_TRANSFER, &value) == RDCUCL_OK &&
        value != 0) {
        u->CommandBytes = value <= RDCUUAS_COMMAND_MAX ? value : RDCUUAS_COMMAND_MAX;
    }
    uasReadNoAta(u);

    st = RdcuClIfSelect(dev, u->Info.InterfaceNumber, u->Info.AlternateSetting);
    if (st != RDCUCL_OK) {
        RdcuClMemFree(u);
        return st;
    }
    u->Selected = TRUE;
    u->PipeStreams = (info.Speed >= RDCUCL_SPEED_SUPER) ? uasStreamsWanted(u)
                                                        : 0;
    st = uasOpenPipes(u);
    if (st != RDCUCL_OK) {
        uasStop(u, RDCUUAS_SRB_NO_DEVICE, TRUE);
        uasFreeInstance(u);
        return st;
    }
    if (info.Speed >= RDCUCL_SPEED_SUPER) {
        st = uasStreamsStart(u);
        if (st != RDCUCL_OK) {
            uasStop(u, RDCUUAS_SRB_NO_DEVICE, TRUE);
            uasFreeInstance(u);
            return st;
        }
    }

    /* UasEngineInit and UasEngineStart: the slots, the shared read, and
       the tags and queue depth of the transport: streamed, one tag per
       stream granted, one kept back for task management; streamless, two
       tags and a queue depth of 1. */
    for (t = 0; t <= UAS_MAX_TAGS; t++) {
        u->Slots[t].Tag = t;
        RdcuClEventInit(host, &u->Slots[t].TmfDone, RDCUCL_EVENT_NOTIFICATION);
        for (i = 0; i < UAS_XFERS; i++) {
            u->Slots[t].Xfer[i].Inst = u;
            u->Slots[t].Xfer[i].Slot = &u->Slots[t];
            u->Slots[t].Xfer[i].Kind = i;
        }
    }
    for (i = 0; i < RDCUUAS_MAX_LUNS; i++) {
        RdcuClEventInit(host, &u->LunIdle[i], RDCUCL_EVENT_NOTIFICATION);
    }
    RdcuClEventInit(host, &u->Turn, RDCUCL_EVENT_SYNCHRONIZATION);
    RdcuClEventSet(host, &u->Turn);
    u->SharedStatus.Inst = u;
    u->SharedStatus.Slot = NULL;
    u->SharedStatus.Kind = UAS_XFER_STATUS;
    tok = RdcuClLock(host);
    if (u->Streamed) {
        UasTagInit(&u->Tags, u->Granted);
        u->QueueDepth = u->Granted - 1;
    } else {
        UasTagInit(&u->Tags, 2);
        u->QueueDepth = 1;
    }
    u->Started = TRUE;
    u->TickMs = RdcuClClockMs();
    uasArmTimer(u);
    RdcuClUnlock(host, tok);

    st = uasReportLuns(u, luns, &count);
    for (i = 0; st == RDCUCL_OK && i < count; i++) {
        st = uasInquiry(u, luns[i], inquiry);
        if (st == RDCUCL_E_FAILED) {
            st = RDCUCL_OK;         /* the unit not made, as uasFdoStart skips it */
            continue;
        }
        if (st != RDCUCL_OK) {
            break;
        }
        /* Peripheral qualifier 0: a unit is attached at this LUN. */
        if ((inquiry[0] >> 5) != 0) {
            continue;
        }
        known = FALSE;
        for (j = 0; j < u->LunCount; j++) {
            if (u->Lun[j] == luns[i]) {
                known = TRUE;
            }
        }
        if (known || u->LunCount >= RDCUUAS_MAX_LUNS) {
            continue;
        }
        /* Open from the start, so a host with no start of a unit of its own
           (rdc-usb-dos's body) is served at once (roadmap question 645). */
        u->Lun[u->LunCount] = luns[i];
        UasCopy(u->Inquiry[u->LunCount], inquiry, RDCUUAS_INQUIRY_LENGTH);
        u->LunOpen[u->LunCount] = TRUE;
        u->LunCount++;
    }
    if (st != RDCUCL_OK) {
        uasStop(u, RDCUUAS_SRB_NO_DEVICE, TRUE);
        uasFreeInstance(u);
        return st;
    }
    tok = RdcuClLock(host);
    u->Attaching = FALSE;
    RdcuClUnlock(host, tok);
    *inst = u;
    return RDCUCL_OK;
}

/*
 * The class table's Detach (record 0012, section 7, with UasEngineStop's
 * order): admission closed, every command ended NO_DEVICE, the queued and
 * held requests failed, the pipes closed. No Deferred runs from the
 * moment the host began the detach (rdcuclen.h), and no work entry runs
 * beside it, so no internal-command or task management waiter is left.
 * When it returns every transfer has completed and no completion runs.
 * The streams are closed before the pipes (uasClosePipes).
 */
static void uasDetach(RDCUCL_INST *u)
{
    uasStop(u, RDCUUAS_SRB_NO_DEVICE, FALSE);
    uasFreeInstance(u);
}

/* ------------------------------------------------------------------ */
/* The reset entries (record 0012, section 4.7, step 3)               */
/* ------------------------------------------------------------------ */

/*
 * The class table's ResetBegin, inside RdcuClDevReset with the device
 * gated (rdcuclen.h). Nothing is posted and the pump is held until
 * ResetEnd (InReset). For the instance's own reset (uasResetDevice) steps
 * 1 and 2 have been done; for a peer function's reset of the device, this
 * entry does them: every command ended BUS_RESET (NO_DEVICE when gone) and
 * every function's waiter released, with no transfer cancelled one by one
 * (only the pipe's cancel passes the gate), then RdcuClPipeCancel on each
 * pipe, whose cancelled completions finish the slots (record 0012, section
 * 4.7: "the begin entry then ends every command BUS_RESET and cancels the
 * pipes itself"). The pipes are then the adapter's to close: their handles
 * and the streams are forgotten here, and the alternate is 0 after the
 * reset.
 */
static void uasResetBegin(RDCUCL_INST *u)
{
    UAS_ACT a;
    UAS_SLOT *slot;
    RDCUCL_TOKEN tok;
    BOOLEAN own;
    ULONG t;
    ULONG id;

    tok = RdcuClLock(u->Host);
    u->InReset = TRUE;
    own = u->OwnReset;
    RdcuClUnlock(u->Host, tok);
    if (!own) {
        for (t = 1; t <= UAS_MAX_TAGS; t++) {
            uasActInit(&a);
            tok = RdcuClLock(u->Host);
            slot = &u->Slots[t];
            if (slot->State != UAS_SLOT_FREE) {
                if (slot->Tmf) {
                    slot->Failed = TRUE;
                } else if (!slot->Aborted && !slot->Finishing) {
                    slot->Aborted = TRUE;
                    slot->Quarantine = slot->Kept;
                    slot->FinalSrbStatus = u->Gone ? RDCUUAS_SRB_NO_DEVICE
                                                   : RDCUUAS_SRB_BUS_RESET;
                }
                uasCheckDone(u, slot, &a);
            }
            RdcuClUnlock(u->Host, tok);
            uasActRun(u, &a);
        }
        (void)uasCancelPipes(u);
    }
    tok = RdcuClLock(u->Host);
    for (id = 0; id < UAS_PIPES; id++) {
        u->Pipe[id] = NULL;
    }
    u->StreamsOpen = FALSE;
    u->Selected = FALSE;
    RdcuClUnlock(u->Host, tok);
}

/*
 * The class table's ResetRestore, after the port reset, still gated: the
 * UAS alternate selected again, the four pipes opened, and on a streamed
 * device the streams opened again with the same want and the declaration
 * (record 0012, section 4.7, step 3; roadmap question 123). A grant or an
 * acknowledgment that differs from the start's fails the restore
 * (RDCUCL_E_NOT_SUPPLIED). Nothing reads the pipes meanwhile: InReset holds
 * every post.
 */
static RDCUCL_STATUS uasResetRestore(RDCUCL_INST *u)
{
    RDCUCL_PIPE *set[UAS_SG_PIPES];
    RDCUCL_STREAMS answer;
    RDCUCL_STATUS st;
    RDCUCL_TOKEN tok;
    BOOLEAN sealed;
    ULONG acked;
    ULONG i;

    /* A peer function's reset while a Suspend's seal stands (the engine
       asks none then): restoring would reach the device the QUIET answer
       promised to leave alone, so the restore is refused and the end
       entry ends the instance, the cycle owed for after Resume. */
    tok = RdcuClLock(u->Host);
    sealed = u->Sealed;
    RdcuClUnlock(u->Host, tok);
    if (sealed) {
        return RDCUCL_E_NOT_SUPPLIED;
    }
    st = RdcuClIfSelect(u->Dev, u->Info.InterfaceNumber,
                        u->Info.AlternateSetting);
    if (st != RDCUCL_OK) {
        return st;
    }
    u->Selected = TRUE;
    st = uasOpenPipes(u);
    if (st != RDCUCL_OK || !u->Streamed) {
        return st;
    }
    uasStreamSet(u, set);
    st = RdcuClStreamsOpen(set, UAS_SG_PIPES, u->Granted,
                           RDCUCL_STREAMS_CLIENT_RECOVERS, &answer);
    if (st != RDCUCL_OK) {
        return st;
    }
    u->StreamsOpen = TRUE;
    acked = 0;
    for (i = 0; i < UAS_SG_PIPES; i++) {
        if ((answer.AckMask & (1UL << i)) != 0) {
            acked++;
        }
    }
    if (answer.Granted != u->Granted ||
        UasStreamsContract(acked, UAS_SG_PIPES) !=
            (u->StreamContract ? UAS_SC_CONTRACT : UAS_SC_LEGACY)) {
        return RDCUCL_E_NOT_SUPPLIED;
    }
    return RDCUCL_OK;
}

/*
 * The class table's ResetEnd, the gate lifted. RDCUCL_OK: the quarantine
 * released, the port reset having taken every task, and the stream
 * obligations cleared, every endpoint being new (uasResetDevice,
 * 1857-1868); after a peer's reset the queue runs again. A failure: what
 * the restore opened is closed and the instance is Dead; after a peer's
 * reset the cycle is owed here (record 0012, section 4.7, step 5), after
 * its own, uasResetDevice owes it.
 */
static void uasResetEnd(RDCUCL_INST *u, RDCUCL_STATUS result)
{
    RDCUCL_TOKEN tok;
    BOOLEAN own;
    BOOLEAN queue;

    queue = FALSE;
    if (result != RDCUCL_OK) {
        uasClosePipes(u);
    }
    tok = RdcuClLock(u->Host);
    own = u->OwnReset;
    u->InReset = FALSE;
    if (result == RDCUCL_OK) {
        uasReleaseQuarantine(u);
        u->StreamOwed = FALSE;
        u->StreamGated = 0;
        u->StreamTmfFailed = FALSE;
        /* Every task ended by the port reset: the faster reset's arming
           with them (uasResetDevice, 1858), after a peer's reset too. */
        u->FastArmed = FALSE;
    } else {
        u->Dead = TRUE;
        if (result == RDCUCL_E_GONE) {
            u->Gone = TRUE;
        }
        if (!own) {
            u->CycleOwed = (BOOLEAN)(u->Started && !u->Gone);
            queue = (BOOLEAN)(u->CycleOwed && uasWantRecovery(u));
        }
    }
    RdcuClUnlock(u->Host, tok);
    if (queue) {
        RdcuClWakeWork(u->Host);
    }
    if (!own) {
        uasPump(u);
    }
}

/* ------------------------------------------------------------------ */
/* The upward functions                                               */
/* ------------------------------------------------------------------ */

static BOOLEAN uasLunListed(RDCUCL_INST *u, ULONG lun)
{
    ULONG i;

    for (i = 0; i < u->LunCount; i++) {
        if (u->Lun[i] == lun) {
            return TRUE;
        }
    }
    return FALSE;
}

/* Lock held. Whether this drive's ATA PASS-THROUGH is answered here
   (uasNoAta, uas_pdo.c 471-480): RdcUsbUasNoAtaPassThrough set and the CDB
   one (UasNoAtaCdb). */
static BOOLEAN uasNoAta(RDCUCL_INST *u, const RDCUUAS_REQ *req)
{
    return (BOOLEAN)(u->NoAtaPt && UasNoAtaCdb(req->Cdb, req->CdbLength));
}

/* Lock held. Whether the drive has refused this ATA PASS-THROUGH (by its
   operation code) for this unit since it was opened (uasAtaReplay, uas_pdo.c
   485-500). */
static BOOLEAN uasAtaReplay(RDCUCL_INST *u, ULONG i, const RDCUUAS_REQ *req)
{
    ULONG bit;

    bit = UasAtaBit(req->Cdb, req->CdbLength);
    return (BOOLEAN)(bit != 0 && (u->AtaRefused[i] & bit) != 0);
}

/* UasEngineSubmit (2843-2872): queues one request; it completes later.
   What uasSlotPrepare would answer INVALID_REQUEST is refused here, so
   that no completion runs inside the call (question 491). A unit closed
   (RdcuUasCloseLun) admits nothing; an accepted request is counted in
   its unit's LunRequests until its completion has run. An ATA
   PASS-THROUGH the drive's settings or its own refusals answer here
   (uasNoAta, uasAtaReplay; uasPdoScsiInside's filter, uas_pdo.c 588-597)
   is accepted the same way and queued apart, reaching no device: a pass of
   Work completes it (uasLocalDone), whatever the unit's hold. */
RDCUCL_STATUS RdcuUasSubmit(RDCUCL_INST *u, RDCUUAS_REQ *req)
{
    RDCUCL_TOKEN tok;
    const UCHAR *local;
    BOOLEAN admitted;
    ULONG i;

    if (u == NULL || req == NULL || req->Complete == NULL ||
        req->CdbLength == 0 || req->CdbLength > RDCUUAS_CDB_MAX ||
        req->Attribute > UAS_TASK_ORDERED ||
        req->SenseRoom > UAS_SENSE_MAX ||
        (req->SenseRoom != 0 && req->Sense == NULL) ||
        (req->Length != 0 && req->Buffer == NULL) ||
        req->Direction > UAS_DIR_OUT ||
        (req->Length != 0 && uasDirection(req) == UAS_DIR_NONE) ||
        req->Length > u->CommandBytes || !uasLunListed(u, req->Lun)) {
        return RDCUCL_E_PARAM;
    }
    req->SrbStatus = RDCUUAS_SRB_PENDING;
    req->ScsiStatus = 0;
    req->SenseLength = 0;
    req->Transferred = 0;
    req->Core[1] = NULL;
    req->Core[2] = NULL;
    req->Core[3] = (PVOID)&uasCounted;
    local = NULL;
    tok = RdcuClLock(u->Host);
    i = uasLunIndex(u, req->Lun);
    admitted = (BOOLEAN)(uasAdmit(u) && u->LunOpen[i]);
    if (admitted) {
        if (uasNoAta(u, req)) {
            local = &uasLocalNoAta;
        } else if (uasAtaReplay(u, i, req)) {
            local = &uasLocalReplay;
        }
        if (local != NULL) {
            req->Core[2] = (PVOID)local;
            uasFailNoteLocal(u, req, (BOOLEAN)(local == &uasLocalReplay));
            uasQueuePut(&u->LHead, &u->LTail, req);
        } else {
            uasQueuePut(&u->QHead, &u->QTail, req);
        }
        if (u->LunRequests[i]++ == 0) {
            RdcuClEventReset(u->Host, &u->LunIdle[i]);
        }
    }
    RdcuClUnlock(u->Host, tok);
    if (!admitted) {
        return RDCUCL_E_GONE;
    }
    if (local != NULL) {
        RdcuClWakeWork(u->Host);
        return RDCUCL_OK;
    }
    uasPump(u);
    return RDCUCL_OK;
}

/* UasEngineAbort (2917-2986). */
RDCUCL_STATUS RdcuUasAbort(RDCUCL_INST *u, RDCUUAS_REQ *victim,
                           RDCUUAS_REQ *ctl)
{
    UAS_SLOT *victimSlot;
    RDCUCL_TOKEN tok;
    BOOLEAN admitted;
    BOOLEAN queued;
    BOOLEAN queue;
    ULONG st;

    if (u == NULL || ctl == NULL || ctl->Complete == NULL) {
        return RDCUCL_E_PARAM;
    }
    ctl->SrbStatus = RDCUUAS_SRB_PENDING;
    ctl->Core[1] = NULL;
    ctl->Core[2] = victim;
    ctl->Core[3] = (PVOID)&uasAskAbort;
    queued = FALSE;
    queue = FALSE;
    st = RDCUUAS_SRB_ABORT_FAILED;
    tok = RdcuClLock(u->Host);
    admitted = uasAdmit(u);
    if (admitted && victim != NULL) {
        if (uasQueueTake(&u->QHead, &u->QTail, victim)) {
            queued = TRUE;
            st = RDCUUAS_SRB_SUCCESS;
        } else {
            victimSlot = uasFindSrb(u, victim);
            if (victimSlot != NULL) {
                /* Pinned to this command, not to its request's storage. */
                if (victimSlot->AbortReq == NULL) {
                    victimSlot->AbortReq = ctl;
                }
                /* Its unit taken now: the victim may complete, and its
                   storage go back to the host, while ctl is held. */
                ctl->Lun = victimSlot->Lun;
                uasQueuePut(&u->RHead, &u->RTail, ctl);
                queue = uasWantRecovery(u);
                st = 0;
            }
        }
    }
    RdcuClUnlock(u->Host, tok);
    if (!admitted) {
        return RDCUCL_E_GONE;
    }
    if (queued) {
        uasFailRequest(u, victim, RDCUUAS_SRB_ABORTED);
    }
    if (st == 0) {
        if (queue) {
            RdcuClWakeWork(u->Host);
        }
        return RDCUCL_OK;
    }
    uasFailRequest(u, ctl, st);
    uasPump(u);
    return RDCUCL_OK;
}

/* UasEngineReset (2988-3014): held for the recovery worker, a reset of
   the unit (RdcuUasResetLun) or of the device (RdcuUasResetDevice). */
static RDCUCL_STATUS uasHoldReset(RDCUCL_INST *u, RDCUUAS_REQ *ctl,
                                  const UCHAR *ask)
{
    RDCUCL_TOKEN tok;
    BOOLEAN admitted;
    BOOLEAN queue;

    if (u == NULL || ctl == NULL || ctl->Complete == NULL ||
        !uasLunListed(u, ctl->Lun)) {
        return RDCUCL_E_PARAM;
    }
    ctl->SrbStatus = RDCUUAS_SRB_PENDING;
    ctl->Core[1] = NULL;
    ctl->Core[2] = NULL;
    ctl->Core[3] = (PVOID)ask;
    queue = FALSE;
    tok = RdcuClLock(u->Host);
    admitted = uasAdmit(u);
    if (admitted) {
        uasQueuePut(&u->RHead, &u->RTail, ctl);
        queue = uasWantRecovery(u);
    }
    RdcuClUnlock(u->Host, tok);
    if (!admitted) {
        return RDCUCL_E_GONE;
    }
    if (queue) {
        RdcuClWakeWork(u->Host);
    }
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuUasResetDevice(RDCUCL_INST *u, RDCUUAS_REQ *ctl)
{
    return uasHoldReset(u, ctl, &uasAskResetDevice);
}

RDCUCL_STATUS RdcuUasResetLun(RDCUCL_INST *u, RDCUUAS_REQ *ctl)
{
    return uasHoldReset(u, ctl, &uasAskResetLun);
}

/* UasEngineFlush (3016-3053). */
RDCUCL_STATUS RdcuUasFlush(RDCUCL_INST *u, ULONG lun)
{
    RDCUUAS_REQ *req;
    RDCUUAS_REQ *next;
    RDCUUAS_REQ *dHead;
    RDCUUAS_REQ *dTail;
    RDCUCL_TOKEN tok;
    BOOLEAN admitted;

    if (u == NULL) {
        return RDCUCL_E_PARAM;
    }
    dHead = NULL;
    dTail = NULL;
    tok = RdcuClLock(u->Host);
    admitted = uasAdmit(u);
    if (admitted) {
        for (req = u->QHead; req != NULL; req = next) {
            next = (RDCUUAS_REQ *)req->Core[0];
            if (req->Lun == lun && req->Core[1] == NULL) {
                (void)uasQueueTake(&u->QHead, &u->QTail, req);
                uasQueuePut(&dHead, &dTail, req);
            }
        }
    }
    RdcuClUnlock(u->Host, tok);
    if (!admitted) {
        return RDCUCL_E_GONE;
    }
    while (dHead != NULL) {
        req = dHead;
        (void)uasQueueTake(&dHead, &dTail, req);
        uasFailRequest(u, req, RDCUUAS_SRB_REQUEST_FLUSHED);
    }
    return RDCUCL_OK;
}

/* UasEngineOpenLun (3055-3063): the unit's admission opened again, and
   the drive's refusals of ATA PASS-THROUGH recorded for it forgotten, as
   the PDO's start clears them (uas_pdo.c 318-320). */
RDCUCL_STATUS RdcuUasOpenLun(RDCUCL_INST *u, ULONG lun)
{
    RDCUCL_TOKEN tok;
    BOOLEAN admitted;
    ULONG i;

    if (u == NULL || !uasLunListed(u, lun)) {
        return RDCUCL_E_PARAM;
    }
    tok = RdcuClLock(u->Host);
    admitted = uasAdmit(u);
    if (admitted) {
        i = uasLunIndex(u, lun);
        u->LunOpen[i] = TRUE;
        u->AtaRefused[i] = 0;
    }
    RdcuClUnlock(u->Host, tok);
    return admitted ? RDCUCL_OK : RDCUCL_E_GONE;
}

/* The unit of a held recovery request: an abort's victim's, set in its
   Lun when it was held (RdcuUasAbort), never read from the victim, which
   may have completed since; a reset's own. */
static ULONG uasCtlLun(const RDCUUAS_REQ *ctl)
{
    return ctl->Lun;
}

/*
 * UasEngineCloseLun (3074-3140), with its recovery inline (record 0012,
 * section 5): admission closed and the unit's queued and held requests
 * failed with srbStatus, under one hold; then, with the device reachable,
 * its commands in flight ended by the device first (uasCloseLun: ABORT
 * TASK, escalating), Recovering held throughout so no command starts; with
 * the device not reachable they are ended here, their tags held. It then
 * waits only for the unit's requests' completions, which run in a
 * completion's context and not as a work entry, in steps of
 * UAS_CLOSE_WAIT_MS, until none is left or the wait is cancelled (the
 * detach begun), and returns (roadmap question 646). A pass of Work asked
 * meanwhile runs after it. The commands in flight are taken in the
 * instance's turn (uasTurnTake), so a close called on a thread of the
 * host's own while its executor runs Work waits for that pass to end
 * before it reaches the device, and the pass for the close.
 */
RDCUCL_STATUS RdcuUasCloseLun(RDCUCL_INST *u, ULONG lun, ULONG srbStatus)
{
    RDCUUAS_REQ *req;
    RDCUUAS_REQ *next;
    RDCUUAS_REQ *dHead;
    RDCUUAS_REQ *dTail;
    RDCUCL_TOKEN tok;
    BOOLEAN live;
    BOOLEAN reach;
    BOOLEAN idle;
    BOOLEAN queue;
    BOOLEAN turn;
    ULONG i;
    ULONG t;

    if (u == NULL || !uasLunListed(u, lun) ||
        RDCUUAS_SRB_STATUS(srbStatus) == RDCUUAS_SRB_PENDING) {
        return RDCUCL_E_PARAM;
    }
    dHead = NULL;
    dTail = NULL;
    live = FALSE;
    tok = RdcuClLock(u->Host);
    i = uasLunIndex(u, lun);
    u->LunOpen[i] = FALSE;
    for (req = u->QHead; req != NULL; req = next) {
        next = (RDCUUAS_REQ *)req->Core[0];
        if (req->Lun == lun && req->Core[1] == NULL) {
            (void)uasQueueTake(&u->QHead, &u->QTail, req);
            uasQueuePut(&dHead, &dTail, req);
        }
    }
    for (req = u->RHead; req != NULL; req = next) {
        next = (RDCUUAS_REQ *)req->Core[0];
        if (uasCtlLun(req) == lun) {
            (void)uasQueueTake(&u->RHead, &u->RTail, req);
            uasQueuePut(&dHead, &dTail, req);
        }
    }
    /* Its requests answered with no device contact and not yet completed
       by Work: failed with srbStatus as its queued ones are. */
    for (req = u->LHead; req != NULL; req = next) {
        next = (RDCUUAS_REQ *)req->Core[0];
        if (req->Lun == lun) {
            (void)uasQueueTake(&u->LHead, &u->LTail, req);
            uasQueuePut(&dHead, &dTail, req);
        }
    }
    RdcuClUnlock(u->Host, tok);
    while (dHead != NULL) {
        req = dHead;
        (void)uasQueueTake(&dHead, &dTail, req);
        uasFailRequest(u, req, srbStatus);
    }
    /* Its commands in flight in the instance's turn, which a pass of Work
       running on another thread holds until it ends; a turn not had (the
       detach begun) leaves the device unreached. */
    turn = uasTurnTake(u);
    tok = RdcuClLock(u->Host);
    for (t = 1; t <= UAS_MAX_TAGS && !live; t++) {
        live = uasSlotOfPdo(&u->Slots[t], lun);
    }
    reach = (BOOLEAN)(turn && live && u->Started && !u->Stopping &&
                      !u->Gone && !u->Dead);
    if (reach) {
        u->Recovering = TRUE;
    }
    RdcuClUnlock(u->Host, tok);
    if (reach) {
        uasCloseLun(u, lun, srbStatus);
        /* What the close's recovery left owed (a stream recovery, a
           quarantine) is a pass's, asked now that the close is done. */
        tok = RdcuClLock(u->Host);
        u->Recovering = FALSE;
        queue = uasWantRecovery(u);
        RdcuClUnlock(u->Host, tok);
        if (queue) {
            RdcuClWakeWork(u->Host);
        }
    } else if (live) {
        uasEndPdoSlots(u, lun, srbStatus, TRUE);
    }
    /* The wait below is for completions alone, which need no turn. */
    if (turn) {
        uasTurnGive(u);
    }
    for (;;) {
        tok = RdcuClLock(u->Host);
        idle = (BOOLEAN)(u->LunRequests[i] == 0);
        RdcuClUnlock(u->Host, tok);
        if (idle) {
            break;
        }
        if (RdcuClEventWait(u->Host, &u->LunIdle[i], UAS_CLOSE_WAIT_MS) ==
            RDCUCL_WAIT_CANCELLED) {
            tok = RdcuClLock(u->Host);
            u->Stopping = TRUE;
            RdcuClUnlock(u->Host, tok);
            break;
        }
    }
    /* The unit's hold ends with its close (uas_pdo.c 360: QueueLocked
       cleared at the removal, after UasEngineCloseLun). */
    tok = RdcuClLock(u->Host);
    u->LunHeld[i] = FALSE;
    RdcuClUnlock(u->Host, tok);
    uasPump(u);
    return RDCUCL_OK;
}

void RdcuUasLunInfo(RDCUCL_INST *u, RDCUUAS_LUN_INFO *info)
{
    RDCUCL_TOKEN tok;
    ULONG i;

    UasZero(info, sizeof(*info));
    tok = RdcuClLock(u->Host);
    info->Count = u->LunCount;
    for (i = 0; i < u->LunCount; i++) {
        info->Lun[i] = u->Lun[i];
        UasCopy(info->Inquiry[i], u->Inquiry[i], RDCUUAS_INQUIRY_LENGTH);
    }
    info->MaxTransfer = u->CommandBytes;
    info->Streamed = u->Streamed;
    RdcuClUnlock(u->Host, tok);
}

void RdcuUasStats(RDCUCL_INST *u, RDCUUAS_STATS *stats)
{
    RDCUCL_TOKEN tok;
    ULONG i;

    UasZero(stats, sizeof(*stats));
    tok = RdcuClLock(u->Host);
    for (i = 0; i < RDCUUAS_CTRS; i++) {
        stats->Counters[i] = u->Counters[i];
    }
    for (i = 0; i < RDCUUAS_SCTRS; i++) {
        stats->StreamCounters[i] = u->StreamCounters[i];
    }
    stats->Quarantined = u->Quarantined;
    stats->TagsInUse = UasTagsInUse(&u->Tags);
    stats->Dead = u->Dead;
    stats->Gone = u->Gone;
    stats->StreamContract = u->StreamContract;
    stats->StreamOwed = u->StreamOwed;
    stats->Flushed = u->Flushed;
    stats->FlushRefused = u->FlushRefused;
    stats->Holding = u->Holding;
    stats->Sealed = u->Sealed;
    stats->NoAtaPassThrough = u->NoAtaPt;
    stats->FastReset = u->FastReset;
    stats->FastArmed = u->FastArmed;
    stats->Streamed = u->Streamed;
    stats->CommandBytes = u->CommandBytes;
    stats->QueueDepth = u->QueueDepth;
    stats->Active = u->Active;
    stats->ActiveMax = u->ActiveMax;
    stats->DataCommands = u->DataCommands;
    stats->DataLo = u->DataLo;
    stats->DataHi = u->DataHi;
    stats->LengthMax = u->LengthMax;
    for (i = 0; i < UAS_TELE_BUCKETS; i++) {
        stats->Hist[i] = u->Hist[i];
    }
    for (i = 0; i < UAS_TELE_DEPTHS; i++) {
        stats->DepthHist[i] = u->DepthHist[i];
    }
    for (i = 0; i < u->LunCount && i < RDCUUAS_MAX_LUNS; i++) {
        stats->AtaRefused |= (u->AtaRefused[i] & 3UL) << (2 * i);
    }
    RdcuClUnlock(u->Host, tok);
}

/* The failure ring, copied under the lock (record 0037, section 17.3). */
void RdcuUasFailures(RDCUCL_INST *u, RDCUUAS_FAILS *fails)
{
    RDCUCL_TOKEN tok;

    tok = RdcuClLock(u->Host);
    fails->Count = u->FailCount;
    UasCopy(fails->Entry, u->Fail, sizeof(fails->Entry));
    RdcuClUnlock(u->Host, tok);
}

/* The hold of one unit's queue (rdcuasif.h; xHCI98's QueueLocked, set and
   cleared by uas_pdo.c 618-628, read by uasPump 998-999). */
static RDCUCL_STATUS uasHoldLun(RDCUCL_INST *u, ULONG lun, BOOLEAN hold)
{
    RDCUCL_TOKEN tok;

    if (u == NULL || !uasLunListed(u, lun)) {
        return RDCUCL_E_PARAM;
    }
    tok = RdcuClLock(u->Host);
    u->LunHeld[uasLunIndex(u, lun)] = hold;
    RdcuClUnlock(u->Host, tok);
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuUasHoldLun(RDCUCL_INST *u, ULONG lun)
{
    return uasHoldLun(u, lun, TRUE);
}

/* UasEngineUnlockQueue (3438-3442): the hold lifted, what waited started. */
RDCUCL_STATUS RdcuUasReleaseLun(RDCUCL_INST *u, ULONG lun)
{
    RDCUCL_STATUS st;

    st = uasHoldLun(u, lun, FALSE);
    if (st == RDCUCL_OK) {
        uasPump(u);
    }
    return st;
}

/* ------------------------------------------------------------------ */
/* The sleep hold and the wake check (work context; record 0033)      */
/* ------------------------------------------------------------------ */

/* A deadline of ms from now (uasDeadlineStart, 3213-3221), over the
   host's monotonic clock in place of the system time's low word. */
static void uasDeadlineStart(UAS_DEADLINE *d, ULONG ms)
{
    d->Start = RdcuClClockMs();
    d->Budget = ms;
}

/* What is left of it, 0 once it has passed (uasDeadlineLeft, 3223-3238). */
static ULONG uasDeadlineLeft(UAS_DEADLINE *d)
{
    ULONG spent;

    spent = RdcuClClockMs() - d->Start;
    return (spent < d->Budget) ? d->Budget - spent : 0;
}

/* An internal command against a deadline (UasInternalCommandEx with one,
   3297-3299 and 3347): none sent once it has passed; its own timeout and
   its wait what is left of it, at most an internal command's own bound. */
static RDCUCL_STATUS uasDeadlineCommand(RDCUCL_INST *u, ULONG lun,
                                        const UCHAR *cdb, ULONG cdbLength,
                                        PVOID buffer, ULONG length,
                                        ULONG *transferred, ULONG *scsiStatus,
                                        UCHAR *sense, ULONG *senseLength,
                                        UAS_DEADLINE *deadline)
{
    ULONG left;

    *transferred = 0;
    *scsiStatus = 0;
    if (senseLength != NULL) {
        *senseLength = 0;
    }
    left = uasDeadlineLeft(deadline);
    if (left == 0) {
        return RDCUCL_E_TIMEOUT;
    }
    if (left > UAS_ICMD_TIMEOUT_S * 1000UL) {
        left = UAS_ICMD_TIMEOUT_S * 1000UL;
    }
    return uasInternalCommandAs(u, lun, cdb, cdbLength, buffer, length,
                                transferred, scsiStatus, sense, senseLength,
                                left, FALSE, NULL);
}

/* Lock held. Nothing of the engine's own in flight, owed or about to be
   (uasQuiescentLocked, 3502-3517): every slot free, the shared read idle,
   no recovery queued or running; and, beyond the candidate's, no internal
   command queued, no held recovery request, no stream recovery owed, no
   tag quarantined and no transfer kept, each of which a pass of Work or
   the layer below would still take to the device; and no reset of the
   device running (InReset), whose entries a peer function's reset may
   call on its own thread, outside the turn. */
static BOOLEAN uasQuiescentLocked(RDCUCL_INST *u)
{
    RDCUUAS_REQ *req;
    ULONG t;

    if (u->InReset ||
        u->Recovering || u->RecoveryQueued || u->SharedStatus.Busy ||
        u->SharedStatus.CancelRefs != 0 || u->RHead != NULL ||
        u->StreamOwed || u->Quarantined != 0 || u->Kept) {
        return FALSE;
    }
    for (t = 1; t <= UAS_MAX_TAGS; t++) {
        if (u->Slots[t].State != UAS_SLOT_FREE) {
            return FALSE;
        }
    }
    for (req = u->QHead; req != NULL; req = (RDCUUAS_REQ *)req->Core[0]) {
        if (req->Core[1] != NULL) {
            return FALSE;
        }
    }
    return TRUE;
}

/* The seal lifted (the wake check's, or a later sleep's): the recovery
   refused while it stood asked now (uasUnseal, 3520-3540). No lock held. */
static void uasUnseal(RDCUCL_INST *u)
{
    RDCUCL_TOKEN tok;
    BOOLEAN queue;

    queue = FALSE;
    tok = RdcuClLock(u->Host);
    if (u->Sealed) {
        u->Sealed = FALSE;
        queue = uasWantRecovery(u);
    }
    RdcuClUnlock(u->Host, tok);
    if (queue) {
        RdcuClWakeWork(u->Host);
    }
}

/* The open units, by their places in the list (uasLunsHold, 3544-3562).
   No reference is taken: the list is the instance's own, and no close of a
   unit runs beside a power entry, one entry of an instance running at a
   time (rdcuclen.h). Returns how many. */
static ULONG uasLunsHold(RDCUCL_INST *u, ULONG *idx)
{
    RDCUCL_TOKEN tok;
    ULONG n;
    ULONG i;

    n = 0;
    tok = RdcuClLock(u->Host);
    for (i = 0; i < u->LunCount; i++) {
        if (u->LunOpen[i]) {
            idx[n++] = i;
        }
    }
    RdcuClUnlock(u->Host, tok);
    return n;
}

/* One identity read, retried past a UNIT ATTENTION (UAS_ID_TRIES in all);
   one with ASC 28h marks the record (uasIdCommand, 3580-3608). Returns the
   command's status, with *cls its sense's class on a CHECK CONDITION. */
static RDCUCL_STATUS uasIdCommand(RDCUCL_INST *u, ULONG lun, const UCHAR *cdb,
                                  ULONG cdbLength, PUCHAR buf, ULONG length,
                                  ULONG *got, UAS_LUN_ID *id, ULONG *cls,
                                  UAS_DEADLINE *deadline)
{
    UCHAR sense[UAS_ICMD_SENSE];
    ULONG senseLength;
    ULONG tries;
    ULONG scsi;
    RDCUCL_STATUS status;

    status = RDCUCL_E_IO;
    for (tries = 0; tries < UAS_ID_TRIES; tries++) {
        *cls = UAS_SENSE_OTHER;
        status = uasDeadlineCommand(u, lun, cdb, cdbLength, buf, length, got,
                                    &scsi, sense, &senseLength, deadline);
        if (status == RDCUCL_OK || scsi != UAS_SCSI_CHECK_CONDITION) {
            return status;
        }
        *cls = UasSenseClass(sense, senseLength);
        if (*cls == UAS_SENSE_UA_MEDIUM) {
            id->MediumChanged = 1;
        } else if (*cls != UAS_SENSE_UA) {
            return status;
        }
    }
    return status;
}

/* A vital product data page read whole: its advertised length must have
   come in full and fit max, or the read fails, a prefix never taken for
   the identity (uasIdPage, 3613-3641). Returns the length, *ok FALSE on
   failure. */
static ULONG uasIdPage(RDCUCL_INST *u, ULONG lun, UCHAR page, PUCHAR buf,
                       PUCHAR out, ULONG max, UAS_LUN_ID *id,
                       UAS_DEADLINE *deadline, BOOLEAN *ok)
{
    UCHAR cdb[6];
    ULONG got;
    ULONG cls;
    ULONG n;

    UasZero(cdb, sizeof(cdb));
    cdb[0] = 0x12;                          /* INQUIRY, EVPD */
    cdb[1] = 0x01;
    cdb[2] = page;
    cdb[4] = (UCHAR)UAS_ID_PAGE_BYTES;
    *ok = FALSE;
    if (uasIdCommand(u, lun, cdb, 6, buf, UAS_ID_PAGE_BYTES, &got, id, &cls,
                     deadline) != RDCUCL_OK ||
        got < 4 || buf[1] != page) {
        return 0;
    }
    n = (page == 0x80) ? (ULONG)buf[3] : (((ULONG)buf[2] << 8) | buf[3]);
    if (n > got - 4 || n > max) {
        return 0;
    }
    UasCopy(out, buf + 4, n);
    *ok = TRUE;
    return n;
}

/*
 * One unit's identity (UAS_LUN_ID; uasReadId, 3650-3760): INQUIRY's
 * removable bit, pages 0x80 and 0x83 when page 0x00 lists them, read whole,
 * READ CAPACITY (10), (16) above (10)'s range, or no medium. NOT READY
 * becoming ready, or wanting a start, is given START STOP UNIT (start, no
 * LoEj: nothing written) and the read retried every UAS_POWER_READY_MS
 * within the deadline. A sleep cancelled (the detach begun) closes
 * admission and ends the read, failed.
 */
static void uasReadId(RDCUCL_INST *u, ULONG lun, UAS_LUN_ID *id,
                      UAS_DEADLINE *deadline)
{
    UCHAR cdb[16];
    PUCHAR buf;
    RDCUCL_TOKEN tok;
    ULONG got;
    ULONG cls;
    ULONG has80;
    ULONG has83;
    BOOLEAN started;
    BOOLEAN ok;

    UasZero(id, sizeof(*id));
    buf = (PUCHAR)RdcuClMemAlloc(UAS_ID_PAGE_BYTES);
    if (buf == NULL) {
        return;
    }
    UasZero(cdb, sizeof(cdb));
    cdb[0] = 0x12;                          /* INQUIRY */
    cdb[4] = 36;
    if (uasIdCommand(u, lun, cdb, 6, buf, 36, &got, id, &cls,
                     deadline) != RDCUCL_OK || got < 2) {
        goto done;
    }
    id->Removable = ((buf[1] & 0x80) != 0) ? 1UL : 0UL;

    has80 = 0;
    has83 = 0;
    cdb[1] = 0x01;                          /* EVPD, page 0x00 */
    cdb[2] = 0x00;
    cdb[4] = (UCHAR)UAS_ID_PAGE_BYTES;
    if (uasIdCommand(u, lun, cdb, 6, buf, UAS_ID_PAGE_BYTES, &got, id, &cls,
                     deadline) == RDCUCL_OK) {
        /* The whole list, or the read failed: a page cut off is never
           taken as one the unit lacks. */
        if (!UasVpdListComplete(buf, got)) {
            goto done;
        }
        has80 = UasVpdListHas(buf, got, 0x80);
        has83 = UasVpdListHas(buf, got, 0x83);
    } else if (cls != UAS_SENSE_ILLEGAL) {
        /* Not a unit without the pages: a read that failed. */
        goto done;
    }
    if (has80) {
        id->SerialLength = uasIdPage(u, lun, 0x80, buf, id->Serial,
                                     UAS_ID_SERIAL_MAX, id, deadline, &ok);
        if (!ok) {
            goto done;
        }
    }
    if (has83) {
        id->DevIdLength = uasIdPage(u, lun, 0x83, buf, id->DevId,
                                    UAS_ID_DEVID_MAX, id, deadline, &ok);
        if (!ok) {
            goto done;
        }
    }

    started = FALSE;
    for (;;) {
        UasZero(cdb, sizeof(cdb));
        cdb[0] = 0x25;                      /* READ CAPACITY (10) */
        if (uasIdCommand(u, lun, cdb, 10, buf, 8, &got, id, &cls,
                         deadline) == RDCUCL_OK) {
            if (got < 8) {
                break;
            }
            if (buf[0] == 0xFF && buf[1] == 0xFF && buf[2] == 0xFF &&
                buf[3] == 0xFF) {
                UasZero(cdb, sizeof(cdb));
                cdb[0] = 0x9E;              /* READ CAPACITY (16) */
                cdb[1] = 0x10;
                cdb[13] = 32;
                if (uasIdCommand(u, lun, cdb, 16, buf, 32, &got, id, &cls,
                                 deadline) != RDCUCL_OK || got < 12) {
                    break;
                }
                UasCopy(id->Cap, buf, 12);
            } else {
                UasZero(id->Cap, sizeof(id->Cap));
                UasCopy(id->Cap + 4, buf, 8);
            }
            id->CapState = UAS_ID_CAP_VALID;
            break;
        }
        if (cls == UAS_SENSE_NO_MEDIUM) {
            id->CapState = UAS_ID_CAP_NO_MEDIUM;
            break;
        }
        if (cls != UAS_SENSE_BECOMING ||
            uasDeadlineLeft(deadline) < UAS_POWER_READY_MS) {
            break;
        }
        if (!started) {
            UasZero(cdb, sizeof(cdb));
            cdb[0] = 0x1B;                  /* START STOP UNIT: start */
            cdb[4] = 0x01;
            (void)uasIdCommand(u, lun, cdb, 6, NULL, 0, &got, id, &cls,
                               deadline);
            started = TRUE;
        }
        if (RdcuClSleep(u->Host, UAS_POWER_READY_MS) ==
            RDCUCL_WAIT_CANCELLED) {
            tok = RdcuClLock(u->Host);
            u->Stopping = TRUE;
            RdcuClUnlock(u->Host, tok);
            break;
        }
    }
    id->Read = (id->CapState != UAS_ID_CAP_FAILED) ? 1UL : 0UL;

done:
    RdcuClMemFree(buf);
}

/* Lock held. The instance runs: started, not stopping, gone or Dead. */
static BOOLEAN uasRunning(RDCUCL_INST *u)
{
    return (BOOLEAN)(u->Started && !u->Stopping && !u->Gone && !u->Dead);
}

/*
 * The class table's Suspend (UasEngineSleep, 3773-3893, less the bus's
 * resume requests, which are the front end's between the entries: record
 * 0012, section 8; record 0033, section 2.1). The hold, a hold still
 * standing carried on (stacked: its records stay the baseline its check
 * compares with, and this sleep answers no KEEP) with its seal lifted; the
 * drain within UAS_POWER_PHASE_MS, a recovery owed meanwhile run here by
 * a pass of Work, which cannot run beside this entry (record 0012, section
 * 5); each open unit's identity read (not when stacked) and its cache
 * flushed; then the proof and the seal in one hold of the lock. Answers
 * RDCUCL_SUSPEND_QUIET with the seal when the drain ended and the proof
 * holds, with RDCUCL_SUSPEND_KEEP where xHCI98 declares (3842-3889); 0
 * otherwise, and 0 at once, nothing held, when the instance is not running.
 * A cancelled wait (the detach begun) closes admission and answers 0. All
 * of it in the instance's turn (uasSuspend).
 */
static ULONG uasSuspendTurn(RDCUCL_INST *u)
{
    UAS_DEADLINE deadline;
    ULONG idx[RDCUUAS_MAX_LUNS];
    UCHAR cdb[10];
    RDCUCL_TOKEN tok;
    RDCUCL_STATUS status;
    ULONG answer;
    ULONG count;
    ULONG flushed;
    ULONG refused;
    ULONG got;
    ULONG scsi;
    ULONG left;
    ULONG i;
    BOOLEAN ok;
    BOOLEAN run;
    BOOLEAN declare;
    BOOLEAN stacked;

    tok = RdcuClLock(u->Host);
    ok = uasRunning(u);
    RdcuClUnlock(u->Host, tok);
    if (!ok) {
        return 0;
    }
    uasUnseal(u);
    tok = RdcuClLock(u->Host);
    stacked = u->Holding;
    u->Holding = TRUE;
    RdcuClUnlock(u->Host, tok);
    uasDeadlineStart(&deadline, UAS_POWER_PHASE_MS);

    for (;;) {
        tok = RdcuClLock(u->Host);
        ok = uasQuiescentLocked(u);
        run = (BOOLEAN)(u->RecoveryQueued && !u->Recovering);
        RdcuClUnlock(u->Host, tok);
        if (ok || uasDeadlineLeft(&deadline) == 0) {
            break;
        }
        if (run) {
            uasRecover(u, &deadline);
        }
        if (RdcuClSleep(u->Host, UAS_POWER_POLL_MS) == RDCUCL_WAIT_CANCELLED) {
            tok = RdcuClLock(u->Host);
            u->Stopping = TRUE;
            RdcuClUnlock(u->Host, tok);
            return 0;
        }
    }
    /* Drained, or nothing more is sent: a drain that timed out flushes
       nothing and answers nothing. */
    declare = (BOOLEAN)(ok && !stacked);
    flushed = 0;
    refused = 0;
    count = ok ? uasLunsHold(u, idx) : 0;
    for (i = 0; ok && i < count; i++) {
        if (!stacked) {
            uasReadId(u, u->Lun[idx[i]], &u->Id[idx[i]], &deadline);
        }
        if (!UasIdMatch(&u->Id[idx[i]], &u->Id[idx[i]])) {
            /* One the wake check could not pass: kept, it would only be
               ended then. Its cache is flushed all the same. */
            declare = FALSE;
        }
        UasZero(cdb, sizeof(cdb));
        cdb[0] = 0x35;                      /* SYNCHRONIZE CACHE (10) */
        status = uasDeadlineCommand(u, u->Lun[idx[i]], cdb, 10, NULL, 0,
                                    &got, &scsi, NULL, NULL, &deadline);
        if (status == RDCUCL_OK) {
            flushed++;
        } else if (status == RDCUCL_E_IO &&
                   scsi == UAS_SCSI_CHECK_CONDITION) {
            refused++;
        } else {
            /* Timed out (abandoned), failed in transport or cancelled: the
               phase ends. */
            ok = FALSE;
            declare = FALSE;
        }
    }
    /* A phase whose deadline has passed keeps nothing, whatever came back
       meanwhile. */
    left = uasDeadlineLeft(&deadline);
    answer = 0;
    tok = RdcuClLock(u->Host);
    u->Flushed = flushed;
    u->FlushRefused = refused;
    /* The proof and the seal in one hold of the lock: with the pump held
       and no recovery to be queued, nothing reaches the device from here
       to Resume. */
    if (ok && uasRunning(u) && uasQuiescentLocked(u)) {
        u->Sealed = TRUE;
        answer = RDCUCL_SUSPEND_QUIET;
        if (declare && left != 0) {
            answer |= RDCUCL_SUSPEND_KEEP;
        }
    }
    RdcuClUnlock(u->Host, tok);
    return answer;
}

/* The class table's Suspend: uasSuspendTurn in the instance's turn; a
   turn not had (the detach begun) answers 0. */
static ULONG uasSuspend(RDCUCL_INST *u)
{
    ULONG answer;

    if (!uasTurnTake(u)) {
        return 0;
    }
    answer = uasSuspendTurn(u);
    uasTurnGive(u);
    return answer;
}

/* Every open unit read again and compared with its record; all passing,
   the records refreshed (uasMediumCheck, 3945-3969). */
static BOOLEAN uasMediumCheck(RDCUCL_INST *u, UAS_DEADLINE *deadline)
{
    ULONG idx[RDCUUAS_MAX_LUNS];
    UAS_LUN_ID *now;
    BOOLEAN ok;
    ULONG count;
    ULONG i;

    now = (UAS_LUN_ID *)RdcuClMemAlloc(sizeof(UAS_LUN_ID) * RDCUUAS_MAX_LUNS);
    if (now == NULL) {
        return FALSE;
    }
    count = uasLunsHold(u, idx);
    ok = TRUE;
    for (i = 0; ok && i < count; i++) {
        uasReadId(u, u->Lun[idx[i]], &now[i], deadline);
        ok = (BOOLEAN)UasIdMatch(&u->Id[idx[i]], &now[i]);
    }
    for (i = 0; ok && i < count; i++) {
        UasCopy(&u->Id[idx[i]], &now[i], sizeof(UAS_LUN_ID));
    }
    RdcuClMemFree(now);
    return ok;
}

/*
 * The class table's Resume (UasEngineWake, 3922-3941, and uasWakeWorker,
 * 3980-4088, less the bus's requests and UasWakeDecide, which the front
 * end's hint carries: record 0033, section 2.2). For a hold standing: the
 * seal lifted; SAME releases, KEPT checks every open unit's identity
 * (uasMediumCheck) within UAS_POWER_PHASE_MS, LOST or any other hint
 * fails. Failed: the instance Dead, every command ended NO_DEVICE with its
 * tag held, and the cycle owed and asked (record 0012, section 4.7, step
 * 5), a pass asked for the held requests; then the hold ends, a sleep's
 * timeouts forgotten (4072), and the queue runs. RDCUCL_OK when the
 * instance runs on, RDCUCL_E_GONE when it does not.
 */
static RDCUCL_STATUS uasResume(RDCUCL_INST *u, ULONG hint)
{
    UAS_DEADLINE deadline;
    RDCUCL_TOKEN tok;
    BOOLEAN held;
    BOOLEAN pass;
    BOOLEAN queue;
    BOOLEAN running;
    BOOLEAN turn;

    turn = uasTurnTake(u);
    tok = RdcuClLock(u->Host);
    held = (BOOLEAN)(turn && u->Holding);
    RdcuClUnlock(u->Host, tok);
    if (held) {
        uasDeadlineStart(&deadline, UAS_POWER_PHASE_MS);
        uasUnseal(u);
        if (hint == RDCUCL_RESUME_SAME) {
            pass = TRUE;
        } else if (hint == RDCUCL_RESUME_KEPT) {
            pass = uasMediumCheck(u, &deadline);
        } else {
            pass = FALSE;
        }
        queue = FALSE;
        tok = RdcuClLock(u->Host);
        if (!pass) {
            u->Dead = TRUE;
            u->CycleOwed = (BOOLEAN)(u->Started && !u->Stopping && !u->Gone);
            queue = uasWantRecovery(u);
        }
        u->Holding = FALSE;
        UasFinalClear(u->FinalResets, UAS_FINAL_DIR_IN | UAS_FINAL_DIR_OUT);
        RdcuClUnlock(u->Host, tok);
        if (!pass) {
            uasAbortAll(u, RDCUUAS_SRB_NO_DEVICE, TRUE);
            uasCycleOwed(u);
        }
        if (queue) {
            RdcuClWakeWork(u->Host);
        }
        uasPump(u);
    }
    if (turn) {
        uasTurnGive(u);
    }
    tok = RdcuClLock(u->Host);
    running = uasRunning(u);
    RdcuClUnlock(u->Host, tok);
    return running ? RDCUCL_OK : RDCUCL_E_GONE;
}

/* ------------------------------------------------------------------ */
/* The class table                                                    */
/* ------------------------------------------------------------------ */

static const RDCUCL_MATCH uasMatch[1] = {
    { RDCUCL_MATCH_CLASS | RDCUCL_MATCH_SUBCLASS | RDCUCL_MATCH_PROTOCOL,
      UAS_CLASS, UAS_SUBCLASS, UAS_PROTOCOL, 0, 0, 0 }
};

/* A drive's own settings (record 0012, section 11; question 129), by the
   indices UAS_SET_*, read at Attach (uasReadNoAta): name, default, least,
   most. */
static const RDCUCL_SETTING uasSettings[UAS_SETTINGS] = {
    { "RdcUsbUasNoAtaPassThrough", 0, 0, 1 },
    { "RdcUsbUasFastReset", 0, 0, 1 }
};

const RDCUCL_CLASS RdcuUasClass = {
    RDCUCL_CONTRACT_VERSION,
    "uas",
    uasMatch,
    1,
    uasSettings,
    UAS_SETTINGS,
    uasAttach,
    uasDetach,
    uasWork,
    uasDeferred,
    uasResetBegin,
    uasResetRestore,
    uasResetEnd,
    uasSuspend,
    uasResume
};
