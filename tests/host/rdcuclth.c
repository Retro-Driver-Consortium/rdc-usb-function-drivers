/*
 * rdcuclth.c - the self-test of the fake host of the class-driver
 * contract's beside edge (tests/host/rdcuclfh.c; src/include/rdcuclsv.h
 * and rdcuclen.h; design record 0002, section 11; roadmap task 2.1).
 * DRAFT, as the contract is.
 *
 * - The grid: every service but the unlock is called in each context
 *   (none, work, deferred, interrupt), with no lock held and with an
 *   instance's lock held. The verdict expected at each point, accepted or
 *   refused and the reason, comes from this file's own table, written from
 *   rdcuclsv.h apart from the fake's, so that an error in either shows as
 *   a mismatch; the table also names each service, so that a rule filed
 *   under another service's number shows too.
 * - The unlock: accepted when held by the instance with its token;
 *   refused when not held, held by another instance, out of order, or
 *   given another token, the lock left held; a nesting recorded.
 * - What each service's own comment rules out: a handle not initialized,
 *   an event not initialized or of no kind, an alignment that is not a
 *   power of two, a free of what was not given or with another size, a
 *   line of the log that is not ASCII.
 * - What the fake does, so that a suite can rely on it: virtual time, the
 *   waits with their precedence and the hook in deferred context, the
 *   cancel of a detached instance, the events of both kinds, the timer
 *   kept earliest across a wrap, the settings by index with their range
 *   and default, memory and transfer memory with their counts and
 *   placement, the log.
 * - A class table (rdcuclen.h) built and driven through the fake: its
 *   entries in their contexts with no violation, and a fault planted in
 *   its deferred entry (a wait) caught.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdcuclfh.h"

static int Fails;
static int Checks;
static const char *Case = "";

#define CHECK(cond, what) Check_((cond) ? 1 : 0, (what), __LINE__)

static void Check_(int ok, const char *what, int line)
{
    Checks++;
    if (!ok) {
        printf("FAIL %s: %s (line %d)\n", Case, what, line);
        Fails++;
    }
}

static struct RdcuClHost Host;
static struct RdcuClHost Host2;
static RDCUCL_EVENT Ev;
static void *Blk;
static PVOID DmaBlk;
static ULONG DmaDev;
static ULONG Value;
static int HookCalls;
static int HookCtx;
static int HookCancelAt;
static int HookSetAt;

static const RDCUCL_SETTING Settings[3] = {
    { "RdcUsbTestFirst",  10, 1, 100 },
    { "RdcUsbTestSecond", 0,  0, 1 },
    { "RdcUsbTestThird",  500, 100, 60000 }
};

static void Fresh(const char *name)
{
    Case = name;
    ClFhReset();
    ClFhHostInit(&Host, Settings, 3);
    ClFhHostInit(&Host2, Settings, 3);
    memset(&Ev, 0, sizeof(Ev));
    Blk = NULL;
    DmaBlk = NULL;
    DmaDev = 0;
    Value = 0;
    HookCalls = 0;
    HookCtx = -1;
    HookCancelAt = 0;
    HookSetAt = 0;
}

/* Exactly n violations recorded since the last ClFhReset; the last one,
   when n > 0, of service svc and reason why. */
static void Expect(int n, int svc, int why, const char *what)
{
    int s = -1, w = -1;

    CHECK(ClFhViolations() == n, what);
    if (n > 0) {
        CHECK(ClFhViolationAt(n - 1, &s, &w) == 1, what);
        CHECK(s == svc, what);
        CHECK(w == why, what);
    }
}

/* ---- The grid ------------------------------------------------------- */

/* Each caller makes one call of its service with arguments the contract
   allows; what the call needs beforehand is made by Prepare in work
   context with no lock held. */
static void CallMemAlloc(void)   { Blk = RdcuClMemAlloc(16); }
static void CallMemFree(void)    { RdcuClMemFree(Blk); Blk = NULL; }
static void CallDmaAlloc(void)   { DmaBlk = RdcuClDmaAlloc(&Host, 64, 16, &DmaDev); }
static void CallDmaFree(void)    { RdcuClDmaFree(&Host, DmaBlk, 64); DmaBlk = NULL; }
static void CallLock(void)       { (void)RdcuClLock(&Host2); }
static void CallClockMs(void)    { (void)RdcuClClockMs(); }
static void CallStall(void)      { RdcuClStall(5); }
static void CallSleep(void)      { (void)RdcuClSleep(&Host, 1); }
static void CallEventInit(void)  { RdcuClEventInit(&Host, &Ev, RDCUCL_EVENT_NOTIFICATION); }
static void CallEventSet(void)   { RdcuClEventSet(&Host, &Ev); }
static void CallEventReset(void) { RdcuClEventReset(&Host, &Ev); }
static void CallEventWait(void)  { (void)RdcuClEventWait(&Host, &Ev, 1); }
static void CallWakeWork(void)   { RdcuClWakeWork(&Host); }
static void CallTimerAt(void)    { RdcuClTimerAt(&Host, 7); }
static void CallConfigGet(void)  { (void)RdcuClConfigGet(&Host, 0, &Value); }
static void CallLogLine(void)    { (void)RdcuClLogLine("grid"); }

/* The expected verdicts, written from rdcuclsv.h: for work with no lock,
   work with the lock, deferred with no lock, deferred with the lock: 'o'
   accepted, 'c' refused for the context, 'l' refused for the lock held.
   Outside every entry and in interrupt context every service is refused
   for the context (question 136), with or without the lock. */
typedef struct GridRow {
    void        (*Call)(void);
    int         Svc;
    const char *Name;
    const char *Verdicts;
    int         NeedBlk, NeedDma, NeedEvent;
} GRID_ROW;

static const GRID_ROW Grid[] = {
    { CallMemAlloc,   CLFH_SVC_MEM_ALLOC,   "RdcuClMemAlloc",   "olol", 0, 0, 0 },
    { CallMemFree,    CLFH_SVC_MEM_FREE,    "RdcuClMemFree",    "olol", 1, 0, 0 },
    { CallDmaAlloc,   CLFH_SVC_DMA_ALLOC,   "RdcuClDmaAlloc",   "olcc", 0, 0, 0 },
    { CallDmaFree,    CLFH_SVC_DMA_FREE,    "RdcuClDmaFree",    "olcc", 0, 1, 0 },
    { CallLock,       CLFH_SVC_LOCK,        "RdcuClLock",       "olol", 0, 0, 0 },
    { CallClockMs,    CLFH_SVC_CLOCK_MS,    "RdcuClClockMs",    "oooo", 0, 0, 0 },
    { CallStall,      CLFH_SVC_STALL,       "RdcuClStall",      "oooo", 0, 0, 0 },
    { CallSleep,      CLFH_SVC_SLEEP,       "RdcuClSleep",      "olcc", 0, 0, 0 },
    { CallEventInit,  CLFH_SVC_EVENT_INIT,  "RdcuClEventInit",  "olol", 0, 0, 0 },
    { CallEventSet,   CLFH_SVC_EVENT_SET,   "RdcuClEventSet",   "oooo", 0, 0, 1 },
    { CallEventReset, CLFH_SVC_EVENT_RESET, "RdcuClEventReset", "oooo", 0, 0, 1 },
    { CallEventWait,  CLFH_SVC_EVENT_WAIT,  "RdcuClEventWait",  "olcc", 0, 0, 1 },
    { CallWakeWork,   CLFH_SVC_WAKE_WORK,   "RdcuClWakeWork",   "oooo", 0, 0, 0 },
    { CallTimerAt,    CLFH_SVC_TIMER_AT,    "RdcuClTimerAt",    "oooo", 0, 0, 0 },
    { CallConfigGet,  CLFH_SVC_CONFIG_GET,  "RdcuClConfigGet",  "olcc", 0, 0, 0 },
    { CallLogLine,    CLFH_SVC_LOG_LINE,    "RdcuClLogLine",    "oooo", 0, 0, 0 }
};

#define GRID_ROWS ((int)(sizeof(Grid) / sizeof(Grid[0])))

