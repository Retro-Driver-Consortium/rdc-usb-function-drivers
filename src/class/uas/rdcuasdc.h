/*
 * rdcuasdc.h - the UAS transport engine's decisions (rdcuasdc.c; design
 * record 0012, sections 2 and 11).
 *
 * Arrived from src/uas/uas_iu.h in the xHCI98 3.6.0.0 snapshot, by the range map
 * scripts/arrival-uas/uas-ranges.json: its declarations of classes E, S-E
 * and D and of UasStreamsContract, the telemetry's buckets (record 0037,
 * section 17.4) and UasFailPack, whose words the front end's rdcuasbr.c
 * alone packs for its bus (class B; section 17.5), unchanged, with an include guard of its
 * own and the include of rdcuasiu.h, which gives the base types and the
 * protocol's constants (roadmap question 160). The comments below are
 * xHCI98's, but for two dates struck as the candidate's comment rewrites
 * strike them: their task and record numbers are xHCI98's, the names of
 * settings in them (XhciUas...) xHCI98's, which record 0012, section 11,
 * renames RdcUsbUas... when the front end reads them (task 4.5).
 *
 * Context: every function is pure and may be called in any context; none
 * takes a lock.
 */

#ifndef RDCUASDC_H
#define RDCUASDC_H

#include "rdcuasiu.h"

/*
 * Task 36.21's telemetry (xhci98_xfer.h): the bucket of a command's data
 * length - up to 4 KiB, 16, 64, 128, 256, 512 KiB, 1 MiB, 2 MiB, above -
 * and of the commands in flight as one starts - 1, 2, 3-4, 5-8, 9-16, 17
 * and more (0 reads as 1). The bus's own buckets are the same
 * (xhci_xstat.c). And a sum's carry by hand.
 */
#define UAS_TELE_BUCKETS        9UL
#define UAS_TELE_DEPTHS         6UL

ULONG UasTeleBucket(ULONG bytes);
ULONG UasTeleDepthBucket(ULONG active);
VOID UasTeleAdd64(PULONG lo, PULONG hi, ULONG v);

/*
 * Task 45.23 (design record 20 section 4.3.3): the wake check and the
 * medium check of a drive kept across a resume's re-initialization.
 *
 * UasSenseClass folds the sense data of a CHECK CONDITION, fixed (70h,
 * 71h) or descriptor (72h, 73h) format (SPC), into what the checks act on:
 * a UNIT ATTENTION, one saying the medium may have changed (ASC 28h), NOT
 * READY with no medium (ASC 3Ah) or becoming ready / needing a start
 * (ASC 04h), ILLEGAL REQUEST, or anything else.
 */
#define UAS_SENSE_OTHER             0UL
#define UAS_SENSE_UA                1UL
#define UAS_SENSE_UA_MEDIUM         2UL
#define UAS_SENSE_NO_MEDIUM         3UL
#define UAS_SENSE_BECOMING          4UL
#define UAS_SENSE_ILLEGAL           5UL

ULONG UasSenseClass(const UCHAR *sense, ULONG length);

/* Vital product data page 0x00 as `length` bytes of it came: 1 when it is
 * page 0x00 and its whole advertised list came (UasVpdListComplete); 1
 * when such a complete list names `page` (UasVpdListHas, 0 for an
 * incomplete one). */
ULONG UasVpdListComplete(const UCHAR *page0, ULONG length);
ULONG UasVpdListHas(const UCHAR *page0, ULONG length, UCHAR page);

/*
 * One LUN's identity as the medium check records and compares it: the
 * removable-medium bit of INQUIRY, the unit serial number (page 0x80, its
 * bytes after the header) and the device identification page (0x83, its
 * designators), each read whole (a page longer than these bounds, or one
 * that did not come in full, is a failed read) and empty when page 0x00
 * does not list it, and READ
 * CAPACITY's answer - the last LBA (eight bytes, big-endian; READ CAPACITY
 * (16)'s when (10) reports FFFFFFFFh) and the block length - or that the
 * LUN reported no medium. Read is 1 when every read the record needs
 * succeeded; MediumChanged when one met a UNIT ATTENTION with ASC 28h.
 */
