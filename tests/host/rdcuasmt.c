/*
 * rdcuasmt.c - host test of the UAS engine as the storage unit core's
 * transport, src/basic/uas/rdcuasmu.c (design record 0047, sections 3, 5
 * and 6; questions 1049, 1051 and 1052), on the fake host of the
 * contract's services (rdcuclfh.c) with a fake engine of this test's own
 * (RdcuUasSubmit, its completion run from the fake host's wait hook in
 * deferred context, as the engine completes in its own context). It
 * checks:
 *
 *   - the transport made from the engine's list: its units, its largest
 *     command, the engine's number of each place;
 *   - the request built: the engine's unit by place, the CDB and its
 *     length, the data's address, length and direction (none with no
 *     data), the attribute simple, the bound in whole seconds rounded up
 *     (0 the engine's own), never past the hold, 18 bytes of sense room;
 *   - the call counted across the submit alone: entered once, left before
 *     the wait; no engine to enter, nothing submitted; a submit refused
 *     gone or for a parameter; a unit not listed and a CDB length out of
 *     bounds refused with nothing submitted; no memory;
 *   - the answer: the status without its flags, KEPT renamed with or
 *     without the autosense bit, the SCSI status, the bytes moved, the
 *     sense told by its length and cut to 18;
 *   - the wait: the completion waited for across more than one wait's
 *     bound; a wait cancelled with the command held answered KEPT and the
 *     block left to the completion, which frees it; a completion and the
 *     cancel in the same step taking the answer; nothing left allocated
 *     but the block an abandoned command holds until its completion;
 *   - no service called against the contract's rules.
 *
 * Built and run by scripts/test-msxp.ps1, which also builds the altered
 * copies of rdcuasmu.c into it. A host test's code: it uses the C library.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <string.h>
#include "rdcuasmu.h"
#include "rdcuclfh.h"
#include "rdcuclut.h"
#include "rdcuclau.h"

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

/* ------------------------------------------------------------------ */
/* The fake engine                                                    */
/* ------------------------------------------------------------------ */

static int EngineInst;                  /* its instance: an address of the test's */
static RDCUUAS_REQ *Held;               /* the request submitted, not yet completed */
static RDCUUAS_REQ Copy;                /* what was submitted */
static int Submits;
static RDCUCL_STATUS SubmitAnswer;
static ULONG CommandBytes;
static int Users;                       /* the host's count of calls */
static int Enters;
static int Leaves;
static int NoEngine;
static int AcceptQualification;
static int UsersAtComplete;
static int CtxAtComplete;

/* What the completion answers, and when (virtual ms into the wait; -1 never). */
static ULONG AnsStatus;
static ULONG AnsScsi;
static ULONG AnsSenseLength;
static ULONG AnsMoved;
static long CompleteAt;
static long CancelAt;
static long Step;
static ULONG InlineProof;

static void Complete(void);

