/*
 * rdcuhcst.c - host test of the HID class stand-in's own part
 * (src/basic/standin/hidclass/rdcuhcsp.c; design record 0023, section 9,
 * step 2), linked with the HID core's three files, on a fake of what the
 * WDM file gives (RDCUHC_SYS), a fake minidriver with no USB below it, a
 * fake upper side and the contract's services (rdcuclsv.h). It checks, as
 * record 0023, section 5, step 2, lists:
 *
 *   - a revision refused, nothing kept; a driver object registered twice,
 *     none, and one past the table refused; the entries kept and each
 *     called where it belongs;
 *   - the minidriver's start before the start's three requests, in their
 *     order; their answers short, too long and refused each failing the
 *     start; a report descriptor longer than the report half's limit not
 *     asked for, one at it read;
 *   - one read in flight, the next sent by the pump and never from a
 *     completion; a thousand reads ended inside the call that sends them
 *     with the stack depth bounded and the runs bounded;
 *   - a stop and a removal between a completion and the next send, a
 *     removal with a read in flight, its cancel ending it at once or
 *     later, the minidriver's removal entry only after the read ended and
 *     after the keys were let go;
 *   - a polled device's reads at the period; a failed read sent again after
 *     the pause; a device not connected read no more;
 *   - the lights sent and refused, the reads going on; a mode read and
 *     written and refused; a mode's request cancelled by a stop;
 *   - two keyboards and the repeat, the typematic and the lights given to
 *     both; a game pad's collection dropped beside a keyboard's; a game pad
 *     alone started with nothing read;
 *   - no call of the minidriver, the upper side or the report half made
 *     with the stand-in's lock held, and neither lock taken inside the
 *     other; every allocation given back, an allocation failure at each
 *     place leaking nothing.
 *
 * A host test's code: it uses the C library and runs on one thread; what
 * would run beside a call (a completion on another processor) is run by
 * the fake inside the call that would wait for it. Its descriptors are
 * written here from HID 1.11 (6.2.2, appendix B) and the HID Usage Tables;
 * the keyboard, mouse and touch screen are tests/host/rdcuhdth.c's.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rdcuhcsp.h"
#include "rdcuclut.h"

static int Checks;
static int Fails;

static void Check(int Ok, const char *What, int Line)
{
    Checks++;
    if (!Ok) {
        Fails++;
        printf("FAIL line %d: %s\n", Line, What);
    }
}
#define EQ(g, w, what) Check((long)(g) == (long)(w), (what), __LINE__)
#define CHECK(c, what) Check((c) ? 1 : 0, (what), __LINE__)
/* a rule held on every call: only a break of it is counted */
#define MUST(c, what) do { if (!(c)) Check(0, (what), __LINE__); } while (0)

/* ---- the contract's services ---- */

static ULONG Now = 1000;
static int Allocs, Frees, FailAt;
static int SpHeld;              /* the stand-in's lock */
static int RpHeld;              /* a report half's lock */
static int Logs;
static int CaptureLog;
static char LogText[4 * RDCUCL_UT_LINE];

PVOID RdcuClMemAlloc(ULONG size)
{
    void *p;

    if (FailAt != 0 && --FailAt == 0) {
        return NULL;
    }
    p = calloc(1, size);
    if (p != NULL) {
        Allocs++;
    }
    return p;
}

void RdcuClMemFree(PVOID p)
{
    if (p != NULL) {
        Frees++;
    }
    free(p);
}

RDCUCL_TOKEN RdcuClLock(RDCUCL_HOST *host)
{
    (void)host;
    MUST(!RpHeld && !SpHeld, "a report half's lock: not held twice, not inside the stand-in's");
    RpHeld = 1;
    return (RDCUCL_TOKEN)&RpHeld;
}

void RdcuClUnlock(RDCUCL_HOST *host, RDCUCL_TOKEN token)
{
    (void)host;
    MUST(RpHeld && token == (RDCUCL_TOKEN)&RpHeld, "a report half's unlock: held, its token");
    RpHeld = 0;
}

ULONG RdcuClClockMs(void)
{
    return Now;
}

static int NotOurs;             /* a service or lower-edge call no report half makes */

void RdcuClStall(ULONG us)
{
    (void)us;
    NotOurs++;
}

ULONG RdcuClSleep(RDCUCL_HOST *host, ULONG ms)
{
    (void)host;
    (void)ms;
    NotOurs++;
    return RDCUCL_WAIT_ELAPSED;
}

void RdcuClWakeWork(RDCUCL_HOST *host)
{
    (void)host;
    NotOurs++;
}

RDCUCL_STATUS RdcuClConfigGet(RDCUCL_HOST *host, ULONG setting, ULONG *value)
{
    (void)host;
    MUST(!SpHeld, "a setting: the stand-in's lock not held");
    if (setting == 1) {
        *value = 900;
        return RDCUCL_OK;
    }
    if (setting == 0) {
        *value = 0;
        return RDCUCL_OK;
    }
    return RDCUCL_E_PARAM;
}

BOOLEAN RdcuClLogLine(const char *text)
{
    if (CaptureLog) {
        size_t used = strlen(LogText);
        size_t len = strlen(text);

        if (used + len + 1 < sizeof(LogText)) {
            memcpy(LogText + used, text, len);
            LogText[used + len] = '\n';
            LogText[used + len + 1] = 0;
        } else {
            MUST(0, "room for every captured line");
        }
    }
    Logs++;
    return TRUE;
}

RDCUCL_STATUS RdcuClDevInfo(RDCUCL_DEV *dev, RDCUCL_DEV_INFO *info)
{
    (void)dev;
    (void)info;
    NotOurs++;
    return RDCUCL_E_PARAM;
}

RDCUCL_STATUS RdcuClDevControl(RDCUCL_DEV *dev, const UCHAR *setup, PVOID buffer, ULONG length, ULONG timeout_ms,
                               ULONG *bytes)
{
    (void)dev;
    (void)setup;
    (void)buffer;
    (void)length;
    (void)timeout_ms;
    (void)bytes;
    NotOurs++;
    return RDCUCL_E_PARAM;
}

RDCUCL_STATUS RdcuClDevQuery(RDCUCL_DEV *dev, ULONG name, ULONG *value)
{
    (void)dev;
    (void)name;
    (void)value;
    NotOurs++;
    return RDCUCL_E_PARAM;
}

RDCUCL_STATUS RdcuClPipeOpen(RDCUCL_DEV *dev, const UCHAR *endpoint, const RDCUCL_PIPE_CAPS *caps, RDCUCL_PIPE **pipe)
{
    (void)dev;
    (void)endpoint;
    (void)caps;
    (void)pipe;
    NotOurs++;
    return RDCUCL_E_PARAM;
}

RDCUCL_STATUS RdcuClPipeClose(RDCUCL_PIPE *pipe)
{
    (void)pipe;
    NotOurs++;
    return RDCUCL_E_PARAM;
}

RDCUCL_STATUS RdcuClPipeReset(RDCUCL_PIPE *pipe)
{
    (void)pipe;
    NotOurs++;
    return RDCUCL_E_PARAM;
}

RDCUCL_STATUS RdcuClXferSubmit(RDCUCL_XFER *xfer)
{
    (void)xfer;
    NotOurs++;
    return RDCUCL_E_PARAM;
}

/* ---- the fake minidriver and its devices ---- */

#define MAXLOG  64

