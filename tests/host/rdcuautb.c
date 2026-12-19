/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Record 0105's DOS audio bridge on the audio class and fake lower edge.
 */
#include <stdio.h>
#include <string.h>
#include "rdcuclfb.h"
#include "rdcuaubr.h"
#include "rdcuautj.h"

static RDCUCL_HOST Host;
static RDCUCL_INST *Inst;
static RDCU_AUBR Br;
static int Checks, Failures, Version;
static ULONG Clock, Rate, Rates[3], AdmitCalls, RateSets;
static int Volume[2], Source, Refuse;
static UCHAR Config[512];
static struct {
    struct winring Header;
    UCHAR Data[4096];
} Rings[2];

#define CHECK(c) do { Checks++; if (!(c)) { Failures++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static u32 Now(void) { return Clock; }
static struct winring *Ring(u32 at) { return at > 0 && at <= 2 ? &Rings[at - 1].Header : NULL; }
static const struct aehost AHost = { Now, Ring, NULL, 70, 70, 25, 25, 1, 0, NULL, NULL, NULL };

static void Put(UCHAR *p, ULONG value, ULONG count)
{
    while (count-- != 0) {
        *p++ = (UCHAR)value;
        value >>= 8;
    }
}

/* Audio 1.0 endpoint frequency and mixer controls, and Audio 2.0 clock
   source 30 (the class-table fixtures name the descriptors). */
static RDCUCL_STATUS Answer(const UCHAR *q, PVOID buffer, ULONG want, ULONG *got)
{
    UCHAR *b = (UCHAR *)buffer;
    ULONG i, n;
    int in = (q[0] & 0x80) != 0;
    int value;
    UCHAR range[38];

    *got = want;
    if (Version == 1 && q[5] == 32) {
        if (in)
            b[0] = (UCHAR)Source;
        else
            Source = b[0];
        return RDCUCL_OK;
    }
    if (Version == 1 && (q[5] == 16 || q[5] == 31)) {
        i = q[5] == 31;
        if (in) {
            value = q[3] == 1 ? 0 : Volume[i];
            if (q[1] == 0x82)
                value = -60 * 256;
            if (q[1] == 0x83)
                value = 0;
            if (q[1] == 0x84)
                value = 128;
            Put(b, (ULONG)(LONG)value, want);
        } else if (q[3] == 2) {
            Volume[i] = (SHORT)(b[0] | b[1] << 8);
        }
        return RDCUCL_OK;
    }
    if (Version == 1 && (q[0] & 0x7F) == 0x22 && want == 3) {
        if (in)
            Put(b, Rate, 3);
        else {
            CHECK(FakeLe.Dev.Alt[1] == 1);
            Rate = b[0] | (ULONG)b[1] << 8 | (ULONG)b[2] << 16;
            RateSets++;
        }
        return RDCUCL_OK;
    }
    if (Version == 2 && q[5] == 30) {
        if (in && q[3] == 2) {
            b[0] = 1;
        } else if (in && q[1] == 2) {
            Put(range, 3, 2);
            for (i = 0; i < 3; i++) {
                Put(range + 2 + 12 * i, Rates[i], 4);
                Put(range + 6 + 12 * i, Rates[i], 4);
                Put(range + 10 + 12 * i, 0, 4);
            }
            n = want < sizeof(range) ? want : sizeof(range);
            memcpy(b, range, n);
            *got = n;
        } else if (in) {
            Put(b, Rate, 4);
        } else {
            Rate = b[0] | (ULONG)b[1] << 8 | (ULONG)b[2] << 16 | (ULONG)b[3] << 24;
            RateSets++;
        }
        return RDCUCL_OK;
    }
    *got = 0;
    return RDCUCL_E_STALL;
}

static RDCUCL_STATUS Admit(PVOID context, ULONG dir, const RDCUAU_ES_PLAN *plan)
{
    CHECK(context == &Br && dir < 2 && plan->Queue <= plan->QueueMax);
    CHECK(plan->DataPipe != NULL && Rate == Br.Dir[dir].Start.Rate);
    AdmitCalls++;
    return Refuse ? RDCUCL_E_NOBW : RDCUCL_OK;
}

static RDCUCL_STATUS BridgeAttach(int *number)
{
    RDCUCL_STATUS st;
    const RDCU_AUBR_CFG cfg = { 150, 20, 180, Admit, &Br };

    ClFhEnter(&Host, CLFH_ENT_WORK);
    st = RdcuAuBrAttach(&Br, Inst, &cfg, "DOS audio", 1, 2, number);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    return st;
}

