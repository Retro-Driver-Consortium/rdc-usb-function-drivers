/*
 * rdcumsxt.c - host test of the storage unit core over an engine its host
 * gives (design record 0047, sections 2 to 4; questions 1048 to 1050):
 * src/basic/storage/rdcumsco.c attached by RdcuMsAttachOver over a fake
 * transport of this test's own, on the fake host of the contract's
 * services (rdcuclfh.c), with the fake lower edge linked and never
 * reached. It checks:
 *
 *   - the attach: the transport refused with more than eight units, with
 *     no command or a largest command of 0; a transport of no unit
 *     attached with none and nothing sent; each unit's INQUIRY, TEST UNIT
 *     READY, MODE SENSE(10) and READ CAPACITY(10) sent through the
 *     transport to its place in the list, the arrival told for each, its
 *     number its place, the protocol 62h, the largest command the
 *     transport's, a device of two units its units readers; no pipe
 *     opened and no control transfer made; a unit with no medium;
 *   - a read of 128 KB split into two commands of 64 KB, the data where it
 *     belongs; a write; each command's bound, its CDB length unpadded, a
 *     command with no data given no address;
 *   - the answers: GOOD; GOOD with fewer bytes moved (a pass-through
 *     answered short, a read answered an error); CHECK CONDITION with
 *     sense, with the autosense bit and a frozen-queue bit beside it, the
 *     sense kept for REQUEST SENSE and no REQUEST SENSE sent, on the
 *     second unit too; with more than 18 bytes of sense, 18 kept; with no
 *     sense, REQUEST SENSE sent through the transport; a sense kept from
 *     one command not given for a later one; a medium change counted;
 *     BUSY and TIMEOUT an error; NO_DEVICE the instance gone, a later
 *     request refused; KEPT the instance dead, a later request answered
 *     no device with nothing sent, its memory kept at the detach;
 *   - the poll by Work; the detach telling each unit it leaves, nothing
 *     left allocated; an attach that finds the device gone during the
 *     units' probe failing, the unit shown already leaving again;
 *   - no service called against the contract's rules.
 *
 * Built and run by scripts/test-msxp.ps1, which also builds the altered
 * copies of rdcumsco.c into it. A host test's code: it uses the C
 * library.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <string.h>
#include "rdcumsun.h"
#include "rdcuclfh.h"
#include "rdcuclfl.h"
#include "rdcuclfb.h"
#include "rdcuclut.h"
#include "rdcumsro.h"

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

#ifdef RDCU_IOS_PERF
static int PerfRefuse, PerfEngine, PerfSplit;
#ifdef RDCUMS_PERF_PROBE
ULONG RdcuMsPerfProbe;
#endif

RDCU_IOTICK RdcuIoTrNow(void) { return (RDCU_IOTICK)RdcuClClockMs() + 1; }

void RdcuIoTrSpan(ULONG phase, RDCU_IOTICK start, RDCU_IOTICK end)
{
    if (phase == RDCU_IOT_ENGINE && start != 0 && end >= start) {
        PerfEngine++;
    }
}

void RdcuIoPerfAccumulate(RDCU_IOT_SPLIT *split, const RDCU_IOT_ROUTE *route, RDCU_IOTICK end)
{
    (void)split;
    (void)route;
    (void)end;
    PerfSplit++;
}

LONG RdcuIoPerfSubmit(RDCUCL_XFER *x, RDCU_IOT_ROUTE *route, int data)
{
    RDCUCL_STATUS st;

    if (PerfRefuse == 1 || (PerfRefuse == 2 && data)) {
        return RDCUCL_E_GONE;
    }
    st = RdcuClXferSubmit(x);
    if (st == RDCUCL_OK) {
        if (route->First == 0) {
            route->First = RdcuIoTrNow();
        }
        route->Urbs += data != 0;
    }
    return st;
}

LONG RdcuIoPerfControl(RDCUCL_DEV *dev, const UCHAR *setup, PVOID buffer,
                       ULONG length, ULONG timeout, ULONG *bytes, RDCU_IOT_ROUTE *route)
{
    if (PerfRefuse == 1) {
        return RDCUCL_E_GONE;
    }
    if (route->First == 0) {
        route->First = RdcuIoTrNow();
    }
    return RdcuClDevControl(dev, setup, buffer, length, timeout, bytes);
}
#endif

/* ------------------------------------------------------------------ */
/* The fake transport: a device of up to eight units                  */
/* ------------------------------------------------------------------ */

#define XT_UNITS    8
#define XT_LOG      512

typedef struct {
    UCHAR   Type;
    UCHAR   Rmb;
    UCHAR   Medium;         /* a medium there */
    UCHAR   Wp;
    UCHAR   Attention;      /* the next command answered 06h/28h */
    ULONG   Last;
    ULONG   Bs;
} XT_UNIT;

typedef struct {
    UCHAR   Unit;
    UCHAR   Op;
    UCHAR   Cdb[16];
    UCHAR   CdbLength;
    UCHAR   Direction;
    ULONG   Length;
    ULONG   TimeoutMs;
    int     DataNull;
} XT_SEEN;

/* An answer forced on the next command of the operation code (0xFF any). */
typedef struct {
    int     Armed;
    UCHAR   Op;
    UCHAR   Status;
    UCHAR   ScsiStatus;
    UCHAR   SenseLength;    /* given (may be more than 18, as a fault) */
    UCHAR   Sense[18];
    ULONG   Transferred;
} XT_FORCE;

static XT_UNIT Units[XT_UNITS];
static XT_SEEN Seen[XT_LOG];
static int NSeen;
static XT_FORCE Force;
static int Ctx;                 /* the transport's context, its address checked */
static int BadCall;             /* a command given outside work context or with a lock held */
static UCHAR Written[0x20000];  /* the writes' data, one after another */
static ULONG WrittenLen;
static int TimedSplit;
static int SplitFirstProgress;
static ULONG WriteLba[4];       /* each write's first block */
static int NWrites;
static UCHAR NoSenseKey;        /* the key a REQUEST SENSE answers with */
static int GoneAfter = -1;      /* commands from this one on answered NO_DEVICE; -1 none */

static void SenseOf(UCHAR *s, UCHAR key, UCHAR asc, UCHAR ascq)
{
    memset(s, 0, 18);
    s[0] = 0x70;
    s[2] = key;
    s[7] = 10;
    s[12] = asc;
    s[13] = ascq;
}

static void Answer(RDCUMS_XCMD *c, UCHAR status, UCHAR scsi, ULONG moved)
{
    c->Status = status;
    c->ScsiStatus = scsi;
    c->Transferred = moved;
}

static void Check2(RDCUMS_XCMD *c, UCHAR key, UCHAR asc, UCHAR ascq)
{
    Answer(c, 0x84, 0x02, 0);   /* ERROR with the autosense bit */
    SenseOf(c->Sense, key, asc, ascq);
    c->SenseLength = 18;
}

static UCHAR Pattern(UCHAR unit, ULONG at)
{
    return (UCHAR)((at * 7) ^ (at >> 9) ^ (unit * 0x31));
}

static ULONG ProbeDelay;
static void (*CommandHook)(const RDCUMS_XCMD *Cmd);

static void XtCommand(void *Context, RDCUMS_XCMD *c)
{
    XT_UNIT *u;
    UCHAR *d = (UCHAR *)c->Data;
    ULONG i;
    ULONG lba;
    ULONG n;

    if (Context != &Ctx || ClFhContext() != CLFH_CTX_WORK || ClFhLocksHeld() != 0) {
        BadCall++;
    }
    if (CommandHook != NULL) {
        CommandHook(c);
    }
    if (NSeen < XT_LOG) {
        Seen[NSeen].Unit = c->Unit;
        Seen[NSeen].Op = c->Cdb[0];
        memcpy(Seen[NSeen].Cdb, c->Cdb, sizeof(Seen[NSeen].Cdb));
        Seen[NSeen].CdbLength = c->CdbLength;
        Seen[NSeen].Direction = c->Direction;
        Seen[NSeen].Length = c->DataLength;
        Seen[NSeen].TimeoutMs = c->TimeoutMs;
        Seen[NSeen].DataNull = (c->Data == NULL);
        NSeen++;
    }
    c->SenseLength = 0;
    if (TimedSplit != 0 && c->Timed) {
        c->Proof.Flags = RDCUST_HANDBACK | RDCUST_TASK_ENDED;
        if (c->Cdb[0] == 0x03) {
            c->Proof.Flags |= RDCUST_PROGRESS;
        } else if (c->Cdb[0] == 0x2A) {
            if (TimedSplit++ == 1) {
                if (SplitFirstProgress) {
                    c->Proof.Flags |= RDCUST_PROGRESS;
                }
            } else {
                c->Proof.Flags |= RDCUST_UNCERTAIN;
                Answer(c, RDCUMS_S_ERROR, 0x02, 0);
                return;
            }
        }
    }
    if (c->ProbeGeneration != 0 && ProbeDelay != 0) {
        ClFhAdvance(ProbeDelay);
    }
    if (GoneAfter >= 0 && NSeen - 1 >= GoneAfter) {
        Answer(c, RDCUMS_S_NO_DEVICE, 0, 0);
        return;
    }
    if (Force.Armed && (Force.Op == 0xFF || Force.Op == c->Cdb[0])) {
        Force.Armed = 0;
        Answer(c, Force.Status, Force.ScsiStatus, Force.Transferred);
        memcpy(c->Sense, Force.Sense, 18);
        c->SenseLength = Force.SenseLength;
        if (Force.Transferred != 0 && d != NULL) {
            for (i = 0; i < Force.Transferred && i < c->DataLength; i++) {
                d[i] = (UCHAR)i;
            }
        }
        return;
    }
    if (c->Unit >= XT_UNITS) {
        Answer(c, RDCUMS_S_ERROR, 0x02, 0);
        return;
    }
    u = &Units[c->Unit];
    if (u->Attention && c->Cdb[0] != 0x12 && c->Cdb[0] != 0x03) {
        u->Attention = 0;
        Check2(c, 0x06, 0x28, 0x00);
        return;
    }
    switch (c->Cdb[0]) {
    case 0x12:                                  /* INQUIRY */
        n = c->DataLength < 36 ? c->DataLength : 36;
        memset(d, ' ', n);
        d[0] = u->Type;
        d[1] = u->Rmb;
        d[4] = 31;
        Answer(c, RDCUMS_S_SUCCESS, 0, n);
        return;
    case 0x00:                                  /* TEST UNIT READY */
        if (!u->Medium) {
            Check2(c, 0x02, 0x3A, 0x00);
            return;
        }
        Answer(c, RDCUMS_S_SUCCESS, 0, 0);
        return;
    case 0x03:                                  /* REQUEST SENSE */
        n = c->DataLength < 18 ? c->DataLength : 18;
        {
            UCHAR s[18];
            SenseOf(s, NoSenseKey, (UCHAR)(NoSenseKey != 0 ? 0x44 : 0), 0);
            memcpy(d, s, n);
        }
        Answer(c, RDCUMS_S_SUCCESS, 0, n);
        return;
    case 0x25:                                  /* READ CAPACITY(10) */
        if (!u->Medium) {
            Check2(c, 0x02, 0x3A, 0x00);
            return;
        }
        d[0] = (UCHAR)(u->Last >> 24);
        d[1] = (UCHAR)(u->Last >> 16);
        d[2] = (UCHAR)(u->Last >> 8);
        d[3] = (UCHAR)u->Last;
        d[4] = (UCHAR)(u->Bs >> 24);
        d[5] = (UCHAR)(u->Bs >> 16);
        d[6] = (UCHAR)(u->Bs >> 8);
        d[7] = (UCHAR)u->Bs;
        Answer(c, RDCUMS_S_SUCCESS, 0, 8);
        return;
    case 0x5A:                                  /* MODE SENSE(10) */
        n = c->DataLength < 8 ? c->DataLength : 8;
        memset(d, 0, n);
        d[1] = 6;
        d[3] = (UCHAR)(u->Wp ? 0x80 : 0);
        Answer(c, RDCUMS_S_SUCCESS, 0, n);
        return;
    case 0x28:                                  /* READ(10) */
        lba = ((ULONG)c->Cdb[2] << 24) | ((ULONG)c->Cdb[3] << 16) | ((ULONG)c->Cdb[4] << 8) | c->Cdb[5];
        for (i = 0; i < c->DataLength; i++) {
            d[i] = Pattern(c->Unit, lba * u->Bs + i);
        }
        Answer(c, RDCUMS_S_SUCCESS, 0, c->DataLength);
        return;
    case 0x2A:                                  /* WRITE(10) */
        lba = ((ULONG)c->Cdb[2] << 24) | ((ULONG)c->Cdb[3] << 16) | ((ULONG)c->Cdb[4] << 8) | c->Cdb[5];
        if (NWrites < 4) {
            WriteLba[NWrites] = lba;
        }
        NWrites++;
        n = WrittenLen < sizeof(Written) ? (ULONG)sizeof(Written) - WrittenLen : 0;
        n = c->DataLength < n ? c->DataLength : n;
        memcpy(Written + WrittenLen, d, n);
        WrittenLen += c->DataLength;
        Answer(c, RDCUMS_S_SUCCESS, 0, c->DataLength);
        return;
    case 0x35:                                  /* SYNCHRONIZE CACHE(10) */
        Answer(c, RDCUMS_S_SUCCESS, 0, 0);
        return;
    default:
        Check2(c, 0x05, 0x20, 0x00);
        return;
    }
}

