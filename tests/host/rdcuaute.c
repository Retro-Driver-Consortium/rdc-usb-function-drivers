/* rdcuaute.c - the vectors of the sound engine (design record 0017, section
 * 10.5; roadmap task 7.3): mixing and sample rate conversion, the formats
 * read and written, capture, the stream and mixer requests, the attenuation
 * and the idle stop, on src/class/audio/rdcuauen.c (WINUSB 1.4-pre's aeng.c
 * as it arrived) with a fake device and a fake host.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "rdcuauen.h"

static unsigned int Checks, Failed;
static void Check(int ok, const char *what, unsigned int line)
{
    Checks++;
    if (!ok) { Failed++; printf("FAIL line %u: %s\n", line, what); }
}
#define CK(x) Check((x) != 0, #x, __LINE__)

/* -- the fake host ---------------------------------------------------------- */

static u32 Now;
static u32 Ms(void) { return Now; }

#define NRING 40
static struct winring *Rings[NRING];
static struct winring *RingAt(u32 at) { return at < NRING ? Rings[at] : NULL; }

static const struct aehost Host = { Ms, RingAt, NULL, 70, 70, 25, 25, 1, 0, NULL, NULL, NULL };

/* A ring of the host's interface: the 32-byte header, then the data. */
typedef struct { struct winring h; u8 data[0x20000]; } RING;
static RING R[NRING];

static u32 NewRing(u32 at, u32 size)
{
    memset(&R[at], 0, sizeof(R[at]));
    R[at].h.magic = WINRING_MAGIC;
    R[at].h.size = size;
    Rings[at] = &R[at].h;
    return at;
}

static void Put(RING *r, const u8 *b, u32 n)
{
    u32 i;
    for (i = 0; i < n; i++) r->data[(r->h.wr + i) % r->h.size] = b[i];
    r->h.wr += n;
}

static void Put16(RING *r, int l, int rr)
{
    u8 b[4];
    b[0] = (u8)l; b[1] = (u8)((unsigned)l >> 8); b[2] = (u8)rr; b[3] = (u8)((unsigned)rr >> 8);
    Put(r, b, 4);
}

static int Get16(const u8 *p) { return (s16)(p[0] | p[1] << 8); }

#define PI2 6.283185307179586
static int Round(double v) { return (int)(v < 0 ? v - 0.5 : v + 0.5); }

/* -- the fake device: 16-bit stereo rings of 64 KiB -------------------------- */

#define DEVRING 0x10000UL
static struct adev Dev;
static struct adevops Ops;
static u8 Out[DEVRING], In[DEVRING];
static u32 PosOut, PosIn, VolCalls, SrcSet;
static int Starts[2], Stops[2];
static u32 VolSet[MX_COUNT];

static int FStart(struct adev *a, int dir) { (void)a; Starts[dir]++; if (dir) PosIn = 0; else PosOut = 0; return 0; }
static void FStop(struct adev *a, int dir) { (void)a; Stops[dir]++; }
static u32 FPos(struct adev *a, int dir) { (void)a; return dir ? PosIn : PosOut; }
static void FVol(struct adev *a, int ctl, u32 lr) { (void)a; VolSet[ctl] = lr; VolCalls++; }
static void FSrc(struct adev *a, int src) { (void)a; SrcSet = (u32)src; }

/* The engine's lead of silence: 70 ms at 48 kHz (latency_bytes), where the
   first mixed frame lands in the device's ring. */
#define LEAD (48000UL / 1000 * 70 * 4)

static void Fresh(void)
{
    aeng_shutdown();                /* every device the engine had is forgotten */
    memset(&Dev, 0, sizeof(Dev));
    memset(&Ops, 0, sizeof(Ops));
    Ops.start = FStart; Ops.stop = FStop; Ops.pos = FPos; Ops.set_vol = FVol; Ops.set_src = FSrc;
    Dev.ops = &Ops;
    Dev.caps = WINAC_OUT | WINAC_IN;
    Dev.insrcs = AS_MIC | AS_LINE;
    Dev.out.buf = Out; Dev.out.size = DEVRING; Dev.out.period = 1024; Dev.out.rate = 48000;
    Dev.out.noflush = 1; Dev.out.present = 1;
    Dev.in.buf = In; Dev.in.size = DEVRING; Dev.in.period = 1024; Dev.in.rate = 48000;
    Dev.in.noflush = 1; Dev.in.present = 1;
    memcpy(Dev.name, "fake", 5);
    memset(Out, 0x55, sizeof(Out));
    memset(In, 0, sizeof(In));
    PosOut = PosIn = VolCalls = SrcSet = 0;
    Starts[0] = Starts[1] = Stops[0] = Stops[1] = 0;
    memset(VolSet, 0, sizeof(VolSet));
    memset(Rings, 0, sizeof(Rings));
    Now = 1000;
    aeng_init(&Host);
    CK(adev_register(&Dev) == 0);
}

