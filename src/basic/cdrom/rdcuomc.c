/* Optical MMC timeout policy, record 0083, sections 2 and 4.3. */

#include "rdcuomc.h"

#define OM_ORDINARY 360UL

typedef struct {
    UCHAR Opcode;
    UCHAR Length;
    UCHAR ImmedMask;
    RDCU_OM_OPERATION Operation;
    ULONG Ceiling;
    BOOLEAN Long;
} OM_ROW;

/* CDB fields: MMC-4 rev 5a sections 6.2.2, 6.3.2, 6.5.2-3, 6.35,
   6.38, 6.41, 6.47.2.2 and 6.50-51. */
static const OM_ROW OmRows[] = {
    {0x35, 10, 0x02, RdcuOmFlush, OM_ORDINARY, TRUE},
    {0x5B, 10, 0x01, RdcuOmClose, 600, TRUE},
    {0xA1, 12, 0x10, RdcuOmBlank, 10800, TRUE},
    {0x04,  6, 0,    RdcuOmFormat, 14400, TRUE},
    {0x54, 10, 0,    RdcuOmCalibration, OM_ORDINARY, TRUE},
    {0x53, 10, 0,    RdcuOmSetup, OM_ORDINARY, FALSE},
    {0x5D, 10, 0,    RdcuOmSetup, OM_ORDINARY, FALSE},
    {0x2A, 10, 0,    RdcuOmWrite, OM_ORDINARY, FALSE},
    {0xAA, 12, 0,    RdcuOmWrite, OM_ORDINARY, FALSE},
    {0x28, 10, 0,    RdcuOmRead, OM_ORDINARY, FALSE},
    {0xA8, 12, 0,    RdcuOmRead, OM_ORDINARY, FALSE},
    {0x43, 10, 0,    RdcuOmRead, OM_ORDINARY, FALSE}
};

/* MMC-4 sections 6.5.2-3: only the usual four-byte header and eight-byte
   descriptor supply this type and IMMED interpretation.
   Context: any with accessible bytes. Locks: none required. */
static void OmFormat(const UCHAR *cdb, ULONG length, const UCHAR *format,
                     ULONG bytes, RDCU_OM_POLICY *policy)
{
    policy->Immed = RdcuOmIndeterminate;
    if ((cdb[1] & 0x1F) == 0x11 && length >= RDCU_OM_FORMAT_BYTES &&
        format != NULL && bytes >= RDCU_OM_FORMAT_BYTES &&
        format[2] == 0 && format[3] == 8) {
        policy->Immed = (format[1] & 2) != 0 ? RdcuOmImmediate : RdcuOmSynchronous;
        policy->TypeKnown = TRUE;
        policy->Type = (UCHAR)(format[8] >> 2);
    }
}

/* Context: any with accessible inputs. Locks: none required. */
void RdcuOmClassify(UCHAR pdt, const UCHAR *cdb, ULONG cdbLength, ULONG length,
                    ULONG seconds, const UCHAR *format, ULONG formatBytes,
                    RDCU_OM_POLICY *policy)
{
    ULONG i;
    const OM_ROW *row;

    policy->Operation = RdcuOmUnchanged;
    policy->Immed = RdcuOmNoImmed;
    policy->Seconds = 0;
    policy->Ceiling = 0;
    policy->SynchronousCeiling = 0;
    policy->Long = FALSE;
    policy->TypeKnown = FALSE;
    policy->Type = 0;
    if (pdt != RDCU_OM_PDT) {
        return;
    }
    policy->Operation = RdcuOmOrdinary;
    policy->Ceiling = OM_ORDINARY;
    if (cdbLength != 0 && cdb != NULL) {
        for (i = 0; i < sizeof(OmRows) / sizeof(OmRows[0]); ++i) {
            row = &OmRows[i];
            if (cdb[0] != row->Opcode || cdbLength != row->Length) {
                continue;
            }
            if (row->Operation == RdcuOmBlank && length != 0) {
                break;
            }
            policy->Operation = row->Operation;
            policy->Long = row->Long;
            policy->Ceiling = row->Ceiling;
            if (row->ImmedMask != 0) {
                policy->Immed = (cdb[1] & row->ImmedMask) != 0 ? RdcuOmImmediate : RdcuOmSynchronous;
            }
            if (row->Operation == RdcuOmBlank) {
                policy->TypeKnown = TRUE;
                policy->Type = (UCHAR)(cdb[1] & 7);
            } else if (row->Operation == RdcuOmFormat) {
                OmFormat(cdb, length, format, formatBytes, policy);
            } else if (row->Operation == RdcuOmCalibration && (cdb[1] & 1) == 0) {
                policy->Operation = RdcuOmSetup;
                policy->Long = FALSE;
            }
            if (row->ImmedMask != 0 || row->Operation == RdcuOmFormat) {
                policy->SynchronousCeiling = row->Ceiling;
            }
            if (policy->Immed == RdcuOmImmediate) {
                policy->Ceiling = OM_ORDINARY;
                policy->Long = FALSE;
            }
            break;
        }
    }
    policy->Seconds = seconds > policy->Ceiling ? policy->Ceiling : seconds;
}