static int SeenOp(UCHAR op)
{
    int i;
    int n = 0;

    for (i = 0; i < NSeen; i++) {
        if (Seen[i].Op == op) {
            n++;
        }
    }
    return n;
}

/* ------------------------------------------------------------------ */
/* The host's notices                                                 */
/* ------------------------------------------------------------------ */

static RDCUMS_UNIT *Arrived[16];
static int NArrived;
static int NLeft;
static int NChanged;
static RDCUMS_UNIT *LeftLast;

void RdcuMsUnitArrived(RDCUCL_HOST *Host, RDCUMS_UNIT *Unit)
{
    (void)Host;
    if (NArrived < 16) {
        Arrived[NArrived] = Unit;
    }
    NArrived++;
}

void RdcuMsUnitLeft(RDCUCL_HOST *Host, RDCUMS_UNIT *Unit)
{
    (void)Host;
    LeftLast = Unit;
    NLeft++;
}

void RdcuMsMediumChanged(RDCUCL_HOST *Host, RDCUMS_UNIT *Unit)
{
    (void)Host;
    (void)Unit;
    NChanged++;
}

/* ------------------------------------------------------------------ */
/* The host                                                           */
/* ------------------------------------------------------------------ */

static RDCUCL_HOST Host;
static RDCUMS_INST *Inst;
static RDCUMS_XPORT Xp;

static void Start(ULONG units)
{
    ULONG i;

    ClFhReset();
    ClFhHostInit(&Host, NULL, 0);
    FakeLeReset();
    ClFbBind();
    memset(Units, 0, sizeof(Units));
    for (i = 0; i < XT_UNITS; i++) {
        Units[i].Type = 0x00;
        Units[i].Rmb = 0x80;
        Units[i].Medium = 1;
        Units[i].Last = 0x3FFF;
        Units[i].Bs = 512;
    }
    NSeen = 0;
    memset(&Force, 0, sizeof(Force));
    BadCall = 0;
    NArrived = 0;
    NLeft = 0;
    NChanged = 0;
    LeftLast = NULL;
    NoSenseKey = 0;
    CommandHook = NULL;
    Inst = NULL;
    memset(&Xp, 0, sizeof(Xp));
    Xp.Command = XtCommand;
    Xp.Context = &Ctx;
    Xp.Units = units;
    Xp.MaxXfer = 0x100000;
    Xp.Vendor = 0x1234;
    Xp.Product = 0x5678;
    ClFhSetContext(CLFH_CTX_WORK);
}

static RDCUCL_STATUS Attach(void)
{
    RDCUCL_STATUS st;

    ClFhEnter(&Host, CLFH_ENT_ATTACH);
    st = RdcuMsAttachOver(&Host, &Xp, &Inst);
    ClFhLeave(&Host, CLFH_ENT_ATTACH);
    ClFhSetContext(CLFH_CTX_WORK);
    if (st != RDCUCL_OK) {
        Inst = NULL;
    }
    return st;
}

static void Work(void)
{
    ULONG nb = 0;

    ClFhEnter(&Host, CLFH_ENT_WORK);
    (void)RdcuMsClass.Work(Inst, &nb);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    ClFhSetContext(CLFH_CTX_WORK);
}

static void Detach(void)
{
    if (Inst != NULL) {
        ClFhEnter(&Host, CLFH_ENT_DETACH);
        RdcuMsClass.Detach(Inst);
        ClFhLeave(&Host, CLFH_ENT_DETACH);
        ClFhSetContext(CLFH_CTX_WORK);
    }
    Inst = NULL;
}

static void Finish(int kept, int line)
{
    int i;
    int open = 0;

    Detach();
    for (i = 0; i < FAKE_PIPES; i++) {
        if (FakeLe.Pipes[i].InUse) {
            open++;
        }
    }
    Check(open == 0 && FakeLe.Controls == 0, "no pipe opened and no control transfer made", line);
    Check(kept ? ClFhMemLive != 0 : ClFhMemLive == 0, kept ? "the instance's memory kept" : "nothing left allocated",
          line);
    Check(BadCall == 0, "every command given in work context with no lock held", line);
    Check(ClFhViolations() == 0, "no service called against its rules", line);
}

/* A request run now (RdcuMsExecute), in work context. */
static UCHAR SenseBuf[18];
static RDCUMS_REQ Req;

static void Run(RDCUMS_UNIT *u, const UCHAR *cdb, UCHAR len, UCHAR dir, void *data, ULONG length)
{
    memset(&Req, 0, sizeof(Req));
    memset(SenseBuf, 0, sizeof(SenseBuf));
    Req.Unit = u;
    memcpy(Req.Cdb, cdb, len);
    Req.CdbLength = len;
    Req.Direction = dir;
    Req.SenseRoom = 18;
    Req.Sense = SenseBuf;
    Req.Data = data;
    Req.DataLength = length;
    RdcuMsExecute(Inst, &Req);
}

static void Read10(UCHAR *cdb, ULONG lba, USHORT blocks)
{
    memset(cdb, 0, 10);
    cdb[0] = 0x28;
    cdb[2] = (UCHAR)(lba >> 24);
    cdb[3] = (UCHAR)(lba >> 16);
    cdb[4] = (UCHAR)(lba >> 8);
    cdb[5] = (UCHAR)lba;
    cdb[7] = (UCHAR)(blocks >> 8);
    cdb[8] = (UCHAR)blocks;
}

static void Arm(UCHAR op, UCHAR status, UCHAR scsi, UCHAR key, UCHAR asc, UCHAR senseLen, ULONG moved)
{
    Force.Armed = 1;
    Force.Op = op;
    Force.Status = status;
    Force.ScsiStatus = scsi;
    SenseOf(Force.Sense, key, asc, 0);
    Force.SenseLength = senseLen;
    Force.Transferred = moved;
}

static UCHAR Big[0x200200];

/* ------------------------------------------------------------------ */
/* The cases                                                          */
/* ------------------------------------------------------------------ */

static ULONG Qualified;
static ULONG Proved;
static ULONG RejectQualification;

static BOOLEAN XtQualify(void *Context, ULONG Gen, BOOLEAN Release)
{
    CHECK(Context == &Ctx && Gen == 41, "Context == &Ctx && Gen == 41");
    if (Release) {
        Proved++;
    }
    return (BOOLEAN)(!RejectQualification);
}

static void XtQualified(RDCUMS_INST *inst, ULONG gen)
{
    CHECK(inst == Inst && gen == 41, "inst == Inst && gen == 41");
    Qualified++;
}

static ULONG QualifyRound(void)
{
    ULONG nb = 0;
    ULONG result;

    ClFhEnter(&Host, CLFH_ENT_WORK);
    result = RdcuMsClass.Work(Inst, &nb);
    ClFhLeave(&Host, CLFH_ENT_WORK);
    ClFhSetContext(CLFH_CTX_WORK);
    if (result == RDCUCL_WORK_IDLE) {
        return 0;
    }
    CHECK(result == RDCUCL_WORK_PASS_DONE, "result == RDCUCL_WORK_PASS_DONE");
    return nb;
}

static void TestQualification(void)
{
    static const ULONG retry[] = { 1000, 5000, 15000, 30000, 60000 };
    ULONG start;
    ULONG i;
    int n;
    int mode;

    for (mode = 0; mode <= 6; mode++) {
        Start(2);
        Units[0].Rmb = 0;
        Units[1].Rmb = (UCHAR)(mode == 3 ? 0x80 : 0);
        Xp.Qualification = XtQualify;
        CHECK(Attach() == RDCUCL_OK, "Attach() == RDCUCL_OK");
        Qualified = Proved = 0;
        RejectQualification = (ULONG)(mode == 5);
        ProbeDelay = (mode == 4) ? 5000UL : 0;
        CHECK(RdcuMsStartQualification(Inst, 41, XtQualified), "RdcuMsStartQualification(Inst, 41, XtQualified)");
        CHECK(!RdcuMsStartQualification(Inst, 42, XtQualified), "!RdcuMsStartQualification(Inst, 42, XtQualified)");
        n = NSeen;
        start = RdcuClClockMs();
        if (mode <= 1) {
            for (i = 0; i < sizeof(retry) / sizeof(retry[0]); i++) {
                Arm(0, RDCUMS_S_ERROR, 0x02, 0x02, 0x04, 18, 0);
                Force.Sense[13] = 0x07; /* operation in progress */
                CHECK(QualifyRound() == start + retry[i], "QualifyRound() == start + retry[i]");
                CHECK(Qualified == 0 && NSeen == n + (int)i + 1, "Qualified == 0 && NSeen == n + (int)i + 1");
                if (mode == 0) {
                    ClFhSetClock(start + retry[i] - 1);
                    CHECK(QualifyRound() == start + retry[i], "QualifyRound() == start + retry[i]");
                    CHECK(NSeen == n + (int)i + 1, "NSeen == n + (int)i + 1");
                }
                ClFhSetClock(start + retry[i]);
            }
            if (mode == 1) {
                Arm(0, RDCUMS_S_ERROR, 0x02, 0x02, 0x04, 18, 0);
                Force.Sense[13] = 0x01;
            }
        } else if (mode == 2) {
            Units[1].Last++; /* another media geometry on an affected LUN */
        } else if (mode == 6) {
            Arm(0, RDCUMS_S_ERROR, 0x02, 0x06, 0x29, 18, 0);
        }
        CHECK(QualifyRound() == 0, "QualifyRound() == 0");
        if (mode == 6) {
            CHECK(Qualified == 1 && Proved == 1 && NSeen == n + 5,
                  "reset UNIT ATTENTION is consumed before probing capacity");
        } else if (mode == 0) {
            CHECK(Qualified == 1 && Proved == 1 && NSeen == n + 9, "Qualified == 1 && Proved == 1 && NSeen == n + 9");
        } else {
            CHECK(Qualified == 0 && Proved == 0, "Qualified == 0 && Proved == 0");
            n = NSeen;
            ClFhAdvance(70000UL);
            CHECK(QualifyRound() == 0 && NSeen == n, "QualifyRound() == 0 && NSeen == n");
        }
        ProbeDelay = 0;
        Finish(0, __LINE__);
    }
}

static UCHAR CbiOp;
static int CbiBadReset;
static int CbiRejectWrite;
static int CbiFailWriteData;
static ULONG CbiResets;
static ULONG CbiProbes;

static RDCUCL_STATUS CbiTestControl(const UCHAR *setup, PVOID buffer, ULONG want, ULONG *n)
{
    const UCHAR *cdb = (const UCHAR *)buffer;

    if (setup[0] != 0x21 || setup[1] != 0 || want != 12 || cdb == NULL) {
        return RDCUCL_E_STALL;
    }
    *n = want;
    CbiOp = cdb[0];
    if (CbiOp == 0x2A && CbiRejectWrite) {
        CbiRejectWrite = 0;
        *n = 0;
        return RDCUCL_E_STALL;
    }
    if (CbiOp == 0x1D && cdb[1] == 0x04) {
        CbiResets++;
    } else if (CbiOp == 0x00 || CbiOp == 0x25) {
        CbiProbes++;
    }
    return RDCUCL_OK;
}

