/*
 * rdcuclfl.c - the fake lower edge (rdcuclfl.h). DRAFT, as
 * src/include/rdcuclle.h is. A host test's code: it uses the C library.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <string.h>
#include "rdcuclfl.h"

struct FakeLeState FakeLe;

/* The test configuration (rdcuclfl.h). Descriptor layouts: USB 3.2
   9.6.3 (configuration), 9.6.5 (interface), 9.6.6 (endpoint), 9.6.7
   (SuperSpeed endpoint companion, bmAttributes bits 4:0 MaxStreams for a
   bulk endpoint, 2 to that power streams). */
const UCHAR FakeLeConfig[] = {
    /* 0: configuration, wTotalLength 158, three interfaces */
    9, 2, 158, 0, 3, 1, 0, 0x80, 50,
    /* 9: interface 0 alternate 0, mass storage, SCSI, Bulk-Only */
    9, 4, 0, 0, 2, 0x08, 0x06, 0x50, 0,
    /* 18 */ 7, 5, 0x81, 2, 0x00, 0x04, 0,
    /* 25 */ 6, 0x30, 0, 0, 0, 0,
    /* 31 */ 7, 5, 0x02, 2, 0x00, 0x04, 0,
    /* 38 */ 6, 0x30, 0, 0, 0, 0,
    /* 44: interface 0 alternate 1, UAS */
    9, 4, 0, 1, 4, 0x08, 0x06, 0x62, 0,
    /* 53 */ 7, 5, 0x01, 2, 0x00, 0x04, 0,
    /* 60 */ 6, 0x30, 0, 0, 0, 0,
    /* 66 */ 7, 5, 0x82, 2, 0x00, 0x04, 0,
    /* 73 */ 6, 0x30, 0, 5, 0, 0,
    /* 79 */ 7, 5, 0x83, 2, 0x00, 0x04, 0,
    /* 86 */ 6, 0x30, 0, 5, 0, 0,
    /* 92 */ 7, 5, 0x04, 2, 0x00, 0x04, 0,
    /* 99 */ 6, 0x30, 0, 5, 0, 0,
    /* 105: interface 1 alternate 0, no endpoint */
    9, 4, 1, 0, 0, 0x01, 0x02, 0, 0,
    /* 114: interface 1 alternate 1, one isochronous IN endpoint */
    9, 4, 1, 1, 1, 0x01, 0x02, 0, 0,
    /* 123 */ 7, 5, 0x85, 5, 0x00, 0x01, 1,
    /* 130 */ 6, 0x30, 0, 0, 0, 1,
    /* 136: interface 2 alternate 0, HID, one interrupt IN endpoint */
    9, 4, 2, 0, 1, 0x03, 0, 0, 0,
    /* 145 */ 7, 5, 0x86, 3, 0x08, 0x00, 4,
    /* 152 */ 6, 0x30, 0, 0, 8, 0
};
const ULONG FakeLeConfigLength = sizeof(FakeLeConfig);

static const UCHAR FakeLeDevice[18] = {
    18, 1, 0x20, 0x03, 0, 0, 0, 9, 0x34, 0x12, 0x78, 0x56, 0x00, 0x01, 0, 0, 0, 1
};

/* The mark FakeLeKeep leaves in Lower[2] of a transfer the layer below
   cannot end; Lower[1] holds the submission's generation. */
static char FakeLeKeptMark;
static BOOLEAN FakeLeResetKept;     /* a transfer was kept during the reset running */
/* The mark the submit leaves in Lower[2] of an isochronous transfer whose
   start frame it refused; Lower[3] holds the frame it was placed at. */
static char FakeLeBadFrameMark;

#define FAKE_GEN(x)     ((ULONG)(size_t)(x)->Lower[1])
#define FAKE_KEPT(x)    ((x)->Lower[2] == (PVOID)&FakeLeKeptMark)
#define FAKE_BAD_FRAME(x) ((x)->Lower[2] == (PVOID)&FakeLeBadFrameMark)
#define FAKE_PLACED(x)  ((ULONG)(size_t)(x)->Lower[3])
/* an explicit frame's late packets, kept in Lower[2] when no mark is */
#define FAKE_LATE(x)    (FAKE_KEPT(x) || FAKE_BAD_FRAME(x) ? 0UL : (ULONG)(size_t)(x)->Lower[2])
/* FakeLe.IsoContract: a packet before the bus frame + this is late (the
   shared layer's cores' Lead, rdc-usb-core's USB_ISO_LEAD_FRAMES) */
#define FAKE_ISO_LEAD   2L

/* Refuses a call made in a context it does not allow, or with the core's
   lock held. allowed is a mask of FAKE_CTX_*. */
static BOOLEAN FakeLeAllowed(const char *op, ULONG allowed)
{
    ULONG context = FakeLe.Context;
    BOOLEAN locked = FakeLe.LockHeld;

    if (FakeLe.Host != NULL)
        context = FakeLe.Host->Call(&locked);
    if ((context & allowed) == 0 || locked) {
        FakeLe.Violations++;
        FakeLe.LastViolation = op;
        return FALSE;
    }
    return TRUE;
}

/* The device reset's gate (rdcuclle.h, RdcuClDevReset): TRUE when an
   operation that acts on the device must answer RDCUCL_E_BUSY in the step
   running. in_begin: it passes in step 1 (a function's own cancel and
   close); in_restore: it passes in step 2 (the restore's operations). */
static BOOLEAN FakeLeGated(BOOLEAN in_begin, BOOLEAN in_restore)
{
    if (FakeLe.ResetPhase == FAKE_RESET_BEGIN && !in_begin)
        return TRUE;
    if (FakeLe.ResetPhase == FAKE_RESET_RESTORE && !in_restore)
        return TRUE;
    return FALSE;
}

static BOOLEAN FakeLePipeValid(RDCUCL_PIPE *pipe)
{
    return (BOOLEAN)(pipe != NULL && pipe >= &FakeLe.Pipes[0] &&
                     pipe < &FakeLe.Pipes[FAKE_PIPES] && pipe->InUse);
}

static BOOLEAN FakeLeMember(ULONG ifn)
{
    return (BOOLEAN)(ifn < FAKE_IFS && ((FakeLe.IfMask >> ifn) & 1UL) != 0);
}

/* Whether the configuration has alternate alt of interface ifn. */
static BOOLEAN FakeLeHasAlt(ULONG ifn, ULONG alt)
{
    ULONG at;

    for (at = 9; at < FakeLe.ConfigLength; at += FakeLe.Config[at])
        if (FakeLe.Config[at + 1] == 4 && FakeLe.Config[at + 2] == ifn &&
            FakeLe.Config[at + 3] == alt)
            return TRUE;
    return FALSE;
}

void FakeLeReset(void)
{
    memset(&FakeLe, 0, sizeof(FakeLe));
    FakeLe.Context = FAKE_CTX_WORK;
    FakeLe.Dev.Speed = RDCUCL_SPEED_SUPER;
    FakeLe.StreamsLimit = 31;   /* rdc-usb-windows record 0011: the bus's current bound */
    FakeLe.MaxTransfer = 1024UL * 1024UL;
    FakeLe.MaxControl = 2048;
    FakeLe.IfMask = 3;
    FakeLe.Config = FakeLeConfig;
    FakeLe.ConfigLength = FakeLeConfigLength;
    FakeLeResetKept = FALSE;
}

RDCUCL_DEV *FakeLeDev(void)
{
    return &FakeLe.Dev;
}

void FakeLeSetContext(ULONG context)
{
    FakeLe.Context = context;
}

void FakeLeAdvance(ULONG ms)
{
    FakeLe.Now += ms;
}

/* A wait of an operation in work context: served by the host bound, which
   may park it; else the virtual clock alone. TRUE when cut short because
   the instance is being detached. */
