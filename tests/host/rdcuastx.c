/*
 * rdcuastx.c - the host suite of the UAS core's transport engine
 * (src/basic/uas/rdcuasxp.c; design record 0012, section 12) on the fake
 * UAS device (rdcuasfk.c), over the fake lower edge (rdcuclfl.c) bound to
 * the fake host (rdcuclfh.c). The five sub-steps' (record 0012, section
 * 14, step 4): the streamless transport, then the streamed transport and
 * the stream recovery of a contract device, then the device reset (its
 * restore, the recovery phase, the cycle, the give-up, a peer's reset) and
 * the close of one logical unit, then the power entries (record 0033) with
 * the hold of a unit's queue and the instance's turn, then a drive's own
 * settings (ATA PASS-THROUGH answered with no device contact, a drive's
 * refusal replayed, the faster reset and its cancel wait); and the failure
 * ring and the telemetry's counts (record 0037, sections 17.3 and 17.4).
 *
 * Checks in every scenario (Done): no request completed more than once,
 * and none inside the RdcuUasSubmit that accepted it (each scenario checks
 * that the requests it expects ended have ended once); no IU sent under a
 * tag the device still held (Fk.Overlaps); at most one command live in the
 * device at once (streamless only); no operation in a context its comment does
 * not allow, or with the lock held (the fake lower edge's violations), and
 * no breach of the beside edge (the fake host's); after Detach every pipe
 * closed, no transfer queued, no memory left.
 *
 * A host test's code: it uses the C library.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <string.h>
#include "rdcuasfk.h"
#include "rdcuasmu.h"
#include "rdcuomc.h"
#include "rdcuasrp.h"
#include "../../src/adapt/rdcuclwm.h"
#include "rdcusjcf.h"
#include "rdcuasif.h"

/* The engine's test translation unit, rdcuasxt.c. */
void UasTestPostSharedStatus(RDCUCL_INST *u);
BOOLEAN UasTestSharedLimitTag(RDCUCL_INST *u, ULONG tag, ULONG lun);
BOOLEAN UasTestSkipAbortTag(RDCUCL_INST *u, ULONG tag);
RDCUCL_STATUS UasTestInternalSync(RDCUCL_INST *u, ULONG lun, ULONG ms);

static int checks;
static int failures;

static void Check(int ok, const char *what, int line)
{
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL line %d: %s\n", line, what);
    }
}
#define CHECK(x) Check((x) != 0, #x, __LINE__)

/* ------------------------------------------------------------------ */
/* The host's side                                                    */
/* ------------------------------------------------------------------ */

static RDCUCL_HOST Host;
static RDCUCL_INST *Inst;
static RDCUCL_INST *AttachLeft;     /* what a failed attach left in its result */
static int InSubmit;
static int DoneInSubmit;
static int ExpectKept;              /* the scenario keeps a transfer: the instance's memory stays */
static ULONG WakesRun;

static ULONG Now(void);

#define REQS 32                     /* streamed: a full queue of 30 and more */

static int StreamedRun;             /* the scenario's device is at SuperSpeed */

#ifdef RDCU_IOS_PERF
static int PerfEnabled;
static ULONG PerfKinds[RDCU_IP_URB_KINDS];
static RDCU_IOTICK PerfStatusStamp, PerfPrevious, PerfFirst;

/* Fake timing calls run in the caller's context, with no timing lock. */
int RdcuIoPerfActive(void)
{
    return PerfEnabled;
}

RDCU_IOTICK RdcuIoTrNow(void)
{
    return 0;
}

void RdcuIoTrSpan(ULONG phase, RDCU_IOTICK start, RDCU_IOTICK end)
{
    (void)phase;
    (void)start;
    (void)end;
}

void RdcuIoTrSample(ULONG phase, RDCU_IOTICK ticks)
{
    (void)phase;
    (void)ticks;
}

void RdcuIoPerfAccumulate(RDCU_IOT_SPLIT *split, const RDCU_IOT_ROUTE *route,
                          RDCU_IOTICK end)
{
    (void)split;
    (void)route;
    (void)end;
}

/* Fake gap sink. Called with the instance lock held, no timing lock needed. */
void RdcuIoPerfNext(RDCU_IOTICK previous, RDCU_IOTICK sent)
{
    PerfPrevious = previous;
    PerfFirst = sent;
}

/* Emulates the adapter's distinct status stamps. Deferred or work, without
   the instance lock. The adapter suite checks when the real stamp is taken. */
LONG RdcuIoPerfUasSubmit(RDCUCL_XFER *x, RDCU_IOT_ROUTE *route, ULONG kind,
                        RDCU_IOTICK *statusIrp)
{
    PerfKinds[kind]++;
    if (route != NULL && route->First == 0) {
        route->First = PerfStatusStamp + 1;
    }
    if (statusIrp != NULL) {
        CHECK(kind == RDCU_IP_URB_STATUS);
        *statusIrp = ++PerfStatusStamp;
    }
    return RdcuClXferSubmit(x);
}
#endif

typedef struct TReq {
    RDCUUAS_REQ R;
    int Done;
    int Order;                      /* DoneSeq at its completion */
    UCHAR Buf[4096];
    UCHAR Sense[UAS_SENSE_MAX];
} TREQ;

static TREQ Req[REQS];
static int DoneSeq;

static void ReqDone(RDCUUAS_REQ *r)
{
    TREQ *t = (TREQ *)r->Context;

    t->Done++;
    t->Order = ++DoneSeq;
    if (InSubmit)
        DoneInSubmit++;
}

static void ReqInit(int i, ULONG lun, UCHAR op, ULONG blocks)
{
    TREQ *t = &Req[i];

    memset(t, 0, sizeof(*t));
    t->R.Lun = lun;
    t->R.Cdb[0] = op;
    t->R.CdbLength = (op == 0x00) ? 6 : 10;
    if (op == 0x28 || op == 0x2A) {
        t->R.Cdb[7] = (UCHAR)(blocks >> 8);
        t->R.Cdb[8] = (UCHAR)blocks;
        t->R.Buffer = t->Buf;
        t->R.Length = blocks * 512;
        t->R.Direction = (op == 0x28) ? UAS_DIR_IN : UAS_DIR_OUT;
    }
    t->R.Sense = t->Sense;
    t->R.SenseRoom = sizeof(t->Sense);
    t->R.Complete = ReqDone;
    t->R.Context = t;
}

static RDCUCL_STATUS Submit(int i)
{
    RDCUCL_STATUS st;

    if (Inst == NULL)
        return RDCUCL_E_GONE;
    ClFhEnter(&Host, CLFH_ENT_WORK);
    InSubmit = 1;
    st = RdcuUasSubmit(Inst, &Req[i].R);
    InSubmit = 0;
    ClFhLeave(&Host, CLFH_ENT_WORK);
    return st;
}

/* The work entry, each time the core asked for it. */
static void RunWork(void)
{
    ULONG nb;

    while (Inst != NULL && Host.Wakes != WakesRun) {
        WakesRun = Host.Wakes;
        ClFhEnter(&Host, CLFH_ENT_WORK);
        (void)RdcuUasClass.Work(Inst, &nb);
        ClFhLeave(&Host, CLFH_ENT_WORK);
    }
}

/* The device and the core's work, until both are idle. */
static void Settle(void)
{
    int i;

    for (i = 0; i < 64; i++) {
        FkStep();
        if (Host.Wakes == WakesRun)
            break;
        RunWork();
    }
}

/* n seconds of the tick, the device and the work running between. */
static void Tick(int n)
{
    while (n-- > 0) {
        ClFhSetClock(Now() + 1000UL);
        if (Inst != NULL && Host.TimerPending && (LONG)(Now() - Host.TimerDue) >= 0) {
            Host.TimerPending = FALSE;
            ClFhEnter(&Host, CLFH_ENT_DEFERRED);
            RdcuUasClass.Deferred(Inst);
            ClFhLeave(&Host, CLFH_ENT_DEFERRED);
        }
        Settle();
    }
}

/* One run of the tick ms from now, however late that is, the device and
   the work running after it. */
static void DeferIn(ULONG ms)
{
    ClFhSetClock(Now() + ms);
    if (Inst != NULL && Host.TimerPending) {
        Host.TimerPending = FALSE;
        ClFhEnter(&Host, CLFH_ENT_DEFERRED);
        RdcuUasClass.Deferred(Inst);
        ClFhLeave(&Host, CLFH_ENT_DEFERRED);
    }
    Settle();
}

/* The reset entries, as the adapter runs them inside RdcuClDevReset
   (rdcuclle.h): the engine's own reset brackets itself here, a test's
   reset of a peer function (PeerReset) brackets itself. */
static int PeerReset;
static int ResetBracket;
static ULONG ResetsBegun;

static void TBegin(PVOID c)
{
    (void)c;
    ResetsBegun++;
    ResetBracket = PeerReset ? 0 : ClFhDevResetBegin(&Host);
    ClFhEnter(&Host, CLFH_ENT_RESET_BEGIN);
    RdcuUasClass.ResetBegin(Inst);
    ClFhLeave(&Host, CLFH_ENT_RESET_BEGIN);
}

static RDCUCL_STATUS TRestore(PVOID c)
{
    RDCUCL_STATUS st;

    (void)c;
    ClFhEnter(&Host, CLFH_ENT_RESET_RESTORE);
    st = RdcuUasClass.ResetRestore(Inst);
    ClFhLeave(&Host, CLFH_ENT_RESET_RESTORE);
    return st;
}

static void TEnd(PVOID c, RDCUCL_STATUS result)
{
    (void)c;
    ClFhEnter(&Host, CLFH_ENT_RESET_END);
    RdcuUasClass.ResetEnd(Inst, result);
    ClFhLeave(&Host, CLFH_ENT_RESET_END);
    if (ResetBracket)
        ClFhDevResetEnd(&Host);
    ResetBracket = 0;
}

static RDCUCL_STATUS AttachSelection(const UAS_ALTERNATE *alternate, ULONG generation)
{
    RDCUCL_STATUS st;

    ClFhSetContext(CLFH_CTX_NONE);
    ClFhEnter(&Host, CLFH_ENT_ATTACH);
    if (alternate != NULL) {
        Inst = (RDCUCL_INST *)&Host;    /* the entry must clear it on failure */
    }
    st = (alternate == NULL) ? RdcuUasClass.Attach(&Host, FakeLeDev(), 0, &Inst) :
         RdcuUasAttachAlternate(&Host, FakeLeDev(), alternate, generation, &Inst);
    ClFhLeave(&Host, CLFH_ENT_ATTACH);
    if (st != RDCUCL_OK) {
        AttachLeft = Inst;
        ClFhAttachFailed(&Host);
        Inst = NULL;
    } else {
        FakeLe.ResetBegin = TBegin;
        FakeLe.ResetRestore = TRestore;
        FakeLe.ResetEnd = TEnd;
    }
    FkSetInstance(Inst);
    WakesRun = Host.Wakes;
    return st;
}

static RDCUCL_STATUS Attach(BOOLEAN superSpeed)
{
    (void)superSpeed;
    return AttachSelection(NULL, 0);
}

static void Start(BOOLEAN superSpeed)
{
    FkReset(&Host, superSpeed);
    StreamedRun = superSpeed;
    ClFhSetClock(0xFFFFF000UL);     /* the clock wraps inside every test */
    Inst = NULL;
    InSubmit = 0;
    DoneInSubmit = 0;
    PeerReset = 0;
    ResetBracket = 0;
    ResetsBegun = 0;
    memset(Req, 0, sizeof(Req));
}

static int PipesOpen(void)
{
    int i, n = 0;

    for (i = 0; i < FAKE_PIPES; i++)
        if (FakeLe.Pipes[i].InUse)
            n++;
    return n;
}

static void Detach(void)
{
    if (Inst == NULL)
        return;
    ClFhDetachBegin(&Host);
    ClFhEnter(&Host, CLFH_ENT_DETACH);
    RdcuUasClass.Detach(Inst);
    ClFhLeave(&Host, CLFH_ENT_DETACH);
    Inst = NULL;
    FkSetInstance(NULL);
}

/* What every scenario ends with. */
static void Done(int line)
{
    int i;

    Detach();
    for (i = 0; i < REQS; i++)
        if (Req[i].R.Complete != NULL)
            Check(Req[i].Done <= 1, "a request completed more than once", line);
    Check(DoneInSubmit == 0, "no completion inside the submit", line);
    Check(Fk.Overlaps == 0, "no tag reused while the device held its task", line);
    if (!StreamedRun)
        Check(Fk.LiveMax <= (Fk.Pdt[0] == 5 ? 2UL : 1UL),
              "streamless: command depth respects the optical reserve", line);
    Check(FakeLe.Violations == 0, "no lower-edge operation in a wrong context", line);
    Check(ClFhViolations() == 0, "no violation of the beside edge", line);
    Check(PipesOpen() == 0, "every pipe closed", line);
    if (ExpectKept)
        Check(ClFhMemLive == 1, "the instance's memory kept, nothing else", line);
    else
        Check(ClFhMemLive == 0, "no memory left", line);
    ExpectKept = 0;
    if (FakeLe.Violations != 0)
        printf("   lower edge: %s\n", FakeLe.LastViolation);
    for (i = 0; i < ClFhViolations() && i < 4; i++) {
        int svc, why;

        if (ClFhViolationAt(i, &svc, &why))
            printf("   beside edge: %s, %s\n", ClFhServiceName(svc), ClFhWhyName(why));
    }
}

static void Stats(RDCUUAS_STATS *s)
{
    memset(s, 0, sizeof(*s));
    if (Inst == NULL)
        return;
    ClFhEnter(&Host, CLFH_ENT_WORK);
    RdcuUasStats(Inst, s);
    ClFhLeave(&Host, CLFH_ENT_WORK);
}

static void LunInfo(RDCUUAS_LUN_INFO *li)
{
    memset(li, 0, sizeof(*li));
    if (Inst == NULL)
        return;
    ClFhEnter(&Host, CLFH_ENT_WORK);
    RdcuUasLunInfo(Inst, li);
    ClFhLeave(&Host, CLFH_ENT_WORK);
}

/* The failure ring (record 0037, section 17.3), read as the front end
   reads it. */
static RDCUUAS_FAILS Fl;

static void Fails(void)
{
    memset(&Fl, 0, sizeof(Fl));
    if (Inst == NULL)
        return;
    ClFhEnter(&Host, CLFH_ENT_WORK);
    RdcuUasFailures(Inst, &Fl);
    ClFhLeave(&Host, CLFH_ENT_WORK);
}

/* The n-th entry noted since Attach (from 0), NULL when not noted yet or
   overwritten. */
static const RDCUUAS_FAIL *FailAt(ULONG n)
{
    if (n >= Fl.Count || Fl.Count - n > RDCUUAS_FAIL_RECORDS)
        return NULL;
    return &Fl.Entry[n % RDCUUAS_FAIL_RECORDS];
}

/* How many entries still in the ring carry event. */
static int FailEvents(ULONG event)
{
    ULONG n;
    int c = 0;

    for (n = 0; n < Fl.Count; n++)
        if (FailAt(n) != NULL && FailAt(n)->Event == event)
            c++;
    return c;
}

/* The fake host's clock, read as the host reads it. */
static ULONG Now(void)
{
    int saved = ClFhContext();
    ULONG t;

    ClFhSetContext(CLFH_CTX_WORK);
    t = RdcuClClockMs();
    ClFhSetContext(saved);
    return t;
}

/* ------------------------------------------------------------------ */
/* Attach and detach                                                  */
/* ------------------------------------------------------------------ */

static ULONG TestScan(UAS_ALT_SCAN *scan, const UCHAR *cfg, ULONG length, ULONG offset)
{
    ULONG status;

    status = UasAlternateBegin(scan, cfg, length, offset, 1);
    while (status == UAS_CFG_MORE) {
        status = UasAlternateStep(scan, 1);
    }
    return status;
}

static void TestAlternateBegin(void)
{
    UCHAR config[128];
    UAS_ALT_SCAN scan;
    ULONG length;

    Start(FALSE);
    length = FakeLe.ConfigLength;
    /* A departed generation need not have accessible descriptor storage. */
    CHECK(UasAlternateBegin(&scan, NULL, length, 32, 0) == UAS_CFG_STALE);
    CHECK(UasAlternateBegin(&scan, FakeLe.Config, length, 9, 1) == UAS_CFG_NO_INTERFACE);

    memcpy(config, FakeLe.Config, length);
    config[33] = 0xFF;
    CHECK(UasAlternateBegin(&scan, config, length, 32, 1) == UAS_CFG_MALFORMED);
    config[33] = FakeLe.Config[33];
    config[0] = 8;
    CHECK(UasAlternateBegin(&scan, config, length, 32, 1) == UAS_CFG_MALFORMED);
}

static void TestAlternateStep(void)
{
    UCHAR config[128];
    UAS_ALT_SCAN scan;
    ULONG length;
    UCHAR reservedBit;

    Start(FALSE);
    length = FakeLe.ConfigLength;
    memcpy(config, FakeLe.Config, length);
    /* An unrelated descriptor isolates the length guard from type checks.
       Step once so a failure to advance ends in an assertion. */
    config[41] = 0;
    config[42] = 0xFF;
    CHECK(UasAlternateBegin(&scan, config, length, 32, 1) == UAS_CFG_MORE);
    CHECK(UasAlternateStep(&scan, 1) == UAS_CFG_MALFORMED && scan.Offset == 41);

    config[41] = 1;
    CHECK(UasAlternateBegin(&scan, config, length, 32, 1) == UAS_CFG_MORE);
    CHECK(UasAlternateStep(&scan, 1) == UAS_CFG_MALFORMED && scan.Offset == 41);

    memcpy(config, FakeLe.Config, length);
    config[43] = 0;
    CHECK(TestScan(&scan, config, length, 32) == UAS_CFG_BAD_PIPES);
    for (reservedBit = 0x10; reservedBit <= 0x40; reservedBit <<= 1) {
        config[43] = FakeLe.Config[43] | reservedBit;
        CHECK(TestScan(&scan, config, length, 32) == UAS_CFG_BAD_PIPES);
    }
    config[43] = FakeLe.Config[43];
    config[46] = 0;
    CHECK(TestScan(&scan, config, length, 32) == UAS_CFG_BAD_PIPES);
    config[46] = FakeLe.Config[46];

    config[50] = 0;
    CHECK(TestScan(&scan, config, length, 32) == UAS_CFG_BAD_PIPES);
    config[50] = 5;
    CHECK(TestScan(&scan, config, length, 32) == UAS_CFG_BAD_PIPES);

    memcpy(config + 41, FakeLe.Config + 48, 4);
    CHECK(UasAlternateBegin(&scan, config, length, 32, 1) == UAS_CFG_MORE);
    CHECK(UasAlternateStep(&scan, 1) == UAS_CFG_BAD_PIPES);

    Start(TRUE);
    length = FakeLe.ConfigLength;
    memcpy(config, FakeLe.Config, length);
    /* Put a second companion where the first endpoint's Pipe Usage was. */
    memcpy(config + 66, FakeLe.Config + 60, 6);
    CHECK(UasAlternateBegin(&scan, config, length, 44, 1) == UAS_CFG_MORE);
    CHECK(UasAlternateStep(&scan, 1) == UAS_CFG_MORE);
    CHECK(UasAlternateStep(&scan, 1) == UAS_CFG_MORE);
    CHECK(UasAlternateStep(&scan, 1) == UAS_CFG_MALFORMED);
}

static void TestValidatedAttach(void)
{
    static UCHAR config[65535];
    static const UCHAR duplicate[] = {7, 5, 0x05, 2, 0, 2, 0, 4, 0x24, 1, 0};
    static const UCHAR extra[] = {7, 5, 0x85, 2, 0, 2, 0};
    static const UCHAR unrelated[] = {2, 0xFF};
    static const ULONG offsets[] = {43, 44, 65, 41};
    static const UCHAR values[] = {0x81, 3, 0x82, 6};
    UCHAR small[128];
    UAS_ALT_SCAN scan;
    UAS_ALTERNATE selected;
    ULONG offset;
    ULONG at;
    ULONG firstPipe;
    ULONG length;
    ULONG i;

    /* With another usable UAS alternate first, attach must still use the
       chosen alternate's original descriptors at the far end. */
    Start(FALSE);
    memcpy(config, FakeLe.Config, FakeLe.ConfigLength);
    offset = FakeLe.ConfigLength;
    memcpy(config + offset, FakeLe.Config + 32, 9);
    config[offset + 3] = 2;
    firstPipe = sizeof(config) - 44;
    for (at = offset + 9; at < firstPipe; at += config[at]) {
        config[at] = (UCHAR)((firstPipe - at > 254) ? 254 : firstPipe - at);
        config[at + 1] = 0xFF;
    }
    memcpy(config + firstPipe, FakeLe.Config + 41, 44);
    config[2] = config[3] = 0xFF;
    CHECK(TestScan(&scan, config, sizeof(config), offset) == UAS_CFG_OK);
    selected = scan.Alternate;
    CHECK(selected.Endpoint[0] == config + firstPipe);
    CHECK(selected.Endpoint[3] == config + firstPipe + 33);

    FakeLe.Config = config;
    FakeLe.ConfigLength = sizeof(config);
    CHECK(AttachSelection(&selected, 1) == RDCUCL_OK);
    CHECK(Inst != NULL && PipesOpen() == 4 && FakeLe.Dev.Alt[0] == 2);
    Done(__LINE__);

    Start(FALSE);
    FakeLe.ConfigLength = sizeof(config);
    CHECK(AttachSelection(&selected, 1) == RDCUCL_E_PARAM);
    CHECK(Inst == NULL && !FakeLe.Dev.Selected[0]);

    Start(FALSE);
    FakeLe.Config = config;
    FakeLe.ConfigLength = sizeof(config) - 1;
    CHECK(AttachSelection(&selected, 1) == RDCUCL_E_PARAM);
    CHECK(Inst == NULL && !FakeLe.Dev.Selected[0]);

    Start(FALSE);
    FakeLe.Config = config;
    FakeLe.ConfigLength = sizeof(config);
    CHECK(AttachSelection(&selected, 2) == RDCUCL_E_PARAM);
    CHECK(Inst == NULL && !FakeLe.Dev.Selected[0]);

    Start(FALSE);
    FakeLe.Config = config;
    FakeLe.ConfigLength = sizeof(config);
    FakeLe.Dev.Gone = TRUE;
    CHECK(AttachSelection(&selected, 0) == RDCUCL_E_GONE);
    CHECK(Inst == NULL && !FakeLe.Dev.Selected[0]);

    config[sizeof(config) - 4] = 5;
    CHECK(TestScan(&scan, config, sizeof(config), offset) == UAS_CFG_MALFORMED);
    config[sizeof(config) - 4] = 4;
    CHECK(TestScan(&scan, config, sizeof(config) - 1, offset) == UAS_CFG_MALFORMED);

    Start(FALSE);
    length = FakeLe.ConfigLength;
    for (i = 0; i < sizeof(values); i++) {
        memcpy(small, FakeLe.Config, length);
        small[offsets[i]] = values[i];
        CHECK(TestScan(&scan, small, length, 32) ==
              (i == 3 ? (ULONG)UAS_CFG_MALFORMED : (ULONG)UAS_CFG_BAD_PIPES));
    }
    memcpy(small, FakeLe.Config, length);
    memcpy(small + length, duplicate, sizeof(duplicate));
    length += sizeof(duplicate);
    small[2] = (UCHAR)length;
    small[36] = 5;
    CHECK(TestScan(&scan, small, length, 32) == UAS_CFG_BAD_PIPES);
    small[36] = 4;
    CHECK(TestScan(&scan, small, length, 32) == UAS_CFG_BAD_PIPES);

    CHECK(UasAlternateBegin(&scan, config, sizeof(config), offset, 1) == UAS_CFG_MORE);
    CHECK(UasAlternateStep(&scan, 1) == UAS_CFG_MORE);
    at = scan.Offset;
    /* The host checkpoint invalidates the descriptor storage. */
    scan.Alternate.Config = NULL;
    CHECK(UasAlternateStep(&scan, 0) == UAS_CFG_STALE && scan.Offset == at);
    CHECK(UasAlternateStep(&scan, 1) == UAS_CFG_STALE);

    /* A replacement configuration with a live, different generation is
       seen at the checkpoint: the scan's own storage is cleared to zeros,
       so a read of it would return malformed, not stale. */
    Start(FALSE);
    length = FakeLe.ConfigLength;
    memcpy(small, FakeLe.Config, length);
    CHECK(UasAlternateBegin(&scan, small, length, 32, 1) == UAS_CFG_MORE);
    CHECK(UasAlternateStep(&scan, 1) == UAS_CFG_MORE);
    at = scan.Offset;
    memset(small, 0, sizeof(small));
    CHECK(UasAlternateStep(&scan, 2) == UAS_CFG_STALE && scan.Offset == at);
    CHECK(UasAlternateStep(&scan, 2) == UAS_CFG_STALE && scan.Offset == at);
    CHECK(UasAlternateStep(&scan, 1) == UAS_CFG_STALE && scan.Offset == at);
    CHECK(scan.Alternate.Status == UAS_CFG_STALE);

    /* UAS 1.0, 5.3.3: each endpoint's Pipe Usage descriptor follows it
       (after its companion). A fifth endpoint with no usage after the four
       pairs, and one before them, both with bNumEndpoints 5, are refused. */
    length = FakeLe.ConfigLength;
    memcpy(small, FakeLe.Config, length);
    memcpy(small + length, extra, sizeof(extra));
    small[2] = (UCHAR)(length + sizeof(extra));
    small[36] = 5;
    CHECK(TestScan(&scan, small, length + sizeof(extra), 32) == UAS_CFG_BAD_PIPES);
    memcpy(small, FakeLe.Config, 41);
    memcpy(small + 41, extra, sizeof(extra));
    memcpy(small + 41 + sizeof(extra), FakeLe.Config + 41, length - 41);
    small[2] = (UCHAR)(length + sizeof(extra));
    small[36] = 5;
    CHECK(TestScan(&scan, small, length + sizeof(extra), 32) == UAS_CFG_BAD_PIPES);

    Start(TRUE);
    CHECK(TestScan(&scan, FakeLe.Config, FakeLe.ConfigLength, 44) == UAS_CFG_OK);
    CHECK(scan.Alternate.Info.MaxStreams[1] == 32);
    CHECK(AttachSelection(&scan.Alternate, 1) == RDCUCL_OK);
    CHECK(Inst != NULL && PipesOpen() == 4 && FakeLe.Dev.Alt[0] == 1);
    Done(__LINE__);

    /* USB 3.2, 9.6.7: the companion follows its endpoint immediately. One
       placed after an unrelated descriptor is refused. */
    Start(TRUE);
    length = FakeLe.ConfigLength;
    CHECK(FakeLe.Config[70] == 7 && FakeLe.Config[72] == 0x82 &&
          FakeLe.Config[77] == 6 && FakeLe.Config[78] == 0x30 && FakeLe.Config[80] == 5);
    memcpy(small, FakeLe.Config, 77);
    memcpy(small + 77, unrelated, sizeof(unrelated));
    memcpy(small + 77 + sizeof(unrelated), FakeLe.Config + 77, length - 77);
    small[2] = (UCHAR)(length + sizeof(unrelated));
    CHECK(TestScan(&scan, small, length + sizeof(unrelated), 44) == UAS_CFG_MALFORMED);

    /* Omit only the status endpoint's companion. */
    memcpy(small, FakeLe.Config, 77);
    memcpy(small + 77, FakeLe.Config + 83, length - 83);
    small[2] = (UCHAR)(length - 6);
    CHECK(TestScan(&scan, small, length - 6, 44) == UAS_CFG_MALFORMED);

    /* MaxStreams 16 is the largest bulk value; 17 and above are reserved
       and refused, as the lower edge's stream count refuses them. */
    memcpy(small, FakeLe.Config, length);
    small[80] = 16;
    CHECK(TestScan(&scan, small, length, 44) == UAS_CFG_OK);
    CHECK(scan.Alternate.Info.MaxStreams[1] == 0x10000UL);
    small[80] = 17;
    CHECK(TestScan(&scan, small, length, 44) == UAS_CFG_MALFORMED);
    small[80] = 0x1F;
    CHECK(TestScan(&scan, small, length, 44) == UAS_CFG_MALFORMED);
    Done(__LINE__);

    /* The descriptor scan has no link speed; validated attach does. */
    Start(FALSE);
    FakeLe.Dev.Speed = RDCUCL_SPEED_SUPER;
    CHECK(TestScan(&scan, FakeLe.Config, FakeLe.ConfigLength, 32) == UAS_CFG_OK);
    CHECK(!scan.Alternate.Info.SuperSpeed);
    CHECK(AttachSelection(&scan.Alternate, 1) == RDCUCL_E_NOT_SUPPLIED);
    CHECK(AttachLeft == NULL && !FakeLe.Dev.Selected[0]);
    CHECK(FakeLe.PipeOpenCount == 0);
    Done(__LINE__);

    /* The legacy failure scenarios through the validated entry: nothing
       left, the result cleared and the interface back at alternate 0. */
    Start(TRUE);
    FakeLe.StreamsLimit = 1;
    CHECK(TestScan(&scan, FakeLe.Config, FakeLe.ConfigLength, 44) == UAS_CFG_OK);
    AttachLeft = NULL;
    CHECK(AttachSelection(&scan.Alternate, 1) == RDCUCL_E_NOT_SUPPLIED);
    CHECK(AttachLeft == NULL && PipesOpen() == 0 && FakeLe.Dev.Alt[0] == 0);
    CHECK(Fk.Commands == 0);
    Done(__LINE__);

    Start(FALSE);
    CHECK(TestScan(&scan, FakeLe.Config, FakeLe.ConfigLength, 32) == UAS_CFG_OK);
    Fk.ReportFails = 0;
    Fk.Off = TRUE;
    at = Now();
    AttachLeft = NULL;
    CHECK(AttachSelection(&scan.Alternate, 1) == RDCUCL_E_TIMEOUT);
    CHECK(Now() - at >= 10000UL);
    Fk.Off = FALSE;
    CHECK(AttachLeft == NULL && PipesOpen() == 0 && FakeLe.Dev.Alt[0] == 0);
    Done(__LINE__);

    Start(FALSE);
    FakeLe.MaxTransfer = 32;        /* fits the command pipe, not the status pipe */
    CHECK(TestScan(&scan, FakeLe.Config, FakeLe.ConfigLength, 32) == UAS_CFG_OK);
    AttachLeft = NULL;
    CHECK(AttachSelection(&scan.Alternate, 1) == RDCUCL_E_PARAM);
    CHECK(AttachLeft == NULL && PipesOpen() == 0 && FakeLe.Dev.Alt[0] == 0);
    CHECK(FakeLe.PipeOpenCount == 1 && FakeLe.PipeCloseCount == 1);
    Done(__LINE__);
}

static void TestAttach(void)
{
    RDCUUAS_LUN_INFO li;
    RDCUCL_PIPE *p;

    Start(FALSE);
    Fk.Qualifier[1] = 0;
    CHECK(Attach(FALSE) == RDCUCL_OK);
    CHECK(Inst != NULL);
    CHECK(PipesOpen() == 4);
    CHECK(FakeLe.Dev.Alt[0] == 1);
    p = FkPipe(0x01);
    CHECK(p != NULL && p->Caps.Transfers == 2 && p->Caps.MaxLength == 32);
    p = FkPipe(0x82);
    CHECK(p != NULL && p->Caps.Transfers == 1 && p->Caps.MaxLength == 288);
    p = FkPipe(0x83);
    CHECK(p != NULL && p->Caps.Transfers == 1 && p->Caps.MaxLength == FakeLe.MaxTransfer);
    LunInfo(&li);
    CHECK(li.Count == 2 && li.Lun[0] == 0 && li.Lun[1] == 1);
    CHECK(li.Streamed == FALSE);
    CHECK(li.MaxTransfer == FakeLe.MaxTransfer);
    CHECK(memcmp(li.Inquiry[0] + 8, "RDC     ", 8) == 0);
    CHECK(Fk.Commands == 3);        /* REPORT LUNS, two INQUIRYs */
    CHECK(Host.TimerPending);
    CHECK(FkLive() == 0);
    Done(__LINE__);

    /* A unit with a peripheral qualifier other than 0 is not made. */
    Start(FALSE);
    Fk.LunCount = 3;
    Fk.LunList[2] = 2;
    Fk.Qualifier[1] = 3;
    CHECK(Attach(FALSE) == RDCUCL_OK);
    LunInfo(&li);
    CHECK(li.Count == 2 && li.Lun[0] == 0 && li.Lun[1] == 2);
    Done(__LINE__);

    /* REPORT LUNS refused twice, answered the third time. */
    Start(FALSE);
    Fk.ReportFails = 2;
    CHECK(Attach(FALSE) == RDCUCL_OK);
    LunInfo(&li);
    CHECK(li.Count == 2);
    Done(__LINE__);

    /* REPORT LUNS never answered: LUN 0 alone, as uasReportLuns falls back. */
    Start(FALSE);
    Fk.ReportFails = 3;
    CHECK(Attach(FALSE) == RDCUCL_OK);
    LunInfo(&li);
    CHECK(li.Count == 1 && li.Lun[0] == 0);
    Done(__LINE__);

    /* The largest command is the layer below's answer: 32 KiB here. */
    Start(FALSE);
    FakeLe.MaxTransfer = 32768;
    CHECK(Attach(FALSE) == RDCUCL_OK);
    LunInfo(&li);
    CHECK(li.MaxTransfer == 32768);
    CHECK(FkPipe(0x04) != NULL && FkPipe(0x04)->Caps.MaxLength == 32768);
    ReqInit(0, 0, 0x28, 1);
    Req[0].R.Length = 32768 + 512;
    CHECK(Submit(0) == RDCUCL_E_PARAM);
    memset(&Req[0], 0, sizeof(Req[0]));
    Done(__LINE__);
}

static void TestCommandSize(void)
{
    static UCHAR buffer[0x200001];
    static const ULONG sizes[] = { 65536, 131072, 262144, 524288, 1048576, 2097152, 4194304 };
    RDCUUAS_LUN_INFO li;
    ULONG i, bytes;
    BOOLEAN streams;

    for (i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
        streams = (BOOLEAN)(sizes[i] >= 1048576);
        Start(streams);
        FakeLe.MaxTransfer = sizes[i];
        FakeLe.NoMaxTransfer = (BOOLEAN)(i == 0);
        bytes = sizes[i] > RDCUUAS_COMMAND_MAX ? RDCUUAS_COMMAND_MAX : sizes[i];
        CHECK(Attach(streams) == RDCUCL_OK);
        LunInfo(&li);
        CHECK(li.MaxTransfer == bytes);
        CHECK(FkPipe(0x83) != NULL && FkPipe(0x83)->Caps.MaxLength == bytes);
        ReqInit(0, 0, 0x28, bytes / 512);
        Req[0].R.Buffer = buffer;
        Req[0].R.Length = bytes + 1;
        CHECK(Submit(0) == RDCUCL_E_PARAM);
        Req[0].R.Length = bytes;
        CHECK(Submit(0) == RDCUCL_OK);
        Settle();
        CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_SUCCESS &&
              Req[0].R.Transferred == bytes);
        Done(__LINE__);
    }
}

