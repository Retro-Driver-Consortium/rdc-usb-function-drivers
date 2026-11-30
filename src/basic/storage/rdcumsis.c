/*
 * rdcumsis.c - the storage upper side to the I/O Supervisor (design record
 * 0034; rdcumsis.h). No header of any system: the kernel, VMM, SHELL and
 * the I/O Supervisor are reached through the environment the VxD part, or
 * the host test, gives at RdcuMsIsInit. No device-kind logic: commands are
 * src/common's, the medium's policy the watch's (rdcumscw.h), a letter the
 * I/O Supervisor's.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "rdcumsis.h"
#include "rdcuscmd.h"

/* The poll of a removable disk (section 2.6). */
#define IS_POLL_MS          1000UL

/* The largest transfer the side bounces. */
#define IS_BOUNCE_MAX       0x10000UL
#define IS_BOUNCE_RETRY     4096UL

/* SRB statuses the side answers itself (srb.h). */
#define IS_SRB_ERROR        0x04U
#define IS_SRB_INVALID      0x06U
#define IS_SRB_NO_DEVICE    0x08U

static const RDCUMS_IS_ENV *Env;
static RDCUMS_IS_REC *IsRecs;           /* under the side's lock */
static long IsKeptBlocks;               /* blocks kept for the session */

static void IsComplete(RDCUMS_REQ *Req);

#if defined(RDCUMS_WD_BOOT)
int RdcuMsIsBootUnitReady(void *Fe, const RDCUMS_UNIT *Unit)
{
    const RDCUMS_IS_REC *rec;
    int ready = 0;

    Env->Lock();
    for (rec = IsRecs; rec != NULL; rec = rec->Next) {
        if (rec->Fe == Fe && rec->Unit == Unit) {
            ready = rec->Child && !rec->Closed;
            break;
        }
    }
    Env->Unlock();
    return ready;
}

int RdcuMsIsBootIdle(RDCUMS_IS_REC *Rec)
{
    int idle;

    Env->Lock();
    if (Rec->Closed || Rec->Kept || Rec->Unit == NULL) {
        idle = -1;
    } else {
        idle = Rec->Calls == 0 && Rec->Outstanding == 0 &&
               Rec->Submitting == 0 && Rec->Transport == 0;
    }
    Env->Unlock();
    return idle;
}

static void IsBootRelease(RDCUMS_IS_REC *Rec, int Kept)
{
    if (Rec != NULL) {
        Env->Lock();
        if (Kept) {
            Rec->Kept = 1;
        }
        Rec->Transport--;
        Env->Unlock();
    }
}
#endif

void RdcuMsIsInit(const RDCUMS_IS_ENV *E)
{
    Env = E;
    IsRecs = 0;
    IsKeptBlocks = 0;
}

unsigned long RdcuMsIsKept(void)
{
    return (unsigned long)IsKeptBlocks;
}

unsigned long RdcuMsIsRecords(void)
{
    unsigned long n = 0;
    RDCUMS_IS_REC *r;

    Env->Lock();
    for (r = IsRecs; r != 0; r = r->Next) {
        n++;
    }
    Env->Unlock();
    return n;
}

static void IsZero(void *p, unsigned long n)
{
    unsigned char *b = (unsigned char *)p;

    while (n-- != 0) {
        *b++ = 0;
    }
}

/* A pointer's low 32 bits, for a trace line (the side runs on x86 alone;
   the host test may be built for amd64). */
static unsigned long IsWord(const void *P)
{
    const unsigned char *b = (const unsigned char *)&P;

    return (unsigned long)b[0] | ((unsigned long)b[1] << 8) | ((unsigned long)b[2] << 16) |
           ((unsigned long)b[3] << 24);
}

static void IsCopy(void *To, const void *From, unsigned long n)
{
    unsigned char *t = (unsigned char *)To;
    const unsigned char *f = (const unsigned char *)From;

    while (n-- != 0) {
        *t++ = *f++;
    }
}

/* ------------------------------------------------------------------ */
/* Answers                                                            */
/* ------------------------------------------------------------------ */

/* The IOP's answer written and its callback called; then, outside the IOP,
   the CHANGED it carried published (section 2.6) and its count lowered.
   Nothing of Io is read after Done: the IOP is the I/O Supervisor's
   again. Any context; the lock not held. */
static void IsFinish(RDCUMS_IS_IO *Io)
{
    RDCUMS_IS_REC *r = Io->Rec;
    unsigned long seq = Io->ToldSeq;
    unsigned long gen = Io->ToldGen;

    if (Io->Bounce != 0) {
        Env->Free(Io->Bounce);
        Io->Bounce = 0;
    }
    if (Io->Blk != 0) {
        Env->Free(Io->Blk);
        Io->Blk = 0;
    }
    Env->Done(Io);
    if (seq != 0) {
        Env->Lock();
        /* only a later CHANGED moves the snapshot */
        if ((long)(seq - r->PublishedSeq) > 0) {
            r->PublishedSeq = seq;
            r->Snapshot = gen;
        }
        Env->Unlock();
    }
    /* nothing of r read after the count is lowered: at 0 the sweep may free
       a closed record at once, so the DPC is asked whatever r says */
    if (Env->Dec(&r->Outstanding) == 0) {
        Env->Kick();
    }
}

/* An IOR status, and for an SRB the SRB status beside it. */
static void IsAnswer(RDCUMS_IS_IO *Io, unsigned int Status)
{
    Io->IorStatus = Status;
    if (Io->HasSrb) {
        IsZero(&Io->Answer, sizeof(Io->Answer));
        if (Status == RDCUMS_IP_S_NO_DEVICE) {
            Io->Answer.SrbStatus = IS_SRB_NO_DEVICE;
        } else if (Status == RDCUMS_IP_S_INVALID_COMMAND) {
            Io->Answer.SrbStatus = IS_SRB_INVALID;
        } else if (Status == RDCUMS_IP_S_SUCCESS) {
            Io->Answer.SrbStatus = RDCUMS_IS_SRB_SUCCESS;
        } else {
            Io->Answer.SrbStatus = IS_SRB_ERROR;
        }
    }
    IsFinish(Io);
}

/* ------------------------------------------------------------------ */
/* The request routine                                                */
/* ------------------------------------------------------------------ */

void RdcuMsIsRequest(RDCUMS_IS_IO *Io)
{
    RDCUMS_IS_REC *r = Io->Rec;

    /* both counts before the closed flag is read (section 2.4) */
    Env->Inc(&r->Calls);
    Env->Inc(&r->Outstanding);
    Io->Next = 0;
    Io->Stamp = r->Snapshot;
    Io->ToldGen = 0;
    Io->ToldSeq = 0;
    Io->Bounce = 0;
    Io->Blk = 0;
    Io->PieceBytes = 0;
    if (r->Closed) {
        IsAnswer(Io, RDCUMS_IP_S_NO_DEVICE);
    } else {
        Env->Push(Io);
        Env->Kick();
    }
    /* as in IsFinish: r not read after its count is lowered */
    if (Env->Dec(&r->Calls) == 0) {
        Env->Kick();
    }
}

