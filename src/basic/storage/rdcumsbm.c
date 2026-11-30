/*
 * rdcumsbm.c - BIOS disk identity (rdcumsbm.h; design record 0049).
 * Pure decisions, with synchronous sector reads supplied by the host.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include "rdcumsbm.h"
#include "rdcumsip.h"

/* A 64-bit count times a 32-bit block size, as six base-65536 digits.
   The extra digits prevent a large capacity wrapping into a small fit. */
static void BmProduct(unsigned long Low, unsigned long High,
                       unsigned long Size, unsigned long *P)
{
    unsigned long a[4], b[2], v, carry;
    unsigned int i, j;
    a[0] = Low & 0xFFFFUL; a[1] = Low >> 16;
    a[2] = High & 0xFFFFUL; a[3] = High >> 16;
    b[0] = Size & 0xFFFFUL; b[1] = Size >> 16;
    for (i = 0; i < 6; i++) { P[i] = 0; }
    for (i = 0; i < 2; i++) {
        carry = 0;
        for (j = 0; j < 4; j++) {
            v = a[j] * b[i] + P[i + j] + carry;
            P[i + j] = v & 0xFFFFUL;
            carry = v >> 16;
        }
        P[i + 4] = carry;
    }
}

static int BmSize(const RDCUMS_BM_DRIVE *D, const RDCUMS_BM_UNIT *U)
{
    unsigned long low, high, a[6], b[6];
    unsigned int i;
    RDCUMS_UNIT_INFO info;
    low = U->LastLow + 1UL;
    high = U->LastHigh + (low == 0 ? 1UL : 0UL);
    if ((low == 0 && high == 0) || U->BlockSize == 0) { return 0; }
    if (D->HasEdd) {
        if (D->BytesPerSector != 0 && D->BytesPerSector != 512UL) { return 0; }
        BmProduct(D->CountLow, D->CountHigh, 512UL, a);
        BmProduct(low, high, U->BlockSize, b);
        for (i = 0; i < 6; i++) {
            if (a[i] != b[i]) { return 0; }
        }
        return 1;
    }
    if (!D->Has08) { return 0; }
    BmProduct(D->Cylinders, 0UL, D->Heads, a);
    low = a[0] | (a[1] << 16);
    high = a[2] | (a[3] << 16);
    BmProduct(low, high, D->Spt, a);
    if (a[4] != 0 || a[5] != 0) { return 0; }
    info.MediumReady = 1;
    info.BlockSize = U->BlockSize;
    info.LastLbaLow = U->LastLow;
    info.LastLbaHigh = U->LastHigh;
    /* Question 804's implementation owns the exact inequalities. */
    return RdcuMsIpBiosMatch(RDCUMS_IP_DEV_PHYSICAL | RDCUMS_IP_DEV_RMM,
                             0x80U, a[0] | (a[1] << 16),
                             a[2] | (a[3] << 16), 512UL,
                             D->Heads, D->Spt, &info);
}

static void BmDecode(const unsigned char *S, RDCUMS_BM_CACHE *C)
{
    /* FAT BPB offsets within the volume boot sector. */
    static const unsigned int off[RDCUMS_BM_FIELDS] = {
        0, 11, 13, 14, 16, 17, 19, 21, 22, 24, 26, 28, 32,
        36, 40, 42, 44, 48, 50
    };
    static const unsigned int width[RDCUMS_BM_FIELDS] = {
        0, 2, 1, 2, 1, 2, 2, 1, 2, 2, 2, 4, 4, 4, 2, 2, 4, 2, 2
    };
    unsigned int i, j;
    unsigned long v;
    C->Signature = S[510] == 0x55U && S[511] == 0xAAU;
    for (i = 1; i < RDCUMS_BM_FIELDS; i++) {
        v = 0;
        for (j = 0; j < width[i]; j++) {
            v |= (unsigned long)S[off[i] + j] << (8U * j);
        }
        C->Bpb.Field[i] = v;
    }
}

