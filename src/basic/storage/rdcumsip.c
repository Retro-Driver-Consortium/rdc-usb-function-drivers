/*
 * rdcumsip.c - the pure part of the storage upper side to the I/O
 * Supervisor (design record 0034, section 2.5; rdcumsip.h). Pure: no
 * header of any system, no lock, no allocation, no call into a core. The
 * commands are src/common's (rdcuscmd.h).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "rdcumsip.h"
#include "rdcumsib.h"
#include "rdcuscmd.h"
#include "rdcumem.h"

/* winpdr.c's made-up geometry: 255 heads of 63 sectors. */
#define IP_HEADS            255UL
#define IP_SPT              63UL

/* The port name the DCB carries (8 characters, space padded): the
   image's own (rdcumsib.h, design record 0047, section 7). */
static const char IpPortName[] = RDCUMS_IB_PORT_NAME;

unsigned int RdcuMsIpKindOf(unsigned int type)
{
    switch (type) {
    case 0x00U:             /* direct access */
    case 0x07U:             /* optical memory */
    case 0x0EU:             /* simplified direct access */
        return RDCUMS_IP_DISK;
    case 0x05U:             /* CD or DVD */
        return RDCUMS_IP_CD;
    default:
        return RDCUMS_IP_NONE;
    }
}

unsigned long RdcuMsIpBlockOf(unsigned int kind)
{
    if (kind == RDCUMS_IP_DISK) {
        return 512UL;
    }
    if (kind == RDCUMS_IP_CD) {
        return 2048UL;
    }
    return 0UL;
}

int RdcuMsIpServed(const RDCUMS_UNIT_INFO *u, unsigned int kind)
{
    return u->MediumReady != 0 && kind != RDCUMS_IP_NONE &&
           u->BlockSize == RdcuMsIpBlockOf(kind);
}

void RdcuMsIpSize(const RDCUMS_UNIT_INFO *u, unsigned int kind,
                  unsigned long *low, unsigned long *high)
{
    RdcuMsIpSizeBlock(u, RdcuMsIpBlockOf(kind), low, high);
}

void RdcuMsIpSizeBlock(const RDCUMS_UNIT_INFO *u, unsigned long block,
                       unsigned long *low, unsigned long *high)
{
    *low = 0;
    *high = 0;
    if (block == 0 || !u->MediumReady || u->BlockSize != block) {
        return;
    }
    /* the last block's full address plus one */
    *low = u->LastLbaLow + 1UL;
    *high = u->LastLbaHigh + (*low == 0 ? 1UL : 0UL);
}

static void IpPad(char *d, const unsigned char *s, unsigned int n)
{
    unsigned int i;

    for (i = 0; i < n; i++) {
        unsigned char c = s[i];
        d[i] = (char)((c < 0x20U || c > 0x7EU) ? ' ' : c);
    }
}

void RdcuMsIpDcb(const RDCUMS_UNIT_INFO *u, unsigned int kind, RDCUMS_IP_DCB *d)
{
    RdcuMsIpDcbSized(u, kind, RdcuMsIpBlockOf(kind), RDCUMS_IP_MAX_XFER, RDCUMS_IP_MAX_SG, d);
}

