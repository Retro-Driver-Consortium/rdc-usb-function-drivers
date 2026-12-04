/* rdcuauv3.c - the vectors of USB Audio 3.0 and the BADD profiles (design
 * records 0017, sections 5 and 9.10, and 0050, section 7; roadmap tasks 7.8
 * and 7.12). The layouts are the facts of WINUSB 1.4-pre's test model
 * (src/tests/qemu/dev-uacx.c), and the corrections of record 0017, section
 * 9.10 (the entity lengths, the eight format bytes, BADD's input power
 * domain, the profiles' directions, channel counts and terminal types) each
 * have a vector here; no 3.0 device and no model has been read.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include "rdcuaudd.h"
#include "rdcuaudv.h"
#include "rdcuaud3.h"
#include "rdcuaupl.h"
#include "rdcuauck.h"
#include "rdcuauvo.h"
#include "rdcuaucp.h"
#include "rdcuaura.h"
#include "rdcuauim.h"
#include "rdcuauvx.h"

static UAC_DESC D;
static UAC1_DESC O;
static UAC3_WORK W3;
static UAC_CAP_GRAPH G;
static UAC_CLOCKS K;
static UAC_CLOCK_WALK W;

static unsigned int Asked[8], AskedCount, Refuse, Quiet, ClusterBytes, ClusterChannels;

static int Cluster(void *context, unsigned int id, unsigned char *b, unsigned int *length)
{
    unsigned char a[15] = { 15, 0, 0x40, 0, 0, 0, 2, 4, 0, 0, 0, 4, 0, 0, 0 };
    unsigned int n = *length < 15 ? *length : 15;
    (void)context;
    if (AskedCount < 8) Asked[AskedCount] = id;
    AskedCount++;
    if (Quiet) return -1;
    if (Refuse) return 0;
    a[4] = (unsigned char)id; a[6] = (unsigned char)ClusterChannels;
    if (n > ClusterBytes) n = ClusterBytes;
    memcpy(b, a, n);
    *length = n;
    return 1;
}

static void Reset(void)
{
    AskedCount = Refuse = Quiet = 0; ClusterBytes = 15; ClusterChannels = 2;
}

/* A full function: clock 40 (fixed to the fake device's source), 1 -> FU 2 ->
 * OT 3 (speaker), IT 4 (microphone) -> FU 5 -> OT 6; power domain 11. more: the
 * units of every other kind between 4 and 6. */
static unsigned int Header, Delta;
static void Full(unsigned int iad, unsigned int more, unsigned int implicit)
{
    unsigned int start, total;
    VxConfig();
    if (iad) VxD("08 0b 00 03 01 01 30 00");
    VxIface(0, 0, 0, 1, 0x30);
    start = Header = VxN;
    VxD("0a 24 01 0a 00 00 00 00 00 00");
    VxD("0c 24 0b 28 03 07 00 00 00 00 00 00");
    VxD("14 24 02 01 01 01 00 28 00 00 00 00 01 00 00 00 00 00 00 00");
    VxD("13 24 07 02 01 0f 00 00 00 0c 00 00 00 0c 00 00 00 00 00");
    VxD("13 24 03 03 01 03 00 02 28 00 00 00 00 00 00 00 00 00 00");
    VxD("14 24 02 04 01 02 00 28 00 00 00 00 02 00 00 00 00 00 00 00");
    VxD("13 24 07 05"); VxB1(more ? 20 : 4); VxD("0f 00 00 00 0c 00 00 00 0c 00 00 00 00 00");
    if (more) {
        VxD("14 24 02 07 03 06 00 28 00 00 00 00 02 00 00 00 00 00 00 00");     /* line */
        VxD("0d 24 06 14 02 15 07 03 00 00 00 00 00");                          /* selector 20: 21 | 7 */
        VxD("10 24 05 15 02 16 07 00 00 00 00 01 00 00 00 00");                 /* mixer 21: 22, 7 */
        VxD("11 24 08 16 00 00 17 00 00 00 00 00 00 00 00 00 00");              /* effect 22: 23 */
        VxD("0c 24 09 17 00 00 01 18 00 00 00 00");                             /* processing 23: 24 */
        VxD("10 24 0a 18 00 00 01 19 00 00 00 00 00 00 00 00");                 /* extension 24: 25 */
        VxD("09 24 0e 19 04 00 00 00 00");                                      /* rate converter 25: 4 */
        VxD("0b 24 0d 2c 28 00 00 00 00 00 00");                                /* multiplier 44: 40 */
        VxD("0c 24 0c 2d 01 28 03 00 00 00 00 00");                             /* clock selector 45: 40 */
        VxD("05 24 7f 63 00");                                                  /* a subtype that is not known */
    }
    VxD("13 24 03 06 01 01 00 05 28 00 00 00 00 00 00 00 00 00 00");
    VxD("0d 24 10 0b 00 00 00 00 02 01 06 00 00");
    total = VxN - start + Delta;
    VxB[start + 4] = (unsigned char)total; VxB[start + 5] = (unsigned char)(total >> 8);
    VxD("07 05 85 03 06 00 04");                                                /* the interrupt endpoint */
    VxIface(1, 0, 0, 2, 0x30);
    VxIface(1, 1, 1, 2, 0x30);
    VxD("17 24 01 01 00 00 00 00 01 00 01 00 00 00 00 00 00 00 02 10 00 00 00");
    VxEp(0x01, implicit ? 0x05 : 0x0d, 388, 4);
    VxIface(2, 0, 0, 2, 0x30);
    VxIface(2, 1, 1, 2, 0x30);
    VxD("17 24 01 06 00 00 00 00 02 00 01 00 00 00 00 00 00 00 02 10 00 00 00");
    VxEp(0x82, implicit ? 0x25 : 0x05, 388, 4);
    VxEnd();
}

