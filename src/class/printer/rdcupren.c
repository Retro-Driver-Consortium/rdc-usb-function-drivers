/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Copyright (C) 2026 Yeo Kheng Meng
 *
 * rdcupren.c - the printer core's engine (rdcupren.h; design record 0040,
 * sections 3 and 9; roadmap task 11.1). DRAFT, as the contract is.
 *
 * Written over the contract's lower edge by the rules of usb-wdm-free's
 * usbprn.c, the WDM function driver it stands in the place of: the
 * configuration read whole and the alternate chosen by the pure part, each
 * pipe's transfer size asked as 16,384 bytes and again at the stack's
 * default when that fails for another reason than memory; GET_DEVICE_ID
 * with the interface and alternate in wIndex and again with the plain
 * interface, SOFT_RESET as 21h and again as 23h, the form that worked
 * kept; a write in transfers of RdcuPrChunk with GET_PORT_STATUS read every
 * 1,500 ms while a transfer waits, given up at the write's limit; a failed
 * transfer's pipe reset; the read on demand, none kept posted. Record
 * 0040, section 9, lists what differs and why. Each function states its
 * context in the contract's words; "lock" is the instance's.
 *
 *   The upward functions and the completions (deferred or work): take,
 *     submit, copy, cancel, end.
 *   Deferred: finds a write's status read due or a limit passed; cancels
 *     the transfer given up, wakes Work for the read.
 *   Work: the status reads, the pipe resets, a submission that had to wait
 *     for a status read or a cancel, the ends that follow them.
 *
 * A write or a read is ended exactly once, by the one context that owns
 * its next step: the completion of its transfer, Work for a step marked
 * for it, Submit when the layer below refuses, or Detach for what is left.
 * A context about to submit or cancel on a pipe counts itself in Starting
 * or Cancelling first, and one about to use a pipe's handle in work context
 * (a pipe reset, a cancel of the pipe) in Using; what closes or drains the
 * pipe, a device reset's ResetBegin included, waits for the three to reach
 * 0 (Settle). A cancel asked while the transfer is being submitted is made
 * by the submitting context once the layer below has accepted it
 * (CancelLate). An operation that ends while an upward function that waits
 * runs (Upcall) has its callback made by the next Work, never inside that
 * function.
 */

#include "rdcupren.h"

#ifndef NULL
#define NULL 0
#endif

/* A write's or a read's phase. */
#define PH_IDLE     0UL     /* none taken */
#define PH_XFER     1UL     /* its transfer is the layer below's, or a context is about to submit it */
#define PH_WORK     2UL     /* Work owes its next step: a pipe reset, a status read, a submission, its end */

typedef struct PrPipe {
    RDCUCL_INST    *Inst;
    RDCUCL_PIPE    *Handle;         /* NULL: not open */
    const UCHAR    *Endpoint;       /* its descriptor in the configuration; NULL no such pipe */
    ULONG           Size;           /* bytes of one transfer, stated at the open */
    UCHAR          *Buffer;         /* Size bytes, the core's own */
    BOOLEAN         Busy;           /* X is the layer below's, or about to be */
    BOOLEAN         Kept;           /* X stays the layer below's for the rest of the run */
    ULONG           Starting;       /* contexts about to submit X, or copying its data */
    ULONG           Cancelling;     /* contexts about to ask RdcuClXferCancel of X */
    ULONG           Using;          /* work contexts about to use Handle or using it */
    BOOLEAN         CancelLate;     /* a cancel asked while X was being submitted */
    RDCUCL_XFER     X;
} PR_PIPE;

typedef struct PrOp {
    ULONG           Phase;          /* PH_* */
    UCHAR          *Buf;            /* the caller's */
    ULONG           Len;
    ULONG           Done;           /* bytes moved */
    ULONG           Chunk;          /* bytes of the transfer in flight */
    ULONG           Limit;          /* ms from each submission; 0 none */
    ULONG           SubmitAt;
    ULONG           NextPoll;       /* a write's next status read */
    BOOLEAN         PollDue;        /* Deferred found it due: Work reads it */
    BOOLEAN         Polling;        /* Work reads it now */
    BOOLEAN         GiveUp;         /* the limit passed: the transfer cancelled */
    BOOLEAN         Cancel;         /* RdcuPrCancel */
    BOOLEAN         Next;           /* the next transfer is Work's to submit */
    BOOLEAN         Reset;          /* the pipe is Work's to reset first */
    RDCUCL_STATUS   Fail;           /* what Work ends it with */
} PR_OP;

struct RdcuClInst {
    RDCUCL_HOST    *Host;
    RDCUCL_DEV     *Dev;
    BOOLEAN         Stop;           /* Detach has begun */
    BOOLEAN         Gone;           /* the device has gone */
    BOOLEAN         GoneTold;
    BOOLEAN         Paused;         /* between Suspend and Resume */
    BOOLEAN         Resetting;      /* between ResetBegin and ResetEnd */
    BOOLEAN         AnyKept;
    BOOLEAN         Bound;
    BOOLEAN         StatusValid;
    BOOLEAN         ResetOther;     /* SOFT_RESET as 23h */
    BOOLEAN         IdPlain;        /* GET_DEVICE_ID with wIndex the plain interface */
    BOOLEAN         CtlBusy;        /* one class request or status read runs at a time */
    UCHAR           LastStatus;
    RDCUCL_STATUS   Broken;         /* a device reset that failed: the pipes closed */
    ULONG           WriteMs;
    ULONG           ReadMs;
    ULONG           MaxControl;     /* RDCUCL_Q_MAX_CONTROL; 0 not stated */
    ULONG           Calls;          /* callbacks running */
    ULONG           Upcall;         /* upward functions that wait, running */
    RDCUPR_DONE     OwedFn[2];      /* callbacks of the write [0] and the read [1] owed to Work */
    PVOID           OwedCtx[2];
    ULONG           OwedMoved[2];
    RDCUCL_STATUS   OwedStatus[2];
    RDCUPR_CALLBACKS Cb;
    RDCUPR_ALT      Alt;
    RDCUPR_INFO     Info;
    PR_PIPE         Out;
    PR_PIPE         In;
    PR_OP           W;
    PR_OP           R;
    UCHAR           Small[8];       /* a status byte's data stage */
    UCHAR           Id[RDCUPR_ID_MAX + 2];
};

/* A callback to make once the lock is let go. */
typedef struct PrTell {
    RDCUPR_DONE     Done;
    RDCUPR_GONE     Gone;
    PVOID           Context;
    ULONG           Moved;
    RDCUCL_STATUS   Status;
} PR_TELL;

static const RDCUCL_MATCH PrMatch[] = {
    { RDCUCL_MATCH_CLASS | RDCUCL_MATCH_SUBCLASS, 7, 1, 0, 0, 0, 0 }
};

static void OutDone(RDCUCL_XFER *x);
static void InDone(RDCUCL_XFER *x);
static void CancelXfer(RDCUCL_INST *inst, PR_PIPE *p);

/* Context: any; lock held or not. Never waits. */
static BOOLEAN Reached(ULONG now, ULONG when)
{
    return (BOOLEAN)((LONG)(now - when) >= 0);
}

/* Context: any; lock held or not. Never waits. */
static void Copy(UCHAR *to, const UCHAR *from, ULONG n)
{
    ULONG i;

    for (i = 0; i < n; i++)
        to[i] = from[i];
}

/* Context: any; lock held or not. Never waits. */
static void Clear(PR_OP *op)
{
    op->Phase = PH_IDLE;
    op->Buf = NULL;
    op->Len = 0;
    op->Done = 0;
    op->Chunk = 0;
    op->Limit = 0;
    op->SubmitAt = 0;
    op->NextPoll = 0;
    op->PollDue = FALSE;
    op->Polling = FALSE;
    op->GiveUp = FALSE;
    op->Cancel = FALSE;
    op->Next = FALSE;
    op->Reset = FALSE;
    op->Fail = RDCUCL_OK;
}

