/*
 * rdcuasmu.c - the UAS engine as the storage unit core's transport
 * (rdcuasmu.h; design record 0047, sections 3, 5 and 6).
 *
 * One command at a time (the unit core's command path runs one), each in
 * a block of its own: the engine's request, its sense room and the event
 * the completion sets. Who frees the block is settled once, under the unit
 * core's host's lock: the completion marks it done and sets its event
 * there; the waiter that finds it done takes the answer and frees it; a
 * waiter whose wait is cancelled (the unit core's instance being detached)
 * with the block not done marks it abandoned and answers RDCUMS_S_KEPT,
 * and the completion that finds it abandoned frees it and touches nothing
 * more. The front end deletes the unit core's host only after the engine's
 * stop has returned (section 6), so the lock stands for a completion that
 * comes after an abandon.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "rdcuasmu.h"
#include "rdcuclut.h"

#define MU_WAITING      0UL
#define MU_DONE         1UL
#define MU_ABANDONED    2UL
#define MU_WAIT_MS      1000UL      /* one wait's bound; the wait is taken again until an answer */
#define MU_SENSE        18UL        /* the unit core's sense (rdcumsun.h, RDCUMS_XCMD) */

typedef struct MuBlk {
    RDCUUAS_REQ     Req;
    RDCUCL_EVENT    Done;           /* notification: answered */
    RDCUCL_HOST    *Host;
    ULONG           State;          /* MU_*, under Host's lock */
    UCHAR           Sense[MU_SENSE];
    UCHAR           Pad[2];
} MU_BLK;

void RdcuUasMuInit(RDCUUAS_MU *Mu, RDCUCL_HOST *Host, RDCUCL_INST *(*Enter)(PVOID Fe),
                   void (*Leave)(PVOID Fe), PVOID Fe, const RDCUUAS_LUN_INFO *Info, RDCUMS_XPORT *Xport)
{
    ULONG i;

    RdcuClUtSet(Mu, 0, sizeof(*Mu));
    Mu->Host = Host;
    Mu->Enter = Enter;
    Mu->Leave = Leave;
    Mu->Fe = Fe;
    Mu->Count = (Info->Count < RDCUUAS_MAX_LUNS) ? Info->Count : RDCUUAS_MAX_LUNS;
    for (i = 0; i < Mu->Count; i++) {
        Mu->Lun[i] = Info->Lun[i];
    }
    RdcuClUtSet(Xport, 0, sizeof(*Xport));
    Xport->Command = RdcuUasMuCommand;
    Xport->Context = Mu;
    Xport->Units = Mu->Count;
    Xport->MaxXfer = Info->MaxTransfer;
}

/* The engine's completion, in its deferred or work context, outside its
   lock: the block marked done and its event set under the unit core's
   host's lock, or, abandoned, freed. */
static void MuDone(RDCUUAS_REQ *req)
{
    MU_BLK *b = (MU_BLK *)req->Context;
    RDCUCL_HOST *host = b->Host;
    RDCUCL_TOKEN tok = RdcuClLock(host);

    if (b->State == MU_ABANDONED) {
        RdcuClUnlock(host, tok);
        RdcuClMemFree(b);
        return;
    }
    b->State = MU_DONE;
    RdcuClEventSet(host, &b->Done);
    RdcuClUnlock(host, tok);
}

/* The answer the unit core reads (design record 0047, section 3): the
   engine's status without its flags, KEPT by the unit core's number, the
   sense told by its length, at most 18 bytes of it. */
static void MuAnswer(const MU_BLK *b, RDCUMS_XCMD *Cmd)
{
    ULONG st = RDCUUAS_SRB_STATUS(b->Req.SrbStatus);
    ULONG n = (b->Req.SenseLength < MU_SENSE) ? b->Req.SenseLength : MU_SENSE;

    Cmd->Status = (UCHAR)((st == RDCUUAS_SRB_KEPT) ? RDCUMS_S_KEPT : st);
    Cmd->ScsiStatus = (UCHAR)b->Req.ScsiStatus;
    Cmd->Transferred = b->Req.Transferred;
    Cmd->SenseLength = (UCHAR)n;
    if (n != 0) {
        RdcuClUtCopy(Cmd->Sense, b->Sense, n);
    }
}