/* A BADD function: playback and capture packet sizes, 0 no such interface. */
static void BaddOf(unsigned int profile, unsigned int out, unsigned int in, unsigned int interval)
{
    unsigned int n = 1;
    VxConfig();
    VxD("08 0b 00"); VxB1(1 + (out != 0) + (in != 0)); VxD("01"); VxB1(profile); VxD("30 00");
    VxIface(0, 0, 0, 1, 0x30);
    if (out) {
        VxIface(n, 0, 0, 2, 0x30); VxIface(n, 1, 1, 2, 0x30);
        VxEp(0x01, 0x0d, out, interval); n++;
    }
    if (in) {
        VxIface(n, 0, 0, 2, 0x30); VxIface(n, 1, 1, 2, 0x30);
        VxEp(0x82, 0x05, in, interval);
    }
    VxEnd();
}

static int Open3(void)
{
    return RdcuUac3Open(VxB, VxN, 0, Cluster, 0, &W3, &D);
}

static int Hook(void *context, UAC_BYTE entity, int input, UAC_BYTE request, UAC_BYTE selector,
                unsigned char *bytes, unsigned int *length)
{
    int r = VxRequest(entity, input, request, selector, 0, bytes, *length);
    (void)context;
    if (r < 0) return 0;
    *length = (unsigned int)r;
    return 1;
}

