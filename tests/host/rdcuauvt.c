/* rdcuauvt.c - the audio vectors on the merged audio core (design record
 * 0017, sections 4 and 5; roadmap tasks 7.6 and 7.8): regression cases for defects
 * recorded in WINUSB 1.4-pre's usbaudio.c.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include "rdcuaudd.h"
#include "rdcuaupl.h"
#include "rdcuauck.h"
#include "rdcuaudv.h"
#include "rdcuauli.h"
#include "rdcuaucv.h"
#include "rdcuaura.h"
#include "rdcuauvo.h"
#include "rdcuauct.h"
#include "rdcuaucp.h"
#include "rdcuauvx.h"

static UAC_DESC D, E;
static UAC1_DESC O;
static UAC_CAP_GRAPH G;
static unsigned char Cap[4096];
static UAC_CLOCKS K;
static UAC_CLOCK_WALK W;
static unsigned int Silence;        /* the device stops answering at this request; 0 never */
static unsigned int Short;          /* every GET is answered a byte short */

static int Parse2(const unsigned char *b, unsigned int n, unsigned int first)
{
    unsigned int control, count;
    int rc = RdcuUacFunction(b, n, first, &control, &count);
    return rc != UAC_OK ? rc : RdcuUacParse(b, n, control, first, count, &D);
}

static int Hook(void *context, UAC_BYTE entity, int input, UAC_BYTE request, UAC_BYTE selector,
                unsigned char *bytes, unsigned int *length)
{
    int r;
    (void)context;
    if (Silence && Fd.Requests + 1 >= Silence) { Fd.Requests++; return -1; }
    r = VxRequest(entity, input, request, selector, 0, bytes, *length);
    if (r < 0) return 0;
    *length = input && Short && r ? (unsigned int)r - 1 : (unsigned int)r;
    return 1;
}

static void Clocked(const VXL *l)
{
    VxMultiplier = l->Clock == 2;
    Vx2(l);
    VX(Parse2(VxB, VxN, 0) == UAC_OK);
    RdcuUacClockInit(&K, &D, Hook, 0);
}

