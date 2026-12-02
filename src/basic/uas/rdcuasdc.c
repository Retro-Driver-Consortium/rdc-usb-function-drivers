/*
 * rdcuasdc.c - the UAS transport engine's decisions: the sense fold, the
 * vital product data list and the medium identity (the medium check), a
 * drive's own settings applied (ATA PASS-THROUGH answered for a drive set
 * so, a drive's own refusal replayed, the faster reset and its cancel wait),
 * the timeout with the status in, the give-up count per direction, the
 * stream recovery's choices, the recovery phase's step, the streams
 * handshake's verdict and the pump's barrier (see rdcuasdc.h).
 *
 * Arrived from src/uas/uas_iu.c in the xHCI98 3.6.0.0 snapshot, by the range map
 * scripts/arrival-uas/uas-ranges.json (design record 0012, section 11;
 * roadmap questions 127 and 128): its functions of classes E, S-E and D,
 * with UasStreamsContract and the pass-through's helpers uasBytes and
 * uasClear (questions 161 and 163), the telemetry's buckets, which the
 * engine counts by (record 0037, section 17.4), and UasFailPack, which the
 * front end's rdcuasbr.c alone calls (class B; section 17.5), unchanged but for the include of
 * rdcuasdc.h and the linkage of uasBytes and uasClear, external since the
 * pass-through part in rdcuaswp.c reads them too (design record 0046,
 * section 6.1; question 1022). uasGet16 is rdcuasiu.c's (question 162).
 * UasStreamsAcked, which reads the bus's acknowledgment flag, stays in
 * candidate/xhci98/uas (question 161).
 *
 * Context: any; no function here takes a lock or calls a host. The engine
 * (record 0012, sections 3 to 8) calls them under its lock and acts after.
 */

#include "rdcuasdc.h"

/* ------------------------------------------------------------------ */
/* Telemetry (task 36.21)                                             */
/* ------------------------------------------------------------------ */

ULONG UasTeleBucket(ULONG bytes)
{
    ULONG limit;
    ULONG i;

    limit = 0x1000UL;
    for (i = 0; i < UAS_TELE_BUCKETS - 1; i++) {
        if (bytes <= limit) {
            return i;
        }
        limit = (i < 2) ? limit * 4UL : limit * 2UL;
    }
    return UAS_TELE_BUCKETS - 1;
}

ULONG UasTeleDepthBucket(ULONG active)
{
    ULONG limit;
    ULONG i;

    limit = 1;
    for (i = 0; i < UAS_TELE_DEPTHS - 1; i++) {
        if (active <= limit) {
            return i;
        }
        limit *= 2UL;
    }
    return UAS_TELE_DEPTHS - 1;
}

VOID UasTeleAdd64(PULONG lo, PULONG hi, ULONG v)
{
    ULONG before;

    before = *lo;
    *lo = before + v;
    if (*lo < before) {
        *hi += 1UL;
    }
}



/* ------------------------------------------------------------------ */
/* Task 45.23: the wake check and the medium check                    */
/* ------------------------------------------------------------------ */

ULONG UasSenseClass(const UCHAR *sense, ULONG length)
{
    ULONG code;
    ULONG key;
    ULONG asc;

    if (sense == NULL || length < 3) {
        return UAS_SENSE_OTHER;
    }
    code = sense[0] & 0x7FUL;
    if (code == 0x70UL || code == 0x71UL) {
        if (length < 13) {
            return UAS_SENSE_OTHER;
        }
        key = sense[2] & 0x0FUL;
        asc = sense[12];
    } else if (code == 0x72UL || code == 0x73UL) {
        key = sense[1] & 0x0FUL;
        asc = sense[2];
    } else {
        return UAS_SENSE_OTHER;
    }
    switch (key) {
    case 0x06UL:    /* UNIT ATTENTION */
        return (asc == 0x28UL) ? UAS_SENSE_UA_MEDIUM : UAS_SENSE_UA;
    case 0x02UL:    /* NOT READY */
        if (asc == 0x3AUL) {
            return UAS_SENSE_NO_MEDIUM;
        }
        return (asc == 0x04UL) ? UAS_SENSE_BECOMING : UAS_SENSE_OTHER;
    case 0x05UL:    /* ILLEGAL REQUEST */
        return UAS_SENSE_ILLEGAL;
    default:
        return UAS_SENSE_OTHER;
    }
}

