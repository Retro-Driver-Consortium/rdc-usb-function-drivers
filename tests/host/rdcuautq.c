/* rdcuautq.c - the host tests of task 7.1's list that the suites of tasks
 * 7.8 and 7.9 do not already read (design record 0017, section 10.6; roadmap
 * task 7.1):
 *
 *   - the topology and streaming alternates of the two captured sets no
 *     carried suite inventories: alc4080 (a UAC 2.0 codec's 67 alternates,
 *     three capture and three playback interfaces, six clocks) and cx31993m
 *     (three adaptive playback alternates on one clock source).  play2 and
 *     brio100 are rdcuaut1's, sbx4 is rdcuautd's, and umtab is the MIDI
 *     core's rdcumdtu;
 *   - the sample-rate request for the alternate a format picked: USB Audio
 *     1.0's SET_CUR of the data endpoint's SAMPLING_FREQ_CONTROL
 *     (RdcuUacEndpointRate, which no suite calls) for play2 and brio100, and
 *     2.0's SET_CUR of the clock source (RdcuUacClockSet) after a pick on
 *     cx31993m, checked byte for byte in the hook;
 *   - the feedback format a captured endpoint carries (play2's three-byte
 *     10.14 feedback at Full Speed, sbx4's four-byte 16.16 at High Speed),
 *     through RdcuUacRateFeedbackStride and the cadence.  The detection of
 *     a value in another format is rdcuauvn's (question 440);
 *   - the packet sizes of an asynchronous and an adaptive endpoint over one
 *     second: the planner's margin for the asynchronous endpoint (sbx4 at
 *     High Speed, play2 at Full Speed) and its absence for the adaptive one
 *     (cx31993m), with the cadence the same second runs at.
 *
 * Host program only: no device, no emulator.  The captured sets are read
 * from tests/host/captured.  A check states a fact of the descriptor bytes,
 * cited by interface, alternate and field, or of the specification.
 *
 * usage: rdcuautq <tests/host/captured>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include <stdio.h>
#include <string.h>
#include "rdcuaudd.h"
#include "rdcuaudv.h"
#include "rdcuaupl.h"
#include "rdcuaura.h"
#include "rdcuauck.h"
#include "rdcuaucv.h"
#include "rdcuautx.h"

static UAC_DESC D;
static UAC1_DESC O;
static unsigned char Cap[4096];
static unsigned int CapLen;

static void Load(const char *name)
{
    CapLen = VxHex(name, Cap, sizeof(Cap));
    VX(CapLen > 9);
}

static unsigned int ConfigFor(unsigned int channels)
{
    if (channels == 2) return 3;
    if (channels == 4) return 0x33;
    if (channels == 6) return 0x3f;
    if (channels == 8) return 0x63f;
    return 0;
}

/* What every alternate of the two 2.0 sets must be: a Type I PCM stream, a
 * service interval of one, no feedback endpoint, and runnable at High Speed.
 * The carried suites check each set's own fields; this is the whole list. */
static void Common(const UAC_ALT *a)
{
    VX(a->DataEndpoint != 0);
    VX(a->Interval == 1);
    VX(a->FeedbackEndpoint == 0);
    VX(a->FormatTag == UAC_TAG_PCM);
    VX(a->Channels >= 2 && a->Channels <= 8);
    VX(a->Subslot >= 2 && a->Subslot <= 4 && a->Bits == a->Subslot * 8);
    VX(RdcuUacPlanCapacity(a->MaxPacket) == a->MaxPacket);
    VX(RdcuUacPlanWhy(a, 1) == 0);
}

/* -- topology and streaming alternates -------------------------------------- */

/* alc4080: interface 1-3 capture, 4-6 playback; the counts are the alternate
 * descriptors of the set, less interface 6's eleventh, a format type 3 that
 * the parser leaves out (Skipped 1, no fault). */
static const struct ALCIF {
    unsigned int Interface, Count, Endpoint, Terminal, Attributes, Sync;
} AlcIf[6] = {
    { 1, 8, 0x81, 17, 0x05, 1 },
    { 2, 8, 0x83, 19, 0x05, 1 },
    { 3, 8, 0x84, 20, 0x05, 1 },
    { 4, 12, 0x05, 13, 0x09, 2 },
    { 5, 21, 0x06, 14, 0x09, 2 },
    { 6, 10, 0x08, 16, 0x09, 2 }
};

/* The layout each alternate of alc4080 names in its AS_GENERAL (channels and
 * bmChannelConfig) and FORMAT_TYPE (subslot and bits) descriptors: interfaces
 * 1 to 3 alternate 16- and 24-bit stereo, 4 names 2, 4, 6 and 8 channels in
 * three widths, 5 repeats stereo in three widths, and 6 alternates 16 and
 * 24 bits. */
