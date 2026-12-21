/*
 * rdcuasif.h - the UAS core's upward interface and its class table: what a
 * host of the UAS core (a WDM front end, rdc-usb-dos's body) calls and is
 * given (design record 0012, section 8; roadmap question 122).
 *
 * The engine is rdcuasxp.c, written here after src/uas/uas_xport.c and the
 * core's part of uas_fdo.c from the xHCI98 3.6.0.0 snapshot, function by
 * function, as mapped in scripts/arrival-uas/uas-engine-map.json
 * (record 0012, section 11; roadmap question 127). It runs over the
 * class-driver contract's lower edge (src/include/rdcuclle.h) and beside
 * edge (rdcuclsv.h), bound by its class table (rdcuclen.h).
 *
 * WHAT THIS STEP CARRIES (record 0012, section 14, step 4, its five
 * sub-steps: streamless, then streamed and the contract recovery, then the
 * device reset, then the power entries, then a drive's own settings). The
 * streamless transport (below SuperSpeed: one command in flight, the
 * shared status read, READ READY and WRITE READY releasing the data
 * phase); the streamed transport (SuperSpeed and faster: the streams
 * opened on the status and data pipes with the declaration, a tag per
 * stream granted, the status read and the data transfer of each command
 * on its tag's stream; fewer than 2 streams, or acknowledgments that
 * disagree, refuse the attach, question 124) and the stream recovery of
 * a contract device (the barrier, the proof, the gated pipes reset, or
 * the device reset); the request queue, tags and
 * their quarantine, the act pattern, the completions, a refused submit,
 * the one-second tick and its timeouts, ABORT TASK and LOGICAL UNIT RESET
 * with their escalation, the held abort and reset requests, the flush, the
 * internal commands of attach (REPORT LUNS, INQUIRY), attach and a detach;
 * the device reset (section 4.7: every command ended BUS_RESET, the pipes
 * cancelled, RdcuClDevReset with the reset entries of the class table,
 * which select the alternate, open the pipes and the streams again and
 * release the quarantine, then on a contract device the recovery phase),
 * the cycle a failed reset owes, the give-up, a reset asked by a peer
 * function of the device, and the close and opening of one logical unit
 * (section 5: the close's recovery inline); and the power entries
 * (record 0033: Suspend, the hold, the drain, each unit's identity read
 * and its cache flushed, answering QUIET and KEEP; Resume, the hold
 * released, or the identities checked, or the instance ended) with the
 * hold of one logical unit's queue (RdcuUasHoldLun, RdcuUasReleaseLun) and
 * the instance's turn, which serialises a close of a unit on a host's own
 * thread with Work, Suspend and Resume (RdcuUasCloseLun); and a drive's
 * own settings (record 0012, sections 2 and 11, class D), read at Attach
 * from the class table's Settings: RdcUsbUasNoAtaPassThrough (ATA
 * PASS-THROUGH (12) and (16) answered with no device contact, CHECK
 * CONDITION, INVALID FIELD IN CDB) and RdcUsbUasFastReset (an answered
 * ABORT TASK arming the device reset for the next timeout before any
 * command ends GOOD, and a command whose final IU is in waiting at most
 * 5 s for its data transfer's cancel), with the drive's own refusals of
 * ATA PASS-THROUGH (INVALID COMMAND OPERATION CODE) replayed for its unit
 * until the unit is opened again. The map holds nothing pending. A transfer
 * completed RDCUCL_E_KEPT is never built again, its request answered
 * RDCUUAS_SRB_KEPT and its tag held, and the instance's memory is not
 * freed; a device reset then finds the transfer kept and ends the
 * instance (RdcuClDevReset answers RDCUCL_E_KEPT, the port not reset).
 * A provisional keep (record 0086) retains the request until the last
 * lower handback, then completes it with a failure and zero bytes.
 * Inside Attach no reset is asked: a reset owed there ends the instance
 * and fails the attach (roadmap question 644).
 *
 * Contexts are rdcuclle.h's words. "Lock not held" names the instance's
 * own lock (cls_lock), which the core takes; a host calls nothing here
 * with it held.
 *
 * C89, ASCII.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUASIF_H
#define RDCUASIF_H

#include "rdcuclen.h"
#include "rdcuasiu.h"
#include "rdcustim.h"

#define RDCUUAS_SET_MAX_COMMANDS  2UL
#define RDCUUAS_SET_FIXED_TAG     3UL
#define RDCUUAS_SET_MAX_PIECE_KB  4UL

/* The class table: the settings (below), Attach, Detach, Work (the
   requests answered with no device contact completed, then the recovery
   worker), Deferred (the one-second tick), the three reset entries and the
   power entries (rdcuclen.h, record 0033).

   Settings, by index (RdcuClConfigGet), each per drive, 0 or 1, default
   0, read once inside Attach (a value outside 0 to 1, or one the host
   cannot give, reads as 0): 0, RdcUsbUasNoAtaPassThrough; 1,
   RdcUsbUasFastReset (record 0012, section 11; roadmap question 129).
   The field settings (record 0087) also default to 0. The engine
   reads command depth and fixed tag at Attach; the WDM size policy
   reads the own-IOS piece limit before Attach.

   Suspend: the engine's hold (the pump starts only the engine's own
   commands), the drain within 30 s (a recovery owed meanwhile run inside
   the entry, no action of it begun once the 30 s have run out, one begun
   running to its own bound, the rest left to Work), each open unit's
   identity read (not again under a hold that
   still stands) and its cache flushed (SYNCHRONIZE CACHE (10)). It answers
   RDCUCL_SUSPEND_QUIET when the drain ended and, in one hold of the lock
   with the seal, nothing of the engine's is in flight or owed and no reset
   of the device runs: from then until Resume, Detach or a later Suspend
   nothing reaches the device (no command started, no recovery run; a
   request held meanwhile waits; a peer function's reset of the device
   meanwhile finds the restore refused, which ends the instance, the cycle
   owed for after Resume).
   With it RDCUCL_SUSPEND_KEEP when the hold is not a stacked one, every
   identity is one the check could pass, every flush was answered and the
   30 s have not run out. 0 otherwise, the instance not running included.
   The hold stands whatever the answer, until Resume.

   Resume: SAME, the hold released; KEPT, every open unit's identity read
   again and compared with the one recorded, all passing, released (the
   records refreshed); LOST, any other hint, or a check that failed: the
   instance ended as a failed reset ends it (every command and request
   ended NO_DEVICE, the cycle owed). RDCUCL_OK when the instance runs on,
   RDCUCL_E_GONE otherwise. */
