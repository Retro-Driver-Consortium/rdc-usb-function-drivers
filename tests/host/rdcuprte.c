/*
 * rdcuprte.c - the printer core's engine (src/class/printer/rdcupren.c;
 * design record 0040, sections 3 and 9; roadmap task 11.1) over the fake
 * lower edge of the contract (rdcuclfl.h) bound to the fake host
 * (rdcuclfb.h; record 0002, section 12).
 *
 * The fake device is a printer the test describes: its device descriptor
 * and one of three configurations (a printer interface with a protocol 01
 * alternate 0 and a protocol 02 alternate 1; a vendor interface 0 beside a
 * protocol 02 printer interface 1; a protocol 03 printer alone), at full
 * speed, and its answers to the class requests by their SETUP packets
 * (FakeLe.ControlAnswer). Then:
 *
 * - the attach: the alternate chosen and selected, the pipes and their
 *   transfer sizes (16,384 bytes, the layer below's limit, the stack's
 *   default after a failure), the 1284 id read for the description and
 *   its data stage cut to RDCUCL_Q_MAX_CONTROL, the status read, the
 *   quirk that drops the IN endpoint, protocol 03;
 * - the class requests: GET_DEVICE_ID and its fallback to the plain
 *   interface, kept; SOFT_RESET as 21h and as 23h, kept; GET_PORT_STATUS;
 *   each SETUP packet the core sends as the URB adapter would carry it
 *   (rdcuclau.h, record 0031), "other" among them;
 * - the write: its transfers, the status read every 1,500 ms while a
 *   transfer waits, the next transfer after a status read, the limit from
 *   each submission, a failure and its pipe reset, a cancel, a refusal,
 *   a kept transfer, the device gone;
 * - the read: what came, its limit, a failure, a cancel;
 * - the detach with a write and a read taken, a device reset, a suspend.
 *
 * Every callback is checked to run outside the core's functions, with no
 * lock held, in a context; the fake lower edge refuses an operation called
 * in a context its comment in rdcuclle.h does not allow, or with the lock
 * held (FakeLe.Violations); the fake host records each service called
 * against its rules (ClFhViolations). Every case ends with both at zero,
 * every pipe closed and no memory left but what a kept transfer holds.
 *
 * A host test's code: it uses the C library.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "rdcuclfb.h"
#include "rdcupren.h"
#include "rdcuclau.h"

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
/* The device                                                         */
/* ------------------------------------------------------------------ */

static UCHAR Device[18] = {
    18, 1, 0x00, 0x02, 0, 0, 0, 64, 0x34, 0x12, 0x78, 0x56, 0x00, 0x01, 1, 2, 0, 1
};

/* A: interface 0, alternate 0 protocol 01 (OUT 0x01), alternate 1
   protocol 02 (OUT 0x01, IN 0x82). */
static const UCHAR ConfigA[48] = {
    9, 2, 48, 0, 1, 1, 0, 0xC0, 50,
    9, 4, 0, 0, 1, 7, 1, 1, 0,
    7, 5, 0x01, 2, 64, 0, 0,
    9, 4, 0, 1, 2, 7, 1, 2, 0,
    7, 5, 0x01, 2, 64, 0, 0,
    7, 5, 0x82, 2, 64, 0, 0
};

/* B: a vendor interface 0, and the printer at interface 1, protocol 02
   (OUT 0x04, IN 0x85). */
static const UCHAR ConfigB[48] = {
    9, 2, 48, 0, 2, 1, 0, 0xC0, 50,
    9, 4, 0, 0, 1, 0xFF, 0, 0, 0,
    7, 5, 0x03, 2, 64, 0, 0,
    9, 4, 1, 0, 2, 7, 1, 2, 0,
    7, 5, 0x04, 2, 64, 0, 0,
    7, 5, 0x85, 2, 64, 0, 0
};

/* D: two printer interfaces, each protocol 02 at alternate 0: interface 0
   with OUT 0x01 and IN 0x82, interface 1 with OUT 0x03 and IN 0x84. */
static const UCHAR ConfigD[55] = {
    9, 2, 55, 0, 2, 1, 0, 0xC0, 50,
    9, 4, 0, 0, 2, 7, 1, 2, 0,
    7, 5, 0x01, 2, 64, 0, 0,
    7, 5, 0x82, 2, 64, 0, 0,
    9, 4, 1, 0, 2, 7, 1, 2, 0,
    7, 5, 0x03, 2, 64, 0, 0,
    7, 5, 0x84, 2, 64, 0, 0
};

/* C: protocol 03 alone (OUT 0x01, IN 0x82). */
static const UCHAR ConfigC[32] = {
    9, 2, 32, 0, 1, 1, 0, 0xC0, 50,
    9, 4, 0, 0, 2, 7, 1, 3, 0,
    7, 5, 0x01, 2, 64, 0, 0,
    7, 5, 0x82, 2, 64, 0, 0
};

static UCHAR Config[64];

/* The device's answers. */
static UCHAR IdData[1100];
static ULONG IdLength;
static RDCUCL_STATUS IdFail[4];         /* the next GET_DEVICE_IDs fail with these, in order */
static ULONG IdFails;
static ULONG IdShort;                   /* the next ones answer 1 byte */
static UCHAR PortByte;
static ULONG PortLength;
static RDCUCL_STATUS PortFail;
static ULONG Fail21, Fail23;            /* SOFT_RESETs of each form that fail */
static void (*DuringStatus)(void);      /* run once inside the next GET_PORT_STATUS */
static UCHAR Setups[64][8];
static ULONG SetupCount;
static ULONG Wants[64];

static int InCore;                      /* a function of the core runs */

/* A SETUP packet the engine sent, as the adapter over URBs carries it
   (rdcuclau.h, record 0031; record 0040, section 9.4): a class request,
   to "other" as URB_FUNCTION_CLASS_OTHER, else to the interface, its
   direction, index and length as sent. */
static ULONG PlannedCount;

static void Planned(const UCHAR *setup, ULONG want)
{
    RDCUCL_AU_CONTROL c;
    ULONG fn = (setup[0] & 0x1F) == 3 ? RDCUCL_AU_FN_CLASS_OTHER : RDCUCL_AU_FN_CLASS_INTERFACE;

    PlannedCount++;
    CHECK((setup[0] & 0x60) == 0x20 && ((setup[0] & 0x1F) == 1 || (setup[0] & 0x1F) == 3));
    CHECK(RdcuClAuControlPlan(setup, want, (BOOLEAN)(want != 0), RDCUPR_CTRL_MS, &c) == RDCUCL_OK);
    CHECK(c.Function == fn && c.Index == (USHORT)(setup[4] | (setup[5] << 8)) && c.Length == want);
    CHECK(((c.TransferFlags & RDCUCL_AU_TF_IN) != 0) == ((setup[0] & 0x80) != 0));
}