typedef struct FDevS {
    int         Id;
    RDCUHC_DEV *Dev;
    /* the answers */
    LONG        MiniSt[5];              /* by RDCUHC_MO_* */
    LONG        DescSt, AttrSt, RepSt;
    ULONG       DescGot, AttrGot, RepGot;   /* 0: the whole */
    ULONG       RLen;                   /* wReportLength given */
    const UCHAR *Desc;
    ULONG       DescLen;
    USHORT      Vid, Pid;
    LONG        WriteSt;
    LONG        GetSt, SetSt;
    UCHAR       GetData[8];
    ULONG       GetGot;
    int         FeaturePend;            /* a feature request left with the minidriver */
    /* reads */
    int         Inline;                 /* reads to end inside their send */
    UCHAR       Rep[16];                /* the report each gives */
    ULONG       RepN;
    int         Toggle;                 /* alternate Rep and an empty report */
    RDCUHC_REQ *Pending;                /* the read with the minidriver */
    RDCUHC_REQ *FeatPending;
    int         CancelLate;             /* a cancel ends the read only at the next wait */
    int         LateData;               /* and ends it with its report, not cancelled */
    int         GoneAt;                 /* the read of this count ends not connected inside its send */
    int         TimerInWait;            /* the timer runs while the stop waits */
    int         HoldDesc;               /* the HID descriptor's request kept, a cancel ignored, ended
                                           only while a stop waits */
    RDCUHC_REQ *Held;
    ULONG       LedsInWrite;            /* lights set by the upper side while a write is with the minidriver */
    int         FlushedAtRemove;        /* flushed when the minidriver's removal entry ran */
    int         DrainTold;              /* the stop told the last reference went, not yet woken */
    int         Reads, MaxInFlight, InFlight;
    /* what was asked */
    ULONG       Ops[MAXLOG];
    int         NOps;
    ULONG       Minis[MAXLOG];
    int         NMinis;
    int         Writes;
    UCHAR       WriteId;
    UCHAR       WriteData[8];
    ULONG       WriteLen;
    int         Cancels;
    int         Flushed;
    int         WakeAsked;
    ULONG       WakeDue;
    int         Sig[2];
    int         TimerAsked;
    ULONG       TimerDue;
    /* the upper side's */
    int         Arrived, Left;
    RDCUHID_INFO Took[2];
    ULONG       NTook;
    int         Up;                     /* the handle given */
    int         Present;                /* between Arrive and Leave */
    int         LeftAfterBreak;         /* a key let go before the upper side was told */
    int         RemoveAfterLeave;
} FDEV;

static RDCUHC Hc;
static int DriverObj, DriverObj2;
static int EnIoctl, EnPnp, EnPower, EnAdd;
static const void *Entries[RDCUHC_ENTRIES] = { &EnIoctl, &EnPnp, &EnPower, &EnAdd };
static int InDone;              /* inside a completion */
static int SendsInDone;         /* a send made from a completion */
static int Depth, MaxDepth;     /* nesting of the sends */
static int HeldCalls;           /* a call made with the stand-in's lock held */
static int ForeverWaits;

/* the events given upward */
static struct {
    FDEV *Dev;
    USB_KEY_EVENT Key;
} Keys[2048];
static int NKeys;
static int NPtr;
static USB_MOUSE_EVENT LastPtr;

static FDEV *Of(void *DevSys)
{
    return (FDEV *)DevSys;
}

static RDCUCL_TOKEN SLock(void *Ctx)
{
    MUST(Ctx == &Hc, "the lock: the stand-in's context");
    MUST(!SpHeld && !RpHeld, "the stand-in's lock: not held twice, not inside a report half's");
    SpHeld = 1;
    return (RDCUCL_TOKEN)&SpHeld;
}

static void SUnlock(void *Ctx, RDCUCL_TOKEN Token)
{
    (void)Ctx;
    MUST(SpHeld && Token == (RDCUCL_TOKEN)&SpHeld, "the stand-in's unlock: held, its token");
    SpHeld = 0;
}

/* A completion; the stop's drain told inside it is told only once its work has ended */
static void Done(RDCUHC_REQ *Req, LONG St, ULONG Info)
{
    FDEV *d = Of(RdcuHcSysOf(Req->Dev));

    InDone++;
    RdcuHcDone(Req, St, Info);
    InDone--;
    d->DrainTold = 0;
}

static LONG SMini(void *DevSys, const void *Entry, ULONG Op)
{
    FDEV *d = Of(DevSys);

    if (SpHeld || RpHeld) {
        HeldCalls++;
    }
    MUST(Entry == (Op == RDCUHC_MO_ADD ? &EnAdd : &EnPnp), "the minidriver's entry kept for that request");
    if (d->NMinis < MAXLOG) {
        d->Minis[d->NMinis++] = Op;
    }
    if (Op == RDCUHC_MO_REMOVE) {
        d->RemoveAfterLeave = d->Left;
        d->FlushedAtRemove = d->Flushed;
    }
    return d->MiniSt[Op];
}

static void ReadEnd(FDEV *d, RDCUHC_REQ *r)
{
    ULONG n = d->RepN;

    if (d->Toggle && (d->Reads & 1) == 0) {
        memset(r->Buf, 0, r->Len);
    } else {
        memcpy(r->Buf, d->Rep, n);
    }
    d->InFlight--;
    Done(r, RDCUHC_S_OK, n);
}

static void SSend(void *DevSys, const void *Entry, RDCUHC_REQ *Req)
{
    FDEV *d = Of(DevSys);
    ULONG n;

    if (SpHeld || RpHeld) {
        HeldCalls++;
    }
    if (InDone) {
        SendsInDone++;
    }
    MUST(Entry == &EnIoctl, "a request: to the kept internal device control entry");
    if (Req == NULL || Req->Buf == NULL) {
        CHECK(0, "a request with no buffer sent");
        return;
    }
    Depth++;
    if (Depth > MaxDepth) {
        MaxDepth = Depth;
    }
    if (d->NOps < MAXLOG) {
        d->Ops[d->NOps++] = Req->Op;
    }
    switch (Req->Op) {
    case RDCUHC_RQ_DEVICE_DESC:
        if (d->HoldDesc) {
            d->Held = Req;
            break;
        }
        n = d->DescGot ? d->DescGot : RDCUHC_HIDDESC_LEN;
        memset(Req->Buf, 0, Req->Len);
        if (Req->Len >= 9) {
            Req->Buf[0] = 9;
            Req->Buf[1] = 0x21;
            Req->Buf[4] = 0;
            Req->Buf[5] = 1;
            Req->Buf[6] = 0x22;
            Req->Buf[7] = (UCHAR)(d->RLen & 0xFF);
            Req->Buf[8] = (UCHAR)(d->RLen >> 8);
        }
        Done(Req, d->DescSt, n);
        break;
    case RDCUHC_RQ_ATTRIBUTES:
        n = d->AttrGot ? d->AttrGot : RDCUHC_ATTR_LEN;
        memset(Req->Buf, 0, Req->Len);
        Req->Buf[0] = 32;
        Req->Buf[4] = (UCHAR)d->Vid;
        Req->Buf[5] = (UCHAR)(d->Vid >> 8);
        Req->Buf[6] = (UCHAR)d->Pid;
        Req->Buf[7] = (UCHAR)(d->Pid >> 8);
        Done(Req, d->AttrSt, n);
        break;
    case RDCUHC_RQ_REPORT_DESC:
        MUST(Req->Len == d->RLen, "the report descriptor: asked at wReportLength");
        n = d->RepGot ? d->RepGot : d->DescLen;
        memset(Req->Buf, 0, Req->Len);
        memcpy(Req->Buf, d->Desc, d->DescLen < Req->Len ? d->DescLen : Req->Len);
        Done(Req, d->RepSt, n);
        break;
    case RDCUHC_RQ_READ:
        d->Reads++;
        d->InFlight++;
        if (d->InFlight > d->MaxInFlight) {
            d->MaxInFlight = d->InFlight;
        }
        if (d->GoneAt != 0 && d->Reads == d->GoneAt) {
            d->InFlight--;
            Done(Req, RDCUHC_E_NOT_CONNECTED, 0);
        } else if (d->Inline > 0) {
            d->Inline--;
            ReadEnd(d, Req);
        } else {
            d->Pending = Req;
        }
        break;
    case RDCUHC_RQ_WRITE:
        if (d->LedsInWrite != 0) {
            n = d->LedsInWrite;
            d->LedsInWrite = 0;
            RdcuHcSetLeds(&Hc, n);
        }
        d->Writes++;
        d->WriteId = Req->Id;
        d->WriteLen = Req->Len;
        memcpy(d->WriteData, Req->Buf, Req->Len < 8 ? Req->Len : 8);
        Done(Req, d->WriteSt, RDCUHC_OK(d->WriteSt) ? Req->Len : 0);
        break;
    case RDCUHC_RQ_GET_FEATURE:
        if (d->FeaturePend) {
            d->FeatPending = Req;
            break;
        }
        memcpy(Req->Buf, d->GetData, d->GetGot < Req->Len ? d->GetGot : Req->Len);
        Done(Req, d->GetSt, RDCUHC_OK(d->GetSt) ? d->GetGot : 0);
        break;
    case RDCUHC_RQ_SET_FEATURE:
        if (d->FeaturePend) {
            d->FeatPending = Req;
            break;
        }
        d->WriteId = Req->Id;
        d->WriteLen = Req->Len;
        memcpy(d->WriteData, Req->Buf, Req->Len < 8 ? Req->Len : 8);
        Done(Req, d->SetSt, RDCUHC_OK(d->SetSt) ? Req->Len : 0);
        break;
    default:
        CHECK(0, "a request of no known kind");
        Done(Req, RDCUHC_E_NOT_SUPPORTED, 0);
        break;
    }
    Depth--;
}

