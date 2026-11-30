/*
 * rdcumdtu.c - the MIDI 1.0 core (src/class/midi; design record 0020;
 * roadmap task 7.9) on the captured set umtab, a Roland UM-ONE mk2's own
 * descriptors (tests/host/captured; record 0017, section 5.1), over the
 * fake lower edge of the contract (rdcuclfl.h) bound to the fake host
 * (rdcuclfb.h; record 0002, section 12).
 *
 * The program reads umtab-device.hex and umtab-config0.hex from the
 * folder named by its one argument; the fake device answers those
 * descriptors (FakeLe.Device, FakeLe.Config) at full speed, the speed the
 * descriptor's bcdUSB 1.10 allows. Then:
 *
 * - the bytes: the facts of the two descriptors this core and a later
 *   reading of the device rest on (USB 2.0 9.6.1, 9.6.3, 9.6.5, 9.6.6;
 *   USB MIDI 1.0 6.1.2.1 to 6.2.2);
 * - the pure part: the MIDIStreaming interface found, its two endpoints,
 *   the one port each way; every cut of the configuration;
 * - the engine: attach, names, writes and reads through the two bulk
 *   endpoints, a long SysEx each way, the full output ring, a stall on
 *   each pipe, an output past its time, a device reset run by the fake
 *   lower edge's three steps, the detach with transfers in flight, and
 *   every cut of the configuration attached.
 *
 * The fake lower edge refuses an operation called in a context its
 * comment in rdcuclle.h does not allow, or with the instance's lock held
 * (FakeLe.Violations); the fake host records each service called against
 * its rules (ClFhViolations). Every case ends with both at zero, every
 * pipe closed and no memory left.
 *
 * What the set does not hold: the text of a string (none was captured;
 * tests/host/captured/README.md). The names read here are of a device
 * that answers no string, and of one that answers the same made-up text
 * to every request.
 *
 * A host test's code: it uses the C library.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "rdcuclfb.h"
#include "rdcumden.h"
#include "rdcumdco.h"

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

/* A check of one step of a loop: the step is printed, not a line. */
static void CheckAt(int ok, const char *what, unsigned long at)
{
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL at %lu: %s\n", at, what);
    }
}

/* ------------------------------------------------------------------ */
/* The captured set                                                   */
/* ------------------------------------------------------------------ */

#define UM_CONFIG_LENGTH    101     /* wTotalLength; captured-sets.json */
#define UM_DEVICE_LENGTH    18

static const char *Dir;
static UCHAR Device[UM_DEVICE_LENGTH];
static UCHAR Whole[UM_CONFIG_LENGTH];   /* as read, never changed */
static UCHAR Config[256];               /* what the fake device answers */

/* A <set>-<part>.hex file: lower-case hex bytes, whitespace between. The
   count read; the program stops when the file cannot be opened or holds
   more than max bytes or anything else. */
static unsigned int Hex(const char *name, UCHAR *out, unsigned int max)
{
    char path[600];
    FILE *f;
    unsigned int v, n = 0;
    int c;

    sprintf(path, "%.500s/%.80s.hex", Dir, name);
    f = fopen(path, "rb");
    if (f == NULL) {
        printf("FAIL cannot open %s\n", path);
        exit(1);
    }
    for (;;) {
        c = fgetc(f);
        if (c == EOF)
            break;
        if (c == ' ' || c == '\r' || c == '\n' || c == '\t')
            continue;
        ungetc(c, f);
        if (n >= max || fscanf(f, "%2x", &v) != 1) {
            printf("FAIL %s: more than %u bytes, or not hex\n", path, max);
            exit(1);
        }
        out[n++] = (UCHAR)v;
    }
    fclose(f);
    return n;
}

static ULONG Word(const UCHAR *p)
{
    return (ULONG)p[0] | ((ULONG)p[1] << 8);
}

/* ------------------------------------------------------------------ */
/* The bytes                                                          */
/* ------------------------------------------------------------------ */

/* The descriptors of the configuration, in order: type and length, with
   the class-specific subtype where there is one. */
static const struct { UCHAR Length, Type, Sub; } Layout[] = {
    { 9, 2, 0 },        /* 0: configuration */
    { 9, 4, 0 },        /* 9: interface 0, audio control */
    { 9, 0x24, 1 },     /* 18: AC header */
    { 9, 4, 0 },        /* 27: interface 1, MIDIStreaming */
    { 7, 0x24, 1 },     /* 36: MS header */
    { 6, 0x24, 2 },     /* 43: MIDI IN jack, embedded, 0x40 */
    { 6, 0x24, 2 },     /* 49: MIDI IN jack, external, 0x80 */
    { 9, 0x24, 3 },     /* 55: MIDI OUT jack, embedded, 0x20, from 0x80 */
    { 9, 0x24, 3 },     /* 64: MIDI OUT jack, external, 0x10, from 0x40 */
    { 9, 5, 0 },        /* 73: endpoint 0x02, bulk OUT */
    { 5, 0x25, 1 },     /* 82: MS bulk data endpoint, jack 0x40 */
    { 9, 5, 0 },        /* 87: endpoint 0x81, bulk IN */
    { 5, 0x25, 1 }      /* 96: MS bulk data endpoint, jack 0x20 */
};
#define UM_DESCRIPTORS  (sizeof(Layout) / sizeof(Layout[0]))