static RDCUCL_STATUS Answer(const UCHAR *setup, PVOID buffer, ULONG want, ULONG *bytes)
{
    UCHAR *b = (UCHAR *)buffer;
    void (*f)(void);
    RDCUCL_STATUS st;
    ULONG i, n;

    if (SetupCount < 64) {
        memcpy(Setups[SetupCount], setup, 8);
        Wants[SetupCount] = want;
    }
    SetupCount++;
    Planned(setup, want);
    if (setup[0] == 0xA1 && setup[1] == 0) {
        if (IdFails != 0) {
            st = IdFail[0];
            for (i = 1; i < IdFails; i++)
                IdFail[i - 1] = IdFail[i];
            IdFails--;
            return st;
        }
        n = IdLength < want ? IdLength : want;
        memcpy(b, IdData, n);
        if (IdShort != 0) {
            IdShort--;
            n = 1;
        }
        *bytes = n;
        return RDCUCL_OK;
    }
    if (setup[0] == 0xA1 && setup[1] == 1) {
        if (DuringStatus != NULL) {
            f = DuringStatus;
            DuringStatus = NULL;
            f();
        }
        if (PortFail != RDCUCL_OK) {
            st = PortFail;
            PortFail = RDCUCL_OK;
            if (st == RDCUCL_E_BABBLE && want >= 1)
                b[0] = PortByte;
            return st;
        }
        if (want >= 1)
            b[0] = PortByte;
        *bytes = PortLength < want ? PortLength : want;
        return RDCUCL_OK;
    }
    if (setup[1] == 2 && (setup[0] == 0x21 || setup[0] == 0x23)) {
        if (setup[0] == 0x21 && Fail21 != 0) {
            Fail21--;
            return RDCUCL_E_STALL;
        }
        if (setup[0] == 0x23 && Fail23 != 0) {
            Fail23--;
            return RDCUCL_E_STALL;
        }
        return RDCUCL_OK;
    }
    return RDCUCL_E_STALL;
}

static void SetId(const char *text)
{
    ULONG n = (ULONG)strlen(text) + 2;

    IdData[0] = (UCHAR)(n >> 8);
    IdData[1] = (UCHAR)n;
    memcpy(IdData + 2, text, n - 2);
    IdLength = n;
}

/* ------------------------------------------------------------------ */
/* The host                                                           */
/* ------------------------------------------------------------------ */

static RDCUCL_HOST Host;
static RDCUCL_INST *Inst;
static ULONG NotBefore;

static void Start(const UCHAR *config, ULONG length, ULONG ifmask)
{
    ClFhReset();
    ClFhHostInit(&Host, NULL, 0);
    FakeLeReset();
    ClFbBind();
    memcpy(Config, config, length);
    FakeLe.Config = Config;
    FakeLe.ConfigLength = length;
    FakeLe.Device = Device;
    FakeLe.Dev.Speed = RDCUCL_SPEED_FULL;
    FakeLe.IfMask = ifmask;
    FakeLe.ControlAnswer = Answer;
    SetId("MFG:ACME;MDL:Jet 1;CMD:PCL;CLS:PRINTER;");
    IdFails = 0;
    IdShort = 0;
    PortByte = 0x18;                    /* selected, not error */
    PortLength = 1;
    PortFail = RDCUCL_OK;
    Fail21 = 0;
    Fail23 = 0;
    DuringStatus = NULL;
    SetupCount = 0;
    Inst = NULL;
    ClFhSetClock(0xFFFFF000UL);         /* the clock wraps inside the cases */
}

static RDCUCL_STATUS Attach(ULONG ifn)
{
    RDCUCL_STATUS st;

    ClFhEnter(&Host, CLFH_ENT_ATTACH);
    st = RdcuPrClass.Attach(&Host, FakeLeDev(), ifn, &Inst);
    ClFhLeave(&Host, CLFH_ENT_ATTACH);
    if (st != RDCUCL_OK)
        Inst = NULL;
    ClFhSetContext(CLFH_CTX_WORK);
    return st;
}

static void Work(void)
{
    ClFhEnter(&Host, CLFH_ENT_WORK);
    (void)RdcuPrClass.Work(Inst, &NotBefore);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    ClFhSetContext(CLFH_CTX_WORK);
}

static void Deferred(void)
{
    ClFhEnter(&Host, CLFH_ENT_DEFERRED);
    RdcuPrClass.Deferred(Inst);
    ClFhLeave(&Host, CLFH_ENT_DEFERRED);
    ClFhSetContext(CLFH_CTX_WORK);
}

/* The clock moved on by ms, the deferred entry run as the host runs it
   when its timer is due. */
static void Advance(ULONG ms)
{
    ClFhSetClock(RdcuClClockMs() + ms);
    if (Host.TimerPending && (LONG)(RdcuClClockMs() - Host.TimerDue) >= 0) {
        Host.TimerPending = FALSE;
        Deferred();
    }
}

static ULONG PipesOpen(void)
{
    ULONG i, n = 0;

    for (i = 0; i < FAKE_PIPES; i++)
        if (FakeLe.Pipes[i].InUse)
            n++;
    return n;
}

static RDCUCL_PIPE *Pipe(UCHAR addr)
{
    ULONG i;

    for (i = 0; i < FAKE_PIPES; i++)
        if (FakeLe.Pipes[i].InUse && FakeLe.Pipes[i].Address == addr)
            return &FakeLe.Pipes[i];
    return NULL;
}

static ULONG MaxLen(UCHAR addr)
{
    RDCUCL_PIPE *p = Pipe(addr);

    return p != NULL ? p->Caps.MaxLength : 0;
}

static ULONG Queued(UCHAR addr)
{
    RDCUCL_PIPE *p = Pipe(addr);

    return p != NULL ? p->Queued : 0;
}

/* The callbacks. */
static ULONG Writes, Reads, Gones;
static ULONG WMoved, RMoved;
static RDCUCL_STATUS WStatus, RStatus;
static void (*AfterWrite)(void);

static void Context(void)
{
    CHECK(!InCore);
    CHECK(ClFhContext() != CLFH_CTX_NONE && ClFhLocksHeld() == 0);
}

static void WriteDone(PVOID ctx, ULONG moved, RDCUCL_STATUS status)
{
    void (*f)(void);

    CHECK(ctx == &Host);
    Context();
    Writes++;
    WMoved = moved;
    WStatus = status;
    if (AfterWrite != NULL) {
        f = AfterWrite;
        AfterWrite = NULL;
        f();
    }
}

static void ReadDone(PVOID ctx, ULONG got, RDCUCL_STATUS status)
{
    CHECK(ctx == &Host);
    Context();
    Reads++;
    RMoved = got;
    RStatus = status;
}

static void GoneCb(PVOID ctx)
{
    CHECK(ctx == &Host);
    Context();
    Gones++;
}

static RDCUCL_STATUS Bind(void)
{
    RDCUPR_CALLBACKS cb;
    RDCUCL_STATUS st;

    cb.Size = sizeof(cb);
    cb.Context = &Host;
    cb.WriteDone = WriteDone;
    cb.ReadDone = ReadDone;
    cb.Gone = GoneCb;
    Writes = Reads = Gones = 0;
    WMoved = RMoved = 0;
    WStatus = RStatus = 12345;
    AfterWrite = NULL;
    InCore = 1;
    st = RdcuPrBind(Inst, &cb);
    InCore = 0;
    return st;
}

static RDCUCL_STATUS Write(const UCHAR *b, ULONG n)
{
    RDCUCL_STATUS st;

    InCore = 1;
    st = RdcuPrWrite(Inst, b, n);
    InCore = 0;
    return st;
}

static RDCUCL_STATUS Read(UCHAR *b, ULONG n)
{
    RDCUCL_STATUS st;

    InCore = 1;
    st = RdcuPrRead(Inst, b, n);
    InCore = 0;
    return st;
}

static void Cancel(ULONG which)
{
    InCore = 1;
    RdcuPrCancel(Inst, which);
    InCore = 0;
}

static RDCUCL_STATUS DevId(RDCUCL_INST *inst, UCHAR *buf, ULONG cap, ULONG *got)
{
    RDCUCL_STATUS st;

    InCore = 1;
    st = RdcuPrDeviceId(inst, buf, cap, got);
    InCore = 0;
    return st;
}

