/*
 * rdcucrdt.c - the host test of the card readers' first step (design
 * record 0022, section 9): rdcuscbk.c, a block read or write decoded and
 * checked, with the 32-bit length check of WINUSB 1.4-pre's SdScsi as it
 * was beside it to show the wrap; and rdcumscw.c, the medium change watch,
 * with its step 2's change told outside the watch and the signs of a change
 * in sense data (section 13).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <string.h>
#include "rdcuscbk.h"
#include "rdcumscw.h"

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

static unsigned char cdb[16];
static unsigned char buffer[4096];

static void put32(unsigned char *p, unsigned long v)
{
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);
    p[3] = (unsigned char)v;
}

static void cdb6(unsigned char op, unsigned long lba, unsigned int count)
{
    memset(cdb, 0xEE, sizeof(cdb));
    cdb[0] = op;
    /* the top three bits of byte 1 are not the address's, set to be ignored */
    cdb[1] = (unsigned char)(0xE0 | ((lba >> 16) & 0x1F));
    cdb[2] = (unsigned char)(lba >> 8);
    cdb[3] = (unsigned char)lba;
    cdb[4] = (unsigned char)count;
    cdb[5] = 0;
}

static void cdb10(unsigned char op, unsigned long lba, unsigned int count)
{
    memset(cdb, 0xEE, sizeof(cdb));
    cdb[0] = op;
    cdb[1] = 0;
    put32(cdb + 2, lba);
    cdb[6] = 0;
    cdb[7] = (unsigned char)(count >> 8);
    cdb[8] = (unsigned char)count;
    cdb[9] = 0;
}

static void cdb12(unsigned char op, unsigned long lba, unsigned long count)
{
    memset(cdb, 0xEE, sizeof(cdb));
    cdb[0] = op;
    cdb[1] = 0;
    put32(cdb + 2, lba);
    put32(cdb + 6, count);
    cdb[10] = 0;
    cdb[11] = 0;
}

static void cdb16(unsigned char op, unsigned long high, unsigned long low, unsigned long count)
{
    memset(cdb, 0xEE, sizeof(cdb));
    cdb[0] = op;
    cdb[1] = 0;
    put32(cdb + 2, high);
    put32(cdb + 6, low);
    put32(cdb + 10, count);
    cdb[14] = 0;
    cdb[15] = 0;
}

/* WINUSB 1.4-pre's sdcard.c, SdScsi, the buffer's test as it stands, in
 * 32 bits: `Len < cnt * 512`. Kept here only to show the wrap it has. */
static int OldShort(unsigned long len, unsigned long cnt)
{
    return (len & 0xFFFFFFFFUL) < ((cnt * 512UL) & 0xFFFFFFFFUL);
}

static unsigned char sense[3];

static unsigned int checkAt(const RDCU_SCBK *c, unsigned long lastLow, unsigned long lastHigh,
                            unsigned long bs, int wp, const void *data, unsigned long len)
{
    sense[0] = 0xAA;
    sense[1] = 0xAA;
    sense[2] = 0xAA;
    return RdcuScbkCheck(c, lastLow, lastHigh, bs, wp, data, len, sense);
}

static int senseIs(unsigned int key, unsigned int asc)
{
    return sense[0] == key && sense[1] == asc && sense[2] == 0;
}

static int senseUntouched(void)
{
    return sense[0] == 0xAA && sense[1] == 0xAA && sense[2] == 0xAA;
}