void RdcuMsIpDcbSized(const RDCUMS_UNIT_INFO *u, unsigned int kind, unsigned long block,
                       unsigned long max, unsigned int sg, RDCUMS_IP_DCB *d)
{
    d->DeviceType = (unsigned char)(kind == RDCUMS_IP_CD ? RDCUMS_IP_TYPE_CDROM : RDCUMS_IP_TYPE_DISK);
    d->BusType = (unsigned char)(kind == RDCUMS_IP_CD ? RDCUMS_IP_BUS_SCSI : RDCUMS_IP_BUS_ESDI);
    d->Unit = u->Number;
    d->MaxSg = (unsigned char)sg;
    d->InquiryFlags[0] = d->DeviceType;
    d->InquiryFlags[1] = (unsigned char)(u->Removable != 0 ? 0x80U : 0U);
    d->Pad[0] = d->Pad[1] = 0;
    d->DeviceFlags = RDCUMS_IP_DEV_PHYSICAL;
    /* removable by INQUIRY's bit (question 453); a CD always (winpdr.c) */
    if (u->Removable != 0 || kind == RDCUMS_IP_CD) {
        d->DeviceFlags |= RDCUMS_IP_DEV_REMOVABLE;
    }
    /* a removable disk's first request after a change of medium is
       answered IORS_UNCERTAIN_MEDIA (the watch, record 0034, section
       2.6): the DCB says the drive does so, DCB_DEV_SYNC_MED_CHG_SUPPORT
       (the 98 DDK's DCB.H 641-645: "when u first access a drive with
       media changed,  drive returns an error"; record 0034, section 2.14) */
    if (kind == RDCUMS_IP_DISK && u->Removable != 0) {
        d->DeviceFlags |= RDCUMS_IP_DEV_SYNC_MED_CHG;
    }
    if (kind == RDCUMS_IP_DISK && u->WriteProtect == 0) {
        d->DeviceFlags |= RDCUMS_IP_DEV_WRITEABLE;
    }
    d->DmdFlags = RDCUMS_IP_DMD_PHYSICAL | RDCUMS_IP_DMD_PROT_MODE;
    if (block != 512UL) {
        d->DmdFlags |= RDCUMS_IP_DMD_NOT_512;
    }
    RdcuMsIpSizeBlock(u, block, &d->SectorsLow, &d->SectorsHigh);
    d->BlockSize = block;
    d->Heads = IP_HEADS;
    d->SectorsPerTrack = IP_SPT;
    if (d->SectorsHigh != 0) {
        d->Cylinders = 0xFFFFFFFFUL / (IP_HEADS * IP_SPT);
    } else {
        d->Cylinders = d->SectorsLow / (IP_HEADS * IP_SPT);
        if (d->Cylinders == 0) {
            d->Cylinders = 1;
        }
    }
    if (u->MaxXfer != 0 && u->MaxXfer < max) {
        max = u->MaxXfer;
    }
    max -= max % block;
    if (max == 0) {
        max = block;
    }
    d->MaxXfer = max;
    IpPad(d->Vendor, &u->Inquiry[8], 8);
    IpPad(d->Product, &u->Inquiry[16], 16);
    IpPad(d->Revision, &u->Inquiry[32], 4);
    IpPad(d->PortName, (const unsigned char *)IpPortName, 8);
}

#define IP_BAD_BYTES 0xFFFFFFFFUL

/* A count of the IOR or of a pair in bytes, or the sentinel when it
   does not fit the IOS byte count or is not block aligned. */
static unsigned long IpBytes(unsigned long count, unsigned long flags, unsigned long block)
{
    if (block == 0 || count >= IP_BAD_BYTES) {
        return IP_BAD_BYTES;
    }
    if ((flags & RDCUMS_IP_F_CHAR) != 0) {
        return (count % block) == 0 ? count : IP_BAD_BYTES;
    }
    if (count > (IP_BAD_BYTES - 1UL) / block) {
        return IP_BAD_BYTES;
    }
    return count * block;
}

