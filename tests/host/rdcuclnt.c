/*
 * rdcuclnt.c - the self-test of the fake host with no thread (rdcuclfh.h,
 * "A host with no thread") and of the fake lower edge bound to it
 * (rdcuclfb.h; design record 0002, section 12; roadmap task 2.1). DRAFT,
 * as the contract is.
 *
 * - The grid of the lower edge: every operation called on the bound fakes
 *   outside every entry and in work, deferred and interrupt context, with
 *   no lock held and with the instance's lock held; the verdict at each
 *   point from this file's own table, written from rdcuclle.h.
 * - The waits of a work entry on a host with no thread: inline within the
 *   call's budget, parked once it is spent, resumed early and parked
 *   again, ended by the time, an event, a wake or the detach; what goes on
 *   meanwhile (the deferred entry, completions, another executor); what is
 *   refused; a device reset whose entries park on the caller's stack; each
 *   operation that may wait parked.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <string.h>
#include "rdcuclfb.h"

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
static struct RdcuClHost Peer;
static CLFH_EXEC X;
static CLFH_EXEC Y;
static RDCUCL_EVENT Ev;
static ULONG Nb;
static ULONG Res;                   /* what a body last saw */
static RDCUCL_STATUS St;
static int Step;                    /* how far a body got */
static int HookCalls;
static RDCUCL_PIPE *In;
static RDCUCL_PIPE *Out;
static RDCUCL_XFER Xa;
static RDCUCL_XFER Xb;
static UCHAR Buf[64];
static int Done;
static RDCUCL_STATUS DoneStatus;
static int DoneCtx;

static const RDCUCL_SETTING Settings[1] = { { "RdcUsbTestFirst", 10, 1, 100 } };
static const RDCUCL_PIPE_CAPS Caps = { 4, 64, 0 };

static void Fresh(const char *name, ULONG budget)
{
    Case = name;
    ClFhReset();
    ClFhHostInit(&Host, Settings, 1);
    ClFhHostInit(&Peer, Settings, 1);
    FakeLeReset();
    ClFbBind();
    memset(&Ev, 0, sizeof(Ev));
    CHECK(ClFhExecInit(&X, budget) == 1, "an executor made");
    CHECK(ClFhExecInit(&Y, budget) == 1, "another made");
    Nb = 0;
    Res = 99;
    St = 99;
    Step = 0;
    HookCalls = 0;
    In = NULL;
    Out = NULL;
    memset(&Xa, 0, sizeof(Xa));
    memset(&Xb, 0, sizeof(Xb));
    Done = 0;
    DoneStatus = 99;
    DoneCtx = -1;
}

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

static ULONG Call(CLFH_BODY body)
{
    return ClFhExecCall(&X, &Host, CLFH_ENT_WORK, body, NULL, &Nb);
}

static ULONG Resume(void)
{
    return ClFhExecResume(&X, &Nb);
}

/* ---- The grid of the lower edge ---------------------------------------- */

static void Complete(RDCUCL_XFER *x)
{
    (void)x;
    Done++;
    DoneStatus = x->Status;
    DoneCtx = ClFhContext();
}

static void Fill(RDCUCL_XFER *x, RDCUCL_PIPE *pipe)
{
    memset(x, 0, sizeof(*x));
    x->Pipe = pipe;
    x->Buffer = Buf;
    x->Length = sizeof(Buf);
    x->Flags = RDCUCL_XF_SHORT_OK;
    x->Complete = Complete;
}

static const UCHAR SetupIn[8] = { 0x80, 6, 0, 1, 0, 0, 8, 0 };

/* The Bulk-Only pipes open, outside the counts of a case. */
static void OpenPipes(void)
{
    int saved = ClFhContext();

    ClFhSetContext(CLFH_CTX_WORK);
    CHECK(RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_IN, &Caps, &In) == RDCUCL_OK, "IN opened");
    CHECK(RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_OUT, &Caps, &Out) == RDCUCL_OK, "OUT opened");
    ClFhSetContext(saved);
}

#define OPS 15

static void CallOp(int op)
{
    RDCUCL_DEV_INFO info;
    RDCUCL_STREAMS answer;
    RDCUCL_PIPE *pipe;
    RDCUCL_PIPE *set[1];
    ULONG a, b;

    set[0] = In;
    switch (op) {
    case 0:  (void)RdcuClVersion(); break;
    case 1:  (void)RdcuClDevInfo(FakeLeDev(), &info); break;
    case 2:  (void)RdcuClDevQuery(FakeLeDev(), RDCUCL_Q_MAX_TRANSFER, &a); break;
    case 3:  Fill(&Xa, In); (void)RdcuClXferSubmit(&Xa); break;
    case 4:  RdcuClXferCancel(&Xa); break;
    case 5:  (void)RdcuClDevControl(FakeLeDev(), SetupIn, Buf, 8, 100, &a); break;
    case 6:  (void)RdcuClIfSelect(FakeLeDev(), 1, 0); break;
    case 7:  (void)RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_IN, &Caps, &pipe); break;
    case 8:  (void)RdcuClPipeClose(Out); break;
    case 9:  (void)RdcuClPipeCancel(In); break;
    case 10: (void)RdcuClPipeReset(In); break;
    case 11: (void)RdcuClDevReset(FakeLeDev(), RDCUCL_RESET_PORT); break;
    case 12: (void)RdcuClStreamsQuery(set, 1, &a, &b); break;
    case 13: (void)RdcuClStreamsOpen(set, 1, 1, 0, &answer); break;
    default: (void)RdcuClStreamsClose(set, 1); break;
    }
}

/* From rdcuclle.h: 'a' any context (never refused for it), 'd' deferred
   and work, 'w' work alone; the last two never with the lock held. */
static const char OpRule[OPS + 1] = "aaaddwwwwwwwwww";

static void TestGrid(void)
{
    static const int ctx[4] = { CLFH_CTX_NONE, CLFH_CTX_WORK, CLFH_CTX_DEFERRED, CLFH_CTX_INTERRUPT };
    RDCUCL_TOKEN t = NULL;
    int op, c, lock, ok;

    Fresh("grid", 0);
    for (op = 0; op < OPS; op++) {
        for (c = 0; c < 4; c++) {
            for (lock = 0; lock < 2; lock++) {
                ClFhReset();
                FakeLeReset();
                ClFbBind();
                OpenPipes();
                ClFhSetContext(CLFH_CTX_WORK);
                if (lock)
                    t = RdcuClLock(&Host);
                ClFhSetContext(ctx[c]);
                CallOp(op);
                ok = OpRule[op] == 'a' ||
                     (!lock && (ctx[c] == CLFH_CTX_WORK ||
                                (ctx[c] == CLFH_CTX_DEFERRED && OpRule[op] == 'd')));
                CHECK(FakeLe.Violations == (ok ? 0UL : 1UL), FakeLe.LastViolation ? FakeLe.LastViolation : "the grid");
                CHECK(ClFhViolations() == 0, "the operation calls no service");
                ClFhSetContext(CLFH_CTX_WORK);
                if (lock)
                    RdcuClUnlock(&Host, t);
            }
        }
    }
    /* The other instance's lock counts too, and the test's own flag no more. */
    Fresh("the fake host's lock, not the flag", 0);
    ClFhSetContext(CLFH_CTX_WORK);
    FakeLe.LockHeld = TRUE;
    FakeLeSetContext(FAKE_CTX_DEFERRED);
    CHECK(RdcuClIfSelect(FakeLeDev(), 0, 0) == RDCUCL_OK, "the fake lower edge's own flags unused");
    t = RdcuClLock(&Peer);
    CHECK(RdcuClIfSelect(FakeLeDev(), 0, 0) == RDCUCL_E_PARAM, "another instance's lock held");
    RdcuClUnlock(&Peer, t);
    CHECK(FakeLe.Violations == 1, "counted");
}

/* ---- Sleeps --------------------------------------------------------------- */

static ULONG BodySleep100(PVOID context, ULONG *not_before)
{
    (void)context;
    Step = 1;
    Res = RdcuClSleep(&Host, 100);
    Step = 2;
    *not_before = RdcuClClockMs() + 7;
    return RDCUCL_WORK_PASS_DONE;
}

static ULONG LongMs;

static ULONG BodyLong(PVOID context, ULONG *not_before)
{
    (void)not_before;
    if (context == NULL) {
        Res = RdcuClSleep(&Host, LongMs);
    } else {
        RdcuClEventInit(&Host, &Ev, RDCUCL_EVENT_NOTIFICATION);
        Res = RdcuClEventWait(&Host, &Ev, LongMs);
    }
    return RDCUCL_WORK_IDLE;
}

/* A wait past half the clock's range, from clock start: not ended and not
   ready until all of it has passed (rdcuclsv.h bounds no wait). */
static void TestLong(ULONG start, ULONG ms, PVOID event)
{
    Fresh(event ? "a long event wait" : "a long sleep", 0);
    ClFhSetClock(start);
    LongMs = ms;
    CHECK(ClFhExecCall(&X, &Host, CLFH_ENT_WORK, BodyLong, event, &Nb) == RDCUCL_WORK_PARKED, "parked");
    CHECK(Nb == start + ms, "until its end, the clock's wrap taken");
    CHECK(ClFhExecReady(&X) == 0, "not ready at its start");
    ClFhAdvance(1);
    CHECK(ClFhExecReady(&X) == 0, "nor 1 ms on");
    ClFhAdvance(0x7FFFFFFEUL);
    CHECK(ClFhExecReady(&X) == 0, "nor at half the range");
    ClFhAdvance(ms - 0x7FFFFFFFUL - 1);
    CHECK(ClFhExecReady(&X) == 0, "nor 1 ms early");
    CHECK(Resume() == RDCUCL_WORK_PARKED && Nb == start + ms, "parked again");
    ClFhAdvance(1);
    CHECK(ClFhExecReady(&X) == 1, "its time has come");
    CHECK(Resume() == RDCUCL_WORK_IDLE && Res == RDCUCL_WAIT_ELAPSED, "ended");
    Expect(0, 0, 0, "no violation");
}

