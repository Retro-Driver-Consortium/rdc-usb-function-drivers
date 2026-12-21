/*
 * rdcuasiu.c - the pure part of the UAS core: the information units, the
 * tags, the LUN field, the configuration walk, REPORT LUNS, the status fold
 * and the CDB direction (see rdcuasiu.h).
 *
 * Arrived from src/uas/uas_iu.c in the xHCI98 3.6.0.0 snapshot, by the range map
 * scripts/arrival-uas/uas-ranges.json (design record 0006): the
 * functions of those, unchanged but for the include of rdcuasiu.h, the
 * header's name here. The rest of the source file (the storage
 * ids, the pass-through and SMART requests, the medium check, the timeout
 * and recovery rules, the streams, and what is built on the bus driver's
 * private interface) has not arrived; it waits in candidate/xhci98/uas for
 * roadmap tasks 4.2 to 4.5 (record 0006, section 2).
 *
 * Context: any; no function here takes a lock or calls a host.
 */

#include "rdcuasiu.h"

/* ------------------------------------------------------------------ */
/* Tags                                                               */
/* ------------------------------------------------------------------ */

VOID UasTagInit(PUAS_TAGS tags, ULONG count)
{
    if (count > UAS_MAX_TAGS) {
        count = UAS_MAX_TAGS;
    }
    tags->Count = count;
    tags->Next = 0;
    tags->Map = 0;
}

/*
 * The search starts after the tag handed out last, so a tag just freed is
 * the last to be reused: a device still finishing an aborted task under that
 * tag answers OVERLAPPED TAG ATTEMPTED to an immediate reuse.
 */
ULONG UasTagAlloc(PUAS_TAGS tags)
{
    ULONG i;
    ULONG index;

    for (i = 0; i < tags->Count; i++) {
        index = (tags->Next + i) % tags->Count;
        if ((tags->Map & (1UL << index)) == 0) {
            tags->Map |= 1UL << index;
            tags->Next = (index + 1) % tags->Count;
            return index + 1;
        }
    }
    return 0;
}

BOOLEAN UasTagFree(PUAS_TAGS tags, ULONG tag)
{
    if (tag == 0 || tag > tags->Count ||
        (tags->Map & (1UL << (tag - 1))) == 0) {
        return FALSE;
    }
    tags->Map &= ~(1UL << (tag - 1));
    return TRUE;
}

BOOLEAN UasTagBusy(const UAS_TAGS *tags, ULONG tag)
{
    if (tag == 0 || tag > tags->Count) {
        return FALSE;
    }
    return (BOOLEAN)((tags->Map & (1UL << (tag - 1))) != 0);
}

ULONG UasTagsInUse(const UAS_TAGS *tags)
{
    ULONG n;
    ULONG map;

    n = 0;
    for (map = tags->Map; map != 0; map &= map - 1) {
        n++;
    }
    return n;
}

/* ------------------------------------------------------------------ */
/* LUNs                                                               */
/* ------------------------------------------------------------------ */

BOOLEAN UasLunEncode(ULONG lun, PUCHAR out)
{
    ULONG i;

    for (i = 0; i < 8; i++) {
        out[i] = 0;
    }
    if (lun < 256) {
        out[1] = (UCHAR)lun;
        return TRUE;
    }
    if (lun < 0x4000) {
        out[0] = (UCHAR)(0x40 | (lun >> 8));
        out[1] = (UCHAR)(lun & 0xFF);
        return TRUE;
    }
    return FALSE;
}

/* Single-level LUNs only: bytes 2..7 must be zero, and peripheral
 * addressing must name bus 0. */
BOOLEAN UasLunDecode(const UCHAR *in, PULONG lun)
{
    ULONG i;

    for (i = 2; i < 8; i++) {
        if (in[i] != 0) {
            return FALSE;
        }
    }
    switch (in[0] >> 6) {
    case 0:
        if ((in[0] & 0x3F) != 0) {
            return FALSE;
        }
        *lun = in[1];
        return TRUE;
    case 1:
        *lun = ((ULONG)(in[0] & 0x3F) << 8) | in[1];
        return TRUE;
    default:
        return FALSE;
    }
}