static unsigned int IpBegin(const RDCUMS_IP_IOR *r, unsigned long blockSize,
                            RDCUMS_IP_CUR *c, unsigned int maxSg)
{
    unsigned long total = IpBytes(r->Count, r->Flags, blockSize);

    c->Total = 0;
    c->Done = 0;
    c->Entry = 0;
    c->EntryDone = 0;
    if (total == IP_BAD_BYTES) {
        return RDCUMS_IP_BAD;
    }
    if ((r->Flags & RDCUMS_IP_F_SCATTER) != 0 && total != 0) {
        const RDCUMS_IP_SG *e = (const RDCUMS_IP_SG *)r->Buffer;
        unsigned long seen = 0;
        unsigned int n = 0;

        /* A large logical list must cover the whole IOP before any
           write can reach the device. */
        if (maxSg != 0 && e == 0) {
            return RDCUMS_IP_BAD;
        }
        for (; seen < total; e++, n++) {
            unsigned long b;

            if (maxSg != 0 && n == maxSg) {
                return RDCUMS_IP_BAD;
            }
            if (e->Count == 0) {
                if (maxSg != 0) {
                    return RDCUMS_IP_BAD;
                }
                break;
            }
            b = IpBytes(e->Count, r->Flags, blockSize);
            if (b == IP_BAD_BYTES || (maxSg != 0 && e->Address == 0)) {
                return RDCUMS_IP_BAD;
            }
            seen += (b > total - seen) ? total - seen : b;
        }
    }
    if (maxSg != 0 && total != 0 && r->Buffer == 0) {
        return RDCUMS_IP_BAD;
    }
    c->Total = total;
    return RDCUMS_IP_GO;
}

unsigned int RdcuMsIpBegin(const RDCUMS_IP_IOR *r, unsigned long blockSize,
                           RDCUMS_IP_CUR *c)
{
    return IpBegin(r, blockSize, c, 0);
}

unsigned int RdcuMsIpBeginLarge(const RDCUMS_IP_IOR *r, unsigned long block, RDCUMS_IP_CUR *c)
{
    return IpBegin(r, block, c, RDCUMS_IP_LARGE_SG);
}

/* Walk the logical list across noncontiguous buffers. A null buffer only
   measures or advances; a short list stops at its zero-count pair.
   IP_BAD_BYTES distinguishes a malformed span from a short list. */
static unsigned long IpWalk(const RDCUMS_IP_IOR *r, unsigned long blockSize,
                            RDCUMS_IP_CUR *c, unsigned long bytes,
                            unsigned char *buffer, int toBuffer)
{
    const RDCUMS_IP_SG *list = (const RDCUMS_IP_SG *)r->Buffer;
    unsigned long moved = 0;

    while (moved < bytes && list[c->Entry].Count != 0) {
        const RDCUMS_IP_SG *e = &list[c->Entry];
        unsigned long span = IpBytes(e->Count, r->Flags, blockSize);
        unsigned long n;

        if (span == IP_BAD_BYTES || c->EntryDone >= span) {
            return IP_BAD_BYTES;
        }
        n = span - c->EntryDone;
        if (n > bytes - moved) {
            n = bytes - moved;
        }
        if (buffer != 0) {
            unsigned char *page = (unsigned char *)e->Address + c->EntryDone;
            const unsigned char *src = toBuffer ? page : buffer + moved;
            unsigned char *dst = toBuffer ? buffer + moved : page;
            RdcuMemCopy(dst, src, n);
        }
        moved += n;
        c->EntryDone += n;
        if (c->EntryDone == span) {
            c->Entry++;
            c->EntryDone = 0;
        }
    }
    return moved;
}