/* A millisecond's wait, for what ends by itself; short when the instance
   is being detached and a sleep is refused.
   Context: work; lock not held. May wait. */
static void Pause(RDCUCL_INST *inst)
{
    if (RdcuClSleep(inst->Host, 1) == RDCUCL_WAIT_CANCELLED)
        RdcuClStall(10);
}

/* Ends op with status, its bytes moved; the callback into *t, or, while
   an upward function that waits runs, owed to the next Work, which is
   woken (section 3.1: no callback inside one of the functions).
   Context: deferred, work; lock held. Never waits. */
static void End(RDCUCL_INST *inst, PR_OP *op, RDCUCL_STATUS status, PR_TELL *t)
{
    int k = op == &inst->W ? 0 : 1;

    t->Done = k == 0 ? inst->Cb.WriteDone : inst->Cb.ReadDone;
    t->Gone = NULL;
    t->Context = inst->Cb.Context;
    t->Moved = op->Done;
    t->Status = status;
    if (t->Done != NULL && inst->Upcall != 0) {
        inst->OwedFn[k] = t->Done;
        inst->OwedCtx[k] = t->Context;
        inst->OwedMoved[k] = t->Moved;
        inst->OwedStatus[k] = status;
        t->Done = NULL;
        RdcuClWakeWork(inst->Host);
    } else if (t->Done != NULL) {
        inst->Calls++;
    }
    Clear(op);
}

/* Makes the callbacks owed to Work.
   Context: work; lock not held. Never waits but by the callbacks. */
static void Deliver(RDCUCL_INST *inst)
{
    RDCUCL_TOKEN tok;
    RDCUPR_DONE fn;
    PVOID ctx;
    ULONG moved;
    RDCUCL_STATUS status;
    int k;

    for (k = 0; k < 2; k++) {
        tok = RdcuClLock(inst->Host);
        fn = inst->OwedFn[k];
        ctx = inst->OwedCtx[k];
        moved = inst->OwedMoved[k];
        status = inst->OwedStatus[k];
        inst->OwedFn[k] = NULL;
        if (fn != NULL)
            inst->Calls++;
        RdcuClUnlock(inst->Host, tok);
        if (fn == NULL)
            continue;
        fn(ctx, moved, status);
        tok = RdcuClLock(inst->Host);
        inst->Calls--;
        RdcuClUnlock(inst->Host, tok);
    }
}

/* Enters (in TRUE) or leaves an upward function that waits.
   Context: work; lock not held. Never waits. */
static void Upward(RDCUCL_INST *inst, BOOLEAN in)
{
    RDCUCL_TOKEN tok;

    tok = RdcuClLock(inst->Host);
    if (in)
        inst->Upcall++;
    else
        inst->Upcall--;
    RdcuClUnlock(inst->Host, tok);
}

/* The device has gone: Gone into *t, once, while callbacks are bound.
   Context: deferred, work; lock held. Never waits. */
static void TellGone(RDCUCL_INST *inst, PR_TELL *t)
{
    t->Done = NULL;
    t->Gone = NULL;
    if (!inst->Bound || inst->GoneTold || inst->Cb.Gone == NULL)
        return;
    inst->GoneTold = TRUE;
    t->Gone = inst->Cb.Gone;
    t->Context = inst->Cb.Context;
    inst->Calls++;
}

/* Makes the callback End or TellGone put in *t, if any.
   Context: deferred, work; lock not held. Never waits but by the callback. */
static void Tell(RDCUCL_INST *inst, PR_TELL *t)
{
    RDCUCL_TOKEN tok;

    if (t->Done == NULL && t->Gone == NULL)
        return;
    if (t->Done != NULL)
        t->Done(t->Context, t->Moved, t->Status);
    else
        t->Gone(t->Context);
    t->Done = NULL;
    t->Gone = NULL;
    tok = RdcuClLock(inst->Host);
    inst->Calls--;
    RdcuClUnlock(inst->Host, tok);
}

/* Why nothing may be submitted on p now; RDCUCL_OK when it may.
   Context: deferred, work; lock held. Never waits. */
static RDCUCL_STATUS Refusal(RDCUCL_INST *inst, PR_PIPE *p)
{
    if (inst->Stop || inst->Gone)
        return RDCUCL_E_GONE;
    if (p->Kept)
        return RDCUCL_E_KEPT;
    if (inst->Broken != RDCUCL_OK)
        return inst->Broken;
    if (inst->Paused)
        return RDCUCL_E_REFUSED;
    if (inst->Resetting || p->Handle == NULL)
        return RDCUCL_E_CANCELLED;
    return RDCUCL_OK;
}

/* Submits the next transfer of the write (write) or the read, the pipe's
   Starting already counted by the caller under the lock and given back
   here. first: the transfer RdcuPrWrite or RdcuPrRead begins with, whose
   refusal ends the operation with no callback (the caller answers the
   status); otherwise a refusal ends it by its callback. The write's bytes
   are copied into the pipe's buffer while Starting holds the pipe.
   Context: deferred, work; lock not held. Never waits. */
static RDCUCL_STATUS Submit(RDCUCL_INST *inst, BOOLEAN write, BOOLEAN first)
{
    PR_PIPE *p = write ? &inst->Out : &inst->In;
    PR_OP *op = write ? &inst->W : &inst->R;
    RDCUCL_TOKEN tok;
    RDCUCL_STATUS st;
    PR_TELL t;
    ULONG n = 0, timer;
    const UCHAR *from = NULL;
    BOOLEAN claimed = FALSE;

    BOOLEAN late = FALSE, wake;

    t.Done = NULL;
    t.Gone = NULL;
    tok = RdcuClLock(inst->Host);
    st = Refusal(inst, p);
    if (st == RDCUCL_OK && op->Cancel)
        st = RDCUCL_E_CANCELLED;
    if (st == RDCUCL_OK && p->Busy)
        st = RDCUCL_E_BUSY;
    if (st == RDCUCL_OK) {
        n = (ULONG)RdcuPrChunk((RDCUPR_U32)(op->Len - op->Done), (RDCUPR_U32)p->Size);
        p->Busy = TRUE;
        claimed = TRUE;
        op->Phase = PH_XFER;
        op->Chunk = n;
        op->Next = FALSE;
        op->PollDue = FALSE;
        /* the limit runs from each transfer's submission (usbprn.c 1030):
           one marked for the transfer before has no hold on this one */
        op->GiveUp = FALSE;
        op->SubmitAt = RdcuClClockMs();
        op->NextPoll = op->SubmitAt + RDCUPR_SLICE_MS;
        p->X.Pipe = p->Handle;
        p->X.Buffer = p->Buffer;
        p->X.Length = n;
        p->X.Flags = write ? 0UL : RDCUCL_XF_SHORT_OK;
        p->X.StreamId = 0;
        p->X.Packets = NULL;
        p->X.PacketCount = 0;
        p->X.StartFrame = 0;
        p->X.Complete = write ? OutDone : InDone;
        p->X.Context = p;
        timer = write ? RDCUPR_SLICE_MS : op->Limit;
        if (write && op->Limit != 0 && op->Limit < timer)
            timer = op->Limit;
        RdcuClTimerAt(inst->Host, timer);
        from = op->Buf + op->Done;
    }
    RdcuClUnlock(inst->Host, tok);
    if (st == RDCUCL_OK) {
        if (write)
            Copy(p->Buffer, from, n);
        st = RdcuClXferSubmit(&p->X);
    }
    tok = RdcuClLock(inst->Host);
    if (st != RDCUCL_OK) {
        if (claimed)
            p->Busy = FALSE;
        if (first)
            Clear(op);
        else
            End(inst, op, st, &t);
    } else if (p->CancelLate) {
        /* a cancel or a limit came while the transfer was on its way: made
           now that the layer below has it; Starting is let go after the
           count, so that no context submits on the pipe in between */
        p->Cancelling++;
        late = TRUE;
    }
    p->CancelLate = FALSE;
    p->Starting--;
    wake = (BOOLEAN)(!late && p->Starting == 0 && p->Cancelling == 0 &&
                     op->Phase == PH_WORK && op->Next);
    RdcuClUnlock(inst->Host, tok);
    Tell(inst, &t);
    if (late)
        CancelXfer(inst, p);
    if (wake)
        RdcuClWakeWork(inst->Host);
    return st;
}

