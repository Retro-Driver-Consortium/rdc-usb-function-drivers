/*
 * rdcuautt.c - the host test of the audio core's class table
 * (src/class/audio/rdcuaucl.c; design record 0043, section 11; roadmap
 * task 7.10, its second step) on the fake lower edge (tests/host/rdcuclfl.c,
 * with draft 0.3's frame query and per-packet answers) bound to the fake
 * host (rdcuclfh.c, rdcuclfb.c), the class requests answered by a device
 * model of the test's own. Two functions of the test's own: a high-speed
 * USB Audio 2.0 one (an AudioControl interface with one clock source,
 * interface 1 an asynchronous OUT data endpoint with its explicit feedback
 * endpoint, interface 2 an asynchronous IN one) and a full-speed USB Audio
 * 1.0 one (interface 1 an adaptive OUT endpoint with a Sampling Frequency
 * control). Each case names the rule it reads.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <string.h>
#include "rdcuclfb.h"
#include "rdcuaucl.h"

static int Checks;
static int Failures;

static void Check(int ok, const char *what, int line)
{
    Checks++;
    if (!ok) {
        Failures++;
        printf("FAIL line %d: %s\n", line, what);
    }
}

#define CHECK(c, w) Check((c) ? 1 : 0, (w), __LINE__)

/* USB Audio 2.0 (4.7.2.1, 4.7.2.4, 4.7.2.5, 4.9.2, 4.10.1.2; Format Type
   I, 2.3.1.6), high speed: clock source 30, playback terminal 14 to a
   speaker 15, a microphone 20 to the capture terminal 21; 48 kHz-capable
   alternates of two channels of 16 bits. */
static const UCHAR Uac2[] = {
    /* 0 */ 9, 2, 218, 0, 3, 1, 0, 0x80, 50,
    /* 9: IAD */ 8, 0x0B, 0, 3, 1, 0, 0x20, 0,
    /* 17: AudioControl */ 9, 4, 0, 0, 0, 1, 1, 0x20, 0,
    /* 26: header, 2.00, 75 bytes */ 9, 0x24, 1, 0x00, 0x02, 0x04, 75, 0, 0,
    /* 35: clock source 30, internal programmable, frequency rw, valid r */ 8, 0x24, 0x0A, 30, 0x03, 0x07, 0, 0,
    /* 43: input terminal 14, USB streaming */ 17, 0x24, 2, 14, 0x01, 0x01, 0, 30, 2, 3, 0, 0, 0, 0, 0, 0, 0,
    /* 60: output terminal 15, speaker */ 12, 0x24, 3, 15, 0x01, 0x03, 0, 14, 30, 0, 0, 0,
    /* 72: input terminal 20, microphone */ 17, 0x24, 2, 20, 0x01, 0x02, 0, 30, 2, 3, 0, 0, 0, 0, 0, 0, 0,
    /* 89: output terminal 21, USB streaming */ 12, 0x24, 3, 21, 0x01, 0x01, 0, 20, 30, 0, 0, 0,
    /* 101: playback, alternate 0 */ 9, 4, 1, 0, 0, 1, 2, 0x20, 0,
    /* 110: alternate 1 */ 9, 4, 1, 1, 2, 1, 2, 0x20, 0,
    /* 119: AS_GENERAL, terminal 14, PCM, two channels */ 16, 0x24, 1, 14, 0, 1, 1, 0, 0, 0, 2, 3, 0, 0, 0, 0,
    /* 135: Type I, 2 bytes, 16 bits */ 6, 0x24, 2, 1, 2, 16,
    /* 141: isochronous OUT, asynchronous, 200 bytes, every microframe */ 7, 5, 0x01, 0x05, 200, 0, 1,
    /* 148 */ 8, 0x25, 1, 0, 0, 0, 0, 0,
    /* 156: its explicit feedback, every 8 microframes */ 7, 5, 0x81, 0x11, 4, 0, 4,
    /* 163: capture, alternate 0 */ 9, 4, 2, 0, 0, 1, 2, 0x20, 0,
    /* 172: alternate 1 */ 9, 4, 2, 1, 1, 1, 2, 0x20, 0,
    /* 181: AS_GENERAL, terminal 21 */ 16, 0x24, 1, 21, 0, 1, 1, 0, 0, 0, 2, 3, 0, 0, 0, 0,
    /* 197 */ 6, 0x24, 2, 1, 2, 16,
    /* 203: isochronous IN, asynchronous, 200 bytes */ 7, 5, 0x82, 0x05, 200, 0, 1,
    /* 210 */ 8, 0x25, 1, 0, 0, 0, 0, 0
};
#define UAC2_EP_IN  203

/* USB Audio 1.0 (4.3.2, 4.3.2.1, 4.3.2.2, 4.5.2, 4.6.1.2; Formats 2.2.5),
   full speed: one playback interface at 48 kHz, its endpoint's Sampling
   Frequency control (bmAttributes D0). */
static const UCHAR Uac1[] = {
    /* 0 */ 9, 2, 100, 0, 2, 1, 0, 0x80, 50,
    /* 9: AudioControl */ 9, 4, 0, 0, 0, 1, 1, 0, 0,
    /* 18: header, 1.00, 30 bytes, interface 1 */ 9, 0x24, 1, 0x00, 0x01, 30, 0, 1, 1,
    /* 27: input terminal 1, USB streaming */ 12, 0x24, 2, 1, 0x01, 0x01, 0, 2, 3, 0, 0, 0,
    /* 39: output terminal 2, speaker */ 9, 0x24, 3, 2, 0x01, 0x03, 0, 1, 0,
    /* 48: alternate 0 */ 9, 4, 1, 0, 0, 1, 2, 0, 0,
    /* 57: alternate 1 */ 9, 4, 1, 1, 1, 1, 2, 0, 0,
    /* 66: AS_GENERAL, terminal 1, PCM */ 7, 0x24, 1, 1, 1, 1, 0,
    /* 73: Type I, two channels, 2 bytes, 16 bits, 48 kHz */ 11, 0x24, 2, 1, 2, 2, 16, 1, 0x80, 0xBB, 0x00,
    /* 84: isochronous OUT, adaptive, 200 bytes */ 9, 5, 0x01, 0x09, 200, 0, 1, 0, 0,
    /* 93: Sampling Frequency control */ 7, 0x25, 1, 0x01, 0, 0, 0
};

/* A USB Audio 3.0 function (4.5.2, 4.7.2): clock 40, IT 1 -> FU 2 -> OT 3
   (speaker), IT 4 -> FU 5 -> OT 6 (USB streaming); power domain 11; the
   channels come from the cluster descriptors 1 and 2. */
static const UCHAR Uac3Fn[] = {
    /* 0 */ 9, 2, 0x11, 0x01, 3, 1, 0, 0x80, 50,
    /* 9 */ 8, 0x0B, 0, 3, 1, 1, 0x30, 0,
    /* 17 */ 9, 4, 0, 0, 0, 1, 1, 0x30, 0,
    /* 26 */ 10, 0x24, 1, 0x0A, 0x97, 0, 0, 0, 0, 0,
    /* 36 */ 12, 0x24, 0x0B, 40, 0x03, 0x07, 0, 0, 0, 0, 0, 0,
    /* 48 */ 20, 0x24, 2, 1, 0x01, 0x01, 0, 40, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0,
    /* 68 */ 19, 0x24, 7, 2, 1, 0x0f, 0, 0, 0, 0x0c, 0, 0, 0, 0x0c, 0, 0, 0, 0, 0,
    /* 87 */ 19, 0x24, 3, 3, 0x01, 0x03, 0, 2, 40, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    /* 106 */ 20, 0x24, 2, 4, 0x01, 0x02, 0, 40, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0,
    /* 126 */ 19, 0x24, 7, 5, 4, 0x0f, 0, 0, 0, 0x0c, 0, 0, 0, 0x0c, 0, 0, 0, 0, 0,
    /* 145 */ 19, 0x24, 3, 6, 0x01, 0x01, 0, 5, 40, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    /* 164 */ 13, 0x24, 0x10, 11, 0, 0, 0, 0, 2, 1, 6, 0, 0,
    /* 177 */ 9, 4, 1, 0, 0, 1, 2, 0x30, 0,
    /* 186 */ 9, 4, 1, 1, 1, 1, 2, 0x30, 0,
    /* 195 */ 23, 0x24, 1, 1, 0, 0, 0, 0, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 2, 16, 0, 0, 0,
    /* 218 */ 7, 5, 0x01, 0x0d, 0x84, 0x01, 4,
    /* 225 */ 9, 4, 2, 0, 0, 1, 2, 0x30, 0,
    /* 234 */ 9, 4, 2, 1, 1, 1, 2, 0x30, 0,
    /* 243 */ 23, 0x24, 1, 6, 0, 0, 0, 0, 2, 0, 1, 0, 0, 0, 0, 0, 0, 0, 2, 16, 0, 0, 0,
    /* 266 */ 7, 5, 0x82, 0x05, 0x84, 0x01, 4
};

/* A USB Audio 3.0 BADD function (subclass 20h): no class descriptors; the
   playback packet size is stereo, the capture mono. */
static const UCHAR BaddFn[] = {
    /* 0 */ 9, 2, 0x4c, 0, 3, 1, 0, 0x80, 50,
    /* 9 */ 8, 0x0B, 0, 3, 1, 0x20, 0x30, 0,
    /* 17 */ 9, 4, 0, 0, 0, 1, 1, 0x30, 0,
    /* 26 */ 9, 4, 1, 0, 0, 1, 2, 0x30, 0,
    /* 35 */ 9, 4, 1, 1, 1, 1, 2, 0x30, 0,
    /* 44 */ 7, 5, 0x01, 0x0d, 0xc0, 0, 4,
    /* 51 */ 9, 4, 2, 0, 0, 1, 2, 0x30, 0,
    /* 60 */ 9, 4, 2, 1, 1, 1, 2, 0x30, 0,
    /* 69 */ 7, 5, 0x82, 0x05, 0x62, 0, 4
};

/* The BADD function configuration returned by XP's composite driver. */
static const UCHAR BaddXpModel[] = {
    0x09, 0x02, 0x44, 0x00, 0x03, 0x01, 0x00, 0xc0, 0x32,
    0x09, 0x04, 0x00, 0x00, 0x00, 0x01, 0x01, 0x30, 0x00,
    0x09, 0x04, 0x01, 0x00, 0x00, 0x01, 0x02, 0x30, 0x00,
    0x09, 0x04, 0x01, 0x01, 0x01, 0x01, 0x02, 0x30, 0x00,
    0x07, 0x05, 0x01, 0x0d, 0xc0, 0x00, 0x04,
    0x09, 0x04, 0x02, 0x00, 0x00, 0x01, 0x02, 0x30, 0x00,
    0x09, 0x04, 0x02, 0x01, 0x01, 0x01, 0x02, 0x30, 0x00,
    0x07, 0x05, 0x82, 0x05, 0xc4, 0x00, 0x04
};

static UCHAR Uac3[sizeof(Uac2)];
static UCHAR Broken[sizeof(Uac2)];

static RDCUCL_HOST Host, Peer;
static RDCUCL_INST *Inst;
static RDCUCL_INST *ResetInst;     /* the reset entries' instance: a detach beside a reset leaves it held */
static ULONG Clock;

/* ---- The device's answers to the class requests ---------------------- */

static struct {
    ULONG   Cur;            /* clock 30's frequency */
    ULONG   Sets;           /* its SET CURs */
    ULONG   Requests;       /* class requests that reached it */
    ULONG   EpRate;         /* the 1.0 endpoint's frequency */
    ULONG   EpSets;
    ULONG   EpAltAtSet;     /* the interface's alternate when the endpoint's rate was set */
    ULONG   EpPipesAtSet;   /* pipes open then */
    BOOLEAN EpRefuse;
    UCHAR   LastSetup[8];
    ULONG   Domain[2];      /* the power domains asked, in order */
    ULONG   DomainCount;
    RDCUCL_STATUS ClusterStatus;    /* what a cluster request answers, else RDCUCL_OK */
    RDCUCL_STATUS DomainStatus;     /* what a power-domain request answers, else RDCUCL_OK */
} Dev;

static ULONG PipesOpen(void);

static void Put32(UCHAR *p, ULONG v)
{
    p[0] = (UCHAR)v;
    p[1] = (UCHAR)(v >> 8);
    p[2] = (UCHAR)(v >> 16);
    p[3] = (UCHAR)(v >> 24);
}

