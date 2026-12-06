/*
 * rdcumdte.c - the host test of the MIDI 1.0 core's engine
 * (src/class/midi/rdcumden.c; design record 0020, section 5; roadmap task
 * 7.9) on the fake host of the contract's beside edge (rdcuclfh.c) and a
 * fake lower edge of this file's own, with descriptors made up here.
 *
 * The fake lower edge keeps each pipe's transfers queued until the test
 * ends them; a STALL, and an error on the bus, halt the pipe, and a
 * transfer queued on a halted pipe is a fault of the engine's
 * (OnHalted), as is an operation in a context its comment in rdcuclle.h
 * does not allow or with the instance's lock held (Faults).
 *
 * The two defects of WINUSB 1.4-pre's MIDI (record 0017, sections 3.6 and
 * 3.8, item 7) are pinned: a stalled input that is never submitted again
 * (TestStalledIn) and a full output ring whose event is dropped with
 * success answered (TestOutRingFull). scripts/test-midi.ps1 gives each rule
 * to a copy of the engine, which these tests catch.
 *
 * A host test's code: it uses the C library.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "rdcuclfh.h"
#include "rdcuclfw.h"
#include "rdcumden.h"

static int checks;
static int failures;

static void Check(int ok, const char *what, int line)
{
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL line %d: %s\n", line, what);
    }
}
#define CHECK(x) Check((x) != 0, #x, __LINE__)

/* ------------------------------------------------------------------ */
/* The fake lower edge                                                */
/* ------------------------------------------------------------------ */

#define F_PIPES 8

struct RdcuClPipe {
    int             InUse;
    UCHAR           Addr;
    RDCUCL_PIPE_CAPS Caps;
    RDCUCL_XFER    *Q[4];
    ULONG           N;
    int             Halted;
    int             Draining;
    int             KeepOne;        /* the next drain keeps its oldest transfer */
    ULONG           Resets;
    ULONG           Cancels;
};

struct RdcuClDev {
    int Dummy;
};

static struct RdcuClDev Dev;
static struct RdcuClPipe Pipes[F_PIPES];
static const UCHAR *Cfg;
static ULONG CfgLen;
static ULONG Version;
static int Faults, OnHalted;
static ULONG Submits;
static RDCUCL_STATUS RefuseNext;    /* the next submit */
static RDCUCL_STATUS RefuseAll;     /* every submit, until 0 again */
static RDCUCL_STATUS ResetAnswer;   /* every pipe reset */
static int OpenFailAt;              /* the Nth open from now fails, 0 none */
static int Opens, Closes;
static ULONG SelIf, SelAlt;
static int Selects;
static RDCUCL_STATUS SelectAnswer;
static int Strings;                 /* string answers: 0 stall, 1 text, 2 timeout, 3 babble */
static int StringAsks;
static int CancelBusy;             /* RdcuClPipeCancel refused, as by a device reset's gate */
static int RaceOp;                 /* what another processor does inside the next submit */

static void Race(void);

static int MayRun(int work_only)
{
    int c = ClFhContext();

    if (ClFhLocksHeld() != 0 || (c != CLFH_CTX_WORK && (work_only || c != CLFH_CTX_DEFERRED))) {
        Faults++;
        return 0;
    }
    return 1;
}

ULONG RdcuClVersion(void)
{
    return Version;
}

