/*
 * rdcuclfh.c - the fake host of the class-driver contract's beside edge
 * (rdcuclfh.h; src/include/rdcuclsv.h; design record 0002, section 11;
 * roadmap task 2.1): every RdcuCl service rdcuclsv.h declares, each
 * checked against the contexts and the lock rdcuclsv.h allows it in.
 * DRAFT, as the contract is. A host test's code: it uses the C library.
 *
 * The rules are ClFhRules below, one row per service, written from the
 * comment of each service in rdcuclsv.h and from the lock's list in its
 * head comment: the contexts it may be called in, and whether it may be
 * called with an instance's lock held. Interrupt context is in no row
 * (roadmap question 136); the lock's list is question 137's; a lock
 * taken while another is held, the same instance's or another's, is
 * question 141's violation, recorded as the lock held.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdcuclfh.h"
#include "rdcuclfw.h"

/* ---- The rules --------------------------------------------------------- */

#define IN_W        0x01u   /* work */
#define IN_D        0x02u   /* deferred */
#define UNDER_LOCK  0x04u   /* with an instance's lock held */

#define WD          (IN_W | IN_D)

typedef struct ClFhRule {
    const char *Name;
    unsigned    Flags;
} CLFH_RULE;

/*
 * "any" is work or deferred on this edge (question 136). A service that
 * may wait is work only and never under the lock. Under the lock: the
 * services the head comment of rdcuclsv.h lists (RdcuClUnlock,
 * RdcuClClockMs, RdcuClStall, RdcuClEventSet, RdcuClEventReset,
 * RdcuClWakeWork, RdcuClTimerAt, RdcuClLogLine) and no other.
 */
static const CLFH_RULE ClFhRules[CLFH_SVC_COUNT] = {
    { "RdcuClMemAlloc",     WD },                   /* work, deferred; lock not held */
    { "RdcuClMemFree",      WD },
    { "RdcuClDmaAlloc",     IN_W },                 /* work; lock not held; may wait */
    { "RdcuClDmaFree",      IN_W },
    { "RdcuClLock",         WD },                   /* work, deferred; lock not held */
    { "RdcuClUnlock",       WD | UNDER_LOCK },      /* work, deferred; the lock held */
    { "RdcuClClockMs",      WD | UNDER_LOCK },      /* any; lock held or not */
    { "RdcuClStall",        WD | UNDER_LOCK },
    { "RdcuClSleep",        IN_W },                 /* work; lock not held; may wait */
    { "RdcuClEventInit",    WD },                   /* any; lock not held */
    { "RdcuClEventSet",     WD | UNDER_LOCK },      /* any; lock held or not */
    { "RdcuClEventReset",   WD | UNDER_LOCK },
    { "RdcuClEventWait",    IN_W },                 /* work; lock not held; may wait */
    { "RdcuClWakeWork",     WD | UNDER_LOCK },      /* any; lock held or not */
    { "RdcuClTimerAt",      WD | UNDER_LOCK },
    { "RdcuClConfigGet",    IN_W },                 /* work; lock not held; may wait */
    { "RdcuClLogLine",      WD | UNDER_LOCK }       /* any; lock held or not */
};

static const char *const ClFhWhyNames[] = {
    "none", "context", "lock held", "not held", "another token", "argument",
    "entry"
};

static const char *const ClFhEntryNames[CLFH_ENT_COUNT] = {
    "Attach", "Detach", "Work", "Deferred", "ResetBegin", "ResetRestore",
    "ResetEnd", "Suspend", "Resume", "RdcuClDevReset"
};

const char *ClFhServiceName(int svc)
{
    if (svc >= CLFH_ENT_ATTACH && svc < CLFH_ENT_ATTACH + CLFH_ENT_COUNT)
        return ClFhEntryNames[svc - CLFH_ENT_ATTACH];
    if (svc < 0 || svc >= CLFH_SVC_COUNT)
        return "?";
    return ClFhRules[svc].Name;
}

const char *ClFhWhyName(int why)
{
    if (why < 0 || why > CLFH_WHY_ENTRY)
        return "?";
    return ClFhWhyNames[why];
}

/* ---- The fake's state ------------------------------------------------ */

#define CLFH_LOCKS_MAX  8

static int Ctx;
static int LockDepth;                           /* entries of the stack in use */
static RDCUCL_HOST *LockOwner[CLFH_LOCKS_MAX];  /* innermost last */
static RDCUCL_TOKEN LockToken[CLFH_LOCKS_MAX];
static int ViolationCount;
static int ViolationSvc[CLFH_VIOLATIONS_KEPT];
static int ViolationWhy[CLFH_VIOLATIONS_KEPT];
static ULONG NowMs;

ULONG ClFhNowUs;
int ClFhStepOnly;
ULONG ClFhWaitJumps;
ULONG ClFhStalls;
void (*ClFhStallHook)(void);
void (*ClFhBeforeLock)(void);
void (*ClFhAfterUnlock)(void);
int ClFhMemLive;
int ClFhMemFailAt;
int ClFhDmaLive;
int ClFhDmaFailAt;
ULONG ClFhDmaNext = 0x00100000UL;
int ClFhLogLines;
int ClFhLogDropped;
BOOLEAN ClFhLogDrop;
char ClFhLogLast[256];
void (*ClFhLogHook)(const char *text);

#define CLFH_DMA_MAX    32

typedef struct ClFhDma {
    RDCUCL_HOST    *Host;
    void           *Raw;        /* what calloc returned */
    void           *Cpu;        /* aligned as asked */
    ULONG           Size;
} CLFH_DMA;

