/* rdcuaubt.c - the audio vectors on usb-wdm-free's shared files as they
 * arrived (src/test/audio/common and src/test/audio/uac1; design record 0017,
 * section 5; roadmap task 7.6): what each does is stated here, so a row of
 * the record's section 3 is settled by a result. Built twice, as that code
 * is: for USB Audio 2.0, and with UAC_V1 for 1.0. rdcuauvt.c runs the same
 * vectors on the merged core.
 *
 * The clock walk and its claims are in uacusb.c, a kernel file, which this
 * program does not build: the clock vectors (the defects 1, 3, 4 and 8 of
 * section 3.8) are run on its lines by rdcuaubc.c, and on the merged core,
 * whose clock module is cut from it, by rdcuauvt.c.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include "uacdesc.h"
#include "uacplan.h"
#include "uacrate.h"
#include "uacvol.h"
#ifdef UAC_V1
#include "uac1desc.h"
#endif
#include "rdcuauvx.h"

static UAC_DESC D;
static unsigned char Cap[4096];

#ifdef UAC_V1

static UAC1_DESC D1;

static int Parse1(const unsigned char *b, unsigned int n, unsigned int control, int high)
{
    if (Uac1Parse(b, n, control, high, &D1) != UAC1_OK) return 0;
    return Uac1Model(&D1, high, &D) == UAC1_OK;
}

static void Run(void)
{
    unsigned int n, i;
    n = VxHex("play2-config0", Cap, sizeof(Cap));
    VX(n == 273 && Parse1(Cap, n, 0, 0) && D.AltCount == 2);
    for (i = 0; i < D.AltCount; i++)
        if (!(D.Alt[i].DataEndpoint & 0x80)) VX(D.Alt[i].FeedbackMaxPacket == 3 && D.Alt[i].RateCount == 2);
    n = VxHex("brio100-config0", Cap, sizeof(Cap));
    VX(n == 2453 && Parse1(Cap, n, 2, 1) && D.AltCount == 3);
    /* The synchronous playback endpoint beside a second isochronous IN one:
     * the alternate is left out, and with it the function. */
    Vx1(0x05, 0x82, 0x82);
    VX(Parse1(VxB, VxN, 0, 0) && D.AltCount == 1 && D.Alt[0].FeedbackEndpoint == 0x82);
    Vx1(0x0d, 0, 0x82);
    VX(!Parse1(VxB, VxN, 0, 0));
    Vx1(0x0d, 0, 0);
    VX(Parse1(VxB, VxN, 0, 0) && D.Alt[0].FeedbackEndpoint == 0 && UacPlanSync(&D.Alt[0]) == 3);
    for (i = 0; i < VxN; i++) VX(Uac1Parse(VxB, i, 0, 0, &D1) != UAC1_OK);
    /* A wrong total in the AC header refuses the function (question 355
     * changes it). */
    Vx1(0x0d, 0, 0); VxB[9 + 9 + 5] ^= 1;
    VX(!Parse1(VxB, VxN, 0, 0));
}

#else

static int Parse2(const unsigned char *b, unsigned int n, unsigned int first)
{
    unsigned int control, count;
    int rc = UacFunction(b, n, first, &control, &count);
    return rc != UAC_OK ? rc : UacParse(b, n, control, first, count, &D);
}