static void Clocks(void)
{
    static const unsigned int hostile[6] = { 1, 2, 0x7fffffffU, 0x80000000U, 0xfffffffeU, 0xffffffffU };
    VXL l = VxPlain();
    UAC_CLOCK_PATH p, q;
    unsigned int rates[32], n, i, j, k, before, seen;
    int rc;

    VxDevice(); Clocked(&l);
    VX(RdcuUacClockRates(&K, &W, 1, rates, 32, &n) == UAC_OK && n == 2 && rates[0] == 44100 && rates[1] == 48000);
    VX(RdcuUacClockSet(&K, &W, 1, 44100, &p) == UAC_OK && Fd.Cur[40] == 44100 && p.Source == 40 && p.Count == 0);
    RdcuUacClockRelease(&K, &p, 44100);
    for (i = 0; i < UAC_CLOCK_CLAIMS; i++) VX(K.Claim[i].Users == 0);
    VX(RdcuUacClockSet(&K, &W, 1, 96000, &p) == UAC_CLOCK_RATE);
    VX(RdcuUacClockSet(&K, &W, 9, 48000, &p) == UAC_CLOCK_INVALID);

    /* Defect 1: the endless range, and every triple of extreme values: each
     * ends, within the walk's requests, with no rate outside 8 to 384 kHz. */
    for (i = 0; i < 6; i++) for (j = 0; j < 6; j++) for (k = 0; k < 6; k++) {
        VxDevice(); Clocked(&l);
        Fd.Ranges[40] = 1; Fd.R[0][0][0] = hostile[i]; Fd.R[0][0][1] = hostile[j]; Fd.R[0][0][2] = hostile[k];
        (void)RdcuUacClockRates(&K, &W, 1, rates, 32, &n);
        VX(Fd.Requests <= 4 && n <= 32);
        for (seen = 0; seen < n; seen++) VX(rates[seen] >= 8000 && rates[seen] <= 384000);
        if (hostile[j] < hostile[i] || (i == j ? hostile[k] != 0 : 0)) VX(n == 0);
    }
    /* A step wider than the span, from below 8 kHz: no rate is invented. */
    VxDevice(); Clocked(&l);
    Fd.Ranges[40] = 1; Fd.R[0][0][0] = 1; Fd.R[0][0][1] = 0xffffffffU; Fd.R[0][0][2] = 0xffffffffU;
    VX(RdcuUacClockRates(&K, &W, 1, rates, 32, &n) == UAC_CLOCK_RATE && n == 0);
    Fd.R[0][0][0] = 7000; Fd.R[0][0][1] = 100000; Fd.R[0][0][2] = 41000;
    VX(RdcuUacClockRates(&K, &W, 1, rates, 32, &n) == UAC_OK && n == 2 && rates[0] == 48000 && rates[1] == 89000);

    /* Defect 3: a multiplier is read and only 1/1 is used; a source that
     * cannot be set is used at its own rate alone. */
    l = VxPlain(); l.Clock = 2; VxDevice(); Clocked(&l);
    VX(RdcuUacClockSet(&K, &W, 1, 48000, &p) == UAC_OK && Fd.MulRequests == 2 && p.Count == 1 && p.Kind[0] == 12);
    RdcuUacClockRelease(&K, &p, 48000);
    Fd.Num[42] = 2;
    VX(RdcuUacClockRates(&K, &W, 1, rates, 32, &n) == UAC_CLOCK_RATE);
    VX(RdcuUacClockSet(&K, &W, 1, 48000, &p) == UAC_CLOCK_RATE);
    Fd.Num[42] = Fd.Den[42] = 0;
    VX(RdcuUacClockSet(&K, &W, 1, 48000, &p) == UAC_CLOCK_RATE);
    l = VxPlain(); l.ReadOnly = 1; VxDevice(); Clocked(&l);
    Fd.Cur[40] = 44100;
    VX(RdcuUacClockSet(&K, &W, 1, 48000, &p) == UAC_CLOCK_RATE && Fd.Sets == 0);
    VX(RdcuUacClockSet(&K, &W, 1, 44100, &p) == UAC_OK && Fd.Sets == 0);

    /* Defect 4: two streams, one clock. */
    l = VxPlain(); l.Capture = 1; VxDevice(); Clocked(&l);
    VX(RdcuUacClockSet(&K, &W, 1, 48000, &p) == UAC_OK);
    VX(RdcuUacClockSet(&K, &W, 22, 44100, &q) == UAC_CLOCK_BUSY && Fd.Cur[40] == 48000);
    VX(RdcuUacClockSet(&K, &W, 22, 48000, &q) == UAC_OK);
    RdcuUacClockRelease(&K, &p, 48000);
    VX(RdcuUacClockSet(&K, &W, 1, 44100, &p) == UAC_CLOCK_BUSY && Fd.Cur[40] == 48000);
    RdcuUacClockRelease(&K, &q, 48000);
    VX(RdcuUacClockSet(&K, &W, 1, 44100, &p) == UAC_OK && Fd.Cur[40] == 44100);
    /* A selector with a source each: the second stream at another rate would
     * move the selector, so it is refused too; alone it takes the other. */
    l = VxPlain(); l.Capture = 1; l.Clock = 3; VxDevice(); Clocked(&l);
    Fd.Ranges[40] = 1; Fd.R[0][0][0] = Fd.R[0][0][1] = 44100;
    Fd.Ranges[41] = 1; Fd.R[1][0][0] = Fd.R[1][0][1] = 48000;
    VX(RdcuUacClockSet(&K, &W, 1, 48000, &p) == UAC_OK && p.Source == 41 && Fd.Cur[42] == 2);
    VX(RdcuUacClockSet(&K, &W, 22, 44100, &q) == UAC_CLOCK_BUSY && Fd.Cur[42] == 2);
    RdcuUacClockRelease(&K, &p, 48000);
    VX(RdcuUacClockSet(&K, &W, 22, 44100, &q) == UAC_OK && q.Source == 40 && Fd.Cur[42] == 1);
    RdcuUacClockRelease(&K, &q, 44100);
    /* The current input first. */
    Fd.Ranges[40] = 1; Fd.R[0][0][0] = Fd.R[0][0][1] = 48000; Fd.Cur[42] = 2;
    VX(RdcuUacClockSet(&K, &W, 1, 48000, &p) == UAC_OK && p.Source == 41 && Fd.SetCur[42] == 2);

    /* Defect 8: nine subranges, then forty, of which 32 are used. */
    l = VxPlain(); VxDevice(); Clocked(&l);
    Fd.Ranges[40] = 9;
    for (i = 0; i < 9; i++) Fd.R[0][i][0] = Fd.R[0][i][1] = 8000 * (i + 1);
    VX(RdcuUacClockSet(&K, &W, 1, 72000, &p) == UAC_OK && Fd.Cur[40] == 72000);
    RdcuUacClockRelease(&K, &p, 72000);
    Fd.Ranges[40] = 40;
    for (i = 0; i < 40; i++) Fd.R[0][i][0] = Fd.R[0][i][1] = 8000 + 1000 * i;
    VX(RdcuUacClockRates(&K, &W, 1, rates, 32, &n) == UAC_OK && n == 32 && rates[31] == 39000);

    /* A source that answers CUR only; one that answers neither; one whose
     * RANGE is not valid is not used, whatever its CUR. */
    VxDevice(); Clocked(&l);
    Fd.Ranges[40] = 0; Fd.Cur[40] = 96000;
    VX(RdcuUacClockRates(&K, &W, 1, rates, 32, &n) == UAC_OK && n == 1 && rates[0] == 96000);
    VX(RdcuUacClockSet(&K, &W, 1, 96000, &p) == UAC_OK && Fd.Sets == 0);
    RdcuUacClockRelease(&K, &p, 96000);
    VX(RdcuUacClockSet(&K, &W, 1, 48000, &p) == UAC_CLOCK_RATE);
    Fd.CurStalls[40] = 1;
    VX(RdcuUacClockRates(&K, &W, 1, rates, 32, &n) == UAC_CLOCK_RATE && n == 0);
    VxDevice(); Clocked(&l);
    Fd.R[0][1][0] = Fd.R[0][1][1] = 44100;      /* not ascending */
    VX(RdcuUacClockRates(&K, &W, 1, rates, 32, &n) == UAC_CLOCK_RATE);

    /* The count answered and the whole of it refused: CUR as well. Answered
     * and malformed: not used. Silent there: nothing more is asked. */
    VxDevice(); Clocked(&l);
    Fd.RangeStalls = 1; Fd.Cur[40] = 96000;
    VX(RdcuUacClockRates(&K, &W, 1, rates, 32, &n) == UAC_OK && n == 1 && rates[0] == 96000 && Fd.Requests == 3);
    VX(RdcuUacClockSet(&K, &W, 1, 96000, &p) == UAC_OK && Fd.Sets == 0);
    RdcuUacClockRelease(&K, &p, 96000);
    VxDevice(); Clocked(&l);
    Fd.RangeCut = 1; Fd.Cur[40] = 96000;
    VX(RdcuUacClockRates(&K, &W, 1, rates, 32, &n) == UAC_CLOCK_RATE && n == 0 && Fd.Requests == 2);
    VxDevice(); Clocked(&l);
    Silence = 2;
    VX(RdcuUacClockRates(&K, &W, 1, rates, 32, &n) == UAC_CLOCK_SILENT && n == 0 && Fd.Requests == 2);
    VxDevice(); Clocked(&l);
    Fd.RangeStalls = 1; Silence = 3;
    VX(RdcuUacClockRates(&K, &W, 1, rates, 32, &n) == UAC_CLOCK_SILENT && n == 0 && Fd.Requests == 3);
    Silence = 0;

    /* A selector, and a source, that answer a SET and do not move: refused,
     * nothing held. */
    l = VxPlain(); l.Clock = 3; VxDevice(); Clocked(&l);
    Fd.Ranges[40] = 1; Fd.R[0][0][0] = Fd.R[0][0][1] = 44100;
    Fd.Ranges[41] = 1; Fd.R[1][0][0] = Fd.R[1][0][1] = 48000;
    Fd.IgnoreSet[42] = 1;
    VX(RdcuUacClockSet(&K, &W, 1, 48000, &p) == UAC_CLOCK_IO && Fd.Cur[42] == 1 && Fd.SetCur[42] == 1 && !Fd.SetCur[41]);
    for (i = 0; i < UAC_CLOCK_CLAIMS; i++) VX(K.Claim[i].Users == 0);
    l = VxPlain(); VxDevice(); Clocked(&l);
    Fd.IgnoreSet[40] = 1;
    VX(RdcuUacClockSet(&K, &W, 1, 44100, &p) == UAC_CLOCK_IO && Fd.Cur[40] == 48000);
    for (i = 0; i < UAC_CLOCK_CLAIMS; i++) VX(K.Claim[i].Users == 0);

    /* A loop through a selector ends, with no more than the walk's requests. */
    l = VxPlain(); l.Clock = 4; VxDevice(); Clocked(&l);
    VX(RdcuUacClockRates(&K, &W, 1, rates, 32, &n) == UAC_CLOCK_RATE && Fd.Requests <= 2);

    /* An invalid source: set, then found not valid: nothing held. */
    l = VxPlain(); VxDevice(); Clocked(&l);
    Fd.Invalid[40] = 1;
    VX(RdcuUacClockSet(&K, &W, 1, 44100, &p) == UAC_CLOCK_IO);
    for (i = 0; i < UAC_CLOCK_CLAIMS; i++) VX(K.Claim[i].Users == 0);

    /* A device that stops answering at any request: that request is the last
     * the call makes, and nothing is held. And short answers. */
    l = VxPlain(); l.Clock = 3; VxDevice(); Clocked(&l);
    VX(RdcuUacClockSet(&K, &W, 1, 44100, &p) == UAC_OK);
    RdcuUacClockRelease(&K, &p, 44100);
    before = Fd.Requests;
    for (i = 1; i <= before; i++) {
        VxDevice(); Clocked(&l);
        Silence = i;
        VX(RdcuUacClockSet(&K, &W, 1, 44100, &p) == UAC_CLOCK_SILENT && Fd.Requests == i);
        for (j = 0; j < UAC_CLOCK_CLAIMS; j++) VX(K.Claim[j].Users == 0);
        VxDevice(); Clocked(&l);
        n = 99;
        rc = RdcuUacClockRates(&K, &W, 1, rates, 32, &n);
        if (Fd.Requests >= i) VX(rc == UAC_CLOCK_SILENT && n == 0 && Fd.Requests == i);
        else VX(rc == UAC_OK);
        Silence = 0;
    }
    VxDevice(); Clocked(&l);
    Short = 1;
    VX(RdcuUacClockSet(&K, &W, 1, 44100, &p) == UAC_CLOCK_RATE && Fd.Sets == 0);
    Short = 0;
    VxMultiplier = 0;
}

