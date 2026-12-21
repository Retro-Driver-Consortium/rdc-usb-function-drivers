/*
 * rdcuautp.c - the host test of the audio core's stream engine
 * (src/class/audio/rdcuaues.c; design record 0043; roadmap task 7.10,
 * step 1) on fake isochronous rows: the fake lower edge
 * (tests/host/rdcuclfl.c, with draft 0.3's frame query and per-packet
 * answers) bound to the fake host (rdcuclfh.c, rdcuclfb.c). A high-speed
 * function of the test's own: interface 1 with an asynchronous OUT data
 * endpoint and its explicit feedback endpoint, interface 2 with an
 * asynchronous IN data endpoint. Each case names the rule it reads.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <string.h>
#include "rdcuclfb.h"
#include "rdcuaues.h"
#include "rdcuauwa.h"

static int Checks;
static int Failures;

static void Check(int ok, const char *what, int line)
{
    Checks++;
    if (!ok) {
        Failures++;
        printf("FAIL line %d: %s\n", line, what);
    }
}

#define CHECK(c, w) Check((c) ? 1 : 0, (w), __LINE__)

/* The function (USB 2.0 9.6.5 and 9.6.6; USB Audio 2.0 4.10.1.1): 48 kHz,
   two channels of 16 bits, four bytes a frame. */
static const UCHAR Config[] = {
    /* 0 */ 9, 2, 75, 0, 3, 1, 0, 0x80, 50,
    /* 9: the control interface */ 9, 4, 0, 0, 0, 1, 1, 0x20, 0,
    /* 18: playback, alternate 0 */ 9, 4, 1, 0, 0, 1, 2, 0x20, 0,
    /* 27: playback, alternate 1 */ 9, 4, 1, 1, 2, 1, 2, 0x20, 0,
    /* 36: isochronous OUT, asynchronous, 200 bytes, every microframe */ 7, 5, 0x01, 0x05, 200, 0, 1,
    /* 43: its explicit feedback, 4 bytes, every 8 microframes */ 7, 5, 0x81, 0x11, 4, 0, 4,
    /* 50: capture, alternate 0 */ 9, 4, 2, 0, 0, 1, 2, 0x20, 0,
    /* 59: capture, alternate 1 */ 9, 4, 2, 1, 1, 1, 2, 0x20, 0,
    /* 68: isochronous IN, asynchronous, 200 bytes */ 7, 5, 0x82, 0x05, 200, 0, 1
};
#define EP_OUT      36
#define EP_FB       43
#define EP_IN       68

static RDCUCL_HOST Host;
static RDCUAU_ES Es;
static UAC_PACE Pace;
static UAC_PACE_ALT Alt[3];
static ULONG Filled, FillCalls, Delivered, DataCalls, OddData, Ends;
static RDCUCL_STATUS EndWhy;
static UCHAR FillByte;
static ULONG Clock;             /* the test's copy of the fake host's clock */

static void Fill(PVOID ctx, UCHAR *bytes, ULONG n)
{
    (void)ctx;
    memset(bytes, ++FillByte, n);
    Filled += n;
    FillCalls++;
}

static void Data(PVOID ctx, const UCHAR *bytes, ULONG n)
{
    (void)ctx;
    (void)bytes;
    Delivered += n;
    DataCalls++;
    if (n % 4 != 0)
        OddData++;
}

static ULONG Progressed, ProgressErrors;

static void Progress(PVOID ctx, ULONG bytes, ULONG errors)
{
    (void)ctx;
    Progressed += bytes;
    ProgressErrors += errors;
}

static void Ended(PVOID ctx, RDCUCL_STATUS why)
{
    (void)ctx;
    Ends++;
    EndWhy = why;
}

static void Setup(void)
{
    ClFhReset();
    ClFhHostInit(&Host, NULL, 0);
    FakeLeReset();
    ClFbBind();
    FakeLe.Config = Config;
    FakeLe.ConfigLength = sizeof(Config);
    FakeLe.Dev.Speed = RDCUCL_SPEED_HIGH;
    FakeLe.IfMask = 7;
    FakeLe.FrameBase = 0x1000;
    Clock = 0xFFFFFF00UL;           /* the clock wraps inside the cases */
    ClFhSetClock(Clock);
    memset(&Es, 0, sizeof(Es));
    RdcuUacPaceInit(&Pace, NULL);
    RdcuUacPaceAltInit(&Alt[1]);
    RdcuUacPaceAltInit(&Alt[2]);
    Filled = FillCalls = Delivered = DataCalls = OddData = Ends = 0;
    Progressed = ProgressErrors = 0;
    EndWhy = RDCUCL_OK;
}

static void Cfg(RDCUAU_ES_CFG *c, int capture)
{
    memset(c, 0, sizeof(*c));
    c->Host = &Host;
    c->Dev = FakeLeDev();
    c->Interface = capture ? 2 : 1;
    c->Alternate = 1;
    c->DataEp = Config + (capture ? EP_IN : EP_OUT);
    c->FbEp = capture ? NULL : Config + EP_FB;
    c->Capture = (ULONG)capture;
    c->HighSpeed = 1;
    c->Rate = 48000;
    c->FrameBytes = 4;
    c->QueueMs = UAC_QUEUE_NONE;
    c->LossPolicy = UAC_LOSS_END;
    c->Fill = Fill;
    c->Data = Data;
    c->Progress = Progress;
    c->Ended = Ended;
}

/* The two clocks together: the host's milliseconds and the bus frame. */
static void Advance(ULONG ms)
{
    Clock += ms;
    ClFhSetClock(Clock);
    FakeLeAdvance(ms);
}

static RDCUCL_STATUS Start(const RDCUAU_ES_CFG *c)
{
    RDCUCL_STATUS st;

    ClFhEnter(&Host, CLFH_ENT_WORK);
    st = RdcuAuEsStart(&Es, c, &Pace, &Alt[c->Interface]);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    return st;
}

/* RdcuAuEsCheck in work context, as the class table calls it. */
static RDCUCL_STATUS Check1047(const RDCUAU_ES_CFG *c)
{
    RDCUCL_STATUS st;

    ClFhEnter(&Host, CLFH_ENT_WORK);
    st = RdcuAuEsCheck(c);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    return st;
}

static ULONG Work(void)
{
    ULONG r;

    ClFhEnter(&Host, CLFH_ENT_WORK);
    r = RdcuAuEsWork(&Es);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    return r;
}

static RDCUCL_STATUS Stop(void)
{
    RDCUCL_STATUS st;

    ClFhEnter(&Host, CLFH_ENT_WORK);
    st = RdcuAuEsStop(&Es);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    return st;
}

static RDCUCL_STATUS Release(ULONG *wait)
{
    RDCUCL_STATUS st;

    ClFhEnter(&Host, CLFH_ENT_WORK);
    st = RdcuAuEsRelease(&Es, wait);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    return st;
}

/* The fake's cancel work, as the layer below's own work. */
static void CancelWork(void)
{
    ClFhSetContext(CLFH_CTX_WORK);
    (void)FakeLeCancelWork();
    ClFhSetContext(CLFH_CTX_NONE);
}

static RDCUCL_PIPE *PipeOf(UCHAR addr)
{
    ULONG i;

    for (i = 0; i < FAKE_PIPES; i++)
        if (FakeLe.Pipes[i].InUse && FakeLe.Pipes[i].Address == addr)
            return &FakeLe.Pipes[i];
    return NULL;
}

static ULONG PipesOpen(void)
{
    ULONG i, n = 0;

    for (i = 0; i < FAKE_PIPES; i++)
        if (FakeLe.Pipes[i].InUse)
            n++;
    return n;
}

/* Completes the oldest data transfer whole and runs a pass. */
static void DataOk(RDCUCL_PIPE *p)
{
    (void)FakeLeCompleteIso(p, RDCUCL_OK, NULL, NULL);
    (void)Work();
}

/* Completes the transfers queued on p now, each with status and a pass
   after it; what is submitted again meanwhile stays queued. */
static void Drain(RDCUCL_PIPE *p, RDCUCL_STATUS status)
{
    ULONG n = p->Queued;

    while (n-- != 0) {
        (void)FakeLeCompleteIso(p, status, NULL, NULL);
        (void)Work();
    }
}

/* A feedback transfer whose every packet carries value (16.16 frames a
   microframe, four bytes little-endian). */
static void FbValue(RDCUCL_PIPE *fb, ULONG value)
{
    RDCUCL_XFER *x = fb->Head;
    UCHAR *b;
    ULONG i;

    if (x == NULL)
        return;
    b = (UCHAR *)x->Buffer;
    for (i = 0; i < x->PacketCount; i++) {
        b[x->Packets[i].Offset] = (UCHAR)value;
        b[x->Packets[i].Offset + 1] = (UCHAR)(value >> 8);
        b[x->Packets[i].Offset + 2] = (UCHAR)(value >> 16);
        b[x->Packets[i].Offset + 3] = (UCHAR)(value >> 24);
    }
    (void)FakeLeCompleteIso(fb, RDCUCL_OK, NULL, NULL);
}