static BOOLEAN FakeLeWait(ULONG ms, BOOLEAN cancellable)
{
    BOOLEAN cut = FALSE;

    if (FakeLe.Host != NULL)
        cut = FakeLe.Host->Wait(ms, cancellable);
    if (!cut)
        FakeLeAdvance(ms);
    return cut;
}

/* OpWait, of an operation other than RdcuClDevControl. */
static BOOLEAN FakeLeOpWait(BOOLEAN cancellable)
{
    if (FakeLe.Host == NULL || FakeLe.OpWait == 0)
        return FALSE;
    return FakeLeWait(FakeLe.OpWait, cancellable);
}

/* Deliver a completion in deferred context, outside every lock. */
static void FakeLeCall(RDCUCL_XFER *xfer)
{
    ULONG saved = FakeLe.Context;
    int hostctx = 0;

    FakeLe.Context = FAKE_CTX_DEFERRED;
    FakeLe.InCallback = TRUE;
    if (FakeLe.Host != NULL)
        hostctx = FakeLe.Host->Deferred();
    xfer->Complete(xfer);
    FakeLe.InCallback = FALSE;
    FakeLe.Context = saved;
    if (FakeLe.Host != NULL)
        FakeLe.Host->Restore(hostctx);
}

void FakeLeNotify(RDCUCL_XFER *xfer, RDCUCL_STATUS status)
{
    xfer->Status = status;
    xfer->Actual = 0;
    FakeLeCall(xfer);
}

/* The first completion drops the pipe's accepted count, even when the
   transfer remains kept. */
static void FakeLeFinish(RDCUCL_XFER *xfer, RDCUCL_STATUS status, ULONG actual)
{
    RDCUCL_PIPE *pipe = xfer->Pipe;
    ULONG i;

    if (FAKE_KEPT(xfer)) {
        status = FakeLe.LateKeep ? RDCUCL_E_KEPT_PENDING : RDCUCL_E_KEPT;
        actual = 0;
        pipe->Kept = TRUE;
        if (FakeLe.ResetPhase != FAKE_RESET_NONE)
            FakeLeResetKept = TRUE;
    }
    xfer->Status = status;
    xfer->Actual = actual;
    for (i = 0; xfer->Packets != NULL && i < xfer->PacketCount; i++) {
        xfer->Packets[i].Status = status;
        xfer->Packets[i].Actual = status == RDCUCL_OK ? xfer->Packets[i].Length : 0;
    }
    if (pipe->Type == 1)
        xfer->StartFrame = FAKE_PLACED(xfer);
    if (status == RDCUCL_OK && xfer->Packets != NULL && FakeLe.IsoPackets != NULL)
        FakeLe.IsoPackets(xfer);
    xfer->Lower[0] = NULL;
    pipe->Accepted--;
    FakeLeCall(xfer);
}

static RDCUCL_XFER *FakeLeTake(RDCUCL_PIPE *pipe)
{
    RDCUCL_XFER *x = pipe->Head;

    if (x != NULL) {
        pipe->Head = (RDCUCL_XFER *)x->Lower[0];
        if (pipe->Head == NULL)
            pipe->Tail = NULL;
        pipe->Queued--;
    }
    return x;
}

static void FakeLeEnqueue(RDCUCL_PIPE *pipe, RDCUCL_XFER *x)
{
    x->Lower[0] = NULL;
    if (pipe->Tail != NULL)
        pipe->Tail->Lower[0] = x;
    else
        pipe->Head = x;
    pipe->Tail = x;
    pipe->Queued++;
}

/* Takes x off pipe's queue if it is there as submission gen: FALSE when
   that submission has ended (the transfer not queued, or queued again as
   a later submission). */
static BOOLEAN FakeLeUnqueue(RDCUCL_PIPE *pipe, RDCUCL_XFER *x, ULONG gen)
{
    RDCUCL_XFER *prev = NULL, *at;

    for (at = pipe->Head; at != NULL; prev = at, at = (RDCUCL_XFER *)at->Lower[0]) {
        if (at == x && FAKE_GEN(at) == gen) {
            if (prev != NULL)
                prev->Lower[0] = at->Lower[0];
            else
                pipe->Head = (RDCUCL_XFER *)at->Lower[0];
            if (pipe->Tail == at)
                pipe->Tail = prev;
            pipe->Queued--;
            return TRUE;
        }
    }
    return FALSE;
}

static BOOLEAN FakeLeQueued(RDCUCL_PIPE *pipe, RDCUCL_XFER *x)
{
    RDCUCL_XFER *at;

    for (at = pipe->Head; at != NULL; at = (RDCUCL_XFER *)at->Lower[0])
        if (at == x)
            return TRUE;
    return FALSE;
}

/* A transfer's route: its pipe, or its stream on a pipe with streams
   (rdcuclle.h, RdcuClXferCancel). */
static ULONG FakeLeRoute(RDCUCL_PIPE *pipe, RDCUCL_XFER *x)
{
    return pipe->Streams != 0 ? x->StreamId : 0;
}

static struct FakeLeCancel *FakeLeFindCancel(RDCUCL_PIPE *pipe, ULONG stream)
{
    ULONG i;

    for (i = 0; i < FAKE_CANCELS; i++)
        if (FakeLe.Cancels[i].InUse && FakeLe.Cancels[i].Pipe == pipe &&
            FakeLe.Cancels[i].Stream == stream)
            return &FakeLe.Cancels[i];
    return NULL;
}

/* A submission accepted while its route's gate is closed: held behind the
   cancel, in the order accepted. */
static void FakeLeHold(struct FakeLeCancel *c, RDCUCL_XFER *x)
{
    x->Lower[0] = NULL;
    if (c->HeldTail != NULL)
        c->HeldTail->Lower[0] = x;
    else
        c->HeldHead = x;
    c->HeldTail = x;
}

/* Takes x from the gate of c, if it is held there. */
static BOOLEAN FakeLeUnhold(struct FakeLeCancel *c, RDCUCL_XFER *x)
{
    RDCUCL_XFER *prev = NULL, *at;

    for (at = c->HeldHead; at != NULL; prev = at, at = (RDCUCL_XFER *)at->Lower[0]) {
        if (at == x) {
            if (prev != NULL)
                prev->Lower[0] = at->Lower[0];
            else
                c->HeldHead = (RDCUCL_XFER *)at->Lower[0];
            if (c->HeldTail == at)
                c->HeldTail = prev;
            return TRUE;
        }
    }
    return FALSE;
}

/* Adds submission (x, gen) to c's target set, once. */
static void FakeLeTarget(struct FakeLeCancel *c, RDCUCL_XFER *x, ULONG gen)
{
    ULONG i;

    for (i = 0; i < c->Count; i++)
        if (c->Target[i] == x && c->Gen[i] == gen)
            return;
    if (c->Count >= FAKE_TARGETS) {
        FakeLe.Violations++;
        FakeLe.LastViolation = "the fake's target set is full";
        return;
    }
    c->Target[c->Count] = x;
    c->Gen[c->Count] = gen;
    c->Count++;
}

/* A transfer held by a cancel of pipe (taken from a gate by a cancel, or
   held at a gate), for a drain to end. */
static RDCUCL_XFER *FakeLeTakeGated(RDCUCL_PIPE *pipe)
{
    struct FakeLeCancel *c;
    RDCUCL_XFER *x;
    ULONG i;

    for (i = 0; i < FAKE_CANCELS; i++) {
        c = &FakeLe.Cancels[i];
        if (!c->InUse || c->Pipe != pipe)
            continue;
        if (c->Doomed != NULL) {
            x = c->Doomed;
            c->Doomed = (RDCUCL_XFER *)x->Lower[0];
            return x;
        }
        if (c->HeldHead != NULL) {
            x = c->HeldHead;
            c->HeldHead = (RDCUCL_XFER *)x->Lower[0];
            if (c->HeldHead == NULL)
                c->HeldTail = NULL;
            return x;
        }
    }
    return NULL;
}

