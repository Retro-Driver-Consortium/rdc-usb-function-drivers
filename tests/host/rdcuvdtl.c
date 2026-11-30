/*
 * rdcuvdtl.c - host test of the webcam front end's request policy and
 * ownership, src/class/video/rdcuvdfl.c (design record 0044, section 14;
 * roadmap task 8.2; questions 890 to 895): the flow section of record 0044's
 * tests/host/rdcuvdtf.c, kept in a file of its own beside the format
 * section. Its main runs uvc98's own cases carried with the policy
 * (rdcuvdto.c, the ownership table; rdcuvdtr.c, the policy) and then the
 * cases written here:
 *
 *   - the interval of the reads (question 890): 0, a short one, its bound,
 *     a change while running, the deadline across the wrap of the tick;
 *   - Fill (question 891): set only for a read given uncancelled and mapped;
 *     clear for a cancelled read, a failed mapping, a control and the exit;
 *   - the worker told that the read it holds was cancelled, by a cancel or
 *     a teardown's admission (UvFlowWorkCancelled, question 895);
 *   - who owns a request at each point: admitted, mapped, queued, worked,
 *     finished and returned; a cancel at each; the address free for reuse
 *     only once retired; the hold of SRB_UNINITIALIZE_DEVICE and its release
 *     only after the worker's end and the callbacks' rundown;
 *   - a long random run of admissions, mappings, cancels, controls, work,
 *     completions and time, then the uninitialize: every request admitted is
 *     completed exactly once, none that was refused, no bytes given for a
 *     read the worker was not let fill, and the ownership table's counts
 *     agree with the test's at every step.
 *
 * Built and run by scripts/test-videofl.ps1 with MSVC 6.0 and Open Watcom 2,
 * with altered copies of rdcuvdfl.c each of which must fail.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include <stdio.h>
#include <string.h>
#include "rdcuvdfl.h"

int RdcuVdOwnCases(void);
int RdcuVdFlowCases(void);

static unsigned int checks, failures;

static void Check(int ok, const char *what, int line)
{
    checks++;
    if (!ok) {
        failures++;
        if (failures <= 40) printf("FAIL rdcuvdtl.c:%d: %s\n", line, what);
    }
}
#define CHECK(c) Check((c) ? 1 : 0, #c, __LINE__)

static int req[4096];
static int stream;

static unsigned int Next(UVFLOW *f, unsigned int now, UVFLOW_WORK *w)
{
    int r = UvFlowNext(f, now, w);
    CHECK(r == UVFLOW_OK);
    return r == UVFLOW_OK ? w->Action : 0xffffffffu;
}

static UVFLOW_COMPLETION Finish(UVFLOW *f, UVFLOW_WORK w, unsigned int result, unsigned int bytes)
{
    UVFLOW_COMPLETION done;
    CHECK(UvFlowFinish(f, w, result, bytes, &done) == UVFLOW_OK);
    return done;
}

static UVFLOW_COMPLETION Control(UVFLOW *f, int id, unsigned int command, unsigned int state, unsigned int now)
{
    UVFLOW_WORK w;
    UVFLOW_COMPLETION done;
    CHECK(UvFlowControl(f, &req[id], &stream, command, state) == UVFLOW_OK);
    CHECK(Next(f, now, &w) == UVFLOW_CONTROL);
    CHECK(w.Fill == 0);
    done = Finish(f, w, UVFLOW_OK, 0);
    CHECK(UvFlowReturned(f) == UVFLOW_OK);
    return done;
}

static void Open(UVFLOW *f, unsigned int state, unsigned int now)
{
    UvFlowInitialize(f);
    CHECK(Control(f, 0, UVFLOW_OPEN, 0, now).Result == UVFLOW_OK);
    CHECK(Control(f, 1, UVFLOW_SET_STATE, state, now).State == state);
}

static UVOWN_TOKEN Held(UVFLOW *f, int id, int mapped)
{
    UVOWN_TOKEN t;
    CHECK(UvFlowRead(f, &req[id], &stream, &t) == UVFLOW_OK);
    CHECK(UvFlowReady(f, t, mapped) == UVFLOW_OK);
    return t;
}

/* A read given, filled with bytes, completed and returned. */
static void Give(UVFLOW *f, unsigned int now, unsigned int frame)
{
    UVFLOW_WORK w;
    UVFLOW_COMPLETION done;
    CHECK(Next(f, now, &w) == UVFLOW_READ);
    CHECK(w.Fill == 1 && w.Frame == frame);
    done = Finish(f, w, UVFLOW_OK, 64);
    CHECK(done.Result == UVFLOW_OK && done.Bytes == 64);
    CHECK(UvFlowReturned(f) == UVFLOW_OK);
}