static void TestBytes(void)
{
    ULONG at, k;

    /* the device descriptor, USB 2.0 9.6.1 */
    CHECK(Device[0] == 18 && Device[1] == 1);
    CHECK(Word(Device + 2) == 0x0110);          /* bcdUSB 1.10: full speed at most */
    CHECK(Device[4] == 0 && Device[5] == 0 && Device[6] == 0);  /* class in the interfaces */
    CHECK(Device[7] == 64);                     /* bMaxPacketSize0 */
    CHECK(Word(Device + 8) == 0x0582 && Word(Device + 10) == 0x0168);
    CHECK(Word(Device + 12) == 0x0110);         /* bcdDevice */
    CHECK(Device[14] == 1 && Device[15] == 2 && Device[16] == 0);  /* maker, product, no serial */
    CHECK(Device[17] == 1);

    /* the configuration, 9.6.3, its descriptors end to end */
    CHECK(Whole[0] == 9 && Whole[1] == 2 && Word(Whole + 2) == UM_CONFIG_LENGTH);
    CHECK(Whole[4] == 2 && Whole[5] == 1 && Whole[7] == 0x80 && Whole[8] == 0x23);
    for (at = 0, k = 0; k < UM_DESCRIPTORS && at + 2 <= UM_CONFIG_LENGTH; k++) {
        CHECK(Whole[at] == Layout[k].Length && Whole[at + 1] == Layout[k].Type);
        if (Layout[k].Type >= 0x24)
            CHECK(Whole[at + 2] == Layout[k].Sub);
        at += Whole[at];
    }
    CHECK(k == UM_DESCRIPTORS && at == UM_CONFIG_LENGTH);

    /* interface 0: audio control (class 01, subclass 01), no endpoint;
       its header (USB Audio 1.0 4.3.2) names interface 1 its one stream */
    CHECK(Whole[9 + 4] == 0 && Whole[9 + 5] == 1 && Whole[9 + 6] == 1);
    CHECK(Word(Whole + 18 + 3) == 0x0100 && Whole[18 + 7] == 1 && Whole[18 + 8] == 1);
    /* interface 1: MIDIStreaming (01, 03), two endpoints; bcdMSC 1.00
       (MIDI 1.0 6.1.2.1) */
    CHECK(Whole[27 + 2] == 1 && Whole[27 + 3] == 0 && Whole[27 + 4] == 2);
    CHECK(Whole[27 + 5] == 1 && Whole[27 + 6] == 3);
    CHECK(Word(Whole + 36 + 3) == 0x0100 && Word(Whole + 36 + 5) == 0x41);
    /* the jacks (6.1.2.2, 6.1.2.3): embedded IN 0x40 to external OUT
       0x10, external IN 0x80 to embedded OUT 0x20; no jack has a string */
    CHECK(Whole[43 + 3] == 1 && Whole[43 + 4] == 0x40 && Whole[43 + 5] == 0);
    CHECK(Whole[49 + 3] == 2 && Whole[49 + 4] == 0x80 && Whole[49 + 5] == 0);
    CHECK(Whole[55 + 3] == 1 && Whole[55 + 4] == 0x20 && Whole[55 + 5] == 1 &&
          Whole[55 + 6] == 0x80 && Whole[55 + 7] == 1 && Whole[55 + 8] == 0);
    CHECK(Whole[64 + 3] == 2 && Whole[64 + 4] == 0x10 && Whole[64 + 5] == 1 &&
          Whole[64 + 6] == 0x40 && Whole[64 + 7] == 1 && Whole[64 + 8] == 0);
    /* the endpoints (6.2.1, 6.2.2): 9 bytes each, bulk, 64 bytes, one
       embedded jack each */
    CHECK(Whole[73 + 2] == 0x02 && Whole[73 + 3] == 2 && Word(Whole + 73 + 4) == 64);
    CHECK(Whole[82 + 3] == 1 && Whole[82 + 4] == 0x40);
    CHECK(Whole[87 + 2] == 0x81 && Whole[87 + 3] == 2 && Word(Whole + 87 + 4) == 64);
    CHECK(Whole[96 + 3] == 1 && Whole[96 + 4] == 0x20);
}

/* ------------------------------------------------------------------ */
/* The pure part                                                      */
/* ------------------------------------------------------------------ */