static ULONG BridgeOnlyWork(void)
{
    ULONG wait;

    ClFhEnter(&Host, CLFH_ENT_WORK);
    wait = RdcuAuBrWork(&Br);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    return wait;
}

static ULONG BridgeWork(void)
{
    ULONG wait, nb = 0;

    ClFhEnter(&Host, CLFH_ENT_WORK);
    wait = RdcuAuBrWork(&Br);
    (void)RdcuAuClass.Work(Inst, &nb);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    return wait;
}

static void BridgeDetach(void)
{
    ClFhEnter(&Host, CLFH_ENT_WORK);
    RdcuAuBrDetach(&Br);
    ClFhLeave(&Host, CLFH_ENT_WORK);
}

static RDCUCL_STATUS ClassAttach(void)
{
    RDCUCL_STATUS st;

    Inst = NULL;
    ClFhHostInit(&Host, RdcuAuClass.Settings, RdcuAuClass.SettingCount);
    ClFhEnter(&Host, CLFH_ENT_ATTACH);
    st = RdcuAuClass.Attach(&Host, FakeLeDev(), 0, &Inst);
    ClFhLeave(&Host, CLFH_ENT_ATTACH);
    return st;
}

static int Setup(int version, int mixer, ULONG channels, ULONG subslot, ULONG tag)
{
    ULONG off, n, i;
    const UCHAR *cfg;
    RDCUCL_STATUS st;
    int number = -1;

    aeng_shutdown();
    aeng_init(&AHost);
    memset(Rings, 0, sizeof(Rings));
    for (i = 0; i < 2; i++) {
        Rings[i].Header.magic = WINRING_MAGIC;
        Rings[i].Header.size = sizeof(Rings[i].Data);
    }
    Version = version;
    if (version == 2) {
        cfg = Uac2;
        n = sizeof(Uac2);
    } else if (mixer == 1) {
        n = MixerConfig(1, 2);
        cfg = MixConfig;
    } else if (channels != 2 || subslot != 2) {
        cfg = MixUac1;
        n = sizeof(MixUac1);
    } else {
        cfg = Uac1;
        n = sizeof(Uac1);
    }
    memcpy(Config, cfg, n);
    if (version == 1) {
        for (off = 9; off < n; off += Config[off]) {
            UCHAR *p = Config + off;

            if (p[1] == 0x24 && p[0] == 7 && p[2] == 1)
                p[5] = (UCHAR)tag;
            if (p[1] == 0x24 && p[0] == 11 && p[2] == 2) {
                p[4] = (UCHAR)channels;
                p[5] = (UCHAR)subslot;
                p[6] = (UCHAR)(8 * subslot);
            }
            if (p[1] == 5) {
                p[4] = 0xF0;
                p[5] = 3;
            }
        }
    }
    if (mixer < 0) {
        static const ULONG choices[4][3] = {
            { 48000, 48000, 48000 },
            { 47000, 44100, 96000 },
            { 32000, 47000, 96000 },
            { 96000, 88200, 176400 }
        };
        ULONG stride = n - 57;

        /* The same terminal can offer competing channel counts, sample
           containers and rates on its other alternate settings. */
        memcpy(Config + n, Config + 57, stride);
        memcpy(Config + n + stride, Config + 57, stride);
        for (i = 0; i < 3; i++) {
            UCHAR *alt = Config + 57 + i * stride;
            alt[3] = (UCHAR)(i + 1);
            Put(alt + 24, choices[-mixer - 1][i], 3);
            if (i == 1)
                alt[20] = 1;
            if (i == 2) {
                alt[21] = 3;
                alt[22] = 24;
            }
        }
        n += 2 * stride;
        Put(Config + 2, n, 2);
    }
    ClFhReset();
    FakeLeReset();
    ClFbBind();
    FakeLe.Config = Config;
    FakeLe.ConfigLength = n;
    FakeLe.Dev.Speed = version == 1 ? RDCUCL_SPEED_FULL : RDCUCL_SPEED_HIGH;
    FakeLe.IfMask = Config[4] == 2 ? 3 : 7;
    FakeLe.ControlAnswer = Answer;
    Clock = 0xFFFFFF00UL;
    ClFhSetClock(Clock);
    Source = 1;
    Volume[0] = Volume[1] = 0;
    Rate = 44100;
    Rates[0] = 44100; Rates[1] = 48000; Rates[2] = 96000;
    AdmitCalls = RateSets = 0;
    Refuse = 0;
    st = ClassAttach();
    CHECK(st == RDCUCL_OK);
    if (st != RDCUCL_OK)
        return 0;
    st = BridgeAttach(&number);
    CHECK(st == RDCUCL_OK && number == 0);
    return st == RDCUCL_OK;
}