RDCUCL_STATUS RdcuUasSubmit(RDCUCL_INST *inst, RDCUUAS_REQ *req)
{
    Submits++;
    if (inst != (RDCUCL_INST *)&EngineInst) {
        return RDCUCL_E_PARAM;
    }
    Copy = *req;
    if (req->Length > CommandBytes) {
        return RDCUCL_E_PARAM;
    }
    if (SubmitAnswer != RDCUCL_OK) {
        return SubmitAnswer;
    }
    Held = req;
    if (InlineProof != 0) {
        req->Proof.Flags = InlineProof;
        Complete();
    }
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuUasQualification(RDCUCL_INST *inst, ULONG Generation, RDCUUAS_REQ *Control)
{
    if (AcceptQualification && inst == (RDCUCL_INST *)&EngineInst &&
        Generation == 90 && Control != NULL) {
        Held = Control;
        return RDCUCL_OK;
    }
    return RDCUCL_E_REFUSED;
}

ULONG RdcuUasWakeGeneration(RDCUCL_INST *inst, ULONG lun)
{
    return inst == (RDCUCL_INST *)&EngineInst && lun == 5 && Users == 1 ? 7UL : 0UL;
}

static void Complete(void)
{
    RDCUUAS_REQ *r = Held;
    ULONG i;

    Held = NULL;
    UsersAtComplete = Users;
    CtxAtComplete = ClFhContext();
    r->SrbStatus = AnsStatus;
    r->ScsiStatus = AnsScsi;
    r->Transferred = AnsMoved;
    r->SenseLength = AnsSenseLength;
    if (r->Cdb[0] == 0x25 && r->Timing.ProbeGeneration == 90 && AnsMoved == 9) {
        memset(r->Buffer, 0x71, r->Length);
        r->Proof.Flags = RDCUST_HANDBACK;
    }
    for (i = 0; i < AnsSenseLength && i < r->SenseRoom; i++) {
        r->Sense[i] = (UCHAR)(0x70 + i);
    }
    r->Complete(r);
}

static void Hook(RDCUCL_HOST *host, PVOID context)
{
    (void)context;
    Step++;
    if (Held != NULL && CompleteAt >= 0 && Step >= CompleteAt) {
        Complete();
    }
    if (CancelAt >= 0 && Step >= CancelAt && !host->Cancelled) {
        ClFhDetachBegin(host);
    }
}

static RDCUCL_INST *Enter(PVOID fe)
{
    Enters++;
    if (fe != (PVOID)&Users || NoEngine) {
        return NULL;
    }
    Users++;
    return (RDCUCL_INST *)&EngineInst;
}

static void Leave(PVOID fe)
{
    (void)fe;
    Leaves++;
    Users--;
}

/* ------------------------------------------------------------------ */
/* The host                                                           */
/* ------------------------------------------------------------------ */

static RDCUCL_HOST Host;
static RDCUUAS_MU Mu;
static RDCUMS_XPORT Xp;
static RDCUMS_XCMD Cmd;
static UCHAR Data[4096];
static UCHAR BigData[0x100001];

static void Start(void)
{
    RDCUUAS_LUN_INFO info;

    ClFhReset();
    ClFhHostInit(&Host, NULL, 0);
    Host.WaitHook = Hook;
    ClFhSetContext(CLFH_CTX_WORK);
    memset(&info, 0, sizeof(info));
    info.Count = 2;
    info.Lun[0] = 0;
    info.Lun[1] = 5;
    info.MaxTransfer = 0x20000;
    RdcuUasMuInit(&Mu, &Host, Enter, Leave, (PVOID)&Users, &info, &Xp);
    Held = NULL;
    InlineProof = 0;
    memset(&Copy, 0, sizeof(Copy));
    Submits = 0;
    SubmitAnswer = RDCUCL_OK;
    CommandBytes = info.MaxTransfer;
    Users = 0;
    Enters = 0;
    Leaves = 0;
    NoEngine = 0;
    AcceptQualification = 0;
    UsersAtComplete = -1;
    CtxAtComplete = -1;
    AnsStatus = RDCUUAS_SRB_SUCCESS;
    AnsScsi = 0;
    AnsSenseLength = 0;
    AnsMoved = 0;
    CompleteAt = 3;
    CancelAt = -1;
    Step = 0;
}

static void Make(UCHAR unit, UCHAR op, UCHAR dir, ULONG length, ULONG timeoutMs)
{
    memset(&Cmd, 0, sizeof(Cmd));
    Cmd.Unit = unit;
    Cmd.Cdb[0] = op;
    Cmd.Cdb[1] = 0x11;
    Cmd.Cdb[9] = 0x99;
    Cmd.CdbLength = 10;
    Cmd.Direction = dir;
    Cmd.Data = length != 0 ? Data : NULL;
    Cmd.DataLength = length;
    Cmd.TimeoutMs = timeoutMs;
    Cmd.Status = 0xEE;
}

static void Go(void)
{
    Step = 0;
    Xp.Command(Xp.Context, &Cmd);
}

static void Finish(int blocks, int line)
{
    Check(ClFhMemLive == blocks, blocks ? "the abandoned block left to the completion" : "nothing left allocated", line);
    Check(Users == 0 && Enters - (NoEngine ? Enters : 0) == Leaves, "every call entered left", line);
    Check(ClFhViolations() == 0, "no service called against its rules", line);
}

/* ------------------------------------------------------------------ */
/* The cases                                                          */
/* ------------------------------------------------------------------ */

static void TestInit(void)
{
    Start();
    CHECK(Xp.Command == RdcuUasMuCommand && Xp.Context == &Mu && Xp.Units == 2 && Xp.MaxXfer == 0x20000 &&
          Xp.Vendor == 0 && Xp.Product == 0, "the transport made from the engine's list");
    CHECK(Mu.Count == 2 && Mu.Lun[0] == 0 && Mu.Lun[1] == 5 && Mu.Host == &Host, "the engine's number of each place");
    CHECK(Xp.WakeGeneration(Xp.Context, 1) == 7 && Users == 0 &&
          Enters == 1 && Leaves == 1, "readiness generation queried while the engine is pinned");
    Finish(0, __LINE__);
}

static void TestRequest(void)
{
    Start();
    Make(1, 0x28, RDCUMS_DIR_IN, 512, 20000);
    AnsMoved = 512;
    Go();
    CHECK(Submits == 1 && Copy.Lun == 5 && Copy.CdbLength == 10 && Copy.Cdb[0] == 0x28 && Copy.Cdb[1] == 0x11 &&
          Copy.Cdb[9] == 0x99 && Copy.Buffer == Data && Copy.Length == 512 && Copy.Direction == UAS_DIR_IN,
          "the request: the engine's unit, the CDB, the data");
    CHECK(Copy.Attribute == UAS_TASK_SIMPLE && Copy.TimeoutS == 20 && Copy.Flags == 0 && Copy.Sense != NULL &&
          Copy.SenseRoom == 18 && Copy.Complete != NULL, "simple, 20 s, never past the hold, 18 bytes of sense room");
    CHECK(Enters == 1 && Leaves == 1 && UsersAtComplete == 0, "entered once, left before the wait");
    CHECK(CtxAtComplete == CLFH_CTX_DEFERRED, "the completion in the engine's own context");
    CHECK(Cmd.Status == RDCUMS_S_SUCCESS && Cmd.Transferred == 512 && Cmd.SenseLength == 0, "the answer");
    Finish(0, __LINE__);
    Start();
    Make(0, 0x2A, RDCUMS_DIR_OUT, 100, 1500);
    Go();
    CHECK(Copy.Lun == 0 && Copy.Direction == UAS_DIR_OUT && Copy.TimeoutS == 2, "out, 1.5 s given as 2");
    Finish(0, __LINE__);
    Start();
    Make(0, 0x00, RDCUMS_DIR_NONE, 0, 0);
    Go();
    CHECK(Copy.Direction == UAS_DIR_NONE && Copy.Buffer == NULL && Copy.Length == 0 && Copy.TimeoutS == 0,
          "no data: no direction, no address; no bound, the engine's own");
    Finish(0, __LINE__);
    /* bounds near the ULONG's top: rounded up with no overflow */
    Start();
    Make(0, 0x00, RDCUMS_DIR_NONE, 0, 4294967000UL);
    Go();
    CHECK(Copy.TimeoutS == 4294967UL, "4294967000 ms given as 4294967 s");
    Finish(0, __LINE__);
    Start();
    Make(0, 0x00, RDCUMS_DIR_NONE, 0, 0xFFFFFFFFUL);
    Go();
    CHECK(Copy.TimeoutS == 4294968UL, "0xFFFFFFFF ms given as 4294968 s, not wrapped");
    Finish(0, __LINE__);
}

static void TestAnswers(void)
{
    Start();
    Make(0, 0x28, RDCUMS_DIR_IN, 512, 20000);
    AnsStatus = RDCUUAS_SRB_ERROR | RDCUUAS_SRB_AUTOSENSE_VALID;
    AnsScsi = 0x02;
    AnsSenseLength = 18;
    Go();
    CHECK(Cmd.Status == RDCUMS_S_ERROR && Cmd.ScsiStatus == 0x02 && Cmd.SenseLength == 18 && Cmd.Sense[0] == 0x70 &&
          Cmd.Sense[17] == 0x70 + 17, "CHECK CONDITION with sense: the flag off, the sense given");
    Finish(0, __LINE__);
    Start();
    Make(0, 0x28, RDCUMS_DIR_IN, 512, 20000);
    AnsStatus = RDCUUAS_SRB_ERROR | RDCUUAS_SRB_AUTOSENSE_VALID;
    AnsScsi = 0x02;
    AnsSenseLength = 30;
    Go();
    CHECK(Cmd.SenseLength == 18, "more sense said than 18: 18 given");
    Finish(0, __LINE__);
    Start();
    Make(0, 0x28, RDCUMS_DIR_IN, 512, 20000);
    AnsStatus = RDCUUAS_SRB_KEPT;
    Go();
    CHECK(Cmd.Status == RDCUMS_S_KEPT, "KEPT renamed");
    Finish(0, __LINE__);
    Start();
    Make(0, 0x28, RDCUMS_DIR_IN, 512, 20000);
    AnsStatus = RDCUUAS_SRB_KEPT | RDCUUAS_SRB_AUTOSENSE_VALID;
    Go();
    CHECK(Cmd.Status == RDCUMS_S_KEPT, "KEPT with the autosense bit renamed");
    Finish(0, __LINE__);
    Start();
    Make(0, 0x28, RDCUMS_DIR_IN, 512, 20000);
    AnsStatus = RDCUUAS_SRB_BUS_RESET | 0x40UL;
    Go();
    CHECK(Cmd.Status == RDCUUAS_SRB_BUS_RESET, "a frozen queue's flag off");
    Finish(0, __LINE__);
    Start();
    Make(0, 0x28, RDCUMS_DIR_IN, 512, 20000);
    AnsStatus = RDCUUAS_SRB_DATA_OVERRUN;
    AnsMoved = 100;
    Go();
    CHECK(Cmd.Status == RDCUMS_XS_OVERRUN && Cmd.Transferred == 100, "a short transfer passed");
    Finish(0, __LINE__);
    Start();
    Make(0, 0x28, RDCUMS_DIR_IN, 512, 20000);
    AnsStatus = RDCUUAS_SRB_NO_DEVICE;
    Go();
    CHECK(Cmd.Status == RDCUMS_S_NO_DEVICE, "NO_DEVICE passed");
    Finish(0, __LINE__);
}

static void TestUntimedWriteProof(void)
{
    static const ULONG flags[] = { RDCUST_PROGRESS, RDCUST_UNCERTAIN,
                                   RDCUST_NEVER_STARTED | RDCUST_HANDBACK };
    unsigned int i;

    for (i = 0; i < sizeof(flags) / sizeof(flags[0]); i++) {
        Start();
        Make(0, 0x2A, RDCUMS_DIR_OUT, 512, 20000);
        AnsStatus = RDCUUAS_SRB_ERROR;
        InlineProof = flags[i];
        Go();
        CHECK(Submits == 1 && Copy.Flags == 0 && Cmd.Status == RDCUMS_S_ERROR &&
              Cmd.Transferred == 0 && Cmd.Proof.Flags == flags[i],
              "untimed write: pass through movement or no-start proof on a zero-byte failure");
        Finish(0, __LINE__);
    }
}

static void TestRefused(void)
{
    Start();
    NoEngine = 1;
    Make(0, 0x28, RDCUMS_DIR_IN, 512, 20000);
    Go();
    CHECK(Cmd.Status == RDCUMS_S_NO_DEVICE && Submits == 0 && Leaves == 0, "no engine: no device, nothing submitted");
    NoEngine = 0;
    Enters = 0;
    Finish(0, __LINE__);
    Start();
    SubmitAnswer = RDCUCL_E_GONE;
    Make(0, 0x28, RDCUMS_DIR_IN, 512, 20000);
    Go();
    CHECK(Cmd.Status == RDCUMS_S_NO_DEVICE && Submits == 1 && Leaves == 1 && Cmd.Proof.Flags == 0,
          "a submit refused gone reports no device");
    Finish(0, __LINE__);
    Start();
    Make(0, 0x2E, RDCUMS_DIR_OUT, CommandBytes + 512, 20000);
    Cmd.Data = BigData;
    Go();
    CHECK(Copy.Cdb[0] == 0x2E && Copy.Length > CommandBytes && Held == NULL &&
          Submits == 1 && Leaves == 1 && Cmd.Status == RDCUMS_S_INVALID_REQUEST &&
          Cmd.Transferred == 0 && Cmd.Proof.Flags == (RDCUST_NEVER_STARTED | RDCUST_HANDBACK),
          "oversize WRITE AND VERIFY is refused by the engine before admission");
    Finish(0, __LINE__);
    Start();
    Make(2, 0x28, RDCUMS_DIR_IN, 512, 20000);
    Go();
    CHECK(Cmd.Status == RDCUMS_S_INVALID_REQUEST && Submits == 0 && Enters == 0, "a unit not listed: nothing submitted");
    Make(0, 0x28, RDCUMS_DIR_IN, 512, 20000);
    Cmd.CdbLength = 0;
    Go();
    CHECK(Cmd.Status == RDCUMS_S_INVALID_REQUEST && Submits == 0, "a CDB of no byte refused");
    Make(0, 0x28, RDCUMS_DIR_IN, 512, 20000);
    Cmd.CdbLength = 17;
    Go();
    CHECK(Cmd.Status == RDCUMS_S_INVALID_REQUEST && Submits == 0, "a CDB past 16 bytes refused");
    Finish(0, __LINE__);
    Start();
    ClFhMemFailAt = 1;
    Make(0, 0x2A, RDCUMS_DIR_OUT, 512, 20000);
    Go();
    CHECK(Cmd.Status == RDCUMS_S_RESOURCE && Cmd.Transferred == 0 &&
          Cmd.Proof.Flags == (RDCUST_NEVER_STARTED | RDCUST_HANDBACK) &&
          Submits == 0 && Enters == 0 && Held == NULL,
          "synchronous allocation failure returns resource with handback and sends no write");
    ClFhMemFailAt = 0;
    Finish(0, __LINE__);
}

#if defined(RDCUMS_S_ISOLATED)
static unsigned int pins;
static unsigned int handbacks;
static ULONG handbackFlags;

static void TimedHold(PVOID context)
{
    (void)context;
    pins++;
}

static void TimedDrop(PVOID context)
{
    (void)context;
    pins--;
}

static void TimedLate(PVOID context, ULONG flags)
{
    (void)context;
    handbacks++;
    handbackFlags = flags;
}

static void TestLocalAtaProof(void)
{
    int timed;
    ULONG flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK | RDCUST_ENGINE_LOCAL;

    for (timed = 0; timed <= 1; timed++) {
        Start();
        Make(0, 0x85, RDCUMS_DIR_OUT, 512, 20000);
        Cmd.Cdb[1] = 5 << 1;    /* PIO data-out */
        Cmd.CdbLength = 16;
        Cmd.Timed = (BOOLEAN)timed;
        Cmd.Timing.ActiveMs = 20000UL;
        Cmd.Timing.DeadlineMs = RdcuClClockMs() + 40000UL;
        Cmd.Timing.Hold = TimedHold;
        Cmd.Timing.Drop = TimedDrop;
        Cmd.Timing.Handback = TimedLate;
        AnsStatus = RDCUUAS_SRB_ERROR | RDCUUAS_SRB_AUTOSENSE_VALID;
        AnsScsi = 0x02;
        AnsSenseLength = 18;
        InlineProof = flags;
        Go();
        CHECK(Submits == 1 && Copy.Cdb[0] == 0x85 && Copy.Cdb[1] == (5 << 1) &&
              Copy.Direction == UAS_DIR_OUT && Copy.Length == 512 &&
              Cmd.Status == RDCUMS_S_ERROR && Cmd.ScsiStatus == 0x02 &&
              Cmd.SenseLength == 18 && Cmd.Transferred == 0 && Cmd.Proof.Flags == flags,
              "the bridge forwards local ATA CHECK CONDITION and no-start proof");
        Finish(0, __LINE__);
    }
}

static void TestQualificationBusy(void)
{
    Start();
    SubmitAnswer = RDCUCL_E_BUSY;
    Make(1, 0x28, RDCUMS_DIR_IN, 512, 20000);
    Cmd.Timed = TRUE;
    Cmd.Timing.DeadlineMs = RdcuClClockMs() + 40000UL;
    Cmd.Timing.Hold = TimedHold;
    Cmd.Timing.Drop = TimedDrop;
    Cmd.Timing.Handback = TimedLate;
    Go();
    CHECK(Cmd.Status == RDCUMS_S_ERROR && Cmd.ScsiStatus == 0x08 &&
          Cmd.Proof.Flags == (RDCUST_NEVER_STARTED | RDCUST_HANDBACK),
          "qualification holds a second unit with retryable BUSY evidence");
    Make(0, 0, RDCUMS_DIR_NONE, 0, 5000);
    Cmd.ProbeGeneration = 90;
    Cmd.ProbeUntil = RdcuClClockMs() + 5000UL;
    Go();
    CHECK(Cmd.Status == RDCUMS_S_ERROR && Cmd.ScsiStatus == 0x08,
          "stale private probe reports held rather than removal");
    Make(0, 0, RDCUMS_DIR_NONE, 0, 5000);
    Go();
    CHECK(Cmd.Status == RDCUMS_S_INVALID_REQUEST && Cmd.ScsiStatus == 0,
          "untimed BUSY keeps the legacy refusal mapping");
    Finish(0, __LINE__);
}

static void TestQualificationWait(void)
{
    ULONG start;
    int cancel;

    for (cancel = 0; cancel <= 1; cancel++) {
        Start();
        AcceptQualification = 1;
        CompleteAt = cancel ? -1 : 11000;
        CancelAt = cancel ? 5 : -1;
        start = RdcuClClockMs();
        CHECK(!Xp.Qualification(Xp.Context, 90, FALSE) &&
              RdcuClClockMs() - start <= 10000UL && Held != NULL,
              "qualification wait ends on detach or at ten seconds without borrowing caller storage");
        Finish(Held != NULL, __LINE__);
        if (Held != NULL) {
            Complete();
        }
        Finish(0, __LINE__);
    }
}

static void TestScopedCompletion(void)
{
    int late;

    Start();
    AcceptQualification = 1;
    AnsStatus = RDCUUAS_SRB_SUCCESS | 0x40UL;
    CHECK(Xp.Qualification(Xp.Context, 90, FALSE), "qualification uses the SRB status number");
    Finish(0, __LINE__);

    for (late = 0; late <= 1; late++) {
        Start();
        Make(0, 0x25, RDCUMS_DIR_IN, 8, 5000);
        Cmd.ProbeGeneration = 90;
        Cmd.ProbeUntil = RdcuClClockMs() + 3UL;
        CompleteAt = late ? 3 : 2;
        AnsMoved = 9;
        memset(Data, 0x6A, 9);
        Go();
        CHECK(Cmd.Status == (late ? RDCUMS_S_TIMEOUT : RDCUMS_S_SUCCESS) &&
              Cmd.Transferred == (late ? 0UL : 8UL) &&
              Data[0] == (late ? 0x6A : 0x71) && Data[8] == 0x6A,
              "a scoped completion publishes only in-budget, bounded bytes");
        Finish(0, __LINE__);
    }
}

static void TestScopedAdmissionAndData(void)
{
    Start();
    Make(0, 0x28, RDCUMS_DIR_IN, 512, 5000);
    Cmd.Timed = TRUE;
    Cmd.Timing.DeadlineMs = RdcuClClockMs() + 40000UL;
    Go();
    CHECK(Cmd.Status == RDCUMS_S_INVALID_REQUEST && Submits == 0,
          "timed admission requires the callbacks that protect an isolated request");

    Make(0, 0x25, RDCUMS_DIR_IN, 8, 5000);
    Cmd.ProbeGeneration = 90;
    Cmd.ProbeUntil = RdcuClClockMs();
    Go();
    CHECK(Cmd.Status == RDCUMS_S_TIMEOUT && Submits == 0,
          "an expired probe does not allocate or submit");

    Cmd.ProbeUntil = RdcuClClockMs() + 5000UL;
    AnsMoved = 8;
    memset(Data, 0x6A, 8);
    Go();
    CHECK(Cmd.Status == RDCUMS_S_ERROR && Cmd.Transferred == 0 && Data[0] == 0x6A,
          "scoped IN without handback cannot report bytes the caller did not receive");
    Finish(0, __LINE__);

    Start();
    CompleteAt = -1;
    Make(0, 0x28, RDCUMS_DIR_IN, 512, 1500);
    Cmd.Timed = TRUE;
    Cmd.Timing.DeadlineMs = RdcuClClockMs() + 4000UL;
    Cmd.Timing.Hold = TimedHold;
    Cmd.Timing.Drop = TimedDrop;
    Cmd.Timing.Handback = TimedLate;
    pins = handbacks = 0;
    Go();
    CHECK(Cmd.Status == RDCUMS_S_ISOLATED && Held != NULL, "timed IN isolates before completion");
    if (Held != NULL) {
        AnsStatus = RDCUUAS_SRB_ERROR;
        Complete();
    }
    CHECK(pins == 0 && handbacks == 1 && handbackFlags == 0,
          "late failure without proof releases the pin without certifying handback");
    Finish(0, __LINE__);
}

static void TestScopedWait(void)
{
    PVOID kept;

    Start();
    CompleteAt = -1;
    Make(0, 0x28, RDCUMS_DIR_IN, 512, 1500);
    Cmd.Timed = TRUE;
    Cmd.Timing.ActiveMs = 1500;
    Cmd.Timing.AcceptedMs = RdcuClClockMs();
    Cmd.Timing.DeadlineMs = Cmd.Timing.AcceptedMs + 21000UL;
    Cmd.Timing.Hold = TimedHold;
    Cmd.Timing.Drop = TimedDrop;
    Cmd.Timing.Handback = TimedLate;
    pins = handbacks = 0;
    handbackFlags = 0;
    memset(Data, 0x3B, sizeof(Data));
    Go();
    CHECK(Copy.TimeoutS == 2 && Copy.Timing.ActiveMs == 1500 &&
          Copy.Timing.DeadlineMs == Cmd.Timing.DeadlineMs,
          "scoped wait: exact milliseconds survive the bridge");
    CHECK(Cmd.Status == RDCUMS_S_ISOLATED && Held != NULL && pins == 1,
          "scoped wait: park separately from KEPT, with one private pin");
    Finish(1, __LINE__);
    if (Held != NULL) {
        CHECK(Held->Buffer != Data, "scoped wait: late data never targets the unit buffer");
        memset(Held->Buffer, 0x71, Held->Length);
        Held->Proof.Flags = RDCUST_HANDBACK | RDCUST_TASK_ENDED;
        ClFhSetContext(CLFH_CTX_DEFERRED);
        Complete();
        ClFhSetContext(CLFH_CTX_WORK);
    }
    CHECK(Data[0] == 0x3B && handbacks == 1 && pins == 0 &&
          handbackFlags == (RDCUST_HANDBACK | RDCUST_TASK_ENDED),
          "scoped wait: late handback carries the proof without copying into the caller");
    Finish(0, __LINE__);

    Start();
    CompleteAt = -1;
    CancelAt = 4;
    Make(0, 0x28, RDCUMS_DIR_IN, 512, 1500);
    Cmd.Timed = TRUE;
    Cmd.Timing.ActiveMs = 1500;
    Cmd.Timing.DeadlineMs = RdcuClClockMs() + 21000UL;
    Cmd.Timing.Hold = TimedHold;
    Cmd.Timing.Drop = TimedDrop;
    Cmd.Timing.Handback = TimedLate;
    Go();
    CHECK(Cmd.Status == RDCUMS_S_KEPT && Held != NULL,
          "scoped detach: cancellation returns ownership as KEPT");
    if (Held != NULL) {
        kept = Held->Context;
        AnsStatus = RDCUUAS_SRB_KEPT;
        ClFhSetContext(CLFH_CTX_DEFERRED);
        Complete();
        ClFhSetContext(CLFH_CTX_WORK);
        CHECK(ClFhMemLive == 1, "scoped detach: late KEPT keeps the DMA bounce");
        if (ClFhMemLive == 1) {
            RdcuClMemFree(kept);
        }
    }
    Finish(0, __LINE__);
}
#endif

#if defined(RDCUMS_S_ISOLATED)
static RDCUMS_XCMD AsyncAnswer;
static int AsyncAnswers;

static void AsyncDone(const RDCUMS_XCMD *cmd, void *context)
{
    CHECK(context == &AsyncAnswers, "async bridge: completion context preserved");
    AsyncAnswer = *cmd;
    AsyncAnswers++;
}

static void StartAsync(void)
{
    Start();
    AsyncAnswers = 0;
    Cmd.Timed = TRUE;
    Cmd.Timing.ActiveMs = 1500;
    Cmd.Timing.DeadlineMs = RdcuClClockMs() + 21000UL;
    Cmd.Timing.Hold = TimedHold;
    Cmd.Timing.Drop = TimedDrop;
    Cmd.Timing.Handback = TimedLate;
    ClFhSetContext(CLFH_CTX_DEFERRED);
    RdcuUasMuSubmit(&Mu, &Cmd, AsyncDone, &AsyncAnswers);
}

static ULONG PoolSize;
static ULONG PoolClear;

static PVOID DirtyPool(ULONG size, ULONG clear)
{
    UCHAR *p = (UCHAR *)RdcuClMemAlloc(size);

    PoolSize = size;
    PoolClear = clear;
    if (p != NULL) {
        memset(p, 0xE5, size);
        memset(p, 0, clear);
    }
    return p;
}

static void TestAsyncPool(void)
{
    int i;

    Make(0, 0x28, RDCUMS_DIR_IN, 512, 1500);
    memset(Data, 0x41, 512);
    Start();
    Mu.AllocPrefix = DirtyPool;
    Cmd.Timed = TRUE;
    Cmd.Timing.ActiveMs = 1500;
    Cmd.Timing.DeadlineMs = RdcuClClockMs() + 21000UL;
    Cmd.Timing.Hold = TimedHold;
    Cmd.Timing.Drop = TimedDrop;
    Cmd.Timing.Handback = TimedLate;
    AsyncAnswers = 0;
    ClFhSetContext(CLFH_CTX_DEFERRED);
    RdcuUasMuSubmit(&Mu, &Cmd, AsyncDone, &AsyncAnswers);
    CHECK(Held != NULL && PoolClear == PoolSize, "short READ gets fully cleared private storage");
    if (Held != NULL) {
        memset(Held->Buffer, 0x42, 13);
        /* Model a short/failed URB whose reported prefix includes bytes
           the device never wrote. A clean handback can still follow. */
        AnsStatus = RDCUUAS_SRB_ERROR;
        AnsMoved = 17;
        Held->Proof.Flags = RDCUST_HANDBACK | RDCUST_TASK_ENDED;
        Complete();
    }
    CHECK(AsyncAnswers == 1 && AsyncAnswer.Transferred == 17, "reported prefix is bounded");
    for (i = 0; i < 512; i++) {
        if (Data[i] != (i < 13 ? 0x42 : i < 17 ? 0 : 0x41)) {
            break;
        }
    }
    CHECK(i == 512, "short READ exposes neither the dirty pool nor bytes beyond the reported prefix");
    ClFhSetContext(CLFH_CTX_WORK);
    Finish(0, __LINE__);
}

static void TestAsyncBridge(void)
{
    PVOID kept;

    Make(1, 0x2A, RDCUMS_DIR_OUT, 512, 1500);
    memset(Data, 0x37, 512);
    StartAsync();
    CHECK(Held != NULL && Copy.Lun == 5 && Copy.Cdb[0] == 0x2A &&
          Copy.Flags == (RDCUUAS_RF_TIMED | RDCUUAS_RF_ASYNC_IOS) && Copy.Buffer != Data &&
          ((UCHAR *)Copy.Buffer)[0] == 0x37 && Step == 0 && Users == 0 &&
          AsyncAnswers == 0, "async bridge: submit transfers private write data and never waits");
    if (Held != NULL) {
        AnsMoved = 512;
        Held->Proof.Flags = RDCUST_HANDBACK | RDCUST_TASK_ENDED;
        Complete();
    }
    CHECK(AsyncAnswers == 1 && AsyncAnswer.Status == RDCUMS_S_SUCCESS &&
          AsyncAnswer.Transferred == 512 && ClFhMemLive == 0,
          "async bridge: deferred completion reports handback and frees the private allocation");
    ClFhSetContext(CLFH_CTX_WORK);
    Finish(0, __LINE__);

    Make(0, 0x28, RDCUMS_DIR_IN, 512, 1500);
    memset(Data, 0x41, 512);
    StartAsync();
    if (Held != NULL) {
        memset(Held->Buffer, 0x42, 512);
        AnsMoved = 512;
        Held->Proof.Flags = RDCUST_HANDBACK | RDCUST_TASK_ENDED;
        ClFhAdvance(21001UL);
        Complete();
    }
    CHECK(AsyncAnswers == 1 && AsyncAnswer.Status == RDCUMS_S_TIMEOUT &&
          (AsyncAnswer.Proof.Flags & RDCUST_HANDBACK) != 0 && Data[0] == 0x41 &&
          ClFhMemLive == 0, "async bridge: late read recycles its DMA buffer without copying");
    ClFhSetContext(CLFH_CTX_WORK);
    Finish(0, __LINE__);

    Make(0, 0x28, RDCUMS_DIR_IN, 512, 1500);
    StartAsync();
    if (Held != NULL) {
        kept = Held->Context;
        AnsStatus = RDCUUAS_SRB_KEPT;
        Complete();
        CHECK(AsyncAnswers == 1 && AsyncAnswer.Status == RDCUMS_S_KEPT &&
              ClFhMemLive == 1, "async bridge: KEPT preserves the DMA allocation");
        if (ClFhMemLive == 1) {
            RdcuClMemFree(kept);
        }
    }
    SubmitAnswer = RDCUCL_E_BUSY;
    AsyncAnswers = 0;
    RdcuUasMuSubmit(&Mu, &Cmd, AsyncDone, &AsyncAnswers);
    CHECK(AsyncAnswers == 1 && AsyncAnswer.Status == RDCUMS_S_ERROR &&
          AsyncAnswer.ScsiStatus == 0x08 &&
          AsyncAnswer.Proof.Flags == (RDCUST_NEVER_STARTED | RDCUST_HANDBACK),
          "async bridge: refusal carries no-start and handback proof");
    ClFhSetContext(CLFH_CTX_WORK);
    Finish(0, __LINE__);
}

static void TestAsyncLarge(void)
{
    RDCUUAS_LUN_INFO info;
    int direction;

    for (direction = RDCUMS_DIR_IN; direction <= RDCUMS_DIR_OUT; direction++) {
        Start();
        memset(&info, 0, sizeof(info));
        info.Count = 1;
        info.MaxTransfer = 0x100000;
        CommandBytes = info.MaxTransfer;
        RdcuUasMuInit(&Mu, &Host, Enter, Leave, (PVOID)&Users, &info, &Xp);
        Mu.AllocPrefix = DirtyPool;
        memset(BigData, 0x31, sizeof(BigData));
        Make(0, (UCHAR)(direction == RDCUMS_DIR_IN ? 0x28 : 0x2A), (UCHAR)direction, 0x100000, 20000);
        Cmd.Data = BigData;
        Cmd.Timed = TRUE;
        Cmd.Timing.ActiveMs = 20000;
        Cmd.Timing.DeadlineMs = RdcuClClockMs() + 40000UL;
        Cmd.Timing.Hold = TimedHold;
        Cmd.Timing.Drop = TimedDrop;
        Cmd.Timing.Handback = TimedLate;
        AsyncAnswers = 0;
        ClFhSetContext(CLFH_CTX_DEFERRED);
        ClFhMemFailAt = 1;
        RdcuUasMuSubmit(&Mu, &Cmd, AsyncDone, &AsyncAnswers);
        CHECK(AsyncAnswers == 1 && Submits == 0 && ClFhMemLive == 0 &&
              AsyncAnswer.Status == RDCUMS_S_RESOURCE &&
              AsyncAnswer.Proof.Flags == (RDCUST_NEVER_STARTED | RDCUST_HANDBACK),
              "large bridge: allocation pressure gives a no-start result and no live DMA");
        RdcuUasMuSubmit(&Mu, &Cmd, AsyncDone, &AsyncAnswers);
        CHECK(Held != NULL && Copy.Length == 0x100000 && Copy.TimeoutS == 20 &&
              Copy.Buffer != BigData && AsyncAnswers == 1, "large bridge: exact length in a private buffer");
        CHECK(PoolSize - PoolClear == (direction == RDCUMS_DIR_OUT ? Cmd.DataLength : 0),
              "large bridge: omit the clear only for the fully overwritten WRITE payload");
        if (Held != NULL) {
            if (direction == RDCUMS_DIR_IN) {
                memset(Held->Buffer, 0x37, Held->Length);
            } else {
                CHECK(memcmp(Held->Buffer, BigData, Cmd.DataLength) == 0,
                      "large bridge: the complete write is copied");
            }
            Held->Proof.Flags = RDCUST_TASK_ENDED | RDCUST_HANDBACK;
            AnsMoved = 0x100000;
            Complete();
        }
        CHECK(AsyncAnswers == 2 && AsyncAnswer.Transferred == 0x100000 && ClFhMemLive == 0 &&
              BigData[0xFFFFF] == (direction == RDCUMS_DIR_IN ? 0x37 : 0x31) && BigData[0x100000] == 0x31,
              "large bridge: a normal copy stops at the exact end and the allocation is freed");
        Cmd.DataLength++;
        RdcuUasMuSubmit(&Mu, &Cmd, AsyncDone, &AsyncAnswers);
        CHECK(AsyncAnswers == 3 && AsyncAnswer.Status == RDCUMS_S_INVALID_REQUEST && Submits == 1,
              "large bridge: a command over the negotiated maximum is refused before submit");
        if (Held != NULL) {
            Complete();
        }
        ClFhSetContext(CLFH_CTX_WORK);
        Finish(0, __LINE__);
    }
}

static union {
    double Align;
    UCHAR Bytes[0x10000 + 2048];
} Provisioned;
static int ProvisionState; /* 0 free, 1 borrowed, 2 retained */
static int ProvisionTakes, ProvisionPuts;

static void *TakeProvision(void *context, const RDCUST_TIMING *timing)
{
    CHECK(context == &ProvisionState && timing->Id == 19 && timing->Attempt == 3,
          "pooled bridge: correct reserve context and identity");
    if (ProvisionState != 0) {
        return NULL;
    }
    ProvisionTakes++;
    ProvisionState = 1;
    return Provisioned.Bytes;
}

static void PutProvision(void *memory, const RDCUST_TIMING *timing, BOOLEAN kept)
{
    CHECK(memory == Provisioned.Bytes && ProvisionState == 1 &&
          timing->Id == 19 && timing->Attempt == 3,
          "pooled bridge: exact allocation returned once");
    ProvisionPuts++;
    ProvisionState = kept ? 2 : 0;
    if (!kept) {
        memset(Provisioned.Bytes, 0xE5, sizeof(Provisioned.Bytes));
    }
}

static void StartProvisionedBridge(void)
{
    static const RDCUMS_PRIVATE ops = { TakeProvision, PutProvision };

    Start();
    Mu.IosPieceBytes = 0x10000;
    Make(0, 0x2A, RDCUMS_DIR_OUT, 0x10000, 1500);
    memset(BigData, 0x41, 0x10000);
    memset(Provisioned.Bytes, 0xE5, sizeof(Provisioned.Bytes));
    ProvisionState = ProvisionTakes = ProvisionPuts = AsyncAnswers = 0;
    Cmd.Data = BigData;
    Cmd.Timed = TRUE;
    Cmd.Timing.ActiveMs = 1500;
    Cmd.Timing.DeadlineMs = RdcuClClockMs() + 21000UL;
    Cmd.Timing.Hold = TimedHold;
    Cmd.Timing.Drop = TimedDrop;
    Cmd.Timing.Handback = TimedLate;
    Cmd.Timing.Id = 19;
    Cmd.Timing.Attempt = 3;
    Cmd.AsyncPrivate = &ops;
    Cmd.SharedData = TRUE;
    Cmd.PrivateContext = &ProvisionState;
    ClFhSetContext(CLFH_CTX_DEFERRED);
}

static void TestProvisionedRefusal(void)
{
    int stopped;

    for (stopped = 0; stopped <= 1; stopped++) {
        StartProvisionedBridge();
        NoEngine = stopped;
        SubmitAnswer = RDCUCL_E_BUSY;
        RdcuUasMuSubmit(&Mu, &Cmd, AsyncDone, &AsyncAnswers);
        CHECK(Enters == 1 && Submits == !stopped && Held == NULL &&
              AsyncAnswers == 1 &&
              AsyncAnswer.Status == (stopped ? RDCUMS_S_NO_DEVICE : RDCUMS_S_ERROR) &&
              AsyncAnswer.ScsiStatus == (stopped ? 0 : 0x08) &&
              AsyncAnswer.Proof.Flags == (RDCUST_NEVER_STARTED | RDCUST_HANDBACK),
              "pooled bridge: local and engine refusal each answer once");
        CHECK(ProvisionTakes == 1 && ProvisionPuts == 1 && ProvisionState == 0,
              "pooled bridge: each refusal returns exactly one clean block");
        ClFhSetContext(CLFH_CTX_WORK);
        Finish(0, __LINE__);
    }
}

static void TestProvisionedSize(void)
{
    StartProvisionedBridge();
    Mu.IosPieceBytes = 0x4000;
    Cmd.DataLength = Mu.IosPieceBytes + 1;
    RdcuUasMuSubmit(&Mu, &Cmd, AsyncDone, &AsyncAnswers);
    CHECK(ProvisionTakes == 0 && ProvisionPuts == 0 && Enters == 0 && Submits == 0,
          "pooled bridge: a piece over the reserve cap never borrows or submits");
    CHECK(AsyncAnswers == 1 && AsyncAnswer.Status == RDCUMS_S_INVALID_REQUEST &&
          AsyncAnswer.Proof.Flags == (RDCUST_NEVER_STARTED | RDCUST_HANDBACK),
          "pooled bridge: an oversized piece answers with no-start and handback proof");
    if (Held != NULL) {
        Held->Proof.Flags = RDCUST_HANDBACK;
        Complete();
    }
    ClFhSetContext(CLFH_CTX_WORK);
    Finish(0, __LINE__);
}

static void TestProvisionedBridge(void)
{
    int i;

    StartProvisionedBridge();
    ClFhMemFailAt = 1;
    RdcuUasMuSubmit(&Mu, &Cmd, AsyncDone, &AsyncAnswers);
    CHECK(Held != NULL && ProvisionTakes == 1 && ProvisionPuts == 0 && ClFhMemLive == 0,
          "pooled bridge: allocation fault cannot prevent a 64 KiB WRITE");
    if (Held != NULL) {
        CHECK(Copy.Length == 0x10000 &&
              Copy.Buffer == BigData && Copy.Direction == UAS_DIR_OUT &&
              BigData[0] == 0x41 && BigData[0xFFFF] == 0x41,
              "pooled bridge: the engine uses the gathered WRITE reserve directly");
        Held->Proof.Flags = RDCUST_HANDBACK | RDCUST_TASK_ENDED;
        AnsMoved = 0x10000;
        Complete();
    }
    CHECK(AsyncAnswers == 1 && AsyncAnswer.Status == RDCUMS_S_SUCCESS &&
          AsyncAnswer.Transferred == 0x10000 && ProvisionState == 0,
          "pooled bridge: clean handback returns storage before the independent answer");

    Cmd.Cdb[0] = 0x28;
    Cmd.Direction = RDCUMS_DIR_IN;
    RdcuUasMuSubmit(&Mu, &Cmd, AsyncDone, &AsyncAnswers);
    if (Held != NULL) {
        CHECK(Held->Buffer == BigData && Held->Direction == UAS_DIR_IN,
              "pooled bridge: the engine uses the READ reserve directly");
        memset(Held->Buffer, 0x42, 13);
        AnsStatus = RDCUUAS_SRB_ERROR;
        AnsMoved = 17;
        Held->Proof.Flags = RDCUST_HANDBACK | RDCUST_TASK_ENDED;
        Complete();
    }
    for (i = 0; i < 0x10000 && BigData[i] == 0; i++) {
    }
    CHECK(i == 0x10000 && AsyncAnswers == 2 && AsyncAnswer.Transferred == 17 &&
          ProvisionPuts == 2, "pooled bridge: failed short READ clears even the reported prefix");

    RdcuUasMuSubmit(&Mu, &Cmd, AsyncDone, &AsyncAnswers);
    if (Held != NULL) {
        AnsMoved = 17;
        AnsStatus = RDCUUAS_SRB_ERROR;
        Held->Proof.Flags = RDCUST_UNCERTAIN;
        Complete();
    }
    CHECK(ProvisionState == 2 && ProvisionPuts == 3 && AsyncAnswers == 3 &&
          AsyncAnswer.Status == RDCUMS_S_KEPT && AsyncAnswer.Transferred == 0,
          "pooled bridge: missing handback retains the DMA allocation");
    RdcuUasMuSubmit(&Mu, &Cmd, AsyncDone, &AsyncAnswers);
    CHECK(Held == NULL && AsyncAnswers == 4 && AsyncAnswer.Status == RDCUMS_S_TIMEOUT &&
          AsyncAnswer.Proof.Flags == (RDCUST_NEVER_STARTED | RDCUST_HANDBACK),
          "pooled bridge: a withdrawn borrow cannot fall back to a pool allocation");

    ClFhSetContext(CLFH_CTX_WORK);
    Finish(0, __LINE__);
}

static void TestProvisionedRead(void)
{
    static const struct {
        ULONG Srb, Scsi, Moved, Written, Proof, Preserved;
        BOOLEAN Expired;
        UCHAR Status;
    } cases[] = {
        { RDCUUAS_SRB_SUCCESS, 0, 0x10000, 0x10000, RDCUST_HANDBACK, 0x10000,
          FALSE, RDCUMS_S_SUCCESS },
        { RDCUUAS_SRB_DATA_OVERRUN, 0, 17, 17, RDCUST_HANDBACK, 17,
          FALSE, RDCUMS_XS_OVERRUN },
        { RDCUUAS_SRB_ERROR, 2, 0x10000, 13, RDCUST_HANDBACK, 0,
          FALSE, RDCUMS_S_ERROR },
        { RDCUUAS_SRB_SUCCESS, 2, 0x10000, 13, RDCUST_HANDBACK, 0,
          FALSE, RDCUMS_S_SUCCESS },
        { RDCUUAS_SRB_DATA_OVERRUN, 0, 17, 13, RDCUST_HANDBACK | RDCUST_UNCERTAIN, 0,
          FALSE, RDCUMS_XS_OVERRUN },
        { RDCUUAS_SRB_SUCCESS, 0, 0x10000, 13, RDCUST_HANDBACK, 0,
          TRUE, RDCUMS_S_TIMEOUT },
        { RDCUUAS_SRB_KEPT, 0, 17, 13, RDCUST_HANDBACK, 0,
          FALSE, RDCUMS_S_KEPT }
    };
    ULONG i, j;
    UCHAR want;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        StartProvisionedBridge();
        Cmd.Cdb[0] = 0x28;
        Cmd.Direction = RDCUMS_DIR_IN;
        BigData[Cmd.DataLength] = 0x6A;
        RdcuUasMuSubmit(&Mu, &Cmd, AsyncDone, &AsyncAnswers);
        CHECK(Held != NULL && Held->Buffer == BigData,
              "pooled READ: submits the side reserve");
        if (Held != NULL) {
            for (j = 0; j < Cmd.DataLength && BigData[j] == 0x41; j++) {
            }
            CHECK(j == Cmd.DataLength, "pooled READ: dirty reserve reaches DMA without a payload clear");
            memset(Held->Buffer, 0x42, cases[i].Written);
            Held->Proof.Flags = cases[i].Proof;
            AnsStatus = cases[i].Srb;
            AnsScsi = cases[i].Scsi;
            AnsMoved = cases[i].Moved;
            if (cases[i].Expired) {
                ClFhAdvance(Cmd.Timing.DeadlineMs - RdcuClClockMs());
            }
            Complete();
        }
        for (j = 0; j < Cmd.DataLength; j++) {
            want = j < cases[i].Preserved ? 0x42 : 0;
            if (cases[i].Status == RDCUMS_S_KEPT) {
                want = j < cases[i].Written ? 0x42 : 0x41;
            }
            if (BigData[j] != want) {
                break;
            }
        }
        CHECK(j == Cmd.DataLength && BigData[Cmd.DataLength] == 0x6A,
              "pooled READ: only the proven prefix survives, or DMA still owns the reserve");
        CHECK(AsyncAnswers == 1 && ProvisionPuts == 1 &&
              AsyncAnswer.Status == cases[i].Status &&
              AsyncAnswer.Transferred ==
                  ((cases[i].Expired || cases[i].Status == RDCUMS_S_KEPT) ? 0 : cases[i].Moved),
              "pooled READ: completes once with the original answer and ownership");
        ClFhSetContext(CLFH_CTX_WORK);
        Finish(0, __LINE__);
    }
}