/* ------------------------------------------------------------------ */
/* Information units                                                  */
/* ------------------------------------------------------------------ */

static VOID uasZero(PUCHAR p, ULONG n)
{
    ULONG i;

    for (i = 0; i < n; i++) {
        p[i] = 0;
    }
}

static VOID uasPut16(PUCHAR p, ULONG v)
{
    p[0] = (UCHAR)((v >> 8) & 0xFF);
    p[1] = (UCHAR)(v & 0xFF);
}

/* Not static here: the medium check of rdcuasdc.c reads it too (roadmap
 * question 162). */
ULONG uasGet16(const UCHAR *p)
{
    return ((ULONG)p[0] << 8) | p[1];
}

/*
 * COMMAND IU: id, reserved, tag; byte 4 the task attribute in bits 2:0 and
 * the priority (0 here) in bits 6:3; byte 6 the additional CDB length in
 * dwords in bits 7:2 (0 here: a CDB of up to 16 bytes fits the fixed field);
 * bytes 8..15 the LUN; bytes 16..31 the CDB, zero-padded.
 */
ULONG UasIuBuildCommand(PUCHAR iu, ULONG size, ULONG tag, ULONG lun,
                        ULONG attribute, const UCHAR *cdb, ULONG cdbLength)
{
    ULONG i;

    if (size < UAS_IU_COMMAND_LENGTH || tag == 0 || tag > 0xFFFF ||
        cdbLength == 0 || cdbLength > 16 || attribute > 7) {
        return 0;
    }
    uasZero(iu, UAS_IU_COMMAND_LENGTH);
    iu[0] = UAS_IU_COMMAND;
    uasPut16(iu + 2, tag);
    iu[4] = (UCHAR)attribute;
    if (!UasLunEncode(lun, iu + 8)) {
        return 0;
    }
    for (i = 0; i < cdbLength; i++) {
        iu[16 + i] = cdb[i];
    }
    return UAS_IU_COMMAND_LENGTH;
}

/* TASK MANAGEMENT IU: id, reserved, tag, function, reserved, the tag of
 * the managed task, LUN. */
ULONG UasIuBuildTaskMgmt(PUCHAR iu, ULONG size, ULONG tag, ULONG function,
                         ULONG taskTag, ULONG lun)
{
    if (size < UAS_IU_TASK_MGMT_LENGTH || tag == 0 || tag > 0xFFFF ||
        function > 0xFF || taskTag > 0xFFFF) {
        return 0;
    }
    uasZero(iu, UAS_IU_TASK_MGMT_LENGTH);
    iu[0] = UAS_IU_TASK_MGMT;
    uasPut16(iu + 2, tag);
    iu[4] = (UCHAR)function;
    uasPut16(iu + 6, taskTag);
    if (!UasLunEncode(lun, iu + 8)) {
        return 0;
    }
    return UAS_IU_TASK_MGMT_LENGTH;
}

/*
 * The three IUs a device sends on the status pipe (SENSE, RESPONSE, and the
 * two READY forms). SENSE: status qualifier at 4..5, status at 6, sense
 * length at 14..15, sense data from 16 - a length beyond what arrived is cut
 * to what arrived, and beyond 252 to 252.
 */