/* The same match that WhInterface uses must reach Attach before discovery. */
static void TestStoreJet(BOOLEAN superSpeed)
{
    RDCUCL_DEV_INFO info;
    RDCUUAS_LUN_INFO li;
    RDCUCL_PIPE *p;
    RDCUCL_STATUS st;
    ULONG n = 99;
    ULONG streams = superSpeed ? 31 : 0;

    Start(superSpeed);
    FakeLe.Device = SjDevice;
    FakeLe.Config = superSpeed ? SjSuper : SjHigh;
    FakeLe.ConfigLength = superSpeed ? sizeof(SjSuper) : sizeof(SjHigh);
    Fk.EpCommand = 0x04;
    Fk.EpStatus = 0x83;
    Fk.EpIn = 0x81;
    Fk.EpOut = 0x02;
    RdcuClDevInfo(FakeLeDev(), &info);
    st = RdcuClWmMatch(&RdcuUasClass, &info, &n);
    CHECK(st == RDCUCL_OK && n == 0);
    if (st != RDCUCL_OK) {
        Done(__LINE__);
        return;
    }
    CHECK(Attach(superSpeed) == RDCUCL_OK);
    CHECK(FakeLe.Dev.Alt[0] == 1 && PipesOpen() == 4);
    p = FkPipe(0x04);
    CHECK(p != NULL && p->Streams == 0);
    p = FkPipe(0x83);
    CHECK(p != NULL && p->Streams == streams && p->MaxStreams == (superSpeed ? 32UL : 0UL));
    p = FkPipe(0x81);
    CHECK(p != NULL && p->Streams == streams);
    p = FkPipe(0x02);
    CHECK(p != NULL && p->Streams == streams);
    LunInfo(&li);
    CHECK(li.Count == 2 && li.Streamed == superSpeed);
    CHECK(Fk.Commands == 3 && memcmp(li.Inquiry[0] + 8, "RDC     ", 8) == 0);
    Done(__LINE__);
}

/* SuperSpeed descriptors at High Speed (record 0052, section 5): a bulk
   pipe of the UAS alternate above 512 bytes is not opened, the attach
   refused with nothing selected; one of the Bulk-Only alternate, which the
   engine does not open, does not matter. */
static void TestHighOver512(void)
{
    static UCHAR cfg[sizeof(SjHigh)];

    Start(FALSE);
    FakeLe.Device = SjDevice;
    FakeLe.Config = SjSuper;
    FakeLe.ConfigLength = sizeof(SjSuper);
    Fk.EpCommand = 0x04;
    Fk.EpStatus = 0x83;
    Fk.EpIn = 0x81;
    Fk.EpOut = 0x02;
    CHECK(FakeLe.Dev.Speed == RDCUCL_SPEED_HIGH);
    CHECK(Attach(FALSE) == RDCUCL_E_NOT_SUPPLIED);
    CHECK(PipesOpen() == 0 && FakeLe.Dev.Alt[0] == 0 && Fk.Commands == 0);
    Done(__LINE__);

    /* one pipe of the UAS alternate at 513: refused */
    memcpy(cfg, SjHigh, sizeof(cfg));
    CHECK(cfg[74] == 7 && cfg[75] == 5 && cfg[76] == 0x04 && cfg[78] == 0x00 && cfg[79] == 0x02);
    cfg[78] = 0x01;
    Start(FALSE);
    FakeLe.Device = SjDevice;
    FakeLe.Config = cfg;
    FakeLe.ConfigLength = sizeof(cfg);
    Fk.EpCommand = 0x04;
    Fk.EpStatus = 0x83;
    Fk.EpIn = 0x81;
    Fk.EpOut = 0x02;
    CHECK(Attach(FALSE) == RDCUCL_E_NOT_SUPPLIED);
    CHECK(PipesOpen() == 0 && FakeLe.Dev.Alt[0] == 0 && Fk.Commands == 0);
    Done(__LINE__);

    /* the Bulk-Only alternate's pipe at 1024, the UAS pipes at 512: attached */
    memcpy(cfg, SjHigh, sizeof(cfg));
    CHECK(cfg[18] == 7 && cfg[19] == 5 && cfg[20] == 0x81 && cfg[23] == 0x02);
    cfg[23] = 0x04;
    Start(FALSE);
    FakeLe.Device = SjDevice;
    FakeLe.Config = cfg;
    FakeLe.ConfigLength = sizeof(cfg);
    Fk.EpCommand = 0x04;
    Fk.EpStatus = 0x83;
    Fk.EpIn = 0x81;
    Fk.EpOut = 0x02;
    CHECK(Attach(FALSE) == RDCUCL_OK);
    CHECK(FakeLe.Dev.Alt[0] == 1 && PipesOpen() == 4);
    Done(__LINE__);
}

static void TestAttachRefused(void)
{
    /* SuperSpeed with no streams from the layer below, and with one: fewer
       than 2, UAS cannot run (record 0012, section 4.8; question 124). */
    Start(TRUE);
    FakeLe.StreamsLimit = 0;
    CHECK(Attach(TRUE) == RDCUCL_E_NOT_SUPPLIED);
    CHECK(PipesOpen() == 0 && FakeLe.Dev.Alt[0] == 0);
    CHECK(Fk.Commands == 0);
    Done(__LINE__);
    Start(TRUE);
    FakeLe.StreamsLimit = 1;
    CHECK(Attach(TRUE) == RDCUCL_E_NOT_SUPPLIED);
    CHECK(PipesOpen() == 0 && FakeLe.Dev.Alt[0] == 0);
    CHECK(Fk.Commands == 0);
    Done(__LINE__);

    /* No UAS alternate. */
    Start(FALSE);
    FakeLe.Config = FkConfigBotOnly;
    FakeLe.ConfigLength = FkConfigBotOnlyLength;
    CHECK(Attach(FALSE) == RDCUCL_E_NOT_SUPPLIED);
    CHECK(PipesOpen() == 0);
    Done(__LINE__);

    /* REPORT LUNS taken and never answered: the attach fails when its
       bound passes, with nothing left and the interface at alternate 0. */
    Start(FALSE);
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.ScriptLength = 0;
    {
        ULONG before = Now();

        Fk.ReportFails = 0;
        /* REPORT LUNS takes no script entry; a silent device is made by
           switching the device off for the whole attach */
        Fk.Off = TRUE;
        CHECK(Attach(FALSE) == RDCUCL_E_TIMEOUT);
        CHECK(Now() - before >= 10000UL);
        Fk.Off = FALSE;
    }
    CHECK(PipesOpen() == 0 && FakeLe.Dev.Alt[0] == 0);
    Done(__LINE__);

    /* The command pipe opens before the status pipe fails. */
    Start(FALSE);
    FakeLe.MaxTransfer = 32;        /* fits the command pipe, not the status pipe */
    CHECK(Attach(FALSE) == RDCUCL_E_PARAM);
    CHECK(PipesOpen() == 0 && FakeLe.Dev.Alt[0] == 0);
    CHECK(FakeLe.PipeOpenCount == 1 && FakeLe.PipeCloseCount == 1);
    Done(__LINE__);
}

/* ------------------------------------------------------------------ */
/* Commands                                                           */
/* ------------------------------------------------------------------ */