static CLFH_DMA DmaBlocks[CLFH_DMA_MAX];

/* Ordinary blocks given and not yet given back, so that a free of what
   was not given, or given back already, is recorded and not carried out,
   and ClFhReset gives back what is still held. */
#define CLFH_MEM_MAX    256

static void *MemBlocks[CLFH_MEM_MAX];

/* The entries as the fake runs them (rdcuclen.h, "Contexts"). */
#define CLFH_NEST_MAX   8

static int SavedCtx[CLFH_NEST_MAX];
static int SavedEntry[CLFH_NEST_MAX];
static RDCUCL_HOST *SavedHost[CLFH_NEST_MAX];
static ULONG SavedGen[CLFH_NEST_MAX];   /* the host's when entered */
static ULONG LastGen;               /* not reset by ClFhReset */
static int NestDepth;
static RDCUCL_HOST *ResetHost;      /* the instance whose RdcuClDevReset runs, NULL none */
static ULONG ResetNo;               /* that reset's number, 0 none */
static ULONG ResetCount;            /* the last number given; not reset by ClFhReset */

/* A host with no thread. */
static CLFH_EXEC *Execs[CLFH_EXECS_MAX];
static CLFH_EXEC *Cur;              /* the executor whose stack runs, NULL none */

/* The fake's event, inside RDCUCL_EVENT's storage. */
#define CLFH_EVENT_MAGIC 0x43484556UL

typedef struct ClFhEvent {
    ULONG   Magic;
    ULONG   Kind;
    ULONG   Signalled;
} CLFH_EVENT;

typedef char ClFhEventFits[sizeof(CLFH_EVENT) <= sizeof(RDCUCL_EVENT) ? 1 : -1];

void ClFhSetContext(int ctx)
{
    Ctx = ctx;
}

int ClFhContext(void)
{
    return Ctx;
}

int ClFhViolations(void)
{
    return ViolationCount;
}

int ClFhViolationAt(int i, int *svc, int *why)
{
    if (i < 0 || i >= ViolationCount || i >= CLFH_VIOLATIONS_KEPT)
        return 0;
    *svc = ViolationSvc[i];
    *why = ViolationWhy[i];
    return 1;
}

int ClFhLocksHeld(void)
{
    return LockDepth;
}

RDCUCL_HOST *ClFhLockOwner(void)
{
    return LockDepth > 0 ? LockOwner[LockDepth - 1] : (RDCUCL_HOST *)NULL;
}

static void Violate(int svc, int why)
{
    if (ViolationCount < CLFH_VIOLATIONS_KEPT) {
        ViolationSvc[ViolationCount] = svc;
        ViolationWhy[ViolationCount] = why;
    }
    ViolationCount++;
}

/* The table's check: the context first, then the lock, the first that
   fails recorded. Returns nonzero when the call is allowed. */
static int Check(int svc)
{
    unsigned f = ClFhRules[svc].Flags;
    unsigned need;

    ClFhCountCall();
    switch (Ctx) {
    case CLFH_CTX_WORK:     need = IN_W; break;
    case CLFH_CTX_DEFERRED: need = IN_D; break;
    default:                need = 0; break;   /* none, interrupt */
    }
    if (need == 0 || (f & need) == 0) {
        Violate(svc, CLFH_WHY_CONTEXT);
        return 0;
    }
    if (LockDepth > 0 && (f & UNDER_LOCK) == 0) {
        Violate(svc, CLFH_WHY_LOCK_HELD);
        return 0;
    }
    return 1;
}

/* The table's check and the handle's. Returns zero for a NULL handle,
   which the service then does not touch; a handle not initialized is
   recorded and carried out on. */
static int CheckHost(int svc, RDCUCL_HOST *host)
{
    if (Check(svc) && (host == (RDCUCL_HOST *)NULL || host->Magic != CLFH_HOST_MAGIC))
        Violate(svc, CLFH_WHY_ARG);
    return host != (RDCUCL_HOST *)NULL;
}

void ClFhSetGeneration(ULONG last)
{
    LastGen = last;
}

/* Whether an entry running or parked was entered in generation g. */
static int GenHeld(ULONG g)
{
    int i, k;

    for (i = 0; i < NestDepth && i < CLFH_NEST_MAX; i++)
        if (SavedGen[i] == g)
            return 1;
    for (i = 0; i < CLFH_EXECS_MAX; i++)
        if (Execs[i] != (CLFH_EXEC *)NULL && Execs[i]->State == CLFH_EXEC_PARKED)
            for (k = 0; k < Execs[i]->NestKept && k < CLFH_EXEC_NEST; k++)
                if (Execs[i]->KeptGen[k] == g)
                    return 1;
    return 0;
}

void ClFhHostInit(RDCUCL_HOST *host, const RDCUCL_SETTING *settings,
                  ULONG count)
{
    memset(host, 0, sizeof(*host));
    host->Magic = CLFH_HOST_MAGIC;
    do
        LastGen++;
    while (LastGen == 0 || GenHeld(LastGen));
    host->Generation = LastGen;
    host->Settings = settings;
    host->SettingCount = count;
}

void ClFhDetachBegin(RDCUCL_HOST *host)
{
    if (!host->Cancelled)
        host->CancelledAt = ResetCount;     /* every reset under way now is numbered at most this */
    host->Cancelled = TRUE;
    host->TimerPending = FALSE;
}

void ClFhAttachFailed(RDCUCL_HOST *host)
{
    host->AttachFailed = TRUE;
    host->TimerPending = FALSE;
}