/* Feature Units 16 (render), 31 (capture) and selector 32 of the
   mixer vectors. Signed 1/256 dB; per-channel range on channel 2. */
static int MixOn, MixRefuse, MixShort, MixBabble, MixVersion;
static int MixVolume[2][3], MixMute[2][3];
static UCHAR MixSource;
static ULONG MixWrites;
static RDCUCL_STATUS MixerAnswer(const UCHAR *q, PVOID buffer, ULONG want, ULONG *got)
{
    UCHAR *b = (UCHAR *)buffer;
    unsigned int unit = q[5], ch = q[2], sel = q[3], i;
    int in = (q[0] & 0x80) != 0, value, k;
    if (MixRefuse) return RDCUCL_E_STALL;
    if (unit == 32) {
        CHECK(q[3] == (MixVersion == 1 ? 0 : 1) && ch == 0 && want == 1,
              "mixer selector: version's wValue and size");
        if (in) {
            b[0] = MixSource;
            if (MixBabble) {
                *got = 0;
                return RDCUCL_E_BABBLE;
            }
        } else { MixSource = b[0]; MixWrites++; }
        *got = 1; return RDCUCL_OK;
    }
    if ((unit != 16 && unit != 31) || ch > 2 || (sel != 1 && sel != 2)) return RDCUCL_E_STALL;
    k = unit == 16 ? 0 : 1;
    if (in && sel == 2 && ((MixVersion == 2 && q[1] == 2) || (MixVersion == 1 && q[1] >= 0x82))) {
        int values[3];
        values[0] = ch == 2 ? -40 * 256 : -60 * 256;
        values[1] = 6 * 256; values[2] = 128;
        if (MixVersion == 1) {
            value = values[q[1] - 0x82]; b[0] = (UCHAR)value; b[1] = (UCHAR)((unsigned int)value >> 8);
            *got = 2;
        } else {
            b[0] = 1; b[1] = 0;
            for (i = 0; i < 3; i++) { b[2 + i * 2] = (UCHAR)values[i]; b[3 + i * 2] = (UCHAR)((unsigned int)values[i] >> 8); }
            *got = want < 8 ? want : 8;
        }
        return RDCUCL_OK;
    }
    CHECK(q[1] == (in && MixVersion == 1 ? 0x81 : 1), "mixer feature: version's CUR request");
    if (in) {
        value = sel == 1 ? MixMute[k][ch] : MixVolume[k][ch];
        b[0] = (UCHAR)value;
        if (want > 1) b[1] = (UCHAR)((unsigned int)value >> 8);
    } else {
        value = b[0];
        if (sel == 2) { value |= (unsigned int)b[1] << 8; if (value >= 32768) value -= 65536; }
        if (sel == 1) MixMute[k][ch] = value; else MixVolume[k][ch] = value;
        MixWrites++;
    }
    *got = MixShort ? 0 : want;
    return RDCUCL_OK;
}

static RDCUCL_STATUS Answer(const UCHAR *setup, PVOID buffer, ULONG want, ULONG *bytes)
{
    UCHAR *b = (UCHAR *)buffer, a[38];
    BOOLEAN in = (BOOLEAN)((setup[0] & 0x80) != 0);
    ULONG n, i, rates[3];

    rates[0] = 44100;
    rates[1] = 48000;
    rates[2] = 96000;
    Dev.Requests++;
    memcpy(Dev.LastSetup, setup, 8);
    *bytes = 0;
    if (MixOn && (setup[5] == 16 || setup[5] == 31 || setup[5] == 32))
        return MixerAnswer(setup, buffer, want, bytes);
    if ((setup[0] & 0x7F) == 0x22) {
        /* USB Audio 1.0, 5.2.3.2.3.1: the endpoint's SAMPLING_FREQ_CONTROL */
        if (setup[4] != 0x01 || setup[3] != 1 || want != 3)
            return RDCUCL_E_STALL;
        if (!in) {
            if (Dev.EpRefuse)
                return RDCUCL_E_STALL;
            Dev.EpSets++;
            Dev.EpRate = (ULONG)b[0] | ((ULONG)b[1] << 8) | ((ULONG)b[2] << 16);
            Dev.EpAltAtSet = FakeLe.Dev.Alt[1];
            Dev.EpPipesAtSet = PipesOpen();
            *bytes = 3;
            return RDCUCL_OK;
        }
        b[0] = (UCHAR)Dev.EpRate;
        b[1] = (UCHAR)(Dev.EpRate >> 8);
        b[2] = (UCHAR)(Dev.EpRate >> 16);
        *bytes = 3;
        return RDCUCL_OK;
    }
    if (in && setup[1] == 0x06) {
        /* USB Audio 3.0, 5.2.3.3: HIGH_CAPABILITY_DESCRIPTOR of a cluster;
           clusters 1 and 2 answer two channels each. */
        UCHAR cl[15] = { 15, 0, 0x40, 0, 0, 0, 2, 4, 0, 0, 0, 4, 0, 0, 0 };
        ULONG id = (ULONG)setup[2] | ((ULONG)setup[3] << 8);

        if (Dev.ClusterStatus != RDCUCL_OK)
            return Dev.ClusterStatus;
        if (id != 1 && id != 2)
            return RDCUCL_E_STALL;
        cl[4] = (UCHAR)id;
        n = want < sizeof(cl) ? want : sizeof(cl);
        memcpy(b, cl, n);
        *bytes = n;
        return RDCUCL_OK;
    }
    /* USB Audio 3.0, 5.2.1.4.4: a power domain's SET CUR, one byte of D0. */
    if ((setup[0] & 0x7F) == 0x21 && !(setup[0] & 0x80) && setup[1] == 0x01 && setup[3] == 2) {
        if (setup[4] != 0 || want != 1)
            return RDCUCL_E_STALL;
        if (Dev.DomainCount < 2)
            Dev.Domain[Dev.DomainCount] = (ULONG)setup[5];
        Dev.DomainCount++;
        if (Dev.DomainStatus != RDCUCL_OK)
            return Dev.DomainStatus;
        b[0] = 0;
        *bytes = 1;
        return RDCUCL_OK;
    }
    /* USB Audio 2.0, 5.2.5.1: the clock source's controls, to entity 30 of
       interface 0 */
    if ((setup[0] & 0x7F) != 0x21 || setup[4] != 0 || setup[5] != 30)
        return RDCUCL_E_STALL;
    if (setup[3] == 2 && in && setup[1] == 0x01) {
        if (want < 1)
            return RDCUCL_E_STALL;
        b[0] = 1;
        *bytes = 1;
        return RDCUCL_OK;
    }
    if (setup[3] != 1)
        return RDCUCL_E_STALL;
    if (in && setup[1] == 0x02) {
        a[0] = 3;
        a[1] = 0;
        for (i = 0; i < 3; i++) {
            Put32(a + 2 + i * 12, rates[i]);
            Put32(a + 6 + i * 12, rates[i]);
            Put32(a + 10 + i * 12, 0);
        }
        n = want < sizeof(a) ? want : sizeof(a);
        memcpy(b, a, n);
        *bytes = n;
        return RDCUCL_OK;
    }
    if (in && setup[1] == 0x01) {
        if (want < 4)
            return RDCUCL_E_STALL;
        Put32(b, Dev.Cur);
        *bytes = 4;
        return RDCUCL_OK;
    }
    if (!in && setup[1] == 0x01 && want == 4) {
        Dev.Sets++;
        Dev.Cur = (ULONG)b[0] | ((ULONG)b[1] << 8) | ((ULONG)b[2] << 16) | ((ULONG)b[3] << 24);
        *bytes = 4;
        return RDCUCL_OK;
    }
    return RDCUCL_E_STALL;
}

/* ---- The host's callbacks --------------------------------------------- */

typedef struct DIR {
    ULONG           Filled;
    ULONG           Delivered;
    ULONG           Ends;
    RDCUCL_STATUS   Why;
} DIR;

static DIR Dir[2];

static void Fill(PVOID ctx, UCHAR *bytes, ULONG n)
{
    memset(bytes, 0x5A, n);
    ((DIR *)ctx)->Filled += n;
}

static void Data(PVOID ctx, const UCHAR *bytes, ULONG n)
{
    (void)bytes;
    ((DIR *)ctx)->Delivered += n;
}

static void Ended(PVOID ctx, RDCUCL_STATUS why)
{
    ((DIR *)ctx)->Ends++;
    ((DIR *)ctx)->Why = why;
}

/* ---- The host's side -------------------------------------------------- */

static void Setup(const UCHAR *config, ULONG length, ULONG speed, ULONG mask)
{
    MixOn = MixRefuse = MixShort = MixBabble = 0;
    ClFhReset();
    ClFhHostInit(&Host, RdcuAuClass.Settings, RdcuAuClass.SettingCount);
    ClFhHostInit(&Peer, NULL, 0);
    FakeLeReset();
    ClFbBind();
    FakeLe.Config = config;
    FakeLe.ConfigLength = length;
    FakeLe.Dev.Speed = speed;
    FakeLe.IfMask = mask;
    FakeLe.FrameBase = 0x2000;
    FakeLe.ControlAnswer = Answer;
    Clock = 0xFFFFF000UL;           /* the clock wraps inside the cases */
    ClFhSetClock(Clock);
    memset(&Dev, 0, sizeof(Dev));
    Dev.Cur = 44100;
    memset(Dir, 0, sizeof(Dir));
    Inst = NULL;
}

static void Advance(ULONG ms)
{
    Clock += ms;
    ClFhSetClock(Clock);
    FakeLeAdvance(ms);
}

static RDCUCL_STATUS Attach(ULONG ifn)
{
    RDCUCL_STATUS st;

    ClFhEnter(&Host, CLFH_ENT_ATTACH);
    st = RdcuAuClass.Attach(&Host, FakeLeDev(), ifn, &Inst);
    ResetInst = Inst;
    ClFhLeave(&Host, CLFH_ENT_ATTACH);
    if (st != RDCUCL_OK)
        ClFhAttachFailed(&Host);
    return st;
}

static void Detach(void)
{
    if (Inst == NULL)
        return;
    ClFhDetachBegin(&Host);
    ClFhEnter(&Host, CLFH_ENT_DETACH);
    RdcuAuClass.Detach(Inst);
    ClFhLeave(&Host, CLFH_ENT_DETACH);
    Inst = NULL;
}

static ULONG Work(ULONG *not_before)
{
    ULONG r, nb = 0;

    ClFhEnter(&Host, CLFH_ENT_WORK);
    r = RdcuAuClass.Work(Inst, &nb);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    if (not_before != NULL)
        *not_before = nb;
    return r;
}

static ULONG Suspend(void)
{
    ULONG r;

    ClFhEnter(&Host, CLFH_ENT_SUSPEND);
    r = RdcuAuClass.Suspend(Inst);
    ClFhLeave(&Host, CLFH_ENT_SUSPEND);
    return r;
}

static RDCUCL_STATUS Resume(ULONG hint)
{
    RDCUCL_STATUS st;

    ClFhEnter(&Host, CLFH_ENT_RESUME);
    st = RdcuAuClass.Resume(Inst, hint);
    ClFhLeave(&Host, CLFH_ENT_RESUME);
    return st;
}

static void Ask(RDCUAU_CL_START *s, int capture, ULONG rate)
{
    memset(s, 0, sizeof(*s));
    s->Capture = (ULONG)capture;
    s->Channels = 2;
    s->Subslot = 2;
    s->Bits = 16;
    s->ChannelConfig = UAC_PLAN_ANY_CONFIG;
    s->Rate = rate;
    s->Fill = Fill;
    s->Data = Data;
    s->Ended = Ended;
    s->Context = &Dir[capture];
}

/* An upward call as the WDM host's RdcuClWhCall runs it: a work entry. */
static RDCUCL_STATUS StartWith(const RDCUAU_CL_START *s, ULONG *stream)
{
    RDCUCL_STATUS st;

    ClFhEnter(&Host, CLFH_ENT_WORK);
    st = RdcuAuClStart(Inst, s, stream);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    return st;
}

static RDCUCL_STATUS Start(int capture, ULONG rate, ULONG *stream)
{
    RDCUAU_CL_START s;

    Ask(&s, capture, rate);
    return StartWith(&s, stream);
}

static RDCUCL_STATUS Stop(ULONG stream)
{
    RDCUCL_STATUS st;

    ClFhEnter(&Host, CLFH_ENT_WORK);
    st = RdcuAuClStop(Inst, stream);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    return st;
}

