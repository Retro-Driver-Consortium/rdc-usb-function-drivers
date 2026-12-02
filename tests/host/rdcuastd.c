/*
 * rdcuastd.c - host vectors for the UAS transport engine's decisions
 * (src/basic/uas/rdcuasdc.c): the sense fold, the vital product data list, the
 * medium identity, ATA PASS-THROUGH answered for a drive set so, the faster
 * reset, the timeout with the status in, the give-up, a drive's own refusal
 * replayed, the stream recovery, the recovery phase and the streams
 * handshake's verdict, and the telemetry's buckets (record 0037, section
 * 17.4). Built and run by scripts/test-uas.ps1 with MSVC 6.0
 * and Open Watcom 2, linked with src/basic/uas/rdcuasdc.c and rdcuasiu.c, beside
 * deliberately broken copies of rdcuasdc.c that it must fail.
 *
 * Arrived from test/test_uas.c in the xHCI98 3.6.0.0 snapshot, by the range map
 * scripts/arrival-uas/uas-ranges.json (design record 0012, section 11): its
 * vectors of those functions, unchanged, and the calls of its main; the
 * includes, the head and end of main and bytes_eq (here td_bytes_eq), whose
 * text arrived in tests/host/rdcuasti.c, written again for this program
 * (roadmap question 160). The lines of those vectors that read what has not
 * arrived (the pass-through and SMART writers, the bus's failure record,
 * UasStreamsAcked) wait in candidate/xhci98/uas/test/test_uas.c (question
 * 164).
 */

#include <stdio.h>
#include <string.h>
#include "../../src/basic/uas/rdcuasdc.h"
#include "rdcuasth.h"

static int td_bytes_eq(const UCHAR *a, const UCHAR *b, ULONG n)
{
    return memcmp(a, b, n) == 0;
}

/* Task 36.21: the telemetry's buckets are the bus's (xhci_xstat.c,
 * test_snap), and its sums carry. */
static void test_tele(void)
{
    ULONG lo;
    ULONG hi;

    CHECK_EQ(UasTeleBucket(512), 0, "a sector in the first");
    CHECK_EQ(UasTeleBucket(65536), 2, "64 KiB in the third");
    CHECK_EQ(UasTeleBucket(65537), 3, "past it, 128 KiB's");
    CHECK_EQ(UasTeleBucket(1048576), 6, "1 MiB");
    CHECK_EQ(UasTeleBucket(2097152), 7, "2 MiB");
    CHECK_EQ(UasTeleBucket(2097153), 8, "above 2 MiB");
    CHECK_EQ(UasTeleDepthBucket(0), 0, "none reads as one");
    CHECK_EQ(UasTeleDepthBucket(3), 2, "three to four");
    CHECK_EQ(UasTeleDepthBucket(30), 5, "thirty: seventeen and more");
    lo = 0xFFFF0000UL;
    hi = 0;
    UasTeleAdd64(&lo, &hi, 0x20000UL);
    CHECK(lo == 0x10000UL && hi == 1, "a sum carries");
}

/* Task 45.23 (design record 20 section 4.3.3): the sense fold, from SPC's
 * fixed and descriptor formats worked by hand. */
static void test_sense_class(void)
{
    UCHAR s[18];

    memset(s, 0, sizeof(s));
    s[0] = 0x70; s[2] = 0x06; s[12] = 0x29;
    CHECK_EQ(UasSenseClass(s, 18), UAS_SENSE_UA, "fixed: power on, reset");
    s[12] = 0x28;
    CHECK_EQ(UasSenseClass(s, 18), UAS_SENSE_UA_MEDIUM,
             "fixed: not ready to ready, medium may have changed");
    s[2] = 0x02; s[12] = 0x3A;
    CHECK_EQ(UasSenseClass(s, 18), UAS_SENSE_NO_MEDIUM, "fixed: no medium");
    s[12] = 0x04;
    CHECK_EQ(UasSenseClass(s, 18), UAS_SENSE_BECOMING,
             "fixed: becoming ready or a start needed");
    s[12] = 0x05;
    CHECK_EQ(UasSenseClass(s, 18), UAS_SENSE_OTHER,
             "fixed: NOT READY of another kind");
    s[2] = 0x05; s[12] = 0x20;
    CHECK_EQ(UasSenseClass(s, 18), UAS_SENSE_ILLEGAL, "fixed: illegal");
    s[2] = 0x03;
    CHECK_EQ(UasSenseClass(s, 18), UAS_SENSE_OTHER, "fixed: medium error");
    s[2] = 0x06; s[12] = 0x28;
    CHECK_EQ(UasSenseClass(s, 12), UAS_SENSE_OTHER,
             "fixed, too short for its ASC");
    s[0] = 0xF1;
    CHECK_EQ(UasSenseClass(s, 18), UAS_SENSE_UA_MEDIUM,
             "fixed deferred, valid bit set");
    memset(s, 0, sizeof(s));
    s[0] = 0x72; s[1] = 0x06; s[2] = 0x28;
    CHECK_EQ(UasSenseClass(s, 8), UAS_SENSE_UA_MEDIUM, "descriptor: 28h");
    s[1] = 0x02; s[2] = 0x3A;
    CHECK_EQ(UasSenseClass(s, 8), UAS_SENSE_NO_MEDIUM, "descriptor: 3Ah");
    s[0] = 0x00;
    CHECK_EQ(UasSenseClass(s, 8), UAS_SENSE_OTHER, "no response code");
    CHECK_EQ(UasSenseClass(NULL, 18), UAS_SENSE_OTHER, "no sense");
    CHECK_EQ(UasSenseClass(s, 2), UAS_SENSE_OTHER, "two bytes");
}