void ClFhConfigStore(RDCUCL_HOST *host, ULONG setting, ULONG value)
{
    if (setting < CLFH_SETTINGS_MAX) {
        host->Store[setting] = value;
        host->StoreHas[setting] = TRUE;
    }
}

void ClFhReset(void)
{
    int i;

    Ctx = CLFH_CTX_NONE;
    LockDepth = 0;
    memset(LockOwner, 0, sizeof(LockOwner));
    memset(LockToken, 0, sizeof(LockToken));
    ViolationCount = 0;
    NowMs = 0;
    ClFhNowUs = 0;
    ClFhStalls = 0;
    ClFhStallHook = 0;
    ClFhBeforeLock = 0;
    ClFhAfterUnlock = 0;
    for (i = 0; i < CLFH_MEM_MAX; i++) {
        if (MemBlocks[i] != NULL)
            free(MemBlocks[i]);
        MemBlocks[i] = NULL;
    }
    ClFhMemLive = 0;
    ClFhMemFailAt = 0;
    NestDepth = 0;
    ResetHost = (RDCUCL_HOST *)NULL;
    ResetNo = 0;
    for (i = 0; i < CLFH_EXECS_MAX; i++) {
        if (Execs[i] != (CLFH_EXEC *)NULL) {
            ClFwDestroy(Execs[i]->Stack);
            Execs[i]->Stack = NULL;
            Execs[i]->State = CLFH_EXEC_IDLE;
        }
        Execs[i] = (CLFH_EXEC *)NULL;
    }
    Cur = (CLFH_EXEC *)NULL;
    for (i = 0; i < CLFH_DMA_MAX; i++) {
        if (DmaBlocks[i].Raw != NULL)
            free(DmaBlocks[i].Raw);
    }
    memset(DmaBlocks, 0, sizeof(DmaBlocks));
    ClFhDmaLive = 0;
    ClFhDmaFailAt = 0;
    ClFhDmaNext = 0x00100000UL;
    ClFhLogLines = 0;
    ClFhLogDropped = 0;
    ClFhLogDrop = FALSE;
    ClFhLogLast[0] = '\0';
    ClFhLogHook = NULL;
}

void ClFhSetClock(ULONG ms)
{
    NowMs = ms;
    ClFhNowUs = 0;
}

void ClFhAdvance(ULONG ms)
{
    NowMs += ms;
}

/* One virtual millisecond of a wait: the clock, then the test's hook in
   deferred context, as a host with no thread runs the deferred entry. */
static void WaitStep(RDCUCL_HOST *host)
{
    int saved;

    NowMs++;
    if (host != (RDCUCL_HOST *)NULL && host->WaitHook != (CLFH_WAIT_HOOK)0) {
        saved = Ctx;
        Ctx = CLFH_CTX_DEFERRED;
        host->WaitHook(host, host->WaitHookContext);
        Ctx = saved;
    }
}

/* The time a wait passes until the first of the moments it has to act at: the
   end of the wait, and, in work context with no lock held, the call's
   budget running out (the look at which the wait parks). Between them
   nothing but the clock changes, as there is no hook to run, so one jump
   lands on the time that stepping a millisecond at a time would reach; with
   a hook the wait steps, each millisecond running it. ClFhStepOnly steps
   always, for the test that the jump lands as the steps do. */
static void WaitAhead(RDCUCL_HOST *host, ULONG start, ULONG ms)
{
    ULONG left = ms - (NowMs - start);
    ULONG used;

    if (ClFhStepOnly || (host != (RDCUCL_HOST *)NULL && host->WaitHook != (CLFH_WAIT_HOOK)0)) {
        WaitStep(host);
        return;
    }
    if (Cur != (CLFH_EXEC *)NULL && Ctx == CLFH_CTX_WORK && LockDepth == 0) {
        used = NowMs - Cur->CallStart;
        if (used < Cur->BudgetMs && Cur->BudgetMs - used < left)
            left = Cur->BudgetMs - used;
    }
    NowMs += left;
    ClFhWaitJumps++;
}

/* The end of a call into an executor, on either way back to the host. */
static void ExecCallEnds(CLFH_EXEC *x)
{
    if (NowMs - x->CallStart > x->CallMsMax)
        x->CallMsMax = NowMs - x->CallStart;
    if (x->Stretch > x->StretchMax)
        x->StretchMax = x->Stretch;
}

/* Parks the running executor: its entries' frames, context and reset set
   aside, the host outside every entry again, until ClFhExecResume. No
   lock is held (ServeWait). */
static void Park(CLFH_EXEC *x, RDCUCL_HOST *host, ULONG start, ULONG ms,
                 RDCUCL_EVENT *ev)
{
    int i;

    x->WaitStart = start;
    x->WaitMs = ms;
    x->Event = ev;
    x->WaitHost = host;
    x->State = CLFH_EXEC_PARKED;
    x->Parks++;
    ExecCallEnds(x);
    x->NestKept = NestDepth - x->NestBase;
    for (i = 0; i < x->NestKept && i < CLFH_EXEC_NEST; i++) {
        x->KeptCtx[i] = SavedCtx[x->NestBase + i];
        x->KeptEntry[i] = SavedEntry[x->NestBase + i];
        x->KeptHost[i] = SavedHost[x->NestBase + i];
        x->KeptGen[i] = SavedGen[x->NestBase + i];
    }
    NestDepth = x->NestBase;
    x->Ctx = Ctx;
    Ctx = CLFH_CTX_NONE;
    x->Reset = ResetHost;
    x->ResetNo = ResetNo;
    ResetNo = 0;
    ResetHost = (RDCUCL_HOST *)NULL;
    Cur = (CLFH_EXEC *)NULL;
    ClFwLeave(x->Stack);
    /* Resumed: ClFhExecResume put all of it back. */
}