/* The device plays n frames; the engine is serviced. */
static void Play(u32 n)
{
    PosOut = (PosOut + n * 4) % DEVRING;
    aeng_poll();
}

static int OutL(u32 k) { return Get16(Out + (LEAD + k * 4) % DEVRING); }
static int OutR(u32 k) { return Get16(Out + (LEAD + k * 4 + 2) % DEVRING); }

static u32 Open(u32 at, u32 rate, u32 bits, u32 ch, u32 flt, u32 dir)
{
    u32 id = 0;
    CK(aeng_open(0, dir, at, rate, bits, ch, flt, &id) == WINE_OK);
    CK(aeng_ctl(id, AC_START, 0) == WINE_OK);
    return id;
}

/* A ramp, k * step - base, through a function: with such a loop written inline, MSVC 6.0 at
   /O2 built a program whose filling loop of 2,000 frames left one frame in the ring */
static int Ramp(u32 k, int step, int base) { return (int)k * step - base; }

/* -- mixing ------------------------------------------------------------------ */

static void TestPass(void)
{
    u32 k, bad = 0;
    Fresh();
    NewRing(1, 0x10000);
    for (k = 0; k < 2000; k++) Put16(&R[1], Ramp(k, 13, 13000), -Ramp(k, 13, 13000));
    Open(1, 48000, 16, 2, 0, 0);
    CK(Starts[0] == 1);
    Play(1024);
    for (k = 0; k < 1024; k++)
        if (OutL(k) != Ramp(k, 13, 13000) || OutR(k) != -Ramp(k, 13, 13000)) bad++;
    CK(bad == 0);
    /* the lead is silence */
    CK(Get16(Out) == 0 && Get16(Out + LEAD - 4) == 0);
}

static void TestMix(void)
{
    u32 k, bad = 0;
    Fresh();
    NewRing(1, 0x8000);
    NewRing(2, 0x8000);
    for (k = 0; k < 1500; k++) {
        Put16(&R[1], Ramp(k, 9, 9000), 1000);
        Put16(&R[2], 3000, -3000);
    }
    Open(1, 48000, 16, 2, 0, 0);
    Open(2, 48000, 16, 2, 0, 0);
    Play(1024);
    for (k = 0; k < 1024; k++)
        if (OutL(k) != Ramp(k, 9, 9000) + 3000 || OutR(k) != -2000) bad++;
    CK(bad == 0);
}

/* The soft limit above 28672: 32767 - 16769025 / (v - 28672 + 4095). */
static void TestLimit(void)
{
    static const int sum[6] = { 28672, 28673, 30000, 40000, 60000, -40000 };
    static const int want[6] = { 28672, 28673, 29675, 31680, 32294, -31680 };
    u32 k;
    int i;
    for (i = 0; i < 6; i++) {
        Fresh();
        NewRing(1, 0x4000);
        NewRing(2, 0x4000);
        for (k = 0; k < 1500; k++) {
            Put16(&R[1], sum[i] / 2, -(sum[i] / 2));
            Put16(&R[2], sum[i] - sum[i] / 2, -(sum[i] - sum[i] / 2));
        }
        Open(1, 48000, 16, 2, 0, 0);
        Open(2, 48000, 16, 2, 0, 0);
        Play(1024);
        CK(OutL(10) == want[i] && OutR(10) == -want[i]);
        CK(OutL(1000) == want[i]);
    }
}