static void ClassDetach(void)
{
    ClFhDetachBegin(&Host);
    ClFhEnter(&Host, CLFH_ENT_DETACH);
    RdcuAuClass.Detach(Inst);
    ClFhLeave(&Host, CLFH_ENT_DETACH);
    Inst = NULL;
}

static void Finish(void)
{
    BridgeDetach();
    if (Inst != NULL)
        ClassDetach();
    aeng_shutdown();
    CHECK(ClFhMemLive == 0 && ClFhViolations() == 0 && FakeLe.Violations == 0);
    if (FakeLe.Violations != 0)
        printf("   lower edge: %s\n", FakeLe.LastViolation);
    if (ClFhViolations() != 0) {
        int svc = 0, why = 0;

        (void)ClFhViolationAt(0, &svc, &why);
        printf("   host: %s, %s\n", ClFhServiceName(svc), ClFhWhyName(why));
    }
}

static void Advance(ULONG ms)
{
    Clock += ms;
    ClFhSetClock(Clock);
    FakeLeAdvance(ms);
}

static RDCUCL_PIPE *Pipe(UCHAR endpoint)
{
    ULONG i;
    for (i = 0; i < FAKE_PIPES; i++)
        if (FakeLe.Pipes[i].InUse && FakeLe.Pipes[i].Address == endpoint)
            return &FakeLe.Pipes[i];
    return NULL;
}

static void EndPlayback(RDCUCL_PIPE *out, RDCUCL_STATUS why)
{
    RDCUCL_PIPE *fb;
    ULONG i;

    /* Return the entire cancelled schedule before class work so the
       fake's small individual-cancel target set does not limit it. */
    while (out->Head != NULL)
        CHECK(FakeLeCompleteIso(out, why, NULL, NULL));
    fb = Pipe(0x81);
    while (fb != NULL && fb->Head != NULL)
        CHECK(FakeLeCompleteIso(fb, why, NULL, NULL));
    for (i = 0; i < 3 && !Br.Dir[0].StopOwed && !Br.Gone; i++) {
        (void)BridgeWork();
        ClFhSetContext(CLFH_CTX_WORK);
        (void)FakeLeCancelWork();
        ClFhSetContext(CLFH_CTX_NONE);
    }
}

