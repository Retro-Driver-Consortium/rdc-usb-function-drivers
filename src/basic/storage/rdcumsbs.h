/*
 * rdcumsbs.h - RDCUMSBV.VXD's serving of one INT 13h call to a drive it
 * serves (design record 0049, question 1129, section 13; plan step F), as
 * a pure part: the host gives the work pass and binding check, the
 * transfer and the V86 memory as calls, and rdcumsbi.c answers the
 * registers. Host-tested by tests/host/rdcumsbs.c.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUMSBS_H
#define RDCUMSBS_H

#include "rdcumsbi.h"

#define RDCUMS_BS_DRIVES        8U

/* Prepare's answers */
#define RDCUMS_BS_READY         0U
#define RDCUMS_BS_BUSY          1U      /* a presentation still runs: nothing may be sent */
#define RDCUMS_BS_GONE          2U      /* the bound unit left, was replaced, or a transfer was kept */

/* Io's answers */
#define RDCUMS_BS_IO_OK         0U
#define RDCUMS_BS_IO_ERROR      1U      /* the device failed the request: 10h or CCh */
#define RDCUMS_BS_IO_GONE       2U      /* the unit gone or a transfer kept: 80h, for good */

typedef struct _RDCUMS_BS_OPS {
    void *Context;
    /* Before every call that is not nested: one pass of the host's work,
       then the drive's binding checked. Answers READY, BUSY or GONE. */
    unsigned int (*Prepare)(void *Context, unsigned int Drive);
    /* Count blocks of the drive between the device and Bounce: READ,
       WRITE or VERIFY (rdcumsbi.h's kinds); *Done the blocks moved. */
    unsigned int (*Io)(void *Context, unsigned int Drive, unsigned int Kind,
                       unsigned long LbaLow, unsigned long LbaHigh,
                       unsigned int Count, unsigned int *Done);
    unsigned char *Bounce;
    unsigned long BounceBytes;
    RDCUMS_BI_MEM Mem;                  /* the calling VM's V86 space */
} RDCUMS_BS_OPS;

/* Each served drive's state, kept by the host for the session. */
typedef struct _RDCUMS_BS_STATE {
    unsigned int Last[RDCUMS_BS_DRIVES];    /* the last status (01h) */
    int          Gone[RDCUMS_BS_DRIVES];    /* 80h from then on */
} RDCUMS_BS_STATE;

void RdcuMsBsInit(RDCUMS_BS_STATE *S);

/* One call to served drive Drive (below RDCUMS_BS_DRIVES), its registers
   in R, rewritten. Nested: another served call runs (the host's own
   test-and-set, made with interrupts masked): answered AAh at once, with
   no Prepare and no memory touched. Returns the status byte the host
   writes to 40:74h; the drive's last status is kept here. */
unsigned int RdcuMsBsServe(RDCUMS_BS_STATE *S, const RDCUMS_BS_OPS *O, unsigned int Drive,
                           const RDCUMS_BI_DRIVE *Bi, int Nested, RDCUMS_BI_REGS *R);

#endif