/* Every wait: cancelled before signalled before the time passed, looked at
   at each virtual millisecond that has anything to look at (every one while
   a hook runs, else the budget's end and the wait's end: WaitAhead) and
   after the last. Inline until the
   call's budget is spent, then parked, at the first look with time left to
   pass; a wait resumed before it ended parks again with the same time,
   whatever is left of the new call's budget (rdc-usb-core record 0007,
   section 4.1). A wait outside an executor, in a context that may not wait
   or with a lock held (recorded by its service) never parks. */
static ULONG ServeWait(RDCUCL_HOST *host, ULONG ms, RDCUCL_EVENT *ev,
                       int cancellable)
{
    CLFH_EVENT *e = (CLFH_EVENT *)(void *)ev;
    ULONG start = NowMs;
    int parked = 0;

    for (;;) {
        if (cancellable && host != (RDCUCL_HOST *)NULL && host->Cancelled)
            return RDCUCL_WAIT_CANCELLED;
        if (e != (CLFH_EVENT *)NULL && e->Signalled) {
            if (e->Kind == RDCUCL_EVENT_SYNCHRONIZATION)
                e->Signalled = 0;
            return RDCUCL_WAIT_SIGNALLED;
        }
        if (NowMs - start >= ms)
            return RDCUCL_WAIT_ELAPSED;
        if (Cur != (CLFH_EXEC *)NULL && Ctx == CLFH_CTX_WORK && LockDepth == 0 &&
            (parked || NowMs - Cur->CallStart >= Cur->BudgetMs)) {
            Park(Cur, cancellable ? host : (RDCUCL_HOST *)NULL, start, ms, ev);
            parked = 1;
        } else {
            WaitAhead(host, start, ms);
        }
    }
}

ULONG ClFhCallLimit;
ULONG ClFhCallCount;

void ClFhCountCall(void)
{
    if (Cur != (CLFH_EXEC *)NULL)
        Cur->Stretch++;
    /* A core that loops (a broken copy) still calls its host: past the
       limit the test program ends itself, so a run needs no outside kill. */
    ClFhCallCount++;
    if (ClFhCallLimit != 0 && ClFhCallCount > ClFhCallLimit) {
        printf("fake host: %lu calls of the services, the limit passed: a loop\n",
               (unsigned long)ClFhCallCount);
        exit(3);
    }
}

BOOLEAN ClFhLowerWait(ULONG ms, BOOLEAN cancellable)
{
    RDCUCL_HOST *host = (RDCUCL_HOST *)NULL;

    if (NestDepth > 0 && NestDepth <= CLFH_NEST_MAX)
        host = SavedHost[NestDepth - 1];

    return (BOOLEAN)(ServeWait(host, ms, (RDCUCL_EVENT *)NULL, cancellable) ==
                     RDCUCL_WAIT_CANCELLED);
}

/* What a service that may wait beside the two waits takes. */
static void ServiceWait(RDCUCL_HOST *host)
{
    if (Cur != (CLFH_EXEC *)NULL)
        (void)ServeWait(host, Cur->ServiceWaitMs, (RDCUCL_EVENT *)NULL, 0);
}

/* ---- Memory ------------------------------------------------------------ */

PVOID RdcuClMemAlloc(ULONG size)
{
    void *p;
    int i;

    Check(CLFH_SVC_MEM_ALLOC);
    if (ClFhMemFailAt > 0 && --ClFhMemFailAt == 0)
        return NULL;
    for (i = 0; i < CLFH_MEM_MAX && MemBlocks[i] != NULL; i++)
        ;
    if (i == CLFH_MEM_MAX)
        return NULL;            /* the fake's table full: a failure, as a host's */
    p = calloc(1, size ? (size_t)size : 1);
    if (p != NULL) {
        MemBlocks[i] = p;
        ClFhMemLive++;
    }
    return p;
}

void RdcuClMemFree(PVOID p)
{
    int i;

    Check(CLFH_SVC_MEM_FREE);
    if (p == NULL)
        return;
    for (i = 0; i < CLFH_MEM_MAX; i++) {
        if (MemBlocks[i] == p) {
            free(p);
            MemBlocks[i] = NULL;
            ClFhMemLive--;
            return;
        }
    }
    /* Not given, or given back already: recorded, never passed to free. */
    Violate(CLFH_SVC_MEM_FREE, CLFH_WHY_ARG);
}

static int IsPowerOfTwo(ULONG v)
{
    return v != 0 && (v & (v - 1)) == 0;
}

PVOID RdcuClDmaAlloc(RDCUCL_HOST *host, ULONG size, ULONG align,
                     ULONG *devaddr)
{
    int i;
    ULONG dev;
    char *raw;
    CLFH_DMA *b = (CLFH_DMA *)NULL;

    CheckHost(CLFH_SVC_DMA_ALLOC, host);
    ServiceWait(host);
    *devaddr = 0;
    if (size == 0 || !IsPowerOfTwo(align)) {
        Violate(CLFH_SVC_DMA_ALLOC, CLFH_WHY_ARG);
        return NULL;
    }
    if (ClFhDmaFailAt > 0 && --ClFhDmaFailAt == 0)
        return NULL;
    for (i = 0; i < CLFH_DMA_MAX; i++) {
        if (DmaBlocks[i].Raw == NULL) {
            b = &DmaBlocks[i];
            break;
        }
    }
    if (b == (CLFH_DMA *)NULL)
        return NULL;
    /* The device address: aligned, and the whole block below 4 GB. */
    dev = (ClFhDmaNext + align - 1) & ~(align - 1);
    if (dev < ClFhDmaNext || (ULONG)(dev + size - 1) < dev)
        return NULL;
    b->Raw = calloc(1, (size_t)size + (size_t)align);
    if (b->Raw == NULL)
        return NULL;
    /* The CPU address aligned as asked within what calloc gave. */
    raw = (char *)b->Raw;
    while (((size_t)raw & (size_t)(align - 1)) != 0)
        raw++;
    b->Cpu = raw;
    b->Size = size;
    b->Host = host;
    ClFhDmaNext = dev + size;
    ClFhDmaLive++;
    *devaddr = dev;
    return b->Cpu;
}