#define UAS_ID_SERIAL_MAX           251UL
#define UAS_ID_DEVID_MAX            251UL
#define UAS_ID_CAP_FAILED           0UL
#define UAS_ID_CAP_VALID            1UL
#define UAS_ID_CAP_NO_MEDIUM        2UL

typedef struct _UAS_LUN_ID {
    ULONG Read;
    ULONG Removable;
    ULONG MediumChanged;
    ULONG SerialLength;
    UCHAR Serial[UAS_ID_SERIAL_MAX];
    ULONG DevIdLength;
    UCHAR DevId[UAS_ID_DEVID_MAX];
    ULONG CapState;
    UCHAR Cap[12];
} UAS_LUN_ID, *PUAS_LUN_ID;

/* 1 when `now` is the medium `was` recorded: both read, no medium change
 * reported, the same removable bit, and either removable with no medium
 * both times, or not removable with a serial or a device identification
 * (non-empty), each equal, and the same capacity. Anything else is 0. */
ULONG UasIdMatch(const UAS_LUN_ID *was, const UAS_LUN_ID *now);

/*
 * Issue 26: ATA PASS-THROUGH answered by this driver for a
 * device whose XhciUasNoAtaPassThrough is set, never sent to it, as
 * Linux's uas.c does under US_FL_NO_ATA_1X. UasNoAtaCdb is 1 for a CDB
 * this answers: ATA PASS-THROUGH (16), 85h, and (12), A1h, by the
 * operation code alone, as Linux tests cmnd[0]. UasInvalidCdbSense writes
 * the answer's sense into sense (room bytes): fixed format, ILLEGAL
 * REQUEST, INVALID FIELD IN CDB (5/24/00), Linux's
 * usb_stor_sense_invalidCDB; returns the bytes written, at most
 * UAS_INVALID_CDB_SENSE.
 */
#define UAS_INVALID_CDB_SENSE       18UL

ULONG UasNoAtaCdb(const UCHAR *cdb, ULONG cdbLength);
ULONG UasInvalidCdbSense(PUCHAR sense, ULONG room);

/*
 * Task 49.39 (design record 13 section 16.16): a drive's own refusal of ATA
 * PASS-THROUGH replayed. UasAtaBit: the LUN's bit for a CDB's operation
 * code - UAS_ATA_REFUSED_12 for A1h, UAS_ATA_REFUSED_16 for 85h, 0 for any
 * other. UasAtaRefusal: that bit when the drive answered such a command
 * CHECK CONDITION with sense key 5, ASC 20h, ASCQ 00h (INVALID COMMAND
 * OPERATION CODE) in fixed (70h/71h, at least 14 bytes) or descriptor
 * (72h/73h, at least 4) sense; 0 otherwise. UasInvalidOpcodeSense writes
 * that answer's fixed sense into sense (room bytes), returning the bytes
 * written, at most UAS_INVALID_CDB_SENSE.
 */
#define UAS_ATA_REFUSED_12          0x01UL
#define UAS_ATA_REFUSED_16          0x02UL

ULONG UasAtaBit(const UCHAR *cdb, ULONG cdbLength);
ULONG UasAtaRefusal(const UCHAR *cdb, ULONG cdbLength, ULONG scsiStatus,
                    const UCHAR *sense, ULONG senseLength);
ULONG UasInvalidOpcodeSense(PUCHAR sense, ULONG room);

/*
 * Issue 26, XhciUasFastReset (owner; default 0, and at 0
 * nothing below is asked). UasFastResetDue: 1 when a command's timeout goes
 * straight to the device reset instead of another ABORT TASK - an ABORT
 * TASK the device answered (armed) at second abortAt, no command ended GOOD
 * since (progress 0), now within UAS_FAST_WINDOW seconds of it, and the
 * command started at or after it (startedAt). UasFinalCancelDue: 1 when a
 * command whose final IU is in has waited UAS_FAST_CANCEL_WAIT seconds for
 * its data transfer's cancel, which then asks for transport recovery, not
 * an ABORT TASK. Seconds are the class driver's own one-second count;
 * each comparison is modular, so the count may wrap.
 */
#define UAS_FAST_WINDOW             120UL
#define UAS_FAST_CANCEL_WAIT        5UL

ULONG UasFastResetDue(ULONG fast, ULONG armed, ULONG progress, ULONG now,
                      ULONG abortAt, ULONG startedAt);
