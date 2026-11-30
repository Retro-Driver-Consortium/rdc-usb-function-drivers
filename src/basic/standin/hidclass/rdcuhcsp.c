/*
 * rdcuhcsp.c - the HID class stand-in's own part (rdcuhcsp.h; design
 * record 0023, sections 2.1, 2.6 and 2.7, step 2): the registration, a
 * device's start, its reads by one pump, the reports sent down for the
 * HID core's report half, its stop and its removal; and the HID host's
 * calls (rdcuhdin.h) of each device's report half.
 *
 * What a report is, is the HID core's: the stand-in gives a device's
 * whole report descriptor to one report half and its reads to it, and
 * the events it gives back to the upper side (record 0023, question 501).
 *
 * Locking: one spin lock of the stand-in's, RDCUHC_SYS.Lock, over the
 * table and every device's state. It is never held over a call of the
 * upper side, of the minidriver, of the contract's services or of the
 * report half, but RdcuHidSetTypematic, which takes no lock (rdcuhdin.h),
 * so neither the report half's lock (rdcuclsv.h) nor the stand-in's is
 * ever taken inside the other.
 *
 * A device's references (Refs): one for each request with the
 * minidriver, from its send until its completion's work has ended, and
 * one for each run of the work entry, of the timer and of the lights
 * while it uses the report half. A stop closes the gate, so that nothing
 * new takes one, cancels what is with the minidriver and waits for the
 * count to reach 0 (record 0023, section 2.7, "Reads" and "Removal and
 * stop"); the last reference is let go, and the stop told, inside one
 * hold of the lock, so that nothing of the device is touched after.
 *
 * C89, ASCII. No C library.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "rdcuhcsp.h"
#include "rdcuclut.h"

#define D_ADDED         1UL
#define D_STARTED       2UL

#define K_READ          1       /* the device's read, sent again and again by the pump */
#define K_SYNC          2       /* waited for on work context */
#define K_ASYNC         3       /* an output report, sent from a copy and left to end alone */

struct RdcuClHost {
    RDCUHC     *Hc;
    RDCUHC_MINI *Mini;
    void       *Sys;                /* the WDM file's context of the device */
    ULONG       State;
    ULONG       Refs;
    UCHAR       Gate;               /* reads, the work entry, the timer and the lights may run */
    UCHAR       Starting;           /* the start's requests may be sent */
    UCHAR       ReadBusy;           /* the read is with the minidriver */
    UCHAR       Pumping;            /* a pump runs: it, not a completion, asks for the next */
    UCHAR       ModesDue;
    UCHAR       LedsDue;
    UCHAR       Draining;           /* a stop waits for Refs to reach 0 */
    UCHAR       Failing;            /* the last read failed: logged once until one succeeds */
    UCHAR       ReadWait;           /* the next read not before ReadAt */
    UCHAR       Pad[3];
    ULONG       ReadAt;
    LONG        ReadStatus;         /* the last read's */
    RDCUHC_REQ *Read;
    RDCUHC_REQ *Sync;               /* the request waited for, while it is */
    RDCUHID_RP *Rp;
    void       *Up;
    USHORT      Vendor;
    USHORT      Product;
};

static RDCUCL_STATUS DnOutput(void *Ctx, UCHAR Id, const UCHAR *Data, ULONG Len);
static RDCUCL_STATUS DnFeatureGet(void *Ctx, UCHAR Id, UCHAR *Data, ULONG Room, ULONG *Got);
static RDCUCL_STATUS DnFeatureSet(void *Ctx, UCHAR Id, const UCHAR *Data, ULONG Len);

static const RDCUHID_DOWN Down = { DnOutput, DnFeatureGet, DnFeatureSet };

/* ------------------------------------------------------------------ */
/* The lock, the references, the requests                             */
/* ------------------------------------------------------------------ */

static RDCUCL_TOKEN HcLock(RDCUHC *Hc)
{
    return Hc->Sys->Lock(Hc->SysCtx);
}

static void HcUnlock(RDCUHC *Hc, RDCUCL_TOKEN Tok)
{
    Hc->Sys->Unlock(Hc->SysCtx, Tok);
}

/* The lock held: one reference let go; the stop that waits for the last told in the same hold */
static void DerefHeld(RDCUHC_DEV *Dev)
{
    Dev->Refs--;
    if (Dev->Refs == 0 && Dev->Draining) {
        Dev->Hc->Sys->Signal(Dev->Sys, RDCUHC_EV_DRAIN);
    }
}

static void Deref(RDCUHC_DEV *Dev)
{
    RDCUHC *hc = Dev->Hc;
    RDCUCL_TOKEN tok = HcLock(hc);

    DerefHeld(Dev);
    HcUnlock(hc, tok);
}