static void Functions(void)
{
    UAC_FORMAT f[4];
    UAC_VOL_MAP map;
    UAC_CAP_LEVEL l;
    UAC_CLOCK_PATH path;
    unsigned int rates[8], n, i, iad, index, first;
    unsigned char setup[8];

    for (iad = 0; iad < 2; iad++) {
        Reset(); Full(iad, 0, 0);
        /* Off: no other entry opens it. */
        VX(RdcuUacVersion(VxB, VxN, 0) == 3 && RdcuUacOpen(VxB, VxN, 0, 1, &O, &D) == UAC_NO_AUDIO);
        VX(RdcuUacFirst(VxB, VxN, &first) == UAC_NO_AUDIO);
        VX(Open3() == UAC_OK && D.Version == 3 && !D.Listed && !W3.Profile && D.AltCount == 2 && !D.Skipped && !D.Faults);
        VX(AskedCount == 2 && Asked[0] == 1 && Asked[1] == 2);      /* each cluster once */
        VX(W3.DomainCount == 1 && W3.Domain[0] == 11);
        VX(D.Alt[0].Terminal == 1 && D.Alt[0].Channels == 2 && D.Alt[0].Subslot == 2 && D.Alt[0].Bits == 16 && D.Alt[0].Interface == 1);
        VX(RdcuUacPlanFormats(&D, 0, 1, f, 4) == 1 && f[0].Channels == 2 && RdcuUacPlanFormats(&D, 1, 1, f, 4) == 1);
        VX(RdcuUacPlanPick(&D, 0, 1, 2, 2, 16, UAC_PLAN_ANY_CONFIG, 96000, 1, &index) == UAC_OK);
        VX(RdcuUacVolFind(&D, 1, 2, &map) == 1 && map.Output == 3 && map.VolumeUnit == 2 && map.VolumeMode == UAC_VOL_MASTER && map.MuteUnit == 2);
        VX(map.VolumeExtra == 3 && RdcuUacVolJack(&D, 0, 1) == 0x0301 && RdcuUacVolJack(&D, 1, 6) == 0x0201);
        VX(RdcuUacCapBuild(&D, 6, &G) == 1 && G.RouteCount == 1 && !G.Chooser);
        RdcuUacCapPick(&D, &G, 1, 2, 0, 0, &l);
        VX(l.VolumeUnit == 5 && l.VolumeMode == UAC_VOL_MASTER && l.MuteUnit == 5);
        /* Its clock is a 2.0 clock's requests. */
        VxDevice(); VxMultiplier = 0; RdcuUacClockInit(&K, &D, Hook, 0);
        VX(RdcuUacClockRates(&K, &W, 1, rates, 8, &n) == UAC_OK && n == 2 && rates[0] == 44100 && rates[1] == 48000);
        VX(RdcuUacClockSet(&K, &W, 6, 44100, &path) == UAC_OK && Fd.Cur[40] == 44100 && path.Source == 40);
        VX(RdcuUacClockSet(&K, &W, 1, 48000, &path) == UAC_CLOCK_BUSY);
    }
    /* Every other unit: each stands as what can be read of it. */
    Reset(); Full(1, 1, 0);
    VX(Open3() == UAC_OK && !D.Faults && AskedCount == 2);
    VX(D.Entity[20] && D.Entity[21] && D.Entity[22] && D.Entity[25] && D.Entity[44] && D.Entity[45] && !D.Entity[99] && !D.Entity[11]);
    VX(RdcuUacVolJack(&D, 1, 6) == 0x0201);
    VX(W3.Bytes[D.Entity[20] + 2] == 5 && W3.Bytes[D.Entity[20] + 7] == 3 && W3.Bytes[D.Entity[45] + 2] == 11 && W3.Bytes[D.Entity[44] + 2] == 12);
    VX(RdcuUacClockPath(&D, 1, 0, &path) == UAC_OK && path.Source == 40);
    /* Implicit feedback: the same pairing. */
    Reset(); Full(1, 0, 1);
    VX(Open3() == UAC_OK && RdcuUacPlanFormats(&D, 0, 1, f, 4) == 0 && RdcuUacImplicitPair(&D, 1) == 1);
    VX(RdcuUacPlanFormats(&D, 0, 1, f, 4) == 1);

    /* The cluster request: refused, short, silent; none to ask. */
    Reset(); Full(1, 0, 0); Refuse = 1;
    VX(Open3() == UAC_NO_AUDIO && AskedCount == 2 && D.AltCount == 0);
    Reset(); ClusterBytes = 6; VX(Open3() == UAC_NO_AUDIO);
    Reset(); ClusterBytes = 7; VX(Open3() == UAC_OK);
    Reset(); ClusterChannels = 0; VX(Open3() == UAC_NO_AUDIO);
    Reset(); Quiet = 1; VX(Open3() == UAC3_SILENT && AskedCount == 1);
    Reset(); VX(RdcuUac3Open(VxB, VxN, 0, 0, 0, &W3, &D) == UAC_NO_AUDIO && AskedCount == 0);
    RdcuUac3ClusterSetup(3, 0x1234, 8, setup);
    VX(!memcmp(setup, "\xa1\x06\x34\x12\x03\x00\x08\x00", 8));

    /* A wrong total is passed over and said; a short alternate is left out; a
     * format beside Type I PCM's bits is too. */
    Reset(); Delta = 1; Full(1, 0, 0); Delta = 0;
    VX(Open3() == UAC_OK && D.Faults == UAC_FAULT_TOTAL && D.AltCount == 2);
    Full(1, 0, 0);
    for (i = 9; i < VxN; i += VxB[i]) if (VxB[i] == 23 && VxB[i + 3] == 1) break;
    memset(VxB + i + 10, 0, 4);
    VX(Open3() == UAC_OK && D.AltCount == 1 && D.Skipped == 1);
    VxB[i + 10] = 4; VX(Open3() == UAC_OK && D.AltCount == 1);      /* float of 16 bits */
    VxB[i + 18] = 4; VxB[i + 19] = 32; VX(Open3() == UAC_OK && D.AltCount == 2 && D.Alt[0].FormatTag == 3);
    /* Raw data at D6 becomes the 2.0 form's D31: a capture alternate that
     * names PCM and raw data keeps both, read with no encoding. */
    Full(1, 0, 0);
    for (i = 9; i < VxN; i += VxB[i]) if (VxB[i] == 23 && VxB[i + 3] == 6) break;
    VxB[i + 10] = 0x41;
    VX(Open3() == UAC_OK && D.AltCount == 2 && D.Alt[1].Formats == 0x80000001u && D.Alt[1].FormatTag == 0);
    /* A defined format the translation cannot carry (D5 DSD, D7-D31 other
       formats, D32 MPEG-4 AAC ELD; Table A-2) leaves the alternate out, not
       read as PCM. */
    {
        static const unsigned int defined[5][2] = {
            { 0, 0x20 }, { 0, 0x80 }, { 1, 0x01 }, { 3, 0x80 }, { 4, 0x01 }
        };
        unsigned int j;
        for (j = 0; j < 5; j++) {
            Full(1, 0, 0);
            for (i = 9; i < VxN; i += VxB[i]) if (VxB[i] == 23 && VxB[i + 3] == 6) break;
            VxB[i + 10] = 0x01;
            VxB[i + 10 + defined[j][0]] |= (unsigned char)defined[j][1];
            VX(Open3() == UAC_OK && D.AltCount == 1 && D.Skipped == 1);
        }
    }
    /* D33-D63 are reserved and dropped. */
    {
        unsigned int j;
        Full(1, 0, 0);
        for (i = 9; i < VxN; i += VxB[i]) if (VxB[i] == 23 && VxB[i + 3] == 6) break;
        VxB[i + 10] = 0x41;
        for (j = 0; j < 8; j++)
            VxB[i + 10 + j] |= (unsigned char)(j < 4 ? 0 : (j == 4 ? 0xfe : 0xff));
        VX(Open3() == UAC_OK && D.AltCount == 2 && D.Alt[1].Formats == 0x80000001u);
    }
    Full(1, 0, 0);
    VxB[i] = 22; VxB[i + 22] = 0; memmove(VxB + i + 22, VxB + i + 23, VxN - i - 23); VxN--;
    VxB[2] = (unsigned char)VxN; VxB[3] = (unsigned char)(VxN >> 8);
    VX(Open3() == UAC_OK && D.AltCount == 1 && D.Skipped == 1 && (D.Faults & UAC_FAULT_ALT));

    /* Refused: no header, two, one entity short of its form, two of one id. */
    Full(1, 0, 0); VxB[Header + 2] = 0x10; VX(Open3() == UAC_BAD_DESCRIPTOR);
    Full(1, 0, 0); VxB[Header + 12] = 1; VX(Open3() == UAC_BAD_DESCRIPTOR);
    Full(1, 0, 0); VxB[Header + 13 + 12] = 40; VX(Open3() == UAC_BAD_DESCRIPTOR);
    /* Not a 3.0 function, not there, another function's interface. */
    Full(1, 0, 0); VX(RdcuUac3Open(VxB, VxN, 1, Cluster, 0, &W3, &D) == UAC_BAD_DESCRIPTOR);
    Reset(); Full(0, 0, 0);
    VX(Open3() == UAC_OK && !W3.Profile && !D.Listed && D.AltCount == 2 && AskedCount == 2);
    VX(RdcuUac3Open(VxB, VxN, 1, Cluster, 0, &W3, &D) == UAC_NO_AUDIO);
    VX(RdcuUac3Open(VxB, VxN, 9, Cluster, 0, &W3, &D) == UAC_NO_AUDIO);
    VX(RdcuUac3Open(VxB, VxN, 300, Cluster, 0, &W3, &D) == UAC_BAD_DESCRIPTOR);
    {
        VXL v = VxPlain();
        Vx2(&v); VX(Open3() == UAC_BAD_DESCRIPTOR);
    }
}

