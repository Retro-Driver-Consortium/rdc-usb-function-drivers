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
#define RDCUMEM_FILL
#include "rdcumem.h"
#ifdef RDCUCL_LOG_E9
#include "rdcuclut.h"
#endif

/* The poll of a removable disk (section 2.6). */
#define IS_POLL_MS          1000UL
#define IS_PIECE_MS         90000UL
#define IS_ACTIVE_MS        20000UL
#define IS_WAKE_MS          55000UL
#define IS_CACHE_MS         60000UL
#define IS_ADMISSION_MS     2000UL

/* The largest transfer the side bounces. */
#define IS_BOUNCE_MAX       RDCUMS_IP_MAX_XFER
#define IS_LARGE_MAX        0x100000UL
#define IS_LARGE_BUDGET     0x400000UL
#define IS_RESERVE          2U

/* Follow the header with bridge-owned storage at the natural alignment
   of its pointers and the instrumented bridge's 64-bit timestamps. */
struct _IS_BRIDGE {
    IS_BRIDGE *Next;
    RDCUMS_IS_BLK *Owner;
    ULONG Bytes;
    ULONG Id;
    ULONG Attempt;
    int Retired;
};

/* SRB statuses the side answers itself (srb.h). */
#define IS_SRB_ERROR        0x04U
#define IS_SRB_INVALID      0x06U
#define IS_SRB_NO_DEVICE    0x08U

static const RDCUMS_IS_ENV *Env;
static RDCUMS_IS_REC *IsRecs;           /* under the side's lock */
static RDCUMS_IS_REC *IsIngressNext;    /* DPC's next unit, under the lock */
#define IS_ASYNC_SEND  1
#define IS_ASYNC_RETRY 2
#define IS_ASYNC_DONE  3
#define IS_ASYNC_BUSY_MS 10UL
#define IS_DPC_BATCH     8
/* Allow a late DPC this long before treating the timer expiry as lost. */
#define IS_WATCH_LATE_MS 1000L

static int IsAsyncDisk;
static volatile int IsDispatching; /* set under the side lock */
static long volatile IsAnswering; /* callbacks outside a calldown turn */
static RDCUMS_IS_BLK *IsAsyncHead;
static RDCUMS_IS_BLK *IsAsyncTail;
static int IsDiskRetry;                /* fixed before the first arrival */
static int IsWorkQueued;               /* under the side's lock */
static ULONG IsLargeBytes;            /* includes pinned and kept blocks, side lock */
static long IsKeptBlocks;               /* blocks kept for the session */
/* Selected before arrival. Timer stamps are optional and belong to the turn. */
static void (*IsTimer)(unsigned long DelayMs, RDCU_IOT_TIMER_STAMPS *Timer);
static RDCU_IOTICK IsTimerDue;          /* side lock held, zero when disarmed */
static void (*IsIngressTimer)(int Active);
static RDCUMS_IS_IO *IsIngressHead;     /* registered timed IOPs, side lock */
static RDCUMS_IS_IO *IsIngressTail;
static unsigned long IsTimingId;
static int IsRegistering;
static ULONG IsFenceSerial;    /* allocated under the side lock */
static IS_BRIDGE *IsBridgeGarbage;     /* clean retired blocks, freed in work */
static RDCUMS_IS_BLK *IsReserveGarbage; /* clean retired reserves, freed in work */
static RDCUMS_IS_BLK *IsHandbackHead;   /* pins to release in work, side lock */

#if defined(RDCU_IOTR) && defined(RDCUCL_LOG_E9)
static ULONG IsTraceRegistered, IsTraceSwept, IsTraceExpired, IsTraceWatchBudget;
#ifdef RDCU_IOS_PERF
#define IS_TRACE_ENABLED() RdcuIoPerfActive()
#else
#define IS_TRACE_ENABLED() 1
#endif
#endif

#ifdef RDCUCL_LOG_E9
static ULONG IsIngressSizes[6], IsIngressPieces[6];

/* IOR.H: IOR_xfer_count and logical SGD counts are in apparent sectors
   unless IORF_CHAR_COMMAND is set. Saturate a malformed count. */
static ULONG IsIngressBytes(ULONG Count, ULONG Block)
{
    return Count > 0xFFFFFFFFUL / Block ? 0xFFFFFFFFUL : Count * Block;
}

/* Registration owns the IOP. Snapshot diagnostics before publishing it. */
static unsigned int IsTraceIngress(RDCUMS_IS_IO *Io)
{
    ULONG block = (Io->Ior.Flags & RDCUMS_IP_F_CHAR) != 0 ? 1UL : Io->IngressBlock;
    ULONG bytes = IsIngressBytes(Io->Ior.Count, block);
    ULONG first[2] = { 0, 0 };
    ULONG n = 0, left = bytes;
    ULONG bound = 4096;
    unsigned int bucket = 0;

    if ((Io->Ior.Flags & RDCUMS_IP_F_SCATTER) != 0 && Io->Ior.Buffer != 0) {
        const RDCUMS_IP_SG *sg = (const RDCUMS_IP_SG *)Io->Ior.Buffer;

        while (left != 0 && n < 255 && sg[n].Count != 0) {
            ULONG span = IsIngressBytes(sg[n].Count, block);

            if (n < 2) {
                first[n] = span;
            }
            n++;
            left -= span < left ? span : left;
        }
    }
    while (bucket < 5 && bytes > bound) {
        bucket++;
        bound *= 2;
    }
    RdcuClUtLog(RDCUCL_UT_INFO,
        "iop%c %p %08lx %08lx %08lx%08lx %08lx%02lx %08lx%08lx %08lx%02lx%08lx\n",
        Io->Ior.Func == RDCUMS_IP_WRITE ? 'w' : 'r', Io->Iop, Io->TimingId, bytes,
        Io->Ior.StartHigh, Io->Ior.StartLow, Io->Ior.Flags, n, first[0], first[1],
        Io->IngressMax, (ULONG)Io->IngressSg, Io->IngressDemands);
    Io->IngressTraced = 1;
    return bucket;
}

static void IsTracePiece(RDCUMS_IS_IO *Io)
{
    if (Io->IngressTraced) {
        Io->IngressPieces++;
        RdcuClUtLog(RDCUCL_UT_INFO, "iopp %08lx %lu %lu %lu\n",
                    Io->TimingId, Io->IngressPieces, Io->Cur.Done, Io->PieceBytes);
    }
}

void RdcuMsIsTraceWindow(void)
{
    ULONG size[6], pieces[6], traffic = 0;
    unsigned int i;

    Env->Lock();
    for (i = 0; i < 6; i++) {
        traffic |= size[i] = IsIngressSizes[i];
        traffic |= pieces[i] = IsIngressPieces[i];
        IsIngressSizes[i] = IsIngressPieces[i] = 0;
    }
    Env->Unlock();
    if (traffic != 0) {
        RdcuClUtLog(RDCUCL_UT_INFO, "ioph bytes %lu %lu %lu %lu %lu %lu\n",
                    size[0], size[1], size[2], size[3], size[4], size[5]);
        RdcuClUtLog(RDCUCL_UT_INFO, "ioph pieces %lu %lu %lu %lu %lu %lu\n",
                    pieces[0], pieces[1], pieces[2], pieces[3], pieces[4], pieces[5]);
    }
}
#endif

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

void RdcuMsIsInit(const RDCUMS_IS_ENV *E, int DiskRetry)
{
    Env = E;
    IsRecs = 0;
    IsIngressNext = 0;
    IsKeptBlocks = 0;
    IsLargeBytes = 0;
    IsWorkQueued = 0;
    IsDiskRetry = DiskRetry;
    IsAsyncDisk = 0;
    IsDispatching = 0;
    IsAnswering = 0;
    IsAsyncHead = IsAsyncTail = 0;
    IsTimer = 0;
    IsTimerDue = 0;
    IsIngressTimer = 0;
    IsIngressHead = IsIngressTail = 0;
    IsTimingId = 0;
    IsRegistering = 0;
    IsHandbackHead = 0;
    IsBridgeGarbage = 0;
    IsReserveGarbage = 0;
}

/* Before arrival, lock not held. The legacy route has no timer. */
void RdcuMsIsEnableTiming(void (*Program)(unsigned long DelayMs, RDCU_IOT_TIMER_STAMPS *Timer))
{
    IsTimer = Program;
}

/* Before arrival. Program is called under the side lock. */
void RdcuMsIsEnableIngressTimer(void (*Program)(int Active))
{
#ifdef RDCU_IOS_PERF
    if (!RdcuIoPerfActive()) {
        return;
    }
#endif
    IsIngressTimer = Program;
}

static void IsUpdateIngressTimer(void)
{
    RDCUMS_IS_REC *r;

    if (IsIngressTimer != 0) {
        for (r = IsRecs; r != 0 && r->Closed; r = r->Next) {
        }
        IsIngressTimer(r != 0);
    }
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
    RdcuMemFill(p, 0, n);
}

/* A pointer's low 32 bits, for a trace line (the side runs on x86 alone;
   the host test may be built for amd64). */
static unsigned long IsWord(const void *P)
{
    const unsigned char *b = (const unsigned char *)&P;

    return (unsigned long)b[0] | ((unsigned long)b[1] << 8) | ((unsigned long)b[2] << 16) |
           ((unsigned long)b[3] << 24);
}

/* Any context, either lock state. A storm should leave room in the log ring. */
static int IsLogCount(unsigned long n)
{
    return n != 0 && (n <= 4UL || (n & (n - 1UL)) == 0);
}

/* DPC, work or IOS timeout event. The lock is held and the IOP is owned. */
static void IsRearm(RDCUMS_IS_IO *Io)
{
    Env->Rearm(Io->Iop);
    (void)Env->Inc(&Io->Rec->Counts.TimerRearms);
}

/* DISPATCH_LEVEL or below, the lock not held. Count before IOS reuses Io. */
static void IsCountAnswer(RDCUMS_IS_IO *Io)
{
    RDCUMS_IS_REC *r = Io->Rec;
    unsigned int st = Io->IorStatus;

    if (st == RDCUMS_IP_S_RETRIED) {
        (void)Env->Inc(&r->Counts.Recovered);
    } else if (st != RDCUMS_IP_S_SUCCESS) {
        if (st == RDCUMS_IP_S_TIME_OUT) {
            (void)Env->Inc(&r->Counts.Timeouts);
        }
        if (st < RDCUMS_IS_IOR_STATUSES && IsLogCount((unsigned long)Env->Inc(&r->Counts.Errors[st]))) {
            Env->Log("rdcumsis: unit %lu: IOP answered %02lx\n", r->Number, st);
        }
    } else if (Io->HasSrb && (Io->Answer.SrbStatus & 0x3FU) != RDCUMS_IS_SRB_SUCCESS) {
        if (IsLogCount((unsigned long)Env->Inc(&r->Counts.SrbErrors))) {
            Env->Log("rdcumsis: unit %lu: CD SRB answered %02lx\n", r->Number, Io->Answer.SrbStatus);
        }
    }
}

/* DISPATCH_LEVEL or below, side lock held. The worker can run after
   the transport or the last terminal callback drops its reference. */
static void IsQueueWork(void)
{
    if (!IsWorkQueued) {
        IsWorkQueued = 1;
        Env->QueueWork();
    }
}

/* The timed disk gate admits one default-size piece at a time. Larger
   requests keep the extra side block. The bridge target counts only
   headers with sense scratch, including a spare after retirement. */
static unsigned int IsSideTarget(const RDCUMS_IS_REC *r)
{
    return r->Info.IosBridgeHeader != 0 && r->BounceRoom <= IS_BOUNCE_MAX ? 1U : IS_RESERVE;
}

static unsigned int IsBridgeTarget(const RDCUMS_IS_REC *r)
{
    return r->BounceRoom <= IS_BOUNCE_MAX ? 2U : IS_RESERVE + 1U;
}

/* DISPATCH_LEVEL or below, the lock held. Queueing cannot wait for work. */
static void IsRefill(RDCUMS_IS_REC *r, int Ack)
{
    if (Ack) {
        r->AckRefill = 1;
    } else if (r->Blocks < IsSideTarget(r)) {
        r->Refill = 1;
    } else {
        return;
    }
    IsQueueWork();
}

/* Work allocation or after a free, without the side lock. Kept
   storage is never uncharged. */
static int IsCharge(ULONG bytes)
{
    Env->Lock();
    if (bytes > IS_LARGE_BUDGET - IsLargeBytes) {
        Env->Unlock();
        return 0;
    }
    IsLargeBytes += bytes;
    Env->Unlock();
    return 1;
}

static void IsUncharge(ULONG bytes)
{
    Env->Lock();
    IsLargeBytes -= bytes;
    Env->Unlock();
}

/* Work context, the lock not held. A header with zero data capacity
   is reserved for CD acknowledgements. */
static RDCUMS_IS_BLK *IsAllocBlock(RDCUMS_IS_REC *r, unsigned long Room)
{
    RDCUMS_IS_BLK *b;
    ULONG bytes;
    int charged = Room > IS_BOUNCE_MAX || (Room != 0 && r->Info.IosBridgeHeader != 0);
#if defined(RDCU_IOTR) && defined(RDCUCL_LOG_E9)
    RDCU_IOTICK allocStart = RdcuIoTrNow();
    ULONG held;
#endif

    if (Room > 0xFFFFFFFFUL - sizeof(*b)) {
        return 0;
    }
    bytes = (ULONG)sizeof(*b) + Room;
    if (charged && !IsCharge(bytes)) {
        return 0;
    }
    b = (RDCUMS_IS_BLK *)Env->Alloc(bytes);
#if defined(RDCU_IOTR) && defined(RDCUCL_LOG_E9)
    Env->Lock();
    held = r->Blocks;
    Env->Unlock();
    RdcuIoTrAlloc(1, allocStart, Room, bytes, b != 0, 0, 0, held);
#endif
    if (b == 0 && charged) {
        IsUncharge(bytes);
    }
    if (b != 0) {
        b->Record = r;
        b->DispatchClaim = 0;
        b->LadderClaims = 0;
        b->Launched = 0;
        b->DispatchClosed = 0;
        b->Refs = 1;
        b->ReturnKept = 0;
        b->ReserveRetired = 0;
        b->TransportKept = 0;
        b->HandbackNext = 0;
        b->Bridge = 0;
        b->BridgeWaiting = 0;
        b->BudgetCharged = charged;
        b->Room = Room;
    }
    return b;
}

/* DPC or work, lock not held. A kept block is never freed or uncharged. */
static void IsFreeBlock(RDCUMS_IS_BLK *b)
{
    ULONG room = b->Room;
    int charged = b->BudgetCharged;

    Env->Free(b);
    if (charged) {
        IsUncharge((ULONG)sizeof(*b) + room);
    }
}

/* A header with private REQUEST SENSE scratch must fit the budget. */
static int IsBridgeSize(const RDCUMS_IS_REC *r, ULONG *bytes)
{
    ULONG header = r->Info.IosBridgeHeader;

    if (header > IS_LARGE_BUDGET - sizeof(IS_BRIDGE)) {
        return 0;
    }
    *bytes = (ULONG)sizeof(IS_BRIDGE) + header;
    return 1;
}

/* Work, no side lock held. Each allocation retains the old bridge's
   nonpaged storage property. The HCD still supplies the DMA mappings. */
static IS_BRIDGE *IsAllocBridge(RDCUMS_IS_REC *r)
{
    ULONG bytes;
    IS_BRIDGE *p;
#if defined(RDCU_IOTR) && defined(RDCUCL_LOG_E9)
    RDCU_IOTICK start = RdcuIoTrNow();
    ULONG held;
#endif

    if (!IsBridgeSize(r, &bytes) || !IsCharge(bytes)) {
        return 0;
    }
    p = (IS_BRIDGE *)Env->Alloc(bytes);
#if defined(RDCU_IOTR) && defined(RDCUCL_LOG_E9)
    Env->Lock();
    held = r->BridgeBlocks;
    Env->Unlock();
    RdcuIoTrAlloc(0, start, 0, bytes, p != 0, 0, 0, held);
#endif
    if (p != 0) {
        p->Bytes = bytes;
        p->Retired = 0;
        p->Owner = 0;
    } else {
        IsUncharge(bytes);
    }
    return p;
}

/* Work, no side lock held. */
static void IsFreeBridge(IS_BRIDGE *p)
{
    ULONG bytes = p->Bytes;

    Env->Free(p);
    IsUncharge(bytes);
}