static ULONG BodySleep0(PVOID context, ULONG *not_before)
{
    (void)context;
    (void)not_before;
    Res = RdcuClSleep(&Host, 0);
    return RDCUCL_WORK_IDLE;
}

static void Hook(RDCUCL_HOST *host, PVOID context)
{
    (void)host;
    (void)context;
    HookCalls++;
}

/* What one wait did, to compare the jump of the fake host's wait with its
   steps: the clock after the call and after each resume, the answer of
   each, the parks, the longest call, the answer of the wait. */
#define TRACE_MAX 32

/* The clock, read in work context for the moment, outside the case's counts. */
static ULONG ClockNow(void)
{
    int saved = ClFhContext();
    ULONG t;

    ClFhSetContext(CLFH_CTX_WORK);
    t = RdcuClClockMs();
    ClFhSetContext(saved);
    return t;
}

static void RunWait(ULONG start, ULONG ms, ULONG budget, PVOID event, ULONG *trace, int *n)
{
    ULONG r;
    int i = 0;

    Fresh("a wait", budget);
    ClFhSetClock(start);
    LongMs = ms;
    r = ClFhExecCall(&X, &Host, CLFH_ENT_WORK, BodyLong, event, &Nb);
    trace[i++] = r;
    trace[i++] = ClockNow();
    trace[i++] = Nb;
    while (r == RDCUCL_WORK_PARKED && i + 3 < TRACE_MAX) {
        ClFhAdvance(ms / 3 + 1);
        r = Resume();
        trace[i++] = r;
        trace[i++] = ClockNow();
        trace[i++] = Nb;
    }
    trace[i++] = X.Parks;
    trace[i++] = X.CallMsMax;
    trace[i++] = Res;
    *n = i;
}

/* A jump to the next time the wait has to act at lands where stepping a
   millisecond at a time lands: the same answers, clock, parks and
   longest call, from every start, the wrap of the clock included, with the
   budget below, at and above the wait, with and without an event. */
static void TestJump(void)
{
    static const ULONG cases[][3] = {
        { 1000, 5000, 100 },
        { 1000, 5000, 100000UL },
        { 0xFFFFFF00UL, 600, 300 },
        { 0xFFFFFF00UL, 600, 255 },
        { 0xFFFFFF00UL, 600, 256 },
        { 0, 700, 0 },
        { 0, 5000, 5000 },
        { 0, 5000, 4999 },
        { 0, 5000, 5001 },
        { 7, 1, 1 },
        { 7, 1, 0 },
        { 7, 0, 0 }
    };
    ULONG ta[TRACE_MAX], tb[TRACE_MAX];
    ULONG jumps;
    int na, nb, c, k, same, ev;

    for (c = 0; c < (int)(sizeof(cases) / sizeof(cases[0])); c++) {
        for (ev = 0; ev < 2; ev++) {
            ClFhStepOnly = 1;
            jumps = ClFhWaitJumps;
            RunWait(cases[c][0], cases[c][1], cases[c][2], ev ? (PVOID)&Ev : NULL, ta, &na);
            CHECK(ClFhWaitJumps == jumps, "stepping takes no jump");
            ClFhStepOnly = 0;
            RunWait(cases[c][0], cases[c][1], cases[c][2], ev ? (PVOID)&Ev : NULL, tb, &nb);
            same = (na == nb);
            for (k = 0; same && k < na; k++)
                same = (ta[k] == tb[k]);
            CHECK(same, "the jump lands on the times that stepping reaches");
            CHECK((cases[c][2] < cases[c][1]) == (ta[0] == RDCUCL_WORK_PARKED), "parked when the budget is below the wait, and then alone");
            CHECK(Res == RDCUCL_WAIT_ELAPSED, "ended");
            CHECK(ClFhWaitJumps - jumps <= 3, "a handful of jumps, not a step for each millisecond");
            CHECK(ClFhWaitJumps - jumps >= 1 || cases[c][1] == 0 || cases[c][2] == 0, "a jump taken whenever a millisecond passes inline");
            Expect(0, 0, 0, "no violation");
        }
    }

    /* a hook runs at every millisecond, so the wait steps and takes no jump */
    Fresh("a hook, the wait stepping", 100000UL);
    Host.WaitHook = Hook;
    ClFhSetClock(0xFFFFFFF0UL);
    jumps = ClFhWaitJumps;
    CHECK(Call(BodySleep100) == RDCUCL_WORK_PASS_DONE, "served inline");
    CHECK(HookCalls == 100 && ClFhWaitJumps == jumps, "the hook run for each millisecond, no jump");
    CHECK(RdcuClClockMs() == 84, "the clock past the wrap");
    ClFhStepOnly = 0;
}

static void TestSleep(void)
{
    Fresh("a sleep, every wait parking", 0);
    ClFhSetClock(1000);
    CHECK(Call(BodySleep100) == RDCUCL_WORK_PARKED, "parked");
    CHECK(Nb == 1100, "until its end");
    CHECK(Step == 1 && X.State == CLFH_EXEC_PARKED, "inside the sleep");
    CHECK(ClFhContext() == CLFH_CTX_NONE, "the host outside every entry");
    CHECK(Host.WorkDepth == 1, "the entry still entered");
    CHECK(X.CallMsMax == 0, "no time taken by the call");
    CHECK(ClFhExecReady(&X) == 0, "nothing to resume for");
    ClFhAdvance(60);
    CHECK(Resume() == RDCUCL_WORK_PARKED, "early: parked again");
    CHECK(Nb == 1100, "the same time");
    CHECK(Step == 1 && X.Parks == 2, "two parks");
    ClFhAdvance(39);
    CHECK(ClFhExecReady(&X) == 0, "1 ms early");
    ClFhAdvance(1);
    CHECK(ClFhExecReady(&X) == 1, "its time has come");
    ClFhAdvance(40);
    CHECK(Resume() == RDCUCL_WORK_PASS_DONE, "ended late, its own answer");
    CHECK(Res == RDCUCL_WAIT_ELAPSED && Step == 2, "elapsed");
    CHECK(Nb == 1147, "the entry's not_before");
    CHECK(X.State == CLFH_EXEC_IDLE && Host.WorkDepth == 0, "left");
    CHECK(ClFhContext() == CLFH_CTX_NONE, "outside");
    CHECK(Call(BodySleep0) == RDCUCL_WORK_IDLE && Res == RDCUCL_WAIT_ELAPSED, "a sleep of 0 does not park");
    CHECK(X.Parks == 2 && X.Calls == 4, "counted");
    Expect(0, 0, 0, "no violation");

    Fresh("a sleep across the clock's wrap", 0);
    ClFhSetClock(0xFFFFFFC0UL);
    CHECK(Call(BodySleep100) == RDCUCL_WORK_PARKED, "parked");
    CHECK(Nb == 36, "past the wrap");
    CHECK(ClFhExecReady(&X) == 0, "a time that looks past only across the wrap");
    ClFhAdvance(99);
    CHECK(ClFhExecReady(&X) == 0, "not yet");
    CHECK(Resume() == RDCUCL_WORK_PARKED, "parked again");
    ClFhAdvance(1);
    CHECK(ClFhExecReady(&X) == 1, "now");
    CHECK(Resume() == RDCUCL_WORK_PASS_DONE && Res == RDCUCL_WAIT_ELAPSED, "elapsed");

    TestLong(0, 0x80000000UL, NULL);
    TestLong(0, 0x80000001UL, NULL);
    TestLong(0xFFFFFFF0UL, 0x80000001UL, NULL);
    TestLong(0, 0xFFFFFFFFUL, NULL);
    TestLong(0, 0x80000001UL, &Ev);
    TestLong(7, 0xFFFFFFFFUL, &Ev);

    Fresh("a sleep within the budget", 100);
    Host.WaitHook = Hook;
    CHECK(Call(BodySleep100) == RDCUCL_WORK_PASS_DONE, "served inline");
    CHECK(HookCalls == 100 && X.Parks == 0, "the deferred entry run inside it");
    CHECK(X.CallMsMax == 100, "the call's length");
    Fresh("a sleep past the budget", 30);
    Host.WaitHook = Hook;
    CHECK(Call(BodySleep100) == RDCUCL_WORK_PARKED, "parked when it is spent");
    CHECK(Nb == 100 && HookCalls == 30 && X.CallMsMax == 30, "30 ms inline");
    ClFhAdvance(10);
    CHECK(Resume() == RDCUCL_WORK_PARKED, "early: parked at once, the new budget unused");
    CHECK(Nb == 100 && HookCalls == 30, "nothing inline");
    ClFhAdvance(60);
    CHECK(Resume() == RDCUCL_WORK_PASS_DONE && X.CallMsMax == 30, "ended");
    Expect(0, 0, 0, "no violation");
}

static ULONG BodyStall(PVOID context, ULONG *not_before)
{
    (void)context;
    (void)not_before;
    RdcuClStall(5000);
    Step = 1;
    Res = RdcuClSleep(&Host, 1);
    Step = 2;
    Res = RdcuClSleep(&Host, 3);
    Step = 3;
    return RDCUCL_WORK_IDLE;
}

static void TestBudget(void)
{
    Fresh("a stall counts against the budget", 5);
    CHECK(Call(BodyStall) == RDCUCL_WORK_PARKED && Step == 1, "parked at the first wait, a short one");
    CHECK(Nb == 6, "1 ms on");
    ClFhAdvance(1);
    CHECK(Resume() == RDCUCL_WORK_IDLE && Step == 3, "a new call, a new budget: the next wait inline");
    CHECK(X.Parks == 1 && X.CallMsMax == 5, "the longest call");
    Fresh("a budget not spent", 6);
    CHECK(Call(BodyStall) == RDCUCL_WORK_PARKED && Step == 2, "the first wait inline, the second parked");
    CHECK(Nb == 9 && X.Parks == 1, "3 ms on");
}