/* ------------------------------------------------------------------ */
/* The DPC                                                            */
/* ------------------------------------------------------------------ */

/* The watch asked for Io (section 2.6), the lock held: 1 when CHANGED. A
   CHANGED that tells takes a sequence number and the generation told, and
   the medium's size goes into the DCB first. */
static int IsAsk(RDCUMS_IS_REC *r, RDCUMS_IS_IO *Io, unsigned int Kind)
{
    unsigned long stamp = (Kind == RDCUMS_CW_PEEK || Kind == RDCUMS_CW_TAKE) ? r->Snapshot : Io->Stamp;

    if (RdcuMsCwAsk(&r->Watch, r->Gen, stamp, Kind) != RDCUMS_CW_CHANGED) {
        return 0;
    }
    if (Kind != RDCUMS_CW_PEEK) {
        r->Seq++;
        if (r->Seq == 0) {
            r->Seq = 1;
        }
        Io->ToldSeq = r->Seq;
        Io->ToldGen = r->Watch.Told;
    }
    if (r->Dcb != 0) {
        Env->SizeDcb(r->Dcb, r->SizeLow, r->SizeHigh, r->Writeable);
    }
    return 1;
}

static void IsReq(RDCUMS_IS_IO *Io, RDCUMS_UNIT *Unit, const unsigned char *Cdb,
                  unsigned int CdbLength, unsigned int Direction, void *Data,
                  unsigned long Bytes, unsigned long TimeoutMs)
{
    RDCUMS_REQ *q = &Io->Req;
    unsigned int i;

    IsZero(q, sizeof(*q));
    q->Unit = Unit;
    for (i = 0; i < CdbLength && i < sizeof(q->Cdb); i++) {
        q->Cdb[i] = Cdb[i];
    }
    q->CdbLength = (UCHAR)CdbLength;
    q->Direction = (UCHAR)Direction;
    q->SenseRoom = (UCHAR)sizeof(Io->Sense);
    q->Data = Data;
    q->DataLength = Bytes;
    q->TimeoutMs = TimeoutMs;
    q->Sense = Io->Sense;
    q->Complete = IsComplete;
    q->Context = Io;
    /* a disk's request carries the stamp the side's own watch passed it
       with, so that the unit core's watch refuses it only when the unit's
       medium changed after the side's last notice, and tells no change the
       side told (design record 0022, section 13; roadmap question 851). A
       CD's medium is never noticed (rdcumsun.h, RdcuMsUnitWork), so its
       requests are stamped by the core as it queues them */
    if (Io->Rec->Kind != RDCUMS_IP_CD) {
        q->Flags = RDCUMS_RQ_STAMPED;
        q->Stamp = Io->Stamp;
    }
}

/* The lock held: Io off its record's list of IOPs given to the unit core;
   1 when it was on it, 0 when the side had answered it meanwhile (at its
   time-out or its unit's leaving), its block then left to the core. */
static int IsUngive(RDCUMS_IS_REC *r, RDCUMS_IS_IO *Io)
{
    RDCUMS_IS_IO **pp;

    for (pp = &r->Given; *pp != 0; pp = &(*pp)->GivenNext) {
        if (*pp == Io) {
            *pp = Io->GivenNext;
            Io->GivenNext = 0;
            return 1;
        }
    }
    return 0;
}

/* The lock held: Io's block left to the unit core, which answers it later
   into nothing of the IOP's (IsComplete frees or keeps it then). */
static void IsLeaveBlock(RDCUMS_IS_IO *Io)
{
    if (Io->Blk != 0) {
        Io->Blk->Io = 0;
        Io->Blk = 0;
    }
}

static int IsScatterPiece(const RDCUMS_IS_IO *Io)
{
    return Io->PieceBytes != 0 && (Io->Ior.Flags & RDCUMS_IP_F_SCATTER) != 0;
}

/* The request submitted as a copy in the side's block, its data out copied
   into the block (question 706); a refusal answered by the side (section
   2.4), and no block an IORS_MEMORY_ERROR. Unless acknowledged, the IOP
   is listed as given to the core until it is answered (questions 934 and
   935). FromDpc: the record's count of submissions
   in progress was raised. Acknowledge: this zero-data request returns
   its IOP once queued. The submitted copy must never refer to the IOP. */
static void IsSubmit(RDCUMS_IS_IO *Io, RDCUMS_INST *Inst, int FromDpc, int Acknowledge)
{
    RDCUMS_IS_REC *r = Io->Rec;
    RDCUMS_IS_BLK *b = Io->Blk;
    int scatter = IsScatterPiece(Io);
    unsigned long bytes = scatter || Io->Req.Data != 0 ? Io->Req.DataLength : 0UL;
    RDCUCL_STATUS st = RDCUCL_OK;
    int nomem = 0;
    int taken = 1;

    if (b != 0 && b->Room < bytes) {
        Env->Free(b);
        b = 0;
        Io->Blk = 0;
    }
    if (b == 0 && bytes <= IS_BOUNCE_MAX) {
        b = (RDCUMS_IS_BLK *)Env->Alloc((unsigned long)sizeof(*b) + bytes);
        if (b == 0 && scatter && bytes > IS_BOUNCE_RETRY) {
            RDCUMS_IP_PIECE p;
            unsigned long block = RdcuMsIpBlockOf(r->Kind);

            /* NTKERN may be unable to grow nonpaged pool in the DPC.
               Retry a page-sized piece from the same cursor. The
               planned piece is nonempty, so this smaller plan also
               has data. If replanning fails, the allocation error stands. */
            if (RdcuMsIpNext(&Io->Ior, block, IS_BOUNCE_RETRY, &Io->Cur, &p) == RDCUMS_IP_GO) {
                bytes = p.Bytes;
                b = (RDCUMS_IS_BLK *)Env->Alloc((unsigned long)sizeof(*b) + bytes);
                if (b != 0) {
                    Io->PieceBytes = bytes;
                    IsReq(Io, Io->Req.Unit, p.Cdb, p.CdbLength, p.Direction, p.Data, p.Bytes, 0);
                }
            }
        }
        if (b != 0) {
            b->Io = Io;
            b->Room = bytes;
            Io->Blk = b;
        }
    }
    if (b == 0) {
        nomem = 1;
    } else {
        b->Req = Io->Req;
        if (!FromDpc && r->Kind == RDCUMS_IP_DISK && Io->Cur.Total <= r->Fields.MaxXfer) {
            b->Req.Flags |= RDCUMS_RQ_CONTINUE_IO;
        }
        b->Req.Data = bytes != 0 ? (void *)(b + 1) : 0;
        b->Req.DataLength = bytes;
        b->Req.Sense = b->Sense;
        b->Req.SenseRoom = (UCHAR)sizeof(b->Sense);
        b->Req.Context = b;
        if (bytes != 0 && Io->Req.Direction == RDCUMS_DIR_OUT) {
            if (scatter) {
                RdcuMsIpCopyPiece(&Io->Ior, RdcuMsIpBlockOf(r->Kind), &Io->Cur, b + 1, bytes, 1);
            } else {
                IsCopy(b + 1, Io->Req.Data, bytes);
            }
        }
        /* Account for the copy before the core can complete it. IOS can
           time out only while its IOP is on Given. */
        Env->Lock();
#if defined(RDCUMS_WD_BOOT)
        b->Record = NULL;
        if (r->BootPin) {
            b->Record = r;
            r->Transport++;
        }
#endif
        if (Acknowledge) {
            b->Io = 0;
            Io->Blk = 0;
        } else {
            Io->GivenNext = r->Given;
            r->Given = Io;
        }
        Env->Unlock();
        st = RdcuMsSubmit(Inst, &b->Req);
        if (st != RDCUCL_OK) {
#if defined(RDCUMS_WD_BOOT)
            RDCUMS_IS_REC *record = b->Record;
#endif
            if (!Acknowledge) {
                /* Refused: the block is ours even if IOS timed out. */
                Env->Lock();
                taken = IsUngive(r, Io);
                Env->Unlock();
            }
            if (Acknowledge || !taken) {
                Env->Free(b);
            }
#if defined(RDCUMS_WD_BOOT)
            IsBootRelease(record, 0);
#endif
        }
    }
    if (FromDpc) {
        Env->Lock();
        r->Submitting--;
        Env->Unlock();
    }
    if (nomem) {
        IsAnswer(Io, RDCUMS_IP_S_MEMORY_ERROR);
    } else if (st != RDCUCL_OK && taken) {
        IsAnswer(Io, st == RDCUCL_E_REFUSED ? RDCUMS_IP_S_NO_DEVICE : RDCUMS_IP_S_INVALID_COMMAND);
    } else if (Acknowledge) {
        IsAnswer(Io, RDCUMS_IP_S_SUCCESS);
    }
}

