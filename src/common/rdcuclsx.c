/*
 * rdcuclsx.c - the transfer waited for (rdcuclsx.h).
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "rdcuclsx.h"
#include "rdcuclut.h"

#define SX_PACKET_MAX   1024UL
#define SX_STALL_US     50UL
#define SX_WAIT_MS      20UL    /* one turn of the wait for a part that a reset drains */

void RdcuClSyncInit(RDCUCL_SYNC *ctx, RDCUCL_HOST *host, ULONG max_length)
{
    RdcuClUtSet(ctx, 0, sizeof(*ctx));
    ctx->Host = host;
    ctx->MaxLength = max_length;
    RdcuClEventInit(host, &ctx->Ev, RDCUCL_EVENT_NOTIFICATION);
}

/* Sets the event, then Done, and nothing else of the core's, both in one
   hold of the instance's lock (question 470): the waiter reads Done under
   that lock, so a wait that answered signalled finds Done set, and on one
   processor the waiter cannot run between the two writes and stall while
   this call waits for the processor. The waiter does not leave a part
   before it has read Done, so nothing of the context is used after the
   lock is let go, and a part's event is never set by an earlier part's
   completion. */
static void SxComplete(RDCUCL_XFER *x)
{
    RDCUCL_SYNC *ctx = (RDCUCL_SYNC *)x->Context;
    RDCUCL_HOST *host = ctx->Host;
    RDCUCL_TOKEN t;

    t = RdcuClLock(host);
    RdcuClEventSet(host, &ctx->Ev);
    ctx->Done = TRUE;
    RdcuClUnlock(host, t);
}

/* Done, read under the instance's lock (SxComplete). */
static BOOLEAN SxDone(RDCUCL_SYNC *ctx)
{
    RDCUCL_TOKEN t;
    BOOLEAN done;

    t = RdcuClLock(ctx->Host);
    done = ctx->Done;
    RdcuClUnlock(ctx->Host, t);
    return done;
}

/* One part: submitted, waited for, cancelled if its time passes or the
   instance is being detached. Returns with the part ended. */
static RDCUCL_STATUS SxPart(RDCUCL_SYNC *ctx, RDCUCL_PIPE *pipe, PVOID buffer,
                            ULONG length, ULONG flags, ULONG ms, BOOLEAN *submitted)
{
    RDCUCL_XFER *x = &ctx->X;
    RDCUCL_STATUS s;
    ULONG w;

    RdcuClUtSet(x, 0, sizeof(*x));
    x->Pipe = pipe;
    x->Buffer = buffer;
    x->Length = length;
    x->Flags = flags;
    x->Complete = SxComplete;
    x->Context = ctx;
    ctx->Done = FALSE;
    RdcuClEventReset(ctx->Host, &ctx->Ev);
#ifdef RDCU_IOS_PERF
    if (ctx->PerfRoute != NULL) {
        s = RdcuIoPerfSubmit(x, ctx->PerfRoute, ctx->PerfData);
    } else
#endif
    s = RdcuClXferSubmit(x);
    if (s != RDCUCL_OK) {
        return s;
    }
    if (submitted != NULL) {
        *submitted = TRUE;
    }
    w = RdcuClEventWait(ctx->Host, &ctx->Ev, ms);
    if (w == RDCUCL_WAIT_CANCELLED) {
        ctx->Detached = TRUE;
    }
    if (!SxDone(ctx)) {
        /* Not signalled: the part is cancelled, and RdcuClPipeCancel
           returns after the transfer has completed. Where it does not act
           (a device reset's gate, a pipe the reset has closed) the reset's
           own drain ends the transfer, on the executor the reset runs on:
           waited for by the host's wait, which lets that executor run
           (question 470). Once the waits answer cancelled they return at
           once, and the stall is what is left. */
        if (w != RDCUCL_WAIT_SIGNALLED) {
            (void)RdcuClPipeCancel(pipe);
        }
        while (!SxDone(ctx)) {
            if (RdcuClEventWait(ctx->Host, &ctx->Ev, SX_WAIT_MS) == RDCUCL_WAIT_CANCELLED) {
                ctx->Detached = TRUE;
                RdcuClStall(SX_STALL_US);
            }
        }
    }
    s = x->Status;
    if (s == RDCUCL_E_CANCELLED && w == RDCUCL_WAIT_TIMED_OUT) {
        return RDCUCL_E_TIMEOUT;
    }
    return s;
}

RDCUCL_STATUS RdcuClSyncTransferEx(RDCUCL_SYNC *ctx, RDCUCL_PIPE *pipe,
                                  PVOID buffer, ULONG length, ULONG flags,
                                  ULONG ms, ULONG *moved, BOOLEAN *submitted)
{
    RDCUCL_STATUS s = RDCUCL_OK;
    ULONG done = 0;
    ULONG part;

    *moved = 0;
    if (submitted != NULL) {
        *submitted = FALSE;
    }
    if (ctx->MaxLength == 0 || ctx->MaxLength % SX_PACKET_MAX != 0 ||
        (flags & ~(RDCUCL_XF_SHORT_OK | RDCUCL_XF_ZERO_PACKET)) != 0 ||
        (length != 0 && buffer == NULL)) {
        return RDCUCL_E_PARAM;
    }
    if (ctx->Kept) {
        return RDCUCL_E_KEPT;
    }
    if (ctx->Detached) {
        return RDCUCL_E_CANCELLED;
    }
    if (ctx->Busy) {
        return RDCUCL_E_BUSY;
    }
    ctx->Busy = TRUE;
    do {
        part = length - done;
        if (part > ctx->MaxLength) {
            part = ctx->MaxLength;
        }
        s = SxPart(ctx, pipe, buffer == NULL ? NULL : (UCHAR *)buffer + done, part,
                   done + part < length ? flags & ~RDCUCL_XF_ZERO_PACKET : flags, ms, submitted);
        if (s == RDCUCL_E_KEPT) {
            ctx->Kept = TRUE;
            break;
        }
        if (s != RDCUCL_OK && !ctx->Done) {
            break;          /* refused: nothing moved */
        }
        done += ctx->X.Actual;
        if (s != RDCUCL_OK || ctx->X.Actual < part) {
            break;
        }
        if (ctx->Detached && done < length) {
            s = RDCUCL_E_CANCELLED;     /* this part ended by itself; no other */
            break;
        }
    } while (done < length);
    ctx->Busy = FALSE;
    *moved = done;
    return s;
}

RDCUCL_STATUS RdcuClSyncTransfer(RDCUCL_SYNC *ctx, RDCUCL_PIPE *pipe,
                                 PVOID buffer, ULONG length, ULONG flags,
                                 ULONG ms, ULONG *moved)
{
    return RdcuClSyncTransferEx(ctx, pipe, buffer, length, flags, ms, moved, NULL);
}