ULONG UasIuParse(const UCHAR *buf, ULONG length, PUAS_IU_INFO info)
{
    ULONG sense;

    uasZero((PUCHAR)info, sizeof(*info));
    if (length < UAS_IU_READY_LENGTH) {
        return UAS_PARSE_SHORT;
    }
    info->Id = buf[0];
    info->Tag = uasGet16(buf + 2);
    switch (buf[0]) {
    case UAS_IU_SENSE:
        if (length < UAS_IU_SENSE_HEADER) {
            return UAS_PARSE_SHORT;
        }
        info->Qualifier = uasGet16(buf + 4);
        info->Status = buf[6];
        sense = uasGet16(buf + 14);
        if (sense > length - UAS_IU_SENSE_HEADER) {
            sense = length - UAS_IU_SENSE_HEADER;
        }
        if (sense > UAS_SENSE_MAX) {
            sense = UAS_SENSE_MAX;
        }
        info->SenseLength = sense;
        return UAS_PARSE_OK;
    case UAS_IU_RESPONSE:
        if (length < UAS_IU_RESPONSE_LENGTH) {
            return UAS_PARSE_SHORT;
        }
        info->ResponseInfo = ((ULONG)buf[4] << 16) | ((ULONG)buf[5] << 8) |
                             buf[6];
        info->ResponseCode = buf[7];
        return UAS_PARSE_OK;
    case UAS_IU_READ_READY:
    case UAS_IU_WRITE_READY:
        return UAS_PARSE_OK;
    default:
        return UAS_PARSE_UNKNOWN;
    }
}

/* ------------------------------------------------------------------ */
/* The configuration descriptor                                       */
/* ------------------------------------------------------------------ */

#define UAS_DESC_INTERFACE      0x04
#define UAS_DESC_ENDPOINT       0x05
#define UAS_DESC_SS_COMPANION   0x30

/*
 * The first alternate setting of class 08/06/62, and in it each endpoint's
 * Pipe Usage descriptor, which follows the endpoint (after its SuperSpeed
 * companion, when there is one). A companion's bmAttributes bits 4:0 are
 * MaxStreams, the exponent of the streams the endpoint supports. The walk
 * stops at the next interface descriptor. Only the first bNumEndpoints
 * endpoint descriptors are the setting's, as the bus driver opens them:
 * one past them, and the companion and Pipe
 * Usage descriptors that follow it, describe no pipe and are ignored.
 */
ULONG UasParseConfig(const UCHAR *cfg, ULONG length, PUAS_CONFIG_INFO info)
{
    ULONG at;
    ULONG len;
    ULONG type;
    ULONG found;
    ULONG endpoints;
    ULONG lastEp;
    ULONG lastPacket;
    ULONG lastStreams;
    ULONG haveEp;
    ULONG id;
    ULONG seen;
    ULONG exp;

    uasZero((PUCHAR)info, sizeof(*info));
    if (length < 9 || cfg[1] != 0x02) {
        return UAS_CFG_MALFORMED;
    }
    at = cfg[0];
    found = 0;
    endpoints = 0;
    haveEp = 0;
    lastEp = 0;
    lastPacket = 0;
    lastStreams = 0;
    seen = 0;
    while (at + 2 <= length) {
        len = cfg[at];
        type = cfg[at + 1];
        if (len < 2 || at + len > length) {
            return found ? UAS_CFG_MALFORMED : UAS_CFG_NO_INTERFACE;
        }
        if (type == UAS_DESC_INTERFACE && len >= 9) {
            if (found) {
                break;
            }
            if (cfg[at + 5] == UAS_CLASS && cfg[at + 6] == UAS_SUBCLASS &&
                cfg[at + 7] == UAS_PROTOCOL) {
                found = 1;
                info->InterfaceNumber = cfg[at + 2];
                info->AlternateSetting = cfg[at + 3];
                info->EndpointCount = cfg[at + 4];
            }
        } else if (found && type == UAS_DESC_ENDPOINT && len >= 7 &&
                   endpoints >= info->EndpointCount) {
            haveEp = 0;
        } else if (found && type == UAS_DESC_ENDPOINT && len >= 7) {
            endpoints++;
            haveEp = 1;
            lastEp = cfg[at + 2];
            lastPacket = ((ULONG)cfg[at + 5] << 8 | cfg[at + 4]) & 0x7FF;
            lastStreams = 0;
        } else if (found && haveEp && type == UAS_DESC_SS_COMPANION &&
                   len >= 6) {
            info->SuperSpeed = TRUE;
            exp = cfg[at + 3] & 0x1F;
            lastStreams = (exp == 0) ? 0 : (exp > 16 ? 0x10000UL : 1UL << exp);
        } else if (found && haveEp && type == UAS_DESC_PIPE_USAGE &&
                   len >= 4) {
            id = cfg[at + 2];
            if (id >= 1 && id <= UAS_PIPES && (seen & (1UL << id)) == 0) {
                seen |= 1UL << id;
                info->EndpointAddress[id - 1] = lastEp;
                info->MaxPacket[id - 1] = lastPacket;
                info->MaxStreams[id - 1] = lastStreams;
            }
            haveEp = 0;
        }
        at += len;
    }
    if (!found) {
        return UAS_CFG_NO_INTERFACE;
    }
    if (seen != 0x1E) {
        return UAS_CFG_BAD_PIPES;
    }
    /* Direction: command and data-out are OUT, status and data-in IN. */
    if ((info->EndpointAddress[UAS_PIPE_COMMAND - 1] & 0x80) != 0 ||
        (info->EndpointAddress[UAS_PIPE_STATUS - 1] & 0x80) == 0 ||
        (info->EndpointAddress[UAS_PIPE_DATA_IN - 1] & 0x80) == 0 ||
        (info->EndpointAddress[UAS_PIPE_DATA_OUT - 1] & 0x80) != 0) {
        return UAS_CFG_BAD_PIPES;
    }
    return UAS_CFG_OK;
}