/* ---- Events, wakes and the detach ------------------------------------------ */

static ULONG BodyEvent(PVOID context, ULONG *not_before)
{
    (void)not_before;
    if (context == NULL)
        RdcuClEventInit(&Host, &Ev, RDCUCL_EVENT_SYNCHRONIZATION);
    Res = RdcuClEventWait(&Host, &Ev, 50);
    Step = 1;
    return RDCUCL_WORK_IDLE;
}

/* An event set, or a wake asked, by the instance's deferred entry. */
static void Deferred(int set, int wake)
{
    RDCUCL_TOKEN t;

    ClFhEnter(&Host, CLFH_ENT_DEFERRED);
    t = RdcuClLock(&Host);
    if (set)
        RdcuClEventSet(&Host, &Ev);
    if (wake)
        RdcuClWakeWork(&Host);
    RdcuClUnlock(&Host, t);
    ClFhLeave(&Host, CLFH_ENT_DEFERRED);
}

static void WakeHook(RDCUCL_HOST *host, PVOID context)
{
    (void)context;
    if (++HookCalls == 2)
        RdcuClWakeWork(host);
}

static void TestEvents(void)
{
    Fresh("an event set while parked", 0);
    CHECK(Call(BodyEvent) == RDCUCL_WORK_PARKED && Nb == 50, "parked until its deadline");
    Deferred(1, 0);
    CHECK(Host.DeferredDepth == 0 && Host.WorkDepth == 1, "the deferred entry ran beside the parked one");
    CHECK(ClFhExecReady(&X) == 1, "the event brings the resume forward");
    CHECK(Resume() == RDCUCL_WORK_IDLE && Res == RDCUCL_WAIT_SIGNALLED, "signalled");
    CHECK(ClFhExecCall(&X, &Host, CLFH_ENT_WORK, BodyEvent, &Ev, &Nb) == RDCUCL_WORK_PARKED, "the signal consumed");
    ClFhAdvance(50);
    Deferred(1, 0);
    CHECK(Resume() == RDCUCL_WORK_IDLE && Res == RDCUCL_WAIT_SIGNALLED, "signalled before timed out");
    CHECK(ClFhExecCall(&X, &Host, CLFH_ENT_WORK, BodyEvent, &Ev, &Nb) == RDCUCL_WORK_PARKED, "parked");
    ClFhAdvance(50);
    CHECK(ClFhExecReady(&X) == 1, "its deadline");
    CHECK(Resume() == RDCUCL_WORK_IDLE && Res == RDCUCL_WAIT_TIMED_OUT, "timed out");
    Expect(0, 0, 0, "no violation");

    Fresh("a wake while parked", 0);
    CHECK(Call(BodyEvent) == RDCUCL_WORK_PARKED, "parked");
    Deferred(0, 1);
    CHECK(ClFhExecReady(&X) == 1, "the wake brings the resume forward");
    CHECK(Resume() == RDCUCL_WORK_PARKED && Nb == 50, "nothing ended the wait: parked again");
    CHECK(ClFhExecReady(&X) == 0, "the wake served");
    Fresh("a wake between the last look and the park", 5);
    Host.WaitHook = WakeHook;
    CHECK(Call(BodyEvent) == RDCUCL_WORK_PARKED && HookCalls == 5, "parked after 5 ms inline");
    CHECK(ClFhExecReady(&X) == 1, "not lost");
    Fresh("another instance's wake", 0);
    CHECK(Call(BodyEvent) == RDCUCL_WORK_PARKED, "parked");
    ClFhEnter(&Peer, CLFH_ENT_DEFERRED);
    RdcuClWakeWork(&Peer);
    ClFhLeave(&Peer, CLFH_ENT_DEFERRED);
    CHECK(ClFhExecReady(&X) == 0, "no reason to resume this one");
    Expect(0, 0, 0, "no violation");
}

static ULONG BodyDetach(PVOID context, ULONG *not_before)
{
    (void)context;
    (void)not_before;
    Res = RdcuClSleep(&Host, 40);
    Step = 11;
    Fill(&Xa, In);
    CHECK(RdcuClXferSubmit(&Xa) == RDCUCL_OK, "submitted");
    St = RdcuClPipeClose(In);
    Step = 12;
    return RDCUCL_WORK_IDLE;
}

static void TestDetach(void)
{
    Fresh("the detach of a parked instance", 0);
    OpenPipes();
    CHECK(Call(BodySleep100) == RDCUCL_WORK_PARKED, "parked");
    Host.Cancelled = TRUE;
    CHECK(ClFhExecReady(&X) == 1, "a reason to resume");
    CHECK(ClFhExecCall(&X, &Host, CLFH_ENT_DETACH, BodyDetach, NULL, &Nb) == CLFH_EXEC_REFUSED, "Detach waits for the parked entry");
    Expect(1, CLFH_ENT_DETACH, CLFH_WHY_ENTRY, "recorded");
    CHECK(Resume() == RDCUCL_WORK_PASS_DONE && Res == RDCUCL_WAIT_CANCELLED, "cancelled, never parked again");
    CHECK(X.Parks == 1, "one park");
    FakeLe.OpWait = 20;
    CHECK(ClFhExecCall(&X, &Host, CLFH_ENT_DETACH, BodyDetach, NULL, &Nb) == RDCUCL_WORK_PARKED, "Detach parks in the pipe's close");
    CHECK(Res == RDCUCL_WAIT_CANCELLED && Step == 11, "its own sleep cancelled at once");
    CHECK(ClFhExecReady(&X) == 0, "a drain is not cut short");
    ClFhAdvance(20);
    CHECK(Resume() == RDCUCL_WORK_IDLE && St == RDCUCL_OK && Step == 12, "closed");
    CHECK(Done == 1 && DoneStatus == RDCUCL_E_CANCELLED && DoneCtx == CLFH_CTX_DEFERRED, "the transfer completed in deferred context");
    CHECK(ClFhViolations() == 1 && FakeLe.Violations == 0, "no other violation");
}

static ULONG BodyAttach(PVOID context, ULONG *not_before)
{
    (void)context;
    (void)not_before;
    RdcuClTimerAt(&Host, 0);
    (void)RdcuClSleep(&Host, 10);
    return RDCUCL_WORK_IDLE;
}

/* An Attach parked: no Deferred meanwhile (draft 0.3). */
static void TestAttachParked(void)
{
    Fresh("no Deferred beside a parked Attach", 0);
    CHECK(ClFhExecCall(&X, &Host, CLFH_ENT_ATTACH, BodyAttach, NULL, &Nb) == RDCUCL_WORK_PARKED, "parked");
    ClFhEnter(&Host, CLFH_ENT_DEFERRED);
    Expect(1, CLFH_ENT_DEFERRED, CLFH_WHY_ENTRY, "recorded");
    ClFhLeave(&Host, CLFH_ENT_DEFERRED);
    ClFhAdvance(10);
    CHECK(Resume() == RDCUCL_WORK_IDLE, "ended");
    ClFhEnter(&Host, CLFH_ENT_DEFERRED);
    ClFhLeave(&Host, CLFH_ENT_DEFERRED);
    CHECK(ClFhViolations() == 1, "then allowed");
    Fresh("a parked Attach dropped", 0);
    CHECK(ClFhExecCall(&X, &Host, CLFH_ENT_ATTACH, BodyAttach, NULL, &Nb) == RDCUCL_WORK_PARKED, "parked");
    CHECK(ClFhExecInit(&X, 0) == 1 && Host.Attaching == FALSE, "runs no more");
}

/* ---- What is refused, and what never parks ----------------------------------- */

static CLFH_EXEC *Nested;

static ULONG BodyNested(PVOID context, ULONG *not_before)
{
    ULONG nb;

    (void)context;
    (void)not_before;
    Res = ClFhExecCall(Nested, &Peer, CLFH_ENT_WORK, BodySleep0, NULL, &nb);
    return RDCUCL_WORK_IDLE;
}

static void NestedHook(RDCUCL_HOST *host, PVOID context)
{
    ULONG nb;

    (void)context;
    if (HookCalls++ == 0)
        Res = ClFhExecCall(Nested, host, CLFH_ENT_WORK, BodySleep0, NULL, &nb);
}

static ULONG BodySleep3(PVOID context, ULONG *not_before)
{
    (void)context;
    (void)not_before;
    (void)RdcuClSleep(&Host, 3);
    return RDCUCL_WORK_IDLE;
}

static ULONG BodyLocked(PVOID context, ULONG *not_before)
{
    RDCUCL_TOKEN t = RdcuClLock(&Host);

    (void)context;
    (void)not_before;
    Res = RdcuClSleep(&Host, 9);
    RdcuClUnlock(&Host, t);
    return RDCUCL_WORK_IDLE;
}

static ULONG BodyLeavesLocked(PVOID context, ULONG *not_before)
{
    (void)context;
    (void)not_before;
    (void)RdcuClLock(&Host);
    return RDCUCL_WORK_IDLE;
}

static ULONG BodyParkThenLocked(PVOID context, ULONG *not_before)
{
    (void)context;
    (void)not_before;
    (void)RdcuClSleep(&Host, 1);
    return RDCUCL_WORK_IDLE;
}

static ULONG BodyReinit(PVOID context, ULONG *not_before)
{
    (void)context;
    (void)not_before;
    Res = (ULONG)ClFhExecInit(&X, 0);
    return RDCUCL_WORK_IDLE;
}

