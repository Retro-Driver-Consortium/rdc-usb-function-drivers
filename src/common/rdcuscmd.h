/*
 * rdcuscmd.h - the SCSI command helpers the storage cores share (design
 * record 0025; roadmap task 2.2): the command blocks an initiator sends,
 * built, and the answers it reads, decoded.
 *
 * The builders write a command descriptor block (CDB) into the caller's
 * buffer and return its length, 6, 10, 12 or 16. Only those bytes are
 * written, the bytes the caller does not set all 0 (the control byte
 * included). A value the command's field cannot carry is refused: the
 * builder returns 0 and leaves the buffer as it was, so a command never
 * carries less than it was asked to (record 0025, section 2.2).
 *
 * The decoders read the answer's bytes, `received` of them, and never a
 * byte past it, nor past the length the answer gives itself. Each is pure:
 * it reads its arguments alone.
 *
 * The layouts are SPC-4's and SBC-3's (T10/1731-D and T10/1799-D), each
 * command's section named at its builder. No header of any system is
 * included and no type of one is used, so each kit, Open Watcom and the
 * host tests build the same text. Every value is kept to its low 32 bits,
 * so the text gives the same answers where unsigned long is wider. Every
 * call: any context; no lock needed, any may be held.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUSCMD_H
#define RDCUSCMD_H

#ifdef __cplusplus
extern "C" {
#endif

/* The longest command block a builder writes. */
#define RDCU_SCMD_CDB_MAX       16U

/* Operation codes (SPC-4 and SBC-3, each command's section). */
#define RDCU_SCMD_OP_TEST_UNIT_READY   0x00U
#define RDCU_SCMD_OP_REQUEST_SENSE     0x03U
#define RDCU_SCMD_OP_INQUIRY           0x12U
#define RDCU_SCMD_OP_MODE_SENSE6       0x1AU
#define RDCU_SCMD_OP_START_STOP        0x1BU
#define RDCU_SCMD_OP_PREVENT_ALLOW     0x1EU
#define RDCU_SCMD_OP_READ_CAPACITY10   0x25U
#define RDCU_SCMD_OP_READ10            0x28U
#define RDCU_SCMD_OP_WRITE10           0x2AU
#define RDCU_SCMD_OP_SYNC_CACHE10      0x35U
#define RDCU_SCMD_OP_MODE_SENSE10      0x5AU
#define RDCU_SCMD_OP_READ16            0x88U
#define RDCU_SCMD_OP_WRITE16           0x8AU
#define RDCU_SCMD_OP_SERVICE_IN16      0x9EU   /* READ CAPACITY(16) is its action 10h */
#define RDCU_SCMD_OP_READ12            0xA8U
#define RDCU_SCMD_OP_WRITE12           0xAAU

/* The direction of RdcuScmdReadWrite. */
#define RDCU_SCMD_READ          0U
#define RDCU_SCMD_WRITE         1U

/* ------------------------------------------------------------------ */
/* Builders: each returns the block's length, or 0 when refused.       */
/* ------------------------------------------------------------------ */

/* TEST UNIT READY (SPC-4). 6. */
unsigned int RdcuScmdTestUnitReady(unsigned char *cdb);

/* REQUEST SENSE (SPC-4): `length` 0 to 255 bytes, `descriptor` not 0
 * asking descriptor format (DESC, byte 1 bit 0). 6; 0 past 255. */
unsigned int RdcuScmdRequestSense(unsigned char *cdb, unsigned long length,
                                  int descriptor);

/* INQUIRY (SPC-4): the standard data when `evpd` is 0 (and `page` must
 * then be 0), else the vital product data page `page`; the allocation
 * length is 16 bits (bytes 3 and 4). 6; 0 for a page past FFh, a page
 * without EVPD, or a length past FFFFh. */
unsigned int RdcuScmdInquiry(unsigned char *cdb, int evpd, unsigned int page,
                             unsigned long length);

/* MODE SENSE(6) and MODE SENSE(10) (SPC-4): `dbd` not 0 asking no block
 * descriptors, `control` the page control (0 current, 1 changeable,
 * 2 default, 3 saved), `page` 0 to 3Fh (3Fh every page), `subpage` 0 to
 * FFh. The allocation length is 8 bits in (6), 16 in (10). 6 or 10; 0 for
 * a field past its width. */
