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
#define MU_ISOLATED     3UL
#define MU_WAIT_MS      1000UL      /* one wait's bound; the wait is taken again until an answer */
#define MU_QUALIFY_MS   10000UL
#define MU_SENSE        18UL        /* the unit core's sense (rdcumsun.h, RDCUMS_XCMD) */

typedef struct MuBlk {
    RDCUUAS_REQ     Req;
    RDCUCL_EVENT    Done;           /* notification: answered */
    RDCUCL_HOST    *Host;
#ifdef RDCU_IOS_PERF
    RDCU_IOTICK     PerfEnd;
#endif
    ULONG           State;          /* MU_*, under Host's lock */
    UCHAR           Sense[MU_SENSE];
    UCHAR           Pad[2];
} MU_BLK;

/* Precedes the request only on the deferred route. The worker keeps
   its original allocation and the bounce still follows MU_BLK. */
typedef struct MuAsync {
    RDCUMS_XCMD     Cmd;
    RDCUMS_XDONE    Done;
    PVOID           Context;
#ifdef RDCU_IOTR
    RDCU_IOTICK     TraceSubmit;
#endif
} MU_ASYNC;

/* Work, before the IOS side provisions the unit. */
ULONG RdcuUasMuBridgeHeader(void)
{
    return sizeof(MU_ASYNC) + sizeof(MU_BLK) + MU_SENSE;
}

/* Deferred or work, no lock held. Reuse the front end's pin so
   detach can release the engine only after the query returns. */
static ULONG MuWakeGeneration(void *Context, ULONG Unit)
{
    RDCUUAS_MU *mu = (RDCUUAS_MU *)Context;
    RDCUCL_INST *inst;
    ULONG gen;

    if (Unit >= mu->Count) {
        return 0;
    }
    inst = mu->Enter(mu->Fe);
    if (inst == NULL) {
        return 0;
    }
    gen = RdcuUasWakeGeneration(inst, mu->Lun[Unit]);
    mu->Leave(mu->Fe);
    return gen;
}

static BOOLEAN MuQualification(void *Context, ULONG Generation, BOOLEAN Release);

/* Front-end initialization, lock not held. */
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
    Mu->MaxXfer = Info->MaxTransfer;
    Xport->MaxXfer = Info->MaxTransfer;
    Xport->WakeGeneration = MuWakeGeneration;
    Xport->Qualification = MuQualification;
}

/* Deferred or work, no lock held, after the engine's completion.
   On a scoped command the bounce can be part of this allocation. */
static void MuFreeCompleted(MU_BLK *b, PVOID Allocation)
{
    if (b->Req.Buffer != (PVOID)(b + 1) ||
        RDCUUAS_SRB_STATUS(b->Req.SrbStatus) != RDCUUAS_SRB_KEPT) {
        RdcuClMemFree(Allocation);
    }
}

/* The engine's completion, in its deferred or work context, outside its
   lock: the block marked done and its event set under the unit core's
   host's lock, or, abandoned, freed. */
static void MuDone(RDCUUAS_REQ *req)
{
    MU_BLK *b = (MU_BLK *)req->Context;
    RDCUCL_HOST *host = b->Host;
    RDCUCL_TOKEN tok = RdcuClLock(host);

    if (b->State == MU_ISOLATED) {
        ULONG proof = req->Proof.Flags;
        ULONG status = RDCUUAS_SRB_STATUS(req->SrbStatus);

        RdcuClUnlock(host, tok);
        if (status == RDCUUAS_SRB_KEPT) {
            /* A kept transfer can still target the private bounce. */
            b->Req.Timing.Handback(b->Req.Timing.Context, 0);
        } else {
            b->Req.Timing.Handback(b->Req.Timing.Context, proof);
        }
        b->Req.Timing.Drop(b->Req.Timing.Context);
        MuFreeCompleted(b, b);
        return;
    }
    if (b->State == MU_ABANDONED) {
        RdcuClUnlock(host, tok);
        MuFreeCompleted(b, b);
        return;
    }
#ifdef RDCU_IOS_PERF
    if (req->PerfTrack) {
        b->PerfEnd = RdcuIoTrNow();
    }
#endif
    b->State = MU_DONE;
    RdcuClEventSet(host, &b->Done);
    RdcuClUnlock(host, tok);
}

