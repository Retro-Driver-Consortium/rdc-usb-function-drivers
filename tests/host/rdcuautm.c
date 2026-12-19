/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Record 0105's MIDI bridge on the MIDI core and fake lower edge.
 */
#include <stdio.h>
#include <string.h>
#include "rdcuclfb.h"
#include "rdcuaumb.h"
#include "rdcumdum.h"

/* Two pairs: 0x02/0x82 with three cables, 0x03 with one cable (no IN), and
   an interrupt 0x84 with one; no jack descriptors, so no names. */
static const UCHAR MidiPairs[] = {
    9, 2, 85, 0, 1, 1, 0, 0x80, 50,
    9, 4, 2, 0, 4, 1, 3, 0, 0,
    7, 0x24, 1, 0, 1, 60, 0,
    7, 5, 0x02, 2, 0, 2, 0, 7, 0x25, 1, 3, 1, 2, 3,
    7, 5, 0x82, 2, 0, 2, 0, 7, 0x25, 1, 3, 4, 5, 6,
    9, 5, 0x03, 2, 16, 0, 0, 0, 0, 5, 0x25, 1, 1, 7,
    9, 5, 0x84, 3, 16, 0, 1, 0, 0, 9, 0x25, 1, 1, 8, 0, 0, 0, 0
};

/* A MIDIStreaming alternate 1 with UMP transport, from the core's tests. */
static const UCHAR Midi1[] = {
    0x09,0x02,0x65,0x00,0x02,0x01,0x00,0x80,0x23,0x09,0x04,0x00,0x00,0x00,0x01,0x01,
    0x00,0x00,0x09,0x24,0x01,0x00,0x01,0x09,0x00,0x01,0x01,0x09,0x04,0x01,0x00,0x02,
    0x01,0x03,0x00,0x00,0x07,0x24,0x01,0x00,0x01,0x41,0x00,0x06,0x24,0x02,0x01,0x40,
    0x00,0x06,0x24,0x02,0x02,0x80,0x00,0x09,0x24,0x03,0x01,0x20,0x01,0x80,0x01,0x00,
    0x09,0x24,0x03,0x02,0x10,0x01,0x40,0x01,0x00,0x09,0x05,0x02,0x02,0x40,0x00,0x00,
    0x00,0x00,0x05,0x25,0x01,0x01,0x40,0x09,0x05,0x81,0x02,0x40,0x00,0x00,0x00,0x00,
    0x05,0x25,0x01,0x01,0x20
};
static const UCHAR Alt1[]={9,4,1,1,2,1,3,0,0,7,0x24,1,0,2,7,0,
                         7,5,2,2,64,0,0,4,0x25,2,0,
                         7,5,0x81,2,64,0,0,4,0x25,2,0};

static UCHAR UmpConfig[sizeof(Midi1) + sizeof(Alt1)];
static const UCHAR *UmpPending;
static ULONG UmpPendingBytes;

static RDCUCL_HOST Host;
static RDCUCL_INST *Inst;
static RDCU_AUMB Mb;
static struct adev Other[MAXADEV];
static struct adevops EmptyOps;
static int Checks, Failures;
static UCHAR Msg[RDCU_AUMB_QUEUE + 1], Expected[10000], Received[10000];
static ULONG Tx, Rx, Clock;
static u32 Now(void) { return Clock; }
static const struct aehost AHost = { Now, NULL, NULL, 0, 0, 0, 0, 1, 0, NULL, NULL, NULL };
#define CHECK(c) do { Checks++; if (!(c)) { Failures++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static RDCUCL_PIPE *Pipe(UCHAR endpoint)
{
    ULONG i;
    for (i = 0; i < FAKE_PIPES; i++)
        if (FakeLe.Pipes[i].InUse && FakeLe.Pipes[i].Address == endpoint)
            return &FakeLe.Pipes[i];
    return NULL;
}

/* USB MIDI 2.0 function-block replies. Block 0 is input-only; block 1
   has both directions. The core presents both as MIDI byte streams. */
