/*
 * rdcucltl.c - the host test of the class-driver contract's lower edge
 * (src/include/rdcuclle.h) on the fake lower edge (rdcuclfl.c): each rule
 * the header states, in its allowed contexts and refused in a forbidden
 * one (design record 0002, section 10; roadmap task 2.1). DRAFT, as the
 * header is. A host test's code: it uses the C library.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <string.h>
#include "rdcuclfl.h"

static int checks;
static int failures;

#define CHECK(cond, what) check_((cond) ? 1 : 0, (what), __LINE__)

static void check_(int ok, const char *what, int line)
{
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL line %d: %s\n", line, what);
    }
}

/* What a core states at RdcuClPipeOpen (RDCUCL_PIPE_CAPS): for a bulk or
   interrupt pipe, and for an isochronous one. */
static const RDCUCL_PIPE_CAPS BulkCaps = { 8, 65536, 0 };
static const RDCUCL_PIPE_CAPS IsoCaps = { 4, 4096, 8 };

/* The order completions ran in, across transfers. */
static int seq;

/* A completion that counts its calls on the transfer's Context and checks
   the context it runs in. */
struct Seen {
    int             Calls;
    int             BadContext;
    int             InCancel;   /* ran inside an RdcuClXferCancel */
    int             Order;      /* seq at its last run */
    RDCUCL_STATUS   Status;
    ULONG           Actual;
    RDCUCL_XFER    *Resubmit;   /* submitted again from the completion, once */
    RDCUCL_STATUS   ResubmitStatus;
    RDCUCL_XFER    *Cancel;     /* cancelled from the completion, once */
};

static void Done(RDCUCL_XFER *x)
{
    struct Seen *s = (struct Seen *)x->Context;

    s->Calls++;
    s->Order = ++seq;
    if (FakeLe.Context != FAKE_CTX_DEFERRED || FakeLe.LockHeld)
        s->BadContext++;
    if (FakeLe.InCancel)
        s->InCancel++;
    s->Status = x->Status;
    s->Actual = x->Actual;
    if (s->Resubmit != NULL) {
        RDCUCL_XFER *r = s->Resubmit;
        s->Resubmit = NULL;
        s->ResubmitStatus = RdcuClXferSubmit(r);
    }
    if (s->Cancel != NULL) {
        RDCUCL_XFER *c = s->Cancel;
        s->Cancel = NULL;
        RdcuClXferCancel(c);
    }
}

static void Prep(RDCUCL_XFER *x, RDCUCL_PIPE *p, PVOID buf, ULONG len,
                 struct Seen *s)
{
    memset(x, 0, sizeof(*x));
    memset(s, 0, sizeof(*s));
    x->Pipe = p;
    x->Buffer = buf;
    x->Length = len;
    x->Complete = Done;
    x->Context = s;
}

static void test_version_and_info(void)
{
    RDCUCL_DEV_INFO info;

    FakeLeReset();
    CHECK(RdcuClVersion() == RDCUCL_CONTRACT_VERSION, "version answered");
    CHECK(RDCUCL_CONTRACT_MAJOR == 0 && RDCUCL_CONTRACT_DRAFT == 1, "0.x draft");
    CHECK(RDCUCL_CONTRACT_MINOR == 3 && RdcuClVersion() == 3UL, "draft 0.3");
    CHECK(RDCUCL_E_NOBW == -14L && RDCUCL_E_KEPT == -15L, "the statuses draft 0.2 adds");
    FakeLeSetContext(FAKE_CTX_DEFERRED);
    CHECK(RdcuClDevInfo(FakeLeDev(), &info) == RDCUCL_OK, "dev_info in deferred context");
    CHECK(info.Speed == RDCUCL_SPEED_SUPER, "speed");
    CHECK(info.Device[1] == 1 && info.Device[0] == 18, "device descriptor");
    CHECK(info.Config == FakeLeConfig && info.ConfigLength == 158, "configuration");
    CHECK(info.InterfaceCount == 2, "interfaces given");
    CHECK(FakeLe.Violations == 0, "no violation");
}

static void test_control(void)
{
    UCHAR get_desc[8] = { 0x80, 6, 0, 1, 0, 0, 18, 0 };
    UCHAR set_out[8] = { 0x21, 0xFF, 0, 0, 0, 0, 4, 0 };
    UCHAR buf[32];
    UCHAR out[4] = { 1, 2, 3, 4 };
    ULONG n = 99;

    FakeLeReset();
    FakeLe.ControlInLength = 18;
    FakeLe.ControlIn[0] = 18;
    CHECK(RdcuClDevControl(FakeLeDev(), get_desc, buf, sizeof(buf), 1000, &n) == RDCUCL_OK, "control IN");
    CHECK(n == 18 && buf[0] == 18, "control IN bytes");
    CHECK(RdcuClDevControl(FakeLeDev(), set_out, out, 4, 1000, &n) == RDCUCL_OK, "control OUT with data");
    CHECK(n == 4 && FakeLe.LastOutLength == 4 && FakeLe.LastOut[3] == 4, "OUT data stage sent");
    CHECK(RdcuClDevControl(FakeLeDev(), get_desc, buf, 8, 1000, &n) == RDCUCL_E_PARAM, "wLength above length refused");

    FakeLe.ControlStatus = RDCUCL_E_STALL;
    CHECK(RdcuClDevControl(FakeLeDev(), get_desc, buf, sizeof(buf), 1000, &n) == RDCUCL_E_STALL, "stall reported");

    FakeLe.ControlDelay = 5000;
    CHECK(RdcuClDevControl(FakeLeDev(), get_desc, buf, sizeof(buf), 250, &n) == RDCUCL_E_TIMEOUT, "timeout");
    CHECK(FakeLe.Now == 250, "timeout bounds the whole transfer");
    CHECK(FakeLe.Violations == 0, "no violation in work context");

    FakeLeSetContext(FAKE_CTX_DEFERRED);
    CHECK(RdcuClDevControl(FakeLeDev(), get_desc, buf, sizeof(buf), 1000, &n) == RDCUCL_E_PARAM, "control refused in deferred context");
    FakeLeSetContext(FAKE_CTX_WORK);
    FakeLe.LockHeld = TRUE;
    CHECK(RdcuClDevControl(FakeLeDev(), get_desc, buf, sizeof(buf), 1000, &n) == RDCUCL_E_PARAM, "control refused with the lock held");
    FakeLe.LockHeld = FALSE;
    CHECK(FakeLe.Violations == 2, "both counted");
}

static void test_select_and_open(void)
{
    RDCUCL_PIPE *in = NULL, *out = NULL, *p = NULL;

    FakeLeReset();
    CHECK(RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_IN, &BulkCaps, &in) == RDCUCL_OK, "open bulk IN of alternate 0");
    CHECK(RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_OUT, &BulkCaps, &out) == RDCUCL_OK, "open bulk OUT");
    CHECK(RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_UAS_IN, &BulkCaps, &p) == RDCUCL_E_PARAM, "endpoint of an unselected alternate refused");
    CHECK(RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + 9, &BulkCaps, &p) == RDCUCL_E_PARAM, "not an endpoint descriptor refused");
    CHECK(RdcuClIfSelect(FakeLeDev(), 0, 1) == RDCUCL_OK, "select UAS alternate");
    CHECK(!in->InUse && !out->InUse, "select closed the interface's pipes");
    CHECK(RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_UAS_IN, &BulkCaps, &p) == RDCUCL_OK, "open endpoint of the new alternate");
    CHECK(p->MaxStreams == 32, "companion read");

    FakeLe.NoBwInterface = 1;
    FakeLe.NoBwAlt = 1;
    CHECK(RdcuClIfSelect(FakeLeDev(), 1, 1) == RDCUCL_E_NOBW, "no bandwidth");
    CHECK(FakeLe.Dev.Alt[1] == 0, "interface keeps its alternate");
    CHECK(p->InUse, "other interface's pipe untouched");

    FakeLeSetContext(FAKE_CTX_DEFERRED);
    CHECK(RdcuClIfSelect(FakeLeDev(), 0, 0) == RDCUCL_E_PARAM, "select refused in deferred context");
    CHECK(RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_UAS_OUT, &BulkCaps, &p) == RDCUCL_E_PARAM, "open refused in deferred context");
    CHECK(FakeLe.Violations == 2, "both counted");
}

static void test_submit_complete(void)
{
    RDCUCL_PIPE *in = NULL, *out = NULL;
    RDCUCL_XFER a, b;
    struct Seen sa, sb;
    UCHAR buf[512];
    ULONG v;

    FakeLeReset();
    RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_IN, &BulkCaps, &in);
    RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_OUT, &BulkCaps, &out);

    /* A refused submit runs no completion. */
    Prep(&a, in, buf, 512, &sa);
    FakeLe.RefuseNext = RDCUCL_E_NOMEM;
    CHECK(RdcuClXferSubmit(&a) == RDCUCL_E_NOMEM, "refused submit returns its status");
    CHECK(!FakeLeComplete(in, RDCUCL_OK, 0) && sa.Calls == 0, "refused submit: no completion");

    /* An accepted transfer completes exactly once, in deferred context,
       not inside the submit. */
    CHECK(RdcuClXferSubmit(&a) == RDCUCL_OK, "accepted");
    CHECK(sa.Calls == 0, "not completed inside the submit");
    CHECK(FakeLeComplete(in, RDCUCL_OK, 512), "completed");
    CHECK(sa.Calls == 1 && sa.BadContext == 0 && sa.Status == RDCUCL_OK && sa.Actual == 512, "once, deferred, outside the lock");
    CHECK(!FakeLeComplete(in, RDCUCL_OK, 0) && sa.Calls == 1, "never twice");

    /* A short IN: an error unless SHORT_OK. */
    Prep(&a, in, buf, 512, &sa);
    RdcuClXferSubmit(&a);
    FakeLeComplete(in, RDCUCL_OK, 13);
    CHECK(sa.Status == RDCUCL_E_SHORT && sa.Actual == 13, "short IN reported");
    Prep(&a, in, buf, 512, &sa);
    a.Flags = RDCUCL_XF_SHORT_OK;
    RdcuClXferSubmit(&a);
    FakeLeComplete(in, RDCUCL_OK, 13);
    CHECK(sa.Status == RDCUCL_OK && sa.Actual == 13, "short IN allowed");

    /* A zero-length OUT, and a completion that submits again. */
    Prep(&a, out, buf, 1024, &sa);
    a.Flags = RDCUCL_XF_ZERO_PACKET;
    Prep(&b, out, buf, 0, &sb);
    sa.Resubmit = &b;
    CHECK(RdcuClXferSubmit(&a) == RDCUCL_OK, "OUT with zero packet accepted");
    FakeLeComplete(out, RDCUCL_OK, 1024);
    CHECK(sa.ResubmitStatus == RDCUCL_OK && out->Queued == 1, "submit from a completion");
    FakeLeComplete(out, RDCUCL_OK, 0);
    CHECK(sb.Calls == 1 && sb.Status == RDCUCL_OK, "the resubmitted transfer completed");

    /* A stream id on a pipe without streams. */
    Prep(&a, in, buf, 512, &sa);
    a.StreamId = 1;
    CHECK(RdcuClXferSubmit(&a) == RDCUCL_E_PARAM, "stream id without streams refused");

    /* Forbidden: the lock held. */
    Prep(&a, in, buf, 512, &sa);
    FakeLe.LockHeld = TRUE;
    CHECK(RdcuClXferSubmit(&a) == RDCUCL_E_PARAM, "submit refused with the lock held");
    FakeLe.LockHeld = FALSE;
    CHECK(FakeLe.Violations == 1, "counted");

    FakeLeSetContext(FAKE_CTX_DEFERRED);
    CHECK(RdcuClDevQuery(FakeLeDev(), RDCUCL_Q_MAX_TRANSFER, &v) == RDCUCL_OK && v == 1048576UL, "dev_query in deferred context");
    CHECK(RdcuClDevQuery(FakeLeDev(), RDCUCL_Q_RESUME_STATE, &v) == RDCUCL_E_NOT_SUPPLIED, "unknown value not supplied");
    FakeLeSetContext(FAKE_CTX_WORK);
}

