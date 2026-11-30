/*
 * rdcuautf.c - the host test of the PortCls front end's pure part
 * (src/class/audio/rdcuaufe.c; design record 0043, section 12.10): over
 * the arrived modules and functions of the test's own parsed by the core's
 * parsers (rdcuaudv.h), a high-speed USB Audio 2.0 one with asynchronous
 * OUT alternates of 16 and 24 bits and an IN one, and a full-speed USB
 * Audio 1.0 one with a PCM and an A-law alternate.
 *
 * Read: the terminal and its jack; the formats offered, a rate a pick
 * refuses dropped for one format and kept for the other, a converted
 * format after the native one at the rate only it carries; the ranges'
 * order and count; the intersection's answers, plain and extensible, a
 * client range refused; the format parse and its refusals; the lookup,
 * exact bits, then the container, positions; the start each format asks;
 * the ring's cursors, its position and notifications across a wrap, a
 * smaller buffer size, STOP, capture's writes; a capture stream read as
 * WaveCyclic reads it, every byte once; the ring's sizes and the
 * bound given the engine; the conversion through
 * the ring both ways against the core's own conversion; the time
 * arithmetic against a 64-bit reference; the graphs, the capture-only
 * stub and the categories; the remove hold's three rules at their edges.
 *
 * A host test's code: it uses the C library. C89.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <string.h>
#include "rdcuaufe.h"
#include "rdcuaudv.h"
#include "rdcuaucv.h"

#ifdef _MSC_VER
typedef unsigned __int64 U64;
#define C64(x) x##ui64
#else
typedef unsigned long long U64;
#define C64(x) x##ULL
#endif

static int Checks;
static int Failures;

#define CHECK(c, what) Check((c) ? 1 : 0, what, __LINE__)

static void Check(int ok, const char *what, int line)
{
    Checks++;
    if (!ok) {
        Failures++;
        printf("FAIL line %d: %s\n", line, what);
    }
}

/* USB Audio 2.0, high speed: clock 30; playback terminal 14 to a speaker,
   alternates 1 (16 bits in 2 bytes) and 2 (24 bits in 3), each an
   asynchronous OUT endpoint of 200 bytes with its feedback; capture from
   a microphone to terminal 21, 16 bits, an asynchronous IN endpoint. */
static const UAC_BYTE D2[] = {
    /* 0 */ 9, 2, 15, 1, 3, 1, 0, 0x80, 50,
    /* 9: IAD */ 8, 0x0B, 0, 3, 1, 0, 0x20, 0,
    /* 17: AudioControl */ 9, 4, 0, 0, 0, 1, 1, 0x20, 0,
    /* 26: header, 2.00, 75 bytes */ 9, 0x24, 1, 0x00, 0x02, 0x04, 75, 0, 0,
    /* 35: clock source 30 */ 8, 0x24, 0x0A, 30, 0x03, 0x07, 0, 0,
    /* 43: input terminal 14, USB streaming */ 17, 0x24, 2, 14, 0x01, 0x01, 0, 30, 2, 3, 0, 0, 0, 0, 0, 0, 0,
    /* 60: output terminal 15, speaker */ 12, 0x24, 3, 15, 0x01, 0x03, 0, 14, 30, 0, 0, 0,
    /* 72: input terminal 20, microphone */ 17, 0x24, 2, 20, 0x01, 0x02, 0, 30, 2, 3, 0, 0, 0, 0, 0, 0, 0,
    /* 89: output terminal 21, USB streaming */ 12, 0x24, 3, 21, 0x01, 0x01, 0, 20, 30, 0, 0, 0,
    /* 101: playback, alternate 0 */ 9, 4, 1, 0, 0, 1, 2, 0x20, 0,
    /* 110: alternate 1 */ 9, 4, 1, 1, 2, 1, 2, 0x20, 0,
    16, 0x24, 1, 14, 0, 1, 1, 0, 0, 0, 2, 3, 0, 0, 0, 0,
    6, 0x24, 2, 1, 2, 16,
    7, 5, 0x01, 0x05, 200, 0, 1,
    8, 0x25, 1, 0, 0, 0, 0, 0,
    7, 5, 0x81, 0x11, 4, 0, 4,
    /* 163: alternate 2, 24 bits */ 9, 4, 1, 2, 2, 1, 2, 0x20, 0,
    16, 0x24, 1, 14, 0, 1, 1, 0, 0, 0, 2, 3, 0, 0, 0, 0,
    6, 0x24, 2, 1, 3, 24,
    7, 5, 0x01, 0x05, 200, 0, 1,
    8, 0x25, 1, 0, 0, 0, 0, 0,
    7, 5, 0x81, 0x11, 4, 0, 4,
    /* 216: capture, alternate 0 */ 9, 4, 2, 0, 0, 1, 2, 0x20, 0,
    /* 225: alternate 1 */ 9, 4, 2, 1, 1, 1, 2, 0x20, 0,
    16, 0x24, 1, 21, 0, 1, 1, 0, 0, 0, 2, 3, 0, 0, 0, 0,
    6, 0x24, 2, 1, 2, 16,
    7, 5, 0x82, 0x05, 200, 0, 1,
    8, 0x25, 1, 0, 0, 0, 0, 0
};