extern const RDCUCL_CLASS RdcuUasClass;

/* Work context, lock not held, with the class table Attach lifetime rules.
 * Pass a successful, unmodified UasAlternate result and the host's current
 * generation (zero if departed). The host pins the configuration and
 * serializes attach admission with departure and configuration changes. */
RDCUCL_STATUS RdcuUasAttachAlternate(RDCUCL_HOST *host, RDCUCL_DEV *dev,
                                     const UAS_ALTERNATE *alternate,
                                     ULONG generation, RDCUCL_INST **inst);

#define RDCUUAS_MAX_LUNS        8       /* xHCI98's UAS_MAX_LUNS */
#define RDCUUAS_INQUIRY_LENGTH  36      /* xHCI98's UAS_INQUIRY_LENGTH */
#define RDCUUAS_COMMAND_MAX     0x200000UL
#define RDCUUAS_CDB_MAX         16      /* a COMMAND IU's CDB, rdcuasiu.h */

/*
 * The answer's status: the SRB numbers of Windows's srb.h (as the NT 4.0
 * DDK has them), which UasSrbStatus already folds to (rdcuasiu.h), so that
 * a WDM front end passes them through and a later merge with the storage
 * kinds' request is a rename (record 0012, question 122).
 * RDCUUAS_SRB_AUTOSENSE_VALID is a bit beside the status: sense came.
 */