static void SleepHook(RDCUCL_HOST *host, PVOID context)
{
    (void)context;
    host->WaitHook = (CLFH_WAIT_HOOK)0;
    (void)RdcuClSleep(host, 2);         /* the planted fault */
}

static ULONG BodyPeer(PVOID context, ULONG *not_before);
static ULONG BodyInReset(PVOID context, ULONG *not_before);

/* An entry belongs to its host as it was made when the entry began: an
   older one that is dropped or left leaves the reused host's count alone. */
static void TestGenerations(void)
{
    ULONG nb, old;

    Fresh("a host reused before the older entry is dropped", 0);
    old = Host.Generation;
    CHECK(Call(BodySleep100) == RDCUCL_WORK_PARKED, "the older entry parked");
    ClFhHostInit(&Host, Settings, 1);
    CHECK(Host.Generation != old && Host.WorkDepth == 0, "made again");
    CHECK(ClFhExecCall(&Y, &Host, CLFH_ENT_WORK, BodySleep100, NULL, &nb) == RDCUCL_WORK_PARKED, "the newer parked");
    CHECK(ClFhExecInit(&X, 0) == 1 && Host.WorkDepth == 1, "the older dropped, the newer still entered");
    CHECK(Call(BodySleep0) == RDCUCL_WORK_IDLE, "an entry beside the newer");
    Expect(1, CLFH_ENT_WORK, CLFH_WHY_ENTRY, "recorded");
    CHECK(Host.WorkDepth == 1, "and left");
    ClFhAdvance(100);
    CHECK(ClFhExecResume(&Y, &nb) == RDCUCL_WORK_PASS_DONE && Host.WorkDepth == 0, "the newer left");
    CHECK(Call(BodySleep0) == RDCUCL_WORK_IDLE && Host.WorkDepth == 0, "a clean entry after it");
    CHECK(ClFhViolations() == 1, "no other violation");

    Fresh("the newer dropped before the older", 0);
    CHECK(Call(BodySleep100) == RDCUCL_WORK_PARKED, "the older entry parked");
    ClFhHostInit(&Host, Settings, 1);
    CHECK(ClFhExecCall(&Y, &Host, CLFH_ENT_WORK, BodySleep100, NULL, &nb) == RDCUCL_WORK_PARKED, "the newer parked");
    CHECK(ClFhExecInit(&Y, 0) == 1 && Host.WorkDepth == 0, "the newer dropped");
    CHECK(ClFhExecInit(&X, 0) == 1 && Host.WorkDepth == 0, "then the older");
    Expect(0, 0, 0, "no violation");

    Fresh("the older resumed to its end beside the newer", 0);
    CHECK(Call(BodySleep100) == RDCUCL_WORK_PARKED, "the older entry parked");
    ClFhHostInit(&Host, Settings, 1);
    CHECK(ClFhExecCall(&Y, &Host, CLFH_ENT_WORK, BodySleep100, NULL, &nb) == RDCUCL_WORK_PARKED, "the newer parked");
    ClFhAdvance(40);
    CHECK(Resume() == RDCUCL_WORK_PARKED && Host.WorkDepth == 1, "the older parked again");
    ClFhAdvance(60);
    CHECK(Resume() == RDCUCL_WORK_PASS_DONE && Host.WorkDepth == 1, "the older left, the newer still entered");
    CHECK(ClFhExecResume(&Y, &nb) == RDCUCL_WORK_PASS_DONE && Host.WorkDepth == 0, "the newer left");
    Expect(0, 0, 0, "no violation");

    Fresh("the newer ended before the older is resumed", 0);
    CHECK(Call(BodySleep100) == RDCUCL_WORK_PARKED, "the older entry parked");
    ClFhHostInit(&Host, Settings, 1);
    CHECK(ClFhExecCall(&Y, &Host, CLFH_ENT_WORK, BodySleep0, NULL, &nb) == RDCUCL_WORK_IDLE && Host.WorkDepth == 0, "the newer ended");
    ClFhAdvance(100);
    CHECK(Resume() == RDCUCL_WORK_PASS_DONE && Host.WorkDepth == 0, "the older left, nothing below 0");
    Expect(0, 0, 0, "no violation");

    Fresh("an older reset dropped beside a newer one", 0);
    CHECK(Call(BodyInReset) == RDCUCL_WORK_PARKED && Host.WorkDepth == 2, "two entries deep");
    ClFhHostInit(&Host, Settings, 1);
    CHECK(ClFhExecCall(&Y, &Host, CLFH_ENT_WORK, BodyInReset, NULL, &nb) == RDCUCL_WORK_PARKED && Host.WorkDepth == 2, "two deep anew");
    CHECK(ClFhExecInit(&X, 0) == 1 && Host.WorkDepth == 2, "the newer's two kept");
    ClFhAdvance(30);
    CHECK(ClFhExecResume(&Y, &nb) == RDCUCL_WORK_IDLE && Host.WorkDepth == 0, "and left");
    Expect(0, 0, 0, "no violation");

    Fresh("a host made again across a reset of the fake", 0);
    old = Host.Generation;
    ClFhReset();
    ClFhHostInit(&Host, Settings, 1);
    CHECK(Host.Generation != old && Host.Generation != Peer.Generation, "a generation never used before");

    Fresh("a deferred entry left after its host was made again", 0);
    ClFhEnter(&Host, CLFH_ENT_DEFERRED);
    ClFhHostInit(&Host, Settings, 1);
    ClFhLeave(&Host, CLFH_ENT_DEFERRED);
    CHECK(Host.DeferredDepth == 0 && ClFhContext() == CLFH_CTX_NONE, "nothing below 0");
    ClFhEnter(&Host, CLFH_ENT_WORK);
    ClFhHostInit(&Host, Settings, 1);
    ClFhEnter(&Host, CLFH_ENT_DEFERRED);
    ClFhLeave(&Host, CLFH_ENT_DEFERRED);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    CHECK(Host.DeferredDepth == 0 && Host.WorkDepth == 0, "nor with entries of both");
    Expect(0, 0, 0, "no violation");
}