static void TestVolume(void)
{
    u32 k, id, v = 0;
    Fresh();
    NewRing(1, 0x8000);
    for (k = 0; k < 1500; k++) Put16(&R[1], 20000, -20001);
    id = Open(1, 48000, 16, 2, 0, 0);
    /* a stream's volume: 0x7FFF + 1 of 65536, half */
    CK(aeng_ctl(id, AC_VOLUME, 0x7FFF7FFFUL) == WINE_OK);
    Play(512);
    CK(OutL(100) == 10000 && OutR(100) == -10001);
    CK(aeng_ctl(id, AC_VOLUME, 0xFFFFFFFFUL) == WINE_OK);
    /* the wave control: 0x4000 + 1 of 65536 */
    CK(aeng_mix(0, MX_WAVE, 1, 0x40004000UL, &v) == WINE_OK && v == 0x40004000UL);
    CK(VolSet[MX_WAVE] == 0x40004000UL);
    Play(512);
    CK(OutL(700) == 5000 && OutR(700) == -5001);
    /* the master muted: the device told 0, the mix scaled by 1/65536 */
    CK(aeng_mix(0, MX_MUTE, 1, 1, &v) == WINE_OK && v == 1);
    CK(VolSet[MX_MASTER] == 0);
    Play(256);
    CK(OutL(1200) == 0 && OutR(1200) == -1);
    CK(aeng_mix(0, MX_MUTE, 1, 0, &v) == WINE_OK && v == 0 && VolSet[MX_MASTER] == 0xFFFFFFFFUL);
    /* a control past MX_LINE is refused; MX_SRC takes only a source the device has */
    CK(aeng_mix(0, MX_COUNT, 1, 0, &v) == WINE_BADFN);
    CK(aeng_mix(0, MX_SRC, 1, AS_CD, &v) == WINE_OK && v == 0 && SrcSet == 0);
    CK(aeng_mix(0, MX_SRC, 1, AS_LINE, &v) == WINE_OK && v == AS_LINE && SrcSet == AS_LINE);
    CK(aeng_mix(5, MX_WAVE, 0, 0, &v) == WINE_NODEV);
}

/* -- formats read --------------------------------------------------------------- */

static void TestFormats(void)
{
    static const u8 u8m[1] = { 0xC0 };
    static const u8 s24[6] = { 0xAA, 0x34, 0x56, 0xBB, 0xCC, 0xF0 };
    static const u8 s32[8] = { 0x00, 0x11, 0x34, 0x12, 0x99, 0x99, 0xFF, 0xFF };
    static const u8 f32[8] = { 0x00, 0x00, 0x00, 0x3F, 0x00, 0x00, 0x80, 0xBE };   /* 0.5, -0.25 */
    static const u8 f32b[8] = { 0x00, 0x00, 0x00, 0x40, 0x00, 0x00, 0x80, 0xBF };  /* 2.0, -1.0 */
    static const u8 s16x6[12] = { 0x10, 0x00, 0x20, 0x00, 0x30, 0x00, 0x40, 0x00, 0x50, 0x00, 0x60, 0x00 };
    u32 k;
    /* one stream at a time, each on a fresh engine */
    Fresh(); NewRing(1, 0x1000);
    for (k = 0; k < 0x1000; k++) Put(&R[1], u8m, 1);
    Open(1, 48000, 8, 1, 0, 0);
    Play(256);
    CK(OutL(10) == 16384 && OutR(10) == 16384);
    Fresh(); NewRing(2, 0x3000);
    for (k = 0; k < 0x3000 / 6; k++) Put(&R[2], s24, 6);
    Open(2, 48000, 24, 2, 0, 0);
    Play(256);
    CK(OutL(10) == 0x5634 && OutR(10) == -3892);   /* 0xF0CC as signed */
    Fresh(); NewRing(3, 0x4000);
    for (k = 0; k < 0x4000 / 8; k++) Put(&R[3], s32, 8);
    Open(3, 48000, 32, 2, 0, 0);
    Play(256);
    CK(OutL(10) == 0x1234 && OutR(10) == -1);
    Fresh(); NewRing(4, 0x4000);
    for (k = 0; k < 0x4000 / 8; k++) Put(&R[4], f32, 8);
    Open(4, 48000, 32, 2, 1, 0);
    Play(256);
    CK(OutL(10) == 16384 && OutR(10) == -8192);
    Fresh(); NewRing(5, 0x4000);
    for (k = 0; k < 0x4000 / 8; k++) Put(&R[5], f32b, 8);
    Open(5, 48000, 32, 2, 1, 0);
    Play(256);
    CK(OutL(10) == 30720 && OutR(10) == -30720);     /* 32767 and -32767, then the soft limit */
    Fresh(); NewRing(6, 12 * 1024);
    for (k = 0; k < 1024; k++) Put(&R[6], s16x6, 12);
    Open(6, 48000, 16, 6, 0, 0);
    Play(256);
    CK(OutL(10) == 0x10 && OutR(10) == 0x20);        /* the first two channels */
}