#define RDCUUAS_SRB_PENDING         0x00UL
#define RDCUUAS_SRB_SUCCESS         0x01UL
#define RDCUUAS_SRB_ABORTED         0x02UL
#define RDCUUAS_SRB_ABORT_FAILED    0x03UL
#define RDCUUAS_SRB_ERROR           0x04UL
#define RDCUUAS_SRB_BUSY            0x05UL
#define RDCUUAS_SRB_INVALID_REQUEST 0x06UL
#define RDCUUAS_SRB_NO_DEVICE       0x08UL
#define RDCUUAS_SRB_TIMEOUT         0x09UL
#define RDCUUAS_SRB_BUS_RESET       0x0EUL
#define RDCUUAS_SRB_DATA_OVERRUN    0x12UL
#define RDCUUAS_SRB_REQUEST_FLUSHED 0x16UL
#define RDCUUAS_SRB_INVALID_LUN     0x20UL
#define RDCUUAS_SRB_AUTOSENSE_VALID 0x80UL
/* This core's own, beside srb.h's, in the range srb.h leaves to a port
   driver's own use (38h to 3Fh): the request ended, but a transfer of it
   was kept by the layer below (rdcuclle.h, the drain rule), so its buffer
   stays the layer below's for the rest of the run and the host neither
   frees nor reuses it (record 0012, section 7; roadmap question 126). */
#define RDCUUAS_SRB_KEPT            0x38UL
#define RDCUUAS_SRB_STATUS(s)       ((s) & 0x3FUL)

/* What a request asks beside its command. */
#define RDCUUAS_RF_NO_SENSE     0x00000001UL    /* no sense copied: SRB_FLAGS_DISABLE_AUTOSENSE */
#define RDCUUAS_RF_PAST_HOLD    0x00000002UL    /* started while its unit is held: SRB_FLAGS_BYPASS_LOCKED_QUEUE */
#define RDCUUAS_RF_PROGRAM      0x00000004UL    /* a program's pass-through or SMART: the failure ring's origin alone (record 0037, section 17.3) */

#define RDCUUAS_RF_ASYNC_IOS    0x00000080UL    /* withdraw unsent async pieces on suspend */
#define RDCUUAS_RF_PAGING       0x00000040UL    /* native NT paging request */
#define RDCUUAS_RF_NT_OPTICAL   0x00000020UL    /* validated NT optical SCSI ingress */
#define RDCUUAS_RF_PROBE        0x00000010UL    /* Timing supplies the private probe gate */
#define RDCUUAS_RF_TIMED        0x00000008UL    /* Timing supplies the own-IOS scope */

/* The completion: runs once for every accepted request, outside the lock,
   in deferred or work context, never inside the RdcuUasSubmit that
   accepted it (RdcuUasAbort and RdcuUasFlush may complete requests
   inside themselves, in work context, as each says). */
#ifdef RDCU_IOS_PERF
#include "rdcuiotr.h"
#endif
typedef struct RdcuUasReq RDCUUAS_REQ;
typedef void (*RDCUUAS_DONE)(RDCUUAS_REQ *req);

/*
 * One request: a CDB with its data buffer, its direction and its
 * timeout. The host owns the storage; from an accepted call until its
 * Complete starts the request and its buffers are the core's.
 *
 * The host fills: Lun (a number of RdcuUasLunInfo's list), Cdb and
 * CdbLength (1 to 16), Buffer and Length (Length 0: no data phase),
 * Direction (UAS_DIR_IN or UAS_DIR_OUT for a data phase; UAS_DIR_NONE
 * there takes the CDB's own, UasCdbDataDirection), Attribute (UAS_TASK_*),
 * TimeoutS (seconds; 0 is 30, UAS_DEFAULT_TIMEOUT), Flags, Sense and
 * SenseRoom (up to UAS_SENSE_MAX, 252; Sense NULL with SenseRoom 0 when
 * none is wanted), Complete, Context. With RDCUUAS_RF_TIMED the host
 * fills Timing for the own-IOS scope. With RDCUUAS_RF_PROBE it fills
 * Timing.ProbeGeneration and Timing.DeadlineMs for the private probe.
 *
 * The core fills, before Complete: SrbStatus, ScsiStatus, SenseLength
 * (sense bytes copied, with RDCUUAS_SRB_AUTOSENSE_VALID), Transferred.
 * RdcuUasSubmit clears Proof before checking admission. At completion,
 * Proof contains the evidence the core could establish for a scoped
 * request. Core[] is the core's alone while it holds the request.
 */