static void TestRefused(void)
{
    RDCUCL_TOKEN t;

    Fresh("an executor serves one sequence at a time", 0);
    CHECK(Call(BodySleep100) == RDCUCL_WORK_PARKED, "parked");
    CHECK(ClFhExecCall(&X, &Peer, CLFH_ENT_WORK, BodySleep0, NULL, &Nb) == CLFH_EXEC_REFUSED, "a peer's entry refused");
    Expect(1, CLFH_ENT_WORK, CLFH_WHY_ENTRY, "recorded");
    CHECK(Step == 1 && Res == 99, "not run");
    ClFhEnter(&Host, CLFH_ENT_WORK);
    Expect(2, CLFH_ENT_WORK, CLFH_WHY_ENTRY, "the parked instance's entry entered beside it");
    ClFhLeave(&Host, CLFH_ENT_WORK);
    ClFhEnter(&Host, CLFH_ENT_DEFERRED);
    CHECK(Resume() == CLFH_EXEC_REFUSED, "a resume inside the deferred entry");
    Expect(3, CLFH_ENT_WORK, CLFH_WHY_ENTRY, "recorded");
    t = RdcuClLock(&Peer);
    ClFhSetContext(CLFH_CTX_NONE);
    CHECK(Resume() == CLFH_EXEC_REFUSED, "a resume with a lock held");
    Expect(4, CLFH_ENT_WORK, CLFH_WHY_ENTRY, "recorded");
    ClFhSetContext(CLFH_CTX_DEFERRED);
    RdcuClUnlock(&Peer, t);
    ClFhLeave(&Host, CLFH_ENT_DEFERRED);
    ClFhAdvance(100);
    CHECK(Resume() == RDCUCL_WORK_PASS_DONE, "the sequence unharmed");
    CHECK(Resume() == CLFH_EXEC_REFUSED, "a resume with nothing parked");
    Expect(5, CLFH_ENT_WORK, CLFH_WHY_ENTRY, "recorded");

    Fresh("entries a host does not enter so", 0);
    CHECK(ClFhExecCall(&X, &Host, CLFH_ENT_DEFERRED, BodySleep0, NULL, &Nb) == CLFH_EXEC_REFUSED, "Deferred");
    CHECK(ClFhExecCall(&X, &Host, CLFH_ENT_RESET_BEGIN, BodySleep0, NULL, &Nb) == CLFH_EXEC_REFUSED, "ResetBegin");
    CHECK(ClFhExecCall(&X, &Host, CLFH_ENT_RESET_RESTORE, BodySleep0, NULL, &Nb) == CLFH_EXEC_REFUSED, "ResetRestore");
    CHECK(ClFhExecCall(&X, &Host, CLFH_ENT_RESET_END, BodySleep0, NULL, &Nb) == CLFH_EXEC_REFUSED, "ResetEnd");
    CHECK(ClFhExecCall(&X, &Host, CLFH_ENT_DEV_RESET, BodySleep0, NULL, &Nb) == CLFH_EXEC_REFUSED, "RdcuClDevReset");
    CHECK(ClFhExecCall(&X, &Host, 99, BodySleep0, NULL, &Nb) == CLFH_EXEC_REFUSED, "no such entry");
    CHECK(ClFhExecCall(&X, NULL, CLFH_ENT_WORK, BodySleep0, NULL, &Nb) == CLFH_EXEC_REFUSED, "no instance");
    CHECK(ClFhViolations() == 7, "each recorded");
    CHECK(ClFhExecCall(&X, &Host, CLFH_ENT_ATTACH, BodySleep0, NULL, &Nb) == RDCUCL_WORK_IDLE, "Attach");
    CHECK(ClFhExecCall(&X, &Host, CLFH_ENT_SUSPEND, BodySleep0, NULL, &Nb) == RDCUCL_WORK_IDLE, "Suspend");
    CHECK(ClFhExecCall(&X, &Host, CLFH_ENT_RESUME, BodySleep0, NULL, &Nb) == RDCUCL_WORK_IDLE, "Resume");
    CHECK(ClFhViolations() == 7, "no more");

    Fresh("a call from inside an entry", 0);
    Nested = &X;
    CHECK(Call(BodyNested) == RDCUCL_WORK_IDLE && Res == CLFH_EXEC_REFUSED, "the running executor");
    Nested = &Y;
    CHECK(Call(BodyNested) == RDCUCL_WORK_IDLE && Res == CLFH_EXEC_REFUSED, "another one");
    CHECK(ClFhViolations() == 2, "recorded");
    Fresh("a call from the deferred entry inside a wait", 10);
    Nested = &Y;
    Host.WaitHook = NestedHook;
    CHECK(Call(BodySleep3) == RDCUCL_WORK_IDLE && Res == CLFH_EXEC_REFUSED, "refused");
    Expect(1, CLFH_ENT_WORK, CLFH_WHY_ENTRY, "recorded");

    Fresh("a wait with the lock held never parks", 0);
    CHECK(Call(BodyLocked) == RDCUCL_WORK_IDLE && X.Parks == 0, "served inline");
    CHECK(Res == RDCUCL_WAIT_ELAPSED && X.CallMsMax == 9, "9 ms");
    Expect(1, CLFH_SVC_SLEEP, CLFH_WHY_LOCK_HELD, "and recorded");
    Fresh("a wait in the deferred entry never parks", 1);
    Host.WaitHook = SleepHook;
    CHECK(Call(BodySleep3) == RDCUCL_WORK_IDLE && X.Parks == 0, "nothing parked");
    CHECK(X.CallMsMax == 3, "the planted wait served inline");
    Expect(1, CLFH_SVC_SLEEP, CLFH_WHY_CONTEXT, "and recorded");
    Fresh("an entry that ends with the lock held", 0);
    (void)Call(BodyLeavesLocked);
    Expect(1, CLFH_ENT_WORK, CLFH_WHY_LOCK_HELD, "recorded");
    Fresh("a wait off every executor never parks", 0);
    ClFhEnter(&Host, CLFH_ENT_WORK);
    CHECK(RdcuClSleep(&Host, 5) == RDCUCL_WAIT_ELAPSED && RdcuClClockMs() == 5, "inline");
    FakeLe.OpWait = 4;
    CHECK(RdcuClIfSelect(FakeLeDev(), 0, 0) == RDCUCL_OK && RdcuClClockMs() == 9, "an operation's too");
    ClFhLeave(&Host, CLFH_ENT_WORK);
    Expect(0, 0, 0, "no violation");

    Fresh("a reset of the fake drops what is parked", 0);
    CHECK(Call(BodySleep100) == RDCUCL_WORK_PARKED, "parked");
    ClFhReset();
    CHECK(X.State == CLFH_EXEC_IDLE && X.Stack == NULL, "dropped");
    CHECK(ClFhExecCall(&X, &Host, CLFH_ENT_WORK, BodySleep0, NULL, &Nb) == CLFH_EXEC_REFUSED, "an executor not initialized");
    Fresh("an executor made again drops what is parked", 0);
    CHECK(Call(BodySleep100) == RDCUCL_WORK_PARKED, "parked");
    ClFhReset();
    ClFhHostInit(&Host, Settings, 1);
    CHECK(ClFhExecInit(&X, 0) == 1, "made");
    CHECK(Call(BodyParkThenLocked) == RDCUCL_WORK_PARKED, "and used");
    CHECK(ClFhExecInit(&X, 0) == 1 && X.State == CLFH_EXEC_IDLE, "made again while parked");
    CHECK(Host.WorkDepth == 0, "the dropped entry entered no more");
    CHECK(Call(BodySleep0) == RDCUCL_WORK_IDLE && Res == RDCUCL_WAIT_ELAPSED, "a clean entry after it");
    CHECK(Host.WorkDepth == 0, "and left");
    Expect(0, 0, 0, "no violation");
    Fresh("an executor made again inside a parked reset", 0);
    CHECK(ClFhExecCall(&Y, &Peer, CLFH_ENT_WORK, BodyPeer, NULL, &Nb) == RDCUCL_WORK_PARKED, "another parked");
    CHECK(Call(BodyInReset) == RDCUCL_WORK_PARKED && Host.WorkDepth == 2, "two entries deep");
    CHECK(ClFhExecInit(&X, 0) == 1 && Host.WorkDepth == 0, "both dropped");
    CHECK(Peer.WorkDepth == 1, "the other executor's kept");
    ClFhAdvance(30);
    CHECK(ClFhExecResume(&Y, &Nb) == RDCUCL_WORK_IDLE && Peer.WorkDepth == 0, "and ended");
    CHECK(Call(BodyInReset) == RDCUCL_WORK_PARKED, "a reset begun anew");
    ClFhAdvance(30);
    CHECK(Resume() == RDCUCL_WORK_IDLE && Host.WorkDepth == 0, "and ended");
    Expect(0, 0, 0, "no violation");
    Fresh("an executor made again after its hosts were", 0);
    CHECK(Call(BodySleep100) == RDCUCL_WORK_PARKED, "parked");
    ClFhHostInit(&Host, Settings, 1);
    CHECK(ClFhExecInit(&X, 0) == 1 && Host.WorkDepth == 0, "nothing undone twice");
    CHECK(Call(BodySleep0) == RDCUCL_WORK_IDLE && Host.WorkDepth == 0, "a clean entry after it");
    Expect(0, 0, 0, "no violation");
    TestGenerations();
    Fresh("an executor made again from its own entry", 0);
    CHECK(Call(BodyReinit) == RDCUCL_WORK_IDLE && Res == 0, "refused");
    Expect(1, CLFH_ENT_WORK, CLFH_WHY_ENTRY, "recorded");
}

/* ---- Two executors --------------------------------------------------------- */

static ULONG BodyPeer(PVOID context, ULONG *not_before)
{
    (void)context;
    (void)not_before;
    Res = RdcuClSleep(&Peer, 10);
    CHECK(ClFhContext() == CLFH_CTX_WORK, "work context after the wait");
    return RDCUCL_WORK_IDLE;
}

static ULONG BodyInReset(PVOID context, ULONG *not_before)
{
    (void)context;
    (void)not_before;
    CHECK(ClFhDevResetBegin(&Host) == 1, "begun");
    ClFhEnter(&Host, CLFH_ENT_RESET_BEGIN);
    Res = RdcuClSleep(&Host, 30);
    ClFhLeave(&Host, CLFH_ENT_RESET_BEGIN);
    ClFhDevResetEnd(&Host);
    return RDCUCL_WORK_IDLE;
}

static ULONG BodyPeerReset(PVOID context, ULONG *not_before)
{
    (void)context;
    (void)not_before;
    Step = ClFhDevResetBegin(&Peer);
    ClFhDevResetEnd(&Peer);
    return RDCUCL_WORK_IDLE;
}

/* A reset parked in the asker's ResetBegin, the peer's entries after it
   (record 0002, section 11; roadmap question 1033). */
static ULONG BodyInResetPeer(PVOID context, ULONG *not_before)
{
    (void)context;
    (void)not_before;
    CHECK(ClFhDevResetBegin(&Host) == 1, "begun");
    ClFhEnter(&Host, CLFH_ENT_RESET_BEGIN);
    Res = RdcuClSleep(&Host, 30);
    ClFhLeave(&Host, CLFH_ENT_RESET_BEGIN);
    ClFhEnter(&Peer, CLFH_ENT_RESET_BEGIN);
    ClFhLeave(&Peer, CLFH_ENT_RESET_BEGIN);
    ClFhEnter(&Peer, CLFH_ENT_RESET_END);
    ClFhLeave(&Peer, CLFH_ENT_RESET_END);
    ClFhDevResetEnd(&Host);
    return RDCUCL_WORK_IDLE;
}

static ULONG BodyPeerBegin(PVOID context, ULONG *not_before)
{
    (void)context;
    (void)not_before;
    CHECK(ClFhDevResetBegin(&Host) == 1, "begun");
    ClFhEnter(&Peer, CLFH_ENT_RESET_BEGIN);
    ClFhLeave(&Peer, CLFH_ENT_RESET_BEGIN);
    ClFhDevResetEnd(&Host);
    return RDCUCL_WORK_IDLE;
}

/* Another reset, on another executor, with its asker's detach begun
   inside it while the first is parked. */
static ULONG BodyPeerDetachInReset(PVOID context, ULONG *not_before)
{
    (void)context;
    (void)not_before;
    Step = ClFhDevResetBegin(&Peer);
    ClFhDetachBegin(&Peer);
    ClFhEnter(&Peer, CLFH_ENT_RESET_BEGIN);
    ClFhLeave(&Peer, CLFH_ENT_RESET_BEGIN);
    ClFhEnter(&Peer, CLFH_ENT_RESET_END);
    ClFhLeave(&Peer, CLFH_ENT_RESET_END);
    ClFhDevResetEnd(&Peer);
    return RDCUCL_WORK_IDLE;
}

