/*
 * sdcard.h - SD memory card protocol on top of a card reader host
 * (SDHCI, Realtek PCIe, Realtek USB).  The card shows up as a removable
 * disk through usbblk.h.
 */

/*
 * rdcusdcd.h (WINUSB 1.4-pre's sdcard.h): the SD card's host operations
 * and calls, and the Realtek USB card reader's class table (design record
 * 0022, sections 6 and 14; roadmap task 13.1). Every line of the source is
 * placed by scripts/arrival-rtsx/rtsx-ranges.json; the card shows up as a
 * target unit of the storage unit core (rdcumsun.h) in place of usbblk.h's
 * block target, and the declarations of the card readers on PCI are left
 * out (not USB). The context of each call is the reader's work context: its
 * instance's work entries, one at a time.
 */

#ifndef RDCUSDCD_H
#define RDCUSDCD_H

#include "rdcumsun.h"

/* response types */
#define SD_RSP_NONE     0
#define SD_RSP_R1       1       /* also R5, R6, R7 */
#define SD_RSP_R1B      2
#define SD_RSP_R2       3       /* 136 bit: CID, CSD */
#define SD_RSP_R3       4       /* OCR, no CRC */

/* results */
#define SD_OK           0
#define SD_ETIMEOUT     -1
#define SD_ECRC         -2
#define SD_EIO          -3
#define SD_ENOMEDIUM    -4
#define SD_ENODEV       -5      /* reader gone */

typedef struct _SD_REQ {
    UCHAR   Cmd;
    UCHAR   Rsp;                /* SD_RSP_* */
    UCHAR   Write;              /* data direction */
    UCHAR   Stop;               /* multi-block: send CMD12 after the data */
    ULONG   Arg;
    ULONG   Resp[4];            /* R2: Resp[0] = bits 127..96 (CID/CSD MSB first) */
    UCHAR  *Data;               /* system virtual address, NULL = no data */
    ULONG   BlkSize;
    ULONG   Blocks;
} SD_REQ;

#define SD_WIDTH_1      1
#define SD_WIDTH_4      4

typedef struct _SD_HOST_OPS {
    /* card present / write protect switch */
    int  (*Status)(void *Ctx, BOOLEAN *Present, BOOLEAN *WriteProtect);
    /* power off/on, clock in Hz (0 = off), bus width, high speed timing */
    int  (*SetIos)(void *Ctx, BOOLEAN Power, ULONG ClockHz, int Width, BOOLEAN HighSpeed);
    int  (*Request)(void *Ctx, SD_REQ *Req);
} SD_HOST_OPS;

typedef struct _SD_CARD SD_CARD;

/* worker context; Host is the reader instance's, for the card's waits and
   its target unit (design record 0022, section 14) */
SD_CARD *SdAttach(RDCUCL_HOST *Host, const char *Name, ULONG Identity, ULONG MaxBlocks, ULONG MaxClock,
                  const SD_HOST_OPS *Ops, void *Ctx);
void     SdDetach(SD_CARD *Card);
void     SdBeginReset(SD_CARD *Card);
int      SdRestoreReset(SD_CARD *Card);
void     SdEndReset(SD_CARD *Card, int Result);
/* poll the card detect switch (worker), returns TRUE when a card is present */
BOOLEAN  SdPoll(SD_CARD *Card);
/* the host saw an insert/remove interrupt */
void     SdCardChanged(SD_CARD *Card);
/* the reader's work entry's part (worker): the switch polled, then the
   target unit's queue and media work; RDCUCL_WORK_PASS_DONE with the next
   poll's time at the latest */
ULONG    SdWork(SD_CARD *Card, ULONG *NotBefore);

/* Realtek USB card readers (rdcurtsx.c): their class table, an instance a
   reader's vendor-specific interface */
extern const RDCUCL_CLASS RdcuRtsxClass;

#endif