/* The feedback transfers queued now, each nominal, a pass after each. */
static void FbDrain(RDCUCL_PIPE *fb)
{
    ULONG n = fb->Queued;

    while (n-- != 0) {
        FbValue(fb, 0x00060000UL);
        (void)Work();
    }
}

static void Finish(int line)
{
    (void)Stop();
    Check(PipesOpen() == 0, "every pipe closed", line);
    Check(ClFhMemLive == 0, "no memory left", line);
    Check(FakeLe.Violations == 0, "no operation refused for its context or the lock", line);
    if (FakeLe.Violations != 0)
        printf("     the last: %s\n", FakeLe.LastViolation);
    Check(ClFhViolations() == 0, "no service called against its rules", line);
    if (ClFhViolations() != 0) {
        int svc = 0, why = 0;

        (void)ClFhViolationAt(0, &svc, &why);
        printf("     the first: %s, %s\n", ClFhServiceName(svc), ClFhWhyName(why));
    }
}

/* ------------------------------------------------------------------ */

/* The start: the alternate selected, both pipes, the queue of 19.4 (32
   packets of a microframe, 4 ms a transfer, 8 for 32 ms), feedback first,
   every transfer ASAP, the frame read for the record. */
static void TestStart(void)
{
    RDCUAU_ES_CFG c;
    RDCUAU_ES_STATS st;
    RDCUCL_PIPE *out, *fb;
    RDCUCL_XFER *x;
    ULONG i, sum;

    Setup();
    Cfg(&c, 0);
    CHECK(Start(&c) == RDCUCL_OK, "start: RDCUCL_OK");
    CHECK(FakeLe.Dev.Alt[1] == 1 && Pace.Sent == 1, "start: SET_INTERFACE to alternate 1, one request paced");
    out = PipeOf(0x01);
    fb = PipeOf(0x81);
    CHECK(out != NULL && fb != NULL, "start: the data and feedback pipes open");
    CHECK(out != NULL && out->Caps.Transfers == 8 && out->Caps.MaxPackets == 32 && out->Caps.MaxLength == 6400,
          "start: the data pipe's capacity stated (8 transfers of 32 packets)");
    CHECK(fb != NULL && fb->Caps.Transfers == 2 && fb->Caps.MaxPackets == 8 && fb->Caps.MaxLength == 32,
          "start: the feedback pipe's");
    CHECK(out != NULL && out->Queued == 8 && fb != NULL && fb->Queued == 2, "start: every transfer submitted");
    RdcuAuEsGetStats(&Es, &st);
    CHECK(st.StartFrame == 0x1000 && st.Queue == 8 && st.Packets == 32 && st.SpanUs == 4000,
          "start: the bus frame read, the queue as planned");
    CHECK(Filled == 8 * 32 * 24 && FillCalls == 8, "start: 6 frames a microframe filled, 8 transfers");
    if (out != NULL && out->Head != NULL) {
        x = out->Head;
        for (i = 0, sum = 0; i < x->PacketCount; i++)
            sum += x->Packets[i].Length;
        CHECK((x->Flags & RDCUCL_XF_ISO_ASAP) != 0 && x->StartFrame == RDCUCL_FRAME_UNKNOWN &&
              x->Packets[5].Length == 24 && x->Packets[5].Offset == 120 && sum == x->Length,
              "start: ASAP, packets back to back of the nominal cadence");
    }
    /* one comes back whole: retired in order, submitted again */
    DataOk(out);
    RdcuAuEsGetStats(&Es, &st);
    CHECK(st.DataXfers == 1 && out->Queued == 8 && st.Bytes == 32 * 24, "start: retired and submitted again");
    CHECK(Progressed == 32 * 24 && ProgressErrors == 0, "start: the position moved on by its bytes");
    CHECK(out->Tail != NULL && out->Tail->StartFrame == RDCUCL_FRAME_UNKNOWN, "start: again ASAP");
    Finish(__LINE__);
    CHECK(Alt[1].Running == 0 && Alt[1].Selected == 1, "stop: the alternate kept, marked stopped");
}

/* Feedback (rdcuaura.h): a value moves the cadence; a refused value keeps
   the last good one. */
static void TestFeedback(void)
{
    RDCUAU_ES_CFG c;
    RDCUAU_ES_STATS st;
    RDCUCL_PIPE *out, *fb;
    ULONG before;

    Setup();
    Cfg(&c, 0);
    CHECK(Start(&c) == RDCUCL_OK, "feedback: started");
    out = PipeOf(0x01);
    fb = PipeOf(0x81);
    /* 6.25 frames a microframe, 16.16 */
    FbValue(fb, 0x00064000UL);
    (void)Work();
    RdcuAuEsGetStats(&Es, &st);
    CHECK(st.FbXfers == 1 && st.FbGood >= 1 && fb->Queued == 2, "feedback: a value taken, its transfer submitted again");
    before = Filled;
    DataOk(out);
    CHECK(Filled - before > 32 * 24 && Filled - before <= 32 * 28, "feedback: the next transfer at the faster cadence");
    /* far off nominal: refused, the last good kept */
    FbValue(fb, 0x00100000UL);
    (void)Work();
    RdcuAuEsGetStats(&Es, &st);
    CHECK(st.FbBad >= 8, "feedback: a value off nominal refused");
    before = Filled;
    DataOk(out);
    CHECK(Filled - before > 32 * 24, "feedback: the last good cadence kept");
    Finish(__LINE__);
}

/* A lost interval (rdcuaupl.h, section 25): ridden out, the stream going
   on, until UAC_LOST_LIMIT_MS of them in a row. */
static void TestLost(void)
{
    RDCUAU_ES_CFG c;
    RDCUAU_ES_STATS st;
    RDCUCL_PIPE *out, *fb;
    ULONG i;

    Setup();
    Cfg(&c, 0);
    c.LossPolicy = UAC_LOSS_PLAY;
    CHECK(Start(&c) == RDCUCL_OK, "lost: started");
    out = PipeOf(0x01);
    fb = PipeOf(0x81);
    (void)FakeLeCompleteIso(out, RDCUCL_E_IO, NULL, NULL);
    (void)Work();
    RdcuAuEsGetStats(&Es, &st);
    CHECK(st.Lost == 1 && out->Queued == 8 && Ends == 0, "lost: one lost whole, ridden out");
    CHECK(Progressed == 32 * 24 && ProgressErrors == 32, "lost: its time passed all the same, never sent again");
    DataOk(out);
    /* a run of 249: still going; the 250th (1 s at 4 ms) ends it */
    for (i = 0; i < 249; i++) {
        (void)FakeLeCompleteIso(out, RDCUCL_E_IO, NULL, NULL);
        (void)Work();
        if (i % 40 == 0)
            FbValue(fb, 0x00060000UL);
    }
    CHECK(Ends == 0 && out->Queued == 8, "lost: 249 in a row ridden out");
    (void)FakeLeCompleteIso(out, RDCUCL_E_IO, NULL, NULL);
    (void)Work();
    CHECK(Ends == 0, "lost: the end waits for what is out");
    CancelWork();
    (void)Work();
    CHECK(Ends == 1 && EndWhy == RDCUCL_E_IO, "lost: the 250th ends it, told once");
    (void)Work();
    CHECK(Ends == 1, "lost: told once");
    CHECK(Stop() == RDCUCL_E_IO, "lost: the stop answers the failure");
    Finish(__LINE__);
}

/* A start frame refused (26.13): a resync once every transfer is back, at
   explicit frames past the frame read; the limit of four with no audio. */
