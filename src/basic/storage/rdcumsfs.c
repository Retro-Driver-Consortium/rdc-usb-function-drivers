/*
 * rdcumsfs.c - an SRB put into a storage request and the answer put back
 * (design record 0029, section 4; rdcumsfs.h). Pure: no header of any
 * system, no lock, no allocation, no call into a core.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "rdcumsfs.h"

/* The largest SRB timeout, in seconds, whose milliseconds fit 32 bits. */
#define FS_TIMEOUT_MAX_S    4294967UL

/* The SRB number of a status: neither the sense valid bit nor the queue
   frozen bit (srb.h's SRB_STATUS()). */
#define FS_NUMBER(s)        ((s) & 0x3FU)

unsigned int RdcuMsFsPlan(const RDCUMS_FS_SRB *Srb, unsigned int SenseRoom,
                          RDCUMS_FS_CDBDIR DirOf, RDCUMS_FS_PLAN *Out)
{
    unsigned int i;
    unsigned long dir;
    unsigned long flags;

    for (i = 0; i < sizeof(Out->Cdb); i++) {
        Out->Cdb[i] = 0;
    }
    Out->CdbLength = 0;
    Out->Direction = (unsigned char)RDCUMS_FS_DIR_NONE;
    Out->QueueAction = 0;
    Out->SenseRoom = 0;
    Out->PastHold = 0;
    Out->Pad[0] = Out->Pad[1] = Out->Pad[2] = 0;
    Out->DataLength = 0;
    Out->TimeoutMs = 0;
    Out->TimeOutValue = 0;

    if (Srb->Function != RDCUMS_FS_FN_EXECUTE_SCSI) {
        return RDCUMS_FS_ST_INVALID_REQUEST;
    }
    if (Srb->Cdb == 0 || Srb->CdbLength == 0 || Srb->CdbLength > sizeof(Out->Cdb)) {
        return RDCUMS_FS_ST_INVALID_REQUEST;
    }
    /* The unit core refuses a sense buffer under 18 bytes whole
       (rdcumsun.h, RdcuMsExecute); 252 is the most a COMMAND's SENSE IU
       gives (the UAS core's UAS_SENSE_MAX). */
    if (SenseRoom < RDCUMS_FS_SENSE_MIN || SenseRoom > RDCUMS_FS_SENSE_MAX) {
        return RDCUMS_FS_ST_INVALID_REQUEST;
    }

    flags = Srb->SrbFlags;
    if (Srb->DataTransferLength == 0) {
        dir = RDCUMS_FS_DIR_NONE;
    } else {
        if (!Srb->HasData) {
            return RDCUMS_FS_ST_INVALID_REQUEST;
        }
        if ((flags & (RDCUMS_FS_FL_DATA_IN | RDCUMS_FS_FL_DATA_OUT)) == RDCUMS_FS_FL_DATA_IN) {
            dir = RDCUMS_FS_DIR_IN;
        } else if ((flags & (RDCUMS_FS_FL_DATA_IN | RDCUMS_FS_FL_DATA_OUT)) == RDCUMS_FS_FL_DATA_OUT) {
            dir = RDCUMS_FS_DIR_OUT;
        } else {
            /* Both bits (unspecified) or neither, with data to move: the
               direction is the command's, which only a kind's own table
               knows (record 0029, question 591). */
            dir = (DirOf != 0) ? DirOf(Srb->Cdb, Srb->CdbLength) : RDCUMS_FS_DIR_UNKNOWN;
            if (dir != RDCUMS_FS_DIR_IN && dir != RDCUMS_FS_DIR_OUT) {
                return RDCUMS_FS_ST_INVALID_REQUEST;
            }
        }
    }

    for (i = 0; i < Srb->CdbLength; i++) {
        Out->Cdb[i] = Srb->Cdb[i];
    }
    Out->CdbLength = Srb->CdbLength;
    Out->Direction = (unsigned char)dir;
    Out->DataLength = (dir == RDCUMS_FS_DIR_NONE) ? 0UL : Srb->DataTransferLength;
    Out->SenseRoom = (unsigned char)SenseRoom;
    /* A request the class driver sends while it holds the queue (its
       power path, SRB_FUNCTION_LOCK_QUEUE) passes the hold; the hold is
       the front end's or its core's. */
    if ((flags & RDCUMS_FS_FL_BYPASS_LOCKED) != 0) {
        Out->PastHold = 1;
    }
    if ((flags & RDCUMS_FS_FL_QUEUE_ACTION) != 0) {
        Out->QueueAction = Srb->QueueAction;
    }
    /* Seconds to milliseconds, held at the largest that fits (question
       593); 0 leaves the core's own. */
    Out->TimeOutValue = Srb->TimeOutValue;
    if (Srb->TimeOutValue == 0) {
        Out->TimeoutMs = 0;
    } else if (Srb->TimeOutValue > FS_TIMEOUT_MAX_S) {
        Out->TimeoutMs = FS_TIMEOUT_MAX_S * 1000UL;
    } else {
        Out->TimeoutMs = Srb->TimeOutValue * 1000UL;
    }
    return RDCUMS_FS_GO;
}

void RdcuMsFsAnswer(const RDCUMS_FS_SRB *Srb, const RDCUMS_FS_PLAN *Plan,
                    unsigned int Status, unsigned int ScsiStatus,
                    unsigned int SenseLength, unsigned long Transferred,
                    unsigned int KeptStatus, RDCUMS_FS_ANSWER *Out)
{
    unsigned int number;
    unsigned int n;

    number = FS_NUMBER(Status);
    Out->Kept = (KeptStatus != 0 && number == FS_NUMBER(KeptStatus)) ? 1 : 0;
    /* A completed request answered "pending" (0) is a fault of the core,
       and an SRB completed so would be read as not yet done. */
    if (number == 0) {
        number = RDCUMS_FS_ST_ERROR;
    }
    Out->SrbStatus = (unsigned char)number;
    Out->ScsiStatus = (unsigned char)ScsiStatus;

    /* The bytes moved, for every request with data, short and failed ones
       too (record 0027, section 2.2), never more than asked: 0 for a
       request with none, whose DataLength is 0. */
    if (Transferred > Plan->DataLength) {
        Out->DataTransferLength = Plan->DataLength;
    } else {
        Out->DataTransferLength = Transferred;
    }

    /* Sense goes into the SRB's own buffer only, as far as it reaches, and
       not at all where the SRB disables autosense; the autosense bit only
       with sense so copied (record 0027, section 2.2). */
    n = 0;
    if ((Status & RDCUMS_FS_ST_AUTOSENSE_VALID) != 0 && Srb->HasSense &&
        (Srb->SrbFlags & RDCUMS_FS_FL_NO_AUTOSENSE) == 0) {
        n = SenseLength;
        if (n > Srb->SenseInfoBufferLength) {
            n = Srb->SenseInfoBufferLength;
        }
        if (n > Plan->SenseRoom) {
            n = Plan->SenseRoom;
        }
    }
    Out->SenseCopy = (unsigned char)n;
    Out->SenseInfoBufferLength = (unsigned char)n;
    if (n != 0) {
        Out->SrbStatus = (unsigned char)(Out->SrbStatus | RDCUMS_FS_ST_AUTOSENSE_VALID);
    }
}