/* USB Audio 1.0, full speed: playback terminal 1 to a speaker; alternate
   1 PCM, two channels of 16 bits at 48 kHz; alternate 2 A-law, two
   channels of 8 bits in 1 byte at 8 and 48 kHz (its 48 kHz the PCM
   alternate's already, so offered at 8 kHz only); both adaptive OUT
   endpoints. */
static const UAC_BYTE D1[] = {
    /* 0 */ 9, 2, 146, 0, 2, 1, 0, 0x80, 50,
    /* 9: AudioControl */ 9, 4, 0, 0, 0, 1, 1, 0, 0,
    /* 18: header, 1.00, 30 bytes, interface 1 */ 9, 0x24, 1, 0x00, 0x01, 30, 0, 1, 1,
    /* 27: input terminal 1, USB streaming */ 12, 0x24, 2, 1, 0x01, 0x01, 0, 2, 3, 0, 0, 0,
    /* 39: output terminal 2, speaker */ 9, 0x24, 3, 2, 0x01, 0x03, 0, 1, 0,
    /* 48: alternate 0 */ 9, 4, 1, 0, 0, 1, 2, 0, 0,
    /* 57: alternate 1, PCM */ 9, 4, 1, 1, 1, 1, 2, 0, 0,
    7, 0x24, 1, 1, 1, 1, 0,
    11, 0x24, 2, 1, 2, 2, 16, 1, 0x80, 0xBB, 0x00,
    9, 5, 0x01, 0x09, 200, 0, 1, 0, 0,
    7, 0x25, 1, 0x01, 0, 0, 0,
    /* 100: alternate 2, A-law */ 9, 4, 1, 2, 1, 1, 2, 0, 0,
    7, 0x24, 1, 1, 1, 4, 0,
    14, 0x24, 2, 1, 2, 1, 8, 2, 0x40, 0x1F, 0x00, 0x80, 0xBB, 0x00,
    9, 5, 0x01, 0x09, 200, 0, 1, 0, 0,
    7, 0x25, 1, 0x01, 0, 0, 0
};

static UAC_DESC Desc2, Desc1;
static UAC1_DESC Work1;
static RDCUAU_FE_DIR Out2, In2, Out1;

static void Open(void)
{
    static const unsigned long rates2[4] = { 44100, 48000, 96000, 384000 };
    static const unsigned long rates1[2] = { 8000, 48000 };

    CHECK(RdcuUacOpen(D2, sizeof(D2), 0, 1, &Work1, &Desc2) == UAC_OK, "open: the 2.0 function");
    CHECK(RdcuUacOpen(D1, sizeof(D1), 0, 0, &Work1, &Desc1) == UAC_OK, "open: the 1.0 function");
    RdcuAuFeLearn(&Desc2, 0, 1, rates2, 4, &Out2);
    RdcuAuFeLearn(&Desc2, 1, 1, rates2, 4, &In2);
    RdcuAuFeLearn(&Desc1, 0, 0, rates1, 2, &Out1);
}

static void TestLearn(void)
{
    RDCUAU_FE_DIR none;
    static const unsigned long one[1] = { 48000 };

    CHECK(Out2.Terminal == 14 && Out2.Jack == 0x0301 && In2.Terminal == 21 && In2.Jack == 0x0201,
          "learn: each direction's terminal and its jack");
    CHECK(Out2.Count == 2 && Out2.Format[0].Subslot == 2 && Out2.Format[1].Subslot == 3 &&
          Out2.Format[1].Bits == 24, "learn: the 16-bit and the 24-bit formats, in descriptor order");
    CHECK(Out2.RateCount[0] == 4 && Out2.Rate[0][3] == 384000, "learn: 384 kHz fits 200 bytes at 16 bits");
    CHECK(Out2.RateCount[1] == 3 && Out2.Rate[1][2] == 96000, "learn: 384 kHz dropped at 24 bits, the pick refusing it");
    CHECK(In2.Count == 1 && In2.Capture == 1 && In2.RateCount[0] == 4, "learn: capture's one format");
    CHECK(Out1.Count == 2 && Out1.Format[0].FormatTag == UAC_TAG_PCM && Out1.RateCount[0] == 1 &&
          Out1.Rate[0][0] == 48000, "learn 1.0: PCM at the rate its alternate lists, 8 kHz dropped");
    CHECK(Out1.Format[1].FormatTag == UAC_TAG_ALAW && Out1.Format[1].Subslot == 2 && Out1.Format[1].Bits == 16 &&
          Out1.Format[1].WireSubslot == 1 && Out1.RateCount[1] == 1 && Out1.Rate[1][0] == 8000,
          "learn 1.0: A-law after it, offered as 16-bit PCM, at 8 kHz only, 48 kHz the PCM alternate's");
    RdcuAuFeLearn(&Desc1, 1, 0, one, 1, &none);
    CHECK(none.Terminal == 0 && none.Count == 0 && none.Ranges == 0, "learn: a direction the function lacks has no pin");
    RdcuAuFeLearn(&Desc1, 0, 0, one, 1, &none);
    CHECK(none.Count == 1 && none.Format[0].FormatTag == UAC_TAG_PCM, "learn 1.0: A-law with no rate PCM does not carry left out");
}

