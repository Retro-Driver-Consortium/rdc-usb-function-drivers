/*
 * rdcuscmt.c - the host test of the SCSI command helpers (design record
 * 0025; src/common/rdcuscmd.c): every command block byte for byte against
 * the layout written out here from SPC-4 and SBC-3, what each builder
 * refuses and that a refused block is left as it was, and the decoders on
 * whole, short and odd answers.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <string.h>
#include "rdcuscmd.h"

static int checks;
static int failures;

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL: %s\n", what);
    }
}

static unsigned char cdb[RDCU_SCMD_CDB_MAX + 4];

static void fill(void)
{
    memset(cdb, 0xEE, sizeof(cdb));
}

/* The block is `want` of `n` bytes, and every byte after it untouched. */
static int is(const unsigned char *want, unsigned int n)
{
    unsigned int i;
    if (memcmp(cdb, want, n) != 0) {
        for (i = 0; i < n; i++) {
            printf("  [%u] %02X want %02X\n", i, cdb[i], want[i]);
        }
        return 0;
    }
    for (i = n; i < sizeof(cdb); i++) {
        if (cdb[i] != 0xEE) {
            printf("  [%u] %02X past the block\n", i, cdb[i]);
            return 0;
        }
    }
    return 1;
}

static int untouched(void)
{
    unsigned int i;
    for (i = 0; i < sizeof(cdb); i++) {
        if (cdb[i] != 0xEE) {
            return 0;
        }
    }
    return 1;
}