/* A reference taken where the gate is open; FALSE where it is closed */
static BOOLEAN RefOpen(RDCUHC_DEV *Dev)
{
    RDCUHC *hc = Dev->Hc;
    RDCUCL_TOKEN tok = HcLock(hc);
    BOOLEAN ok = (BOOLEAN)(Dev->Gate != 0);

    if (ok) {
        Dev->Refs++;
    }
    HcUnlock(hc, tok);
    return ok;
}

static RDCUHC_REQ *NewReq(RDCUHC_DEV *Dev, UCHAR Kind, ULONG Op, UCHAR Id, ULONG Len)
{
    RDCUHC_REQ *r = (RDCUHC_REQ *)RdcuClMemAlloc(sizeof(RDCUHC_REQ) + (Len != 0 ? Len : 1));

    if (r != NULL) {
        r->Op = Op;
        r->Id = Id;
        r->Buf = (UCHAR *)(r + 1);
        r->Len = Len;
        r->Dev = Dev;
        r->Kind = Kind;
    }
    return r;
}

/* ------------------------------------------------------------------ */
/* The stand-in and the registration                                  */
/* ------------------------------------------------------------------ */

void RdcuHcInit(RDCUHC *Hc, const RDCUHC_SYS *Sys, void *SysCtx, const RDCUHC_UP *Up, void *UpCtx, ULONG PollMs)
{
    RdcuClUtSet(Hc, 0, sizeof(*Hc));
    Hc->Sys = Sys;
    Hc->SysCtx = SysCtx;
    Hc->Up = Up;
    Hc->UpCtx = UpCtx;
    Hc->PollMs = (PollMs >= RDCUHC_POLL_MIN && PollMs <= RDCUHC_POLL_MAX) ? PollMs : RDCUHC_POLL_DEFAULT;
    Hc->TypeDelay = 500;
    Hc->TypeRate = 30;
}

LONG RdcuHcRegister(RDCUHC *Hc, ULONG Revision, void *DriverObject, const void *const *Entries, ULONG ExtSize,
                    BOOLEAN Polled, RDCUHC_MINI **Mini)
{
    RDCUCL_TOKEN tok;
    RDCUHC_MINI *m;
    ULONG i;

    *Mini = NULL;
    if (Revision != RDCUHC_REVISION) {
        RdcuClUtLog(RDCUCL_UT_ERR, "hidclass: a minidriver of revision %u refused\n", Revision);
        return RDCUHC_E_REVISION;
    }
    if (DriverObject == NULL || Entries == NULL) {
        return RDCUHC_E_PARAM;
    }
    tok = HcLock(Hc);
    for (i = 0; i < Hc->NMini; i++) {
        if (Hc->Mini[i].DriverObject == DriverObject) {
            HcUnlock(Hc, tok);
            return RDCUHC_E_COLLISION;
        }
    }
    if (Hc->NMini == RDCUHC_MAX_MINI) {
        HcUnlock(Hc, tok);
        RdcuClUtLog(RDCUCL_UT_ERR, "hidclass: more than %u minidrivers, one refused\n", (ULONG)RDCUHC_MAX_MINI);
        return RDCUHC_E_NO_MEMORY;
    }
    m = &Hc->Mini[Hc->NMini];
    m->Hc = Hc;
    m->DriverObject = DriverObject;
    for (i = 0; i < RDCUHC_ENTRIES; i++) {
        m->Entry[i] = Entries[i];
    }
    m->ExtSize = ExtSize;
    m->Polled = Polled;
    Hc->NMini++;
    HcUnlock(Hc, tok);
    *Mini = m;
    return RDCUHC_S_OK;
}

RDCUHC_MINI *RdcuHcMiniOf(RDCUHC *Hc, void *DriverObject)
{
    RDCUCL_TOKEN tok = HcLock(Hc);
    RDCUHC_MINI *m = NULL;
    ULONG i;

    for (i = 0; i < Hc->NMini; i++) {
        if (Hc->Mini[i].DriverObject == DriverObject) {
            m = &Hc->Mini[i];
        }
    }
    HcUnlock(Hc, tok);
    return m;
}

const void *RdcuHcEntry(const RDCUHC_MINI *Mini, ULONG Which)
{
    return Which < RDCUHC_ENTRIES ? Mini->Entry[Which] : NULL;
}

void *RdcuHcSysOf(RDCUHC_DEV *Dev)
{
    return Dev->Sys;
}

/* ------------------------------------------------------------------ */
/* Requests waited for                                                */
/* ------------------------------------------------------------------ */