static void TestGrid(void)
{
    static const int ctxs[4] = { CLFH_CTX_NONE, CLFH_CTX_WORK, CLFH_CTX_DEFERRED, CLFH_CTX_INTERRUPT };
    int r, ci, locked, seen[CLFH_SVC_COUNT];
    char v;

    memset(seen, 0, sizeof(seen));
    for (r = 0; r < GRID_ROWS; r++) {
        Case = Grid[r].Name;
        CHECK(strcmp(ClFhServiceName(Grid[r].Svc), Grid[r].Name) == 0, "the service's number names it");
        CHECK(Grid[r].Svc >= 0 && Grid[r].Svc < CLFH_SVC_COUNT && !seen[Grid[r].Svc], "one row per service");
        if (Grid[r].Svc >= 0 && Grid[r].Svc < CLFH_SVC_COUNT)
            seen[Grid[r].Svc] = 1;
        for (ci = 0; ci < 4; ci++) {
            for (locked = 0; locked < 2; locked++) {
                Fresh(Grid[r].Name);
                ClFhSetContext(CLFH_CTX_WORK);
                if (Grid[r].NeedBlk)
                    Blk = RdcuClMemAlloc(16);
                if (Grid[r].NeedDma)
                    DmaBlk = RdcuClDmaAlloc(&Host, 64, 16, &DmaDev);
                if (Grid[r].NeedEvent) {
                    RdcuClEventInit(&Host, &Ev, RDCUCL_EVENT_NOTIFICATION);
                    RdcuClEventSet(&Host, &Ev);     /* a wait returns at once */
                }
                if (locked)
                    (void)RdcuClLock(&Host);
                Expect(0, 0, 0, "the preparation is clean");
                ClFhSetContext(ctxs[ci]);
                Grid[r].Call();
                if (ctxs[ci] == CLFH_CTX_WORK)
                    v = Grid[r].Verdicts[locked];
                else if (ctxs[ci] == CLFH_CTX_DEFERRED)
                    v = Grid[r].Verdicts[2 + locked];
                else
                    v = 'c';
                if (v == 'o')
                    Expect(0, 0, 0, "accepted");
                else if (v == 'c')
                    Expect(1, Grid[r].Svc, CLFH_WHY_CONTEXT, "refused for the context");
                else
                    Expect(1, Grid[r].Svc, CLFH_WHY_LOCK_HELD, "refused for the lock held");
                Blk = NULL;     /* a block still held is given back by the next ClFhReset */
            }
        }
    }
    for (r = 0; r < CLFH_SVC_COUNT; r++) {
        if (r != CLFH_SVC_UNLOCK) {
            Case = ClFhServiceName(r);
            CHECK(seen[r], "every service but the unlock is in the grid");
        }
    }
}

/* ---- The unlock and the owners ----------------------------------------- */

static void TestLocks(void)
{
    RDCUCL_TOKEN t1, t2;

    Fresh("unlock held");
    ClFhSetContext(CLFH_CTX_WORK);
    t1 = RdcuClLock(&Host);
    CHECK(ClFhLocksHeld() == 1 && ClFhLockOwner() == &Host, "held by the instance");
    RdcuClUnlock(&Host, t1);
    Expect(0, 0, 0, "taken and let go in work");
    CHECK(ClFhLocksHeld() == 0 && ClFhLockOwner() == NULL, "let go");

    Fresh("unlock in deferred");
    ClFhSetContext(CLFH_CTX_DEFERRED);
    t1 = RdcuClLock(&Host);
    RdcuClUnlock(&Host, t1);
    Expect(0, 0, 0, "taken and let go in deferred");

    Fresh("unlock not held");
    ClFhSetContext(CLFH_CTX_WORK);
    RdcuClUnlock(&Host, (RDCUCL_TOKEN)&Host);
    Expect(1, CLFH_SVC_UNLOCK, CLFH_WHY_NOT_HELD, "an unlock of no lock");

    Fresh("unlock by another instance");
    ClFhSetContext(CLFH_CTX_WORK);
    t1 = RdcuClLock(&Host);
    RdcuClUnlock(&Host2, t1);
    Expect(1, CLFH_SVC_UNLOCK, CLFH_WHY_NOT_HELD, "another instance's unlock refused");
    CHECK(ClFhLocksHeld() == 1 && ClFhLockOwner() == &Host, "the lock left held");
    RdcuClUnlock(&Host, t1);
    CHECK(ClFhLocksHeld() == 0, "its own unlock then lets it go");
    Expect(1, CLFH_SVC_UNLOCK, CLFH_WHY_NOT_HELD, "and adds no violation");

    Fresh("unlock with another token");
    ClFhSetContext(CLFH_CTX_WORK);
    t1 = RdcuClLock(&Host);
    RdcuClUnlock(&Host, (RDCUCL_TOKEN)((char *)t1 + 1));
    Expect(1, CLFH_SVC_UNLOCK, CLFH_WHY_TOKEN, "another token refused");
    CHECK(ClFhLocksHeld() == 1, "the lock left held");
    RdcuClUnlock(&Host, t1);
    CHECK(ClFhLocksHeld() == 0, "the right token lets it go");

    Fresh("unlock in interrupt context");
    ClFhSetContext(CLFH_CTX_WORK);
    t1 = RdcuClLock(&Host);
    ClFhSetContext(CLFH_CTX_INTERRUPT);
    RdcuClUnlock(&Host, t1);
    Expect(1, CLFH_SVC_UNLOCK, CLFH_WHY_CONTEXT, "refused for the context");
    CHECK(ClFhLocksHeld() == 0, "and carried out");

    Fresh("unlock outside every entry");
    ClFhSetContext(CLFH_CTX_WORK);
    t1 = RdcuClLock(&Host);
    ClFhSetContext(CLFH_CTX_NONE);
    RdcuClUnlock(&Host, t1);
    Expect(1, CLFH_SVC_UNLOCK, CLFH_WHY_CONTEXT, "refused for the context");

    Fresh("the same lock twice");
    ClFhSetContext(CLFH_CTX_WORK);
    t1 = RdcuClLock(&Host);
    t2 = RdcuClLock(&Host);
    Expect(1, CLFH_SVC_LOCK, CLFH_WHY_LOCK_HELD, "not reentrant (question 141)");
    CHECK(ClFhLocksHeld() == 2, "carried out");
    CHECK(t1 != t2, "each taking its own token");
    RdcuClUnlock(&Host, t1);
    Expect(2, CLFH_SVC_UNLOCK, CLFH_WHY_TOKEN, "the outer token given to the inner hold refused");
    RdcuClUnlock(&Host, t2);
    RdcuClUnlock(&Host, t1);
    CHECK(ClFhLocksHeld() == 0, "let go in order");
    Expect(2, CLFH_SVC_UNLOCK, CLFH_WHY_TOKEN, "in order, no more");

    Fresh("two instances' locks");
    ClFhSetContext(CLFH_CTX_DEFERRED);
    t1 = RdcuClLock(&Host);
    t2 = RdcuClLock(&Host2);
    Expect(1, CLFH_SVC_LOCK, CLFH_WHY_LOCK_HELD, "no two instances' locks at once (question 141)");
    CHECK(ClFhLockOwner() == &Host2, "the innermost owner");
    RdcuClUnlock(&Host, t1);
    Expect(2, CLFH_SVC_UNLOCK, CLFH_WHY_NOT_HELD, "out of order refused");
    RdcuClUnlock(&Host2, t2);
    CHECK(ClFhLockOwner() == &Host, "the outer owner again");
    RdcuClUnlock(&Host, t1);
    CHECK(ClFhLocksHeld() == 0, "both let go");

    Fresh("memory under the lock");
    ClFhSetContext(CLFH_CTX_WORK);
    t1 = RdcuClLock(&Host);
    Blk = RdcuClMemAlloc(4);
    Expect(1, CLFH_SVC_MEM_ALLOC, CLFH_WHY_LOCK_HELD, "memory is not in the lock's list");
    ClFhSetContext(CLFH_CTX_INTERRUPT);
    RdcuClMemFree(Blk);
    Expect(2, CLFH_SVC_MEM_FREE, CLFH_WHY_CONTEXT, "the context is checked before the lock");
    CHECK(ClFhMemLive == 0, "both carried out");
    ClFhSetContext(CLFH_CTX_WORK);
    RdcuClUnlock(&Host, t1);
    Blk = NULL;
}

/* ---- What each service's own comment rules out --------------------------- */