void RdcuClDmaFree(RDCUCL_HOST *host, PVOID p, ULONG size)
{
    int i;

    CheckHost(CLFH_SVC_DMA_FREE, host);
    ServiceWait(host);
    for (i = 0; i < CLFH_DMA_MAX; i++) {
        if (DmaBlocks[i].Raw != NULL && DmaBlocks[i].Cpu == p) {
            if (DmaBlocks[i].Size != size || DmaBlocks[i].Host != host)
                Violate(CLFH_SVC_DMA_FREE, CLFH_WHY_ARG);
            free(DmaBlocks[i].Raw);
            memset(&DmaBlocks[i], 0, sizeof(DmaBlocks[i]));
            ClFhDmaLive--;
            return;
        }
    }
    Violate(CLFH_SVC_DMA_FREE, CLFH_WHY_ARG);
}

/* ---- The instance's lock ----------------------------------------------- */

/* Each lock is one instance's: the fake keeps the instance that took it
   and gives a token naming the instance and the depth it was taken at, so
   an unlock by another instance, out of order, or with another token is
   refused and leaves the lock held. A lock taken with one held (question
   136) is recorded by the table's check and carried out on the stack. */
RDCUCL_TOKEN RdcuClLock(RDCUCL_HOST *host)
{
    RDCUCL_TOKEN t;

    if (!CheckHost(CLFH_SVC_LOCK, host))
        return (RDCUCL_TOKEN)NULL;
    if (ClFhBeforeLock != NULL) {
        ClFhBeforeLock();
    }
    host->Locks++;
    t = (RDCUCL_TOKEN)((char *)host + 1 + LockDepth);
    if (LockDepth < CLFH_LOCKS_MAX) {
        LockOwner[LockDepth] = host;
        LockToken[LockDepth] = t;
        LockDepth++;
    }
    return t;
}

void RdcuClUnlock(RDCUCL_HOST *host, RDCUCL_TOKEN token)
{
    CheckHost(CLFH_SVC_UNLOCK, host);
    if (LockDepth == 0 || LockOwner[LockDepth - 1] != host) {
        Violate(CLFH_SVC_UNLOCK, CLFH_WHY_NOT_HELD);
        return;
    }
    if (token != LockToken[LockDepth - 1]) {
        Violate(CLFH_SVC_UNLOCK, CLFH_WHY_TOKEN);
        return;
    }
    LockDepth--;
    LockOwner[LockDepth] = (RDCUCL_HOST *)NULL;
    LockToken[LockDepth] = (RDCUCL_TOKEN)NULL;
    if (ClFhAfterUnlock != NULL) {
        ClFhAfterUnlock();
    }
}

/* ---- Time -------------------------------------------------------------- */

ULONG RdcuClClockMs(void)
{
    Check(CLFH_SVC_CLOCK_MS);
    return NowMs;
}

void RdcuClStall(ULONG us)
{
    Check(CLFH_SVC_STALL);
    ClFhNowUs += us % 1000UL;
    NowMs += us / 1000UL + ClFhNowUs / 1000UL;
    ClFhNowUs %= 1000UL;
    ClFhStalls++;
    if (ClFhStallHook != 0)
        ClFhStallHook();
}

/* ---- Waiting ----------------------------------------------------------- */

ULONG RdcuClSleep(RDCUCL_HOST *host, ULONG ms)
{
    if (!CheckHost(CLFH_SVC_SLEEP, host))
        return RDCUCL_WAIT_CANCELLED;
    host->Sleeps++;
    return ServeWait(host, ms, (RDCUCL_EVENT *)NULL, 1);
}

static CLFH_EVENT *EventOf(int svc, RDCUCL_EVENT *ev, int need_init)
{
    CLFH_EVENT *e = (CLFH_EVENT *)(void *)ev;

    if (ev == (RDCUCL_EVENT *)NULL) {
        Violate(svc, CLFH_WHY_ARG);
        return (CLFH_EVENT *)NULL;
    }
    if (need_init && e->Magic != CLFH_EVENT_MAGIC)
        Violate(svc, CLFH_WHY_ARG);
    return e;
}

void RdcuClEventInit(RDCUCL_HOST *host, RDCUCL_EVENT *ev, ULONG kind)
{
    CLFH_EVENT *e;

    CheckHost(CLFH_SVC_EVENT_INIT, host);
    e = EventOf(CLFH_SVC_EVENT_INIT, ev, 0);
    if (e == (CLFH_EVENT *)NULL)
        return;
    if (kind != RDCUCL_EVENT_SYNCHRONIZATION && kind != RDCUCL_EVENT_NOTIFICATION)
        Violate(CLFH_SVC_EVENT_INIT, CLFH_WHY_ARG);
    e->Magic = CLFH_EVENT_MAGIC;
    e->Kind = kind;
    e->Signalled = 0;
}