static void TestProvisionedBabble(void)
{
    RDCUCL_AU_PIPE pipe;
    RDCUCL_XFER x;
    ULONG actual, i;
    RDCUCL_STATUS status;

    StartProvisionedBridge();
    Cmd.Cdb[0] = 0x28;
    Cmd.Direction = RDCUMS_DIR_IN;
    BigData[Cmd.DataLength] = 0x6A;
    RdcuUasMuSubmit(&Mu, &Cmd, AsyncDone, &AsyncAnswers);
    CHECK(Held != NULL, "pooled READ babble: data request submitted");
    if (Held != NULL) {
        memset(&pipe, 0, sizeof(pipe));
        memset(&x, 0, sizeof(x));
        pipe.In = TRUE;
        x.Length = Held->Length;
        x.Flags = RDCUCL_XF_SHORT_OK;
        memset(Held->Buffer, 0x42, 13);
        actual = x.Length + 1;
        status = RdcuClAuBulkEnd(&pipe, &x, RDCUCL_OK, RDCUCL_OK, &actual);
        /* Mirror the engine's data completion for this fake engine. */
        Held->Proof.Flags = RDCUST_HANDBACK | RDCUST_TASK_ENDED;
        if (status == RDCUCL_OK) {
            AnsMoved = actual;
        } else {
            AnsStatus = RDCUUAS_SRB_ERROR;
            AnsMoved = 0;
            Held->Proof.Flags |= RDCUST_UNCERTAIN;
        }
        Complete();
    }
    for (i = 0; i < Cmd.DataLength && BigData[i] == 0; i++) {
    }
    CHECK(i == Cmd.DataLength && BigData[Cmd.DataLength] == 0x6A,
          "pooled READ babble: clears the entire unproven payload");
    CHECK(AsyncAnswers == 1 && AsyncAnswer.Status == RDCUMS_S_ERROR &&
          AsyncAnswer.Transferred == 0,
          "pooled READ babble: hands up zero bytes");
    ClFhSetContext(CLFH_CTX_WORK);
    Finish(0, __LINE__);
}