static void TestBuilders(void)
{
    static const unsigned char tur[6] = { 0x00, 0, 0, 0, 0, 0 };
    static const unsigned char rs[6] = { 0x03, 0x00, 0, 0, 18, 0 };
    static const unsigned char rsd[6] = { 0x03, 0x01, 0, 0, 252, 0 };
    static const unsigned char inq[6] = { 0x12, 0x00, 0x00, 0x00, 36, 0 };
    static const unsigned char inqv[6] = { 0x12, 0x01, 0x80, 0x01, 0x02, 0 };
    static const unsigned char ms6[6] = { 0x1A, 0x08, 0x3F, 0x00, 192, 0 };
    static const unsigned char ms6p[6] = { 0x1A, 0x00, 0x88, 0x00, 0xFF, 0 };
    static const unsigned char ms10[10] = { 0x5A, 0x00, 0x3F, 0x00, 0, 0, 0, 0x00, 0xC0, 0 };
    static const unsigned char ms10s[10] = { 0x5A, 0x08, 0xDC, 0x01, 0, 0, 0, 0x12, 0x34, 0 };
    static const unsigned char ssu[6] = { 0x1B, 0x00, 0, 0, 0x02, 0 };
    static const unsigned char ssui[6] = { 0x1B, 0x01, 0, 0, 0x01, 0 };
    static const unsigned char pa0[6] = { 0x1E, 0, 0, 0, 0x00, 0 };
    static const unsigned char pa1[6] = { 0x1E, 0, 0, 0, 0x01, 0 };
    static const unsigned char rc10[10] = { 0x25, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    static const unsigned char rc16[16] = { 0x9E, 0x10, 0, 0, 0, 0, 0, 0, 0, 0, 0x00, 0x00, 0x00, 0x20, 0, 0 };
    static const unsigned char rc16b[16] = { 0x9E, 0x10, 0, 0, 0, 0, 0, 0, 0, 0, 0x12, 0x34, 0x56, 0x78, 0, 0 };
    static const unsigned char r10[10] = { 0x28, 0, 0x12, 0x34, 0x56, 0x78, 0, 0xAB, 0xCD, 0 };
    static const unsigned char w10[10] = { 0x2A, 0, 0xFF, 0xFF, 0xFF, 0xFE, 0, 0xFF, 0xFF, 0 };
    static const unsigned char r12[12] = { 0xA8, 0, 0x00, 0x00, 0x10, 0x00, 0x00, 0x01, 0x00, 0x00, 0, 0 };
    static const unsigned char w12[12] = { 0xAA, 0, 0x89, 0xAB, 0xCD, 0xEF, 0x01, 0x23, 0x45, 0x67, 0, 0 };
    static const unsigned char r16[16] = { 0x88, 0, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x08, 0, 0 };
    static const unsigned char w16[16] = { 0x8A, 0, 0xDE, 0xAD, 0xBE, 0xEF, 0x01, 0x02, 0x03, 0x04, 0x00, 0x01, 0x00, 0x00, 0, 0 };
    static const unsigned char sc[10] = { 0x35, 0x00, 0, 0, 0, 0, 0, 0, 0, 0 };
    static const unsigned char sci[10] = { 0x35, 0x02, 0x00, 0x01, 0x02, 0x03, 0, 0x04, 0x05, 0 };

    fill(); check(RdcuScmdTestUnitReady(cdb) == 6 && is(tur, 6), "TEST UNIT READY");
    fill(); check(RdcuScmdRequestSense(cdb, 18, 0) == 6 && is(rs, 6), "REQUEST SENSE, 18 bytes, fixed");
    fill(); check(RdcuScmdRequestSense(cdb, 252, 7) == 6 && is(rsd, 6), "REQUEST SENSE, 252 bytes, DESC");
    fill(); check(RdcuScmdRequestSense(cdb, 256, 0) == 0 && untouched(), "REQUEST SENSE of 256 refused, block untouched");
    fill(); check(RdcuScmdRequestSense(cdb, 255, 0) == 6 && cdb[4] == 0xFF, "REQUEST SENSE of 255 built");

    fill(); check(RdcuScmdInquiry(cdb, 0, 0, 36) == 6 && is(inq, 6), "INQUIRY, standard, 36 bytes");
    fill(); check(RdcuScmdInquiry(cdb, 1, 0x80, 0x102) == 6 && is(inqv, 6), "INQUIRY, page 80h, a 16-bit length");
    fill(); check(RdcuScmdInquiry(cdb, 0, 0x80, 36) == 0 && untouched(), "INQUIRY with a page and no EVPD refused");
    fill(); check(RdcuScmdInquiry(cdb, 1, 0x100, 36) == 0 && untouched(), "INQUIRY of page 100h refused");
    fill(); check(RdcuScmdInquiry(cdb, 0, 0, 0x10000UL) == 0 && untouched(), "INQUIRY of 10000h bytes refused");
    fill(); check(RdcuScmdInquiry(cdb, 0, 0, 0xFFFFUL) == 6 && cdb[3] == 0xFF && cdb[4] == 0xFF, "INQUIRY of FFFFh bytes built");

    fill(); check(RdcuScmdModeSense6(cdb, 1, 0, 0x3F, 0, 192) == 6 && is(ms6, 6), "MODE SENSE(6), DBD, every page, 192");
    fill(); check(RdcuScmdModeSense6(cdb, 0, 2, 0x08, 0, 255) == 6 && is(ms6p, 6), "MODE SENSE(6), defaults of page 8");
    fill(); check(RdcuScmdModeSense6(cdb, 0, 0, 0x3F, 0, 256) == 0 && untouched(), "MODE SENSE(6) of 256 refused");
    fill(); check(RdcuScmdModeSense6(cdb, 0, 4, 0x3F, 0, 8) == 0 && untouched(), "MODE SENSE(6), page control 4 refused");
    fill(); check(RdcuScmdModeSense6(cdb, 0, 0, 0x40, 0, 8) == 0 && untouched(), "MODE SENSE(6), page 40h refused");
    fill(); check(RdcuScmdModeSense6(cdb, 0, 0, 0x3F, 0x100, 8) == 0 && untouched(), "MODE SENSE(6), subpage 100h refused");
    fill(); check(RdcuScmdModeSense10(cdb, 0, 0, 0x3F, 0, 192) == 10 && is(ms10, 10), "MODE SENSE(10), every page, 192");
    fill(); check(RdcuScmdModeSense10(cdb, 1, 3, 0x1C, 1, 0x1234) == 10 && is(ms10s, 10), "MODE SENSE(10), saved, page 1Ch subpage 1");
    fill(); check(RdcuScmdModeSense10(cdb, 0, 0, 0x3F, 0, 0x10000UL) == 0 && untouched(), "MODE SENSE(10) of 10000h refused");
    fill(); check(RdcuScmdModeSense10(cdb, 0, 0, 0x40, 0, 8) == 0 && untouched(), "MODE SENSE(10), page 40h refused");

    fill(); check(RdcuScmdStartStop(cdb, 0, 1, 0) == 6 && is(ssu, 6), "START STOP UNIT, eject");
    fill(); check(RdcuScmdStartStop(cdb, 5, 0, 9) == 6 && is(ssui, 6), "START STOP UNIT, immediate start");
    fill(); check(RdcuScmdPreventAllow(cdb, 0) == 6 && is(pa0, 6), "PREVENT ALLOW, allowed");
    fill(); check(RdcuScmdPreventAllow(cdb, 1) == 6 && is(pa1, 6), "PREVENT ALLOW, prevented");
    fill(); check(RdcuScmdPreventAllow(cdb, 2) == 0 && untouched(), "PREVENT ALLOW 2 refused");

    fill(); check(RdcuScmdReadCapacity10(cdb) == 10 && is(rc10, 10), "READ CAPACITY(10)");
    fill(); check(RdcuScmdReadCapacity16(cdb, 32) == 16 && is(rc16, 16), "READ CAPACITY(16), 32 bytes");
    fill(); check(RdcuScmdReadCapacity16(cdb, 0x12345678UL) == 16 && is(rc16b, 16), "READ CAPACITY(16), a 32-bit length");

    fill(); check(RdcuScmdReadWrite(cdb, RDCU_SCMD_READ, 10, 0, 0x12345678UL, 0xABCD) == 10 && is(r10, 10), "READ(10)");
    fill(); check(RdcuScmdReadWrite(cdb, RDCU_SCMD_WRITE, 10, 0, 0xFFFFFFFEUL, 0xFFFF) == 10 && is(w10, 10), "WRITE(10), the largest count");
    fill(); check(RdcuScmdReadWrite(cdb, RDCU_SCMD_READ, 10, 0, 0, 0x10000UL) == 0 && untouched(), "READ(10) of 10000h blocks refused");
    fill(); check(RdcuScmdReadWrite(cdb, RDCU_SCMD_READ, 10, 1, 0, 1) == 0 && untouched(), "READ(10) past 32 bits refused");
    fill(); check(RdcuScmdReadWrite(cdb, RDCU_SCMD_READ, 12, 0, 0x1000, 0x10000UL) == 12 && is(r12, 12), "READ(12), a count past 16 bits");
    fill(); check(RdcuScmdReadWrite(cdb, RDCU_SCMD_WRITE, 12, 0, 0x89ABCDEFUL, 0x01234567UL) == 12 && is(w12, 12), "WRITE(12)");
    fill(); check(RdcuScmdReadWrite(cdb, RDCU_SCMD_WRITE, 12, 2, 0, 1) == 0 && untouched(), "WRITE(12) past 32 bits refused");
    fill(); check(RdcuScmdReadWrite(cdb, RDCU_SCMD_READ, 16, 1, 0, 8) == 16 && is(r16, 16), "READ(16) at 2 TB");
    fill(); check(RdcuScmdReadWrite(cdb, RDCU_SCMD_WRITE, 16, 0xDEADBEEFUL, 0x01020304UL, 0x10000UL) == 16 && is(w16, 16), "WRITE(16)");
    fill(); check(RdcuScmdReadWrite(cdb, RDCU_SCMD_READ, 6, 0, 0, 1) == 0 && untouched(), "a size of 6 refused");
    fill(); check(RdcuScmdReadWrite(cdb, RDCU_SCMD_READ, 11, 0, 0, 1) == 0 && untouched(), "a size of 11 refused");
    fill(); check(RdcuScmdReadWrite(cdb, 2, 10, 0, 0, 1) == 0 && untouched(), "a direction of 2 refused");

    fill(); check(RdcuScmdSyncCache10(cdb, 0, 0, 0) == 10 && is(sc, 10), "SYNCHRONIZE CACHE(10), every block");
    fill(); check(RdcuScmdSyncCache10(cdb, 1, 0x00010203UL, 0x0405) == 10 && is(sci, 10), "SYNCHRONIZE CACHE(10), immediate, a range");
    fill(); check(RdcuScmdSyncCache10(cdb, 0, 0, 0x10000UL) == 0 && untouched(), "SYNCHRONIZE CACHE(10) of 10000h refused");
}

static void TestSense(void)
{
    unsigned char s[32];
    RDCU_SCMD_SENSE r;

    /* Fixed, 18 bytes, VALID set: NOT READY, MEDIUM NOT PRESENT, TRAY OPEN. */
    memset(s, 0, sizeof(s));
    s[0] = 0xF0; s[2] = 0xE2; s[7] = 10; s[12] = 0x3A; s[13] = 0x02;
    check(RdcuScmdSense(s, 18, &r) == RDCU_SCMD_SENSE_FIXED, "fixed: its format");
    check(r.Key == 2 && r.Asc == 0x3A && r.Ascq == 0x02 && r.Deferred == 0, "fixed: key, code, qualifier; the flags of byte 2 dropped");
    check(r.Given == (RDCU_SCMD_GIVEN_KEY | RDCU_SCMD_GIVEN_ASC | RDCU_SCMD_GIVEN_ASCQ), "fixed: all three given");

    /* Deferred. */
    s[0] = 0x71;
    check(RdcuScmdSense(s, 18, &r) == RDCU_SCMD_SENSE_FIXED && r.Deferred == 1, "fixed 71h: deferred");

    /* 13 bytes: the code, no qualifier. */
    s[0] = 0x70;
    check(RdcuScmdSense(s, 13, &r) == RDCU_SCMD_SENSE_FIXED && r.Asc == 0x3A && r.Ascq == 0 &&
          r.Given == (RDCU_SCMD_GIVEN_KEY | RDCU_SCMD_GIVEN_ASC), "fixed, 13 bytes: the qualifier not given");

    /* 12 bytes: neither. */
    check(RdcuScmdSense(s, 12, &r) == RDCU_SCMD_SENSE_FIXED && r.Asc == 0 && r.Given == RDCU_SCMD_GIVEN_KEY,
          "fixed, 12 bytes: key only");

    /* 18 received, but an additional length of 4: 12 bytes are the sense data. */
    s[7] = 4;
    check(RdcuScmdSense(s, 18, &r) == RDCU_SCMD_SENSE_FIXED && r.Given == RDCU_SCMD_GIVEN_KEY && r.Asc == 0 && r.Ascq == 0,
          "fixed, additional length 4: code and qualifier past it not given");
    s[7] = 5;
    check(RdcuScmdSense(s, 18, &r) == RDCU_SCMD_SENSE_FIXED && r.Given == (RDCU_SCMD_GIVEN_KEY | RDCU_SCMD_GIVEN_ASC) &&
          r.Asc == 0x3A, "fixed, additional length 5: the code within it");
    s[7] = 0xFF;
    check(RdcuScmdSense(s, 14, &r) == RDCU_SCMD_SENSE_FIXED && r.Ascq == 0x02, "fixed, a long additional length: bounded by what was received");

    /* 7 bytes: byte 7 not received, so no bound read from it. */
    memset(s, 0, sizeof(s));
    s[0] = 0x70; s[2] = 0x06; s[7] = 0;
    check(RdcuScmdSense(s, 7, &r) == RDCU_SCMD_SENSE_FIXED && r.Key == 6 && r.Given == RDCU_SCMD_GIVEN_KEY,
          "fixed, 7 bytes: the key");
    check(RdcuScmdSense(s, 3, &r) == RDCU_SCMD_SENSE_FIXED && r.Key == 6, "fixed, 3 bytes: the key");
    check(RdcuScmdSense(s, 2, &r) == RDCU_SCMD_SENSE_NONE && r.Key == 0 && r.Given == 0, "fixed, 2 bytes: none");

    /* Descriptor format. */
    memset(s, 0, sizeof(s));
    s[0] = 0x72; s[1] = 0x05; s[2] = 0x24; s[3] = 0x00; s[7] = 0;
    check(RdcuScmdSense(s, 8, &r) == RDCU_SCMD_SENSE_DESCRIPTOR && r.Key == 5 && r.Asc == 0x24 && r.Ascq == 0 &&
          r.Given == (RDCU_SCMD_GIVEN_KEY | RDCU_SCMD_GIVEN_ASC | RDCU_SCMD_GIVEN_ASCQ) && r.Deferred == 0,
          "descriptor: key, code, qualifier, additional length 0 bounding none");
    s[0] = 0xF3; s[1] = 0xF4; s[2] = 0x44; s[3] = 0x10;
    check(RdcuScmdSense(s, 4, &r) == RDCU_SCMD_SENSE_DESCRIPTOR && r.Deferred == 1 && r.Key == 4 && r.Ascq == 0x10,
          "descriptor 73h: deferred, the key's low four bits");
    check(RdcuScmdSense(s, 3, &r) == RDCU_SCMD_SENSE_DESCRIPTOR && r.Asc == 0x44 && r.Ascq == 0 &&
          r.Given == (RDCU_SCMD_GIVEN_KEY | RDCU_SCMD_GIVEN_ASC), "descriptor, 3 bytes: no qualifier");
    check(RdcuScmdSense(s, 2, &r) == RDCU_SCMD_SENSE_DESCRIPTOR && r.Given == RDCU_SCMD_GIVEN_KEY, "descriptor, 2 bytes: the key");
    check(RdcuScmdSense(s, 1, &r) == RDCU_SCMD_SENSE_NONE && r.Given == 0, "descriptor, 1 byte: none");

    /* A response code of none of the four: read as fixed, and said so. */
    memset(s, 0, sizeof(s));
    s[0] = 0x00; s[2] = 0x03; s[7] = 10; s[12] = 0x11; s[13] = 0x00;
    check(RdcuScmdSense(s, 18, &r) == RDCU_SCMD_SENSE_OTHER && r.Key == 3 && r.Asc == 0x11 &&
          r.Given == (RDCU_SCMD_GIVEN_KEY | RDCU_SCMD_GIVEN_ASC | RDCU_SCMD_GIVEN_ASCQ) && r.Deferred == 0,
          "response code 00h: other, read as fixed");
    s[0] = 0x7F;
    check(RdcuScmdSense(s, 18, &r) == RDCU_SCMD_SENSE_OTHER && r.Deferred == 0, "response code 7Fh: other");

    check(RdcuScmdSense(0, 18, &r) == RDCU_SCMD_SENSE_NONE && r.Given == 0, "no data: none");
    check(RdcuScmdSense(s, 0, &r) == RDCU_SCMD_SENSE_NONE && r.Format == RDCU_SCMD_SENSE_NONE, "0 bytes: none");
}

static void TestInquiry(void)
{
    unsigned char d[36];
    RDCU_SCMD_INQUIRY q;

    memset(d, 0, sizeof(d));
    d[0] = 0x25; d[1] = 0x80; d[2] = 0x06; d[3] = 0xF2; d[4] = 31;
    check(RdcuScmdInquiryData(d, 36, &q) == 1, "INQUIRY data: decoded");
    check(q.Qualifier == 1 && q.Type == 5 && q.Removable == 1 && q.Version == 6 && q.Format == 2 && q.Length == 36,
          "INQUIRY data: qualifier, type, RMB, version, format, length");
    d[0] = 0x00; d[1] = 0x7F;
    check(RdcuScmdInquiryData(d, 5, &q) == 1 && q.Type == 0 && q.Removable == 0, "INQUIRY data, 5 bytes: a fixed disk");
    check(RdcuScmdInquiryData(d, 4, &q) == 0 && q.Length == 0 && q.Version == 0, "INQUIRY data, 4 bytes: refused, all 0");
    check(RdcuScmdInquiryData(0, 36, &q) == 0, "INQUIRY data, none: refused");
}

static void TestCapacity(void)
{
    unsigned char d[32];
    unsigned long a, b, c;

    memset(d, 0, sizeof(d));
    d[0] = 0x00; d[1] = 0x3F; d[2] = 0xFF; d[3] = 0xFF; d[6] = 0x02; d[7] = 0x00;
    check(RdcuScmdCapacity10(d, 8, &a, &b) == RDCU_SCMD_CAP_OK && a == 0x003FFFFFUL && b == 512, "READ CAPACITY(10): 2 GB of 512");
    d[0] = 0xFF; d[1] = 0xFF; d[2] = 0xFF; d[3] = 0xFF; d[6] = 0x10;
    check(RdcuScmdCapacity10(d, 8, &a, &b) == RDCU_SCMD_CAP_NEED16 && a == 0xFFFFFFFFUL && b == 4096,
          "READ CAPACITY(10) FFFFFFFFh: ask (16), both still given");
    d[3] = 0xFE;
    check(RdcuScmdCapacity10(d, 8, &a, &b) == RDCU_SCMD_CAP_OK && a == 0xFFFFFFFEUL, "READ CAPACITY(10) FFFFFFFEh: ok");
    check(RdcuScmdCapacity10(d, 7, &a, &b) == RDCU_SCMD_CAP_SHORT && a == 0 && b == 0, "READ CAPACITY(10), 7 bytes: short, 0");

    memset(d, 0, sizeof(d));
    d[3] = 0x01; d[4] = 0x23; d[5] = 0x45; d[6] = 0x67; d[7] = 0x89; d[10] = 0x02;
    check(RdcuScmdCapacity16(d, 12, &a, &b, &c) == RDCU_SCMD_CAP_OK && a == 1 && b == 0x23456789UL && c == 512,
          "READ CAPACITY(16): past 2 TB");
    check(RdcuScmdCapacity16(d, 11, &a, &b, &c) == RDCU_SCMD_CAP_SHORT && a == 0 && b == 0 && c == 0,
          "READ CAPACITY(16), 11 bytes: short, 0");
}

static void TestMode(void)
{
    unsigned char d[64];
    RDCU_SCMD_MODE m;

    /* MODE SENSE(6): length 23 (24 bytes), WP, one block descriptor of 8,
     * page 8 of 2 + 10 at 12. */
    memset(d, 0, sizeof(d));
    d[0] = 23; d[1] = 0x00; d[2] = 0x80; d[3] = 8;
    d[12] = 0x08; d[13] = 10;
    check(RdcuScmdModeHeader(d, 64, 0, &m) == 1, "MODE SENSE(6) header: decoded");
    check(m.WriteProtect == 1 && m.Specific == 0x80 && m.BlockDescLength == 8 && m.Pages == 12 && m.End == 24,
          "MODE SENSE(6) header: WP, the descriptors, where the pages begin and end");
    check(RdcuScmdModePage(d, &m, 0x08, 0) == 12, "MODE SENSE(6): page 8 found");
    check(RdcuScmdModePage(d, &m, 0x2A, 0) == RDCU_SCMD_NO_PAGE, "MODE SENSE(6): page 2Ah not there");
    check(RdcuScmdModePage(d, &m, 0x08, 1) == RDCU_SCMD_NO_PAGE, "MODE SENSE(6): page 8 subpage 1 not there");
    d[0] = 22;
    check(RdcuScmdModeHeader(d, 64, 0, &m) == 1 && m.End == 23 && RdcuScmdModePage(d, &m, 0x08, 0) == RDCU_SCMD_NO_PAGE,
          "MODE SENSE(6): a page past the mode data length not found");
    d[0] = 23;
    check(RdcuScmdModeHeader(d, 23, 0, &m) == 1 && m.End == 23 && RdcuScmdModePage(d, &m, 0x08, 0) == RDCU_SCMD_NO_PAGE,
          "MODE SENSE(6): a page past the bytes received not found");
    check(RdcuScmdModeHeader(d, 3, 0, &m) == 0 && m.End == 0 && m.WriteProtect == 0, "MODE SENSE(6), 3 bytes: refused");
    d[2] = 0x00; d[3] = 200;
    check(RdcuScmdModeHeader(d, 64, 0, &m) == 1 && m.WriteProtect == 0 && m.Pages == m.End && m.End == 24,
          "MODE SENSE(6): descriptors past the end leave no pages");

    /* MODE SENSE(10): length 0x22 (36 bytes), no descriptors, page 1 (2 + 10)
     * at 8, then page 1Ch subpage 1 in the sub_page format (4 + 12) at 20. */
    memset(d, 0, sizeof(d));
    d[0] = 0x00; d[1] = 0x22; d[2] = 0x05; d[3] = 0x80; d[6] = 0; d[7] = 0;
    d[8] = 0x81; d[9] = 10;
    d[20] = 0x5C; d[21] = 0x01; d[22] = 0x00; d[23] = 12;
    check(RdcuScmdModeHeader(d, 64, 1, &m) == 1, "MODE SENSE(10) header: decoded");
    check(m.Medium == 5 && m.WriteProtect == 1 && m.BlockDescLength == 0 && m.Pages == 8 && m.End == 36,
          "MODE SENSE(10) header: medium, WP, where the pages begin and end");
    check(RdcuScmdModePage(d, &m, 0x01, 0) == 8, "MODE SENSE(10): page 1 found (its PS bit ignored)");
    check(RdcuScmdModePage(d, &m, 0x1C, 1) == 20, "MODE SENSE(10): page 1Ch subpage 1 found after it");
    check(RdcuScmdModePage(d, &m, 0x1C, 0) == RDCU_SCMD_NO_PAGE, "MODE SENSE(10): page 1Ch subpage 0 not there");
    check(RdcuScmdModeHeader(d, 35, 1, &m) == 1 && m.End == 35 && RdcuScmdModePage(d, &m, 0x1C, 1) == RDCU_SCMD_NO_PAGE,
          "MODE SENSE(10): the sub_page page one byte short not found");
    check(RdcuScmdModeHeader(d, 22, 1, &m) == 1 && RdcuScmdModePage(d, &m, 0x1C, 1) == RDCU_SCMD_NO_PAGE,
          "MODE SENSE(10): a sub_page header cut short ends the walk");
    d[22] = 0x01; /* the sub_page length 010Ch, past the data */
    check(RdcuScmdModeHeader(d, 64, 1, &m) == 1 && RdcuScmdModePage(d, &m, 0x1C, 1) == RDCU_SCMD_NO_PAGE,
          "MODE SENSE(10): a sub_page length's high byte read, the page past the end not found");
    d[22] = 0x00;
    d[1] = 0x00; d[0] = 0x01; /* 258 bytes said, 64 received */
    check(RdcuScmdModeHeader(d, 64, 1, &m) == 1 && m.End == 64, "MODE SENSE(10): a 16-bit length, bounded by what was received");
    d[0] = 0; d[1] = 0x22; d[6] = 0x00; d[7] = 0x08;
    check(RdcuScmdModeHeader(d, 64, 1, &m) == 1 && m.BlockDescLength == 8 && m.Pages == 16,
          "MODE SENSE(10): block descriptors of 8");
    d[6] = 0x01; d[7] = 0x00;
    check(RdcuScmdModeHeader(d, 64, 1, &m) == 1 && m.BlockDescLength == 256 && m.Pages == 36,
          "MODE SENSE(10): a 16-bit descriptor length");
    check(RdcuScmdModeHeader(d, 7, 1, &m) == 0, "MODE SENSE(10), 7 bytes: refused");
    check(RdcuScmdModeHeader(0, 64, 1, &m) == 0, "MODE SENSE(10), none: refused");

    /* A page of length 0 is stepped over. */
    memset(d, 0, sizeof(d));
    d[0] = 9; d[4] = 0x02; d[5] = 0; d[6] = 0x08; d[7] = 2;
    check(RdcuScmdModeHeader(d, 64, 0, &m) == 1 && RdcuScmdModePage(d, &m, 0x08, 0) == 6,
          "MODE SENSE(6): a page of length 0, then page 8");
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuscmtBody)
{
    TestBuilders();
    TestSense();
    TestInquiry();
    TestCapacity();
    TestMode();
    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