static void Waits(UVFLOW *f, unsigned int now)
{
    UVFLOW_WORK w;
    CHECK(Next(f, now, &w) == UVFLOW_WAIT);
}

/* Question 890: the interval of the reads. */
static void TestInterval(void)
{
    UVFLOW f;
    UvFlowInitialize(&f);
    CHECK(UvFlowSetInterval(0, 0) == UVFLOW_INVALID);
    CHECK(UvFlowSetInterval(&f, 0x80000000u) == UVFLOW_INVALID);
    CHECK(UvFlowSetInterval(&f, 0xffffffffu) == UVFLOW_INVALID);
    CHECK(UvFlowSetInterval(&f, 0x7fffffffu) == UVFLOW_OK);

    /* The default is uvc98's: a read 100 ms after RUN, not 99. */
    Open(&f, UVFLOW_PAUSE, 0);
    Held(&f, 2, 1);
    Control(&f, 3, UVFLOW_SET_STATE, UVFLOW_RUN, 500);
    Waits(&f, 599);
    Give(&f, 600, 1);

    /* 0: every held read at once, the core's wait pacing them. */
    Open(&f, UVFLOW_PAUSE, 0);
    CHECK(UvFlowSetInterval(&f, 0) == UVFLOW_OK);
    Held(&f, 2, 1); Held(&f, 3, 1); Held(&f, 4, 1);
    Control(&f, 5, UVFLOW_SET_STATE, UVFLOW_RUN, 1000);
    Give(&f, 1000, 1); Give(&f, 1000, 2); Give(&f, 1000, 3);
    Waits(&f, 1000);

    /* 33 ms: due at 33, not at 32; and again 33 after the read given. */
    Open(&f, UVFLOW_PAUSE, 0);
    CHECK(UvFlowSetInterval(&f, 33) == UVFLOW_OK);
    Held(&f, 2, 1); Held(&f, 3, 1);
    Control(&f, 4, UVFLOW_SET_STATE, UVFLOW_RUN, 1000);
    Waits(&f, 1032);
    Give(&f, 1033, 1);
    Waits(&f, 1065);
    Give(&f, 1066, 2);

    /* A change while running counts from the next read given. */
    Open(&f, UVFLOW_PAUSE, 0);
    Held(&f, 2, 1); Held(&f, 3, 1); Held(&f, 4, 1);
    Control(&f, 5, UVFLOW_SET_STATE, UVFLOW_RUN, 0);
    Give(&f, 100, 1);
    CHECK(UvFlowSetInterval(&f, 0) == UVFLOW_OK);
    Waits(&f, 199);
    Give(&f, 200, 2);
    Give(&f, 200, 3);

    /* The largest interval, and the deadline across the tick's wrap. */
    Open(&f, UVFLOW_PAUSE, 0);
    CHECK(UvFlowSetInterval(&f, 0x7fffffffu) == UVFLOW_OK);
    Held(&f, 2, 1); Held(&f, 3, 1);
    Control(&f, 4, UVFLOW_SET_STATE, UVFLOW_RUN, 0);
    Waits(&f, 0x7ffffffeu);
    Give(&f, 0x7fffffffu, 1);
    Waits(&f, 0xfffffffdu);
    Give(&f, 0xfffffffeu, 2);
}