void RdcuClEventSet(RDCUCL_HOST *host, RDCUCL_EVENT *ev)
{
    CLFH_EVENT *e;

    CheckHost(CLFH_SVC_EVENT_SET, host);
    e = EventOf(CLFH_SVC_EVENT_SET, ev, 1);
    if (e != (CLFH_EVENT *)NULL)
        e->Signalled = 1;
    if (host != (RDCUCL_HOST *)NULL && LockDepth > 0 && LockOwner[LockDepth - 1] == host)
        host->SetsLocked++;
}

void RdcuClEventReset(RDCUCL_HOST *host, RDCUCL_EVENT *ev)
{
    CLFH_EVENT *e;

    CheckHost(CLFH_SVC_EVENT_RESET, host);
    e = EventOf(CLFH_SVC_EVENT_RESET, ev, 1);
    if (e != (CLFH_EVENT *)NULL)
        e->Signalled = 0;
}

ULONG RdcuClEventWait(RDCUCL_HOST *host, RDCUCL_EVENT *ev, ULONG ms)
{
    if (!CheckHost(CLFH_SVC_EVENT_WAIT, host))
        return RDCUCL_WAIT_CANCELLED;
    host->Waits++;
    if (EventOf(CLFH_SVC_EVENT_WAIT, ev, 1) == (CLFH_EVENT *)NULL)
        return RDCUCL_WAIT_TIMED_OUT;
    return ServeWait(host, ms, ev, 1);
}

/* ---- The entries, asked for -------------------------------------------- */

void RdcuClWakeWork(RDCUCL_HOST *host)
{
    if (CheckHost(CLFH_SVC_WAKE_WORK, host))
        host->Wakes++;
}

void RdcuClTimerAt(RDCUCL_HOST *host, ULONG ms)
{
    ULONG due;

    if (!CheckHost(CLFH_SVC_TIMER_AT, host))
        return;
    host->TimerAsks++;
    /* The horizon (rdcuclsv.h): a delay above RDCUCL_TIMER_MAX is the
       core's error, recorded and not taken, so a pending deadline is never
       displaced by one that only looks earlier across the wrap. Within it
       the earlier is chosen by what remains from now: a pending deadline
       already due (remaining 0 or less) is kept. */
    if (ms > RDCUCL_TIMER_MAX) {
        Violate(CLFH_SVC_TIMER_AT, CLFH_WHY_ARG);
        return;
    }
    if (host->Cancelled || host->AttachFailed)
        return;                 /* no run is made once the detach has begun */
    due = NowMs + ms;
    if (!host->TimerPending || (LONG)(host->TimerDue - NowMs) > (LONG)ms)
        host->TimerDue = due;
    host->TimerPending = TRUE;
}

/* ---- Settings ---------------------------------------------------------- */

RDCUCL_STATUS RdcuClConfigGet(RDCUCL_HOST *host, ULONG setting,
                              ULONG *value)
{
    const RDCUCL_SETTING *s;
    ULONG v;

    if (!CheckHost(CLFH_SVC_CONFIG_GET, host))
        return RDCUCL_E_PARAM;
    if (value == (ULONG *)NULL) {
        Violate(CLFH_SVC_CONFIG_GET, CLFH_WHY_ARG);
        return RDCUCL_E_PARAM;
    }
    if (setting >= host->SettingCount || host->Settings == (const RDCUCL_SETTING *)NULL)
        return RDCUCL_E_PARAM;
    ServiceWait(host);
    s = &host->Settings[setting];
    v = s->Default;
    if (setting < CLFH_SETTINGS_MAX && host->StoreHas[setting] &&
        host->Store[setting] >= s->Min && host->Store[setting] <= s->Max)
        v = host->Store[setting];
    *value = v;
    return RDCUCL_OK;
}

/* ---- Log --------------------------------------------------------------- */

BOOLEAN RdcuClLogLine(const char *text)
{
    const char *c;

    Check(CLFH_SVC_LOG_LINE);
    if (text == (const char *)NULL) {
        Violate(CLFH_SVC_LOG_LINE, CLFH_WHY_ARG);
        return FALSE;
    }
    for (c = text; *c != '\0'; c++) {
        if ((unsigned char)*c >= 0x80) {
            Violate(CLFH_SVC_LOG_LINE, CLFH_WHY_ARG);
            break;
        }
    }
    if (ClFhLogDrop) {
        ClFhLogDropped++;
        return FALSE;
    }
    strncpy(ClFhLogLast, text, sizeof(ClFhLogLast) - 1);
    ClFhLogLast[sizeof(ClFhLogLast) - 1] = '\0';
    if (ClFhLogHook != NULL) {
        ClFhLogHook(text);
    }
    ClFhLogLines++;
    return TRUE;
}

/* ---- The entries, run by the host (rdcuclen.h, "Contexts") --------------- */

static int IsResetEntry(int entry)
{
    return entry == CLFH_ENT_RESET_BEGIN || entry == CLFH_ENT_RESET_RESTORE ||
           entry == CLFH_ENT_RESET_END;
}

/* Whether a reset is under way on a parked executor: the executor's reset
   bracket, kept aside while it parks, has no other record. */
static int ResetParked(void)
{
    int i;

    for (i = 0; i < CLFH_EXECS_MAX; i++)
        if (Execs[i] != (CLFH_EXEC *)NULL && Execs[i]->State == CLFH_EXEC_PARKED &&
            Execs[i]->Reset != (RDCUCL_HOST *)NULL)
            return 1;
    return 0;
}

/* The checks, in order: the entry known, no lock held, then the executor's
   rule for the entry; the first that fails recorded, and the entry carried
   out all the same (its context set) so that the test runs on. */