static void SCancel(void *DevSys, RDCUHC_REQ *Req)
{
    FDEV *d = Of(DevSys);

    if (SpHeld || RpHeld) {
        HeldCalls++;
    }
    d->Cancels++;
    if (Req == d->Pending && !d->CancelLate) {
        d->Pending = NULL;
        d->InFlight--;
        Done(Req, RDCUHC_E_CANCELLED, 0);
    } else if (Req == d->FeatPending) {
        d->FeatPending = NULL;
        Done(Req, RDCUHC_E_CANCELLED, 0);
    }
}

static void SWake(void *DevSys, ULONG Ms)
{
    FDEV *d = Of(DevSys);

    if (!d->WakeAsked || (LONG)(Now + Ms - d->WakeDue) < 0) {
        d->WakeDue = Now + Ms;
    }
    d->WakeAsked = 1;
}

static void SFlush(void *DevSys)
{
    FDEV *d = Of(DevSys);

    if (SpHeld || RpHeld) {
        HeldCalls++;
    }
    d->Flushed = 1;
    d->WakeAsked = 0;
    d->TimerAsked = 0;
}

static void SSignal(void *DevSys, ULONG Which)
{
    Of(DevSys)->Sig[Which] = 1;
    if (Which == RDCUHC_EV_DRAIN && InDone) {
        Of(DevSys)->DrainTold = 1;
    }
}

/* What runs beside the wait: a read whose cancel ends late ends now */
static ULONG SWait(void *DevSys, ULONG Which, ULONG Ms)
{
    FDEV *d = Of(DevSys);
    RDCUHC_REQ *r;

    if (SpHeld || RpHeld) {
        HeldCalls++;
    }
    if (d->Held != NULL && Which == RDCUHC_EV_DRAIN) {
        /* the start's request left behind ends beside the stop */
        r = d->Held;
        d->Held = NULL;
        Done(r, RDCUHC_E_CANCELLED, 0);
    }
    if (d->TimerInWait && Which == RDCUHC_EV_DRAIN) {
        /* the report half's timer, due, run beside the stop */
        d->TimerInWait = 0;
        Now += 1000;
        RdcuHcTimer(d->Dev);
    }
    if (!d->Sig[Which] && d->CancelLate && d->Pending != NULL) {
        r = d->Pending;
        d->Pending = NULL;
        if (d->LateData) {
            ReadEnd(d, r);
        } else {
            d->InFlight--;
            Done(r, RDCUHC_E_CANCELLED, 0);
        }
    }
    if (d->Sig[Which]) {
        d->Sig[Which] = 0;
        return RDCUHC_W_SIGNALLED;
    }
    if (Ms == RDCUHC_WAIT_FOREVER) {
        if (++ForeverWaits > 50) {
            CHECK(0, "a wait with nothing to end it");
            printf("rdcuhcst: %d checks, %d failures\n", Checks, Fails);
            exit(1);
        }
        return RDCUHC_W_SIGNALLED;
    }
    Now += Ms;
    return RDCUHC_W_TIMED_OUT;
}

static const RDCUHC_SYS Sys = { SLock, SUnlock, SMini, SSend, SCancel, SWake, SFlush, SSignal, SWait };

void RdcuClTimerAt(RDCUCL_HOST *host, ULONG ms)
{
    FDEV *d = Of(RdcuHcSysOf(host));

    if (!d->TimerAsked || (LONG)(Now + ms - d->TimerDue) < 0) {
        d->TimerDue = Now + ms;
    }
    d->TimerAsked = 1;
}

/* ---- the fake upper side ---- */

static void *UArrive(void *Ctx, RDCUHC_DEV *Dev, const RDCUHID_INFO *Took, ULONG NTook)
{
    FDEV *d = Of(RdcuHcSysOf(Dev));

    MUST(Ctx == &Hc, "arrive: the upper side's context");
    if (SpHeld || RpHeld) {
        HeldCalls++;
    }
    d->Arrived++;
    d->Present = 1;
    d->NTook = NTook;
    memcpy(d->Took, Took, NTook * sizeof(RDCUHID_INFO));
    return &d->Up;
}

static void ULeave(void *Ctx, void *Up)
{
    FDEV *d = (FDEV *)((char *)Up - offsetof(FDEV, Up));

    (void)Ctx;
    if (SpHeld || RpHeld) {
        HeldCalls++;
    }
    d->Left++;
    d->Present = 0;
}

static void UKeys(void *Ctx, void *Up, const USB_KEY_EVENT *Events, ULONG Count)
{
    FDEV *d = (FDEV *)((char *)Up - offsetof(FDEV, Up));
    ULONG i;

    (void)Ctx;
    if (SpHeld || RpHeld) {
        HeldCalls++;
    }
    MUST(d->Present, "keys: only between the upper side's arrive and leave");
    MUST(!d->DrainTold, "keys: a stop not told the device drained before a completion's work has ended");
    for (i = 0; i < Count && NKeys < 2048; i++) {
        Keys[NKeys].Dev = d;
        Keys[NKeys].Key = Events[i];
        NKeys++;
    }
}

static void UPointer(void *Ctx, void *Up, const USB_MOUSE_EVENT *Event)
{
    (void)Ctx;
    (void)Up;
    if (SpHeld || RpHeld) {
        HeldCalls++;
    }
    NPtr++;
    LastPtr = *Event;
}

static const RDCUHC_UP UpSide = { UArrive, ULeave, UKeys, UPointer };

/* ---- helpers ---- */

static int HasKey(FDEV *d, USHORT Usage, USHORT Flags)
{
    int i;

    for (i = 0; i < NKeys; i++) {
        if ((d == NULL || Keys[i].Dev == d) && Keys[i].Key.Usage == Usage && Keys[i].Key.Flags == Flags) {
            return 1;
        }
    }
    return 0;
}

static int KeyAt(FDEV *d, USHORT Usage, USHORT Flags)
{
    int i;

    for (i = 0; i < NKeys; i++) {
        if (Keys[i].Dev == d && Keys[i].Key.Usage == Usage && Keys[i].Key.Flags == Flags) {
            return i;
        }
    }
    return -1;
}

/* Runs each device's work entry while one is due, up to Max runs */
static int Settle(FDEV *d, int Max)
{
    int runs = 0;

    while (d->WakeAsked && (LONG)(Now - d->WakeDue) >= 0 && runs < Max) {
        d->WakeAsked = 0;
        RdcuHcWork(d->Dev);
        runs++;
    }
    return runs;
}

static RDCUHC_MINI *Mini, *MiniPolled;

static void Fresh(ULONG PollMs)
{
    LONG st;

    memset(&Hc, 0, sizeof(Hc));
    RdcuHcInit(&Hc, &Sys, &Hc, &UpSide, &Hc, PollMs);
    st = RdcuHcRegister(&Hc, RDCUHC_REVISION, &DriverObj, Entries, 16, FALSE, &Mini);
    MUST(st == RDCUHC_S_OK, "the minidriver registered");
    st = RdcuHcRegister(&Hc, RDCUHC_REVISION, &DriverObj2, Entries, 16, TRUE, &MiniPolled);
    MUST(st == RDCUHC_S_OK, "the polled minidriver registered");
    NKeys = 0;
    NPtr = 0;
    ForeverWaits = 0;
}