/* Marks p's transfer for a cancel: TRUE when the caller is to make it now
   (Cancelling counted), FALSE when there is none to end yet or the
   submitting context makes it (CancelLate).
   Context: deferred, work; lock held. Never waits. */
static BOOLEAN AskCancel(PR_PIPE *p)
{
    if (!p->Busy || p->Kept)
        return FALSE;
    if (p->Starting != 0) {
        p->CancelLate = TRUE;
        return FALSE;
    }
    p->Cancelling++;
    return TRUE;
}

/* Asks the layer below to end p's transfer, the pipe's Cancelling already
   counted by the caller under the lock, the operation already marked
   (GiveUp or Cancel) so that no later transfer of it is the one ended.
   Context: deferred, work; lock not held. Never waits. */
static void CancelXfer(RDCUCL_INST *inst, PR_PIPE *p)
{
    RDCUCL_TOKEN tok;
    PR_OP *op = p == &inst->Out ? &inst->W : &inst->R;
    BOOLEAN wake;

    RdcuClXferCancel(&p->X);
    tok = RdcuClLock(inst->Host);
    p->Cancelling--;
    /* a submission that waited for this call is Work's */
    wake = (BOOLEAN)(p->Cancelling == 0 && p->Starting == 0 &&
                     op->Phase == PH_WORK && op->Next);
    RdcuClUnlock(inst->Host, tok);
    if (wake)
        RdcuClWakeWork(inst->Host);
}

/* Until no context is about to submit on p, copy its data, cancel its
   transfer or use its handle: what follows (a close, a drain, a device
   reset's invalidation of the handle) then misses none. Using is counted
   only by work contexts; a peer's work entry, which asks the device reset,
   never begins while this instance's is parked on a host with no thread
   (rdcuclfh.h, the executor), so the wait ends.
   Context: work; lock not held. May wait. */
static void Settle(RDCUCL_INST *inst, PR_PIPE *p)
{
    RDCUCL_TOKEN tok;
    ULONG n;

    for (;;) {
        tok = RdcuClLock(inst->Host);
        n = p->Starting + p->Cancelling + p->Using;
        RdcuClUnlock(inst->Host, tok);
        if (n == 0)
            return;
        Pause(inst);
    }
}

/* ------------------------------------------------------------------ */
/* The completions                                                    */
/* ------------------------------------------------------------------ */

/* A bulk OUT transfer's completion.
   Context: deferred; lock not held. Never waits. */
static void OutDone(RDCUCL_XFER *x)
{
    PR_PIPE *p = (PR_PIPE *)x->Context;
    RDCUCL_INST *inst = p->Inst;
    PR_OP *op = &inst->W;
    RDCUCL_STATUS st = x->Status;
    RDCUCL_TOKEN tok;
    PR_TELL t;
    ULONG moved = x->Actual;
    BOOLEAN next = FALSE, wake = FALSE;

    t.Done = NULL;
    t.Gone = NULL;
    tok = RdcuClLock(inst->Host);
    /* what the layer below reports moved, also for a failed transfer
       (usbprn.c UpWrite) */
    if (moved > op->Chunk)
        moved = st == RDCUCL_OK ? op->Chunk : 0;
    if (st == RDCUCL_E_KEPT) {
        p->Kept = TRUE;                     /* Busy stays: X is not ours */
        inst->AnyKept = TRUE;
        moved = 0;
    } else {
        p->Busy = FALSE;
    }
    op->Done += moved;
    op->Chunk = 0;
    if (st == RDCUCL_E_KEPT) {
        End(inst, op, st, &t);
    } else if (st == RDCUCL_OK && op->Done >= op->Len) {
        End(inst, op, RDCUCL_OK, &t);
    } else if (inst->Stop) {
        End(inst, op, RDCUCL_E_GONE, &t);
    } else if (st == RDCUCL_E_GONE) {
        inst->Gone = TRUE;
        End(inst, op, st, &t);
        wake = TRUE;                        /* Work tells Gone */
    } else if (op->Cancel) {
        End(inst, op, RDCUCL_E_CANCELLED, &t);
    } else if (inst->Paused || inst->Resetting) {
        End(inst, op, RDCUCL_E_CANCELLED, &t);
    } else if (op->GiveUp) {
        /* the limit passed: the status read, then the end, short */
        op->Phase = PH_WORK;
        op->Fail = RDCUCL_E_TIMEOUT;
        wake = TRUE;
    } else if (st == RDCUCL_OK) {
        if (op->Polling || p->Cancelling != 0 || p->Starting != 0) {
            /* the next transfer after the status read under way, or once
               no other context is submitting or cancelling on the pipe
               (a late cancel of the transfer before must not meet it) */
            op->Phase = PH_WORK;
            op->Next = TRUE;
            wake = op->Polling == FALSE;
        } else {
            p->Starting++;
            next = TRUE;
        }
    } else {
        /* the pipe reset, the status read, then the end, short */
        op->Phase = PH_WORK;
        op->Reset = TRUE;
        op->Fail = st;
        wake = TRUE;
    }
    RdcuClUnlock(inst->Host, tok);
    Tell(inst, &t);
    if (next)
        (void)Submit(inst, TRUE, FALSE);
    if (wake)
        RdcuClWakeWork(inst->Host);
}

/* A bulk IN transfer's completion. What came is copied to the caller's
   buffer while Starting holds the pipe, before the end.
   Context: deferred; lock not held. Never waits. */
static void InDone(RDCUCL_XFER *x)
{
    PR_PIPE *p = (PR_PIPE *)x->Context;
    RDCUCL_INST *inst = p->Inst;
    PR_OP *op = &inst->R;
    RDCUCL_STATUS st = x->Status, end = RDCUCL_OK;
    RDCUCL_TOKEN tok;
    PR_TELL t;
    /* Babble's bounded count does not prove any received bytes. */
    ULONG got = st == RDCUCL_E_BABBLE ? 0 : x->Actual;
    UCHAR *to = NULL;
    BOOLEAN wake = FALSE, ends = TRUE;

    t.Done = NULL;
    t.Gone = NULL;
    tok = RdcuClLock(inst->Host);
    if (got > op->Chunk)
        got = st == RDCUCL_OK ? op->Chunk : 0;
    op->Chunk = 0;
    if (st == RDCUCL_E_KEPT) {
        p->Kept = TRUE;
        inst->AnyKept = TRUE;
        got = 0;
        end = st;
    } else {
        p->Busy = FALSE;
        if (st == RDCUCL_OK) {
            end = RDCUCL_OK;
        } else if (inst->Stop) {
            end = RDCUCL_E_GONE;
        } else if (st == RDCUCL_E_GONE) {
            inst->Gone = TRUE;
            end = st;
            wake = TRUE;
        } else if (op->Cancel || inst->Paused || inst->Resetting) {
            end = RDCUCL_E_CANCELLED;
        } else if (op->GiveUp && st != RDCUCL_E_BABBLE) {
            end = RDCUCL_OK;                /* at the read's limit: what came */
        } else {
            /* the pipe reset, then the end with no bytes (usbprn.c UpRead) */
            op->Phase = PH_WORK;
            op->Reset = TRUE;
            op->Fail = st;
            got = 0;
            ends = FALSE;
            wake = TRUE;
        }
    }
    if (ends && got != 0) {
        to = op->Buf;
        p->Starting++;
    }
    RdcuClUnlock(inst->Host, tok);
    if (to != NULL) {
        Copy(to, p->Buffer, got);
        tok = RdcuClLock(inst->Host);
        p->Starting--;
    } else {
        tok = RdcuClLock(inst->Host);
    }
    if (ends) {
        op->Done = got;
        End(inst, op, end, &t);
    }
    RdcuClUnlock(inst->Host, tok);
    Tell(inst, &t);
    if (wake)
        RdcuClWakeWork(inst->Host);
}