static void test_vpd_list(void)
{
    static const UCHAR p0[] = { 0x00, 0x00, 0x00, 0x03, 0x00, 0x80, 0x83 };
    static const UCHAR other[] = { 0x00, 0x80, 0x00, 0x01, 0x80 };
    static const UCHAR longer[] = { 0x00, 0x00, 0x00, 0x09, 0x00, 0x80 };

    CHECK_EQ(UasVpdListHas(p0, sizeof(p0), 0x80), 1, "page 0x80 listed");
    CHECK_EQ(UasVpdListHas(p0, sizeof(p0), 0x83), 1, "page 0x83 listed");
    CHECK_EQ(UasVpdListHas(p0, sizeof(p0), 0x89), 0, "page 0x89 not");
    CHECK_EQ(UasVpdListHas(p0, 5, 0x80), 0,
             "a list cut short names nothing, not even what came");
    CHECK_EQ(UasVpdListComplete(p0, 5), 0, "a list cut short is incomplete");
    CHECK_EQ(UasVpdListComplete(p0, sizeof(p0)), 1, "the whole list");
    CHECK_EQ(UasVpdListHas(other, sizeof(other), 0x80), 0,
             "not page 0x00");
    CHECK_EQ(UasVpdListHas(longer, sizeof(longer), 0x80), 0,
             "a list longer than what came: no page taken from it");
    CHECK_EQ(UasVpdListComplete(longer, sizeof(longer)), 0,
             "nor is it complete");
    CHECK_EQ(UasVpdListHas(p0, 3, 0x00), 0, "no header");
}

static void id_fixed(UAS_LUN_ID *id)
{
    memset(id, 0, sizeof(*id));
    id->Read = 1;
    id->SerialSource = UAS_ID_SERIAL_80;
    id->SerialLength = 4;
    memcpy(id->Serial, "S123", 4);
    id->BlockCrcValid = 1;
    id->BlockCrc = 0x12345678UL;
    id->CapState = UAS_ID_CAP_VALID;
    id->Cap[7] = 0xFF;
    id->Cap[10] = 0x02;
}

