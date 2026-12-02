/*
 * The host suite's engine translation unit. The include path selects the
 * original or altered engine. A quiet Suspend leaves no transfers in
 * flight, so this entry injects a status submit for the sealed refusal test.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <string.h>
#include "rdcuomc.h"
#include "rdcuasfk.h"

/* Context: host fixture, accessible bytes. Locks: none required. */
const RDCU_OM_QUALIFICATION *UasTestQualify(const UCHAR *identity, USHORT profile,
    BOOLEAN fresh, const UCHAR *cdb, ULONG length, const UCHAR *format, ULONG bytes)
{
    static const RDCU_OM_PROBE probes[] = { RdcuOmProbeTur, RdcuOmProbeDisc };
    static const RDCU_OM_PROBE_FORM forms[] = {
        { { 0x00 }, 6, 0, 0, 0, 0 },
        { { 0x51, 0, 0, 0, 0, 0, 0, 0, 4 }, 10, 4, 2, 3, 0 }
    };
    static const RDCU_OM_QUALIFICATION row = {
        "RDC     FAKE UAS        0001", 0x0A, 12, { 0xA1 },
        NULL, 0, probes, 2, RdcuOmTerminalBlank, forms
    };

    static const UCHAR formatList[12] = { 0, 0, 0, 8, 0, 0, 0, 0, 0x98 };
    static const RDCU_OM_PROBE formatProbes[] = { RdcuOmProbeTur, RdcuOmProbeCapacities };
    static const RDCU_OM_PROBE_FORM formatForms[] = {
        { { 0x00 }, 6, 0, 0, 0, 0 },
        { { 0x23, 0, 0, 0, 0, 0, 0, 0, 12 }, 10, 12, 8, 0xFC, 0x98 }
    };
    static const RDCU_OM_QUALIFICATION formatRow = {
        "RDC     FAKE UAS        0001", 0x0A, 6, { 0x04, 0x11 },
        formatList, sizeof(formatList), formatProbes, 2, RdcuOmTerminalForegroundFormat, formatForms
    };

    static const RDCU_OM_PROBE closeProbes[] = { RdcuOmProbeDisc };
    static const RDCU_OM_PROBE_FORM closeForms[] = {
        { { 0x51, 0, 0, 0, 0, 0, 0, 0, 4 }, 10, 4, 2, 3, 2 }
    };
    static const RDCU_OM_QUALIFICATION closeRow = {
        "RDC     FAKE UAS        0001", 0x0A, 10, { 0x5B, 0, 2 },
        NULL, 0, closeProbes, 1, RdcuOmTerminalClose, closeForms
    };
    static const RDCU_OM_PROBE flushProbes[] = { RdcuOmProbeTur, RdcuOmProbeEvent };
    static const RDCU_OM_PROBE_FORM flushForms[] = {
        { { 0x00 }, 6, 0, 0, 0, 0 },
        { { 0x4A, 1, 0, 0, 2, 0, 0, 0, 8 }, 10, 8, 4, 0x0F, 1 }
    };
    static const RDCU_OM_QUALIFICATION flushRow = {
        "RDC     FAKE UAS        0001", 0x0A, 10, { 0x35 },
        NULL, 0, flushProbes, 2, RdcuOmTerminalPersistence, flushForms
    };
    const RDCU_OM_QUALIFICATION *chosen;

    switch (cdb[0]) {
    case 0x04: chosen = &formatRow; break;
    case 0x5B: chosen = &closeRow; break;
    case 0x35: chosen = &flushRow; break;
    default: chosen = &row; break;
    }
    return RdcuOmLookup(chosen, 1, identity, profile, fresh, cdb, length, format, bytes);
}

/* Context: host fixture, accessible bytes. Locks: none required. */
static BOOLEAN UasTestSharedLimit(const UCHAR *identity, USHORT profile)
{
    static const UCHAR writer[] = "RDC     FAKE UAS        0001";

    return (BOOLEAN)(Fk.VerifySharedLimit && profile == 0x0A &&
                     memcmp(identity, writer, RDCU_OM_ID_BYTES) == 0);
}

#define RdcuOmQualify UasTestQualify
#define RdcuOmSharedLimit UasTestSharedLimit
#include "rdcuasxp.c"

/* Context: host work. Locks: none held. */
RDCUCL_STATUS UasTestInternalSync(RDCUCL_INST *u, ULONG lun, ULONG ms)
{
    static const UCHAR cdb[10] = { 0x35 };
    ULONG got, status;

    return uasInternalCommandAs(u, lun, cdb, sizeof(cdb), NULL, 0, &got, &status,
                                 NULL, NULL, ms, FALSE, NULL, NULL, NULL);
}

void UasTestPostSharedStatus(RDCUCL_INST *u)
{
    UAS_ACT a;
    RDCUCL_TOKEN tok;

    uasActInit(&a);
    tok = RdcuClLock(u->Host);
    uasPostStatus(u, NULL, &a);
    RdcuClUnlock(u->Host, tok);
    uasActRun(u, &a);
}

/* Inject a stale writer tag with a recognizable slot to check the lookup.
   Context: host work. Locks: none held. */
BOOLEAN UasTestSharedLimitTag(RDCUCL_INST *u, ULONG tag, ULONG lun)
{
    RDCUUAS_REQ req;
    RDCUCL_TOKEN tok = RdcuClLock(u->Host);
    BOOLEAN learned;

    UasZero(&req, sizeof(req));
    req.Lun = 1;
    req.CdbLength = 6;
    req.ReserveDelayMs = 100;
    req.ReserveGeneration = u->WriterSerial;
    u->OpticalSerialGood = 2;
    u->OpticalProfile[0] = 0x0A;
    u->WriterTag = tag;
    u->Slots[tag].Lun = lun;
    uasVerifySharedLimit(u, &req);
    learned = u->OpticalSingle;
    u->OpticalSingle = FALSE;
    u->WriterTag = 0;
    RdcuClUnlock(u->Host, tok);
    return learned;
}

/* Context: host work. Locks: none held. */
BOOLEAN UasTestSkipAbortTag(RDCUCL_INST *u, ULONG tag)
{
    return (BOOLEAN)(uasTmf(u, UAS_TMF_ABORT_TASK, 0, tag) == UAS_RC_TMF_SKIPPED);
}