static void UmpReply(RDCUCL_HOST *host, PVOID context)
{
    static const UCHAR ep[16] = { 1, 1, 1, 0xF0, 0, 1, 0, 2 };
    static const UCHAR blocks[32] = {
        2, 0x80, 0x11, 0xF0, 0, 0, 1, 0,
        0, 0, 0, 0, 0, 0, 0, 0,
        3, 0x81, 0x11, 0xF0, 0, 0, 2, 4
    };
    static const UCHAR config[16] = { 0, 1, 6, 0xF0 };
    RDCUCL_PIPE *in = Pipe(0x81), *out = Pipe(2);
    const UCHAR *b;
    ULONG command;

    (void)host;
    (void)context;
    if (out != NULL && out->Head != NULL) {
        b = (const UCHAR *)out->Head->Buffer;
        command = b[0] | (ULONG)b[1] << 8 | (ULONG)b[2] << 16 | (ULONG)b[3] << 24;
        if (command == RDCUMD_UMP_EP_DISCOVERY0) {
            UmpPending = ep;
            UmpPendingBytes = sizeof(ep);
        } else if (command == RDCUMD_UMP_FB_DISCOVERY0) {
            UmpPending = blocks;
            UmpPendingBytes = sizeof(blocks);
        } else if (command == RDCUMD_UMP_CONFIG_MIDI1) {
            UmpPending = config;
            UmpPendingBytes = sizeof(config);
        }
        (void)FakeLeComplete(out, RDCUCL_OK, out->Head->Length);
    }
    if (in != NULL && in->Head != NULL) {
        if (UmpPending != NULL)
            memcpy(in->Head->Buffer, UmpPending, UmpPendingBytes);
        (void)FakeLeComplete(in, RDCUCL_OK, UmpPendingBytes);
        UmpPending = NULL;
        UmpPendingBytes = 0;
    }
}

static int SetupClass(int ump)
{
    RDCUCL_STATUS st;

    ClFhHostInit(&Host, RdcuMdClass.Settings, RdcuMdClass.SettingCount);
    FakeLeReset();
    Clock = 0;
    ClFbBind();
    FakeLe.Config = MidiPairs;
    FakeLe.ConfigLength = sizeof(MidiPairs);
    FakeLe.Dev.Speed = RDCUCL_SPEED_HIGH;
    FakeLe.IfMask = 4;
    if (ump) {
        memcpy(UmpConfig, Midi1, sizeof(Midi1));
        memcpy(UmpConfig + sizeof(Midi1), Alt1, sizeof(Alt1));
        UmpConfig[2] = (UCHAR)sizeof(UmpConfig);
        FakeLe.Config = UmpConfig;
        FakeLe.ConfigLength = sizeof(UmpConfig);
        FakeLe.IfMask = 3;
        ClFhConfigStore(&Host, 0, 1);
        UmpPending = NULL;
        UmpPendingBytes = 0;
        Host.WaitHook = UmpReply;
    }
    ClFhEnter(&Host, CLFH_ENT_ATTACH);
    st = RdcuMdClass.Attach(&Host, FakeLeDev(), ump ? 1UL : 2UL, &Inst);
    ClFhLeave(&Host, CLFH_ENT_ATTACH);
    Host.WaitHook = NULL;
    CHECK(st == RDCUCL_OK);
    return st == RDCUCL_OK;
}

static int Setup(int ump)
{
    aeng_shutdown();
    aeng_init(&AHost);
    memset(&Mb, 0, sizeof(Mb));
    Tx = Rx = 0;
    ClFhReset();
    return SetupClass(ump);
}

static RDCUCL_STATUS Attach(int *first, int *count)
{
    RDCUCL_STATUS st;

    ClFhEnter(&Host, CLFH_ENT_WORK);
    st = RdcuAuMbAttach(&Mb, Inst, "USB MIDI", 1, 2, first, count);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    return st;
}