void ClFhEnter(RDCUCL_HOST *host, int entry)
{
    if (entry < CLFH_ENT_ATTACH || entry >= CLFH_ENT_DEV_RESET || host == (RDCUCL_HOST *)NULL) {
        Violate(entry, CLFH_WHY_ARG);
        return;
    }
    if (LockDepth > 0)
        Violate(entry, CLFH_WHY_LOCK_HELD);
    else if (entry == CLFH_ENT_DEFERRED) {
        if (host->DeferredDepth > 0)
            Violate(entry, CLFH_WHY_ENTRY);         /* never inside its own Deferred */
        else if (host->Cancelled)
            Violate(entry, CLFH_WHY_ENTRY);         /* never once the detach has begun */
        else if (host->Attaching || host->AttachFailed)
            Violate(entry, CLFH_WHY_ENTRY);         /* nor before an Attach has succeeded */
    } else if (IsResetEntry(entry)) {
        if (ResetHost == (RDCUCL_HOST *)NULL)
            Violate(entry, CLFH_WHY_ENTRY);         /* only inside an RdcuClDevReset */
        else if (host->Detached)
            Violate(entry, CLFH_WHY_ENTRY);         /* none once its Detach was entered */
        else if (entry == CLFH_ENT_RESET_BEGIN && host->InReset)
            Violate(entry, CLFH_WHY_ENTRY);         /* a reset begun inside the instance's own reset */
        else if (entry == CLFH_ENT_RESET_BEGIN && host->Cancelled && ResetNo > host->CancelledAt)
            Violate(entry, CLFH_WHY_ENTRY);         /* no reset begun for it once its detach has;
                                                       one under way when it began, on this stack or
                                                       parked, runs to its end */
    } else if (host->WorkDepth > 0)
        Violate(entry, CLFH_WHY_ENTRY);             /* one work entry at a time */
    else if (entry == CLFH_ENT_DETACH && host->DeferredDepth > 0)
        Violate(entry, CLFH_WHY_ENTRY);             /* a Deferred running has returned first */
    else if (entry == CLFH_ENT_DETACH && (ResetHost != (RDCUCL_HOST *)NULL || host->InReset || ResetParked()))
        Violate(entry, CLFH_WHY_ENTRY);             /* never beside a reset of its device, one parked on an executor included */
    if (entry == CLFH_ENT_DETACH) {
        ClFhDetachBegin(host);
        host->Detached = TRUE;
    }
    if (entry == CLFH_ENT_RESET_BEGIN)
        host->InReset = TRUE;
    if (entry == CLFH_ENT_ATTACH) {
        host->Attaching = TRUE;
        host->AttachFailed = FALSE;
    }
    if (NestDepth < CLFH_NEST_MAX) {
        SavedCtx[NestDepth] = Ctx;
        SavedEntry[NestDepth] = entry;
        SavedHost[NestDepth] = host;
        SavedGen[NestDepth] = host->Generation;
    }
    NestDepth++;
    if (entry == CLFH_ENT_DEFERRED) {
        host->DeferredDepth++;
        Ctx = CLFH_CTX_DEFERRED;
    } else {
        host->WorkDepth++;
        Ctx = CLFH_CTX_WORK;
    }
}

void ClFhLeave(RDCUCL_HOST *host, int entry)
{
    int top = NestDepth - 1;

    if (NestDepth == 0 || (top < CLFH_NEST_MAX &&
                           (SavedEntry[top] != entry || SavedHost[top] != host))) {
        Violate(entry, CLFH_WHY_ENTRY);             /* not the innermost entry */
        return;
    }
    if (top < CLFH_NEST_MAX)
        Ctx = SavedCtx[top];
    NestDepth--;
    if (top < CLFH_NEST_MAX && SavedGen[top] != host->Generation)
        return;                 /* the host made again since: not counted there */
    if (entry == CLFH_ENT_ATTACH)
        host->Attaching = FALSE;
    if (entry == CLFH_ENT_RESET_END)
        host->InReset = FALSE;
    if (entry == CLFH_ENT_DEFERRED)
        host->DeferredDepth--;
    else
        host->WorkDepth--;
}

/* RdcuClDevReset as an adapter runs it (record 0008, section 3.8): called
   by the core from one of its work entries, in work context, with no lock
   held; no reset already running. */
int ClFhDevResetBegin(RDCUCL_HOST *host)
{
    if (Ctx != CLFH_CTX_WORK || host == (RDCUCL_HOST *)NULL || host->WorkDepth == 0) {
        Violate(CLFH_ENT_DEV_RESET, CLFH_WHY_CONTEXT);
        return 0;
    }
    if (LockDepth > 0) {
        Violate(CLFH_ENT_DEV_RESET, CLFH_WHY_LOCK_HELD);
        return 0;
    }
    if (ResetHost != (RDCUCL_HOST *)NULL) {
        Violate(CLFH_ENT_DEV_RESET, CLFH_WHY_ENTRY);  /* nested: the adapter answers busy */
        return 0;
    }
    if (ResetCount == 0xFFFFFFFFUL) {
        Violate(CLFH_ENT_DEV_RESET, CLFH_WHY_ENTRY);  /* the numbers spent: they never wrap */
        return 0;
    }
    ResetHost = host;
    ResetNo = ++ResetCount;
    return 1;
}

void ClFhDevResetEnd(RDCUCL_HOST *host)
{
    if (ResetHost != host) {
        Violate(CLFH_ENT_DEV_RESET, CLFH_WHY_ENTRY);
        return;
    }
    ResetHost = (RDCUCL_HOST *)NULL;
    ResetNo = 0;
}

/* ---- A host with no thread ---------------------------------------------- */