static void test_cancel_reset_close(void)
{
    RDCUCL_PIPE *in = NULL, *in2 = NULL;
    RDCUCL_XFER x[3];
    struct Seen s[3];
    UCHAR buf[64];
    int i;

    FakeLeReset();
    RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_IN, &BulkCaps, &in);
    for (i = 0; i < 3; i++) {
        Prep(&x[i], in, buf, 64, &s[i]);
        RdcuClXferSubmit(&x[i]);
    }
    CHECK(in->Queued == 3, "three in flight on one pipe");
    CHECK(RdcuClPipeCancel(in) == RDCUCL_OK, "cancel");
    CHECK(s[0].Calls == 1 && s[1].Calls == 1 && s[2].Calls == 1, "every transfer completed before cancel returned");
    CHECK(s[2].Status == RDCUCL_E_CANCELLED && s[0].BadContext == 0, "as cancelled, in deferred context");
    CHECK(in->InUse, "the pipe stays open");

    Prep(&x[0], in, buf, 64, &s[0]);
    RdcuClXferSubmit(&x[0]);
    CHECK(RdcuClPipeReset(in) == RDCUCL_OK && s[0].Calls == 1 && FakeLe.PipeResets == 1, "reset drains, then resets");

    Prep(&x[0], in, buf, 64, &s[0]);
    RdcuClXferSubmit(&x[0]);
    RdcuClPipeClose(in);
    CHECK(s[0].Calls == 1 && s[0].Status == RDCUCL_E_CANCELLED && !in->InUse, "close drains and invalidates");
    Prep(&x[0], in, buf, 64, &s[0]);
    CHECK(RdcuClXferSubmit(&x[0]) == RDCUCL_E_PARAM && s[0].Calls == 0, "stale handle refused");

    /* A device reset: every pipe invalid until opened again. */
    RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_IN, &BulkCaps, &in2);
    Prep(&x[1], in2, buf, 64, &s[1]);
    RdcuClXferSubmit(&x[1]);
    CHECK(RdcuClDevReset(FakeLeDev(), RDCUCL_RESET_PORT) == RDCUCL_OK, "port reset");
    CHECK(s[1].Calls == 1 && s[1].Status == RDCUCL_E_CANCELLED && !in2->InUse, "reset ended transfers and pipes");
    CHECK(RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_IN, &BulkCaps, &in2) == RDCUCL_OK, "opened again after reset");

    FakeLeSetContext(FAKE_CTX_DEFERRED);
    CHECK(RdcuClPipeCancel(in2) == RDCUCL_E_PARAM, "cancel refused in deferred context");
    CHECK(RdcuClPipeReset(in2) == RDCUCL_E_PARAM, "pipe reset refused in deferred context");
    CHECK(RdcuClDevReset(FakeLeDev(), RDCUCL_RESET_PORT) == RDCUCL_E_PARAM, "device reset refused in deferred context");
    FakeLeSetContext(FAKE_CTX_WORK);
    CHECK(FakeLe.Violations == 3, "all counted");

    CHECK(RdcuClDevReset(FakeLeDev(), RDCUCL_RESET_CYCLE) == RDCUCL_OK && FakeLe.Dev.Gone, "cycle: the device leaves");
    CHECK(RdcuClIfSelect(FakeLeDev(), 0, 0) == RDCUCL_E_GONE, "gone after a cycle");
}

/* The UAS alternate's pipes, as OpenUas below opens them. */
static void OpenUasPipes(RDCUCL_PIPE **cmd, RDCUCL_PIPE **set)
{
    RdcuClIfSelect(FakeLeDev(), 0, 1);
    RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_UAS_CMD, &BulkCaps, cmd);
    RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_UAS_STATUS, &BulkCaps, &set[0]);
    RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_UAS_IN, &BulkCaps, &set[1]);
    RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_UAS_OUT, &BulkCaps, &set[2]);
}

/* A completion that submits again on its own pipe, or one that submits
   its partner: during a drain the submit is refused RDCUCL_E_REFUSED, runs
   no completion, and the drain ends. A guard stops the test, not the
   fake, if the drain were to loop. */
struct Ping {
    struct Seen     Seen;
    RDCUCL_XFER    *Partner;    /* submitted from the completion */
    int             Tries;
    RDCUCL_STATUS   Last;
};

static int ping_guard;

static void PingDone(RDCUCL_XFER *x)
{
    struct Ping *p = (struct Ping *)x->Context;

    p->Seen.Calls++;
    p->Seen.Status = x->Status;
    if (FakeLe.Context != FAKE_CTX_DEFERRED)
        p->Seen.BadContext++;
    if (p->Partner != NULL && ++ping_guard < 100) {
        p->Tries++;
        p->Last = RdcuClXferSubmit(p->Partner);
    }
}

static void PrepPing(RDCUCL_XFER *x, RDCUCL_PIPE *pipe, PVOID buf,
                     struct Ping *p, RDCUCL_XFER *partner)
{
    memset(x, 0, sizeof(*x));
    memset(p, 0, sizeof(*p));
    x->Pipe = pipe;
    x->Buffer = buf;
    x->Length = 64;
    x->Complete = PingDone;
    x->Context = p;
    p->Partner = partner;
}

static void test_drain_resubmit(void)
{
    RDCUCL_PIPE *in = NULL, *set[3], *cmd = NULL;
    RDCUCL_XFER a, b;
    struct Ping pa, pb;
    RDCUCL_STREAMS ans;
    UCHAR buf[64];

    /* Cancel: the completion resubmits itself. */
    FakeLeReset();
    RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_IN, &BulkCaps, &in);
    ping_guard = 0;
    PrepPing(&a, in, buf, &pa, &a);
    RdcuClXferSubmit(&a);
    CHECK(RdcuClPipeCancel(in) == RDCUCL_OK, "cancel with a resubmitting completion returns");
    CHECK(pa.Seen.Calls == 1 && pa.Tries == 1 && pa.Last == RDCUCL_E_REFUSED, "resubmit during the cancel refused, once");
    CHECK(in->Queued == 0 && ping_guard == 1, "nothing queued, no loop");
    pa.Partner = NULL;
    CHECK(RdcuClXferSubmit(&a) == RDCUCL_OK && in->Queued == 1, "accepted again after the cancel");
    FakeLeComplete(in, RDCUCL_OK, 64);
    CHECK(pa.Seen.Calls == 2, "and completes");

    /* Cancel: two transfers that submit each other. */
    ping_guard = 0;
    PrepPing(&a, in, buf, &pa, &b);
    PrepPing(&b, in, buf, &pb, &a);
    RdcuClXferSubmit(&a);
    RdcuClXferSubmit(&b);
    CHECK(RdcuClPipeCancel(in) == RDCUCL_OK, "cancel with a ping-pong pair returns");
    CHECK(pa.Seen.Calls == 1 && pb.Seen.Calls == 1, "each completed once");
    CHECK(pa.Last == RDCUCL_E_REFUSED && pb.Last == RDCUCL_E_REFUSED && ping_guard == 2, "both resubmits refused, no loop");
    CHECK(in->Queued == 0, "nothing left queued");

    /* Pipe reset: the same. */
    ping_guard = 0;
    PrepPing(&a, in, buf, &pa, &a);
    RdcuClXferSubmit(&a);
    CHECK(RdcuClPipeReset(in) == RDCUCL_OK && pa.Last == RDCUCL_E_REFUSED && pa.Seen.Calls == 1, "pipe reset refuses the resubmit");

    /* Close: the ping-pong pair; refused, no completion, the pipe gone. */
    ping_guard = 0;
    PrepPing(&a, in, buf, &pa, &b);
    PrepPing(&b, in, buf, &pb, &a);
    RdcuClXferSubmit(&a);
    RdcuClXferSubmit(&b);
    RdcuClPipeClose(in);
    CHECK(pa.Seen.Calls == 1 && pb.Seen.Calls == 1 && ping_guard == 2, "close with a ping-pong pair returns, each once");
    CHECK(pa.Last == RDCUCL_E_REFUSED && pb.Last == RDCUCL_E_REFUSED, "resubmits during the close refused");
    CHECK(!in->InUse, "closed");

    /* Device reset: a completion on one pipe submits to another pipe
       the reset also ends: refused, as every affected pipe is marked
       before any completion runs. */
    FakeLeReset();
    OpenUasPipes(&cmd, set);
    ping_guard = 0;
    PrepPing(&a, set[0], buf, &pa, &b);
    PrepPing(&b, set[2], buf, &pb, NULL);
    RdcuClXferSubmit(&a);
    CHECK(RdcuClDevReset(FakeLeDev(), RDCUCL_RESET_PORT) == RDCUCL_OK, "reset returns");
    CHECK(pa.Seen.Calls == 1 && pa.Last == RDCUCL_E_REFUSED && pb.Seen.Calls == 0, "submit to another affected pipe refused, no completion");

    /* Stream close: the same across the set. */
    FakeLeReset();
    OpenUasPipes(&cmd, set);
    RdcuClStreamsOpen(set, 3, 4, 0, &ans);
    ping_guard = 0;
    PrepPing(&a, set[1], buf, &pa, &b);
    a.StreamId = 1;
    PrepPing(&b, set[2], buf, &pb, NULL);
    b.StreamId = 2;
    RdcuClXferSubmit(&a);
    CHECK(RdcuClStreamsClose(set, 3) == RDCUCL_OK, "stream close returns");
    CHECK(pa.Seen.Calls == 1 && pa.Last == RDCUCL_E_REFUSED && pb.Seen.Calls == 0, "submit within the set refused during the close");
    CHECK(FakeLe.Violations == 0, "no violation");
}

static void test_iso(void)
{
    RDCUCL_PIPE *iso = NULL;
    RDCUCL_XFER x;
    struct Seen s;
    RDCUCL_ISO_PACKET pk[4];
    UCHAR buf[1024];
    int i;

    FakeLeReset();
    CHECK(RdcuClIfSelect(FakeLeDev(), 1, 1) == RDCUCL_OK, "select isochronous alternate");
    CHECK(RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_ISO_IN, &IsoCaps, &iso) == RDCUCL_OK, "open isochronous pipe");
    Prep(&x, iso, buf, sizeof(buf), &s);
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_E_PARAM, "isochronous without packets refused");
    for (i = 0; i < 4; i++) {
        pk[i].Offset = (ULONG)i * 256;
        pk[i].Length = 256;
        pk[i].Actual = 0;
        pk[i].Status = RDCUCL_E_FAILED;
    }
    x.Packets = pk;
    x.PacketCount = 4;
    x.StartFrame = 77;
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK && FakeLe.LastStartFrame == 77, "at a start frame");
    FakeLeComplete(iso, RDCUCL_OK, 1024);
    CHECK(s.Calls == 1 && pk[3].Status == RDCUCL_OK && pk[3].Actual == 256, "per-packet results");
    x.Flags = RDCUCL_XF_ISO_ASAP;
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK && FakeLe.LastStartFrame == 0xFFFFFFFFUL, "as soon as possible");
    RdcuClPipeClose(iso);
}

/* Draft 0.3: the bus frame query, where an isochronous transfer is
   placed, a start frame refused, and each packet's own answer. */