static void FInit(FDEV *d, int Id, const UCHAR *Desc, ULONG Len)
{
    memset(d, 0, sizeof(*d));
    d->Id = Id;
    d->Desc = Desc;
    d->DescLen = Len;
    d->RLen = Len;
    d->Vid = 0x1234;
    d->Pid = (USHORT)(0x5600 + Id);
}

static LONG AddStart(FDEV *d, RDCUHC_MINI *M)
{
    LONG st = RdcuHcAdd(M, d, &d->Dev);

    if (!RDCUHC_OK(st)) {
        return st;
    }
    return RdcuHcStart(d->Dev);
}

/* ---- descriptors ---- */

#define KBD(id) \
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, id, \
    0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02, \
    0x95, 0x01, 0x75, 0x08, 0x81, 0x01, \
    0x95, 0x05, 0x75, 0x01, 0x05, 0x08, 0x19, 0x01, 0x29, 0x05, 0x91, 0x02, \
    0x95, 0x01, 0x75, 0x03, 0x91, 0x01, \
    0x95, 0x06, 0x75, 0x08, 0x15, 0x00, 0x25, 0x65, 0x05, 0x07, 0x19, 0x00, 0x29, 0x65, 0x81, 0x00, \
    0xC0
#define KBD0 \
    0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, \
    0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02, \
    0x95, 0x01, 0x75, 0x08, 0x81, 0x01, \
    0x95, 0x05, 0x75, 0x01, 0x05, 0x08, 0x19, 0x01, 0x29, 0x05, 0x91, 0x02, \
    0x95, 0x01, 0x75, 0x03, 0x91, 0x01, \
    0x95, 0x06, 0x75, 0x08, 0x15, 0x00, 0x25, 0x65, 0x05, 0x07, 0x19, 0x00, 0x29, 0x65, 0x81, 0x00, \
    0xC0
#define MOUSE0 \
    0x05, 0x01, 0x09, 0x02, 0xA1, 0x01, 0x09, 0x01, 0xA1, 0x00, \
    0x05, 0x09, 0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x95, 0x03, 0x75, 0x01, 0x81, 0x02, \
    0x95, 0x01, 0x75, 0x05, 0x81, 0x01, \
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x15, 0x81, 0x25, 0x7F, 0x75, 0x08, 0x95, 0x02, 0x81, 0x06, \
    0xC0, 0xC0
/* A game pad (Generic Desktop, Game Pad): eight buttons of one bit, a collection the core does
   not take */
#define PAD(id) \
    0x05, 0x01, 0x09, 0x05, 0xA1, 0x01, 0x85, id, \
    0x05, 0x09, 0x19, 0x01, 0x29, 0x08, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02, \
    0xC0

static const UCHAR DescKbd0[] = { KBD0 };
static const UCHAR DescMouse0[] = { MOUSE0 };
static const UCHAR DescKbdPad[] = { KBD(1), PAD(2) };
static const UCHAR DescPad[] = { PAD(1) };

/* A multi-touch screen, report 1, with a Device Configuration collection, feature report 3:
   Device Mode and Device Identifier (tests/host/rdcuhdth.c's DescMt) */
#define FINGER \
    0x09, 0x22, 0xA1, 0x02, \
    0x09, 0x42, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02, \
    0x09, 0x47, 0x81, 0x02, 0x95, 0x06, 0x81, 0x03, \
    0x09, 0x51, 0x25, 0x0F, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02, \
    0x05, 0x01, 0x26, 0xFF, 0x0F, 0x75, 0x10, 0x09, 0x30, 0x81, 0x02, 0x09, 0x31, 0x81, 0x02, \
    0x05, 0x0D, 0xC0
static const UCHAR DescMt[] = {
    0x05, 0x0D, 0x09, 0x04, 0xA1, 0x01, 0x85, 0x01,
    FINGER, FINGER,
    0x09, 0x54, 0x15, 0x00, 0x25, 0x0A, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02,
    0xC0,
    0x05, 0x0D, 0x09, 0x0E, 0xA1, 0x01, 0x85, 0x03, 0x09, 0x23, 0xA1, 0x02,
    0x09, 0x52, 0x09, 0x53, 0x15, 0x00, 0x25, 0x0A, 0x75, 0x08, 0x95, 0x02, 0xB1, 0x02,
    0xC0, 0xC0
};

/* A descriptor of 4,096 or 4,097 bytes: the keyboard, then a vendor collection of padding */
static UCHAR Big[4097];

static ULONG MakeBig(ULONG Len)
{
    ULONG i = 0, n;

    memcpy(Big, DescKbd0, sizeof(DescKbd0));
    i = sizeof(DescKbd0);
    /* a vendor collection: Usage Page (vendor 0xFF00), Usage 1, Collection, then Usage 1 items,
       End Collection */
    Big[i++] = 0x06;
    Big[i++] = 0x00;
    Big[i++] = 0xFF;
    Big[i++] = 0x09;
    Big[i++] = 0x01;
    Big[i++] = 0xA1;
    Big[i++] = 0x01;
    n = Len - 1;
    while (i + 2 <= n) {
        Big[i++] = 0x09;
        Big[i++] = 0x01;
    }
    while (i < n) {
        Big[i++] = 0x00;
    }
    Big[i++] = 0xC0;
    return i;
}

/* a keyboard's unnumbered report: the A key down */
static void KeyA(FDEV *d)
{
    memset(d->Rep, 0, sizeof(d->Rep));
    d->Rep[2] = 0x04;
    d->RepN = 8;
}

static void Finish(FDEV *d)
{
    if (d->Dev != NULL) {
        RdcuHcRemove(d->Dev);
        d->Dev = NULL;
    }
}

/* ---- the tests ---- */

static void TestRegister(void)
{
    RDCUHC_MINI *m = (RDCUHC_MINI *)&m;
    static int objs[RDCUHC_MAX_MINI];
    LONG st;
    int i;

    memset(&Hc, 0, sizeof(Hc));
    RdcuHcInit(&Hc, &Sys, &Hc, &UpSide, &Hc, 0);
    EQ(Hc.PollMs, RDCUHC_POLL_DEFAULT, "a period of 0: the default");
    st = RdcuHcRegister(&Hc, 2, &objs[0], Entries, 16, FALSE, &m);
    CHECK(st == RDCUHC_E_REVISION && m == NULL && Hc.NMini == 0, "revision 2: refused, nothing kept");
    st = RdcuHcRegister(&Hc, 0, &objs[0], Entries, 16, FALSE, &m);
    CHECK(st == RDCUHC_E_REVISION && Hc.NMini == 0, "revision 0: refused");
    st = RdcuHcRegister(&Hc, RDCUHC_REVISION, NULL, Entries, 16, FALSE, &m);
    CHECK(st == RDCUHC_E_PARAM && Hc.NMini == 0, "no driver object: refused");
    st = RdcuHcRegister(&Hc, RDCUHC_REVISION, &objs[0], Entries, 24, TRUE, &m);
    CHECK(st == RDCUHC_S_OK && m != NULL && m->ExtSize == 24 && m->Polled, "revision 1: kept with its size and polling");
    CHECK(m != NULL && RdcuHcEntry(m, RDCUHC_EN_IOCTL) == &EnIoctl && RdcuHcEntry(m, RDCUHC_EN_PNP) == &EnPnp &&
          RdcuHcEntry(m, RDCUHC_EN_POWER) == &EnPower && RdcuHcEntry(m, RDCUHC_EN_ADD) == &EnAdd &&
          RdcuHcEntry(m, RDCUHC_ENTRIES) == NULL, "the four entries kept, by place");
    CHECK(RdcuHcMiniOf(&Hc, &objs[0]) == m && RdcuHcMiniOf(&Hc, &objs[1]) == NULL, "found by its driver object");
    st = RdcuHcRegister(&Hc, RDCUHC_REVISION, &objs[0], Entries, 24, TRUE, &m);
    CHECK(st == RDCUHC_E_COLLISION && Hc.NMini == 1, "registered twice: refused");
    for (i = 1; i < RDCUHC_MAX_MINI; i++) {
        st = RdcuHcRegister(&Hc, RDCUHC_REVISION, &objs[i], Entries, 0, FALSE, &m);
    }
    EQ(st, RDCUHC_S_OK, "the table filled");
    st = RdcuHcRegister(&Hc, RDCUHC_REVISION, &DriverObj, Entries, 0, FALSE, &m);
    CHECK(st == RDCUHC_E_NO_MEMORY && m == NULL, "one past the table: refused");
    RdcuHcInit(&Hc, &Sys, &Hc, &UpSide, &Hc, 5000);
    EQ(Hc.PollMs, RDCUHC_POLL_DEFAULT, "a period past the most: the default");
    RdcuHcInit(&Hc, &Sys, &Hc, &UpSide, &Hc, 7);
    EQ(Hc.PollMs, 7, "a period within the bounds: kept");
}

