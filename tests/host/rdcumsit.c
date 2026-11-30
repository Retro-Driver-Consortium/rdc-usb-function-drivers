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
#include "rdcumsis.h"
#include "rdcumsib.h"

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
static RDCUCL_STATUS submitAnswer;
static int lockHeld;
static int badLockCalls;                /* a call made with the side's lock held */

void RdcuMsUnitInfo(RDCUMS_UNIT *Unit, RDCUMS_UNIT_INFO *Out)
{
    *Out = Unit->Info;
}

static void (*submitHook)(void);         /* run once inside the next submission */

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
} FAKE_DCB;
static FAKE_DCB dcbs[8];
static int ndcb;
static FAKE_DCB inqDcb;                 /* the fake I/O Supervisor's inquiry DCB */

#define MAX_DONE 64
static unsigned int doneStatus[MAX_DONE];
static RDCUMS_IS_IO *doneIo[MAX_DONE];
static int ndone;
static void (*doneHook)(RDCUMS_IS_IO *Io);

static void FLock(void) { if (lockHeld) { badLockCalls++; } lockHeld = 1; }
/* sweepAtUnlock: the side's DPC run at each release of its lock, as a DPC
   may run as soon as the lock no longer holds the processor at
   DISPATCH_LEVEL (not inside a DPC already) */