static void Lifecycle(int version)
{
    RDCUCL_PIPE *out;
    ULONG stream = 0, i, pos, late;
    int number = -1;
    UCHAR wire[256 * 4];

    if (!Setup(version, 0, 2, 2, UAC_TAG_PCM))
        return;
    CHECK(Br.Dir[0].Start.Rate == 48000 && Br.Dir[0].Start.Channels == 2 &&
          Br.Dir[0].Start.Subslot == 2 && !Br.Glue.Dev.hwvol);
    Refuse = 1;
    CHECK(aeng_open(0, 0, 1, 48000, 16, 2, 0, &stream) == WINE_OK);
    CHECK(aeng_ctl(stream, AC_START, 0) == WINE_OK);
    CHECK(Br.Glue.Dev.out.running && Pipe(1) == NULL && AdmitCalls == 0);
    CHECK(BridgeWork() == RDCU_AUBR_RETRY_MS && Br.Glue.Dev.out.running && AdmitCalls == 1);
    CHECK(FakeLe.Dev.Alt[1] == 1 && FakeLe.Generation == 0 && Pipe(1) == NULL);
    CHECK(RateSets == 1);
    /* A second rate on the same Audio 2.0 clock needs the first claim back. */
    if (version == 2)
        Br.Dir[0].Start.Rate = 44100;
    Advance(999);
    CHECK(BridgeWork() == 1 && AdmitCalls == 1);
    Advance(1);
    CHECK(BridgeWork() == RDCU_AUBR_RETRY_MS && AdmitCalls == 2 && Br.Glue.Dev.out.running);
    CHECK(version == 1 || Rate == 44100);
    Br.Dir[0].Start.Rate = 48000;
    Refuse = 0;
    Advance(999);
    CHECK(BridgeWork() == 1 && AdmitCalls == 2);
    Advance(1);
    CHECK(BridgeWork() == 0xFFFFFFFFUL && AdmitCalls == 3 && Rate == 48000);
    CHECK(Br.Glue.Dev.out.running);
    out = Pipe(1);
    CHECK(out != NULL && out->Queued == (version == 1 ? 10UL : 32UL));
    if (out != NULL) {
        Br.Dir[0].Start.Fill(&Br.Dir[0], wire, sizeof(wire));
        aeng_poll();
        CHECK(Br.Glue.Pos[0] != 0 && Br.Glue.Dev.out.hwtotal != 0);
        EndPlayback(out, RDCUCL_E_CANCELLED);
        CHECK(Br.Glue.Dev.out.running && Br.Dir[0].StopOwed);
        CHECK(BridgeWork() == RDCU_AUBR_RETRY_MS);
        CHECK(!Br.Dir[0].Running && Pipe(1) == NULL);
        pos = Br.Glue.Pos[0];
        late = Br.Glue.Dev.out.late;
        Advance(999);
        aeng_poll();
        CHECK(Br.Glue.Dev.out.late == late && Br.Glue.Pos[0] == pos);
        CHECK(BridgeWork() == 1 && AdmitCalls == 3 && Pipe(1) == NULL);
        Advance(1);
        CHECK(BridgeWork() == 0xFFFFFFFFUL && AdmitCalls == 4 && Pipe(1) != NULL);
        CHECK(Br.Glue.Dev.out.running && Br.Glue.Pos[0] == pos &&
              Br.Glue.Dev.out.lastpos == pos && Br.Glue.Dev.out.hwtotal == pos);
        for (i = 0; i < sizeof(Rings[0].Data); i += 4)
            Put(Rings[0].Data + i, 0x40004000UL, 4);
        Rings[0].Header.wr = sizeof(Rings[0].Data);
        /* Consume the existing lead before checking for the new samples. */
        for (i = 0; i < RDCU_AUGL_RING / sizeof(wire); i++) {
            aeng_poll();
            Br.Dir[0].Start.Fill(&Br.Dir[0], wire, sizeof(wire));
            if (wire[0] != 0 || wire[1] != 0)
                break;
        }
        CHECK(i < RDCU_AUGL_RING / sizeof(wire) && Rings[0].Header.rd != 0);
    }
    BridgeDetach();
    CHECK(Br.Glue.Dev.gone);
    CHECK(BridgeAttach(&number) == RDCUCL_OK && number == 0 && !Br.Glue.Dev.gone);
    Finish();
}

static void WrittenDuringHold(void)
{
    RDCUCL_PIPE *out;
    RDCUCL_XFER *x;
    ULONG stream = 0, i, j, sent = 0, pos, fill;
    UCHAR expected[64 * 4], played[sizeof(expected)];
    int gap = 0;
    const UCHAR silent[4] = { 0, 0, 0, 0 };

    if (!Setup(1, 0, 2, 2, UAC_TAG_PCM))
        return;
    CHECK(aeng_open(0, 0, 1, 48000, 16, 2, 0, &stream) == WINE_OK);
    CHECK(aeng_ctl(stream, AC_START, 0) == WINE_OK);
    CHECK(BridgeWork() == 0xFFFFFFFFUL);
    out = Pipe(1);
    if (out == NULL) {
        Finish();
        return;
    }
    CHECK(FakeLeCompleteIso(out, RDCUCL_OK, NULL, NULL));
    (void)BridgeWork();
    aeng_poll();
    EndPlayback(out, RDCUCL_E_CANCELLED);
    CHECK(BridgeWork() == RDCU_AUBR_RETRY_MS);
    pos = Br.Glue.Pos[0];
    fill = Br.Glue.Dev.out.fill;
    CHECK(pos != 0 && fill > pos && Rings[0].Header.rd == 0);
    for (i = 0; i < sizeof(expected); i += 4)
        Put(expected + i, 0x24681357UL + (i << 16) + i, 4);
    memcpy(Rings[0].Data, expected, sizeof(expected));
    Rings[0].Header.wr = sizeof(expected);
    Advance(500);
    aeng_poll();
    CHECK(Br.Glue.Pos[0] == pos && Br.Glue.Dev.out.fill > fill);
    CHECK(Rings[0].Header.rd != 0 && Rings[0].Header.pos == 0);
    CHECK(fill + sizeof(expected) <= RDCU_AUGL_RING &&
          Rings[0].Header.rd <= sizeof(expected) &&
          !memcmp(Br.Glue.Ring[0] + fill, expected, Rings[0].Header.rd));

    Advance(500);
    CHECK(BridgeWork() == 0xFFFFFFFFUL && Br.Glue.Pos[0] == pos);
    out = Pipe(1);
    for (i = 0; out != NULL && out->Head != NULL && i < 24; i++) {
        x = out->Head;
        for (j = 0; j < x->Length; j += 4) {
            const UCHAR *frame = (const UCHAR *)x->Buffer + j;
            if (!memcmp(frame, silent, sizeof(silent))) {
                if (sent != 0 && sent < sizeof(expected))
                    gap = 1;
                continue;
            }
            if (sent < sizeof(played))
                memcpy(played + sent, frame, 4);
            sent += 4;
        }
        CHECK(FakeLeCompleteIso(out, RDCUCL_OK, NULL, NULL));
        (void)BridgeWork();
        aeng_poll();
    }
    CHECK(!gap && sent == sizeof(expected) && !memcmp(played, expected, sizeof(expected)));
    CHECK(Rings[0].Header.rd == sizeof(expected) && Rings[0].Header.pos == sizeof(expected));
    Finish();
}