/* Unit work, no lock held. Submit the reset to the engine's own
   executor. An abandoned control has no DMA or borrowed memory. */
static BOOLEAN MuQualification(void *Context, ULONG Generation, BOOLEAN Release)
{
    RDCUUAS_MU *mu = (RDCUUAS_MU *)Context;
    RDCUCL_INST *inst;
    RDCUCL_STATUS st;
    RDCUCL_TOKEN tok;
    MU_BLK *b = NULL;
    ULONG wait;
    ULONG until = RdcuClClockMs() + MU_QUALIFY_MS;
    LONG left;
    BOOLEAN proved;

    if (!Release) {
        b = (MU_BLK *)RdcuClMemAlloc(sizeof(*b));
        if (b == NULL) {
            return FALSE;
        }
        RdcuClUtSet(b, 0, sizeof(*b));
        b->Host = mu->Host;
        b->Req.Context = b;
        b->Req.Complete = MuDone;
        RdcuClEventInit(mu->Host, &b->Done, RDCUCL_EVENT_NOTIFICATION);
    }
    inst = mu->Enter(mu->Fe);
    if (inst != NULL) {
        st = RdcuUasQualification(inst, Generation, b == NULL ? NULL : &b->Req);
        mu->Leave(mu->Fe);
    } else {
        st = RDCUCL_E_GONE;
    }
    if (b == NULL) {
        return (BOOLEAN)(st == RDCUCL_OK);
    }
    if (st != RDCUCL_OK) {
        RdcuClMemFree(b);
        return FALSE;
    }
    for (;;) {
        left = RDCUST_LEFT(RdcuClClockMs(), until);
        wait = left <= 0 ? RDCUCL_WAIT_TIMED_OUT :
               RdcuClEventWait(mu->Host, &b->Done, (ULONG)left);
        tok = RdcuClLock(mu->Host);
        left = RDCUST_LEFT(RdcuClClockMs(), until);
        if (b->State == MU_DONE) {
            proved = (BOOLEAN)(left > 0 && wait != RDCUCL_WAIT_CANCELLED &&
                              RDCUUAS_SRB_STATUS(b->Req.SrbStatus) == RDCUUAS_SRB_SUCCESS);
            RdcuClUnlock(mu->Host, tok);
            RdcuClMemFree(b);
            return proved;
        }
        if (left <= 0 || wait == RDCUCL_WAIT_CANCELLED) {
            b->State = MU_ABANDONED;
            RdcuClUnlock(mu->Host, tok);
            return FALSE;
        }
        RdcuClUnlock(mu->Host, tok);
    }
}

#if defined(RDCU_IOTR) && defined(RDCUCL_LOG_E9)
static void MuCopyLarge(PVOID To, const void *From, ULONG Bytes, const RDCUMS_XCMD *Cmd)
{
    RDCU_IOTICK start = Cmd->TracePiece && Bytes > 0x10000UL ? RdcuIoTrNow() : 0;

    RdcuClUtCopy(To, From, Bytes);
    if (start != 0) {
        ULONG us = RdcuIoTrElapsedUs(start);

        RdcuClUtLog(RDCUCL_UT_INFO, "uas copy %c iop=%lu bytes=%lu us=%lu\n",
                    Cmd->Direction == RDCUMS_DIR_OUT ? 'w' : 'r', Cmd->Timing.Id, Bytes, us);
    }
}
#else
#define MuCopyLarge(To, From, Bytes, Cmd) RdcuClUtCopy(To, From, Bytes)
#endif

/* Work, no lock held. The answer the unit core reads (record 0047): the
   engine's status without its flags, KEPT by the unit core's number, the
   sense told by its length, at most 18 bytes of it. */