static RDCUCL_STATUS PortSt(RDCUCL_INST *inst, UCHAR *status)
{
    RDCUCL_STATUS st;

    InCore = 1;
    st = RdcuPrPortStatus(inst, status);
    InCore = 0;
    return st;
}

static RDCUCL_STATUS SoftRst(RDCUCL_INST *inst)
{
    RDCUCL_STATUS st;

    InCore = 1;
    st = RdcuPrSoftReset(inst);
    InCore = 0;
    return st;
}

static RDCUPR_INFO Info(void)
{
    RDCUPR_INFO i;

    RdcuPrGetInfo(Inst, &i);
    return i;
}

static int DescIs(const char *text)
{
    RDCUPR_INFO i = Info();

    return strcmp(i.Description, text) == 0;
}

/* The device takes the OUT transfer queued, whole, into to. */
static ULONG Out(UCHAR addr, UCHAR *to)
{
    RDCUCL_PIPE *p = Pipe(addr);
    ULONG n;

    if (p == NULL || p->Head == NULL)
        return 0;
    n = p->Head->Length;
    if (to != NULL)
        memcpy(to, p->Head->Buffer, n);
    return FakeLeComplete(p, RDCUCL_OK, n) ? n : 0;
}

static int In(UCHAR addr, const UCHAR *data, ULONG n)
{
    RDCUCL_PIPE *p = Pipe(addr);

    if (p == NULL || p->Head == NULL || n > p->Head->Length)
        return 0;
    memcpy(p->Head->Buffer, data, n);
    return FakeLeComplete(p, RDCUCL_OK, n);
}

static int Fail(UCHAR addr, RDCUCL_STATUS status, ULONG actual)
{
    RDCUCL_PIPE *p = Pipe(addr);

    return p != NULL && FakeLeComplete(p, status, actual);
}

static void Finish(int line, int kept)
{
    if (Inst != NULL) {
        ClFhEnter(&Host, CLFH_ENT_DETACH);
        RdcuPrClass.Detach(Inst);
        ClFhLeave(&Host, CLFH_ENT_DETACH);
    }
    Inst = NULL;
    Check(PipesOpen() == 0, "every pipe closed", line);
    Check(ClFhMemLive == kept, "no memory left but what a kept transfer holds", line);
    Check(FakeLe.Violations == 0, "no operation refused for its context or the lock", line);
    if (FakeLe.Violations != 0)
        printf("     the last: %s\n", FakeLe.LastViolation);
    Check(ClFhViolations() == 0, "no service called against its rules", line);
}

/* The device reset as the fake lower edge runs it, each step in the
   engine's entry. */
static void ResetBegin(PVOID context)
{
    (void)context;
    ClFhEnter(&Host, CLFH_ENT_RESET_BEGIN);
    RdcuPrClass.ResetBegin(Inst);
    ClFhLeave(&Host, CLFH_ENT_RESET_BEGIN);
}

static RDCUCL_STATUS ResetRestore(PVOID context)
{
    RDCUCL_STATUS st;

    (void)context;
    ClFhEnter(&Host, CLFH_ENT_RESET_RESTORE);
    st = RdcuPrClass.ResetRestore(Inst);
    ClFhLeave(&Host, CLFH_ENT_RESET_RESTORE);
    return st;
}

