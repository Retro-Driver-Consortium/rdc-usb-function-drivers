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
#include "rdcuomc.h"
#include "rdcuasrp.h"
#define RDCUMEM_NO_COPY
#define RDCUMEM_FILL
#include "rdcumem.h"

/* xHCI98's uas.h 52-60. */
#define UAS_STATUS_BUFFER       288     /* a SENSE IU with all 252 sense bytes (16 + 252) */
#define UAS_MAX_TRANSFER        0x10000UL   /* the command size when the layer below answers none */
#define UAS_DEFAULT_TIMEOUT     30      /* seconds, a request that names none */
#define UAS_TMF_TIMEOUT_MS      3000UL
#define UAS_PORT_WAIT_MS    10000UL
#define UAS_COMPLETION_MS   2000UL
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
#define UAS_POWER_READY_MS        500UL
#define UAS_POWER_POLL_MS       10UL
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
static const UCHAR uasAskQualification = 5;
/* Core[3] of a host's request that RdcuUasSubmit accepted: counted in its
   unit's LunRequests until its completion has run or is held for handback. */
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
#define UAS_SETTINGS            5UL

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
    BOOLEAN             Kept;           /* a keep was reported for this transfer */
    BOOLEAN             AwaitingHandback;
    LONG                CancelRefs;     /* RdcuClXferCancel calls not yet returned */
#ifdef RDCU_IOS_PERF
    RDCU_IOTICK         PerfStatusIrp;
#endif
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
    BOOLEAN             Kept;           /* a transfer of it was kept */
    BOOLEAN             PermanentKept;
    BOOLEAN             OpticalProtected;
    BOOLEAN             OpticalHandled;
    BOOLEAN             IuSent;
    BOOLEAN             ReserveLoan;
    BOOLEAN             SilentLoan;
    ULONG               ReadyOrder;
    ULONG               MarkerGeneration;
    ULONG               MarkerCeiling;
    ULONG               MediaGeneration;
    BOOLEAN             PrivatePoll;
    RDCUUAS_REQ        *KeptRequest;    /* retired, waiting for buffer ownership */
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
    ULONG               ActiveUntil;    /* absolute for scoped requests */
    ULONG               Generation;
    BOOLEAN             RefusedBeforeData;
    BOOLEAN             CommandRefused;
    BOOLEAN             TaskEnded;     /* accounted for by a successful TMF */
    BOOLEAN             FinalStatus;    /* validated SENSE IU */
    BOOLEAN             Progress;       /* READY or observed data movement */
    BOOLEAN             UncertainData;  /* a data failure can conceal progress */
    BOOLEAN             LadderChecked;  /* this slot's recovery joined the IOP ladder */
    BOOLEAN             LadderDenied;   /* the IOP spent its ladder on an earlier slot */
    BOOLEAN             CutoffSent;     /* the denied slot's active cutoff was published */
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
    ULONG               Until;
    RDCUUAS_REQ         Req;
    UCHAR               Sense[UAS_ICMD_SENSE];
    UCHAR               Buffer[UAS_ICMD_BUFFER];
} UAS_ICMD;

typedef struct UasOpticalMarker {
    ULONG Generation;
    ULONG Until;
} UAS_OPTICAL_MARKER;

typedef struct UasPrivateOptical {
    RDCUUAS_REQ *Caller;
    const RDCU_OM_QUALIFICATION *Form;
    RDCU_OM_OPERATION Operation;
    ULONG Until;
    ULONG Next;
    ULONG Step;
    ULONG StopStatus;
    BOOLEAN Acked;
    BOOLEAN PollOwned;
    BOOLEAN Fallback;
    UCHAR Format[RDCU_OM_FORMAT_BYTES];
    UCHAR Data[RDCU_OM_PROBE_BYTES];
    UCHAR Sense[UAS_SENSE_MAX];
    RDCUUAS_REQ Poll;
} UAS_PRIVATE_OPTICAL;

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
    BOOLEAN             Kept;               /* latched once the transport reports a keep */
    BOOLEAN             PermanentKept;       /* a transfer cannot be handed back */
    BOOLEAN             Released;            /* attach or detach gave up ownership */
    ULONG               Handbacks;           /* provisional transfer references */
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
    BOOLEAN             ScopedRecovery; /* recovery turn, set under the lock */
    BOOLEAN             PortScoped;     /* scoped port phase, under the lock */
    ULONG               RecoveryUntil;
    ULONG               RecoveryId;
    ULONG               RecoveryAccepted;
    ULONG               RecoveryTag;
    ULONG               RecoveryGeneration;
    ULONG               RecoveryLun;
    ULONG               RecoveryCdb;
    ULONG               PortUntil;
    ULONG               AbortGeneration;
    ULONG               NexusProgress;
    ULONG               OpticalTmfProgress;
    BOOLEAN             OpticalStep;       /* a single non-scoped TMF, recovery turn held */
    BOOLEAN             OpticalTmfSilent;
    BOOLEAN             OpticalSharedFault;
    BOOLEAN             OpticalDeferred;
    BOOLEAN             OpticalRundown;
    BOOLEAN             OpticalRundownAbort;
    BOOLEAN             OpticalSingle;
    ULONG               OpticalSerialGood;
    ULONG               OpticalBlockerCount;
    RDCUUAS_RP_GENERATION OpticalBlockers[UAS_MAX_TAGS + RDCUUAS_MAX_LUNS];
    UAS_OPTICAL_MARKER  OpticalMarker[RDCUUAS_MAX_LUNS];
    ULONG              OpticalSerial;
    ULONG              MediaGeneration[RDCUUAS_MAX_LUNS];
    USHORT             OpticalProfile[RDCUUAS_MAX_LUNS];
    ULONG              OpticalNoConvert[RDCUUAS_MAX_LUNS];
    UAS_PRIVATE_OPTICAL PrivateOptical;
    ULONG               ProbeGeneration; /* device-wide private admission */
    ULONG               ProbeRestoreGen;
    ULONG               RestoreGen;
    BOOLEAN             ProbeProved;
    ULONG               WakeSerial;
    ULONG               WakeGeneration[RDCUUAS_MAX_LUNS];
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
    ULONG               MaxCommands;         /* requested normal-command cap */
    BOOLEAN             DepthCapped;        /* MaxCommands reduced negotiated depth */
    BOOLEAN             FixedTag;            /* normal commands own only tag 1 */
    ULONG               Active;
    ULONG               WriterTag;
    ULONG               WriterSerial;
    ULONG               SilentLoans;
    ULONG               ReserveTag;
    ULONG               ManagementTag;
    ULONG               ReadySerial;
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
#ifdef RDCU_IOS_PERF
    RDCU_IOTICK         PerfLastStatus[RDCUUAS_MAX_LUNS];
#endif
    ULONG               Lun[RDCUUAS_MAX_LUNS];
    UCHAR               Inquiry[RDCUUAS_MAX_LUNS][RDCUUAS_INQUIRY_LENGTH];
    BOOLEAN             LunOpen[RDCUUAS_MAX_LUNS];      /* a unit's admission (UasEngineOpenLun) */
    BOOLEAN             LunHeld[RDCUUAS_MAX_LUNS];      /* its queue held (RdcuUasHoldLun; QueueLocked) */
    UAS_LUN_ID          Id[RDCUUAS_MAX_LUNS];           /* its identity as the last sleep read it (the PDO's Id) */
    ULONG               Flushed;            /* the last Suspend's flushes answered */
    ULONG               FlushRefused;       /* and refused with CHECK CONDITION */
    ULONG               LunRequests[RDCUUAS_MAX_LUNS];  /* its requests still counted for unit close */
    RDCUCL_EVENT        LunIdle[RDCUUAS_MAX_LUNS];      /* set when that count reaches 0 */
    UAS_ICMD            RecoveryIcmd;       /* the recovery phase's own command (uasIcmdTake) */
    RDCUCL_EVENT        Turn;               /* set: no turn taken (uasTurnTake) */
    struct UasDeadline *Bound;              /* the power deadline during recovery; NULL otherwise (the turn's holder) */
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
    BOOLEAN             Pump;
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