/* Every transfer of the pipe completed as cancelled (kept, if marked
   kept), before the caller returns, those its cancels hold at their gates
   included, and its cancels dropped. The pipe is marked draining first
   (by the caller, for every pipe a destructive drain affects, before any
   completion runs), so a completion's submit to it is refused and the
   loop ends (the drain rule, rdcuclle.h). keep: the pipe stays open and
   accepts again, unless the device reset's gate holds it. TRUE when the
   pipe has a kept transfer. */
static BOOLEAN FakeLeDrain(RDCUCL_PIPE *pipe, BOOLEAN keep)
{
    RDCUCL_XFER *x;
    ULONG i;

    pipe->Draining = TRUE;
    for (;;) {
        x = FakeLeTake(pipe);
        if (x == NULL)
            x = FakeLeTakeGated(pipe);
        if (x == NULL)
            break;
        FakeLeFinish(x, RDCUCL_E_CANCELLED, 0);
    }
    for (i = 0; i < FAKE_CANCELS; i++)
        if (FakeLe.Cancels[i].InUse && FakeLe.Cancels[i].Pipe == pipe)
            memset(&FakeLe.Cancels[i], 0, sizeof(FakeLe.Cancels[i]));
    if (keep && FakeLe.ResetPhase != FAKE_RESET_BEGIN)
        pipe->Draining = FALSE;
    return pipe->Kept;
}

BOOLEAN FakeLeComplete(RDCUCL_PIPE *pipe, RDCUCL_STATUS status, ULONG actual)
{
    RDCUCL_XFER *x;

    /* A held pipe runs nothing until it is reset: what is queued stays. */
    if (FakeLePipeValid(pipe) && pipe->Type == 1)
        return FakeLeCompleteIso(pipe, status, NULL, NULL);
    if (!FakeLePipeValid(pipe) || pipe->Held)
        return FALSE;
    x = pipe->Head;
    if (x == NULL || FAKE_KEPT(x))
        return FALSE;
    FakeLeTake(pipe);
    if (status == RDCUCL_OK && actual < x->Length &&
        (pipe->Address & 0x80) != 0 && (x->Flags & RDCUCL_XF_SHORT_OK) == 0)
        status = RDCUCL_E_SHORT;
    FakeLeFinish(x, status, actual);
    return TRUE;
}

BOOLEAN FakeLeCompleteIso(RDCUCL_PIPE *pipe, RDCUCL_STATUS status,
                          const RDCUCL_STATUS *pkt_status, const ULONG *pkt_actual)
{
    RDCUCL_XFER *x;
    ULONG i, sum = 0, n;
    ULONG saved = FakeLe.Context;
    int hostctx = 0;

    if (!FakeLePipeValid(pipe) || pipe->Held || pipe->Type != 1)
        return FALSE;
    x = pipe->Head;
    if (x == NULL || FAKE_KEPT(x))
        return FALSE;
    FakeLeTake(pipe);
    if (FAKE_BAD_FRAME(x))
        status = RDCUCL_E_BAD_FRAME;
    /* every packet late: the transfer did not run */
    if (status == RDCUCL_OK && FAKE_LATE(x) >= x->PacketCount)
        status = RDCUCL_E_IO;
    if (status != RDCUCL_OK) {
        FakeLeFinish(x, status, 0);
        return TRUE;
    }
    /* FakeLeFinish's order, with each packet's own answer */
    for (i = 0; i < x->PacketCount; i++) {
        RDCUCL_ISO_PACKET *k = &x->Packets[i];

        k->Status = i < FAKE_LATE(x) ? RDCUCL_E_IO : pkt_status != NULL ? pkt_status[i] : RDCUCL_OK;
        if (i < FAKE_LATE(x))
            n = 0;
        else if (pkt_actual != NULL)
            n = pkt_actual[i] < k->Length ? pkt_actual[i] : k->Length;
        else
            n = k->Status == RDCUCL_OK ? k->Length : 0;
        k->Actual = n;
        sum += n;
    }
    x->Status = RDCUCL_OK;
    x->Actual = sum;
    x->StartFrame = FAKE_PLACED(x);
    /* the packet hook of a suite that supplies the payloads, as FakeLeFinish calls it */
    if (FakeLe.IsoPackets != NULL) {
        FakeLe.IsoPackets(x);
        /* the transfer's Actual is the packets' sum (rdcuclle.h), whatever the hook set */
        for (sum = 0, i = 0; i < x->PacketCount; i++)
            sum += x->Packets[i].Actual;
        x->Actual = sum;
    }
    x->Lower[0] = NULL;
    pipe->Accepted--;
    FakeLe.Context = FAKE_CTX_DEFERRED;
    FakeLe.InCallback = TRUE;
    if (FakeLe.Host != NULL)
        hostctx = FakeLe.Host->Deferred();
    x->Complete(x);
    FakeLe.InCallback = FALSE;
    FakeLe.Context = saved;
    if (FakeLe.Host != NULL)
        FakeLe.Host->Restore(hostctx);
    return TRUE;
}

RDCUCL_XFER *FakeLeQueuedOn(RDCUCL_PIPE *pipe, ULONG stream)
{
    RDCUCL_XFER *x;

    if (!FakeLePipeValid(pipe))
        return NULL;
    for (x = pipe->Head; x != NULL; x = (RDCUCL_XFER *)x->Lower[0])
        if (FakeLeRoute(pipe, x) == stream)
            return x;
    return NULL;
}

BOOLEAN FakeLeCompleteStream(RDCUCL_PIPE *pipe, ULONG stream,
                             RDCUCL_STATUS status, ULONG actual)
{
    RDCUCL_XFER *x;

    if (!FakeLePipeValid(pipe) || pipe->Held)
        return FALSE;
    x = FakeLeQueuedOn(pipe, stream);
    if (x == NULL || FAKE_KEPT(x))
        return FALSE;
    (void)FakeLeUnqueue(pipe, x, FAKE_GEN(x));
    if (status == RDCUCL_OK && actual < x->Length &&
        (pipe->Address & 0x80) != 0 && (x->Flags & RDCUCL_XF_SHORT_OK) == 0)
        status = RDCUCL_E_SHORT;
    FakeLeFinish(x, status, actual);
    return TRUE;
}

BOOLEAN FakeLeKeep(RDCUCL_PIPE *pipe)
{
    RDCUCL_XFER *x;

    if (!FakeLePipeValid(pipe))
        return FALSE;
    for (x = pipe->Head; x != NULL; x = (RDCUCL_XFER *)x->Lower[0]) {
        if (!FAKE_KEPT(x)) {
            x->Lower[2] = (PVOID)&FakeLeKeptMark;
            return TRUE;
        }
    }
    return FALSE;
}

/* One route's cancel work (record 0012, section 4.4, steps 4 and 5): the
   target set read again, a submission of it that has ended meanwhile
   dropped, the rest completed as cancelled; then the gate opens. A
   completion run here that cancels on the same route adds to the set,
   which this loop reads to its end. */