static RDCUCL_STATUS Rates(ULONG terminal, ULONG *rates, ULONG *count)
{
    RDCUCL_STATUS st;

    ClFhEnter(&Host, CLFH_ENT_WORK);
    st = RdcuAuClRates(Inst, terminal, rates, 8, count);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    return st;
}

static RDCUAU_ES_STATS Stats(ULONG stream)
{
    RDCUAU_ES_STATS st;

    memset(&st, 0, sizeof(st));
    ClFhEnter(&Host, CLFH_ENT_WORK);
    (void)RdcuAuClGetStats(Inst, stream, &st);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    return st;
}

static RDCUCL_PIPE *PipeOf(UCHAR addr)
{
    ULONG i;

    for (i = 0; i < FAKE_PIPES; i++)
        if (FakeLe.Pipes[i].InUse && FakeLe.Pipes[i].Address == addr)
            return &FakeLe.Pipes[i];
    return NULL;
}

static ULONG PipesOpen(void)
{
    ULONG i, n = 0;

    for (i = 0; i < FAKE_PIPES; i++)
        if (FakeLe.Pipes[i].InUse)
            n++;
    return n;
}

/* Completes the oldest transfer of p whole and runs a pass. */
static void DataOk(RDCUCL_PIPE *p)
{
    (void)FakeLeCompleteIso(p, RDCUCL_OK, NULL, NULL);
    (void)Work(NULL);
}

static void Drain(RDCUCL_PIPE *p, RDCUCL_STATUS status)
{
    ULONG n = p->Queued;

    while (n-- != 0)
        (void)FakeLeCompleteIso(p, status, NULL, NULL);
    (void)Work(NULL);
}

/* The oldest feedback transfer of fb completed with every packet nominal
   at 48 kHz: 6 frames a microframe, 16.16. */
static void FbNominal(RDCUCL_PIPE *fb)
{
    RDCUCL_XFER *x = fb->Head;
    ULONG i;

    if (x == NULL)
        return;
    for (i = 0; i < x->PacketCount; i++)
        Put32((UCHAR *)x->Buffer + x->Packets[i].Offset, 0x00060000UL);
    (void)FakeLeCompleteIso(fb, RDCUCL_OK, NULL, NULL);
}

/* The fake's cancel work, as the layer below's own work. */
static void CancelWork(void)
{
    ClFhSetContext(CLFH_CTX_WORK);
    (void)FakeLeCancelWork();
    ClFhSetContext(CLFH_CTX_NONE);
}

/* Violations a case has checked for itself and means to leave recorded: the
   fake host records a Detach entered while a reset runs (record 0008,
   section 22), which the case below makes on purpose */
static int Recorded;

static void Finish(int line, int kept)
{
    Detach();
    Check(PipesOpen() == 0, "every pipe closed", line);
    Check(ClFhMemLive == kept, kept ? "only the kept engine and its buffers held" : "no memory left", line);
    Check(FakeLe.Violations == 0, "no operation refused for its context or the lock", line);
    if (FakeLe.Violations != 0)
        printf("     the last: %s\n", FakeLe.LastViolation);
    Check(ClFhViolations() == Recorded, "no service called against its rules but those the case checked", line);
    if (ClFhViolations() != Recorded) {
        int svc = 0, why = 0, k;

        for (k = 0; k < ClFhViolations(); k++) {
            (void)ClFhViolationAt(k, &svc, &why);
            printf("     violation %d: %s, %s\n", k, ClFhServiceName(svc), ClFhWhyName(why));
        }
    }
    Recorded = 0;
}

/* ---- The cases -------------------------------------------------------- */

/* The table (rdcuclen.h): what it matches, its settings, its entries. */
static void TestTable(void)
{
    CHECK(RdcuAuClass.Version == RDCUCL_CONTRACT_VERSION && RdcuAuClass.MatchCount == 1 &&
          RdcuAuClass.Match[0].Fields == (RDCUCL_MATCH_CLASS | RDCUCL_MATCH_SUBCLASS) &&
          RdcuAuClass.Match[0].Class == 1 && RdcuAuClass.Match[0].SubClass == 1,
          "table: the AudioControl interface, any protocol");
    CHECK(RdcuAuClass.SettingCount == RDCUAU_CL_SETTINGS &&
          strcmp(RdcuAuClass.Settings[RDCUAU_CL_SET_QUEUE_MS].Name, "RdcUsbAudioQueueMs") == 0 &&
          RdcuAuClass.Settings[RDCUAU_CL_SET_QUEUE_MS].Default == 32 &&
          RdcuAuClass.Settings[RDCUAU_CL_SET_LOSS].Default == UAC_LOSS_END &&
          RdcuAuClass.Settings[RDCUAU_CL_SET_GROW].Default == 0 &&
          RdcuAuClass.Settings[RDCUAU_CL_SET_HOLD_MS].Default == 200 &&
          RdcuAuClass.Settings[RDCUAU_CL_SET_RELEASE_MS].Default == 2000 &&
          strcmp(RdcuAuClass.Settings[RDCUAU_CL_SET_UAC3].Name, "RdcUsbAudioUac3") == 0 &&
          RdcuAuClass.Settings[RDCUAU_CL_SET_UAC3].Default == 1,
          "table: the settings and their defaults");
    CHECK(RdcuAuClass.Attach != NULL && RdcuAuClass.Detach != NULL && RdcuAuClass.Work != NULL &&
          RdcuAuClass.Deferred == NULL && RdcuAuClass.ResetBegin != NULL &&
          RdcuAuClass.ResetRestore == NULL && RdcuAuClass.ResetEnd != NULL &&
          RdcuAuClass.Suspend != NULL && RdcuAuClass.Resume != NULL,
          "table: its entries, no deferred one and no restore");
}

/* The attach: the descriptors read by their version, nothing asked of the
   device; and its refusals, nothing left. */
static void TestAttach(void)
{
    RDCUAU_CL_INFO info;
    UCHAR baddNoIad[sizeof(BaddFn) - 8];
    UCHAR missingAc[sizeof(BaddXpModel) + 23];
    unsigned int lastEndpoint = sizeof(BaddXpModel) - 7;
    int n, failed;

    Setup(Uac2, sizeof(Uac2), RDCUCL_SPEED_HIGH, 7);
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "attach: 2.0");
    RdcuAuClGetInfo(Inst, &info);
    CHECK(info.Version == 2 && info.HighSpeed == 1 && info.Control == 0 && info.First == 0 &&
          info.Count == 3 && info.Desc != NULL && info.Desc->AltCount == 2,
          "attach: the model, two runnable alternates");
    CHECK(Dev.Requests == 0 && FakeLe.Controls == 0 && PipesOpen() == 0,
          "attach: nothing asked of the device, nothing open");
    Finish(__LINE__, 0);

    Setup(Uac1, sizeof(Uac1), RDCUCL_SPEED_FULL, 3);
    CHECK(Attach(0) == RDCUCL_OK, "attach: 1.0");
    RdcuAuClGetInfo(Inst, &info);
    CHECK(info.Version == 1 && info.HighSpeed == 0 && info.Count == 2 && info.Desc->AltCount == 1,
          "attach: 1.0's model");
    Finish(__LINE__, 0);

    /* a streaming interface is not the function's anchor */
    Setup(Uac2, sizeof(Uac2), RDCUCL_SPEED_HIGH, 7);
    CHECK(Attach(1) == RDCUCL_E_PARAM && ClFhMemLive == 0, "attach: not an AudioControl interface");
    /* Refuse the 3.0 protocol when the setting is 0. */
    memcpy(Uac3, Uac2, sizeof(Uac2));
    Uac3[17 + 7] = 0x30;
    Setup(Uac3, sizeof(Uac3), RDCUCL_SPEED_HIGH, 7);
    ClFhConfigStore(&Host, RDCUAU_CL_SET_UAC3, 0);
    CHECK(Attach(0) == RDCUCL_E_NOT_SUPPLIED && ClFhMemLive == 0, "attach: 3.0 not supplied");

    /* A real 3.0 function opens by default and can be disabled. */
    Setup(Uac3Fn, sizeof(Uac3Fn), RDCUCL_SPEED_HIGH, 7);
    ClFhConfigStore(&Host, RDCUAU_CL_SET_UAC3, 0);
    CHECK(Attach(0) == RDCUCL_E_NOT_SUPPLIED && ClFhMemLive == 0, "attach: 3.0 disabled");
    Setup(Uac3Fn, sizeof(Uac3Fn), RDCUCL_SPEED_HIGH, 7);
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "attach: 3.0 opened by default");
    RdcuAuClGetInfo(Inst, &info);
    CHECK(info.Version == 3 && info.Desc != NULL && info.Desc->AltCount == 2,
          "attach: 3.0's model, two runnable alternates");
    CHECK(ClFhMemLive == 4 && info.Desc->Bytes != Uac3Fn &&
          info.Desc->Bytes[info.Desc->Entity[3] + 4] == 1 &&
          info.Desc->Bytes[info.Desc->Entity[3] + 5] == 3,
          "attach: translated descriptors owned until detach, terminal bytes still valid");
    CHECK(Dev.Requests == 2 && FakeLe.Controls == 2 && PipesOpen() == 0,
          "attach: 3.0 asks its two clusters, nothing open");
    Finish(__LINE__, 0);

    /* A BADD function also follows the setting. */
    Setup(BaddFn, sizeof(BaddFn), RDCUCL_SPEED_HIGH, 7);
    ClFhConfigStore(&Host, RDCUAU_CL_SET_UAC3, 0);
    CHECK(Attach(0) == RDCUCL_E_NOT_SUPPLIED && ClFhMemLive == 0, "attach: BADD disabled");
    Setup(BaddFn, sizeof(BaddFn), RDCUCL_SPEED_HIGH, 7);
    ClFhConfigStore(&Host, RDCUAU_CL_SET_UAC3, 1);
    CHECK(Attach(0) == RDCUCL_OK, "attach: BADD opened");
    RdcuAuClGetInfo(Inst, &info);
    CHECK(info.Version == 3 && info.Desc != NULL && info.Desc->Listed == 1 && info.Desc->AltCount == 2 &&
          Dev.Requests == 0 && FakeLe.Controls == 0 && PipesOpen() == 0,
          "attach: BADD's model, its rate listed, nothing asked");
    Finish(__LINE__, 0);

    /* The function configuration from XP omits the IAD. */
    memcpy(baddNoIad, BaddFn, 9);
    memcpy(baddNoIad + 9, BaddFn + 17, sizeof(baddNoIad) - 9);
    baddNoIad[2] = (UCHAR)sizeof(baddNoIad);
    Setup(baddNoIad, sizeof(baddNoIad), RDCUCL_SPEED_HIGH, 7);
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "attach: BADD without IAD opened");
    RdcuAuClGetInfo(Inst, &info);
    CHECK(info.Version == 3 && info.Count == 3 && info.Desc != NULL &&
          info.Desc->Listed == 1 && info.Desc->AltCount == 2 &&
          Dev.Requests == 0 && FakeLe.Controls == 0 && PipesOpen() == 0,
          "attach: BADD without IAD has both streaming interfaces and a listed rate");
    Finish(__LINE__, 0);

    Setup(BaddXpModel, sizeof(BaddXpModel), RDCUCL_SPEED_HIGH, 7);
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL, "attach: XP BADD configuration opened");
    RdcuAuClGetInfo(Inst, &info);
    CHECK(info.Version == 3 && info.Control == 0 && info.Count == 3 &&
          info.Desc != NULL && info.Desc->Listed == 1 && info.Desc->AltCount == 2 &&
          info.Desc->Alt[0].Channels == 2 && info.Desc->Alt[1].Channels == 2 &&
          Dev.Requests == 0 && FakeLe.Controls == 0 && PipesOpen() == 0,
          "attach: XP BADD provides stereo playback and capture at a listed rate");
    Finish(__LINE__, 0);

    /* A full streaming alternate still needs the AudioControl header. */
    memcpy(missingAc, BaddXpModel, lastEndpoint);
    memcpy(missingAc + lastEndpoint, Uac3Fn + 243, 23);  /* capture AS General */
    memcpy(missingAc + lastEndpoint + 23, BaddXpModel + lastEndpoint, 7);
    missingAc[2] = (UCHAR)sizeof(missingAc);
    Setup(missingAc, sizeof(missingAc), RDCUCL_SPEED_HIGH, 7);
    CHECK(Attach(0) == RDCUCL_E_PARAM && ClFhMemLive == 0,
          "attach: no IAD and a streaming descriptor but no AC header");
    Finish(__LINE__, 0);

    /* a 3.0 device that does not answer, left, or a cancelled cluster: the
       attach answers the contract status, nothing left, one request only */
    Setup(Uac3Fn, sizeof(Uac3Fn), RDCUCL_SPEED_HIGH, 7);
    ClFhConfigStore(&Host, RDCUAU_CL_SET_UAC3, 1);
    FakeLe.ControlDelay = RDCUAU_CL_CONTROL_MS + 1;
    CHECK(Attach(0) == RDCUCL_E_TIMEOUT && ClFhMemLive == 0 && FakeLe.Controls == 1,
          "attach: 3.0 cluster timeout, nothing left, one request");
    Finish(__LINE__, 0);
    Setup(Uac3Fn, sizeof(Uac3Fn), RDCUCL_SPEED_HIGH, 7);
    ClFhConfigStore(&Host, RDCUAU_CL_SET_UAC3, 1);
    Dev.ClusterStatus = RDCUCL_E_GONE;
    CHECK(Attach(0) == RDCUCL_E_GONE && ClFhMemLive == 0 && FakeLe.Controls == 1,
          "attach: 3.0 cluster gone, nothing left, one request");
    Finish(__LINE__, 0);
    Setup(Uac3Fn, sizeof(Uac3Fn), RDCUCL_SPEED_HIGH, 7);
    ClFhConfigStore(&Host, RDCUAU_CL_SET_UAC3, 1);
    Dev.ClusterStatus = RDCUCL_E_CANCELLED;
    CHECK(Attach(0) == RDCUCL_E_CANCELLED && ClFhMemLive == 0 && FakeLe.Controls == 1,
          "attach: 3.0 cluster cancelled, nothing left, one request");
    Finish(__LINE__, 0);

    /* framing that cannot be followed */
    memcpy(Broken, Uac2, sizeof(Uac2));
    Broken[119] = 40;
    Setup(Broken, sizeof(Broken), RDCUCL_SPEED_HIGH, 7);
    CHECK(Attach(0) == RDCUCL_E_PARAM && ClFhMemLive == 0, "attach: bad descriptors refused");
    Finish(__LINE__, 0);

    /* each allocation refused in turn: RDCUCL_E_NOMEM, nothing left */
    for (n = 1, failed = 1; failed && n < 10; n++) {
        Setup(Uac2, sizeof(Uac2), RDCUCL_SPEED_HIGH, 7);
        ClFhMemFailAt = n;
        failed = Attach(0) == RDCUCL_E_NOMEM;
        ClFhMemFailAt = 0;
        if (failed)
            CHECK(ClFhMemLive == 0 && Inst == NULL, "attach: a refused allocation leaves nothing");
        Finish(__LINE__, 0);
    }
    CHECK(n == 6, "attach: four allocations, each refusal answered, the fifth attach made");
    /* The translated storage is owned on every failure path too. */
    for (n = 1, failed = 1; failed && n < 10; n++) {
        Setup(Uac3Fn, sizeof(Uac3Fn), RDCUCL_SPEED_HIGH, 7);
        ClFhConfigStore(&Host, RDCUAU_CL_SET_UAC3, 1);
        ClFhMemFailAt = n;
        failed = Attach(0) == RDCUCL_E_NOMEM;
        ClFhMemFailAt = 0;
        if (failed)
            CHECK(ClFhMemLive == 0 && Inst == NULL, "attach: 3.0 allocation refusal leaves nothing");
        Finish(__LINE__, 0);
    }
    CHECK(n == 7, "attach: five 3.0 allocations, each refusal answered, the sixth attach made");
}