static void TestResync(void)
{
    RDCUAU_ES_CFG c;
    RDCUAU_ES_STATS st;
    RDCUCL_PIPE *out, *fb;
    RDCUCL_XFER *x;
    ULONG frame, q, n;

    Setup();
    Cfg(&c, 0);
    CHECK(Start(&c) == RDCUCL_OK, "resync: started");
    out = PipeOf(0x01);
    fb = PipeOf(0x81);
    Advance(30);
    (void)FakeLeCompleteIso(out, RDCUCL_E_BAD_FRAME, NULL, NULL);
    (void)Work();
    RdcuAuEsGetStats(&Es, &st);
    CHECK(st.Refused == 1 && out->Queued == 7, "resync: a refused transfer held, not submitted again");
    /* the rest back; nothing submitted while the resync is wanted */
    Drain(out, RDCUCL_OK);
    CHECK(out->Queued == 0 && fb->Queued == 2, "resync: data idle while feedback is out");
    q = FakeLe.FrameQueries;
    FbValue(fb, 0x00060000UL);
    (void)Work();
    CHECK(FakeLe.FrameQueries == q, "resync: no frame read while a transfer is out");
    FbValue(fb, 0x00060000UL);
    (void)Work();
    RdcuAuEsGetStats(&Es, &st);
    frame = FakeLeFrame();
    CHECK(FakeLe.FrameQueries == q + 1 && st.Resyncs == 1, "resync: the frame read once every transfer is back");
    CHECK(out->Queued == 8 && fb->Queued == 2, "resync: every transfer submitted again");
    x = out->Head;
    n = 0;
    for (; x != NULL; x = (RDCUCL_XFER *)x->Lower[0], n++)
        if ((x->Flags & RDCUCL_XF_ISO_ASAP) != 0 || x->StartFrame != frame + UAC_RESYNC_LEAD + n * 4)
            break;
    CHECK(n == 8, "resync: data at frame + 8 + 4k, in submission order");
    x = fb->Head;
    CHECK(x != NULL && x->StartFrame == frame + UAC_RESYNC_LEAD && (x->Flags & RDCUCL_XF_ISO_ASAP) == 0,
          "resync: feedback at frame + 8, a run of its own");
    /* at explicit frames the fake takes them: audio clears the run */
    DataOk(out);
    CHECK(Es.Rec.ResyncRun == 0 && out->Tail != NULL && (out->Tail->Flags & RDCUCL_XF_ISO_ASAP) != 0,
          "resync: audio back, ASAP again");
    Finish(__LINE__);

    /* four resyncs with no audio between them; the fifth ends it */
    Setup();
    Cfg(&c, 0);
    CHECK(Start(&c) == RDCUCL_OK, "resync limit: started");
    out = PipeOf(0x01);
    fb = PipeOf(0x81);
    for (n = 0; n < 5 && Ends == 0; n++) {
        Drain(out, RDCUCL_E_BAD_FRAME);
        FbDrain(fb);
        CancelWork();
        (void)Work();
    }
    RdcuAuEsGetStats(&Es, &st);
    CHECK(st.Resyncs == UAC_RESYNC_LIMIT && Ends == 1 && EndWhy == RDCUCL_E_BAD_FRAME,
          "resync limit: four resyncs, the fifth ends it E_BAD_FRAME");
    CHECK(Stop() == RDCUCL_E_BAD_FRAME, "resync limit: the stop answers it");
    Finish(__LINE__);
}

/* The hold (26.13): a resync still wanted UAC_RESYNC_WAIT_MS after it began
   ends the stream, whether a transfer is held or the frame comes back too
   old to place the transfers by (UAC_FRAME_FRESH_MS). */
static void TestHold(void)
{
    RDCUAU_ES_CFG c;
    RDCUAU_ES_STATS st;
    RDCUCL_PIPE *out, *fb;
    ULONG r, n;

    Setup();
    Cfg(&c, 0);
    c.LossPolicy = UAC_LOSS_PLAY;
    CHECK(Start(&c) == RDCUCL_OK, "hold: started");
    out = PipeOf(0x01);
    (void)FakeLeCompleteIso(out, RDCUCL_E_BAD_FRAME, NULL, NULL);
    r = Work();
    CHECK(Es.HoldOn && r == UAC_RESYNC_WAIT_MS + 1, "hold: begun, a pass owed past its deadline");
    Advance(400);
    r = Work();
    CHECK(r == UAC_RESYNC_WAIT_MS + 1 - 400, "hold: a pass between owes the rest of it, not a new one");
    Advance(600);
    (void)Work();
    CHECK(Ends == 0 && !Es.Stop, "hold: 1,000 ms is not past it");
    Advance(1);
    (void)Work();
    CancelWork();
    (void)Work();
    CHECK(Ends == 1 && EndWhy == RDCUCL_E_TIMEOUT, "hold: past it the stream ends E_TIMEOUT");
    Finish(__LINE__);

    Setup();
    Cfg(&c, 0);
    c.LossPolicy = UAC_LOSS_PLAY;
    CHECK(Start(&c) == RDCUCL_OK, "stale frame: started");
    out = PipeOf(0x01);
    fb = PipeOf(0x81);
    (void)FakeLeCompleteIso(out, RDCUCL_E_BAD_FRAME, NULL, NULL);
    (void)Work();
    Drain(out, RDCUCL_OK);
    FakeLe.OpWait = UAC_FRAME_FRESH_MS + 1;     /* each frame read takes longer than a frame may be old */
    FbDrain(fb);
    RdcuAuEsGetStats(&Es, &st);
    CHECK(st.Resyncs == 0 && st.FrameQueries >= 1 && out->Queued == 0, "stale frame: not used, nothing submitted");
    for (n = 0; n < 30 && Ends == 0; n++)
        (void)Work();
    RdcuAuEsGetStats(&Es, &st);
    CHECK(st.Resyncs == 0 && Ends == 1 && EndWhy == RDCUCL_E_TIMEOUT, "stale frame: read again until the hold ends it");
    FakeLe.OpWait = 0;
    Finish(__LINE__);

    /* the hold runs out while a fresh frame is read: no resync after it */
    Setup();
    Cfg(&c, 0);
    c.LossPolicy = UAC_LOSS_PLAY;
    CHECK(Start(&c) == RDCUCL_OK, "late frame: started");
    out = PipeOf(0x01);
    fb = PipeOf(0x81);
    (void)FakeLeCompleteIso(out, RDCUCL_E_BAD_FRAME, NULL, NULL);
    (void)Work();
    Drain(out, RDCUCL_OK);
    FbValue(fb, 0x00060000UL);
    (void)Work();
    Advance(985);
    FakeLe.OpWait = 20;                         /* fresh (under 64 ms), past the hold's 1,000 */
    FbValue(fb, 0x00060000UL);
    (void)Work();
    RdcuAuEsGetStats(&Es, &st);
    CHECK(st.Resyncs == 0 && st.FrameQueries >= 2 && Ends == 1 && EndWhy == RDCUCL_E_TIMEOUT,
          "late frame: the hold read again after the frame, the stream ended");
    FakeLe.OpWait = 0;
    Finish(__LINE__);
}

/* A transfer within the layer below's largest: 32 packets of a 3,072-byte
   endpoint are 98,304 bytes over a 64 KB layer, so 16 packets, 2 ms, and
   the queue counted again for its 32 ms: 16 transfers. */
static void TestMaxTransfer(void)
{
    static UCHAR big[sizeof(Config)];
    RDCUAU_ES_CFG c;
    RDCUAU_ES_STATS st;
    RDCUCL_PIPE *in;

    Setup();
    memcpy(big, Config, sizeof(Config));
    big[EP_IN + 4] = 0x00;          /* 1,024 bytes, two more transactions a microframe */
    big[EP_IN + 5] = 0x14;
    FakeLe.Config = big;
    FakeLe.MaxTransfer = 65536;
    Cfg(&c, 1);
    c.DataEp = big + EP_IN;
    CHECK(Start(&c) == RDCUCL_OK, "max transfer: started");
    in = PipeOf(0x82);
    RdcuAuEsGetStats(&Es, &st);
    CHECK(st.Packets == 16 && st.SpanUs == 2000 && st.Queue == 16, "max transfer: 16 packets, 2 ms, 16 transfers");
    CHECK(in != NULL && in->Caps.MaxLength == 16UL * 3072 && in->Caps.Transfers == 16 && in->Queued == 16,
          "max transfer: the pipe stated and filled for it");
    Finish(__LINE__);

    /* a ring bound counted with the halved transfers (question 1047): one
       of 16 packets over 2 ms is 384 bytes, 48 more and 64, so 496; eleven
       of them keep ten, where the 32-packet transfer (992) would keep 4 */
    Setup();
    FakeLe.Config = big;
    FakeLe.MaxTransfer = 65536;
    Cfg(&c, 1);
    c.DataEp = big + EP_IN;
    c.RingBytes = 496UL * 11;
    CHECK(Start(&c) == RDCUCL_OK, "max transfer: started with a ring");
    RdcuAuEsGetStats(&Es, &st);
    CHECK(st.Packets == 16 && st.Queue == 10 && Check1047(&c) == RDCUCL_OK,
          "max transfer: the ring counted with the halved transfers");
    c.RingBytes = 496UL * 3 - 1;
    CHECK(Check1047(&c) == RDCUCL_E_PARAM, "max transfer: the check refuses a ring under three of them");
    Finish(__LINE__);
}

/* A chain placed behind the bus (26.13): a lost transfer arms the frame
   read before each ASAP submission; one placed behind the frame read
   begins a resync. */