static int sweepAtUnlock;
static int inDpc;
static void FUnlock(void)
{
    lockHeld = 0;
    if (sweepAtUnlock && !inDpc) {
        inDpc = 1;
        RdcuMsIsDpc();
        inDpc = 0;
    }
}
static void (*pushHook)(RDCUMS_IS_IO *Io);
static void FPush(RDCUMS_IS_IO *Io)
{
    if (pushHook != NULL) {
        pushHook(Io);
    }
    if (nin < MAX_IO) {
        ingress[nin++] = Io;
    }
}
static RDCUMS_IS_IO *FPop(void)
{
    RDCUMS_IS_IO *io;
    int i;
    if (nin == 0) {
        return NULL;
    }
    io = ingress[0];
    for (i = 1; i < nin; i++) {
        ingress[i - 1] = ingress[i];
    }
    nin--;
    return io;
}
static void FKick(void) { kicks++; }
static long FInc(long *p) { return ++*p; }
static long FDec(long *p) { return --*p; }
static int allocFail;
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
/* uncleared, as pool is */
static void *FAlloc(unsigned long n)
{
    FAKE_HEAD *h;
    if (allocFail || (allocLimit != 0 && n > allocLimit)) {
        return NULL;
    }
    h = (FAKE_HEAD *)malloc(sizeof(FAKE_HEAD) + n);
    if (h == NULL) {
        return NULL;
    }
    h->N = n;
    allocs++;
    memset(h + 1, 0xA5, n);
    return h + 1;
}
static void FFree(void *p)
{
    FAKE_HEAD *h = (FAKE_HEAD *)p - 1;
    allocs--;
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
static void FLog(const char *What, unsigned long A, unsigned long B) { (void)What; (void)A; (void)B; logs++; }
static unsigned long traceA, traceB;
static void FTrace(const char *What, unsigned long A, unsigned long B)
{
    (void)What;
    traceA = A;
    traceB = B;
    traces++;
}

static const RDCUMS_IS_ENV env = {
    FLock, FUnlock, FPush, FPop, FKick, FInc, FDec, FAlloc, FFree, FPause,
    FChild, FUnchild, FCreateDdb, FFillDcb, FSizeDcb, FInsert,
    FBios, FDone, FLog, FTrace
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
    RdcuMsIsInit(&env);
    nreq = 0; submits = 0; submitAnswer = RDCUCL_OK;
    nin = 0; kicks = 0; childFail = 0; childAsks = 0; unchilds = 0; nkid = 0; ddbs = 0; lastDevNode = 0;
    memset(kids, 0, sizeof(kids));
    insertFail = 0; inserts = 0; regMode = REG_REAL_CONFIG; noMoreSeen = 0;
    traces = 0; ddbFail = 0; leaveInside = NULL; leaveInBios = NULL;
    biosMatch = 0; logs = 0; pauses = 0; ndcb = 0; ndone = 0; doneHook = NULL;
    allocLimit = 0;
    allocBase = allocs;
#if defined(RDCUMS_WD_BOOT)
    bootConfig = 0;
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
    r.Count = 12;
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
          allocs == ioBase + 1, "read: the request in the side's block, not the IOP's memory");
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
    CompleteReq(Take(), RDCUMS_S_SUCCESS, 0, NULL, 2048);
    check(ndone == 3 && doneStatus[2] == RDCUMS_IP_S_MEDIA_ERROR, "read: short is a media error");
    check(data[2047] == 0x5A && data[2048] == 0, "read: no more copied in than was transferred");

    io = Iop(rec, RDCUMS_IP_READ, 0, 8, data);
    Request(io);
    RdcuMsIsDpc();
    memset(sense, 0, sizeof(sense));
    sense[0] = 0x70; sense[2] = 3; sense[7] = 10; sense[12] = 0x11;
    CompleteReq(Take(), RDCUMS_S_ERROR, 2, sense, 0);
    check(ndone == 4 && doneStatus[3] == RDCUMS_IP_S_MEDIA_ERROR, "read: failed");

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
          allocs == ioBase + 1, "kept: the IOP answered no device, the block kept, nothing copied");
    if (allocs == ioBase + 1) {
        FFree(q);       /* the kept block, as the session would hold it */
    }
    ndone = 5;

    /* no memory for the block */
    allocFail = 1;
    Request(Iop(rec, RDCUMS_IP_READ, 0, 8, data));
    RdcuMsIsDpc();
    allocFail = 0;
    check(ndone == 6 && doneStatus[5] == RDCUMS_IP_S_MEMORY_ERROR && nreq == 0 && rec->Submitting == 0 &&
          rec->Outstanding == 0, "no block: a memory error, nothing sent");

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
    check(ndone == 2 && doneStatus[1] == RDCUMS_IP_S_MEDIA_ERROR && nreq == 0,
          "scatter read: a short transfer answers once");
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
    check(q != NULL && q->DataLength == 4096 && q->Cdb[8] == 8,
          "scatter write: allocation pressure falls back to one page");
    if (q != NULL) {
        CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, q->DataLength);
    }
    q = Take();
    check(q != NULL && q->Cdb[5] == 72 && q->DataLength == 4096 &&
          (q->Flags & RDCUMS_RQ_CONTINUE_IO) != 0 && memcmp(q->Data, pages[1], 4096) == 0,
          "scatter write: a later allocation retry preserves position, data and continuation priority");
    if (q != NULL) {
        CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, q->DataLength);
    }
    q = Take();
    check(q != NULL && q->Cdb[5] == 80 && q->DataLength == 4096 &&
          memcmp(q->Data, pages[2], 4096) == 0, "scatter write: final page follows both retries");
    if (q != NULL) {
        CompleteReq(q, RDCUMS_S_SUCCESS, 0, NULL, q->DataLength);
    }
    allocLimit = 0;
    check(ndone == 3 && doneStatus[2] == RDCUMS_IP_S_SUCCESS,
          "scatter write: fallback completes the original IOP once");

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
              rec->Transport == 1 && RdcuMsIsBootIdle(rec) == 0 && allocs == before + 1,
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
              nreq == 0 && rec->Given == NULL && io->Blk == NULL,
              "srb: refusal on the no-wait path still fails the IOP");
        check(allocs == ioBase, "srb: refusal on the no-wait path releases its block");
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
    late = Iop(rec, RDCUMS_IP_READ, 0, 1, data);
    Request(late);
    check(ndone == 2 && doneStatus[1] == RDCUMS_IP_S_NO_DEVICE && doneIo[1] == late,
          "removal: a request after the close answered at once");
    RdcuMsIsDpc();
    check(ndone == 3 && doneStatus[2] == RDCUMS_IP_S_NO_DEVICE && submits == 1,
          "removal: the queued one answered by the DPC, nothing to the core");
    /* the I/O Supervisor ends the DCB and the child goes while the core
       still holds the request: the record goes, the block stays the core's */
    EndKid(0, 1, 1);
    RdcuMsIsDpc();
    check(RdcuMsIsRecords() == 0 && nreq == 1 && allocs == allocBase + 1,
          "removal: the record freed with every IOP answered; the request's block still the core's");
    CompleteReq(Take(), RDCUMS_S_NO_DEVICE, 0, NULL, 0);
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
    Drop();
    check(RdcuMsIsRecords() == 1 && rec->State == RDCUMS_IS_ST_KEPT, "kept: closed");
    ndone = 0;
    Request(Iop(rec, RDCUMS_IP_READ, 0, 1, data));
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

