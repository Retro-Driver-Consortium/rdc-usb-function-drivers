/*
 * rdcumsfs.h - an SRB put into a storage request and the answer put back
 * (design record 0029, section 4): the one translation of a SCSI request
 * block of Windows that the storage WDM front end, the UAS WDM front end
 * (record 0030), the upper side on Windows 98 and ME for a CD drive's SRBs
 * (record 0027, section 2.2) and the NT upper side (task 5.2) all make.
 *
 * It translates SRB_FUNCTION_EXECUTE_SCSI only. Every other function of an
 * SRB (claim and release, the queue's lock, release and flush, abort, the
 * resets, flush and shutdown) is the front end's or side's own, which
 * answers it before or instead of calling here.
 *
 * The request is the unit core's form (record 0016, section 5; the UAS
 * core's request of record 0012, section 8, is to take it): a CDB of at
 * most 16 bytes, the data's length and direction, the timeout, a sense
 * buffer of the caller's of 18 to 252 bytes; answered with a status in
 * the SRB numbers with a bit for sense valid, the SCSI status, the sense
 * length and the bytes moved. The caller copies the plan into its own
 * request (RDCUMS_REQ, or the UAS core's while it is not yet that form)
 * and gives the answer's fields back here at the completion; nothing here
 * waits, allocates or calls a core, so the completion may be made in
 * whatever context the caller's completion runs.
 *
 * No header of any system is included. The SRB's values are those of
 * srb.h of the Windows 2000 DDK; the SRB's fields the caller reads into
 * RDCUMS_FS_SRB and writes back from RDCUMS_FS_ANSWER, and it copies
 * SenseCopy bytes of its sense buffer into the SRB's.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUMSFS_H
#define RDCUMSFS_H

#ifdef __cplusplus
extern "C" {
#endif

/* SRB values (srb.h of the Windows 2000 DDK). */
#define RDCUMS_FS_FN_EXECUTE_SCSI       0x00U   /* SRB_FUNCTION_EXECUTE_SCSI */
#define RDCUMS_FS_FL_QUEUE_ACTION       0x02UL  /* SRB_FLAGS_QUEUE_ACTION_ENABLE */
#define RDCUMS_FS_FL_NO_AUTOSENSE       0x20UL  /* SRB_FLAGS_DISABLE_AUTOSENSE */
#define RDCUMS_FS_FL_DATA_IN            0x40UL  /* SRB_FLAGS_DATA_IN */
#define RDCUMS_FS_FL_DATA_OUT           0x80UL  /* SRB_FLAGS_DATA_OUT */
#define RDCUMS_FS_FL_BYPASS_LOCKED      0x00080000UL    /* SRB_FLAGS_BYPASS_LOCKED_QUEUE */
#define RDCUMS_FS_ST_SUCCESS            0x01U   /* SRB_STATUS_SUCCESS */
#define RDCUMS_FS_ST_ERROR              0x04U   /* SRB_STATUS_ERROR */
#define RDCUMS_FS_ST_INVALID_REQUEST    0x06U   /* SRB_STATUS_INVALID_REQUEST */
#define RDCUMS_FS_ST_AUTOSENSE_VALID    0x80U   /* SRB_STATUS_AUTOSENSE_VALID */
#define RDCUMS_FS_Q_SIMPLE              0x20U   /* SRB_SIMPLE_TAG_REQUEST */
#define RDCUMS_FS_Q_HEAD                0x21U   /* SRB_HEAD_OF_QUEUE_TAG_REQUEST */
#define RDCUMS_FS_Q_ORDERED             0x22U   /* SRB_ORDERED_QUEUE_TAG_REQUEST */

/* The request's direction: the values of RDCUMS_DIR_* (rdcumsun.h) and of
   SCSI_DIR_* (rdcumssc.h). */
#define RDCUMS_FS_DIR_NONE              0U
#define RDCUMS_FS_DIR_IN                1U
#define RDCUMS_FS_DIR_OUT               2U
#define RDCUMS_FS_DIR_UNKNOWN           0xFFU   /* a CDB direction function's "not known" */

/* The room of the caller's sense buffer: at least the unit core's 18
   bytes, at most the UAS core's 252 (UAS_SENSE_MAX). */
#define RDCUMS_FS_SENSE_MIN             18U
#define RDCUMS_FS_SENSE_MAX             252U