static void TestBehind(void)
{
    RDCUAU_ES_CFG c;
    RDCUAU_ES_STATS st;
    RDCUCL_PIPE *out, *fb;
    ULONG i, q;

    Setup();
    Cfg(&c, 0);
    c.LossPolicy = UAC_LOSS_PLAY;
    CHECK(Start(&c) == RDCUCL_OK, "behind: started");
    out = PipeOf(0x01);
    fb = PipeOf(0x81);
    q = FakeLe.FrameQueries;
    /* the bus runs ahead of the chain */
    Advance(200);
    (void)FakeLeCompleteIso(out, RDCUCL_E_IO, NULL, NULL);
    (void)Work();
    CHECK(Es.Rec.LagSuspect == 1 && FakeLe.FrameQueries == q + 1, "behind: a lost one arms the frame read");
    for (i = 0; i < 7; i++) {
        (void)FakeLeCompleteIso(out, RDCUCL_E_IO, NULL, NULL);
        (void)Work();
    }
    RdcuAuEsGetStats(&Es, &st);
    CHECK(st.Behind == 0 && FakeLe.FrameQueries == q + 8, "behind: one read a pass while the lag is suspected");
    (void)FakeLeCompleteIso(out, RDCUCL_E_IO, NULL, NULL);
    (void)Work();
    RdcuAuEsGetStats(&Es, &st);
    CHECK(st.Behind == 1 && Es.Rec.Resync == 1, "behind: placed behind the frame read, a resync begun");
    Drain(out, RDCUCL_E_IO);
    FbDrain(fb);
    RdcuAuEsGetStats(&Es, &st);
    CHECK(st.Resyncs == 1 && out->Queued == 8, "behind: the resync ran");
    Finish(__LINE__);
}

/* Feedback lost (question 351): ended under the default, played on under
   the other policy. */
static void TestFeedbackLost(void)
{
    RDCUAU_ES_CFG c;
    RDCUAU_ES_STATS st;
    RDCUCL_PIPE *out, *fb;
    RDCUCL_STATUS bad[8];
    ULONG i, k;

    for (k = 0; k < 2; k++) {
        Setup();
        Cfg(&c, 0);
        c.LossPolicy = k == 0 ? UAC_LOSS_END : UAC_LOSS_PLAY;
        CHECK(Start(&c) == RDCUCL_OK, "feedback lost: started");
        out = PipeOf(0x01);
        fb = PipeOf(0x81);
        FbValue(fb, 0x00060000UL);
        (void)Work();
        for (i = 0; i < 8; i++)
            bad[i] = RDCUCL_E_IO;
        /* 300 ms of data and of feedback that answers nothing usable */
        for (i = 0; i < 75 && Ends == 0; i++) {
            Advance(4);
            DataOk(out);
            if (i % 2 == 0) {
                (void)FakeLeCompleteIso(fb, RDCUCL_OK, bad, NULL);
                (void)Work();
            }
        }
        CancelWork();
        (void)Work();
        RdcuAuEsGetStats(&Es, &st);
        if (k == 0) {
            CHECK(Ends == 1 && EndWhy == RDCUCL_E_TIMEOUT && st.Losses == 1,
                  "feedback lost: past 200 ms the stream ends (the default)");
        } else {
            CHECK(Ends == 0 && st.Losses == 1 && out->Queued == 8,
                  "feedback lost: counted once, played on (the other policy)");
        }
        Finish(__LINE__);
    }
}

/* A feedback transfer refused for its start frame (25.7): passed over to
   the resync; eight in a row stop feedback for the stream. */
static void TestFeedbackRefused(void)
{
    RDCUAU_ES_CFG c;
    RDCUAU_ES_STATS st;
    RDCUCL_PIPE *out, *fb;
    ULONG n;

    Setup();
    Cfg(&c, 0);
    CHECK(Start(&c) == RDCUCL_OK, "feedback refused: started");
    out = PipeOf(0x01);
    fb = PipeOf(0x81);
    /* both feedback transfers refused each round, so the run is not broken
       by a good one; audio keeps the resync limit's run at 0 */
    for (n = 0; n < 4; n++) {
        Drain(fb, RDCUCL_E_BAD_FRAME);
        CHECK(n == 3 || Es.FbRefusedRun == 2 * (n + 1), "feedback refused: counted in a row");
        Drain(out, RDCUCL_OK);
    }
    RdcuAuEsGetStats(&Es, &st);
    CHECK(st.FbOff == 1 && st.Resyncs == 4 && Ends == 0, "feedback refused: the eighth in a row stops feedback");
    CHECK(fb->Queued == 0 && out->Queued == 8, "feedback refused: no feedback polled, data going on");
    Finish(__LINE__);
}

/* Capture: whole frames of each packet that delivered; an empty transfer
   arms the frame read; a failed packet passed. */
static void TestCapture(void)
{
    RDCUAU_ES_CFG c;
    RDCUAU_ES_STATS st;
    RDCUCL_PIPE *in;
    RDCUCL_STATUS ps[32];
    ULONG pa[32];
    ULONG i;

    Setup();
    Cfg(&c, 1);
    CHECK(Start(&c) == RDCUCL_OK, "capture: started");
    in = PipeOf(0x82);
    CHECK(in != NULL && in->Queued == 8 && PipeOf(0x81) == NULL && FakeLe.Dev.Alt[2] == 1,
          "capture: its alternate, its pipe, no feedback");
    CHECK(in != NULL && in->Head != NULL && in->Head->Packets[3].Length == 200 && in->Head->Length == 6400,
          "capture: each packet the endpoint's capacity");
    for (i = 0; i < 32; i++) {
        ps[i] = RDCUCL_OK;
        pa[i] = 24;
    }
    pa[1] = 26;                 /* half a frame more: cut to whole frames */
    ps[2] = RDCUCL_E_IO;        /* failed: passed */
    pa[2] = 24;
    pa[3] = 0;                  /* nothing: passed */
    (void)FakeLeCompleteIso(in, RDCUCL_OK, ps, pa);
    (void)Work();
    RdcuAuEsGetStats(&Es, &st);
    CHECK(Delivered == 29 * 24 + 24 && OddData == 0 && DataCalls == 30, "capture: whole frames of the packets that delivered");
    CHECK(st.Bytes == Delivered && st.PacketErrors == 1 && in->Queued == 8, "capture: counted, submitted again");
    CHECK(st.Delivered == 30 && st.LastFrame != RDCUCL_FRAME_UNKNOWN && st.FrameStep == 0,
          "capture: the packets that delivered counted, the first transfer's frame kept");
    for (i = 0; i < 32; i++)
        pa[i] = 0;
    (void)FakeLeCompleteIso(in, RDCUCL_OK, NULL, pa);
    (void)Work();
    RdcuAuEsGetStats(&Es, &st);
    CHECK(st.Delivered == 30 && st.FrameStep == (st.SpanUs + 999) / 1000,
          "capture: a transfer's frames as the layer below placed it, one span");
    CHECK(Es.Rec.LagSuspect == 1, "capture: an empty transfer arms the frame read");
    (void)FakeLeCompleteIso(in, RDCUCL_OK, NULL, NULL);
    (void)Work();
    CHECK(Es.Rec.LagSuspect == 0, "capture: audio disarms it");
    Finish(__LINE__);
}

static ULONG CaptureFrame;

static void SetCaptureFrame(RDCUCL_XFER *x)
{
    x->StartFrame = CaptureFrame;
}

static void TestCaptureFrames(void)
{
    static const ULONG frames[] = {
        100, RDCUCL_FRAME_UNKNOWN, 108, 112, RDCUCL_FRAME_UNKNOWN, 120, 124
    };
    static const ULONG steps[] = { 0, 0, 0, 4, 0, 0, 4 };
    RDCUAU_ES_CFG c;
    RDCUAU_ES_STATS st;
    RDCUCL_PIPE *in;
    ULONG i;

    Setup();
    Cfg(&c, 1);
    CHECK(Start(&c) == RDCUCL_OK, "capture frames: started");
    in = PipeOf(0x82);
    FakeLe.IsoPackets = SetCaptureFrame;
    for (i = 0; i < sizeof(frames) / sizeof(frames[0]); i++) {
        CaptureFrame = frames[i];
        CHECK(FakeLeCompleteIso(in, i == 4 ? RDCUCL_E_IO : RDCUCL_OK, NULL, NULL),
              "capture frames: transfer completed");
        (void)Work();
        RdcuAuEsGetStats(&Es, &st);
        CHECK(st.LastFrame == frames[i] && st.FrameStep == steps[i],
              "capture frames: step needs adjacent successful completions with known frames");
        if (i == 2)
            CHECK(st.PacketErrors == 0, "capture frames: an unknown frame can have no packet errors");
    }
    FakeLe.IsoPackets = NULL;
    Finish(__LINE__);
}

/* WINUSB 1.4-pre's growing queue (record 0043, section 5): a schedule that
   ran dry keeps one more transfer queued, up to the most allocated; off,
   the queue stays as planned. */
static RDCUAU_ES_PLAN HostPlan;
static RDCUCL_STATUS AdmitPlan(PVOID context, RDCUAU_ES_PLAN *plan)
{
    CHECK(context == &HostPlan && ClFhMemLive == 1, "admit: correct context, buffer allocated");
    CHECK(plan->DataPipe != NULL && plan->DataPipe == Es.DataPipe &&
          plan->FbPipe == Es.FbPipe &&
          PipesOpen() == (Es.Cfg.FbEp != NULL ? 2UL : 1UL) &&
          (plan->FbPipe != NULL) == (Es.Cfg.FbEp != NULL),
          "admit: open data and optional feedback handles");
    CHECK(FakeLe.Dev.Alt[Es.Cfg.Interface] == 1 && FakeLe.Generation == 0,
          "admit: alternate selected and nothing submitted");
    HostPlan = *plan;
    return RDCUCL_E_NOBW;
}