struct RdcuUasReq {
#ifdef RDCU_IOS_PERF
    RDCU_IOT_ROUTE  PerfRoute;
    int             PerfTrack;
#endif
    ULONG           Lun;
    UCHAR           Cdb[RDCUUAS_CDB_MAX];
    ULONG           CdbLength;
    PVOID           Buffer;
    ULONG           Length;
    ULONG           Direction;
    ULONG           Attribute;
    ULONG           TimeoutS;
    RDCUST_TIMING   Timing;        /* with RDCUUAS_RF_TIMED */
    RDCUST_PROOF    Proof;         /* answered for a scoped request */
    ULONG           Flags;          /* RDCUUAS_RF_* */
    UCHAR          *Sense;
    ULONG           SenseRoom;
    RDCUUAS_DONE    Complete;
    PVOID           Context;        /* the host's */

    ULONG           SrbStatus;      /* RDCUUAS_SRB_*, with the AUTOSENSE_VALID bit */
    ULONG           ScsiStatus;
    ULONG           SenseLength;
    ULONG           Transferred;

    PVOID           Core[4];        /* the core's, while it holds the request */
    ULONG           ReserveAcceptedMs;
    ULONG           ReserveRetryMs;
    ULONG           ReserveDelayMs;
    ULONG           ReserveGeneration;
};

/*
 * Queues a request; it completes later. RDCUCL_OK: accepted, Complete runs
 * once. RDCUCL_E_PARAM: a field outside its bounds (a CDB length, a
 * direction, a Length above RdcuUasMaxTransfer's, a logical unit not
 * listed), nothing done. RDCUCL_E_TIMEOUT: scoped admission expired,
 * nothing submitted. RDCUCL_E_GONE: the instance takes no request
 * (detached, gone, or ended as a failed reset ends it), or the unit is
 * closed (RdcuUasCloseLun), nothing done.
 * An ATA PASS-THROUGH (operation code 85h or A1h) for a drive whose
 * RdcUsbUasNoAtaPassThrough is 1, or one whose operation code the drive
 * has answered INVALID COMMAND OPERATION CODE on this unit since it was
 * opened (at Attach or by RdcuUasOpenLun), is accepted and reaches no
 * device, whatever the unit's hold: the next pass of Work completes it
 * ERROR, ScsiStatus CHECK CONDITION, nothing moved, with the sense of
 * ILLEGAL REQUEST, INVALID FIELD IN CDB (the setting) or INVALID COMMAND
 * OPERATION CODE (the replay) as the request allows sense (AUTOSENSE_VALID
 * then). Until then it is the core's as any accepted request: a close of
 * its unit or the detach fails it with their status, a flush leaves it
 * (it is not queued for the device) and an abort of it answers
 * ABORT_FAILED, it being answered already.
 * Context: deferred, work; lock not held. Never waits.
 */
RDCUCL_STATUS RdcuUasSubmit(RDCUCL_INST *inst, RDCUUAS_REQ *req);

/* Work, no lock held. With a non-NULL control, RDCUCL_OK queues
   recovery and transfers ownership until Complete supplies the result.
   With NULL, RDCUCL_OK releases the same, proved generation.
   RDCUCL_E_PARAM means invalid input. RDCUCL_E_REFUSED means the
   current gate or device state refused the request. On either error
   the caller retains any control and the gate is unchanged. */
RDCUCL_STATUS RdcuUasQualification(RDCUCL_INST *u, ULONG Generation, RDCUUAS_REQ *Control);

/* NT optical teardown/power entries. Context: work; no lock held on
   entry. The instance remains owned by the host for each call. */
void RdcuUasDepart(RDCUCL_INST *inst);
void RdcuUasHoldDispatch(RDCUCL_INST *inst);
/* Seal a drained forced-power hold without further I/O or a KEEP proof. */
void RdcuUasSealDispatch(RDCUCL_INST *inst);