/* Every cut of the configuration, n bytes, in two forms: as cut, whose
   wTotalLength still says 101, which the parser refuses but whole (it
   holds the blob to its wTotalLength, rdcumdds.c Bounded); and with its
   wTotalLength made n, which parses where a descriptor ends once the OUT
   endpoint and its MS endpoint are whole (one usable endpoint is needed;
   an endpoint with no MS endpoint after it is passed over, rdcumdco.h). */
static int CutParses(ULONG n, int told)
{
    if (!told)
        return n == UM_CONFIG_LENGTH;
    return n == 87 || n == 96 || n == UM_CONFIG_LENGTH;
}

static void Cut(UCHAR *b, ULONG n, int told)
{
    memcpy(b, Whole, n);
    if (told && n >= 4) {
        b[2] = (UCHAR)n;
        b[3] = 0;
    }
}

static void TestPure(void)
{
    RDCUMD_INTERFACE i;
    RDCUMD_PORTMAP m;
    UCHAR *b;
    ULONG n, e;
    int told;

    memset(&i, 0, sizeof(i));
    CHECK(RdcuMdFindInterface(Whole, UM_CONFIG_LENGTH, &i));
    CHECK(i.Number == 1 && i.Alternate == 0 && i.Count == 2);
    CHECK(i.Endpoint[0].Address == 0x02 && i.Endpoint[0].Type == 2 &&
          i.Endpoint[0].Cables == 1 && i.Endpoint[0].Jack[0] == 0x40 &&
          i.Endpoint[0].Name[0] == 0 && i.Endpoint[0].MaxPacket == 64);
    CHECK(i.Endpoint[1].Address == 0x81 && i.Endpoint[1].Type == 2 &&
          i.Endpoint[1].Cables == 1 && i.Endpoint[1].Jack[0] == 0x20 &&
          i.Endpoint[1].Name[0] == 0 && i.Endpoint[1].MaxPacket == 64);
    CHECK(RdcuMdParseInterface(Whole, UM_CONFIG_LENGTH, 1, 0, &i));
    CHECK(!RdcuMdParseInterface(Whole, UM_CONFIG_LENGTH, 0, 0, &i));   /* audio control */
    CHECK(!RdcuMdParseInterface(Whole, UM_CONFIG_LENGTH, 1, 1, &i));   /* no such alternate */
    CHECK(RdcuMdFindInterface(Whole, UM_CONFIG_LENGTH, &i));
    CHECK(RdcuMdMapPorts(&i, &m) == 1);
    CHECK(m.Outputs == 1 && m.Inputs == 1 && m.OutPipes == 1 && m.InPipes == 1);
    CHECK(m.Out[0].Cable == 0 && m.Out[0].Name == 0 && m.In[0].Cable == 0 && m.In[0].Name == 0);
    CHECK(i.Endpoint[m.OutPipe[0]].Address == 0x02 && i.Endpoint[m.InPipe[0]].Address == 0x81);

    /* every cut, each in a block of its own length */
    for (told = 0; told < 2; told++) {
        for (n = 0; n <= UM_CONFIG_LENGTH; n++) {
            b = (UCHAR *)malloc(n == 0 ? 1 : n);
            if (b == NULL) {
                CHECK(b != NULL);
                return;
            }
            Cut(b, n, told);
            memset(&i, 0, sizeof(i));
            e = (ULONG)RdcuMdFindInterface(b, (unsigned int)n, &i);
            CheckAt((e != 0) == CutParses(n, told), told ? "a cut told its length parses where it may"
                                                         : "a cut parses only whole", n);
            if (e != 0)
                CheckAt(i.Count == (n == UM_CONFIG_LENGTH ? 2U : 1U) && i.Endpoint[0].Address == 0x02,
                        "the endpoints of a cut", n);
            free(b);
        }
    }
}

/* ------------------------------------------------------------------ */
/* The engine over the fake lower edge                                */
/* ------------------------------------------------------------------ */

static RDCUCL_HOST Host;
static RDCUCL_INST *Inst;
static ULONG NotBefore, WorkResult;

static void Start(ULONG length)
{
    ClFhReset();
    ClFhHostInit(&Host, NULL, 0);
    FakeLeReset();
    ClFbBind();
    memcpy(Config, Whole, UM_CONFIG_LENGTH);
    FakeLe.Config = Config;
    FakeLe.ConfigLength = length;
    FakeLe.Device = Device;
    FakeLe.Dev.Speed = RDCUCL_SPEED_FULL;
    FakeLe.IfMask = 3;              /* both interfaces of the configuration */
    Inst = NULL;
    ClFhSetClock(0xFFFFFF00UL);     /* the clock wraps inside the cases */
}

