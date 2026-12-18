/*
 * rdcumsit.c - the host test of the storage upper side to the I/O
 * Supervisor (design record 0034, section 3): rdcumsip.c, the pure part,
 * rdcumsib.c, the bridge's pure part (section 2.12), and rdcumsis.c, the
 * side, over a fake of the system, the port driver file and the I/O
 * Supervisor (the side's environment) and a fake unit core of the test's.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define RDCU_IOTR_TEST
#include "rdcumsis.h"
#include "rdcumsdk.h"
#include "rdcumsib.h"
#include "rdcuiotr.h"

#if defined(_MSC_VER) && _MSC_VER == 1200
/* The gate vectors call its inline functions repeatedly. MSVC 6 may
   leave calls out of line in the optimized host leg. */
#pragma warning(disable: 4710)
#endif

#ifndef RDCU_IV_PUBLISH_MODE
#define RDCU_IV_PUBLISH_MODE 1
#endif

#ifdef RDCU_IOS_PERF
static ULONG PerfPieces[2], PerfBytes[2], PerfUrbs[2], PerfDone[2];
static ULONG PerfEvents[RDCU_IP_EVENTS];

static int PerfEnabled = 1;
/* Zero: timing inactive, as before. Otherwise the clock IOS timing reads. */
static RDCU_IOTICK PerfClock;
static ULONG GapCount[RDCU_IOT_PHASES];
static RDCU_IOTICK GapLast[RDCU_IOT_PHASES];
int RdcuIoPerfActive(void) { return PerfEnabled; }
#ifdef RDCU_IP_PREAMBLE
#define RdcuMsIsDpc() RdcuMsIsTimedDpc(RDCU_IP_PRE_DPC)
static int PreambleClock, PreambleSamples, PreambleClockCalls, PreambleTimerCalls;
static RDCU_IOT_PREAMBLE LastPreamble;
static RDCU_IOTICK PreambleDoneStart, PreambleDoneEnd;

void RdcuIoPerfPreamble(const RDCU_IOT_PREAMBLE *Turn)
{
    PreambleSamples++;
    LastPreamble = *Turn;
}
#endif
RDCU_IOTICK RdcuIoTrNow(void)
{
#ifdef RDCU_IP_PREAMBLE
    if (PreambleClock) {
        PreambleClockCalls++;
        return PerfClock++;
    }
#endif
    return PerfClock;
}
LONG RdcuIoTrDepth(void) { return 0; }
void RdcuIoTrIop(int change) { (void)change; }
void RdcuIoTrSpan(ULONG phase, RDCU_IOTICK start, RDCU_IOTICK end)
{
#ifdef RDCU_IP_PREAMBLE
    if (PreambleClock && phase == RDCU_IOT_DONE) {
        PreambleDoneStart = start;
        PreambleDoneEnd = end;
    }
#endif
    (void)phase; (void)start; (void)end;
}
void RdcuIoTrGap(ULONG phase, RDCU_IOTICK start, RDCU_IOTICK end)
{
    if (start != 0 && end >= start) {
        GapCount[phase]++;
        GapLast[phase] = end - start;
    }
}
void RdcuIoTrSample(ULONG phase, RDCU_IOTICK ticks)
{
    (void)phase; (void)ticks;
}
void RdcuIoTrTurn(ULONG kind, RDCU_IOTICK start, ULONG items,
                 ULONG done, ULONG budget, int depth)
{
    (void)kind; (void)start; (void)items; (void)done; (void)budget; (void)depth;
}
void RdcuIoPerfEvent(ULONG event)
{
    PerfEvents[event]++;
}
void RdcuIoPerfPiece(int write, ULONG bytes)
{
    PerfPieces[write]++;
    PerfBytes[write] += bytes;
}
void RdcuIoPerfPieceDone(int write, ULONG urbs, const RDCU_IOT_SPLIT *split)
{
    (void)split;
    PerfDone[write]++;
    PerfUrbs[write] += urbs;
}
#endif

static int checks;
static int failures;

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL: %s\n", what);
    }
}

/* Continuing with a recycled transport buffer would corrupt the fake. */
static void CheckTransportPinned(const RDCUMS_IS_REC *rec, unsigned int count, const char *what)
{
    int pinned = rec->InUse == count;

    check(pinned, what);
    if (!pinned) {
        exit(EXIT_FAILURE);
    }
}

/* ------------------------------------------------------------------ */
/* The fake unit core                                                 */
/* ------------------------------------------------------------------ */

struct _RDCUMS_UNIT {
    RDCUMS_UNIT_INFO Info;
    ULONG PollMs;
    ULONG PollFlags;
    int Polled;
};

#define MAX_REQ 32
static RDCUMS_REQ *reqs[MAX_REQ];       /* submitted, not yet completed */
static int nreq;
static int submits;
static int workerStalled;
static RDCUMS_REQ *asyncReq;
static int asyncSubmits;
static void *asyncBridge;
static int asyncBusy;
static RDCUCL_STATUS submitAnswer;
static int lockHeld;
static int badLockCalls;                /* a call made with the side's lock held */

static ULONG fakeWakeGeneration;

static ULONG QualifyGeneration;
static RDCUMS_INST *QualifyInst;
static void (*QualifyRelease)(RDCUMS_INST *, ULONG);

BOOLEAN RdcuMsStartQualification(RDCUMS_INST *Inst, ULONG Generation,
                                 void (*Released)(RDCUMS_INST *, ULONG))
{
    QualifyInst = Inst;
    QualifyGeneration = Generation;
    QualifyRelease = Released;
    return TRUE;
}

ULONG RdcuMsUnitWakeGeneration(RDCUMS_UNIT *Unit)
{
    (void)Unit;
    return fakeWakeGeneration;
}

void RdcuMsUnitLimitXfer(RDCUMS_UNIT *Unit, ULONG Bytes)
{
    Unit->Info.MaxXfer = Bytes;
}

void RdcuMsUnitInfo(RDCUMS_UNIT *Unit, RDCUMS_UNIT_INFO *Out)
{
    *Out = Unit->Info;
}

static void (*submitHook)(void);         /* run once inside the next submission */
static int asyncInline;

RDCUCL_STATUS RdcuMsSubmit(RDCUMS_INST *Inst, RDCUMS_REQ *Req)
{
    (void)Inst;
    if (lockHeld) {
        badLockCalls++;
    }
    if (submitHook != NULL) {
        void (*h)(void) = submitHook;
        submitHook = NULL;
        h();
    }
    submits++;
    if (submitAnswer != RDCUCL_OK) {
        return submitAnswer;
    }
    if ((Req->Flags & RDCUMS_RQ_ASYNC_DISK) != 0) {
        if (asyncBusy) {
            return RDCUCL_E_BUSY;
        }
        check(asyncReq == NULL, "fake DPC: at most one disk piece in flight");
        asyncReq = Req;
        asyncSubmits++;
        if (Req->AsyncPrivate != NULL) {
            asyncBridge = Req->AsyncPrivate->Take(Req->Context, &Req->Timing);
            check(asyncBridge != NULL, "fake DPC: pooled submit has private bridge storage");
        }
        (void)Req->Timing.TryDispatch(Req->Timing.Context);
        if (asyncInline) {
            asyncReq = NULL;
            if (asyncBridge != NULL) {
                Req->AsyncPrivate->Put(asyncBridge, &Req->Timing, FALSE);
                asyncBridge = NULL;
            }
            Req->Status = RDCUMS_S_SUCCESS;
            Req->Transferred = Req->DataLength;
            Req->Proof.Flags = RDCUST_HANDBACK | RDCUST_TASK_ENDED;
            Req->Complete(Req);
        }
        return RDCUCL_OK;
    }
    if ((Req->Flags & RDCUMS_RQ_TIMED) != 0 &&
        Req->Timing.TryDispatch != NULL && !workerStalled) {
        (void)Req->Timing.TryDispatch(Req->Timing.Context);
    }
    if (nreq < MAX_REQ) {
        if ((Req->Flags & RDCUMS_RQ_CONTINUE_IO) != 0) {
            memmove(reqs + 1, reqs, nreq * sizeof(reqs[0]));
            reqs[0] = Req;
            nreq++;
        } else {
            reqs[nreq++] = Req;
        }
    }
    return RDCUCL_OK;
}

void RdcuMsSetPoll(RDCUMS_UNIT *Unit, ULONG Ms, ULONG Flags)
{
    Unit->Polled = 1;
    Unit->PollMs = Ms;
    Unit->PollFlags = Flags;
}

/* The next request in core queue order. */
static RDCUMS_REQ *Take(void)
{
    RDCUMS_REQ *q;
    int i;

    if (nreq == 0) {
        return NULL;
    }
    q = reqs[0];
    for (i = 1; i < nreq; i++) {
        reqs[i - 1] = reqs[i];
    }
    nreq--;
    return q;
}

static void CompleteReq(RDCUMS_REQ *q, UCHAR status, UCHAR scsi, const UCHAR *sense, ULONG transferred)
{
    if (q == NULL) {
        check(0, "completion: expected a pending core request");
        exit(EXIT_FAILURE);
    }
    q->Status = status;
    q->ScsiStatus = scsi;
    q->SenseLength = 0;
    if (sense != NULL) {
        memcpy(q->Sense, sense, 18);
        q->SenseLength = 18;
        q->Status |= RDCUMS_S_SENSE_VALID;
    }
    q->Transferred = transferred;
    q->Complete(q);
}

/* ------------------------------------------------------------------ */
/* The fake environment                                               */
/* ------------------------------------------------------------------ */

#define MAX_IO 64
static RDCUMS_IS_IO *ingress[MAX_IO];
static int nin;
static int kicks;
static long allocs;
static unsigned long allocCalls;
static int childFail;
static int childAsks;
static int unchilds;
/* The fake system's children (section 2.12): one for each Child the side
   asks, loaded by Load (the I/O Supervisor's events for its devnode, as the
   port driver file passes them), told gone by Unchild and ended by Drop
   (the DCB unconfigured, the child device deleted). */
typedef struct FakeKid {
    RDCUMS_IS_REC *Rec;
    unsigned int Kind, Number;
    int Present, Loaded, Gone;
} FAKE_KID;
#define MAX_KID 16
static FAKE_KID kids[MAX_KID];
static int nkid;
static int ddbs;
static unsigned long lastDevNode;
static int insertFail;
static int inserts;                     /* calldowns inserted (not those already held) */
#if defined(RDCUMS_WD_BOOT)
static int bootConfig;
#endif
/* What the fake I/O Supervisor sends for a devnode: */
#define REG_REAL_CONFIG 0               /* the DCB made from the inquiry DCB, then configured */
#define REG_INQ_CONFIG  1               /* the inquiry DCB configured, the DCB made after */
#define REG_NO_CONFIG   2               /* the DCB made, no AEP_CONFIG_DCB for it */
#define REG_NO_INQUIRY  3               /* no AEP_DEVICE_INQUIRY */
#define REG_UNIT_ONE    4               /* an inquiry of unit 1 alone */
static int regMode;
static int noMoreSeen;                  /* the inquiry after the unit answered NO_MORE_DEVICES */
static int ddbFail;
static struct _RDCUMS_UNIT *leaveInside;    /* a unit that leaves inside its devnode's events */
static int traces;
static int biosMatch;
static int logs;
static int pauses;
static long allocBase;

typedef struct FakeDcb {
    RDCUMS_IP_DCB F;
    RDCUMS_IS_REC *Rec;
    int Filled, Inserted, Unconfigured;
    void *Ddb;
    unsigned int Lgn;
    unsigned long SizeLow, SizeHigh;
    int Writeable;
    int Sized;
    unsigned long Drives;
} FAKE_DCB;
static FAKE_DCB dcbs[8];
static int ndcb;
static FAKE_DCB inqDcb;                 /* the fake I/O Supervisor's inquiry DCB */

#define MAX_DONE 64
static unsigned int doneStatus[MAX_DONE];
static RDCUMS_IS_IO *doneIo[MAX_DONE];
static int ndone;
static void (*doneHook)(RDCUMS_IS_IO *Io);

static int lockOwned;

static void FLock(void)
{
    lockOwned++;
    if (lockHeld) {
        badLockCalls++;
    }
    lockHeld = 1;
}
/* sweepAtUnlock: the side's DPC run at each release of its lock, as a DPC
   may run as soon as the lock no longer holds the processor at
   DISPATCH_LEVEL (not inside a DPC already) */
static int sweepAtUnlock;
static void (*watchAtUnlock)(void);
static int inDpc;
static int unlocksToHold;
static void (*unlockHold)(void);
static RDCUMS_REQ *holdRequest;
static void FUnlock(void)
{
    lockHeld = 0;
    if (watchAtUnlock != NULL) {
        watchAtUnlock();
    }
    if (unlocksToHold > 0 && --unlocksToHold == 0) {
        check(unlockHold != NULL, "an armed unlock hold has its routine");
        if (unlockHold != NULL) {
            unlockHold();
        }
    }
    if (sweepAtUnlock && !inDpc) {
        inDpc = 1;
        RdcuMsIsDpc();
        inDpc = 0;
    }
    lockOwned--;
}
static void (*pushHook)(RDCUMS_IS_IO *Io);
static void (*dispatchHook)(void);
static void (*publishedHook)(void);
static unsigned long nowMs;
static RDCUMS_IS_IO *stoppedIngress[MAX_IO];
static int nstopped;
static RDCUMS_IS_IO *directPublished;
static void FPush(RDCUMS_IS_IO *Io, int Stopped, int Timed)
{
    if (pushHook != NULL) {
        pushHook(Io);
    }
    if (Stopped) {
        check(nstopped < MAX_IO, "stopped ingress fits");
        if (nstopped < MAX_IO) {
            stoppedIngress[nstopped++] = Io;
        }
    } else if (nin < MAX_IO) {
        if (Timed) {
            Io->AcceptedMs = nowMs;
            /* Model a dispatch requested just after the clock sample.
               The protected modes defer it until the IOP is visible. */
#if RDCU_IV_PUBLISH_MODE == 0
            if (dispatchHook != NULL) {
                dispatchHook();
            }
#endif
        }
        ingress[nin++] = Io;
        directPublished = Io;
#if RDCU_IV_PUBLISH_MODE != 0
        if (Timed && dispatchHook != NULL) {
            dispatchHook();
        }
#endif
    }
    if (publishedHook != NULL) {
        publishedHook();
    }
}
static RDCUMS_IS_IO *FPop(RDCUMS_IS_REC *Rec)
{
    RDCUMS_IS_IO *io;
    int i;

    if (Rec == NULL) {
#ifdef RDCU_IP_PREAMBLE
        if (PreambleClock) {
            PerfClock += 30;
        }
#endif
        if (nstopped == 0) {
            return NULL;
        }
        io = stoppedIngress[0];
        --nstopped;
        memmove(stoppedIngress, stoppedIngress + 1, nstopped * sizeof(stoppedIngress[0]));
        return io;
    }
    for (i = 0; i < nin; i++) {
        if (ingress[i]->Rec == Rec) {
            io = ingress[i];
            while (++i < nin) {
                ingress[i - 1] = ingress[i];
            }
            nin--;
            return io;
        }
    }
    return NULL;
}
static RDCUMS_DPC_GATE *wakeGate;
static void FKick(void)
{
    kicks++;
    if (wakeGate != NULL) {
        (void)RdcuMsDkPublish(wakeGate, 0);
    }
}
static int rawKicks;
static void FKickRaw(void)
{
    kicks++;
    rawKicks++;
    if (wakeGate != NULL) {
        (void)RdcuMsDkPublish(wakeGate, 1);
    }
}
static void (*afterFinalScan)(void);
static int rawScansToFinal;

static void FScanRaw(void)
{
    if (rawScansToFinal > 0) {
        rawScansToFinal--;
    }
#ifdef RDCU_IP_PREAMBLE
    if (PreambleClock) {
        PerfClock += 10;
    }
#endif
    if (wakeGate != NULL) {
        RdcuMsDkScanRaw(wakeGate);
    }
}
/* The VxD part's Inline over the same gate: inlineDeferred stands for a
   completion in a DPC (a drain's work-context completion leaves it 0). */
static int inlineDeferred;
static int inlineTurns;
static int inlineDepth;
static int inlineMaxDepth;
static int inlineNext;
static int FInline(void)
{
    int more;

    if (lockHeld) {
        badLockCalls++;
    }
    if (!inlineDeferred || wakeGate == NULL || !RdcuMsDkInline(wakeGate)) {
        return 0;
    }
    inlineTurns++;
    if (++inlineDepth > inlineMaxDepth) {
        inlineMaxDepth = inlineDepth;
    }
#ifdef RDCU_IP_PREAMBLE
    if (PreambleClock) {
        PerfClock += 40;
    }
    more = RdcuMsIsTimedDpc(RDCU_IP_PRE_INLINE);
#else
    more = RdcuMsIsDpc();
#endif
    inlineNext = RdcuMsDkEnd(wakeGate, more);
    inlineDepth--;
    return 1;
}
#define FAKE_DISPATCH_LEVEL 2
static int directMode;
static int directCalls;
static int directTurns;
static int directNext;
static int directIrql;
static int directRaises;
static int turnDepth;
static int turnMaxDepth;

static int FCalldown(ULONG kind)
{
    int more;

    if (++turnDepth > turnMaxDepth) {
        turnMaxDepth = turnDepth;
    }
#ifdef RDCU_IP_PREAMBLE
    more = RdcuMsIsTimedDpc(kind);
#else
    (void)kind;
    more = RdcuMsIsDpc();
#endif
    turnDepth--;
    return more;
}

static int FDirect(ULONG top)
{
    int previous = directIrql;
    int entered;

    (void)top;

    if (directMode == 0) {
        return 0;
    }
    directCalls++;
    check(directPublished != NULL, "direct: the IOP is already published");
    if (directPublished != NULL) {
        check(directPublished->Rec->Calls == 0, "direct: the last call pin has dropped");
        directPublished = NULL;
    }
    if (lockOwned != 0 || previous > FAKE_DISPATCH_LEVEL ||
        (directMode == 1 && previous != FAKE_DISPATCH_LEVEL)) {
        return 0;
    }
    entered = RdcuMsDkInline(wakeGate);
    if (entered) {
        if (previous < FAKE_DISPATCH_LEVEL) {
            directRaises++;
            directIrql = FAKE_DISPATCH_LEVEL;
        }
        directTurns++;
        directNext = RdcuMsDkEnd(wakeGate, FCalldown(RDCU_IP_PRE_DIRECT));
    }
    directIrql = previous;
    return entered;
}
static long FInc(long *p) { return ++*p; }
static long FDec(long *p) { return --*p; }
static int allocFail;
static unsigned long failAllocCall;
static unsigned long allocLimit;
/* Each block has its size before it; a freed block is filled with EEh and
   kept until the end of the run, so that a value read from it after its
   free shows as EEh bytes rather than as whatever was there. */
typedef union FakeHead {
    unsigned long N;
    double Align;
    void *P;
} FAKE_HEAD;
#define MAX_GRAVE 4096
static void *grave[MAX_GRAVE];
static int ngrave;
static ULONG allocBytes;
/* uncleared, as pool is */
static void *FAlloc(unsigned long n)
{
    FAKE_HEAD *h;
    allocCalls++;
    if (allocFail || allocCalls == failAllocCall || (allocLimit != 0 && n > allocLimit)) {
        return NULL;
    }
    h = (FAKE_HEAD *)malloc(sizeof(FAKE_HEAD) + n);
    if (h == NULL) {
        return NULL;
    }
    h->N = n;
    allocs++;
    allocBytes += n;
    memset(h + 1, 0xA5, n);
    return h + 1;
}
static void FFree(void *p)
{
    FAKE_HEAD *h = (FAKE_HEAD *)p - 1;
    allocs--;
    allocBytes -= h->N;
    memset(p, 0xEE, h->N);
    if (ngrave < MAX_GRAVE) {
        grave[ngrave++] = h;
    } else {
        free(h);
    }
}
static void FPause(void)
{
    /* a wait that never ends is a failure, not a hang */
    if (++pauses > 1000) {
        printf("FAIL: the removal waits for ever\n");
        exit(1);
    }
}
static int FChild(RDCUMS_IS_REC *Rec, void *Fe, unsigned int Kind, unsigned int Number)
{
    (void)Fe;
    if (lockHeld) { badLockCalls++; }
    childAsks++;
    if (childFail || nkid >= MAX_KID) {
        return 1;
    }
    kids[nkid].Rec = Rec;
    kids[nkid].Kind = Kind;
    kids[nkid].Number = Number;
    kids[nkid].Present = 1;
    kids[nkid].Loaded = 0;
    kids[nkid].Gone = 0;
    nkid++;
    return 0;
}
static void FUnchild(RDCUMS_IS_REC *Rec)
{
    int i;
    if (lockHeld) { badLockCalls++; }
    unchilds++;
    for (i = 0; i < nkid; i++) {
        if (kids[i].Rec == Rec && kids[i].Present && !kids[i].Gone) {
            kids[i].Present = 0;
            return;
        }
    }
}
static unsigned int Aer(unsigned int func, void *dcb, RDCUMS_IS_REC *rec, unsigned int unit, void **ddb)
{
    RDCUMS_IS_AEP a;
    unsigned int r;

    memset(&a, 0, sizeof(a));
    a.Func = func;
    a.Dcb = dcb;
    a.Rec = rec;
    a.Unit = unit;
    a.Lgn = 0x13;
    a.Ddb = ddb != NULL ? *ddb : NULL;
    a.DevNode = func == RDCUMS_IS_AEP_INITIALIZE ? 0xD0000000UL + (unsigned long)unit : 0;
    a.Unit = func == RDCUMS_IS_AEP_INITIALIZE ? 0 : unit;
    r = RdcuMsIsAer(&a);
    if (ddb != NULL) {
        *ddb = a.Ddb;
    }
    return r;
}

static void *ddbStore;
static int ddbMem[64];
/* The fake I/O Supervisor's events for a child's devnode (the port driver
   file's registration taken; 95 DDK STORAGE.DOC, "Port Registration"):
   AEP_INITIALIZE of the devnode, then AEP_DEVICE_INQUIRY on an inquiry DCB
   until NO_MORE_DEVICES, a DCB made and configured for the unit answered,
   as regMode says. The devnode's number is the child's index. */
static void FLoadChild(int k)
{
    void *ddb = NULL;
    unsigned int r;
    FAKE_DCB *real;
    RDCUMS_IS_REC *rec = kids[k].Rec;
    if (lockHeld) { badLockCalls++; }
    kids[k].Loaded = 1;
    if (ddbFail) {
        check(Aer(RDCUMS_IS_AEP_INITIALIZE, NULL, rec, (unsigned int)k, &ddb) == RDCUMS_IS_AEP_FAILURE && ddb == NULL,
              "load: AEP_INITIALIZE refused with no DDB");
        return;
    }
    check(Aer(RDCUMS_IS_AEP_INITIALIZE, NULL, rec, (unsigned int)k, &ddb) == RDCUMS_IS_AEP_SUCCESS && ddb != NULL,
          "load: the devnode's AEP_INITIALIZE gives a DDB");
    ddbStore = ddb;
    {
        void *again = NULL;
        check(Aer(RDCUMS_IS_AEP_INITIALIZE, NULL, rec, (unsigned int)k, &again) == RDCUMS_IS_AEP_FAILURE &&
              again == NULL, "load: the same devnode asked again refused");
    }
    if (regMode == REG_NO_INQUIRY) {
        return;
    }
    memset(&inqDcb, 0, sizeof(inqDcb));
    if (regMode == REG_UNIT_ONE) {
        check(Aer(RDCUMS_IS_AEP_DEVICE_INQUIRY, &inqDcb, NULL, 1, &ddb) == RDCUMS_IS_AEP_NO_MORE_DEVICES &&
              !inqDcb.Filled, "load: an inquiry of unit 1 not answered with the unit");
        return;
    }
    r = Aer(RDCUMS_IS_AEP_DEVICE_INQUIRY, &inqDcb, NULL, 0, &ddb);
    if (r == RDCUMS_IS_AEP_SUCCESS && ndcb < 8) {
        real = &dcbs[ndcb++];
        if (regMode == REG_INQ_CONFIG) {
            check(Aer(RDCUMS_IS_AEP_CONFIG_DCB, &inqDcb, inqDcb.Rec, 0, &ddb) ==
                  (insertFail ? RDCUMS_IS_AEP_FAILURE : RDCUMS_IS_AEP_SUCCESS), "load: the inquiry DCB configured");
            *real = inqDcb;
        } else {
            *real = inqDcb;
            if (regMode == REG_REAL_CONFIG) {
                check(Aer(RDCUMS_IS_AEP_CONFIG_DCB, real, real->Rec, 0, &ddb) ==
                      (insertFail ? RDCUMS_IS_AEP_FAILURE : RDCUMS_IS_AEP_SUCCESS), "load: its DCB configured");
                check(Aer(RDCUMS_IS_AEP_CONFIG_DCB, real, real->Rec, 0, &ddb) ==
                      (insertFail ? RDCUMS_IS_AEP_FAILURE : RDCUMS_IS_AEP_SUCCESS), "load: configured again");
            }
        }
        if (leaveInside != NULL) {
            RdcuMsIsSide.Left(NULL, leaveInside);
        }
        r = Aer(RDCUMS_IS_AEP_DEVICE_INQUIRY, &inqDcb, NULL, 1, &ddb);
    }
    noMoreSeen = r == RDCUMS_IS_AEP_NO_MORE_DEVICES;
    check(Aer(RDCUMS_IS_AEP_BOOT_COMPLETE, NULL, NULL, 0, NULL) == RDCUMS_IS_AEP_SUCCESS,
          "load: AEP_BOOT_COMPLETE answered success");
}
static void *FCreateDdb(unsigned long DevNode)
{
    if (ddbFail) {
        return NULL;
    }
    lastDevNode = DevNode;
    /* a DDB of its own for each devnode */
    return &ddbMem[ddbs++ % 64];
}
static void FFillDcb(void *Dcb, const RDCUMS_IP_DCB *F, RDCUMS_IS_REC *Rec)
{
    FAKE_DCB *d = (FAKE_DCB *)Dcb;
    d->F = *F;
    d->Rec = Rec;
    d->Filled = 1;
}
static void FSizeDcb(void *Dcb, unsigned long Low, unsigned long High, int Writeable)
{
    FAKE_DCB *d = (FAKE_DCB *)Dcb;
    d->SizeLow = Low;
    d->SizeHigh = High;
    d->Writeable = Writeable;
    d->Sized++;
}
static int FInsert(void *Dcb, void *Ddb, unsigned int Lgn)
{
    FAKE_DCB *d = (FAKE_DCB *)Dcb;
    if (lockHeld) { badLockCalls++; }
    if (d->Inserted) {
        return 0;
    }
    if (insertFail) {
        return 1;
    }
    d->Inserted = 1;
#if defined(RDCUMS_WD_BOOT)
    /* Model the boot calldown installed by the VxD side at CONFIG_DCB. */
    if (d->Rec != NULL && RdcuMsWdBootMatch(d->Rec) != NULL) {
        d->Rec->BootPin = 1;
    }
#endif
    d->Ddb = Ddb;
    d->Lgn = Lgn;
    inserts++;
    return 0;
}
/* leaveInBios: the unit leaves inside its inquiry, between the side's
   first look at its record and its answer (the BIOS walk), the DPC run at
   each release of the lock */
static struct _RDCUMS_UNIT *leaveInBios;
static int bioses;
static int FBios(const RDCUMS_UNIT_INFO *U)
{
    (void)U;
    bioses++;
    if (leaveInBios != NULL) {
        struct _RDCUMS_UNIT *u = leaveInBios;
        leaveInBios = NULL;
        sweepAtUnlock = 1;
        RdcuMsIsSide.Left(NULL, u);
        sweepAtUnlock = 0;
    }
    return biosMatch;
}
static void FDone(RDCUMS_IS_IO *Io)
{
    if (lockHeld) { badLockCalls++; }
    if (ndone < MAX_DONE) {
        doneStatus[ndone] = Io->IorStatus;
        doneIo[ndone] = Io;
        ndone++;
    }
    if (doneHook != NULL) {
        void (*h)(RDCUMS_IS_IO *) = doneHook;
        doneHook = NULL;
        h(Io);
    }
}
static int holdNotes, holdChanges, holdReleases;
static unsigned long holdDrained, holdOther;
static int callbackAges, callbackStatuses;
static unsigned long callbackAge, callbackStatus;

static void FLog(const char *What, unsigned long A, unsigned long B)
{
    (void)A;
    logs++;
    if (strstr(What, "callback age") != NULL) {
        callbackAges++;
        callbackAge = B;
    }
    if (strstr(What, "callback IOR/SRB") != NULL) {
        callbackStatuses++;
        callbackStatus = B;
    }
    if (strstr(What, "removal still held") != NULL) {
        holdNotes++;
    }
}
static unsigned long traceA, traceB;
static void FTrace(const char *What, unsigned long A, unsigned long B)
{
    traceA = A;
    traceB = B;
    traces++;
    if (strstr(What, "hold drive %lu query") != NULL) {
        holdChanges++;
    }
    if (strstr(What, "hold released") != NULL) {
        holdReleases++;
    }
    if (strstr(What, "hold 17h answers") != NULL) {
        holdDrained = A;
        holdOther = B;
    }
}

static unsigned long rearms;
static unsigned long FNow(void)
{
    /* Once the dispatch loop has checked raw ingress again, the next
       locked clock read in these fixtures is the final watchdog scan. */
    if (afterFinalScan != NULL && rawScansToFinal == 0 && lockHeld) {
        unlockHold = afterFinalScan;
        unlocksToHold = 1;
        afterFinalScan = NULL;
    }
    return nowMs;
}
static void FRearm(void *Iop)
{
    int i;

    (void)Iop;
    rearms++;
    for (i = 0; i < nkid; i++) {
        if (kids[i].Present) {
            const RDCUMS_IS_IO *io = kids[i].Rec->Given;

            if (io != NULL && io->GivenNext == io) {
                check(0, "submit: the live IOP must not link to itself");
                exit(EXIT_FAILURE);
            }
        }
    }
}

static int refillQueued;
static void FQueueWork(void) { refillQueued = 1; }
static void RunRefill(void)
{
    if (refillQueued) {
        refillQueued = 0;
        RdcuMsIsWork();
    }
}

static unsigned long retryPauseMs;
static void (*retryPauseHook)(void);
static void FRetryPause(unsigned long Ms)
{
    if (lockHeld || inDpc) {
        badLockCalls++;
    }
    retryPauseMs += Ms;
    nowMs += Ms;
    if (retryPauseHook != NULL) {
        retryPauseHook();
    }
}

static unsigned long busyUntil;
#if defined(RDCUMS_WD_BOOT)
static int bootKeep;
#endif
static int volumeQueries[26];
static int driveReads;

static unsigned long FDrives(const void *Dcb)
{
    if (lockHeld) { badLockCalls++; }
    driveReads++;
    return ((const FAKE_DCB *)Dcb)->Drives;
}

static long FQueryVolume(unsigned int Drive)
{
    if (lockHeld || inDpc) { badLockCalls++; }
    if (Drive >= 26U) {
        check(0, "volume query: drive index is out of range");
        exit(EXIT_FAILURE);
    }
    volumeQueries[Drive]++;
    if (Drive == 4 && nowMs < busyUntil) {
        return nowMs == 0 ? 1 : -1;
    }
    return 0;
}

static RDCUMS_IS_ENV env = {
    FLock, FUnlock, FPush, FPop, FKick, FInc, FDec, FAlloc, FFree, FPause,
    FChild, FUnchild, FCreateDdb, FFillDcb, FSizeDcb, FInsert,
    FBios, FDone, FLog, FTrace, FNow, FRearm, FQueueWork, FRetryPause,
    FDrives, FQueryVolume, FKickRaw, FScanRaw, FInline, FDirect
};

/* The I/O Supervisor loads the port driver file for every present child
   not yet loaded. */
static void Load(void)
{
    int i;
    for (i = 0; i < nkid; i++) {
        if (kids[i].Present && !kids[i].Loaded && !kids[i].Gone) {
            FLoadChild(i);
        }
    }
}

/* A child told gone ended by the system: its configured DCBs unconfigured
   by the I/O Supervisor (Unconfig), its device deleted (Gone), in the
   order asked: UnconfigFirst 1, the DCB first. Nothing of the record is
   read after. */
static void EndKid(int k, int Unconfig, int Gone)
{
    RDCUMS_IS_REC *rec = kids[k].Rec;
    int i;
    if (Unconfig) {
        for (i = 0; i < ndcb; i++) {
            if (dcbs[i].Rec == rec && dcbs[i].Inserted && !dcbs[i].Unconfigured) {
                dcbs[i].Unconfigured = 1;
                check(Aer(RDCUMS_IS_AEP_PEND_UNCONFIG_DCB, &dcbs[i], rec, 0, NULL) == RDCUMS_IS_AEP_SUCCESS &&
                      Aer(RDCUMS_IS_AEP_UNCONFIG_DCB, &dcbs[i], rec, 0, NULL) == RDCUMS_IS_AEP_SUCCESS,
                      "drop: the DCB unconfigured");
            }
        }
    }
    if (Gone && !kids[k].Gone) {
        kids[k].Gone = 1;
        RdcuMsIsChildGone(rec);
    }
}

/* Every child told gone ended, the DCB first, then the side's DPC. */
static void Drop(void)
{
    int i;
    for (i = 0; i < nkid; i++) {
        if (!kids[i].Present && !kids[i].Gone) {
            EndKid(i, 1, 1);
        }
    }
    RdcuMsIsDpc();
}

static void Reset(void)
{
    afterFinalScan = NULL;
    rawScansToFinal = 0;
    RdcuMsIsInit(&env, 1);
    wakeGate = NULL;
    inlineDeferred = 0; inlineTurns = 0; inlineDepth = 0; inlineMaxDepth = 0;
    inlineNext = -1;
    directMode = directCalls = directTurns = directIrql = directRaises = 0;
    turnDepth = turnMaxDepth = rawKicks = 0;
    directNext = -1;
    directPublished = NULL;
    asyncReq = NULL; asyncBridge = NULL; asyncSubmits = 0; asyncBusy = 0; asyncInline = 0;
    nreq = 0; submits = 0; workerStalled = 0; submitAnswer = RDCUCL_OK;
    nin = 0; nstopped = 0; kicks = 0; childFail = 0; childAsks = 0; unchilds = 0; nkid = 0; ddbs = 0; lastDevNode = 0;
    memset(kids, 0, sizeof(kids));
    insertFail = 0; inserts = 0; regMode = REG_REAL_CONFIG; noMoreSeen = 0;
    traces = 0; ddbFail = 0; leaveInside = NULL; leaveInBios = NULL;
    biosMatch = 0; logs = 0; pauses = 0; ndcb = 0; ndone = 0; doneHook = NULL;
    allocLimit = 0;
    failAllocCall = 0;
    nowMs = 0;
    fakeWakeGeneration = 0;
    QualifyGeneration = 0;
    QualifyRelease = NULL;
    QualifyInst = NULL;
    rearms = 0;
    retryPauseMs = 0;
    retryPauseHook = NULL;
    refillQueued = 0;
    busyUntil = 0;
    driveReads = 0;
    memset(volumeQueries, 0, sizeof(volumeQueries));
    holdNotes = holdChanges = holdReleases = 0;
    holdDrained = holdOther = 0;
    callbackAges = callbackStatuses = 0;
    callbackAge = callbackStatus = 0;
    unlocksToHold = 0;
    unlockHold = NULL;
    holdRequest = NULL;
    watchAtUnlock = NULL;
    allocBase = allocs;
#if defined(RDCUMS_WD_BOOT)
    bootConfig = 0;
    bootKeep = 0;
#endif
}

/* ------------------------------------------------------------------ */
/* Units and IOPs                                                     */
/* ------------------------------------------------------------------ */

static void MakeUnit(RDCUMS_UNIT *u, UCHAR type, UCHAR removable, ULONG block, ULONG lastLow)
{
    memset(u, 0, sizeof(*u));
    u->Info.Number = 0;
    u->Info.Type = type;
    u->Info.Removable = removable;
    u->Info.MediumReady = (UCHAR)(block != 0);
    u->Info.BlockSize = block;
    u->Info.LastLba = lastLow;
    u->Info.LastLbaLow = lastLow;
    u->Info.MediumGen = 1;
    u->Info.MaxXfer = 0x10000;
    memcpy(&u->Info.Inquiry[8], "VENDOR  PRODUCT NAME    1.00", 28);
}

#define NIO 48
static RDCUMS_IS_IO ios[NIO];
static int nio;
static unsigned char data[0x30000];

static RDCUMS_IS_IO *Iop(RDCUMS_IS_REC *rec, unsigned int func, ULONG start, ULONG count, void *buf)
{
    RDCUMS_IS_IO *io = &ios[nio++ % NIO];
    memset(io, 0, sizeof(*io));
    io->Rec = rec;
    io->Ior.Func = func;
    io->Ior.StartLow = start;
    io->Ior.Count = count;
    io->Ior.Buffer = buf;
    return io;
}

static RDCUMS_IS_REC *RecOf(int n)
{
    return dcbs[n].Rec;
}

static void Request(RDCUMS_IS_IO *io)
{
    RdcuMsIsRequest(io);
}

/* ------------------------------------------------------------------ */
/* The pure part                                                      */
/* ------------------------------------------------------------------ */

static void TestPure(void)
{
    RDCUMS_UNIT u;
    RDCUMS_IP_DCB d;
    unsigned long lo, hi;
    RDCUMS_IP_IOR r;
    RDCUMS_IP_CUR c;
    RDCUMS_IP_PIECE p;
    RDCUMS_IP_SG sg[4];
    unsigned char sense[18];
    unsigned char buf[4096];
    unsigned char a[2048], b[2048];

    check(RdcuMsIpKindOf(0) == RDCUMS_IP_DISK && RdcuMsIpKindOf(7) == RDCUMS_IP_DISK &&
          RdcuMsIpKindOf(0x0E) == RDCUMS_IP_DISK, "kinds: disk types");
    check(RdcuMsIpKindOf(5) == RDCUMS_IP_CD && RdcuMsIpKindOf(1) == RDCUMS_IP_NONE &&
          RdcuMsIpKindOf(0x1F) == RDCUMS_IP_NONE, "kinds: CD and none");
    check(RdcuMsIpBlockOf(RDCUMS_IP_DISK) == 512 && RdcuMsIpBlockOf(RDCUMS_IP_CD) == 2048 &&
          RdcuMsIpBlockOf(RDCUMS_IP_NONE) == 0, "block sizes");

    MakeUnit(&u, 0, 0x80, 512, 999);
    RdcuMsIpDcb(&u.Info, RDCUMS_IP_DISK, &d);
    check(d.DeviceType == 0 && d.BusType == 0 && d.BlockSize == 512, "dcb: disk type, bus, block");
    check(d.SectorsLow == 1000 && d.SectorsHigh == 0, "dcb: disk size");
    check(d.DeviceFlags == (RDCUMS_IP_DEV_PHYSICAL | RDCUMS_IP_DEV_REMOVABLE | RDCUMS_IP_DEV_WRITEABLE |
                            RDCUMS_IP_DEV_SYNC_MED_CHG),
          "dcb: removable writeable disk, its first request after a change answered uncertain");
    check(d.DmdFlags == (RDCUMS_IP_DMD_PHYSICAL | RDCUMS_IP_DMD_PROT_MODE), "dcb: disk demands");
    check(d.Heads == 255 && d.SectorsPerTrack == 63 && d.Cylinders == 1, "dcb: small geometry");
    check(d.MaxXfer == 0x10000 && d.MaxSg == 16, "dcb: largest transfer");
    check(memcmp(d.Vendor, "VENDOR  ", 8) == 0 && memcmp(d.Product, "PRODUCT NAME    ", 16) == 0 &&
          memcmp(d.Revision, "1.00", 4) == 0 && memcmp(d.PortName, "RDCUMSC ", 8) == 0, "dcb: names");
    check(d.InquiryFlags[0] == 0 && d.InquiryFlags[1] == 0x80, "dcb: inquiry flags");
    u.Info.Removable = 0;
    u.Info.WriteProtect = 1;
    u.Info.LastLbaLow = 255UL * 63UL * 10UL - 1UL;
    u.Info.MaxXfer = 0x9100;
    RdcuMsIpDcb(&u.Info, RDCUMS_IP_DISK, &d);
    check(d.DeviceFlags == RDCUMS_IP_DEV_PHYSICAL, "dcb: fixed protected disk");
    check(d.Cylinders == 10, "dcb: cylinders");
    check(d.MaxXfer == 0x9000, "dcb: largest transfer held to the unit's in whole blocks");
    u.Info.LastLbaLow = 0xFFFFFFFFUL;
    u.Info.LastLbaHigh = 1;
    RdcuMsIpSize(&u.Info, RDCUMS_IP_DISK, &lo, &hi);
    check(lo == 0 && hi == 2, "size: past 2 TB carries");
    RdcuMsIpDcb(&u.Info, RDCUMS_IP_DISK, &d);
    check(d.Cylinders == 0xFFFFFFFFUL / (255UL * 63UL), "dcb: geometry past 32 bits");
    u.Info.BlockSize = 4096;
    RdcuMsIpSize(&u.Info, RDCUMS_IP_DISK, &lo, &hi);
    check(lo == 0 && hi == 0 && !RdcuMsIpServed(&u.Info, RDCUMS_IP_DISK), "size: another block size is none");
    u.Info.BlockSize = 512;
    u.Info.MediumReady = 0;
    check(!RdcuMsIpServed(&u.Info, RDCUMS_IP_DISK), "served: no medium");
    MakeUnit(&u, 5, 0x80, 2048, 99);
    RdcuMsIpDcb(&u.Info, RDCUMS_IP_CD, &d);
    check(d.DeviceType == 5 && d.BusType == 1 && d.BlockSize == 2048 && d.SectorsLow == 100, "dcb: CD");
    check((d.DmdFlags & RDCUMS_IP_DMD_NOT_512) != 0 && (d.DeviceFlags & RDCUMS_IP_DEV_WRITEABLE) == 0 &&
          (d.DeviceFlags & RDCUMS_IP_DEV_REMOVABLE) != 0, "dcb: CD demands and flags");
    u.Info.Removable = 0;
    RdcuMsIpDcb(&u.Info, RDCUMS_IP_CD, &d);
    check((d.DeviceFlags & RDCUMS_IP_DEV_REMOVABLE) != 0, "dcb: a CD is removable");
    check((d.DeviceFlags & RDCUMS_IP_DEV_SYNC_MED_CHG) == 0, "dcb: a CD's changes are its SRBs' own, not the flag");

    /* reads and writes */
    memset(&r, 0, sizeof(r));
    r.Func = RDCUMS_IP_READ;
    r.StartLow = 1000;
    r.Count = 300;
    r.Buffer = data;
    check(RdcuMsIpBegin(&r, 512, &c) == RDCUMS_IP_GO && c.Total == 300UL * 512UL, "begin: blocks");
    check(RdcuMsIpNext(&r, 512, 0x10000, &c, &p) == RDCUMS_IP_GO && p.Bytes == 0x10000 &&
          p.Data == data && p.CdbLength == 10 && p.Cdb[0] == 0x28 && p.Direction == RDCUMS_DIR_IN,
          "next: first piece cut at the largest transfer");
    check(p.Cdb[2] == 0 && p.Cdb[3] == 0 && p.Cdb[4] == 0x03 && p.Cdb[5] == 0xE8 && p.Cdb[7] == 0 &&
          p.Cdb[8] == 128, "next: READ(10) fields");
    RdcuMsIpAdvance(&r, 512, &c, p.Bytes);
    check(RdcuMsIpNext(&r, 512, 0x10000, &c, &p) == RDCUMS_IP_GO && p.Data == data + 0x10000 &&
          p.Cdb[5] == 0x68 && p.Cdb[4] == 0x04, "next: second piece at block 1128");
    RdcuMsIpAdvance(&r, 512, &c, p.Bytes);
    check(RdcuMsIpNext(&r, 512, 0x10000, &c, &p) == RDCUMS_IP_GO && p.Bytes == 44UL * 512UL &&
          p.Cdb[8] == 44, "next: last piece");
    RdcuMsIpAdvance(&r, 512, &c, p.Bytes);
    check(RdcuMsIpNext(&r, 512, 0x10000, &c, &p) == RDCUMS_IP_END, "next: end");
    r.Func = RDCUMS_IP_WRITE;
    r.StartLow = 0xFFFFFFF0UL;
    r.Count = 32;
    RdcuMsIpBegin(&r, 512, &c);
    check(RdcuMsIpNext(&r, 512, 0x10000, &c, &p) == RDCUMS_IP_GO && p.CdbLength == 16 &&
          p.Cdb[0] == 0x8A && p.Direction == RDCUMS_DIR_OUT, "next: a write across block FFFFFFFFh is (16)");
    r.StartLow = 5;
    r.StartHigh = 1;
    RdcuMsIpBegin(&r, 512, &c);
    check(RdcuMsIpNext(&r, 512, 0x10000, &c, &p) == RDCUMS_IP_GO && p.CdbLength == 16 && p.Cdb[5] == 1 &&
          p.Cdb[9] == 5, "next: past 2 TB is (16) with the high half");
    r.StartHigh = 0;
    r.Count = 0;
    check(RdcuMsIpBegin(&r, 512, &c) == RDCUMS_IP_GO && RdcuMsIpNext(&r, 512, 0x10000, &c, &p) == RDCUMS_IP_END,
          "next: a count of 0 ends at once");
    r.Flags = RDCUMS_IP_F_CHAR;
    r.Count = 1024;
    check(RdcuMsIpBegin(&r, 512, &c) == RDCUMS_IP_GO && c.Total == 1024, "begin: a byte count");
    r.Count = 1000;
    check(RdcuMsIpBegin(&r, 512, &c) == RDCUMS_IP_BAD, "begin: a byte count of no whole block");
    r.Flags = RDCUMS_IP_F_SCATTER;
    r.Func = RDCUMS_IP_READ;
    r.StartLow = 10;
    r.Count = 10;
    sg[0].Count = 3; sg[0].Address = data;
    sg[1].Count = 5; sg[1].Address = data + 0x8000;
    sg[2].Count = 2; sg[2].Address = data + 0x10000;
    sg[3].Count = 0; sg[3].Address = NULL;
    r.Buffer = sg;
    check(RdcuMsIpBegin(&r, 512, &c) == RDCUMS_IP_GO, "begin: a list");
    check(RdcuMsIpNext(&r, 512, 2048, &c, &p) == RDCUMS_IP_GO && p.Bytes == 2048 && p.Data == NULL &&
          p.Cdb[5] == 10 && p.Cdb[8] == 4, "list: the largest transfer ends inside the second pair");
    RdcuMsIpAdvance(&r, 512, &c, p.Bytes);
    check(c.Entry == 1 && c.EntryDone == 512, "list: the cursor crossed the first pair");
    check(RdcuMsIpNext(&r, 512, 0x10000, &c, &p) == RDCUMS_IP_GO && p.Bytes == 3072 &&
          p.Cdb[5] == 14 && p.Cdb[8] == 6, "list: the rest of the second pair and all of the third");
    RdcuMsIpAdvance(&r, 512, &c, p.Bytes);
    check(c.Entry == 3 && c.EntryDone == 0 &&
          RdcuMsIpNext(&r, 512, 0x10000, &c, &p) == RDCUMS_IP_END, "list: end");
    r.Count = 9;
    check(RdcuMsIpBegin(&r, 512, &c) == RDCUMS_IP_GO &&
          RdcuMsIpNextDirect(&r, 512, 0, &c, &p) == RDCUMS_IP_GO &&
          p.Bytes == 512 && p.Data == data, "direct: zero limit uses one block");
    RdcuMsIpAdvance(&r, 512, &c, p.Bytes);
    check(RdcuMsIpNextDirect(&r, 512, 4096, &c, &p) == RDCUMS_IP_GO &&
          p.Bytes == 1024 && p.Data == data + 512, "direct: stop at the end of the current pair");
    RdcuMsIpAdvance(&r, 512, &c, p.Bytes);
    check(RdcuMsIpNextDirect(&r, 512, 4096, &c, &p) == RDCUMS_IP_GO &&
          p.Bytes == 2560 && p.Data == sg[1].Address, "direct: sector-count pair");
    RdcuMsIpAdvance(&r, 512, &c, p.Bytes);
    check(RdcuMsIpNextDirect(&r, 512, 4096, &c, &p) == RDCUMS_IP_GO &&
          p.Bytes == 512 && p.Data == sg[2].Address, "direct: cut the last pair at the request count");
    r.Count = 12;
    sg[0].Address = NULL;
    check(RdcuMsIpBegin(&r, 512, &c) == RDCUMS_IP_GO &&
          RdcuMsIpNextDirect(&r, 512, 4096, &c, &p) == RDCUMS_IP_GO &&
          p.Bytes == 1536 && p.Data == NULL, "direct: null address is visible to the caller");
    RdcuMsIpAdvance(&r, 512, &c, 5120);
    check(RdcuMsIpNextDirect(&r, 512, 4096, &c, &p) == RDCUMS_IP_SHORT,
          "direct: zero-count pair ends a short list");
    sg[0].Address = data;
    RdcuMsIpBegin(&r, 512, &c);
    check(RdcuMsIpNext(&r, 512, 0x10000, &c, &p) == RDCUMS_IP_GO &&
          p.Bytes == 5120 && p.Cdb[8] == 10, "list: submit the available prefix");
    RdcuMsIpAdvance(&r, 512, &c, p.Bytes);
    check(RdcuMsIpNext(&r, 512, 0x10000, &c, &p) == RDCUMS_IP_SHORT, "list: short of the count");
    r.Flags = RDCUMS_IP_F_SCATTER | RDCUMS_IP_F_CHAR;
    r.Count = 2048;
    sg[0].Count = 1000; sg[1].Count = 1048;
    check(RdcuMsIpBegin(&r, 512, &c) == RDCUMS_IP_BAD, "begin: a byte pair of no whole block");
    sg[0].Count = 3; sg[1].Count = 5;

    r.Flags = 0;
    r.Count = 0x7FFFFFUL;
    check(RdcuMsIpBegin(&r, 512, &c) == RDCUMS_IP_GO && c.Total == 0xFFFFFE00UL,
          "begin: largest whole 512-byte block count fits");
    r.Count++;
    check(RdcuMsIpBegin(&r, 512, &c) == RDCUMS_IP_BAD && c.Total == 0 &&
          RdcuMsIpBegin(&r, 0, &c) == RDCUMS_IP_BAD,
          "begin: overflowing IOR and zero block size refused");

    r.Flags = RDCUMS_IP_F_SCATTER;
    r.Count = 4;
    sg[0].Count = 1;
    sg[1].Count = 0x800000UL;
    check(RdcuMsIpBegin(&r, 512, &c) == RDCUMS_IP_BAD &&
          RdcuMsIpBeginLarge(&r, 512, &c) == RDCUMS_IP_BAD,
          "begin: overflowing pair refused before any piece is sent");
    sg[1].Count = 3;
    check(RdcuMsIpBegin(&r, 512, &c) == RDCUMS_IP_GO, "begin: repaired pair");
    sg[1].Count = 0x800000UL;
    check(RdcuMsIpNext(&r, 512, 4096, &c, &p) == RDCUMS_IP_BAD && p.Bytes == 0,
          "next: gather refuses an overflowing later pair");
    check(!RdcuMsIpAdvance(&r, 512, &c, 2048) && c.Done == 0 && c.Entry == 0,
          "advance: malformed walk leaves the cursor at the original piece");
    check(RdcuMsIpAdvance(&r, 512, &c, 512) &&
          RdcuMsIpNextDirect(&r, 512, 4096, &c, &p) == RDCUMS_IP_BAD && p.Bytes == 0,
          "direct: refuses an overflowing current pair");
    check(!RdcuMsIpCopyPiece(&r, 512, &c, data, 512, 1),
          "copy: refuses an overflowing current pair");

    /* answers */
    check(RdcuMsIpStatus(RDCUMS_S_SUCCESS, NULL, 0) == RDCUMS_IP_S_SUCCESS, "status: success");
    check(RdcuMsIpStatus(RDCUMS_S_NO_DEVICE, NULL, 0) == RDCUMS_IP_S_NO_DEVICE &&
          RdcuMsIpStatus(RDCUMS_S_KEPT, NULL, 0) == RDCUMS_IP_S_NO_DEVICE, "status: no device, kept");
    check(RdcuMsIpStatus(RDCUMS_S_INVALID_REQUEST, NULL, 0) == RDCUMS_IP_S_INVALID_COMMAND, "status: invalid");
    memset(sense, 0, sizeof(sense));
    sense[0] = 0x70; sense[7] = 10;
    sense[2] = 2; sense[12] = 0x3A;
    check(RdcuMsIpStatus(RDCUMS_S_ERROR | RDCUMS_S_SENSE_VALID, sense, 18) == RDCUMS_IP_S_NO_MEDIA, "status: no medium");
    sense[2] = 7; sense[12] = 0x27;
    check(RdcuMsIpStatus(RDCUMS_S_ERROR | RDCUMS_S_SENSE_VALID, sense, 18) == RDCUMS_IP_S_WRITE_PROTECT, "status: protected");
    sense[2] = 6; sense[12] = 0x28;
    check(RdcuMsIpStatus(RDCUMS_S_ERROR | RDCUMS_S_SENSE_VALID, sense, 18) == RDCUMS_IP_S_UNCERTAIN_MEDIA, "status: changed");
    check(RdcuMsIpStatus(RDCUMS_S_ERROR, sense, 18) == RDCUMS_IP_S_MEDIA_ERROR, "status: sense not valid");
    sense[2] = 3; sense[12] = 0x11;
    check(RdcuMsIpStatus(RDCUMS_S_ERROR | RDCUMS_S_SENSE_VALID, sense, 18) == RDCUMS_IP_S_MEDIA_ERROR, "status: medium error");
    sense[2] = 2; sense[12] = 0x04;
    check(RdcuMsIpStatus(RDCUMS_S_ERROR | RDCUMS_S_SENSE_VALID, sense, 18) == RDCUMS_IP_S_MEDIA_ERROR, "status: not ready, medium there");
    RdcuMsIpChangedSense(sense);
    check(sense[0] == 0x70 && sense[2] == 6 && sense[7] == 10 && sense[12] == 0x28 && sense[13] == 0,
          "changed sense: unit attention 28h");

    /* the BIOS's disk */
#define RMM (RDCUMS_IP_DEV_PHYSICAL | RDCUMS_IP_DEV_RMM)
    MakeUnit(&u, 0, 0, 512, 2047);
    check(RdcuMsIpBiosMatch(RMM, 0x80, 2048, 0, 512, 16, 63, &u.Info), "bios: same size matches");
    check(!RdcuMsIpBiosMatch(RMM, 0x80, 2049, 0, 512, 16, 63, &u.Info), "bios: a larger drive does not");
    check(!RdcuMsIpBiosMatch(RDCUMS_IP_DEV_PHYSICAL, 0x80, 2048, 0, 512, 16, 63, &u.Info), "bios: not the mapper's");
    check(!RdcuMsIpBiosMatch(RDCUMS_IP_DEV_RMM, 0x80, 2048, 0, 512, 16, 63, &u.Info), "bios: not physical");
    check(!RdcuMsIpBiosMatch(RMM, 0x00, 2048, 0, 512, 16, 63, &u.Info), "bios: no INT 13h drive");
    check(RdcuMsIpBiosMatch(RMM | RDCUMS_IP_DEV_RMM_INT13, 0x00, 1024, 0, 1024, 16, 63, &u.Info),
          "bios: the INT 13h flag, sizes in bytes");
    u.Info.MediumReady = 0;
    check(!RdcuMsIpBiosMatch(RMM, 0x80, 2048, 0, 512, 16, 63, &u.Info), "bios: no medium");
    /* the real mode mapper's DCBs of 98 SE and ME said a block size of 0
       (docs/testing/storage-probe-98-me.md, U8), and a BIOS counts whole
       cylinders: the reading's stick of 0FC000h blocks beside a drive of
       0FBC10h (1023 cylinders of 16 heads and 63 sectors) */
    MakeUnit(&u, 0, 0, 512, 0xFC000UL - 1UL);
    check(RdcuMsIpBiosMatch(RMM, 0x80, 0xFC000UL, 0, 0, 16, 63, &u.Info), "bios: block size 0 taken as 512");
    check(RdcuMsIpBiosMatch(RMM, 0x80, 0xFBC10UL, 0, 0, 16, 63, &u.Info),
          "bios: one cylinder kept back");
    check(RdcuMsIpBiosMatch(RMM, 0x80, 0xFC000UL - 2015UL, 0, 0, 16, 63, &u.Info),
          "bios: short by less than two cylinders");
    check(!RdcuMsIpBiosMatch(RMM, 0x80, 0xFC000UL - 2016UL, 0, 0, 16, 63, &u.Info),
          "bios: short by two whole cylinders does not");
    check(RdcuMsIpBiosMatch(RMM, 0x80, 0xFC000UL - 32129UL, 0, 0, 0, 0, &u.Info),
          "bios: no geometry, cylinders of 255 by 63");
    check(!RdcuMsIpBiosMatch(RMM, 0x80, 0xFC000UL - 32130UL, 0, 0, 0, 0, &u.Info),
          "bios: no geometry, two whole cylinders short does not");
    check(RdcuMsIpBiosMatch(RMM, 0x80, 0xFC000UL - 20000UL, 0, 0, 300, 63, &u.Info) &&
          !RdcuMsIpBiosMatch(RMM, 0x80, 0xFC000UL - 20000UL, 0, 0, 16, 63, &u.Info) &&
          !RdcuMsIpBiosMatch(RMM, 0x80, 0xFC000UL - 33000UL, 0, 0, 300, 63, &u.Info) &&
          !RdcuMsIpBiosMatch(RMM, 0x80, 0xFC000UL - 33000UL, 0, 0, 255, 70, &u.Info),
          "bios: heads or sectors out of range, 255 by 63 taken");
    check(!RdcuMsIpBiosMatch(RMM, 0x80, 0xFC000UL + 1UL, 0, 0, 16, 63, &u.Info), "bios: a drive larger than the unit");
    /* a stick past the 1024 cylinders a BIOS gives by its geometry */
    MakeUnit(&u, 0, 0, 512, 0x02000000UL - 1UL);
    check(RdcuMsIpBiosMatch(RMM, 0x80, 1024UL * 255UL * 63UL, 0, 0, 255, 63, &u.Info),
          "bios: 1024 whole cylinders of a larger unit");
    check(!RdcuMsIpBiosMatch(RMM, 0x80, 1023UL * 255UL * 63UL, 0, 0, 255, 63, &u.Info),
          "bios: 1023 cylinders of a larger unit do not");
    MakeUnit(&u, 0, 0, 512, 1024UL * 255UL * 63UL - 2UL);
    check(!RdcuMsIpBiosMatch(RMM, 0x80, 1024UL * 255UL * 63UL, 0, 0, 255, 63, &u.Info),
          "bios: 1024 cylinders larger than the unit do not");
    /* sizes past 4 GiB bytes and block sizes past 64 KiB multiplied whole */
    MakeUnit(&u, 0, 0, 0x10000, 0x00100000UL - 1UL);
    check(RdcuMsIpBiosMatch(RMM, 0x80, 0x00800000UL, 0, 0x2000, 16, 63, &u.Info),
          "bios: 64 GiB in two block sizes, equal");
    MakeUnit(&u, 0, 0, 0x10000, 0x00010000UL);
    check(RdcuMsIpBiosMatch(RMM, 0x80, 0x00080008UL, 0, 0x2000, 16, 63, &u.Info) &&
          !RdcuMsIpBiosMatch(RMM, 0x80, 0x00080008UL - 2016UL, 0, 0x2000, 16, 63, &u.Info),
          "bios: every 16-bit piece of the products counted");
    MakeUnit(&u, 0, 0, 0x10000, 0x00100000UL - 1UL);
    check(!RdcuMsIpBiosMatch(RMM, 0x80, 0x00800000UL, 0, 0x4000, 16, 63, &u.Info),
          "bios: twice the size does not");
    MakeUnit(&u, 0, 0, 0x100000UL, 0x0000FFFFUL);
    check(RdcuMsIpBiosMatch(RMM, 0x80, 0x08000000UL, 0, 512, 16, 63, &u.Info),
          "bios: a block of 1 MiB multiplied past 32 bits");
    check(!RdcuMsIpBiosMatch(RMM, 0x80, 0x08000000UL - 2016UL, 0, 512, 16, 63, &u.Info),
          "bios: a block of 1 MiB, short by two cylinders");
#undef RMM

    /* list copies */
    memset(a, 1, sizeof(a));
    memset(b, 2, sizeof(b));
    memset(buf, 0, sizeof(buf));
    sg[0].Count = 1; sg[0].Address = a;
    sg[1].Count = 1; sg[1].Address = b;
    sg[2].Count = 0;
    RdcuMsIpListCopy(sg, 2048, buf, 4096, 4096, 1);
    check(buf[0] == 1 && buf[2047] == 1 && buf[2048] == 2 && buf[4095] == 2, "list copy: blocks");
    memset(buf, 0, sizeof(buf));
    sg[0].Count = 2; sg[1].Count = 2;
    RdcuMsIpListCopy(sg, 2048, buf, 2048, 2048, 1);
    check(buf[1023] == 1 && buf[1024] == 2 && buf[2047] == 2, "list copy: 512-byte sectors");
    memset(buf, 9, sizeof(buf));
    sg[0].Count = 100; sg[1].Count = 50;
    RdcuMsIpListCopy(sg, 2048, buf, 150, 150, 0);
    check(a[99] == 9 && a[100] == 1 && b[49] == 9 && b[50] == 2, "list copy: bytes, back to the list");
    memset(a, 1, sizeof(a));
    memset(b, 2, sizeof(b));
    RdcuMsIpListCopy(sg, 2048, buf, 150, 120, 0);
    check(a[99] == 9 && a[100] == 1 && b[19] == 9 && b[20] == 2,
          "list copy: no more than what a read brought, the units by the whole length");
    memset(a, 1, sizeof(a));
    RdcuMsIpListCopy(sg, 2048, buf, 150, 0, 0);
    check(a[0] == 1, "list copy: nothing brought, nothing copied");
}

/* ------------------------------------------------------------------ */
/* The side                                                           */
/* ------------------------------------------------------------------ */

static RDCUMS_UNIT disk, disk2, cd, other;

static void Arrive(RDCUMS_UNIT *u)
{
    RdcuMsIsSide.Arrived(NULL, u);
}

static void TestArrival(void)
{
    Reset();
    MakeUnit(&other, 1, 0, 0, 0);
    Arrive(&other);
    check(childAsks == 0 && RdcuMsIsRecords() == 0 && logs == 1, "arrival: a tape is not served");
    MakeUnit(&disk, 0, 0x80, 512, 999);
    Arrive(&disk);
    check(childAsks == 1 && nkid == 1 && kids[0].Kind == RDCUMS_IP_DISK && kids[0].Number == 0 && ndcb == 0 &&
          ddbs == 0 && kids[0].Rec != NULL && kids[0].Rec->Child && kids[0].Rec->State == RDCUMS_IS_ST_NEW,
          "arrival: the unit's child asked, nothing of the I/O Supervisor's yet");
    check(disk.Polled && disk.PollMs == 1000 && disk.PollFlags == RDCUMS_POLL_WORK,
          "arrival: a removable disk polled by the instance's work, no attention kept (the watch tells)");
    Load();
    check(ddbs == 1 && lastDevNode == 0xD0000000UL, "arrival: one DDB, for the child's devnode");
    check(ndcb == 1 && dcbs[0].Filled && dcbs[0].Inserted && inserts == 1 && noMoreSeen,
          "arrival: inquiry filled, its DCB configured once, then no more devices");
    check(dcbs[0].F.SectorsLow == 1000 && dcbs[0].F.DeviceType == 0 && dcbs[0].Rec == kids[0].Rec,
          "arrival: DCB fields, the record its port-specific word");
    check(dcbs[0].Ddb == ddbStore && dcbs[0].Lgn == 0x13, "arrival: the calldown with the event's DDB and group");
    check(RecOf(0)->State == RDCUMS_IS_ST_LIVE && RecOf(0)->Dcb == &dcbs[0] && RecOf(0)->Ddb == ddbStore,
          "arrival: the DCB configured taken as the unit's");
    MakeUnit(&cd, 5, 0x80, 2048, 99);
    cd.Info.Number = 1;
    Arrive(&cd);
    check(!cd.Polled && nkid == 2 && kids[1].Kind == RDCUMS_IP_CD && kids[1].Number == 1, "arrival: a CD's child");
    Load();
    check(ddbs == 2 && lastDevNode == 0xD0000001UL, "arrival: a DDB of its own for the second devnode");
    check(ndcb == 2 && dcbs[1].F.DeviceType == 5 && inserts == 2, "arrival: CD DCB");
    check(dcbs[1].Ddb == ddbStore && dcbs[0].Ddb != dcbs[1].Ddb, "arrival: the CD's calldown with its own DDB");
    MakeUnit(&disk2, 0, 0, 512, 99);
    disk2.Info.Number = 2;
    Arrive(&disk2);
    check(!disk2.Polled, "arrival: a fixed disk not polled");
    biosMatch = 1;
    {
        int before = logs;
        Load();
        check(ndcb == 2 && noMoreSeen && logs == before + 1, "arrival: a BIOS drive's size answered no more devices, logged");
    }
    check(RdcuMsIsRecords() == 3 && disk2.Polled == 0, "arrival: the BIOS drive's record kept until it leaves");
    biosMatch = 0;
    /* the DPC run at every release of the lock: the record, with no DCB, is
       kept while its child stands and freed once the child is gone; the
       removal reads nothing of it after (its trace's unit number not EEh
       bytes) */
    sweepAtUnlock = 1;
    traceA = 0xFFFFFFFFUL;
    RdcuMsIsSide.Left(NULL, &disk2);
    check(unchilds == 1 && !kids[2].Present && RdcuMsIsRecords() == 3, "arrival: its child told gone, the record kept for it");
    check(traceA == 2 && traceB == 0, "arrival: the removal's trace from values taken under the lock");
    Drop();
    sweepAtUnlock = 0;
    check(RdcuMsIsRecords() == 2, "arrival: the BIOS drive's record freed once its child is gone");
    /* the child deleted by the system before its unit leaves (a record with
       no DCB): the record goes at the release of the lock in the removal,
       which reads nothing of it after (its trace's unit number not EEh) */
    MakeUnit(&disk2, 0, 0, 512, 99);
    disk2.Info.Number = 2;
    biosMatch = 1;
    Arrive(&disk2);
    Load();
    biosMatch = 0;
    EndKid(nkid - 1, 0, 1);
    sweepAtUnlock = 1;
    traceA = 0xFFFFFFFFUL;
    RdcuMsIsSide.Left(NULL, &disk2);
    sweepAtUnlock = 0;
    check(RdcuMsIsRecords() == 2 && traceA == 2 && traceB == 0,
          "arrival: its child gone first, freed in the removal, the trace from values taken under the lock");
    check(badLockCalls == 0, "arrival: no call with the lock held");

    /* events */
    {
        void *ddb = NULL;
        static FAKE_DCB stray;
        static int junk;
        unsigned int f;
        int bad = 0;
        check(Aer(RDCUMS_IS_AEP_DEVICE_INQUIRY, &stray, NULL, 0, &ddb) == RDCUMS_IS_AEP_NO_MORE_DEVICES &&
              !stray.Filled, "aer: an inquiry of no DDB of the side's");
        ddb = (void *)&junk;
        check(Aer(RDCUMS_IS_AEP_DEVICE_INQUIRY, &stray, NULL, 0, &ddb) == RDCUMS_IS_AEP_NO_MORE_DEVICES &&
              !stray.Filled, "aer: an inquiry of another's DDB");
        ddb = NULL;
        ddb = RecOf(0)->Ddb;
        bioses = 0;
        check(Aer(RDCUMS_IS_AEP_DEVICE_INQUIRY, &stray, NULL, 0, &ddb) == RDCUMS_IS_AEP_NO_MORE_DEVICES &&
              !stray.Filled && RecOf(0)->InqDcb != &stray && bioses == 0,
              "aer: a served unit's DDB asked again: no more devices, no walk");
        ddb = NULL;
        check(Aer(RDCUMS_IS_AEP_INITIALIZE, NULL, NULL, 7, &ddb) == RDCUMS_IS_AEP_FAILURE && ddb == NULL,
              "aer: the initialize of a devnode that is no child of the side's");
        check(Aer(RDCUMS_IS_AEP_INITIALIZE, NULL, (RDCUMS_IS_REC *)&junk, 7, &ddb) == RDCUMS_IS_AEP_FAILURE &&
              ddb == NULL, "aer: the initialize naming a record that is none");
        check(Aer(RDCUMS_IS_AEP_INITIALIZE, NULL, RecOf(0), 0, &ddb) == RDCUMS_IS_AEP_FAILURE && ddb == NULL &&
              ddbs == 4, "aer: a served unit's devnode initialized again refused");
        dcbs[0].Inserted = 0;
        check(Aer(RDCUMS_IS_AEP_CONFIG_DCB, &dcbs[0], RecOf(0), 0, &ddb) == RDCUMS_IS_AEP_SUCCESS &&
              dcbs[0].Inserted && inserts == 3, "aer: own DCB configured again, the calldown made sure of");
        check(Aer(RDCUMS_IS_AEP_CONFIG_DCB, &dcbs[0], RecOf(0), 0, &ddb) == RDCUMS_IS_AEP_SUCCESS && inserts == 3,
              "aer: a held calldown not inserted twice");
        check(Aer(RDCUMS_IS_AEP_CONFIG_DCB, &stray, NULL, 0, &ddb) == RDCUMS_IS_AEP_SUCCESS && !stray.Inserted,
              "aer: another's DCB left as it is, answered success");
        check(Aer(RDCUMS_IS_AEP_CONFIG_DCB, &stray, (RDCUMS_IS_REC *)&junk, 0, &ddb) == RDCUMS_IS_AEP_SUCCESS &&
              !stray.Inserted, "aer: a port-specific word that is no record left as it is");
        check(Aer(RDCUMS_IS_AEP_PEND_UNCONFIG_DCB, &stray, NULL, 0, &ddb) == RDCUMS_IS_AEP_SUCCESS &&
              Aer(RDCUMS_IS_AEP_UNCONFIG_DCB, &stray, NULL, 0, &ddb) == RDCUMS_IS_AEP_SUCCESS &&
              RecOf(0)->State == RDCUMS_IS_ST_LIVE && RecOf(0)->Dcb == &dcbs[0], "aer: another's DCB unconfigured");
        /* notices answered success, claims and requests failure (question 805) */
        for (f = 0; f < 32; f++) {
            unsigned int want = RDCUMS_IS_AEP_FAILURE;
            if (f == 0 || f == 3 || f == 6 || f == 15) {
                continue;
            }
            if (f == 1 || f == 2 || f == 4 || (f >= 7 && f <= 10) || (f >= 13 && f <= 14) || (f >= 16 && f <= 22) ||
                f == 26 || f == 28) {
                want = RDCUMS_IS_AEP_SUCCESS;
            }
            if (Aer(f, NULL, NULL, 0, &ddb) != want) {
                bad++;
                printf("  aer %u answered otherwise\n", f);
            }
        }
        check(bad == 0, "aer: each notice success (AEP_DESTROY_VRP among them), IOP_TIMEOUT and the rest failure");
        check(Aer(RDCUMS_IS_AEP_DESTROY_VRP, NULL, NULL, 0, &ddb) == RDCUMS_IS_AEP_SUCCESS, "aer: AEP_DESTROY_VRP");
        check(Aer(RDCUMS_IS_AEP_IOP_TIMEOUT, NULL, NULL, 0, &ddb) == RDCUMS_IS_AEP_FAILURE,
              "aer: an IOP's time-out naming no IOP of the side's not claimed");
        ddb = (void *)&junk;
        check(Aer(RDCUMS_IS_AEP_UNINITIALIZE, NULL, NULL, 0, &ddb) == RDCUMS_IS_AEP_SUCCESS &&
              RecOf(0)->Ddb != NULL && RecOf(1)->Ddb != NULL, "aer: another's DDB uninitialized, the side's kept");
        ddb = RecOf(1)->Ddb;
        check(Aer(RDCUMS_IS_AEP_UNINITIALIZE, NULL, NULL, 0, &ddb) == RDCUMS_IS_AEP_SUCCESS &&
              RecOf(1)->Ddb == NULL && RecOf(0)->Ddb != NULL, "aer: the CD's DDB uninitialized, no longer its");
        check(RecOf(0)->Calls == 0 && RecOf(1)->Calls == 0, "aer: calls counted back to 0");
    }
    /* a later unit still served after an uninitialize */
    MakeUnit(&disk2, 0, 0, 512, 99);
    disk2.Info.Number = 2;
    Arrive(&disk2);
    Load();
    check(nkid == 5 && ndcb == 3 && RecOf(2)->State == RDCUMS_IS_ST_LIVE, "aer: a unit served after an uninitialize");

    /* how the I/O Supervisor may send the devnode's events */
    Reset();
    regMode = REG_INQ_CONFIG;
    MakeUnit(&disk, 0, 0x80, 512, 999);
    Arrive(&disk);
    Load();
    check(ndcb == 1 && RecOf(0)->Dcb == NULL && RecOf(0)->State == RDCUMS_IS_ST_LIVE && inserts == 1 &&
          RecOf(0)->InqDcb == &inqDcb, "inquiry DCB configured: served, the inquiry DCB not taken for the unit's");
    {
        RDCUMS_IS_REC *r0 = RecOf(0);
        RDCUMS_IS_IO *io;
        nio = 0;
        disk.Info.MediumGen = 2;
        RdcuMsIsSide.Changed(NULL, &disk);
        io = Iop(r0, RDCUMS_IP_MEDIA_CHECK_RESET, 0, 0, NULL);
        Request(io);
        RdcuMsIsDpc();
        check(ndone >= 1 && doneStatus[ndone - 1] == RDCUMS_IP_S_UNCERTAIN_MEDIA && inqDcb.Sized == 0 &&
              dcbs[0].Sized == 0, "inquiry DCB configured: a change told, no DCB sized");
    }
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();
    check(RdcuMsIsRecords() == 1 && RecOf(0)->State == RDCUMS_IS_ST_KEPT,
          "inquiry DCB configured, another DCB unconfigured: the record kept for the session");
    Reset();
    regMode = REG_INQ_CONFIG;
    MakeUnit(&disk, 0, 0x80, 512, 999);
    Arrive(&disk);
    Load();
    {
        void *ddb = NULL;
        RDCUMS_IS_REC *r0 = RecOf(0);
        RdcuMsIsSide.Left(NULL, &disk);
        check(Aer(RDCUMS_IS_AEP_UNCONFIG_DCB, &inqDcb, r0, 0, &ddb) == RDCUMS_IS_AEP_SUCCESS &&
              r0->State == RDCUMS_IS_ST_ENDED, "inquiry DCB configured and unconfigured: ended");
        EndKid(0, 0, 1);
        RdcuMsIsDpc();
        check(RdcuMsIsRecords() == 0, "inquiry DCB configured and unconfigured: freed");
    }
    Reset();
    regMode = REG_NO_CONFIG;
    MakeUnit(&disk, 0, 0, 512, 999);
    Arrive(&disk);
    Load();
    check(ndcb == 1 && inserts == 0 && RecOf(0)->State == RDCUMS_IS_ST_ASKED && RecOf(0)->Dcb == NULL,
          "no configuration: answered, no calldown, no DCB");
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();
    check(RdcuMsIsRecords() == 1 && dcbs[0].Rec->State == RDCUMS_IS_ST_KEPT && logs >= 1,
          "no configuration: kept for the session (its record is in a DCB of the I/O Supervisor's)");
    Reset();
    regMode = REG_NO_INQUIRY;
    MakeUnit(&disk, 0, 0, 512, 999);
    Arrive(&disk);
    Load();
    check(ndcb == 0 && ddbs == 1 && kids[0].Rec->State == RDCUMS_IS_ST_BOUND && RdcuMsIsRecords() == 1,
          "no inquiry: a DDB, no DCB, kept until it leaves");
    RdcuMsIsSide.Left(NULL, &disk);
    RdcuMsIsDpc();
    check(RdcuMsIsRecords() == 1, "no inquiry: kept while its child stands");
    Drop();
    check(RdcuMsIsRecords() == 0 && allocs == allocBase, "no inquiry: freed with its child");
    Reset();
    regMode = REG_UNIT_ONE;
    MakeUnit(&disk, 0, 0, 512, 999);
    Arrive(&disk);
    Load();
    check(ndcb == 0 && RdcuMsIsRecords() == 1, "an inquiry of unit 1 alone: no DCB");
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();
    check(RdcuMsIsRecords() == 0 && allocs == allocBase, "an inquiry of unit 1 alone: freed");
    /* a unit that leaves inside its devnode's events: its DCB still ended
       with the devnode */
    Reset();
    MakeUnit(&disk, 0, 0, 512, 999);
    Arrive(&disk);
    {
        RDCUMS_IS_REC *r0;
        leaveInside = &disk;
        Load();
        leaveInside = NULL;
        r0 = RecOf(0);
        check(r0 != NULL && r0->Closed && r0->State == RDCUMS_IS_ST_LIVE && unchilds == 1,
              "left inside its events: closed, its DCB kept, its child told gone");
        Drop();
        check(RdcuMsIsRecords() == 0, "left inside its events: ended and freed");
    }

    /* a unit that leaves inside its inquiry: no address of its record given
       to the I/O Supervisor, the record kept while its child stands */
    Reset();
    MakeUnit(&disk, 0, 0, 512, 999);
    Arrive(&disk);
    leaveInBios = &disk;
    Load();
    check(!inqDcb.Filled && ndcb == 0 && RdcuMsIsRecords() == 1 && kids[0].Rec->State == RDCUMS_IS_ST_ENDED,
          "left inside its inquiry: no more devices, its record not given, kept for its child");
    Drop();
    check(RdcuMsIsRecords() == 0 && allocs == allocBase, "left inside its inquiry: freed with its child");

    /* failures */
    Reset();
    MakeUnit(&disk, 0, 0, 512, 999);
    childFail = 1;
    Arrive(&disk);
    check(RdcuMsIsRecords() == 1 && logs >= 1 && kids[0].Rec == NULL, "child refused: logged, record kept until it leaves");
    RdcuMsIsSide.Left(NULL, &disk);
    RdcuMsIsDpc();
    check(RdcuMsIsRecords() == 0 && allocs == allocBase && unchilds == 1, "child refused: freed after it leaves");
    childFail = 0;
    Arrive(&disk);
    RdcuMsIsSide.Left(NULL, &disk);
    {
        void *ddb = NULL;
        check(Aer(RDCUMS_IS_AEP_INITIALIZE, NULL, kids[0].Rec, 0, &ddb) == RDCUMS_IS_AEP_FAILURE && ddb == NULL &&
              ddbs == 0, "left before its devnode: its AEP_INITIALIZE refused");
    }
    Load();
    check(ndcb == 0 && ddbs == 0, "left before its devnode: no DDB, no DCB made");
    RdcuMsIsDpc();
    check(RdcuMsIsRecords() == 1, "left before its devnode: kept while its child stands");
    Drop();
    check(RdcuMsIsRecords() == 0 && allocs == allocBase, "left before its devnode: freed");
    Reset();
    MakeUnit(&disk, 0, 0, 512, 999);
    ddbFail = 1;
    Arrive(&disk);
    Load();
    check(ndcb == 0 && ddbs == 0 && kids[0].Rec->State == RDCUMS_IS_ST_NEW, "no DDB: no inquiry answered, no DCB");
    ddbFail = 0;
    kids[0].Loaded = 0;
    Load();
    check(ndcb == 1 && ddbs == 1 && RecOf(0)->State == RDCUMS_IS_ST_LIVE, "no DDB: the devnode taken when asked again");
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();
    check(RdcuMsIsRecords() == 0, "no DDB: ended and freed");
    Reset();
    insertFail = 1;
    MakeUnit(&disk, 0, 0, 512, 999);
    Arrive(&disk);
    Load();
    check(ndcb == 1 && !dcbs[0].Inserted && RecOf(0)->State == RDCUMS_IS_ST_ASKED && RecOf(0)->Dcb == NULL && logs >= 2,
          "insert failed: logged, no DCB taken");
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();
    check(RdcuMsIsRecords() == 1 && dcbs[0].Rec->State == RDCUMS_IS_ST_KEPT, "insert failed: kept for the session");
    insertFail = 0;
    check(badLockCalls == 0, "failures: no call with the lock held");
}

/* The bridge's pure part (rdcumsib.c; section 2.12). */
static void RDCUMS_IB_CALL IbAer(void *Aep, void *Ilb)
{
    (void)Aep;
    (void)Ilb;
}

static void TestBridge(void)
{
    static RDCUMS_IB_SIDE side = { RDCUMS_IB_MAGIC, RDCUMS_IB_VERSION, sizeof(RDCUMS_IB_SIDE), 0 };
    RDCUMS_IB_VALUE v;
    RDCUMS_IB_VALUE w;
    unsigned short id[40];
    unsigned int n;
    unsigned int f;
    int bad = 0;

    side.Aer = IbAer;
    RdcuMsIbValue(&side, &v);
    check(v.Magic == RDCUMS_IB_MAGIC && v.Version == RDCUMS_IB_VERSION && v.Side == &side, "bridge: the answer");
    check(RdcuMsIbCheck(&v, sizeof(v)) == &side, "bridge: the answer's table taken");
    check(RdcuMsIbCheck(&v, sizeof(v) - 1) == NULL && RdcuMsIbCheck(&v, sizeof(v) + 1) == NULL &&
          RdcuMsIbCheck(NULL, sizeof(v)) == NULL, "bridge: another length refused");
    w = v;
    w.Magic ^= 1;
    check(RdcuMsIbCheck(&w, sizeof(w)) == NULL, "bridge: another magic refused");
    w = v;
    w.Version = 2;
    check(RdcuMsIbCheck(&w, sizeof(w)) == NULL, "bridge: another version refused");
    w = v;
    w.Side = NULL;
    check(RdcuMsIbCheck(&w, sizeof(w)) == NULL, "bridge: no table refused");
    side.Magic = 0;
    check(RdcuMsIbCheck(&v, sizeof(v)) == NULL, "bridge: the table's magic checked");
    side.Magic = RDCUMS_IB_MAGIC;
    side.Version = 2;
    check(RdcuMsIbCheck(&v, sizeof(v)) == NULL, "bridge: the table's version checked");
    side.Version = RDCUMS_IB_VERSION;
    side.Size = 4;
    check(RdcuMsIbCheck(&v, sizeof(v)) == NULL, "bridge: the table's size checked");
    side.Size = sizeof(RDCUMS_IB_SIDE);
    side.Aer = NULL;
    check(RdcuMsIbCheck(&v, sizeof(v)) == NULL, "bridge: a table with no entry refused");
    side.Aer = IbAer;
    check(RdcuMsIbCheck(&v, sizeof(v)) == &side, "bridge: taken again");

    /* the answers with no table: the side's own for the notices */
    for (f = 0; f < 32; f++) {
        unsigned int want = RDCUMS_IS_AEP_FAILURE;
        if (f == 6) {
            want = RDCUMS_IS_AEP_NO_MORE_DEVICES;
        } else if (f == 1 || f == 2 || f == 3 || f == 4 || (f >= 7 && f <= 10) || (f >= 13 && f <= 22) ||
                   f == 26 || f == 28) {
            want = RDCUMS_IS_AEP_SUCCESS;
        }
        if (RdcuMsIbDefault(f) != want) {
            bad++;
            printf("  default %u answered otherwise\n", f);
        }
    }
    check(bad == 0 && RdcuMsIbDefault(0) == RDCUMS_IS_AEP_FAILURE && RdcuMsIbDefault(200) == RDCUMS_IS_AEP_FAILURE,
          "bridge: with no table the devnode refused, the notices success, the rest failure");

    /* the child's ids */
    n = RdcuMsIbChildId(RDCUMS_IP_DISK, 0, RDCUMS_IB_ID_DEVICE, NULL, 0);
    check(n == 15, "bridge: the device id's length with its zero");
    memset(id, 0x55, sizeof(id));
    check(RdcuMsIbChildId(RDCUMS_IP_DISK, 0, RDCUMS_IB_ID_DEVICE, id, 40) == 15 && id[0] == 'R' && id[6] == '\\' &&
          id[13] == 'k' && id[14] == 0 && id[15] == 0x5555, "bridge: RDCUMS\\GenDisk");
    memset(id, 0x55, sizeof(id));
    check(RdcuMsIbChildId(RDCUMS_IP_CD, 3, RDCUMS_IB_ID_HARDWARE, id, 40) == 17 && id[7] == 'G' && id[12] == 'R' &&
          id[14] == 'm' && id[15] == 0 && id[16] == 0 && id[17] == 0x5555, "bridge: RDCUMS\\GenCdRom, two zeros");
    memset(id, 0x55, sizeof(id));
    check(RdcuMsIbChildId(RDCUMS_IP_DISK, 7, RDCUMS_IB_ID_INSTANCE, id, 40) == 2 && id[0] == '7' && id[1] == 0 &&
          id[2] == 0x5555, "bridge: the instance id its number");
    memset(id, 0x55, sizeof(id));
    check(RdcuMsIbChildId(RDCUMS_IP_DISK, 15, RDCUMS_IB_ID_INSTANCE, id, 40) == 3 && id[0] == '1' && id[1] == '5' &&
          id[2] == 0, "bridge: a number of two digits");
    check(RdcuMsIbChildId(RDCUMS_IP_DISK, 0, RDCUMS_IB_ID_COMPATIBLE, id, 40) == 0 &&
          RdcuMsIbChildId(RDCUMS_IP_NONE, 0, RDCUMS_IB_ID_DEVICE, id, 40) == 0 &&
          RdcuMsIbChildId(RDCUMS_IP_DISK, 0, 9, id, 40) == 0 &&
          RdcuMsIbChildId(RDCUMS_IP_DISK, 100, RDCUMS_IB_ID_INSTANCE, id, 40) == 0, "bridge: what the child has not");
    memset(id, 0x55, sizeof(id));
    check(RdcuMsIbChildId(RDCUMS_IP_DISK, 0, RDCUMS_IB_ID_HARDWARE, id, 4) == 16 && id[3] == 'U' && id[4] == 0x5555,
          "bridge: nothing written past the room given");
}

/* The bridge's pure part under WINWDM.386 (rdcumsib.c; section 2.16). */
static void TestBridge95(void)
{
    static const unsigned short path[] = { 'S', 'y', 's', '\\', 'C', 'l', 'a', 's', 's', '\\', '0', '3' };
    static const unsigned short wide[] = { 's', 't', 'o', 'r', 'a', 'g', 'e', '\\', '0', '0', '0', '1', 0, 'x' };
    unsigned short odd[14];
    char out[16];

    /* the host by the DevLoader value */
    check(RdcuMsIbHost("*NTKERN", 8) == RDCUMS_IB_HOST_NTKERN && RdcuMsIbHost("*NTKERN", 7) == RDCUMS_IB_HOST_NTKERN &&
          RdcuMsIbHost("*ntKern\0\0", 9) == RDCUMS_IB_HOST_NTKERN, "95: *NTKERN, with or without its zero, any case");
    check(RdcuMsIbHost("*WDMKIT", 8) == RDCUMS_IB_HOST_WINWDM && RdcuMsIbHost("*wdmkit", 7) == RDCUMS_IB_HOST_WINWDM,
          "95: *WDMKIT, any case");
    check(RdcuMsIbHost("*IOS", 5) == RDCUMS_IB_HOST_NONE && RdcuMsIbHost("", 1) == RDCUMS_IB_HOST_NONE &&
          RdcuMsIbHost("*WDMKIT", 0) == RDCUMS_IB_HOST_NONE && RdcuMsIbHost(NULL, 8) == RDCUMS_IB_HOST_NONE,
          "95: another loader, an empty value or none: no host");
    check(RdcuMsIbHost("*NTKER", 6) == RDCUMS_IB_HOST_NONE && RdcuMsIbHost("*NTKERNX", 9) == RDCUMS_IB_HOST_NONE &&
          RdcuMsIbHost("*WDMKIT\0X", 9) == RDCUMS_IB_HOST_NONE && RdcuMsIbHost("NTKERN", 7) == RDCUMS_IB_HOST_NONE &&
          RdcuMsIbHost("*NTKERN", 6) == RDCUMS_IB_HOST_NONE,
          "95: a name cut short, longer, followed by more, or without its star: no host");

    /* the registry path in ASCII */
    memset(out, 0x55, sizeof(out));
    check(RdcuMsIbPathAnsi(path, sizeof(path), out, sizeof(out)) == 1 && memcmp(out, "Sys\\Class\\03", 13) == 0,
          "95: the path in ASCII with its zero");
    check(RdcuMsIbPathAnsi(path, sizeof(path), out, 12) == 0 && out[0] == 0 &&
          RdcuMsIbPathAnsi(path, sizeof(path), out, 13) == 1, "95: a path that does not fit with its zero refused");
    memcpy(odd, path, sizeof(path));
    odd[4] = 0xE9;
    check(RdcuMsIbPathAnsi(odd, sizeof(path), out, sizeof(out)) == 0 && out[0] == 0, "95: a character past 7Fh refused");
    odd[4] = 0;
    check(RdcuMsIbPathAnsi(odd, sizeof(path), out, sizeof(out)) == 0 &&
          RdcuMsIbPathAnsi(path, 0, out, sizeof(out)) == 0 && RdcuMsIbPathAnsi(NULL, 8, out, sizeof(out)) == 0 &&
          RdcuMsIbPathAnsi(path, 1, out, sizeof(out)) == 0 && RdcuMsIbPathAnsi(path, sizeof(path), NULL, 8) == 0,
          "95: a zero inside, an empty path, no path or no room refused");
    check(RdcuMsIbPathAnsi(path, 3, out, sizeof(out)) == 1 && out[0] == 'S' && out[1] == 0,
          "95: an odd byte count taken to its whole characters");

    /* the driver key names */
    check(RdcuMsIbSameKey(wide, sizeof(wide), "STORAGE\\0001", 13) == 1 &&
          RdcuMsIbSameKey(wide, 24, "Storage\\0001", 12) == 1, "95: the same name, any case, with or without zeros");
    check(RdcuMsIbSameKey(wide, sizeof(wide), "Storage\\0002", 13) == 0 &&
          RdcuMsIbSameKey(wide, sizeof(wide), "Storage\\00010", 14) == 0 &&
          RdcuMsIbSameKey(wide, sizeof(wide), "Storage\\000", 12) == 0 &&
          RdcuMsIbSameKey(wide, 22, "Storage\\0001", 13) == 0, "95: another name, longer or shorter, not the same");
    check(RdcuMsIbSameKey(wide, 0, "", 1) == 0 && RdcuMsIbSameKey(wide, sizeof(wide), "", 1) == 0 &&
          RdcuMsIbSameKey(NULL, 8, "a", 2) == 0 && RdcuMsIbSameKey(wide, sizeof(wide), NULL, 8) == 0,
          "95: an empty name or none never the same");
    memcpy(odd, wide, sizeof(wide));
    odd[2] = 0xEF;
    check(RdcuMsIbSameKey(odd, sizeof(wide), "St\357rage\\0001", 13) == 0, "95: the same character past 7Fh in both never the same");
    odd[2] = 'o';
    check(RdcuMsIbSameKey(odd, sizeof(wide), "St\357rage\\0001", 13) == 0, "95: a name byte past 7Fh never the same");

    /* the table's extent */
    check(RdcuMsIbInSystem(0xC0000000UL, 16) == 1 && RdcuMsIbInSystem(0xFFFFFFF0UL, 16) == 1 &&
          RdcuMsIbInSystem(0xFFFFFFFFUL, 1) == 1, "95: in the system arena to its last byte");
    check(RdcuMsIbInSystem(0xBFFFFFFFUL, 16) == 0 && RdcuMsIbInSystem(0x80001000UL, 16) == 0 &&
          RdcuMsIbInSystem(0xFFFFFFF1UL, 16) == 0 && RdcuMsIbInSystem(0xC0000000UL, 0) == 0,
          "95: below the arena, a wrap past 4 GB or a length of 0 refused");

    /* the port driver file's route, in both orders of the two loaders */
    check(RdcuMsIbRoute(RDCUMS_IB_HOST_NTKERN, RDCUMS_IB_HOST_NONE) == RDCUMS_IB_ROUTE_NTKERN &&
          RdcuMsIbRoute(RDCUMS_IB_HOST_WINWDM, RDCUMS_IB_HOST_NONE) == RDCUMS_IB_ROUTE_VALUE &&
          RdcuMsIbRoute(RDCUMS_IB_HOST_NONE, RDCUMS_IB_HOST_NONE) == RDCUMS_IB_ROUTE_REFUSE,
          "95: no table kept: NTKERN asked, the value read, or the devnode refused");
    check(RdcuMsIbRoute(RDCUMS_IB_HOST_NTKERN, RDCUMS_IB_HOST_NTKERN) == RDCUMS_IB_ROUTE_KEPT &&
          RdcuMsIbRoute(RDCUMS_IB_HOST_WINWDM, RDCUMS_IB_HOST_NTKERN) == RDCUMS_IB_ROUTE_REFUSE &&
          RdcuMsIbRoute(RDCUMS_IB_HOST_NONE, RDCUMS_IB_HOST_NTKERN) == RDCUMS_IB_ROUTE_REFUSE,
          "95: NTKERN's table kept first: its devnodes passed, a WINWDM.386 parent's refused");
    check(RdcuMsIbRoute(RDCUMS_IB_HOST_WINWDM, RDCUMS_IB_HOST_WINWDM) == RDCUMS_IB_ROUTE_KEPT &&
          RdcuMsIbRoute(RDCUMS_IB_HOST_NTKERN, RDCUMS_IB_HOST_WINWDM) == RDCUMS_IB_ROUTE_REFUSE &&
          RdcuMsIbRoute(7U, RDCUMS_IB_HOST_WINWDM) == RDCUMS_IB_ROUTE_REFUSE,
          "95: WINWDM.386's table kept first: its devnodes passed, an NTKERN parent's refused");
}

static void TestLargeWrite(void)
{
    /* The second command gathers the tail of the first scatter entry
       and the start of the next in an 8 KiB piece. */
    static const ULONG blocks[3] = {128, 16, 112};
    static const ULONG offsets[3] = {0, 128, 144};
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *io;
    RDCUMS_IP_SG sg[3];
    RDCUMS_REQ *q;
    unsigned int i;
    unsigned int scatter;
    long ioBase;

    Reset();
    nio = 0;
    MakeUnit(&disk, 0, 0x80, 512, 99999);
    disk.Info.MaxXfer = 0x100000UL;
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    ioBase = allocs;
    check(rec->Fields.MaxXfer == 0x10000UL && rec->Fields.MaxSg == RDCUMS_IP_MAX_SG,
          "large write: IOS limits with a unit configured for 1 MiB");

    for (i = 0; i < 256; i++) {
        memset(data + i * 512UL, (int)i, 512);
    }
    sg[0].Address = data;
    sg[0].Count = 130;
    sg[1].Address = data + 130UL * 512UL;
    sg[1].Count = 126;
    sg[2].Address = NULL;
    sg[2].Count = 0;

    for (scatter = 0; scatter < 2; scatter++) {
        unsigned int pieces = scatter ? 3 : 2;
        int doneBefore = ndone;
        io = Iop(rec, RDCUMS_IP_WRITE, 0, 256, scatter ? (void *)sg : (void *)data);
        if (scatter) {
            io->Ior.Flags = RDCUMS_IP_F_SCATTER;
        }
        Request(io);
        RdcuMsIsDpc();
        for (i = 0; i < pieces; i++) {
            ULONG count = scatter ? blocks[i] : 128UL;
            ULONG offset = scatter ? offsets[i] : i * 128UL;
            ULONG bytes = count * 512UL;

            q = Take();
            check(q != NULL && ndone == doneBefore, "large write: next piece before the IOS callback");
            if (q == NULL) {
                return;
            }
            check(q->CdbLength == 10 && q->Cdb[0] == 0x2A && q->Direction == RDCUMS_DIR_OUT &&
                  q->Cdb[5] == offset && q->Cdb[7] == 0 && q->Cdb[8] == count &&
                  q->Data != NULL && q->DataLength == bytes &&
                  memcmp(q->Data, data + offset * 512UL, bytes) == 0,
                  "large write: WRITE(10) carries the bytes and LBA for this piece");
            CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, bytes);
        }
        check(ndone == doneBefore + 1 && doneStatus[doneBefore] == RDCUMS_IP_S_SUCCESS &&
              nreq == 0 && rec->Outstanding == 0 && allocs == ioBase,
              "large write: one IOS success after all the pieces");
    }

    Request(Iop(rec, RDCUMS_IP_FLUSH, 0, 0, NULL));
    RdcuMsIsDpc();
    q = Take();
    check(q != NULL && q->Cdb[0] == 0x35 && q->DataLength == 0 && ndone == 2,
          "large write: a following flush reaches the core");
    if (q != NULL) {
        CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, 0);
    }
    check(ndone == 3 && doneStatus[2] == RDCUMS_IP_S_SUCCESS && rec->Outstanding == 0 &&
          nreq == 0 && allocs == ioBase, "large write: the flush returns once");
}

static void TestIo(void)
{
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *io;
    RDCUMS_REQ *q;
    unsigned char sense[18];
    long ioBase;

    Reset();
    nio = 0;
    MakeUnit(&disk, 0, 0x80, 512, 99999);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    ioBase = allocs;

    io = Iop(rec, RDCUMS_IP_READ, 100, 8, data);
    Request(io);
    check(nin == 1 && kicks >= 1 && submits == 0 && rec->Outstanding == 1, "read: queued, the DPC asked");
    RdcuMsIsDpc();
    check(submits == 1 && nreq == 1, "read: submitted from the DPC");
    q = reqs[0];
    check(q->CdbLength == 10 && q->Cdb[0] == 0x28 && q->Cdb[5] == 100 && q->Cdb[8] == 8 &&
          q->Data != NULL && q->Data != data && q->DataLength == 4096 && q->Direction == RDCUMS_DIR_IN &&
          q->Unit == &disk && q->Sense != NULL && q->Sense != io->Sense && q->SenseRoom == 18 &&
          allocs == ioBase, "read: the request in the side's block, not the IOP's memory");
    memset(data, 0, 4096);
    memset(q->Data, 0x6B, 4096);
    CompleteReq(Take(), RDCUMS_S_SUCCESS, 0, NULL, 4096);
    check(ndone == 1 && doneStatus[0] == RDCUMS_IP_S_SUCCESS && rec->Outstanding == 0, "read: answered");
    check(data[0] == 0x6B && data[4095] == 0x6B && allocs == ioBase, "read: the data copied in, the block freed");

    io = Iop(rec, RDCUMS_IP_READ, 0, 300, data);
    Request(io);
    RdcuMsIsDpc();
    CompleteReq(Take(), RDCUMS_S_SUCCESS, 0, NULL, 0x10000);
    check(nreq == 1 && reqs[0]->Cdb[5] == 128 && reqs[0]->DataLength == 0x10000 && ndone == 1,
          "read: the next piece from the completion");
    CompleteReq(Take(), RDCUMS_S_SUCCESS, 0, NULL, 0x10000);
    CompleteReq(Take(), RDCUMS_S_SUCCESS, 0, NULL, 44UL * 512UL);
    check(ndone == 2 && doneStatus[1] == RDCUMS_IP_S_SUCCESS && nreq == 0, "read: three pieces, one answer");

    io = Iop(rec, RDCUMS_IP_READ, 0, 8, data);
    Request(io);
    RdcuMsIsDpc();
    memset(data, 0, 4096);
    memset(reqs[0]->Data, 0x5A, 4096);
    while ((q = Take()) != NULL) {
        CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, 2048);
    }
    check(ndone == 3 && doneStatus[2] == RDCUMS_IP_S_MEDIA_ERROR, "read: short is a media error");
    check(data[2047] == 0x5A && data[2048] == 0, "read: no more copied in than was transferred");

    io = Iop(rec, RDCUMS_IP_READ, 0, 8, data);
    Request(io);
    RdcuMsIsDpc();
    memset(sense, 0, sizeof(sense));
    sense[0] = 0x70; sense[2] = 3; sense[7] = 10; sense[12] = 0x11;
    CompleteReq(Take(), RDCUMS_S_ERROR, 2, sense, 0);
    check(nreq == 1 && ndone == 3, "read: medium error gets one retry");
    if (nreq != 0) {
        CompleteReq(Take(), RDCUMS_S_ERROR, 2, sense, 0);
    }
    check(ndone == 4 && doneStatus[3] == RDCUMS_IP_S_MEDIA_ERROR, "read: repeated medium error failed");

    memset(data, 0x77, 4096);
    io = Iop(rec, RDCUMS_IP_WRITE, 0, 8, data);
    Request(io);
    RdcuMsIsDpc();
    check(nreq == 1 && reqs[0]->Cdb[0] == 0x2A && reqs[0]->Direction == RDCUMS_DIR_OUT &&
          reqs[0]->Data != data && ((unsigned char *)reqs[0]->Data)[0] == 0x77 &&
          ((unsigned char *)reqs[0]->Data)[4095] == 0x77, "write: WRITE(10), the data copied into the block");
    CompleteReq(Take(), RDCUMS_S_SUCCESS, 0, NULL, 4096);

    /* a kept transfer: the block kept, nothing read from it (question 706) */
    io = Iop(rec, RDCUMS_IP_READ, 0, 8, data);
    Request(io);
    RdcuMsIsDpc();
    memset(data, 0, 4096);
    memset(reqs[0]->Data, 0x44, 4096);
    q = Take();
    ndone = 0;
    CompleteReq(q, RDCUMS_S_KEPT, 0, NULL, 4096);
    check(ndone == 1 && doneStatus[0] == RDCUMS_IP_S_NO_DEVICE && data[0] == 0 && RdcuMsIsKept() == 1 &&
          allocs == ioBase && refillQueued, "kept: the IOP answered no device, the block kept, nothing copied");
    FFree(q);       /* release the fake only after it has left the reserve */
    RunRefill();
    ndone = 5;

    allocFail = 1;
    Request(Iop(rec, RDCUMS_IP_READ, 0, 8, data));
    RdcuMsIsDpc();
    allocFail = 0;
    check(ndone == 5 && nreq == 1 && rec->Submitting == 0,
          "reserve: an allocation failure at dispatch cannot fail a request");
    CompleteReq(Take(), RDCUMS_S_SUCCESS, 0, NULL, 4096);

    io = Iop(rec, RDCUMS_IP_FLUSH, 0, 0, NULL);
    Request(io);
    RdcuMsIsDpc();
    check(nreq == 1 && reqs[0]->Cdb[0] == 0x35 && reqs[0]->DataLength == 0, "flush: SYNCHRONIZE CACHE");
    CompleteReq(Take(), RDCUMS_S_SUCCESS, 0, NULL, 0);
    io = Iop(rec, RDCUMS_IP_EJECT_MEDIA, 0, 0, NULL);
    Request(io);
    RdcuMsIsDpc();
    check(nreq == 1 && reqs[0]->Cdb[0] == 0x1B && reqs[0]->Cdb[4] == 0x02, "eject: START STOP UNIT");
    CompleteReq(Take(), RDCUMS_S_SUCCESS, 0, NULL, 0);
    io = Iop(rec, RDCUMS_IP_LOCK_MEDIA, 0, 0, NULL);
    Request(io);
    RdcuMsIsDpc();
    check(nreq == 1 && reqs[0]->Cdb[0] == 0x1E && reqs[0]->Cdb[4] == 1, "lock: PREVENT");
    CompleteReq(Take(), RDCUMS_S_SUCCESS, 0, NULL, 0);
    io = Iop(rec, RDCUMS_IP_UNLOCK_MEDIA, 0, 0, NULL);
    Request(io);
    RdcuMsIsDpc();
    check(nreq == 1 && reqs[0]->Cdb[0] == 0x1E && reqs[0]->Cdb[4] == 0, "unlock: ALLOW");
    CompleteReq(Take(), RDCUMS_S_SUCCESS, 0, NULL, 0);
    ndone = 0;
    Request(Iop(rec, RDCUMS_IP_VERIFY, 0, 1, NULL));
    Request(Iop(rec, RDCUMS_IP_COMPUTE_GEOM, 0, 0, NULL));
    Request(Iop(rec, RDCUMS_IP_LOAD_MEDIA, 0, 0, NULL));
    Request(Iop(rec, 0x33, 0, 0, NULL));
    RdcuMsIsDpc();
    check(nreq == 0 && ndone == 4 && doneStatus[0] == 0 && doneStatus[1] == 0 && doneStatus[2] == 0 &&
          doneStatus[3] == RDCUMS_IP_S_INVALID_COMMAND, "others: answered by the side");
    ndone = 0;
    io = Iop(rec, RDCUMS_IP_READ, 0, 1, data);
    io->Ior.Flags = RDCUMS_IP_F_CHAR;
    io->Ior.Count = 100;
    Request(io);
    RdcuMsIsDpc();
    check(nreq == 0 && doneStatus[0] == RDCUMS_IP_S_INVALID_COMMAND, "read: a byte count of no block refused");
    submitAnswer = RDCUCL_E_REFUSED;
    Request(Iop(rec, RDCUMS_IP_READ, 0, 1, data));
    RdcuMsIsDpc();
    check(ndone == 2 && doneStatus[1] == RDCUMS_IP_S_NO_DEVICE && submits > 0, "refused submission: no device, once");
    submitAnswer = RDCUCL_E_PARAM;
    Request(Iop(rec, RDCUMS_IP_READ, 0, 1, data));
    RdcuMsIsDpc();
    check(ndone == 3 && doneStatus[2] == RDCUMS_IP_S_INVALID_COMMAND && rec->Outstanding == 0 &&
          rec->Submitting == 0, "refused submission: invalid");
    submitAnswer = RDCUCL_OK;

    /* protected */
    disk.Info.WriteProtect = 1;
    RdcuMsIsSide.Changed(NULL, &disk);
    ndone = 0;
    Request(Iop(rec, RDCUMS_IP_WRITE, 0, 1, data));
    RdcuMsIsDpc();
    check(nreq == 0 && doneStatus[0] == RDCUMS_IP_S_WRITE_PROTECT, "write: protected, nothing sent");
    disk.Info.WriteProtect = 0;
    RdcuMsIsSide.Changed(NULL, &disk);
    check(badLockCalls == 0, "io: no call with the lock held");
}

/* Inside A's callback: the medium changes again and B, taken with the
   earlier stamp, is answered CHANGED and published first. */
static RDCUMS_IS_REC *hookRec;
static void HookNewer(RDCUMS_IS_IO *Io)
{
    (void)Io;
    disk.Info.MediumGen = 3;
    RdcuMsIsSide.Changed(NULL, &disk);
    Request(Iop(hookRec, RDCUMS_IP_READ, 0, 1, data));
    RdcuMsIsDpc();
}

static void TestMedium(void)
{
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *a, *b;

    Reset();
    nio = 0;
    MakeUnit(&disk, 0, 0x80, 512, 999);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    Request(Iop(rec, RDCUMS_IP_MEDIA_CHECK, 0, 0, NULL));
    RdcuMsIsDpc();
    check(ndone == 1 && doneStatus[0] == RDCUMS_IP_S_SUCCESS, "media check: unchanged");

    /* a change: a PEEK tells nothing; two reads queued for the earlier
       medium are both answered CHANGED; a read after is run */
    disk.Info.MediumGen = 2;
    disk.Info.LastLbaLow = 1999;
    RdcuMsIsSide.Changed(NULL, &disk);
    ndone = 0;
    Request(Iop(rec, RDCUMS_IP_MEDIA_CHECK, 0, 0, NULL));
    RdcuMsIsDpc();
    check(doneStatus[0] == RDCUMS_IP_S_UNCERTAIN_MEDIA && rec->Snapshot == 1 && rec->Seq == 0, "peek: changed, nothing told or published");
    check(dcbs[0].Sized >= 1 && dcbs[0].SizeLow == 2000, "peek: the new size written into the DCB first");
    a = Iop(rec, RDCUMS_IP_READ, 0, 1, data);
    b = Iop(rec, RDCUMS_IP_READ, 0, 1, data);
    Request(a);
    Request(b);
    RdcuMsIsDpc();
    check(nreq == 0 && ndone == 3 && doneStatus[1] == RDCUMS_IP_S_UNCERTAIN_MEDIA &&
          doneStatus[2] == RDCUMS_IP_S_UNCERTAIN_MEDIA, "two queued for the earlier medium: both CHANGED");
    check(rec->Snapshot == 2, "the told generation published after the callback");
    Request(Iop(rec, RDCUMS_IP_READ, 0, 1, data));
    RdcuMsIsDpc();
    check(nreq == 1, "a read taken after the delivery runs");
    /* the stamp the side's watch passed it with goes to the unit core, so
       that the core's watch tells no change the side told (design record
       0022, section 13; question 851) */
    check(nreq == 1 && (reqs[0]->Flags & RDCUMS_RQ_STAMPED) != 0 && reqs[0]->Stamp == 2,
          "a disk's request carries the side's stamp to the unit core");
    CompleteReq(Take(), RDCUMS_S_SUCCESS, 0, NULL, 512);

    /* an older callback returning after a newer one moves nothing back */
    disk.Info.MediumGen = 4;
    RdcuMsIsSide.Changed(NULL, &disk);
    hookRec = rec;
    a = Iop(rec, RDCUMS_IP_READ, 0, 1, data);
    Request(a);
    disk.Info.MediumGen = 5;
    doneHook = HookNewer;
    RdcuMsIsDpc();
    check(rec->Snapshot == 3, "ordering: the newer CHANGED published, the older one not after it");
    check(rec->PublishedSeq == rec->Seq, "ordering: the newest sequence stands");
    check(rec->Snapshot == rec->Watch.Told, "ordering: the newer CHANGED's generation stands");

    /* TAKE takes and publishes */
    disk.Info.MediumGen = 9;
    RdcuMsIsSide.Changed(NULL, &disk);
    ndone = 0;
    Request(Iop(rec, RDCUMS_IP_MEDIA_CHECK_RESET, 0, 0, NULL));
    RdcuMsIsDpc();
    check(doneStatus[0] == RDCUMS_IP_S_UNCERTAIN_MEDIA && rec->Snapshot == 9, "take: changed and published");
    Request(Iop(rec, RDCUMS_IP_MEDIA_CHECK_RESET, 0, 0, NULL));
    RdcuMsIsDpc();
    check(doneStatus[1] == RDCUMS_IP_S_SUCCESS, "take: then unchanged");

    /* no medium; a medium of another block size */
    disk.Info.MediumReady = 0;
    disk.Info.MediumGen = 10;
    RdcuMsIsSide.Changed(NULL, &disk);
    ndone = 0;
    Request(Iop(rec, RDCUMS_IP_MEDIA_CHECK_RESET, 0, 0, NULL));
    RdcuMsIsDpc();
    Request(Iop(rec, RDCUMS_IP_READ, 0, 1, data));
    RdcuMsIsDpc();
    check(doneStatus[0] == RDCUMS_IP_S_NO_MEDIA && doneStatus[1] == RDCUMS_IP_S_NO_MEDIA && nreq == 0,
          "no medium: looks and reads");
    disk.Info.MediumReady = 1;
    disk.Info.BlockSize = 4096;
    disk.Info.MediumGen = 11;
    logs = 0;
    RdcuMsIsSide.Changed(NULL, &disk);
    RdcuMsIsSide.Changed(NULL, &disk);
    check(logs == 1, "another block size: logged once");
    Request(Iop(rec, RDCUMS_IP_MEDIA_CHECK_RESET, 0, 0, NULL));
    RdcuMsIsDpc();
    Request(Iop(rec, RDCUMS_IP_READ, 0, 1, data));
    RdcuMsIsDpc();
    check(doneStatus[2] == RDCUMS_IP_S_NO_MEDIA && doneStatus[3] == RDCUMS_IP_S_NO_MEDIA && nreq == 0,
          "another block size: served as none");

    /* an empty drive at the arrival */
    Reset();
    MakeUnit(&disk2, 0, 0x80, 0, 0);
    Arrive(&disk2);
    Load();
    rec = RecOf(0);
    check(dcbs[0].F.SectorsLow == 0 && dcbs[0].F.BlockSize == 512, "empty drive: a DCB of size 0");
    disk2.Info.MediumReady = 1;
    disk2.Info.BlockSize = 512;
    disk2.Info.LastLbaLow = 4095;
    disk2.Info.MediumGen = 2;
    RdcuMsIsSide.Changed(NULL, &disk2);
    Request(Iop(rec, RDCUMS_IP_READ, 0, 1, data));
    RdcuMsIsDpc();
    check(doneStatus[0] == RDCUMS_IP_S_UNCERTAIN_MEDIA && dcbs[0].SizeLow == 4096 && dcbs[0].Writeable,
          "empty drive: its size written at the first CHANGED");

    /* a medium of another block size there at the arrival */
    Reset();
    MakeUnit(&disk2, 0, 0x80, 4096, 99);
    logs = 0;
    Arrive(&disk2);
    check(logs == 1, "another block size at the arrival: logged");
    Load();
    check(RecOf(0) != NULL && RecOf(0)->Warned && !RecOf(0)->Served, "another block size at the arrival: served as none");
    logs = 1;
    RdcuMsIsSide.Changed(NULL, &disk2);
    check(logs == 1, "another block size at the arrival: not logged again");
    check(badLockCalls == 0, "medium: no call with the lock held");
}

static void TestScatterIo(void)
{
    static unsigned char pages[8][4096];
    static unsigned char run[16384];
    RDCUMS_IP_SG sg[9];
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *io;
    RDCUMS_REQ *q;
    unsigned int i;
    unsigned int commands;

    Reset();
    nio = 0;
    MakeUnit(&disk, 0, 0x80, 512, 99999);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    for (i = 0; i < 8; i++) {
        sg[i].Count = 8;
        sg[i].Address = pages[i];
        memset(pages[i], (int)(i + 1), 4096);
    }
    sg[8].Count = 0;
    sg[8].Address = NULL;

    io = Iop(rec, RDCUMS_IP_WRITE, 64, 64, sg);
    io->Ior.Flags = RDCUMS_IP_F_SCATTER;
    Request(io);
    RdcuMsIsDpc();
    commands = 0;
    i = 0;
    while ((q = Take()) != NULL && commands < 64) {
        unsigned long offset;

        check(q->Cdb[0] == 0x2A && q->Cdb[8] == 16 && q->DataLength == 8192,
              "scatter write: two IOS pages per command");
        check(((q->Flags & RDCUMS_RQ_CONTINUE_IO) != 0) == (commands != 0),
              "scatter write: only later pieces continue the running I/O");
        for (offset = 0; offset + 4096 <= q->DataLength && i < 8; offset += 4096, i++) {
            check(memcmp((unsigned char *)q->Data + offset, pages[i], 4096) == 0,
                  "scatter write: bytes gathered in logical order");
        }
        commands++;
        CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, q->DataLength);
    }
    check(commands == 4 && ndone == 1 && doneStatus[0] == RDCUMS_IP_S_SUCCESS,
          "scatter write: eight pages complete once after four commands");

    io = Iop(rec, RDCUMS_IP_READ, 64, 64, sg);
    io->Ior.Flags = RDCUMS_IP_F_SCATTER;
    Request(io);
    RdcuMsIsDpc();
    q = Take();
    memset(q->Data, 0x5A, q->DataLength);
    CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, 4097);
    check(ndone == 1 && nreq == 1, "scatter read: a short transfer is retried");
    while ((q = Take()) != NULL) {
        CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, 4097);
    }
    check(ndone == 2 && doneStatus[1] == RDCUMS_IP_S_MEDIA_ERROR && nreq == 0,
          "scatter read: exhausted retries answer once");
    check(pages[0][4095] == 0x5A && pages[1][0] == 0x5A && pages[1][1] == 2 && pages[2][0] == 3,
          "scatter read: copy back exactly what transferred across the first boundary");
    while ((q = Take()) != NULL) {
        CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, q->DataLength);
    }

    io = Iop(rec, RDCUMS_IP_WRITE, 64, 24, sg);
    io->Ior.Flags = RDCUMS_IP_F_SCATTER;
    allocLimit = 6144;
    Request(io);
    RdcuMsIsDpc();
    q = Take();
    check(q != NULL && q->DataLength == 8192 && q->Cdb[8] == 16,
          "scatter write: allocation pressure does not shrink a reserved piece");
    if (q != NULL) {
        CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, q->DataLength);
    }
    q = Take();
    check(q != NULL && q->Cdb[5] == 80 && q->DataLength == 4096 &&
          (q->Flags & RDCUMS_RQ_CONTINUE_IO) != 0 && memcmp(q->Data, pages[2], 4096) == 0,
          "scatter write: the next piece preserves position, data and continuation priority");
    if (q != NULL) {
        CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, q->DataLength);
    }
    allocLimit = 0;
    check(ndone == 3 && doneStatus[2] == RDCUMS_IP_S_SUCCESS,
          "scatter write: reserve completes the original IOP once");

    rec->Fields.MaxXfer = 12288;
    sg[0].Count = 32;
    sg[0].Address = run;
    sg[1].Count = 0;
    sg[1].Address = NULL;
    io = Iop(rec, RDCUMS_IP_READ, 64, 32, sg);
    io->Ior.Flags = RDCUMS_IP_F_SCATTER;
    Request(io);
    RdcuMsIsDpc();
    q = Take();
    check(q != NULL && q->Cdb[8] == 24 && q->DataLength == 12288,
          "scatter read: one large run can use the DCB limit");
    if (q != NULL) {
        CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, q->DataLength);
    }
    q = Take();
    check(q != NULL && (q->Flags & RDCUMS_RQ_CONTINUE_IO) == 0,
          "scatter read: an IOR above the DCB limit continues in arrival order");
    while (q != NULL) {
        CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, q->DataLength);
        q = Take();
    }
    check(ndone == 4 && doneStatus[3] == RDCUMS_IP_S_SUCCESS,
          "scatter read: one large run completes once");
}

static void TestCdContinuation(void)
{
    static unsigned char pages[3][4096];
    static unsigned char rs[6] = { 0x03, 0, 0, 0, 18, 0 };
    RDCUMS_IP_SG sg[4];
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *read;
    RDCUMS_IS_IO *sense;
    RDCUMS_REQ *first;
    RDCUMS_REQ *q;
    unsigned int i;

    Reset();
    nio = 0;
    MakeUnit(&cd, 5, 0x80, 2048, 999);
    Arrive(&cd);
    Load();
    rec = RecOf(0);
    for (i = 0; i < 3; i++) {
        sg[i].Count = 2;
        sg[i].Address = pages[i];
    }
    sg[3].Count = 0;
    sg[3].Address = NULL;

    read = Iop(rec, RDCUMS_IP_READ, 0, 6, sg);
    read->Ior.Flags = RDCUMS_IP_F_SCATTER;
    Request(read);
    RdcuMsIsDpc();
    first = Take();
    check(first != NULL && first->Cdb[0] == 0x28 && first->Cdb[8] == 4 &&
          first->DataLength == 8192, "cd scatter: first READ uses four CD blocks");
    if (first == NULL) {
        return;
    }

    sense = Iop(rec, RDCUMS_IP_REQUEST_SENSE, 0, 0, NULL);
    sense->HasSrb = 1;
    sense->Srb.Cdb = rs;
    sense->Srb.CdbLength = sizeof(rs);
    Request(sense);
    RdcuMsIsDpc();
    check(ndone == 1 && sense->IorStatus == RDCUMS_IP_S_SUCCESS && nreq == 1,
          "cd scatter: IOS gets the sense acknowledgement while its copy stays queued");

    CompleteReq(first, RDCUMS_S_SUCCESS, 0, NULL, first->DataLength);
    check(nreq == 2 && reqs[0]->Cdb[0] == 0x03 && reqs[0]->DataLength == 0 &&
          reqs[1]->Cdb[0] == 0x28 && reqs[1]->Cdb[5] == 4 && reqs[1]->Cdb[8] == 2 &&
          reqs[1]->DataLength == 4096 && (reqs[1]->Flags & RDCUMS_RQ_CONTINUE_IO) == 0,
          "cd scatter: queued sense clear precedes the next two CD blocks");
    while ((q = Take()) != NULL) {
        CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, q->DataLength);
    }
    check(ndone == 2 && read->IorStatus == RDCUMS_IP_S_SUCCESS && rec->Given == NULL,
          "cd scatter: the read and acknowledged sense each call back once");
}

static RDCUMS_IS_IO *QueueCdAcknowledgement(RDCUMS_IS_REC *Rec)
{
    static unsigned char rs[6] = { 0x03, 0, 0, 0, 18, 0 };
    RDCUMS_IS_IO *io = Iop(Rec, RDCUMS_IP_REQUEST_SENSE, 0, 0, NULL);

    io->HasSrb = 1;
    io->Srb.Cdb = rs;
    io->Srb.CdbLength = sizeof(rs);
    Request(io);
    return io;
}

static void TestCdAcknowledgement(void)
{
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *sense;
    RDCUMS_REQ *kept;
    RDCUMS_REQ *q;
    unsigned long calls;
    int keep;

    for (keep = 0; keep <= 1; keep++) {
        Reset();
        MakeUnit(&cd, 5, 0x80, 2048, 999);
        Arrive(&cd);
        Load();
        rec = RecOf(0);
        Request(Iop(rec, RDCUMS_IP_READ, 1, 1, data));
        Request(Iop(rec, RDCUMS_IP_READ, 2, 1, data));
        RdcuMsIsDpc();
        kept = NULL;
        if (keep) {
            kept = Take();
            CompleteReq(kept, RDCUMS_S_KEPT, 0, NULL, 0);
        }

        calls = allocCalls;
        sense = QueueCdAcknowledgement(rec);
        RdcuMsIsDpc();
        check(ndone == keep + 1 && doneIo[keep] == sense &&
              doneStatus[keep] == RDCUMS_IP_S_SUCCESS && rec->WaitHead == NULL &&
              nreq == 3 - keep && reqs[nreq - 1]->Cdb[0] == 0x03 &&
              reqs[nreq - 1]->DataLength == 0 && allocCalls == calls,
              keep ? "cd ack: busy and kept data blocks cannot delay the callback" :
                     "cd ack: two busy data blocks cannot delay the callback");

        if (kept != NULL) {
            FFree(kept);
            RunRefill();
        }
        while ((q = Take()) != NULL) {
            CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, q->DataLength);
            RdcuMsIsDpc();
        }
        check(ndone == 3 && rec->Outstanding == 0,
              "cd ack: the private sense clear never calls IOS back again");
        RdcuMsIsSide.Left(NULL, &cd);
        Drop();
        check(allocs == allocBase, "cd ack: departure releases the reserve");
    }
}

static void CheckAnswerOnce(RDCUMS_IS_IO *Io, unsigned int Status, const char *What);

static void TestOverlappingCdAcknowledgements(void)
{
    static const unsigned char noMedia[18] = { 0x70, 0, 2, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0x3A };
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *read[2];
    RDCUMS_IS_IO *sense[2];
    RDCUMS_REQ *q;
    unsigned long calls;
    int i;

    Reset();
    MakeUnit(&cd, 5, 0x80, 2048, 999);
    Arrive(&cd);
    Load();
    rec = RecOf(0);
    for (i = 0; i < 2; i++) {
        read[i] = Iop(rec, RDCUMS_IP_READ, i, 1, data);
        Request(read[i]);
    }
    RdcuMsIsDpc();
    calls = allocCalls;
    for (i = 0; i < 2; i++) {
        q = Take();
        check(q != NULL && q->Cdb[0] == 0x28 && q->Cdb[5] == i,
              "cd ack overlap: reads precede the sense clear in command order");
        if (q == NULL) {
            return;
        }
        CompleteReq(q, RDCUMS_S_ERROR, 0x02, noMedia, 0);
        CheckAnswerOnce(read[i], RDCUMS_IP_S_NO_MEDIA, "cd ack overlap: each read fails once");
        sense[i] = QueueCdAcknowledgement(rec);
        RdcuMsIsDpc();
        CheckAnswerOnce(sense[i], RDCUMS_IP_S_SUCCESS, "cd ack overlap: each acknowledgement succeeds immediately once");
        check(nreq == 2 - i && rec->WaitHead == NULL && allocCalls == calls,
              "cd ack overlap: both acknowledgements share one private clear");
    }
    q = Take();
    check(q != NULL && q->Cdb[0] == 0x03 && q->DataLength == 0,
          "cd ack overlap: the shared clear is last");
    if (q != NULL) {
        CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, 0);
    }
    check(ndone == 4 && nreq == 0 && rec->Outstanding == 0 && !rec->AckBusy,
          "cd ack overlap: completing the clear leaves exactly four callbacks");
    RdcuMsIsSide.Left(NULL, &cd);
    Drop();
    check(allocs == allocBase, "cd ack overlap: departure releases the reserve");
}

static void TestCdAcknowledgementHeader(void)
{
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *sense;
    RDCUMS_REQ *kept;
    RDCUMS_REQ *q;
    unsigned long calls;

    Reset();
    MakeUnit(&cd, 5, 0x80, 2048, 999);
    Arrive(&cd);
    Load();
    rec = RecOf(0);
    calls = allocCalls;
    sense = QueueCdAcknowledgement(rec);
    RdcuMsIsDpc();
    CheckAnswerOnce(sense, RDCUMS_IP_S_SUCCESS, "cd ack header: the original acknowledgement succeeds once");
    kept = Take();
    if (kept == NULL) {
        return;
    }
    CompleteReq(kept, RDCUMS_S_KEPT, 0, NULL, 0);
    check(refillQueued && !rec->AckBusy && rec->AckBlock == NULL,
          "cd ack header: keeping the header immediately requests a work refill");
    sense = QueueCdAcknowledgement(rec);
    RdcuMsIsDpc();
    CheckAnswerOnce(sense, RDCUMS_IP_S_SUCCESS, "cd ack header: an acknowledgement succeeds once with a kept header");
    check(nreq == 0 && ndone == 2 && rec->WaitHead == NULL &&
          refillQueued && allocCalls == calls,
          "cd ack header: a kept header requires only a work refill");
    RunRefill();
    q = Take();
    check(q == NULL && ndone == 2, "cd ack header: refill does not queue a delayed clear");
    if (q != NULL) {
        CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, 0);
    }
    QueueCdAcknowledgement(rec);
    RdcuMsIsDpc();
    q = Take();
    check(q != NULL && q != kept && ndone == 3 && doneStatus[2] == RDCUMS_IP_S_SUCCESS &&
          allocCalls == calls + 1, "cd ack header: work installs a new private header");
    FFree(kept);
    RdcuMsIsSide.Left(NULL, &cd);
    Drop();
    check(RdcuMsIsRecords() == 1, "cd ack header: an orphaned header pins the record");
    if (q != NULL) {
        CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, 0);
    }
    Drop();
    check(ndone == 3 && RdcuMsIsRecords() == 0 && allocs == allocBase,
          "cd ack header: orphan completion releases the record without another callback");
}

static void TestCdHeaderArrivalFailure(void)
{
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *sense;
    unsigned long calls;

    Reset();
    MakeUnit(&cd, 5, 0x80, 2048, 999);
    failAllocCall = allocCalls + 2;
    Arrive(&cd);
    check(logs == 1, "cd ack arrival: failed header allocation is logged");
    Load();
    rec = RecOf(0);
    check(rec != NULL && rec->Blocks == 2 && rec->AckBlock == NULL,
          "cd ack arrival: only the header allocation failed");
    if (rec == NULL) {
        return;
    }
    calls = allocCalls;
    sense = QueueCdAcknowledgement(rec);
    RdcuMsIsDpc();
    CheckAnswerOnce(sense, RDCUMS_IP_S_SUCCESS, "cd ack arrival: a missing header still gets one acknowledgement");
    check(nreq == 0 && rec->WaitHead == NULL && refillQueued && allocCalls == calls,
          "cd ack arrival: refill is requested without waiting or allocating in DPC");
    RunRefill();
    check(nreq == 0 && rec->AckBlock != NULL && allocCalls == calls + 1,
          "cd ack arrival: work refills the header for future commands");
    RdcuMsIsSide.Left(NULL, &cd);
    Drop();
    check(allocs == allocBase, "cd ack arrival: departure releases the reserve");
}

static void TestSrb(void)
{
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *io;
    static unsigned char cdb10[10] = { 0x28, 0, 0, 0, 0, 16, 0, 0, 1, 0 };
    static unsigned char tur[6] = { 0, 0, 0, 0, 0, 0 };
    unsigned char sense[18];
    static unsigned char a[2048];
    RDCUMS_IP_SG sg[2];

    Reset();
    nio = 0;
    MakeUnit(&cd, 5, 0x80, 2048, 999);
    Arrive(&cd);
    Load();
    rec = RecOf(0);

    io = Iop(rec, RDCUMS_IP_READ, 0, 0, NULL);
    io->HasSrb = 1;
    io->Srb.Function = 0;
    io->Srb.CdbLength = 10;
    io->Srb.Cdb = cdb10;
    io->Srb.SrbFlags = 0x40;
    io->Srb.DataTransferLength = 2048;
    io->Srb.HasData = 1;
    io->Srb.SenseInfoBufferLength = 14;
    io->Srb.HasSense = 1;
    io->Srb.TimeOutValue = 10;
    io->SrbData = data;
    Request(io);
    RdcuMsIsDpc();
    check(nreq == 1 && reqs[0]->Cdb[0] == 0x28 && reqs[0]->Data != data && reqs[0]->DataLength == 2048 &&
          reqs[0]->TimeoutMs == 10000 && reqs[0]->Direction == RDCUMS_DIR_IN, "srb: one for one, in the side's block");
    check(nreq == 1 && (reqs[0]->Flags & RDCUMS_RQ_STAMPED) == 0,
          "srb: a CD's request not stamped by the side: the core stamps it as it queues it");
    memset(data, 0, 2048);
    memset(reqs[0]->Data, 0x21, 2048);
    memset(sense, 0, sizeof(sense));
    sense[0] = 0x70; sense[2] = 5; sense[7] = 10; sense[12] = 0x24;
    CompleteReq(Take(), RDCUMS_S_ERROR, 2, sense, 0);
    check(ndone == 1 && doneStatus[0] == RDCUMS_IP_S_SUCCESS && io->Answer.SrbStatus == (0x04 | 0x80) &&
          io->Answer.ScsiStatus == 2 && io->Answer.SenseCopy == 14, "srb: check condition with sense, bounded");
    check(data[0] == 0 && io->Sense[12] == 0x24, "srb: a failure that moved nothing copies no data, its sense copied");

    io = Iop(rec, RDCUMS_IP_READ, 0, 0, NULL);
    io->HasSrb = 1;
    io->Srb.Function = 0x10;
    Request(io);
    RdcuMsIsDpc();
    check(nreq == 0 && io->Answer.SrbStatus == 1 && doneStatus[1] == RDCUMS_IP_S_SUCCESS, "srb: another function, nothing to do");

    io = Iop(rec, RDCUMS_IP_READ, 0, 0, NULL);
    io->HasSrb = 1;
    io->Srb.Function = 0;
    io->Srb.CdbLength = 0;
    io->Srb.Cdb = cdb10;
    Request(io);
    RdcuMsIsDpc();
    check(nreq == 0 && io->Answer.SrbStatus == 0x06 && doneStatus[2] == RDCUMS_IP_S_INVALID_COMMAND, "srb: refused by the plan");

    /* the IOR's list, bounced */
    memset(a, 0x5A, sizeof(a));
    sg[0].Count = 1; sg[0].Address = a;
    sg[1].Count = 0; sg[1].Address = NULL;
    io = Iop(rec, RDCUMS_IP_READ, 0, 1, sg);
    io->Ior.Flags = RDCUMS_IP_F_SCATTER;
    io->HasSrb = 1;
    io->Srb.Function = 0;
    io->Srb.CdbLength = 10;
    io->Srb.Cdb = cdb10;
    io->Srb.SrbFlags = 0x40;
    io->Srb.DataTransferLength = 2048;
    io->Srb.HasData = 1;
    io->Srb.SenseInfoBufferLength = 18;
    io->Srb.HasSense = 1;
    io->SrbData = NULL;
    Request(io);
    RdcuMsIsDpc();
    check(nreq == 1 && reqs[0]->Data != a && reqs[0]->Data != NULL && allocs > 0, "srb: the list bounced");
    memset(reqs[0]->Data, 0x33, 2048);
    CompleteReq(Take(), RDCUMS_S_SUCCESS, 0, NULL, 2048);
    check(a[0] == 0x33 && a[2047] == 0x33 && io->Answer.SrbStatus == 1 && io->Answer.DataTransferLength == 2048,
          "srb: read data copied back to the list");

    /* the same, short: no more copied back than was read */
    memset(a, 0x5A, sizeof(a));
    io = Iop(rec, RDCUMS_IP_READ, 0, 1, sg);
    io->Ior.Flags = RDCUMS_IP_F_SCATTER;
    io->HasSrb = 1;
    io->Srb.Function = 0;
    io->Srb.CdbLength = 10;
    io->Srb.Cdb = cdb10;
    io->Srb.SrbFlags = 0x40;
    io->Srb.DataTransferLength = 2048;
    io->Srb.HasData = 1;
    io->Srb.SenseInfoBufferLength = 18;
    io->Srb.HasSense = 1;
    io->SrbData = NULL;
    Request(io);
    RdcuMsIsDpc();
    memset(reqs[0]->Data, 0x33, 2048);
    CompleteReq(Take(), RDCUMS_S_SUCCESS, 0, NULL, 512);
    check(a[511] == 0x33 && a[512] == 0x5A, "srb: a short read copies back what it read alone");

    /* the recorded CD request (docs/testing/storage-probe-98-me.md, reading
       14): REQUEST SENSE with no data buffer and a transfer length of 0, as
       the I/O Supervisor's IOR_REQUEST_SENSE sends it. The worker cannot
       run until IOS gets the callback. Its copy still drains afterward. */
    {
        static unsigned char rs[6] = { 0x03, 0, 0, 0, 18, 0 };
        long ioBase = allocs;
        int done0 = ndone;
#if defined(RDCUMS_WD_BOOT)
        long before = allocs;

        /* Pin the CD record to exercise accounting for a detached IOP. */
        rec->BootPin = 1;
#endif
        io = Iop(rec, RDCUMS_IP_REQUEST_SENSE, 0, 0, NULL);
        io->HasSrb = 1;
        io->Srb.Function = 0;
        io->Srb.CdbLength = 6;
        io->Srb.Cdb = rs;
        io->Srb.SrbFlags = 0x40;
        io->Srb.DataTransferLength = 0;
        io->Srb.HasData = 0;
        io->Srb.SenseInfoBufferLength = 14;
        io->Srb.HasSense = 1;
        io->SrbData = NULL;
        Request(io);
        RdcuMsIsDpc();
        check(nreq == 1 && reqs[0]->Cdb[0] == 0x03 && reqs[0]->Data == NULL && reqs[0]->DataLength == 0 &&
              reqs[0]->Direction == RDCUMS_DIR_NONE, "srb: a REQUEST SENSE with no data given to the core");
        check(ndone == done0 + 1 && io->IorStatus == RDCUMS_IP_S_SUCCESS && io->Answer.SrbStatus == 1 &&
              io->Answer.DataTransferLength == 0 && io->Answer.SenseCopy == 0 && io->Blk == NULL,
              "srb: a REQUEST SENSE with no data detached and completed before the worker ran");
#if defined(RDCUMS_WD_BOOT)
        check(rec->Given == NULL && io->Blk == NULL && rec->Outstanding == 0 &&
              rec->Transport == 1 && RdcuMsIsBootIdle(rec) == 0 && allocs == before,
              "boot drain: acknowledged IOP leaves exactly one transport counted");
#endif
        if (nreq == 1) {
            CompleteReq(Take(), RDCUMS_S_SUCCESS, 0, NULL, 0);
        }
        check(ndone == done0 + 1 && rec->Given == NULL, "srb: the worker cannot call back a second time");
        check(allocs == ioBase, "srb: completion of the acknowledged request releases its block");
#if defined(RDCUMS_WD_BOOT)
        check(rec->Transport == 0 && RdcuMsIsBootIdle(rec) == 1 && allocs == before,
              "boot drain: acknowledged transport releases once on completion");
#endif

        submitAnswer = RDCUCL_E_REFUSED;
        io = Iop(rec, RDCUMS_IP_REQUEST_SENSE, 0, 0, NULL);
        io->HasSrb = 1;
        io->Srb.Function = 0;
        io->Srb.CdbLength = sizeof(rs);
        io->Srb.Cdb = rs;
        Request(io);
        RdcuMsIsDpc();
        check(ndone == done0 + 2 && io->IorStatus == RDCUMS_IP_S_NO_DEVICE &&
              nreq == 0 && rec->Given == NULL && io->Blk == NULL && rec->InUse == 0,
              "srb: refusal on the no-wait path still fails the IOP");
        check(allocs == ioBase && rec->AckBlock != NULL && !rec->AckBusy,
              "srb: refusal on the no-wait path returns its dedicated header");
        submitAnswer = RDCUCL_OK;
#if defined(RDCUMS_WD_BOOT)
        check(rec->Transport == 0 && RdcuMsIsBootIdle(rec) == 1 && allocs == before,
              "boot drain: refused acknowledgement balances the counted transport");
        rec->BootPin = 0;
#endif

        io = Iop(rec, RDCUMS_IP_RESTART_QUEUE, 0, 0, NULL);
        Request(io);
        RdcuMsIsDpc();
        check(ndone == done0 + 3 && io->IorStatus == RDCUMS_IP_S_SUCCESS && nreq == 0,
              "cd: restart IOS queue without a transport command");

        io = Iop(rec, RDCUMS_IP_REQUEST_SENSE, 0, 0, NULL);
        io->HasSrb = 1;
        io->Srb.Function = 0;
        io->Srb.CdbLength = sizeof(rs);
        io->Srb.Cdb = rs;
        io->Srb.SrbFlags = 0x40;
        io->Srb.HasData = 1;
        io->Srb.DataTransferLength = 18;
        io->SrbData = a;
        Request(io);
        RdcuMsIsDpc();
        check(ndone == done0 + 3 && nreq == 1 && rec->Given == io,
              "srb: a REQUEST SENSE with data waits for the worker");
        if (nreq == 1) {
            memset(reqs[0]->Data, 0x5A, 18);
            CompleteReq(Take(), RDCUMS_S_SUCCESS, 0, NULL, 18);
        }
        check(ndone == done0 + 4 && a[17] == 0x5A && io->Answer.DataTransferLength == 18,
              "srb: REQUEST SENSE transfers its data before callback");
    }

    /* a change: the SRB answered UNIT ATTENTION */
    cd.Info.MediumGen = 2;
    RdcuMsIsSide.Changed(NULL, &cd);
    io = Iop(rec, RDCUMS_IP_READ, 0, 0, NULL);
    io->HasSrb = 1;
    io->Srb.Function = 0;
    io->Srb.CdbLength = 6;
    io->Srb.Cdb = tur;
    io->Srb.SenseInfoBufferLength = 18;
    io->Srb.HasSense = 1;
    Request(io);
    RdcuMsIsDpc();
    check(nreq == 0 && io->Answer.SrbStatus == (0x04 | 0x80) && io->Answer.ScsiStatus == 2 &&
          io->Answer.SenseCopy == 18 && io->Sense[2] == 6 && io->Sense[12] == 0x28 &&
          io->IorStatus == RDCUMS_IP_S_SUCCESS, "srb: CHANGED as unit attention");
    check(rec->Snapshot == 2, "srb: CHANGED published");
    check(badLockCalls == 0, "srb: no call with the lock held");
}

/* The removal comes between a request routine's read of the closed flag
   and its push onto the list. */
static void HookLate(RDCUMS_IS_IO *Io)
{
    (void)Io;
    pushHook = NULL;
    RdcuMsIsSide.Left(NULL, &disk);
    check(unchilds == 1 && RdcuMsIsRecords() == 1,
          "late: the removal while a counted request is not yet on the list tells the child gone, keeps the record");
}

static void TestRemoval(void)
{
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *inCore, *queued, *late;
    void *ddb = NULL;

    Reset();
    nio = 0;
    MakeUnit(&disk, 0, 0x80, 512, 999);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    inCore = Iop(rec, RDCUMS_IP_READ, 0, 1, data);
    Request(inCore);
    RdcuMsIsDpc();
    queued = Iop(rec, RDCUMS_IP_READ, 0, 1, data);
    Request(queued);
    check(nreq == 1 && nin == 1 && rec->Outstanding == 2, "removal: one in the core, one queued");
    RdcuMsIsSide.Left(NULL, &disk);
    check(rec->Closed && rec->Unit == NULL && unchilds == 1 && !kids[0].Present,
          "removal: closed, the unit dropped, its child told gone");
    check(ndone == 1 && doneStatus[0] == RDCUMS_IP_S_NO_DEVICE && doneIo[0] == inCore && rec->Outstanding == 1 &&
          rec->Given == NULL, "removal: the IOP in the core answered as no device at its unit's leaving (question 935)");
    CheckTransportPinned(rec, 1, "removal: the unanswered transport keeps its private block");
    late = Iop(rec, RDCUMS_IP_READ, 0, 1, data);
    Request(late);
    check(ndone == 1 && nstopped == 1, "removal: closed request is queued for reply");
    RdcuMsIsDpc();
    check(ndone == 3 && doneStatus[1] == RDCUMS_IP_S_NO_DEVICE && doneIo[1] == late &&
          doneStatus[2] == RDCUMS_IP_S_NO_DEVICE && submits == 1,
          "removal: the queued one answered by the DPC, nothing to the core");
    /* the I/O Supervisor ends the DCB and the child goes while the core
       still holds the request: the record owns the block until its return */
    EndKid(0, 1, 1);
    RdcuMsIsDpc();
    check(RdcuMsIsRecords() == 1 && nreq == 1 && allocs == allocBase + 2,
          "removal: the record survives the outstanding block");
    CompleteReq(Take(), RDCUMS_S_NO_DEVICE, 0, NULL, 0);
    RdcuMsIsDpc();
    check(ndone == 3 && allocs == allocBase, "removal: the core's later answer frees the block and answers nothing again");

    /* the child gone before the DCB is unconfigured */
    Reset();
    MakeUnit(&disk, 0, 0x80, 512, 999);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    RdcuMsIsSide.Left(NULL, &disk);
    EndKid(0, 0, 1);
    RdcuMsIsDpc();
    check(RdcuMsIsRecords() == 1 && rec->State == RDCUMS_IS_ST_LIVE && !rec->Child,
          "child gone first: the record kept while its DCB stands");
    EndKid(0, 1, 0);
    RdcuMsIsDpc();
    check(RdcuMsIsRecords() == 0 && allocs == allocBase, "child gone first: freed once its DCB is unconfigured");

    /* the I/O Supervisor ends the DCB while the unit is there: nothing is
       written into it after, and the unit is served no more */
    Reset();
    nio = 0;
    MakeUnit(&disk, 0, 0x80, 512, 999);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    check(Aer(RDCUMS_IS_AEP_UNCONFIG_DCB, &dcbs[0], rec, 0, &ddb) == RDCUMS_IS_AEP_SUCCESS &&
          rec->State == RDCUMS_IS_ST_ENDED && rec->Dcb == NULL && !rec->Closed, "unconfigured while present: ended");
    dcbs[0].Sized = 0;
    disk.Info.MediumGen = 2;
    RdcuMsIsSide.Changed(NULL, &disk);
    Request(Iop(rec, RDCUMS_IP_MEDIA_CHECK, 0, 0, NULL));
    RdcuMsIsDpc();
    check(dcbs[0].Sized == 0, "unconfigured while present: its DCB not written");
    dcbs[0].Inserted = 0;
    check(Aer(RDCUMS_IS_AEP_CONFIG_DCB, &dcbs[0], rec, 0, &ddb) == RDCUMS_IS_AEP_SUCCESS && !dcbs[0].Inserted &&
          rec->State == RDCUMS_IS_ST_ENDED, "unconfigured while present: its own DCB configured again, not taken");

    /* the child devnode disabled and enabled again while its unit stands:
       the I/O Supervisor frees the DDB (AEP_UNINITIALIZE) and initializes
       the devnode again; the unit is served again (section 2.12) */
    {
        void *ddb1 = rec->Ddb;
        void *newDdb = NULL;
        FAKE_DCB inq2, real2;
        int done0 = ndone;

        check(Aer(RDCUMS_IS_AEP_UNINITIALIZE, NULL, rec, 0, &ddb1) == RDCUMS_IS_AEP_SUCCESS &&
              rec->Ddb == NULL && rec->State == RDCUMS_IS_ST_NEW && !rec->Closed,
              "uninitialized while present: ready for its devnode again");
        check(Aer(RDCUMS_IS_AEP_INITIALIZE, NULL, rec, 1, &newDdb) == RDCUMS_IS_AEP_SUCCESS &&
              newDdb != NULL && rec->Ddb == newDdb && rec->State == RDCUMS_IS_ST_BOUND && ddbs == 2,
              "initialized again: a new DDB");
        newDdb = NULL;
        check(Aer(RDCUMS_IS_AEP_INITIALIZE, NULL, rec, 1, &newDdb) == RDCUMS_IS_AEP_FAILURE && newDdb == NULL &&
              ddbs == 2, "initialized again: the same devnode asked again refused");
        newDdb = rec->Ddb;
        memset(&inq2, 0, sizeof(inq2));
        check(Aer(RDCUMS_IS_AEP_DEVICE_INQUIRY, &inq2, NULL, 0, &newDdb) == RDCUMS_IS_AEP_SUCCESS &&
              inq2.Filled && inq2.Rec == rec && rec->State == RDCUMS_IS_ST_ASKED,
              "initialized again: the unit answered at its inquiry");
        memset(&real2, 0, sizeof(real2));
        check(Aer(RDCUMS_IS_AEP_CONFIG_DCB, &real2, rec, 0, &newDdb) == RDCUMS_IS_AEP_SUCCESS && real2.Inserted &&
              rec->State == RDCUMS_IS_ST_LIVE && rec->Dcb == &real2,
              "initialized again: its DCB configured and taken");
        Request(Iop(rec, RDCUMS_IP_MEDIA_CHECK_RESET, 0, 0, NULL));
        RdcuMsIsDpc();
        check(ndone == done0 + 1 && doneStatus[done0] == RDCUMS_IP_S_UNCERTAIN_MEDIA,
              "initialized again: a request served");
        Request(Iop(rec, RDCUMS_IP_MEDIA_CHECK_RESET, 0, 0, NULL));
        RdcuMsIsDpc();
        check(ndone == done0 + 2 && doneStatus[done0 + 1] == RDCUMS_IP_S_SUCCESS,
              "initialized again: the change told once");

        /* a unit that leaves before its devnode is uninitialized keeps the
           end the sweep frees it by: it is not ready to be initialized */
        RdcuMsIsSide.Left(NULL, &disk);
        check(Aer(RDCUMS_IS_AEP_UNCONFIG_DCB, &real2, rec, 0, &ddb) == RDCUMS_IS_AEP_SUCCESS &&
              rec->State == RDCUMS_IS_ST_ENDED, "left, then its DCB unconfigured: ended");
        check(Aer(RDCUMS_IS_AEP_UNINITIALIZE, NULL, rec, 0, &ddb) == RDCUMS_IS_AEP_SUCCESS &&
              rec->State == RDCUMS_IS_ST_ENDED, "left: its devnode uninitialized leaves it ended");
        RdcuMsIsChildGone(rec);
        RdcuMsIsDpc();
        check(RdcuMsIsRecords() == 0 && allocs == allocBase, "left: freed");
    }

    /* a request that read the flag clear, put on the list after the close */
    Reset();
    nio = 0;
    MakeUnit(&disk, 0, 0x80, 512, 999);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    pushHook = HookLate;
    Request(Iop(rec, RDCUMS_IP_READ, 0, 1, data));
    check(rec->Closed && nin == 1 && ndone == 0 && rec->Outstanding == 1, "late: on the list after the close");
    Drop();
    check(ndone == 1 && doneStatus[0] == RDCUMS_IP_S_NO_DEVICE && submits == 0, "late: answered by the DPC");
    RdcuMsIsDpc();
    check(RdcuMsIsRecords() == 0 && allocs == allocBase, "late: freed");

    /* a record kept for the session answers no device */
    Reset();
    regMode = REG_NO_CONFIG;
    MakeUnit(&disk, 0, 0x80, 512, 999);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    RdcuMsIsSide.Left(NULL, &disk);
    check(Aer(RDCUMS_IS_AEP_CONFIG_DCB, &dcbs[0], rec, 0, &ddb) == RDCUMS_IS_AEP_FAILURE &&
          !dcbs[0].Inserted && rec->State == RDCUMS_IS_ST_ASKED,
          "closed inquiry: refuse configuration without installing a calldown");
    Drop();
    check(RdcuMsIsRecords() == 1 && rec->State == RDCUMS_IS_ST_KEPT, "kept: closed");
    ndone = 0;
    Request(Iop(rec, RDCUMS_IP_READ, 0, 1, data));
    RdcuMsIsDpc();
    check(ndone == 1 && doneStatus[0] == RDCUMS_IP_S_NO_DEVICE, "kept: answers no device");
    check(badLockCalls == 0, "removal: no call with the lock held");
}

/* ------------------------------------------------------------------ */
/* An IOP's time-out (question 934) and the IOPs left at a unit's      */
/* leaving (question 935)                                              */
/* ------------------------------------------------------------------ */

static char iops[8];                    /* the IOPs' addresses, as the VxD part fills Io->Iop */

static unsigned int Timeout(void *iop)
{
    RDCUMS_IS_AEP a;

    memset(&a, 0, sizeof(a));
    a.Func = RDCUMS_IS_AEP_IOP_TIMEOUT;
    a.Iop = iop;
    return RdcuMsIsAer(&a);
}

static void CheckAnswerOnce(RDCUMS_IS_IO *Io, unsigned int Status, const char *What)
{
    int i;
    int count = 0;
    unsigned int actual = 0;

    for (i = 0; i < ndone; i++) {
        if (doneIo[i] == Io) {
            count++;
            actual = doneStatus[i];
        }
    }
    check(count == 1 && actual == Status, What);
}

static void TestWaitingDepartureAndTimeout(void)
{
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *io[6];
    RDCUMS_IS_IO *waiter;
    RDCUMS_REQ *q;
    unsigned int i, expired;

    /* Index 5 leaves the device with all three waiters still queued. */
    for (expired = 2; expired <= 5; expired++) {
        Reset();
        MakeUnit(&disk, 0, 0x80, 512, 99999);
        Arrive(&disk);
        Load();
        rec = RecOf(0);
        for (i = 0; i < 5; i++) {
            io[i] = Iop(rec, RDCUMS_IP_READ, i, 1, data);
            io[i]->Iop = &iops[i];
            Request(io[i]);
        }
        RdcuMsIsDpc();
        check(nreq == 2 && ndone == 0 && rec->WaitHead == io[2] &&
              io[2]->Next == io[3] && io[3]->Next == io[4] && rec->WaitTail == io[4],
              "wait lifecycle: three IOPs are waiting");
        if (expired < 5) {
            nowMs += 89999UL;
            check(Timeout(io[expired]->Iop) == RDCUMS_IS_AEP_SUCCESS && ndone == 0 &&
                  rec->Counts.TimeoutRearms == 1 && rearms == 3,
                  "wait lifecycle: at 89999 ms a waiter is rearmed without answering");
            nowMs++;
            check(Timeout(io[expired]->Iop) == RDCUMS_IS_AEP_SUCCESS && ndone == 1 &&
                  rec->Counts.Timeouts == 1 && rearms == 3,
                  "wait lifecycle: at 90000 ms a waiter expires without rearming");
            check(Timeout(io[expired]->Iop) == RDCUMS_IS_AEP_FAILURE && ndone == 1,
                  "wait lifecycle: the expired waiter is no longer owned");
            check(rec->WaitTail == io[expired == 4 ? 3 : 4],
                  "wait lifecycle: the tail points to the last surviving waiter");
            io[5] = Iop(rec, RDCUMS_IP_READ, 5, 1, data);
            Request(io[5]);
            RdcuMsIsDpc();
            waiter = rec->WaitHead;
            for (i = 2; i < 6 && waiter != NULL; i++) {
                if (i != expired) {
                    check(waiter == io[i], "wait lifecycle: survivors and new waiter keep FIFO order");
                    waiter = waiter->Next;
                }
            }
            check(i == 6 && waiter == NULL && rec->WaitTail == io[5],
                  "wait lifecycle: the new waiter follows the survivors");
        } else {
            RdcuMsIsSide.Left(NULL, &disk);
            check(ndone == 5 && rec->WaitHead == NULL && rec->WaitTail == NULL &&
                  rec->Outstanding == 0, "wait lifecycle: departure drains waiters and submitted IOPs");
            Drop();
        }
        while ((q = Take()) != NULL) {
            CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, q->DataLength);
            RdcuMsIsDpc();
        }
        for (i = 0; i < (expired < 5 ? 6U : 5U); i++) {
            unsigned int status = expired == 5 ? RDCUMS_IP_S_NO_DEVICE :
                                  (i == expired ? RDCUMS_IP_S_TIME_OUT : RDCUMS_IP_S_SUCCESS);
            CheckAnswerOnce(io[i], status, "wait lifecycle: each IOP receives its final status once");
        }
        check(ndone == (expired < 5 ? 6 : 5), "wait lifecycle: no extra callbacks");
        if (expired < 5) {
            RdcuMsIsSide.Left(NULL, &disk);
        }
        Drop();
        check(allocs == allocBase, "wait lifecycle: all blocks and the record are released");
    }
}

static void HookRetryDeparture(void)
{
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();
}

static void TestRetryDeparture(void)
{
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *first;
    RDCUMS_IS_IO *second;
    RDCUMS_REQ *q;

    Reset();
    MakeUnit(&disk, 0, 0x80, 512, 99999);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    first = Iop(rec, RDCUMS_IP_READ, 1, 1, data);
    second = Iop(rec, RDCUMS_IP_READ, 2, 1, data);
    Request(first);
    Request(second);
    RdcuMsIsDpc();
    retryPauseHook = HookRetryDeparture;
    CompleteReq(Take(), RDCUMS_S_ERROR, 0, NULL, 0);
    retryPauseHook = NULL;
    check(retryPauseMs == 100 && submits == 2 && nreq == 1 && ndone == 2,
          "retry departure: removal during the pause prevents resubmission");
    while ((q = Take()) != NULL) {
        CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, q->DataLength);
    }
    Drop();
    CheckAnswerOnce(first, RDCUMS_IP_S_NO_DEVICE, "retry departure: the paused IOP is answered once");
    CheckAnswerOnce(second, RDCUMS_IP_S_NO_DEVICE, "retry departure: the other IOP is answered once");
    check(ndone == 2 && allocs == allocBase && RdcuMsIsRecords() == 0,
          "retry departure: no late callbacks or outstanding allocations");
}

static void TestRetryRoute(void)
{
    RDCUMS_IS_REC *rec;

    Reset();
    RdcuMsIsInit(&env, 0);
    nio = 0;
    MakeUnit(&disk, 0, 0x80, 512, 99999);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    Request(Iop(rec, RDCUMS_IP_READ, 0, 1, data));
    RdcuMsIsDpc();
    CompleteReq(Take(), RDCUMS_S_ERROR, 0, NULL, 0);
    check(ndone == 1 && doneStatus[0] == RDCUMS_IP_S_MEDIA_ERROR &&
          rec->Counts.Retries == 0, "retry route: WINWDM IOS keeps its completion policy");
    Request(Iop(rec, RDCUMS_IP_VERIFY, 0, 1, data));
    rec->Unit = NULL;
    RdcuMsIsDpc();
    check(ndone == 2 && doneStatus[1] == RDCUMS_IP_S_NO_DEVICE,
          "removal: the DPC refuses a locally answered IOP without a unit");
    rec->Unit = &disk;
    Request(Iop(rec, RDCUMS_IP_VERIFY, 0, 1, data));
    /* Removal may close a record before letting go of its unit. */
    rec->Closed = 1;
    RdcuMsIsDpc();
    check(ndone == 3 && doneStatus[2] == RDCUMS_IP_S_NO_DEVICE,
          "removal: the DPC refuses a locally answered IOP while the closed unit still stands");
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();
}

static void TestReserve(void)
{
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *a;
    RDCUMS_IS_IO *b;
    RDCUMS_REQ *kept;
    RDCUMS_REQ *q;
    unsigned long calls;

    Reset();
    nio = 0;
    MakeUnit(&disk, 0, 0x80, 512, 99999);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    calls = allocCalls;
    allocFail = 1;
    Request(Iop(rec, RDCUMS_IP_READ, 1, 1, data));
    Request(Iop(rec, RDCUMS_IP_READ, 2, 1, data));
    a = Iop(rec, RDCUMS_IP_READ, 3, 1, data);
    b = Iop(rec, RDCUMS_IP_READ, 4, 1, data);
    a->Iop = &iops[0];
    Request(a);
    Request(b);
    RdcuMsIsDpc();
    check(nreq == 2 && ndone == 0 && rec->WaitHead == a && rec->WaitTail == b &&
          allocCalls == calls, "reserve: exhausted blocks wait in FIFO without allocating");
    check(Timeout(a->Iop) == RDCUMS_IS_AEP_SUCCESS && ndone == 0,
          "reserve: IOS retains a waiting IOP before its bound");
    check(rec->Counts.TimeoutRearms == 1 && rec->Counts.TimerRearms == 3,
          "reserve: a waiting IOP re-arm reaches the same counters");
    q = Take();
    CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, 512);
    RdcuMsIsDpc();
    kept = Take();
    CompleteReq(kept, RDCUMS_S_KEPT, 0, NULL, 0);
    check(nreq == 1 && rec->WaitHead == b && allocCalls == calls && refillQueued,
          "reserve: a kept block schedules replacement outside the DPC");
    allocFail = 0;
    RunRefill();
    RdcuMsIsDpc();
    check(nreq == 2 && reqs[0] == q && reqs[0]->Cdb[5] == 3 &&
          reqs[1] != kept && reqs[1]->Cdb[5] == 4 && allocCalls == calls + 1,
          "reserve: reused and replacement blocks submit waiters in order");
    while (nreq != 0) {
        CompleteReq(Take(), RDCUMS_S_SUCCESS, 0, NULL, 512);
    }
    check(rec->Counts.BlockWaits == 2 && rec->Counts.KeptBlocks == 1 &&
          rec->Counts.Errors[RDCUMS_IP_S_NO_DEVICE] == 1, "reserve: waits, kept blocks and errors counted");
    FFree(kept);
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();

    Reset();
    nio = 0;
    MakeUnit(&disk, 0, 0x80, 512, 99999);
    allocLimit = sizeof(*rec);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    Request(Iop(rec, RDCUMS_IP_READ, 0, 1, data));
    RdcuMsIsDpc();
    check(nreq == 0 && ndone == 0 && refillQueued, "reserve: incomplete arrival defers allocation");
    allocLimit = 0;
    RunRefill();
    RdcuMsIsDpc();
    check(nreq == 1 && ndone == 0, "reserve: work-context fallback supplies a waiting IOP");
    if (nreq != 0) {
        CompleteReq(Take(), RDCUMS_S_SUCCESS, 0, NULL, 512);
    }
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();

    Reset();
    nio = 0;
    MakeUnit(&disk, 0, 0x80, 512, 99999);
    allocLimit = sizeof(*rec);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    Request(Iop(rec, RDCUMS_IP_READ, 0, 1, data));
    RdcuMsIsDpc();
    RunRefill();
    check(nreq == 0 && ndone == 1 && doneStatus[0] == RDCUMS_IP_S_MEMORY_ERROR,
          "reserve: allocation failure in work can fail an IOP with no reserve");
    check(rec->Counts.Errors[RDCUMS_IP_S_MEMORY_ERROR] == 1, "reserve: allocation error counted");
    allocLimit = 0;
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();
}

static void TestRecovery(void)
{
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *io;
    RDCUMS_REQ *q;
    unsigned char cdb[16];
    unsigned long calls;
    int i;

    Reset();
    MakeUnit(&disk, 0, 0x80, 512, 99999);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    calls = allocCalls;
    allocFail = 1;
    io = Iop(rec, RDCUMS_IP_READ, 0, 1, data);
    Request(io);
    RdcuMsIsDpc();
    allocFail = 0;
    check(nreq == 1 && ndone == 0, "reserve: allocation failure at calldown does not answer the IOP");
    if (nreq != 0) {
        CompleteReq(Take(), RDCUMS_S_SUCCESS, 0, NULL, 512);
    }
    check(ndone == 1 && doneStatus[0] == RDCUMS_IP_S_SUCCESS && allocCalls == calls,
          "reserve: a steady-state read uses no allocation");

    ndone = 0;
    memset(data, 0x49, 512);
    io = Iop(rec, RDCUMS_IP_WRITE, 17, 1, data);
    io->Iop = &iops[0];
    Request(io);
    RdcuMsIsDpc();
    check(Timeout(io->Iop) == RDCUMS_IS_AEP_SUCCESS && ndone == 0,
          "recovery: a fresh held IOP is acknowledged without calling back");
    q = Take();
    memcpy(cdb, q->Cdb, sizeof(cdb));
    memset(data, 0x31, 512);
    for (i = 0; i < 3; i++) {
        CompleteReq(q, RDCUMS_S_ERROR, 0, NULL, 0);
        check(nreq == 1 && ndone == 0, "recovery: a transient write is retried");
        if (nreq == 0) {
            break;
        }
        q = Take();
        check(memcmp(q->Cdb, cdb, sizeof(cdb)) == 0 &&
              ((unsigned char *)q->Data)[0] == 0x49 && q->DataLength == 512,
              "recovery: same LBA and private data on retry");
    }
    if (i == 3) {
        CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, 512);
    }
    check(ndone == 1 && doneStatus[0] == RDCUMS_IP_S_RETRIED && retryPauseMs == 1600UL,
          "recovery: retried success follows three bounded pauses");
    check(rec->Counts.Iops == 2 && rec->Counts.Retries == 3 && rec->Counts.Recovered == 1 &&
          rec->Counts.TimerRearms == 6 && rec->Counts.TimeoutRearms == 1 && logs == 4,
          "recovery: retries, recovery and timer re-arms counted and logged");
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();
}

static unsigned int hookTimeout;
static void HookTimeout(void)
{
    nowMs += 90000UL;
    hookTimeout = Timeout(&iops[3]);
}

static void TestRetryKinds(void)
{
    static const struct {
        UCHAR Status, Scsi, Key, Asc, Ascq, Retries;
        unsigned int Answer;
    } cases[] = {
        { RDCUMS_S_ERROR,   0x00, 0, 0, 0, 3, RDCUMS_IP_S_MEDIA_ERROR },
        { RDCUMS_S_ERROR,   0x08, 0, 0, 0, 3, RDCUMS_IP_S_MEDIA_ERROR },
        { RDCUMS_S_ERROR,   0x28, 0, 0, 0, 3, RDCUMS_IP_S_MEDIA_ERROR },
        { RDCUMS_S_ERROR,   0x02, 6, 0x29, 0, 3, RDCUMS_IP_S_MEDIA_ERROR },
        { RDCUMS_S_ERROR,   0x02, 2, 4, 1, 3, RDCUMS_IP_S_MEDIA_ERROR },
        { RDCUMS_S_ERROR,   0x02, 0x0B, 0, 0, 3, RDCUMS_IP_S_MEDIA_ERROR },
        { RDCUMS_S_SUCCESS, 0x00, 0, 0, 0, 3, RDCUMS_IP_S_MEDIA_ERROR },
        { RDCUMS_S_ERROR,   0x02, 3, 0x11, 0, 1, RDCUMS_IP_S_MEDIA_ERROR },
        { RDCUMS_S_ERROR,   0x02, 2, 0x3A, 0, 0, RDCUMS_IP_S_NO_MEDIA },
        { RDCUMS_S_ERROR,   0x02, 7, 0x27, 0, 0, RDCUMS_IP_S_WRITE_PROTECT },
        { RDCUMS_S_ERROR,   0x02, 6, 0x28, 0, 0, RDCUMS_IP_S_UNCERTAIN_MEDIA },
        { RDCUMS_S_ERROR,   0x02, 5, 0x20, 0, 0, RDCUMS_IP_S_MEDIA_ERROR },
        { RDCUMS_S_ERROR,   0x02, 2, 4, 2, 0, RDCUMS_IP_S_MEDIA_ERROR },
        { RDCUMS_S_INVALID_REQUEST, 0, 0, 0, 0, 0, RDCUMS_IP_S_INVALID_COMMAND },
        { RDCUMS_S_NO_DEVICE, 0, 0, 0, 0, 0, RDCUMS_IP_S_NO_DEVICE },
        { RDCUMS_S_KEPT,    0x00, 0, 0, 0, 0, RDCUMS_IP_S_NO_DEVICE }
    };
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *io;
    RDCUMS_REQ *q;
    RDCUMS_REQ *last;
    unsigned char sense[18];
    unsigned int i, j, recover, sent;

    Reset();
    nio = 0;
    MakeUnit(&disk, 0, 0x80, 512, 99999);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    memset(sense, 0, sizeof(sense));
    sense[0] = 0x70;
    sense[7] = 10;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        for (recover = 0; recover <= (unsigned int)(cases[i].Retries != 0); recover++) {
            memset(data, 0x6D, 512);
            sense[2] = cases[i].Key;
            sense[12] = cases[i].Asc;
            sense[13] = cases[i].Ascq;
            ndone = 0;
            sent = (unsigned int)submits;
            Request(Iop(rec, RDCUMS_IP_WRITE, 17, 1, data));
            RdcuMsIsDpc();
            memset(data, 0, 512);
            last = NULL;
            for (j = 0; (q = Take()) != NULL; j++) {
                last = q;
                check(q->Cdb[0] == 0x2A && q->Cdb[5] == 17 && q->DataLength == 512 &&
                      ((unsigned char *)q->Data)[511] == 0x6D, "retry kind: piece and write image are stable");
                if (recover && j == cases[i].Retries) {
                    CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, 512);
                } else {
                    CompleteReq(q, cases[i].Status, cases[i].Scsi, cases[i].Key ? sense : NULL, 0);
                }
            }
            check(j == 1U + cases[i].Retries && (unsigned int)submits == sent + j && ndone == 1 &&
                  doneStatus[0] == (recover ? RDCUMS_IP_S_RETRIED : cases[i].Answer),
                  "retry kind: bounded retries or immediate failure and one final answer");
            if (cases[i].Status == RDCUMS_S_KEPT && last != NULL) {
                FFree(last);
                RunRefill();
            }
        }
    }

    ndone = 0;
    Request(Iop(rec, RDCUMS_IP_FLUSH, 0, 0, NULL));
    RdcuMsIsDpc();
    CompleteReq(Take(), RDCUMS_S_ERROR, 0, NULL, 0);
    q = Take();
    check(q != NULL && q->Cdb[0] == 0x35 && ndone == 0, "retry kind: flush retries");
    if (q != NULL) {
        CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, 0);
    }
    check(ndone == 1 && doneStatus[0] == RDCUMS_IP_S_RETRIED, "retry kind: flush recovers");

    ndone = 0;
    io = Iop(rec, RDCUMS_IP_READ, 0, 1, data);
    io->Iop = &iops[3];
    Request(io);
    RdcuMsIsDpc();
    retryPauseHook = HookTimeout;
    CompleteReq(Take(), RDCUMS_S_ERROR, 0, NULL, 0);
    retryPauseHook = NULL;
    check(hookTimeout == RDCUMS_IS_AEP_SUCCESS && ndone == 1 &&
          doneStatus[0] == RDCUMS_IP_S_TIME_OUT && nreq == 0 && rec->InUse == 0,
          "retry kind: expiry during pause leaves nothing to resubmit");
    check(rec->Counts.Timeouts == 1 && rec->Counts.Errors[RDCUMS_IP_S_TIME_OUT] == 1 &&
          rec->Counts.Errors[RDCUMS_IP_S_MEDIA_ERROR] == 10 && rec->Counts.Recovered == 9 &&
          rec->Counts.Errors[RDCUMS_IP_S_UNCERTAIN_MEDIA] == 1 &&
          rec->Counts.Errors[RDCUMS_IP_S_WRITE_PROTECT] == 1,
          "retry kind: permanent statuses, exhaustion and recovery counted");
    {
        int before = logs;
        for (i = 0; i < 10; i++) {
            Request(Iop(rec, 0xFFFFU, 0, 0, NULL));
            RdcuMsIsDpc();
        }
        check(rec->Counts.Errors[RDCUMS_IP_S_INVALID_COMMAND] == 11 && logs == before + 4,
              "diagnostics: errors count every answer and repeated lines are limited");
    }
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();
}

static int hookRecords;
static void HookSweep(RDCUMS_IS_IO *Io)
{
    (void)Io;
    RdcuMsIsDpc();
    hookRecords = (int)RdcuMsIsRecords();
}

static void TestTimeout(void)
{
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *a;
    RDCUMS_IS_IO *b;
    RDCUMS_IS_IO *c;
    RDCUMS_IS_IO *d;
    RDCUMS_REQ *q;
    unsigned long kept0;
    long ioBase;

    Reset();
    nio = 0;
    MakeUnit(&disk, 0, 0x80, 512, 99999);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    ndone = 0;
    ioBase = allocs;        /* the record's */

    /* an IOP in the core times out: answered now, the event claimed */
    a = Iop(rec, RDCUMS_IP_READ, 0, 8, data);
    a->Iop = &iops[0];
    Request(a);
    RdcuMsIsDpc();
    check(nreq == 1 && rec->Given == a && a->GivenNext == NULL, "timeout: the IOP on the list of those given to the core");
    check(Timeout(&iops[5]) == RDCUMS_IS_AEP_FAILURE && ndone == 0 && rec->Given == a,
          "timeout: another layer's IOP not claimed while one of the side's is in the core");
    memset(data, 0, 4096);
    nowMs += 15000UL;
    check(Timeout(&iops[0]) == RDCUMS_IS_AEP_SUCCESS && ndone == 0 && rearms == 2,
          "timeout: IOS event within the bound re-arms the submitted piece");
    nowMs += 75000UL;
    check(Timeout(&iops[0]) == RDCUMS_IS_AEP_SUCCESS && ndone == 1 && doneIo[0] == a &&
          doneStatus[0] == RDCUMS_IP_S_TIME_OUT && rec->Outstanding == 0 && rec->Given == NULL,
          "timeout: the core's IOP answered IORS_TIME_OUT, the event answered success");
    CheckTransportPinned(rec, 1, "timeout: the unanswered transport keeps its private block");
    check(Timeout(&iops[0]) == RDCUMS_IS_AEP_FAILURE && Timeout(&iops[5]) == RDCUMS_IS_AEP_FAILURE && ndone == 1,
          "timeout: an IOP answered already, or not the side's: failure, nothing answered");
    q = Take();
    memset(q->Data, 0x6B, 4096);
    CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, 4096);
    check(ndone == 1 && data[0] == 0 && allocs == ioBase,
          "timeout: the core's later answer copies nothing into the IOP's buffer, answers nothing, frees the block");

    /* a kept answer after the time-out: the block kept for the session */
    kept0 = RdcuMsIsKept();
    b = Iop(rec, RDCUMS_IP_READ, 0, 8, data);
    b->Iop = &iops[1];
    Request(b);
    RdcuMsIsDpc();
    nowMs += 90000UL;
    check(Timeout(&iops[1]) == RDCUMS_IS_AEP_SUCCESS && ndone == 2 && doneStatus[1] == RDCUMS_IP_S_TIME_OUT,
          "timeout: a second IOP answered");
    q = Take();
    CompleteReq(q, RDCUMS_S_KEPT, 0, NULL, 4096);
    check(ndone == 2 && RdcuMsIsKept() == kept0 + 1 && allocs == ioBase && refillQueued,
          "timeout: the core's kept answer after it keeps the block, answers nothing");
    FFree(q);       /* release the fake only after it has left the reserve */
    RunRefill();

    /* a read of several pieces: its later piece in the core answered */
    c = Iop(rec, RDCUMS_IP_READ, 0, 300, data);
    c->Iop = &iops[2];
    Request(c);
    RdcuMsIsDpc();
    CompleteReq(Take(), RDCUMS_S_SUCCESS, 0, NULL, 0x10000);
    check(nreq == 1 && rec->Given == c && ndone == 2, "timeout: the second piece given again");
    nowMs += 90000UL;
    check(Timeout(&iops[2]) == RDCUMS_IS_AEP_SUCCESS && ndone == 3 && doneStatus[2] == RDCUMS_IP_S_TIME_OUT,
          "timeout: answered between its pieces' answers");
    CompleteReq(Take(), RDCUMS_S_SUCCESS, 0, NULL, 0x10000);
    check(nreq == 0 && ndone == 3 && allocs == ioBase, "timeout: no piece given after it, the block freed");

    /* a time-out inside a submission the core then refuses: one answer */
    d = Iop(rec, RDCUMS_IP_READ, 0, 1, data);
    d->Iop = &iops[3];
    hookTimeout = 99;
    submitHook = HookTimeout;
    submitAnswer = RDCUCL_E_REFUSED;
    Request(d);
    RdcuMsIsDpc();
    submitAnswer = RDCUCL_OK;
    check(hookTimeout == RDCUMS_IS_AEP_SUCCESS && ndone == 4 && doneIo[3] == d && doneStatus[3] == RDCUMS_IP_S_TIME_OUT &&
          rec->Outstanding == 0 && rec->Submitting == 0 && allocs == ioBase,
          "timeout: answered inside a submission refused after it: once, the block freed");

    /* two IOPs in the core when the unit leaves: both answered then (the
       two left unanswered on ME, docs/testing/storage-probe-98-me.md) */
    a = Iop(rec, RDCUMS_IP_WRITE, 0, 8, data);
    a->Iop = &iops[0];
    b = Iop(rec, RDCUMS_IP_READ, 8, 8, data);
    b->Iop = &iops[1];
    Request(a);
    Request(b);
    RdcuMsIsDpc();
    check(nreq == 2 && rec->Outstanding == 2, "leaving: two IOPs in the core");
    RdcuMsIsSide.Left(NULL, &disk);
    check(ndone == 6 && doneStatus[4] == RDCUMS_IP_S_NO_DEVICE && doneStatus[5] == RDCUMS_IP_S_NO_DEVICE &&
          rec->Outstanding == 0 && rec->Given == NULL, "leaving: both answered as no device");
    check(Timeout(&iops[0]) == RDCUMS_IS_AEP_FAILURE && ndone == 6, "leaving: a time-out after it claims nothing");
    CompleteReq(Take(), RDCUMS_S_NO_DEVICE, 0, NULL, 0);
    CompleteReq(Take(), RDCUMS_S_NO_DEVICE, 0, NULL, 0);
    check(ndone == 6 && nreq == 0, "leaving: the core's answers after it answer nothing again");
    Drop();
    check(RdcuMsIsRecords() == 0 && allocs == allocBase && badLockCalls == 0,
          "leaving: the record and every block freed; no call with the lock held");

    /* the sweep run while a closed record's IOP is being called back (the
       DPC on another processor): the record stays until its count is
       lowered, every other holder gone */
    Reset();
    nio = 0;
    MakeUnit(&disk, 0, 0x80, 512, 999);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    Request(Iop(rec, RDCUMS_IP_READ, 0, 1, data));
    RdcuMsIsSide.Left(NULL, &disk);
    (void)Aer(RDCUMS_IS_AEP_UNCONFIG_DCB, &dcbs[0], rec, 0, NULL);
    EndKid(0, 0, 1);
    ndone = 0;
    hookRecords = -1;
    doneHook = HookSweep;
    RdcuMsIsDpc();
    check(ndone == 1 && doneStatus[0] == RDCUMS_IP_S_NO_DEVICE && hookRecords == 1,
          "sweep: a record with an IOP still being called back not freed");
    RdcuMsIsDpc();
    check(RdcuMsIsRecords() == 0 && allocs == allocBase, "sweep: freed once the count is lowered");
}

#if defined(RDCUMS_WD_BOOT)
const RDCU_MSBV_MATCH *RdcuMsWdBootMatch(const RDCUMS_IS_REC *Rec)
{
    static const RDCU_MSBV_MATCH match = {0};

    return bootConfig && Rec->Unit == &disk ? &match : NULL;
}

int RdcuMsWdBootKeep(const RDCUMS_IS_REC *Rec)
{
    return Rec->BootPin != 0 && bootKeep;
}

static RDCUMS_IS_REC *LoadBootDisk(int matched)
{
    RDCUMS_IS_REC *rec;

    Reset();
    nio = 0;
    bootConfig = matched;
    MakeUnit(&disk, 0, 0x80, 512, 99999);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    check(rec != NULL && dcbs[0].Inserted && rec->BootPin == matched,
          "boot drain: the configured DCB pins only a matched record");
    return rec;
}

static void DropBootDisk(RDCUMS_IS_REC *rec)
{
    rec->BootPin = 0;
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();
    check(RdcuMsIsRecords() == 0 && allocs == allocBase, "boot drain test releases its fakes");
}

static void TestBootIdle(void)
{
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *io;
    RDCUMS_REQ *req;
    int kicksBefore, orphan, answered;
    long before;

    rec = LoadBootDisk(0);
    check(RdcuMsIsBootUnitReady(NULL, &disk) && RdcuMsIsBootIdle(rec) == 1,
          "boot drain: started unit is initially idle");
    Request(Iop(rec, RDCUMS_IP_READ, 0, 1, data));
    RdcuMsIsDpc();
    check(rec->Transport == 0, "boot drain: an ordinary submission does not count as a boot transport");
    kicksBefore = kicks;
    CompleteReq(Take(), RDCUMS_S_SUCCESS, 0, NULL, 512);
    check(kicks == kicksBefore + 1 && rec->Transport == 0,
          "ordinary completion adds no boot accounting or DPC");

    DropBootDisk(rec);

    rec = LoadBootDisk(1);
    submitAnswer = RDCUCL_E_REFUSED;
    Request(Iop(rec, RDCUMS_IP_READ, 0, 1, data));
    RdcuMsIsDpc();
    check(RdcuMsIsBootIdle(rec) == 1 && rec->Transport == 0,
          "boot drain: submission refusal balances the counted transport");
    submitAnswer = RDCUCL_OK;

    Request(Iop(rec, RDCUMS_IP_READ, 0, 1, data));
    check(RdcuMsIsBootIdle(rec) == 0, "boot drain: an admitted IOP before submission is busy");
    RdcuMsIsDpc();
    check(rec->Transport == 1 && RdcuMsIsBootIdle(rec) == 0, "boot drain: submitted transport counted");
    CompleteReq(Take(), RDCUMS_S_SUCCESS, 0, NULL, 512);
    check(rec->Transport == 0 && RdcuMsIsBootIdle(rec) == 1, "boot drain: normal completion balances transport");

    io = Iop(rec, RDCUMS_IP_READ, 0, 1, data);
    io->Iop = &iops[0];
    Request(io);
    RdcuMsIsDpc();
    nowMs += 90000UL;
    check(Timeout(io->Iop) == RDCUMS_IS_AEP_SUCCESS && rec->Outstanding == 0 &&
          rec->Transport == 1 && RdcuMsIsBootIdle(rec) == 0,
          "boot drain: IOS timeout leaves an orphan counted until transport completion");
    CompleteReq(Take(), RDCUMS_S_SUCCESS, 0, NULL, 512);
    check(rec->Transport == 0 && RdcuMsIsBootIdle(rec) == 1,
          "boot drain: orphan completion clears the final transport count");

    for (orphan = 0; orphan < 2; orphan++) {
        if (orphan) rec = LoadBootDisk(1);
        before = allocs;
        io = Iop(rec, RDCUMS_IP_READ, 0, 1, data);
        io->Iop = &iops[1];
        Request(io);
        RdcuMsIsDpc();
        if (orphan) {
            nowMs += 90000UL;
            check(Timeout(io->Iop) == RDCUMS_IS_AEP_SUCCESS, "boot drain: orphan before kept completion");
        }
        answered = ndone;
        req = Take();
        CompleteReq(req, RDCUMS_S_KEPT | RDCUMS_S_SENSE_VALID, 0, NULL, 0);
        check(rec->Kept && rec->Transport == 0 && rec->Outstanding == 0 &&
              RdcuMsIsBootIdle(rec) == -1 && allocs == before && refillQueued,
              "boot drain: tagged KEPT prevents proof of drain and retains only the transport block");
        check(orphan ? ndone == answered : ndone == answered + 1 &&
              doneStatus[answered] == RDCUMS_IP_S_NO_DEVICE,
              "boot drain: tagged KEPT answers only an IOP that was still attached");
        FFree(req);
        DropBootDisk(rec);
    }
}
#endif

static unsigned long watchdogDelay;
static int watchdogPrograms;

static void FWatchdog(unsigned long Delay, RDCU_IOT_TIMER_STAMPS *Timer)
{
#ifdef RDCU_IP_PREAMBLE
    if (PreambleClock && Timer != NULL) {
        PreambleTimerCalls++;
        if (Delay != 0) {
            Timer->Start = RdcuIoTrNow();
            PerfClock += 20;
            Timer->End = RdcuIoTrNow();
        }
    }
#else
    (void)Timer;
#endif
    check(lockHeld, "watchdog timer is programmed under the side lock");
    watchdogDelay = Delay;
    watchdogPrograms++;
}

/* The host timer is one-shot. A queued DPC can also arrive after cancel. */
static void FireWatchdog(void)
{
    watchdogDelay = 0;
    RdcuMsIsWatchdog();
}

static void EnableFakeWatchdog(void)
{
    watchdogDelay = 0;
    watchdogPrograms = 0;
    RdcuMsIsEnableTiming(FWatchdog);
}
#ifdef RDCU_IP_PREAMBLE
static void TestPreamble(void)
{
    RDCUMS_IS_IO *io;
    RDCUMS_REQ *req;

    Reset();
    EnableFakeWatchdog();
    MakeUnit(&disk, 0, 0, 512, 99999);
    Arrive(&disk);
    Load();
    io = Iop(RecOf(0), RDCUMS_IP_READ, 0, 1, data);
    io->Iop = &iops[0];
    Request(io);
    PreambleClock = 1;
    PerfClock = 1000;
    PreambleSamples = PreambleTimerCalls = 0;
    RdcuMsIsDpc();
    check(PreambleSamples == 1 && PreambleTimerCalls == 1 &&
          LastPreamble.Kind == RDCU_IP_PRE_DPC && LastPreamble.DoneStart == 0 &&
          LastPreamble.Timer.Start > LastPreamble.Registered &&
          LastPreamble.Timer.End - LastPreamble.Timer.Start == 21 &&
          LastPreamble.Watched > LastPreamble.Timer.End,
          "preamble: the initial watchdog's timer set is inside the watch span");
    check(LastPreamble.Start == 1000 && LastPreamble.RegisterStart == 1001 &&
          LastPreamble.Registered - LastPreamble.RegisterStart == 11 &&
          LastPreamble.Stopped - LastPreamble.Watched == 31 &&
          LastPreamble.End - LastPreamble.Stopped == 1,
          "preamble: one turn covers raw registration and the stopped pop before dispatch");
    RdcuMsIsDpc();
    check(PreambleSamples == 2 && PreambleTimerCalls == 1 &&
          LastPreamble.Timer.Start == 0 && LastPreamble.Timer.End == 0,
          "preamble: a skipped timer set leaves its stamps zero");
    FireWatchdog();
    check(PreambleSamples == 2 && PreambleTimerCalls == 1,
          "preamble: independent watchdog turns take no sample");
    req = Take();
    check(req != NULL, "preamble: the timed request still dispatches");
    if (req != NULL) {
        CompleteReq(req, RDCUMS_S_SUCCESS, 0, NULL, req->DataLength);
    }
    RdcuMsIsDpc();
    check(PreambleSamples == 3 && LastPreamble.Timer.Start == 0 &&
          LastPreamble.Timer.End == 0,
          "preamble: a turn going idle has no timer-set sample");

    FCalldown(RDCU_IP_PRE_DIRECT);
    check(PreambleSamples == 4 && LastPreamble.Kind == RDCU_IP_PRE_DIRECT &&
          LastPreamble.DoneStart == 0,
          "preamble: direct requests have their own samples");

    PerfEnabled = 0;
    PerfClock = 2000;
    check(RdcuIoTrNow() == 2000, "preamble off: the fixture clock still returns a stamp");
    PreambleClockCalls = 0;
    RdcuMsIsDpc();
    check(PreambleSamples == 4 && PreambleClockCalls == 1,
          "preamble off: a nonzero clock does not enable sampling");
    PerfEnabled = 1;
    PreambleClock = 0;
    PerfClock = 0;
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();
}
#endif
static RDCUMS_IS_REC *watchRecord;

static void WatchBetweenPieces(void)
{
    if (watchRecord->Given == NULL) {
        watchAtUnlock = NULL;
        FireWatchdog();
    }
}

static void TestContinuationWatchdog(void)
{
    RDCUMS_IS_IO *io;
    RDCUMS_REQ *q;
    int before;

    Reset();
    nio = 0;
    EnableFakeWatchdog();
    MakeUnit(&disk, 0, 0, 512, 99999);
    Arrive(&disk);
    Load();
    watchRecord = RecOf(0);
    io = Iop(watchRecord, RDCUMS_IP_READ, 0, 300, data);
    io->Iop = &iops[0];
    Request(io);
    RdcuMsIsDpc();
    q = Take();
    check(q != NULL && watchdogDelay == 21001UL, "continuation: first piece keeps the earlier wake");
    if (q != NULL) {
        before = kicks;
        watchAtUnlock = WatchBetweenPieces;
        CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, q->DataLength);
        check(watchAtUnlock == NULL && watchdogDelay == 0 && nreq == 1,
              "continuation: timer was cancelled between pieces");
        if (watchAtUnlock != NULL) {
            watchAtUnlock = NULL;
            /* The altered copy that skips unlinking can reinsert this
               IOP as its own successor. Let its failed check terminate. */
            if (io->GivenNext == io) {
                io->GivenNext = NULL;
            }
        }
        check(kicks > before, "continuation: unit work kicks the cancelled watchdog");
        if (kicks > before) {
            RdcuMsIsDpc();
        }
        check(watchdogDelay == 40000UL, "continuation: the DPC rearms at the IOP deadline");
        q = Take();
        if (q != NULL) {
            nowMs += 40000UL;
            if (watchdogDelay != 0) {
                FireWatchdog();
            }
            check(ndone == 1 && doneStatus[0] == RDCUMS_IP_S_TIME_OUT,
                  "continuation: stalled second piece times out without an AEP");
            CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, q->DataLength);
            check(ndone == 1, "continuation: late handback cannot answer twice");
        }
    }
    RdcuMsIsSide.Left(NULL, &disk);
}

static void TestTimedCheckCondition(void)
{
    unsigned char sense[18] = { 0x70, 0, 6, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0x29 };
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *io;
    RDCUMS_REQ *q;
    int i;

    Reset();
    nio = 0;
    EnableFakeWatchdog();
    MakeUnit(&disk, 0, 1, 512, 99999);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    for (i = 0; i < 5; i++) {
        io = Iop(rec, i == 0 || i == 2 ? RDCUMS_IP_READ : RDCUMS_IP_WRITE, (ULONG)i, 1, data);
        io->Iop = &iops[i];
        Request(io);
        RdcuMsIsDpc();
        q = Take();
        if (q == NULL) {
            check(0, "timed check condition: the next IOP reaches the unit");
            break;
        }
        q->Proof.Flags = RDCUST_DISPATCHED | RDCUST_TASK_ENDED | RDCUST_HANDBACK;
        if (i < 2) {
            q->Proof.Flags |= RDCUST_NEVER_STARTED;
        }
        CompleteReq(q, RDCUMS_S_ERROR, 2, i == 2 ? NULL : sense, 0);
        check(rec->FenceGen == 0, "timed check condition: a clean rejection never fences the disk");
        if (i < 2) {
            q = Take();
            check(q != NULL && ndone == i, "timed check condition: reset attention retries the IOP");
            if (q != NULL) {
                CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, 512);
                check(doneStatus[i] == RDCUMS_IP_S_RETRIED,
                      "timed check condition: read or write completes with retry");
            }
        } else {
            check(ndone == i + 1 && nreq == 0,
                  "timed check condition: a final failure answers once without replay");
        }
        sense[2] = (unsigned char)(i == 2 ? 7 : 6);
        sense[12] = (unsigned char)(i == 2 ? 0x27 : i == 3 ? 0x28 : 0x29);
    }
    RdcuMsIsSide.Left(NULL, &disk);
}

static void StallBeforeTimedPush(RDCUMS_IS_IO *Io)
{
    (void)Io;
    pushHook = NULL;
    nowMs += 26000UL;
    FireWatchdog();
    check(nreq == 0 && ndone == 0 && watchdogPrograms == 0 && watchdogDelay == 0,
          "acceptance deadline: a paused publisher has no visible IOP");
}

static void WatchAtPublication(void)
{
    publishedHook = NULL;
    FireWatchdog();
}

static void TestAcceptedDeadline(void)
{
    RDCUMS_IS_IO *io;
    RDCUMS_IS_REC *rec;
    RDCUMS_REQ *q;
    unsigned int event;

    Reset();
    nio = 0;
    EnableFakeWatchdog();
    MakeUnit(&disk, 0, 0, 512, 99999);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    io = Iop(rec, RDCUMS_IP_READ, 0, 1, data);
    io->Iop = &iops[0];
    nowMs = 0xFFFFFFFFUL - 39999UL - 26000UL;
    pushHook = StallBeforeTimedPush;
    publishedHook = WatchAtPublication;
    Request(io);
    check(watchdogPrograms == 1 && nreq == 0 && ndone == 0 &&
          watchdogDelay == 21001UL && io->AcceptedMs == nowMs && io->DeadlineMs == 0,
          "acceptance deadline: full first-send budget after a 26 s prepublication stall");
    RdcuMsIsDpc();
    check(watchdogPrograms == 1 && watchdogDelay == 21001UL,
          "acceptance deadline: handoff keeps the earlier watchdog wake");
    nowMs += watchdogDelay;
    FireWatchdog();
    check(watchdogPrograms == 2 && watchdogDelay == 18999UL && ndone == 0,
          "acceptance deadline: first wake rearms for the terminal cutoff");
    check(nreq == 1, "acceptance deadline: read has reached the stalled worker");
    if (nreq == 0) {
        RdcuMsIsSide.Left(NULL, &disk);
        return;
    }
    q = Take();
    nowMs = 0xFFFFFFFFUL;
    FireWatchdog();
    check(ndone == 0, "acceptance deadline: no callback one millisecond before wrap");
    nowMs = 0;
    FireWatchdog();
    check(ndone == 1 && doneStatus[0] == RDCUMS_IP_S_TIME_OUT,
          "acceptance deadline: stalled read answered at 40 s without an AEP");
    nowMs = 50000UL;
    event = Timeout(&iops[0]);
    check(event == RDCUMS_IS_AEP_FAILURE && ndone == 1 && watchdogDelay == 0,
          "acceptance deadline: terminal claim disarms timer and leaves AEP unowned");
    CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, 512);
    check(ndone == 1, "acceptance deadline: lower handback gives no second callback");
    RdcuMsIsSide.Left(NULL, &disk);
}

static void ObserveSampleDispatch(void)
{
    dispatchHook = NULL;
    check(nin == (RDCU_IV_PUBLISH_MODE == 0 ? 0 : 1),
          "published ingress: dispatch sees the FIFO only after protected publication");
}

static void TestPublishedIngressDeadline(void)
{
    RDCUMS_IS_IO *io;

    Reset();
    nio = 0;
    EnableFakeWatchdog();
    MakeUnit(&disk, 0, 0, 512, 99999);
    Arrive(&disk);
    Load();
    io = Iop(RecOf(0), RDCUMS_IP_READ, 0, 1, data);
    io->Iop = &iops[0];
    nowMs = 1000;
    dispatchHook = ObserveSampleDispatch;
    Request(io);
    check(dispatchHook == NULL, "published ingress: dispatch at sample modeled");
    dispatchHook = NULL;
    check(watchdogPrograms == 0, "published ingress: only the watchdog programs the timer");
    nowMs += 21000UL;
    FireWatchdog();
    check(nreq == 0 && ndone == 0 && watchdogDelay == 1 && io->AcceptedMs == 1000,
          "published ingress: delayed registration keeps the publication sample");
    nowMs++;
    FireWatchdog();
    RdcuMsIsDpc();
    check(nreq == 0 && ndone == 1 && doneStatus[0] == RDCUMS_IP_S_TIME_OUT,
          "published ingress: first-send cutoff answers exactly once from publication");
    RdcuMsIsSide.Left(NULL, &disk);
}

static int ingressTimerActive;

static void FakeIngressTimer(int Active)
{
    check(lockHeld, "ingress timer is programmed under the side lock");
    ingressTimerActive = Active;
}

static void TestIngressTimerLifecycle(void)
{
    Reset();
    ingressTimerActive = 0;
    RdcuMsIsEnableIngressTimer(FakeIngressTimer);
    MakeUnit(&disk, 0, 0, 512, 99999);
    MakeUnit(&disk2, 0, 0, 512, 99999);
    disk2.Info.Number = 1;
    Arrive(&disk);
    Arrive(&disk2);
    check(ingressTimerActive, "ingress timer: first arrival enables the timer");
    RdcuMsIsSide.Left(NULL, &disk);
    check(ingressTimerActive, "ingress timer: another live unit keeps it enabled");
    RdcuMsIsSide.Left(NULL, &disk2);
    check(!ingressTimerActive, "ingress timer: last departure cancels before the sweep");
    Drop();
    Arrive(&disk);
    check(ingressTimerActive, "ingress timer: reattachment enables the timer again");
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();
}

#ifdef RDCU_IOS_PERF
static void TestIngressTimerOff(void)
{
    Reset();
    ingressTimerActive = 0;
    PerfEnabled = 0;
    RdcuMsIsEnableIngressTimer(FakeIngressTimer);
    MakeUnit(&disk, 0, 0, 512, 99999);
    Arrive(&disk);
    check(!ingressTimerActive, "perf off: arrival leaves the ingress timer disabled");
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();
    PerfEnabled = 1;
}
#endif

static void TestWatchdogEarlierDeadline(void)
{
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *longer;
    RDCUMS_IS_IO *shorter;
    RDCUMS_IS_IO *stopped;
    RDCUMS_REQ *req;

    Reset();
    nio = 0;
    EnableFakeWatchdog();
    MakeUnit(&disk, 0, 0, 512, 99999);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    longer = Iop(rec, RDCUMS_IP_FLUSH, 0, 0, NULL);
    Request(longer);
    FireWatchdog();
    check(watchdogPrograms == 1 && watchdogDelay == 61001UL,
          "lazy watchdog: unsent flush arms the longer deadline");

    nowMs = 1000;
    shorter = Iop(rec, RDCUMS_IP_READ, 0, 1, data);
    Request(shorter);
    RdcuMsIsDpc();
    req = Take();
    check(req != NULL && ndone == 0 && watchdogPrograms == 2 && watchdogDelay == 21001UL,
          "lazy watchdog: a shorter read deadline replaces the armed flush deadline");

    nowMs = 22001;
    FireWatchdog();
    check(ndone == 1 && doneIo[0] == shorter && doneStatus[0] == RDCUMS_IP_S_TIME_OUT &&
          watchdogPrograms == 3 && watchdogDelay == 57999UL,
          "lazy watchdog: expiry answers only the read and rearms for the flush");

    RdcuMsIsSide.Left(NULL, &disk);
    check(ndone == 2 && doneIo[1] == longer && doneStatus[1] == RDCUMS_IP_S_NO_DEVICE &&
          watchdogPrograms == 3 && watchdogDelay == 57999UL,
          "lazy watchdog: removal answers the flush and leaves the timer armed");
    stopped = Iop(rec, RDCUMS_IP_READ, 1, 1, data);
    Request(stopped);
    RdcuMsIsDpc();
    FireWatchdog();
    CompleteReq(req, RDCUMS_S_SUCCESS, 0, NULL, 0);
    RdcuMsIsDpc();
    check(ndone == 3 && doneIo[2] == stopped && doneStatus[2] == RDCUMS_IP_S_NO_DEVICE &&
          watchdogPrograms == 3 && watchdogDelay == 0,
          "lazy watchdog: stopped ingress answers once and stale callbacks leave the timer idle");
    Drop();
}

static void TestWatchdogLostExpiry(void)
{
    RDCUMS_IS_IO *io;
    RDCUMS_REQ *req;

    Reset();
    nio = 0;
    EnableFakeWatchdog();
    MakeUnit(&disk, 0, 0, 512, 99999);
    Arrive(&disk);
    Load();

    /* The first wake wraps to zero and precedes the in-flight cutoff. */
    nowMs = 0UL - 21001UL;
    io = Iop(RecOf(0), RDCUMS_IP_READ, 0, 1, data);
    Request(io);
    RdcuMsIsDpc();
    req = Take();
    check(req != NULL && watchdogPrograms == 1 && watchdogDelay == 21001UL,
          "lost watchdog: read arms its first wake at wrap");

    /* The one-shot expired, but its DPC never ran. */
    nowMs = 999;
    watchdogDelay = 0;
    RdcuMsIsDpc();
    check(watchdogPrograms == 1 && watchdogDelay == 0 && ndone == 0,
          "lost watchdog: a turn within the grace period leaves the timer alone");

    nowMs = 1001;
    RdcuMsIsDpc();
    check(watchdogPrograms == 2 && watchdogDelay == 17998UL && ndone == 0,
          "lost watchdog: an overdue turn rearms for the cutoff");

    if (watchdogDelay != 0) {
        nowMs += watchdogDelay;
        FireWatchdog();
    }
    check(ndone == 1 && doneIo[0] == io && doneStatus[0] == RDCUMS_IP_S_TIME_OUT,
          "lost watchdog: the rearmed timer answers the read deadline");
    if (req != NULL) {
        CompleteReq(req, RDCUMS_S_SUCCESS, 0, NULL, 512);
    }
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();
}

static void TestWatchdogEarliest(void)
{
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *first;
    RDCUMS_IS_IO *later;
    unsigned long armed;

    Reset();
    nio = 0;
    EnableFakeWatchdog();
    MakeUnit(&disk, 0, 0, 512, 99999);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    first = Iop(rec, RDCUMS_IP_READ, 0, 1, data);
    first->Iop = &iops[0];
    Request(first);
    FireWatchdog();
    check(watchdogDelay == 21001UL, "watchdog: first unsent deadline armed");
    nowMs = 1000;
    later = Iop(rec, RDCUMS_IP_FLUSH, 0, 0, NULL);
    later->Iop = &iops[1];
    Request(later);
    FireWatchdog();
    check(watchdogDelay == 20001UL, "watchdog: a later IOP cannot postpone the first deadline");
    nowMs = 21001;
    FireWatchdog();
    check(ndone == 1 && doneIo[0] == first && doneStatus[0] == RDCUMS_IP_S_TIME_OUT &&
          watchdogDelay != 0, "watchdog: only the earlier IOP expires");
    armed = watchdogDelay;
    RdcuMsIsSide.Left(NULL, &disk);
    check(watchdogDelay == armed, "watchdog: removal leaves the remaining one-shot armed");
    RdcuMsIsDpc();
    FireWatchdog();
    check(ndone == 2 && doneIo[1] == later && doneStatus[1] == RDCUMS_IP_S_NO_DEVICE &&
          watchdogDelay == 0, "watchdog: a stale DPC after removal only rescans live records");
}

static void TestTimedPortEvent(void)
{
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *io;
    RDCUMS_REQ *q;
    ULONG fence;

    Reset();
    nio = 0;
    EnableFakeWatchdog();
    MakeUnit(&disk, 0, 0, 512, 99999);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    io = Iop(rec, RDCUMS_IP_WRITE, 0, 1, data);
    io->Iop = &iops[0];
    Request(io);
    RdcuMsIsDpc();
    q = Take();
    if (q != NULL) {
        q->Timing.Cutoff(q->Timing.Context, q->Timing.Id, q->Timing.Attempt - 1UL, 1);
        nowMs = 1;
        FireWatchdog();
        check(ndone == 0 && watchdogDelay == 39999UL,
              "port wait: stale attempt cannot change the live budget");
        q->Timing.Cutoff(q->Timing.Context, q->Timing.Id, q->Timing.Attempt, 10001);
        FireWatchdog();
        check(ndone == 0 && watchdogDelay == 10000UL,
              "port wait: valid attempt supplies a separate 10 s cutoff");
        nowMs = 10001;
        FireWatchdog();
        check(ndone == 1 && doneStatus[0] == RDCUMS_IP_S_TIME_OUT &&
              rec->FenceGen, "port wait: isolate the outstanding write at the cutoff");
        fence = rec->FenceGen;
        RunRefill();
        check(QualifyRelease == NULL && fence != 0,
              "qualification: reflected ownership keeps transport proof from starting");
        CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, 512);
        check(ndone == 1, "port wait: late completion has no IOS callback");
        RunRefill();
        check(QualifyRelease != NULL && QualifyGeneration == fence,
              "qualification: final handback arms a separate generation");
        if (QualifyRelease != NULL) {
            QualifyRelease(QualifyInst, fence + 1);
            check(rec->FenceGen == fence, "qualification: stale proof keeps fence closed");
            Request(Iop(rec, RDCUMS_IP_READ, 1, 1, data));
            RdcuMsIsDpc();
            check(nreq == 0 && ndone == 2 && doneStatus[1] == RDCUMS_IP_S_TIME_OUT,
                  "qualification: handback alone keeps external reads fenced");
            QualifyRelease(QualifyInst, fence);
            Request(Iop(rec, RDCUMS_IP_READ, 1, 1, data));
            RdcuMsIsDpc();
            q = Take();
            check(rec->FenceGen == 0 && q != NULL,
                  "qualification: same-generation proof releases admission");
            if (q != NULL) {
                CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, 512);
            }
        }
    } else {
        check(0, "port wait: write must be outstanding");
    }
    RdcuMsIsSide.Left(NULL, &disk);
}

/* The requestor DPC and a fake engine completion are the only
   execution contexts advanced during the data IOP. */
static void CompleteAsync(UCHAR status, UCHAR scsi, ULONG proof, ULONG bytes)
{
    RDCUMS_REQ *q = asyncReq;

    asyncReq = NULL;
    if (asyncBridge != NULL) {
        q->AsyncPrivate->Put(asyncBridge, &q->Timing,
                            (BOOLEAN)(status == RDCUMS_S_KEPT || (proof & RDCUST_HANDBACK) == 0));
        asyncBridge = NULL;
    }
    q->Proof.Flags = proof;
    CompleteReq(q, status, scsi, NULL, bytes);
}

static RDCUMS_IS_REC *StartAsyncDisk(void)
{
    Reset();
    nio = 0;
    EnableFakeWatchdog();
    RdcuMsIsEnableAsyncDisk();
    MakeUnit(&disk, 0, 0, 512, 99999);
    Arrive(&disk);
    Load();
    workerStalled = 1;
    return RecOf(0);
}

#ifdef RDCU_IP_PREAMBLE
static void TestInlinePreamble(void)
{
    RDCUMS_IS_REC *rec = StartAsyncDisk();
    RDCUMS_DPC_GATE gate;

    memset(&gate, 0, sizeof(gate));
    wakeGate = &gate;
    inlineDeferred = 1;
    PreambleClock = 1;
    PerfClock = 3000;
    PreambleSamples = 0;
    PreambleDoneStart = PreambleDoneEnd = 0;
    Request(Iop(rec, RDCUMS_IP_READ, 0, 1, data));
    if (RdcuMsDkBegin(&gate, 0)) {
        (void)RdcuMsDkEnd(&gate, FCalldown(RDCU_IP_PRE_DPC));
    }
    check(asyncReq != NULL, "preamble: the queued turn started an async disk request");
    if (asyncReq != NULL) {
        CompleteAsync(RDCUMS_S_SUCCESS, 0, RDCUST_HANDBACK, 512);
    }
    check(PreambleSamples == 2 && LastPreamble.Kind == RDCU_IP_PRE_INLINE,
          "preamble: the async completion runs an inline turn");
    check(PreambleDoneStart != 0 && LastPreamble.DoneStart == PreambleDoneStart &&
          LastPreamble.Start - LastPreamble.DoneStart == 41 &&
          LastPreamble.DoneEnd == PreambleDoneEnd && LastPreamble.DoneEnd > LastPreamble.End,
          "preamble: inline entry and async pop use the same stamps as DONE");

    PreambleClock = 0;
    PerfClock = 0;
    wakeGate = NULL;
    inlineDeferred = 0;
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();
}
#endif

static RDCUMS_IS_IO *AsyncDiskRequest(RDCUMS_IS_REC *rec, unsigned int op, ULONG count)
{
    RDCUMS_IS_IO *io = Iop(rec, op, 0, count, data);

    io->Iop = &iops[nio - 1];
    Request(io);
    RdcuMsIsDpc();
    return io;
}

static void TestCallbackLog(void)
{
    RDCUMS_IS_REC *rec;
    RDCUMS_REQ *q;
    unsigned long ages[] = { 999, 1000, 1 };
    int async, i, before;

    for (async = 0; async <= 1; async++) {
        if (async) {
            rec = StartAsyncDisk();
        } else {
            Reset();
            nio = 0;
            EnableFakeWatchdog();
            MakeUnit(&disk, 0, 0, 512, 99999);
            Arrive(&disk);
            Load();
            rec = RecOf(0);
        }
        for (i = 0; i < 3; i++) {
            UCHAR status = (UCHAR)(i == 2 ? RDCUMS_S_NO_DEVICE : RDCUMS_S_SUCCESS);
            unsigned long bytes = i == 2 ? 0UL : 512UL;

            before = logs;
            callbackAges = callbackStatuses = 0;
            (void)AsyncDiskRequest(rec, RDCUMS_IP_READ, 1);
            q = async ? asyncReq : Take();
            check(q != NULL && logs == before, "callback log: a timed submit is quiet");
            if (q == NULL) {
                break;
            }
            nowMs += ages[i];
            if (async) {
                CompleteAsync(status, 0, RDCUST_HANDBACK | RDCUST_TASK_ENDED, bytes);
                RdcuMsIsDpc();
            } else {
                CompleteReq(q, status, 0, NULL, bytes);
            }
            check(ndone == i + 1 &&
                  doneStatus[i] == (i == 2 ? RDCUMS_IP_S_NO_DEVICE : RDCUMS_IP_S_SUCCESS),
                  "callback log: IOS receives the answer");
            if (i == 0) {
                check(logs == before && callbackAges == 0 && callbackStatuses == 0,
                      "callback log: a fast success is quiet");
            } else {
                check(callbackAges == 1 && callbackStatuses == 1 && callbackAge == ages[i] &&
                      callbackStatus == ((unsigned long)doneStatus[i] << 8),
                      "callback log: a slow or failed IOP logs its age and status");
            }
        }
        RdcuMsIsSide.Left(NULL, &disk);
        Drop();
    }
}

#ifdef RDCU_IOS_PERF
/* The fake engine completes the piece in flight at engine time Done. */
static void IdleComplete(RDCU_IOTICK Done)
{
    PerfClock = Done;
    if (asyncReq == NULL) {
        check(0, "idle gap: expected a piece in flight");
        exit(EXIT_FAILURE);
    }
    asyncReq->TraceEngineDone = Done;
    CompleteAsync(RDCUMS_S_SUCCESS, 0, RDCUST_HANDBACK | RDCUST_TASK_ENDED, 512);
}

/* Section 5.9 of the roadmap: the device's idle time between one piece's
   engine completion and the next piece's submit, across IOPs, and the time
   from an IOS callback to the next READ or WRITE IOP. */
static void TestIdleTurn(void)
{
    RDCUMS_IS_REC *rec = StartAsyncDisk();
    RDCUMS_IS_IO *io;

    memset(GapCount, 0, sizeof(GapCount));
    memset(GapLast, 0, sizeof(GapLast));
    PerfClock = 1000;
    (void)AsyncDiskRequest(rec, RDCUMS_IP_READ, 1);
    check(asyncReq != NULL && GapCount[RDCU_IOT_IDLE] == 0 && GapCount[RDCU_IOT_TURN] == 0,
          "idle gap: the first piece has no previous completion or callback");
    IdleComplete(2000);
    PerfClock = 2100;
    RdcuMsIsDpc();
    check(ndone == 1 && rec->TraceLastDone == 2000 && rec->TraceCbStart == 2100,
          "idle gap: the record keeps the engine completion and the callback start");

    PerfClock = 2500;
    (void)AsyncDiskRequest(rec, RDCUMS_IP_READ, 1);
    check(asyncReq != NULL && GapCount[RDCU_IOT_IDLE] == 1 && GapLast[RDCU_IOT_IDLE] == 500,
          "idle gap: the next IOP's submit samples the gap from the previous engine completion");
    check(GapCount[RDCU_IOT_TURN] == 1 && GapLast[RDCU_IOT_TURN] == 400,
          "idle gap: the next IOP's ingress samples the turn from the previous callback");
    check(rec->TraceLastDone == 0 && rec->TraceCbStart == 0,
          "idle gap: each completion and callback start is taken once");

    /* An IOP published before the previous one's callback finds no turn. */
    PerfClock = 2600;
    io = AsyncDiskRequest(rec, RDCUMS_IP_READ, 1);
    check(GapCount[RDCU_IOT_TURN] == 1 && io->TraceTurnFrom == 0,
          "idle gap: an IOP queued ahead of a callback samples no turn");
    IdleComplete(3000);
    PerfClock = 3050;
    RdcuMsIsDpc();
    RdcuMsIsDpc();
    check(ndone == 2 && asyncReq != NULL && GapCount[RDCU_IOT_IDLE] == 2 &&
          GapLast[RDCU_IOT_IDLE] == 50 && GapCount[RDCU_IOT_TURN] == 1,
          "idle gap: the waiting IOP's submit samples the gap, its ingress no turn");

    /* A refused submit keeps the gap for its retry. */
    IdleComplete(4000);
    PerfClock = 4050;
    RdcuMsIsDpc();
    asyncBusy = 1;
    PerfClock = 4500;
    (void)AsyncDiskRequest(rec, RDCUMS_IP_READ, 1);
    check(asyncReq == NULL && GapCount[RDCU_IOT_IDLE] == 2 && rec->TraceLastDone == 4000,
          "idle gap: a refused submit samples nothing and keeps the completion");
    asyncBusy = 0;
    nowMs += watchdogDelay;
    PerfClock = 4700;
    FireWatchdog();
    RdcuMsIsDpc();
    check(asyncReq != NULL && GapCount[RDCU_IOT_IDLE] == 3 && GapLast[RDCU_IOT_IDLE] == 700,
          "idle gap: the retry samples the whole gap");
    IdleComplete(5000);
    PerfClock = 5050;
    RdcuMsIsDpc();

    /* Inactive timing (zero clock) records nothing. */
    PerfClock = 0;
    (void)AsyncDiskRequest(rec, RDCUMS_IP_READ, 1);
    check(GapCount[RDCU_IOT_IDLE] == 3 && GapCount[RDCU_IOT_TURN] == 2,
          "idle gap: an IOP accepted with timing inactive samples nothing of its own");
    if (asyncReq != NULL) {
        CompleteAsync(RDCUMS_S_SUCCESS, 0, RDCUST_HANDBACK | RDCUST_TASK_ENDED, 512);
        RdcuMsIsDpc();
    }
    check(ndone == 5 && rec->TraceCbStart == 5050,
          "idle gap: a callback with timing inactive stamps nothing");
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();
}
#endif

static void AsyncHolding(RDCUMS_IS_IO *io)
{
    check(io->Rec->HoldingIo == io->TimingId && nreq == 0,
          "async write: the predecessor still owns admission during its IOS callback");
}

static void TestAsyncDisk(void)
{
    RDCUMS_IS_REC *rec = StartAsyncDisk();
    RDCUMS_IS_IO *io;
    RDCUMS_IS_IO *follower;
    int i;

    memset(data, 0x78, sizeof(data));
    io = AsyncDiskRequest(rec, RDCUMS_IP_WRITE, 257);
    follower = AsyncDiskRequest(rec, RDCUMS_IP_FLUSH, 0);
    doneHook = AsyncHolding;
    for (i = 0; i < 3; i++) {
        ULONG bytes = i == 2 ? 512UL : 65536UL;

        check(asyncReq != NULL && nreq == 0 && ndone == 0,
              "async write: each piece reaches the deferred path with a stalled worker");
        if (asyncReq == NULL) {
            return;
        }
        check(asyncReq->Direction == RDCUMS_DIR_OUT && asyncReq->Data != data &&
              asyncReq->DataLength == bytes && ((UCHAR *)asyncReq->Data)[0] == 0x78,
              "async write: correct private bytes and length for the piece");
        CompleteAsync(RDCUMS_S_SUCCESS, 0, RDCUST_HANDBACK | RDCUST_TASK_ENDED, bytes);
        check(ndone == 0, "async write: engine callback only queues the IOS result");
        RdcuMsIsDpc();
    }
    check(asyncSubmits == 3 && ndone == 1 && doneIo[0] == io &&
          doneStatus[0] == RDCUMS_IP_S_SUCCESS && nreq == 1,
          "async write: three pieces complete before the follower enters the worker");
    doneHook = NULL;
    CompleteReq(Take(), RDCUMS_S_SUCCESS, 0, NULL, 0);
    check(ndone == 2 && doneIo[1] == follower, "async write: follower completed on the old route");
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();

    rec = StartAsyncDisk();
    io = AsyncDiskRequest(rec, RDCUMS_IP_WRITE, 1);
    if (asyncReq != NULL) {
        nowMs = io->DeadlineMs + 1;
        FireWatchdog();
        check(ndone == 1 && doneStatus[0] == RDCUMS_IP_S_TIME_OUT &&
              rec->FenceGen != 0 && rec->InUse == 1,
              "async timeout: watchdog answers with a fence before bounce handback");
        CompleteAsync(RDCUMS_S_SUCCESS, 0, RDCUST_HANDBACK | RDCUST_TASK_ENDED, 512);
        RdcuMsIsDpc();
        check(ndone == 1 && rec->InUse == 0, "async timeout: late callback only releases private state");
    } else {
        check(0, "async timeout: expected a pending deferred request");
    }
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();

    rec = StartAsyncDisk();
    submitAnswer = RDCUCL_E_REFUSED;
    (void)AsyncDiskRequest(rec, RDCUMS_IP_WRITE, 1);
    check(ndone == 1 && doneStatus[0] == RDCUMS_IP_S_NO_DEVICE && rec->InUse == 0 &&
          rec->FenceGen == 0 && nreq == 0, "async refusal: one answer and no fence or queued worker");
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();

    rec = StartAsyncDisk();
    (void)AsyncDiskRequest(rec, RDCUMS_IP_WRITE, 1);
    RdcuMsIsSide.Left(NULL, &disk);
    check(ndone == 1 && doneStatus[0] == RDCUMS_IP_S_NO_DEVICE &&
          rec->InUse == 1 && asyncReq != NULL,
          "async removal: answers while the engine still owns a private piece");
    if (asyncReq != NULL) {
        CompleteAsync(RDCUMS_S_NO_DEVICE, 0, RDCUST_HANDBACK, 0);
        RdcuMsIsDpc();
    }
    check(ndone == 1 && rec->InUse == 0, "async removal: late return releases the private block once");
    Drop();

    rec = StartAsyncDisk();
    asyncBusy = 1;
    io = AsyncDiskRequest(rec, RDCUMS_IP_WRITE, 1);
    check(asyncReq == NULL && nreq == 0 && ndone == 0 && watchdogDelay == 10,
          "async admission: wait on the DPC timer while the worker owns the gate");
    asyncBusy = 0;
    nowMs += watchdogDelay;
    FireWatchdog();
    RdcuMsIsDpc();
    if (asyncReq == NULL) {
        check(0, "async retry: expected the piece after the worker releases the gate");
        return;
    }
    CompleteAsync(RDCUMS_S_ERROR, 0x08, RDCUST_NEVER_STARTED | RDCUST_HANDBACK, 0);
    RdcuMsIsDpc();
    nowMs += watchdogDelay;
    FireWatchdog();
    check(retryPauseMs == 0 && asyncReq == NULL && watchdogDelay == 99 && ndone == 0,
          "async retry: BUSY schedules a timer without a worker pause");
    nowMs += 98;
    FireWatchdog();
    RdcuMsIsDpc();
    check(asyncReq == NULL && ndone == 0, "async retry: no submission before the delay elapses");
    nowMs++;
    FireWatchdog();
    RdcuMsIsDpc();
    check(asyncReq != NULL && asyncReq->Timing.Attempt == 2 &&
          asyncReq->Timing.AdmissionMs == 1900 && nreq == 0,
          "async retry: same piece resubmitted with remaining credit from the DPC");
    if (asyncReq != NULL) {
        CompleteAsync(RDCUMS_S_SUCCESS, 0, RDCUST_HANDBACK | RDCUST_TASK_ENDED, 512);
        RdcuMsIsDpc();
    }
    check(ndone == 1 && doneIo[0] == io && doneStatus[0] == RDCUMS_IP_S_RETRIED,
          "async retry: exactly one recovered callback");
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();
}

static unsigned char largeData[0x200000 + 4096];

static void TestLargeIos(void)
{
    static const ULONG caps[] = { 0x20000, 0x40000, 0x80000, 0x100000 };
    RDCUMS_IP_SG sg[257];
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *io;
    ULONG block, bytes, done, want, i, mode, cap, total;

    for (i = 0; i < sizeof(caps) / sizeof(caps[0]); i++) {
        for (mode = 0; mode < 2; mode++) {
            ULONG j;

            Reset();
            EnableFakeWatchdog();
            RdcuMsIsEnableAsyncDisk();
            block = mode ? 4096UL : 512UL;
            cap = caps[i];
            total = mode ? 0x100000UL + block : 0x100000UL;
            if (i == 2 && mode == 0) {
                total = 0x200000;
            }
            MakeUnit(&disk, 0, 0, block, 0xFFFFFFFFUL);
            disk.Info.Protocol = RDCUMS_PROTOCOL_UAS;
            disk.Info.MaxXfer = cap;
            Arrive(&disk);
            Load();
            rec = RecOf(0);
            check(rec->Fields.MaxXfer == cap && rec->Fields.MaxSg == 255 &&
                  rec->Fields.BlockSize == block && rec->Blocks == 2 &&
                  rec->FreeBlocks->Room == cap && rec->FreeBlocks->Next->Room == cap &&
                  !!(rec->Fields.DmdFlags & RDCUMS_IP_DMD_NOT_512) == !!mode,
                  "large IOS: aligned DCB and two full-sized data blocks");
            memset(largeData, mode ? 0 : 0x5C, total);
            io = Iop(rec, mode ? RDCUMS_IP_READ : RDCUMS_IP_WRITE, mode ? 0xFFFFFFF1UL : 7UL,
                     total / block, largeData);
            if (mode) {
                for (j = 0; j < 32; j++) {
                    sg[j].Count = 32768 / block;
                    sg[j].Address = largeData + j * 32768;
                }
                sg[32].Count = 1;
                sg[32].Address = largeData + 0x100000;
                sg[33].Count = 0;
                io->Ior.Buffer = sg;
                io->Ior.Flags = RDCUMS_IP_F_SCATTER;
            }
            Request(io);
            RdcuMsIsDpc();
            for (done = 0; done < total; done += bytes) {
                bytes = total - done < cap ? total - done : cap;
                want = 4000UL + ((bytes + 65535UL) / 65536UL) * 1000UL;
                check(asyncReq != NULL && ndone == 0 && nreq == 0, "large IOS: serial DPC piece");
                if (asyncReq == NULL) {
                    break;
                }
                check(asyncReq->DataLength == bytes && asyncReq->TimeoutMs == want &&
                      asyncReq->Timing.DeadlineMs == io->DeadlineMs &&
                      asyncReq->CdbLength == (mode ? 16 : 10),
                      "large IOS: exact length, scaled timeout, original deadline and CDB form");
                if (mode) {
                    memset(asyncReq->Data, 0x6D, bytes);
                } else {
                    check(((UCHAR *)asyncReq->Data)[0] == 0x5C &&
                          ((UCHAR *)asyncReq->Data)[bytes - 1] == 0x5C,
                          "large IOS: write gathered through the last byte");
                }
                CompleteAsync(RDCUMS_S_SUCCESS, 0, RDCUST_HANDBACK | RDCUST_TASK_ENDED, bytes);
                RdcuMsIsDpc();
                if (mode) {
                    check(largeData[done] == 0x6D && largeData[done + bytes - 1] == 0x6D,
                          "large IOS: scatter landed at the cursor and covered the full piece");
                }
            }
            check(done == total && ndone == 1 && doneStatus[0] == RDCUMS_IP_S_SUCCESS &&
                  (ULONG)asyncSubmits == (total + cap - 1) / cap, "large IOS: every byte, one IOP callback");
            RdcuMsIsSide.Left(NULL, &disk);
            Drop();
            check(allocs == allocBase, "large IOS: both reserves released on removal");
        }
    }

    /* Accept every advertised entry, but never read a 256th descriptor. */
    memset(sg, 0, sizeof(sg));
    for (i = 0; i < 256; i++) {
        sg[i].Count = 1;
        sg[i].Address = largeData + i * 512;
    }
    {
        RDCUMS_IP_CUR cur;
        RDCUMS_IP_IOR ior;
        RDCUMS_IP_DCB d;

        memset(&ior, 0, sizeof(ior));
        ior.Flags = RDCUMS_IP_F_SCATTER;
        ior.Buffer = sg;
        ior.Count = 255;
        check(RdcuMsIpBeginLarge(&ior, 512, &cur) == RDCUMS_IP_GO, "large IOS: 255 entries admitted");
        ior.Count++;
        check(RdcuMsIpBeginLarge(&ior, 512, &cur) == RDCUMS_IP_BAD, "large IOS: 256 entries refused");
        ior.Count = 32;
        sg[4].Count = 0;
        check(RdcuMsIpBeginLarge(&ior, 512, &cur) == RDCUMS_IP_BAD, "large IOS: short SG refused before write");
        sg[4].Count = 1;
        sg[4].Address = NULL;
        check(RdcuMsIpBeginLarge(&ior, 512, &cur) == RDCUMS_IP_BAD, "large IOS: missing fragment address refused");
        ior.Count = 513;
        ior.Flags |= RDCUMS_IP_F_CHAR;
        check(RdcuMsIpBeginLarge(&ior, 512, &cur) == RDCUMS_IP_BAD, "large IOS: odd byte count refused");
        RdcuMsIpDcbSized(&disk.Info, RDCUMS_IP_DISK, 4096, 0x40001, 255, &d);
        check(d.MaxXfer == 0x40000, "large IOS: DCB maximum rounded down to a block");
    }

    Reset();
    EnableFakeWatchdog();
    RdcuMsIsEnableAsyncDisk();
    MakeUnit(&disk, 0, 0, 512, 99999);
    disk.Info.Protocol = RDCUMS_PROTOCOL_UAS;
    disk.Info.MaxXfer = 0x40000;
    failAllocCall = allocCalls + 3;  /* record, first large block, second fails */
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    check(rec->Fields.MaxXfer == 0x10000 && rec->Fields.MaxSg == 16 &&
          disk.Info.MaxXfer == 0x10000 && rec->Blocks == 2 &&
          rec->FreeBlocks->Room == 0x10000 && rec->FreeBlocks->Next->Room == 0x10000,
          "large IOS: a partial allocation falls back before DCB publication");
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();
    check(allocs == allocBase, "large IOS: partial large reserve freed on fallback");

    Reset();
    EnableFakeWatchdog();
    RdcuMsIsEnableAsyncDisk();
    MakeUnit(&disk, 0, 0, 512, 99999);
    disk.Info.Protocol = RDCUMS_PROTOCOL_UAS;
    disk.Info.MaxXfer = 0x100000;
    disk2 = disk;
    disk2.Info.Number = 1;
    Arrive(&disk);
    Arrive(&disk2);
    Load();
    check(disk.Info.MaxXfer == 0x100000 && disk2.Info.MaxXfer == 0x10000,
          "large IOS: aggregate budget forces the second 1 MiB disk to fall back");
    RdcuMsIsSide.Left(NULL, &disk);
    RdcuMsIsSide.Left(NULL, &disk2);
    Drop();
    check(allocs == allocBase, "large IOS: budget all released after both disks leave");

    Reset();
    EnableFakeWatchdog();
    RdcuMsIsEnableAsyncDisk();
    MakeUnit(&disk, 0, 0, 512, 99999);
    disk.Info.Protocol = RDCUMS_PROTOCOL_UAS;
    disk.Info.MaxXfer = 0x40000;
    disk.Info.IosPieceBytes = 0x10000;
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    fakeWakeGeneration = 7;
    io = AsyncDiskRequest(rec, RDCUMS_IP_READ, 129);
    check(rec->Fields.MaxXfer == 0x40000 && asyncReq != NULL &&
          asyncReq->DataLength == 0x10000 && io->Cur.Total == 0x10200,
          "large IOS: smaller piece cap leaves the DCB maximum alone");
    check(asyncReq != NULL && asyncReq->TimeoutMs == 0 &&
          asyncReq->Timing.ActiveMs == 55000 && asyncReq->Timing.WakeGeneration == 7,
          "large IOS: unconfirmed readiness keeps the wake budget");
    if (asyncReq != NULL) {
        RDCUMS_REQ *kept = asyncReq;

        CompleteAsync(RDCUMS_S_KEPT, 0, 0, 0);
        RdcuMsIsDpc();
        check(refillQueued && rec->Blocks == 1 && RdcuMsIsKept() == 1 &&
              ndone == 1 && doneStatus[0] == RDCUMS_IP_S_NO_DEVICE,
              "large IOS: kept storage is retired before the single failed callback");
        RunRefill();
        check(rec->Blocks == 2 && rec->FreeBlocks->Room == 0x40000,
              "large IOS: work refills at the same size");
        FFree(kept);  /* the fake lower layer no longer needs the retained block */
    }
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();
    check(allocs == allocBase, "large IOS: remaining reserve released on removal");
}

static void StartPooledDisk(ULONG limit)
{
    Reset();
    nio = 0;
    EnableFakeWatchdog();
    RdcuMsIsEnableAsyncDisk();
    MakeUnit(&disk, 0, 0, 512, 99999);
    disk.Info.Protocol = RDCUMS_PROTOCOL_UAS;
    disk.Info.MaxXfer = limit;
    disk.Info.IosBridgeHeader = 512; /* fake transport's private header */
}

static void TestShortPooledRead(void)
{
    RDCUMS_IS_REC *rec;
    ULONG i;

    StartPooledDisk(0x10000);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    memset(data, 0x5A, 0x10000);
    (void)AsyncDiskRequest(rec, RDCUMS_IP_READ, 128);
    check(asyncReq != NULL && asyncReq->Data != data && asyncReq->DataLength == 0x10000,
          "pooled short READ: the engine uses the reserve, not the IOS buffer");
    if (asyncReq != NULL) {
        memset(asyncReq->Data, 0xE5, 0x10000);
        memset(asyncReq->Data, 0x33, 513);
        CompleteAsync(RDCUMS_S_ERROR, 0, RDCUST_HANDBACK | RDCUST_TASK_ENDED, 513);
        RdcuMsIsDpc();
    }
    for (i = 0; i < 0x10000 && data[i] == (i < 513 ? 0x33 : 0x5A); i++) {
    }
    check(i == 0x10000 && ndone == 1 && doneStatus[0] == RDCUMS_IP_S_MEDIA_ERROR,
          "pooled short READ: scatter copies only the reported prefix into IOS");
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();
}

static void TestDefaultBridgeReserve(void)
{
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *io;
    unsigned long callsBefore;
    long before;
    RDCUMS_IS_BLK *old;
    RDCUST_TIMING stale;
    ULONG used = allocBytes;
    ULONG charged;
    int retired = 0;

    StartPooledDisk(0x10000);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    check(rec != NULL && rec->Fields.MaxXfer == 0x10000 &&
          rec->Blocks == 1 && rec->BridgeBlocks == 2 && allocs == allocBase + 4,
          "bridge reserve: default has one side block and two bridge blocks");
    check(allocBytes - used >= 0x10000 && allocBytes - used < 0x12000,
          "bridge reserve: default charges exactly one payload and two small headers");
    callsBefore = allocCalls;
    allocFail = 1;
    asyncInline = 1;
    memset(data, 0x5A, 0x10000);
    (void)AsyncDiskRequest(rec, RDCUMS_IP_WRITE, 128);
    check(ndone == 1 && doneStatus[0] == RDCUMS_IP_S_SUCCESS &&
          allocCalls == callsBefore && rec->FreeBlocks != NULL &&
          rec->FreeBlocks->Refs == 1 && rec->FreeBlocks->Bridge == NULL,
          "bridge reserve: inline 64 KiB WRITE returns exactly one lease without allocation");
    asyncInline = 0;
    allocFail = 0;

    (void)AsyncDiskRequest(rec, RDCUMS_IP_WRITE, 0x800000UL);
    check(ndone == 2 && doneStatus[1] == RDCUMS_IP_S_INVALID_COMMAND && asyncSubmits == 1,
          "async disk: overflowing write count is answered without a transport request");

    io = AsyncDiskRequest(rec, RDCUMS_IP_WRITE, 128);
    before = allocs;
    if (asyncReq != NULL) {
        old = io->Blk;
        stale = asyncReq->Timing;
        stale.Attempt++;
        asyncReq->AsyncPrivate->Put(asyncBridge, &stale, FALSE);
        check(old->Refs == 2 && old->Bridge != NULL &&
              asyncReq->Data == (void *)(old + 1) && asyncReq->Data != data &&
              memcmp(asyncReq->Data, data, 0x10000) == 0,
              "bridge reserve: stale handback leaves the gathered reserve leased");
        charged = allocBytes;
        nowMs = io->DeadlineMs;
        FireWatchdog();
        retired = ndone == 3 && doneStatus[2] == RDCUMS_IP_S_TIME_OUT &&
                  rec->Blocks == 0 && rec->FreeBlocks == NULL &&
                  old->Io == NULL && old->Refs == 2 && allocBytes == charged &&
                  rec->BridgeBlocks == 1 && rec->FreeBridge != NULL;
        allocFail = 1;
        RunRefill();
        retired = retired && rec->Blocks == 0 && rec->FreeBlocks == NULL &&
                  allocBytes == charged;
        allocFail = 0;
        nowMs += 10;
        /* Clean handback rechecks refill even if work previously failed. */
        CompleteAsync(RDCUMS_S_NO_DEVICE, 0, RDCUST_HANDBACK, 0);
        RdcuMsIsDpc();
        RunRefill();
        retired = retired && rec->Blocks == 1 && rec->FreeBlocks != old &&
                  rec->BridgeBlocks == 2 && ndone == 3 && allocs == before && allocBytes == charged;
    }
    check(retired, "bridge reserve: watchdog replaces the leased payload and late return frees it once");
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();
    check(allocs == allocBase, "bridge reserve: the minimum pool is released on removal");
}

static void TestBridgeReserve(void)
{
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *io;
    RDCUMS_IS_BLK owner[3];
    const RDCUMS_PRIVATE *ops;
    void *memory[3];
    RDCUMS_IS_BLK *kept;
    void *keptHeader;
    RDCUST_TIMING timing;
    ULONG charged;
    unsigned long until;
    unsigned long callsBefore;
    long before;
    int i;

    StartPooledDisk(0x20000);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    check(rec != NULL && rec->Fields.MaxXfer == 0x20000 &&
          rec->Blocks == 2 && rec->BridgeBlocks == 3,
          "bridge reserve: five resident blocks at the opt-in limit");
    callsBefore = allocCalls;
    allocFail = 1;
    memset(data, 0x5A, 0x10000);
    io = AsyncDiskRequest(rec, RDCUMS_IP_WRITE, 128);
    check(asyncReq != NULL && asyncBridge != NULL && asyncReq->DataLength == 0x10000 &&
          allocCalls == callsBefore && memcmp(asyncReq->Data, data, 0x10000) == 0,
          "bridge reserve: one 64 KiB write starts with hot allocations disabled");
    ops = asyncReq != NULL ? asyncReq->AsyncPrivate : NULL;
    if (asyncReq != NULL) {
        CompleteAsync(RDCUMS_S_SUCCESS, 0, RDCUST_HANDBACK | RDCUST_TASK_ENDED, 0x10000);
    }
    RdcuMsIsDpc();
    check(ndone == 1 && doneStatus[0] == RDCUMS_IP_S_SUCCESS && allocCalls == callsBefore,
          "bridge reserve: no memory error or hot pool call for 64 KiB");
    allocFail = 0;
    if (ops == NULL) {
        check(0, "bridge reserve: side supplies ownership callbacks");
        return;
    }

    memset(owner, 0, sizeof(owner));
    memset(&timing, 0, sizeof(timing));
    for (i = 0; i < 3; i++) {
        owner[i].Record = rec;
        owner[i].Refs = 1;
        memory[i] = ops->Take(&owner[i], &timing);
        check(memory[i] != NULL, "bridge reserve: each preallocated header can be borrowed");
    }
    check(rec->FreeBridge == NULL && rec->BridgeBlocks == 3,
          "bridge reserve: all preallocated headers are busy");
    callsBefore = allocCalls;
    nowMs = 0xFFFFFFF8UL;
    io = AsyncDiskRequest(rec, RDCUMS_IP_WRITE, 128);
    until = io->DeadlineMs;
    check(asyncReq == NULL && ndone == 1 && allocCalls == callsBefore &&
          io->ReserveWait && io->Attempt == 1,
          "bridge reserve: empty header pool queues without calling the transport");
    nowMs = 12;
    if (memory[0] != NULL) {
        ops->Put(memory[0], &timing, FALSE);
    }
    RdcuMsIsDpc();
    check(asyncReq != NULL && asyncReq->Timing.AdmissionMs == io->RetryCredit &&
          io->RetryCredit == 1980UL && io->DeadlineMs == until && io->Attempt == 1,
          "bridge reserve: a refill resumes promptly and charges only elapsed credit across wrap");
    if (asyncReq != NULL) {
        CompleteAsync(RDCUMS_S_SUCCESS, 0, RDCUST_HANDBACK | RDCUST_TASK_ENDED, 0x10000);
    }
    RdcuMsIsDpc();
    check(ndone == 2 && doneStatus[1] == RDCUMS_IP_S_SUCCESS,
          "bridge reserve: the waiting write completes exactly once");

    /* Make all three blocks busy again, then expire the next unsent piece. */
    memory[0] = ops->Take(&owner[0], &timing);
    nowMs = 0xFFFFFFF8UL;
    io = AsyncDiskRequest(rec, RDCUMS_IP_WRITE, 128);
    nowMs = (ULONG)(io->ReserveSince + io->RetryCredit);
    RdcuMsIsDpc();
    check(asyncReq == NULL && ndone == 3 && doneStatus[2] == RDCUMS_IP_S_TIME_OUT &&
          rec->FenceGen == 0, "bridge reserve: equality expires an unsent wait without a fence");
    for (i = 0; i < 3; i++) {
        if (memory[i] != NULL) {
            ops->Put(memory[i], &timing, FALSE);
        }
    }

    io = AsyncDiskRequest(rec, RDCUMS_IP_WRITE, 128);
    before = allocs;
    kept = io->Blk;
    keptHeader = kept != NULL ? kept->Bridge : NULL;
    charged = allocBytes;
    if (asyncReq != NULL) {
        CompleteAsync(RDCUMS_S_KEPT, 0, 0, 0);
    }
    RdcuMsIsDpc();
    check(ndone == 4 && rec->Blocks == 1 && rec->BridgeBlocks == 2 &&
          RdcuMsIsKept() == 2 && allocBytes == charged && allocs == before,
          "bridge reserve: permanent KEPT quarantines and charges payload and header");
    RunRefill();
    RdcuMsIsSide.Left(NULL, &disk);
    RunRefill();
    Drop();
    check(allocs == allocBase + 2, "bridge reserve: only the two KEPT allocations survive removal");
    if (keptHeader != NULL) {
        FFree(keptHeader);
    }
    if (kept != NULL) {
        FFree(kept);
    }
    check(allocs == allocBase, "bridge reserve: fake releases its kept storage");
}

static void TestSharedReplayAndRemoval(void)
{
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *io;
    RDCUMS_IS_BLK *old;
    void *payload;

    StartPooledDisk(0x10000);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    asyncBusy = 1;
    memset(data, 0x41, 512);
    io = AsyncDiskRequest(rec, RDCUMS_IP_WRITE, 1);
    old = io->Blk;
    check(asyncReq == NULL && old != NULL && old->Refs == 1 && old->Bridge == NULL,
          "shared reserve: unit gate refusal leaves no DMA lease");
    asyncBusy = 0;
    nowMs += watchdogDelay;
    RdcuMsIsDpc();
    if (asyncReq != NULL) {
        payload = asyncReq->Data;
        CompleteAsync(RDCUMS_S_ERROR, 0x08, RDCUST_NEVER_STARTED | RDCUST_HANDBACK, 0);
        RdcuMsIsDpc();
        check(old->Refs == 1 && old->Bridge == NULL && ndone == 0,
              "shared reserve: withdrawal returns the lease but keeps the WRITE snapshot");
        memset(data, 0x52, 512);
        nowMs += watchdogDelay;
        FireWatchdog();
        nowMs += watchdogDelay;
        FireWatchdog();
        RdcuMsIsDpc();
        check(asyncReq != NULL && asyncReq->Data == payload && old->Refs == 2 &&
              ((UCHAR *)payload)[0] == 0x41 && ((UCHAR *)payload)[511] == 0x41,
              "shared reserve: retry leases the original WRITE snapshot after caller reuse");
    } else {
        check(0, "shared reserve: expected first submit after unit gate refusal");
    }
    RdcuMsIsSide.Left(NULL, &disk);
    check(ndone == 1 && doneStatus[0] == RDCUMS_IP_S_NO_DEVICE && asyncReq != NULL &&
          old != NULL && old->Io == NULL && old->Bridge != NULL && old->Refs == 2 &&
          rec->FreeBlocks == NULL,
          "shared reserve: removal answers the IOP while DMA retains the detached payload");
    if (asyncReq != NULL) {
        memset(data, 0x63, 512);
        check(((UCHAR *)asyncReq->Data)[0] == 0x41,
              "shared reserve: IOS buffer reuse after removal cannot alter outstanding DMA");
        CompleteAsync(RDCUMS_S_NO_DEVICE, 0, RDCUST_HANDBACK, 0);
        RdcuMsIsDpc();
    }
    RunRefill();
    Drop();
    check(ndone == 1 && allocs == allocBase,
          "shared reserve: late handback after removal releases the lease and answers nobody");
}

static void TestBridgeBudget(void)
{
    RDCUMS_IS_REC *rec;
    RDCUMS_UNIT small[4];
    unsigned long callsBefore;
    int i;

    StartPooledDisk(0x10000);
    disk.Info.IosBridgeHeader = 0xFFFFFFFFUL;
    callsBefore = allocCalls;
    Arrive(&disk);
    check(childAsks == 0 && allocCalls == callsBefore + 1 && allocs == allocBase,
          "bridge reserve: overflowing bridge sum refused before pool allocation");

    StartPooledDisk(0x20000);
    disk.Info.IosBridgeHeader = 0x55555555UL;
    callsBefore = allocCalls;
    Arrive(&disk);
    check(childAsks == 0 && allocCalls == callsBefore + 1 && allocs == allocBase,
          "bridge reserve: overflowing bridge total refused at both limits");

    StartPooledDisk(0x100000);
    disk2 = disk;
    disk2.Info.Number = 1;
    Arrive(&disk);
    Arrive(&disk2);
    Load();
    rec = RecOf(0);
    check(rec != NULL && disk.Info.MaxXfer == 0x100000 && rec->Blocks == 2 &&
          rec->Fields.MaxXfer == 0x100000 && disk2.Info.MaxXfer == 0x10000,
          "bridge reserve: one 1 MiB reserve fits and its sibling falls back under 4 MiB");
    RdcuMsIsSide.Left(NULL, &disk);
    RdcuMsIsSide.Left(NULL, &disk2);
    Drop();
    check(allocs == allocBase, "bridge reserve: fallback and raised charges released at removal");

    StartPooledDisk(0x100000);
    disk2 = disk;
    disk2.Info.Number = 1;
    disk2.Info.MaxXfer = 0xE0000;
    Arrive(&disk);
    Arrive(&disk2);
    for (i = 0; i < 4; i++) {
        small[i] = disk;
        small[i].Info.Number = (UCHAR)(i + 2);
        small[i].Info.MaxXfer = 0x10000;
        Arrive(&small[i]);
    }
    check(childAsks == 5, "bridge reserve: the default side payload also counts against 4 MiB");
    RdcuMsIsSide.Left(NULL, &disk);
    RdcuMsIsSide.Left(NULL, &disk2);
    for (i = 0; i < 4; i++) {
        RdcuMsIsSide.Left(NULL, &small[i]);
    }
    Drop();
    check(allocs == allocBase, "bridge reserve: failed default charge is unwound");

    StartPooledDisk(0x40000);
    callsBefore = allocCalls;
    failAllocCall = callsBefore + 5; /* record, two side blocks, first bridge, failed second bridge */
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    check(rec != NULL && rec->Blocks == 1 && rec->BridgeBlocks == 2 &&
          rec->Fields.MaxXfer == 0x10000 && childAsks == 1 &&
          allocs == allocBase + 4 && allocCalls == callsBefore + 8,
          "bridge reserve: partial bridge provisioning falls back before publication");
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();
    check(allocs == allocBase, "bridge reserve: all clean allocations released");

    StartPooledDisk(0x10000);
    failAllocCall = allocCalls + 4; /* the second bridge fails in the default pool */
    Arrive(&disk);
    check(childAsks == 0 && allocs == allocBase,
          "bridge reserve: failed minimum pool publishes no child and leaves no charge");
}

static void TestAsyncRetryAdmission(void)
{
    int scenario;

    for (scenario = 0; scenario < 4; scenario++) {
        RDCUMS_IS_REC *rec = StartAsyncDisk();
        RDCUMS_IS_IO *io = AsyncDiskRequest(rec, RDCUMS_IP_READ, 1);
        long rearms = rec->Counts.TimerRearms;
        unsigned long reserve;
        unsigned long cutoff = nowMs + 115;

        if (asyncReq == NULL) {
            check(0, "async retry admission: first attempt reached the transport");
            return;
        }
        reserve = RDCUST_RESERVE(&asyncReq->Timing) + RDCUST_MIN_ACTIVE_MS;
        if (scenario == 3) {
            asyncReq->Timing.Cutoff(asyncReq->Timing.Context, asyncReq->Timing.Id,
                                    asyncReq->Timing.Attempt, cutoff);
        }
        CompleteAsync(RDCUMS_S_RESOURCE, 0, RDCUST_NEVER_STARTED | RDCUST_HANDBACK, 0);
        RdcuMsIsDpc();
        asyncBusy = 1;
        nowMs = scenario == 2 ? io->DeadlineMs - reserve : nowMs + 100;
        RdcuMsIsDpc();
        nowMs += 10;
        if (scenario == 0) {
            RdcuMsIsDpc();
            nowMs += 10;
        }
        check(ndone == 0 && asyncSubmits == 1 && io->Attempt == 1 &&
              !io->PieceRetried && rec->Counts.Retries == 0 &&
              rec->Counts.TimerRearms == rearms,
              "async retry admission: BUSY consumes no attempt, retry count or rearm");
        if (scenario == 3) {
            check(io->PortWait && io->PortUntil == cutoff,
                  "async retry admission: BUSY preserves the live port cutoff");
            nowMs = cutoff;
            FireWatchdog();
            RdcuMsIsDpc();
            check(ndone == 1 && doneIo[0] == io && doneStatus[0] == RDCUMS_IP_S_TIME_OUT &&
                  rec->InUse == 0 && asyncSubmits == 1,
                  "async retry admission: port cutoff answers once and releases the block");
            RdcuMsIsSide.Left(NULL, &disk);
            Drop();
            continue;
        }
        if (scenario == 1) {
            rec->Gen++;
        }
        asyncBusy = 0;
        RdcuMsIsDpc();
        if (scenario == 0) {
            check(asyncReq != NULL && asyncReq->Timing.Attempt == 2 &&
                  asyncReq->Timing.AdmissionMs == 1900 && rec->Counts.Retries == 1 &&
                  rec->Counts.TimerRearms == rearms + 1,
                  "async retry admission: acceptance commits one retry after repeated BUSY");
        } else {
            check(asyncReq == NULL && asyncSubmits == 1 && ndone == 1 && doneIo[0] == io &&
                  doneStatus[0] == RDCUMS_IP_S_MEMORY_ERROR && rec->Counts.Retries == 0 &&
                  rec->Counts.TimerRearms == rearms && rec->InUse == 0,
                  "async retry admission: changed generation or insufficient reserve retains the last result");
        }
        if (asyncReq != NULL) {
            CompleteAsync(RDCUMS_S_SUCCESS, 0, RDCUST_HANDBACK | RDCUST_TASK_ENDED, 512);
            RdcuMsIsDpc();
        }
        check(ndone == 1 && (scenario != 0 || doneStatus[0] == RDCUMS_IP_S_RETRIED),
              "async retry admission: one final answer");
        RdcuMsIsSide.Left(NULL, &disk);
        Drop();
    }
}

#ifdef RDCU_IOS_PERF
static void TestPerfPieces(void)
{
    RDCUMS_IS_REC *rec = StartAsyncDisk();

    memset(PerfPieces, 0, sizeof(PerfPieces));
    memset(PerfBytes, 0, sizeof(PerfBytes));
    memset(PerfDone, 0, sizeof(PerfDone));
    memset(PerfUrbs, 0, sizeof(PerfUrbs));
    memset(PerfEvents, 0, sizeof(PerfEvents));
    asyncBusy = 1;
    (void)AsyncDiskRequest(rec, RDCUMS_IP_READ, 1);
    check(PerfEvents[RDCU_IP_BUSY] == 1 && PerfPieces[0] == 1,
          "perf: the READ and its ten-millisecond admission wait each count once");
    asyncBusy = 0;
    nowMs += 10;
    RdcuMsIsDpc();
    if (asyncReq != NULL) {
        asyncReq->TraceUrbs += 2;
        CompleteAsync(RDCUMS_S_RESOURCE, 0, RDCUST_NEVER_STARTED | RDCUST_HANDBACK, 0);
        RdcuMsIsDpc();
        asyncBusy = 1;
        nowMs += 100;
        RdcuMsIsDpc();
        asyncBusy = 0;
        nowMs += 10;
        RdcuMsIsDpc();
    }
    if (asyncReq != NULL) {
        asyncReq->TraceUrbs++;
        CompleteAsync(RDCUMS_S_SUCCESS, 0, RDCUST_HANDBACK | RDCUST_TASK_ENDED, 512);
        RdcuMsIsDpc();
    }
    check(PerfPieces[0] == 1 && PerfBytes[0] == 512 && PerfDone[0] == 1 &&
          PerfUrbs[0] == 3 && PerfEvents[RDCU_IP_RETRY] == 1,
          "perf: a retry preserves the READ piece and accumulates its data URBs");
    (void)AsyncDiskRequest(rec, RDCUMS_IP_WRITE, 2);
    if (asyncReq != NULL) {
        asyncReq->TraceUrbs++;
        CompleteAsync(RDCUMS_S_SUCCESS, 0, RDCUST_HANDBACK | RDCUST_TASK_ENDED, 1024);
        RdcuMsIsDpc();
    }
    check(PerfPieces[1] == 1 && PerfBytes[1] == 1024 && PerfDone[1] == 1 &&
          PerfUrbs[1] == 1 && PerfPieces[0] == 1, "perf: WRITE totals are separate");
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();
}
#endif

static void TestAsyncRetryRefusal(void)
{
    RDCUMS_IS_REC *rec = StartAsyncDisk();
    RDCUMS_IS_IO *io = AsyncDiskRequest(rec, RDCUMS_IP_READ, 1);
    unsigned long cutoff = nowMs + 200;

    check(asyncReq != NULL, "async retry refusal: first attempt reached the transport");
    if (asyncReq != NULL) {
        asyncReq->Timing.Cutoff(asyncReq->Timing.Context, asyncReq->Timing.Id,
                                asyncReq->Timing.Attempt, cutoff);
        asyncReq->Proof.AdmissionMs = 35;
        CompleteAsync(RDCUMS_S_RESOURCE, 0, RDCUST_NEVER_STARTED | RDCUST_HANDBACK, 0);
        RdcuMsIsDpc();
        check(io->RetryCredit == 1865, "async retry refusal: first admission and retry delay charged");
        submitAnswer = RDCUCL_E_REFUSED;
        nowMs += 100;
        RdcuMsIsDpc();
        check(io->Attempt == 1 && io->PortWait && io->PortUntil == cutoff,
              "async retry refusal: restores the attempt and port cutoff");
        check(io->RetryCredit == 1865, "async retry refusal: no second admission charge");
        check(ndone == 1 && doneIo[0] == io && doneStatus[0] == RDCUMS_IP_S_NO_DEVICE &&
              rec->InUse == 0 && asyncSubmits == 1,
              "async retry refusal: one NO_DEVICE answer and the block released");
    }
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();
}

static RDCUMS_IS_REC *batchRecord;
static int stoppedDepth, stoppedMaxDepth, stoppedLeft;

static void StoppedFollower(RDCUMS_IS_IO *io)
{
    stoppedDepth++;
    if (stoppedDepth > stoppedMaxDepth) {
        stoppedMaxDepth = stoppedDepth;
    }
    if (--stoppedLeft > 0) {
        doneHook = StoppedFollower;
        Request(Iop(io->Rec, RDCUMS_IP_WRITE, 0, 1, data));
    }
    stoppedDepth--;
}

static void AfterFinalScan(void (*Publish)(void))
{
    /* The preamble checks raw ingress first, the dispatch loop second. */
    rawScansToFinal = 2;
    afterFinalScan = Publish;
}

static void PublishAfterFinalScan(void)
{
    Request(Iop(batchRecord, RDCUMS_IP_MEDIA_CHECK, 0, 0, NULL));
}

static void PublishDoneAfterFinalScan(void)
{
    CompleteAsync(RDCUMS_S_SUCCESS, 0, RDCUST_HANDBACK | RDCUST_TASK_ENDED, 512);
}

static void TestCalldownGate(void)
{
    RDCUMS_DPC_GATE gate = {0};

    check(RdcuMsDkPublish(&gate, 0) && !RdcuMsDkPublish(&gate, 0),
          "idle calldown: only the first publisher claims a queued turn");
    check(RdcuMsDkBegin(&gate, 0), "direct calldown: starts the owner");
    check(!RdcuMsDkPublish(&gate, 0) && !RdcuMsDkPublish(&gate, 0),
          "active calldown: publishers coalesce behind the owner");
    check(RdcuMsDkEnd(&gate, 0) == RDCUMS_DK_RELAY && !RdcuMsDkPublish(&gate, 0),
          "late publish: the relay already owns the wake");
    check(RdcuMsDkBegin(&gate, 0) && RdcuMsDkEnd(&gate, 0) == RDCUMS_DK_IDLE,
          "relay turn: no stale owed wake and no pause below the budget");
    check(!RdcuMsDkBegin(&gate, 0) && RdcuMsDkPublish(&gate, 0) &&
          RdcuMsDkBegin(&gate, 0) && !RdcuMsDkPublish(&gate, 0) &&
          RdcuMsDkEnd(&gate, 1) == RDCUMS_DK_TIMER && !RdcuMsDkPublish(&gate, 0) &&
          !RdcuMsDkBegin(&gate, 0), "exhausted budget: timer owns the wake even with a stale direct DPC");
    check(RdcuMsDkBegin(&gate, 1) && RdcuMsDkEnd(&gate, 0) == RDCUMS_DK_IDLE &&
          !RdcuMsDkBegin(&gate, 1), "timer: only one turn resumes the paused gate");
}

static void TestDeferredWake(void)
{
    RDCUMS_IS_REC *rec;
    int before, i, more;

    rec = StartAsyncDisk();
    rec->Fields.MaxXfer = 512;
    before = kicks;
    Request(Iop(rec, RDCUMS_IP_WRITE, 0, 12, data));
    check(kicks == before + 1, "ingress: one wake covers publication and the call pin");
    before = kicks;
    check(!RdcuMsIsDpc() && asyncSubmits == 1 && kicks == before,
          "first SEND: consumes one dispatch with no extra kick or pause");
    for (i = 1; i <= 12 && asyncReq != NULL; i++) {
        before = kicks;
        PublishDoneAfterFinalScan();
        check(kicks == before + 1, "off-turn DONE: one wake");
        before = kicks;
        more = RdcuMsIsDpc();
        check(!more && kicks == before,
              "depth one: DONE and next SEND fit in the current turn without a kick or pause");
    }
    check(asyncSubmits == 12 && ndone == 1 && doneStatus[0] == RDCUMS_IP_S_SUCCESS,
          "depth one: all pieces and one successful answer");
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();

    rec = StartAsyncDisk();
    rec->Fields.MaxXfer = 512;
    asyncInline = 1;
    Request(Iop(rec, RDCUMS_IP_WRITE, 0, 3, data));
    before = kicks;
    more = RdcuMsIsDpc();
    check(!more && asyncSubmits == 3 && ndone == 1 && kicks == before,
          "inline DONE and SEND: the calldown sweeps without a cleanup kick");
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();

    rec = StartAsyncDisk();
    (void)AsyncDiskRequest(rec, RDCUMS_IP_WRITE, 1);
    AfterFinalScan(PublishDoneAfterFinalScan);
    before = kicks;
    more = RdcuMsIsDpc();
    check(!more && ndone == 0 && kicks == before + 1,
          "DONE after the final action scan: publishes a new wake");
    check(!RdcuMsIsDpc() && ndone == 1, "next calldown: the late DONE is answered once");
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();
}

/* Drive the same wake transitions as the native calldown. */
static int WakeTurn(int timer)
{
    int previous = directIrql;
    int next;

    if (!RdcuMsDkBegin(wakeGate, timer)) {
        check(0, "native calldown: wake owns the turn");
        return -1;
    }
    directIrql = FAKE_DISPATCH_LEVEL;
    next = RdcuMsDkEnd(wakeGate, FCalldown(RDCU_IP_PRE_DPC));
    directIrql = previous;
    return next;
}

static RDCUMS_IS_IO *callbackFollower;
static int followerCase;

static void PublishCallbackFollower(RDCUMS_IS_IO *io)
{
    RDCUMS_IS_REC *rec = io->Rec;

    callbackFollower = Iop(rec, RDCUMS_IP_WRITE, 0, 1, data);
    Request(callbackFollower);
    check(rec->HoldingIo == io->TimingId && asyncReq == NULL &&
          callbackFollower->TimingId == 0,
          "callback ingress: no registration or SEND inside the IOS callback");
    if (followerCase == 1) {
        nowMs += 70000;
    } else if (followerCase == 2) {
        rec->Draining = 1;
    }
}

static void PublishCallbackBatch(RDCUMS_IS_IO *io)
{
    if (ndone < 9) {
        doneHook = PublishCallbackBatch;
        Request(Iop(io->Rec, RDCUMS_IP_MEDIA_CHECK, 0, 0, NULL));
    }
}

static void TestCallbackIngress(void)
{
    RDCUMS_DPC_GATE gate;
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *first;
    int before, next;

    for (followerCase = 0; followerCase < 3; followerCase++) {
        rec = StartAsyncDisk();
        memset(&gate, 0, sizeof(gate));
        wakeGate = &gate;
        first = Iop(rec, RDCUMS_IP_WRITE, 0, 1, data);
        Request(first);
        check(WakeTurn(0) == RDCUMS_DK_IDLE && asyncSubmits == 1,
              "callback ingress: A starts in the first calldown");
        doneHook = PublishCallbackFollower;
        PublishDoneAfterFinalScan();
        before = kicks;
        next = WakeTurn(0);
        check(next == RDCUMS_DK_IDLE && kicks == before + 1 && nin == 0 &&
              doneIo[0] == first && doneStatus[0] == RDCUMS_IP_S_SUCCESS,
              "callback ingress: B is consumed and owes no relay or cleanup kick");
        if (followerCase == 0) {
            check(asyncReq != NULL && asyncSubmits == 2 && ndone == 1 &&
                  rec->HoldingIo == callbackFollower->TimingId &&
                  callbackFollower->TimingId != 0,
                  "callback ingress: B is SENT in A's completion turn");
        } else {
            unsigned int status = followerCase == 1 ?
                                  RDCUMS_IP_S_TIME_OUT : RDCUMS_IP_S_NO_DEVICE;

            check(asyncReq == NULL && asyncSubmits == 1 && ndone == 2 &&
                  doneIo[1] == callbackFollower && doneStatus[1] == status,
                  "callback ingress: expired or stopped B answers once without a SEND");
        }
        if (asyncReq != NULL) {
            PublishDoneAfterFinalScan();
            before = kicks;
            check(WakeTurn(0) == RDCUMS_DK_IDLE && kicks == before && ndone == 2 &&
                  doneIo[1] == callbackFollower && doneStatus[1] == RDCUMS_IP_S_SUCCESS,
                  "callback ingress: B completes once without a trailing kick");
        }
        wakeGate = NULL;
        rec->Draining = 0;
        RdcuMsIsSide.Left(NULL, &disk);
        Drop();
    }

    batchRecord = StartAsyncDisk();
    memset(&gate, 0, sizeof(gate));
    wakeGate = &gate;
    doneHook = PublishCallbackBatch;
    PublishAfterFinalScan();
    next = WakeTurn(0);
    check(next == RDCUMS_DK_TIMER && ndone == 8 && nin == 1 &&
          !RdcuMsDkBegin(&gate, 0),
          "callback ingress: eight registrations and dispatches leave the timer owning the ninth");
    if (next == RDCUMS_DK_TIMER) {
        check(WakeTurn(1) == RDCUMS_DK_IDLE && ndone == 9 && nin == 0,
              "callback ingress: the continuation dispatches the ninth once");
    }
    wakeGate = NULL;
    doneHook = NULL;
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();

    batchRecord = StartAsyncDisk();
    memset(&gate, 0, sizeof(gate));
    wakeGate = &gate;
    (void)RdcuMsDkPublish(&gate, 0);
    AfterFinalScan(PublishAfterFinalScan);
    next = WakeTurn(0);
    check(next == RDCUMS_DK_RELAY && nin == 1 && ndone == 0 && watchdogDelay == 0 &&
          !RdcuMsDkPublish(&gate, 1),
          "callback ingress: a raw publisher after the last scan reserves the relay");
    if (next == RDCUMS_DK_RELAY) {
        check(WakeTurn(0) == RDCUMS_DK_IDLE && ndone == 1 && nin == 0,
              "callback ingress: the relay dispatches the late IOP once");
    }
    check(RdcuMsDkPublish(&gate, 1),
          "callback ingress: an idle raw publisher reserves a direct turn");
    wakeGate = NULL;
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();
}

/* Record 0089, section 17: the engine completion's DPC runs the calldown
   turn when the gate is idle, with the queued calldown's owner, budgets,
   deadline and teardown. */
static RDCUMS_IS_IO *InlineStart(RDCUMS_DPC_GATE *gate, ULONG pieces)
{
    RDCUMS_IS_REC *rec = StartAsyncDisk();
    RDCUMS_IS_IO *io;

    rec->Fields.MaxXfer = 512;
    memset(gate, 0, sizeof(*gate));
    wakeGate = gate;
    inlineDeferred = 1;
    io = Iop(rec, RDCUMS_IP_WRITE, 0, pieces, data);
    Request(io);
    check(WakeTurn(0) == RDCUMS_DK_IDLE && asyncSubmits == 1 && asyncReq != NULL &&
          inlineTurns == 0, "inline: the first SEND is the queued calldown's");
    return io;
}

static void InlineEnd(void)
{
    check(badLockCalls == 0, "inline: nothing called under the side lock");
    wakeGate = NULL;
    inlineDeferred = 0;
    asyncInline = 0;
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();
}

/* The engine completion of the piece in flight; a missing piece fails
   the case instead of faulting. */
static void InlineDone(void)
{
    check(asyncReq != NULL, "inline: a piece is in flight to complete");
    if (asyncReq != NULL) {
        PublishDoneAfterFinalScan();
    }
}

static void TestInlineCompletion(void)
{
    RDCUMS_DPC_GATE gate;
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *io;
    unsigned long accepted, deadline;
    int before, i, next;

    /* Depth one: each DONE and the next SEND in the completion. */
    io = InlineStart(&gate, 6);
    accepted = io->AcceptedMs;
    deadline = io->DeadlineMs;
    for (i = 2; i <= 6; i++) {
        before = kicks;
        nowMs++;
        InlineDone();
        check(kicks == before && inlineTurns == i - 1 && inlineNext == RDCUMS_DK_IDLE &&
              asyncSubmits == i && asyncReq != NULL && ndone == 0 &&
              !gate.Running && !gate.Pending && !gate.Paused,
              "inline: a DONE and the next SEND run in the completion without a wake");
        check(io->AcceptedMs == accepted && io->DeadlineMs == deadline,
              "inline: the acceptance stamp and deadline stay those of publication");
    }
    before = kicks;
    InlineDone();
    check(kicks == before && inlineTurns == 6 && ndone == 1 && doneIo[0] == io &&
          doneStatus[0] == RDCUMS_IP_S_SUCCESS && asyncReq == NULL,
          "inline: the last DONE answers the IOP in the completion, no cleanup wake");
    check(inlineMaxDepth == 1 && badLockCalls == 0,
          "inline: one turn deep, nothing called under the side lock");
    InlineEnd();

    /* A work-context completion (a drain) keeps the queued calldown. */
    io = InlineStart(&gate, 2);
    inlineDeferred = 0;
    before = kicks;
    InlineDone();
    check(kicks == before + 1 && inlineTurns == 0 && asyncSubmits == 1 && gate.Pending,
          "inline: outside a DPC the DONE publishes a wake as before");
    check(WakeTurn(0) == RDCUMS_DK_IDLE && asyncSubmits == 2,
          "inline: the queued calldown takes the work-context DONE");
    InlineEnd();

    /* A reserved turn keeps its owner. */
    io = InlineStart(&gate, 2);
    check(RdcuMsDkPublish(&gate, 0), "inline: a publisher reserves the calldown");
    InlineDone();
    check(inlineTurns == 0 && asyncSubmits == 1 && gate.Pending && !gate.Running,
          "inline: a reserved calldown keeps the DONE");
    check(WakeTurn(0) == RDCUMS_DK_IDLE && asyncSubmits == 2,
          "inline: the reserved calldown takes the DONE once");
    InlineEnd();

    /* A turn that ended on its budget: the timer keeps the wake. */
    io = InlineStart(&gate, 2);
    check(RdcuMsDkPublish(&gate, 0) && RdcuMsDkBegin(&gate, 0) &&
          RdcuMsDkEnd(&gate, 1) == RDCUMS_DK_TIMER, "inline: a budget pause is armed");
    InlineDone();
    check(inlineTurns == 0 && asyncSubmits == 1 && gate.Paused && !gate.Running &&
          !RdcuMsDkBegin(&gate, 0),
          "inline: no turn inside the budget pause, not even a direct one");
    check(WakeTurn(1) == RDCUMS_DK_IDLE && asyncSubmits == 2,
          "inline: the continuation takes the DONE");
    InlineEnd();

    /* Completions inside the inline turn's own submits: the scan owns
       them, the budget of eight still ends the turn, the timer resumes. */
    io = InlineStart(&gate, 12);
    asyncInline = 1;
    before = kicks;
    InlineDone();
    check(inlineTurns == 1 && inlineMaxDepth == 1 && inlineNext == RDCUMS_DK_TIMER &&
          gate.Paused && asyncSubmits == 5 && ndone == 0 && kicks == before,
          "inline: eight actions end the completion's turn on the continuation timer");
    for (i = 0; i < 4 && ndone == 0; i++) {
        next = WakeTurn(1);
        check(next == RDCUMS_DK_TIMER || next == RDCUMS_DK_IDLE,
              "inline: each continuation stays inside its budget");
    }
    check(inlineTurns == 1 && asyncSubmits == 12 && ndone == 1 &&
          doneStatus[0] == RDCUMS_IP_S_SUCCESS && !gate.Paused,
          "inline: the continuations finish the IOP once");
    InlineEnd();

    /* A DONE after the inline turn's final scan: no nested turn; the
       running turn's end hands it to the relay. */
    io = InlineStart(&gate, 3);
    AfterFinalScan(InlineDone);
    before = kicks;
    InlineDone();
    check(inlineTurns == 1 && inlineMaxDepth == 1 && inlineNext == RDCUMS_DK_RELAY &&
          asyncSubmits == 2 && asyncReq == NULL && kicks == before + 1 && gate.Pending,
          "inline: a DONE while the turn runs owes the relay, not a nested turn");
    check(WakeTurn(0) == RDCUMS_DK_IDLE && asyncSubmits == 3 && inlineTurns == 1,
          "inline: the relay takes the late DONE once");
    InlineDone();
    check(inlineTurns == 2 && ndone == 1 && doneStatus[0] == RDCUMS_IP_S_SUCCESS,
          "inline: the idle gate takes the last DONE inline again");
    InlineEnd();

    /* Deadline: the next piece is not sent past the IOP's cutoff. */
    io = InlineStart(&gate, 3);
    nowMs = io->DeadlineMs + 1;
    InlineDone();
    check(inlineTurns == 1 && asyncSubmits == 1 && asyncReq == NULL && ndone == 1 &&
          doneStatus[0] == RDCUMS_IP_S_TIME_OUT,
          "inline: past the deadline the turn answers instead of sending");
    InlineEnd();

    /* Teardown: the unit left with a piece in flight; the late return
       releases the private block once in the completion's turn. */
    io = InlineStart(&gate, 2);
    rec = io->Rec;
    RdcuMsIsSide.Left(NULL, &disk);
    check(ndone == 1 && doneStatus[0] == RDCUMS_IP_S_NO_DEVICE && rec->InUse == 1 &&
          asyncReq != NULL, "inline removal: answered while the engine owns the piece");
    check(gate.Pending && WakeTurn(0) == RDCUMS_DK_IDLE && asyncSubmits == 1 && rec->InUse == 1,
          "inline removal: the removal's own calldown runs and leaves the piece with the engine");
    before = kicks;
    if (asyncReq != NULL) {
        CompleteAsync(RDCUMS_S_NO_DEVICE, 0, RDCUST_HANDBACK, 0);
    }
    check(inlineTurns == 1 && ndone == 1 && rec->InUse == 0 && asyncSubmits == 1 &&
          !gate.Running,
          "inline removal: the late return releases the block once, no SEND");
    check(inlineNext == RDCUMS_DK_RELAY && gate.Pending && kicks == before + 1,
          "inline removal: the closed record's release owes one relay for its sweep");
    check(WakeTurn(0) == RDCUMS_DK_IDLE && ndone == 1 && asyncSubmits == 1 && inlineTurns == 1,
          "inline removal: the relay sweeps without another answer or SEND");
    wakeGate = NULL;
    inlineDeferred = 0;
    Drop();
}

static RDCUMS_IS_REC *DirectStart(RDCUMS_DPC_GATE *gate)
{
    RDCUMS_IS_REC *rec = StartAsyncDisk();

    memset(gate, 0, sizeof(*gate));
    wakeGate = gate;
    directMode = 2;
    return rec;
}

static void PublishDirectFollower(RDCUMS_IS_IO *io)
{
    int before = directTurns;

    check(directIrql == FAKE_DISPATCH_LEVEL && turnDepth == 1,
          "direct callback: one owner at dispatch level");
    if (ndone < 50) {
        doneHook = PublishDirectFollower;
        Request(Iop(io->Rec, RDCUMS_IP_WRITE, 0, 1, data));
        check(directTurns == before && wakeGate->Running && wakeGate->RawOwed,
              "direct callback: ingress owes a raw wake without starting a turn");
    }
}

static void PublishWatchdogFollower(RDCUMS_IS_IO *io)
{
    Request(Iop(io->Rec, RDCUMS_IP_WRITE, 1, 1, data));
}

static void TestDirectIngress(void)
{
    RDCUMS_DPC_GATE gate;
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *first, *second;
    int before, rawBefore, i, next;

    rec = DirectStart(&gate);
    directMode = 1;
    directIrql = FAKE_DISPATCH_LEVEL;
    asyncInline = 1;
    first = Iop(rec, RDCUMS_IP_WRITE, 0, 1, data);
    rawBefore = rawKicks;
    FLock();
    Request(first);
    FUnlock();
    check(directCalls == 1 && directTurns == 0 && asyncSubmits == 0 &&
          rawKicks == rawBefore + 1 && gate.Pending,
          "direct: IOS ingress over the side lock uses KickRaw");
    check(WakeTurn(0) == RDCUMS_DK_IDLE && asyncSubmits == 1 &&
          ndone == 1 && doneIo[0] == first,
          "direct: the queued turn takes the IOP once after unlock");
    InlineEnd();

    rec = DirectStart(&gate);
    directMode = 0;
    wakeGate = NULL;
    first = Iop(rec, RDCUMS_IP_WRITE, 0, 1, data);
    Request(first);
    wakeGate = &gate;
    directMode = 1;
    directIrql = FAKE_DISPATCH_LEVEL;
    asyncInline = 1;
    nowMs += 21001UL;
    rawBefore = rawKicks;
    doneHook = PublishWatchdogFollower;
    FireWatchdog();
    check(ndone == 1 && doneIo[0] == first && doneStatus[0] == RDCUMS_IP_S_TIME_OUT &&
          directCalls == 0 && directTurns == 0 && asyncSubmits == 0 &&
          rawKicks == rawBefore + 1 && gate.Pending && !gate.Running,
          "direct: the watchdog callback publishes its follower with KickRaw");
    check(WakeTurn(0) == RDCUMS_DK_IDLE && !gate.Pending && asyncSubmits == 1 &&
          ndone == 2 && doneIo[1] != first && doneStatus[1] == RDCUMS_IP_S_SUCCESS,
          "direct: one later turn takes and answers the watchdog follower once");
    InlineEnd();

    for (i = 0; i <= FAKE_DISPATCH_LEVEL + 1; i++) {
        rec = DirectStart(&gate);
        directMode = (i == FAKE_DISPATCH_LEVEL) ? 1 : 2;
        directIrql = i;
        before = kicks;
        rawBefore = rawKicks;
        Request(Iop(rec, RDCUMS_IP_WRITE, 0, 1, data));
        if (i <= FAKE_DISPATCH_LEVEL) {
            check(asyncSubmits == 1 && asyncReq != NULL && kicks == before &&
                  directTurns == 1 && directNext == RDCUMS_DK_IDLE && !gate.Running,
                  "direct: SEND reaches the unit before request return without a kick");
        } else {
            check(asyncSubmits == 0 && directTurns == 0 && rawKicks == rawBefore + 1 &&
                  gate.Pending, "direct: above dispatch level uses the raw wake");
            (void)WakeTurn(0);
        }
        check(directRaises == (i < FAKE_DISPATCH_LEVEL) && directIrql == i,
              "direct: raise only below dispatch level and restore the caller");
        InlineDone();
        InlineEnd();
    }

    for (i = 0; i < 3; i++) {
        rec = DirectStart(&gate);
        if (i == 0) {
            check(RdcuMsDkPublish(&gate, 0), "direct: a publisher owns the turn");
        } else if (i == 1) {
            check(RdcuMsDkPublish(&gate, 0) && RdcuMsDkBegin(&gate, 0) &&
                  RdcuMsDkEnd(&gate, 1) == RDCUMS_DK_TIMER,
                  "direct: the continuation owns the turn");
        } else {
            directMode = 1;
        }
        before = kicks;
        rawBefore = rawKicks;
        Request(Iop(rec, RDCUMS_IP_WRITE, 0, 1, data));
        check(directCalls == 1 && directTurns == 0 && asyncSubmits == 0 &&
              kicks == before + 1 && rawKicks == rawBefore + 1 &&
              gate.Paused == (i == 1) && gate.Pending == (i != 1),
              "direct: reserved, paused or disallowed caller falls back to KickRaw");
        check(directRaises == 0 && directIrql == 0,
              "direct: a refused turn leaves the caller's IRQL alone");
        check(WakeTurn(i == 1) == RDCUMS_DK_IDLE && asyncSubmits == 1,
              "direct: the wake owner sends the waiting IOP");
        InlineDone();
        InlineEnd();
    }

    rec = DirectStart(&gate);
    rec->Draining = 1;
    before = kicks;
    rawBefore = rawKicks;
    Request(Iop(rec, RDCUMS_IP_WRITE, 0, 1, data));
    check(directCalls == 0 && kicks == before + 1 && rawKicks == rawBefore &&
          ndone == 0 && gate.Pending, "direct: stopped ingress defers its answer with Kick");
    check(WakeTurn(0) == RDCUMS_DK_RELAY && ndone == 1 && doneStatus[0] == RDCUMS_IP_S_NO_DEVICE,
          "direct: the stopped answer runs in the queued turn and owes a sweep");
    check(WakeTurn(0) == RDCUMS_DK_IDLE && ndone == 1,
          "direct: the stopped answer is delivered once");
    rec->Draining = 0;
    InlineEnd();

    Reset();
    MakeUnit(&disk, 0, 0, 512, 99999);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    memset(&gate, 0, sizeof(gate));
    wakeGate = &gate;
    directMode = 2;
    before = kicks;
    rawBefore = rawKicks;
    Request(Iop(rec, RDCUMS_IP_MEDIA_CHECK, 0, 0, NULL));
    check(directCalls == 0 && kicks == before + 1 && rawKicks == rawBefore &&
          ndone == 0 && gate.Pending, "direct: untimed ingress keeps Kick");
    (void)WakeTurn(0);
    InlineEnd();

    rec = DirectStart(&gate);
    env.Direct = NULL;
    before = kicks;
    rawBefore = rawKicks;
    Request(Iop(rec, RDCUMS_IP_WRITE, 0, 1, data));
    check(directCalls == 0 && asyncSubmits == 0 && kicks == before + 1 &&
          rawKicks == rawBefore + 1 && gate.Pending, "direct: a NULL entry keeps KickRaw");
    env.Direct = FDirect;
    check(WakeTurn(0) == RDCUMS_DK_IDLE && asyncSubmits == 1,
          "direct: a NULL entry leaves the SEND for the queued turn");
    InlineDone();
    InlineEnd();

    batchRecord = DirectStart(&gate);
    AfterFinalScan(PublishAfterFinalScan);
    PublishAfterFinalScan();
    check(directTurns == 1 && directNext == RDCUMS_DK_RELAY && gate.Pending &&
          gate.RawOwed && !gate.Running && ndone == 1 && nin == 1,
          "direct: ingress after the final scan owes the relay");
    check(WakeTurn(0) == RDCUMS_DK_IDLE && ndone == 2 && nin == 0,
          "direct: the relay takes the late ingress once");
    InlineEnd();

    rec = DirectStart(&gate);
    asyncInline = 1;
    doneHook = PublishDirectFollower;
    Request(Iop(rec, RDCUMS_IP_WRITE, 0, 1, data));
    check(directTurns == 1 && directNext == RDCUMS_DK_TIMER && gate.Paused &&
          !gate.Running && !gate.Pending && ndone > 0 && ndone < 50 &&
          !RdcuMsDkBegin(&gate, 0), "direct: the budget pause belongs to the timer");
    next = directNext;
    for (i = 0; i < 50 && next == RDCUMS_DK_TIMER; i++) {
        next = WakeTurn(1);
    }
    check(next == RDCUMS_DK_IDLE && ndone == 50 && asyncSubmits == 50 &&
          directCalls == 50 && directTurns == 1 && turnMaxDepth == 1 &&
          directRaises == 1 && directIrql == 0 && nin == 0,
          "direct: fifty callback-driven pieces finish with one turn on the stack");
    for (i = 0; i < ndone; i++) {
        check(doneStatus[i] == RDCUMS_IP_S_SUCCESS, "direct: each piece succeeds");
    }
    doneHook = NULL;
    InlineEnd();

    rec = DirectStart(&gate);
    first = Iop(rec, RDCUMS_IP_WRITE, 0, 1, data);
    Request(first);
    /* Model ingress between DONE publication and its wake reservation. */
    wakeGate = NULL;
    InlineDone();
    wakeGate = &gate;
    second = Iop(rec, RDCUMS_IP_WRITE, 1, 1, data);
    before = kicks;
    Request(second);
    check(directTurns == 2 && ndone == 1 && doneIo[0] == first &&
          doneStatus[0] == RDCUMS_IP_S_SUCCESS && asyncSubmits == 2 &&
          asyncReq != NULL && kicks == before && !gate.Running,
          "direct: the earlier ready DONE retires before the new SEND");
    InlineDone();
    check(WakeTurn(0) == RDCUMS_DK_IDLE && ndone == 2 && doneIo[1] == second &&
          doneStatus[1] == RDCUMS_IP_S_SUCCESS, "direct: both IOPs answer exactly once");
    InlineEnd();
}

static void TestWatchdogSteadyLoad(void)
{
    RDCUMS_IS_REC *rec = StartAsyncDisk();
    RDCUMS_IS_IO *io;
    int i;

    /* The first one-shot wraps to zero; no IOP spans two commands. */
    nowMs = 0UL - 21001UL;
    for (i = 0; i < 40; i++) {
        io = AsyncDiskRequest(rec, RDCUMS_IP_READ, 1);
        check(ndone == i && asyncReq != NULL &&
              watchdogPrograms == 1 && watchdogDelay == 21001UL,
              "idle watchdog: one set across single-in-flight submissions");
        CompleteAsync(RDCUMS_S_SUCCESS, 0, RDCUST_HANDBACK | RDCUST_TASK_ENDED, 512);
        check(ndone == i, "idle watchdog: completion queues DONE for the next turn");
        RdcuMsIsDpc();
        check(ndone == i + 1 && doneIo[i] == io && doneStatus[i] == RDCUMS_IP_S_SUCCESS &&
              watchdogPrograms == 1 && watchdogDelay == 21001UL,
              "idle watchdog: due DONE needs no preamble wake and idle leaves the timer armed");
        nowMs++;
    }
    nowMs = 0;
    FireWatchdog();
    check(watchdogPrograms == 1 && watchdogDelay == 0 && ndone == 40,
          "idle watchdog: stale expiry wakes once with nothing outstanding");
    io = AsyncDiskRequest(rec, RDCUMS_IP_READ, 1);
    check(watchdogPrograms == 2 && watchdogDelay == 21001UL,
          "idle watchdog: a request after expiry arms a new timer");
    PublishDoneAfterFinalScan();
    RdcuMsIsDpc();
    check(ndone == 41 && doneIo[40] == io && watchdogPrograms == 2,
          "idle watchdog: the next command completes without a timer write");
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();
}

static void TestWatchdogIdleOverdue(void)
{
    RDCUMS_IS_REC *rec = StartAsyncDisk();

    (void)AsyncDiskRequest(rec, RDCUMS_IP_READ, 1);
    PublishDoneAfterFinalScan();
    RdcuMsIsDpc();

    /* The one-shot expired without its DPC. The idle scan must forget it. */
    nowMs = 21002;
    watchdogDelay = 0;
    RdcuMsIsDpc();
    check(watchdogPrograms == 1 && watchdogDelay == 0,
          "idle watchdog: clearing an overdue due time does not program the timer");

    /* After nearly one full clock wrap the stale due time would look early. */
    nowMs = 20001;
    (void)AsyncDiskRequest(rec, RDCUMS_IP_READ, 1);
    check(watchdogPrograms == 2 && watchdogDelay == 21001UL,
          "idle watchdog: a missed expiry cannot suppress the next timer set");
    PublishDoneAfterFinalScan();
    RdcuMsIsDpc();
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();
}

static void TestWatchdogLateDone(void)
{
    RDCUMS_IS_REC *rec = StartAsyncDisk();
    RDCUMS_IS_IO *io = AsyncDiskRequest(rec, RDCUMS_IP_READ, 1);
    int more;

    /* Release the register and preamble scan locks, then publish DONE
       as the empty dispatch loop drops the lock for the last time. */
    unlocksToHold = 3;
    unlockHold = PublishDoneAfterFinalScan;
    more = RdcuMsIsDpc();
    check(!more && asyncReq == NULL && ndone == 0 &&
          watchdogPrograms == 2 && watchdogDelay == 1,
          "idle watchdog: the final scan wakes a DONE queued after dispatch");
    nowMs++;
    FireWatchdog();
    RdcuMsIsDpc();
    check(ndone == 1 && doneIo[0] == io && doneStatus[0] == RDCUMS_IP_S_SUCCESS,
          "idle watchdog: the late DONE answers on the next turn");
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();
}

static void TestDeferredBatches(void)
{
    RDCUMS_IS_REC *rec = StartAsyncDisk();
    int i, more, before;
    unsigned long armed;

    for (i = 0; i < 20; i++) {
        Request(Iop(rec, RDCUMS_IP_MEDIA_CHECK, 0, 0, NULL));
    }
    more = RdcuMsIsDpc();
    check(more && ndone == 8 && nin == 12, "calldown: registration and ingress dispatch limited to eight");
    more = RdcuMsIsDpc();
    check(more && ndone == 16 && nin == 4, "calldown: continuation consumes the next batch");
    more = RdcuMsIsDpc();
    check(!more && ndone == 20 && nin == 0 && watchdogPrograms == 1 && watchdogDelay != 0,
          "calldown: idle after the remaining work leaves the one-shot armed");
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();

    rec = StartAsyncDisk();
    asyncInline = 1;
    rec->Fields.MaxXfer = 512;
    Request(Iop(rec, RDCUMS_IP_WRITE, 0, 10, data));
    more = RdcuMsIsDpc();
    check(more && asyncSubmits == 4 && ndone == 0 && watchdogDelay == 1,
          "calldown: eight ready SEND/DONE actions return more and wake the remaining action");
    (void)RdcuMsIsDpc();
    (void)RdcuMsIsDpc();
    check(asyncSubmits == 10 && ndone == 1 && doneStatus[0] == RDCUMS_IP_S_SUCCESS,
          "calldown: inline completions continue and answer once");
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();

    rec = StartAsyncDisk();
    asyncBusy = 1;
    (void)AsyncDiskRequest(rec, RDCUMS_IP_WRITE, 1);
    for (i = 0; i < 19; i++) {
        Request(Iop(rec, RDCUMS_IP_WRITE, 0, 1, data));
    }
    (void)RdcuMsIsDpc();
    (void)RdcuMsIsDpc();
    more = RdcuMsIsDpc();
    check(!more && ndone == 0 && watchdogDelay == 10 && submits == 1,
          "worker gate: blocked followers and a future SEND do not spin");
    nowMs = 70000;
    FireWatchdog();
    check(ndone == 8 && watchdogDelay == 1, "watchdog: answer batch limited to eight and timer rearmed");
    nowMs++;
    FireWatchdog();
    check(ndone == 16 && watchdogDelay == 1, "watchdog: second bounded answer batch");
    nowMs++;
    FireWatchdog();
    armed = watchdogDelay;
    (void)RdcuMsIsDpc();
    check(ndone == 20 && submits == 1 && rec->InUse == 0 && rec->FenceGen == 0 && watchdogDelay == armed,
          "worker gate: absolute cutoff answers stalled admissions without a write fence");
    for (i = 0; i < ndone; i++) {
        check(doneStatus[i] == RDCUMS_IP_S_TIME_OUT, "watchdog: each gated or held IOP times out");
    }
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();

    batchRecord = StartAsyncDisk();
    AfterFinalScan(PublishAfterFinalScan);
    before = kicks;
    more = RdcuMsIsDpc();
    check(!more && nin == 1 && ndone == 0 && watchdogDelay == 0 && kicks > before,
          "calldown: publication after the final scan demands a fresh dispatch even with no timer");
    (void)RdcuMsIsDpc();
    check(ndone == 1, "calldown: the next turn consumes the late publication");
    RdcuMsIsSide.Left(NULL, &disk);
    Drop();

    rec = StartAsyncDisk();
    RdcuMsIsSide.Left(NULL, &disk);
    stoppedDepth = stoppedMaxDepth = 0;
    stoppedLeft = 19;
    doneHook = StoppedFollower;
    Request(Iop(rec, RDCUMS_IP_WRITE, 0, 1, data));
    check(ndone == 0, "stopped ingress: no inline callback");
    more = RdcuMsIsDpc();
    check(more && ndone == 8 && nstopped == 1 && stoppedMaxDepth == 1,
          "stopped ingress: callback reentry is flat and yields after eight answers");
    (void)RdcuMsIsDpc();
    more = RdcuMsIsDpc();
    check(!more && ndone == 19 && stoppedMaxDepth == 1 && rec->Outstanding == 0 && submits == 0,
          "stopped ingress: one reply for every follower and no submission");
    for (i = 0; i < ndone; i++) {
        int j;

        check(doneStatus[i] == RDCUMS_IP_S_NO_DEVICE, "stopped ingress: reply is NO_DEVICE");
        for (j = 0; j < i; j++) {
            check(doneIo[i] != doneIo[j], "stopped ingress: distinct IOP replies");
        }
    }
    Drop();
}

static void TestUnsentAsyncResults(void)
{
    static const unsigned long delays[] = { 100, 500, 1000 };
    int scenario, attempt;

    for (scenario = 0; scenario < 3; scenario++) {
        RDCUMS_IS_REC *rec = StartAsyncDisk();
        RDCUMS_IS_IO *io = AsyncDiskRequest(rec, RDCUMS_IP_WRITE, 1);
        int shortage = scenario != 0;
        int recover = scenario == 2;

        /* A write refused for lack of resources can succeed on its third retry. */
        for (attempt = 0; attempt < 4 && asyncReq != NULL; attempt++) {
            if (recover && attempt == 3) {
                CompleteAsync(RDCUMS_S_SUCCESS, 0, RDCUST_HANDBACK | RDCUST_TASK_ENDED, 512);
                (void)RdcuMsIsDpc();
                break;
            }
            CompleteAsync((UCHAR)(shortage ? RDCUMS_S_RESOURCE : RDCUMS_S_ERROR),
                          (UCHAR)(shortage ? 0 : 0x08), RDCUST_NEVER_STARTED | RDCUST_HANDBACK, 0);
            (void)RdcuMsIsDpc();
            if (attempt < 3) {
                check(ndone == 0 && retryPauseMs == 0 &&
                      watchdogDelay > 0 && watchdogDelay <= delays[attempt],
                      "unsent write: a bounded deferred retry preserves the IOP");
                nowMs += delays[attempt];
                FireWatchdog();
                (void)RdcuMsIsDpc();
            }
        }
        if (recover) {
            check(attempt == 3 && asyncSubmits == 4 && rec->Counts.Retries == 3 &&
                  ndone == 1 && doneIo[0] == io && doneStatus[0] == RDCUMS_IP_S_RETRIED &&
                  rec->FenceGen == 0 && rec->InUse == 0,
                  "unsent write: the third resource retry completes the original IOP");
        } else {
            check(attempt == 4 && ndone == 1 && rec->FenceGen == 0 && rec->InUse == 0 &&
                  doneStatus[0] == (shortage ? RDCUMS_IP_S_MEMORY_ERROR : RDCUMS_IP_S_TIME_OUT),
                  "unsent write: retry exhaustion reports the cause without fencing");
        }
        RdcuMsIsSide.Left(NULL, &disk);
        Drop();
    }
}

static void TestTimedRetryProof(void)
{
    static const unsigned long remaining[] = { 1900UL, 1400UL, 400UL };
    static const unsigned char aborted[18] = { 0x70, 0, 0x0B, 0, 0, 0, 0, 10 };
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *io;
    RDCUMS_REQ *q;
    unsigned int i;

    Reset();
    nio = 0;
    EnableFakeWatchdog();
    MakeUnit(&disk, 0, 0, 512, 99999);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    memset(data, 0x31, 512);
    io = Iop(rec, RDCUMS_IP_WRITE, 0, 1, data);
    io->Iop = &iops[0];
    Request(io);
    RdcuMsIsDpc();
    for (i = 0; i < sizeof(remaining) / sizeof(remaining[0]); i++) {
        q = Take();
        if (q == NULL) {
            check(0, "timed retry: the prior positive refusal must retry");
            break;
        }
        q->Proof.Flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK;
        CompleteReq(q, RDCUMS_S_ERROR, 0x08, NULL, 0);
        check(ndone == 0 && nreq == 1 && reqs[0]->Timing.AdmissionMs == remaining[i] &&
              ((const unsigned char *)reqs[0]->Data)[0] == 0x31,
              "timed retry: pauses share credit and preserve the original write bytes");
    }
    q = Take();
    if (q != NULL) {
        CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, 512);
    }
    check(ndone == 1 && doneStatus[0] == RDCUMS_IP_S_RETRIED,
          "timed retry: one terminal success with retry after all three pauses");

    memset(data, 0x4C, 512);
    io = Iop(rec, RDCUMS_IP_READ, 1, 1, data);
    io->Iop = &iops[1];
    Request(io);
    RdcuMsIsDpc();
    for (i = 0; i < 2; i++) {
        q = Take();
        if (q == NULL) {
            check(0, "timed replay: a proved read may replay once");
            break;
        }
        q->Proof.Flags = RDCUST_HANDBACK | RDCUST_TASK_ENDED |
                         RDCUST_REPLAY_SAFE | RDCUST_DISPATCHED;
        q->Proof.DispatchMs = nowMs;
        q->Proof.ActiveMs = 20000;
        memset(q->Data, 0x66, 512);
        CompleteReq(q, RDCUMS_S_ERROR, 0, NULL, 0);
        check(data[0] == 0x4C && nreq == (i == 0 ? 1 : 0),
              "timed replay: only one replay, and no failed read bytes published");
    }
    check(ndone == 2, "timed replay: failed replay is terminal");

    for (i = 0; i < 2; i++) {
        ULONG attempt;
        ULONG active;

        io = Iop(rec, RDCUMS_IP_WRITE, 2 + i, 1, data);
        io->Iop = &iops[2 + i];
        Request(io);
        RdcuMsIsDpc();
        q = Take();
        check(q != NULL, "timed write: the original write reaches the unit");
        if (q == NULL) {
            break;
        }
        attempt = q->Timing.Attempt;
        active = q->Timing.ActiveMs;
        q->Proof.Flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK;
        if (i != 0) {
            q->Proof.Flags |= RDCUST_DISPATCHED | RDCUST_TASK_ENDED;
            q->Proof.DispatchMs = nowMs - 100;
            q->Proof.ActiveMs = active;
        }
        CompleteReq(q, RDCUMS_S_ERROR, 2, aborted, 0);
        check(ndone == 2 + (int)i && nreq == 1 && rec->FenceGen == 0,
              "timed write: positive no-start proof permits one ABORTED COMMAND replay");
        q = Take();
        if (q == NULL) {
            break;
        }
        check(q->Timing.Attempt == attempt + 1 &&
              q->Timing.ActiveMs == active - (i ? 100UL : 0UL) &&
              ((const unsigned char *)q->Data)[0] == 0x4C,
              "timed write: replay keeps the write data and remaining active budget");
        if (i == 0) {
            CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, 512);
            check(ndone == 3 && doneStatus[2] == RDCUMS_IP_S_RETRIED,
                  "timed write: successful replay reports recovered status");
        } else {
            q->Proof.Flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK;
            CompleteReq(q, RDCUMS_S_ERROR, 2, aborted, 0);
            check(ndone == 4 && doneStatus[3] != RDCUMS_IP_S_SUCCESS &&
                  nreq == 0 && rec->FenceGen == 0,
                  "timed write: a second proven refusal ends the IOP without another replay");
        }
    }

    Request(Iop(rec, RDCUMS_IP_WRITE, 4, 1, data));
    Request(Iop(rec, RDCUMS_IP_READ, 5, 1, data));
    RdcuMsIsDpc();
    q = Take();
    check(q != NULL && nreq == 0, "timed write: follower stays behind the running write");
    if (q != NULL) {
        q->Proof.Flags = RDCUST_DISPATCHED | RDCUST_TASK_ENDED | RDCUST_HANDBACK;
        q->Proof.DispatchMs = nowMs;
        q->Proof.ActiveMs = 20000;
        CompleteReq(q, RDCUMS_S_ERROR, 2, aborted, 0);
        check(ndone == 5 && doneStatus[4] != RDCUMS_IP_S_SUCCESS &&
              nreq == 0 && rec->FenceGen != 0,
              "timed write: ABORTED COMMAND with zero progress is terminal and fences admission");
        RdcuMsIsDpc();
        check(ndone == 6 && nreq == 0 && doneStatus[5] == RDCUMS_IP_S_TIME_OUT,
              "timed write: the fence rejects the follower before submission");
    }
    RdcuMsIsSide.Left(NULL, &disk);
}

static void TestTimedFirstSend(void)
{
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *io;
    RDCUMS_REQ *q;

    Reset();
    nio = 0;
    EnableFakeWatchdog();
    MakeUnit(&disk, 0, 0, 512, 99999);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    workerStalled = 1;
    io = Iop(rec, RDCUMS_IP_WRITE, 0, 1, data);
    io->Iop = &iops[0];
    Request(io);
    RdcuMsIsDpc();
    nowMs = 21000;
    FireWatchdog();
    check(ndone == 0 && watchdogDelay == 1,
          "first send: last instant with one active tick is still admissible");
    nowMs++;
    FireWatchdog();
    check(ndone == 1 && io->IorStatus == RDCUMS_IP_S_TIME_OUT && !rec->FenceGen,
          "first send: wholly unsent write expires without fencing its LUN");
    q = Take();
    if (q != NULL) {
        check(!q->Timing.TryDispatch(q->Timing.Context),
              "first send: worker cannot start after the watchdog's claim");
        CompleteReq(q, RDCUMS_S_TIMEOUT, 0, NULL, 0);
    }
    check(ndone == 1, "first send: late unit return cannot re-answer IOS");
    RdcuMsIsSide.Left(NULL, &disk);
}

static void TestTimedWake(void)
{
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *io;
    RDCUMS_REQ *q;

    Reset();
    nio = 0;
    EnableFakeWatchdog();
    MakeUnit(&disk, 0, 0, 512, 99999);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    fakeWakeGeneration = 23;
    io = Iop(rec, RDCUMS_IP_READ, 0, 1, data);
    io->Iop = &iops[0];
    Request(io);
    io = Iop(rec, RDCUMS_IP_READ, 1, 1, data);
    io->Iop = &iops[1];
    Request(io);
    RdcuMsIsDpc();
    check(nreq == 1, "wake: only the reserved first command is submitted");
    if (nreq != 0) {
        q = Take();
        check(q->Timing.WakeGeneration == 23 && q->Timing.ActiveMs == 55000 &&
              q->Timing.DeadlineMs == 75000, "wake: reservation gives the first IOP a 55/75 budget");
        fakeWakeGeneration = 0;
        CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, 512);
    }
    RdcuMsIsDpc();
    if (nreq != 0) {
        q = Take();
        check(q->Timing.WakeGeneration == 0 && q->Timing.ActiveMs == 20000 &&
              q->Timing.DeadlineMs == 40000, "wake: followers retain the ordinary budget");
        CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, 512);
    }
    check(ndone == 2, "wake: both IOPs complete once");
    RdcuMsIsSide.Left(NULL, &disk);
}

static void TestTimedWakeRegrant(void)
{
    RDCUMS_IS_REC *rec;
    RDCUMS_REQ *q;

    Reset();
    nio = 0;
    EnableFakeWatchdog();
    MakeUnit(&disk, 0, 0, 512, 99999);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    fakeWakeGeneration = 31;
    workerStalled = 1;
    Request(Iop(rec, RDCUMS_IP_READ, 0, 1, data));
    Request(Iop(rec, RDCUMS_IP_READ, 1, 1, data));
    RdcuMsIsDpc();
    q = Take();
    if (q != NULL) {
        q->Proof.Flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK;
        CompleteReq(q, RDCUMS_S_TIMEOUT, 0, NULL, 0);
    }
    workerStalled = 0;
    RdcuMsIsDpc();
    q = Take();
    check(q != NULL && q->Timing.WakeGeneration == 31 &&
          q->Timing.ActiveMs == 55000 && q->Timing.DeadlineMs == 75000,
          "wake: an unsent predecessor regrants to the registered follower");
    if (q != NULL) {
        CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, 512);
    }
    RdcuMsIsSide.Left(NULL, &disk);
}

static void TestTimedPinnedAck(void)
{
    RDCUMS_IS_REC *rec;
    RDCUMS_REQ *old;
    RDCUMS_REQ *replacement;
    RDCUST_TIMING timing;

    Reset();
    nio = 0;
    EnableFakeWatchdog();
    MakeUnit(&cd, 5, 0x80, 2048, 999);
    Arrive(&cd);
    Load();
    rec = RecOf(0);
    QueueCdAcknowledgement(rec);
    RdcuMsIsDpc();
    old = Take();
    if (old == NULL) {
        RdcuMsIsSide.Left(NULL, &cd);
        return;
    }
    timing = old->Timing;
    timing.Hold(timing.Context);
    CompleteReq(old, RDCUMS_S_ISOLATED, 0, NULL, 0);
    check(refillQueued, "cd ack: detached pinned header queues refill before handback");
    RunRefill();
    QueueCdAcknowledgement(rec);
    RdcuMsIsDpc();
    replacement = Take();
    check(replacement != NULL && replacement != old,
          "cd ack: fresh header submits while old generation remains pinned");
    timing.Handback(timing.Context, RDCUST_HANDBACK);
    timing.Drop(timing.Context);
    RunRefill();
    check(replacement == NULL || (rec->AckBusy && rec->AckBlock == NULL),
          "cd ack: old handback cannot restore its header over a live replacement");
    if (replacement != NULL) {
        CompleteReq(replacement, RDCUMS_S_SUCCESS, 0, NULL, 0);
    }
    check(ndone == 2, "cd ack: each acknowledgement completes once");
    RdcuMsIsSide.Left(NULL, &cd);
}

static void TestTimedFollowers(void)
{
    static const unsigned int funcs[] = {
        RDCUMS_IP_WRITE, RDCUMS_IP_READ, RDCUMS_IP_FLUSH, RDCUMS_IP_WRITE
    };
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *io;
    RDCUMS_REQ *q;
    unsigned int i;

    Reset();
    nio = 0;
    EnableFakeWatchdog();
    MakeUnit(&disk, 0, 0, 512, 99999);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    for (i = 0; i < sizeof(funcs) / sizeof(funcs[0]); i++) {
        io = Iop(rec, funcs[i], i, 1, data);
        io->Iop = &iops[i];
        Request(io);
    }
    RdcuMsIsDpc();
    nowMs = 15000;
    FireWatchdog();
    check(nreq == 1 && ndone == 0, "timed ordering: followers stay behind a healthy predecessor");
    for (i = 0; i < sizeof(funcs) / sizeof(funcs[0]); i++) {
        if (nreq != 1) {
            check(0, "timed ordering: exactly the next IOP reaches the worker");
            break;
        }
        q = Take();
        check(q->Timing.AdmissionMs == 2000UL &&
              q->Timing.ActiveMs == (i == 2 ? 60000UL : 20000UL) &&
              q->Timing.DeadlineMs == (i == 2 ? 80000UL : 40000UL),
              "timed ordering: predecessor time does not use admission and flush selects 60/80");
        CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, q->DataLength);
        check(ndone == (int)i + 1 && doneIo[i]->Iop == &iops[i] &&
              doneStatus[i] == RDCUMS_IP_S_SUCCESS,
              "timed ordering: completion maintains the acceptance order");
        RdcuMsIsDpc();
    }
    while (nreq != 0) {
        CompleteReq(Take(), RDCUMS_S_SUCCESS, 0, NULL, 512);
    }
    RdcuMsIsSide.Left(NULL, &disk);
}

static void TestTimedStartStop(void)
{
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *io;
    RDCUMS_REQ *q;
    unsigned char cdb[6] = { 0x1B, 0, 0, 0, 2, 0 };

    Reset();
    nio = 0;
    EnableFakeWatchdog();
    MakeUnit(&cd, 5, 0x80, 2048, 999);
    Arrive(&cd);
    Load();
    rec = RecOf(0);
    io = Iop(rec, RDCUMS_IP_READ, 0, 0, NULL);
    io->Iop = &iops[0];
    io->HasSrb = 1;
    io->Srb.Cdb = cdb;
    io->Srb.CdbLength = sizeof(cdb);
    Request(io);
    RdcuMsIsDpc();
    check(nreq == 1, "timed START STOP UNIT: submit the CD SRB");
    if (nreq == 1) {
        q = Take();
        check(q->Cdb[0] == 0x1B && q->Timing.ActiveMs == 55000UL &&
              q->Timing.DeadlineMs == 75000UL, "timed START STOP UNIT: 55/75 budget without wake");
        CompleteReq(q, RDCUMS_S_TIMEOUT, 0, NULL, 0);
        check(ndone == 1 && io->IorStatus == RDCUMS_IP_S_TIME_OUT &&
              io->Answer.SrbStatus == 0x04 && io->Answer.DataTransferLength == 0,
              "timed CD: timeout publishes the IOR and SRB error once");
    }
    RdcuMsIsSide.Left(NULL, &cd);
}

static void TestTimedKeptFlags(void)
{
    RDCUMS_IS_REC *rec;
    RDCUMS_REQ *q;

    Reset();
    nio = 0;
    EnableFakeWatchdog();
    MakeUnit(&disk, 0, 0, 512, 99999);
    Arrive(&disk);
    Load();
    rec = RecOf(0);
    Request(Iop(rec, RDCUMS_IP_READ, 0, 1, data));
    RdcuMsIsDpc();
    check(nreq == 1, "timed KEPT: submit a read");
    if (nreq == 1) {
        q = Take();
        CompleteReq(q, RDCUMS_S_KEPT | RDCUMS_S_SENSE_VALID, 0, NULL, 0);
        check(ndone == 1 && rec->FenceGen != 0 && rec->FenceUnsafe,
              "timed KEPT: status flags cannot hide kept ownership");
        FFree(q);
    }
    RdcuMsIsSide.Left(NULL, &disk);
}

static void TestTimedOptical(void)
{
    static const unsigned char ops[] = { 0xA1, 0x5B, 0x2C, 0x58, 0x04 };
    static const unsigned char immed[] = { 0x10, 0x01, 0x02, 0x01, 0x02 };
    unsigned char sense[18] = { 0x70, 0, 5, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0x24 };
    unsigned char cdb[12];
    unsigned char header[12];
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *io;
    RDCUMS_REQ *q;
    unsigned int i;
    int immediate;
    int before;

    Reset();
    nio = 0;
    EnableFakeWatchdog();
    MakeUnit(&cd, 5, 0x80, 2048, 999);
    Arrive(&cd);
    Load();
    rec = RecOf(0);
    for (i = 0; i < sizeof(ops); i++) {
        for (immediate = 0; immediate <= 1; immediate++) {
            memset(cdb, 0, sizeof(cdb));
            memset(header, 0, sizeof(header));
            cdb[0] = ops[i];
            io = Iop(rec, RDCUMS_IP_READ, 0, 0, NULL);
            io->HasSrb = 1;
            io->Srb.Cdb = cdb;
            io->Srb.CdbLength = (unsigned char)((ops[i] == 0x04) ? 6 : (ops[i] == 0xA1 ? 12 : 10));
            if (ops[i] == 0x04) {
                cdb[1] = 0x11;
                header[1] = (unsigned char)(immediate ? immed[i] : 0);
                header[3] = 8;
                io->Srb.SrbFlags = RDCUMS_FS_FL_DATA_OUT;
                io->Srb.DataTransferLength = sizeof(header);
                io->Srb.HasData = 1;
                io->SrbData = header;
            } else if (immediate) {
                cdb[1] = (unsigned char)immed[i];
            }
            before = ndone;
            Request(io);
            RdcuMsIsDpc();
            if (!immediate) {
                check(ndone == before + 1 && nreq == 0 &&
                      io->Answer.SrbStatus == 0x06 &&
                      io->IorStatus == RDCUMS_IP_S_INVALID_COMMAND,
                      "timed optical: synchronous maintenance is refused before submission");
            } else {
                check(ndone == before && nreq == 1,
                      "timed optical: IMMED requires the device acknowledgement");
            }
            if (nreq != 0) {
                q = Take();
                check(q->Timing.ActiveMs == 20000UL &&
                      q->Timing.DeadlineMs == q->Timing.AcceptedMs + 40000UL,
                      "timed optical: maintenance acknowledgement uses the ordinary budget");
                CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, q->DataLength);
                check(ndone == before + 1 && io->Answer.SrbStatus == 1,
                      "timed optical: acknowledge once when the device has answered");
            }
        }
    }
    for (i = 0; i < 2; i++) {
        memset(cdb, 0, sizeof(cdb));
        cdb[0] = (unsigned char)(i == 0 ? 0x55 : 0x0A); /* MODE SELECT (10) or WRITE (6) */
        cdb[8] = (unsigned char)(i == 0 ? sizeof(header) : 0);
        cdb[4] = (unsigned char)(i == 0 ? 0 : 1);
        io = Iop(rec, RDCUMS_IP_READ, 0, 0, NULL);
        io->HasSrb = 1;
        io->Srb.Cdb = cdb;
        io->Srb.CdbLength = (unsigned char)(i == 0 ? 10 : 6);
        io->Srb.SrbFlags = RDCUMS_FS_FL_DATA_OUT;
        io->Srb.DataTransferLength = i == 0 ? sizeof(header) : 2048;
        io->Srb.HasData = 1;
        io->SrbData = data;
        before = ndone;
        Request(io);
        RdcuMsIsDpc();
        q = Take();
        check(q != NULL, "timed optical: data-out SRB is submitted");
        if (q == NULL) {
            break;
        }
        q->Proof.Flags = RDCUST_DISPATCHED | RDCUST_TASK_ENDED | RDCUST_HANDBACK;
        CompleteReq(q, RDCUMS_S_ERROR, 2, sense, 0);
        check(ndone == before + 1 && nreq == 0 && (rec->FenceGen != 0) == (i != 0),
              "timed optical: a clean MODE SELECT refusal is final, an aborted write fences");
        sense[2] = 0x0B;
        sense[12] = 0;
    }
    RdcuMsIsSide.Left(NULL, &cd);
}

static RDCUMS_IS_REC *holdRec;

static void HoldNotice(RDCUMS_IS_REC *Rec)
{
    check(Aer(RDCUMS_IS_AEP_PEND_UNCONFIG_DCB, &dcbs[0], Rec, 0, NULL) == RDCUMS_IS_AEP_SUCCESS,
          "hold: pending notice succeeds");
}

static RDCUMS_IS_REC *HoldDisk(void)
{
    Reset();
    nio = 0;
    MakeUnit(&disk, 0, 0x80, 512, 999);
    Arrive(&disk);
    Load();
    return RecOf(0);
}

static void HoldEnd(RDCUMS_IS_REC *rec)
{
    void *ddb = rec->Ddb;

    check(Aer(RDCUMS_IS_AEP_UNCONFIG_DCB, &dcbs[0], rec, 0, NULL) == RDCUMS_IS_AEP_SUCCESS,
          "hold: unconfigure follows pending");
    check(Aer(RDCUMS_IS_AEP_UNINITIALIZE, NULL, rec, 0, &ddb) == RDCUMS_IS_AEP_SUCCESS &&
          rec->Draining && !rec->Closed && rec->Ddb == NULL, "hold: uninitialize keeps drain until reuse");
    RdcuMsIsChildGone(rec);
    RdcuMsIsDpc();
    check(RdcuMsIsRecords() == 1, "hold: child deletion does not free a standing unit");
    RdcuMsIsSide.Left(NULL, &disk);
    RdcuMsIsDpc();
    check(RdcuMsIsRecords() == 0 && allocs == allocBase, "hold: full removal order frees record and blocks once");
}

static void HoldTimeout(RDCUMS_IS_IO *Io)
{
    (void)Io;
    check(Timeout(&iops[2]) == RDCUMS_IS_AEP_SUCCESS && ndone == 2 &&
          doneStatus[1] == RDCUMS_IP_S_NO_DEVICE, "hold: given IOP times out immediately with 17h");
    check(Timeout(&iops[3]) == RDCUMS_IS_AEP_SUCCESS && ndone == 3 &&
          doneStatus[2] == RDCUMS_IP_S_NO_DEVICE, "hold: waiting IOP times out immediately with 17h");
}

static void HoldInPause(void)
{
    retryPauseHook = NULL;
    HoldNotice(holdRec);
}

static void HoldBeforePush(RDCUMS_IS_IO *Io)
{
    pushHook = NULL;
    HoldNotice(Io->Rec);
}

static void HoldReenter(void)
{
    int before = ndone;

    retryPauseHook = NULL;
    check(Aer(RDCUMS_IS_AEP_4_SECS, NULL, NULL, 0, NULL) == RDCUMS_IS_AEP_SUCCESS &&
          Timeout(&iops[5]) == RDCUMS_IS_AEP_FAILURE, "hold: timer events can re-enter during wait");
    Request(Iop(holdRec, RDCUMS_IP_MEDIA_CHECK, 0, 0, NULL));
    check(ndone == before, "hold: no inline stopped callback");
    RdcuMsIsDpc();
    check(ndone == before + 1 && doneStatus[before] == RDCUMS_IP_S_NO_DEVICE &&
          holdReleases == 0, "hold: new calldown gets 17h before the held AEP returns");
}

static void TestSurpriseRemoval(void)
{
    RDCUMS_IS_REC *rec;
    RDCUMS_IS_IO *io;
    int i;
    unsigned int before;
    RDCUMS_IS_REC *sibling;

    rec = HoldDisk();
    for (i = 0; i < 5; i++) {
        io = Iop(rec, RDCUMS_IP_READ, 0, 1, data);
        io->Iop = &iops[i];
        Request(io);
        if (i < 4) {
            RdcuMsIsDpc();
        }
    }
    check(nreq == 2 && rec->Given != NULL && rec->WaitHead != NULL &&
          rec->WaitTail != NULL && nin == 1,
          "hold: given, waiting and ingress IOPs coexist");
    if (rec->Given == NULL || rec->WaitHead == NULL || rec->WaitTail == NULL) {
        exit(EXIT_FAILURE);
    }
    MakeUnit(&disk2, 0, 0x80, 512, 999);
    disk2.Info.Number = 1;
    Arrive(&disk2);
    Load();
    sibling = RecOf(1);
    Request(Iop(sibling, RDCUMS_IP_MEDIA_CHECK, 0, 0, NULL));
    /* The first waiter is claimed by the drain. Its callback re-enters
       the AER for the two remaining IOPs selected below. */
    rec->Given->Iop = &iops[2];
    rec->WaitTail->Iop = &iops[3];
    doneHook = HoldTimeout;
    before = (unsigned int)rearms;
    HoldNotice(rec);
    check(rec->Draining && !rec->Closed && ndone == 5 && rec->Outstanding == 0 &&
          rec->Given == NULL && rec->WaitHead == NULL && nin == 1 &&
          rearms == before && retryPauseMs == 0 && holdReleases == 1 &&
          holdDrained == 3 && holdOther == 2, "hold: no drives releases immediately after drain");
    CheckTransportPinned(rec, 2, "hold: both unanswered transfers keep their private blocks");
    for (i = 0; i < ndone; i++) {
        int j;

        check(doneStatus[i] == RDCUMS_IP_S_NO_DEVICE, "hold: drain answers 17h");
        for (j = 0; j < i; j++) {
            check(doneIo[j] != doneIo[i], "hold: one callback per IOP");
        }
    }
    CompleteReq(Take(), RDCUMS_S_ERROR, 0, NULL, 0);
    CompleteReq(Take(), RDCUMS_S_ERROR, 0, NULL, 0);
    check(ndone == 5 && rec->InUse == 0 && submits == 2,
          "hold: late errors return blocks only, no IOS callback or retry");
    RdcuMsIsDpc();
    check(ndone == 6 && doneStatus[5] == RDCUMS_IP_S_SUCCESS && !sibling->Draining,
          "hold: another unit's ingress is still served normally");
    RdcuMsIsSide.Left(NULL, &disk2);
    Drop();
    HoldEnd(rec);

    rec = HoldDisk();
    dcbs[0].Drives = (1UL << 4) | (1UL << 5);
    HoldNotice(rec);
    check(retryPauseMs == 0 && volumeQueries[4] == 1 && volumeQueries[5] == 1 &&
          holdChanges == 2 && holdReleases == 1, "hold: all drives free on first query");
    HoldEnd(rec);

    holdRec = HoldDisk();
    dcbs[0].Drives = (1UL << 4) | (1UL << 5);
    busyUntil = 62000UL;
    retryPauseHook = HoldReenter;
    HoldNotice(holdRec);
    check(retryPauseMs == 62000UL && volumeQueries[4] == 63 && volumeQueries[5] == 1 &&
          holdNotes == 1 && holdChanges == 4 && holdReleases == 1 &&
          holdDrained == 0 && holdOther == 1, "hold: busy queries, changed replies, one 60 s note, then release");
    HoldEnd(holdRec);

    rec = HoldDisk();
    pushHook = HoldBeforePush;
    Request(Iop(rec, RDCUMS_IP_MEDIA_CHECK_RESET, 0, 0, NULL));
    check(nin == 1 && ndone == 0, "hold: ingress raced the pending notice");
    rec->Gen++;
    dcbs[0].Sized = 0;
    RdcuMsIsDpc();
    check(ndone == 1 && doneStatus[0] == RDCUMS_IP_S_NO_DEVICE && submits == 0 &&
          !dcbs[0].Sized,
          "hold: IsTake refuses ingress that raced the notice");
    HoldEnd(rec);

    holdRec = HoldDisk();
    holdRec->Served = 0;
    Request(Iop(holdRec, RDCUMS_IP_MEDIA_CHECK, 0, 0, NULL));
    unlockHold = HoldInPause;
    unlocksToHold = 2;
    RdcuMsIsDpc();
    check(ndone == 1 && doneStatus[0] == RDCUMS_IP_S_NO_DEVICE &&
          holdRec->Counts.Errors[RDCUMS_IP_S_NO_MEDIA] == 0,
          "hold: a media answer crossing the notice is normalized to 17h");
    HoldEnd(holdRec);

    holdRec = HoldDisk();
    Request(Iop(holdRec, RDCUMS_IP_WRITE, 0, 1, data));
    RdcuMsIsDpc();
    retryPauseHook = HoldInPause;
    CompleteReq(Take(), RDCUMS_S_ERROR, 0, NULL, 0);
    check(ndone == 1 && doneStatus[0] == RDCUMS_IP_S_NO_DEVICE && retryPauseMs == 100 &&
          submits == 1 && holdRec->InUse == 0 && holdDrained == 1,
          "hold: a paused retry is claimed once and never resubmitted");
    HoldEnd(holdRec);

#if defined(RDCUMS_WD_BOOT)
    rec = LoadBootDisk(1);
    dcbs[0].Drives = 1UL << 4;
    busyUntil = 2000UL;
    bootKeep = 1;
    HoldNotice(rec);
    check(!rec->Draining && driveReads == 0 && retryPauseMs == 0, "hold: kept boot disk is exempt");
    bootKeep = 0;
    DropBootDisk(rec);
#endif
}

static RDCUMS_IS_IO *HoldTimedRead(RDCUMS_IS_REC *rec)
{
    RDCUMS_IS_IO *io = Iop(rec, RDCUMS_IP_READ, 0, 1, data);

    io->Iop = &iops[0];
    Request(io);
    RdcuMsIsDpc();
    return io;
}

static void HoldRunWatchdog(void)
{
    if (holdRec->Draining) {
        watchAtUnlock = NULL;
        FireWatchdog();
    }
}

static void HoldFinishTimed(void)
{
    RDCUMS_REQ *q = holdRequest;

    holdRequest = NULL;
    CompleteReq(q, RDCUMS_S_TIMEOUT, 0, NULL, 0);
}

static void HoldCompleteWhileDraining(void)
{
    if (holdRec->Draining) {
        watchAtUnlock = NULL;
        HoldFinishTimed();
    }
}

static void HoldLateTimed(RDCUMS_IS_IO *Io)
{
    (void)Io;
    if (holdRequest == NULL) {
        check(0, "hold race: expected a pending timed request");
        return;
    }
    check(!holdRequest->Timing.TryDispatch(holdRequest->Timing.Context),
          "hold race: drain winner closes the pending launch");
    HoldFinishTimed();
    check(Timeout(&iops[0]) == RDCUMS_IS_AEP_FAILURE,
          "hold race: timeout AEP cannot reclaim the drained IOP");
}

static void TestTimedSurpriseRemoval(void)
{
    RDCUMS_IS_IO *io;
    RDCUMS_IS_IO *follower;

    holdRec = HoldDisk();
    EnableFakeWatchdog();
    io = HoldTimedRead(holdRec);
    holdRequest = Take();
    if (holdRequest != NULL) {
        /* Let the watchdog run after the mark but before IsDrain starts.
           The IOP is still within budget and would otherwise be rearmed. */
        watchAtUnlock = HoldRunWatchdog;
        HoldNotice(holdRec);
        check(ndone == 1 && doneIo[0] == io && doneStatus[0] == RDCUMS_IP_S_NO_DEVICE &&
              holdDrained == 0 && holdOther == 1 && !holdRec->FenceGen && watchdogDelay == 0,
              "hold race: watchdog claims stopped IOP immediately without fencing");
        HoldFinishTimed();
    }
    check(ndone == 1 && holdRec->InUse == 0, "hold race: watchdog winner gets one callback");
    HoldEnd(holdRec);

    holdRec = HoldDisk();
    EnableFakeWatchdog();
    io = HoldTimedRead(holdRec);
    holdRequest = Take();
    if (holdRequest != NULL) {
        /* Expiry unlinks the IOP before the hold and before publishing
           its callback. The pending notice cannot change that answer. */
        nowMs = 40000UL;
        unlockHold = HoldInPause;
        unlocksToHold = 1;
        FireWatchdog();
        check(ndone == 1 && doneIo[0] == io && doneStatus[0] == RDCUMS_IP_S_TIME_OUT &&
              holdDrained == 0 && holdOther == 0 && holdRec->FenceGen != 0,
              "hold race: a watchdog claim before the mark keeps its deadline result");
        HoldFinishTimed();
    }
    check(ndone == 1 && holdRec->InUse == 0, "hold race: expired IOP cannot be reclaimed");
    HoldEnd(holdRec);

    holdRec = HoldDisk();
    EnableFakeWatchdog();
    io = HoldTimedRead(holdRec);
    holdRequest = Take();
    if (holdRequest != NULL) {
        /* The lower result arrives after the mark but before IsDrain. */
        watchAtUnlock = HoldCompleteWhileDraining;
        HoldNotice(holdRec);
        check(ndone == 1 && doneIo[0] == io && doneStatus[0] == RDCUMS_IP_S_NO_DEVICE &&
              holdDrained == 0 && holdOther == 1 && !holdRec->FenceGen,
              "hold race: completion claims the stopped IOP without recovery");
    }
    check(ndone == 1 && holdRec->InUse == 0, "hold race: completion winner gets one callback");
    HoldEnd(holdRec);

    holdRec = HoldDisk();
    EnableFakeWatchdog();
    workerStalled = 1;
    io = HoldTimedRead(holdRec);
    holdRequest = Take();
    follower = Iop(holdRec, RDCUMS_IP_READ, 1, 1, data);
    follower->Iop = &iops[1];
    Request(follower);
    FireWatchdog();
    check(nin == 0 && nreq == 0 && ndone == 0,
          "hold race: follower is registered but has not submitted");
    if (holdRequest != NULL) {
        doneHook = HoldLateTimed;
        HoldNotice(holdRec);
        check(ndone == 2 && doneIo[0] == io && doneIo[1] == follower &&
              doneStatus[0] == RDCUMS_IP_S_NO_DEVICE && doneStatus[1] == RDCUMS_IP_S_NO_DEVICE &&
              holdDrained == 2 && holdOther == 0 && !holdRec->FenceGen,
              "hold race: drain claims given and registered ingress once each");
        FireWatchdog();
    }
    check(ndone == 2 && holdRec->InUse == 0 && submits == 1 && watchdogDelay == 0,
          "hold race: stale watchdog cannot reclaim drained IOPs");
    if (ndone != 2) {
        RdcuMsIsDpc();
    }
    HoldEnd(holdRec);
}

static void TestIoTrace(void)
{
    RDCU_IOT_ACC a = {0, 0, 0};

    check(IoTrAverage(&a, 10000000UL) == 0, "trace: no phase samples");
    IoTrAdd(&a, 10);
    IoTrAdd(&a, 30);
    check(a.Count == 2 && a.Sum == 40 && IoTrAverage(&a, 10000000UL) == 2,
          "trace: accumulated average in microseconds");
    IoTrAdd(&a, ((RDCU_IOTICK)1 << 32));
    check(a.Count == 3 && a.Sum == ((RDCU_IOTICK)1 << 32) + 40 &&
          a.Max == ((RDCU_IOTICK)1 << 32),
          "trace: sum holds more than 32 bits");
    check(IoTrUs(3579, 3579545UL) == 999 && IoTrUs(3580, 3579545UL) == 1000,
          "trace: PIT frequency and sub-millisecond rounding");
    check(IoTrUs((RDCU_IOTICK)10000000 * 4294 + 9672950, 10000000UL) == 0xFFFFFFFFUL &&
          IoTrUs((RDCU_IOTICK)10000000 * 4296, 10000000UL) == 0xFFFFFFFFUL &&
          IoTrUs(~(RDCU_IOTICK)0, 10000000UL) == 0xFFFFFFFFUL,
          "trace: conversion saturates on long waits");
    check(IoTrBucket(0) == 0 && IoTrBucket(999) == 0 && IoTrBucket(1000) == 1 &&
          IoTrBucket(19999) == 19 && IoTrBucket(20000) == 20 && IoTrBucket(30000000) == 20,
          "trace: one-millisecond histogram buckets and overflow");
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcumsitBody)
{
    TestPure();
    TestIoTrace();
#ifdef RDCU_IOS_PERF
    TestPerfPieces();
#endif
    TestBridge();
    TestBridge95();
    TestArrival();
    TestIo();
    TestLargeWrite();
    TestScatterIo();
    TestCdContinuation();
    TestCdAcknowledgement();
    TestOverlappingCdAcknowledgements();
    TestCdAcknowledgementHeader();
    TestCdHeaderArrivalFailure();
    TestMedium();
    TestSrb();
    TestRemoval();
    TestTimeout();
    TestAcceptedDeadline();
    TestPublishedIngressDeadline();
    TestContinuationWatchdog();
    TestTimedCheckCondition();
    TestTimedOptical();
    TestTimedStartStop();
    TestTimedKeptFlags();
    TestTimedFollowers();
    TestTimedWake();
    TestTimedWakeRegrant();
    TestTimedPinnedAck();
    TestTimedFirstSend();
    TestTimedRetryProof();
    TestCallbackLog();
    TestAsyncDisk();
#ifdef RDCU_IOS_PERF
    TestIdleTurn();
#endif
    TestLargeIos();
    TestShortPooledRead();
    TestDefaultBridgeReserve();
    TestBridgeReserve();
    TestSharedReplayAndRemoval();
    TestBridgeBudget();
    TestAsyncRetryAdmission();
    TestAsyncRetryRefusal();
    TestCalldownGate();
    TestDeferredWake();
    TestCallbackIngress();
    TestInlineCompletion();
    TestDirectIngress();
    TestDeferredBatches();
    TestUnsentAsyncResults();
    TestTimedPortEvent();
    TestIngressTimerLifecycle();
#ifdef RDCU_IOS_PERF
    TestIngressTimerOff();
#endif
#ifdef RDCU_IP_PREAMBLE
    TestPreamble();
    TestInlinePreamble();
#endif
    TestWatchdogSteadyLoad();
    TestWatchdogIdleOverdue();
    TestWatchdogLateDone();
    TestWatchdogEarlierDeadline();
    TestWatchdogLostExpiry();
    TestWatchdogEarliest();
    TestRecovery();
    TestReserve();
    TestWaitingDepartureAndTimeout();
    TestRetryDeparture();
    TestRetryRoute();
    TestRetryKinds();
    TestSurpriseRemoval();
    TestTimedSurpriseRemoval();
#if defined(RDCUMS_WD_BOOT)
    TestBootIdle();
#endif
    printf("rdcumsit: shared IOS expansion %lu bytes\n", (unsigned long)sizeof(RDCUMS_IS_IO));
    printf("rdcumsit: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