static void TestRanges(void)
{
    CHECK(Out2.Ranges == 7, "ranges: one for each format and rate");
    CHECK(Out2.Range[0].Rate == 48000 && Out2.Range[1].Rate == 44100 && Out2.Range[2].Rate == 96000 &&
          Out2.Range[3].Rate == 384000 && Out2.Range[0].Format == 0, "ranges: playback 48 kHz, 44.1 kHz, then ascending");
    CHECK(Out2.Range[4].Format == 1 && Out2.Range[4].Rate == 48000 && Out2.Range[6].Rate == 96000,
          "ranges: the second format after the first");
    CHECK(In2.Ranges == 4 && In2.Range[0].Rate == 44100 && In2.Range[1].Rate == 48000,
          "ranges: capture ascending");
}

static void TestOffer(void)
{
    RDCUAU_FE_OFFER o;

    CHECK(RdcuAuFeOffer(&Out2, 0, &o) && o.Channels == 2 && o.Container == 16 && o.Bits == 16 &&
          o.Rate == 48000 && o.Mask == 3 && !o.Extensible, "offer: 16 bits on the front pair, plain");
    CHECK(RdcuAuFeOffer(&Out2, 4, &o) && o.Container == 24 && o.Extensible, "offer: 24 bits, extensible");
    CHECK(!RdcuAuFeOffer(&Out2, 7, &o), "offer: no such range");
    CHECK(RdcuAuFeOffer(&Out2, 0, &o) && RdcuAuFeAdmit(&o, 2, 16, 16, 44100, 48000),
          "admit: a client range that holds it");
    CHECK(!RdcuAuFeAdmit(&o, 1, 16, 16, 44100, 48000) && !RdcuAuFeAdmit(&o, 2, 24, 32, 44100, 48000) &&
          !RdcuAuFeAdmit(&o, 2, 16, 16, 8000, 44100), "admit: channels, bits or rates outside refused");
    CHECK(RdcuAuFeAdmit(&o, 0xFFFFFFFFUL, 8, 32, 8000, 384000), "admit: any channels");
}

static void Wave(RDCUAU_FE_WAVE *w, unsigned long tag, unsigned long ch, unsigned long bits, unsigned long rate)
{
    memset(w, 0, sizeof(*w));
    w->Tag = tag;
    w->Channels = ch;
    w->Bits = bits;
    w->Rate = rate;
    w->BlockAlign = ch * (bits / 8);
    w->AvgBytes = rate * w->BlockAlign;
    if (tag == RDCUAU_FE_TAG_EXTENSIBLE) {
        w->CbSize = 22;
        w->Room = 22;
        w->ValidBits = bits;
        w->SubPcm = 1;
    }
}

static void TestParse(void)
{
    RDCUAU_FE_WAVE w;
    RDCUAU_FE_PCM p;

    Wave(&w, RDCUAU_FE_TAG_PCM, 2, 16, 48000);
    CHECK(RdcuAuFeParse(&w, &p) && p.Channels == 2 && p.Bits == 16 && p.Container == 16 &&
          p.Mask == RDCUAU_FE_NO_MASK && p.BytesPerSecond == 192000, "parse: plain PCM");
    w.BlockAlign = 2;
    w.AvgBytes = w.Rate * w.BlockAlign;
    CHECK(!RdcuAuFeParse(&w, &p), "parse: a block align that does not fit refused, its byte rate agreeing");
    Wave(&w, RDCUAU_FE_TAG_PCM, 2, 16, 48000);
    w.AvgBytes++;
    CHECK(!RdcuAuFeParse(&w, &p), "parse: a byte rate that does not fit refused");
    Wave(&w, RDCUAU_FE_TAG_PCM, 2, 8, 48000);
    CHECK(!RdcuAuFeParse(&w, &p), "parse: 8 bits refused");
    Wave(&w, RDCUAU_FE_TAG_PCM, 2, 16, 7999);
    CHECK(!RdcuAuFeParse(&w, &p), "parse: under 8 kHz refused");
    Wave(&w, RDCUAU_FE_TAG_PCM, 2, 16, 48000);
    w.CbSize = 2;
    w.Room = 2;
    CHECK(!RdcuAuFeParse(&w, &p), "parse: plain PCM with extra bytes refused");
    Wave(&w, RDCUAU_FE_TAG_EXTENSIBLE, 2, 24, 48000);
    w.ValidBits = 20;
    w.Mask = 3;
    CHECK(RdcuAuFeParse(&w, &p) && p.Bits == 20 && p.Container == 24 && p.Mask == 3, "parse: extensible, 20 of 24 bits");
    w.SubPcm = 0;
    CHECK(!RdcuAuFeParse(&w, &p), "parse: an extensible format not PCM refused");
    w.SubPcm = 1;
    w.Mask = 7;
    CHECK(!RdcuAuFeParse(&w, &p), "parse: more positions than channels refused");
    w.Mask = 3;
    w.Room = 21;
    CHECK(!RdcuAuFeParse(&w, &p), "parse: an extensible part the format does not hold refused");
    w.Room = 22;
    w.ValidBits = 25;
    CHECK(!RdcuAuFeParse(&w, &p), "parse: valid bits above the container refused");
}