static void TestStart(void)
{
    FDEV d;
    LONG st;

    Fresh(0);
    FInit(&d, 1, DescKbd0, sizeof(DescKbd0));
    st = RdcuHcAdd(Mini, &d, &d.Dev);
    CHECK(st == RDCUHC_S_OK && d.NMinis == 1 && d.Minis[0] == RDCUHC_MO_ADD, "add: the minidriver's AddDevice");
    st = RdcuHcStart(d.Dev);
    EQ(st, RDCUHC_S_OK, "a keyboard: started");
    CHECK(d.NMinis == 2 && d.Minis[1] == RDCUHC_MO_START, "the minidriver's start");
    CHECK(d.NOps == 3 && d.Ops[0] == RDCUHC_RQ_DEVICE_DESC && d.Ops[1] == RDCUHC_RQ_ATTRIBUTES &&
          d.Ops[2] == RDCUHC_RQ_REPORT_DESC, "then its HID descriptor, its attributes, its report descriptor");
    CHECK(d.Arrived == 1 && d.NTook == 1 && d.Took[0].Kind == RDCUHID_KEYBOARD, "the upper side told: a keyboard");
    CHECK(d.WakeAsked && d.WakeDue == Now, "the work entry asked");
    Settle(&d, 10);
    CHECK(d.Writes == 1 && d.WriteId == 0 && d.WriteLen == 1 && d.WriteData[0] == 0, "the lights as last set, none");
    CHECK(d.Reads == 1 && d.Pending != NULL && d.InFlight == 1, "one read sent, with the minidriver");
    CHECK(d.Pending != NULL && d.Pending->Len == 8, "the read's room: the longest input report");
    st = RdcuHcStart(d.Dev);
    EQ(st, RDCUHC_E_DEVICE_STATE, "started twice: refused");
    Finish(&d);
    CHECK(d.NMinis == 3 && d.Minis[2] == RDCUHC_MO_REMOVE && d.FlushedAtRemove, "removal: flushed, then the minidriver's");
    EQ(Allocs, Frees, "start and removal: every allocation given back");

    /* the minidriver's start refused: nothing asked of it */
    Fresh(0);
    FInit(&d, 1, DescKbd0, sizeof(DescKbd0));
    d.MiniSt[RDCUHC_MO_START] = RDCUHC_E_NOT_SUPPORTED;
    st = AddStart(&d, Mini);
    CHECK(st == RDCUHC_E_NOT_SUPPORTED && d.NOps == 0 && d.Arrived == 0, "its start refused: refused, nothing asked");
    Finish(&d);

    /* its AddDevice refused: nothing kept */
    Fresh(0);
    FInit(&d, 1, DescKbd0, sizeof(DescKbd0));
    d.MiniSt[RDCUHC_MO_ADD] = RDCUHC_E_NO_MEMORY;
    st = RdcuHcAdd(Mini, &d, &d.Dev);
    CHECK(st == RDCUHC_E_NO_MEMORY && d.Dev == NULL, "its AddDevice refused: refused, nothing kept");
    EQ(Allocs, Frees, "AddDevice refused: nothing kept");
}

static void StartFails(const char *What, LONG Want, int Ops, FDEV *d)
{
    LONG st = AddStart(d, Mini);

    Check(st == Want && d->Arrived == 0 && d->Reads == 0, What, __LINE__);
    if (Ops >= 0) {
        Check(d->NOps == Ops, What, __LINE__);
    }
    Finish(d);
    Check(Allocs == Frees, What, __LINE__);
}

static void TestStartAnswers(void)
{
    FDEV d;
    ULONG n;
    LONG st;

    Fresh(0);
    FInit(&d, 1, DescKbd0, sizeof(DescKbd0));
    d.DescSt = RDCUHC_E_NOT_SUPPORTED;
    StartFails("the HID descriptor refused: the start refused", RDCUHC_E_NOT_SUPPORTED, 1, &d);
    FInit(&d, 1, DescKbd0, sizeof(DescKbd0));
    d.DescGot = 8;
    StartFails("the HID descriptor short: refused", RDCUHC_E_DEVICE_DATA, 1, &d);
    FInit(&d, 1, DescKbd0, sizeof(DescKbd0));
    d.DescGot = 10;
    StartFails("the HID descriptor said longer than its room: refused", RDCUHC_E_DEVICE_DATA, 1, &d);
    FInit(&d, 1, DescKbd0, sizeof(DescKbd0));
    d.RLen = 0;
    StartFails("a report descriptor of 0 bytes: refused", RDCUHC_E_DEVICE_DATA, 1, &d);
    FInit(&d, 1, DescKbd0, sizeof(DescKbd0));
    d.AttrSt = RDCUHC_E_NOT_SUPPORTED;
    StartFails("the attributes refused: refused", RDCUHC_E_NOT_SUPPORTED, 2, &d);
    FInit(&d, 1, DescKbd0, sizeof(DescKbd0));
    d.AttrGot = 7;
    StartFails("the attributes short: refused", RDCUHC_E_DEVICE_DATA, 2, &d);
    FInit(&d, 1, DescKbd0, sizeof(DescKbd0));
    d.RepSt = RDCUHC_E_DEVICE_DATA;
    StartFails("the report descriptor refused: refused", RDCUHC_E_DEVICE_DATA, 3, &d);
    FInit(&d, 1, DescKbd0, sizeof(DescKbd0));
    d.RepGot = sizeof(DescKbd0) - 1;
    StartFails("the report descriptor short: refused", RDCUHC_E_DEVICE_DATA, 3, &d);
    FInit(&d, 1, DescKbd0, sizeof(DescKbd0));
    d.RepGot = sizeof(DescKbd0) + 1;
    StartFails("the report descriptor said longer than its room: refused", RDCUHC_E_DEVICE_DATA, 3, &d);

    /* the HID descriptor's request not ended: cancelled, left, the start failed; the removal
       waits for it to end before it gives the device back */
    FInit(&d, 1, DescKbd0, sizeof(DescKbd0));
    d.HoldDesc = 1;
    st = AddStart(&d, Mini);
    CHECK(st == RDCUHC_E_TIMEOUT && d.Cancels == 1 && d.Held != NULL && d.Arrived == 0,
          "a start request not ended: cancelled after its time, left, the start failed");
    RdcuHcRemove(d.Dev);
    d.Dev = NULL;
    CHECK(d.Held == NULL && d.Minis[d.NMinis - 1] == RDCUHC_MO_REMOVE, "the removal waited for the request left behind");
    EQ(Allocs, Frees, "the request left behind given back by its completion");

    /* the report half's limit, not one of USB's */
    n = MakeBig(4097);
    FInit(&d, 1, Big, n);
    StartFails("a report descriptor of 4,097 bytes: not asked for, refused", RDCUHC_E_DEVICE_DATA, 1, &d);
    n = MakeBig(4096);
    EQ(n, 4096, "the descriptor of 4,096 bytes made");
    FInit(&d, 1, Big, n);
    st = AddStart(&d, Mini);
    CHECK(st == RDCUHC_S_OK && d.NOps == 3 && d.Arrived == 1 && d.Took[0].Kind == RDCUHID_KEYBOARD,
          "a report descriptor of 4,096 bytes: read, its keyboard taken");
    Finish(&d);
    EQ(Allocs, Frees, "the starts refused: every allocation given back");
}

