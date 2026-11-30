/*
 * rdcumsbi.h - pure INT 13h answers for RDCUMSBV.VXD, record 0049,
 * question 1129 and section 13. No system header or C library.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUMSBI_H
#define RDCUMSBI_H

typedef struct _RDCUMS_BI_REGS {
    unsigned short Ax, Bx, Cx, Dx, Si, Di, Ds, Es, Flags;
} RDCUMS_BI_REGS;

typedef struct _RDCUMS_BI_ANSWER {
    unsigned int Ah, Bx, Cx, Dx;
    int Failed;
} RDCUMS_BI_ANSWER;

typedef struct _RDCUMS_BI_DRIVE {
    unsigned int Cyls, Heads, Spt;
    unsigned long SectorsLow, SectorsHigh;
    RDCUMS_BI_ANSWER Geom, Type, Ext;
    unsigned char Info[66];      /* includes the scan's size word */
    unsigned int InfoAh;
    int InfoFailed;
} RDCUMS_BI_DRIVE;

/* Return 1 for success, 0 for an inaccessible range. The callbacks must
   also check the whole range, below 10FFF0h without wrap, before access.
   Offsets are byte addresses within the segment's linear continuation;
   no A20 masking is applied. No callback is made for busy or gone. */
typedef struct _RDCUMS_BI_MEM {
    void *Context;
    int (*Read)(void *Context, unsigned int Seg, unsigned int Off,
                unsigned char *Bytes, unsigned int Count);
    int (*Write)(void *Context, unsigned int Seg, unsigned int Off,
                 const unsigned char *Bytes, unsigned int Count);
} RDCUMS_BI_MEM;

#define RDCUMS_BI_NONE   0U
#define RDCUMS_BI_READ   1U
#define RDCUMS_BI_WRITE  2U
#define RDCUMS_BI_VERIFY 3U
#define RDCUMS_BI_OK     0U
#define RDCUMS_BI_READ_FAILED  1U
#define RDCUMS_BI_WRITE_FAILED 2U

typedef struct _RDCUMS_BI_ACTION {
    unsigned int Kind, Count, Seg, Off;
    unsigned long LbaLow, LbaHigh;
    /* Private completion state: keep this action until completion, and
       complete exactly once; do not change the packet's address. */
    unsigned int Packet, PacketSeg, PacketOff;
} RDCUMS_BI_ACTION;

/* Caller-serialized, in the hook's context, with no asynchronous callback.
   Range is also usable by the caller before copying transfer data. */
int RdcuMsBiRange(unsigned int Seg, unsigned int Off, unsigned long Bytes);
/* Begin answers immediately when Kind is NONE, otherwise describes the
   transfer for the caller's bounce buffer. Return: the byte for 40:74h
   for an immediate answer (also the drive's new last status). Queries 08h,
   15h, 41h and 48h return Last, preserving the previous status even on error;
   every other immediate answer returns its AH. For a pending action ignore
   the return and leave the last status unchanged. All other
   registers and flag bits are preserved except replayed CX/DX or BX/CX.
   08h's CF is the scan's Failed flag or a nonzero AH; 41h and 15h take CF
   from the scan's Failed flag alone, since their AH is data (the version,
   the type). */
unsigned int RdcuMsBiBegin(RDCUMS_BI_REGS *R, const RDCUMS_BI_DRIVE *D,
                          unsigned int Last, int Busy, int Gone,
                          const RDCUMS_BI_MEM *M, RDCUMS_BI_ACTION *A);
/* Complete a pending action. Done is clamped to Count. A failed write
   answers CCh, a failed read or verify 10h. A failed packet-count write
   answers 01h. Return: byte to write at 40:74h and keep as last status. */
unsigned int RdcuMsBiEnd(RDCUMS_BI_REGS *R, RDCUMS_BI_ACTION *A,
                        const RDCUMS_BI_MEM *M, unsigned int Done,
                        unsigned int Result);
#endif
