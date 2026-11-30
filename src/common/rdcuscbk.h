/*
 * rdcuscbk.h - a block read or write of a SCSI command descriptor block,
 * decoded and checked against the medium and the data buffer (design
 * record 0022, section 9).
 *
 * READ and WRITE (6), (10), (12) and (16), as SBC-3 describes each
 * command: the CDB's fields, a transfer length of 0 in (6) meaning 256
 * blocks and in the others no block. A target that answers SCSI commands itself, as the SD card
 * behind a vendor card reader does, decodes with this and checks before it
 * moves a block. The check never multiplies a block count by a block size:
 * a count of 2^23 or more blocks of 512 bytes does not fit in 32 bits, and
 * a product that wraps passes a short buffer (WINUSB 1.4-pre's sdcard.c,
 * SdScsi, `Len < cnt * 512`; roadmap question 354).
 *
 * No header of any system is included and no type of one is used, so each
 * kit, Open Watcom and the host tests build the same text. Every value is
 * held in an unsigned long and kept to its low 32 bits, so the text gives
 * the same answers where that type is wider.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUSCBK_H
#define RDCUSCBK_H

#ifdef __cplusplus
extern "C" {
#endif

/* What a CDB is. */
#define RDCU_SCBK_OTHER     0U  /* not a block read or write, or cut short */
#define RDCU_SCBK_READ      1U
#define RDCU_SCBK_WRITE     2U

/* The answers of RdcuScbkCheck. */
#define RDCU_SCBK_GO        0U  /* move Count blocks */
#define RDCU_SCBK_NOTHING   1U  /* a count of 0: done, nothing moved, not an error */
#define RDCU_SCBK_REFUSED   2U  /* check condition, the sense in Sense[3] */

/* Sense keys and codes the check answers with (SPC-4's tables of sense
 * keys and of additional sense codes). */
#define RDCU_SCBK_KEY_ILLEGAL       0x05U
#define RDCU_SCBK_KEY_PROTECT       0x07U
#define RDCU_SCBK_ASC_LBA_RANGE     0x21U   /* LOGICAL BLOCK ADDRESS OUT OF RANGE */
#define RDCU_SCBK_ASC_INVALID_CDB   0x24U   /* INVALID FIELD IN CDB */
#define RDCU_SCBK_ASC_PROTECTED     0x27U   /* WRITE PROTECTED */

typedef struct _RDCU_SCBK {
    unsigned int  Kind;     /* RDCU_SCBK_* */
    unsigned int  Group;    /* the CDB's length: 6, 10, 12 or 16; 0 for OTHER */
    unsigned long LbaLow;   /* the first block, its low 32 bits */
    unsigned long LbaHigh;  /* its high 32 bits: only (16) has them */
    unsigned long Count;    /* blocks; READ and WRITE (6) with 0 mean 256 */
} RDCU_SCBK;

/* Decode `cdb` of `cdbLength` bytes. Returns its Kind, and fills `out`
 * (all 0 for OTHER). A CDB shorter than its operation code's group is
 * OTHER. Pure: it reads its arguments alone. Any context; no lock needed,
 * any may be held. */
unsigned int RdcuScbkDecode(const unsigned char *cdb, unsigned int cdbLength,
                            RDCU_SCBK *out);

/* Check a decoded READ or WRITE against a medium whose last block is
 * lastHigh:lastLow, of `blockSize` bytes a block (not 0), write protected
 * when `writeProtected` is not 0, and a data buffer of `dataLength` bytes,
 * `data` its address (only whether it is 0 is read). In this order, as
 * WINUSB 1.4-pre's SdScsi: a count of 0 is NOTHING; a block past the last
 * is REFUSED, ILLEGAL REQUEST 21h/00h; a buffer too short for the count, or
 * none, REFUSED, ILLEGAL REQUEST 24h/00h; a write to a protected medium
 * REFUSED, DATA PROTECT 27h/00h. `sense` gets the key, the code and its
 * qualifier when REFUSED, and is left as it was otherwise. An OTHER, or a
 * block size of 0, is REFUSED with ILLEGAL REQUEST 24h/00h. Pure. Any
 * context; no lock needed, any may be held. */
unsigned int RdcuScbkCheck(const RDCU_SCBK *c, unsigned long lastLow,
                           unsigned long lastHigh, unsigned long blockSize,
                           int writeProtected, const void *data,
                           unsigned long dataLength, unsigned char sense[3]);

#ifdef __cplusplus
}
#endif

#endif