static void TestPump(void)
{
    FDEV d;
    RDCUHC_REQ *r;

    Fresh(0);
    FInit(&d, 1, DescKbd0, sizeof(DescKbd0));
    AddStart(&d, Mini);
    Settle(&d, 10);
    CHECK(d.Pending != NULL && d.Reads == 1, "a read with the minidriver");
    /* nothing more is sent while it is */
    d.WakeAsked = 1;
    d.WakeDue = Now;
    Settle(&d, 10);
    CHECK(d.Reads == 1 && d.MaxInFlight == 1, "a run while a read is with the minidriver: none sent");
    /* it ends: its report read, the next asked of the work entry, not sent */
    KeyA(&d);
    r = d.Pending;
    d.Pending = NULL;
    ReadEnd(&d, r);
    CHECK(HasKey(&d, 0x04, UKEY_MAKE), "its report read: the A key");
    CHECK(d.Reads == 1 && SendsInDone == 0, "the next read not sent from the completion");
    CHECK(d.WakeAsked && d.WakeDue == Now, "the next asked of the work entry");
    Settle(&d, 10);
    CHECK(d.Reads == 2 && d.Pending != NULL && d.MaxInFlight == 1, "the next sent by the pump");
    Finish(&d);
    EQ(SendsInDone, 0, "no send from a completion");
}

static void TestInline(void)
{
    FDEV d;
    int runs;

    Fresh(0);
    FInit(&d, 1, DescKbd0, sizeof(DescKbd0));
    KeyA(&d);
    d.Toggle = 1;
    d.Inline = 1000;
    AddStart(&d, Mini);
    MaxDepth = 0;
    runs = Settle(&d, 1000);
    CHECK(d.Reads == 1001 && d.Pending != NULL, "a thousand reads ended inside their sends, the next with the minidriver");
    CHECK(runs >= 1000 / RDCUHC_PUMP_RUN && runs <= 1000 / RDCUHC_PUMP_RUN + 2, "the runs bounded: each sends at most its share");
    EQ(MaxDepth, 1, "the sends never nested");
    EQ(SendsInDone, 0, "no send from a completion");
    EQ(d.MaxInFlight, 1, "one read at a time");
    CHECK(KeyAt(&d, 0x04, UKEY_MAKE) >= 0 && KeyAt(&d, 0x04, UKEY_BREAK) >= 0, "the reports read: the key down and up");
    Finish(&d);
    EQ(Allocs, Frees, "every allocation given back");

    /* a read ended not connected inside its send: the pump sends no more */
    Fresh(0);
    FInit(&d, 1, DescKbd0, sizeof(DescKbd0));
    KeyA(&d);
    d.Inline = 10;
    d.GoneAt = 3;
    AddStart(&d, Mini);
    Settle(&d, 10);
    CHECK(d.Reads == 3 && !d.WakeAsked && d.Pending == NULL, "not connected inside the send: no more reads");
    Finish(&d);
    EQ(Allocs, Frees, "every allocation given back");
}

static void TestStopBetween(void)
{
    FDEV d;
    RDCUHC_REQ *r;
    int i;

    /* a stop between a completion and the next send */
    Fresh(0);
    FInit(&d, 1, DescKbd0, sizeof(DescKbd0));
    AddStart(&d, Mini);
    Settle(&d, 10);
    KeyA(&d);
    r = d.Pending;
    d.Pending = NULL;
    ReadEnd(&d, r);
    CHECK(d.WakeAsked && d.Reads == 1, "a read ended, the next asked");
    RdcuHcStop(d.Dev);
    CHECK(HasKey(&d, 0x04, UKEY_BREAK), "the stop: the key let go");
    CHECK(d.Left == 1 && d.NMinis == 3 && d.Minis[2] == RDCUHC_MO_STOP, "the stop: the upper side told, then the minidriver's stop");
    i = KeyAt(&d, 0x04, UKEY_BREAK);
    CHECK(i >= 0, "the key let go before the upper side was told");
    Settle(&d, 10);
    EQ(d.Reads, 1, "the run asked before the stop sends nothing");
    /* started again: read again */
    CHECK(RdcuHcStart(d.Dev) == RDCUHC_S_OK && d.Arrived == 2, "started again");
    Settle(&d, 10);
    EQ(d.Reads, 2, "started again: read again");
    Finish(&d);
    EQ(Allocs, Frees, "stop and start: every allocation given back");

    /* a removal between a completion and the next send */
    Fresh(0);
    FInit(&d, 1, DescKbd0, sizeof(DescKbd0));
    AddStart(&d, Mini);
    Settle(&d, 10);
    KeyA(&d);
    r = d.Pending;
    d.Pending = NULL;
    ReadEnd(&d, r);
    RdcuHcRemove(d.Dev);
    CHECK(d.Reads == 1 && d.Cancels == 0, "the removal: nothing sent, nothing to cancel");
    CHECK(HasKey(&d, 0x04, UKEY_BREAK) && d.Left == 1 && d.RemoveAfterLeave, "the removal: the key let go, the upper side told, then the minidriver's removal");
    CHECK(d.FlushedAtRemove && d.WakeAsked == 0, "the removal: the runs asked flushed before the minidriver's removal");
    EQ(Allocs, Frees, "the removal: every allocation given back");
}

static void TestRemoveInFlight(void)
{
    FDEV d;

    Fresh(0);
    FInit(&d, 1, DescKbd0, sizeof(DescKbd0));
    KeyA(&d);
    d.Inline = 1;
    AddStart(&d, Mini);
    Settle(&d, 10);
    CHECK(d.Pending != NULL && d.Reads == 2 && HasKey(&d, 0x04, UKEY_MAKE), "the key down, a read with the minidriver");
    RdcuHcRemove(d.Dev);
    CHECK(d.Cancels == 1 && d.Pending == NULL && d.InFlight == 0, "the removal: the read cancelled and ended");
    CHECK(HasKey(&d, 0x04, UKEY_BREAK) && d.RemoveAfterLeave && d.Minis[d.NMinis - 1] == RDCUHC_MO_REMOVE,
          "the key let go, the upper side told, the minidriver's removal last");
    EQ(Allocs, Frees, "every allocation given back");

    /* a cancel that ends the read later: the removal waits for it */
    Fresh(0);
    FInit(&d, 1, DescKbd0, sizeof(DescKbd0));
    d.CancelLate = 1;
    AddStart(&d, Mini);
    Settle(&d, 10);
    CHECK(d.Pending != NULL, "a read with the minidriver");
    RdcuHcRemove(d.Dev);
    CHECK(d.Cancels == 1 && d.Pending == NULL && d.InFlight == 0, "a late cancel: the removal waited for the read's end");
    EQ(d.Minis[d.NMinis - 1], RDCUHC_MO_REMOVE, "then the minidriver's removal");
    EQ(Allocs, Frees, "every allocation given back");

    /* a read that ends with its report while the stop waits: its keys given before the stop
       is told the last reference went, then let go */
    Fresh(0);
    FInit(&d, 1, DescKbd0, sizeof(DescKbd0));
    d.CancelLate = 1;
    d.LateData = 1;
    KeyA(&d);
    AddStart(&d, Mini);
    Settle(&d, 10);
    RdcuHcStop(d.Dev);
    CHECK(HasKey(&d, 0x04, UKEY_MAKE) && HasKey(&d, 0x04, UKEY_BREAK) && KeyAt(&d, 0x04, UKEY_MAKE) <
          KeyAt(&d, 0x04, UKEY_BREAK), "a read ending during the stop: its key given, then let go");
    EQ(d.Minis[d.NMinis - 1], RDCUHC_MO_STOP, "then the minidriver's stop");
    Finish(&d);
    EQ(Allocs, Frees, "every allocation given back");
}