/* Question 355: a fault of one alternate leaves that alternate out, and what
 * still refuses the function. */
static unsigned int At(unsigned int iface, unsigned int alt, unsigned int type, unsigned int sub)
{
    unsigned int off, in = 0;
    for (off = 9; off < VxN; off += VxB[off]) {
        if (VxB[off + 1] == 4) in = VxB[off + 2] == iface && VxB[off + 3] == alt;
        if (in && VxB[off + 1] == type && (type != 0x24 || VxB[off + 2] == sub)) return off;
    }
    return 0;
}

static void Tolerance(void)
{
    VXL l = VxPlain();
    unsigned int i, off, n, t[8];
    int rc;
    static const int deltas[5] = { -60, -1, 1, 5, 60000 };
    for (i = 0; i < 5; i++) {
        l.TotalDelta = deltas[i]; Vx2(&l);
        VX(Parse2(VxB, VxN, 0) == UAC_OK && D.AltCount == 1 && D.Faults == UAC_FAULT_TOTAL);
    }
    l = VxPlain(); l.BadAlt = 1; Vx2(&l);
    VX(Parse2(VxB, VxN, 0) == UAC_OK && D.AltCount == 1 && D.Skipped == 1 && D.Faults == UAC_FAULT_ALT);
    /* Two alternates; each fault of the first leaves the second. */
    l = VxPlain(); l.Packet2 = 200;
    Vx2(&l);
    VX(Parse2(VxB, VxN, 0) == UAC_OK && D.AltCount == 2 && D.Faults == 0);
    for (i = 0; i < 6; i++) {
        Vx2(&l);
        switch (i) {
        case 0: VxB[At(1, 1, 0x24, 1) + 2] = 2; break;          /* a second format descriptor */
        case 1: VxB[At(1, 1, 0x24, 2) + 2] = 1; break;          /* a second, short general one */
        case 2: VxB[At(1, 1, 4, 0) + 7] = 0; break;             /* another protocol */
        case 3: VxB[At(1, 2, 4, 0) + 3] = 1; break;             /* two of one number */
        case 4: VxB[At(1, 1, 5, 0) + 1] = 0x25; break;          /* no data endpoint */
        case 5: off = At(1, 1, 4, 0); VxB[off + 5] = 0xff; break;   /* a vendor alternate */
        }
        rc = Parse2(VxB, VxN, 0);
        VX(rc == UAC_OK && D.AltCount == 1);
        VX(i == 4 || D.Faults != 0);
    }
    /* Still refused: an entity that cannot be read, two of one id, a second
     * header, a header of another release, framing. */
    for (i = 0; i < 5; i++) {
        Vx2(&l);
        off = At(0, 0, 0x24, 2);
        switch (i) {
        case 0: off = At(0, 0, 0x24, 10); VxB[off + 3] = 0; break;
        case 1: VxB[off + 3] = 2; break;
        case 2: VxB[off + 2] = 1; break;
        case 3: VxB[At(0, 0, 0x24, 1) + 4] = 1; break;
        case 4: VxB[off] = 1; break;
        }
        VX(Parse2(VxB, VxN, 0) == UAC_BAD_DESCRIPTOR);
    }
    /* Every one-byte change of the layout: parsed or refused, within its
     * bounds (a sanitizer build reads further). */
    for (off = 0; off < VxN; off++) {
        Vx2(&l);
        n = VxN;
        for (i = 0; i < 4; i++) {
            static const unsigned char x[4] = { 0xff, 0x01, 0x80, 0x10 };
            unsigned char was = VxB[off], *copy = (unsigned char *)malloc(n);
            VxB[off] ^= x[i];
            memcpy(copy, VxB, n);
            rc = Parse2(copy, n, 0);
            if (rc == UAC_OK) {
                VX(D.AltCount <= UAC_MAX_ALTS && RdcuUacPlanTerminals(&D, 0, 1, t, 8) <= 8);
                RdcuUacClockInit(&K, &D, Hook, 0);
                VxDevice();
                (void)RdcuUacClockRates(&K, &W, D.Alt[0].Terminal, t, 8, &n);
                VX(Fd.Requests <= 4 * UAC_CLOCK_VISITS * 2);
                n = VxN;
            }
            free(copy);
            VxB[off] = was;
        }
    }
}

