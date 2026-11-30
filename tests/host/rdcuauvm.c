/* rdcuauvm.c - the vectors of the audio core's requests written here (design
 * record 0017, sections 5 and 9.7 to 9.9; roadmap task 7.8): the volume
 * corrections, the capture writes and the pacing, on a fake device.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include "rdcuaudd.h"
#include "rdcuaudv.h"
#include "rdcuauvo.h"
#include "rdcuauvq.h"
#include "rdcuauca.h"
#include "rdcuaupc.h"
#include "rdcuauvx.h"

/* -- the fake device: any entity, selectors 1 and 2, channels 0 to 8 --------- */

typedef struct DEV {
    int Min, Max, Res, Count;       /* every volume control's range */
    int Vol[256][9];
    int Mute[256][9];               /* selector 1: a mute, or a Selector Unit's input */
    unsigned int FailSet[256];      /* a bit a channel: its SET fails */
    unsigned int FailGet[256];      /* every GET CUR fails */
    unsigned int Ignore[256];       /* a SET is answered and does nothing */
    unsigned int NoRange, OnlyEight;
    unsigned int Gets, Sets, Order[64];
    int Last;
} DEV;
static DEV V;

static void Put16(unsigned char *b, int v)
{
    b[0] = (unsigned char)(unsigned int)v; b[1] = (unsigned char)((unsigned int)v >> 8);
}

static int Get16(const unsigned char *b)
{
    int v = (int)(b[0] | (unsigned int)b[1] << 8);
    return v >= 32768 ? v - 65536 : v;
}

static long Device(void *context, UAC_BYTE unit, unsigned long selector, unsigned long channel, int read,
                   unsigned long attribute, void *bytes, unsigned long size, unsigned long *got)
{
    unsigned char *b = (unsigned char *)bytes;
    unsigned long n, i;
    (void)context;
    if (channel > 8 || selector < 1 || selector > 2) return -2;
    if (!read) {
        if (V.Sets < 64) V.Order[V.Sets] = unit;
        V.Sets++;
        V.Last = size == 2 ? Get16(b) : b[0];
        if (V.FailSet[unit] >> channel & 1) return -5;
        if (V.Ignore[unit]) return 0;
        if (selector == 2) V.Vol[unit][channel] = Get16(b);
        else V.Mute[unit][channel] = b[0];
        return 0;
    }
    V.Gets++;
    if (attribute == UAC_CTL_RANGE_ATTRIBUTE) {
        unsigned char a[2 + 6 * 8];
        if (V.NoRange || (V.OnlyEight && size != 8)) return -5;
        memset(a, 0, sizeof(a));
        a[0] = (unsigned char)V.Count;
        for (i = 0; i < (unsigned long)V.Count && i < 8; i++) {
            Put16(a + 2 + 6 * i, i ? V.Max + (int)(2 * i - 1) * 256 : V.Min);
            Put16(a + 4 + 6 * i, i ? V.Max + (int)(2 * i) * 256 : V.Max);
            Put16(a + 6 + 6 * i, i ? 256 : V.Res);
        }
        n = 2 + 6 * (unsigned long)V.Count;
        if (n > size) n = size;
        memcpy(b, a, n);
        if (got) *got = n;
        return 0;
    }
    if (attribute == 0x82 || attribute == 0x83 || attribute == 0x84) {
        if (V.NoRange) return -5;
        Put16(b, attribute == 0x82 ? V.Min : attribute == 0x83 ? V.Max : V.Res);
        if (got) *got = 2;
        return 0;
    }
    if (V.FailGet[unit]) return -5;
    if (selector == 2) Put16(b, V.Vol[unit][channel]);
    else b[0] = (unsigned char)V.Mute[unit][channel];
    if (got) *got = size;
    return 0;
}

static void Fresh(int min, int max, int res)
{
    memset(&V, 0, sizeof(V));
    V.Min = min; V.Max = max; V.Res = res; V.Count = 1;
}

/* -- the volume corrections (question 443) ----------------------------------- */

static UAC_VQ Q;

/* The range through the corrections, both versions; 0 when refused. */
static int Ranged(unsigned int vid, unsigned int pid, int capture, unsigned int version, UAC_BYTE unit,
                  int *min, int *max, int *res)
{
    unsigned char b[8];
    unsigned long got = 0;
    (void)RdcuUacVqInit(&Q, vid, pid, capture, version, Device, 0);
    memset(b, 0, sizeof(b));
    if (version == 1) {
        if (RdcuUacVqFeature(&Q, unit, 2, 1, 1, 0x82, b + 2, 2, 0) < 0 ||
            RdcuUacVqFeature(&Q, unit, 2, 1, 1, 0x83, b + 4, 2, 0) < 0 ||
            RdcuUacVqFeature(&Q, unit, 2, 1, 1, 0x84, b + 6, 2, &got) < 0 || got != 2) return 0;
    } else if (RdcuUacVqFeature(&Q, unit, 2, 1, 1, UAC_CTL_RANGE_ATTRIBUTE, b, 8, &got) < 0 || got != 8 || b[0] != 1)
        return 0;
    *min = Get16(b + 2); *max = Get16(b + 4); *res = Get16(b + 6);
    return 1;
}