static void TestProvisionedInline(void)
{
    StartProvisionedBridge();
    InlineProof = RDCUST_HANDBACK | RDCUST_TASK_ENDED;
    AnsMoved = Cmd.DataLength;
    RdcuUasMuSubmit(&Mu, &Cmd, AsyncDone, &AsyncAnswers);
    CHECK(AsyncAnswers == 1 && AsyncAnswer.Status == RDCUMS_S_SUCCESS &&
          Held == NULL && ProvisionState == 0 && ProvisionPuts == 1 &&
          Copy.Buffer == BigData,
          "pooled bridge: inline completion returns only one lease before submit unwinds");
    InlineProof = RDCUST_NEVER_STARTED | RDCUST_HANDBACK;
    AnsStatus = RDCUUAS_SRB_ABORTED;
    AnsMoved = 0;
    RdcuUasMuSubmit(&Mu, &Cmd, AsyncDone, &AsyncAnswers);
    CHECK(AsyncAnswers == 2 && AsyncAnswer.Status == RDCUMS_S_ERROR &&
          AsyncAnswer.ScsiStatus == 0x08 &&
          AsyncAnswer.Proof.Flags == InlineProof && Held == NULL &&
          ProvisionState == 0 && ProvisionPuts == 2 && BigData[0] == 0x41,
          "pooled bridge: suspend withdrawal returns one clean lease with the WRITE intact");
    ClFhSetContext(CLFH_CTX_WORK);
    Finish(0, __LINE__);
}