static void FakeLeCancelRun(struct FakeLeCancel *c)
{
    RDCUCL_PIPE *p = c->Pipe;
    RDCUCL_XFER *x;
    ULONG i = 0;

    for (;;) {
        if (c->Doomed != NULL) {
            x = c->Doomed;
            c->Doomed = (RDCUCL_XFER *)x->Lower[0];
            FakeLeFinish(x, RDCUCL_E_CANCELLED, 0);
            continue;
        }
        if (i < c->Count) {
            x = c->Target[i];
            if (FakeLeUnqueue(p, x, c->Gen[i]))
                FakeLeFinish(x, RDCUCL_E_CANCELLED, 0);
            i++;
            continue;
        }
        break;
    }
    /* G10: an acknowledged pipe runs nothing after a cancel until reset. */
    if (p->Acked)
        p->Held = TRUE;
    while ((x = c->HeldHead) != NULL) {
        c->HeldHead = (RDCUCL_XFER *)x->Lower[0];
        FakeLeEnqueue(p, x);
    }
    memset(c, 0, sizeof(*c));
}

ULONG FakeLeCancelWork(void)
{
    BOOLEAN due[FAKE_CANCELS];
    ULONG saved = FakeLe.Context;
    ULONG i, n = 0;

    /* The cancels recorded when the work starts; one a completion records
       meanwhile on another route waits for the next work. */
    for (i = 0; i < FAKE_CANCELS; i++)
        due[i] = FakeLe.Cancels[i].InUse;
    FakeLe.Context = FAKE_CTX_WORK;
    for (i = 0; i < FAKE_CANCELS; i++) {
        if (due[i] && FakeLe.Cancels[i].InUse) {
            FakeLeCancelRun(&FakeLe.Cancels[i]);
            n++;
        }
    }
    FakeLe.Context = saved;
    FakeLe.CancelWorks += n;
    return n;
}

ULONG FakeLeCancelsPending(void)
{
    ULONG i, n = 0;

    for (i = 0; i < FAKE_CANCELS; i++)
        if (FakeLe.Cancels[i].InUse)
            n++;
    return n;
}

ULONG FakeLeGateHeld(RDCUCL_PIPE *pipe)
{
    RDCUCL_XFER *x;
    ULONG i, n = 0;

    for (i = 0; i < FAKE_CANCELS; i++)
        if (FakeLe.Cancels[i].InUse && FakeLe.Cancels[i].Pipe == pipe)
            for (x = FakeLe.Cancels[i].HeldHead; x != NULL; x = (RDCUCL_XFER *)x->Lower[0])
                n++;
    return n;
}

ULONG RdcuClVersion(void)
{
    return RDCUCL_CONTRACT_VERSION;
}

RDCUCL_STATUS RdcuClDevInfo(RDCUCL_DEV *dev, RDCUCL_DEV_INFO *info)
{
    ULONG i;

    if (dev != &FakeLe.Dev || info == NULL)
        return RDCUCL_E_PARAM;
    memset(info, 0, sizeof(*info));
    info->Speed = dev->Speed;
    memcpy(info->Device, FakeLeDevice, sizeof(FakeLeDevice));
    info->Config = FakeLe.Config;
    info->ConfigLength = FakeLe.ConfigLength;
    info->InterfaceMask[0] = FakeLe.IfMask;
    info->FirstInterface = 0;
    while (info->FirstInterface < 32 && ((FakeLe.IfMask >> info->FirstInterface) & 1UL) == 0)
        info->FirstInterface++;
    for (i = 0; i < 32; i++)
        if ((FakeLe.IfMask >> i) & 1UL)
            info->InterfaceCount++;
    if (FakeLe.Device != NULL)
        memcpy(info->Device, FakeLe.Device, sizeof(FakeLeDevice));
    return RDCUCL_OK;
}