/* Context: deferred or work. Lock: the core acquires its instance lock. */
BOOLEAN RdcuUasOpticalBusy(RDCUCL_INST *inst);

/* Deferred or work, lock not held. Read the unconfirmed-readiness
   generation of an open LUN; zero means no generation is pending. */
ULONG RdcuUasWakeGeneration(RDCUCL_INST *inst, ULONG lun);

/*
 * Asks for one accepted request to be aborted (xHCI98's
 * SRB_FUNCTION_ABORT_COMMAND): ctl is a request of the host's that carries
 * the outcome, its own CDB unused, completed once with SrbStatus SUCCESS
 * when the victim was ended ABORTED (by ABORT TASK, or still queued) and
 * ABORT_FAILED when it had already completed or the abort failed. A victim
 * still queued completes ABORTED inside this call, and ctl with it; so
 * does ctl when the victim is not the core's; a victim in flight is taken
 * up by the recovery worker (Work), which completes ctl. While ctl is held
 * its Lun is the victim's unit, set by this call, so the close of that
 * unit completes it (RdcuUasCloseLun).
 * Context: work; lock not held. Never waits (the waits are Work's).
 */
RDCUCL_STATUS RdcuUasAbort(RDCUCL_INST *inst, RDCUUAS_REQ *victim,
                           RDCUUAS_REQ *ctl);

/*
 * Asks for a LOGICAL UNIT RESET of ctl->Lun (xHCI98's
 * SRB_FUNCTION_RESET_LOGICAL_UNIT and _RESET_DEVICE), held for the
 * recovery worker and completed with its outcome: SUCCESS, the unit's
 * commands ended BUS_RESET; ERROR otherwise.
 * Context: work; lock not held. Never waits.
 */
RDCUCL_STATUS RdcuUasResetLun(RDCUCL_INST *inst, RDCUUAS_REQ *ctl);

/*
 * Asks for a reset of the device (xHCI98's SRB_FUNCTION_RESET_BUS), held
 * for the recovery worker as RdcuUasResetLun is, ctl->Lun naming the unit
 * that asked: every command ended BUS_RESET, the port reset and the
 * device restored (record 0012, section 4.7). ctl completes SUCCESS when
 * the device is back, ERROR otherwise (the instance then ended as a failed
 * reset ends it).
 * Context: work; lock not held. Never waits.
 */
RDCUCL_STATUS RdcuUasResetDevice(RDCUCL_INST *inst, RDCUUAS_REQ *ctl);

/*
 * Every request of the logical unit still queued completed
 * REQUEST_FLUSHED, in the caller's context, before it returns
 * (xHCI98's SRB_FUNCTION_FLUSH_QUEUE).
 * Context: work; lock not held. Never waits.
 */
RDCUCL_STATUS RdcuUasFlush(RDCUCL_INST *inst, ULONG lun);

/*
 * The hold of one logical unit's queue (xHCI98's SRB_FUNCTION_LOCK_QUEUE
 * and _UNLOCK_QUEUE, a class driver's power sequencing; record 0012,
 * section 8). RdcuUasHoldLun: from its return no request of the unit is
 * started unless it carries RDCUUAS_RF_PAST_HOLD, those accepted before
 * the call included: they stay queued, in order, and a request past the
 * hold starts ahead of them. Requests already started run on. A flush, a
 * close or an abort of a held request ends it as it ends any queued one.
 * RdcuUasReleaseLun: the hold lifted and the held requests started as the
 * queue allows (UasEngineUnlockQueue). The close of the unit
 * (RdcuUasCloseLun) lifts its hold when it returns. Neither call counts:
 * a second hold is the same hold, one release lifts it.
 * RDCUCL_E_PARAM: a unit not listed, nothing done.
 * Context: deferred, work; lock not held. Never waits.
 */
RDCUCL_STATUS RdcuUasHoldLun(RDCUCL_INST *inst, ULONG lun);
RDCUCL_STATUS RdcuUasReleaseLun(RDCUCL_INST *inst, ULONG lun);