/* Question 891: Fill. */
static void TestFill(void)
{
    UVFLOW f;
    UVFLOW_WORK w;
    UVFLOW_COMPLETION done;
    UVOWN_TOKEN t;

    /* A read cancelled while queued, in PAUSE: given at once, Fill clear,
       no frame counted, completed cancelled with no bytes. */
    Open(&f, UVFLOW_PAUSE, 0);
    Held(&f, 2, 1);
    CHECK(UvFlowCancel(&f, &req[2]) == UVFLOW_OK);
    CHECK(Next(&f, 0, &w) == UVFLOW_READ);
    CHECK(w.Fill == 0 && f.Frame == 0);
    done = Finish(&f, w, UVFLOW_OK, 99);
    CHECK(done.Result == UVFLOW_CANCELLED && done.Bytes == 0);
    CHECK(UvFlowReturned(&f) == UVFLOW_OK);

    /* A failed mapping: Fill clear, completed as such. */
    Held(&f, 3, 0);
    CHECK(Next(&f, 0, &w) == UVFLOW_READ);
    CHECK(w.Fill == 0);
    done = Finish(&f, w, UVFLOW_OK, 99);
    CHECK(done.Result == UVFLOW_MAPPING && done.Bytes == 0);
    CHECK(UvFlowReturned(&f) == UVFLOW_OK);

    /* A read given to fill, then cancelled while the worker has it: the
       worker's bytes are not given; the request was the front end's
       throughout. */
    CHECK(UvFlowSetInterval(&f, 0) == UVFLOW_OK);
    Control(&f, 4, UVFLOW_SET_STATE, UVFLOW_RUN, 0);
    t = Held(&f, 5, 1);
    CHECK(Next(&f, 0, &w) == UVFLOW_READ);
    CHECK(w.Fill == 1 && w.Token.Slot == t.Slot && w.Token.Serial == t.Serial);
    CHECK(UvFlowCancel(&f, &req[5]) == UVFLOW_OK);
    done = Finish(&f, w, UVFLOW_OK, 99);
    CHECK(done.Result == UVFLOW_CANCELLED && done.Bytes == 0 && done.Request == &req[5]);
    CHECK(UvFlowReturned(&f) == UVFLOW_OK);

    /* A worker's failure on a filled read gives no bytes. */
    Held(&f, 6, 1);
    CHECK(Next(&f, 0, &w) == UVFLOW_READ && w.Fill == 1);
    done = Finish(&f, w, UVFLOW_NOT_READY, 99);
    CHECK(done.Result == UVFLOW_NOT_READY && done.Bytes == 0);
    CHECK(UvFlowReturned(&f) == UVFLOW_OK);

    /* The exit work: Fill clear. */
    CHECK(UvFlowControl(&f, &req[7], 0, UVFLOW_UNINITIALIZE, 0) == UVFLOW_OK);
    CHECK(Next(&f, 0, &w) == UVFLOW_EXIT);
    CHECK(w.Fill == 0 && w.Request == &req[7]);
    CHECK(UvFlowAfterJoin(&f, 1, 1, &done) == UVFLOW_OK && done.Final);
}