unsigned int RdcuScmdModeSense6(unsigned char *cdb, int dbd, unsigned int control,
                                unsigned int page, unsigned int subpage,
                                unsigned long length);
unsigned int RdcuScmdModeSense10(unsigned char *cdb, int dbd, unsigned int control,
                                 unsigned int page, unsigned int subpage,
                                 unsigned long length);

/* START STOP UNIT (SBC-3, 5.25): IMMED, LOEJ and START as given, the
 * power condition 0. 6. */
unsigned int RdcuScmdStartStop(unsigned char *cdb, int immediate, int loadEject,
                               int start);

/* PREVENT ALLOW MEDIUM REMOVAL (SBC-3): `prevent` 0 allows removal,
 * 1 prevents it; the field's two other values, which no core here sends,
 * are refused. 6; 0 past 1. */
unsigned int RdcuScmdPreventAllow(unsigned char *cdb, unsigned int prevent);

/* READ CAPACITY(10) (SBC-3, 5.15). 10. */
unsigned int RdcuScmdReadCapacity10(unsigned char *cdb);

/* READ CAPACITY(16) (SBC-3, 5.16): SERVICE ACTION IN(16), action 10h,
 * the allocation length 32 bits. 16. */
unsigned int RdcuScmdReadCapacity16(unsigned char *cdb, unsigned long length);

/* READ or WRITE (10), (12) or (16) (SBC-3; 5.13 and 5.36 for (16)) of
 * `count` blocks from block lbaHigh:lbaLow, `size` 10, 12 or 16, `dir`
 * RDCU_SCMD_READ or RDCU_SCMD_WRITE, the flags byte 0. 0 for a size not of
 * the three, an address past 32 bits in (10) or (12), or a count past
 * FFFFh in (10). The size is the caller's choice: no helper picks one. A
 * count of 0 is built as given; what it means is the command's. */
unsigned int RdcuScmdReadWrite(unsigned char *cdb, unsigned int dir, unsigned int size,
                               unsigned long lbaHigh, unsigned long lbaLow,
                               unsigned long count);

/* SYNCHRONIZE CACHE(10) (SBC-3): `count` blocks from `lba`, a count of 0
 * every block from it, IMMED as given. 10; 0 for a count past FFFFh. */
unsigned int RdcuScmdSyncCache10(unsigned char *cdb, int immediate, unsigned long lba,
                                 unsigned long count);

/* ------------------------------------------------------------------ */
/* Decoders                                                             */
/* ------------------------------------------------------------------ */

/* What RdcuScmdSense found: the format of the sense data (SPC-4, 4.5). */
#define RDCU_SCMD_SENSE_NONE        0U  /* no data, or too little for a sense key */
#define RDCU_SCMD_SENSE_FIXED       1U  /* response code 70h or 71h */
#define RDCU_SCMD_SENSE_DESCRIPTOR  2U  /* 72h or 73h */
#define RDCU_SCMD_SENSE_OTHER       3U  /* none of the four: read as fixed, and said so */

/* Which fields the device gave (record 0025, section 2.3). */
#define RDCU_SCMD_GIVEN_KEY     0x01U
#define RDCU_SCMD_GIVEN_ASC     0x02U
#define RDCU_SCMD_GIVEN_ASCQ    0x04U

typedef struct _RDCU_SCMD_SENSE {
    unsigned int Format;    /* RDCU_SCMD_SENSE_* */
    unsigned int Deferred;  /* 1 for 71h and 73h: an earlier command's error */
    unsigned int Given;     /* RDCU_SCMD_GIVEN_* */
    unsigned int Key;       /* the sense key, 0 to Fh; 0 when not given */
    unsigned int Asc;       /* the additional sense code; 0 when not given */
    unsigned int Ascq;      /* its qualifier; 0 when not given */
} RDCU_SCMD_SENSE;