static void TestHostPlan(void)
{
    RDCUAU_ES_CFG c;
    RDCUCL_PIPE *p;
    UCHAR config[sizeof(Config)];
    ULONG hs, iv, span, queue, wait;
    static const ULONG HighPackets[] = { 32, 16, 8, 8 };

    for (hs = 0; hs < 2; hs++) {
        for (iv = 1; iv <= 4; iv++) {
            Setup();
            Cfg(&c, 1);
            memcpy(config, Config, sizeof(config));
            config[EP_IN + 6] = (UCHAR)iv;
            FakeLe.Config = config;
            c.DataEp = config + EP_IN;
            c.HighSpeed = hs;
            FakeLe.Dev.Speed = hs ? RDCUCL_SPEED_HIGH : RDCUCL_SPEED_FULL;
            c.Admit = AdmitPlan;
            c.Context = &HostPlan;
            CHECK(Check1047(&c) == RDCUCL_OK && Start(&c) == RDCUCL_E_NOBW,
                  "admit: callback status passes through");
            span = ((hs ? HighPackets[iv - 1] * 125UL : 4000UL) << (iv - 1));
            queue = (32000 + span - 1) / span;
            if (queue < 2)
                queue = 2;
            CHECK(HostPlan.Packets == (hs ? HighPackets[iv - 1] : 4) &&
                  HostPlan.SpanUs == span && HostPlan.Queue == queue && HostPlan.QueueMax == queue,
                  "zero host knobs keep the original plan");
            CHECK(HostPlan.TransferBytes == 200 * HostPlan.Packets &&
                  HostPlan.MemoryBytes == queue * HostPlan.TransferBytes &&
                  HostPlan.Interval == iv && HostPlan.HighSpeed == hs && HostPlan.Capacity == 200,
                  "admit: plan describes the endpoint and all allocated bytes");
            CHECK(ClFhMemLive == 0 && PipesOpen() == 0 && FakeLe.Generation == 0,
                  "refusal frees the allocation, closes the pipe and submits nothing");
            CHECK(Release(&wait) == RDCUCL_OK && wait == 2000 && FakeLe.Dev.Alt[2] == 1,
                  "refusal paces the alternate release");
            Advance(wait);
            CHECK(Release(&wait) == RDCUCL_OK && wait == 0 && FakeLe.Dev.Alt[2] == 0,
                  "refusal gives the alternate back");
            Finish(__LINE__);
        }
    }

    Setup();
    Cfg(&c, 0);
    c.Admit = AdmitPlan;
    c.Context = &HostPlan;
    CHECK(Start(&c) == RDCUCL_E_NOBW && HostPlan.FbPipe != NULL,
          "refusal with feedback sees both handles");
    CHECK(ClFhMemLive == 0 && PipesOpen() == 0 && FakeLe.Generation == 0,
          "refusal with feedback closes both pipes and frees memory without submitting");
    CHECK(Release(&wait) == RDCUCL_OK && wait == 2000 && FakeLe.Dev.Alt[1] == 1,
          "refusal with feedback starts the paced release");
    Advance(wait);
    CHECK(Release(&wait) == RDCUCL_OK && wait == 0 && FakeLe.Dev.Alt[1] == 0,
          "refusal with feedback gives the alternate back");
    Finish(__LINE__);

    Setup();
    Cfg(&c, 1);
    c.HighSpeed = 0;
    FakeLe.Dev.Speed = RDCUCL_SPEED_FULL;
    c.TargetMs = 150;
    CHECK(Start(&c) == RDCUCL_OK && Es.Stats.Packets == 16 && Es.Queue == 10,
          "150 ms at full speed: 16 packets and 10 transfers");
    Finish(__LINE__);

    Setup();
    Cfg(&c, 1);
    c.TargetMs = 150;
    CHECK(Start(&c) == RDCUCL_OK && Es.Stats.Packets == 32 && Es.Queue == 32,
          "150 ms at high speed: 32 transfers at the slot bound");
    Finish(__LINE__);

    Setup();
    Cfg(&c, 1);
    c.HighSpeed = 0;
    FakeLe.Dev.Speed = RDCUCL_SPEED_FULL;
    FakeLe.MaxTransfer = 1600;
    c.TargetMs = 150;
    CHECK(Start(&c) == RDCUCL_OK && Es.Stats.Packets == 8 && Es.Queue == 19,
          "the lower edge's maximum transfer bounds doubling");
    Finish(__LINE__);

    Setup();
    Cfg(&c, 1);
    c.TargetMs = 150;
    c.LimitMs = 13;
    c.GrowMs = 8;
    CHECK(Start(&c) == RDCUCL_OK && Es.Queue == 3 && Es.QueueMax == 3,
          "limit holds the target and growth to whole spans");
    Finish(__LINE__);

    Setup();
    Cfg(&c, 1);
    c.TargetMs = 150;
    c.RingBytes = 8192;
    CHECK(Start(&c) == RDCUCL_OK && Es.Queue == 7,
          "ring holds the target below the slot limit");
    Finish(__LINE__);

    Setup();
    Cfg(&c, 1);
    c.TargetMs = 12;
    c.GrowMs = 5;
    c.LimitMs = 24;
    CHECK(Start(&c) == RDCUCL_OK && Es.Queue == 3 && Es.QueueMax == 6,
          "host growth reserves slots with the old Grow flag off");
    p = PipeOf(0x82);
    if (p != NULL) {
        (void)FakeLeCompleteIso(p, RDCUCL_E_IO, NULL, NULL);
        (void)Work();
        CHECK(Es.Queue == 5 && Es.Stats.Grown == 2 && p->Queued == 5,
              "growth rounds up to two transfers");
        (void)FakeLeCompleteIso(p, RDCUCL_E_IO, NULL, NULL);
        (void)Work();
        CHECK(Es.Queue == 5 && Es.Stats.Grown == 2, "consecutive losses count once");
        DataOk(p);
        (void)FakeLeCompleteIso(p, RDCUCL_E_IO, NULL, NULL);
        (void)Work();
        CHECK(Es.Queue == 6 && Es.Stats.Grown == 3 && p->Queued == 6,
              "clean transfer re-arms growth, which stops at the limit");
    }
    Finish(__LINE__);
}

static void TestGrow(void)
{
    RDCUAU_ES_CFG c;
    RDCUAU_ES_STATS st;
    RDCUCL_PIPE *out;
    RDCUCL_STATUS ps[32];
    ULONG i, k;

    for (k = 0; k < 2; k++) {
        Setup();
        Cfg(&c, 0);
        c.LossPolicy = UAC_LOSS_PLAY;
        c.Grow = k;
        CHECK(Start(&c) == RDCUCL_OK, "grow: started");
        out = PipeOf(0x01);
        CHECK(out->Caps.Transfers == (k ? 32UL : 8UL), "grow: the pipe stated for the most it may keep");
        (void)FakeLeCompleteIso(out, RDCUCL_E_IO, NULL, NULL);
        (void)Work();
        for (i = 0; i < 32; i++)
            ps[i] = i == 7 ? RDCUCL_E_IO : RDCUCL_OK;
        (void)FakeLeCompleteIso(out, RDCUCL_OK, ps, NULL);
        (void)Work();
        RdcuAuEsGetStats(&Es, &st);
        if (k) {
            CHECK(st.Grown == 2 && st.Queue == 10 && out->Queued == 10, "grow: a lost one and a failed packet, two more kept");
            for (i = 0; i < 40; i++) {
                (void)FakeLeCompleteIso(out, RDCUCL_E_IO, NULL, NULL);
                (void)Work();
            }
            RdcuAuEsGetStats(&Es, &st);
            CHECK(st.Queue == 32 && out->Queued == 32, "grow: never past the most allocated");
        } else {
            CHECK(st.Grown == 0 && st.Queue == 8 && out->Queued == 8, "grow: off, the queue as planned");
        }
        Finish(__LINE__);
    }
}

static RDCUCL_STATUS AdmitQueue(PVOID context, RDCUAU_ES_PLAN *plan)
{
    const ULONG *limits = (const ULONG *)context;

    plan->Queue = limits[0];
    plan->QueueMax = limits[1];
    return RDCUCL_OK;
}