/* The answer of RdcuMsFsPlan that sends the request; any other answer is
   the SRB status to answer at once, nothing sent. */
#define RDCUMS_FS_GO                    0U

/* What the caller reads of an SRB. */
typedef struct _RDCUMS_FS_SRB {
    unsigned char        Function;
    unsigned char        CdbLength;
    unsigned char        QueueAction;
    unsigned char        SenseInfoBufferLength;
    unsigned long        SrbFlags;
    unsigned long        DataTransferLength;
    unsigned long        TimeOutValue;          /* seconds; 0 none given */
    const unsigned char *Cdb;                   /* CdbLength bytes */
    int                  HasData;               /* the SRB's data has an address */
    int                  HasSense;              /* SenseInfoBuffer is not NULL */
} RDCUMS_FS_SRB;

/* The request an SRB becomes. */
typedef struct _RDCUMS_FS_PLAN {
    unsigned char   Cdb[16];
    unsigned char   CdbLength;
    unsigned char   Direction;          /* RDCUMS_FS_DIR_NONE, _IN, _OUT */
    unsigned char   QueueAction;        /* the SRB's, when its flags enable it; else 0 */
    unsigned char   SenseRoom;          /* the caller's sense buffer, 18 to 252 */
    unsigned char   PastHold;           /* 1: the SRB may pass a held (locked) queue, as
                                           SRB_FLAGS_BYPASS_LOCKED_QUEUE asks; else 0 */
    unsigned char   Pad[3];
    unsigned long   DataLength;         /* 0 with no data */
    unsigned long   TimeoutMs;          /* 0: the core's own */
    unsigned long   TimeOutValue;       /* the SRB's, as given (a front end with a whole-command bound) */
} RDCUMS_FS_PLAN;

/* What the caller writes back into the SRB. */
typedef struct _RDCUMS_FS_ANSWER {
    unsigned char   SrbStatus;
    unsigned char   ScsiStatus;
    unsigned char   SenseInfoBufferLength;  /* the bytes copied, 0 with none */
    unsigned char   SenseCopy;              /* the bytes of the caller's sense buffer to copy */
    unsigned long   DataTransferLength;
    int             Kept;                   /* the layer below keeps the request's buffer for the
                                               run (roadmap question 126): neither the SRB's data nor
                                               the caller's request may be freed or reused */
} RDCUMS_FS_ANSWER;

/* A kind's direction of a CDB (the UAS core's, as xHCI98's driver reads
   it): RDCUMS_FS_DIR_* or RDCUMS_FS_DIR_UNKNOWN. Its types are those of
   UasCdbDataDirection (rdcuasiu.h; UCHAR and ULONG of rdcutypes.h), so
   that function is given as it is. */
typedef unsigned long (*RDCUMS_FS_CDBDIR)(const unsigned char *Cdb, unsigned long CdbLength);

/* The request of an SRB, into *Out, with a sense buffer of SenseRoom bytes
   and a kind's direction function or NULL. RDCUMS_FS_GO, or the SRB status
   to answer at once (RDCUMS_FS_ST_INVALID_REQUEST): a function other than
   EXECUTE_SCSI, a CDB of 0 or more than 16 bytes or none, a sense room
   outside 18 to 252, data with no address, data whose direction the flags
   do not say (both or neither) and the kind's function does not know. */
unsigned int RdcuMsFsPlan(const RDCUMS_FS_SRB *Srb, unsigned int SenseRoom,
                          RDCUMS_FS_CDBDIR DirOf, RDCUMS_FS_PLAN *Out);

/* The SRB's answer, into *Out, from the request's: Status (an SRB number,
   with the unit core's sense valid bit, 80h), ScsiStatus, SenseLength and
   Transferred. KeptStatus is the status number by which the caller's core
   says it kept the buffer (the unit core's RDCUMS_S_KEPT, the UAS core's
   own), 0 for none. */
void RdcuMsFsAnswer(const RDCUMS_FS_SRB *Srb, const RDCUMS_FS_PLAN *Plan,
                    unsigned int Status, unsigned int ScsiStatus,
                    unsigned int SenseLength, unsigned long Transferred,
                    unsigned int KeptStatus, RDCUMS_FS_ANSWER *Out);

#ifdef __cplusplus
}
#endif

#endif
