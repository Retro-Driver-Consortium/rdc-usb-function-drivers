/*
 * rdcumsip.h - the pure part of the storage upper side to the I/O
 * Supervisor (design record 0034, section 2.5; record 0027, sections 2.2
 * and 3): a unit's DCB fields, an IOR's reads and writes cut into the unit
 * core's requests, an answer put in the I/O Supervisor's words, and the
 * test of a disk the BIOS presents (section 2.8).
 *
 * No header of any system: the values below are the Windows 95 DDK's
 * (INC32\IOR.H, BLOCK\INC\DCB.H), which are those of WINUSB 1.4-pre's
 * src/pdr/winpdr.c, written as numbers. No lock, no allocation, no call
 * into a core.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUMSIP_H
#define RDCUMSIP_H

#include "rdcumsun.h"

#ifdef __cplusplus
extern "C" {
#endif

/* IOR functions (IOR.H). */
#define RDCUMS_IP_READ              0x00U
#define RDCUMS_IP_WRITE             0x01U
#define RDCUMS_IP_VERIFY            0x02U
#define RDCUMS_IP_MEDIA_CHECK       0x05U
#define RDCUMS_IP_MEDIA_CHECK_RESET 0x06U
#define RDCUMS_IP_LOAD_MEDIA        0x07U
#define RDCUMS_IP_EJECT_MEDIA       0x08U
#define RDCUMS_IP_LOCK_MEDIA        0x09U
#define RDCUMS_IP_UNLOCK_MEDIA      0x0AU
#define RDCUMS_IP_REQUEST_SENSE     0x0BU
#define RDCUMS_IP_COMPUTE_GEOM      0x0CU
#define RDCUMS_IP_RESTART_QUEUE     0x23U
#define RDCUMS_IP_FLUSH             0x27U
#define RDCUMS_IP_FLUSH_DISCARD     0x28U

/* IOR flags (IOR.H). */
#define RDCUMS_IP_F_SCATTER         0x00000002UL    /* IORF_SCATTER_GATHER */
#define RDCUMS_IP_F_CHAR            0x00000200UL    /* IORF_CHAR_COMMAND: counts in bytes */
#define RDCUMS_IP_F_SRB_VALID       0x00008000UL    /* IORF_SRB_VALID */

/* IOR statuses (IOR.H). */
#define RDCUMS_IP_S_SUCCESS         0x00U
#define RDCUMS_IP_S_RETRIED         0x01U  /* IORS_SUCCESS_WITH_RETRY, the 98 DDK's IOR.H 642 */
#define RDCUMS_IP_S_MEDIA_ERROR     0x14U
#define RDCUMS_IP_S_INVALID_COMMAND 0x16U
#define RDCUMS_IP_S_NO_DEVICE       0x17U
#define RDCUMS_IP_S_NO_MEDIA        0x18U
#define RDCUMS_IP_S_UNCERTAIN_MEDIA 0x19U
#define RDCUMS_IP_S_MEMORY_ERROR    0x1DU
#define RDCUMS_IP_S_TIME_OUT        0x1EU   /* IORS_TIME_OUT, the 98 DDK's IOR.H 678 */
#define RDCUMS_IP_S_WRITE_PROTECT   0x1FU

/* DCB values (DCB.H). */
#define RDCUMS_IP_TYPE_DISK         0x00U   /* DCB_type_disk */
#define RDCUMS_IP_TYPE_CDROM        0x05U   /* DCB_type_cdrom */
#define RDCUMS_IP_BUS_ESDI          0x00U
#define RDCUMS_IP_BUS_SCSI          0x01U
#define RDCUMS_IP_DEV_INT13         0x00000001UL    /* DCB_DEV_INT13_DRIVE */
#define RDCUMS_IP_DEV_WRITEABLE     0x00000002UL
#define RDCUMS_IP_DEV_REMOVABLE     0x00000004UL
#define RDCUMS_IP_DEV_RMM           0x00002000UL    /* real mode mapper DCB */
#define RDCUMS_IP_DEV_LOGICAL       0x00004000UL
#define RDCUMS_IP_DEV_PHYSICAL      0x00008000UL
#define RDCUMS_IP_DEV_SYNC_MED_CHG  0x00010000UL    /* DCB_DEV_SYNC_MED_CHG_SUPPORT */
#define RDCUMS_IP_DEV_RMM_INT13     0x02000000UL    /* DCB_DEV_RMM_INT13, bit 25 */
#define RDCUMS_IP_DMD_PHYSICAL      0x00000008UL
#define RDCUMS_IP_DMD_NOT_512       0x00000100UL
#define RDCUMS_IP_DMD_PROT_MODE     0x00100000UL

