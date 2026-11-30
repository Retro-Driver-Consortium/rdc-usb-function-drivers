/*
 * rdcuscbk.c - a block read or write of a SCSI CDB, decoded and checked
 * (design record 0022, section 9; rdcuscbk.h says what each call does).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include "rdcuscbk.h"

/* Every value is kept to 32 bits, whatever the width of unsigned long. */
#define M32(x)  ((unsigned long)(x) & 0xFFFFFFFFUL)

static unsigned long Be32(const unsigned char *p)
{
    return M32(((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) |
               ((unsigned long)p[2] << 8) | (unsigned long)p[3]);
}

static void Sense(unsigned char sense[3], unsigned int key, unsigned int asc)
{
    sense[0] = (unsigned char)key;
    sense[1] = (unsigned char)asc;
    sense[2] = 0;
}

unsigned int RdcuScbkDecode(const unsigned char *cdb, unsigned int cdbLength,
                            RDCU_SCBK *out)
{
    unsigned int op, group, kind;

    out->Kind = RDCU_SCBK_OTHER;
    out->Group = 0;
    out->LbaLow = 0;
    out->LbaHigh = 0;
    out->Count = 0;
    if (cdb == 0 || cdbLength == 0) {
        return RDCU_SCBK_OTHER;
    }
    op = cdb[0];
    switch (op) {
    case 0x08: case 0x28: case 0xA8: case 0x88:
        kind = RDCU_SCBK_READ;
        break;
    case 0x0A: case 0x2A: case 0xAA: case 0x8A:
        kind = RDCU_SCBK_WRITE;
        break;
    default:
        return RDCU_SCBK_OTHER;
    }
    /* The group is in the operation code's top three bits: 0 six bytes,
     * 1 ten, 5 twelve, 4 sixteen (SPC-4, the operation code's group). */
    switch (op >> 5) {
    case 0: group = 6; break;
    case 1: group = 10; break;
    case 5: group = 12; break;
    default: group = 16; break;
    }
    if (cdbLength < group) {
        return RDCU_SCBK_OTHER;
    }
    switch (group) {
    case 6:
        out->LbaLow = ((unsigned long)(cdb[1] & 0x1F) << 16) |
                      ((unsigned long)cdb[2] << 8) | (unsigned long)cdb[3];
        out->Count = cdb[4] != 0 ? (unsigned long)cdb[4] : 256UL;
        break;
    case 10:
        out->LbaLow = Be32(cdb + 2);
        out->Count = ((unsigned long)cdb[7] << 8) | (unsigned long)cdb[8];
        break;
    case 12:
        out->LbaLow = Be32(cdb + 2);
        out->Count = Be32(cdb + 6);
        break;
    default:
        out->LbaHigh = Be32(cdb + 2);
        out->LbaLow = Be32(cdb + 6);
        out->Count = Be32(cdb + 10);
        break;
    }
    out->Kind = kind;
    out->Group = group;
    return kind;
}

unsigned int RdcuScbkCheck(const RDCU_SCBK *c, unsigned long lastLow,
                           unsigned long lastHigh, unsigned long blockSize,
                           int writeProtected, const void *data,
                           unsigned long dataLength, unsigned char sense[3])
{
    unsigned long lbaLow, lbaHigh, count, leftLow, leftHigh;

    lastLow = M32(lastLow);
    lastHigh = M32(lastHigh);
    blockSize = M32(blockSize);
    dataLength = M32(dataLength);
    if (c == 0 || (c->Kind != RDCU_SCBK_READ && c->Kind != RDCU_SCBK_WRITE) ||
        blockSize == 0) {
        Sense(sense, RDCU_SCBK_KEY_ILLEGAL, RDCU_SCBK_ASC_INVALID_CDB);
        return RDCU_SCBK_REFUSED;
    }
    lbaLow = M32(c->LbaLow);
    lbaHigh = M32(c->LbaHigh);
    count = M32(c->Count);
    if (count == 0) {
        return RDCU_SCBK_NOTHING;
    }
    /* The first block past the last, or more blocks than are left from it:
     * left = last - lba, by halves, and count - 1 > left, so that a medium
     * whose last block is the largest address is checked without a wrap. */
    if (lbaHigh > lastHigh || (lbaHigh == lastHigh && lbaLow > lastLow)) {
        Sense(sense, RDCU_SCBK_KEY_ILLEGAL, RDCU_SCBK_ASC_LBA_RANGE);
        return RDCU_SCBK_REFUSED;
    }
    leftLow = M32(lastLow - lbaLow);
    leftHigh = M32(lastHigh - lbaHigh - (lastLow < lbaLow ? 1UL : 0UL));
    if (leftHigh == 0 && count - 1UL > leftLow) {
        Sense(sense, RDCU_SCBK_KEY_ILLEGAL, RDCU_SCBK_ASC_LBA_RANGE);
        return RDCU_SCBK_REFUSED;
    }
    /* The buffer: the count against how many whole blocks it holds, never
     * the count times the block size, which wraps at 32 bits. */
    if (data == 0 || count > dataLength / blockSize) {
        Sense(sense, RDCU_SCBK_KEY_ILLEGAL, RDCU_SCBK_ASC_INVALID_CDB);
        return RDCU_SCBK_REFUSED;
    }
    if (c->Kind == RDCU_SCBK_WRITE && writeProtected != 0) {
        Sense(sense, RDCU_SCBK_KEY_PROTECT, RDCU_SCBK_ASC_PROTECTED);
        return RDCU_SCBK_REFUSED;
    }
    return RDCU_SCBK_GO;
}