/* -- rate conversion ---------------------------------------------------------- */

/* The frames of the device's output after the lead that are not silent, up
   to max: what a stream of a constant became, the filter's rise included. */
static u32 Count(u32 max)
{
    u32 k, n = 0;
    for (k = 0; k < max; k++) if (OutL(k) != 0) n++;
    return n;
}

static void TestRate(void)
{
    u32 k, bad = 0, cross = 0, n;
    int peak = 0, low = 0;
    /* DC at 44.1 kHz into 48 kHz: every phase's taps sum to 32767 (rdcuausr.h),
       so 10000 comes out as 10000 * 32767 >> 15 = 9999 once the 16 taps are full */
    Fresh();
    NewRing(1, 0x10000);
    for (k = 0; k < 4410; k++) Put16(&R[1], 10000, -10000);
    Open(1, 44100, 16, 2, 0, 0);
    for (k = 0; k < 20; k++) Play(512);
    for (k = 16; k < 4700; k++) if (OutL(k) != 9999 || OutR(k) != -10000) bad++;
    CK(bad == 0);
    /* 4410 frames at 44.1 kHz are 4800 at 48 kHz, all taken from the ring */
    n = Count(6000);
    printf("   44.1 kHz to 48 kHz: 4410 frames became %lu\n", (unsigned long)n);
    CK(n >= 4797 && n <= 4803);
    CK(R[1].h.rd == R[1].h.wr && (R[1].h.flags & RF_UNDERRUN));
    /* a 1 kHz tone of amplitude 10000 at 44.1 kHz: 2000 zero crossings a second, 198.3 in the
       4760 frames read, the amplitude kept within 2 % */
    Fresh();
    NewRing(1, 0x10000);
    for (k = 0; k < 4410; k++) Put16(&R[1], Round(10000.0 * sin(PI2 * 1000.0 * k / 44100.0)), 0);
    Open(1, 44100, 16, 2, 0, 0);
    for (k = 0; k < 20; k++) Play(512);
    for (k = 20; k < 4780; k++) {
        int v = OutL(k), u = OutL(k + 1);
        if (v > peak) peak = v;
        if (v < low) low = v;
        if ((v < 0) != (u < 0)) cross++;
    }
    printf("   1 kHz: %lu zero crossings, peaks %d and %d\n", (unsigned long)cross, peak, low);
    CK(cross >= 197 && cross <= 199);
    CK(peak >= 9800 && peak <= 10200 && low <= -9800 && low >= -10200);
}

/* Down by 2 (96 kHz into 48 kHz, the d2 table, cutoff 0.230 of the input
   rate): a tone at 40 kHz, above the output's 24 kHz, is attenuated; one
   at 6 kHz is kept. */
static int ToneOut(double hz)
{
    u32 k;
    int peak = 0;
    Fresh();
    NewRing(1, 0x20000);
    for (k = 0; k < 9600; k++) Put16(&R[1], Round(10000.0 * sin(PI2 * hz * k / 96000.0)), 0);
    Open(1, 96000, 16, 2, 0, 0);
    for (k = 0; k < 12; k++) Play(512);
    for (k = 40; k < 4700; k++) {
        int v = OutL(k);
        if (v < 0) v = -v;
        if (v > peak) peak = v;
    }
    return peak;
}

static void TestDown(void)
{
    int hi = ToneOut(40000.0), lo = ToneOut(6000.0);
    printf("   96 kHz to 48 kHz: a 40 kHz tone of 10000 peaks at %d, a 6 kHz tone at %d\n", hi, lo);
    CK(hi < 100);
    CK(lo > 9500 && lo < 10300);
}

/* A checksum of the conversion of a fixed sequence (a linear congruential
   walk), 22.05 kHz into 48 kHz, the up table: the same on every compiler. */
static u32 Crc(u32 c, const u8 *p, u32 n)
{
    u32 i;
    int b;
    for (i = 0; i < n; i++) {
        c ^= p[i];
        for (b = 0; b < 8; b++) c = (c >> 1) ^ (0xEDB88320UL & (0UL - (c & 1)));
    }
    return c;
}