/* An SRB on a CD's DCB (record 0027, section 2.2), the lock held; it is
   released here. */
static void IsSrb(RDCUMS_IS_REC *r, RDCUMS_IS_IO *Io)
{
    unsigned int st;
    unsigned int kind;
    RDCUMS_UNIT *unit = r->Unit;
    RDCUMS_INST *inst = r->Inst;
    void *data;

    if (Io->Srb.Function != RDCUMS_FS_FN_EXECUTE_SCSI) {
        Env->Unlock();
        IsAnswer(Io, RDCUMS_IP_S_SUCCESS);
        return;
    }
    st = RdcuMsFsPlan(&Io->Srb, sizeof(Io->Sense), 0, &Io->Plan);
    if (st != RDCUMS_FS_GO) {
        Env->Unlock();
        Io->IorStatus = RDCUMS_IP_S_INVALID_COMMAND;
        IsZero(&Io->Answer, sizeof(Io->Answer));
        Io->Answer.SrbStatus = (unsigned char)st;
        IsFinish(Io);
        return;
    }
    kind = RdcuMsCwKindOf(Io->Plan.Cdb[0]);
    if (IsAsk(r, Io, kind)) {
        Env->Unlock();
        RdcuMsIpChangedSense(Io->Sense);
        RdcuMsFsAnswer(&Io->Srb, &Io->Plan, RDCUMS_S_ERROR | RDCUMS_S_SENSE_VALID, 0x02U,
                       18U, 0UL, RDCUMS_S_KEPT, &Io->Answer);
        Io->IorStatus = RDCUMS_IP_S_SUCCESS;
        IsFinish(Io);
        return;
    }
    r->Submitting++;
    Env->Unlock();
    data = Io->SrbData;
    if (Io->Plan.DataLength != 0 && (Io->Ior.Flags & RDCUMS_IP_F_SCATTER) != 0 &&
        (data == 0 || data == Io->Ior.Buffer)) {
        /* the IOR's list (98 puts its address into the SRB too): bounced */
        if (Io->Plan.DataLength > IS_BOUNCE_MAX ||
            (Io->Bounce = (unsigned char *)Env->Alloc(Io->Plan.DataLength)) == 0) {
            Env->Lock();
            r->Submitting--;
            Env->Unlock();
            IsAnswer(Io, RDCUMS_IP_S_INVALID_COMMAND);
            return;
        }
        if (Io->Plan.Direction == RDCUMS_FS_DIR_OUT) {
            RdcuMsIpListCopy((const RDCUMS_IP_SG *)Io->Ior.Buffer, 2048UL, Io->Bounce,
                             Io->Plan.DataLength, Io->Plan.DataLength, 1);
        }
        data = Io->Bounce;
    } else if (data == 0 && Io->Plan.DataLength != 0) {
        data = Io->Ior.Buffer;
    }
    IsReq(Io, unit, Io->Plan.Cdb, Io->Plan.CdbLength, Io->Plan.Direction, data,
          Io->Plan.DataLength, Io->Plan.TimeoutMs);
    /* IOS can wait for this recovery IOP without scheduling the worker.
       No bytes are due. Queue the sense clear in command order and give
       IOS its callback while the DPC can still run. */
    IsSubmit(Io, inst, 1, Io->Ior.Func == RDCUMS_IP_REQUEST_SENSE &&
             Io->Plan.Cdb[0] == 0x03 && Io->Plan.CdbLength == 6 && Io->Plan.DataLength == 0);
}

static void IsSrbDone(RDCUMS_IS_IO *Io)
{
    RDCUMS_REQ *q = &Io->Req;
    unsigned int n = q->Status & 0x3FU;

    /* no more than the read brought (the bounce is not cleared) */
    if (Io->Bounce != 0 && Io->Plan.Direction == RDCUMS_FS_DIR_IN && n != RDCUMS_S_KEPT) {
        RdcuMsIpListCopy((const RDCUMS_IP_SG *)Io->Ior.Buffer, 2048UL, Io->Bounce,
                         Io->Plan.DataLength, q->Transferred, 0);
    }
    /* a kept transfer's memory is the side's block, kept in IsComplete;
       the bounce is not reached by the controller and goes with the IOP */
    RdcuMsFsAnswer(&Io->Srb, &Io->Plan, q->Status, q->ScsiStatus, q->SenseLength,
                   q->Transferred, RDCUMS_S_KEPT, &Io->Answer);
    Io->IorStatus = (n == RDCUMS_S_NO_DEVICE || n == RDCUMS_S_KEPT) ?
                    RDCUMS_IP_S_NO_DEVICE : RDCUMS_IP_S_SUCCESS;
    IsFinish(Io);
}