static void TestDecode(void)
{
    RDCU_SCBK c;

    cdb6(0x08, 0x1ABCDEUL, 7);
    check(RdcuScbkDecode(cdb, 6, &c) == RDCU_SCBK_READ, "READ(6) is a read");
    check(c.Group == 6 && c.LbaLow == 0x1ABCDEUL && c.LbaHigh == 0 && c.Count == 7, "READ(6): 21 bits of address, its count");
    cdb6(0x0A, 0, 0);
    check(RdcuScbkDecode(cdb, 6, &c) == RDCU_SCBK_WRITE && c.Count == 256, "WRITE(6) with 0 is 256 blocks");
    cdb6(0x08, 0x1FFFFFUL, 255);
    check(RdcuScbkDecode(cdb, 6, &c) == RDCU_SCBK_READ && c.LbaLow == 0x1FFFFFUL && c.Count == 255, "READ(6): the largest address");

    cdb10(0x28, 0xFFFFFFFEUL, 0xFFFF);
    check(RdcuScbkDecode(cdb, 10, &c) == RDCU_SCBK_READ, "READ(10) is a read");
    check(c.Group == 10 && c.LbaLow == 0xFFFFFFFEUL && c.LbaHigh == 0 && c.Count == 0xFFFF, "READ(10): 32 bits of address, 16 of count");
    cdb10(0x2A, 5, 0);
    check(RdcuScbkDecode(cdb, 10, &c) == RDCU_SCBK_WRITE && c.Count == 0, "WRITE(10) with 0 is no block");

    cdb12(0xA8, 0x01020304UL, 0x00800000UL);
    check(RdcuScbkDecode(cdb, 12, &c) == RDCU_SCBK_READ, "READ(12) is a read");
    check(c.Group == 12 && c.LbaLow == 0x01020304UL && c.Count == 0x00800000UL, "READ(12): 32 bits of count");
    cdb12(0xAA, 9, 0xFFFFFFFFUL);
    check(RdcuScbkDecode(cdb, 12, &c) == RDCU_SCBK_WRITE && c.Count == 0xFFFFFFFFUL, "WRITE(12): the largest count");

    cdb16(0x88, 0x11223344UL, 0x55667788UL, 0x99AABBCCUL);
    check(RdcuScbkDecode(cdb, 16, &c) == RDCU_SCBK_READ, "READ(16) is a read");
    check(c.Group == 16 && c.LbaHigh == 0x11223344UL && c.LbaLow == 0x55667788UL && c.Count == 0x99AABBCCUL,
          "READ(16): 64 bits of address in halves, 32 of count");
    cdb16(0x8A, 0, 1, 2);
    check(RdcuScbkDecode(cdb, 16, &c) == RDCU_SCBK_WRITE && c.LbaHigh == 0 && c.LbaLow == 1 && c.Count == 2, "WRITE(16)");

    /* cut short: one byte less than the group */
    cdb6(0x08, 1, 1);
    check(RdcuScbkDecode(cdb, 5, &c) == RDCU_SCBK_OTHER && c.Kind == RDCU_SCBK_OTHER && c.Count == 0, "READ(6) in 5 bytes is no read");
    cdb10(0x28, 1, 1);
    check(RdcuScbkDecode(cdb, 9, &c) == RDCU_SCBK_OTHER, "READ(10) in 9 bytes is no read");
    cdb12(0xA8, 1, 1);
    check(RdcuScbkDecode(cdb, 11, &c) == RDCU_SCBK_OTHER, "READ(12) in 11 bytes is no read");
    cdb16(0x88, 0, 1, 1);
    check(RdcuScbkDecode(cdb, 15, &c) == RDCU_SCBK_OTHER, "READ(16) in 15 bytes is no read");
    cdb16(0x88, 0, 1, 1);
    check(RdcuScbkDecode(cdb, 16, &c) == RDCU_SCBK_READ, "READ(16) in 16 bytes");
    check(RdcuScbkDecode(cdb, 0, &c) == RDCU_SCBK_OTHER, "no bytes");
    check(RdcuScbkDecode(0, 16, &c) == RDCU_SCBK_OTHER, "no CDB");

    /* the other commands a card target answers, and their neighbours */
    {
        static const unsigned char other[] = { 0x00, 0x03, 0x12, 0x1A, 0x1B, 0x1E, 0x25, 0x2F, 0x35,
                                               0x5A, 0x91, 0x9E, 0x2E, 0x8E, 0xAE, 0x0B, 0x2B, 0x09,
                                               0x29, 0x89, 0xA9, 0x0C };
        unsigned int i;
        int ok = 1;
        for (i = 0; i < sizeof(other); i++) {
            memset(cdb, 0, sizeof(cdb));
            cdb[0] = other[i];
            c.Kind = 99;
            c.Count = 99;
            if (RdcuScbkDecode(cdb, 16, &c) != RDCU_SCBK_OTHER || c.Kind != RDCU_SCBK_OTHER || c.Count != 0 ||
                c.Group != 0) {
                ok = 0;
                printf("  op %02X\n", other[i]);
            }
        }
        check(ok, "every other operation code is no block read or write");
    }
}