/*
 * The admission of one logical unit (xHCI98's UasEngineOpenLun and
 * UasEngineCloseLun). Every unit listed is open from Attach, so a host
 * with no start of a unit of its own needs neither call (roadmap question
 * 645); a WDM front end closes a unit at its device's stop or removal and
 * opens it again at its start.
 *
 * RdcuUasCloseLun: admission closed (RdcuUasSubmit then answers
 * RDCUCL_E_GONE for the unit); the unit's queued requests, those answered
 * with no device contact not yet completed (RdcuUasSubmit), and its held
 * abort and reset requests completed with srbStatus (not
 * RDCUUAS_SRB_PENDING) inside the call; its commands in flight ended by the device first (ABORT
 * TASK, escalating to LOGICAL UNIT RESET and to the device reset), done
 * inline in this call and not by Work: ended with srbStatus after an
 * answered ABORT TASK, RDCUUAS_SRB_BUS_RESET after a reset, and
 * RDCUUAS_SRB_KEPT where a transfer was kept; or, the device not reachable,
 * ended at once with srbStatus, their tags held. It returns once
 * every request of the unit has completed, or when the detach has begun
 * (record 0012, section 5; roadmap question 646). RDCUCL_E_PARAM: a unit
 * not listed, or srbStatus PENDING, nothing done.
 * RdcuUasOpenLun: admission opened again and the drive's refusals of ATA
 * PASS-THROUGH recorded for the unit forgotten (RdcuUasSubmit);
 * RDCUCL_E_GONE when the instance takes no request, nothing done,
 * RDCUCL_E_PARAM for a unit not listed.
 * Context: work; lock not held. RdcuUasCloseLun may wait; RdcuUasOpenLun
 * never waits.
 *
 * Which thread: RdcuUasCloseLun may be called on a thread of the host's
 * own (a WDM front end's stop or removal of a unit) while the host's
 * executor runs the class table's entries. The core serialises it with
 * Work, Suspend and Resume itself: each of the four takes the instance's
 * turn before it reaches the device (a synchronization event of the
 * beside edge) and gives it back after, so a close that comes while a pass
 * of Work runs waits for that pass, and Work waits for the close's
 * recovery, never for its wait on the unit's completions; two closes take
 * it in turn. A host whose calls all run on one executor never finds the
 * turn taken. A close called once the host has begun the detach reaches
 * nothing (the turn's wait answers cancelled): it closes the unit's
 * admission, fails its queued requests and returns, Detach ending the
 * rest. None is called before Attach has returned or after Detach, and a
 * close running on a thread of the host's own when the detach begins has
 * returned before Detach is entered, as a Deferred has (rdcuclen.h): its
 * waits answer cancelled from that moment, so the host's wait for it is
 * short.
 */
RDCUCL_STATUS RdcuUasOpenLun(RDCUCL_INST *inst, ULONG lun);
RDCUCL_STATUS RdcuUasCloseLun(RDCUCL_INST *inst, ULONG lun, ULONG srbStatus);

/* The logical units found at attach (REPORT LUNS, then INQUIRY with a
   peripheral qualifier of 0), and the largest command in bytes (record
   0012, section 4.1, item 6). Context: deferred, work; lock not held. */
typedef struct RdcuUasLunInfo {
    ULONG           Count;
    ULONG           Lun[RDCUUAS_MAX_LUNS];
    UCHAR           Inquiry[RDCUUAS_MAX_LUNS][RDCUUAS_INQUIRY_LENGTH];
    ULONG           MaxTransfer;
    BOOLEAN         Streamed;       /* the transport: FALSE streamless */
    UCHAR           Reserved[3];
} RDCUUAS_LUN_INFO;

void RdcuUasLunInfo(RDCUCL_INST *inst, RDCUUAS_LUN_INFO *info);

/* The counters, copied under the lock (xHCI98's Counters, UAS_CTR_* slots
   below), and what the instance's state is. Context: deferred, work; lock
   not held. */