static void CbiTestWait(RDCUCL_HOST *host, PVOID context)
{
    RDCUCL_PIPE *pipe;
    RDCUCL_XFER *x;
    UCHAR *data;
    int i;

    (void)host;
    (void)context;
    for (i = 0; i < FAKE_PIPES; i++) {
        pipe = &FakeLe.Pipes[i];
        x = pipe->Head;
        if (!pipe->InUse || x == NULL) {
            continue;
        }
        if (CbiOp == 0x2A && CbiFailWriteData != 0 && pipe->Type == 2) {
            CHECK(FakeLeComplete(pipe, CbiFailWriteData == 1 ? RDCUCL_E_STALL : RDCUCL_E_IO, 0),
                  "CBI model fails the write data phase without a byte count");
            return;
        }
        data = (UCHAR *)x->Buffer;
        memset(data, 0, x->Length);
        if (pipe->Type == 3) {
            if (CbiOp == 0x1D && CbiBadReset == 2) {
                CHECK(FakeLeComplete(pipe, RDCUCL_E_TIMEOUT, 0),
                      "CBI model times out reset completion");
                return;
            }
            if (CbiOp == 0x1D && CbiBadReset) {
                data[1] = 1;
            }
        } else if (CbiOp == 0x12 && x->Length >= 36) {
            data[4] = 31;
        } else if (CbiOp == 0x25 && x->Length >= 8) {
            data[3] = 31;
            data[6] = 2;    /* 512 bytes */
        } else if (CbiOp == 0x5A && x->Length >= 8) {
            data[1] = 6;
        } else if (CbiOp == 0x03 && x->Length >= 18) {
            if (CbiFailWriteData == 1) {
                SenseOf(data, 0x0B, 0, 0);
            } else {
                SenseOf(data, 6, 0x29, 0);
            }
        }
        CHECK(FakeLeComplete(pipe, RDCUCL_OK, x->Length), "CBI model completes submitted transfer");
    }
}

static void TestCbiQualification(void)
{
    static const UCHAR cfg[] = {
        9, 2, 39, 0, 1, 1, 0, 0x80, 50,
        9, 4, 0, 0, 3, 8, 6, 0, 0,
        7, 5, 0x81, 2, 64, 0, 0,
        7, 5, 0x02, 2, 64, 0, 0,
        7, 5, 0x83, 3, 2, 0, 1
    };
    int fail;

    for (fail = 0; fail <= 1; fail++) {
        Start(1);
        FakeLe.Config = cfg;
        FakeLe.ConfigLength = sizeof(cfg);
        FakeLe.ControlAnswer = CbiTestControl;
        Host.WaitHook = CbiTestWait;
        CbiBadReset = fail;
        CbiResets = CbiProbes = 0;
        ClFhEnter(&Host, CLFH_ENT_ATTACH);
        CHECK(RdcuMsClass.Attach(&Host, FakeLeDev(), 0, &Inst) == RDCUCL_OK,
              "native CBI attach");
        ClFhLeave(&Host, CLFH_ENT_ATTACH);
        ClFhSetContext(CLFH_CTX_WORK);
        CHECK(NArrived == 1 && CbiResets == 0, "CBI attach reads fixed medium");
        if (Inst != NULL) {
            Qualified = Proved = 0;
            CbiProbes = 0;
            CHECK(RdcuMsStartQualification(Inst, 41, XtQualified),
                  "CBI qualification starts");
            CHECK(QualifyRound() == 0 && CbiResets == 1 && FakeLe.PipeResets == 3,
                  "CBI qualification sends command block reset and restores three pipes");
            CHECK(fail ? (Qualified == 0 && CbiProbes == 0) :
                         (Qualified == 1 && CbiProbes == 2),
                  "CBI reset completion must succeed before readiness and capacity");
            if (!fail) {
                memset(&Req, 0, sizeof(Req));
                Req.Unit = Arrived[0];
                Read10(Req.Cdb, 0, 1);
                Req.Cdb[0] = 0x2A;
                Req.CdbLength = 10;
                Req.Direction = RDCUMS_DIR_OUT;
                Req.Data = Big;
                Req.DataLength = 512;
                Req.Sense = SenseBuf;
                Req.SenseRoom = sizeof(SenseBuf);
                Req.Flags = RDCUMS_RQ_TIMED;
                Req.Timing.AcceptedMs = RdcuClClockMs();
                Req.Timing.ActiveMs = 20000UL;
                Req.Timing.DeadlineMs = Req.Timing.AcceptedMs + 40000UL;
                CbiRejectWrite = 1;
                RdcuMsExecute(Inst, &Req);
                CHECK(Req.Status == (RDCUMS_S_ERROR | RDCUMS_S_SENSE_VALID) &&
                      Req.Proof.Flags == (RDCUST_NEVER_STARTED | RDCUST_HANDBACK |
                                          RDCUST_TASK_ENDED | RDCUST_DISPATCHED),
                      "timed CBI preserves the failed write and learns from reset sense");

                CbiFailWriteData = 1;
                RdcuMsExecute(Inst, &Req);
                CHECK((Req.Proof.Flags & (RDCUST_UNCERTAIN | RDCUST_REPLAY_SAFE)) == RDCUST_UNCERTAIN,
                      "timed CBI: zero reported bytes and ABORTED COMMAND leave a stalled write ambiguous");

                CbiFailWriteData = 2;
                RdcuMsExecute(Inst, &Req);
                CHECK((Req.Proof.Flags & (RDCUST_UNCERTAIN | RDCUST_HANDBACK |
                                          RDCUST_TASK_ENDED)) ==
                      (RDCUST_UNCERTAIN | RDCUST_HANDBACK | RDCUST_TASK_ENDED),
                      "CBI reset ends the task but cannot rule out write data");

                CbiBadReset = 2;
                RdcuMsExecute(Inst, &Req);
                CHECK((Req.Proof.Flags & RDCUST_TASK_ENDED) == 0 && CbiResets == 3,
                      "CBI reset timeout leaves no task-end proof");
                CbiFailWriteData = 0;
                RdcuMsExecute(Inst, &Req);
                CHECK(CbiResets == 4 && CbiOp == 0x1D && Req.Status != RDCUMS_S_SUCCESS,
                      "CBI retries the failed reset before issuing another command");
                CbiBadReset = 0;

                CbiFailWriteData = 2;
                FakeLe.PipeCancelStatus = RDCUCL_E_REFUSED;
                RdcuMsExecute(Inst, &Req);
                CHECK(Req.Status == RDCUMS_S_ISOLATED &&
                      (Req.Proof.Flags & (RDCUST_UNCERTAIN | RDCUST_HANDBACK |
                                          RDCUST_TASK_ENDED | RDCUST_REPLAY_SAFE)) == RDCUST_UNCERTAIN &&
                      CbiResets == 4,
                      "timed CBI: failed drain isolates before reset and supplies no handback or task end");
                CbiFailWriteData = 0;
            }
        }
        Detach();
        CHECK(ClFhMemLive == 0 && FakeLe.Violations == 0 && ClFhViolations() == 0,
              "CBI qualifier retires the unit and uses the contract's work context");
    }
}

static ULONG BotTag;
static ULONG BotLength;
static UCHAR BotOp;
static UCHAR BotKey;
static UCHAR BotAsc;
static UCHAR BotAscq;
static int BotFailed;
static int BotMoved;
static int BotCutoff;
static int BotDeferred;
static ULONG BotSenseReads;
static int BotDataPending;
static int BotRemovable;

static void BotTestWait(RDCUCL_HOST *host, PVOID context)
{
    RDCUCL_PIPE *pipe;
    RDCUCL_XFER *x;
    RDCUCL_STATUS status;
    UCHAR *data;
    ULONG got;
    int i;

    (void)host;
    (void)context;
    for (i = 0; i < FAKE_PIPES; i++) {
        pipe = &FakeLe.Pipes[i];
        x = pipe->Head;
        if (!pipe->InUse || x == NULL) {
            continue;
        }
        data = (UCHAR *)x->Buffer;
        got = x->Length;
        status = RDCUCL_OK;
        if (pipe->Address == 0x02 && got == 31 && RdcuClUtGet32(data) == 0x43425355UL) {
            BotTag = RdcuClUtGet32(data + 4);
            BotLength = RdcuClUtGet32(data + 8);
            BotOp = data[15];
            BotDataPending = BotLength != 0;
            if (BotOp == 0x03) {
                BotSenseReads++;
            }
        } else if (BotDataPending) {
            BotDataPending = 0;
            if (BotFailed && (BotOp == 0x28 || BotOp == 0x2A)) {
                got = BotMoved ? got : 0;
                status = BotFailed == 2 ? RDCUCL_E_IO : RDCUCL_E_STALL;
            } else if (pipe->Address == 0x81) {
                memset(data, 0, got);
                if (BotOp == 0x12 && got >= 36) {
                    data[1] = (UCHAR)(BotRemovable ? 0x80 : 0);
                    data[4] = 31;
                } else if (BotOp == 0x25 && got >= 8) {
                    data[3] = 31;
                    data[6] = 2;
                } else if (BotOp == 0x5A && got >= 8) {
                    data[1] = 6;
                } else if (BotOp == 0x03 && got >= 18) {
                    SenseOf(data, BotKey, BotAsc, BotAscq);
                    if (BotDeferred) {
                        data[0] = 0x71;
                    }
                }
            }
        } else if (pipe->Address == 0x81 && got == 13) {
            memset(data, 0, got);
            RdcuClUtPut32(data, 0x53425355UL);
            RdcuClUtPut32(data + 4, BotTag);
            if (BotFailed && (BotOp == 0x28 || BotOp == 0x2A)) {
                RdcuClUtPut32(data + 8, BotLength);
                data[12] = 1;
                BotFailed = 0;
                if (BotCutoff) {
                    ClFhAdvance(21501UL);
                }
            }
        }
        CHECK(FakeLeComplete(pipe, status, got), "BOT model completes submitted transfer");
    }
}

static int BotLaunchLocks;

static void BotStallBeforeLaunch(void)
{
    if (--BotLaunchLocks == 0) {
        ClFhBeforeLock = NULL;
        ClFhAdvance(26000UL);
    }
}