/* Side lock held. */
static void IsRefillBridge(RDCUMS_IS_REC *r)
{
    if (!r->Closed && r->BridgeBlocks < IsBridgeTarget(r)) {
        r->BridgeRefill = 1;
        IsQueueWork();
    }
}

static void IsDrop(PVOID Context);
static void IsRetireReserve(RDCUMS_IS_BLK *b);

/* Deferred or work, no lock held. The lease pins the side payload
   separately from the references used by the IOP and completion. */
static void *IsTakeBridge(void *Context, const RDCUST_TIMING *Timing)
{
    RDCUMS_IS_BLK *b = (RDCUMS_IS_BLK *)Context;
    RDCUMS_IS_REC *r = b->Record;
    IS_BRIDGE *p = 0;

    Env->Lock();
    if (!r->Closed && !r->Draining && !b->DispatchClosed && b->Bridge == 0) {
        p = r->FreeBridge;
        if (p != 0) {
            r->FreeBridge = p->Next;
            p->Owner = b;
            p->Id = Timing->Id;
            p->Attempt = Timing->Attempt;
            b->Bridge = p;
            (void)Env->Inc(&b->Refs);
        }
    }
    Env->Unlock();
    return p != 0 ? (void *)(p + 1) : 0;
}

/* Deferred or work, no lock held. Retired storage never goes on a
   reusable list. The garbage list needs no reference to the unit. */
static void IsPutBridge(void *Memory, const RDCUST_TIMING *Timing, BOOLEAN Kept)
{
    IS_BRIDGE *p = (IS_BRIDGE *)Memory - 1;
    RDCUMS_IS_BLK *b;
    RDCUMS_IS_REC *r;
    int kick = 0;

    Env->Lock();
    b = p->Owner;
    if (b == 0 || p->Id != Timing->Id || p->Attempt != Timing->Attempt) {
        Env->Unlock();
        return;
    }
    r = b->Record;
    b->Bridge = 0;
    if (Kept) {
        b->TransportKept = 1;
        IsRetireReserve(b);
    }
    p->Owner = 0;
    if (!p->Retired && (Kept || r->Closed)) {
        r->BridgeBlocks--;
    }
    if (Kept) {
        (void)Env->Inc(&IsKeptBlocks);
        (void)Env->Inc(&r->Counts.KeptBlocks);
        IsRefillBridge(r);
    } else if (p->Retired || r->Closed) {
        p->Next = IsBridgeGarbage;
        IsBridgeGarbage = p;
        if (p->Retired) {
            IsRefillBridge(r);
        }
        IsQueueWork();
    } else {
        kick = r->FreeBridge == 0 && !IsDispatching;
        p->Next = r->FreeBridge;
        r->FreeBridge = p;
    }
    Env->Unlock();
    IsDrop(b);
    if (kick) {
        Env->Kick();
    }
}

static const RDCUMS_PRIVATE IsBridgeOps = { IsTakeBridge, IsPutBridge };

/* DPC or work, the lock held. The record stays until even an orphan returns. */
static void IsBorrow(RDCUMS_IS_REC *r, RDCUMS_IS_IO *Io)
{
    RDCUMS_IS_BLK *b = r->FreeBlocks;

    r->FreeBlocks = b->Next;
    r->InUse++;
    b->Io = Io;
    Io->Blk = b;
}

/* DISPATCH_LEVEL or below, takes the lock. A kept block stays with
   the lower layer. */
static void IsRecycle(RDCUMS_IS_BLK *b, int Kept)
{
    RDCUMS_IS_REC *r = b->Record;
    int closed;
    int kick;
    int surplus = 0;
    int release;

    Env->Lock();
    Kept |= b->TransportKept;
    closed = r->Closed;
    kick = closed || r->WaitHead != 0;
    b->Refs = 1;
    b->DispatchClaim = 0;
    b->LadderClaims = 0;
    b->Launched = 0;
    b->DispatchClosed = 0;
    if (Kept) {
        (void)Env->Inc(&r->Counts.KeptBlocks);
    }
    if (b->Room == 0) {
        r->AckInUse--;
        if (!b->ReserveRetired) {
            r->AckBusy = 0;
        }
        b->ReserveRetired = 0;
        if (!closed && !r->AckBusy && r->AckBlock == 0) {
            if (Kept) {
                IsRefill(r, 1);
            } else {
                r->AckBlock = b;
                r->AckRefill = 0;
            }
        } else if (!closed) {
            surplus = 1;
        }
    } else {
        r->InUse--;
        if (b->ReserveRetired) {
            b->ReserveRetired = 0;
            if (!closed && !Kept && r->Info.IosBridgeHeader == 0 &&
                r->Blocks < IsSideTarget(r)) {
                r->Blocks++;
                b->Next = r->FreeBlocks;
                r->FreeBlocks = b;
            } else {
                surplus = 1;
            }
        } else if (closed || Kept) {
            r->Blocks--;
            if (Kept && !closed) {
                IsRefill(r, 0);
            }
        } else {
            b->Next = r->FreeBlocks;
            r->FreeBlocks = b;
        }
    }
    if (!closed && r->FenceGen != 0) {
        r->FenceUnsafe |= Kept;
        IsQueueWork();
    }
    release = (closed || surplus) && !Kept;
    if (release && r->Info.IosBridgeHeader != 0) {
        /* Uncharge the isolated payload before work tries to replace it. */
        b->Next = IsReserveGarbage;
        IsReserveGarbage = b;
        if (!closed) {
            IsRefill(r, 0);
        }
        IsQueueWork();
        release = 0;
    }
    Env->Unlock();
    if (release) {
        IsFreeBlock(b);
    }
    if (kick) {
        Env->Kick();
    }
}

/* Deferred or work, side lock not held. The notice and unit worker
   can finish in either order without reusing a still-referenced block. */
static void IsDrop(PVOID Context)
{
    RDCUMS_IS_BLK *b = (RDCUMS_IS_BLK *)Context;

    if (Env->Dec(&b->Refs) == 0) {
        IsRecycle(b, b->ReturnKept);
    }
}

/* Deferred or work, side lock not held. Record true KEPT before
   transferring the unit's reference to the last owner. */
#ifdef RDCU_IOS_PERF
static void IsPerfDone(RDCUMS_IS_BLK *b)
{
    if (b->Req.TraceDisk != 0) {
        RdcuIoPerfPieceDone(b->Req.TraceDisk == 2, b->Req.TraceUrbs, &b->Req.TraceSplit);
        b->Req.TraceDisk = 0;
    }
}
#endif

static void IsReturn(RDCUMS_IS_BLK *b, int Kept)
{
#ifdef RDCU_IOS_PERF
    IsPerfDone(b);
#endif
    b->ReturnKept = Kept;
    IsDrop(b);
}

static int IsStopped(const RDCUMS_IS_REC *r)
{
    return r->Closed || r->Draining;
}

/* Deferred or work, with or without the engine lock. The worker has
   one launch claimant, and the watchdog has one unsent claimant.
   Interlocked increment gives exactly one the initial claim. */
static BOOLEAN IsTryDispatch(PVOID Context)
{
    RDCUMS_IS_BLK *b = (RDCUMS_IS_BLK *)Context;

    if (b->DispatchClosed != 0 || IsStopped(b->Record) ||
        RDCUST_LEFT(Env->Now(), b->Req.Timing.DeadlineMs) <
            (LONG)(RDCUST_RESERVE(&b->Req.Timing) + RDCUST_MIN_ACTIVE_MS)) {
        return FALSE;
    }
    if (b->Launched == 0) {
        if (Env->Inc(&b->DispatchClaim) != 1) {
            return FALSE;
        }
        b->Launched = 1;
    }
    return (BOOLEAN)(b->DispatchClosed == 0 && !IsStopped(b->Record));
}

/* Deferred or work, with or without the engine lock. Only the
   current IOP's recovery turn changes the nonzero claim. */
static BOOLEAN IsLadderSpent(PVOID Context)
{
    RDCUMS_IS_BLK *b = (RDCUMS_IS_BLK *)Context;

    return (BOOLEAN)(*(volatile long *)&b->LadderClaims != 0);
}

/* Work, engine lock may be held. All pieces and replays keep the
   same private block until the IOP has been answered. */
static BOOLEAN IsClaimLadder(PVOID Context)
{
    RDCUMS_IS_BLK *b = (RDCUMS_IS_BLK *)Context;

    return (BOOLEAN)(Env->Inc(&b->LadderClaims) == 1);
}

/* Deferred or work, any engine lock state. A still-owned request pins
   its block while the engine takes this interlocked notice reference. */
static void IsHold(PVOID Context)
{
    RDCUMS_IS_BLK *b = (RDCUMS_IS_BLK *)Context;

    (void)Env->Inc(&b->Refs);
}

/* Deferred or work, no engine or bridge lock held. Use the current block link under
   the side lock so a stale event cannot act on a recycled IOP. */
static void IsPortCutoff(PVOID Context, ULONG Id, ULONG Attempt, ULONG Until)
{
    RDCUMS_IS_BLK *b = (RDCUMS_IS_BLK *)Context;
    RDCUMS_IS_IO *io;
    int kick = 0;
    unsigned long id = 0;

    Env->Lock();
    io = b->Io;
    if (io != 0 && io->TimingId == Id && io->Attempt == Attempt &&
        (!io->PortWait || RDCUST_LEFT(Until, io->PortUntil) > 0)) {
        io->PortWait = 1;
        io->PortUntil = Until;
        id = io->TimingId;
        kick = 1;
    }
    Env->Unlock();
    if (kick) {
        Env->Log("rdcumsis: IOP %lu recovery cutoff %lu ms\n", id, Until);
        Env->Kick();
    }
}

/* Deferred or work, no side lock held. Consult the live private
   link so either bridge route respects a published port cutoff. */
static ULONG IsBridgeLeft(PVOID Context, ULONG Now)
{
    RDCUMS_IS_BLK *b = (RDCUMS_IS_BLK *)Context;
    RDCUMS_IS_IO *io;
    LONG left;

    Env->Lock();
    io = b->Io;
    if (io == 0 && b->Room != 0) {
        left = 0;
    } else {
        left = RDCUST_LEFT(Now, b->Req.Timing.DeadlineMs);
        if (io != 0 && io->PortWait && RDCUST_LEFT(io->PortUntil, b->Req.Timing.DeadlineMs) > 0) {
            left = RDCUST_LEFT(Now, io->PortUntil);
        }
    }
    Env->Unlock();
    return left > 0 ? (ULONG)left : 0UL;
}

/* Deferred or work, no engine or bridge lock held. Separate the late
   notice from IOP completion and leave retirement to passive work. */
static void IsHandback(PVOID Context, ULONG Flags)
{
    RDCUMS_IS_BLK *b = (RDCUMS_IS_BLK *)Context;

    Env->Lock();
    IsHold(b);
    if ((Flags & RDCUST_HANDBACK) == 0) {
        b->TransportKept = 1;
    }
    b->HandbackNext = IsHandbackHead;
    IsHandbackHead = b;
    if (!IsWorkQueued) {
        IsWorkQueued = 1;
        Env->QueueWork();
    }
    Env->Unlock();
}

/* ------------------------------------------------------------------ */
/* Answers                                                            */
/* ------------------------------------------------------------------ */

static void IsRegrantWake(RDCUMS_IS_IO *Io);

/* An IOR status, and for an SRB the SRB status beside it. */
static void IsSetStatus(RDCUMS_IS_IO *Io, unsigned int Status)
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
}

/* Initialization, before the first arrival. Only NTKERN UAS opts in. */
void RdcuMsIsEnableAsyncDisk(void)
{
    IsAsyncDisk = 1;
}

/* Side lock held. The queue owns the private block independently of
   the watchdog's live IOP link. A due time of now needs a calldown kick. */
static void IsAsyncQueue(RDCUMS_IS_BLK *b, int Action, unsigned long Due)
{
    b->AsyncAction = Action;
    b->AsyncDue = Due;
    b->AsyncNext = 0;
    if (IsAsyncTail == 0) {
        IsAsyncHead = b;
    } else {
        IsAsyncTail->AsyncNext = b;
    }
    IsAsyncTail = b;
}

/* Engine deferred or work context, no lock held. Only a calldown turn
   consumes the result and can call the I/O Supervisor. Nothing of b is
   read after the unlock: the turn below may recycle it. */
static void IsAsyncComplete(RDCUMS_REQ *Done)
{
    RDCUMS_IS_BLK *b = (RDCUMS_IS_BLK *)Done->Context;
    int kick;

    Env->Lock();
#ifdef RDCU_IOTR
    b->TraceDone = RdcuIoTrNow();
    RdcuIoTrSpan(RDCU_IOT_HANDOFF, Done->TraceEngineDone, b->TraceDone);
#endif
    IsAsyncQueue(b, IS_ASYNC_DONE, Env->Now());
    kick = !IsDispatching;
    Env->Unlock();
    /* An idle side runs the turn in the completion's DPC, as a queued
       calldown would (section 17); otherwise the wake is published. */
    if (kick && (Env->Inline == 0 || !Env->Inline())) {
        Env->Kick();
    }
}

#ifdef RDCU_IOTR
static void IsTraceWaitEnd(RDCUMS_IS_IO *io)
{
    RDCU_IOTICK end;

    if (io->TraceWaiting != 0) {
        end = RdcuIoTrNow();
        RdcuIoTrSpan(RDCU_IOT_RESERVE, io->TraceWaiting, end);
        if (io->TraceRefill) {
            RdcuIoTrSpan(RDCU_IOT_REFILL, io->TraceWaiting, end);
        }
        io->TraceWaiting = 0;
    }
}
#endif

/* The IOP's answer written and its callback called; then, outside the IOP,
   the CHANGED it carried published (section 2.6) and its count lowered.
   Nothing of Io is read after Done: the IOP is the I/O Supervisor's
   again. Any context; the lock not held. */
static void IsFinish(RDCUMS_IS_IO *Io)
{
    RDCUMS_IS_REC *r = Io->Rec;
    unsigned long seq = Io->ToldSeq;
    unsigned long gen = Io->ToldGen;
    unsigned long id = Io->TimingId;
    unsigned long wake = 0;
    int outsideTurn;
#if !defined(RDCUCL_LOG_E9)
    int abnormal = 0;
#endif

    if (id != 0) {
        Env->Lock();
#if !defined(RDCUCL_LOG_E9)
        abnormal = IsStopped(r) || r->FenceGen != 0 || Io->PortWait;
#endif
        IsRegrantWake(Io);
        wake = Io->WakeGeneration;
        if (Io->Blk != 0) {
            Io->Blk->Io = 0;
        }
        Env->Unlock();
    }
    if (Io->Blk != 0) {
        IsReturn(Io->Blk, 0);
        Io->Blk = 0;
    }
    if (Io->IorStatus == RDCUMS_IP_S_SUCCESS && Io->Recovered) {
        Io->IorStatus = RDCUMS_IP_S_RETRIED;
    }
    if (IsStopped(r) &&
        (id == 0 || Io->IorStatus != RDCUMS_IP_S_TIME_OUT)) {
        IsSetStatus(Io, RDCUMS_IP_S_NO_DEVICE);
        seq = 0;
        if (r->Draining) {
            (void)Env->Inc(&r->DrainAnswers);
        }
    }
    IsCountAnswer(Io);
#ifdef RDCUCL_LOG_E9
    if (Io->IngressTraced) {
        unsigned long n = Io->IngressPieces;
        unsigned int bucket = n <= 2 ? (unsigned int)n : n <= 4 ? 3 : n <= 8 ? 4 : 5;

        Env->Lock();
        IsIngressPieces[bucket]++;
        Env->Unlock();
    }
#endif
#ifdef RDCU_IOTR
    if (Io->TraceAccepted != 0) {
        IsTraceWaitEnd(Io);
        RdcuIoTrIop(-1);
        r->TraceCbStart = RdcuIoTrNow();
    }
#endif
    if (id != 0) {
        unsigned long age = Env->Now() - Io->AcceptedMs;

#if !defined(RDCUCL_LOG_E9)
        if (age >= 1000UL || Io->IorStatus != RDCUMS_IP_S_SUCCESS ||
            (Io->HasSrb && (Io->Answer.SrbStatus & 0x3FU) != RDCUMS_IS_SRB_SUCCESS) ||
            abnormal)
#endif
        {
            Env->Log("rdcumsis: IOP %lu callback age %lu ms\n", id, age);
            Env->Log("rdcumsis: IOP %lu callback IOR/SRB %04lx\n", id,
                     ((unsigned long)Io->IorStatus << 8) |
                     (Io->HasSrb ? Io->Answer.SrbStatus : 0UL));
        }
    }
    /* A turn already excludes Direct via its gate. A watchdog or other
       answer outside the turn must exclude it across the callback. */
    outsideTurn = !IsDispatching;
    if (outsideTurn) {
        (void)Env->Inc((long *)&IsAnswering);
    }
    Env->Done(Io);
    if (outsideTurn) {
        (void)Env->Dec((long *)&IsAnswering);
    }
    if (seq != 0 || id != 0) {
        Env->Lock();
        /* only a later CHANGED moves the snapshot */
        if (seq != 0 && (long)(seq - r->PublishedSeq) > 0) {
            r->PublishedSeq = seq;
            r->Snapshot = gen;
        }
        if (wake != 0 && r->WakeReserved == wake) {
            r->WakeReserved = 0;
        }
        if (id != 0 && r->HoldingIo == id) {
            r->HoldingIo = 0;
            if (r->FenceGen != 0) {
                IsQueueWork();
            }
        }
        if (id != 0 && IsDispatching) {
            /* The calldown still owns the scan and sweep. Drop the pin
               before unlocking so its sweep cannot miss this release. */
            (void)Env->Dec(&r->Outstanding);
            Env->Unlock();
            return;
        }
        Env->Unlock();
    }
    /* nothing of r read after the count is lowered: at 0 the sweep may free
       a closed record at once, so the DPC is asked whatever r says */
    if (Env->Dec(&r->Outstanding) == 0 || id != 0) {
        Env->Kick();
    }
}