/* Whether Req has ended, waiting up to Ms for it */
static BOOLEAN WaitDone(RDCUHC_DEV *Dev, RDCUHC_REQ *Req, ULONG Ms)
{
    RDCUHC *hc = Dev->Hc;
    ULONG start = RdcuClClockMs();
    ULONG spent;
    RDCUCL_TOKEN tok;
    BOOLEAN done;

    for (;;) {
        tok = HcLock(hc);
        done = (BOOLEAN)(Req->Done != 0);
        HcUnlock(hc, tok);
        spent = RdcuClClockMs() - start;
        if (done || spent >= Ms) {
            return done;
        }
        /* a signal left by an earlier request that was given up only shortens one wait */
        if (hc->Sys->Wait(Dev->Sys, RDCUHC_EV_SYNC, Ms - spent) == RDCUHC_W_TIMED_OUT) {
            tok = HcLock(hc);
            done = (BOOLEAN)(Req->Done != 0);
            HcUnlock(hc, tok);
            return done;
        }
    }
}

/* Work, the lock not held. One request sent and waited for, from a buffer of its own, so that a
   request given up (not ended RDCUHC_SYNC_MS after its send and RDCUHC_CANCEL_MS after its
   cancel) is left to end alone, its completion giving it back. Buf: what is sent, or the room
   for what is read, copied there with the bytes in *Got */
static LONG SyncCall(RDCUHC_DEV *Dev, ULONG Op, UCHAR Id, UCHAR *Buf, ULONG Len, ULONG *Got)
{
    RDCUHC *hc = Dev->Hc;
    RDCUHC_REQ *r;
    RDCUCL_TOKEN tok;
    BOOLEAN done;
    LONG st;
    ULONG info;
    UCHAR own;

    if (Got != NULL) {
        *Got = 0;
    }
    r = NewReq(Dev, K_SYNC, Op, Id, Len);
    if (r == NULL) {
        return RDCUHC_E_NO_MEMORY;
    }
    if (Op == RDCUHC_RQ_SET_FEATURE) {
        RdcuClUtCopy(r->Buf, Buf, Len);
    }
    r->Owners = 2;
    tok = HcLock(hc);
    if ((!Dev->Gate && !Dev->Starting) || Dev->Sync != NULL) {
        HcUnlock(hc, tok);
        RdcuClMemFree(r);
        return RDCUHC_E_DEVICE_STATE;
    }
    Dev->Sync = r;
    Dev->Refs++;
    HcUnlock(hc, tok);

    hc->Sys->Send(Dev->Sys, Dev->Mini->Entry[RDCUHC_EN_IOCTL], r);
    done = WaitDone(Dev, r, RDCUHC_SYNC_MS);
    if (!done) {
        hc->Sys->Cancel(Dev->Sys, r);
        done = WaitDone(Dev, r, RDCUHC_CANCEL_MS);
    }

    tok = HcLock(hc);
    done = (BOOLEAN)(r->Done != 0);
    st = r->Status;
    info = r->Info;
    Dev->Sync = NULL;
    HcUnlock(hc, tok);
    if (!done) {
        RdcuClUtLog(RDCUCL_UT_ERR, "hidclass %04x:%04x: request %u not ended, left\n", Dev->Vendor, Dev->Product, Op);
        st = RDCUHC_E_TIMEOUT;
    } else if (RDCUHC_OK(st) && Op != RDCUHC_RQ_SET_FEATURE) {
        /* the waiter's owner still held: the buffer is not given back meanwhile */
        RdcuClUtCopy(Buf, r->Buf, info);
        if (Got != NULL) {
            *Got = info;
        }
    }
    /* of the waiter, the completion and a stop's cancel, the last owner gives it back */
    tok = HcLock(hc);
    own = --r->Owners;
    HcUnlock(hc, tok);
    if (own == 0) {
        RdcuClMemFree(r);
    }
    return st;
}

/* ------------------------------------------------------------------ */
/* A request ended                                                    */
/* ------------------------------------------------------------------ */

/* The lock held: the next read asked of the work entry after Ms, held to that time whatever wakes
   the work entry before it (the lights among them); Now read before the lock was taken */
static void NextRead(RDCUHC_DEV *Dev, ULONG Now, ULONG Ms)
{
    if (Ms != 0) {
        Dev->ReadWait = 1;
        Dev->ReadAt = Now + Ms;
    }
    Dev->Hc->Sys->Wake(Dev->Sys, Ms);
}

/* The read's end: its reports to the report half, outside the lock, the reference held since
   its send keeping the report half; then, in one hold, the read marked done and, where no pump
   runs, the next asked of the work entry: the next read is never sent from here, as a
   minidriver may end a read inside the call that sends it (record 0023, section 2.7) */