static void Corrections(void)
{
    static const struct {
        unsigned int Vid, Pid, Unit;
        int Capture, Min, Max, Res, ToMin, ToMax, ToRes;
    } v[] = {
        { 0x0d8c, 0x0103, 7, 0, -7936, 0, 256, -256, 0, 256 },
        { 0x0d8c, 0x0103, 7, 1, -7936, 0, 256, -7936, 0, 256 },
        { 0x0471, 0x0101, 7, 0, -15616, 0, 256, -15616, -256, 256 },
        { 0x0471, 0x0104, 7, 0, -15616, 0, 256, -15616, -256, 256 },
        { 0x0471, 0x0105, 7, 0, -15616, 0, 256, -15616, -256, 256 },
        { 0x0672, 0x1041, 7, 0, -15616, 0, 256, -15616, -256, 256 },
        { 0x0471, 0x0101, 7, 0, -15360, 0, 256, -15360, 0, 256 },
        { 0x0495, 0x3042, 7, 0, -32512, 5, 256, -127, 0, 127 },
        { 0x0495, 0x3042, 7, 1, -32511, 5, 1, -127, 0, 1 },
        { 0x0e6f, 0x024a, 7, 0, -9000, 0, 256, -2560, 0, 256 },
        { 0x0e6f, 0x0249, 7, 0, -9000, 0, 256, -2560, 0, 256 },
        { 0x3302, 0x12db, 7, 0, -32767, 0, 1, -14208, 0, 1 },
        { 0x12d1, 0x3a07, 7, 0, -32767, 0, 1, -11264, 0, 1 },
        { 0x31b2, 0x0111, 7, 0, -32767, 0, 1, -10880, 0, 1 },
        { 0x046d, 0x09a4, 7, 1, 0, 100, 1, 6080, 8768, 1 },
        { 0x046d, 0x09a4, 7, 0, 0, 100, 1, 0, 100, 1 },
        { 0x05fc, 0x0231, 7, 0, 0, 255, 1, -15360, 0, 1 },
        { 0x84ef, 0x0082, 7, 1, 0, 255, 3, -15360, 0, 1 },
        { 0x041e, 0x3010, 10, 0, 0, 100, 1, -4559, 1582, 1 },
        { 0x041e, 0x3010, 11, 1, 0, 100, 1, -4559, 1582, 1 },
        { 0x041e, 0x3010, 13, 0, 0, 100, 1, -12239, 0, 1 },
        { 0x041e, 0x3010, 14, 0, 0, 100, 1, -12239, 0, 1 },
        { 0x041e, 0x3010, 12, 0, 0, 100, 1, 0, 100, 1 },
        { 0x05a7, 0x1020, 3, 0, 0, 100, 1, -12815, -15, 1 },
        { 0x05a7, 0x40fa, 2, 0, 0, 100, 1, -21204, 0, 1 },
        { 0x1532, 0x0552, 2, 0, 0, 100, 1, -16798, 0, 1 },
        { 0x1395, 0x0025, 9, 0, 0, 100, 1, -24320, 0, 1 },
        { 0x045e, 0x083c, 9, 0, 0, 100, 1, -8256, 0, 1 },
        /* Not listed. A correction that would turn a range over is not made. */
        { 0x0d8c, 0x0104, 7, 0, -7936, 0, 256, -7936, 0, 256 },
        { 0x0d8c, 0x0103, 7, 0, -7936, -300, 256, -7936, -300, 256 },
        { 0x1532, 0x0552, 2, 0, 9, 9, 0, 9, 9, 0 }
    };
    unsigned int i, k, version;
    int min, max, res, raw, back, last, value;
    unsigned char b[8];
    unsigned long got;
    UAC_VOL_RANGE r;

    for (i = 0; i < sizeof(v) / sizeof(v[0]); i++) for (version = 1; version <= 2; version++) {
        Fresh(v[i].Min, v[i].Max, v[i].Res);
        VX(Ranged(v[i].Vid, v[i].Pid, v[i].Capture, version, (UAC_BYTE)v[i].Unit, &min, &max, &res));
        if (min != v[i].ToMin || max != v[i].ToMax || res != v[i].ToRes)
            printf("row %u version %u: %d %d %d\n", i, version, min, max, res);
        VX(min == v[i].ToMin && max == v[i].ToMax && res == v[i].ToRes);
        /* What comes out is a range the level engine takes. */
        b[0] = 1; b[1] = 0; Put16(b + 2, min); Put16(b + 4, max); Put16(b + 6, res);
        VX(RdcuUacVolRange(b, 8, &r) == 1);
    }
    VX(RdcuUacVqInit(&Q, 0x0d8c, 0x0103, 0, 2, Device, 0) == 1 && RdcuUacVqInit(&Q, 0x0d8c, 0x0103, 1, 2, Device, 0) == 0);
    VX(RdcuUacVqInit(&Q, 0x041e, 0x3278, 0, 2, Device, 0) == 0);

    /* An even scale of dB: the ends, the middle, every raw value there and
     * back, in order; a value out of the range is the end. */
    for (version = 1; version <= 2; version++) {
        Fresh(0, 100, 1);
        VX(Ranged(0x1532, 0x0552, 0, version, 2, &min, &max, &res));
        for (raw = 0, last = -32768; raw <= 100; raw++) {
            V.Vol[2][1] = raw;
            VX(RdcuUacVqFeature(&Q, 2, 2, 1, 1, UAC_CTL_CUR, b, 2, 0) == 0);
            value = Get16(b);
            VX(value > last && value >= min && value <= max);
            last = value;
            V.Vol[2][1] = -1;
            VX(RdcuUacVqFeature(&Q, 2, 2, 1, 0, UAC_CTL_CUR, b, 2, 0) == 0);
            VX(V.Vol[2][1] == raw && Get16(b) == value);        /* the caller's bytes are not touched */
        }
        Put16(b, -8399); VX(RdcuUacVqFeature(&Q, 2, 2, 1, 0, UAC_CTL_CUR, b, 2, 0) == 0 && V.Last == 50);
        Put16(b, -32768); VX(RdcuUacVqFeature(&Q, 2, 2, 1, 0, UAC_CTL_CUR, b, 2, 0) == 0 && V.Last == 0);
        Put16(b, 32767); VX(RdcuUacVqFeature(&Q, 2, 2, 1, 0, UAC_CTL_CUR, b, 2, 0) == 0 && V.Last == 100);
        V.Vol[2][1] = 5000; VX(RdcuUacVqFeature(&Q, 2, 2, 1, 1, UAC_CTL_CUR, b, 2, 0) == 0 && Get16(b) == max);
        V.Vol[2][1] = -5000; VX(RdcuUacVqFeature(&Q, 2, 2, 1, 1, UAC_CTL_CUR, b, 2, 0) == 0 && Get16(b) == min);
        /* The widest raw range does not wrap. */
        Fresh(-32768, 32767, 1);
        VX(Ranged(0x1395, 0x0025, 0, version, 9, &min, &max, &res));
        Put16(b, -12160); VX(RdcuUacVqFeature(&Q, 9, 2, 1, 0, UAC_CTL_CUR, b, 2, 0) == 0 && (V.Last == 0 || V.Last == -1));
        V.Vol[9][1] = 32766; VX(RdcuUacVqFeature(&Q, 9, 2, 1, 1, UAC_CTL_CUR, b, 2, 0) == 0 && Get16(b) == 0);
        V.Vol[9][1] = 32000; VX(RdcuUacVqFeature(&Q, 9, 2, 1, 1, UAC_CTL_CUR, b, 2, 0) == 0 && Get16(b) == -285);
    }
    /* An amplitude: half is -6 dB; there and back for every value an even
     * amplitude step can be told at; in order. */
    Fresh(0, 255, 1);
    VX(Ranged(0x05fc, 0x0231, 0, 2, 7, &min, &max, &res));
    for (raw = 0, last = -32768; raw <= 255; raw++) {
        V.Vol[7][1] = raw;
        VX(RdcuUacVqFeature(&Q, 7, 2, 1, 1, UAC_CTL_CUR, b, 2, 0) == 0);
        value = Get16(b);
        VX(value >= last && value >= -15360 && value <= 0);
        last = value;
        VX(RdcuUacVqFeature(&Q, 7, 2, 1, 0, UAC_CTL_CUR, b, 2, 0) == 0);
        back = V.Vol[7][1];
        VX(back >= raw - 1 && back <= raw + 1);
    }
    V.Vol[7][1] = 128; VX(RdcuUacVqFeature(&Q, 7, 2, 1, 1, UAC_CTL_CUR, b, 2, 0) == 0 && Get16(b) >= -1545 && Get16(b) <= -1525);
    Put16(b, -20 * 256); VX(RdcuUacVqFeature(&Q, 7, 2, 1, 0, UAC_CTL_CUR, b, 2, 0) == 0 && (V.Last == 25 || V.Last == 26));
    Put16(b, -61 * 256); VX(RdcuUacVqFeature(&Q, 7, 2, 1, 0, UAC_CTL_CUR, b, 2, 0) == 0 && V.Last == 0);
    Put16(b, 0); VX(RdcuUacVqFeature(&Q, 7, 2, 1, 0, UAC_CTL_CUR, b, 2, 0) == 0 && V.Last == 255);
    Fresh(-32768, 32767, 1);
    VX(Ranged(0x05fc, 0x0231, 0, 2, 7, &min, &max, &res));
    for (value = -15360, last = -32768; value <= 0; value += 64) {
        Put16(b, value); VX(RdcuUacVqFeature(&Q, 7, 2, 1, 0, UAC_CTL_CUR, b, 2, 0) == 0);
        VX(V.Last >= last);
        last = V.Last;
    }
    VX(last == 32767);

    /* What is not its business is not touched: a mute, another unit, a device
     * of several subranges, a range that is not a range; a failure is said. */
    Fresh(0, 100, 1);
    (void)RdcuUacVqInit(&Q, 0x1532, 0x0552, 0, 2, Device, 0);
    b[0] = 1; VX(RdcuUacVqFeature(&Q, 2, 1, 0, 0, UAC_CTL_CUR, b, 1, 0) == 0 && V.Mute[2][0] == 1 && V.Gets == 0);
    VX(RdcuUacVqFeature(&Q, 2, 3, 0, 1, UAC_CTL_CUR, b, 2, 0) == -2 && V.Gets == 0);
    Put16(b, -5); VX(RdcuUacVqFeature(&Q, 3, 2, 1, 0, UAC_CTL_CUR, b, 2, 0) == 0 && V.Vol[3][1] == -5 && V.Gets == 0);
    V.Count = 2;
    VX(RdcuUacVqFeature(&Q, 2, 2, 1, 1, UAC_CTL_RANGE_ATTRIBUTE, b, 8, &got) == 0 && b[0] == 2 && Get16(b + 4) == 100);
    Fresh(5, -5, 1);
    (void)RdcuUacVqInit(&Q, 0x1532, 0x0552, 0, 2, Device, 0);
    VX(RdcuUacVqFeature(&Q, 2, 2, 1, 1, UAC_CTL_RANGE_ATTRIBUTE, b, 8, &got) == 0 && Get16(b + 2) == 5 && Get16(b + 4) == -5);
    V.NoRange = 1;
    VX(RdcuUacVqFeature(&Q, 2, 2, 1, 1, UAC_CTL_RANGE_ATTRIBUTE, b, 8, &got) == -5);
    Put16(b, -5); VX(RdcuUacVqFeature(&Q, 2, 2, 1, 0, UAC_CTL_CUR, b, 2, 0) == -5 && V.Sets == 0);
    /* A scaled device of several subranges, in amplitude and in dB: its range
     * and its values pass as they are, its range asked first, not asked, or
     * asked after an answer of one subrange was kept. */
    for (k = 0; k < 2; k++) for (i = 0; i < 3; i++) {
        unsigned int u = k ? 10 : 1;
        Fresh(0, 100, 1);
        (void)RdcuUacVqInit(&Q, k ? 0x041e : 0x05fc, k ? 0x3010 : 0x0231, 0, 2, Device, 0);
        if (i == 2) VX(RdcuUacVqFeature(&Q, (UAC_BYTE)u, 2, 1, 1, UAC_CTL_RANGE_ATTRIBUTE, b, 8, &got) == 0 && b[0] == 1 && Get16(b + 4) != 100);
        V.Count = 2;
        if (i != 1) VX(RdcuUacVqFeature(&Q, (UAC_BYTE)u, 2, 1, 1, UAC_CTL_RANGE_ATTRIBUTE, b, 8, &got) == 0 && b[0] == 2 && Get16(b + 4) == 100);
        Put16(b, 37); VX(RdcuUacVqFeature(&Q, (UAC_BYTE)u, 2, 1, 0, UAC_CTL_CUR, b, 2, 0) == 0 && V.Vol[u][1] == 37);
        V.Vol[u][1] = 42; VX(RdcuUacVqFeature(&Q, (UAC_BYTE)u, 2, 1, 1, UAC_CTL_CUR, b, 2, 0) == 0 && Get16(b) == 42);
    }
    /* The range is asked for once a control; more controls than are kept are
     * asked again and answered as well. */
    Fresh(0, 100, 1);
    (void)RdcuUacVqInit(&Q, 0x05fc, 0x0231, 0, 2, Device, 0);
    for (i = 0; i < 3; i++) VX(RdcuUacVqFeature(&Q, 1, 2, 1, 1, UAC_CTL_CUR, b, 2, 0) == 0);
    VX(V.Gets == 4);
    for (i = 1; i <= 40; i++) {
        Put16(b, 0);
        VX(RdcuUacVqFeature(&Q, (UAC_BYTE)i, 2, 2, 0, UAC_CTL_CUR, b, 2, 0) == 0 && V.Vol[i][2] == 100);
    }
    VX(Q.Count == UAC_VQ_HELD);
}