static void Pcm(RDCUAU_FE_PCM *p, unsigned long ch, unsigned long bits, unsigned long container,
                unsigned long rate, unsigned long mask)
{
    p->Channels = ch;
    p->Bits = bits;
    p->Container = container;
    p->Rate = rate;
    p->BlockAlign = ch * container / 8;
    p->BytesPerSecond = rate * p->BlockAlign;
    p->Mask = mask;
}

static void TestLookup(void)
{
    RDCUAU_FE_PCM p;
    RDCUAU_FE_START s;
    RDCUAU_FE_WIRE w;

    Pcm(&p, 2, 16, 16, 48000, RDCUAU_FE_NO_MASK);
    CHECK(RdcuAuFeLookup(&Out2, &p) == 0, "lookup: 16 bits at 48 kHz");
    Pcm(&p, 2, 24, 24, 96000, 3);
    CHECK(RdcuAuFeLookup(&Out2, &p) == 1, "lookup: 24 bits on the device's positions");
    Pcm(&p, 2, 20, 24, 48000, 0);
    CHECK(RdcuAuFeLookup(&Out2, &p) == 1, "lookup: playback of fewer valid bits takes the container");
    Pcm(&p, 2, 24, 24, 384000, 3);
    CHECK(RdcuAuFeLookup(&Out2, &p) == -1, "lookup: a rate the format does not run at");
    Pcm(&p, 2, 16, 16, 48000, 0x30);
    CHECK(RdcuAuFeLookup(&Out2, &p) == -1, "lookup: positions other than the device's");
    Pcm(&p, 2, 12, 16, 48000, 3);
    CHECK(RdcuAuFeLookup(&In2, &p) == -1, "lookup: capture with no room for the device's bits");
    Pcm(&p, 2, 16, 16, 44100, 3);
    CHECK(RdcuAuFeLookup(&In2, &p) == 0, "lookup: capture");
    Pcm(&p, 1, 16, 16, 48000, RDCUAU_FE_NO_MASK);
    CHECK(RdcuAuFeLookup(&Out2, &p) == -1, "lookup: other channels");

    Pcm(&p, 2, 24, 24, 96000, 3);
    CHECK(RdcuAuFeStartOf(&Out2, 1, &p, &s, &w) && s.Capture == 0 && s.Terminal == 14 && s.Channels == 2 &&
          s.Subslot == 3 && s.Bits == UAC_PLAN_BITS(UAC_TAG_PCM, 24) && s.ChannelConfig == 3 && s.Rate == 96000,
          "start: the 24-bit format at its rate");
    CHECK(w.Tag == UAC_TAG_PCM && w.WireFrame == 6 && w.RingFrame == 6, "start: nothing converted");
    Pcm(&p, 2, 16, 16, 8000, RDCUAU_FE_NO_MASK);
    CHECK(RdcuAuFeLookup(&Out1, &p) == 1, "lookup 1.0: A-law at 8 kHz");
    CHECK(RdcuAuFeStartOf(&Out1, 1, &p, &s, &w) && s.Subslot == 1 && s.Bits == UAC_PLAN_BITS(UAC_TAG_ALAW, 8) &&
          s.Rate == 8000 && w.Tag == UAC_TAG_ALAW && w.WireFrame == 2 && w.RingFrame == 4,
          "start 1.0: the wire's subslot and A-law's tag in the bits");
    CHECK(!RdcuAuFeStartOf(&Out1, 2, &p, &s, &w) && !RdcuAuFeStartOf(&Out1, -1, &p, &s, &w),
          "start: no such format");
}