static void Detach(void)
{
    ClFhEnter(&Host, CLFH_ENT_WORK);
    RdcuAuMbDetach(&Mb);
    ClFhLeave(&Host, CLFH_ENT_WORK);
}

static void DetachClass(void)
{
    ClFhDetachBegin(&Host);
    ClFhEnter(&Host, CLFH_ENT_DETACH);
    RdcuMdClass.Detach(Inst);
    ClFhLeave(&Host, CLFH_ENT_DETACH);
}

static void FinishWithKept(int kept)
{
    Detach();
    DetachClass();
    aeng_shutdown();
    CHECK(ClFhMemLive == kept && ClFhViolations() == 0 && FakeLe.Violations == 0);
    if (ClFhMemLive != kept || FakeLe.Violations != 0)
        printf("   live allocations %d, lower edge violations %lu: %s\n",
               ClFhMemLive, FakeLe.Violations, FakeLe.LastViolation);
    if (ClFhViolations() != 0) {
        int svc = 0, why = 0;

        (void)ClFhViolationAt(0, &svc, &why);
        printf("   host: %s, %s\n", ClFhServiceName(svc), ClFhWhyName(why));
    }
}

static void Finish(void)
{
    FinishWithKept(0);
}

static ULONG Work(void)
{
    ULONG wait, nb = 0;

    ClFhEnter(&Host, CLFH_ENT_WORK);
    wait = RdcuAuMbWork(&Mb);
    (void)RdcuMdClass.Work(Inst, &nb);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    return wait;
}

static void Advance(ULONG ms)
{
    Clock += ms;
    ClFhSetClock(Clock);
    FakeLeAdvance(ms);
}

static int Input(UCHAR *buf, int size, int cmd)
{
    struct adev *a = &Mb.Port[0].Dev;
    int result;

    ClFhEnter(&Host, CLFH_ENT_WORK);
    result = a->ops->midiin(a, buf, size, cmd);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    return result;
}

static int Send(ULONG len)
{
    int st;

    ClFhEnter(&Host, CLFH_ENT_WORK);
    st = aeng_dev_midi(0, Msg, (int)len);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    if (st == WINE_OK && len <= sizeof(Expected) - Tx) {
        memcpy(Expected + Tx, Msg, len);
        Tx += len;
    }
    return st;
}

static void Message(ULONG length, ULONG seq)
{
    ULONG i;

    if (length == 1) {
        Msg[0] = 0xF8;
    } else {
        Msg[0] = 0xF0;
        for (i = 1; i + 1 < length; i++)
            Msg[i] = (UCHAR)((i + seq) & 0x7F);
        Msg[length - 1] = 0xF7;
    }
}

/* Decode the device's USB-MIDI event packets, preserving every MIDI byte.
   Completing the transfer lets the core issue its next queued prefix. */
static void Take(RDCUCL_PIPE *out)
{
    RDCUCL_XFER *x = out->Head;
    const UCHAR *p;
    ULONG i, cin, count, len;

    if (x == NULL)
        return;
    p = (const UCHAR *)x->Buffer;
    len = x->Length;
    for (i = 0; i < len; i += 4) {
        cin = p[i] & 0xF;
        count = cin == 4 || cin == 7 ? 3 : cin == 6 ? 2 : 1;
        CHECK((p[i] >> 4) == 0 && ((cin >= 4 && cin <= 7) || cin == 15));
        if (count <= sizeof(Received) - Rx) {
            memcpy(Received + Rx, p + i + 1, count);
            Rx += count;
        }
    }
    CHECK(FakeLeComplete(out, RDCUCL_OK, len));
}

static void TestLimit(void)
{
    int i, first, count;

    if (!Setup(0))
        return;
    memset(Other, 0, sizeof(Other));
    for (i = 0; i < MAXADEV - 1; i++) {
        Other[i].ops = &EmptyOps;
        CHECK(adev_register(&Other[i]) == i);
    }
    CHECK(Attach(&first, &count) == RDCUCL_OK && first == MAXADEV - 1 && count == 1);
    CHECK(ClFhLogLines >= 3 && !Mb.Port[1].Attached);
    Detach();
    CHECK(Attach(&first, &count) == RDCUCL_OK && first == MAXADEV - 1 && count == 1);
    Finish();
}