static void GoneDevice(int ended)
{
    RDCUCL_PIPE *out, *in;
    ULONG stream[2] = { 0, 0 }, locks, i, caps;
    RDCUCL_STATUS st;
    int number = -1;

    if (!Setup(2, 0, 2, 2, UAC_TAG_PCM))
        return;
    caps = Br.Glue.Dev.caps;
    CHECK((caps & (WINAC_OUT | WINAC_IN)) == (WINAC_OUT | WINAC_IN));
    for (i = 0; i < 2; i++) {
        CHECK(aeng_open(0, i, i + 1, 48000, 16, 2, 0, &stream[i]) == WINE_OK);
        CHECK(aeng_ctl(stream[i], AC_START, 0) == WINE_OK);
    }
    if (ended) {
        (void)BridgeWork();
        out = Pipe(1);
        in = Pipe(0x82);
        CHECK(out != NULL && in != NULL && Br.Dir[0].Running && Br.Dir[1].Running);
        if (out == NULL || in == NULL) {
            Finish();
            return;
        }
        FakeLe.Dev.Gone = TRUE;
        while (in->Head != NULL)
            CHECK(FakeLeCompleteIso(in, RDCUCL_E_GONE, NULL, NULL));
        EndPlayback(out, RDCUCL_E_GONE);
        CHECK(Br.Gone && !Br.Glue.Dev.gone);
        CHECK(!(Rings[0].Header.flags & RF_GONE) && !(Rings[1].Header.flags & RF_GONE));
    } else {
        FakeLe.Dev.Gone = TRUE;
    }
    CHECK(BridgeOnlyWork() == 0xFFFFFFFFUL);
    CHECK(Br.Gone && Br.Glue.Dev.gone && !(Br.Glue.Dev.caps & (WINAC_OUT | WINAC_IN)));
    CHECK(!Br.Glue.Dev.out.running && !Br.Glue.Dev.in.running);
    CHECK(!Br.Dir[0].Running && !Br.Dir[1].Running);
    for (i = 0; i < 2; i++) {
        CHECK(aeng_ctl(stream[i], AC_START, 0) == WINE_NODEV);
        CHECK(Rings[i].Header.flags & RF_GONE);
    }
    /* Even a start rejected by the class's gone gate takes the host lock. */
    locks = Host.Locks;
    for (i = 0; i < 4; i++) {
        Advance(1000);
        aeng_poll();
        CHECK(BridgeOnlyWork() == 0xFFFFFFFFUL);
    }
    CHECK(Host.Locks == locks);

    if (!ended) {
        BridgeDetach();
        CHECK(Br.Glue.Dev.gone && !Br.Glue.Dev.out.running && !Br.Glue.Dev.in.running);
        ClassDetach();
        FakeLe.Dev.Gone = FALSE;
        st = ClassAttach();
        CHECK(st == RDCUCL_OK);
        if (st == RDCUCL_OK) {
            st = BridgeAttach(&number);
            CHECK(st == RDCUCL_OK && number == 0);
            CHECK(!Br.Gone && !Br.Glue.Dev.gone && Br.Glue.Dev.caps == caps);
            for (i = 0; i < 2; i++) {
                Rings[i].Header.flags &= ~RF_GONE;
                CHECK(aeng_ctl(stream[i], AC_START, 0) == WINE_NODEV);
                CHECK(aeng_ctl(stream[i], AC_CLOSE, 0) == WINE_OK);
            }
            (void)BridgeWork();
            CHECK(!Br.Dir[0].Running && !Br.Dir[1].Running);
        }
    }
    Finish();
}