ULONG UasVpdListComplete(const UCHAR *page0, ULONG length)
{
    if (page0 == NULL || length < 4 || page0[1] != 0x00) {
        return 0;
    }
    return (uasGet16(page0 + 2) <= length - 4) ? 1UL : 0UL;
}

ULONG UasVpdListHas(const UCHAR *page0, ULONG length, UCHAR page)
{
    ULONG n;
    ULONG i;

    if (!UasVpdListComplete(page0, length)) {
        return 0;
    }
    n = uasGet16(page0 + 2);
    for (i = 0; i < n; i++) {
        if (page0[4 + i] == page) {
            return 1;
        }
    }
    return 0;
}

static ULONG uasSame(const UCHAR *a, const UCHAR *b, ULONG n)
{
    ULONG i;

    for (i = 0; i < n; i++) {
        if (a[i] != b[i]) {
            return 0;
        }
    }
    return 1;
}

/* Work context. CRC-32/ISO-HDLC, one input byte at a time. */
static ULONG uasCrcByte(ULONG crc, UCHAR byte)
{
    ULONG bit;

    crc ^= byte;
    for (bit = 0; bit < 8; bit++) {
        crc = (crc >> 1) ^ ((crc & 1) ? 0xEDB88320UL : 0);
    }
    return crc;
}

ULONG UasIdBlockCrc(const UCHAR *block, ULONG length)
{
    ULONG crc;
    ULONG i;

    crc = 0xFFFFFFFFUL;
    for (i = 0; i < length; i++) {
        crc = uasCrcByte(crc, block[i]);
    }
    for (i = 4; i != 0; i--) {
        crc = uasCrcByte(crc, (UCHAR)(length >> ((i - 1) * 8)));
    }
    return crc ^ 0xFFFFFFFFUL;
}

ULONG UasIdMatch(const UAS_LUN_ID *was, const UAS_LUN_ID *now)
{
    if (was == NULL || now == NULL || !was->Read || !now->Read ||
        was->MediumChanged || now->MediumChanged ||
        was->Removable != now->Removable) {
        return 0;
    }
    if (was->SerialSource == 0 || was->SerialSource != now->SerialSource ||
        was->SerialLength == 0 || was->SerialLength > UAS_ID_SERIAL_MAX ||
        was->SerialLength != now->SerialLength ||
        !uasSame(was->Serial, now->Serial, was->SerialLength)) {
        return 0;
    }
    if (was->CapState == UAS_ID_CAP_NO_MEDIUM &&
        now->CapState == UAS_ID_CAP_NO_MEDIUM) {
        return 1;
    }
    if (was->CapState != UAS_ID_CAP_VALID ||
        now->CapState != UAS_ID_CAP_VALID ||
        !was->BlockCrcValid || !now->BlockCrcValid ||
        was->BlockCrc != now->BlockCrc) {
        return 0;
    }
    return uasSame(was->Cap, now->Cap, sizeof(was->Cap));
}

VOID uasBytes(PUCHAR dst, const UCHAR *src, ULONG n)
{
    ULONG i;

    for (i = 0; i < n; i++) {
        dst[i] = src[i];
    }
}

VOID uasClear(PUCHAR dst, ULONG n)
{
    ULONG i;

    for (i = 0; i < n; i++) {
        dst[i] = 0;
    }
}

ULONG UasNoAtaCdb(const UCHAR *cdb, ULONG cdbLength)
{
    if (cdb == NULL || cdbLength == 0) {
        return 0;
    }
    return (cdb[0] == 0x85 || cdb[0] == 0xA1) ? 1UL : 0UL;
}

ULONG UasAtaBit(const UCHAR *cdb, ULONG cdbLength)
{
    if (cdb == NULL || cdbLength == 0) {
        return 0;
    }
    if (cdb[0] == 0xA1) {
        return UAS_ATA_REFUSED_12;
    }
    return (cdb[0] == 0x85) ? UAS_ATA_REFUSED_16 : 0UL;
}