static void TestCheck(void)
{
    RDCU_SCBK c;
    /* a card of 64 MB: 131072 blocks of 512, the last 131071 */
    unsigned long last = 131071UL;

    cdb10(0x28, 0, 8);
    RdcuScbkDecode(cdb, 10, &c);
    check(checkAt(&c, last, 0, 512, 0, buffer, 4096) == RDCU_SCBK_GO && senseUntouched(), "8 blocks into 4096 bytes go");
    check(checkAt(&c, last, 0, 512, 0, buffer, 4095) == RDCU_SCBK_REFUSED && senseIs(0x05, 0x24), "a byte short is refused, 24h");
    check(checkAt(&c, last, 0, 512, 0, 0, 4096) == RDCU_SCBK_REFUSED && senseIs(0x05, 0x24), "no buffer is refused, 24h");
    check(checkAt(&c, last, 0, 512, 0, buffer, 0xFFFFFFFFUL) == RDCU_SCBK_GO, "a larger buffer goes");

    cdb10(0x28, last, 1);
    RdcuScbkDecode(cdb, 10, &c);
    check(checkAt(&c, last, 0, 512, 0, buffer, 512) == RDCU_SCBK_GO, "the last block goes");
    cdb10(0x28, last, 2);
    RdcuScbkDecode(cdb, 10, &c);
    check(checkAt(&c, last, 0, 512, 0, buffer, 1024) == RDCU_SCBK_REFUSED && senseIs(0x05, 0x21), "one past the end, 21h");
    cdb10(0x28, last + 1, 1);
    RdcuScbkDecode(cdb, 10, &c);
    check(checkAt(&c, last, 0, 512, 0, buffer, 512) == RDCU_SCBK_REFUSED && senseIs(0x05, 0x21), "the block after the last, 21h");
    cdb10(0x28, 0, (unsigned int)0);
    RdcuScbkDecode(cdb, 10, &c);
    check(checkAt(&c, last, 0, 512, 0, 0, 0) == RDCU_SCBK_NOTHING && senseUntouched(), "a count of 0 is nothing, with no buffer");
    cdb10(0x28, last + 5, 0);
    RdcuScbkDecode(cdb, 10, &c);
    check(checkAt(&c, last, 0, 512, 0, 0, 0) == RDCU_SCBK_NOTHING, "a count of 0 past the end is nothing, as SdScsi");

    /* the order: range before the buffer, the buffer before protection */
    cdb10(0x2A, last, 3);
    RdcuScbkDecode(cdb, 10, &c);
    check(checkAt(&c, last, 0, 512, 1, 0, 0) == RDCU_SCBK_REFUSED && senseIs(0x05, 0x21), "range first");
    cdb10(0x2A, 0, 3);
    RdcuScbkDecode(cdb, 10, &c);
    check(checkAt(&c, last, 0, 512, 1, buffer, 1024) == RDCU_SCBK_REFUSED && senseIs(0x05, 0x24), "the buffer before protection");
    check(checkAt(&c, last, 0, 512, 1, buffer, 1536) == RDCU_SCBK_REFUSED && senseIs(0x07, 0x27), "a protected write, 27h");
    check(checkAt(&c, last, 0, 512, 0, buffer, 1536) == RDCU_SCBK_GO, "the same write, not protected");
    cdb10(0x28, 0, 3);
    RdcuScbkDecode(cdb, 10, &c);
    check(checkAt(&c, last, 0, 512, 1, buffer, 1536) == RDCU_SCBK_GO, "a read of a protected medium goes");

    /* the wrap: READ(12) of 2^23 blocks, 4 GB, into one block's buffer */
    cdb12(0xA8, 0, 0x00800000UL);
    RdcuScbkDecode(cdb, 12, &c);
    check(OldShort(512, 0x00800000UL) == 0, "the old test passes 2^23 blocks into 512 bytes (the wrap shown)");
    check(checkAt(&c, 0x01000000UL, 0, 512, 0, buffer, 512) == RDCU_SCBK_REFUSED && senseIs(0x05, 0x24),
          "2^23 blocks into 512 bytes is refused");
    cdb12(0xA8, 0, 0x00800001UL);
    RdcuScbkDecode(cdb, 12, &c);
    check(OldShort(1024, 0x00800001UL) == 0, "the old test passes 2^23 + 1 blocks into 1024 bytes");
    check(checkAt(&c, 0x01000000UL, 0, 512, 0, buffer, 1024) == RDCU_SCBK_REFUSED && senseIs(0x05, 0x24),
          "2^23 + 1 blocks into 1024 bytes is refused");
    cdb16(0x88, 0, 0, 0xFFFFFFFFUL);
    RdcuScbkDecode(cdb, 16, &c);
    check(checkAt(&c, 0xFFFFFFFFUL, 0, 512, 0, buffer, 0xFFFFFFFFUL) == RDCU_SCBK_REFUSED && senseIs(0x05, 0x24),
          "the largest count into the largest buffer is refused");
    cdb12(0xA8, 0, 0x007FFFFFUL);
    RdcuScbkDecode(cdb, 12, &c);
    check(checkAt(&c, 0x01000000UL, 0, 512, 0, buffer, 0xFFFFFE00UL) == RDCU_SCBK_GO,
          "2^23 - 1 blocks into exactly their bytes go");
    check(checkAt(&c, 0x01000000UL, 0, 512, 0, buffer, 0xFFFFFDFFUL) == RDCU_SCBK_REFUSED, "and a byte less is refused");

    /* other block sizes */
    cdb10(0x28, 0, 2);
    RdcuScbkDecode(cdb, 10, &c);
    check(checkAt(&c, 100, 0, 4096, 0, buffer, 8192) == RDCU_SCBK_GO, "4096-byte blocks");
    check(checkAt(&c, 100, 0, 4096, 0, buffer, 8191) == RDCU_SCBK_REFUSED, "4096-byte blocks, a byte short");
    check(checkAt(&c, 100, 0, 0, 0, buffer, 8192) == RDCU_SCBK_REFUSED && senseIs(0x05, 0x24), "a block size of 0");

    /* 64 bits of address */
    cdb16(0x88, 1, 0, 1);
    RdcuScbkDecode(cdb, 16, &c);
    check(checkAt(&c, 0xFFFFFFFFUL, 0, 512, 0, buffer, 512) == RDCU_SCBK_REFUSED && senseIs(0x05, 0x21),
          "an address above 32 bits on a medium below them, 21h (as SdScsi)");
    check(checkAt(&c, 0, 1, 512, 0, buffer, 512) == RDCU_SCBK_GO, "the first block above 32 bits, the last one");
    check(checkAt(&c, 0xFFFFFFFFUL, 0, 512, 0, buffer, 512) == RDCU_SCBK_REFUSED, "high half above the medium's");
    cdb16(0x88, 0, 0xFFFFFFFFUL, 2);
    RdcuScbkDecode(cdb, 16, &c);
    check(checkAt(&c, 0, 1, 512, 0, buffer, 1024) == RDCU_SCBK_GO, "two blocks across the 32-bit line");
    check(checkAt(&c, 0xFFFFFFFFUL, 0, 512, 0, buffer, 1024) == RDCU_SCBK_REFUSED && senseIs(0x05, 0x21),
          "two blocks at the 32-bit last block, one past");
    check(checkAt(&c, 0xFFFFFFFFUL, 0, 512, 0, buffer, 1024) == RDCU_SCBK_REFUSED, "the same, again");
    cdb16(0x88, 0, 0xFFFFFFFFUL, 1);
    RdcuScbkDecode(cdb, 16, &c);
    check(checkAt(&c, 0xFFFFFFFFUL, 0, 512, 0, buffer, 512) == RDCU_SCBK_GO, "the 32-bit last block alone");
    cdb16(0x88, 0xFFFFFFFFUL, 0xFFFFFFFFUL, 1);
    RdcuScbkDecode(cdb, 16, &c);
    check(checkAt(&c, 0xFFFFFFFFUL, 0xFFFFFFFFUL, 512, 0, buffer, 512) == RDCU_SCBK_GO, "the largest address, the last");
    cdb16(0x88, 0xFFFFFFFFUL, 0xFFFFFFF0UL, 0xFFFFFFFFUL);
    RdcuScbkDecode(cdb, 16, &c);
    check(checkAt(&c, 0xFFFFFFFFUL, 0xFFFFFFFFUL, 1, 0, buffer, 0xFFFFFFFFUL) == RDCU_SCBK_REFUSED && senseIs(0x05, 0x21),
          "near the largest address, more than are left");
    cdb16(0x88, 0xFFFFFFFEUL, 0xFFFFFFF0UL, 0xFFFFFFFFUL);
    RdcuScbkDecode(cdb, 16, &c);
    check(checkAt(&c, 0xFFFFFFFFUL, 0xFFFFFFFFUL, 1, 0, buffer, 0xFFFFFFFFUL) == RDCU_SCBK_GO,
          "a count below what is left, the left above 32 bits");
    cdb16(0x88, 0, 0x10, 0xFFFFFFF0UL);
    RdcuScbkDecode(cdb, 16, &c);
    check(checkAt(&c, 0xFFFFFFFFUL, 0, 1, 0, buffer, 0xFFFFFFFFUL) == RDCU_SCBK_GO, "the count to the last block exactly");
    cdb16(0x88, 0, 0x10, 0xFFFFFFF1UL);
    RdcuScbkDecode(cdb, 16, &c);
    check(checkAt(&c, 0xFFFFFFFFUL, 0, 1, 0, buffer, 0xFFFFFFFFUL) == RDCU_SCBK_REFUSED && senseIs(0x05, 0x21),
          "one block more than that");
    cdb16(0x88, 0, 0x20, 0x10);
    RdcuScbkDecode(cdb, 16, &c);
    check(checkAt(&c, 0x10, 1, 512, 0, buffer, 8192) == RDCU_SCBK_GO, "a low half above the last's, the high below");
    cdb16(0x88, 0, 0x20, 0xFFFFFFF1UL);
    RdcuScbkDecode(cdb, 16, &c);
    check(checkAt(&c, 0x10, 1, 1, 0, buffer, 0xFFFFFFFFUL) == RDCU_SCBK_GO, "the count to the last across the borrow");
    cdb16(0x88, 0, 0x20, 0xFFFFFFF2UL);
    RdcuScbkDecode(cdb, 16, &c);
    check(checkAt(&c, 0x10, 1, 1, 0, buffer, 0xFFFFFFFFUL) == RDCU_SCBK_REFUSED && senseIs(0x05, 0x21),
          "one more across the borrow");

    /* an OTHER, and no decode */
    memset(&c, 0, sizeof(c));
    check(checkAt(&c, last, 0, 512, 0, buffer, 512) == RDCU_SCBK_REFUSED && senseIs(0x05, 0x24), "an OTHER is refused");
    check(checkAt(0, last, 0, 512, 0, buffer, 512) == RDCU_SCBK_REFUSED && senseIs(0x05, 0x24), "no command is refused");
}