static void MuAnswer(const MU_BLK *b, RDCUMS_XCMD *Cmd)
{
    ULONG st = RDCUUAS_SRB_STATUS(b->Req.SrbStatus);
    ULONG n = (b->Req.SenseLength < MU_SENSE) ? b->Req.SenseLength : MU_SENSE;

    Cmd->Status = (UCHAR)((st == RDCUUAS_SRB_KEPT) ? RDCUMS_S_KEPT : st);
    Cmd->ScsiStatus = (UCHAR)b->Req.ScsiStatus;
    Cmd->Transferred = b->Req.Transferred;
    if (Cmd->Timed || Cmd->ProbeGeneration != 0) {
        if (Cmd->Transferred > Cmd->DataLength) {
            Cmd->Transferred = Cmd->DataLength;
        }
        Cmd->Proof = b->Req.Proof;
        if (Cmd->Direction == RDCUMS_DIR_IN && b->Req.Buffer != Cmd->Data &&
            Cmd->Data != NULL && Cmd->Transferred != 0) {
            if ((Cmd->Proof.Flags & RDCUST_HANDBACK) == 0) {
                Cmd->Status = (UCHAR)(st == RDCUUAS_SRB_KEPT ? RDCUMS_S_KEPT : RDCUMS_S_ERROR);
                Cmd->Transferred = 0;
                return;
            }

            MuCopyLarge(Cmd->Data, b->Req.Buffer, Cmd->Transferred, Cmd);
        }
    } else {
        Cmd->Proof.Flags |= b->Req.Proof.Flags &
            (RDCUST_PROGRESS | RDCUST_UNCERTAIN | RDCUST_NEVER_STARTED | RDCUST_HANDBACK |
             RDCUST_ENGINE_LOCAL);
    }
    Cmd->SenseLength = (UCHAR)n;
    if (n != 0) {
        RdcuClUtCopy(Cmd->Sense, b->Sense, n);
    }
}

/* Serialized unit work, no lock held. Bridge waits and port notices
   do not cross the side or engine lock while holding the bridge lock. */
static ULONG MuLeft(const RDCUST_TIMING *Timing)
{
    ULONG now = RdcuClClockMs();
    LONG left = RDCUST_LEFT(now, Timing->DeadlineMs);
    ULONG cutoff;

    if (left <= 0) {
        return 0;
    }
    if (Timing->Left != NULL) {
        cutoff = Timing->Left(Timing->Context, now);
        if (cutoff < (ULONG)left) {
            return cutoff;
        }
    }
    return (ULONG)left;
}

/* Deferred or work, no lock held. Both routes use the same request and
   private DMA buffer. The completion owns the buffer after acceptance. */
