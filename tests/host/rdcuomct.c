/* Host checks for the MMC optical policy of record 0083. */

#include <stdio.h>
#include <string.h>

static int Fails;
static int Checks;

static void Eq(long Got, long Want, const char *What, int Line)
{
    Checks++;
    if (Got != Want) {
        printf("FAIL line %d: %s: got %ld (0x%lX), expected %ld (0x%lX)\n",
               Line, What, Got, (unsigned long)Got, Want, (unsigned long)Want);
        Fails++;
    }
}
#define EQ(g, w, what) Eq((long)(g), (long)(w), (what), __LINE__)

#include "rdcuomc.h"

static void TestOpticalPolicy(void)
{
    static const struct {
        UCHAR Op, Length, ByteOne, ImmediateMask;
        RDCU_OM_OPERATION Operation;
        ULONG Ceiling;
        BOOLEAN Long;
    } rows[] = {
        {0x35, 10, 0, 2, RdcuOmFlush, 360, TRUE},
        {0x5B, 10, 0, 1, RdcuOmClose, 600, TRUE},
        {0xA1, 12, 6, 16, RdcuOmBlank, 10800, TRUE},
        {0x04, 6, 0x11, 0, RdcuOmFormat, 14400, TRUE},
        {0x54, 10, 1, 0, RdcuOmCalibration, 360, TRUE},
        {0x54, 10, 0, 0, RdcuOmSetup, 360, FALSE},
        {0x53, 10, 0, 0, RdcuOmSetup, 360, FALSE},
        {0x5D, 10, 0, 0, RdcuOmSetup, 360, FALSE},
        {0x2A, 10, 0, 0, RdcuOmWrite, 360, FALSE},
        {0xAA, 12, 0, 0, RdcuOmWrite, 360, FALSE},
        {0x28, 10, 0, 0, RdcuOmRead, 360, FALSE},
        {0xA8, 12, 0, 0, RdcuOmRead, 360, FALSE},
        {0x43, 10, 0, 0, RdcuOmRead, 360, FALSE},
        {0xFF, 10, 0, 0, RdcuOmOrdinary, 360, FALSE}
    };
    static const RDCU_OM_PROBE probes[] = { RdcuOmProbeTur, RdcuOmProbeDisc };
    static const RDCU_OM_PROBE formatProbes[] = { RdcuOmProbeSense, RdcuOmProbeTur, RdcuOmProbeCapacities };
    UCHAR form[RDCU_OM_FORMAT_BYTES];
    RDCU_OM_QUALIFICATION row;
    RDCU_OM_POLICY policy;
    UCHAR cdb[12];
    UCHAR fmt[12] = {0, 0, 0, 8, 0, 0, 0, 0, 0x98, 0, 0, 0};
    unsigned i, j;
    ULONG seconds[5];

    for (i = 0; i < sizeof(rows) / sizeof(rows[0]); ++i) {
        memset(cdb, 0, sizeof(cdb));
        cdb[0] = rows[i].Op;
        cdb[1] = rows[i].ByteOne;
        seconds[0] = 0;
        seconds[1] = 360;
        seconds[2] = 361;
        seconds[3] = rows[i].Ceiling + 1;
        seconds[4] = 0xFFFFFFFFUL;
        for (j = 0; j < sizeof(seconds) / sizeof(seconds[0]); ++j) {
            RdcuOmClassify(5, cdb, rows[i].Length, 0, seconds[j], NULL, 0, &policy);
            EQ(policy.Operation, rows[i].Operation, "MMC operation row");
            EQ(policy.Long, rows[i].Long, "MMC escalation row");
            EQ(policy.Ceiling, rows[i].Ceiling, "MMC ceiling row");
            EQ(policy.Seconds, seconds[j] > rows[i].Ceiling ? rows[i].Ceiling : seconds[j],
               "MMC boundaries and zero default");
        }
        RdcuOmClassify(5, cdb, rows[i].Length, 0, rows[i].Ceiling, NULL, 0, &policy);
        EQ(policy.Seconds, rows[i].Ceiling, "MMC exact ceiling");
        if (rows[i].ImmediateMask != 0) {
            cdb[1] |= rows[i].ImmediateMask;
            RdcuOmClassify(5, cdb, rows[i].Length, 0, 99999, NULL, 0, &policy);
            EQ(policy.Operation, rows[i].Operation, "IMMED retains operation");
            EQ(policy.Immed, RdcuOmImmediate, "opcode-specific IMMED");
            EQ(policy.Seconds, 360, "IMMED acknowledgement");
            EQ(policy.Long, FALSE, "IMMED is ordinary until acknowledgement");
            EQ(policy.SynchronousCeiling, rows[i].Ceiling, "IMMED background bound");
        }
    }
    cdb[0] = 0x04;
    cdb[1] = 0x11;
    RdcuOmClassify(5, cdb, 6, 12, 20000, fmt, sizeof(fmt), &policy);
    EQ(policy.TypeKnown, TRUE, "full FORMAT descriptor");
    EQ(policy.Type, 0x26, "FORMAT descriptor type");
    EQ(policy.Immed, RdcuOmSynchronous, "FORMAT IMMED is in header");
    fmt[1] = 2;
    RdcuOmClassify(5, cdb, 6, 12, 20000, fmt, sizeof(fmt), &policy);
    EQ(policy.Seconds, 360, "FORMAT IMMED acknowledgement");
    RdcuOmClassify(5, cdb, 6, 3, 20000, fmt, 3, &policy);
    EQ(policy.Immed, RdcuOmIndeterminate, "short FORMAT header is indeterminate");
    EQ(policy.Seconds, 14400, "short FORMAT retains the conservative ceiling");
    RdcuOmClassify(5, cdb, 6, 12, 20000, fmt, 11, &policy);
    EQ(policy.TypeKnown, FALSE, "short FORMAT descriptor has no decoded type");
    RdcuOmClassify(5, cdb, 5, 12, 20000, fmt, sizeof(fmt), &policy);
    EQ(policy.Operation, RdcuOmOrdinary, "short CDB grants no special ceiling");

    memset(cdb, 0, sizeof(cdb));
    cdb[0] = 0xA1;
    cdb[1] = 6;
    RdcuOmClassify(5, cdb, 12, 0, 9600, NULL, 0, &policy);
    EQ(policy.Type, 6, "BLANK type retained");
    RdcuOmClassify(5, cdb, 12, 1, 9600, NULL, 0, &policy);
    EQ(policy.Operation, RdcuOmOrdinary, "data-bearing A1h is not BLANK");
    RdcuOmClassify(0, cdb, 12, 0, 9600, NULL, 0, &policy);
    EQ(policy.Operation, RdcuOmUnchanged, "disk A1h leaves ingress policy unchanged");

    memset(&row, 0, sizeof(row));
    memcpy(row.Identity, "Test    Optical writer  1.00", sizeof(row.Identity));
    row.Profile = 0x0A;
    row.CdbLength = 12;
    memcpy(row.Cdb, cdb, sizeof(cdb));
    row.Probes = probes;
    row.ProbeCount = sizeof(probes) / sizeof(probes[0]);
    row.Terminal = RdcuOmTerminalBlank;
    EQ(RdcuOmLookup(&row, 1, row.Identity, row.Profile, TRUE, cdb, 12, NULL, 0) == &row,
       TRUE, "exact test qualification");
    EQ(RdcuOmQualify(row.Identity, row.Profile, TRUE, cdb, 12, NULL, 0) == NULL,
       TRUE, "shipping has no qualified identity");
    for (i = 0; i < sizeof(row.Identity); ++i) {
        UCHAR identity[RDCU_OM_ID_BYTES];
        memcpy(identity, row.Identity, sizeof(identity));
        identity[i] ^= 1;
        EQ(RdcuOmLookup(&row, 1, identity, row.Profile, TRUE, cdb, 12, NULL, 0) == NULL,
           TRUE, "mismatched INQUIRY byte is unqualified");
    }
    EQ(RdcuOmLookup(&row, 1, row.Identity, 9, TRUE, cdb, 12, NULL, 0) == NULL,
       TRUE, "wrong profile is unqualified");
    EQ(RdcuOmLookup(&row, 1, row.Identity, row.Profile, FALSE, cdb, 12, NULL, 0) == NULL,
       TRUE, "stale profile is unqualified");
    cdb[1] = 0x16;
    EQ(RdcuOmLookup(&row, 1, row.Identity, row.Profile, TRUE, cdb, 12, NULL, 0) == NULL,
       TRUE, "caller IMMED bytes are never converted");
    cdb[1] = 5;
    EQ(RdcuOmLookup(&row, 1, row.Identity, row.Profile, TRUE, cdb, 12, NULL, 0) == NULL,
       TRUE, "wrong BLANK form is unqualified");
    EQ(cdb[1], 5, "unqualified caller bytes unchanged");

    memset(cdb, 0, sizeof(cdb));
    cdb[0] = 0x04;
    cdb[1] = 0x11;
    fmt[1] = 0;
    memcpy(form, fmt, sizeof(form));
    row.CdbLength = 6;
    memcpy(row.Cdb, cdb, sizeof(cdb));
    row.Format = form;
    row.FormatLength = sizeof(form);
    row.Probes = formatProbes;
    row.ProbeCount = sizeof(formatProbes) / sizeof(formatProbes[0]);
    row.Terminal = RdcuOmTerminalForegroundFormat;
    EQ(RdcuOmLookup(&row, 1, row.Identity, row.Profile, TRUE, cdb, 6, fmt, sizeof(fmt)) == &row,
       TRUE, "exact foreground FORMAT qualification");
    fmt[8] ^= 4;
    EQ(RdcuOmLookup(&row, 1, row.Identity, row.Profile, TRUE, cdb, 6, fmt, sizeof(fmt)) == NULL,
       TRUE, "wrong FORMAT descriptor is unqualified");
    fmt[8] ^= 4;
    row.Terminal = RdcuOmTerminalBackgroundFormat;
    EQ(RdcuOmLookup(&row, 1, row.Identity, row.Profile, TRUE, cdb, 6, fmt, sizeof(fmt)) == NULL,
       TRUE, "foreground probes cannot prove a background event");
    cdb[0] = 0x35;
    cdb[1] = 0;
    row.CdbLength = 10;
    memcpy(row.Cdb, cdb, sizeof(cdb));
    row.Format = NULL;
    row.FormatLength = 0;
    row.Probes = probes;
    row.ProbeCount = 1;
    row.Terminal = RdcuOmTerminalPersistence;
    EQ(RdcuOmLookup(&row, 1, row.Identity, row.Profile, TRUE, cdb, 10, NULL, 0) == NULL,
       TRUE, "TUR GOOD cannot establish flush persistence");
}