static void ResetEnd(PVOID context, RDCUCL_STATUS result)
{
    (void)context;
    ClFhEnter(&Host, CLFH_ENT_RESET_END);
    RdcuPrClass.ResetEnd(Inst, result);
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

static ULONG Word(const UCHAR *p)
{
    return (ULONG)p[0] | ((ULONG)p[1] << 8);
}

/* Attached on config A and bound. */
static void Open(void)
{
    Start(ConfigA, sizeof(ConfigA), 1);
    CHECK(Attach(0) == RDCUCL_OK);
    if (Inst != NULL)
        CHECK(Bind() == RDCUCL_OK);
    SetupCount = 0;
}

/* ------------------------------------------------------------------ */
/* The attach                                                         */
/* ------------------------------------------------------------------ */

static void TestAttach(void)
{
    RDCUPR_INFO i;
    UCHAR st;

    CHECK(RdcuPrClass.MatchCount == 1 && RdcuPrClass.Match[0].Class == 7 &&
          RdcuPrClass.Match[0].SubClass == 1 &&
          RdcuPrClass.Match[0].Fields == (RDCUCL_MATCH_CLASS | RDCUCL_MATCH_SUBCLASS));

    /* protocol 02 at alternate 1 chosen over 01 at 0, and selected; each
       pipe 16,384 bytes, one transfer; the id read with the interface and
       alternate in wIndex, 1,025 bytes asked; then the status */
    Start(ConfigA, sizeof(ConfigA), 1);
    CHECK(Attach(0) == RDCUCL_OK && Inst != NULL);
    CHECK(FakeLe.Dev.Selected[0] && FakeLe.Dev.Alt[0] == 1);
    CHECK(PipesOpen() == 2 && Pipe(0x01) != NULL && Pipe(0x82) != NULL);
    CHECK(MaxLen(0x01) == RDCUPR_XFER_WANT && Pipe(0x01)->Caps.Transfers == 1);
    CHECK(MaxLen(0x82) == RDCUPR_XFER_WANT && Pipe(0x82)->Caps.Transfers == 1);
    CHECK(SetupCount == 2);
    CHECK(Setups[0][0] == 0xA1 && Setups[0][1] == 0 && Word(Setups[0] + 2) == 0 &&
          Word(Setups[0] + 4) == 0x0001 && Word(Setups[0] + 6) == RDCUPR_ID_MAX + 2);
    CHECK(Setups[1][0] == 0xA1 && Setups[1][1] == 1 && Word(Setups[1] + 4) == 0 &&
          Word(Setups[1] + 6) == 1);
    i = Info();
    CHECK(i.Vendor == 0x1234 && i.Product == 0x5678 && i.Interface == 0 && i.Alternate == 1);
    CHECK(i.Protocol == RDCUPR_PROTO_BIDI && i.OutSize == RDCUPR_XFER_WANT && i.InSize == RDCUPR_XFER_WANT);
    CHECK(i.Flags == (RDCUPR_F_BIDI | RDCUPR_F_STATUS_VALID));
    CHECK(strcmp(i.Description, "ACME Jet 1") == 0);
    CHECK(RdcuPrLastStatus(Inst, &st) && st == 0x18);
    Finish(__LINE__, 0);

    /* another interface than the printer's: not this instance's */
    Start(ConfigA, sizeof(ConfigA), 1);
    CHECK(Attach(1) == RDCUCL_E_PARAM && PipesOpen() == 0);
    Finish(__LINE__, 0);

    /* two printer interfaces: each instance chooses among the alternates of
       the interface the host names, with that interface's endpoints, and the
       configuration the layer below gave is left as it was (question 961) */
    Start(ConfigD, sizeof(ConfigD), 3);
    CHECK(Attach(0) == RDCUCL_OK && Info().Interface == 0);
    CHECK(PipesOpen() == 2 && Pipe(0x01) != NULL && Pipe(0x82) != NULL);
    Finish(__LINE__, 0);
    Start(ConfigD, sizeof(ConfigD), 3);
    CHECK(Attach(1) == RDCUCL_OK && Info().Interface == 1 && Info().Alternate == 0);
    CHECK(PipesOpen() == 2 && Pipe(0x03) != NULL && Pipe(0x84) != NULL && Pipe(0x01) == NULL);
    CHECK(Word(Setups[0] + 4) == 0x0100);
    CHECK(memcmp(Config, ConfigD, sizeof(ConfigD)) == 0);
    Finish(__LINE__, 0);

    /* the layer below's limit on a transfer; RDCUCL_Q_MAX_CONTROL under
       1,025 cuts the id's data stage */
    Start(ConfigA, sizeof(ConfigA), 1);
    FakeLe.MaxTransfer = 8192;
    FakeLe.MaxControl = 512;
    CHECK(Attach(0) == RDCUCL_OK);
    CHECK(MaxLen(0x01) == 8192 && Info().OutSize == 8192 && Info().InSize == 8192);
    CHECK(Wants[0] == 512 && Word(Setups[0] + 6) == 512 && DescIs("ACME Jet 1"));
    Finish(__LINE__, 0);

    /* none stated: 1,025 bytes */
    Start(ConfigA, sizeof(ConfigA), 1);
    FakeLe.MaxControl = 0;
    CHECK(Attach(0) == RDCUCL_OK && Word(Setups[0] + 6) == RDCUPR_ID_MAX + 2);
    Finish(__LINE__, 0);

    /* an open that fails for another reason than memory: again at the
       stack's default */
    Start(ConfigA, sizeof(ConfigA), 1);
    FakeLe.OpenStatus = RDCUCL_E_IO;
    CHECK(Attach(0) == RDCUCL_OK);
    CHECK(PipesOpen() == 2 && MaxLen(0x01) == RDCUPR_XFER_DEFAULT &&
          MaxLen(0x82) == RDCUPR_XFER_DEFAULT && Info().OutSize == RDCUPR_XFER_DEFAULT);
    Finish(__LINE__, 0);

    /* for memory: not again, nothing left */
    Start(ConfigA, sizeof(ConfigA), 1);
    FakeLe.OpenStatus = RDCUCL_E_NOMEM;
    CHECK(Attach(0) == RDCUCL_E_NOMEM && PipesOpen() == 0);
    Finish(__LINE__, 0);

    /* memory for the instance or a buffer: nothing left */
    Start(ConfigA, sizeof(ConfigA), 1);
    ClFhMemFailAt = 2;
    CHECK(Attach(0) == RDCUCL_E_NOMEM && PipesOpen() == 0);
    Finish(__LINE__, 0);
    Start(ConfigA, sizeof(ConfigA), 1);
    ClFhMemFailAt = 1;
    CHECK(Attach(0) == RDCUCL_E_NOMEM);
    Finish(__LINE__, 0);

    /* a printer that answers no id still prints */
    Start(ConfigA, sizeof(ConfigA), 1);
    IdFail[0] = RDCUCL_E_STALL;
    IdFails = 1;
    CHECK(Attach(0) == RDCUCL_OK && DescIs("USB printer"));
    CHECK(SetupCount == 2);                 /* interface 0: not asked again */
    Finish(__LINE__, 0);

    /* the bidirectional quirk: the IN endpoint dropped */
    Start(ConfigA, sizeof(ConfigA), 1);
    Device[8] = 0xF9;
    Device[9] = 0x04;
    Device[10] = 0x0D;
    Device[11] = 0x00;
    CHECK(Attach(0) == RDCUCL_OK);
    CHECK(PipesOpen() == 1 && Pipe(0x82) == NULL && Info().InSize == 0);
    CHECK((Info().Flags & RDCUPR_F_BIDI) == 0 && Info().Protocol == RDCUPR_PROTO_UNI);
    CHECK(Bind() == RDCUCL_OK);
    {
        UCHAR b[4];
        CHECK(Read(b, 4) == RDCUPR_E_NO_IN);
    }
    Device[8] = 0x34;
    Device[9] = 0x12;
    Device[10] = 0x78;
    Device[11] = 0x56;
    Finish(__LINE__, 0);

    /* protocol 03 alone: started, data refused */
    Start(ConfigC, sizeof(ConfigC), 1);
    CHECK(Attach(0) == RDCUCL_OK && Info().Protocol == RDCUPR_PROTO_1284_4);
    CHECK((Info().Flags & RDCUPR_F_1284_4) != 0 && !FakeLe.Dev.Selected[0]);
    CHECK(Bind() == RDCUCL_OK && Write((const UCHAR *)"x", 1) == RDCUPR_E_NO_DATA);
    Finish(__LINE__, 0);

    /* the device gone at the attach */
    Start(ConfigA, sizeof(ConfigA), 1);
    FakeLe.Dev.Gone = TRUE;
    CHECK(Attach(0) == RDCUCL_E_GONE && PipesOpen() == 0);
    Finish(__LINE__, 0);
}

/* ------------------------------------------------------------------ */
/* The class requests                                                 */
/* ------------------------------------------------------------------ */

/* The URB the adapter over URBs makes of a SETUP packet: its function. */
static ULONG UrbFunction(const UCHAR *setup, ULONG want)
{
    RDCUCL_AU_CONTROL c;

    if (RdcuClAuControlPlan(setup, want, (BOOLEAN)(want != 0), RDCUPR_CTRL_MS, &c) != RDCUCL_OK)
        return 0xFFFFFFFFUL;
    return c.Function;
}

static void TestClass(void)
{
    UCHAR id[RDCUPR_ID_MAX + 2], st = 0;
    ULONG got = 0, k;
    static char longid[1100];

    /* interface 1: the spec's wIndex 0x0100 fails, the plain interface
       answers and is kept */
    Start(ConfigB, sizeof(ConfigB), 2);
    IdFail[0] = RDCUCL_E_STALL;
    IdFails = 1;
    CHECK(Attach(1) == RDCUCL_OK);
    CHECK(SetupCount == 3 && Word(Setups[0] + 4) == 0x0100 && Word(Setups[1] + 4) == 0x0001);
    CHECK(DescIs("ACME Jet 1") && !FakeLe.Dev.Selected[1]);
    SetupCount = 0;
    CHECK(DevId(Inst, id, sizeof(id), &got) == RDCUCL_OK);
    CHECK(SetupCount == 1 && Word(Setups[0] + 4) == 0x0001 && got == IdLength);
    CHECK(memcmp(id, IdData, got) == 0);
    Finish(__LINE__, 0);

    /* an answer under 2 bytes is asked again the same way */
    Start(ConfigB, sizeof(ConfigB), 2);
    IdShort = 1;
    CHECK(Attach(1) == RDCUCL_OK);
    CHECK(Word(Setups[0] + 4) == 0x0100 && Word(Setups[1] + 4) == 0x0001);
    CHECK(DescIs("ACME Jet 1"));
    Finish(__LINE__, 0);

    /* both forms fail: the failure; nothing kept */
    Start(ConfigB, sizeof(ConfigB), 2);
    CHECK(Attach(1) == RDCUCL_OK);
    IdFail[0] = RDCUCL_E_STALL;
    IdFail[1] = RDCUCL_E_TIMEOUT;
    IdFails = 2;
    SetupCount = 0;
    CHECK(DevId(Inst, id, sizeof(id), &got) == RDCUCL_E_TIMEOUT && got == 0);
    CHECK(SetupCount == 2);
    Finish(__LINE__, 0);

    /* interface 0: one form only; the caller's cap, and its floor */
    Start(ConfigA, sizeof(ConfigA), 1);
    CHECK(Attach(0) == RDCUCL_OK);
    SetupCount = 0;
    IdShort = 1;
    CHECK(DevId(Inst, id, sizeof(id), &got) == RDCUCL_E_SHORT && SetupCount == 1);
    CHECK(DevId(Inst, id, 1, &got) == RDCUCL_E_PARAM && SetupCount == 1);
    CHECK(DevId(Inst, id, 10, &got) == RDCUCL_OK && got == 10 && Wants[1] == 10);
    CHECK(memcmp(id, IdData, 10) == 0);
    /* the longest id, 1,023 bytes after its length, read whole */
    for (k = 0; k < sizeof(longid) - 1; k++)
        longid[k] = (char)('A' + k % 26);
    longid[RDCUPR_ID_MAX] = 0;
    SetId(longid);
    CHECK(DevId(Inst, id, sizeof(id), &got) == RDCUCL_OK && got == RDCUPR_ID_MAX + 2);
    CHECK(memcmp(id, IdData, got) == 0 && RdcuPrIdLength(id, got) == RDCUPR_ID_MAX);

    /* GET_PORT_STATUS */
    PortByte = 0x30;
    SetupCount = 0;
    CHECK(PortSt(Inst, &st) == RDCUCL_OK && st == 0x30);
    CHECK(Setups[0][0] == 0xA1 && Setups[0][1] == 1 && Word(Setups[0] + 4) == 0);
    CHECK(RdcuPrLastStatus(Inst, &st) && st == 0x30);
    CHECK(RdcuPrStatusError(1, st) == RDCUPR_ERR_PAPER);
    PortLength = 0;
    CHECK(PortSt(Inst, &st) == RDCUCL_E_SHORT);
    PortFail = RDCUCL_E_STALL;
    CHECK(PortSt(Inst, &st) == RDCUCL_E_STALL);
    CHECK(RdcuPrLastStatus(Inst, &st) && st == 0x30);
    PortByte = 0x18;
    PortFail = RDCUCL_E_BABBLE;
    st = 0xFF;
    CHECK(PortSt(Inst, &st) == RDCUCL_E_BABBLE && st == 0xFF);
    CHECK(RdcuPrLastStatus(Inst, &st) && st == 0x30);

    /* SOFT_RESET: 21h */
    SetupCount = 0;
    CHECK(SoftRst(Inst) == RDCUCL_OK && SetupCount == 1 && Setups[0][0] == 0x21);
    CHECK(Setups[0][1] == 2 && Word(Setups[0] + 4) == 0 && Word(Setups[0] + 6) == 0);
    CHECK((Info().Flags & RDCUPR_F_RESET_OTHER) == 0);
    /* 21h refused: 23h, kept */
    Fail21 = 1;
    SetupCount = 0;
    CHECK(SoftRst(Inst) == RDCUCL_OK && SetupCount == 2 && Setups[1][0] == 0x23);
    CHECK((Info().Flags & RDCUPR_F_RESET_OTHER) != 0);
    SetupCount = 0;
    CHECK(SoftRst(Inst) == RDCUCL_OK && SetupCount == 1 && Setups[0][0] == 0x23);
    Finish(__LINE__, 0);

    /* both refused: the failure, nothing kept */
    Start(ConfigA, sizeof(ConfigA), 1);
    CHECK(Attach(0) == RDCUCL_OK);
    Fail21 = 1;
    Fail23 = 1;
    CHECK(SoftRst(Inst) == RDCUCL_E_STALL && (Info().Flags & RDCUPR_F_RESET_OTHER) == 0);
    SetupCount = 0;
    CHECK(SoftRst(Inst) == RDCUCL_OK && Setups[0][0] == 0x21);

    /* record 0040, section 5: each SETUP packet the core sends, as the
       adapter over URBs carries it: SOFT_RESET's 1.0 form to "other" as
       URB_FUNCTION_CLASS_OTHER, the rest to the interface, the id's data
       stage of 1,025 bytes whole (RDCUCL_AU_MAX_CONTROL is 65,535) */
    {
        static const UCHAR reset_other[8] = { 0x23, 2, 0, 0, 0, 0, 0, 0 };
        static const UCHAR reset_if[8] = { 0x21, 2, 0, 0, 0, 0, 0, 0 };
        static const UCHAR status[8] = { 0xA1, 1, 0, 0, 0, 0, 1, 0 };
        static const UCHAR devid[8] = { 0xA1, 0, 0, 0, 1, 0, 0x01, 0x04 };
        RDCUCL_AU_CONTROL c;

        CHECK(UrbFunction(reset_other, 0) == RDCUCL_AU_FN_CLASS_OTHER);
        CHECK(UrbFunction(reset_if, 0) == RDCUCL_AU_FN_CLASS_INTERFACE);
        CHECK(UrbFunction(status, 1) == RDCUCL_AU_FN_CLASS_INTERFACE);
        CHECK(UrbFunction(devid, RDCUPR_ID_MAX + 2) == RDCUCL_AU_FN_CLASS_INTERFACE);
        CHECK(RdcuClAuControlPlan(devid, RDCUPR_ID_MAX + 2, TRUE, RDCUPR_CTRL_MS, &c) == RDCUCL_OK &&
              c.Length == RDCUPR_ID_MAX + 2 && c.Index == 0x0001 &&
              (c.TransferFlags & RDCUCL_AU_TF_IN) != 0 && (c.TransferFlags & RDCUCL_AU_TF_SHORT_OK) != 0);
        CHECK(RDCUCL_AU_MAX_CONTROL >= RDCUPR_ID_MAX + 2);
        /* and each the core sent here, as it sent it */
        for (k = 0; k < SetupCount && k < 64; k++)
            CHECK(UrbFunction(Setups[k], Wants[k]) != 0xFFFFFFFFUL &&
                  UrbFunction(Setups[k], Wants[k]) != RDCUCL_AU_FN_CONTROL_TRANSFER);
    }
    Finish(__LINE__, 0);

    /* the device gone: the requests answer it */
    Start(ConfigA, sizeof(ConfigA), 1);
    CHECK(Attach(0) == RDCUCL_OK);
    FakeLe.Dev.Gone = TRUE;
    CHECK(PortSt(Inst, &st) == RDCUCL_E_GONE);
    CHECK(SoftRst(Inst) == RDCUCL_E_GONE);
    Finish(__LINE__, 0);
}

/* ------------------------------------------------------------------ */
/* The write                                                          */
/* ------------------------------------------------------------------ */

static UCHAR Job[40000];
static UCHAR Took[40000];

static void Polled3(void)
{
    CHECK(Out(0x01, NULL) == 3);
}

static void Polled(void)
{
    /* the transfer ends while the status is read: the next one waits for
       the read's end */
    CHECK(Out(0x01, NULL) == 16384);
    CHECK(Queued(0x01) == 0);
}

/* The device ends a write and a read inside a class request's wait. */
static void EndBoth(void)
{
    CHECK(Out(0x01, NULL) == 3);
    CHECK(In(0x82, (const UCHAR *)"id", 2));
    CHECK(Writes == 0 && Reads == 0);
}

/* What another context does while the engine is in its submit. */
static void CancelInSubmit(RDCUCL_XFER *x)
{
    (void)x;
    RdcuPrCancel(Inst, RDCUPR_WRITE);
}

static void LimitInSubmit(RDCUCL_XFER *x)
{
    (void)x;
    ClFhSetClock(RdcuClClockMs() + 100);
    Deferred();
}

/* The transfer completes at once after the submit, on another processor as
   it were, before the engine's submit has done its bookkeeping: the next
   one is left to Work; a cancel asked then finds no transfer to end. */
static ULONG ChainSeen;

static void CompleteAtOnce(RDCUCL_XFER *x)
{
    (void)x;
    CHECK(Out(0x01, NULL) == 16384);
    ChainSeen = Queued(0x01);
}

static void CompleteAndCancel(RDCUCL_XFER *x)
{
    CompleteAtOnce(x);
    RdcuPrCancel(Inst, RDCUPR_WRITE);
}

/* A suspend's cancel refused (a device reset's gate, as it were): the
   transfer ends a millisecond later by the reset's own drain. */
static void DrainLater(RDCUCL_HOST *host, PVOID context)
{
    (void)host;
    (void)context;
    if (Queued(0x01) != 0)
        CHECK(Fail(0x01, RDCUCL_E_CANCELLED, 0));
}

static void WriteAgain(void)
{
    CHECK(Write(Job, 10) == RDCUCL_OK);
}

static void TestWrite(void)
{
    ULONG k, at, n;
    UCHAR b[4];

    for (k = 0; k < sizeof(Job); k++)
        Job[k] = (UCHAR)(k * 7 + k / 256);

    /* refused: no callbacks, nothing, busy */
    Start(ConfigA, sizeof(ConfigA), 1);
    CHECK(Attach(0) == RDCUCL_OK);
    CHECK(Write(Job, 10) == RDCUCL_E_PARAM);
    CHECK(Bind() == RDCUCL_OK);
    CHECK(Write(Job, 0) == RDCUCL_E_PARAM && Write(NULL, 10) == RDCUCL_E_PARAM);
    CHECK(Write(Job, 10) == RDCUCL_OK && Write(Job, 10) == RDCUCL_E_BUSY);
    CHECK(RdcuPrBind(Inst, NULL) == RDCUCL_E_BUSY);
    CHECK(Out(0x01, NULL) == 10 && Writes == 1 && WMoved == 10 && WStatus == RDCUCL_OK);
    CHECK(RdcuPrBind(Inst, NULL) == RDCUCL_OK && Write(Job, 10) == RDCUCL_E_PARAM);
    Finish(__LINE__, 0);

    /* a job in transfers of the pipe's size, each copied, the last short */
    Open();
    CHECK(Write(Job, sizeof(Job)) == RDCUCL_OK);
    for (at = 0; (n = Out(0x01, Took + at)) != 0; at += n)
        CHECK(n == (at < 32768 ? 16384U : 7232U));
    CHECK(at == sizeof(Job) && memcmp(Took, Job, sizeof(Job)) == 0);
    CHECK(Writes == 1 && WMoved == sizeof(Job) && WStatus == RDCUCL_OK);
    CHECK(Pipe(0x01)->Head == NULL && (MaxLen(0x01) == 16384));
    /* a callback may write again */
    AfterWrite = WriteAgain;
    CHECK(Write(Job, 5) == RDCUCL_OK && Out(0x01, NULL) == 5 && Writes == 2);
    CHECK(Queued(0x01) == 1 && Out(0x01, NULL) == 10 && Writes == 3 && WMoved == 10);
    Finish(__LINE__, 0);

    /* the status read every 1,500 ms while a transfer waits, none before */
    Open();
    CHECK(Write(Job, 100) == RDCUCL_OK && Host.TimerPending);
    Advance(RDCUPR_READ_MS);
    Deferred();                             /* a run asked for something else */
    Work();
    Advance(RDCUPR_SLICE_MS - 1 - RDCUPR_READ_MS);
    Deferred();
    Work();
    CHECK(SetupCount == 0);
    Advance(1);
    CHECK(Host.Wakes != 0);
    Work();
    CHECK(SetupCount == 1 && Setups[0][0] == 0xA1 && Setups[0][1] == 1);
    Advance(RDCUPR_SLICE_MS);
    Work();
    CHECK(SetupCount == 2);
    CHECK(Out(0x01, NULL) == 100 && Writes == 1 && WStatus == RDCUCL_OK);
    /* no read once the write has ended */
    Advance(RDCUPR_SLICE_MS);
    Work();
    CHECK(SetupCount == 2);
    Finish(__LINE__, 0);

    /* the next transfer after a status read under way, from Work */
    Open();
    CHECK(Write(Job, 20000) == RDCUCL_OK);
    DuringStatus = Polled;
    Advance(RDCUPR_SLICE_MS);
    Work();
    CHECK(DuringStatus == NULL && Queued(0x01) == 1 && Pipe(0x01)->Head->Length == 20000 - 16384);
    CHECK(Out(0x01, NULL) == 20000 - 16384 && Writes == 1 && WMoved == 20000);
    Finish(__LINE__, 0);

    /* the limit, from each transfer's submission: given up, the status
       read, then the end, short */
    Open();
    RdcuPrSetTimeouts(Inst, 3000, 0);
    CHECK(Write(Job, 20000) == RDCUCL_OK);
    Advance(2500);
    Work();
    CHECK(Out(0x01, NULL) == 16384);        /* the first at 2,500 ms */
    Advance(2500);
    Work();
    CHECK(FakeLeCancelsPending() == 0 && Writes == 0);   /* the second's own 3,000 */
    SetupCount = 0;
    Advance(500);
    CHECK(FakeLeCancelsPending() == 1);
    CHECK(FakeLeCancelWork() == 1 && Writes == 0);
    Work();
    CHECK(SetupCount == 1 && Setups[0][1] == 1);
    CHECK(Writes == 1 && WMoved == 16384 && WStatus == RDCUCL_E_TIMEOUT);
    /* the next write goes on */
    CHECK(Write(Job, 3) == RDCUCL_OK && Out(0x01, NULL) == 3 && Writes == 2);
    /* the timeouts are the next write's */
    CHECK(Write(Job, 3) == RDCUCL_OK);
    RdcuPrSetTimeouts(Inst, 100, 0);
    Advance(3000);
    CHECK(FakeLeCancelsPending() == 1 && FakeLeCancelWork() == 1);
    Work();
    CHECK(Writes == 3 && WStatus == RDCUCL_E_TIMEOUT && WMoved == 0);
    CHECK(Write(Job, 3) == RDCUCL_OK);
    Advance(100);
    CHECK(FakeLeCancelsPending() == 1 && FakeLeCancelWork() == 1);
    Work();
    CHECK(Writes == 4 && WStatus == RDCUCL_E_TIMEOUT);
    Finish(__LINE__, 0);

    /* a failed transfer: its bytes counted, the pipe reset, the status
       read, the end with its status */
    Open();
    CHECK(Write(Job, 20000) == RDCUCL_OK && Out(0x01, NULL) == 16384);
    CHECK(Fail(0x01, RDCUCL_E_STALL, 100));
    CHECK(Writes == 0 && FakeLe.PipeResets == 0);
    Work();
    CHECK(FakeLe.PipeResets == 1 && SetupCount == 1);
    CHECK(Writes == 1 && WMoved == 16484 && WStatus == RDCUCL_E_STALL);
    CHECK(Write(Job, 3) == RDCUCL_OK && Out(0x01, NULL) == 3 && Writes == 2);
    Finish(__LINE__, 0);

    /* a cancel: the transfer ended, the bytes moved before it */
    Open();
    CHECK(Write(Job, 20000) == RDCUCL_OK && Out(0x01, NULL) == 16384);
    Cancel(RDCUPR_WRITE);
    CHECK(Writes == 0 && FakeLeCancelWork() == 1);
    CHECK(Writes == 1 && WMoved == 16384 && WStatus == RDCUCL_E_CANCELLED);
    /* ended first: the cancel finds nothing */
    CHECK(Write(Job, 3) == RDCUCL_OK);
    Cancel(RDCUPR_WRITE);
    CHECK(Out(0x01, NULL) == 3 && FakeLeCancelWork() == 1);
    CHECK(Writes == 2 && WStatus == RDCUCL_OK && WMoved == 3);
    /* a cancel of nothing */
    Cancel(RDCUPR_WRITE | RDCUPR_READ);
    CHECK(FakeLeCancelsPending() == 0 && Writes == 2);
    /* a cancel while Work owes the step: Work ends it, the pipe reset */
    CHECK(Write(Job, 3) == RDCUCL_OK && Fail(0x01, RDCUCL_E_IO, 0));
    Cancel(RDCUPR_WRITE);
    Work();
    CHECK(Writes == 3 && WStatus == RDCUCL_E_CANCELLED && FakeLe.PipeResets == 1);
    Finish(__LINE__, 0);

    /* the first transfer refused: no callback, nothing taken */
    Open();
    FakeLe.RefuseNext = RDCUCL_E_IO;
    CHECK(Write(Job, 3) == RDCUCL_E_IO && Writes == 0 && Queued(0x01) == 0);
    CHECK(Write(Job, 3) == RDCUCL_OK && Out(0x01, NULL) == 3 && Writes == 1);
    /* a later one refused: the end, with what was moved */
    CHECK(Write(Job, 20000) == RDCUCL_OK);
    FakeLe.RefuseNext = RDCUCL_E_IO;
    CHECK(Out(0x01, NULL) == 16384 && Writes == 2 && WMoved == 16384 && WStatus == RDCUCL_E_IO);
    Finish(__LINE__, 0);

    /* a write and a read that end inside a class request: their callbacks
       from the next Work, none inside the request (section 3.1); until
       then each is owed, and another refused */
    Open();
    CHECK(Write(Job, 3) == RDCUCL_OK && Read(b, 4) == RDCUCL_OK);
    DuringStatus = EndBoth;
    {
        UCHAR st = 0;
        CHECK(PortSt(Inst, &st) == RDCUCL_OK && DuringStatus == NULL);
    }
    CHECK(Writes == 0 && Reads == 0 && Host.Wakes != 0);
    CHECK(Write(Job, 3) == RDCUCL_E_BUSY && Read(b, 4) == RDCUCL_E_BUSY);
    CHECK(RdcuPrBind(Inst, NULL) == RDCUCL_E_BUSY);
    Work();
    CHECK(Writes == 1 && WMoved == 3 && WStatus == RDCUCL_OK);
    CHECK(Reads == 1 && RMoved == 2 && RStatus == RDCUCL_OK && memcmp(b, "id", 2) == 0);
    /* owed at the detach: made there */
    CHECK(Write(Job, 3) == RDCUCL_OK);
    DuringStatus = Polled3;
    {
        UCHAR st = 0;
        CHECK(PortSt(Inst, &st) == RDCUCL_OK && Writes == 1);
    }
    Finish(__LINE__, 0);
    CHECK(Writes == 2 && WStatus == RDCUCL_OK && Gones == 1);

    /* a cancel asked while the transfer is being submitted: made once the
       layer below has it */
    Open();
    FakeLe.SubmitHook = CancelInSubmit;
    CHECK(Write(Job, 3) == RDCUCL_OK && Writes == 0);
    CHECK(FakeLeCancelsPending() == 1 && FakeLeCancelWork() == 1);
    CHECK(Writes == 1 && WStatus == RDCUCL_E_CANCELLED && WMoved == 0);
    /* the limit passed the same way */
    RdcuPrSetTimeouts(Inst, 100, 0);
    FakeLe.SubmitHook = LimitInSubmit;
    CHECK(Write(Job, 3) == RDCUCL_OK);
    CHECK(FakeLeCancelsPending() == 1 && FakeLeCancelWork() == 1 && Writes == 1);
    Work();
    CHECK(Writes == 2 && WStatus == RDCUCL_E_TIMEOUT);
    /* a write begun from its callback while the late cancel is on its way
       waits for it, and is not the one ended */
    CHECK(Write(Job, 3) == RDCUCL_OK && Out(0x01, NULL) == 3 && Writes == 3 && WStatus == RDCUCL_OK);
    Finish(__LINE__, 0);

    /* a transfer that completes before the submit's bookkeeping is done:
       the next transfer from Work, after it; with a cancel then, ended once */
    Open();
    FakeLe.AcceptedHook = CompleteAtOnce;
    ChainSeen = 99;
    CHECK(Write(Job, 20000) == RDCUCL_OK && ChainSeen == 0 && Writes == 0);
    Work();
    CHECK(Queued(0x01) == 1 && Out(0x01, NULL) == 20000 - 16384);
    CHECK(Writes == 1 && WMoved == 20000 && WStatus == RDCUCL_OK);
    FakeLe.AcceptedHook = CompleteAndCancel;
    CHECK(Write(Job, 20000) == RDCUCL_OK && ChainSeen == 0);
    Work();
    CHECK(Queued(0x01) == 0 && Writes == 2 && WMoved == 16384 && WStatus == RDCUCL_E_CANCELLED);
    CHECK(FakeLeCancelsPending() == 0);
    Finish(__LINE__, 0);

    /* a suspend whose cancel is refused waits for the transfer's own end,
       and the write is ended once, by it */
    Open();
    CHECK(Write(Job, 3) == RDCUCL_OK);
    FakeLe.PipeCancelStatus = RDCUCL_E_BUSY;
    Host.WaitHook = DrainLater;
    ClFhEnter(&Host, CLFH_ENT_SUSPEND);
    CHECK(RdcuPrClass.Suspend(Inst) == RDCUCL_SUSPEND_QUIET);
    ClFhLeave(&Host, CLFH_ENT_SUSPEND);
    ClFhSetContext(CLFH_CTX_WORK);
    Host.WaitHook = NULL;
    CHECK(Writes == 1 && WStatus == RDCUCL_E_CANCELLED && Queued(0x01) == 0);
    Finish(__LINE__, 0);
    CHECK(Writes == 1);

    /* the device gone: the end, then Gone from Work, once; refused after */
    Open();
    CHECK(Write(Job, 3) == RDCUCL_OK && Fail(0x01, RDCUCL_E_GONE, 0));
    CHECK(Writes == 1 && WStatus == RDCUCL_E_GONE && Gones == 0);
    Work();
    Work();
    CHECK(Gones == 1 && Write(Job, 3) == RDCUCL_E_GONE && Read(b, 4) == RDCUCL_E_GONE);
    Finish(__LINE__, 0);
    CHECK(Gones == 1);

    /* a kept transfer: the end, the pipe used no more, its memory kept at
       the detach (the instance and the OUT buffer) */
    Open();
    CHECK(Write(Job, 3) == RDCUCL_OK && FakeLeKeep(Pipe(0x01)));
    Cancel(RDCUPR_WRITE);
    CHECK(FakeLeCancelWork() == 1 && Writes == 1 && WStatus == RDCUCL_E_KEPT && WMoved == 0);
    CHECK(Write(Job, 3) == RDCUCL_E_KEPT);
    CHECK(Read(b, 4) == RDCUCL_OK && In(0x82, (const UCHAR *)"ok", 2) && Reads == 1);
    /* a suspend cannot prove it quiet; a detach with no resume after it */
    ClFhEnter(&Host, CLFH_ENT_SUSPEND);
    CHECK(RdcuPrClass.Suspend(Inst) == 0);
    ClFhLeave(&Host, CLFH_ENT_SUSPEND);
    ClFhSetContext(CLFH_CTX_WORK);
    Finish(__LINE__, 2);
}

/* ------------------------------------------------------------------ */
/* The read                                                           */
/* ------------------------------------------------------------------ */

static void TestRead(void)
{
    UCHAR b[64];

    Open();
    memset(b, 0, sizeof(b));
    CHECK(Read(b, 100) == RDCUCL_OK && Queued(0x82) == 1);
    CHECK(Pipe(0x82)->Head->Length == 100 && (Pipe(0x82)->Head->Flags & RDCUCL_XF_SHORT_OK) != 0);
    CHECK(Read(b, 100) == RDCUCL_E_BUSY);
    CHECK(In(0x82, (const UCHAR *)"@PJL INFO", 9) && Reads == 1 && RMoved == 9 && RStatus == RDCUCL_OK);
    CHECK(memcmp(b, "@PJL INFO", 9) == 0 && Queued(0x82) == 0);
    CHECK(Read(b, 0) == RDCUCL_E_PARAM);

    /* the read's limit, 1,000 ms by default: what came, 0 */
    CHECK(Read(b, 64) == RDCUCL_OK);
    Advance(RDCUPR_READ_MS - 1);
    CHECK(FakeLeCancelsPending() == 0);
    Advance(1);
    CHECK(FakeLeCancelsPending() == 1 && FakeLeCancelWork() == 1);
    CHECK(Reads == 2 && RMoved == 0 && RStatus == RDCUCL_OK);
    /* its own */
    RdcuPrSetTimeouts(Inst, 0, 250);
    CHECK(Read(b, 64) == RDCUCL_OK);
    Advance(250);
    CHECK(FakeLeCancelWork() == 1 && Reads == 3 && RStatus == RDCUCL_OK);

    /* a failure: the pipe reset, no bytes */
    CHECK(Read(b, 64) == RDCUCL_OK && Fail(0x82, RDCUCL_E_STALL, 3));
    CHECK(Reads == 3);
    Work();
    CHECK(FakeLe.PipeResets == 1 && Reads == 4 && RMoved == 0 && RStatus == RDCUCL_E_STALL);
    CHECK(SetupCount == 0);                 /* a read reads no status */

    /* a cancel */
    CHECK(Read(b, 64) == RDCUCL_OK);
    Cancel(RDCUPR_READ);
    CHECK(FakeLeCancelWork() == 1 && Reads == 5 && RStatus == RDCUCL_E_CANCELLED);

    /* An over-length completion won the race with the read-limit cancel. */
    memset(b, 0xA5, sizeof(b));
    CHECK(Read(b, sizeof(b)) == RDCUCL_OK);
    Advance(250);
    CHECK(FakeLeCancelsPending() == 1);
    memset(Pipe(0x82)->Head->Buffer, 0x42, 13);
    CHECK(Fail(0x82, RDCUCL_E_BABBLE, sizeof(b)) && Reads == 5);
    (void)FakeLeCancelWork();
    Work();
    CHECK(Reads == 6 && RStatus == RDCUCL_E_BABBLE && RMoved == 0);
    CHECK(b[0] == 0xA5 && b[sizeof(b) - 1] == 0xA5);

    CHECK(Read(b, sizeof(b)) == RDCUCL_OK);
    Cancel(RDCUPR_READ);
    CHECK(Fail(0x82, RDCUCL_E_BABBLE, sizeof(b)));
    (void)FakeLeCancelWork();
    CHECK(Reads == 7 && RStatus == RDCUCL_E_CANCELLED && RMoved == 0);
    CHECK(b[0] == 0xA5 && b[sizeof(b) - 1] == 0xA5);
    Finish(__LINE__, 0);
}

/* ------------------------------------------------------------------ */
/* Detach, device reset, suspend                                      */
/* ------------------------------------------------------------------ */

static void TestEnds(void)
{
    UCHAR b[64];

    /* a write and a read taken at the detach: each ended once, as gone,
       with the bytes moved; then Gone, once */
    Open();
    CHECK(Write(Job, 20000) == RDCUCL_OK && Out(0x01, NULL) == 16384);
    CHECK(Read(b, 64) == RDCUCL_OK);
    Finish(__LINE__, 0);
    CHECK(Writes == 1 && WMoved == 16384 && WStatus == RDCUCL_E_GONE);
    CHECK(Reads == 1 && RMoved == 0 && RStatus == RDCUCL_E_GONE && Gones == 1);

    /* one owed to Work at the detach */
    Open();
    CHECK(Write(Job, 3) == RDCUCL_OK && Fail(0x01, RDCUCL_E_STALL, 0));
    Finish(__LINE__, 0);
    CHECK(Writes == 1 && WStatus == RDCUCL_E_GONE && Gones == 1);

    /* a device reset: the drains end what is in flight, as cancelled; the
       alternate selected and the pipes opened again; then on */
    Open();
    CHECK(Write(Job, 3) == RDCUCL_OK && Read(b, 64) == RDCUCL_OK);
    CHECK(DevReset() == RDCUCL_OK && FakeLe.DevResets == 1);
    CHECK(Writes == 1 && WStatus == RDCUCL_E_CANCELLED && Reads == 1 && RStatus == RDCUCL_E_CANCELLED);
    CHECK(PipesOpen() == 2 && FakeLe.Dev.Alt[0] == 1 && MaxLen(0x01) == RDCUPR_XFER_WANT);
    Work();
    CHECK(Write(Job, 3) == RDCUCL_OK && Out(0x01, NULL) == 3 && Writes == 2 && WStatus == RDCUCL_OK);
    /* one that finds the device gone */
    FakeLe.PortResetStatus = RDCUCL_E_GONE;
    CHECK(DevReset() == RDCUCL_E_GONE && PipesOpen() == 0);
    Work();
    CHECK(Gones == 1 && Write(Job, 3) == RDCUCL_E_GONE);
    Finish(__LINE__, 0);
    CHECK(Gones == 1);

    /* one that fails otherwise: the pipes closed, refused with its status */
    Open();
    FakeLe.PortResetStatus = RDCUCL_E_IO;
    CHECK(DevReset() == RDCUCL_E_IO && PipesOpen() == 0);
    CHECK(Write(Job, 3) == RDCUCL_E_IO && Gones == 0);
    Finish(__LINE__, 0);

    /* a suspend: what is in flight ended as cancelled, none taken until
       the resume */
    Open();
    CHECK(Write(Job, 3) == RDCUCL_OK && Read(b, 64) == RDCUCL_OK);
    ClFhEnter(&Host, CLFH_ENT_SUSPEND);
    CHECK(RdcuPrClass.Suspend(Inst) == RDCUCL_SUSPEND_QUIET);
    ClFhLeave(&Host, CLFH_ENT_SUSPEND);
    ClFhSetContext(CLFH_CTX_WORK);
    CHECK(Writes == 1 && WStatus == RDCUCL_E_CANCELLED && Reads == 1 && RStatus == RDCUCL_E_CANCELLED);
    CHECK(Write(Job, 3) == RDCUCL_E_REFUSED && Read(b, 64) == RDCUCL_E_REFUSED);
    /* a second suspend before the resume */
    ClFhEnter(&Host, CLFH_ENT_SUSPEND);
    CHECK(RdcuPrClass.Suspend(Inst) == RDCUCL_SUSPEND_QUIET);
    ClFhLeave(&Host, CLFH_ENT_SUSPEND);
    ClFhSetContext(CLFH_CTX_WORK);
    CHECK(Writes == 1 && Reads == 1);
    ClFhEnter(&Host, CLFH_ENT_RESUME);
    CHECK(RdcuPrClass.Resume(Inst, RDCUCL_RESUME_LOST) == RDCUCL_OK);
    ClFhLeave(&Host, CLFH_ENT_RESUME);
    ClFhSetContext(CLFH_CTX_WORK);
    CHECK(Write(Job, 3) == RDCUCL_OK && Out(0x01, NULL) == 3 && Writes == 2 && WStatus == RDCUCL_OK);
    Finish(__LINE__, 0);
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuprteBody)
{
    TestAttach();
    TestClass();
    TestWrite();
    TestRead();
    TestEnds();
    CHECK(PlannedCount > 40);
    printf("rdcuprte: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