#define RDCUUAS_CTR_COMMANDS    0
#define RDCUUAS_CTR_SENSE       1
#define RDCUUAS_CTR_PROTOCOL    2
#define RDCUUAS_CTR_TIMEOUTS    3
#define RDCUUAS_CTR_ABORTS      4
#define RDCUUAS_CTR_LUN_RESETS  5
#define RDCUUAS_CTR_PORT_RESETS 6
#define RDCUUAS_CTR_BUSY        7
#define RDCUUAS_CTRS            8

/* The stream counters (xHCI98's StreamCounters, UAS_SCTR_*, uas.h
   423-427, with the controller's restriction beside them, which record
   0012, section 6, has counted): the gated pipes reset by the stream
   recovery, the stream recoveries given to the device reset, the UNIT
   ATTENTIONs read past by the recovery phase (the device reset's
   sub-step), the streams opens at which the controller stated the
   restriction. */
#define RDCUUAS_SCTR_RECYCLES   0
#define RDCUUAS_SCTR_RESETS     1
#define RDCUUAS_SCTR_ATTENTIONS 2
#define RDCUUAS_SCTR_FLAGGED    3
#define RDCUUAS_SCTRS           4

/* The telemetry's buckets: UAS_TELE_BUCKETS and UAS_TELE_DEPTHS (rdcuasdc.h). */
#define RDCUUAS_TELE_BUCKETS    9
#define RDCUUAS_TELE_DEPTHS     6

typedef struct RdcuUasStats {
    ULONG           Counters[RDCUUAS_CTRS];
    ULONG           StreamCounters[RDCUUAS_SCTRS];
    ULONG           Quarantined;    /* bit (tag - 1): a tag held */
    ULONG           TagsInUse;
    BOOLEAN         Dead;           /* ended as a failed reset ends it */
    BOOLEAN         Gone;
    BOOLEAN         StreamContract; /* every stream pipe acknowledged at the open */
    BOOLEAN         StreamOwed;     /* the stream recovery owed: the queue held */
    ULONG           Flushed;        /* the last Suspend's flushes answered GOOD */
    ULONG           FlushRefused;   /* and answered CHECK CONDITION (record 0033, section 2.1) */
    BOOLEAN         Holding;        /* a Suspend's hold stands, until Resume */
    BOOLEAN         Sealed;         /* and its QUIET answer's seal */
    BOOLEAN         NoAtaPassThrough;   /* the settings as Attach read them */
    BOOLEAN         FastReset;
    ULONG           AtaRefused;     /* bits 2i and 2i+1: the drive's refusals of ATA PASS-THROUGH (12)
                                       and (16) on the unit at place i of RdcuUasLunInfo's list, two
                                       bits a unit as xHCI98's failure record packs its units'
                                       (uas_xport.c 1324-1330), for the front end's record */
    BOOLEAN         FastArmed;      /* an answered ABORT TASK has armed the faster reset */
    BOOLEAN         Streamed;       /* the transport: FALSE streamless */
    UCHAR           Reserved[2];
    /* The telemetry's counts (xHCI98's uasTeleCount, uas_xport.c 911-925;
       record 0037, section 17.4): each command counted as it starts, by the
       commands in flight with it and by its data length */
    ULONG           CommandBytes;   /* the largest command (RdcuUasLunInfo's MaxTransfer) */
    ULONG           QueueDepth;     /* commands in flight at most */
    ULONG           Active;         /* commands in flight now */
    ULONG           ActiveMax;      /* ... at most, since Attach */
    ULONG           DataCommands;   /* commands started with a data phase */
    ULONG           DataLo;         /* their data lengths' sum, 64 bits */
    ULONG           DataHi;
    ULONG           LengthMax;      /* the longest */
    ULONG           Hist[RDCUUAS_TELE_BUCKETS];     /* by data length, UasTeleBucket */
    ULONG           DepthHist[RDCUUAS_TELE_DEPTHS]; /* by commands in flight, UasTeleDepthBucket */
} RDCUUAS_STATS;

void RdcuUasStats(RDCUCL_INST *inst, RDCUUAS_STATS *stats);