static MU_BLK *MuPrepare(RDCUUAS_MU *mu, RDCUMS_XCMD *Cmd, ULONG Prefix)
{
    MU_BLK *b;
    UCHAR *memory;
    ULONG bytes;
    BOOLEAN pooled = (BOOLEAN)(Prefix != 0 && Cmd->AsyncPrivate != NULL);
#if defined(RDCU_IOTR) && defined(RDCUCL_LOG_E9)
    RDCU_IOTICK allocStart;
#endif

    Cmd->Status = RDCUMS_S_ERROR;
    Cmd->ScsiStatus = 0;
    Cmd->SenseLength = 0;
    Cmd->Transferred = 0;
    RdcuClUtSet(&Cmd->Proof, 0, sizeof(Cmd->Proof));
    if (Cmd->Unit >= mu->Count || Cmd->CdbLength == 0 || Cmd->CdbLength > RDCUUAS_CDB_MAX) {
        Cmd->Status = RDCUMS_S_INVALID_REQUEST;
        return NULL;
    }
    if (Cmd->Timed && (Cmd->Timing.Hold == NULL || Cmd->Timing.Drop == NULL ||
        Cmd->Timing.Handback == NULL || Cmd->ProbeGeneration != 0)) {
        Cmd->Status = RDCUMS_S_INVALID_REQUEST;
        Cmd->Proof.Flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK;
        return NULL;
    }
    if ((Cmd->Timed && MuLeft(&Cmd->Timing) == 0) ||
        (Cmd->ProbeGeneration != 0 && RDCUST_LEFT(RdcuClClockMs(), Cmd->ProbeUntil) <= 0)) {
        Cmd->Status = RDCUMS_S_TIMEOUT;
        Cmd->Proof.Flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK;
        return NULL;
    }
    /* A subcommand may use the unit's shared scratch buffer. The bridge
       must keep DMA independent of that buffer when it can abandon a wait. */
    bytes = ((Cmd->Timed || Cmd->ProbeGeneration != 0) && Cmd->Data != NULL) ? Cmd->DataLength : 0;
    if ((Prefix != 0 && bytes > mu->MaxXfer) ||
        bytes > 0xFFFFFFFFUL - (ULONG)sizeof(MU_BLK) - Prefix) {
        Cmd->Status = RDCUMS_S_INVALID_REQUEST;
        return NULL;
    }
    if (Prefix != 0 && Cmd->AsyncPrivate != NULL) {
        /* The unit core checks the IOS unit's provisioned transfer
           ceiling. Also enforce the piece cap used by the side. */
        if (mu->IosPieceBytes != 0 && bytes > mu->IosPieceBytes) {
            Cmd->Status = RDCUMS_S_INVALID_REQUEST;
            return NULL;
        }
        if (!Cmd->SharedData && bytes > MU_SENSE) {
            Cmd->Status = RDCUMS_S_INVALID_REQUEST;
            return NULL;
        }
        memory = (UCHAR *)Cmd->AsyncPrivate->Take(Cmd->PrivateContext, &Cmd->Timing);
        if (memory == NULL) {
            /* Admission checked the pool. Stop or expiry can withdraw it. */
            Cmd->Status = RDCUMS_S_TIMEOUT;
            return NULL;
        }
        RdcuClUtSet(memory, 0, Prefix + sizeof(MU_BLK) +
                    (Cmd->SharedData ? 0 : bytes));
    } else {
#if defined(RDCU_IOTR) && defined(RDCUCL_LOG_E9)
        allocStart = RdcuIoTrNow();
#endif
        if (Prefix != 0 && mu->AllocPrefix != NULL) {
            ULONG head = Prefix + sizeof(MU_BLK);

            /* The full WRITE payload is copied before submit. An IN count
               carried through a short or failed URB still needs clean storage. */
            memory = (UCHAR *)mu->AllocPrefix(head + bytes,
                                            Cmd->Direction == RDCUMS_DIR_OUT ? head : head + bytes);
        } else {
            memory = (UCHAR *)RdcuClMemAlloc(Prefix + sizeof(MU_BLK) + bytes);
        }
#if defined(RDCU_IOTR) && defined(RDCUCL_LOG_E9)
        RdcuIoTrAlloc(0, allocStart, bytes, Prefix + sizeof(MU_BLK) + bytes,
                      memory != NULL, Cmd->Timing.Id, Cmd->Timing.Attempt, 0);
#endif
    }
    if (memory == NULL) {
        Cmd->Status = RDCUMS_S_RESOURCE;
        Cmd->Proof.Flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK;
        return NULL;
    }
    b = (MU_BLK *)(memory + Prefix);
    b->Host = mu->Host;
    b->Req.Lun = mu->Lun[Cmd->Unit];
    RdcuClUtCopy(b->Req.Cdb, Cmd->Cdb, Cmd->CdbLength);
    b->Req.CdbLength = Cmd->CdbLength;
    if (Cmd->DataLength != 0 && Cmd->Data != NULL) {
        b->Req.Buffer = bytes != 0 && !(pooled && Cmd->SharedData) ?
                        (PVOID)(b + 1) : Cmd->Data;
        if (b->Req.Buffer != Cmd->Data && Cmd->Direction == RDCUMS_DIR_OUT) {
            MuCopyLarge(b->Req.Buffer, Cmd->Data, bytes, Cmd);
        }
        b->Req.Length = Cmd->DataLength;
        b->Req.Direction = (Cmd->Direction == RDCUMS_DIR_OUT) ? UAS_DIR_OUT : UAS_DIR_IN;
    } else {
        b->Req.Direction = UAS_DIR_NONE;
    }
    b->Req.Attribute = UAS_TASK_SIMPLE;
    /* in whole seconds, a part of one rounded up without overflowing a
       bound near the ULONG's top; 0 the engine's own 30 s */
    b->Req.TimeoutS = Cmd->TimeoutMs / 1000UL + ((Cmd->TimeoutMs % 1000UL) != 0 ? 1UL : 0UL);
    if (Cmd->Timed) {
        b->Req.Flags = RDCUUAS_RF_TIMED;
        b->Req.Timing = Cmd->Timing;
    } else if (Cmd->ProbeGeneration != 0) {
        b->Req.Flags = RDCUUAS_RF_PROBE;
        b->Req.Timing.ProbeGeneration = Cmd->ProbeGeneration;
        b->Req.Timing.DeadlineMs = Cmd->ProbeUntil;
    }
    b->Req.Sense = b->Sense;
    b->Req.SenseRoom = MU_SENSE;
    b->Req.Complete = MuDone;
    b->Req.Context = b;

    return b;
}