/* The rates (rdcuauck.h): 2.0 asks the clock's ranges, 1.0 reads its
   alternates; every request paced. */
static void TestRates(void)
{
    ULONG rates[8], count = 0;

    Setup(Uac2, sizeof(Uac2), RDCUCL_SPEED_HIGH, 7);
    (void)Attach(0);
    CHECK(Rates(14, rates, &count) == RDCUCL_OK && count == 3 && rates[0] == 44100 &&
          rates[1] == 48000 && rates[2] == 96000, "rates: 2.0, the clock source's three");
    CHECK(Dev.Requests != 0 && Dev.LastSetup[0] == 0xA1 && Dev.LastSetup[5] == 30 &&
          Dev.LastSetup[4] == 0, "rates: class requests to entity 30 of interface 0");
    CHECK(Rates(9, rates, &count) == RDCUCL_E_PARAM && count == 0, "rates: a terminal of no clock");
    Finish(__LINE__, 0);

    Setup(Uac1, sizeof(Uac1), RDCUCL_SPEED_FULL, 3);
    (void)Attach(0);
    CHECK(Rates(1, rates, &count) == RDCUCL_OK && count == 1 && rates[0] == 48000 && Dev.Requests == 0,
          "rates: 1.0, the alternate's list, nothing asked");
    Finish(__LINE__, 0);
}

/* A 2.0 start (uacusb.c's order): the clock set first, then the engine (the
   select, the pipes, the transfers); a pass runs the engine; the stop
   releases the clock; the alternate is put back to 0 by Work at the
   pacing's time. */
static void TestStart2(void)
{
    RDCUAU_CL_START s;
    RDCUAU_ES_STATS st;
    RDCUCL_PIPE *out, *fb, *in;
    ULONG stream = 99, cap = 99, r, nb = 0;

    Setup(Uac2, sizeof(Uac2), RDCUCL_SPEED_HIGH, 7);
    (void)Attach(0);
    CHECK(Start(0, 48000, &stream) == RDCUCL_OK && stream == 1, "start 2.0: playback, stream 1");
    CHECK(Dev.Sets == 1 && Dev.Cur == 48000, "start 2.0: the clock source set to the rate");
    CHECK(FakeLe.Dev.Alt[1] == 1, "start 2.0: the alternate selected");
    out = PipeOf(0x01);
    fb = PipeOf(0x81);
    CHECK(out != NULL && fb != NULL && out->Queued == 8 && fb->Queued == 2,
          "start 2.0: both pipes, every transfer submitted");
    st = Stats(stream);
    CHECK(st.Queue == 8 && st.Packets == 32 && Dir[0].Filled == 8 * 32 * 24,
          "start 2.0: the queue as the planner has it, filled by the host");
    DataOk(out);
    st = Stats(stream);
    CHECK(st.DataXfers == 1 && out->Queued == 8, "start 2.0: a pass retired and submitted again");
    CHECK(Start(0, 48000, &stream) == RDCUCL_E_BUSY, "start 2.0: a second start of a running stream refused");
    /* the clock is held at 48 kHz: capture at 96 kHz refused, at 48 kHz shared */
    CHECK(Start(1, 96000, &cap) == RDCUCL_E_BUSY && PipeOf(0x82) == NULL,
          "start 2.0: another rate on the held clock refused");
    CHECK(Start(1, 48000, &cap) == RDCUCL_OK && cap == 2 && FakeLe.Dev.Alt[2] == 1,
          "start 2.0: capture on the same clock at its rate");
    in = PipeOf(0x82);
    CHECK(in != NULL && in->Queued != 0, "start 2.0: the capture pipe");
    (void)FakeLeCompleteIso(in, RDCUCL_OK, NULL, NULL);
    (void)FakeLeCompleteIso(out, RDCUCL_OK, NULL, NULL);
    (void)Work(NULL);
    CHECK(Stats(1).DataXfers == 2 && Stats(2).DataXfers == 1 && Dir[1].Delivered != 0,
          "start 2.0: one pass runs both engines");
    CHECK(Stop(stream) == RDCUCL_OK && PipeOf(0x01) == NULL && PipeOf(0x81) == NULL && PipeOf(0x82) != NULL,
          "stop: the playback pipes closed, capture runs on");
    CHECK(Stop(cap) == RDCUCL_OK && PipesOpen() == 0, "stop: capture");
    CHECK(Stop(cap) == RDCUCL_OK && Stop(7) == RDCUCL_E_PARAM, "stop: idempotent; no such stream");
    /* the clock released: 96 kHz now taken */
    CHECK(Start(1, 96000, &cap) == RDCUCL_OK && Dev.Cur == 96000, "stop: the clock released");
    CHECK(Stop(cap) == RDCUCL_OK, "stop: capture again");
    /* the release (question 360): not before 2,000 ms after the stop */
    Advance(1000);
    r = Work(&nb);
    CHECK(r == RDCUCL_WORK_PASS_DONE && FakeLe.Dev.Alt[1] == 1 && FakeLe.Dev.Alt[2] == 1 &&
          nb == Clock + 1000, "release: kept 2 s after the stop, a pass owed then");
    Advance(1000);
    r = Work(&nb);
    CHECK(r == RDCUCL_WORK_IDLE && FakeLe.Dev.Alt[1] == 0 && FakeLe.Dev.Alt[2] == 0,
          "release: alternate 0 for both, nothing owed");
    Finish(__LINE__, 0);

    /* a start soon after a stop sends no SET_INTERFACE: the alternate kept */
    Setup(Uac2, sizeof(Uac2), RDCUCL_SPEED_HIGH, 7);
    (void)Attach(0);
    (void)Start(0, 48000, &stream);
    (void)Stop(stream);
    Advance(500);
    (void)Work(NULL);
    FakeLe.Dev.Alt[1] = 1;
    CHECK(Start(0, 48000, &stream) == RDCUCL_OK && PipeOf(0x01) != NULL, "release: a start inside it keeps the alternate");
    Finish(__LINE__, 0);

    /* the host's ring reaches the engine (record 0043, section 12.5):
       six transfers' bytes keep five; under three the start is refused and
       the clock released */
    Setup(Uac2, sizeof(Uac2), RDCUCL_SPEED_HIGH, 7);
    (void)Attach(0);
    Ask(&s, 0, 48000);
    s.RingBytes = 992UL * 6;
    CHECK(StartWith(&s, &stream) == RDCUCL_OK && Stats(stream).Queue == 5,
          "ring: the host's ring lowers the queue to five");
    (void)Stop(stream);
    r = Dev.Sets;
    s.Rate = 96000;
    s.RingBytes = 992UL * 3 - 1;
    CHECK(StartWith(&s, &stream) == RDCUCL_E_PARAM && PipeOf(0x01) == NULL && Dev.Sets == r &&
          Dev.Cur == 48000, "ring: a ring under three transfers refused before the clock is set, nothing open");
    CHECK(Start(1, 96000, &cap) == RDCUCL_OK && Dev.Cur == 96000, "ring: the clock released by the refusal");
    (void)Stop(cap);
    Finish(__LINE__, 0);
}

/* What a start refuses, nothing sent or left. */
static void TestRefusals(void)
{
    RDCUAU_CL_START s;
    ULONG stream = 99;

    Setup(Uac2, sizeof(Uac2), RDCUCL_SPEED_HIGH, 7);
    (void)Attach(0);
    Ask(&s, 0, 48000);
    s.Channels = 6;
    CHECK(StartWith(&s, &stream) == RDCUCL_E_PARAM && Dev.Requests == 0, "refusal: a format not offered");
    Ask(&s, 0, 48000);
    s.Fill = NULL;
    CHECK(StartWith(&s, &stream) == RDCUCL_E_PARAM && Dev.Requests == 0, "refusal: playback with no Fill");
    Ask(&s, 1, 48000);
    s.Data = NULL;
    CHECK(StartWith(&s, &stream) == RDCUCL_E_PARAM, "refusal: capture with no Data");
    CHECK(Start(0, 32000, &stream) == RDCUCL_E_PARAM && PipesOpen() == 0 && FakeLe.Dev.Alt[1] == 0,
          "refusal: a rate the clock does not carry, nothing selected");
    /* an interface not given to the core */
    Detach();
    Setup(Uac2, sizeof(Uac2), RDCUCL_SPEED_HIGH, 5);
    (void)Attach(0);
    CHECK(Start(0, 48000, &stream) == RDCUCL_E_PARAM && Dev.Requests == 0, "refusal: an interface not given");
    Finish(__LINE__, 0);

    /* the engine's allocation refused: nothing asked; its pipe refused: the
       clock released, the alternate put back in its time */
    Setup(Uac2, sizeof(Uac2), RDCUCL_SPEED_HIGH, 7);
    (void)Attach(0);
    ClFhMemFailAt = 1;
    CHECK(Start(0, 48000, &stream) == RDCUCL_E_NOMEM && Dev.Requests == 0, "refusal: the engine's memory");
    ClFhMemFailAt = 0;
    FakeLe.OpenStatus = RDCUCL_E_NOMEM;
    CHECK(Start(0, 48000, &stream) == RDCUCL_E_NOMEM && PipesOpen() == 0 && FakeLe.Dev.Alt[1] == 1,
          "refusal: a pipe refused, after the select");
    CHECK(Start(1, 96000, &stream) == RDCUCL_OK && Dev.Cur == 96000, "refusal: the clock released");
    (void)Stop(stream);
    Advance(2000);
    (void)Work(NULL);
    CHECK(FakeLe.Dev.Alt[1] == 0 && FakeLe.Dev.Alt[2] == 0, "refusal: both alternates put back");
    Finish(__LINE__, 0);

    /* a device that does not answer: refused, and from then nothing sent */
    Setup(Uac2, sizeof(Uac2), RDCUCL_SPEED_HIGH, 7);
    (void)Attach(0);
    FakeLe.ControlDelay = RDCUAU_CL_CONTROL_MS + 1;
    CHECK(Start(0, 48000, &stream) == RDCUCL_E_TIMEOUT && PipesOpen() == 0, "silent: the clock's request timed out");
    FakeLe.Controls = 0;
    CHECK(Start(0, 48000, &stream) == RDCUCL_E_TIMEOUT && FakeLe.Controls == 0 && FakeLe.Dev.Alt[1] == 0,
          "silent: a later start sends nothing");
    Finish(__LINE__, 0);
}