/* Every byte of one alternate changed, through RdcuUacOpen: whatever the
 * change but to the framing (a length) or to which interface and alternate
 * it is, the function opens with the other alternate in it. */
static void OneAlternate(unsigned int version, unsigned int iface, unsigned int high)
{
    static const unsigned char x[5] = { 0xff, 0x01, 0x80, 0x10, 0x24 };
    unsigned int off, in = 0, i, k, kept;
    unsigned char was, *copy;
    VX(RdcuUacOpen(VxB, VxN, 0, high, &O, &D) == UAC_OK && D.Version == version && D.AltCount == 2);
    for (off = 9; off < VxN; off += VxB[off]) {
        if (VxB[off + 1] == 4) in = VxB[off + 2] == iface && VxB[off + 3] == 1;
        if (!in) continue;
        for (i = 1; i < VxB[off]; i++) {
            if (VxB[off + 1] == 4 && i == 1) continue;      /* the interface no longer one: what follows is another's */
            for (k = 0; k < 5; k++) {
                was = VxB[off + i];
                VxB[off + i] ^= x[k];
                /* A descriptor turned into an interface or an IAD shorter than
                 * its form, or into a second AudioControl one, is framing. */
                if (i == 1 && (VxB[off + 1] == 4 || VxB[off + 1] == 11)) { VxB[off + i] = was; continue; }
                copy = (unsigned char *)malloc(VxN);
                memcpy(copy, VxB, VxN);
                VX(RdcuUacOpen(copy, VxN, 0, high, &O, &D) == UAC_OK);
                for (kept = 0; kept < D.AltCount && D.Alt[kept].Alternate != 2; kept++) ;
                VX(kept < D.AltCount);
                free(copy);
                VxB[off + i] = was;
            }
        }
        if (VxB[off + 1] == 4) continue;
        /* And each of its descriptors made a framed two-byte one, the rest of
         * it another of a type nothing reads. */
        {
            unsigned char save[2];
            save[0] = VxB[off]; save[1] = VxB[off + 1];
            if (save[0] < 4) continue;
            copy = (unsigned char *)malloc(VxN);
            memcpy(copy, VxB, VxN);
            copy[off] = 2;
            copy[off + 2] = (unsigned char)(save[0] - 2); copy[off + 3] = 0x7f;
            VX(RdcuUacOpen(copy, VxN, 0, high, &O, &D) == UAC_OK);
            for (kept = 0; kept < D.AltCount && D.Alt[kept].Alternate != 2; kept++) ;
            VX(kept < D.AltCount && (D.AltCount == 1 || save[1] == 0x25));
            free(copy);
        }
    }
}