static void ReadDone(RDCUHC_DEV *Dev, RDCUHC_REQ *Req, LONG Status, ULONG Info)
{
    RDCUHC *hc = Dev->Hc;
    RDCUCL_TOKEN tok;
    BOOLEAN gone = FALSE, fail = FALSE;
    USHORT vid = Dev->Vendor, pid = Dev->Product;

    ULONG now;

    if (RDCUHC_OK(Status) && Info != 0) {
        RdcuHidRpInput(Dev->Rp, Req->Buf, Info);
    }
    now = RdcuClClockMs();
    tok = HcLock(hc);
    Dev->ReadBusy = 0;
    Dev->ReadStatus = Status;
    if (Status == RDCUHC_E_NOT_CONNECTED) {
        gone = (BOOLEAN)(Dev->Gate != 0);
        Dev->Gate = 0;
    } else if (!RDCUHC_OK(Status)) {
        fail = (BOOLEAN)(Dev->Gate != 0 && !Dev->Failing);
        Dev->Failing = 1;
    } else {
        Dev->Failing = 0;
    }
    if (!Dev->Pumping && Dev->Gate) {
        NextRead(Dev, now, !RDCUHC_OK(Status) ? RDCUHC_RETRY_MS : Dev->Mini->Polled ? hc->PollMs : 0);
    }
    DerefHeld(Dev);
    HcUnlock(hc, tok);
    /* Dev may be gone from here: what is logged was copied */
    if (gone) {
        RdcuClUtLog(RDCUCL_UT_INFO, "hidclass %04x:%04x: not connected, no more reads\n", vid, pid);
    }
    if (fail) {
        RdcuClUtLog(RDCUCL_UT_ERR, "hidclass %04x:%04x: a read failed, %x; sent again after %u ms\n", vid, pid,
                    (ULONG)Status, RDCUHC_RETRY_MS);
    }
}

void RdcuHcDone(RDCUHC_REQ *Req, LONG Status, ULONG Info)
{
    RDCUHC_DEV *dev = Req->Dev;
    RDCUHC *hc = dev->Hc;
    RDCUCL_TOKEN tok;
    UCHAR own;

    /* a minidriver that says it gave more than the room gave nothing the stand-in reads */
    if (RDCUHC_OK(Status) && Info > Req->Len) {
        Status = RDCUHC_E_DEVICE_DATA;
    }
    if (!RDCUHC_OK(Status)) {
        Info = 0;
    }
    if (Req->Kind == K_READ) {
        ReadDone(dev, Req, Status, Info);
    } else if (Req->Kind == K_SYNC) {
        tok = HcLock(hc);
        Req->Status = Status;
        Req->Info = Info;
        Req->Done = 1;
        own = --Req->Owners;
        if (own != 0) {
            hc->Sys->Signal(dev->Sys, RDCUHC_EV_SYNC);
        }
        DerefHeld(dev);
        HcUnlock(hc, tok);
        if (own == 0) {
            RdcuClMemFree(Req);     /* its waiter gave it up */
        }
    } else {
        /* an output report: a refusal is no error of the device, which goes on as it was */
        RdcuClMemFree(Req);
        Deref(dev);
    }
}

/* ------------------------------------------------------------------ */
/* The work entry: the modes, the lights, the pump                    */
/* ------------------------------------------------------------------ */

/* Work, a reference held. One read at a time, sent from here alone; a read that ended inside its
   send is followed by the next in this loop, a read still with the minidriver ends it, its
   completion asking for the next run. A polled device's next read, and a failed read's, after a
   pause; at most RDCUHC_PUMP_RUN reads a run, the rest asked of the next */
static void Pump(RDCUHC_DEV *Dev)
{
    RDCUHC *hc = Dev->Hc;
    RDCUCL_TOKEN tok;
    ULONG n = 0;
    ULONG now;

    for (;;) {
        now = RdcuClClockMs();
        tok = HcLock(hc);
        if (!Dev->Gate || Dev->ReadBusy) {
            Dev->Pumping = 0;
            HcUnlock(hc, tok);
            return;
        }
        if (Dev->ReadWait) {
            if ((LONG)(now - Dev->ReadAt) < 0) {
                Dev->Pumping = 0;
                hc->Sys->Wake(Dev->Sys, Dev->ReadAt - now);
                HcUnlock(hc, tok);
                return;
            }
            Dev->ReadWait = 0;
        }
        if (n == RDCUHC_PUMP_RUN) {
            Dev->Pumping = 0;
            hc->Sys->Wake(Dev->Sys, 0);
            HcUnlock(hc, tok);
            return;
        }
        Dev->ReadBusy = 1;
        Dev->Pumping = 1;
        Dev->Refs++;
        HcUnlock(hc, tok);

        hc->Sys->Send(Dev->Sys, Dev->Mini->Entry[RDCUHC_EN_IOCTL], Dev->Read);
        n++;

        now = RdcuClClockMs();
        tok = HcLock(hc);
        if (Dev->ReadBusy) {
            Dev->Pumping = 0;
            HcUnlock(hc, tok);
            return;
        }
        if (!RDCUHC_OK(Dev->ReadStatus) || Dev->Mini->Polled) {
            Dev->Pumping = 0;
            if (Dev->Gate) {
                NextRead(Dev, now, !RDCUHC_OK(Dev->ReadStatus) ? RDCUHC_RETRY_MS : hc->PollMs);
            }
            HcUnlock(hc, tok);
            return;
        }
        HcUnlock(hc, tok);
    }
}