static void MuRefused(RDCUMS_XCMD *Cmd, RDCUCL_STATUS s)
{
    if (s == RDCUCL_E_BUSY && (Cmd->Timed || Cmd->ProbeGeneration != 0)) {
        /* The device's qualification gate can outlive a single IOP. */
        Cmd->Status = RDCUMS_S_ERROR;
        Cmd->ScsiStatus = 0x08;   /* BUSY, no command issued */
        Cmd->Proof.Flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK;
    } else if (s == RDCUCL_E_TIMEOUT && (Cmd->Timed || Cmd->ProbeGeneration != 0)) {
        Cmd->Status = RDCUMS_S_TIMEOUT;
        Cmd->Proof.Flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK;
    } else {
        Cmd->Status = (UCHAR)((s == RDCUCL_E_GONE) ? RDCUMS_S_NO_DEVICE : RDCUMS_S_INVALID_REQUEST);
        if (s == RDCUCL_E_PARAM) {
            Cmd->Proof.Flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK;
        }
    }
}

static void MuAsyncDone(RDCUUAS_REQ *req)
{
    MU_ASYNC *a = (MU_ASYNC *)req->Context;
    MU_BLK *b = (MU_BLK *)(a + 1);
    RDCUMS_XCMD *cmd = &a->Cmd;
    BOOLEAN kept = (BOOLEAN)(cmd->AsyncPrivate != NULL &&
        (RDCUUAS_SRB_STATUS(req->SrbStatus) == RDCUUAS_SRB_KEPT ||
         (req->Proof.Flags & RDCUST_HANDBACK) == 0));

#ifdef RDCU_IOTR
    if (a->TraceSubmit != 0) {
        cmd->TraceEngineDone = RdcuIoTrNow();
        RdcuIoTrSpan(RDCU_IOT_ENGINE, a->TraceSubmit, cmd->TraceEngineDone);
    }
#endif
#ifdef RDCU_IOS_PERF
    if (req->PerfTrack) {
        cmd->TraceUrbs = req->PerfRoute.Urbs;
        RdcuIoPerfAccumulate(&cmd->TraceSplit, &req->PerfRoute, cmd->TraceEngineDone);
    }
#endif
    if (kept) {
        cmd->Status = RDCUMS_S_KEPT;
        cmd->Proof = req->Proof;
        cmd->Proof.Flags &= ~RDCUST_HANDBACK;
    } else if (MuLeft(&cmd->Timing) == 0) {
        cmd->Proof = req->Proof;
        cmd->Status = (UCHAR)(RDCUUAS_SRB_STATUS(req->SrbStatus) == RDCUUAS_SRB_KEPT ?
                             RDCUMS_S_KEPT : RDCUMS_S_TIMEOUT);
    } else {
        MuAnswer(b, cmd);
        if (RDCUUAS_SRB_STATUS(req->SrbStatus) == RDCUUAS_SRB_ABORTED &&
            (cmd->Proof.Flags & (RDCUST_NEVER_STARTED | RDCUST_HANDBACK |
                                RDCUST_PROGRESS | RDCUST_UNCERTAIN)) ==
                               (RDCUST_NEVER_STARTED | RDCUST_HANDBACK)) {
            /* A hold withdrew this request before its command IU. */
            MuRefused(cmd, RDCUCL_E_BUSY);
        }
    }
    if (cmd->AsyncPrivate != NULL) {
        RDCUMS_XCMD answer = *cmd;
        RDCUMS_XDONE done = a->Done;
        void *context = a->Context;

        if (!kept && cmd->SharedData && cmd->Direction == RDCUMS_DIR_IN &&
            cmd->Data != NULL && cmd->DataLength != 0) {
            ULONG proved = 0;

            /* Only a successful data leg proves a prefix. Keep the
               side reserve leased through the clear, even on expiry. */
            if (cmd->ScsiStatus == UAS_SCSI_GOOD &&
                (cmd->Proof.Flags & (RDCUST_UNCERTAIN | RDCUST_NEVER_STARTED)) == 0 &&
                req->Transferred <= cmd->DataLength &&
                (cmd->Status == RDCUMS_S_SUCCESS ||
                 (cmd->Status == RDCUMS_XS_OVERRUN && cmd->Transferred < cmd->DataLength))) {
                proved = cmd->Transferred;
            }
            if (proved < cmd->DataLength) {
                RdcuClUtSet((UCHAR *)cmd->Data + proved, 0, cmd->DataLength - proved);
            }
        }
        /* The engine has ended its access to req. Snapshot the answer
           before returning storage, including for inline REQUEST SENSE. */
        answer.AsyncPrivate->Put(a, &answer.Timing, kept);
        done(&answer, context);
    } else {
        a->Done(cmd, a->Context);
        MuFreeCompleted(b, a);
    }
}