RDCUCL_STATUS RdcuClDevInfo(RDCUCL_DEV *dev, RDCUCL_DEV_INFO *info)
{
    if (dev != &Dev)
        Faults++;
    memset(info, 0, sizeof(*info));
    info->Speed = RDCUCL_SPEED_HIGH;
    info->Device[0] = 18;
    info->Device[1] = 1;
    info->Device[14] = 1;
    info->Device[15] = 2;
    info->Config = Cfg;
    info->ConfigLength = CfgLen;
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuClDevControl(RDCUCL_DEV *dev, const UCHAR *setup, PVOID buffer,
                               ULONG length, ULONG timeout_ms, ULONG *bytes)
{
    static const char *text[] = { "", "Maker Works", "Maker Works Four Way", "", "Left", "Right" };
    UCHAR *b = (UCHAR *)buffer;
    const char *s;
    ULONG n;

    MayRun(1);
    *bytes = 0;
    if (dev != &Dev || setup[0] != 0x80 || setup[1] != 6 || setup[3] != 3 ||
        timeout_ms == 0 || length < (ULONG)(setup[6] | (setup[7] << 8))) {
        Faults++;
        return RDCUCL_E_PARAM;
    }
    StringAsks++;
    if (Strings == 0)
        return RDCUCL_E_STALL;
    if (Strings == 2)
        return RDCUCL_E_TIMEOUT;
    if (setup[2] == 0) {
        b[0] = 4; b[1] = 3; b[2] = 0x09; b[3] = 0x0C;
        if (Strings == 3)
            return RDCUCL_E_BABBLE;
        *bytes = 4;
        return RDCUCL_E_SHORT;
    }
    if (setup[4] != 0x09 || setup[5] != (Strings == 3 ? 0x04 : 0x0C) || setup[2] > 5)
        return RDCUCL_E_STALL;
    s = text[setup[2]];
    b[0] = (UCHAR)(2 + 2 * strlen(s));
    b[1] = 3;
    for (n = 0; s[n] != 0; n++) {
        b[2 + 2 * n] = (UCHAR)s[n];
        b[3 + 2 * n] = 0;
    }
    if (Strings == 3)
        return RDCUCL_E_BABBLE;
    *bytes = b[0];
    return RDCUCL_E_SHORT;
}

RDCUCL_STATUS RdcuClIfSelect(RDCUCL_DEV *dev, ULONG interface_number, ULONG alternate)
{
    MayRun(1);
    if (dev != &Dev)
        Faults++;
    Selects++;
    SelIf = interface_number;
    SelAlt = alternate;
    return SelectAnswer;
}

RDCUCL_STATUS RdcuClPipeOpen(RDCUCL_DEV *dev, const UCHAR *endpoint,
                             const RDCUCL_PIPE_CAPS *caps, RDCUCL_PIPE **pipe)
{
    int i;

    MayRun(1);
    if (dev != &Dev || endpoint < Cfg || endpoint + 7 > Cfg + CfgLen ||
        endpoint[1] != 5 || caps->Transfers == 0 || caps->Transfers > 4 ||
        caps->MaxLength == 0 || caps->MaxPackets != 0 || caps->Interval != 0)
        Faults++;
    if (OpenFailAt != 0 && --OpenFailAt == 0)
        return RDCUCL_E_NOMEM;
    for (i = 0; i < F_PIPES; i++)
        if (!Pipes[i].InUse) {
            memset(&Pipes[i], 0, sizeof(Pipes[i]));
            Pipes[i].InUse = 1;
            Pipes[i].Addr = endpoint[2];
            Pipes[i].Caps = *caps;
            *pipe = &Pipes[i];
            Opens++;
            return RDCUCL_OK;
        }
    return RDCUCL_E_NOMEM;
}

/* Ends the oldest transfer of a pipe, its completion in deferred context. */
static void End(RDCUCL_PIPE *p, RDCUCL_STATUS status, ULONG actual)
{
    RDCUCL_XFER *x = p->Q[0];
    ULONG i;
    int ctx = ClFhContext();

    p->N--;
    for (i = 0; i < p->N; i++)
        p->Q[i] = p->Q[i + 1];
    x->Status = status;
    x->Actual = actual;
    ClFhSetContext(CLFH_CTX_DEFERRED);
    x->Complete(x);
    ClFhSetContext(ctx);
}

static RDCUCL_STATUS Drain(RDCUCL_PIPE *p)
{
    RDCUCL_STATUS r = RDCUCL_OK;

    p->Draining = 1;
    while (p->N != 0) {
        if (p->KeepOne) {
            p->KeepOne = 0;
            r = RDCUCL_E_KEPT;
            End(p, RDCUCL_E_KEPT, 0);
        } else {
            End(p, RDCUCL_E_CANCELLED, 0);
        }
    }
    p->Draining = 0;
    return r;
}

RDCUCL_STATUS RdcuClPipeClose(RDCUCL_PIPE *pipe)
{
    RDCUCL_STATUS r;

    MayRun(1);
    if (!pipe->InUse)
        Faults++;
    r = Drain(pipe);
    pipe->InUse = 0;
    Closes++;
    return r;
}

RDCUCL_STATUS RdcuClPipeCancel(RDCUCL_PIPE *pipe)
{
    MayRun(1);
    if (!pipe->InUse)
        Faults++;
    if (CancelBusy)
        return RDCUCL_E_BUSY;
    pipe->Cancels++;
    return Drain(pipe);
}

RDCUCL_STATUS RdcuClPipeReset(RDCUCL_PIPE *pipe)
{
    RDCUCL_STATUS r;

    MayRun(1);
    if (!pipe->InUse)
        Faults++;
    pipe->Resets++;
    r = Drain(pipe);
    if (r != RDCUCL_OK)
        return r;
    if (ResetAnswer == RDCUCL_OK)
        pipe->Halted = 0;
    return ResetAnswer;
}

RDCUCL_STATUS RdcuClXferSubmit(RDCUCL_XFER *x)
{
    RDCUCL_PIPE *p = x->Pipe;

    if (!MayRun(0))
        return RDCUCL_E_PARAM;
    Race();
    Submits++;
    if (p == NULL || !p->InUse || x->Length == 0 || x->Length > p->Caps.MaxLength ||
        x->Complete == NULL || x->StreamId != 0) {
        Faults++;
        return RDCUCL_E_PARAM;
    }
    if (RefuseNext != RDCUCL_OK) {
        RDCUCL_STATUS r = RefuseNext;
        RefuseNext = RDCUCL_OK;
        return r;
    }
    if (RefuseAll != RDCUCL_OK)
        return RefuseAll;
    if (p->Draining)
        return RDCUCL_E_REFUSED;
    if (p->N >= p->Caps.Transfers) {
        Faults++;
        return RDCUCL_E_BUSY;
    }
    if (p->Halted)
        OnHalted++;
    p->Q[p->N++] = x;
    return RDCUCL_OK;
}

/* ------------------------------------------------------------------ */
/* Devices                                                            */
/* ------------------------------------------------------------------ */

/* Two cables on one pair of bulk endpoints, full speed; an audio control
   interface before. The external jacks' names are strings 4 and 5. */
static const UCHAR TwoCables[] = {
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

/* Two pairs: 0x02/0x82 with three cables, 0x03 with one cable (no IN), and
   an interrupt 0x84 with one; no jack descriptors, so no names. */
static const UCHAR TwoPairs[] = {
    9, 2, 85, 0, 1, 1, 0, 0x80, 50,
    9, 4, 2, 0, 4, 1, 3, 0, 0,
    7, 0x24, 1, 0, 1, 60, 0,
    7, 5, 0x02, 2, 0, 2, 0, 7, 0x25, 1, 3, 1, 2, 3,
    7, 5, 0x82, 2, 0, 2, 0, 7, 0x25, 1, 3, 4, 5, 6,
    9, 5, 0x03, 2, 16, 0, 0, 0, 0, 5, 0x25, 1, 1, 7,
    9, 5, 0x84, 3, 16, 0, 1, 0, 0, 9, 0x25, 1, 1, 8, 0, 0, 0, 0
};

/* Alternate 0 MIDI 2.0, alternate 1 MIDI 1.0 with one input only. */
static UCHAR AltOne[] = {
    9, 2, 53, 0, 1, 1, 0, 0x80, 50,
    9, 4, 1, 0, 0, 1, 3, 0, 0,
    7, 0x24, 1, 0, 2, 7, 0,
    9, 4, 1, 1, 1, 1, 3, 0, 0,
    7, 0x24, 1, 0, 1, 12, 0,
    7, 5, 0x81, 2, 64, 0, 0,
    5, 0x25, 1, 1, 3
};

static RDCUCL_HOST Host;
static RDCUCL_INST *Inst;
static ULONG NotBefore, WorkResult;

static void Start(const UCHAR *cfg, ULONG len)
{
    ClFhReset();
    ClFhHostInit(&Host, NULL, 0);
    memset(Pipes, 0, sizeof(Pipes));
    Cfg = cfg;
    CfgLen = len;
    Version = RDCUCL_CONTRACT_VERSION;
    RefuseNext = RefuseAll = ResetAnswer = SelectAnswer = RDCUCL_OK;
    Faults = OnHalted = OpenFailAt = Opens = Closes = Selects = 0;
    Submits = 0;
    Strings = 1;
    StringAsks = 0;
    Inst = NULL;
    ClFhSetClock(0xFFFFFF00UL);     /* the clock wraps inside every test */
}

static RDCUCL_STATUS Attach(ULONG ifn)
{
    RDCUCL_STATUS st;

    ClFhEnter(&Host, CLFH_ENT_ATTACH);
    st = RdcuMdClass.Attach(&Host, &Dev, ifn, &Inst);
    ClFhLeave(&Host, CLFH_ENT_ATTACH);
    return st;
}

static void Work(void)
{
    ClFhEnter(&Host, CLFH_ENT_WORK);
    WorkResult = RdcuMdClass.Work(Inst, &NotBefore);
    ClFhLeave(&Host, CLFH_ENT_WORK);
}

static void Deferred(void)
{
    ClFhEnter(&Host, CLFH_ENT_DEFERRED);
    RdcuMdClass.Deferred(Inst);
    ClFhLeave(&Host, CLFH_ENT_DEFERRED);
}

static void Advance(ULONG ms)
{
    ClFhSetClock(RdcuClClockMs() + ms);
}

static void Finish(int line)
{
    if (Inst != NULL) {
        ClFhEnter(&Host, CLFH_ENT_DETACH);
        RdcuMdClass.Detach(Inst);
        ClFhLeave(&Host, CLFH_ENT_DETACH);
    }
    Inst = NULL;
    Check(Opens == Closes, "every pipe closed", line);
    Check(ClFhMemLive == 0, "no memory left", line);
    Check(Faults == 0, "no lower-edge fault", line);
    Check(OnHalted == 0, "nothing submitted on a halted pipe", line);
    Check(ClFhViolations() == 0, "no violation of the beside edge", line);
}

static RDCUCL_PIPE *Pipe(UCHAR addr)
{
    int i;

    for (i = 0; i < F_PIPES; i++)
        if (Pipes[i].InUse && Pipes[i].Addr == addr)
            return &Pipes[i];
    printf("FAIL: no pipe %02x\n", addr);
    failures++;
    return &Pipes[0];
}

/* The device's side: an IN packet, an OUT packet taken, an error. */
static int In(UCHAR addr, const UCHAR *data, ULONG n)
{
    RDCUCL_PIPE *p = Pipe(addr);

    if (p->N == 0 || p->Halted)
        return 0;
    memcpy(p->Q[0]->Buffer, data, n);
    End(p, RDCUCL_OK, n);
    return 1;
}

static ULONG Out(UCHAR addr, UCHAR *data)
{
    RDCUCL_PIPE *p = Pipe(addr);
    ULONG n;

    if (p->N == 0 || p->Halted)
        return 0;
    n = p->Q[0]->Length;
    memcpy(data, p->Q[0]->Buffer, n);
    End(p, RDCUCL_OK, n);
    return n;
}

static void Error(UCHAR addr, RDCUCL_STATUS status)
{
    RDCUCL_PIPE *p = Pipe(addr);

    if (p->N == 0) {
        CHECK(p->N != 0);
        return;
    }
    if (status == RDCUCL_E_STALL || status == RDCUCL_E_IO)
        p->Halted = 1;
    End(p, status, 0);
}

static int Notes[2][32];

static void Told(PVOID context)
{
    (*(int *)context)++;
    if (ClFhContext() == CLFH_CTX_NONE || ClFhLocksHeld() != 0)
        Faults++;
}

static void Open(ULONG ifn)
{
    RDCUMD_INFO info;
    ULONG i;

    CHECK(Attach(ifn) == RDCUCL_OK);
    if (Inst == NULL)
        return;
    memset(Notes, 0, sizeof(Notes));
    ClFhSetContext(CLFH_CTX_WORK);
    RdcuMdGetInfo(Inst, &info);
    for (i = 0; i < info.Outputs; i++) {
        CHECK(RdcuMdBind(Inst, FALSE, i, Told, &Notes[0][i]) == RDCUCL_OK);
        CHECK(RdcuMdSetState(Inst, FALSE, i, RDCUMD_RUN) == RDCUCL_OK);
    }
    for (i = 0; i < info.Inputs; i++) {
        CHECK(RdcuMdBind(Inst, TRUE, i, Told, &Notes[1][i]) == RDCUCL_OK);
        CHECK(RdcuMdSetState(Inst, TRUE, i, RDCUMD_RUN) == RDCUCL_OK);
    }
    Work();
    ClFhSetContext(CLFH_CTX_WORK);
}

static ULONG Write(ULONG port, const UCHAR *b, ULONG n)
{
    ULONG used = 12345;
    RDCUCL_STATUS st = RdcuMdWrite(Inst, port, b, n, &used);

    CHECK(st == RDCUCL_OK && used <= n);
    return used;
}

static int Is(ULONG port, const UCHAR *want, ULONG n)
{
    UCHAR b[256];
    ULONG got = 0;

    if (RdcuMdRead(Inst, port, b, sizeof(b), &got) != RDCUCL_OK)
        return 0;
    return got == n && memcmp(b, want, n) == 0;
}

static RDCUMD_STATS Stats(void)
{
    RDCUMD_STATS s;

    RdcuMdGetStats(Inst, &s);
    return s;
}

static const UCHAR Note[3] = { 0x90, 0x3C, 0x40 };
static const UCHAR NoteIn[4] = { 0x09, 0x90, 0x3C, 0x40 };
static const UCHAR NoteIn1[4] = { 0x19, 0x90, 0x3C, 0x40 };

/* ------------------------------------------------------------------ */
/* Attach                                                             */
/* ------------------------------------------------------------------ */

static int NameIs(ULONG n, const char *want)
{
    unsigned short name[32];
    ULONG i;

    if (!RdcuMdGetName(Inst, n, name))
        return 0;
    for (i = 0; want[i] != 0; i++)
        if (name[i] != (unsigned char)want[i])
            return 0;
    return name[i] == 0;
}

static void TestAttach(void)
{
    static UCHAR copy[sizeof(TwoCables)];
    RDCUMD_INFO info;
    unsigned short name[32];
    int i, n;

    CHECK(RdcuMdClass.Version == RDCUCL_CONTRACT_VERSION);
    CHECK(RdcuMdClass.MatchCount == 1 && RdcuMdClass.Match[0].Class == 1 &&
          RdcuMdClass.Match[0].SubClass == 3);

    Start(TwoCables, sizeof(TwoCables));
    Open(1);
    RdcuMdGetInfo(Inst, &info);
    CHECK(info.Outputs == 2 && info.Inputs == 2 && info.Names == 2);
    CHECK(info.OutPipes == 1 && info.InPipes == 1);
    CHECK(info.Interface == 1 && info.Alternate == 0 && Selects == 0);
    CHECK(NameIs(0, "Four Way Left (RDC)") == 0);       /* it fits whole */
    CHECK(NameIs(0, "Maker Works Four Way Left (RDC)"));
    CHECK(NameIs(1, "Four Way Right (RDC)"));           /* too long: the maker off */
    CHECK(!RdcuMdGetName(Inst, 2, name));
    CHECK(Pipe(0x81)->Caps.Transfers == 2 && Pipe(0x81)->Caps.MaxLength == 64);
    CHECK(Pipe(0x01)->Caps.Transfers == 1 && Pipe(0x01)->Caps.MaxLength == 64);
    CHECK(Pipe(0x81)->N == 2 && Pipe(0x01)->N == 0);
    CHECK(RdcuMdSetState(Inst, FALSE, 2, RDCUMD_RUN) == RDCUCL_E_PARAM);
    CHECK(RdcuMdSetState(Inst, TRUE, 0, 3) == RDCUCL_E_PARAM);
    CHECK(RdcuMdBind(Inst, TRUE, 2, Told, NULL) == RDCUCL_E_PARAM);
    CHECK(RdcuMdLost(Inst, TRUE, 9) == 0);
    Finish(__LINE__);

    /* strings refused, and a device that answers none: named without */
    Start(TwoCables, sizeof(TwoCables));
    Strings = 0;
    Open(1);
    CHECK(NameIs(0, "USB MIDI MIDI 1 (RDC)") && NameIs(1, "USB MIDI MIDI 2 (RDC)"));
    Finish(__LINE__);
    Start(TwoCables, sizeof(TwoCables));
    Strings = 2;
    Open(1);
    CHECK(StringAsks == 1 && NameIs(0, "USB MIDI MIDI 1 (RDC)"));
    Finish(__LINE__);
    Start(TwoCables, sizeof(TwoCables));
    Strings = 3;
    Open(1);
    CHECK(StringAsks == 5 && NameIs(0, "USB MIDI MIDI 1 (RDC)") &&
          NameIs(1, "USB MIDI MIDI 2 (RDC)"));
    Finish(__LINE__);

    /* not this core's: the audio control interface, MIDI 2.0 only, another
       major of the contract */
    Start(TwoCables, sizeof(TwoCables));
    CHECK(Attach(0) != RDCUCL_OK && Inst == NULL);
    Finish(__LINE__);
    memcpy(copy, TwoCables, sizeof(copy));
    copy[9 + 9 + 9 + 9 + 4] = 2;
    Start(copy, sizeof(copy));
    CHECK(Attach(1) != RDCUCL_OK);
    Finish(__LINE__);
    Start(TwoCables, sizeof(TwoCables));
    Version = 0x00990000UL;
    CHECK(Attach(1) == RDCUCL_E_NOT_SUPPLIED);
    Finish(__LINE__);

    /* the MIDI 1.0 alternate of a function whose alternate 0 is not */
    Start(AltOne, sizeof(AltOne));
    Open(1);
    CHECK(Selects == 1 && SelIf == 1 && SelAlt == 1);
    RdcuMdGetInfo(Inst, &info);
    CHECK(info.Alternate == 1 && info.Outputs == 0 && info.Inputs == 1);
    CHECK(Pipe(0x81)->N == 2);
    Finish(__LINE__);
    Start(AltOne, sizeof(AltOne));
    SelectAnswer = RDCUCL_E_STALL;
    CHECK(Attach(1) == RDCUCL_E_STALL && Opens == 0);
    Finish(__LINE__);

    /* a packet larger than the engine's buffers is refused, not cut; the
       largest the buffers hold is taken */
    AltOne[45] = 8;
    Start(AltOne, sizeof(AltOne));
    AltOne[46] = 4;                 /* 1032 */
    CHECK(Attach(1) == RDCUCL_E_NOT_SUPPLIED && Opens == 0);
    Finish(__LINE__);
    AltOne[45] = 0;                 /* 1024 */
    Start(AltOne, sizeof(AltOne));
    Open(1);
    CHECK(Pipe(0x81)->Caps.MaxLength == 1024);
    Finish(__LINE__);
    AltOne[45] = 64;
    AltOne[46] = 0;

    /* every allocation and every open failing */
    for (i = 1; i < 20; i++) {
        Start(TwoCables, sizeof(TwoCables));
        ClFhMemFailAt = i;
        if (Attach(1) == RDCUCL_OK)
            break;
        CHECK(Opens == Closes);
        Finish(__LINE__);
    }
    CHECK(i == 7);                  /* three, two port arrays, the names */
    ClFhMemFailAt = 0;
    Finish(__LINE__);
    for (n = 1; n <= 4; n++) {
        Start(TwoPairs, sizeof(TwoPairs));
        OpenFailAt = n;
        CHECK(Attach(2) == RDCUCL_E_NOMEM);
        CHECK(Opens == n - 1);
        Finish(__LINE__);
    }
}

/* ------------------------------------------------------------------ */
/* Several cables and endpoints                                       */
/* ------------------------------------------------------------------ */

static void TestCables(void)
{
    static const UCHAR a[] = { 0x90, 1, 2, 0x90, 3, 4, 0x90, 5, 6 };
    static const UCHAR b[] = { 0xF0, 1, 2, 3, 0xF7 };
    static const UCHAR want[] = {
        0x09, 0x90, 1, 2,
        0x19, 0x90, 9, 9,   0x09, 0x90, 3, 4,
        0x09, 0x90, 5, 6,   0x14, 0xF0, 1, 2,
        0x16, 3, 0xF7, 0
    };
    static const UCHAR in[] = {
        0x09, 0x90, 0x3C, 0x40, 0x14, 0xF0, 1, 2, 0x0F, 0xF8, 0, 0,
        0x16, 3, 0xF7, 0, 0, 0, 0, 0, 0x29, 0x90, 1, 1
    };
    UCHAR got[512];
    RDCUMD_INFO info;
    ULONG n, k;

    Start(TwoCables, sizeof(TwoCables));
    Open(1);
    /* the first write goes alone; what is written while it is in flight is
       taken a packet of each port in turn, the first port of a turn
       changing at each */
    CHECK(Write(0, a, 3) == 3);
    CHECK(Pipe(0x01)->N == 1 && Pipe(0x01)->Q[0]->Length == 4);
    CHECK(Write(1, (const UCHAR *)"\x90\x09\x09", 3) == 3);
    CHECK(Write(1, b, 5) == 5);
    CHECK(Write(0, a + 3, 6) == 6);
    CHECK(Pipe(0x01)->N == 1);
    CHECK(Out(0x01, got) == 4 && memcmp(got, want, 4) == 0);
    n = Out(0x01, got);
    CHECK(n == 20 && memcmp(got, want + 4, 20) == 0);
    CHECK(Out(0x01, got) == 0);
    CHECK(Stats().TxBytes == 24 && Stats().TxXfers == 2 && Stats().OutLost == 0);
    CHECK(Notes[0][0] >= 2 && Notes[0][1] >= 1);

    /* a byte that is no MIDI is counted and the rest sent */
    CHECK(Write(1, (const UCHAR *)"\xF4\x90\x01\x02", 4) == 4);
    CHECK(Out(0x01, got) == 4 && memcmp(got, "\x19\x90\x01\x02", 4) == 0);
    CHECK(Stats().BadEvents == 1);

    /* input: each cable's events to its port in order, padding passed over,
       a cable the endpoint does not have counted */
    CHECK(In(0x81, in, sizeof(in)));
    CHECK(Is(0, (const UCHAR *)"\x90\x3C\x40\xF8", 4));
    CHECK(Is(1, (const UCHAR *)"\xF0\x01\x02\x03\xF7", 5));
    CHECK(Stats().BadEvents == 2 && Stats().RxBytes == sizeof(in));
    CHECK(Notes[1][0] == 1 && Notes[1][1] == 1);
    CHECK(Pipe(0x81)->N == 2);
    /* the two transfers take turns, more bytes than an event are ignored */
    CHECK(In(0x81, (const UCHAR *)"\x09\x90\x01\x02\x09\x90", 6));
    CHECK(In(0x81, NoteIn1, 4));
    CHECK(In(0x81, NoteIn, 0));
    CHECK(Is(0, (const UCHAR *)"\x90\x01\x02", 3) && Is(1, Note, 3));

    /* a port that does not run takes nothing and hears nothing */
    CHECK(RdcuMdSetState(Inst, TRUE, 1, RDCUMD_PAUSE) == RDCUCL_OK);
    CHECK(In(0x81, NoteIn1, 4) && In(0x81, NoteIn, 4));
    CHECK(RdcuMdSetState(Inst, TRUE, 1, RDCUMD_RUN) == RDCUCL_OK);
    CHECK(Is(1, Note, 0) && Is(0, Note, 3));
    CHECK(RdcuMdSetState(Inst, FALSE, 1, RDCUMD_PAUSE) == RDCUCL_OK);
    CHECK(Write(1, Note, 3) == 0 && Pipe(0x01)->N == 0);
    Finish(__LINE__);

    /* several endpoints: each port to its own, interrupt and bulk */
    Start(TwoPairs, sizeof(TwoPairs));
    Open(2);
    RdcuMdGetInfo(Inst, &info);
    CHECK(info.Outputs == 4 && info.Inputs == 4 && info.OutPipes == 2 && info.InPipes == 2);
    CHECK(NameIs(3, "Four Way MIDI 4 (RDC)") || NameIs(3, "Maker Works Four MIDI 4 (RDC)") ||
          NameIs(3, "Maker Works Four Way MIDI 4 (RDC)"));
    CHECK(Pipe(0x02)->Caps.MaxLength == 512 && Pipe(0x03)->Caps.MaxLength == 16);
    for (k = 0; k < 4; k++) {
        UCHAR m[3];

        m[0] = 0x90;
        m[1] = (UCHAR)k;
        m[2] = 7;
        CHECK(Write(k, m, 3) == 3);
    }
    CHECK(Out(0x02, got) == 4 && memcmp(got, "\x09\x90\x00\x07", 4) == 0);
    CHECK(Out(0x02, got) == 8);
    CHECK(memcmp(got, "\x19\x90\x01\x07\x29\x90\x02\x07", 8) == 0 ||
          memcmp(got, "\x29\x90\x02\x07\x19\x90\x01\x07", 8) == 0);
    CHECK(Out(0x03, got) == 4 && memcmp(got, "\x09\x90\x03\x07", 4) == 0);
    CHECK(In(0x84, NoteIn, 4) && In(0x82, (const UCHAR *)"\x29\x90\x3C\x40", 4));
    CHECK(Is(3, Note, 3) && Is(2, Note, 3) && Is(0, Note, 0) && Is(1, Note, 0));
    /* one pipe's stall does not hold the other's */
    Error(0x82, RDCUCL_E_STALL);
    CHECK(In(0x84, NoteIn, 4) && Is(3, Note, 3));
    CHECK(Write(0, Note, 3) == 3 && Out(0x02, got) == 4);
    /* an OUT packet of 16 bytes holds four events */
    for (k = 0; k < 6; k++)
        CHECK(Write(3, Note, 3) == 3);
    CHECK(Out(0x03, got) == 4 && Out(0x03, got) == 16 && Out(0x03, got) == 4);
    Finish(__LINE__);
}

/* ------------------------------------------------------------------ */
/* The stalled input (WINUSB 1.4-pre, the first)                      */
/* ------------------------------------------------------------------ */

static void TestStalledIn(void)
{
    ULONG k;

    Start(TwoCables, sizeof(TwoCables));
    Open(1);
    CHECK(In(0x81, NoteIn, 4) && Is(0, Note, 3));
    /* The pin: after a STALL the input goes on by itself, with no port
       turned off and on. The halt is cleared from work, the other transfer
       of the pipe ended by it and submitted again. */
    Error(0x81, RDCUCL_E_STALL);
    CHECK(Host.Wakes != 0 && Pipe(0x81)->N == 1 && Pipe(0x81)->Resets == 0);
    Work();
    CHECK(Pipe(0x81)->Resets == 1 && Pipe(0x81)->N == 2);
    CHECK(In(0x81, NoteIn, 4) && Is(0, Note, 3));
    CHECK(In(0x81, NoteIn1, 4) && Is(1, Note, 3));
    CHECK(Stats().Stalls == 1 && Stats().Errors == 0 && Stats().InLost == 0);

    /* both transfers of the pipe end stalled: one incident */
    Error(0x81, RDCUCL_E_STALL);
    Error(0x81, RDCUCL_E_STALL);
    Work();
    CHECK(Pipe(0x81)->Resets == 2 && Pipe(0x81)->N == 2 && Stats().Stalls == 2);
    CHECK(In(0x81, NoteIn, 4) && Is(0, Note, 3));

    /* an input that stalls again and again is tried at a pace and then
       given up, and its ports are told */
    Error(0x81, RDCUCL_E_STALL);
    Work();
    CHECK(Pipe(0x81)->N == 2 && WorkResult == RDCUCL_WORK_IDLE);
    Error(0x81, RDCUCL_E_STALL);
    Work();
    CHECK(Pipe(0x81)->N == 1 && WorkResult == RDCUCL_WORK_PASS_DONE);
    CHECK(NotBefore == RdcuClClockMs() + RDCUMD_RETRY_MS);
    Advance(RDCUMD_RETRY_MS - 1);
    Work();
    CHECK(Pipe(0x81)->N == 1);
    Advance(1);
    Work();
    CHECK(Pipe(0x81)->N == 2);
    Notes[1][0] = Notes[1][1] = 0;
    for (k = 2; k < RDCUMD_ERRORS_MAX - 1; k++) {
        Error(0x81, RDCUCL_E_STALL);
        Advance(RDCUMD_RETRY_MS);
        Work();
        CHECK(Pipe(0x81)->N == 2);
    }
    CHECK(Notes[1][0] == 0);
    Error(0x81, RDCUCL_E_STALL);
    CHECK(Notes[1][0] == 1 && Notes[1][1] == 1);
    Advance(RDCUMD_RETRY_MS);
    k = Pipe(0x81)->Resets;
    Work();
    CHECK(Pipe(0x81)->Resets == k && WorkResult == RDCUCL_WORK_IDLE);
    /* the output of the same device goes on */
    CHECK(Write(0, Note, 3) == 3 && Pipe(0x01)->N == 1);
    /* RUN tries it again */
    ClFhSetContext(CLFH_CTX_WORK);
    CHECK(RdcuMdSetState(Inst, TRUE, 0, RDCUMD_RUN) == RDCUCL_OK);
    Work();
    CHECK(Pipe(0x81)->N == 2 && In(0x81, NoteIn, 4) && Is(0, Note, 3));
    Finish(__LINE__);

    /* a halt that does not clear is tried again and given up */
    Start(TwoCables, sizeof(TwoCables));
    Open(1);
    ResetAnswer = RDCUCL_E_IO;
    Error(0x81, RDCUCL_E_STALL);
    for (k = 0; k < 30; k++) {
        Work();
        Advance(RDCUMD_RETRY_MS);
    }
    CHECK(Pipe(0x81)->Resets == RDCUMD_ERRORS_MAX - 1 && Pipe(0x81)->N == 0);
    ResetAnswer = RDCUCL_OK;
    Finish(__LINE__);
}

static void TestInErrors(void)
{
    ULONG k;

    /* another error waits its time, whatever the pipe's other transfer
       does meanwhile */
    Start(TwoCables, sizeof(TwoCables));
    Open(1);
    Error(0x81, RDCUCL_E_IO);
    Work();
    CHECK(Pipe(0x81)->Resets == 0 && WorkResult == RDCUCL_WORK_PASS_DONE);
    Advance(RDCUMD_RETRY_MS);
    Work();
    CHECK(Pipe(0x81)->Resets == 1 && Pipe(0x81)->N == 2 && Stats().Errors == 1);
    CHECK(In(0x81, NoteIn, 4) && Is(0, Note, 3));

    /* a cancel nobody asked for, and a refused submit, do not end the
       input either; the endpoint is not cleared for them */
    Error(0x81, RDCUCL_E_CANCELLED);
    Work();
    CHECK(Pipe(0x81)->N == 1 && WorkResult == RDCUCL_WORK_PASS_DONE);
    Advance(RDCUMD_RETRY_MS);
    Work();
    CHECK(Pipe(0x81)->N == 2 && Pipe(0x81)->Resets == 1);
    RefuseNext = RDCUCL_E_BUSY;
    CHECK(In(0x81, NoteIn, 4) && Is(0, Note, 3));
    CHECK(Pipe(0x81)->N == 1);
    CHECK(In(0x81, NoteIn, 4) && Is(0, Note, 3));
    CHECK(Pipe(0x81)->N == 0);
    Work();
    CHECK(Pipe(0x81)->N == 0);
    Advance(RDCUMD_RETRY_MS);
    Work();
    CHECK(Pipe(0x81)->N == 2 && Pipe(0x81)->Resets == 1);
    /* refused for ever: given up */
    RefuseAll = RDCUCL_E_REFUSED;
    Submits = 0;
    CHECK(In(0x81, NoteIn, 4) && In(0x81, NoteIn, 4));
    for (k = 0; k < 30; k++) {
        Advance(RDCUMD_RETRY_MS);
        Work();
    }
    CHECK(Submits == RDCUMD_ERRORS_MAX + 1);    /* the good transfer between them ends the first row */
    RefuseAll = RDCUCL_OK;
    Finish(__LINE__);

    /* the device leaves */
    Start(TwoCables, sizeof(TwoCables));
    Open(1);
    Notes[1][0] = 0;
    Error(0x81, RDCUCL_E_GONE);
    CHECK(Notes[1][0] == 1);
    Advance(1000);
    Work();
    CHECK(Pipe(0x81)->Resets == 0 && Pipe(0x81)->N == 1);
    CHECK(RdcuMdSetState(Inst, TRUE, 0, RDCUMD_RUN) == RDCUCL_E_GONE);
    CHECK(RdcuMdSetState(Inst, TRUE, 0, RDCUMD_STOP) == RDCUCL_OK);
    {
        ULONG used = 5;
        CHECK(RdcuMdWrite(Inst, 0, Note, 3, &used) == RDCUCL_E_GONE && used == 0);
    }
    Finish(__LINE__);
}

/* ------------------------------------------------------------------ */
/* The full rings (WINUSB 1.4-pre, the second)                        */
/* ------------------------------------------------------------------ */

static UCHAR Long[20000], Back[20000];

static void TestOutRingFull(void)
{
    UCHAR got[512], data[3];
    ULONG at, n, used, k, back = 0, rounds = 0;

    Start(TwoCables, sizeof(TwoCables));
    Open(1);
    /* The pin: a SysEx far longer than the ring, written as a client would
       (what was not taken written again when there is room), arrives
       whole; a write past the room says how much was taken, and neither
       drops nor answers success for the rest. */
    Long[0] = 0xF0;
    for (k = 1; k < sizeof(Long) - 1; k++)
        Long[k] = (UCHAR)(k % 127);
    Long[sizeof(Long) - 1] = 0xF7;
    at = Write(0, Long, sizeof(Long));
    CHECK(at == RDCUMD_RING);
    /* the first transfer's bytes have left the ring: room for them */
    n = Write(0, Long + at, sizeof(Long) - at);
    CHECK(n == 48);
    at += n;
    CHECK(Write(0, Long + at, sizeof(Long) - at) == 0);
    /* the other cable is not held up by it */
    CHECK(Write(1, Note, 3) == 3);
    Notes[0][0] = 0;
    while ((n = Out(0x01, got)) != 0 && rounds++ < 4000) {
        for (k = 0; k < n; k += 4) {
            ULONG c = got[k] & 15, m;

            if ((got[k] >> 4) == 1) {
                CHECK(memcmp(got + k, "\x19\x90\x3C\x40", 4) == 0 && rounds == 2);
                continue;
            }
            m = c == 5 ? 1 : c == 6 ? 2 : 3;
            for (used = 0; used < m && back < sizeof(Back); used++)
                Back[back++] = got[k + 1 + used];
        }
        if (at < sizeof(Long))
            at += Write(0, Long + at, sizeof(Long) - at);
    }
    CHECK(at == sizeof(Long) && back == sizeof(Long));
    CHECK(memcmp(Long, Back, sizeof(Long)) == 0);
    CHECK(Notes[0][0] > 100);
    CHECK(RdcuMdLost(Inst, FALSE, 0) == 0 && Stats().OutLost == 0);

    /* a partial write takes a multiple of four, a whole one any size */
    CHECK(Write(0, Note, 3) == 3);
    for (k = 0; k < 1365; k++)
        CHECK(Write(0, Note, 3) == 3);
    CHECK(Write(0, Note, 3) == 0);      /* one byte of room */
    CHECK(Write(0, Note, 1) == 1);
    CHECK(Write(0, Note, 1) == 0);
    (void)data;
    Finish(__LINE__);
}

static void TestInRingFull(void)
{
    UCHAR pk[64], b[64];
    ULONG k, n, got, total = 0, lost;

    Start(TwoCables, sizeof(TwoCables));
    Open(1);
    for (k = 0; k < 64; k += 4)
        memcpy(pk + k, NoteIn, 4);
    for (k = 0; k < 85; k++)            /* 85 * 48 = 4080: room for 5 more events */
        CHECK(In(0x81, pk, 64));
    CHECK(RdcuMdLost(Inst, TRUE, 0) == 0);
    Notes[1][0] = 0;
    CHECK(In(0x81, pk, 64));
    lost = RdcuMdLost(Inst, TRUE, 0);
    CHECK(lost == 11 && Stats().InLost == 11 && Notes[1][0] == 1);
    /* a loss alone is told too, and one byte of an event never stands in
       the ring without the rest */
    CHECK(In(0x81, NoteIn, 4) && RdcuMdLost(Inst, TRUE, 0) == 12 && Notes[1][0] == 2);
    /* the other cable of the endpoint is not held up, nor the pipe */
    CHECK(In(0x81, NoteIn1, 4) && Is(1, Note, 3) && RdcuMdLost(Inst, TRUE, 1) == 0);
    CHECK(Pipe(0x81)->N == 2);
    for (;;) {
        CHECK(RdcuMdRead(Inst, 0, b, 7, &got) == RDCUCL_OK);
        if (got == 0)
            break;
        for (n = 0; n < got; n++)
            CHECK(b[n] == Note[(total + n) % 3]);
        total += got;
    }
    CHECK(total == 4095);
    CHECK(In(0x81, NoteIn, 4) && Is(0, Note, 3) && RdcuMdLost(Inst, TRUE, 0) == 12);
    Finish(__LINE__);
}

/* ------------------------------------------------------------------ */
/* Output errors                                                      */
/* ------------------------------------------------------------------ */

static int Again;

static void WriteAgain(PVOID context)
{
    ULONG used;

    (void)context;
    if (Again != 0 && RdcuMdLost(Inst, FALSE, 0) == 3) {
        Again = 0;
        CHECK(RdcuMdWrite(Inst, 0, Note, 3, &used) == RDCUCL_OK && used == 3);
    }
}

static void TestOutErrors(void)
{
    UCHAR got[512];
    ULONG used, k, LostBefore;

    /* a STALL took nothing: the same packets again, then what followed */
    Start(TwoCables, sizeof(TwoCables));
    Open(1);
    CHECK(Write(0, Note, 3) == 3);
    Error(0x01, RDCUCL_E_STALL);
    CHECK(Write(1, Note, 3) == 3);
    CHECK(Pipe(0x01)->N == 0);              /* a write does not overtake the halt */
    Work();
    CHECK(Pipe(0x01)->Resets == 1);
    CHECK(Out(0x01, got) == 4 && memcmp(got, NoteIn, 4) == 0);
    CHECK(Out(0x01, got) == 4 && memcmp(got, NoteIn1, 4) == 0);
    CHECK(Stats().OutLost == 0 && Stats().Stalls == 1);

    /* a refused submit is kept as well, with no clear */
    RefuseNext = RDCUCL_E_NOMEM;
    CHECK(Write(0, Note, 3) == 3 && Pipe(0x01)->N == 0);
    Work();
    CHECK(Pipe(0x01)->N == 0);
    Advance(RDCUMD_RETRY_MS);
    Work();
    CHECK(Pipe(0x01)->Resets == 1 && Out(0x01, got) == 4);

    /* an error of the bus may have been taken: not sent twice, told */
    Notes[0][0] = 0;
    CHECK(Write(0, Note, 3) == 3);
    Error(0x01, RDCUCL_E_IO);
    CHECK(RdcuMdLost(Inst, FALSE, 0) == 1 && RdcuMdLost(Inst, FALSE, 1) == 0);
    CHECK(Notes[0][0] == 2);                /* taken from the ring, then lost */
    Work();
    CHECK(Pipe(0x01)->Resets == 1);
    Advance(RDCUMD_RETRY_MS);
    Work();
    CHECK(Pipe(0x01)->Resets == 2 && Pipe(0x01)->N == 0);
    CHECK(Write(0, Note, 3) == 3 && Out(0x01, got) == 4);

    /* a transfer ended short */
    CHECK(Write(0, Note, 3) == 3 && Write(1, Note, 3) == 3 && Write(1, Note, 3) == 3);
    CHECK(Out(0x01, got) == 4 && Pipe(0x01)->Q[0]->Length == 8);
    End(Pipe(0x01), RDCUCL_OK, 4);
    CHECK(RdcuMdLost(Inst, FALSE, 1) == 1 && Pipe(0x01)->N == 0);

    /* a device that takes nothing: cancelled after its time, not before;
       the next bytes go on */
    Host.TimerPending = FALSE;
    CHECK(Write(0, Note, 3) == 3 && Write(0, Note, 3) == 3);
    CHECK(Host.TimerPending && Host.TimerDue == RdcuClClockMs() + RDCUMD_OUT_MS);
    Advance(RDCUMD_OUT_MS - 1);
    Host.Wakes = 0;
    Host.TimerPending = FALSE;
    Deferred();
    CHECK(Host.Wakes == 0 && Host.TimerPending && Host.TimerDue == RdcuClClockMs() + 1);
    Work();
    CHECK(Pipe(0x01)->Cancels == 0);
    Advance(1);
    Deferred();
    CHECK(Host.Wakes == 1);
    Work();
    CHECK(Pipe(0x01)->Cancels == 1 && Pipe(0x01)->N == 1);
    CHECK(Stats().Timeouts == 1 && RdcuMdLost(Inst, FALSE, 0) == 2);
    CHECK(Out(0x01, got) == 4);

    /* a client that writes as soon as it is told of the loss, the cancel
       still running: its bytes wait for the cancel's end */
    CHECK(RdcuMdBind(Inst, FALSE, 0, WriteAgain, NULL) == RDCUCL_OK);
    CHECK(Write(1, Note, 3) == 3 && Pipe(0x01)->N == 1);
    Submits = 0;
    Again = 1;
    CHECK(Write(0, Note, 3) == 3);
    Advance(RDCUMD_OUT_MS);
    Work();
    CHECK(Stats().Timeouts == 2 && Again == 1);
    Advance(RDCUMD_OUT_MS);
    Submits = 0;
    Work();                                 /* port 0's, told of its own loss */
    CHECK(Again == 0 && Stats().Timeouts == 3 && Submits == 1 && Stats().Errors == 3);
    CHECK(Out(0x01, got) == 4);
    CHECK(RdcuMdBind(Inst, FALSE, 0, Told, &Notes[0][0]) == RDCUCL_OK);
    LostBefore = RdcuMdLost(Inst, FALSE, 1);

    /* stalled for ever: given up, what it held counted, then RUN again */
    CHECK(Write(1, Note, 3) == 3);
    Notes[0][0] = Notes[0][1] = 0;
    for (k = 0; k < RDCUMD_ERRORS_MAX - 1; k++) {
        Error(0x01, RDCUCL_E_STALL);
        Advance(RDCUMD_RETRY_MS);
        Work();
    }
    CHECK(RdcuMdLost(Inst, FALSE, 1) == LostBefore && Pipe(0x01)->N == 1);
    Error(0x01, RDCUCL_E_STALL);
    CHECK(RdcuMdLost(Inst, FALSE, 1) == LostBefore + 1 && Notes[0][0] != 0 && Notes[0][1] != 0);
    CHECK(RdcuMdWrite(Inst, 0, Note, 3, &used) == RDCUCL_E_GONE && used == 0);
    ClFhSetContext(CLFH_CTX_WORK);
    CHECK(RdcuMdSetState(Inst, FALSE, 0, RDCUMD_RUN) == RDCUCL_OK);
    Work();
    CHECK(Write(0, Note, 3) == 3 && Out(0x01, got) == 4);
    Finish(__LINE__);
}

/* ------------------------------------------------------------------ */
/* Stop and pause                                                     */
/* ------------------------------------------------------------------ */

static int HookAt, HookRuns;
static RDCUCL_STATUS HookStatus;

static void Hook(RDCUCL_HOST *host, PVOID context)
{
    (void)host;
    (void)context;
    if (++HookRuns == HookAt && Pipe(0x01)->N != 0) {
        if (HookStatus == RDCUCL_OK)
            End(Pipe(0x01), RDCUCL_OK, Pipe(0x01)->Q[0]->Length);
        else
            Error(0x01, HookStatus);
    }
}

static void TestStop(void)
{
    UCHAR got[512];

    Start(TwoCables, sizeof(TwoCables));
    Open(1);
    Host.WaitHook = Hook;
    /* STOP waits for the transfer that holds the port's bytes, and drops
       the rest; a message cut in two does not leak into the next */
    CHECK(Write(0, Note, 3) == 3 && Write(0, Note, 2) == 2 && Write(1, Note, 3) == 3);
    HookRuns = 0; HookAt = 5; HookStatus = RDCUCL_OK;
    CHECK(RdcuMdSetState(Inst, FALSE, 0, RDCUMD_STOP) == RDCUCL_OK);
    CHECK(HookRuns == 5);
    CHECK(Pipe(0x01)->N == 1);              /* the other port's, going on */
    CHECK(Out(0x01, got) == 4 && memcmp(got, NoteIn1, 4) == 0);
    CHECK(RdcuMdSetState(Inst, FALSE, 0, RDCUMD_RUN) == RDCUCL_OK);
    CHECK(Write(0, (const UCHAR *)"\x41", 1) == 1 && Pipe(0x01)->N == 0);
    CHECK(Stats().BadEvents == 1);

    /* PAUSE keeps what is queued */
    CHECK(Write(0, Note, 3) == 3 && Write(0, Note, 3) == 3);
    HookRuns = 0; HookAt = 1;
    CHECK(RdcuMdSetState(Inst, FALSE, 0, RDCUMD_PAUSE) == RDCUCL_OK);
    CHECK(Pipe(0x01)->N == 0);
    CHECK(RdcuMdSetState(Inst, FALSE, 0, RDCUMD_RUN) == RDCUCL_OK);
    Work();
    CHECK(Out(0x01, got) == 4);

    /* a device that takes nothing: the stop ends in its time */
    CHECK(Write(0, Note, 3) == 3);
    HookRuns = 0; HookAt = 0;
    CHECK(RdcuMdSetState(Inst, FALSE, 0, RDCUMD_STOP) == RDCUCL_OK);
    CHECK(HookRuns <= (int)RDCUMD_OUT_MS + 1 && Pipe(0x01)->N == 0 && Pipe(0x01)->Cancels == 1);
    CHECK(Stats().Timeouts == 1);
    ClFhSetContext(CLFH_CTX_WORK);
    CHECK(RdcuMdSetState(Inst, FALSE, 0, RDCUMD_RUN) == RDCUCL_OK);

    /* stopped while a stalled transfer waits to be sent again: the port's
       packets are dropped, the other's sent */
    CHECK(Write(0, Note, 3) == 3 && Write(1, Note, 3) == 3 && Write(0, Note, 3) == 3);
    CHECK(Out(0x01, got) == 4 && Pipe(0x01)->Q[0]->Length == 8);
    HookRuns = 0; HookAt = 2; HookStatus = RDCUCL_E_STALL;
    CHECK(RdcuMdSetState(Inst, FALSE, 0, RDCUMD_STOP) == RDCUCL_OK);
    CHECK(RdcuMdLost(Inst, FALSE, 0) == 1);     /* the timeout's, not these */
    Work();
    CHECK(Out(0x01, got) == 4 && memcmp(got, NoteIn1, 4) == 0);
    ClFhSetContext(CLFH_CTX_WORK);
    CHECK(RdcuMdSetState(Inst, FALSE, 0, RDCUMD_RUN) == RDCUCL_OK);
    /* paused then: they are lost, and told */
    CHECK(Write(0, Note, 3) == 3);
    HookRuns = 0; HookAt = 2;
    CHECK(RdcuMdSetState(Inst, FALSE, 0, RDCUMD_PAUSE) == RDCUCL_OK);
    CHECK(RdcuMdLost(Inst, FALSE, 0) == 2);
    Work();
    CHECK(Pipe(0x01)->N == 0);

    /* input: STOP drops what was received */
    CHECK(In(0x81, NoteIn, 4));
    CHECK(RdcuMdSetState(Inst, TRUE, 0, RDCUMD_STOP) == RDCUCL_OK);
    CHECK(RdcuMdSetState(Inst, TRUE, 0, RDCUMD_RUN) == RDCUCL_OK);
    CHECK(Is(0, Note, 0));

    /* a notification taken away does not run again */
    CHECK(RdcuMdBind(Inst, TRUE, 0, NULL, NULL) == RDCUCL_OK);
    Notes[1][0] = 0;
    CHECK(In(0x81, NoteIn, 4) && Notes[1][0] == 0 && Is(0, Note, 3));
    Finish(__LINE__);

    /* being detached, a stop does not wait */
    Start(TwoCables, sizeof(TwoCables));
    Open(1);
    Host.WaitHook = Hook;
    CHECK(Write(0, Note, 3) == 3);
    Host.Cancelled = TRUE;
    HookRuns = 0; HookAt = 0;
    CHECK(RdcuMdSetState(Inst, FALSE, 0, RDCUMD_STOP) == RDCUCL_OK && HookRuns == 0);
    CHECK(Pipe(0x01)->N == 0 && Pipe(0x01)->Cancels == 1);  /* and the transfer is the engine's again */
    CHECK(RdcuMdLost(Inst, FALSE, 0) == 1);
    Finish(__LINE__);

    /* nor does it return while a device reset that refuses its cancel has
       not drained the pipe */
    Start(TwoCables, sizeof(TwoCables));
    Open(1);
    Host.WaitHook = Hook;
    CHECK(Write(0, Note, 3) == 3);
    CancelBusy = 1;
    HookRuns = 0; HookAt = (int)RDCUMD_OUT_MS + 5; HookStatus = RDCUCL_E_CANCELLED;
    CHECK(RdcuMdSetState(Inst, FALSE, 0, RDCUMD_STOP) == RDCUCL_OK);
    CHECK(HookRuns == HookAt && Pipe(0x01)->N == 0);
    CancelBusy = 0;
    Finish(__LINE__);
}

/* ------------------------------------------------------------------ */
/* Kept transfers, the device reset, suspend                          */
/* ------------------------------------------------------------------ */

/* A wait hook that ends the program when a wait does not end: an engine
   that waits for ever is a failure, not a hang. */
static void Bounded(RDCUCL_HOST *host, PVOID context)
{
    (void)host;
    (void)context;
    if (++HookRuns > 100000) {
        printf("FAIL: a wait that does not end\n");
        printf("rdcumdte: %d checks, %d failures\n", checks, failures + 1);
        exit(1);
    }
}

static void TestKept(void)
{
    ULONG k, used;

    /* kept at the detach: the memory stays, the engine ends */
    Start(TwoCables, sizeof(TwoCables));
    Open(1);
    Pipe(0x81)->KeepOne = 1;
    ClFhEnter(&Host, CLFH_ENT_DETACH);
    RdcuMdClass.Detach(Inst);
    ClFhLeave(&Host, CLFH_ENT_DETACH);
    CHECK(Opens == Closes && ClFhMemLive == 1 && Faults == 0);
    Inst = NULL;

    /* kept by a clear: the pipe ends for good, the other goes on */
    Start(TwoCables, sizeof(TwoCables));
    Open(1);
    Error(0x81, RDCUCL_E_STALL);
    Pipe(0x81)->KeepOne = 1;
    Work();
    k = Submits;
    CHECK(RdcuMdSetState(Inst, TRUE, 0, RDCUMD_RUN) == RDCUCL_OK);
    Advance(1000);
    Work();
    CHECK(Pipe(0x81)->N == 0 && Submits == k);
    CHECK(Write(0, Note, 3) == 3 && Pipe(0x01)->N == 1);
    /* and an OUT transfer kept by its cancel */
    Pipe(0x01)->KeepOne = 1;
    Advance(RDCUMD_OUT_MS);
    Work();
    CHECK(RdcuMdLost(Inst, FALSE, 0) == 1);
    CHECK(RdcuMdWrite(Inst, 0, Note, 3, &used) == RDCUCL_E_GONE);
    Work();
    CHECK(Pipe(0x01)->N == 0);
    /* a stop and a pause of its ports return: the kept transfer is never
       waited for */
    Host.WaitHook = Bounded;
    HookRuns = 0;
    CHECK(RdcuMdSetState(Inst, FALSE, 0, RDCUMD_PAUSE) == RDCUCL_OK);
    CHECK(RdcuMdSetState(Inst, FALSE, 1, RDCUMD_STOP) == RDCUCL_OK);
    CHECK(RdcuMdSetState(Inst, FALSE, 0, RDCUMD_STOP) == RDCUCL_OK);
    CHECK(HookRuns == 0 && Pipe(0x01)->Cancels == 1);
    Host.WaitHook = NULL;
    ClFhEnter(&Host, CLFH_ENT_DETACH);
    RdcuMdClass.Detach(Inst);
    ClFhLeave(&Host, CLFH_ENT_DETACH);
    CHECK(Opens == Closes && ClFhMemLive == 1 && Faults == 0 && ClFhViolations() == 0);
    Inst = NULL;
}

/* A device reset, as an adapter runs it around the core's entries. */
static void Reset(RDCUCL_STATUS port)
{
    RDCUCL_STATUS st = port;
    int i;

    ClFhEnter(&Host, CLFH_ENT_WORK);
    CHECK(ClFhDevResetBegin(&Host));
    ClFhEnter(&Host, CLFH_ENT_RESET_BEGIN);
    RdcuMdClass.ResetBegin(Inst);
    ClFhLeave(&Host, CLFH_ENT_RESET_BEGIN);
    for (i = 0; i < F_PIPES; i++)
        if (Pipes[i].InUse) {
            (void)Drain(&Pipes[i]);
            Pipes[i].InUse = 0;
            Closes++;
        }
    if (st == RDCUCL_OK) {
        ClFhEnter(&Host, CLFH_ENT_RESET_RESTORE);
        st = RdcuMdClass.ResetRestore(Inst);
        ClFhLeave(&Host, CLFH_ENT_RESET_RESTORE);
    }
    ClFhEnter(&Host, CLFH_ENT_RESET_END);
    RdcuMdClass.ResetEnd(Inst, st);
    ClFhLeave(&Host, CLFH_ENT_RESET_END);
    ClFhDevResetEnd(&Host);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    ClFhSetContext(CLFH_CTX_WORK);
}

static void TestReset(void)
{
    UCHAR got[512];
    ULONG used;

    Start(AltOne, sizeof(AltOne));
    Open(1);
    Reset(RDCUCL_OK);
    CHECK(Selects == 2);                    /* the alternate again */
    Work();
    CHECK(Pipe(0x81)->N == 2);
    Finish(__LINE__);

    Start(TwoCables, sizeof(TwoCables));
    Open(1);
    CHECK(Write(0, Note, 3) == 3 && Write(0, Note, 3) == 3);
    Error(0x81, RDCUCL_E_STALL);
    Reset(RDCUCL_OK);
    CHECK(RdcuMdLost(Inst, FALSE, 0) == 1); /* the one in flight, told */
    CHECK(Pipe(0x81)->N == 0);              /* not from a reset entry */
    Work();
    CHECK(Pipe(0x81)->N == 2 && Pipe(0x81)->Resets == 0);
    CHECK(Out(0x01, got) == 4);             /* what was still queued */
    CHECK(In(0x81, NoteIn, 4) && Is(0, Note, 3));
    /* a restore that fails, and a reset that does */
    OpenFailAt = 2;
    Reset(RDCUCL_OK);
    CHECK(Opens == Closes);
    CHECK(RdcuMdWrite(Inst, 0, Note, 3, &used) == RDCUCL_E_GONE);
    Work();
    CHECK(RdcuMdSetState(Inst, FALSE, 0, RDCUMD_RUN) == RDCUCL_OK);
    Work();
    CHECK(RdcuMdWrite(Inst, 0, Note, 3, &used) == RDCUCL_E_GONE);
    Reset(RDCUCL_OK);                       /* and the next one brings it back */
    Work();
    CHECK(Write(0, Note, 3) == 3 && Out(0x01, got) == 4 && Pipe(0x81)->N == 2);
    Reset(RDCUCL_E_GONE);
    CHECK(Opens == Closes && RdcuMdSetState(Inst, FALSE, 0, RDCUMD_RUN) == RDCUCL_E_GONE);
    Finish(__LINE__);
}

/* Once for each hint: the MIDI core resumes the same way whatever it is
   told (record 0033, question 649). */
static void TestSuspendHint(ULONG hint)
{
    UCHAR got[512];

    Start(TwoCables, sizeof(TwoCables));
    Open(1);
    CHECK(Write(0, Note, 3) == 3 && Write(0, Note, 3) == 3);
    ClFhEnter(&Host, CLFH_ENT_SUSPEND);
    CHECK(RdcuMdClass.Suspend(Inst) == RDCUCL_SUSPEND_QUIET);
    ClFhLeave(&Host, CLFH_ENT_SUSPEND);
    ClFhSetContext(CLFH_CTX_WORK);
    CHECK(Pipe(0x81)->N == 0 && Pipe(0x01)->N == 0);
    CHECK(RdcuMdLost(Inst, FALSE, 0) == 1 && Stats().Errors == 0);
    CHECK(Write(0, Note, 3) == 3);          /* queued */
    Work();
    CHECK(Pipe(0x81)->N == 0 && Pipe(0x01)->N == 0);
    ClFhEnter(&Host, CLFH_ENT_RESUME);
    CHECK(RdcuMdClass.Resume(Inst, hint) == RDCUCL_OK);
    ClFhLeave(&Host, CLFH_ENT_RESUME);
    Work();
    CHECK(Pipe(0x81)->N == 2 && Pipe(0x81)->Resets == 0);
    CHECK(Out(0x01, got) == 8);
    Finish(__LINE__);
}

static void TestSuspend(void)
{
    TestSuspendHint(RDCUCL_RESUME_SAME);
    TestSuspendHint(RDCUCL_RESUME_KEPT);
    TestSuspendHint(RDCUCL_RESUME_LOST);

    /* A transfer kept by the suspend's cancel: not QUIET, and not at a
       later suspend either, the kept transfer still the layer below's. */
    Start(TwoCables, sizeof(TwoCables));
    Open(1);
    Pipe(0x81)->KeepOne = 1;
    ClFhEnter(&Host, CLFH_ENT_SUSPEND);
    CHECK(RdcuMdClass.Suspend(Inst) == 0);
    ClFhLeave(&Host, CLFH_ENT_SUSPEND);
    ClFhEnter(&Host, CLFH_ENT_SUSPEND);
    CHECK(RdcuMdClass.Suspend(Inst) == 0);
    ClFhLeave(&Host, CLFH_ENT_SUSPEND);
    ClFhEnter(&Host, CLFH_ENT_DETACH);
    RdcuMdClass.Detach(Inst);
    ClFhLeave(&Host, CLFH_ENT_DETACH);
    CHECK(Opens == Closes && ClFhMemLive == 1 && Faults == 0);
    Inst = NULL;
}

/* ------------------------------------------------------------------ */
/* A submission on its way beside a drain                             */
/* ------------------------------------------------------------------ */

/* The other processor: a stack of its own, entered at the start of the
   next submit, after the engine has let its lock go. It leaves when it
   waits, the submitter then goes on to its end, and it is entered again.
   A drain that does not wait runs to its end first, and the submission
   comes after it. */
#define RACE_SUSPEND    1
#define RACE_DETACH     2
#define RACE_RESET      3
#define RACE_CANCEL     4

static void *RaceStack;
static int RaceWhat, RaceDone;

static void RaceWait(RDCUCL_HOST *host, PVOID context)
{
    int ctx = ClFhContext();

    (void)host;
    (void)context;
    ClFwLeave(RaceStack);
    ClFhSetContext(ctx);
}

static void RaceBody(void *context)
{
    int i;

    (void)context;
    for (;;) {
        ClFhSetContext(CLFH_CTX_WORK);
        if (RaceWhat == RACE_SUSPEND) {
            CHECK(RdcuMdClass.Suspend(Inst) == RDCUCL_SUSPEND_QUIET);
        } else if (RaceWhat == RACE_DETACH) {
            RdcuMdClass.Detach(Inst);
            Inst = NULL;
        } else if (RaceWhat == RACE_RESET) {
            RdcuMdClass.ResetBegin(Inst);
            for (i = 0; i < F_PIPES; i++)
                if (Pipes[i].InUse) {
                    (void)Drain(&Pipes[i]);
                    Pipes[i].InUse = 0;
                    Closes++;
                }
        } else {
            Advance(RDCUMD_OUT_MS);
            (void)RdcuMdClass.Work(Inst, &NotBefore);
        }
        RaceDone = 1;
        ClFwLeave(RaceStack);
    }
}

static void RaceEnter(void)
{
    int ctx = ClFhContext();

    ClFwEnter(RaceStack);
    ClFhSetContext(ctx);
}

static void Race(void)
{
    if (RaceOp == 0)
        return;
    RaceWhat = RaceOp;
    RaceOp = 0;
    RaceDone = 0;
    Host.WaitHook = RaceWait;
    RaceEnter();
}

static void RaceEnd(void)
{
    int n = 0;

    while (!RaceDone && n++ < 100)
        RaceEnter();
    CHECK(RaceDone);
    Host.WaitHook = NULL;
    ClFhSetContext(CLFH_CTX_WORK);
}

static void Unbind(void)
{
    ULONG i;

    for (i = 0; i < 2; i++) {
        CHECK(RdcuMdBind(Inst, FALSE, i, NULL, NULL) == RDCUCL_OK);
        CHECK(RdcuMdBind(Inst, TRUE, i, NULL, NULL) == RDCUCL_OK);
    }
}

static void TestRace(void)
{
    UCHAR got[512];
    ULONG used;
    int dir, refuse;

    RaceStack = ClFwCreate(RaceBody, NULL);
    CHECK(RaceStack != NULL);
    if (RaceStack == NULL)
        return;
    for (dir = 0; dir < 2; dir++)
        for (refuse = 0; refuse < 2; refuse++) {
            /* Suspend: the submission decided before it is ended by it */
            Start(TwoCables, sizeof(TwoCables));
            Open(1);
            RaceOp = RACE_SUSPEND;
            RefuseNext = refuse ? RDCUCL_E_NOMEM : RDCUCL_OK;
            if (dir == 0)
                CHECK(RdcuMdWrite(Inst, 0, Note, 3, &used) == RDCUCL_OK && used == 3);
            else
                CHECK(In(0x81, NoteIn, 4));
            RaceEnd();
            CHECK(Pipe(0x01)->N == 0 && Pipe(0x81)->N == 0);
            ClFhEnter(&Host, CLFH_ENT_RESUME);
            CHECK(RdcuMdClass.Resume(Inst, RDCUCL_RESUME_LOST) == RDCUCL_OK);
            ClFhLeave(&Host, CLFH_ENT_RESUME);
            Work();
            Advance(RDCUMD_RETRY_MS);
            Work();
            CHECK(Pipe(0x81)->N == 2);
            Finish(__LINE__);

            /* Detach: the same, and nothing touched after it */
            Start(TwoCables, sizeof(TwoCables));
            Open(1);
            Unbind();
            RaceOp = RACE_DETACH;
            RefuseNext = refuse ? RDCUCL_E_NOMEM : RDCUCL_OK;
            if (dir == 0)
                CHECK(RdcuMdWrite(Inst, 0, Note, 3, &used) == RDCUCL_OK && used == 3);
            else
                CHECK(In(0x81, NoteIn, 4));
            RaceEnd();
            CHECK(Inst == NULL);
            Finish(__LINE__);

            /* a device reset's begin */
            Start(TwoCables, sizeof(TwoCables));
            Open(1);
            RaceOp = RACE_RESET;
            RefuseNext = refuse ? RDCUCL_E_NOMEM : RDCUCL_OK;
            if (dir == 0)
                CHECK(RdcuMdWrite(Inst, 0, Note, 3, &used) == RDCUCL_OK && used == 3);
            else
                CHECK(In(0x81, NoteIn, 4));
            RaceEnd();
            CHECK(RdcuMdClass.ResetRestore(Inst) == RDCUCL_OK);
            RdcuMdClass.ResetEnd(Inst, RDCUCL_OK);
            Work();
            CHECK(Pipe(0x81)->N == 2 && Pipe(0x01)->N == 0);
            Finish(__LINE__);
        }

    /* a cancel: the transfer still on its way is the one ended */
    Start(TwoCables, sizeof(TwoCables));
    Open(1);
    RaceOp = RACE_CANCEL;
    CHECK(RdcuMdWrite(Inst, 0, Note, 3, &used) == RDCUCL_OK && used == 3);
    RaceEnd();
    CHECK(Pipe(0x01)->Cancels == 1 && Pipe(0x01)->N == 0 && Stats().Timeouts == 1);
    CHECK(Write(0, Note, 3) == 3 && Out(0x01, got) == 4);
    Finish(__LINE__);
    ClFwDestroy(RaceStack);
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcumdteBody)
{
    TestAttach();
    TestCables();
    TestStalledIn();
    TestInErrors();
    TestOutRingFull();
    TestInRingFull();
    TestOutErrors();
    TestStop();
    TestKept();
    TestReset();
    TestSuspend();
    TestRace();
    printf("rdcumdte: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