static int AlcLayout(unsigned int iface, unsigned int alt, unsigned int *channels,
                     unsigned int *subslot, unsigned int *maxPacket)
{
    static const unsigned char F4Ch[12] = { 2, 2, 2, 4, 4, 4, 6, 6, 6, 8, 8, 8 };
    static const unsigned char F4Sub[12] = { 2, 3, 4, 2, 3, 4, 2, 3, 4, 2, 3, 4 };
    static const unsigned short F4Max[12] = { 124, 186, 248, 248, 372, 496, 372, 558, 744, 496, 744, 992 };
    static const unsigned short F5Max[3] = { 248, 372, 496 };
    if (iface >= 1 && iface <= 3) {
        *channels = 2; *subslot = (alt & 1) ? 2 : 3; *maxPacket = (alt & 1) ? 124 : 186;
    } else if (iface == 4 && alt >= 1 && alt <= 12) {
        *channels = F4Ch[alt - 1]; *subslot = F4Sub[alt - 1]; *maxPacket = F4Max[alt - 1];
    } else if (iface == 5 && alt >= 1 && alt <= 21) {
        *channels = 2; *subslot = (unsigned int)(alt - 1) % 3 + 2; *maxPacket = F5Max[(alt - 1) % 3];
    } else if (iface == 6 && alt >= 1 && alt <= 10) {
        *channels = 2; *subslot = (alt & 1) ? 2 : 3; *maxPacket = (alt & 1) ? 124 : 186;
    } else {
        return 0;
    }
    return 1;
}