static void UasZero(PVOID p, ULONG n)
{
    RdcuMemFill(p, 0, n);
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

#define UAS_SIBLING_TAG 3UL
#define UAS_RESERVE_FIRST_RETRY_MS 100UL
#define UAS_RESERVE_MAX_RETRY_MS  1000UL
#define UAS_RESERVE_RETRY_CAP_MS 10000UL

/* Context: deferred or work. Lock: instance lock held. */
static ULONG uasTagBit(ULONG tag)
{
    return tag != 0 ? 1UL << (tag - 1) : 0;
}

/* Context: deferred or work. Lock: instance lock held. */
static ULONG uasFreeTag(RDCUCL_INST *u, ULONG allow)
{
    ULONG tag;

    for (tag = 1; tag <= u->Tags.Count; ++tag) {
        if ((allow & uasTagBit(tag)) != 0 && !UasTagBusy(&u->Tags, tag)) {
            return tag;
        }
    }
    return 0;
}

/* Leave the two-tag cursor to legacy command dispatch. Context:
   deferred or work. Lock: instance lock held. */
static ULONG uasTakeRole(RDCUCL_INST *u, ULONG allow)
{
    ULONG tag = uasFreeTag(u, allow);

    u->Tags.Map |= uasTagBit(tag);
    return tag;
}

/* Context: deferred or work. Lock: instance lock held. */
static ULONG uasManagementAllowed(RDCUCL_INST *u)
{
    ULONG allow = u->ManagementTag != 0 ? uasTagBit(u->ManagementTag) : ~0UL;

    return u->FixedTag ? allow & ~uasTagBit(1) : allow;
}

/* Context: deferred or work. Lock: instance lock held. */
static BOOLEAN uasLendReserve(RDCUCL_INST *u)
{
    return (BOOLEAN)(u->WriterTag != 0 && u->ReserveTag != 0 &&
        !u->OpticalSingle && u->SilentLoans < 2 && (u->Quarantined & uasTagBit(u->ReserveTag)) == 0 &&
        !u->Slots[u->WriterTag].Aborted && !u->Slots[u->WriterTag].Finishing);
}

/* Context: deferred or work. Lock: instance lock held. */
static void uasReleaseRoles(RDCUCL_INST *u)
{
    ULONG tag, spare;

    if (u->Streamed && u->WriterTag != 0) {
        for (tag = 0; tag != 2; ++tag) {
            ULONG *role = tag == 0 ? &u->ManagementTag : &u->ReserveTag;

            if ((u->Quarantined & uasTagBit(*role)) != 0) {
                spare = uasFreeTag(u, ~(uasTagBit(u->ManagementTag) |
                                        uasTagBit(u->ReserveTag)));
                if (spare != 0) {
                    *role = spare;
                }
            }
        }
    }
    if (u->WriterTag == 0 && u->ReserveTag != 0 &&
        !UasTagBusy(&u->Tags, u->ReserveTag) &&
        !UasTagBusy(&u->Tags, u->ManagementTag)) {
        u->ReserveTag = 0;
        u->ManagementTag = 0;
        if (!u->Streamed) {
            u->Tags.Count = 2;
        }
    }
}

/* Context: deferred or work. Lock: instance lock held. */
static BOOLEAN uasProtected(const UAS_SLOT *slot)
{
    return (BOOLEAN)(slot->Request != NULL && slot->OpticalProtected &&
                     slot->State != UAS_SLOT_FREE);
}

/* Context: deferred or work. Lock: instance lock held. */
static BOOLEAN uasAnyProtected(RDCUCL_INST *u)
{
    ULONG tag;

    for (tag = 1; tag <= u->Tags.Count; ++tag) {
        if (uasProtected(&u->Slots[tag])) {
            return TRUE;
        }
    }
    if (u->PrivateOptical.Caller != NULL) {
        return TRUE;
    }
    for (tag = 0; tag < u->LunCount; ++tag) {
        if (u->OpticalMarker[tag].Generation != 0) {
            return TRUE;
        }
    }
    return FALSE;
}

/* Context: deferred or work. Lock: instance lock held. */
static void uasOpticalClearDeferred(RDCUCL_INST *u)
{
    u->OpticalDeferred = FALSE;
    u->OpticalBlockerCount = 0;
}

/* Context: deferred or work. Lock: instance lock held. */
static BOOLEAN uasOpticalRearm(RDCUCL_INST *u, ULONG lun, ULONG tag,
                                ULONG generation, BOOLEAN fault)
{
    RDCUUAS_RP_FACTS f;
    RDCUUAS_RP_DECISION d;
    RDCUUAS_RP_GENERATION retired;

    if (!u->OpticalDeferred || generation == 0) {
        return FALSE;
    }
    UasZero(&f, sizeof(f));
    retired.Lun = lun;
    retired.Tag = tag;
    retired.Generation = generation;
    retired.Marker = (BOOLEAN)(tag == 0);
    f.Deferred = TRUE;
    f.Owed = TRUE;
    f.Blockers = u->OpticalBlockers;
    f.BlockerCount = u->OpticalBlockerCount;
    f.NewProtectedFault = fault;
    if (!fault) {
        f.Retired = &retired;
    }
    RdcuUasRpDecide(&f, &d);
    if (d.Rearm) {
        uasOpticalClearDeferred(u);
    }
    return d.Rearm;
}

/* Context: deferred or work. Lock: instance lock held. */
static BOOLEAN uasRetireMarker(RDCUCL_INST *u, ULONG lun)
{
    ULONG generation = u->OpticalMarker[lun].Generation;

    u->OpticalMarker[lun].Generation = 0;
    return uasOpticalRearm(u, u->Lun[lun], 0, generation, FALSE);
}

/* Context: deferred or work. Lock: instance lock held. */
static void uasForgetLimit(RDCUCL_INST *u)
{
    u->OpticalSingle = FALSE;
    u->OpticalSerialGood = 0;
}

/* Context: deferred or work. Lock: instance lock held. */
static void uasClearMarkers(RDCUCL_INST *u)
{
    ULONG i;

    uasForgetLimit(u);
    for (i = 0; i < u->LunCount; ++i) {
        (void)uasRetireMarker(u, i);
        u->OpticalProfile[i] = 0;
        u->OpticalNoConvert[i] = 0;
        u->MediaGeneration[i]++;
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

/* Lock held. Retire a kept tag after its last lower transfer returns.
   An unanswered task can still hold the tag on a working device. */
static RDCUUAS_REQ *uasKeptTake(RDCUCL_INST *u, UAS_SLOT *slot)
{
    RDCUUAS_REQ *req;
    ULONG i;

    if (slot == NULL || !slot->Kept || slot->PermanentKept ||
        slot->State != UAS_SLOT_FREE) {
        return NULL;
    }
    for (i = 0; i < UAS_XFERS; i++) {
        if (slot->Xfer[i].AwaitingHandback) {
            return NULL;
        }
    }
    for (i = 0; i < UAS_XFERS; i++) {
        slot->Xfer[i].Kept = FALSE;
    }
    slot->Kept = FALSE;
    if (!slot->Quarantine || u->Gone || u->Dead || u->Stopping) {
        u->Quarantined &= ~uasTagBit(slot->Tag);
        (void)UasTagFree(&u->Tags, slot->Tag);
    }
    req = slot->KeptRequest;
    slot->KeptRequest = NULL;
    if (req != NULL) {
        req->SrbStatus = (u->Gone || u->Dead || u->Stopping) ? RDCUUAS_SRB_NO_DEVICE :
            slot->FinalSrbStatus != 0 ? slot->FinalSrbStatus : RDCUUAS_SRB_ERROR;
        if ((req->Flags & (RDCUUAS_RF_TIMED | RDCUUAS_RF_PROBE)) != 0) {
            req->Proof.Flags |= RDCUST_HANDBACK;
        }
    }
    return req;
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
            (void)uasKeptTake(u, slot);
            uasReleaseRoles(u);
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
        (slot->State == UAS_SLOT_FINAL && !slot->Failed && !slot->Aborted &&
         (u->Streamed || u->ReserveTag == 0 || !slot->NeedsData ||
          slot->DataPosted || !slot->FinalStatus || slot->ScsiStatus != UAS_SCSI_GOOD))) {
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
                 (u->PrivateOptical.Caller == slot->Request &&
                  slot->DataLength == RDCU_OM_FORMAT_BYTES) ?
                     u->PrivateOptical.Format : slot->Request->Buffer,
                 slot->DataLength, slot->DataIn);
    if (u->Streamed) {
        x->X.StreamId = slot->Tag;
    }
    slot->DataPosted = TRUE;
    uasActSubmit(a, x);
}

/* The busy transfer and its cancel reference own the direction until
   handback. Context: deferred or work. Lock: instance lock held. */
static void uasReadyData(RDCUCL_INST *u, BOOLEAN in, UAS_ACT *a)
{
    UAS_SLOT *slot, *first = NULL;
    UAS_XFER *x;
    ULONG tag;

    if (u->Streamed || u->ReserveTag == 0 || u->Gone) {
        return;
    }
    for (tag = 1; tag <= u->Tags.Count; ++tag) {
        slot = &u->Slots[tag];
        if (slot->DataIn != in) {
            continue;
        }
        x = &slot->Xfer[UAS_XFER_DATA];
        if (x->Busy || x->CancelRefs != 0 || x->Kept) {
            return;
        }
        if (slot->State != UAS_SLOT_FREE && !slot->Aborted && !slot->Failed &&
            slot->ReadyOrder != 0 && !slot->DataPosted &&
            (slot->State == UAS_SLOT_ACTIVE ||
             (slot->FinalStatus && slot->ScsiStatus == UAS_SCSI_GOOD)) &&
            (first == NULL || (LONG)(slot->ReadyOrder - first->ReadyOrder) < 0)) {
            first = slot;
        }
    }
    if (first != NULL) {
        uasPostData(u, first, a);
    }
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
    if (!slot->Failed && uasProtected(slot) &&
        uasOpticalRearm(slot->Xfer[UAS_XFER_COMMAND].Inst, slot->Lun, slot->Tag,
                        slot->Generation, TRUE)) {
        slot->OpticalHandled = FALSE;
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
    u->OpticalSharedFault = TRUE;
    uasOpticalClearDeferred(u);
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
    if (x->Slot != NULL && x->Kind == UAS_XFER_COMMAND && !x->Slot->Tmf) {
        x->Slot->CommandRefused = TRUE;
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
    BOOLEAN skip;
    ULONG i;

    for (i = 0; i < a->SubmitCount; i++) {
#ifdef RDCU_IOS_PERF
        static const UCHAR perfKinds[] = {
            RDCU_IP_URB_COMMAND, RDCU_IP_URB_STATUS, RDCU_IP_URB_DATA
        };
        RDCU_IOT_ROUTE *trace = NULL;
        int measure = RdcuIoPerfActive();
#endif

        x = a->Submit[i];
        tok = RdcuClLock(u->Host);
        /* A refused status or data post faults the slot. Leave the
           remaining posts local so that a scoped write cannot start. */
        skip = (BOOLEAN)(x->Slot != NULL && x->Slot->Failed &&
            x->Slot->NeedsData && !x->Slot->DataIn &&
            x->Slot->Request != NULL &&
            (x->Slot->Request->Flags & RDCUUAS_RF_TIMED) != 0);
#ifdef RDCU_IOS_PERF
        if (measure && x->Slot != NULL && x->Slot->Request != NULL && !x->Slot->Tmf) {
            trace = &x->Slot->Request->PerfRoute;
        }
#endif
        RdcuClUnlock(u->Host, tok);
#ifdef RDCU_IOS_PERF
        if (measure) {
            RDCU_IOTICK *statusIrp = NULL;

            if (x->Kind == UAS_XFER_STATUS) {
                x->PerfStatusIrp = 0;
                statusIrp = &x->PerfStatusIrp;
            }
            st = skip ? RDCUCL_E_REFUSED :
                RdcuIoPerfUasSubmit(&x->X, trace, perfKinds[x->Kind], statusIrp);
        } else
#endif
        st = skip ? RDCUCL_E_REFUSED : RdcuClXferSubmit(&x->X);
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
            if (x->Kind == UAS_XFER_DATA) {
                uasReadyData(u, x->Slot->DataIn, &after);
            }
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
    if (a->FinishCount != 0 || a->Pump) {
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

/* Lock held. At zero, let the waiting unit close. */
static void uasRequestRetire(RDCUCL_INST *u, ULONG lun)
{
    ULONG i;

    i = uasLunIndex(u, lun);
    if (i < RDCUUAS_MAX_LUNS) {
        if (u->LunRequests[i] != 0) {
            u->LunRequests[i]--;
        }
        if (u->LunRequests[i] == 0) {
            RdcuClEventSet(u->Host, &u->LunIdle[i]);
        }
    }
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
        RDCUCL_TOKEN tok = RdcuClLock(u->Host);

        uasRequestRetire(u, lun);
        RdcuClUnlock(u->Host, tok);
    }
}

/* Deferred or work, no lock held. Queued data requests had no slot.
   Held recovery controls carry no data attempt and are not counted. */
static void uasFailRequest(RDCUCL_INST *u, RDCUUAS_REQ *req, ULONG srbStatus)
{
    req->SrbStatus = srbStatus;
    req->ScsiStatus = 0;
    req->SenseLength = 0;
    req->Transferred = 0;
    if ((req->Flags & RDCUUAS_RF_TIMED) != 0 &&
        req->Core[3] == (PVOID)&uasCounted) {
        req->Proof.Flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK;
    }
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
    f->TimingId = 0;
    f->AgeMs = 0;
    f->IopDeadlineMs = 0;
    f->ActiveUntilMs = 0;
    f->Generation = 0;
    f->ProofFlags = 0;
    if (req != NULL && (req->Flags & RDCUUAS_RF_TIMED) != 0) {
        f->TimingId = req->Timing.Id;
        f->AgeMs = RdcuClClockMs() - req->Timing.AcceptedMs;
        f->IopDeadlineMs = req->Timing.DeadlineMs;
        f->ActiveUntilMs = slot != NULL ? slot->ActiveUntil : 0;
        f->Generation = req->Proof.Generation;
        f->ProofFlags = req->Proof.Flags;
    }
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

/* Deferred or work, engine lock held. Zero is reserved for a LUN
   with no unconfirmed readiness. */
static void uasMarkWake(RDCUCL_INST *u, ULONG i)
{
    if (++u->WakeSerial == 0) {
        u->WakeSerial++;
    }
    u->WakeGeneration[i] = u->WakeSerial;
}

/* Context: deferred or work. Lock: instance lock held. */
static void uasPrivateArm(RDCUCL_INST *u, ULONG now)
{
    UAS_PRIVATE_OPTICAL *p = &u->PrivateOptical;
    LONG left = RDCUST_LEFT(now, p->Until);

    p->Next = now + UAS_TICK_MS;
    RdcuClTimerAt(u->Host, left <= 0 ? 1 :
                  ((ULONG)left < UAS_TICK_MS ? (ULONG)left : UAS_TICK_MS));
}

/* Once a poll has left the queue its completion owns the caller.
   Context: deferred or work. Lock: instance lock held. */
static RDCUUAS_REQ *uasPrivateInterrupt(RDCUCL_INST *u, ULONG status)
{
    UAS_PRIVATE_OPTICAL *p = &u->PrivateOptical;
    RDCUUAS_REQ *caller = p->Caller;

    if (caller == NULL) {
        return NULL;
    }
    p->StopStatus = status;
    if ((!p->Acked && !p->Fallback) ||
        (p->Fallback && !uasQueueTake(&u->QHead, &u->QTail, caller)) ||
        (p->PollOwned && !uasQueueTake(&u->QHead, &u->QTail, &p->Poll))) {
        return NULL;
    }
    p->Caller = NULL;
    p->PollOwned = FALSE;
    return caller;
}

/* Context: deferred or work. Lock: instance lock held. */
static BOOLEAN uasPrivateCutoff(RDCUCL_INST *u)
{
    ULONG t;

    for (t = 1; t <= u->Tags.Count; ++t) {
        UAS_SLOT *slot = &u->Slots[t];

        if (slot->PrivatePoll && slot->Request != NULL && !slot->Finishing && !slot->Aborted) {
            slot->TimedOut = TRUE;
            return TRUE;
        }
    }
    return FALSE;
}

/* Context: deferred or work. Lock: none held on entry. */
static void uasPrivatePollDone(RDCUUAS_REQ *req)
{
    RDCUCL_INST *u = (RDCUCL_INST *)req->Context;
    RDCUCL_TOKEN tok = RdcuClLock(u->Host);
    UAS_PRIVATE_OPTICAL *p = &u->PrivateOptical;
    RDCUUAS_REQ *caller = p->Caller;
    const RDCU_OM_PROBE_FORM *form = &p->Form->Forms[p->Step];
    const UCHAR *deferred = NULL;
    ULONG senseBytes = 0;
    ULONG status = p->StopStatus;
    ULONG scsi = req->ScsiStatus;
    ULONG lun = uasLunIndex(u, req->Lun);
    ULONG now = RdcuClClockMs();
    BOOLEAN wake = FALSE;

    p->PollOwned = FALSE;
    if (status == 0 && RDCUST_LEFT(now, p->Until) <= 0) {
        status = RDCUUAS_SRB_TIMEOUT;
    }
    if (status == 0) {
        if (RdcuOmDeferredSense(req->Sense, req->SenseLength)) {
            deferred = req->Sense;
            senseBytes = req->SenseLength;
        } else if (p->Form->Probes[p->Step] == RdcuOmProbeSense &&
                   RdcuOmDeferredSense(p->Data, req->Transferred)) {
            deferred = p->Data;
            senseBytes = req->Transferred;
        }
        if (deferred != NULL) {
            status = RDCUUAS_SRB_ERROR;
            scsi = UAS_SCSI_CHECK_CONDITION;
        } else if (req->SrbStatus == RDCUUAS_SRB_SUCCESS &&
                   RdcuOmProbeMatches(form, p->Data, req->Transferred)) {
            if (++p->Step == p->Form->ProbeCount) {
                status = RDCUUAS_SRB_SUCCESS;
                if (lun < u->LunCount) {
                    wake = (BOOLEAN)(uasRetireMarker(u, lun) && uasWantRecovery(u));
                }
            }
        } else if (req->SrbStatus == RDCUUAS_SRB_TIMEOUT ||
                   req->SrbStatus == RDCUUAS_SRB_SUCCESS ||
                   RdcuOmInProgress(req->Sense, req->SenseLength, p->Operation) ||
                   (p->Form->Probes[p->Step] == RdcuOmProbeSense &&
                    RdcuOmInProgress(p->Data, req->Transferred, p->Operation))) {
            p->Step = 0;
        } else {
            status = req->SrbStatus;
            deferred = req->Sense;
            senseBytes = req->SenseLength;
        }
    }
    if (status == 0) {
        uasPrivateArm(u, now);
        RdcuClUnlock(u->Host, tok);
        return;
    }
    p->Caller = NULL;
    caller->SenseLength = 0;
    caller->SrbStatus = status & ~RDCUUAS_SRB_AUTOSENSE_VALID;
    caller->ScsiStatus = scsi;
    if (senseBytes != 0 && caller->Sense != NULL &&
        (caller->Flags & RDCUUAS_RF_NO_SENSE) == 0) {
        if (senseBytes > caller->SenseRoom) {
            senseBytes = caller->SenseRoom;
        }
        UasCopy(caller->Sense, deferred, senseBytes);
        caller->SenseLength = senseBytes;
        if (senseBytes != 0) {
            caller->SrbStatus |= RDCUUAS_SRB_AUTOSENSE_VALID;
        }
    }
    RdcuClUnlock(u->Host, tok);
    if (wake) {
        RdcuClWakeWork(u->Host);
    }
    uasCompleteRequest(u, caller);
}

/* Called with the timer lock hold. Enqueue a due probe behind already
   accepted siblings, while the pump preserves order on its optical LUN.
   Context: deferred. Lock: instance lock held. */
static BOOLEAN uasPrivateQueuePoll(RDCUCL_INST *u, ULONG now)
{
    UAS_PRIVATE_OPTICAL *p = &u->PrivateOptical;
    RDCUUAS_REQ *req = &p->Poll;
    const RDCU_OM_PROBE_FORM *form;

    if (p->Caller == NULL || !p->Acked || p->PollOwned || p->StopStatus != 0 ||
        u->Holding || u->InReset || !uasAdmit(u) || RDCUST_LEFT(now, p->Next) > 0) {
        return FALSE;
    }
    form = &p->Form->Forms[p->Step];
    UasZero(req, sizeof(*req));
    req->Lun = p->Caller->Lun;
    req->CdbLength = form->CdbLength;
    UasCopy(req->Cdb, form->Cdb, req->CdbLength);
    req->Length = form->Bytes;
    req->Buffer = p->Data;
    req->Direction = form->Bytes != 0 ? UAS_DIR_IN : UAS_DIR_NONE;
    req->TimeoutS = 1;
    req->Sense = p->Sense;
    req->SenseRoom = sizeof(p->Sense);
    req->Complete = uasPrivatePollDone;
    req->Context = u;
    p->PollOwned = TRUE;
    uasQueuePut(&u->QHead, &u->QTail, req);
    return TRUE;
}

/* Reinsert before newer requests on the same LUN and behind preceding
   requests on other LUNs. Context: deferred or work. Lock: instance lock held. */
static void uasReserveRequeue(RDCUCL_INST *u, RDCUUAS_REQ *req)
{
    RDCUUAS_REQ *prev = NULL, *next;

    for (next = u->QHead; next != NULL && next->Lun != req->Lun;
         next = (RDCUUAS_REQ *)next->Core[0]) {
        prev = next;
    }
    if (next == NULL) {
        uasQueuePut(&u->QHead, &u->QTail, req);
    } else {
        req->Core[0] = next;
        if (prev == NULL) {
            u->QHead = req;
        } else {
            prev->Core[0] = req;
        }
    }
}

/* Complete the private acknowledgement only at transport handback.
   Context: deferred or work. Lock: instance lock held. */
static BOOLEAN uasPrivateAck(RDCUCL_INST *u, UAS_SLOT *slot, ULONG lun, ULONG status)
{
    UAS_PRIVATE_OPTICAL *p = &u->PrivateOptical;
    RDCUUAS_REQ *req = slot->Request;
    ULONG now = RdcuClClockMs();

    if (p->Caller != req || p->Acked) {
        return FALSE;
    }
    if (!p->Fallback && p->StopStatus == 0 && !u->Gone && !u->Stopping &&
        !u->Holding && !u->InReset && lun < u->LunCount) {
        if (status == RDCUUAS_SRB_SUCCESS && slot->FinalStatus) {
            p->Acked = TRUE;
            uasPrivateArm(u, now);
            return TRUE;
        }
        if (slot->FinalStatus && slot->ScsiStatus == UAS_SCSI_CHECK_CONDITION &&
            RdcuOmImmediateRefused(req->Cdb, req->CdbLength, req->Sense, req->SenseLength) &&
            (!slot->Progress || p->Operation == RdcuOmFormat)) {
            u->OpticalNoConvert[lun] |= 1UL << p->Operation;
            if (RDCUST_LEFT(now, p->Until) > 0 &&
                slot->MediaGeneration == u->MediaGeneration[lun] &&
                RdcuOmLookup(p->Form, 1, u->Inquiry[lun] + 8, u->OpticalProfile[lun],
                             TRUE, req->Cdb, req->CdbLength, req->Buffer, req->Length) == p->Form) {
                p->Fallback = TRUE;
                uasReserveRequeue(u, req);
                RdcuClTimerAt(u->Host, p->Until - now);
                return TRUE;
            }
        }
    }
    if (p->StopStatus != 0 && status == RDCUUAS_SRB_SUCCESS) {
        req->SrbStatus = p->StopStatus;
    }
    p->Caller = NULL;
    return FALSE;
}

/* Use a benign sibling command that succeeded in serialized service,
   two clean refusals of that same queued request, and independent
   target-specific evidence. Context: deferred or work. Lock: held. */
static void uasVerifySharedLimit(RDCUCL_INST *u, const RDCUUAS_REQ *req)
{
    ULONG sibling = uasLunIndex(u, req->Lun);
    ULONG writer;

    if (sibling >= u->LunCount || u->WriterTag == 0 || u->WriterTag > u->Tags.Count) {
        return;
    }
    writer = uasLunIndex(u, u->Slots[u->WriterTag].Lun);
    if (writer < u->LunCount &&
        req->CdbLength == 6 && req->Cdb[0] == 0 && req->Length == 0 &&
        req->ReserveDelayMs != 0 && req->ReserveGeneration == u->WriterSerial &&
        (u->OpticalSerialGood & (1UL << sibling)) != 0 &&
        RdcuOmSharedLimit(u->Inquiry[writer] + 8, u->OpticalProfile[writer])) {
        u->OpticalSingle = TRUE;
    }
}

/* Context: deferred or work. Lock: instance lock held. */
static void uasScheduleReserveRetry(RDCUCL_INST *u, RDCUUAS_REQ *req)
{
    ULONG now = RdcuClClockMs();
    ULONG delay = req->ReserveDelayMs != 0 ? req->ReserveDelayMs * 2 :
                                          UAS_RESERVE_FIRST_RETRY_MS;
    LONG left = RDCUST_LEFT(now, req->ReserveAcceptedMs + UAS_RESERVE_RETRY_CAP_MS);

    if (delay > UAS_RESERVE_MAX_RETRY_MS) {
        delay = UAS_RESERVE_MAX_RETRY_MS;
    }
    req->ReserveDelayMs = delay;
    req->ReserveGeneration = u->WriterSerial;
    if ((req->Flags & RDCUUAS_RF_PAGING) == 0 && left < (LONG)delay) {
        delay = left > 0 ? (ULONG)left : 1;
    }
    req->ReserveRetryMs = now + delay;
    req->SrbStatus = RDCUUAS_SRB_PENDING;
    uasReserveRequeue(u, req);
    RdcuClTimerAt(u->Host, delay);
}

/* Context: deferred or work. Lock: instance lock held. */
static BOOLEAN uasOpticalFenced(RDCUCL_INST *u, ULONG lun);

/* Context: deferred or work. Lock: instance lock held. */
static BOOLEAN uasRetryApplies(RDCUCL_INST *u, const RDCUUAS_REQ *req)
{
    ULONG lun = uasLunIndex(u, req->Lun);

    return (BOOLEAN)(req->ReserveDelayMs != 0 && uasLendReserve(u) &&
        !UasTagBusy(&u->Tags, u->ReserveTag) && req->ReserveGeneration == u->WriterSerial && !u->Holding &&
        !u->Recovering && !u->InReset && !u->StreamOwed && !uasOpticalFenced(u, req->Lun) &&
        (lun >= u->LunCount || !u->LunHeld[lun]));
}

/* Context: deferred or work. Lock: instance lock held. */
static BOOLEAN uasRetryExpired(RDCUCL_INST *u, const RDCUUAS_REQ *req, ULONG now)
{
    return (BOOLEAN)(uasRetryApplies(u, req) &&
        (req->Flags & RDCUUAS_RF_PAGING) == 0 &&
        now - req->ReserveAcceptedMs >= UAS_RESERVE_RETRY_CAP_MS);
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
    BOOLEAN recover;
    BOOLEAN retry;
    BOOLEAN privateAck;
    ULONG st;
    BOOLEAN sense;
    BOOLEAN busy;
    ULONG i;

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

    /* A streamed data leg can be posted before its command IU. A
       zero-byte cancel of that leg cannot make a refused IU's command
       uncertain once the slot has handed its transfers back. */
    if (slot->CommandRefused && !slot->Kept && !slot->Progress && req->Transferred == 0) {
        req->Proof.Flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK;
        if (st != RDCUUAS_SRB_NO_DEVICE) {
            req->SrbStatus = st = RDCUUAS_SRB_ERROR;
            req->ScsiStatus = 0;
        }
    } else if ((req->Flags & (RDCUUAS_RF_TIMED | RDCUUAS_RF_PROBE)) != 0) {
        /* uasCheckDone handed off the idle slot, including cancel refs.
           KEPT transfers still own their storage after that handoff. */
        req->Proof.Flags = RDCUST_DISPATCHED;
        if (!slot->Kept) {
            req->Proof.Flags |= RDCUST_HANDBACK;
        }
        if (slot->FinalStatus || slot->TaskEnded) {
            req->Proof.Flags |= RDCUST_TASK_ENDED;
        }
        if (slot->Progress) {
            req->Proof.Flags |= RDCUST_PROGRESS;
        }
        if (slot->UncertainData) {
            req->Proof.Flags |= RDCUST_UNCERTAIN;
        }
        if (!slot->Kept && !slot->Progress && !slot->UncertainData &&
            slot->FinalStatus && (busy || slot->RefusedBeforeData)) {
            req->Proof.Flags |= RDCUST_NEVER_STARTED;
        }
    } else {
        /* An untimed request still says whether its data may have moved:
           the unit core keeps a write dirty on that evidence. */
        if (slot->Progress) {
            req->Proof.Flags |= RDCUST_PROGRESS;
        }
        if (slot->UncertainData) {
            req->Proof.Flags |= RDCUST_UNCERTAIN;
        }
    }

    tok = RdcuClLock(u->Host);
    if (req->Core[1] != NULL) {
        /* An internal command: whether the device itself ended it, the
           recovery phase's question (uasInternalCommandAs's answered). */
        ((UAS_ICMD *)req->Core[1])->Answered =
            (BOOLEAN)(!slot->Kept && slot->FinalSrbStatus == 0);
    }
    if (st == RDCUUAS_SRB_SUCCESS && slot->FinalStatus &&
        req->Core[1] == NULL && req->CdbLength >= 6 && req->Cdb[0] == 0x1BU &&
        (req->Cdb[1] & 1U) == 0 && (req->Cdb[4] & 0xF0U) == 0x30U) {
        /* SBC START STOP UNIT power condition 3h is explicit standby.
           An IMMED acknowledgement alone does not establish standby. */
        i = uasLunIndex(u, req->Lun);
        if (i < RDCUUAS_MAX_LUNS) {
            uasMarkWake(u, i);
        }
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
    if (slot->SilentLoan && !slot->Kept && u->WriterTag != 0) {
        u->SilentLoans++;
    }
    retry = (BOOLEAN)(slot->ReserveLoan && busy && slot->FinalStatus && slot->IuSent &&
        !slot->Aborted && slot->AbortReq == NULL && !slot->Progress && !slot->UncertainData &&
        !slot->Quarantine && uasLendReserve(u) && !u->Gone && !u->Stopping &&
        (req->Flags & (RDCUUAS_RF_TIMED | RDCUUAS_RF_PROBE)) == 0);
    if (retry) {
        uasVerifySharedLimit(u, req);
        uasScheduleReserveRetry(u, req);
    }
    recover = FALSE;
    i = uasLunIndex(u, slot->Lun);
#ifdef RDCU_IOS_PERF
    if (RdcuIoPerfActive()) {
        if (i < u->LunCount) {
            u->PerfLastStatus[i] = req->PerfRoute.FinalStatus;
        }
        RdcuIoPerfNext(req->PerfRoute.PreviousStatus, req->PerfRoute.First);
    }
#endif
    if (i < u->LunCount && !u->OpticalSingle && u->Active == 0 &&
        u->WriterTag == 0 && slot->FinalStatus && st == RDCUUAS_SRB_SUCCESS &&
        req->CdbLength == 6 && req->Cdb[0] == 0 && req->Length == 0) {
        u->OpticalSerialGood |= 1UL << i;
    }
    if (i < u->LunCount && !u->Gone && !u->Stopping && !u->Holding && !u->InReset) {
        if (slot->MarkerCeiling != 0 && st == RDCUUAS_SRB_SUCCESS && slot->FinalStatus) {
            if (uasRetireMarker(u, i)) {
                recover = TRUE;
            }
            if (++u->OpticalSerial == 0) {
                u->OpticalSerial++;
            }
            u->OpticalMarker[i].Generation = u->OpticalSerial;
            u->OpticalMarker[i].Until = slot->FinalMs + 1000UL * slot->MarkerCeiling;
        } else if (slot->MarkerGeneration == u->OpticalMarker[i].Generation && slot->FinalStatus &&
                   ((st == RDCUUAS_SRB_SUCCESS && req->CdbLength == 6 && req->Cdb[0] == 0) ||
                    (sense && UasSenseClass(req->Sense, req->SenseLength) == UAS_SENSE_UA_MEDIUM))) {
            recover = uasRetireMarker(u, i);
        }
    }
    if (i < u->LunCount && slot->FinalStatus && req->CdbLength == 10 &&
        req->Cdb[0] == 0x46 && st == RDCUUAS_SRB_SUCCESS && req->Transferred >= 8 &&
        slot->MediaGeneration == u->MediaGeneration[i] &&
        (req->Flags & RDCUUAS_RF_NT_OPTICAL) != 0) {
        const UCHAR *data = (const UCHAR *)req->Buffer;

        if (data[0] != 0 || data[1] != 0 || data[2] != 0 || data[3] >= 4) {
            u->OpticalProfile[i] = (USHORT)((data[6] << 8) | data[7]);
        }
    }
    privateAck = uasPrivateAck(u, slot, i, st);
    if (uasProtected(slot) && uasOpticalRearm(u, slot->Lun, slot->Tag, slot->Generation, FALSE)) {
        recover = TRUE;
    }
    recover = (BOOLEAN)(recover && uasWantRecovery(u));
    if (u->WriterTag == slot->Tag) {
        u->WriterTag = 0;
    }
    uasReleaseRoles(u);
    slot->State = UAS_SLOT_FREE;
    slot->Request = NULL;
    if (slot->Kept && !slot->PermanentKept) {
        if (req->Core[3] == (PVOID)&uasCounted) {
            uasRequestRetire(u, req->Lun);
            req->Core[3] = NULL;
        }
        slot->KeptRequest = req;
        req = uasKeptTake(u, slot);
    }
    RdcuClUnlock(u->Host, tok);

    if (recover) {
        RdcuClWakeWork(u->Host);
    }
    if (req != NULL && !retry && !privateAck) {
        uasCompleteRequest(u, req);
    }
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
    slot->ActiveUntil = 0;
    slot->RefusedBeforeData = FALSE;
    slot->CommandRefused = FALSE;
    slot->TaskEnded = FALSE;
    slot->FinalStatus = FALSE;
    slot->Progress = FALSE;
    slot->UncertainData = FALSE;
    slot->LadderChecked = FALSE;
    slot->LadderDenied = FALSE;
    slot->CutoffSent = FALSE;
    slot->OpticalProtected = FALSE;
    slot->OpticalHandled = FALSE;
    slot->IuSent = FALSE;
    slot->ReadyOrder = 0;
    slot->MarkerGeneration = 0;
    slot->MarkerCeiling = 0;
    slot->MediaGeneration = 0;
    slot->PrivatePoll = FALSE;
    slot->ReserveLoan = FALSE;
    slot->SilentLoan = FALSE;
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

/* Deferred or work, under the caller's lock. Preserve the seconds cap
   and reserve time for recovery even when dispatch had to wait. */
static ULONG uasScopedActive(const RDCUUAS_REQ *req, ULONG now)
{
    LONG left = RDCUST_LEFT(now, req->Timing.DeadlineMs);
    ULONG reserve = RDCUST_RESERVE(&req->Timing);
    ULONG cap = req->Timing.ActiveMs;
    ULONG seconds = req->TimeoutS != 0 ? req->TimeoutS : UAS_DEFAULT_TIMEOUT;

    if (left < (LONG)(reserve + RDCUST_MIN_ACTIVE_MS)) {
        return 0;
    }
    if (seconds <= 0x7FFFFFFFUL / 1000UL && seconds * 1000UL < cap) {
        cap = seconds * 1000UL;
    }
    if (cap > (ULONG)left - reserve) {
        cap = (ULONG)left - reserve;
    }
    return cap >= RDCUST_MIN_ACTIVE_MS ? cap : 0;
}

/* Deferred or work, lock held. A request granted immediately consumes
   no queue credit. Once it waited, equality favors expiry over a tag. */
static BOOLEAN uasQueueExpired(const RDCUUAS_REQ *req, ULONG now)
{
    ULONG waited = now - req->Proof.QueuedMs;

    return (BOOLEAN)(uasScopedActive(req, now) == 0 ||
                     (waited != 0 && waited >= req->Timing.AdmissionMs));
}

/* Lock held. Only matching probes and the engine's port-restore
   commands can cross the device gate. */
static BOOLEAN uasProbeAdmitted(const RDCUCL_INST *u, const RDCUUAS_REQ *req)
{
    if ((req->Flags & RDCUUAS_RF_PROBE) != 0) {
        ULONG op = req->Cdb[0];

        return (BOOLEAN)(req->Direction != UAS_DIR_OUT &&
                         (op == 0 || op == 0x03 || op == 0x25 ||
                          (op == 0x9E && req->CdbLength == 16 && req->Cdb[1] == 0x10)) &&
                         u->ProbeProved && u->ProbeGeneration != 0 &&
                         u->ProbeRestoreGen == u->RestoreGen &&
                         req->Timing.ProbeGeneration == u->ProbeGeneration);
    }
    return (BOOLEAN)(u->ProbeGeneration == 0 ||
                     (u->RecoveryCommands && req->Core[1] != NULL &&
                      ((const UAS_ICMD *)req->Core[1])->Recovery));
}

/* Lock held. Queued probes cannot run after their round has ended. */
static BOOLEAN uasRequestQueueExpired(const RDCUUAS_REQ *req, ULONG now)
{
    if ((req->Flags & RDCUUAS_RF_PROBE) != 0) {
        return (BOOLEAN)(RDCUST_LEFT(now, req->Timing.DeadlineMs) <= 0);
    }
    return (BOOLEAN)((req->Flags & RDCUUAS_RF_TIMED) != 0 && uasQueueExpired(req, now));
}

/* Context: deferred or work. Lock: instance lock held. */
static void uasOpticalPolicy(RDCUCL_INST *u, ULONG i, const RDCUUAS_REQ *req,
                             RDCU_OM_POLICY *policy)
{
    UCHAR pdt = 0;
    UCHAR format[RDCU_OM_FORMAT_BYTES];
    ULONG bytes;

    if ((req->Flags & (RDCUUAS_RF_NT_OPTICAL | RDCUUAS_RF_TIMED)) ==
        RDCUUAS_RF_NT_OPTICAL && i < u->LunCount) {
        pdt = (UCHAR)(u->Inquiry[i][0] & 0x1F);
    }
    RdcuOmClassify(pdt, req->Cdb, req->CdbLength, req->Length, 0, NULL, 0, policy);
    if (policy->Operation == RdcuOmFormat && req->Direction == UAS_DIR_OUT &&
        req->Buffer != NULL) {
        bytes = req->Length < sizeof(format) ? req->Length : sizeof(format);
        UasCopy(format, req->Buffer, bytes);
        RdcuOmClassify(pdt, req->Cdb, req->CdbLength, req->Length, 0, format, bytes, policy);
    }
}

/* Context: deferred or work. Lock: instance lock held. */
static BOOLEAN uasOpticalMaintenance(RDCUCL_INST *u, const RDCUUAS_REQ *req)
{
    RDCU_OM_POLICY policy;

    if ((req->Flags & (RDCUUAS_RF_NT_OPTICAL | RDCUUAS_RF_TIMED)) != RDCUUAS_RF_NT_OPTICAL) {
        return FALSE;
    }
    uasOpticalPolicy(u, uasLunIndex(u, req->Lun), req, &policy);
    return (BOOLEAN)(policy.Long || policy.Immed == RdcuOmImmediate);
}

/* Context: deferred or work. Lock: instance lock held. */
static BOOLEAN uasMmcBlank(RDCUCL_INST *u, ULONG i, const RDCUUAS_REQ *req)
{
    RDCU_OM_POLICY policy;

    uasOpticalPolicy(u, i, req, &policy);
    return (BOOLEAN)(policy.Operation == RdcuOmBlank);
}

/* Context: deferred or work. Lock: instance lock held. */
static BOOLEAN uasWriterHasSibling(RDCUCL_INST *u, ULONG lun)
{
    ULONG i;

    for (i = 0; i < u->LunCount; ++i) {
        if (u->Lun[i] != lun && u->LunOpen[i]) {
            return TRUE;
        }
    }
    return FALSE;
}

/* A streamless command entry stays free for TMFs. Context: deferred
   or work. Lock: instance lock held. */
static BOOLEAN uasWriterCommandReturned(RDCUCL_INST *u)
{
    UAS_XFER *x = &u->Slots[u->WriterTag].Xfer[UAS_XFER_COMMAND];

    return (BOOLEAN)(!x->Busy && x->CancelRefs == 0 && !x->Kept);
}

/* Context: deferred or work. Lock: instance lock held. */
static BOOLEAN uasCanPinRoles(RDCUCL_INST *u)
{
    if (!u->Streamed) {
        return (BOOLEAN)(u->Tags.Map == 0);
    }
    return (BOOLEAN)(u->Tags.Count - UasTagsInUse(&u->Tags) >= 3);
}

/* Context: deferred or work. Lock: instance lock held. */
static void uasPinRoles(RDCUCL_INST *u, UAS_SLOT *writer)
{
    u->WriterTag = writer->Tag;
    u->WriterSerial++;
    u->SilentLoans = 0;
    if (u->Streamed) {
        u->ManagementTag = uasFreeTag(u, ~0UL);
        u->ReserveTag = uasFreeTag(u, ~uasTagBit(u->ManagementTag));
    } else {
        u->Tags.Count = UAS_SIBLING_TAG;
        u->ManagementTag = writer->Tag == 1 ? 2 : 1;
        u->ReserveTag = UAS_SIBLING_TAG;
    }
}

/* Context: deferred or work. Lock: instance lock held. */
static BOOLEAN uasOpticalFenced(RDCUCL_INST *u, ULONG lun)
{
    ULONG t;

    if (!u->OpticalDeferred) {
        return FALSE;
    }
    for (t = 1; t <= u->Tags.Count; ++t) {
        if (u->Slots[t].State != UAS_SLOT_FREE && u->Slots[t].Lun == lun &&
            (u->Slots[t].OpticalHandled || u->Slots[t].Failed)) {
            return TRUE;
        }
    }
    return FALSE;
}

/* Context: deferred or work. Lock: instance lock held. */
static void uasTryPrivateOptical(RDCUCL_INST *u, UAS_SLOT *slot, ULONG lun,
                                 const RDCU_OM_POLICY *optical, ULONG now)
{
    UAS_PRIVATE_OPTICAL *p = &u->PrivateOptical;
    RDCUUAS_REQ *req = slot->Request;
    const RDCU_OM_QUALIFICATION *form;
    UCHAR cdb[RDCUUAS_CDB_MAX];
    UCHAR format[RDCU_OM_FORMAT_BYTES];
    ULONG i, seconds;

    if (p->Caller == req && p->Fallback) {
        slot->ActiveUntil = p->Until;
        return;
    }
    if (p->Caller != NULL || u->Kept ||
        (!u->OpticalSingle && (!u->Streamed || u->Granted != 2)) ||
        lun >= u->LunCount || !optical->Long || optical->Immed != RdcuOmSynchronous ||
        (u->OpticalNoConvert[lun] & (1UL << optical->Operation)) != 0 ||
        (req->Length != 0 &&
         (optical->Operation != RdcuOmFormat || req->Length != sizeof(format)))) {
        return;
    }
    if (req->Length != 0) {
        UasCopy(format, req->Buffer, sizeof(format));
    }
    form = RdcuOmQualify(u->Inquiry[lun] + 8, u->OpticalProfile[lun], TRUE,
                        req->Cdb, req->CdbLength, format, req->Length);
    if (form == NULL || form->Forms == NULL || form->ProbeCount == 0) {
        return;
    }
    for (i = 0; i < form->ProbeCount; ++i) {
        if (form->Forms[i].CdbLength == 0 || form->Forms[i].CdbLength > RDCU_OM_CDB_BYTES ||
            form->Forms[i].Bytes > RDCU_OM_PROBE_BYTES ||
            (form->Probes[i] != RdcuOmProbeTur && form->Probes[i] != RdcuOmProbeSense &&
             (form->Forms[i].Bytes == 0 || form->Forms[i].Mask == 0 ||
              form->Forms[i].Offset >= form->Forms[i].Bytes))) {
            return;
        }
    }
    UasCopy(cdb, req->Cdb, req->CdbLength);
    if (!RdcuOmSetImmediate(cdb, req->CdbLength, format, req->Length)) {
        return;
    }
    (void)UasIuBuildCommand(slot->Iu, sizeof(slot->Iu), slot->Tag, slot->Lun,
                           req->Attribute, cdb, req->CdbLength);
    UasZero(p, sizeof(*p));
    if (req->Length != 0) {
        UasCopy(p->Format, format, sizeof(format));
    }
    p->Form = form;
    p->Caller = req;
    p->Operation = optical->Operation;
    seconds = (ULONG)slot->TimeLeft;
    if (seconds > optical->Ceiling) {
        seconds = optical->Ceiling;
    }
    p->Until = now + seconds * UAS_TICK_MS;
    slot->ActiveUntil = p->Until;
    slot->MarkerCeiling = optical->SynchronousCeiling;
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
    ULONG now;
    ULONG cutoff;
    RDCUST_TIMING notice = { 0 };
    RDCU_OM_POLICY optical;
    ULONG blocked;
    ULONG lun;
    ULONG roles;
    BOOLEAN pin;
    BOOLEAN reserve;
    BOOLEAN fallbackRefused;

    for (;;) {
        uasActInit(&a);
        failReq = NULL;
        fail = 0;
        fallbackRefused = FALSE;
        cutoff = 0;
        notice.Cutoff = NULL;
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
        uasReleaseRoles(u);
        if (((u->DepthCapped || u->FixedTag) && u->Active >= u->QueueDepth) ||
            (u->ReserveTag == 0 && u->Active >= (u->OpticalSingle ? 1UL : u->QueueDepth))) {
            RdcuClUnlock(u->Host, tok);
            return;
        }
        now = RdcuClClockMs();
        tag = 0;
        blocked = 0;
        lun = RDCUUAS_MAX_LUNS;
        pin = FALSE;
        reserve = FALSE;
        roles = uasTagBit(u->ReserveTag) | uasTagBit(u->ManagementTag);
        for (req = u->QHead; req != NULL;
             req = (RDCUUAS_REQ *)req->Core[0]) {
            lun = uasLunIndex(u, req->Lun);
            if (u->PrivateOptical.Caller != NULL &&
                u->PrivateOptical.Caller->Lun == req->Lun &&
                req != u->PrivateOptical.Caller && req != &u->PrivateOptical.Poll) {
                continue;
            }
            if (req == u->PrivateOptical.Caller && u->PrivateOptical.Fallback &&
                RDCUST_LEFT(now, u->PrivateOptical.Until) <= 0) {
                continue;
            }
            reserve = (BOOLEAN)(roles != 0 && u->WriterTag != 0 &&
                u->Slots[u->WriterTag].Lun != req->Lun && !u->RecoveryCommands);
            if (uasRequestQueueExpired(req, now)) {
                if (roles != 0) {
                    blocked |= 1UL << lun;
                }
                /* Deferred owns expiry callbacks. Submit calls this pump
                   and cannot complete the request it just accepted. */
                continue;
            }
            if (uasProbeAdmitted(u, req) &&
                (!u->Holding || req->Core[1] != NULL) &&
                (!u->RecoveryCommands ||
                 (req->Core[1] != NULL &&
                  ((UAS_ICMD *)req->Core[1])->Recovery)) &&
                (req->Core[1] != NULL ||
                 !u->LunHeld[uasLunIndex(u, req->Lun)] ||
                 (req->Flags & RDCUUAS_RF_PAST_HOLD) != 0)) {
                uasOpticalPolicy(u, lun, req, &optical);
                if (req->ReserveDelayMs != 0 && !uasRetryApplies(u, req)) {
                    req->ReserveDelayMs = 0;
                }
                if (uasRetryExpired(u, req, now)) {
                    RdcuClTimerAt(u->Host, 1);
                    blocked |= 1UL << lun;
                    continue;
                }
                if (uasRetryApplies(u, req) && RDCUST_LEFT(now, req->ReserveRetryMs) > 0) {
                    RdcuClTimerAt(u->Host, req->ReserveRetryMs - now);
                    blocked |= 1UL << lun;
                    continue;
                }
                if (roles != 0) {
                    if ((blocked & (1UL << lun)) != 0 || optical.Long ||
                        uasOpticalFenced(u, req->Lun) ||
                        (!u->RecoveryCommands && (!reserve || u->Holding ||
                         (lun < u->LunCount && u->LunHeld[lun])))) {
                        blocked |= 1UL << lun;
                        continue;
                    }
                    if (reserve && uasLendReserve(u) &&
                        (u->Streamed || uasWriterCommandReturned(u)) &&
                        (req->Core[1] == NULL ||
                         RDCUST_LEFT(now, ((UAS_ICMD *)req->Core[1])->Until) > 0)) {
                        tag = uasTakeRole(u, uasTagBit(u->ReserveTag));
                    }
                    if (tag == 0 && !reserve && u->Streamed &&
                        u->Active - (ULONG)(u->Slots[u->ReserveTag].Request != NULL) <
                            u->QueueDepth - 1) {
                        tag = uasTakeRole(u, ~roles);
                    }
                    if (tag == 0) {
                        blocked |= 1UL << lun;
                        continue;
                    }
                } else {
                    pin = (BOOLEAN)(optical.Long && (!u->Streamed || u->Granted >= 3) &&
                        !u->OpticalSingle && uasWriterHasSibling(u, req->Lun) &&
                        !u->FixedTag && !(u->DepthCapped && u->QueueDepth == 1));
                    if (pin && !uasCanPinRoles(u)) {
                        if (tag != 0) {
                            (void)UasTagFree(&u->Tags, tag);
                        }
                        RdcuClUnlock(u->Host, tok);
                        return;
                    }
                }
                if (tag == 0) {
                    tag = u->FixedTag ? uasTakeRole(u, uasTagBit(1)) :
                                        UasTagAlloc(&u->Tags);
                    if (tag == 0) {
                        RdcuClUnlock(u->Host, tok);
                        return;
                    }
                }
                if ((req->Flags & RDCUUAS_RF_TIMED) == 0 ||
                    req->Timing.TryDispatch == NULL ||
                    req->Timing.TryDispatch(req->Timing.Context)) {
                    break;
                }
                /* Deferred owns the refused entry's expiry callback. */
                if (roles != 0) {
                    (void)UasTagFree(&u->Tags, tag);
                    tag = 0;
                }
            }
            if (roles != 0) {
                blocked |= 1UL << lun;
            }
        }
        if (req == NULL || tag == 0) {
            if (tag != 0) {
                (void)UasTagFree(&u->Tags, tag);
            }
            RdcuClUnlock(u->Host, tok);
            return;
        }
        (void)uasQueueTake(&u->QHead, &u->QTail, req);
        slot = &u->Slots[tag];
        if (u->PrivateOptical.Caller == req && u->PrivateOptical.Fallback &&
            req->Length != 0) {
            const UCHAR *original = u->PrivateOptical.Form->Format;

            if (req->Length == sizeof(u->PrivateOptical.Format)) {
                UasCopy(u->PrivateOptical.Format, req->Buffer, req->Length);
            }
            if (lun >= u->LunCount || req->Length != sizeof(u->PrivateOptical.Format) ||
                RdcuOmLookup(u->PrivateOptical.Form, 1, u->Inquiry[lun] + 8,
                             u->OpticalProfile[lun], TRUE, req->Cdb, req->CdbLength,
                             u->PrivateOptical.Format, req->Length) == NULL) {
                fallbackRefused = TRUE;
                u->PrivateOptical.Caller = NULL;
                fail = req->SrbStatus;
            } else {
                UasCopy(u->PrivateOptical.Format, original, req->Length);
            }
        }
        if (!fallbackRefused) {
            fail = uasSlotPrepare(slot, req);
        }
        if (fail != 0) {
            (void)UasTagFree(&u->Tags, tag);
            uasSlotReset(slot);
            failReq = req;
        } else {
            slot->State = UAS_SLOT_ACTIVE;
            slot->StartedAt = u->Seconds;
            slot->AgedMs = now;
            slot->Generation++;
            uasOpticalPolicy(u, lun, req, &optical);
            slot->OpticalProtected = optical.Long;
            if (optical.Immed == RdcuOmImmediate) {
                slot->MarkerCeiling = optical.SynchronousCeiling;
            }
            if (lun < u->LunCount && (req->Flags & RDCUUAS_RF_NT_OPTICAL) != 0 &&
                (req->Flags & RDCUUAS_RF_TIMED) == 0) {
                slot->MarkerGeneration = u->OpticalMarker[lun].Generation;
                slot->MediaGeneration = u->MediaGeneration[lun];
            }
            slot->PrivatePoll = (BOOLEAN)(req == &u->PrivateOptical.Poll);
            if (slot->PrivatePoll) {
                slot->ActiveUntil = now + UAS_TICK_MS;
                if (RDCUST_LEFT(slot->ActiveUntil, u->PrivateOptical.Until) <= 0) {
                    slot->ActiveUntil = u->PrivateOptical.Until;
                }
            } else {
                uasTryPrivateOptical(u, slot, lun, &optical, now);
            }
            slot->ReserveLoan = (BOOLEAN)(reserve && tag == u->ReserveTag);
            if (pin) {
                uasPinRoles(u, slot);
            }
            if ((req->Flags & RDCUUAS_RF_TIMED) != 0) {
                ULONG i = uasLunIndex(u, req->Lun);

                if (i < RDCUUAS_MAX_LUNS && req->Timing.WakeGeneration != 0 &&
                    u->WakeGeneration[i] == req->Timing.WakeGeneration) {
                    u->WakeGeneration[i] = 0;
                }
                slot->ActiveUntil = now + uasScopedActive(req, now);
                req->Proof.DispatchMs = now;
                req->Proof.ActiveMs = slot->ActiveUntil - now;
                req->Proof.AdmissionMs = now - req->Proof.QueuedMs;
                req->Proof.Generation = slot->Generation;
                if (RDCUST_RESERVE(&req->Timing) == RDCUST_COMPLETION_MS &&
                    req->Timing.Cutoff != NULL && req->Timing.Hold != NULL &&
                    req->Timing.Drop != NULL) {
                    cutoff = slot->ActiveUntil;
                    notice = req->Timing;
                    notice.Hold(notice.Context);
                    slot->CutoffSent = TRUE;
                }
            }
            if ((req->Flags & RDCUUAS_RF_PROBE) != 0) {
                slot->ActiveUntil = req->Timing.DeadlineMs;
            }
#ifdef RDCU_IOS_PERF
            if (RdcuIoPerfActive()) {
                if (!req->PerfTrack) {
                    UasZero(&req->PerfRoute, sizeof(req->PerfRoute));
                }
                req->PerfRoute.First = 0;
                req->PerfRoute.FinalStatus = 0;
                req->PerfRoute.PreviousStatus = 0;
                if (lun < u->LunCount) {
                    req->PerfRoute.PreviousStatus = u->PerfLastStatus[lun];
                    u->PerfLastStatus[lun] = 0;
                }
            }
#endif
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
        if (notice.Cutoff != NULL) {
            notice.Cutoff(notice.Context, notice.Id, notice.Attempt, cutoff);
            notice.Drop(notice.Context);
        }
        if (failReq != NULL) {
            if (fallbackRefused) {
                uasCompleteRequest(u, failReq);
            } else {
                uasFailRequest(u, failReq, fail);
            }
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
/* Deferred, engine lock held. A deferred sense code describes an
   earlier command and cannot prove refusal of this one. */
static BOOLEAN uasPreExecutionSense(const UCHAR *sense, ULONG length)
{
    ULONG key;
    ULONG asc;
    ULONG ascq;

    if (length >= 14 && (sense[0] & 0x7FU) == 0x70U && sense[7] >= 6U) {
        key = sense[2] & 0x0FU;
        asc = sense[12];
        ascq = sense[13];
    } else if (length >= 8 && (sense[0] & 0x7FU) == 0x72U) {
        key = sense[1] & 0x0FU;
        asc = sense[2];
        ascq = sense[3];
    } else {
        return FALSE;
    }
    return (BOOLEAN)((key == 6U && asc != 0x28U) ||
                     (key == 2U && asc == 4U && ascq == 1U));
}

/* Deferred, engine lock held. */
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
        u->NexusProgress++;
        u->OpticalSharedFault = FALSE;
        target->FinalStatus = TRUE;
        target->ScsiStatus = iu.Status;
        target->RefusedBeforeData = (BOOLEAN)(iu.Status == UAS_SCSI_CHECK_CONDITION &&
            uasPreExecutionSense(buffer + UAS_IU_SENSE_HEADER, iu.SenseLength));
        target->SenseLength = 0;
        req = target->Request;
#ifdef RDCU_IOS_PERF
        if (RdcuIoPerfActive()) {
            req->PerfRoute.FinalStatus = x->PerfStatusIrp;
        }
#endif
        /* Read from the IU before any cancel or recovery can replace the
           request's outcome (uasStatusIu, 1110-1116). */
        i = uasLunIndex(u, target->Lun);
        refused = uasMmcBlank(u, i, req) ? 0 :
            UasAtaRefusal(req->Cdb, req->CdbLength, iu.Status,
                          buffer + UAS_IU_SENSE_HEADER, iu.SenseLength);
        if (i < u->LunCount && (u->Inquiry[i][0] & 0x1F) == RDCU_OM_PDT &&
            iu.Status == UAS_SCSI_CHECK_CONDITION &&
            UasSenseClass(buffer + UAS_IU_SENSE_HEADER, iu.SenseLength) == UAS_SENSE_UA_MEDIUM) {
            u->OpticalProfile[i] = 0;
            u->OpticalNoConvert[i] = 0;
            u->MediaGeneration[i]++;
            uasForgetLimit(u);
        }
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
        u->NexusProgress++;
        u->OpticalSharedFault = FALSE;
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
        target->Progress = TRUE;
        if (!u->Streamed && u->ReserveTag != 0) {
            if (target->ReadyOrder == 0) {
                if (++u->ReadySerial == 0) {
                    ++u->ReadySerial;
                }
                target->ReadyOrder = u->ReadySerial;
            }
            uasReadyData(u, target->DataIn, a);
        } else {
            uasPostData(u, target, a);
        }
        break;

    default:
        u->Counters[RDCUUAS_CTR_PROTOCOL]++;
        uasSlotFault(target, a);
        break;
    }
}

/* A provisional reference also keeps the engine alive during completion,
   including after detach. Context: deferred, lock not held. */
static void uasHandback(UAS_XFER *x, BOOLEAN gone)
{
    RDCUCL_INST *u = x->Inst;
    RDCUCL_TOKEN tok;
    RDCUUAS_REQ *req;
    BOOLEAN freeIt;
    BOOLEAN wake = FALSE;

    tok = RdcuClLock(u->Host);
    if (!x->AwaitingHandback) {
        RdcuClUnlock(u->Host, tok);
        return;
    }
    x->AwaitingHandback = FALSE;
    if (gone && !u->Gone) {
        u->Gone = TRUE;
        wake = (BOOLEAN)(!u->Stopping && uasWantRecovery(u));
    }
    req = uasKeptTake(u, x->Slot);
    RdcuClUnlock(u->Host, tok);
    if (wake) {
        RdcuClWakeWork(u->Host);
    }
    if (req != NULL) {
        uasCompleteRequest(u, req);
    }
    tok = RdcuClLock(u->Host);
    --u->Handbacks;
    freeIt = (BOOLEAN)(u->Released && !u->PermanentKept && u->Handbacks == 0);
    RdcuClUnlock(u->Host, tok);
    if (freeIt) {
        RdcuClMemFree(u);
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
    if (xx->Status == RDCUCL_E_HANDBACK || xx->Status == RDCUCL_E_HANDBACK_GONE) {
        uasHandback(x, (BOOLEAN)(xx->Status == RDCUCL_E_HANDBACK_GONE));
        return;
    }
    uasActInit(&a);
    ok = (BOOLEAN)(xx->Status == RDCUCL_OK);

    tok = RdcuClLock(u->Host);
    if (!x->Busy) {
        RdcuClUnlock(u->Host, tok);
        return;
    }
    x->Busy = FALSE;
    cancelled = x->Cancelling;
    x->Cancelling = FALSE;
    if (xx->Status == RDCUCL_E_GONE) {
        u->Gone = TRUE;
        a.Recover = TRUE;
    }
    if (xx->Status == RDCUCL_E_KEPT || xx->Status == RDCUCL_E_KEPT_PENDING) {
        x->Kept = TRUE;
        x->AwaitingHandback = (BOOLEAN)(xx->Status == RDCUCL_E_KEPT_PENDING);
        u->Kept = TRUE;
        if (x->AwaitingHandback) {
            ++u->Handbacks;
        } else {
            u->PermanentKept = TRUE;
        }
        if (slot != NULL) {
            slot->Kept = TRUE;
            if (!x->AwaitingHandback) {
                slot->PermanentKept = TRUE;
            }
        }
    }

    if (x->Kind == UAS_XFER_DATA) {
        if (xx->Actual != 0) {
            slot->Progress = TRUE;
        }
        if (!ok) {
            slot->UncertainData = TRUE;
        }
    }
    if (!ok) {
        if (!cancelled) {
            uasXferFault(u, x, &a);
        }
    } else if (x->Kind == UAS_XFER_STATUS) {
        uasStatusIu(u, x, &a);
    } else if (x->Kind == UAS_XFER_COMMAND) {
        slot->IuSent = (BOOLEAN)(xx->Actual == xx->Length);
        if (!u->Streamed && u->WriterTag != 0 && !slot->Tmf) {
            a.Pump = TRUE;
        }
    } else if (x->Kind == UAS_XFER_DATA) {
        slot->Transferred = xx->Actual;
        if (UasDataDelivered(1, xx->Actual)) {
            UasFinalClear(u->FinalResets,
                          slot->DataIn ? UAS_FINAL_DIR_IN : UAS_FINAL_DIR_OUT);
        }
    }

    if (x->Kind == UAS_XFER_DATA) {
        uasReadyData(u, slot->DataIn, &a);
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
    RDCUUAS_REQ *req;
    RDCUUAS_REQ *next;
    RDCUUAS_REQ *expiredHead = NULL;
    RDCUUAS_REQ *privateExpired = NULL;
    RDCUUAS_REQ *expiredTail = NULL;
    RDCUCL_TOKEN tok;
    BOOLEAN queue;
    BOOLEAN expired;
    BOOLEAN reserveWork;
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
    if (!u->Gone && !u->Dead) {
        /* Queue expiry cannot depend on a free tag or a recovery worker. */
        for (req = u->QHead; req != NULL; req = next) {
            next = (RDCUUAS_REQ *)req->Core[0];
            if (req->ReserveDelayMs != 0 && !uasRetryApplies(u, req)) {
                req->ReserveDelayMs = 0;
            }
            if (uasRequestQueueExpired(req, now) || uasRetryExpired(u, req, now)) {
                (void)uasQueueTake(&u->QHead, &u->QTail, req);
                uasQueuePut(&expiredHead, &expiredTail, req);
            }
        }
    }
    for (t = 0; t < u->LunCount; ++t) {
        if (u->OpticalMarker[t].Generation != 0 &&
            RDCUST_LEFT(now, u->OpticalMarker[t].Until) <= 0) {
            expired = (BOOLEAN)(uasRetireMarker(u, t) || expired);
        }
    }
    if (u->PrivateOptical.Caller != NULL &&
        RDCUST_LEFT(now, u->PrivateOptical.Until) <= 0 &&
        (u->PrivateOptical.Acked || u->PrivateOptical.Fallback)) {
        privateExpired = uasPrivateInterrupt(u, RDCUUAS_SRB_TIMEOUT);
        expired = (BOOLEAN)(uasPrivateCutoff(u) || expired);
    }
    reserveWork = uasPrivateQueuePoll(u, now);
    elapsed = (now - u->TickMs) / UAS_TICK_MS;
    u->TickMs += elapsed * UAS_TICK_MS;
    u->Seconds += elapsed;
    for (t = 1; t <= u->Tags.Count; t++) {
        slot = &u->Slots[t];
        if (slot->State == UAS_SLOT_FREE || slot->Tmf || slot->TimedOut ||
            (slot->Failed && !(slot->OpticalHandled && uasProtected(slot))) ||
            slot->Aborted || slot->Finishing) {
            continue;
        }
        if (slot->PrivatePoll || slot->Request == u->PrivateOptical.Caller) {
            if (RDCUST_LEFT(now, slot->ActiveUntil) <= 0) {
                slot->TimedOut = TRUE;
                u->Counters[RDCUUAS_CTR_TIMEOUTS]++;
                expired = TRUE;
            }
            continue;
        }
        if ((slot->Request->Flags & (RDCUUAS_RF_TIMED | RDCUUAS_RF_PROBE)) != 0) {
            if (RDCUST_LEFT(now, slot->ActiveUntil) > 0) {
                continue;
            }
            final = slot->State == UAS_SLOT_FINAL ? UAS_FINAL_TIMEOUT_RESET : 0;
            if (final == UAS_FINAL_TIMEOUT_RESET &&
                (slot->Request->Flags & RDCUUAS_RF_TIMED) != 0 &&
                RDCUST_LEFT(now, slot->Request->Timing.DeadlineMs) >
                    (LONG)RDCUST_RESERVE(&slot->Request->Timing) &&
                !slot->CutoffSent &&
                UasFinalTimeoutDue(1, 1, (now - slot->FinalMs) / UAS_TICK_MS) ==
                    UAS_FINAL_TIMEOUT_WAIT) {
                continue;
            }
            slot->TimedOut = TRUE;
            u->Counters[RDCUUAS_CTR_TIMEOUTS]++;
            uasFailNote(u, slot, slot->Request, RDCUUAS_FAIL_E_TIMEOUT, 0,
                        slot->ScsiStatus, NULL, 0);
            if (final == UAS_FINAL_TIMEOUT_RESET) {
                slot->FinalReset = TRUE;
                slot->Failed = TRUE;
            }
            expired = TRUE;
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
            if (uasProtected(slot)) {
                slot->OpticalHandled = FALSE;
            }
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
    reserveWork = (BOOLEAN)(reserveWork || expiredHead != NULL || privateExpired != NULL ||
                           (u->ReserveTag != 0 && u->QHead != NULL));
    uasArmTimer(u);
    RdcuClUnlock(u->Host, tok);
    if (expiredHead != NULL) {
        do {
            req = expiredHead;
            (void)uasQueueTake(&expiredHead, &expiredTail, req);
            uasFailRequest(u, req, RDCUUAS_SRB_TIMEOUT);
        } while (expiredHead != NULL);
    }
    if (privateExpired != NULL) {
        uasFailRequest(u, privateExpired, RDCUUAS_SRB_TIMEOUT);
    }
    if (reserveWork) {
        uasPump(u);
    }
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
    slot->Quarantine = quarantine;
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

#define UAS_RC_TMF_SKIPPED 0x101UL

/*
 * Work, recovery turn held, engine lock not held on entry. Returns
 * UAS_RC_TMF_SKIPPED when the scoped ABORT TASK victim already ended,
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
    ULONG tmfUntil = 0;
    ULONG progress;
    ULONG later;
    LONG left;

    uasActInit(&a);
    tok = RdcuClLock(u->Host);
    if (function == UAS_TMF_ABORT_TASK && (taskTag == 0 || taskTag > u->Tags.Count)) {
        RdcuClUnlock(u->Host, tok);
        return UAS_RC_TMF_SKIPPED;
    }
    if (u->ScopedRecovery) {
        ULONG now = RdcuClClockMs();

        later = UAS_PORT_WAIT_MS + UAS_COMPLETION_MS;
        if (function == UAS_TMF_ABORT_TASK) {
            later += UAS_TMF_TIMEOUT_MS;
            slot = &u->Slots[taskTag];
            /* Recheck under the lock that reserves the TMF tag. */
            if (slot->State != UAS_SLOT_ACTIVE || slot->Aborted ||
                slot->Generation != u->AbortGeneration) {
                RdcuClUnlock(u->Host, tok);
                return UAS_RC_TMF_SKIPPED;
            }
        }
        left = RDCUST_LEFT(now, u->RecoveryUntil - later);
        if (left <= 0) {
            RdcuClUnlock(u->Host, tok);
            return UAS_RC_TMF_FAILED;
        }
        tmfUntil = now + ((ULONG)left < UAS_TMF_TIMEOUT_MS ?
                          (ULONG)left : UAS_TMF_TIMEOUT_MS);
    }
    if (u->OpticalStep) {
        u->OpticalTmfSilent = FALSE;
        if (function == UAS_TMF_ABORT_TASK) {
            slot = &u->Slots[taskTag];
            if (slot->State != UAS_SLOT_ACTIVE || slot->Aborted || slot->Finishing ||
                slot->Generation != u->AbortGeneration) {
                RdcuClUnlock(u->Host, tok);
                return UAS_RC_TMF_SKIPPED;
            }
        }
    }
    progress = u->NexusProgress;
    tag = u->ManagementTag != 0 || u->FixedTag ?
          uasTakeRole(u, uasManagementAllowed(u)) : UasTagAlloc(&u->Tags);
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

    left = u->ScopedRecovery ? RDCUST_LEFT(RdcuClClockMs(), tmfUntil) :
                              (LONG)UAS_TMF_TIMEOUT_MS;
    wait = left > 0 ? RdcuClEventWait(u->Host, &slot->TmfDone, (ULONG)left) :
                      RDCUCL_WAIT_TIMED_OUT;

    uasActInit(&a);
    tok = RdcuClLock(u->Host);
    answered = (BOOLEAN)(slot->State == UAS_SLOT_FINAL && !slot->Failed);
    code = answered ? slot->ResponseCode : UAS_RC_TMF_FAILED;
    if (u->OpticalStep && slot->IuSent && !answered && !slot->Failed &&
        wait == RDCUCL_WAIT_TIMED_OUT && progress == u->NexusProgress) {
        u->OpticalTmfSilent = TRUE;
        u->OpticalTmfProgress = progress;
    }
    if (u->ScopedRecovery && answered &&
        RDCUST_LEFT(slot->FinalMs, tmfUntil) <= 0) {
        code = UAS_RC_TMF_FAILED;
    }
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
        if ((u->Quarantined & uasTagBit(t)) != 0 && !u->Slots[t].Kept) {
            u->Quarantined &= ~uasTagBit(t);
            (void)UasTagFree(&u->Tags, t);
        }
    }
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

/* Work, no engine lock required. The host log accepts a complete
   line at once, including on hosts without a C runtime. */
/* Context: work, with the same log service as the caller. */
static void uasLogHex(char *line, const ULONG *values, ULONG count)
{
    static const char hex[] = "0123456789abcdef";
    ULONG i = 0;
    ULONG first;
    ULONG end;
    ULONG n;
    ULONG value;

    for (first = 0; line[first] != '\0' && i < count; first = end) {
        end = first + 1;
        if (line[first] != '~') {
            continue;
        }
        while (line[end] == '~') {
            end++;
        }
        value = values[i++];
        n = end;
        while (n != first) {
            line[--n] = hex[value & 0xFUL];
            value >>= 4;
        }
    }
    (void)RdcuClLogLine(line);
}

static void uasRecoveryTrace(RDCUCL_INST *u, ULONG Phase, ULONG Value)
{
    char line[] = "rdcuasxp: IOP ~~~~~~~~ phase ~~ tag ~~ gen ~~~~~~~~ lun ~~ cdb ~~ age ~~~~~~~~ value ~~~~~~~~";
    ULONG values[8];

    if (u->RecoveryId == 0) {
        return;
    }
    values[0] = u->RecoveryId;
    values[1] = Phase;
    values[2] = u->RecoveryTag;
    values[3] = u->RecoveryGeneration;
    values[4] = u->RecoveryLun;
    values[5] = u->RecoveryCdb;
    values[6] = RdcuClClockMs() - u->RecoveryAccepted;
    values[7] = Value;
    uasLogHex(line, values, 8);
}

/* Work, engine lock held. Untimed victims do not extend a shared reset.
   A slot can carry its grant through escalation, but a new slot must
   claim again against the same IOP's private token. */
static void uasIncludeScope(RDCUCL_INST *u, UAS_SLOT *slot)
{
    const RDCUUAS_REQ *req = slot->Request;

    if (slot->State == UAS_SLOT_FREE || slot->Tmf || req == NULL ||
        (req->Flags & RDCUUAS_RF_TIMED) == 0) {
        return;
    }
    if (!slot->LadderChecked) {
        slot->LadderChecked = TRUE;
        slot->LadderDenied = (BOOLEAN)(req->Timing.ClaimLadder != NULL &&
                               !req->Timing.ClaimLadder(req->Timing.Context));
    }
    if (!slot->LadderDenied &&
        (!u->ScopedRecovery || RDCUST_LEFT(req->Timing.DeadlineMs, u->RecoveryUntil) > 0)) {
        u->ScopedRecovery = TRUE;
        u->RecoveryUntil = req->Timing.DeadlineMs;
        u->RecoveryId = req->Timing.Id;
        u->RecoveryAccepted = req->Timing.AcceptedMs;
        u->RecoveryTag = slot->Tag;
        u->RecoveryGeneration = slot->Generation;
        u->RecoveryLun = slot->Lun;
        u->RecoveryCdb = req->Cdb[0];
    }
}

/* Work, no lock held on entry. The private reference survives a
   completion racing a cutoff notice. A spent ladder cuts off the IOS
   wait at the active limit before detached recovery can block. */
static void uasPublishCutoffs(RDCUCL_INST *u, ULONG Until, BOOLEAN Port)
{
    RDCUST_TIMING notice;
    const RDCUUAS_REQ *req;
    UAS_SLOT *slot;
    RDCUCL_TOKEN tok;
    ULONG cutoff;
    ULONG t;

    for (t = 1; t <= UAS_MAX_TAGS; t++) {
        tok = RdcuClLock(u->Host);
        slot = &u->Slots[t];
        req = slot->Request;
        if (slot->State == UAS_SLOT_FREE || req == NULL ||
            (req->Flags & RDCUUAS_RF_TIMED) == 0 || (!Port && (!slot->LadderDenied || slot->CutoffSent)) ||
            req->Timing.Cutoff == NULL || req->Timing.Hold == NULL ||
            req->Timing.Drop == NULL) {
            RdcuClUnlock(u->Host, tok);
            continue;
        }
        cutoff = Until;
        if (slot->LadderDenied) {
            /* A peer reset can take this slot before its own active limit. */
            ULONG now = RdcuClClockMs();

            cutoff = RDCUST_LEFT(now, slot->ActiveUntil) > 0 ? now : slot->ActiveUntil;
            slot->CutoffSent = TRUE;
        }
        notice = req->Timing;
        notice.Hold(notice.Context);
        RdcuClUnlock(u->Host, tok);
        notice.Cutoff(notice.Context, notice.Id, notice.Attempt, cutoff);
        notice.Drop(notice.Context);
    }
}

/* Work, no engine lock held on entry. Only the IOS wait is bounded
   across lower calls. Check before starting another scoped operation. */
static ULONG uasPortLeft(RDCUCL_INST *u, ULONG Limit)
{
    RDCUCL_TOKEN tok = RdcuClLock(u->Host);
    LONG left = u->PortScoped ? RDCUST_LEFT(RdcuClClockMs(), u->PortUntil) : (LONG)Limit;

    RdcuClUnlock(u->Host, tok);
    if (left <= 0) {
        return 0;
    }
    return (ULONG)left < Limit ? (ULONG)left : Limit;
}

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
    BOOLEAN scoped;
    BOOLEAN detached = FALSE;
    BOOLEAN savedScope;
    ULONG savedUntil;
    ULONG now;
    ULONG until = 0;
    ULONG t;
    LONG left;

    tok = RdcuClLock(u->Host);
    savedScope = u->ScopedRecovery;
    savedUntil = u->RecoveryUntil;
    for (t = 1; t <= u->Tags.Count; t++) {
        uasIncludeScope(u, &u->Slots[t]);
        detached = (BOOLEAN)(detached || u->Slots[t].LadderDenied);
    }
    scoped = u->ScopedRecovery;
    if (scoped) {
        now = RdcuClClockMs();
        left = RDCUST_LEFT(now, u->RecoveryUntil - UAS_COMPLETION_MS);
        until = now;
        if (left > 0) {
            until += ((ULONG)left < UAS_PORT_WAIT_MS) ? (ULONG)left : UAS_PORT_WAIT_MS;
        }
        u->PortScoped = TRUE;
        u->PortUntil = until;
    }
    u->ScopedRecovery = savedScope;
    u->RecoveryUntil = savedUntil;
    attaching = u->Attaching;
    if (attaching) {
        u->Dead = TRUE;
        u->PortScoped = FALSE;
    }
    RdcuClUnlock(u->Host, tok);
    if (attaching) {
        uasAbortAll(u, RDCUUAS_SRB_NO_DEVICE, TRUE);
        return FALSE;
    }
    tok = RdcuClLock(u->Host);
    gone = u->Gone;
    RdcuClUnlock(u->Host, tok);
    if (scoped) {
        uasRecoveryTrace(u, 5, until);
    }
    if (scoped || detached) {
        uasPublishCutoffs(u, until, scoped);
    }
    uasAbortAll(u, gone ? RDCUUAS_SRB_NO_DEVICE : RDCUUAS_SRB_BUS_RESET,
                FALSE);
    tok = RdcuClLock(u->Host);
    gone = u->Gone;
    RdcuClUnlock(u->Host, tok);
    if (gone) {
        tok = RdcuClLock(u->Host);
        u->PortScoped = FALSE;
        RdcuClUnlock(u->Host, tok);
        return FALSE;
    }
    if (!scoped) {
        (void)uasCancelPipes(u);
    }
    tok = RdcuClLock(u->Host);
    u->Counters[RDCUUAS_CTR_PORT_RESETS]++;
    u->OwnReset = TRUE;
    RdcuClUnlock(u->Host, tok);
    st = uasPortLeft(u, 1UL) != 0 ?
         RdcuClDevReset(u->Dev, RDCUCL_RESET_PORT) : RDCUCL_E_TIMEOUT;
    if (scoped) {
        uasRecoveryTrace(u, 6, st);
    }
    /* A completed restore still proves usable pipes if the IOS wait
       ended during its last lower call. Readiness then belongs to the
       detached qualifier. */
    tok = RdcuClLock(u->Host);
    u->OwnReset = FALSE;
    if (st != RDCUCL_OK) {
        u->PortScoped = FALSE;
        u->Dead = TRUE;
        if (st == RDCUCL_E_GONE) {
            u->Gone = TRUE;
        }
        u->CycleOwed = (BOOLEAN)(u->Started && !u->Gone);
        RdcuClUnlock(u->Host, tok);
        if (!scoped) {
            uasCycleOwed(u);
        }
        return FALSE;
    }
    contract = u->StreamContract;
    RdcuClUnlock(u->Host, tok);
    if (contract && uasPortLeft(u, 1UL) != 0 && !uasRecoveryPhase(u)) {
        /* No device answer after a successful reset: Dead, the cycle owed;
           a phase ended by a cancelled wait owes nothing, the detach
           having begun. */
        tok = RdcuClLock(u->Host);
        u->PortScoped = FALSE;
        stopped = u->Stopping;
        if (!stopped) {
            u->Dead = TRUE;
            u->CycleOwed = (BOOLEAN)(u->Started && !u->Gone);
        }
        RdcuClUnlock(u->Host, tok);
        if (!stopped && !scoped) {
            uasCycleOwed(u);
        }
        return FALSE;
    }
    tok = RdcuClLock(u->Host);
    u->PortScoped = FALSE;
    RdcuClUnlock(u->Host, tok);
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
    RDCUCL_TOKEN tok;
    UAS_SLOT *slot;
    RDCUUAS_REQ *caller = NULL;
    BOOLEAN overdue = FALSE;
    ULONG code;
    ULONG t;

    if (u->ScopedRecovery) {
        uasRecoveryTrace(u, 3, u->RecoveryUntil);
    }
    code = uasTmf(u, UAS_TMF_LOGICAL_UNIT_RESET, lun, 0);
    if (u->ScopedRecovery) {
        uasRecoveryTrace(u, 4, code);
    }
    if (uasTmfOk(code)) {
        if (u->ScopedRecovery) {
            tok = RdcuClLock(u->Host);
            for (t = 1; t <= u->Tags.Count; t++) {
                slot = &u->Slots[t];
                if (slot->State != UAS_SLOT_FREE && !slot->Tmf && slot->Lun == lun) {
                    slot->TaskEnded = TRUE;
                    if (!uasSlotIdle(slot)) {
                        overdue = TRUE;
                    }
                }
            }
            RdcuClUnlock(u->Host, tok);
        }
        tok = RdcuClLock(u->Host);
        uasOpticalClearDeferred(u);
        uasForgetLimit(u);
        t = uasLunIndex(u, lun);
        if (t < u->LunCount) {
            (void)uasRetireMarker(u, t);
            u->OpticalProfile[t] = 0;
            u->OpticalNoConvert[t] = 0;
            u->MediaGeneration[t]++;
        }
        if (u->PrivateOptical.Caller != NULL && u->PrivateOptical.Caller->Lun == lun) {
            caller = uasPrivateInterrupt(u, RDCUUAS_SRB_BUS_RESET);
        }
        RdcuClUnlock(u->Host, tok);
        if (caller != NULL) {
            uasFailRequest(u, caller, RDCUUAS_SRB_BUS_RESET);
        }
        uasEndLun(u, lun, RDCUUAS_SRB_BUS_RESET, FALSE);
        return (BOOLEAN)(!overdue || uasResetDevice(u));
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
    ULONG generation;
    BOOLEAN overdue = FALSE;

    tok = RdcuClLock(u->Host);
    req = slot->Request;
    generation = slot->Generation;
    if (u->ScopedRecovery) {
        if (req == NULL || slot->Finishing) {
            RdcuClUnlock(u->Host, tok);
            return TRUE;
        }
        if (slot->State == UAS_SLOT_FINAL) {
            RdcuClUnlock(u->Host, tok);
            return uasResetDevice(u);
        }
    }
    u->AbortGeneration = generation;
    lun = slot->Lun;
    tag = slot->Tag;
    RdcuClUnlock(u->Host, tok);
    if (u->ScopedRecovery) {
        uasRecoveryTrace(u, 1, u->RecoveryUntil);
    }
    code = uasTmf(u, UAS_TMF_ABORT_TASK, lun, tag);
    if (u->ScopedRecovery) {
        uasRecoveryTrace(u, 2, code);
    }
    if (code == UAS_RC_TMF_SKIPPED) {
        return TRUE;
    }
    if (uasTmfOk(code)) {
        /* Ended only if it is still the same command (one hold). */
        uasActInit(&a);
        tok = RdcuClLock(u->Host);
        if (u->FastReset) {
            u->FastArmed = TRUE;
            u->FastProgress = FALSE;
            u->FastAt = u->Seconds;
        }
        if (slot->Request == req && slot->Generation == generation &&
            (!u->OpticalStep || slot->State == UAS_SLOT_ACTIVE)) {
            slot->TaskEnded = TRUE;
            slot->SilentLoan = (BOOLEAN)(slot->ReserveLoan &&
                abortStatus == RDCUUAS_SRB_TIMEOUT && !slot->Progress &&
                !slot->FinalStatus && !slot->ResponseOnly && !slot->UncertainData);
            uasEndSlotLocked(u, slot, abortStatus, FALSE, &a);
            overdue = (BOOLEAN)(u->ScopedRecovery && !uasSlotIdle(slot));
        }
        RdcuClUnlock(u->Host, tok);
        uasActRun(u, &a);
        if (overdue) {
            return uasResetDevice(u);
        }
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

/* Context: work, recovery turn held. Lock: instance lock held.
   The reserve uses the same eligibility test as the management send. */
static BOOLEAN uasTmfAvailable(RDCUCL_INST *u)
{
    return (BOOLEAN)(uasFreeTag(u, uasManagementAllowed(u)) != 0);
}

/* Context: work, recovery turn held. Lock: instance lock held. */
static void uasOpticalFacts(RDCUCL_INST *u, UAS_SLOT *victim,
                            RDCUUAS_RP_FACTS *f, BOOLEAN saveBlockers)
{
    ULONG t;
    UAS_SLOT *slot;
    RDCUUAS_RP_GENERATION *blocker;

    f->Gone = (BOOLEAN)(u->Gone || u->Stopping);
    f->HasVictim = (BOOLEAN)(victim != NULL && victim->Request != NULL &&
        !victim->Aborted && !victim->Finishing);
    f->LiveTask = (BOOLEAN)(f->HasVictim && victim->State == UAS_SLOT_ACTIVE);
    f->FinalIu = (BOOLEAN)(f->HasVictim && victim->State == UAS_SLOT_FINAL);
    f->ProtectedVictim = (BOOLEAN)(f->HasVictim && uasProtected(victim));
    f->PrivatePoll = (BOOLEAN)(f->HasVictim && victim->PrivatePoll);
    f->OnlyVictim = f->HasVictim;
    f->TmfTag = uasTmfAvailable(u);
    f->OtherProtected = FALSE;
    f->OtherProtectedOnLun = FALSE;
    f->SharedPathFailed = u->OpticalSharedFault;
    if (saveBlockers) {
        u->OpticalBlockerCount = 0;
    }
    for (t = 1; t <= u->Tags.Count; ++t) {
        slot = &u->Slots[t];
        if (slot == victim) {
            continue;
        }
        if (slot->State != UAS_SLOT_FREE && !slot->Tmf &&
            (slot->Failed || slot->TimedOut || slot->OpticalHandled)) {
            f->OnlyVictim = FALSE;
        }
        if (uasProtected(slot)) {
            f->OtherProtected = TRUE;
            if (victim != NULL && slot->Lun == victim->Lun) {
                f->OtherProtectedOnLun = TRUE;
            }
            if (saveBlockers) {
                blocker = &u->OpticalBlockers[u->OpticalBlockerCount++];
                blocker->Lun = slot->Lun;
                blocker->Tag = slot->Tag;
                blocker->Generation = slot->Generation;
                blocker->Marker = FALSE;
            }
        }
    }
    if (saveBlockers && f->ProtectedVictim && !f->TmfTag) {
        blocker = &u->OpticalBlockers[u->OpticalBlockerCount++];
        blocker->Lun = victim->Lun;
        blocker->Tag = victim->Tag;
        blocker->Generation = victim->Generation;
        blocker->Marker = FALSE;
    }
    for (t = 0; t < u->LunCount; ++t) {
        if (u->OpticalMarker[t].Generation == 0) {
            continue;
        }
        f->OtherProtected = TRUE;
        if (victim != NULL && victim->Lun == u->Lun[t]) {
            f->OtherProtectedOnLun = TRUE;
        }
        if (saveBlockers) {
            blocker = &u->OpticalBlockers[u->OpticalBlockerCount++];
            blocker->Lun = u->Lun[t];
            blocker->Tag = 0;
            blocker->Generation = u->OpticalMarker[t].Generation;
            blocker->Marker = TRUE;
        }
    }
}

/* Context: work, recovery turn held. Lock: none held on entry.
   Returns whether optical policy owns this recovery trigger. */
static BOOLEAN uasOpticalRecover(RDCUCL_INST *u, UAS_SLOT *slot,
                                 RDCUUAS_RP_TRIGGER trigger, ULONG status,
                                 BOOLEAN *ended)
{
    RDCUUAS_RP_FACTS f;
    RDCUUAS_RP_DECISION d;
    UAS_DEADLINE exhausted = { 0, 0 };
    UAS_DEADLINE *bound = u->Bound;
    RDCUCL_TOKEN tok;
    ULONG generation = 0;
    ULONG lun = 0;
    ULONG began = RdcuClClockMs();
    UAS_ACT a;

    *ended = FALSE;
    tok = RdcuClLock(u->Host);
    if (u->ScopedRecovery || (slot != NULL && slot->Request != NULL &&
        (slot->Request->Flags & RDCUUAS_RF_TIMED) != 0) ||
        ((slot == NULL || !slot->PrivatePoll) && !uasAnyProtected(u) && !u->OpticalRundown)) {
        RdcuClUnlock(u->Host, tok);
        return FALSE;
    }
    if (slot != NULL) {
        generation = slot->Generation;
        lun = slot->Lun;
    }
    UasZero(&f, sizeof(f));
    f.Trigger = trigger;
    f.Owed = TRUE;
    u->OpticalTmfSilent = FALSE;
    for (;;) {
        f.WithinRundown = (BOOLEAN)(uasBoundLeft(u) &&
            (trigger != RdcuUasRpCancel || RdcuClClockMs() - began < 10000UL) &&
            (!u->OpticalRundown ||
            (!u->OpticalRundownAbort && f.Abort == RdcuUasRpUntried &&
             (trigger == RdcuUasRpCancel || (slot != NULL && slot->PrivatePoll)))));
        uasReleaseRoles(u);
        uasOpticalFacts(u, slot, &f, FALSE);
        if (slot != NULL && (!f.HasVictim || slot->Generation != generation)) {
            RdcuClUnlock(u->Host, tok);
            return TRUE;
        }
        if (f.LiveTask && f.Abort == RdcuUasRpUntried && !f.TmfTag) {
            f.Abort = RdcuUasRpFailed;
        }
        if (u->OpticalTmfSilent) {
            f.TmfSendCompleted = TRUE;
            f.ResponseExpired = TRUE;
            f.NexusProgress = (BOOLEAN)(u->NexusProgress != u->OpticalTmfProgress);
        }
        RdcuUasRpDecide(&f, &d);
        if (u->OpticalRundown) {
            if (d.Action == RdcuUasRpAbort) {
                u->OpticalRundownAbort = TRUE;
            } else if (d.Action != RdcuUasRpRetire) {
                d.Action = RdcuUasRpDefer;
            }
        }
        if (d.Action == RdcuUasRpDefer) {
            uasOpticalFacts(u, slot, &f, TRUE);
            u->OpticalDeferred = TRUE;
            if (slot != NULL) {
                slot->OpticalHandled = TRUE;
            }
        }
        RdcuClUnlock(u->Host, tok);
        switch (d.Action) {
        case RdcuUasRpAbort:
        case RdcuUasRpLunReset:
            u->OpticalStep = TRUE;
            u->Bound = &exhausted;
            if (d.Action == RdcuUasRpAbort) {
                *ended = uasAbortTask(u, slot, status);
                f.Abort = *ended ? RdcuUasRpSucceeded : RdcuUasRpFailed;
            } else {
                *ended = uasResetLun(u, lun);
                f.LunReset = *ended ? RdcuUasRpSucceeded : RdcuUasRpFailed;
            }
            u->Bound = bound;
            u->OpticalStep = FALSE;
            if (*ended) {
                return TRUE;
            }
            tok = RdcuClLock(u->Host);
            break;
        case RdcuUasRpDeviceReset:
            *ended = uasResetDevice(u);
            return TRUE;
        case RdcuUasRpRetire:
            if (f.PrivatePoll) {
                uasActInit(&a);
                tok = RdcuClLock(u->Host);
                if (slot->Generation == generation) {
                    uasEndSlotLocked(u, slot, status, f.LiveTask, &a);
                }
                RdcuClUnlock(u->Host, tok);
                uasActRun(u, &a);
            }
            return TRUE;
        default:
            return TRUE;
        }
    }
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
        if (slot->State != UAS_SLOT_FREE && !slot->Tmf && !slot->Aborted &&
            (slot->Failed || slot->OpticalHandled) &&
            (!u->OpticalDeferred ||
             (slot->Request != NULL && (slot->Request->Flags & RDCUUAS_RF_TIMED) != 0))) {
            if (uasProtected(slot) && !slot->OpticalHandled) {
                *slotOut = slot;
            }
            return UAS_RECOVER_RESET;
        }
    }
    if (u->Quarantined != 0 && !u->OpticalDeferred) {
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
            !slot->Aborted && !slot->Finishing && !slot->OpticalHandled) {
            *slotOut = slot;
            return UAS_RECOVER_TIMEOUT;
        }
    }
    return UAS_RECOVER_NONE;
}

/* Engine work, owns the recovery turn and holds no lock on entry.
   A port reset accounts for old tasks, even when the failed request's
   completion could establish only handback. */
static void uasQualifyRecovery(RDCUCL_INST *u, RDCUUAS_REQ *ctl)
{
    RDCUCL_TOKEN tok;
    BOOLEAN ok;

    ok = uasResetDevice(u);
    tok = RdcuClLock(u->Host);
    ok = (BOOLEAN)(ok && uasAdmit(u) && !u->Sealed && !u->InReset &&
                   u->Active == 0 && !u->Kept && u->Quarantined == 0 &&
                   !u->SharedStatus.Busy && u->SharedStatus.CancelRefs == 0 &&
                   !u->StreamOwed);
    u->ProbeProved = ok;
    u->ProbeRestoreGen = u->RestoreGen;
    RdcuClUnlock(u->Host, tok);
    uasFailRequest(u, ctl, ok ? RDCUUAS_SRB_SUCCESS : RDCUUAS_SRB_ERROR);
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
    BOOLEAN spent;
    BOOLEAN ended;
    BOOLEAN cycle;

    dHead = NULL;
    dTail = NULL;
    u->Bound = deadline;
    tok = RdcuClLock(u->Host);
    cycle = (BOOLEAN)(u->CycleOwed && !u->OpticalDeferred);
    RdcuClUnlock(u->Host, tok);
    if (cycle && !uasOpticalRecover(u, NULL, RdcuUasRpReconsider, 0, &ended)) {
        uasCycleOwed(u);
    }
    for (rounds = 0;; rounds++) {
        slot = NULL;
        req = NULL;
        spent = FALSE;
        tok = RdcuClLock(u->Host);
        u->Recovering = TRUE;
        u->ScopedRecovery = FALSE;
        u->RecoveryId = 0;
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
            if (slot != NULL) {
                uasIncludeScope(u, slot);
                spent = slot->LadderDenied;
            } else if (what == UAS_RECOVER_STREAM || what == UAS_RECOVER_RESET) {
                ULONG t;

                for (t = 1; t <= u->Tags.Count; t++) {
                    uasIncludeScope(u, &u->Slots[t]);
                    spent = (BOOLEAN)(spent || u->Slots[t].LadderDenied);
                }
            }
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

        if (spent) {
            uasPublishCutoffs(u, 0, FALSE);
        }
        if (what == UAS_RECOVER_TIMEOUT) {
            ULONG status = RDCUUAS_SRB_TIMEOUT;

            tok = RdcuClLock(u->Host);
            if (slot->PrivatePoll && u->PrivateOptical.StopStatus != 0) {
                status = u->PrivateOptical.StopStatus;
            }
            RdcuClUnlock(u->Host, tok);
            if (uasOpticalRecover(u, slot, RdcuUasRpExpire, status, &ended)) {
                continue;
            }
        }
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
            if (req->Core[3] == (PVOID)&uasAskQualification) {
                uasQualifyRecovery(u, req);
            } else if (req->Core[3] == (PVOID)&uasAskAbort) {
                tok = RdcuClLock(u->Host);
                slot = uasFindVictim(u, (RDCUUAS_REQ *)req->Core[2], req);
                RdcuClUnlock(u->Host, tok);
                if (slot != NULL && uasOpticalRecover(u, slot, RdcuUasRpCancel,
                                                     RDCUUAS_SRB_ABORTED, &ended)) {
                    uasFailRequest(u, req, ended ? RDCUUAS_SRB_SUCCESS : RDCUUAS_SRB_ABORT_FAILED);
                } else {
                    uasRecoveryRequest(u, req);
                }
            } else {
                uasRecoveryRequest(u, req);
            }
            break;
        case UAS_RECOVER_STREAM:
            uasStreamRecover(u);
            break;
        default:
            if (uasOpticalRecover(u, slot, RdcuUasRpFault, RDCUUAS_SRB_ERROR, &ended)) {
                break;
            }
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
        tok = RdcuClLock(u->Host);
        req = uasPrivateInterrupt(u, RDCUUAS_SRB_NO_DEVICE);
        uasClearMarkers(u);
        uasOpticalClearDeferred(u);
        RdcuClUnlock(u->Host, tok);
        if (req != NULL) {
            uasFailRequest(u, req, RDCUUAS_SRB_NO_DEVICE);
        }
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
    req->Proof.Flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK | RDCUST_ENGINE_LOCAL;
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
 * DATA_OVERRUN (only SUCCESS when hashing a block); RDCUCL_E_IO otherwise; RDCUCL_E_GONE when it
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
                                          BOOLEAN *answered, ULONG *blockCrc,
                                          UAS_DEADLINE *deadline)
{
    UAS_ICMD *ic;
    RDCUUAS_REQ *req;
    RDCUCL_TOKEN tok;
    RDCUCL_STATUS status;
    BOOLEAN queued;
    BOOLEAN done;
    BOOLEAN owed;
    BOOLEAN opticalWait;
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
        length > UAS_ID_BLOCK_MAX || (recovery && length != 0)) {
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
        u->Bound = deadline;
        uasStreamRecover(u);
        u->Bound = NULL;
        tok = RdcuClLock(u->Host);
        u->Recovering = FALSE;
        owed = u->Stopping;         /* its poll's sleep cancelled: the detach begun */
        RdcuClUnlock(u->Host, tok);
        if (owed) {
            return RDCUCL_E_CANCELLED;
        }
    }
    if (deadline != NULL) {
        wait = uasDeadlineLeft(deadline);
        if (wait == 0) {
            return RDCUCL_E_TIMEOUT;
        }
        if (wait < timeoutMs) {
            timeoutMs = wait;
        }
    }
    if (recovery) {
        ic = uasIcmdTake(u);
    } else {
        /* The appended data lives as long as the command, including
           after its waiter abandons it. */
        ic = (UAS_ICMD *)RdcuClMemAlloc(sizeof(UAS_ICMD) +
              ((length > UAS_ICMD_BUFFER) ? length : 0));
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
    if (length > UAS_ICMD_BUFFER) {
        req->Buffer = ic + 1;
    }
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
    req->ReserveDelayMs = 0;
    req->ReserveRetryMs = 0;
    req->ReserveGeneration = 0;
    req->Core[1] = ic;

    tok = RdcuClLock(u->Host);
    queued = uasAdmit(u);
    opticalWait = uasAnyProtected(u);
    if (queued) {
        req->ReserveAcceptedMs = RdcuClClockMs();
        ic->Until = req->ReserveAcceptedMs + timeoutMs;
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
        queued = (BOOLEAN)((opticalWait || uasAnyProtected(u)) &&
                           uasQueueTake(&u->QHead, &u->QTail, req));
        ic->State = UAS_ICMD_ABANDONED;
    }
    if (wait == RDCUCL_WAIT_CANCELLED) {
        u->Stopping = TRUE;
    }
    RdcuClUnlock(u->Host, tok);
    if (!done) {
        if (queued) {
            uasIcmdFree(u, ic);
        }
        /* Once dispatched, its finish frees it. */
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
    if (blockCrc != NULL) {
        if (got == length &&
            RDCUUAS_SRB_STATUS(req->SrbStatus) == RDCUUAS_SRB_SUCCESS) {
            *blockCrc = UasIdBlockCrc((const UCHAR *)req->Buffer, length);
        }
    } else if (got != 0) {
        UasCopy(buffer, (const UCHAR *)req->Buffer, got);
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
              (blockCrc == NULL &&
               RDCUUAS_SRB_STATUS(req->SrbStatus) == RDCUUAS_SRB_DATA_OVERRUN))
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
                                UAS_ICMD_TIMEOUT_S * 1000UL, FALSE, NULL, NULL, NULL);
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
    ULONG wait;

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
            wait = uasPortLeft(u, UAS_PHASE_DEADLINE_MS);
            if (wait == 0) {
                ok = FALSE;
                break;
            }
            UasZero(cdb, sizeof(cdb));          /* TEST UNIT READY */
            status = uasInternalCommandAs(u, luns[i], cdb, 6, NULL, 0, &got,
                                          &scsi, sense, &senseLength,
                                          wait, TRUE, &answered, NULL, NULL);
            if (uasPortLeft(u, 1UL) == 0) {
                ok = FALSE;
                break;
            }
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
                wait = uasPortLeft(u, UAS_PHASE_RETRY_MS);
                if (wait == 0) {
                    ok = FALSE;
                    break;
                }
                if (RdcuClSleep(u->Host, wait) == RDCUCL_WAIT_CANCELLED) {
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
    RDCUUAS_REQ *caller;
    RDCUCL_TOKEN tok;

    tok = RdcuClLock(u->Host);
    u->Started = FALSE;
    u->Stopping = TRUE;
    caller = uasPrivateInterrupt(u, srbStatus);
    uasClearMarkers(u);
    uasOpticalClearDeferred(u);
    RdcuClUnlock(u->Host, tok);
    if (caller != NULL) {
        uasFailRequest(u, caller, srbStatus);
    }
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

/* Context: work, before the instance is started; lock not held. */
static void uasReadFieldSettings(RDCUCL_INST *u)
{
    ULONG value;

    if (RdcuClConfigGet(u->Host, RDCUUAS_SET_MAX_COMMANDS, &value) == RDCUCL_OK) {
        u->MaxCommands = value;
    }
    if (RdcuClConfigGet(u->Host, RDCUUAS_SET_FIXED_TAG, &value) == RDCUCL_OK) {
        u->FixedTag = (BOOLEAN)(value == 1);
    }
}

/* Context: work, in Attach; lock not held. */
static void uasLogFieldSettings(RDCUCL_INST *u)
{
    char line[] = "rdcuasxp: RdcUsbUasMaxCommands 0x~~~~~~~~ depth 0x~~ RdcUsbUasFixedTag ~ forced-depth ~";
    ULONG values[4];

    values[0] = u->MaxCommands;
    values[1] = u->QueueDepth;
    values[2] = (ULONG)u->FixedTag;
    values[3] = (ULONG)(u->FixedTag && u->MaxCommands != 1);
    uasLogHex(line, values, 4);
}

/* Drop the owner's reference. A kept transfer may still own storage
   in this instance after detach. */
static void uasFreeInstance(RDCUCL_INST *u)
{
    RDCUCL_TOKEN tok = RdcuClLock(u->Host);
    BOOLEAN freeIt;

    u->Released = TRUE;
    freeIt = (BOOLEAN)(!u->PermanentKept && u->Handbacks == 0);
    RdcuClUnlock(u->Host, tok);
    if (freeIt) {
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
static RDCUCL_STATUS uasAttachCore(RDCUCL_HOST *host, RDCUCL_DEV *dev,
                                   ULONG interface_number, const UAS_ALTERNATE *alternate,
                                   RDCUCL_INST **inst)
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
    if (alternate != NULL && (alternate->Config != info.Config ||
                              alternate->ConfigLength != info.ConfigLength)) {
        return RDCUCL_E_PARAM;
    }
    if (alternate != NULL && info.Speed >= RDCUCL_SPEED_SUPER &&
        !alternate->Info.SuperSpeed) {
        return RDCUCL_E_NOT_SUPPLIED;
    }
    u = (RDCUCL_INST *)RdcuClMemAlloc(sizeof(RDCUCL_INST));
    if (u == NULL) {
        return RDCUCL_E_NOMEM;
    }
    u->Host = host;
    u->Dev = dev;
    u->Speed = info.Speed;
    u->Attaching = TRUE;
    if (alternate != NULL) {
        u->Info = alternate->Info;
    } else if (uasParseInterface(info.Config, info.ConfigLength, interface_number,
                                 &u->Info) != UAS_CFG_OK ||
        u->Info.InterfaceNumber != interface_number) {
        RdcuClMemFree(u);
        return RDCUCL_E_NOT_SUPPLIED;
    }
    for (id = 0; id < UAS_PIPES; id++) {
        u->Ep[id] = (alternate != NULL) ? alternate->Endpoint[id] :
                    uasFindEndpoint(info.Config, info.ConfigLength,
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
    uasReadFieldSettings(u);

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
    if (u->MaxCommands != 0 && u->MaxCommands < u->QueueDepth) {
        u->DepthCapped = TRUE;
        u->QueueDepth = u->MaxCommands;
    }
    if (u->FixedTag) {
        u->QueueDepth = 1;
    }
    u->Started = TRUE;
    u->TickMs = RdcuClClockMs();
    uasArmTimer(u);
    RdcuClUnlock(host, tok);

    uasLogFieldSettings(u);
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

static RDCUCL_STATUS uasAttach(RDCUCL_HOST *host, RDCUCL_DEV *dev,
                               ULONG interface_number, RDCUCL_INST **inst)
{
    return uasAttachCore(host, dev, interface_number, NULL, inst);
}

RDCUCL_STATUS RdcuUasAttachAlternate(RDCUCL_HOST *host, RDCUCL_DEV *dev,
                                     const UAS_ALTERNATE *alternate,
                                     ULONG generation, RDCUCL_INST **inst)
{
    *inst = NULL;
    if (generation == 0) {
        return RDCUCL_E_GONE;
    }
    if (alternate == NULL || alternate->Status != UAS_CFG_OK ||
        generation != alternate->Generation) {
        return RDCUCL_E_PARAM;
    }
    return uasAttachCore(host, dev, alternate->Info.InterfaceNumber, alternate, inst);
}

/*
 * The class table's Detach (record 0012, section 7, with UasEngineStop's
 * order): admission closed, every command ended NO_DEVICE, the queued and
 * held requests failed, the pipes closed. No Deferred runs from the
 * moment the host began the detach (rdcuclen.h), and no work entry runs
 * beside it, so no internal-command or task management waiter is left.
 * A provisional handback may still run after detach (record 0086).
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
    RDCUUAS_REQ *caller;
    UAS_ACT a;
    UAS_SLOT *slot;
    RDCUCL_TOKEN tok;
    BOOLEAN own;
    ULONG t;
    ULONG id;

    tok = RdcuClLock(u->Host);
    u->InReset = TRUE;
    own = u->OwnReset;
    caller = uasPrivateInterrupt(u, RDCUUAS_SRB_BUS_RESET);
    RdcuClUnlock(u->Host, tok);
    if (caller != NULL) {
        uasFailRequest(u, caller, RDCUUAS_SRB_BUS_RESET);
    }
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
                    slot->Quarantine = FALSE;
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
    u->RestoreGen++;
    sealed = u->Sealed;
    RdcuClUnlock(u->Host, tok);
    if (sealed) {
        return RDCUCL_E_NOT_SUPPLIED;
    }
    if (uasPortLeft(u, 1UL) == 0) {
        return RDCUCL_E_TIMEOUT;
    }
    st = RdcuClIfSelect(u->Dev, u->Info.InterfaceNumber,
                        u->Info.AlternateSetting);
    if (st != RDCUCL_OK) {
        return st;
    }
    u->Selected = TRUE;
    if (uasPortLeft(u, 1UL) == 0) {
        return RDCUCL_E_TIMEOUT;
    }
    st = uasOpenPipes(u);
    if (st != RDCUCL_OK || !u->Streamed) {
        return st;
    }
    if (uasPortLeft(u, 1UL) == 0) {
        return RDCUCL_E_TIMEOUT;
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
    uasClearMarkers(u);
    uasOpticalClearDeferred(u);
    u->OpticalSharedFault = FALSE;
    u->InReset = FALSE;
    if (result == RDCUCL_OK) {
        uasReleaseQuarantine(u);
        uasReleaseRoles(u);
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
    return (BOOLEAN)(u->NoAtaPt && UasNoAtaCdb(req->Cdb, req->CdbLength) &&
                     !uasMmcBlank(u, uasLunIndex(u, req->Lun), req));
}

/* Lock held. Whether the drive has refused this ATA PASS-THROUGH (by its
   operation code) for this unit since it was opened (uasAtaReplay, uas_pdo.c
   485-500). */
static BOOLEAN uasAtaReplay(RDCUCL_INST *u, ULONG i, const RDCUUAS_REQ *req)
{
    ULONG bit;

    bit = UasAtaBit(req->Cdb, req->CdbLength);
    return (BOOLEAN)(bit != 0 && (u->AtaRefused[i] & bit) != 0 && !uasMmcBlank(u, i, req));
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
    req->ReserveDelayMs = 0;
    req->ReserveRetryMs = 0;
    req->ReserveGeneration = 0;
    UasZero(&req->Proof, sizeof(req->Proof));
    local = NULL;
    tok = RdcuClLock(u->Host);
    i = uasLunIndex(u, req->Lun);
    admitted = (BOOLEAN)(uasAdmit(u) && u->LunOpen[i]);
    /* The front end can fence the queue after counting a command but
       before this submit reaches the engine. */
    if (admitted && u->OpticalRundown && uasOpticalMaintenance(u, req)) {
        RdcuClUnlock(u->Host, tok);
        return RDCUCL_E_CANCELLED;
    }
    if (admitted && (!uasProbeAdmitted(u, req) ||
        (u->Holding && (req->Flags & RDCUUAS_RF_ASYNC_IOS) != 0))) {
        req->Proof.Flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK;
        RdcuClUnlock(u->Host, tok);
        return RDCUCL_E_BUSY;
    }
    if (admitted && (req->Flags & RDCUUAS_RF_PROBE) != 0 &&
        uasRequestQueueExpired(req, RdcuClClockMs())) {
        req->Proof.Flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK;
        RdcuClUnlock(u->Host, tok);
        return RDCUCL_E_TIMEOUT;
    }
    if (admitted && (req->Flags & RDCUUAS_RF_TIMED) != 0) {
        req->Proof.QueuedMs = RdcuClClockMs();
        if (uasScopedActive(req, req->Proof.QueuedMs) == 0) {
            req->Proof.Flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK;
            RdcuClUnlock(u->Host, tok);
            return RDCUCL_E_TIMEOUT;
        }
    }
    if (admitted) {
        req->ReserveAcceptedMs = RdcuClClockMs();
        if (uasNoAta(u, req)) {
            local = &uasLocalNoAta;
        } else if (uasAtaReplay(u, i, req)) {
            local = &uasLocalReplay;
        }
        if (local != NULL) {
            req->Core[2] = (PVOID)local;
            req->Proof.Flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK | RDCUST_ENGINE_LOCAL;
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

/* Context: work, no lock held. A surprise remove must stop dispatch
   and automatic transport work before the front end joins its thread. */
void RdcuUasDepart(RDCUCL_INST *u)
{
    RDCUCL_TOKEN tok = RdcuClLock(u->Host);
    BOOLEAN queue;
    RDCUUAS_REQ *caller;

    u->Gone = TRUE;
    caller = uasPrivateInterrupt(u, RDCUUAS_SRB_NO_DEVICE);
    uasClearMarkers(u);
    uasOpticalClearDeferred(u);
    queue = uasWantRecovery(u);
    RdcuClUnlock(u->Host, tok);
    if (caller != NULL) {
        uasFailRequest(u, caller, RDCUUAS_SRB_NO_DEVICE);
    }
    if (queue) {
        RdcuClWakeWork(u->Host);
    }
}

/* Context: work, no lock held. Mandatory power can fence the ordinary
   queue without entering the normal 30 s suspend and cache flush. */
void RdcuUasHoldDispatch(RDCUCL_INST *u)
{
    RDCUCL_TOKEN tok = RdcuClLock(u->Host);
    RDCUUAS_REQ *caller;
    RDCUUAS_REQ *req, *next;
    RDCUUAS_REQ *cancelHead = NULL, *cancelTail = NULL;
    BOOLEAN queue;

    u->Holding = TRUE;
    u->OpticalRundown = TRUE;
    u->OpticalRundownAbort = FALSE;
    caller = uasPrivateInterrupt(u, RDCUUAS_SRB_ABORTED);
    queue = (BOOLEAN)(uasPrivateCutoff(u) && uasWantRecovery(u));
    /* An unsent writer or async IOS piece needs no TMF. Return it
       before the front end selects a victim whose task it can abort. */
    for (req = u->QHead; req != NULL; req = next) {
        next = (RDCUUAS_REQ *)req->Core[0];
        if (uasOpticalMaintenance(u, req) || (req->Flags & RDCUUAS_RF_ASYNC_IOS) != 0) {
            (void)uasQueueTake(&u->QHead, &u->QTail, req);
            uasQueuePut(&cancelHead, &cancelTail, req);
        }
    }
    RdcuClUnlock(u->Host, tok);
    if (caller != NULL) {
        uasFailRequest(u, caller, RDCUUAS_SRB_ABORTED);
    }
    while (cancelHead != NULL) {
        req = cancelHead;
        (void)uasQueueTake(&cancelHead, &cancelTail, req);
        uasFailRequest(u, req, RDCUUAS_SRB_ABORTED);
    }
    if (queue) {
        RdcuClWakeWork(u->Host);
    }
}

/* Context: deferred or work. Lock: instance lock acquired here. */
BOOLEAN RdcuUasOpticalBusy(RDCUCL_INST *u)
{
    RDCUCL_TOKEN tok = RdcuClLock(u->Host);
    BOOLEAN busy = uasAnyProtected(u);

    RdcuClUnlock(u->Host, tok);
    return busy;
}

/* Deferred or work, no lock held. The front end pins the instance. */
ULONG RdcuUasWakeGeneration(RDCUCL_INST *u, ULONG lun)
{
    RDCUCL_TOKEN tok = RdcuClLock(u->Host);
    ULONG i = uasLunIndex(u, lun);
    ULONG gen = 0;

    if (i < RDCUUAS_MAX_LUNS && u->LunOpen[i] && uasAdmit(u)) {
        gen = u->WakeGeneration[i];
    }
    RdcuClUnlock(u->Host, tok);
    return gen;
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
        if (u->PrivateOptical.Caller == victim && u->PrivateOptical.Acked) {
            queued = (BOOLEAN)(uasPrivateInterrupt(u, RDCUUAS_SRB_ABORTED) != NULL);
            queue = (BOOLEAN)(uasPrivateCutoff(u) && uasWantRecovery(u));
            st = RDCUUAS_SRB_SUCCESS;
        } else if (uasQueueTake(&u->QHead, &u->QTail, victim)) {
            if (u->PrivateOptical.Caller == victim) {
                u->PrivateOptical.Caller = NULL;
            }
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
    if (queue) {
        RdcuClWakeWork(u->Host);
    }
    if (st == 0) {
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
    uasForgetLimit(u);
    queue = (BOOLEAN)(uasRetireMarker(u, i) && uasWantRecovery(u));
    u->OpticalProfile[i] = 0;
    u->OpticalNoConvert[i] = 0;
    u->MediaGeneration[i]++;
    if (u->PrivateOptical.Caller != NULL && u->PrivateOptical.Caller->Lun == lun) {
        req = uasPrivateInterrupt(u, srbStatus);
        if (req != NULL) {
            uasQueuePut(&dHead, &dTail, req);
        }
    }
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
        queue = (BOOLEAN)(uasWantRecovery(u) || queue);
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
                                        UAS_DEADLINE *deadline, ULONG *blockCrc)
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
                                left, FALSE, NULL, blockCrc, deadline);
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

    if (u->InReset || uasAnyProtected(u) ||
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

/* Unit work, no engine lock held. Only the engine's executor can
   enter a lower reset. A queued control holds no unit request count. */
RDCUCL_STATUS RdcuUasQualification(RDCUCL_INST *u, ULONG Generation, RDCUUAS_REQ *ctl)
{
    RDCUCL_TOKEN tok;
    BOOLEAN ok;
    BOOLEAN queue = FALSE;

    if (u == NULL || Generation == 0 || (ctl != NULL && ctl->Complete == NULL)) {
        return RDCUCL_E_PARAM;
    }
    tok = RdcuClLock(u->Host);
    ok = (BOOLEAN)(uasAdmit(u) && !u->Sealed && u->QHead == NULL);
    if (ok && ctl == NULL) {
        ok = (BOOLEAN)(u->ProbeProved && u->ProbeGeneration == Generation &&
                       u->ProbeRestoreGen == u->RestoreGen && uasQuiescentLocked(u));
        if (ok) {
            u->ProbeGeneration = 0;
            u->ProbeProved = FALSE;
        }
    } else if (ok) {
        ok = (BOOLEAN)(u->ProbeGeneration == 0 && u->RHead == NULL && u->LHead == NULL);
        if (ok) {
            u->ProbeGeneration = Generation;
            ctl->SrbStatus = RDCUUAS_SRB_PENDING;
            ctl->Flags = 0;
            UasZero(&ctl->Timing, sizeof(ctl->Timing));
            UasZero(&ctl->Proof, sizeof(ctl->Proof));
            ctl->Core[0] = NULL;
            ctl->Core[1] = NULL;
            ctl->Core[2] = NULL;
            ctl->Core[3] = (PVOID)&uasAskQualification;
            uasQueuePut(&u->RHead, &u->RTail, ctl);
            queue = uasWantRecovery(u);
        }
    }
    RdcuClUnlock(u->Host, tok);
    if (queue) {
        RdcuClWakeWork(u->Host);
    }
    return ok ? RDCUCL_OK : RDCUCL_E_REFUSED;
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

/* Context: work, no lock held on entry. Unlike normal Suspend, the
   forced-power cutoff leaves no time for drain, flush or identity I/O. */
void RdcuUasSealDispatch(RDCUCL_INST *u)
{
    RDCUCL_TOKEN tok = RdcuClLock(u->Host);

    if (u->Holding && u->OpticalRundown && uasAdmit(u) && uasQuiescentLocked(u)) {
        u->Sealed = TRUE;
    }
    RdcuClUnlock(u->Host, tok);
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
                                  UAS_DEADLINE *deadline, ULONG *blockCrc)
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
                                    &scsi, sense, &senseLength, deadline, blockCrc);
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

/* Work context. Check Device Identification descriptor boundaries
   (SPC-4 section 7.8). An empty page has no designator. */
static BOOLEAN uasIdDesignatorsComplete(const UCHAR *buf, ULONG length)
{
    while (length != 0) {
        if (length < 4 || buf[3] > length - 4) {
            return FALSE;
        }
        length -= 4 + buf[3];
        buf += 4 + buf[3];
    }
    return TRUE;
}

/* Work context. Read an advertised VPD page whole or fail. Zero-length
   pages are represented by a successful read of an empty payload. */
static BOOLEAN uasIdPage(RDCUCL_INST *u, ULONG lun, UCHAR page, PUCHAR buf,
                         UAS_LUN_ID *id, UAS_DEADLINE *deadline)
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
    if (uasIdCommand(u, lun, cdb, 6, buf, UAS_ID_PAGE_BYTES, &got, id, &cls,
                     deadline, NULL) != RDCUCL_OK ||
        got < 4 || buf[1] != page) {
        return FALSE;
    }
    /* SPC-4 section 7.8 reserves byte 2 on the Unit Serial Number page. */
    n = buf[3];
    if (page == 0x83) {
        n |= (ULONG)buf[2] << 8;
    }
    if (n > got - 4 || n > sizeof(id->Serial) ||
        (page == 0x83 && !uasIdDesignatorsComplete(buf + 4, n))) {
        return FALSE;
    }
    UasCopy(id->Serial, buf + 4, n);
    id->SerialLength = n;
    return TRUE;
}

/* Work context. Page 80h's zero-length, all-space and all-NUL serials
   are absent (record 0078). */
static BOOLEAN uasIdHasUnitSerial(const UAS_LUN_ID *id)
{
    ULONG i;
    BOOLEAN spaces;
    BOOLEAN zeros;

    spaces = TRUE;
    zeros = TRUE;
    for (i = 0; i < id->SerialLength; i++) {
        if (id->Serial[i] != ' ') {
            spaces = FALSE;
        }
        if (id->Serial[i] != 0) {
            zeros = FALSE;
        }
    }
    return (BOOLEAN)(!spaces && !zeros);
}

/* USB serial evidence shared by the LUNs in one power phase. */
typedef struct _UAS_USB_ID {
    BOOLEAN Tried;
    ULONG Length;
    UCHAR Serial[UAS_ID_SERIAL_MAX];
} UAS_USB_ID;

/* Work context. USB 2.0 sections 9.4.3 and 9.6.7. A short or malformed
   string cannot establish an identity or a usable language table. */
static RDCUCL_STATUS uasIdString(RDCUCL_INST *u, UCHAR index, ULONG lang,
                                 PUCHAR buf, ULONG room, UAS_DEADLINE *deadline)
{
    UCHAR setup[8];
    ULONG left;
    ULONG got;
    RDCUCL_STATUS status;

    left = uasDeadlineLeft(deadline);
    if (left == 0) {
        return RDCUCL_E_TIMEOUT;
    }
    setup[0] = 0x80;
    setup[1] = 0x06;
    setup[2] = index;
    setup[3] = 0x03;
    setup[4] = (UCHAR)lang;
    setup[5] = (UCHAR)(lang >> 8);
    setup[6] = (UCHAR)room;
    setup[7] = 0;
    status = RdcuClDevControl(u->Dev, setup, buf, room, left, &got);
    if (status != RDCUCL_OK) {
        return status;
    }
    if (got < 4 || buf[1] != 0x03 || buf[0] < 4 ||
        (buf[0] & 1) != 0 || buf[0] > got || buf[0] > room) {
        return RDCUCL_E_IO;
    }
    return RDCUCL_OK;
}

/* Work context, no class lock held. Cache success or failure for this
   phase. USB 2.0 section 9.6.1 gives iSerialNumber at byte 16. */
static void uasReadUsbId(RDCUCL_INST *u, UAS_USB_ID *usb, PUCHAR buf,
                         UAS_DEADLINE *deadline)
{
    RDCUCL_DEV_INFO info;
    RDCUCL_STATUS status;
    ULONG max, room, lang;
    UCHAR index;

    if (usb->Tried) {
        return;
    }
    usb->Tried = TRUE;
    if (RdcuClDevInfo(u->Dev, &info) != RDCUCL_OK || info.Device[16] == 0) {
        return;
    }
    index = info.Device[16];
    room = UAS_ID_PAGE_BYTES;
    if (RdcuClDevQuery(u->Dev, RDCUCL_Q_MAX_CONTROL, &max) == RDCUCL_OK &&
        max < room) {
        room = max;
    }
    if (room < 4) {
        return;
    }
    status = uasIdString(u, 0, 0, buf, room, deadline);
    if (status == RDCUCL_OK) {
        lang = (ULONG)buf[2] | ((ULONG)buf[3] << 8);
    } else if (status == RDCUCL_E_STALL) {
        lang = 0x0409;
    } else {
        return;
    }
    if (uasIdString(u, index, lang, buf, room, deadline) == RDCUCL_OK) {
        usb->Length = buf[0] - 2;
        UasCopy(usb->Serial, buf + 2, usb->Length);
    }
}

/* Work context, no class lock held. Normalize READ CAPACITY (10)/(16)
   as last LBA followed by block length (SBC-3 sections 5.15 and 5.16).
   After power loss a drive may need time or an explicit start to be ready.
   Capture leaves a drive stopped if the disk class already stopped it. */
static void uasReadCapacityId(RDCUCL_INST *u, ULONG lun, UAS_LUN_ID *id,
                              PUCHAR buf, BOOLEAN wake, UAS_DEADLINE *deadline)
{
    UCHAR cdb[16];
    RDCUCL_TOKEN tok;
    ULONG got, cls;
    BOOLEAN started;

    started = FALSE;
    for (;;) {
        UasZero(cdb, sizeof(cdb));
        cdb[0] = 0x25;                      /* READ CAPACITY (10) */
        if (uasIdCommand(u, lun, cdb, 10, buf, 8, &got, id, &cls,
                         deadline, NULL) == RDCUCL_OK) {
            break;
        }
        if (cls == UAS_SENSE_NO_MEDIUM) {
            id->CapState = UAS_ID_CAP_NO_MEDIUM;
            return;
        }
        if (!wake || cls != UAS_SENSE_BECOMING ||
            uasDeadlineLeft(deadline) < UAS_POWER_READY_MS) {
            return;
        }
        if (!started) {
            UasZero(cdb, sizeof(cdb));
            cdb[0] = 0x1B;                  /* START STOP UNIT: start, no eject */
            cdb[4] = 0x01;
            (void)uasIdCommand(u, lun, cdb, 6, NULL, 0, &got, id, &cls,
                               deadline, NULL);
            started = TRUE;
            if (uasDeadlineLeft(deadline) < UAS_POWER_READY_MS) {
                return;
            }
        }
        if (RdcuClSleep(u->Host, UAS_POWER_READY_MS) == RDCUCL_WAIT_CANCELLED) {
            tok = RdcuClLock(u->Host);
            u->Stopping = TRUE;
            RdcuClUnlock(u->Host, tok);
            return;
        }
    }
    if (got < 8) {
        return;
    }
    if (buf[0] == 0xFF && buf[1] == 0xFF &&
        buf[2] == 0xFF && buf[3] == 0xFF) {
        cdb[0] = 0x9E;
        cdb[1] = 0x10;
        cdb[13] = 32;
        if (uasIdCommand(u, lun, cdb, 16, buf, 32, &got, id, &cls,
                         deadline, NULL) != RDCUCL_OK || got < 12) {
            return;
        }
        UasCopy(id->Cap, buf, 12);
    } else {
        UasCopy(id->Cap + 4, buf, 8);
    }
    id->CapState = UAS_ID_CAP_VALID;
}

/* Work context, no class lock held. READ (10) of one block at LBA 0
   (SBC-3 section 5.9). Hash only a complete transfer. */
static void uasReadBlockId(RDCUCL_INST *u, ULONG lun, UAS_LUN_ID *id,
                           UAS_DEADLINE *deadline)
{
    UCHAR cdb[10];
    ULONG length, got, cls;

    length = ((ULONG)id->Cap[8] << 24) | ((ULONG)id->Cap[9] << 16) |
             ((ULONG)id->Cap[10] << 8) | id->Cap[11];
    if (length == 0 || length > UAS_ID_BLOCK_MAX) {
        return;
    }
    UasZero(cdb, sizeof(cdb));
    cdb[0] = 0x28;
    cdb[8] = 1;
    if (uasIdCommand(u, lun, cdb, 10, NULL, length, &got, id, &cls,
                     deadline, &id->BlockCrc) == RDCUCL_OK && got == length) {
        id->BlockCrcValid = 1;
    }
}

/* Work context, no class lock held. The caller starts a fresh record,
   including any medium change already seen by its flush. */
static void uasReadId(RDCUCL_INST *u, ULONG lun, UAS_LUN_ID *id,
                      UAS_USB_ID *usb, BOOLEAN wake, UAS_DEADLINE *deadline)
{
    UCHAR cdb[6];
    PUCHAR buf;
    ULONG got, cls, has80, has83;

    buf = (PUCHAR)RdcuClMemAlloc(UAS_ID_PAGE_BYTES);
    if (buf == NULL) {
        return;
    }
    UasZero(cdb, sizeof(cdb));
    cdb[0] = 0x12;                          /* INQUIRY */
    cdb[4] = 36;
    if (uasIdCommand(u, lun, cdb, 6, buf, 36, &got, id, &cls,
                     deadline, NULL) != RDCUCL_OK || got < 2) {
        goto done;
    }
    id->Removable = ((buf[1] & 0x80) != 0) ? 1UL : 0UL;

    cdb[1] = 0x01;                          /* EVPD, page 0x00 */
    cdb[4] = (UCHAR)UAS_ID_PAGE_BYTES;
    has80 = 0;
    has83 = 0;
    if (uasIdCommand(u, lun, cdb, 6, buf, UAS_ID_PAGE_BYTES, &got, id, &cls,
                     deadline, NULL) == RDCUCL_OK) {
        if (!UasVpdListComplete(buf, got)) {
            goto done;
        }
        has80 = UasVpdListHas(buf, got, 0x80);
        has83 = UasVpdListHas(buf, got, 0x83);
    } else if (cls != UAS_SENSE_ILLEGAL) {
        goto done;
    }
    if (has80) {
        if (!uasIdPage(u, lun, 0x80, buf, id, deadline)) {
            goto done;
        }
        if (uasIdHasUnitSerial(id)) {
            id->SerialSource = UAS_ID_SERIAL_80;
        }
    }
    if (id->SerialSource == 0 && has83) {
        if (!uasIdPage(u, lun, 0x83, buf, id, deadline)) {
            goto done;
        }
        if (id->SerialLength != 0) {
            id->SerialSource = UAS_ID_SERIAL_83;
        }
    }
    uasReadCapacityId(u, lun, id, buf, wake, deadline);
    if (id->CapState == UAS_ID_CAP_FAILED) {
        goto done;
    }
    if (id->SerialSource == 0) {
        uasReadUsbId(u, usb, buf, deadline);
        if (usb->Length == 0) {
            goto done;
        }
        id->SerialSource = UAS_ID_SERIAL_USB;
        id->SerialLength = usb->Length;
        UasCopy(id->Serial, usb->Serial, usb->Length);
    }
    if (id->CapState == UAS_ID_CAP_VALID) {
        uasReadBlockId(u, lun, id, deadline);
        if (!id->BlockCrcValid) {
            goto done;
        }
    }
    id->Read = 1;

done:
    RdcuClMemFree(buf);
}

/* Lock held. The instance runs: started, not stopping, gone or Dead. */
static BOOLEAN uasRunning(RDCUCL_INST *u)
{
    return (BOOLEAN)(u->Started && !u->Stopping && !u->Gone && !u->Dead);
}

/* Host lock held. The ordinary power hold preserves worker and SRB
   queue entries. An unsent async piece can return its private block. */
static RDCUUAS_REQ *uasPowerWithdrawIos(RDCUCL_INST *u)
{
    RDCUUAS_REQ *head = NULL;
    RDCUUAS_REQ *tail = NULL;
    RDCUUAS_REQ *req, *next;

    for (req = u->QHead; req != NULL; req = next) {
        next = (RDCUUAS_REQ *)req->Core[0];
        if ((req->Flags & RDCUUAS_RF_ASYNC_IOS) != 0) {
            (void)uasQueueTake(&u->QHead, &u->QTail, req);
            uasQueuePut(&head, &tail, req);
        }
    }
    return head;
}

/*
 * The class table's Suspend (UasEngineSleep, 3773-3893, less the bus's
 * resume requests, which are the front end's between the entries: record
 * 0012, section 8; record 0033, section 2.1). The hold, a hold still
 * standing carried on (stacked: its records stay the baseline its check
 * compares with, and this sleep answers no KEEP) with its seal lifted; the
 * drain within UAS_POWER_PHASE_MS, a recovery owed meanwhile run here by
 * a pass of Work, which cannot run beside this entry (record 0012, section
 * 5); each open unit's cache flushed, then its identity read (record
 * 0078) unless stacked; then the proof and the seal in one hold of the lock. Answers
 * RDCUCL_SUSPEND_QUIET with the seal when the drain ended and the proof
 * holds, with RDCUCL_SUSPEND_KEEP for a valid baseline; 0
 * otherwise, and 0 at once, nothing held, when the instance is not running.
 * A cancelled wait (the detach begun) closes admission and answers 0. All
 * of it in the instance's turn (uasSuspend).
 */
static ULONG uasSuspendTurn(RDCUCL_INST *u)
{
    UAS_DEADLINE deadline;
    RDCUUAS_REQ *withdrawn, *req;
    UAS_USB_ID usb;
    UAS_LUN_ID *id;
    UCHAR sense[UAS_ICMD_SENSE];
    ULONG senseLength;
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
    ok = (BOOLEAN)(uasRunning(u) && !uasAnyProtected(u));
    RdcuClUnlock(u->Host, tok);
    if (!ok) {
        return 0;
    }
    uasUnseal(u);
    tok = RdcuClLock(u->Host);
    stacked = u->Holding;
    u->Holding = TRUE;
    withdrawn = uasPowerWithdrawIos(u);
    RdcuClUnlock(u->Host, tok);
    while (withdrawn != NULL) {
        req = withdrawn;
        withdrawn = (RDCUUAS_REQ *)req->Core[0];
        req->Core[0] = NULL;
        uasFailRequest(u, req, RDCUUAS_SRB_ABORTED);
    }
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
    UasZero(&usb, sizeof(usb));
    flushed = 0;
    refused = 0;
    count = ok ? uasLunsHold(u, idx) : 0;
    for (i = 0; ok && i < count; i++) {
        id = &u->Id[idx[i]];
        if (!stacked) {
            UasZero(id, sizeof(*id));
        }
        UasZero(cdb, sizeof(cdb));
        cdb[0] = 0x35;                      /* SYNCHRONIZE CACHE (10) */
        status = uasDeadlineCommand(u, u->Lun[idx[i]], cdb, 10, NULL, 0,
                                    &got, &scsi, sense, &senseLength, &deadline, NULL);
        if (status == RDCUCL_OK) {
            flushed++;
        } else if (status == RDCUCL_E_IO &&
                   scsi == UAS_SCSI_CHECK_CONDITION) {
            refused++;
            if (UasSenseClass(sense, senseLength) == UAS_SENSE_UA_MEDIUM) {
                id->MediumChanged = 1;
            }
        } else {
            /* Timed out (abandoned), failed in transport or cancelled: the
               phase ends. */
            ok = FALSE;
            declare = FALSE;
        }
        if (ok && !stacked) {
            uasReadId(u, u->Lun[idx[i]], id, &usb, FALSE, &deadline);
            if (!UasIdMatch(id, id)) {
                declare = FALSE;
            }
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

/* Work context, no class lock held. Every open unit read again and
   compared with its record; all passing, the records refreshed
   (uasMediumCheck, 3945-3969). */
static BOOLEAN uasMediumCheck(RDCUCL_INST *u, UAS_DEADLINE *deadline)
{
    ULONG idx[RDCUUAS_MAX_LUNS];
    UAS_LUN_ID *now;
    UAS_USB_ID usb;
    BOOLEAN ok;
    ULONG count;
    ULONG i;

    now = (UAS_LUN_ID *)RdcuClMemAlloc(sizeof(UAS_LUN_ID) * RDCUUAS_MAX_LUNS);
    if (now == NULL) {
        return FALSE;
    }
    count = uasLunsHold(u, idx);
    UasZero(&usb, sizeof(usb));
    ok = TRUE;
    for (i = 0; ok && i < count; i++) {
        UasZero(&now[i], sizeof(now[i]));
        uasReadId(u, u->Lun[idx[i]], &now[i], &usb, TRUE, deadline);
        ok = (BOOLEAN)UasIdMatch(&u->Id[idx[i]], &now[i]);
    }
    ok = (BOOLEAN)(ok && uasDeadlineLeft(deadline) != 0);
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
    ULONG i;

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
        if (pass && hint == RDCUCL_RESUME_SAME) {
            for (i = 0; i < u->LunCount; i++) {
                if (u->LunOpen[i]) {
                    uasMarkWake(u, i);
                }
            }
        }
        u->Holding = FALSE;
        u->OpticalRundown = FALSE;
        u->OpticalRundownAbort = FALSE;
        uasOpticalClearDeferred(u);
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
    { "RdcUsbUasFastReset", 0, 0, 1 },
    { "RdcUsbUasMaxCommands", 0, 0, 0xFFFFFFFFUL },
    { "RdcUsbUasFixedTag", 0, 0, 1 },
    { "RdcUsbUasMaxPieceKB", 0, 0, 0xFFFFFFFFUL }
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