static void test_frame(void)
{
    RDCUCL_PIPE *iso = NULL;
    RDCUCL_XFER x;
    struct Seen s;
    RDCUCL_ISO_PACKET pk[4];
    UCHAR buf[1024];
    RDCUCL_STATUS ps[4];
    ULONG pa[4];
    ULONG f = 1;
    int i;

    FakeLeReset();
    FakeLe.FrameBase = 0xFFFFFFF0UL;
    FakeLeAdvance(5);
    CHECK(RdcuClBusFrame(FakeLeDev(), &f) == RDCUCL_OK && f == 0xFFFFFFF5UL && FakeLe.FrameQueries == 1,
          "the bus frame");
    FakeLeSetContext(FAKE_CTX_DEFERRED);
    CHECK(RdcuClBusFrame(FakeLeDev(), &f) == RDCUCL_E_PARAM && f == 0 && FakeLe.Violations == 1,
          "the frame query refused in deferred context");
    FakeLeSetContext(FAKE_CTX_WORK);
    FakeLe.Violations = 0;
    FakeLe.FrameStatus = RDCUCL_E_NOT_SUPPLIED;
    CHECK(RdcuClBusFrame(FakeLeDev(), &f) == RDCUCL_E_NOT_SUPPLIED && f == 0, "no route for the frame");
    FakeLe.FrameStatus = RDCUCL_OK;
    CHECK(RdcuClBusFrame(FakeLeDev(), NULL) == RDCUCL_E_PARAM, "no place for the frame");

    CHECK(RdcuClIfSelect(FakeLeDev(), 1, 1) == RDCUCL_OK, "select isochronous alternate");
    CHECK(RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_ISO_IN, &IsoCaps, &iso) == RDCUCL_OK, "open isochronous pipe");
    Prep(&x, iso, buf, sizeof(buf), &s);
    for (i = 0; i < 4; i++) {
        pk[i].Offset = (ULONG)i * 256;
        pk[i].Length = 256;
        pk[i].Actual = 7;
        pk[i].Status = RDCUCL_E_FAILED;
    }
    x.Packets = pk;
    x.PacketCount = 4;
    /* an ASAP transfer with no chain at the bus frame + 1, across the wrap */
    x.Flags = RDCUCL_XF_ISO_ASAP;
    x.StartFrame = RDCUCL_FRAME_UNKNOWN;
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK, "ASAP submitted");
    ps[0] = RDCUCL_OK; ps[1] = RDCUCL_E_IO; ps[2] = RDCUCL_OK; ps[3] = RDCUCL_E_BABBLE;
    pa[0] = 100; pa[1] = 0; pa[2] = 300; pa[3] = 0;
    CHECK(FakeLeCompleteIso(iso, RDCUCL_OK, ps, pa), "completed with packets of their own");
    CHECK(s.Status == RDCUCL_OK && s.Actual == 356 && pk[0].Actual == 100 && pk[1].Status == RDCUCL_E_IO &&
          pk[2].Actual == 256 && pk[3].Status == RDCUCL_E_BABBLE && pk[3].Actual == 0,
          "each packet its own status and length, the sum the transfer's");
    CHECK(x.StartFrame == 0xFFFFFFF6UL, "placed at the bus frame + 1");
    /* the next ASAP after it: four microframes at SuperSpeed, one frame */
    x.StartFrame = RDCUCL_FRAME_UNKNOWN;
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK, "the chain's next");
    CHECK(FakeLeCompleteIso(iso, RDCUCL_OK, NULL, NULL) && x.StartFrame == 0xFFFFFFF7UL &&
          s.Actual == 1024 && pk[1].Status == RDCUCL_OK, "after the last, whole");
    /* the clock overtakes the chain: placed behind the bus */
    FakeLeAdvance(20);
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK && FakeLeCompleteIso(iso, RDCUCL_E_IO, NULL, NULL), "lost whole");
    CHECK(x.StartFrame == 0xFFFFFFF8UL && s.Status == RDCUCL_E_IO && s.Actual == 0 &&
          pk[0].Status == RDCUCL_E_IO && pk[3].Actual == 0, "behind the bus, every packet failed");
    FakeLeIsoRestart(iso);
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK && FakeLeCompleteIso(iso, RDCUCL_OK, NULL, NULL) &&
          x.StartFrame == FakeLeFrame() + 1, "a restarted chain at the bus frame + 1");
    FakeLe.AsapRefuse = TRUE;
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK && FakeLeCompleteIso(iso, RDCUCL_OK, NULL, NULL) &&
          s.Status == RDCUCL_E_BAD_FRAME && s.Actual == 0 && pk[2].Status == RDCUCL_E_BAD_FRAME,
          "an ASAP transfer the layer below cannot place");
    FakeLe.AsapRefuse = FALSE;
    /* explicit start frames (USBD_ISO_START_FRAME_RANGE): the range either
       way, and a transfer begun in frames already passed; a packet a frame
       at full speed */
    x.Flags = 0;
    FakeLe.Dev.Speed = RDCUCL_SPEED_FULL;
    x.StartFrame = FakeLeFrame() + 1024;
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK && FakeLeComplete(iso, RDCUCL_OK, 1024) &&
          s.Status == RDCUCL_E_BAD_FRAME && x.StartFrame == FakeLeFrame() + 1024, "1,024 ahead refused");
    x.StartFrame = FakeLeFrame() - 1024;
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK && FakeLeCompleteIso(iso, RDCUCL_OK, NULL, NULL) &&
          s.Status == RDCUCL_E_BAD_FRAME, "1,024 behind refused");
    x.StartFrame = FakeLeFrame() + 1023;
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK && FakeLeCompleteIso(iso, RDCUCL_OK, NULL, NULL) &&
          s.Status == RDCUCL_OK && s.Actual == 1024 && x.StartFrame == FakeLeFrame() + 1023, "1,023 ahead taken");
    x.StartFrame = FakeLeFrame() - 1;
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK && FakeLeCompleteIso(iso, RDCUCL_OK, NULL, NULL) &&
          s.Status == RDCUCL_OK && s.Actual == 512 && pk[0].Status == RDCUCL_E_IO && pk[1].Status == RDCUCL_E_IO &&
          pk[1].Actual == 0 && pk[2].Status == RDCUCL_OK, "begun a frame behind: the two packets of passed frames late");
    x.StartFrame = FakeLeFrame() - 1023;
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK && FakeLeCompleteIso(iso, RDCUCL_OK, NULL, NULL) &&
          s.Status == RDCUCL_E_IO && s.Actual == 0 && pk[3].Status == RDCUCL_E_IO, "every packet late: not run");
    FakeLe.Dev.Speed = RDCUCL_SPEED_SUPER;
    CHECK(FakeLe.Violations == 0, "no violation");
    RdcuClPipeClose(iso);
    /* the frame refused by a reset's gate and when the device left */
    FakeLe.ResetPhase = FAKE_RESET_BEGIN;
    CHECK(RdcuClBusFrame(FakeLeDev(), &f) == RDCUCL_E_BUSY, "gated in step 1");
    FakeLe.ResetPhase = FAKE_RESET_RESTORE;
    CHECK(RdcuClBusFrame(FakeLeDev(), &f) == RDCUCL_E_BUSY, "gated in step 2");
    FakeLe.ResetPhase = FAKE_RESET_NONE;
    FakeLe.Dev.Gone = TRUE;
    CHECK(RdcuClBusFrame(FakeLeDev(), &f) == RDCUCL_E_GONE, "gone");
}

/* The fake's rows of the adapter over rdc-usb-core's contract (record
   0008, section 21): its window, its lead, every packet late and a start
   inside the chain refused for the start frame. A packet a frame (full
   speed). */
static void test_frame_contract(void)
{
    RDCUCL_PIPE *iso = NULL;
    RDCUCL_XFER x;
    struct Seen s;
    RDCUCL_ISO_PACKET pk[4];
    UCHAR buf[1024];
    ULONG bus;
    int i;

    FakeLeReset();
    FakeLe.FrameBase = 5000;
    FakeLe.IsoContract = TRUE;
    FakeLe.Dev.Speed = RDCUCL_SPEED_FULL;
    CHECK(RdcuClIfSelect(FakeLeDev(), 1, 1) == RDCUCL_OK, "select isochronous alternate");
    CHECK(RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_ISO_IN, &IsoCaps, &iso) == RDCUCL_OK, "open isochronous pipe");
    Prep(&x, iso, buf, sizeof(buf), &s);
    for (i = 0; i < 4; i++) {
        pk[i].Offset = (ULONG)i * 256;
        pk[i].Length = 256;
    }
    x.Packets = pk;
    x.PacketCount = 4;
    x.Flags = 0;
    bus = FakeLeFrame();
    x.StartFrame = bus + 100;
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK && FakeLeCompleteIso(iso, RDCUCL_OK, NULL, NULL) &&
          s.Status == RDCUCL_OK && x.StartFrame == bus + 100, "a start ahead taken");
    /* the chain's next frame bus + 104, still ahead: a start inside it
       refused, its own next frame taken */
    x.StartFrame = bus + 102;
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK && FakeLeCompleteIso(iso, RDCUCL_OK, NULL, NULL) &&
          s.Status == RDCUCL_E_BAD_FRAME && x.StartFrame == bus + 102 && pk[0].Status == RDCUCL_E_BAD_FRAME,
          "a start inside the chain still ahead refused, StartFrame as given");
    x.StartFrame = bus + 104;
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK && FakeLeCompleteIso(iso, RDCUCL_OK, NULL, NULL) &&
          s.Status == RDCUCL_OK, "the chain's next frame taken");
    /* the bus past the chain: a start a frame behind has three late
       packets (before the bus frame + 2) */
    FakeLeAdvance(1000);
    bus = FakeLeFrame();
    x.StartFrame = bus - 1;
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK && FakeLeCompleteIso(iso, RDCUCL_OK, NULL, NULL) &&
          s.Status == RDCUCL_OK && s.Actual == 256 && pk[2].Status == RDCUCL_E_IO && pk[2].Actual == 0 &&
          pk[3].Status == RDCUCL_OK, "begun a frame behind: three late packets, the last sent");
    FakeLeAdvance(10);
    bus = FakeLeFrame();
    x.StartFrame = bus - 3;
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK && FakeLeCompleteIso(iso, RDCUCL_OK, NULL, NULL) &&
          s.Status == RDCUCL_E_BAD_FRAME && pk[3].Status == RDCUCL_E_BAD_FRAME && pk[3].Actual == 0,
          "every packet late: refused for the start frame");
    x.StartFrame = bus - 1025;
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK && FakeLeCompleteIso(iso, RDCUCL_OK, NULL, NULL) &&
          s.Status == RDCUCL_E_BAD_FRAME, "1,025 behind refused");
    x.StartFrame = bus + 901;
    x.PacketCount = 1;
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK && FakeLeCompleteIso(iso, RDCUCL_OK, NULL, NULL) &&
          s.Status == RDCUCL_E_BAD_FRAME, "901 ahead refused");
    x.StartFrame = bus + 900;
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK && FakeLeCompleteIso(iso, RDCUCL_OK, NULL, NULL) &&
          s.Status == RDCUCL_OK && x.StartFrame == bus + 900, "one packet 900 ahead taken");
    /* the span: no packet after the bus frame + 900 */
    FakeLeAdvance(1000);
    bus = FakeLeFrame();
    x.PacketCount = 4;
    x.StartFrame = bus + 900;
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK && FakeLeCompleteIso(iso, RDCUCL_OK, NULL, NULL) &&
          s.Status == RDCUCL_E_BAD_FRAME, "four packets 900 ahead refused, the last after the span");
    x.StartFrame = bus + 897;
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK && FakeLeCompleteIso(iso, RDCUCL_OK, NULL, NULL) &&
          s.Status == RDCUCL_OK, "four packets 897 ahead taken, the last at the span");
    /* a packet every two frames (bInterval 2 at full speed): one packet at
       the bus frame + 1 is late, the transfer refused; at + 2 taken; the
       chain's last packet at + 4 and its next position at + 6 */
    FakeLeAdvance(1000);
    bus = FakeLeFrame();
    iso->Interval = 2;
    x.PacketCount = 1;
    x.StartFrame = bus + 1;
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK && FakeLeCompleteIso(iso, RDCUCL_OK, NULL, NULL) &&
          s.Status == RDCUCL_E_BAD_FRAME, "interval 2: a single packet before the lead refused");
    x.PacketCount = 2;
    x.StartFrame = bus + 2;
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK && FakeLeCompleteIso(iso, RDCUCL_OK, NULL, NULL) &&
          s.Status == RDCUCL_OK && s.Actual == 512, "interval 2: two packets from the lead taken");
    x.StartFrame = bus + 5;
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK && FakeLeCompleteIso(iso, RDCUCL_OK, NULL, NULL) &&
          s.Status == RDCUCL_E_BAD_FRAME, "interval 2: a start before the chain's next position refused");
    x.StartFrame = bus + 6;
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK && FakeLeCompleteIso(iso, RDCUCL_OK, NULL, NULL) &&
          s.Status == RDCUCL_OK, "interval 2: the chain's next position taken");
    /* high speed, a packet a microframe: four packets in microframes 0 to
       3, so the chain's next position, microframe 4, is inside a frame and
       a start at that frame overlaps */
    FakeLeAdvance(1000);
    bus = FakeLeFrame();
    iso->Interval = 1;
    FakeLe.Dev.Speed = RDCUCL_SPEED_HIGH;
    x.PacketCount = 4;
    x.StartFrame = bus + 10;
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK && FakeLeCompleteIso(iso, RDCUCL_OK, NULL, NULL) &&
          s.Status == RDCUCL_OK, "high speed: four packets in one frame");
    x.StartFrame = bus + 10;
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK && FakeLeCompleteIso(iso, RDCUCL_OK, NULL, NULL) &&
          s.Status == RDCUCL_E_BAD_FRAME, "high speed: a start in the frame the chain ends inside refused");
    x.StartFrame = bus + 11;
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK && FakeLeCompleteIso(iso, RDCUCL_OK, NULL, NULL) &&
          s.Status == RDCUCL_OK, "high speed: the next frame taken");
    /* the span at high speed: no packet after microframe 0 of the bus
       frame + 900 */
    FakeLeAdvance(1000);
    bus = FakeLeFrame();
    x.StartFrame = bus + 900;
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK && FakeLeCompleteIso(iso, RDCUCL_OK, NULL, NULL) &&
          s.Status == RDCUCL_E_BAD_FRAME, "high speed: four packets from 900 ahead refused, the last in microframe 3");
    x.PacketCount = 1;
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK && FakeLeCompleteIso(iso, RDCUCL_OK, NULL, NULL) &&
          s.Status == RDCUCL_OK, "high speed: one packet 900 ahead taken");
    /* bInterval 12 at high speed: 2,048 microframes, 256 frames apart */
    FakeLeAdvance(1000);
    bus = FakeLeFrame();
    iso->Interval = 12;
    x.PacketCount = 2;
    x.StartFrame = bus + 700;
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK && FakeLeCompleteIso(iso, RDCUCL_OK, NULL, NULL) &&
          s.Status == RDCUCL_E_BAD_FRAME, "high speed, bInterval 12: the second packet at 956 ahead refused");
    x.StartFrame = bus + 644;
    CHECK(RdcuClXferSubmit(&x) == RDCUCL_OK && FakeLeCompleteIso(iso, RDCUCL_OK, NULL, NULL) &&
          s.Status == RDCUCL_OK, "high speed, bInterval 12: the second packet at 900 ahead taken");
    iso->Interval = 1;
    FakeLe.Dev.Speed = RDCUCL_SPEED_SUPER;
    CHECK(FakeLe.Violations == 0, "no violation");
    RdcuClPipeClose(iso);
}