/* Deferred or work, no lock held. An accepted submit may already have
   completed if a lower submission refused it. */
void RdcuUasMuSubmit(void *Context, const RDCUMS_XCMD *Cmd,
                     RDCUMS_XDONE Done, void *DoneContext)
{
    RDCUUAS_MU *mu = (RDCUUAS_MU *)Context;
    RDCUMS_XCMD cmd = *Cmd;
    RDCUCL_INST *inst;
    RDCUCL_STATUS status;
    MU_BLK *b;
    MU_ASYNC *a;
#ifdef RDCU_IOTR
    RDCU_IOTICK prep = Cmd->TracePiece ? RdcuIoTrNow() : 0;
    RDCU_IOTICK submit;
#endif

    if (!cmd.Timed) {
        cmd.Status = RDCUMS_S_INVALID_REQUEST;
        cmd.Proof.Flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK;
        Done(&cmd, DoneContext);
        return;
    }
    b = MuPrepare(mu, &cmd, sizeof(MU_ASYNC));
    if (b == NULL) {
        cmd.Proof.Flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK;
        Done(&cmd, DoneContext);
        return;
    }
    a = (MU_ASYNC *)((UCHAR *)b - sizeof(*a));
    inst = mu->Enter(mu->Fe);
    if (inst == NULL) {
        status = RDCUCL_E_GONE;
    } else {
        a->Cmd = cmd;
        a->Done = Done;
        a->Context = DoneContext;
        b->Req.Context = a;
        b->Req.Complete = MuAsyncDone;
        b->Req.Flags |= RDCUUAS_RF_ASYNC_IOS;
#ifdef RDCU_IOTR
        submit = prep != 0 ? RdcuIoTrNow() : 0;
        a->TraceSubmit = submit;
#endif
#ifdef RDCU_IOS_PERF
        b->Req.PerfTrack = cmd.TraceDisk != 0 && submit != 0;
        b->Req.PerfRoute.Start = submit;
#endif
        status = RdcuUasSubmit(inst, &b->Req);
#ifdef RDCU_IOTR
        /* The engine can complete inline and free the bridge. Only the
           caller's stack copy and timestamps are still safe to read. */
        if (prep != 0 && submit >= prep) {
            RdcuIoTrSample(RDCU_IOT_PREP, cmd.TraceGather + submit - prep);
            RdcuIoTrSpan(RDCU_IOT_GAP, cmd.TracePreviousDone, submit);
        }
#endif
    }
    if (status != RDCUCL_OK) {
        /* Refusal leaves the bridge with the submitter. Acceptance
           leaves it with MuAsyncDone, even when that runs inline. */
        MuRefused(&cmd, status);
        cmd.Proof.Flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK;
        if (cmd.AsyncPrivate != NULL) {
            cmd.AsyncPrivate->Put(a, &cmd.Timing, FALSE);
        } else {
            RdcuClMemFree(a);
        }
        Done(&cmd, DoneContext);
    }
    if (inst != NULL) {
        mu->Leave(mu->Fe);
    }
}