static void TestAdmitQueue(void)
{
    static const struct {
        ULONG Reply[2];
        ULONG TargetMs, Queue, QueueMax;
        RDCUCL_STATUS Status;
        const char *Check;
    } cases[] = {
        {{3, 3}, 0, 3, 3, RDCUCL_OK, "admit: lower the in-flight queue and growth limit to three"},
        {{9, 12}, 0, 8, 12, RDCUCL_OK, "admit: cap a raised queue and adopt a lowered maximum"},
        {{4, 33}, 0, 4, 32, RDCUCL_OK, "admit: cap a raised maximum and adopt a lowered queue"},
        {{9, 33}, 0, 8, 32, RDCUCL_OK, "admit: cap both increases at the planned values"},
        {{2, 2}, 8, 2, 2, RDCUCL_OK, "admit: accept the original two-transfer queue"},
        {{1, 2}, 0, 0, 0, RDCUCL_E_PARAM, "admit: refuse a queue below the minimum"},
        {{4, 2}, 0, 0, 0, RDCUCL_E_PARAM, "admit: refuse a maximum below the queue"},
        {{3, 2}, 12, 0, 0, RDCUCL_E_PARAM, "admit: refuse a maximum below the planned queue of three"},
        {{1, 2}, 8, 0, 0, RDCUCL_E_PARAM, "admit: refuse a queue below the planned queue of two"}
    };
    RDCUAU_ES_CFG c;
    RDCUAU_ES_STATS stats;
    RDCUCL_PIPE *p;
    unsigned i;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        Setup();
        Cfg(&c, 1);
        c.Grow = 1;
        c.TargetMs = cases[i].TargetMs;
        c.Admit = AdmitQueue;
        c.Context = (PVOID)cases[i].Reply;
        if (cases[i].Status != RDCUCL_OK) {
            CHECK(Start(&c) == cases[i].Status, cases[i].Check);
            CHECK(Es.State == RDCUAU_ES_S_IDLE && ClFhMemLive == 0 &&
                  PipesOpen() == 0 && FakeLe.Generation == 0,
                  "invalid admission frees memory, closes the pipe and never starts");
            if (c.TargetMs == 12)
                CHECK(Es.Queue == 3, "admit: the original plan queues three transfers");
            Finish(__LINE__);
            continue;
        }
        CHECK(Start(&c) == RDCUCL_OK, "admit: adjusted plan starts");
        p = PipeOf(0x82);
        RdcuAuEsGetStats(&Es, &stats);
        CHECK(p != NULL && p->Queued == cases[i].Queue &&
              FakeLe.Generation == cases[i].Queue && stats.Queue == cases[i].Queue &&
              Es.Queue == cases[i].Queue && Es.QueueMax == cases[i].QueueMax,
              cases[i].Check);
        Finish(__LINE__);
    }
}

/* The host's ring bounds the queue and its growth (record 0043, section
   12.5; question 1047). One transfer of this function, as the planner
   counts one: 32 packets of 4 ms at 192,000 bytes a second, 768 bytes,
   an eighth more (96) and a frame a packet (128): 992. */
static void TestRing(void)
{
    RDCUAU_ES_CFG c;
    RDCUAU_ES_STATS st;
    RDCUCL_PIPE *out;
    ULONG i, sent;

    /* six transfers' bytes: five kept, one transfer's room left */
    Setup();
    Cfg(&c, 0);
    c.RingBytes = 992UL * 6;
    CHECK(Start(&c) == RDCUCL_OK, "ring: started");
    out = PipeOf(0x01);
    RdcuAuEsGetStats(&Es, &st);
    CHECK(st.Queue == 5 && out->Caps.Transfers == 5 && out->Queued == 5, "ring: the queue of 8 lowered to the 5 the ring holds");
    Finish(__LINE__);

    /* three transfers' bytes: the least it starts with, two kept */
    Setup();
    Cfg(&c, 0);
    c.RingBytes = 992UL * 3;
    CHECK(Start(&c) == RDCUCL_OK, "ring: three transfers' room started");
    RdcuAuEsGetStats(&Es, &st);
    CHECK(st.Queue == 2 && PipeOf(0x01)->Queued == 2, "ring: two kept");
    Finish(__LINE__);

    /* a byte less: refused, nothing sent, nothing open */
    Setup();
    Cfg(&c, 0);
    c.RingBytes = 992UL * 3 - 1;
    sent = Pace.Sent;
    CHECK(Start(&c) == RDCUCL_E_PARAM && Pace.Sent == sent && PipesOpen() == 0 && FakeLe.Dev.Alt[1] == 0,
          "ring: under three transfers refused, nothing sent or open");
    Finish(__LINE__);

    /* the growth stops where the ring does: thirteen transfers' bytes */
    Setup();
    Cfg(&c, 0);
    c.LossPolicy = UAC_LOSS_PLAY;
    c.Grow = 1;
    c.RingBytes = 992UL * 13;
    CHECK(Start(&c) == RDCUCL_OK, "ring: growing started");
    out = PipeOf(0x01);
    CHECK(out->Caps.Transfers == 12, "ring: the pipe stated for the 12 the ring holds, not 32");
    for (i = 0; i < 40; i++) {
        (void)FakeLeCompleteIso(out, RDCUCL_E_IO, NULL, NULL);
        (void)Work();
    }
    RdcuAuEsGetStats(&Es, &st);
    CHECK(st.Queue == 12 && out->Queued == 12 && st.Grown == 4, "ring: the growth stops at the ring");
    Finish(__LINE__);
}

/* Question 360's alternate: kept for a start within its hold, released to
   alternate 0 only after the stop's ReleaseMs; and bandwidth refused. */
static void TestPacing(void)
{
    RDCUAU_ES_CFG c;
    ULONG wait = 0;
    ULONG sent;

    Setup();
    Cfg(&c, 0);
    CHECK(Start(&c) == RDCUCL_OK, "pacing: started");
    (void)Stop();
    CHECK(Release(&wait) == RDCUCL_OK && wait == 2000, "pacing: the release waits ReleaseMs after the stop");
    Advance(500);
    sent = Pace.Sent;
    CHECK(Start(&c) == RDCUCL_OK && Pace.Sent == sent && FakeLe.Dev.Alt[1] == 1,
          "pacing: a start within it keeps the alternate, nothing sent");
    (void)Stop();
    Advance(1999);
    CHECK(Release(&wait) == RDCUCL_OK && wait == 1 && FakeLe.Dev.Alt[1] == 1, "pacing: not before");
    Advance(1);
    CHECK(Release(&wait) == RDCUCL_OK && wait == 0 && FakeLe.Dev.Alt[1] == 0 && Pace.Sent == sent + 1,
          "pacing: alternate 0 selected, one request");
    CHECK(Release(&wait) == RDCUCL_OK && wait == 0 && Pace.Sent == sent + 1, "pacing: nothing more to release");
    Finish(__LINE__);

    /* bandwidth refused: a status of its own, nothing open or allocated */
    Setup();
    Cfg(&c, 0);
    FakeLe.NoBwInterface = 1;
    FakeLe.NoBwAlt = 1;
    CHECK(Start(&c) == RDCUCL_E_NOBW, "bandwidth: RDCUCL_E_NOBW");
    CHECK(PipesOpen() == 0 && ClFhMemLive == 0 && FakeLe.Dev.Alt[1] == 0 && Pace.Refused == 1,
          "bandwidth: nothing open, nothing allocated, the request counted refused");
    FakeLe.NoBwAlt = 0;
    CHECK(Start(&c) == RDCUCL_OK, "bandwidth: a later start");
    Finish(__LINE__);

    /* a device that did not answer: nothing sent */
    Setup();
    Cfg(&c, 0);
    FakeLe.ControlStatus = RDCUCL_OK;
    RdcuUacPaceDone(&Pace, UAC_PACE_TIMEOUT);
    CHECK(Start(&c) == RDCUCL_E_TIMEOUT && PipesOpen() == 0 && FakeLe.Dev.Alt[1] == 0,
          "pacing: a silent device, the start refused, nothing sent");
    Finish(__LINE__);
}

/* A layer below with no route for the frame (the adapter over the seam):
   ASAP alone; a resync cannot run and ends the stream. */
static void TestNoFrame(void)
{
    RDCUAU_ES_CFG c;
    RDCUAU_ES_STATS st;
    RDCUCL_PIPE *out, *fb;

    Setup();
    Cfg(&c, 0);
    FakeLe.FrameStatus = RDCUCL_E_NOT_SUPPLIED;
    CHECK(Start(&c) == RDCUCL_OK, "no frame: started");
    RdcuAuEsGetStats(&Es, &st);
    CHECK(st.StartFrame == RDCUCL_FRAME_UNKNOWN && st.FrameFailed == 1, "no frame: none at the start");
    out = PipeOf(0x01);
    fb = PipeOf(0x81);
    (void)FakeLeCompleteIso(out, RDCUCL_E_IO, NULL, NULL);
    (void)Work();
    CHECK(out->Queued == 8 && out->Tail != NULL && (out->Tail->Flags & RDCUCL_XF_ISO_ASAP) != 0,
          "no frame: submitted ASAP with no frame");
    (void)FakeLeCompleteIso(out, RDCUCL_E_BAD_FRAME, NULL, NULL);
    (void)Work();
    Drain(out, RDCUCL_OK);
    FbDrain(fb);
    CHECK(Ends == 1 && EndWhy == RDCUCL_E_NOT_SUPPLIED, "no frame: the resync cannot run, the stream ends");
    Finish(__LINE__);
}

/* What ends a stream at once: the device gone, a cancel nobody asked for;
   a kept transfer's memory held. */