/* Opens the UAS alternate's three stream pipes (status, data in, data
   out) and the command pipe. */
static void OpenUas(RDCUCL_PIPE **cmd, RDCUCL_PIPE **set)
{
    OpenUasPipes(cmd, set);
}

static void test_streams(void)
{
    RDCUCL_PIPE *cmd = NULL, *set[3];
    RDCUCL_PIPE *withcmd[2];
    RDCUCL_STREAMS ans;
    RDCUCL_XFER x[2];
    struct Seen s[2];
    UCHAR buf[64];
    ULONG n, f;

    /* Not flagged, not declared. */
    FakeLeReset();
    OpenUas(&cmd, set);
    CHECK(RdcuClStreamsQuery(set, 3, &n, &f) == RDCUCL_OK, "query");
    CHECK(n == 31 && f == 0, "smallest of 32 per endpoint and the layer's 31; not flagged");
    withcmd[0] = set[0];
    withcmd[1] = cmd;
    CHECK(RdcuClStreamsQuery(withcmd, 2, &n, &f) == RDCUCL_OK && n == 0, "an endpoint without streams gives 0");
    CHECK(RdcuClStreamsOpen(withcmd, 2, 4, 0, &ans) == RDCUCL_E_NOT_SUPPLIED, "open where none can be used");
    CHECK(set[0]->Streams == 0, "all or nothing");
    CHECK(RdcuClStreamsOpen(set, 3, 32, 0, &ans) == RDCUCL_E_PARAM, "above the query refused");
    CHECK(RdcuClStreamsOpen(set, 3, 16, RDCUCL_STREAMS_CLIENT_RECOVERS, &ans) == RDCUCL_OK, "open 16");
    CHECK(ans.Granted == 16 && ans.Flags == 0 && ans.AckMask == 0, "exact grant; declared but not flagged: no acknowledgment");
    CHECK(RdcuClStreamsOpen(set, 3, 16, 0, &ans) == RDCUCL_E_PARAM, "already open refused");

    Prep(&x[0], set[1], buf, 64, &s[0]);
    CHECK(RdcuClXferSubmit(&x[0]) == RDCUCL_E_PARAM, "stream 0 refused with streams open");
    x[0].StreamId = 17;
    CHECK(RdcuClXferSubmit(&x[0]) == RDCUCL_E_PARAM, "stream above the grant refused");
    x[0].StreamId = 5;
    CHECK(RdcuClXferSubmit(&x[0]) == RDCUCL_OK, "transfer on stream 5");
    Prep(&x[1], set[1], buf, 64, &s[1]);
    x[1].StreamId = 6;
    RdcuClXferSubmit(&x[1]);
    CHECK(RdcuClPipeCancel(set[1]) == RDCUCL_OK && s[0].Calls == 1 && s[1].Calls == 1, "cancel ends every stream's transfers");
    Prep(&x[0], set[1], buf, 64, &s[0]);
    x[0].StreamId = 1;
    RdcuClXferSubmit(&x[0]);
    CHECK(FakeLeComplete(set[1], RDCUCL_OK, 64) && s[0].Calls == 1, "not acknowledged: runs on after a cancel");

    Prep(&x[0], set[2], buf, 64, &s[0]);
    x[0].StreamId = 2;
    RdcuClXferSubmit(&x[0]);
    CHECK(RdcuClStreamsClose(set, 3) == RDCUCL_OK && s[0].Calls == 1 && s[0].Status == RDCUCL_E_CANCELLED, "close ends transfers first");
    Prep(&x[0], set[2], buf, 64, &s[0]);
    CHECK(RdcuClXferSubmit(&x[0]) == RDCUCL_E_PARAM, "no transfer without a stream after a close (Windows 8's rule)");
    CHECK(RdcuClIfSelect(FakeLeDev(), 0, 1) == RDCUCL_OK, "select again");
    OpenUas(&cmd, set);
    Prep(&x[0], set[2], buf, 64, &s[0]);
    CHECK(RdcuClXferSubmit(&x[0]) == RDCUCL_OK, "ordinary again once opened afresh");
    RdcuClPipeCancel(set[2]);

    /* Flagged: the three meanings apart. */
    FakeLe.HcFlagged = TRUE;
    CHECK(RdcuClStreamsQuery(set, 3, &n, &f) == RDCUCL_OK && f == RDCUCL_STREAMS_HC_FLAGGED, "flag readable before an open");
    CHECK(RdcuClStreamsOpen(set, 3, 8, 0, &ans) == RDCUCL_OK, "open undeclared on a flagged controller");
    CHECK(ans.Flags == RDCUCL_STREAMS_HC_FLAGGED && ans.AckMask == 0, "flagged is not acknowledged");
    RdcuClStreamsClose(set, 3);
    OpenUas(&cmd, set);
    CHECK(RdcuClStreamsOpen(set, 3, 8, RDCUCL_STREAMS_CLIENT_RECOVERS, &ans) == RDCUCL_OK, "open declared");
    CHECK(ans.AckMask == 7, "every pipe acknowledged");
    Prep(&x[0], set[0], buf, 64, &s[0]);
    x[0].StreamId = 3;
    RdcuClXferSubmit(&x[0]);
    RdcuClPipeCancel(set[0]);
    Prep(&x[0], set[0], buf, 64, &s[0]);
    x[0].StreamId = 3;
    CHECK(RdcuClXferSubmit(&x[0]) == RDCUCL_OK, "a held pipe still accepts");
    CHECK(!FakeLeComplete(set[0], RDCUCL_OK, 64) && s[0].Calls == 0, "acknowledged and cancelled: held, runs nothing");
    CHECK(RdcuClPipeReset(set[0]) == RDCUCL_OK && s[0].Calls == 1 && s[0].Status == RDCUCL_E_CANCELLED, "the reset ends what was held");
    Prep(&x[0], set[0], buf, 64, &s[0]);
    x[0].StreamId = 3;
    RdcuClXferSubmit(&x[0]);
    CHECK(FakeLeComplete(set[0], RDCUCL_OK, 64) && s[0].Calls == 1, "runs again after the reset; streams stay open");

    /* One stream completed before an older transfer of another. */
    Prep(&x[0], set[1], buf, 64, &s[0]);
    x[0].StreamId = 2;
    RdcuClXferSubmit(&x[0]);
    Prep(&x[1], set[1], buf, 64, &s[1]);
    x[1].StreamId = 7;
    RdcuClXferSubmit(&x[1]);
    CHECK(FakeLeQueuedOn(set[1], 7) == &x[1] && FakeLeQueuedOn(set[1], 3) == NULL, "the oldest of one stream found");
    CHECK(!FakeLeCompleteStream(set[1], 3, RDCUCL_OK, 64), "nothing on that stream: nothing completed");
    CHECK(FakeLeCompleteStream(set[1], 7, RDCUCL_OK, 10) && s[1].Calls == 1 && s[0].Calls == 0, "stream 7 completed, stream 2 left");
    CHECK(s[1].Status == RDCUCL_E_SHORT, "a short IN without SHORT_OK, as FakeLeComplete");
    CHECK(FakeLeCompleteStream(set[1], 2, RDCUCL_OK, 64) && s[0].Calls == 1 && set[1]->Queued == 0, "then stream 2");

    FakeLeSetContext(FAKE_CTX_DEFERRED);
    CHECK(RdcuClStreamsQuery(set, 3, &n, &f) == RDCUCL_E_PARAM, "query refused in deferred context");
    CHECK(RdcuClStreamsClose(set, 3) == RDCUCL_E_PARAM, "close refused in deferred context");
    FakeLeSetContext(FAKE_CTX_WORK);
    CHECK(FakeLe.Violations == 2, "both counted");

    /* High speed: no streams. */
    FakeLeReset();
    FakeLe.Dev.Speed = RDCUCL_SPEED_HIGH;
    OpenUas(&cmd, set);
    CHECK(RdcuClStreamsQuery(set, 3, &n, &f) == RDCUCL_OK && n == 0, "no streams below SuperSpeed");
}

/* ---- Draft 0.2 ------------------------------------------------------- */

/* An open the test expects refused: its status, and no pipe handed back;
   a pipe a broken layer below hands back all the same is closed, so that
   the checks after it read the layer as it should be. */
static RDCUCL_STATUS RefusedOpen(ULONG ep, const RDCUCL_PIPE_CAPS *caps, int *handed)
{
    RDCUCL_PIPE *p = (RDCUCL_PIPE *)1;
    RDCUCL_STATUS st = RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + ep, caps, &p);

    *handed = p != NULL;
    if (st == RDCUCL_OK && p != NULL)
        RdcuClPipeClose(p);
    return st;
}

static RDCUCL_PIPE *IvPipe;
static RDCUCL_STATUS IvStatus;
static ULONG IvWanted;

static RDCUCL_STATUS iv_restore(PVOID context)
{
    RDCUCL_PIPE_CAPS caps = { 1, 8, 0, 0 };

    (void)context;
    caps.Interval = IvWanted;
    IvStatus = RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_INT_IN, &caps, &IvPipe);
    return IvStatus;
}