static RDCUCL_STATUS Attach(ULONG ifn)
{
    RDCUCL_STATUS st;

    ClFhEnter(&Host, CLFH_ENT_ATTACH);
    st = RdcuMdClass.Attach(&Host, FakeLeDev(), ifn, &Inst);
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

static ULONG PipesOpen(void)
{
    ULONG i, n = 0;

    for (i = 0; i < FAKE_PIPES; i++)
        if (FakeLe.Pipes[i].InUse)
            n++;
    return n;
}

static void Finish(int line)
{
    RDCUMD_INFO info;
    ULONG i;

    if (Inst != NULL) {
        /* the host takes every notification away before Detach
           (rdcumden.h, RdcuMdBind) */
        ClFhSetContext(CLFH_CTX_WORK);
        RdcuMdGetInfo(Inst, &info);
        for (i = 0; i < info.Outputs; i++)
            Check(RdcuMdBind(Inst, FALSE, i, NULL, NULL) == RDCUCL_OK, "an output's notification taken away", line);
        for (i = 0; i < info.Inputs; i++)
            Check(RdcuMdBind(Inst, TRUE, i, NULL, NULL) == RDCUCL_OK, "an input's notification taken away", line);
        ClFhEnter(&Host, CLFH_ENT_DETACH);
        RdcuMdClass.Detach(Inst);
        ClFhLeave(&Host, CLFH_ENT_DETACH);
    }
    Inst = NULL;
    Check(PipesOpen() == 0, "every pipe closed", line);
    Check(ClFhMemLive == 0, "no memory left", line);
    Check(FakeLe.Violations == 0, "no operation refused for its context or the lock", line);
    if (FakeLe.Violations != 0)
        printf("     the last: %s\n", FakeLe.LastViolation);
    Check(ClFhViolations() == 0, "no service called against its rules", line);
}

static RDCUCL_PIPE *Pipe(UCHAR addr)
{
    ULONG i;

    for (i = 0; i < FAKE_PIPES; i++)
        if (FakeLe.Pipes[i].InUse && FakeLe.Pipes[i].Address == addr)
            return &FakeLe.Pipes[i];
    printf("FAIL: no pipe %02x\n", addr);
    failures++;
    return &FakeLe.Pipes[0];
}

static ULONG Queued(UCHAR addr)
{
    RDCUCL_PIPE *p = Pipe(addr);

    return p->InUse ? p->Queued : 0;
}

/* The device's side: an IN packet given, an OUT transfer taken, an error. */
static int In(UCHAR addr, const UCHAR *data, ULONG n)
{
    RDCUCL_PIPE *p = Pipe(addr);

    if (!p->InUse || p->Head == NULL || n > p->Head->Length)
        return 0;
    memcpy(p->Head->Buffer, data, n);
    return FakeLeComplete(p, RDCUCL_OK, n);
}

static ULONG Out(UCHAR addr, UCHAR *data)
{
    RDCUCL_PIPE *p = Pipe(addr);
    ULONG n;

    if (!p->InUse || p->Head == NULL)
        return 0;
    n = p->Head->Length;
    memcpy(data, p->Head->Buffer, n);
    return FakeLeComplete(p, RDCUCL_OK, n) ? n : 0;
}

static void Error(UCHAR addr, RDCUCL_STATUS status)
{
    CHECK(FakeLeComplete(Pipe(addr), status, 0));
}

static int Notes[2];

static void Told(PVOID context)
{
    (*(int *)context)++;
    CHECK(ClFhContext() != CLFH_CTX_NONE && ClFhLocksHeld() == 0);
}

static void Open(void)
{
    RDCUMD_INFO info;

    CHECK(Attach(1) == RDCUCL_OK);
    if (Inst == NULL)
        return;
    memset(Notes, 0, sizeof(Notes));
    ClFhSetContext(CLFH_CTX_WORK);
    RdcuMdGetInfo(Inst, &info);
    CHECK(info.Outputs == 1 && info.Inputs == 1);
    CHECK(RdcuMdBind(Inst, FALSE, 0, Told, &Notes[0]) == RDCUCL_OK);
    CHECK(RdcuMdSetState(Inst, FALSE, 0, RDCUMD_RUN) == RDCUCL_OK);
    CHECK(RdcuMdBind(Inst, TRUE, 0, Told, &Notes[1]) == RDCUCL_OK);
    CHECK(RdcuMdSetState(Inst, TRUE, 0, RDCUMD_RUN) == RDCUCL_OK);
    Work();
    ClFhSetContext(CLFH_CTX_WORK);
}

static ULONG Write(const UCHAR *b, ULONG n)
{
    ULONG used = 12345;
    RDCUCL_STATUS st = RdcuMdWrite(Inst, 0, b, n, &used);

    CHECK(st == RDCUCL_OK && used <= n);
    return st == RDCUCL_OK ? used : 0;
}

static int Is(const UCHAR *want, ULONG n)
{
    UCHAR b[RDCUMD_RING];
    ULONG got = 0;

    if (RdcuMdRead(Inst, 0, b, sizeof(b), &got) != RDCUCL_OK)
        return 0;
    return got == n && memcmp(b, want, n) == 0;
}

static RDCUMD_STATS Stats(void)
{
    RDCUMD_STATS s;

    RdcuMdGetStats(Inst, &s);
    return s;
}

static int NameIs(const char *want)
{
    unsigned short name[32];
    ULONG i;

    if (!RdcuMdGetName(Inst, 0, name))
        return 0;
    for (i = 0; want[i] != 0; i++)
        if (name[i] != (unsigned char)want[i])
            return 0;
    return name[i] == 0;
}

static const UCHAR NoteOn[3] = { 0x90, 0x3C, 0x40 };
static const UCHAR NoteOnPacket[4] = { 0x09, 0x90, 0x3C, 0x40 };
/* A GS reset (Roland's, a SysEx of 11 bytes): MIDI 1.0 4, code indices
   4 (starts or goes on), 6 (ends with two bytes) */
static const UCHAR GsReset[11] = { 0xF0, 0x41, 0x10, 0x42, 0x12, 0x40, 0x00, 0x7F, 0x00, 0x41, 0xF7 };
static const UCHAR GsResetPackets[16] = {
    0x04, 0xF0, 0x41, 0x10,  0x04, 0x42, 0x12, 0x40,  0x04, 0x00, 0x7F, 0x00,  0x06, 0x41, 0xF7, 0x00
};

static void TestAttach(void)
{
    RDCUMD_INFO info;
    unsigned short name[32];
    static const UCHAR text[14] = { 14, 3, 'U', 0, 'M', 0, '-', 0, 'O', 0, 'N', 0, 'E', 0 };

    CHECK(RdcuMdClass.MatchCount == 1 && RdcuMdClass.Match[0].Class == 1 &&
          RdcuMdClass.Match[0].SubClass == 3);

    /* the audio control interface is not this core's */
    Start(UM_CONFIG_LENGTH);
    CHECK(Attach(0) != RDCUCL_OK && Inst == NULL);
    Finish(__LINE__);

    /* the MIDIStreaming interface: alternate 0, not selected again
       (USB 2.0 9.4.10); a device that answers no string */
    Start(UM_CONFIG_LENGTH);
    Open();
    RdcuMdGetInfo(Inst, &info);
    CHECK(info.Outputs == 1 && info.Inputs == 1 && info.Names == 1);
    CHECK(info.OutPipes == 1 && info.InPipes == 1);
    CHECK(info.Interface == 1 && info.Alternate == 0 && !FakeLe.Dev.Selected[1]);
    CHECK(Pipe(0x81)->Caps.Transfers == RDCUMD_SLOTS && Pipe(0x81)->Caps.MaxLength == 64);
    CHECK(Pipe(0x02)->Caps.Transfers == 1 && Pipe(0x02)->Caps.MaxLength == 64);
    CHECK(Pipe(0x81)->Type == 2 && Pipe(0x02)->Type == 2 && Pipe(0x81)->Caps.Interval == 0);
    CHECK(Queued(0x81) == RDCUMD_SLOTS && Queued(0x02) == 0);
    /* string 0, then the product's (2) and the maker's (1) of the device
       descriptor; no jack has one */
    CHECK(FakeLe.Controls == 3);
    CHECK(FakeLe.LastSetup[0] == 0x80 && FakeLe.LastSetup[1] == 6 && FakeLe.LastSetup[2] == 1 &&
          FakeLe.LastSetup[3] == 3 && Word(FakeLe.LastSetup + 4) == 0x0409);
    CHECK(NameIs("USB MIDI (RDC)"));
    CHECK(!RdcuMdGetName(Inst, 1, name));
    CHECK(RdcuMdSetState(Inst, FALSE, 1, RDCUMD_RUN) == RDCUCL_E_PARAM);
    Finish(__LINE__);

    /* a device that answers the same text to every request, as this fake
       does: the language is its first unit, the maker's name is the whole
       product, so the product stays whole */
    Start(UM_CONFIG_LENGTH);
    memcpy(FakeLe.ControlIn, text, sizeof(text));
    FakeLe.ControlInLength = sizeof(text);
    Open();
    CHECK(FakeLe.Controls == 3 && Word(FakeLe.LastSetup + 4) == 'U');
    CHECK(NameIs("UM-ONE (RDC)"));
    Finish(__LINE__);

    /* an attach refused by the layer below: what was opened closed */
    Start(UM_CONFIG_LENGTH);
    FakeLe.Dev.Gone = TRUE;
    CHECK(Attach(1) == RDCUCL_E_GONE && Inst == NULL);
    Finish(__LINE__);
}

static void TestData(void)
{
    static UCHAR events[20 * 3];
    UCHAR got[64], in[64];
    ULONG k, n;

    Start(UM_CONFIG_LENGTH);
    Open();

    /* a note on goes alone, in one packet of code index 9 (MIDI 1.0 4) */
    CHECK(Write(NoteOn, 3) == 3);
    CHECK(Queued(0x02) == 1 && Pipe(0x02)->Head->Length == 4);
    CHECK(Out(0x02, got) == 4 && memcmp(got, NoteOnPacket, 4) == 0);
    CHECK(Notes[0] >= 1);

    /* running status: the second message's status from the first */
    CHECK(Write((const UCHAR *)"\x80\x3C\x00\x3E\x00", 5) == 5);
    CHECK(Out(0x02, got) == 8 && memcmp(got, "\x08\x80\x3C\x00\x08\x80\x3E\x00", 8) == 0);

    /* what is written while a transfer is in flight is taken at most 64
       bytes at once, the endpoint's packet: 16 events */
    for (k = 0; k < 20; k++) {
        events[3 * k] = 0x90;
        events[3 * k + 1] = (UCHAR)k;
        events[3 * k + 2] = 0x7F;
    }
    CHECK(Write(events, 3) == 3);
    CHECK(Write(events + 3, sizeof(events) - 3) == sizeof(events) - 3);
    CHECK(Out(0x02, got) == 4);
    n = Out(0x02, got);
    CHECK(n == 64);
    for (k = 0; k < 16 && n == 64; k++)
        CheckAt(got[4 * k] == 0x09 && got[4 * k + 1] == 0x90 && got[4 * k + 2] == k + 1 &&
                got[4 * k + 3] == 0x7F, "the 16 events of a full transfer", k);
    CHECK(Out(0x02, got) == 12 && got[2] == 17 && got[10] == 19);
    CHECK(Out(0x02, got) == 0);

    /* a SysEx in four packets */
    CHECK(Write(GsReset, sizeof(GsReset)) == sizeof(GsReset));
    n = Out(0x02, got);
    if (n == 4)
        n += Out(0x02, got + 4);
    CHECK(n == 16 && memcmp(got, GsResetPackets, 16) == 0);
    CHECK(Stats().BadEvents == 0 && Stats().OutLost == 0);

    /* input: the same packets back as bytes, padding passed over; a packet
       of cable 1, which the endpoint does not have, counted */
    CHECK(In(0x81, GsResetPackets, 16));
    CHECK(Is(GsReset, sizeof(GsReset)));
    memset(in, 0, sizeof(in));
    memcpy(in, NoteOnPacket, 4);
    memcpy(in + 4, "\x0C\xC0\x05\x00", 4);      /* program change, two bytes */
    memcpy(in + 8, "\x19\x90\x01\x01", 4);      /* cable 1 */
    memcpy(in + 12, "\x0F\xF8\x00\x00", 4);     /* a clock, one byte */
    CHECK(In(0x81, in, 64));
    CHECK(Is((const UCHAR *)"\x90\x3C\x40\xC0\x05\xF8", 6));
    CHECK(Stats().BadEvents == 1 && Stats().RxBytes == 16 + 64);
    CHECK(Queued(0x81) == RDCUMD_SLOTS && Notes[1] >= 2);
    /* a short packet, and an empty one */
    CHECK(In(0x81, NoteOnPacket, 4) && In(0x81, NoteOnPacket, 0));
    CHECK(Is(NoteOn, 3));
    Finish(__LINE__);
}

/* A long SysEx each way, as a client writes one: what was not taken is
   written again when it is told there is room. The output ring holds
   RDCUMD_RING bytes, the first transfer's having left it. */
static UCHAR Long[3 * RDCUMD_RING + 2];
static UCHAR Back[sizeof(Long)];

static void TestLong(void)
{
    UCHAR got[64], packets[64];
    ULONG at, back = 0, n, k, m, rounds = 0, in;

    Start(UM_CONFIG_LENGTH);
    Open();
    Long[0] = 0xF0;
    for (k = 1; k < sizeof(Long) - 1; k++)
        Long[k] = (UCHAR)(k % 127);
    Long[sizeof(Long) - 1] = 0xF7;
    at = Write(Long, sizeof(Long));
    CHECK(at == RDCUMD_RING);
    /* full: none of the rest dropped, none of it answered as taken */
    CHECK(Write(Long + at, sizeof(Long) - at) == 48);   /* the 16 events of the first */
    at += 48;
    CHECK(Write(Long + at, sizeof(Long) - at) == 0);
    while ((n = Out(0x02, got)) != 0 && rounds++ < 4000) {
        for (k = 0; k < n; k += 4) {
            m = (got[k] & 15) == 5 ? 1 : (got[k] & 15) == 6 ? 2 : 3;
            CHECK((got[k] >> 4) == 0);
            memcpy(Back + back, got + k + 1, m);
            back += m;
        }
        if (at < sizeof(Long))
            at += Write(Long + at, sizeof(Long) - at);
    }
    CHECK(at == sizeof(Long) && back == sizeof(Long) && memcmp(Long, Back, sizeof(Long)) == 0);
    CHECK(RdcuMdLost(Inst, FALSE, 0) == 0 && Stats().OutLost == 0);

    /* back in: 64 bytes a packet, read as they come */
    memset(Back, 0, sizeof(Back));
    back = 0;
    for (at = 0; at < sizeof(Long); ) {
        for (in = 0; in < 64 && at < sizeof(Long); in += 4) {
            /* code index 4 while the SysEx goes on, 5, 6 or 7 for the
               packet that ends it with one, two or three bytes */
            m = sizeof(Long) - at;
            if (m > 3) {
                m = 3;
                packets[in] = 0x04;
            } else {
                packets[in] = (UCHAR)(4 + m);
            }
            memset(packets + in + 1, 0, 3);
            memcpy(packets + in + 1, Long + at, m);
            at += m;
        }
        CHECK(In(0x81, packets, in));
        n = 0;
        CHECK(RdcuMdRead(Inst, 0, Back + back, sizeof(Back) - back, &n) == RDCUCL_OK);
        back += n;
    }
    CHECK(back == sizeof(Long) && memcmp(Long, Back, sizeof(Long)) == 0);
    CHECK(Stats().InLost == 0 && Stats().BadEvents == 0);
    Finish(__LINE__);
}

static void TestErrors(void)
{
    UCHAR got[64];

    Start(UM_CONFIG_LENGTH);
    Open();
    /* a stalled input is cleared from work and goes on by itself (WINUSB
       1.4-pre's first MIDI defect, record 0017, section 3.8): the other
       transfer ended by the clear, both submitted again */
    CHECK(In(0x81, NoteOnPacket, 4) && Is(NoteOn, 3));
    Error(0x81, RDCUCL_E_STALL);
    CHECK(Host.Wakes != 0 && Queued(0x81) == 1 && FakeLe.PipeResets == 0);
    Work();
    CHECK(FakeLe.PipeResets == 1 && Queued(0x81) == RDCUMD_SLOTS);
    CHECK(In(0x81, NoteOnPacket, 4) && Is(NoteOn, 3));
    CHECK(Stats().Stalls == 1 && Stats().InLost == 0);

    /* a stalled output took nothing: the same packet after the clear */
    CHECK(Write(NoteOn, 3) == 3);
    Error(0x02, RDCUCL_E_STALL);
    CHECK(Write((const UCHAR *)"\x80\x3C\x00", 3) == 3 && Queued(0x02) == 0);
    Work();
    CHECK(FakeLe.PipeResets == 2);
    CHECK(Out(0x02, got) == 4 && memcmp(got, NoteOnPacket, 4) == 0);
    CHECK(Out(0x02, got) == 4 && memcmp(got, "\x08\x80\x3C\x00", 4) == 0);
    CHECK(Stats().OutLost == 0 && Stats().Stalls == 2);

    /* an error of the bus may have been taken by the device: not sent
       again, counted lost; the halt cleared at the pace of a retry, and
       the next goes on */
    CHECK(Write(NoteOn, 3) == 3);
    Error(0x02, RDCUCL_E_IO);
    CHECK(RdcuMdLost(Inst, FALSE, 0) == 1 && Queued(0x02) == 0);
    Advance(RDCUMD_RETRY_MS);
    Work();
    CHECK(FakeLe.PipeResets == 3 && Queued(0x02) == 0);
    CHECK(Write(NoteOn, 3) == 3 && Out(0x02, got) == 4 && memcmp(got, NoteOnPacket, 4) == 0);
    CHECK(Stats().Errors == 1 && RdcuMdLost(Inst, FALSE, 0) == 1);

    /* an output the device does not take is cancelled after its time, its
       event counted lost, and the next goes on */
    CHECK(Write(NoteOn, 3) == 3);
    Advance(RDCUMD_OUT_MS - 1);
    Deferred();
    Work();
    CHECK(Queued(0x02) == 1 && Stats().Timeouts == 0);
    Advance(1);
    Deferred();
    Work();
    CHECK(Queued(0x02) == 0 && Stats().Timeouts == 1 && RdcuMdLost(Inst, FALSE, 0) == 2);
    CHECK(Write(NoteOn, 3) == 3 && Out(0x02, got) == 4);
    Finish(__LINE__);
}

/* The device reset as the fake lower edge runs it, each step in the
   engine's entry. */
static void ResetBegin(PVOID context)
{
    (void)context;
    ClFhEnter(&Host, CLFH_ENT_RESET_BEGIN);
    RdcuMdClass.ResetBegin(Inst);
    ClFhLeave(&Host, CLFH_ENT_RESET_BEGIN);
}

static RDCUCL_STATUS ResetRestore(PVOID context)
{
    RDCUCL_STATUS st;

    (void)context;
    ClFhEnter(&Host, CLFH_ENT_RESET_RESTORE);
    st = RdcuMdClass.ResetRestore(Inst);
    ClFhLeave(&Host, CLFH_ENT_RESET_RESTORE);
    return st;
}

static void ResetEnd(PVOID context, RDCUCL_STATUS result)
{
    (void)context;
    ClFhEnter(&Host, CLFH_ENT_RESET_END);
    RdcuMdClass.ResetEnd(Inst, result);
    ClFhLeave(&Host, CLFH_ENT_RESET_END);
}

static RDCUCL_STATUS DevReset(void)
{
    RDCUCL_STATUS st = RDCUCL_E_PARAM;

    FakeLe.ResetBegin = ResetBegin;
    FakeLe.ResetRestore = ResetRestore;
    FakeLe.ResetEnd = ResetEnd;
    ClFhEnter(&Host, CLFH_ENT_WORK);
    if (ClFhDevResetBegin(&Host)) {
        st = RdcuClDevReset(FakeLeDev(), RDCUCL_RESET_PORT);
        ClFhDevResetEnd(&Host);
    }
    ClFhLeave(&Host, CLFH_ENT_WORK);
    ClFhSetContext(CLFH_CTX_WORK);
    return st;
}

static void TestReset(void)
{
    UCHAR got[64];
    ULONG used;

    Start(UM_CONFIG_LENGTH);
    Open();
    CHECK(Write(NoteOn, 3) == 3 && Write(NoteOn, 3) == 3);
    CHECK(DevReset() == RDCUCL_OK && FakeLe.DevResets == 1);
    /* the transfer in flight ended by the drain, told; the pipes opened
       again by the restore, alternate 0 not selected; the inputs
       submitted by work, not by a reset entry */
    CHECK(RdcuMdLost(Inst, FALSE, 0) == 1);
    CHECK(PipesOpen() == 2 && !FakeLe.Dev.Selected[1] && Queued(0x81) == 0);
    Work();
    CHECK(Queued(0x81) == RDCUMD_SLOTS);
    CHECK(Out(0x02, got) == 4 && memcmp(got, NoteOnPacket, 4) == 0);   /* what was still queued */
    CHECK(In(0x81, NoteOnPacket, 4) && Is(NoteOn, 3));

    /* a port reset that finds the device gone */
    FakeLe.PortResetStatus = RDCUCL_E_GONE;
    CHECK(DevReset() == RDCUCL_E_GONE && PipesOpen() == 0);
    CHECK(RdcuMdWrite(Inst, 0, NoteOn, 3, &used) == RDCUCL_E_GONE);
    CHECK(RdcuMdSetState(Inst, FALSE, 0, RDCUMD_RUN) == RDCUCL_E_GONE);
    Finish(__LINE__);
}

static void TestDetach(void)
{
    /* transfers in flight on both pipes at the detach: the drains end
       them, none is submitted again */
    Start(UM_CONFIG_LENGTH);
    Open();
    CHECK(Write(NoteOn, 3) == 3 && Queued(0x02) == 1 && Queued(0x81) == RDCUMD_SLOTS);
    ClFhSetContext(CLFH_CTX_WORK);
    CHECK(RdcuMdBind(Inst, FALSE, 0, NULL, NULL) == RDCUCL_OK);
    CHECK(RdcuMdBind(Inst, TRUE, 0, NULL, NULL) == RDCUCL_OK);
    Finish(__LINE__);

    /* and every cut of the configuration attached, in both forms (Cut):
       taken where the parser takes it, with the one port it then has;
       refused, and nothing left, elsewhere */
    {
        ULONG n;
        int told;
        RDCUMD_INFO info;
        RDCUCL_STATUS st;

        for (told = 0; told < 2; told++) {
            for (n = 0; n <= UM_CONFIG_LENGTH; n++) {
                Start(n);
                Cut(Config, n, told);
                st = Attach(1);
                CheckAt((st == RDCUCL_OK) == CutParses(n, told), "a cut attached where it parses", n);
                if (st == RDCUCL_OK) {
                    RdcuMdGetInfo(Inst, &info);
                    CheckAt(info.Outputs == 1 && info.Inputs == (n == UM_CONFIG_LENGTH ? 1U : 0U),
                            "the ports of a cut", n);
                }
                Finish(__LINE__);
            }
        }
    }
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_ARGS(rdcumdtuBody)
{
    if (argc != 2) {
        printf("usage: rdcumdtu <tests/host/captured>\n");
        return 2;
    }
    Dir = argv[1];
    CHECK(Hex("umtab-device", Device, sizeof(Device)) == UM_DEVICE_LENGTH);
    CHECK(Hex("umtab-config0", Whole, sizeof(Whole)) == UM_CONFIG_LENGTH);
    TestBytes();
    TestPure();
    TestAttach();
    TestData();
    TestLong();
    TestErrors();
    TestReset();
    TestDetach();
    printf("rdcumdtu: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