static void Alc4080(void)
{
    static const unsigned int Clock[6] = { 1, 3, 4, 5, 6, 8 };
    static const unsigned int Term[6] = { 13, 14, 16, 17, 19, 20 };
    static const unsigned int Source[6] = { 5, 6, 8, 1, 3, 4 };
    UAC_FORMAT f[32], g[8];
    unsigned int first = 0, i, k = 0, seen, n = 0, t[8];
    unsigned int channels = 0, subslot = 0, bits, config, maxPacket = 0, found = 0;
    UAC_BYTE source = 0, numbers[8], pipes[8];
    const UAC_ALT *a;
    UAC_ALT saved;

    Load("alc4080-config0");
    memset(f, 0, sizeof(f));
    memset(g, 0, sizeof(g));
    memset(t, 0, sizeof(t));
    memset(numbers, 0, sizeof(numbers));
    memset(pipes, 0, sizeof(pipes));
    VX(RdcuUacFirst(Cap, CapLen, &first) == UAC_OK && first == 0);
    VX(RdcuUacVersion(Cap, CapLen, 0) == 2);
    VX(RdcuUacOpen(Cap, CapLen, 0, 1, &O, &D) == UAC_OK);
    VX(D.Version == 2 && D.Control == 0 && D.First == 0 && D.Count == 7);
    VX(D.AltCount == 67 && D.Skipped == 1 && D.Faults == 0);

    /* The AudioControl interface's entities: six clock sources, six input
     * and six output terminals, six feature units and one processing unit. */
    for (i = 0; i < 6; i++)
        VX(D.Entity[Clock[i]] && D.Bytes[D.Entity[Clock[i]] + 2] == 10);
    for (i = 0; i < 6; i++)
        VX(D.Entity[Term[i]] && (D.Bytes[D.Entity[Term[i]] + 2] == (i < 3 ? 2 : 3)));
    VX(D.Entity[25] && D.Bytes[D.Entity[25] + 2] == 6);
    VX(D.Entity[33] && D.Bytes[D.Entity[33] + 2] == 9);
    /* Each streaming terminal's clock, from its own bCSourceID and by the
     * walk: 13 to 5, 14 to 6 and 16 to 8 in, 17 to 1, 19 to 3 and 20 to 4 out. */
    VX(D.Bytes[D.Entity[13] + 7] == 5 && D.Bytes[D.Entity[17] + 8] == 1);
    for (i = 0; i < 6; i++)
        VX(RdcuUacClock(&D, (UAC_BYTE)Term[i], 0, &source) == UAC_OK && source == Source[i]);
    VX(RdcuUacClock(&D, 23, 0, &source) == UAC_CLOCK_INVALID);

    seen = 0;
    for (k = 0; k < 6; k++) {
        n = 0;
        for (i = 0; i < D.AltCount; i++) {
            a = &D.Alt[i];
            if (a->Interface != AlcIf[k].Interface) continue;
            n++;
            VX(a->Alternate == n);
            VX(a->DataEndpoint == AlcIf[k].Endpoint);
            VX(a->Terminal == AlcIf[k].Terminal);
            VX(a->Attributes == AlcIf[k].Attributes);
            VX((unsigned int)RdcuUacPlanSync(a) == AlcIf[k].Sync);
            Common(a);
            channels = subslot = maxPacket = 0;
            VX(AlcLayout(a->Interface, a->Alternate, &channels, &subslot, &maxPacket));
            config = ConfigFor(channels);
            bits = subslot * 8;
            VX(a->Channels == channels && a->Subslot == subslot && a->Bits == bits);
            VX(a->ChannelConfig == config && a->MaxPacket == maxPacket);
        }
        VX(n == AlcIf[k].Count);
        seen += n;
    }
    VX(seen == D.AltCount);

    /* Interface 6's eleventh alternate is a format type 3 (not Type I): the
     * one the parser leaves out without a fault (bytes of its AS_GENERAL). */
    {
        unsigned int off, start = 0;
        for (off = 9; off + 8 < CapLen && Cap[off] >= 2; off += Cap[off])
            if (Cap[off + 1] == 4 && Cap[off + 2] == 6 && Cap[off + 3] == 11) { start = off; break; }
        VX(start != 0);
        for (off = start + Cap[start]; off + 15 < CapLen && Cap[off] >= 2; off += Cap[off])
            if (Cap[off + 1] == 0x24 && Cap[off + 2] == 1) break;
        VX(off + 15 < CapLen && Cap[off] == 16 && Cap[off + 5] == 3);
    }
    for (i = 0; i < D.AltCount; i++)
        if (D.Alt[i].Interface == 6) VX(D.Alt[i].Alternate != 11);

    /* Three playback and three capture terminals, one per interface. */
    VX(RdcuUacPlanTerminals(&D, 0, 1, t, 8) == 3 && t[0] == 13 && t[1] == 14 && t[2] == 16);
    VX(RdcuUacPlanTerminals(&D, 1, 1, t, 8) == 3 && t[0] == 17 && t[1] == 19 && t[2] == 20);
    /* 12 layouts on interface 4, 3 on 5 and 2 on 6; 2 on each capture one. */
    VX(RdcuUacPlanFormats(&D, 0, 1, f, 32) == 17);
    VX(f[0].Channels == 2 && f[0].Subslot == 2 && f[0].Terminal == 13);
    VX(f[12].Terminal == 14 && f[15].Terminal == 16);
    VX(f[0].ChannelConfig == 3 && f[0].FormatTag == UAC_TAG_PCM);
    VX(RdcuUacPlanFormats(&D, 0, 1, f, 2) == 2);
    VX(RdcuUacPlanFormats(&D, 1, 1, g, 8) == 6);
    VX(g[0].Channels == 2 && g[0].Subslot == 2 && g[0].Terminal == 17);
    VX(g[2].Terminal == 19 && g[4].Terminal == 20);
    VX(g[0].ChannelConfig == 3 && g[0].FormatTag == UAC_TAG_PCM);
    VX(RdcuUacPlanPick(&D, 0, 0, 2, 2, 16, UAC_PLAN_ANY_CONFIG, 48000, 1, &k) == UAC_OK &&
       D.Alt[k].Interface == 4 && D.Alt[k].Alternate == 1);
    VX(RdcuUacPlanPick(&D, 0, 14, 2, 2, 16, UAC_PLAN_ANY_CONFIG, 48000, 1, &k) == UAC_OK &&
       D.Alt[k].Interface == 5 && D.Alt[k].Alternate == 1);
    VX(RdcuUacPlanPick(&D, 0, 0, 8, 3, 24, UAC_PLAN_ANY_CONFIG, 192000, 1, &k) == UAC_OK &&
       D.Alt[k].Interface == 4 && D.Alt[k].Alternate == 11);
    VX(RdcuUacPlanPick(&D, 1, 17, 2, 2, 16, UAC_PLAN_ANY_CONFIG, 48000, 1, &k) == UAC_OK &&
       D.Alt[k].Interface == 1 && D.Alt[k].Alternate == 1);
    /* An alternate whose bmChannelConfig differs is not the stream the
     * format names, though its channels and widths are the same. */
    for (i = 0; i < D.AltCount; i++)
        if (D.Alt[i].Interface == 4 && D.Alt[i].Alternate == 1) { found = i; break; }
    VX(found != 0);
    saved = D.Alt[found];
    D.Alt[found].ChannelConfig ^= 0x30;
    VX(RdcuUacPlanPick(&D, 0, 13, 2, 2, 16, saved.ChannelConfig, 48000, 1, &k) == UAC_NO_AUDIO);
    D.Alt[found] = saved;

    /* The whole configuration's alternate 0 interfaces, as a host lists them
     * for SELECT_CONFIGURATION: all eight, the HID interface 7 beside the
     * function's seven. */
    VX(RdcuUacAltZero(Cap, CapLen, numbers, pipes, 8, &n) == UAC_OK && n == 8);
    for (i = 0; i < 8; i++) VX(numbers[i] == i);
}

/* cx31993m: one AudioControl interface (0) and one streaming interface (1),
 * three adaptive playback alternates on clock source 30. */