/* RDCUCL_PIPE_CAPS.Interval (draft 0.3). */
static void test_interval(void)
{
    static const ULONG speeds[4] = { RDCUCL_SPEED_LOW, RDCUCL_SPEED_FULL, RDCUCL_SPEED_HIGH, RDCUCL_SPEED_SUPER };
    RDCUCL_PIPE_CAPS caps = { 1, 8, 0, 0 };
    RDCUCL_PIPE *p = NULL;
    ULONG i, top;
    int h;

    for (i = 0; i < 4; i++) {
        FakeLeReset();
        FakeLe.IfMask = 7;
        FakeLe.Dev.Speed = speeds[i];
        top = i >= 2 ? 16 : 255;
        caps.Interval = 0;
        CHECK(RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_INT_IN, &caps, &p) == RDCUCL_OK && p->Interval == 4, "0: the descriptor's");
        RdcuClPipeClose(p);
        caps.Interval = 1;
        CHECK(RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_INT_IN, &caps, &p) == RDCUCL_OK && p->Interval == 1, "a value honoured");
        RdcuClPipeClose(p);
        caps.Interval = top;
        CHECK(RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_INT_IN, &caps, &p) == RDCUCL_OK && p->Interval == top, "the speed's largest");
        RdcuClPipeClose(p);
        caps.Interval = top + 1;
        CHECK(RefusedOpen(FAKE_EP_INT_IN, &caps, &h) == RDCUCL_E_PARAM && !h, "above it refused");
    }
    FakeLeReset();
    FakeLe.IfMask = 7;
    caps.Interval = 2;
    CHECK(RefusedOpen(FAKE_EP_BOT_IN, &caps, &h) == RDCUCL_E_PARAM && !h, "a bulk endpoint refused");
    RdcuClIfSelect(FakeLeDev(), 1, 1);
    caps.MaxPackets = 1;
    CHECK(RefusedOpen(FAKE_EP_ISO_IN, &caps, &h) == RDCUCL_E_PARAM && !h, "an isochronous endpoint refused");
    caps.MaxPackets = 0;
    FakeLe.NoBwInterval = 3;
    CHECK(RefusedOpen(FAKE_EP_INT_IN, &caps, &h) == RDCUCL_E_NOBW && !h, "no bandwidth for it");
    RdcuClIfSelect(FakeLeDev(), 2, 0);
    CHECK(RefusedOpen(FAKE_EP_INT_IN, &caps, &h) == RDCUCL_E_NOBW && !h, "nor on an alternate selected");
    caps.Interval = 0;
    CHECK(RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_INT_IN, &caps, &p) == RDCUCL_OK && p->Interval == 4, "opened again with 0");
    RdcuClPipeClose(p);
    caps.Interval = 2;
    FakeLe.NoInterval = TRUE;
    CHECK(RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_INT_IN, &caps, &p) == RDCUCL_OK && p->Interval == 4, "a layer with no route: the descriptor's");
    FakeLe.NoInterval = FALSE;
    FakeLe.NoBwInterval = 0;
    RdcuClPipeClose(p);
    /* Again after a device reset: stated again, not kept. */
    CHECK(RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_INT_IN, &caps, &p) == RDCUCL_OK && p->Interval == 2, "at 2");
    FakeLe.ResetRestore = iv_restore;
    IvWanted = 2;
    CHECK(RdcuClDevReset(FakeLeDev(), RDCUCL_RESET_PORT) == RDCUCL_OK && IvStatus == RDCUCL_OK && IvPipe->Interval == 2, "opened again at 2");
    IvWanted = 0;
    CHECK(RdcuClDevReset(FakeLeDev(), RDCUCL_RESET_PORT) == RDCUCL_OK && IvPipe->Interval == 4, "not kept from the open before");
}

/* RDCUCL_PIPE_CAPS: stated at the open, each bound refused, and the count
   a submit is held to. */
static void test_caps(void)
{
    RDCUCL_PIPE *p = NULL, *iso = NULL;
    RDCUCL_PIPE_CAPS caps = { 0, 0, 0, 0 };
    RDCUCL_XFER x[3];
    struct Seen s[3];
    RDCUCL_ISO_PACKET pk[5];
    UCHAR buf[1024];
    ULONG max = 0;
    int i, h;

    FakeLeReset();
    CHECK(RdcuClDevQuery(FakeLeDev(), RDCUCL_Q_MAX_TRANSFER, &max) == RDCUCL_OK, "largest transfer answered");
    CHECK(RefusedOpen(FAKE_EP_BOT_IN, NULL, &h) == RDCUCL_E_PARAM && !h, "open without caps refused");
    caps.Transfers = 0; caps.MaxLength = 512; caps.MaxPackets = 0;
    CHECK(RefusedOpen(FAKE_EP_BOT_IN, &caps, &h) == RDCUCL_E_PARAM && !h, "Transfers 0 refused");
    caps.Transfers = FAKE_PIPE_XFERS_MAX + 1;
    CHECK(RefusedOpen(FAKE_EP_BOT_IN, &caps, &h) == RDCUCL_E_PARAM && !h, "Transfers above what the layer can give refused");
    caps.Transfers = 2; caps.MaxLength = 0;
    CHECK(RefusedOpen(FAKE_EP_BOT_IN, &caps, &h) == RDCUCL_E_PARAM && !h, "MaxLength 0 refused");
    caps.MaxLength = max + 1;
    CHECK(RefusedOpen(FAKE_EP_BOT_IN, &caps, &h) == RDCUCL_E_PARAM && !h, "MaxLength above RDCUCL_Q_MAX_TRANSFER refused");
    caps.MaxLength = 512; caps.MaxPackets = 1;
    CHECK(RefusedOpen(FAKE_EP_BOT_IN, &caps, &h) == RDCUCL_E_PARAM && !h, "MaxPackets on a bulk pipe refused");
    caps.MaxPackets = 0;
    CHECK(RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_IN, &caps, &p) == RDCUCL_OK && p != NULL, "open with caps 2, 512");
    CHECK(p != NULL && p->Caps.Transfers == 2 && p->Caps.MaxLength == 512, "caps kept");

    /* Beyond Transfers: BUSY, no completion; a Length above MaxLength:
       PARAM. */
    for (i = 0; i < 3; i++)
        Prep(&x[i], p, buf, 512, &s[i]);
    CHECK(RdcuClXferSubmit(&x[0]) == RDCUCL_OK && RdcuClXferSubmit(&x[1]) == RDCUCL_OK, "two accepted");
    CHECK(RdcuClXferSubmit(&x[2]) == RDCUCL_E_BUSY && s[2].Calls == 0, "a third refused BUSY, no completion");
    FakeLeComplete(p, RDCUCL_OK, 512);
    CHECK(RdcuClXferSubmit(&x[2]) == RDCUCL_OK, "accepted once one completed");
    RdcuClPipeCancel(p);
    Prep(&x[0], p, buf, 513, &s[0]);
    CHECK(RdcuClXferSubmit(&x[0]) == RDCUCL_E_PARAM && s[0].Calls == 0, "Length above MaxLength refused PARAM");
    Prep(&x[0], p, buf, 512, &s[0]);
    CHECK(RdcuClXferSubmit(&x[0]) == RDCUCL_OK, "Length at MaxLength accepted");
    RdcuClPipeClose(p);

    /* A transfer stops counting when its Complete starts: at Transfers 1
       a completion that submits again is never refused BUSY. */
    caps.Transfers = 1; caps.MaxLength = 512; caps.MaxPackets = 0;
    RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_IN, &caps, &p);
    Prep(&x[0], p, buf, 512, &s[0]);
    Prep(&x[1], p, buf, 512, &s[1]);
    s[0].Resubmit = &x[1];
    RdcuClXferSubmit(&x[0]);
    CHECK(RdcuClXferSubmit(&x[1]) == RDCUCL_E_BUSY, "at Transfers 1 a second refused");
    FakeLeComplete(p, RDCUCL_OK, 512);
    CHECK(s[0].Calls == 1 && s[0].ResubmitStatus == RDCUCL_OK, "a completion's submit at Transfers 1 accepted");
    CHECK(FakeLeComplete(p, RDCUCL_OK, 512) && s[1].Calls == 1, "and completes");
    RdcuClPipeClose(p);

    /* Isochronous: MaxPackets 0 refused; PacketCount above it PARAM. */
    RdcuClIfSelect(FakeLeDev(), 1, 1);
    caps.Transfers = 2; caps.MaxLength = 1024; caps.MaxPackets = 0;
    CHECK(RefusedOpen(FAKE_EP_ISO_IN, &caps, &h) == RDCUCL_E_PARAM && !h, "isochronous with MaxPackets 0 refused");
    caps.MaxPackets = 4;
    CHECK(RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_ISO_IN, &caps, &iso) == RDCUCL_OK, "isochronous with MaxPackets 4");
    for (i = 0; i < 5; i++) {
        pk[i].Offset = (ULONG)i * 200;
        pk[i].Length = 200;
    }
    Prep(&x[0], iso, buf, 1000, &s[0]);
    x[0].Packets = pk;
    x[0].PacketCount = 5;
    x[0].Flags = RDCUCL_XF_ISO_ASAP;
    CHECK(RdcuClXferSubmit(&x[0]) == RDCUCL_E_PARAM && s[0].Calls == 0, "PacketCount above MaxPackets refused PARAM");
    x[0].PacketCount = 4;
    x[0].Length = 800;
    CHECK(RdcuClXferSubmit(&x[0]) == RDCUCL_OK, "PacketCount at MaxPackets accepted");
    RdcuClPipeClose(iso);
    CHECK(FakeLe.Violations == 0, "no violation");
}

/* RDCUCL_E_NOBW from RdcuClPipeOpen: a periodic endpoint of an alternate
   the core never selected. */
static void test_nobw_open(void)
{
    RDCUCL_PIPE *p = NULL;
    RDCUCL_PIPE_CAPS caps = { 0, 0, 0, 0 };

    FakeLeReset();
    FakeLe.IfMask = 7;
    caps.Transfers = 1; caps.MaxLength = 8; caps.MaxPackets = 0;
    FakeLe.NoBwOpen = 0x86;
    p = (RDCUCL_PIPE *)1;
    CHECK(RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_INT_IN, &caps, &p) == RDCUCL_E_NOBW && p == NULL, "interrupt endpoint of the attach alternate: NOBW");
    FakeLe.NoBwOpen = 0x81;
    CHECK(RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_IN, &BulkCaps, &p) == RDCUCL_OK, "a bulk endpoint never NOBW");
    FakeLe.NoBwOpen = 0x86;
    CHECK(RdcuClIfSelect(FakeLeDev(), 2, 0) == RDCUCL_OK, "the interface selected by the core");
    CHECK(RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_INT_IN, &caps, &p) == RDCUCL_OK, "then its endpoint opens");
    CHECK(FakeLe.Violations == 0, "no violation");
}

/* RDCUCL_Q_MAX_CONTROL and RdcuClDevControl's limits: refused with
   nothing sent. */
static void test_max_control(void)
{
    static UCHAR big[4096];
    UCHAR get[8] = { 0x80, 6, 0, 2, 0, 0, 0x01, 0x08 };     /* wLength 2049 */
    UCHAR zero[8];
    ULONG v = 0, n = 7;

    FakeLeReset();
    memset(zero, 0, sizeof(zero));
    FakeLeSetContext(FAKE_CTX_DEFERRED);
    CHECK(RdcuClDevQuery(FakeLeDev(), RDCUCL_Q_MAX_CONTROL, &v) == RDCUCL_OK && v == 2048, "largest data stage answered, in deferred context");
    FakeLeSetContext(FAKE_CTX_WORK);
    CHECK(RdcuClDevControl(FakeLeDev(), get, big, sizeof(big), 1000, &n) == RDCUCL_E_PARAM, "wLength above RDCUCL_Q_MAX_CONTROL refused");
    CHECK(FakeLe.Controls == 0 && memcmp(FakeLe.LastSetup, zero, 8) == 0 && n == 0, "nothing sent");
    get[6] = 0x00;  /* wLength 2048 */
    CHECK(RdcuClDevControl(FakeLeDev(), get, big, sizeof(big), 1000, &n) == RDCUCL_OK && FakeLe.Controls == 1, "wLength at the limit sent");
    FakeLe.MaxControl = 64;
    get[6] = 65; get[7] = 0;
    CHECK(RdcuClDevQuery(FakeLeDev(), RDCUCL_Q_MAX_CONTROL, &v) == RDCUCL_OK && v == 64, "a smaller limit answered");
    CHECK(RdcuClDevControl(FakeLeDev(), get, big, sizeof(big), 1000, &n) == RDCUCL_E_PARAM && FakeLe.Controls == 1, "above the smaller limit refused, nothing sent");
    get[6] = 18;
    CHECK(RdcuClDevControl(FakeLeDev(), get, big, sizeof(big), 0, &n) == RDCUCL_E_PARAM && FakeLe.Controls == 1, "a timeout of 0 refused, nothing sent");
    CHECK(FakeLe.Now == 0, "and no time taken");
    FakeLe.MaxControl = 0;
    CHECK(RdcuClDevQuery(FakeLeDev(), RDCUCL_Q_MAX_CONTROL, &v) == RDCUCL_E_NOT_SUPPLIED, "a layer with no limit does not supply it");
    CHECK(FakeLe.Violations == 0, "no violation");
}