static void TestPolled(void)
{
    FDEV d;

    Fresh(7);
    FInit(&d, 1, DescKbd0, sizeof(DescKbd0));
    KeyA(&d);
    d.Inline = 5;
    AddStart(&d, MiniPolled);
    Settle(&d, 1);
    CHECK(d.Reads == 1 && d.WakeAsked && d.WakeDue == Now + 7, "polled: one read, the next at the period");
    Now += 6;
    EQ(Settle(&d, 10), 0, "polled: not before the period");
    Now += 1;
    Settle(&d, 1);
    CHECK(d.Reads == 2 && d.WakeDue == Now + 7, "polled: the next at the period");
    /* the lights set within the period: sent at once, the read kept to its time */
    Now += 2;
    RdcuHcSetLeds(&Hc, ULED_NUM);
    Settle(&d, 10);
    CHECK(d.Writes == 2 && d.WriteData[0] == 0x01 && d.Reads == 2 && d.WakeAsked && d.WakeDue == Now + 5,
          "polled: lights within the period sent, the read kept to the period");
    Now += 5;
    Settle(&d, 1);
    EQ(d.Reads, 3, "polled: the read at the period");
    Finish(&d);
    EQ(Allocs, Frees, "every allocation given back");
}

static void TestFailedRead(void)
{
    FDEV d;
    RDCUHC_REQ *r;
    int logs;

    Fresh(0);
    FInit(&d, 1, DescKbd0, sizeof(DescKbd0));
    AddStart(&d, Mini);
    Settle(&d, 10);
    logs = Logs;
    r = d.Pending;
    d.Pending = NULL;
    d.InFlight--;
    Done(r, RDCUHC_E_DEVICE_DATA, 0);
    CHECK(d.WakeAsked && d.WakeDue == Now + RDCUHC_RETRY_MS && Logs == logs + 1, "a failed read: logged, sent again after the pause");
    Now += 100;
    RdcuHcSetLeds(&Hc, ULED_CAPS);
    Settle(&d, 10);
    CHECK(d.Writes == 2 && d.WriteData[0] == 0x02 && d.Reads == 1 && d.WakeAsked &&
          d.WakeDue == Now + RDCUHC_RETRY_MS - 100, "lights within the pause sent, the read kept to the pause");
    Now += RDCUHC_RETRY_MS - 101;
    Settle(&d, 10);
    EQ(d.Reads, 1, "not before the pause");
    Now += 1;
    Settle(&d, 10);
    EQ(d.Reads, 2, "after the pause: sent again");
    r = d.Pending;
    d.Pending = NULL;
    d.InFlight--;
    Done(r, RDCUHC_E_DEVICE_DATA, 0);
    EQ(Logs, logs + 1, "a second failure in a row: not logged again");
    Now += RDCUHC_RETRY_MS;
    Settle(&d, 10);
    /* a failure inside the send: the pause too */
    r = d.Pending;
    d.Pending = NULL;
    d.InFlight--;
    Done(r, RDCUHC_E_NOT_CONNECTED, 0);
    CHECK(!d.WakeAsked, "not connected: no more reads asked");
    d.WakeAsked = 1;
    d.WakeDue = Now;
    Settle(&d, 10);
    EQ(d.Reads, 3, "not connected: none sent");
    Finish(&d);
    CHECK(d.Cancels == 0 && d.Left == 1, "not connected: the removal cancels nothing");
    EQ(Allocs, Frees, "every allocation given back");
}

static void TestLights(void)
{
    FDEV d, m;
    RDCUHC_REQ *r;

    Fresh(0);
    FInit(&d, 1, DescKbd0, sizeof(DescKbd0));
    FInit(&m, 2, DescMouse0, sizeof(DescMouse0));
    AddStart(&d, Mini);
    AddStart(&m, Mini);
    Settle(&d, 10);
    Settle(&m, 10);
    EQ(m.Writes, 0, "a pointer: no lights at its start");
    RdcuHcSetLeds(&Hc, ULED_NUM | ULED_CAPS);
    Settle(&d, 10);
    Settle(&m, 10);
    CHECK(d.Writes == 2 && d.WriteId == 0 && d.WriteLen == 1 && d.WriteData[0] == 0x03, "the lights sent: Num Lock and Caps Lock");
    EQ(m.Writes, 0, "a pointer: no lights");
    d.WriteSt = RDCUHC_E_NOT_SUPPORTED;
    RdcuHcSetLeds(&Hc, ULED_SCROLL);
    Settle(&d, 10);
    CHECK(d.Writes == 3 && d.WriteData[0] == 0x04, "the lights sent again: refused");
    KeyA(&d);
    r = d.Pending;
    d.Pending = NULL;
    ReadEnd(&d, r);
    CHECK(HasKey(&d, 0x04, UKEY_MAKE) && d.WakeAsked, "a refused write: the reads go on");
    Settle(&d, 10);
    EQ(d.Reads, 2, "a refused write: the next read sent");
    Finish(&d);
    Finish(&m);
    /* lights set before a keyboard starts reach it at its start */
    Fresh(0);
    RdcuHcSetLeds(&Hc, ULED_CAPS);
    FInit(&d, 1, DescKbd0, sizeof(DescKbd0));
    AddStart(&d, Mini);
    Settle(&d, 10);
    CHECK(d.Writes == 1 && d.WriteData[0] == 0x02, "a keyboard started later: the lights last set");
    /* lights set again while a write is with the minidriver: the newer sent after it */
    d.LedsInWrite = ULED_SCROLL;
    RdcuHcSetLeds(&Hc, ULED_NUM);
    Settle(&d, 10);
    CHECK(d.Writes == 3 && d.WriteData[0] == 0x04, "lights set during a write: the newer sent last");
    Finish(&d);
    EQ(Allocs, Frees, "every allocation given back");
}

static void TestModes(void)
{
    FDEV d;

    Fresh(0);
    FInit(&d, 1, DescMt, sizeof(DescMt));
    d.GetData[0] = 3;
    d.GetData[1] = 0;
    d.GetData[2] = 0x55;
    d.GetGot = 3;
    AddStart(&d, Mini);
    CHECK(d.Arrived == 1 && d.Took[0].Kind == RDCUHID_POINTER, "a touch screen: a pointer");
    Settle(&d, 10);
    CHECK(d.NOps == 6 && d.Ops[3] == RDCUHC_RQ_GET_FEATURE && d.Ops[4] == RDCUHC_RQ_SET_FEATURE &&
          d.Ops[5] == RDCUHC_RQ_READ, "the Device Mode read, written, then the read");
    CHECK(d.WriteId == 3 && d.WriteLen == 3 && d.WriteData[0] == 3 && d.WriteData[1] == 2 && d.WriteData[2] == 0x55,
          "the Device Mode written back: multi-input, the rest kept");
    Finish(&d);

    Fresh(0);
    FInit(&d, 1, DescMt, sizeof(DescMt));
    d.GetSt = RDCUHC_E_NOT_SUPPORTED;
    AddStart(&d, Mini);
    Settle(&d, 10);
    CHECK(d.NOps == 5 && d.Ops[3] == RDCUHC_RQ_GET_FEATURE && d.Ops[4] == RDCUHC_RQ_READ,
          "the read refused: nothing written, the reads begun");
    Finish(&d);

    Fresh(0);
    FInit(&d, 1, DescMt, sizeof(DescMt));
    d.GetData[0] = 3;
    d.GetGot = 3;
    d.SetSt = RDCUHC_E_NOT_SUPPORTED;
    AddStart(&d, Mini);
    Settle(&d, 10);
    CHECK(d.NOps == 6 && d.Ops[4] == RDCUHC_RQ_SET_FEATURE && d.Ops[5] == RDCUHC_RQ_READ,
          "the write refused: the reads begun");
    Finish(&d);

    /* a mode's request with the minidriver past its time: cancelled, left, the reads begun */
    Fresh(0);
    FInit(&d, 1, DescMt, sizeof(DescMt));
    d.FeaturePend = 1;
    AddStart(&d, Mini);
    Settle(&d, 10);
    CHECK(d.Cancels == 1 && d.FeatPending == NULL && d.Ops[4] == RDCUHC_RQ_READ,
          "a mode's read not ended: cancelled after its time, the reads begun");
    Finish(&d);
    EQ(Allocs, Frees, "every allocation given back");
}