static void TestBotTimedSense(void)
{
    static const UCHAR cfg[] = {
        9, 2, 32, 0, 1, 1, 0, 0x80, 50,
        9, 4, 0, 0, 2, 8, 6, 0x50, 0,
        7, 5, 0x81, 2, 64, 0, 0,
        7, 5, 0x02, 2, 64, 0, 0
    };
    RDCUMS_UNIT_INFO info;
    ULONG proof;
    ULONG reads;
    int i;
    int last = 10;

#ifdef RDCU_IOS_PERF
    last = 12;
#endif
    for (i = 0; i <= last; i++) {
        Start(1);
        FakeLe.Config = cfg;
        FakeLe.ConfigLength = sizeof(cfg);
        Host.WaitHook = BotTestWait;
        BotFailed = 0;
        BotRemovable = i >= 3 && i < 9;
        ClFhEnter(&Host, CLFH_ENT_ATTACH);
        CHECK(RdcuMsClass.Attach(&Host, FakeLeDev(), 0, &Inst) == RDCUCL_OK,
              "native BOT attach");
        ClFhLeave(&Host, CLFH_ENT_ATTACH);
        ClFhSetContext(CLFH_CTX_WORK);
        CHECK(NArrived == 1 && Arrived[0] != NULL, "BOT disk is available");
        if (Inst == NULL || NArrived != 1) {
            Detach();
            return;
        }
        memset(&Req, 0, sizeof(Req));
        Req.Unit = Arrived[0];
        Req.CdbLength = 10;
        Read10(Req.Cdb, 0, 1);
        Req.Cdb[0] = (UCHAR)(i == 0 ? 0x28 : 0x2A);
        Req.Direction = (UCHAR)(i == 0 ? RDCUMS_DIR_IN : RDCUMS_DIR_OUT);
        Req.SenseRoom = sizeof(SenseBuf);
        Req.Sense = SenseBuf;
        Req.Data = Big;
        Req.DataLength = 512;
        Req.Flags = RDCUMS_RQ_TIMED;
        if (i >= 9) {
            RdcuMsUnitInfo(Req.Unit, &info);
            Req.Flags |= RDCUMS_RQ_STAMPED;
            Req.Stamp = info.MediumGen;
        }
        Req.Timing.AcceptedMs = RdcuClClockMs();
        Req.Timing.ActiveMs = 20000UL;
        Req.Timing.DeadlineMs = Req.Timing.AcceptedMs + 40000UL;
#ifdef RDCU_IOS_PERF
        if (i >= 11) {
#ifdef RDCUMS_PERF_PROBE
            /* the switch off: a request the snapshots do not track */
            Req.TraceDisk = 0;
            Req.TraceUrbs = 0;
            RdcuMsPerfProbe = 0;
            PerfEngine = PerfSplit = 0;
            RdcuMsExecute(Inst, &Req);
            CHECK(RdcuMsPerfProbe == 0 && PerfEngine == 0 && PerfSplit == 0 && Req.TraceUrbs == 0,
                  "perf BOT off: no route set up, nothing merged or sampled");
#endif
            Req.TraceDisk = 2;
            PerfEngine = PerfSplit = 0;
            Req.TraceEngineDone = 123;
            Req.SenseRoom = 0;
            RdcuMsExecute(Inst, &Req);
            CHECK(Req.TraceEngineDone == 0, "perf BOT: local answer clears the previous attempt's timestamp");
            Req.SenseRoom = sizeof(SenseBuf);
            PerfRefuse = i == 11 ? 1 : 2;
            RdcuMsExecute(Inst, &Req);
            PerfRefuse = 0;
            CHECK(Req.Status == RDCUMS_S_NO_DEVICE && Req.TraceUrbs == 0,
                  "perf BOT: no data URB was submitted");
#ifdef RDCUMS_PERF_PROBE
            CHECK(RdcuMsPerfProbe != 0, "perf BOT on: the tracked request sets up its route");
#endif
            if (i == 11) {
                CHECK(Req.TraceEngineDone == 0 && PerfEngine == 0 && PerfSplit == 0,
                      "perf BOT: refusal before the first URB leaves engine and split empty");
            } else {
                CHECK(Req.TraceEngineDone != 0 && PerfEngine == 1 && PerfSplit == 1,
                      "perf BOT: a protocol URB establishes the engine boundary");
            }
            Detach();
            continue;
        }
#endif
        if (i == 10) {
            Req.Timing.DeadlineMs = Req.Timing.AcceptedMs + 50000UL;
            /* For this stamped write, reset and medium checks precede
               the command admission lock. */
            BotLaunchLocks = 3;
            ClFhBeforeLock = BotStallBeforeLaunch;
            RdcuMsExecute(Inst, &Req);
            ClFhBeforeLock = NULL;
            CHECK(Req.Status == RDCUMS_S_SUCCESS && Req.Transferred == 512 &&
                  Req.Proof.DispatchMs == Req.Timing.AcceptedMs + 26000UL &&
                  Req.Proof.ActiveMs == 6000UL,
                  "timed BOT: launch samples after a worker stall and keeps the IOP deadline");
            Detach();
            CHECK(ClFhMemLive == 0 && FakeLe.Violations == 0 && ClFhViolations() == 0,
                  "timed BOT: delayed launch retires cleanly");
            continue;
        }
        BotFailed = i == 8 ? 2 : 1;
        if (i == 8) {
            FakeLe.PipeCancelStatus = RDCUCL_E_REFUSED;
        }
        BotMoved = i == 4;
        BotCutoff = i == 3;
        BotDeferred = i == 6;
        BotKey = (UCHAR)(i == 2 ? 2 : i == 5 ? 7 : i == 9 ? 0x0B : 6);
        BotAsc = (UCHAR)(i == 2 ? 4 : i == 5 ? 0x27 : i == 7 ? 0x28 : i == 9 ? 0 : 0x29);
        BotAscq = (UCHAR)(i == 2 ? 1 : 0);
        reads = BotSenseReads;
        RdcuMsExecute(Inst, &Req);
        proof = Req.Proof.Flags;
        if (i == 8) {
            CHECK(Req.Status == RDCUMS_S_ISOLATED && BotSenseReads == reads &&
                  (proof & (RDCUST_UNCERTAIN | RDCUST_HANDBACK |
                            RDCUST_TASK_ENDED | RDCUST_REPLAY_SAFE)) == RDCUST_UNCERTAIN,
                  "timed BOT: failed drain isolates without replay, task end or handback");
            Detach();
            CHECK(ClFhMemLive == 0 && FakeLe.Violations == 0 && ClFhViolations() == 0,
                  "timed BOT: isolated work retires after the transfer has returned");
            continue;
        }
        CHECK((Req.Status & 0x3F) == RDCUMS_S_ERROR && Req.ScsiStatus == 2 &&
              Req.Transferred == 0, "timed BOT preserves the original CHECK CONDITION");
        CHECK((proof & (RDCUST_DISPATCHED | RDCUST_HANDBACK | RDCUST_TASK_ENDED)) ==
              (RDCUST_DISPATCHED | RDCUST_HANDBACK | RDCUST_TASK_ENDED),
              "timed BOT preserves failed task evidence through auto-sense");
        CHECK(((proof & RDCUST_NEVER_STARTED) != 0) == (i < 3),
              "timed BOT proves no start only with trusted pre-execution sense and no data");
        CHECK(BotSenseReads == reads + (i == 3 ? 0UL : 1UL) &&
              ((Req.Status & RDCUMS_S_SENSE_VALID) != 0) == (i != 3),
              "timed BOT does not renew the budget to fetch sense");
        if (i == 9) {
            CHECK((proof & (RDCUST_PROGRESS | RDCUST_UNCERTAIN | RDCUST_REPLAY_SAFE)) == 0,
                  "timed BOT: clean ABORTED COMMAND with zero data does not make a write replay-safe");
        }
        if (i < 3) {
            ClFhAdvance(100UL);
            RdcuMsExecute(Inst, &Req);
            CHECK(Req.Status == RDCUMS_S_SUCCESS && Req.Transferred == 512,
                  "timed BOT read or write can be retried after a pre-execution rejection");
        }
        Detach();
        CHECK(ClFhMemLive == 0 && FakeLe.Violations == 0 && ClFhViolations() == 0,
              "timed BOT retires the device and uses the contract's work context");
    }
}

static void TestRefused(void)
{
    Start(9);
    CHECK(Attach() == RDCUCL_E_PARAM && NSeen == 0, "nine units refused, nothing sent");
    Finish(0, __LINE__);
    Start(1);
    Xp.Command = NULL;
    CHECK(Attach() == RDCUCL_E_PARAM, "no command refused");
    Finish(0, __LINE__);
    Start(1);
    Xp.MaxXfer = 0;
    CHECK(Attach() == RDCUCL_E_PARAM, "a largest command of 0 refused");
    Finish(0, __LINE__);
    Start(8);
    CHECK(Attach() == RDCUCL_OK && NArrived == 8, "eight units taken");
    Finish(0, __LINE__);
    Start(0);
    CHECK(Attach() == RDCUCL_OK && Inst != NULL && NArrived == 0 && NSeen == 0, "no unit: attached with none, nothing sent");
    Finish(0, __LINE__);
}

static void TestAttach(void)
{
    RDCUMS_UNIT_INFO a;
    RDCUMS_UNIT_INFO b;
    int i;
    int ok;

    Start(2);
    Units[1].Type = 0x05;                       /* a CD drive, no medium */
    Units[1].Medium = 0;
    CHECK(Attach() == RDCUCL_OK && Inst != NULL, "the attach over the transport");
    CHECK(NArrived == 2 && NLeft == 0, "two units arrived");
    if (NArrived != 2) {
        Finish(0, __LINE__);
        return;
    }
    RdcuMsUnitInfo(Arrived[0], &a);
    RdcuMsUnitInfo(Arrived[1], &b);
    CHECK(a.Number == 0 && b.Number == 1, "each unit's number its place");
    CHECK(a.Protocol == 0x62 && a.MaxXfer == 0x100000 && a.Inst == Inst && a.Host == &Host,
          "the protocol 62h, the largest command the transport's");
    CHECK(a.Reader == 1 && b.Reader == 1, "a device of two units: readers");
    CHECK(a.Type == 0 && a.MediumReady == 1 && a.BlockSize == 512 && a.LastLba == 0x3FFF && a.WriteProtect == 0,
          "the disk's medium read through the transport");
    CHECK(b.Type == 5 && b.MediumReady == 0, "the CD unit with no medium");
    ok = 1;
    for (i = 0; i < NSeen; i++) {
        if (Seen[i].Unit > 1 || Seen[i].TimeoutMs != 20000) {
            ok = 0;
        }
    }
    CHECK(ok, "every command to the units' places, the core's own bound 20 s");
    CHECK(Seen[0].Unit == 0 && Seen[0].Op == 0x12 && Seen[0].CdbLength == 6 && Seen[0].Length == 36 &&
          Seen[0].Direction == RDCUMS_DIR_IN, "the first unit's INQUIRY, six bytes, not padded");
    CHECK(SeenOp(0x12) == 2 && SeenOp(0x25) == 1 && SeenOp(0x5A) == 1 && SeenOp(0x00) == 2,
          "INQUIRY of each, TEST UNIT READY of each, the disk's protection and capacity");
    CHECK(SeenOp(0x03) == 0, "no REQUEST SENSE: the sense came with the status");
    for (i = 0; i < NSeen; i++) {
        if (Seen[i].Op == 0x00) {
            CHECK(Seen[i].Direction == RDCUMS_DIR_NONE && Seen[i].Length == 0 && Seen[i].DataNull,
                  "a command with no data given no address");
            break;
        }
    }
    CHECK(strstr(ClFhLogLast, "over the host's engine, 2 unit(s), 1024 KB per command") != NULL,
          "the core's line in the log");
    Finish(0, __LINE__);
    CHECK(NLeft == 2, "the detach tells each unit it leaves");
}

static void TestTransferLimit(void)
{
    static const ULONG sizes[] = { 65536, 524288, 2097152 };
    UCHAR cdb[10];
    ULONG i, bytes;
    int base;

    for (i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
        Start(1);
        bytes = sizes[i];
        Xp.MaxXfer = bytes;
        CHECK(Attach() == RDCUCL_OK && NArrived == 1, "UAS attaches at its negotiated size");
        if (NArrived == 1) {
            base = NSeen;
            Read10(cdb, 16, (USHORT)(bytes / 512 + 1));
            Run(Arrived[0], cdb, 10, RDCUMS_DIR_IN, Big, bytes + 512);
            CHECK(Req.Status == RDCUMS_S_SUCCESS && Req.Transferred == bytes + 512 &&
                  NSeen - base == 2 && Seen[base].Length == bytes && Seen[base + 1].Length == 512,
                  "UAS splits only after the negotiated size");
        }
        Finish(0, __LINE__);
    }
}

static void TestTimedSplit(int firstProgress)
{
    Start(1);
    SplitFirstProgress = firstProgress;
    Xp.MaxXfer = 65536;
    CHECK(Attach() == RDCUCL_OK && NArrived == 1, "timed split: attached");
    if (NArrived == 1) {
        memset(&Req, 0, sizeof(Req));
        Req.Unit = Arrived[0];
        Read10(Req.Cdb, 0, 129);
        Req.Cdb[0] = 0x2A;
        Req.CdbLength = 10;
        Req.Direction = RDCUMS_DIR_OUT;
        Req.Data = Big;
        Req.DataLength = 65536UL + 512;
        Req.Sense = SenseBuf;
        Req.SenseRoom = sizeof(SenseBuf);
        Req.Flags = RDCUMS_RQ_TIMED;
        Req.Timing.AcceptedMs = RdcuClClockMs();
        Req.Timing.ActiveMs = 20000UL;
        Req.Timing.DeadlineMs = Req.Timing.AcceptedMs + 40000UL;
        TimedSplit = 1;
        RdcuMsExecute(Inst, &Req);
        TimedSplit = 0;
        CHECK((Req.Status & 0x3F) == RDCUMS_S_ERROR && Req.Transferred == 65536 &&
              (Req.Proof.Flags & (RDCUST_UNCERTAIN | RDCUST_PROGRESS |
                                  RDCUST_NEVER_STARTED | RDCUST_HANDBACK)) ==
                    (RDCUST_UNCERTAIN | RDCUST_HANDBACK |
                     (firstProgress ? RDCUST_PROGRESS : 0UL)),
              "timed split: sense cannot add or erase write progress or uncertainty");
    }
    Finish(0, __LINE__);
}