static void TestTransfer(void)
{
    static const UCHAR note[] = { 0x09, 0x90, 60, 64 };
    UCHAR buf[8];
    RDCUCL_PIPE *out, *in;
    const struct adev *a;
    ULONG i, left, generation;
    int first, count, partial = 0;

    if (!Setup(0))
        return;
    CHECK(Attach(&first, &count) == RDCUCL_OK && first == 0 && count == 4);
    a = &Mb.Port[0].Dev;
    out = Pipe(0x02);
    in = Pipe(0x82);
    CHECK(a != NULL && a->caps == (WINAC_MIDI | WINAC_MIDIIN) && out != NULL && in != NULL);
    if (a == NULL || out == NULL || in == NULL) {
        Finish();
        return;
    }
    CHECK(Input(buf, sizeof(buf), 0) == -1);
    generation = FakeLe.Generation;
    CHECK(Input(NULL, 0, 1) == 0 && FakeLe.Generation == generation);
    CHECK(Input(buf, sizeof(buf), 0) == -1);
    Work();
    CHECK(in->Head != NULL);
    if (in->Head != NULL) {
        memcpy(in->Head->Buffer, note, sizeof(note));
        CHECK(FakeLeComplete(in, RDCUCL_OK, sizeof(note)));
        Work();
        CHECK(Input(buf, sizeof(buf), 0) == 3 && !memcmp(buf, note + 1, 3));
    }
    CHECK(Input(NULL, 0, 2) == 0 && Mb.Port[0].InRunning);
    CHECK(Input(buf, sizeof(buf), 0) == -1);
    Work();
    CHECK(!Mb.Port[0].InRunning);

    CHECK(Send(sizeof(Msg)) == WINE_BADFN && Tx == 0);
    for (i = 0; i < 8; i++) {
        Message(RDCU_AUMB_QUEUE, i * 7);
        if (Send(RDCU_AUMB_QUEUE) == WINE_BUSY)
            break;
        if (Mb.Port[0].Queued > 0 && Mb.Port[0].Queued < RDCU_AUMB_QUEUE)
            partial = 1;
    }
    CHECK(partial && i < 8);
    left = RDCU_AUMB_QUEUE - Mb.Port[0].Queued;
    if (left != 0) {
        Message(left, 11);
        CHECK(Send(left) == WINE_OK);
    }
    CHECK(Mb.Port[0].Queued == RDCU_AUMB_QUEUE);
    Message(3, 17);
    CHECK(Send(3) == WINE_BUSY);
    (void)Work();  /* consume any notification left by filling the ring */
    for (i = 0; i < 3; i++)
        CHECK(Work() == RDCU_AUMB_POLL_MS && Mb.Port[0].Queued == RDCU_AUMB_QUEUE);
    Take(out);
    CHECK(Mb.Port[0].DrainOwed);
    CHECK(Work() == 0 && Mb.Port[0].Queued < RDCU_AUMB_QUEUE);
    for (i = 0; i < 64 && (out->Head != NULL || Mb.Port[0].Queued != 0); i++) {
        Take(out);
        Work();
    }
    CHECK(Mb.Port[0].Queued == 0 && Rx == Tx && !memcmp(Received, Expected, Tx));
    Finish();
}