static void ClosedDuringHold(void)
{
    RDCUCL_PIPE *out;
    ULONG stream = 0, i, starts;

    if (!Setup(1, 0, 2, 2, UAC_TAG_PCM))
        return;
    CHECK(aeng_open(0, 0, 1, 48000, 16, 2, 0, &stream) == WINE_OK);
    CHECK(aeng_ctl(stream, AC_START, 0) == WINE_OK);
    (void)BridgeWork();
    out = Pipe(1);
    CHECK(out != NULL && AdmitCalls == 1);
    if (out != NULL) {
        EndPlayback(out, RDCUCL_E_CANCELLED);
        Refuse = 1;
        CHECK(aeng_ctl(stream, AC_CLOSE, 0) == WINE_OK);
        for (i = 0; i < 10; i++) {
            aeng_poll();
            (void)BridgeWork();
            Advance(250);
        }
        CHECK(!Br.Glue.Dev.out.running && !Br.Dir[0].Wanted);
        starts = AdmitCalls;
        CHECK(starts == 3);  /* initial start and the retries at about +1 s and +2 s */
        for (i = 0; i < 16; i++) {
            aeng_poll();
            (void)BridgeWork();
            Advance(250);
        }
        CHECK(AdmitCalls == starts && Pipe(1) == NULL);
    }
    Finish();
}

static void Conversion(ULONG channels, ULONG subslot, ULONG tag)
{
    UCHAR wire[257 * 4 * 4];
    UCHAR expect[16];
    RDCU_AUBR_DIR *out = &Br.Dir[0], *in = &Br.Dir[1];
    ULONG i, c, val, frame = channels * subslot, stream;
    int version = channels == 2 && subslot == 2 ? 2 : 1;

    if (!Setup(version, 0, channels, subslot, tag))
        return;
    CHECK(out->Start.Channels == channels && out->Wire.WireSubslot == subslot && out->Wire.Tag == tag);
    CHECK(aeng_open(0, 0, 1, 48000, 16, 2, 0, &stream) == WINE_OK);
    CHECK(aeng_open(0, 1, 2, 48000, 16, 2, 0, &stream) == WINE_OK);
    (void)BridgeWork();
    CHECK(out->Running && in->Running);
    for (i = 0; i < 257; i++) {
        Put(Br.Glue.Ring[0] + i * 4, 0xE0004000UL, 4);
    }
    Br.Glue.Pos[0] = Br.Glue.Pos[1] = 0;
    out->Start.Fill(out, wire, frame * 257);
    for (c = 0; c < channels; c++) {
        val = channels == 1 ? 0x1000UL : c == 0 ? 0x4000UL : c == 1 ? 0xE000UL : 0;
        if (tag == UAC_TAG_PCM)
            Put(expect + c * subslot, val << (8 * (subslot - 2)), subslot);
        else
            expect[c] = (UCHAR)(128 + (SHORT)val / 256);
    }
    CHECK(!memcmp(wire, expect, frame) && !memcmp(wire + 256 * frame, expect, frame));
    in->Start.Data(in, wire, frame * 257);
    val = channels == 1 ? 0x10001000UL : 0xE0004000UL;
    Put(expect, val, 4);
    CHECK(!memcmp(Br.Glue.Ring[1], expect, 4) && !memcmp(Br.Glue.Ring[1] + 256 * 4, expect, 4));
    CHECK(Br.Glue.Pos[0] == 257 * 4 && Br.Glue.Pos[1] == 257 * 4);
    Br.Glue.Ops.stop(&Br.Glue.Dev, 1);
    CHECK(in->StopOwed && Pipe(0x82) != NULL);
    (void)BridgeWork();
    CHECK(!in->Running && Pipe(0x82) == NULL);
    Finish();
}