static void TestReadWrite(void)
{
    UCHAR cdb[10];
    ULONG i;
    int ok;
    int base;

    Start(1);
    CHECK(Attach() == RDCUCL_OK && NArrived == 1, "one unit");
    if (NArrived != 1) {
        Finish(0, __LINE__);
        return;
    }
    base = NSeen;
    Read10(cdb, 16, 256);
    memset(Big, 0, sizeof(Big));
    Run(Arrived[0], cdb, 10, RDCUMS_DIR_IN, Big, 0x20000);
    CHECK(Req.Status == RDCUMS_S_SUCCESS && Req.Transferred == 0x20000, "a read of 128 KB");
    CHECK(NSeen - base == 1 && Seen[base].Length == 0x20000 && Seen[base].Op == 0x28,
          "UAS reads above 64 KiB in one command");
    ok = 1;
    for (i = 0; i < 0x20000; i++) {
        if (Big[i] != Pattern(0, 16 * 512 + i)) {
            ok = 0;
            break;
        }
    }
    CHECK(ok, "the data where it belongs");
    memset(cdb, 0, sizeof(cdb));
    cdb[0] = 0x2A;
    cdb[8] = 4;
    for (i = 0; i < 2048; i++) {
        Big[i] = (UCHAR)(i * 3);
    }
    WrittenLen = 0;
    NWrites = 0;
    Run(Arrived[0], cdb, 10, RDCUMS_DIR_OUT, Big, 2048);
    CHECK(Req.Status == RDCUMS_S_SUCCESS && WrittenLen == 2048 && Written[5] == 15 &&
          Seen[NSeen - 1].Direction == RDCUMS_DIR_OUT && !Seen[NSeen - 1].DataNull, "a write, its direction out");
    /* A 128 KiB write fits in one UAS command. */
    memset(cdb, 0, sizeof(cdb));
    cdb[0] = 0x2A;
    cdb[5] = 40;
    cdb[8] = 0;
    cdb[7] = 1;                                 /* 256 blocks of 512 */
    for (i = 0; i < 0x20000; i++) {
        Big[i] = Pattern(1, i);
    }
    WrittenLen = 0;
    NWrites = 0;
    base = NSeen;
    Run(Arrived[0], cdb, 10, RDCUMS_DIR_OUT, Big, 0x20000);
    CHECK(Req.Status == RDCUMS_S_SUCCESS && Req.Transferred == 0x20000 && WrittenLen == 0x20000,
          "a write of 128 KB, every byte moved");
    CHECK(NSeen - base == 1 && NWrites == 1 && Seen[base].Op == 0x2A &&
          Seen[base].Length == 0x20000 && Seen[base].Direction == RDCUMS_DIR_OUT,
          "UAS writes above 64 KiB in one command");
    CHECK(WriteLba[0] == 40, "the write starts at the requested block");
    ok = 1;
    for (i = 0; i < 0x20000; i++) {
        if (Written[i] != Pattern(1, i)) {
            ok = 0;
            break;
        }
    }
    CHECK(ok, "each write's data from where it belongs");
    /* the request's own bound */
    Read10(cdb, 0, 1);
    memset(&Req, 0, sizeof(Req));
    Req.Unit = Arrived[0];
    memcpy(Req.Cdb, cdb, 10);
    Req.CdbLength = 10;
    Req.Direction = RDCUMS_DIR_IN;
    Req.SenseRoom = 18;
    Req.Sense = SenseBuf;
    Req.Data = Big;
    Req.DataLength = 512;
    Req.TimeoutMs = 5000;
    RdcuMsExecute(Inst, &Req);
    CHECK(Req.Status == RDCUMS_S_SUCCESS && Seen[NSeen - 1].TimeoutMs == 5000, "the request's own bound given");
    Finish(0, __LINE__);
}

/* Before the scoped request fields exist, run these through the default
   bound to record the active-budget discrepancy on the original core. */
static void TestScopedActiveCaps(void)
{
    static const UCHAR cdb[10] = {0x35};
    static const ULONG caps[] = {20000UL, 55000UL, 60000UL};
    unsigned int i;
    int before;

    Start(1);
    CHECK(Attach() == RDCUCL_OK && NArrived == 1, "scoped caps: attach");
    if (NArrived != 1) {
        Finish(0, __LINE__);
        return;
    }
    for (i = 0; i < sizeof(caps) / sizeof(caps[0]); i++) {
        memset(&Req, 0, sizeof(Req));
        Req.Unit = Arrived[0];
        memcpy(Req.Cdb, cdb, sizeof(cdb));
        Req.CdbLength = 10;
        Req.Direction = RDCUMS_DIR_NONE;
        Req.Sense = SenseBuf;
        Req.SenseRoom = sizeof(SenseBuf);
#if defined(RDCUMS_RQ_TIMED)
        Req.Flags = RDCUMS_RQ_TIMED;
        Req.Timing.AcceptedMs = RdcuClClockMs();
        Req.Timing.DeadlineMs = Req.Timing.AcceptedMs + caps[i] + 20000UL;
        Req.Timing.ActiveMs = caps[i];
#endif
        before = NSeen;
        RdcuMsExecute(Inst, &Req);
        CHECK(NSeen == before + 1 && Seen[before].TimeoutMs == caps[i],
              "scoped caps: transport receives exact active milliseconds");
        printf("scoped cap: requested %lu ms, transport saw %lu ms\n",
               caps[i], NSeen == before + 1 ? Seen[before].TimeoutMs : 0UL);
    }
    Run(Arrived[0], cdb, sizeof(cdb), RDCUMS_DIR_NONE, NULL, 0);
    CHECK(Seen[NSeen - 1].TimeoutMs == 20000UL,
          "scoped caps: next untimed request uses its original cap");
    Finish(0, __LINE__);
}

static void TestAnswers(void)
{
    UCHAR cdb[16];
    RDCUMS_UNIT_INFO info;
    ULONG gen;
    int rs;

    Start(2);
    CHECK(Attach() == RDCUCL_OK && NArrived == 2, "two units");
    if (NArrived != 2) {
        Finish(0, __LINE__);
        return;
    }
    /* CHECK CONDITION with sense, the autosense bit set: the sense kept,
       no REQUEST SENSE sent */
    rs = SeenOp(0x03);
    Read10(cdb, 0, 1);
    Arm(0x28, 0x84, 0x02, 0x03, 0x11, 18, 0);
    Run(Arrived[0], cdb, 10, RDCUMS_DIR_IN, Big, 512);
    CHECK(Req.Status == (RDCUMS_S_ERROR | RDCUMS_S_SENSE_VALID) && Req.ScsiStatus == 0x02 && Req.SenseLength == 18 &&
          SenseBuf[2] == 0x03 && SenseBuf[12] == 0x11, "CHECK CONDITION with sense: the sense given");
    CHECK(SeenOp(0x03) == rs, "no REQUEST SENSE sent for it");
    /* with a frozen-queue bit as well, on the second unit */
    Arm(0x28, 0xC4, 0x02, 0x04, 0x44, 18, 0);
    Run(Arrived[1], cdb, 10, RDCUMS_DIR_IN, Big, 512);
    CHECK(Req.Status == (RDCUMS_S_ERROR | RDCUMS_S_SENSE_VALID) && SenseBuf[2] == 0x04 && SenseBuf[12] == 0x44 &&
          SeenOp(0x03) == rs, "CHECK CONDITION on the second unit, its flags taken off, its sense kept for it");
    /* more than 18 bytes said: 18 kept */
    Arm(0x28, 0x04, 0x02, 0x03, 0x12, 60, 0);
    Run(Arrived[0], cdb, 10, RDCUMS_DIR_IN, Big, 512);
    CHECK(Req.Status == (RDCUMS_S_ERROR | RDCUMS_S_SENSE_VALID) && SenseBuf[12] == 0x12 && SeenOp(0x03) == rs,
          "more than 18 bytes of sense: 18 kept");
    /* no sense given: REQUEST SENSE through the transport */
    NoSenseKey = 0x04;
    Arm(0x28, 0x04, 0x02, 0, 0, 0, 0);
    Run(Arrived[0], cdb, 10, RDCUMS_DIR_IN, Big, 512);
    CHECK(SeenOp(0x03) == rs + 1 && Seen[NSeen - 1].Op == 0x03 && Seen[NSeen - 1].Unit == 0 &&
          Req.Status == (RDCUMS_S_ERROR | RDCUMS_S_SENSE_VALID) && SenseBuf[2] == 0x04,
          "CHECK CONDITION with no sense: REQUEST SENSE sent through the transport");
    /* a sense kept from one command is not given for a later one */
    Arm(0x28, 0x84, 0x02, 0x03, 0x11, 18, 0);
    Run(Arrived[0], cdb, 10, RDCUMS_DIR_IN, Big, 512);
    rs = SeenOp(0x03);
    memset(cdb, 0, sizeof(cdb));
    cdb[0] = 0x35;                              /* a SYNCHRONIZE CACHE, failed with no sense */
    Arm(0x35, 0x04, 0x02, 0, 0, 0, 0);
    NoSenseKey = 0x02;
    Run(Arrived[0], cdb, 10, RDCUMS_DIR_NONE, NULL, 0);
    CHECK(SeenOp(0x03) == rs + 1, "a sense kept from an earlier command not taken for a later one");
    NoSenseKey = 0;
    /* a medium change counted */
    RdcuMsUnitInfo(Arrived[0], &info);
    gen = info.MediumGen;
    Units[0].Attention = 1;
    Read10(cdb, 0, 1);
    Run(Arrived[0], cdb, 10, RDCUMS_DIR_IN, Big, 512);
    RdcuMsUnitInfo(Arrived[0], &info);
    CHECK(Req.Status == (RDCUMS_S_ERROR | RDCUMS_S_SENSE_VALID) && SenseBuf[2] == 0x06 && info.MediumGen == gen + 1,
          "a medium change (06h/28h) counted");
    /* GOOD with fewer bytes: a pass-through short, a read an error */
    memset(cdb, 0, sizeof(cdb));
    cdb[0] = 0x4A;                              /* a command the unit passes through */
    Arm(0x4A, RDCUMS_XS_OVERRUN, 0, 0, 0, 0, 8);
    Run(Arrived[0], cdb, 10, RDCUMS_DIR_IN, Big, 64);
    CHECK(Req.Status == RDCUMS_S_SUCCESS && Req.Transferred == 8 && Seen[NSeen - 1].CdbLength == 10,
          "GOOD with fewer bytes moved: a pass-through answered short");
    Read10(cdb, 0, 1);
    Arm(0x28, RDCUMS_XS_OVERRUN, 0, 0, 0, 0, 100);
    Run(Arrived[0], cdb, 10, RDCUMS_DIR_IN, Big, 512);
    CHECK(Req.Status == RDCUMS_S_ERROR && Req.Transferred == 100, "a read short: an error, the bytes moved told");
    /* GOOD with more bytes said than asked: no more than asked */
    memset(cdb, 0, sizeof(cdb));
    cdb[0] = 0x4A;
    Arm(0x4A, RDCUMS_S_SUCCESS, 0, 0, 0, 0, 64);
    Run(Arrived[0], cdb, 10, RDCUMS_DIR_IN, Big, 16);
    CHECK(Req.Status == RDCUMS_S_SUCCESS && Req.Transferred == 16, "no more counted moved than asked");
    /* BUSY, TIMEOUT, ERROR with another SCSI status: errors with no sense,
       on a command the unit passes through, whose short answer is no error */
    memset(cdb, 0, sizeof(cdb));
    cdb[0] = 0x4A;
    Arm(0x4A, 0x05, 0x08, 0, 0, 0, 0);
    Run(Arrived[0], cdb, 10, RDCUMS_DIR_IN, Big, 16);
    CHECK(Req.Status == RDCUMS_S_ERROR, "BUSY an error");
    Arm(0x4A, 0x09, 0, 0, 0, 0, 0);
    Run(Arrived[0], cdb, 10, RDCUMS_DIR_IN, Big, 16);
    CHECK(Req.Status == RDCUMS_S_ERROR, "TIMEOUT an error");
    Arm(0x4A, 0x0E, 0, 0, 0, 0, 0);
    Run(Arrived[0], cdb, 10, RDCUMS_DIR_IN, Big, 16);
    CHECK(Req.Status == RDCUMS_S_ERROR, "BUS_RESET an error");
    /* ABORTED, REQUEST_FLUSHED, INVALID_REQUEST, INVALID_LUN: errors, nothing
       moved, no sense asked */
    {
        static const UCHAR others[4] = { 0x02, 0x16, 0x06, 0x22 };
        int k;

        for (k = 0; k < 4; k++) {
            rs = SeenOp(0x03);
            Arm(0x4A, others[k], 0, 0, 0, 0, 0);
            Run(Arrived[0], cdb, 10, RDCUMS_DIR_IN, Big, 16);
            CHECK(Req.Status == RDCUMS_S_ERROR && Req.Transferred == 0 && SeenOp(0x03) == rs,
                  "ABORTED, REQUEST_FLUSHED, INVALID_REQUEST and INVALID_LUN each an error, nothing moved, no sense asked");
        }
    }
    rs = SeenOp(0x03);
    Arm(0x4A, 0x04, 0x18, 0, 0, 0, 0);
    Run(Arrived[0], cdb, 10, RDCUMS_DIR_IN, Big, 16);
    CHECK(Req.Status == RDCUMS_S_ERROR && SeenOp(0x03) == rs, "ERROR with another SCSI status: an error, no sense asked");
    /* a command with a direction and no data: given as none, with no address */
    Arm(0x4A, RDCUMS_S_SUCCESS, 0, 0, 0, 0, 0);
    Run(Arrived[0], cdb, 10, RDCUMS_DIR_IN, Big, 0);
    CHECK(Req.Status == RDCUMS_S_SUCCESS && Seen[NSeen - 1].Direction == RDCUMS_DIR_NONE &&
          Seen[NSeen - 1].Length == 0 && Seen[NSeen - 1].DataNull, "no data: no direction and no address given");
    Read10(cdb, 0, 1);
    /* the device gone: the instance gone, a later request refused */
    Arm(0x28, RDCUMS_S_NO_DEVICE, 0, 0, 0, 0, 0);
    Run(Arrived[0], cdb, 10, RDCUMS_DIR_IN, Big, 512);
    RdcuMsUnitInfo(Arrived[0], &info);
    CHECK(Req.Status == RDCUMS_S_NO_DEVICE && info.Gone == 1, "NO_DEVICE: the instance gone");
    Finish(0, __LINE__);
}