static void TestArguments(void)
{
    struct RdcuClHost raw;
    PVOID p;
    ULONG d;

    Fresh("a handle not initialized");
    memset(&raw, 0, sizeof(raw));
    ClFhSetContext(CLFH_CTX_WORK);
    RdcuClWakeWork(&raw);
    Expect(1, CLFH_SVC_WAKE_WORK, CLFH_WHY_ARG, "refused");
    RdcuClTimerAt((RDCUCL_HOST *)NULL, 0);
    Expect(2, CLFH_SVC_TIMER_AT, CLFH_WHY_ARG, "a NULL handle refused, and not touched");
    (void)RdcuClSleep((RDCUCL_HOST *)NULL, 1);
    Expect(3, CLFH_SVC_SLEEP, CLFH_WHY_ARG, "the same for a wait");

    Fresh("an event not initialized");
    ClFhSetContext(CLFH_CTX_WORK);
    RdcuClEventSet(&Host, &Ev);
    Expect(1, CLFH_SVC_EVENT_SET, CLFH_WHY_ARG, "set");
    RdcuClEventReset(&Host, &Ev);
    Expect(2, CLFH_SVC_EVENT_RESET, CLFH_WHY_ARG, "reset");
    (void)RdcuClEventWait(&Host, &Ev, 0);
    Expect(3, CLFH_SVC_EVENT_WAIT, CLFH_WHY_ARG, "wait");

    Fresh("an event of no kind");
    ClFhSetContext(CLFH_CTX_WORK);
    RdcuClEventInit(&Host, &Ev, 3);
    Expect(1, CLFH_SVC_EVENT_INIT, CLFH_WHY_ARG, "refused");

    Fresh("transfer memory's arguments");
    ClFhSetContext(CLFH_CTX_WORK);
    p = RdcuClDmaAlloc(&Host, 64, 3, &d);
    CHECK(p == NULL && d == 0, "an alignment not a power of two gives nothing");
    Expect(1, CLFH_SVC_DMA_ALLOC, CLFH_WHY_ARG, "and is recorded");
    p = RdcuClDmaAlloc(&Host, 0, 16, &d);
    CHECK(p == NULL, "nothing of size 0");
    Expect(2, CLFH_SVC_DMA_ALLOC, CLFH_WHY_ARG, "and is recorded");
    p = RdcuClDmaAlloc(&Host, 64, 16, &d);
    RdcuClDmaFree(&Host, p, 32);
    Expect(3, CLFH_SVC_DMA_FREE, CLFH_WHY_ARG, "a free with another size");
    CHECK(ClFhDmaLive == 0, "still given back");
    p = RdcuClDmaAlloc(&Host, 64, 16, &d);
    RdcuClDmaFree(&Host2, p, 64);
    Expect(4, CLFH_SVC_DMA_FREE, CLFH_WHY_ARG, "a free by another instance");
    RdcuClDmaFree(&Host, &raw, 64);
    Expect(5, CLFH_SVC_DMA_FREE, CLFH_WHY_ARG, "a free of what was not given");

    Fresh("the log's arguments");
    ClFhSetContext(CLFH_CTX_DEFERRED);
    CHECK(RdcuClLogLine((const char *)NULL) == FALSE, "no line");
    Expect(1, CLFH_SVC_LOG_LINE, CLFH_WHY_ARG, "recorded");
    (void)RdcuClLogLine("caf\xe9");
    Expect(2, CLFH_SVC_LOG_LINE, CLFH_WHY_ARG, "a byte above 0x7F recorded");

    Fresh("a setting's arguments");
    ClFhSetContext(CLFH_CTX_WORK);
    Value = 77;
    CHECK(RdcuClConfigGet(&Host, 3, &Value) == RDCUCL_E_PARAM, "no such index");
    CHECK(Value == 77, "the value untouched");
    Expect(0, 0, 0, "an answer of the contract, not a violation");
}

/* ---- What the fake does ------------------------------------------------ */

static void Hook(RDCUCL_HOST *host, PVOID context)
{
    (void)context;
    HookCalls++;
    HookCtx = ClFhContext();
    if (HookCancelAt != 0 && HookCalls == HookCancelAt)
        host->Cancelled = TRUE;
    if (HookSetAt != 0 && HookCalls == HookSetAt)
        RdcuClEventSet(host, &Ev);
}

static void TestTime(void)
{
    Fresh("the clock and the stall");
    ClFhSetContext(CLFH_CTX_DEFERRED);
    ClFhSetClock(100);
    CHECK(RdcuClClockMs() == 100, "set");
    RdcuClStall(1500);
    CHECK(RdcuClClockMs() == 101 && ClFhNowUs == 500, "1,500 us");
    RdcuClStall(600);
    CHECK(RdcuClClockMs() == 102 && ClFhNowUs == 100, "600 us more");
    Expect(0, 0, 0, "clean");

    Fresh("a sleep");
    Host.WaitHook = Hook;
    ClFhSetContext(CLFH_CTX_WORK);
    CHECK(RdcuClSleep(&Host, 10) == RDCUCL_WAIT_ELAPSED, "elapsed");
    CHECK(RdcuClClockMs() == 10, "ten virtual ms");
    CHECK(HookCalls == 10 && HookCtx == CLFH_CTX_DEFERRED, "the hook each ms, in deferred context");
    CHECK(ClFhContext() == CLFH_CTX_WORK, "work context again after");
    CHECK(Host.Sleeps == 1, "counted");
    Expect(0, 0, 0, "clean");

    Fresh("a sleep of a detached instance");
    ClFhSetContext(CLFH_CTX_WORK);
    Host.Cancelled = TRUE;
    CHECK(RdcuClSleep(&Host, 10) == RDCUCL_WAIT_CANCELLED, "cancelled");
    CHECK(RdcuClClockMs() == 0, "at once");

    Fresh("a sleep cancelled in its course");
    Host.WaitHook = Hook;
    HookCancelAt = 3;
    ClFhSetContext(CLFH_CTX_WORK);
    CHECK(RdcuClSleep(&Host, 10) == RDCUCL_WAIT_CANCELLED, "cancelled");
    CHECK(RdcuClClockMs() == 3, "after the third ms");
}

static void TestEvents(void)
{
    Fresh("a synchronization event");
    ClFhSetContext(CLFH_CTX_WORK);
    RdcuClEventInit(&Host, &Ev, RDCUCL_EVENT_SYNCHRONIZATION);
    CHECK(RdcuClEventWait(&Host, &Ev, 2) == RDCUCL_WAIT_TIMED_OUT, "not signalled at init");
    CHECK(RdcuClClockMs() == 2, "the whole time");
    RdcuClEventSet(&Host, &Ev);
    CHECK(RdcuClEventWait(&Host, &Ev, 5) == RDCUCL_WAIT_SIGNALLED, "signalled");
    CHECK(RdcuClClockMs() == 2, "at once");
    CHECK(RdcuClEventWait(&Host, &Ev, 5) == RDCUCL_WAIT_TIMED_OUT, "the signal consumed");
    CHECK(RdcuClClockMs() == 7, "five ms");
    Expect(0, 0, 0, "clean");

    Fresh("a notification event");
    ClFhSetContext(CLFH_CTX_WORK);
    RdcuClEventInit(&Host, &Ev, RDCUCL_EVENT_NOTIFICATION);
    RdcuClEventSet(&Host, &Ev);
    CHECK(RdcuClEventWait(&Host, &Ev, 5) == RDCUCL_WAIT_SIGNALLED, "signalled");
    CHECK(RdcuClEventWait(&Host, &Ev, 5) == RDCUCL_WAIT_SIGNALLED, "still set");
    RdcuClEventReset(&Host, &Ev);
    CHECK(RdcuClEventWait(&Host, &Ev, 2) == RDCUCL_WAIT_TIMED_OUT, "reset");
    Expect(0, 0, 0, "clean");

    Fresh("an event set from the deferred entry inside the wait");
    Host.WaitHook = Hook;
    HookSetAt = 4;
    ClFhSetContext(CLFH_CTX_WORK);
    RdcuClEventInit(&Host, &Ev, RDCUCL_EVENT_SYNCHRONIZATION);
    CHECK(RdcuClEventWait(&Host, &Ev, 10) == RDCUCL_WAIT_SIGNALLED, "signalled");
    CHECK(RdcuClClockMs() == 4, "at the fourth ms");
    Expect(0, 0, 0, "the set in deferred context is clean");

    Fresh("cancelled before signalled");
    ClFhSetContext(CLFH_CTX_WORK);
    RdcuClEventInit(&Host, &Ev, RDCUCL_EVENT_SYNCHRONIZATION);
    RdcuClEventSet(&Host, &Ev);
    Host.Cancelled = TRUE;
    CHECK(RdcuClEventWait(&Host, &Ev, 10) == RDCUCL_WAIT_CANCELLED, "cancelled");
    Host.Cancelled = FALSE;
    CHECK(RdcuClEventWait(&Host, &Ev, 0) == RDCUCL_WAIT_SIGNALLED, "the event left as it was");

    Fresh("signalled before timed out");
    ClFhSetContext(CLFH_CTX_WORK);
    RdcuClEventInit(&Host, &Ev, RDCUCL_EVENT_SYNCHRONIZATION);
    RdcuClEventSet(&Host, &Ev);
    CHECK(RdcuClEventWait(&Host, &Ev, 0) == RDCUCL_WAIT_SIGNALLED, "a wait of 0 ms takes a set event");

    Fresh("cancelled in the course of an event wait");
    Host.WaitHook = Hook;
    HookCancelAt = 2;
    ClFhSetContext(CLFH_CTX_WORK);
    RdcuClEventInit(&Host, &Ev, RDCUCL_EVENT_NOTIFICATION);
    CHECK(RdcuClEventWait(&Host, &Ev, 10) == RDCUCL_WAIT_CANCELLED, "cancelled");
    CHECK(RdcuClClockMs() == 2, "after the second ms");
    CHECK(Host.Waits == 1, "counted");
}