static void TestTwo(void)
{
    ULONG nb;

    Fresh("two executors parked", 0);
    CHECK(Call(BodySleep100) == RDCUCL_WORK_PARKED, "one");
    CHECK(ClFhExecCall(&Y, &Peer, CLFH_ENT_WORK, BodyPeer, NULL, &nb) == RDCUCL_WORK_PARKED && nb == 10, "the other");
    CHECK(Host.WorkDepth == 1 && Peer.WorkDepth == 1, "both entered");
    ClFhAdvance(100);
    CHECK(Resume() == RDCUCL_WORK_PASS_DONE && Host.WorkDepth == 0, "the first goes on first");
    CHECK(Peer.WorkDepth == 1, "the other still parked");
    CHECK(ClFhExecResume(&Y, &nb) == RDCUCL_WORK_IDLE && Peer.WorkDepth == 0, "then it");
    Expect(0, 0, 0, "no violation, no leave out of order");

    Fresh("a reset parked on one, another begun on the other", 0);
    CHECK(Call(BodyInReset) == RDCUCL_WORK_PARKED && Nb == 30, "parked inside ResetBegin");
    CHECK(Host.WorkDepth == 2, "two entries deep");
    ClFhEnter(&Peer, CLFH_ENT_RESET_BEGIN);
    Expect(1, CLFH_ENT_RESET_BEGIN, CLFH_WHY_ENTRY, "the parked reset does not cover an entry outside it");
    ClFhLeave(&Peer, CLFH_ENT_RESET_BEGIN);
    CHECK(ClFhExecCall(&Y, &Peer, CLFH_ENT_WORK, BodyPeerReset, NULL, &nb) == RDCUCL_WORK_IDLE && Step == 1, "its own reset");
    ClFhAdvance(30);
    CHECK(Resume() == RDCUCL_WORK_IDLE && Res == RDCUCL_WAIT_ELAPSED && Host.WorkDepth == 0, "ended");
    CHECK(ClFhViolations() == 1, "no other violation");

    Fresh("a peer's detach begun outside a parked reset", 0);
    CHECK(Call(BodyInResetPeer) == RDCUCL_WORK_PARKED && Nb == 30, "parked inside the asker's ResetBegin");
    ClFhDetachBegin(&Peer);
    CHECK(Peer.CancelledAt != 0, "the parked reset taken as under way");
    ClFhAdvance(30);
    CHECK(Resume() == RDCUCL_WORK_IDLE && Host.WorkDepth == 0, "ended");
    Expect(0, 0, 0, "the peer's ResetBegin and ResetEnd of that reset allowed");
    CHECK(Call(BodyPeerBegin) == RDCUCL_WORK_IDLE, "a later reset");
    Expect(1, CLFH_ENT_RESET_BEGIN, CLFH_WHY_ENTRY, "its ResetBegin in the later reset recorded");

    Fresh("a detach begun inside one reset while another is parked", 0);
    CHECK(Call(BodyInResetPeer) == RDCUCL_WORK_PARKED && Nb == 30, "one parked inside the asker's ResetBegin");
    CHECK(ClFhExecCall(&Y, &Peer, CLFH_ENT_WORK, BodyPeerDetachInReset, NULL, &nb) == RDCUCL_WORK_IDLE && Step == 1,
          "another begun and ended, the peer's detach begun inside it");
    Expect(0, 0, 0, "that reset's entries of the peer allowed");
    ClFhAdvance(30);
    CHECK(Resume() == RDCUCL_WORK_IDLE && Host.WorkDepth == 0, "the parked one ended");
    Expect(0, 0, 0, "the parked reset's entries of the peer allowed too");
    CHECK(Call(BodyPeerBegin) == RDCUCL_WORK_IDLE, "a later reset");
    Expect(1, CLFH_ENT_RESET_BEGIN, CLFH_WHY_ENTRY, "its ResetBegin in the later reset recorded");

    Fresh("a Detach beside a reset parked on another executor", 0);
    CHECK(Call(BodyInReset) == RDCUCL_WORK_PARKED && Nb == 30, "parked inside ResetBegin");
    ClFhEnter(&Peer, CLFH_ENT_DETACH);
    Expect(1, CLFH_ENT_DETACH, CLFH_WHY_ENTRY, "its Detach beside the parked reset recorded");
    ClFhLeave(&Peer, CLFH_ENT_DETACH);
    ClFhAdvance(30);
    CHECK(Resume() == RDCUCL_WORK_IDLE && Host.WorkDepth == 0, "ended");
}

/* ---- The device reset over both fakes ------------------------------------------ */

static char Seen[32];

static void See(const char *s)
{
    strcat(Seen, s);
}

static void ResetBegin(PVOID context)
{
    (void)context;
    ClFhEnter(&Host, CLFH_ENT_RESET_BEGIN);
    See("b");
    Res = RdcuClSleep(&Host, 5);
    See("B");
    CHECK(RdcuClDevReset(FakeLeDev(), RDCUCL_RESET_PORT) == RDCUCL_E_BUSY, "a reset asked inside a reset");
    ClFhLeave(&Host, CLFH_ENT_RESET_BEGIN);
}

static RDCUCL_STATUS ResetRestore(PVOID context)
{
    RDCUCL_STATUS st;

    (void)context;
    ClFhEnter(&Host, CLFH_ENT_RESET_RESTORE);
    See("r");
    st = RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_IN, &Caps, &In);
    See("R");
    ClFhLeave(&Host, CLFH_ENT_RESET_RESTORE);
    return st;
}

static void ResetEnd(PVOID context, RDCUCL_STATUS result)
{
    (void)context;
    (void)result;
    ClFhEnter(&Host, CLFH_ENT_RESET_END);
    See("e");
    (void)RdcuClSleep(&Host, 2);
    See("E");
    ClFhLeave(&Host, CLFH_ENT_RESET_END);
}

static ULONG BodyDevReset(PVOID context, ULONG *not_before)
{
    (void)context;
    (void)not_before;
    CHECK(ClFhDevResetBegin(&Host) == 1, "begun");
    St = RdcuClDevReset(FakeLeDev(), RDCUCL_RESET_PORT);
    ClFhDevResetEnd(&Host);
    return RDCUCL_WORK_IDLE;
}

/* A submit from the instance's deferred entry while its work is parked. */
static RDCUCL_STATUS DeferredSubmit(RDCUCL_XFER *x, RDCUCL_PIPE *pipe)
{
    RDCUCL_STATUS st;

    ClFhEnter(&Host, CLFH_ENT_DEFERRED);
    Fill(x, pipe);
    st = RdcuClXferSubmit(x);
    ClFhLeave(&Host, CLFH_ENT_DEFERRED);
    return st;
}

static void TestDevReset(void)
{
    Fresh("a device reset whose entries and waits park", 0);
    OpenPipes();
    Seen[0] = '\0';
    FakeLe.OpWait = 20;
    FakeLe.ResetBegin = ResetBegin;
    FakeLe.ResetRestore = ResetRestore;
    FakeLe.ResetEnd = ResetEnd;
    CHECK(DeferredSubmit(&Xa, In) == RDCUCL_OK, "a transfer in flight");
    CHECK(Call(BodyDevReset) == RDCUCL_WORK_PARKED && strcmp(Seen, "b") == 0, "parked in ResetBegin");
    CHECK(DeferredSubmit(&Xb, In) == RDCUCL_E_REFUSED, "the gate holds while parked");
    ClFhAdvance(5);
    CHECK(Resume() == RDCUCL_WORK_PARKED && strcmp(Seen, "bB") == 0, "parked in the port reset");
    CHECK(Done == 0 && FakeLe.DevResets == 0, "not drained, the port not reset yet");
    ClFhAdvance(20);
    CHECK(Resume() == RDCUCL_WORK_PARKED && strcmp(Seen, "bBr") == 0, "parked in ResetRestore's open");
    CHECK(Done == 1 && DoneStatus == RDCUCL_E_CANCELLED && DoneCtx == CLFH_CTX_DEFERRED, "drained, in deferred context");
    CHECK(FakeLe.DevResets == 1, "the port reset");
    CHECK(Host.WorkDepth == 2, "nested in the work entry");
    ClFhAdvance(20);
    CHECK(Resume() == RDCUCL_WORK_PARKED && strcmp(Seen, "bBrRe") == 0, "parked in ResetEnd");
    CHECK(DeferredSubmit(&Xb, In) == RDCUCL_OK, "the gate lifted");
    ClFhAdvance(2);
    CHECK(Resume() == RDCUCL_WORK_IDLE && strcmp(Seen, "bBrReE") == 0, "ended");
    CHECK(St == RDCUCL_OK && X.Parks == 4, "four parks on the caller's stack");
    CHECK(Host.WorkDepth == 0, "left");
    Expect(0, 0, 0, "no violation of the host");
    CHECK(FakeLe.Violations == 0, "none of the lower edge");
}

/* ---- Each operation that may wait ----------------------------------------------- */

static int OpWanted;
static RDCUCL_PIPE *Set[1];
static ULONG Bytes;
static RDCUCL_STREAMS Answer;

static ULONG BodyOp(PVOID context, ULONG *not_before)
{
    (void)context;
    (void)not_before;
    switch (OpWanted) {
    case 0: St = RdcuClDevControl(FakeLeDev(), SetupIn, Buf, 8, 100, &Bytes); break;
    case 1: St = RdcuClIfSelect(FakeLeDev(), 0, 0); break;
    case 2: St = RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_OUT, &Caps, &Out); break;
    case 3: St = RdcuClPipeClose(In); break;
    case 4: St = RdcuClPipeCancel(In); break;
    case 5: St = RdcuClPipeReset(In); break;
    case 6: St = RdcuClDevReset(FakeLeDev(), RDCUCL_RESET_CYCLE); break;
    case 9: St = RdcuClDevReset(FakeLeDev(), RDCUCL_RESET_PORT); break;
    case 7: St = RdcuClStreamsOpen(Set, 1, 4, 0, &Answer); break;
    default: St = RdcuClStreamsClose(Set, 1); break;
    }
    Step = 1;
    return RDCUCL_WORK_IDLE;
}