static unsigned int Posted[8], PostCount, PostQuiet;
static int Power(void *context, UAC_BYTE entity, int input, UAC_BYTE request, UAC_BYTE selector,
                 unsigned char *bytes, unsigned int *length)
{
    (void)context;
    if (PostCount < 8) Posted[PostCount] = entity;
    PostCount++;
    VX(!input && request == 1 && selector == 2 && *length == 1 && bytes[0] == 0);
    if (PostQuiet && PostCount >= PostQuiet) return -1;
    return entity != 12;
}

static void Profiles(void)
{
    static const struct { unsigned int Out, In, Channels, Subslot; } v[4] = {
        { 0x60, 0x62, 1, 2 }, { 0x90, 0x93, 1, 3 }, { 0xc0, 0xc4, 2, 2 }, { 0x120, 0x126, 2, 3 }
    };
    UAC_VOL_MAP map;
    UAC_FORMAT f[4];
    UAC_CAP_LEVEL l;
    UAC_CLOCK_PATH path;
    UAC_RATE r;
    unsigned int i, p, index, n, rates[4];

    /* The generic profile: out, in or both, mono or stereo. */
    for (p = 0x20; p <= 0x20; p++) for (i = 0; i < 4; i++) {
        Reset(); BaddOf(p, v[i].Out, v[i].In, 4);
        VX(RdcuUacOpen(VxB, VxN, 0, 1, &O, &D) == UAC_NO_AUDIO);
        VX(Open3() == UAC_OK && D.Version == 3 && D.Listed && W3.Profile == p && D.AltCount == 2 && !D.Faults && AskedCount == 0);
        VX(W3.DomainCount == 2 && W3.Domain[0] == 10 && W3.Domain[1] == 11);
        VX(D.Alt[0].Terminal == 1 && D.Alt[0].Channels == v[i].Channels && D.Alt[0].Subslot == v[i].Subslot && D.Alt[0].Bits == 8 * v[i].Subslot);
        VX(D.Alt[1].Terminal == 6 && D.Alt[1].Channels == v[i].Channels);
        VX(RdcuUacPlanFormats(&D, 0, 1, f, 4) == 1 && RdcuUacPlanFormats(&D, 1, 1, f, 4) == 1);
        /* 48 kHz alone, and the packet holds it. */
        VX(RdcuUacPlanPick(&D, 0, 1, v[i].Channels, v[i].Subslot, 8 * v[i].Subslot, UAC_PLAN_ANY_CONFIG, 48000, 1, &index) == UAC_OK && index == 0);
        VX(RdcuUacPlanPick(&D, 1, 6, v[i].Channels, v[i].Subslot, 8 * v[i].Subslot, UAC_PLAN_ANY_CONFIG, 48000, 1, &index) == UAC_OK && index == 1);
        VX(RdcuUacPlanPick(&D, 0, 1, v[i].Channels, v[i].Subslot, 8 * v[i].Subslot, UAC_PLAN_ANY_CONFIG, 44100, 1, &index) == UAC_NO_AUDIO);
        VX(RdcuUacRateInitialize(&r, 48000, 1, 4, v[i].Channels * v[i].Subslot, RdcuUacPlanCapacity(D.Alt[0].MaxPacket)) && RdcuUacRateNextBytes(&r) == v[i].Out);
        /* No request for the rate. */
        VxDevice(); RdcuUacClockInit(&K, &D, Hook, 0);
        VX(RdcuUacClockRates(&K, &W, 1, rates, 4, &n) == UAC_OK && n == 1 && rates[0] == 48000 && Fd.Requests == 0);
        VX(RdcuUacClockSet(&K, &W, 1, 48000, &path) == UAC_OK && RdcuUacClockSet(&K, &W, 6, 48000, &path) == UAC_OK && Fd.Requests == 0);
        RdcuUacClockRelease(&K, &path, 48000);
        for (n = 0; n < UAC_CLOCK_CLAIMS; n++) VX(K.Claim[n].Users == 0);
        VX(RdcuUacClockSet(&K, &W, 1, 96000, &path) == UAC_CLOCK_RATE && RdcuUacClockSet(&K, &W, 5, 48000, &path) == UAC_CLOCK_RATE);
        /* A mute on the master, a volume on each channel. */
        VX(RdcuUacVolFind(&D, 1, v[i].Channels, &map) == 1 && map.VolumeUnit == 2 && map.VolumeMode == UAC_VOL_CHANNEL && map.VolumeChannels == v[i].Channels);
        VX(map.MuteUnit == 2 && map.MuteMode == UAC_VOL_MASTER && map.MuteExtra == 0 && map.Output == 3);
        VX(RdcuUacCapBuild(&D, 6, &G) == 1);
        RdcuUacCapPick(&D, &G, 1, v[i].Channels, 0, 0, &l);
        VX(l.VolumeUnit == 5 && l.VolumeMode == UAC_VOL_CHANNEL && l.VolumeChannels == v[i].Channels && l.MuteUnit == 5);
        /* At Full Speed, one frame a packet. */
        BaddOf(p, v[i].Out, v[i].In, 1);
        VX(Open3() == UAC_OK && RdcuUacPlanPick(&D, 0, 1, v[i].Channels, v[i].Subslot, 8 * v[i].Subslot, UAC_PLAN_ANY_CONFIG, 48000, 0, &index) == UAC_OK);
    }
    /* XP's function configuration is the same stereo I/O with the IAD removed. */
    Reset(); BaddOf(0x20, 0xc0, 0xc4, 4);
    for (i = 0; i < 2; i++) {
        if (i) {
            memmove(VxB + 9, VxB + 17, VxN - 17); VxN -= 8; VxEnd();
            VX(VxN == 68);
        }
        VX(Open3() == UAC_OK && W3.Profile == 0x20 && D.Listed &&
           D.AltCount == 2 && !D.Faults && AskedCount == 0);
        VX(RdcuUacVolJack(&D, 0, 1) == 0x0300 && RdcuUacVolJack(&D, 1, 6) == 0x0200);
        VX(RdcuUacPlanPick(&D, 0, 1, 2, 2, 16, UAC_PLAN_ANY_CONFIG, 48000, 1, &index) == UAC_OK && index == 0);
        VX(RdcuUacPlanPick(&D, 1, 6, 2, 2, 16, UAC_PLAN_ANY_CONFIG, 48000, 1, &index) == UAC_OK && index == 1);
    }
    /* An AS General descriptor in the last streaming alternate still
     * calls for full parsing, which refuses the missing AC header. */
    i = VxN - 7;
    VxN = i;
    VxD("17 24 01 06 00 00 00 00 02 00 01 00 00 00 00 00 00 00 02 10 00 00 00");
    VxEp(0x82, 0x05, 0xc4, 4);
    VxEnd();
    VX(Open3() == UAC_NO_AUDIO && !W3.Profile);
    VxN = i;
    VxEp(0x82, 0x05, 0xc4, 4);
    VxEnd();

    /* A short CS AC header is still evidence of a full function. */
    memmove(VxB + 21, VxB + 18, VxN - 18);
    VxB[18] = 3; VxB[19] = 0x24; VxB[20] = 1; VxN += 3; VxEnd();
    VX(Open3() == UAC_BAD_DESCRIPTOR && !W3.Profile);

    /* Each other profile's valid shape: its directions, channel counts and
       terminal types (8.1 to 8.7); what is not its shape is refused. */
    {
        static const struct { unsigned int P, Out, In, Jack, InJack; } c[6] = {
            { 0x21, 0xc0, 0, 0x0302, 0 },
            { 0x22, 0xc0, 0, 0x0301, 0 },
            { 0x23, 0, 0x62, 0, 0x0201 },
            { 0x24, 0xc0, 0x62, 0x0402, 0x0402 },
            { 0x25, 0xc0, 0x62, 0x0402, 0x0402 },
            { 0x26, 0x60, 0x62, 0x0403, 0x0403 }
        };
        for (i = 0; i < 6; i++) {
            Reset(); BaddOf(c[i].P, c[i].Out, c[i].In, 4);
            VX(Open3() == UAC_OK && W3.Profile == c[i].P && !D.Faults && AskedCount == 0);
            VX(W3.DomainCount == (c[i].In ? 2U : 1U) && W3.Domain[0] == 10 &&
               (!c[i].In || W3.Domain[1] == 11));
            if (c[i].Out)
                VX(RdcuUacVolJack(&D, 0, 1) == c[i].Jack);
            if (c[i].In)
                VX(RdcuUacVolJack(&D, 1, 6) == c[i].InJack);
        }
        /* The headset and speakerphone pairs carry their bAssocTerminal:
           IT4 says 3, OT3 4. */
        Reset(); BaddOf(0x24, 0xc0, 0x62, 4);
        VX(Open3() == UAC_OK && W3.Bytes[D.Entity[3] + 6] == 4 && W3.Bytes[D.Entity[4] + 6] == 3);
        Reset(); BaddOf(0x26, 0x60, 0x62, 4);
        VX(Open3() == UAC_OK && W3.Bytes[D.Entity[3] + 6] == 4 && W3.Bytes[D.Entity[4] + 6] == 3);
        /* A direction or a channel count that is not the profile's is refused. */
        Reset(); BaddOf(0x21, 0xc0, 0x62, 4); VX(Open3() == UAC_BAD_DESCRIPTOR);
        Reset(); BaddOf(0x21, 0x60, 0, 4); VX(Open3() == UAC_BAD_DESCRIPTOR);
        Reset(); BaddOf(0x23, 0xc0, 0x62, 4); VX(Open3() == UAC_BAD_DESCRIPTOR);
        Reset(); BaddOf(0x24, 0xc0, 0xc4, 4); VX(Open3() == UAC_BAD_DESCRIPTOR);
        /* The widest alternate counts, even when the mono one came first. */
        Reset(); BaddOf(0x24, 0xc0, 0x62, 4);
        VxIface(2, 2, 1, 2, 0x30); VxEp(0x82, 0x05, 0xc4, 4); VxEnd();
        VX(Open3() == UAC_BAD_DESCRIPTOR);
        Reset(); BaddOf(0x25, 0x60, 0x62, 4); VX(Open3() == UAC_BAD_DESCRIPTOR);
        Reset(); BaddOf(0x26, 0xc0, 0x62, 4); VX(Open3() == UAC_BAD_DESCRIPTOR);
    }
    /* One direction alone; a size that is none of the table's; a profile that is not one. */
    BaddOf(0x21, 0xc0, 0, 4); VX(Open3() == UAC_OK && D.AltCount == 1 && D.Entity[2] && !D.Entity[5]);
    BaddOf(0x23, 0, 0x62, 4); VX(Open3() == UAC_OK && D.AltCount == 1 && !D.Entity[2] && D.Entity[5]);
    BaddOf(0x20, 0xc0, 0x64, 4); VX(Open3() == UAC_OK && D.AltCount == 1 && D.Skipped == 1 && !D.Entity[5]);
    BaddOf(0x20, 0x61, 0x64, 4); VX(Open3() == UAC_NO_AUDIO);
    BaddOf(0x1f, 0xc0, 0xc4, 4); VX(Open3() == UAC_NO_AUDIO && !W3.Profile);
    BaddOf(0x27, 0xc0, 0xc4, 4); VX(Open3() == UAC_NO_AUDIO);
    /* The control interface said again, twice and past the domains held:
     * refused, one domain listed. */
    for (n = 2; n <= UAC3_DOMAINS + 1; n += UAC3_DOMAINS - 1) {
        VxConfig(); VxD("08 0b 00 02 01 20 30 00");
        for (i = 0; i < n; i++) VxIface(0, 0, 0, 1, 0x30);
        VxIface(1, 0, 0, 2, 0x30); VxIface(1, 1, 1, 2, 0x30);
        VxEp(0x01, 0x0d, 0xc0, 4);
        VxEnd();
        VX(Open3() == UAC_BAD_DESCRIPTOR && W3.DomainCount == 1);
    }

    /* BADD capture wakes domain 11 together with domain 10. */
    Reset(); BaddOf(0x24, 0xc0, 0x62, 4); VX(Open3() == UAC_OK);
    PostCount = PostQuiet = 0;
    VX(RdcuUac3Power(&W3, Power, 0) == 2 && PostCount == 2 && Posted[0] == 10 && Posted[1] == 11);

    /* Power: each domain, one refused, one that does not answer. */
    Reset(); Full(1, 0, 0); VX(Open3() == UAC_OK);
    W3.DomainCount = 3; W3.Domain[1] = 12; W3.Domain[2] = 13;
    PostCount = PostQuiet = 0;
    VX(RdcuUac3Power(&W3, Power, 0) == 2 && PostCount == 3 && Posted[0] == 11 && Posted[2] == 13);
    PostCount = 0; PostQuiet = 2;
    VX(RdcuUac3Power(&W3, Power, 0) == 1 && PostCount == 2);
}