static unsigned int IpNext(const RDCUMS_IP_IOR *r, unsigned long blockSize,
                           unsigned long maxXfer, const RDCUMS_IP_CUR *c,
                           RDCUMS_IP_PIECE *p, int direct, int large)
{
    unsigned long take;
    unsigned long blocks;
    unsigned long lbaLow;
    unsigned long lbaHigh;
    unsigned long offBlocks;
    unsigned int size;
    unsigned int i;

    for (i = 0; i < sizeof(p->Cdb); i++) {
        p->Cdb[i] = 0;
    }
    p->CdbLength = 0;
    p->Direction = (unsigned char)(r->Func == RDCUMS_IP_WRITE ? RDCUMS_DIR_OUT : RDCUMS_DIR_IN);
    p->Pad[0] = p->Pad[1] = 0;
    p->Data = 0;
    p->Bytes = 0;
    if (c->Done >= c->Total) {
        return RDCUMS_IP_END;
    }
    if (blockSize == 0) {
        return RDCUMS_IP_BAD;
    }
    take = c->Total - c->Done;
    if (maxXfer < blockSize) {
        maxXfer = blockSize;
    }
    maxXfer -= maxXfer % blockSize;
    if (take > maxXfer) {
        take = maxXfer;
    }
    if ((r->Flags & RDCUMS_IP_F_SCATTER) != 0) {
        const RDCUMS_IP_SG *e = (const RDCUMS_IP_SG *)r->Buffer + c->Entry;
        unsigned long span = IpBytes(e->Count, r->Flags, blockSize);
        unsigned long first;

        if (span == IP_BAD_BYTES || (c->EntryDone != 0 && c->EntryDone >= span)) {
            return RDCUMS_IP_BAD;
        }
        first = span - c->EntryDone;
        if (direct) {
            if (take > first) {
                take = first;
            }
            if (take != 0 && e->Address != 0) {
                p->Data = (unsigned char *)e->Address + c->EntryDone;
            }
        } else {
            RDCUMS_IP_CUR next = *c;
            unsigned long gather = 8192UL;

            /* Joining pairs reduces command overhead, but every outstanding
               IOP allocates its own nonpaged buffer at dispatch level. Do not
               enlarge an allocation by gathering beyond two 4 KiB pages. */
            if (first > gather) {
                gather = first;
            }
            if (!large && take > gather) {
                take = gather;
            }
            take = IpWalk(r, blockSize, &next, take, 0, 0);
            if (take == IP_BAD_BYTES) {
                return RDCUMS_IP_BAD;
            }
        }
        if (take == 0) {
            return RDCUMS_IP_SHORT;
        }
    } else {
        p->Data = (unsigned char *)r->Buffer + c->Done;
    }
    blocks = take / blockSize;
    offBlocks = c->Done / blockSize;
    lbaLow = r->StartLow + offBlocks;
    lbaHigh = r->StartHigh + (lbaLow < offBlocks ? 1UL : 0UL);
    /* (10) when its fields hold it, else (16) */
    if (lbaHigh == 0 && blocks <= 0xFFFFUL && lbaLow + (blocks - 1UL) >= lbaLow) {
        size = 10U;
    } else {
        size = 16U;
    }
    p->CdbLength = (unsigned char)RdcuScmdReadWrite(p->Cdb,
        r->Func == RDCUMS_IP_WRITE ? RDCU_SCMD_WRITE : RDCU_SCMD_READ, size, lbaHigh, lbaLow, blocks);
    p->Bytes = take;
    return RDCUMS_IP_GO;
}

unsigned int RdcuMsIpNext(const RDCUMS_IP_IOR *r, unsigned long blockSize,
                          unsigned long maxXfer, const RDCUMS_IP_CUR *c,
                          RDCUMS_IP_PIECE *p)
{
    return IpNext(r, blockSize, maxXfer, c, p, 0, 0);
}

unsigned int RdcuMsIpNextLarge(const RDCUMS_IP_IOR *r, unsigned long block, unsigned long max,
                               const RDCUMS_IP_CUR *c, RDCUMS_IP_PIECE *p)
{
    return IpNext(r, block, max, c, p, 0, 1);
}

unsigned long RdcuMsIpLargeTimeout(unsigned long bytes)
{
    /* The timed IOP still owns the absolute deadline and recovery reserve. */
    return 4000UL + 1000UL * (bytes / 65536UL + ((bytes % 65536UL) != 0));
}

unsigned int RdcuMsIpNextDirect(const RDCUMS_IP_IOR *r, unsigned long blockSize,
                                unsigned long maxXfer, const RDCUMS_IP_CUR *c,
                                RDCUMS_IP_PIECE *p)
{
    return IpNext(r, blockSize, maxXfer, c, p, 1, 0);
}