static void TestChecksum(void)
{
    u32 k, x = 12345, c = 0xFFFFFFFFUL;
    Fresh();
    NewRing(1, 0x8000);
    for (k = 0; k < 2205; k++) {
        x = x * 1103515245UL + 12345UL;
        Put16(&R[1], (int)((x >> 16) & 0x3FFF) - 8192, (int)((x >> 3) & 0x3FFF) - 8192);
    }
    Open(1, 22050, 16, 2, 0, 0);
    for (k = 0; k < 20; k++) Play(512);
    for (k = 0; k < 4800; k++) {
        u8 b[4];
        int l = OutL(k), r = OutR(k);
        b[0] = (u8)l; b[1] = (u8)((unsigned)l >> 8); b[2] = (u8)r; b[3] = (u8)((unsigned)r >> 8);
        c = Crc(c, b, 4);
    }
    c = ~c;
    printf("   22.05 kHz to 48 kHz, 4800 frames: CRC-32 %08lx\n", (unsigned long)c);
    CK(c == 0x7e2b20d5UL);
}

/* -- capture ------------------------------------------------------------------- */

static void Capture(u32 n, int l, int r)
{
    u32 k;
    for (k = 0; k < n; k++) {
        u8 *p = In + (PosIn + k * 4) % DEVRING;
        p[0] = (u8)l; p[1] = (u8)((unsigned)l >> 8); p[2] = (u8)r; p[3] = (u8)((unsigned)r >> 8);
    }
    PosIn = (PosIn + n * 4) % DEVRING;
    aeng_poll();
}