/* A request made and run at once: stamped as it is asked. */
static unsigned int Now(RDCUMS_CW *w, unsigned long generation, unsigned int kind)
{
    return RdcuMsCwAsk(w, generation, RdcuMsCwStamp(w), kind);
}

static void TestWatch(void)
{
    RDCUMS_CW w;

    RdcuMsCwInit(&w, 7);
    check(Now(&w, 7, RDCUMS_CW_REQUEST) == RDCUMS_CW_GO, "the medium shown first is no change");
    check(Now(&w, 8, RDCUMS_CW_PASS) == RDCUMS_CW_GO, "INQUIRY passes a change");
    check(Now(&w, 8, RDCUMS_CW_PEEK) == RDCUMS_CW_CHANGED, "a look tells of it");
    check(Now(&w, 8, RDCUMS_CW_PEEK) == RDCUMS_CW_CHANGED, "and leaves it for the next");
    check(Now(&w, 8, RDCUMS_CW_REQUEST) == RDCUMS_CW_CHANGED, "a request is not run on the new medium");
    check(Now(&w, 8, RDCUMS_CW_REQUEST) == RDCUMS_CW_GO, "once: the next runs");
    check(Now(&w, 8, RDCUMS_CW_PEEK) == RDCUMS_CW_GO, "a look after it, no change");

    /* two changes before the system asks are told once */
    check(Now(&w, 10, RDCUMS_CW_REQUEST) == RDCUMS_CW_CHANGED, "out and in again, told");
    check(Now(&w, 10, RDCUMS_CW_REQUEST) == RDCUMS_CW_GO, "told once");

    /* the look that takes */
    check(Now(&w, 11, RDCUMS_CW_TAKE) == RDCUMS_CW_CHANGED, "the look that takes tells");
    check(Now(&w, 11, RDCUMS_CW_PEEK) == RDCUMS_CW_GO, "and has taken it");
    check(Now(&w, 11, RDCUMS_CW_REQUEST) == RDCUMS_CW_GO, "a request after it runs");
    check(Now(&w, 11, RDCUMS_CW_TAKE) == RDCUMS_CW_GO, "a look that takes with no change");

    /* a generation that went back, or wrapped, is a change */
    check(Now(&w, 3, RDCUMS_CW_REQUEST) == RDCUMS_CW_CHANGED, "a lower generation is a change");
    RdcuMsCwInit(&w, 0xFFFFFFFFUL);
    check(Now(&w, 0, RDCUMS_CW_REQUEST) == RDCUMS_CW_CHANGED, "the count's wrap is a change");
    check(Now(&w, 0, RDCUMS_CW_REQUEST) == RDCUMS_CW_GO, "and told once");

    /* an unknown kind takes the change */
    check(Now(&w, 1, 9) == RDCUMS_CW_CHANGED, "an unknown kind is a request");
    check(Now(&w, 1, RDCUMS_CW_PEEK) == RDCUMS_CW_GO, "and took the change");

    /* two systems' watches of one unit are their own */
    {
        RDCUMS_CW a, b;
        RdcuMsCwInit(&a, 4);
        RdcuMsCwInit(&b, 4);
        check(Now(&a, 5, RDCUMS_CW_REQUEST) == RDCUMS_CW_CHANGED, "one watch told");
        check(Now(&b, 5, RDCUMS_CW_REQUEST) == RDCUMS_CW_CHANGED, "the other is told too");
    }

    /* requests queued for the earlier medium are refused, every one */
    {
        RDCUMS_CW q;
        unsigned long a, b, c;
        RdcuMsCwInit(&q, 7);
        a = RdcuMsCwStamp(&q);
        b = RdcuMsCwStamp(&q);
        check(RdcuMsCwAsk(&q, 8, a, RDCUMS_CW_REQUEST) == RDCUMS_CW_CHANGED, "the first queued write is refused on the new medium");
        check(RdcuMsCwAsk(&q, 8, b, RDCUMS_CW_REQUEST) == RDCUMS_CW_CHANGED, "the second queued write is refused too");
        check(RdcuMsCwAsk(&q, 8, b, RDCUMS_CW_PEEK) == RDCUMS_CW_CHANGED, "a stale look tells of it");
        c = RdcuMsCwStamp(&q);
        check(c == 8, "a request made after the change is stamped with it");
        check(RdcuMsCwAsk(&q, 8, c, RDCUMS_CW_REQUEST) == RDCUMS_CW_GO, "and runs");
        check(RdcuMsCwAsk(&q, 8, a, RDCUMS_CW_PASS) == RDCUMS_CW_GO, "INQUIRY of either passes");
        RdcuMsCwInit(&q, 7);
        a = RdcuMsCwStamp(&q);
        check(RdcuMsCwAsk(&q, 7, a, RDCUMS_CW_REQUEST) == RDCUMS_CW_GO, "a queued request with no change runs");
        check(RdcuMsCwAsk(&q, 7, 6, RDCUMS_CW_REQUEST) == RDCUMS_CW_CHANGED, "a stamp older than a change already told is refused");
        check(RdcuMsCwStamp(&q) == 7, "a stale request takes nothing more");
    }

    check(RdcuMsCwKindOf(0x12) == RDCUMS_CW_PASS, "INQUIRY passes");
    check(RdcuMsCwKindOf(0x03) == RDCUMS_CW_PASS, "REQUEST SENSE passes");
    check(RdcuMsCwKindOf(0xA0) == RDCUMS_CW_PASS, "REPORT LUNS passes");
    {
        unsigned int op;
        int ok = 1;
        for (op = 0; op < 256; op++) {
            if (op == 0x12 || op == 0x03 || op == 0xA0) {
                continue;
            }
            if (RdcuMsCwKindOf((unsigned char)op) != RDCUMS_CW_REQUEST) {
                ok = 0;
                printf("  op %02X\n", op);
            }
        }
        check(ok, "every other operation code takes the change (TEST UNIT READY, READ CAPACITY, READ, WRITE ...)");
    }
}