static void EndToEnd(void)
{
    VXL l = VxPlain();
    unsigned int off, i, n;
    l.Packet2 = 200; Vx2(&l);
    OneAlternate(2, 1, 1);
    Vx1(0x0d, 0, 0);
    VxIface(1, 2, 1, 2, 0);
    VxD("07 24 01 01 01 01 00");
    VxD("0e 24 02 01 02 02 10 02 44 ac 00 80 bb 00");
    VxD("09 05 01 0d c8 00 01 00 00");
    VxD("07 25 01 01 00 00 00");
    VxEnd();
    OneAlternate(1, 1, 0);

    /* A wrong streaming interface in an IAD: the healthy one stands, whichever
     * of the two is wrong and however. */
    l = VxPlain(); l.Outs = 2;
    for (n = 1; n <= 2; n++) for (i = 0; i < 4; i++) {
        Vx2(&l);
        for (off = 9; off < VxN; off += VxB[off]) {
            if (VxB[off + 1] != 4 || VxB[off + 2] != n) continue;
            switch (i) {
            case 0: VxB[off + 7] = 0; break;            /* another protocol, every alternate */
            case 1: VxB[off + 5] = 0xff; break;         /* another class */
            case 2: VxB[off + 6] = 3; break;            /* MIDI streaming */
            case 3: VxB[off + 2] = 9; break;            /* not there at all */
            }
        }
        VX(RdcuUacOpen(VxB, VxN, 0, 1, &O, &D) == UAC_OK && D.AltCount == 1 && D.Alt[0].Interface == 3 - n);
        VX(D.Count == 3 && (i >= 2 || (D.Faults & UAC_FAULT_INTERFACE)));
    }
    /* With no IAD the function is the run of interfaces: it ends at the wrong
     * one, and what is before it stands. */
    Vx2(&l);
    memmove(VxB + 9, VxB + 17, VxN - 17); VxN -= 8; VxEnd();
    VX(RdcuUacOpen(VxB, VxN, 0, 1, &O, &D) == UAC_OK && D.AltCount == 2 && D.Count == 3);
    for (off = 9; off < VxN; off += VxB[off]) if (VxB[off + 1] == 4 && VxB[off + 2] == 2) VxB[off + 5] = 0xff;
    VX(RdcuUacOpen(VxB, VxN, 0, 1, &O, &D) == UAC_OK && D.AltCount == 1 && D.Count == 2);
    /* 1.0: an endpoint under its form, in the control interface too. */
    Vx1(0x0d, 0, 0);
    for (off = 9; VxB[off + 1] != 4 || VxB[off + 2] != 1; off += VxB[off]) ;
    memmove(VxB + off + 4, VxB + off, VxN - off); VxN += 4;
    VxB[off] = 4; VxB[off + 1] = 5; VxB[off + 2] = 0x83; VxB[off + 3] = 3;
    VxEnd();
    VX(RdcuUacOpen(VxB, VxN, 0, 0, &O, &D) == UAC_OK && D.AltCount == 1 && O.Interrupt == 0);
}