/* The kinds of unit the side serves (record 0027, section 2.2). */
#define RDCUMS_IP_NONE              0U
#define RDCUMS_IP_DISK              1U      /* direct access, optical memory, simplified direct access */
#define RDCUMS_IP_CD                2U      /* CD or DVD */

/* The largest transfer and the scatter elements a DCB says (winpdr.c). */
#define RDCUMS_IP_MAX_XFER          0x10000UL
#define RDCUMS_IP_MAX_SG            16U
#define RDCUMS_IP_LARGE_SG          255U

/* A DCB's fields as the side writes them. */
typedef struct _RDCUMS_IP_DCB {
    unsigned char   DeviceType;
    unsigned char   BusType;
    unsigned char   Unit;               /* DCB_unit_on_ctl and DCB_scsi_target_id */
    unsigned char   MaxSg;
    unsigned char   InquiryFlags[2];    /* the type, the removable bit */
    unsigned char   Pad[2];
    unsigned long   DeviceFlags;
    unsigned long   DmdFlags;
    unsigned long   SectorsLow;         /* blocks of BlockSize */
    unsigned long   SectorsHigh;
    unsigned long   BlockSize;
    unsigned long   Heads;
    unsigned long   SectorsPerTrack;
    unsigned long   Cylinders;
    unsigned long   MaxXfer;
    char            Vendor[8];
    char            Product[16];
    char            Revision[4];
    char            PortName[8];
} RDCUMS_IP_DCB;

/* The kind of a unit by its peripheral device type. */
unsigned int RdcuMsIpKindOf(unsigned int type);

/* A kind's block size: 512 for a disk, 2048 for a CD, 0 for none. */
unsigned long RdcuMsIpBlockOf(unsigned int kind);

/* The medium's size in blocks of its kind (question 674): 0 with no medium
 * ready, or with a block size that is not the kind's. */
void RdcuMsIpSize(const RDCUMS_UNIT_INFO *u, unsigned int kind,
                  unsigned long *low, unsigned long *high);

/* 1 when the unit's medium is ready and of its kind's block size. */
int RdcuMsIpServed(const RDCUMS_UNIT_INFO *u, unsigned int kind);
void RdcuMsIpSizeBlock(const RDCUMS_UNIT_INFO *u, unsigned long block,
                       unsigned long *low, unsigned long *high);

/* The DCB fields of a unit of a kind (not NONE). */
void RdcuMsIpDcb(const RDCUMS_UNIT_INFO *u, unsigned int kind, RDCUMS_IP_DCB *d);
void RdcuMsIpDcbSized(const RDCUMS_UNIT_INFO *u, unsigned int kind, unsigned long block,
                       unsigned long max, unsigned int sg, RDCUMS_IP_DCB *d);

/* A pair of an IOR's list: on x86, where the side runs, the I/O
   Supervisor's 8 bytes. */
typedef struct _RDCUMS_IP_SG {
    unsigned long   Count;
    void           *Address;
} RDCUMS_IP_SG;

/* An IOR as the side reads it. Buffer is the IOR's buffer, or with
 * RDCUMS_IP_F_SCATTER its list of (count, linear address) pairs, a zero
 * count ending it. */
typedef struct _RDCUMS_IP_IOR {
    unsigned int    Func;
    unsigned long   Flags;
    unsigned long   StartLow;
    unsigned long   StartHigh;
    unsigned long   Count;
    void           *Buffer;
} RDCUMS_IP_IOR;

/* Where a read or write has got to. */
typedef struct _RDCUMS_IP_CUR {
    unsigned long   Total;              /* bytes the IOR asks for */
    unsigned long   Done;               /* bytes moved */
    unsigned long   Entry;              /* the list's pair */
    unsigned long   EntryDone;          /* bytes of it moved */
} RDCUMS_IP_CUR;

/* One request of a read or write. */
typedef struct _RDCUMS_IP_PIECE {
    unsigned char   Cdb[16];
    unsigned char   CdbLength;
    unsigned char   Direction;          /* RDCUMS_DIR_IN or _OUT */
    unsigned char   Pad[2];
    void           *Data;               /* flat buffer or direct scatter piece */
    unsigned long   Bytes;
} RDCUMS_IP_PIECE;