int RdcuMsIpAdvance(const RDCUMS_IP_IOR *r, unsigned long blockSize,
                    RDCUMS_IP_CUR *c, unsigned long bytes)
{
    RDCUMS_IP_CUR next = *c;

    if (c->Done > c->Total || bytes > c->Total - c->Done ||
        ((r->Flags & RDCUMS_IP_F_SCATTER) != 0 &&
         IpWalk(r, blockSize, &next, bytes, 0, 0) != bytes)) {
        return 0;
    }
    next.Done += bytes;
    *c = next;
    return 1;
}

int RdcuMsIpCopyPiece(const RDCUMS_IP_IOR *r, unsigned long blockSize,
                       const RDCUMS_IP_CUR *c, void *buffer, unsigned long bytes,
                       int toBuffer)
{
    RDCUMS_IP_CUR here = *c;

    return bytes < IP_BAD_BYTES &&
           IpWalk(r, blockSize, &here, bytes, (unsigned char *)buffer, toBuffer) == bytes;
}

unsigned int RdcuMsIpStatus(unsigned int status, const unsigned char *sense,
                            unsigned int senseLength)
{
    RDCU_SCMD_SENSE s;

    switch (status & 0x3FU) {
    case RDCUMS_S_SUCCESS:
        return RDCUMS_IP_S_SUCCESS;
    case RDCUMS_S_NO_DEVICE:
    case RDCUMS_S_KEPT:
        return RDCUMS_IP_S_NO_DEVICE;
    case RDCUMS_S_INVALID_REQUEST:
        return RDCUMS_IP_S_INVALID_COMMAND;
    case RDCUMS_S_RESOURCE:
        return RDCUMS_IP_S_MEMORY_ERROR;
    default:
        break;
    }
    if ((status & RDCUMS_S_SENSE_VALID) != 0 && sense != 0 &&
        RdcuScmdSense(sense, senseLength, &s) != RDCU_SCMD_SENSE_NONE) {
        if (s.Key == 0x2U && s.Asc == 0x3AU) {
            return RDCUMS_IP_S_NO_MEDIA;
        }
        if (s.Key == 0x7U) {
            return RDCUMS_IP_S_WRITE_PROTECT;
        }
        if (s.Key == 0x6U && s.Asc == 0x28U) {
            return RDCUMS_IP_S_UNCERTAIN_MEDIA;
        }
    }
    return RDCUMS_IP_S_MEDIA_ERROR;
}

void RdcuMsIpChangedSense(unsigned char *sense)
{
    unsigned int i;

    for (i = 0; i < 18U; i++) {
        sense[i] = 0;
    }
    sense[0] = 0x70U;       /* current, fixed format */
    sense[2] = 0x06U;       /* UNIT ATTENTION */
    sense[7] = 10U;         /* additional sense length */
    sense[12] = 0x28U;      /* not ready to ready change, medium may have changed */
}

/* (high:low) * m into 64 bits as two halves, every 32-bit m (the high half
   kept to 32 bits: no disk has a size past 2^64 bytes); in 16-bit pieces,
   so that no product passes 32 bits */
static void IpMul(unsigned long low, unsigned long high, unsigned long m,
                  unsigned long *outLow, unsigned long *outHigh)
{
    unsigned long a0 = low & 0xFFFFUL;
    unsigned long a1 = low >> 16;
    unsigned long m0 = m & 0xFFFFUL;
    unsigned long m1 = m >> 16;
    unsigned long p00 = a0 * m0;
    unsigned long p01 = a0 * m1;
    unsigned long p10 = a1 * m0;
    unsigned long p11 = a1 * m1;
    unsigned long mid = (p00 >> 16) + (p01 & 0xFFFFUL) + (p10 & 0xFFFFUL);

    *outLow = (p00 & 0xFFFFUL) | ((mid & 0xFFFFUL) << 16);
    *outHigh = high * m + p11 + (p01 >> 16) + (p10 >> 16) + (mid >> 16);
}