static void TestProvisionedSense(void)
{
    StartProvisionedBridge();
    Cmd.SharedData = FALSE;
    Cmd.Cdb[0] = 3;
    Cmd.Direction = RDCUMS_DIR_IN;
    Cmd.Data = Data;
    Cmd.DataLength = 18;
    RdcuUasMuSubmit(&Mu, &Cmd, AsyncDone, &AsyncAnswers);
    if (Held != NULL) {
        CHECK(Held->Buffer != BigData && Held->Buffer != Data && Held->Length == 18,
              "pooled bridge: REQUEST SENSE uses private scratch");
        memset(Held->Buffer, 0x70, 18);
        Held->Proof.Flags = RDCUST_HANDBACK | RDCUST_TASK_ENDED;
        AnsMoved = 18;
        Complete();
    }
    CHECK(AsyncAnswers == 1 && ProvisionState == 0 &&
          Data[0] == 0x70 && BigData[0] == 0x41 && BigData[0xFFFF] == 0x41,
          "pooled bridge: sense is copied out without changing WRITE replay bytes");
    ClFhSetContext(CLFH_CTX_WORK);
    Finish(0, __LINE__);
}

static void TestAsyncUnsent(void)
{
    ULONG proof = RDCUST_NEVER_STARTED | RDCUST_HANDBACK;
    int posted;

    Make(1, 0x2A, RDCUMS_DIR_OUT, 512, 1500);
    StartAsync();
    if (Held != NULL) {
        AnsMoved = 512;
        Complete();
    }
    AsyncAnswers = 0;
    ClFhMemFailAt = 1;
    RdcuUasMuSubmit(&Mu, &Cmd, AsyncDone, &AsyncAnswers);
    CHECK(Held == NULL && AsyncAnswers == 1 && AsyncAnswer.Status == RDCUMS_S_RESOURCE &&
          AsyncAnswer.Proof.Flags == (RDCUST_NEVER_STARTED | RDCUST_HANDBACK) &&
          AsyncAnswer.Transferred == 0 && ClFhMemLive == 0,
          "async bridge: allocation refusal is explicit and no request reaches the engine");
    ClFhSetContext(CLFH_CTX_WORK);
    Finish(0, __LINE__);

    for (posted = 0; posted < 2; posted++) {
        Make(1, 0x2A, RDCUMS_DIR_OUT, 512, 1500);
        StartAsync();
        if (Held != NULL) {
            AnsStatus = RDCUUAS_SRB_ABORTED;
            Held->Proof.Flags = RDCUST_HANDBACK |
                (posted ? RDCUST_DISPATCHED | RDCUST_UNCERTAIN : RDCUST_NEVER_STARTED);
            Complete();
        }
        CHECK(AsyncAnswers == 1 && ClFhMemLive == 0 &&
              AsyncAnswer.Status == (posted ? RDCUMS_S_ABORTED : RDCUMS_S_ERROR) &&
              AsyncAnswer.Transferred == 0 && AsyncAnswer.ScsiStatus == (posted ? 0 : 0x08) &&
              AsyncAnswer.Proof.Flags == (RDCUST_HANDBACK |
                  (posted ? RDCUST_DISPATCHED | RDCUST_UNCERTAIN : RDCUST_NEVER_STARTED)),
              "async bridge: only a proven unsent withdrawal becomes BUSY");
        ClFhSetContext(CLFH_CTX_WORK);
        Finish(0, __LINE__);
    }

    Make(1, 0x2A, RDCUMS_DIR_OUT, 512, 1500);
    StartAsync();
    if (Held != NULL) {
        AnsStatus = RDCUUAS_SRB_REQUEST_FLUSHED;
        Held->Proof.Flags = proof;
        Complete();
    }
    CHECK(AsyncAnswers == 1 && ClFhMemLive == 0 &&
          AsyncAnswer.Status == RDCUMS_S_REQUEST_FLUSHED && AsyncAnswer.ScsiStatus == 0 &&
          AsyncAnswer.Transferred == 0 && AsyncAnswer.Proof.Flags == proof,
          "async bridge: a flushed queued write returns its no-start proof");
    ClFhSetContext(CLFH_CTX_WORK);
    Finish(0, __LINE__);
}