/* -- the capture writes (question 442) ---------------------------------------- */

static UAC_DESC D;
static UAC_CAP_GRAPH G;

static void Entity(const char *hex)
{
    unsigned int at = VxN;
    VxD(hex);
    D.Entity[VxB[at + 3]] = (UAC_WORD)at;
    D.Length = VxN;
}

/* Output Terminal 22 <- unit 20 (feature, master volume and mute, channel
 * volume) <- selector 30: 1 selector 31 (microphone 21 | line 23), 2 selector
 * 31, 3 line 24. control: selector 31's bmControls. */
static void Graph(unsigned int version, unsigned int control)
{
    memset(&D, 0, sizeof(D));
    VxN = 9;
    D.Bytes = VxB; D.Version = version;
    if (version == 1) {
        Entity("0c 24 02 15 01 02 00 02 03 00 00 00");
        Entity("0c 24 02 17 03 06 00 02 03 00 00 00");
        Entity("0c 24 02 18 03 06 00 02 03 00 00 00");
        Entity("08 24 05 1f 02 15 17 00");
        Entity("08 24 05 1e 02 1f 18 00");
        Entity("0a 24 06 14 1e 01 03 02 02 00");
        Entity("09 24 03 16 01 01 00 14 00");
        return;
    }
    Entity("11 24 02 15 01 02 00 28 02 03 00 00 00 00 00 00 00");
    Entity("11 24 02 17 03 06 00 28 02 03 00 00 00 00 00 00 00");
    Entity("11 24 02 18 03 06 00 28 02 03 00 00 00 00 00 00 00");
    Entity("09 24 05 1f 02 15 17 03 00");
    VxB[VxN - 2] = (unsigned char)control;
    Entity("09 24 05 1e 02 1f 18 03 00");
    Entity("12 24 06 14 1e 0f 00 00 00 0c 00 00 00 0c 00 00 00 00");
    Entity("0c 24 03 16 01 01 00 14 28 00 00 00");
}