/* Context: any with accessible inputs. Locks: none required. */
static BOOLEAN OmEqual(const UCHAR *a, const UCHAR *b, ULONG length)
{
    ULONG i;

    for (i = 0; i < length; ++i) {
        if (a[i] != b[i]) {
            return FALSE;
        }
    }
    return TRUE;
}

/* No generic readiness result can establish persistence. Require a
   qualified operation-event probe for those rows. Context: any. Locks: none. */
static BOOLEAN OmProbes(const RDCU_OM_QUALIFICATION *row, RDCU_OM_OPERATION operation)
{
    ULONG i;
    BOOLEAN tur = FALSE;
    BOOLEAN disc = FALSE;
    BOOLEAN track = FALSE;
    BOOLEAN capacities = FALSE;
    BOOLEAN event = FALSE;

    for (i = 0; i < row->ProbeCount; ++i) {
        switch (row->Probes[i]) {
        case RdcuOmProbeTur: tur = TRUE; break;
        case RdcuOmProbeSense: break;
        case RdcuOmProbeDisc: disc = TRUE; break;
        case RdcuOmProbeTrack: track = TRUE; break;
        case RdcuOmProbeCapacities: capacities = TRUE; break;
        case RdcuOmProbeEvent: event = TRUE; break;
        default: return FALSE;
        }
    }
    switch (operation) {
    case RdcuOmBlank: return (BOOLEAN)(row->Terminal == RdcuOmTerminalBlank && tur && disc);
    case RdcuOmClose: return (BOOLEAN)(row->Terminal == RdcuOmTerminalClose && (disc || track));
    case RdcuOmFormat:
        return (BOOLEAN)((row->Terminal == RdcuOmTerminalForegroundFormat && tur && capacities) ||
                         (row->Terminal == RdcuOmTerminalBackgroundFormat && event));
    case RdcuOmFlush: return (BOOLEAN)(row->Terminal == RdcuOmTerminalPersistence && event);
    default: return FALSE;
    }
}

/* Context: any with accessible inputs. Locks: none required. */
const RDCU_OM_QUALIFICATION *RdcuOmLookup(const RDCU_OM_QUALIFICATION *rows,
    ULONG count, const UCHAR *identity, USHORT profile, BOOLEAN profileFresh,
    const UCHAR *cdb, ULONG cdbLength, const UCHAR *format, ULONG formatLength)
{
    ULONG i;
    const RDCU_OM_QUALIFICATION *row;
    RDCU_OM_POLICY policy;

    if (identity == NULL || profile == 0 || !profileFresh || cdb == NULL ||
        cdbLength > RDCU_OM_CDB_BYTES || (formatLength != 0 && format == NULL)) {
        return NULL;
    }
    RdcuOmClassify(RDCU_OM_PDT, cdb, cdbLength, formatLength, 0, format, formatLength, &policy);
    if (policy.Immed != RdcuOmSynchronous ||
        (policy.Operation == RdcuOmFormat && formatLength != RDCU_OM_FORMAT_BYTES) ||
        (policy.Operation != RdcuOmFormat && formatLength != 0)) {
        return NULL;
    }
    for (i = 0; i < count; ++i) {
        row = &rows[i];
        if (row->Profile == profile && row->CdbLength == cdbLength &&
            row->FormatLength == formatLength && row->Probes != NULL &&
            OmEqual(row->Identity, identity, RDCU_OM_ID_BYTES) &&
            OmEqual(row->Cdb, cdb, cdbLength) &&
            (formatLength == 0 || (row->Format != NULL && OmEqual(row->Format, format, formatLength))) &&
            OmProbes(row, policy.Operation)) {
            return row;
        }
    }
    return NULL;
}

/* Context: any with accessible inputs. Locks: none required. */
static UCHAR OmImmediateMask(const UCHAR *cdb, ULONG length)
{
    ULONG i;

    for (i = 0; i < sizeof(OmRows) / sizeof(OmRows[0]); ++i) {
        if (OmRows[i].Opcode == cdb[0] && OmRows[i].Length == length) {
            return OmRows[i].ImmedMask;
        }
    }
    return 0;
}

/* Context: any with accessible inputs. Locks: none required. */
BOOLEAN RdcuOmSetImmediate(UCHAR *cdb, ULONG length, UCHAR *format, ULONG bytes)
{
    RDCU_OM_POLICY policy;
    UCHAR mask;

    RdcuOmClassify(RDCU_OM_PDT, cdb, length, bytes, 0, format, bytes, &policy);
    if (policy.Immed != RdcuOmSynchronous) {
        return FALSE;
    }
    if (policy.Operation == RdcuOmFormat) {
        format[1] |= 2;
    } else {
        mask = OmImmediateMask(cdb, length);
        cdb[1] |= mask;
    }
    return TRUE;
}