ULONG UasFinalCancelDue(ULONG fast, ULONG final, ULONG dataOutstanding,
                        ULONG waited);

/*
 * Issue 26 section 8 (task 49.39; design record 13 section 16.15): what a
 * command whose own timeout has run out does next. UAS_FINAL_TIMEOUT_NONE:
 * the ordinary timeout (ABORT TASK) - no final IU yet, or nothing of its
 * data still outstanding. UAS_FINAL_TIMEOUT_WAIT: its final IU came less
 * than UAS_FINAL_TIMEOUT_AGE seconds ago (finalAge, the class driver's
 * seconds since the final IU): held at the deadline and asked again at the
 * next tick, since status and data complete on separate pipes in either
 * order. UAS_FINAL_TIMEOUT_RESET: the final IU is in and old enough and the
 * data transfer is still outstanding (busy, under the driver's cancel, or
 * holding a cancel reference): the device reset, not ABORT TASK - the
 * device holds no task for a command it has answered.
 */
#define UAS_FINAL_TIMEOUT_AGE       2UL
#define UAS_FINAL_TIMEOUT_NONE      0UL
#define UAS_FINAL_TIMEOUT_WAIT      1UL
#define UAS_FINAL_TIMEOUT_RESET     2UL

ULONG UasFinalTimeoutDue(ULONG final, ULONG dataOutstanding,
                         ULONG finalAge);

/*
 * Task 49.39 (design record 13 section 16.17): a command due for
 * UAS_FINAL_TIMEOUT_RESET with resets (the device resets already taken for
 * it since data was last delivered) at UAS_FINAL_RESET_LIMIT or more gives
 * the drive up instead (1). UasDataDelivered: what clears that count - a
 * data transfer that completed successfully with at least one byte; a
 * command with no data phase, GOOD or not, never does.
 */
#define UAS_FINAL_RESET_LIMIT       3UL
#define UAS_FINAL_DIR_IN            1UL
#define UAS_FINAL_DIR_OUT           2UL

ULONG UasFinalGiveUpDue(ULONG resets);
ULONG UasDataDelivered(ULONG ok, ULONG bytes);

/*
 * The count is kept per direction (`counts`, UAS_FINAL_DIRS words: [0] for
 * data-in, [1] for data-out). UasFinalCount: one reset taken for commands of
 * the directions in `dirs` (a mask of UAS_FINAL_DIR_*) adds one to each of
 * them. UasFinalClear: data delivered in `dir` clears that direction alone -
 * writes that land never clear a count of reads that never came back, nor
 * the other way round. UasFinalDue: 1 when a reset asked for by commands of
 * `dirs` finds any of those directions at UAS_FINAL_RESET_LIMIT: the drive
 * is given up instead.
 */
#define UAS_FINAL_DIRS              2UL

VOID UasFinalCount(PULONG counts, ULONG dirs);
VOID UasFinalClear(PULONG counts, ULONG dir);
ULONG UasFinalDue(const ULONG *counts, ULONG dirs);

/*
 * Issue 26: one failure's four words for the record the bus keeps
 * (xhci98_xfer.h, XHCI98_FAILURES): w[0..3] as that header lays them out.
 * The sense key, ASC and ASCQ are read from sense (senseLength bytes,
 * fixed 70h/71h or descriptor 72h/73h format); no sense, or one too short
 * to hold them, gives key FFh and ASC and ASCQ 0. The timeout is held at
 * 255; each other field is cut to its width.
 */
VOID UasFailPack(PULONG w, ULONG event, ULONG origin, ULONG tag,
                 ULONG opcode, ULONG srbStatus, ULONG scsiStatus,
                 const UCHAR *sense, ULONG senseLength, ULONG slotState,
                 ULONG xfers, ULONG timeout, ULONG length);