void RdcuHcWork(RDCUHC_DEV *Dev)
{
    RDCUHC *hc = Dev->Hc;
    RDCUCL_TOKEN tok;
    BOOLEAN modes, leds;
    ULONG ind;

    tok = HcLock(hc);
    if (!Dev->Gate) {
        HcUnlock(hc, tok);
        return;
    }
    Dev->Refs++;
    modes = (BOOLEAN)(Dev->ModesDue != 0);
    leds = (BOOLEAN)(Dev->LedsDue != 0);
    Dev->ModesDue = 0;
    Dev->LedsDue = 0;
    ind = hc->Leds;
    HcUnlock(hc, tok);

    if (modes) {
        RdcuHidRpModes(Dev->Rp);
    }
    if (leds) {
        RdcuHidRpSetLeds(Dev->Rp, ind);
    }
    Pump(Dev);
    Deref(Dev);
}

void RdcuHcTimer(RDCUHC_DEV *Dev)
{
    if (RefOpen(Dev)) {
        RdcuHidRpTimer(Dev->Rp);
        Deref(Dev);
    }
}

/* ------------------------------------------------------------------ */
/* Add, start, stop, removal                                          */
/* ------------------------------------------------------------------ */

LONG RdcuHcAdd(RDCUHC_MINI *Mini, void *DevSys, RDCUHC_DEV **Dev)
{
    RDCUHC_DEV *d;
    LONG st;

    *Dev = NULL;
    d = (RDCUHC_DEV *)RdcuClMemAlloc(sizeof(RDCUHC_DEV));
    if (d == NULL) {
        return RDCUHC_E_NO_MEMORY;
    }
    d->Hc = Mini->Hc;
    d->Mini = Mini;
    d->Sys = DevSys;
    d->State = D_ADDED;
    st = Mini->Hc->Sys->Mini(DevSys, Mini->Entry[RDCUHC_EN_ADD], RDCUHC_MO_ADD);
    if (!RDCUHC_OK(st)) {
        RdcuClMemFree(d);
        return st;
    }
    *Dev = d;
    return RDCUHC_S_OK;
}

/* The longest input report of Desc in bytes, its ID byte included; 0 with none */
static ULONG ReadRoom(const UCHAR *Desc, ULONG Len)
{
    UCHAR ids;
    UCHAR id[HID_IN_REPORTS];
    USHORT bits[HID_IN_REPORTS];
    int n, i;
    ULONG b, max = 0;

    n = HidInputReports(Desc, Len, &ids, id, bits, HID_IN_REPORTS);
    for (i = 0; i < n; i++) {
        b = ((ULONG)bits[i] + 7) / 8 + (ids ? 1 : 0);
        if (b > max) {
            max = b;
        }
    }
    return max;
}

/* The start's requests and the report half; the device not yet open. RDCUHC_S_OK with *Rp NULL:
   a descriptor of which nothing is taken */