/* The first piece of a read or write, or its answer: 1 when a request is
   made in Io->Req. */
static int IsFirstPiece(RDCUMS_IS_REC *r, RDCUMS_IS_IO *Io, unsigned int *Status)
{
    RDCUMS_IP_PIECE p;
    unsigned long block = RdcuMsIpBlockOf(r->Kind);
    unsigned int n;

    if (Io->Ior.Func == RDCUMS_IP_WRITE && !r->Writeable) {
        *Status = RDCUMS_IP_S_WRITE_PROTECT;
        return 0;
    }
    if (RdcuMsIpBegin(&Io->Ior, block, &Io->Cur) != RDCUMS_IP_GO) {
        *Status = RDCUMS_IP_S_INVALID_COMMAND;
        return 0;
    }
    n = RdcuMsIpNext(&Io->Ior, block, r->Fields.MaxXfer, &Io->Cur, &p);
    if (n != RDCUMS_IP_GO) {
        *Status = n == RDCUMS_IP_END ? RDCUMS_IP_S_SUCCESS : RDCUMS_IP_S_MEDIA_ERROR;
        return 0;
    }
    Io->PieceBytes = p.Bytes;
    IsReq(Io, r->Unit, p.Cdb, p.CdbLength, p.Direction, p.Data, p.Bytes, 0);
    return 1;
}

static void IsTake(RDCUMS_IS_IO *Io)
{
    RDCUMS_IS_REC *r = Io->Rec;
    unsigned char cdb[16];
    unsigned int len = 0;
    unsigned int status = RDCUMS_IP_S_SUCCESS;
    unsigned int kind;
    RDCUMS_INST *inst;
    int served;
    int changed;

    Env->Lock();
    if (r->Closed || r->Unit == 0) {
        Env->Unlock();
        IsAnswer(Io, RDCUMS_IP_S_NO_DEVICE);
        return;
    }
    if (r->Kind == RDCUMS_IP_CD && Io->Ior.Func == RDCUMS_IP_RESTART_QUEUE && !Io->HasSrb) {
        /* IOR.H: a placeholder for the queue maintained by IOS. */
        Env->Unlock();
        IsAnswer(Io, RDCUMS_IP_S_SUCCESS);
        return;
    }
    if (Io->HasSrb && r->Kind == RDCUMS_IP_CD) {
        IsSrb(r, Io);
        return;
    }
    switch (Io->Ior.Func) {
    case RDCUMS_IP_MEDIA_CHECK:
    case RDCUMS_IP_MEDIA_CHECK_RESET:
        kind = Io->Ior.Func == RDCUMS_IP_MEDIA_CHECK ? RDCUMS_CW_PEEK : RDCUMS_CW_TAKE;
        changed = IsAsk(r, Io, kind);
        served = r->Served;
        Env->Unlock();
        IsAnswer(Io, !served ? RDCUMS_IP_S_NO_MEDIA :
                     changed ? RDCUMS_IP_S_UNCERTAIN_MEDIA : RDCUMS_IP_S_SUCCESS);
        return;
    case RDCUMS_IP_READ:
    case RDCUMS_IP_WRITE:
    case RDCUMS_IP_FLUSH:
    case RDCUMS_IP_FLUSH_DISCARD:
    case RDCUMS_IP_EJECT_MEDIA:
    case RDCUMS_IP_LOCK_MEDIA:
    case RDCUMS_IP_UNLOCK_MEDIA:
        break;
    case RDCUMS_IP_VERIFY:
    case RDCUMS_IP_LOAD_MEDIA:
    case RDCUMS_IP_COMPUTE_GEOM:
        Env->Unlock();
        IsAnswer(Io, RDCUMS_IP_S_SUCCESS);
        return;
    default:
        Env->Unlock();
        IsAnswer(Io, RDCUMS_IP_S_INVALID_COMMAND);
        return;
    }
    if (IsAsk(r, Io, RDCUMS_CW_REQUEST)) {
        Env->Unlock();
        IsAnswer(Io, RDCUMS_IP_S_UNCERTAIN_MEDIA);
        return;
    }
    if (!r->Served) {
        Env->Unlock();
        IsAnswer(Io, RDCUMS_IP_S_NO_MEDIA);
        return;
    }
    switch (Io->Ior.Func) {
    case RDCUMS_IP_READ:
    case RDCUMS_IP_WRITE:
        if (!IsFirstPiece(r, Io, &status)) {
            Env->Unlock();
            IsAnswer(Io, status);
            return;
        }
        break;
    case RDCUMS_IP_FLUSH:
    case RDCUMS_IP_FLUSH_DISCARD:
        len = RdcuScmdSyncCache10(cdb, 0, 0UL, 0UL);
        break;
    case RDCUMS_IP_EJECT_MEDIA:
        len = RdcuScmdStartStop(cdb, 0, 1, 0);
        break;
    case RDCUMS_IP_LOCK_MEDIA:
        len = RdcuScmdPreventAllow(cdb, 1U);
        break;
    default:
        len = RdcuScmdPreventAllow(cdb, 0U);
        break;
    }
    if (len != 0) {
        IsReq(Io, r->Unit, cdb, len, RDCUMS_DIR_NONE, 0, 0UL, 0UL);
    }
    inst = r->Inst;
    r->Submitting++;
    Env->Unlock();
    IsSubmit(Io, inst, 1, 0);
}

/* Closed records (section 2.12): one is freed once its unit is let go, its
   child device deleted, its DCB unconfigured or never made, and no call,
   IOP or submission is in it; one whose address the I/O Supervisor may
   still hold (its inquiry answered and no DCB configured, or a DCB
   configured that the side does not know) is kept for the session. */
static void IsSweep(void)
{
    RDCUMS_IS_REC **pp;
    RDCUMS_IS_REC *r;
    RDCUMS_IS_REC *gone = 0;
    unsigned long kept = 0xFFFFFFFFUL;

    Env->Lock();
    for (pp = &IsRecs; (r = *pp) != 0;) {
        if (r->Closed && r->Unit == 0 && !r->Child && r->Calls == 0 && r->Outstanding == 0 &&
#if defined(RDCUMS_WD_BOOT)
            r->Transport == 0 && !r->BootPin &&
#endif
            r->Submitting == 0) {
            if (r->State == RDCUMS_IS_ST_ENDED) {
                *pp = r->Next;
                r->Next = gone;
                gone = r;
                continue;
            }
            if (r->State == RDCUMS_IS_ST_ASKED || (r->State == RDCUMS_IS_ST_LIVE && r->Dcb == 0)) {
                r->State = RDCUMS_IS_ST_KEPT;
                kept = r->Number;
            }
        }
        pp = &r->Next;
    }
    Env->Unlock();
    if (kept != 0xFFFFFFFFUL) {
        Env->Log("rdcumsis: unit %lu: the I/O Supervisor may still hold its record; kept for the session\n",
                 kept, 0);
    }
    while (gone != 0) {
        r = gone;
        gone = r->Next;
        Env->Free(r);
    }
}

