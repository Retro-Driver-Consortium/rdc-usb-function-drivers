/* rdcuauts.c - the synthesizer's vectors (design record 0017, section 10.5;
 * roadmap task 7.4): src/class/audio/rdcuausy.c (WINUSB 1.4-pre's synth.c
 * as it arrived) renders a short sequence, held to a checksum of what it
 * renders at 48 kHz and at 44.1 kHz, the same on every compiler; and the
 * properties a checksum does not show: silence before the first note and
 * once off, a note heard, the pan, running status, the busy time, the off
 * switch.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include <stdio.h>
#include <string.h>
#include "rdcuauen.h"

static unsigned int Checks, Failed;
static void Check(int ok, const char *what, unsigned int line)
{
    Checks++;
    if (!ok) { Failed++; printf("FAIL line %u: %s\n", line, what); }
}
#define CK(x) Check((x) != 0, #x, __LINE__)

static u32 Now = 1000;
static u32 Ms(void) { return Now; }

static void Start(int off)
{
    struct aehost h;
    memset(&h, 0, sizeof(h));
    h.ms = Ms;
    h.lat = h.latlow = 70;
    h.nosynth = (u8)off;
    /* the clock runs on from one start to the next, as a host's does */
    aeng_init(&h);
}

static void Midi(int a, int b, int c, int n)
{
    u8 m[3];
    m[0] = (u8)a; m[1] = (u8)b; m[2] = (u8)c;
    synth_midi(m, n);
}

static u32 Crc(u32 c, s32 v)
{
    int i, b;
    for (i = 0; i < 4; i++) {
        c ^= (u8)((u32)v >> (i * 8));
        for (b = 0; b < 8; b++) c = (c >> 1) ^ (0xEDB88320UL & (0UL - (c & 1)));
    }
    return c;
}

#define BLOCK 480                   /* 10 ms at 48 kHz */
static s32 Acc[BLOCK * 2];

/* Renders ms milliseconds in blocks of 10 ms at rate into the checksum;
   the largest magnitude and the frames that were not silent, each side. */
static u32 Crc32, Loud[2], Peak, Side[2];
static void Render(u32 rate, u32 ms)
{
    u32 n = rate / 100, i, b;
    for (b = 0; b < ms / 10; b++) {
        memset(Acc, 0, sizeof(Acc));
        synth_render(Acc, (int)n, rate, 0xFFFFFFFFUL);
        for (i = 0; i < n; i++) {
            s32 l = Acc[i * 2], r = Acc[i * 2 + 1];
            Crc32 = Crc(Crc32, l);
            Crc32 = Crc(Crc32, r);
            if (l) Loud[0]++;
            if (r) Loud[1]++;
            if (l < 0) l = -l;
            if (r < 0) r = -r;
            if ((u32)l > Side[0]) Side[0] = (u32)l;
            if ((u32)r > Side[1]) Side[1] = (u32)r;
            if ((u32)l > Peak) Peak = (u32)l;
            if ((u32)r > Peak) Peak = (u32)r;
        }
        Now += 10;
    }
}

static void Reset(void) { Crc32 = 0xFFFFFFFFUL; Loud[0] = Loud[1] = 0; Peak = Side[0] = Side[1] = 0; }

/* The sequence: a piano chord, a string note bent and panned, a drum hit, all
   off; 1.5 s in all. */