static void TestRevive(void)
{
    RDCUCL_PIPE *out;
    RDCU_AUMB_PORT *p = &Mb.Port[0];
    ULONG i, resets;
    int first, count;

    if (!Setup(0))
        return;
    CHECK(Attach(&first, &count) == RDCUCL_OK && first == 0 && count == 4);
    out = Pipe(0x02);
    CHECK(out != NULL);
    if (out == NULL) {
        Finish();
        return;
    }
    for (i = 0; i < 10; i++) {
        Message(1, 0);
        CHECK(Send(1) == WINE_OK && p->Queued == 0);
        CHECK(FakeLeComplete(out, RDCUCL_E_IO, 0));
        if (i < 9) {
            Advance(RDCUMD_RETRY_MS);
            Work();
        }
    }
    CHECK(Work() == 1000 && p->ReviveOwed && !p->Gone);
    resets = FakeLe.PipeResets;
    Tx = Rx = 0;
    Message(RDCU_AUMB_QUEUE, 13);
    CHECK(Send(RDCU_AUMB_QUEUE) == WINE_OK && p->Queued == RDCU_AUMB_QUEUE);
    Message(1, 0);
    CHECK(Send(1) == WINE_BUSY);
    Advance(999);
    CHECK(Work() == 1 && out->Head == NULL && FakeLe.PipeResets == resets);
    Advance(1);
    Work();
    CHECK(!p->ReviveOwed && !p->Gone && out->Head != NULL && FakeLe.PipeResets == resets + 1);
    for (i = 0; i < 64 && (out->Head != NULL || p->Queued != 0); i++) {
        Take(out);
        Work();
    }
    CHECK(p->Queued == 0 && Rx == Tx && !memcmp(Received, Expected, Tx));

    CHECK(Send(1) == WINE_OK && out->Head != NULL);
    CHECK(FakeLeComplete(out, RDCUCL_E_GONE, 0));
    CHECK(Work() == 1000 && p->ReviveOwed && !p->Gone);
    CHECK(Send(1) == WINE_OK && p->Queued == 1);
    Advance(1000);
    Work();
    CHECK(p->Gone && !p->ReviveOwed && p->Queued == 0 && Send(1) == WINE_BADFN);
    Finish();
}

static void TestKeptRevive(void)
{
    RDCUCL_PIPE *out;
    RDCU_AUMB_PORT *p = &Mb.Port[0];
    ULONG i, wakes, wait;
    int first, count;

    if (!Setup(0))
        return;
    CHECK(Attach(&first, &count) == RDCUCL_OK);
    out = Pipe(0x02);
    Message(1, 0);
    CHECK(out != NULL && Send(1) == WINE_OK && FakeLeKeep(out));
    if (out == NULL || out->Head == NULL) {
        Finish();
        return;
    }
    Advance(RDCUMD_OUT_MS);
    (void)Work(); /* The overdue transfer is reported kept during cancel. */
    CHECK(Work() == 1000 && p->ReviveOwed);
    CHECK(Send(1) == WINE_OK && p->Queued == 1);
    wakes = Host.Wakes;
    /* The first three output cables share this pipe. Each RUN wakes work. */
    for (i = 0; i < RDCU_AUMB_REVIVES; i++) {
        Advance(999);
        CHECK(Work() == 1 && Host.Wakes == wakes + 3 * i);
        Advance(1);
        wait = Work();
        CHECK(Host.Wakes == wakes + 3 * (i + 1));
        if (i + 1 < RDCU_AUMB_REVIVES)
            CHECK(wait == 1000 && Work() == 1000 && p->Queued == 1 && !p->Gone);
    }
    CHECK(wait == 0xFFFFFFFFUL && p->Gone && !p->ReviveOwed && p->Queued == 0);
    CHECK(Send(1) == WINE_BADFN);
    Advance(3000);
    CHECK(Work() == 0xFFFFFFFFUL && Host.Wakes == wakes + 3 * RDCU_AUMB_REVIVES);
    FinishWithKept(1); /* The fake host owns the kept allocation until reset. */
}