/* Record 0111. Each step reads at most one complete descriptor. Each
 * endpoint takes its Pipe Usage before the next endpoint or the alternate's
 * end, so the four distinct usages make exactly four endpoints; its
 * companion, if present, follows it directly. Companions cover either all
 * endpoints or none, MaxStreams 0 to 16 (USB 3.2, 9.6.7; above 16 is
 * reserved). */
ULONG UasAlternateBegin(UAS_ALT_SCAN *scan, const UCHAR *cfg, ULONG length,
                        ULONG offset, ULONG generation)
{
    const UCHAR *p;
    UAS_ALTERNATE *alt;

    uasZero((PUCHAR)scan, sizeof(*scan));
    alt = &scan->Alternate;
    if (generation == 0) {
        return alt->Status = UAS_CFG_STALE;
    }
    if (cfg == NULL || length < 9 || cfg[0] < 9 || cfg[1] != 2 ||
        length != ((ULONG)cfg[3] << 8 | cfg[2]) ||
        offset < cfg[0] || offset > length || length - offset < 9) {
        return alt->Status = UAS_CFG_MALFORMED;
    }
    p = cfg + offset;
    if (p[0] < 9 || p[0] > length - offset || p[1] != UAS_DESC_INTERFACE) {
        return alt->Status = UAS_CFG_MALFORMED;
    }
    if (p[5] != UAS_CLASS || p[6] != UAS_SUBCLASS || p[7] != UAS_PROTOCOL) {
        return alt->Status = UAS_CFG_NO_INTERFACE;
    }
    alt->Config = cfg;
    alt->ConfigLength = length;
    alt->Generation = generation;
    alt->Info.InterfaceNumber = p[2];
    alt->Info.AlternateSetting = p[3];
    alt->Info.EndpointCount = p[4];
    scan->Offset = offset + p[0];
    return alt->Status = UAS_CFG_MORE;
}