static void Cx31993m(void)
{
    static const unsigned short Max[3] = { 248, 372, 496 };
    UAC_FORMAT f[4];
    unsigned int first = 0, i, k = 0, t[4];
    UAC_BYTE source = 0;
    const UAC_ALT *a;

    Load("cx31993m-config0");
    memset(f, 0, sizeof(f));
    memset(t, 0, sizeof(t));
    VX(RdcuUacFirst(Cap, CapLen, &first) == UAC_OK && first == 0);
    VX(RdcuUacVersion(Cap, CapLen, 0) == 2);
    VX(RdcuUacOpen(Cap, CapLen, 0, 1, &O, &D) == UAC_OK);
    VX(D.Version == 2 && D.Control == 0 && D.First == 0 && D.Count == 2);
    VX(D.AltCount == 3 && D.Skipped == 0 && D.Faults == 0);

    /* 14 (USB streaming in) -> 16 (feature) -> 4 (processing) -> 15 (out),
     * clock source 30; its bmControls 7 is the frequency readable and
     * writable and the validity readable. */
    VX(D.Entity[30] && D.Bytes[D.Entity[30] + 2] == 10);
    VX(D.Bytes[D.Entity[30] + 4] == 7 && D.Bytes[D.Entity[30] + 5] == 7);
    VX(D.Entity[14] && D.Bytes[D.Entity[14] + 2] == 2 && D.Bytes[D.Entity[14] + 7] == 30);
    VX(D.Entity[16] && D.Bytes[D.Entity[16] + 2] == 6);
    VX(D.Entity[4] && D.Bytes[D.Entity[4] + 2] == 9);
    VX(D.Entity[15] && D.Bytes[D.Entity[15] + 2] == 3 && D.Bytes[D.Entity[15] + 8] == 30);
    VX(RdcuUacClock(&D, 14, 0, &source) == UAC_OK && source == 30);

    for (i = 0; i < 3; i++) {
        a = &D.Alt[i];
        VX(a->Interface == 1 && a->Alternate == i + 1);
        VX(a->DataEndpoint == 0x07 && a->Terminal == 14);
        VX(a->Attributes == 0x09 && RdcuUacPlanSync(a) == 2);
        VX(a->Channels == 2 && a->ChannelConfig == 3);
        VX(a->Subslot == i + 2 && a->Bits == (i + 2) * 8 && a->MaxPacket == Max[i]);
        Common(a);
    }
    VX(RdcuUacPlanTerminals(&D, 0, 1, t, 4) == 1 && t[0] == 14);
    VX(RdcuUacPlanTerminals(&D, 1, 1, t, 4) == 0);
    VX(RdcuUacPlanFormats(&D, 0, 1, f, 4) == 3);
    VX(f[0].Channels == 2 && f[0].Subslot == 2 && f[0].Bits == 16 && f[0].Terminal == 14);
    VX(f[1].Subslot == 3 && f[1].Bits == 24 && f[2].Subslot == 4 && f[2].Bits == 32);
    VX(RdcuUacPlanPick(&D, 0, 14, 2, 2, 16, UAC_PLAN_ANY_CONFIG, 48000, 1, &k) == UAC_OK && k == 0);
    VX(RdcuUacPlanPick(&D, 0, 14, 2, 3, 24, UAC_PLAN_ANY_CONFIG, 96000, 1, &k) == UAC_OK && k == 1);
    VX(RdcuUacPlanPick(&D, 0, 14, 2, 4, 32, UAC_PLAN_ANY_CONFIG, 192000, 1, &k) == UAC_OK && k == 2);
    VX(RdcuUacPlanPick(&D, 0, 14, 2, 2, 16, UAC_PLAN_ANY_CONFIG, 44100, 1, &k) == UAC_OK);
}

/* -- the alternate and the rate request ------------------------------------- */

/* USB Audio 1.0 (ADC-1 5.2.3.2.3.1): SET_CUR (01h) of SAMPLING_FREQ_CONTROL
 * (01h) to the data endpoint, three bytes, then GET_CUR (81h), advisory. */
typedef struct EPDEV {
    unsigned int Sets, Gets, Entity, SetBytes, SetLen, SetRequest, SetSelector, SetInput;
    unsigned int GetEntity, GetRequest, GetSelector, GetLen;
    unsigned int Answer;
    int GetStall, GetSilent, SetRefuse, SetSilent;
} EPDEV;

static int EpRequest(void *context, UAC_BYTE entity, int input, UAC_BYTE request, UAC_BYTE selector,
                     unsigned char *bytes, unsigned int *length)
{
    EPDEV *e = (EPDEV *)context;
    if (input) {
        e->Gets++;
        e->GetEntity = entity;
        e->GetRequest = request;
        e->GetSelector = selector;
        e->GetLen = *length;
        if (e->GetSilent) return -1;
        if (e->GetStall) return 0;
        bytes[0] = (UAC_BYTE)e->Answer;
        bytes[1] = (UAC_BYTE)(e->Answer >> 8);
        bytes[2] = (UAC_BYTE)(e->Answer >> 16);
        *length = 3;
        return 1;
    }
    if (e->SetSilent) return -1;
    if (e->SetRefuse) return 0;
    e->Sets++;
    e->Entity = entity;
    e->SetInput = (unsigned int)input;
    e->SetRequest = request;
    e->SetSelector = selector;
    e->SetLen = *length;
    e->SetBytes = bytes[0] | ((unsigned int)bytes[1] << 8) | ((unsigned int)bytes[2] << 16);
    return 1;
}

