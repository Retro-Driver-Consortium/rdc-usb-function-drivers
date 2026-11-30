/* rdcuauvn.c - the vectors of the audio core's modules written here (design
 * record 0017, sections 5 and 9.5 to 9.10; roadmap task 7.8): feedback lost and
 * feedback in another format, implicit feedback.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include "rdcuaudd.h"
#include "rdcuaudv.h"
#include "rdcuaupl.h"
#include "rdcuaura.h"
#include "rdcuaufb.h"
#include "rdcuauim.h"
#include "rdcuauvx.h"

static UAC_DESC D;
static UAC1_DESC O;
static unsigned char Cap[4096];

#define MS 10000                /* rdcuauwa.h's clock: 100 ns */

/* -- feedback lost (question 351) -------------------------------------------- */

static void Loss(void)
{
    UAC_LOSS l;
    UAC_RATE r;
    static const unsigned char six[4] = { 0x00, 0x08, 0x06, 0x00 };  /* 6.03125 frames a microframe */
    unsigned int policy, i, n, sum, before;

    for (policy = 0; policy < 3; policy++) {
        /* Data plays, feedback is silent from the start: the stream ends at
         * 1 s, or plays on, and is told of once. */
        RdcuUacLossInit(&l, policy, 1, 4, 0);
        VX(l.Policy == (policy == UAC_LOSS_PLAY ? UAC_LOSS_PLAY : UAC_LOSS_END));
        for (i = 1; i <= 250; i++) {                /* 4 ms transfers */
            RdcuUacLossData(&l, i, 4000);
            VX(RdcuUacLossCheck(&l, (UAC_WATCH_TICK)i * 4 * MS) == UAC_LOSS_NONE);
        }
        RdcuUacLossData(&l, i, 4000);
        VX(RdcuUacLossCheck(&l, (UAC_WATCH_TICK)i * 4 * MS) ==
           (policy == UAC_LOSS_PLAY ? UAC_LOSS_BEGAN : UAC_LOSS_STOP));
        VX(RdcuUacLossCheck(&l, (UAC_WATCH_TICK)(i + 1) * 4 * MS) ==
           (policy == UAC_LOSS_PLAY ? UAC_LOSS_NONE : UAC_LOSS_STOP));
        VX(l.Losses == 1 && l.Lost && !l.Returns);

        /* A value ends the loss; the next is found at 200 ms. */
        VX(RdcuUacLossValue(&l, (UAC_WATCH_TICK)2000 * MS, 1000) == 1 && l.Returns == 1 && !l.Lost);
        VX(RdcuUacLossCheck(&l, (UAC_WATCH_TICK)2000 * MS) == UAC_LOSS_NONE);
        VX(RdcuUacLossCheck(&l, (UAC_WATCH_TICK)9000 * MS) == UAC_LOSS_NONE);      /* nothing came back since */
        VX(RdcuUacLossValue(&l, (UAC_WATCH_TICK)2004 * MS, 1001) == 0 && l.Returns == 1);
        for (i = 1; i <= 50; i++) {
            RdcuUacLossData(&l, 1001 + i, 4000);
            VX(RdcuUacLossCheck(&l, (UAC_WATCH_TICK)(2004 + 4 * i) * MS) == UAC_LOSS_NONE);
        }
        RdcuUacLossData(&l, 1001 + i, 4000);
        VX(RdcuUacLossCheck(&l, (UAC_WATCH_TICK)(2004 + 4 * i) * MS) ==
           (policy == UAC_LOSS_PLAY ? UAC_LOSS_BEGAN : UAC_LOSS_STOP));
        VX(l.Losses == 2);
    }
    /* Unusable feedback packets: 32 a transfer of 1 ms each. */
    RdcuUacLossInit(&l, UAC_LOSS_PLAY, 1, 4, 0);
    (void)RdcuUacLossValue(&l, 0, 1);
    for (i = 1; i <= 6; i++) RdcuUacLossBad(&l, 32);
    VX(RdcuUacLossCheck(&l, (UAC_WATCH_TICK)10000 * MS) == UAC_LOSS_NONE);     /* 192 ms of bus time */
    RdcuUacLossBad(&l, 32);
    VX(RdcuUacLossCheck(&l, (UAC_WATCH_TICK)200 * MS) == UAC_LOSS_NONE);       /* not by the clock */
    VX(RdcuUacLossCheck(&l, (UAC_WATCH_TICK)201 * MS) == UAC_LOSS_BEGAN);
    /* Data older than the last usable value does not count, nor time in which
     * the stack held everything; the counts saturate. */
    RdcuUacLossInit(&l, UAC_LOSS_END, 1, 4, 0);
    (void)RdcuUacLossValue(&l, 0, 100);
    for (i = 1; i <= 100; i++) RdcuUacLossData(&l, i, 4000);
    VX(RdcuUacLossCheck(&l, (UAC_WATCH_TICK)60000 * MS) == UAC_LOSS_NONE && l.QuietUs == 0);
    for (i = 0; i < 4; i++) RdcuUacLossData(&l, 101, 0xfffffff0UL);
    VX(l.QuietUs == 0xffffffffUL && RdcuUacLossCheck(&l, (UAC_WATCH_TICK)60000 * MS) == UAC_LOSS_STOP);
    /* The stack's refusal: a loss, and no stop under either policy. */
    for (policy = 0; policy < 2; policy++) {
        RdcuUacLossInit(&l, policy, 0, 1, 0);
        RdcuUacLossOff(&l); RdcuUacLossOff(&l);
        VX(l.Losses == 1 && l.Lost);
        for (i = 0; i < 500; i++) RdcuUacLossData(&l, i, 4000);
        VX(RdcuUacLossCheck(&l, (UAC_WATCH_TICK)60000 * MS) == UAC_LOSS_NONE);
        VX(RdcuUacLossValue(&l, 0, 1) == 0 && l.Lost);
    }
    /* The last good rate is kept: nothing in a loss touches the cadence. */
    VX(RdcuUacRateInitialize(&r, 48000, 1, 1, 4, 400));
    VX(RdcuUacRateFeedback(&r, six, 4));
    for (i = sum = 0; i < 8000; i++) { n = RdcuUacRateNextBytes(&r); sum += n / 4; }
    VX(sum == 48250);
    before = r.FeedbackStep;
    RdcuUacLossInit(&l, UAC_LOSS_PLAY, 1, 1, 0);
    for (i = 0; i < 1000; i++) { RdcuUacLossData(&l, i + 1, 4000); (void)RdcuUacLossCheck(&l, (UAC_WATCH_TICK)4 * i * MS); }
    VX(l.Lost && r.FeedbackStep == before);
}