/*
 * The last RDCUUAS_FAIL_RECORDS commands that did not end GOOD, and the answers
 * given with no device contact (record 0037, section 17.3; xHCI98's ring,
 * uas_xport.c 610-720), in the core's form: the front end packs them for
 * its bus. Count is how many were noted since Attach; entry n % RDCUUAS_FAIL_RECORDS
 * holds the n-th (from 0), the oldest overwritten. Event and origin are
 * xHCI98's numbers; Tag 0, SlotState 0 and Xfers 0 where no command slot
 * was involved; SrbStatus without its flag bits; Sense the first
 * SenseLength bytes of the sense the request received (none without
 * RDCUUAS_SRB_AUTOSENSE_VALID), or of the answer's own for events 5 and 9;
 * TimeoutS the request's own (0 for events 5 and 9); Length the command's
 * data length; At the instance's seconds since Attach.
 * Context: deferred, work; lock not held.
 */
#define RDCUUAS_FAIL_RECORDS        8
#define RDCUUAS_FAIL_SENSE          18

#define RDCUUAS_FAIL_E_SENSE        1UL     /* ended CHECK CONDITION */
#define RDCUUAS_FAIL_E_TIMEOUT      2UL     /* its timeout ran out, noted before any recovery */
#define RDCUUAS_FAIL_E_ENDED        3UL     /* ended by recovery or teardown, or KEPT: SrbStatus says how */
#define RDCUUAS_FAIL_E_REFUSED      4UL     /* a RESPONSE IU refused it */
#define RDCUUAS_FAIL_E_LOCAL        5UL     /* answered with no device contact: RdcUsbUasNoAtaPassThrough */
#define RDCUUAS_FAIL_E_OTHER        6UL     /* another status from the device */
#define RDCUUAS_FAIL_E_FAST_RESET   7UL     /* RdcUsbUasFastReset: the device reset at once */
#define RDCUUAS_FAIL_E_FINAL_TIMEOUT 8UL    /* timed out with its final IU in, its data outstanding */
#define RDCUUAS_FAIL_E_REPLAYED     9UL     /* answered with the drive's own earlier refusal */
#define RDCUUAS_FAIL_E_GIVEN_UP     10UL    /* the drive given up after three such resets */

#define RDCUUAS_FAIL_O_CLASS        0UL     /* a host's request */
#define RDCUUAS_FAIL_O_PROGRAM      1UL     /* one carrying RDCUUAS_RF_PROGRAM */
#define RDCUUAS_FAIL_O_INTERNAL     2UL     /* the engine's own command */

#define RDCUUAS_FAIL_X_STATUS       0x01UL  /* the status read in flight */
#define RDCUUAS_FAIL_X_DATA         0x02UL  /* the data transfer in flight */
#define RDCUUAS_FAIL_X_COMMAND      0x04UL  /* the COMMAND IU in flight */
#define RDCUUAS_FAIL_X_CANCELLING   0x08UL  /* one of them being cancelled */
#define RDCUUAS_FAIL_X_FINAL        0x10UL  /* its SENSE or RESPONSE IU in */
#define RDCUUAS_FAIL_X_DATA_POSTED  0x20UL  /* a data transfer was posted */

typedef struct RdcuUasFail {
    ULONG           Event;
    ULONG           Origin;
    ULONG           Tag;
    ULONG           Opcode;
    ULONG           SrbStatus;
    ULONG           ScsiStatus;
    ULONG           SlotState;
    ULONG           Xfers;
    ULONG           TimeoutS;
    ULONG           Length;
    ULONG           At;
    ULONG           SenseLength;
    UCHAR           Sense[RDCUUAS_FAIL_SENSE];
    UCHAR           Reserved[2];
    ULONG           TimingId;
    ULONG           AgeMs;
    ULONG           ActiveUntilMs;
    ULONG           IopDeadlineMs;
    ULONG           Generation;
    ULONG           ProofFlags;
} RDCUUAS_FAIL;

typedef struct RdcuUasFails {
    ULONG           Count;
    RDCUUAS_FAIL    Entry[RDCUUAS_FAIL_RECORDS];
} RDCUUAS_FAILS;

void RdcuUasFailures(RDCUCL_INST *inst, RDCUUAS_FAILS *fails);

#endif /* RDCUASIF_H */
