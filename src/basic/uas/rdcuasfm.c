/*
 * rdcuasfm.c - the UAS WDM front end's field map (see rdcuasfm.h; design
 * record 0037, section 5).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "rdcuasfm.h"

void RdcuUasFmRequest(const RDCUMS_FS_PLAN *plan, ULONG srbFlags, UCHAR *sense,
                      RDCUUAS_REQ *req)
{
    ULONG i;

    for (i = 0; i < RDCUUAS_CDB_MAX; i++) {
        req->Cdb[i] = plan->Cdb[i];
    }
    req->CdbLength = plan->CdbLength;
    /* RDCUMS_FS_DIR_* and UAS_DIR_* have the same values (rdcumsfs.h) */
    req->Direction = plan->Direction;
    req->Length = plan->DataLength;
    if (plan->QueueAction == RDCUMS_FS_Q_HEAD) {
        req->Attribute = UAS_TASK_HEAD_OF_QUEUE;
    } else if (plan->QueueAction == RDCUMS_FS_Q_ORDERED) {
        req->Attribute = UAS_TASK_ORDERED;
    } else {
        req->Attribute = UAS_TASK_SIMPLE;
    }
    /* the seconds as given; the core takes 0 as its own 30 and holds the
       largest (rdcuasxp.c, its slot's time left) */
    req->TimeoutS = plan->TimeOutValue;
    req->Flags = ((srbFlags & RDCUMS_FS_FL_NO_AUTOSENSE) != 0) ? RDCUUAS_RF_NO_SENSE : 0UL;
    /* the class driver's bypass of a locked queue: past the engine's hold
       of the unit (record 0046, section 2) */
    if (plan->PastHold) {
        req->Flags |= RDCUUAS_RF_PAST_HOLD;
    }
    req->Sense = sense;
    req->SenseRoom = plan->SenseRoom;
    req->SrbStatus = 0;
    req->ScsiStatus = 0;
    req->SenseLength = 0;
    req->Transferred = 0;
}

void RdcuUasFmAnswer(const RDCUMS_FS_SRB *srb, const RDCUMS_FS_PLAN *plan,
                     const RDCUUAS_REQ *req, RDCUMS_FS_ANSWER *out)
{
    RdcuMsFsAnswer(srb, plan, (unsigned int)req->SrbStatus, (unsigned int)req->ScsiStatus,
                   (unsigned int)req->SenseLength, req->Transferred,
                   (unsigned int)RDCUUAS_SRB_KEPT, out);
}

LONG RdcuUasFmAtOnce(ULONG srbStatus)
{
    switch (srbStatus) {
    case RDCUUAS_SRB_SUCCESS:
        return RDCUUAS_FM_ST_SUCCESS;
    case RDCUUAS_SRB_BUSY:
        return RDCUUAS_FM_ST_DEVICE_BUSY;
    case RDCUUAS_SRB_NO_DEVICE:
        return RDCUUAS_FM_ST_NO_SUCH_DEVICE;
    default:
        return RDCUUAS_FM_ST_INVALID_REQUEST;
    }
}

LONG RdcuUasFmDone(ULONG srbStatus)
{
    switch (RDCUUAS_SRB_STATUS(srbStatus)) {
    case RDCUUAS_SRB_SUCCESS:
    case RDCUUAS_SRB_DATA_OVERRUN:
        return RDCUUAS_FM_ST_SUCCESS;
    case RDCUUAS_SRB_BUSY:
        return RDCUUAS_FM_ST_DEVICE_BUSY;
    case RDCUUAS_SRB_NO_DEVICE:
        return RDCUUAS_FM_ST_NO_SUCH_DEVICE;
    case RDCUUAS_SRB_ABORTED:
    case RDCUUAS_SRB_REQUEST_FLUSHED:
        return RDCUUAS_FM_ST_CANCELLED;
    case RDCUUAS_SRB_TIMEOUT:
        return RDCUUAS_FM_ST_IO_TIMEOUT;
    case RDCUUAS_SRB_INVALID_REQUEST:
        return RDCUUAS_FM_ST_INVALID_REQUEST;
    default:
        return RDCUUAS_FM_ST_IO_DEVICE_ERROR;
    }
}

BOOLEAN RdcuUasFmInMdl(ULONG byteCount, ULONG offset, ULONG length)
{
    /* written so that no sum wraps */
    if (offset > byteCount) {
        return FALSE;
    }
    return (BOOLEAN)(length <= byteCount - offset);
}

BOOLEAN UasFeMapperPublishes(const UCHAR *inquiry)
{
    ULONG type;

    /* SPC standard INQUIRY data: peripheral qualifier, device type and RMB. */
    if (inquiry == NULL || (inquiry[0] >> 5) != 0 || (inquiry[1] & 0x80) != 0) {
        return FALSE;
    }
    type = inquiry[0] & 0x1F;
    return (BOOLEAN)(type == 0x00 || type == 0x0E);
}

ULONG RdcuUasFmTransfer(BOOLEAN mapper, ULONG maxTransfer)
{
    if (maxTransfer == 0 || (mapper && maxTransfer > RDCUUAS_FM_MAP_TRANSFER)) {
        return RDCUUAS_FM_MAP_TRANSFER;
    }
    return maxTransfer;
}

ULONG RdcuUasFmPipeCeiling(BOOLEAN mapper, ULONG pipeCeiling)
{
    if (mapper && pipeCeiling > RDCUUAS_FM_MAP_COMMAND) {
        return RDCUUAS_FM_MAP_COMMAND;
    }
    return pipeCeiling;
}

unsigned int RdcuUasFmAdmit(BOOLEAN mapper, ULONG maxTransfer, ULONG length)
{
    if (mapper) {
        if (length > maxTransfer) {
            return RDCUUAS_FM_REFUSE_SIZE;
        }
        if (length > RDCUUAS_FM_MAP_TRANSFER) {
            return RDCUUAS_FM_ADMIT_LARGE;
        }
    }
    return RDCUUAS_FM_ADMIT;
}

ULONG RdcuUasFmBudget(UCHAR opcode, ULONG timeout, BOOLEAN afterResume, ULONG *total)
{
    ULONG active;

    if (opcode == 0x35 || opcode == 0x91) {        /* SBC SYNCHRONIZE CACHE(10/16) */
        active = 60;
        *total = 80;
    } else if (opcode == 0x1B || afterResume) {    /* SBC START STOP UNIT */
        active = 55;
        *total = 75;
    } else {
        active = 20;
        *total = 40;
    }
    return (timeout != 0 && timeout < active) ? timeout : active;
}
