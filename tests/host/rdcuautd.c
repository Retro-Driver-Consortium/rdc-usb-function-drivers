/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 Yeo Kheng Meng
 * Host executable: recorded hardware input and hostile descriptor tests.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "rdcuaudd.h"
#include "rdcuaupl.h"

static unsigned int checks;
static void Check(int ok, const char *expression, unsigned int line)
{
    checks++;
    if (!ok) { printf("FAIL line %u: %s\n", line, expression); exit(1); }
}
#define CHECK(x) Check((x), #x, __LINE__)

/* 26.13: the worker's frame request as rdcuauck.c holds it (FrameSend,
 * FrameDone, FrameTake): Phase 0 none, 1 with the stack, 2 back and not
 * taken; the stack completes it mDue ticks after it was sent. */
static unsigned int mPhase, mAllocs, mFrees, mDue, mClock, mBad;
static void ModelTick(void)
{
    mClock++;
    if (mPhase == 1 && mClock >= mDue) mPhase = 2;
}
static unsigned int ModelTake(void)
{
    if (mPhase != 2) return 0;
    mPhase = 0; mFrees++;
    return 1;
}
static void ModelSend(unsigned int delay)
{
    if (mPhase) { mBad++; return; }   /* storage reused before FrameTake */
    mAllocs++; mPhase = delay ? 1 : 2; mDue = mClock + delay;
}

static UAC_DESC parsed;
static UAC_BYTE original[65536], mutated[65536];
static UAC_BYTE captured[65536];

static int Parse(const UAC_BYTE *b, unsigned int n)
{
    return RdcuUacParse(b, n, 3, 3, 4, &parsed);
}

/* Keep USB framing and both totals consistent while shortening the FU.
 * These cases exercise entity structure, not an earlier framing failure. */
static void CheckControlStructure(const UAC_BYTE *bytes, unsigned int size)
{
    unsigned int off, header = 0, fu, total, i, removed, shortened;
    unsigned int badTotal[6], badFeatureLength[3] = { 9, 11, 13 };
    int inControl = 0;
    CHECK(Parse(bytes, size) == UAC_OK);
    CHECK(parsed.Faults == 0);
    fu = parsed.Entity[1];
    CHECK(fu && bytes[fu + 2] == 6 && bytes[fu] == 42);
    for (off = 9; off < size; off += bytes[off]) {
        if (bytes[off + 1] == 4) inControl = bytes[off + 2] == 3;
        if (inControl && bytes[off + 1] == 0x24 && bytes[off + 2] == 1) {
            header = off; break;
        }
    }
    CHECK(header != 0);
    total = bytes[header + 6] | ((unsigned int)bytes[header + 7] << 8);
    badTotal[0] = 0; badTotal[1] = 8;
    badTotal[2] = total - 1; badTotal[3] = total + 1;
    badTotal[4] = size; badTotal[5] = 65535;
    for (i = 0; i < 6; i++) {
        memcpy(mutated, bytes, size);
        mutated[header + 6] = (UAC_BYTE)badTotal[i];
        mutated[header + 7] = (UAC_BYTE)(badTotal[i] >> 8);
        CHECK(Parse(mutated, size) == UAC_OK && parsed.Faults == UAC_FAULT_TOTAL && parsed.AltCount == 10);
    }
    for (i = 0; i < 3; i++) {
        memcpy(mutated, bytes, size);
        shortened = badFeatureLength[i]; removed = bytes[fu] - shortened;
        memmove(mutated + fu + shortened, mutated + fu + bytes[fu],
                size - fu - bytes[fu]);
        mutated[fu] = (UAC_BYTE)shortened;
        mutated[2] = (UAC_BYTE)(size - removed);
        mutated[3] = (UAC_BYTE)((size - removed) >> 8);
        mutated[header + 6] = (UAC_BYTE)(total - removed);
        mutated[header + 7] = (UAC_BYTE)((total - removed) >> 8);
        CHECK(Parse(mutated, size - removed) == UAC_BAD_DESCRIPTOR);
    }
    CHECK(Parse(bytes, size) == UAC_OK);
}