void RdcuMsBmMatch(const RDCUMS_BM_DRIVE *Drives, unsigned int DriveCount,
                   const RDCUMS_BM_UNIT *Units, unsigned int UnitCount,
                   RDCUMS_BM_READ Read, void *Context,
                   RDCUMS_BM_WORK *Work, RDCUMS_BM_RESULT *Result)
{
    unsigned int d, u, k, n, c, f, limit, invalid, fits, unknown, chosen, other, uncertain;
    RDCUMS_BM_EDGE *e;
    const RDCUMS_BM_DRIVE *drive;
    const RDCUMS_BM_BPB *bpb;
    RDCUMS_BM_CACHE *entry;
    invalid = DriveCount > RDCUMS_BM_DRIVES || UnitCount > RDCUMS_BM_UNITS;
    n = DriveCount > RDCUMS_BM_DRIVES ? RDCUMS_BM_DRIVES : DriveCount;
    for (d = 0; d < n; d++) {
        if (Drives[d].DosCount > RDCUMS_BM_DRIVES) { invalid = 1; }
    }
    for (d = 0; d < RDCUMS_BM_DRIVES; d++) {
        Result->Reason[d] = RDCUMS_BM_UNRESOLVED;
        Result->Id[d] = 0;
        for (u = 0; u < RDCUMS_BM_UNITS; u++) {
            Result->Edge[d][u].State = RDCUMS_BM_UNKNOWN;
            Result->Edge[d][u].Field = RDCUMS_BM_NONE;
        }
    }
    if (invalid) { return; }
    for (u = 0; u < UnitCount; u++) {
        c = 0;
        for (d = 0; d < n; d++) {
            drive = &Drives[d];
            e = &Result->Edge[d][u];
            e->State = RDCUMS_BM_MISMATCH;
            if (!BmSize(drive, &Units[u])) { continue; }
            /* a drive with no DOS drive, or an incomplete list, is never
               matched, but a unit its size fits might be that disk: the
               edge stays unknown, so no other drive takes that unit */
            e->State = RDCUMS_BM_UNKNOWN;
            if (!drive->Complete || drive->DosCount == 0) { continue; }
            if (!Units[u].Eligible || Units[u].BlockSize != 512UL) { continue; }
            e->State = RDCUMS_BM_FIT;
            uncertain = 0;
            for (k = 0; k < drive->DosCount; k++) {
                bpb = &drive->Dos[k];
                for (f = 0; f < c; f++) {
                    if (Work->Cache[f].Lba == bpb->Field[RDCUMS_BM_HIDDEN]) { break; }
                }
                entry = &Work->Cache[f];
                if (f == c) {
                    c++;
                    entry->Lba = bpb->Field[RDCUMS_BM_HIDDEN];
                    entry->Ok = Read != 0 && Read(Context, u, entry->Lba, Work->Sector);
                    if (entry->Ok) { BmDecode(Work->Sector, entry); }
                }
                if (!entry->Ok) {
                    uncertain = 1;
                    continue;
                }
                if (!entry->Signature) {
                    e->State = RDCUMS_BM_MISMATCH;
                    if (e->Field == RDCUMS_BM_NONE) { e->Field = RDCUMS_BM_SIGNATURE; }
                    continue;
                }
                limit = bpb->Fat32Present ? RDCUMS_BM_FIELDS : RDCUMS_BM_FAT32;
                /* hidden sectors is where the boot sector was read; the
                   boot sector's own copy may count from its extended
                   partition's table, so it is not compared */
                for (f = 1; f < limit; f++) {
                    if (f != RDCUMS_BM_HIDDEN && bpb->Field[f] != entry->Bpb.Field[f]) { break; }
                }
                if (f != limit) {
                    e->State = RDCUMS_BM_MISMATCH;
                    if (e->Field == RDCUMS_BM_NONE) { e->Field = f; }
                    continue;
                }
                if (!bpb->Fat32Present && bpb->Field[RDCUMS_BM_FAT16] == 0) {
                    uncertain = 1;
                }
            }
            /* a proven mismatch stands; only an unproven fit is unknown */
            if (uncertain && e->State == RDCUMS_BM_FIT) { e->State = RDCUMS_BM_UNKNOWN; }
        }
    }
    for (d = 0; d < n; d++) {
        if (!Drives[d].Complete || Drives[d].DosCount == 0) { continue; }
        fits = 0; unknown = 0; chosen = 0;
        for (u = 0; u < UnitCount; u++) {
            if (Result->Edge[d][u].State == RDCUMS_BM_FIT) { fits++; chosen = u; }
            if (Result->Edge[d][u].State == RDCUMS_BM_UNKNOWN) { unknown++; }
        }
        Result->Reason[d] = RDCUMS_BM_NO_FIT;
        if (fits > 1) { Result->Reason[d] = RDCUMS_BM_AMBIGUOUS; }
        else if (unknown) { Result->Reason[d] = RDCUMS_BM_UNKNOWN_EDGE; }
        else if (fits == 1) {
            other = 0;
            for (k = 0; k < n; k++) {
                if (k == d) { continue; }
                if (Result->Edge[k][chosen].State == RDCUMS_BM_FIT) { other++; }
                if (Result->Edge[k][chosen].State == RDCUMS_BM_UNKNOWN) { unknown++; }
            }
            Result->Reason[d] = other ? RDCUMS_BM_AMBIGUOUS :
                (unknown ? RDCUMS_BM_UNKNOWN_EDGE : RDCUMS_BM_MATCHED);
            if (Result->Reason[d] == RDCUMS_BM_MATCHED) { Result->Id[d] = Units[chosen].Id; }
        }
    }
}