ULONG UasAtaRefusal(const UCHAR *cdb, ULONG cdbLength, ULONG scsiStatus,
                    const UCHAR *sense, ULONG senseLength)
{
    ULONG key;
    ULONG asc;
    ULONG ascq;

    if (scsiStatus != UAS_SCSI_CHECK_CONDITION || sense == NULL) {
        return 0;
    }
    if (senseLength >= 14 && (sense[0] & 0x7E) == 0x70) {
        key = sense[2] & 0x0FUL;
        asc = sense[12];
        ascq = sense[13];
    } else if (senseLength >= 4 && (sense[0] & 0x7E) == 0x72) {
        key = sense[1] & 0x0FUL;
        asc = sense[2];
        ascq = sense[3];
    } else {
        return 0;
    }
    if (key != 0x05 || asc != 0x20 || ascq != 0x00) {
        return 0;
    }
    return UasAtaBit(cdb, cdbLength);
}

ULONG UasInvalidOpcodeSense(PUCHAR sense, ULONG room)
{
    UCHAR fixed[UAS_INVALID_CDB_SENSE];
    ULONG n;

    uasClear(fixed, sizeof(fixed));
    fixed[0] = 0x70;
    fixed[2] = 0x05;
    fixed[7] = (UCHAR)(UAS_INVALID_CDB_SENSE - 8);
    fixed[12] = 0x20;
    n = (room < UAS_INVALID_CDB_SENSE) ? room : UAS_INVALID_CDB_SENSE;
    if (sense != NULL && n != 0) {
        uasBytes(sense, fixed, n);
    } else {
        n = 0;
    }
    return n;
}

ULONG UasInvalidCdbSense(PUCHAR sense, ULONG room)
{
    UCHAR fixed[UAS_INVALID_CDB_SENSE];
    ULONG n;

    uasClear(fixed, sizeof(fixed));
    fixed[0] = 0x70;
    fixed[2] = 0x05;
    fixed[7] = (UCHAR)(UAS_INVALID_CDB_SENSE - 8);
    fixed[12] = 0x24;
    n = (room < UAS_INVALID_CDB_SENSE) ? room : UAS_INVALID_CDB_SENSE;
    if (sense != NULL && n != 0) {
        uasBytes(sense, fixed, n);
    } else {
        n = 0;
    }
    return n;
}

VOID UasFailPack(PULONG w, ULONG event, ULONG origin, ULONG tag,
                 ULONG opcode, ULONG srbStatus, ULONG scsiStatus,
                 const UCHAR *sense, ULONG senseLength, ULONG slotState,
                 ULONG xfers, ULONG timeout, ULONG length)
{
    ULONG key;
    ULONG asc;
    ULONG ascq;

    key = 0xFF;
    asc = 0;
    ascq = 0;
    if (sense != NULL && senseLength >= 14 && (sense[0] & 0x7E) == 0x70) {
        key = sense[2] & 0x0FUL;
        asc = sense[12];
        ascq = sense[13];
    } else if (sense != NULL && senseLength >= 4 &&
               (sense[0] & 0x7E) == 0x72) {
        key = sense[1] & 0x0FUL;
        asc = sense[2];
        ascq = sense[3];
    }
    w[0] = ((event & 0xFFUL) << 24) | ((origin & 0xFFUL) << 16) |
           ((tag & 0xFFUL) << 8) | (opcode & 0xFFUL);
    w[1] = ((srbStatus & 0xFFUL) << 24) | ((scsiStatus & 0xFFUL) << 16) |
           (asc << 8) | ascq;
    w[2] = (key << 24) | ((slotState & 0xFFUL) << 16) |
           ((xfers & 0xFFUL) << 8) | ((timeout > 255) ? 255UL : timeout);
    w[3] = length;
}

ULONG UasFastResetDue(ULONG fast, ULONG armed, ULONG progress, ULONG now,
                      ULONG abortAt, ULONG startedAt)
{
    if (!fast || !armed || progress) {
        return 0;
    }
    if (now - abortAt > UAS_FAST_WINDOW) {
        return 0;
    }
    /* Started before the answered abort: that abort's own aftermath. */
    if (startedAt - abortAt > 0x7FFFFFFFUL) {
        return 0;
    }
    return 1;
}