#endif

static void TestWait(void)
{
    /* longer than one wait's bound */
    Start();
    CompleteAt = 2500;
    AnsMoved = 512;
    Make(0, 0x28, RDCUMS_DIR_IN, 512, 20000);
    Go();
    CHECK(Cmd.Status == RDCUMS_S_SUCCESS && Cmd.Transferred == 512 && Step >= 2500, "waited for across three bounds");
    Finish(0, __LINE__);
    /* cancelled with the command held: KEPT, the block the completion's */
    Start();
    CompleteAt = -1;
    CancelAt = 5;
    Make(0, 0x28, RDCUMS_DIR_IN, 512, 20000);
    Go();
    CHECK(Cmd.Status == RDCUMS_S_KEPT && Held != NULL, "cancelled with the command held: answered KEPT");
    Finish(1, __LINE__);
    if (Held != NULL) {
        ClFhSetContext(CLFH_CTX_DEFERRED);
        Complete();
        ClFhSetContext(CLFH_CTX_WORK);
    }
    CHECK(ClFhMemLive == 0, "the completion frees the abandoned block");
    CHECK(ClFhViolations() == 0, "no service called against its rules");
    /* the completion and the cancel in one step: the answer taken */
    Start();
    CompleteAt = 4;
    CancelAt = 4;
    AnsStatus = RDCUUAS_SRB_SUCCESS;
    AnsMoved = 64;
    Make(0, 0x28, RDCUMS_DIR_IN, 512, 20000);
    Go();
    CHECK(Cmd.Status == RDCUMS_S_SUCCESS && Cmd.Transferred == 64, "completed before the cancel was seen: the answer taken");
    Finish(0, __LINE__);
}

