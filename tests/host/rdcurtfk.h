/*
 * rdcurtfk.h - the fake Realtek USB card reader of the card reader suite
 * (design record 0022, sections 7 and 14; roadmap task 13.1): a model of
 * an RTS5129 reader with an SD card in its slot, reached through a small
 * implementation of the class-driver contract (src/include: the lower edge
 * and the services) made for this suite alone, with no thread and no
 * controller.
 *
 * The reader: a register space, its "RTCR" command packets on the bulk OUT
 * pipe (write, read and check of a register), the answers of the read and
 * check commands on the bulk IN pipe, the vendor request of endpoint 0
 * that writes a register, the card detect and write protect bits of
 * CARD_EXIST, the ping-pong buffer, and the ring buffer's data stage of an
 * SD read or write. The card: an SD memory card of a size the test chooses
 * (SDHC with C_SIZE, or SDSC), its identification and set-up commands, the
 * status of CMD13, CMD6's switch status, and blocks read and written, the
 * blocks never written holding a pattern of their address, so that a card
 * of 8 GB needs no memory of its own.
 *
 * Every transfer completes before its submit returns, its completion run
 * there (the contract has it run later, in deferred context: rdcuclle.h;
 * this fake needs no other order, the sync helper rdcuclsx.h reading Done
 * under the lock either way). Time is virtual: RdcuClClockMs answers
 * FakeRt.Now, RdcuClSleep and an event wait that is not signalled move it
 * on. The instance's lock is a count, checked never to be held twice.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCURTFK_H
#define RDCURTFK_H

#include "rdcuclen.h"

#define FAKE_RT_WRITTEN     1024        /* blocks the card can hold that differ from the pattern */

struct FakeRtState {
    ULONG           Now;            /* virtual milliseconds */
    int             LockHeld;
    ULONG           LockTwice;      /* the lock taken while held: a fault of the core */
    ULONG           Wakes;          /* RdcuClWakeWork */
    int             Verbose;        /* the log lines printed */

    /* The device. */
    USHORT          Product;        /* 0x0129, 0x0139 or 0x0140 */
    UCHAR           Serial;         /* the serial number's first character, 0 none */
    int             Gone;           /* every transfer and request answers RDCUCL_E_GONE */
    int             PipesOpen;      /* pipes open now */
    ULONG           Opens;          /* pipe opens */
    ULONG           OpenFailAt;     /* when not 0, the open that would be this many-th fails RDCUCL_E_IO */
    UCHAR           Regs[0x10000];
    ULONG           Packets;        /* RTCR command packets taken */
    ULONG           Ep0Writes;
    ULONG           StatusReads;    /* packets that read CARD_EXIST */

    /* The card. */
    int             Present;
    int             WriteProtect;
    int             HighCap;        /* SDHC: block addressed */
    ULONG           CSize;          /* CSD 2.0 C_SIZE: (CSize + 1) * 1024 blocks */
    int             Selected;       /* CMD7 */
    int             AppCmd;         /* CMD55 taken */
    ULONG           BusyPolls;      /* ACMD41s answered busy before ready */
    ULONG           Acmd41;
    ULONG           Rca;
    int             Inits;          /* CMD2s answered: card initialisations */
    UCHAR           Ident;          /* a byte of the CID, so that a card can be told from another */

    /* The data command last taken: its address in blocks, its count. */
    ULONG           DataLba;
    ULONG           DataBlocks;
    int             DataWrite;
    int             DataPending;    /* the ring buffer's data stage waits for its bulk transfer */
    ULONG           DataStages;     /* data stages run */
    ULONG           DataStagesMax;  /* when not 0, the data stage past this many fails RDCUCL_E_TIMEOUT */
    ULONG           PullAtStage;    /* when not 0, the card is pulled at this data stage, which fails */
    ULONG           LastMultiBlocks;/* the block count of the last multiple-block command */
    ULONG           MaxMultiBlocks; /* the largest */
    ULONG           ReadCmds;       /* CMD17 and CMD18 */
    ULONG           WriteCmds;      /* CMD24 and CMD25 */
    ULONG           Cmd12s;

    /* The layer below's rules and faults. */
    int             Gated;          /* a device reset's gate: every transfer refused RDCUCL_E_REFUSED */
    ULONG           Submits;        /* transfers submitted */
    ULONG           KeepAt;         /* when not 0, the submit of this count completes RDCUCL_E_KEPT */
    const UCHAR    *KeptBuf;        /* its buffer, which stays the layer below's */
    UCHAR           KeptCopy[64];   /* its first bytes as it was kept */
    ULONG           KeptLen;        /* how many: its length, at most 64 */
    ULONG           KeptFreed;      /* RdcuClMemFree given the kept buffer */
    ULONG           Allocs;         /* RdcuClMemAlloc answered with memory */
    ULONG           Frees;          /* RdcuClMemFree given memory */
    ULONG           FailAllocAt;    /* when not 0, the allocation of this count answers NULL */
    ULONG           AllocTries;
    ULONG           Responses;      /* register answers given on the bulk IN pipe */
    ULONG           ShortAt;        /* when not 0, the answer of this count is given with no byte */
    ULONG           HookAt;         /* when not 0, Hook is run as the submit of this count is entered */
    void          (*Hook)(void);    /* what another context does then (a peer's reset) */

    ULONG           WrittenLba[FAKE_RT_WRITTEN];
    UCHAR           Written[FAKE_RT_WRITTEN][512];
    ULONG           WrittenCount;
};

extern struct FakeRtState FakeRt;

/* The device's handle and its host's, for the class table's entries. */
extern RDCUCL_DEV *FakeRtDev;
extern RDCUCL_HOST *FakeRtHost;

/* A fresh reader of product, an SDHC card of csize present or not. */
void FakeRtReset(USHORT product, ULONG csize, int present);
/* The byte at offset i of block lba on the card, as written or as the
   pattern holds it. */
UCHAR FakeRtByte(ULONG lba, ULONG i);
/* A card put in (a fresh one, ident telling it apart) or taken out. */
void FakeRtInsert(UCHAR ident);
void FakeRtPull(void);

#endif