static void Done(RDCUMS_REQ *r)
{
    (void)r;
}

static RDCUMS_XCMD AsyncCmd;
static RDCUMS_XDONE AsyncDone;
static void *AsyncContext;
static int AsyncFinished;

static void XtSubmit(void *context, const RDCUMS_XCMD *cmd, RDCUMS_XDONE done, void *arg)
{
    CHECK(context == &Ctx && AsyncDone == NULL && ClFhContext() == CLFH_CTX_DEFERRED,
          "async core: one deferred submission owns the unit");
    AsyncCmd = *cmd;
    AsyncDone = done;
    AsyncContext = arg;
}

static void XtAsyncAnswer(UCHAR status, UCHAR scsi, ULONG bytes)
{
    RDCUMS_XDONE done = AsyncDone;
    void *context = AsyncContext;

    AsyncDone = NULL;
    AsyncCmd.Status = status;
    AsyncCmd.ScsiStatus = scsi;
    AsyncCmd.Transferred = bytes;
    AsyncCmd.Proof.Flags = RDCUST_HANDBACK | RDCUST_TASK_ENDED;
    done(&AsyncCmd, context);
}

static void XtComplete(RDCUMS_REQ *req)
{
    (void)req;
    AsyncFinished++;
}

static void XtMakeWrite(RDCUMS_UNIT *unit)
{
    RDCUMS_UNIT_INFO info;

    RdcuMsUnitInfo(unit, &info);
    memset(&Req, 0, sizeof(Req));
    Req.Unit = unit;
    Req.Flags = RDCUMS_RQ_TIMED | RDCUMS_RQ_STAMPED | RDCUMS_RQ_ASYNC_DISK;
    Req.Stamp = info.MediumGen;
    Req.Cdb[0] = 0x0A;
    Req.Cdb[4] = 1;
    Req.CdbLength = 6;
    Req.Data = Big;
    Req.DataLength = 512;
    Req.Direction = RDCUMS_DIR_OUT;
    Req.Sense = SenseBuf;
    Req.SenseRoom = sizeof(SenseBuf);
    Req.Timing.ActiveMs = 20000;
    Req.Timing.DeadlineMs = RdcuClClockMs() + 45000UL;
    Req.Complete = XtComplete;
}

static int EarlyAccess, AccessUnlocks, PublishedAccess;

static void XtReadBeforeLock(void)
{
    RDCUMS_UNIT_INFO info;

    void (*afterUnlock)(void) = ClFhAfterUnlock;

    ClFhBeforeLock = NULL;
    ClFhAfterUnlock = NULL;
    ClFhSetContext(CLFH_CTX_WORK);
    RdcuMsUnitInfo(Arrived[0], &info);
    ClFhSetContext(CLFH_CTX_DEFERRED);
    ClFhAfterUnlock = afterUnlock;
    ClFhBeforeLock = XtReadBeforeLock;
    EarlyAccess |= info.Accessed;
}

static void XtReadAfterUnlock(void)
{
    RDCUMS_UNIT_INFO info;

    /* UnitTold unlocks first. Sample after command ownership is released. */
    if (++AccessUnlocks != 2) {
        return;
    }
    ClFhAfterUnlock = NULL;
    ClFhBeforeLock = NULL;
    ClFhSetContext(CLFH_CTX_WORK);
    RdcuMsUnitInfo(Arrived[0], &info);
    ClFhSetContext(CLFH_CTX_DEFERRED);
    PublishedAccess = info.Accessed;
}

static void TestAsyncAccess(void)
{
    RDCUMS_UNIT_INFO info;

    Start(1);
    Xp.Submit = XtSubmit;
    AsyncDone = NULL;
    AsyncFinished = 0;
    CHECK(Attach() == RDCUCL_OK && NArrived == 1, "async access: attach the deferred disk");
    if (NArrived == 1) {
        XtMakeWrite(Arrived[0]);
        ClFhSetContext(CLFH_CTX_DEFERRED);
        CHECK(RdcuMsSubmit(Inst, &Req) == RDCUCL_OK && AsyncDone != NULL,
              "async access: submit a deferred write");
#ifdef RDCU_IOS_PERF
        CHECK(AsyncDone != NULL && AsyncCmd.TracePiece == 1 && AsyncCmd.TraceDisk == 0,
              "async perf: a non-snapshot request keeps its legacy piece flag");
#endif
        if (AsyncDone != NULL) {
            EarlyAccess = AccessUnlocks = PublishedAccess = 0;
            ClFhBeforeLock = XtReadBeforeLock;
            ClFhAfterUnlock = XtReadAfterUnlock;
#ifdef RDCU_IOS_PERF
            /* the switch off: whatever the transport left in its counters
               is not merged into the request */
            AsyncCmd.TraceUrbs = 5;
            Req.TraceUrbs = 0;
#ifdef RDCUMS_PERF_PROBE
            RdcuMsPerfProbe = 0;
#endif
#endif
            XtAsyncAnswer(RDCUMS_S_SUCCESS, 0, 512);
#ifdef RDCU_IOS_PERF
            CHECK(Req.TraceUrbs == 0, "async perf off: nothing merged into an untracked request");
#ifdef RDCUMS_PERF_PROBE
            CHECK(RdcuMsPerfProbe == 0, "async perf off: no merge runs");
#endif
#endif
            ClFhAfterUnlock = NULL;
            ClFhBeforeLock = NULL;
            ClFhSetContext(CLFH_CTX_WORK);
            RdcuMsUnitInfo(Arrived[0], &info);
            CHECK(!EarlyAccess && PublishedAccess && info.Accessed && AsyncFinished == 1,
                  "async access: visible at the final unlock before completion resumes");
        }
        ClFhSetContext(CLFH_CTX_WORK);
    }
    Finish(0, __LINE__);
}

static void TestAsyncLarge(void)
{
    RDCUMS_UNIT_INFO info;

    Start(1);
    Units[0].Bs = 4096;
    Xp.Submit = XtSubmit;
    AsyncDone = NULL;
    AsyncFinished = 0;
    CHECK(Attach() == RDCUCL_OK && NArrived == 1, "large async core: attach a native 4 KiB disk");
    if (NArrived == 1) {
        RdcuMsUnitInfo(Arrived[0], &info);
        CHECK(info.BlockSize == 4096 && info.MaxXfer == 0x100000,
              "large async core: native geometry and engine maximum reach the unit");
        XtMakeWrite(Arrived[0]);
        memset(Req.Cdb, 0, sizeof(Req.Cdb));
        Req.Cdb[0] = 0x8A;
        Req.Cdb[5] = 1;
        Req.Cdb[12] = 1;    /* 256 blocks */
        Req.CdbLength = 16;
        Req.DataLength = 0x100000;
        Req.TimeoutMs = 20000;
        ClFhSetContext(CLFH_CTX_DEFERRED);
        CHECK(RdcuMsSubmit(Inst, &Req) == RDCUCL_OK && AsyncDone != NULL &&
              AsyncCmd.CdbLength == 16 && AsyncCmd.Cdb[0] == 0x8A &&
              AsyncCmd.DataLength == 0x100000 && AsyncCmd.Timing.DeadlineMs == Req.Timing.DeadlineMs &&
              AsyncCmd.TimeoutMs == 20000, "large async core: 1 MiB WRITE(16) preserves the deadline");
        if (AsyncDone != NULL) {
            XtAsyncAnswer(RDCUMS_S_SUCCESS, 0, 0x100000);
        }
        CHECK(AsyncFinished == 1 && Req.Transferred == 0x100000,
              "large async core: full async completion");
        ClFhSetContext(CLFH_CTX_WORK);
        RdcuMsUnitLimitXfer(Arrived[0], 0x10000);
        RdcuMsUnitInfo(Arrived[0], &info);
        CHECK(info.MaxXfer == 0x10000, "large async core: smaller reservation is published");
        ClFhSetContext(CLFH_CTX_DEFERRED);
        CHECK(RdcuMsSubmit(Inst, &Req) == RDCUCL_E_PARAM && AsyncDone == NULL,
              "large async core: the unit reserve stops an oversize submission");
        if (AsyncDone != NULL) {
            XtAsyncAnswer(RDCUMS_S_SUCCESS, 0, 0x100000);
        }
        ClFhSetContext(CLFH_CTX_WORK);
    }
    Finish(0, __LINE__);
}

