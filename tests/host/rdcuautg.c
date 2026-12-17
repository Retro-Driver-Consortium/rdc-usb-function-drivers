/* rdcuautg.c - the glue of question 218 (design record 0017, section 10.3;
 * roadmap task 7.1): a function of the audio core given to the sound engine
 * by src/class/audio/rdcuaugl.c, on a fake function standing for the core's
 * stream engine (task 7.10): a stream played through the engine reaches the
 * function's playback as it was written, the synthesizer is heard there,
 * captured frames reach a recording stream, the volume and the source reach
 * the function, and its removal ends the streams.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include <stdio.h>
#include <string.h>
#include "rdcuaugl.h"

static unsigned int Checks, Failed;
static void Check(int ok, const char *what, unsigned int line)
{
    Checks++;
    if (!ok) { Failed++; printf("FAIL line %u: %s\n", line, what); }
}
#define CK(x) Check((x) != 0, #x, __LINE__)

/* -- the host ---------------------------------------------------------------- */

static u32 Now = 1000;
static u32 Ms(void) { return Now; }
typedef struct { struct winring h; u8 data[0x10000]; } RING;
static RING R[4];
static struct winring *RingAt(u32 at) { return at < 4 ? &R[at].h : NULL; }

static void NewRing(int i, u32 size)
{
    memset(&R[i], 0, sizeof(R[i]));
    R[i].h.magic = WINRING_MAGIC;
    R[i].h.size = size;
}

/* The stream's values through a function: with this loop written inline, MSVC 6.0 at /O2
   built a program whose ring held silence after its first frame (the test alone at /Od,
   the modules at /O2, passed) */
static int Ramp(u32 k) { return (int)k * 7 - 10000; }

static void Put16(RING *r, int l, int rr)
{
    u8 *p = r->data + r->h.wr % r->h.size;
    p[0] = (u8)l; p[1] = (u8)((unsigned)l >> 8); p[2] = (u8)rr; p[3] = (u8)((unsigned)rr >> 8);
    r->h.wr += 4;
}

/* -- the fake function --------------------------------------------------------- */

static struct {
    int Started[2], Stopped[2], Refuse;
    u32 Vol[MX_COUNT], VolCalls;
    int Src;
    u8 Midi[8];
    int MidiLen, MidiAnswer;
} F;

static int FStart(void *ctx, int dir) { (void)ctx; F.Started[dir]++; return F.Refuse; }
static void FStop(void *ctx, int dir) { (void)ctx; F.Stopped[dir]++; }
static void FVol(void *ctx, int ctl, u32 lr) { (void)ctx; F.Vol[ctl] = lr; F.VolCalls++; }
static void FSrc(void *ctx, int src) { (void)ctx; F.Src = src; }
static int FMidi(void *ctx, const u8 *m, int n)
{
    (void)ctx;
    F.MidiLen = n;
    memcpy(F.Midi, m, (size_t)(n < 8 ? n : 8));
    return F.MidiAnswer;
}

static const RDCU_AUGL_FUNC Func = { NULL, FStart, FStop, FVol, FSrc, FMidi };
static RDCU_AUGL G, G2;
static s16 Bus[4096 * 2];

static void Begin(void)
{
    static const struct aehost host = { Ms, RingAt, NULL, 70, 70, 25, 25, 0, 0 };
    aeng_shutdown();
    aeng_init(&host);
    memset(&F, 0, sizeof(F));
}