static void test_id_match(void)
{
    UAS_LUN_ID was;
    UAS_LUN_ID now;

    id_fixed(&was);
    id_fixed(&now);
    CHECK_EQ(UasIdMatch(&was, &now), 1, "the same fixed disk");
    now.Serial[3] = '4';
    CHECK_EQ(UasIdMatch(&was, &now), 0, "another unit serial");
    id_fixed(&now);
    now.SerialLength = 3;
    CHECK_EQ(UasIdMatch(&was, &now), 0, "a serial of another length");
    id_fixed(&now);
    now.BlockCrc++;
    CHECK_EQ(UasIdMatch(&was, &now), 0, "another LBA 0 CRC");
    id_fixed(&now);
    now.BlockCrcValid = 0;
    CHECK_EQ(UasIdMatch(&was, &now), 0, "missing LBA 0 CRC");
    id_fixed(&now);
    now.Cap[7] = 0xFE;
    CHECK_EQ(UasIdMatch(&was, &now), 0, "another capacity");
    id_fixed(&now);
    now.Cap[2] = 0x01;
    CHECK_EQ(UasIdMatch(&was, &now), 0,
             "a capacity differing above READ CAPACITY (10)'s range");
    id_fixed(&now);
    now.Cap[10] = 0x10;
    CHECK_EQ(UasIdMatch(&was, &now), 0, "another block length");
    id_fixed(&now);
    now.MediumChanged = 1;
    CHECK_EQ(UasIdMatch(&was, &now), 0, "attention 28h fails the check");
    id_fixed(&now);
    now.Read = 0;
    CHECK_EQ(UasIdMatch(&was, &now), 0, "a read that failed now");
    id_fixed(&now);
    was.Read = 0;
    CHECK_EQ(UasIdMatch(&was, &now), 0, "a record never read");
    id_fixed(&was);
    was.MediumChanged = 1;
    CHECK_EQ(UasIdMatch(&was, &now), 0, "attention 28h at sleep");
    id_fixed(&was);
    was.SerialSource = UAS_ID_SERIAL_83;
    now.SerialSource = UAS_ID_SERIAL_83;
    CHECK_EQ(UasIdMatch(&was, &now), 1, "the designator page selected");
    now.SerialSource = UAS_ID_SERIAL_USB;
    CHECK_EQ(UasIdMatch(&was, &now), 0, "the source changed");
    was.SerialSource = 0;
    now.SerialSource = 0;
    CHECK_EQ(UasIdMatch(&was, &now), 0, "no serial source");
    id_fixed(&was);
    id_fixed(&now);
    now.CapState = UAS_ID_CAP_NO_MEDIUM;
    CHECK_EQ(UasIdMatch(&was, &now), 0, "a fixed disk with no medium now");
    id_fixed(&now);
    was.CapState = UAS_ID_CAP_FAILED;
    now.CapState = UAS_ID_CAP_FAILED;
    CHECK_EQ(UasIdMatch(&was, &now), 0, "capacity unread both times");

    id_fixed(&was);
    id_fixed(&now);
    was.Removable = 1;
    now.Removable = 1;
    CHECK_EQ(UasIdMatch(&was, &now), 1, "same removable medium");
    was.CapState = UAS_ID_CAP_NO_MEDIUM;
    now.CapState = UAS_ID_CAP_NO_MEDIUM;
    CHECK_EQ(UasIdMatch(&was, &now), 1, "removable, empty both times");
    now.CapState = UAS_ID_CAP_VALID;
    CHECK_EQ(UasIdMatch(&was, &now), 0, "removable, a medium inserted");
    now.CapState = UAS_ID_CAP_NO_MEDIUM;
    now.Removable = 0;
    CHECK_EQ(UasIdMatch(&was, &now), 0, "the removable bit changed");
    CHECK_EQ(UasIdMatch(NULL, &now), 0, "no record");
    CHECK_EQ(UasIdBlockCrc((const UCHAR *)"123456789", 9), 0x8A1D76C4UL,
             "record 0094 shared block and big-endian length");
}

/*
 * Issue 26: XhciUasNoAtaPassThrough's answers. The CDB test is the
 * operation code alone, as Linux's uas.c under US_FL_NO_ATA_1X; the sense
 * is usb_stor_sense_invalidCDB's 5/24/00; and through the writers an
 * answered request uses, the forms come back as a drive without SAT gives
 * them: SCSI CHECK CONDITION with the sense, ATA Error 04h and Status 51h
 * with nothing moved, SMART not supported.
 */
static void test_no_ata(void)
{
    static const UCHAR ata16[16] = { 0x85, 0x08, 0x0E, 0, 0, 0, 1, 0, 0, 0,
                                     0, 0, 0, 0xA0, 0xEC, 0 };
    static const UCHAR ata12[12] = { 0xA1, 0x08, 0x0E, 0, 1, 0, 0, 0, 0xEC,
                                     0, 0, 0 };
    static const UCHAR read10[10] = { 0x28, 0 };
    static const UCHAR inquiry[6] = { 0x12, 0, 0, 0, 0x24, 0 };
    static const UCHAR want[18] = { 0x70, 0, 0x05, 0, 0, 0, 0, 10, 0, 0,
                                    0, 0, 0x24, 0x00, 0, 0, 0, 0 };
    UCHAR sense[32];
    ULONG n;

    CHECK_EQ(UasNoAtaCdb(ata16, 16), 1, "85h answered");
    CHECK_EQ(UasNoAtaCdb(ata12, 12), 1, "A1h answered");
    CHECK_EQ(UasNoAtaCdb(read10, 10), 0, "READ (10) sent");
    CHECK_EQ(UasNoAtaCdb(inquiry, 6), 0, "INQUIRY sent");
    CHECK_EQ(UasNoAtaCdb(NULL, 16), 0, "no CDB");
    CHECK_EQ(UasNoAtaCdb(ata16, 0), 0, "a zero length");

    memset(sense, 0xCC, sizeof(sense));
    n = UasInvalidCdbSense(sense, sizeof(sense));
    CHECK_EQ(n, UAS_INVALID_CDB_SENSE, "18 bytes of sense");
    CHECK(td_bytes_eq(sense, want, 18), "fixed, ILLEGAL REQUEST, 24h/00h");
    CHECK_EQ(sense[18], 0xCC, "nothing past it");
    memset(sense, 0xCC, sizeof(sense));
    CHECK_EQ(UasInvalidCdbSense(sense, 8), 8, "a short buffer: its room");
    CHECK(td_bytes_eq(sense, want, 8), "the first 8 bytes");
    CHECK_EQ(sense[8], 0xCC, "nothing past the room");
    CHECK_EQ(UasInvalidCdbSense(sense, 0), 0, "no room");
    CHECK_EQ(UasInvalidCdbSense(NULL, 18), 0, "no buffer");

}