static void PrepareOp(int op, const char *name)
{
    ULONG id = 0;

    Fresh(name, 0);
    OpWanted = op;
    Bytes = 99;
    memset(&Answer, 0, sizeof(Answer));
    ClFhSetContext(CLFH_CTX_WORK);
    if (op >= 7) {
        CHECK(RdcuClIfSelect(FakeLeDev(), 0, 1) == RDCUCL_OK, "the UAS alternate");
        CHECK(RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_UAS_IN, &Caps, &In) == RDCUCL_OK, "a stream pipe");
        Set[0] = In;
        if (op == 8) {
            CHECK(RdcuClStreamsOpen(Set, 1, 4, 0, &Answer) == RDCUCL_OK, "streams open");
            id = 2;
        }
    } else if (op >= 3 || op == 1) {
        CHECK(RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_IN, &Caps, &In) == RDCUCL_OK, "a pipe");
    }
    if (In != NULL && op != 7) {
        Fill(&Xa, In);
        Xa.StreamId = id;
        CHECK(RdcuClXferSubmit(&Xa) == RDCUCL_OK, "a transfer in flight");
    }
    ClFhSetContext(CLFH_CTX_NONE);
    FakeLe.OpWait = 20;
    FakeLe.ControlDelay = 20;
}

static void TestOps(void)
{
    static const char *const names[9] = {
        "RdcuClDevControl parks", "RdcuClIfSelect parks", "RdcuClPipeOpen parks",
        "RdcuClPipeClose parks", "RdcuClPipeCancel parks", "RdcuClPipeReset parks",
        "RdcuClDevReset's cycle parks", "RdcuClStreamsOpen parks", "RdcuClStreamsClose parks"
    };
    int op, drains;

    for (op = 0; op < 9; op++) {
        PrepareOp(op, names[op]);
        drains = op == 1 || (op >= 3 && op <= 6) || op == 8;
        CHECK(Call(BodyOp) == RDCUCL_WORK_PARKED && Nb == 20 && Step == 0, "parked inside it");
        CHECK(Done == 0, "its drain not run yet");
        if (drains) {
            CHECK(DeferredSubmit(&Xb, In) == RDCUCL_E_REFUSED, "a submit while its drain is parked");
            CHECK(Done == 0, "with no completion");
        }
        ClFhAdvance(20);
        CHECK(Resume() == RDCUCL_WORK_IDLE && Step == 1 && X.Parks == 1, "ended");
        CHECK(St == RDCUCL_OK, "OK");
        if (drains)
            CHECK(Done == 1 && DoneStatus == RDCUCL_E_CANCELLED && DoneCtx == CLFH_CTX_DEFERRED, "its transfer completed");
        Expect(0, 0, 0, "no violation of the host");
        CHECK(FakeLe.Violations == 0, "none of the lower edge");
        CHECK(X.StretchMax == 1, "one call between two parks");
    }

    /* A transfer that ends by itself while the drain is parked keeps its
       status. */
    PrepareOp(4, "a transfer completed while the cancel is parked");
    CHECK(Call(BodyOp) == RDCUCL_WORK_PARKED, "parked");
    CHECK(FakeLeComplete(In, RDCUCL_OK, 64) == TRUE, "completed");
    CHECK(Done == 1 && DoneStatus == RDCUCL_OK && DoneCtx == CLFH_CTX_DEFERRED, "its own status");
    CHECK(ClFhContext() == CLFH_CTX_NONE, "the host's context back");
    ClFhAdvance(20);
    CHECK(Resume() == RDCUCL_WORK_IDLE && St == RDCUCL_OK && Done == 1, "nothing left to cancel");
    CHECK(DeferredSubmit(&Xb, In) == RDCUCL_OK, "the pipe accepts again");

    /* The control transfer's other ends. */
    PrepareOp(0, "a control transfer that times out parked");
    FakeLe.ControlDelay = 500;
    CHECK(Call(BodyOp) == RDCUCL_WORK_PARKED && Nb == 100, "until its timeout");
    ClFhAdvance(100);
    CHECK(Resume() == RDCUCL_WORK_IDLE && St == RDCUCL_E_TIMEOUT && Bytes == 0, "timed out");
    PrepareOp(0, "a device that leaves while its control transfer is parked");
    CHECK(Call(BodyOp) == RDCUCL_WORK_PARKED, "parked");
    FakeLe.Dev.Gone = TRUE;
    ClFhAdvance(20);
    CHECK(Resume() == RDCUCL_WORK_IDLE && St == RDCUCL_E_GONE && Bytes == 0, "gone");
    /* The detach cuts short what holds nothing (record 0002, section 7,
       choice 3); a drain runs to its end. */
    for (op = 0; op < 9; op++) {
        PrepareOp(op, "an operation of an instance being detached");
        CHECK(Call(BodyOp) == RDCUCL_WORK_PARKED, "parked");
        Host.Cancelled = TRUE;
        if (op == 0 || op == 2 || op == 7) {
            CHECK(ClFhExecReady(&X) == 1, "a reason to resume");
            CHECK(Resume() == RDCUCL_WORK_IDLE && St == RDCUCL_E_CANCELLED, "cancelled at once");
        } else {
            CHECK(ClFhExecReady(&X) == 0, "none");
            CHECK(Resume() == RDCUCL_WORK_PARKED && Done == 0, "parked to its end");
            ClFhAdvance(20);
            CHECK(Resume() == RDCUCL_WORK_IDLE && St == RDCUCL_OK && Done == 1, "run");
        }
        CHECK(op != 2 || Out == NULL, "no pipe opened");
        CHECK(op != 7 || In->Streams == 0, "no stream opened");
    }
    PrepareOp(7, "a submit while the streams open is parked");
    CHECK(Call(BodyOp) == RDCUCL_WORK_PARKED, "parked");
    CHECK(DeferredSubmit(&Xb, In) == RDCUCL_OK, "the pipe has no streams yet");
    ClFhAdvance(20);
    CHECK(Resume() == RDCUCL_WORK_IDLE && St == RDCUCL_E_PARAM && In->Streams == 0, "the open refused");
}

/* ---- The services that may wait, and what a stretch holds ------------------------ */

static ULONG BodyServices(PVOID context, ULONG *not_before)
{
    ULONG dev, v;
    PVOID p;

    (void)context;
    (void)not_before;
    Step = 1;
    p = RdcuClDmaAlloc(&Host, 64, 16, &dev);
    Step = 2;
    St = RdcuClConfigGet(&Host, 0, &v);
    Step = 3;
    CHECK(p != NULL && St == RDCUCL_OK && v == 10, "answered");
    (void)RdcuClClockMs();
    (void)RdcuClClockMs();
    RdcuClDmaFree(&Host, p, 64);
    Step = 4;
    return RDCUCL_WORK_IDLE;
}

static void TestServices(void)
{
    Fresh("the services that may wait", 0);
    X.ServiceWaitMs = 3;
    CHECK(Call(BodyServices) == RDCUCL_WORK_PARKED && Step == 1 && Nb == 3, "RdcuClDmaAlloc parks");
    Host.Cancelled = TRUE;
    CHECK(ClFhExecReady(&X) == 0, "not ended by the detach");
    CHECK(Resume() == RDCUCL_WORK_PARKED && Step == 1, "nor cut short");
    Host.Cancelled = FALSE;
    ClFhAdvance(3);
    CHECK(Resume() == RDCUCL_WORK_PARKED && Step == 2 && Nb == 6, "RdcuClConfigGet parks");
    ClFhAdvance(3);
    CHECK(Resume() == RDCUCL_WORK_PARKED && Step == 3 && Nb == 9, "RdcuClDmaFree parks");
    CHECK(ClFhDmaLive == 1, "not freed before");
    ClFhAdvance(3);
    CHECK(Resume() == RDCUCL_WORK_IDLE && Step == 4 && ClFhDmaLive == 0, "ended");
    CHECK(X.Parks == 4 && X.Calls == 5 && X.StretchMax == 3, "three services in the longest stretch");
    Expect(0, 0, 0, "no violation");
}

/* ---- Whose wait an operation's is -------------------------------------------- */

static int PeerHookCalls;

/* A peer's reset entry that sleeps, nested in the initiator's work entry. */
static ULONG BodyDeep(PVOID context, ULONG *not_before)
{
    (void)context;
    (void)not_before;
    CHECK(ClFhDevResetBegin(&Host) == 1, "begun");
    ClFhEnter(&Peer, CLFH_ENT_RESET_BEGIN);
    (void)RdcuClSleep(&Peer, 10);
    ClFhLeave(&Peer, CLFH_ENT_RESET_BEGIN);
    ClFhDevResetEnd(&Host);
    return RDCUCL_WORK_IDLE;
}

static void PeerHook(RDCUCL_HOST *host, PVOID context)
{
    (void)context;
    CHECK(host == &Peer, "the peer's own hook");
    PeerHookCalls++;
}

/* The initiating instance's work entry with a peer's reset entry nested in
   it, the operation of BodyOp called there, then one of its own after. */
static ULONG BodyPeerOp(PVOID context, ULONG *not_before)
{
    (void)not_before;
    CHECK(ClFhDevResetBegin(&Host) == 1, "begun");
    ClFhEnter(&Peer, CLFH_ENT_RESET_RESTORE);
    (void)BodyOp(NULL, not_before);
    ClFhLeave(&Peer, CLFH_ENT_RESET_RESTORE);
    ClFhDevResetEnd(&Host);
    Step = 2;
    if (context != NULL)
        Res = (ULONG)RdcuClIfSelect(FakeLeDev(), 0, 0);
    return RDCUCL_WORK_IDLE;
}