static unsigned int hookTimeout;
static void HookTimeout(void)
{
    hookTimeout = Timeout(&iops[3]);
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
    check(Timeout(&iops[0]) == RDCUMS_IS_AEP_SUCCESS && ndone == 1 && doneIo[0] == a &&
          doneStatus[0] == RDCUMS_IP_S_TIME_OUT && rec->Outstanding == 0 && rec->Given == NULL,
          "timeout: the core's IOP answered IORS_TIME_OUT, the event answered success");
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
    check(Timeout(&iops[1]) == RDCUMS_IS_AEP_SUCCESS && ndone == 2 && doneStatus[1] == RDCUMS_IP_S_TIME_OUT,
          "timeout: a second IOP answered");
    q = Take();
    CompleteReq(q, RDCUMS_S_KEPT, 0, NULL, 4096);
    check(ndone == 2 && RdcuMsIsKept() == kept0 + 1 && allocs == ioBase + 1,
          "timeout: the core's kept answer after it keeps the block, answers nothing");
    if (allocs == ioBase + 1) {
        FFree(q);       /* the kept block, as the session would hold it */
    }

    /* a read of several pieces: its later piece in the core answered */
    c = Iop(rec, RDCUMS_IP_READ, 0, 300, data);
    c->Iop = &iops[2];
    Request(c);
    RdcuMsIsDpc();
    CompleteReq(Take(), RDCUMS_S_SUCCESS, 0, NULL, 0x10000);
    check(nreq == 1 && rec->Given == c && ndone == 2, "timeout: the second piece given again");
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
    EndKid(0, 1, 1);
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
    (void)Rec;
    return 0;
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
            check(Timeout(io->Iop) == RDCUMS_IS_AEP_SUCCESS, "boot drain: orphan before kept completion");
        }
        answered = ndone;
        req = Take();
        CompleteReq(req, RDCUMS_S_KEPT | RDCUMS_S_SENSE_VALID, 0, NULL, 0);
        check(rec->Kept && rec->Transport == 0 && rec->Outstanding == 0 &&
              RdcuMsIsBootIdle(rec) == -1 && allocs == before + 1,
              "boot drain: tagged KEPT prevents proof of drain and retains only the transport block");
        check(orphan ? ndone == answered : ndone == answered + 1 &&
              doneStatus[answered] == RDCUMS_IP_S_NO_DEVICE,
              "boot drain: tagged KEPT answers only an IOP that was still attached");
        if (allocs == before + 1) {
            FFree(req);
        }
        DropBootDisk(rec);
    }
}
#endif

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcumsitBody)
{
    TestPure();
    TestBridge();
    TestBridge95();
    TestArrival();
    TestIo();
    TestLargeWrite();
    TestScatterIo();
    TestCdContinuation();
    TestMedium();
    TestSrb();
    TestRemoval();
    TestTimeout();
#if defined(RDCUMS_WD_BOOT)
    TestBootIdle();
#endif
    printf("rdcumsit: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