/* ------------------------------------------------------------------ */
/* Class requests                                                     */
/* ------------------------------------------------------------------ */

/* The class requests and the status reads of Work run one at a time: they
   share the instance's Small and Id buffers, so none may own one while
   another runs (record 0040, section 3.1: a class request is never beside
   another of the instance's work entries). A caller that finds one running
   waits for it, as Work does. Context: work; lock not held. May wait. */
static void CtlWait(RDCUCL_INST *inst)
{
    RDCUCL_TOKEN tok;

    for (;;) {
        tok = RdcuClLock(inst->Host);
        if (!inst->CtlBusy) {
            inst->CtlBusy = TRUE;
            RdcuClUnlock(inst->Host, tok);
            return;
        }
        RdcuClUnlock(inst->Host, tok);
        Pause(inst);
    }
}

/* Lets the class request go, and wakes Work, which may wait for it.
   Context: work; lock not held. Never waits. */
static void CtlLeave(RDCUCL_INST *inst)
{
    RDCUCL_TOKEN tok;

    tok = RdcuClLock(inst->Host);
    inst->CtlBusy = FALSE;
    RdcuClUnlock(inst->Host, tok);
    RdcuClWakeWork(inst->Host);
}

/* One class request on endpoint 0 (printer class 1.1, 4.2), given up
   after RDCUPR_CTRL_MS. A short answer the layer below reports as
   RDCUCL_E_SHORT is taken with its bytes.
   Context: work; lock not held. May wait. */
static RDCUCL_STATUS Class(RDCUCL_INST *inst, UCHAR type, UCHAR request,
                           ULONG index, UCHAR *buf, ULONG len, ULONG *got)
{
    UCHAR setup[8];
    RDCUCL_STATUS st;
    ULONG n = 0;

    setup[0] = type;
    setup[1] = request;
    setup[2] = 0;
    setup[3] = 0;
    setup[4] = (UCHAR)index;
    setup[5] = (UCHAR)(index >> 8);
    setup[6] = (UCHAR)len;
    setup[7] = (UCHAR)(len >> 8);
    st = RdcuClDevControl(inst->Dev, setup, len != 0 ? (PVOID)buf : NULL, len,
                          RDCUPR_CTRL_MS, &n);
    if (st == RDCUCL_E_SHORT)
        st = RDCUCL_OK;
    if (n > len)
        n = len;
    if (got != NULL)
        *got = st == RDCUCL_OK ? n : 0;
    return st;
}

/* GET_PORT_STATUS: the byte kept as the latest.
   Context: work; lock not held. May wait. */
static RDCUCL_STATUS ReadStatus(RDCUCL_INST *inst, UCHAR *out)
{
    RDCUCL_TOKEN tok;
    RDCUCL_STATUS st;
    ULONG got = 0;

    CtlWait(inst);
    inst->Small[0] = 0;
    st = Class(inst, 0xA1, 1, inst->Alt.Interface, inst->Small, 1, &got);
    if (st == RDCUCL_OK && got < 1)
        st = RDCUCL_E_SHORT;
    if (st == RDCUCL_OK) {
        tok = RdcuClLock(inst->Host);
        inst->LastStatus = inst->Small[0];
        inst->StatusValid = TRUE;
        RdcuClUnlock(inst->Host, tok);
        if (out != NULL)
            *out = inst->Small[0];
    }
    CtlLeave(inst);
    return st;
}

/* GET_DEVICE_ID into inst->Id, at most cap bytes, cap 2 or more: wIndex
   the interface in its high byte and the alternate in its low (4.2.1);
   for an interface other than 0 a failure or an answer under 2 bytes is
   asked again with the plain interface number, which is then kept
   (usbprn.c UpReadId). The data stage is cut to RDCUCL_Q_MAX_CONTROL where
   the layer below states one; RdcuPrIdLength then clamps the id to what
   came (question 847).
   Context: work; lock not held. May wait. */
static RDCUCL_STATUS ReadId(RDCUCL_INST *inst, ULONG cap, ULONG *got)
{
    ULONG spec = ((ULONG)inst->Alt.Interface << 8) | inst->Alt.Alternate;
    RDCUCL_STATUS st = RDCUCL_E_PARAM;
    BOOLEAN done = FALSE;

    *got = 0;
    if (cap > RDCUPR_ID_MAX + 2)
        cap = RDCUPR_ID_MAX + 2;
    if (inst->MaxControl != 0 && cap > inst->MaxControl)
        cap = inst->MaxControl;
    if (cap < 2)
        return RDCUCL_E_PARAM;
    CtlWait(inst);
    if (!inst->IdPlain) {
        st = Class(inst, 0xA1, 0, spec, inst->Id, cap, got);
        if ((st == RDCUCL_OK && *got >= 2) || inst->Alt.Interface == 0) {
            st = st == RDCUCL_OK && *got < 2 ? RDCUCL_E_SHORT : st;
            done = TRUE;
        }
    }
    if (!done) {
        st = Class(inst, 0xA1, 0, inst->Alt.Interface, inst->Id, cap, got);
        if (st == RDCUCL_OK && *got >= 2) {
            inst->IdPlain = TRUE;
        } else {
            st = st == RDCUCL_OK ? RDCUCL_E_SHORT : st;
        }
    }
    CtlLeave(inst);
    return st;
}

/* ------------------------------------------------------------------ */
/* Work and Deferred                                                  */
/* ------------------------------------------------------------------ */

/* The next step of the write (write) or the read that Work owes: the
   status read due while the write's transfer waits; for one in PH_WORK
   the pipe reset, the next submission, or the status read and the end.
   Context: work; lock not held. May wait. */
static void WorkOp(RDCUCL_INST *inst, BOOLEAN write)
{
    PR_PIPE *p = write ? &inst->Out : &inst->In;
    PR_OP *op = write ? &inst->W : &inst->R;
    RDCUCL_TOKEN tok;
    RDCUCL_PIPE *handle;
    PR_TELL t;

    t.Done = NULL;
    t.Gone = NULL;
    tok = RdcuClLock(inst->Host);
    if (inst->Stop || inst->Paused || inst->Resetting) {
        RdcuClUnlock(inst->Host, tok);
        return;
    }
    if (op->Phase == PH_XFER && op->PollDue) {
        op->PollDue = FALSE;
        if (!op->Cancel && !op->GiveUp) {
            /* the printer still takes nothing: read why (usbprn.c UpWrite) */
            op->Polling = TRUE;
            RdcuClUnlock(inst->Host, tok);
            (void)ReadStatus(inst, NULL);
            tok = RdcuClLock(inst->Host);
            op->Polling = FALSE;
            if (op->Phase == PH_XFER) {
                op->NextPoll = RdcuClClockMs() + RDCUPR_SLICE_MS;
                RdcuClTimerAt(inst->Host, RDCUPR_SLICE_MS);
            }
        }
    }
    if (op->Phase != PH_WORK || inst->Resetting) {
        RdcuClUnlock(inst->Host, tok);
        return;
    }
    if (op->Reset) {
        op->Reset = FALSE;
        handle = p->Handle;
        if (handle != NULL)
            p->Using++;
        RdcuClUnlock(inst->Host, tok);
        if (handle != NULL)
            (void)RdcuClPipeReset(handle);
        tok = RdcuClLock(inst->Host);
        if (handle != NULL)
            p->Using--;
        if (op->Phase != PH_WORK) {
            RdcuClUnlock(inst->Host, tok);
            return;
        }
    }
    if (op->Next && !op->Cancel) {
        if (p->Cancelling != 0 || p->Starting != 0 || inst->Resetting) {
            /* CancelXfer, Submit or ResetEnd wakes Work again */
            RdcuClUnlock(inst->Host, tok);
            return;
        }
        p->Starting++;
        RdcuClUnlock(inst->Host, tok);
        (void)Submit(inst, write, FALSE);
        return;
    }
    if (write && !op->Cancel && !op->Next) {
        op->Polling = TRUE;
        RdcuClUnlock(inst->Host, tok);
        (void)ReadStatus(inst, NULL);
        tok = RdcuClLock(inst->Host);
        op->Polling = FALSE;
        if (op->Phase != PH_WORK) {
            RdcuClUnlock(inst->Host, tok);
            return;
        }
    }
    End(inst, op, op->Cancel ? RDCUCL_E_CANCELLED : op->Fail, &t);
    RdcuClUnlock(inst->Host, tok);
    Tell(inst, &t);
}