void RdcuMsIsDpc(void)
{
    RDCUMS_IS_IO *io;

    while ((io = Env->Pop()) != 0) {
        IsTake(io);
    }
    IsSweep();
}

/* ------------------------------------------------------------------ */
/* The completion (work context)                                      */
/* ------------------------------------------------------------------ */

static void IsComplete(RDCUMS_REQ *Done)
{
    RDCUMS_IS_BLK *b = (RDCUMS_IS_BLK *)Done->Context;
    RDCUMS_IS_IO *Io;
    RDCUMS_REQ *Req;
    RDCUMS_IS_REC *r;
    unsigned int status;
    unsigned long block;
    unsigned long got;
    RDCUMS_IP_PIECE p;
    unsigned int n;
    RDCUMS_UNIT *unit;
    RDCUMS_INST *inst;
#if defined(RDCUMS_WD_BOOT)
    RDCUMS_IS_REC *record = b->Record;
#endif

    /* the IOP taken back from the list of those given, unless the side has
       answered it already (questions 934 and 935): then the block alone is
       left, nothing of the IOP read */
    Env->Lock();
    Io = b->Io;
    if (Io != 0) {
        (void)IsUngive(Io->Rec, Io);
    }
    Env->Unlock();
    if (Io == 0) {
#if defined(RDCUMS_WD_BOOT)
        int kept = (Done->Status & 0x3F) == RDCUMS_S_KEPT;
#endif
        if ((Done->Status & 0x3F) == RDCUMS_S_KEPT) {
            (void)Env->Inc(&IsKeptBlocks);
            Env->Log("rdcumsis: a transfer kept by the layer below after its IOP was answered; its %lu bytes kept\n",
                     b->Room, 0);
        } else {
            Env->Free(b);
        }
#if defined(RDCUMS_WD_BOOT)
        IsBootRelease(record, kept);
#endif
        return;
    }
#if defined(RDCUMS_WD_BOOT)
    /* Outstanding covers the IOP and its remaining data and callback. */
    IsBootRelease(record, (Done->Status & 0x3F) == RDCUMS_S_KEPT);
#endif
    Req = &Io->Req;
    r = Io->Rec;
    /* the answer back from the side's block (question 706) */
    Req->Status = Done->Status;
    Req->ScsiStatus = Done->ScsiStatus;
    Req->SenseLength = Done->SenseLength;
    Req->Transferred = Done->Transferred;
    if ((Done->Status & 0x3FU) == RDCUMS_S_KEPT) {
        /* the controller may still reach the block: kept for the session,
           nothing read from it, the IOP answered no device */
        Io->Blk = 0;
        Env->Inc(&IsKeptBlocks);
        Env->Log("rdcumsis: unit %lu: a transfer kept by the layer below; its %lu bytes kept\n",
                 (unsigned long)r->Number, b->Room);
        Req->SenseLength = 0;
        Req->Status &= (UCHAR)~RDCUMS_S_SENSE_VALID;
        Req->Transferred = 0;
    } else {
        if (Req->SenseLength > sizeof(Io->Sense)) {
            Req->SenseLength = (UCHAR)sizeof(Io->Sense);
        }
        IsCopy(Io->Sense, b->Sense, Req->SenseLength);
        got = Req->Transferred < b->Req.DataLength ? Req->Transferred : b->Req.DataLength;
        Req->Transferred = got;
        if (got != 0 && Req->Direction == RDCUMS_DIR_IN) {
            if (IsScatterPiece(Io)) {
                RdcuMsIpCopyPiece(&Io->Ior, RdcuMsIpBlockOf(r->Kind), &Io->Cur, b + 1, got, 0);
            } else {
                IsCopy(Req->Data, b + 1, got);
            }
        }
    }
    if (Io->HasSrb && r->Kind == RDCUMS_IP_CD) {
        IsSrbDone(Io);
        return;
    }
    status = RdcuMsIpStatus(Req->Status, Io->Sense, Req->SenseLength);
    if (Io->Ior.Func != RDCUMS_IP_READ && Io->Ior.Func != RDCUMS_IP_WRITE) {
        IsAnswer(Io, status);
        return;
    }
    if (status != RDCUMS_IP_S_SUCCESS) {
        IsAnswer(Io, status);
        return;
    }
    if (Req->Transferred != Io->PieceBytes) {
        /* a short transfer that ended good is no whole read */
        IsAnswer(Io, RDCUMS_IP_S_MEDIA_ERROR);
        return;
    }
    block = RdcuMsIpBlockOf(r->Kind);
    RdcuMsIpAdvance(&Io->Ior, block, &Io->Cur, Io->PieceBytes);
    Env->Lock();
    unit = r->Closed ? 0 : r->Unit;
    inst = r->Inst;
    Env->Unlock();
    if (unit == 0) {
        IsAnswer(Io, RDCUMS_IP_S_NO_DEVICE);
        return;
    }
    n = RdcuMsIpNext(&Io->Ior, block, r->Fields.MaxXfer, &Io->Cur, &p);
    if (n != RDCUMS_IP_GO) {
        IsAnswer(Io, n == RDCUMS_IP_END ? RDCUMS_IP_S_SUCCESS : RDCUMS_IP_S_MEDIA_ERROR);
        return;
    }
    Io->PieceBytes = p.Bytes;
    IsReq(Io, unit, p.Cdb, p.CdbLength, p.Direction, p.Data, p.Bytes, 0);
    IsSubmit(Io, inst, 0, 0);
}

/* ------------------------------------------------------------------ */
/* The I/O Supervisor's events                                        */
/* ------------------------------------------------------------------ */

/* The record of the side's whose DDB is Ddb, its count of calls raised
   (an AEP_DEVICE_INQUIRY and an AEP_UNINITIALIZE name their DDB alone), or
   NULL. */
static RDCUMS_IS_REC *IsOfDdb(void *Ddb)
{
    RDCUMS_IS_REC *r;

    if (Ddb == 0) {
        return 0;
    }
    Env->Lock();
    for (r = IsRecs; r != 0 && r->Ddb != Ddb; r = r->Next) {
    }
    if (r != 0) {
        Env->Inc(&r->Calls);
    }
    Env->Unlock();
    return r;
}

/* AEP_INITIALIZE of the devnode of a unit's child (section 2.12): a DDB
   made for it once; any other devnode, a unit that has left (IsLeft ends a
   record not yet past its DDB), and the same devnode asked again (the I/O
   Supervisor asks until it is refused, WINUSB 1.4-pre's winpdr.c records)
   refused. */