static void TestTwoKeyboards(void)
{
    FDEV a, b;
    RDCUHC_REQ *r;
    int n;

    Fresh(0);
    FInit(&a, 1, DescKbd0, sizeof(DescKbd0));
    FInit(&b, 2, DescKbd0, sizeof(DescKbd0));
    AddStart(&a, Mini);
    AddStart(&b, Mini);
    Settle(&a, 10);
    Settle(&b, 10);
    RdcuHcSetTypematic(&Hc, 300, 20);
    RdcuHcSetLeds(&Hc, ULED_NUM);
    Settle(&a, 10);
    Settle(&b, 10);
    CHECK(a.WriteData[0] == 1 && b.WriteData[0] == 1, "the lights: both keyboards");
    KeyA(&a);
    r = a.Pending;
    a.Pending = NULL;
    ReadEnd(&a, r);
    CHECK(HasKey(&a, 0x04, UKEY_MAKE) && a.TimerAsked && a.TimerDue == Now + 300, "keyboard 1: A down, its repeat at the typematic's delay");
    Now += 10;
    memset(b.Rep, 0, sizeof(b.Rep));
    b.Rep[2] = 0x05;
    b.RepN = 8;
    r = b.Pending;
    b.Pending = NULL;
    ReadEnd(&b, r);
    CHECK(HasKey(&b, 0x05, UKEY_MAKE) && b.TimerAsked && b.TimerDue == Now + 300,
          "keyboard 2: B down, its repeat at the typematic's delay");
    n = NKeys;
    Now += 300;
    RdcuHcTimer(a.Dev);
    EQ(NKeys, n, "keyboard 1: no repeat, keyboard 2 began one after");
    RdcuHcTimer(b.Dev);
    CHECK(NKeys == n + 1 && Keys[n].Dev == &b && Keys[n].Key.Usage == 0x05, "keyboard 2: B repeats");
    Finish(&b);
    Finish(&a);
    CHECK(HasKey(&a, 0x04, UKEY_BREAK), "keyboard 1 removed: A let go");
    EQ(Allocs, Frees, "every allocation given back");
}

static void CheckKeyboardLog(const char *Expected)
{
    CHECK(strcmp(LogText, Expected) == 0, "the complete log contains only the expected keyboard metadata");
    memset(LogText, 0, sizeof(LogText));
}

static void TestKeyboardLog(void)
{
    FDEV d;
    RDCUHC_REQ *r;
    ULONG level = RdcuClUtLevel;
    ULONG savedNow = Now;

    Fresh(0);
    FInit(&d, 1, DescKbd0, sizeof(DescKbd0));
    AddStart(&d, Mini);
    Settle(&d, 10);
    RdcuHcSetTypematic(&Hc, 300, 20);
    r = d.Pending;
    CHECK(r != NULL, "a keyboard read pending");
    if (r != NULL) {
        Now = 1000;
        d.Rep[0] = 0x42;
        d.Rep[2] = 0x1F;
        d.Rep[3] = 0x2E;
        d.RepN = 8;
        d.Pending = NULL;
        RdcuClUtLevel = RDCUCL_UT_TRACE;
        CaptureLog = 1;
        ReadEnd(&d, r);
        CheckKeyboardLog("kbd report of 8 bytes at 1000 ms\n");
        Now += 300;
        RdcuHcTimer(d.Dev);
        CheckKeyboardLog("typematic at 1300 ms\n");
        CaptureLog = 0;
        RdcuClUtLevel = level;
        Now = savedNow;
    }
    Finish(&d);
    EQ(Allocs, Frees, "every allocation given back");
}

static void TestTimerStopped(void)
{
    FDEV d;
    int n;

    Fresh(0);
    RdcuHcSetTypematic(&Hc, 250, 20);
    FInit(&d, 1, DescKbd0, sizeof(DescKbd0));
    KeyA(&d);
    d.Inline = 1;
    AddStart(&d, Mini);
    Settle(&d, 10);
    CHECK(HasKey(&d, 0x04, UKEY_MAKE) && d.TimerAsked && d.TimerDue == Now + 250,
          "A down, its repeat asked at the typematic set before the start");
    RdcuHcStop(d.Dev);
    n = NKeys;
    Now += 1000;
    RdcuHcTimer(d.Dev);
    EQ(NKeys, n, "a timer after the stop: nothing given");
    Finish(&d);
    EQ(Allocs, Frees, "every allocation given back");

    /* the timer run while the stop waits for the read: no repeat once the gate is closed */
    Fresh(0);
    FInit(&d, 1, DescKbd0, sizeof(DescKbd0));
    KeyA(&d);
    d.Inline = 1;
    d.CancelLate = 1;
    d.TimerInWait = 1;
    AddStart(&d, Mini);
    Settle(&d, 10);
    n = NKeys;
    RdcuHcStop(d.Dev);
    CHECK(NKeys == n + 1 && Keys[n].Key.Usage == 0x04 && Keys[n].Key.Flags == UKEY_BREAK,
          "the timer during the stop: no repeat, the key let go");
    Finish(&d);
    EQ(Allocs, Frees, "every allocation given back");
}

static void TestGamePad(void)
{
    FDEV d;
    RDCUHC_REQ *r;
    int n;

    Fresh(0);
    FInit(&d, 1, DescKbdPad, sizeof(DescKbdPad));
    AddStart(&d, Mini);
    CHECK(d.Arrived == 1 && d.NTook == 1 && d.Took[0].Kind == RDCUHID_KEYBOARD, "a keyboard and a game pad: the keyboard taken");
    Settle(&d, 10);
    CHECK(d.Pending != NULL && d.Pending->Len == 9, "the read's room: the keyboard's report with its ID");
    n = NKeys;
    memset(d.Rep, 0, sizeof(d.Rep));
    d.Rep[0] = 2;
    d.Rep[1] = 0xFF;
    d.RepN = 2;
    r = d.Pending;
    d.Pending = NULL;
    ReadEnd(&d, r);
    CHECK(NKeys == n && NPtr == 0, "the game pad's report: dropped");
    Settle(&d, 10);
    memset(d.Rep, 0, sizeof(d.Rep));
    d.Rep[0] = 1;
    d.Rep[3] = 0x04;
    d.RepN = 9;
    r = d.Pending;
    d.Pending = NULL;
    ReadEnd(&d, r);
    CHECK(HasKey(&d, 0x04, UKEY_MAKE), "the keyboard's report beside it: read");
    Finish(&d);

    Fresh(0);
    FInit(&d, 1, DescPad, sizeof(DescPad));
    CHECK(AddStart(&d, Mini) == RDCUHC_S_OK && d.Arrived == 0, "a game pad alone: started, the upper side not told");
    Settle(&d, 10);
    CHECK(d.Reads == 0 && d.Writes == 0, "a game pad alone: nothing read");
    Finish(&d);
    CHECK(d.Minis[d.NMinis - 1] == RDCUHC_MO_REMOVE && d.Left == 0, "a game pad alone: removed");
    EQ(Allocs, Frees, "every allocation given back");
}

static void TestNoMemory(void)
{
    FDEV d;
    LONG st;
    int at, failed = 0;

    for (at = 1; at < 40; at++) {
        Fresh(0);
        FInit(&d, 1, DescMt, sizeof(DescMt));
        d.GetData[0] = 3;
        d.GetGot = 3;
        Allocs = Frees = 0;
        FailAt = at;
        st = RdcuHcAdd(Mini, &d, &d.Dev);
        if (RDCUHC_OK(st)) {
            st = RdcuHcStart(d.Dev);
            Settle(&d, 10);
            Finish(&d);
        }
        if (FailAt == 0) {
            failed++;
        }
        FailAt = 0;
        MUST(Allocs == Frees, "an allocation failed: nothing leaked");
    }
    CHECK(failed > 5, "allocations failed at each place");
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuhcstBody)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    TestRegister();
    TestStart();
    TestStartAnswers();
    TestPump();
    TestInline();
    TestStopBetween();
    TestRemoveInFlight();
    TestPolled();
    TestFailedRead();
    TestLights();
    TestModes();
    TestTwoKeyboards();
    TestKeyboardLog();
    TestTimerStopped();
    TestGamePad();
    TestNoMemory();
    EQ(HeldCalls, 0, "no call of the minidriver or the upper side with a lock held");
    EQ(NotOurs, 0, "no lower-edge call and no wait of the contract's made");
    printf("rdcuhcst: %d checks, %d failures\n", Checks, Fails);
    return Fails != 0 ? 1 : 0;
}