static void Preference(void)
{
    static const ULONG preferred[] = { 48000, 44100, 47000, 88200 };
    int i;

    for (i = 0; i < 4; i++) {
        if (!Setup(1, -i - 1, 2, 2, UAC_TAG_PCM))
            return;
        CHECK(Br.Dir[0].Start.Rate == preferred[i] &&
              Br.Dir[0].Start.Channels == (i == 0 ? 2UL : 1UL) &&
              Br.Dir[0].Start.Subslot == 2);
        Finish();
    }
}

static void Mixer(void)
{
    u32 value;

    if (!Setup(1, 1, 2, 2, UAC_TAG_PCM))
        return;
    CHECK(Br.Glue.Dev.hwvol && Br.Glue.Dev.insrcs == (AS_MIC | AS_LINE));
    CHECK(aeng_mix(0, MX_MASTER, 1, 0x7FFF7FFFUL, &value) == WINE_OK);
    CHECK(aeng_mix(0, MX_INGAIN, 1, 0, &value) == WINE_OK);
    CHECK(aeng_mix(0, MX_SRC, 1, AS_LINE, &value) == WINE_OK);
    CHECK(Source == 1 && Volume[0] == 0 && Volume[1] == 0);
    (void)BridgeWork();
    CHECK(Source == 2 && Volume[0] == -6 * 256 && Volume[1] == -60 * 256);
    Finish();
}

static RDCUCL_STATUS AnswerSourceGone(const UCHAR *q, PVOID buffer, ULONG want, ULONG *got)
{
    RDCUCL_STATUS st = Answer(q, buffer, want, got);
    RDCU_AUBR_DIR *out = &Br.Dir[0];

    /* Model an Ended callback delivered synchronously during the source SET. */
    if (!(q[0] & 0x80) && q[5] == 32) {
        FakeLe.Dev.Gone = TRUE;
        out->Start.Ended(out->Start.Context, RDCUCL_E_GONE);
    }
    return st;
}

static void GoneDuringMixer(void)
{
    u32 value;
    ULONG stream = 0;

    if (!Setup(1, 1, 2, 2, UAC_TAG_PCM))
        return;
    CHECK(aeng_open(0, 0, 1, 48000, 16, 2, 0, &stream) == WINE_OK);
    CHECK(aeng_ctl(stream, AC_START, 0) == WINE_OK);
    (void)BridgeOnlyWork();
    CHECK(Br.Dir[0].Running && Pipe(1) != NULL);
    CHECK(aeng_mix(0, MX_SRC, 1, AS_LINE, &value) == WINE_OK);
    CHECK(Source == 1 && Br.Source == AS_LINE && !Br.Gone && !Br.Glue.Dev.gone);
    FakeLe.ControlAnswer = AnswerSourceGone;
    (void)BridgeOnlyWork();
    CHECK(Source == 2 && Br.Gone);
    CHECK(Br.Glue.Dev.gone);
    CHECK(aeng_ctl(stream, AC_START, 0) == WINE_NODEV);
    CHECK(Rings[0].Header.flags & RF_GONE);
    CHECK(!Br.Dir[0].Running && Pipe(1) == NULL);
    Finish();
}

static ULONG SourceRemovals, SourceRemovalLocks;

static RDCUCL_STATUS AnswerSourceRemoved(const UCHAR *q, PVOID buffer, ULONG want, ULONG *got)
{
    if (!(q[0] & 0x80) && q[5] == 32) {
        SourceRemovals++;
        SourceRemovalLocks = Host.Locks;
        *got = 0;
        return RDCUCL_E_GONE;
    }
    return Answer(q, buffer, want, got);
}

static ULONG GoneInSourceControl(int wanted)
{
    u32 value;
    ULONG stream = 0, locks;

    if (!Setup(1, 1, 2, 2, UAC_TAG_PCM))
        return 0;
    CHECK(aeng_open(0, 0, 1, 48000, 16, 2, 0, &stream) == WINE_OK);
    CHECK(aeng_ctl(stream, AC_START, 0) == WINE_OK);
    Br.Dir[0].Wanted = (BOOLEAN)wanted;
    CHECK(aeng_mix(0, MX_SRC, 1, AS_LINE, &value) == WINE_OK);
    SourceRemovals = 0;
    FakeLe.ControlAnswer = AnswerSourceRemoved;
    CHECK(BridgeOnlyWork() == 0xFFFFFFFFUL);
    CHECK(SourceRemovals == 1 && Br.Gone && Br.Glue.Dev.gone);
    locks = Host.Locks - SourceRemovalLocks;
    CHECK(aeng_ctl(stream, AC_START, 0) == WINE_NODEV && (Rings[0].Header.flags & RF_GONE));
    CHECK(AdmitCalls == 0 && RateSets == 0 && FakeLe.Generation == 0 && Pipe(1) == NULL);
    Finish();
    return locks;
}