/* Who owns a request at each point. */
static void TestOwnership(void)
{
    UVFLOW f;
    UVFLOW_WORK w, stale;
    UVFLOW_COMPLETION done;
    UVOWN_TOKEN t, t2;

    Open(&f, UVFLOW_PAUSE, 0);
    CHECK(UvFlowSetInterval(&f, 0) == UVFLOW_OK);
    Control(&f, 2, UVFLOW_SET_STATE, UVFLOW_RUN, 0);

    /* Admitted, its mapping not done: the front end's, and the mapper's
       alone; a cancel marks it, no work names it. */
    CHECK(UvFlowRead(&f, &req[3], &stream, &t) == UVFLOW_OK);
    CHECK(UvFlowRead(&f, &req[3], &stream, &t2) == UVFLOW_DUPLICATE);
    CHECK(UvFlowControl(&f, &req[3], &stream, UVFLOW_GET_STATE, 0) == UVFLOW_DUPLICATE);
    CHECK(UvFlowCancel(&f, &req[3]) == UVFLOW_OK);
    CHECK(UvFlowRead(&f, &req[3], &stream, &t2) == UVFLOW_DUPLICATE);
    Waits(&f, 0);
    Waits(&f, 5000);
    CHECK(f.Own.Count == 1);
    CHECK(UvFlowReady(&f, t, 1) == UVFLOW_OK);
    CHECK(Next(&f, 0, &w) == UVFLOW_READ && w.Fill == 0 && w.Request == &req[3]);
    done = Finish(&f, w, UVFLOW_OK, 10);
    CHECK(done.Result == UVFLOW_CANCELLED && !done.Bytes);
    /* Retired: the class has it back; a late cancel touches nothing; no work
       until the notification has returned, though a new request may be
       admitted from inside it, the same address among them. */
    CHECK(f.Own.Count == 0);
    CHECK(UvFlowCancel(&f, &req[3]) == UVFLOW_CLOSED);
    CHECK(UvFlowNext(&f, 0, &stale) == UVFLOW_BUSY);
    CHECK(UvFlowRead(&f, &req[3], &stream, &t2) == UVFLOW_OK);
    CHECK(t2.Serial != t.Serial);
    CHECK(UvFlowReady(&f, t, 1) == UVFLOW_INVALID);
    CHECK(UvFlowReady(&f, t2, 1) == UVFLOW_OK);
    CHECK(UvFlowReturned(&f) == UVFLOW_OK);
    CHECK(UvFlowReturned(&f) == UVFLOW_INVALID);

    /* Worked: the worker's; a cancel marks it, and the worker is told
       (question 895); it stays owned; the work cannot be finished twice,
       nor by a stale copy. */
    CHECK(UvFlowWorkCancelled(&f) == 0);
    CHECK(UvFlowWorkCancelled(0) == 0);
    CHECK(Next(&f, 0, &w) == UVFLOW_READ && w.Fill == 1);
    stale = w;
    CHECK(UvFlowNext(&f, 0, &stale) == UVFLOW_BUSY);
    stale = w;
    CHECK(UvFlowWorkCancelled(&f) == 0);
    CHECK(UvFlowCancel(&f, &req[2]) == UVFLOW_CLOSED);
    CHECK(UvFlowWorkCancelled(&f) == 0);
    CHECK(UvFlowCancel(&f, &req[3]) == UVFLOW_OK);
    CHECK(UvFlowWorkCancelled(&f) == 1);
    CHECK(UvFlowRead(&f, &req[3], &stream, &t) == UVFLOW_DUPLICATE);
    CHECK(f.Own.Count == 1);
    done = Finish(&f, w, UVFLOW_OK, 10);
    CHECK(done.Result == UVFLOW_CANCELLED && done.Request == &req[3]);
    CHECK(UvFlowFinish(&f, stale, UVFLOW_OK, 10, &done) == UVFLOW_INVALID);
    CHECK(UvFlowWorkCancelled(&f) == 0);
    CHECK(UvFlowReturned(&f) == UVFLOW_OK);
    CHECK(UvFlowFinish(&f, stale, UVFLOW_OK, 10, &done) == UVFLOW_INVALID);

    /* A read waiting for its frame when a stop is admitted: the worker is
       told, the read completed cancelled, then the stop runs. */
    Held(&f, 13, 1);
    CHECK(Next(&f, 0, &w) == UVFLOW_READ && w.Fill == 1 && w.Request == &req[13]);
    CHECK(UvFlowControl(&f, &req[14], &stream, UVFLOW_SET_STATE, UVFLOW_PAUSE) == UVFLOW_OK);
    CHECK(UvFlowWorkCancelled(&f) == 0);
    CHECK(UvFlowControl(&f, &req[15], &stream, UVFLOW_SET_STATE, UVFLOW_STOP) == UVFLOW_OK);
    CHECK(UvFlowWorkCancelled(&f) == 1);
    CHECK(Finish(&f, w, UVFLOW_OK, 10).Result == UVFLOW_CANCELLED);
    CHECK(UvFlowReturned(&f) == UVFLOW_OK);
    CHECK(Next(&f, 0, &w) == UVFLOW_CONTROL && w.Request == &req[14]);
    CHECK(UvFlowWorkCancelled(&f) == 0);
    CHECK(Finish(&f, w, UVFLOW_OK, 0).Result == UVFLOW_OK);
    CHECK(UvFlowReturned(&f) == UVFLOW_OK);
    CHECK(Next(&f, 0, &w) == UVFLOW_CONTROL && w.Request == &req[15]);
    CHECK(Finish(&f, w, UVFLOW_OK, 0).State == UVFLOW_STOP);
    CHECK(UvFlowReturned(&f) == UVFLOW_OK);
    Control(&f, 16, UVFLOW_SET_STATE, UVFLOW_RUN, 0);

    /* Queued behind a teardown: reads are refused from the teardown's
       admission, and those held are given back cancelled before it runs. */
    Held(&f, 4, 1);
    CHECK(UvFlowControl(&f, &req[5], &stream, UVFLOW_SET_STATE, UVFLOW_STOP) == UVFLOW_OK);
    CHECK(UvFlowRead(&f, &req[6], &stream, &t) == UVFLOW_CLOSED);
    CHECK(Next(&f, 0, &w) == UVFLOW_READ && w.Fill == 0 && w.Request == &req[4]);
    CHECK(Finish(&f, w, UVFLOW_OK, 10).Result == UVFLOW_CANCELLED);
    CHECK(UvFlowReturned(&f) == UVFLOW_OK);
    CHECK(Next(&f, 0, &w) == UVFLOW_CONTROL && w.Request == &req[5]);
    CHECK(Finish(&f, w, UVFLOW_OK, 0).State == UVFLOW_STOP);
    CHECK(UvFlowReturned(&f) == UVFLOW_OK);

    /* The uninitialize: held to the end, never cancelled, never finished as
       work; released only with the worker ended and the callbacks run
       down; nothing after it. */
    Control(&f, 12, UVFLOW_SET_STATE, UVFLOW_PAUSE, 0);
    Held(&f, 7, 1);
    CHECK(UvFlowControl(&f, &req[8], 0, UVFLOW_UNINITIALIZE, 0) == UVFLOW_OK);
    CHECK(UvFlowCancel(&f, &req[8]) == UVFLOW_BUSY);
    CHECK(UvFlowControl(&f, &req[9], &stream, UVFLOW_CLOSE, 0) == UVFLOW_CLOSED);
    CHECK(UvFlowAfterJoin(&f, 1, 1, &done) == UVFLOW_INVALID);
    CHECK(Next(&f, 0, &w) == UVFLOW_READ && w.Fill == 0 && w.Request == &req[7]);
    CHECK(Finish(&f, w, UVFLOW_OK, 10).Result == UVFLOW_CANCELLED);
    CHECK(UvFlowReturned(&f) == UVFLOW_OK);
    CHECK(Next(&f, 0, &w) == UVFLOW_EXIT && w.Request == &req[8]);
    CHECK(UvFlowFinish(&f, w, UVFLOW_OK, 0, &done) == UVFLOW_INVALID);
    CHECK(UvFlowNext(&f, 0, &w) == UVFLOW_CLOSED);
    CHECK(UvFlowAfterJoin(&f, 0, 1, &done) == UVFLOW_BUSY);
    CHECK(UvFlowAfterJoin(&f, 1, 0, &done) == UVFLOW_BUSY);
    CHECK(f.Own.Count == 1);
    CHECK(UvFlowAfterJoin(&f, 1, 1, &done) == UVFLOW_OK);
    CHECK(done.Final && done.Request == &req[8] && done.Command == UVFLOW_UNINITIALIZE);
    CHECK(f.Own.Count == 0);
    CHECK(UvFlowAfterJoin(&f, 1, 1, &done) == UVFLOW_INVALID);
    CHECK(UvFlowRead(&f, &req[10], &stream, &t) == UVFLOW_CLOSED);
    CHECK(UvFlowControl(&f, &req[11], 0, UVFLOW_UNINITIALIZE, 0) == UVFLOW_CLOSED);
    CHECK(UvFlowNext(&f, 0, &w) == UVFLOW_CLOSED);
    CHECK(UvFlowReturned(&f) == UVFLOW_INVALID);

    /* Reads are taken in PAUSE and RUN only: in STOP and ACQUIRE a read is
       refused, so none is held that no run will fill. */
    Open(&f, UVFLOW_ACQUIRE, 0);
    CHECK(UvFlowRead(&f, &req[2], &stream, &t) == UVFLOW_CLOSED);
    Control(&f, 3, UVFLOW_SET_STATE, UVFLOW_STOP, 0);
    CHECK(UvFlowRead(&f, &req[2], &stream, &t) == UVFLOW_CLOSED);
    Control(&f, 4, UVFLOW_SET_STATE, UVFLOW_PAUSE, 0);
    CHECK(UvFlowRead(&f, &req[2], &stream, &t) == UVFLOW_OK);

    /* The uninitialize waits for a read whose mapping is still being done:
       the worker is not told to exit while the mapper has a request. */
    CHECK(UvFlowControl(&f, &req[5], 0, UVFLOW_UNINITIALIZE, 0) == UVFLOW_OK);
    Waits(&f, 0);
    Waits(&f, 100000);
    CHECK(UvFlowReady(&f, t, 1) == UVFLOW_OK);
    CHECK(Next(&f, 0, &w) == UVFLOW_READ && w.Fill == 0 && w.Request == &req[2]);
    CHECK(Finish(&f, w, UVFLOW_OK, 10).Result == UVFLOW_CANCELLED);
    CHECK(UvFlowReturned(&f) == UVFLOW_OK);
    CHECK(Next(&f, 0, &w) == UVFLOW_EXIT && w.Request == &req[5]);
    CHECK(UvFlowAfterJoin(&f, 1, 1, &done) == UVFLOW_OK && done.Final);
}