/* Step 2 (design record 0022, section 13): a change told outside the
   watch, and the signs of a change in sense data */
static void TestSign(void)
{
    RDCUMS_CW w;
    unsigned long a;
    unsigned int key, asc;
    int fixedSigns = 0, removableSigns = 0;

    RdcuMsCwInit(&w, 3);
    a = RdcuMsCwStamp(&w);
    RdcuMsCwTell(&w, 5);
    check(RdcuMsCwStamp(&w) == 5, "a change told outside the watch: stamped after it");
    check(RdcuMsCwAsk(&w, 5, RdcuMsCwStamp(&w), RDCUMS_CW_REQUEST) == RDCUMS_CW_GO, "a request made after it runs");
    check(RdcuMsCwAsk(&w, 5, a, RDCUMS_CW_REQUEST) == RDCUMS_CW_CHANGED, "one stamped before it is still refused");
    check(RdcuMsCwAsk(&w, 5, RdcuMsCwStamp(&w), RDCUMS_CW_PEEK) == RDCUMS_CW_GO, "a look after it: no change");
    RdcuMsCwTell(&w, 5);
    check(RdcuMsCwStamp(&w) == 5, "told twice: the same");
    RdcuMsCwTell(&w, 2);
    check(RdcuMsCwAsk(&w, 3, RdcuMsCwStamp(&w), RDCUMS_CW_REQUEST) == RDCUMS_CW_CHANGED,
          "told of another generation: the unit's own still a change");

    check(RdcuMsCwSign(0x06, 0x28, 0) == 1, "06h/28h: a sign on a fixed unit");
    check(RdcuMsCwSign(0x06, 0x28, 1) == 1, "06h/28h: a sign on a removable unit");
    check(RdcuMsCwSign(0x06, 0x29, 1) == 1, "06h/29h: a sign on a removable unit");
    check(RdcuMsCwSign(0x06, 0x29, 0x80) == 1, "06h/29h: removable by the RMB bit's value");
    check(RdcuMsCwSign(0x06, 0x29, 0) == 0, "06h/29h: none on a fixed unit");
    check(RdcuMsCwSign(0x02, 0x3A, 1) == 0, "02h/3Ah: no sign of this call's (its caller's rule)");
    check(RdcuMsCwSign(0x02, 0x28, 1) == 0, "28h with another key: none");
    check(RdcuMsCwSign(0x07, 0x29, 1) == 0, "29h with another key: none");
    check(RdcuMsCwSign(0x06, 0x2A, 1) == 0, "another unit attention: none");
    check(RdcuMsCwSign(0x06, 0x27, 1) == 0, "another unit attention below it: none");
    for (key = 0; key < 16; key++) {
        for (asc = 0; asc < 256; asc++) {
            fixedSigns += (int)RdcuMsCwSign((unsigned char)key, (unsigned char)asc, 0);
            removableSigns += (int)RdcuMsCwSign((unsigned char)key, (unsigned char)asc, 1);
        }
    }
    check(fixedSigns == 1, "of every key and code, one sign on a fixed unit");
    check(removableSigns == 2, "and two on a removable one");
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcucrdtBody)
{
    TestDecode();
    TestCheck();
    TestWatch();
    TestSign();
    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