static void TestEntriesAsked(void)
{
    Fresh("wakes");
    ClFhSetContext(CLFH_CTX_DEFERRED);
    RdcuClWakeWork(&Host);
    RdcuClWakeWork(&Host);
    CHECK(Host.Wakes == 2 && Host2.Wakes == 0, "counted per instance");

    Fresh("the timer kept earliest");
    ClFhSetContext(CLFH_CTX_DEFERRED);
    CHECK(!Host.TimerPending, "none at start");
    RdcuClTimerAt(&Host, 50);
    CHECK(Host.TimerPending && Host.TimerDue == 50, "50");
    RdcuClTimerAt(&Host, 80);
    CHECK(Host.TimerDue == 50, "a later ask never delays it");
    RdcuClTimerAt(&Host, 20);
    CHECK(Host.TimerDue == 20, "an earlier ask brings it forward");
    CHECK(Host.TimerAsks == 3, "counted");

    Fresh("the timer across the wrap");
    ClFhSetContext(CLFH_CTX_WORK);
    ClFhSetClock(0xFFFFFFF0UL);
    RdcuClTimerAt(&Host, 0x20);
    CHECK(Host.TimerDue == 0x10UL, "due past the wrap");
    RdcuClTimerAt(&Host, 0x5);
    CHECK(Host.TimerDue == 0xFFFFFFF5UL, "an earlier one before the wrap wins");
    RdcuClTimerAt(&Host, 0x30);
    CHECK(Host.TimerDue == 0xFFFFFFF5UL, "a later one does not");
    Expect(0, 0, 0, "clean");

    Fresh("the timer's horizon");
    ClFhSetContext(CLFH_CTX_DEFERRED);
    RdcuClTimerAt(&Host, 0);
    CHECK(Host.TimerDue == 0, "due now");
    RdcuClTimerAt(&Host, RDCUCL_TIMER_MAX);
    CHECK(Host.TimerDue == 0, "the longest delay allowed does not displace it");
    Expect(0, 0, 0, "the longest delay is allowed");
    RdcuClTimerAt(&Host, 0x80000000UL);
    Expect(1, CLFH_SVC_TIMER_AT, CLFH_WHY_ARG, "a delay past the horizon recorded");
    CHECK(Host.TimerDue == 0 && Host.TimerPending, "and not taken");
    RdcuClTimerAt(&Host, 0xFFFFFFFFUL);
    Expect(2, CLFH_SVC_TIMER_AT, CLFH_WHY_ARG, "the greatest value recorded");
    CHECK(Host.TimerDue == 0, "and not taken");

    Fresh("the horizon from nothing pending");
    ClFhSetContext(CLFH_CTX_WORK);
    ClFhSetClock(0x80000010UL);
    RdcuClTimerAt(&Host, 0x80000000UL);
    CHECK(!Host.TimerPending, "nothing pending after a refused ask");
    RdcuClTimerAt(&Host, RDCUCL_TIMER_MAX);
    CHECK(Host.TimerPending && Host.TimerDue == 0x0000000FUL, "the longest delay across the wrap");
    RdcuClTimerAt(&Host, 1);
    CHECK(Host.TimerDue == 0x80000011UL, "a short one still comes first");

    Fresh("a pending deadline already due");
    ClFhSetContext(CLFH_CTX_WORK);
    RdcuClTimerAt(&Host, 10);
    ClFhSetClock(15);
    RdcuClTimerAt(&Host, 0);
    CHECK(Host.TimerDue == 10, "the overdue deadline kept");
    ClFhSetClock(0x7FFFFFF0UL);
    RdcuClTimerAt(&Host, 0x20);
    CHECK(Host.TimerDue == 10, "kept when long overdue, the new deadline past 2^31 from it");
    Expect(0, 0, 0, "clean");
}

static void TestSettings(void)
{
    Fresh("settings by index");
    ClFhSetContext(CLFH_CTX_WORK);
    CHECK(RdcuClConfigGet(&Host, 0, &Value) == RDCUCL_OK && Value == 10, "absent: the default");
    ClFhConfigStore(&Host, 0, 42);
    CHECK(RdcuClConfigGet(&Host, 0, &Value) == RDCUCL_OK && Value == 42, "stored within the range");
    ClFhConfigStore(&Host, 0, 101);
    CHECK(RdcuClConfigGet(&Host, 0, &Value) == RDCUCL_OK && Value == 10, "above Max: the default");
    ClFhConfigStore(&Host, 0, 0);
    CHECK(RdcuClConfigGet(&Host, 0, &Value) == RDCUCL_OK && Value == 10, "below Min: the default");
    ClFhConfigStore(&Host, 0, 100);
    CHECK(RdcuClConfigGet(&Host, 0, &Value) == RDCUCL_OK && Value == 100, "Max itself");
    ClFhConfigStore(&Host, 1, 1);
    CHECK(RdcuClConfigGet(&Host, 1, &Value) == RDCUCL_OK && Value == 1, "another index");
    CHECK(RdcuClConfigGet(&Host2, 1, &Value) == RDCUCL_OK && Value == 0, "another instance's store");
    CHECK(RdcuClConfigGet(&Host, 2, &Value) == RDCUCL_OK && Value == 500, "the third's default");
    Expect(0, 0, 0, "clean");
}

static void TestMemory(void)
{
    unsigned char *p, *q;
    PVOID a, b;
    ULONG da, db;
    int i, zero;

    Fresh("memory");
    ClFhSetContext(CLFH_CTX_DEFERRED);
    p = (unsigned char *)RdcuClMemAlloc(32);
    CHECK(p != NULL && ClFhMemLive == 1, "given and counted");
    for (i = 0, zero = 1; p != NULL && i < 32; i++)
        if (p[i] != 0)
            zero = 0;
    CHECK(zero, "zeroed");
    ClFhMemFailAt = 2;
    q = (unsigned char *)RdcuClMemAlloc(8);
    CHECK(q != NULL, "the first after the setting given");
    CHECK(RdcuClMemAlloc(8) == NULL, "the second fails");
    CHECK(ClFhMemLive == 2, "counted");
    RdcuClMemFree(q);
    RdcuClMemFree(p);
    RdcuClMemFree(NULL);
    CHECK(ClFhMemLive == 0, "given back");
    Expect(0, 0, 0, "clean");

    Fresh("frees the contract rules out");
    ClFhSetContext(CLFH_CTX_WORK);
    p = (unsigned char *)RdcuClMemAlloc(16);
    RdcuClMemFree(p);
    RdcuClMemFree(p);
    Expect(1, CLFH_SVC_MEM_FREE, CLFH_WHY_ARG, "a block given back twice recorded, not freed again");
    RdcuClMemFree(&Host);
    Expect(2, CLFH_SVC_MEM_FREE, CLFH_WHY_ARG, "a block never given recorded, not freed");
    CHECK(ClFhMemLive == 0, "the count unchanged by them");

    Fresh("blocks held at a reset");
    ClFhSetContext(CLFH_CTX_WORK);
    (void)RdcuClMemAlloc(16);
    (void)RdcuClMemAlloc(16);
    CHECK(ClFhMemLive == 2, "two held");
    ClFhReset();
    CHECK(ClFhMemLive == 0, "given back by the reset");
    ClFhSetContext(CLFH_CTX_WORK);
    p = (unsigned char *)RdcuClMemAlloc(16);
    CHECK(p != NULL && ClFhMemLive == 1, "the table has room again");
    RdcuClMemFree(p);

    Fresh("transfer memory");
    ClFhSetContext(CLFH_CTX_WORK);
    a = RdcuClDmaAlloc(&Host, 100, 64, &da);
    CHECK(a != NULL && ((size_t)a & 63) == 0, "the CPU address aligned");
    CHECK(da >= 0x00100000UL && (da & 63) == 0, "the device address aligned");
    b = RdcuClDmaAlloc(&Host, 16, 4096, &db);
    CHECK(b != NULL && (db & 4095) == 0 && db >= da + 100, "the next one placed after it");
    CHECK(ClFhDmaLive == 2, "counted");
    RdcuClDmaFree(&Host, a, 100);
    RdcuClDmaFree(&Host, b, 16);
    CHECK(ClFhDmaLive == 0, "given back");
    ClFhDmaFailAt = 1;
    CHECK(RdcuClDmaAlloc(&Host, 16, 16, &da) == NULL && da == 0, "a failure set by the test");
    ClFhDmaNext = 0xFFFFF000UL;
    CHECK(RdcuClDmaAlloc(&Host, 0x2000, 16, &da) == NULL, "nothing at or above 4 GB");
    Expect(0, 0, 0, "clean");
}