/* -- feedback in another format (question 440) ------------------------------- */

static void Put(unsigned char *b, unsigned int v, unsigned int n)
{
    while (n--) { *b++ = (unsigned char)v; v >>= 8; }
}

/* `sent` at `length` bytes, `n` times: how many were taken. */
static unsigned int Feed(UAC_DETECT *d, UAC_RATE *r, unsigned int sent, unsigned int length, unsigned int n)
{
    unsigned char b[4];
    unsigned int good = 0;
    Put(b, sent, 4);
    while (n--) good += RdcuUacDetectFeedback(d, r, b, length) != 0;
    return good;
}

static void Detect(void)
{
    static const unsigned int rates[6] = { 44100, 48000, 88200, 96000, 192000, 384000 };
    UAC_DETECT d;
    UAC_RATE r, q;
    unsigned char b[16];
    unsigned int i, hs, on, v, got;
    int s;
    for (i = 0; i < 6; i++) for (hs = 0; hs < 2; hs++) for (s = -5; s <= 5; s++) for (on = 0; on < 2; on++) {
        VX(RdcuUacRateInitialize(&r, rates[i], (int)hs, 1, 4, hs ? 3072 : 2000) || !hs);
        if (!r.Ready) continue;
        RdcuUacDetectInit(&d, (int)on);
        v = r.Nominal + r.Nominal / 1000;           /* what the device means */
        if (s < 0) v >>= -s; else v <<= s;          /* what it sends */
        got = Feed(&d, &r, v, 4, 10);
        if (!s) {                                   /* it conforms: the detection is not entered */
            VX(got == 10 && !d.Locked && !d.Shifted && r.BadFeedback == 0);
        } else if (!on) {
            VX(got == 0 && r.BadFeedback == 10 && !r.FeedbackActive && !d.Locked);
        } else {
            VX(got == 8 && d.Locked && d.Shift == -s && d.Shifted == 8 && r.BadFeedback == 2);
            VX(r.FeedbackStep + (1u << (s < 0 ? -s : 0)) >= r.Nominal + r.Nominal / 1000 &&
               r.FeedbackStep <= r.Nominal + r.Nominal / 1000);
        }
    }
    /* 10.14 in three bytes at High Speed, and 16.16 in three at Full. */
    VX(RdcuUacRateInitialize(&r, 48000, 1, 1, 4, 400)); RdcuUacDetectInit(&d, 1);
    VX(Feed(&d, &r, 6u << 14, 3, 5) == 3 && d.Shift == 2 && r.FeedbackStep == 6u << 16);
    VX(RdcuUacRateInitialize(&r, 48000, 0, 1, 4, 400)); RdcuUacDetectInit(&d, 1);
    VX(Feed(&d, &r, 48u << 14, 3, 5) == 5 && !d.Locked);
    VX(Feed(&d, &r, 48u << 13, 3, 5) == 3 && d.Shift == 3 && r.FeedbackStep == 48u << 16);
    /* Two that agree and one that does not: not used. A conforming value ends a run. */
    VX(RdcuUacRateInitialize(&r, 48000, 1, 1, 4, 400)); RdcuUacDetectInit(&d, 1);
    VX(Feed(&d, &r, 6u << 14, 4, 2) == 0 && Feed(&d, &r, 6u << 13, 4, 2) == 0 && Feed(&d, &r, 6u << 14, 4, 2) == 0);
    VX(Feed(&d, &r, 6u << 16, 4, 1) == 1 && Feed(&d, &r, 6u << 14, 4, 2) == 0 && Feed(&d, &r, 0, 4, 1) == 0);
    VX(Feed(&d, &r, 6u << 14, 4, 2) == 0 && !d.Locked && Feed(&d, &r, 6u << 14, 4, 1) == 1 && d.Locked);
    /* Locked: seven refused keep it, eight give it up, a good one between begins again. */
    VX(Feed(&d, &r, 0xffffffffu, 4, 7) == 0 && d.Locked && Feed(&d, &r, 6u << 14, 4, 1) == 1);
    VX(Feed(&d, &r, 0xffffffffu, 4, 7) == 0 && d.Locked && Feed(&d, &r, 0xffffffffu, 4, 1) == 0 && !d.Locked);
    VX(Feed(&d, &r, 6u << 16, 4, 1) == 1 && r.FeedbackStep == 6u << 16);
    /* A value of the wrong size is refused as one: it ends a run, and eight in
     * a row give a shift in use up; the same through the packet form, where a
     * packet outside its bounds is one too and an empty packet is none. */
    VX(RdcuUacRateInitialize(&r, 48000, 1, 1, 4, 400)); RdcuUacDetectInit(&d, 1);
    VX(Feed(&d, &r, 6u << 14, 4, 2) == 0 && Feed(&d, &r, 6u << 14, 2, 1) == 0 && Feed(&d, &r, 6u << 14, 4, 1) == 0 && !d.Locked);
    VX(Feed(&d, &r, 6u << 14, 4, 2) == 1 && d.Locked);
    VX(Feed(&d, &r, 6u << 14, 2, 7) == 0 && d.Locked && Feed(&d, &r, 6u << 14, 2, 1) == 0 && !d.Locked);
    VX(Feed(&d, &r, 6u << 14, 4, 1) == 0 && !d.Locked);
    VX(RdcuUacRateInitialize(&r, 48000, 1, 1, 4, 400)); RdcuUacDetectInit(&d, 1);
    Put(b, 6u << 14, 4);
    VX(RdcuUacDetectPacket(&d, &r, b, 16, 0, 4, 4) == UAC_FEEDBACK_BAD && RdcuUacDetectPacket(&d, &r, b, 16, 0, 4, 4) == UAC_FEEDBACK_BAD);
    VX(RdcuUacDetectPacket(&d, &r, b, 16, 0, 2, 4) == UAC_FEEDBACK_BAD && RdcuUacDetectPacket(&d, &r, b, 16, 0, 4, 4) == UAC_FEEDBACK_BAD && !d.Locked);
    VX(RdcuUacDetectPacket(&d, &r, b, 16, 0, 4, 4) == UAC_FEEDBACK_BAD && RdcuUacDetectPacket(&d, &r, b, 16, 16, 4, 4) == UAC_FEEDBACK_BAD);
    VX(RdcuUacDetectPacket(&d, &r, b, 16, 0, 4, 4) == UAC_FEEDBACK_BAD && !d.Locked);
    VX(RdcuUacDetectPacket(&d, &r, b, 16, 0, 4, 4) == UAC_FEEDBACK_BAD && RdcuUacDetectPacket(&d, &r, b, 16, 0, 0, 4) == UAC_FEEDBACK_EMPTY);
    VX(RdcuUacDetectPacket(&d, &r, b, 16, 0, 4, 4) == UAC_FEEDBACK_VALUE && d.Locked);
    for (i = 0; i < 7; i++) VX(RdcuUacDetectPacket(&d, &r, b, 16, 0, 2, 4) == UAC_FEEDBACK_BAD && d.Locked);
    VX(RdcuUacDetectPacket(&d, &r, b, 16, 0, 0, 4) == UAC_FEEDBACK_KEEPALIVE && d.Locked);
    VX(RdcuUacDetectPacket(&d, &r, b, 16, 0, 2, 4) == UAC_FEEDBACK_BAD && !d.Locked);
    /* A shifted value passes the endpoint's capacity too, and is not used beyond it. */
    VX(RdcuUacRateInitialize(&r, 48000, 1, 1, 4, 24)); RdcuUacDetectInit(&d, 1);
    v = (6u << 16) + 0x4000;
    VX(Feed(&d, &r, v >> 2, 4, 9) == 0 && !d.Locked && r.BadFeedback == 9 && !r.FeedbackActive);
    /* Bits off the top are no value: 0x80060000 is not 6.0 shifted by anything used. */
    VX(RdcuUacRateInitialize(&r, 48000, 1, 1, 4, 400)); RdcuUacDetectInit(&d, 1);
    VX(Feed(&d, &r, 0x80018000u, 4, 9) == 0 && Feed(&d, &r, 0, 4, 9) == 0);
    /* A short value, and no buffer, as without the detection. */
    VX(Feed(&d, &r, 6u << 16, 2, 3) == 0 && RdcuUacDetectFeedback(&d, &r, 0, 4) == 0);
    /* The packet form: the bounds and the empty packet. */
    for (on = 0; on < 2; on++) {
        VX(RdcuUacRateInitialize(&r, 48000, 1, 1, 4, 400)); RdcuUacDetectInit(&d, (int)on);
        Put(b, 6u << 14, 4); Put(b + 4, 6u << 14, 4); Put(b + 8, 6u << 14, 4); Put(b + 12, 6u << 14, 4);
        VX(RdcuUacDetectPacket(&d, &r, b, 16, 0, 0, 4) == UAC_FEEDBACK_EMPTY);
        VX(RdcuUacDetectPacket(&d, &r, b, 16, 16, 4, 4) == UAC_FEEDBACK_BAD);
        VX(RdcuUacDetectPacket(&d, &r, b, 16, 13, 4, 4) == UAC_FEEDBACK_BAD);
        VX(RdcuUacDetectPacket(&d, &r, b, 16, 0, 5, 4) == UAC_FEEDBACK_BAD);
        Put(b, 6u << 16, 4);
        VX(RdcuUacDetectPacket(&d, &r, b, 16, 0, 4, 3) == UAC_FEEDBACK_BAD && !r.FeedbackActive);
        Put(b, 6u << 14, 4);
        for (i = 0; i < 4; i++)
            VX(RdcuUacDetectPacket(&d, &r, b, 16, 4 * i, 4, 4) == (on && i >= 2 ? UAC_FEEDBACK_VALUE : UAC_FEEDBACK_BAD));
        VX(RdcuUacDetectPacket(&d, &r, b, 16, 0, 0, 4) == (on ? UAC_FEEDBACK_KEEPALIVE : UAC_FEEDBACK_EMPTY));
    }
    /* Off is exactly the function without it, over every byte of a value. */
    VX(RdcuUacRateInitialize(&r, 48000, 1, 1, 4, 400));
    q = r; RdcuUacDetectInit(&d, 0);
    for (i = 0; i < 4 * 256; i++) {
        Put(b, 6u << 16, 4); b[i / 256] = (unsigned char)i;
        for (v = 0; v <= 4; v++)
            VX(RdcuUacDetectFeedback(&d, &r, b, v) == RdcuUacRateFeedback(&q, b, v) && !memcmp(&r, &q, sizeof(r)));
    }
}