static unsigned int IsInit(RDCUMS_IS_AEP *A, RDCUMS_IS_REC *r)
{
    void *ddb;
    int take;

    if (r == 0) {
        return RDCUMS_IS_AEP_FAILURE;
    }
    Env->Lock();
    take = r->State == RDCUMS_IS_ST_NEW;
    if (take) {
        r->State = RDCUMS_IS_ST_BOUND;
    }
    Env->Unlock();
    if (!take) {
        return RDCUMS_IS_AEP_FAILURE;
    }
    ddb = Env->CreateDdb(A->DevNode);
    Env->Lock();
    if (ddb != 0) {
        r->Ddb = ddb;
    } else if (r->State == RDCUMS_IS_ST_BOUND) {
        r->State = RDCUMS_IS_ST_NEW;
    }
    Env->Unlock();
    Env->Trace("rdcumsis: unit %lu: its devnode initialized, DDB %08lx\n", (unsigned long)r->Number,
               IsWord(ddb));
    if (ddb == 0) {
        return RDCUMS_IS_AEP_FAILURE;
    }
    A->Ddb = ddb;
    return RDCUMS_IS_AEP_SUCCESS;
}

/* The unit's inquiry: its fields into the inquiry DCB, unless a BIOS drive
   stands for it (section 2.8). Unit 0 of its DDB alone. */
static unsigned int IsInquiry(RDCUMS_IS_AEP *A, RDCUMS_IS_REC *r)
{
    RDCUMS_IP_DCB f;
    int take;

    if (r == 0) {
        return RDCUMS_IS_AEP_NO_MORE_DEVICES;
    }
#ifdef RDCUMS_PROBE
    /* where the side's inquiry falls against the start of Windows (design
       record 0049, section 8, U2), in the probe build alone */
    if (Env->InitState != 0) {
        Env->Trace("rdcumsis: inquiry unit %lu sysstate %08lx\n", (unsigned long)r->Number, Env->InitState());
    }
#endif
    Env->Lock();
    take = A->Unit == 0 && A->Dcb != 0 && !r->Closed && r->State == RDCUMS_IS_ST_BOUND && !r->Bios;
    if (take) {
        f = r->Fields;
        f.SectorsLow = r->SizeLow;
        f.SectorsHigh = r->SizeHigh;
        if (r->Kind == RDCUMS_IP_DISK) {
            f.DeviceFlags &= ~RDCUMS_IP_DEV_WRITEABLE;
            if (r->Writeable) {
                f.DeviceFlags |= RDCUMS_IP_DEV_WRITEABLE;
            }
        }
    }
    Env->Unlock();
    if (!take) {
        return RDCUMS_IS_AEP_NO_MORE_DEVICES;
    }
    if (r->Kind == RDCUMS_IP_DISK &&
#if defined(RDCUMS_WD_BOOT)
        RdcuMsWdBootMatch(r) == NULL &&
#endif
        Env->BiosDisk(&r->Info)) {
        Env->Lock();
        r->Bios = 1;
        Env->Unlock();
        Env->Log("rdcumsis: unit %lu: a BIOS drive of its size stands; left to the real mode mapper"
                 " until the next start (a disk of a size that close is taken for it)\n",
                 (unsigned long)r->Number, 0);
        return RDCUMS_IS_AEP_NO_MORE_DEVICES;
    }
    /* the record's address goes into the I/O Supervisor's DCB: the state
       that keeps it taken first, under the lock, unless the unit has left
       meanwhile (IsLeft ends a record that is still BOUND) */
    Env->Lock();
    take = !r->Closed && r->State == RDCUMS_IS_ST_BOUND;
    if (take) {
        r->State = RDCUMS_IS_ST_ASKED;
        r->InqDcb = A->Dcb;
    }
    Env->Unlock();
    if (!take) {
        return RDCUMS_IS_AEP_NO_MORE_DEVICES;
    }
    Env->FillDcb(A->Dcb, &f, r);
    return RDCUMS_IS_AEP_SUCCESS;
}

/* A DCB of the side's at AEP_CONFIG_DCB: its calldown inserted, once; the
   DCB the unit's from then (question 803's caution kept: the inquiry DCB is
   never taken for it). */
static unsigned int IsConfig(RDCUMS_IS_AEP *A, RDCUMS_IS_REC *r)
{
    unsigned int st;

    Env->Lock();
    st = r->State;
    Env->Unlock();
    if (st != RDCUMS_IS_ST_ASKED && st != RDCUMS_IS_ST_LIVE) {
        return RDCUMS_IS_AEP_SUCCESS;
    }
    if (Env->Insert(A->Dcb, A->Ddb, A->Lgn) != 0) {
        Env->Log("rdcumsis: unit %lu: the request routine not inserted at its configuration\n",
                 (unsigned long)r->Number, 0);
        return RDCUMS_IS_AEP_FAILURE;
    }
    Env->Lock();
    if (r->State == RDCUMS_IS_ST_ASKED) {
        r->Dcb = A->Dcb != r->InqDcb ? A->Dcb : 0;
        r->State = RDCUMS_IS_ST_LIVE;
    }
    Env->Unlock();
    Env->Trace("rdcumsis: unit %lu: its DCB %08lx configured\n", (unsigned long)r->Number, IsWord(A->Dcb));
    return RDCUMS_IS_AEP_SUCCESS;
}

/* A DCB of the side's at AEP_UNCONFIG_DCB: the I/O Supervisor ends it
   (section 2.12); nothing of it is written after. */
static void IsUnconfig(RDCUMS_IS_AEP *A, RDCUMS_IS_REC *r)
{
    int ended = 0;

    Env->Lock();
    if (r->State == RDCUMS_IS_ST_LIVE &&
        (A->Dcb == r->Dcb || (r->Dcb == 0 && A->Dcb == r->InqDcb))) {
        r->Dcb = 0;
        r->State = RDCUMS_IS_ST_ENDED;
        ended = 1;
    }
    Env->Unlock();
    if (ended) {
        Env->Trace("rdcumsis: unit %lu: its DCB %08lx unconfigured\n", (unsigned long)r->Number,
                   IsWord(A->Dcb));
    }
}

/* AEP_IOP_TIMEOUT (question 934): the I/O Supervisor names an IOP it has
   waited on for 15 seconds (the 98 DDK's AEP.H 234-248) and asks each
   layer whether it is its own. One the side gave the unit core and has not
   had back is answered now, IORS_TIME_OUT, or IORS_NO_DEVICE once its unit
   has left, and AEP_SUCCESS returned, as the 98 DDK's sample port driver
   is to do for an IOP of its own (PORTAER.ASM, Port_iop_timeout: "call
   back the request with error" and "return AEP_SUCCESS if the IOP was
   ours"); its block stays the core's until the core answers it
   (IsComplete). Any other IOP, AEP_FAILURE. */