/* Context: host test. Locks: none required. */
static void TestPrivatePredicates(void)
{
    static const UCHAR ops[] = { 0x35, 0x5B, 0xA1 };
    static const UCHAR lens[] = { 10, 10, 12 };
    static const UCHAR masks[] = { 2, 1, 0x10 };
    UCHAR cdb[12];
    UCHAR format[12] = { 0, 0, 0, 8, 0, 0, 0, 0, 0x98 };
    UCHAR fixed[18] = { 0x70, 0, 5, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0x24, 0, 0, 0xC8, 0, 1 };
    UCHAR desc[16] = { 0x72, 5, 0x24, 0, 0, 0, 0, 8, 2, 6, 0, 0, 0xCC, 0, 1, 0 };
    RDCU_OM_PROBE_FORM disc = { { 0x51 }, 10, 4, 2, 3, 0 };
    UCHAR discReply[4] = { 0, 2, 0, 0 };
    ULONG i;

    for (i = 0; i < sizeof(ops); ++i) {
        memset(cdb, 0, sizeof(cdb));
        cdb[0] = ops[i];
        EQ(RdcuOmSetImmediate(cdb, lens[i], NULL, 0), TRUE, "qualified CDB carries IMMED");
        EQ(cdb[1], masks[i], "set only the opcode-specific IMMED bit");
    }
    EQ(RdcuOmImmediateRefused(cdb, 12, desc, sizeof(desc)), TRUE, "descriptor pinpoints BLANK IMMED");
    EQ(RdcuOmImmediateRefused(cdb, 12, fixed, sizeof(fixed)), FALSE, "wrong bit cannot authorize fallback");
    fixed[15] = 0xCC;
    EQ(RdcuOmImmediateRefused(cdb, 12, fixed, sizeof(fixed)), TRUE, "fixed sense pinpoints BLANK IMMED");
    fixed[17] = 2;
    EQ(RdcuOmImmediateRefused(cdb, 12, fixed, sizeof(fixed)), FALSE, "wrong CDB byte cannot authorize fallback");
    memset(cdb, 0, sizeof(cdb));
    cdb[0] = 4;
    cdb[1] = 0x11;
    EQ(RdcuOmSetImmediate(cdb, 6, format, sizeof(format)), TRUE, "FORMAT uses its parameter list");
    EQ(cdb[1], 0x11, "FORMAT CDB remains unchanged");
    EQ(format[1], 2, "FORMAT parameter IMMED bit set");
    fixed[12] = 0x26;
    fixed[15] = 0x89;
    fixed[17] = 1;
    EQ(RdcuOmImmediateRefused(cdb, 6, fixed, sizeof(fixed)), TRUE, "sense pinpoints FORMAT parameter IMMED");
    fixed[0] = 0x71;
    EQ(RdcuOmDeferredSense(fixed, sizeof(fixed)), TRUE, "fixed deferred status retained");
    EQ(RdcuOmDeferredSense(fixed, sizeof(fixed) - 1), FALSE, "truncated sense is insufficient");
    desc[0] = 0x73;
    EQ(RdcuOmDeferredSense(desc, sizeof(desc)), TRUE, "descriptor deferred status retained");
    EQ(RdcuOmProbeMatches(&disc, discReply, sizeof(discReply)), TRUE, "qualified disc state matches");
    discReply[2] = 1;
    EQ(RdcuOmProbeMatches(&disc, discReply, sizeof(discReply)), FALSE, "incomplete disc state cannot complete BLANK");
    EQ(RdcuOmProbeMatches(&disc, discReply, 2), FALSE, "probe state must be present");
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuomctBody)
{
    TestOpticalPolicy();
    TestPrivatePredicates();
    printf("rdcuomct: %d checks, %d failures\n", Checks, Fails);
    return Fails != 0;
}