/* -- implicit feedback (questions 352 and 441) ------------------------------- */

/* Playback on interface 1 alternate 1, asynchronous with no feedback endpoint,
 * and capture with an implicit feedback endpoint. */
static VXL Implicit(void)
{
    VXL l = VxPlain();
    l.Extra = 0; l.Capture = 1; l.CapAttr = 0x25;
    return l;
}

static unsigned int OpenIt(void)
{
    VX(RdcuUacOpen(VxB, VxN, 0, 1, &O, &D) == UAC_OK);
    return D.AltCount;
}

static const UAC_ALT *Out(void)
{
    unsigned int i;
    for (i = 0; i < D.AltCount; i++) if (!(D.Alt[i].DataEndpoint & 0x80)) return &D.Alt[i];
    return &D.Alt[0];
}

static UAC_ALT *In(void)
{
    unsigned int i;
    for (i = 0; i < D.AltCount; i++) if (D.Alt[i].DataEndpoint & 0x80) return &D.Alt[i];
    return &D.Alt[0];
}

static void Pairing(void)
{
    VXL l = Implicit();
    UAC_FORMAT f[4];
    UAC_ALT *c, saved;
    unsigned int index, i;
    static const char *sets[3] = { "sbx4-config0", "alc4080-config0", "cx31993m-config0" };

    Vx2(&l); VX(OpenIt() == 2);
    /* Off until the host turns it on. */
    VX(RdcuUacPlanWhy(Out(), 1) == UAC_WHY_NO_FEEDBACK && RdcuUacPlanFormats(&D, 0, 1, f, 4) == 0);
    VX(RdcuUacImplicitPair(&D, 1) == 1);
    VX(Out()->SyncInterface == 2 && Out()->SyncAlternate == 1 && Out()->SyncEndpoint == 0x83 && Out()->SyncFrame == 4);
    VX(RdcuUacPlanWhy(Out(), 1) == 0 && RdcuUacPlanFormats(&D, 0, 1, f, 4) == 1);
    VX(RdcuUacPlanPick(&D, 0, 1, 2, 2, 16, UAC_PLAN_ANY_CONFIG, 48000, 1, &index) == UAC_OK);
    VX(In()->SyncEndpoint == 0);
    RdcuUacImplicitUnpair(&D);
    VX(RdcuUacPlanWhy(Out(), 1) == UAC_WHY_NO_FEEDBACK && !Out()->SyncEndpoint && !Out()->SyncInterface);

    /* Not a source: each condition alone. */
    c = In(); saved = *c;
    c->Attributes = 0x05; VX(RdcuUacImplicitPair(&D, 1) == 0); *c = saved;      /* data usage */
    c->Attributes = 0x15; VX(RdcuUacImplicitPair(&D, 1) == 0); *c = saved;      /* feedback usage */
    c->Attributes = 0x29; VX(RdcuUacImplicitPair(&D, 1) == 0); *c = saved;      /* adaptive */
    c->Interval = 2; VX(RdcuUacImplicitPair(&D, 1) == 0); *c = saved;
    c->Terminal = 9; VX(RdcuUacImplicitPair(&D, 1) == 0); *c = saved;           /* no clock */
    VX(RdcuUacImplicitPair(&D, 1) == 1);
    c->Interface = 1; c->DataEndpoint = 0x81;                                   /* one interface cannot be both, */
    VX(RdcuUacImplicitPair(&D, 1) == 0 && !Out()->SyncEndpoint); *c = saved;    /* and a pairing is not kept */
    c->Interface = 3; VX(RdcuUacImplicitPair(&D, 1) == 0);                      /* not the next one, */
    c->DataEndpoint = 0x81; VX(RdcuUacImplicitPair(&D, 1) == 1 && Out()->SyncInterface == 3); *c = saved;   /* but its number */
    c->Alternate = 4; VX(RdcuUacImplicitPair(&D, 1) == 1 && Out()->SyncAlternate == 4); *c = saved;         /* the only one */
    c->MaxPacket = 0x1c00; VX(RdcuUacImplicitPair(&D, 1) == 0); *c = saved;     /* what is not run does not pace */
    c->FormatTag = 0; VX(RdcuUacImplicitPair(&D, 1) == 1); *c = saved;          /* its encoding does not matter */
    /* The playback side: another synchronisation, a feedback endpoint of its
     * own, a function of 1.0: nothing is paired. */
    for (i = 0; i < D.AltCount; i++) if (!(D.Alt[i].DataEndpoint & 0x80)) {
        saved = D.Alt[i];
        D.Alt[i].Attributes = 0x09; VX(RdcuUacImplicitPair(&D, 1) == 0); D.Alt[i] = saved;
        D.Alt[i].FeedbackEndpoint = 0x81; VX(RdcuUacImplicitPair(&D, 1) == 0); D.Alt[i] = saved;
    }
    D.Version = 1; VX(RdcuUacImplicitPair(&D, 1) == 0); D.Version = 2;
    VX(RdcuUacImplicitPair(0, 1) == 0);
    /* Several alternates of one interface: the one of its number, else none. */
    D.Alt[D.AltCount] = *In(); D.Alt[D.AltCount++].Alternate = 2;
    VX(RdcuUacImplicitPair(&D, 1) == 1 && Out()->SyncAlternate == 1);
    In()->Alternate = 3;
    VX(RdcuUacImplicitPair(&D, 1) == 0);
    In()->Alternate = 1;
    /* Two interfaces whose endpoint has its number: none by the number; the next one then. */
    D.Alt[D.AltCount] = *In(); D.Alt[D.AltCount].Interface = 5; D.Alt[D.AltCount++].DataEndpoint = 0x81;
    VX(RdcuUacImplicitPair(&D, 1) == 1 && Out()->SyncInterface == 5);
    D.Alt[D.AltCount] = *In(); D.Alt[D.AltCount].Interface = 6; D.Alt[D.AltCount++].DataEndpoint = 0x81;
    VX(RdcuUacImplicitPair(&D, 1) == 1 && Out()->SyncInterface == 2);

    /* Another clock: no. */
    l = Implicit(); l.Clock = 3; Vx2(&l); VX(OpenIt() == 2);
    VX(RdcuUacImplicitPair(&D, 1) == 1);
    for (i = 0; i < VxN; i += VxB[i])
        if (VxB[i + 1] == 0x24 && VxB[i + 2] == 3 && VxB[i] == 12 && VxB[i + 3] == 22) VxB[i + 8] = 40;
    VX(OpenIt() == 2 && RdcuUacImplicitPair(&D, 1) == 0);

    /* 1.0, and the captured sets: the X4's playback has feedback of its own,
     * the cx31993m's is adaptive, so none is paired there. */
    Vx1(0x09, 0, 0);
    VX(RdcuUacOpen(VxB, VxN, 0, 0, &O, &D) == UAC_OK && RdcuUacImplicitPair(&D, 0) == 0 && D.AltCount == 1);
    for (i = 0; i < 3; i++) {
        index = VxHex(sets[i], Cap, sizeof(Cap));
        VX(RdcuUacFirst(Cap, index, &l.Outs) == UAC_OK);
        VX(RdcuUacOpen(Cap, index, l.Outs, 1, &O, &D) == UAC_OK);
        VX(RdcuUacImplicitPair(&D, 1) == 0);
    }
}