/* A stream that ends by itself is told once by the engine; Work stops it,
   its clock released; a device that left takes no start. */
static void TestEnded(void)
{
    RDCUCL_PIPE *out;
    ULONG stream = 99, i;

    Setup(Uac2, sizeof(Uac2), RDCUCL_SPEED_HIGH, 7);
    (void)Attach(0);
    (void)Start(0, 48000, &stream);
    out = PipeOf(0x01);
    Drain(out, RDCUCL_E_GONE);
    Drain(PipeOf(0x81), RDCUCL_E_GONE);
    for (i = 0; i < 3; i++)
        (void)Work(NULL);
    CHECK(Dir[0].Ends == 1 && Dir[0].Why == RDCUCL_E_GONE, "ended: told once, the device gone");
    CHECK(PipesOpen() == 0, "ended: Work stopped it, its pipes closed");
    CHECK(Start(0, 48000, &stream) == RDCUCL_E_GONE && Start(1, 48000, &stream) == RDCUCL_E_GONE,
          "ended: no start once the device left");
    Finish(__LINE__, 0);

    /* ended for another cause: the clock released, the stream started again */
    Setup(Uac2, sizeof(Uac2), RDCUCL_SPEED_HIGH, 7);
    (void)Attach(0);
    (void)Start(0, 48000, &stream);
    out = PipeOf(0x01);
    (void)FakeLeCompleteIso(out, RDCUCL_E_CANCELLED, NULL, NULL);
    for (i = 0; i < 3 && Dir[0].Ends == 0; i++) {
        (void)Work(NULL);
        CancelWork();
    }
    CHECK(Dir[0].Ends == 1 && Dir[0].Why == RDCUCL_E_CANCELLED && PipesOpen() == 0,
          "ended: a cancel nobody asked for ends it, told");
    CHECK(Start(1, 96000, &stream) == RDCUCL_OK, "ended: the clock released by Work's stop");
    Finish(__LINE__, 0);
}

/* Suspend (record 0033): every stream stopped and told, QUIET, nothing sent
   until Resume; SAME keeps the alternates, another hint forgets them. */
static void TestSuspend(void)
{
    RDCUCL_PIPE *out;
    ULONG stream = 99, cap = 99, r, rates[8], count = 0;

    Setup(Uac2, sizeof(Uac2), RDCUCL_SPEED_HIGH, 7);
    (void)Attach(0);
    (void)Start(0, 48000, &stream);
    (void)Start(1, 48000, &cap);
    CHECK(Suspend() == RDCUCL_SUSPEND_QUIET && PipesOpen() == 0, "suspend: QUIET, every pipe closed");
    CHECK(Dir[0].Ends == 1 && Dir[1].Ends == 1 && Dir[0].Why == RDCUCL_E_CANCELLED,
          "suspend: each stream told once");
    CHECK(Start(0, 48000, &stream) == RDCUCL_E_REFUSED && PipesOpen() == 0, "suspend: no start until Resume");
    Advance(3000);
    FakeLe.Controls = 0;
    r = Work(NULL);
    CHECK(r == RDCUCL_WORK_IDLE && FakeLe.Dev.Alt[1] == 1 && FakeLe.Dev.Alt[2] == 1,
          "suspend: no release sent while quiet");
    CHECK(Suspend() == RDCUCL_SUSPEND_QUIET && Dir[0].Ends == 1, "suspend: again, nothing told twice");
    CHECK(Resume(RDCUCL_RESUME_SAME) == RDCUCL_OK, "resume SAME: OK");
    (void)Work(NULL);
    CHECK(FakeLe.Dev.Alt[1] == 0 && FakeLe.Dev.Alt[2] == 0, "resume SAME: the release owed then sent");
    CHECK(Start(0, 48000, &stream) == RDCUCL_OK && FakeLe.Dev.Alt[1] == 1, "resume: started again by its host");
    /* another hint: the device re-initialized, its alternates forgotten */
    CHECK(Suspend() == RDCUCL_SUSPEND_QUIET, "suspend: a second hold");
    FakeLe.Dev.Alt[1] = 0;
    CHECK(Resume(RDCUCL_RESUME_LOST) == RDCUCL_OK, "resume LOST: OK, never KEEP");
    CHECK(Start(0, 48000, &stream) == RDCUCL_OK && FakeLe.Dev.Alt[1] == 1 && PipeOf(0x01) != NULL,
          "resume LOST: the alternate selected afresh");
    Finish(__LINE__, 0);

    /* a kept transfer: 0, at this and every later suspend */
    Setup(Uac2, sizeof(Uac2), RDCUCL_SPEED_HIGH, 7);
    (void)Attach(0);
    (void)Start(0, 48000, &stream);
    out = PipeOf(0x01);
    CHECK(FakeLeKeep(out), "kept: a transfer the layer below keeps");
    CHECK(Suspend() == 0 && Dir[0].Ends == 1, "kept: suspend answers 0, the stream told");
    (void)Resume(RDCUCL_RESUME_SAME);
    CHECK(Suspend() == 0, "kept: and every later suspend");
    (void)Resume(RDCUCL_RESUME_SAME);
    CHECK(Start(0, 48000, &stream) == RDCUCL_OK && PipeOf(0x01) != NULL,
          "kept: a new engine for the interface, the kept one held");
    Finish(__LINE__, 2);

    /* the other hints, Rates while quiet, a detach with no resume */
    Setup(Uac2, sizeof(Uac2), RDCUCL_SPEED_HIGH, 7);
    (void)Attach(0);
    (void)Start(0, 48000, &stream);
    CHECK(Suspend() == RDCUCL_SUSPEND_QUIET, "hints: suspended");
    r = Dev.Requests;
    CHECK(Rates(14, rates, &count) == RDCUCL_E_REFUSED && Dev.Requests == r, "hints: no rates asked while quiet");
    FakeLe.Dev.Alt[1] = 0;
    CHECK(Resume(RDCUCL_RESUME_KEPT) == RDCUCL_OK, "hints: KEPT answered OK");
    CHECK(Start(0, 48000, &stream) == RDCUCL_OK && FakeLe.Dev.Alt[1] == 1, "hints: KEPT forgets the alternates");
    CHECK(Suspend() == RDCUCL_SUSPEND_QUIET, "hints: suspended again");
    FakeLe.Dev.Alt[1] = 0;
    CHECK(Resume(7) == RDCUCL_OK, "hints: an unknown hint answered OK");
    CHECK(Start(0, 48000, &stream) == RDCUCL_OK && FakeLe.Dev.Alt[1] == 1, "hints: taken as LOST");
    CHECK(Suspend() == RDCUCL_SUSPEND_QUIET, "hints: a last suspend");
    Finish(__LINE__, 0);
}

/* ---- A peer's device reset -------------------------------------------- */

/* What a work entry of the instance running beside the reset had done
   when the reset's ResetBegin returned. */
static int BesideDone, BesideAtBegin;

static void PeerResetBegin(PVOID context)
{
    (void)context;
    ClFhEnter(&Host, CLFH_ENT_RESET_BEGIN);
    RdcuAuClass.ResetBegin(ResetInst);
    ClFhLeave(&Host, CLFH_ENT_RESET_BEGIN);
    BesideAtBegin = BesideDone;
}

static void PeerResetEnd(PVOID context, RDCUCL_STATUS result)
{
    (void)context;
    ClFhEnter(&Host, CLFH_ENT_RESET_END);
    RdcuAuClass.ResetEnd(ResetInst, result);
    ClFhLeave(&Host, CLFH_ENT_RESET_END);
}

static RDCUCL_STATUS DevReset(RDCUCL_HOST *by)
{
    RDCUCL_STATUS st;

    FakeLe.ResetBegin = PeerResetBegin;
    FakeLe.ResetEnd = PeerResetEnd;
    if (!ClFhDevResetBegin(by))
        return RDCUCL_E_BUSY;
    st = RdcuClDevReset(FakeLeDev(), RDCUCL_RESET_PORT);
    ClFhDevResetEnd(by);
    return st;
}

/* Two threads of a host, as the fake host's executors with no budget:
   every wait parks, and the test resumes each in turn as the clock moves
   (rdcuclfh.h). */
static CLFH_EXEC Xa, Xb;
static ULONG BesideStream;
static RDCUCL_STATUS BesideAnswer;

static ULONG StopBody(PVOID context, ULONG *not_before)
{
    (void)context;
    (void)not_before;
    BesideAnswer = RdcuAuClStop(Inst, BesideStream);
    BesideDone = 1;
    return RDCUCL_WORK_IDLE;
}

static ULONG StartBody(PVOID context, ULONG *not_before)
{
    RDCUAU_CL_START s;

    (void)context;
    (void)not_before;
    Ask(&s, 0, 48000);
    BesideAnswer = RdcuAuClStart(Inst, &s, &BesideStream);
    BesideDone = 1;
    return RDCUCL_WORK_IDLE;
}

static ULONG PeerResetBody(PVOID context, ULONG *not_before)
{
    (void)context;
    (void)not_before;
    (void)DevReset(&Peer);
    return RDCUCL_WORK_IDLE;
}

/* Both run to their end, the clock moved a millisecond between turns. */
static int RunBoth(void)
{
    ULONG nb = 0, i;

    for (i = 0; i < 1000 && (Xa.State == CLFH_EXEC_PARKED || Xb.State == CLFH_EXEC_PARKED); i++) {
        Advance(1);
        if (Xa.State == CLFH_EXEC_PARKED && ClFhExecReady(&Xa))
            (void)ClFhExecResume(&Xa, &nb);
        if (Xb.State == CLFH_EXEC_PARKED && ClFhExecReady(&Xb))
            (void)ClFhExecResume(&Xb, &nb);
    }
    return Xa.State == CLFH_EXEC_IDLE && Xb.State == CLFH_EXEC_IDLE;
}