static void Capture(void)
{
    UAC_CAP_HOST h;
    UAC_CAP_LEVEL l;
    UAC_CAP_CONTROL c;
    static UAC_CLAIMS claims;
    UAC_VOL_RANGE r[UAC_VOL_SLOTS];
    long levels[2];
    unsigned int version, s, asked, slot;
    int value;

    for (version = 1; version <= 2; version++) {
        Graph(version, 3);
        VX(RdcuUacCapBuild(&D, 22, &G) == 1 && G.Chooser == 30 && G.SourceCount == 3);
        VX(G.Source[0].Count == 2 && G.Source[2].Count == 1);
        memset(&h, 0, sizeof(h));
        h.Feature = Device;
        /* Each source, from the first inputs: inner first, then the chooser. */
        for (s = 1; s <= 3; s++) {
            Fresh(-4096, 1536, 256);
            V.Mute[30][0] = V.Mute[31][0] = s == 1 ? 2 : 1;
            VX(RdcuUacCapSelect(&h, &D, &G, s) == UAC_OK);
            VX(V.Mute[30][0] == (s == 3 ? 2 : 1) && V.Mute[31][0] == (s == 2 ? 2 : s == 1 ? 1 : 1));
            VX(V.Sets == (s == 1 ? 2u : 1u));
            if (s == 1) VX(V.Order[0] == 31 && V.Order[1] == 30);
            /* There already: nothing written. */
            VX(RdcuUacCapSelect(&h, &D, &G, s) == UAC_OK && V.Sets == (s == 1 ? 2u : 1u));
        }
        VX(RdcuUacCapSelect(&h, &D, &G, 0) == UAC_SELECT_NONE && RdcuUacCapSelect(&h, &D, &G, 4) == UAC_SELECT_NONE);
        G.Flags = UAC_CAP_MALFORMED;
        Fresh(0, 0, 0);
        VX(RdcuUacCapSelect(&h, &D, &G, 1) == UAC_SELECT_NONE && V.Gets + V.Sets == 0);
        G.Flags = 0;
        /* A refusal, and one that answers and does not move, put back what moved. */
        Fresh(0, 0, 0); V.Mute[30][0] = V.Mute[31][0] = 2; V.FailSet[30] = 1; h.Failures = 0;
        VX(RdcuUacCapSelect(&h, &D, &G, 1) == UAC_SELECT_FAILED && V.Mute[31][0] == 2 && V.Mute[30][0] == 2);
        VX(h.Failures == 2 && h.LastStatus == -5);
        Fresh(0, 0, 0); V.Mute[30][0] = V.Mute[31][0] = 2; V.Ignore[30] = 1;
        VX(RdcuUacCapSelect(&h, &D, &G, 1) == UAC_SELECT_FAILED && V.Mute[31][0] == 2);
        Fresh(0, 0, 0); V.Mute[30][0] = V.Mute[31][0] = 2; V.FailSet[31] = 1;
        VX(RdcuUacCapSelect(&h, &D, &G, 1) == UAC_SELECT_FAILED && V.Mute[30][0] == 2 && V.Sets == 2);
        /* One that cannot be read is written, and is not put back. */
        Fresh(0, 0, 0); V.Mute[31][0] = V.Mute[30][0] = 2; V.FailGet[31] = 1;
        VX(RdcuUacCapSelect(&h, &D, &G, 1) == UAC_OK && V.Mute[31][0] == 1 && V.Mute[30][0] == 1);
        Fresh(0, 0, 0); V.Mute[31][0] = V.Mute[30][0] = 2; V.FailGet[31] = 1; V.FailSet[30] = 1;
        VX(RdcuUacCapSelect(&h, &D, &G, 1) == UAC_SELECT_FAILED && V.Mute[31][0] == 1);
        /* Held by another endpoint: nothing is sent; by this one: its own. */
        RdcuUacClaimInit(&claims);
        c.Entity = 31; c.Selector = 1; c.Channel = 0;
        VX(RdcuUacClaimTake(&claims, &c, 5, UAC_CLAIM_SELECTOR) == 1);
        h.Claims = &claims; h.Holder = 4;
        Fresh(0, 0, 0); V.Mute[31][0] = V.Mute[30][0] = 2;
        VX(RdcuUacCapSelect(&h, &D, &G, 1) == UAC_SELECT_HELD && V.Gets + V.Sets == 0);
        VX(RdcuUacCapSelect(&h, &D, &G, 3) == UAC_OK);
        h.Holder = 5;
        VX(RdcuUacCapSelect(&h, &D, &G, 1) == UAC_OK);
        h.Claims = 0;

        /* The levels: master and the rest of the modes; nothing written before. */
        RdcuUacCapPick(&D, &G, 1, 2, 0, 0, &l);
        VX(l.VolumeUnit == 20 && l.MuteUnit == 20 && l.MuteMode == UAC_VOL_MASTER);
        VX(l.VolumeMode == UAC_VOL_MASTER);
        Fresh(-4096, 1536, 256);
        VX(RdcuUacCapRange(&h, &D, &l, 0, &r[0]) == 1 && r[0].KsMax == 1536L * 256 && r[0].KsTop == r[0].KsMax && V.Sets == 0);
        VX(RdcuUacCapRange(&h, &D, &l, 1, &r[1]) == 0);
        levels[0] = -10L * 65536; levels[1] = 3L * 65536;
        VX(RdcuUacCapVolume(&h, &l, r, 1, levels, 2, &asked) == 1 && asked == 1 && V.Vol[20][0] == 3 * 256);
        levels[1] = 60L * 65536;
        VX(RdcuUacCapVolume(&h, &l, r, 1, levels, 2, &asked) == 1 && V.Vol[20][0] == 1536);
        VX(RdcuUacCapVolume(&h, &l, r, 0, levels, 2, &asked) == 0 && asked == 1 && V.Sets == 2);
        VX(RdcuUacCapVolume(&h, &l, r, 1, levels, 0, 0) == 0);
        VX(RdcuUacCapRead(&h, &l, 0, 0, &value) == 1 && value == 1536 && RdcuUacCapRead(&h, &l, 0, 3, &value) == 0);
        V.Vol[20][0] = -32768;
        VX(RdcuUacCapRead(&h, &l, 0, 0, &value) == 1 && value == UAC_VOL_SILENCE);
        VX(RdcuUacCapMute(&h, &l, 5, &asked) == 1 && asked == 1 && V.Mute[20][0] == 1);
        VX(RdcuUacCapRead(&h, &l, 1, 0, &value) == 1 && value == 1);
        VX(RdcuUacCapMute(&h, &l, 0, 0) == 1 && V.Mute[20][0] == 0);
        V.Mute[20][0] = 7; VX(RdcuUacCapRead(&h, &l, 1, 0, &value) == 0);       /* not a mute's value */
        V.FailGet[20] = 1; VX(RdcuUacCapRead(&h, &l, 0, 0, &value) == 0);
        /* By channel: one that fails does not stop the others. */
        l.VolumeMode = l.MuteMode = UAC_VOL_CHANNEL; l.VolumeChannels = l.MuteChannels = 4;
        Fresh(-4096, 1536, 256);
        for (slot = 1; slot <= 4; slot++) VX(RdcuUacCapRange(&h, &D, &l, slot, &r[slot]) == 1);
        VX(RdcuUacCapRange(&h, &D, &l, 0, &r[0]) == 0 && RdcuUacCapRange(&h, &D, &l, 5, &r[5]) == 0 && !RdcuUacCapSlot(&l, 0, 9));
        V.FailSet[20] = 2; h.Failures = 0;
        levels[0] = -2L * 65536; levels[1] = -4L * 65536;
        VX(RdcuUacCapVolume(&h, &l, r, 0x1e, levels, 2, &asked) == 3 && asked == 4 && h.Failures == 1);
        VX(V.Vol[20][1] == 0 && V.Vol[20][2] == -1024 && V.Vol[20][3] == -512 && V.Vol[20][4] == -1024);
        VX(RdcuUacCapMute(&h, &l, 1, &asked) == 3 && asked == 4 && V.Mute[20][1] == 0 && V.Mute[20][4] == 1 && V.Mute[20][0] == 0);
        /* A control held by another is not written. */
        RdcuUacClaimInit(&claims);
        c.Entity = 20; c.Selector = 2; c.Channel = 3; VX(RdcuUacClaimTake(&claims, &c, 5, UAC_CLAIM_LEVEL) == 1);
        c.Selector = 1; c.Channel = 2; VX(RdcuUacClaimTake(&claims, &c, 5, UAC_CLAIM_LEVEL) == 1);
        h.Claims = &claims; h.Holder = 1; Fresh(-4096, 1536, 256);
        VX(RdcuUacCapVolume(&h, &l, r, 0x1e, levels, 2, &asked) == 3 && V.Vol[20][3] == 0 && V.Sets == 3);
        VX(RdcuUacCapMute(&h, &l, 1, &asked) == 3 && V.Mute[20][2] == 0);
        h.Claims = 0;
        /* A range refused, and one of 2.0 that is answered at eight bytes only,
         * or with more subranges than its answer holds. */
        Fresh(-4096, 1536, 256); V.NoRange = 1;
        VX(RdcuUacCapRange(&h, &D, &l, 1, &r[1]) == 0);
        if (version == 2) {
            Fresh(-4096, 1536, 256); V.OnlyEight = 1; V.Count = 3;
            VX(RdcuUacCapRange(&h, &D, &l, 1, &r[1]) == 1 && r[1].Count == 1);
            V.OnlyEight = 0;
            VX(RdcuUacCapRange(&h, &D, &l, 1, &r[1]) == 1 && r[1].Count == 3 && r[1].KsMax == (1536L + 4 * 256) * 256);
            V.Count = 9;
            VX(RdcuUacCapRange(&h, &D, &l, 1, &r[1]) == 1 && r[1].Count == 1);
            V.Count = 0;
            VX(RdcuUacCapRange(&h, &D, &l, 1, &r[1]) == 0);
        }
    }
    /* A selector that cannot be set: where it is, or not at all, and nothing is written. */
    Graph(2, 1); VX(RdcuUacCapBuild(&D, 22, &G) == 1);
    Fresh(0, 0, 0); V.Mute[30][0] = 2; V.Mute[31][0] = 1;
    VX(RdcuUacCapSelect(&h, &D, &G, 2) == UAC_SELECT_FIXED && V.Sets == 0);
    VX(RdcuUacCapSelect(&h, &D, &G, 1) == UAC_OK && V.Sets == 1 && V.Mute[30][0] == 1);
    /* Through the corrections: the capture row of 046D:09A4. */
    Fresh(0, 100, 1);
    (void)RdcuUacVqInit(&Q, 0x046d, 0x09a4, 1, 2, Device, 0);
    h.Feature = RdcuUacVqFeature; h.Context = &Q;
    VX(RdcuUacCapRange(&h, &D, &l, 1, &r[1]) == 1 && r[1].Min[0] == 6080 && r[1].KsMax == 8768L * 256);
}