/* usb-wdm-free's audio design section 19.4: queue depth from milliseconds. */
static void QueueTests(void)
{
    unsigned int packets, i;
    unsigned long span;
    static const unsigned long raw[] = { 0, 15, 16, 17, 33, 127, 128, 129, 0xFFFFFFFEUL };
    static const unsigned int ms[] = { 16, 16, 16, 17, 33, 127, 128, 128, 128 };
    for (i = 0; i < sizeof(raw) / sizeof(raw[0]); i++) CHECK(RdcuUacPlanQueueMs(raw[i]) == ms[i]);
    CHECK(RdcuUacPlanQueueMs(UAC_QUEUE_NONE) == UAC_QUEUE_DEFAULT_MS && UAC_QUEUE_DEFAULT_MS == 32);
    /* The table, no ring bound. */
    for (i = 1; i <= 3; i++) {
        CHECK(RdcuUacPlanQueue(1, i, 16, 0, 0, 0, 0, &packets, &span) == 4 && span == 4000 && packets == (32U >> (i - 1)));
        CHECK(RdcuUacPlanQueue(1, i, 32, 0, 0, 0, 0, &packets, &span) == 8);
        CHECK(RdcuUacPlanQueue(1, i, 128, 0, 0, 0, 0, &packets, &span) == 32);
    }
    CHECK(RdcuUacPlanQueue(1, 4, 16, 0, 0, 0, 0, &packets, &span) == 2 && packets == 8 && span == 8000);
    CHECK(RdcuUacPlanQueue(1, 4, 32, 0, 0, 0, 0, &packets, &span) == 4);
    CHECK(RdcuUacPlanQueue(1, 4, 128, 0, 0, 0, 0, &packets, &span) == 16);
    CHECK(RdcuUacPlanQueue(1, 5, 32, 0, 0, 0, 0, &packets, &span) == 2 && span == 16000);
    CHECK(RdcuUacPlanQueue(1, 5, 128, 0, 0, 0, 0, &packets, &span) == 8);
    CHECK(RdcuUacPlanQueue(1, 16, 128, 0, 0, 0, 0, &packets, &span) == 2 && packets == 8 && span == 32768000UL);
    CHECK(RdcuUacPlanQueue(1, 0, 32, 0, 0, 0, 0, &packets, &span) == 8 && span == 4000);
    CHECK(RdcuUacPlanQueue(0, 1, 16, 0, 0, 0, 0, &packets, &span) == 4 && packets == 4 && span == 4000);
    CHECK(RdcuUacPlanQueue(0, 1, 32, 0, 0, 0, 0, &packets, &span) == 8);
    CHECK(RdcuUacPlanQueue(0, 1, 128, 0, 0, 0, 0, &packets, &span) == 32);
    /* Rounding up to whole URBs; clamped inputs. */
    CHECK(RdcuUacPlanQueue(1, 1, 17, 0, 0, 0, 0, NULL, NULL) == 5);
    CHECK(RdcuUacPlanQueue(1, 1, 33, 0, 0, 0, 0, NULL, NULL) == 9);
    CHECK(RdcuUacPlanQueue(1, 1, 127, 0, 0, 0, 0, NULL, NULL) == 32);
    CHECK(RdcuUacPlanQueue(1, 1, 0, 0, 0, 0, 0, NULL, NULL) == 4);
    CHECK(RdcuUacPlanQueue(1, 1, 1000, 0, 0, 0, 0, NULL, NULL) == 32);
    CHECK(RdcuUacPlanQueue(1, 4, 17, 0, 0, 0, 0, NULL, NULL) == 3);
    /* The ring bound: 16-bit stereo 48 kHz, one URB 768 + 96 + 32 x 4 = 992. */
    CHECK(RdcuUacPlanQueue(1, 1, 32, 192000, 4, 0, 4096, NULL, NULL) == 3);
    CHECK(RdcuUacPlanQueue(1, 1, 32, 192000, 4, 0, 16384, NULL, NULL) == 8);
    CHECK(RdcuUacPlanQueue(1, 1, 128, 192000, 4, 0, 16384, NULL, NULL) == 15);
    CHECK(RdcuUacPlanQueue(1, 1, 128, 192000, 4, 0, 9 * 992, NULL, NULL) == 8);
    CHECK(RdcuUacPlanQueue(1, 1, 128, 192000, 4, 0, 9 * 992 - 1, NULL, NULL) == 7);
    CHECK(RdcuUacPlanQueue(1, 1, 32, 192000, 4, 0, 992, NULL, NULL) == 2 &&
          RdcuUacPlanQueue(1, 1, 32, 192000, 4, 0, 2 * 992, NULL, NULL) == 2 &&
          RdcuUacPlanQueue(1, 1, 32, 192000, 4, 0, 3 * 992, NULL, NULL) == 2);
    CHECK(RdcuUacPlanQueue(1, 1, 32, 192000, 4, 0, 100, NULL, NULL) == 2);
    /* 44.1 kHz rounds up: 176400 B/s over 4 ms is 705.6, so 706 + 89 + 128. */
    CHECK(RdcuUacPlanQueue(1, 1, 128, 176400, 4, 0, 6 * 923, NULL, NULL) == 5);
    CHECK(RdcuUacPlanQueue(1, 1, 128, 176400, 4, 0, 6 * 923 - 1, NULL, NULL) == 4);
    /* 384 kHz, 8 channels, 32-bit under the 1 MiB cap: 49152 + 6144 + 1024,
     * or the endpoint's capacity when smaller (1600 x 32 = 51200). */
    CHECK(RdcuUacPlanQueue(1, 1, 128, 12288000UL, 32, 0, 1048576UL, NULL, NULL) == 17);
    CHECK(RdcuUacPlanQueue(1, 1, 128, 12288000UL, 32, 1600, 1048576UL, NULL, NULL) == 19);
    CHECK(RdcuUacPlanQueue(1, 1, 128, 12288000UL, 32, 3072, 1048576UL, NULL, NULL) == 17);
    /* 19.5's ring at 48 kHz 16-bit stereo holds the whole queue: 64 ms in
     * 19680 bytes, 128 ms in 35040. */
    CHECK(RdcuUacPlanQueue(1, 1, 64, 192000, 4, 0, 19680, NULL, NULL) == 16);
    CHECK(RdcuUacPlanQueue(1, 1, 128, 192000, 4, 0, 35040, NULL, NULL) == 32);
    /* Full Speed and bInterval 4 under a ring. */
    CHECK(RdcuUacPlanQueue(0, 1, 128, 192000, 4, 0, 16384, NULL, NULL) == 17);
    CHECK(RdcuUacPlanQueue(1, 4, 128, 192000, 4, 0, 16384, NULL, NULL) == 8);
}

/* Section 25: a URB the stack failed whole is a lost interval, not a
 * broken pipe; a run of them covering a second stops the stream. And
 * 2000's USB 1.1 hub driver by name. */