/* The random run. */
#define RN 512
enum { R_FREE = 0, R_ADMITTING, R_HELD, R_DONE };
static unsigned int seed;
static unsigned int Rand(void)
{
    seed = seed * 1103515245u + 12345u;
    return (seed >> 8) & 0xffffffu;
}

/* rq[RN] is the uninitialize's; rq[RN + 1] a read refused after it. An
   address is used again once its request is completed, as the class does. */
typedef struct RQ {
    UVOWN_TOKEN Token;
    unsigned int State, Read, Mapped, Admissions, Completions;
} RQ;

static RQ rq[RN + 2];
static UVFLOW rf;
static unsigned int held, admitted;
/* What the random runs reached, over all seeds: reads completed with bytes,
   completed cancelled, completed with a failed mapping, controls done. */
static unsigned long withBytes, cancelled, mapFailed, controls;

static void Admitted(int id, unsigned int state, unsigned int read)
{
    rq[id].State = state;
    rq[id].Read = read;
    rq[id].Mapped = 0;
    rq[id].Admissions++;
    held++;
    admitted++;
}

static void Completed(const UVFLOW_COMPLETION *c, const UVFLOW_WORK *w)
{
    unsigned int i = (unsigned int)((const int *)c->Request - req);
    CHECK(i < RN + 1);
    if (i >= RN + 1) return;
    CHECK(rq[i].State == R_ADMITTING || rq[i].State == R_HELD);
    CHECK(rq[i].Completions + 1 == rq[i].Admissions);
    rq[i].Completions++;
    rq[i].State = i == RN ? R_DONE : R_FREE;
    held--;
    if (c->Bytes) withBytes++;
    if (c->Result == UVFLOW_CANCELLED) cancelled++;
    if (c->Result == UVFLOW_MAPPING) mapFailed++;
    if (!rq[i].Read && c->Result == UVFLOW_OK) controls++;
    if (c->Bytes) {
        CHECK(w != 0 && w->Fill == 1 && rq[i].Read && rq[i].Mapped);
        CHECK(c->Result == UVFLOW_OK);
    }
    if (rq[i].Read && w && w->Fill) CHECK(rq[i].Mapped);
}