static void TestEnds(void)
{
    RDCUAU_ES_CFG c;
    RDCUCL_PIPE *out;
    ULONG sent;

    Setup();
    Cfg(&c, 0);
    CHECK(Start(&c) == RDCUCL_OK, "gone: started");
    out = PipeOf(0x01);
    (void)FakeLeCompleteIso(out, RDCUCL_E_GONE, NULL, NULL);
    (void)Work();
    CancelWork();
    (void)Work();
    CHECK(Ends == 1 && EndWhy == RDCUCL_E_GONE, "gone: ends E_GONE");
    Finish(__LINE__);

    Setup();
    Cfg(&c, 0);
    CHECK(Start(&c) == RDCUCL_OK, "cancel: started");
    out = PipeOf(0x01);
    (void)FakeLeCompleteIso(out, RDCUCL_E_CANCELLED, NULL, NULL);
    (void)Work();
    CancelWork();
    (void)Work();
    CHECK(Ends == 1 && EndWhy == RDCUCL_E_CANCELLED, "cancel: one nobody asked for ends it");
    Finish(__LINE__);

    Setup();
    Cfg(&c, 0);
    CHECK(Start(&c) == RDCUCL_OK, "kept: started");
    out = PipeOf(0x01);
    CHECK(FakeLeKeep(out), "kept: one marked");
    CHECK(Stop() == RDCUCL_E_KEPT && PipesOpen() == 0 && ClFhMemLive == 1,
          "kept: the stop answers E_KEPT, the memory held");
    CHECK(Es.Memory != NULL && Es.Kept, "kept: the engine holds its memory");
    sent = Pace.Sent;
    CHECK(Start(&c) == RDCUCL_E_KEPT && Pace.Sent == sent && PipesOpen() == 0 && ClFhMemLive == 1 &&
          Es.Memory != NULL, "kept: the engine never started again, its storage untouched");
    CHECK(Stop() == RDCUCL_OK, "kept: a stop of it then does nothing");
    ClFhMemLive = 0;            /* held for the rest of the run, as the contract has it */
    Finish(__LINE__);
}

/* Audio 1.0 rows: adaptive source with an OUT synch endpoint, or a
   synchronous MPO source; the lower edge reads the same descriptors. */
static UCHAR V1Config[sizeof(Config)];

static void V1Cfg(RDCUAU_ES_CFG *c, int capture, int high, int ff, int mpo)
{
    Cfg(c, capture);
    memcpy(V1Config, Config, sizeof(Config));
    V1Config[EP_OUT + 2] = capture ? 0x82 : 0x01;
    V1Config[EP_OUT + 3] = capture && !ff ? 0x0D : 0x09;
    V1Config[EP_FB + 2] = 0x02;
    V1Config[EP_FB + 6] = 1;
    FakeLe.Config = V1Config;
    FakeLe.Dev.Speed = high ? RDCUCL_SPEED_HIGH : RDCUCL_SPEED_FULL;
    c->Interface = 1;
    c->DataEp = V1Config + EP_OUT;
    c->FbEp = ff ? V1Config + EP_FB : NULL;
    c->HighSpeed = (ULONG)high;
    c->Version = 1;
    c->EpControls = mpo ? UAC_CONV_MPO : 0;
    c->FormatTag = UAC_TAG_PCM;
    c->Rate = 44100;
}

static void MpoPayload(RDCUCL_XFER *x)
{
    memset(x->Buffer, 0, x->Length);
}

static void TestV1Feedforward(void)
{
    RDCUAU_ES_CFG c;
    RDCUCL_PIPE *fb, *in;
    RDCUCL_XFER *x;
    ULONG high, i, j, ff, raw;
    RDCUCL_STATUS ps[8];

    for (high = 0; high < 2; high++) {
        Setup();
        V1Cfg(&c, 1, (int)high, 1, 1);
        CHECK(Check1047(&c) == RDCUCL_OK && Start(&c) == RDCUCL_OK, "v1 ff: adaptive MPO source starts");
        fb = PipeOf(0x02);
        in = PipeOf(0x82);
        CHECK(fb != NULL && fb->Queued == 2 && in != NULL, "v1 ff: two OUT synch slots");
        ff = high ? 361267UL : 722534UL; /* rounded 44.1 kHz in 16.16 / 10.14 */
        x = fb->Head;
        for (i = 0; i < x->PacketCount; i++) {
            raw = 0;
            for (j = 0; j < x->Packets[i].Length; j++)
                raw |= (ULONG)((UCHAR *)x->Buffer)[x->Packets[i].Offset + j] << (8 * j);
            CHECK(raw == ff && x->Packets[i].Length == (high ? 4UL : 3UL), "v1 ff: fixed rate in every packet");
        }
        CHECK(Es.Cadence.Step == ff && Es.Cadence.Base == (high ? 65536UL : 16384UL),
              "v1 ff: IN audio cadence follows the rate sent");
        FakeLe.IsoPackets = MpoPayload;
        DataOk(in);
        CHECK(Delivered == 176UL * 4 && DataCalls == (high ? 32UL : 4UL),
              "v1 ff: padded packets yield 176 audio frames over four milliseconds");
        FakeLe.IsoPackets = NULL;
        for (i = 0; i < 8; i++) ps[i] = RDCUCL_E_IO;
        (void)FakeLeCompleteIso(fb, RDCUCL_E_IO, NULL, NULL);
        (void)Work();
        CHECK(Es.FfRun == 1, "v1 ff: failure before first delivery counted");
        ps[0] = RDCUCL_OK;
        (void)FakeLeCompleteIso(fb, RDCUCL_OK, ps, NULL);
        (void)Work();
        CHECK(Es.FfDelivered && Es.FfRun == 0 && Es.Stats.FbGood == 1, "v1 ff: one packet delivered is enough");
        for (i = 0; i < 9; i++) {
            (void)FakeLeCompleteIso(fb, RDCUCL_E_IO, NULL, NULL);
            (void)Work();
        }
        Advance(1001);
        (void)Work();
        CHECK(Es.State == RDCUAU_ES_S_RUN && Es.Stats.FbBad == 10 && Es.Stats.Losses == 0,
              "v1 ff: failures after delivery retried, no incoming-feedback watchdog");
        (void)FakeLeCompleteIso(fb, RDCUCL_E_BAD_FRAME, NULL, NULL);
        (void)Work();
        CHECK(Es.Rec.Resync, "v1 ff: refused start frame requests resync");
        Finish(__LINE__);
    }
    /* The incoming watchdog needs both clock and bus time. Feed-forward
       deliberately skips its bus accounting as well as its check, so a
       clock jump alone cannot read the check's exclusion. Seed the dormant
       incoming watchdog through its helpers, then count each actual capture
       completion as quiet bus time. No incoming feedback value is supplied. */
    for (high = 0; high < 2; high++) {
        Setup();
        V1Cfg(&c, 1, (int)high, 1, 0);
        CHECK(Start(&c) == RDCUCL_OK, "v1 ff watchdog: capture starts");
        fb = PipeOf(0x02);
        in = PipeOf(0x82);
        RdcuUacLossInit(&Es.Loss, UAC_LOSS_END, (int)high,
                       (unsigned int)Es.FbInterval, Es.Tick);
        for (i = 0; i < 251; i++) {
            Advance(4);
            (void)FakeLeCompleteIso(fb, RDCUCL_OK, NULL, NULL);
            CHECK(FakeLeCompleteIso(in, RDCUCL_OK, NULL, NULL),
                  "v1 ff watchdog: capture completion supplied");
            RdcuUacLossData(&Es.Loss, i + 1, Es.Stats.SpanUs);
            (void)Work();
        }
        CHECK(RdcuUacFeedbackStaleBoth(Es.Tick +
                  (UAC_WATCH_TICK)(ULONG)(Clock - Es.LastMs) * 10000, Es.Loss.Last,
                  Es.Loss.UnusableUs, Es.Loss.QuietUs, (int)Es.Loss.Active),
              "v1 ff watchdog: clock and capture bus time exceed incoming deadline");
        CancelWork();
        (void)Work();
        CHECK(Es.State == RDCUAU_ES_S_RUN && Ends == 0 && Es.Stats.Losses == 0 &&
              Es.Loss.Losses == 0 && Delivered == 251UL * Es.Stats.Packets * 200UL &&
              in->Queued == Es.Queue && fb->Queued == 2,
              "v1 ff watchdog: capture and synch keep running without incoming feedback");
        Finish(__LINE__);
    }
    Setup();
    V1Cfg(&c, 1, 0, 1, 0);
    CHECK(Start(&c) == RDCUCL_OK, "v1 ff: no delivery starts");
    fb = PipeOf(0x02);
    for (i = 0; i < 8; i++) ps[i] = RDCUCL_E_IO;
    for (i = 0; i < 7; i++) {
        (void)FakeLeCompleteIso(fb, RDCUCL_OK, ps, NULL);
        (void)Work();
    }
    CHECK(Es.State == RDCUAU_ES_S_RUN && Es.FfRun == 7, "v1 ff: seven failed transfers ridden out");
    (void)FakeLeCompleteIso(fb, RDCUCL_OK, ps, NULL);
    (void)Work();
    CancelWork();
    (void)Work();
    CHECK(Ends == 1 && EndWhy == RDCUCL_E_IO, "v1 ff: eighth before delivery ends once");
    Finish(__LINE__);
    for (i = 0; i < 3; i++) {
        Setup();
        V1Cfg(&c, 1, 0, 1, 0);
        CHECK(Start(&c) == RDCUCL_OK, "v1 ff: ownership case starts");
        fb = PipeOf(0x02);
        if (i == 2) {
            CHECK(FakeLeKeep(fb), "v1 ff: synch transfer kept");
            CHECK(Stop() == RDCUCL_E_KEPT && ClFhMemLive == 1,
                  "v1 ff: kept synch buffer held");
            ClFhMemLive = 0; /* intentionally held for the run */
        } else {
            (void)FakeLeCompleteIso(fb, i ? RDCUCL_E_GONE : RDCUCL_E_CANCELLED, NULL, NULL);
            (void)Work(); CancelWork(); (void)Work();
            CHECK(Ends == 1 && EndWhy == (i ? RDCUCL_E_GONE : RDCUCL_E_CANCELLED),
                  "v1 ff: gone and unasked cancel end the stream");
        }
        Finish(__LINE__);
    }
}