static void LostTests(void)
{
    CHECK(UAC_ISO_LOST_STATUS == 0xC0000B00UL);
    CHECK(RdcuUacPlanIsoLost(UAC_ISO_LOST_STATUS, 32, 32));
    CHECK(RdcuUacPlanIsoLost(UAC_ISO_LOST_STATUS, 4, 4));
    CHECK(RdcuUacPlanIsoLost(UAC_ISO_LOST_STATUS, 1, 1));
    /* A packet that did not fail, or no packets: not this case. */
    CHECK(!RdcuUacPlanIsoLost(UAC_ISO_LOST_STATUS, 32, 31));
    CHECK(!RdcuUacPlanIsoLost(UAC_ISO_LOST_STATUS, 32, 0));
    CHECK(!RdcuUacPlanIsoLost(UAC_ISO_LOST_STATUS, 0, 0));
    /* Every other URB status stays fatal: success, a bad start frame,
     * device gone, a canceled request, a halted pipe. */
    CHECK(!RdcuUacPlanIsoLost(0, 32, 32));
    CHECK(!RdcuUacPlanIsoLost(0xC0000A00UL, 32, 32));
    CHECK(!RdcuUacPlanIsoLost(0xC0007000UL, 32, 32));
    CHECK(!RdcuUacPlanIsoLost(0xC0010000UL, 32, 32));
    CHECK(!RdcuUacPlanIsoLost(0xC0000004UL, 32, 32));
    /* The run limit: 4 ms URBs ride out 250, 8 ms 125, 1 ms 1000; 3 ms
     * rounds up; a span of a second or more still allows 2; 0 is 1 ms. */
    CHECK(UAC_LOST_LIMIT_MS == 1000);
    CHECK(RdcuUacPlanLostLimit(4000) == 250);
    CHECK(RdcuUacPlanLostLimit(8000) == 125);
    CHECK(RdcuUacPlanLostLimit(1000) == 1000);
    CHECK(RdcuUacPlanLostLimit(3000) == 334);
    CHECK(RdcuUacPlanLostLimit(1000000UL) == 2);
    CHECK(RdcuUacPlanLostLimit(32768000UL) == 2);
    CHECK(RdcuUacPlanLostLimit(0) == 1000);
    /* 25.7: a feedback URB refused for its start frame: the first 7 in a
     * row resubmitted, the 8th turns feedback off; any other status none. */
    CHECK(UAC_ISO_BAD_START_STATUS == 0xC0000A00UL && UAC_FB_RESTART_LIMIT == 8);
    {
        unsigned int run, resub = 0;
        for (run = 0; run < 7; run++) CHECK(RdcuUacPlanFbRefused(UAC_ISO_BAD_START_STATUS, run) == UAC_FB_RESUBMIT);
        CHECK(RdcuUacPlanFbRefused(UAC_ISO_BAD_START_STATUS, 7) == UAC_FB_OFF);
        CHECK(RdcuUacPlanFbRefused(UAC_ISO_BAD_START_STATUS, 8) == UAC_FB_OFF);
        CHECK(RdcuUacPlanFbRefused(UAC_ISO_BAD_START_STATUS, 0xffffffffu) == UAC_FB_OFF);
        /* a run of refusals as the driver counts it: 7 resubmits, then off */
        for (run = 0; RdcuUacPlanFbRefused(UAC_ISO_BAD_START_STATUS, run) == UAC_FB_RESUBMIT; run++) resub++;
        CHECK(resub == 7 && run == 7);
    }
    /* 25.8: a data URB refused whole for its start frame is lost; no other
     * status, and not an empty URB. */
    CHECK(RdcuUacPlanDataRefused(UAC_ISO_BAD_START_STATUS, 32));
    CHECK(RdcuUacPlanDataRefused(UAC_ISO_BAD_START_STATUS, 1));
    CHECK(!RdcuUacPlanDataRefused(UAC_ISO_BAD_START_STATUS, 0));
    CHECK(!RdcuUacPlanDataRefused(UAC_ISO_LOST_STATUS, 32));
    CHECK(!RdcuUacPlanDataRefused(0xC0007000UL, 32));
    CHECK(!RdcuUacPlanDataRefused(0xC0000004UL, 32));
    CHECK(!RdcuUacPlanDataRefused(0, 32));
    CHECK(RdcuUacPlanFbRefused(UAC_ISO_LOST_STATUS, 0) == UAC_FB_NONE);
    CHECK(RdcuUacPlanFbRefused(0xC0007000UL, 0) == UAC_FB_NONE);
    CHECK(RdcuUacPlanFbRefused(0xC0000004UL, 7) == UAC_FB_NONE);
    CHECK(RdcuUacPlanFbRefused(0, 0) == UAC_FB_NONE);
    /* 26.13: the resync's explicit frames and a URB's span in frames. */
    CHECK(UAC_RESYNC_LEAD == 8UL && UAC_RESYNC_LIMIT == 4U && UAC_RESYNC_WAIT_MS == 1000U);
    CHECK(RdcuUacPlanResyncFrame(100UL, 0, 4) == 108UL);
    CHECK(RdcuUacPlanResyncFrame(100UL, 3, 4) == 120UL);
    CHECK(RdcuUacPlanResyncFrame(100UL, 1, 8) == 116UL);
    CHECK(RdcuUacPlanResyncFrame(0xFFFFFFFCUL, 1, 4) == 8UL);
    CHECK(RdcuUacPlanResyncFrame(0xFFFFFFFFUL, 0, 1) == 7UL);
    CHECK(RdcuUacPlanSpanFrames(4000UL) == 4UL);
    CHECK(RdcuUacPlanSpanFrames(8000UL) == 8UL);
    CHECK(RdcuUacPlanSpanFrames(4001UL) == 5UL);
    CHECK(RdcuUacPlanSpanFrames(999UL) == 1UL);
    CHECK(RdcuUacPlanSpanFrames(1UL) == 1UL);
    CHECK(RdcuUacPlanSpanFrames(0) == 1UL);
    /* the 98 SE trace: submitted at 0x312d1, placed at 0x31275 (4 frames) */
    CHECK(RdcuUacPlanBehind(0x312d1UL, 0x31275UL, 4, UAC_RESYNC_LEAD));
    /* submitted at 0x318f7, placed ahead at 0x3190f, then skipped: not behind */
    CHECK(!RdcuUacPlanBehind(0x318f7UL, 0x3190fUL, 4, UAC_RESYNC_LEAD));
    /* the same frames read at retirement, slack 40 */
    CHECK(RdcuUacPlanBehind(0x3180cUL, 0x312a5UL, 4, 40));
    CHECK(RdcuUacPlanBehind(0x312b2UL, 0x31259UL, 4, 40));
    CHECK(!RdcuUacPlanBehind(0x31924UL, 0x3190fUL, 4, 40));     /* frames skipped, not behind */
    CHECK(!RdcuUacPlanBehind(100UL, 56UL, 4, 40));               /* lag 40: at the slack */
    CHECK(RdcuUacPlanBehind(101UL, 56UL, 4, 40));                /* lag 41 */
    CHECK(!RdcuUacPlanBehind(100UL, 200UL, 4, 40));              /* ahead */
    CHECK(!RdcuUacPlanBehind(100UL, 100UL, 4, 0));               /* ends ahead of the bus */
    CHECK(RdcuUacPlanBehind(50UL, 0xFFFFFFF0UL, 4, 40));         /* across the wrap: lag 62 */
    CHECK(!RdcuUacPlanBehind(20UL, 0xFFFFFFF0UL, 4, 40));        /* across the wrap: lag 32 */
    CHECK(!RdcuUacPlanBehind(0x80000010UL, 0x00000000UL, 4, 40)); /* lag over 2^31 */
    {
        /* 32 slots of 4 ms: consecutive, no overlap, the first 8 frames ahead */
        unsigned long k, prev = RdcuUacPlanResyncFrame(1000UL, 0, RdcuUacPlanSpanFrames(4000UL));
        CHECK(prev == 1008UL);
        for (k = 1; k < 32; k++) {
            unsigned long f = RdcuUacPlanResyncFrame(1000UL, k, RdcuUacPlanSpanFrames(4000UL));
            CHECK(f - prev == 4UL);
            prev = f;
        }
    }
    {
        /* 26.13, the recorded failure (uac-uhci-stalls, leg a7u2, rec48 #2):
         * refusals alternating with successful empty capture URBs. Each
         * refusal is resynced; the empty URBs carry no audio, so the run
         * holds and the fifth resync ends the stream (it had resynced 22
         * times and captured 192 bytes). */
        UAC_RECOVERY r;
        unsigned int n, ran = 0, ended = 0;
        memset(&r, 0, sizeof(r));
        for (n = 0; n < 22 && !ended; n++) {
            CHECK(!RdcuUacPlanDataDone(&r, UAC_DATA_REFUSED, 0));
            CHECK(r.Resync);
            if (RdcuUacPlanResyncStart(&r)) { ran++; CHECK(!r.Resync); }
            else ended = 1;
            CHECK(!RdcuUacPlanDataDone(&r, UAC_DATA_EMPTY, 0));
            CHECK(!RdcuUacPlanDataDone(&r, UAC_DATA_EMPTY, 0));
            CHECK(r.LagSuspect);
        }
        CHECK(ended && ran == UAC_RESYNC_LIMIT && n == UAC_RESYNC_LIMIT + 1);
        /* with a URB that carried audio between refusals: never ends */
        memset(&r, 0, sizeof(r));
        for (n = 0, ran = 0; n < 22; n++) {
            CHECK(!RdcuUacPlanDataDone(&r, UAC_DATA_REFUSED, 0));
            if (RdcuUacPlanResyncStart(&r)) ran++;
            CHECK(!RdcuUacPlanDataDone(&r, UAC_DATA_EMPTY, 0));
            CHECK(!RdcuUacPlanDataDone(&r, UAC_DATA_AUDIO, 0));
            CHECK(!r.ResyncRun && !r.LagSuspect);
        }
        CHECK(ran == 22);
        /* the lag test: an empty URB arms it, empty URBs keep it, an empty
         * URB behind the bus begins the resync once, audio clears it */
        memset(&r, 0, sizeof(r));
        CHECK(!RdcuUacPlanDataDone(&r, UAC_DATA_EMPTY, 0));
        CHECK(r.LagSuspect && !r.Resync);
        CHECK(!RdcuUacPlanDataDone(&r, UAC_DATA_EMPTY, 0));
        CHECK(r.LagSuspect && !r.Resync);
        CHECK(RdcuUacPlanDataDone(&r, UAC_DATA_EMPTY, 1));
        CHECK(r.Resync && r.LagSuspect);
        CHECK(!RdcuUacPlanDataDone(&r, UAC_DATA_LOST, 1));   /* wanted already */
        CHECK(!RdcuUacPlanDataDone(&r, UAC_DATA_EMPTY, 1));
        CHECK(RdcuUacPlanResyncStart(&r) && !r.Resync && r.LagSuspect && r.ResyncRun == 1);
        CHECK(!RdcuUacPlanDataDone(&r, UAC_DATA_AUDIO, 0));
        CHECK(!r.LagSuspect && !r.ResyncRun && !r.Resync);
        /* lost whole, as before: arms, and behind begins the resync */
        CHECK(!RdcuUacPlanDataDone(&r, UAC_DATA_LOST, 0));
        CHECK(r.LagSuspect && !r.Resync);
        CHECK(RdcuUacPlanDataDone(&r, UAC_DATA_LOST, 1));
        CHECK(r.Resync);
        /* a refusal wants a resync without arming the lag test */
        memset(&r, 0, sizeof(r));
        CHECK(!RdcuUacPlanDataDone(&r, UAC_DATA_REFUSED, 1));
        CHECK(r.Resync && !r.LagSuspect);
        /* a stop or cancellation changes nothing */
        r.LagSuspect = 1; r.ResyncRun = 2; r.Resync = 0;
        CHECK(!RdcuUacPlanDataDone(&r, UAC_DATA_OTHER, 1));
        CHECK(r.LagSuspect == 1 && r.ResyncRun == 2 && !r.Resync);
        /* the limit, then nothing more runs */
        r.ResyncRun = UAC_RESYNC_LIMIT; r.Resync = 1;
        CHECK(!RdcuUacPlanResyncStart(&r) && r.Resync && r.ResyncRun == UAC_RESYNC_LIMIT);
    }
    {
        /* 26.13: the worker's frame request, sent and not waited for. */
        CHECK(UAC_FRAME_WAIT_MS == 100U);
        CHECK(RdcuUacPlanFrameCancel(1, 0, 0, 0));          /* a stop: at once */
        CHECK(RdcuUacPlanFrameCancel(1, 0, 1, 0));          /* the resync's too */
        CHECK(!RdcuUacPlanFrameCancel(1, 1, 0, 5000));      /* once */
        CHECK(!RdcuUacPlanFrameCancel(0, 0, 0, UAC_FRAME_WAIT_MS));
        CHECK(RdcuUacPlanFrameCancel(0, 0, 0, UAC_FRAME_WAIT_MS + 1));
        CHECK(!RdcuUacPlanFrameCancel(0, 0, 1, 60000UL));   /* the hold bounds the resync's */
        CHECK(RdcuUacPlanDataGate(0, 0, 1, 0) == UAC_GATE_SUBMIT);
        CHECK(RdcuUacPlanDataGate(0, 1, 0, 0) == UAC_GATE_SUBMIT);
        CHECK(RdcuUacPlanDataGate(1, 1, 0, 0) == UAC_GATE_FRAME);
        CHECK(RdcuUacPlanDataGate(1, 0, 0, 0) == UAC_GATE_ASK);
        CHECK(RdcuUacPlanDataGate(1, 0, 1, 0) == UAC_GATE_HOLD);
        CHECK(RdcuUacPlanDataGate(1, 0, 1, 1) == UAC_GATE_SUBMIT);
        CHECK(RdcuUacPlanResyncGate(1, 0) == UAC_RSY_RUN);
        CHECK(RdcuUacPlanResyncGate(0, 0) == UAC_RSY_ASK);
        CHECK(RdcuUacPlanResyncGate(0, 1) == UAC_RSY_WAIT);
        CHECK(!RdcuUacPlanWorkerExit(0, 0, 0));
        CHECK(!RdcuUacPlanWorkerExit(1, 1, 0));
        CHECK(!RdcuUacPlanWorkerExit(1, 0, 1));
        CHECK(RdcuUacPlanWorkerExit(1, 0, 0));
    }
    {
        /* 26.13, a frame request the stack holds during a stop or removal,
         * the worker's passes modelled as Worker() makes them (10 ms each):
         * four idle data slots while LagSuspect; the stack keeps the request
         * until pass 30; the Stop comes at pass 3. The worker cancels the
         * request in the pass the Stop comes, submits nothing (no frame came
         * before the Stop), and leaves only once the request is back. */
        unsigned int pass, k, out = 0, back = 0, cancelled = 0, stop = 0, exited = 0;
        unsigned int cancelPass = 0, asked = 0, submitted = 0;
        unsigned long sentMs = 0;
        for (pass = 0; pass < 60 && !exited; pass++) {
            unsigned long now = pass * 10UL;
            unsigned int taken = 0;
            if (out && pass == 30) { out = 0; back = 1; }
            if (back) { back = 0; taken = 1; }          /* FrameTake */
            if (pass == 3) stop = 1;
            if (out && RdcuUacPlanFrameCancel(stop, cancelled, 0, now - sentMs)) { cancelled = 1; cancelPass = pass; }
            for (k = 0; k < 4 && !stop; k++) {
                unsigned int g = RdcuUacPlanDataGate(1, taken, out, cancelled);
                if (g == UAC_GATE_ASK) { out = 1; cancelled = 0; sentMs = now; asked++; continue; }
                if (g != UAC_GATE_HOLD) submitted++;
            }
            exited = RdcuUacPlanWorkerExit(stop, 0, out || back);
        }
        CHECK(asked == 1 && cancelPass == 3 && !submitted);
        CHECK(exited && pass == 31);
        /* no Stop: past UAC_FRAME_WAIT_MS the request is cancelled and the
         * slots go without a frame while it is still out; no second one is
         * sent until it is back; then the next goes with its frame */
        out = back = cancelled = stop = asked = submitted = cancelPass = 0;
        for (pass = 0; pass < 40; pass++) {
            unsigned long now = pass * 10UL;
            unsigned int taken = 0;
            if (out && pass == 30) { out = 0; back = 1; }
            if (back) { back = 0; taken = 1; }
            if (out && RdcuUacPlanFrameCancel(stop, cancelled, 0, now - sentMs)) { cancelled = 1; cancelPass = pass; }
            for (k = 0; k < 1; k++) {
                unsigned int g = RdcuUacPlanDataGate(1, taken, out, cancelled);
                if (g == UAC_GATE_ASK) { out = 1; cancelled = 0; sentMs = now; asked++; continue; }
                if (g == UAC_GATE_SUBMIT && pass < 11) submitted = 99;   /* never before the cancel */
                if (g != UAC_GATE_HOLD) submitted++;
            }
        }
        CHECK(cancelPass == 11 && asked == 2 && submitted == 20);
    }
    {
        /* 26.13: the request completing at every point of the worker's
         * passes (before the pass's take, after it, between idle slots,
         * inline): a request back and not taken occupies the storage, so
         * none is sent over it, and every one sent is taken (its IRP
         * freed) exactly once. */
        unsigned int delay, pass, k, taken, g;
        for (delay = 0; delay < 24; delay++) {
            mPhase = mAllocs = mFrees = mClock = mBad = 0;
            for (pass = 0; pass < 8; pass++) {
                ModelTick();
                taken = ModelTake();
                ModelTick();
                for (k = 0; k < 4; k++) {
                    ModelTick();
                    if (!taken) taken = ModelTake();
                    g = RdcuUacPlanDataGate(1, taken, mPhase != 0, 0);
                    if (g == UAC_GATE_ASK) { ModelSend(delay); if (ModelTake()) taken = 1; }
                }
            }
            for (k = 0; k < 64 && mPhase; k++) { ModelTick(); (void)ModelTake(); }
            CHECK(!mBad && !mPhase && mAllocs == mFrees && mAllocs >= 1);
        }
    }
    {
        /* 26.13: the hold's deadline holds for a frame back after it. A
         * resync wanted at 0 ms; the last slot back at 990 ms, the resync's
         * request sent then; it comes back at t ms. The worker's order:
         * take, the deadline, the resync's gate (taking a request back
         * since), the deadline again before the resync runs. */
        unsigned long t, back, since = 0;
        unsigned int resyncs, fails, taken, out, rsy;
        CHECK(!RdcuUacPlanHoldExpired(1, UAC_RESYNC_WAIT_MS));
        CHECK(RdcuUacPlanHoldExpired(1, UAC_RESYNC_WAIT_MS + 1));
        CHECK(!RdcuUacPlanHoldExpired(0, 60000UL));
        {
            /* the resync's frame: aged while fresh, else read afresh; the
             * stack read it anywhere in the time out, so the first slot is
             * never behind the bus and the last slot of the largest queue
             * (32 URBs of 8 frames) inside the stack's range */
            unsigned long ahead = 0, bus, read, last;
            CHECK(UAC_FRAME_FRESH_MS == 64U);
            CHECK(RdcuUacPlanResyncAhead(1000UL, 0, &ahead) && ahead == 1000UL);
            CHECK(RdcuUacPlanResyncAhead(1000UL, 37, &ahead) && ahead == 1037UL);
            CHECK(RdcuUacPlanResyncAhead(0xFFFFFFFEUL, 5, &ahead) && ahead == 3UL);
            CHECK(RdcuUacPlanResyncAhead(1000UL, UAC_FRAME_FRESH_MS, &ahead) && ahead == 1000UL + UAC_FRAME_FRESH_MS);
            ahead = 7;
            CHECK(!RdcuUacPlanResyncAhead(1000UL, UAC_FRAME_FRESH_MS + 1, &ahead) && ahead == 7);
            CHECK(!RdcuUacPlanResyncAhead(1000UL, 990UL, &ahead));
            for (read = 0; read <= UAC_FRAME_FRESH_MS; read++) {
                /* sent at bus 5000, read read ms later, taken at 5000 + 64 */
                bus = 5000UL + UAC_FRAME_FRESH_MS;
                CHECK(RdcuUacPlanResyncAhead(5000UL + read, UAC_FRAME_FRESH_MS, &ahead));
                CHECK(ahead >= bus);                                       /* never behind */
                last = RdcuUacPlanResyncFrame(ahead, UAC_QUEUE_MAX_URBS - 1, RdcuUacPlanSpanFrames(8000UL));
                CHECK(last - bus < 1024UL);                                /* inside the range */
            }
        }
        for (back = 991; back <= 1030; back++) {
            out = 1; resyncs = fails = 0; rsy = 1;
            for (t = 990; t <= 1040 && rsy && !fails; t++) {
                /* one pass a millisecond */
                taken = out && back <= t;
                if (taken) out = 0;
                if (RdcuUacPlanHoldExpired(rsy, t - since)) { fails++; break; }
                if (RdcuUacPlanResyncGate(taken, out) != UAC_RSY_RUN) continue;
                if (RdcuUacPlanHoldExpired(rsy, t - since)) { fails++; break; }
                resyncs++; rsy = 0;
            }
            if (back <= UAC_RESYNC_WAIT_MS) CHECK(resyncs == 1 && !fails);
            else CHECK(!resyncs && fails == 1);
        }
    }

}

