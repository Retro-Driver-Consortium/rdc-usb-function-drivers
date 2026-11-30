/*
 * rdcumsbi.c - pure INT 13h answers, record 0049, question 1129 and
 * section 13. The caller owns the disk request and the V86 copies.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "rdcumsbi.h"

static unsigned int BiWord(const unsigned char *P)
{
    return (unsigned int)P[0] | ((unsigned int)P[1] << 8);
}

static unsigned long BiLong(const unsigned char *P)
{
    return (unsigned long)P[0] | ((unsigned long)P[1] << 8) |
           ((unsigned long)P[2] << 16) | ((unsigned long)P[3] << 24);
}

int RdcuMsBiRange(unsigned int Seg, unsigned int Off, unsigned long Bytes)
{
    unsigned long p;

    if (Seg > 0xFFFFU || Off > 0xFFFFU) {
        return 0;
    }
    p = (unsigned long)Seg * 16UL + Off;
    return p < 0x10FFF0UL && Bytes <= 0x10FFF0UL - p;
}

static unsigned int BiAnswer(RDCUMS_BI_REGS *R, unsigned int Status, int Carry)
{
    R->Ax = (unsigned short)((R->Ax & 0xFFU) | (Status << 8));
    R->Flags = (unsigned short)((R->Flags & 0xFFFEU) | (Carry ? 1U : 0U));
    return Status;
}

static unsigned int BiStatus(RDCUMS_BI_REGS *R, unsigned int Status)
{
    return BiAnswer(R, Status, Status != 0);
}

/* Subtract the starting LBA, rather than adding the count at 2^64's end. */
static int BiFits(const RDCUMS_BI_DRIVE *D, const RDCUMS_BI_ACTION *A)
{
    unsigned long low, high;

    if (A->LbaHigh > D->SectorsHigh ||
        (A->LbaHigh == D->SectorsHigh && A->LbaLow >= D->SectorsLow)) {
        return 0;
    }
    low = D->SectorsLow - A->LbaLow;
    high = D->SectorsHigh - A->LbaHigh - (D->SectorsLow < A->LbaLow ? 1UL : 0UL);
    return high != 0 || A->Count <= low;
}

static int BiCount(const RDCUMS_BI_MEM *M, const RDCUMS_BI_ACTION *A,
                   unsigned int Done)
{
    unsigned int seg, off;
    unsigned char b[2];
    unsigned long p;

    if (!A->Packet) {
        return 1;
    }
    b[0] = (unsigned char)Done;
    b[1] = (unsigned char)(Done >> 8);
    /* Canonicalize +2, including a packet starting at offset FFFFh. */
    p = (unsigned long)A->PacketSeg * 16UL + A->PacketOff + 2UL;
    seg = (unsigned int)(p > 0xFFFFFUL ? 0xFFFFUL : p >> 4);
    off = (unsigned int)(p - (unsigned long)seg * 16UL);
    return M != 0 && M->Write != 0 &&
           M->Write(M->Context, seg, off, b, 2);
}

static unsigned int BiReject(RDCUMS_BI_REGS *R, RDCUMS_BI_ACTION *A,
                            const RDCUMS_BI_MEM *M, unsigned int Status)
{
    R->Ax = (unsigned short)(R->Ax & 0xFF00U);
    if (!BiCount(M, A, 0)) {
        Status = 0x01U;
    }
    A->Kind = RDCUMS_BI_NONE;
    return BiStatus(R, Status);
}

unsigned int RdcuMsBiEnd(RDCUMS_BI_REGS *R, RDCUMS_BI_ACTION *A,
                        const RDCUMS_BI_MEM *M, unsigned int Done,
                        unsigned int Result)
{
    unsigned int status = 0;

    if (Done > A->Count) {
        Done = A->Count;
    }
    if (Result != RDCUMS_BI_OK) {
        status = A->Kind == RDCUMS_BI_WRITE ? 0xCCU : 0x10U;
    }
    R->Ax = (unsigned short)((R->Ax & 0xFF00U) | Done);
    if (!BiCount(M, A, Done)) {
        status = 0x01U;
    }
    A->Kind = RDCUMS_BI_NONE;
    return BiStatus(R, status);
}