/* The work entry.
   Context: work; lock not held. May wait. */
static ULONG PrWork(RDCUCL_INST *inst, ULONG *not_before)
{
    RDCUCL_TOKEN tok;
    PR_TELL t;

    (void)not_before;
    Deliver(inst);
    WorkOp(inst, TRUE);
    WorkOp(inst, FALSE);
    tok = RdcuClLock(inst->Host);
    t.Done = NULL;
    t.Gone = NULL;
    if (inst->Gone && !inst->Stop)
        TellGone(inst, &t);
    RdcuClUnlock(inst->Host, tok);
    Tell(inst, &t);
    return RDCUCL_WORK_IDLE;
}

/* Keeps the earlier of two deadlines in *due.
   Context: any; lock held or not. Never waits. */
static void Earliest(BOOLEAN *have, ULONG *due, ULONG when)
{
    if (!*have || !Reached(when, *due))
        *due = when;
    *have = TRUE;
}

/* The deferred entry: a write's status read due, a limit passed.
   Context: deferred; lock not held. Never waits. */
static void PrDeferred(RDCUCL_INST *inst)
{
    RDCUCL_TOKEN tok;
    PR_OP *w = &inst->W, *r = &inst->R;
    ULONG now, due = 0;
    BOOLEAN have = FALSE, wake = FALSE, cw = FALSE, cr = FALSE;

    tok = RdcuClLock(inst->Host);
    now = RdcuClClockMs();
    if (!inst->Stop && w->Phase == PH_XFER && !w->GiveUp && !w->Cancel) {
        if (w->Limit != 0 && Reached(now, w->SubmitAt + w->Limit)) {
            w->GiveUp = TRUE;
            cw = AskCancel(&inst->Out);
        } else {
            if (!w->PollDue && !w->Polling && Reached(now, w->NextPoll)) {
                w->PollDue = TRUE;
                wake = TRUE;
            }
            if (!w->PollDue && !w->Polling)
                Earliest(&have, &due, w->NextPoll);
            if (w->Limit != 0)
                Earliest(&have, &due, w->SubmitAt + w->Limit);
        }
    }
    if (!inst->Stop && r->Phase == PH_XFER && !r->GiveUp && !r->Cancel) {
        if (Reached(now, r->SubmitAt + r->Limit)) {
            r->GiveUp = TRUE;
            cr = AskCancel(&inst->In);
        } else {
            Earliest(&have, &due, r->SubmitAt + r->Limit);
        }
    }
    if (have)
        RdcuClTimerAt(inst->Host, due - now);
    RdcuClUnlock(inst->Host, tok);
    if (cw)
        CancelXfer(inst, &inst->Out);
    if (cr)
        CancelXfer(inst, &inst->In);
    if (wake)
        RdcuClWakeWork(inst->Host);
}

/* ------------------------------------------------------------------ */
/* Pipes, attach and detach                                           */
/* ------------------------------------------------------------------ */

/* The endpoint addr's descriptor inside the interface descriptor at off,
   NULL when it has none. The pure part has checked every boundary of the
   alternate it chose.
   Context: any; lock held or not. Never waits. */
static const UCHAR *FindEndpoint(const RDCUCL_DEV_INFO *info, ULONG off, UCHAR addr)
{
    const UCHAR *b = info->Config;
    ULONG k;

    if (off + 2 > info->ConfigLength || b[off] < 2)
        return NULL;
    for (k = off + b[off]; k + 2 <= info->ConfigLength && b[k] >= 2; k += b[k]) {
        if (b[k + 1] == 4)
            break;
        if (b[k + 1] == 5 && b[k] >= 7 && k + 7 <= info->ConfigLength && b[k + 2] == addr)
            return b + k;
    }
    return NULL;
}

/* Selects the chosen alternate and opens each pipe at its Size. Alternate
   0 is the one the configuration left selected, and a device with one
   alternate may refuse SET_INTERFACE (USB 2.0 9.4.10), so it is not asked.
   A pipe whose transfer was kept is not opened again.
   Context: work; lock not held. May wait. */
static RDCUCL_STATUS OpenPipes(RDCUCL_INST *inst)
{
    RDCUCL_PIPE_CAPS caps;
    RDCUCL_STATUS st;
    RDCUCL_PIPE *handle;
    RDCUCL_TOKEN tok;
    PR_PIPE *p;
    int k;

    if (inst->Alt.Alternate != 0) {
        st = RdcuClIfSelect(inst->Dev, inst->Alt.Interface, inst->Alt.Alternate);
        if (st != RDCUCL_OK)
            return st;
    }
    for (k = 0; k < 2; k++) {
        p = k == 0 ? &inst->Out : &inst->In;
        if (p->Endpoint == NULL || p->Kept)
            continue;
        caps.Transfers = 1;
        caps.MaxLength = p->Size;
        caps.MaxPackets = 0;
        caps.Interval = 0;
        handle = NULL;
        st = RdcuClPipeOpen(inst->Dev, p->Endpoint, &caps, &handle);
        if (st != RDCUCL_OK)
            return st;
        tok = RdcuClLock(inst->Host);
        p->Handle = handle;
        RdcuClUnlock(inst->Host, tok);
    }
    return RDCUCL_OK;
}

/* Closes each pipe; its transfer, if any, completed by the close.
   Context: work; lock not held. May wait. */
static void ClosePipes(RDCUCL_INST *inst)
{
    RDCUCL_TOKEN tok;
    RDCUCL_PIPE *handle;
    PR_PIPE *p;
    int k;

    for (k = 0; k < 2; k++) {
        p = k == 0 ? &inst->Out : &inst->In;
        tok = RdcuClLock(inst->Host);
        handle = p->Handle;
        p->Handle = NULL;
        RdcuClUnlock(inst->Host, tok);
        Settle(inst, p);
        if (handle != NULL)
            (void)RdcuClPipeClose(handle);
    }
}

/* Gives back the instance's memory, but what a kept transfer holds: its
   pipe's buffer and the instance, which holds the transfer (rdcuclle.h,
   "Kept transfers").
   Context: work; lock not held. Never waits. */
static void FreeInst(RDCUCL_INST *inst)
{
    if (!inst->Out.Kept)
        RdcuClMemFree(inst->Out.Buffer);
    if (!inst->In.Kept)
        RdcuClMemFree(inst->In.Buffer);
    if (!inst->AnyKept)
        RdcuClMemFree(inst);
}

/* The size each pipe asks: want, cut to RDCUCL_Q_MAX_TRANSFER where the
   layer below states a smaller one.
   Context: any. Never waits. */
static ULONG SizeOf(RDCUCL_DEV *dev, ULONG want)
{
    ULONG most = 0;

    if (RdcuClDevQuery(dev, RDCUCL_Q_MAX_TRANSFER, &most) == RDCUCL_OK &&
        most != 0 && most < want)
        return most;
    return want;
}

/* The attach entry.
   Context: work; lock not held. May wait. */
/* Makes every interface descriptor in the configuration cfg of len bytes
   that is not of interface keep a class of 0FFh (vendor), so that no
   alternate of it is a printer's (USB 2.0, 9.6.5, table 9-12:
   bInterfaceNumber at offset 2, bInterfaceClass at 5). Stops at a
   malformed descriptor, which RdcuPrSelectAlt then refuses.
   Context: work; lock not held. Never waits. */