static void TestBulkMemory(void)
{
    UCHAR actual[96], expected[96];
    unsigned int src, dst, len, i;

    for (src = 0; src < 8; src++) {
        for (dst = 0; dst < 8; dst++) {
            for (len = 0; len <= 67; len++) {
                for (i = 0; i < sizeof(actual); i++) {
                    actual[i] = expected[i] = (UCHAR)(3 * i + 1);
                }
                for (i = 0; i < len; i++) {
                    expected[dst + i] = expected[src + i];
                }
                RdcuClUtCopy(actual + dst, actual + src, len);
                CHECK(memcmp(actual, expected, sizeof(actual)) == 0,
                      "forward copy matches byte loop, including overlap and all tails");
                for (i = 0; i < len; i++) {
                    expected[dst + i] = 0x7A;
                }
                RdcuClUtSet(actual + dst, 0x7A, len);
                CHECK(memcmp(actual, expected, sizeof(actual)) == 0,
                      "bulk fill respects value, alignment and bounds");
            }
        }
    }
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuasmtBody)
{
    TestBulkMemory();
    TestInit();
    TestRequest();
    TestAnswers();
    TestUntimedWriteProof();
    TestRefused();
    TestWait();
#if defined(RDCUMS_S_ISOLATED)
    TestAsyncPool();
    TestAsyncBridge();
    TestAsyncLarge();
    TestAsyncUnsent();
    TestLocalAtaProof();
    TestProvisionedBridge();
    TestProvisionedRead();
    TestProvisionedBabble();
    TestProvisionedSense();
    TestProvisionedInline();
    TestProvisionedRefusal();
    TestProvisionedSize();
    TestScopedWait();
    TestQualificationBusy();
    TestQualificationWait();
    TestScopedAdmissionAndData();
    TestScopedCompletion();
#endif
    printf("rdcuasmt: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