/* One build, both versions: the version is the function's. */
static void Versions(void)
{
    VXL l = VxPlain();
    UAC_VOL_MAP m;
    UAC_FORMAT f[8];
    unsigned int n, i, first, index, t[8], rates[8];
    n = VxHex("sbx4-config0", Cap, sizeof(Cap));
    VX(RdcuUacFirst(Cap, n, &first) == UAC_OK && first == 3 && RdcuUacVersion(Cap, n, 3) == 2);
    VX(RdcuUacOpen(Cap, n, first, 1, &O, &D) == UAC_OK && D.Version == 2 && D.AltCount == 10 && D.Faults == 0);
    VX(RdcuUacPlanTerminals(&D, 0, 1, t, 8) == 2 && t[0] == 3 && t[1] == 17);
    VX(RdcuUacVolFind(&D, 3, 2, &m) && m.VolumeUnit == 1);
    VX(RdcuUacVersion(Cap, n, 0) == 0 && RdcuUacOpen(Cap, n, 0, 1, &O, &E) == UAC_NO_AUDIO);
    n = VxHex("sbx4-xpconf", Cap, sizeof(Cap));
    VX(RdcuUacOpen(Cap, n, 3, 1, &O, &D) == UAC_OK && D.AltCount == 10);
    n = VxHex("alc4080-config0", Cap, sizeof(Cap));
    VX(RdcuUacFirst(Cap, n, &first) == UAC_OK && RdcuUacOpen(Cap, n, first, 1, &O, &D) == UAC_OK);
    VX(D.AltCount == 67 && D.Skipped == 1 && D.Faults == 0);
    n = VxHex("umtab-config0", Cap, sizeof(Cap));
    VX(RdcuUacFirst(Cap, n, &first) == UAC_OK && first == 0 && RdcuUacOpen(Cap, n, 0, 0, &O, &D) == UAC_NO_AUDIO);

    /* The sixth set: adaptive, no feedback, 16, 24 and 32 bit, volume on each
     * channel and no mute, an extension unit on the path. */
    n = VxHex("cx31993m-config0", Cap, sizeof(Cap));
    VX(n == 285 && RdcuUacFirst(Cap, n, &first) == UAC_OK && first == 0);
    VX(RdcuUacOpen(Cap, n, 0, 1, &O, &D) == UAC_OK && D.AltCount == 3 && D.Skipped == 0 && D.Faults == 0);
    for (i = 0; i < 3; i++)
        VX(D.Alt[i].Bits == 16 + 8 * i && RdcuUacPlanSync(&D.Alt[i]) == 2 && !D.Alt[i].FeedbackEndpoint &&
           RdcuUacPlanWhy(&D.Alt[i], 1) == 0);
    VX(RdcuUacVolFind(&D, 14, 2, &m) && m.VolumeUnit == 16 && m.VolumeMode == UAC_VOL_CHANNEL &&
       m.VolumeChannels == 2 && m.MuteMode == UAC_VOL_NONE && m.Output == 15);
    VX(RdcuUacPlanPick(&D, 0, 14, 2, 4, 32, UAC_PLAN_ANY_CONFIG, 384000, 1, &index) == UAC_NO_AUDIO ||
       D.Alt[index].Alternate == 3);
    n = VxHex("play2-config0", Cap, sizeof(Cap));
    VX(RdcuUacFirst(Cap, n, &first) == UAC_OK && RdcuUacOpen(Cap, n, first, 0, &O, &D) == UAC_OK);
    VX(D.Version == 1 && D.Speed == 1 && D.AltCount == 2);
    VX(RdcuUacPlanFormats(&D, 0, 0, f, 8) == 1 && f[0].FormatTag == 1 && f[0].Bits == 16);
    VX(RdcuUacPlanPick(&D, 0, 0, 2, 2, 16, UAC_PLAN_ANY_CONFIG, 48000, 0, &index) == UAC_OK);
    VX(RdcuUacPlanPick(&D, 0, 0, 2, 2, 16, UAC_PLAN_ANY_CONFIG, 96000, 0, &index) == UAC_NO_AUDIO);
    VX(RdcuUacListRates(&D, D.Alt[0].Terminal, rates, 8, &n) == UAC_OK && n == 2);
    for (i = 0; i < D.AltCount; i++)
        if (D.Alt[i].DataEndpoint & 0x80) VX(RdcuUacCapBuild(&D, D.Alt[i].Terminal, &G) == 1);
        else VX(RdcuUacVolFind(&D, D.Alt[i].Terminal, 2, &m) && m.VolumeUnit && m.Output);
    n = VxHex("brio100-config0", Cap, sizeof(Cap));
    VX(RdcuUacFirst(Cap, n, &first) == UAC_OK && first == 2);
    VX(RdcuUacOpen(Cap, n, 2, 1, &O, &D) == UAC_OK && D.Version == 1 && D.AltCount == 3 && D.Speed == 2);

    /* A 1.0 and a 2.0 function open at once, each by its own layouts: a
     * feature unit's controls are two bits each in one and one in the other. */
    Vx1(0x0d, 0, 0);
    memcpy(Cap, VxB, VxN); n = VxN;
    VX(RdcuUacOpen(Cap, n, 0, 0, &O, &E) == UAC_OK && E.Version == 1);
    Vx2(&l);
    VX(RdcuUacOpen(VxB, VxN, 0, 1, &O, &D) == UAC_OK && D.Version == 2);
    VX(RdcuUacVolFind(&E, 1, 2, &m) && m.MuteUnit == 2 && m.MuteMode == UAC_VOL_MASTER && m.VolumeMode == UAC_VOL_CHANNEL);
    VX(RdcuUacVolFind(&D, 1, 2, &m) && m.MuteUnit == 2 && m.VolumeMode == UAC_VOL_MASTER && m.VolumeExtra == 3);
    VX(RdcuUacVolJack(&E, 0, 1) == 0x0301 && RdcuUacVolJack(&D, 0, 1) == 0x0301);
    /* A 3.0 function is known for one and not parsed here. */
    VxB[9 + 8 + 7] = 0x30;
    VX(RdcuUacVersion(VxB, VxN, 0) == 3 && RdcuUacOpen(VxB, VxN, 0, 1, &O, &D) == UAC_NO_AUDIO);
    for (i = 0; i < VxN; i++) VX(RdcuUacOpen(VxB, i, 0, 1, &O, &D) == UAC_BAD_DESCRIPTOR);
}

/* A capture alternate that names several formats: its encoding is not known
 * until the device says, and it is in no list and no pick till then. */