static void TestReset(void)
{
    RDCUCL_PIPE_CAPS caps;
    RDCUCL_PIPE *old, *peer = NULL;
    RDCUCL_STATUS st;
    ULONG stream = 99, i, nb = 0;

    /* a peer's reset: the stream halted, the reset's drains end it; the
       pipes it closed are never closed again, though a peer's restore has
       one at the same handle; the stream told; the alternates forgotten */
    Setup(Uac2, sizeof(Uac2), RDCUCL_SPEED_HIGH, 7);
    (void)Attach(0);
    (void)Start(0, 48000, &stream);
    old = PipeOf(0x01);
    ClFhEnter(&Peer, CLFH_ENT_WORK);
    st = DevReset(&Peer);
    CHECK(st == RDCUCL_OK && PipesOpen() == 0 && FakeLe.Dev.Alt[1] == 0,
          "reset: the device reset, its pipes closed");
    CHECK(Dir[0].Ends == 0, "reset: the reset's drains do not end the halted stream");
    /* the peer's own restore, its pipe at the freed handle */
    (void)RdcuClIfSelect(FakeLeDev(), 2, 1);
    memset(&caps, 0, sizeof(caps));
    caps.Transfers = 1;
    caps.MaxLength = 200;
    caps.MaxPackets = 1;
    peer = NULL;
    (void)RdcuClPipeOpen(FakeLeDev(), Uac2 + UAC2_EP_IN, &caps, &peer);
    ClFhLeave(&Peer, CLFH_ENT_WORK);
    (void)Work(NULL);
    CHECK(peer == old && peer->InUse, "reset: Work leaves the peer's pipe");
    CHECK(Dir[0].Ends == 1 && Dir[0].Why == RDCUCL_E_CANCELLED, "reset: the stream told once, cancelled");
    CHECK(Start(0, 48000, &stream) == RDCUCL_OK && FakeLe.Dev.Alt[1] == 1 && PipeOf(0x01) != NULL,
          "reset: the alternate forgotten, selected afresh at the next start");
    ClFhEnter(&Peer, CLFH_ENT_WORK);
    (void)RdcuClPipeClose(peer);
    ClFhLeave(&Peer, CLFH_ENT_WORK);
    Finish(__LINE__, 0);

    /* a reset begun while a stop is in its close, on two threads: the
       reset's ResetBegin returns only once the stop's section has ended;
       the close its gate refused holds the engine's memory */
    Setup(Uac2, sizeof(Uac2), RDCUCL_SPEED_HIGH, 7);
    (void)Attach(0);
    (void)Start(0, 48000, &stream);
    CHECK(ClFhExecInit(&Xa, 0) && ClFhExecInit(&Xb, 0), "beside: two threads");
    FakeLe.OpWait = 2;
    BesideStream = stream;
    BesideDone = 0;
    BesideAtBegin = -1;
    CHECK(ClFhExecCall(&Xa, &Host, CLFH_ENT_WORK, StopBody, NULL, &nb) == RDCUCL_WORK_PARKED,
          "beside: the stop waits in its close");
    CHECK(ClFhExecCall(&Xb, &Peer, CLFH_ENT_WORK, PeerResetBody, NULL, &nb) == RDCUCL_WORK_PARKED,
          "beside: the peer's reset begins");
    CHECK(RunBoth(), "beside: both ended");
    CHECK(BesideDone == 1 && BesideAtBegin == 1, "beside: ResetBegin waited for the stop's section");
    CHECK(FakeLe.DevResets == 1 && PipesOpen() == 0, "beside: the reset made, every pipe closed");
    CHECK(BesideAnswer == RDCUCL_OK || BesideAnswer == RDCUCL_E_KEPT, "beside: the stop answered");
    FakeLe.OpWait = 0;
    (void)Work(NULL);
    CHECK(Dir[0].Ends == 0, "beside: a stream its host stopped is not told");
    CHECK(Start(0, 48000, &stream) == RDCUCL_OK && FakeLe.Dev.Alt[1] == 1, "beside: started again afterwards");
    Finish(__LINE__, BesideAnswer == RDCUCL_E_KEPT ? 2 : 0);

    /* a start begun while a reset runs waits it out: no pipe is opened
       inside the reset, and the stream runs once it has ended */
    Setup(Uac2, sizeof(Uac2), RDCUCL_SPEED_HIGH, 7);
    (void)Attach(0);
    CHECK(ClFhExecInit(&Xa, 0) && ClFhExecInit(&Xb, 0), "start beside: two threads");
    FakeLe.OpWait = 2;
    BesideDone = 0;
    CHECK(ClFhExecCall(&Xb, &Peer, CLFH_ENT_WORK, PeerResetBody, NULL, &nb) == RDCUCL_WORK_PARKED,
          "start beside: the peer's reset in its drains");
    CHECK(ClFhExecCall(&Xa, &Host, CLFH_ENT_WORK, StartBody, NULL, &nb) == RDCUCL_WORK_PARKED &&
          Dev.Requests == 0, "start beside: the start waits, nothing asked");
    CHECK(RunBoth(), "start beside: both ended");
    CHECK(BesideAnswer == RDCUCL_OK && PipeOf(0x01) != NULL && FakeLe.Dev.Alt[1] == 1,
          "start beside: the stream runs after the reset");
    FakeLe.OpWait = 0;
    Finish(__LINE__, 0);

    /* a detach while a reset runs: what is out left to the reset's drains,
       the instance's memory held, which the reset's end still reaches */
    Setup(Uac2, sizeof(Uac2), RDCUCL_SPEED_HIGH, 7);
    (void)Attach(0);
    (void)Start(0, 48000, &stream);
    CHECK(ClFhExecInit(&Xb, 0), "detach beside: a thread");
    FakeLe.OpWait = 2;
    CHECK(ClFhExecCall(&Xb, &Peer, CLFH_ENT_WORK, PeerResetBody, NULL, &nb) == RDCUCL_WORK_PARKED,
          "detach beside: the peer's reset in its drains");
    Detach();
    CHECK(PipesOpen() != 0 && ClFhMemLive != 0, "detach beside: nothing closed or freed under the reset");
    /* the host owes this detach until the reset has returned (record 0008, section 22): entered here
       on purpose, the fake host records the Detach as an entry where the rules do not allow it, and the
       reset entry the reset still makes once the Detach was entered */
    CHECK(ClFhViolations() == 1, "detach beside: the Detach recorded, the reset not yet ended");
    for (i = 0; i < 100 && Xb.State == CLFH_EXEC_PARKED; i++) {
        Advance(1);
        if (ClFhExecReady(&Xb))
            (void)ClFhExecResume(&Xb, &nb);
    }
    CHECK(Xb.State == CLFH_EXEC_IDLE && FakeLe.DevResets == 1, "detach beside: the reset ended");
    {
        int vsvc = -1, vwhy = -1;

        CHECK(ClFhViolations() == 2 && ClFhViolationAt(0, &vsvc, &vwhy) == 1 && vsvc == CLFH_ENT_DETACH &&
              vwhy == CLFH_WHY_ENTRY, "detach beside: the fake host recorded the Detach entered inside the reset");
        CHECK(ClFhViolationAt(1, &vsvc, &vwhy) == 1 && vsvc == CLFH_ENT_RESET_END && vwhy == CLFH_WHY_ENTRY,
              "detach beside: and the reset entry entered after it");
        Recorded = 2;
    }
    FakeLe.OpWait = 0;
    Finish(__LINE__, 5);
}

/* USB Audio 1.0 (uacusb.c's EndpointRate): the alternate first, then the
   endpoint's SET_CUR of its rate, then the stream; no clock request. */
static void TestStart1(void)
{
    ULONG stream = 99, r;

    Setup(Uac1, sizeof(Uac1), RDCUCL_SPEED_FULL, 3);
    (void)Attach(0);
    CHECK(Start(0, 48000, &stream) == RDCUCL_OK && stream == 1, "start 1.0: playback");
    CHECK(Dev.EpSets == 1 && Dev.EpRate == 48000 && Dev.EpAltAtSet == 1 && Dev.EpPipesAtSet == 0,
          "start 1.0: the endpoint's rate set once its alternate is selected, before the pipe");
    CHECK(Dev.LastSetup[0] == 0xA2 && Dev.LastSetup[1] == 0x81 && Dev.LastSetup[3] == 1 && Dev.LastSetup[4] == 0x01,
          "start 1.0: then its GET_CUR, to the endpoint");
    CHECK(PipeOf(0x01) != NULL && PipeOf(0x01)->Queued != 0 && Dev.Sets == 0, "start 1.0: the stream, no clock asked");
    DataOk(PipeOf(0x01));
    CHECK(Stats(stream).DataXfers == 1, "start 1.0: a pass");
    CHECK(Stop(stream) == RDCUCL_OK && PipesOpen() == 0, "stop 1.0");
    CHECK(Start(0, 48000, &stream) == RDCUCL_OK && Dev.EpSets == 2 && FakeLe.Dev.Alt[1] == 1,
          "start 1.0: again inside the hold, the rate set again");
    (void)Stop(stream);
    Finish(__LINE__, 0);

    /* the rate refused: the start fails, nothing open; the alternate it
       selected put back by Work in its time */
    Setup(Uac1, sizeof(Uac1), RDCUCL_SPEED_FULL, 3);
    (void)Attach(0);
    Dev.EpRefuse = TRUE;
    CHECK(Start(0, 48000, &stream) == RDCUCL_E_IO && PipesOpen() == 0 && FakeLe.Dev.Alt[1] == 1,
          "start 1.0: the rate refused, nothing open");
    Advance(2000);
    r = Work(NULL);
    CHECK(r == RDCUCL_WORK_IDLE && FakeLe.Dev.Alt[1] == 0, "start 1.0: the alternate put back");
    Finish(__LINE__, 0);

    /* a ring under three transfers (record 0043, section 12.5): refused
       before the alternate or the endpoint's rate is sent */
    Setup(Uac1, sizeof(Uac1), RDCUCL_SPEED_FULL, 3);
    (void)Attach(0);
    {
        RDCUAU_CL_START s;

        Ask(&s, 0, 48000);
        s.RingBytes = 1000;
        CHECK(StartWith(&s, &stream) == RDCUCL_E_PARAM && Dev.EpSets == 0 && FakeLe.Dev.Alt[1] == 0 &&
              PipesOpen() == 0, "start 1.0: a ring under three transfers refused, no alternate and no rate sent");
    }
    Finish(__LINE__, 0);
}

/* Section 14: the class table passes version, D7, wire tag and the
   adaptive source's synch endpoint, using actual Audio 1.0 descriptors. */
static void TestStart1Forms(void)
{
    UCHAR config[sizeof(Uac1) + 9];
    ULONG stream = 99, i;
    RDCUCL_PIPE *p;
    RDCUCL_XFER *x;

    memcpy(config, Uac1, sizeof(Uac1));
    config[96] = 0x81; /* Sampling Frequency and MaxPacketsOnly */
    Setup(config, sizeof(Uac1), RDCUCL_SPEED_FULL, 3);
    CHECK(Attach(0) == RDCUCL_OK, "1.0 MPO OUT: attach");
    CHECK(Start(0, 48000, &stream) == RDCUCL_OK, "1.0 MPO OUT: start through table");
    p = PipeOf(0x01);
    x = p->Head;
    CHECK(x->Length == 800 && Dir[0].Filled == p->Queued * 768,
          "1.0 MPO OUT: table passes D7, fills audio rather than padding");
    CHECK(((UCHAR *)x->Buffer)[191] == 0x5A && ((UCHAR *)x->Buffer)[192] == 0,
          "1.0 MPO OUT: audio followed by padding");
    Finish(__LINE__, 0);

    /* Turn the same terminal pair into microphone -> USB streaming. */
    config[2] = sizeof(config);
    config[31] = 0x01; config[32] = 0x02; /* microphone, 0x0201 */
    config[43] = 0x01; config[44] = 0x01; /* streaming, 0x0101 */
    config[61] = 2; /* alternate 1 has two endpoints */
    config[69] = 2; /* terminal link */
    config[86] = 0x82; config[87] = 0x09; /* adaptive IN */
    config[92] = 0x02; /* bSynchAddress */
    config[96] = 0x80; /* MPO, no endpoint rate control */
    config[100] = 9; config[101] = 5; config[102] = 0x02;
    config[103] = 0x01; config[104] = 3; config[105] = 0;
    config[106] = 1; config[107] = 1; config[108] = 0;
    Setup(config, sizeof(config), RDCUCL_SPEED_FULL, 3);
    CHECK(Attach(0) == RDCUCL_OK, "1.0 adaptive MPO IN: attach");
    CHECK(Start(1, 48000, &stream) == RDCUCL_OK, "1.0 adaptive MPO IN: start through table");
    p = PipeOf(0x02);
    CHECK(p != NULL && p->Queued == 2, "1.0 adaptive IN: table supplies OUT synch endpoint");
    x = p->Head;
    CHECK(x->Length == 24 && ((UCHAR *)x->Buffer)[0] == 0 &&
          ((UCHAR *)x->Buffer)[1] == 0 && ((UCHAR *)x->Buffer)[2] == 12,
          "1.0 adaptive IN: 48 kHz fed as 10.14 in three bytes");
    p = PipeOf(0x82);
    x = p->Head;
    memset(x->Buffer, 0, x->Length);
    (void)FakeLeCompleteIso(p, RDCUCL_OK, NULL, NULL);
    (void)Work(NULL);
    CHECK(Dir[1].Delivered == 768, "1.0 adaptive MPO IN: table passes wire tag and D7, padding removed");
    /* Several packets of a later transfer still contain silence. */
    for (i = 0; i < 3; i++) {
        x = p->Head;
        memset(x->Buffer, 0, x->Length);
        DataOk(p);
    }
    CHECK(Dir[1].Delivered == 4 * 768, "1.0 adaptive MPO IN: cadence continues");
    Finish(__LINE__, 0);
}