static unsigned int IsTimeout(RDCUMS_IS_AEP *A)
{
    RDCUMS_IS_REC *r;
    RDCUMS_IS_IO *Io = 0;
    RDCUMS_IS_IO **pp;
    unsigned int status = RDCUMS_IP_S_TIME_OUT;
    unsigned long number = 0;

    if (A->Iop == 0) {
        return RDCUMS_IS_AEP_FAILURE;
    }
    Env->Lock();
    for (r = IsRecs; r != 0 && Io == 0; r = r->Next) {
        for (pp = &r->Given; *pp != 0; pp = &(*pp)->GivenNext) {
            if ((*pp)->Iop == A->Iop) {
                Io = *pp;
                *pp = Io->GivenNext;
                Io->GivenNext = 0;
                IsLeaveBlock(Io);
                if (r->Closed != 0) {
                    status = RDCUMS_IP_S_NO_DEVICE;
                }
                number = r->Number;
                break;
            }
        }
    }
    Env->Unlock();
    if (Io == 0) {
        return RDCUMS_IS_AEP_FAILURE;
    }
    Env->Log("rdcumsis: unit %lu: an IOP timed out in the unit core, answered %02lx\n", number,
             (unsigned long)status);
    IsAnswer(Io, status);
    return RDCUMS_IS_AEP_SUCCESS;
}

/* AEP_UNINITIALIZE: the I/O Supervisor frees a devnode's DDB. A unit that
   still stands has its child devnode made again when the devnode is
   disabled and enabled, or removed and found again (section 2.12), so its
   record goes back to NEW for the next AEP_INITIALIZE after the DDB, the
   DCB and the inquiry DCB of the old devnode are no longer the unit's. An
   IOP of the old devnode still out continues on the record and is answered
   when it completes, the record not freed while its unit stands. A unit
   that has left keeps the state the sweep frees it by. */
static void IsUninit(RDCUMS_IS_REC *r)
{
    int again = 0;

    Env->Lock();
    r->Ddb = 0;
    if (!r->Closed && r->Unit != 0) {
        r->Dcb = 0;
        r->InqDcb = 0;
        r->State = RDCUMS_IS_ST_NEW;
        again = 1;
    }
    Env->Unlock();
    if (again) {
        Env->Trace("rdcumsis: unit %lu: its devnode uninitialized; it may be initialized again\n",
                   (unsigned long)r->Number, 0);
    }
}

unsigned int RdcuMsIsAer(RDCUMS_IS_AEP *A)
{
    RDCUMS_IS_REC *rec = 0;
    unsigned int result;

    if (A->Rec != 0) {
        /* a record of the side's only while it stands: the word is read
           from a DCB of the side's port name, or at AEP_INITIALIZE from the
           child device of the devnode */
        Env->Lock();
        for (rec = IsRecs; rec != 0 && rec != A->Rec; rec = rec->Next) {
        }
        if (rec != 0) {
            Env->Inc(&rec->Calls);
        }
        Env->Unlock();
    } else if (A->Func == RDCUMS_IS_AEP_DEVICE_INQUIRY || A->Func == RDCUMS_IS_AEP_UNINITIALIZE) {
        rec = IsOfDdb(A->Ddb);
    }
    switch (A->Func) {
    case RDCUMS_IS_AEP_INITIALIZE:
        result = IsInit(A, rec);
        break;
    case RDCUMS_IS_AEP_DEVICE_INQUIRY:
        result = IsInquiry(A, rec);
        break;
    case RDCUMS_IS_AEP_CONFIG_DCB:
        /* another's DCB not taken, as the DDK's sample VSD leaves one */
        result = rec != 0 ? IsConfig(A, rec) : RDCUMS_IS_AEP_SUCCESS;
        break;
    case RDCUMS_IS_AEP_UNCONFIG_DCB:
        if (rec != 0
#if defined(RDCUMS_WD_BOOT)
            && !RdcuMsWdBootKeep(rec)
#endif
            ) {
            IsUnconfig(A, rec);
        }
        result = RDCUMS_IS_AEP_SUCCESS;
        break;
    case RDCUMS_IS_AEP_IOP_TIMEOUT:
        result = IsTimeout(A);
        break;
    case RDCUMS_IS_AEP_UNINITIALIZE:
        /* the devnode's DDB freed by the I/O Supervisor: no longer the
           unit's (the side frees nothing of it); a unit that still stands
           may have its devnode initialized again */
        if (rec != 0) {
            IsUninit(rec);
        }
        Env->Trace("rdcumsis: AEP_UNINITIALIZE of DDB %08lx\n", IsWord(A->Ddb), 0);
        result = RDCUMS_IS_AEP_SUCCESS;
        break;
    case RDCUMS_IS_AEP_SYSTEM_CRIT_SHUTDOWN:
    case RDCUMS_IS_AEP_BOOT_COMPLETE:
    case RDCUMS_IS_AEP_REAL_MODE_HANDOFF:
    case RDCUMS_IS_AEP_SYSTEM_SHUTDOWN:
    case RDCUMS_IS_AEP_DCB_LOCK:
    case RDCUMS_IS_AEP_MOUNT_NOTIFY:
    case RDCUMS_IS_AEP_CREATE_VRP:
    case RDCUMS_IS_AEP_DESTROY_VRP:
    case RDCUMS_IS_AEP_REFRESH_DRIVE:
    case RDCUMS_IS_AEP_PEND_UNCONFIG_DCB:
    case RDCUMS_IS_AEP_1E_VEC_UPDATE:
    case RDCUMS_IS_AEP_SYSTEM_REBOOT:
    case RDCUMS_IS_AEP_POWER_MESSAGE:
        /* notices that ask nothing of a port driver (question 805); the
           boot's completion answered success keeps the port driver file */
        result = RDCUMS_IS_AEP_SUCCESS;
        break;
    default:
        if (A->Func >= RDCUMS_IS_AEP_HALF_SEC && A->Func <= RDCUMS_IS_AEP_4_SECS) {
            result = RDCUMS_IS_AEP_SUCCESS;
            break;
        }
        /* what asks for an answer the side has not */
        result = RDCUMS_IS_AEP_FAILURE;
        break;
    }
    if (rec != 0) {
        int kick;

        /* the count lowered and the record read under the lock, so that the
           sweep cannot free it between the two */
        Env->Lock();
        kick = Env->Dec(&rec->Calls) == 0 && rec->Closed;
        Env->Unlock();
        if (kick) {
            Env->Kick();
        }
    }
    return result;
}

void RdcuMsIsChildGone(RDCUMS_IS_REC *Rec)
{
    Env->Lock();
    Rec->Child = 0;
    Env->Unlock();
    /* Rec not read after: the sweep may free it now */
    Env->Kick();
}

/* ------------------------------------------------------------------ */
/* The unit core's notices (work context)                             */
/* ------------------------------------------------------------------ */