static void Mirror(void)
{
    static UAC_IMPLICIT s;
    UAC_RATE r, q;
    unsigned int i, n, sum, sent, count, seed = 1;
    int ppm;
    unsigned int phase;

    VX(RdcuUacRateInitialize(&r, 44100, 1, 1, 4, 400));
    VX(!RdcuUacImplicitInit(&s, &r, 0) && !RdcuUacImplicitInit(0, &r, 4) && !RdcuUacImplicitInit(&s, 0, 4));
    r.FeedbackActive = 1; VX(!RdcuUacImplicitInit(&s, &r, 4)); r.FeedbackActive = 0;
    r.Ready = 0; VX(!RdcuUacImplicitInit(&s, &r, 4)); r.Ready = 1;
    /* Packet by packet, at -1000, 0 and +1000 ppm over 10 s, 24 packets of
     * lead-in at the nominal cadence; the totals differ by the lead-in alone. */
    for (ppm = -1000; ppm <= 1000; ppm += 1000) {
        VX(RdcuUacRateInitialize(&r, 44100, 1, 1, 4, 400)); q = r;
        VX(RdcuUacImplicitInit(&s, &r, 6));
        for (i = sum = 0; i < 24; i++) {
            n = RdcuUacImplicitNextBytes(&s); sum += n;
            VX(n == RdcuUacRateNextBytes(&q));
        }
        for (i = phase = sent = 0; i < 80000; i++) {
            phase += (unsigned int)(5512500 + 5512 * ppm / 1000);   /* millionths of a frame a microframe */
            count = phase / 1000000; phase %= 1000000;
            VX(RdcuUacImplicitCapture(&s, 1, count * 6) == 1);
            n = RdcuUacImplicitNextBytes(&s);
            VX(n == count * 4);
            sent += n / 4;
        }
        VX(s.Mirrored == 80000 && s.Filled == 24 && !s.Refused && !s.Dropped && s.Count == 0);
        VX((int)sent >= 440999 + 441 * ppm / 1000 && (int)sent <= 441001 + 441 * ppm / 1000);
    }
    /* Order is kept through the ring's end. */
    VX(RdcuUacRateInitialize(&r, 44100, 1, 1, 4, 400) && RdcuUacImplicitInit(&s, &r, 4));
    for (i = 0; i < 3000; i++) {
        for (n = 0; n < 7; n++) VX(RdcuUacImplicitCapture(&s, 1, 4 * (5 + ((i + n) & 1))));
        for (n = 0; n < 7; n++) VX(RdcuUacImplicitNextBytes(&s) == 4 * (5 + ((i + n) & 1)));
    }
    /* What is not a count keeps its place, filled at the nominal cadence. */
    VX(RdcuUacRateInitialize(&r, 48000, 1, 1, 4, 400) && RdcuUacImplicitInit(&s, &r, 4));
    VX(RdcuUacImplicitCapture(&s, 1, 20) && !RdcuUacImplicitCapture(&s, 0, 24) && RdcuUacImplicitCapture(&s, 1, 28));
    VX(!RdcuUacImplicitCapture(&s, 1, 26) && !RdcuUacImplicitCapture(&s, 1, 0) && !RdcuUacImplicitCapture(&s, 1, 32));
    VX(!RdcuUacImplicitCapture(&s, 1, 16) && RdcuUacImplicitCapture(&s, 1, 24) && s.Refused == 5);
    VX(RdcuUacImplicitNextBytes(&s) == 20 && RdcuUacImplicitNextBytes(&s) == 24 && RdcuUacImplicitNextBytes(&s) == 28);
    for (i = 0; i < 5; i++) VX(RdcuUacImplicitNextBytes(&s) == 24);
    VX(s.Filled == 5 && s.Mirrored == 3 && s.Count == 0);
    /* The playback endpoint's capacity, at one frame under what is captured. */
    VX(RdcuUacRateInitialize(&r, 48000, 1, 1, 4, 24) && RdcuUacImplicitInit(&s, &r, 4));
    VX(RdcuUacImplicitCapture(&s, 1, 24) && !RdcuUacImplicitCapture(&s, 1, 28));
    /* A full queue drops its oldest; hostile lengths are never sent on. */
    VX(RdcuUacRateInitialize(&r, 48000, 1, 1, 4, 400) && RdcuUacImplicitInit(&s, &r, 4));
    for (i = 0; i < UAC_IMPLICIT_QUEUE; i++) VX(RdcuUacImplicitCapture(&s, 1, 24));
    VX(s.Dropped == 0 && RdcuUacImplicitCapture(&s, 1, 28) && s.Dropped == 1 && s.Count == UAC_IMPLICIT_QUEUE);
    for (i = 1; i < UAC_IMPLICIT_QUEUE; i++) VX(RdcuUacImplicitNextBytes(&s) == 24);
    VX(RdcuUacImplicitNextBytes(&s) == 28 && s.Count == 0);
    for (i = 0; i < 20000; i++) {
        seed = seed * 1103515245u + 12345u;
        (void)RdcuUacImplicitCapture(&s, (int)(seed >> 30), seed);
        (void)RdcuUacImplicitCapture(&s, 1, (seed >> 16) & 63);
        n = RdcuUacImplicitNextBytes(&s);
        VX(n >= 20 && n <= 28 && n % 4 == 0);
    }
    /* Loss is the same deadline: counts are its usable feedback. */
    {
        UAC_LOSS l;
        RdcuUacLossInit(&l, UAC_LOSS_PLAY, 1, 1, 0);
        VX(RdcuUacRateInitialize(&r, 48000, 1, 1, 4, 400) && RdcuUacImplicitInit(&s, &r, 4));
        if (RdcuUacImplicitCapture(&s, 1, 24)) (void)RdcuUacLossValue(&l, 0, 1);
        VX(l.Active);
        for (i = 0; i < 60; i++) {
            if (!RdcuUacImplicitCapture(&s, 1, 0)) RdcuUacLossBad(&l, 32);
            RdcuUacLossData(&l, 2 + i, 4000);
        }
        VX(RdcuUacLossCheck(&l, (UAC_WATCH_TICK)240 * MS) == UAC_LOSS_BEGAN);
    }
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_ARGS(rdcuauvnBody)
{
    if (argc != 2) { printf("usage: rdcuauvn <tests/host/captured>\n"); return 2; }
    VxDir = argv[1];
    Loss();
    Detect();
    Pairing();
    Mirror();
    if (VxFailed) { printf("FAIL rdcuauvn: %u of %u checks\n", VxFailed, VxChecks); return 1; }
    printf("PASS rdcuauvn: %u checks\n", VxChecks);
    return 0;
}