/* What RdcuMsIpBegin and RdcuMsIpNext answer. */
#define RDCUMS_IP_GO        0U      /* a piece is made */
#define RDCUMS_IP_END       1U      /* every byte moved */
#define RDCUMS_IP_SHORT     2U      /* the list ends before the IOR's count */
#define RDCUMS_IP_BAD       3U      /* an invalid or overflowing byte count */

/* The cursor of an IOR_READ or IOR_WRITE: GO or BAD. Counts are blocks of
 * BlockSize, or bytes with RDCUMS_IP_F_CHAR; a list's counts likewise. */
unsigned int RdcuMsIpBegin(const RDCUMS_IP_IOR *r, unsigned long blockSize,
                           RDCUMS_IP_CUR *c);

/* The next piece, limited to maxXfer rounded down to a whole block
 * (at least one block). A scatter piece spans up to 8 KiB across pairs,
 * or up to the bytes left in the first run if that run is larger.
 * GO, END, SHORT or BAD. READ or WRITE (10), or (16) when an address past 32
 * bits or more than FFFFh blocks would be in it. */
unsigned int RdcuMsIpNext(const RDCUMS_IP_IOR *r, unsigned long blockSize,
                          unsigned long maxXfer, const RDCUMS_IP_CUR *c,
                          RDCUMS_IP_PIECE *p);

/* The resident service uses one mapped buffer per piece. Every
 * scatter piece stays within one pair and supplies its direct address. */
unsigned int RdcuMsIpNextDirect(const RDCUMS_IP_IOR *r, unsigned long blockSize,
                                unsigned long maxXfer, const RDCUMS_IP_CUR *c,
                                RDCUMS_IP_PIECE *p);

/* The cursor past a piece of `bytes`. */
/* The large IOS path joins a validated, bounded logical list. */
unsigned int RdcuMsIpBeginLarge(const RDCUMS_IP_IOR *r, unsigned long block, RDCUMS_IP_CUR *c);
unsigned int RdcuMsIpNextLarge(const RDCUMS_IP_IOR *r, unsigned long block, unsigned long max,
                               const RDCUMS_IP_CUR *c, RDCUMS_IP_PIECE *p);
unsigned long RdcuMsIpLargeTimeout(unsigned long bytes);

/* Advance past a piece. Return zero and leave the cursor on failure. */
int RdcuMsIpAdvance(const RDCUMS_IP_IOR *r, unsigned long blockSize,
                     RDCUMS_IP_CUR *c, unsigned long bytes);

/* Gather or scatter bytes of a planned scatter-list piece. The cursor
 * stays at the start of that piece. Return zero on failure. */
int RdcuMsIpCopyPiece(const RDCUMS_IP_IOR *r, unsigned long blockSize,
                       const RDCUMS_IP_CUR *c, void *buffer, unsigned long bytes,
                       int toBuffer);

/* An IOR's status from a request's answer: Status (with the sense valid
 * bit), the sense and its length. */
unsigned int RdcuMsIpStatus(unsigned int status, const unsigned char *sense,
                            unsigned int senseLength);

/* The fixed sense of a medium changed (UNIT ATTENTION, 28h), 18 bytes. */
void RdcuMsIpChangedSense(unsigned char *sense);

/* 1 when a DCB of these fields is a real mode mapper's physical DCB of an
 * INT 13h drive whose size in bytes is the unit's medium's, or short of it
 * by less than two cylinders of the DCB's heads and sectors per track (255
 * and 63 where it gives none in range), or 1024 such cylinders and no more
 * than the unit's (section 2.8, question 804); a block size of 0 is taken
 * as 512. */
int RdcuMsIpBiosMatch(unsigned long deviceFlags, unsigned int int13,
                      unsigned long sectorsLow, unsigned long sectorsHigh,
                      unsigned long blockSize, unsigned long heads, unsigned long spt,
                      const RDCUMS_UNIT_INFO *u);

/* Copies between a list of (count, address) pairs and a buffer of `len`
 * bytes, toBuffer 1 for data out (an SRB's data in a list; winpdr.c's
 * sg_copy): the counts in blocks, in 512-byte sectors or in bytes, the
 * first whose sum is `len`, else bytes; at most 64 pairs; no more than the
 * first `limit` bytes of the buffer copied (what a read brought). */
void RdcuMsIpListCopy(const RDCUMS_IP_SG *list, unsigned long blockSize,
                      unsigned char *buffer, unsigned long len, unsigned long limit,
                      int toBuffer);

#ifdef __cplusplus
}
#endif

#endif