/* Issue 26, XhciUasFastReset: when a timeout skips the ABORT TASK, and when
 * a final IU's data cancel asks for transport recovery. */
static void test_fast_reset(void)
{
    /* (fast, armed, progress, now, abortAt, startedAt) */
    CHECK_EQ(UasFastResetDue(0, 1, 0, 110, 100, 105), 0,
             "value 0: never, whatever the history");
    CHECK_EQ(UasFastResetDue(1, 0, 0, 110, 100, 105), 0,
             "no answered abort yet: the first timeout keeps ABORT TASK");
    CHECK_EQ(UasFastResetDue(1, 1, 0, 110, 100, 105), 1,
             "a second timeout after an answered abort, no progress: reset");
    CHECK_EQ(UasFastResetDue(1, 1, 1, 110, 100, 105), 0,
             "a command ended GOOD since: ABORT TASK again");
    CHECK_EQ(UasFastResetDue(1, 1, 0, 220, 100, 105), 1,
             "120 s after the abort: still inside the window");
    CHECK_EQ(UasFastResetDue(1, 1, 0, 221, 100, 105), 0,
             "121 s after: outside the window");
    CHECK_EQ(UasFastResetDue(1, 1, 0, 110, 100, 100), 1,
             "started in the abort's second: after it");
    CHECK_EQ(UasFastResetDue(1, 1, 0, 110, 100, 99), 0,
             "started before the abort: that abort's own aftermath");
    CHECK_EQ(UasFastResetDue(1, 1, 0, 5, 0xFFFFFFF0UL, 2), 1,
             "the seconds count wrapped: still 21 s after, started after");
    CHECK_EQ(UasFastResetDue(1, 1, 0, 5, 0xFFFFFFF0UL, 0xFFFFFFEFUL), 0,
             "wrapped, started a second before the abort");

    /* (fast, final, dataOutstanding, waited) */
    CHECK_EQ(UasFinalCancelDue(1, 1, 1, 5), 1, "5 s for the data cancel");
    CHECK_EQ(UasFinalCancelDue(1, 1, 1, 4), 0, "4 s: still waiting");
    CHECK_EQ(UasFinalCancelDue(0, 1, 1, 100), 0, "value 0: never");
    CHECK_EQ(UasFinalCancelDue(1, 0, 1, 100), 0, "no final IU: the timeout's");
    CHECK_EQ(UasFinalCancelDue(1, 1, 0, 100), 0, "no data outstanding");
}

/* Task 49.39 (design record 13 section 16.15): a timeout with the status
 * in. (final, dataOutstanding, finalAge) at the command's own deadline. */
static void test_final_timeout(void)
{
    CHECK_EQ(UasFinalTimeoutDue(1, 1, 30), UAS_FINAL_TIMEOUT_RESET,
             "final GOOD long in, data still busy: the device reset");
    CHECK_EQ(UasFinalTimeoutDue(1, 1, 2), UAS_FINAL_TIMEOUT_RESET,
             "final IU two ticks old, data outstanding: reset");
    CHECK_EQ(UasFinalTimeoutDue(1, 1, 1), UAS_FINAL_TIMEOUT_WAIT,
             "final IU one tick old: held, the data may follow");
    CHECK_EQ(UasFinalTimeoutDue(1, 1, 0), UAS_FINAL_TIMEOUT_WAIT,
             "final IU at the deadline: held");
    CHECK_EQ(UasFinalTimeoutDue(1, 0, 30), UAS_FINAL_TIMEOUT_NONE,
             "final IU in and the data back: not this rule");
    CHECK_EQ(UasFinalTimeoutDue(1, 0, 0), UAS_FINAL_TIMEOUT_NONE,
             "status then data inside the timeout: nothing outstanding");
    CHECK_EQ(UasFinalTimeoutDue(0, 1, 30), UAS_FINAL_TIMEOUT_NONE,
             "no final IU (a READ still streaming): ABORT TASK");
    CHECK_EQ(UasFinalTimeoutDue(0, 0, 0), UAS_FINAL_TIMEOUT_NONE,
             "neither: the ordinary timeout");
    CHECK_EQ(UasFinalTimeoutDue(1, 1, 0xFFFFFFFFUL),
             UAS_FINAL_TIMEOUT_RESET,
             "the age is a difference of seconds: any large one resets");
}