static void TestFailedReattach(void)
{
    RDCUCL_PIPE *in;
    struct adev *a;
    int (*midiin)(struct adev *, u8 *, int, int);
    int first, count, i;
    ULONG calls;

    if (!Setup(0))
        return;
    CHECK(Attach(&first, &count) == RDCUCL_OK && first == 0 && count == 4);
    a = &Mb.Port[0].Dev;
    midiin = a->ops->midiin;
    Detach();
    DetachClass();
    if (!SetupClass(0))
        return;

    /* Let the class latch removal on its input pipe before attach tries RUN. */
    ClFhEnter(&Host, CLFH_ENT_WORK);
    CHECK(RdcuMdSetState(Inst, TRUE, 0, RDCUMD_RUN) == RDCUCL_OK);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    (void)Work();
    in = Pipe(0x82);
    CHECK(in != NULL && FakeLeComplete(in, RDCUCL_E_GONE, 0));
    CHECK(Attach(&first, &count) == RDCUCL_E_GONE && first == -1 && count == 0);

    calls = Host.Locks;
    ClFhEnter(&Host, CLFH_ENT_WORK);
    for (i = 0; i < 4; i++) {
        struct adev *dev = adev_get(i);
        CHECK(dev == &Mb.Port[i].Dev && dev->gone && dev->priv == NULL);
        CHECK(aeng_dev_midi(i, Msg, 3) == WINE_NODEV);
        CHECK(dev->ops->midiin == NULL);
    }
    CHECK(midiin(a, NULL, 0, 1) == -1 && midiin(a, NULL, 0, 0) == -1);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    /* The fake counts class calls through the instance's lock. */
    CHECK(Host.Locks == calls);
    CHECK(Work() == 0xFFFFFFFFUL);
    Finish();
}

static void TestDetach(void)
{
    const struct adev *a;
    int first, count;
    ULONG i;

    if (!Setup(0))
        return;
    CHECK(Attach(&first, &count) == RDCUCL_OK);
    a = &Mb.Port[0].Dev;
    for (i = 0; i < 8; i++) {
        Message(RDCU_AUMB_QUEUE, i);
        if (Send(RDCU_AUMB_QUEUE) == WINE_BUSY)
            break;
    }
    CHECK(Mb.Port[0].Queued != 0);
    CHECK(Input(NULL, 0, 1) == 0 && !Mb.Port[0].InRunning);
    Detach();
    CHECK(a->gone && Mb.Port[0].Queued == 0 && !Mb.Port[0].InRunning);
    CHECK(aeng_dev_midi(0, Msg, 3) == WINE_NODEV);
    CHECK(Attach(&first, &count) == RDCUCL_OK && first == 0 && count == 4);
    CHECK(adev_get(0) == a && Mb.Port[0].Queued == 0);
    Finish();
}

static void TestUmp(void)
{
    static const UCHAR note[] = { 0x90, 60, 64 };
    int first, count;
    RDCUCL_PIPE *out;

    if (!Setup(1))
        return;
    CHECK(Attach(&first, &count) == RDCUCL_OK && first == 0 && count == 2);
    CHECK(Mb.Port[0].Dev.caps == WINAC_MIDIIN &&
          Mb.Port[1].Dev.caps == (WINAC_MIDIIN | WINAC_MIDI));
    ClFhEnter(&Host, CLFH_ENT_WORK);
    CHECK(aeng_dev_midi(0, note, sizeof(note)) == WINE_NODEV);
    CHECK(aeng_dev_midi(1, note, sizeof(note)) == WINE_OK);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    Work();
    out = Pipe(2);
    CHECK(out != NULL && out->Head != NULL);
    if (out != NULL && out->Head != NULL) {
        const UCHAR *b = (const UCHAR *)out->Head->Buffer;

        CHECK(b[3] == 0x24 && b[2] == note[0] && b[1] == note[1] && b[0] == note[2]);
        CHECK(FakeLeComplete(out, RDCUCL_OK, out->Head->Length));
    }
    Finish();
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuautmBody)
{
    TestLimit();
    TestTransfer();
    TestRevive();
    TestKeptRevive();
    TestFailedReattach();
    TestDetach();
    TestUmp();
    printf("rdcuautm: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