static void TestCapture(void)
{
    u32 id;
    Fresh();
    NewRing(1, 0x1000); NewRing(2, 0x1200); NewRing(3, 0x1000); NewRing(4, 64);
    Open(1, 48000, 16, 1, 0, 1);
    Open(2, 48000, 24, 2, 0, 1);
    Open(3, 48000, 32, 4, 1, 1);
    id = Open(4, 48000, 16, 2, 0, 1);
    CK(Starts[1] == 1 && Starts[0] == 0);
    Capture(10, 1000, 3000);
    /* mono: the mean of the two */
    CK(R[1].h.wr == 20 && Get16(R[1].data) == 2000 && Get16(R[1].data + 18) == 2000 && R[1].h.pos == 20);
    /* 24-bit: a zero byte, then the 16 bits */
    CK(R[2].h.wr == 60 && R[2].data[0] == 0 && Get16(R[2].data + 1) == 1000 && Get16(R[2].data + 4) == 3000);
    /* float, four channels: the third and fourth silent */
    CK(R[3].h.wr == 160);
    {
        const u8 *p = R[3].data;
        u32 f0 = (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24;
        u32 f2 = (u32)p[8] | (u32)p[9] << 8 | (u32)p[10] << 16 | (u32)p[11] << 24;
        /* 1000 / 32768 = 0.030517578125 = 2^-5 * 0.9765625: 0x3CFA0000 */
        CK(f0 == 0x3CFA0000UL && f2 == 0);
    }
    /* a ring of 16 frames: the rest is an overrun */
    CK(R[4].h.wr == 40 && !(R[4].h.flags & RF_OVERRUN));
    Capture(10, 5, 6);
    CK(R[4].h.wr == 64 && (R[4].h.flags & RF_OVERRUN));
    /* a reset forgets what is queued and the flags */
    CK(aeng_ctl(id, AC_RESET, 0) == WINE_OK && R[4].h.wr == R[4].h.rd && !(R[4].h.flags & RF_OVERRUN));
}

/* -- the requests ------------------------------------------------------------------- */

static void TestRequests(void)
{
    u32 id = 0, i;
    struct adev two;
    Fresh();
    NewRing(1, 0x1800);
    NewRing(2, 0x1001);
    CK(aeng_open(0, 0, 1, 48000, 12, 2, 0, &id) == WINE_BADFN);
    CK(aeng_open(0, 0, 1, 48000, 16, 2, 1, &id) == WINE_BADFN);      /* float only at 32 bits */
    CK(aeng_open(0, 0, 1, 48000, 16, 0, 0, &id) == WINE_BADFN);
    CK(aeng_open(0, 0, 1, 48000, 16, 9, 0, &id) == WINE_BADFN);
    CK(aeng_open(0, 0, 1, 1999, 16, 2, 0, &id) == WINE_BADFN);
    CK(aeng_open(0, 0, 1, 384001, 16, 2, 0, &id) == WINE_BADFN);
    CK(aeng_open(0, 0, 9, 48000, 16, 2, 0, &id) == WINE_BADFN);      /* no ring there */
    CK(aeng_open(0, 0, 2, 48000, 16, 2, 0, &id) == WINE_BADFN);      /* not frames */
    CK(aeng_open(3, 0, 1, 48000, 16, 2, 0, &id) == WINE_NODEV);
    CK(aeng_open(0, 0, 1, 2000, 16, 2, 0, &id) == WINE_OK && id == 1);
    CK(aeng_open(0, 0, 1, 384000, 24, 8, 0, &id) == WINE_OK && id == 2);
    for (i = 3; i <= 32; i++) CK(aeng_open(0, 0, 1, 48000, 16, 2, 0, &id) == WINE_OK && id == i);
    CK(aeng_open(0, 0, 1, 48000, 16, 2, 0, &id) == WINE_BUSY);
    CK(aeng_ctl(0, AC_START, 0) == WINE_BADFN && aeng_ctl(33, AC_START, 0) == WINE_BADFN);
    CK(aeng_ctl(5, 99, 0) == WINE_BADFN);
    CK(aeng_ctl(5, AC_CLOSE, 0) == WINE_OK && aeng_ctl(5, AC_START, 0) == WINE_BADFN);
    CK(aeng_open(0, 0, 1, 48000, 16, 2, 0, &id) == WINE_OK && id == 5);
    /* a device with no recording side */
    memset(&two, 0, sizeof(two));
    two.ops = &Ops;
    two.caps = WINAC_OUT;
    two.out = Dev.out;
    CK(adev_register(&two) == 1);
    CK(aeng_open(1, 1, 1, 48000, 16, 2, 0, &id) == WINE_NODEV);
    /* a device registered again keeps its number; the ninth finds no room */
    CK(adev_register(&two) == 1 && adev_count() == 2);
    CK((two.caps & WINAC_SYNTH) && two.vol[MX_LINE] == 0 && two.vol[MX_CD] == 0xC000C000UL &&
       two.vol[MX_MASTER] == 0xFFFFFFFFUL);
    {
        static struct adev more[7];
        for (i = 0; i < 6; i++) { more[i].ops = &Ops; CK(adev_register(&more[i]) == (int)i + 2); }
        more[6].ops = &Ops;
        CK(adev_register(&more[6]) == -1);
    }
    aeng_shutdown();                /* while two, which the engine holds, is still here */
}

/* -- underrun, positions, idle stop ------------------------------------------------- */

static void TestService(void)
{
    u32 k, id;
    Fresh();
    NewRing(1, 0x1000);
    for (k = 0; k < 100; k++) Put16(&R[1], 1000, 1000);
    id = Open(1, 48000, 16, 2, 0, 0);
    Play(64);
    CK(!(R[1].h.flags & RF_UNDERRUN));
    CK(R[1].h.pos <= R[1].h.rd);
    for (k = 0; k < 12; k++) Play(512);
    CK(R[1].h.rd == 400 && (R[1].h.flags & RF_UNDERRUN));
    /* the device has played past the data: every byte heard */
    CK(R[1].h.pos == 400);
    /* closed: the playback side stops when it was idle for more than 2 s */
    CK(aeng_ctl(id, AC_CLOSE, 0) == WINE_OK);
    Now = 5000;
    aeng_poll();                     /* idle from here: 5000 | 1 */
    CK(Stops[0] == 0);
    Now = 7001;
    aeng_poll();
    CK(Stops[0] == 0);
    Now = 7002;
    aeng_poll();
    CK(Stops[0] == 1 && !Dev.out.running);
}

/* -- a direction its device has no ring or no rate for (record 0017, section 10.1) -- */

static void TestAbsent(void)
{
    static const u8 on[3] = { 0x90, 60, 100 };
    static struct winring rt;
    u32 id = 0, v = 0;
    int i;
    for (i = 0; i < 2; i++) {
        Fresh();
        if (i == 0) Dev.out.size = 0;           /* no playback ring */
        else Dev.out.rate = 0;                  /* no playback rate */
        NewRing(1, 0x1000);
        NewRing(2, 0x1000);
        CK(aeng_open(0, 0, 1, 48000, 16, 2, 0, &id) == WINE_NODEV);     /* wave */
        CK(aeng_open(0, 1, 2, 48000, 16, 2, 0, &id) == WINE_OK);       /* recording is there */
        memset(&rt, 0, sizeof(rt));
        rt.magic = WINRING_MAGIC;
        rt.size = 0x1000;
        CK(aeng_rt_open(&rt, 22050, MX_WAVE) == -1);                     /* real-time */
        CK(aeng_ds_open(0, &R[1].h, R[1].data, 22050, 16, 2, 0) == -1);  /* DirectSound */
        CK(aeng_dev_midi(0xFF, on, 3) == WINE_OK);                       /* synthesizer */
        aeng_midi(on, 3);
        CK(aeng_mix(0, MX_WAVE, 1, 0x80008000UL, &v) == WINE_OK);
        aeng_poll();
        aeng_tick();
        CK(Starts[0] == 0 && !Dev.out.running && Starts[1] == 1 && Dev.in.running);
    }
}

static int MidiAnswer;
static int FMidi(struct adev *a, const u8 *msg, int len)
{
    (void)a;
    CK(len == 3 && msg[0] == 0x90);
    return MidiAnswer;
}

static void TestDosHost(void)
{
    static const u8 midi[] = { 0x90, 60, 100 };
    static const int answers[] = { WINE_OK, WINE_BUSY, WINE_BADFN };
    struct aehost host;
    u32 stream;
    int i, ds;

    for (i = 0; i < 2; i++) {
        Fresh();
        host = Host;
        host.magic = i == 0 ? 0 : 0x47524452UL;
        aeng_init(&host);
        NewRing(1, 0x1000);
        if (i != 0) {
            CK(aeng_open(0, 0, 1, 48000, 16, 2, 0, &stream) != WINE_OK);
            CK(aeng_ds_open(0, &R[1].h, R[1].data, 48000, 16, 2, 0) == -1);
            R[1].h.magic = host.magic;
        }
        CK(aeng_open(0, 0, 1, 48000, 16, 2, 0, &stream) == WINE_OK);
        CK(aeng_ctl(stream, AC_CLOSE, 0) == WINE_OK);
        ds = aeng_ds_open(0, &R[1].h, R[1].data, 48000, 16, 2, 0);
        CK(ds >= 0);
        if (ds >= 0)
            aeng_ds_close(ds);
    }
    Dev.midiout = 1;
    Ops.midi = FMidi;
    for (MidiAnswer = 0; MidiAnswer < 3; MidiAnswer++)
        CK(aeng_dev_midi(0, midi, 3) == answers[MidiAnswer]);
}

/* -- the attenuation ------------------------------------------------------------------ */

static void TestAtt(void)
{
    u32 v;
    CK(aeng_att_cdb(65535) == 0 && aeng_att_cdb(70000) == 0);
    CK(aeng_att_cdb(0) == 0xFFFFFFFFUL);
    /* 20 log10(65535 / v) dB, in hundredths: 602.07, 2000.07, 4000.46, 9632.95 */
    v = aeng_att_cdb(32767); CK(v >= 601 && v <= 603);
    v = aeng_att_cdb(6553); CK(v >= 1999 && v <= 2001);
    v = aeng_att_cdb(655); CK(v >= 3999 && v <= 4001);
    v = aeng_att_cdb(1); CK(v >= 9631 && v <= 9634);
    printf("   attenuation: 32767 %lu, 6553 %lu, 655 %lu, 1 %lu (1/100 dB)\n", (unsigned long)aeng_att_cdb(32767),
           (unsigned long)aeng_att_cdb(6553), (unsigned long)aeng_att_cdb(655), (unsigned long)aeng_att_cdb(1));
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuauteBody)
{
    TestPass();
    TestMix();
    TestLimit();
    TestVolume();
    TestFormats();
    TestRate();
    TestDown();
    TestChecksum();
    TestCapture();
    TestRequests();
    TestService();
    TestAbsent();
    TestDosHost();
    TestAtt();
    if (Failed) { printf("FAIL rdcuaute: %u of %u checks\n", Failed, Checks); return 1; }
    printf("PASS rdcuaute: %u checks\n", Checks);
    return 0;
}