static void TestRing(void)
{
    static unsigned char buf[1000];
    unsigned char out[1200], in[1200];
    RDCUAU_FE_RING r;
    unsigned long i, bytes;
    int ok;

    for (i = 0; i < sizeof(buf); i++)
        buf[i] = (unsigned char)(i * 7 + 1);
    RdcuAuFeRingInit(&r, 1000, 4, 1000);
    CHECK(r.Used == 1000 && r.NotifyBytes == 40 && RdcuAuFeRingPosition(&r, 0) == 0, "ring: a notification every 10 ms");
    RdcuAuFeRingFill(&r, buf, out, 600);
    ok = 1;
    for (i = 0; i < 600; i++)
        if (out[i] != (unsigned char)(i * 7 + 1) || buf[i] != 0)
            ok = 0;
    CHECK(ok && r.Filled == 600 && RdcuAuFeRingPosition(&r, 0) == 600,
          "ring: a fill takes its bytes and clears them; the position is the fetch cursor");
    RdcuAuFeRingFill(&r, buf, out, 600);
    CHECK(r.Filled == 200 && out[399] == (unsigned char)(999 * 7 + 1) && out[400] == 0 &&
          RdcuAuFeRingPosition(&r, 0) == 200, "ring: the fetch cursor wraps, a byte not written again is silence");
    CHECK(RdcuAuFeRingComplete(&r, 600, 2) == 1 && r.Completed == 600 && r.Errors == 2 &&
          RdcuAuFeRingPosition(&r, 0) == 200, "ring: a completion notifies, the position stays the fetch cursor");
    CHECK(RdcuAuFeRingComplete(&r, 30, 0) == 0 && RdcuAuFeRingComplete(&r, 10, 0) == 1,
          "ring: notifications at their spacing");
    CHECK(RdcuAuFeRingComplete(&r, 400, 0) == 1 && r.Completed == 40, "ring: the completion count wraps");
    RdcuAuFeRingSetUsed(&r, 502);
    CHECK(r.Used == 500 && r.Filled == 200 && r.Completed == 40, "ring: a smaller buffer size, whole frames");
    RdcuAuFeRingSetUsed(&r, 150);
    CHECK(r.Used == 148 && r.Filled == 52 && r.Completed == 40, "ring: the cursors kept inside it");
    CHECK(RdcuAuFeRingNotify(&r, 1000, 0, &bytes) == 10 && bytes == 40 &&
          RdcuAuFeRingNotify(&r, 1000, 5000, &bytes) == 1000 && bytes == 4000, "ring: the notification's spacing bounded");
    buf[3] = 9;
    RdcuAuFeRingStop(&r, buf);
    CHECK(r.Filled == 0 && r.Completed == 0 && r.Errors == 0 && r.Pending == 0 && buf[3] == 0, "ring: STOP clears");

    /* capture: the write cursor, its writes notify */
    RdcuAuFeRingInit(&r, 1000, 4, 1000);
    for (i = 0; i < sizeof(in); i++)
        in[i] = (unsigned char)(i + 3);
    CHECK(RdcuAuFeRingWrite(&r, buf, in, 20) == 0 && RdcuAuFeRingWrite(&r, buf, in, 20) == 1,
          "capture: a notification once its spacing is written");
    CHECK(RdcuAuFeRingWrite(&r, buf, in, 980) == 1 && RdcuAuFeRingPosition(&r, 1) == 20 && r.Filled == 20 &&
          buf[19] == (unsigned char)(979 + 3), "capture: the write cursor wraps and is the position");
    CHECK(RdcuAuFeRingContains(&r, 990, 10) && !RdcuAuFeRingContains(&r, 990, 11) &&
          !RdcuAuFeRingContains(&r, 1001, 0), "ring: copies inside the buffer size only");
    r.Used = 0;
    memset(out, 1, 8);
    RdcuAuFeRingFill(&r, buf, out, 8);
    CHECK(out[0] == 0 && out[7] == 0 && RdcuAuFeRingWrite(&r, buf, in, 8) == 0,
          "ring: with no buffer size, silence out and nothing in");
}

static void TestSizes(void)
{
    RDCUAU_FE_RING r;
    RDCUAU_FE_WIRE pcm, alaw;

    CHECK(RdcuAuFeRingSize(192000, 4, 32) == 16384, "size: 32 ms at its floor of 16 KB");
    CHECK(RdcuAuFeRingSize(192000, 4, 64) == 12000 + 7680, "size: 64 ms, 5/4 of the 32 above");
    CHECK(RdcuAuFeRingSize(192000, 4, 128) == 35040 && RdcuAuFeRingSize(192000, 4, 1000) == 35040,
          "size: 128 ms, and a reading above it as 128");
    CHECK(RdcuAuFeRingSize(49152000, 128, 32) == 1048576, "size: 1 MB at most");
    CHECK(RdcuAuFeRingSize(288000, 6, 64) % 6 == 0, "size: whole frames");
    pcm.Tag = UAC_TAG_PCM; pcm.WireSubslot = 2; pcm.Channels = 2; pcm.WireFrame = 4; pcm.RingFrame = 4;
    alaw.Tag = UAC_TAG_ALAW; alaw.WireSubslot = 1; alaw.Channels = 2; alaw.WireFrame = 2; alaw.RingFrame = 4;
    RdcuAuFeRingInit(&r, 24064, 4, 48000);
    CHECK(RdcuAuFeRingBound(&r, &pcm) == 24064, "bound: the buffer size");
    CHECK(RdcuAuFeRingBound(&r, &alaw) == 12032, "bound: in wire bytes");
    RdcuAuFeRingSetUsed(&r, 2);
    CHECK(RdcuAuFeRingBound(&r, &pcm) == 1, "bound: no whole frame, 1, which the engine refuses");
}

/* Capture read as PortCls's WaveCyclic reads it (finding F9, record
   0063): a service asks the position and copies from its own offset
   up to it, across the wrap, at most one notification frame when capped.
   Delay one service in four until just after the next notification.
   The X4's stream: 96 bytes a packet, eight
   packets a transfer, 48 kHz stereo 16-bit, ten seconds. Every byte
   written reaches the reader, in order, once. */
static unsigned long CapRead(RDCUAU_FE_RING *r, const unsigned char *buf, unsigned long *off,
                             unsigned long cap, unsigned long *seq, int *ok)
{
    unsigned long pos = RdcuAuFeRingPosition(r, 1), n, part, got = 0;

    n = pos >= *off ? pos - *off : r->Used - *off + pos;
    if (cap != 0 && n > cap)
        n = cap;
    while (n != 0) {
        part = r->Used - *off;
        if (part > n)
            part = n;
        if (!RdcuAuFeRingContains(r, *off, part))
            *ok = 0;
        for (; part != 0; part--, n--, got++) {
            if (buf[*off] != (unsigned char)(*seq % 251UL))
                *ok = 0;
            (*seq)++;
            if (++*off == r->Used)
                *off = 0;
        }
    }
    return got;
}