/* Task 49.39 (design record 13 section 16.17): a drive a reset does not
 * bring back, given up. */
static void test_final_giveup(void)
{
    CHECK_EQ(UasFinalGiveUpDue(0), 0, "no reset yet: the first is taken");
    CHECK_EQ(UasFinalGiveUpDue(1), 0, "one reset: the second is taken");
    CHECK_EQ(UasFinalGiveUpDue(2), 0, "two resets: the third is taken");
    CHECK_EQ(UasFinalGiveUpDue(3), 1, "three: no fourth, given up");
    CHECK_EQ(UasFinalGiveUpDue(4), 1, "past the limit: given up");
    CHECK_EQ(UasFinalGiveUpDue(0xFFFFFFFFUL), 1, "any large count");
    CHECK_EQ(UAS_FINAL_RESET_LIMIT, 3, "the limit is three");
    CHECK_EQ(UasDataDelivered(1, 512), 1, "data delivered clears");
    CHECK_EQ(UasDataDelivered(1, 1), 1, "a short transfer with a byte");
    CHECK_EQ(UasDataDelivered(1, 0), 0,
             "no byte (a GOOD with no data phase): not cleared");
    CHECK_EQ(UasDataDelivered(0, 512), 0, "a failed transfer: not cleared");
    {
        ULONG c[UAS_FINAL_DIRS];

        /* Two read resets, one write reset, a good write: the reads'
         * count survives, and the third read reset is the give-up. */
        c[0] = 0;
        c[1] = 0;
        UasFinalCount(c, UAS_FINAL_DIR_IN);
        UasFinalCount(c, UAS_FINAL_DIR_IN);
        UasFinalCount(c, UAS_FINAL_DIR_OUT);
        UasFinalClear(c, UAS_FINAL_DIR_OUT);
        CHECK_EQ(c[0], 2, "the write's data leaves the reads' count");
        CHECK_EQ(c[1], 0, "and clears the writes' own");
        CHECK_EQ(UasFinalDue(c, UAS_FINAL_DIR_IN), 0,
                 "a third read reset is still taken");
        UasFinalCount(c, UAS_FINAL_DIR_IN);
        CHECK_EQ(UasFinalDue(c, UAS_FINAL_DIR_IN), 1,
                 "three read resets: the next read's is the give-up");
        CHECK_EQ(UasFinalDue(c, UAS_FINAL_DIR_OUT), 0,
                 "a write's reset is counted by writes alone");
        UasFinalClear(c, UAS_FINAL_DIR_OUT);
        UasFinalCount(c, UAS_FINAL_DIR_OUT);
        UasFinalClear(c, UAS_FINAL_DIR_OUT);
        CHECK_EQ(UasFinalDue(c, UAS_FINAL_DIR_IN), 1,
                 "whatever the writes do, the reads stay given up");
        /* The mirror: write resets, reads delivered. */
        c[0] = 0;
        c[1] = 0;
        UasFinalCount(c, UAS_FINAL_DIR_OUT);
        UasFinalCount(c, UAS_FINAL_DIR_OUT);
        UasFinalCount(c, UAS_FINAL_DIR_IN);
        UasFinalClear(c, UAS_FINAL_DIR_IN);
        CHECK_EQ(c[1], 2, "a read's data leaves the writes' count");
        UasFinalCount(c, UAS_FINAL_DIR_OUT);
        CHECK_EQ(UasFinalDue(c, UAS_FINAL_DIR_OUT), 1,
                 "three write resets: the next write's is the give-up");
        CHECK_EQ(UasFinalDue(c, UAS_FINAL_DIR_IN), 0,
                 "and a read's reset is still taken");
        /* One reset for both directions at once counts each. */
        c[0] = 0;
        c[1] = 0;
        UasFinalCount(c, UAS_FINAL_DIR_IN | UAS_FINAL_DIR_OUT);
        CHECK_EQ(c[0] == 1 && c[1] == 1, 1, "a reset for both counts both");
        UasFinalClear(c, UAS_FINAL_DIR_IN);
        CHECK_EQ(c[0] == 0 && c[1] == 1, 1, "data in clears in alone");
        UasFinalClear(c, UAS_FINAL_DIR_IN | UAS_FINAL_DIR_OUT);
        CHECK_EQ(c[0] == 0 && c[1] == 0, 1, "a replug (start) clears both");
        c[0] = 2;
        c[1] = 3;
        CHECK_EQ(UasFinalDue(c, UAS_FINAL_DIR_IN | UAS_FINAL_DIR_OUT), 1,
                 "a reset for both: either direction at the limit");
        c[0] = 0xFFFFFFFFUL;
        UasFinalCount(c, UAS_FINAL_DIR_IN);
        CHECK_EQ(c[0], 0xFFFFFFFFUL, "the count saturates");
        CHECK_EQ(UasFinalDue(c, 0), 0, "no direction asking: no give-up");
    }
}