/* A 3.0 start (usbaudio.c's order): every power domain put to D0 first,
   then the stream; a domain that does not answer, or that left, fails the
   start. */
static void TestStart3(void)
{
    ULONG stream = 99;

    Setup(BaddFn, sizeof(BaddFn), RDCUCL_SPEED_HIGH, 7);
    ClFhConfigStore(&Host, RDCUAU_CL_SET_UAC3, 1);
    (void)Attach(0);
    CHECK(Start(0, 48000, &stream) == RDCUCL_OK && stream == 1 && PipeOf(0x01) != NULL,
          "start 3.0: playback, its domains set first");
    CHECK(Dev.DomainCount == 2 && Dev.Domain[0] == 10 && Dev.Domain[1] == 11,
          "start 3.0: domains 10 and 11 put to D0 before the stream");
    (void)Stop(stream);
    Finish(__LINE__, 0);

    Setup(BaddFn, sizeof(BaddFn), RDCUCL_SPEED_HIGH, 7);
    ClFhConfigStore(&Host, RDCUAU_CL_SET_UAC3, 1);
    (void)Attach(0);
    FakeLe.ControlDelay = RDCUAU_CL_CONTROL_MS + 1;
    CHECK(Start(0, 48000, &stream) == RDCUCL_E_TIMEOUT && PipesOpen() == 0,
          "start 3.0: a domain that does not answer fails the start");
    FakeLe.ControlDelay = 0;
    Finish(__LINE__, 0);

    Setup(BaddFn, sizeof(BaddFn), RDCUCL_SPEED_HIGH, 7);
    ClFhConfigStore(&Host, RDCUAU_CL_SET_UAC3, 1);
    (void)Attach(0);
    Dev.DomainStatus = RDCUCL_E_GONE;
    CHECK(Start(0, 48000, &stream) == RDCUCL_E_GONE && PipesOpen() == 0,
          "start 3.0: a domain that left fails the start");
    Finish(__LINE__, 0);
}

/* The settings (record 0043, section 8), each read through the contract. */
static void TestSettings(void)
{
    RDCUCL_STATUS bad[8];
    RDCUCL_PIPE *out, *fb;
    ULONG stream = 99, i, k, nb = 0;

    Setup(Uac2, sizeof(Uac2), RDCUCL_SPEED_HIGH, 7);
    ClFhConfigStore(&Host, RDCUAU_CL_SET_QUEUE_MS, 64);
    ClFhConfigStore(&Host, RDCUAU_CL_SET_GROW, 1);
    ClFhConfigStore(&Host, RDCUAU_CL_SET_RELEASE_MS, 500);
    (void)Attach(0);
    (void)Start(0, 48000, &stream);
    CHECK(Stats(stream).Queue == 16, "settings: RdcUsbAudioQueueMs 64, sixteen transfers");
    CHECK(PipeOf(0x01) != NULL && PipeOf(0x01)->Caps.Transfers == 32, "settings: RdcUsbAudioQueueGrow, room for 32");
    (void)Stop(stream);
    Advance(400);
    (void)Work(&nb);
    CHECK(FakeLe.Dev.Alt[1] == 1 && nb == Clock + 100, "settings: RdcUsbAudioAltReleaseMs 500, not yet");
    Advance(100);
    (void)Work(NULL);
    CHECK(FakeLe.Dev.Alt[1] == 0, "settings: released at 500 ms");
    Finish(__LINE__, 0);

    /* a queue outside the range: its nearer end */
    Setup(Uac2, sizeof(Uac2), RDCUCL_SPEED_HIGH, 7);
    ClFhConfigStore(&Host, RDCUAU_CL_SET_QUEUE_MS, 1000);
    (void)Attach(0);
    (void)Start(0, 48000, &stream);
    CHECK(Stats(stream).Queue == 32, "settings: 1,000 ms read as 128");
    Finish(__LINE__, 0);

    /* the hold: a select within RdcUsbAudioAltHoldMs of the last waits */
    Setup(Uac2, sizeof(Uac2), RDCUCL_SPEED_HIGH, 7);
    ClFhConfigStore(&Host, RDCUAU_CL_SET_HOLD_MS, 0);
    ClFhConfigStore(&Host, RDCUAU_CL_SET_RELEASE_MS, 0);
    (void)Attach(0);
    (void)Start(0, 48000, &stream);
    (void)Stop(stream);
    (void)Work(NULL);
    CHECK(FakeLe.Dev.Alt[1] == 0, "settings: hold and release 0, put back at once");
    Finish(__LINE__, 0);

    /* RdcUsbAudioFeedbackLoss: ended (0, the default) or played on (1) */
    for (k = 0; k < 2; k++) {
        Setup(Uac2, sizeof(Uac2), RDCUCL_SPEED_HIGH, 7);
        if (k == 1)
            ClFhConfigStore(&Host, RDCUAU_CL_SET_LOSS, 1);
        (void)Attach(0);
        (void)Start(0, 48000, &stream);
        out = PipeOf(0x01);
        fb = PipeOf(0x81);
        FbNominal(fb);
        (void)Work(NULL);
        for (i = 0; i < 8; i++)
            bad[i] = RDCUCL_E_IO;
        for (i = 0; i < 75 && Dir[0].Ends == 0; i++) {
            Advance(4);
            DataOk(out);
            if (i % 2 == 0) {
                (void)FakeLeCompleteIso(fb, RDCUCL_OK, bad, NULL);
                (void)Work(NULL);
            }
        }
        CancelWork();
        (void)Work(NULL);
        (void)Work(NULL);
        if (k == 0)
            CHECK(Dir[0].Ends == 1 && Dir[0].Why == RDCUCL_E_TIMEOUT, "settings: feedback lost ends the stream by default");
        else
            CHECK(Dir[0].Ends == 0 && Stats(stream).Losses == 1, "settings: RdcUsbAudioFeedbackLoss 1 plays on");
        Finish(__LINE__, 0);
    }
}

/* Detach with streams running: everything ended and closed. */
static void TestDetach(void)
{
    ULONG stream = 99, cap = 99;

    Setup(Uac2, sizeof(Uac2), RDCUCL_SPEED_HIGH, 7);
    (void)Attach(0);
    (void)Start(0, 48000, &stream);
    (void)Start(1, 48000, &cap);
    CHECK(PipesOpen() == 3, "detach: three pipes running");
    Finish(__LINE__, 0);
}

static const UCHAR MixUac1[] = {
    9, 2, 174, 0, 3, 1, 0, 0x80, 50,
     9, 4, 0, 0, 0, 1, 1, 0, 0,
     10, 0x24, 1, 0x00, 0x01, 52, 0, 2, 1, 2,
     12, 0x24, 2, 1, 0x01, 0x01, 0, 2, 3, 0, 0, 0,
     9, 0x24, 3, 2, 0x01, 0x03, 0, 1, 0,
     12, 0x24, 2, 3, 0x01, 0x02, 0, 2, 3, 0, 0, 0,
     9, 0x24, 3, 4, 0x01, 0x01, 0, 3, 0,
     9, 4, 1, 0, 0, 1, 2, 0, 0,
    9, 4, 1, 1, 1, 1, 2, 0, 0,
    7, 0x24, 1, 1, 1, 1, 0,
    11, 0x24, 2, 1, 2, 2, 16, 1, 0x80, 0xBB, 0x00,
    9, 5, 0x01, 0x09, 200, 0, 1, 0, 0,
    7, 0x25, 1, 0x01, 0, 0, 0,
     9, 4, 2, 0, 0, 1, 2, 0, 0,
    9, 4, 2, 1, 1, 1, 2, 0, 0,
    7, 0x24, 1, 4, 1, 1, 0,
    11, 0x24, 2, 1, 2, 2, 16, 1, 0x80, 0xBB, 0x00,
    9, 5, 0x82, 0x05, 200, 0, 1, 0, 0,
    7, 0x25, 1, 0x00, 0, 0, 0
};
static UCHAR MixConfig[512];
static ULONG MixerConfig(int version, unsigned int sources)
{
    const UCHAR *base = version == 1 ? MixUac1 : Uac2;
    ULONG size = version == 1 ? sizeof(MixUac1) : sizeof(Uac2), off, acend = 0, n, at, i, ac = 0;
    UCHAR fu1[] = { 10, 0x24, 6, 16, 1, 1, 3, 0, 0, 0 };
    UCHAR fu2[] = { 18, 0x24, 6, 16, 14, 15, 0, 0, 0, 12, 0, 0, 0, 12, 0, 0, 0, 0 };
    UCHAR selector[10] = { 0, 0x24, 5, 32, 0, 0, 0, 0, 0, 0 };
    UCHAR input[17] = { 0 };
    for (off = 9; off < size; off += base[off]) {
        if (base[off + 1] == 4 && base[off + 6] == 2) { acend = off; break; }
        if (base[off + 1] == 0x24 && base[off + 2] == 1) ac = off;
    }
    memcpy(MixConfig, base, acend); at = acend;
    for (off = 9; off < acend; off += MixConfig[off]) {
        UCHAR *d = MixConfig + off;
        if (d[1] != 0x24) continue;
        if (d[2] == 3 && d[3] == (version == 1 ? 2 : 15)) d[7] = 16;
        if (d[2] == 3 && d[3] == (version == 1 ? 4 : 21)) d[7] = 31;
        if (d[2] == 2 && d[3] == (version == 1 ? 3 : 20)) memcpy(input, d, d[0]);
    }
    n = version == 1 ? sizeof(fu1) : sizeof(fu2);
    memcpy(MixConfig + at, version == 1 ? fu1 : fu2, n); at += n;
    if (version == 1) { fu1[3] = 31; fu1[4] = 32; }
    else { fu2[3] = 31; fu2[4] = 32; }
    memcpy(MixConfig + at, version == 1 ? fu1 : fu2, n); at += n;
    selector[0] = (UCHAR)((version == 1 ? 6 : 7) + sources); selector[4] = (UCHAR)sources;
    selector[5] = version == 1 ? 3 : 20;
    for (i = 1; i < sources; i++) selector[5 + i] = (UCHAR)(32 + i);
    if (version == 2) selector[5 + sources] = 3;
    memcpy(MixConfig + at, selector, selector[0]); at += selector[0];
    for (i = 1; i < sources; i++) {
        input[3] = (UCHAR)(32 + i); input[4] = 3; input[5] = i == 1 ? 6 : 7;
        memcpy(MixConfig + at, input, input[0]); at += input[0];
    }
    n = at - acend;
    memcpy(MixConfig + at, base + acend, size - acend);
    size += n; MixConfig[2] = (UCHAR)size; MixConfig[3] = (UCHAR)(size >> 8);
    off = ac + (version == 1 ? 5 : 6);
    n += (ULONG)MixConfig[off] | ((ULONG)MixConfig[off + 1] << 8);
    MixConfig[off] = (UCHAR)n; MixConfig[off + 1] = (UCHAR)(n >> 8);
    return size;
}
static RDCUCL_STATUS Mixer(ULONG cap, ULONG control, LONG channel, ULONG set, LONG *v, UAC_VOL_RANGE *r)
{
    RDCUCL_STATUS st;
    ClFhEnter(&Host, CLFH_ENT_WORK);
    st = RdcuAuClMixer(Inst, cap, control, channel, set, v, r);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    return st;
}
static ULONG MixWaitTicks;
static void MixerWaitTick(RDCUCL_HOST *host, PVOID context)
{
    RDCUCL_PIPE *p;
    (void)host; (void)context;
    FakeLeAdvance(1);
    if (++MixWaitTicks % 4 != 0) return;
    p = PipeOf(0x01); if (p != NULL && p->Queued) (void)FakeLeCompleteIso(p, RDCUCL_OK, NULL, NULL);
    p = PipeOf(0x82); if (p != NULL && p->Queued) (void)FakeLeCompleteIso(p, RDCUCL_OK, NULL, NULL);
    p = PipeOf(0x81); if (p != NULL && p->Queued) FbNominal(p);
}