/* The interfaces given as a set (RDCUCL_DEV_INFO.InterfaceMask). */
static void test_interface_set(void)
{
    RDCUCL_DEV_INFO info;
    RDCUCL_PIPE *p = NULL;
    RDCUCL_PIPE_CAPS caps = { 0, 0, 0, 0 };
    int i, rest = 0;

    FakeLeReset();
    RdcuClDevInfo(FakeLeDev(), &info);
    CHECK(info.InterfaceMask[0] == 3 && info.FirstInterface == 0 && info.InterfaceCount == 2, "the default set, interfaces 0 and 1");

    /* A set with a gap: 0 and 2, another core's 1 between them. */
    FakeLe.IfMask = 5;
    FakeLeSetContext(FAKE_CTX_DEFERRED);
    CHECK(RdcuClDevInfo(FakeLeDev(), &info) == RDCUCL_OK, "dev_info in deferred context");
    FakeLeSetContext(FAKE_CTX_WORK);
    for (i = 1; i < 8; i++)
        rest |= info.InterfaceMask[i] != 0;
    CHECK(info.InterfaceMask[0] == 5 && rest == 0, "the mask: bits 0 and 2");
    CHECK(info.FirstInterface == 0 && info.InterfaceCount == 2, "first the lowest, count the members");
    CHECK(RdcuClIfSelect(FakeLeDev(), 1, 1) == RDCUCL_E_PARAM, "select of the interface between refused");
    CHECK(FakeLe.Dev.Alt[1] == 0, "and left alone");
    CHECK(RdcuClIfSelect(FakeLeDev(), 2, 0) == RDCUCL_OK, "select of a member");

    /* 1 and 2: the lowest is not 0. */
    FakeLe.IfMask = 6;
    RdcuClDevInfo(FakeLeDev(), &info);
    CHECK(info.InterfaceMask[0] == 6 && info.FirstInterface == 1 && info.InterfaceCount == 2, "first interface 1");
    CHECK(RdcuClIfSelect(FakeLeDev(), 0, 1) == RDCUCL_E_PARAM, "select outside the set refused");
    CHECK(RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_IN, &BulkCaps, &p) == RDCUCL_E_PARAM && p == NULL, "open on an interface outside the set refused");
    caps.Transfers = 1; caps.MaxLength = 8; caps.MaxPackets = 0;
    CHECK(RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_INT_IN, &caps, &p) == RDCUCL_OK, "open on a member");
    CHECK(FakeLe.Violations == 0, "no violation");
}

/* A reset entry's record of what it was allowed. */
struct ResetSeen {
    RDCUCL_PIPE    *Pipe;           /* the function's pipe, BOT IN */
    RDCUCL_XFER    *Xfer;           /* a transfer the entries try */
    struct Seen    *XferSeen;
    int             Begins, Restores, Ends;
    ULONG           BeginPhase, RestorePhase, EndPhase;
    int             BeginAllMarked;
    int             BeginClosed;    /* the handle invalid after its close */
    RDCUCL_STATUS   BeginSubmit, BeginSelect, BeginOpen, BeginControl, BeginReset;
    RDCUCL_STATUS   BeginPipeReset, BeginNested, BeginInfo, BeginQuery, BeginCancel, BeginClose;
    RDCUCL_STATUS   RestoreSelect, RestoreOpen, RestoreControl, RestoreStreams, RestoreQuery;
    RDCUCL_STATUS   RestoreSubmit, RestoreCancel, RestoreClose, RestorePipeReset, RestoreNested;
    RDCUCL_STATUS   RestoreResult;  /* what the restore answers */
    RDCUCL_STATUS   EndResult, EndSubmit, EndNested;
    RDCUCL_PIPE    *Restored[4];    /* the UAS pipes the restore opened */
};

static UCHAR reset_buf[64];

static void TBegin(PVOID context)
{
    struct ResetSeen *r = (struct ResetSeen *)context;
    UCHAR get[8] = { 0x80, 0, 0, 0, 0, 0, 2, 0 };
    RDCUCL_DEV_INFO info;
    RDCUCL_PIPE *p = NULL;
    ULONG v, n, i;

    r->Begins++;
    r->BeginPhase = FakeLe.ResetPhase;
    r->BeginAllMarked = 1;
    for (i = 0; i < FAKE_PIPES; i++)
        if (FakeLe.Pipes[i].InUse && !FakeLe.Pipes[i].Draining)
            r->BeginAllMarked = 0;
    Prep(r->Xfer, r->Pipe, reset_buf, 64, r->XferSeen);
    r->BeginSubmit = RdcuClXferSubmit(r->Xfer);
    r->BeginSelect = RdcuClIfSelect(FakeLeDev(), 0, 1);
    r->BeginOpen = RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_OUT, &BulkCaps, &p);
    r->BeginControl = RdcuClDevControl(FakeLeDev(), get, reset_buf, 2, 100, &n);
    r->BeginPipeReset = RdcuClPipeReset(r->Pipe);
    r->BeginNested = RdcuClDevReset(FakeLeDev(), RDCUCL_RESET_PORT);
    r->BeginInfo = RdcuClDevInfo(FakeLeDev(), &info);
    r->BeginQuery = RdcuClDevQuery(FakeLeDev(), RDCUCL_Q_MAX_TRANSFER, &v);
    r->BeginCancel = RdcuClPipeCancel(r->Pipe);
    r->BeginClose = RdcuClPipeClose(r->Pipe);
    r->BeginClosed = !r->Pipe->InUse;
}

static RDCUCL_STATUS TRestore(PVOID context)
{
    struct ResetSeen *r = (struct ResetSeen *)context;
    UCHAR get[8] = { 0x80, 0, 0, 0, 0, 0, 2, 0 };
    RDCUCL_STREAMS ans;
    ULONG n, f;

    r->Restores++;
    r->RestorePhase = FakeLe.ResetPhase;
    r->RestoreSelect = RdcuClIfSelect(FakeLeDev(), 0, 1);
    r->RestoreOpen = RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_UAS_CMD, &BulkCaps, &r->Restored[0]);
    RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_UAS_STATUS, &BulkCaps, &r->Restored[1]);
    RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_UAS_IN, &BulkCaps, &r->Restored[2]);
    RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_UAS_OUT, &BulkCaps, &r->Restored[3]);
    r->RestoreControl = RdcuClDevControl(FakeLeDev(), get, reset_buf, 2, 100, &n);
    r->RestoreQuery = RdcuClStreamsQuery(&r->Restored[1], 3, &n, &f);
    r->RestoreStreams = RdcuClStreamsOpen(&r->Restored[1], 3, 4, 0, &ans);
    Prep(r->Xfer, r->Restored[0], reset_buf, 64, r->XferSeen);
    r->RestoreSubmit = RdcuClXferSubmit(r->Xfer);
    r->RestoreCancel = RdcuClPipeCancel(r->Restored[0]);
    r->RestoreClose = RdcuClPipeClose(r->Restored[0]);
    r->RestorePipeReset = RdcuClPipeReset(r->Restored[0]);
    r->RestoreNested = RdcuClDevReset(FakeLeDev(), RDCUCL_RESET_PORT);
    return r->RestoreResult;
}

static void TEnd(PVOID context, RDCUCL_STATUS result)
{
    struct ResetSeen *r = (struct ResetSeen *)context;

    r->Ends++;
    r->EndPhase = FakeLe.ResetPhase;
    r->EndResult = result;
    r->EndNested = RdcuClDevReset(FakeLeDev(), RDCUCL_RESET_PORT);
    r->EndSubmit = RDCUCL_E_FAILED;
    if (result == RDCUCL_OK) {
        Prep(r->Xfer, r->Restored[0], reset_buf, 64, r->XferSeen);
        r->EndSubmit = RdcuClXferSubmit(r->Xfer);
    }
}

static void SetEntries(struct ResetSeen *r)
{
    FakeLe.ResetBegin = TBegin;
    FakeLe.ResetRestore = TRestore;
    FakeLe.ResetEnd = TEnd;
    FakeLe.ResetContext = r;
}

/* The device reset's three steps (rdcuclle.h, RdcuClDevReset). */
static void test_dev_reset_steps(void)
{
    struct ResetSeen r;
    RDCUCL_PIPE *in = NULL;
    RDCUCL_XFER x, y;
    struct Seen sx, sy;
    UCHAR buf[64];

    FakeLeReset();
    memset(&r, 0, sizeof(r));
    RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_IN, &BulkCaps, &in);
    Prep(&x, in, buf, 64, &sx);
    RdcuClXferSubmit(&x);
    r.Pipe = in;
    r.Xfer = &y;
    r.XferSeen = &sy;
    SetEntries(&r);
    CHECK(RdcuClDevReset(FakeLeDev(), RDCUCL_RESET_PORT) == RDCUCL_OK, "the reset in three steps");
    CHECK(r.Begins == 1 && r.Restores == 1 && r.Ends == 1, "each entry once");
    CHECK(r.BeginPhase == FAKE_RESET_BEGIN && r.RestorePhase == FAKE_RESET_RESTORE && r.EndPhase == FAKE_RESET_END, "in their order");
    CHECK(r.BeginAllMarked, "step 1: every pipe marked before the entry runs");
    CHECK(r.BeginSubmit == RDCUCL_E_REFUSED, "step 1: a submit refused");
    CHECK(r.BeginSelect == RDCUCL_E_BUSY && r.BeginOpen == RDCUCL_E_BUSY && r.BeginControl == RDCUCL_E_BUSY, "step 1: select, open, control BUSY");
    CHECK(r.BeginPipeReset == RDCUCL_E_BUSY && r.BeginNested == RDCUCL_E_BUSY, "step 1: pipe reset and a nested reset BUSY");
    CHECK(r.BeginInfo == RDCUCL_OK && r.BeginQuery == RDCUCL_OK, "step 1: the operations that only read pass");
    CHECK(r.BeginCancel == RDCUCL_OK && sx.Calls == 1 && sx.Status == RDCUCL_E_CANCELLED, "step 1: the function's own cancel passes and drains");
    CHECK(r.BeginClose == RDCUCL_OK && r.BeginClosed, "step 1: its own close passes");
    CHECK(r.RestoreSelect == RDCUCL_OK && r.RestoreOpen == RDCUCL_OK && r.RestoreControl == RDCUCL_OK, "step 2: select, open, control pass");
    CHECK(r.RestoreStreams == RDCUCL_OK && r.RestoreQuery == RDCUCL_OK, "step 2: the streams open and query pass");
    CHECK(r.RestoreSubmit == RDCUCL_E_REFUSED, "step 2: transfers refused");
    CHECK(r.RestoreCancel == RDCUCL_E_BUSY && r.RestoreClose == RDCUCL_E_BUSY && r.RestorePipeReset == RDCUCL_E_BUSY, "step 2: cancel, close, pipe reset BUSY");
    CHECK(r.RestoreNested == RDCUCL_E_BUSY && r.EndNested == RDCUCL_E_BUSY, "a reset from a reset entry BUSY");
    CHECK(r.EndResult == RDCUCL_OK && r.EndSubmit == RDCUCL_OK, "step 3: told OK, transfers admitted");
    CHECK(sy.Calls == 0 && r.Restored[0] != NULL && r.Restored[0]->InUse && FakeLe.Dev.Alt[0] == 1, "the restored pipe runs");
    CHECK(FakeLe.DevResets == 1 && FakeLe.ResetPhase == FAKE_RESET_NONE, "the port reset once, the gate gone");
    CHECK(FakeLeComplete(r.Restored[0], RDCUCL_OK, 64) && sy.Calls == 1, "the end's transfer completes");

    /* A restore that fails: the result, the end told it. */
    FakeLeReset();
    memset(&r, 0, sizeof(r));
    RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_IN, &BulkCaps, &in);
    r.Pipe = in;
    r.Xfer = &y;
    r.XferSeen = &sy;
    r.RestoreResult = RDCUCL_E_IO;
    SetEntries(&r);
    CHECK(RdcuClDevReset(FakeLeDev(), RDCUCL_RESET_PORT) == RDCUCL_E_IO, "a failed restore fails the reset");
    CHECK(r.Ends == 1 && r.EndResult == RDCUCL_E_IO, "the end told the failure");

    /* The device gone at the port reset: no restore, GONE. */
    FakeLeReset();
    memset(&r, 0, sizeof(r));
    RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_IN, &BulkCaps, &in);
    r.Pipe = in;
    r.Xfer = &y;
    r.XferSeen = &sy;
    SetEntries(&r);
    FakeLe.PortResetStatus = RDCUCL_E_GONE;
    CHECK(RdcuClDevReset(FakeLeDev(), RDCUCL_RESET_PORT) == RDCUCL_E_GONE && FakeLe.Dev.Gone, "the device left: GONE");
    CHECK(r.Begins == 1 && r.Restores == 0 && r.Ends == 1 && r.EndResult == RDCUCL_E_GONE, "no restore after a failure, the end told it");
    CHECK(FakeLe.Violations == 0, "no violation");
}