static void TestCaptureReader(void)
{
    static unsigned char buf[16384];
    static const unsigned long sizes[3] = { 0, 15360, 12000 };
    unsigned char pk[96];
    RDCUAU_FE_RING r;
    RDCUAU_FE_WIRE w;
    unsigned long k, cap, frame, off, seq, wrote, read, x, p, i, notes;
    unsigned long limited, services, got, ready;
    int catchup, service;
    int ok;

    memset(&w, 0, sizeof(w));
    w.Tag = UAC_TAG_PCM; w.WireSubslot = 2; w.Channels = 2; w.WireFrame = 4; w.RingFrame = 4;
    for (k = 0; k < 6; k++) {
        cap = k & 1;
        RdcuAuFeRingInit(&r, RdcuAuFeRingSize(192000, 4, 32), 4, 48000);
        (void)RdcuAuFeRingNotify(&r, 48000, 10, &frame);
        if (sizes[k / 2] != 0)
            RdcuAuFeRingSetUsed(&r, sizes[k / 2]);
        CHECK(r.Capacity <= sizeof(buf), "capture read: capacity fits the backing array");
        if (r.Capacity > sizeof(buf))
            return;
        memset(buf, 0, sizeof(buf));
        off = seq = wrote = read = notes = limited = services = 0;
        catchup = 0;
        ok = 1;
        for (x = 0; x < 2500; x++) {
            for (p = 0; p < 8; p++) {
                for (i = 0; i < sizeof(pk); i++)
                    pk[i] = (unsigned char)((wrote + i) % 251UL);
                wrote += sizeof(pk);
                ready = wrote - read;
                if (ready >= r.Used)
                    ok = 0;
                service = catchup;
                catchup = 0;
                if (RdcuAuFeData(&r, buf, &w, pk, sizeof(pk), 0)) {
                    notes++;
                    service = notes % 4 != 1;
                    catchup = notes % 4 == 2;
                }
                if (service) {
                    services++;
                    got = CapRead(&r, buf, &off, cap ? frame : 0, &seq, &ok);
                    if (cap && ready > frame && got == frame)
                        limited++;
                    if (got != (cap && ready > frame ? frame : ready))
                        ok = 0;
                    read += got;
                }
            }
        }
        CHECK(frame == 1920 && notes == wrote / frame, "capture read: a notification every 10 ms of data");
        CHECK(services == notes && !catchup, "capture read: all services ran");
        CHECK(!cap || limited != 0, "capture read: the cap left bytes pending");
        CHECK(ok && wrote == 1920000UL && read == wrote,
              "capture read: every byte written reaches a WaveCyclic-like reader, in order, once");
    }
}

static void TestConvert(void)
{
    static unsigned char buf[2000];
    unsigned char ring[1200], wire[600], want[600], back[1200], pcm[1200];
    RDCUAU_FE_RING r;
    RDCUAU_FE_WIRE w;
    unsigned long i, written;
    int ok;

    w.Tag = UAC_TAG_ALAW; w.WireSubslot = 1; w.Channels = 2; w.WireFrame = 2; w.RingFrame = 4;
    for (i = 0; i < 1200; i += 2) {
        ring[i] = (unsigned char)(i * 13);
        ring[i + 1] = (unsigned char)(i * 5 + 3);
    }
    RdcuAuFeRingInit(&r, 2000, 4, 8000);
    memcpy(buf, ring, 1200);
    /* 300 frames, more than one run of 128 samples */
    RdcuAuFeFill(&r, buf, &w, wire, 600);
    RdcuUacConvOut(UAC_TAG_ALAW, 1, ring, 600, want);
    CHECK(memcmp(wire, want, 600) == 0 && r.Filled == 1200, "fill: A-law out through the ring, every wire byte");
    CHECK(RdcuAuFeProgress(&r, &w, 600, 1) == 1 && r.Completed == 1200 && r.Errors == 1,
          "progress: wire bytes counted as the ring's frames");
    RdcuAuFeRingInit(&r, 2000, 4, 8000);
    memset(buf, 0, sizeof(buf));
    CHECK(RdcuAuFeData(&r, buf, &w, want, 601, &written) == 1 && written == 1200,
          "data: only converted whole frames counted, a notification owed");
    RdcuUacConvIn(UAC_TAG_ALAW, 1, want, 600, back);
    CHECK(memcmp(buf, back, 1200) == 0 && RdcuAuFeRingPosition(&r, 1) == 1200, "data: into the ring as 16-bit PCM");
    CHECK(RdcuAuFeData(&r, 0, &w, want, 600, &written) == 0 && written == 0,
          "data: no backing buffer, no bytes written");
    RdcuAuFeRingSetUsed(&r, 0);
    CHECK(RdcuAuFeData(&r, buf, &w, want, 600, &written) == 0 && written == 0,
          "data: zero used size, no bytes written");
    w.Tag = UAC_TAG_PCM; w.WireSubslot = 2; w.WireFrame = 4; w.RingFrame = 4;
    RdcuAuFeRingInit(&r, 2000, 4, 8000);
    memcpy(buf, ring, 1200);
    RdcuAuFeFill(&r, buf, &w, pcm, 1200);
    ok = memcmp(pcm, ring, 1200) == 0;
    CHECK(ok && RdcuAuFeProgress(&r, &w, 1200, 0) == 1 && r.Completed == 1200 && RdcuAuFeRingPosition(&r, 0) == 1200,
          "fill: PCM taken as it is, its bytes its own");
    CHECK(RdcuAuFeData(&r, buf, &w, pcm, 1200, &written) == 1 && written == 1200 &&
          RdcuAuFeRingPosition(&r, 1) == 400, "data: PCM bytes counted across a wrap");
}