static unsigned int BiBegin(RDCUMS_BI_REGS *R, const RDCUMS_BI_DRIVE *D,
                          unsigned int Last, int Busy, int Gone,
                          const RDCUMS_BI_MEM *M, RDCUMS_BI_ACTION *A)
{
    unsigned int fn, c, h, s, n, i;
    unsigned long bytes, linear;
    unsigned char p[16], info[66];
    const RDCUMS_BI_ANSWER *answer;

    A->Kind = RDCUMS_BI_NONE;
    A->Count = 0;
    A->Seg = 0;
    A->Off = 0;
    A->LbaLow = 0;
    A->LbaHigh = 0;
    A->Packet = 0;
    A->PacketSeg = R->Ds;
    A->PacketOff = R->Si;
    if (Busy) {
        return BiStatus(R, 0xAAU);
    }
    if (Gone) {
        return BiStatus(R, 0x80U);
    }
    fn = (R->Ax >> 8) & 0xFFU;
    switch (fn) {
    case 0x00U: case 0x0CU: case 0x0DU: case 0x10U: case 0x11U: case 0x47U:
        return BiStatus(R, 0);
    case 0x01U:
        return BiStatus(R, Last & 0xFFU);
    case 0x08U: case 0x15U: case 0x41U:
        if (fn == 0x41U && R->Bx != 0x55AAU) {
            return BiStatus(R, 0x01U);
        }
        answer = fn == 0x08U ? &D->Geom : (fn == 0x15U ? &D->Type : &D->Ext);
        R->Cx = (unsigned short)answer->Cx;
        if (fn == 0x41U) {
            R->Bx = (unsigned short)answer->Bx;
        } else {
            R->Dx = (unsigned short)answer->Dx;
        }
        /* 41h's AH is the extensions' version and 15h's the drive's type:
           the carry is the scan's own; 08h's AH is a status */
        return BiAnswer(R, answer->Ah, fn == 0x08U ? (answer->Failed || answer->Ah != 0) :
                        answer->Failed);
    case 0x48U:
        if (D->InfoFailed) {
            return BiStatus(R, D->InfoAh);
        }
        if (!RdcuMsBiRange(R->Ds, R->Si, 2) || M == 0 || M->Read == 0 ||
            !M->Read(M->Context, R->Ds, R->Si, p, 2)) {
            return BiStatus(R, 0x01U);
        }
        n = BiWord(p);
        if (n < 0x1AU) {
            return BiStatus(R, 0x01U);
        }
        s = BiWord(D->Info);
        if (s > 66U) {
            s = 66U;
        }
        if (s < 0x1AU) {
            return BiStatus(R, 0x01U);
        }
        if (n > s) {
            n = s;
        }
        if (!RdcuMsBiRange(R->Ds, R->Si, n) || M->Write == 0) {
            return BiStatus(R, 0x01U);
        }
        for (i = 0; i < n; i++) {
            info[i] = D->Info[i];
        }
        info[0] = (unsigned char)n;
        info[1] = (unsigned char)(n >> 8);
        if (!M->Write(M->Context, R->Ds, R->Si, info, n)) {
            return BiStatus(R, 0x01U);
        }
        return BiStatus(R, D->InfoAh);
    case 0x02U: case 0x03U: case 0x04U:
        A->Count = R->Ax & 0xFFU;
        c = ((R->Cx >> 8) & 0xFFU) | ((R->Cx & 0xC0U) << 2);
        h = (R->Dx >> 8) & 0xFFU;
        s = R->Cx & 0x3FU;
        if (s == 0 || s > D->Spt || h >= D->Heads || c >= D->Cyls ||
            D->Heads > 256U || D->Spt > 63U ||
            A->Count == 0 || A->Count > 127U) {
            return BiReject(R, A, M, 0x04U);
        }
        A->LbaLow = ((unsigned long)c * D->Heads + h) * D->Spt + s - 1UL;
        A->Seg = R->Es;
        A->Off = R->Bx;
        A->Kind = fn - 1U;
        break;
    case 0x42U: case 0x43U: case 0x44U:
        if (!RdcuMsBiRange(R->Ds, R->Si, 16) || M == 0 || M->Read == 0 ||
            !M->Read(M->Context, R->Ds, R->Si, p, 16)) {
            return BiReject(R, A, M, 0x01U);
        }
        A->Packet = 1;
        A->Count = BiWord(p + 2);
        if (p[0] < 0x10U || A->Count == 0 || A->Count > 0x7FU ||
            BiLong(p + 4) == 0xFFFFFFFFUL) {
            return BiReject(R, A, M, 0x01U);
        }
        A->Off = BiWord(p + 4);
        A->Seg = BiWord(p + 6);
        A->LbaLow = BiLong(p + 8);
        A->LbaHigh = BiLong(p + 12);
        A->Kind = fn - 0x41U;
        break;
    default:
        return BiStatus(R, 0x01U);
    }
    if (!BiFits(D, A)) {
        return BiReject(R, A, M, 0x04U);
    }
    bytes = (unsigned long)A->Count * 512UL;
    linear = (unsigned long)A->Seg * 16UL + A->Off;
    if (!A->Packet && A->Kind != RDCUMS_BI_VERIFY &&
        (linear & 0xFFFFUL) + bytes > 0x10000UL) {
        return BiReject(R, A, M, 0x09U);
    }
    if (A->Kind != RDCUMS_BI_VERIFY && !RdcuMsBiRange(A->Seg, A->Off, bytes)) {
        return BiReject(R, A, M, 0x01U);
    }
    return 0;
}

/* Queries answer in the registers without replacing the saved disk status,
   including rejected queries and the busy/gone paths above. */
unsigned int RdcuMsBiBegin(RDCUMS_BI_REGS *R, const RDCUMS_BI_DRIVE *D,
                          unsigned int Last, int Busy, int Gone,
                          const RDCUMS_BI_MEM *M, RDCUMS_BI_ACTION *A)
{
    unsigned int fn = (R->Ax >> 8) & 0xFFU;
    unsigned int status = BiBegin(R, D, Last, Busy, Gone, M, A);

    if (fn == 0x08U || fn == 0x15U || fn == 0x41U || fn == 0x48U) {
        return Last;
    }
    return status;
}