/* The largest cylinder a BIOS gives: 255 heads of 63 sectors. */
#define IP_CYL_MAX          (IP_HEADS * IP_SPT)

int RdcuMsIpBiosMatch(unsigned long deviceFlags, unsigned int int13,
                      unsigned long sectorsLow, unsigned long sectorsHigh,
                      unsigned long blockSize, unsigned long heads, unsigned long spt,
                      const RDCUMS_UNIT_INFO *u)
{
    unsigned long aLow, aHigh, bLow, bHigh, nLow, nHigh, dLow, dHigh, cLow, cHigh, cyl;

    if ((deviceFlags & (RDCUMS_IP_DEV_PHYSICAL | RDCUMS_IP_DEV_RMM)) !=
        (RDCUMS_IP_DEV_PHYSICAL | RDCUMS_IP_DEV_RMM)) {
        return 0;
    }
    if (int13 < 0x80U && (deviceFlags & RDCUMS_IP_DEV_RMM_INT13) == 0) {
        return 0;
    }
    /* an INT 13h drive's DCB may say no block size (the real mode mapper's
       DCBs of 98 SE and ME said 0): its sectors are of 512 bytes */
    if (blockSize == 0) {
        blockSize = 512UL;
    }
    if (u->MediumReady == 0 || u->BlockSize == 0 || blockSize > 0x100000UL || u->BlockSize > 0x100000UL) {
        return 0;
    }
    if (sectorsLow == 0 && sectorsHigh == 0) {
        return 0;
    }
    IpMul(sectorsLow, sectorsHigh, blockSize, &aLow, &aHigh);
    nLow = u->LastLbaLow + 1UL;
    nHigh = u->LastLbaHigh + (nLow == 0 ? 1UL : 0UL);
    IpMul(nLow, nHigh, u->BlockSize, &bLow, &bHigh);
    if (aHigh > bHigh || (aHigh == bHigh && aLow > bLow)) {
        return 0;
    }
    /* a BIOS gives a disk in whole cylinders of its geometry, up to 1024 of
       them, and may keep its last cylinder back (the reading's INT 13h 81h
       drive of 1023 cylinders on a disk of 1024): the unit counts as the
       drive when the drive's size falls short of the unit's by less than
       two cylinders, or is 1024 whole cylinders */
    cyl = (heads >= 1UL && heads <= IP_HEADS && spt >= 1UL && spt <= IP_SPT) ? heads * spt : IP_CYL_MAX;
    if (sectorsHigh == 0 && sectorsLow == 1024UL * cyl) {
        return 1;
    }
    dLow = bLow - aLow;
    dHigh = bHigh - aHigh - (bLow < aLow ? 1UL : 0UL);
    IpMul(2UL * cyl, 0UL, blockSize, &cLow, &cHigh);
    return dHigh < cHigh || (dHigh == cHigh && dLow < cLow);
}

void RdcuMsIpListCopy(const RDCUMS_IP_SG *list, unsigned long blockSize,
                      unsigned char *buffer, unsigned long len, unsigned long limit,
                      int toBuffer)
{
    unsigned long sum = 0;
    unsigned long unit = 1;
    unsigned long off = 0;
    unsigned int k;

    for (k = 0; k < 64U && list[k].Count != 0; k++) {
        sum += list[k].Count;
    }
    if (blockSize != 0 && sum * blockSize == len) {
        unit = blockSize;
    } else if (sum * 512UL == len) {
        unit = 512UL;
    }
    if (limit > len) {
        limit = len;
    }
    for (k = 0; k < 64U && list[k].Count != 0 && off < limit; k++) {
        unsigned long n = list[k].Count * unit;
        unsigned char *a = (unsigned char *)list[k].Address;

        if (n > limit - off) {
            n = limit - off;
        }
        if (toBuffer) {
            RdcuMemCopy(buffer + off, a, n);
        } else {
            RdcuMemCopy(a, buffer + off, n);
        }
        off += n;
    }
}