static void TestTime(void)
{
    static const unsigned long rates[3] = { 192000, 1, 49152000 };
    static const U64 counts[5] = { 0, 1, 192000, C64(4294967296), C64(0x7FFFFFFF00000000) };
    unsigned long hi, lo, k, j;
    int ok = 1, fit;
    U64 want, got;

    CHECK(RdcuAuFeTime(0, 192000, 192000, &hi, &lo) && hi == 0 && lo == 10000000UL, "time: a second");
    CHECK(RdcuAuFeTime(0, 1, 192000, &hi, &lo) && lo == 52, "time: a byte, rounded down");
    CHECK(!RdcuAuFeTime(0x80000000UL, 0, 192000, &hi, &lo) && !RdcuAuFeTime(0, 1, 0, &hi, &lo),
          "time: a negative count or no rate refused");
    for (k = 0; k < 3; k++)
        for (j = 0; j < 5; j++) {
            /* the reference: whole seconds, then the rest, in 64 bits */
            want = counts[j] / rates[k];
            fit = want <= C64(0x7FFFFFFFFFFFFFFF) / C64(10000000);
            want = want * C64(10000000) + counts[j] % rates[k] * C64(10000000) / rates[k];
            if (fit && want > C64(0x7FFFFFFFFFFFFFFF))
                fit = 0;
            if (RdcuAuFeTime((unsigned long)(counts[j] >> 32), (unsigned long)(counts[j] & 0xFFFFFFFFUL), rates[k],
                             &hi, &lo)) {
                got = ((U64)hi << 32) | lo;
                if (!fit || got != want)
                    ok = 0;
            } else if (fit) {
                ok = 0;
            }
        }
    CHECK(ok, "time: against the 64-bit reference, overflow refused");
}

static void TestGraphs(void)
{
    const RDCUAU_FE_GRAPH *g;
    unsigned long k;
    int ok = 1;

    for (k = 1; k < 4; k++) {
        g = RdcuAuFeGraphFor(k & 1, k & 2);
        if (g == 0 || RdcuAuFeLinksCheck(g->WaveLinks, g->WaveLinkCount, g->WaveNodes, g->WavePins) != RDCUAU_FE_TOPO_OK ||
            RdcuAuFeLinksCheck(g->TopoLinks, g->TopoLinkCount, g->TopoNodes, g->TopoPins) != RDCUAU_FE_TOPO_OK)
            ok = 0;
    }
    CHECK(ok && RdcuAuFeGraphFor(0, 0) == 0, "graphs: each layout's links meet uactopo.c's rules; none for no direction");
    g = RdcuAuFeGraphFor(1, 0);
    CHECK(g->WavePins == 2 && g->CapturePin == -1 && g->TopoMic == -1 && g->Adc == -1 && g->TopoNodes == 1,
          "graphs: render alone");
    g = RdcuAuFeGraphFor(0, 1);
    CHECK(g->WavePins == 4 && g->RenderPin == 0 && g->RenderBridge == 1 && g->CapturePin == 2 &&
          g->CaptureBridge == 3 && g->Dac == 0 && g->Adc == 1 && g->TopoRenderIn == 0 && g->TopoNodes == 2,
          "graphs: capture alone keeps the render line as a stub");
    CHECK(RdcuAuFeCategories(1, 1) == 7 && RdcuAuFeCategories(0, 1) == (RDCUAU_FE_CAT_AUDIO | RDCUAU_FE_CAT_CAPTURE) &&
          RdcuAuFeCategories(1, 0) == (RDCUAU_FE_CAT_AUDIO | RDCUAU_FE_CAT_RENDER),
          "categories: RENDER only with render formats, CAPTURE only with capture");
    {
        static const RDCUAU_FE_LINK pinToPin[1] = { { RDCUAU_FE_FILTER_NODE, 0, RDCUAU_FE_FILTER_NODE, 1 } };
        static const RDCUAU_FE_LINK badPin[2] = { { RDCUAU_FE_FILTER_NODE, 0, 0, 2 }, { 0, 0, RDCUAU_FE_FILTER_NODE, 1 } };
        static const RDCUAU_FE_LINK unlinked[1] = { { RDCUAU_FE_FILTER_NODE, 0, 0, 1 } };
        CHECK(RdcuAuFeLinksCheck(pinToPin, 1, 0, 2) == RDCUAU_FE_TOPO_PIN_TO_PIN &&
              RdcuAuFeLinksCheck(badPin, 2, 1, 2) == RDCUAU_FE_TOPO_BAD_PIN &&
              RdcuAuFeLinksCheck(unlinked, 1, 1, 2) == RDCUAU_FE_TOPO_UNLINKED &&
              RdcuAuFeLinksCheck(badPin + 1, 1, 0, 2) == RDCUAU_FE_TOPO_BAD_NODE,
              "graphs: the check refuses pin to pin, a bad node pin, an unlinked node and a node out of range");
    }
}