/* Task 49.39 (design record 13 section 16.16): the drive's own refusal of
 * ATA PASS-THROUGH, replayed per operation code. */
static void test_ata_replay(void)
{
    UCHAR a1[12];
    UCHAR c85[16];
    UCHAR rd10[10];
    UCHAR fixed[18];
    UCHAR desc[8];
    UCHAR out[18];
    ULONG n;

    memset(a1, 0, sizeof(a1));
    a1[0] = 0xA1;
    memset(c85, 0, sizeof(c85));
    c85[0] = 0x85;
    memset(rd10, 0, sizeof(rd10));
    rd10[0] = 0x28;
    memset(fixed, 0, sizeof(fixed));
    fixed[0] = 0x70;
    fixed[2] = 0x05;
    fixed[7] = 10;
    fixed[12] = 0x20;
    memset(desc, 0, sizeof(desc));
    desc[0] = 0x72;
    desc[1] = 0x05;
    desc[2] = 0x20;

    CHECK_EQ(UasAtaBit(a1, 12), UAS_ATA_REFUSED_12, "A1h is (12)");
    CHECK_EQ(UasAtaBit(c85, 16), UAS_ATA_REFUSED_16, "85h is (16)");
    CHECK_EQ(UasAtaBit(rd10, 10), 0, "READ (10) is neither");
    CHECK_EQ(UasAtaBit(NULL, 0), 0, "no CDB");

    CHECK_EQ(UasAtaRefusal(a1, 12, UAS_SCSI_CHECK_CONDITION, fixed, 18),
             UAS_ATA_REFUSED_12, "(12) refused 5/20/00, fixed sense: latch");
    CHECK_EQ(UasAtaRefusal(c85, 16, UAS_SCSI_CHECK_CONDITION, desc, 8),
             UAS_ATA_REFUSED_16, "(16) refused, descriptor sense: latch");
    CHECK_EQ(UasAtaRefusal(a1, 12, 0, fixed, 18), 0,
             "GOOD never latches");
    CHECK_EQ(UasAtaRefusal(rd10, 10, UAS_SCSI_CHECK_CONDITION, fixed, 18),
             0, "another command's 5/20/00 is not this");
    fixed[12] = 0x24;
    CHECK_EQ(UasAtaRefusal(a1, 12, UAS_SCSI_CHECK_CONDITION, fixed, 18), 0,
             "5/24/00 (a field) does not latch");
    fixed[12] = 0x20;
    fixed[13] = 0x01;
    CHECK_EQ(UasAtaRefusal(a1, 12, UAS_SCSI_CHECK_CONDITION, fixed, 18), 0,
             "5/20/01 does not latch");
    fixed[13] = 0x00;
    fixed[2] = 0x06;
    CHECK_EQ(UasAtaRefusal(a1, 12, UAS_SCSI_CHECK_CONDITION, fixed, 18), 0,
             "another sense key does not latch");
    fixed[2] = 0x05;
    CHECK_EQ(UasAtaRefusal(a1, 12, UAS_SCSI_CHECK_CONDITION, fixed, 13), 0,
             "fixed sense too short to hold ASCQ");
    CHECK_EQ(UasAtaRefusal(a1, 12, UAS_SCSI_CHECK_CONDITION, NULL, 0), 0,
             "no sense");
    CHECK_EQ(UasAtaRefusal(a1, 12, UAS_SCSI_CHECK_CONDITION, desc, 3), 0,
             "descriptor sense too short");

    memset(out, 0xEE, sizeof(out));
    n = UasInvalidOpcodeSense(out, sizeof(out));
    CHECK_EQ(n, UAS_INVALID_CDB_SENSE, "the whole fixed sense");
    CHECK_EQ(UasAtaRefusal(a1, 12, UAS_SCSI_CHECK_CONDITION, out, n),
             UAS_ATA_REFUSED_12, "the replayed answer is the refusal");
    CHECK_EQ(out[7], UAS_INVALID_CDB_SENSE - 8, "its additional length");
    memset(out, 0xEE, sizeof(out));
    n = UasInvalidOpcodeSense(out, 5);
    CHECK_EQ(n, 5, "held to the room");
    CHECK_EQ(out[5], 0xEE, "nothing past the room");
    CHECK_EQ(UasInvalidOpcodeSense(NULL, 18), 0, "no buffer");
}