/* Every byte of a full function and of a profile changed: opened or refused,
 * never past the storage, the requests bounded; and cut short everywhere. */
static void Hostile(void)
{
    static const struct { unsigned int Sub, Length; } least[] = {
        { 1, 10 }, { 2, 20 }, { 3, 19 }, { 5, 14 }, { 6, 12 }, { 7, 11 }, { 8, 17 }, { 9, 10 }, { 10, 16 }, { 11, 12 },
        { 12, 12 }, { 13, 11 }, { 14, 9 }, { 16, 12 }
    };
    static const unsigned char to[7] = { 0x00, 0x01, 0x02, 0x7f, 0x80, 0xfe, 0xff };
    unsigned char *tight;
    unsigned int i, k, kind, n, was;
    int rc;
    for (kind = 0; kind < 2; kind++) {
        Reset();
        if (kind) BaddOf(0x20, 0xc0, 0xc4, 4); else Full(1, 1, 0);
        for (i = 0; i < VxN; i++) for (k = 0; k < 7; k++) {
            was = VxB[i]; VxB[i] = to[k]; AskedCount = 0;
            tight = (unsigned char *)malloc(VxN);
            if (!tight) exit(1);
            memcpy(tight, VxB, VxN);
            rc = RdcuUac3Open(tight, VxN, 0, Cluster, 0, &W3, &D);
            VX(rc == UAC_OK || rc == UAC_BAD_DESCRIPTOR || rc == UAC_NO_AUDIO);
            VX(AskedCount <= UAC3_CLUSTERS);
            if (rc == UAC_OK) {
                (void)RdcuUacCapBuild(&D, 6, &G);
                VX(D.Length == W3.Used && D.AltCount >= 1);
            }
            free(tight);
            VxB[i] = (unsigned char)was;
        }
        for (n = 0; n < VxN; n++) {
            tight = (unsigned char *)malloc(n ? n : 1);
            if (!tight) exit(1);
            memcpy(tight, VxB, n);
            VX(RdcuUac3Open(tight, n, 0, Cluster, 0, &W3, &D) == UAC_BAD_DESCRIPTOR);
            free(tight);
        }
    }
    /* A last descriptor longer than what is left. */
    Reset(); Full(1, 0, 0); VxB[VxN - 7] = 8; VX(Open3() == UAC_BAD_DESCRIPTOR);
    /* More than the storage holds is refused, and nothing is written past it:
     * a rate converter of 9 bytes stands there at 16, an alternate of 39 at
     * 38; 239 and 114 of them fill it to its last byte. */
    for (k = 0; k < 2; k++) {
        VxConfig(); VxD("08 0b 00 02 01 01 30 00");
        VxIface(0, 0, 0, 1, 0x30);
        VxD("0a 24 01 0a 00 00 00 00 00 00");
        for (i = 1; i <= 239; i++) { VxD("09 24 0e"); VxB1(i); VxD("01 00 00 00 00"); }
        VxIface(1, 0, 0, 2, 0x30);
        for (i = 1; i <= 114 + k; i++) {
            VxD("09 04 01"); VxB1(i); VxD("01 01 02 30 00");
            VxD("17 24 01 01 00 00 00 00 01 00 01 00 00 00 00 00 00 00 02 10 00 00 00");
            VxEp(0x01, 0x0d, 388, 4);
        }
        VxEnd();
        Reset();
        VX(Open3() == (k ? UAC_BAD_DESCRIPTOR : UAC_OK) && W3.Full == k && W3.Used == UAC3_BYTES);
    }
    /* Each entity one byte short of what is read of it, and not; a short header. */
    for (i = 0; i < sizeof(least) / sizeof(least[0]); i++) for (k = 0; k < 2; k++) {
        VxConfig(); VxD("08 0b 00 02 01 01 30 00");
        VxIface(0, 0, 0, 1, 0x30);
        if (least[i].Sub != 1) VxD("0a 24 01 0a 00 00 00 00 00 00");
        n = VxN;
        VxB1(least[i].Length - k); VxB1(0x24); VxB1(least[i].Sub); VxB1(9);
        while (VxN < n + least[i].Length - k) VxB1(1);
        VxIface(1, 0, 0, 2, 0x30); VxIface(1, 1, 1, 2, 0x30);
        VxD("17 24 01 01 00 00 00 00 01 00 01 00 00 00 00 00 00 00 02 10 00 00 00");
        VxEp(0x01, 0x0d, 388, 4);
        VxEnd();
        Reset(); rc = Open3();
        VX(k ? rc == UAC_BAD_DESCRIPTOR : rc == UAC_OK);
    }
    /* Clusters past the table: not asked. */
    VxConfig(); VxD("08 0b 00 02 01 01 30 00");
    VxIface(0, 0, 0, 1, 0x30);
    VxD("0a 24 01 0a 00 00 00 00 00 00");
    for (i = 1; i <= 40; i++) { VxD("14 24 02"); VxB1(i); VxD("01 01 00 28 00 00 00 00"); VxB2(i); VxD("00 00 00 00 00 00"); }
    VxIface(1, 0, 0, 2, 0x30); VxIface(1, 1, 1, 2, 0x30);
    VxD("17 24 01 01 00 00 00 00 01 00 01 00 00 00 00 00 00 00 02 10 00 00 00");
    VxEp(0x01, 0x0d, 388, 4);
    VxEnd();
    Reset(); VX(Open3() == UAC_OK && AskedCount == UAC3_CLUSTERS && (D.Faults & UAC_FAULT_TOTAL));
    /* Power domains: as many as are held, each said twice, opened with each
     * listed once; one more refused. */
    for (k = 0; k < 2; k++) {
        VxConfig(); VxD("08 0b 00 02 01 01 30 00");
        VxIface(0, 0, 0, 1, 0x30);
        VxD("0a 24 01 0a 00 00 00 00 00 00");
        for (i = 0; i < 2 * (UAC3_DOMAINS + k); i++) { VxD("0d 24 10"); VxB1(0x30 + i / 2); VxD("00 00 00 00 02 01 06 00 00"); }
        VxIface(1, 0, 0, 2, 0x30); VxIface(1, 1, 1, 2, 0x30);
        VxD("17 24 01 01 00 00 00 00 01 00 01 00 00 00 00 00 00 00 02 10 00 00 00");
        VxEp(0x01, 0x0d, 388, 4);
        VxEnd();
        Reset(); rc = Open3();
        VX(k ? rc == UAC_BAD_DESCRIPTOR : rc == UAC_OK && W3.DomainCount == UAC3_DOMAINS && W3.Domain[UAC3_DOMAINS - 1] == 0x30 + UAC3_DOMAINS - 1);
    }
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_ARGS(rdcuauv3Body)
{
    (void)argc; (void)argv;
    Functions();
    Profiles();
    Hostile();
    if (VxFailed) { printf("FAIL rdcuauv3: %u of %u checks\n", VxFailed, VxChecks); return 1; }
    printf("PASS rdcuauv3: %u checks\n", VxChecks);
    return 0;
}