static LONG StartReads(RDCUHC_DEV *Dev, RDCUHID_RP **Rp, RDCUHID_INFO *Took, ULONG *NTook)
{
    UCHAR hd[RDCUHC_HIDDESC_LEN];
    UCHAR at[RDCUHC_ATTR_LEN];
    UCHAR *desc;
    ULONG got, rlen, room;
    LONG st;
    RDCUCL_STATUS r;

    *Rp = NULL;
    *NTook = 0;
    st = SyncCall(Dev, RDCUHC_RQ_DEVICE_DESC, 0, hd, sizeof(hd), &got);
    if (!RDCUHC_OK(st)) {
        RdcuClUtLog(RDCUCL_UT_ERR, "hidclass: its HID descriptor not given, %x\n", (ULONG)st);
        return st;
    }
    if (got < RDCUHC_HIDDESC_LEN || hd[RDCUHC_HIDDESC_NUM] == 0 || hd[RDCUHC_HIDDESC_TYPE] != RDCUHC_REPORT_TYPE) {
        RdcuClUtLog(RDCUCL_UT_ERR, "hidclass: its HID descriptor of %u bytes names no report descriptor\n", got);
        return RDCUHC_E_DEVICE_DATA;
    }
    /* bounded by the HID descriptor and by the report half's own limit, not by one of USB's */
    rlen = (ULONG)hd[RDCUHC_HIDDESC_RLEN] | ((ULONG)hd[RDCUHC_HIDDESC_RLEN + 1] << 8);
    if (rlen == 0 || rlen > RDCUHID_RP_MAX_DESC) {
        RdcuClUtLog(RDCUCL_UT_ERR, "hidclass: a report descriptor of %u bytes not read\n", rlen);
        return RDCUHC_E_DEVICE_DATA;
    }
    st = SyncCall(Dev, RDCUHC_RQ_ATTRIBUTES, 0, at, sizeof(at), &got);
    if (!RDCUHC_OK(st)) {
        RdcuClUtLog(RDCUCL_UT_ERR, "hidclass: its attributes not given, %x\n", (ULONG)st);
        return st;
    }
    if (got < RDCUHC_ATTR_MIN) {
        RdcuClUtLog(RDCUCL_UT_ERR, "hidclass: attributes of %u bytes\n", got);
        return RDCUHC_E_DEVICE_DATA;
    }
    Dev->Vendor = (USHORT)(at[RDCUHC_ATTR_VID] | (at[RDCUHC_ATTR_VID + 1] << 8));
    Dev->Product = (USHORT)(at[RDCUHC_ATTR_PID] | (at[RDCUHC_ATTR_PID + 1] << 8));
    desc = (UCHAR *)RdcuClMemAlloc(rlen);
    if (desc == NULL) {
        return RDCUHC_E_NO_MEMORY;
    }
    st = SyncCall(Dev, RDCUHC_RQ_REPORT_DESC, 0, desc, rlen, &got);
    if (RDCUHC_OK(st) && got != rlen) {
        st = RDCUHC_E_DEVICE_DATA;
    }
    if (!RDCUHC_OK(st)) {
        RdcuClUtLog(RDCUCL_UT_ERR, "hidclass %04x:%04x: its report descriptor not given whole, %x\n", Dev->Vendor,
                    Dev->Product, (ULONG)st);
        RdcuClMemFree(desc);
        return st;
    }
    r = RdcuHidRpOpen(Dev, desc, rlen, Dev->Vendor, Dev->Product, RDCUHID_K_ALL, &Down, Dev, Took, NTook, Rp);
    if (r == RDCUCL_E_NOMEM) {
        RdcuClMemFree(desc);
        return RDCUHC_E_NO_MEMORY;
    }
    if (r != RDCUCL_OK) {
        /* a game pad's, a consumer control's, a vendor's: started, nothing read (section 2.6), the
           one log line the report half's own */
        RdcuClMemFree(desc);
        *Rp = NULL;
        *NTook = 0;
        return RDCUHC_S_OK;
    }
    room = ReadRoom(desc, rlen);
    RdcuClMemFree(desc);
    Dev->Read = NewReq(Dev, K_READ, RDCUHC_RQ_READ, 0, room);
    if (Dev->Read == NULL) {
        RdcuHidRpClose(*Rp);
        *Rp = NULL;
        return RDCUHC_E_NO_MEMORY;
    }
    RdcuClUtLog(RDCUCL_UT_INFO, "hidclass %04x:%04x: %u collection(s) served, any other's reports dropped\n",
                Dev->Vendor, Dev->Product, *NTook);
    return RDCUHC_S_OK;
}

LONG RdcuHcStart(RDCUHC_DEV *Dev)
{
    RDCUHC *hc = Dev->Hc;
    RDCUCL_TOKEN tok;
    RDCUHID_RP *rp;
    RDCUHID_INFO took[2];
    ULONG ntook = 0, i;
    void *up = NULL;
    LONG st;

    if (Dev->State != D_ADDED) {
        return RDCUHC_E_DEVICE_STATE;
    }
    /* the minidriver's start first: the requests below are its started device's */
    st = hc->Sys->Mini(Dev->Sys, Dev->Mini->Entry[RDCUHC_EN_PNP], RDCUHC_MO_START);
    if (!RDCUHC_OK(st)) {
        return st;
    }
    Dev->Starting = 1;
    st = StartReads(Dev, &rp, took, &ntook);
    Dev->Starting = 0;
    if (!RDCUHC_OK(st)) {
        return st;
    }
    if (rp != NULL && hc->Up != NULL) {
        up = hc->Up->Arrive(hc->UpCtx, Dev, took, ntook);
    }

    tok = HcLock(hc);
    Dev->State = D_STARTED;
    Dev->Rp = rp;
    Dev->Up = up;
    if (rp != NULL) {
        for (i = 0; i < RDCUHC_MAX_DEVS && hc->Devs[i] != NULL; i++) {
        }
        if (i < RDCUHC_MAX_DEVS) {
            hc->Devs[i] = Dev;
        }
        RdcuHidSetTypematic(rp, hc->TypeDelay, hc->TypeRate);
        Dev->Gate = 1;
        Dev->ModesDue = 1;
        Dev->LedsDue = 1;           /* nothing sent where no keyboard was taken */
        Dev->Failing = 0;
        Dev->ReadWait = 0;
        hc->Sys->Wake(Dev->Sys, 0);
    }
    HcUnlock(hc, tok);
    return RDCUHC_S_OK;
}