static void IsAnswer(RDCUMS_IS_IO *Io, unsigned int Status)
{
    IsSetStatus(Io, Status);
    IsFinish(Io);
}

/* ------------------------------------------------------------------ */
/* The request routine                                                */
/* ------------------------------------------------------------------ */

/* IOS ingress context. Push samples acceptance and publishes the IOP.
   A direct calldown turn can take the side lock and program the timer. */
void RdcuMsIsRequest(RDCUMS_IS_IO *Io)
{
    RDCUMS_IS_REC *r = Io->Rec;
    int stopped;
    ULONG top = 0;

#ifdef RDCU_IP_STACK
    RDCU_IP_READ_ESP(top);
#endif
    /* both counts before the closed flag is read (section 2.4) */
    Env->Inc(&r->Calls);
    Env->Inc(&r->Outstanding);
#ifdef RDCU_IOTR
    Io->TraceAccepted = Io->TraceTurnFrom = 0;
    if (IsAsyncDisk && r->Kind == RDCUMS_IP_DISK && !Io->HasSrb &&
        (Io->Ior.Func == RDCUMS_IP_READ || Io->Ior.Func == RDCUMS_IP_WRITE)) {
        Io->TraceAccepted = RdcuIoTrNow();
        if (Io->TraceAccepted != 0) {
            RdcuIoTrIop(1);
            /* One IOP takes each callback start. An IOP published while
               another is still before its callback finds none. */
            Io->TraceTurnFrom = r->TraceCbStart;
            r->TraceCbStart = 0;
        }
    }
    Io->TraceWaiting = Io->TracePreviousDone = 0;
    Io->TraceScatterEnd = 0;
    Io->TraceRefill = 0;
#endif
    (void)Env->Inc(&r->Counts.Iops);
    Io->Next = 0;
    Io->Stamp = r->Snapshot;
    Io->ToldGen = 0;
    Io->ToldSeq = 0;
    Io->SrbScatter = 0;
    Io->Blk = 0;
    Io->PieceBytes = 0;
    Io->Recovered = 0;
    Io->TimingId = 0;
    Io->Attempt = 0;
    Io->GivenOnce = 0;
    Io->Replayed = 0;
    Io->Retries = 0;
    Io->RetryCredit = IS_ADMISSION_MS;
    Io->ReserveWait = 0;
    Io->WakeGeneration = 0;
    Io->PortWait = 0;
    stopped = IsStopped(r);
    Env->Push(Io, stopped, IsTimer != 0);
    /* One wake covers publication and the last call pin. The published
       IOP owns its outstanding pin, and r is no longer accessed here. */
    (void)Env->Dec(&r->Calls);
    if (IsTimer != 0 && !stopped) {
        if (IsAnswering != 0 || Env->Direct == 0 || !Env->Direct(top)) {
            Env->KickRaw();
        }
    } else {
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

/* DPC or work, with exclusive ownership of the IOP. */
static void IsReq(RDCUMS_IS_IO *Io, RDCUMS_UNIT *Unit, const unsigned char *Cdb,
                  unsigned int CdbLength, unsigned int Direction, void *Data,
                  unsigned long Bytes, unsigned long TimeoutMs)
{
    RDCUMS_REQ *q = &Io->Req;
    unsigned int i;

    if (Io->TimingId == 0) {
        Io->Retries = 0;
        Io->MediumRetried = 0;
    }
    Io->PieceRetried = 0;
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
    if (Io->TimingId != 0) {
        q->Flags |= RDCUMS_RQ_TIMED;
        if (IsAsyncDisk && Io->Rec->Kind == RDCUMS_IP_DISK && !Io->HasSrb &&
            (Io->Ior.Func == RDCUMS_IP_READ || Io->Ior.Func == RDCUMS_IP_WRITE)) {
            q->Flags |= RDCUMS_RQ_ASYNC_DISK;
            if (Io->Rec->Info.IosBridgeHeader != 0) {
                q->AsyncPrivate = &IsBridgeOps;
            }
            q->Complete = IsAsyncComplete;
        }
        q->Timing.Id = Io->TimingId;
        q->Timing.WakeGeneration = Io->WakeGeneration;
        q->Timing.AcceptedMs = Io->AcceptedMs;
        q->Timing.DeadlineMs = Io->DeadlineMs;
        q->Timing.ActiveMs = Io->ActiveMs;
        q->Timing.AdmissionMs = Io->RetryCredit;
    }
}

/* The lock held. Unlink or interlocked pop transfers sole callback
   ownership. A forced claim also leaves pending handback private. */
static RDCUMS_IS_IO *IsClaim(RDCUMS_IS_IO **Link, RDCUMS_IS_IO **Tail,
                            RDCUMS_IS_IO *Prev, RDCUMS_IS_REC *Raw,
                            int LeaveBlock)
{
    RDCUMS_IS_IO *io;

    if (Raw != 0) {
        return Env->Pop(Raw);
    }
    io = *Link;
    if (Tail == 0) {
        if (io->Blk != 0) {
            if (LeaveBlock) {
                io->Blk->DispatchClosed = 1;
                if (io->Blk->Bridge != 0) {
                    IsRetireReserve(io->Blk);
                }
            }
            io->Blk->Io = 0;
            if (LeaveBlock) {
                io->Blk = 0;
            }
        }
        *Link = io->GivenNext;
        io->GivenNext = 0;
    } else {
        *Link = io->Next;
        if (*Tail == io) {
            *Tail = Prev;
        }
        io->Next = 0;
    }
    return io;
}

/* The lock held. Find the given entry before claiming its callback. */
static int IsUngive(RDCUMS_IS_REC *r, RDCUMS_IS_IO *Io, int LeaveBlock)
{
    RDCUMS_IS_IO **pp;

    for (pp = &r->Given; *pp != 0; pp = &(*pp)->GivenNext) {
        if (*pp == Io) {
            (void)IsClaim(pp, 0, 0, 0, LeaveBlock);
            return 1;
        }
    }
    return 0;
}

/* DPC or work, the lock held or the caller owning the IOP. A
   wholly unsent IOP can use the last instant with one active tick. */
static long IsTimedLeft(const RDCUMS_IS_IO *Io, unsigned long Now)
{
    unsigned long cutoff = Io->DeadlineMs;

    if (!Io->GivenOnce && (Io->Blk == 0 || Io->Blk->Launched == 0)) {
        cutoff -= RDCUST_RESERVED_MS + RDCUST_MIN_ACTIVE_MS - 1UL;
    }
    if (Io->ReserveWait &&
        RDCUST_LEFT(Io->ReserveSince + Io->RetryCredit, cutoff) > 0) {
        cutoff = Io->ReserveSince + Io->RetryCredit;
    }
    if (Io->PortWait && RDCUST_LEFT(Io->PortUntil, cutoff) > 0) {
        cutoff = Io->PortUntil;
    }
    return RDCUST_LEFT(Now, cutoff);
}

/* DPC or work, side lock held. A native or port reset used for
   qualification can affect peers even when only one LUN is uncertain. */
static void IsFence(RDCUMS_IS_REC *r)
{
    RDCUMS_IS_REC *p;

    if (r->FenceGen != 0) {
        return;
    }
    if (++IsFenceSerial == 0) {
        IsFenceSerial++;
    }
    for (p = IsRecs; p != 0; p = p->Next) {
        if (p->Inst == r->Inst && !p->Closed) {
            p->FenceGen = IsFenceSerial;
            p->FenceStamp = p->Gen;
            p->FenceStarted = 0;
            p->FenceUnsafe = 0;
        }
    }
    IsQueueWork();
}

/* DPC or work, side lock held. An isolated block pins its record
   until handback while refill can replace the missing data reserve. */
static void IsRetireReserve(RDCUMS_IS_BLK *b)
{
    RDCUMS_IS_REC *r = b->Record;

    if (b->Bridge != 0 && !b->Bridge->Retired && !r->Closed) {
        b->Bridge->Retired = 1;
        r->BridgeBlocks--;
        IsRefillBridge(r);
    }
    if (b->ReserveRetired || r->Closed) {
        return;
    }
    b->ReserveRetired = 1;
    if (b->Room == 0) {
        r->AckBusy = 0;
        IsRefill(r, 1);
    } else {
        r->Blocks--;
        IsRefill(r, 0);
    }
}

/* DPC or work, with exclusive ownership of the IOP. */
static int IsScatterPiece(const RDCUMS_IS_IO *Io)
{
    return Io->PieceBytes != 0 && (Io->Ior.Flags & RDCUMS_IP_F_SCATTER) != 0;
}


/* DPC or work, the lock not held. Submit the request and any data out in
   the side's private block (question 706), or wait for a data block in the
   FIFO. The side answers a refused submission (record 0034, section 2.4).
   Unless acknowledged, the IOP is listed as given to the core until it
   is answered (questions 934 and 935). FromDpc means Submitting was
   raised and this call must lower it. Acknowledge is for a zero-data CD
   recovery request. It uses the dedicated header when available and always
   returns its IOP immediately. Its copy never refers to the IOP. */
static void IsSubmit(RDCUMS_IS_IO *Io, RDCUMS_INST *Inst, int FromDpc, int Acknowledge)
{
    RDCUMS_IS_REC *r = Io->Rec;
    RDCUMS_IS_BLK *b;
    int scatter = IsScatterPiece(Io);
    unsigned long bytes = scatter || Io->SrbScatter || Io->Req.Data != 0 ? Io->Req.DataLength : 0UL;
    int tooLarge = bytes > (Acknowledge ? 0UL : r->BounceRoom);
    int timed = Io->TimingId != 0;
    RDCUCL_STATUS st;
    int taken = 1;
    int copied = 1;
#ifdef RDCU_IOTR
    RDCU_IOTICK gather = 0;
#endif

    Env->Lock();
    if (IsStopped(r) || tooLarge ||
        (timed && (r->FenceGen || IsTimedLeft(Io, Env->Now()) <= 0))) {
        unsigned int status = IsStopped(r) ? RDCUMS_IP_S_NO_DEVICE :
                              tooLarge ? RDCUMS_IP_S_INVALID_COMMAND : RDCUMS_IP_S_TIME_OUT;
        if (FromDpc) {
            r->Submitting--;
        }
        Env->Unlock();
        IsAnswer(Io, status);
        return;
    }
    if (Acknowledge) {
        b = r->AckBlock;
        if (b == 0) {
            if (!r->AckBusy) {
                IsRefill(r, 1);
            }
            if (FromDpc) {
                r->Submitting--;
            }
            Env->Unlock();
            /* A busy header clears sense for the reads ahead of it. If the
               header is missing, acknowledge without data and refill only
               for future clears: a delayed clear could consume newer sense. */
            IsAnswer(Io, RDCUMS_IP_S_SUCCESS);
            return;
        }
        r->AckBlock = 0;
        r->AckBusy = 1;
        r->AckInUse++;
        Io->Blk = b;
    } else if (Io->Blk == 0) {
        if (r->FreeBlocks == 0 || r->WaitHead != 0) {
            Io->PieceStarted = Env->Now();
#ifdef RDCU_IOTR
            if (Io->TraceAccepted != 0) {
                Io->TraceWaiting = RdcuIoTrNow();
                Io->TraceRefill = r->Blocks < IsSideTarget(r);
            }
#endif
            if (timed && r->Blocks < IsSideTarget(r)) {
                Io->ReserveWait = 1;
                Io->ReserveSince = Io->PieceStarted;
            }
            Io->Next = 0;
            if (r->WaitTail == 0) {
                r->WaitHead = Io;
            } else {
                r->WaitTail->Next = Io;
            }
            r->WaitTail = Io;
            (void)Env->Inc(&r->Counts.BlockWaits);
            IsRefill(r, 0);
            if (FromDpc) {
                r->Submitting--;
            }
            Env->Unlock();
            return;
        }
        IsBorrow(r, Io);
    }
    if (timed && Io->ReserveWait) {
        unsigned long spent = Env->Now() - Io->ReserveSince;

        if (spent >= Io->RetryCredit) {
            if (FromDpc) {
                r->Submitting--;
            }
            Env->Unlock();
            IsAnswer(Io, RDCUMS_IP_S_TIME_OUT);
            return;
        }
        Io->RetryCredit -= spent;
        Io->Req.Timing.AdmissionMs = Io->RetryCredit;
        Io->ReserveWait = 0;
    }
    b = Io->Blk;
    if (!timed) {
        Env->Unlock();
    }

    b->Req = Io->Req;
    if (!FromDpc && r->Kind == RDCUMS_IP_DISK && Io->Cur.Total <= r->Fields.MaxXfer) {
        b->Req.Flags |= RDCUMS_RQ_CONTINUE_IO;
    }
    b->Req.Data = bytes != 0 ? (void *)(b + 1) : 0;
    b->Req.DataLength = bytes;
    b->Req.Sense = b->Sense;
    b->Req.SenseRoom = (UCHAR)sizeof(b->Sense);
    b->Req.Context = b;
    b->AsyncNoRetry = 0;
    b->BridgeWaiting = 0;
#ifdef RDCU_IOTR
    if (Io->TraceAccepted != 0) {
        IsTraceWaitEnd(Io);
        b->Req.TracePreviousDone = Io->TracePreviousDone;
        b->TraceDone = 0;
    }
#endif
    if (timed) {
        b->Req.Timing.Attempt = ++Io->Attempt;
        Io->PortWait = 0;
        b->Req.Timing.TryDispatch = IsTryDispatch;
        b->Req.Timing.LadderSpent = IsLadderSpent;
        b->Req.Timing.ClaimLadder = IsClaimLadder;
        b->Req.Timing.Hold = IsHold;
        b->Req.Timing.Cutoff = IsPortCutoff;
        b->Req.Timing.Drop = IsDrop;
        b->Req.Timing.Left = IsBridgeLeft;
        b->Req.Timing.Handback = IsHandback;
        b->Req.Timing.Context = b;
    }
    if (bytes != 0 && Io->Req.Direction == RDCUMS_DIR_OUT) {
#ifdef RDCU_IOTR
        if (Io->TraceAccepted != 0) {
            gather = RdcuIoTrNow();
        }
#endif
        if (scatter) {
            copied = RdcuMsIpCopyPiece(&Io->Ior, r->Fields.BlockSize, &Io->Cur, b + 1, bytes, 1);
        } else if (Io->SrbScatter) {
            RdcuMsIpListCopy((const RDCUMS_IP_SG *)Io->Ior.Buffer, 2048UL, (unsigned char *)(b + 1), bytes, bytes, 1);
        } else {
            RdcuMemCopy(b + 1, Io->Req.Data, bytes);
        }
#ifdef RDCU_IOTR
        if (gather != 0) {
            RDCU_IOTICK end = RdcuIoTrNow();

            b->Req.TraceGather = end >= gather ? end - gather : 0;
        }
#endif
    }

    if (!timed) {
        Env->Lock();
    }
    if (IsStopped(r) || !copied || (timed && IsTimedLeft(Io, Env->Now()) <= 0)) {
        unsigned int status = IsStopped(r) ? RDCUMS_IP_S_NO_DEVICE :
                              !copied ? RDCUMS_IP_S_MEDIA_ERROR : RDCUMS_IP_S_TIME_OUT;

        if (FromDpc) {
            r->Submitting--;
        }
        Env->Unlock();
        IsAnswer(Io, status);
        return;
    }
#if defined(RDCUMS_WD_BOOT)
    b->BootTracked = r->BootPin;
    if (b->BootTracked) {
        r->Transport++;
    }
#endif
#ifdef RDCU_IOS_PERF
    if (RdcuIoPerfActive() && r->Kind == RDCUMS_IP_DISK && !Io->HasSrb &&
        (Io->Ior.Func == RDCUMS_IP_READ || Io->Ior.Func == RDCUMS_IP_WRITE)) {
        b->Req.TraceDisk = Io->Ior.Func == RDCUMS_IP_WRITE ? 2 : 1;
        RdcuIoPerfPiece(b->Req.TraceDisk == 2, bytes);
    }
#endif
    if (Acknowledge) {
        b->Io = 0;
        Io->Blk = 0;
    } else {
        b->Io = Io;
        Io->GivenNext = r->Given;
        r->Given = Io;
        Io->PieceStarted = Env->Now();
        IsRearm(Io);
    }
    if ((b->Req.Flags & RDCUMS_RQ_ASYNC_DISK) != 0) {
        int kick = !IsDispatching;

        IsAsyncQueue(b, IS_ASYNC_SEND, Env->Now());
        if (FromDpc) {
            r->Submitting--;
        }
        Env->Unlock();
        if (kick) {
            Env->Kick();
        }
        return;
    }
    Env->Unlock();

    if (timed) {
        /* The watchdog can disarm between the old and new Given entries. */
        if (!FromDpc) {
            Env->Kick();
        }
#if defined(RDCUCL_LOG_E9)
        Env->Log("rdcumsis: IOP %lu submit active cap %lu ms\n",
                 b->Req.Timing.Id, b->Req.Timing.ActiveMs);
        Env->Log("rdcumsis: IOP %lu deadline %lu ms\n",
                 b->Req.Timing.Id, b->Req.Timing.DeadlineMs);
#endif
    }
#ifdef RDCU_IOS_PERF
    if (b->Req.TraceDisk != 0 && Io->TraceAccepted != 0) {
        RdcuIoTrSample(RDCU_IOT_PREP, b->Req.TraceGather);
        RdcuIoTrSpan(RDCU_IOT_GAP, b->Req.TracePreviousDone, RdcuIoTrNow());
    }
#endif
    st = RdcuMsSubmit(Inst, &b->Req);
    if (st != RDCUCL_OK) {
#if defined(RDCUMS_WD_BOOT)
        IsBootRelease(b->BootTracked ? r : 0, 0);
#endif
        if (!Acknowledge) {
            Env->Lock();
            taken = b->Io != 0 && IsUngive(r, Io, 0);
            Env->Unlock();
        }
        if (Acknowledge || !taken) {
            IsReturn(b, 0);
        }
    }
    if (FromDpc) {
        Env->Lock();
        r->Submitting--;
        Env->Unlock();
    }
    if (st != RDCUCL_OK && taken) {
        IsAnswer(Io, st == RDCUCL_E_REFUSED ? RDCUMS_IP_S_NO_DEVICE : RDCUMS_IP_S_INVALID_COMMAND);
    } else if (Acknowledge) {
        IsAnswer(Io, RDCUMS_IP_S_SUCCESS);
    }
}

/* DPC, side lock held. A timed acknowledgement can fit the ordinary
   budget. A synchronous command could leave an optical operation
   unfinished when active recovery begins. MMC-4 table 233 gives
   the FORMAT UNIT IMMED field. */
static int IsOpticalAllowed(const RDCUMS_IS_IO *Io)
{
    const RDCUMS_FS_PLAN *p = &Io->Plan;
    const unsigned char *data = Io->SrbData;
    unsigned char header[4];

    switch (p->Cdb[0]) {
    case 0x04:                  /* FORMAT UNIT */
        if (p->CdbLength != 6 || (p->Cdb[1] & 0x10U) == 0 ||
            p->Direction != RDCUMS_FS_DIR_OUT || p->DataLength < sizeof(header)) {
            return 0;
        }
        if ((Io->Ior.Flags & RDCUMS_IP_F_SCATTER) != 0 &&
            (data == 0 || data == Io->Ior.Buffer)) {
            IsZero(header, sizeof(header));
            RdcuMsIpListCopy((const RDCUMS_IP_SG *)Io->Ior.Buffer, 2048UL,
                             header, sizeof(header), sizeof(header), 0);
            data = header;
        } else if (data == 0) {
            data = (const unsigned char *)Io->Ior.Buffer;
        }
        return data != 0 && (data[1] & 0x02U) != 0;
    default:
        return 1;
    }
}

/* DPC, side lock held. Check the command-specific IMMED fields
   (MMC-4 tables 218, 223, 227 and 467) before own-IOS submission. */
static int IsLongOpticalAllowed(const RDCUMS_FS_PLAN *p)
{
    switch (p->Cdb[0]) {
    case 0xA1:                  /* BLANK */
        return p->CdbLength == 12 && (p->Cdb[1] & 0x10U) != 0;
    case 0x5B:                  /* CLOSE TRACK/SESSION */
    case 0x58:                  /* REPAIR TRACK */
        return p->CdbLength == 10 && (p->Cdb[1] & 0x01U) != 0;
    case 0x2C:                  /* ERASE (10) */
        return p->CdbLength == 10 && (p->Cdb[1] & 0x02U) != 0;
    default:
        return 1;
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
    if (Io->TimingId != 0 && !IsOpticalAllowed(Io)) {
        Env->Unlock();
        IsAnswer(Io, RDCUMS_IP_S_INVALID_COMMAND);
        return;
    }
    if (Io->TimingId != 0 && !IsLongOpticalAllowed(&Io->Plan)) {
        Env->Unlock();
        IsAnswer(Io, RDCUMS_IP_S_INVALID_COMMAND);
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
    Io->SrbScatter = (unsigned char)(Io->Plan.DataLength != 0 &&
                     (Io->Ior.Flags & RDCUMS_IP_F_SCATTER) != 0 &&
                     (data == 0 || data == Io->Ior.Buffer));
    if (!Io->SrbScatter && data == 0 && Io->Plan.DataLength != 0) {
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

    RdcuMsFsAnswer(&Io->Srb, &Io->Plan, q->Status, q->ScsiStatus, q->SenseLength,
                   q->Transferred, RDCUMS_S_KEPT, &Io->Answer);
    Io->IorStatus = (n == RDCUMS_S_NO_DEVICE || n == RDCUMS_S_KEPT) ?
                    RDCUMS_IP_S_NO_DEVICE : RDCUMS_IP_S_SUCCESS;
    IsFinish(Io);
}

/* DPC or work, with exclusive ownership of the IOP. */
static unsigned int IsPlanPiece(RDCUMS_IS_IO *Io, RDCUMS_UNIT *Unit)
{
    RDCUMS_IS_REC *r = Io->Rec;
    RDCUMS_IP_PIECE p;
    unsigned long block = r->Fields.BlockSize;
    int large = r->BounceRoom > IS_BOUNCE_MAX;
    unsigned int n = large ?
        RdcuMsIpNextLarge(&Io->Ior, block, r->DiskPieceMax, &Io->Cur, &p) :
        RdcuMsIpNext(&Io->Ior, block,
                    r->DiskPieceMax != 0 ? r->DiskPieceMax : r->Fields.MaxXfer,
                    &Io->Cur, &p);

    if (n == RDCUMS_IP_GO) {
        Io->PieceBytes = p.Bytes;
#ifdef RDCUCL_LOG_E9
        IsTracePiece(Io);
#endif
        IsReq(Io, Unit, p.Cdb, p.CdbLength, p.Direction, p.Data, p.Bytes,
              large && Io->ActiveMs == IS_ACTIVE_MS ? RdcuMsIpLargeTimeout(p.Bytes) : 0);
    }
    return n;
}

/* The first piece of a read or write, or its answer: 1 when a request is
   made in Io->Req. */
static int IsFirstPiece(RDCUMS_IS_REC *r, RDCUMS_IS_IO *Io, unsigned int *Status)
{
    unsigned long block = r->Fields.BlockSize;
    unsigned int n;

    if (Io->Ior.Func == RDCUMS_IP_WRITE && !r->Writeable) {
        *Status = RDCUMS_IP_S_WRITE_PROTECT;
        return 0;
    }
    n = r->BounceRoom > IS_BOUNCE_MAX ? RdcuMsIpBeginLarge(&Io->Ior, block, &Io->Cur) :
        RdcuMsIpBegin(&Io->Ior, block, &Io->Cur);
    if (n != RDCUMS_IP_GO) {
        *Status = RDCUMS_IP_S_INVALID_COMMAND;
        return 0;
    }
    n = IsPlanPiece(Io, r->Unit);
    if (n != RDCUMS_IP_GO) {
        *Status = n == RDCUMS_IP_END ? RDCUMS_IP_S_SUCCESS : RDCUMS_IP_S_MEDIA_ERROR;
        return 0;
    }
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
    if (IsStopped(r) || r->Unit == 0) {
        Env->Unlock();
        IsAnswer(Io, RDCUMS_IP_S_NO_DEVICE);
        return;
    }
    if (Io->TimingId != 0 && (r->FenceGen || IsTimedLeft(Io, Env->Now()) <= 0)) {
        Env->Unlock();
        IsAnswer(Io, RDCUMS_IP_S_TIME_OUT);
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
static int IsSweep(void)
{
    RDCUMS_IS_REC **pp;
    RDCUMS_IS_REC *r;
    RDCUMS_IS_REC *gone = 0;
    unsigned long kept = 0xFFFFFFFFUL;
    int count = 0;

    Env->Lock();
    for (pp = &IsRecs; (r = *pp) != 0;) {
        if (r->Closed && r->Unit == 0 && !r->Child && r->Calls == 0 && r->Outstanding == 0 &&
#if defined(RDCUMS_WD_BOOT)
            r->Transport == 0 && !r->BootPin &&
#endif
            r->Submitting == 0 && r->InUse == 0 && r->AckInUse == 0) {
            if (r->State == RDCUMS_IS_ST_ENDED) {
                if (count == IS_DPC_BATCH) {
                    break;
                }
                count++;
                *pp = r->Next;
                if (IsIngressNext == r) {
                    IsIngressNext = r->Next;
                }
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
        if (r->AckBlock != 0) {
            IsFreeBlock(r->AckBlock);
        }
        while (r->FreeBlocks != 0) {
            RDCUMS_IS_BLK *b = r->FreeBlocks;
            r->FreeBlocks = b->Next;
            IsFreeBlock(b);
        }
        Env->Free(r);
    }
#if defined(RDCU_IOTR) && defined(RDCUCL_LOG_E9)
    if (IS_TRACE_ENABLED()) {
        IsTraceSwept += count;
    }
#endif
    return count == IS_DPC_BATCH;
}

/* DPC, the lock held. Reserving a block here prevents new ingress from
   taking it ahead of an older waiter. */
static RDCUMS_IS_IO *IsPopWait(RDCUMS_IS_REC *r)
{
    RDCUMS_IS_IO *io = r->WaitHead;

    r->WaitHead = io->Next;
    if (r->WaitHead == 0) {
        r->WaitTail = 0;
    }
    io->Next = 0;
    return io;
}

/* The lock held. Give each unit with ingress a turn. The queue stays
   FIFO within each unit, and a pending notice can drain its own queue. */
static RDCUMS_IS_IO *IsPopRawIngress(void)
{
    RDCUMS_IS_REC *first = IsIngressNext != 0 ? IsIngressNext : IsRecs;
    RDCUMS_IS_REC *r = first;
    RDCUMS_IS_IO *io;

    if (r != 0) {
        do {
            io = Env->Pop(r);
            if (io != 0) {
                IsIngressNext = r->Next;
                return io;
            }
            r = r->Next != 0 ? r->Next : IsRecs;
        } while (r != first);
    }
    return 0;
}

/* DPC, side lock held. The dedicated zero-data sense acknowledgement
   must still be able to clear sense in the worker queue. */
static int IsTimedAck(const RDCUMS_IS_IO *Io)
{
    return Io->HasSrb && Io->Ior.Func == RDCUMS_IP_REQUEST_SENSE &&
           Io->Srb.Function == RDCUMS_FS_FN_EXECUTE_SCSI &&
           Io->Srb.CdbLength == 6 && Io->Srb.Cdb != 0 &&
           Io->Srb.Cdb[0] == 0x03 && Io->Srb.DataTransferLength == 0;
}

/* DPC or AEP, side lock held. Choose from immutable ingress fields so
   watchdog registration need not obtain a transfer block or run I/O. */
static void IsClassify(RDCUMS_IS_IO *Io)
{
    unsigned long active = IS_ACTIVE_MS;
    unsigned long caller = 0;
    unsigned int op = 0;

    if (Io->HasSrb && Io->Srb.Function == RDCUMS_FS_FN_EXECUTE_SCSI &&
        Io->Srb.Cdb != 0 && Io->Srb.CdbLength != 0) {
        op = Io->Srb.Cdb[0];
        /* The selected active cap is at most 60 s. Avoid overflow on a
           larger timeout, which cannot tighten it. */
        if (Io->Srb.TimeOutValue <= IS_CACHE_MS / 1000UL) {
            caller = Io->Srb.TimeOutValue * 1000UL;
        }
    } else if (Io->Ior.Func == RDCUMS_IP_FLUSH || Io->Ior.Func == RDCUMS_IP_FLUSH_DISCARD) {
        op = 0x35;
    } else if (Io->Ior.Func == RDCUMS_IP_EJECT_MEDIA) {
        op = 0x1B;
    }
    if (op == 0x35 || op == 0x91) {
        active = IS_CACHE_MS;
    } else if (op == 0x1B || Io->WakeGeneration != 0) {
        active = IS_WAKE_MS;
    }
    if (caller != 0 && caller < active) {
        active = caller;
    }
    Io->ActiveMs = active;
    Io->DeadlineMs = Io->AcceptedMs + active + RDCUST_RESERVED_MS + IS_ADMISSION_MS;
}

/* DPC or work, side lock held. An unsent request still owns the
   unconsumed wake generation. Transfer it to the oldest eligible
   registered follower before its ordinary first-send limit is read. */
static void IsRegrantWake(RDCUMS_IS_IO *Io)
{
    RDCUMS_IS_REC *r = Io->Rec;
    RDCUMS_IS_IO *next;

    if (Io->WakeGeneration == 0 || r->WakeReserved != Io->WakeGeneration ||
        IsStopped(r) || Io->GivenOnce || (Io->Blk != 0 && Io->Blk->Launched)) {
        return;
    }
    r->WakeReserved = 0;
    for (next = IsIngressHead; next != 0; next = next->Next) {
        if (next != Io && next->Rec == r && !IsTimedAck(next)) {
            next->WakeGeneration = r->WakeReserved = Io->WakeGeneration;
            IsClassify(next);
            break;
        }
    }
    Io->WakeGeneration = 0;
}

/* DPC only, side lock held. Each interlocked pop transfers ingress
   ownership once, independent of which of the two DPCs runs first. */
static int IsRegister(int Limit, int Calldown)
{
    RDCUMS_IS_IO *io;
    RDCUMS_IS_REC *r;
    RDCUMS_UNIT *unit;
    ULONG generation;
    int count = 0;

    if (IsRegistering) {
        return 0;
    }
    IsRegistering = 1;
    if (Calldown) {
        Env->ScanRaw();
    }
    while (count < Limit && (io = IsPopRawIngress()) != 0) {
        /* Raw FIFO residence counts too. The producer's stamp is final. */
        count++;
        if (++IsTimingId == 0) {
            IsTimingId++;
        }
        io->TimingId = IsTimingId;
        r = io->Rec;
        if (!IsStopped(r) && r->Unit != 0 && r->WakeReserved == 0 &&
            r->HoldingIo == 0 && !IsTimedAck(io)) {
            /* IsLeft waits for Submitting to fall before letting Unit go.
               The interlocked pop owns the IOP until this append, so no
               claimant can return it during the nonwaiting query. */
            unit = r->Unit;
            r->Submitting++;
            Env->Unlock();
            generation = RdcuMsUnitWakeGeneration(unit);
            Env->Lock();
            r->Submitting--;
            if (!IsStopped(r) && r->WakeReserved == 0 && r->HoldingIo == 0 && generation != 0) {
                io->WakeGeneration = generation;
                r->WakeReserved = generation;
            }
        }
#ifdef RDCUCL_LOG_E9
        if (io->IngressBlock != 0 && r->Kind == RDCUMS_IP_DISK && !io->HasSrb &&
            (io->Ior.Func == RDCUMS_IP_READ || io->Ior.Func == RDCUMS_IP_WRITE)) {
            unsigned int bucket;

            Env->Unlock();
            bucket = IsTraceIngress(io);
            Env->Lock();
            IsIngressSizes[bucket]++;
        }
#endif
        IsClassify(io);
        io->Next = 0;
        if (IsIngressTail != 0) {
            IsIngressTail->Next = io;
        } else {
            IsIngressHead = io;
        }
        IsIngressTail = io;
    }
    IsRegistering = 0;
#if defined(RDCU_IOTR) && defined(RDCUCL_LOG_E9)
    if (IS_TRACE_ENABLED()) {
        IsTraceRegistered += count;
    }
#endif
    return count;
}

/* DPC or IOS timeout event, side lock held. Taking a linked IOP gives
   this caller sole ownership of its callback. A private block that has
   already reached the worker is left with that worker. */
static void IsWatchList(RDCUMS_IS_IO **Head, RDCUMS_IS_IO **Tail,
                         unsigned long Now, void *Iop, int *Match,
                         unsigned long *Delay, RDCUMS_IS_IO **Finished, int *Answers)
{
    RDCUMS_IS_IO **pp = Head;
    RDCUMS_IS_IO *prev = 0;
    RDCUMS_IS_IO *io;

    while ((io = *pp) != 0) {
        RDCUMS_IS_IO **next = Tail == 0 ? &io->GivenNext : &io->Next;
        long left = IsTimedLeft(io, Now);
        int unsent = 0;
        int stopped = IsStopped(io->Rec);

        if (Iop != 0 && io->Iop != Iop) {
            prev = io;
            pp = next;
            continue;
        }
        *Match = 1;
        if (*Answers == 0 && (left <= 0 || stopped)) {
            /* Leave ownership in the list for a later watchdog turn. */
            *Delay = 1;
            prev = io;
            pp = next;
            continue;
        }
        if (left <= 0 && Tail == 0 && io->Blk != 0 && io->Blk->BridgeWaiting && !stopped) {
            unsent = 1; /* the current SEND never reached the unit core */
        } else if (left <= 0 && Tail == 0 && io->Blk != 0 && !io->GivenOnce &&
            io->Blk->Launched == 0 && !stopped) {
            unsent = Env->Inc(&io->Blk->DispatchClaim) == 1;
            if (!unsent) {
                /* The unit or engine won the launch gate concurrently. */
                io->GivenOnce = 1;
                left = IsTimedLeft(io, Now);
            }
        }
        if (left > 0 && !stopped) {
            if (Iop != 0) {
                IsRearm(io);
                (void)Env->Inc(&io->Rec->Counts.TimeoutRearms);
                return;
            }
            if (*Delay == 0 || (unsigned long)left < *Delay) {
                *Delay = (unsigned long)left;
            }
            prev = io;
            pp = next;
            continue;
        }
        if (Tail == 0 && !unsent) {
            io->GivenOnce = 1;
        }
        IsRegrantWake(io);
        if (Tail == 0) {
            if (!stopped && !unsent) {
                IsFence(io->Rec);
                if (io->Blk != 0) {
                    IsRetireReserve(io->Blk);
                }
            }
        }
        (void)IsClaim(pp, Tail, prev, 0, 1);
        --*Answers;
        io->IorStatus = stopped ? RDCUMS_IP_S_NO_DEVICE : RDCUMS_IP_S_TIME_OUT;
        io->Next = *Finished;
        *Finished = io;
        if (Iop != 0) {
            return;
        }
    }
}

/* The side lock held. Detached sends must release their blocks even
   when their retry delay or worker admission delay has not elapsed. */
static long IsAsyncLeft(const RDCUMS_IS_BLK *b, unsigned long Now)
{
    if (b->Io == 0 || (b->BridgeWaiting && b->Record->FreeBridge != 0)) {
        return 0;
    }
    return RDCUST_LEFT(Now, b->AsyncDue);
}

/* DPC or IOS timeout event, no lock held on entry. The side lock covers
   the scan and timer programming. A calldown preamble skips wakes for
   actions due now, and the final scan only updates the timer. */
static int IsWatchScan(void *Iop, int Kick, int Answers, int Preamble,
                       RDCU_IOT_TIMER_STAMPS *Timer)
{
    RDCUMS_IS_IO *finished = 0;
    RDCUMS_IS_IO *io;
    RDCUMS_IS_REC *r;
    unsigned long now;
    unsigned long delay = 0;
    int match = 0;
    int ready = 0;
#if defined(RDCU_IOTR) && defined(RDCUCL_LOG_E9)
    int count = 0;
#endif

    Env->Lock();
    if (Kick) {
        IsTimerDue = 0; /* the one-shot fired */
    }
    if (Kick && IsRegister(IS_DPC_BATCH, 0) == IS_DPC_BATCH) {
        ready = 1;
    }
    now = Env->Now();
    for (r = IsRecs; r != 0 && (Iop == 0 || !match); r = r->Next) {
        IsWatchList(&r->WaitHead, &r->WaitTail, now, Iop, &match, &delay, &finished, &Answers);
        if (Iop == 0 || !match) {
            IsWatchList(&r->Given, 0, now, Iop, &match, &delay, &finished, &Answers);
        }
    }
    if (Iop == 0 || !match) {
        IsWatchList(&IsIngressHead, &IsIngressTail, now, Iop, &match, &delay, &finished, &Answers);
    }
    if (Iop == 0) {
        RDCUMS_IS_BLK *b;

        for (b = IsAsyncHead; b != 0; b = b->AsyncNext) {
            long left = IsAsyncLeft(b, now);

            if (left <= 0) {
                if (Preamble) {
                    continue;
                }
                ready |= Kick;
                left = 1;
            }
            if (delay == 0 || (unsigned long)left < delay) {
                delay = (unsigned long)left;
            }
        }
        if (delay == 0) {
            /* The one-shot may still cover the next command. Forget a
               missed expiry before its due time can look future again. */
            if (IsTimerDue != 0 && RDCUST_LEFT(now, (unsigned long)IsTimerDue) <= 0) {
                IsTimerDue = 0;
            }
        } else {
            unsigned long due = now + delay;

            /* An earlier wake can rescan. Store a wrapped zero
               in the high word to keep zero itself for disarmed. */
            if (IsTimerDue == 0 || RDCUST_LEFT(due, (unsigned long)IsTimerDue) > 0 ||
                RDCUST_LEFT(now, (unsigned long)IsTimerDue) < -IS_WATCH_LATE_MS) {
                IsTimer(delay, Timer);
                IsTimerDue = due != 0 ? due : ((RDCU_IOTICK)1 << 32);
            }
        }
        if (Kick) {
            for (io = IsIngressHead; io != 0; io = io->Next) {
                if (io->Rec->HoldingIo == 0 || IsTimedAck(io) || io->Rec->FenceGen || IsStopped(io->Rec)) {
                    ready = 1;
                    break;
                }
            }
        }
    }
    Env->Unlock();
    while (finished != 0) {
        io = finished;
        finished = io->Next;
        IsAnswer(io, io->IorStatus);
#if defined(RDCU_IOTR) && defined(RDCUCL_LOG_E9)
        count++;
#endif
    }
#if defined(RDCU_IOTR) && defined(RDCUCL_LOG_E9)
    if (Iop == 0 && IS_TRACE_ENABLED()) {
        IsTraceExpired += count;
        IsTraceWatchBudget += count == IS_DPC_BATCH;
    }
#endif
    if (ready) {
        Env->Kick();
    }
    return match;
}

/* Timer DPC, no lock held. The scan clears the armed due time under
   its lock before inspecting the current lists, even for a stale DPC. */
void RdcuMsIsWatchdog(void)
{
    if (IsTimer != 0) {
        (void)IsWatchScan(0, 1, IS_DPC_BATCH, 0, 0);
    }
}

/* Calldown DPC, side lock held. Keep each unit's earlier IOP ahead of
   followers until its callback has returned, including across pieces. */
static RDCUMS_IS_IO *IsPopIngress(void)
{
    RDCUMS_IS_IO *prev = 0;
    RDCUMS_IS_IO *io;
    RDCUMS_IS_REC *r;

    for (io = IsIngressHead; io != 0; prev = io, io = io->Next) {
        r = io->Rec;
        if (r->HoldingIo == 0 || IsTimedAck(io) || r->FenceGen || IsStopped(r)) {
            if (prev == 0) {
                IsIngressHead = io->Next;
            } else {
                prev->Next = io->Next;
            }
            if (IsIngressTail == io) {
                IsIngressTail = prev;
            }
            if (r->HoldingIo == 0) {
                r->HoldingIo = io->TimingId;
            }
            return io;
        }
    }
    return 0;
}

/* Side lock held. A paused retry retains its previous result until
   the same checks used after a worker pause permit another attempt. */
static RDCUMS_IS_BLK *IsAsyncPop(void)
{
    RDCUMS_IS_BLK **pp = &IsAsyncHead;
    RDCUMS_IS_BLK *prev = 0;
    RDCUMS_IS_BLK *b;
    unsigned long now = Env->Now();

    while ((b = *pp) != 0 && IsAsyncLeft(b, now) > 0) {
        prev = b;
        pp = &b->AsyncNext;
    }
    if (b != 0) {
        *pp = b->AsyncNext;
        if (b == IsAsyncTail) {
            IsAsyncTail = prev;
        }
        b->AsyncNext = 0;
    }
    return b;
}

/* Calldown DPC, side lock held on entry. The submission count pins
   the unit while the core may complete locally or call the engine. */
static void IsAsyncRun(RDCUMS_IS_BLK *b
#ifdef RDCU_IP_PREAMBLE
                       , RDCU_IOT_PREAMBLE *preamble
#endif
                       )
{
    RDCUMS_IS_REC *r = b->Record;
    RDCUMS_IS_IO *io = b->Io;
    RDCUCL_STATUS st;
    unsigned long portUntil = 0;
    unsigned char portWait = 0;
    int retry = b->AsyncAction == IS_ASYNC_RETRY;
    unsigned long now;
#ifdef RDCU_IOTR
    RDCU_IOTICK idleFrom, idleTo;
#endif

    if (b->AsyncAction == IS_ASYNC_DONE) {
#ifdef RDCU_IOTR
        if (b->TraceDone != 0) {
            RDCU_IOTICK end = RdcuIoTrNow();

#ifdef RDCU_IP_PREAMBLE
            if (preamble != 0 && b->TraceDone <= preamble->Start && preamble->End <= end) {
                preamble->DoneStart = b->TraceDone;
                preamble->DoneEnd = end;
            }
#endif
            RdcuIoTrSpan(RDCU_IOT_DONE, b->TraceDone, end);
            if (io != 0) {
                io->TracePreviousDone = b->Req.TraceEngineDone;
            }
            r->TraceLastDone = b->Req.TraceEngineDone;
            b->TraceDone = 0;
        }
#endif
        Env->Unlock();
        IsComplete(&b->Req);
        return;
    }
    if (io == 0) {
        Env->Unlock();
        IsReturn(b, 0);
        return;
    }
    now = Env->Now();
    if (IsStopped(r) || r->FenceGen || IsTimedLeft(io, now) <= 0 ||
        (retry && (io->Stamp != r->Gen ||
            RDCUST_LEFT(now, io->DeadlineMs) <
                (LONG)(RDCUST_RESERVE(&b->Req.Timing) + RDCUST_MIN_ACTIVE_MS)))) {
        if (!retry || b->BridgeWaiting) {
            b->Req.Proof.Flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK;
            b->Req.Status = (UCHAR)(IsStopped(r) ? RDCUMS_S_NO_DEVICE : RDCUMS_S_TIMEOUT);
        }
        b->AsyncNoRetry = 1;
        Env->Unlock();
        IsComplete(&b->Req);
        return;
    }
    if (b->Req.AsyncPrivate != 0 && r->FreeBridge == 0) {
        if (!b->BridgeWaiting) {
            b->BridgeWaiting = 1;
            io->ReserveWait = 1;
            io->ReserveSince = now;
            (void)Env->Inc(&r->Counts.BlockWaits);
        }
        IsRefillBridge(r);
#ifdef RDCU_IOS_PERF
        RdcuIoPerfEvent(RDCU_IP_BRIDGE);
#endif
        IsAsyncQueue(b, b->AsyncAction, now + IS_ASYNC_BUSY_MS);
        Env->Unlock();
        return;
    }
    if (b->BridgeWaiting) {
        /* IsTimedLeft already rejected exhaustion, including at wrap. */
        io->RetryCredit -= now - io->ReserveSince;
        b->Req.Timing.AdmissionMs = io->RetryCredit;
        io->ReserveWait = 0;
        b->BridgeWaiting = 0;
    }
    if (retry) {
        /* Inline engine notices use the attempt before submit returns.
           A gate refusal leaves the previous result untouched. */
        portWait = io->PortWait;
        portUntil = io->PortUntil;
        b->Req.Timing.Attempt = ++io->Attempt;
        io->PortWait = 0;
    }
    r->Submitting++;
#ifdef RDCU_IOTR
    idleFrom = r->TraceLastDone;
    r->TraceLastDone = 0;
#endif
    Env->Unlock();
#ifdef RDCU_IOTR
    idleTo = idleFrom != 0 ? RdcuIoTrNow() : 0;
#endif
    st = RdcuMsSubmit(r->Inst, &b->Req);
    Env->Lock();
    r->Submitting--;
#ifdef RDCU_IOTR
    /* A refused piece keeps the gap open for its retry, unless a later
       completion has replaced it. */
    if (st != RDCUCL_OK) {
        if (r->TraceLastDone == 0) {
            r->TraceLastDone = idleFrom;
        }
    } else {
        RdcuIoTrGap(RDCU_IOT_IDLE, idleFrom, idleTo);
    }
#endif
    io = b->Io;
    if (st != RDCUCL_OK && retry && io != 0) {
        b->Req.Timing.Attempt = --io->Attempt;
        io->PortWait = portWait;
        io->PortUntil = portUntil;
    }
    if (st == RDCUCL_E_BUSY) {
#ifdef RDCU_IOS_PERF
        RdcuIoPerfEvent(retry ? RDCU_IP_RETRY : RDCU_IP_BUSY);
#endif
        IsAsyncQueue(b, retry ? IS_ASYNC_RETRY : IS_ASYNC_SEND,
                     Env->Now() + IS_ASYNC_BUSY_MS);
    } else if (st == RDCUCL_OK) {
        if (retry) {
            (void)Env->Inc(&r->Counts.Retries);
            if (io != 0) {
                io->PieceRetried = 1;
                IsRearm(io);
            }
        }
    } else {
        IsZero(&b->Req.Proof, sizeof(b->Req.Proof));
        b->Req.Proof.Flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK;
        b->Req.ScsiStatus = 0;
        b->Req.SenseLength = 0;
        b->Req.Transferred = 0;
        b->Req.Status = (UCHAR)(st == RDCUCL_E_REFUSED ? RDCUMS_S_NO_DEVICE : RDCUMS_S_INVALID_REQUEST);
        IsAsyncQueue(b, IS_ASYNC_DONE, Env->Now());
    }
    Env->Unlock();
}

/* Calldown DPC, no lock held on entry. The watchdog can register new work
   but this turn alone takes an IOP from registration to submission. Its
   final watchdog scan covers actions queued after dispatch. */
#ifdef RDCU_IP_PREAMBLE
int RdcuMsIsTimedDpc(ULONG Kind)
#else
int RdcuMsIsDpc(void)
#endif
{
    RDCUMS_IS_IO *io;
    RDCUMS_IS_REC *r;
    RDCUMS_IS_BLK *b;
    int more = 0;
    int count;
    int registered = 0;
    int dispatched = 0;
    int actions = 0;
#ifdef RDCU_IOTR
    RDCU_IOTICK start = RdcuIoTrNow();
    LONG depth = RdcuIoTrDepth(), after;
    int sweep;
#ifdef RDCUCL_LOG_E9
    ULONG retired = 0;
    int measure = start != 0;
    ULONG popped = IsTraceRegistered + IsTraceSwept + IsTraceExpired;
    ULONG watchdog = IsTraceWatchBudget;
    int stopped;
#endif
#endif

#ifdef RDCU_IP_PREAMBLE
    RDCU_IOT_PREAMBLE preamble;

    preamble.Start = IsTimer != 0 && RdcuIoPerfActive() ? start : 0;
    preamble.End = 0;
    preamble.DoneStart = preamble.DoneEnd = 0;
    preamble.Kind = Kind;
#endif

    if (IsTimer != 0) {
#ifdef RDCU_IP_PREAMBLE
        if (preamble.Start != 0) {
            preamble.RegisterStart = RdcuIoTrNow();
        }
#endif
        Env->Lock();
        registered = IsRegister(IS_DPC_BATCH, 1);
        Env->Unlock();
#ifdef RDCU_IP_PREAMBLE
        if (preamble.Start != 0) {
            preamble.Registered = RdcuIoTrNow();
            preamble.Timer.Start = preamble.Timer.End = 0;
            (void)IsWatchScan(0, 0, IS_DPC_BATCH, 1, &preamble.Timer);
            preamble.Watched = RdcuIoTrNow();
        } else
#endif
        {
            (void)IsWatchScan(0, 0, IS_DPC_BATCH, 1, 0);
        }
    }
    for (count = 0; count < IS_DPC_BATCH && (io = Env->Pop(0)) != 0; count++) {
        IsAnswer(io, RDCUMS_IP_S_NO_DEVICE);
    }
    more |= count == IS_DPC_BATCH;
#if defined(RDCU_IOTR) && defined(RDCUCL_LOG_E9)
    stopped = count;
#endif
#ifdef RDCU_IP_PREAMBLE
    if (preamble.Start != 0) {
        preamble.Stopped = RdcuIoTrNow();
    }
#endif
    for (;;) {
        Env->Lock();
        IsDispatching = 1;
#ifdef RDCU_IP_PREAMBLE
        if (preamble.Start != 0 && actions == 0 && dispatched == 0) {
            preamble.End = RdcuIoTrNow();
        }
#endif
        if (actions < IS_DPC_BATCH && (b = IsAsyncPop()) != 0) {
#if defined(RDCU_IOTR) && defined(RDCUCL_LOG_E9)
            if (measure) {
                retired += b->AsyncAction == IS_ASYNC_DONE;
            }
#endif
#ifdef RDCU_IP_PREAMBLE
            /* Only the first action can follow the preamble without other
               dispatch work in the paired DONE span. */
            IsAsyncRun(b, preamble.Start != 0 && Kind == RDCU_IP_PRE_INLINE &&
                          actions == 0 && dispatched == 0 ? &preamble : 0);
#else
            IsAsyncRun(b);
#endif
            actions++;
            continue;
        }
        if (dispatched == IS_DPC_BATCH) {
            IsDispatching = 0;
            Env->Unlock();
            break;
        }
        for (r = IsRecs; r != 0; r = r->Next) {
            if (!IsStopped(r) && r->WaitHead != 0 && r->FreeBlocks != 0) {
                break;
            }
        }
        if (r != 0) {
            RDCUMS_INST *inst = r->Inst;
            io = IsPopWait(r);
            IsBorrow(r, io);
            r->Submitting++;
            Env->Unlock();
            IsSubmit(io, inst, 1, 0);
        } else {
            if (IsTimer != 0) {
                io = IsPopIngress();
                if (io == 0 && registered < IS_DPC_BATCH) {
                    registered += IsRegister(IS_DPC_BATCH - registered, 1);
                    io = IsPopIngress();
                }
            } else {
                io = IsPopRawIngress();
            }
            if (io == 0) {
                IsDispatching = 0;
                Env->Unlock();
                break;
            }
            Env->Unlock();
#ifdef RDCU_IOTR
            if (io->TraceAccepted != 0) {
                RdcuIoTrSpan(RDCU_IOT_INGRESS, io->TraceAccepted, RdcuIoTrNow());
                RdcuIoTrGap(RDCU_IOT_TURN, io->TraceTurnFrom, io->TraceAccepted);
            }
#endif
            IsTake(io);
        }
        dispatched++;
    }
    more |= registered == IS_DPC_BATCH || dispatched == IS_DPC_BATCH ||
            actions == IS_DPC_BATCH;
    if (IsTimer != 0) {
        (void)IsWatchScan(0, 0, 0, 0, 0);
    }
#ifdef RDCU_IP_PREAMBLE
    if (preamble.Start != 0) {
        RdcuIoPerfPreamble(&preamble);
    }
#endif
#ifdef RDCU_IOTR
    sweep = IsSweep();
    after = RdcuIoTrDepth();
    RdcuIoTrTurn(RDCU_IOT_IOS, start,
#ifdef RDCUCL_LOG_E9
                 stopped + dispatched + actions + IsTraceRegistered + IsTraceSwept + IsTraceExpired - popped,
                 retired, sweep || more || IsTraceWatchBudget != watchdog,
#else
                 0, 0, sweep || more,
#endif
                 depth <= 1 && after <= 1 && (depth == 1 || after == 1));
    return sweep || more;
#else
    return IsSweep() || more;
#endif
}

/* Serialized unit work, no lower lock held. Match the instance and
   generation by identity so removal and reuse cannot open a newer fence. */
static void IsQualified(RDCUMS_INST *Inst, ULONG Generation)
{
    RDCUMS_IS_REC *r;
    int current = 1;
    int released = 0;

    Env->Lock();
    for (r = IsRecs; r != 0; r = r->Next) {
        if (r->Inst == Inst && r->FenceGen == Generation &&
            (r->Closed || r->FenceUnsafe || r->Gen != r->FenceStamp)) {
            current = 0;
        }
    }
    if (current) {
        for (r = IsRecs; r != 0; r = r->Next) {
            if (r->Inst == Inst && r->FenceGen == Generation) {
                r->FenceGen = 0;
                released = 1;
            }
        }
    }
    Env->Unlock();
    if (released) {
        Env->Log("rdcumsis: qualified recovery generation %lu\n", Generation, 0);
        Env->Kick();
    }
}

/* Side work, side lock held. All outstanding private owners and
   terminal publications of this device must be accounted for first. */
static RDCUMS_IS_REC *IsFindQualification(void)
{
    RDCUMS_IS_REC *r;
    RDCUMS_IS_REC *peer;

    for (r = IsRecs; r != 0; r = r->Next) {
        if (r->Closed || r->FenceGen == 0 || r->FenceStarted || r->Unit == 0) {
            continue;
        }
        for (peer = IsRecs; peer != 0; peer = peer->Next) {
            if (peer->Inst == r->Inst && peer->FenceGen == r->FenceGen &&
                (peer->Closed || peer->FenceUnsafe || peer->Gen != peer->FenceStamp ||
                 peer->HoldingIo != 0 ||
                 peer->InUse != 0 || peer->AckInUse != 0)) {
                break;
            }
        }
        if (peer == 0) {
            return r;
        }
    }
    return 0;
}

void RdcuMsIsWork(void)
{
    RDCUMS_IS_REC *r;
    RDCUMS_IS_BLK *b;
    IS_BRIDGE *bridge;
    RDCUMS_IS_IO *failed;
    RDCUMS_IS_IO *io;
    int ack;
    ULONG gen;
    RDCUMS_INST *inst;
    RDCUMS_IS_REC *peer;

    for (;;) {
        Env->Lock();
        bridge = IsBridgeGarbage;
        if (bridge != 0) {
            IsBridgeGarbage = bridge->Next;
            Env->Unlock();
            IsFreeBridge(bridge);
            continue;
        }
        b = IsReserveGarbage;
        if (b != 0) {
            IsReserveGarbage = b->Next;
            Env->Unlock();
            IsFreeBlock(b);
            continue;
        }
        b = IsHandbackHead;
        if (b != 0) {
            IsHandbackHead = b->HandbackNext;
            b->HandbackNext = 0;
            Env->Unlock();
            Env->Log("rdcumsis: IOP %lu late handback attempt %lu\n",
                     b->Req.Timing.Id, b->Req.Timing.Attempt);
            Env->Log("rdcumsis: unit %lu late transport handback, retained %lu\n",
                     b->Record->Number, (unsigned long)b->TransportKept);
            IsDrop(b);
            continue;
        }
        r = IsFindQualification();
        if (r != 0) {
            gen = r->FenceGen;
            inst = r->Inst;
            for (peer = IsRecs; peer != 0; peer = peer->Next) {
                if (peer->Inst == inst && peer->FenceGen == gen) {
                    peer->FenceStarted = 1;
                }
            }
            r->Submitting++;
            Env->Unlock();
            (void)RdcuMsStartQualification(inst, gen, IsQualified);
            Env->Lock();
            r->Submitting--;
            Env->Unlock();
            continue;
        }
        for (r = IsRecs; r != 0; r = r->Next) {
            if (!r->Closed && (r->AckRefill || (r->Refill && r->Blocks < IsSideTarget(r)) ||
                              (r->BridgeRefill && r->BridgeBlocks < IsBridgeTarget(r)))) {
                break;
            }
        }
        if (r == 0) {
            IsWorkQueued = 0;
            Env->Unlock();
            return;
        }
        if (r->BridgeRefill && r->BridgeBlocks < IsBridgeTarget(r)) {
            r->BridgeRefill = 0;
            Env->Inc(&r->Calls);
            Env->Unlock();
            bridge = IsAllocBridge(r);
            Env->Lock();
            if (!r->Closed && bridge != 0) {
                bridge->Next = r->FreeBridge;
                r->FreeBridge = bridge;
                r->BridgeBlocks++;
                r->BridgeRefill = r->BridgeBlocks < IsBridgeTarget(r);
                bridge = 0;
            }
            Env->Unlock();
            if (bridge != 0) {
                IsFreeBridge(bridge);
            }
            (void)Env->Dec(&r->Calls);
            Env->Kick();
            continue;
        }
        ack = r->AckRefill;
        if (ack) {
            r->AckRefill = 0;
        } else {
            r->Refill = 0;
        }
        Env->Inc(&r->Calls);
        Env->Unlock();
        b = IsAllocBlock(r, ack ? 0UL : r->BounceRoom);
        failed = 0;
        Env->Lock();
        if (!r->Closed) {
            if (ack) {
                if (b != 0 && !r->AckBusy && r->AckBlock == 0) {
                    r->AckBlock = b;
                    r->AckRefill = 0;
                    b = 0;
                }
            } else if (b != 0 && r->Blocks < IsSideTarget(r)) {
                b->Next = r->FreeBlocks;
                r->FreeBlocks = b;
                r->Blocks++;
                r->Refill = r->Blocks < IsSideTarget(r);
                b = 0;
            } else if (r->Blocks == 0) {
                failed = r->WaitHead;
                r->WaitHead = r->WaitTail = 0;
            }
        }
        Env->Unlock();
        if (b != 0) {
            IsFreeBlock(b);
        }
        while (failed != 0) {
            io = failed;
            failed = io->Next;
            IsAnswer(io, RDCUMS_IP_S_MEMORY_ERROR);
        }
        (void)Env->Dec(&r->Calls);
        Env->Kick();
    }
}

/* ------------------------------------------------------------------ */
/* The completion (work context)                                      */
/* ------------------------------------------------------------------ */

/* Completion in work context, the lock held. The unit core can fold
   BUSY, TASK SET FULL and short GOOD into an unsensed error. Permanent
   sense takes precedence over an unsensed error. */
static int IsRetryable(const RDCUMS_IS_IO *Io, const RDCUMS_REQ *Done)
{
    RDCU_SCMD_SENSE sense;
    unsigned int st = Done->Status & 0x3FU;

    if (Io->HasSrb || (Io->Ior.Func != RDCUMS_IP_READ && Io->Ior.Func != RDCUMS_IP_WRITE &&
        Io->Ior.Func != RDCUMS_IP_FLUSH && Io->Ior.Func != RDCUMS_IP_FLUSH_DISCARD)) {
        return 0;
    }
    if (st == RDCUMS_S_SUCCESS) {
        return Done->Transferred < Done->DataLength;
    }
    if (st != RDCUMS_S_ERROR) {
        return 0;
    }
    if (!(Done->Status & RDCUMS_S_SENSE_VALID) ||
        RdcuScmdSense(Done->Sense, Done->SenseLength, &sense) == RDCU_SCMD_SENSE_NONE) {
        return 1;
    }
    if (sense.Key == 3U) {
        return Io->MediumRetried ? 0 : 2;
    }
    return (sense.Key == 6U && sense.Asc != 0x28U) ||
           (sense.Key == 2U && sense.Asc == 4U && sense.Ascq == 1U) ||
           sense.Key == 0x0BU;
}

/* Serialized completion work. A failed write with clean task end
   still needs a confirmed refusal to establish its disposition. */
static int IsDispositionKnown(const RDCUMS_REQ *Done, int Write)
{
    unsigned long proof = Done->Proof.Flags;
    RDCU_SCMD_SENSE sense;

    if ((proof & RDCUST_HANDBACK) == 0) {
        return 0;
    }
    if ((proof & RDCUST_NEVER_STARTED) != 0) {
        return 1;
    }
    if ((Done->Status & 0x3FU) != RDCUMS_S_ERROR || Done->ScsiStatus != 0x02 ||
        (proof & (RDCUST_TASK_ENDED | RDCUST_PROGRESS | RDCUST_UNCERTAIN)) !=
                  RDCUST_TASK_ENDED) {
        return 0;
    }
    if (!Write) {
        return 1;
    }
    /* Preserve final media-change and write-protection refusals. */
    return Done->Transferred == 0 && (Done->Status & RDCUMS_S_SENSE_VALID) != 0 &&
           RdcuScmdSense(Done->Sense, Done->SenseLength, &sense) != RDCU_SCMD_SENSE_NONE &&
           !sense.Deferred && (sense.Given & RDCU_SCMD_GIVEN_ASC) != 0 &&
           ((sense.Key == 6U && sense.Asc == 0x28U) ||
            (sense.Key == 7U && sense.Asc == 0x27U));
}

/* Serialized completion work, side lock held. Recovery eligibility
   is not proof to replay, and IOS has not yet received failed data. */
static int IsTimedRetryable(const RDCUMS_IS_IO *Io, const RDCUMS_REQ *Done)
{
    RDCU_SCMD_SENSE sense;
    unsigned int st = Done->Status & 0x3FU;
    unsigned long proof = Done->Proof.Flags;
    int sensed;
    int read = Io->Ior.Func == RDCUMS_IP_READ;

    if (Io->HasSrb || (!read && Io->Ior.Func != RDCUMS_IP_WRITE &&
        Io->Ior.Func != RDCUMS_IP_FLUSH && Io->Ior.Func != RDCUMS_IP_FLUSH_DISCARD) ||
        (proof & RDCUST_HANDBACK) == 0 || Io->Stamp != Io->Rec->Gen ||
        Io->Rec->FenceGen) {
        return 0;
    }
    IsZero(&sense, sizeof(sense));
    sensed = (Done->Status & RDCUMS_S_SENSE_VALID) != 0 &&
             RdcuScmdSense(Done->Sense, Done->SenseLength, &sense) != RDCU_SCMD_SENSE_NONE;
    if (st == RDCUMS_S_RESOURCE && (proof & RDCUST_NEVER_STARTED) != 0) {
        return Io->Retries < 3 ? 1 : 0;
    }
    if (st == RDCUMS_S_ERROR && (proof & RDCUST_NEVER_STARTED) != 0 &&
        ((!sensed && (Done->ScsiStatus == 0x08 || Done->ScsiStatus == 0x28)) ||
         (sensed && ((sense.Key == 6U && sense.Asc != 0x28U) ||
                     (sense.Key == 2U && sense.Asc == 4U && sense.Ascq == 1U))))) {
        return Io->Retries < 3 ? 1 : 0;
    }
    if (Io->Replayed) {
        return 0;
    }
    if (Io->Ior.Func == RDCUMS_IP_WRITE) {
        return st == RDCUMS_S_ERROR && sensed && sense.Key == 0x0BU &&
               (proof & RDCUST_NEVER_STARTED) != 0 ? 3 : 0;
    }
    if ((proof & (RDCUST_TASK_ENDED | RDCUST_REPLAY_SAFE)) !=
                 (RDCUST_TASK_ENDED | RDCUST_REPLAY_SAFE)) {
        return 0;
    }
    if (st == RDCUMS_S_SUCCESS && Done->Transferred < Done->DataLength) {
        return read ? 3 : 0;
    }
    if (st != RDCUMS_S_ERROR) {
        return 0;
    }
    if (sensed && sense.Key == 0x0BU) {
        return 3;
    }
    return read && (!sensed || sense.Key == 3U) ? 3 : 0;
}

/* Completion in work context or the calldown DPC, side lock held.
   Leave the IOP visible to IOS and removal during the pause. Its
   private block survives an early answer on either route. */
static int IsRetry(RDCUMS_IS_BLK *b, int Kind)
{
    static const unsigned long delays[] = { 100UL, 500UL, 1000UL };
    RDCUMS_IS_REC *r = b->Record;
    RDCUMS_IS_IO *io = b->Io;
    int timed = io->TimingId != 0;
    int replay = timed && Kind == 3;
    unsigned long delay = replay ? 0UL : delays[io->Retries];
    unsigned long now;
    unsigned long active;
    unsigned long elapsed;
    unsigned long reason = ((unsigned long)b->Req.Status << 8) | b->Req.ScsiStatus;
    unsigned long count;
    RDCUCL_STATUS st;
    int taken;

    if (timed) {
        now = Env->Now();
        if (delay > io->RetryCredit ||
            RDCUST_LEFT(now + delay, io->DeadlineMs) <
                (LONG)(RDCUST_RESERVE(&b->Req.Timing) + RDCUST_MIN_ACTIVE_MS)) {
            return 0;
        }
        if (replay && (b->Req.Proof.Flags & RDCUST_DISPATCHED) != 0) {
            active = b->Req.Proof.ActiveMs;
            elapsed = now - b->Req.Proof.DispatchMs;
            if (elapsed >= active || active - elapsed < RDCUST_MIN_ACTIVE_MS) {
                return 0;
            }
            b->Req.Timing.ActiveMs = active - elapsed;
        } else if (replay && (io->Ior.Func != RDCUMS_IP_WRITE ||
                              (b->Req.Proof.Flags & RDCUST_NEVER_STARTED) == 0)) {
            return 0;
        }
        if (replay) {
            io->Replayed = 1;
        } else {
            io->RetryCredit -= delay;
        }
        b->Req.Timing.AdmissionMs = io->RetryCredit;
    }
    if (!replay) {
        io->Retries++;
    }
    if (Kind == 2) {
        io->MediumRetried = 1;
    }
    if ((b->Req.Flags & RDCUMS_RQ_ASYNC_DISK) != 0) {
        IsAsyncQueue(b, IS_ASYNC_RETRY, Env->Now() + delay);
        Env->Unlock();
        return 1;
    }
    if (delay != 0) {
        Env->Unlock();
        Env->RetryPause(delay);
        Env->Lock();
    }
    io = b->Io;
    if (io == 0 || IsStopped(r)) {
        return 0;
    }
    if (timed && (io->Stamp != r->Gen || r->FenceGen ||
        RDCUST_LEFT(Env->Now(), io->DeadlineMs) <
            (LONG)(RDCUST_RESERVE(&b->Req.Timing) + RDCUST_MIN_ACTIVE_MS))) {
        return 0;
    }
    io->PieceRetried = 1;
    if (timed) {
        b->Req.Timing.Attempt = ++io->Attempt;
        io->PortWait = 0;
    }
    /* The cursor and private write bytes still belong to this piece.
       Put its retry ahead of later requests so writes keep their order. */
    b->Req.Flags |= RDCUMS_RQ_CONTINUE_IO;
    b->Req.Status = 0;
    b->Req.ScsiStatus = 0;
    b->Req.SenseLength = 0;
    b->Req.Transferred = 0;
    r->Submitting++;
    IsRearm(io);
    count = (unsigned long)Env->Inc(&r->Counts.Retries);
    Env->Unlock();
    if (IsLogCount(count)) {
        Env->Log("rdcumsis: unit %lu: retrying IOP piece, status/scsi %04lx\n", r->Number, reason);
    }
    st = RdcuMsSubmit(r->Inst, &b->Req);
    Env->Lock();
    r->Submitting--;
    if (st == RDCUCL_OK) {
        Env->Unlock();
        return 1;
    }
    taken = b->Io != 0 && IsUngive(r, io, 0);
    Env->Unlock();
#if defined(RDCUMS_WD_BOOT)
    IsBootRelease(b->BootTracked ? r : 0, 0);
#endif
    if (taken) {
        IsAnswer(io, st == RDCUCL_E_REFUSED ? RDCUMS_IP_S_NO_DEVICE : RDCUMS_IP_S_INVALID_COMMAND);
    } else {
        IsReturn(b, 0);
    }
    return 1;
}

/* Serialized unit work or the calldown DPC, no lock held. Expiry
   can detach an outstanding block. Unlinking under the side lock
   gives this completion sole ownership of the IOP. */
static void IsComplete(RDCUMS_REQ *Done)
{
    RDCUMS_IS_BLK *b = (RDCUMS_IS_BLK *)Done->Context;
    RDCUMS_IS_IO *Io;
    RDCUMS_REQ *Req;
    RDCUMS_IS_REC *r;
    unsigned int status;
    unsigned long block;
    unsigned long got;
    unsigned int n;
    RDCUMS_UNIT *unit;
    RDCUMS_INST *inst;
    int retry;
    int timed;
    int write;
#if defined(RDCUMS_WD_BOOT)
    RDCUMS_IS_REC *record = b->BootTracked ? b->Record : 0;
#endif

    /* the IOP taken back from the list of those given, unless the side has
       answered it already (questions 934 and 935): then the block alone is
       left, nothing of the IOP read */
    Env->Lock();
    Io = b->Io;
#ifdef RDCU_IOS_PERF
    if ((Done->Flags & RDCUMS_RQ_ASYNC_DISK) == 0 && Done->TraceEngineDone != 0) {
        RdcuIoTrSpan(RDCU_IOT_HANDOFF, Done->TraceEngineDone, RdcuIoTrNow());
        if (Io != 0) {
            Io->TracePreviousDone = Done->TraceEngineDone;
        }
    }
#endif
    /* Data-out alone also describes pass-through commands such as
       MODE SELECT. Apply the block-write rule to media writes. */
    write = Io != 0 && !Io->HasSrb ? Io->Ior.Func == RDCUMS_IP_WRITE :
            Done->Cdb[0] == 0x0A || /* WRITE (6) */
            Done->Cdb[0] == RDCU_SCMD_OP_WRITE10 ||
            Done->Cdb[0] == RDCU_SCMD_OP_WRITE12 ||
            Done->Cdb[0] == RDCU_SCMD_OP_WRITE16 ||
            Done->Cdb[0] == 0x2E || Done->Cdb[0] == 0xAE || /* WRITE AND VERIFY */
            Done->Cdb[0] == 0x8E;
    if (Io != 0 && b->Launched != 0) {
        Io->GivenOnce = 1;
    }
    if (Io != 0 && !IsStopped(Io->Rec) && Io->TimingId != 0 &&
        (IsTimedLeft(Io, Env->Now()) <= 0 || (Done->Status & 0x3FU) == RDCUMS_S_TIMEOUT ||
         (Done->Status & 0x3FU) == RDCUMS_S_ISOLATED)) {
        if (!IsDispositionKnown(Done, write)) {
            IsFence(Io->Rec);
            IsRetireReserve(b);
        }
        if ((Done->Proof.Flags & RDCUST_NEVER_STARTED) == 0) {
            Io->GivenOnce = 1;
        }
        IsRegrantWake(Io);
        if (IsUngive(Io->Rec, Io, 1)) {
            Env->Unlock();
            IsAnswer(Io, RDCUMS_IP_S_TIME_OUT);
            Env->Lock();
        }
        Io = 0;
    }
    if (IsDiskRetry && !b->AsyncNoRetry && Io != 0 && !IsStopped(Io->Rec) && Io->TimingId != 0) {
        Io->RetryCredit -= Done->Proof.AdmissionMs < Io->RetryCredit ?
                           Done->Proof.AdmissionMs : Io->RetryCredit;
        retry = IsTimedRetryable(Io, Done);
        if (retry != 0 && IsRetry(b, retry)) {
            return;
        }
        Io = b->Io;
    }
    if (IsDiskRetry && Io != 0 && !IsStopped(Io->Rec) &&
        Io->TimingId == 0 && Io->Retries < 3 && (retry = IsRetryable(Io, Done)) != 0) {
        if (IsRetry(b, retry)) {
            return;
        }
        Io = b->Io;
    }
    if (Io != 0 && IsStopped(Io->Rec)) {
        if (IsUngive(Io->Rec, Io, 1)) {
            Env->Unlock();
            IsAnswer(Io, RDCUMS_IP_S_NO_DEVICE);
            Env->Lock();
        }
        Io = 0;
    }
    if (Io != 0) {
        /* Fence before letting a follower reach the unit. */
        if (Io->TimingId != 0 &&
            ((Done->Status & 0x3FU) == RDCUMS_S_KEPT ||
             ((write || Done->Direction == RDCUMS_DIR_OUT ||
               Done->Cdb[0] == 0x35 || Done->Cdb[0] == 0x91) &&
              ((Done->Status & 0x3FU) != RDCUMS_S_SUCCESS || Done->Transferred < Done->DataLength) &&
              !IsDispositionKnown(Done, write)))) {
            IsFence(Io->Rec);
        }
        if (!IsUngive(Io->Rec, Io, 0)) {
            Io = 0;
        }
    } else if (b->Room == 0 && (Done->Status & 0x3FU) == RDCUMS_S_ISOLATED) {
        IsRetireReserve(b);
    }
#ifdef RDCU_IOS_PERF
    IsPerfDone(b);
#endif
    Env->Unlock();
    if (Io == 0) {
        int kept = (Done->Status & 0x3F) == RDCUMS_S_KEPT;

        if (kept) {
            (void)Env->Inc(&IsKeptBlocks);
            Env->Log("rdcumsis: a transfer kept by the layer below after its IOP was answered; its %lu bytes kept\n",
                     b->Room, 0);
        }
#if defined(RDCUMS_WD_BOOT)
        IsBootRelease(record, kept);
#endif
        IsReturn(b, kept);
        return;
    }
#if defined(RDCUMS_WD_BOOT)
    IsBootRelease(record, (Done->Status & 0x3F) == RDCUMS_S_KEPT);
#endif
    Req = &Io->Req;
    r = Io->Rec;
    timed = Io->TimingId != 0;
    Req->Status = Done->Status;
    Req->ScsiStatus = Done->ScsiStatus;
    Req->SenseLength = Done->SenseLength;
    Req->Transferred = Done->Transferred;
    if ((Done->Status & 0x3FU) == RDCUMS_S_KEPT) {
        if (timed) {
            Env->Lock();
            b->Io = 0;
            Env->Unlock();
        }
        Io->Blk = 0;
        Env->Inc(&IsKeptBlocks);
        Env->Log("rdcumsis: unit %lu: a transfer kept by the layer below; its %lu bytes kept\n",
                 (unsigned long)r->Number, b->Room);
        IsReturn(b, 1);
        Req->SenseLength = 0;
        Req->Status &= (UCHAR)~RDCUMS_S_SENSE_VALID;
        Req->Transferred = 0;
    } else if ((Done->Status & 0x3FU) == RDCUMS_S_NO_DEVICE || IsStopped(r)) {
        IsAnswer(Io, RDCUMS_IP_S_NO_DEVICE);
        return;
    } else {
        if (timed) {
            Env->Lock();
        }
        if (Req->SenseLength > sizeof(Io->Sense)) {
            Req->SenseLength = (UCHAR)sizeof(Io->Sense);
        }
        RdcuMemCopy(Io->Sense, b->Sense, Req->SenseLength);
        got = Req->Transferred < b->Req.DataLength ? Req->Transferred : b->Req.DataLength;
        Req->Transferred = got;
        if (got != 0 && Req->Direction == RDCUMS_DIR_IN) {
#ifdef RDCU_IOTR
            RDCU_IOTICK scatter = Io->TraceAccepted != 0 ? RdcuIoTrNow() : 0;
#endif
            if (IsScatterPiece(Io)) {
                if (!RdcuMsIpCopyPiece(&Io->Ior, r->Fields.BlockSize, &Io->Cur, b + 1, got, 0)) {
                    if (timed) {
                        Env->Unlock();
                    }
                    IsAnswer(Io, RDCUMS_IP_S_MEDIA_ERROR);
                    return;
                }
            } else if (Io->SrbScatter) {
                RdcuMsIpListCopy((const RDCUMS_IP_SG *)Io->Ior.Buffer, 2048UL, (unsigned char *)(b + 1), Req->DataLength, got, 0);
            } else {
                RdcuMemCopy(Req->Data, b + 1, got);
            }
#ifdef RDCU_IOTR
            if (scatter != 0) {
                Io->TraceScatterEnd = RdcuIoTrNow();
                RdcuIoTrSpan(RDCU_IOT_SCATTER, scatter, Io->TraceScatterEnd);
            }
#endif
        }
#ifdef RDCU_IOTR
        else if (Io->TraceAccepted != 0) {
            Io->TraceScatterEnd = RdcuIoTrNow();
        }
#endif
        if (timed) {
            Env->Unlock();
        }
    }
    if (IsStopped(r)) {
        IsAnswer(Io, RDCUMS_IP_S_NO_DEVICE);
        return;
    }
    if (Io->HasSrb && r->Kind == RDCUMS_IP_CD) {
        IsSrbDone(Io);
        return;
    }
    status = RdcuMsIpStatus(Req->Status, Io->Sense, Req->SenseLength);
    if ((Req->Flags & RDCUMS_RQ_ASYNC_DISK) != 0 &&
        Req->Status == RDCUMS_S_ERROR && Req->ScsiStatus == 0x08 &&
        IsDispositionKnown(Done, write)) {
        status = RDCUMS_IP_S_TIME_OUT;
    }
    if (status == RDCUMS_IP_S_SUCCESS && Req->Transferred == Req->DataLength &&
        (Io->TimingId != 0 ? Io->PieceRetried != 0 : Io->Retries != 0)) {
        Io->Recovered = 1;
    }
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
    block = r->Fields.BlockSize;
    if (!RdcuMsIpAdvance(&Io->Ior, block, &Io->Cur, Io->PieceBytes)) {
        IsAnswer(Io, RDCUMS_IP_S_MEDIA_ERROR);
        return;
    }
    Env->Lock();
    unit = IsStopped(r) ? 0 : r->Unit;
    inst = r->Inst;
    Env->Unlock();
    if (unit == 0) {
        IsAnswer(Io, RDCUMS_IP_S_NO_DEVICE);
        return;
    }
    n = IsPlanPiece(Io, unit);
    if (n != RDCUMS_IP_GO) {
        IsAnswer(Io, n == RDCUMS_IP_END ? RDCUMS_IP_S_SUCCESS : RDCUMS_IP_S_MEDIA_ERROR);
        return;
    }
#ifdef RDCU_IOTR
    Io->TraceScatterEnd = 0;
#endif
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
        r->Draining = 0;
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
    if (r->Closed) {
        Env->Unlock();
        return RDCUMS_IS_AEP_FAILURE;
    }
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
    /* Once IOS accepted an insert, track its DCB through unconfiguration
       even if the unit closed while the service ran. */
    if (r->State == RDCUMS_IS_ST_ASKED) {
        r->Dcb = A->Dcb != r->InqDcb ? A->Dcb : 0;
        r->State = RDCUMS_IS_ST_LIVE;
    }
    Env->Unlock();
    Env->Trace("rdcumsis: unit %lu: its DCB %08lx configured\n", (unsigned long)r->Number, IsWord(A->Dcb));
    return RDCUMS_IS_AEP_SUCCESS;
}

/* IOS keeps the physical DCB alive through its pending notice. */
static int IsDcbMatch(const RDCUMS_IS_AEP *A, const RDCUMS_IS_REC *r)
{
    return A->Dcb != 0 && r->State == RDCUMS_IS_ST_LIVE &&
           A->Dcb == (r->Dcb != 0 ? r->Dcb : r->InqDcb);
}

/* One locked claim per IOP. Invoke each callback after unlocking so another
   AEP, calldown or late handback can run while IOS processes the answer. */
static unsigned long IsDrain(RDCUMS_IS_REC *r, int Ingress)
{
    RDCUMS_IS_IO *io;
    unsigned long given = 0;
    unsigned long total = 0;

    for (;;) {
        Env->Lock();
        if (r->WaitHead != 0) {
            io = IsClaim(&r->WaitHead, &r->WaitTail, 0, 0, 1);
        } else if (r->Given != 0) {
            io = IsClaim(&r->Given, 0, 0, 0, 1);
            given++;
        } else {
            RDCUMS_IS_IO **pp = &IsIngressHead;
            RDCUMS_IS_IO *prev = 0;

            while (*pp != 0 && (*pp)->Rec != r) {
                prev = *pp;
                pp = &prev->Next;
            }
            if (*pp != 0) {
                io = IsClaim(pp, &IsIngressTail, prev, 0, 1);
            } else {
                io = Ingress ? IsClaim(0, 0, 0, r, 1) : 0;
            }
        }
        Env->Unlock();
        if (io == 0) {
            return Ingress ? total : given;
        }
        IsAnswer(io, RDCUMS_IP_S_NO_DEVICE);
        total++;
    }
}

/* The only wait in the pending notice is outside the side's lock. IOS
   can issue timer events and voltrack can call down again in the gap. */
static void IsPendUnconfig(RDCUMS_IS_AEP *A, RDCUMS_IS_REC *r)
{
    unsigned long drives, pending, seen = 0;
    unsigned long start, now, drained, base, total;
    unsigned int drive;
    int noted = 0;
    long result;
    long last[26];

    Env->Lock();
    if (!IsDcbMatch(A, r)) {
        Env->Unlock();
        return;
    }
    base = (unsigned long)*(volatile long *)&r->DrainAnswers;
    r->Draining = 1;
    start = Env->Now();
    Env->Unlock();

    drives = Env->Drives(A->Dcb);
    Env->Trace("rdcumsis: unit %lu: hold start, DCB %08lx\n", r->Number, IsWord(A->Dcb));
    Env->Trace("rdcumsis: unit %lu: hold drive mask %08lx\n", r->Number, drives);
    drained = IsDrain(r, 1);
    for (pending = drives; pending != 0;) {
        for (drive = 0; drive < 26U; drive++) {
            unsigned long bit = 1UL << drive;

            if ((pending & bit) == 0) {
                continue;
            }
            result = Env->QueryVolume(drive);
            if ((seen & bit) == 0 || result != last[drive]) {
                Env->Trace("rdcumsis: hold drive %lu query %08lx\n", drive, (unsigned long)result);
                last[drive] = result;
                seen |= bit;
            }
            if (result == 0) {
                pending &= ~bit;
            }
        }
        if (pending == 0) {
            break;
        }
        Env->Lock();
        now = Env->Now();
        Env->Unlock();
        if (!noted && now - start >= 60000UL) {
            noted = 1;
            /* The diagnostic build also sends this log line to port E9. */
            Env->Log("rdcumsis: unit %lu: removal still held after 60 s, drives %08lx\n", r->Number, pending);
        }
        Env->RetryPause(1000UL);
    }
    total = (unsigned long)*(volatile long *)&r->DrainAnswers - base;
    Env->Trace("rdcumsis: hold 17h answers: drained %lu, other %lu\n", drained, total - drained);
    Env->Trace("rdcumsis: unit %lu: hold released, DCB %08lx\n", r->Number, IsWord(A->Dcb));
}

/* A DCB of the side's at AEP_UNCONFIG_DCB: the I/O Supervisor ends it
   (section 2.12); nothing of it is written after. */
static void IsUnconfig(RDCUMS_IS_AEP *A, RDCUMS_IS_REC *r)
{
    int ended = 0;

    Env->Lock();
    if (IsDcbMatch(A, r)) {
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

/* IOS timeout event, the lock held on entry so completion cannot give
   IOS its IOP back before the timer write. Log with scalar snapshots. */
static unsigned int IsTimeoutRearm(RDCUMS_IS_IO *Io)
{
    RDCUMS_IS_REC *r = Io->Rec;
    unsigned long number = r->Number;
    unsigned long age = Env->Now() - Io->PieceStarted;
    unsigned long count;

    IsRearm(Io);
    count = (unsigned long)Env->Inc(&r->Counts.TimeoutRearms);
    Env->Unlock();
    if (IsLogCount(count)) {
        Env->Log("rdcumsis: unit %lu: IOS timeout re-armed at %lu ms\n", number, age);
    }
    return RDCUMS_IS_AEP_SUCCESS;
}

/* IOS timeout event, takes the lock. Claim our IOP while the core has a
   chance to finish its piece. IOS may notify us before a single core
   stage can finish (record 0079). */
static unsigned int IsTimeout(RDCUMS_IS_AEP *A)
{
    RDCUMS_IS_REC *r;
    RDCUMS_IS_IO *Io = 0;
    RDCUMS_IS_IO **pp;
    RDCUMS_IS_IO *prev;
    unsigned int status = RDCUMS_IP_S_TIME_OUT;

    if (A->Iop == 0) {
        return RDCUMS_IS_AEP_FAILURE;
    }
    if (IsTimer != 0) {
        return IsWatchScan(A->Iop, 0, 1, 0, 0) ? RDCUMS_IS_AEP_SUCCESS : RDCUMS_IS_AEP_FAILURE;
    }
    Env->Lock();
    for (r = IsRecs; r != 0 && Io == 0; r = r->Next) {
        for (pp = &r->Given; *pp != 0; pp = &(*pp)->GivenNext) {
            if ((*pp)->Iop == A->Iop) {
                Io = *pp;
                if (!IsStopped(r) && Env->Now() - Io->PieceStarted < IS_PIECE_MS) {
                    return IsTimeoutRearm(Io);
                }
                (void)IsClaim(pp, 0, 0, 0, 1);
                if (IsStopped(r)) {
                    status = RDCUMS_IP_S_NO_DEVICE;
                }
                break;
            }
        }
        if (Io == 0) {
            prev = 0;
            for (pp = &r->WaitHead; *pp != 0; pp = &(*pp)->Next) {
                if ((*pp)->Iop == A->Iop) {
                    Io = *pp;
                    if (!IsStopped(r) && Env->Now() - Io->PieceStarted < IS_PIECE_MS) {
                        return IsTimeoutRearm(Io);
                    }
                    (void)IsClaim(pp, &r->WaitTail, prev, 0, 1);
                    if (IsStopped(r)) {
                        status = RDCUMS_IP_S_NO_DEVICE;
                    }
                    break;
                }
                prev = *pp;
            }
        }
    }
    Env->Unlock();
    if (Io == 0) {
        return RDCUMS_IS_AEP_FAILURE;
    }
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
    case RDCUMS_IS_AEP_PEND_UNCONFIG_DCB:
    case RDCUMS_IS_AEP_UNCONFIG_DCB:
        if (rec != 0
#if defined(RDCUMS_WD_BOOT)
            && !RdcuMsWdBootKeep(rec)
#endif
            ) {
            if (A->Func == RDCUMS_IS_AEP_PEND_UNCONFIG_DCB) {
                IsPendUnconfig(A, rec);
            } else {
                IsUnconfig(A, rec);
            }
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

/* Work, before publication of a record. */
static void IsFillReserve(RDCUMS_IS_REC *r)
{
    while (r->Blocks < IsSideTarget(r)) {
        RDCUMS_IS_BLK *b = IsAllocBlock(r, r->BounceRoom);

        if (b == 0) {
            break;
        }
        b->Next = r->FreeBlocks;
        r->FreeBlocks = b;
        r->Blocks++;
    }
}

/* Work, before publication. A partially built pool cannot advertise a
   DCB. An impossible request is rejected before trying any allocation. */
static int IsFillDiskPools(RDCUMS_IS_REC *r)
{
    ULONG room = r->BounceRoom;
    ULONG side;
    ULONG bridge;
    unsigned int sides = IsSideTarget(r);
    unsigned int bridges = IsBridgeTarget(r);
    IS_BRIDGE *p;

    if (room > IS_LARGE_BUDGET - sizeof(RDCUMS_IS_BLK) ||
        !IsBridgeSize(r, &bridge)) {
        return 0;
    }
    side = room + (ULONG)sizeof(RDCUMS_IS_BLK);
    if (side > IS_LARGE_BUDGET / sides ||
        bridge > (IS_LARGE_BUDGET - sides * side) / bridges) {
        return 0;
    }
    IsFillReserve(r);
    if (r->Blocks == sides) {
        while (r->BridgeBlocks < bridges) {
            p = IsAllocBridge(r);
            if (p == 0) {
                break;
            }
            p->Next = r->FreeBridge;
            r->FreeBridge = p;
            r->BridgeBlocks++;
        }
    }
    if (r->Blocks == sides && r->BridgeBlocks == bridges) {
        return 1;
    }
    while (r->FreeBridge != 0) {
        p = r->FreeBridge;
        r->FreeBridge = p->Next;
        IsFreeBridge(p);
    }
    while (r->FreeBlocks != 0) {
        RDCUMS_IS_BLK *b = r->FreeBlocks;

        r->FreeBlocks = b->Next;
        IsFreeBlock(b);
    }
    r->BridgeBlocks = r->Blocks = 0;
    return 0;
}

static void IsArrived(PVOID Fe, RDCUMS_UNIT *Unit)
{
    RDCUMS_UNIT_INFO info;
    RDCUMS_IS_REC *r;
    unsigned int kind;
    int large;
    int pooled;
    unsigned long block;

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
    r->BounceRoom = IS_BOUNCE_MAX;
    large = IsAsyncDisk && kind == RDCUMS_IP_DISK && info.Protocol == RDCUMS_PROTOCOL_UAS &&
            info.MaxXfer > IS_BOUNCE_MAX && info.MaxXfer <= IS_LARGE_MAX;
    pooled = IsAsyncDisk && kind == RDCUMS_IP_DISK && info.Protocol == RDCUMS_PROTOCOL_UAS &&
             info.IosBridgeHeader != 0;
    if (!pooled) {
        r->Info.IosBridgeHeader = 0;
    }
    block = info.BlockSize == 4096 ? 4096UL : 512UL;
    if (pooled) {
        if (large) {
            RdcuMsIpDcbSized(&info, kind, block, info.MaxXfer, RDCUMS_IP_LARGE_SG, &r->Fields);
        } else {
            RdcuMsIpDcb(&info, kind, &r->Fields);
        }
        r->BounceRoom = r->Fields.MaxXfer;
        if (!IsFillDiskPools(r)) {
            if (large) {
                RdcuMsIpDcbSized(&info, kind, block, IS_BOUNCE_MAX, RDCUMS_IP_MAX_SG, &r->Fields);
                r->BounceRoom = r->Fields.MaxXfer;
                Env->Log("rdcumsis: unit %lu: large disk pools unavailable, using %lu bytes\n",
                         r->Number, r->Fields.MaxXfer);
            }
            if (!large || !IsFillDiskPools(r)) {
                Env->Log("rdcumsis: unit %lu: no complete disk reserve for %lu bytes\n",
                         r->Number, r->Fields.MaxXfer);
                Env->Free(r);
                return;
            }
        }
    } else if (large) {
        RdcuMsIpDcbSized(&info, kind, block, info.MaxXfer, RDCUMS_IP_LARGE_SG, &r->Fields);
        r->BounceRoom = r->Fields.MaxXfer;
        IsFillReserve(r);
        if (r->Blocks < IsSideTarget(r)) {
            /* No large DCB is visible until its full reserve exists. */
            while (r->FreeBlocks != 0) {
                RDCUMS_IS_BLK *b = r->FreeBlocks;

                r->FreeBlocks = b->Next;
                IsFreeBlock(b);
            }
            r->Blocks = 0;
            r->BounceRoom = IS_BOUNCE_MAX;
            RdcuMsIpDcbSized(&info, kind, block, IS_BOUNCE_MAX, RDCUMS_IP_MAX_SG, &r->Fields);
            Env->Log("rdcumsis: unit %lu: large reserve unavailable, using %lu bytes\n",
                     r->Number, r->Fields.MaxXfer);
        }
    } else {
        RdcuMsIpDcb(&info, kind, &r->Fields);
    }
    if ((large || pooled) && r->Fields.MaxXfer < info.MaxXfer) {
        RdcuMsUnitLimitXfer(Unit, r->Fields.MaxXfer);
        r->Info.MaxXfer = r->Fields.MaxXfer;
    }
    r->DiskPieceMax = large ? r->Fields.MaxXfer : 0;
    if (large && info.IosPieceBytes != 0 && info.IosPieceBytes < r->DiskPieceMax) {
        r->DiskPieceMax = info.IosPieceBytes;
    }
    r->Served = (unsigned char)(info.MediumReady && info.BlockSize == r->Fields.BlockSize);
    r->Writeable = (unsigned char)(info.WriteProtect == 0);
    r->SizeLow = r->Fields.SectorsLow;
    r->SizeHigh = r->Fields.SectorsHigh;
    if (!r->Served && info.MediumReady) {
        r->Warned = 1;
        Env->Log("rdcumsis: unit %lu: a medium of %lu-byte blocks served as none\n",
                 (unsigned long)info.Number, (unsigned long)info.BlockSize);
    }
    r->State = RDCUMS_IS_ST_NEW;
    r->Child = 1;
    r->Ingress[0] = r->Ingress[1] = r->Ingress;
    if (kind == RDCUMS_IP_CD) {
        r->AckBlock = IsAllocBlock(r, 0);
        if (r->AckBlock == 0) {
            Env->Log("rdcumsis: unit %lu: no sense acknowledgement header at arrival\n",
                     r->Number, 0);
        }
    }
    IsFillReserve(r);
    if (r->Blocks < IsSideTarget(r)) {
        Env->Log("rdcumsis: unit %lu: allocated %lu reserve blocks at arrival\n",
                 r->Number, r->Blocks);
        if (large && r->Blocks == 0) {
            Env->Free(r);
            return;
        }
    }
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
    IsUpdateIngressTimer();
    Env->Unlock();
    /* the unit's child devnode (section 2.12): the I/O Supervisor loads the
       port driver file for it, and its events come to RdcuMsIsAer */
    Env->Trace("rdcumsis: unit %lu: its child asked\n", (unsigned long)info.Number, 0);
    if (Env->Child(r, Fe, kind, info.Number) != 0) {
        Env->Log("rdcumsis: unit %lu: its child device could not be made\n", (unsigned long)info.Number, 0);
        Env->Lock();
        r->Child = 0;
        r->Closed = 1;
        IsUpdateIngressTimer();
        r->State = RDCUMS_IS_ST_ENDED;
        Env->Unlock();
    }
}

static void IsLeft(PVOID Fe, RDCUMS_UNIT *Unit)
{
    RDCUMS_IS_REC *r;
    RDCUMS_IS_BLK *blocks = 0;
    IS_BRIDGE *bridges = 0;
    long busy;
    unsigned long number = 0;
    unsigned long state = 0;
    unsigned long left = 0;
    unsigned long answered;

    (void)Fe;
    Env->Lock();
    r = IsFind(Unit);
    if (r != 0) {
        r->Closed = 1;
        IsUpdateIngressTimer();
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
        bridges = r->FreeBridge;
        while (r->FreeBridge != 0) {
            r->FreeBridge = r->FreeBridge->Next;
            r->BridgeBlocks--;
        }
        blocks = r->FreeBlocks;
        while (r->FreeBlocks != 0) {
            r->FreeBlocks = r->FreeBlocks->Next;
            r->Blocks--;
        }
        if (r->AckBlock != 0) {
            r->AckBlock->Next = blocks;
            blocks = r->AckBlock;
            r->AckBlock = 0;
        }
    }
    Env->Unlock();
    if (r == 0) {
        return;
    }
    Env->Trace("rdcumsis: unit %lu left, state %lu\n", number, state);
    while (bridges != 0) {
        IS_BRIDGE *p = bridges;

        bridges = p->Next;
        IsFreeBridge(p);
    }
    while (blocks != 0) {
        RDCUMS_IS_BLK *b = blocks;
        blocks = b->Next;
        IsFreeBlock(b);
    }
    answered = IsDrain(r, 0);
    if (IsTimer != 0) {
        (void)IsWatchScan(0, 0, 0, 0, 0);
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
        r->Served = (unsigned char)(info.MediumReady && info.BlockSize == r->Fields.BlockSize);
        r->Writeable = (unsigned char)(info.WriteProtect == 0);
        RdcuMsIpSizeBlock(&info, r->Fields.BlockSize, &r->SizeLow, &r->SizeHigh);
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
