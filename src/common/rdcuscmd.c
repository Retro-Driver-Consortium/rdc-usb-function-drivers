/*
 * rdcuscmd.c - the SCSI command helpers the storage cores share (design
 * record 0025; rdcuscmd.h says what each call does).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include "rdcuscmd.h"

/* Every value is kept to 32 bits, whatever the width of unsigned long. */
#define M32(x)  ((unsigned long)(x) & 0xFFFFFFFFUL)

static void Zero(unsigned char *p, unsigned int n)
{
    while (n-- != 0) {
        *p++ = 0;
    }
}

static void PutBe16(unsigned char *p, unsigned long v)
{
    p[0] = (unsigned char)((v >> 8) & 0xFFUL);
    p[1] = (unsigned char)(v & 0xFFUL);
}

static void PutBe32(unsigned char *p, unsigned long v)
{
    p[0] = (unsigned char)((v >> 24) & 0xFFUL);
    p[1] = (unsigned char)((v >> 16) & 0xFFUL);
    p[2] = (unsigned char)((v >> 8) & 0xFFUL);
    p[3] = (unsigned char)(v & 0xFFUL);
}

static unsigned long Be16(const unsigned char *p)
{
    return ((unsigned long)p[0] << 8) | (unsigned long)p[1];
}

static unsigned long Be32(const unsigned char *p)
{
    return M32(((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) |
               ((unsigned long)p[2] << 8) | (unsigned long)p[3]);
}

/* ------------------------------------------------------------------ */
/* Builders                                                             */
/* ------------------------------------------------------------------ */

unsigned int RdcuScmdTestUnitReady(unsigned char *cdb)
{
    Zero(cdb, 6);
    cdb[0] = (unsigned char)RDCU_SCMD_OP_TEST_UNIT_READY;
    return 6;
}

unsigned int RdcuScmdRequestSense(unsigned char *cdb, unsigned long length,
                                  int descriptor)
{
    if (M32(length) > 0xFFUL) {
        return 0;
    }
    Zero(cdb, 6);
    cdb[0] = (unsigned char)RDCU_SCMD_OP_REQUEST_SENSE;
    cdb[1] = (unsigned char)(descriptor != 0 ? 0x01 : 0x00);
    cdb[4] = (unsigned char)M32(length);
    return 6;
}

unsigned int RdcuScmdInquiry(unsigned char *cdb, int evpd, unsigned int page,
                             unsigned long length)
{
    if (page > 0xFFU || (evpd == 0 && page != 0) || M32(length) > 0xFFFFUL) {
        return 0;
    }
    Zero(cdb, 6);
    cdb[0] = (unsigned char)RDCU_SCMD_OP_INQUIRY;
    cdb[1] = (unsigned char)(evpd != 0 ? 0x01 : 0x00);
    cdb[2] = (unsigned char)page;
    PutBe16(cdb + 3, M32(length));
    return 6;
}

/* The fields MODE SENSE(6) and (10) share: DBD in byte 1 bit 3, the page
 * control in byte 2 bits 7-6 and the page code in its bits 5-0, the
 * subpage in byte 3. */
static int ModeFields(unsigned char *cdb, int dbd, unsigned int control,
                      unsigned int page, unsigned int subpage)
{
    if (control > 3U || page > 0x3FU || subpage > 0xFFU) {
        return 0;
    }
    cdb[1] = (unsigned char)(dbd != 0 ? 0x08 : 0x00);
    cdb[2] = (unsigned char)((control << 6) | page);
    cdb[3] = (unsigned char)subpage;
    return 1;
}

unsigned int RdcuScmdModeSense6(unsigned char *cdb, int dbd, unsigned int control,
                                unsigned int page, unsigned int subpage,
                                unsigned long length)
{
    unsigned char c[6];
    unsigned int i;

    /* Built aside, so a refused block leaves the caller's as it was. */
    Zero(c, 6);
    if (M32(length) > 0xFFUL || !ModeFields(c, dbd, control, page, subpage)) {
        return 0;
    }
    c[0] = (unsigned char)RDCU_SCMD_OP_MODE_SENSE6;
    c[4] = (unsigned char)M32(length);
    for (i = 0; i < 6; i++) {
        cdb[i] = c[i];
    }
    return 6;
}

unsigned int RdcuScmdModeSense10(unsigned char *cdb, int dbd, unsigned int control,
                                 unsigned int page, unsigned int subpage,
                                 unsigned long length)
{
    unsigned char c[10];
    unsigned int i;

    Zero(c, 10);
    if (M32(length) > 0xFFFFUL || !ModeFields(c, dbd, control, page, subpage)) {
        return 0;
    }
    c[0] = (unsigned char)RDCU_SCMD_OP_MODE_SENSE10;
    PutBe16(c + 7, M32(length));
    for (i = 0; i < 10; i++) {
        cdb[i] = c[i];
    }
    return 10;
}

unsigned int RdcuScmdStartStop(unsigned char *cdb, int immediate, int loadEject,
                               int start)
{
    Zero(cdb, 6);
    cdb[0] = (unsigned char)RDCU_SCMD_OP_START_STOP;
    cdb[1] = (unsigned char)(immediate != 0 ? 0x01 : 0x00);
    cdb[4] = (unsigned char)((loadEject != 0 ? 0x02 : 0x00) | (start != 0 ? 0x01 : 0x00));
    return 6;
}

unsigned int RdcuScmdPreventAllow(unsigned char *cdb, unsigned int prevent)
{
    if (prevent > 1U) {
        return 0;
    }
    Zero(cdb, 6);
    cdb[0] = (unsigned char)RDCU_SCMD_OP_PREVENT_ALLOW;
    cdb[4] = (unsigned char)prevent;
    return 6;
}

unsigned int RdcuScmdReadCapacity10(unsigned char *cdb)
{
    Zero(cdb, 10);
    cdb[0] = (unsigned char)RDCU_SCMD_OP_READ_CAPACITY10;
    return 10;
}

unsigned int RdcuScmdReadCapacity16(unsigned char *cdb, unsigned long length)
{
    Zero(cdb, 16);
    cdb[0] = (unsigned char)RDCU_SCMD_OP_SERVICE_IN16;
    cdb[1] = 0x10;
    PutBe32(cdb + 10, M32(length));
    return 16;
}

unsigned int RdcuScmdReadWrite(unsigned char *cdb, unsigned int dir, unsigned int size,
                               unsigned long lbaHigh, unsigned long lbaLow,
                               unsigned long count)
{
    unsigned int write;

    if (dir != RDCU_SCMD_READ && dir != RDCU_SCMD_WRITE) {
        return 0;
    }
    write = (dir == RDCU_SCMD_WRITE);
    switch (size) {
    case 10:
        if (M32(lbaHigh) != 0 || M32(count) > 0xFFFFUL) {
            return 0;
        }
        Zero(cdb, 10);
        cdb[0] = (unsigned char)(write ? RDCU_SCMD_OP_WRITE10 : RDCU_SCMD_OP_READ10);
        PutBe32(cdb + 2, M32(lbaLow));
        PutBe16(cdb + 7, M32(count));
        return 10;
    case 12:
        if (M32(lbaHigh) != 0) {
            return 0;
        }
        Zero(cdb, 12);
        cdb[0] = (unsigned char)(write ? RDCU_SCMD_OP_WRITE12 : RDCU_SCMD_OP_READ12);
        PutBe32(cdb + 2, M32(lbaLow));
        PutBe32(cdb + 6, M32(count));
        return 12;
    case 16:
        Zero(cdb, 16);
        cdb[0] = (unsigned char)(write ? RDCU_SCMD_OP_WRITE16 : RDCU_SCMD_OP_READ16);
        PutBe32(cdb + 2, M32(lbaHigh));
        PutBe32(cdb + 6, M32(lbaLow));
        PutBe32(cdb + 10, M32(count));
        return 16;
    default:
        return 0;
    }
}

unsigned int RdcuScmdSyncCache10(unsigned char *cdb, int immediate, unsigned long lba,
                                 unsigned long count)
{
    if (M32(count) > 0xFFFFUL) {
        return 0;
    }
    Zero(cdb, 10);
    cdb[0] = (unsigned char)RDCU_SCMD_OP_SYNC_CACHE10;
    cdb[1] = (unsigned char)(immediate != 0 ? 0x02 : 0x00);
    PutBe32(cdb + 2, M32(lba));
    PutBe16(cdb + 7, M32(count));
    return 10;
}

/* ------------------------------------------------------------------ */
/* Decoders                                                             */
/* ------------------------------------------------------------------ */

unsigned int RdcuScmdSense(const unsigned char *s, unsigned long received,
                           RDCU_SCMD_SENSE *out)
{
    unsigned int code;
    unsigned long n = M32(received);

    out->Format = RDCU_SCMD_SENSE_NONE;
    out->Deferred = 0;
    out->Given = 0;
    out->Key = 0;
    out->Asc = 0;
    out->Ascq = 0;
    if (s == 0 || n == 0) {
        return RDCU_SCMD_SENSE_NONE;
    }
    code = (unsigned int)(s[0] & 0x7F);
    if (code == 0x72 || code == 0x73) {
        /* Descriptor format: the three fields in the header, before the
         * additional sense length, so it bounds none of them. */
        if (n < 2) {
            return RDCU_SCMD_SENSE_NONE;
        }
        out->Format = RDCU_SCMD_SENSE_DESCRIPTOR;
        out->Deferred = (code == 0x73);
        out->Key = (unsigned int)(s[1] & 0x0F);
        out->Given = RDCU_SCMD_GIVEN_KEY;
        if (n > 2) {
            out->Asc = s[2];
            out->Given |= RDCU_SCMD_GIVEN_ASC;
        }
        if (n > 3) {
            out->Ascq = s[3];
            out->Given |= RDCU_SCMD_GIVEN_ASCQ;
        }
        return RDCU_SCMD_SENSE_DESCRIPTOR;
    }
    /* Fixed format, or a response code of none of the four read as fixed
     * (record 0025, section 2.3). */
    if (n < 3) {
        return RDCU_SCMD_SENSE_NONE;
    }
    if (n > 7 && n > 8UL + (unsigned long)s[7]) {
        n = 8UL + (unsigned long)s[7];
    }
    out->Format = (code == 0x70 || code == 0x71) ? RDCU_SCMD_SENSE_FIXED : RDCU_SCMD_SENSE_OTHER;
    out->Deferred = (code == 0x71);
    out->Key = (unsigned int)(s[2] & 0x0F);
    out->Given = RDCU_SCMD_GIVEN_KEY;
    if (n > 12) {
        out->Asc = s[12];
        out->Given |= RDCU_SCMD_GIVEN_ASC;
    }
    if (n > 13) {
        out->Ascq = s[13];
        out->Given |= RDCU_SCMD_GIVEN_ASCQ;
    }
    return out->Format;
}

unsigned int RdcuScmdInquiryData(const unsigned char *d, unsigned long received,
                                 RDCU_SCMD_INQUIRY *out)
{
    out->Qualifier = 0;
    out->Type = 0;
    out->Removable = 0;
    out->Version = 0;
    out->Format = 0;
    out->Length = 0;
    if (d == 0 || M32(received) < 5) {
        return 0;
    }
    out->Qualifier = (unsigned int)((d[0] >> 5) & 0x07);
    out->Type = (unsigned int)(d[0] & 0x1F);
    out->Removable = (unsigned int)((d[1] >> 7) & 0x01);
    out->Version = d[2];
    out->Format = (unsigned int)(d[3] & 0x0F);
    out->Length = 5UL + (unsigned long)d[4];
    return 1;
}

unsigned int RdcuScmdCapacity10(const unsigned char *d, unsigned long received,
                                unsigned long *lastLba, unsigned long *blockLength)
{
    *lastLba = 0;
    *blockLength = 0;
    if (d == 0 || M32(received) < 8) {
        return RDCU_SCMD_CAP_SHORT;
    }
    *lastLba = Be32(d);
    *blockLength = Be32(d + 4);
    return (*lastLba == 0xFFFFFFFFUL) ? RDCU_SCMD_CAP_NEED16 : RDCU_SCMD_CAP_OK;
}

unsigned int RdcuScmdCapacity16(const unsigned char *d, unsigned long received,
                                unsigned long *lastHigh, unsigned long *lastLow,
                                unsigned long *blockLength)
{
    *lastHigh = 0;
    *lastLow = 0;
    *blockLength = 0;
    if (d == 0 || M32(received) < 12) {
        return RDCU_SCMD_CAP_SHORT;
    }
    *lastHigh = Be32(d);
    *lastLow = Be32(d + 4);
    *blockLength = Be32(d + 8);
    return RDCU_SCMD_CAP_OK;
}

unsigned int RdcuScmdModeHeader(const unsigned char *d, unsigned long received,
                                int ten, RDCU_SCMD_MODE *out)
{
    unsigned long n = M32(received), total, header;

    out->Medium = 0;
    out->Specific = 0;
    out->WriteProtect = 0;
    out->BlockDescLength = 0;
    out->Pages = 0;
    out->End = 0;
    header = (ten != 0) ? 8UL : 4UL;
    if (d == 0 || n < header) {
        return 0;
    }
    /* The mode data length counts the bytes after itself. */
    if (ten != 0) {
        total = 2UL + Be16(d);
        out->Medium = d[2];
        out->Specific = d[3];
        out->BlockDescLength = Be16(d + 6);
    } else {
        total = 1UL + (unsigned long)d[0];
        out->Medium = d[1];
        out->Specific = d[2];
        out->BlockDescLength = d[3];
    }
    out->WriteProtect = (unsigned int)((out->Specific >> 7) & 0x01);
    out->End = (n < total) ? n : total;
    out->Pages = header + out->BlockDescLength;
    if (out->Pages > out->End) {
        out->Pages = out->End;
    }
    return 1;
}

unsigned long RdcuScmdModePage(const unsigned char *d, const RDCU_SCMD_MODE *m,
                               unsigned int page, unsigned int subpage)
{
    unsigned long at = m->Pages, length, head;
    unsigned int code, sub;

    while (at < m->End) {
        code = (unsigned int)(d[at] & 0x3F);
        if ((d[at] & 0x40) != 0) {
            /* The sub_page format: the subpage in byte 1, a 16-bit length
             * in bytes 2 and 3. */
            head = 4;
            if (m->End - at < head) {
                return RDCU_SCMD_NO_PAGE;
            }
            sub = d[at + 1];
            length = head + Be16(d + at + 2);
        } else {
            head = 2;
            if (m->End - at < head) {
                return RDCU_SCMD_NO_PAGE;
            }
            sub = 0;
            length = head + (unsigned long)d[at + 1];
        }
        if (code == page && sub == subpage) {
            return (length <= m->End - at) ? at : RDCU_SCMD_NO_PAGE;
        }
        at += length;
    }
    return RDCU_SCMD_NO_PAGE;
}
