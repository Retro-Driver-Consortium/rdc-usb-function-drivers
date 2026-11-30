/* rdcuaubc.c - the clock vectors on usb-wdm-free's clock walk as it arrived
 * (design record 0017, sections 3.3, 3.8 and 5; roadmap task 7.6): the walk,
 * the claims and the set sequence of src/test/audio/common/uacusb.c, its own
 * lines unchanged, run on the fake device of rdcuauvx.h, with the vectors of
 * defects 1, 3, 4 and 8 from the WINUSB 1.4-pre readings in record 0017.
 * rdcuauvt.c runs the vectors on the merged core's clock module. What the
 * walk does is stated here, so each check passes on the file as it stands.
 *
 * scripts/test-audio.ps1 writes the walk's lines into rdcuaucl.c, the file
 * held to its SHA-256, each range under a #line of the file's own numbering;
 * rdcuaubk.h is what they need of the kernel.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include "rdcuaubk.h"
#include "rdcuaucl.c"

static UAC_DESC D;
static UAC_DEV Dev;
static UAC_USB S;
static unsigned int Locks;

static NTSTATUS LockDev(UAC_DEV *d)
{
    (void)d;
    Locks++;
    return STATUS_SUCCESS;
}

/* A class request to the fake device: a stall fails the URB, nothing moved. */
static NTSTATUS EntityRequest(UAC_DEV *d, UCHAR entity, int input, UCHAR request,
                              UCHAR selector, UCHAR channel, PVOID bytes, ULONG *length)
{
    int r;
    (void)d;
    r = VxRequest(entity, input, request, selector, channel, (unsigned char *)bytes, *length);
    if (r < 0) { *length = 0; return STATUS_UNSUCCESSFUL; }
    *length = (ULONG)r;
    return STATUS_SUCCESS;
}

static void Clocked(const VXL *l)
{
    unsigned int control, count;
    VxMultiplier = l->Clock == 2;
    Vx2(l);
    VX(UacFunction(VxB, VxN, 0, &control, &count) == UAC_OK &&
       UacParse(VxB, VxN, control, 0, count, &D) == UAC_OK);
    memset(&Dev, 0, sizeof(Dev));
    Dev.Desc = D;
}

static NTSTATUS Rates(UAC_BYTE terminal, ULONG *rates, ULONG *n)
{
    return UacUsbRates(&Dev, terminal, rates, 32, n);
}

/* A stream's clock set as UacUsbStart sets it: SetClock with the stream's
 * terminal and rate; the path held while ClockHeld. */
static NTSTATUS Set(UAC_USB *s, UAC_BYTE terminal, ULONG rate)
{
    memset(s, 0, sizeof(*s));
    s->Dev = &Dev; s->Alt.Terminal = terminal; s->Rate = rate;
    return SetClock(s);
}

static void Release(UAC_USB *s)
{
    if (s->ClockHeld) { ReleasePath(&Dev, &s->Path, s->Rate); s->ClockHeld = FALSE; }
}

static unsigned int Users(void)
{
    unsigned int i, u = 0;
    for (i = 0; i < CLAIMS; i++) u += Dev.Claim[i].Users;
    return u;
}