static RDCUMS_IS_REC *IsFind(RDCUMS_UNIT *Unit)
{
    RDCUMS_IS_REC *r;

    for (r = IsRecs; r != 0 && r->Unit != Unit; r = r->Next) {
    }
    return r;
}

static void IsArrived(PVOID Fe, RDCUMS_UNIT *Unit)
{
    RDCUMS_UNIT_INFO info;
    RDCUMS_IS_REC *r;
    unsigned int kind;

    RdcuMsUnitInfo(Unit, &info);
    kind = RdcuMsIpKindOf(info.Type);
    if (kind == RDCUMS_IP_NONE) {
        Env->Log("rdcumsis: unit %lu of type %02lx: no DCB for its kind\n",
                 (unsigned long)info.Number, (unsigned long)info.Type);
        return;
    }
    r = (RDCUMS_IS_REC *)Env->Alloc(sizeof(*r));
    if (r == 0) {
        Env->Log("rdcumsis: unit %lu: no memory\n", (unsigned long)info.Number, 0);
        return;
    }
    IsZero(r, sizeof(*r));
    r->Unit = Unit;
    r->Inst = info.Inst;
    r->Fe = Fe;
    r->Kind = kind;
    r->Number = info.Number;
    r->Info = info;
    r->Gen = info.MediumGen;
    r->Snapshot = info.MediumGen;
    RdcuMsCwInit(&r->Watch, info.MediumGen);
    r->Served = (unsigned char)RdcuMsIpServed(&info, kind);
    r->Writeable = (unsigned char)(info.WriteProtect == 0);
    RdcuMsIpSize(&info, kind, &r->SizeLow, &r->SizeHigh);
    RdcuMsIpDcb(&info, kind, &r->Fields);
    if (!r->Served && info.MediumReady) {
        r->Warned = 1;
        Env->Log("rdcumsis: unit %lu: a medium of %lu-byte blocks served as none\n",
                 (unsigned long)info.Number, (unsigned long)info.BlockSize);
    }
    r->State = RDCUMS_IS_ST_NEW;
    r->Child = 1;
    /* polled without RDCUMS_POLL_ATTENTION: a change the poll finds moves
       the medium's generation, which the watch tells (section 2.6); the
       attention kept as well came back to the first request the watch let
       go, and the I/O Supervisor met IORS_UNCERTAIN_MEDIA twice for one
       change (the storage probe's readings 18 and 19) */
    if (kind == RDCUMS_IP_DISK && info.Removable != 0) {
        RdcuMsSetPoll(Unit, IS_POLL_MS, RDCUMS_POLL_WORK);
    }
    Env->Lock();
    r->Next = IsRecs;
    IsRecs = r;
    Env->Unlock();
    /* the unit's child devnode (section 2.12): the I/O Supervisor loads the
       port driver file for it, and its events come to RdcuMsIsAer */
    Env->Trace("rdcumsis: unit %lu: its child asked\n", (unsigned long)info.Number, 0);
    if (Env->Child(r, Fe, kind, info.Number) != 0) {
        Env->Log("rdcumsis: unit %lu: its child device could not be made\n", (unsigned long)info.Number, 0);
        Env->Lock();
        r->Child = 0;
        r->Closed = 1;
        r->State = RDCUMS_IS_ST_ENDED;
        Env->Unlock();
    }
}

static void IsLeft(PVOID Fe, RDCUMS_UNIT *Unit)
{
    RDCUMS_IS_REC *r;
    RDCUMS_IS_IO *given = 0;
    RDCUMS_IS_IO *Io;
    long busy;
    unsigned long number = 0;
    unsigned long state = 0;
    unsigned long left = 0;
    unsigned long answered = 0;

    (void)Fe;
    Env->Lock();
    r = IsFind(Unit);
    if (r != 0) {
        r->Closed = 1;
        number = r->Number;
        state = r->State;
        /* no address of the record's given to the I/O Supervisor yet: it
           may go once its child is deleted */
        if (r->State == RDCUMS_IS_ST_NEW || r->State == RDCUMS_IS_ST_BOUND) {
            r->State = RDCUMS_IS_ST_ENDED;
        }
        /* the IOPs given to the core and not come back: answered here, no
           device, their blocks left to the core, which answers them as it
           lets the unit go (question 935) */
        given = r->Given;
        r->Given = 0;
        for (Io = given; Io != 0; Io = Io->GivenNext) {
            IsLeaveBlock(Io);
        }
    }
    Env->Unlock();
    if (r == 0) {
        return;
    }
    Env->Trace("rdcumsis: unit %lu left, state %lu\n", number, state);
    /* r stands while its unit is not let go (below), whatever these
       answers lower its count to */
    while (given != 0) {
        Io = given;
        given = Io->GivenNext;
        Io->GivenNext = 0;
        IsAnswer(Io, RDCUMS_IP_S_NO_DEVICE);
        answered++;
    }
    if (answered != 0) {
        Env->Log("rdcumsis: unit %lu left: %lu IOPs in the unit core answered as no device\n", number, answered);
    }
    /* the IOPs on the list are answered by the DPC, none given to the core */
    Env->Kick();
    /* its child told gone while the unit still holds the record (section
       2.12): the I/O Supervisor ends the DCB with the devnode */
    Env->Unchild(r);
    for (;;) {
        Env->Lock();
        busy = r->Submitting;
        if (busy == 0) {
            /* r is not read after this: once its unit is let go, the sweep
               may free it */
            left = (unsigned long)r->Outstanding;
            r->Unit = 0;
        }
        Env->Unlock();
        if (busy == 0) {
            break;
        }
        Env->Pause();
    }
    Env->Trace("rdcumsis: unit %lu let go, %lu IOPs not called back\n", number, left);
    Env->Kick();
}

static void IsChanged(PVOID Fe, RDCUMS_UNIT *Unit)
{
    RDCUMS_UNIT_INFO info;
    RDCUMS_IS_REC *r;
    int warn = 0;

    (void)Fe;
    RdcuMsUnitInfo(Unit, &info);
    Env->Lock();
    r = IsFind(Unit);
    if (r != 0) {
        r->Gen = info.MediumGen;
        r->Served = (unsigned char)RdcuMsIpServed(&info, r->Kind);
        r->Writeable = (unsigned char)(info.WriteProtect == 0);
        RdcuMsIpSize(&info, r->Kind, &r->SizeLow, &r->SizeHigh);
        if (!r->Served && info.MediumReady && !r->Warned) {
            r->Warned = 1;
            warn = 1;
        }
    }
    Env->Unlock();
    if (warn) {
        Env->Log("rdcumsis: unit %lu: a medium of %lu-byte blocks served as none\n",
                 (unsigned long)info.Number, (unsigned long)info.BlockSize);
    }
}

const RDCUMS_WD_SIDE RdcuMsIsSide = { "ios", IsArrived, IsLeft, IsChanged };