static void Run(void)
{
    static const unsigned int rates[5] = { 44100, 48000, 88200, 96000, 192000 };
    unsigned int n, i, k, t[8], index, frames;
    unsigned char fb[4], source;
    VXL l = VxPlain();
    UAC_RATE r;
    n = VxHex("sbx4-config0", Cap, sizeof(Cap));
    VX(Parse2(Cap, n, 3) == UAC_OK && D.AltCount == 10 && D.Skipped == 1);
    VX(UacPlanTerminals(&D, 0, 1, t, 8) == 2 && t[0] == 3 && t[1] == 17);
    n = VxHex("sbx4-xpconf", Cap, sizeof(Cap));
    VX(Parse2(Cap, n, 3) == UAC_OK && D.AltCount == 10);
    n = VxHex("alc4080-config0", Cap, sizeof(Cap));
    i = 256;
    VX(UacWholeFirst(Cap, n, &i) == UAC_OK && Parse2(Cap, n, i) == UAC_OK);
    k = UacPlanTerminals(&D, 0, 1, t, 8);
    printf("   alc4080: %u alternates, %u left out, %u playback and %u capture terminals\n", D.AltCount, D.Skipped, k,
           UacPlanTerminals(&D, 1, 1, t, 8));
    VX(D.AltCount > 32 && k >= 3);              /* every alternate kept, each output its own terminal */

    Vx2(&l);
    VX(Parse2(VxB, VxN, 0) == UAC_OK && D.AltCount == 1 && D.Alt[0].FeedbackEndpoint == 0x81);
    for (i = 0; i < VxN; i++) VX(UacParse(VxB, i, 0, 0, 2, &D) != UAC_OK);
    /* A wrong header total refuses the function (question 355 changes it). */
    l.TotalDelta = 5; Vx2(&l);
    VX(Parse2(VxB, VxN, 0) == UAC_BAD_DESCRIPTOR);
    /* A malformed alternate beside a sound one: the function is refused
     * (question 355 changes it). */
    l = VxPlain(); l.BadAlt = 1; Vx2(&l);
    VX(Parse2(VxB, VxN, 0) == UAC_BAD_DESCRIPTOR);
    /* A second IN data endpoint is never feedback: the alternate is left out. */
    l = VxPlain(); l.Attr = 0x0d; l.Extra = 2; Vx2(&l);
    VX(Parse2(VxB, VxN, 0) == UAC_NO_AUDIO && D.Skipped == 1);
    /* A-law of USB Audio 2.0: left out. */
    l = VxPlain(); l.Formats = 8; l.Subslot = 1; l.Bits = 8; Vx2(&l);
    VX(Parse2(VxB, VxN, 0) == UAC_NO_AUDIO);
    /* A clock loop: the walk ends. */
    l = VxPlain(); l.Clock = 4; Vx2(&l);
    VX(Parse2(VxB, VxN, 0) == UAC_OK && UacClock(&D, 1, 0, &source) == UAC_CLOCK_INVALID);
    /* Defect 2's layout: the alternate that fits is taken. */
    l = VxPlain(); l.Packet = 36; l.Packet2 = 112; Vx2(&l);
    VX(Parse2(VxB, VxN, 0) == UAC_OK);
    VX(UacPlanPick(&D, 0, 1, 2, 2, 16, UAC_PLAN_ANY_CONFIG, 96000, 1, &index) == UAC_OK && D.Alt[index].Alternate == 2);
    VX(UacPlanPick(&D, 0, 1, 2, 2, 16, UAC_PLAN_ANY_CONFIG, 48000, 1, &index) == UAC_OK && D.Alt[index].Alternate == 1);
    /* Defect 6's layout: a terminal each. */
    l = VxPlain(); l.Outs = 2; Vx2(&l);
    VX(Parse2(VxB, VxN, 0) == UAC_OK && UacPlanTerminals(&D, 0, 1, t, 8) == 2 && t[0] == 1 && t[1] == 11);
    VX(UacVolJack(&D, 0, 1) == 0x0301 && UacVolJack(&D, 0, 11) == 0x0602);
    /* Implicit feedback: not run, the alternate is not offered. */
    l = VxPlain(); l.Extra = 0; l.Capture = 1; l.CapAttr = 0x25; Vx2(&l);
    VX(Parse2(VxB, VxN, 0) == UAC_OK && UacPlanTerminals(&D, 0, 1, t, 8) == 0);
    /* The cadence over 10 s is exact; feedback by the specification's forms. */
    for (i = 0; i < 5; i++) {
        VX(UacRateInitialize(&r, rates[i], 1, 1, 4, 112));
        for (k = 0, frames = 0; k < 80000; k++) frames += UacRateNextBytes(&r) / 4;
        VX(frames == rates[i] * 10);
        VX(UacRateInitialize(&r, rates[i], 0, 1, 4, 1020));
        for (k = 0, frames = 0; k < 10000; k++) frames += UacRateNextBytes(&r) / 4;
        VX(frames == rates[i] * 10);
    }
    VX(UacRateInitialize(&r, 48000, 1, 1, 4, 112));
    Vx32(fb, 6U << 14);
    VX(!UacRateFeedback(&r, fb, 4) && !r.FeedbackActive);       /* 10.14 at high speed: refused */
    Vx32(fb, 6U << 16);
    VX(UacRateFeedback(&r, fb, 4) && r.FeedbackStep == 6U << 16 && !UacRateFeedback(&r, fb, 3));
    Vx32(fb, (6U << 16) + (6U << 14));
    VX(!UacRateFeedback(&r, fb, 4) && r.FeedbackStep == 6U << 16);      /* a quarter above: refused */
    VX(UacRateFeedbackPacket(&r, fb, 4, 0, 0, 4) == UAC_FEEDBACK_KEEPALIVE);
}

#endif

#include "rdcunopt.h"
RDCU_TEST_MAIN_ARGS(rdcuaubtBody)
{
    if (argc != 2) { printf("usage: rdcuaubt <tests/host/captured>\n"); return 2; }
    VxDir = argv[1];
    Run();
    if (VxFailed) { printf("FAIL rdcuaubt: %u of %u checks\n", VxFailed, VxChecks); return 1; }
    printf("PASS rdcuaubt: %u checks\n", VxChecks);
    return 0;
}