/* Serialized unit work, no lock held. */
void RdcuUasMuCommand(void *Context, RDCUMS_XCMD *Cmd)
{
    RDCUUAS_MU *mu = (RDCUUAS_MU *)Context;
    RDCUCL_INST *inst;
    RDCUCL_STATUS s;
    RDCUCL_TOKEN tok;
    MU_BLK *b;
    ULONG w;
    ULONG left;
    LONG probeLeft;
    BOOLEAN expired;

    b = MuPrepare(mu, Cmd, 0);
    if (b == NULL) {
        return;
    }
    b->State = MU_WAITING;
    RdcuClEventInit(mu->Host, &b->Done, RDCUCL_EVENT_NOTIFICATION);

    /* counted in the host's calls across the submit alone (section 5) */
    inst = mu->Enter(mu->Fe);
    if (inst == NULL) {
        RdcuClMemFree(b);
        Cmd->Status = RDCUMS_S_NO_DEVICE;
        return;
    }
#ifdef RDCU_IOS_PERF
    b->Req.PerfTrack = Cmd->TraceDisk != 0;
    if (b->Req.PerfTrack) {
        b->Req.PerfRoute.Start = RdcuIoTrNow();
    }
#endif
    s = RdcuUasSubmit(inst, &b->Req);
    mu->Leave(mu->Fe);
    if (s != RDCUCL_OK) {
        RdcuClMemFree(b);
        MuRefused(Cmd, s);
        return;
    }
    for (;;) {
        left = Cmd->Timed ? MuLeft(&Cmd->Timing) : MU_WAIT_MS;
        if (Cmd->ProbeGeneration != 0) {
            probeLeft = RDCUST_LEFT(RdcuClClockMs(), Cmd->ProbeUntil);
            left = probeLeft > 0 ? (ULONG)probeLeft : 0;
        }
        if (left > MU_WAIT_MS) {
            left = MU_WAIT_MS;
        }
        w = left == 0 ? RDCUCL_WAIT_TIMED_OUT :
                       RdcuClEventWait(mu->Host, &b->Done, left);
        /* The side cutoff query takes the side lock. Read it before
           taking the bridge lock, then check the absolute clock there. */
        expired = (BOOLEAN)(Cmd->Timed && MuLeft(&Cmd->Timing) == 0);
        tok = RdcuClLock(mu->Host);
        expired = (BOOLEAN)(expired ||
            (Cmd->Timed && RDCUST_LEFT(RdcuClClockMs(), Cmd->Timing.DeadlineMs) <= 0) ||
            (Cmd->ProbeGeneration != 0 && RDCUST_LEFT(RdcuClClockMs(), Cmd->ProbeUntil) <= 0));
        if (b->State == MU_DONE) {
            RdcuClUnlock(mu->Host, tok);
#ifdef RDCU_IOS_PERF
            if (b->Req.PerfTrack) {
                Cmd->TraceUrbs = b->Req.PerfRoute.Urbs;
                Cmd->TraceEngineDone = b->PerfEnd;
                RdcuIoTrSpan(RDCU_IOT_ENGINE, b->Req.PerfRoute.Start, b->PerfEnd);
                RdcuIoPerfAccumulate(&Cmd->TraceSplit, &b->Req.PerfRoute, b->PerfEnd);
            }
#endif
            if (expired) {
                Cmd->Proof = b->Req.Proof;
                Cmd->Status = (UCHAR)(RDCUUAS_SRB_STATUS(b->Req.SrbStatus) == RDCUUAS_SRB_KEPT ?
                                     RDCUMS_S_KEPT : RDCUMS_S_TIMEOUT);
                MuFreeCompleted(b, b);
                return;
            }
            break;
        }
        if (expired && Cmd->ProbeGeneration != 0) {
            /* A probe can lose its waiter, never the outstanding DMA. */
            b->State = MU_ABANDONED;
            RdcuClUnlock(mu->Host, tok);
            Cmd->Status = RDCUMS_S_TIMEOUT;
            return;
        }
        if (expired) {
            b->Req.Timing.Hold(b->Req.Timing.Context);
            b->State = MU_ISOLATED;
            RdcuClUnlock(mu->Host, tok);
            Cmd->Status = RDCUMS_S_ISOLATED;
            return;
        }
        if (w == RDCUCL_WAIT_CANCELLED) {
            /* the engine still holds the command and its data: the block
               is the completion's, the data the unit core keeps */
            b->State = MU_ABANDONED;
            RdcuClUnlock(mu->Host, tok);
            Cmd->Status = (UCHAR)(Cmd->ProbeGeneration != 0 ? RDCUMS_S_NO_DEVICE : RDCUMS_S_KEPT);
            return;
        }
        RdcuClUnlock(mu->Host, tok);
    }
    MuAnswer(b, Cmd);
    MuFreeCompleted(b, b);
}