static void TestMixer(void)
{
    ULONG version, inputs, terminal[2], channels[2] = { 2, 2 }, size, writes;
    RDCUAU_CL_MIXER caps;
    UAC_VOL_RANGE range;
    unsigned long gain[UAC_VOL_CHANNELS];
    LONG v;
    RDCUCL_STATUS st;
    for (version = 1; version <= 2; version++) for (inputs = 2; inputs <= 3; inputs++) {
        size = MixerConfig((int)version, (unsigned int)inputs);
        Setup(MixConfig, size, version == 1 ? RDCUCL_SPEED_FULL : RDCUCL_SPEED_HIGH, 7);
        MixOn = 1; MixVersion = (int)version; MixSource = 1; MixWrites = 0;
        memset(MixVolume, 0, sizeof(MixVolume)); memset(MixMute, 0, sizeof(MixMute));
        CHECK(Attach(0) == RDCUCL_OK, "mixer: both versions attach");
        terminal[0] = version == 1 ? 1 : 14; terminal[1] = version == 1 ? 4 : 21;
        ClFhEnter(&Host, CLFH_ENT_WORK);
        st = RdcuAuClMixerPrepare(Inst, terminal, channels, &caps);
        ClFhLeave(&Host, CLFH_ENT_WORK);
        CHECK(st == RDCUCL_OK && caps.Volume[0] && caps.Mute[0] && caps.Volume[1] && caps.Mute[1], "mixer: both lines' controls");
        CHECK(caps.Sources == inputs && caps.Type[0] == 0x0201 && caps.Type[1] == 0x0603, "mixer: selector sources and terminal categories");
        v = 0;
        CHECK(Mixer(0, RDCUAU_CL_VOLUME, 0, 0, &v, &range) == RDCUCL_OK && range.KsMax == 0 && range.KsMin == -60L * 65536, "mixer: render range capped at zero");
        CHECK(Mixer(1, RDCUAU_CL_VOLUME, 0, 0, &v, &range) == RDCUCL_OK && range.KsMax == 6L * 65536, "mixer: capture range includes gain");
        writes = MixWrites;
        v = -12L * 65536; (void)Mixer(0, RDCUAU_CL_VOLUME, -1, 1, &v, NULL);
        v = -24L * 65536; (void)Mixer(0, RDCUAU_CL_VOLUME, -1, 1, &v, NULL);
        CHECK(MixWrites == writes, "mixer: pending level SETs coalesce before Work");
        (void)Work(NULL);
        CHECK(MixVolume[0][0] == -24 * 256, "mixer: last render value sent");
        v = 1; CHECK(Mixer(0, RDCUAU_CL_MUTE, -1, 1, &v, NULL) == RDCUCL_OK, "mixer: render mute accepted");
        (void)Work(NULL); RdcuAuClGains(Inst, gain);
        CHECK(MixMute[0][0] == 1, "mixer: hardware mute written");
        v = -20L * 65536; CHECK(Mixer(1, RDCUAU_CL_VOLUME, 0, 1, &v, NULL) == RDCUCL_OK, "mixer: capture master channel set");
        (void)Work(NULL);
        CHECK(MixVolume[1][0] == -20 * 256, "mixer: master updates all node channels");
        v = 2; CHECK(Mixer(1, RDCUAU_CL_SOURCE, -1, 1, &v, NULL) == RDCUCL_OK && MixSource == 2, "mixer: selector SET with readback");
        MixRefuse = 1; v = 1;
        CHECK(Mixer(1, RDCUAU_CL_SOURCE, -1, 1, &v, NULL) == RDCUCL_E_IO, "mixer: refused source reported");
        MixRefuse = 0; v = 0;
        CHECK(Mixer(1, RDCUAU_CL_SOURCE, -1, 0, &v, NULL) == RDCUCL_OK && v == 2, "mixer: GET confirmed after refusal");
        MixBabble = 1; v = -1;
        CHECK(Mixer(1, RDCUAU_CL_SOURCE, -1, 0, &v, NULL) == RDCUCL_E_IO && v == -1,
              "mixer: babbled selector read fails and leaves the output untouched");
        MixBabble = 0;
        v = 1; (void)Mixer(1, RDCUAU_CL_SOURCE, -1, 1, &v, NULL);
        (void)Work(NULL);
        CHECK(MixVolume[1][0] == -20 * 256, "mixer: returning source restores its owned level");
        CHECK(Suspend() == RDCUCL_SUSPEND_QUIET, "mixer: suspend");
        writes = MixWrites; v = 0;
        CHECK(Mixer(1, RDCUAU_CL_VOLUME, 0, 0, &v, NULL) == RDCUCL_E_REFUSED && MixWrites == writes, "mixer: nothing sent while suspended");
        MixVolume[0][0] = MixVolume[1][0] = 0; MixSource = 2;
        (void)Resume(RDCUCL_RESUME_LOST); (void)Work(NULL);
        CHECK(MixSource == 1 && MixVolume[0][0] == -24 * 256 && MixVolume[1][0] == -20 * 256, "mixer: source and owned levels restored after resume");
        ClFhEnter(&Peer, CLFH_ENT_WORK);
        st = DevReset(&Peer);
        ClFhLeave(&Peer, CLFH_ENT_WORK);
        CHECK(st == RDCUCL_OK, "mixer: peer reset");
        MixVolume[0][0] = MixVolume[1][0] = 0; MixSource = 2;
        (void)Work(NULL);
        CHECK(MixSource == 1 && MixVolume[0][0] == -24 * 256 && MixVolume[1][0] == -20 * 256, "mixer: restore after peer reset");
        MixShort = 1; v = 0;
        CHECK(Mixer(1, RDCUAU_CL_VOLUME, 0, 0, &v, NULL) == RDCUCL_E_IO, "mixer: short CUR refused");
        MixShort = 0;
        Finish(__LINE__, 0);
    }
    for (version = 1; version <= 2; version++) {
        ULONG off;
        size = MixerConfig((int)version, 2);
        for (off = 9; off < size; off += MixConfig[off]) {
            UCHAR *d = MixConfig + off;
            if (d[1] == 0x24 && d[2] == 6 && (d[3] == 16 || d[3] == 31)) {
                if (version == 1) { d[6] = 1; d[7] = d[8] = 2; }
                else { d[5] = 3; d[9] = d[13] = 12; }
            }
        }
        Setup(MixConfig, size, version == 1 ? RDCUCL_SPEED_FULL : RDCUCL_SPEED_HIGH, 7);
        MixOn = 1; MixVersion = (int)version; MixSource = 1;
        memset(MixVolume, 0, sizeof(MixVolume)); memset(MixMute, 0, sizeof(MixMute));
        (void)Attach(0);
        terminal[0] = version == 1 ? 1 : 14; terminal[1] = version == 1 ? 4 : 21;
        ClFhEnter(&Host, CLFH_ENT_WORK);
        st = RdcuAuClMixerPrepare(Inst, terminal, channels, &caps);
        ClFhLeave(&Host, CLFH_ENT_WORK);
        v = 0;
        CHECK(st == RDCUCL_OK && Mixer(0, RDCUAU_CL_VOLUME, 1, 0, &v, &range) == RDCUCL_OK &&
              range.KsMin == -40L * 65536, "mixer: each channel has its own range");
        v = -18L * 65536; (void)Mixer(0, RDCUAU_CL_VOLUME, 0, 1, &v, NULL);
        v = -30L * 65536; (void)Mixer(0, RDCUAU_CL_VOLUME, 1, 1, &v, NULL);
        (void)Work(NULL);
        CHECK(MixVolume[0][1] == -18 * 256 && MixVolume[0][2] == -30 * 256,
              "mixer: channel encoded in wValue and levels independent");
        MixVolume[1][2] = -32768;
        v = -18L * 65536; (void)Mixer(1, RDCUAU_CL_VOLUME, 0, 1, &v, NULL); (void)Work(NULL);
        CHECK(MixVolume[1][1] == -18 * 256 && MixVolume[1][2] == -32768,
              "mixer: partial capture SET leaves an unasked silent channel untouched");
        Finish(__LINE__, 0);
    }
    /* A fixed capture route owns levels even without an owned selector. */
    for (version = 1; version <= 2; version++) {
        size = MixerConfig((int)version, 1);
        Setup(MixConfig, size, version == 1 ? RDCUCL_SPEED_FULL : RDCUCL_SPEED_HIGH, 7);
        MixOn = 1; MixVersion = (int)version; MixSource = 1;
        memset(MixVolume, 0, sizeof(MixVolume)); memset(MixMute, 0, sizeof(MixMute));
        (void)Attach(0);
        terminal[0] = version == 1 ? 1 : 14; terminal[1] = version == 1 ? 4 : 21;
        ClFhEnter(&Host, CLFH_ENT_WORK);
        st = RdcuAuClMixerPrepare(Inst, terminal, channels, &caps);
        ClFhLeave(&Host, CLFH_ENT_WORK);
        CHECK(st == RDCUCL_OK && caps.Sources == 0 && caps.Volume[1], "mixer: fixed recording source");
        v = -10L * 65536; (void)Mixer(1, RDCUAU_CL_VOLUME, -1, 1, &v, NULL); (void)Work(NULL);
        (void)Suspend(); MixVolume[1][0] = 0;
        (void)Resume(RDCUCL_RESUME_LOST); (void)Work(NULL);
        CHECK(MixVolume[1][0] == -10 * 256, "mixer: fixed-source owned level restored");
        Finish(__LINE__, 0);
    }
    /* A queue above 32 ms keeps both stream engines moving while waiting
       for old gains to leave the bus before a hardware gain increase. */
    {
        ULONG render = 99, capture = 99, before, sleeps;
        size = MixerConfig(2, 2);
        Setup(MixConfig, size, RDCUCL_SPEED_HIGH, 7);
        Host.Store[RDCUAU_CL_SET_QUEUE_MS] = 128; Host.StoreHas[RDCUAU_CL_SET_QUEUE_MS] = TRUE;
        MixOn = 1; MixVersion = 2; MixSource = 1;
        memset(MixVolume, 0, sizeof(MixVolume)); memset(MixMute, 0, sizeof(MixMute));
        (void)Attach(0); terminal[0] = 14; terminal[1] = 21;
        ClFhEnter(&Host, CLFH_ENT_WORK);
        st = RdcuAuClMixerPrepare(Inst, terminal, channels, &caps);
        ClFhLeave(&Host, CLFH_ENT_WORK);
        CHECK(st == RDCUCL_OK, "mixer: queued gain setup");
        v = -24L * 65536; (void)Mixer(0, RDCUAU_CL_VOLUME, -1, 1, &v, NULL); (void)Work(NULL);
        CHECK(Start(0, 48000, &render) == RDCUCL_OK && Start(1, 48000, &capture) == RDCUCL_OK,
              "mixer: both streams running for gain wait");
        before = Stats(render).DataXfers; sleeps = Host.Sleeps;
        MixWaitTicks = 0; Host.WaitHook = MixerWaitTick;
        v = -6L * 65536; (void)Mixer(0, RDCUAU_CL_VOLUME, -1, 1, &v, NULL); (void)Work(NULL);
        Host.WaitHook = NULL;
        CHECK(Host.Sleeps - sleeps >= 128 && Stats(render).DataXfers > before + 10 &&
              Stats(capture).DataXfers > 10, "mixer: actual queue drained with playback and recording serviced");
        CHECK(MixVolume[0][0] == -6 * 256, "mixer: gain increase after drain");
        Finish(__LINE__, 0);
    }
    Setup(Uac2, sizeof(Uac2), RDCUCL_SPEED_HIGH, 7); (void)Attach(0);
    terminal[0] = 14; terminal[1] = 21;
    ClFhEnter(&Host, CLFH_ENT_WORK);
    st = RdcuAuClMixerPrepare(Inst, terminal, channels, &caps);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    CHECK(st == RDCUCL_OK && caps.Volume[0] && !caps.Volume[1] && !caps.Mute[1], "mixer: no feature unit gives render software only");
    v = 1; (void)Mixer(0, RDCUAU_CL_MUTE, -1, 1, &v, NULL); (void)Work(NULL);
    RdcuAuClGains(Inst, gain);
    CHECK(gain[0] == 0 && gain[1] == 0, "mixer: software mute reaches stream gains");
    Finish(__LINE__, 0);
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuauttBody)
{
    setvbuf(stdout, NULL, _IONBF, 0);   /* a fault's last lines kept */
    TestTable();
    TestAttach();
    TestRates();
    TestStart2();
    TestRefusals();
    TestEnded();
    TestSuspend();
    TestReset();
    TestStart1();
    TestStart1Forms();
    TestStart3();
    TestSettings();
    TestDetach();
    TestMixer();
    printf("rdcuautt: %d checks, %d failures\n", Checks, Failures);
    return Failures == 0 ? 0 : 1;
}