RDCUCL_STATUS FakeLeControlEx(RDCUCL_DEV *dev, const UCHAR *setup,
                               PVOID buffer, ULONG length, ULONG timeout_ms,
                               ULONG *bytes, BOOLEAN *submitted)
{
    ULONG want, n;
    RDCUCL_STATUS st;

    if (submitted != NULL)
        *submitted = FALSE;
    if (!FakeLeAllowed("RdcuClDevControl", FAKE_CTX_WORK))
        return RDCUCL_E_PARAM;
    if (dev != &FakeLe.Dev || setup == NULL || bytes == NULL)
        return RDCUCL_E_PARAM;
    *bytes = 0;
    if (FakeLeGated(FALSE, TRUE))
        return RDCUCL_E_BUSY;
    want = (ULONG)setup[6] | ((ULONG)setup[7] << 8);
    if (want > length || (want != 0 && buffer == NULL))
        return RDCUCL_E_PARAM;
    /* Refused with nothing sent (record 0008, section 3.2). */
    if (FakeLe.MaxControl != 0 && want > FakeLe.MaxControl)
        return RDCUCL_E_PARAM;
    if (timeout_ms == 0)
        return RDCUCL_E_PARAM;
    if (dev->Gone)
        return RDCUCL_E_GONE;
    if (FakeLe.RefuseControl != RDCUCL_OK) {
        st = FakeLe.RefuseControl;
        FakeLe.RefuseControl = RDCUCL_OK;
        return st;
    }
    if (submitted != NULL)
        *submitted = TRUE;
    memcpy(FakeLe.LastSetup, setup, 8);
    FakeLe.Controls++;
    st = FakeLe.ControlStatus;
    FakeLe.ControlStatus = RDCUCL_OK;
    if (FakeLe.ControlDelay > timeout_ms) {
        /* The whole transfer is bounded by the timeout: the clock moves to
           it and the transfer is ended. */
        FakeLe.ControlDelay = 0;
        if (FakeLeWait(timeout_ms, TRUE))
            return RDCUCL_E_CANCELLED;
        return RDCUCL_E_TIMEOUT;
    }
    n = FakeLe.ControlDelay;
    FakeLe.ControlDelay = 0;
    if (FakeLeWait(n, TRUE))
        return RDCUCL_E_CANCELLED;
    if (dev->Gone)
        return RDCUCL_E_GONE;       /* it left during the wait */
    if (FakeLe.ControlAnswer != NULL) {
        n = 0;
        st = FakeLe.ControlAnswer(setup, buffer, want, &n);
        if (n > want)
            n = want;
    } else if (FakeLe.Answer != NULL) {
        n = 0;
        st = FakeLe.Answer(setup, buffer, &n);
        *bytes = st == RDCUCL_OK ? n : 0;
        return st;
    }
    if (st != RDCUCL_OK)
        return st;
    if ((setup[0] & 0x80) != 0) {
        if (FakeLe.ControlAnswer == NULL) {
            n = FakeLe.ControlInLength < want ? FakeLe.ControlInLength : want;
            memcpy(buffer, FakeLe.ControlIn, n);
        }
    } else {
        n = want;
        FakeLe.LastOutLength = n < sizeof(FakeLe.LastOut) ? n : sizeof(FakeLe.LastOut);
        if (n != 0)
            memcpy(FakeLe.LastOut, buffer, FakeLe.LastOutLength);
    }
    *bytes = n;
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuClDevControl(RDCUCL_DEV *dev, const UCHAR *setup,
                               PVOID buffer, ULONG length, ULONG timeout_ms,
                               ULONG *bytes)
{
    return FakeLeControlEx(dev, setup, buffer, length, timeout_ms, bytes, NULL);
}

/* A destructive drain's last step: the pipe, already marked draining,
   drained and forgotten. TRUE when it had a kept transfer. */
static BOOLEAN FakeLeClosePipe(RDCUCL_PIPE *pipe)
{
    BOOLEAN kept = FakeLeDrain(pipe, FALSE);

    memset(pipe, 0, sizeof(*pipe));
    return kept;
}

RDCUCL_STATUS RdcuClIfSelect(RDCUCL_DEV *dev, ULONG interface_number,
                             ULONG alternate)
{
    ULONG i;
    BOOLEAN kept = FALSE;

    if (!FakeLeAllowed("RdcuClIfSelect", FAKE_CTX_WORK))
        return RDCUCL_E_PARAM;
    if (dev != &FakeLe.Dev || !FakeLeMember(interface_number) ||
        !FakeLeHasAlt(interface_number, alternate))
        return RDCUCL_E_PARAM;
    if (FakeLeGated(FALSE, TRUE))
        return RDCUCL_E_BUSY;
    if (dev->Gone)
        return RDCUCL_E_GONE;
    if (FakeLe.SelectFails != 0) {
        FakeLe.SelectFails--;
        return RDCUCL_E_NOMEM;      /* as the adapter's request that cannot be allocated */
    }
    if (FakeLe.NoBwAlt != 0 && FakeLe.NoBwInterface == interface_number &&
        FakeLe.NoBwAlt == alternate)
        return RDCUCL_E_NOBW;
    for (i = 0; i < FAKE_PIPES; i++)
        if (FakeLe.Pipes[i].InUse && FakeLe.Pipes[i].Interface == interface_number)
            FakeLe.Pipes[i].Draining = TRUE;
    FakeLeOpWait(FALSE);
    for (i = 0; i < FAKE_PIPES; i++)
        if (FakeLe.Pipes[i].InUse && FakeLe.Pipes[i].Interface == interface_number)
            if (FakeLeClosePipe(&FakeLe.Pipes[i]))
                kept = TRUE;
    /* Kept: the interface stays at the alternate it had, its pipes closed. */
    if (kept)
        return RDCUCL_E_KEPT;
    if (dev->Gone)
        return RDCUCL_E_GONE;       /* in the drain's wait: the same */
    dev->Alt[interface_number] = alternate;
    dev->Selected[interface_number] = TRUE;
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuClPipeOpen(RDCUCL_DEV *dev, const UCHAR *endpoint,
                             const RDCUCL_PIPE_CAPS *caps,
                             RDCUCL_PIPE **pipe)
{
    ULONG off, at, i, type;
    ULONG ifn = 0xFFFFFFFFUL, alt = 0;
    RDCUCL_PIPE *p = NULL;

    if (!FakeLeAllowed("RdcuClPipeOpen", FAKE_CTX_WORK))
        return RDCUCL_E_PARAM;
    if (pipe == NULL)
        return RDCUCL_E_PARAM;
    *pipe = NULL;
    if (dev != &FakeLe.Dev || endpoint < FakeLe.Config ||
        endpoint >= FakeLe.Config + FakeLe.ConfigLength)
        return RDCUCL_E_PARAM;
    off = (ULONG)(endpoint - FakeLe.Config);
    /* The interface descriptor the endpoint follows. */
    for (at = 0; at < off; at += FakeLe.Config[at]) {
        if (FakeLe.Config[at + 1] == 4) {
            ifn = FakeLe.Config[at + 2];
            alt = FakeLe.Config[at + 3];
        }
    }
    if (at != off || endpoint[1] != 5 || !FakeLeMember(ifn) || dev->Alt[ifn] != alt)
        return RDCUCL_E_PARAM;
    if (FakeLeGated(FALSE, TRUE))
        return RDCUCL_E_BUSY;
    if (dev->Gone)
        return RDCUCL_E_GONE;
    type = endpoint[3] & 3;
    if (FakeLe.OpenSkip)
        FakeLe.OpenSkip--;
    else if (FakeLe.OpenStatus != RDCUCL_OK) {
        RDCUCL_STATUS refused = FakeLe.OpenStatus;

        FakeLe.OpenStatus = RDCUCL_OK;
        return refused;
    }
    /* RDCUCL_PIPE_CAPS: each value within its bounds and what the fake
       can give. */
    if (caps == NULL || caps->Transfers == 0 || caps->Transfers > FAKE_PIPE_XFERS_MAX ||
        caps->MaxLength == 0 || caps->MaxLength > FakeLe.MaxTransfer)
        return RDCUCL_E_PARAM;
    if (type == 1 ? caps->MaxPackets == 0 : caps->MaxPackets != 0)
        return RDCUCL_E_PARAM;
    if (caps->Interval != 0) {
        if (type != 3)
            return RDCUCL_E_PARAM;
        if (caps->Interval > (dev->Speed >= RDCUCL_SPEED_HIGH ? 16UL : 255UL))
            return RDCUCL_E_PARAM;
    }
    for (i = 0; i < FAKE_PIPES; i++) {
        if (FakeLe.Pipes[i].InUse && FakeLe.Pipes[i].Address == endpoint[2])
            return RDCUCL_E_BUSY;
        if (!FakeLe.Pipes[i].InUse && p == NULL)
            p = &FakeLe.Pipes[i];
    }
    /* A periodic endpoint of the alternate the interface had at attach,
       never selected by the core, that does not fit (record 0008,
       section 3.4). */
    if (FakeLe.NoBwOpen != 0 && FakeLe.NoBwOpen == endpoint[2] &&
        (type == 1 || type == 3) && !dev->Selected[ifn])
        return RDCUCL_E_NOBW;
    if (caps->Interval != 0 && !FakeLe.NoInterval && caps->Interval < FakeLe.NoBwInterval)
        return RDCUCL_E_NOBW;
    if (p == NULL)
        return RDCUCL_E_NOMEM;
    if (FakeLeOpWait(TRUE))
        return RDCUCL_E_CANCELLED;
    if (dev->Gone)
        return RDCUCL_E_GONE;       /* in the wait: no pipe */
    memset(p, 0, sizeof(*p));
    p->InUse = TRUE;
    p->Dev = dev;
    p->Endpoint = endpoint;
    p->Interface = ifn;
    p->Address = endpoint[2];
    p->Type = type;
    p->Caps = *caps;
    p->Interval = caps->Interval != 0 && !FakeLe.NoInterval ? caps->Interval : endpoint[6];
    if (off + 7 + 6 <= FakeLe.ConfigLength && endpoint[8] == 0x30 &&
        p->Type == 2 && (endpoint[10] & 0x1F) != 0)
        p->MaxStreams = 1UL << (endpoint[10] & 0x1F);
    *pipe = p;
    FakeLe.PipeOpenCount++;
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuClPipeClose(RDCUCL_PIPE *pipe)
{
    if (!FakeLeAllowed("RdcuClPipeClose", FAKE_CTX_WORK))
        return RDCUCL_E_PARAM;
    if (!FakeLePipeValid(pipe)) {
        FakeLe.InvalidPipeCloses++;
        return RDCUCL_E_PARAM;
    }
    if (FakeLeGated(TRUE, FALSE))
        return RDCUCL_E_BUSY;
    pipe->Draining = TRUE;
    FakeLeOpWait(FALSE);
    FakeLe.PipeCloseCount++;
    if (FakeLeClosePipe(pipe))
        return RDCUCL_E_KEPT;
    return RDCUCL_OK;
}

ULONG FakeLeFrame(void)
{
    return FakeLe.FrameBase + FakeLe.Now;
}

void FakeLeIsoRestart(RDCUCL_PIPE *pipe)
{
    if (FakeLePipeValid(pipe))
        pipe->Chained = FALSE;
}

/* The 1 ms frames n packets of an isochronous pipe span, at least 1: a
   packet every 2^(bInterval-1) frames at full speed, microframes at high
   speed and above (USB 2.0 Table 9-13). */
static ULONG FakeLeIsoFrames(const RDCUCL_PIPE *p, ULONG n)
{
    ULONG shift = p->Interval >= 1 && p->Interval <= 16 ? p->Interval - 1 : 0;
    ULONG units = n << (shift > 10 ? 10 : shift);

    if (FakeLe.Dev.Speed >= RDCUCL_SPEED_HIGH)
        units = (units + 7) / 8;
    return units != 0 ? units : 1;
}

/* The microframes between two packets of an isochronous pipe: 8 times
   2^(bInterval-1) at full speed, 2^(bInterval-1) at high speed and above
   (USB 2.0 Table 9-13; rdc-usb-core's RDCU_ISO_INFO.IntervalUframes). */
static ULONG FakeLeIsoUframes(const RDCUCL_PIPE *p)
{
    ULONG shift = p->Interval >= 1 && p->Interval <= 16 ? p->Interval - 1 : 0;

    return FakeLe.Dev.Speed >= RDCUCL_SPEED_HIGH ? (1UL << shift) : (8UL << shift);
}

/* Places an isochronous transfer at its submit (rdcuclfl.h): its frame in
   Lower[3], the start frame's refusal as the mark in Lower[2]. */
static void FakeLePlace(RDCUCL_PIPE *p, RDCUCL_XFER *x)
{
    ULONG bus = FakeLeFrame();
    ULONG at, i, late = 0;
    LONG d, d2, lead;
    BOOLEAN bad;

    if ((x->Flags & RDCUCL_XF_ISO_ASAP) != 0) {
        at = p->Chained ? p->NextFrame : bus + 1;
        bad = FakeLe.AsapRefuse;
    } else if (FakeLe.IsoContract) {
        /* the adapter over rdc-usb-core's contract (record 0008, section
           21; rdc-usb-core record 0063, section 4.4): packet i at microframe
           i times the interval from microframe 0 of StartFrame; 900 frames
           ahead and 1,024 behind; the last packet not after the bus frame
           + 900 (Span); a packet in a frame before the bus frame + 2 late
           (the bus's microframe taken as 0); every packet late, or a start
           before the chain's next position while its last packet is at or
           after the bus frame + 2, refused for the start frame */
        ULONG iu = FakeLeIsoUframes(p);
        at = x->StartFrame;
        d = (LONG)(at - bus);
        lead = FAKE_ISO_LEAD;
        /* the last packet's position: after microframe 0 of the bus frame +
           900 is past the span */
        d2 = (LONG)(at + ((x->PacketCount - 1) * iu) / 8 - bus);
        bad = (BOOLEAN)(d > 900 || d < -1024 ||
                        d2 > 900 || (d2 == 900 && ((x->PacketCount - 1) * iu) % 8 != 0));
        if (!bad && p->Chained && ((LONG)(at - p->NextFrame) < 0 || (at == p->NextFrame && p->NextUf != 0)) &&
            (LONG)(p->LastFrame - bus) >= lead)
            bad = TRUE;
        for (i = 0; !bad && i < x->PacketCount; i++)
            if ((LONG)(at + (i * iu) / 8 - bus) < lead)
                late++;
        if (late != 0 && late >= x->PacketCount)
            bad = TRUE;
        x->Lower[3] = (PVOID)(size_t)at;
        if (bad) {
            x->Lower[2] = (PVOID)&FakeLeBadFrameMark;
            return;
        }
        if (late != 0)
            x->Lower[2] = (PVOID)(size_t)late;
        p->Chained = TRUE;
        p->LastFrame = at + ((x->PacketCount - 1) * iu) / 8;
        p->NextFrame = at + (x->PacketCount * iu) / 8;
        p->NextUf = (x->PacketCount * iu) % 8;
        return;
    } else {
        /* USBD_ISO_START_FRAME_RANGE: within 1,024 of the bus frame either
           way; the packets of frames already passed are late */
        at = x->StartFrame;
        d = (LONG)(at - bus);
        bad = (BOOLEAN)(d >= 1024 || d <= -1024);
        for (i = 0; !bad && i < x->PacketCount; i++)
            if ((LONG)(at + FakeLeIsoFrames(p, i + 1) - 1 - bus) <= 0)
                late++;
    }
    x->Lower[3] = (PVOID)(size_t)at;
    if (bad) {
        x->Lower[2] = (PVOID)&FakeLeBadFrameMark;
        return;
    }
    if (late != 0)
        x->Lower[2] = (PVOID)(size_t)late;
    p->Chained = TRUE;
    p->NextFrame = at + FakeLeIsoFrames(p, x->PacketCount);
}

RDCUCL_STATUS RdcuClXferSubmit(RDCUCL_XFER *xfer)
{
    RDCUCL_PIPE *p;
    RDCUCL_STATUS st;
    struct FakeLeCancel *c;

    if (!FakeLeAllowed("RdcuClXferSubmit", FAKE_CTX_WORK | FAKE_CTX_DEFERRED))
        return RDCUCL_E_PARAM;
    if (xfer == NULL || xfer->Complete == NULL || !FakeLePipeValid(xfer->Pipe))
        return RDCUCL_E_PARAM;
    if (FakeLe.SubmitHook != NULL) {
        void (*hook)(RDCUCL_XFER *x) = FakeLe.SubmitHook;

        FakeLe.SubmitHook = NULL;
        hook(xfer);
    }
    p = xfer->Pipe;
    /* Steps 1 and 2 of a device reset: every submit to the device refused. */
    if (FakeLe.ResetPhase == FAKE_RESET_BEGIN || FakeLe.ResetPhase == FAKE_RESET_RESTORE)
        return RDCUCL_E_REFUSED;
    if (p->Draining)
        return RDCUCL_E_REFUSED;
    /* A pipe with a kept transfer takes none again until it is closed. */
    if (p->Kept)
        return RDCUCL_E_REFUSED;
    if (p->Dev->Gone)
        return RDCUCL_E_GONE;
    if (p->Streams != 0) {
        if (xfer->StreamId == 0 || xfer->StreamId > p->Streams)
            return RDCUCL_E_PARAM;
    } else if (xfer->StreamId != 0 || p->HadStreams) {
        return RDCUCL_E_PARAM;
    }
    if ((p->Type == 1) != (xfer->Packets != NULL && xfer->PacketCount != 0))
        return RDCUCL_E_PARAM;
    if (xfer->Length > p->Caps.MaxLength)
        return RDCUCL_E_PARAM;
    if (xfer->PacketCount > p->Caps.MaxPackets)
        return RDCUCL_E_PARAM;
    if (p->Accepted >= p->Caps.Transfers)
        return RDCUCL_E_BUSY;
    if (FakeLe.RefuseNext != RDCUCL_OK) {
        st = FakeLe.RefuseNext;
        FakeLe.RefuseNext = RDCUCL_OK;
        return st;
    }
    if (p->Type == 1)
        FakeLe.LastStartFrame = (xfer->Flags & RDCUCL_XF_ISO_ASAP) ? 0xFFFFFFFFUL : xfer->StartFrame;
    xfer->Status = RDCUCL_E_BUSY;
    xfer->Actual = 0;
    /* A new submission: its own generation, whatever storage it is in. */
    FakeLe.Generation++;
    xfer->Lower[1] = (PVOID)(size_t)FakeLe.Generation;
    xfer->Lower[2] = NULL;
    xfer->Lower[3] = NULL;
    if (p->Type == 1)
        FakeLePlace(p, xfer);
    p->Accepted++;
    /* A route with a cancel recorded holds what is submitted to it after
       the cancel until the cancel's work has ended (its gate). */
    c = FakeLeFindCancel(p, FakeLeRoute(p, xfer));
    if (c != NULL)
        FakeLeHold(c, xfer);
    else
        FakeLeEnqueue(p, xfer);
    if (FakeLe.AcceptedHook != NULL) {
        void (*hook)(RDCUCL_XFER *x) = FakeLe.AcceptedHook;

        FakeLe.AcceptedHook = NULL;
        hook(xfer);
    }
    return RDCUCL_OK;
}

void RdcuClXferCancel(RDCUCL_XFER *xfer)
{
    RDCUCL_PIPE *p;
    RDCUCL_XFER *at;
    struct FakeLeCancel *c;
    ULONG route, i;

    if (!FakeLeAllowed("RdcuClXferCancel", FAKE_CTX_WORK | FAKE_CTX_DEFERRED))
        return;
    if (xfer == NULL || !FakeLePipeValid(xfer->Pipe))
        return;
    p = xfer->Pipe;
    /* A drain, or a device reset's gate, ends every transfer of the pipe
       anyway. */
    if (p->Draining || FakeLeGated(FALSE, FALSE))
        return;
    FakeLe.InCancel = TRUE;
    route = FakeLeRoute(p, xfer);
    c = FakeLeFindCancel(p, route);
    /* A transfer held at the route's gate: taken out, it completes as
       cancelled when the cancel's work runs. */
    if (c != NULL && FakeLeUnhold(c, xfer)) {
        xfer->Lower[0] = c->Doomed;
        c->Doomed = xfer;
        FakeLe.InCancel = FALSE;
        return;
    }
    /* Not the layer below's (refused, never submitted, ended): nothing. */
    if (!FakeLeQueued(p, xfer)) {
        FakeLe.InCancel = FALSE;
        return;
    }
    if (c == NULL) {
        i = 0;
        while (i < FAKE_CANCELS && FakeLe.Cancels[i].InUse)
            i++;
        if (i == FAKE_CANCELS) {
            FakeLe.Violations++;
            FakeLe.LastViolation = "the fake's cancel records are full";
            FakeLe.InCancel = FALSE;
            return;
        }
        c = &FakeLe.Cancels[i];
        memset(c, 0, sizeof(*c));
        c->InUse = TRUE;
        c->Pipe = p;
        c->Stream = route;
    }
    /* The target set, fixed now: under the collateral rule, every
       transfer accepted on the route before this call and queued on it,
       whether before or after the one named in the queue's order, then
       the one named. A transfer submitted after this call is held at the
       gate, not queued, so it is never in the set. */
    if (FakeLe.CancelCollateral) {
        for (at = p->Head; at != NULL; at = (RDCUCL_XFER *)at->Lower[0])
            if (at != xfer && FakeLeRoute(p, at) == route)
                FakeLeTarget(c, at, FAKE_GEN(at));
    }
    FakeLeTarget(c, xfer, FAKE_GEN(xfer));
    FakeLe.InCancel = FALSE;
}

RDCUCL_STATUS RdcuClPipeCancel(RDCUCL_PIPE *pipe)
{
    BOOLEAN kept;

    if (!FakeLeAllowed("RdcuClPipeCancel", FAKE_CTX_WORK))
        return RDCUCL_E_PARAM;
    if (!FakeLePipeValid(pipe))
        return RDCUCL_E_PARAM;
    if (FakeLeGated(TRUE, FALSE))
        return RDCUCL_E_BUSY;
    if (FakeLe.PipeCancelStatus != RDCUCL_OK) {
        RDCUCL_STATUS refused = FakeLe.PipeCancelStatus;

        FakeLe.PipeCancelStatus = RDCUCL_OK;
        return refused;
    }
    pipe->Draining = TRUE;
    FakeLeOpWait(FALSE);
    kept = FakeLeDrain(pipe, TRUE);
    if (pipe->Acked)
        pipe->Held = TRUE;
    if (kept)
        return RDCUCL_E_KEPT;
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuClPipeReset(RDCUCL_PIPE *pipe)
{
    if (!FakeLeAllowed("RdcuClPipeReset", FAKE_CTX_WORK))
        return RDCUCL_E_PARAM;
    if (!FakeLePipeValid(pipe))
        return RDCUCL_E_PARAM;
    if (FakeLeGated(FALSE, FALSE))
        return RDCUCL_E_BUSY;
    pipe->Draining = TRUE;
    FakeLeOpWait(FALSE);
    if (!FakeLePipeValid(pipe))
        return RDCUCL_E_PARAM;
    /* Kept: nothing is sent, the pipe stays as it was. */
    if (FakeLeDrain(pipe, TRUE))
        return RDCUCL_E_KEPT;
    if (pipe->Dev->Gone)
        return RDCUCL_E_GONE;       /* drained, nothing sent */
    if (FakeLe.PipeResetStatus != RDCUCL_OK) {
        RDCUCL_STATUS r = FakeLe.PipeResetStatus;

        FakeLe.PipeResetStatus = RDCUCL_OK;
        return r;                   /* drained, nothing sent */
    }
    pipe->Held = FALSE;
    FakeLe.PipeResets++;
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuClDevReset(RDCUCL_DEV *dev, ULONG kind)
{
    ULONG i;
    BOOLEAN kept = FALSE;
    RDCUCL_STATUS result = RDCUCL_OK, r;

    if (!FakeLeAllowed("RdcuClDevReset", FAKE_CTX_WORK))
        return RDCUCL_E_PARAM;
    if (dev != &FakeLe.Dev || (kind != RDCUCL_RESET_PORT && kind != RDCUCL_RESET_CYCLE))
        return RDCUCL_E_PARAM;
    /* No nested reset, from a reset entry included. */
    if (FakeLe.ResetPhase != FAKE_RESET_NONE)
        return RDCUCL_E_BUSY;
    if (kind == RDCUCL_RESET_CYCLE) {
        FakeLe.CyclesAsked++;
        if (FakeLe.CycleStatus != RDCUCL_OK) {
            FakeLe.LastResetKind = kind;
            FakeLe.LastResetResult = FakeLe.CycleStatus;
            return FakeLe.CycleStatus;
        }
        for (i = 0; i < FAKE_PIPES; i++)
            if (FakeLe.Pipes[i].InUse)
                FakeLe.Pipes[i].Draining = TRUE;
        FakeLeOpWait(FALSE);
        for (i = 0; i < FAKE_PIPES; i++)
            if (FakeLe.Pipes[i].InUse && FakeLeClosePipe(&FakeLe.Pipes[i]))
                kept = TRUE;
        for (i = 0; i < FAKE_IFS; i++)
            dev->Alt[i] = 0;
        FakeLe.DevResets++;
        FakeLe.LastResetKind = kind;
        dev->Gone = TRUE;
        FakeLe.LastResetResult = kept ? RDCUCL_E_KEPT : RDCUCL_OK;
        return FakeLe.LastResetResult;
    }

    /* Step 1: the gate, every pipe marked before any entry runs; the
       function's ResetBegin; every pipe drained and closed. */
    FakeLe.ResetPhase = FAKE_RESET_BEGIN;
    FakeLeResetKept = FALSE;
    for (i = 0; i < FAKE_PIPES; i++) {
        if (FakeLe.Pipes[i].InUse) {
            FakeLe.Pipes[i].Draining = TRUE;
            if (FakeLe.Pipes[i].Kept)
                FakeLeResetKept = TRUE;
        }
    }
    if (FakeLe.ResetBegin != NULL)
        FakeLe.ResetBegin(FakeLe.ResetContext);
    FakeLeOpWait(FALSE);
    for (i = 0; i < FAKE_PIPES; i++)
        if (FakeLe.Pipes[i].InUse)
            FakeLeClosePipe(&FakeLe.Pipes[i]);
    /* The port reset and the configuration, unless a transfer is kept. */
    if (FakeLeResetKept) {
        result = RDCUCL_E_KEPT;
    } else if (dev->Gone) {
        result = RDCUCL_E_GONE;     /* drained, the port not reset */
    } else if (FakeLe.PortResetStatus != RDCUCL_OK) {
        result = FakeLe.PortResetStatus;
        if (result == RDCUCL_E_GONE)
            dev->Gone = TRUE;
    } else {
        FakeLe.DevResets++;
        for (i = 0; i < FAKE_IFS; i++) {
            dev->Alt[i] = 0;
            dev->Selected[i] = FALSE;
        }
    }

    /* Step 2: the restore, still gated; not run after a failure. */
    FakeLe.ResetPhase = FAKE_RESET_RESTORE;
    if (result == RDCUCL_OK && FakeLe.ResetRestore != NULL) {
        r = FakeLe.ResetRestore(FakeLe.ResetContext);
        if (r != RDCUCL_OK)
            result = r;
    }

    /* Step 3: the gate lifted, the end with the result. */
    FakeLe.ResetPhase = FAKE_RESET_END;
    if (FakeLe.ResetEnd != NULL)
        FakeLe.ResetEnd(FakeLe.ResetContext, result);
    FakeLe.ResetPhase = FAKE_RESET_NONE;
    FakeLe.LastResetKind = kind;
    FakeLe.LastResetResult = result;
    return result;
}

RDCUCL_STATUS RdcuClDevQuery(RDCUCL_DEV *dev, ULONG name, ULONG *value)
{
    if (dev != &FakeLe.Dev || value == NULL)
        return RDCUCL_E_PARAM;
    if (name == RDCUCL_Q_MAX_TRANSFER && !FakeLe.NoMaxTransfer) {
        *value = FakeLe.MaxTransfer;
        return RDCUCL_OK;
    }
    if (name == RDCUCL_Q_MAX_CONTROL && FakeLe.MaxControl != 0) {
        *value = FakeLe.MaxControl;
        return RDCUCL_OK;
    }
    return RDCUCL_E_NOT_SUPPLIED;
}

RDCUCL_STATUS RdcuClBusFrame(RDCUCL_DEV *dev, ULONG *frame)
{
    if (frame != NULL)
        *frame = 0;
    if (!FakeLeAllowed("RdcuClBusFrame", FAKE_CTX_WORK))
        return RDCUCL_E_PARAM;
    if (dev != &FakeLe.Dev || frame == NULL)
        return RDCUCL_E_PARAM;
    if (FakeLeGated(FALSE, FALSE))
        return RDCUCL_E_BUSY;
    if (dev->Gone)
        return RDCUCL_E_GONE;
    if (FakeLe.FrameStatus != RDCUCL_OK)
        return FakeLe.FrameStatus;
    if (FakeLeOpWait(TRUE))
        return RDCUCL_E_CANCELLED;
    /* read when the request ends, as a stack answers it */
    *frame = FakeLeFrame();
    FakeLe.FrameQueries++;
    return RDCUCL_OK;
}

/* Checks a pipe set: count within bounds, each pipe valid, bulk, and
   named once. */
static BOOLEAN FakeLeSetValid(RDCUCL_PIPE *const *pipes, ULONG count)
{
    ULONG i, j;

    if (pipes == NULL || count == 0 || count > RDCUCL_STREAMS_PIPES_MAX)
        return FALSE;
    for (i = 0; i < count; i++) {
        if (!FakeLePipeValid(pipes[i]) || pipes[i]->Type != 2)
            return FALSE;
        for (j = 0; j < i; j++)
            if (pipes[j] == pipes[i])
                return FALSE;
    }
    return TRUE;
}

static ULONG FakeLeStreamsFor(RDCUCL_PIPE *const *pipes, ULONG count)
{
    ULONG i, n;

    if (FakeLe.Dev.Speed < RDCUCL_SPEED_SUPER)
        return 0;
    n = FakeLe.StreamsLimit;
    for (i = 0; i < count; i++)
        if (pipes[i]->MaxStreams < n)
            n = pipes[i]->MaxStreams;
    return n;
}

RDCUCL_STATUS RdcuClStreamsQuery(RDCUCL_PIPE *const *pipes, ULONG count,
                                 ULONG *streams, ULONG *flags)
{
    /* Only reads and never waits: passes every step of a device reset. */
    if (!FakeLeAllowed("RdcuClStreamsQuery", FAKE_CTX_WORK))
        return RDCUCL_E_PARAM;
    if (streams == NULL || flags == NULL || !FakeLeSetValid(pipes, count))
        return RDCUCL_E_PARAM;
    *streams = FakeLeStreamsFor(pipes, count);
    *flags = FakeLe.HcFlagged ? RDCUCL_STREAMS_HC_FLAGGED : 0;
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuClStreamsOpen(RDCUCL_PIPE *const *pipes, ULONG count,
                                ULONG want, ULONG flags,
                                RDCUCL_STREAMS *answer)
{
    ULONG i, max;

    if (!FakeLeAllowed("RdcuClStreamsOpen", FAKE_CTX_WORK))
        return RDCUCL_E_PARAM;
    if (answer == NULL || !FakeLeSetValid(pipes, count) ||
        (flags & ~RDCUCL_STREAMS_CLIENT_RECOVERS) != 0)
        return RDCUCL_E_PARAM;
    memset(answer, 0, sizeof(*answer));
    if (FakeLeGated(FALSE, TRUE))
        return RDCUCL_E_BUSY;
    for (i = 0; i < count; i++)
        if (pipes[i]->Streams != 0 || pipes[i]->Accepted != 0)
            return RDCUCL_E_PARAM;
    max = FakeLeStreamsFor(pipes, count);
    if (max == 0)
        return RDCUCL_E_NOT_SUPPLIED;
    if (want == 0 || want > max)
        return RDCUCL_E_PARAM;
    if (FakeLe.Dev.Gone)
        return RDCUCL_E_GONE;
    if (FakeLeOpWait(TRUE))
        return RDCUCL_E_CANCELLED;
    if (FakeLe.Dev.Gone)
        return RDCUCL_E_GONE;       /* in the wait: no stream */
    /* A completion or the deferred entry may have submitted meanwhile. */
    for (i = 0; i < count; i++)
        if (pipes[i]->Accepted != 0)
            return RDCUCL_E_PARAM;
    answer->Granted = want;
    answer->Flags = FakeLe.HcFlagged ? RDCUCL_STREAMS_HC_FLAGGED : 0;
    for (i = 0; i < count; i++) {
        pipes[i]->Streams = want;
        pipes[i]->HadStreams = TRUE;
        /* Acknowledged only where the controller is flagged and the core
           declared: neither meaning is derived from the other. */
        pipes[i]->Acked = (BOOLEAN)(FakeLe.HcFlagged &&
                                    (flags & RDCUCL_STREAMS_CLIENT_RECOVERS) != 0);
        if (pipes[i]->Acked)
            answer->AckMask |= 1UL << i;
    }
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuClStreamsClose(RDCUCL_PIPE *const *pipes, ULONG count)
{
    ULONG i;
    BOOLEAN kept = FALSE;

    if (!FakeLeAllowed("RdcuClStreamsClose", FAKE_CTX_WORK))
        return RDCUCL_E_PARAM;
    if (!FakeLeSetValid(pipes, count))
        return RDCUCL_E_PARAM;
    if (FakeLeGated(FALSE, FALSE))
        return RDCUCL_E_BUSY;
    for (i = 0; i < count; i++)
        if (pipes[i]->Streams == 0)
            return RDCUCL_E_PARAM;
    for (i = 0; i < count; i++)
        pipes[i]->Draining = TRUE;
    FakeLeOpWait(FALSE);
    for (i = 0; i < count; i++)
        if (FakeLeDrain(pipes[i], FALSE))
            kept = TRUE;
    for (i = 0; i < count; i++) {
        /* The streams closed; the pipe takes no transfer until its
           interface is selected again (HadStreams), so the mark goes. */
        pipes[i]->Draining = FALSE;
        pipes[i]->Streams = 0;
        pipes[i]->Acked = FALSE;
        pipes[i]->Held = FALSE;
    }
    if (kept)
        return RDCUCL_E_KEPT;
    return RDCUCL_OK;
}
