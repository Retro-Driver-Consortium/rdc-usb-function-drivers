/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Function table on the fake lower edge bound to the fake host.
 * The instrumented tables forward to the real cores; only a restore
 * result is injectable (audio currently has no restore entry).
 */
#include <stdio.h>
#include <string.h>
#include "rdcuclfb.h"
#include "rdcuaufn.h"
static int Checks, Failures;
#define CHECK(x) do { Checks++; if (!(x)) { Failures++; printf("FAIL %d: %s\n", __LINE__, #x); } } while (0)
static const UCHAR Audio[] = {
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
static const UCHAR Midi[] = {
    9, 2, 133, 0, 2, 1, 0, 0x80, 50,
    9, 4, 0, 0, 0, 1, 1, 0, 0,
    9, 0x24, 1, 0, 1, 9, 0, 1, 1,
    9, 4, 1, 0, 2, 1, 3, 0, 0,
    7, 0x24, 1, 0, 1, 67, 0,
    6, 0x24, 2, 1, 1, 0, 6, 0x24, 2, 1, 2, 0,
    9, 0x24, 3, 2, 3, 1, 1, 1, 4, 9, 0x24, 3, 2, 4, 1, 2, 1, 5,
    6, 0x24, 2, 2, 5, 4, 6, 0x24, 2, 2, 6, 5,
    9, 0x24, 3, 1, 7, 1, 5, 1, 0, 9, 0x24, 3, 1, 8, 1, 6, 1, 0,
    9, 5, 0x01, 2, 64, 0, 0, 0, 0, 6, 0x25, 1, 2, 1, 2,
    9, 5, 0x81, 2, 64, 0, 0, 0, 0, 6, 0x25, 1, 2, 7, 8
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

static UCHAR Config[2048];
static int BoundMode, BoundSlots[1 + RDCUAU_FN_MIDI_MAX];
static ULONG BoundAttaches, BoundDetaches;
static const RDCUCL_SETTING TestSettings[] = {
    RDCUAU_CL_SETTING_ROWS,
    { "TestMidi", 73, 0, 100 }
};
static ULONG Size;
static RDCUCL_HOST Host, Peer;
static RDCUCL_INST *Inst;
static ULONG FailSide, EndCount, Ends[3], BeginOrder[3], RestoreOrder[3], Begins, Restores;
static int CancelInReset;
static RDCUCL_STATUS Outcomes[3];
static ULONG Side(RDCUCL_INST *p)
{
    RDCUMD_INFO info;
    if (p == RdcuAuFnAudio(Inst)) return 0;
    RdcuMdGetInfo(p, &info);
    return info.Interface;
}
static void Ab(RDCUCL_INST *p) { BeginOrder[Begins++] = 0; RdcuAuClass.ResetBegin(p); }
static void Mb(RDCUCL_INST *p) { BeginOrder[Begins++] = Side(p); RdcuMdClass.ResetBegin(p); }
static RDCUCL_STATUS Ar(RDCUCL_INST *p)
{
    (void)p; RestoreOrder[Restores++] = 0;
    return FailSide == 0 ? RDCUCL_E_IO : RDCUCL_OK;
}
static RDCUCL_STATUS Mr(RDCUCL_INST *p)
{
    ULONG k = Side(p);
    RestoreOrder[Restores++] = k;
    if (CancelInReset) ClFhDetachBegin(&Host);
    return FailSide == k ? RDCUCL_E_IO : RdcuMdClass.ResetRestore(p);
}
static void Ae(RDCUCL_INST *p, RDCUCL_STATUS s) { Ends[EndCount++] = 0; Outcomes[0] = s; RdcuAuClass.ResetEnd(p, s); }
static void Me(RDCUCL_INST *p, RDCUCL_STATUS s) { ULONG k = Side(p); Ends[EndCount++] = k; Outcomes[k] = s; RdcuMdClass.ResetEnd(p, s); }
/* Reset entries inject failures. Bound-only cases replace MIDI attach
   and detach; all other cases run the real engines. */
static RDCUCL_STATUS Aa(RDCUCL_HOST *h, RDCUCL_DEV *d, ULONG k, RDCUCL_INST **p) { return RdcuAuClass.Attach(h,d,k,p); }
static RDCUCL_STATUS Ma(RDCUCL_HOST *h, RDCUCL_DEV *d, ULONG k, RDCUCL_INST **p) { return RdcuMdClass.Attach(h,d,k,p); }
static void Ad(RDCUCL_INST *p) { RdcuAuClass.Detach(p); }
static void Md(RDCUCL_INST *p) {
    if (BoundMode) { BoundDetaches++; return; }
    RdcuMdClass.Detach(p);
}
static RDCUCL_STATUS Mat(RDCUCL_HOST *h, RDCUCL_DEV *d, ULONG k,
    ULONG base, RDCUCL_INST **p)
{
    if (BoundMode) {
        BoundAttaches++;
        *p = (RDCUCL_INST *)&BoundSlots[k];
        return RDCUCL_OK;
    }
    return RdcuMdAttachAt(h,d,k,base,p);
}
static ULONG Aw(RDCUCL_INST *p, ULONG *n) { return RdcuAuClass.Work(p,n); }
static ULONG Mw(RDCUCL_INST *p, ULONG *n) { return RdcuMdClass.Work(p,n); }
static void Mt(RDCUCL_INST *p) { RdcuMdClass.Deferred(p); }
static ULONG As(RDCUCL_INST *p) { return RdcuAuClass.Suspend(p); }
static ULONG Ms(RDCUCL_INST *p) { return RdcuMdClass.Suspend(p); }
static RDCUCL_STATUS Au(RDCUCL_INST *p, ULONG h) { return RdcuAuClass.Resume(p,h); }
static RDCUCL_STATUS Mu(RDCUCL_INST *p, ULONG h) { return RdcuMdClass.Resume(p,h); }
static const RDCUCL_CLASS FnTestAuClass = { RDCUCL_CONTRACT_VERSION, "audio test", NULL,0,NULL,0,Aa,Ad,Aw,NULL,Ab,Ar,Ae,As,Au };
static const RDCUCL_CLASS FnTestMdClass = { RDCUCL_CONTRACT_VERSION, "midi test", NULL,0,NULL,0,Ma,Md,Mw,Mt,Mb,Mr,Me,Ms,Mu };
#define RdcuAuClass FnTestAuClass
#define RdcuMdClass FnTestMdClass
#define RdcuMdAttachAt Mat
#include "rdcuaufn.c"
#undef RdcuMdAttachAt
#undef RdcuAuClass
#undef RdcuMdClass

/* Build AC + AS + MS or either side alone. Real-engine cases use the
   fake lower edge's three interfaces; bound cases use attach stubs. */
static void Make(int audio, int midi, int iad)
{
    ULONG off, n, k, first;
    memset(Config, 0, sizeof(Config));
    memcpy(Config, Audio, 9);
    Size = 9;
    if (iad) {
        const UCHAR d[8] = {8,11,0,3,1,0,0x20,0};
        memcpy(Config + Size, d, 8); Size += 8;
    }
    memcpy(Config + Size, Audio + 9, 9); Size += 9;
    if (iad) Config[Size - 2] = 0x20;
    if (!iad) {
        Config[Size++] = (UCHAR)(8 + audio + midi);
        Config[Size++] = 0x24; Config[Size++] = 1;
        Config[Size++] = 0; Config[Size++] = 1;
        Config[Size++] = (UCHAR)(8 + audio + midi + (audio ? 21 : 0));
        Config[Size++] = 0; Config[Size++] = (UCHAR)(audio + midi);
        for (k = 1; k <= (ULONG)(audio + midi); k++) Config[Size++] = (UCHAR)k;
    } else if (audio) {
        /* The IAD test is MIDI-only; audio 2.0 is read by test-aucore. */
        CHECK(0);
    }
    if (audio) { memcpy(Config + Size, Audio + 27, sizeof(Audio) - 27); Size += sizeof(Audio) - 27; }
    first = (ULONG)(1 + audio);
    for (k = 0; k < (ULONG)midi; k++) {
        ULONG at = Size;
        memcpy(Config + Size, Midi + 27, sizeof(Midi) - 27);
        Size += sizeof(Midi) - 27;
        Config[at + 2] = (UCHAR)(first + k);
        for (off = at; off < Size; off += n) {
            n = Config[off];
            if (Config[off + 1] == 5)
                Config[off + 2] = (UCHAR)((Config[off + 2] & 0x80) | (2 + k));
        }
    }
    Config[2] = (UCHAR)Size; Config[3] = (UCHAR)(Size >> 8);
    Config[4] = (UCHAR)(1 + audio + midi);
    if (iad) Config[12] = Config[4];
}
static RDCUCL_STATUS Answer(const UCHAR *setup, PVOID buffer, ULONG want, ULONG *got)
{
    UCHAR *b = (UCHAR *)buffer;
    *got = 0;
    if ((setup[0] & 0x7F) != 0x22 || want != 3) return RDCUCL_E_STALL;
    if (setup[0] & 0x80) { b[0] = 0x80; b[1] = 0xBB; b[2] = 0; }
    *got = want; return RDCUCL_OK;
}
static void Fill(PVOID c, UCHAR *b, ULONG n) { (void)c; memset(b, 0, n); }
static void Ended(PVOID c, RDCUCL_STATUS s) { (void)c; (void)s; }
static void ResetBegin(PVOID p) { (void)p; ClFhEnter(&Host, CLFH_ENT_RESET_BEGIN); RdcuAuFnClass.ResetBegin(Inst); ClFhLeave(&Host, CLFH_ENT_RESET_BEGIN); }
static RDCUCL_STATUS ResetRestore(PVOID p) { RDCUCL_STATUS s; (void)p; ClFhEnter(&Host, CLFH_ENT_RESET_RESTORE); s = RdcuAuFnClass.ResetRestore(Inst); ClFhLeave(&Host, CLFH_ENT_RESET_RESTORE); return s; }
static void ResetEnd(PVOID p, RDCUCL_STATUS s) { (void)p; ClFhEnter(&Host, CLFH_ENT_RESET_END); RdcuAuFnClass.ResetEnd(Inst,s); ClFhLeave(&Host, CLFH_ENT_RESET_END); }
static void Case(int audio, int midi, ULONG fail, RDCUCL_STATUS device, int cancel, int iad)
{
    ULONG k, nb, stream = 0, used, value;
    RDCUCL_INST *child;
    RDCUAU_CL_START start;
    RDCUCL_STATUS s;
    const UCHAR note[3] = {0x90,60,100};
    Make(audio,midi,iad);
    ClFhReset(); FakeLeReset(); ClFbBind();
    ClFhHostInit(&Host, TestSettings, sizeof(TestSettings) / sizeof(TestSettings[0]));
    ClFhHostInit(&Peer, NULL, 0);
    FakeLe.Config = Config; FakeLe.ConfigLength = Size;
    FakeLe.IfMask = (1UL << (1 + audio + midi)) - 1;
    FakeLe.Dev.Speed = RDCUCL_SPEED_FULL; FakeLe.ControlAnswer = Answer;
    Inst = NULL; FailSide = fail; EndCount = Begins = Restores = 0; CancelInReset = cancel;
    ClFhEnter(&Host, CLFH_ENT_ATTACH);
    s = RdcuAuFnClass.Attach(&Host, FakeLeDev(), 0, &Inst);
    ClFhLeave(&Host, CLFH_ENT_ATTACH);
    CHECK(s == RDCUCL_OK);
    if (s != RDCUCL_OK) return;
    CHECK((RdcuAuFnAudio(Inst) != NULL) == audio);
    CHECK(RdcuAuFnMidiCount(Inst) == (ULONG)midi);
    CHECK(RdcuAuFnMidi(Inst, (ULONG)midi) == NULL);
    ClFhEnter(&Host, CLFH_ENT_WORK);
    CHECK(RdcuAuFnClass.SettingCount == RDCUAU_FN_SETTINGS);
    CHECK(strcmp(RdcuAuFnClass.Settings[0].Name, "RdcUsbAudioQueueMs") == 0);
    CHECK(strcmp(RdcuAuFnClass.Settings[RDCUAU_FN_SET_MIDI_BASE].Name, "RdcUsbMidiUmp") == 0);
    if (audio) {
        memset(&start,0,sizeof(start)); start.Channels = 2; start.Subslot = 2; start.Bits = 16;
        start.Rate = 48000; start.ChannelConfig = UAC_PLAN_ANY_CONFIG; start.Fill = Fill; start.Ended = Ended;
        CHECK(RdcuAuClStart(RdcuAuFnAudio(Inst),&start,&stream) == RDCUCL_OK);
    }
    for (k = 0; k < (ULONG)midi; k++) {
        child = RdcuAuFnMidi(Inst,k);
        CHECK(RdcuMdConfigGet(child,0,&value) == RDCUCL_OK && value == 73);
        ClFhSetClock(k * 100);
        CHECK(RdcuMdSetState(child,FALSE,0,RDCUMD_RUN) == RDCUCL_OK);
        CHECK(RdcuMdWrite(child,0,note,3,&used) == RDCUCL_OK && used == 3);
    }
    (void)RdcuAuFnClass.Work(Inst,&nb);
    for (k = 0; k < FAKE_PIPES; k++) {
        if (FakeLe.Pipes[k].InUse && FakeLe.Pipes[k].Type == 2 && (FakeLe.Pipes[k].Address & 0x80))
            CHECK(FakeLe.Pipes[k].Queued == RDCUMD_SLOTS);
    }
    ClFhLeave(&Host, CLFH_ENT_WORK);
    /* An early shared timer must preserve an OUT deadline. */
    if (midi) {
        Host.TimerPending = FALSE;
        ClFhEnter(&Host, CLFH_ENT_DEFERRED); RdcuAuFnClass.Deferred(Inst); ClFhLeave(&Host, CLFH_ENT_DEFERRED);
        CHECK(Host.TimerPending && Host.TimerDue == RDCUMD_OUT_MS);
    }
    if (midi == 2) {
        Host.TimerPending = FALSE; ClFhSetClock(RDCUMD_OUT_MS);
        ClFhEnter(&Host, CLFH_ENT_DEFERRED); RdcuAuFnClass.Deferred(Inst); ClFhLeave(&Host, CLFH_ENT_DEFERRED);
        CHECK(Host.TimerPending && Host.TimerDue == RDCUMD_OUT_MS + 100);
    }
    FakeLe.ResetBegin = ResetBegin; FakeLe.ResetRestore = ResetRestore; FakeLe.ResetEnd = ResetEnd;
    FakeLe.PortResetStatus = device;
    ClFhEnter(&Peer, CLFH_ENT_WORK);
    CHECK(ClFhDevResetBegin(&Peer));
    s = RdcuClDevReset(FakeLeDev(),RDCUCL_RESET_PORT);
    ClFhDevResetEnd(&Peer);
    ClFhLeave(&Peer, CLFH_ENT_WORK);
    CHECK((s == RDCUCL_OK) == (device == RDCUCL_OK && (audio || midi > 1 || fail != 1)));
    CHECK(Begins == (ULONG)(audio + midi) && EndCount == Begins);
    CHECK(Restores == (device == RDCUCL_OK ? Begins : 0));
    for (k = 0; k < Begins; k++) {
        ULONG side = audio && k == 0 ? 0 : k + 1;
        CHECK(BeginOrder[k] == side && Ends[k] == side);
        if (device == RDCUCL_OK) CHECK(RestoreOrder[k] == side);
        CHECK(Outcomes[side] == (device != RDCUCL_OK ? device : side == fail ? RDCUCL_E_IO : RDCUCL_OK));
    }
    if (!cancel) {
        ClFhEnter(&Host, CLFH_ENT_WORK);
        for (k = 0; k < (ULONG)midi; k++) {
            child = RdcuAuFnMidi(Inst,k);
            s = RdcuMdWrite(child,0,note,3,&used);
            CHECK(s == ((device != RDCUCL_OK || 1UL + audio + k == fail) ? RDCUCL_E_GONE : RDCUCL_OK));
        }
        (void)RdcuAuFnClass.Work(Inst,&nb);
        if (audio && device == RDCUCL_OK && fail != 0) {
            CHECK(RdcuAuClStart(RdcuAuFnAudio(Inst),&start,&stream) == RDCUCL_OK);
            CHECK(RdcuAuClStop(RdcuAuFnAudio(Inst),stream) == RDCUCL_OK);
        }
        ClFhLeave(&Host, CLFH_ENT_WORK);
        ClFhEnter(&Host, CLFH_ENT_SUSPEND); CHECK((RdcuAuFnClass.Suspend(Inst) & ~RDCUCL_SUSPEND_QUIET) == 0); ClFhLeave(&Host, CLFH_ENT_SUSPEND);
        ClFhEnter(&Host, CLFH_ENT_RESUME); CHECK(RdcuAuFnClass.Resume(Inst,RDCUCL_RESUME_SAME) == RDCUCL_OK); ClFhLeave(&Host, CLFH_ENT_RESUME);
    }
    /* Host marks detach during reset, but enters it only after ResetEnd. */
    ClFhDetachBegin(&Host); ClFhEnter(&Host, CLFH_ENT_DETACH);
    RdcuAuFnClass.Detach(Inst); ClFhLeave(&Host, CLFH_ENT_DETACH);
    CHECK(ClFhMemLive == 0 && ClFhViolations() == 0 && FakeLe.Violations == 0);
    for (k = 0; k < (ULONG)ClFhViolations(); k++) {
        int svc, why;
        if (ClFhViolationAt((int)k,&svc,&why))
            printf("FAIL fake host: %s: %s\n",ClFhServiceName(svc),ClFhWhyName(why));
    }
    for (k = 0; k < FAKE_PIPES; k++) CHECK(!FakeLe.Pipes[k].InUse);
}
/* Bound dispatch uses instrumented children: no fake pipe limit hides
   the function table's own limit. Other cases use the real engines. */
static void TestBound(void)
{
    ULONG count, k;
    RDCUCL_STATUS st;
    BoundMode = 1;
    for (count = RDCUAU_FN_MIDI_MAX; count <= RDCUAU_FN_MIDI_MAX + 1; count++) {
        Make(0,(int)count,0);
        ClFhReset(); FakeLeReset(); ClFbBind();
        ClFhHostInit(&Host, NULL, 0);
        FakeLe.Config = Config; FakeLe.ConfigLength = Size;
        FakeLe.IfMask = (1UL << (count + 1)) - 1;
        BoundAttaches = BoundDetaches = 0; Inst = NULL;
        ClFhEnter(&Host, CLFH_ENT_ATTACH);
        st = RdcuAuFnClass.Attach(&Host,FakeLeDev(),0,&Inst);
        ClFhLeave(&Host, CLFH_ENT_ATTACH);
        if (count == RDCUAU_FN_MIDI_MAX) {
            CHECK(st == RDCUCL_OK && BoundAttaches == count);
            if (st == RDCUCL_OK) {
                CHECK(RdcuAuFnMidiCount(Inst) == count);
                for (k = 0; k < count; k++)
                    CHECK(RdcuAuFnMidi(Inst,k) == (RDCUCL_INST *)&BoundSlots[k + 1]);
                ClFhEnter(&Host, CLFH_ENT_DETACH);
                RdcuAuFnClass.Detach(Inst);
                ClFhLeave(&Host, CLFH_ENT_DETACH);
                CHECK(BoundDetaches == count);
            }
        } else {
            CHECK(st == RDCUCL_E_NOT_SUPPLIED && Inst == NULL && BoundAttaches == 0);
        }
        CHECK(ClFhMemLive == 0 && ClFhViolations() == 0);
    }
    BoundMode = 0;
}
/* A combined function must attach its MIDI member as well as audio.
   Keep this case ahead of streaming, where a missing child cannot run. */
static void TestMidiMember(void)
{
    RDCUCL_STATUS st;
    Make(1,1,0);
    ClFhReset(); FakeLeReset(); ClFbBind();
    ClFhHostInit(&Host, NULL, 0);
    FakeLe.Config = Config; FakeLe.ConfigLength = Size; FakeLe.IfMask = 7;
    BoundMode = 1; BoundAttaches = BoundDetaches = 0; Inst = NULL;
    ClFhEnter(&Host, CLFH_ENT_ATTACH);
    st = RdcuAuFnClass.Attach(&Host,FakeLeDev(),0,&Inst);
    ClFhLeave(&Host, CLFH_ENT_ATTACH);
    CHECK(st == RDCUCL_OK);
    CHECK(BoundAttaches == 1);
    if (st == RDCUCL_OK) {
        CHECK(RdcuAuFnAudio(Inst) != NULL);
        CHECK(RdcuAuFnMidiCount(Inst) == 1);
        CHECK(RdcuAuFnMidi(Inst,0) == (RDCUCL_INST *)&BoundSlots[2]);
        ClFhEnter(&Host, CLFH_ENT_DETACH);
        RdcuAuFnClass.Detach(Inst);
        ClFhLeave(&Host, CLFH_ENT_DETACH);
    }
    CHECK(BoundDetaches == 1);
    CHECK(ClFhMemLive == 0 && ClFhViolations() == 0 && FakeLe.Violations == 0);
    BoundMode = 0;
}
static ULONG WorkResult[2], WorkTime[2];
static ULONG WorkA(RDCUCL_INST *p, ULONG *n) { (void)p; *n = WorkTime[0]; return WorkResult[0]; }
static ULONG WorkM(RDCUCL_INST *p, ULONG *n) { (void)p; *n = WorkTime[1]; return WorkResult[1]; }
static void TestWork(void)
{
    AU_FUNCTION f;
    RDCUCL_CLASS a, m;
    ULONG x, y, nb, want, r, order;
    memset(&f,0,sizeof(f)); memset(&a,0,sizeof(a)); memset(&m,0,sizeof(m));
    a.Work = WorkA; m.Work = WorkM;
    f.Count = 2; f.Side[0].Class = &a; f.Side[1].Class = &m;
    for (order = 0; order < 2; order++) {
        WorkTime[0] = order ? 40 : 20; WorkTime[1] = order ? 20 : 40;
        for (x = 0; x <= 2; x++) for (y = 0; y <= 2; y++) {
            WorkResult[0] = x; WorkResult[1] = y; nb = 123;
            r = FnWork((RDCUCL_INST *)&f,&nb);
            want = x > y ? x : y;
            CHECK(r == want);
            CHECK(nb == (x == 0 && y == 0 ? 123 :
                x == 0 ? WorkTime[1] : y == 0 ? WorkTime[0] : 20));
        }
    }
}
static void TestStandaloneSetting(void)
{
    ULONG value;
    Make(0,1,0);
    ClFhReset(); FakeLeReset(); ClFbBind();
    ClFhHostInit(&Host, TestSettings + RDCUAU_FN_SET_MIDI_BASE, 1);
    FakeLe.Config = Config; FakeLe.ConfigLength = Size; FakeLe.IfMask = 3;
    ClFhEnter(&Host,CLFH_ENT_ATTACH);
    CHECK(RdcuMdClass.Attach(&Host,FakeLeDev(),1,&Inst) == RDCUCL_OK);
    ClFhLeave(&Host,CLFH_ENT_ATTACH);
    ClFhEnter(&Host,CLFH_ENT_WORK);
    CHECK(RdcuMdConfigGet(Inst,0,&value) == RDCUCL_OK && value == 73);
    ClFhLeave(&Host,CLFH_ENT_WORK);
    ClFhEnter(&Host,CLFH_ENT_DETACH); RdcuMdClass.Detach(Inst); ClFhLeave(&Host,CLFH_ENT_DETACH);
    CHECK(ClFhMemLive == 0 && ClFhViolations() == 0);
}
static void TestX4(const char *path, ULONG length, ULONG mask)
{
    RDCUCL_STATUS st;
    RDCUCL_INST *audio;
    RDCUAU_CL_INFO info;
    unsigned int byte;
    ULONG size = 0;
    FILE *file = fopen(path, "r");

    CHECK(file != NULL);
    if (!file)
        return;
    while (size < sizeof(Config) && fscanf(file, "%2x", &byte) == 1)
        Config[size++] = (UCHAR)byte;
    CHECK(size == length && feof(file) && !ferror(file));
    fclose(file);
    if (size != length)
        return;

    ClFhReset(); FakeLeReset(); ClFbBind();
    ClFhHostInit(&Host, NULL, 0);
    FakeLe.Config = Config; FakeLe.ConfigLength = size;
    FakeLe.IfMask = mask; FakeLe.Dev.Speed = RDCUCL_SPEED_HIGH;
    Inst = NULL;
    ClFhEnter(&Host, CLFH_ENT_ATTACH);
    st = RdcuAuFnClass.Attach(&Host, FakeLeDev(), 3, &Inst);
    ClFhLeave(&Host, CLFH_ENT_ATTACH);
    CHECK(st == RDCUCL_OK);
    if (st == RDCUCL_OK) {
        audio = RdcuAuFnAudio(Inst);
        CHECK(audio != NULL && RdcuAuFnMidiCount(Inst) == 0);
        if (audio != NULL) {
            RdcuAuClGetInfo(audio, &info);
            CHECK(info.Version == 2 && info.First == 3 && info.Control == 3 && info.Count == 4);
            CHECK(info.Desc->AltCount == 10);
        }
        ClFhEnter(&Host, CLFH_ENT_DETACH);
        RdcuAuFnClass.Detach(Inst);
        ClFhLeave(&Host, CLFH_ENT_DETACH);
    }
    CHECK(ClFhMemLive == 0 && ClFhViolations() == 0 && FakeLe.Violations == 0);
}
static void TestBadd(const UCHAR *config, ULONG length)
{
    RDCUCL_INST *audio;
    RDCUAU_CL_INFO info;
    RDCUCL_STATUS st;

    ClFhReset(); FakeLeReset(); ClFbBind();
    ClFhHostInit(&Host, TestSettings, sizeof(TestSettings) / sizeof(TestSettings[0]));
    FakeLe.Config = config; FakeLe.ConfigLength = length;
    FakeLe.IfMask = 7; FakeLe.Dev.Speed = RDCUCL_SPEED_HIGH;
    Inst = NULL;
    ClFhEnter(&Host, CLFH_ENT_ATTACH);
    st = RdcuAuFnClass.Attach(&Host, FakeLeDev(), 0, &Inst);
    ClFhLeave(&Host, CLFH_ENT_ATTACH);
    if (st != RDCUCL_OK)
        printf("BADD Attach returned %08lx\n", (unsigned long)st);
    CHECK(st == RDCUCL_OK);
    if (st == RDCUCL_OK) {
        audio = RdcuAuFnAudio(Inst);
        CHECK(audio != NULL && RdcuAuFnMidiCount(Inst) == 0);
        if (audio != NULL) {
            RdcuAuClGetInfo(audio, &info);
            CHECK(info.Version == 3 && info.Control == 0 && info.Count == 3);
            CHECK(info.Desc->Listed == 1 && info.Desc->AltCount == 2);
        }
        ClFhEnter(&Host, CLFH_ENT_DETACH);
        RdcuAuFnClass.Detach(Inst);
        ClFhLeave(&Host, CLFH_ENT_DETACH);
    }
    CHECK(ClFhMemLive == 0 && ClFhViolations() == 0 && FakeLe.Violations == 0);
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_ARGS(rdcuauftBody)
{
    static const UCHAR iad[] = {8, 0x0b, 0, 3, 1, 0x20, 0x30, 0};
    UCHAR withIad[sizeof(BaddXpModel) + sizeof(iad)];

    if (argc != 3) {
        printf("usage: rdcuauft <sbx4-xpconf.hex> <sbx4-config0.hex>\n");
        return 2;
    }
    TestX4(argv[1], 1044, 0x78);
    TestX4(argv[2], 1143, 0x7F);
    TestMidiMember();
    TestBadd(BaddXpModel, sizeof(BaddXpModel));
    memcpy(withIad, BaddXpModel, 9);
    memcpy(withIad + 9, iad, sizeof(iad));
    memcpy(withIad + 9 + sizeof(iad), BaddXpModel + 9, sizeof(BaddXpModel) - 9);
    withIad[2] = (UCHAR)sizeof(withIad);
    TestBadd(withIad, sizeof(withIad));
    if (Failures) goto done;
    TestWork();
    TestBound();
    TestStandaloneSetting();
    Case(1,1,256,RDCUCL_OK,0,0);
    Case(1,1,2,RDCUCL_OK,0,0);
    Case(1,1,0,RDCUCL_OK,0,0);
    Case(0,2,1,RDCUCL_OK,0,0);
    Case(1,1,256,RDCUCL_E_GONE,0,0);
    Case(1,1,256,RDCUCL_OK,1,0);
    Case(0,1,256,RDCUCL_OK,0,0);
    Case(0,1,1,RDCUCL_OK,0,0);
    Case(1,0,256,RDCUCL_OK,0,0);
    Case(0,1,256,RDCUCL_OK,0,1);
done:
    printf("rdcuauft: %d checks, %d failures\n",Checks,Failures);
    return Failures ? 1 : 0;
}