/* The bus takes n frames of playback, the engine serviced first. */
static void Pull(u32 n)
{
    aeng_poll();
    RdcuAuGlFill(&G, Bus, n);
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuautgBody)
{
    RDCU_AUGL_INFO info;
    u32 id = 0, k, bad, lead, v = 0;
    int i;

    /* -- attach ------------------------------------------------------------- */
    Begin();
    memset(&info, 0, sizeof(info));
    CK(RdcuAuGlAttach(&G, &info, &Func) == -1);                 /* no direction */
    info.Rate[0] = 48000;
    info.Rate[1] = 48000;
    info.InSources = AS_MIC | AS_LINE;
    info.InSource = AS_LINE;
    info.Vid = 0x0d8c;
    info.Pid = 0x0014;
    info.Name = "a function of the core";
    CK(RdcuAuGlAttach(&G, &info, &Func) == 0);
    CK(adev_get(0) == &G.Dev && G.Dev.type == AT_USB);
    CK((G.Dev.caps & (WINAC_OUT | WINAC_IN | WINAC_SYNTH)) == (WINAC_OUT | WINAC_IN | WINAC_SYNTH));
    CK(!(G.Dev.caps & WINAC_MIDI));
    CK(G.Dev.out.size == RDCU_AUGL_RING && G.Dev.out.rate == 48000 && G.Dev.in.rate == 48000);
    CK(strcmp(G.Dev.name, "a function of the core") == 0 && G.Dev.vid == 0x0d8c);
    /* the engine set every volume when it registered the device; the master is
       the engine's (no HwVolume) and the source the function's */
    CK(F.Vol[MX_WAVE] == 0xFFFFFFFFUL && F.Vol[MX_CD] == 0xC000C000UL && F.Vol[MX_MASTER] == 0);
    CK(F.Src == AS_LINE);
    CK(F.Started[0] == 0 && F.Started[1] == 0);
    /* no master volume of its own: the master and the mute stay the engine's */
    k = F.VolCalls;
    CK(aeng_mix(0, MX_MASTER, 1, 0x80008000UL, &v) == WINE_OK && aeng_mix(0, MX_MUTE, 1, 1, &v) == WINE_OK &&
       aeng_mix(0, MX_MUTE, 1, 0, &v) == WINE_OK);
    CK(F.VolCalls == k && F.Vol[MX_MASTER] == 0);
    CK(aeng_mix(0, MX_MASTER, 1, 0xFFFFFFFFUL, &v) == WINE_OK);
    /* nothing running: the bus gets silence */
    Bus[0] = 1;
    RdcuAuGlFill(&G, Bus, 4);
    CK(Bus[0] == 0 && G.Pos[0] == 0);

    /* -- a stream played through the engine ---------------------------------- */
    NewRing(1, 0x8000);
    for (k = 0; k < 3000; k++) Put16(&R[1], Ramp(k), -Ramp(k));
    CK(aeng_open(0, 0, 1, 48000, 16, 2, 0, &id) == WINE_OK);
    CK(aeng_ctl(id, AC_START, 0) == WINE_OK);
    CK(F.Started[0] == 1 && G.Dev.out.running);
    /* the engine's lead of silence first: 70 ms */
    lead = 48000 / 1000 * 70;
    bad = 0;
    for (k = 0; k < lead; k += 480) {
        Pull(480);
        for (i = 0; i < 960; i++) if (Bus[i]) bad++;
    }
    CK(bad == 0 && G.Pos[0] == lead * 4);
    /* then the stream's frames as they were written */
    bad = 0;
    for (k = 0; k < 2400; k += 480) {
        u32 j;
        Pull(480);
        for (j = 0; j < 480; j++)
            if (Bus[j * 2] != Ramp(k + j) || Bus[j * 2 + 1] != -Ramp(k + j))
                bad++;
    }
    CK(bad == 0);
    /* the wave volume reaches the function */
    CK(aeng_mix(0, MX_WAVE, 1, 0x80008000UL, &v) == WINE_OK && F.Vol[MX_WAVE] == 0x80008000UL);
    CK(aeng_ctl(id, AC_CLOSE, 0) == WINE_OK);

    /* -- the synthesizer on the function ------------------------------------- */
    {
        static const u8 on[3] = { 0x90, 69, 110 };
        u32 loud = 0;
        CK(aeng_dev_midi(0xFF, on, 3) == WINE_OK);
        for (k = 0; k < 20; k++) {
            Pull(480);
            for (i = 0; i < 960; i++) if (Bus[i]) loud++;
        }
        printf("   the synthesizer through the glue: %lu samples not silent of 19200\n", (unsigned long)loud);
        CK(loud > 9000);
    }

    /* -- capture -------------------------------------------------------------- */
    NewRing(2, 0x4000);
    CK(aeng_open(0, 1, 2, 48000, 16, 2, 0, &id) == WINE_OK);
    CK(aeng_ctl(id, AC_START, 0) == WINE_OK);
    CK(F.Started[1] == 1 && G.Dev.in.running);
    for (k = 0; k < 100; k++) { Bus[k * 2] = (s16)(k * 3); Bus[k * 2 + 1] = (s16)-(int)(k * 5); }
    RdcuAuGlData(&G, Bus, 100);
    CK(G.Pos[1] == 400);
    aeng_poll();
    bad = 0;
    for (k = 0; k < 100; k++) {
        const u8 *p = R[2].data + k * 4;
        if ((s16)(p[0] | p[1] << 8) != (s16)(k * 3) || (s16)(p[2] | p[3] << 8) != (s16)-(int)(k * 5)) bad++;
    }
    CK(R[2].h.wr == 400 && bad == 0);
    /* the ring's end: the position wraps */
    G.Pos[1] = RDCU_AUGL_RING - 8;
    RdcuAuGlData(&G, Bus, 4);
    CK(G.Pos[1] == 8);
    /* the source: one the function has, else nothing */
    CK(aeng_mix(0, MX_SRC, 1, AS_MIC, &v) == WINE_OK && F.Src == AS_MIC && v == AS_MIC);
    CK(aeng_mix(0, MX_SRC, 1, AS_CD, &v) == WINE_OK && F.Src == AS_MIC && v == AS_MIC);

    /* -- removal ---------------------------------------------------------------- */
    RdcuAuGlDetach(&G);
    CK(F.Stopped[0] == 1 && F.Stopped[1] == 1 && G.Dev.gone);
    CK(R[2].h.flags & RF_GONE);
    CK(aeng_ctl(id, AC_START, 0) == WINE_OK && !G.Dev.in.running);   /* nothing plays to it */
    Bus[0] = 1;
    RdcuAuGlFill(&G, Bus, 1);
    CK(Bus[0] == 0);
    /* the source chosen while it is gone is kept, and the function not called */
    CK(aeng_mix(0, MX_SRC, 1, AS_LINE, &v) == WINE_OK && v == AS_LINE && F.Src == AS_MIC);

    /* -- attached again, beside another function ------------------------------- */
    aeng_poll();                                /* a detached device is passed over */
    {
        static RDCU_AUGL G3;
        RDCU_AUGL_INFO two = info;
        two.Name = "another function";
        CK(RdcuAuGlAttach(&G3, &two, &Func) == 1);
        CK(aeng_mix(1, MX_WAVE, 1, 0x30003000UL, &v) == WINE_OK);
        RdcuAuGlDetach(&G3);
        aeng_poll();
        CK(RdcuAuGlAttach(&G3, &two, &Func) == 1);
        CK(G3.Dev.index == 1 && !G3.Dev.gone && adev_count() == 2);
        CK(G3.Dev.vol[MX_WAVE] == 0x30003000UL && F.Vol[MX_WAVE] == 0x30003000UL);
        CK((G3.Dev.caps & (WINAC_OUT | WINAC_IN | WINAC_SYNTH)) == (WINAC_OUT | WINAC_IN | WINAC_SYNTH));
        CK(G3.Dev.insrc == AS_LINE && G3.Pos[0] == 0);
        /* a stream on it is heard there at its volume: 8000 * 0x3001 >> 16 */
        NewRing(3, 0x4000);
        for (k = 0; k < 2000; k++) Put16(&R[3], 8000, -8000);
        CK(aeng_open(1, 0, 3, 48000, 16, 2, 0, &id) == WINE_OK && aeng_ctl(id, AC_START, 0) == WINE_OK);
        for (k = 0; k <= lead; k += 480) {
            aeng_poll();
            RdcuAuGlFill(&G3, Bus, 480);
        }
        CK(Bus[0] == 1500 && Bus[1] == -1501);
        /* the first function attached again keeps its number, and is given the source
           chosen while it was gone */
        F.Src = 0;
        CK(RdcuAuGlAttach(&G, &info, &Func) == 0 && G.Dev.index == 0 && !G.Dev.gone);
        CK(F.Src == AS_LINE && G.Dev.insrc == AS_LINE);
        aeng_shutdown();                        /* the engine holds both until here */
    }

    /* -- a function with its own master volume and a MIDI output --------------- */
    Begin();
    memset(&info, 0, sizeof(info));
    info.Rate[0] = 44100;
    info.HwVolume = 1;
    info.MidiOut = 1;
    CK(RdcuAuGlAttach(&G2, &info, &Func) == 0);
    CK(F.Vol[MX_MASTER] == 0xFFFFFFFFUL);
    CK((G2.Dev.caps & WINAC_MIDI) && !(G2.Dev.caps & WINAC_IN) && G2.Dev.in.buf == NULL);
    {
        static const u8 m[3] = { 0x90, 60, 100 };
        CK(aeng_dev_midi(0, m, 3) == WINE_OK && F.MidiLen == 3 && F.Midi[1] == 60);
        F.MidiAnswer = 1;
        CK(aeng_dev_midi(0, m, 3) == WINE_BUSY);
        F.MidiAnswer = 2;
        CK(aeng_dev_midi(0, m, 3) == WINE_BADFN);
        G2.Func.MidiOut = NULL;
        F.MidiAnswer = 0;
        CK(aeng_dev_midi(0, m, 3) == WINE_BADFN);
    }
    CK(aeng_mix(0, MX_MUTE, 1, 1, &v) == WINE_OK && F.Vol[MX_MASTER] == 0);
    /* a function that does not start: the engine does not run the direction */
    F.Refuse = 1;
    NewRing(3, 0x1000);
    CK(aeng_open(0, 0, 3, 44100, 16, 2, 0, &id) == WINE_OK);
    CK(F.Started[0] == 1 && !G2.Dev.out.running);

    /* -- a stream kept open while its side went away ---------------------------- */
    Begin();
    memset(&info, 0, sizeof(info));
    info.Rate[0] = info.Rate[1] = 48000;
    CK(RdcuAuGlAttach(&G, &info, &Func) == 0);
    NewRing(1, 0x1000);
    CK(aeng_open(0, 0, 1, 48000, 16, 2, 0, &id) == WINE_OK);
    RdcuAuGlDetach(&G);
    info.Rate[0] = 0;                           /* back with its capture side alone */
    CK(RdcuAuGlAttach(&G, &info, &Func) == 0);
    CK(aeng_ctl(id, AC_RESET, 0) == WINE_OK);  /* no rate to set the resampler to */
    CK(aeng_ctl(id, AC_START, 0) == WINE_NODEV && !G.Dev.out.running);
    aeng_poll();
    CK(aeng_ctl(id, AC_CLOSE, 0) == WINE_OK);
    {
        int stops = F.Stopped[0], stopsIn = F.Stopped[1];

        G.Dev.out.running = G.Dev.in.running = 1;
        RdcuAuGlFailed(&G, 0);
        CK(!G.Dev.out.running && G.Dev.in.running && F.Stopped[0] == stops);
        RdcuAuGlFailed(&G, 1);
        CK(!G.Dev.in.running && F.Stopped[1] == stopsIn);
    }
    aeng_shutdown();

    /* -- real-time and DirectSound streams kept while the playback side went ---- */
    {
        int rt, prim, sec;
        u32 play = 0, write = 0;
        Begin();
        memset(&info, 0, sizeof(info));
        info.Rate[0] = info.Rate[1] = 48000;
        CK(RdcuAuGlAttach(&G, &info, &Func) == 0);
        NewRing(1, 0x1000);
        NewRing(2, 0x1000);
        NewRing(3, 0x1000);
        rt = aeng_rt_open(&R[1].h, 22050, MX_WAVE);
        prim = aeng_ds_open(0, &R[2].h, R[2].data, 22050, 16, 2, 0);
        sec = aeng_ds_open(0, &R[3].h, R[3].data, 22050, 16, 2, 1);
        CK(rt >= 0 && prim >= 0 && sec >= 0);
        RdcuAuGlDetach(&G);
        info.Rate[0] = 0;                       /* back with its capture side alone */
        CK(RdcuAuGlAttach(&G, &info, &Func) == 0);
        k = (u32)F.Started[0];
        aeng_rt_run(rt, 1);
        aeng_rt_rate(rt, 44100);
        CK(aeng_ds_format(prim, 44100, 16, 2) == -1);
        aeng_ds_run(prim, 1);
        aeng_ds_play(sec, 0);
        aeng_ds_rate(sec, 11025);
        aeng_ds_pos(sec, &play, &write);
        aeng_poll();
        CK((u32)F.Started[0] == k && !G.Dev.out.running);
        aeng_rt_close(rt);
        aeng_ds_close(prim);
        aeng_ds_close(sec);
        aeng_shutdown();
    }

    /* -- the synthesizer's device chosen afresh after a shutdown ----------------- */
    {
        static const u8 on[3] = { 0x90, 60, 100 };
        for (k = 0; k < 2; k++) {
            Begin();
            memset(&info, 0, sizeof(info));
            info.Rate[0] = 48000;
            CK(RdcuAuGlAttach(&G, &info, &Func) == 0);
            aeng_midi(on, 3);                   /* the synthesizer on device 0 */
            CK(F.Started[0] == 1);
            memset(&info, 0, sizeof(info));
            info.Rate[1] = 48000;               /* then device 0 has no playback side: */
            if (k == 0) {
                Begin();                        /* after a shutdown, */
                memset(&F, 0, sizeof(F));
            } else {
                RdcuAuGlDetach(&G);             /* or attached again (the engine forgets the
                                                   choice when a device is removed) */
            }
            CK(RdcuAuGlAttach(&G, &info, &Func) == 0 && !(G.Dev.caps & WINAC_SYNTH));
            aeng_midi(on, 3);
            aeng_poll();
            CK(F.Started[0] == (k == 0 ? 0 : 1) && !G.Dev.out.running);
            CK(!aeng_busy(&G.Dev, 0));          /* nor is the stale choice kept as busy */
        }
        aeng_shutdown();
    }

    if (Failed) { printf("FAIL rdcuautg: %u of %u checks\n", Failed, Checks); return 1; }
    printf("PASS rdcuautg: %u checks\n", Checks);
    return 0;
}