static void EpRate(const char *set, unsigned int first, int high, int capture, unsigned int channels,
                   unsigned int subslot, unsigned int bits, unsigned int terminal, unsigned int rate,
                   unsigned int endpoint)
{
    EPDEV e;
    unsigned int index = 0, actual = 0;
    UAC_ALT a;

    Load(set);
    VX(RdcuUacOpen(Cap, CapLen, first, high, &O, &D) == UAC_OK);
    VX(D.Version == 1);
    VX(RdcuUacPlanPick(&D, capture, terminal, channels, subslot, bits, UAC_PLAN_ANY_CONFIG,
                       rate, high, &index) == UAC_OK);
    a = D.Alt[index];
    VX(a.DataEndpoint == endpoint && (a.EpControls & 1));
    VX(RdcuUacPlanHasRate(&a, rate));

    memset(&e, 0, sizeof(e));
    e.Answer = rate;
    VX(RdcuUacEndpointRate(EpRequest, &e, &a, rate, &actual) == UAC_OK);
    VX(actual == rate);
    VX(e.Sets == 1 && e.Gets == 1);
    VX(e.Entity == endpoint && e.SetInput == 0 && e.SetRequest == 0x01 && e.SetSelector == 1);
    VX(e.SetLen == 3 && e.SetBytes == rate);
    VX(e.GetEntity == endpoint && e.GetRequest == 0x81 && e.GetSelector == 1 && e.GetLen == 3);

    /* The device says another rate: the stream runs at the asked one. */
    e.GetStall = 0; e.Answer = 44100;
    VX(RdcuUacEndpointRate(EpRequest, &e, &a, rate, &actual) == UAC_OK && actual == 44100);
    /* It stalls the read: the asked rate stands. */
    e.GetStall = 1;
    VX(RdcuUacEndpointRate(EpRequest, &e, &a, rate, &actual) == UAC_OK && actual == rate);
    /* It stops answering, and it refuses the set. */
    e.GetStall = 0; e.GetSilent = 1;
    VX(RdcuUacEndpointRate(EpRequest, &e, &a, rate, &actual) == UAC_CLOCK_SILENT);
    e.GetSilent = 0; e.SetRefuse = 1; e.Sets = 0;
    VX(RdcuUacEndpointRate(EpRequest, &e, &a, rate, &actual) == UAC_CLOCK_IO && e.Sets == 0);
    e.SetRefuse = 0; e.SetSilent = 1;
    VX(RdcuUacEndpointRate(EpRequest, &e, &a, rate, &actual) == UAC_CLOCK_SILENT);

    /* An endpoint with no frequency control runs its one rate: no request. */
    a.EpControls = 0;
    memset(&e, 0, sizeof(e)); e.Answer = rate;
    VX(RdcuUacEndpointRate(EpRequest, &e, &a, rate, &actual) == UAC_OK);
    VX(actual == rate && e.Sets == 0 && e.Gets == 0);

    /* A rate past 16 bits (96 kHz, 017700h): its third byte is sent too. The
     * captured rates all fit 16 bits, so the alternate is the one above with
     * the rate given, the request not checking it against the list. */
    a.EpControls = 1;
    memset(&e, 0, sizeof(e)); e.Answer = 96000;
    VX(RdcuUacEndpointRate(EpRequest, &e, &a, 96000, &actual) == UAC_OK && actual == 96000);
    VX(e.Sets == 1 && e.SetLen == 3 && e.SetBytes == 96000);
}

typedef struct CLKDEV {
    unsigned int Source, Min, Max, Res, Ranges, Cur;
    unsigned int Sets, SetBytes, SetEntity, SetInput, SetRequest, SetSelector, SetLen;
    unsigned int Gets;
    int RefuseSet, IgnoreSet, Silent;
} CLKDEV;

static void Put32(unsigned char *p, unsigned int v)
{
    p[0] = (UAC_BYTE)v; p[1] = (UAC_BYTE)(v >> 8);
    p[2] = (UAC_BYTE)(v >> 16); p[3] = (UAC_BYTE)(v >> 24);
}

/* One class request to the AudioControl interface: one clock source, 40h's
 * layout: FREQ RANGE (request 2), CUR (1) and VALID (selector 2). */