ULONG UasAlternateStep(UAS_ALT_SCAN *scan, ULONG generation)
{
    UAS_ALTERNATE *alt;
    const UCHAR *p;
    const UCHAR *ep;
    ULONG remaining;
    ULONG bit;
    ULONG id;
    ULONG exp;

    alt = &scan->Alternate;
    if (generation == 0 || generation != alt->Generation) {
        return alt->Status = UAS_CFG_STALE;
    }
    if (alt->Status != UAS_CFG_MORE) {
        return alt->Status;
    }
    remaining = alt->ConfigLength - scan->Offset;
    p = alt->Config + scan->Offset;
    if (remaining != 0 && (remaining < 2 || p[0] < 2 || p[0] > remaining ||
        (p[1] == UAS_DESC_INTERFACE && p[0] < 9))) {
        return alt->Status = UAS_CFG_MALFORMED;
    }
    if (remaining == 0 || p[1] == UAS_DESC_INTERFACE) {
        if (scan->Pending != NULL) {
            return alt->Status = UAS_CFG_BAD_PIPES;
        }
        if (scan->Endpoints != alt->Info.EndpointCount) {
            return alt->Status = UAS_CFG_BAD_PIPES;
        }
        if (scan->Companions != 0 && scan->Companions != scan->Endpoints) {
            return alt->Status = UAS_CFG_MALFORMED;
        }
        for (id = 0; id < UAS_PIPES; id++) {
            if (alt->Endpoint[id] == NULL) {
                return alt->Status = UAS_CFG_BAD_PIPES;
            }
        }
        return alt->Status = UAS_CFG_OK;
    }
    scan->Offset += p[0];
    switch (p[1]) {
    case UAS_DESC_ENDPOINT:
        if (p[0] < 7) {
            return alt->Status = UAS_CFG_MALFORMED;
        }
        if (scan->Pending != NULL) {
            return alt->Status = UAS_CFG_BAD_PIPES;
        }
        bit = 1UL << ((p[2] & 0x0F) + ((p[2] & 0x80) ? 16 : 0));
        if (++scan->Endpoints > alt->Info.EndpointCount ||
            (p[2] & 0x70) != 0 || (p[2] & 0x0F) == 0 ||
            (scan->Addresses & bit) != 0 || (p[3] & 3) != 2 ||
            ((p[5] & 7) == 0 && p[4] == 0)) {
            return alt->Status = UAS_CFG_BAD_PIPES;
        }
        scan->Addresses |= bit;
        scan->Pending = p;
        scan->Streams = 0;
        scan->Companion = FALSE;
        break;
    case UAS_DESC_SS_COMPANION:
        if (p[0] < 6 || scan->Pending == NULL || scan->Companion ||
            p != scan->Pending + scan->Pending[0]) {
            return alt->Status = UAS_CFG_MALFORMED;
        }
        exp = p[3] & 0x1F;
        if (exp > 16) {
            return alt->Status = UAS_CFG_MALFORMED;
        }
        alt->Info.SuperSpeed = TRUE;
        scan->Companion = TRUE;
        scan->Companions++;
        scan->Streams = (exp == 0) ? 0 : 1UL << exp;
        break;
    case UAS_DESC_PIPE_USAGE:
        if (p[0] < 4) {
            return alt->Status = UAS_CFG_MALFORMED;
        }
        id = p[2];
        ep = scan->Pending;
        if (ep == NULL || id < 1 || id > UAS_PIPES ||
            alt->Endpoint[id - 1] != NULL ||
            ((ep[2] & 0x80) != 0) != (id == UAS_PIPE_STATUS || id == UAS_PIPE_DATA_IN)) {
            return alt->Status = UAS_CFG_BAD_PIPES;
        }
        alt->Endpoint[id - 1] = ep;
        alt->Info.EndpointAddress[id - 1] = ep[2];
        alt->Info.MaxPacket[id - 1] = ((ULONG)ep[5] << 8 | ep[4]) & 0x7FF;
        alt->Info.MaxStreams[id - 1] = scan->Streams;
        scan->Pending = NULL;
        break;
    }
    return UAS_CFG_MORE;
}

/* ------------------------------------------------------------------ */
/* REPORT LUNS                                                        */
/* ------------------------------------------------------------------ */

ULONG UasParseReportLuns(const UCHAR *buf, ULONG length, PUCHAR luns,
                         ULONG max)
{
    ULONG listLength;
    ULONG at;
    ULONG n;
    ULONG lun;
    ULONG i;
    BOOLEAN dup;

    if (length < 8) {
        return 0;
    }
    listLength = ((ULONG)buf[0] << 24) | ((ULONG)buf[1] << 16) |
                 ((ULONG)buf[2] << 8) | buf[3];
    if (listLength > length - 8) {
        listLength = length - 8;
    }
    n = 0;
    for (at = 8; at + 8 <= 8 + listLength && n < max; at += 8) {
        if (!UasLunDecode(buf + at, &lun) || lun > 255) {
            continue;
        }
        dup = FALSE;
        for (i = 0; i < n; i++) {
            if (luns[i] == lun) {
                dup = TRUE;
            }
        }
        if (!dup) {
            luns[n++] = (UCHAR)lun;
        }
    }
    return n;
}

