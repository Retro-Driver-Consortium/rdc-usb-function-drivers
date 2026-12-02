/*
 * rdcuasfm.h - the UAS WDM front end's field map (design record 0030,
 * section 2.5; record 0037, section 5; roadmap questions 597 and 699): the
 * storage front end's SRB part's plan (src/basic/storage/rdcumsfs.h) put
 * into the UAS core's request (rdcuasif.h, RDCUUAS_REQ) and the answer put
 * back, and the two status maps an IRP of a unit's device completes by.
 *
 * The field map goes when rdcuasif.h's request takes the unit core's form
 * (record 0012, question 122). Pure: no header of any
 * system, no lock, no allocation, no call into the core; any context.
 *
 * The NTSTATUS values are those of the Windows 2000 DDK's ntstatus.h,
 * written here as numbers so that no kit header is needed; rdcuaspd.c
 * holds each to the kit's own name at compile time.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUASFM_H
#define RDCUASFM_H

#include "rdcuasif.h"
#include "rdcumsfs.h"

/* The sense room the front end gives every request: the most a SENSE IU
   carries (UAS_SENSE_MAX). */
#define RDCUUAS_FM_SENSE        252UL

/* NTSTATUS values (ntstatus.h of the Windows 2000 DDK). */
#define RDCUUAS_FM_ST_SUCCESS           0x00000000L     /* STATUS_SUCCESS */
#define RDCUUAS_FM_ST_DEVICE_BUSY       ((LONG)0x80000011UL)    /* STATUS_DEVICE_BUSY */
#define RDCUUAS_FM_ST_NO_SUCH_DEVICE    ((LONG)0xC000000EUL)    /* STATUS_NO_SUCH_DEVICE */
#define RDCUUAS_FM_ST_INVALID_REQUEST   ((LONG)0xC0000010UL)    /* STATUS_INVALID_DEVICE_REQUEST */
#define RDCUUAS_FM_ST_IO_TIMEOUT        ((LONG)0xC00000B5UL)    /* STATUS_IO_TIMEOUT */
#define RDCUUAS_FM_ST_CANCELLED         ((LONG)0xC0000120UL)    /* STATUS_CANCELLED */
#define RDCUUAS_FM_ST_IO_DEVICE_ERROR   ((LONG)0xC0000185UL)    /* STATUS_IO_DEVICE_ERROR */

/*
 * The request of a plan (RDCUMS_FS_GO from RdcuMsFsPlan): Cdb, CdbLength,
 * Direction, Length, Attribute (from the plan's QueueAction: 21h head of
 * queue, 22h ordered, any other simple, as xHCI98's uas_xport.c 891-897),
 * TimeoutS (the SRB's seconds, unchanged), Flags (RDCUUAS_RF_NO_SENSE when
 * srbFlags has SRB_FLAGS_DISABLE_AUTOSENSE), Sense and SenseRoom (sense,
 * the plan's room). Lun, Buffer, Complete and Context are the caller's and
 * are left as they are; the answer's fields are set to 0.
 */
void RdcuUasFmRequest(const RDCUMS_FS_PLAN *plan, ULONG srbFlags, UCHAR *sense,
                      RDCUUAS_REQ *req);

/* The SRB's answer from a completed request: RdcuMsFsAnswer with the
   request's SrbStatus, ScsiStatus, SenseLength and Transferred and
   RDCUUAS_SRB_KEPT as the kept number. */
void RdcuUasFmAnswer(const RDCUMS_FS_SRB *srb, const RDCUMS_FS_PLAN *plan,
                     const RDCUUAS_REQ *req, RDCUMS_FS_ANSWER *out);

/* The IRP's status for an SRB the front end answers at once (refused, or a
   function other than EXECUTE_SCSI): xHCI98's uasSrbDone (uas_pdo.c
   451-466). */
LONG RdcuUasFmAtOnce(ULONG srbStatus);

/* The IRP's status for a command the core completed, on its status without
   the sense valid and queue frozen bits: xHCI98's uasCompleteRequest
   (uas_xport.c 442-495). */
LONG RdcuUasFmDone(ULONG srbStatus);

/* Whether an SRB's data, length bytes at offset into its IRP's MDL, lies
   inside the MDL's byteCount bytes (record 0037, section 5). */
BOOLEAN RdcuUasFmInMdl(ULONG byteCount, ULONG offset, ULONG length);

/* Mapper policy (record 0082). Pure, any context. A NULL inquiry
   represents a LUN with no successful standard INQUIRY. */
#define RDCUUAS_FM_MAP_TRANSFER 65536UL
#define RDCUUAS_FM_MAP_COMMAND  262144UL

#define RDCUUAS_FM_ADMIT        0
#define RDCUUAS_FM_ADMIT_LARGE  1
#define RDCUUAS_FM_REFUSE_SIZE  2

/* The pipe ceiling presented to the shared bus and device policy. */
ULONG RdcuUasFmPipeCeiling(BOOLEAN mapper, ULONG pipeCeiling);

/* The mapper PDO's size decision before it resolves any data buffer. */
unsigned int RdcuUasFmAdmit(BOOLEAN mapper, ULONG maxTransfer, ULONG length);

BOOLEAN UasFeMapperPublishes(const UCHAR *inquiry);
ULONG RdcuUasFmTransfer(BOOLEAN mapper, ULONG maxTransfer);
ULONG RdcuUasFmBudget(UCHAR opcode, ULONG timeout, BOOLEAN afterResume, ULONG *total);

#endif /* RDCUASFM_H */