/* Work: nothing sent from now; what is with the minidriver cancelled and waited for; keys and
   buttons let go before the upper side is told and the report half closed */
static void Quiesce(RDCUHC_DEV *Dev)
{
    RDCUHC *hc = Dev->Hc;
    RDCUCL_TOKEN tok;
    RDCUHC_REQ *sync;
    BOOLEAN busy;
    ULONG i;
    UCHAR own;

    tok = HcLock(hc);
    Dev->Gate = 0;
    Dev->Draining = 1;
    busy = (BOOLEAN)(Dev->ReadBusy != 0);
    sync = Dev->Sync;
    if (sync != NULL) {
        sync->Owners++;             /* kept for the cancel below */
    }
    HcUnlock(hc, tok);

    if (busy) {
        hc->Sys->Cancel(Dev->Sys, Dev->Read);
    }
    if (sync != NULL) {
        hc->Sys->Cancel(Dev->Sys, sync);
        tok = HcLock(hc);
        own = --sync->Owners;
        HcUnlock(hc, tok);
        if (own == 0) {
            RdcuClMemFree(sync);
        }
    }

    tok = HcLock(hc);
    while (Dev->Refs != 0) {
        HcUnlock(hc, tok);
        (void)hc->Sys->Wait(Dev->Sys, RDCUHC_EV_DRAIN, RDCUHC_WAIT_FOREVER);
        tok = HcLock(hc);
    }
    Dev->Draining = 0;
    for (i = 0; i < RDCUHC_MAX_DEVS; i++) {
        if (hc->Devs[i] == Dev) {
            hc->Devs[i] = NULL;
        }
    }
    if (hc->Repeats == Dev) {
        hc->Repeats = NULL;
    }
    HcUnlock(hc, tok);

    if (Dev->Rp != NULL) {
        RdcuHidRpReset(Dev->Rp);
        if (Dev->Up != NULL) {
            hc->Up->Leave(hc->UpCtx, Dev->Up);
        }
        Dev->Up = NULL;             /* what the close lets go is given to no one */
        RdcuHidRpClose(Dev->Rp);
    }
    Dev->Rp = NULL;
    Dev->Up = NULL;
    Dev->ModesDue = 0;
    Dev->LedsDue = 0;
    RdcuClMemFree(Dev->Read);
    Dev->Read = NULL;
    Dev->State = D_ADDED;
}

/* A stop and a removal drain the device whether or not its start succeeded: a start's request
   left to end alone still holds a reference */
void RdcuHcStop(RDCUHC_DEV *Dev)
{
    Quiesce(Dev);
    (void)Dev->Hc->Sys->Mini(Dev->Sys, Dev->Mini->Entry[RDCUHC_EN_PNP], RDCUHC_MO_STOP);
}

void RdcuHcRemove(RDCUHC_DEV *Dev)
{
    RDCUHC *hc = Dev->Hc;

    Quiesce(Dev);
    hc->Sys->Flush(Dev->Sys);
    (void)hc->Sys->Mini(Dev->Sys, Dev->Mini->Entry[RDCUHC_EN_PNP], RDCUHC_MO_REMOVE);
    RdcuClMemFree(Dev);
}

/* ------------------------------------------------------------------ */
/* The lights and the typematic, from the upper side                  */
/* ------------------------------------------------------------------ */

/* The value kept and each device's work entry asked to send it: one device's lights go down from
   its work entry alone, which reads the value last set as it sends, so an older value is never
   sent after a newer one; a value set while the work entry runs asks it again */
void RdcuHcSetLeds(RDCUHC *Hc, ULONG Indicators)
{
    RDCUCL_TOKEN tok;
    ULONG i;

    tok = HcLock(Hc);
    Hc->Leds = Indicators;
    for (i = 0; i < RDCUHC_MAX_DEVS; i++) {
        if (Hc->Devs[i] != NULL && Hc->Devs[i]->Gate) {
            Hc->Devs[i]->LedsDue = 1;
            Hc->Sys->Wake(Hc->Devs[i]->Sys, 0);
        }
    }
    HcUnlock(Hc, tok);
}