/* ------------------------------------------------------------------ */
/* Status and direction                                               */
/* ------------------------------------------------------------------ */

/*
 * GOOD with every byte moved is SUCCESS; GOOD short is DATA_OVERRUN, the
 * port-driver convention for an underrun, with the caller reporting the
 * bytes that moved; BUSY and TASK SET FULL are BUSY, which the class driver
 * retries; anything else (CHECK CONDITION above all) is ERROR, with the
 * caller adding the autosense flag when it copied sense.
 */
ULONG UasSrbStatus(ULONG scsiStatus, ULONG requested, ULONG transferred)
{
    switch (scsiStatus) {
    case UAS_SCSI_GOOD:
        return (transferred < requested) ? UAS_SRB_DATA_OVERRUN
                                         : UAS_SRB_SUCCESS;
    case UAS_SCSI_BUSY:
    case UAS_SCSI_TASK_SET_FULL:
        return UAS_SRB_BUSY;
    default:
        return UAS_SRB_ERROR;
    }
}

ULONG UasCdbDirection(UCHAR opcode)
{
    switch (opcode) {
    case 0x03:  /* REQUEST SENSE */
    case 0x08:  /* READ(6) */
    case 0x12:  /* INQUIRY */
    case 0x1A:  /* MODE SENSE(6) */
    case 0x23:  /* READ FORMAT CAPACITIES */
    case 0x25:  /* READ CAPACITY(10) */
    case 0x28:  /* READ(10) */
    case 0x3C:  /* READ BUFFER(10) */
    case 0x43:  /* READ TOC */
    case 0x46:  /* GET CONFIGURATION */
    case 0x4A:  /* GET EVENT STATUS NOTIFICATION */
    case 0x4D:  /* LOG SENSE */
    case 0x5A:  /* MODE SENSE(10) */
    case 0x5E:  /* PERSISTENT RESERVE IN */
    case 0x88:  /* READ(16) */
    case 0x9E:  /* SERVICE ACTION IN(16): READ CAPACITY(16) */
    case 0xA0:  /* REPORT LUNS */
    case 0xA2:  /* SECURITY PROTOCOL IN */
    case 0xA8:  /* READ(12) */
    case 0xBE:  /* READ CD */
        return UAS_DIR_IN;
    case 0x0A:  /* WRITE(6) */
    case 0x15:  /* MODE SELECT(6) */
    case 0x2A:  /* WRITE(10) */
    case 0x2E:  /* WRITE AND VERIFY(10) */
    case 0x3B:  /* WRITE BUFFER(10) */
    case 0x41:  /* WRITE SAME(10) */
    case 0x55:  /* MODE SELECT(10) */
    case 0x5F:  /* PERSISTENT RESERVE OUT */
    case 0x8A:  /* WRITE(16) */
    case 0x93:  /* WRITE SAME(16) */
    case 0xAA:  /* WRITE(12) */
    case 0xB5:  /* SECURITY PROTOCOL OUT */
        return UAS_DIR_OUT;
    /* 0x42 is not here: UNMAP (OUT) on a disk, READ SUB-CHANNEL (IN) on
     * an MMC drive, and the opcode alone cannot tell which. */
    default:
        return UAS_DIR_NONE;
    }
}

ULONG UasCdbDataDirection(const UCHAR *cdb, ULONG cdbLength)
{
    /* SAT: byte 2 bit 3, T_DIR, 1 from the device and 0 to it, in both
     * ATA PASS-THROUGH CDBs. */
    if ((cdb[0] == 0x85 && cdbLength >= 16) ||
        (cdb[0] == 0xA1 && cdbLength >= 12)) {
        return ((cdb[2] & 0x08) != 0) ? UAS_DIR_IN : UAS_DIR_OUT;
    }
    return UasCdbDirection(cdb[0]);
}