static void TestAsyncOwner(void)
{
    static const RDCUMS_PRIVATE reserve = { NULL, NULL };
    RDCUMS_REQ flush, secondFlush, other;
    UCHAR flushSense[18];
    int n;

    Start(2);
    Xp.Submit = XtSubmit;
    AsyncDone = NULL;
    AsyncFinished = 0;
    CHECK(Attach() == RDCUCL_OK && NArrived == 2, "async core: attach two units over the test engine");
    if (NArrived != 2) {
        Finish(0, __LINE__);
        return;
    }
    RdcuMsSetPoll(Arrived[1], 1000, RDCUMS_POLL_WORK);
    ClFhAdvance(1001);
    XtMakeWrite(Arrived[0]);
    Req.AsyncPrivate = &reserve;
    Req.Context = &Req;
    other = Req;
    n = NSeen;
    ClFhSetContext(CLFH_CTX_DEFERRED);
    CHECK(RdcuMsSubmit(Inst, &Req) == RDCUCL_OK && AsyncDone != NULL &&
          AsyncCmd.Cdb[0] == 0x2A && AsyncCmd.CdbLength == 10 &&
          AsyncCmd.Cdb[8] == 1 && NSeen == n,
          "async core: WRITE(6) normalized and sent with no worker command");
    CHECK(AsyncCmd.AsyncPrivate == &reserve && AsyncCmd.PrivateContext == &Req &&
          AsyncCmd.SharedData && AsyncCmd.Data == Req.Data,
          "async core: data command carries the private reserve");
    if (AsyncDone == NULL) {
        ClFhSetContext(CLFH_CTX_WORK);
        Work();
        Finish(0, __LINE__);
        return;
    }
    CHECK(RdcuMsSubmit(Inst, &other) == RDCUCL_E_BUSY,
          "async core: a second deferred piece cannot overtake the first");
    memset(&flush, 0, sizeof(flush));
    flush.Unit = Arrived[1];
    flush.Cdb[0] = 0x35;
    flush.CdbLength = 10;
    flush.Sense = flushSense;
    flush.SenseRoom = sizeof(flushSense);
    flush.Complete = XtComplete;
    secondFlush = flush;
    CHECK(RdcuMsSubmit(Inst, &flush) == RDCUCL_OK, "async core: worker command queues while data is active");
    CHECK(RdcuMsSubmit(Inst, &secondFlush) == RDCUCL_OK, "async core: second sibling flush queues");
    ClFhSetContext(CLFH_CTX_WORK);
    Work();
    CHECK(NSeen == n && AsyncFinished == 0, "async core: worker cannot take the queued command");

    ClFhSetContext(CLFH_CTX_DEFERRED);
    XtAsyncAnswer(RDCUMS_S_ERROR, 2, 0);
    CHECK(AsyncDone != NULL && AsyncCmd.Cdb[0] == 3 && AsyncCmd.DataLength == 18 &&
          AsyncFinished == 0, "async core: missing autosense fetches REQUEST SENSE from deferred context");
    CHECK(AsyncCmd.AsyncPrivate == &reserve && AsyncCmd.PrivateContext == &Req &&
          !AsyncCmd.SharedData && AsyncCmd.Data != Req.Data,
          "async core: fallback sense carries the same private reserve");
    if (AsyncDone != NULL) {
        SenseOf((UCHAR *)AsyncCmd.Data, 7, 0x27, 0);
        XtAsyncAnswer(RDCUMS_S_SUCCESS, 0, 18);
    }
    CHECK(AsyncFinished == 1 && Req.Status == (RDCUMS_S_ERROR | RDCUMS_S_SENSE_VALID) &&
          Req.Sense[12] == 0x27 && (Req.Proof.Flags & RDCUST_HANDBACK) != 0,
          "async core: sense fetch returns the data command's failure and handback");
    CHECK(RdcuMsSubmit(Inst, &other) == RDCUCL_E_BUSY && AsyncDone == NULL,
          "async core: a ready piece cannot reclaim the gate before the waiting worker");
    if (AsyncDone != NULL) {
        XtAsyncAnswer(RDCUMS_S_SUCCESS, 0, 512);
    }
    ClFhSetContext(CLFH_CTX_WORK);
    Work();
    CHECK(AsyncFinished == 2 && NSeen == n + 2 && Seen[n].Cdb[0] == 0x35 &&
          Seen[n].Unit == 1 && Seen[n + 1].Cdb[0] == 0x00 && Seen[n + 1].Unit == 1,
          "async core: one sibling flush and a due media poll run in the reserved turn");
    ClFhSetContext(CLFH_CTX_DEFERRED);
    CHECK(RdcuMsSubmit(Inst, &other) == RDCUCL_OK && AsyncDone != NULL,
          "async core: the next piece can use the gate after the bounded worker pass");
    if (AsyncDone != NULL) {
        ClFhSetContext(CLFH_CTX_WORK);
        Work();
        ClFhSetContext(CLFH_CTX_DEFERRED);
        XtAsyncAnswer(RDCUMS_S_SUCCESS, 0, 512);
    }
    ClFhAdvance(29);
    CHECK(RdcuMsSubmit(Inst, &other) == RDCUCL_E_BUSY,
          "async core: a queued sibling retains its reservation for 30 ms");
    ClFhAdvance(1);
    CHECK(AsyncDone == NULL && RdcuMsSubmit(Inst, &other) == RDCUCL_OK && AsyncDone != NULL,
          "async core: unclaimed worker reservation expires");
    if (AsyncDone != NULL) {
        XtAsyncAnswer(RDCUMS_S_SUCCESS, 0, 512);
    }
    ClFhSetContext(CLFH_CTX_WORK);
    Work();
    CHECK(AsyncFinished == 5 && NSeen == n + 3 && Seen[n + 2].Cdb[0] == 0x35,
          "async core: the remaining sibling flush still runs");
    Arm(0x35, 0x84, 0x02, 0x07, 0x27, 18, 0);
    CHECK(RdcuMsFlush(Arrived[0]) == RDCUCL_E_IO && !Force.Armed,
          "write protection fails the flush after an asynchronous write");
    Finish(0, __LINE__);
}

static void XtDuringSecondProbe(const RDCUMS_XCMD *cmd)
{
    RDCUMS_UNIT_INFO info;

    if (cmd->Unit != 1 || cmd->Cdb[0] != 0x12) {
        return;
    }
    CommandHook = NULL;
    CHECK(NArrived == 1 && Inst == NULL, "attach gate: LUN 0 is public before LUN 1 completes probing");
    if (NArrived != 1) {
        return;
    }
    ClFhAdvance(100);
    RdcuMsUnitInfo(Arrived[0], &info);
    XtMakeWrite(Arrived[0]);
    ClFhSetContext(CLFH_CTX_DEFERRED);
    CHECK(RdcuMsSubmit(info.Inst, &Req) == RDCUCL_E_BUSY && AsyncDone == NULL,
          "attach gate: a deferred write cannot share active LUN 1 probe state");
    if (AsyncDone != NULL) {
        XtAsyncAnswer(RDCUMS_S_SUCCESS, 0, 512);
    }
    ClFhSetContext(CLFH_CTX_WORK);
}

static void TestAsyncAttach(void)
{
    RDCUMS_UNIT_INFO info;

    Start(2);
    Xp.Submit = XtSubmit;
    AsyncDone = NULL;
    AsyncFinished = 0;
    CommandHook = XtDuringSecondProbe;
    CHECK(Attach() == RDCUCL_OK && NArrived == 2 && CommandHook == NULL,
          "attach gate: both units published after the delayed second probe");
    if (NArrived == 2) {
        RdcuMsUnitInfo(Arrived[1], &info);
        CHECK(info.BlockSize == 512 && info.MediumReady, "attach gate: second unit's probe result is intact");
        XtMakeWrite(Arrived[0]);
        ClFhSetContext(CLFH_CTX_DEFERRED);
        CHECK(RdcuMsSubmit(Inst, &Req) == RDCUCL_OK && AsyncDone != NULL,
              "attach gate: deferred admission opens after all probes");
        if (AsyncDone != NULL) {
            XtAsyncAnswer(RDCUMS_S_RESOURCE, 0, 0);
        }
        CHECK(AsyncFinished == 1 && Req.Status == RDCUMS_S_RESOURCE,
              "async core: the bridge resource status reaches the side");
    }
    ClFhSetContext(CLFH_CTX_WORK);
    Finish(0, __LINE__);
}