/* Kept transfers: completed once RDCUCL_E_KEPT, the drains answering it,
   the pipe refusing transfers until closed. */
static RDCUCL_STATUS kept_end_result;
static void KeptEnd(PVOID context, RDCUCL_STATUS result)
{
    (void)context;
    kept_end_result = result;
}

static void test_kept(void)
{
    RDCUCL_PIPE *in = NULL, *cmd = NULL, *set[3];
    RDCUCL_STREAMS ans;
    RDCUCL_XFER x[2];
    struct Seen s[2];
    UCHAR buf[64];
    ULONG resets;

    /* Close. */
    FakeLeReset();
    RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_IN, &BulkCaps, &in);
    Prep(&x[0], in, buf, 64, &s[0]);
    Prep(&x[1], in, buf, 64, &s[1]);
    RdcuClXferSubmit(&x[0]);
    RdcuClXferSubmit(&x[1]);
    CHECK(FakeLeKeep(in), "a transfer the layer below cannot end");
    CHECK(!FakeLeComplete(in, RDCUCL_OK, 64) && s[0].Calls == 0, "it never completes by itself");
    CHECK(RdcuClPipeClose(in) == RDCUCL_E_KEPT, "close answers KEPT");
    CHECK(s[0].Calls == 1 && s[0].Status == RDCUCL_E_KEPT && s[0].Actual == 0 && s[0].BadContext == 0, "completed once KEPT, Actual 0, deferred");
    CHECK(s[1].Calls == 1 && s[1].Status == RDCUCL_E_CANCELLED, "the other cancelled");
    CHECK(!in->InUse, "the handle invalid all the same");

    /* Cancel, then the pipe refuses until closed; reset sends nothing. */
    RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_IN, &BulkCaps, &in);
    Prep(&x[0], in, buf, 64, &s[0]);
    RdcuClXferSubmit(&x[0]);
    FakeLeKeep(in);
    CHECK(RdcuClPipeCancel(in) == RDCUCL_E_KEPT && s[0].Status == RDCUCL_E_KEPT, "cancel answers KEPT");
    Prep(&x[1], in, buf, 64, &s[1]);
    CHECK(RdcuClXferSubmit(&x[1]) == RDCUCL_E_REFUSED && s[1].Calls == 0, "a pipe with a kept transfer refuses, no completion");
    CHECK(RdcuClPipeCancel(in) == RDCUCL_E_KEPT, "a later cancel answers KEPT");
    resets = FakeLe.PipeResets;
    CHECK(RdcuClPipeReset(in) == RDCUCL_E_KEPT && FakeLe.PipeResets == resets, "pipe reset answers KEPT, nothing sent");
    CHECK(RdcuClXferSubmit(&x[1]) == RDCUCL_E_REFUSED, "still refused after the reset");
    CHECK(RdcuClPipeClose(in) == RDCUCL_E_KEPT && s[0].Calls == 1, "close answers KEPT; the kept transfer not completed again");
    RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_IN, &BulkCaps, &in);
    Prep(&x[1], in, buf, 64, &s[1]);
    CHECK(RdcuClXferSubmit(&x[1]) == RDCUCL_OK, "opened afresh, the endpoint takes transfers");
    CHECK(RdcuClPipeClose(in) == RDCUCL_OK, "and closes OK");

    /* Select: the interface stays at its alternate, its pipes closed. */
    RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_IN, &BulkCaps, &in);
    Prep(&x[0], in, buf, 64, &s[0]);
    RdcuClXferSubmit(&x[0]);
    FakeLeKeep(in);
    CHECK(RdcuClIfSelect(FakeLeDev(), 0, 1) == RDCUCL_E_KEPT, "select answers KEPT");
    CHECK(FakeLe.Dev.Alt[0] == 0 && !in->InUse && s[0].Status == RDCUCL_E_KEPT, "alternate kept, pipe closed");

    /* Device reset: the port not reset, the end told KEPT. */
    FakeLeReset();
    RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_IN, &BulkCaps, &in);
    Prep(&x[0], in, buf, 64, &s[0]);
    RdcuClXferSubmit(&x[0]);
    FakeLeKeep(in);
    FakeLe.ResetEnd = KeptEnd;
    kept_end_result = RDCUCL_OK;
    resets = FakeLe.DevResets;
    CHECK(RdcuClDevReset(FakeLeDev(), RDCUCL_RESET_PORT) == RDCUCL_E_KEPT, "device reset answers KEPT");
    CHECK(FakeLe.DevResets == resets && kept_end_result == RDCUCL_E_KEPT, "the port not reset, the end told KEPT");
    CHECK(s[0].Calls == 1 && s[0].Status == RDCUCL_E_KEPT && !in->InUse, "completed KEPT, pipes closed");
    FakeLe.ResetEnd = NULL;

    /* Stream close. */
    FakeLeReset();
    OpenUasPipes(&cmd, set);
    RdcuClStreamsOpen(set, 3, 4, 0, &ans);
    Prep(&x[0], set[1], buf, 64, &s[0]);
    x[0].StreamId = 2;
    RdcuClXferSubmit(&x[0]);
    FakeLeKeep(set[1]);
    CHECK(RdcuClStreamsClose(set, 3) == RDCUCL_E_KEPT && s[0].Status == RDCUCL_E_KEPT, "stream close answers KEPT");

    /* A cancel's work that finds the target kept completes it KEPT. */
    FakeLeReset();
    RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_IN, &BulkCaps, &in);
    Prep(&x[0], in, buf, 64, &s[0]);
    RdcuClXferSubmit(&x[0]);
    FakeLeKeep(in);
    RdcuClXferCancel(&x[0]);
    FakeLeCancelWork();
    CHECK(s[0].Calls == 1 && s[0].Status == RDCUCL_E_KEPT, "a cancelled transfer that is kept completes KEPT");
    Prep(&x[1], in, buf, 64, &s[1]);
    CHECK(RdcuClXferSubmit(&x[1]) == RDCUCL_E_REFUSED, "and the pipe refuses");
    CHECK(FakeLe.Violations == 0, "no violation");
}