static u32 Sequence(u32 rate)
{
    Start(0);
    Reset();
    Render(rate, 50);
    CK(Loud[0] == 0 && Loud[1] == 0);          /* nothing before the first note */
    Midi(0xC0, 0, 0, 2);                       /* channel 1: acoustic grand piano */
    Midi(0x90, 60, 100, 3);
    Midi(0x90, 64, 90, 3);
    Midi(0x90, 67, 80, 3);
    Render(rate, 250);
    CK(Loud[0] > 0 && Loud[1] > 0);
    Midi(0xC1, 48, 0, 2);                      /* channel 2: string ensemble */
    Midi(0xB1, 10, 20, 3);                     /* panned left */
    Midi(0x91, 55, 110, 3);
    Midi(0xE1, 0x00, 0x50, 3);                 /* bent up */
    Render(rate, 200);
    Midi(0x80, 60, 0, 3);
    Midi(0x80, 64, 0, 3);
    Midi(0x80, 67, 0, 3);
    Midi(0x99, 36, 120, 3);                    /* channel 10: bass drum 1 */
    Midi(0x99, 42, 100, 3);                    /* closed hi-hat */
    Render(rate, 300);
    Midi(0x81, 55, 0, 3);
    Render(rate, 700);
    return ~Crc32;
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuautsBody)
{
    u32 c48, c44, before;
    /* the checksums: the same sequence at 48 kHz (rendered at 24 kHz and doubled)
       and at 44.1 kHz (at 22.05 kHz) */
    c48 = Sequence(48000);
    CK(Peak > 1000 && Peak < 32768);
    printf("   48 kHz: CRC-32 %08lx, peak %lu, frames not silent %lu and %lu\n", (unsigned long)c48,
           (unsigned long)Peak, (unsigned long)Loud[0], (unsigned long)Loud[1]);
    CK(c48 == 0x780bf74dUL);
    c44 = Sequence(44100);
    printf("   44.1 kHz: CRC-32 %08lx, peak %lu\n", (unsigned long)c44, (unsigned long)Peak);
    CK(c44 == 0x9a013e38UL);
    CK(c44 != c48);
    /* rendered again, not the same: the noise generator, the vibrato's phase and the
       output's low pass carry on from one start of the engine to the next */
    CK(Sequence(48000) != c48);

    /* silence again once every note has ended: 3 s after all off */
    Start(0);
    Midi(0x90, 60, 100, 3);
    Reset(); Render(48000, 100);
    CK(Loud[0] > 0);
    Midi(0xB0, 123, 0, 3);                     /* all notes off */
    Render(48000, 3000);
    Reset(); Render(48000, 100);
    CK(Loud[0] == 0 && Loud[1] == 0);

    /* the pan: hard left leaves the right side without signal, hard right the
       left; what the output's low pass kept from before is at most one unit */
    Start(0);
    Midi(0xB0, 10, 0, 3);
    Midi(0x90, 72, 100, 3);
    Render(48000, 10);                         /* the low pass's remainder from before */
    Reset(); Render(48000, 200);
    printf("   hard left: peaks %lu and %lu\n", (unsigned long)Side[0], (unsigned long)Side[1]);
    CK(Side[0] > 1000 && Side[1] <= 1);
    Start(0);
    Midi(0xB0, 10, 127, 3);
    Midi(0x90, 72, 100, 3);
    Render(48000, 10);                         /* the low pass's remainder from before */
    Reset(); Render(48000, 200);
    printf("   hard right: peaks %lu and %lu\n", (unsigned long)Side[0], (unsigned long)Side[1]);
    CK(Side[0] <= 1 && Side[1] > 1000);

    /* running status: two notes of a sustaining instrument (string ensemble) ended
       by one status byte and two pairs of data bytes; without the second pair one
       note still sounds 3 s later */
    for (before = 0; before < 2; before++) {
        static const u8 off[5] = { 0x80, 60, 0, 64, 0 };
        Start(0);
        Midi(0xC0, 48, 0, 2);
        Midi(0x90, 60, 100, 3);
        Midi(0x90, 64, 100, 3);
        Render(48000, 200);
        synth_midi(off, before ? 5 : 3);
        Render(48000, 3000);
        CK(synth_busy() == (before ? 0 : 1));
    }
    /* a data byte with no status before it is not a message */
    Start(0);
    Midi(60, 100, 0, 2);
    Reset(); Render(48000, 100);
    CK(Loud[0] == 0 && !synth_busy());

    /* busy while a note sounds and for 1 s after the last note began */
    Start(0);
    CK(!synth_busy());
    Midi(0x90, 60, 100, 3);
    before = Now | 1;                          /* when the note began */
    CK(synth_busy());
    Midi(0x80, 60, 0, 3);
    Render(48000, 3000);
    CK(!synth_busy());                         /* the note has ended */
    /* the clock set back to read the time alone: busy until 1000 ms after the note began */
    Now = before + 999;
    CK(synth_busy());
    Now = before + 1000;
    CK(!synth_busy());

    /* off: nothing is rendered */
    Start(1);
    Midi(0x90, 60, 100, 3);
    Reset(); Render(48000, 100);
    CK(Loud[0] == 0 && Loud[1] == 0);

    if (Failed) { printf("FAIL rdcuauts: %u of %u checks\n", Failed, Checks); return 1; }
    printf("PASS rdcuauts: %u checks\n", Checks);
    return 0;
}