static void OnlyInterface(UCHAR *cfg, ULONG len, ULONG keep)
{
    ULONG off = 0;

    while (off + 2 <= len) {
        ULONG dlen = cfg[off];

        if (dlen < 2 || off + dlen > len)
            return;
        if (cfg[off + 1] == 4 && dlen >= 9 && cfg[off + 2] != keep)
            cfg[off + 5] = 0xFF;
        off += dlen;
    }
}

static RDCUCL_STATUS PrAttach(RDCUCL_HOST *host, RDCUCL_DEV *dev,
                              ULONG interface_number, RDCUCL_INST **out)
{
    RDCUCL_DEV_INFO info;
    RDCUCL_INST *inst;
    UCHAR *cfg;
    RDCUCL_STATUS st;
    ULONG got = 0, n, size;
    int r;

    if ((RdcuClVersion() >> 16) != RDCUCL_CONTRACT_MAJOR)
        return RDCUCL_E_NOT_SUPPLIED;
    st = RdcuClDevInfo(dev, &info);
    if (st != RDCUCL_OK)
        return st;
    inst = (RDCUCL_INST *)RdcuClMemAlloc(sizeof(*inst));
    if (inst == NULL)
        return RDCUCL_E_NOMEM;
    inst->Host = host;
    inst->Dev = dev;
    inst->Out.Inst = inst;
    inst->In.Inst = inst;
    Clear(&inst->W);
    Clear(&inst->R);

    /* the printer interface and alternate (usbprn.c UpStartDevice); one
       printer an instance, chosen among the alternates of the interface the
       host names only, so that a second printer interface of a device has an
       instance of its own (question 961, which replaces question 844's
       choice). RdcuPrSelectAlt ranks the printer interfaces of the whole
       configuration, so it is given a copy in which every other interface is
       no printer; the offsets it answers are the configuration's own. */
    st = RDCUCL_E_NOMEM;
    cfg = info.ConfigLength != 0 ? (UCHAR *)RdcuClMemAlloc(info.ConfigLength) : NULL;
    if (info.ConfigLength != 0 && cfg == NULL)
        goto fail;
    if (cfg != NULL) {
        Copy(cfg, info.Config, info.ConfigLength);
        OnlyInterface(cfg, info.ConfigLength, interface_number);
    }
    r = RdcuPrSelectAlt((const RDCUPR_U8 *)cfg, (RDCUPR_U32)info.ConfigLength,
                        RdcuPrQuirks((RDCUPR_U16)(info.Device[8] | (info.Device[9] << 8)),
                                     (RDCUPR_U16)(info.Device[10] | (info.Device[11] << 8))),
                        &inst->Alt);
    RdcuClMemFree(cfg);
    st = RDCUCL_E_PARAM;
    if (r <= 0 || inst->Alt.Interface != interface_number)
        goto fail;
    inst->Out.Endpoint = FindEndpoint(&info, (ULONG)inst->Alt.IfOffset, inst->Alt.OutEp);
    if (inst->Out.Endpoint == NULL)
        goto fail;
    if (inst->Alt.InEp != 0) {
        inst->In.Endpoint = FindEndpoint(&info, (ULONG)inst->Alt.IfOffset, inst->Alt.InEp);
        if (inst->In.Endpoint == NULL)
            goto fail;
    }
    if (RdcuClDevQuery(dev, RDCUCL_Q_MAX_CONTROL, &n) == RDCUCL_OK)
        inst->MaxControl = n;

    /* each pipe's transfer size asked as UP_XFER_WANT, and again at the
       stack's default when that fails for another reason than memory
       (question 846) */
    size = SizeOf(dev, RDCUPR_XFER_WANT);
    inst->Out.Size = size;
    inst->In.Size = size;
    st = OpenPipes(inst);
    if (st != RDCUCL_OK) {
        ClosePipes(inst);
        if (st == RDCUCL_E_NOMEM || st == RDCUCL_E_GONE)
            goto fail;
        size = SizeOf(dev, RDCUPR_XFER_DEFAULT);
        inst->Out.Size = size;
        inst->In.Size = size;
        st = OpenPipes(inst);
        if (st != RDCUCL_OK) {
            ClosePipes(inst);
            goto fail;
        }
    }
    st = RDCUCL_E_NOMEM;
    inst->Out.Buffer = (UCHAR *)RdcuClMemAlloc(inst->Out.Size);
    if (inst->Out.Buffer == NULL)
        goto close;
    if (inst->In.Endpoint != NULL) {
        inst->In.Buffer = (UCHAR *)RdcuClMemAlloc(inst->In.Size);
        if (inst->In.Buffer == NULL)
            goto close;
    } else {
        inst->In.Size = 0;
    }

    inst->Info.Vendor = (USHORT)(info.Device[8] | (info.Device[9] << 8));
    inst->Info.Product = (USHORT)(info.Device[10] | (info.Device[11] << 8));
    inst->Info.Interface = inst->Alt.Interface;
    inst->Info.Alternate = inst->Alt.Alternate;
    inst->Info.Protocol = inst->Alt.Protocol;
    inst->Info.OutSize = inst->Out.Size;
    inst->Info.InSize = inst->In.Size;

    /* the id for the description; a printer that does not answer still
       prints */
    if (ReadId(inst, RDCUPR_ID_MAX + 2, &got) == RDCUCL_OK) {
        n = (ULONG)RdcuPrIdLength((const RDCUPR_U8 *)inst->Id, (RDCUPR_U32)got);
        (void)RdcuPrIdDescribe((const char *)inst->Id + 2, (RDCUPR_U32)n,
                               inst->Info.Description, RDCUPR_DESC_MAX);
    }
    if (inst->Info.Description[0] == 0)
        (void)RdcuPrIdDescribe("", 0, inst->Info.Description, RDCUPR_DESC_MAX);
    (void)ReadStatus(inst, NULL);
    *out = inst;
    return RDCUCL_OK;

close:
    ClosePipes(inst);
fail:
    FreeInst(inst);
    return st;
}

/* Ends what is left: each write and read already taken ends once, by its
   callback, the transfer in flight cancelled by the close; Gone once while
   callbacks are bound; returns with no callback running.
   Context: work; lock not held. May wait. */
static void PrDetach(RDCUCL_INST *inst)
{
    RDCUCL_TOKEN tok;
    PR_TELL tw, tr, tg;
    ULONG calls;

    tw.Done = NULL;
    tw.Gone = NULL;
    tr.Done = NULL;
    tr.Gone = NULL;
    tok = RdcuClLock(inst->Host);
    inst->Stop = TRUE;
    RdcuClUnlock(inst->Host, tok);
    ClosePipes(inst);
    Deliver(inst);
    tok = RdcuClLock(inst->Host);
    if (inst->W.Phase != PH_IDLE)
        End(inst, &inst->W, RDCUCL_E_GONE, &tw);
    if (inst->R.Phase != PH_IDLE)
        End(inst, &inst->R, RDCUCL_E_GONE, &tr);
    TellGone(inst, &tg);
    RdcuClUnlock(inst->Host, tok);
    Tell(inst, &tw);
    Tell(inst, &tr);
    Tell(inst, &tg);
    for (;;) {
        tok = RdcuClLock(inst->Host);
        calls = inst->Calls;
        RdcuClUnlock(inst->Host, tok);
        if (calls == 0)
            break;
        Pause(inst);
    }
    FreeInst(inst);
}

/* ------------------------------------------------------------------ */
/* Device reset, suspend and resume                                   */
/* ------------------------------------------------------------------ */

/* The reset entries, inside RdcuClDevReset (a peer's, or the host's): the
   drains end what is in flight, as cancelled (question 848).
   Context: work; lock not held. May wait. */