void RdcuUasMuCommand(void *Context, RDCUMS_XCMD *Cmd)
{
    RDCUUAS_MU *mu = (RDCUUAS_MU *)Context;
    RDCUCL_INST *inst;
    RDCUCL_STATUS s;
    RDCUCL_TOKEN tok;
    MU_BLK *b;
    ULONG w;

    Cmd->Status = RDCUMS_S_ERROR;
    Cmd->ScsiStatus = 0;
    Cmd->SenseLength = 0;
    Cmd->Transferred = 0;
    if (Cmd->Unit >= mu->Count || Cmd->CdbLength == 0 || Cmd->CdbLength > RDCUUAS_CDB_MAX) {
        Cmd->Status = RDCUMS_S_INVALID_REQUEST;
        return;
    }
    b = (MU_BLK *)RdcuClMemAlloc(sizeof(MU_BLK));
    if (b == NULL) {
        return;
    }
    RdcuClUtSet(b, 0, sizeof(*b));
    b->Host = mu->Host;
    b->State = MU_WAITING;
    RdcuClEventInit(mu->Host, &b->Done, RDCUCL_EVENT_NOTIFICATION);
    b->Req.Lun = mu->Lun[Cmd->Unit];
    RdcuClUtCopy(b->Req.Cdb, Cmd->Cdb, Cmd->CdbLength);
    b->Req.CdbLength = Cmd->CdbLength;
    if (Cmd->DataLength != 0 && Cmd->Data != NULL) {
        b->Req.Buffer = Cmd->Data;
        b->Req.Length = Cmd->DataLength;
        b->Req.Direction = (Cmd->Direction == RDCUMS_DIR_OUT) ? UAS_DIR_OUT : UAS_DIR_IN;
    } else {
        b->Req.Direction = UAS_DIR_NONE;
    }
    b->Req.Attribute = UAS_TASK_SIMPLE;
    /* in whole seconds, a part of one rounded up without overflowing a
       bound near the ULONG's top; 0 the engine's own 30 s */
    b->Req.TimeoutS = Cmd->TimeoutMs / 1000UL + ((Cmd->TimeoutMs % 1000UL) != 0 ? 1UL : 0UL);
    b->Req.Flags = 0;
    b->Req.Sense = b->Sense;
    b->Req.SenseRoom = MU_SENSE;
    b->Req.Complete = MuDone;
    b->Req.Context = b;

    /* counted in the host's calls across the submit alone (section 5) */
    inst = mu->Enter(mu->Fe);
    if (inst == NULL) {
        RdcuClMemFree(b);
        Cmd->Status = RDCUMS_S_NO_DEVICE;
        return;
    }
    s = RdcuUasSubmit(inst, &b->Req);
    mu->Leave(mu->Fe);
    if (s != RDCUCL_OK) {
        RdcuClMemFree(b);
        Cmd->Status = (UCHAR)((s == RDCUCL_E_GONE) ? RDCUMS_S_NO_DEVICE : RDCUMS_S_INVALID_REQUEST);
        return;
    }
    for (;;) {
        w = RdcuClEventWait(mu->Host, &b->Done, MU_WAIT_MS);
        tok = RdcuClLock(mu->Host);
        if (b->State == MU_DONE) {
            RdcuClUnlock(mu->Host, tok);
            break;
        }
        if (w == RDCUCL_WAIT_CANCELLED) {
            /* the engine still holds the command and its data: the block
               is the completion's, the data the unit core keeps */
            b->State = MU_ABANDONED;
            RdcuClUnlock(mu->Host, tok);
            Cmd->Status = RDCUMS_S_KEPT;
            return;
        }
        RdcuClUnlock(mu->Host, tok);
    }
    MuAnswer(b, Cmd);
    RdcuClMemFree(b);
}