#include "rdcunopt.h"
RDCU_TEST_MAIN_ARGS(rdcuautdBody)
{
    FILE *f;
    unsigned int n, i, off, len, playback = 0, capture = 0, spdif = 0;
    unsigned int control, count, filtered;
    UAC_BYTE source, selection[256], numbers[8], pipes[8];
    static const UAC_BYTE wholePipes[7] = { 1, 1, 2, 1, 0, 0, 0 };
    UAC_BYTE *guard;
    SYSTEM_INFO system;
    DWORD previous;
    if (argc != 3) { printf("usage: desctest config0.bin xpconf.bin\n"); return 2; }
    f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 2; }
    n = (unsigned int)fread(original, 1, sizeof(original), f);
    CHECK(!ferror(f));
    fclose(f);
    CHECK(n == 1143);
    CHECK(Parse(original, n) == UAC_OK);
    CHECK(RdcuUacFunction(original, n, 3, &control, &count) == UAC_OK);
    CHECK(control == 3 && count == 4);
    CHECK(RdcuUacFunction(original, n, 1, &control, &count) != UAC_OK);
    CHECK(RdcuUacFunction(original, n, 4, &control, &count) != UAC_OK);
    CHECK(parsed.AltCount == 10 && parsed.Skipped == 1);
    for (i = 0; i < parsed.AltCount; i++) {
        UAC_ALT *a = &parsed.Alt[i];
        CHECK(a->Subslot == 2 || a->Subslot == 3);
        CHECK(a->Bits == a->Subslot * 8);
        if (a->Interface == 4) {
            playback++;
            CHECK(a->DataEndpoint == 1 && a->FeedbackEndpoint == 0x83);
            CHECK(a->Interval == 1 && a->FeedbackInterval == 4);
        } else if (a->Interface == 5) {
            capture++;
            CHECK(a->DataEndpoint == 0x81 && !a->FeedbackEndpoint);
            CHECK((a->Attributes & 0x30) == 0x20);
            CHECK(a->Interval == 3);
        } else if (a->Interface == 6) {
            spdif++;
            CHECK(a->Alternate != 2);
            CHECK(a->DataEndpoint == 2 && a->FeedbackEndpoint == 0x85);
        } else CHECK(0);
    }
    CHECK(playback == 6 && capture == 2 && spdif == 2);
    {
        unsigned int t[4], k;
        k = RdcuUacPlanTerminals(&parsed, 0, 1, t, 4);
        /* Every streaming terminal per direction (uac2.md section 15):
         * the X4 plays to two, 3 and the S/PDIF 17, and records from 6. */
        CHECK(k == 2 && t[0] == 3 && t[1] == 17);
        CHECK(t[0] == RdcuUacPlanTerminal(&parsed, 0, 1));
        CHECK(RdcuUacPlanTerminals(&parsed, 0, 1, t, 1) == 1 && t[0] == 3);
        CHECK(RdcuUacPlanTerminals(&parsed, 0, 1, NULL, 4) == 0);
        CHECK(RdcuUacPlanTerminals(NULL, 0, 1, t, 4) == 0);
        k = RdcuUacPlanTerminals(&parsed, 1, 1, t, 4);
        CHECK(k == 1 && t[0] == 6 && t[0] == RdcuUacPlanTerminal(&parsed, 1, 1));
        CHECK(RdcuUacPlanQuirks(0x0db0, 0x419c) == UAC_QUIRK_ENDPOINTS);
        CHECK(RdcuUacPlanQuirks(0x0db0, 0xa073) == UAC_QUIRK_ENDPOINTS);
        CHECK(RdcuUacPlanQuirks(0x0db0, 0xcc78) == UAC_QUIRK_ENDPOINTS);
        CHECK(RdcuUacPlanQuirks(0x041e, 0x3278) == 0);
        CHECK(RdcuUacPlanQuirks(0x0db0, 0x0000) == 0);
    }
    CHECK(RdcuUacClock(&parsed, 3, NULL, &source) == UAC_OK && source == 33);
    CHECK(RdcuUacClock(&parsed, 6, NULL, &source) == UAC_OK && source == 37);
    CHECK(RdcuUacClock(&parsed, 17, NULL, &source) == UAC_OK && source == 35);
    CHECK(RdcuUacClock(&parsed, 255, NULL, &source) == UAC_CLOCK_INVALID);
    /* XP USBCCGP returns this function's interfaces without the IAD.
     * Build that layout from the original captured configuration. */
    for (off = 9; off < n; off += original[off])
        if (original[off + 1] == 4 && original[off + 2] == 3) break;
    CHECK(off < n);
    filtered = 9 + n - off;
    memcpy(mutated, original, 9);
    memcpy(mutated + 9, original + off, n - off);
    mutated[2] = (UAC_BYTE)filtered; mutated[3] = (UAC_BYTE)(filtered >> 8);
    mutated[4] = 4;
    CHECK(filtered == 1044);
    CHECK(RdcuUacFunction(mutated, filtered, 3, &control, &count) == UAC_OK);
    CHECK(control == 3 && count == 4);
    CHECK(Parse(mutated, filtered) == UAC_OK && parsed.AltCount == 10);
    CHECK(RdcuUacFunction(mutated, filtered, 4, &control, &count) != UAC_OK);
    f = fopen(argv[2], "rb");
    if (!f) { perror(argv[2]); return 2; }
    CHECK(fread(captured, 1, sizeof(captured), f) == filtered);
    CHECK(!ferror(f)); fclose(f);
    CHECK(memcmp(captured, mutated, filtered) == 0);
    CHECK(RdcuUacFunction(captured, filtered, 3, &control, &count) == UAC_OK);
    CHECK(RdcuUacParse(captured, filtered, control, 3, count, &parsed) == UAC_OK);
    /* Whole device (98 SE under NUSB: no split, no MI number). */
    CHECK(RdcuUacWholeFirst(original, n, &control) == UAC_OK && control == 3);
    CHECK(RdcuUacWholeFirst(captured, filtered, &control) == UAC_OK && control == 3);
    CHECK(RdcuUacAltZero(original, n, numbers, pipes, 8, &count) == UAC_OK && count == 7);
    for (i = 0; i < 7; i++) CHECK(numbers[i] == i && pipes[i] == wholePipes[i]);
    CHECK(RdcuUacAltZero(original, n, numbers, pipes, 6, &count) != UAC_OK);
    CHECK(RdcuUacAltZero(captured, filtered, numbers, pipes, 8, &count) == UAC_OK && count == 4);
    for (i = 0; i < 4; i++) CHECK(numbers[i] == 3 + i && pipes[i] == wholePipes[3 + i]);
    memcpy(mutated, original, n);
    mutated[4] = 6; /* bNumInterfaces disagrees with the interfaces */
    CHECK(RdcuUacAltZero(mutated, n, numbers, pipes, 8, &count) != UAC_OK);
    for (off = 9; off < n; off += original[off])
        if (original[off + 1] == 4 && original[off + 2] == 5 && original[off + 3] == 1) break;
    CHECK(off < n);
    memcpy(mutated, original, n);
    mutated[off + 3] = 0; /* a second alternate 0 of interface 5 */
    CHECK(RdcuUacAltZero(mutated, n, numbers, pipes, 8, &count) != UAC_OK);
    for (off = 9; off < n; off += original[off])
        if (original[off + 1] == 11 && original[off + 4] == 1) break;
    CHECK(off < n);
    memcpy(mutated, original, n);
    mutated[off + 4] = 0xfe; /* no audio IAD: the AC interface anchors */
    CHECK(RdcuUacWholeFirst(mutated, n, &control) == UAC_OK && control == 3);
    for (off = 9; off < n; off += original[off])
        if (original[off + 1] == 4 && original[off + 2] == 3 && !original[off + 3]) break;
    CHECK(off < n);
    mutated[off + 6] = 2; /* nor an AudioControl interface */
    CHECK(RdcuUacWholeFirst(mutated, n, &control) == UAC_NO_AUDIO);
    CheckControlStructure(original, n);
    CheckControlStructure(captured, filtered);
    /* Planning over the X4 (rdcuaupl.c). */
    {
        UAC_FORMAT formats[UAC_PLAN_FORMATS];
        UAC_CLOCK_PATH path;
        unsigned int index, k, t3 = 0, t17 = 0;
        CHECK(Parse(original, n) == UAC_OK);
        CHECK(RdcuUacPlanTerminal(&parsed, 0, 1) == 3 && RdcuUacPlanTerminal(&parsed, 1, 1) == 6);
        CHECK(RdcuUacPlanPick(&parsed, 0, 3, 2, 2, 16, UAC_PLAN_ANY_CONFIG, 48000, 1, &index) == UAC_OK);
        CHECK(parsed.Alt[index].Interface == 4 && parsed.Alt[index].Alternate == 1);
        CHECK(RdcuUacPlanPick(&parsed, 0, 3, 6, 2, 16, UAC_PLAN_ANY_CONFIG, 48000, 1, &index) == UAC_OK);
        CHECK(parsed.Alt[index].Interface == 4 && parsed.Alt[index].Alternate == 2);
        CHECK(RdcuUacPlanPick(&parsed, 0, 3, 2, 4, 24, UAC_PLAN_ANY_CONFIG, 96000, 1, &index) == UAC_NO_AUDIO); /* subslot must match */
        CHECK(RdcuUacPlanPick(&parsed, 0, 3, 2, 3, 24, UAC_PLAN_ANY_CONFIG, 96000, 1, &index) == UAC_OK);
        CHECK(parsed.Alt[index].Interface == 4 && parsed.Alt[index].Alternate == 4);
        /* Any terminal: the smallest endpoint, the first of equals (IF4,
         * not the S/PDIF IF6 alt 1; IF6 alt 2 is the skipped non-PCM one). */
        CHECK(RdcuUacPlanPick(&parsed, 0, 0, 2, 2, 16, UAC_PLAN_ANY_CONFIG, 48000, 1, &index) == UAC_OK);
        CHECK(parsed.Alt[index].Interface == 4 && parsed.Alt[index].Alternate == 1);
        CHECK(RdcuUacPlanPick(&parsed, 0, 17, 2, 2, 16, UAC_PLAN_ANY_CONFIG, 48000, 1, &index) == UAC_OK);
        CHECK(parsed.Alt[index].Interface == 6 && parsed.Alt[index].Alternate == 1);
        /* 112 bytes cannot carry 192 kHz 8-channel... nor stereo 24-bit at
         * 384 kHz (49 frames * 6 = 294 > 168). */
        CHECK(RdcuUacPlanPick(&parsed, 0, 3, 2, 3, 24, UAC_PLAN_ANY_CONFIG, 384000, 1, &index) == UAC_NO_AUDIO);
        CHECK(RdcuUacPlanPick(&parsed, 1, 6, 2, 2, 16, UAC_PLAN_ANY_CONFIG, 48000, 1, &index) == UAC_OK);
        CHECK(parsed.Alt[index].Interface == 5 && parsed.Alt[index].Alternate == 1);
        CHECK(RdcuUacPlanPick(&parsed, 1, 6, 8, 2, 16, UAC_PLAN_ANY_CONFIG, 48000, 1, &index) == UAC_NO_AUDIO);
        CHECK(RdcuUacPlanPick(&parsed, 0, 3, 2, 2, 16, UAC_PLAN_ANY_CONFIG, 8000000, 1, &index) == UAC_NO_AUDIO);
        /* Full Speed: capture's bInterval 3 is not a Full Speed interval. */
        CHECK(RdcuUacPlanTerminal(&parsed, 1, 0) == 0);
        CHECK(RdcuUacPlanFormats(&parsed, 0, 1, formats, UAC_PLAN_FORMATS) == 8);
        for (k = 0; k < 8; k++) { if (formats[k].Terminal == 3) t3++; if (formats[k].Terminal == 17) t17++; }
        CHECK(t3 == 6 && t17 == 2);
        CHECK(formats[0].Channels == 2 && formats[0].Subslot == 2 && formats[0].Bits == 16);
        CHECK(RdcuUacPlanFormats(&parsed, 1, 1, formats, UAC_PLAN_FORMATS) == 2);
        CHECK(RdcuUacPlanFormats(&parsed, 0, 1, formats, 2) == 2);
        CHECK(RdcuUacPlanPacketBytes(48000, 1, 1, 4, 1) == 28);
        CHECK(RdcuUacPlanPacketBytes(44100, 1, 1, 4, 1) == 28);
        CHECK(RdcuUacPlanPacketBytes(48000, 0, 1, 4, 1) == 196);
        CHECK(RdcuUacPlanPacketBytes(48000, 0, 1, 4, 0) == 192); /* synchronous: exact */
        CHECK(RdcuUacPlanPacketBytes(192000, 1, 1, 32, 1) == 800);
        CHECK(RdcuUacPlanPacketBytes(48000, 1, 4, 4, 1) == 196);
        CHECK(RdcuUacPlanPacketBytes(48000, 0, 2, 4, 1) == 0);
        CHECK(RdcuUacPlanPacketBytes(7999, 1, 1, 4, 1) == 0);
        CHECK(RdcuUacPlanCapacity(0x1400) == 3072 && RdcuUacPlanCapacity(112) == 112);
        CHECK(RdcuUacPlanChannelMask(0x3, 2) == 0x3 && RdcuUacPlanChannelMask(0x63f, 8) == 0x63f);
        CHECK(RdcuUacPlanChannelMask(0x3f, 8) == 0x3f && RdcuUacPlanChannelMask(0x40000 | 3, 3) == 3);
        CHECK(RdcuUacPlanChannelMask(0x4, 1) == 0x4 && RdcuUacPlanChannelMask(0x7, 2) == 0);
        CHECK(RdcuUacPlanChannelMask(0x80000003U, 2) == 0 && RdcuUacPlanChannelMask(0, 2) == 0);
        /* An alternate of another layout is not picked. */
        CHECK(RdcuUacPlanPick(&parsed, 0, 3, 2, 2, 16, parsed.Alt[0].ChannelConfig ^ 0x30, 48000, 1, &index) == UAC_NO_AUDIO);
        CHECK(RdcuUacClockPath(&parsed, 3, NULL, &path) == UAC_OK && path.Source == 33);
        CHECK(path.Count == 1 && path.Kind[0] == 11 && path.Pin[0] == 1);
    }
    /* Every truncation must fail without crossing the supplied boundary. */
    GetSystemInfo(&system);
    CHECK(n < system.dwPageSize);
    guard = (UAC_BYTE *)VirtualAlloc(NULL, 2 * system.dwPageSize,
                                    MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    CHECK(guard != NULL);
    CHECK(VirtualProtect(guard + system.dwPageSize, system.dwPageSize,
                         PAGE_NOACCESS, &previous) != 0);
    for (i = 0; i < n; i++) {
        UAC_BYTE *input = guard + system.dwPageSize - i;
        memcpy(input, original, i);
        CHECK(Parse(input, i) != UAC_OK);
        CHECK(RdcuUacFunction(input, i, 3, &control, &count) != UAC_OK);
        CHECK(RdcuUacWholeFirst(input, i, &control) != UAC_OK);
        CHECK(RdcuUacAltZero(input, i, numbers, pipes, 8, &count) != UAC_OK);
    }
    CHECK(VirtualFree(guard, 0, MEM_RELEASE) != 0);
    for (off = 9; off < n; off += len) {
        len = original[off];
        memcpy(mutated, original, n);
        mutated[off] = 0;
        CHECK(Parse(mutated, n) != UAC_OK);
        mutated[off] = 1;
        CHECK(Parse(mutated, n) != UAC_OK);
    }
    CHECK(RdcuUacParse(NULL, n, 3, 3, 4, &parsed) != UAC_OK);
    CHECK(RdcuUacParse(original, n, 3, 0, 7, &parsed) != UAC_OK);
    CHECK(RdcuUacParse(original, n, 3, 3, 0, &parsed) != UAC_OK);
    CHECK(RdcuUacParse(original, n, 3, 3, 256, &parsed) != UAC_OK);
    CHECK(Parse(original, n) == UAC_OK);
    off = parsed.Entity[34];
    memcpy(mutated, original, n);
    mutated[off + 5] = 34; /* selector points to itself */
    CHECK(Parse(mutated, n) == UAC_OK);
    CHECK(RdcuUacClock(&parsed, 3, NULL, &source) == UAC_CLOCK_INVALID);
    memcpy(mutated, original, n);
    mutated[off + 5] = 255;
    CHECK(Parse(mutated, n) == UAC_OK);
    CHECK(RdcuUacClock(&parsed, 3, NULL, &source) == UAC_CLOCK_INVALID);
    /* Turn the 1-input selector into a 2-input descriptor using its iClock
     * byte and a following byte, keeping descriptor framing intact. */
    memcpy(mutated, original, n);
    mutated[off + 4] = 2; /* descriptor too short: fail before indexing */
    CHECK(Parse(mutated, n) != UAC_OK);
    memset(selection, 0, sizeof(selection));
    CHECK(Parse(original, n) == UAC_OK);
    CHECK(RdcuUacClock(&parsed, 3, selection, &source) == UAC_OK && source == 33);
    /* Single-byte mutations exercise the same pure C parser as the driver.
     * Safety smoke, not an assertion that every mutation is invalid. */
    for (i = 0; i < n; i++) {
        memcpy(mutated, original, n);
        mutated[i] ^= 0xff;
        if (Parse(mutated, n) == UAC_OK) {
            unsigned int j;
            CHECK(parsed.AltCount <= UAC_MAX_ALTS);
            for (j = 0; j < parsed.AltCount; j++)
                (void)RdcuUacClock(&parsed, parsed.Alt[j].Terminal, NULL, &source);
        }
    }
    QueueTests();
    LostTests();
    printf("PASS %u assertions, %u byte mutations; X4 PCM/feedback/clocks\n", checks, n);
    return 0;
}