static void TestV1Mpo(void)
{
    RDCUAU_ES_CFG c;
    RDCUCL_PIPE *p;
    RDCUCL_XFER *x;
    ULONG i, j, n, filled, before, acc;
    ULONG pa[32];
    RDCUCL_STATUS ps[32];
    UAC_CONV_CADENCE expected;

    Setup();
    V1Cfg(&c, 0, 0, 0, 1);
    CHECK(Start(&c) == RDCUCL_OK, "v1 mpo OUT: starts");
    p = PipeOf(0x01);
    x = p->Head;
    filled = 0;
    for (i = 0; i < x->PacketCount; i++) {
        n = 176; /* first four packets at 44.1 kHz */
        filled += n;
        CHECK(x->Packets[i].Length == 200 && x->Packets[i].Offset == i * 200,
              "v1 mpo OUT: wire capacity and offsets");
        for (j = 0; j < 200; j++)
            CHECK((((UCHAR *)x->Buffer)[i * 200 + j] != 0) == (j < n),
                  "v1 mpo OUT: audio first, padding zero");
    }
    CHECK(FillCalls == Es.Queue * 4 && Filled < Es.Queue * x->Length, "v1 mpo OUT: fill counts audio only");
    DataOk(p);
    CHECK(Progressed == filled && Es.Stats.Bytes == filled, "v1 mpo OUT: position excludes padding");
    before = Progressed;
    (void)FakeLeCompleteIso(p, RDCUCL_E_IO, NULL, NULL);
    (void)Work();
    CHECK(Progressed == before + 704, "v1 mpo OUT: a lost interval advances audio only");
    Finish(__LINE__);

    Setup();
    V1Cfg(&c, 1, 0, 0, 1);
    CHECK(Start(&c) == RDCUCL_OK, "v1 mpo IN: synchronous source starts");
    p = PipeOf(0x82);
    FakeLe.IsoPackets = MpoPayload;
    DataOk(p);
    CHECK(Delivered == 704 && DataCalls == 4 && Es.Cadence.Owed == 0, "v1 mpo IN: silence padding counted by nominal cadence");
    FakeLe.IsoPackets = NULL;
    x = p->Head;
    memset(x->Buffer, 0, x->Length);
    ((UCHAR *)x->Buffer)[44 * 4] = 1;
    before = Delivered;
    (void)FakeLeCompleteIso(p, RDCUCL_OK, NULL, NULL);
    (void)Work();
    CHECK(Delivered == before + 708 && Es.Cadence.Owed == -1, "v1 mpo IN: nonzero tail kept, one frame carried against cadence");
    x = p->Head;
    memset(x->Buffer, 0, x->Length);
    for (i = 0; i < 4; i++) { ps[i] = RDCUCL_OK; pa[i] = 200; }
    ps[0] = RDCUCL_E_IO;
    pa[1] = 0;
    expected = Es.Cadence;
    (void)RdcuUacConvNominal(&expected); RdcuUacConvLost(&expected);
    (void)RdcuUacConvNominal(&expected); RdcuUacConvLost(&expected);
    for (i = 2; i < 4; i++) {
        (void)RdcuUacConvNominal(&expected);
        (void)RdcuUacConvMpoFrames(&expected, (UCHAR *)x->Buffer, 200, 4, NULL);
    }
    (void)FakeLeCompleteIso(p, RDCUCL_OK, ps, pa);
    (void)Work();
    CHECK(Es.Cadence.Owed == expected.Owed && Es.Cadence.Acc == expected.Acc,
          "v1 mpo IN: failed and null packets pass time and reset balance");
    expected = Es.Cadence;
    RdcuUacConvLostPackets(&expected, 4);
    (void)FakeLeCompleteIso(p, RDCUCL_E_IO, NULL, NULL);
    (void)Work();
    CHECK(Es.Cadence.Acc == expected.Acc && Es.Cadence.Owed == 0,
          "v1 mpo IN: whole lost transfer advances phase and clears debt");
    acc = Es.Cadence.Acc;
    (void)FakeLeCompleteIso(p, RDCUCL_E_BAD_FRAME, NULL, NULL);
    (void)Work();
    CHECK(Es.Cadence.Acc != acc && Es.Cadence.Owed == 0, "v1 mpo IN: refused transfer intervals pass too");
    Finish(__LINE__);

    Setup();
    V1Cfg(&c, 0, 1, 0, 1);
    c.Rate = 8000;
    CHECK(Start(&c) == RDCUCL_OK, "v1 mpo OUT: low-rate boundary starts on fake rows");
    Es.Rate.FeedbackActive = 1;
    Es.Rate.FeedbackStep = 57344; /* 0.875 frame per microframe */
    DataOk(PipeOf(0x01));
    x = PipeOf(0x01)->Tail;
    n = 0;
    for (i = 0; i < x->PacketCount; i++) if (x->Packets[i].Length == 0) n++;
    CHECK(n != 0 && n < x->PacketCount, "v1 mpo OUT: zero cadence packets stay zero, others padded");
    Finish(__LINE__);

    Setup();
    V1Cfg(&c, 1, 0, 1, 1);
    c.Version = 2;
    CHECK(Check1047(&c) == RDCUCL_E_PARAM, "v1 forms: UAC2 cannot enable feed-forward");
    c.Version = 1;
    V1Config[EP_FB + 4] = 2;
    CHECK(Check1047(&c) == RDCUCL_E_PARAM, "v1 forms: short synch endpoint refused");
    V1Config[EP_FB + 4] = 4;
    c.FormatTag = UAC_TAG_ALAW;
    CHECK(Check1047(&c) == RDCUCL_E_PARAM, "v1 forms: MPO IN requires PCM or float");
    c.FormatTag = UAC_TAG_PCM;
    c.FbEp = NULL;
    V1Config[EP_OUT + 3] = 0x05;
    CHECK(Check1047(&c) == RDCUCL_E_PARAM && Pace.Sent == 0 && ClFhMemLive == 0,
          "v1 forms: asynchronous MPO IN refused before requests");
    Finish(__LINE__);
}

/* Refusals at the start. */
static void TestRefusals(void)
{
    RDCUAU_ES_CFG c;

    Setup();
    Cfg(&c, 0);
    c.Alternate = 0;
    CHECK(Start(&c) == RDCUCL_E_PARAM, "refused: alternate 0");
    Cfg(&c, 1);
    c.FbEp = Config + EP_FB;
    CHECK(Start(&c) == RDCUCL_E_PARAM, "refused: capture with explicit feedback");
    Cfg(&c, 0);
    c.Fill = NULL;
    CHECK(Start(&c) == RDCUCL_E_PARAM, "refused: playback with no fill");
    Cfg(&c, 0);
    ClFhMemFailAt = 1;
    CHECK(Start(&c) == RDCUCL_E_NOMEM && PipesOpen() == 0 && Pace.Sent == 0, "refused: no memory, nothing sent");
    Cfg(&c, 0);
    CHECK(Start(&c) == RDCUCL_OK, "refused: then a start");
    CHECK(Start(&c) == RDCUCL_E_BUSY, "refused: a second start of one engine");
    Finish(__LINE__);
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuautpBody)
{
    TestStart();
    TestFeedback();
    TestLost();
    TestResync();
    TestHold();
    TestMaxTransfer();
    TestBehind();
    TestFeedbackLost();
    TestFeedbackRefused();
    TestCapture();
    TestCaptureFrames();
    TestGrow();
    TestHostPlan();
    TestAdmitQueue();
    TestRing();
    TestPacing();
    TestNoFrame();
    TestEnds();
    TestRefusals();
    TestV1Feedforward();
    TestV1Mpo();
    printf("rdcuautp: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