/* ------------------------------------------------------------------ */
/* Task 50.20 (design record 17 section 4.12.10, section 8)             */
/* ------------------------------------------------------------------ */

static void test_stream_recovery(void)
{
    /* The reason and the barrier. */
    CHECK_EQ(UasStreamOnCancel(0, 1, 0), 0UL,
             "no contract (unflagged): today's cancel");
    CHECK_EQ(UasStreamOnCancel(1, 0, 0), 0UL,
             "the command pipe's transfer: no stream, nothing owed");
    CHECK_EQ(UasStreamOnCancel(1, 1, 0), UAS_SO_OWE | UAS_SO_ASK,
             "a refusal's data-in cancel: owed, the worker asked for");
    CHECK_EQ(UasStreamOnCancel(1, 1, 1), UAS_SO_OWE,
             "a recovery's own cancel: joins it, nothing new asked");

    /* A stop's cancels (Started clear, so the contract is not passed in):
     * nothing owed, no worker. */
    CHECK_EQ(UasStreamOnCancel(0, 1, 0), 0UL,
             "a cancel of the engine's stop: owes nothing");

    /* The pump's barrier: (recovering, streamOwed, phase, ended). */
    CHECK_EQ(UasPumpBarrier(0, 0, 0, 0), 0UL, "nothing owed: runs");
    CHECK_EQ(UasPumpBarrier(1, 0, 0, 0), 1UL, "a recovery runs: stops");
    CHECK_EQ(UasPumpBarrier(0, 1, 0, 0), 1UL, "the stream recovery owed: stops");
    CHECK_EQ(UasPumpBarrier(1, 1, 1, 0), 0UL,
             "the command phase: its own marked requests start");
    CHECK_EQ(UasPumpBarrier(0, 1, 0, 1), 0UL,
             "owed but Dead or gone: the queue is failed, not left pending");
    CHECK_EQ(UasPumpBarrier(1, 1, 0, 1), 1UL,
             "Dead while the worker still runs: its end drains it");

    /* The proof: (active, tmf, quarantined, tmfFailed, cancelsBack,
     * finalBusy, budgetGone). */
    CHECK_EQ(UasStreamProof(0, 0, 0, 0, 0, 0, 0), UAS_SP_WAIT,
             "a cancelled transfer not back: wait");
    CHECK_EQ(UasStreamProof(0, 0, 0, 0, 0, 0, 1), UAS_SP_RESET,
             "not back within the budget: the reset");
    CHECK_EQ(UasStreamProof(0, 0, 0, 0, 1, 0, 0), UAS_SP_RECYCLE,
             "the refusal alone: every task ended, the recycle");
    CHECK_EQ(UasStreamProof(0, 0, 0, 0, 1, 1, 0), UAS_SP_WAIT,
             "a FINAL slot's uncancelled transfer still busy: wait, though "
             "every cancel is back");
    CHECK_EQ(UasStreamProof(0, 0, 0, 0, 1, 1, 1), UAS_SP_RESET,
             "FINAL-busy past the budget: the reset");
    CHECK_EQ(UasStreamProof(1, 0, 0, 0, 1, 0, 0), UAS_SP_RESET,
             "another command alive (a copy loop's read): the reset");
    CHECK_EQ(UasStreamProof(3, 0, 0, 0, 0, 1, 0), UAS_SP_RESET,
             "commands alive: the reset at once, no wait");
    CHECK_EQ(UasStreamProof(0, 1, 0, 0, 1, 0, 0), UAS_SP_RESET,
             "a task management slot alive: the reset");
    CHECK_EQ(UasStreamProof(0, 0, 1, 0, 1, 0, 0), UAS_SP_RESET,
             "a tag in quarantine (an unanswered TMF): the reset");
    CHECK_EQ(UasStreamProof(0, 0, 0, 1, 1, 0, 0), UAS_SP_RESET,
             "a TMF answered but not an applicable success: the reset");
    CHECK_EQ(UasStreamProof(0, 0, 0, 0, 1, 0, 1), UAS_SP_RECYCLE,
             "settled just as the budget ran out: the proof decides");

    /* Reset before wait: each reset condition wins over cancels not back
     * and over a FINAL slot's busy transfer. */
    CHECK_EQ(UasStreamProof(0, 1, 0, 0, 0, 0, 0), UAS_SP_RESET,
             "a TMF slot with cancels outstanding: the reset, no wait");
    CHECK_EQ(UasStreamProof(0, 1, 0, 0, 1, 1, 0), UAS_SP_RESET,
             "a TMF slot with FINAL-busy: the reset, no wait");
    CHECK_EQ(UasStreamProof(0, 0, 1, 0, 0, 0, 0), UAS_SP_RESET,
             "quarantine with cancels outstanding: the reset");
    CHECK_EQ(UasStreamProof(0, 0, 1, 0, 1, 1, 0), UAS_SP_RESET,
             "quarantine with FINAL-busy: the reset");
    CHECK_EQ(UasStreamProof(0, 0, 0, 1, 0, 0, 0), UAS_SP_RESET,
             "an unsuccessful TMF with cancels outstanding: the reset");
    CHECK_EQ(UasStreamProof(0, 0, 0, 1, 1, 1, 0), UAS_SP_RESET,
             "an unsuccessful TMF with FINAL-busy: the reset");
    CHECK_EQ(UasStreamProof(2, 0, 0, 0, 0, 0, 0), UAS_SP_RESET,
             "commands alive with cancels outstanding: the reset");

    /* The command phase after the driver's own port reset:
     * (answer, device answers so far, resource failures so far). */
    CHECK_EQ(UasRecoveryPhaseNext(UAS_RP_A_GOOD, 1, 0), UAS_RP_DONE,
             "GOOD: the LUN is ready");
    CHECK_EQ(UasRecoveryPhaseNext(UAS_RP_A_ATTENTION, 1, 0), UAS_RP_AGAIN,
             "the reset's UNIT ATTENTION: again");
    CHECK_EQ(UasRecoveryPhaseNext(UAS_RP_A_ATTENTION, 3, 0), UAS_RP_AGAIN,
             "a third attention: again");
    CHECK_EQ(UasRecoveryPhaseNext(UAS_RP_A_ATTENTION, 4, 0), UAS_RP_DONE,
             "the fourth: the phase ends, an attention maybe pending");
    CHECK_EQ(UasRecoveryPhaseNext(UAS_RP_A_OTHER, 1, 0), UAS_RP_DONE,
             "another device answer (NOT READY, a RESPONSE IU): done");
    CHECK_EQ(UasRecoveryPhaseNext(UAS_RP_A_RESOURCE, 0, 1), UAS_RP_RETRY,
             "a first allocation or admission failure: once more");
    CHECK_EQ(UasRecoveryPhaseNext(UAS_RP_A_RESOURCE, 0, 2), UAS_RP_FAILED,
             "a second: the failed reset's path");
    CHECK_EQ(UasRecoveryPhaseNext(UAS_RP_A_RESOURCE, 2, 1), UAS_RP_RETRY,
             "a first resource failure after attentions: once more");
    CHECK_EQ(UasRecoveryPhaseNext(UAS_RP_A_TRANSPORT, 0, 0), UAS_RP_FAILED,
             "a transport failure: no answer, failed at once");
    CHECK_EQ(UasRecoveryPhaseNext(UAS_RP_A_DEADLINE, 0, 0), UAS_RP_FAILED,
             "the deadline before any answer: failed");
    CHECK_EQ(UasRecoveryPhaseNext(UAS_RP_A_DEADLINE, 2, 1), UAS_RP_FAILED,
             "the deadline after attentions: failed");
    CHECK_EQ(UasRecoveryPhaseNext(9UL, 0, 0), UAS_RP_FAILED,
             "an unknown outcome: never taken for an answer");
}

static void test_handshake_client(void)
{
    CHECK_EQ(UasStreamsContract(3, 3), UAS_SC_CONTRACT,
             "all three opens acknowledged");
    CHECK_EQ(UasStreamsContract(0, 3), UAS_SC_LEGACY, "none: legacy");
    CHECK_EQ(UasStreamsContract(2, 3), UAS_SC_FAULT,
             "two of three: a bus fault, the start fails");
    CHECK_EQ(UasStreamsContract(1, 3), UAS_SC_FAULT, "one of three");
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuastdBody)
{
    test_handshake_client();
    test_stream_recovery();
    test_tele();
    test_sense_class();
    test_vpd_list();
    test_id_match();
    test_no_ata();
    test_fast_reset();
    test_final_timeout();
    test_final_giveup();
    test_ata_replay();

    printf("\n%d checks, %d failures\n", checks, failures);
    return failures;
}