static void Encodings(void)
{
    static const struct { unsigned int Formats, Subslot, Bits, Answer, Length, Tag; } v[16] = {
        { 3, 1, 8, 2, 4, UAC_TAG_PCM8 }, { 3, 1, 8, 1, 4, UAC_TAG_PCM }, { 6, 4, 32, 4, 4, UAC_TAG_FLOAT },
        { 0x1f, 1, 8, 8, 4, UAC_TAG_ALAW }, { 0x1f, 1, 8, 16, 4, UAC_TAG_MULAW },
        { 0x80000001U, 2, 16, 1, 4, UAC_TAG_PCM },
        { 6, 4, 32, 2, 4, 0 },              /* PCM8, which this layout cannot be */
        { 3, 1, 8, 0, 4, 0 }, { 3, 1, 8, 3, 4, 0 },     /* none, two */
        { 3, 1, 8, 8, 4, 0 },               /* one it does not name */
        { 0x80000001U, 2, 16, 0x80000000U, 4, 0 },      /* raw data */
        { 0x21, 2, 16, 0x20, 4, 0 },        /* a reserved bit it does name */
        { 3, 1, 8, 1, 0, 0 }, { 3, 1, 8, 1, 2, 0 }, { 3, 1, 8, 1, 3, 0 }, { 3, 1, 8, 1, 5, 0 } /* refused, short, long */
    };
    VXL l;
    UAC_FORMAT f[8];
    UAC_ALT *a;
    UAC_CTL_TARGET t;
    unsigned char b[8];
    unsigned int i, k, index, before;
    for (i = 0; i < 16; i++) {
        l = VxPlain(); l.Capture = 1; l.Packet = 400;
        l.Subslot = v[i].Subslot; l.Bits = v[i].Bits; l.CapFormats = v[i].Formats;
        if (l.Subslot == 4) l.Formats = 4;
        Vx2(&l);
        VX(RdcuUacOpen(VxB, VxN, 0, 1, &O, &D) == UAC_OK && D.AltCount == 2);
        for (k = 0; k < 2 && !(D.Alt[k].DataEndpoint & 0x80); k++) ;
        if (k == 2) { VX(0); continue; }
        a = &D.Alt[k];
        VX(a->Formats == v[i].Formats && a->FormatTag == UAC_TAG_NONE);
        VX(RdcuUacPlanWhy(a, 1) == UAC_WHY_ENCODING && RdcuUacPlanFormats(&D, 1, 1, f, 8) == 0);
        for (before = 0; before <= 5; before++)
            VX(RdcuUacPlanPick(&D, 1, 22, 2, v[i].Subslot, UAC_PLAN_BITS(before, v[i].Bits), UAC_PLAN_ANY_CONFIG,
                               48000, 1, &index) == UAC_NO_AUDIO);
        Vx32(b, v[i].Answer); b[4] = 0;
        VX(RdcuUacEncoding(a, v[i].Length ? b : 0, v[i].Length) == v[i].Tag && a->FormatTag == v[i].Tag);
        VX(RdcuUacPlanFormats(&D, 1, 1, f, 8) == (v[i].Tag ? 1U : 0U));
        if (v[i].Tag) {
            VX(f[0].FormatTag == v[i].Tag && RdcuUacPlanWhy(a, 1) == 0);
            VX(RdcuUacPlanPick(&D, 1, 22, 2, v[i].Subslot, UAC_PLAN_BITS(v[i].Tag, v[i].Bits), UAC_PLAN_ANY_CONFIG,
                               48000, 1, &index) == UAC_OK && index == k);
            /* Asked again and refused: not known again. */
            VX(RdcuUacEncoding(a, 0, 0) == 0 && RdcuUacPlanFormats(&D, 1, 1, f, 8) == 0);
        }
        /* The playback alternate is never asked about. */
        a = &D.Alt[1 - k]; before = a->FormatTag;
        VX(before != 0 && RdcuUacEncoding(a, 0, 0) == before && a->FormatTag == before);
    }
    /* One format named: known, and an answer changes nothing. */
    l = VxPlain(); l.Capture = 1; Vx2(&l);
    VX(RdcuUacOpen(VxB, VxN, 0, 1, &O, &D) == UAC_OK && D.AltCount == 2);
    Vx32(b, 4);
    for (k = 0; k < 2; k++) VX(RdcuUacEncoding(&D.Alt[k], b, 4) == UAC_TAG_PCM && D.Alt[k].FormatTag == UAC_TAG_PCM);
    /* The request that asks: GET CUR, selector 3, of the interface, 4 bytes. */
    memset(&t, 0, sizeof(t)); t.Interface = 2;
    VX(RdcuUacCtlSetup(UAC_CTL_AS_INTERFACE, 3, &t, 1, UAC_CTL_CUR, 1, 4, 0, b));
    VX(!memcmp(b, "\xa1\x01\x00\x03\x02\x00\x04\x00", 8));
}