/* The executor's stack: each entry given to it in turn, for ever. */
static void ExecStack(void *context)
{
    CLFH_EXEC *x = (CLFH_EXEC *)context;

    for (;;) {
        ClFhEnter(x->Host, x->Entry);
        x->Result = x->Body(x->Context, &x->NotBefore);
        if (LockDepth > 0)
            Violate(x->Entry, CLFH_WHY_LOCK_HELD);
        ClFhLeave(x->Host, x->Entry);
        x->State = CLFH_EXEC_IDLE;
        ExecCallEnds(x);
        Cur = (CLFH_EXEC *)NULL;
        ClFwLeave(x->Stack);
    }
}

int ClFhExecInit(CLFH_EXEC *x, ULONG budget_ms)
{
    int i, k, at = -1;

    if (Cur != (CLFH_EXEC *)NULL) {
        Violate(Cur->Entry, CLFH_WHY_ENTRY);    /* a stack runs: none is given back */
        return 0;
    }
    for (i = 0; i < CLFH_EXECS_MAX; i++) {
        if (Execs[i] == x) {
            /* The parked entries, dropped with the stack, are entered no
               more; a host made again since counts none of them. */
            for (k = 0; x->State == CLFH_EXEC_PARKED && k < x->NestKept &&
                        k < CLFH_EXEC_NEST; k++)
                if (x->KeptHost[k]->Generation == x->KeptGen[k]) {
                    if (x->KeptEntry[k] == CLFH_ENT_ATTACH)
                        x->KeptHost[k]->Attaching = FALSE;
                    if (IsResetEntry(x->KeptEntry[k]))
                        x->KeptHost[k]->InReset = FALSE;   /* the reset dropped with the executor */
                    x->KeptHost[k]->WorkDepth--;
                }
            ClFwDestroy(x->Stack);
            Execs[i] = (CLFH_EXEC *)NULL;
        }
        if (Execs[i] == (CLFH_EXEC *)NULL && at < 0)
            at = i;
    }
    memset(x, 0, sizeof(*x));
    if (at < 0)
        return 0;
    x->BudgetMs = budget_ms;
    x->Stack = ClFwCreate(ExecStack, x);
    if (x->Stack == NULL)
        return 0;
    Execs[at] = x;
    return 1;
}

/* Into the stack, and what the host is told when it comes back. */
static ULONG ExecEnter(CLFH_EXEC *x, ULONG *not_before)
{
    x->State = CLFH_EXEC_RUNNING;
    x->Calls++;
    x->CallStart = NowMs;
    x->Stretch = 0;
    x->WakesSeen = x->Host->Wakes;
    Cur = x;
    ClFwEnter(x->Stack);
    if (x->State == CLFH_EXEC_PARKED) {
        *not_before = x->WaitStart + x->WaitMs;
        return RDCUCL_WORK_PARKED;
    }
    *not_before = x->NotBefore;
    return x->Result;
}

/* Called from outside every entry, as a host's hook or event is. */
static int OutsideEntries(void)
{
    return Ctx == CLFH_CTX_NONE && Cur == (CLFH_EXEC *)NULL && LockDepth == 0;
}

ULONG ClFhExecCall(CLFH_EXEC *x, RDCUCL_HOST *host, int entry,
                   CLFH_BODY body, PVOID context, ULONG *not_before)
{
    *not_before = 0;
    if (!OutsideEntries() || x->State != CLFH_EXEC_IDLE || x->Stack == NULL ||
        host == (RDCUCL_HOST *)NULL || entry == CLFH_ENT_DEFERRED ||
        IsResetEntry(entry) || entry < CLFH_ENT_ATTACH ||
        entry >= CLFH_ENT_DEV_RESET) {
        Violate(entry, CLFH_WHY_ENTRY);
        return CLFH_EXEC_REFUSED;
    }
    x->Host = host;
    x->Entry = entry;
    x->Body = body;
    x->Context = context;
    x->NotBefore = NowMs;
    x->NestBase = NestDepth;
    return ExecEnter(x, not_before);
}

ULONG ClFhExecResume(CLFH_EXEC *x, ULONG *not_before)
{
    int i;

    *not_before = 0;
    if (!OutsideEntries() || x->State != CLFH_EXEC_PARKED) {
        Violate(x->Entry, CLFH_WHY_ENTRY);
        return CLFH_EXEC_REFUSED;
    }
    x->NestBase = NestDepth;
    for (i = 0; i < x->NestKept && i < CLFH_EXEC_NEST &&
                NestDepth + i < CLFH_NEST_MAX; i++) {
        SavedCtx[NestDepth + i] = x->KeptCtx[i];
        SavedEntry[NestDepth + i] = x->KeptEntry[i];
        SavedHost[NestDepth + i] = x->KeptHost[i];
        SavedGen[NestDepth + i] = x->KeptGen[i];
    }
    NestDepth += x->NestKept;
    Ctx = x->Ctx;
    ResetHost = x->Reset;
    ResetNo = x->ResetNo;
    return ExecEnter(x, not_before);
}

int ClFhExecReady(const CLFH_EXEC *x)
{
    if (x->State != CLFH_EXEC_PARKED)
        return 0;
    if (NowMs - x->WaitStart >= x->WaitMs || x->Host->Wakes != x->WakesSeen)
        return 1;
    if (x->WaitHost != (RDCUCL_HOST *)NULL && x->WaitHost->Cancelled)
        return 1;
    return x->Event != (RDCUCL_EVENT *)NULL &&
           ((const CLFH_EVENT *)(const void *)x->Event)->Signalled != 0;
}