static void TestLog(void)
{
    Fresh("the log");
    ClFhSetContext(CLFH_CTX_WORK);
    CHECK(RdcuClLogLine("first") == TRUE, "kept");
    CHECK(RdcuClLogLine("second") == TRUE && ClFhLogLines == 2, "counted");
    CHECK(strcmp(ClFhLogLast, "second") == 0, "the last line");
    ClFhLogDrop = TRUE;
    CHECK(RdcuClLogLine("third") == FALSE && ClFhLogDropped == 1, "dropped");
    CHECK(strcmp(ClFhLogLast, "second") == 0, "not kept");
    Expect(0, 0, 0, "clean");
}

static void TestNames(void)
{
    Fresh("names");
    CHECK(strcmp(ClFhServiceName(-1), "?") == 0, "no service below 0");
    CHECK(strcmp(ClFhServiceName(CLFH_SVC_COUNT), "?") == 0, "no service past the count");
    CHECK(strcmp(ClFhServiceName(CLFH_SVC_UNLOCK), "RdcuClUnlock") == 0, "the unlock");
    CHECK(strcmp(ClFhWhyName(CLFH_WHY_CONTEXT), "context") == 0, "a reason");
    CHECK(strcmp(ClFhWhyName(99), "?") == 0, "no reason past the last");
}

/* ---- A class table driven through the fake ------------------------------ */

struct RdcuClInst {
    RDCUCL_HOST    *Host;
    RDCUCL_EVENT    Done;
    ULONG           Setting;
    ULONG           Deferreds;
    BOOLEAN         PlantWait;      /* the planted fault: a wait in the deferred entry */
    BOOLEAN         AskReset;       /* the work entry asks a device reset */
    BOOLEAN         PlantNested;    /* the planted fault: a reset asked from a restore */
    ULONG           Steps;          /* the reset entries run, in order: 1 begin, 2 restore, 3 end */
    ULONG           Order;
    RDCUCL_STATUS   ResetResult;    /* what ResetEnd was told */
    RDCUCL_STATUS   AskedResult;    /* what the work entry's reset returned */
};

/* The instances bound on the one device, for the fake reset. */
static struct RdcuClInst *Bound[2];
static ULONG BeginSeq;

static RDCUCL_STATUS FakeDevReset(struct RdcuClInst *caller);

static RDCUCL_STATUS SampleAttach(RDCUCL_HOST *host, RDCUCL_DEV *dev,
                                  ULONG interface_number, RDCUCL_INST **inst)
{
    struct RdcuClInst *i;
    RDCUCL_TOKEN t;

    (void)dev;
    (void)interface_number;
    i = (struct RdcuClInst *)RdcuClMemAlloc(sizeof(*i));
    if (i == NULL)
        return RDCUCL_E_NOMEM;
    i->Host = host;
    RdcuClEventInit(host, &i->Done, RDCUCL_EVENT_SYNCHRONIZATION);
    if (RdcuClConfigGet(host, 2, &i->Setting) != RDCUCL_OK) {
        RdcuClMemFree(i);
        return RDCUCL_E_FAILED;
    }
    t = RdcuClLock(host);
    RdcuClTimerAt(host, 5);
    (void)RdcuClLogLine("attached");
    RdcuClUnlock(host, t);
    *inst = i;
    return RDCUCL_OK;
}

static void SampleDetach(RDCUCL_INST *inst)
{
    RdcuClMemFree(inst);
}

static ULONG SampleWork(RDCUCL_INST *inst, ULONG *not_before)
{
    if (inst->AskReset) {
        inst->AskReset = FALSE;
        inst->AskedResult = FakeDevReset(inst);
        *not_before = RdcuClClockMs();
        return RDCUCL_WORK_PASS_DONE;
    }
    if (RdcuClEventWait(inst->Host, &inst->Done, 20) != RDCUCL_WAIT_SIGNALLED)
        return RDCUCL_WORK_IDLE;
    *not_before = RdcuClClockMs() + 10;
    return RDCUCL_WORK_PASS_DONE;
}

static void SampleDeferred(RDCUCL_INST *inst)
{
    RDCUCL_TOKEN t = RdcuClLock(inst->Host);

    inst->Deferreds++;
    RdcuClEventSet(inst->Host, &inst->Done);
    RdcuClWakeWork(inst->Host);
    RdcuClUnlock(inst->Host, t);
    if (inst->PlantWait)
        (void)RdcuClSleep(inst->Host, 1);
}

static const RDCUCL_MATCH SampleMatch[1] = {
    { RDCUCL_MATCH_CLASS | RDCUCL_MATCH_SUBCLASS | RDCUCL_MATCH_PROTOCOL, 0x08, 0x06, 0x50, 0, 0, 0 }
};

/* The reset entries: each takes the lock for the state it shares (the
   work entry may be suspended in the reset), the begin waits a little for
   its quiescence, as a work entry may. */
static void SampleResetBegin(RDCUCL_INST *inst)
{
    RDCUCL_TOKEN t = RdcuClLock(inst->Host);

    inst->Steps = inst->Steps * 10 + 1;
    inst->Order = ++BeginSeq;
    RdcuClUnlock(inst->Host, t);
    (void)RdcuClSleep(inst->Host, 2);
}

static RDCUCL_STATUS SampleResetRestore(RDCUCL_INST *inst)
{
    RDCUCL_TOKEN t = RdcuClLock(inst->Host);

    inst->Steps = inst->Steps * 10 + 2;
    RdcuClUnlock(inst->Host, t);
    if (inst->PlantNested)
        return FakeDevReset(inst);
    return RDCUCL_OK;
}

static void SampleResetEnd(RDCUCL_INST *inst, RDCUCL_STATUS result)
{
    RDCUCL_TOKEN t = RdcuClLock(inst->Host);

    inst->Steps = inst->Steps * 10 + 3;
    inst->ResetResult = result;
    RdcuClUnlock(inst->Host, t);
}

static const RDCUCL_CLASS SampleClass = {
    RDCUCL_CONTRACT_VERSION, "sample", SampleMatch, 1, Settings, 3,
    SampleAttach, SampleDetach, SampleWork, SampleDeferred,
    SampleResetBegin, SampleResetRestore, SampleResetEnd, NULL, NULL
};

/* An entry run as a host runs it: bracketed by the fake. */
#define RUN(host, ent, call)  do { ClFhEnter((host), (ent)); call; ClFhLeave((host), (ent)); } while (Never)
static int Never;

/* RdcuClDevReset as an adapter runs it (record 0008, section 3.8), with
   no device behind it: every bound instance's begin (the caller's last),
   every restore in the order bound, the first failure stopping them, every
   end with the result. A reset asked while one runs answers busy. */
static RDCUCL_STATUS FakeDevReset(struct RdcuClInst *caller)
{
    RDCUCL_STATUS r = RDCUCL_OK, s;
    int i;

    if (!ClFhDevResetBegin(caller->Host))
        return RDCUCL_E_BUSY;
    for (i = 0; i < 2; i++)
        if (Bound[i] != NULL && Bound[i] != caller)
            RUN(Bound[i]->Host, CLFH_ENT_RESET_BEGIN, SampleClass.ResetBegin(Bound[i]));
    RUN(caller->Host, CLFH_ENT_RESET_BEGIN, SampleClass.ResetBegin(caller));
    for (i = 0; i < 2 && r == RDCUCL_OK; i++) {
        if (Bound[i] != NULL) {
            s = RDCUCL_OK;
            RUN(Bound[i]->Host, CLFH_ENT_RESET_RESTORE, s = SampleClass.ResetRestore(Bound[i]));
            r = s;
        }
    }
    for (i = 0; i < 2; i++)
        if (Bound[i] != NULL)
            RUN(Bound[i]->Host, CLFH_ENT_RESET_END, SampleClass.ResetEnd(Bound[i], r));
    ClFhDevResetEnd(caller->Host);
    return r;
}