#ifdef RDCU_IOS_PERF
/* Host work; the fixture supplies the locks through the normal engine calls. */
static void TestPerfStatusLink(BOOLEAN streamed)
{
    RDCU_IOTICK final;
    int i;

    Start(streamed);
    CHECK(Attach(streamed) == RDCUCL_OK);
    PerfEnabled = 1;
    PerfStatusStamp = 100;
    memset(PerfKinds, 0, sizeof(PerfKinds));
    for (i = 0; i < 2; i++) {
        ReqInit(i, 0, 0x28, 2);
        Req[i].R.PerfTrack = i == 0;
        Req[i].R.PerfRoute.Start = 1;
        CHECK(Submit(i) == RDCUCL_OK);
        Settle();
        CHECK(Req[i].Done == 1 && Req[i].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    }
    final = streamed ? 101 : 102;
    CHECK(Req[0].R.PerfRoute.FinalStatus == final);
    CHECK(Req[0].R.PerfRoute.PreviousStatus == 0);
    CHECK(Req[1].R.PerfRoute.PreviousStatus == final);
    CHECK(PerfPrevious == final && PerfFirst == Req[1].R.PerfRoute.First &&
          PerfFirst > final);
    CHECK(Req[1].R.PerfRoute.FinalStatus == (streamed ? 102 : 104));
    CHECK(PerfKinds[RDCU_IP_URB_COMMAND] == 2);
    CHECK(PerfKinds[RDCU_IP_URB_DATA] == 2);
    CHECK(PerfKinds[RDCU_IP_URB_STATUS] == (streamed ? 2UL : 4UL));
    PerfEnabled = 0;
    Done(__LINE__);
}
#endif

static void TestCommands(void)
{
    RDCUUAS_STATS s;
    ULONG i;
    int ok;

    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);

    /* A read: READ READY releases the data phase, then SENSE GOOD. */
    ReqInit(0, 0, 0x28, 2);
    CHECK(Submit(0) == RDCUCL_OK);
    CHECK(Req[0].Done == 0);
    Settle();
    CHECK(Req[0].Done == 1);
    CHECK(Req[0].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    CHECK(Req[0].R.Transferred == 1024 && Req[0].R.ScsiStatus == 0);
    for (i = 0, ok = 1; i < 1024; i++)
        if (Req[0].Buf[i] != (UCHAR)i)
            ok = 0;
    CHECK(ok);

    /* A write: WRITE READY, the data out, SENSE GOOD. */
    ReqInit(1, 1, 0x2A, 1);
    memset(Req[1].Buf, 0x5A, 512);
    CHECK(Submit(1) == RDCUCL_OK);
    Settle();
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    CHECK(Fk.WriteLength == 512 && Fk.WriteData[0] == 0x5A && Fk.WriteData[511] == 0x5A);

    /* No data phase. */
    ReqInit(2, 0, 0x00, 0);
    CHECK(Submit(2) == RDCUCL_OK);
    Settle();
    CHECK(Req[2].Done == 1 && Req[2].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    CHECK(Req[2].R.Transferred == 0);

    /* A short read: DATA_OVERRUN with the bytes moved (UasSrbStatus). */
    Fk.Script[0] = FK_ACT_SHORT;
    Fk.ScriptLength = 1;
    Fk.ScriptAt = 0;
    Fk.ShortBy = 100;
    ReqInit(3, 0, 0x28, 1);
    CHECK(Submit(3) == RDCUCL_OK);
    Settle();
    CHECK(Req[3].Done == 1 && Req[3].R.SrbStatus == RDCUUAS_SRB_DATA_OVERRUN);
    CHECK(Req[3].R.Transferred == 412);

    Stats(&s);
    CHECK(s.Counters[RDCUUAS_CTR_COMMANDS] == 3 + 4);
    CHECK(s.TagsInUse == 0 && s.Quarantined == 0 && !s.Dead);
    CHECK(FkLive() == 0);
    Done(__LINE__);
}

static void TestQueue(void)
{
    int i;

    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    for (i = 0; i < 5; i++) {
        ReqInit(i, (ULONG)(i & 1), 0x28, 1);
        CHECK(Submit(i) == RDCUCL_OK);
    }
    /* One command in flight: one COMMAND IU posted, the rest queued. */
    CHECK(FkPipe(0x01) != NULL && FkPipe(0x01)->Queued == 1);
    Settle();
    for (i = 0; i < 5; i++)
        CHECK(Req[i].Done == 1 && Req[i].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    CHECK(Fk.Commands == 3 + 5);
    Done(__LINE__);
}

static void TestCheckCondition(void)
{
    RDCUUAS_STATS s;

    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);

    /* CHECK CONDITION before any data: the sense copied. */
    Fk.Script[0] = FK_ACT_CHECK;
    Fk.ScriptLength = 1;
    ReqInit(0, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    CHECK(Req[0].Done == 1);
    CHECK(Req[0].R.SrbStatus == (RDCUUAS_SRB_ERROR | RDCUUAS_SRB_AUTOSENSE_VALID));
    CHECK(Req[0].R.ScsiStatus == UAS_SCSI_CHECK_CONDITION);
    CHECK(Req[0].R.SenseLength == 18 && Req[0].Sense[0] == 0x70 &&
          Req[0].Sense[2] == 0x05 && Req[0].Sense[12] == 0x24);
    CHECK(Req[0].R.Transferred == 0);

    /* The sense cut to the room the host gave. */
    Fk.Script[1] = FK_ACT_CHECK;
    Fk.ScriptLength = 2;
    ReqInit(1, 0, 0x00, 0);
    Req[1].R.SenseRoom = 8;
    CHECK(Submit(1) == RDCUCL_OK);
    Settle();
    CHECK(Req[1].Done == 1 && Req[1].R.SenseLength == 8);

    /* No sense wanted. */
    Fk.Script[2] = FK_ACT_CHECK;
    Fk.ScriptLength = 3;
    ReqInit(2, 0, 0x00, 0);
    Req[2].R.Flags = RDCUUAS_RF_NO_SENSE;
    CHECK(Submit(2) == RDCUCL_OK);
    Settle();
    CHECK(Req[2].Done == 1 && Req[2].R.SrbStatus == RDCUUAS_SRB_ERROR &&
          Req[2].R.SenseLength == 0);

    /* READY, then CHECK CONDITION with the data transfer posted: the data
       transfer cancelled (RdcuClXferCancel, its target alone on its pipe),
       the command ended once. */
    Fk.Script[3] = FK_ACT_CHECK_READY;
    Fk.ScriptLength = 4;
    ReqInit(3, 0, 0x28, 1);
    CHECK(Submit(3) == RDCUCL_OK);
    Settle();
    CHECK(Req[3].Done == 1);
    CHECK(Req[3].R.SrbStatus == (RDCUUAS_SRB_ERROR | RDCUUAS_SRB_AUTOSENSE_VALID));
    CHECK(FakeLe.CancelWorks >= 1);
    CHECK(FkPipe(0x83) != NULL && FkPipe(0x83)->Accepted == 0);

    Stats(&s);
    CHECK(s.Counters[RDCUUAS_CTR_SENSE] == 4);
    CHECK(s.TagsInUse == 0);
    /* each in the failure ring: event 1, the sense as the request got it */
    Fails();
    CHECK(Fl.Count == 4 && FailEvents(RDCUUAS_FAIL_E_SENSE) == 4);
    if (FailAt(0) != NULL) {
        const RDCUUAS_FAIL *f = FailAt(0);

        CHECK(f->Origin == RDCUUAS_FAIL_O_CLASS && f->Opcode == 0x28 && f->Tag != 0);
        CHECK(f->SrbStatus == RDCUUAS_SRB_ERROR && f->ScsiStatus == UAS_SCSI_CHECK_CONDITION);
        CHECK(f->SenseLength == 18 && f->Sense[0] == 0x70 && f->Sense[2] == 0x05 && f->Sense[12] == 0x24);
        CHECK(f->Length == 512 && f->TimeoutS == 0);
        CHECK(f->SlotState == 2 && (f->Xfers & RDCUUAS_FAIL_X_FINAL) != 0);
    }
    CHECK(FailAt(1) != NULL && FailAt(1)->SenseLength == 8 && FailAt(1)->Length == 0);
    CHECK(FailAt(2) != NULL && FailAt(2)->SenseLength == 0);
    CHECK(FailAt(3) != NULL && (FailAt(3)->Xfers & RDCUUAS_FAIL_X_DATA_POSTED) != 0);
    Done(__LINE__);

    /* The same with a lower edge that cancels collaterally (record 0012,
       section 4.4): harmless, the data transfer being alone on its pipe. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    FakeLe.CancelCollateral = TRUE;
    Fk.Script[0] = FK_ACT_CHECK_READY;
    Fk.ScriptLength = 1;
    ReqInit(0, 0, 0x28, 1);
    ReqInit(1, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    CHECK(Submit(1) == RDCUCL_OK);
    Settle();
    CHECK(Req[0].Done == 1 && RDCUUAS_SRB_STATUS(Req[0].R.SrbStatus) == RDCUUAS_SRB_ERROR);
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    Done(__LINE__);
}

static void TestUntimedWriteProof(void)
{
    int streamed;

    for (streamed = 0; streamed < 2; streamed++) {
        Start((BOOLEAN)streamed);
        CHECK(Attach((BOOLEAN)streamed) == RDCUCL_OK);
        Fk.Script[0] = FK_ACT_CHECK_READY;
        Fk.ScriptLength = 1;
        ReqInit(0, 0, 0x2A, 1);
        Req[0].R.Proof.Flags = RDCUST_DISPATCHED;
        CHECK(Submit(0) == RDCUCL_OK);
        Settle();
        CHECK(Req[0].Done == 1 &&
              Req[0].R.SrbStatus == (RDCUUAS_SRB_ERROR | RDCUUAS_SRB_AUTOSENSE_VALID));
        CHECK(FakeLe.CancelWorks == 1 && Req[0].R.Transferred == 0);
        /* Streamless WRITE READY proves progress. The streamed data leg
           was posted without a READY, so its cancel proves only uncertainty. */
        CHECK(Req[0].R.Proof.Flags ==
              (streamed ? RDCUST_UNCERTAIN : RDCUST_PROGRESS | RDCUST_UNCERTAIN));
        Done(__LINE__);
    }
}

static void TestResponse(void)
{
    RDCUUAS_STATS s;

    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_REFUSE;
    Fk.Script[1] = FK_ACT_REFUSE;
    Fk.Script[2] = FK_ACT_REFUSE;
    Fk.ScriptLength = 3;
    ReqInit(0, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_ERROR);
    Fk.RefuseCode = 0x09;           /* INCORRECT LOGICAL UNIT NUMBER */
    ReqInit(1, 0, 0x00, 0);
    CHECK(Submit(1) == RDCUCL_OK);
    Settle();
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_INVALID_LUN);
    Fk.RefuseCode = 0x0A;           /* OVERLAPPED TAG ATTEMPTED */
    ReqInit(2, 0, 0x00, 0);
    CHECK(Submit(2) == RDCUCL_OK);
    Settle();
    CHECK(Req[2].Done == 1 && Req[2].R.SrbStatus == RDCUUAS_SRB_BUSY);
    Stats(&s);
    CHECK(s.Counters[RDCUUAS_CTR_PROTOCOL] == 3);
    CHECK(s.Counters[RDCUUAS_CTR_BUSY] == 0);    /* counted for a SCSI BUSY only (uasFinish) */
    CHECK(s.TagsInUse == 0);
    Fails();
    CHECK(Fl.Count == 3 && FailEvents(RDCUUAS_FAIL_E_REFUSED) == 3);
    CHECK(FailAt(1) != NULL && FailAt(1)->SrbStatus == RDCUUAS_SRB_INVALID_LUN &&
          FailAt(1)->SenseLength == 0);
    Done(__LINE__);

    /* A READY of the wrong direction: a protocol fault, the slot failed,
       recovery owes the device reset: the command ended BUS_RESET, the
       port reset and the pipes restored, the next command run. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_WRONG_READY;
    Fk.ScriptLength = 1;
    ReqInit(0, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    CHECK(Req[0].Done == 1);
    CHECK(Req[0].R.SrbStatus == RDCUUAS_SRB_BUS_RESET);
    Stats(&s);
    CHECK(!s.Dead);
    CHECK(s.Counters[RDCUUAS_CTR_PROTOCOL] == 1);
    CHECK(s.Counters[RDCUUAS_CTR_PORT_RESETS] == 1);
    CHECK(Fk.PortResets == 1 && FakeLe.DevResets == 1 && ResetsBegun == 1);
    CHECK(FakeLe.LastResetKind == RDCUCL_RESET_PORT && FakeLe.LastResetResult == RDCUCL_OK);
    CHECK(PipesOpen() == 4 && FakeLe.Dev.Alt[0] == 1);
    /* Not a contract device, so no recovery phase: the unit's UNIT
       ATTENTION after the reset is the host's to read, then it runs. */
    ReqInit(1, 0, 0x28, 1);
    CHECK(Submit(1) == RDCUCL_OK);
    Settle();
    CHECK(Req[1].Done == 1);
    CHECK(Req[1].R.SrbStatus == (RDCUUAS_SRB_ERROR | RDCUUAS_SRB_AUTOSENSE_VALID));
    CHECK(Req[1].R.SenseLength >= 13 && (Req[1].Sense[2] & 0x0F) == 0x06 && Req[1].Sense[12] == 0x29);
    CHECK(Fk.Turs == 0);
    ReqInit(2, 0, 0x28, 1);
    CHECK(Submit(2) == RDCUCL_OK);
    Settle();
    CHECK(Req[2].Done == 1 && Req[2].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    Done(__LINE__);
}

/* ------------------------------------------------------------------ */
/* Timeouts and task management                                       */
/* ------------------------------------------------------------------ */

#if defined(RDCUUAS_RF_TIMED)
static void TestPreExecutionSenseProof(void)
{
    static const struct {
        UCHAR Sense[14];
        ULONG Length;
        BOOLEAN PreExecution;
    } cases[] = {
        { { 0x72, 0x02, 0x04, 0x01 }, 4, FALSE },
        { { 0x72, 0x02, 0x04, 0x01 }, 8, TRUE },
        { { 0x72, 0x06, 0x29, 0x00 }, 4, FALSE },
        { { 0x72, 0x06, 0x29, 0x00 }, 8, TRUE },
        { { 0x70, 0, 0x02, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x04, 0x01 }, 14, FALSE },
        { { 0x70, 0, 0x02, 0, 0, 0, 0, 6, 0, 0, 0, 0, 0x04, 0x01 }, 14, TRUE }
    };
    FK_IU *iu;
    unsigned int i;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        ULONG length = cases[i].Length;

        Start(FALSE);
        CHECK(Attach(FALSE) == RDCUCL_OK);
        Fk.Script[0] = FK_ACT_SILENT;
        Fk.ScriptLength = 1;
        ReqInit(0, 0, 0x2A, 1);
        Req[0].R.Flags = RDCUUAS_RF_TIMED;
        Req[0].R.Timing.AcceptedMs = Now();
        Req[0].R.Timing.DeadlineMs = Now() + 40000UL;
        Req[0].R.Timing.ActiveMs = 20000UL;
        Req[0].R.Timing.AdmissionMs = 2000UL;
        CHECK(Submit(0) == RDCUCL_OK);
        Settle();
        CHECK(Req[0].Done == 0 && FkLive() == 1 && Fk.StatCount == 0);
        /* End the command with CHECK CONDITION before any WRITE READY. */
        iu = &Fk.StatQ[Fk.StatCount++];
        memset(iu, 0, sizeof(*iu));
        iu->Tag = Fk.LastTag;
        iu->Length = UAS_IU_SENSE_HEADER + length;
        iu->Bytes[0] = UAS_IU_SENSE;
        iu->Bytes[2] = (UCHAR)(iu->Tag >> 8);
        iu->Bytes[3] = (UCHAR)iu->Tag;
        iu->Bytes[6] = UAS_SCSI_CHECK_CONDITION;
        iu->Bytes[15] = (UCHAR)length;
        memcpy(iu->Bytes + UAS_IU_SENSE_HEADER, cases[i].Sense, length);
        Settle();
        CHECK(Req[0].Done == 1 && FkLive() == 0 && Req[0].R.Transferred == 0);
        CHECK(Req[0].R.SrbStatus == (RDCUUAS_SRB_ERROR | RDCUUAS_SRB_AUTOSENSE_VALID) &&
              Req[0].R.SenseLength == length && memcmp(Req[0].Sense, cases[i].Sense, length) == 0);
        CHECK(Req[0].R.Proof.Flags == (RDCUST_DISPATCHED | RDCUST_TASK_ENDED | RDCUST_HANDBACK |
              (cases[i].PreExecution ? RDCUST_NEVER_STARTED : 0)));
        Done(__LINE__);
    }
}

static ULONG ScopeEpoch;
static ULONG ScopeUntil;
static ULONG ScopeCutoffs;
static ULONG ScopePins;

static void ScopeHold(PVOID context)
{
    (void)context;
    ScopePins++;
}

static void ScopeDrop(PVOID context)
{
    (void)context;
    ScopePins--;
}

static void ScopeCutoff(PVOID context, ULONG id, ULONG attempt, ULONG until)
{
    (void)context;
    CHECK(id == 19 && attempt == 2 && ScopePins == 1 && Fk.PortResets == 0);
    ScopeUntil = until;
    ScopeCutoffs++;
}

static void TestScopedRecovery(void)
{
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.ScriptLength = 1;
    Fk.TmfAbort = FK_TMF_SILENT;
    ScopeEpoch = Now();
    ScopeUntil = 0;
    ScopeCutoffs = ScopePins = 0;
    ReqInit(0, 0, 0x28, 1);
    Req[0].R.TimeoutS = 20;
    Req[0].R.Flags = RDCUUAS_RF_TIMED;
    Req[0].R.Timing.Id = 19;
    Req[0].R.Timing.Attempt = 2;
    Req[0].R.Timing.AcceptedMs = ScopeEpoch;
    Req[0].R.Timing.DeadlineMs = ScopeEpoch + 40000UL;
    Req[0].R.Timing.ActiveMs = 20000UL;
    Req[0].R.Timing.AdmissionMs = 2000UL;
    Req[0].R.Timing.Hold = ScopeHold;
    Req[0].R.Timing.Cutoff = ScopeCutoff;
    Req[0].R.Timing.Drop = ScopeDrop;
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    /* The late tick leaves a single second for ABORT; its silent tag
       remains quarantined, so there is no tag for a LUN reset. */
    DeferIn(24000UL);
    CHECK(ScopeCutoffs == 1 && ScopeUntil - ScopeEpoch == 35000UL && ScopePins == 0);
    CHECK(Fk.AbortTasks == 1 && Fk.LunResets == 0 && Fk.PortResets == 1);
    CHECK(Req[0].Done == 1);
    Done(__LINE__);
}

static BOOLEAN ScopeSpent(PVOID context)
{
    return (BOOLEAN)(*(ULONG *)context != 0);
}

static BOOLEAN ScopeClaim(PVOID context)
{
    ULONG *claims = (ULONG *)context;

    return (BOOLEAN)(++*claims == 1);
}

static void TestScopedLadder(void)
{
    ULONG claims = 0;
    int i;

    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.Script[1] = FK_ACT_SILENT;
    Fk.ScriptLength = 2;
    ScopeEpoch = Now();
    ScopeCutoffs = ScopePins = 0;
    for (i = 0; i < 2; i++) {
        if (i != 0) {
            ClFhSetClock(ScopeEpoch + 30000UL);
        }
        ReqInit(i, 0, 0x28, 1);
        Req[i].R.TimeoutS = 2;
        Req[i].R.Flags = RDCUUAS_RF_TIMED;
        Req[i].R.Timing.Id = 19;
        Req[i].R.Timing.Attempt = (ULONG)i + 1;
        Req[i].R.Timing.AcceptedMs = ScopeEpoch;
        Req[i].R.Timing.DeadlineMs = ScopeEpoch + 40000UL;
        Req[i].R.Timing.ActiveMs = 2000UL;
        Req[i].R.Timing.AdmissionMs = 2000UL;
        Req[i].R.Timing.LadderSpent = ScopeSpent;
        Req[i].R.Timing.ClaimLadder = ScopeClaim;
        Req[i].R.Timing.Context = &claims;
        Req[i].R.Timing.Hold = ScopeHold;
        Req[i].R.Timing.Cutoff = ScopeCutoff;
        Req[i].R.Timing.Drop = ScopeDrop;
        CHECK(Submit(i) == RDCUCL_OK);
        Settle();
        CHECK(ScopeCutoffs == (ULONG)i);
        DeferIn(2000UL);
        CHECK(Req[i].Done == 1);
        CHECK(claims == (ULONG)i + 1);
        CHECK(ScopeCutoffs == (ULONG)i);
    }
    CHECK(Fk.AbortTasks == 2 && Fk.PortResets == 0);
    CHECK(ScopePins == 0 && ScopeUntil ==
          Req[1].R.Proof.DispatchMs + Req[1].R.Proof.ActiveMs);
    Done(__LINE__);
}

static void TestScopedStreamCutoff(void)
{
    ULONG claims = 1;
    ULONG before;

    Start(TRUE);
    FakeLe.HcFlagged = TRUE;
    CHECK(Attach(TRUE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_CHECK_READY;
    Fk.ScriptLength = 1;
    Fk.NoCancelWork = TRUE;
    ScopeEpoch = Now();
    ScopeCutoffs = ScopePins = 0;
    ReqInit(0, 0, 0x28, 1);
    Req[0].R.Flags = RDCUUAS_RF_TIMED;
    Req[0].R.Timing.Id = 19;
    Req[0].R.Timing.Attempt = 2;
    Req[0].R.Timing.AcceptedMs = ScopeEpoch;
    Req[0].R.Timing.DeadlineMs = ScopeEpoch + 40000UL;
    Req[0].R.Timing.ActiveMs = 20000UL;
    Req[0].R.Timing.AdmissionMs = 2000UL;
    Req[0].R.Timing.ClaimLadder = ScopeClaim;
    Req[0].R.Timing.Context = &claims;
    Req[0].R.Timing.Hold = ScopeHold;
    Req[0].R.Timing.Cutoff = ScopeCutoff;
    Req[0].R.Timing.Drop = ScopeDrop;
    CHECK(Submit(0) == RDCUCL_OK);
    before = Now();
    Settle();
    CHECK(ScopeCutoffs == 1 && ScopePins == 0 && ScopeUntil - before < 1000UL);
    CHECK(Now() - before >= 5000UL && Fk.PortResets == 1);
    Fk.NoCancelWork = FALSE;
    Done(__LINE__);
}

static void EndBeforeAbort(const char *line)
{
    RDCUCL_PIPE *pipe;
    UCHAR *iu;

    if (strstr(line, " phase 01 ") == NULL) {
        return;
    }
    ClFhLogHook = NULL;
    pipe = FkPipe(Fk.EpStatus);
    CHECK(pipe != NULL && pipe->Head != NULL);
    if (pipe != NULL && pipe->Head != NULL) {
        iu = (UCHAR *)pipe->Head->Buffer;
        memset(iu, 0, UAS_IU_SENSE_HEADER);
        iu[0] = UAS_IU_SENSE;
        iu[2] = (UCHAR)(Fk.LastTag >> 8);
        iu[3] = (UCHAR)Fk.LastTag;
        CHECK(FakeLeComplete(pipe, RDCUCL_OK, UAS_IU_SENSE_HEADER));
    }
}

static void TestScopedAbortSkip(void)
{
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.ScriptLength = 1;
    ReqInit(0, 0, 0, 0);
    Req[0].R.Flags = RDCUUAS_RF_TIMED;
    Req[0].R.Timing.Id = 19;
    Req[0].R.Timing.AcceptedMs = Now();
    Req[0].R.Timing.DeadlineMs = Now() + 40000UL;
    Req[0].R.Timing.ActiveMs = 2000UL;
    Req[0].R.Timing.AdmissionMs = 2000UL;
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    ClFhLogHook = EndBeforeAbort;
    DeferIn(2000UL);
    CHECK(ClFhLogHook == NULL);
    ClFhLogHook = NULL;
    CHECK(Req[0].Done == 1);
    CHECK(Fk.AbortTasks == 0 && Fk.LunResets == 0 && Fk.PortResets == 0);
    Done(__LINE__);
}

static BOOLEAN TestDispatch(PVOID context)
{
    return *(BOOLEAN *)context;
}

static void TestScopedPump(void)
{
    BOOLEAN dispatch[2];
    ULONG now;
    int pass;
    int i;

    for (pass = 0; pass < 2; pass++) {
        Start(FALSE);
        CHECK(Attach(FALSE) == RDCUCL_OK);
        now = Now();
        dispatch[0] = FALSE;
        dispatch[1] = (BOOLEAN)(pass == 0);
        for (i = 0; i < 2; i++) {
            ReqInit(i, (ULONG)i, 0, 0);
            Req[i].R.Flags = RDCUUAS_RF_TIMED;
            Req[i].R.Timing.AcceptedMs = now;
            Req[i].R.Timing.DeadlineMs = now + 40000UL;
            Req[i].R.Timing.ActiveMs = 20000UL;
            Req[i].R.Timing.AdmissionMs = i == 0 ? 1000UL : 2000UL;
            Req[i].R.Timing.TryDispatch = TestDispatch;
            Req[i].R.Timing.Context = &dispatch[i];
            CHECK(Submit(i) == RDCUCL_OK);
        }
        Settle();
        CHECK(Req[0].Done == 0 && Req[1].Done == (pass == 0));
        dispatch[1] = TRUE;
        DeferIn(1000UL);
        CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_TIMEOUT);
        CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
        Done(__LINE__);
    }
}

static RDCUCL_STATUS PeerDevReset(void);

static void TestScopedProbeGate(void)
{
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    ReqInit(2, 0, 0, 0);
    Req[2].R.Flags = RDCUUAS_RF_TIMED | RDCUUAS_RF_PROBE;
    Req[2].R.Timing.ProbeGeneration = 88;
    Req[2].R.Proof.Flags = RDCUST_DISPATCHED;
    Req[2].R.Core[0] = &Req[0];
    ClFhEnter(&Host, CLFH_ENT_WORK);
    CHECK(RdcuUasQualification(Inst, 89, &Req[2].R) == RDCUCL_OK);
    CHECK(Req[2].R.Flags == 0 && Req[2].R.Timing.ProbeGeneration == 0 &&
          Req[2].R.Proof.Flags == 0 && Req[2].R.Core[0] == NULL);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    Settle();
    CHECK(Fk.PortResets == 1 && Req[2].Done == 1 &&
          Req[2].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    ReqInit(0, 1, 0x00, 0);
    CHECK(Submit(0) == RDCUCL_E_BUSY);
    CHECK(Req[0].Done == 0);
    ReqInit(0, 0, 0x00, 0);
    Req[0].R.Flags = RDCUUAS_RF_PROBE;
    Req[0].R.Timing.ProbeGeneration = 88;
    Req[0].R.Timing.DeadlineMs = Now() + 5000UL;
    CHECK(Submit(0) != RDCUCL_OK);
    ClFhEnter(&Host, CLFH_ENT_WORK);
    CHECK(RdcuUasQualification(Inst, 88, NULL) != RDCUCL_OK);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    Req[0].R.Timing.ProbeGeneration = 89;
    Req[0].R.Timing.DeadlineMs = Now();
    CHECK(Submit(0) == RDCUCL_E_TIMEOUT);
    Req[0].R.Timing.DeadlineMs = Now() + 5000UL;
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    CHECK(Req[0].Done == 1 && (Req[0].R.Proof.Flags & RDCUST_HANDBACK) != 0);
    ClFhEnter(&Host, CLFH_ENT_WORK);
    CHECK(RdcuUasQualification(Inst, 89, NULL) == RDCUCL_OK);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    ReqInit(1, 0, 0x00, 0);
    CHECK(Submit(1) == RDCUCL_OK);
    Settle();
    CHECK(Req[1].Done == 1);
    Done(__LINE__);

    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    ReqInit(2, 0, 0, 0);
    ClFhEnter(&Host, CLFH_ENT_WORK);
    CHECK(RdcuUasQualification(Inst, 90, &Req[2].R) == RDCUCL_OK);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    Settle();
    CHECK(Req[2].Done == 1 && Req[2].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    CHECK(PeerDevReset() == RDCUCL_OK);
    ReqInit(0, 0, 0, 0);
    Req[0].R.Flags = RDCUUAS_RF_PROBE;
    Req[0].R.Timing.ProbeGeneration = 90;
    Req[0].R.Timing.DeadlineMs = Now() + 5000UL;
    CHECK(Submit(0) == RDCUCL_E_BUSY);
    CHECK(Req[0].Done == 0);
    Done(__LINE__);
}

static ULONG ScopedWakeGeneration(ULONG lun)
{
    ULONG gen;

    ClFhEnter(&Host, CLFH_ENT_WORK);
    gen = RdcuUasWakeGeneration(Inst, lun);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    return gen;
}

static void TestScopedWakeGeneration(void)
{
    ULONG gen;
    int i;

    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    CHECK(ScopedWakeGeneration(0) == 0);
    ReqInit(0, 0, 0x1B, 0);
    Req[0].R.CdbLength = 6;
    Req[0].R.Cdb[4] = 0x30;
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    gen = ScopedWakeGeneration(0);
    CHECK(Req[0].R.SrbStatus == RDCUUAS_SRB_SUCCESS && gen != 0 &&
          ScopedWakeGeneration(1) == 0);
    for (i = 1; i <= 2; i++) {
        ReqInit(i, 0, 0, 0);
        Req[i].R.Flags = RDCUUAS_RF_TIMED;
        Req[i].R.Timing.WakeGeneration = i == 1 ? gen + 1 : gen;
        Req[i].R.Timing.DeadlineMs = Now() + 75000UL;
        Req[i].R.Timing.ActiveMs = 55000UL;
        Req[i].R.Timing.AdmissionMs = 2000UL;
        CHECK(Submit(i) == RDCUCL_OK);
        Settle();
        CHECK(Req[i].Done == 1 && ScopedWakeGeneration(0) == (i == 1 ? gen : 0));
    }
    Done(__LINE__);
}

static ULONG MixedCutoffMask;

static void MixedCutoff(PVOID context, ULONG id, ULONG attempt, ULONG until)
{
    (void)context;
    CHECK((id == 81 || id == 83) && attempt == 2 && ScopePins == 1);
    CHECK(until - ScopeEpoch == 25000UL && Fk.PortResets == 0);
    MixedCutoffMask |= 1UL << (id - 81);
}

static void TestScopedMixedVictims(void)
{
    int i;

    Start(TRUE);
    CHECK(Attach(TRUE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.Script[1] = FK_ACT_SILENT;
    Fk.Script[2] = FK_ACT_SILENT;
    Fk.ScriptLength = 3;
    ScopeEpoch = Now();
    ScopePins = MixedCutoffMask = 0;
    for (i = 0; i < 3; i++) {
        ReqInit(i, 0, 0x28, 1);
        Req[i].R.TimeoutS = 120;
        if (i != 1) {
            Req[i].R.Flags = RDCUUAS_RF_TIMED;
            Req[i].R.Timing.Id = (ULONG)i + 81UL;
            Req[i].R.Timing.Attempt = 2;
            Req[i].R.Timing.AcceptedMs = ScopeEpoch;
            Req[i].R.Timing.DeadlineMs = ScopeEpoch + (i == 0 ? 27000UL : 40000UL);
            Req[i].R.Timing.ActiveMs = 25000UL;
            Req[i].R.Timing.AdmissionMs = 2000UL;
            Req[i].R.Timing.Hold = ScopeHold;
            Req[i].R.Timing.Cutoff = MixedCutoff;
            Req[i].R.Timing.Drop = ScopeDrop;
        }
        CHECK(Submit(i) == RDCUCL_OK);
        Settle();
    }
    DeferIn(20000UL);
    CHECK(MixedCutoffMask == 5 && ScopePins == 0 && Fk.PortResets == 1);
    CHECK(Req[0].Done == 1 && Req[1].Done == 1 && Req[2].Done == 1);
    Done(__LINE__);
}

static void TestScopedExpiry(void)
{
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.ScriptLength = 1;

    ReqInit(0, 0, 0x00, 0);
    Req[0].R.TimeoutS = 20;
    Req[0].R.Flags = RDCUUAS_RF_TIMED;
    Req[0].R.Timing.AcceptedMs = Now();
    Req[0].R.Timing.DeadlineMs = Now() + 40000UL;
    Req[0].R.Timing.ActiveMs = 1500UL;
    Req[0].R.Timing.AdmissionMs = 2000UL;
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();

    ReqInit(1, 0, 0x00, 0);
    Req[1].R.TimeoutS = 20;
    Req[1].R.Flags = RDCUUAS_RF_TIMED;
    Req[1].R.Timing.AcceptedMs = Now();
    Req[1].R.Timing.DeadlineMs = Now() + 40000UL;
    Req[1].R.Timing.ActiveMs = 20000UL;
    Req[1].R.Timing.AdmissionMs = 1000UL;
    CHECK(Submit(1) == RDCUCL_OK);
    CHECK(Req[0].Done == 0 && Req[1].Done == 0);

    Tick(1);
    CHECK(Req[0].Done == 0 && Fk.AbortTasks == 0);
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_TIMEOUT);
    CHECK(Req[1].R.Proof.Flags == (RDCUST_NEVER_STARTED | RDCUST_HANDBACK));

    DeferIn(500);
    CHECK(Fk.AbortTasks == 1);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_TIMEOUT);
    CHECK((Req[0].R.Proof.Flags & (RDCUST_DISPATCHED | RDCUST_HANDBACK)) ==
          (RDCUST_DISPATCHED | RDCUST_HANDBACK));
    CHECK((Req[0].R.Proof.Flags & RDCUST_NEVER_STARTED) == 0);
    Done(__LINE__);
}
#endif

static void TestTimeout(void)
{
    RDCUUAS_STATS s;

    /* ABORT TASK answered: the command ends TIMEOUT, its tag back. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.TickInHook = TRUE;
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.ScriptLength = 1;
    ReqInit(0, 0, 0x28, 1);
    Req[0].R.TimeoutS = 3;
    ReqInit(1, 1, 0x00, 0);
    CHECK(Submit(0) == RDCUCL_OK);
    CHECK(Submit(1) == RDCUCL_OK);
    Settle();
    Tick(2);
    CHECK(Req[0].Done == 0 && Fk.AbortTasks == 0);
    Tick(1);
    CHECK(Fk.AbortTasks == 1);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_TIMEOUT);
    /* the queued one started once recovery ended */
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    Stats(&s);
    CHECK(s.Counters[RDCUUAS_CTR_TIMEOUTS] == 1 && s.Counters[RDCUUAS_CTR_ABORTS] == 1);
    CHECK(s.TagsInUse == 0 && s.Quarantined == 0 && !s.Dead);
    /* noted as it ran out, in its third second, still active with nothing
       of its own in flight (streamless: the status read is shared, the
       data waits for READ READY), and again at its end */
    Fails();
    CHECK(Fl.Count == 2);
    CHECK(FailAt(0) != NULL && FailAt(0)->Event == RDCUUAS_FAIL_E_TIMEOUT &&
          FailAt(0)->SrbStatus == 0 && FailAt(0)->TimeoutS == 3 &&
          FailAt(0)->SlotState == 1 && FailAt(0)->At == 3);
    CHECK(FailAt(1) != NULL && FailAt(1)->Event == RDCUUAS_FAIL_E_ENDED &&
          FailAt(1)->SrbStatus == RDCUUAS_SRB_TIMEOUT && FailAt(1)->Tag == FailAt(0)->Tag);
    Done(__LINE__);

    /* ABORT TASK refused (TMF FAILED): LOGICAL UNIT RESET answered, the
       command ends BUS_RESET. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.ScriptLength = 1;
    Fk.TmfAbort = FK_TMF_FAIL;
    ReqInit(0, 0, 0x00, 0);
    Req[0].R.TimeoutS = 1;
    CHECK(Submit(0) == RDCUCL_OK);
    Tick(1);
    CHECK(Fk.AbortTasks == 1 && Fk.LunResets == 1);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_BUS_RESET);
    Stats(&s);
    CHECK(s.Counters[RDCUUAS_CTR_LUN_RESETS] == 1);
    CHECK(s.TagsInUse == 0 && s.Quarantined == 0 && !s.Dead);
    Done(__LINE__);

    /* ABORT TASK never answered: its tag quarantined; streamless, with
       two tags, the LOGICAL UNIT RESET finds none and is not sent, and the
       device reset follows (head comment 66-70): the command ended
       BUS_RESET, both tags given back by the port reset, the queued request
       run after it, answered with the UNIT ATTENTION the reset left (no
       recovery phase on a device that is not a contract device). */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.ScriptLength = 1;
    Fk.TmfAbort = FK_TMF_SILENT;
    ReqInit(0, 0, 0x28, 1);
    Req[0].R.TimeoutS = 1;
    ReqInit(1, 0, 0x00, 0);
    CHECK(Submit(0) == RDCUCL_OK);
    CHECK(Submit(1) == RDCUCL_OK);
    {
        ULONG before = Now();

        Tick(1);
        CHECK(Now() - before >= 1000UL + 3000UL);    /* the TMF's wait */
    }
    CHECK(Fk.AbortTasks == 1 && Fk.LunResets == 0);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_BUS_RESET);
    CHECK(Req[1].Done == 1);
    CHECK(Req[1].R.SrbStatus == (RDCUUAS_SRB_ERROR | RDCUUAS_SRB_AUTOSENSE_VALID));
    CHECK((Req[1].Sense[2] & 0x0F) == 0x06);
    CHECK(Fk.PortResets == 1 && Req[1].Order > Req[0].Order);
    Stats(&s);
    CHECK(!s.Dead && s.Counters[RDCUUAS_CTR_PORT_RESETS] == 1);
    CHECK(s.Quarantined == 0 && s.TagsInUse == 0);
    ReqInit(2, 0, 0x00, 0);
    CHECK(Submit(2) == RDCUCL_OK);
    Settle();
    CHECK(Req[2].Done == 1 && Req[2].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    Done(__LINE__);

    /* A timeout past its final IU with the data still out, the layer
       below never ending the data transfer's cancel (UasFinalTimeoutDue):
       held a tick after the IU, then no ABORT TASK, which the device has
       no task for, but the device reset, whose pipe cancels end the data
       transfer the single cancel left out before the port is reset: the
       command ends BUS_RESET. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_CHECK_READY;
    Fk.ScriptLength = 1;
    Fk.NoCancelWork = TRUE;
    ReqInit(0, 0, 0x28, 1);
    Req[0].R.TimeoutS = 1;
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    CHECK(Req[0].Done == 0 && FakeLeCancelsPending() == 1);
    Tick(1);
    Stats(&s);
    CHECK(!s.Dead && s.Counters[RDCUUAS_CTR_TIMEOUTS] == 0);
    Tick(1);
    Stats(&s);
    CHECK(!s.Dead && s.Counters[RDCUUAS_CTR_TIMEOUTS] == 1);
    CHECK(s.Counters[RDCUUAS_CTR_PORT_RESETS] == 1 && Fk.PortResets == 1);
    CHECK(Fk.AbortTasks == 0);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_BUS_RESET);
    Fk.NoCancelWork = FALSE;
    Settle();
    CHECK(Req[0].Done == 1);
    Done(__LINE__);
}

/* ------------------------------------------------------------------ */
/* Refused submits, a stall, a device gone                            */
/* ------------------------------------------------------------------ */

static void RefuseCommandSubmit(RDCUCL_XFER *xfer)
{
    if (xfer->Pipe == FkPipe(Fk.EpCommand)) {
        FakeLe.RefuseNext = RDCUCL_E_NOMEM;
    } else {
        FakeLe.SubmitHook = RefuseCommandSubmit;
    }
}

static void TestCommandSubmitRefused(void)
{
    ULONG commands;
    int timed;

    for (timed = 0; timed <= 1; timed++) {
        Start(TRUE);
        CHECK(Attach(TRUE) == RDCUCL_OK);
        commands = Fk.Commands;
        FakeLe.SubmitHook = RefuseCommandSubmit;
        ReqInit(0, 0, 0x2A, 1);
        if (timed) {
            Req[0].R.Flags = RDCUUAS_RF_TIMED;
            Req[0].R.Timing.AcceptedMs = Now();
            Req[0].R.Timing.DeadlineMs = Now() + 40000UL;
            Req[0].R.Timing.ActiveMs = 20000UL;
        }
        CHECK(Submit(0) == RDCUCL_OK);
        Settle();
        CHECK(FakeLe.SubmitHook == NULL && FakeLe.RefuseNext == RDCUCL_OK &&
              Fk.Commands == commands && Req[0].Done == 1);
        CHECK(Req[0].R.SrbStatus == RDCUUAS_SRB_ERROR && Req[0].R.ScsiStatus == 0 &&
              Req[0].R.Transferred == 0 &&
              Req[0].R.Proof.Flags == (RDCUST_NEVER_STARTED | RDCUST_HANDBACK));
        Done(__LINE__);
    }
}

static void TestRefused(void)
{
    RDCUUAS_STATS s;

    /* The status read refused: every waiting slot faulted, recovery owes
       the device reset: BUS_RESET, the device back. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    FakeLe.RefuseNext = RDCUCL_E_REFUSED;
    ReqInit(0, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    CHECK(Req[0].Done == 0);
    Settle();
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_BUS_RESET);
    Stats(&s);
    CHECK(!s.Dead && s.Counters[RDCUUAS_CTR_PORT_RESETS] == 1 && Fk.PortResets == 1);
    Done(__LINE__);

    /* A scoped write must not reach the target after its status post fails. */
    Start(TRUE);
    CHECK(Attach(TRUE) == RDCUCL_OK);
    {
        ULONG commands = Fk.Commands;

        FakeLe.RefuseNext = RDCUCL_E_REFUSED;
        ReqInit(0, 0, 0x2A, 1);
        Req[0].R.Flags = RDCUUAS_RF_TIMED;
        Req[0].R.Timing.AcceptedMs = Now();
        Req[0].R.Timing.DeadlineMs = Now() + 40000UL;
        Req[0].R.Timing.ActiveMs = 20000UL;
        CHECK(Submit(0) == RDCUCL_OK);
        Settle();
        CHECK(Req[0].Done == 1 && Fk.Commands == commands);
    }
    Done(__LINE__);

    /* A refused submit reporting removal ends the command before detach. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    FakeLe.RefuseNext = RDCUCL_E_GONE;
    ReqInit(0, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    Stats(&s);
    CHECK(s.Gone && !s.Dead);
    CHECK(Fk.Tmfs == 0 && Fk.PortResets == 0);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
    ReqInit(1, 0, 0x00, 0);
    CHECK(Submit(1) == RDCUCL_E_GONE);
    Detach();
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
    Done(__LINE__);

    /* Losing the shared status read ends an in-flight write and queued
       writes to the other unit, with no detach or task management. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_DATA_HANG;
    Fk.Script[1] = FK_ACT_SILENT;
    Fk.ScriptLength = 2;
    ReqInit(0, 0, 0x2A, 1);
    ReqInit(1, 1, 0x2A, 1);
    ReqInit(2, 1, 0x2A, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    CHECK(Submit(1) == RDCUCL_OK);
    Settle();
    Stats(&s);
    CHECK(s.Active == 1 && Req[0].Done == 0 && Req[1].Done == 0);
    CHECK(FkPipe(Fk.EpOut)->Accepted == 1);
    ClFhEnter(&Host, CLFH_ENT_WORK);
    CHECK(RdcuUasHoldLun(Inst, 1) == RDCUCL_OK);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    CHECK(Submit(2) == RDCUCL_OK && Req[2].Done == 0);
    Fk.NoCancelWork = TRUE;
    FakeLe.Dev.Gone = TRUE;
    CHECK(FakeLeComplete(FkPipe(Fk.EpStatus), RDCUCL_E_GONE, 0));
    Settle();
    CHECK(FakeLeCancelsPending() == 1 && FkPipe(Fk.EpOut)->Accepted == 1);
    CHECK(Req[0].Done == 0);
    Fk.NoCancelWork = FALSE;
    Settle();
    CHECK(FkPipe(Fk.EpOut)->Accepted == 0);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
    CHECK(Req[2].Done == 1 && Req[2].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
    CHECK(Fk.Tmfs == 0 && Fk.PortResets == 0);
    Detach();
    CHECK(Req[0].Done == 1 && Req[1].Done == 1 && Req[2].Done == 1);
    Done(__LINE__);

    /* A stalled data transfer faults the slot, and the recovery's device
       reset clears it (record 0012, section 7). */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_STALL;
    Fk.ScriptLength = 1;
    ReqInit(0, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_BUS_RESET);
    Stats(&s);
    CHECK(!s.Dead && s.Counters[RDCUUAS_CTR_PORT_RESETS] == 1 && Fk.PortResets == 1);
    Done(__LINE__);
}

static void TestGoneDuringCancel(void)
{
    RDCUUAS_STATS s;

    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_CHECK_READY;
    Fk.ScriptLength = 1;
    /* The device can return status before the host completes the COMMAND
       transfer. Leave that transfer out so ending the data cancel alone
       cannot complete this request and pump the other unit's queue. */
    Fk.HoldCommandIu = TRUE;
    Fk.NoCancelWork = TRUE;
    ReqInit(0, 0, 0x28, 1);
    ReqInit(1, 1, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    CHECK(Submit(1) == RDCUCL_OK);
    Settle();
    Stats(&s);
    CHECK(s.Active == 1 && Req[0].Done == 0 && Req[1].Done == 0);
    CHECK(FakeLeCancelsPending() == 1 && FkPipe(Fk.EpIn)->Accepted == 1);
    CHECK(FkPipe(Fk.EpCommand)->Accepted == 1);

    FakeLe.Dev.Gone = TRUE;
    CHECK(FakeLeComplete(FkPipe(Fk.EpIn), RDCUCL_E_GONE, 0));
    Settle();
    CHECK(Req[0].Done == 0 && FkPipe(Fk.EpCommand)->Accepted == 1);
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
    Fk.NoCancelWork = FALSE;
    Settle();
    CHECK(FkPipe(Fk.EpCommand)->Accepted == 0);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
    CHECK(Fk.Tmfs == 0 && Fk.PortResets == 0);
    Detach();
    CHECK(Req[0].Done == 1 && Req[1].Done == 1);
    Done(__LINE__);
}

/* ------------------------------------------------------------------ */
/* Review fixes: kept transfers, the interface given, a late tick     */
/* ------------------------------------------------------------------ */

static void TestKept(void)
{
    RDCUUAS_STATS s;

    /* CHECK CONDITION after READ READY; the data transfer's cancel ends it
       RDCUCL_E_KEPT: the request answered RDCUUAS_SRB_KEPT, its tag held,
       the transfer never built again, the instance's memory kept. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_CHECK_READY;
    Fk.ScriptLength = 1;
    Fk.NoCancelWork = TRUE;
    ReqInit(0, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    CHECK(Req[0].Done == 0);
    CHECK(FakeLeKeep(FkPipe(0x83)));
    Fk.NoCancelWork = FALSE;
    Settle();
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_KEPT);
    CHECK(Req[0].R.Transferred == 0);
    Fails();
    CHECK(Fl.Count == 1 && FailAt(0) != NULL && FailAt(0)->Event == RDCUUAS_FAIL_E_ENDED &&
          FailAt(0)->SrbStatus == RDCUUAS_SRB_KEPT);
    Stats(&s);
    /* one tag held, whichever the allocator gave (it rests a freed tag) */
    CHECK((s.Quarantined == 1 || s.Quarantined == 2) && s.TagsInUse == 1);
    /* the next read: its data transfer's pipe takes nothing again, the
       slot faults, and the device reset finds the transfer kept: the port
       not reset (RDCUCL_E_KEPT), the instance Dead and the cycle asked */
    ReqInit(1, 0, 0x28, 1);
    CHECK(Submit(1) == RDCUCL_OK);
    Settle();
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_BUS_RESET);
    Stats(&s);
    CHECK(s.Dead && Fk.PortResets == 1);
    CHECK(FakeLe.LastResetKind == RDCUCL_RESET_CYCLE);
    ReqInit(2, 0, 0x00, 0);
    CHECK(Submit(2) == RDCUCL_E_GONE);
    ExpectKept = 1;
    Done(__LINE__);
}

static void TestLateHandback(BOOLEAN write, BOOLEAN removeFirst, BOOLEAN returns)
{
    RDCUCL_PIPE *pipe;
    RDCUCL_XFER *xfer;
    RDCUUAS_STATS s;
    BOOLEAN streamed = (BOOLEAN)(write || removeFirst);

    Start(streamed);
    CHECK(Attach(streamed) == RDCUCL_OK);
    FakeLe.LateKeep = TRUE;
    Fk.Script[0] = FK_ACT_CHECK_READY;
    Fk.ScriptLength = 1;
    Fk.NoCancelWork = TRUE;
    ReqInit(0, 0, (UCHAR)(write ? 0x2A : 0x28), 1);
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    pipe = FkPipe(write ? Fk.EpOut : Fk.EpIn);
    xfer = pipe != NULL ? pipe->Head : NULL;
    CHECK(xfer != NULL && FakeLeKeep(pipe));
    Fk.NoCancelWork = FALSE;
    Settle();
    Stats(&s);
    CHECK(Req[0].Done == 0 && Req[0].R.SrbStatus == RDCUUAS_SRB_KEPT);
    CHECK(s.Active == 0 && s.TagsInUse == 1 && s.Quarantined != 0);
    if (xfer != NULL && Req[0].Done == 0) {
        FakeLeNotify(xfer, RDCUCL_E_KEPT_PENDING);
        CHECK(Req[0].Done == 0);
        if (removeFirst) {
            Detach();
            CHECK(Req[0].Done == 0 && ClFhMemLive == 1);
        }
        if (returns && (!removeFirst || ClFhMemLive == 1)) {
            FakeLeNotify(xfer, write ? RDCUCL_E_HANDBACK_GONE : RDCUCL_E_HANDBACK);
            CHECK(Req[0].Done == 1 && Req[0].R.Transferred == 0);
            CHECK(Req[0].R.SrbStatus == ((write || removeFirst) ? RDCUUAS_SRB_NO_DEVICE :
                                                                 RDCUUAS_SRB_ERROR));
            if (!removeFirst) {
                FakeLeNotify(xfer, RDCUCL_E_HANDBACK);
                CHECK(Req[0].Done == 1);
                Stats(&s);
                CHECK(s.Quarantined == 0 && s.TagsInUse == 0);
            }
        }
    }
    ExpectKept = !returns;
    Done(__LINE__);
}

static void TestKeptTmf(void)
{
    RDCUUAS_STATS s;

    /* ABORT TASK answered while its IU's transfer is still the layer
       below's; the cancel that follows ends that transfer RDCUCL_E_KEPT:
       the function's tag held for the run, though it was answered. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.ScriptLength = 1;
    Fk.KeepTmfIu = TRUE;
    ReqInit(0, 0, 0x00, 0);
    Req[0].R.TimeoutS = 1;
    CHECK(Submit(0) == RDCUCL_OK);
    Tick(1);
    CHECK(Fk.AbortTasks == 1);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_TIMEOUT);
    Stats(&s);
    CHECK(s.TagsInUse == 1 && s.Quarantined != 0);
    ExpectKept = 1;
    Done(__LINE__);
}

/* Task 0.1.3.0 (xphang review of record 0086): a task management function
   racing a provisional keep. A read's data transfer is the layer below's
   (RDCUCL_E_KEPT_PENDING) when the command's timeout starts ABORT TASK; the
   task function is answered, its cancel of the data transfer ends it kept
   but pending, and the retained request must then complete exactly once, at
   the late handback, whatever order the handback and the function's end
   come in, with the instance kept until then (also when the removal comes
   first) and the tag let go once it came back. removeFirst: the interface
   is removed after the function and before the handback. */
static void TestTmfRacesProvisionalKeep(BOOLEAN removeFirst)
{
    RDCUCL_PIPE *pipe;
    RDCUCL_XFER *xfer;
    RDCUUAS_STATS s;

    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    FakeLe.LateKeep = TRUE;
    Fk.Script[0] = FK_ACT_DATA_HANG;
    Fk.ScriptLength = 1;
    ReqInit(0, 0, 0x28, 1);
    Req[0].R.TimeoutS = 1;
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    pipe = FkPipe(Fk.EpIn);
    xfer = pipe != NULL ? pipe->Head : NULL;
    CHECK(xfer != NULL && FakeLeKeep(pipe));
    CHECK(Req[0].Done == 0);
    Tick(1);
    Settle();
    /* the function ran, and the data transfer is kept pending: the request
       is held, not completed, and the tag is held with it */
    CHECK(Fk.AbortTasks == 1);
    CHECK(Req[0].Done == 0);
    Stats(&s);
    CHECK(s.TagsInUse == 1 && s.Quarantined != 0);
    if (xfer != NULL) {
        FakeLeNotify(xfer, RDCUCL_E_KEPT_PENDING);
        Settle();
        CHECK(Req[0].Done == 0);
        if (removeFirst) {
            Detach();
            CHECK(Req[0].Done == 0 && ClFhMemLive == 1);
        }
        FakeLeNotify(xfer, RDCUCL_E_HANDBACK);
        Settle();
        CHECK(Req[0].Done == 1);
        CHECK(Req[0].R.Transferred == 0);
        CHECK(Req[0].R.SrbStatus == (removeFirst ? RDCUUAS_SRB_NO_DEVICE : RDCUUAS_SRB_TIMEOUT) ||
              Req[0].R.SrbStatus == RDCUUAS_SRB_ERROR);
        if (!removeFirst) {
            /* a second handback of the same transfer completes nothing
               again (after the removal the instance is gone) */
            FakeLeNotify(xfer, RDCUCL_E_HANDBACK);
            Settle();
            CHECK(Req[0].Done == 1);
            Stats(&s);
            CHECK(s.TagsInUse == 0 && s.Quarantined == 0);
        }
    }
    Done(__LINE__);
}

static void TestSecondInterface(void)
{
    RDCUUAS_LUN_INFO li;

    /* Two UAS interfaces: the instance of interface 1 takes interface 1's
       alternate and endpoints, not the first UAS alternate of the
       configuration. */
    Start(FALSE);
    FakeLe.Config = FkConfigTwo;
    FakeLe.ConfigLength = FkConfigTwoLength;
    FakeLe.IfMask = 2;
    Fk.EpCommand = 0x05;
    Fk.EpStatus = 0x86;
    Fk.EpIn = 0x87;
    Fk.EpOut = 0x08;
    ClFhSetContext(CLFH_CTX_NONE);
    ClFhEnter(&Host, CLFH_ENT_ATTACH);
    CHECK(RdcuUasClass.Attach(&Host, FakeLeDev(), 1, &Inst) == RDCUCL_OK);
    ClFhLeave(&Host, CLFH_ENT_ATTACH);
    FkSetInstance(Inst);
    WakesRun = Host.Wakes;
    CHECK(FakeLe.Dev.Alt[1] == 1 && FakeLe.Dev.Alt[0] == 0);
    CHECK(FkPipe(0x05) != NULL && FkPipe(0x86) != NULL && FkPipe(0x87) != NULL &&
          FkPipe(0x08) != NULL && FkPipe(0x01) == NULL);
    LunInfo(&li);
    CHECK(li.Count == 2);
    ReqInit(0, 1, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    Done(__LINE__);

    /* The same configuration, interface 0: its own. */
    Start(FALSE);
    FakeLe.Config = FkConfigTwo;
    FakeLe.ConfigLength = FkConfigTwoLength;
    FakeLe.IfMask = 1;
    CHECK(Attach(FALSE) == RDCUCL_OK);
    CHECK(FakeLe.Dev.Alt[0] == 1 && FkPipe(0x01) != NULL && FkPipe(0x05) == NULL);
    Done(__LINE__);
}

static void TestLateTick(void)
{
    /* The tick comes 3 s late, once: the command's 3 s have passed by the
       clock, so it has timed out (rdcuclsv.h: a run may be late). */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.ScriptLength = 1;
    ReqInit(0, 0, 0x00, 0);
    Req[0].R.TimeoutS = 3;
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    ClFhSetClock(Now() + 3000UL);
    CHECK(Host.TimerPending);
    Host.TimerPending = FALSE;
    if (Inst != NULL) {
        ClFhEnter(&Host, CLFH_ENT_DEFERRED);
        RdcuUasClass.Deferred(Inst);
        ClFhLeave(&Host, CLFH_ENT_DEFERRED);
    }
    Settle();
    CHECK(Fk.AbortTasks == 1);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_TIMEOUT);
    Done(__LINE__);

    /* Two runs within one second count one second, not two. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.ScriptLength = 1;
    ReqInit(0, 0, 0x00, 0);
    Req[0].R.TimeoutS = 2;
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    ClFhSetClock(Now() + 1000UL);
    if (Inst != NULL) {
        ClFhEnter(&Host, CLFH_ENT_DEFERRED);
        RdcuUasClass.Deferred(Inst);
        RdcuUasClass.Deferred(Inst);
        ClFhLeave(&Host, CLFH_ENT_DEFERRED);
    }
    Settle();
    CHECK(Fk.AbortTasks == 0 && Req[0].Done == 0);
    Tick(1);
    CHECK(Fk.AbortTasks == 1 && Req[0].Done == 1);
    Done(__LINE__);

    /* A command started 900 ms after a run, the next run a second late
       (at 2,000 ms): the command is charged its own 1,100 ms, one second,
       not the run's two; its 3 s run out at 3.1 s of its own. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Tick(1);
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.ScriptLength = 1;
    ClFhSetClock(Now() + 900UL);
    ReqInit(0, 0, 0x00, 0);
    Req[0].R.TimeoutS = 3;
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    DeferIn(1100);                  /* 2,000 ms: one second of its own */
    DeferIn(1000);                  /* 3,000 ms: two */
    CHECK(Fk.AbortTasks == 0 && Req[0].Done == 0);
    DeferIn(1000);                  /* 4,000 ms: three */
    CHECK(Fk.AbortTasks == 1 && Req[0].Done == 1 &&
          Req[0].R.SrbStatus == RDCUUAS_SRB_TIMEOUT);
    Done(__LINE__);

    /* A final IU 900 ms after a run, its data's cancel never ending, the
       next run a second late: held a second from the IU's own time, then
       the device reset, whose pipe cancels end the data transfer. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Tick(1);
    Fk.Script[0] = FK_ACT_CHECK_READY;
    Fk.ScriptLength = 1;
    Fk.NoCancelWork = TRUE;
    ClFhSetClock(Now() + 900UL);
    ReqInit(0, 0, 0x28, 1);
    Req[0].R.TimeoutS = 1;
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();                       /* the SENSE in, the data's cancel pending */
    {
        RDCUUAS_STATS s;

        DeferIn(1100);              /* 2,000 ms: the IU 1.1 s old, held */
        Stats(&s);
        CHECK(!s.Dead && Fk.AbortTasks == 0);
        CHECK(s.Counters[RDCUUAS_CTR_PORT_RESETS] == 0 && Req[0].Done == 0);
        DeferIn(1000);              /* 3,000 ms: 2.1 s old, the reset */
        Stats(&s);
        CHECK(!s.Dead && Fk.AbortTasks == 0);
        CHECK(s.Counters[RDCUUAS_CTR_PORT_RESETS] == 1 && Fk.PortResets == 1);
    }
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_BUS_RESET);
    Fk.NoCancelWork = FALSE;
    Settle();
    Done(__LINE__);
}

static void TestParams(void)
{
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    ReqInit(0, 0, 0x28, 1);
    Req[0].R.CdbLength = 0;
    CHECK(Submit(0) == RDCUCL_E_PARAM);
    ReqInit(0, 0, 0x28, 1);
    Req[0].R.CdbLength = 17;
    CHECK(Submit(0) == RDCUCL_E_PARAM);
    ReqInit(0, 5, 0x28, 1);         /* a LUN not listed */
    CHECK(Submit(0) == RDCUCL_E_PARAM);
    ReqInit(0, 0, 0x28, 1);
    Req[0].R.Buffer = NULL;
    CHECK(Submit(0) == RDCUCL_E_PARAM);
    ReqInit(0, 0, 0x28, 1);
    Req[0].R.Length = FakeLe.MaxTransfer + 1;
    CHECK(Submit(0) == RDCUCL_E_PARAM);
    ReqInit(0, 0, 0x00, 0);         /* data with no direction of its own */
    Req[0].R.Buffer = Req[0].Buf;
    Req[0].R.Length = 16;
    CHECK(Submit(0) == RDCUCL_E_PARAM);
    ReqInit(0, 0, 0x00, 0);
    Req[0].R.SenseRoom = UAS_SENSE_MAX + 1;
    CHECK(Submit(0) == RDCUCL_E_PARAM);
    ReqInit(0, 0, 0x00, 0);
    Req[0].R.Complete = NULL;
    CHECK(Submit(0) == RDCUCL_E_PARAM);
    CHECK(Fk.Commands == 3);
    memset(&Req[0], 0, sizeof(Req[0]));
    Done(__LINE__);
}

/* ------------------------------------------------------------------ */
/* Abort, reset, flush                                                */
/* ------------------------------------------------------------------ */

static RDCUCL_STATUS Abort(int victim, int ctl)
{
    RDCUCL_STATUS st;

    if (Inst == NULL)
        return RDCUCL_E_GONE;
    ClFhEnter(&Host, CLFH_ENT_WORK);
    st = RdcuUasAbort(Inst, &Req[victim].R, &Req[ctl].R);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    return st;
}

static void TestAbort(void)
{
    /* A queued victim: ABORTED at once, the abort SUCCESS. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.Off = TRUE;
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.ScriptLength = 1;
    ReqInit(0, 0, 0x28, 1);
    ReqInit(1, 0, 0x28, 1);
    ReqInit(2, 0, 0x00, 0);
    CHECK(Submit(0) == RDCUCL_OK);
    CHECK(Submit(1) == RDCUCL_OK);
    Fk.Off = FALSE;
    CHECK(Abort(1, 2) == RDCUCL_OK);
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_ABORTED);
    CHECK(Req[2].Done == 1 && Req[2].R.SrbStatus == RDCUUAS_SRB_SUCCESS);

    /* A victim in flight: held for the worker, ABORT TASK, the victim
       ABORTED, the abort SUCCESS. */
    ReqInit(3, 0, 0x00, 0);
    CHECK(Abort(0, 3) == RDCUCL_OK);
    CHECK(Req[3].Done == 0);
    Settle();
    CHECK(Fk.AbortTasks == 1);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_ABORTED);
    CHECK(Req[3].Done == 1 && Req[3].R.SrbStatus == RDCUUAS_SRB_SUCCESS);

    /* A victim already completed: ABORT_FAILED. */
    ReqInit(4, 0, 0x00, 0);
    CHECK(Abort(0, 4) == RDCUCL_OK);
    CHECK(Req[4].Done == 1 && Req[4].R.SrbStatus == RDCUUAS_SRB_ABORT_FAILED);
    Done(__LINE__);
}

static void TestResetFlush(void)
{
    RDCUCL_STATUS st;
    RDCUUAS_STATS s;

    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.ScriptLength = 1;
    ReqInit(0, 1, 0x28, 1);
    ReqInit(1, 1, 0x2A, 1);
    Req[1].R.Flags = RDCUUAS_RF_TIMED | RDCUUAS_RF_ASYNC_IOS;
    Req[1].R.Timing.AcceptedMs = Now();
    Req[1].R.Timing.DeadlineMs = Now() + 40000UL;
    Req[1].R.Timing.ActiveMs = 20000UL;
    ReqInit(2, 0, 0x00, 0);
    ReqInit(3, 1, 0x00, 0);
    CHECK(Submit(0) == RDCUCL_OK);
    CHECK(Submit(1) == RDCUCL_OK);
    CHECK(Submit(2) == RDCUCL_OK);

    /* The flush: LUN 1's queued request flushed, LUN 0's kept. */
    ClFhEnter(&Host, CLFH_ENT_WORK);
    st = RdcuUasFlush(Inst, 1);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    CHECK(st == RDCUCL_OK);
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_REQUEST_FLUSHED &&
          Req[1].R.Transferred == 0 &&
          Req[1].R.Proof.Flags == (RDCUST_NEVER_STARTED | RDCUST_HANDBACK));
    CHECK(Req[2].Done == 0);

    /* A LOGICAL UNIT RESET of LUN 1: the command in flight BUS_RESET. */
    Req[3].R.Lun = 1;
    ClFhEnter(&Host, CLFH_ENT_WORK);
    st = RdcuUasResetLun(Inst, &Req[3].R);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    CHECK(st == RDCUCL_OK);
    Settle();
    CHECK(Fk.LunResets == 1);
    CHECK(Req[3].Done == 1 && Req[3].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_BUS_RESET);
    CHECK(Req[2].Done == 1 && Req[2].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    Stats(&s);
    CHECK(s.TagsInUse == 0 && !s.Dead);
    Done(__LINE__);

    /* A reset of the device asked (RESET_BUS): held for the worker, the
       command in flight ended BUS_RESET, the port reset, the request
       answered SUCCESS; asked of a unit not listed, refused. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.ScriptLength = 1;
    ReqInit(0, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    ReqInit(1, 1, 0x00, 0);
    ClFhEnter(&Host, CLFH_ENT_WORK);
    st = RdcuUasResetDevice(Inst, &Req[1].R);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    CHECK(st == RDCUCL_OK);
    CHECK(Req[1].Done == 0);
    Settle();
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_BUS_RESET);
    CHECK(Fk.PortResets == 1 && Fk.Tmfs == 0);
    Stats(&s);
    CHECK(!s.Dead && s.Counters[RDCUUAS_CTR_PORT_RESETS] == 1);
    ReqInit(2, 7, 0x00, 0);
    ClFhEnter(&Host, CLFH_ENT_WORK);
    st = RdcuUasResetDevice(Inst, &Req[2].R);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    CHECK(st == RDCUCL_E_PARAM);
    Done(__LINE__);
}

/* ------------------------------------------------------------------ */
/* Detach                                                             */
/* ------------------------------------------------------------------ */

static void TestDetach(void)
{
    /* A command in flight and one queued: both NO_DEVICE, every transfer
       completed, nothing left. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.Off = TRUE;
    ReqInit(0, 0, 0x28, 1);
    ReqInit(1, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    CHECK(Submit(1) == RDCUCL_OK);
    Detach();
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
    Done(__LINE__);

    /* With the data phase posted (READY delivered, no data). */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_DATA_HANG;
    Fk.ScriptLength = 1;
    ReqInit(0, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    FkStep();                       /* READY delivered; the data posted */
    CHECK(FkPipe(0x83) != NULL && FkPipe(0x83)->Accepted == 1);
    Detach();
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
    Done(__LINE__);
}

/* ------------------------------------------------------------------ */
/* The detach begun inside a wait                                     */
/* ------------------------------------------------------------------ */

/* The host begins the detach (ClFhDetachBegin) from the fake host's wait
   hook, at one look of a wait of the core, after the device's step of
   that look: the wait then answers RDCUCL_WAIT_CANCELLED (rdcuclsv.h),
   though an answer came in the same look (DW_*_ANSWERED). */
#define DW_NONE             0
#define DW_LOOKS            1   /* the DetachAt-th look */
#define DW_COMMANDS         2   /* Fk.Commands reaches DetachAt */
#define DW_COMMAND_ANSWERED 3   /* the same, and the device holds no task */
#define DW_ABORTS           4   /* Fk.AbortTasks reaches DetachAt */
#define DW_ABORT_ANSWERED   5   /* the same, and the device holds no task */
#define DW_LUN_RESETS       6   /* Fk.LunResets reaches DetachAt */

static CLFH_WAIT_HOOK DeviceHook;
static int DetachWhen;
static ULONG DetachAt;
static ULONG Looks;
static int DetachBegun;
static ULONG DoneAtDetach;          /* Req[0].Done when it began */
static ULONG LiveAtDetach;          /* the tasks the device held then */

static void DetachHook(RDCUCL_HOST *host, PVOID context)
{
    int now;

    DeviceHook(host, context);
    Looks++;
    if (DetachBegun)
        return;
    switch (DetachWhen) {
    case DW_LOOKS:
        now = (Looks >= DetachAt);
        break;
    case DW_COMMANDS:
        now = (Fk.Commands >= DetachAt);
        break;
    case DW_COMMAND_ANSWERED:
        now = (Fk.Commands >= DetachAt && FkLive() == 0);
        break;
    case DW_ABORTS:
        now = (Fk.AbortTasks >= DetachAt);
        break;
    case DW_ABORT_ANSWERED:
        now = (Fk.AbortTasks >= DetachAt && FkLive() == 0);
        break;
    case DW_LUN_RESETS:
        now = (Fk.LunResets >= DetachAt);
        break;
    default:
        now = 0;
        break;
    }
    if (now) {
        DetachBegun = 1;
        DoneAtDetach = (ULONG)Req[0].Done;
        LiveAtDetach = FkLive();
        ClFhDetachBegin(host);
    }
}

/* After Start: the detach begun when the hook sees `when` reach at. */
static void DetachInWait(int when, ULONG at)
{
    DeviceHook = Host.WaitHook;
    Host.WaitHook = DetachHook;
    DetachWhen = when;
    DetachAt = at;
    Looks = 0;
    DetachBegun = 0;
    DoneAtDetach = 0;
    LiveAtDetach = 0;
}

static void TestDetachInAttach(void)
{
    ULONG before;

    /* REPORT LUNS's wait cancelled, the device silent: RDCUCL_E_CANCELLED
       at once, not the timeout at its 10 s bound. */
    Start(FALSE);
    DetachInWait(DW_LOOKS, 5);
    Fk.Off = TRUE;
    before = Now();
    CHECK(Attach(FALSE) == RDCUCL_E_CANCELLED);
    CHECK(DetachBegun && Now() - before < 10000UL);
    Fk.Off = FALSE;
    CHECK(Fk.Commands == 0);
    CHECK(PipesOpen() == 0 && FakeLe.Dev.Alt[0] == 0);
    Done(__LINE__);

    /* REPORT LUNS answered in the look the detach began: the answer not
       taken, no INQUIRY sent, RDCUCL_E_CANCELLED passed up. */
    Start(FALSE);
    DetachInWait(DW_COMMAND_ANSWERED, 1);
    CHECK(Attach(FALSE) == RDCUCL_E_CANCELLED);
    CHECK(DetachBegun && Fk.Commands == 1);
    CHECK(PipesOpen() == 0 && FakeLe.Dev.Alt[0] == 0);
    Done(__LINE__);

    /* The first INQUIRY's wait cancelled, the device silent to it (REPORT
       LUNS and INQUIRY take no script entry): the INQUIRY still live in the
       device when the detach began. */
    Start(FALSE);
    Fk.InquirySilent = TRUE;
    DetachInWait(DW_COMMANDS, 2);
    before = Now();
    CHECK(Attach(FALSE) == RDCUCL_E_CANCELLED);
    CHECK(DetachBegun && LiveAtDetach == 1 && Now() - before < 10000UL);
    CHECK(Fk.Commands == 2 && Fk.LastCdb0 == 0x12);
    CHECK(PipesOpen() == 0 && FakeLe.Dev.Alt[0] == 0);
    Done(__LINE__);

    /* The first INQUIRY answered in the look the detach began: no second
       INQUIRY, RDCUCL_E_CANCELLED passed up. */
    Start(FALSE);
    DetachInWait(DW_COMMAND_ANSWERED, 2);
    CHECK(Attach(FALSE) == RDCUCL_E_CANCELLED);
    CHECK(DetachBegun && Fk.Commands == 2);
    CHECK(PipesOpen() == 0 && FakeLe.Dev.Alt[0] == 0);
    Done(__LINE__);
}

static void TestDetachInRecovery(void)
{
    RDCUUAS_STATS s;
    ULONG commands;
    ULONG before;

    /* ABORT TASK's wait cancelled, the function unanswered: no escalation
       (no LOGICAL UNIT RESET, no device reset), the pass ended, nothing
       started, admission closed; Detach ends both requests NO_DEVICE. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    DetachInWait(DW_ABORTS, 1);
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.ScriptLength = 1;
    Fk.TmfAbort = FK_TMF_SILENT;
    ReqInit(0, 0, 0x00, 0);
    Req[0].R.TimeoutS = 1;
    ReqInit(1, 0, 0x00, 0);
    CHECK(Submit(0) == RDCUCL_OK);
    CHECK(Submit(1) == RDCUCL_OK);
    Settle();                       /* the first command taken */
    commands = Fk.Commands;
    before = Now();
    Tick(1);
    CHECK(DetachBegun);
    CHECK(Now() - before < 1000UL + 3000UL);    /* not the function's 3 s */
    CHECK(Fk.AbortTasks == 1 && Fk.LunResets == 0);
    CHECK(Fk.Commands == commands);
    CHECK(Req[0].Done == 0 && Req[1].Done == 0);
    Stats(&s);
    CHECK(!s.Dead);
    ReqInit(2, 0, 0x00, 0);
    CHECK(Submit(2) == RDCUCL_E_GONE);
    Detach();
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
    Done(__LINE__);

    /* ABORT TASK answered in the look the detach began: the answer not
       taken (the command not ended TIMEOUT by it), its tag back since the
       device answered, the queued request not started. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    DetachInWait(DW_ABORT_ANSWERED, 1);
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.ScriptLength = 1;
    ReqInit(0, 0, 0x00, 0);
    Req[0].R.TimeoutS = 1;
    ReqInit(1, 0, 0x00, 0);
    CHECK(Submit(0) == RDCUCL_OK);
    CHECK(Submit(1) == RDCUCL_OK);
    Settle();                       /* the first command taken */
    commands = Fk.Commands;
    Tick(1);
    CHECK(DetachBegun);
    CHECK(Fk.AbortTasks == 1 && Fk.LunResets == 0);
    CHECK(Req[0].Done == 0 && Req[1].Done == 0);
    CHECK(Fk.Commands == commands);
    Stats(&s);
    CHECK(!s.Dead && s.Quarantined == 0 && s.TagsInUse == 1);
    ReqInit(2, 0, 0x00, 0);
    CHECK(Submit(2) == RDCUCL_E_GONE);
    Detach();
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
    Done(__LINE__);

    /* A LOGICAL UNIT RESET asked of LUN 1, LUN 0's command answered while
       it waits, the next held by the recovery's barrier; the function's
       wait cancelled unanswered: no device reset, the reset request
       answered, and the pump, once the pass ends, starts nothing. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    DetachInWait(DW_LUN_RESETS, 1);
    Fk.TmfLunReset = FK_TMF_SILENT;
    Fk.Off = TRUE;
    ReqInit(0, 0, 0x00, 0);
    ReqInit(1, 0, 0x00, 0);
    ReqInit(3, 1, 0x00, 0);
    CHECK(Submit(0) == RDCUCL_OK);
    CHECK(Submit(1) == RDCUCL_OK);
    ClFhEnter(&Host, CLFH_ENT_WORK);
    CHECK(RdcuUasResetLun(Inst, &Req[3].R) == RDCUCL_OK);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    Fk.Off = FALSE;
    commands = Fk.Commands;
    RunWork();
    CHECK(DetachBegun && DoneAtDetach == 1);
    CHECK(Fk.LunResets == 1);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    CHECK(Req[3].Done == 1);
    Settle();
    CHECK(Req[1].Done == 0);
    CHECK(Fk.Commands == commands + 1);         /* Req[0]'s alone */
    Stats(&s);
    CHECK(!s.Dead);
    Detach();
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
    Done(__LINE__);

    /* A read's COMMAND IU still unread by the device when a LOGICAL UNIT
       RESET's wait is cancelled at its first look; the device then reads
       it and sends READ READY: the completion posts neither the data
       transfer nor the shared status read again, and Detach ends the read
       NO_DEVICE with no bytes. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    DetachInWait(DW_LOOKS, 1);
    Fk.Off = TRUE;
    Fk.Script[0] = FK_ACT_DATA_HANG;
    Fk.ScriptLength = 1;
    ReqInit(0, 0, 0x28, 1);
    ReqInit(3, 1, 0x00, 0);
    CHECK(Submit(0) == RDCUCL_OK);
    ClFhEnter(&Host, CLFH_ENT_WORK);
    CHECK(RdcuUasResetLun(Inst, &Req[3].R) == RDCUCL_OK);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    RunWork();
    CHECK(DetachBegun && Fk.Commands == 3 && Fk.LunResets == 0);
    CHECK(Req[3].Done == 1);
    Fk.Off = FALSE;
    Settle();
    CHECK(Fk.Commands == 4);        /* the read taken, its READY sent */
    CHECK(FkPipe(0x83) != NULL && FkPipe(0x83)->Accepted == 0);
    CHECK(FkPipe(0x82) != NULL && FkPipe(0x82)->Accepted == 0);
    CHECK(Req[0].Done == 0);
    Detach();
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE &&
          Req[0].R.Transferred == 0);
    Done(__LINE__);
}

/* ------------------------------------------------------------------ */
/* Streamed (record 0012, section 14, step 4, its second sub-step)    */
/* ------------------------------------------------------------------ */

static ULONG StreamsOf(ULONG address)
{
    RDCUCL_PIPE *p = FkPipe(address);

    return p != NULL ? p->Streams : 0;
}

/* Transfers queued on the pipe of an endpoint; 0 when it is not open. */
static ULONG QueuedOn(ULONG address)
{
    RDCUCL_PIPE *p = FkPipe(address);

    return p != NULL ? p->Queued : 0;
}

static void TestStreamedAttach(void)
{
    RDCUUAS_LUN_INFO li;
    RDCUUAS_STATS s;
    RDCUCL_PIPE *p;

    /* The layer below's 31 streams on the companions' 32: 31 granted, the
       declaration made, no acknowledgment on a controller not flagged. */
    Start(TRUE);
    CHECK(Attach(TRUE) == RDCUCL_OK);
    CHECK(PipesOpen() == 4 && FakeLe.Dev.Alt[0] == 1);
    CHECK(StreamsOf(0x82) == 31 && StreamsOf(0x83) == 31 && StreamsOf(0x04) == 31);
    CHECK(StreamsOf(0x01) == 0);
    p = FkPipe(0x82);
    CHECK(p != NULL && p->Caps.Transfers == 32 && !p->Acked);
    p = FkPipe(0x01);
    CHECK(p != NULL && p->Caps.Transfers == 32);
    LunInfo(&li);
    CHECK(li.Streamed == TRUE && li.Count == 2);
    Stats(&s);
    CHECK(!s.StreamContract && s.StreamCounters[RDCUUAS_SCTR_FLAGGED] == 0);
    CHECK(Fk.Commands == 3);        /* REPORT LUNS, two INQUIRYs */
    Done(__LINE__);

    /* Four streams: four tags. */
    Start(TRUE);
    FakeLe.StreamsLimit = 4;
    CHECK(Attach(TRUE) == RDCUCL_OK);
    CHECK(StreamsOf(0x82) == 4);
    Done(__LINE__);

    /* A controller that states the restriction: counted, and with the
       declaration every pipe acknowledged, a contract device. */
    Start(TRUE);
    FakeLe.HcFlagged = TRUE;
    CHECK(Attach(TRUE) == RDCUCL_OK);
    p = FkPipe(0x83);
    CHECK(p != NULL && p->Acked);
    Stats(&s);
    CHECK(s.StreamContract && s.StreamCounters[RDCUUAS_SCTR_FLAGGED] == 1);
    Done(__LINE__);

    /* A contract device answering REPORT LUNS CHECK CONDITION once, after
       its data transfer was posted: the cancel owes the stream recovery,
       which no pass of Work can do inside Attach, so the next command of
       attach does it inline (the data-in pipe reset), then is sent. */
    Start(TRUE);
    FakeLe.HcFlagged = TRUE;
    Fk.ReportFails = 1;
    CHECK(Attach(TRUE) == RDCUCL_OK);
    LunInfo(&li);
    CHECK(li.Count == 2);
    CHECK(FakeLe.PipeResets == 1);
    Stats(&s);
    CHECK(!s.StreamOwed && !s.Dead && s.StreamCounters[RDCUUAS_SCTR_RECYCLES] == 1);
    Done(__LINE__);

    /* Attach failing after the streams were opened (REPORT LUNS never
       answered): the streams and the pipes closed, alternate 0. */
    Start(TRUE);
    Fk.Off = TRUE;
    CHECK(Attach(TRUE) == RDCUCL_E_TIMEOUT);
    Fk.Off = FALSE;
    CHECK(PipesOpen() == 0 && FakeLe.Dev.Alt[0] == 0);
    Done(__LINE__);
}

static void TestStreamedCommands(void)
{
    RDCUUAS_STATS s;
    RDCUCL_XFER *st, *dx;
    ULONG i, tag;
    int ok;

    Start(TRUE);
    CHECK(Attach(TRUE) == RDCUCL_OK);

    /* A read: the status read and the data transfer on the tag's stream,
       posted with the COMMAND IU, no READY; then SENSE GOOD on the same
       stream. */
    ReqInit(0, 0, 0x28, 2);
    CHECK(Submit(0) == RDCUCL_OK);
    tag = 0;
    for (i = 1; i <= 31 && tag == 0; i++)
        if (FakeLeQueuedOn(FkPipe(0x82), i) != NULL)
            tag = i;
    CHECK(tag != 0);
    st = FakeLeQueuedOn(FkPipe(0x82), tag);
    dx = FakeLeQueuedOn(FkPipe(0x83), tag);
    CHECK(st != NULL && dx != NULL && dx->Length == 1024);
    CHECK(QueuedOn(0x01) == 1);
    Settle();
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    CHECK(Req[0].R.Transferred == 1024);
    for (i = 0, ok = 1; i < 1024; i++)
        if (Req[0].Buf[i] != (UCHAR)i)
            ok = 0;
    CHECK(ok);

    /* A write and a command with no data. */
    ReqInit(1, 1, 0x2A, 1);
    memset(Req[1].Buf, 0x5A, 512);
    ReqInit(2, 0, 0x00, 0);
    CHECK(Submit(1) == RDCUCL_OK);
    CHECK(Submit(2) == RDCUCL_OK);
    Settle();
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    CHECK(Fk.WriteLength == 512 && Fk.WriteData[0] == 0x5A);
    CHECK(Req[2].Done == 1 && Req[2].R.SrbStatus == RDCUUAS_SRB_SUCCESS);

    /* A short read. */
    Fk.Script[0] = FK_ACT_SHORT;
    Fk.ScriptLength = 1;
    Fk.ScriptAt = 0;
    Fk.ShortBy = 100;
    ReqInit(3, 0, 0x28, 1);
    CHECK(Submit(3) == RDCUCL_OK);
    Settle();
    CHECK(Req[3].Done == 1 && Req[3].R.SrbStatus == RDCUUAS_SRB_DATA_OVERRUN);
    CHECK(Req[3].R.Transferred == 412);

    /* A READY sent all the same: the device catching up; the status read
       posted again on the stream for the SENSE IU after it. */
    Fk.StreamReady = TRUE;
    ReqInit(4, 0, 0x28, 1);
    CHECK(Submit(4) == RDCUCL_OK);
    Settle();
    CHECK(Req[4].Done == 1 && Req[4].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    Fk.StreamReady = FALSE;
    Stats(&s);
    CHECK(s.Counters[RDCUUAS_CTR_PROTOCOL] == 0);
    CHECK(s.TagsInUse == 0 && s.Quarantined == 0);
    CHECK(FakeLe.CancelWorks == 0);
    Done(__LINE__);

    /* A full queue: 31 streams, 30 commands in the device at once, the
       31st held until a tag is free; answered newest first. */
    Start(TRUE);
    CHECK(Attach(TRUE) == RDCUCL_OK);
    Fk.StreamDataLast = TRUE;
    for (i = 0; i < 31; i++) {
        ReqInit((int)i, i & 1, 0x28, 1);
        CHECK(Submit((int)i) == RDCUCL_OK);
    }
    CHECK(QueuedOn(0x01) == 30);
    Stats(&s);
    CHECK(s.TagsInUse == 30);
    Settle();
    for (i = 0, ok = 1; i < 31; i++)
        if (Req[i].Done != 1 || Req[i].R.SrbStatus != RDCUUAS_SRB_SUCCESS)
            ok = 0;
    CHECK(ok);
    CHECK(Fk.LiveMax == 30);
    /* newest first: the last of the thirty before the first, the one held
       for a tag after both */
    CHECK(Req[29].Order < Req[0].Order && Req[0].Order < Req[30].Order);
    Done(__LINE__);

    /* Four streams: three commands at once, a tag kept for task
       management. */
    Start(TRUE);
    FakeLe.StreamsLimit = 4;
    CHECK(Attach(TRUE) == RDCUCL_OK);
    for (i = 0; i < 5; i++) {
        ReqInit((int)i, 0, 0x28, 1);
        CHECK(Submit((int)i) == RDCUCL_OK);
    }
    CHECK(QueuedOn(0x01) == 3);
    Settle();
    for (i = 0, ok = 1; i < 5; i++)
        if (Req[i].Done != 1 || Req[i].R.SrbStatus != RDCUUAS_SRB_SUCCESS)
            ok = 0;
    CHECK(ok);
    CHECK(Fk.LiveMax == 3);
    Done(__LINE__);
}

/* A check condition with its data transfer cancelled on a device that is
   not a contract device: the other command runs on, nothing owed. Also
   on a layer below that cancels collaterally, harmless on streams. */
static void TestFieldDepth(void)
{
    RDCUUAS_STATS stats;
    ULONG commands;
    int i;

    Start(TRUE);
    ClFhConfigStore(&Host, RDCUUAS_SET_MAX_COMMANDS, 1);
    CHECK(Attach(TRUE) == RDCUCL_OK);
    Stats(&stats);
    CHECK(stats.QueueDepth == 1);
    commands = Fk.Commands;
    for (i = 0; i < 16; i++) {
        ReqInit(i, (ULONG)(i & 1), 0x28, 1);
        CHECK(Submit(i) == RDCUCL_OK);
    }
    CHECK(QueuedOn(0x01) == 1);
    Settle();
    for (i = 0; i < 16; i++) {
        CHECK(Req[i].Done == 1 && Req[i].R.SrbStatus == RDCUUAS_SRB_SUCCESS &&
              Req[i].R.Transferred == 512);
    }
    CHECK(Fk.Commands == commands + 16 && Fk.LiveMax == 1 && Fk.Overlaps == 0);
    CHECK(Fk.LastTag != 1);        /* depth alone keeps the rotating allocation */
    Done(__LINE__);
}

static void TestFieldFixedTag(void)
{
    RDCUUAS_STATS stats;
    ULONG tag;
    int i;

    Start(TRUE);
    ClFhConfigStore(&Host, RDCUUAS_SET_MAX_COMMANDS, 4);
    ClFhConfigStore(&Host, RDCUUAS_SET_FIXED_TAG, 1);
    CHECK(Attach(TRUE) == RDCUCL_OK);
    Stats(&stats);
    CHECK(stats.QueueDepth == 1 && Fk.LastTag == 1);
    for (i = 0; i < 16; i++) {
        ReqInit(i, (ULONG)(i & 1), 0x28, 1);
        CHECK(Submit(i) == RDCUCL_OK);
        CHECK(FakeLeQueuedOn(FkPipe(0x82), 1) != NULL);
        CHECK(FakeLeQueuedOn(FkPipe(0x83), 1) != NULL);
        for (tag = 2; tag <= 31; tag++) {
            CHECK(FakeLeQueuedOn(FkPipe(0x82), tag) == NULL);
            CHECK(FakeLeQueuedOn(FkPipe(0x83), tag) == NULL);
        }
        Settle();
        CHECK(Fk.LastTag == 1 && Req[i].Done == 1 &&
              Req[i].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    }

    Fk.ReadAct = FK_ACT_SILENT;
    ReqInit(16, 0, 0x28, 1);
    ReqInit(17, 0, 0x00, 0);
    CHECK(Submit(16) == RDCUCL_OK);
    Settle();
    CHECK(Fk.LastTag == 1 && FkLive() == 1);
    CHECK(Abort(16, 17) == RDCUCL_OK);
    Settle();
    CHECK(Fk.AbortTasks == 1 && Fk.LastTag > 1 && Fk.Overlaps == 0);
    CHECK(Req[16].Done == 1 && Req[16].R.SrbStatus == RDCUUAS_SRB_ABORTED);
    CHECK(Req[17].Done == 1 && Req[17].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    Done(__LINE__);
}

static void TestStreamedCheck(void)
{
    RDCUUAS_STATS s;
    int collateral;

    for (collateral = 0; collateral < 2; collateral++) {
        Start(TRUE);
        CHECK(Attach(TRUE) == RDCUCL_OK);
        FakeLe.CancelCollateral = (BOOLEAN)collateral;
        Fk.Script[0] = FK_ACT_CHECK_READY;
        Fk.Script[1] = FK_ACT_NORMAL;
        Fk.ScriptLength = 2;
        ReqInit(0, 0, 0x28, 1);
        ReqInit(1, 1, 0x28, 1);
        CHECK(Submit(0) == RDCUCL_OK);
        CHECK(Submit(1) == RDCUCL_OK);
        Settle();
        CHECK(Req[0].Done == 1);
        CHECK(RDCUUAS_SRB_STATUS(Req[0].R.SrbStatus) == RDCUUAS_SRB_ERROR);
        CHECK((Req[0].R.SrbStatus & RDCUUAS_SRB_AUTOSENSE_VALID) != 0);
        CHECK(Req[0].R.ScsiStatus == 0x02 && Req[0].R.Transferred == 0);
        CHECK(Req[0].Sense[2] == 0x05);
        CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
        CHECK(FakeLe.CancelWorks == 1 && FakeLe.PipeResets == 0);
        Stats(&s);
        CHECK(!s.StreamOwed && !s.Dead && s.TagsInUse == 0);
        ReqInit(2, 0, 0x28, 1);
        CHECK(Submit(2) == RDCUCL_OK);
        Settle();
        CHECK(Req[2].Done == 1 && Req[2].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
        Done(__LINE__);
    }

    /* CHECK CONDITION before the data, a RESPONSE IU and a stall,
       streamed. */
    Start(TRUE);
    CHECK(Attach(TRUE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_CHECK;
    Fk.Script[1] = FK_ACT_REFUSE;
    Fk.ScriptLength = 2;
    ReqInit(0, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    CHECK(Req[0].Done == 1 && RDCUUAS_SRB_STATUS(Req[0].R.SrbStatus) == RDCUUAS_SRB_ERROR);
    ReqInit(1, 0, 0x28, 1);
    CHECK(Submit(1) == RDCUCL_OK);
    Settle();
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_ERROR);
    CHECK(FakeLe.CancelWorks == 2 && FakeLe.PipeResets == 0);
    Stats(&s);
    CHECK(!s.Dead && s.TagsInUse == 0);
    Done(__LINE__);
}

/* The stream recovery of a contract device (record 0012, sections 4.7 and
   6): the controller flagged and the declaration made, so every stream
   pipe is acknowledged and held after a cancel until it is reset. */
static void TestStreamContract(void)
{
    RDCUUAS_STATS s;
    ULONG commands, before;

    /* A check condition with the data transfer cancelled: owed, the next
       request held at the barrier; the proof waits for the cancel, then
       the gated data-in pipe is reset and the barrier drops. */
    Start(TRUE);
    FakeLe.HcFlagged = TRUE;
    CHECK(Attach(TRUE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_CHECK_READY;
    Fk.ScriptLength = 1;
    Fk.NoCancelWork = TRUE;
    ReqInit(0, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    FkStep();                       /* the SENSE IU in, the data cancelled */
    Stats(&s);
    CHECK(s.StreamOwed);
    commands = Fk.Commands;
    ReqInit(1, 0, 0x28, 1);
    CHECK(Submit(1) == RDCUCL_OK);
    CHECK(Fk.Commands == commands && QueuedOn(0x01) == 0);
    CHECK(Req[0].Done == 0);        /* its data transfer not back */
    Fk.NoCancelWork = FALSE;
    Settle();
    CHECK(Req[0].Done == 1 && RDCUUAS_SRB_STATUS(Req[0].R.SrbStatus) == RDCUUAS_SRB_ERROR);
    CHECK(FakeLe.PipeResets == 1);
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    Stats(&s);
    CHECK(!s.StreamOwed && !s.Dead);
    CHECK(s.StreamCounters[RDCUUAS_SCTR_RECYCLES] == 1 && s.StreamCounters[RDCUUAS_SCTR_RESETS] == 0);
    Done(__LINE__);

    /* Another command still live in the device: nothing proves its stream
       idle, so the device reset: that command ended BUS_RESET, the port
       reset, the pipes and the 31 streams restored with every pipe
       acknowledged again, and the recovery phase: one TEST UNIT READY per
       unit answered UNIT ATTENTION, then one answered GOOD; the device
       runs on. */
    Start(TRUE);
    FakeLe.HcFlagged = TRUE;
    CHECK(Attach(TRUE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_DATA_HANG;
    Fk.Script[1] = FK_ACT_CHECK_READY;
    Fk.ScriptLength = 2;
    ReqInit(0, 0, 0x28, 1);
    ReqInit(1, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    CHECK(Submit(1) == RDCUCL_OK);
    Settle();
    CHECK(Req[1].Done == 1 && RDCUUAS_SRB_STATUS(Req[1].R.SrbStatus) == RDCUUAS_SRB_ERROR);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_BUS_RESET);
    CHECK(FakeLe.PipeResets == 0);
    Stats(&s);
    CHECK(!s.Dead && s.StreamCounters[RDCUUAS_SCTR_RESETS] == 1);
    CHECK(s.Counters[RDCUUAS_CTR_PORT_RESETS] == 1 && Fk.PortResets == 1);
    CHECK(s.StreamContract && !s.StreamOwed && s.Quarantined == 0 && s.TagsInUse == 0);
    CHECK(StreamsOf(0x82) == 31 && StreamsOf(0x83) == 31 && StreamsOf(0x04) == 31);
    CHECK(s.StreamCounters[RDCUUAS_SCTR_ATTENTIONS] == 2 && Fk.Turs == 4);
    ReqInit(2, 0, 0x28, 1);
    CHECK(Submit(2) == RDCUCL_OK);
    Settle();
    CHECK(Req[2].Done == 1 && Req[2].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    Done(__LINE__);

    /* The cancel never ends: the proof waits out its budget of 5 s, then
       the device reset. */
    Start(TRUE);
    FakeLe.HcFlagged = TRUE;
    CHECK(Attach(TRUE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_CHECK_READY;
    Fk.ScriptLength = 1;
    Fk.NoCancelWork = TRUE;
    ReqInit(0, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    before = Now();
    Settle();
    CHECK(Now() - before >= 5000UL && Now() - before < 6000UL);
    Stats(&s);
    CHECK(!s.Dead && s.StreamCounters[RDCUUAS_SCTR_RESETS] == 1);
    CHECK(FakeLe.PipeResets == 0);
    /* Its data transfer back only by the reset's pipe cancel: the command,
       its final IU in, ended BUS_RESET with the rest (uasEndSlotLocked). */
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_BUS_RESET);
    CHECK(s.Counters[RDCUUAS_CTR_PORT_RESETS] == 1 && Fk.PortResets == 1);
    Fk.NoCancelWork = FALSE;
    Done(__LINE__);

    /* The gated pipe's reset fails (the device gone under it): the device
       reset. */
    Start(TRUE);
    FakeLe.HcFlagged = TRUE;
    CHECK(Attach(TRUE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_CHECK_READY;
    Fk.ScriptLength = 1;
    Fk.NoCancelWork = TRUE;
    ReqInit(0, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    FkStep();
    FakeLe.Dev.Gone = TRUE;
    Fk.NoCancelWork = FALSE;
    Settle();
    CHECK(Req[0].Done == 1 && RDCUUAS_SRB_STATUS(Req[0].R.SrbStatus) == RDCUUAS_SRB_ERROR);
    Stats(&s);
    CHECK(s.Dead && s.StreamCounters[RDCUUAS_SCTR_RESETS] == 1);
    CHECK(s.StreamCounters[RDCUUAS_SCTR_RECYCLES] == 0 && FakeLe.PipeResets == 0);
    Done(__LINE__);

    /* The cancelled data transfer kept: its tag held, and the quarantine,
       first in the pass's order, takes the device to the device reset
       before the stream recovery. */
    Start(TRUE);
    FakeLe.HcFlagged = TRUE;
    CHECK(Attach(TRUE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_CHECK_READY;
    Fk.ScriptLength = 1;
    Fk.NoCancelWork = TRUE;
    ReqInit(0, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    FkStep();
    CHECK(FakeLeKeep(FkPipe(0x83)));
    Fk.NoCancelWork = FALSE;
    Settle();
    CHECK(Req[0].Done == 1 && RDCUUAS_SRB_STATUS(Req[0].R.SrbStatus) == RDCUUAS_SRB_KEPT);
    Stats(&s);
    CHECK(s.Dead && s.Quarantined != 0);
    CHECK(s.StreamCounters[RDCUUAS_SCTR_RESETS] == 0 && s.StreamCounters[RDCUUAS_SCTR_RECYCLES] == 0);
    CHECK(FakeLe.PipeResets == 0);
    ExpectKept = 1;
    Done(__LINE__);

    /* A timeout answered by ABORT TASK: the command's status and data
       transfers cancelled during the recovery (owed, no new recovery
       asked), then both gated pipes reset in the same pass. */
    Start(TRUE);
    FakeLe.HcFlagged = TRUE;
    CHECK(Attach(TRUE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_DATA_HANG;
    Fk.ScriptLength = 1;
    ReqInit(0, 0, 0x28, 1);
    Req[0].R.TimeoutS = 1;
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    Tick(2);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_TIMEOUT);
    CHECK(Fk.AbortTasks == 1 && Fk.LunResets == 0);
    CHECK(FakeLe.PipeResets == 2);
    /* The proof waited for the cancelled transfers to come back before
       the pipes were reset. */
    CHECK(Host.Sleeps >= 1);
    Stats(&s);
    CHECK(!s.Dead && !s.StreamOwed && s.StreamCounters[RDCUUAS_SCTR_RECYCLES] == 2);
    ReqInit(1, 0, 0x28, 1);
    CHECK(Submit(1) == RDCUCL_OK);
    Settle();
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    Done(__LINE__);

    /* ABORT TASK answered FAILED, LOGICAL UNIT RESET answered: the
       command ended BUS_RESET, but no ended task is proven for the
       stream recovery, so the device reset; on a device that is not a
       contract device the same answers leave it running. */
    Start(TRUE);
    FakeLe.HcFlagged = TRUE;
    CHECK(Attach(TRUE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_DATA_HANG;
    Fk.ScriptLength = 1;
    Fk.TmfAbort = FK_TMF_FAIL;
    ReqInit(0, 0, 0x28, 1);
    Req[0].R.TimeoutS = 1;
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    Tick(2);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_BUS_RESET);
    CHECK(Fk.AbortTasks == 1 && Fk.LunResets == 1);
    Stats(&s);
    CHECK(!s.Dead && s.StreamCounters[RDCUUAS_SCTR_RESETS] == 1);
    CHECK(Fk.PortResets == 1 && s.StreamCounters[RDCUUAS_SCTR_ATTENTIONS] == 2);
    Done(__LINE__);
    Start(TRUE);
    CHECK(Attach(TRUE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_DATA_HANG;
    Fk.ScriptLength = 1;
    Fk.TmfAbort = FK_TMF_FAIL;
    ReqInit(0, 0, 0x28, 1);
    Req[0].R.TimeoutS = 1;
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    Tick(2);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_BUS_RESET);
    Stats(&s);
    CHECK(!s.Dead && !s.StreamOwed && s.StreamCounters[RDCUUAS_SCTR_RESETS] == 0);
    Done(__LINE__);

    /* The detach begun during the proof's wait: the sleep answers
       cancelled, admission closes, the pass ends with the recovery still
       owed and nothing more sent; Detach ends what is left NO_DEVICE. */
    Start(TRUE);
    FakeLe.HcFlagged = TRUE;
    CHECK(Attach(TRUE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_CHECK_READY;
    Fk.ScriptLength = 1;
    Fk.NoCancelWork = TRUE;
    ReqInit(0, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    FkStep();
    ReqInit(1, 0, 0x28, 1);
    CHECK(Submit(1) == RDCUCL_OK);
    DetachInWait(DW_LOOKS, 20);
    before = Now();
    Settle();
    CHECK(DetachBegun && Now() - before < 5000UL);
    CHECK(FakeLe.PipeResets == 0);
    Stats(&s);
    CHECK(s.StreamOwed && !s.Dead);
    CHECK(Req[1].Done == 0);
    ReqInit(2, 0, 0x28, 1);
    CHECK(Submit(2) == RDCUCL_E_GONE);
    Detach();
    CHECK(Req[0].Done == 1);
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
    Fk.NoCancelWork = FALSE;
    Done(__LINE__);
}

/* ------------------------------------------------------------------ */
/* The device reset, its restore, the recovery phase, the cycle, the  */
/* give-up (record 0012, section 4.7; the device reset's sub-step)    */
/* ------------------------------------------------------------------ */

/* A reset of the device asked by a peer function, run as the adapter runs
   it (rdcuclle.h, RdcuClDevReset): this instance's entries inside it. */
static RDCUCL_STATUS PeerDevReset(void)
{
    RDCUCL_STATUS st;

    PeerReset = 1;
    ClFhEnter(&Host, CLFH_ENT_WORK);
    CHECK(ClFhDevResetBegin(&Host));
    st = RdcuClDevReset(FakeLeDev(), RDCUCL_RESET_PORT);
    ClFhDevResetEnd(&Host);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    PeerReset = 0;
    return st;
}

/* On a contract device at SuperSpeed, a reset asked as the streamed
   scenario does: one command whose data never moves, one answered CHECK
   CONDITION after its data transfer was posted, so nothing proves the
   streams idle. */
static void ContractResetOwed(void)
{
    Fk.Script[0] = FK_ACT_DATA_HANG;
    Fk.Script[1] = FK_ACT_CHECK_READY;
    Fk.ScriptLength = 2;
    ReqInit(0, 0, 0x28, 1);
    ReqInit(1, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    CHECK(Submit(1) == RDCUCL_OK);
}

static void TestDevReset(void)
{
    RDCUUAS_STATS s;
    ULONG before;
    int k;

    /* The layer below with fewer streams than the start's grant: the
       restore's open of the same number fails (the grant is exact,
       rdcuclle.h), so the restore fails, what it opened is closed, the
       instance Dead and the cycle asked. */
    Start(TRUE);
    FakeLe.HcFlagged = TRUE;
    CHECK(Attach(TRUE) == RDCUCL_OK);
    FakeLe.StreamsLimit = 8;
    ContractResetOwed();
    Settle();
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_BUS_RESET);
    CHECK(FakeLe.DevResets >= 1 && Fk.Turs == 0);
    CHECK(FakeLe.CyclesAsked == 1 && FakeLe.LastResetKind == RDCUCL_RESET_CYCLE);
    Stats(&s);
    CHECK(s.Dead && s.Counters[RDCUUAS_CTR_PORT_RESETS] == 1);
    CHECK(PipesOpen() == 0);
    ReqInit(2, 0, 0x00, 0);
    CHECK(Submit(2) == RDCUCL_E_GONE);
    Done(__LINE__);

    /* The restore's acknowledgment not the start's (the controller no
       longer flagged, so no pipe acknowledged): it fails the same way. */
    Start(TRUE);
    FakeLe.HcFlagged = TRUE;
    CHECK(Attach(TRUE) == RDCUCL_OK);
    FakeLe.HcFlagged = FALSE;
    ContractResetOwed();
    Settle();
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_BUS_RESET);
    CHECK(FakeLe.CyclesAsked == 1 && Fk.Turs == 0);
    Stats(&s);
    CHECK(s.Dead);
    CHECK(PipesOpen() == 0);
    Done(__LINE__);

    /* The port reset failing, with no cycle below (the interim seam's
       RDCUCL_E_NOT_SUPPLIED): Dead until unplugged, the cycle not asked
       again. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    FakeLe.PortResetStatus = RDCUCL_E_IO;
    FakeLe.CycleStatus = RDCUCL_E_NOT_SUPPLIED;
    Fk.Script[0] = FK_ACT_WRONG_READY;
    Fk.ScriptLength = 1;
    ReqInit(0, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_BUS_RESET);
    CHECK(FakeLe.CyclesAsked == 1 && FakeLe.LastResetResult == RDCUCL_E_NOT_SUPPLIED);
    Stats(&s);
    CHECK(s.Dead && !s.Gone);
    Tick(2);
    CHECK(FakeLe.CyclesAsked == 1);
    ReqInit(1, 0, 0x00, 0);
    CHECK(Submit(1) == RDCUCL_E_GONE);
    Done(__LINE__);

    /* The cycle refused for want of resources: owed, asked again at each
       tick until it is taken, then not again. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    FakeLe.PortResetStatus = RDCUCL_E_IO;
    FakeLe.CycleStatus = RDCUCL_E_NOMEM;
    Fk.Script[0] = FK_ACT_WRONG_READY;
    Fk.ScriptLength = 1;
    ReqInit(0, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    CHECK(FakeLe.CyclesAsked == 1);
    Tick(1);
    CHECK(FakeLe.CyclesAsked == 2);
    FakeLe.CycleStatus = RDCUCL_OK;
    Tick(1);
    CHECK(FakeLe.CyclesAsked == 3 && FakeLe.LastResetResult == RDCUCL_OK);
    Tick(2);
    CHECK(FakeLe.CyclesAsked == 3);
    Stats(&s);
    CHECK(s.Dead);
    Done(__LINE__);

    /* The port reset finding the device gone: no cycle. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    FakeLe.PortResetStatus = RDCUCL_E_GONE;
    Fk.Script[0] = FK_ACT_WRONG_READY;
    Fk.ScriptLength = 1;
    ReqInit(0, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    Stats(&s);
    CHECK(s.Gone && s.Dead && FakeLe.CyclesAsked == 0);
    Done(__LINE__);

    /* The recovery phase reads past four UNIT ATTENTIONs per unit and no
       more: a fifth is the host's to read. */
    Start(TRUE);
    FakeLe.HcFlagged = TRUE;
    CHECK(Attach(TRUE) == RDCUCL_OK);
    Fk.ResetAttention = 5;
    ContractResetOwed();
    Settle();
    Stats(&s);
    CHECK(!s.Dead && Fk.PortResets == 1);
    CHECK(Fk.Turs == 8 && s.StreamCounters[RDCUUAS_SCTR_ATTENTIONS] == 8);
    ReqInit(2, 0, 0x00, 0);
    CHECK(Submit(2) == RDCUCL_OK);
    Settle();
    CHECK(Req[2].Done == 1 && (Req[2].Sense[2] & 0x0F) == 0x06);
    Done(__LINE__);

    /* The recovery phase with no answer: the TEST UNIT READY never
       answered within its 5 s, so the reset failed: Dead, the cycle
       asked. */
    Start(TRUE);
    FakeLe.HcFlagged = TRUE;
    CHECK(Attach(TRUE) == RDCUCL_OK);
    Fk.ResetAttention = 0;
    ContractResetOwed();
    Fk.Script[2] = FK_ACT_SILENT;
    Fk.ScriptLength = 3;
    before = Now();
    Settle();
    CHECK(Now() - before >= 5000UL);
    Stats(&s);
    CHECK(s.Dead && Fk.Turs == 1);
    CHECK(FakeLe.CyclesAsked == 1 && Fk.PortResets == 2);  /* the reset, then the cycle */
    Done(__LINE__);

    /* A peer function's reset of the device: this instance's begin entry
       ends its command BUS_RESET and cancels its pipes, its restore opens
       them again, and the queued request runs after the end, meeting the
       UNIT ATTENTION the reset left. Not counted as this instance's. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.ScriptLength = 1;
    ReqInit(0, 0, 0x28, 1);
    ReqInit(1, 0, 0x00, 0);
    CHECK(Submit(0) == RDCUCL_OK);
    CHECK(Submit(1) == RDCUCL_OK);
    Settle();
    CHECK(Req[0].Done == 0 && Req[1].Done == 0);
    CHECK(PeerDevReset() == RDCUCL_OK);
    CHECK(ResetsBegun == 1);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_BUS_RESET);
    Settle();
    CHECK(Req[1].Done == 1 && (Req[1].Sense[2] & 0x0F) == 0x06);
    Stats(&s);
    CHECK(!s.Dead && s.Counters[RDCUUAS_CTR_PORT_RESETS] == 0 && s.TagsInUse == 0);
    CHECK(PipesOpen() == 4);
    Done(__LINE__);

    /* A peer's reset that fails: Dead, and the cycle owed by the end entry
       and asked by the next pass. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    FakeLe.PortResetStatus = RDCUCL_E_IO;
    CHECK(PeerDevReset() == RDCUCL_E_IO);
    Settle();
    Stats(&s);
    CHECK(s.Dead && FakeLe.CyclesAsked == 1);
    Done(__LINE__);

    /* The give-up: a read answered CHECK CONDITION whose data transfer's
       cancel never ends, each time held a tick after its final IU and then
       given to the device reset; three such resets with no data moved, and
       the fourth asked gives the drive up: NO_DEVICE, Dead, no cycle, since
       every transfer came back. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.ResetAttention = 0;
    Fk.NoCancelWork = TRUE;
    for (k = 0; k < 4; k++) {
        Fk.Script[k] = FK_ACT_CHECK_READY;
    }
    Fk.ScriptLength = 4;
    for (k = 0; k < 4; k++) {
        ReqInit(k, 0, 0x28, 1);
        Req[k].R.TimeoutS = 1;
        CHECK(Submit(k) == RDCUCL_OK);
        Settle();
        Tick(2);
        CHECK(Req[k].Done == 1);
    }
    CHECK(Req[2].R.SrbStatus == RDCUUAS_SRB_BUS_RESET);
    CHECK(Req[3].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
    Fails();
    CHECK(FailEvents(RDCUUAS_FAIL_E_GIVEN_UP) == 1);
    /* the ring holds the last eight: the fourth read's timeout, give-up and
       end, and the third's final timeout among them */
    CHECK(FailEvents(RDCUUAS_FAIL_E_FINAL_TIMEOUT) >= 1);
    CHECK(Fl.Count > RDCUUAS_FAIL_RECORDS &&
          FailAt(Fl.Count - 1) != NULL && FailAt(Fl.Count - 1)->SrbStatus == RDCUUAS_SRB_NO_DEVICE);
    Stats(&s);
    CHECK(s.Dead && s.Counters[RDCUUAS_CTR_PORT_RESETS] == 3 && Fk.PortResets == 3);
    CHECK(FakeLe.CyclesAsked == 0);
    Fk.NoCancelWork = FALSE;
    Done(__LINE__);

    /* Inside Attach: the stream recovery attach does inline finds its
       gated pipe's reset failing, which owes the device reset; no reset
       entry can be given the instance before Attach returns, so none is
       asked and the attach fails (roadmap question 644). */
    Start(TRUE);
    FakeLe.HcFlagged = TRUE;
    Fk.ReportFails = 1;
    FakeLe.PipeResetStatus = RDCUCL_E_IO;
    CHECK(Attach(TRUE) == RDCUCL_E_GONE);
    CHECK(FakeLe.DevResets == 0 && FakeLe.CyclesAsked == 0);
    CHECK(PipesOpen() == 0);
    Done(__LINE__);
}

/* ------------------------------------------------------------------ */
/* The close of one logical unit (record 0012, section 5)             */
/* ------------------------------------------------------------------ */

static RDCUCL_STATUS CloseLun(ULONG lun, ULONG status)
{
    RDCUCL_STATUS st;

    ClFhEnter(&Host, CLFH_ENT_WORK);
    st = RdcuUasCloseLun(Inst, lun, status);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    return st;
}

static RDCUCL_STATUS OpenLun(ULONG lun)
{
    RDCUCL_STATUS st;

    ClFhEnter(&Host, CLFH_ENT_WORK);
    st = RdcuUasOpenLun(Inst, lun);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    return st;
}

/* The wait hook with the fake lower edge's cancel work held until a
   time. */
static ULONG ReleaseAt;

static void ReleaseHook(RDCUCL_HOST *host, PVOID context)
{
    if (Fk.NoCancelWork && (LONG)(Now() - ReleaseAt) >= 0)
        Fk.NoCancelWork = FALSE;
    DeviceHook(host, context);
}

static void TestCloseLun(void)
{
    RDCUUAS_STATS s;
    ULONG t0;

    /* Nothing of the unit in flight: its queued request failed with the
       close's status; the unit admits nothing until opened again; the
       other unit's command left alone. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.ScriptLength = 1;
    ReqInit(0, 1, 0x00, 0);         /* LUN 1, in flight, never answered */
    Req[0].R.TimeoutS = 100;
    ReqInit(1, 0, 0x28, 1);         /* LUN 0, queued behind it */
    CHECK(Submit(0) == RDCUCL_OK);
    CHECK(Submit(1) == RDCUCL_OK);
    Settle();
    CHECK(CloseLun(0, RDCUUAS_SRB_NO_DEVICE) == RDCUCL_OK);
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
    CHECK(Req[0].Done == 0 && Fk.AbortTasks == 0);
    ReqInit(2, 0, 0x00, 0);
    CHECK(Submit(2) == RDCUCL_E_GONE);
    CHECK(OpenLun(0) == RDCUCL_OK);
    CHECK(OpenLun(5) == RDCUCL_E_PARAM);
    CHECK(CloseLun(5, RDCUUAS_SRB_NO_DEVICE) == RDCUCL_E_PARAM);
    CHECK(CloseLun(0, RDCUUAS_SRB_PENDING) == RDCUCL_E_PARAM);
    Detach();
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
    Done(__LINE__);

    /* An abort held for the worker whose victim then completes on its own,
       the host reusing the victim's storage (another unit's number in it)
       before the close of the victim's unit: the held abort is that unit's
       still and completes once, with the close's status; the victim once,
       SUCCESS. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    ReqInit(0, 0, 0x28, 1);
    ReqInit(1, 0, 0x00, 0);
    CHECK(Submit(0) == RDCUCL_OK);
    CHECK(Abort(0, 1) == RDCUCL_OK);
    CHECK(Req[1].Done == 0);
    FkStep();
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    CHECK(Req[1].Done == 0);
    Req[0].R.Lun = 1;
    CHECK(CloseLun(0, RDCUUAS_SRB_NO_DEVICE) == RDCUCL_OK);
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
    Settle();
    CHECK(Req[0].Done == 1 && Req[1].Done == 1 && Fk.AbortTasks == 0);
    Done(__LINE__);

    /* A command in flight: ABORT TASK, answered, inside the close, which
       returns with the command ended with the close's status and its tag
       back; no pass of Work runs inside it (the fake host runs one work
       entry at a time and counts another as a violation). The unit, opened
       again, runs its next request. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.ScriptLength = 1;
    ReqInit(0, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    CHECK(CloseLun(0, RDCUUAS_SRB_NO_DEVICE) == RDCUCL_OK);
    CHECK(Fk.AbortTasks == 1 && Fk.LunResets == 0);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
    Stats(&s);
    CHECK(s.TagsInUse == 0 && s.Quarantined == 0 && !s.Dead);
    Settle();
    CHECK(OpenLun(0) == RDCUCL_OK);
    ReqInit(1, 0, 0x28, 1);
    CHECK(Submit(1) == RDCUCL_OK);
    Settle();
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    Done(__LINE__);

    /* ABORT TASK refused: LOGICAL UNIT RESET, answered, ends the command
       BUS_RESET inside the close. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.ScriptLength = 1;
    Fk.TmfAbort = FK_TMF_FAIL;
    ReqInit(0, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    CHECK(CloseLun(0, RDCUUAS_SRB_NO_DEVICE) == RDCUCL_OK);
    CHECK(Fk.AbortTasks == 1 && Fk.LunResets == 1);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_BUS_RESET);
    Done(__LINE__);

    /* The device not reachable (gone): the command ended at once, its tag
       held, no function sent; the close returns only once its completion
       has run, which the layer below's cancel brings 1.5 s later. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_DATA_HANG;
    Fk.ScriptLength = 1;
    ReqInit(0, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    CHECK(Req[0].Done == 0);
    FakeLe.Dev.Gone = TRUE;
    FakeLe.RefuseNext = RDCUCL_E_GONE;
    ReqInit(1, 1, 0x00, 0);
    (void)Submit(1);                /* its refusal marks the instance gone */
    Fk.NoCancelWork = TRUE;
    ReleaseAt = Now() + 1500UL;
    DeviceHook = Host.WaitHook;
    Host.WaitHook = ReleaseHook;
    t0 = Now();
    CHECK(CloseLun(0, RDCUUAS_SRB_NO_DEVICE) == RDCUCL_OK);
    CHECK(Now() - t0 >= 1500UL);
    CHECK(Fk.AbortTasks == 0);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
    Host.WaitHook = DeviceHook;
    Done(__LINE__);

    /* Streamed, commands of two units in flight: only the closed unit's
       aborted and ended. */
    Start(TRUE);
    CHECK(Attach(TRUE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.Script[1] = FK_ACT_DATA_HANG;
    Fk.ScriptLength = 2;
    ReqInit(0, 0, 0x28, 1);
    ReqInit(1, 1, 0x28, 1);
    ReqInit(2, 0, 0x2A, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    CHECK(Submit(1) == RDCUCL_OK);
    CHECK(Submit(2) == RDCUCL_OK);
    Settle();
    CHECK(Req[2].Done == 1 && Req[2].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    CHECK(CloseLun(0, RDCUUAS_SRB_NO_DEVICE) == RDCUCL_OK);
    CHECK(Fk.AbortTasks == 1);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
    CHECK(Req[1].Done == 0);
    Stats(&s);
    CHECK(!s.Dead && s.TagsInUse == 1);
    Detach();
    CHECK(Req[1].Done == 1);
    Done(__LINE__);
}

/* ------------------------------------------------------------------ */
/* The hold of a unit's queue, and the power entries                  */
/* ------------------------------------------------------------------ */

static RDCUCL_STATUS HoldLun(ULONG lun, int hold)
{
    RDCUCL_STATUS st;

    ClFhEnter(&Host, CLFH_ENT_WORK);
    st = hold ? RdcuUasHoldLun(Inst, lun) : RdcuUasReleaseLun(Inst, lun);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    return st;
}

static RDCUCL_STATUS Flush(ULONG lun)
{
    RDCUCL_STATUS st;

    ClFhEnter(&Host, CLFH_ENT_WORK);
    st = RdcuUasFlush(Inst, lun);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    return st;
}

static RDCUCL_STATUS ResetLun(int ctl)
{
    RDCUCL_STATUS st;

    ClFhEnter(&Host, CLFH_ENT_WORK);
    st = RdcuUasResetLun(Inst, &Req[ctl].R);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    return st;
}

static ULONG Suspend(void)
{
    ULONG answer;

    ClFhEnter(&Host, CLFH_ENT_SUSPEND);
    answer = RdcuUasClass.Suspend(Inst);
    ClFhLeave(&Host, CLFH_ENT_SUSPEND);
    return answer;
}

static RDCUCL_STATUS Resume(ULONG hint)
{
    RDCUCL_STATUS st;

    ClFhEnter(&Host, CLFH_ENT_RESUME);
    st = RdcuUasClass.Resume(Inst, hint);
    ClFhLeave(&Host, CLFH_ENT_RESUME);
    return st;
}

#define QK (RDCUCL_SUSPEND_QUIET | RDCUCL_SUSPEND_KEEP)

static void TestHold(void)
{
    RDCUCL_STATUS st;

    /* A held unit's requests wait; another unit's and one past the hold
       run; the release starts what waited, after the one past it. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    CHECK(HoldLun(0, 1) == RDCUCL_OK);
    ReqInit(0, 0, 0x28, 1);
    ReqInit(1, 1, 0x28, 1);
    ReqInit(2, 0, 0x00, 0);
    Req[2].R.Flags = RDCUUAS_RF_PAST_HOLD;
    CHECK(Submit(0) == RDCUCL_OK);
    CHECK(Submit(1) == RDCUCL_OK);
    CHECK(Submit(2) == RDCUCL_OK);
    Settle();
    CHECK(Req[0].Done == 0);
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    CHECK(Req[2].Done == 1 && Req[2].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    CHECK(HoldLun(0, 1) == RDCUCL_OK);          /* the same hold */
    CHECK(HoldLun(0, 0) == RDCUCL_OK);          /* one release lifts it */
    Settle();
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    CHECK(Req[0].Order > Req[2].Order);

    /* A request accepted before the hold and not yet started stops at the
       pump: the one in flight runs on, one past the hold goes ahead. */
    Fk.Off = TRUE;
    ReqInit(3, 0, 0x28, 1);
    ReqInit(4, 0, 0x28, 1);
    ReqInit(5, 0, 0x00, 0);
    Req[5].R.Flags = RDCUUAS_RF_PAST_HOLD;
    CHECK(Submit(3) == RDCUCL_OK);
    CHECK(Submit(4) == RDCUCL_OK);
    CHECK(HoldLun(0, 1) == RDCUCL_OK);
    CHECK(Submit(5) == RDCUCL_OK);
    Fk.Off = FALSE;
    Settle();
    CHECK(Req[3].Done == 1 && Req[3].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    CHECK(Req[5].Done == 1 && Req[5].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    CHECK(Req[4].Done == 0);
    CHECK(HoldLun(0, 0) == RDCUCL_OK);
    Settle();
    CHECK(Req[4].Done == 1 && Req[4].Order > Req[5].Order);

    /* A held request flushed, aborted, and closed with its unit; the close
       lifts the hold. */
    CHECK(HoldLun(1, 1) == RDCUCL_OK);
    ReqInit(6, 1, 0x28, 1);
    CHECK(Submit(6) == RDCUCL_OK);
    Settle();
    CHECK(Req[6].Done == 0);
    CHECK(Flush(1) == RDCUCL_OK);
    CHECK(Req[6].Done == 1 && Req[6].R.SrbStatus == RDCUUAS_SRB_REQUEST_FLUSHED);
    ReqInit(7, 1, 0x28, 1);
    ReqInit(8, 1, 0x00, 0);
    CHECK(Submit(7) == RDCUCL_OK);
    CHECK(Abort(7, 8) == RDCUCL_OK);
    CHECK(Req[7].Done == 1 && Req[7].R.SrbStatus == RDCUUAS_SRB_ABORTED);
    CHECK(Req[8].Done == 1 && Req[8].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    ReqInit(9, 1, 0x28, 1);
    CHECK(Submit(9) == RDCUCL_OK);
    CHECK(CloseLun(1, RDCUUAS_SRB_NO_DEVICE) == RDCUCL_OK);
    CHECK(Req[9].Done == 1 && Req[9].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
    CHECK(OpenLun(1) == RDCUCL_OK);
    ReqInit(10, 1, 0x28, 1);
    CHECK(Submit(10) == RDCUCL_OK);
    Settle();
    CHECK(Req[10].Done == 1 && Req[10].R.SrbStatus == RDCUUAS_SRB_SUCCESS);

    /* A unit not listed. */
    st = HoldLun(5, 1);
    CHECK(st == RDCUCL_E_PARAM);
    CHECK(HoldLun(5, 0) == RDCUCL_E_PARAM);

    /* Held at the detach: failed NO_DEVICE. */
    CHECK(HoldLun(0, 1) == RDCUCL_OK);
    ReqInit(11, 0, 0x28, 1);
    CHECK(Submit(11) == RDCUCL_OK);
    Settle();
    CHECK(Req[11].Done == 0);
    Done(__LINE__);
    CHECK(Req[11].Done == 1 && Req[11].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);

    /* Streamed: the same, several commands in flight. */
    Start(TRUE);
    CHECK(Attach(TRUE) == RDCUCL_OK);
    CHECK(HoldLun(1, 1) == RDCUCL_OK);
    ReqInit(0, 1, 0x28, 1);
    ReqInit(1, 0, 0x28, 1);
    ReqInit(2, 1, 0x2A, 1);
    Req[2].R.Flags = RDCUUAS_RF_PAST_HOLD;
    CHECK(Submit(0) == RDCUCL_OK);
    CHECK(Submit(1) == RDCUCL_OK);
    CHECK(Submit(2) == RDCUCL_OK);
    Settle();
    CHECK(Req[0].Done == 0 && Req[1].Done == 1 && Req[2].Done == 1);
    CHECK(HoldLun(1, 0) == RDCUCL_OK);
    Settle();
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    Done(__LINE__);
}

static void TestSuspend(void)
{
    RDCUUAS_STATS s;
    ULONG caps, vpds, syncs;

    /* Idle: QUIET and KEEP, each unit read and flushed; a request during
       the hold waits; SAME releases it with no read. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    CHECK(Suspend() == QK);
    CHECK(Fk.Syncs == 2 && Fk.CapReads == 2 && Fk.VpdReads == 4);
    Stats(&s);
    CHECK(s.Holding && s.Sealed && s.Flushed == 2 && s.FlushRefused == 0);
    ReqInit(0, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    Tick(3);
    CHECK(Req[0].Done == 0 && Fk.Commands == 3 + 2 * 5 + 2);
    caps = Fk.CapReads;
    CHECK(Resume(RDCUCL_RESUME_SAME) == RDCUCL_OK);
    CHECK(Fk.CapReads == caps);
    Settle();
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    Stats(&s);
    CHECK(!s.Holding && !s.Sealed && !s.Dead);

    /* A command in flight is drained first; KEPT reads every unit again
       and, the same, releases. */
    ReqInit(1, 1, 0x28, 2);
    CHECK(Submit(1) == RDCUCL_OK);
    CHECK(Req[1].Done == 0);
    CHECK(Suspend() == QK);
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    caps = Fk.CapReads;
    CHECK(Resume(RDCUCL_RESUME_KEPT) == RDCUCL_OK);
    CHECK(Fk.CapReads == caps + 2);

    /* Stacked: the second Suspend reads no identity and keeps nothing; it
       flushes again; KEPT checks against the first's records. */
    CHECK(Suspend() == QK);
    caps = Fk.CapReads;
    vpds = Fk.VpdReads;
    syncs = Fk.Syncs;
    CHECK(Suspend() == RDCUCL_SUSPEND_QUIET);
    CHECK(Fk.CapReads == caps && Fk.VpdReads == vpds && Fk.Syncs == syncs + 2);
    CHECK(Resume(RDCUCL_RESUME_KEPT) == RDCUCL_OK);
    CHECK(Fk.CapReads == caps + 2);

    /* Flushes refused (CHECK CONDITION): counted, still kept. */
    Fk.SyncAct = FK_ACT_CHECK;
    CHECK(Suspend() == QK);
    Stats(&s);
    CHECK(s.Flushed == 0 && s.FlushRefused == 2);
    CHECK(Resume(RDCUCL_RESUME_SAME) == RDCUCL_OK);
    Fk.SyncAct = FK_ACT_NORMAL;

    /* A unit with no serial and no identification page cannot be checked:
       QUIET, not KEEP. */
    Fk.NoVpd = TRUE;
    CHECK(Suspend() == RDCUCL_SUSPEND_QUIET);
    CHECK(Resume(RDCUCL_RESUME_SAME) == RDCUCL_OK);
    Fk.NoVpd = FALSE;

    /* A closed unit is neither read nor flushed. */
    CHECK(CloseLun(1, RDCUUAS_SRB_NO_DEVICE) == RDCUCL_OK);
    syncs = Fk.Syncs;
    CHECK(Suspend() == QK);
    CHECK(Fk.Syncs == syncs + 1);
    CHECK(Resume(RDCUCL_RESUME_KEPT) == RDCUCL_OK);
    Stats(&s);
    CHECK(!s.Dead && s.TagsInUse == 0 && s.Quarantined == 0);
    Done(__LINE__);

    /* Streamed: the same answers. */
    Start(TRUE);
    CHECK(Attach(TRUE) == RDCUCL_OK);
    ReqInit(0, 0, 0x28, 1);
    ReqInit(1, 1, 0x2A, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    CHECK(Submit(1) == RDCUCL_OK);
    CHECK(Suspend() == QK);
    CHECK(Req[0].Done == 1 && Req[1].Done == 1);
    CHECK(Fk.Syncs == 2);
    CHECK(Resume(RDCUCL_RESUME_KEPT) == RDCUCL_OK);
    ReqInit(2, 0, 0x28, 1);
    CHECK(Submit(2) == RDCUCL_OK);
    Settle();
    CHECK(Req[2].Done == 1 && Req[2].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    Done(__LINE__);
}

/* Deferred disk requests use the same drain as other active slots.
   Only their unsent queue entries are withdrawn by the power hold. */
static void TestAsyncIosSuspend(void)
{
    int i;

    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    CHECK(HoldLun(1, 1) == RDCUCL_OK);
    for (i = 0; i < 3; i++) {
        ReqInit(i, i == 0 ? 0 : 1, 0x2A, 1);
        Req[i].R.Flags = RDCUUAS_RF_TIMED | RDCUUAS_RF_ASYNC_IOS;
        Req[i].R.Timing.AcceptedMs = Now();
        Req[i].R.Timing.DeadlineMs = Now() + 40000UL;
        Req[i].R.Timing.ActiveMs = 20000UL;
    }
    ReqInit(3, 1, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK && Submit(1) == RDCUCL_OK && Submit(3) == RDCUCL_OK);
    CHECK(Req[0].Done == 0 && Req[1].Done == 0 && Req[3].Done == 0);
    CHECK(Suspend() == QK);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_ABORTED &&
          Req[1].R.Proof.Flags == (RDCUST_NEVER_STARTED | RDCUST_HANDBACK));
    CHECK(Req[3].Done == 0);
    CHECK(Submit(2) == RDCUCL_E_BUSY && Req[2].Done == 0 &&
          Req[2].R.Proof.Flags == (RDCUST_NEVER_STARTED | RDCUST_HANDBACK));
    CHECK(Resume(RDCUCL_RESUME_SAME) == RDCUCL_OK);
    CHECK(HoldLun(1, 0) == RDCUCL_OK);
    Settle();
    CHECK(Req[3].Done == 1 && Req[3].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    Done(__LINE__);

    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    CHECK(HoldLun(1, 1) == RDCUCL_OK);
    ReqInit(0, 1, 0x2A, 1);
    Req[0].R.Flags = RDCUUAS_RF_TIMED | RDCUUAS_RF_ASYNC_IOS;
    Req[0].R.Timing.AcceptedMs = Now();
    Req[0].R.Timing.DeadlineMs = Now() + 40000UL;
    Req[0].R.Timing.ActiveMs = 20000UL;
    CHECK(Submit(0) == RDCUCL_OK && Req[0].Done == 0);
    ClFhEnter(&Host, CLFH_ENT_WORK);
    RdcuUasHoldDispatch(Inst);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_ABORTED &&
          Req[0].R.Proof.Flags == (RDCUST_NEVER_STARTED | RDCUST_HANDBACK));
    CHECK(Resume(RDCUCL_RESUME_SAME) == RDCUCL_OK);
    CHECK(HoldLun(1, 0) == RDCUCL_OK);
    ReqInit(1, 1, 0x2A, 1);
    Req[1].R.Flags = RDCUUAS_RF_TIMED | RDCUUAS_RF_ASYNC_IOS;
    Req[1].R.Timing.AcceptedMs = Now();
    Req[1].R.Timing.DeadlineMs = Now() + 40000UL;
    Req[1].R.Timing.ActiveMs = 20000UL;
    CHECK(Submit(1) == RDCUCL_OK);
    Settle();
    CHECK(Req[0].Done == 1 && Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    Done(__LINE__);
}

static void TestSuspendDrain(void)
{
    RDCUUAS_STATS s;
    ULONG syncs;
    ULONG before;

    /* A command that times out during the drain: its recovery runs inside
       Suspend (ABORT TASK), then QUIET and KEEP. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.TickInHook = TRUE;
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.ScriptLength = 1;
    ReqInit(0, 0, 0x28, 1);
    Req[0].R.TimeoutS = 2;
    CHECK(Submit(0) == RDCUCL_OK);
    CHECK(Suspend() == QK);
    CHECK(Fk.AbortTasks == 1);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_TIMEOUT);
    CHECK(Resume(RDCUCL_RESUME_SAME) == RDCUCL_OK);
    Done(__LINE__);

    /* A command that times out near the end of the 30 s, its ABORT TASK
       never answered: that action runs to its own bound, the device reset
       it owes is not begun inside Suspend, which answers 0; Work does it
       after the release. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.TickInHook = TRUE;
    Fk.TmfAbort = FK_TMF_SILENT;
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.ScriptLength = 1;
    ReqInit(0, 0, 0x28, 1);
    Req[0].R.TimeoutS = 28;
    CHECK(Submit(0) == RDCUCL_OK);
    before = Now();
    CHECK(Suspend() == 0);
    CHECK(Fk.AbortTasks == 1 && ResetsBegun == 0);
    CHECK(Now() - before < 34000UL);
    CHECK(Req[0].Done == 0);
    CHECK(Resume(RDCUCL_RESUME_SAME) == RDCUCL_OK);
    Settle();
    CHECK(ResetsBegun == 1);
    CHECK(Req[0].Done == 1);
    Done(__LINE__);

    /* Streamed, on a contract device: a command timing out 28 s into the
       drain, its ABORT TASK answered, owes the stream recovery, whose
       proof waits for the transfers' cancels, which the layer below never
       ends: no poll past the 30 s and no reset inside Suspend, which
       answers 0 with the recovery still owed; Work ends it after the
       release. */
    Start(TRUE);
    FakeLe.HcFlagged = TRUE;
    CHECK(Attach(TRUE) == RDCUCL_OK);
    Fk.TickInHook = TRUE;
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.ScriptLength = 1;
    ReqInit(0, 0, 0x28, 1);
    Req[0].R.TimeoutS = 28;
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    Fk.NoCancelWork = TRUE;
    before = Now();
    CHECK(Suspend() == 0);
    Stats(&s);
    CHECK(Fk.AbortTasks == 1 && ResetsBegun == 0);
    CHECK(Now() - before < 31000UL);
    Stats(&s);
    CHECK(s.StreamOwed);
    Fk.NoCancelWork = FALSE;
    CHECK(Resume(RDCUCL_RESUME_SAME) == RDCUCL_OK);
    Settle();
    Stats(&s);
    CHECK(!s.StreamOwed && Req[0].Done == 1);
    Done(__LINE__);

    /* The same, the cancels ended, so the proof lets the gated pipes be
       reset; the first reset, taking 3 s, fails past the 30 s: no device
       reset inside Suspend, the pipes not yet reset, the failed one
       included, left gated and owed; Work resets them after the release
       before the barrier drops. */
    Start(TRUE);
    FakeLe.HcFlagged = TRUE;
    CHECK(Attach(TRUE) == RDCUCL_OK);
    Fk.TickInHook = TRUE;
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.ScriptLength = 1;
    ReqInit(0, 0, 0x28, 1);
    Req[0].R.TimeoutS = 28;
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    FakeLe.OpWait = 3000;
    FakeLe.PipeResetStatus = RDCUCL_E_IO;
    before = Now();
    CHECK(Suspend() == 0);
    FakeLe.OpWait = 0;
    CHECK(Fk.AbortTasks == 1 && ResetsBegun == 0 && FakeLe.PipeResets == 0);
    CHECK(Now() - before < 40000UL);
    Stats(&s);
    CHECK(s.StreamOwed);
    CHECK(Resume(RDCUCL_RESUME_SAME) == RDCUCL_OK);
    Settle();
    Stats(&s);
    CHECK(!s.StreamOwed && FakeLe.PipeResets >= 1);
    CHECK(Req[0].Done == 1);
    Done(__LINE__);

    /* A command that does not end within the phase: 0, nothing flushed;
       the hold stands until Resume. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.ScriptLength = 1;
    ReqInit(0, 0, 0x28, 1);
    Req[0].R.TimeoutS = 600;
    CHECK(Submit(0) == RDCUCL_OK);
    CHECK(Suspend() == 0);
    CHECK(Fk.Syncs == 0);
    Stats(&s);
    CHECK(s.Holding && !s.Sealed);
    CHECK(Req[0].Done == 0);
    CHECK(Resume(RDCUCL_RESUME_SAME) == RDCUCL_OK);
    Done(__LINE__);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);

    /* A flush never answered: abandoned at its bound, 0; after the
       release the tick's recovery ends it. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.SyncAct = FK_ACT_SILENT;
    CHECK(Suspend() == 0);
    syncs = Fk.Syncs;
    CHECK(syncs == 1);
    Stats(&s);
    CHECK(!s.Sealed);
    Fk.SyncAct = FK_ACT_NORMAL;
    CHECK(Resume(RDCUCL_RESUME_SAME) == RDCUCL_OK);
    Tick(15);
    CHECK(Fk.AbortTasks == 1);
    Stats(&s);
    CHECK(s.TagsInUse == 0 && !s.Dead);
    Done(__LINE__);

    /* The detach begun during the drain: 0, admission closed. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.ScriptLength = 1;
    ReqInit(0, 0, 0x28, 1);
    Req[0].R.TimeoutS = 600;
    CHECK(Submit(0) == RDCUCL_OK);
    DetachInWait(DW_LOOKS, 200);
    CHECK(Suspend() == 0);
    ReqInit(1, 0, 0x00, 0);
    CHECK(Submit(1) == RDCUCL_E_GONE);
    Done(__LINE__);
}

/* A peer's reset's begin entry, then a Suspend: it stands for a Suspend
   on the host's executor while the peer's reset runs on the peer's
   thread, between the begin and the end. The peer's work entry, which
   PeerDevReset enters on the one fake host, is left around the Suspend,
   as it is another instance's. */
static ULONG BeginAnswer;

static void SuspendAfterBegin(PVOID c)
{
    TBegin(c);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    BeginAnswer = Suspend();
    ClFhEnter(&Host, CLFH_ENT_WORK);
}

static void TestSealed(void)
{
    RDCUUAS_STATS s;
    ULONG resets;

    /* While sealed nothing reaches the device: a reset asked of the unit
       waits (a pass of Work does nothing), and runs after SAME. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    CHECK(Suspend() == QK);
    ReqInit(0, 0, 0x00, 0);
    CHECK(ResetLun(0) == RDCUCL_OK);
    resets = Fk.LunResets;
    Host.Wakes++;                   /* a pass asked before the seal */
    RunWork();
    Tick(5);
    CHECK(Fk.LunResets == resets && Req[0].Done == 0);
    CHECK(Resume(RDCUCL_RESUME_SAME) == RDCUCL_OK);
    Settle();
    CHECK(Fk.LunResets == resets + 1);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    Done(__LINE__);

    /* A second Suspend lifts the seal of the first: what waited runs
       before its own drain ends. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    CHECK(Suspend() == QK);
    ReqInit(0, 1, 0x00, 0);
    CHECK(ResetLun(0) == RDCUCL_OK);
    resets = Fk.LunResets;
    CHECK(Suspend() == RDCUCL_SUSPEND_QUIET);
    CHECK(Fk.LunResets == resets + 1 && Req[0].Done == 1);
    Stats(&s);
    CHECK(s.Sealed && s.Holding);
    CHECK(Resume(RDCUCL_RESUME_SAME) == RDCUCL_OK);
    Done(__LINE__);

    /* A peer function's reset of the device after QUIET: the restore
       refused, so nothing reaches the device (the alternate stays 0); the
       instance ended, the cycle asked only after Resume. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    CHECK(Suspend() == QK);
    CHECK(PeerDevReset() != RDCUCL_OK);
    CHECK(FakeLe.Dev.Alt[0] == 0);
    Settle();
    Stats(&s);
    CHECK(s.Dead && FakeLe.CyclesAsked == 0);
    CHECK(Resume(RDCUCL_RESUME_SAME) == RDCUCL_E_GONE);
    Settle();
    CHECK(FakeLe.CyclesAsked == 1);
    Done(__LINE__);

    /* A Suspend between a peer's reset's begin entry and its end, which a
       peer's thread runs beside the host's executor, every unit closed so
       nothing is read or flushed: no proof, 0. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    CHECK(CloseLun(0, RDCUUAS_SRB_NO_DEVICE) == RDCUCL_OK);
    CHECK(CloseLun(1, RDCUUAS_SRB_NO_DEVICE) == RDCUCL_OK);
    FakeLe.ResetBegin = SuspendAfterBegin;
    BeginAnswer = 99;
    CHECK(PeerDevReset() == RDCUCL_OK);
    FakeLe.ResetBegin = TBegin;
    CHECK(BeginAnswer == 0);
    Stats(&s);
    CHECK(s.Holding && !s.Sealed && !s.Dead);
    CHECK(Resume(RDCUCL_RESUME_SAME) == RDCUCL_OK);
    Done(__LINE__);
}

static void TestGoneWhileSealed(void)
{
    RDCUUAS_STATS s;

    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    CHECK(Suspend() == QK);
    ReqInit(0, 0, 0x28, 1);
    ReqInit(1, 1, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    CHECK(Submit(1) == RDCUCL_OK);
    Stats(&s);
    CHECK(s.Holding && s.Sealed && s.Active == 0);
    CHECK(Req[0].Done == 0 && Req[1].Done == 0);

    /* A quiet seal has no transfer to complete. Force a status submit
       through the engine's action runner so the fake can refuse it GONE.
       No slot is active to ask for recovery through the fault path. */
    FakeLe.Dev.Gone = TRUE;
    ClFhEnter(&Host, CLFH_ENT_WORK);
    UasTestPostSharedStatus(Inst);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    Settle();
    Stats(&s);
    CHECK(s.Gone && s.Sealed && !s.Dead);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
    CHECK(Fk.Tmfs == 0 && Fk.PortResets == 0);
    Detach();
    CHECK(Req[0].Done == 1 && Req[1].Done == 1);
    Done(__LINE__);
}

static void TestResumeFail(void)
{
    RDCUUAS_STATS s;
    ULONG cycles;

    /* KEPT, and the units are not the ones recorded: the instance ended,
       the held request NO_DEVICE, the cycle asked. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    CHECK(Suspend() == QK);
    ReqInit(0, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    Fk.IdGen++;
    cycles = FakeLe.DevResets;
    CHECK(Resume(RDCUCL_RESUME_KEPT) == RDCUCL_E_GONE);
    Settle();
    CHECK(FakeLe.DevResets == cycles + 1);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
    Stats(&s);
    CHECK(s.Dead && !s.Holding && !s.Sealed);
    ReqInit(1, 0, 0x00, 0);
    CHECK(Submit(1) == RDCUCL_E_GONE);
    /* Not running: Suspend answers 0 and holds nothing. */
    CHECK(Suspend() == 0);
    Stats(&s);
    CHECK(!s.Holding);
    CHECK(Resume(RDCUCL_RESUME_SAME) == RDCUCL_E_GONE);
    Done(__LINE__);

    /* LOST, with a reset held meanwhile: failed NO_DEVICE by a pass. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    CHECK(Suspend() == QK);
    ReqInit(0, 1, 0x00, 0);
    CHECK(ResetLun(0) == RDCUCL_OK);
    CHECK(Resume(RDCUCL_RESUME_LOST) == RDCUCL_E_GONE);
    Settle();
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
    Done(__LINE__);

    /* Any other hint is LOST; a command still in flight (Suspend answered
       0) is ended NO_DEVICE, its tag held. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.ScriptLength = 1;
    ReqInit(0, 0, 0x28, 1);
    Req[0].R.TimeoutS = 600;
    CHECK(Submit(0) == RDCUCL_OK);
    CHECK(Suspend() == 0);
    CHECK(Resume(7) == RDCUCL_E_GONE);
    Settle();
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
    Stats(&s);
    CHECK(s.Dead && s.Quarantined != 0);
    Done(__LINE__);

    /* Removed while asleep: Detach after Suspend with no Resume. */
    Start(TRUE);
    CHECK(Attach(TRUE) == RDCUCL_OK);
    CHECK(Suspend() == QK);
    ReqInit(0, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    Done(__LINE__);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
}

/* The lower edge advertises string 1, with one language and a UTF-16
   serial. Follow the request's length as a USB device does. */
static UCHAR UsbSerialByte;
static BOOLEAN UsbNoLanguages;
static BOOLEAN UsbAtWakeDeadline;
static ULONG WakeDeadline;
static RDCUCL_STATUS IdentityControl(const UCHAR *setup, PVOID buffer,
                                    ULONG want, ULONG *got)
{
    UCHAR serial[8] = { 8, 3, 'U', 0, 'S', 0, 'B', 0 };
    static const UCHAR lang[] = { 4, 3, 9, 4 };
    const UCHAR *data;

    CHECK(setup[0] == 0x80 && setup[1] == 6 && setup[3] == 3);
    serial[6] = UsbSerialByte;
    if (setup[2] == 0 && UsbNoLanguages)
        return RDCUCL_E_STALL;
    CHECK(setup[2] == 0 || (setup[2] == 1 && setup[4] == 9 && setup[5] == 4));
    data = setup[2] ? serial : lang;
    *got = want < data[0] ? want : data[0];
    memcpy(buffer, data, *got);
    if (setup[2] == 1 && UsbAtWakeDeadline)
        ClFhSetClock(WakeDeadline);
    return RDCUCL_OK;
}

static void TestStrongIdentity(void)
{
    enum {
        SAME80, SERIAL, CAPACITY, BLOCK_LENGTH, DATA, ATTENTION28, ATTENTION29,
        SAME83, BLANK80, USB, USB_CHANGE, NO_SERIAL, ADVERTISED_FAIL,
        WAKE_VPD_FAIL, BOTH_EMPTY, EMPTY_SERIAL, INSERTED, REMOVED, OVERSIZED,
        FIXED_DATA, SHORT, TIMEOUT, FLUSH28, STACKED28, SLEEP28, USB_SHORT,
        USB_LANG_REFUSED, SOURCE_CHANGED, PREFER_80, REPLACED_83,
        WAKE_READY, CAPTURE_STOPPED, WAKE_DEADLINE, RESERVED80, EMPTY_DESIGNATOR,
        CASES
    };
    static const UCHAR descriptor[18] = { 18, 1, 0, 2, 0, 0, 0, 64,
                                         0, 0, 0, 0, 0, 0, 0, 0, 1, 1 };
    RDCUUAS_STATS stats;
    ULONG run, c, cycles, answer, readCount, capReads, wakeStart;
    BOOLEAN stream, noKeep, keep;

    for (run = 0; run < 2 * CASES; run++) {
        c = run % CASES;
        stream = (BOOLEAN)(run >= CASES);
        printf("  strong identity case %lu (%s)\n", (unsigned long)c,
               stream ? "streamed" : "streamless");
        Start(stream);
        UsbAtWakeDeadline = FALSE;
        if (c == WAKE_DEADLINE)
            Fk.LunCount = 1;
        CHECK(Attach(stream) == RDCUCL_OK);
        Fk.Removable = (BOOLEAN)(c != FIXED_DATA && c != WAKE_READY &&
                                 c != CAPTURE_STOPPED);
        Fk.NoPage80 = (BOOLEAN)(c == SAME83 || c == USB || c == REPLACED_83 ||
                                 c == EMPTY_DESIGNATOR);
        if (c == RESERVED80)
            Fk.Page80Reserved = 0xFF;
        Fk.EmptyDesignator = (BOOLEAN)(c == EMPTY_DESIGNATOR);
        if (c == CAPTURE_STOPPED)
            Fk.NotReadyAscq = 2;
        Fk.NoPage83 = (BOOLEAN)(c == USB);
        Fk.Blank80 = (BOOLEAN)(c == BLANK80);
        Fk.NoVpd = (BOOLEAN)(c == USB_CHANGE || c == NO_SERIAL ||
                             c == USB_SHORT || c == USB_LANG_REFUSED ||
                             c == WAKE_DEADLINE);
        Fk.FailVpd = c == ADVERTISED_FAIL ? 0x80 : c == PREFER_80 ? 0x83 : 0;
        Fk.NoMedium = (BOOLEAN)(c == BOTH_EMPTY || c == EMPTY_SERIAL ||
                                 c == INSERTED || c == WAKE_DEADLINE);
        Fk.BlockLength = c == OVERSIZED ? 4097 : (c == SAME80 || c == DATA || c == TIMEOUT) ? 4096 : 512;
        if (c == USB || c == USB_CHANGE || c == ADVERTISED_FAIL ||
            c == USB_SHORT || c == USB_LANG_REFUSED || c == WAKE_DEADLINE) {
            FakeLe.Device = descriptor;
            FakeLe.ControlAnswer = IdentityControl;
            UsbSerialByte = 'B';
            UsbNoLanguages = (BOOLEAN)(c == USB_LANG_REFUSED);
            if (c == USB_SHORT)
                FakeLe.MaxControl = 4;
        }
        if (c == FLUSH28 || c == SLEEP28) {
            Fk.AttentionOp = c == FLUSH28 ? 0x35 : 0x12;
            Fk.AttentionAsc = 0x28;
        }
        if (c == SHORT) {
            Fk.ReadAct = FK_ACT_SHORT;
            Fk.ShortBy = 1;
        }
        noKeep = (BOOLEAN)(c == NO_SERIAL || c == ADVERTISED_FAIL || c == OVERSIZED ||
                           c == SHORT || c == FLUSH28 || c == SLEEP28 ||
                           c == USB_SHORT || c == CAPTURE_STOPPED);
        answer = Suspend();
        CHECK(answer == (noKeep ? RDCUCL_SUSPEND_QUIET : QK));
        CHECK(Fk.Starts == 0);
        if (noKeep || answer != QK) {
            Done(__LINE__);
            continue;
        }
        if (c == SAME80 || c == SAME83)
            CHECK(Fk.FirstSync > 0 && Fk.FirstSync < Fk.FirstRead);
        if (c == USB || c == USB_CHANGE || c == USB_LANG_REFUSED)
            CHECK(FakeLe.Controls == 2);
        if (c == STACKED28) {
            Fk.AttentionOp = 0x35;
            Fk.AttentionAsc = 0x28;
            CHECK(Suspend() == RDCUCL_SUSPEND_QUIET);
        }
        ReqInit(0, 0, 0x28, Fk.BlockLength / 512);
        Req[0].R.Cdb[8] = 1;
        CHECK(Submit(0) == RDCUCL_OK);
        CHECK(Req[0].Done == 0);
        switch (c) {
        case SERIAL: case EMPTY_SERIAL: case REPLACED_83: Fk.IdGen++; break;
        case CAPACITY: Fk.LastLba++; break;
        case BLOCK_LENGTH: Fk.BlockLength = 1024; break;
        case DATA: case FIXED_DATA: Fk.ChangedLun = 2; break;
        case ATTENTION28: case ATTENTION29:
            Fk.AttentionOp = 0x28;
            Fk.AttentionAsc = c == ATTENTION28 ? 0x28 : 0x29;
            break;
        case USB_CHANGE: UsbSerialByte++; break;
        case WAKE_VPD_FAIL: Fk.FailVpd = 0x80; break;
        case INSERTED: case REMOVED: Fk.NoMedium = (BOOLEAN)(c == REMOVED); break;
        case TIMEOUT: Fk.ReadAct = FK_ACT_SILENT; break;
        case SOURCE_CHANGED: Fk.NoPage80 = TRUE; break;
        case WAKE_READY: Fk.NotReadyAscq = 1; break;
        case WAKE_DEADLINE:
            /* The last read returns matching bytes at the phase deadline. */
            WakeDeadline = Now() + 30000UL;
            UsbAtWakeDeadline = TRUE;
            break;
        }
        keep = (BOOLEAN)(c == SAME80 || c == SAME83 || c == BLANK80 || c == USB ||
                         c == ATTENTION29 || c == BOTH_EMPTY || c == USB_LANG_REFUSED ||
                         c == PREFER_80 || c == WAKE_READY || c == RESERVED80 ||
                         c == EMPTY_DESIGNATOR);
        cycles = FakeLe.DevResets;
        readCount = Fk.Commands;
        capReads = Fk.CapReads;
        wakeStart = Now();
        CHECK(Resume(RDCUCL_RESUME_KEPT) == (keep ? RDCUCL_OK : RDCUCL_E_GONE));
        CHECK(Fk.Commands > readCount);
        if (c == WAKE_READY) {
            CHECK(Fk.Starts == 1 && Fk.CapReads > capReads + 1);
            CHECK(Now() - wakeStart >= 500UL);
        }
        Settle();
        Stats(&stats);
        CHECK(Req[0].Done == 1);
        if (keep) {
            CHECK(!stats.Dead && Req[0].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
            CHECK(Req[0].Buf[1] == 1 && Req[0].Buf[Fk.BlockLength - 1] == 0xFF);
        } else {
            CHECK(stats.Dead && FakeLe.DevResets == cycles + 1);
            CHECK(Req[0].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
        }
        Done(__LINE__);
    }
}

/* ------------------------------------------------------------------ */
/* The close of a unit on a thread of the host's own, beside Work     */
/* ------------------------------------------------------------------ */

/* The host's executor (the fake host with no thread, rdcuclfh.h): Work
   runs on its stack, parking at every wait; the test's own stack stands
   for a thread of the host's own (a WDM front end's Plug and Play), which
   calls RdcuUasCloseLun in work context outside every entry. While that
   call waits, RaceHook lets the executor run as the other thread would:
   the entry parked there is resumed when it is ready (RaceMode 1), or Work
   is called onto it at the first look (RaceMode 2). */
static CLFH_EXEC RaceX;
static int RaceMode;
static int RaceCalled;
static ULONG RaceResets;            /* Fk.LunResets when the close returned */
static ULONG RaceResetsMax;         /* Fk.LunResets seen while the close ran */

static ULONG WorkBody(PVOID c, ULONG *nb)
{
    (void)c;
    return RdcuUasClass.Work(Inst, nb);
}

static void RaceRun(int call)
{
    int saved = ClFhContext();
    ULONG nb;

    ClFhSetContext(CLFH_CTX_NONE);
    if (call)
        (void)ClFhExecCall(&RaceX, &Host, CLFH_ENT_WORK, WorkBody, NULL, &nb);
    else if (ClFhExecReady(&RaceX))
        (void)ClFhExecResume(&RaceX, &nb);
    ClFhSetContext(saved);
}

static void RaceHook(RDCUCL_HOST *host, PVOID context)
{
    DeviceHook(host, context);
    if (Fk.LunResets > RaceResetsMax)
        RaceResetsMax = Fk.LunResets;
    if (RaceMode == 2 && !RaceCalled) {
        RaceCalled = 1;
        RaceRun(1);
    } else if (RaceMode == 3) {
        if (!RaceCalled) {
            RaceCalled = 1;
            ClFhDetachBegin(host);
        }
    } else if (RaceX.State == CLFH_EXEC_PARKED) {
        RaceRun(0);
    }
}

/* The close, called on the test's stack in work context with no entry. */
static RDCUCL_STATUS CloseOnThread(ULONG lun)
{
    RDCUCL_STATUS st;
    int saved = ClFhContext();

    DeviceHook = Host.WaitHook;
    Host.WaitHook = RaceHook;
    ClFhSetContext(CLFH_CTX_WORK);
    st = RdcuUasCloseLun(Inst, lun, RDCUUAS_SRB_NO_DEVICE);
    ClFhSetContext(saved);
    Host.WaitHook = DeviceHook;
    RaceResets = Fk.LunResets;
    return st;
}

/* The executor run until it is idle, the device and the clock beside. */
static void RaceDrain(void)
{
    ULONG nb;
    int n;

    for (n = 0; n < 100000 && RaceX.State == CLFH_EXEC_PARKED; n++) {
        if (ClFhExecReady(&RaceX))
            (void)ClFhExecResume(&RaceX, &nb);
        else {
            ClFhAdvance(1);
            FkStep();
        }
    }
}

static void TestCloseRace(void)
{
    RDCUUAS_STATS s;
    ULONG nb;

    /* Work parked in its ABORT TASK of unit 1's timed-out command when the
       close of unit 1 comes: the close waits for the pass, which ends the
       command TIMEOUT; the close then finds nothing of its unit in flight
       and sends no function of its own. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    CHECK(ClFhExecInit(&RaceX, 0) == 1);
    RaceMode = 1;
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.ScriptLength = 1;
    ReqInit(0, 1, 0x28, 1);
    Req[0].R.TimeoutS = 1;
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    ClFhSetClock(Now() + 1000UL);   /* the tick ages it; Work is the executor's */
    ClFhEnter(&Host, CLFH_ENT_DEFERRED);
    RdcuUasClass.Deferred(Inst);
    ClFhLeave(&Host, CLFH_ENT_DEFERRED);
    CHECK(ClFhExecCall(&RaceX, &Host, CLFH_ENT_WORK, WorkBody, NULL, &nb) ==
          RDCUCL_WORK_PARKED);
    WakesRun = Host.Wakes;
    CHECK(Fk.AbortTasks == 0);      /* sent, not yet taken by the device */
    CHECK(CloseOnThread(1) == RDCUCL_OK);
    CHECK(RaceX.State == CLFH_EXEC_IDLE);
    CHECK(Fk.AbortTasks == 1 && Fk.LunResets == 0);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_TIMEOUT);
    Stats(&s);
    CHECK(s.TagsInUse == 0 && s.Quarantined == 0 && !s.Dead);
    ReqInit(1, 1, 0x00, 0);
    CHECK(Submit(1) == RDCUCL_E_GONE);
    Done(__LINE__);

    /* The close first, in its ABORT TASK of unit 0's command, when the
       executor runs Work for a reset of unit 1 held meanwhile: Work waits
       for the close's turn; the reset goes once the close has ended its
       commands. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    CHECK(ClFhExecInit(&RaceX, 0) == 1);
    RaceMode = 2;
    RaceCalled = 0;
    RaceResetsMax = 0;
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.ScriptLength = 1;
    ReqInit(0, 0, 0x28, 1);
    Req[0].R.TimeoutS = 600;
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    ReqInit(1, 1, 0x00, 0);
    CHECK(ResetLun(1) == RDCUCL_OK);
    WakesRun = Host.Wakes;          /* Work is the executor's, not RunWork's */
    CHECK(CloseOnThread(0) == RDCUCL_OK);
    CHECK(RaceCalled);
    CHECK(RaceResetsMax == 0 && RaceResets == 0);
    CHECK(Fk.AbortTasks == 1);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
    CHECK(Req[1].Done == 0);
    CHECK(RaceX.State == CLFH_EXEC_PARKED);
    RaceDrain();
    CHECK(RaceX.State == CLFH_EXEC_IDLE);
    CHECK(Fk.LunResets == 1);
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    RaceMode = 0;
    Done(__LINE__);

    /* The detach begun while the close waits for the turn a parked pass
       of Work holds: the close returns, reaching nothing, while Work is
       still parked; the host enters Detach only once both have returned
       (rdcuasif.h, at RdcuUasCloseLun, "Which thread"). */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    CHECK(ClFhExecInit(&RaceX, 0) == 1);
    RaceMode = 3;
    RaceCalled = 0;
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.ScriptLength = 1;
    ReqInit(0, 1, 0x28, 1);
    Req[0].R.TimeoutS = 1;
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    ClFhSetClock(Now() + 1000UL);
    ClFhEnter(&Host, CLFH_ENT_DEFERRED);
    RdcuUasClass.Deferred(Inst);
    ClFhLeave(&Host, CLFH_ENT_DEFERRED);
    CHECK(ClFhExecCall(&RaceX, &Host, CLFH_ENT_WORK, WorkBody, NULL, &nb) ==
          RDCUCL_WORK_PARKED);
    WakesRun = Host.Wakes;
    CHECK(CloseOnThread(1) == RDCUCL_OK);
    CHECK(RaceCalled);
    CHECK(RaceX.State == CLFH_EXEC_PARKED);
    CHECK(Fk.LunResets == 0);
    RaceDrain();
    CHECK(RaceX.State == CLFH_EXEC_IDLE);
    CHECK(Fk.LunResets == 0);
    RaceMode = 0;
    Done(__LINE__);
}

/* ------------------------------------------------------------------ */
/* A drive's own settings (record 0012, section 2, class D)           */
/* ------------------------------------------------------------------ */

/* An ATA PASS-THROUGH with no data phase: (16), 85h, or (12), A1h. */
static void AtaInit(int i, ULONG lun, UCHAR op)
{
    ReqInit(i, lun, 0x00, 0);
    Req[i].R.Cdb[0] = op;
    Req[i].R.CdbLength = (op == 0x85) ? 16 : 12;
}

static int LocalProof(int i)
{
    return Req[i].R.Proof.Flags == (RDCUST_NEVER_STARTED | RDCUST_HANDBACK | RDCUST_ENGINE_LOCAL);
}

/* CHECK CONDITION, nothing
   moved, fixed sense ILLEGAL REQUEST with the ASC given (24h, INVALID
   FIELD IN CDB; 20h, INVALID COMMAND OPERATION CODE). */
static int LocalAnswer(int i, UCHAR asc)
{
    TREQ *t = &Req[i];

    return t->Done == 1 &&
           t->R.SrbStatus == (RDCUUAS_SRB_ERROR | RDCUUAS_SRB_AUTOSENSE_VALID) &&
           t->R.ScsiStatus == UAS_SCSI_CHECK_CONDITION && t->R.Transferred == 0 &&
           t->R.SenseLength == 18 && t->Sense[0] == 0x70 && t->Sense[2] == 0x05 &&
           t->Sense[7] == 10 && t->Sense[12] == asc && t->Sense[13] == 0x00;
}

static void TestSettings(void)
{
    RDCUUAS_STATS s;
    const RDCUCL_SETTING *set;
    ULONG cmds;

    /* The class table's settings, as question 129 names them. */
    set = RdcuUasClass.Settings;
    CHECK(RdcuUasClass.SettingCount == 5 && set != NULL);
    if (set != NULL && RdcuUasClass.SettingCount == 5) {
        CHECK(strcmp(set[0].Name, "RdcUsbUasNoAtaPassThrough") == 0);
        CHECK(strcmp(set[1].Name, "RdcUsbUasFastReset") == 0);
        CHECK(set[0].Default == 0 && set[0].Min == 0 && set[0].Max == 1);
        CHECK(set[1].Default == 0 && set[1].Min == 0 && set[1].Max == 1);
    }

    /* At their defaults: an ATA PASS-THROUGH goes to the drive. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Stats(&s);
    CHECK(!s.NoAtaPassThrough && !s.FastReset && !s.FastArmed && s.AtaRefused == 0);
    cmds = Fk.Commands;
    AtaInit(0, 0, 0x85);
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    CHECK(Fk.Commands == cmds + 1 && Fk.LastCdb0 == 0x85);
    Done(__LINE__);

    /* A value outside 0 to 1 reads as the default. */
    Start(FALSE);
    ClFhConfigStore(&Host, 0, 2);
    ClFhConfigStore(&Host, 1, 7);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Stats(&s);
    CHECK(!s.NoAtaPassThrough && !s.FastReset);
    cmds = Fk.Commands;
    AtaInit(0, 0, 0xA1);
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    CHECK(Req[0].Done == 1 && Fk.Commands == cmds + 1);
    Done(__LINE__);

    /* RdcUsbUasNoAtaPassThrough 1: (16) and (12) answered with no device
       contact, completed by a pass of Work, not inside the submit; the
       sense as the request allows it; any other command goes on. */
    Start(FALSE);
    ClFhConfigStore(&Host, 0, 1);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Stats(&s);
    CHECK(s.NoAtaPassThrough && !s.FastReset);
    cmds = Fk.Commands;
    AtaInit(0, 0, 0x85);
    Req[0].R.Cdb[1] = 5 << 1;    /* PIO data-out */
    Req[0].R.Direction = UAS_DIR_OUT;
    Req[0].R.Buffer = Req[0].Buf;
    Req[0].R.Length = 512;
    CHECK(Submit(0) == RDCUCL_OK);
    CHECK(Req[0].Done == 0);
    Settle();
    CHECK(LocalAnswer(0, 0x24) && LocalProof(0));
    AtaInit(1, 1, 0xA1);
    Req[1].R.Flags = RDCUUAS_RF_TIMED;
    Req[1].R.Timing.AcceptedMs = Now();
    Req[1].R.Timing.DeadlineMs = Now() + 40000UL;
    Req[1].R.Timing.ActiveMs = 20000UL;
    CHECK(Submit(1) == RDCUCL_OK);
    Settle();
    CHECK(LocalAnswer(1, 0x24) && LocalProof(1));
    AtaInit(2, 0, 0x85);
    Req[2].R.Flags = RDCUUAS_RF_NO_SENSE;
    CHECK(Submit(2) == RDCUCL_OK);
    Settle();
    CHECK(Req[2].Done == 1 && Req[2].R.SrbStatus == RDCUUAS_SRB_ERROR &&
          Req[2].R.SenseLength == 0 && Req[2].R.ScsiStatus == UAS_SCSI_CHECK_CONDITION);
    AtaInit(3, 0, 0x85);
    Req[3].R.SenseRoom = 4;
    CHECK(Submit(3) == RDCUCL_OK);
    Settle();
    CHECK(Req[3].Done == 1 && Req[3].R.SenseLength == 4 &&
          Req[3].R.SrbStatus == (RDCUUAS_SRB_ERROR | RDCUUAS_SRB_AUTOSENSE_VALID));
    CHECK(Fk.Commands == cmds);
    /* each noted as event 5 where it was taken, with the answer's whole
       sense whatever the request had room for, no slot and no timeout */
    Fails();
    CHECK(Fl.Count == 4 && FailEvents(RDCUUAS_FAIL_E_LOCAL) == 4);
    CHECK(FailAt(1) != NULL && FailAt(1)->Opcode == 0xA1 &&
          FailAt(1)->ProofFlags == (RDCUST_NEVER_STARTED | RDCUST_HANDBACK | RDCUST_ENGINE_LOCAL));
    CHECK(FailAt(2) != NULL && FailAt(2)->SenseLength == 18 && FailAt(2)->Sense[12] == 0x24);
    if (FailAt(3) != NULL) {
        const RDCUUAS_FAIL *f = FailAt(3);

        CHECK(f->SenseLength == 18 && f->Sense[0] == 0x70 && f->Sense[2] == 0x05 && f->Sense[12] == 0x24);
        CHECK(f->Opcode == 0x85 && f->Tag == 0 && f->SlotState == 0 && f->Xfers == 0 && f->TimeoutS == 0);
        CHECK(f->SrbStatus == RDCUUAS_SRB_ERROR && f->ScsiStatus == UAS_SCSI_CHECK_CONDITION);
        CHECK(f->Origin == RDCUUAS_FAIL_O_CLASS && f->Length == 0);
    }
    ReqInit(4, 0, 0x28, 1);
    CHECK(Submit(4) == RDCUCL_OK);
    Settle();
    CHECK(Req[4].Done == 1 && Req[4].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    CHECK(Fk.Commands == cmds + 1);
    /* Whatever the unit's hold. */
    CHECK(HoldLun(0, 1) == RDCUCL_OK);
    AtaInit(5, 0, 0x85);
    CHECK(Submit(5) == RDCUCL_OK);
    Settle();
    CHECK(LocalAnswer(5, 0x24));
    CHECK(HoldLun(0, 0) == RDCUCL_OK);
    /* And while a Suspend's seal stands. */
    CHECK(Suspend() == QK);
    AtaInit(6, 1, 0x85);
    CHECK(Submit(6) == RDCUCL_OK);
    Settle();
    CHECK(LocalAnswer(6, 0x24));
    CHECK(Resume(RDCUCL_RESUME_SAME) == RDCUCL_OK);
    cmds = Fk.Commands;

    /* Not yet completed by Work: a flush leaves it; an abort of it fails,
       it being answered; the close of its unit fails it with the close's
       status, once; the detach fails it NO_DEVICE. */
    AtaInit(7, 0, 0x85);
    CHECK(Submit(7) == RDCUCL_OK);
    CHECK(Flush(0) == RDCUCL_OK);
    CHECK(Req[7].Done == 0);
    ReqInit(8, 0, 0x00, 0);
    CHECK(Abort(7, 8) == RDCUCL_OK);
    CHECK(Req[8].Done == 1 && Req[8].R.SrbStatus == RDCUUAS_SRB_ABORT_FAILED);
    CHECK(Req[7].Done == 0);
    AtaInit(9, 1, 0x85);
    CHECK(Submit(9) == RDCUCL_OK);
    CHECK(CloseLun(0, RDCUUAS_SRB_NO_DEVICE) == RDCUCL_OK);
    CHECK(Req[7].Done == 1 && Req[7].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
    CHECK(Req[9].Done == 0);
    Settle();
    CHECK(Req[7].Done == 1);
    CHECK(LocalAnswer(9, 0x24));
    CHECK(OpenLun(0) == RDCUCL_OK);
    AtaInit(10, 0, 0x85);
    CHECK(Submit(10) == RDCUCL_OK);
    CHECK(Fk.Commands == cmds);
    Done(__LINE__);
    CHECK(Req[10].Done == 1 && Req[10].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);

    /* Streamed: the same answer. */
    Start(TRUE);
    ClFhConfigStore(&Host, 0, 1);
    CHECK(Attach(TRUE) == RDCUCL_OK);
    cmds = Fk.Commands;
    AtaInit(0, 1, 0xA1);
    ReqInit(1, 1, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    CHECK(Submit(1) == RDCUCL_OK);
    Settle();
    CHECK(LocalAnswer(0, 0x24));
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    CHECK(Fk.Commands == cmds + 1);
    Done(__LINE__);
}

/* Context: host test. Locks: none held. */
static void TestOpticalBlank(void)
{
    RDCUUAS_STATS s;
    ULONG disabled, cmds;

    for (disabled = 0; disabled != 2; ++disabled) {
        Start(FALSE);
        Fk.Pdt[0] = 5;
        ClFhConfigStore(&Host, 0, disabled);
        CHECK(Attach(FALSE) == RDCUCL_OK);
        Fk.Script[0] = FK_ACT_BAD_OPCODE;
        Fk.ScriptLength = 1;
        cmds = Fk.Commands;
        AtaInit(0, 0, 0xA1);
        Req[0].R.Flags = RDCUUAS_RF_NT_OPTICAL;
        CHECK(Submit(0) == RDCUCL_OK);
        Settle();
        CHECK(LocalAnswer(0, 0x20) && Fk.Commands == cmds + 1);
        Stats(&s);
        CHECK(s.AtaRefused == 0);
        AtaInit(1, 0, 0xA1);
        Req[1].R.Flags = RDCUUAS_RF_NT_OPTICAL;
        CHECK(Submit(1) == RDCUCL_OK);
        Settle();
        CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_SUCCESS &&
              Fk.Commands == cmds + 2);
        if (!disabled) {
            Fk.Script[1] = FK_ACT_BAD_OPCODE;
            Fk.ScriptLength = 2;
            AtaInit(2, 0, 0xA1);
            CHECK(Submit(2) == RDCUCL_OK);
            Settle();
            CHECK(LocalAnswer(2, 0x20));
            Stats(&s);
            CHECK(s.AtaRefused == 1);
            AtaInit(3, 0, 0xA1);
            Req[3].R.Flags = RDCUUAS_RF_NT_OPTICAL;
            CHECK(Submit(3) == RDCUCL_OK);
            Settle();
            CHECK(Req[3].Done == 1 && Req[3].R.SrbStatus == RDCUUAS_SRB_SUCCESS &&
                  Fk.Commands == cmds + 4);
        } else {
            AtaInit(2, 1, 0xA1);
            Req[2].R.Flags = RDCUUAS_RF_NT_OPTICAL;
            CHECK(Submit(2) == RDCUCL_OK);
            AtaInit(3, 0, 0xA1);
            CHECK(Submit(3) == RDCUCL_OK);
            Settle();
            CHECK(LocalAnswer(2, 0x24) && LocalAnswer(3, 0x24) && Fk.Commands == cmds + 2);
        }
        Done(__LINE__);
    }
}

static void TestAtaReplay(void)
{
    RDCUUAS_STATS s;
    ULONG cmds;

    /* The drive refuses ATA PASS-THROUGH (16) with INVALID COMMAND
       OPERATION CODE: answered as it came, recorded for its unit, and the
       next (16) on that unit answered the same with no device contact;
       (12) on it, and (16) on the other unit, still go to the drive. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.Script[0] = FK_ACT_BAD_OPCODE;
    Fk.ScriptLength = 1;
    AtaInit(0, 0, 0x85);
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    CHECK(LocalAnswer(0, 0x20) && (Req[0].R.Proof.Flags & RDCUST_ENGINE_LOCAL) == 0);
    Stats(&s);
    CHECK(s.AtaRefused == 0x2UL);
    /* the drive's own refusal noted as event 1 at its end */
    Fails();
    CHECK(Fl.Count == 1 && FailEvents(RDCUUAS_FAIL_E_SENSE) == 1);
    cmds = Fk.Commands;
    AtaInit(1, 0, 0x85);
    CHECK(Submit(1) == RDCUCL_OK);
    CHECK(Req[1].Done == 0);
    Settle();
    CHECK(LocalAnswer(1, 0x20) && LocalProof(1));
    CHECK(Fk.Commands == cmds);
    AtaInit(2, 0, 0xA1);
    CHECK(Submit(2) == RDCUCL_OK);
    Settle();
    CHECK(Req[2].Done == 1 && Req[2].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    AtaInit(3, 1, 0x85);
    CHECK(Submit(3) == RDCUCL_OK);
    Settle();
    CHECK(Req[3].Done == 1 && Req[3].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    CHECK(Fk.Commands == cmds + 2);

    /* Read from the IU, whatever sense the request asked for. */
    Fk.Script[1] = FK_ACT_BAD_OPCODE;
    Fk.ScriptLength = 2;
    AtaInit(4, 1, 0xA1);
    Req[4].R.Flags = RDCUUAS_RF_NO_SENSE;
    CHECK(Submit(4) == RDCUCL_OK);
    Settle();
    CHECK(Req[4].Done == 1 && Req[4].R.SrbStatus == RDCUUAS_SRB_ERROR &&
          Req[4].R.SenseLength == 0);
    Stats(&s);
    CHECK(s.AtaRefused == (0x2UL | (0x1UL << 2)));
    cmds = Fk.Commands;
    AtaInit(5, 1, 0xA1);
    CHECK(Submit(5) == RDCUCL_OK);
    Settle();
    CHECK(LocalAnswer(5, 0x20) && Fk.Commands == cmds);

    /* The same refusal of a command that is not ATA PASS-THROUGH records
       nothing; nor does another refusal of one. */
    Fk.Script[2] = FK_ACT_BAD_OPCODE;
    Fk.Script[3] = FK_ACT_CHECK;
    Fk.ScriptLength = 4;
    ReqInit(6, 0, 0x00, 0);
    CHECK(Submit(6) == RDCUCL_OK);
    Settle();
    CHECK(Req[6].Done == 1 && Req[6].Sense[12] == 0x20);
    AtaInit(7, 0, 0xA1);
    CHECK(Submit(7) == RDCUCL_OK);
    Settle();
    CHECK(Req[7].Done == 1 && Req[7].Sense[12] == 0x24);
    Stats(&s);
    CHECK(s.AtaRefused == (0x2UL | (0x1UL << 2)));

    /* Kept across the close of its unit, forgotten when it is opened
       again: the (16) then goes to the drive. */
    CHECK(CloseLun(0, RDCUUAS_SRB_NO_DEVICE) == RDCUCL_OK);
    Stats(&s);
    CHECK(s.AtaRefused == (0x2UL | (0x1UL << 2)));
    CHECK(OpenLun(0) == RDCUCL_OK);
    Stats(&s);
    CHECK(s.AtaRefused == (0x1UL << 2));
    cmds = Fk.Commands;
    AtaInit(8, 0, 0x85);
    CHECK(Submit(8) == RDCUCL_OK);
    Settle();
    CHECK(Req[8].Done == 1 && Req[8].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    CHECK(Fk.Commands == cmds + 1);
    Done(__LINE__);

    /* A new Attach starts with none recorded. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Stats(&s);
    CHECK(s.AtaRefused == 0);
    Done(__LINE__);
}

static void TestFastReset(void)
{
    RDCUUAS_STATS s;

    /* At the default: a second timeout after an answered ABORT TASK sends
       another ABORT TASK. */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.ResetAttention = 0;
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.Script[1] = FK_ACT_SILENT;
    Fk.ScriptLength = 2;
    ReqInit(0, 0, 0x28, 1);
    Req[0].R.TimeoutS = 1;
    CHECK(Submit(0) == RDCUCL_OK);
    Tick(1);
    CHECK(Fk.AbortTasks == 1 && Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_TIMEOUT);
    Stats(&s);
    CHECK(!s.FastArmed);
    ReqInit(1, 0, 0x28, 1);
    Req[1].R.TimeoutS = 1;
    CHECK(Submit(1) == RDCUCL_OK);
    Tick(1);
    CHECK(Fk.AbortTasks == 2 && Fk.PortResets == 0);
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_TIMEOUT);
    Done(__LINE__);

    /* RdcUsbUasFastReset 1: the answered ABORT TASK arms it; the next
       timeout, no command having ended GOOD, goes straight to the device
       reset, with no ABORT TASK; the reset disarms it, so the timeout after
       that sends ABORT TASK again. */
    Start(FALSE);
    ClFhConfigStore(&Host, 1, 1);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.ResetAttention = 0;
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.Script[1] = FK_ACT_SILENT;
    Fk.Script[2] = FK_ACT_SILENT;
    Fk.ScriptLength = 3;
    Stats(&s);
    CHECK(s.FastReset && !s.NoAtaPassThrough && !s.FastArmed);
    ReqInit(0, 0, 0x28, 1);
    Req[0].R.TimeoutS = 1;
    CHECK(Submit(0) == RDCUCL_OK);
    Tick(1);
    CHECK(Fk.AbortTasks == 1 && Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_TIMEOUT);
    Stats(&s);
    CHECK(s.FastArmed);
    ReqInit(1, 0, 0x28, 1);
    Req[1].R.TimeoutS = 1;
    CHECK(Submit(1) == RDCUCL_OK);
    Tick(1);
    CHECK(Fk.AbortTasks == 1 && Fk.PortResets == 1);
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_BUS_RESET);
    Stats(&s);
    CHECK(!s.FastArmed && !s.Dead && s.Counters[RDCUUAS_CTR_PORT_RESETS] == 1);
    /* the second timeout noted, then the faster reset, then its end */
    Fails();
    CHECK(FailEvents(RDCUUAS_FAIL_E_FAST_RESET) == 1 && FailEvents(RDCUUAS_FAIL_E_TIMEOUT) == 2);
    CHECK(Fl.Count >= 2 && FailAt(Fl.Count - 1) != NULL &&
          FailAt(Fl.Count - 1)->SrbStatus == RDCUUAS_SRB_BUS_RESET &&
          FailAt(Fl.Count - 2) != NULL && FailAt(Fl.Count - 2)->Event == RDCUUAS_FAIL_E_FAST_RESET);
    ReqInit(2, 0, 0x28, 1);
    Req[2].R.TimeoutS = 1;
    CHECK(Submit(2) == RDCUCL_OK);
    Tick(1);
    CHECK(Fk.AbortTasks == 2 && Fk.PortResets == 1);
    CHECK(Req[2].Done == 1 && Req[2].R.SrbStatus == RDCUUAS_SRB_TIMEOUT);
    Done(__LINE__);

    /* A command ended GOOD since the answered abort: progress, so the next
       timeout sends ABORT TASK. */
    Start(FALSE);
    ClFhConfigStore(&Host, 1, 1);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.ResetAttention = 0;
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.Script[1] = FK_ACT_NORMAL;
    Fk.Script[2] = FK_ACT_SILENT;
    Fk.ScriptLength = 3;
    ReqInit(0, 0, 0x28, 1);
    Req[0].R.TimeoutS = 1;
    CHECK(Submit(0) == RDCUCL_OK);
    Tick(1);
    CHECK(Fk.AbortTasks == 1);
    ReqInit(1, 0, 0x28, 1);
    CHECK(Submit(1) == RDCUCL_OK);
    Settle();
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    ReqInit(2, 0, 0x28, 1);
    Req[2].R.TimeoutS = 1;
    CHECK(Submit(2) == RDCUCL_OK);
    Tick(1);
    CHECK(Fk.AbortTasks == 2 && Fk.PortResets == 0);
    CHECK(Req[2].Done == 1 && Req[2].R.SrbStatus == RDCUUAS_SRB_TIMEOUT);
    Stats(&s);
    CHECK(s.FastArmed);
    Done(__LINE__);

    /* Streamed: a command started before the answered abort is that
       abort's own aftermath, and gets its ABORT TASK. */
    Start(TRUE);
    ClFhConfigStore(&Host, 1, 1);
    CHECK(Attach(TRUE) == RDCUCL_OK);
    Fk.ResetAttention = 0;
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.Script[1] = FK_ACT_SILENT;
    Fk.ScriptLength = 2;
    ReqInit(0, 0, 0x28, 1);
    Req[0].R.TimeoutS = 1;
    ReqInit(1, 0, 0x28, 1);
    Req[1].R.TimeoutS = 3;
    CHECK(Submit(0) == RDCUCL_OK);
    CHECK(Submit(1) == RDCUCL_OK);
    Settle();
    Tick(1);
    CHECK(Fk.AbortTasks == 1 && Req[0].Done == 1);
    Stats(&s);
    CHECK(s.FastArmed);
    Tick(2);
    CHECK(Fk.AbortTasks == 2 && Fk.PortResets == 0);
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_TIMEOUT);
    Done(__LINE__);

    /* A peer function's reset of the device ends every task: it disarms. */
    Start(FALSE);
    ClFhConfigStore(&Host, 1, 1);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.ResetAttention = 0;
    Fk.Script[0] = FK_ACT_SILENT;
    Fk.Script[1] = FK_ACT_SILENT;
    Fk.ScriptLength = 2;
    ReqInit(0, 0, 0x28, 1);
    Req[0].R.TimeoutS = 1;
    CHECK(Submit(0) == RDCUCL_OK);
    Tick(1);
    Stats(&s);
    CHECK(Fk.AbortTasks == 1 && s.FastArmed);
    CHECK(PeerDevReset() == RDCUCL_OK);
    Settle();
    Stats(&s);
    CHECK(!s.FastArmed && !s.Dead);
    ReqInit(1, 0, 0x28, 1);
    Req[1].R.TimeoutS = 1;
    CHECK(Submit(1) == RDCUCL_OK);
    Tick(1);
    CHECK(Fk.AbortTasks == 2 && Fk.PortResets == 1);
    Done(__LINE__);
}

/* The failure ring and the telemetry's counts (record 0037, sections 17.3
   and 17.4): GOOD and a short read are not noted, the oldest overwritten
   past eight, the origins, and the counts at each start. */
static void TestFailRing(void)
{
    RDCUUAS_STATS s0;
    RDCUUAS_STATS s;
    int k;

    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fails();
    CHECK(Fl.Count == 0);
    /* Attach's own commands are counted as any (uasTeleCount counts every
       command started): what follows is read against them */
    Stats(&s0);
    CHECK(s0.DataCommands >= 1 && s0.ActiveMax == 1 && s0.DepthHist[0] == s0.Counters[RDCUUAS_CTR_COMMANDS]);
    /* GOOD reads of one and of four blocks: counted, not noted */
    ReqInit(0, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    ReqInit(1, 0, 0x28, 4);
    CHECK(Submit(1) == RDCUCL_OK);
    Settle();
    ReqInit(2, 0, 0x00, 0);
    CHECK(Submit(2) == RDCUCL_OK);
    Settle();
    CHECK(Req[0].Done == 1 && Req[1].Done == 1 && Req[2].Done == 1);
    Fails();
    CHECK(Fl.Count == 0);
    Stats(&s);
    CHECK(s.DataCommands == s0.DataCommands + 2 && s.DataLo == s0.DataLo + 512 + 2048 && s.DataHi == 0);
    CHECK(s.LengthMax == 2048 && s.Hist[0] == s0.Hist[0] + 2 && s.Hist[1] == 0);
    CHECK(s.ActiveMax == 1 && s.DepthHist[0] == s0.DepthHist[0] + 3 && s.DepthHist[1] == 0);
    CHECK(s.Active == 0 && s.CommandBytes != 0 && s.QueueDepth >= 1 && !s.Streamed);
    /* ten CHECK CONDITIONs, the first two a program's: the ring holds the
       last eight, the count ten */
    for (k = 0; k < 10; k++) {
        Fk.Script[k] = FK_ACT_CHECK;
    }
    Fk.ScriptLength = 10;
    for (k = 0; k < 10; k++) {
        ReqInit(3 + k, 0, 0x00, 0);
        Req[3 + k].R.TimeoutS = (ULONG)(20 + k);
        if (k < 2)
            Req[3 + k].R.Flags = RDCUUAS_RF_PROGRAM;
        CHECK(Submit(3 + k) == RDCUCL_OK);
        Settle();
        CHECK(Req[3 + k].Done == 1);
    }
    Fails();
    CHECK(Fl.Count == 10);
    CHECK(FailAt(0) == NULL && FailAt(1) == NULL);
    CHECK(FailAt(2) != NULL && FailAt(2)->TimeoutS == 22 && FailAt(2)->Origin == RDCUUAS_FAIL_O_CLASS);
    CHECK(FailAt(9) != NULL && FailAt(9)->TimeoutS == 29 && FailAt(9)->Event == RDCUUAS_FAIL_E_SENSE);
    CHECK(&Fl.Entry[1] == FailAt(9));
    Done(__LINE__);

    /* the origins: REPORT LUNS refused once inside Attach, the engine's
       own command; then a program's request */
    Start(FALSE);
    Fk.ReportFails = 1;
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fails();
    CHECK(Fl.Count == 1 && FailAt(0) != NULL && FailAt(0)->Origin == RDCUUAS_FAIL_O_INTERNAL &&
          FailAt(0)->Opcode == 0xA0 && FailAt(0)->Event == RDCUUAS_FAIL_E_SENSE);
    Fk.Script[0] = FK_ACT_CHECK;
    Fk.ScriptLength = 1;
    ReqInit(0, 0, 0x00, 0);
    Req[0].R.Flags = RDCUUAS_RF_PROGRAM;
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    Fails();
    CHECK(Fl.Count == 2 && FailAt(1) != NULL && FailAt(1)->Origin == RDCUUAS_FAIL_O_PROGRAM);
    Done(__LINE__);

    /* a new Attach starts the ring and the counts again */
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fails();
    Stats(&s);
    CHECK(Fl.Count == 0 && s.DataCommands == s0.DataCommands && s.DepthHist[0] == s0.DepthHist[0]);
    Done(__LINE__);
}

static void TestFastCancel(void)
{
    RDCUUAS_STATS s;
    int fast;

    /* A command whose final IU is in and whose data transfer's cancel the
       layer below never ends: with RdcUsbUasFastReset, at 5 s of waiting the
       device reset, no ABORT TASK and no timeout counted; at the default,
       nothing until its own timeout. */
    for (fast = 0; fast <= 1; fast++) {
        Start(FALSE);
        if (fast)
            ClFhConfigStore(&Host, 1, 1);
        CHECK(Attach(FALSE) == RDCUCL_OK);
        Fk.ResetAttention = 0;
        Fk.Script[0] = FK_ACT_CHECK_READY;
        Fk.ScriptLength = 1;
        Fk.NoCancelWork = TRUE;
        ReqInit(0, 0, 0x28, 1);
        CHECK(Submit(0) == RDCUCL_OK);
        Settle();
        CHECK(Req[0].Done == 0 && FakeLeCancelsPending() == 1);
        Tick(4);
        CHECK(Fk.PortResets == 0 && Req[0].Done == 0);
        Tick(1);
        Stats(&s);
        CHECK(s.Counters[RDCUUAS_CTR_TIMEOUTS] == 0 && Fk.AbortTasks == 0);
        Fails();
        CHECK(FailEvents(RDCUUAS_FAIL_E_FAST_RESET) == (fast ? 1 : 0));
        if (fast)
            CHECK(FailAt(0) != NULL && FailAt(0)->Event == RDCUUAS_FAIL_E_FAST_RESET &&
                  (FailAt(0)->Xfers & (RDCUUAS_FAIL_X_FINAL | RDCUUAS_FAIL_X_CANCELLING)) ==
                      (RDCUUAS_FAIL_X_FINAL | RDCUUAS_FAIL_X_CANCELLING));
        if (fast) {
            CHECK(Fk.PortResets == 1 && !s.Dead);
            CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_BUS_RESET);
        } else {
            CHECK(Fk.PortResets == 0 && Req[0].Done == 0);
        }
        Fk.NoCancelWork = FALSE;
        Settle();
        CHECK(Req[0].Done == 1);
        if (!fast)
            CHECK(Req[0].R.SrbStatus == (RDCUUAS_SRB_ERROR | RDCUUAS_SRB_AUTOSENSE_VALID));
        ReqInit(1, 0, 0x28, 1);
        CHECK(Submit(1) == RDCUCL_OK);
        Settle();
        CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
        Done(__LINE__);
    }

    /* The wait counted by the clock: one run of the tick 5 s late is
       enough. */
    Start(FALSE);
    ClFhConfigStore(&Host, 1, 1);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.ResetAttention = 0;
    Fk.Script[0] = FK_ACT_CHECK_READY;
    Fk.ScriptLength = 1;
    Fk.NoCancelWork = TRUE;
    ReqInit(0, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    CHECK(Req[0].Done == 0 && FakeLeCancelsPending() == 1);
    DeferIn(5000);
    CHECK(Fk.PortResets == 1 && Req[0].Done == 1 &&
          Req[0].R.SrbStatus == RDCUUAS_SRB_BUS_RESET);
    Fk.NoCancelWork = FALSE;
    Settle();
    Done(__LINE__);

    /* Counted from the final IU, not from the command's start: the IU comes
       5 s into the command, just before a late run of the tick, which then
       resets nothing; the device reset 5 s after the IU. */
    Start(FALSE);
    ClFhConfigStore(&Host, 1, 1);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.ResetAttention = 0;
    Fk.Script[0] = FK_ACT_CHECK_READY;
    Fk.ScriptLength = 1;
    Fk.NoCancelWork = TRUE;
    Fk.Off = TRUE;
    ReqInit(0, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    ClFhSetClock(Now() + 4900UL);
    Fk.Off = FALSE;
    Settle();
    CHECK(Req[0].Done == 0 && FakeLeCancelsPending() == 1);
    DeferIn(100);
    CHECK(Fk.PortResets == 0);
    DeferIn(4000);
    CHECK(Fk.PortResets == 0);
    DeferIn(1000);
    CHECK(Fk.PortResets == 1 && Req[0].Done == 1 &&
          Req[0].R.SrbStatus == RDCUUAS_SRB_BUS_RESET);
    Fk.NoCancelWork = FALSE;
    Settle();
    Done(__LINE__);

    /* Its own timeout not aged meanwhile: a 3 s timeout, the cancel
       outstanding, still goes to the faster reset at 5 s and not to the
       final timeout's reset at 3 s. */
    Start(FALSE);
    ClFhConfigStore(&Host, 1, 1);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.ResetAttention = 0;
    Fk.Script[0] = FK_ACT_CHECK_READY;
    Fk.ScriptLength = 1;
    Fk.NoCancelWork = TRUE;
    ReqInit(0, 0, 0x28, 1);
    Req[0].R.TimeoutS = 3;
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    Tick(4);
    Stats(&s);
    CHECK(Fk.PortResets == 0 && s.Counters[RDCUUAS_CTR_TIMEOUTS] == 0);
    Tick(1);
    CHECK(Fk.PortResets == 1);
    Fk.NoCancelWork = FALSE;
    Settle();
    Done(__LINE__);

    /* Each command counts its own wait: one whose cancel came back after
       3 s leaves nothing to the next on the same tag (streamless, the two
       tags are taken in turn, so the third command has the first's). */
    Start(FALSE);
    ClFhConfigStore(&Host, 1, 1);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.ResetAttention = 0;
    Fk.Script[0] = FK_ACT_CHECK_READY;
    Fk.Script[1] = FK_ACT_NORMAL;
    Fk.Script[2] = FK_ACT_CHECK_READY;
    Fk.ScriptLength = 3;
    Fk.NoCancelWork = TRUE;
    ReqInit(0, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    Tick(3);
    Fk.NoCancelWork = FALSE;
    Settle();
    CHECK(Req[0].Done == 1 && Fk.PortResets == 0);
    ReqInit(2, 0, 0x28, 1);
    CHECK(Submit(2) == RDCUCL_OK);
    Settle();
    CHECK(Req[2].Done == 1 && Req[2].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    Fk.NoCancelWork = TRUE;
    ReqInit(1, 0, 0x28, 1);
    CHECK(Submit(1) == RDCUCL_OK);
    Settle();
    CHECK(Req[1].Done == 0 && FakeLeCancelsPending() == 1);
    Tick(4);
    CHECK(Fk.PortResets == 0);
    Tick(1);
    CHECK(Fk.PortResets == 1 && Req[1].Done == 1);
    Fk.NoCancelWork = FALSE;
    Settle();
    Done(__LINE__);
}

/* Section 7 separates transport time from the PDO's budget selection. */
static void TestOpticalClock(void)
{
    static const UCHAR op[] = { 0x5B, 0x35, 0x43 };
    static const ULONG seconds[] = { 480, 260, 361 };
    static const ULONG effective[] = { 480, 260, 360 };
    static const ULONG delay[] = { 300, 200, 361 };
    RDCU_OM_POLICY policy;
    ULONG i, fast, tmfs;
    UCHAR progress;

    for (fast = 0; fast != 2; ++fast) {
        Start((BOOLEAN)fast);
        ClFhConfigStore(&Host, 1, fast);
        CHECK(Attach((BOOLEAN)fast) == RDCUCL_OK);
        for (i = 0; i < sizeof(op); ++i) {
            ReqInit(0, 0, op[i], 0);
            if (i == 0)
                Req[0].R.Cdb[2] = 2;
            RdcuOmClassify(5, Req[0].R.Cdb, Req[0].R.CdbLength, 0, seconds[i], NULL, 0, &policy);
            Req[0].R.TimeoutS = policy.Seconds;
            CHECK(Req[0].R.TimeoutS == effective[i]);
            Fk.DelayOpcode = op[i];
            Fk.DelayMs = delay[i] * 1000UL;
            tmfs = Fk.Tmfs;
            CHECK(Submit(0) == RDCUCL_OK);
            Settle();
            CHECK(memcmp(Fk.LastCdb, Req[0].R.Cdb, 16) == 0);
            Tick(120);
            CHECK(Req[0].Done == 0 && Fk.Tmfs == tmfs);
            if (i != 2) {
                Tick((int)(delay[i] - 120));
                CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
                CHECK(Fk.Tmfs == tmfs && Fk.PortResets == 0);
            } else {
                Tick(239);
                CHECK(Req[0].Done == 0 && Fk.Tmfs == tmfs);
                Tick(1);
                CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_TIMEOUT);
            }
            Fk.DelayMs = 0;
        }

        ReqInit(0, 0, 0x5B, 0);
        Req[0].R.Cdb[1] = 1;
        CHECK(Submit(0) == RDCUCL_OK);
        Settle();
        CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_SUCCESS && Fk.LastCdb[1] == 1);
        tmfs = Fk.Tmfs;
        for (progress = 7; progress <= 8; ++progress) {
            Fk.ProgressAscq = progress;
            ReqInit(0, 0, 0, 0);
            CHECK(Submit(0) == RDCUCL_OK);
            Settle();
            CHECK(Req[0].Done == 1 && Req[0].R.ScsiStatus == UAS_SCSI_CHECK_CONDITION);
            CHECK(Req[0].R.SenseLength == 18 && Req[0].Sense[0] == 0x70 &&
                  Req[0].Sense[2] == 2 && Req[0].Sense[12] == 4 && Req[0].Sense[13] == progress);
            CHECK(Fk.Tmfs == tmfs && Fk.PortResets == 0);
        }
        Fk.ProgressAscq = 0;
        ReqInit(0, 0, 0, 0);
        CHECK(Submit(0) == RDCUCL_OK);
        Settle();
        CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
        Done(__LINE__);
    }
}

/* Context: host test. Locks: none held. */
static void TestProtectedRecovery(void)
{
    ULONG fast;

    for (fast = 0; fast != 2; ++fast) {
        Start(TRUE);
        Fk.Pdt[0] = 5;
        ClFhConfigStore(&Host, 1, fast);
        CHECK(Attach(TRUE) == RDCUCL_OK);
        Fk.DelayOpcode = 0x5B;
        Fk.DelayMs = 6000;
        Fk.Script[0] = FK_ACT_NORMAL;
        Fk.Script[1] = FK_ACT_SILENT;
        Fk.ScriptLength = 2;
        Fk.TmfAbort = FK_TMF_FAIL;
        ReqInit(0, 0, 0x5B, 0);
        Req[0].R.Flags = RDCUUAS_RF_NT_OPTICAL;
        Req[0].R.TimeoutS = 60;
        ReqInit(1, 1, 0, 0);
        Req[1].R.TimeoutS = 1;
        CHECK(Submit(0) == RDCUCL_OK);
        CHECK(Submit(1) == RDCUCL_OK);
        Settle();
        Tick(1);
        CHECK(Fk.AbortTasks == 1 && Fk.LunResets == 0 && Fk.PortResets == 0);
        CHECK(Req[0].Done == 0);
        Tick(5);
        CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
        CHECK(Fk.AbortTasks == 1 && Fk.LunResets == 0 && Fk.PortResets == 1);
        CHECK(Req[1].Done == 1);
        Done(__LINE__);
    }
}

/* Context: host test. Locks: none held. */
static void TestProtectedRecoveryEvents(void)
{
    ULONG leg;

    for (leg = 0; leg != 4; ++leg) {
        Start(TRUE);
        Fk.Pdt[0] = 5;
        CHECK(Attach(TRUE) == RDCUCL_OK);
        Fk.Script[0] = FK_ACT_SILENT;
        Fk.Script[1] = FK_ACT_SILENT;
        Fk.ScriptLength = 2;
        Fk.TmfAbort = leg == 1 ? FK_TMF_SILENT : FK_TMF_FAIL;
        ReqInit(0, 0, 0x5B, 0);
        Req[0].R.Flags = RDCUUAS_RF_NT_OPTICAL;
        ReqInit(1, 1, 0, 0);
        Req[1].R.TimeoutS = 1;
        CHECK(Submit(0) == RDCUCL_OK && Submit(1) == RDCUCL_OK);
        Settle();
        Tick(1);
        CHECK(Fk.AbortTasks == 1 && Fk.LunResets == 0);
        if (leg == 0) {
            CHECK(Fk.PortResets == 0 && Req[0].Done == 0);
            Fk.TmfAbort = FK_TMF_ANSWER;
            ReqInit(2, 0, 0, 0);
            CHECK(Abort(0, 2) == RDCUCL_OK);
            Settle();
            CHECK(Fk.AbortTasks == 2 && Req[0].Done == 1 &&
                  Req[0].R.SrbStatus == RDCUUAS_SRB_ABORTED);
        } else if (leg == 1) {
            CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_BUS_RESET);
        } else if (leg == 2) {
            RDCUCL_STATUS status;

            CHECK(Fk.PortResets == 0 && Req[0].Done == 0);
            ReqInit(2, 0, 0, 0);
            Fk.ResetAttention = 0;
            ClFhEnter(&Host, CLFH_ENT_WORK);
            status = RdcuUasResetDevice(Inst, &Req[2].R);
            ClFhLeave(&Host, CLFH_ENT_WORK);
            CHECK(status == RDCUCL_OK);
            Settle();
            CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_BUS_RESET);
            CHECK(Req[2].Done == 1 && Req[2].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
            CHECK(Fk.PortResets == 1 && Req[1].Done == 1);
            Fk.ReadAct = FK_ACT_STALL;
            ReqInit(3, 1, 0x28, 1);
            CHECK(Submit(3) == RDCUCL_OK);
            Settle();
            CHECK(Fk.PortResets == 2 && Req[3].Done == 1);
        } else {
            CHECK(Fk.PortResets == 0 && Req[0].Done == 0);
            Fk.TmfAbort = FK_TMF_ANSWER;
            CHECK(CloseLun(0, RDCUUAS_SRB_NO_DEVICE) == RDCUCL_OK);
            Settle();
            CHECK(Fk.AbortTasks == 2 && Req[0].Done == 1 &&
                  Req[0].R.SrbStatus == RDCUUAS_SRB_NO_DEVICE);
        }
        CHECK(Fk.PortResets == (leg == 2 ? 2UL : 1UL) && Req[1].Done == 1);
        Done(__LINE__);
    }
}

/* Context: host test. Locks: none held. */
static void TestOpticalReserve(void)
{
    RDCUUAS_STATS stats;
    ULONG leg;
    ULONG sent;
    ULONG writerTag;
    ULONG firstDelay;
    BOOLEAN closeFirst;
    BOOLEAN streamed;

    for (leg = 0; leg != 4; ++leg) {
        streamed = (BOOLEAN)((leg & 1) != 0);
        closeFirst = (BOOLEAN)((leg & 2) != 0);
        Start(streamed);
        Fk.Pdt[0] = 5;
        Fk.Pdt[1] = 5;
        Fk.LunCount = 3;
        Fk.LunList[2] = 2;
        CHECK(Attach(streamed) == RDCUCL_OK);
        firstDelay = closeFirst ? 599500UL : 10799500UL;
        Fk.DelayOpcode = closeFirst ? 0x5B : 0xA1;
        Fk.DelayMs = firstDelay;
        if (closeFirst) {
            ReqInit(0, 0, 0x5B, 0);
        } else {
            AtaInit(0, 0, 0xA1);
        }
        Req[0].R.Flags = RDCUUAS_RF_NT_OPTICAL;
        Req[0].R.TimeoutS = closeFirst ? 600 : 10800;
        AtaInit(1, 1, 0xA1);
        Req[1].R.Flags = RDCUUAS_RF_NT_OPTICAL;
        Req[1].R.TimeoutS = 10800;
        ReqInit(2, 1, 0, 0);
        Req[2].R.Flags = RDCUUAS_RF_NT_OPTICAL;
        ReqInit(3, 2, 0x28, 1);
        sent = Fk.Commands;
        CHECK(Submit(0) == RDCUCL_OK);
        Settle();
        CHECK(Fk.Commands == sent + 1 && Fk.LastCdb0 == Fk.DelayOpcode);
        writerTag = Fk.LastTag;
        CHECK(Submit(1) == RDCUCL_OK);
        CHECK(Submit(2) == RDCUCL_OK);
        CHECK(Submit(3) == RDCUCL_OK);
        Settle();
        CHECK(Req[0].Done == 0 && Req[1].Done == 0 && Req[2].Done == 0);
        CHECK(Fk.Commands == sent + 2 && Fk.LastCdb0 == 0x28 && Fk.LastTag != writerTag);
        CHECK(Req[3].Done == 1 && Req[3].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
        Tick(11);
        CHECK(Req[1].Done == 0 && Req[2].Done == 0 && Fk.PortResets == 0);
        ReqInit(4, 2, 0x35, 0);
        CHECK(Submit(4) == RDCUCL_OK);
        Settle();
        CHECK(Fk.Commands == sent + 3 && Fk.LastCdb0 == 0x35 && Fk.LastTag != writerTag);
        CHECK(Req[4].Done == 1 && Req[4].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
        Stats(&stats);
        if (!streamed) {
            CHECK(stats.QueueDepth == 1 && Fk.LiveMax == 2);
        }
        /* At the first writer's handback, hold the next writer so a
           disk command can exercise its reserve too. */
        Fk.DelayOpcode = 0xA1;
        Fk.DelayMs = 10799500UL;
        DeferIn(firstDelay - 11000UL);
        CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
        CHECK(Req[1].Done == 0 && Req[2].Done == 0);
        CHECK(Fk.Commands == sent + 4 && Fk.LastCdb0 == 0xA1);
        writerTag = Fk.LastTag;
        ReqInit(5, 2, 0x28, 1);
        CHECK(Submit(5) == RDCUCL_OK);
        Settle();
        CHECK(Fk.Commands == sent + 5 && Fk.LastCdb0 == 0x28 && Fk.LastTag != writerTag);
        CHECK(Req[5].Done == 1 && Req[5].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
        CHECK(Req[1].Done == 0 && Req[2].Done == 0);
        DeferIn(Fk.DelayMs);
        CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
        CHECK(Req[2].Done == 1 && Req[2].R.SrbStatus == RDCUUAS_SRB_SUCCESS &&
              Req[2].Order > Req[1].Order && Fk.Commands == sent + 6);
        CHECK(Fk.Tmfs == 0 && Fk.PortResets == 0);
        Done(__LINE__);
    }
}

/* Context: host test. Locks: none held. */
static void TestFieldDepthReserve(void)
{
    static const ULONG caps[] = { 0, 2, 0xFFFFFFFFUL, 0, 4, 1 };
    RDCUUAS_STATS stats;
    ULONG leg, sent, task, writerTag, managementTag, reserveTag;
    BOOLEAN streamed, capped;

    for (leg = 0; leg < sizeof(caps) / sizeof(caps[0]); ++leg) {
        streamed = (BOOLEAN)(leg >= 3);
        capped = (BOOLEAN)(caps[leg] == 1);
        Start(streamed);
        if (streamed)
            FakeLe.StreamsLimit = 4;
        if (caps[leg] != 0)
            ClFhConfigStore(&Host, RDCUUAS_SET_MAX_COMMANDS, caps[leg]);
        Fk.Pdt[0] = 5;
        CHECK(Attach(streamed) == RDCUCL_OK);
        Stats(&stats);
        CHECK(stats.QueueDepth == (streamed && !capped ? 3UL : 1UL));
        CHECK(StreamsOf(0x82) == (streamed ? 4UL : 0UL));

        Fk.DelayOpcode = 0x5B;
        Fk.DelayMs = 12000;
        ReqInit(0, 0, 0x5B, 0);
        Req[0].R.Flags = RDCUUAS_RF_NT_OPTICAL;
        ReqInit(1, 1, 0x28, 1);
        sent = Fk.Commands;
        CHECK(Submit(0) == RDCUCL_OK);
        CHECK(QueuedOn(0x01) == 1);
        CHECK(Submit(1) == RDCUCL_OK);
        /* Streamless lends the reserve only after the command transfer
           returns. The streamed reserve can go out immediately. */
        CHECK(QueuedOn(0x01) == (streamed && !capped ? 2UL : 1UL));
        Settle();
        CHECK(QueuedOn(0x01) == 0 && Req[0].Done == 0 && FkLive() == 1);

        if (capped) {
            CHECK(Fk.Commands == sent + 1 && Req[1].Done == 0);
            DeferIn(Fk.DelayMs);
            CHECK(Req[0].Done == 1 && Req[1].Done == 1 &&
                  Req[0].Order < Req[1].Order && Fk.LiveMax == 1);
        } else {
            /* The first command is still live. The loan uses the sibling
               tag, and an abort of the writer uses the pinned TMF tag. */
            CHECK(Fk.Commands == sent + 2 && Fk.LastCdb0 == 0x28);
            CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
            writerTag = 0;
            for (task = 0; task < FK_TASKS; ++task) {
                if (Fk.Task[task].Live)
                    writerTag = Fk.Task[task].Tag;
            }
            CHECK(writerTag != 0 && writerTag <= (streamed ? 4UL : 2UL));
            managementTag = writerTag == 1 ? 2 : 1;
            reserveTag = streamed && writerTag >= 3 ? 2 : 3;
            CHECK(Fk.LastTag == reserveTag);
            Fk.TmfAbort = FK_TMF_ANSWER;
            ReqInit(2, 0, 0, 0);
            CHECK(Abort(0, 2) == RDCUCL_OK);
            Settle();
            CHECK(Fk.AbortTasks == 1 && Fk.LastTag == managementTag);
            CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_ABORTED);
            CHECK(Req[2].Done == 1 && Req[2].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
        }
        CHECK(Fk.Commands == sent + 2 && Fk.PortResets == 0);
        Done(__LINE__);
    }
}

/* Context: host test. Locks: none held. */
static void TestSharedLimitTag(void)
{
    Start(FALSE);
    Fk.Pdt[0] = 5;
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.VerifySharedLimit = TRUE;
    ClFhEnter(&Host, CLFH_ENT_WORK);
    CHECK(UasTestSharedLimitTag(Inst, 1, 0));
    CHECK(!UasTestSharedLimitTag(Inst, 1, 8));
    CHECK(!UasTestSharedLimitTag(Inst, 0, 0));
    CHECK(!UasTestSharedLimitTag(Inst, 3, 0));
    ClFhLeave(&Host, CLFH_ENT_WORK);
    Done(__LINE__);
}

/* Context: host test. Locks: none held. */
static void TestAbortTagRange(void)
{
    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.TmfAbort = FK_TMF_ANSWER;
    ClFhEnter(&Host, CLFH_ENT_WORK);
    CHECK(UasTestSkipAbortTag(Inst, 0));
    CHECK(UasTestSkipAbortTag(Inst, 3));
    ClFhLeave(&Host, CLFH_ENT_WORK);
    CHECK(Fk.Tmfs == 0);
    Done(__LINE__);
}

/* Context: host test. Locks: none held. */
static void TestOpticalRundownQueue(void)
{
    RDCUUAS_STATS stats;
    ULONG sent;

    Start(FALSE);
    Fk.Pdt[0] = 5;
    Fk.Pdt[1] = 5;
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.DelayOpcode = 0xA1;
    Fk.DelayMs = 12000;
    AtaInit(0, 0, 0xA1);
    AtaInit(1, 1, 0xA1);
    Req[0].R.Flags = RDCUUAS_RF_NT_OPTICAL;
    Req[1].R.Flags = RDCUUAS_RF_NT_OPTICAL;
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    sent = Fk.Commands;
    CHECK(Submit(1) == RDCUCL_OK);
    Settle();
    CHECK(Req[0].Done == 0 && Req[1].Done == 0 && Fk.Commands == sent);

    ClFhEnter(&Host, CLFH_ENT_WORK);
    RdcuUasHoldDispatch(Inst);
    RdcuUasSealDispatch(Inst);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    Stats(&stats);
    CHECK(stats.Holding && !stats.Sealed);
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_ABORTED);
    CHECK(Req[0].Done == 0 && Fk.Commands == sent && Fk.Tmfs == 0);

    AtaInit(2, 1, 0xA1);
    Req[2].R.Flags = RDCUUAS_RF_NT_OPTICAL;
    CHECK(Submit(2) == RDCUCL_E_CANCELLED && Req[2].Done == 0);

    Fk.TmfAbort = FK_TMF_ANSWER;
    ReqInit(3, 0, 0, 0);
    CHECK(Abort(0, 3) == RDCUCL_OK);
    Settle();
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_ABORTED);
    CHECK(Fk.AbortTasks == 1 && Fk.PortResets == 0);
    ClFhEnter(&Host, CLFH_ENT_WORK);
    RdcuUasSealDispatch(Inst);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    Stats(&stats);
    CHECK(stats.Holding && stats.Sealed && Fk.Commands == sent);
    Done(__LINE__);
}

/* Context: host test. Locks: none held. */
static RDCUCL_INST *TestMuEnter(PVOID context)
{
    return (RDCUCL_INST *)context;
}

static void TestMuLeave(PVOID context)
{
    (void)context;
}

static void TestMuUnexpectedHandback(PVOID context, ULONG flags)
{
    (void)context;
    (void)flags;
    CHECK(FALSE);
}

/* Context: host test. Locks: none held. */
static void TestBusyWriteBridge(BOOLEAN streamed)
{
    static const UCHAR statuses[] = { UAS_SCSI_BUSY, UAS_SCSI_TASK_SET_FULL };
    RDCUUAS_LUN_INFO info;
    RDCUUAS_MU mu;
    RDCUMS_XPORT xport;
    RDCUMS_XCMD cmd;
    UCHAR data[512];
    ULONG before, proof;
    UCHAR status;
    unsigned int i;

    Start(streamed);
    CHECK(Attach(streamed) == RDCUCL_OK);
    LunInfo(&info);
    CHECK(info.Streamed == streamed);
    RdcuUasMuInit(&mu, &Host, TestMuEnter, TestMuLeave, Inst, &info, &xport);
    memset(data, 0, sizeof(data));
    for (i = 0; i < sizeof(statuses); i++) {
        Fk.Script[i] = FK_ACT_CLEAN_REFUSAL;
        Fk.ScriptLength = i + 1;
        status = streamed ? UAS_SCSI_BUSY : statuses[i];
        Fk.RefuseStatus = status;
        before = Fk.Commands;
        proof = RDCUST_NEVER_STARTED;
        memset(&cmd, 0, sizeof(cmd));
        if (!streamed || i == 0) {
            cmd.Cdb[0] = 0x2A;
            cmd.Cdb[8] = 1;
            cmd.CdbLength = 10;
            cmd.Direction = RDCUMS_DIR_OUT;
            cmd.Data = data;
            cmd.DataLength = sizeof(data);
            /* Streams post the data transfer before any READY IU. */
            if (streamed) {
                proof = RDCUST_UNCERTAIN;
            }
        } else {
            cmd.CdbLength = 6;    /* TEST UNIT READY */
        }
        cmd.Timed = TRUE;
        cmd.Timing.AcceptedMs = Now();
        cmd.Timing.DeadlineMs = Now() + 40000UL;
        cmd.Timing.ActiveMs = 20000UL;
        cmd.Timing.Hold = TestMuLeave;
        cmd.Timing.Drop = TestMuLeave;
        cmd.Timing.Handback = TestMuUnexpectedHandback;
        ClFhEnter(&Host, CLFH_ENT_WORK);
        xport.Command(xport.Context, &cmd);
        ClFhLeave(&Host, CLFH_ENT_WORK);
        CHECK(Fk.Commands == before + 1 && Fk.ScriptAt == i + 1 && Fk.WriteLength == 0);
        CHECK(cmd.Status == RDCUMS_S_BUSY && cmd.ScsiStatus == status &&
              cmd.Transferred == 0 && cmd.SenseLength == 0);
        CHECK(cmd.Proof.Flags == (RDCUST_DISPATCHED | RDCUST_TASK_ENDED | proof | RDCUST_HANDBACK));
    }
    Done(__LINE__);
}

/* Context: host test. Locks: none held. */
static void TestReserveRefusal(void)
{
    ULONG test, cmds;

    for (test = 0; test != 3; ++test) {
        Start(FALSE);
        Fk.Pdt[0] = 5;
        CHECK(Attach(FALSE) == RDCUCL_OK);
        Fk.DelayOpcode = 0x5B;
        Fk.DelayMs = 20000;
        Fk.RefuseUntil = Now() + (test == 0 ? 2000UL : 11000UL);
        Fk.RefuseStatus = test == 0 ? UAS_SCSI_BUSY : UAS_SCSI_TASK_SET_FULL;
        ReqInit(0, 0, 0x5B, 0);
        Req[0].R.Flags = RDCUUAS_RF_NT_OPTICAL;
        Req[0].R.TimeoutS = 30;
        ReqInit(1, 1, 0, 0);
        if (test == 2) {
            Req[1].R.Flags = RDCUUAS_RF_PAGING;
        }
        CHECK(Submit(0) == RDCUCL_OK);
        CHECK(Submit(1) == RDCUCL_OK);
        Settle();
        CHECK(Req[1].Done == 0);
        cmds = Fk.Commands;
        Tick(1);
        CHECK(Req[1].Done == 0 && Fk.Commands > cmds);
        if (test == 0) {
            Tick(2);
            CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
        } else {
            Tick(9);
            if (test == 1) {
                CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_TIMEOUT);
            } else {
                CHECK(Req[1].Done == 0);
                Tick(2);
                CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
            }
        }
        CHECK(Req[0].Done == 0 && Fk.Tmfs == 0 && Fk.PortResets == 0);
        Done(__LINE__);
    }
}

/* Context: host test. Locks: none held. */
static void TestBackgroundProtection(void)
{
    Start(TRUE);
    Fk.Pdt[0] = 5;
    CHECK(Attach(TRUE) == RDCUCL_OK);
    ReqInit(0, 0, 0x5B, 0);
    Req[0].R.Cdb[1] = 1;
    Req[0].R.Flags = RDCUUAS_RF_NT_OPTICAL;
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    Fk.ReadAct = FK_ACT_SILENT;
    Fk.TmfAbort = FK_TMF_FAIL;
    ReqInit(1, 1, 0x28, 1);
    Req[1].R.TimeoutS = 1;
    CHECK(Submit(1) == RDCUCL_OK);
    Tick(1);
    CHECK(Fk.AbortTasks == 1 && Fk.LunResets == 0 && Fk.PortResets == 0);
    Fk.ProgressAscq = 8;
    ReqInit(2, 0, 0, 0);
    Req[2].R.Flags = RDCUUAS_RF_NT_OPTICAL;
    CHECK(Submit(2) == RDCUCL_OK);
    Settle();
    CHECK(Req[2].Done == 1 && Req[2].Sense[13] == 8 && Fk.PortResets == 0);
    Fk.ProgressAscq = 0;
    ReqInit(3, 0, 0, 0);
    Req[3].R.Flags = RDCUUAS_RF_NT_OPTICAL;
    CHECK(Submit(3) == RDCUCL_OK);
    Settle();
    CHECK(Req[3].Done == 1 && Req[3].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    CHECK(Req[1].Done == 1 && Fk.PortResets == 1);
    Done(__LINE__);
}

/* Context: host test. Locks: none held. */
static void TestPrivateBlank(void)
{
    ULONG leg;

    ULONG cmds;

    for (leg = 0; leg < 9; ++leg) {
        Start(TRUE);
        Fk.Pdt[0] = 5;
        Fk.CurrentProfile = (leg == 3) ? 0x09 : 0x0A;
        Fk.DiscStatus = 1;
        FakeLe.StreamsLimit = 2;
        CHECK(Attach(TRUE) == RDCUCL_OK);
        ReqInit(0, 0, 0x46, 0);
        Req[0].R.Cdb[8] = 8;
        Req[0].R.Flags = RDCUUAS_RF_NT_OPTICAL;
        Req[0].R.Length = 8;
        Req[0].R.Direction = UAS_DIR_IN;
        Req[0].R.Buffer = Req[0].Buf;
        CHECK(Submit(0) == RDCUCL_OK);
        Settle();
        CHECK(Req[0].Done == 1 && Req[0].Buf[7] == Fk.CurrentProfile);

        Fk.DelayOpcode = 0xA1;
        Fk.DelayMs = 14000;
        AtaInit(1, 0, 0xA1);
        Req[1].R.Flags = RDCUUAS_RF_NT_OPTICAL;
        Req[1].R.TimeoutS = leg == 2 ? 1 : 30;
        Fk.RejectBlankImmed = (BOOLEAN)(leg == 4);
        cmds = Fk.Commands;
        CHECK(Submit(1) == RDCUCL_OK);
        Settle();
        CHECK(Req[1].Done == 0 && Req[1].R.Cdb[1] == 0);
        CHECK(Fk.LastCdb[1] == (leg == 3 || leg == 4 ? 0 : 0x10));
        CHECK(Fk.Commands == cmds + (leg == 4 ? 2 : 1));
        ReqInit(2, 1, 0x28, 1);
        CHECK(Submit(2) == RDCUCL_OK);
        Settle();
        if (leg == 3 || leg == 4) {
            Tick(11);
            CHECK(Req[1].Done == 0 && Req[2].Done == 0);
            Tick(3);
            CHECK(Req[1].Done == 1 && Req[1].Order < Req[2].Order);
        } else {
            CHECK(Req[2].Done == 1 && Req[2].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
            if (leg == 0) {
                Tick(2);
                CHECK(Req[1].Done == 0);
                Fk.DiscStatus = 0;
                Tick(2);
                CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
            } else if (leg == 1) {
                ReqInit(3, 0, 0, 0);
                CHECK(Abort(1, 3) == RDCUCL_OK);
                Settle();
                CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_ABORTED);
            } else if (leg == 2) {
                Tick(1);
                CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_TIMEOUT);
            } else if (leg < 7) {
                Fk.DeferredCode = leg == 5 ? 0x71 : 0x73;
                Tick(1);
                CHECK(Req[1].Done == 1 && Req[1].R.ScsiStatus == UAS_SCSI_CHECK_CONDITION &&
                      Req[1].R.SrbStatus == (RDCUUAS_SRB_ERROR | RDCUUAS_SRB_AUTOSENSE_VALID) &&
                      Req[1].Sense[0] == Fk.DeferredCode);
            } else {
                Fk.ScriptAt = 0;
                Fk.ScriptLength = 1;
                Fk.Script[0] = FK_ACT_SILENT;
                Tick(1);
                CHECK(Req[1].Done == 0 && Fk.Tmfs == 0);
                if (leg == 7) {
                    ReqInit(3, 0, 0, 0);
                    CHECK(Abort(1, 3) == RDCUCL_OK);
                    Settle();
                    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_ABORTED);
                } else {
                    Tick(1);
                    CHECK(Req[1].Done == 0 && Fk.AbortTasks == 1);
                    Fk.DiscStatus = 0;
                    Tick(2);
                    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
                }
            }
        }
        CHECK(Fk.Tmfs == (leg >= 7 ? 1UL : 0UL) && Fk.LunResets == 0 &&
              Fk.PortResets == 0 && Fk.LiveMax == 1);
        Done(__LINE__);
    }
}

/* Context: host test. Locks: none held. */
static void TestOpticalNoManagementTag(void)
{
    ULONG leg;
    RDCUUAS_STATS stats;
    BOOLEAN canReplace;

    for (leg = 0; leg != 4; ++leg) {
        Start((BOOLEAN)(leg >= 2));
        canReplace = (BOOLEAN)(leg == 3);
        if (leg >= 2) {
            FakeLe.StreamsLimit = canReplace ? 4 : 3;
        }
        Fk.Pdt[0] = 5;
        CHECK(Attach((BOOLEAN)(leg >= 2)) == RDCUCL_OK);
        Stats(&stats);
        CHECK(stats.QueueDepth == (leg >= 2 ? FakeLe.StreamsLimit - 1 : 1));
        Fk.Script[0] = FK_ACT_SILENT;
        Fk.ScriptLength = 1;
        Fk.DelayOpcode = 0x28;
        Fk.DelayMs = 2000;
        Fk.TmfAbort = FK_TMF_SILENT;
        ReqInit(0, 0, 0x5B, 0);
        Req[0].R.Flags = RDCUUAS_RF_NT_OPTICAL;
        Req[0].R.TimeoutS = 6;
        ReqInit(1, 1, 0x28, 0);
        Req[1].R.TimeoutS = 1;
        CHECK(Submit(0) == RDCUCL_OK);
        CHECK(Submit(1) == RDCUCL_OK);
        Settle();
        Tick(1);
        CHECK(Req[0].Done == 0 && Req[1].Done == 1);
        CHECK(Fk.AbortTasks == 1 && Fk.LunResets == 0 && Fk.PortResets == 0);
        if (canReplace) {
            Fk.TmfAbort = FK_TMF_ANSWER;
        }
        if ((leg & 1) != 0) {
            ReqInit(2, 0, 0, 0);
            CHECK(Abort(0, 2) == RDCUCL_OK);
            Settle();
        } else {
            Tick(2);
        }
        CHECK(Fk.AbortTasks == (canReplace ? 2UL : 1UL) &&
              Fk.LunResets == 0 && Fk.PortResets == 1);
        CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus ==
              (canReplace ? RDCUUAS_SRB_ABORTED : RDCUUAS_SRB_BUS_RESET));
        Done(__LINE__);
    }
}

/* Context: host test. Locks: none held. */
static void TestSilentReserve(void)
{
    ULONG cmds, i;

    Start(FALSE);
    Fk.Pdt[0] = 5;
    ClFhConfigStore(&Host, 1, 1);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.DelayOpcode = 0x5B;
    Fk.DelayMs = 16000;
    Fk.ReadAct = FK_ACT_SILENT;
    ReqInit(0, 0, 0x5B, 0);
    Req[0].R.Flags = RDCUUAS_RF_NT_OPTICAL;
    CHECK(Submit(0) == RDCUCL_OK);
    for (i = 1; i <= 2; ++i) {
        ReqInit((int)i, 1, 0x28, 1);
        Req[i].R.TimeoutS = 1;
        CHECK(Submit((int)i) == RDCUCL_OK);
        Settle();
        Tick(1);
        CHECK(Req[i].Done == 1 && Req[i].R.SrbStatus == RDCUUAS_SRB_TIMEOUT);
    }
    CHECK(Fk.AbortTasks == 2 && Fk.PortResets == 0);
    Fk.ReadAct = FK_ACT_NORMAL;
    cmds = Fk.Commands;
    ReqInit(3, 1, 0x28, 1);
    CHECK(Submit(3) == RDCUCL_OK);
    Tick(11);
    CHECK(Req[0].Done == 0 && Req[3].Done == 0 && Fk.Commands == cmds);
    Tick(3);
    CHECK(Req[0].Done == 1 && Req[3].Done == 1 && Fk.AbortTasks == 2 && Fk.PortResets == 0);
    ReqInit(4, 0, 0x5B, 0);
    Req[4].R.Flags = RDCUUAS_RF_NT_OPTICAL;
    ReqInit(5, 1, 0x28, 1);
    CHECK(Submit(4) == RDCUCL_OK && Submit(5) == RDCUCL_OK);
    Settle();
    CHECK(Req[4].Done == 0 && Req[5].Done == 1 && Req[5].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    Done(__LINE__);
}

/* Context: host test. Locks: none held. */
static void TestReserveDataDirections(void)
{
    RDCUCL_PIPE *out;

    Start(FALSE);
    Fk.Pdt[0] = 5;
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.HoldDataOut = TRUE;
    Fk.DelayOpcode = 0x04;
    Fk.DelayFinalOnly = TRUE;
    Fk.DelayMs = 14399500UL;
    ReqInit(0, 0, 0x04, 0);
    Req[0].R.CdbLength = 6;
    Req[0].R.Cdb[1] = 0x11;
    Req[0].R.Flags = RDCUUAS_RF_NT_OPTICAL;
    Req[0].R.TimeoutS = 14400;
    Req[0].R.Length = 12;
    Req[0].R.Direction = UAS_DIR_OUT;
    Req[0].R.Buffer = Req[0].Buf;
    Req[0].Buf[3] = 8;
    Req[0].Buf[8] = 0x98;
    ReqInit(1, 1, 0x28, 1);
    ReqInit(2, 1, 0x2A, 1);
    memset(Req[2].Buf, 0xC7, 512);
    CHECK(Submit(0) == RDCUCL_OK);
    CHECK(Submit(1) == RDCUCL_OK);
    Settle();
    CHECK(Req[0].Done == 0 && Req[1].Done == 1 && Req[1].Buf[0] == 0x11);
    CHECK(Submit(2) == RDCUCL_OK);
    Settle();
    out = FkPipe(Fk.EpOut);
    CHECK(Req[2].Done == 0 && out != NULL && out->Queued == 1 &&
          out->Head != NULL && out->Head->Buffer == Req[0].Buf);
    Fk.HoldDataOut = FALSE;
    Settle();
    CHECK(Req[0].Done == 0);
    CHECK(Req[2].Done == 1 && Req[2].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    CHECK(memcmp(Fk.FormatData, Req[0].Buf, 12) == 0 &&
          Fk.WriteLength == 512 && memcmp(Fk.WriteData, Req[2].Buf, 512) == 0);
    DeferIn(Fk.DelayMs);
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
    CHECK(Fk.Tmfs == 0 && Fk.PortResets == 0);
    Done(__LINE__);
}

/* Context: host test. Locks: none held. */
static void TestProtectedKeptDeparture(void)
{
    Start(FALSE);
    Fk.Pdt[0] = 5;
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.HoldDataOut = TRUE;
    ReqInit(0, 0, 0x04, 0);
    Req[0].R.CdbLength = 6;
    Req[0].R.Cdb[1] = 0x11;
    Req[0].R.Flags = RDCUUAS_RF_NT_OPTICAL;
    Req[0].R.Length = 12;
    Req[0].R.Direction = UAS_DIR_OUT;
    Req[0].R.Buffer = Req[0].Buf;
    Req[0].Buf[3] = 8;
    Req[0].Buf[8] = 0x98;
    ReqInit(1, 1, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK && Submit(1) == RDCUCL_OK);
    Settle();
    CHECK(Req[0].Done == 0 && Req[1].Done == 1);
    CHECK(FakeLeKeep(FkPipe(Fk.EpOut)));
    ClFhEnter(&Host, CLFH_ENT_WORK);
    RdcuUasDepart(Inst);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    Settle();
    CHECK(Req[0].Done == 1 && Req[0].R.SrbStatus == RDCUUAS_SRB_KEPT &&
          Req[0].R.Transferred == 0 && Req[0].Buf[8] == 0x98);
    CHECK(Fk.Tmfs == 0 && Fk.PortResets == 0);
    ExpectKept = 1;
    Done(__LINE__);
}

/* Context: host test. Locks: none held. */
static void TestPrivateFormat(void)
{
    Start(TRUE);
    Fk.Pdt[0] = 5;
    Fk.CurrentProfile = 0x0A;
    FakeLe.StreamsLimit = 2;
    CHECK(Attach(TRUE) == RDCUCL_OK);
    ReqInit(0, 0, 0x46, 0);
    Req[0].R.Cdb[8] = 8;
    Req[0].R.Flags = RDCUUAS_RF_NT_OPTICAL;
    Req[0].R.Length = 8;
    Req[0].R.Direction = UAS_DIR_IN;
    Req[0].R.Buffer = Req[0].Buf;
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    ReqInit(1, 0, 0x04, 0);
    Req[1].R.CdbLength = 6;
    Req[1].R.Cdb[1] = 0x11;
    Req[1].R.Flags = RDCUUAS_RF_NT_OPTICAL;
    Req[1].R.Length = 12;
    Req[1].R.Direction = UAS_DIR_OUT;
    Req[1].R.Buffer = Req[1].Buf;
    Req[1].Buf[3] = 8;
    Req[1].Buf[8] = 0x98;
    CHECK(Submit(1) == RDCUCL_OK);
    Settle();
    CHECK(Req[1].Done == 0 && Fk.FormatData[1] == 2 && Req[1].Buf[1] == 0 &&
          memcmp(Fk.FormatData + 2, Req[1].Buf + 2, 10) == 0);
    ReqInit(2, 1, 0x2A, 1);
    CHECK(Submit(2) == RDCUCL_OK);
    Settle();
    CHECK(Req[2].Done == 1 && Req[1].Done == 0);
    Tick(2);
    CHECK(Req[1].Done == 0);
    Fk.DiscStatus = 0x98;
    Tick(2);
    CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_SUCCESS &&
          Req[1].R.Transferred == 12 && Fk.Tmfs == 0 && Fk.PortResets == 0);
    Done(__LINE__);
}

/* Context: host test. Locks: none held. */
static void TestPrivateCloseAndFlush(void)
{
    ULONG leg;

    for (leg = 0; leg != 2; ++leg) {
        Start(TRUE);
        Fk.Pdt[0] = 5;
        Fk.CurrentProfile = 0x0A;
        FakeLe.StreamsLimit = 2;
        CHECK(Attach(TRUE) == RDCUCL_OK);
        ReqInit(0, 0, 0x46, 0);
        Req[0].R.Cdb[8] = 8;
        Req[0].R.Flags = RDCUUAS_RF_NT_OPTICAL;
        Req[0].R.Length = 8;
        Req[0].R.Direction = UAS_DIR_IN;
        Req[0].R.Buffer = Req[0].Buf;
        CHECK(Submit(0) == RDCUCL_OK);
        Settle();

        ReqInit(1, 0, (UCHAR)(leg == 0 ? 0x5B : 0x35), 0);
        if (leg == 0) {
            Req[1].R.Cdb[2] = 2;
        }
        Req[1].R.Flags = RDCUUAS_RF_NT_OPTICAL;
        Fk.DelayOpcode = Req[1].R.Cdb[0];
        Fk.DelayMs = 12000;
        CHECK(Submit(1) == RDCUCL_OK);
        Settle();
        CHECK(Req[1].Done == 0 && Req[1].R.Cdb[1] == 0 &&
              Fk.LastCdb[1] == (leg == 0 ? 1 : 2));
        ReqInit(2, 1, 0x28, 1);
        CHECK(Submit(2) == RDCUCL_OK);
        Settle();
        CHECK(Req[2].Done == 1 && Req[1].Done == 0);
        Tick(2);
        CHECK(Req[1].Done == 0);
        Fk.DiscStatus = 2;
        Fk.PersistenceEvent = 1;
        Tick(2);
        CHECK(Req[1].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
        CHECK(Fk.Tmfs == 0 && Fk.PortResets == 0 && Fk.LiveMax == 1);
        Done(__LINE__);
    }
}

/* Context: host test. Locks: none held. */
static void TestVerifiedReserveLimit(void)
{
    ULONG leg;
    ULONG start;

    for (leg = 0; leg != 2; ++leg) {
        Start(FALSE);
        Fk.Pdt[0] = 5;
        Fk.CurrentProfile = 0x0A;
        Fk.VerifySharedLimit = (BOOLEAN)(leg != 0);
        CHECK(Attach(FALSE) == RDCUCL_OK);
        ReqInit(0, 0, 0x46, 0);
        Req[0].R.Cdb[8] = 8;
        Req[0].R.Flags = RDCUUAS_RF_NT_OPTICAL;
        Req[0].R.Length = 8;
        Req[0].R.Direction = UAS_DIR_IN;
        Req[0].R.Buffer = Req[0].Buf;
        ReqInit(1, 1, 0, 0);
        CHECK(Submit(0) == RDCUCL_OK && Submit(1) == RDCUCL_OK);
        Settle();
        CHECK(Req[0].Done == 1 && Req[1].R.SrbStatus == RDCUUAS_SRB_SUCCESS);

        Fk.DelayOpcode = 0xA1;
        Fk.DelayMs = 14000;
        Fk.RefuseUntil = Now() + 13000;
        Fk.RefuseStatus = UAS_SCSI_TASK_SET_FULL;
        AtaInit(2, 0, 0xA1);
        Req[2].R.Flags = RDCUUAS_RF_NT_OPTICAL;
        ReqInit(3, 1, 0, 0);
        start = Fk.Commands;
        CHECK(Submit(2) == RDCUCL_OK && Submit(3) == RDCUCL_OK);
        Settle();
        Tick(11);
        CHECK(Req[2].Done == 0 && Fk.Tmfs == 0 && Fk.PortResets == 0);
        if (leg != 0) {
            CHECK(Req[3].Done == 0 && Fk.Commands == start + 3);
        } else {
            CHECK(Req[3].Done == 1 && Req[3].R.SrbStatus == RDCUUAS_SRB_TIMEOUT &&
                  Fk.Commands > start + 3);
        }
        Tick(3);
        CHECK(Req[2].Done == 1 && Req[2].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
        if (leg != 0) {
            CHECK(Req[3].Done == 1 && Req[3].R.SrbStatus == RDCUUAS_SRB_SUCCESS);
        }
        AtaInit(4, 0, 0xA1);
        Req[4].R.Flags = RDCUUAS_RF_NT_OPTICAL;
        CHECK(Submit(4) == RDCUCL_OK);
        Settle();
        CHECK(Req[4].Done == 0 && Fk.LastCdb[0] == 0xA1 &&
              Fk.LastCdb[1] == (leg != 0 ? 0x10 : 0));
        Done(__LINE__);
    }
}

/* Context: host test. Locks: none held. */
static void TestInternalOpticalReserve(void)
{
    RDCUCL_STATUS status;
    ULONG cmds;

    Start(FALSE);
    Fk.Pdt[0] = 5;
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.DelayOpcode = 0x5B;
    Fk.DelayMs = 16000;
    ReqInit(0, 0, 0x5B, 0);
    Req[0].R.Flags = RDCUUAS_RF_NT_OPTICAL;
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    CHECK(HoldLun(1, 1) == RDCUCL_OK);
    cmds = Fk.Commands;
    ClFhEnter(&Host, CLFH_ENT_WORK);
    status = UasTestInternalSync(Inst, 1, 500);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    CHECK(status == RDCUCL_E_TIMEOUT && Fk.Commands == cmds);
    CHECK(HoldLun(1, 0) == RDCUCL_OK);
    Settle();
    CHECK(Req[0].Done == 0 && Fk.Commands == cmds);
    ClFhEnter(&Host, CLFH_ENT_WORK);
    status = UasTestInternalSync(Inst, 1, 500);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    CHECK(status == RDCUCL_OK && Fk.Commands == cmds + 1 && Req[0].Done == 0);
    CHECK(Fk.Tmfs == 0 && Fk.PortResets == 0);
    Done(__LINE__);

    Start(FALSE);
    CHECK(Attach(FALSE) == RDCUCL_OK);
    Fk.DelayOpcode = 0x28;
    Fk.DelayMs = 2000;
    ReqInit(0, 0, 0x28, 1);
    CHECK(Submit(0) == RDCUCL_OK);
    Settle();
    cmds = Fk.Commands;
    ClFhEnter(&Host, CLFH_ENT_WORK);
    status = UasTestInternalSync(Inst, 1, 500);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    CHECK(status == RDCUCL_E_TIMEOUT && Fk.Commands == cmds);
    Tick(2);
    CHECK(Req[0].Done == 1 && Fk.Commands == cmds + 1);
    Done(__LINE__);
}

static void TestOpticalRecoveryPolicy(void)
{
    static const RDCUUAS_RP_GENERATION blockers[] = { { 1, 2, 8, FALSE }, { 0, 0, 3, TRUE } };
    RDCUUAS_RP_GENERATION retired;
    RDCUUAS_RP_FACTS f;
    RDCUUAS_RP_DECISION d;

    memset(&f, 0, sizeof(f));
    f.WithinRundown = TRUE;
    f.HasVictim = TRUE;
    f.LiveTask = TRUE;
    f.Trigger = RdcuUasRpExpire;
    f.TmfTag = TRUE;
    f.OtherProtected = TRUE;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpAbort);
    f.Trigger = RdcuUasRpCancel;
    f.Abort = RdcuUasRpPending;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpDrain);
    f.Abort = RdcuUasRpSucceeded;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpDrain);
    f.Abort = RdcuUasRpFailed;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpDefer && !d.Unresponsive);
    f.ProtectedVictim = TRUE;
    f.OtherProtectedOnLun = TRUE;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpDefer);
    f.OtherProtectedOnLun = FALSE;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpDefer);
    f.LunReset = RdcuUasRpFailed;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpDefer);
    f.ResponseExpired = TRUE;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpDefer && !d.Unresponsive);
    f.TmfSendCompleted = TRUE;
    f.NexusProgress = TRUE;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpDefer && !d.Unresponsive);
    f.NexusProgress = FALSE;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpDeviceReset && d.Unresponsive);
    f.TmfSendCompleted = FALSE;
    f.SharedPathFailed = TRUE;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpDeviceReset && d.Unresponsive);

    f.SharedPathFailed = FALSE;
    f.OtherProtected = FALSE;
    f.LunReset = RdcuUasRpUntried;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpLunReset);
    f.LunReset = RdcuUasRpSucceeded;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpDrain);
    f.LunReset = RdcuUasRpFailed;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpDeviceReset);
    f.TmfTag = FALSE;
    f.Abort = RdcuUasRpUntried;
    f.LunReset = RdcuUasRpUntried;
    f.OnlyVictim = TRUE;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpDeviceReset && !d.Unresponsive);
    f.DeviceResetTried = TRUE;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpNone);
    f.DeviceResetTried = FALSE;
    f.OnlyVictim = FALSE;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpDefer);

    f.FinalIu = TRUE;
    f.OnlyVictim = TRUE;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpDefer);
    f.Handback = TRUE;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpRetire);
    f.Handback = FALSE;
    f.DrainOrGrace = TRUE;
    f.TmfTag = TRUE;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpDrain);
    f.DrainOrGrace = FALSE;
    f.OtherProtected = TRUE;
    f.OtherProtectedOnLun = TRUE;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpDefer);
    f.FinalIu = FALSE;
    f.PrivatePoll = TRUE;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpAbort);
    f.Abort = RdcuUasRpFailed;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpRetire);
    f.HasVictim = FALSE;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpRetire);

    memset(&f, 0, sizeof(f));
    f.Trigger = RdcuUasRpFault;
    f.WithinRundown = TRUE;
    f.HasVictim = TRUE;
    f.LiveTask = TRUE;
    f.ProtectedVictim = TRUE;
    f.TmfTag = TRUE;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpAbort);
    f.TmfTag = FALSE;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpDefer);
    f.SharedPathFailed = TRUE;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpDeviceReset && d.Unresponsive);

    memset(&f, 0, sizeof(f));
    f.Trigger = RdcuUasRpReconsider;
    f.WithinRundown = TRUE;
    f.Owed = TRUE;
    f.Deferred = TRUE;
    f.OtherProtected = TRUE;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpNone && !d.Rearm && !d.ClearDeferred);
    f.Blockers = blockers;
    f.BlockerCount = sizeof(blockers) / sizeof(blockers[0]);
    retired = blockers[0];
    f.Retired = &retired;
    retired.Generation--;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpNone && !d.Rearm);
    retired.Generation++;
    retired.Tag++;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpNone && !d.Rearm);
    retired = blockers[0];
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpDefer && d.Rearm);
    retired = blockers[1];
    retired.Marker = FALSE;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpNone && !d.Rearm);
    retired.Marker = TRUE;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpDefer && d.Rearm);
    f.OtherProtected = FALSE;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpDeviceReset && d.Rearm);
    f.Retired = NULL;
    f.NewProtectedFault = TRUE;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Rearm);
    f.NewProtectedFault = FALSE;
    f.SharedPathFailed = TRUE;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Rearm && d.Unresponsive);
    f.ResetOccurred = TRUE;
    RdcuUasRpDecide(&f, &d);
    CHECK(!d.Rearm && d.ClearDeferred);
    f.ResetOccurred = FALSE;
    f.Owed = FALSE;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpNone && d.ClearDeferred);
    f.Owed = TRUE;
    f.Gone = TRUE;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpNone && d.ClearDeferred);
    f.Gone = FALSE;
    f.WithinRundown = FALSE;
    RdcuUasRpDecide(&f, &d);
    CHECK(d.Action == RdcuUasRpNone);
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuastxBody)
{
    /* A broken copy of the engine may loop; the unaltered run calls the
       host's services some 24,000 times, so ten million ends a loop by
       itself (the fake host exits 3), with no kill from outside. */
    ClFhCallLimit = 10000000UL;
    TestProtectedRecovery();
    TestProtectedRecoveryEvents();
    TestOpticalReserve();
    TestFieldDepthReserve();
    TestSharedLimitTag();
    TestAbortTagRange();
    TestOpticalRundownQueue();
    TestReserveRefusal();
    TestBusyWriteBridge(FALSE);
    TestBusyWriteBridge(TRUE);
    TestBackgroundProtection();
    TestPrivateBlank();
    TestOpticalNoManagementTag();
    TestSilentReserve();
    TestReserveDataDirections();
    TestProtectedKeptDeparture();
    TestPrivateFormat();
    TestPrivateCloseAndFlush();
    TestVerifiedReserveLimit();
    TestInternalOpticalReserve();
    TestOpticalRecoveryPolicy();
    TestOpticalClock();
    TestAttach();
    TestAlternateBegin();
    TestAlternateStep();
    TestValidatedAttach();
    TestCommandSize();
    TestStoreJet(TRUE);
    TestStoreJet(FALSE);
    TestHighOver512();
    TestAttachRefused();
    TestCommands();
#ifdef RDCU_IOS_PERF
    TestPerfStatusLink(FALSE);
    TestPerfStatusLink(TRUE);
#endif
    TestQueue();
    TestCheckCondition();
    TestUntimedWriteProof();
    TestResponse();
    TestTimeout();
#if defined(RDCUUAS_RF_TIMED)
    TestScopedExpiry();
    TestPreExecutionSenseProof();
    TestScopedRecovery();
    TestScopedLadder();
    TestScopedStreamCutoff();
    TestScopedProbeGate();
    TestScopedWakeGeneration();
    TestScopedPump();
    TestScopedAbortSkip();
    TestScopedMixedVictims();
#endif
    TestCommandSubmitRefused();
    TestRefused();
    TestGoneDuringCancel();
    TestParams();
    TestAbort();
    TestResetFlush();
    TestDetach();
    TestKept();
    TestLateHandback(FALSE, FALSE, TRUE);
    TestLateHandback(TRUE, FALSE, TRUE);
    TestLateHandback(TRUE, TRUE, TRUE);
    TestLateHandback(FALSE, TRUE, FALSE);
    TestKeptTmf();
    TestTmfRacesProvisionalKeep(FALSE);
    TestTmfRacesProvisionalKeep(TRUE);
    TestSecondInterface();
    TestLateTick();
    TestDetachInAttach();
    TestDetachInRecovery();
    TestStreamedAttach();
    TestStreamedCommands();
    TestFieldDepth();
    TestFieldFixedTag();
    TestStreamedCheck();
    TestStreamContract();
    TestDevReset();
    TestCloseLun();
    TestHold();
    TestSuspend();
    TestSuspendDrain();
    TestAsyncIosSuspend();
    TestSealed();
    TestGoneWhileSealed();
    TestResumeFail();
    TestStrongIdentity();
    TestCloseRace();
    TestSettings();
    TestOpticalBlank();
    TestAtaReplay();
    TestFastReset();
    TestFastCancel();
    TestFailRing();
    printf("rdcuastx: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