/* RdcuClXferCancel, the request form (record 0012, section 4.4). */
static void test_xfer_cancel(void)
{
    RDCUCL_PIPE *in = NULL, *out = NULL, *cmd = NULL, *set[3];
    RDCUCL_PIPE_CAPS caps = { 0, 0, 0, 0 };
    RDCUCL_STREAMS ans;
    RDCUCL_XFER x[4], y;
    struct Seen s[4], sy;
    UCHAR buf[64];
    int i;

    /* The request: nothing completed inside it; the work ends it. */
    FakeLeReset();
    RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_IN, &BulkCaps, &in);
    RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_OUT, &BulkCaps, &out);
    Prep(&x[0], in, buf, 64, &s[0]);
    RdcuClXferSubmit(&x[0]);
    RdcuClXferCancel(&x[0]);
    CHECK(s[0].Calls == 0 && FakeLeCancelsPending() == 1, "the cancel completes nothing inside the call; recorded");
    CHECK(FakeLeCancelWork() == 1, "its work runs");
    CHECK(s[0].Calls == 1 && s[0].Status == RDCUCL_E_CANCELLED && s[0].BadContext == 0 && s[0].InCancel == 0, "completed once, cancelled, deferred, not inside the call");
    CHECK(FakeLeCancelsPending() == 0, "the record dropped");

    /* Not the layer below's: never submitted, refused, ended. */
    Prep(&x[1], in, buf, 64, &s[1]);
    RdcuClXferCancel(&x[1]);
    CHECK(FakeLeCancelsPending() == 0, "a transfer never submitted: nothing");
    FakeLe.RefuseNext = RDCUCL_E_NOMEM;
    RdcuClXferSubmit(&x[1]);
    RdcuClXferCancel(&x[1]);
    CHECK(FakeLeCancelsPending() == 0 && s[1].Calls == 0, "a refused submit: nothing");
    RdcuClXferCancel(&x[0]);
    CHECK(FakeLeCancelsPending() == 0 && s[0].Calls == 1, "a transfer whose Complete ran: nothing");
    CHECK(RdcuClXferSubmit(&x[1]) == RDCUCL_OK && in->Queued == 1, "the route's gate open: a submit queued");
    FakeLeComplete(in, RDCUCL_OK, 64);

    /* A second cancel of the same submission. */
    Prep(&x[0], in, buf, 64, &s[0]);
    RdcuClXferSubmit(&x[0]);
    RdcuClXferCancel(&x[0]);
    RdcuClXferCancel(&x[0]);
    CHECK(FakeLeCancelsPending() == 1, "one record for the route");
    FakeLeCancelWork();
    CHECK(s[0].Calls == 1, "completed once");

    /* Forbidden: the lock held; a context that is neither. */
    Prep(&x[0], in, buf, 64, &s[0]);
    RdcuClXferSubmit(&x[0]);
    FakeLe.LockHeld = TRUE;
    RdcuClXferCancel(&x[0]);
    FakeLe.LockHeld = FALSE;
    CHECK(FakeLe.Violations == 1 && FakeLeCancelsPending() == 0, "refused with the lock held, counted, nothing done");
    FakeLeSetContext(0);
    RdcuClXferCancel(&x[0]);
    FakeLeSetContext(FAKE_CTX_WORK);
    CHECK(FakeLe.Violations == 2 && FakeLeCancelsPending() == 0, "refused outside deferred and work, counted");
    FakeLe.Violations = 0;

    /* From a completion: in deferred context, ended by the work, never
       inside the completion's own run. */
    Prep(&y, out, buf, 64, &sy);
    RdcuClXferSubmit(&y);
    sy.Cancel = &x[0];
    FakeLeComplete(out, RDCUCL_OK, 64);
    CHECK(sy.Calls == 1 && s[0].Calls == 0 && FakeLeCancelsPending() == 1, "a cancel from a completion recorded, nothing completed");
    FakeLeCancelWork();
    CHECK(s[0].Calls == 1 && s[0].Status == RDCUCL_E_CANCELLED && FakeLe.Violations == 0, "then cancelled by the work");

    /* A resubmitting completion during a cancel: held at the gate, never
       ended by that cancel, run after. */
    Prep(&x[0], in, buf, 64, &s[0]);
    RdcuClXferSubmit(&x[0]);
    s[0].Resubmit = &x[0];
    RdcuClXferCancel(&x[0]);
    FakeLeCancelWork();
    CHECK(s[0].Calls == 1 && s[0].Status == RDCUCL_E_CANCELLED && s[0].ResubmitStatus == RDCUCL_OK, "cancelled; its resubmit accepted");
    CHECK(FakeLeCancelsPending() == 0 && in->Queued == 1, "the resubmission runs after the cancel");
    CHECK(FakeLeComplete(in, RDCUCL_OK, 64) && s[0].Calls == 2 && s[0].Status == RDCUCL_OK, "and completes on its own");

    /* A transfer submitted while the gate is closed is held, not queued;
       a cancel of it takes it out and the work ends it. */
    Prep(&x[0], in, buf, 64, &s[0]);
    Prep(&x[1], in, buf, 64, &s[1]);
    RdcuClXferSubmit(&x[0]);
    RdcuClXferCancel(&x[0]);
    CHECK(RdcuClXferSubmit(&x[1]) == RDCUCL_OK && FakeLeGateHeld(in) == 1, "a submit after the request held at the gate");
    RdcuClXferCancel(&x[1]);
    CHECK(FakeLeGateHeld(in) == 0 && s[1].Calls == 0, "a cancel of a held transfer takes it out, completing nothing");
    FakeLeCancelWork();
    CHECK(s[0].Status == RDCUCL_E_CANCELLED && s[1].Calls == 1 && s[1].Status == RDCUCL_E_CANCELLED, "both ended by the work");
    CHECK(in->Queued == 0, "nothing left");

    /* The gate opens in the order accepted. */
    Prep(&y, in, buf, 64, &sy);
    RdcuClXferSubmit(&y);
    RdcuClXferCancel(&y);
    for (i = 0; i < 3; i++) {
        Prep(&x[i], in, buf, 64, &s[i]);
        RdcuClXferSubmit(&x[i]);
    }
    CHECK(FakeLeGateHeld(in) == 3 && in->Queued == 1, "three held, none queued before the work");
    FakeLeCancelWork();
    for (i = 0; i < 3; i++)
        FakeLeComplete(in, RDCUCL_OK, 64);
    CHECK(s[0].Calls == 1 && s[1].Calls == 1 && s[2].Calls == 1, "each ran once after the work");
    CHECK(s[0].Order < s[1].Order && s[1].Order < s[2].Order && s[0].Status == RDCUCL_OK, "in the order accepted");

    /* Held at the gate, they count against Transfers. */
    caps.Transfers = 2; caps.MaxLength = 64; caps.MaxPackets = 0;
    RdcuClPipeClose(in);
    RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_IN, &caps, &in);
    Prep(&x[0], in, buf, 64, &s[0]);
    Prep(&x[1], in, buf, 64, &s[1]);
    Prep(&x[2], in, buf, 64, &s[2]);
    RdcuClXferSubmit(&x[0]);
    RdcuClXferCancel(&x[0]);
    RdcuClXferSubmit(&x[1]);
    CHECK(RdcuClXferSubmit(&x[2]) == RDCUCL_E_BUSY, "a held transfer counts against Transfers");
    FakeLeCancelWork();
    RdcuClPipeClose(in);
    RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_IN, &BulkCaps, &in);

    /* Not collateral: only the transfer named. */
    for (i = 0; i < 3; i++) {
        Prep(&x[i], in, buf, 64, &s[i]);
        RdcuClXferSubmit(&x[i]);
    }
    RdcuClXferCancel(&x[1]);
    FakeLeCancelWork();
    CHECK(s[1].Status == RDCUCL_E_CANCELLED && s[0].Calls == 0 && s[2].Calls == 0, "only the transfer named");
    RdcuClPipeCancel(in);

    /* Collateral, without streams: every transfer accepted on the pipe
       before the call, queued ahead of the one named or behind it, may
       end; never one submitted after the call. */
    FakeLe.CancelCollateral = TRUE;
    for (i = 0; i < 3; i++) {
        Prep(&x[i], in, buf, 64, &s[i]);
        RdcuClXferSubmit(&x[i]);
    }
    RdcuClXferCancel(&x[1]);
    Prep(&x[3], in, buf, 64, &s[3]);
    CHECK(RdcuClXferSubmit(&x[3]) == RDCUCL_OK && FakeLeGateHeld(in) == 1, "a submit after the call: accepted, held at the gate");
    FakeLeCancelWork();
    CHECK(s[0].Status == RDCUCL_E_CANCELLED && s[1].Status == RDCUCL_E_CANCELLED &&
          s[2].Status == RDCUCL_E_CANCELLED, "collateral: every transfer accepted before the call ended");
    CHECK(s[3].Calls == 0 && FakeLeComplete(in, RDCUCL_OK, 64) && s[3].Status == RDCUCL_OK, "never one submitted after the call");
    FakeLe.CancelCollateral = FALSE;

    /* Streams: the route is the stream. A target that completes before
       the work, its storage submitted again to the same stream: held at
       the gate, not ended, run after. */
    FakeLeReset();
    OpenUasPipes(&cmd, set);
    RdcuClStreamsOpen(set, 3, 8, 0, &ans);
    Prep(&x[0], set[1], buf, 64, &s[0]);
    x[0].StreamId = 1;
    RdcuClXferSubmit(&x[0]);
    RdcuClXferCancel(&x[0]);
    s[0].Resubmit = &x[0];
    CHECK(FakeLeComplete(set[1], RDCUCL_OK, 64) && s[0].Calls == 1 && s[0].Status == RDCUCL_OK, "the target ended first, its own status");
    CHECK(s[0].ResubmitStatus == RDCUCL_OK && FakeLeGateHeld(set[1]) == 1, "the same storage submitted again: accepted, held at the gate");
    CHECK(!FakeLeComplete(set[1], RDCUCL_OK, 64) && s[0].Calls == 1, "not on the route while the gate is closed");
    CHECK(FakeLeCancelWork() == 1 && s[0].Calls == 1, "the work ends nothing: the new submission is not the target");
    CHECK(FakeLeComplete(set[1], RDCUCL_OK, 64) && s[0].Calls == 2 && s[0].Status == RDCUCL_OK, "it runs after");

    /* The same storage submitted again to another stream: not the
       target, never ended by the cancel. */
    Prep(&x[0], set[1], buf, 64, &s[0]);
    x[0].StreamId = 1;
    RdcuClXferSubmit(&x[0]);
    RdcuClXferCancel(&x[0]);
    FakeLeComplete(set[1], RDCUCL_OK, 64);
    x[0].StreamId = 2;
    CHECK(RdcuClXferSubmit(&x[0]) == RDCUCL_OK && FakeLeGateHeld(set[1]) == 0, "on another stream: no gate there");
    FakeLeCancelWork();
    CHECK(s[0].Calls == 1, "the cancel ended nothing on the other stream");
    CHECK(FakeLeComplete(set[1], RDCUCL_OK, 64) && s[0].Calls == 2 && s[0].Status == RDCUCL_OK, "it completes on its own");

    /* Collateral on streams: the stream's transfers accepted before the
       call only; never another stream's, never one submitted after. */
    FakeLe.CancelCollateral = TRUE;
    for (i = 0; i < 4; i++) {
        Prep(&x[i], set[2], buf, 64, &s[i]);
        x[i].StreamId = i == 1 ? 2 : 1;
        if (i < 3)
            RdcuClXferSubmit(&x[i]);
    }
    RdcuClXferCancel(&x[2]);
    CHECK(RdcuClXferSubmit(&x[3]) == RDCUCL_OK && FakeLeGateHeld(set[2]) == 1, "stream 1 after the call: held at its gate");
    FakeLeCancelWork();
    CHECK(s[0].Status == RDCUCL_E_CANCELLED && s[2].Status == RDCUCL_E_CANCELLED, "collateral: the earlier one of the stream ended");
    CHECK(s[1].Calls == 0 && s[3].Calls == 0, "never another stream's, never a later one");
    FakeLeComplete(set[2], RDCUCL_OK, 64);
    FakeLeComplete(set[2], RDCUCL_OK, 64);
    CHECK(s[1].Status == RDCUCL_OK && s[3].Status == RDCUCL_OK, "both run on");
    FakeLe.CancelCollateral = FALSE;

    /* Not acknowledged: the pipe runs on after the cancel. */
    Prep(&x[0], set[0], buf, 64, &s[0]);
    Prep(&x[1], set[0], buf, 64, &s[1]);
    x[0].StreamId = 3;
    x[1].StreamId = 4;
    RdcuClXferSubmit(&x[0]);
    RdcuClXferSubmit(&x[1]);
    RdcuClXferCancel(&x[0]);
    FakeLeCancelWork();
    CHECK(!set[0]->Held && FakeLeComplete(set[0], RDCUCL_OK, 64) && s[1].Calls == 1, "not acknowledged: runs on");

    /* Acknowledged: held after the cancel until reset. */
    FakeLeReset();
    FakeLe.HcFlagged = TRUE;
    OpenUasPipes(&cmd, set);
    RdcuClStreamsOpen(set, 3, 8, RDCUCL_STREAMS_CLIENT_RECOVERS, &ans);
    Prep(&x[0], set[0], buf, 64, &s[0]);
    Prep(&x[1], set[0], buf, 64, &s[1]);
    x[0].StreamId = 3;
    x[1].StreamId = 4;
    RdcuClXferSubmit(&x[0]);
    RdcuClXferSubmit(&x[1]);
    RdcuClXferCancel(&x[0]);
    CHECK(!set[0]->Held, "not held by the request itself");
    FakeLeCancelWork();
    CHECK(s[0].Status == RDCUCL_E_CANCELLED && s[1].Calls == 0, "the target cancelled, the other stream's not");
    CHECK(set[0]->Held && !FakeLeComplete(set[0], RDCUCL_OK, 64), "acknowledged: held, runs nothing");
    CHECK(RdcuClPipeReset(set[0]) == RDCUCL_OK && !set[0]->Held && s[1].Status == RDCUCL_E_CANCELLED, "until the reset, which ends what was held");
    Prep(&x[1], set[0], buf, 64, &s[1]);
    x[1].StreamId = 4;
    RdcuClXferSubmit(&x[1]);
    CHECK(FakeLeComplete(set[0], RDCUCL_OK, 64) && s[1].Status == RDCUCL_OK, "runs again after the reset");
    CHECK(FakeLe.Violations == 0, "no violation");
}

/* Every drain ends what a cancel holds at its gate, as cancelled, and
   drops the pipe's cancels. */
static void test_drain_ends_gate(void)
{
    RDCUCL_PIPE *in = NULL, *cmd = NULL, *set[3];
    RDCUCL_STREAMS ans;
    RDCUCL_XFER x, y;
    struct Seen sx, sy;
    UCHAR buf[64];
    int k;
    RDCUCL_STATUS st = RDCUCL_E_FAILED;
    static const char *const names[5] = {
        "pipe cancel", "pipe reset", "pipe close", "select", "device reset"
    };

    for (k = 0; k < 5; k++) {
        FakeLeReset();
        RdcuClPipeOpen(FakeLeDev(), FakeLeConfig + FAKE_EP_BOT_IN, &BulkCaps, &in);
        Prep(&x, in, buf, 64, &sx);
        Prep(&y, in, buf, 64, &sy);
        RdcuClXferSubmit(&x);
        RdcuClXferCancel(&x);
        RdcuClXferSubmit(&y);
        switch (k) {
        case 0: st = RdcuClPipeCancel(in); break;
        case 1: st = RdcuClPipeReset(in); break;
        case 2: st = RdcuClPipeClose(in); break;
        case 3: st = RdcuClIfSelect(FakeLeDev(), 0, 1); break;
        default: st = RdcuClDevReset(FakeLeDev(), RDCUCL_RESET_PORT); break;
        }
        CHECK(st == RDCUCL_OK, names[k]);
        CHECK(sx.Calls == 1 && sx.Status == RDCUCL_E_CANCELLED, names[k]);
        CHECK(sy.Calls == 1 && sy.Status == RDCUCL_E_CANCELLED, names[k]);
        CHECK(FakeLeCancelsPending() == 0 && FakeLeCancelWork() == 0, names[k]);
    }

    /* The stream close. */
    FakeLeReset();
    OpenUasPipes(&cmd, set);
    RdcuClStreamsOpen(set, 3, 4, 0, &ans);
    Prep(&x, set[1], buf, 64, &sx);
    Prep(&y, set[1], buf, 64, &sy);
    x.StreamId = 1;
    y.StreamId = 1;
    RdcuClXferSubmit(&x);
    RdcuClXferCancel(&x);
    RdcuClXferSubmit(&y);
    CHECK(RdcuClStreamsClose(set, 3) == RDCUCL_OK, "stream close");
    CHECK(sx.Status == RDCUCL_E_CANCELLED && sy.Calls == 1 && sy.Status == RDCUCL_E_CANCELLED, "stream close ends the held transfer");
    CHECK(FakeLeCancelsPending() == 0, "stream close drops the cancel");
    CHECK(FakeLe.Violations == 0, "no violation");
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcucltlBody)
{
    test_version_and_info();
    test_control();
    test_select_and_open();
    test_submit_complete();
    test_cancel_reset_close();
    test_drain_resubmit();
    test_iso();
    test_frame();
    test_frame_contract();
    test_streams();
    test_caps();
    test_interval();
    test_nobw_open();
    test_max_control();
    test_interface_set();
    test_dev_reset_steps();
    test_kept();
    test_xfer_cancel();
    test_drain_ends_gate();
    printf("rdcucltl: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