static void RemoveDuringDrain(RDCUCL_HOST *host, PVOID context)
{
    RDCUCL_PIPE *out = (RDCUCL_PIPE *)context;

    host->WaitHook = NULL;
    CHECK(out->Draining && out->Head != NULL && !FakeLe.Dev.Gone);
    FakeLe.Dev.Gone = TRUE;
    while (out->Head != NULL)
        CHECK(FakeLeCompleteIso(out, RDCUCL_E_GONE, NULL, NULL));
}

static ULONG GoneDuringStop(int wanted)
{
    RDCUCL_PIPE *out;
    RDCUAU_ES_STATS stats;
    ULONG render = 0, capture = 0, locks, generation;

    if (!Setup(1, 1, 2, 2, UAC_TAG_PCM))
        return 0;
    CHECK(aeng_open(0, 0, 1, 48000, 16, 2, 0, &render) == WINE_OK);
    CHECK(aeng_ctl(render, AC_START, 0) == WINE_OK);
    CHECK(BridgeOnlyWork() == 0xFFFFFFFFUL);
    out = Pipe(1);
    CHECK(out != NULL && Br.Dir[0].Running && !RdcuAuClGone(Inst));
    if (out == NULL) {
        Finish();
        return 0;
    }
    CHECK(aeng_open(0, 1, 2, 48000, 16, 2, 0, &capture) == WINE_OK);
    CHECK(aeng_ctl(capture, AC_START, 0) == WINE_OK);
    CHECK(Br.Dir[1].Wanted && !Br.Dir[1].Running && FakeLe.Dev.Alt[2] == 0);
    Br.Dir[1].Wanted = (BOOLEAN)wanted;
    Br.Glue.Ops.stop(&Br.Glue.Dev, 0);
    CHECK(Br.Dir[0].StopOwed && !Br.Dir[0].Wanted && out->Head != NULL);

    Host.WaitHook = RemoveDuringDrain;
    Host.WaitHookContext = out;
    FakeLe.OpWait = 1;
    generation = FakeLe.Generation;
    locks = Host.Locks;
    CHECK(BridgeOnlyWork() == 0xFFFFFFFFUL);
    locks = Host.Locks - locks;
    CHECK(Host.WaitHook == NULL && FakeLe.Dev.Gone && RdcuAuClGone(Inst));
    CHECK(Br.Gone && Br.Glue.Dev.gone && !Br.Dir[0].Running && !Br.Dir[1].Running);
    CHECK(Pipe(1) == NULL && Pipe(0x82) == NULL && FakeLe.Generation == generation);
    CHECK(RdcuAuClGetStats(Inst, Br.Dir[0].Stream, &stats) == RDCUCL_OK &&
          stats.Why == RDCUCL_OK && stats.DataXfers != 0);
    CHECK((Rings[0].Header.flags & RF_GONE) && (Rings[1].Header.flags & RF_GONE));
    CHECK(aeng_ctl(capture, AC_START, 0) == WINE_NODEV);
    Finish();
    return locks;
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuautbBody)
{
    Lifecycle(1);
    Lifecycle(2);
    ClosedDuringHold();
    WrittenDuringHold();
    GoneDevice(0);
    GoneDevice(1);
    Conversion(2, 2, UAC_TAG_PCM);
    Conversion(1, 3, UAC_TAG_PCM);
    Conversion(4, 4, UAC_TAG_PCM);
    Conversion(1, 1, UAC_TAG_PCM8);
    Preference();
    Mixer();
    GoneDuringMixer();
    /* A pending start must not enter the class table after the failed SET. */
    {
        ULONG locks = GoneInSourceControl(0);
        CHECK(GoneInSourceControl(1) == locks);
    }
    /* Even a start rejected by the lower edge would take class locks. */
    {
        ULONG locks = GoneDuringStop(0);
        CHECK(GoneDuringStop(1) == locks);
    }
    printf("rdcuautb: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