void RdcuHcSetTypematic(RDCUHC *Hc, ULONG DelayMs, ULONG RateCps)
{
    RDCUCL_TOKEN tok;
    ULONG i;

    tok = HcLock(Hc);
    Hc->TypeDelay = DelayMs;
    Hc->TypeRate = RateCps;
    for (i = 0; i < RDCUHC_MAX_DEVS; i++) {
        if (Hc->Devs[i] != NULL && Hc->Devs[i]->Gate) {
            /* takes no lock (rdcuhdin.h) */
            RdcuHidSetTypematic(Hc->Devs[i]->Rp, DelayMs, RateCps);
        }
    }
    HcUnlock(Hc, tok);
}

/* ------------------------------------------------------------------ */
/* The report half's way down (RDCUHID_DOWN)                          */
/* ------------------------------------------------------------------ */

static RDCUCL_STATUS ClStatus(LONG St)
{
    if (RDCUHC_OK(St)) {
        return RDCUCL_OK;
    }
    if (St == RDCUHC_E_CANCELLED || St == RDCUHC_E_DEVICE_STATE) {
        return RDCUCL_E_CANCELLED;
    }
    if (St == RDCUHC_E_TIMEOUT) {
        return RDCUCL_E_TIMEOUT;
    }
    if (St == RDCUHC_E_NO_MEMORY) {
        return RDCUCL_E_NOMEM;
    }
    if (St == RDCUHC_E_NOT_CONNECTED) {
        return RDCUCL_E_GONE;
    }
    return RDCUCL_E_FAILED;
}

/* Work or deferred, never waits: sent from a copy, left to end alone */
static RDCUCL_STATUS DnOutput(void *Ctx, UCHAR Id, const UCHAR *Data, ULONG Len)
{
    RDCUHC_DEV *dev = (RDCUHC_DEV *)Ctx;
    RDCUHC_REQ *r;

    r = NewReq(dev, K_ASYNC, RDCUHC_RQ_WRITE, Id, Len);
    if (r == NULL) {
        return RDCUCL_E_NOMEM;
    }
    RdcuClUtCopy(r->Buf, Data, Len);
    if (!RefOpen(dev)) {
        RdcuClMemFree(r);
        return RDCUCL_E_REFUSED;
    }
    dev->Hc->Sys->Send(dev->Sys, dev->Mini->Entry[RDCUHC_EN_IOCTL], r);
    return RDCUCL_OK;
}

/* Work, from RdcuHidRpModes on the work entry: waited for */
static RDCUCL_STATUS DnFeatureGet(void *Ctx, UCHAR Id, UCHAR *Data, ULONG Room, ULONG *Got)
{
    return ClStatus(SyncCall((RDCUHC_DEV *)Ctx, RDCUHC_RQ_GET_FEATURE, Id, Data, Room, Got));
}

static RDCUCL_STATUS DnFeatureSet(void *Ctx, UCHAR Id, const UCHAR *Data, ULONG Len)
{
    return ClStatus(SyncCall((RDCUHC_DEV *)Ctx, RDCUHC_RQ_SET_FEATURE, Id, (UCHAR *)Data, Len, NULL));
}

/* ------------------------------------------------------------------ */
/* The HID host's calls (rdcuhdin.h), for each device's report half   */
/* ------------------------------------------------------------------ */

void RdcuHidKeys(RDCUCL_HOST *Host, const USB_KEY_EVENT *Events, ULONG Count)
{
    RDCUHC *hc = Host->Hc;

    if (Host->Up != NULL) {
        hc->Up->Keys(hc->UpCtx, Host->Up, Events, Count);
    }
}

void RdcuHidPointer(RDCUCL_HOST *Host, const USB_MOUSE_EVENT *Event)
{
    RDCUHC *hc = Host->Hc;

    if (Host->Up != NULL) {
        hc->Up->Pointer(hc->UpCtx, Host->Up, Event);
    }
}

/* Asked by the USB half's attach alone: no limit here */
BOOLEAN RdcuHidPadAllowed(RDCUCL_HOST *Host)
{
    (void)Host;
    return TRUE;
}

/* The keyboards merged as a host of record 0016 merges them (question 304): the repeat is the
   last keyboard's that began one */
void RdcuHidRepeatBegins(RDCUCL_HOST *Host)
{
    RDCUHC *hc = Host->Hc;
    RDCUCL_TOKEN tok = HcLock(hc);

    hc->Repeats = Host;
    HcUnlock(hc, tok);
}

BOOLEAN RdcuHidRepeatAllowed(RDCUCL_HOST *Host)
{
    RDCUHC *hc = Host->Hc;
    RDCUCL_TOKEN tok = HcLock(hc);
    BOOLEAN r = (BOOLEAN)(hc->Repeats == Host);

    HcUnlock(hc, tok);
    return r;
}