static void TestWhose(void)
{
    static const int ops[3] = { 0, 2, 7 };
    int i;

    for (i = 0; i < 3; i++) {
        PrepareOp(ops[i], "an operation parked in a peer's reset entry");
        CHECK(Call(BodyPeerOp) == RDCUCL_WORK_PARKED, "parked");
        Host.Cancelled = TRUE;
        CHECK(ClFhExecReady(&X) == 0, "not ended by the initiator's detach");
        CHECK(Resume() == RDCUCL_WORK_PARKED && Step == 0, "parked again");
        Peer.Cancelled = TRUE;
        CHECK(ClFhExecReady(&X) == 1, "a reason to resume: the peer's detach");
        CHECK(Resume() == RDCUCL_WORK_IDLE && St == RDCUCL_E_CANCELLED, "cut short by it");
        Expect(0, 0, 0, "no violation");
    }
    PrepareOp(0, "an operation inline in a peer's reset entry");
    X.BudgetMs = 100;
    Host.WaitHook = Hook;
    Peer.WaitHook = PeerHook;
    PeerHookCalls = 0;
    CHECK(Call(BodyPeerOp) == RDCUCL_WORK_IDLE && St == RDCUCL_OK, "inline");
    CHECK(PeerHookCalls == 20 && HookCalls == 0, "the peer's deferred entry run inside it");
    PrepareOp(0, "the initiator's own operation after it");
    X.BudgetMs = 100;
    Host.WaitHook = Hook;
    Peer.WaitHook = PeerHook;
    PeerHookCalls = 0;
    CHECK(ClFhExecCall(&X, &Host, CLFH_ENT_WORK, BodyPeerOp, &Ev, &Nb) == RDCUCL_WORK_IDLE && Res == 0, "inline");
    CHECK(PeerHookCalls == 20 && HookCalls == 20, "each its own");
    Expect(0, 0, 0, "no violation");

    PrepareOp(0, "an operation in an entry off every executor");
    Host.WaitHook = Hook;
    Peer.WaitHook = PeerHook;
    PeerHookCalls = 0;
    ClFhEnter(&Host, CLFH_ENT_WORK);
    (void)BodyOp(NULL, &Nb);
    CHECK(St == RDCUCL_OK && HookCalls == 20 && RdcuClClockMs() == 20, "its instance's hook");
    CHECK(ClFhDevResetBegin(&Host) == 1, "a reset");
    ClFhEnter(&Peer, CLFH_ENT_RESET_RESTORE);
    FakeLe.ControlDelay = 20;
    (void)BodyOp(NULL, &Nb);
    CHECK(St == RDCUCL_OK && PeerHookCalls == 20 && HookCalls == 20, "a peer's in its reset entry");
    Host.Cancelled = TRUE;
    FakeLe.ControlDelay = 20;
    (void)BodyOp(NULL, &Nb);
    CHECK(St == RDCUCL_OK, "not cut by the initiator's detach");
    Peer.Cancelled = TRUE;
    FakeLe.ControlDelay = 20;
    (void)BodyOp(NULL, &Nb);
    CHECK(St == RDCUCL_E_CANCELLED, "cut by the peer's");
    ClFhLeave(&Peer, CLFH_ENT_RESET_RESTORE);
    ClFhDevResetEnd(&Host);
    FakeLe.ControlDelay = 20;
    (void)BodyOp(NULL, &Nb);
    CHECK(St == RDCUCL_E_CANCELLED, "and the entry's own by its instance's");
    ClFhLeave(&Host, CLFH_ENT_WORK);
    Expect(0, 0, 0, "no violation");
    PrepareOp(0, "an operation in no entry");
    Host.Cancelled = TRUE;
    ClFhSetContext(CLFH_CTX_WORK);
    (void)BodyOp(NULL, &Nb);
    CHECK(St == RDCUCL_OK && RdcuClClockMs() == 20, "no instance's: the clock alone");
}

/* A device that leaves while an operation is parked. */
static void TestGone(void)
{
    static const int ops[6] = { 0, 1, 2, 5, 7, 9 };
    int i, op;

    for (i = 0; i < 6; i++) {
        op = ops[i];
        PrepareOp(op == 9 ? 6 : op, "a device that leaves while an operation is parked");
        OpWanted = op;
        CHECK(Call(BodyOp) == RDCUCL_WORK_PARKED, "parked");
        FakeLe.Dev.Gone = TRUE;
        ClFhAdvance(20);
        CHECK(Resume() == RDCUCL_WORK_IDLE && St == RDCUCL_E_GONE, "gone");
        CHECK(op != 2 || Out == NULL, "no pipe opened");
        CHECK(op != 7 || (In->Streams == 0 && Answer.Granted == 0), "no stream opened");
        CHECK(op != 1 || (FakeLe.Dev.Selected[0] == FALSE && !FakeLe.Pipes[0].InUse), "nothing selected, its pipes closed");
        CHECK(FakeLe.PipeResets == 0 && FakeLe.DevResets == 0, "nothing sent");
        if (op == 1 || op == 5 || op == 9)
            CHECK(Done == 1 && DoneStatus == RDCUCL_E_CANCELLED, "its drain run");
        Expect(0, 0, 0, "no violation");
    }
    /* Gone before the call. */
    for (i = 2; i < 5; i++) {
        PrepareOp(ops[i], "an operation of a device that is gone");
        FakeLe.Dev.Gone = TRUE;
        if (ops[i] != 5) {
            CHECK(Call(BodyOp) == RDCUCL_WORK_IDLE && St == RDCUCL_E_GONE, "gone, with no wait");
        }
        CHECK(Out == NULL && X.Parks == 0, "nothing done");
    }
}

/* The generations past the end of their range. */
static void TestWrap(void)
{
    ULONG g, nb;

    Fresh("a generation a parked entry holds", 0);
    g = Host.Generation;
    CHECK(Call(BodySleep100) == RDCUCL_WORK_PARKED, "parked");
    ClFhSetGeneration(g - 1);
    ClFhHostInit(&Host, Settings, 1);
    CHECK(Host.Generation != g, "not given again");
    CHECK(ClFhExecCall(&Y, &Host, CLFH_ENT_WORK, BodySleep100, NULL, &nb) == RDCUCL_WORK_PARKED, "the newer parked");
    CHECK(ClFhExecInit(&X, 0) == 1 && Host.WorkDepth == 1, "the older dropped, the newer kept");
    Fresh("two generations parked entries hold", 0);
    ClFhSetGeneration(99);
    ClFhHostInit(&Host, Settings, 1);
    ClFhHostInit(&Peer, Settings, 1);
    CHECK(Host.Generation == 100 && Peer.Generation == 101, "in turn");
    CHECK(Call(BodySleep100) == RDCUCL_WORK_PARKED, "one parked");
    CHECK(ClFhExecCall(&Y, &Peer, CLFH_ENT_WORK, BodyPeer, NULL, &nb) == RDCUCL_WORK_PARKED, "the other");
    ClFhSetGeneration(99);
    ClFhHostInit(&Host, Settings, 1);
    CHECK(Host.Generation == 102, "both passed over");
    Fresh("a generation an entry running holds", 0);
    ClFhEnter(&Host, CLFH_ENT_WORK);
    g = Host.Generation;
    ClFhSetGeneration(g - 1);
    ClFhHostInit(&Host, Settings, 1);
    CHECK(Host.Generation != g, "not given again");
    ClFhLeave(&Host, CLFH_ENT_WORK);
    CHECK(Host.WorkDepth == 0, "left, counted nowhere");
    Fresh("a generation held deeper in a parked reset", 0);
    ClFhSetGeneration(199);
    ClFhHostInit(&Peer, Settings, 1);
    CHECK(Call(BodyDeep) == RDCUCL_WORK_PARKED, "parked two deep");
    ClFhSetGeneration(199);
    ClFhHostInit(&Peer, Settings, 1);
    CHECK(Peer.Generation == 201, "not given again");
    Fresh("the end of the range", 0);
    ClFhSetGeneration(0xFFFFFFFFUL);
    ClFhHostInit(&Host, Settings, 1);
    CHECK(Host.Generation == 1, "0 is none: past it");
    Fresh("an entry ended holds none", 0);
    g = Host.Generation;
    CHECK(Call(BodySleep0) == RDCUCL_WORK_IDLE, "ended");
    ClFhSetGeneration(g - 1);
    ClFhHostInit(&Host, Settings, 1);
    CHECK(Host.Generation == g, "free again");
}

/* The stream query never waits (draft 0.3): in a work entry, and in a
   reset entry at every step. */
static RDCUCL_STATUS QuerySt[3];

static void QueryIn(int step)
{
    ULONG n, flags;

    QuerySt[step] = RdcuClStreamsQuery(Set, 1, &n, &flags);
}

static void QueryBegin(PVOID context)
{
    (void)context;
    ClFhEnter(&Host, CLFH_ENT_RESET_BEGIN);
    QueryIn(1);
    ClFhLeave(&Host, CLFH_ENT_RESET_BEGIN);
}

static ULONG BodyQuery(PVOID context, ULONG *not_before)
{
    (void)context;
    (void)not_before;
    QueryIn(0);
    CHECK(ClFhDevResetBegin(&Host) == 1, "begun");
    FakeLe.OpWait = 0;
    FakeLe.ResetBegin = QueryBegin;
    (void)RdcuClDevReset(FakeLeDev(), RDCUCL_RESET_PORT);
    ClFhDevResetEnd(&Host);
    return RDCUCL_WORK_IDLE;
}

static void TestQuery(void)
{
    PrepareOp(7, "the stream query never waits");
    QuerySt[0] = QuerySt[1] = 99;
    CHECK(Call(BodyQuery) == RDCUCL_WORK_IDLE && X.Parks == 0, "not parked");
    CHECK(QuerySt[0] == RDCUCL_OK && QuerySt[1] == RDCUCL_OK, "answered, in ResetBegin too");
    CHECK(RdcuClClockMs() == 0, "no time taken");
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuclntBody)
{
    TestGrid();
    TestSleep();
    TestJump();
    TestBudget();
    TestEvents();
    TestDetach();
    TestAttachParked();
    TestRefused();
    TestTwo();
    TestDevReset();
    TestOps();
    TestServices();
    TestQuery();
    TestWhose();
    TestGone();
    TestWrap();
    ClFhReset();
    printf("rdcuclnt: %d checks, %d failures\n", Checks, Fails);
    return Fails != 0;
}