ULONG UasFinalTimeoutDue(ULONG final, ULONG dataOutstanding,
                         ULONG finalAge)
{
    if (!final || !dataOutstanding) {
        return UAS_FINAL_TIMEOUT_NONE;
    }
    return (finalAge >= UAS_FINAL_TIMEOUT_AGE) ? UAS_FINAL_TIMEOUT_RESET
                                               : UAS_FINAL_TIMEOUT_WAIT;
}

ULONG UasFinalGiveUpDue(ULONG resets)
{
    return (resets >= UAS_FINAL_RESET_LIMIT) ? 1UL : 0UL;
}

ULONG UasDataDelivered(ULONG ok, ULONG bytes)
{
    return (ok && bytes != 0) ? 1UL : 0UL;
}

VOID UasFinalCount(PULONG counts, ULONG dirs)
{
    if ((dirs & UAS_FINAL_DIR_IN) != 0 && counts[0] != 0xFFFFFFFFUL) {
        counts[0]++;
    }
    if ((dirs & UAS_FINAL_DIR_OUT) != 0 && counts[1] != 0xFFFFFFFFUL) {
        counts[1]++;
    }
}

VOID UasFinalClear(PULONG counts, ULONG dir)
{
    if ((dir & UAS_FINAL_DIR_IN) != 0) {
        counts[0] = 0;
    }
    if ((dir & UAS_FINAL_DIR_OUT) != 0) {
        counts[1] = 0;
    }
}

ULONG UasFinalDue(const ULONG *counts, ULONG dirs)
{
    if ((dirs & UAS_FINAL_DIR_IN) != 0 && UasFinalGiveUpDue(counts[0])) {
        return 1UL;
    }
    if ((dirs & UAS_FINAL_DIR_OUT) != 0 && UasFinalGiveUpDue(counts[1])) {
        return 1UL;
    }
    return 0UL;
}

ULONG UasFinalCancelDue(ULONG fast, ULONG final, ULONG dataOutstanding,
                        ULONG waited)
{
    return (fast && final && dataOutstanding &&
            waited >= UAS_FAST_CANCEL_WAIT) ? 1UL : 0UL;
}

/* ------------------------------------------------------------------ */
/* Task 50.20 (design record 17 section 4.12.10, section 8)             */
/* ------------------------------------------------------------------ */

ULONG UasStreamOnCancel(ULONG contract, ULONG streamXfer, ULONG recovering)
{
    if (!contract || !streamXfer) {
        return 0;
    }
    return recovering ? UAS_SO_OWE : (UAS_SO_OWE | UAS_SO_ASK);
}

ULONG UasStreamProof(ULONG active, ULONG tmf, ULONG quarantined,
                     ULONG tmfFailed, ULONG cancelsBack, ULONG finalBusy,
                     ULONG budgetGone)
{
    if (active != 0 || tmf != 0 || quarantined != 0 || tmfFailed != 0) {
        return UAS_SP_RESET;
    }
    if (!cancelsBack || finalBusy != 0) {
        return budgetGone ? UAS_SP_RESET : UAS_SP_WAIT;
    }
    return UAS_SP_RECYCLE;
}

ULONG UasRecoveryPhaseNext(ULONG answer, ULONG tries, ULONG resourceFails)
{
    switch (answer) {
    case UAS_RP_A_GOOD:
    case UAS_RP_A_OTHER:
        return UAS_RP_DONE;
    case UAS_RP_A_ATTENTION:
        return (tries < UAS_RP_TRIES) ? UAS_RP_AGAIN : UAS_RP_DONE;
    case UAS_RP_A_RESOURCE:
        return (resourceFails < UAS_RP_RESOURCE_TRIES) ? UAS_RP_RETRY
                                                       : UAS_RP_FAILED;
    default:
        /* A transport failure, the deadline, or an outcome unknown here:
         * no device answer, so no UNIT ATTENTION was consumed. */
        return UAS_RP_FAILED;
    }
}

ULONG UasStreamsContract(ULONG acked, ULONG n)
{
    if (acked == 0) {
        return UAS_SC_LEGACY;
    }
    return (acked == n) ? UAS_SC_CONTRACT : UAS_SC_FAULT;
}

ULONG UasPumpBarrier(ULONG recovering, ULONG streamOwed, ULONG phase,
                     ULONG ended)
{
    if (phase) {
        return 0;
    }
    if (recovering) {
        return 1;
    }
    return (streamOwed && !ended) ? 1UL : 0UL;
}