static void PrResetBegin(RDCUCL_INST *inst)
{
    RDCUCL_TOKEN tok;

    tok = RdcuClLock(inst->Host);
    inst->Resetting = TRUE;
    inst->Out.Handle = NULL;            /* the layer below closes them */
    inst->In.Handle = NULL;
    RdcuClUnlock(inst->Host, tok);
    Settle(inst, &inst->Out);
    Settle(inst, &inst->In);
}

/* Context: work; lock not held. May wait. */
static RDCUCL_STATUS PrResetRestore(RDCUCL_INST *inst)
{
    return OpenPipes(inst);
}

/* Context: work; lock not held. May wait. */
static void PrResetEnd(RDCUCL_INST *inst, RDCUCL_STATUS result)
{
    RDCUCL_TOKEN tok;

    if (result != RDCUCL_OK)
        ClosePipes(inst);
    tok = RdcuClLock(inst->Host);
    inst->Resetting = FALSE;
    if (result == RDCUCL_E_GONE)
        inst->Gone = TRUE;
    else if (result != RDCUCL_OK)
        inst->Broken = result;
    RdcuClUnlock(inst->Host, tok);
    RdcuClWakeWork(inst->Host);
}

/* Every transfer ended when it returns, the write and the read taken
   ended as cancelled, and none taken until Resume (question 845): QUIET,
   but where a transfer is kept by the layer below, which the core cannot
   prove ended (rdcuclen.h; as the MIDI engine answers). Never KEEP.
   Context: work; lock not held. May wait. */
static ULONG PrSuspend(RDCUCL_INST *inst)
{
    RDCUCL_TOKEN tok;
    RDCUCL_PIPE *handle;
    PR_PIPE *p;
    PR_OP *op;
    PR_TELL t;
    RDCUCL_STATUS st;
    BOOLEAN reset, kept = FALSE;
    int k;

    tok = RdcuClLock(inst->Host);
    inst->Paused = TRUE;
    RdcuClUnlock(inst->Host, tok);
    for (k = 0; k < 2; k++) {
        p = k == 0 ? &inst->Out : &inst->In;
        op = k == 0 ? &inst->W : &inst->R;
        /* until the transfer in flight, if any, has completed (its
           completion ends the operation as cancelled): a cancel refused by
           a device reset's gate, or a handle a reset has taken, is waited
           out with Using let go, since ResetBegin waits for it, and the
           reset's own drain ends the transfer */
        for (;;) {
            Settle(inst, p);
            tok = RdcuClLock(inst->Host);
            if (!p->Busy || p->Kept) {
                RdcuClUnlock(inst->Host, tok);
                break;
            }
            handle = inst->Resetting ? NULL : p->Handle;
            if (handle != NULL)
                p->Using++;
            RdcuClUnlock(inst->Host, tok);
            st = handle != NULL ? RdcuClPipeCancel(handle) : RDCUCL_E_BUSY;
            tok = RdcuClLock(inst->Host);
            if (handle != NULL)
                p->Using--;
            RdcuClUnlock(inst->Host, tok);
            if (st == RDCUCL_E_KEPT)
                kept = TRUE;
            if (st != RDCUCL_OK && st != RDCUCL_E_KEPT)
                Pause(inst);
        }
        /* one Work owed a step: its pipe reset still made */
        Settle(inst, p);
        tok = RdcuClLock(inst->Host);
        reset = (BOOLEAN)(op->Phase == PH_WORK && op->Reset);
        handle = inst->Resetting ? NULL : p->Handle;
        if (reset && handle != NULL)
            p->Using++;
        RdcuClUnlock(inst->Host, tok);
        if (reset && handle != NULL)
            (void)RdcuClPipeReset(handle);
        t.Done = NULL;
        t.Gone = NULL;
        tok = RdcuClLock(inst->Host);
        if (reset && handle != NULL)
            p->Using--;
        /* what is left has no transfer in flight: Work owed it a step */
        if (op->Phase != PH_IDLE && !(p->Busy && !p->Kept))
            End(inst, op, RDCUCL_E_CANCELLED, &t);
        RdcuClUnlock(inst->Host, tok);
        Tell(inst, &t);
    }
    tok = RdcuClLock(inst->Host);
    if (inst->AnyKept)
        kept = TRUE;
    RdcuClUnlock(inst->Host, tok);
    return kept ? 0UL : RDCUCL_SUSPEND_QUIET;
}

/* As before whatever the hint: a device lost below shows by its transfers'
   ends and the host's detach (record 0033, question 649), as the MIDI and
   serial cores resume.
   Context: work; lock not held. Never waits. */
static RDCUCL_STATUS PrResume(RDCUCL_INST *inst, ULONG hint)
{
    RDCUCL_TOKEN tok;

    tok = RdcuClLock(inst->Host);
    inst->Paused = FALSE;
    RdcuClUnlock(inst->Host, tok);
    RdcuClWakeWork(inst->Host);
    (void)hint;
    return RDCUCL_OK;
}

/* ------------------------------------------------------------------ */
/* The upward interface                                               */
/* ------------------------------------------------------------------ */

/* Context: work, deferred; lock not held. Never waits (rdcupren.h). */
void RdcuPrGetInfo(RDCUCL_INST *inst, RDCUPR_INFO *info)
{
    RDCUCL_TOKEN tok;

    tok = RdcuClLock(inst->Host);
    *info = inst->Info;
    info->Flags = 0;
    if (inst->In.Endpoint != NULL)
        info->Flags |= RDCUPR_F_BIDI;
    if (inst->Alt.Protocol == RDCUPR_PROTO_1284_4)
        info->Flags |= RDCUPR_F_1284_4;
    if (inst->ResetOther)
        info->Flags |= RDCUPR_F_RESET_OTHER;
    if (inst->StatusValid)
        info->Flags |= RDCUPR_F_STATUS_VALID;
    RdcuClUnlock(inst->Host, tok);
}

/* Context: work, not inside a callback; lock not held. May wait
   (rdcupren.h). */
RDCUCL_STATUS RdcuPrBind(RDCUCL_INST *inst, const RDCUPR_CALLBACKS *cb)
{
    RDCUCL_TOKEN tok;
    ULONG calls;

    if (cb != NULL && (cb->Size != sizeof(RDCUPR_CALLBACKS) || cb->WriteDone == NULL ||
                       cb->ReadDone == NULL || cb->Gone == NULL))
        return RDCUCL_E_PARAM;
    tok = RdcuClLock(inst->Host);
    if (cb != NULL) {
        inst->Cb = *cb;
        inst->Bound = TRUE;
        RdcuClUnlock(inst->Host, tok);
        return RDCUCL_OK;
    }
    if (inst->W.Phase != PH_IDLE || inst->R.Phase != PH_IDLE ||
        inst->OwedFn[0] != NULL || inst->OwedFn[1] != NULL) {
        RdcuClUnlock(inst->Host, tok);
        return RDCUCL_E_BUSY;
    }
    inst->Bound = FALSE;
    inst->Cb.WriteDone = NULL;
    inst->Cb.ReadDone = NULL;
    inst->Cb.Gone = NULL;
    RdcuClUnlock(inst->Host, tok);
    for (;;) {
        tok = RdcuClLock(inst->Host);
        calls = inst->Calls;
        RdcuClUnlock(inst->Host, tok);
        if (calls == 0)
            return RDCUCL_OK;
        Pause(inst);
    }
}

/* Context: work, deferred; lock not held. Never waits (rdcupren.h). */
void RdcuPrSetTimeouts(RDCUCL_INST *inst, ULONG write_ms, ULONG read_ms)
{
    RDCUCL_TOKEN tok;

    tok = RdcuClLock(inst->Host);
    inst->WriteMs = write_ms;
    inst->ReadMs = read_ms;
    RdcuClUnlock(inst->Host, tok);
}

/* Takes a write (write) or a read and submits its first transfer, or
   leaves it to Work while a cancel is on its way or a reset runs.
   Context: work, deferred; lock not held. Never waits. */