static void DeferredHook(RDCUCL_HOST *host, PVOID context)
{
    if (RdcuClClockMs() == 3)
        RUN(host, CLFH_ENT_DEFERRED, SampleClass.Deferred((RDCUCL_INST *)context));
}

static void TestClassTable(void)
{
    RDCUCL_INST *inst = NULL, *peer = NULL;
    ULONG nb = 0, w = 0;
    RDCUCL_STATUS s = RDCUCL_E_FAILED;
    const RDCUCL_CLASS *c = &SampleClass;

    Fresh("a class table");
    CHECK(c->Version == RDCUCL_CONTRACT_VERSION, "built for this version");
    CHECK(c->MatchCount == 1 && c->Match[0].Class == 0x08, "its match");
    CHECK(strcmp(c->Settings[2].Name, "RdcUsbTestThird") == 0, "its settings");
    ClFhConfigStore(&Host, 2, 750);
    RUN(&Host, CLFH_ENT_ATTACH, s = c->Attach(&Host, (RDCUCL_DEV *)NULL, 0, &inst));
    CHECK(s == RDCUCL_OK && inst != NULL, "attached");
    CHECK(inst != NULL && inst->Setting == 750, "its setting read by index");
    CHECK(Host.TimerPending && Host.TimerDue == 5, "its timer asked under its lock");
    CHECK(ClFhContext() == CLFH_CTX_NONE, "outside every entry again");
    Expect(0, 0, 0, "the attach is clean");

    Host.WaitHook = DeferredHook;
    Host.WaitHookContext = inst;
    RUN(&Host, CLFH_ENT_WORK, w = c->Work(inst, &nb));
    CHECK(w == RDCUCL_WORK_PASS_DONE, "the work entry's wait ended by the deferred entry");
    CHECK(nb == 13, "not before 10 ms after the third");
    CHECK(inst->Deferreds == 1 && Host.Wakes == 1, "the deferred entry ran inside the wait");
    Expect(0, 0, 0, "the work entry is clean");
    RUN(&Host, CLFH_ENT_DETACH, c->Detach(inst));
    CHECK(ClFhMemLive == 0, "the detach gives back what the attach took");
    Expect(0, 0, 0, "the detach is clean");

    Fresh("a fault planted in a deferred entry");
    RUN(&Host, CLFH_ENT_ATTACH, s = c->Attach(&Host, (RDCUCL_DEV *)NULL, 0, &inst));
    CHECK(s == RDCUCL_OK, "attached");
    inst->PlantWait = TRUE;
    RUN(&Host, CLFH_ENT_DEFERRED, c->Deferred(inst));
    Expect(1, CLFH_SVC_SLEEP, CLFH_WHY_CONTEXT, "a wait in the deferred entry caught");
    RUN(&Host, CLFH_ENT_DETACH, c->Detach(inst));
    CHECK(ClFhMemLive == 0, "the detach gives back what the attach took");

    /* A reset asked by the work entry, with a peer bound on the device:
       the caller's reset entries nested in its own work entry. */
    Fresh("a reset asked from the work entry");
    BeginSeq = 0;
    RUN(&Host, CLFH_ENT_ATTACH, (void)c->Attach(&Host, (RDCUCL_DEV *)NULL, 0, &inst));
    RUN(&Host2, CLFH_ENT_ATTACH, (void)c->Attach(&Host2, (RDCUCL_DEV *)NULL, 1, &peer));
    Bound[0] = inst;
    Bound[1] = peer;
    inst->AskReset = TRUE;
    RUN(&Host, CLFH_ENT_WORK, w = c->Work(inst, &nb));
    CHECK(w == RDCUCL_WORK_PASS_DONE && inst->AskedResult == RDCUCL_OK, "the reset returned to the work entry");
    CHECK(inst->Steps == 123 && peer->Steps == 123, "begin, restore and end for each");
    CHECK(peer->Order == 1 && inst->Order == 2, "the caller's begin last");
    CHECK(inst->ResetResult == RDCUCL_OK && peer->ResetResult == RDCUCL_OK, "each end told the result");
    CHECK(Host.WorkDepth == 0 && Host2.WorkDepth == 0 && ClFhContext() == CLFH_CTX_NONE, "every entry left");
    Expect(0, 0, 0, "the nested reset entries are clean");

    Fresh("a reset asked from a restore");
    RUN(&Host, CLFH_ENT_ATTACH, (void)c->Attach(&Host, (RDCUCL_DEV *)NULL, 0, &inst));
    Bound[0] = inst;
    Bound[1] = NULL;
    inst->AskReset = TRUE;
    inst->PlantNested = TRUE;
    RUN(&Host, CLFH_ENT_WORK, (void)c->Work(inst, &nb));
    Expect(1, CLFH_ENT_DEV_RESET, CLFH_WHY_ENTRY, "a nested reset recorded");
    CHECK(inst->AskedResult == RDCUCL_E_BUSY && inst->ResetResult == RDCUCL_E_BUSY, "answered busy, the reset failing with it");
    CHECK(inst->Steps == 123, "the end still run");
    Bound[0] = NULL;
}

/* The executor's rules, each broken once (rdcuclen.h, "Contexts"). */
static void TestEntries(void)
{
    RDCUCL_TOKEN t;

    Fresh("a work entry inside another");
    ClFhEnter(&Host, CLFH_ENT_WORK);
    ClFhEnter(&Host, CLFH_ENT_ATTACH);
    Expect(1, CLFH_ENT_ATTACH, CLFH_WHY_ENTRY, "one work entry at a time");
    CHECK(ClFhContext() == CLFH_CTX_WORK, "carried out in work context");
    ClFhLeave(&Host, CLFH_ENT_ATTACH);
    ClFhEnter(&Host, CLFH_ENT_WORK);
    Expect(2, CLFH_ENT_WORK, CLFH_WHY_ENTRY, "the work entry reentered");
    ClFhLeave(&Host, CLFH_ENT_WORK);
    ClFhEnter(&Host2, CLFH_ENT_WORK);
    CHECK(ClFhViolations() == 2, "another instance's work entry is not held to it");
    ClFhLeave(&Host2, CLFH_ENT_WORK);
    ClFhEnter(&Host, CLFH_ENT_DEFERRED);
    CHECK(ClFhViolations() == 2, "the deferred entry beside a work entry");
    CHECK(ClFhContext() == CLFH_CTX_DEFERRED, "in deferred context");
    ClFhEnter(&Host, CLFH_ENT_DEFERRED);
    Expect(3, CLFH_ENT_DEFERRED, CLFH_WHY_ENTRY, "a deferred entry inside its own");
    ClFhLeave(&Host, CLFH_ENT_DEFERRED);
    ClFhLeave(&Host, CLFH_ENT_DEFERRED);
    CHECK(ClFhContext() == CLFH_CTX_WORK, "work context back");
    ClFhLeave(&Host, CLFH_ENT_WORK);
    CHECK(ClFhContext() == CLFH_CTX_NONE && Host.WorkDepth == 0, "outside again");

    Fresh("a reset entry outside a reset");
    ClFhEnter(&Host, CLFH_ENT_RESET_BEGIN);
    Expect(1, CLFH_ENT_RESET_BEGIN, CLFH_WHY_ENTRY, "refused outside an RdcuClDevReset");
    ClFhLeave(&Host, CLFH_ENT_RESET_BEGIN);
    ClFhEnter(&Host, CLFH_ENT_WORK);
    ClFhEnter(&Host, CLFH_ENT_RESET_END);
    Expect(2, CLFH_ENT_RESET_END, CLFH_WHY_ENTRY, "inside a work entry with no reset running");
    ClFhLeave(&Host, CLFH_ENT_RESET_END);
    ClFhLeave(&Host, CLFH_ENT_WORK);

    Fresh("the reset's bracket");
    ClFhSetContext(CLFH_CTX_WORK);
    CHECK(ClFhDevResetBegin(&Host) == 0, "not from outside a work entry");
    Expect(1, CLFH_ENT_DEV_RESET, CLFH_WHY_CONTEXT, "recorded");
    ClFhSetContext(CLFH_CTX_NONE);
    ClFhEnter(&Host, CLFH_ENT_WORK);
    t = RdcuClLock(&Host);
    CHECK(ClFhDevResetBegin(&Host) == 0, "not with the lock held");
    Expect(2, CLFH_ENT_DEV_RESET, CLFH_WHY_LOCK_HELD, "recorded");
    ClFhEnter(&Host2, CLFH_ENT_RESET_BEGIN);
    Expect(3, CLFH_ENT_RESET_BEGIN, CLFH_WHY_LOCK_HELD, "no entry with a lock held");
    ClFhLeave(&Host2, CLFH_ENT_RESET_BEGIN);
    RdcuClUnlock(&Host, t);
    CHECK(ClFhDevResetBegin(&Host) == 1, "begun");
    ClFhEnter(&Host, CLFH_ENT_RESET_BEGIN);
    ClFhEnter(&Host, CLFH_ENT_WORK);
    Expect(4, CLFH_ENT_WORK, CLFH_WHY_ENTRY, "no other entry inside a reset entry");
    ClFhLeave(&Host, CLFH_ENT_WORK);
    CHECK(ClFhDevResetBegin(&Host) == 0, "a nested reset refused");
    Expect(5, CLFH_ENT_DEV_RESET, CLFH_WHY_ENTRY, "recorded");
    ClFhLeave(&Host, CLFH_ENT_RESET_BEGIN);
    ClFhDevResetEnd(&Host2);
    Expect(6, CLFH_ENT_DEV_RESET, CLFH_WHY_ENTRY, "ended by another instance");
    ClFhDevResetEnd(&Host);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    CHECK(ClFhViolations() == 6, "no more");

    Fresh("a leave out of order");
    ClFhLeave(&Host, CLFH_ENT_WORK);
    Expect(1, CLFH_ENT_WORK, CLFH_WHY_ENTRY, "a leave with nothing entered");
    ClFhEnter(&Host, CLFH_ENT_WORK);
    ClFhLeave(&Host2, CLFH_ENT_WORK);
    Expect(2, CLFH_ENT_WORK, CLFH_WHY_ENTRY, "another instance's leave");
    ClFhLeave(&Host, CLFH_ENT_DETACH);
    Expect(3, CLFH_ENT_DETACH, CLFH_WHY_ENTRY, "another entry's leave");
    ClFhLeave(&Host, CLFH_ENT_WORK);
    CHECK(Host.WorkDepth == 0, "the right one leaves");
    ClFhEnter(&Host, 99);
    Expect(4, 99, CLFH_WHY_ARG, "no such entry");
    CHECK(strcmp(ClFhServiceName(CLFH_ENT_RESET_RESTORE), "ResetRestore") == 0, "an entry's name");
    CHECK(strcmp(ClFhWhyName(CLFH_WHY_ENTRY), "entry") == 0, "the reason's name");
}