static int ClockRequest(void *context, UAC_BYTE entity, int input, UAC_BYTE request, UAC_BYTE selector,
                        unsigned char *bytes, unsigned int *length)
{
    CLKDEV *c = (CLKDEV *)context;
    unsigned int n;
    if (c->Silent) return -1;
    if (entity != c->Source) return 0;
    if (input) {
        c->Gets++;
        if (selector == 2) {
            if (*length < 1) return 0;
            bytes[0] = 1;
            *length = 1;
            return 1;
        }
        if (request == 2) {
            unsigned char a[14];
            if (!c->Ranges || *length < 2) return 0;
            a[0] = 1; a[1] = 0;
            Put32(a + 2, c->Min); Put32(a + 6, c->Max); Put32(a + 10, c->Res);
            n = *length < 14 ? *length : 14;
            memcpy(bytes, a, n);
            *length = n;
            return 1;
        }
        if (request == 1 && selector == 1) {
            if (*length < 4) return 0;
            Put32(bytes, c->Cur);
            *length = 4;
            return 1;
        }
        return 0;
    }
    if (request == 1 && selector == 1) {
        if (*length < 4 || c->RefuseSet) return 0;
        c->Sets++;
        c->SetEntity = entity; c->SetInput = (unsigned int)input;
        c->SetRequest = request; c->SetSelector = selector; c->SetLen = *length;
        c->SetBytes = bytes[0] | ((unsigned int)bytes[1] << 8) |
                      ((unsigned int)bytes[2] << 16) | ((unsigned int)bytes[3] << 24);
        if (!c->IgnoreSet) c->Cur = c->SetBytes;
        return 1;
    }
    return 0;
}

static unsigned int ClaimsHeld(const UAC_CLOCKS *K)
{
    unsigned int i, n = 0;
    for (i = 0; i < UAC_CLOCK_CLAIMS; i++) n += K->Claim[i].Users;
    return n;
}

static unsigned int Claimed(const UAC_CLOCKS *K, unsigned int id, unsigned int value)
{
    unsigned int i;
    for (i = 0; i < UAC_CLOCK_CLAIMS; i++)
        if (K->Claim[i].Users && K->Claim[i].Id == id) return K->Claim[i].Value == value ? K->Claim[i].Users : 0;
    return 0;
}

static void Rate(void)
{
    CLKDEV c;
    UAC_CLOCKS K;
    UAC_CLOCK_WALK W;
    UAC_CLOCK_PATH p;
    unsigned int index = 0, i;

    memset(&p, 0, sizeof(p));
    /* 1.0: play2's playback and capture, brio100's capture. */
    EpRate("play2-config0", 0, 0, 0, 2, 2, 16, 2, 48000, 0x01);
    EpRate("play2-config0", 0, 0, 1, 2, 2, 16, 3, 44100, 0x81);
    EpRate("brio100-config0", 2, 1, 1, 1, 2, 16, 3, 48000, 0x86);

    /* 2.0: cx31993m's clock source 30 after the alternate for the format is
     * picked.  A source that already runs the rate is not set again. */
    Load("cx31993m-config0");
    VX(RdcuUacOpen(Cap, CapLen, 0, 1, &O, &D) == UAC_OK);
    VX(RdcuUacPlanPick(&D, 0, 14, 2, 2, 16, UAC_PLAN_ANY_CONFIG, 48000, 1, &index) == UAC_OK && index == 0);
    VX(D.Alt[index].MaxPacket >= RdcuUacPlanPacketBytes(48000, 1, 1, 4, 0));
    memset(&c, 0, sizeof(c));
    c.Source = 30; c.Min = 8000; c.Max = 96000; c.Res = 1; c.Ranges = 1; c.Cur = 44100;
    RdcuUacClockInit(&K, &D, ClockRequest, &c);
    VX(RdcuUacClockSet(&K, &W, 14, 48000, &p) == UAC_OK);
    VX(p.Source == 30 && p.Count == 0);
    VX(c.Sets == 1 && c.SetEntity == 30 && c.SetInput == 0);
    VX(c.SetRequest == 1 && c.SetSelector == 1 && c.SetLen == 4 && c.SetBytes == 48000);
    VX(c.Cur == 48000 && Claimed(&K, 30, 48000) == 1 && ClaimsHeld(&K) == 1);
    RdcuUacClockRelease(&K, &p, 48000);
    VX(ClaimsHeld(&K) == 0);

    c.Sets = 0; c.Cur = 48000;
    VX(RdcuUacClockSet(&K, &W, 14, 48000, &p) == UAC_OK && c.Sets == 0);
    RdcuUacClockRelease(&K, &p, 48000);

    c.Cur = 44100; c.Sets = 0;
    VX(RdcuUacPlanPick(&D, 0, 14, 2, 3, 24, UAC_PLAN_ANY_CONFIG, 96000, 1, &index) == UAC_OK && index == 1);
    VX(RdcuUacClockSet(&K, &W, 14, 96000, &p) == UAC_OK);
    VX(c.Sets == 1 && c.SetBytes == 96000 && p.Source == 30);
    RdcuUacClockRelease(&K, &p, 96000);

    /* A rate the source's ranges do not hold: nothing is set. */
    c.Sets = 0;
    VX(RdcuUacClockSet(&K, &W, 14, 192000, &p) == UAC_CLOCK_RATE && c.Sets == 0);
    /* A source that refuses RANGE is used at its current frequency alone. */
    c.Ranges = 0; c.Sets = 0; c.Cur = 48000;
    VX(RdcuUacClockSet(&K, &W, 14, 48000, &p) == UAC_OK && c.Sets == 0);
    RdcuUacClockRelease(&K, &p, 48000);
    c.Sets = 0;
    VX(RdcuUacClockSet(&K, &W, 14, 44100, &p) == UAC_CLOCK_RATE && c.Sets == 0);
    /* A SET answered and not moved, one refused and one that stops the
     * device: each refuses the stream and leaves nothing held. */
    c.Ranges = 1; c.Cur = 44100; c.Sets = 0; c.IgnoreSet = 1;
    VX(RdcuUacClockSet(&K, &W, 14, 48000, &p) == UAC_CLOCK_IO);
    VX(c.Sets == 1 && c.Cur == 44100 && ClaimsHeld(&K) == 0);
    c.IgnoreSet = 0; c.RefuseSet = 1; c.Sets = 0;
    VX(RdcuUacClockSet(&K, &W, 14, 48000, &p) == UAC_CLOCK_IO && c.Sets == 0);
    c.RefuseSet = 0; c.Silent = 1;
    VX(RdcuUacClockSet(&K, &W, 14, 48000, &p) == UAC_CLOCK_SILENT);
    c.Silent = 0; c.Source = 31; c.Sets = 0;
    VX(RdcuUacClockSet(&K, &W, 14, 48000, &p) == UAC_CLOCK_RATE && c.Sets == 0);
    for (i = 0; i < UAC_CLOCK_CLAIMS; i++) VX(K.Claim[i].Users == 0);
}