/* -- the pacing (questions 360 and 444) ---------------------------------------- */

static UAC_PACE P;

static void Pacing(void)
{
    UAC_PACE_SETTINGS s;
    UAC_PACE_WRITE w;
    UAC_PACE_ALT a;
    unsigned long wait, now, sentAt[256], base;
    unsigned int i, k, n, entity, last[4], lastSent[4], had[256];
    static const unsigned long bases[3] = { 0, 0xFFFFFF00UL, 0x7FFFFFF0UL };

    RdcuUacPaceInit(&P, 0);
    VX(P.Settings.WriteMs == 10 && P.Settings.PollMs == 1000 && P.Settings.HoldMs == 200 && P.Settings.ReleaseMs == 2000);
    s.WriteMs = 1001; s.PollMs = 10; s.HoldMs = 10001; s.ReleaseMs = 60001; RdcuUacPaceSettings(&s);
    VX(s.WriteMs == 1000 && s.PollMs == 1000 && s.HoldMs == 10000 && s.ReleaseMs == 60000);
    s.WriteMs = 0; s.PollMs = 60001; s.HoldMs = 0; s.ReleaseMs = 0; RdcuUacPaceSettings(&s);
    VX(s.WriteMs == 0 && s.PollMs == 60000 && s.HoldMs == 0 && s.ReleaseMs == 0);
    s.WriteMs = 25; RdcuUacPaceInit(&P, &s); VX(P.Settings.WriteMs == 25);

    for (k = 0; k < 3; k++) {
        base = bases[k];
        /* A first write waits for nothing; the next to its unit 10 ms; another unit none. */
        RdcuUacPaceInit(&P, 0);
        VX(RdcuUacPaceNext(&P, base, &w, &wait) == UAC_PACE_IDLE);
        VX(RdcuUacPaceWrite(&P, 2, 2, 1, -100) == 1 && RdcuUacPaceWrite(&P, 2, 2, 2, -200) == 1 && RdcuUacPaceWrite(&P, 5, 1, 0, 1) == 1);
        VX(RdcuUacPaceNext(&P, base, &w, &wait) == UAC_PACE_SEND && w.Entity == 2 && w.Channel == 1 && w.Value == -100);
        VX(RdcuUacPaceNext(&P, base + 50, &w, &wait) == UAC_PACE_BUSY && RdcuUacPaceBegin(&P) == UAC_PACE_BUSY);
        RdcuUacPaceDone(&P, UAC_PACE_DONE);
        VX(RdcuUacPaceNext(&P, base + 3, &w, &wait) == UAC_PACE_SEND && w.Entity == 5 && w.Selector == 1 && w.Value == 1);
        RdcuUacPaceDone(&P, UAC_PACE_DONE);
        VX(RdcuUacPaceNext(&P, base + 4, &w, &wait) == UAC_PACE_WAIT && wait == 6);
        VX(RdcuUacPaceNext(&P, base + 9, &w, &wait) == UAC_PACE_WAIT && wait == 1);
        VX(RdcuUacPaceNext(&P, base + 10, &w, &wait) == UAC_PACE_SEND && w.Entity == 2 && w.Channel == 2 && w.Value == -200);
        RdcuUacPaceDone(&P, UAC_PACE_REFUSED);
        VX(RdcuUacPaceNext(&P, base + 99, &w, &wait) == UAC_PACE_IDLE && P.Refused == 1);     /* not again */
        /* A clock that went back does not hold a write. */
        VX(RdcuUacPaceWrite(&P, 2, 2, 1, 7) == 1 && RdcuUacPaceNext(&P, base + 5, &w, &wait) == UAC_PACE_SEND);
        RdcuUacPaceDone(&P, UAC_PACE_DONE);
        /* Nor one from long ago. */
        VX(RdcuUacPaceWrite(&P, 2, 2, 1, 8) == 1 && RdcuUacPaceNext(&P, base + 0x90000000UL, &w, &wait) == UAC_PACE_SEND);
        RdcuUacPaceDone(&P, UAC_PACE_DONE);

        /* Coalesced: the latest value, and one asked for while it is under way after it. */
        RdcuUacPaceInit(&P, 0);
        for (i = 0; i < 1000; i++) VX(RdcuUacPaceWrite(&P, 2, 2, 0, (int)i) == 1);
        VX(P.Coalesced == 999 && RdcuUacPaceNext(&P, base, &w, &wait) == UAC_PACE_SEND && w.Value == 999);
        VX(RdcuUacPaceWrite(&P, 2, 2, 0, 5000) == 1 && RdcuUacPaceWrite(&P, 2, 2, 0, 5001) == 1);
        RdcuUacPaceDone(&P, UAC_PACE_DONE);
        VX(RdcuUacPaceNext(&P, base + 10, &w, &wait) == UAC_PACE_SEND && w.Value == 5001);
        RdcuUacPaceDone(&P, UAC_PACE_DONE);
        VX(RdcuUacPaceNext(&P, base + 20, &w, &wait) == UAC_PACE_IDLE);

        /* A flood: four units, a new value each millisecond for 5 s. Never two
         * to a unit within 10 ms, one outstanding, every unit served, and the
         * last value of each the last sent. */
        RdcuUacPaceInit(&P, 0);
        memset(had, 0, sizeof(had)); memset(lastSent, 0xff, sizeof(lastSent));
        for (i = n = 0; i < 5200; i++) {
            now = base + i;
            if (i < 5000) for (entity = 0; entity < 4; entity++) {
                last[entity] = i * 4 + entity;
                VX(RdcuUacPaceWrite(&P, entity, 2, 0, (int)last[entity]) == 1);
            }
            if (RdcuUacPaceNext(&P, now, &w, &wait) != UAC_PACE_SEND) continue;
            n++;
            VX(w.Entity < 4 && (!had[w.Entity] || ((now - sentAt[w.Entity]) & 0xFFFFFFFFUL) >= 10));
            had[w.Entity]++; sentAt[w.Entity] = now; lastSent[w.Entity & 3] = (unsigned int)w.Value;
            VX(RdcuUacPaceNext(&P, now, &w, &wait) == UAC_PACE_BUSY);
            RdcuUacPaceDone(&P, UAC_PACE_DONE);
        }
        for (entity = 0; entity < 4; entity++) VX(had[entity] >= 490 && had[entity] <= 502 && lastSent[entity] == last[entity]);
        VX(n == P.Sent);

        /* By turns: with every slot waiting, none is sent twice before all are. */
        RdcuUacPaceInit(&P, 0);
        for (i = 0; i < UAC_PACE_SLOTS; i++) VX(RdcuUacPaceWrite(&P, i, 2, 0, 1) == 1);
        VX(RdcuUacPaceWrite(&P, 200, 2, 0, 1) == 0 && RdcuUacPaceWrite(&P, 3, 2, 0, 2) == 1);
        memset(had, 0, sizeof(had));
        for (i = 0; i < UAC_PACE_SLOTS; i++) {
            VX(RdcuUacPaceNext(&P, base + 100 * i, &w, &wait) == UAC_PACE_SEND && !had[w.Entity]++);
            RdcuUacPaceDone(&P, UAC_PACE_DONE);
            VX(RdcuUacPaceWrite(&P, w.Entity, 2, 0, 3) == 1);
        }
        VX(RdcuUacPaceWrite(&P, 256, 2, 0, 1) == 0 && RdcuUacPaceWrite(&P, 1, 256, 0, 1) == 0 && RdcuUacPaceWrite(&P, 1, 2, 256, 1) == 0);

        /* Polls: none while nothing changes; a change at once, then a second apart. */
        RdcuUacPaceInit(&P, 0);
        for (i = 0; i < 10; i++) VX(!RdcuUacPacePoll(&P, base + i * 5000));
        RdcuUacPaceChanged(&P);
        VX(RdcuUacPacePoll(&P, base + 60000) && !RdcuUacPacePoll(&P, base + 70000));
        for (i = n = 0; i < 10000; i++) { RdcuUacPaceChanged(&P); n += (unsigned int)RdcuUacPacePoll(&P, base + 100000 + i); }
        VX(n == 10);

        /* A device that does not answer: nothing more, whatever is asked, until an arrival. */
        RdcuUacPaceInit(&P, 0);
        RdcuUacPaceAltInit(&a); RdcuUacPaceAltDone(&a, 1, 0, base);
        VX(RdcuUacPaceWrite(&P, 2, 2, 0, 1) == 1 && RdcuUacPaceWrite(&P, 3, 2, 0, 1) == 1 && RdcuUacPaceBegin(&P) == UAC_PACE_SEND);
        RdcuUacPaceChanged(&P);
        RdcuUacPaceDone(&P, UAC_PACE_TIMEOUT);
        VX(P.Silent && P.Lost == 2 && !P.Busy);
        VX(RdcuUacPaceNext(&P, base + 99999, &w, &wait) == UAC_PACE_SILENT && RdcuUacPaceBegin(&P) == UAC_PACE_SILENT);
        VX(!RdcuUacPacePoll(&P, base + 99999) && !RdcuUacPaceWrite(&P, 2, 2, 0, 1));
        VX(RdcuUacPaceAltStart(&a, &P, 1, base + 9999, &wait) == UAC_ALT_NONE && RdcuUacPaceAltRelease(&a, &P, base + 9999, &wait) == UAC_ALT_NONE);
        RdcuUacPaceDone(&P, UAC_PACE_DONE); VX(P.Silent);
        RdcuUacPaceInit(&P, 0); VX(RdcuUacPaceBegin(&P) == UAC_PACE_SEND);

        /* The alternate: selected at once, kept over a stop for 2 s, back with no request. */
        RdcuUacPaceInit(&P, 0); RdcuUacPaceAltInit(&a);
        VX(RdcuUacPaceAltRelease(&a, &P, base, &wait) == UAC_ALT_NONE && RdcuUacPaceAltStart(&a, &P, 0, base, &wait) == UAC_ALT_NONE);
        VX(RdcuUacPaceAltStart(&a, &P, 1, base, &wait) == UAC_ALT_SET);
        RdcuUacPaceAltDone(&a, 1, 1, base);
        VX(RdcuUacPaceAltStart(&a, &P, 1, base, &wait) == UAC_ALT_NONE && RdcuUacPaceAltRelease(&a, &P, base + 9000, &wait) == UAC_ALT_NONE);
        RdcuUacPaceAltStop(&a, base + 5000);
        RdcuUacPaceAltStop(&a, base + 6000);        /* a second stop is none */
        VX(RdcuUacPaceAltRelease(&a, &P, base + 5000, &wait) == UAC_ALT_WAIT && wait == 2000);
        VX(RdcuUacPaceAltRelease(&a, &P, base + 6999, &wait) == UAC_ALT_WAIT && wait == 1);
        VX(RdcuUacPaceAltStart(&a, &P, 1, base + 6999, &wait) == UAC_ALT_KEEP && a.Running);
        RdcuUacPaceAltStop(&a, base + 7000);
        VX(RdcuUacPaceAltRelease(&a, &P, base + 9000, &wait) == UAC_ALT_SET);
        RdcuUacPaceAltDone(&a, 0, 1, base + 9000);
        VX(!a.Selected && !a.Running && RdcuUacPaceAltRelease(&a, &P, base + 20000, &wait) == UAC_ALT_NONE);
        /* Rapid starts and stops at one alternate: one SET_INTERFACE. */
        for (i = n = 0; i < 200; i++) {
            if (RdcuUacPaceAltStart(&a, &P, 2, base + 20 * i, &wait) == UAC_ALT_SET) { n++; RdcuUacPaceAltDone(&a, 2, 1, base + 20 * i); }
            RdcuUacPaceAltStop(&a, base + 20 * i + 10);
            VX(RdcuUacPaceAltRelease(&a, &P, base + 20 * i + 15, &wait) == UAC_ALT_WAIT);
        }
        VX(n == 1);
        /* Another alternate: not within 200 ms of the last selection. */
        RdcuUacPaceAltDone(&a, 2, 1, base + 50000); RdcuUacPaceAltStop(&a, base + 50010);
        VX(RdcuUacPaceAltStart(&a, &P, 3, base + 50020, &wait) == UAC_ALT_WAIT && wait == 180 && !a.Running);
        VX(RdcuUacPaceAltStart(&a, &P, 3, base + 50200, &wait) == UAC_ALT_SET);
        /* The hold is the longer where the release is short. */
        P.Settings.ReleaseMs = 0;
        VX(RdcuUacPaceAltRelease(&a, &P, base + 50050, &wait) == UAC_ALT_WAIT && wait == 150);
        VX(RdcuUacPaceAltRelease(&a, &P, base + 50200, &wait) == UAC_ALT_SET);
    }
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_ARGS(rdcuauvmBody)
{
    (void)argc; (void)argv;
    Corrections();
    Capture();
    Pacing();
    if (VxFailed) { printf("FAIL rdcuauvm: %u of %u checks\n", VxFailed, VxChecks); return 1; }
    printf("PASS rdcuauvm: %u checks\n", VxChecks);
    return 0;
}