static void Agree(void)
{
    CHECK(rf.Own.Count == held);
}

static int FreeId(void)
{
    unsigned int i, j = Rand() % RN;
    for (i = 0; i < RN; i++) {
        if (rq[(i + j) % RN].State == R_FREE) return (int)((i + j) % RN);
    }
    return -1;
}

static int PickId(unsigned int state)
{
    unsigned int i, j = Rand() % RN;
    for (i = 0; i < RN; i++) {
        if (rq[(i + j) % RN].State == state) return (int)((i + j) % RN);
    }
    return -1;
}

static void RandomRun(unsigned int s, unsigned int steps)
{
    /* Each control with its state, weighted toward a running stream so that
       reads are filled as well as cancelled. */
    static const unsigned int commands[][2] = {
        { UVFLOW_OPEN, 0 }, { UVFLOW_OPEN, 0 }, { UVFLOW_OPEN, 0 }, { UVFLOW_OPEN, 0 },
        { UVFLOW_SET_STATE, UVFLOW_RUN }, { UVFLOW_SET_STATE, UVFLOW_RUN },
        { UVFLOW_SET_STATE, UVFLOW_RUN }, { UVFLOW_SET_STATE, UVFLOW_RUN },
        { UVFLOW_SET_STATE, UVFLOW_RUN }, { UVFLOW_SET_STATE, UVFLOW_RUN },
        { UVFLOW_SET_STATE, UVFLOW_RUN }, { UVFLOW_SET_STATE, UVFLOW_RUN },
        { UVFLOW_SET_STATE, UVFLOW_PAUSE }, { UVFLOW_SET_STATE, UVFLOW_PAUSE },
        { UVFLOW_SET_STATE, UVFLOW_STOP }, { UVFLOW_SET_STATE, UVFLOW_ACQUIRE },
        { UVFLOW_GET_STATE, 0 }, { UVFLOW_GET_STATE, 0 }, { UVFLOW_CLOSE, 0 },
        { UVFLOW_POWER_DOWN, 0 }, { UVFLOW_POWER_UP, 0 }, { UVFLOW_POWER_UP, 0 },
        { UVFLOW_POWER_UP, 0 }, { UVFLOW_FLUSH, 0 }, { UVFLOW_END_FLUSH, 0 },
        { UVFLOW_END_FLUSH, 0 }, { UVFLOW_END_FLUSH, 0 }
    };
    /* The steps' weights: reads, mappings, controls, cancels, the worker,
       the notification's return, time. */
    static const unsigned char ops[16] = { 0, 0, 0, 1, 1, 1, 2, 3, 4, 4, 4, 4, 4, 6, 6, 7 };
    unsigned int k;
    UVFLOW_WORK w;
    UVFLOW_COMPLETION c;
    unsigned int step, now = Rand(), haveWork = 0, notifying = 0, i, guard;
    int id, r;

    seed = s;
    memset(rq, 0, sizeof(rq));
    held = admitted = 0;
    UvFlowInitialize(&rf);
    CHECK(UvFlowSetInterval(&rf, Rand() % 3 == 0 ? 0 : Rand() % 120) == UVFLOW_OK);
    for (step = 0; step < steps; step++) {
        switch (ops[Rand() % 16]) {
        case 0: /* a read */
            id = FreeId();
            if (id < 0) break;
            r = UvFlowRead(&rf, &req[id], &stream, &rq[id].Token);
            if (r == UVFLOW_OK) {
                Admitted(id, R_ADMITTING, 1);
            } else {
                CHECK(r == UVFLOW_CLOSED || r == UVFLOW_FULL);
            }
            break;
        case 1: /* its mapping done, or failed */
            id = PickId(R_ADMITTING);
            if (id < 0 || !rq[id].Read) break;
            rq[id].Mapped = Rand() % 8 != 0;
            CHECK(UvFlowReady(&rf, rq[id].Token, (int)rq[id].Mapped) == UVFLOW_OK);
            rq[id].State = R_HELD;
            break;
        case 2: /* a control */
            id = FreeId();
            if (id < 0) break;
            k = Rand() % (sizeof(commands) / sizeof(commands[0]));
            /* Three times in four, the control that brings the stream back
               to running from where it is; else any. */
            if (Rand() % 4) {
                k = !rf.Stream ? 0 : rf.PowerBlocked ? 20 : rf.Flushing ? 24 :
                    rf.Faulted ? 18 : 4;
            }
            r = UvFlowControl(&rf, &req[id], &stream, commands[k][0], commands[k][1]);
            if (r == UVFLOW_OK) {
                Admitted(id, R_HELD, 0);
            } else {
                CHECK(r == UVFLOW_FULL);
            }
            break;
        case 3: /* a cancel, of anything */
            id = (int)(Rand() % RN);
            r = UvFlowCancel(&rf, &req[id]);
            CHECK((r == UVFLOW_OK) == (rq[id].State == R_ADMITTING || rq[id].State == R_HELD));
            break;
        case 4: case 5: /* the worker */
            if (haveWork) {
                /* Question 895: what the worker is told of its read
                   agrees with how the read is completed. */
                k = (unsigned int)UvFlowWorkCancelled(&rf);
                r = UvFlowFinish(&rf, w, UVFLOW_OK, w.Fill ? 1 + Rand() % 1000 : 0, &c);
                CHECK(r == UVFLOW_OK);
                if (r == UVFLOW_OK && w.Action == UVFLOW_READ)
                    CHECK(k == (unsigned int)(c.Result == UVFLOW_CANCELLED || c.Result == UVFLOW_MAPPING));
                if (r == UVFLOW_OK) { Completed(&c, &w); haveWork = 0; notifying = 1; }
            } else {
                r = UvFlowNext(&rf, now, &w);
                if (notifying) { CHECK(r == UVFLOW_BUSY); break; }
                CHECK(r == UVFLOW_OK);
                if (r == UVFLOW_OK && (w.Action == UVFLOW_READ || w.Action == UVFLOW_CONTROL)) {
                    i = (unsigned int)((const int *)w.Request - req);
                    CHECK(i < RN && rq[i].State == R_HELD);
                    if (w.Fill) CHECK(i < RN && rq[i].Read && rq[i].Mapped);
                    haveWork = 1;
                }
                CHECK(r != UVFLOW_OK || w.Action != UVFLOW_EXIT);
            }
            break;
        case 6: /* the notification returned */
            if (notifying) { CHECK(UvFlowReturned(&rf) == UVFLOW_OK); notifying = 0; }
            else CHECK(UvFlowReturned(&rf) == UVFLOW_INVALID);
            break;
        default: /* time */
            now += Rand() % 150;
            break;
        }
        Agree();
    }
    /* The end: the uninitialize, then everything drained and released. */
    id = RN;
    r = UvFlowControl(&rf, &req[id], 0, UVFLOW_UNINITIALIZE, 0);
    CHECK(r == UVFLOW_OK);
    if (r != UVFLOW_OK) return;
    Admitted(id, R_HELD, 0);
    {
        UVOWN_TOKEN refused;
        r = UvFlowRead(&rf, &req[RN + 1], &stream, &refused);
        CHECK(r == UVFLOW_CLOSED || r == UVFLOW_FULL);
    }
    for (guard = 0; guard < 4 * RN; guard++) {
        if (haveWork) {
            CHECK(UvFlowFinish(&rf, w, UVFLOW_OK, w.Fill ? 7 : 0, &c) == UVFLOW_OK);
            Completed(&c, &w); haveWork = 0; notifying = 1;
        }
        if (notifying) { CHECK(UvFlowReturned(&rf) == UVFLOW_OK); notifying = 0; }
        for (i = 0; i < RN; i++) {
            if (rq[i].State == R_ADMITTING && rq[i].Read) {
                rq[i].Mapped = 1;
                CHECK(UvFlowReady(&rf, rq[i].Token, 1) == UVFLOW_OK);
                rq[i].State = R_HELD;
            }
        }
        r = UvFlowNext(&rf, now, &w);
        CHECK(r == UVFLOW_OK);
        if (r != UVFLOW_OK) return;
        if (w.Action == UVFLOW_EXIT) break;
        CHECK(w.Action != UVFLOW_WAIT);
        if (w.Action == UVFLOW_WAIT) return;
        CHECK(w.Fill == 0);
        haveWork = 1;
        Agree();
    }
    CHECK(guard < 4 * RN);
    CHECK(w.Action == UVFLOW_EXIT && w.Request == &req[id]);
    CHECK(UvFlowAfterJoin(&rf, 1, 0, &c) == UVFLOW_BUSY);
    CHECK(UvFlowAfterJoin(&rf, 1, 1, &c) == UVFLOW_OK);
    CHECK(c.Final);
    Completed(&c, 0);
    Agree();
    for (i = 0; i < RN + 2; i++) {
        CHECK(rq[i].Completions == rq[i].Admissions);
        CHECK(rq[i].State == (unsigned int)(i == RN ? R_DONE : R_FREE));
    }
    CHECK(rq[RN + 1].Admissions == 0 && rq[RN].Admissions == 1);
    CHECK(admitted > 0);
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuvdtlBody)
{
    unsigned int s, before;
    RdcuVdOwnCases();
    RdcuVdFlowCases();
    TestInterval();
    TestFill();
    TestOwnership();
    before = failures;
    for (s = 1; s <= 300; s++) {
        RandomRun(s * 2654435761u, 3000);
        if (failures != before) { printf("rdcuvdtl: the random run failed at seed %u\n", s); break; }
    }
    printf("rdcuvdtl: random runs: %lu reads with bytes, %lu cancelled, %lu failed mappings, %lu controls done\n",
           withBytes, cancelled, mapFailed, controls);
    CHECK(withBytes > 1000 && cancelled > 1000 && mapFailed > 100 && controls > 1000);
    printf("rdcuvdtl: %u checks, %u failures\n", checks, failures);
    return failures ? 1 : 0;
}