/* Context: any with accessible inputs. Locks: none required. */
BOOLEAN RdcuOmProbeMatches(const RDCU_OM_PROBE_FORM *form, const UCHAR *reply, ULONG bytes)
{
    if (form->Mask == 0) {
        return (BOOLEAN)(bytes == form->Bytes);
    }
    return (BOOLEAN)(bytes == form->Bytes && form->Offset < bytes &&
        (reply[form->Offset] & form->Mask) == form->Expected);
}

/* SPC-4 4.5.2 and 4.5.3: fixed and descriptor deferred errors.
   Context: any with accessible inputs. Locks: none required. */
BOOLEAN RdcuOmDeferredSense(const UCHAR *sense, ULONG bytes)
{
    return (BOOLEAN)(sense != NULL && bytes >= 8 && sense[7] <= bytes - 8 &&
        (((sense[0] & 0x7F) == 0x71 && bytes >= 14) ||
         (sense[0] & 0x7F) == 0x73));
}

/* Context: any with accessible inputs. Locks: none required. */
BOOLEAN RdcuOmInProgress(const UCHAR *sense, ULONG bytes, RDCU_OM_OPERATION operation)
{
    UCHAR ascq;

    if (sense == NULL || bytes < 4) {
        return FALSE;
    }
    if ((sense[0] & 0x7F) == 0x70 && bytes >= 14 &&
        (sense[2] & 0x0F) == 2 && sense[12] == 4) {
        ascq = sense[13];
    } else if ((sense[0] & 0x7F) == 0x72 &&
               (sense[1] & 0x0F) == 2 && sense[2] == 4) {
        ascq = sense[3];
    } else {
        return FALSE;
    }
    return (BOOLEAN)(ascq == 7 || ascq == 8 || (ascq == 4 && operation == RdcuOmFormat));
}

/* SPC-4 4.5.2.4 and 4.5.3.2: ILLEGAL REQUEST with a valid bit
   pointer to the IMMED field is evidence of rejection before execution.
   Context: any with accessible inputs. Locks: none required. */
BOOLEAN RdcuOmImmediateRefused(const UCHAR *cdb, ULONG length, const UCHAR *sense, ULONG bytes)
{
    UCHAR mask = OmImmediateMask(cdb, length);
    BOOLEAN format = (BOOLEAN)(length == 6 && cdb[0] == 0x04);
    const UCHAR *field = NULL;
    ULONG at, limit;

    if ((!format && mask == 0) || sense == NULL || bytes < 8 ||
        sense[7] > bytes - 8) {
        return FALSE;
    }
    if ((sense[0] & 0x7F) == 0x70 && sense[7] >= 10 &&
        (sense[2] & 0x0F) == 5 && sense[12] == (format ? 0x26 : 0x24) &&
        sense[13] == 0) {
        field = sense + 15;
    } else if ((sense[0] & 0x7F) == 0x72 && (sense[1] & 0x0F) == 5 &&
               sense[2] == (format ? 0x26 : 0x24) && sense[3] == 0) {
        limit = 8 + sense[7];
        for (at = 8; limit - at >= 2 && sense[at + 1] <= limit - at - 2;
             at += 2 + sense[at + 1]) {
            if (sense[at] == 2 && sense[at + 1] == 6) {
                field = sense + at + 4;
                break;
            }
        }
    }
    return (BOOLEAN)(field != NULL &&
        (field[0] & 0xC8) == (format ? 0x88 : 0xC8) &&
        field[1] == 0 && field[2] == 1 &&
        (1U << (field[0] & 7)) == (format ? 2U : (ULONG)mask));
}

typedef struct {
    UCHAR Identity[RDCU_OM_ID_BYTES];
    USHORT Profile;
} OM_SHARED_LIMIT;

/* Recorded restrictions require a serialized sibling control. */
static const OM_SHARED_LIMIT OmLimits[] = {
    { { 0 }, 0 }
};

/* Context: any with accessible inputs. Locks: none required. */
BOOLEAN RdcuOmSharedLimit(const UCHAR *identity, USHORT profile)
{
    ULONG i;

    if (identity == NULL || profile == 0) {
        return FALSE;
    }
    for (i = 0; OmLimits[i].Profile != 0; ++i) {
        if (OmLimits[i].Profile == profile && OmEqual(OmLimits[i].Identity, identity, RDCU_OM_ID_BYTES)) {
            return TRUE;
        }
    }
    return FALSE;
}

/* No forms have recorded qualification readings yet. The zero profile is
   the end of the table and is never a match. */
static const RDCU_OM_QUALIFICATION OmQualified[] = {
    { { 0 }, 0, 0, { 0 }, NULL, 0, NULL, 0, RdcuOmTerminalBlank, NULL }
};

/* Context: any with accessible inputs. Locks: none required. */
const RDCU_OM_QUALIFICATION *RdcuOmQualify(const UCHAR *identity, USHORT profile,
    BOOLEAN profileFresh, const UCHAR *cdb, ULONG cdbLength,
    const UCHAR *format, ULONG formatLength)
{
    return RdcuOmLookup(OmQualified, sizeof(OmQualified) / sizeof(OmQualified[0]) - 1,
                       identity, profile, profileFresh, cdb, cdbLength, format, formatLength);
}