/* -- the feedback format, and the packets of one second ---------------------- */

/* The planner's bytes for one service interval, summed over one second: the
 * asynchronous endpoint carries one frame of margin in each packet, the
 * adaptive one none (rdcuaupl.h). */
static unsigned int Second(unsigned int rate, int high, unsigned int interval,
                           unsigned int frameBytes, int headroom, unsigned int capacity)
{
    unsigned int i, n, packets, sum = 0;
    packets = (high ? 8000U : 1000U) >> (interval - 1);
    for (i = 0; i < packets; i++) {
        n = RdcuUacPlanPacketBytes(rate, high, interval, frameBytes, headroom);
        VX(n != 0 && n % frameBytes == 0 && n <= capacity);
        sum += n;
    }
    return sum;
}

static void Packets(void)
{
    UAC_RATE r;
    UAC_ALT a;
    unsigned char b[16];
    unsigned int index = 0, i, sum = 0, frames = 0;

    memset(&r, 0, sizeof(r));
    /* play2, USB Audio 1.0 asynchronous at Full Speed: 49 frames a millisecond
     * for the 48 a device keeps, and a 3-byte 10.14 feedback value 48.5 a
     * frame (48.5 << 14) followed over the same second. */
    Load("play2-config0");
    VX(RdcuUacOpen(Cap, CapLen, 0, 0, &O, &D) == UAC_OK);
    VX(RdcuUacPlanPick(&D, 0, 2, 2, 2, 16, 3, 48000, 0, &index) == UAC_OK);
    a = D.Alt[index];
    VX(RdcuUacPlanSync(&a) == 1 && a.FeedbackEndpoint == 0x83 && a.FeedbackMaxPacket == 3);
    VX(RdcuUacRateFeedbackStride(0, RdcuUacPlanCapacity(a.FeedbackMaxPacket)) == 3);
    VX(RdcuUacRateFeedbackStride(1, RdcuUacPlanCapacity(a.FeedbackMaxPacket)) == 0);
    VX(RdcuUacPlanWhy(&a, 0) == 0 && RdcuUacPlanWhy(&a, 1) == UAC_WHY_FEEDBACK);
    frames = RdcuUacPlanCapacity(a.MaxPacket) / 4;
    VX(frames == 50);
    sum = Second(48000, 0, 1, 4, 1, RdcuUacPlanCapacity(a.MaxPacket));
    VX(sum == 49000 * 4);
    VX(RdcuUacRateInitialize(&r, 48000, 0, 1, 4, RdcuUacPlanCapacity(a.MaxPacket)));
    for (i = sum = 0; i < 1000; i++) sum += RdcuUacRateNextBytes(&r) / 4;
    VX(sum == 48000);
    b[0] = 0x00; b[1] = 0x20; b[2] = 0x0C;         /* 48.5 in 10.14 */
    VX(RdcuUacRateFeedback(&r, b, 3));
    for (i = sum = 0; i < 1000; i++) sum += RdcuUacRateNextBytes(&r) / 4;
    VX(sum >= 48499 && sum <= 48501);
    VX(sum < 49000);
    /* The endpoint's stride is three: four bytes are not a packet of it. */
    VX(RdcuUacRateFeedbackPacket(&r, b, 16, 0, 4, 3) == UAC_FEEDBACK_BAD);

    /* sbx4, USB Audio 2.0 asynchronous at High Speed: 7 frames a microframe
     * for 6, and a 4-byte 16.16 value 6.03125 a microframe followed over the
     * same second. */
    Load("sbx4-config0");
    VX(RdcuUacFirst(Cap, CapLen, &index) == UAC_OK && index == 3);
    VX(RdcuUacOpen(Cap, CapLen, 3, 1, &O, &D) == UAC_OK);
    VX(RdcuUacPlanPick(&D, 0, 3, 2, 2, 16, UAC_PLAN_ANY_CONFIG, 48000, 1, &index) == UAC_OK);
    a = D.Alt[index];
    VX(a.Interface == 4 && a.Alternate == 1 && a.DataEndpoint == 0x01);
    VX(RdcuUacPlanSync(&a) == 1 && a.FeedbackEndpoint == 0x83);
    VX(a.FeedbackMaxPacket == 4 && a.FeedbackInterval == 4);
    VX(RdcuUacRateFeedbackStride(1, RdcuUacPlanCapacity(a.FeedbackMaxPacket)) == 4);
    VX(RdcuUacPlanWhy(&a, 1) == 0);
    VX(RdcuUacPlanCapacity(a.MaxPacket) == 112);
    sum = Second(48000, 1, 1, 4, 1, 112);
    VX(sum == 56000 * 4);
    VX(RdcuUacRateInitialize(&r, 48000, 1, 1, 4, 112));
    for (i = sum = 0; i < 8000; i++) sum += RdcuUacRateNextBytes(&r) / 4;
    VX(sum == 48000);
    b[0] = 0x00; b[1] = 0x08; b[2] = 0x06; b[3] = 0x00;   /* 6.03125 in 16.16 */
    VX(RdcuUacRateFeedback(&r, b, 4));
    for (i = sum = 0; i < 8000; i++) sum += RdcuUacRateNextBytes(&r) / 4;
    VX(sum == 48250 && sum < 56000);
    VX(!RdcuUacRateFeedback(&r, b, 3));                     /* 10.14 is no High Speed value */

    /* cx31993m, USB Audio 2.0 adaptive: no margin, and no feedback endpoint:
     * one second is the nominal rate exactly, at 16 and at 24 bits. */
    Load("cx31993m-config0");
    VX(RdcuUacOpen(Cap, CapLen, 0, 1, &O, &D) == UAC_OK);
    VX(RdcuUacPlanPick(&D, 0, 14, 2, 2, 16, UAC_PLAN_ANY_CONFIG, 48000, 1, &index) == UAC_OK);
    a = D.Alt[index];
    VX(a.Interface == 1 && a.Alternate == 1 && RdcuUacPlanSync(&a) == 2 && !a.FeedbackEndpoint);
    VX(RdcuUacPlanWhy(&a, 1) == 0);
    sum = Second(48000, 1, 1, 4, 0, RdcuUacPlanCapacity(a.MaxPacket));
    VX(sum == 48000 * 4);
    VX(RdcuUacRateInitialize(&r, 48000, 1, 1, 4, RdcuUacPlanCapacity(a.MaxPacket)));
    for (i = sum = 0; i < 8000; i++) sum += RdcuUacRateNextBytes(&r) / 4;
    VX(sum == 48000);
    VX(RdcuUacPlanPick(&D, 0, 14, 2, 3, 24, UAC_PLAN_ANY_CONFIG, 96000, 1, &index) == UAC_OK);
    a = D.Alt[index];
    VX(a.Alternate == 2 && RdcuUacPlanSync(&a) == 2);
    sum = Second(96000, 1, 1, 6, 0, RdcuUacPlanCapacity(a.MaxPacket));
    VX(sum == 96000 * 6);
    /* The same 2ch/16 layout as an asynchronous endpoint would carry 7
     * frames a microframe, not 6: the margin is the sync type's. */
    VX(RdcuUacPlanPacketBytes(48000, 1, 1, 4, 0) == 24);
    VX(RdcuUacPlanPacketBytes(48000, 1, 1, 4, 1) == 28);
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_ARGS(rdcuautqBody)
{
    if (argc != 2) { printf("usage: rdcuautq <tests/host/captured>\n"); return 2; }
    VxDir = argv[1];
    Alc4080();
    Cx31993m();
    Rate();
    Packets();
    if (VxFailed) { printf("FAIL rdcuautq: %u of %u checks\n", VxFailed, VxChecks); return 1; }
    printf("PASS rdcuautq: %u checks\n", VxChecks);
    return 0;
}