/* The detach (draft 0.3; rdcuclen.h). */
static void TestDetachRule(void)
{
    Fresh("no Deferred once the detach has begun");
    ClFhEnter(&Host, CLFH_ENT_DEFERRED);
    RdcuClTimerAt(&Host, 5);
    ClFhLeave(&Host, CLFH_ENT_DEFERRED);
    CHECK(Host.TimerPending == TRUE, "a timer asked");
    Expect(0, 0, 0, "before it allowed");
    ClFhDetachBegin(&Host);
    CHECK(Host.TimerPending == FALSE, "dropped");
    ClFhEnter(&Host, CLFH_ENT_WORK);
    CHECK(RdcuClSleep(&Host, 5) == RDCUCL_WAIT_CANCELLED, "waits cancelled from the same moment");
    RdcuClTimerAt(&Host, 5);
    CHECK(Host.TimerPending == FALSE && Host.TimerAsks == 2, "an ask does nothing");
    ClFhLeave(&Host, CLFH_ENT_WORK);
    Expect(0, 0, 0, "a work entry that unwinds allowed");
    ClFhEnter(&Host, CLFH_ENT_DEFERRED);
    Expect(1, CLFH_ENT_DEFERRED, CLFH_WHY_ENTRY, "a Deferred between the begin and Detach recorded");
    ClFhLeave(&Host, CLFH_ENT_DEFERRED);
    ClFhEnter(&Host, CLFH_ENT_DETACH);
    ClFhEnter(&Host, CLFH_ENT_DEFERRED);
    Expect(2, CLFH_ENT_DEFERRED, CLFH_WHY_ENTRY, "inside Detach");
    ClFhLeave(&Host, CLFH_ENT_DEFERRED);
    ClFhLeave(&Host, CLFH_ENT_DETACH);
    ClFhEnter(&Host, CLFH_ENT_DEFERRED);
    Expect(3, CLFH_ENT_DEFERRED, CLFH_WHY_ENTRY, "after it");
    ClFhLeave(&Host, CLFH_ENT_DEFERRED);
    ClFhEnter(&Host2, CLFH_ENT_DEFERRED);
    ClFhLeave(&Host2, CLFH_ENT_DEFERRED);
    CHECK(ClFhViolations() == 3, "another instance's allowed");

    Fresh("a Deferred running when the detach begins");
    ClFhEnter(&Host, CLFH_ENT_DEFERRED);
    ClFhDetachBegin(&Host);
    RdcuClTimerAt(&Host, 5);
    ClFhLeave(&Host, CLFH_ENT_DEFERRED);
    ClFhEnter(&Host, CLFH_ENT_DETACH);
    ClFhLeave(&Host, CLFH_ENT_DETACH);
    Expect(0, 0, 0, "returned before Detach: allowed");
    CHECK(Host.TimerPending == FALSE, "what it asked not taken");
    Fresh("Detach entered with a Deferred running");
    ClFhEnter(&Host, CLFH_ENT_DEFERRED);
    ClFhEnter(&Host, CLFH_ENT_DETACH);
    Expect(1, CLFH_ENT_DETACH, CLFH_WHY_ENTRY, "recorded");
    CHECK(Host.Cancelled == TRUE, "entering Detach begins it");
    ClFhLeave(&Host, CLFH_ENT_DETACH);
    ClFhLeave(&Host, CLFH_ENT_DEFERRED);
    ClFhEnter(&Host2, CLFH_ENT_DEFERRED);
    ClFhEnter(&Host, CLFH_ENT_DETACH);
    ClFhLeave(&Host, CLFH_ENT_DETACH);
    ClFhLeave(&Host2, CLFH_ENT_DEFERRED);
    CHECK(ClFhViolations() == 1, "another instance's running allowed");
}

/* A detach beside a reset (record 0002, section 11; roadmap question
   1030): no Detach while a reset of the device runs, no reset begun for an
   instance whose detach has begun, no reset entry once its Detach was
   entered. The fake has one device: every instance is on it. */