static RDCUCL_STATUS Begin(RDCUCL_INST *inst, BOOLEAN write, UCHAR *buf, ULONG len)
{
    PR_PIPE *p = write ? &inst->Out : &inst->In;
    PR_OP *op = write ? &inst->W : &inst->R;
    RDCUCL_TOKEN tok;
    RDCUCL_STATUS st = RDCUCL_OK;

    if (buf == NULL || len == 0)
        return RDCUCL_E_PARAM;
    tok = RdcuClLock(inst->Host);
    if (!inst->Bound)
        st = RDCUCL_E_PARAM;
    else if (inst->Stop || inst->Gone)
        st = RDCUCL_E_GONE;
    else if (write && inst->Alt.Protocol == RDCUPR_PROTO_1284_4)
        st = RDCUPR_E_NO_DATA;
    else if (!write && p->Endpoint == NULL)
        st = RDCUPR_E_NO_IN;
    else if (op->Phase != PH_IDLE || inst->OwedFn[write ? 0 : 1] != NULL)
        st = RDCUCL_E_BUSY;
    else if (p->Kept)
        st = RDCUCL_E_KEPT;
    else if (inst->Broken != RDCUCL_OK)
        st = inst->Broken;
    else if (inst->Paused)
        st = RDCUCL_E_REFUSED;
    if (st != RDCUCL_OK) {
        RdcuClUnlock(inst->Host, tok);
        return st;
    }
    Clear(op);
    op->Buf = buf;
    op->Len = len;
    if (write)
        op->Limit = inst->WriteMs;
    else
        op->Limit = inst->ReadMs != 0 ? inst->ReadMs : RDCUPR_READ_MS;
    /* the timer's horizon (rdcuclsv.h), so that two deadlines compare */
    if (op->Limit > RDCUCL_TIMER_MAX)
        op->Limit = RDCUCL_TIMER_MAX;
    if (p->Cancelling != 0 || p->Starting != 0 || inst->Resetting || p->Busy) {
        op->Phase = PH_WORK;
        op->Next = TRUE;
        RdcuClUnlock(inst->Host, tok);
        RdcuClWakeWork(inst->Host);
        return RDCUCL_OK;
    }
    op->Phase = PH_XFER;
    p->Starting++;
    RdcuClUnlock(inst->Host, tok);
    return Submit(inst, write, TRUE);
}

/* Context: work, deferred; lock not held. Never waits (rdcupren.h). */
RDCUCL_STATUS RdcuPrWrite(RDCUCL_INST *inst, const UCHAR *buf, ULONG len)
{
    /* read only: the core copies from it, never into it */
    return Begin(inst, TRUE, (UCHAR *)buf, len);
}

/* Context: work, deferred; lock not held. Never waits (rdcupren.h). */
RDCUCL_STATUS RdcuPrRead(RDCUCL_INST *inst, UCHAR *buf, ULONG max)
{
    return Begin(inst, FALSE, buf, max);
}

/* Context: work, deferred; lock not held. Never waits (rdcupren.h). */
void RdcuPrCancel(RDCUCL_INST *inst, ULONG which)
{
    RDCUCL_TOKEN tok;
    PR_PIPE *p;
    PR_OP *op;
    BOOLEAN cancel[2], wake = FALSE;
    int k;

    tok = RdcuClLock(inst->Host);
    for (k = 0; k < 2; k++) {
        p = k == 0 ? &inst->Out : &inst->In;
        op = k == 0 ? &inst->W : &inst->R;
        cancel[k] = FALSE;
        if ((which & (k == 0 ? RDCUPR_WRITE : RDCUPR_READ)) == 0 ||
            op->Phase == PH_IDLE || op->Cancel)
            continue;
        op->Cancel = TRUE;
        if (op->Phase == PH_XFER) {
            cancel[k] = AskCancel(p);
        } else if (op->Phase == PH_WORK) {
            wake = TRUE;
        }
    }
    RdcuClUnlock(inst->Host, tok);
    if (cancel[0])
        CancelXfer(inst, &inst->Out);
    if (cancel[1])
        CancelXfer(inst, &inst->In);
    if (wake)
        RdcuClWakeWork(inst->Host);
}

/* Context: work; lock not held. May wait. */
static RDCUCL_STATUS DeviceId(RDCUCL_INST *inst, UCHAR *buf, ULONG cap, ULONG *got)
{
    RDCUCL_STATUS st;

    if (got != NULL)
        *got = 0;
    if (buf == NULL || got == NULL || cap < 2)
        return RDCUCL_E_PARAM;
    if (inst->Stop || inst->Gone)
        return RDCUCL_E_GONE;
    st = ReadId(inst, cap, got);
    if (st == RDCUCL_OK)
        Copy(buf, inst->Id, *got);
    else
        *got = 0;
    return st;
}

/* Context: work; lock not held. May wait. */
static RDCUCL_STATUS PortStatus(RDCUCL_INST *inst, UCHAR *status)
{
    if (status == NULL)
        return RDCUCL_E_PARAM;
    if (inst->Stop || inst->Gone)
        return RDCUCL_E_GONE;
    return ReadStatus(inst, status);
}

/* Context: work, deferred; lock not held. Never waits (rdcupren.h). */
BOOLEAN RdcuPrLastStatus(RDCUCL_INST *inst, UCHAR *status)
{
    RDCUCL_TOKEN tok;
    BOOLEAN valid;

    tok = RdcuClLock(inst->Host);
    valid = inst->StatusValid;
    if (valid && status != NULL)
        *status = inst->LastStatus;
    RdcuClUnlock(inst->Host, tok);
    return valid;
}

/* Context: work; lock not held. May wait. */
static RDCUCL_STATUS SoftReset(RDCUCL_INST *inst)
{
    RDCUCL_TOKEN tok;
    RDCUCL_STATUS st;

    if (inst->Stop || inst->Gone)
        return RDCUCL_E_GONE;
    CtlWait(inst);
    if (!inst->ResetOther) {
        st = Class(inst, 0x21, 2, inst->Alt.Interface, NULL, 0, NULL);
        if (st == RDCUCL_OK)
            goto done;
    }
    /* the printer class 1.0 code hosts should expect (4.2.3) */
    st = Class(inst, 0x23, 2, inst->Alt.Interface, NULL, 0, NULL);
    if (st == RDCUCL_OK) {
        tok = RdcuClLock(inst->Host);
        inst->ResetOther = TRUE;
        RdcuClUnlock(inst->Host, tok);
    }
done:
    CtlLeave(inst);
    return st;
}

/* The three class requests, as upward functions that wait: an operation
   that ends meanwhile, its transfer completed inside a wait of the layer
   below, has its callback made by the next Work (End).
   Context: work; lock not held. May wait (rdcupren.h). */
RDCUCL_STATUS RdcuPrDeviceId(RDCUCL_INST *inst, UCHAR *buf, ULONG cap, ULONG *got)
{
    RDCUCL_STATUS st;

    Upward(inst, TRUE);
    st = DeviceId(inst, buf, cap, got);
    Upward(inst, FALSE);
    return st;
}

/* Context: work; lock not held. May wait (rdcupren.h). */
RDCUCL_STATUS RdcuPrPortStatus(RDCUCL_INST *inst, UCHAR *status)
{
    RDCUCL_STATUS st;

    Upward(inst, TRUE);
    st = PortStatus(inst, status);
    Upward(inst, FALSE);
    return st;
}

/* Context: work; lock not held. May wait (rdcupren.h). */
RDCUCL_STATUS RdcuPrSoftReset(RDCUCL_INST *inst)
{
    RDCUCL_STATUS st;

    Upward(inst, TRUE);
    st = SoftReset(inst);
    Upward(inst, FALSE);
    return st;
}

const RDCUCL_CLASS RdcuPrClass = {
    RDCUCL_CONTRACT_VERSION, "printer",
    PrMatch, 1,
    NULL, 0,
    PrAttach, PrDetach, PrWork, PrDeferred,
    PrResetBegin, PrResetRestore, PrResetEnd,
    PrSuspend, PrResume
};