/*
 * Task 50.20 (design record 17 section 4.12.10, section 8): the stream
 * recovery on a device whose bus answered the streams open with
 * XHCI98_STREAMS_F_CONTRACT - a controller that must not be sent a stream's
 * Set TR Dequeue, which holds an endpoint whose position it withheld until
 * this driver's RESET_PIPE or RESET_PORT.
 *
 * UasStreamOnCancel: what marking a busy transfer for cancelling does, under
 * the FDO lock: UAS_SO_OWE to set StreamOwed and add the transfer's endpoint
 * to StreamGated (a stream transfer of a contract device), with UAS_SO_ASK
 * to ask for the worker when no recovery is running (a cancel made while one
 * runs belongs to it).
 *
 * UasStreamProof: the worker's choice once StreamOwed is set, taken again
 * under the FDO lock at each poll of one bounded loop. UAS_SP_RESET at once
 * for a command slot ACTIVE, a task management slot, a tag in quarantine
 * (the bitmap or a still-owned slot's flag) or a task management answer
 * that was not an applicable success; UAS_SP_WAIT while a transfer it
 * cancelled is not back, or a FINAL slot still has a busy transfer it did
 * not cancel, and the step's one budget lasts; UAS_SP_RESET when that budget
 * has run out; UAS_SP_RECYCLE (RESET_PIPE on each gated endpoint) otherwise.
 *
 * UasRecoveryPhaseNext: the recovery-owned TEST UNIT READY after this
 * driver's own port reset, one LUN's step: `answer` is UAS_RP_A_*, `tries`
 * the device answers so far including this one, `resourceFails` the
 * allocation or admission failures so far including this one. A UNIT
 * ATTENTION is read past up to UAS_RP_TRIES answers (UAS_RP_AGAIN); any
 * other device answer, or the fourth attention, ends the LUN's phase
 * (UAS_RP_DONE). Of the outcomes that are no device answer, a first
 * allocation or admission failure is tried once more after 100 ms
 * (UAS_RP_RETRY); a second, a transport failure or the deadline is a device
 * that did not come back from its reset (UAS_RP_FAILED).
 */
#define UAS_SO_OWE                  0x1UL
#define UAS_SO_ASK                  0x2UL

#define UAS_SP_WAIT                 0UL
#define UAS_SP_RECYCLE              1UL
#define UAS_SP_RESET                2UL

#define UAS_RP_A_GOOD               0UL  /* device answers:              */
#define UAS_RP_A_ATTENTION          1UL  /* CHECK CONDITION, sense key 6 */
#define UAS_RP_A_OTHER              2UL  /* any other SENSE or RESPONSE  */
#define UAS_RP_A_RESOURCE           3UL  /* no device answer: allocation
                                          * or admission failed before
                                          * submission                    */
#define UAS_RP_A_TRANSPORT          4UL  /* a transfer of it failed       */
#define UAS_RP_A_DEADLINE           5UL  /* the deadline passed, before or
                                          * after submission              */

#define UAS_RP_AGAIN                0UL
#define UAS_RP_DONE                 1UL
#define UAS_RP_FAILED               2UL
#define UAS_RP_RETRY                3UL  /* the same TUR, after 100 ms    */
#define UAS_RP_TRIES                4UL
#define UAS_RP_RESOURCE_TRIES       2UL

ULONG UasStreamOnCancel(ULONG contract, ULONG streamXfer, ULONG recovering);
/* Whether the pump stops at the barrier: while a recovery runs (its own
 * command phase excepted), or while the stream recovery is owed on a live
 * device - a Dead or gone one's queue is failed past it, nothing sent. */
ULONG UasPumpBarrier(ULONG recovering, ULONG streamOwed, ULONG phase,
                     ULONG ended);
ULONG UasStreamProof(ULONG active, ULONG tmf, ULONG quarantined,
                     ULONG tmfFailed, ULONG cancelsBack, ULONG finalBusy,
                     ULONG budgetGone);
ULONG UasRecoveryPhaseNext(ULONG answer, ULONG tries, ULONG resourceFails);

/*
 * The handshake's answer, the client's side (record 17 section 4.12.10,
 * D1). UasStreamsAcked: 1 for an open that succeeded (`ok`: its IRP
 * succeeded and its Status said so) with the bus's acknowledgment in
 * `flags`. UasStreamsContract over the `n` opens of a start (`acked` the
 * count acknowledged): UAS_SC_CONTRACT when every one was, UAS_SC_LEGACY
 * when none was (a bus before 3.6.0.0, or a controller not flagged),
 * UAS_SC_FAULT when they disagree - the start then fails as a failed open
 * fails it.
 */
#define UAS_SC_LEGACY               0UL
#define UAS_SC_CONTRACT             1UL
#define UAS_SC_FAULT                2UL

ULONG UasStreamsContract(ULONG acked, ULONG n);

#endif