/* Formats of 2.0 beside PCM, and the limits as queries. */
static void Formats(void)
{
    static const struct { unsigned int Formats, Subslot, Bits, Tag; } v[17] = {
        { 1, 2, 16, UAC_TAG_PCM }, { 2, 1, 8, UAC_TAG_PCM8 }, { 4, 4, 32, UAC_TAG_FLOAT },
        { 8, 1, 8, UAC_TAG_ALAW }, { 16, 1, 8, UAC_TAG_MULAW }, { 0x1f, 3, 24, UAC_TAG_PCM },
        { 0x18, 1, 8, UAC_TAG_ALAW }, { 8, 2, 8, UAC_TAG_ALAW },
        { 4, 3, 24, 0 }, { 8, 1, 7, 0 }, { 0x80000000U, 4, 32, 0 }, { 0x20, 2, 16, 0 },
        /* Several: the first that this layout converts, not the first named. */
        { 6, 4, 32, UAC_TAG_FLOAT }, { 0x1e, 4, 32, UAC_TAG_FLOAT }, { 0x1e, 1, 8, UAC_TAG_PCM8 },
        { 0x80000004U, 4, 32, UAC_TAG_FLOAT }, { 2, 4, 32, 0 }
    };
    VXL l;
    UAC_FORMAT f[8];
    UAC_LIMITS m;
    UAC_RATE r;
    UAC_ALT a;
    unsigned int i, index, n;
    for (i = 0; i < 17; i++) {
        l = VxPlain(); l.Formats = v[i].Formats; l.Subslot = v[i].Subslot; l.Bits = v[i].Bits; l.Packet = 400;
        Vx2(&l);
        if (!v[i].Tag) {
            VX(RdcuUacOpen(VxB, VxN, 0, 1, &O, &D) == UAC_NO_AUDIO && D.Skipped == 1);
            continue;
        }
        VX(RdcuUacOpen(VxB, VxN, 0, 1, &O, &D) == UAC_OK && D.Alt[0].FormatTag == v[i].Tag);
        n = RdcuUacPlanFormats(&D, 0, 1, f, 8);
        VX(n == 1 && f[0].FormatTag == v[i].Tag && f[0].WireSubslot == v[i].Subslot && f[0].WireBits == v[i].Bits);
        VX(v[i].Tag == UAC_TAG_PCM ? f[0].Bits == v[i].Bits : f[0].Bits == 16 && f[0].Subslot == 2);
        VX(RdcuUacPlanPick(&D, 0, 1, 2, v[i].Subslot, UAC_PLAN_BITS(v[i].Tag, v[i].Bits), UAC_PLAN_ANY_CONFIG,
                           48000, 1, &index) == UAC_OK);
        VX((RdcuUacPlanPick(&D, 0, 1, 2, v[i].Subslot, v[i].Bits, UAC_PLAN_ANY_CONFIG, 48000, 1, &index) == UAC_OK)
           == (v[i].Tag == UAC_TAG_PCM));       /* with no tag: PCM alone */
        VX(RdcuUacPlanWhy(&D.Alt[0], 1) == 0);
    }
    Encodings();
    /* The limits, and that what is inside them starts and what is not does not. */
    RdcuUacPlanLimits(&m);
    VX(m.RateMin == 8000 && m.RateMax == 384000 && m.IntervalHigh == 4 && m.IntervalFull == 1);
    for (i = 0; i <= 6; i++) {
        VX((RdcuUacPlanPacketBytes(48000, 1, i, 4, 1) != 0) == (i >= 1 && i <= m.IntervalHigh));
        VX(RdcuUacRateInitialize(&r, 48000, 1, i, 4, 400) == (i >= 1 && i <= m.IntervalHigh));
        VX(RdcuUacRateInitialize(&r, 48000, 0, i, 4, 400) == (i >= 1 && i <= m.IntervalFull));
    }
    VX(RdcuUacRateInitialize(&r, m.RateMin, 1, 1, 4, 400) && RdcuUacRateInitialize(&r, m.RateMax, 1, 1, 4, 400));
    VX(!RdcuUacRateInitialize(&r, m.RateMin - 1, 1, 1, 4, 400) && !RdcuUacRateInitialize(&r, m.RateMax + 1, 1, 1, 4, 400));
    VX(RdcuUacRateInitialize(&r, 8000, 1, 1, m.FrameBytes, m.PacketHigh) && !RdcuUacRateInitialize(&r, 8000, 1, 1, m.FrameBytes + 1, m.PacketHigh));
    VX(!RdcuUacRateInitialize(&r, 8000, 1, 1, 4, m.PacketHigh + 1));
    /* Why not, one reason at a time. */
    l = VxPlain(); Vx2(&l);
    VX(RdcuUacOpen(VxB, VxN, 0, 1, &O, &D) == UAC_OK);
    a = D.Alt[0]; VX(RdcuUacPlanWhy(&a, 1) == 0);
    a.Interval = 5; VX(RdcuUacPlanWhy(&a, 1) == UAC_WHY_INTERVAL); a.Interval = 2; VX(RdcuUacPlanWhy(&a, 0) == UAC_WHY_INTERVAL);
    a = D.Alt[0]; a.FeedbackEndpoint = 0; VX(RdcuUacPlanWhy(&a, 1) == UAC_WHY_NO_FEEDBACK);
    a = D.Alt[0]; a.FeedbackMaxPacket = 3; VX(RdcuUacPlanWhy(&a, 1) == UAC_WHY_FEEDBACK && RdcuUacPlanWhy(&a, 0) == 0);
    a.FeedbackInterval = 5; VX(RdcuUacPlanWhy(&a, 0) == UAC_WHY_FEEDBACK);
    a = D.Alt[0]; a.MaxPacket = 0x400; VX(RdcuUacPlanWhy(&a, 1) == 0 && RdcuUacPlanWhy(&a, 0) == UAC_WHY_PACKET);
    a = D.Alt[0]; a.Channels = 17; a.Subslot = 4; VX(RdcuUacPlanWhy(&a, 1) == UAC_WHY_FRAME);
    a = D.Alt[0]; a.FormatTag = 9; VX(RdcuUacPlanWhy(&a, 1) == UAC_WHY_FORMAT);
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_ARGS(rdcuauvtBody)
{
    if (argc != 2) { printf("usage: rdcuauvt <tests/host/captured>\n"); return 2; }
    VxDir = argv[1];
    Clocks();
    Tolerance();
    EndToEnd();
    Versions();
    Formats();
    if (VxFailed) { printf("FAIL rdcuauvt: %u of %u checks\n", VxFailed, VxChecks); return 1; }
    printf("PASS rdcuauvt: %u checks\n", VxChecks);
    return 0;
}
