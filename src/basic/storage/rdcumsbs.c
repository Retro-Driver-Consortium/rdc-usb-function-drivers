/*
 * rdcumsbs.c - one served INT 13h call (rdcumsbs.h; design record 0049,
 * question 1129). No host calls but through the RDCUMS_BS_OPS given.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include "rdcumsbs.h"

void RdcuMsBsInit(RDCUMS_BS_STATE *S)
{
    unsigned int i;

    for (i = 0; i < RDCUMS_BS_DRIVES; i++) {
        S->Last[i] = 0;
        S->Gone[i] = 0;
    }
}

/* 80h in AH with the carry set: the drive is gone. */
static unsigned int BsGone(RDCUMS_BI_REGS *R)
{
    R->Ax = (unsigned short)((R->Ax & 0x00FFU) | 0x8000U);
    R->Flags = (unsigned short)(R->Flags | 1U);
    return 0x80U;
}

unsigned int RdcuMsBsServe(RDCUMS_BS_STATE *S, const RDCUMS_BS_OPS *O, unsigned int Drive,
                           const RDCUMS_BI_DRIVE *Bi, int Nested, RDCUMS_BI_REGS *R)
{
    RDCUMS_BI_ACTION a;
    unsigned int status, prep, io, done = 0, result;
    int busy = Nested != 0;

    if (Drive >= RDCUMS_BS_DRIVES) {
        return 0x01U;
    }
    if (!busy) {
        prep = O->Prepare(O->Context, Drive);
        if (prep == RDCUMS_BS_GONE) {
            S->Gone[Drive] = 1;
        } else if (prep == RDCUMS_BS_BUSY) {
            busy = 1;
        }
    }
    status = RdcuMsBiBegin(R, Bi, S->Last[Drive], busy, S->Gone[Drive], &O->Mem, &a);
    if (busy) {
        /* AAh in AH for every function, the queries too (whose answer
           would otherwise keep the last status): written and kept */
        S->Last[Drive] = 0xAAU;
        return 0xAAU;
    }
    if (a.Kind != RDCUMS_BI_NONE) {
        result = RDCUMS_BI_OK;
        if ((unsigned long)a.Count * 512UL > O->BounceBytes) {
            result = a.Kind == RDCUMS_BI_WRITE ? RDCUMS_BI_WRITE_FAILED : RDCUMS_BI_READ_FAILED;
        } else if (a.Kind == RDCUMS_BI_WRITE &&
                   !O->Mem.Read(O->Mem.Context, a.Seg, a.Off, O->Bounce, a.Count * 512U)) {
            result = RDCUMS_BI_WRITE_FAILED;
        }
        if (result == RDCUMS_BI_OK) {
            io = O->Io(O->Context, Drive, a.Kind, a.LbaLow, a.LbaHigh, a.Count, &done);
            if (done > a.Count) {
                done = a.Count;
            }
            if (io == RDCUMS_BS_IO_GONE) {
                S->Gone[Drive] = 1;
                (void)RdcuMsBiEnd(R, &a, &O->Mem, done, RDCUMS_BI_READ_FAILED);
                status = BsGone(R);
                S->Last[Drive] = status;
                return status;
            }
            /* a request that answered success with fewer blocks moved failed */
            if (io != RDCUMS_BS_IO_OK || done < a.Count) {
                result = a.Kind == RDCUMS_BI_WRITE ? RDCUMS_BI_WRITE_FAILED : RDCUMS_BI_READ_FAILED;
            }
            if (a.Kind == RDCUMS_BI_READ && done != 0 &&
                !O->Mem.Write(O->Mem.Context, a.Seg, a.Off, O->Bounce, done * 512U)) {
                result = RDCUMS_BI_READ_FAILED;
                done = 0;
            }
        }
        status = RdcuMsBiEnd(R, &a, &O->Mem, done, result);
    }
    S->Last[Drive] = status & 0xFFU;
    return status & 0xFFU;
}