static void TestRemove(void)
{
    CHECK(RdcuAuFeRemoveHold(1, 0, 1000, 4999) && RdcuAuFeRemoveHold(0, 1, 1000, 0) &&
          RdcuAuFeRemoveHold(0, 0, 249, 0) && !RdcuAuFeRemoveHold(0, 0, 250, 0),
          "remove: held while a stream, a create or close, or under 250 ms of quiet");
    CHECK(!RdcuAuFeRemoveHold(1, 1, 0, 5000), "remove: never past 5 s");
    CHECK(RdcuAuFeRemoveTake(1, 0, 1, 0) && RdcuAuFeRemoveTake(1, 1, 0, 0) && RdcuAuFeRemoveTake(1, 0, 0, 1) &&
          !RdcuAuFeRemoveTake(1, 0, 0, 0) && !RdcuAuFeRemoveTake(0, 1, 1, 1),
          "remove: taken in D0 with something left to tear down");
    CHECK(RdcuAuFeRemoveWake(1, 0, 1) && !RdcuAuFeRemoveWake(1, 1, 1) && !RdcuAuFeRemoveWake(0, 0, 1) &&
          !RdcuAuFeRemoveWake(1, 0, 0), "remove: D0 asked only on 98 SE and ME, no surprise removal, powered down");
}

static void TestMixerGraph(void)
{
    RDCUAU_FE_MIXER_GRAPH g;
    unsigned long sources, volume, mute;
    RDCUAU_FE_RING ring;
    RDCUAU_FE_WIRE wire;
    unsigned char buffer[16], bytes[16];
    unsigned long gain[UAC_VOL_CHANNELS];
    unsigned int i;
    for (sources = 0; sources <= 3; sources++) for (volume = 0; volume <= 1; volume++)
        for (mute = 0; mute <= 1; mute++) {
            RdcuAuFeMixerGraph(RdcuAuFeGraphFor(1, 1), 1, volume, mute, sources, &g);
            CHECK(RdcuAuFeMixerCheck(&g), "mixer graph: connected bounded nodes and pins for every combination");
            CHECK(g.Kind[0] == RDCUAU_FE_VOLUME && g.Kind[1] == RDCUAU_FE_MUTE,
                  "mixer graph: playback volume then mute");
            CHECK(g.Sources == (sources >= 2 ? sources : 1) &&
                  (sources < 2 || (g.Kind[2] == RDCUAU_FE_MUX && g.Graph.TopoPins == 3 + sources)),
                  "mixer graph: MUX and source pins only for a choice");
        }
    RdcuAuFeMixerGraph(RdcuAuFeGraphFor(0, 1), 0, 0, 0, 0, &g);
    CHECK(RdcuAuFeMixerCheck(&g) && g.Kind[0] == RDCUAU_FE_SUM && g.Kind[1] == RDCUAU_FE_SUM,
          "mixer graph: capture-only render stub has no controls");
    RdcuAuFeMixerGraph(RdcuAuFeGraphFor(1, 1), 1, 1, 1, 8, &g);
    CHECK(RdcuAuFeMixerCheck(&g) && g.Graph.TopoPins == 11 && g.Graph.TopoNodes == 5,
          "mixer graph: eight source bound");
    g.Link[3].ToPin = 9;
    CHECK(!RdcuAuFeMixerCheck(&g), "mixer graph: invalid MUX input refused");
    memset(&wire, 0, sizeof(wire));
    wire.Tag = UAC_TAG_PCM; wire.Channels = 2; wire.WireSubslot = 2;
    wire.WireFrame = wire.RingFrame = 4;
    for (i = 0; i < UAC_VOL_CHANNELS; i++) gain[i] = 32768;
    for (i = 0; i < sizeof(buffer); i += 2) { buffer[i] = 0x10; buffer[i + 1] = 0x27; }
    RdcuAuFeRingInit(&ring, sizeof(buffer), 4, 48000);
    RdcuAuFeFillGain(&ring, buffer, &wire, bytes, sizeof(bytes), gain);
    CHECK(bytes[0] == 0x88 && bytes[1] == 0x13, "mixer gain: PCM halved before submission");
    for (i = 0; i < sizeof(buffer); i += 2) { buffer[i] = 0x10; buffer[i + 1] = 0x27; }
    RdcuAuFeRingInit(&ring, sizeof(buffer), 4, 48000);
    wire.Tag = UAC_TAG_FLOAT; wire.WireSubslot = 4; wire.WireFrame = 8;
    RdcuAuFeFillGain(&ring, buffer, &wire, bytes, sizeof(bytes), gain);
    CHECK(((unsigned long)bytes[0] | ((unsigned long)bytes[1] << 8) | ((unsigned long)bytes[2] << 16) |
           ((unsigned long)bytes[3] << 24)) == RdcuUacConvFloat(5000), "mixer gain: scale before float conversion");
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuautfBody)
{
    Open();
    TestLearn();
    TestRanges();
    TestOffer();
    TestParse();
    TestLookup();
    TestRing();
    TestSizes();
    TestCaptureReader();
    TestConvert();
    TestTime();
    TestGraphs();
    TestRemove();
    TestMixerGraph();
    printf("rdcuautf: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