static void Run(void)
{
    static const unsigned int hostile[6] = { 1, 2, 0x7fffffffU, 0x80000000U, 0xfffffffeU, 0xffffffffU };
    VXL l = VxPlain();
    UAC_USB q;
    ULONG rates[32], n;
    unsigned int i, j, k, seen, most = 0;

    VxDevice(); Clocked(&l);
    VX(Rates(1, rates, &n) == STATUS_SUCCESS && n == 2 && rates[0] == 44100 && rates[1] == 48000);
    VX(Set(&S, 1, 44100) == STATUS_SUCCESS && Fd.Cur[40] == 44100 && S.Path.Source == 40 && S.Path.Count == 0);
    Release(&S);
    VX(Users() == 0);
    VX(Set(&S, 1, 96000) == STATUS_NOT_SUPPORTED && !S.ClockHeld);
    VX(Set(&S, 9, 48000) == STATUS_DEVICE_CONFIGURATION_ERROR);

    /* Defect 1: the endless range, and every triple of extreme values: each
     * ends, within four requests, with no rate outside 8 to 384 kHz. */
    for (i = 0; i < 6; i++) for (j = 0; j < 6; j++) for (k = 0; k < 6; k++) {
        VxDevice(); Clocked(&l);
        Fd.Ranges[40] = 1; Fd.R[0][0][0] = hostile[i]; Fd.R[0][0][1] = hostile[j]; Fd.R[0][0][2] = hostile[k];
        n = 0;
        (void)Rates(1, rates, &n);
        if (Fd.Requests > most) most = Fd.Requests;
        VX(Fd.Requests <= 4 && n <= 32);
        for (seen = 0; seen < n; seen++) VX(rates[seen] >= 8000 && rates[seen] <= 384000);
        if (hostile[j] < hostile[i] || (i == j ? hostile[k] != 0 : 0)) VX(n == 0);
    }
    printf("   defect 1: 216 ranges, at most %u requests a walk\n", most);
    VxDevice(); Clocked(&l);
    Fd.Ranges[40] = 1; Fd.R[0][0][0] = 1; Fd.R[0][0][1] = 0xffffffffU; Fd.R[0][0][2] = 0x80000000U;
    VX(Rates(1, rates, &n) == STATUS_NOT_SUPPORTED && n == 0 && Fd.Requests == 4);
    /* A step wider than the span, from below 8 kHz: no rate. */
    VxDevice(); Clocked(&l);
    Fd.Ranges[40] = 1; Fd.R[0][0][0] = 1; Fd.R[0][0][1] = 0xffffffffU; Fd.R[0][0][2] = 0xffffffffU;
    VX(Rates(1, rates, &n) == STATUS_NOT_SUPPORTED && n == 0);
    Fd.R[0][0][0] = 7000; Fd.R[0][0][1] = 100000; Fd.R[0][0][2] = 41000;
    VX(Rates(1, rates, &n) == STATUS_SUCCESS && n == 2 && rates[0] == 48000 && rates[1] == 89000);

    /* Defect 3: the multiplier is read and only 1/1 is used; a source that
     * cannot be set is used at its own rate alone. */
    l = VxPlain(); l.Clock = 2; VxDevice(); Clocked(&l);
    VX(Set(&S, 1, 48000) == STATUS_SUCCESS && Fd.MulRequests == 2 && S.Path.Count == 1 && S.Path.Kind[0] == 12);
    Release(&S);
    Fd.Num[42] = 2;
    VX(Rates(1, rates, &n) == STATUS_NOT_SUPPORTED && n == 0);
    VX(Set(&S, 1, 48000) == STATUS_NOT_SUPPORTED && !S.ClockHeld);
    Fd.Num[42] = Fd.Den[42] = 0;
    VX(Set(&S, 1, 48000) == STATUS_NOT_SUPPORTED);
    l = VxPlain(); l.ReadOnly = 1; VxDevice(); Clocked(&l);
    Fd.Cur[40] = 44100;
    VX(Set(&S, 1, 48000) == STATUS_NOT_SUPPORTED && Fd.Sets == 0);
    VX(Set(&S, 1, 44100) == STATUS_SUCCESS && Fd.Sets == 0);
    Release(&S);

    /* Defect 4: two streams, one clock: the second at another rate refused,
     * the clock not moved; told as no path (STATUS_NOT_SUPPORTED, the walk's
     * PathFree), not as busy (the core tells the two apart). */
    l = VxPlain(); l.Capture = 1; VxDevice(); Clocked(&l);
    VX(Set(&S, 1, 48000) == STATUS_SUCCESS);
    VX(Set(&q, 22, 44100) == STATUS_NOT_SUPPORTED && Fd.Cur[40] == 48000 && !q.ClockHeld);
    VX(Set(&q, 22, 48000) == STATUS_SUCCESS);
    Release(&S);
    VX(Set(&S, 1, 44100) == STATUS_NOT_SUPPORTED && Fd.Cur[40] == 48000);
    Release(&q);
    VX(Set(&S, 1, 44100) == STATUS_SUCCESS && Fd.Cur[40] == 44100);
    Release(&S);
    VX(Users() == 0);
    /* A selector with a source each: the second stream at another rate
     * would move the selector; alone it takes the other source. */
    l = VxPlain(); l.Capture = 1; l.Clock = 3; VxDevice(); Clocked(&l);
    Fd.Ranges[40] = 1; Fd.R[0][0][0] = Fd.R[0][0][1] = 44100;
    Fd.Ranges[41] = 1; Fd.R[1][0][0] = Fd.R[1][0][1] = 48000;
    VX(Set(&S, 1, 48000) == STATUS_SUCCESS && S.Path.Source == 41 && Fd.Cur[42] == 2);
    VX(Set(&q, 22, 44100) == STATUS_NOT_SUPPORTED && Fd.Cur[42] == 2);
    Release(&S);
    VX(Set(&q, 22, 44100) == STATUS_SUCCESS && q.Path.Source == 40 && Fd.Cur[42] == 1);
    Release(&q);

    /* Defect 8: nine subranges, all used; forty, more than its 32: the
     * source refused. */
    l = VxPlain(); VxDevice(); Clocked(&l);
    Fd.Ranges[40] = 9;
    for (i = 0; i < 9; i++) Fd.R[0][i][0] = Fd.R[0][i][1] = 8000 * (i + 1);
    VX(Set(&S, 1, 72000) == STATUS_SUCCESS && Fd.Cur[40] == 72000);
    Release(&S);
    VX(Rates(1, rates, &n) == STATUS_SUCCESS && n == 9 && rates[8] == 72000);
    Fd.Ranges[40] = 32;
    for (i = 0; i < 32; i++) Fd.R[0][i][0] = Fd.R[0][i][1] = 8000 + 1000 * i;
    VX(Rates(1, rates, &n) == STATUS_SUCCESS && n == 32 && rates[31] == 39000);
    Fd.Ranges[40] = 40;
    for (i = 0; i < 40; i++) Fd.R[0][i][0] = Fd.R[0][i][1] = 8000 + 1000 * i;
    VX(Rates(1, rates, &n) == STATUS_NOT_SUPPORTED && n == 0);
    VX(Set(&S, 1, 8000) == STATUS_NOT_SUPPORTED && Fd.Sets == 1);

    /* Beside the defects: a source that refuses RANGE is not used, whatever
     * its CUR (question 385 changes it in the core). */
    VxDevice(); Clocked(&l);
    Fd.Ranges[40] = 0; Fd.Cur[40] = 96000;
    VX(Rates(1, rates, &n) == STATUS_NOT_SUPPORTED && n == 0);
    VX(Set(&S, 1, 96000) == STATUS_NOT_SUPPORTED);
    /* A loop through a selector ends. */
    l = VxPlain(); l.Clock = 4; VxDevice(); Clocked(&l);
    VX(Rates(1, rates, &n) == STATUS_NOT_SUPPORTED && Fd.Requests <= 2);
    VX(Locks > 0);
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_ARGS(rdcuaubcBody)
{
    if (argc != 2) { printf("usage: rdcuaubc <tests/host/captured>\n"); return 2; }
    VxDir = argv[1];
    Run();
    if (VxFailed) { printf("FAIL rdcuaubc: %u of %u checks\n", VxFailed, VxChecks); return 1; }
    printf("PASS rdcuaubc: %u checks\n", VxChecks);
    return 0;
}