/* Decode the sense data `s` of `received` bytes into `out` and return its
 * Format. Fixed format (and OTHER): the key in byte 2, the code in 12 and
 * the qualifier in 13, each given only where received and, once byte 7 is
 * received, within the 8 + additional sense length bytes it says. Descriptor
 * format: the key, the code and the qualifier in bytes 1, 2 and 3, each
 * given where received. NONE, with everything 0, for no data or a fixed
 * (or OTHER) answer of fewer than 3 bytes or a descriptor one of fewer
 * than 2. */
unsigned int RdcuScmdSense(const unsigned char *s, unsigned long received,
                           RDCU_SCMD_SENSE *out);

typedef struct _RDCU_SCMD_INQUIRY {
    unsigned int  Qualifier;    /* peripheral qualifier, byte 0 bits 7-5 */
    unsigned int  Type;         /* peripheral device type, byte 0 bits 4-0 */
    unsigned int  Removable;    /* RMB, byte 1 bit 7 */
    unsigned int  Version;      /* byte 2 */
    unsigned int  Format;       /* response data format, byte 3 bits 3-0 */
    unsigned long Length;       /* the bytes the device holds: 5 + additional length */
} RDCU_SCMD_INQUIRY;

/* Decode the standard INQUIRY data (SPC-4) of `received` bytes. 1 and
 * `out` filled when the first 5 bytes (to the additional length) were
 * received; 0, `out` all 0, otherwise. */
unsigned int RdcuScmdInquiryData(const unsigned char *d, unsigned long received,
                                 RDCU_SCMD_INQUIRY *out);

/* What the capacity decoders answer. */
#define RDCU_SCMD_CAP_OK        0U
#define RDCU_SCMD_CAP_SHORT     1U  /* fewer bytes than the answer's fields */
#define RDCU_SCMD_CAP_NEED16    2U  /* (10) only: the last block FFFFFFFFh, ask (16) */

/* READ CAPACITY(10)'s 8 bytes (SBC-3, 5.15): the last block's address and
 * the block length, both as given. NEED16, with both still given, when
 * the address is FFFFFFFFh; SHORT, both 0, for fewer than 8 bytes. */
unsigned int RdcuScmdCapacity10(const unsigned char *d, unsigned long received,
                                unsigned long *lastLba, unsigned long *blockLength);

/* READ CAPACITY(16)'s first 12 bytes (SBC-3, 5.16): the last block's
 * address in two halves and the block length. SHORT, all 0, for fewer than
 * 12 bytes. */
unsigned int RdcuScmdCapacity16(const unsigned char *d, unsigned long received,
                                unsigned long *lastHigh, unsigned long *lastLow,
                                unsigned long *blockLength);

/* No mode page found. */
#define RDCU_SCMD_NO_PAGE       0xFFFFFFFFUL

typedef struct _RDCU_SCMD_MODE {
    unsigned int  Medium;       /* medium type */
    unsigned int  Specific;     /* device-specific parameter */
    unsigned int  WriteProtect; /* its bit 7 (SBC-3, 6.4.1) */
    unsigned long BlockDescLength;
    unsigned long Pages;        /* where the first page begins */
    unsigned long End;          /* where the data ends: the received bytes or the
                                   mode data length, whichever is less */
} RDCU_SCMD_MODE;

/* Decode the mode parameter header (SPC-4) of MODE SENSE(6) when `ten` is
 * 0 (4 bytes) or MODE SENSE(10) (8 bytes) of `received` bytes. 1 and `out`
 * filled when the header was received; 0, `out` all 0, otherwise. Pages
 * is past the header and the block descriptors, End where it is less. */
unsigned int RdcuScmdModeHeader(const unsigned char *d, unsigned long received,
                                int ten, RDCU_SCMD_MODE *out);

/* The offset in `d` of the mode page `page` (0 to 3Eh) with `subpage`
 * (0 for a page in the page_0 format), walked from m->Pages; only a page
 * whose every byte lies before m->End is found. RDCU_SCMD_NO_PAGE when
 * none is, or when a page's header reaches past End. */
unsigned long RdcuScmdModePage(const unsigned char *d, const RDCU_SCMD_MODE *m,
                               unsigned int page, unsigned int subpage);

#ifdef __cplusplus
}
#endif

#endif