static void TestCacheFlush(void)
{
    static const UCHAR unmap[10] = { 0x42, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    static const UCHAR writeBuffer[10] = { 0x3B, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    UCHAR write10[10];
    UCHAR data[512] = { 0 };
    static const UCHAR sync10[10] = { 0x35, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    int base;
    RDCUCL_STATUS status;

    Start(2);
    CHECK(Attach() == RDCUCL_OK && NArrived == 2, "two units for the cache flush");
    if (NArrived != 2) {
        Finish(0, __LINE__);
        return;
    }
    base = NSeen;
    status = RdcuMsFlush(Arrived[1]);
    CHECK(status == RDCUCL_OK && NSeen == base + 1 && Seen[base].Unit == 1 &&
          Seen[base].CdbLength == 10 && memcmp(Seen[base].Cdb, sync10, sizeof(sync10)) == 0 &&
          Seen[base].Direction == RDCUMS_DIR_NONE && Seen[base].Length == 0 &&
          Seen[base].TimeoutMs == 20000, "flush sends one bounded SYNCHRONIZE CACHE(10) for the entire LUN");

    base = NSeen;
    Arm(0x35, 0x84, 0x02, 0x05, 0x20, 18, 0);
    status = RdcuMsFlush(Arrived[1]);
    CHECK(status == RDCUCL_OK && !Force.Armed && NSeen == base + 1,
          "an unsupported SYNCHRONIZE CACHE is treated as success");

    base = NSeen;
    Arm(0x35, 0x84, 0x02, 0x07, 0x27, 18, 0);
    Force.Sense[13] = 0x01;
    status = RdcuMsFlush(Arrived[1]);
    CHECK(status == RDCUCL_OK && !Force.Armed && NSeen == base + 1 &&
          strstr(ClFhLogLast, "SYNCHRONIZE CACHE refused (7/2701): write-protected, nothing to flush") != NULL,
          "a hardware write-protected medium has nothing to flush");

    Arm(0x35, 0x84, 0x02, 0x07, 0x27, 18, 0);
    CHECK(RdcuMsFlush(Arrived[1]) == RDCUCL_OK && !Force.Armed,
          "a clean write-protected unit has nothing to flush");
    Arm(0x35, 0x84, 0x02, 0x07, 0x27, 18, 0);
    Force.Sense[13] = 0x02;
    CHECK(RdcuMsFlush(Arrived[1]) == RDCUCL_OK && !Force.Armed,
          "a clean software write-protected unit has nothing to flush");
    Arm(0x35, 0x84, 0x02, 0x07, 0x27, 18, 0);
    Force.Sense[13] = 0x07;
    CHECK(RdcuMsFlush(Arrived[1]) == RDCUCL_E_IO && !Force.Armed,
          "space allocation failed write protect fails the flush");

    Read10(write10, 0, 1);
    write10[0] = 0x2A;
    Arm(0x2A, 0x84, 0x02, 0x07, 0x27, 18, 0);
    Run(Arrived[1], write10, sizeof(write10), RDCUMS_DIR_OUT, data, sizeof(data));
    CHECK(Req.ScsiStatus == 0x02 && (Req.Status & RDCUMS_S_SENSE_VALID) != 0 &&
          SenseBuf[2] == 0x07 && SenseBuf[12] == 0x27 && !Force.Armed,
          "the device refused the write with DATA PROTECT");
    Arm(0x35, 0x84, 0x02, 0x07, 0x27, 18, 0);
    CHECK(RdcuMsFlush(Arrived[1]) == RDCUCL_OK && !Force.Armed,
          "a refused write leaves nothing to flush");

    Run(Arrived[1], write10, sizeof(write10), RDCUMS_DIR_OUT, data, sizeof(data));
    CHECK(Req.Status == RDCUMS_S_SUCCESS, "WRITE(10) completed");
    Arm(0x35, 0x84, 0x02, 0x07, 0x27, 18, 0);
    CHECK(RdcuMsFlush(Arrived[0]) == RDCUCL_OK && !Force.Armed,
          "a write does not dirty a sibling unit");
    Arm(0x35, 0x84, 0x02, 0x07, 0x27, 18, 0);
    CHECK(RdcuMsFlush(Arrived[1]) == RDCUCL_E_IO && !Force.Armed,
          "write protection fails the flush after a successful WRITE(10)");
    CHECK(RdcuMsFlush(Arrived[1]) == RDCUCL_OK, "the next flush completes successfully");
    Arm(0x35, 0x84, 0x02, 0x07, 0x27, 18, 0);
    CHECK(RdcuMsFlush(Arrived[1]) == RDCUCL_OK && !Force.Armed,
          "a successful flush clears the earlier write");

    Arm(0x3B, RDCUMS_S_SUCCESS, 0, 0, 0, 0, 0);
    Run(Arrived[1], writeBuffer, sizeof(writeBuffer), RDCUMS_DIR_NONE, NULL, 0);
    CHECK(Req.Status == RDCUMS_S_SUCCESS && !Force.Armed, "WRITE BUFFER completed");
    Arm(0x35, 0x84, 0x02, 0x07, 0x27, 18, 0);
    CHECK(RdcuMsFlush(Arrived[1]) == RDCUCL_OK && !Force.Armed,
          "WRITE BUFFER does not dirty the unit");

    Arm(0x42, RDCUMS_S_SUCCESS, 0, 0, 0, 0, 0);
    Run(Arrived[1], unmap, sizeof(unmap), RDCUMS_DIR_NONE, NULL, 0);
    CHECK(Req.Status == RDCUMS_S_SUCCESS && !Force.Armed, "the host's UNMAP completed");
    Arm(0x35, 0x84, 0x02, 0x07, 0x27, 18, 0);
    CHECK(RdcuMsFlush(Arrived[1]) == RDCUCL_E_IO && !Force.Armed,
          "write protection fails the flush after a successful pass-through UNMAP");
    CHECK(RdcuMsFlush(Arrived[1]) == RDCUCL_OK, "flush after pass-through UNMAP");
    Arm(0x42, RDCUMS_S_SUCCESS, 0, 0, 0, 0, 0);
    Req.Flags = RDCUMS_RQ_QUIET;
    RdcuMsExecute(Inst, &Req);
    CHECK(Req.Status == RDCUMS_S_SUCCESS && !Force.Armed, "the host's quiet UNMAP completed");
    Arm(0x35, 0x84, 0x02, 0x07, 0x27, 18, 0);
    CHECK(RdcuMsFlush(Arrived[1]) == RDCUCL_E_IO && !Force.Armed,
          "write protection fails the flush after a successful quiet UNMAP");
    CHECK(RdcuMsFlush(Arrived[1]) == RDCUCL_OK, "flush after quiet UNMAP");
    Arm(0x42, 0x84, 0x02, 0x07, 0x27, 18, 0);
    Run(Arrived[1], unmap, sizeof(unmap), RDCUMS_DIR_NONE, NULL, 0);
    CHECK(Req.Status != RDCUMS_S_SUCCESS && !Force.Armed, "the device refused the host's UNMAP with DATA PROTECT");
    Arm(0x35, 0x84, 0x02, 0x07, 0x27, 18, 0);
    CHECK(RdcuMsFlush(Arrived[1]) == RDCUCL_OK && !Force.Armed,
          "a refused pass-through UNMAP leaves nothing to flush");

    base = NSeen;
    Arm(0x35, 0x84, 0x02, 0x07, 0x74, 18, 0);
    status = RdcuMsFlush(Arrived[1]);
    CHECK(status == RDCUCL_E_IO && !Force.Armed && NSeen == base + 1,
          "DATA PROTECT with another ASC fails the flush");

    base = NSeen;
    Arm(0x35, 0x09, 0, 0, 0, 0, 0);
    status = RdcuMsFlush(Arrived[1]);
    CHECK(status == RDCUCL_E_IO && !Force.Armed && NSeen == base + 1,
          "a transport command timeout fails the flush without another command");

    ClFhLogLast[0] = '\0';
    RdcuClUtLevel = RDCUCL_UT_ERR;
    Arm(0x35, RDCUMS_S_NO_DEVICE, 0, 0, 0, 0, 0);
    status = RdcuMsFlush(Arrived[1]);
    RdcuClUtLevel = RDCUCL_UT_INFO;
    CHECK(status == RDCUCL_E_GONE && !Force.Armed &&
          strstr(ClFhLogLast, "did not flush its cache") == NULL,
          "device removal during a flush is silent at error level");

    Finish(0, __LINE__);
    Start(1);
    CHECK(Attach() == RDCUCL_OK && NArrived == 1, "one unit for the removal diagnostic");
    if (NArrived == 1) {
        Arm(0x35, RDCUMS_S_NO_DEVICE, 0, 0, 0, 0, 0);
        status = RdcuMsFlush(Arrived[0]);
        CHECK(status == RDCUCL_E_GONE && !Force.Armed &&
              strstr(ClFhLogLast, "did not flush its cache") != NULL,
              "device removal during a flush is reported at info level");
    }
    Finish(0, __LINE__);
}

static void TestGoneRefused(void)
{
    UCHAR cdb[10];
    int n;

    Start(1);
    CHECK(Attach() == RDCUCL_OK && NArrived == 1, "one unit");
    if (NArrived != 1) {
        Finish(0, __LINE__);
        return;
    }
    Read10(cdb, 0, 1);
    Arm(0x28, RDCUMS_S_NO_DEVICE, 0, 0, 0, 0, 0);
    Run(Arrived[0], cdb, 10, RDCUMS_DIR_IN, Big, 512);
    memset(&Req, 0, sizeof(Req));
    Req.Unit = Arrived[0];
    Req.Complete = Done;
    Req.Sense = SenseBuf;
    Req.SenseRoom = 18;
    n = NSeen;
    CHECK(RdcuMsSubmit(Inst, &Req) == RDCUCL_E_REFUSED && NSeen == n, "gone: a later request refused, nothing sent");
    Finish(0, __LINE__);
}

static void TestKept(void)
{
    UCHAR cdb[10];
    RDCUMS_UNIT_INFO info;
    int n;

    Start(1);
    CHECK(Attach() == RDCUCL_OK && NArrived == 1, "one unit");
    if (NArrived != 1) {
        Finish(0, __LINE__);
        return;
    }
    Read10(cdb, 0, 1);
    Arm(0x28, RDCUMS_S_KEPT, 0, 0, 0, 0, 0);
    Run(Arrived[0], cdb, 10, RDCUMS_DIR_IN, Big, 512);
    RdcuMsUnitInfo(Arrived[0], &info);
    CHECK(Req.Status == RDCUMS_S_KEPT && info.Gone == 1, "KEPT: the request answered kept, the instance dead");
    n = NSeen;
    Run(Arrived[0], cdb, 10, RDCUMS_DIR_IN, Big, 512);
    CHECK(Req.Status == RDCUMS_S_NO_DEVICE && NSeen == n, "a later request answered no device, nothing sent");
    Finish(1, __LINE__);
}

static void TestPoll(void)
{
    int n;

    Start(1);
    CHECK(Attach() == RDCUCL_OK && NArrived == 1, "one unit");
    if (NArrived != 1) {
        Finish(0, __LINE__);
        return;
    }
    RdcuMsSetPoll(Arrived[0], 1000, RDCUMS_POLL_WORK);
    n = SeenOp(0x00);
    ClFhSetClock(RdcuClClockMs() + 1500);
    Work();
    CHECK(SeenOp(0x00) == n + 1, "the poll by Work: TEST UNIT READY through the transport");
    Finish(0, __LINE__);
}

static void TestGoneAtAttach(void)
{
    int n;

    /* the commands of one unit's attach counted */
    Start(1);
    CHECK(Attach() == RDCUCL_OK && NArrived == 1, "one unit");
    n = NSeen;
    Finish(0, __LINE__);
    /* two units: the second's first command finds the device gone */
    Start(2);
    GoneAfter = n;
    CHECK(Attach() == RDCUCL_E_GONE && Inst == NULL, "the device gone during the units' probe: the attach fails");
    CHECK(NArrived == 1 && NLeft == 1 && LeftLast == Arrived[0], "the unit shown already leaving again");
    CHECK(Seen[n].Unit == 1 && Seen[n].Op == 0x12, "the second unit's INQUIRY the command that found it gone");
    GoneAfter = -1;
    Finish(0, __LINE__);
}

static void TestProbeGuard(void)
{
    static const UCHAR reads[][2] = {
        {0x03, 6}, {0x12, 6}, {0x1a, 6}, {0x08, 6},
        {0x25, 10}, {0x28, 10}, {0x43, 10}, {0x46, 10}, {0x5a, 10},
        {0xa8, 12}, {0x88, 16}
    };
    static const UCHAR refused[][2] = {
        {0x04, 6},              /* FORMAT UNIT */
        {0x0a, 6}, {0x2a, 10}, {0xaa, 12}, {0x8a, 16}, /* WRITE */
        {0x15, 6}, {0x55, 10},  /* MODE SELECT */
        {0x1e, 6},              /* PREVENT ALLOW MEDIUM REMOVAL */
        {0x2e, 10}, {0xae, 12}, {0x8e, 16}, /* WRITE AND VERIFY */
        {0x35, 10}, {0x91, 16}, /* SYNCHRONIZE CACHE */
        {0x3b, 10},             /* WRITE BUFFER */
        {0x41, 10}, {0x93, 16}, /* WRITE SAME */
        {0x42, 10},             /* UNMAP */
        {0x53, 10}, {0x54, 10}, {0x5d, 10}, /* RESERVE TRACK, SEND OPC, SEND CUE SHEET */
        {0x5b, 10},             /* CLOSE TRACK/SESSION */
        {0xa1, 12}              /* BLANK */
    };
    UCHAR cdb[16] = {0};
    unsigned int i;

    CHECK(RdcuMsProbeReadOnly(cdb, 6, RDCUMS_DIR_NONE, 0), "probe allows TEST UNIT READY");
    CHECK(!RdcuMsProbeReadOnly(cdb, 6, RDCUMS_DIR_IN, 1), "probe refuses TEST UNIT READY with data");
    for (i = 0; i < sizeof(reads) / sizeof(reads[0]); i++) {
        cdb[0] = reads[i][0];
        CHECK(RdcuMsProbeReadOnly(cdb, reads[i][1], RDCUMS_DIR_IN, 16), "probe allows a data-in read");
        CHECK(!RdcuMsProbeReadOnly(cdb, reads[i][1], RDCUMS_DIR_OUT, 16), "probe refuses data-out");
        CHECK(!RdcuMsProbeReadOnly(cdb, reads[i][1], RDCUMS_DIR_IN, 0), "probe refuses a read with no bytes");
        CHECK(!RdcuMsProbeReadOnly(cdb, reads[i][1] - 1, RDCUMS_DIR_IN, 16), "probe requires the CDB length");
    }
    for (i = 0; i < sizeof(refused) / sizeof(refused[0]); i++) {
        cdb[0] = refused[i][0];
        CHECK(!RdcuMsProbeReadOnly(cdb, refused[i][1], RDCUMS_DIR_IN, 16),
              "probe refuses an unsafe opcode even marked data-in");
        CHECK(!RdcuMsProbeReadOnly(cdb, refused[i][1], RDCUMS_DIR_OUT, 16),
              "probe refuses an unsafe opcode with data-out");
        CHECK(!RdcuMsProbeReadOnly(cdb, refused[i][1], RDCUMS_DIR_NONE, 0),
              "probe refuses an unsafe opcode with no data");
    }
    cdb[0] = 0x1b;
    for (i = 0; i < 4; i++) {
        cdb[4] = (UCHAR)i;
        CHECK(!RdcuMsProbeReadOnly(cdb, 6, RDCUMS_DIR_NONE, 0),
              "probe never sends START STOP UNIT to the device");
        CHECK(RdcuMsProbeLocalStartStop(cdb, 6, RDCUMS_DIR_NONE, 0) == (i < 2),
              "probe allows start and stop locally only without load or eject");
    }
    cdb[4] = 0x10;
    CHECK(!RdcuMsProbeLocalStartStop(cdb, 6, RDCUMS_DIR_NONE, 0),
          "probe refuses an explicit power condition");
    cdb[4] = 0;
    cdb[0] = 0x9e;
    cdb[1] = 0x10;
    CHECK(RdcuMsProbeReadOnly(cdb, 16, RDCUMS_DIR_IN, 32), "probe allows READ CAPACITY(16)");
    cdb[1] = 0x11;
    CHECK(!RdcuMsProbeReadOnly(cdb, 16, RDCUMS_DIR_IN, 32), "probe refuses other service actions");
}

#if defined(RDCUMS_READ_ONLY_PROBE)
static void TestProbeCompletion(void)
{
    static const UCHAR cdbs[][10] = {
        {0x1b, 0, 0, 0, 2}, {0x1b, 0, 0, 0, 3}, {0x15}, {0x35}
    };
    UCHAR cdb[10] = {0x1b};
    UCHAR data[18];
    unsigned int i;
    int before;

    Start(1);
    CHECK(Attach() == RDCUCL_OK && NArrived == 1, "probe attaches the read-only unit");
    before = NSeen;
    for (i = 0; i < sizeof(cdbs) / sizeof(cdbs[0]); i++) {
        Run(Arrived[0], cdbs[i], (UCHAR)(cdbs[i][0] == 0x35 ? 10 : 6),
            RDCUMS_DIR_NONE, NULL, 0);
        CHECK(Req.Status == (RDCUMS_S_ERROR | RDCUMS_S_SENSE_VALID) &&
              Req.ScsiStatus == 2 && Req.Transferred == 0 && Req.SenseLength == 18 &&
              SenseBuf[2] == 5 && SenseBuf[12] == 0x20 && SenseBuf[13] == 0,
              "probe refusal carries CHECK CONDITION and ILLEGAL REQUEST / invalid opcode");
    }
    for (i = 0; i < 2; i++) {
        cdb[4] = (UCHAR)i;
        Run(Arrived[0], cdb, 6, RDCUMS_DIR_NONE, NULL, 0);
        CHECK(Req.Status == RDCUMS_S_SUCCESS && Req.ScsiStatus == 0,
              "probe acknowledges ordinary start and stop locally");
    }
    cdb[0] = 0x03;
    cdb[4] = sizeof(data);
    Run(Arrived[0], cdb, 6, RDCUMS_DIR_IN, data, sizeof(data));
    CHECK(Req.Status == RDCUMS_S_SUCCESS && Req.Transferred == sizeof(data) &&
          data[2] == 5 && data[12] == 0x20, "REQUEST SENSE retrieves the local refusal");
    CHECK(NSeen == before, "neither refusal, local start or stop nor sense reached the transport");
    Finish(0, __LINE__);
}
#endif

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcumsxtBody)
{
#if defined(RDCUMS_READ_ONLY_PROBE)
    int probe = 1;
    TestProbeCompletion();
    if (!probe) {
#endif
    TestRefused();
    TestAttach();
    TestTransferLimit();
    TestTimedSplit(0);
    TestTimedSplit(1);
    TestReadWrite();
    TestAnswers();
    TestScopedActiveCaps();
    TestQualification();
    TestCbiQualification();
    TestBotTimedSense();
    TestAsyncOwner();
    TestAsyncLarge();
    TestAsyncAccess();
    TestAsyncAttach();
    TestCacheFlush();
    TestGoneRefused();
    TestKept();
    TestPoll();
    TestGoneAtAttach();
#if defined(RDCUMS_READ_ONLY_PROBE)
    }
#endif
    TestProbeGuard();
    printf("rdcumsxt: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