static void TestDetachResetRule(void)
{
    Fresh("a detach begun inside a reset, Detach after it");
    ClFhEnter(&Host, CLFH_ENT_WORK);
    CHECK(ClFhDevResetBegin(&Host) == 1, "begun");
    ClFhEnter(&Host2, CLFH_ENT_RESET_BEGIN);
    ClFhLeave(&Host2, CLFH_ENT_RESET_BEGIN);
    ClFhEnter(&Host, CLFH_ENT_RESET_BEGIN);
    ClFhLeave(&Host, CLFH_ENT_RESET_BEGIN);
    CHECK(Host2.InReset == TRUE, "the peer inside the reset");
    ClFhDetachBegin(&Host2);
    ClFhEnter(&Host2, CLFH_ENT_RESET_RESTORE);
    ClFhLeave(&Host2, CLFH_ENT_RESET_RESTORE);
    ClFhEnter(&Host2, CLFH_ENT_RESET_END);
    ClFhLeave(&Host2, CLFH_ENT_RESET_END);
    Expect(0, 0, 0, "the reset's remaining entries of an instance whose detach began inside it allowed");
    CHECK(Host2.InReset == FALSE, "out of the reset at its End");
    ClFhEnter(&Host, CLFH_ENT_RESET_END);
    ClFhLeave(&Host, CLFH_ENT_RESET_END);
    ClFhDevResetEnd(&Host);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    ClFhEnter(&Host2, CLFH_ENT_DETACH);
    ClFhLeave(&Host2, CLFH_ENT_DETACH);
    Expect(0, 0, 0, "its Detach once the reset has returned allowed");
    CHECK(Host2.Detached == TRUE, "Detach entered");

    Fresh("a detach begun inside a reset before the instance's ResetBegin");
    ClFhEnter(&Host, CLFH_ENT_WORK);
    CHECK(ClFhDevResetBegin(&Host) == 1, "begun");
    ClFhDetachBegin(&Host2);
    ClFhEnter(&Host2, CLFH_ENT_RESET_BEGIN);
    ClFhLeave(&Host2, CLFH_ENT_RESET_BEGIN);
    ClFhEnter(&Host, CLFH_ENT_RESET_BEGIN);
    ClFhLeave(&Host, CLFH_ENT_RESET_BEGIN);
    ClFhEnter(&Host2, CLFH_ENT_RESET_RESTORE);
    ClFhLeave(&Host2, CLFH_ENT_RESET_RESTORE);
    ClFhEnter(&Host2, CLFH_ENT_RESET_END);
    ClFhLeave(&Host2, CLFH_ENT_RESET_END);
    ClFhEnter(&Host, CLFH_ENT_RESET_END);
    ClFhLeave(&Host, CLFH_ENT_RESET_END);
    ClFhDevResetEnd(&Host);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    Expect(0, 0, 0, "the reset under way enters every entry of the instance, its ResetBegin among them");
    ClFhEnter(&Host, CLFH_ENT_WORK);
    CHECK(ClFhDevResetBegin(&Host) == 1, "a later reset begun");
    ClFhEnter(&Host2, CLFH_ENT_RESET_BEGIN);
    Expect(1, CLFH_ENT_RESET_BEGIN, CLFH_WHY_ENTRY, "its ResetBegin in a later reset recorded");
    ClFhLeave(&Host2, CLFH_ENT_RESET_BEGIN);
    ClFhDevResetEnd(&Host);
    ClFhLeave(&Host, CLFH_ENT_WORK);

    Fresh("Detach entered inside a reset");
    ClFhEnter(&Host, CLFH_ENT_WORK);
    CHECK(ClFhDevResetBegin(&Host) == 1, "begun");
    ClFhEnter(&Host2, CLFH_ENT_DETACH);
    Expect(1, CLFH_ENT_DETACH, CLFH_WHY_ENTRY, "a peer's Detach inside the reset's call recorded");
    ClFhLeave(&Host2, CLFH_ENT_DETACH);
    ClFhEnter(&Host2, CLFH_ENT_RESET_END);
    Expect(2, CLFH_ENT_RESET_END, CLFH_WHY_ENTRY, "a reset entry once Detach was entered recorded");
    ClFhLeave(&Host2, CLFH_ENT_RESET_END);
    ClFhEnter(&Host, CLFH_ENT_RESET_BEGIN);
    ClFhLeave(&Host, CLFH_ENT_RESET_BEGIN);
    ClFhEnter(&Host, CLFH_ENT_RESET_END);
    ClFhLeave(&Host, CLFH_ENT_RESET_END);
    CHECK(ClFhViolations() == 2, "the asker's own entries allowed");
    ClFhDevResetEnd(&Host);
    ClFhLeave(&Host, CLFH_ENT_WORK);

    Fresh("Detach of an instance inside a reset not ended");
    ClFhEnter(&Host, CLFH_ENT_WORK);
    CHECK(ClFhDevResetBegin(&Host) == 1, "begun");
    ClFhEnter(&Host2, CLFH_ENT_RESET_BEGIN);
    ClFhLeave(&Host2, CLFH_ENT_RESET_BEGIN);
    ClFhDevResetEnd(&Host);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    Expect(0, 0, 0, "the bracket ended, the peer's End not entered");
    ClFhEnter(&Host2, CLFH_ENT_DETACH);
    Expect(1, CLFH_ENT_DETACH, CLFH_WHY_ENTRY, "its Detach before its ResetEnd recorded, off the reset's stack");
    ClFhLeave(&Host2, CLFH_ENT_DETACH);
    ClFhEnter(&Host, CLFH_ENT_DETACH);
    ClFhLeave(&Host, CLFH_ENT_DETACH);
    CHECK(ClFhViolations() == 1, "another instance's Detach, outside every reset, allowed");

    Fresh("a reset begun inside the instance's own reset");
    ClFhEnter(&Host, CLFH_ENT_WORK);
    CHECK(ClFhDevResetBegin(&Host) == 1, "begun");
    ClFhEnter(&Host2, CLFH_ENT_RESET_BEGIN);
    ClFhLeave(&Host2, CLFH_ENT_RESET_BEGIN);
    CHECK(Host2.InReset == TRUE, "the peer inside its reset");
    ClFhEnter(&Host2, CLFH_ENT_RESET_BEGIN);
    Expect(1, CLFH_ENT_RESET_BEGIN, CLFH_WHY_ENTRY, "a reset begun inside the instance's own reset recorded");
    ClFhLeave(&Host2, CLFH_ENT_RESET_BEGIN);
    ClFhEnter(&Host2, CLFH_ENT_RESET_END);
    ClFhLeave(&Host2, CLFH_ENT_RESET_END);
    ClFhEnter(&Host, CLFH_ENT_RESET_BEGIN);
    ClFhLeave(&Host, CLFH_ENT_RESET_BEGIN);
    ClFhEnter(&Host, CLFH_ENT_RESET_END);
    ClFhLeave(&Host, CLFH_ENT_RESET_END);
    ClFhDevResetEnd(&Host);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    CHECK(ClFhViolations() == 1, "no more");

    Fresh("a reset begun for an instance whose detach has begun");
    ClFhDetachBegin(&Host2);
    ClFhEnter(&Host, CLFH_ENT_WORK);
    CHECK(ClFhDevResetBegin(&Host) == 1, "begun");
    ClFhEnter(&Host2, CLFH_ENT_RESET_BEGIN);
    Expect(1, CLFH_ENT_RESET_BEGIN, CLFH_WHY_ENTRY, "its ResetBegin recorded");
    ClFhLeave(&Host2, CLFH_ENT_RESET_BEGIN);
    ClFhEnter(&Host, CLFH_ENT_RESET_BEGIN);
    ClFhLeave(&Host, CLFH_ENT_RESET_BEGIN);
    CHECK(ClFhViolations() == 1, "another instance's allowed");
    ClFhEnter(&Host, CLFH_ENT_RESET_END);
    ClFhLeave(&Host, CLFH_ENT_RESET_END);
    ClFhDevResetEnd(&Host);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    CHECK(ClFhViolations() == 1, "no more");
}

/* The same at Attach's end. */
static void TestAttachRule(void)
{
    Fresh("no Deferred before Attach has succeeded");
    ClFhEnter(&Host, CLFH_ENT_ATTACH);
    RdcuClTimerAt(&Host, 0);
    CHECK(Host.TimerPending == TRUE, "a run asked inside it");
    ClFhEnter(&Host, CLFH_ENT_DEFERRED);
    Expect(1, CLFH_ENT_DEFERRED, CLFH_WHY_ENTRY, "not made inside it");
    ClFhLeave(&Host, CLFH_ENT_DEFERRED);
    ClFhEnter(&Host2, CLFH_ENT_DEFERRED);
    ClFhLeave(&Host2, CLFH_ENT_DEFERRED);
    CHECK(ClFhViolations() == 1, "another instance's allowed");
    ClFhLeave(&Host, CLFH_ENT_ATTACH);
    ClFhEnter(&Host, CLFH_ENT_DEFERRED);
    ClFhLeave(&Host, CLFH_ENT_DEFERRED);
    CHECK(ClFhViolations() == 1 && Host.TimerPending == TRUE, "made after it");
    Fresh("an Attach that fails");
    ClFhEnter(&Host, CLFH_ENT_ATTACH);
    RdcuClTimerAt(&Host, 0);
    ClFhLeave(&Host, CLFH_ENT_ATTACH);
    ClFhAttachFailed(&Host);
    CHECK(Host.TimerPending == FALSE, "its run dropped");
    ClFhEnter(&Host, CLFH_ENT_DEFERRED);
    Expect(1, CLFH_ENT_DEFERRED, CLFH_WHY_ENTRY, "one made recorded");
    RdcuClTimerAt(&Host, 0);
    CHECK(Host.TimerPending == FALSE, "and an ask not taken");
    ClFhLeave(&Host, CLFH_ENT_DEFERRED);
    ClFhEnter(&Host, CLFH_ENT_ATTACH);
    ClFhLeave(&Host, CLFH_ENT_ATTACH);
    ClFhEnter(&Host, CLFH_ENT_DEFERRED);
    ClFhLeave(&Host, CLFH_ENT_DEFERRED);
    CHECK(ClFhViolations() == 1, "another Attach begins anew");
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuclthBody)
{
    TestGrid();
    TestLocks();
    TestArguments();
    TestTime();
    TestEvents();
    TestEntriesAsked();
    TestSettings();
    TestMemory();
    TestLog();
    TestNames();
    TestClassTable();
    TestEntries();
    TestDetachRule();
    TestDetachResetRule();
    TestAttachRule();
    ClFhReset();
    printf("rdcuclth: %d checks, %d failures\n", Checks, Fails);
    return Fails != 0;
}
