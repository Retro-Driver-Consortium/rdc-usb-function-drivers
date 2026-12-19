/*
 * rdcusrvp.c - the serial upper side on Windows 95, 98 and ME (VCOMM), its
 * part with no system header (design record 0038, section 10; record 0013,
 * section 7.1; roadmap tasks 9.1 and 9.2). From usb-wdm-free's
 * src/serial/usbcom/usbcomv.c (commit 8f8ad83), placed function by
 * function by the correspondence map
 * scripts/arrival-serial/serial-engine-map.json, its port written for the
 * image, with registration through the port driver stub (record 0038,
 * section 11).
 *
 * The port functions may run at interrupt time and schedule a global
 * event. That event, PortOpen and PortClose are the only places that
 * call the core. Operations reach the core in call order. The receive
 * and transmit queues are VCOMM's PortData queues.
 *
 * The names VCOMM receives live for the life of the image. The side adds
 * each name on every initialisation VCOMM makes for its devnode. It has
 * an admission of the core's entries that
 * the front end's Leaving closes (record 0038, section 2); the core's
 * sessions and runs (record 0013, section 5.1).
 *
 * Every lock here is interrupts off (RdcuVxIrqOff): VMM runs on one
 * processor, and the port functions may run at interrupt time. No core
 * entry is called with interrupts off.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 Yeo Kheng Meng
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include "rdcusrvp.h"
#ifndef RDCUSR_ENTRY_ONLY
#include "rdcuclut.h"

/* The admission of a slot's core entries (record 0038, section 2). */
#define VP_ADMIT_NONE   0UL     /* no port behind the name */
#define VP_ADMIT_OPEN   1UL     /* entries admitted */
#define VP_ADMIT_SHUT   2UL     /* from child removal or Leaving to Left */

/* A binding of a COM number to a port or a draining session. */
typedef struct VP_SLOT {
    AC_U32          Number;
    unsigned long   Devnode;
    RDCUSR_PORT    *Core;           /* the port behind the name, NULL none */
    AC_U32          Caps;
    UCIF_LIMITS     Lim;
    AC_U32          Admit;
    AC_U32          Calls;          /* entries admitted and not yet returned */
    RDCUSR_VX_PORT *Session;        /* from PortOpen's success to PortClose */
    AC_U32          Opening;        /* a PortOpen under way */
    AC_U32          CloseDeferred;  /* VCOMM closed; Left owns the cleanup */
    AC_U32          Stopped;
    AC_U32          Renaming;
    AC_U32          QueryStop;
    AC_U32          QueryRemove;    /* a successful query prevents a new open */
} VP_SLOT;

struct RdcuSrVxPort {
    RDCUSR_VX_PD    Pd;             /* first: VCOMM takes the port as its PortData */
    AC_U32          Magic;
    VP_SLOT        *Slot;
    RDCUSR_PORT    *Core;           /* the core's port of this session */
    UCIF_FILTERED_RX  Cb;
    AC_DCB          Dcb;
    AC_FLOW         Flow;
    AC_QUEUE        RxQ, TxQ;
    AC_U8           WireDtr, WireRts, Break, Pad;
    UCIF_LIMITS     Lim;            /* copied at open */
    AC_U32          Caps;
    AC_U32          SetOwed;        /* settings a full queue held back (AC_m* mask) */
    AC_U32          CtlOwed;        /* DTR/RTS states a full queue held back: a count, 0 for none */
    AC_U32          CtsKnown;       /* a chip has reported its lines since open */
    volatile AC_U32 SysGone;        /* the core's Gone has come */
    volatile AC_U32 Closing;
    AC_U32          RxStalled;
    AC_U32          IgnoreErrors;
    AC_U32         *pEvents;
    AC_U8          *pMsr;
    AC_U32         *pUpdateTime;
    AC_U16          State;
    RDCUSR_VX_NOTIFY EvNotify;  AC_U32 EvRef;
    RDCUSR_VX_NOTIFY RxNotify;  AC_U32 RxRef;  AC_U32 RxTrigger;
    RDCUSR_VX_NOTIFY TxNotify;  AC_U32 TxRef;  AC_U32 TxTrigger;
    UCIF_OP         Ops[RDCUSR_VX_OPS];
    AC_U32          OpHead, OpCount;
    AC_U32          Kick;
    AC_U32          CheckNotify;
    AC_U32          EventHandle;
    AC_U32          TimeoutHandle;
    AC_UPTR         OwnRx, OwnTx;
    AC_U32          OwnRxSize, OwnTxSize;
};

static VP_SLOT VpSlots[RDCUSR_VX_NAMES];
/* VCOMM retains these addresses even after a port leaves or is renamed. */
static char VpNames[AC_COM_MAX + 1][AC_COM_NAME_BYTES];
static AC_U32 VpMaxAdded;
static AC_U32 VpMaxScanned;

/* ------------------------------------------------------------------ */
/* Small helpers                                                      */
/* ------------------------------------------------------------------ */

#define VP_LOCK(f)    ((f) = RdcuVxIrqOff())
#define VP_UNLOCK(f)  RdcuVxIrqRestore(f)

static void UvCopy(void *d, const void *s, AC_U32 n)
{
    AC_U8 *dd = (AC_U8 *)d;
    const AC_U8 *ss = (const AC_U8 *)s;
    while (n--) {
        *dd++ = *ss++;
    }
}

static void UvZero(void *d, AC_U32 n)
{
    AC_U8 *dd = (AC_U8 *)d;
    while (n--) {
        *dd++ = 0;
    }
}

/* ------------------------------------------------------------------ */
/* Admission (record 0038, section 2)                                 */
/* ------------------------------------------------------------------ */

/* Admits one core entry of the port's session: only while the name's
   port is the session's and its admission is open. */
static int VpEnter(RDCUSR_VX_PORT *p)
{
    AC_U32 f;
    int ok = 0;

    VP_LOCK(f);
    if (p->Slot->Admit == VP_ADMIT_OPEN && p->Slot->Core == p->Core) {
        p->Slot->Calls++;
        ok = 1;
    }
    VP_UNLOCK(f);
    return ok;
}

static void VpExit(RDCUSR_VX_PORT *p)
{
    AC_U32 f;

    VP_LOCK(f);
    p->Slot->Calls--;
    VP_UNLOCK(f);
}

/* ------------------------------------------------------------------ */
/* The event and its queue of operations                              */
/* ------------------------------------------------------------------ */

static void UvSchedule(RDCUSR_VX_PORT *p)
{
    AC_U32 f;

    VP_LOCK(f);
    if (!p->EventHandle && !p->SysGone && !p->Closing) {
        p->EventHandle = RdcuVxScheduleEvent((unsigned long)(AC_UPTR)p);
    }
    VP_UNLOCK(f);
}

static void UvKick(RDCUSR_VX_PORT *p, AC_U32 flags)
{
    AC_U32 f;

    VP_LOCK(f);
    p->Kick |= flags;
    VP_UNLOCK(f);
    UvSchedule(p);
}

/* Puts an operation in the side's queue; lock held, room checked by the
   caller. */
static void UvPutOp(RDCUSR_VX_PORT *p, AC_U32 op, AC_U32 value, const AC_U8 *data)
{
    UCIF_OP *o = &p->Ops[(p->OpHead + p->OpCount) % RDCUSR_VX_OPS];

    o->Op = op;
    o->Value = value;
    if (data) {
        UvCopy(o->Data, data, 7);
    }
    p->OpCount++;
}

/* An operation for the event to hand over, in call order: queued, or,
   when the queue is full or something is already held back, a settings
   mask or a DTR/RTS state held back (the newest of each kept, handed over
   after the queue, line state last) and a break dropped, as usbcomv.c
   held back its line coding and control lines (UvQueueLine 394-412,
   UvQueueControl 443-457). Returns nonzero when it was queued or held.
   Lock held: the caller changes the port's state and queues the
   operation that carries it in one hold, so that an interrupt-time call
   between them cannot queue a newer state ahead of an older one; it
   calls UvSchedule after. */
static AC_U32 UvQueueOp(RDCUSR_VX_PORT *p, AC_U32 op, AC_U32 value)
{
    AC_U32 ok = 1;

    if (p->OpCount < RDCUSR_VX_OPS && !p->SetOwed && !p->CtlOwed) {
        UvPutOp(p, op, value, 0);
    } else if (op == RDCUSR_VX_OP_STATE) {
        p->SetOwed |= value;
    } else if (op == UCOP_CONTROL) {
        p->CtlOwed = p->CtlOwed == 0xFFFFFFFFUL ? 1UL : p->CtlOwed + 1;
    } else {
        ok = 0;
    }
    return ok;
}

/* A chip's CTS (record 0013, section 6; usbcomv.c 459-477): the transmit
   queue is held here while CTS is off for a chip whose CTS the side must
   watch, and, on a chip that reports CTS soon after open, until it has.
   Returns nonzero if the hold was released. Lock held. */
static AC_U32 UvCtsHold(RDCUSR_VX_PORT *p)
{
    AC_U32 was = p->Flow.Status & AC_fCtsHold;
    AC_U32 mine = (p->Caps & UCIF_CAP_FLOW) && !(p->Caps & UCIF_CAP_CTSFLOW) &&
                  (p->Dcb.BitMask & AC_fOutXCTSFlow) &&
                  !((p->Caps & UCIF_CAP_PAIRFLOW) && (p->Dcb.BitMask & AC_fRTSFlow));

    if (mine && ((p->State & AC_SS_NOCTS) || ((p->Caps & UCIF_CAP_CTSNOW) && !p->CtsKnown))) {
        p->Flow.Status |= AC_fCtsHold;
    } else {
        p->Flow.Status &= ~AC_fCtsHold;
    }
    return was && !(p->Flow.Status & AC_fCtsHold);
}

/* Raises enabled events: the event variable, then the client's
   notification. */
/* A client's notification, its function, reference data and trigger are
   set together under the lock (PortEnableNotification and the two
   callback setters, which VCOMM may call at interrupt time) and taken
   together under it here; the client is called with the lock released. */
static void UvRaise(RDCUSR_VX_PORT *p, AC_U32 ev)
{
    AC_U32 hit, f;
    RDCUSR_VX_NOTIFY fn;
    AC_U32 ref;

    VP_LOCK(f);
    if (p->Closing) {
        VP_UNLOCK(f);
        return;
    }
    hit = ev & p->Pd.dwClientEventMask;
    if (hit) {
        *p->pEvents |= hit;
    }
    fn = p->EvNotify;
    ref = p->EvRef;
    VP_UNLOCK(f);
    if (hit && fn && !p->Closing) {
        fn((AC_U32)(AC_UPTR)p, ref, RDCUSR_VX_CN_EVENT, hit);
    }
}

static void UvNotifyRx(RDCUSR_VX_PORT *p)
{
    RDCUSR_VX_NOTIFY fn = 0;
    AC_U32 ref = 0, f;

    VP_LOCK(f);
    if (p->Closing) {
        VP_UNLOCK(f);
        return;
    }
    if (p->RxNotify && p->RxTrigger != RDCUSR_VX_NOTIFY_OFF && p->Pd.QInCount >= p->RxTrigger &&
        p->Pd.QInCount > 0) {
        fn = p->RxNotify;
        ref = p->RxRef;
    }
    VP_UNLOCK(f);
    if (fn && !p->Closing) {
        fn((AC_U32)(AC_UPTR)p, ref, RDCUSR_VX_CN_RECEIVE, 0);
    }
}

static void UvNotifyTx(RDCUSR_VX_PORT *p)
{
    RDCUSR_VX_NOTIFY fn = 0;
    AC_U32 ref = 0, f;

    VP_LOCK(f);
    if (p->Closing) {
        VP_UNLOCK(f);
        return;
    }
    if (p->TxNotify && p->TxTrigger != RDCUSR_VX_NOTIFY_OFF && p->Pd.QOutCount < p->TxTrigger) {
        fn = p->TxNotify;
        ref = p->TxRef;
    }
    VP_UNLOCK(f);
    if (fn && !p->Closing) {
        fn((AC_U32)(AC_UPTR)p, ref, RDCUSR_VX_CN_TRANSMIT, 0);
    }
}

/* The retry of a full core queue. */
static void UvRetry(RDCUSR_VX_PORT *p)
{
    AC_U32 f;

    VP_LOCK(f);
    if (!p->TimeoutHandle && !p->SysGone && !p->Closing) {
        p->TimeoutHandle = RdcuVxSetTimeout(RDCUSR_VX_RETRY_MS, (unsigned long)(AC_UPTR)p);
    }
    VP_UNLOCK(f);
}

/* One operation of the side's queue given to the core: 0 taken (or
   refused for good), RDCUSR_E_FULL to try again. Admitted, no lock. */
static long UvHand(RDCUSR_VX_PORT *p, const UCIF_OP *op, AC_U32 closing)
{
    AC_DCB dcb;
    UCIF_OP o;
    AC_U32 f;
    long rc;

    if ((op->Op & ~UCOP_F_CLOSING) == RDCUSR_VX_OP_STATE) {
        VP_LOCK(f);
        dcb = p->Dcb;
        VP_UNLOCK(f);
        (void)RdcuSrSetState(p->Core, &dcb, op->Value);
        return 0;
    }
    o = *op;
    o.Op |= closing;
    rc = RdcuSrControl(p->Core, &o);
    return rc == RDCUSR_E_FULL ? RDCUSR_E_FULL : 0;
}

/* The settings and lines a full queue held back, after the queue; FULL
   when the core's queue could not take them yet. Admitted, no lock. */
static long UvHandOwed(RDCUSR_VX_PORT *p, AC_U32 closing)
{
    UCIF_OP o;
    AC_U32 f, set, ctl;

    VP_LOCK(f);
    set = p->SetOwed;
    p->SetOwed = 0;
    ctl = p->CtlOwed;
    o.Op = UCOP_CONTROL;
    o.Value = (p->WireDtr ? 1UL : 0UL) | (p->WireRts ? 2UL : 0UL);
    VP_UNLOCK(f);
    UvZero(o.Data, sizeof(o.Data));
    if (set) {
        UCIF_OP s;
        s.Op = RDCUSR_VX_OP_STATE;
        s.Value = set;
        (void)UvHand(p, &s, closing);
    }
    if (ctl && !closing) {
        if (UvHand(p, &o, 0) == RDCUSR_E_FULL) {
            return RDCUSR_E_FULL;
        }
        /* A state asked during the call is newer than the one handed over:
           it stays held back, and the event it scheduled hands it over. */
        VP_LOCK(f);
        if (p->CtlOwed == ctl) {
            p->CtlOwed = 0;
        }
        VP_UNLOCK(f);
    }
    return 0;
}

/* The only place that calls the core's entries after PortOpen and before
   PortClose; a global event, not at interrupt time (question 186). */
static void UvEvent(RDCUSR_VX_PORT *p)
{
    AC_U32 f, kick, check, handed = 0, owed, empty, full = 0;
    UCIF_OP op;

    VP_LOCK(f);
    p->EventHandle = 0;
    kick = p->Kick;
    p->Kick = 0;
    check = p->CheckNotify;
    p->CheckNotify = 0;
    VP_UNLOCK(f);
    if (p->SysGone || p->Closing) {
        return;
    }
    if (VpEnter(p)) {
        for (;;) {
            VP_LOCK(f);
            if (p->OpCount == 0) {
                VP_UNLOCK(f);
                break;
            }
            op = p->Ops[p->OpHead];
            VP_UNLOCK(f);
            if (UvHand(p, &op, 0) == RDCUSR_E_FULL) {
                full = 1;
                break;
            }
            VP_LOCK(f);
            p->OpHead = (p->OpHead + 1) % RDCUSR_VX_OPS;
            p->OpCount--;
            VP_UNLOCK(f);
            handed++;
        }
        VP_LOCK(f);
        owed = p->SetOwed || p->CtlOwed;
        VP_UNLOCK(f);
        if (!full && UvHandOwed(p, 0) == RDCUSR_E_FULL) {
            full = 1;
        }
        if (full) {
            UvRetry(p);
        }
        /* A chip's data waited behind these (UvTxPull), and a pull refused
           meanwhile asks for no other: pull it now, once nothing is left
           before it. */
        VP_LOCK(f);
        empty = p->OpCount == 0 && !p->SetOwed && !p->CtlOwed;
        VP_UNLOCK(f);
        if ((handed || owed) && empty && (p->Caps & UCIF_CAP_FLOW)) {
            kick |= UCK_TX;
        }
        if (kick) {
            (void)RdcuSrKick(p->Core, kick);
        }
        VpExit(p);
    }
    if (check) {
        UvNotifyRx(p);
        UvNotifyTx(p);
    }
}

static void UvTimeout(RDCUSR_VX_PORT *p)
{
    AC_U32 f;

    VP_LOCK(f);
    p->TimeoutHandle = 0;
    VP_UNLOCK(f);
    UvSchedule(p);
}

void RDCUSR_VXCC RdcuVpEvent(unsigned long ref)
{
    UvEvent((RDCUSR_VX_PORT *)(AC_UPTR)ref);
}

void RDCUSR_VXCC RdcuVpTimeout(unsigned long ref)
{
    UvTimeout((RDCUSR_VX_PORT *)(AC_UPTR)ref);
}

/* ------------------------------------------------------------------ */
/* The core's callbacks (deferred, record 0013, section 5)            */
/* ------------------------------------------------------------------ */

static unsigned long UvRxFilter(void *ctx, unsigned long run, unsigned char *data,
                                unsigned long len)
{
    RDCUSR_VX_PORT *p = (RDCUSR_VX_PORT *)ctx;
    AC_U32 actions = 0, f;

    (void)run;
    VP_LOCK(f);
    if (!p->Closing)
        len = AcRxFilter(&p->Dcb, &p->Flow, data, len, &actions);
    VP_UNLOCK(f);
    if (actions & AC_RX_KICK_TX)
        UvKick(p, UCK_TX);
    return len;
}

static unsigned long UvRxData(void *ctx, unsigned long run, const unsigned char *data,
                              unsigned long len)
{
    RDCUSR_VX_PORT *p = (RDCUSR_VX_PORT *)ctx;
    AC_U32 ev = 0, act = 0, n, f;

    (void)run;
    VP_LOCK(f);
    if (p->Closing) {
        VP_UNLOCK(f);
        return 0;
    }
    n = AcRxPutFiltered(&p->RxQ, &p->Dcb, &p->Flow, data, len, &ev, &act);
    if (n < len) {
        p->RxStalled = 1;
    }
    if (ev & AC_EV_RXCHAR) {
        AC_U32 now = RdcuVxSystemTime();
        p->Pd.dwLastReceiveTime = now;
        if (p->pUpdateTime) {
            *p->pUpdateTime = now;
        }
    }
    VP_UNLOCK(f);
    if (act & AC_RX_KICK_TX) {
        UvKick(p, UCK_TX);
    }
    UvRaise(p, ev);
    UvNotifyRx(p);
    return n;
}

static unsigned long UvTxPull(void *ctx, unsigned long run, unsigned char *buf, unsigned long max)
{
    RDCUSR_VX_PORT *p = (RDCUSR_VX_PORT *)ctx;
    AC_U32 n, f, before;

    (void)run;
    VP_LOCK(f);
    if (p->Closing || p->SysGone) {
        VP_UNLOCK(f);
        return 0;
    }
    before = p->Pd.QOutCount;
    /* A chip's data waits behind the settings queued before it. */
    n = ((p->Caps & UCIF_CAP_FLOW) && (p->OpCount || p->SetOwed || p->CtlOwed)) ? 0
        : AcTxPull(&p->TxQ, &p->Flow, buf, max);
    VP_UNLOCK(f);
    if (n && p->TxTrigger != RDCUSR_VX_NOTIFY_OFF && before >= p->TxTrigger) {
        UvNotifyTx(p);
    }
    return n;
}

static void UvTxDone(void *ctx, unsigned long run, unsigned long sent, unsigned long idle)
{
    RDCUSR_VX_PORT *p = (RDCUSR_VX_PORT *)ctx;
    AC_U32 f, empty;

    (void)run;
    (void)sent;
    VP_LOCK(f);
    if (p->Closing) {
        VP_UNLOCK(f);
        return;
    }
    empty = idle && p->Pd.QOutCount == 0 && !p->Flow.FlowPending && !(p->Flow.Status & AC_fTximmed);
    VP_UNLOCK(f);
    if (empty) {
        UvRaise(p, AC_EV_TXEMPTY);
    }
}

static void UvSerialState(void *ctx, unsigned long run, unsigned short state)
{
    RDCUSR_VX_PORT *p = (RDCUSR_VX_PORT *)ctx;
    AC_U32 ev = 0, err = 0, f, rel;
    AC_U8 msr;

    (void)run;
    VP_LOCK(f);
    if (p->Closing) {
        VP_UNLOCK(f);
        return;
    }
    msr = AcStateToMsr(p->State, state, &ev, &err);
    p->State = state;
    p->Pd.bMSRShadow = msr;
    if (p->pMsr) {
        *p->pMsr = msr;
    }
    p->Pd.dwCommError |= err;
    p->CtsKnown = 1;
    rel = UvCtsHold(p);
    VP_UNLOCK(f);
    UvRaise(p, ev);
    if (rel) {
        UvKick(p, UCK_TX);
    }
}

/* The device is gone: after it the side calls nothing of the session but
   RdcuSrClose (record 0013, section 5.1; question 185). A read VCOMM holds
   waiting for its bytes is woken by the read notification, whatever the
   count against its trigger, and finds PortRead failing once the queue is
   empty, so that it ends with an error (record 0038, section 10.5;
   question 1250). */
static void UvGone(void *ctx, unsigned long run)
{
    RDCUSR_VX_PORT *p = (RDCUSR_VX_PORT *)ctx;
    AC_U32 ev = 0, err = 0, f, eh, th, rxRef = 0;
    RDCUSR_VX_NOTIFY rxFn = 0;
    AC_U8 msr;

    (void)run;
    VP_LOCK(f);
    if (p->Closing) {
        VP_UNLOCK(f);
        return;
    }
    p->SysGone = 1;
    AcQueueClear(&p->TxQ);
    p->Flow.Status &= ~AC_fTximmed;
    p->Flow.FlowPending = 0;
    p->Pd.dwCommError |= RDCUSR_VX_CE_TXFULL;
    msr = AcStateToMsr(p->State, 0, &ev, &err);
    p->State = 0;
    p->Pd.bMSRShadow = msr;
    if (p->pMsr) {
        *p->pMsr = msr;
    }
    eh = p->EventHandle;
    p->EventHandle = 0;
    th = p->TimeoutHandle;
    p->TimeoutHandle = 0;
    if (p->RxNotify && p->RxTrigger != RDCUSR_VX_NOTIFY_OFF) {
        rxFn = p->RxNotify;
        rxRef = p->RxRef;
    }
    VP_UNLOCK(f);
    if (eh) {
        RdcuVxCancelEvent(eh);
    }
    if (th) {
        RdcuVxCancelTimeout(th);
    }
    UvRaise(p, ev | AC_EV_RLSD | AC_EV_DSR | AC_EV_ERR);
    if (rxFn && !p->Closing) {
        rxFn((AC_U32)(AC_UPTR)p, rxRef, RDCUSR_VX_CN_RECEIVE, 0);
    }
    UvNotifyTx(p);
}

/* ------------------------------------------------------------------ */
/* The port functions (98 DDK, "Communications Port Drivers")         */
/* ------------------------------------------------------------------ */

static int UvOk(RDCUSR_VX_PORT *p)
{
    p->Pd.dwLastError = 0;
    return 1;
}

static int UvFail(RDCUSR_VX_PORT *p, long e)
{
    p->Pd.dwLastError = (AC_U32)e;
    return 0;
}

/* The settings checked at once against the port's limits, taken into the
   port's copy, and handed to the core by the event in call order with the
   operations around them (RdcuSrSetState; the core works out what they
   owe). */
static int RDCUSR_VXCC PortSetCommState(RDCUSR_VX_PORT *p, AC_DCB *dcb, AC_U32 mask)
{
    AC_DCB nd;
    AC_LINE line;
    long rc;
    AC_U32 f, rel;

    if (dcb == 0) {
        return UvFail(p, RDCUSR_VX_IE_INVALIDPARAM);
    }
    /* The port's copy read, checked, changed and its entry queued in one
       hold (UvQueueOp). */
    VP_LOCK(f);
    nd = p->Dcb;
    rc = AcApplyDcb(&nd, dcb, mask);
    if (rc) {
        VP_UNLOCK(f);
        return UvFail(p, rc);
    }
    if (((mask & AC_mXonLim) && nd.XonLim > p->Pd.QInSize) ||
        ((mask & AC_mXoffLim) && nd.XoffLim > p->Pd.QInSize)) {
        VP_UNLOCK(f);
        return UvFail(p, RDCUSR_VX_IE_DEFAULT);
    }
    AcDcbToLine(&nd, &line);
    rc = AcCheckLine(&p->Lim, line.Rate, line.DataBits, line.Parity, line.StopBits);
    if (rc) {
        VP_UNLOCK(f);
        return UvFail(p, rc);
    }
    p->Dcb = nd;
    if (mask & AC_mBitMask) {
        p->WireDtr = line.Dtr;
        p->WireRts = line.Rts;
    }
    rel = UvCtsHold(p);
    (void)UvQueueOp(p, RDCUSR_VX_OP_STATE, mask);
    VP_UNLOCK(f);
    UvSchedule(p);
    if ((mask & AC_mBitMask) || rel) {
        UvKick(p, UCK_TX);              /* XON/XOFF or CTS settings may release TX */
    }
    return UvOk(p);
}

static int RDCUSR_VXCC PortGetCommState(RDCUSR_VX_PORT *p, AC_DCB *dcb)
{
    if (dcb == 0) {
        return UvFail(p, RDCUSR_VX_IE_INVALIDPARAM);
    }
    UvCopy(dcb, &p->Dcb, sizeof(AC_DCB));
    return UvOk(p);
}

static int UvOwnQueue(AC_UPTR *own, AC_U32 *ownSize, AC_U32 want)
{
    if (*own && *ownSize >= want) {
        return 1;
    }
    if (*own) {
        RdcuVxHeapFree((unsigned long)*own);
    }
    *own = (AC_UPTR)RdcuVxHeapAlloc(want);
    *ownSize = *own ? want : 0;
    return *own != 0;
}

/* The client's queues, or the side's own when it gives none. A larger
   queue of the side's is allocated first and swapped in with interrupts
   off; the old one is freed only after the swap, since a callback may be
   writing the live queue until then (usbcomv.c 752-803). */
static int RDCUSR_VXCC PortSetup(RDCUSR_VX_PORT *p, AC_U8 *rx, AC_U32 cbRx, AC_U8 *tx, AC_U32 cbTx)
{
    AC_U32 f;
    AC_UPTR rxAddr = (AC_UPTR)rx, txAddr = (AC_UPTR)tx;
    AC_UPTR newRx = 0, newTx = 0, oldRx = 0, oldTx = 0;

    if (rxAddr == 0) {
        if (cbRx == 0) {
            cbRx = p->OwnRxSize;
        }
        if (cbRx > p->OwnRxSize) {
            newRx = (AC_UPTR)RdcuVxHeapAlloc(cbRx);
            if (newRx == 0) {
                return UvFail(p, RDCUSR_VX_IE_MEMORY);
            }
        }
    }
    if (txAddr == 0) {
        if (cbTx == 0) {
            cbTx = p->OwnTxSize;
        }
        if (cbTx < RDCUSR_VX_TX_MIN) {
            cbTx = RDCUSR_VX_TX_MIN;
        }
        if (cbTx > p->OwnTxSize) {
            newTx = (AC_UPTR)RdcuVxHeapAlloc(cbTx);
            if (newTx == 0) {
                RdcuVxHeapFree((unsigned long)newRx);
                return UvFail(p, RDCUSR_VX_IE_MEMORY);
            }
        }
    }
    if (cbRx == 0 || cbTx == 0) {
        RdcuVxHeapFree((unsigned long)newRx);
        RdcuVxHeapFree((unsigned long)newTx);
        return UvFail(p, RDCUSR_VX_IE_INVALIDPARAM);
    }
    VP_LOCK(f);
    if (newRx) {
        oldRx = p->OwnRx;
        p->OwnRx = newRx;
        p->OwnRxSize = cbRx;
    }
    if (newTx) {
        oldTx = p->OwnTx;
        p->OwnTx = newTx;
        p->OwnTxSize = cbTx;
    }
    p->Pd.QInAddr = rxAddr ? rxAddr : p->OwnRx;
    p->Pd.QInSize = cbRx;
    p->Pd.QOutAddr = txAddr ? txAddr : p->OwnTx;
    p->Pd.QOutSize = cbTx;
    AcQueueClear(&p->RxQ);
    AcQueueClear(&p->TxQ);
    p->RxStalled = 0;
    VP_UNLOCK(f);
    RdcuVxHeapFree((unsigned long)oldRx);
    RdcuVxHeapFree((unsigned long)oldTx);
    UvKick(p, UCK_PURGE_RX | UCK_RX);
    return UvOk(p);
}

static int RDCUSR_VXCC PortTransmitChar(RDCUSR_VX_PORT *p, AC_U32 ch)
{
    AC_U32 f;

    if (p->SysGone) {
        return UvFail(p, RDCUSR_VX_IE_HARDWARE);
    }
    VP_LOCK(f);
    if (p->SysGone) {
        VP_UNLOCK(f);
        return UvFail(p, RDCUSR_VX_IE_HARDWARE);
    }
    if (p->Flow.Status & AC_fTximmed) {
        VP_UNLOCK(f);
        return UvFail(p, RDCUSR_VX_IE_TRANSMITCHARFAILED);
    }
    p->Flow.Immediate = (AC_U8)ch;
    p->Flow.Status |= AC_fTximmed;
    VP_UNLOCK(f);
    UvKick(p, UCK_TX);
    return UvOk(p);
}

static void UvFree(RDCUSR_VX_PORT *p)
{
    if (p->OwnRx) {
        RdcuVxHeapFree((unsigned long)p->OwnRx);
    }
    if (p->OwnTx) {
        RdcuVxHeapFree((unsigned long)p->OwnTx);
    }
    p->Magic = 0;
    RdcuVxHeapFree((unsigned long)(AC_UPTR)p);
}

/* The session ends: what the side's queue holds handed over first, with
   the places the core keeps for a close (UCOP_F_CLOSING), then the core's
   close, which sends what its own queue held back, drops DTR and RTS and
   waits for the session's runs (record 0013, section 5.1). A close that
   comes while admission is shut leaves its cleanup to Left and returns
   without waiting (question 1251); one after Left frees the core's block
   with nothing sent. From VCOMM's close, outside
   interrupt time (question 186). */
static int RDCUSR_VXCC PortClose(RDCUSR_VX_PORT *p)
{
    VP_SLOT *s = p->Slot;
    UCIF_OP op;
    AC_U32 f, a, eh, th, entered = 0;

    VP_LOCK(f);
    p->Closing = 1;
    eh = p->EventHandle;
    p->EventHandle = 0;
    th = p->TimeoutHandle;
    p->TimeoutHandle = 0;
    VP_UNLOCK(f);
    if (eh) {
        RdcuVxCancelEvent(eh);
    }
    if (th) {
        RdcuVxCancelTimeout(th);
    }
    VP_LOCK(f);
    a = s->Admit;
    if (a == VP_ADMIT_SHUT) {
        /* No port access after the unlock: Left may now free it. */
        s->CloseDeferred = 1;
        VP_UNLOCK(f);
        return 1;
    }
    if (a == VP_ADMIT_OPEN && s->Core == p->Core) {
        s->Calls++;
        entered = 1;
    }
    VP_UNLOCK(f);
    if (entered && !p->SysGone) {
        for (;;) {
            VP_LOCK(f);
            if (p->OpCount == 0) {
                VP_UNLOCK(f);
                break;
            }
            op = p->Ops[p->OpHead];
            p->OpHead = (p->OpHead + 1) % RDCUSR_VX_OPS;
            p->OpCount--;
            VP_UNLOCK(f);
            if (UvHand(p, &op, UCOP_F_CLOSING) == RDCUSR_E_FULL) {
                break;
            }
        }
        /* settings held back, newest; an owed DTR/RTS state needs no
           flush: the core's close drops both */
        (void)UvHandOwed(p, UCOP_F_CLOSING);
    }
    (void)RdcuSrClose(p->Core, RDCUSR_RUN_NONE);
    VP_LOCK(f);
    if (entered) {
        s->Calls--;
    }
    s->Session = 0;
    VP_UNLOCK(f);
    UvFree(p);
    return 1;
}

static void UvComstat(RDCUSR_VX_PORT *p, RDCUSR_VX_COMSTAT *cs)
{
    cs->BitMask = p->Flow.Status & (AC_fCtsHold | AC_fXoffHold | AC_fXoffSent | AC_fEof | AC_fTximmed);
    cs->cbInque = p->Pd.QInCount;
    cs->cbOutque = p->Pd.QOutCount;
}

static int RDCUSR_VXCC PortGetQueueStatus(RDCUSR_VX_PORT *p, RDCUSR_VX_COMSTAT *cs)
{
    if (cs == 0) {
        return UvFail(p, RDCUSR_VX_IE_INVALIDPARAM);
    }
    UvComstat(p, cs);
    return UvOk(p);
}

static int RDCUSR_VXCC PortClearError(RDCUSR_VX_PORT *p, RDCUSR_VX_COMSTAT *cs, AC_U32 *errs)
{
    AC_U32 f;

    VP_LOCK(f);
    if (errs) {
        *errs = p->Pd.dwCommError;
    }
    p->Pd.dwCommError = 0;
    VP_UNLOCK(f);
    if (cs) {
        UvComstat(p, cs);
    }
    return UvOk(p);
}

static int RDCUSR_VXCC PortSetModemStatusShadow(RDCUSR_VX_PORT *p, AC_U32 mask, AC_U8 *msr)
{
    AC_U32 f;

    VP_LOCK(f);
    p->Pd.dwClientEventMask = mask;
    p->pMsr = msr;
    if (msr) {
        *msr = p->Pd.bMSRShadow;
    }
    VP_UNLOCK(f);
    return UvOk(p);
}

/* COMMPROP's bit order puts 57600 and 115200 after 128K. */
static AC_U32 UvSettableBauds(const UCIF_LIMITS *l)
{
    static const AC_U32 rate[][2] = {
        {    75, 0x00001UL }, {   110, 0x00002UL }, {    135, 0x00004UL }, {   150, 0x00008UL },
        {   300, 0x00010UL }, {   600, 0x00020UL }, {   1200, 0x00040UL }, {  1800, 0x00080UL },
        {  2400, 0x00100UL }, {  4800, 0x00200UL }, {   7200, 0x00400UL }, {  9600, 0x00800UL },
        { 14400, 0x01000UL }, { 19200, 0x02000UL }, {  38400, 0x04000UL }, { 56000, 0x08000UL },
        {128000, 0x10000UL }, {115200, RDCUSR_VX_BAUD_115200}, {57600, RDCUSR_VX_BAUD_57600}
    };
    AC_U32 bits = 0, i;

    for (i = 0; i < sizeof(rate) / sizeof(rate[0]); i++) {
        if (rate[i][0] >= l->MinBaud && rate[i][0] <= l->MaxBaud) {
            bits |= rate[i][1];
        }
    }
    return bits;
}

static int RDCUSR_VXCC PortGetProperties(RDCUSR_VX_PORT *p, RDCUSR_VX_COMMPROP *cp)
{
    if (cp == 0) {
        return UvFail(p, RDCUSR_VX_IE_INVALIDPARAM);
    }
    UvZero(cp, sizeof(*cp));
    cp->wPacketLength = (AC_U16)sizeof(*cp);
    cp->wPacketVersion = 2;
    cp->dwServiceMask = RDCUSR_VX_SP_SERIALCOMM;
    cp->dwMaxBaud = RDCUSR_VX_BAUD_USER;
    cp->dwProvSubType = RDCUSR_VX_PST_RS232;
    cp->dwProvCapabilities = RDCUSR_VX_PCF_DTRDSR | RDCUSR_VX_PCF_RTSCTS | RDCUSR_VX_PCF_RLSD |
                             RDCUSR_VX_PCF_PARITY_CHECK | RDCUSR_VX_PCF_XONXOFF | RDCUSR_VX_PCF_SETXCHAR |
                             RDCUSR_VX_PCF_TOTALTIMEOUTS | RDCUSR_VX_PCF_INTTIMEOUTS |
                             RDCUSR_VX_PCF_SPECIALCHARS;
    cp->dwSettableParams = RDCUSR_VX_SP_PARITY | RDCUSR_VX_SP_BAUD | RDCUSR_VX_SP_DATABITS |
                           RDCUSR_VX_SP_STOPBITS | RDCUSR_VX_SP_HANDSHAKING | RDCUSR_VX_SP_PARITY_CHECK |
                           RDCUSR_VX_SP_RLSD;
    cp->dwSettableBaud = UvSettableBauds(&p->Lim) | RDCUSR_VX_BAUD_USER;
    cp->wSettableData = (AC_U16)(((p->Lim.DataBits & (1UL << 5)) ? RDCUSR_VX_DATABITS_5 : 0) |
                                 ((p->Lim.DataBits & (1UL << 6)) ? RDCUSR_VX_DATABITS_6 : 0) |
                                 ((p->Lim.DataBits & (1UL << 7)) ? RDCUSR_VX_DATABITS_7 : 0) |
                                 ((p->Lim.DataBits & (1UL << 8)) ? RDCUSR_VX_DATABITS_8 : 0) |
                                 ((p->Lim.DataBits & (1UL << 16)) ? RDCUSR_VX_DATABITS_16 : 0));
    cp->wSettableStopParity = (AC_U16)(((p->Lim.StopBits & 1) ? RDCUSR_VX_STOPBITS_10 : 0) |
                                       ((p->Lim.StopBits & 2) ? RDCUSR_VX_STOPBITS_15 : 0) |
                                       ((p->Lim.StopBits & 4) ? RDCUSR_VX_STOPBITS_20 : 0) |
                                       ((p->Lim.Parity & 1) ? RDCUSR_VX_PARITY_NONE : 0) |
                                       ((p->Lim.Parity & 2) ? RDCUSR_VX_PARITY_ODD : 0) |
                                       ((p->Lim.Parity & 4) ? RDCUSR_VX_PARITY_EVEN : 0) |
                                       ((p->Lim.Parity & 8) ? RDCUSR_VX_PARITY_MARK : 0) |
                                       ((p->Lim.Parity & 16) ? RDCUSR_VX_PARITY_SPACE : 0));
    cp->dwCurrentTxQueue = p->Pd.QOutSize;
    cp->dwCurrentRxQueue = p->Pd.QInSize;
    return UvOk(p);
}

static int RDCUSR_VXCC PortEscapeFunction(RDCUSR_VX_PORT *p, AC_U32 fn, AC_U32 in, AC_U32 *out)
{
    AC_U32 f, value;
    AC_U8 ch;

    switch (fn) {
    case RDCUSR_VX_SETXOFF:
        VP_LOCK(f);
        p->Flow.Status |= AC_fXoffHold;
        VP_UNLOCK(f);
        return UvOk(p);
    case RDCUSR_VX_SETXON:
        VP_LOCK(f);
        p->Flow.Status &= ~AC_fXoffHold;
        VP_UNLOCK(f);
        UvKick(p, UCK_TX);
        return UvOk(p);
    case RDCUSR_VX_SETRTS:
    case RDCUSR_VX_CLRRTS:
    case RDCUSR_VX_SETDTR:
    case RDCUSR_VX_CLRDTR:
        /* one SET_CONTROL_LINE_STATE per call, in call order */
        VP_LOCK(f);
        if (fn == RDCUSR_VX_SETRTS) {
            p->WireRts = 1;
        } else if (fn == RDCUSR_VX_CLRRTS) {
            p->WireRts = 0;
        } else if (fn == RDCUSR_VX_SETDTR) {
            p->WireDtr = 1;
        } else {
            p->WireDtr = 0;
        }
        value = (p->WireDtr ? 1UL : 0UL) | (p->WireRts ? 2UL : 0UL);
        (void)UvQueueOp(p, UCOP_CONTROL, value);
        VP_UNLOCK(f);
        UvSchedule(p);
        return UvOk(p);
    case RDCUSR_VX_SETBREAK:
    case RDCUSR_VX_CLEARBREAK:
        VP_LOCK(f);
        p->Break = (AC_U8)(fn == RDCUSR_VX_SETBREAK);
        (void)UvQueueOp(p, UCOP_BREAK, p->Break ? 0xFFFFUL : 0UL);
        VP_UNLOCK(f);
        UvSchedule(p);
        return UvOk(p);
    case RDCUSR_VX_RESETDEV:
        return UvOk(p);
    case RDCUSR_VX_GETMAXCOM:
        if (out) {
            VP_LOCK(f);
            value = VpMaxAdded > VpMaxScanned ? VpMaxAdded : VpMaxScanned;
            VP_UNLOCK(f);
            *out = value ? value - 1 : 0; /* Win16 COM id */
        }
        return UvOk(p);
    case RDCUSR_VX_GETCOMBASEIRQ:
    case RDCUSR_VX_GETCOMBASEIRQ1:
        if (out) {
            *out = 0;                   /* no I/O base or IRQ */
        }
        return UvOk(p);
    case RDCUSR_VX_SETUPDATETIMEADDR:
        VP_LOCK(f);
        p->pUpdateTime = (AC_U32 *)(AC_UPTR)in;
        VP_UNLOCK(f);
        return UvOk(p);
    case RDCUSR_VX_IGNOREERRORONREADS:
        p->IgnoreErrors = 1;
        return UvOk(p);
    case RDCUSR_VX_CLRTIMERLOGIC:
    case RDCUSR_VX_ENABLETIMERLOGIC:
        return UvOk(p);                 /* data is pushed as it arrives */
    case RDCUSR_VX_PEEKCHAR:
        VP_LOCK(f);
        if (AcQueuePeek(&p->RxQ, &ch)) {
            VP_UNLOCK(f);
            if (out) {
                *out = ch;
            }
            return UvOk(p);
        }
        VP_UNLOCK(f);
        if (out) {
            *out = 0;
        }
        return UvFail(p, RDCUSR_VX_IE_DEFAULT);
    default:
        return UvFail(p, RDCUSR_VX_IE_EXTINVALID);
    }
}

static int RDCUSR_VXCC PortPurge(RDCUSR_VX_PORT *p, AC_U32 which)
{
    AC_U32 f;

    VP_LOCK(f);
    if (which == 0) {
        AcQueueClear(&p->TxQ);
        p->Flow.Status &= ~AC_fTximmed;
    } else {
        AcQueueClear(&p->RxQ);
        p->RxStalled = 0;
    }
    VP_UNLOCK(f);
    UvKick(p, which == 0 ? UCK_PURGE_TX : (UCK_PURGE_RX | UCK_RX));
    return UvOk(p);
}

static int RDCUSR_VXCC PortSetEventMask(RDCUSR_VX_PORT *p, AC_U32 mask, AC_U32 *events)
{
    AC_U32 f;

    VP_LOCK(f);
    p->Pd.dwClientEventMask = mask;
    if (events) {
        p->pEvents = events;
    }
    VP_UNLOCK(f);
    return UvOk(p);
}

static int RDCUSR_VXCC PortGetEventMask(RDCUSR_VX_PORT *p, AC_U32 mask, AC_U32 *events)
{
    AC_U32 f, ev;

    VP_LOCK(f);
    ev = *p->pEvents & mask;
    *p->pEvents &= ~mask;
    VP_UNLOCK(f);
    if (events) {
        *events = ev;
    }
    return UvOk(p);
}

/* VCOMM's Win32 WriteFile calls PortWrite once and then waits for the
   queue to drain: what is not taken is a failed write to the program, so
   the side's transmit queue is at least RDCUSR_VX_TX_MIN (usbcomv.c
   1064-1087). */
static int RDCUSR_VXCC PortWrite(RDCUSR_VX_PORT *p, AC_U8 *buf, AC_U32 n, AC_U32 *written)
{
    AC_U32 f, w;

    if (written) {
        *written = 0;
    }
    if (p->SysGone) {
        return UvFail(p, RDCUSR_VX_IE_HARDWARE);
    }
    if (buf == 0 && n) {
        return UvFail(p, RDCUSR_VX_IE_INVALIDPARAM);
    }
    VP_LOCK(f);
    if (p->SysGone) {
        VP_UNLOCK(f);
        return UvFail(p, RDCUSR_VX_IE_HARDWARE);
    }
    w = AcTxPut(&p->TxQ, buf, n);
    VP_UNLOCK(f);
    if (written) {
        *written = w;
    }
    if (w) {
        UvKick(p, UCK_TX);
    }
    return UvOk(p);
}

static int RDCUSR_VXCC PortRead(RDCUSR_VX_PORT *p, AC_U8 *buf, AC_U32 n, AC_U32 *got)
{
    AC_U32 f, r, act = 0, resume;

    if (got) {
        *got = 0;
    }
    if (buf == 0 && n) {
        return UvFail(p, RDCUSR_VX_IE_INVALIDPARAM);
    }
    VP_LOCK(f);
    if (p->SysGone && p->Pd.QInCount == 0) {
        /* gone and nothing left: a failure ends a read VCOMM holds waiting
           (question 1250), where a success with nothing read keeps it */
        VP_UNLOCK(f);
        return UvFail(p, RDCUSR_VX_IE_HARDWARE);
    }
    /* The unplug error wakes the writer while the reader drains buffered data. */
    if ((p->Pd.dwCommError & ~(p->SysGone ? RDCUSR_VX_CE_TXFULL : 0UL)) && !p->IgnoreErrors) {
        VP_UNLOCK(f);
        return UvOk(p);                 /* _VCOMM_ReadComm: TRUE, nothing read */
    }
    r = AcRxGet(&p->RxQ, &p->Dcb, &p->Flow, buf, n, &act);
    resume = r && p->RxStalled;
    if (resume) {
        p->RxStalled = 0;
    }
    VP_UNLOCK(f);
    if (got) {
        *got = r;
    }
    if (resume || (act & AC_RX_KICK_TX)) {
        UvKick(p, (resume ? UCK_RX : 0) | ((act & AC_RX_KICK_TX) ? UCK_TX : 0));
    }
    return UvOk(p);
}

static int RDCUSR_VXCC PortEnableNotification(RDCUSR_VX_PORT *p, RDCUSR_VX_NOTIFY fn, AC_U32 ref)
{
    AC_U32 f;

    VP_LOCK(f);
    p->EvNotify = fn;
    p->EvRef = ref;
    p->Pd.lpClientEventNotify = (AC_U32)(AC_UPTR)fn;
    p->Pd.dwClientRefData = ref;
    VP_UNLOCK(f);
    return UvOk(p);
}

static int RDCUSR_VXCC PortSetReadCallBack(RDCUSR_VX_PORT *p, AC_U32 trigger, RDCUSR_VX_NOTIFY fn, AC_U32 ref)
{
    AC_U32 f;

    VP_LOCK(f);
    p->RxTrigger = trigger;
    p->RxNotify = fn;
    p->RxRef = ref;
    p->Pd.lpClientReadNotify = (AC_U32)(AC_UPTR)fn;
    p->CheckNotify = 1;                 /* data may already be waiting */
    VP_UNLOCK(f);
    UvSchedule(p);
    return UvOk(p);
}

static int RDCUSR_VXCC PortSetWriteCallBack(RDCUSR_VX_PORT *p, AC_U32 trigger, RDCUSR_VX_NOTIFY fn, AC_U32 ref)
{
    AC_U32 f;

    VP_LOCK(f);
    p->TxTrigger = trigger;
    p->TxNotify = fn;
    p->TxRef = ref;
    p->Pd.lpClientWriteNotify = (AC_U32)(AC_UPTR)fn;
    p->CheckNotify = 1;
    VP_UNLOCK(f);
    UvSchedule(p);
    return UvOk(p);
}

static int RDCUSR_VXCC PortGetModemStatus(RDCUSR_VX_PORT *p, AC_U32 *ms)
{
    if (ms == 0) {
        return UvFail(p, RDCUSR_VX_IE_INVALIDPARAM);
    }
    *ms = AcMsrToModemStatus(p->Pd.bMSRShadow);
    return UvOk(p);
}

static int RDCUSR_VXCC PortGetCommConfig(RDCUSR_VX_PORT *p, AC_U8 *buf, AC_U32 *size)
{
    if (size == 0 || buf == 0) {
        return UvFail(p, RDCUSR_VX_IE_INVALIDPARAM);
    }
    if (*size < RDCUSR_VX_W32DCB) {
        *size = RDCUSR_VX_W32DCB;
        return UvFail(p, RDCUSR_VX_IE_INVALIDPARAM);
    }
    RdcuVxRing0ToWin32(&p->Dcb, buf);
    *size = RDCUSR_VX_W32DCB;
    return UvOk(p);
}

static int RDCUSR_VXCC PortSetCommConfig(RDCUSR_VX_PORT *p, AC_U8 *buf, AC_U32 size)
{
    AC_DCB r0;

    if (buf == 0 || size < RDCUSR_VX_W32DCB) {
        return UvFail(p, RDCUSR_VX_IE_INVALIDPARAM);
    }
    UvCopy(&r0, &p->Dcb, sizeof(r0));
    RdcuVxWin32ToRing0(buf, &r0);
    return PortSetCommState(p, &r0, RDCUSR_VX_SET_ALL);
}

static int RDCUSR_VXCC PortGetError(RDCUSR_VX_PORT *p, AC_U32 *err)
{
    long e = (long)p->Pd.dwLastError;

    if (err == 0) {
        return 0;
    }
    if (e == 0) {
        *err = 0;
    } else if (e == RDCUSR_VX_IE_EXTINVALID || e == RDCUSR_VX_IE_INVALIDSERVICE) {
        *err = 1;                       /* ERROR_INVALID_FUNCTION */
    } else if (e == RDCUSR_VX_IE_BAUDRATE || e == RDCUSR_VX_IE_BYTESIZE || e == RDCUSR_VX_IE_DEFAULT ||
               e == RDCUSR_VX_IE_INVALIDPARAM) {
        *err = 87;                      /* ERROR_INVALID_PARAMETER */
    } else {
        *err = 31;                      /* ERROR_GEN_FAILURE */
    }
    return 1;
}

static int RDCUSR_VXCC PortDeviceIOCtl(RDCUSR_VX_PORT *p)
{
    return UvFail(p, RDCUSR_VX_IE_INVALIDSERVICE);
}

const RDCUSR_VX_FUNCS RdcuSrVxFuncs = {
    PortSetCommState, PortGetCommState, PortSetup, PortTransmitChar, PortClose,
    PortGetQueueStatus, PortClearError, PortSetModemStatusShadow, PortGetProperties,
    PortEscapeFunction, PortPurge, PortSetEventMask, PortGetEventMask, PortWrite,
    PortRead, PortEnableNotification, PortSetReadCallBack, PortSetWriteCallBack,
    PortGetModemStatus, PortGetCommConfig, PortSetCommConfig, PortGetError,
    PortDeviceIOCtl
};

/* ------------------------------------------------------------------ */
/* Open                                                               */
/* ------------------------------------------------------------------ */

/* VCOMM passes a NUL-terminated name. Bound the read to the size of
   a name in the image's table. */
static AC_U32 VpControlNumber(unsigned long address)
{
    unsigned long page = address >> 12;
    AC_U32 bytes = 0x1000UL - (address & 0xFFFUL);

    if (address < 0x10000UL || !RdcuVxPagePresent(page))
        return 0;
    if (bytes >= AC_COM_NAME_BYTES ||
        (page < 0xFFFFFUL && RdcuVxPagePresent(page + 1)))
        bytes = AC_COM_NAME_BYTES;
    return AcParsePortName((const char *)address, bytes);
}

static VP_SLOT *UvSlotOf(AC_U32 number)
{
    AC_U32 i;

    for (i = 0; i < RDCUSR_VX_NAMES; i++) {
        if (number && VpSlots[i].Number == number &&
            (VpSlots[i].Core || VpSlots[i].Session || VpSlots[i].Opening))
            return &VpSlots[i];
    }
    return 0;
}

/* A new port block for the name's port, its queues the side's own and
   its settings the defaults, DTR and RTS on (usbcomv.c 1288-1331); 0 when
   there is no memory. */
static RDCUSR_VX_PORT *UvNew(VP_SLOT *s)
{
    RDCUSR_VX_PORT *p = (RDCUSR_VX_PORT *)(AC_UPTR)RdcuVxHeapAlloc(sizeof(RDCUSR_VX_PORT));

    if (p == 0) {
        return 0;
    }
    UvZero(p, sizeof(*p));
    p->Magic = RDCUSR_VX_MAGIC;
    p->Slot = s;
    p->Core = s->Core;
    p->Lim = s->Lim;
    p->Caps = s->Caps;
    p->Pd.PDLength = (AC_U16)sizeof(RDCUSR_VX_PD);
    p->Pd.PDVersion = 0x0100;
    p->Pd.PDfunctions = &RdcuSrVxFuncs;
    p->Pd.PDNumFunctions = sizeof(RdcuSrVxFuncs) / sizeof(void *);
    p->Pd.bMSRShadow = AC_MSR_CTS;
    p->pEvents = &p->Pd.dwDetectedEvents;
    p->RxTrigger = RDCUSR_VX_NOTIFY_OFF;
    p->TxTrigger = RDCUSR_VX_NOTIFY_OFF;
    p->RxQ.Addr = &p->Pd.QInAddr;
    p->RxQ.Size = &p->Pd.QInSize;
    p->RxQ.Count = &p->Pd.QInCount;
    p->RxQ.Get = &p->Pd.QInGet;
    p->RxQ.Put = &p->Pd.QInPut;
    p->TxQ.Addr = &p->Pd.QOutAddr;
    p->TxQ.Size = &p->Pd.QOutSize;
    p->TxQ.Count = &p->Pd.QOutCount;
    p->TxQ.Get = &p->Pd.QOutGet;
    p->TxQ.Put = &p->Pd.QOutPut;
    if (!UvOwnQueue(&p->OwnRx, &p->OwnRxSize, RDCUSR_VX_RX_DEFAULT) ||
        !UvOwnQueue(&p->OwnTx, &p->OwnTxSize, RDCUSR_VX_TX_DEFAULT)) {
        UvFree(p);
        return 0;
    }
    p->Pd.QInAddr = p->OwnRx;
    p->Pd.QInSize = p->OwnRxSize;
    p->Pd.QOutAddr = p->OwnTx;
    p->Pd.QOutSize = p->OwnTxSize;
    AcDefaultDcb(&p->Dcb, p->OwnRxSize);
    p->WireDtr = 1;
    p->WireRts = 1;
    p->Cb.Base.Size = sizeof(p->Cb);
    p->Cb.Base.Context = p;
    p->Cb.Base.RxData = UvRxData;
    p->Cb.Filter = UvRxFilter;
    p->Cb.Base.TxPull = UvTxPull;
    p->Cb.Base.TxDone = UvTxDone;
    p->Cb.Base.SerialState = UvSerialState;
    p->Cb.Base.Gone = UvGone;
    return p;
}

/* PortOpen(name, VM, *error), in the calling thread, outside interrupt
   time. The name's port opened with the core (RdcuSrOpen), waiting in
   steps of 10 ms up to two seconds while the last session's close still
   runs (record 0013, section 5), then given the whole default settings.
   Refused IE_BADID for a name the side did not add, IE_OPEN while a
   session is open, IE_HARDWARE while no device is behind the name
   (question 185), IE_MEMORY with no memory. */
void *RDCUSR_VXCC RdcuVpPortOpen(char *name, unsigned long vm, unsigned long *err)
{
    VP_SLOT *s;
    RDCUSR_VX_PORT *p;
    AC_U32 f, i;
    long rc = RDCUCL_E_GONE, why = 0;

    (void)vm;
    i = name ? AcParsePortName(name, AC_COM_NAME_BYTES) : 0;
    VP_LOCK(f);
    s = UvSlotOf(i);
    if (s == 0) {
        why = VpNames[i][0] ? RDCUSR_VX_IE_HARDWARE : RDCUSR_VX_IE_BADID;
    } else if (s->Session || s->Opening) {
        why = RDCUSR_VX_IE_OPEN;
    } else if (s->Admit != VP_ADMIT_OPEN || s->Core == 0 || s->QueryRemove || s->QueryStop || s->Stopped || s->Renaming) {
        why = RDCUSR_VX_IE_HARDWARE;
    } else {
        s->Opening = 1;
    }
    VP_UNLOCK(f);
    if (why) {
        if (err) {
            *err = (unsigned long)why;
        }
        return 0;
    }
    p = UvNew(s);
    if (p == 0) {
        VP_LOCK(f);
        s->Opening = 0;
        VP_UNLOCK(f);
        if (err) {
            *err = (unsigned long)RDCUSR_VX_IE_MEMORY;
        }
        return 0;
    }
    for (i = 0; i < RDCUSR_VX_OPEN_STEPS; i++) {
        if (!VpEnter(p)) {
            rc = RDCUCL_E_GONE;
            break;
        }
        rc = RdcuSrOpen(p->Core, &p->Cb.Base);
        if (rc == 0) {
            VP_LOCK(f);
            s->Session = p;
            VP_UNLOCK(f);
            /* the whole default settings, DTR and RTS on */
            (void)RdcuSrSetState(p->Core, &p->Dcb, RDCUSR_VX_SET_ALL);
        }
        VpExit(p);
        if (rc != RDCUSR_E_BUSY) {
            break;
        }
        RdcuSrVwSleep(RDCUSR_VX_STEP_MS);
    }
    VP_LOCK(f);
    s->Opening = 0;
    if (rc == 0) {
        (void)UvCtsHold(p);
    }
    VP_UNLOCK(f);
    if (rc != 0) {
        UvFree(p);
        if (err) {
            *err = (unsigned long)(rc == RDCUSR_E_BUSY ? RDCUSR_VX_IE_OPEN : RDCUSR_VX_IE_HARDWARE);
        }
        return 0;
    }
    return p;
}

/* ------------------------------------------------------------------ */
/* Registration and names (questions 181, 183, 184)                   */
/* ------------------------------------------------------------------ */

#endif

static int VpRefuse(RDCUSR_VX_WHY *why, AC_U32 reason, AC_U32 a, AC_U32 b, AC_U32 c)
{
    if (why) {
        why->Reason = reason;
        why->A = a;
        why->B = b;
        why->C = c;
    }
    return 0;
}

/* Offsets and flags are from the PE32 headers in the WDK's ntimage.h.
   Check the linear pages before reading any bytes from a published image. */
static const AC_U8 *VpImageBytes(const RDCUSR_VX_ENTRY *entry, RDCUSR_VX_PAGE_QUERY present,
                                AC_U32 offset, AC_U32 length, RDCUSR_VX_WHY *why)
{
    AC_U32 address, page, last;

    if (offset >= entry->ImageLength || length > entry->ImageLength - offset) {
        VpRefuse(why, RDCUSR_VP_BYTE_RANGE, offset, length, entry->ImageLength);
        return 0;
    }
    address = entry->ImageBase + offset;
    last = (address + length - 1) >> 12;
    for (page = address >> 12; page <= last; page++) {
        if (!present(page)) {
            VpRefuse(why, RDCUSR_VP_PAGE, page, offset, length);
            return 0;
        }
    }
    return (const AC_U8 *)(AC_UPTR)address;
}

static AC_U32 VpPeWord(const AC_U8 *p)
{
    return (AC_U32)p[0] | ((AC_U32)p[1] << 8);
}

static AC_U32 VpPeDword(const AC_U8 *p)
{
    return VpPeWord(p) | (VpPeWord(p + 2) << 16);
}

/* Probe only bytes below the known code address. Even a decoy's e_lfanew
   may cross a page, so use the same checked reads as the stub validation. */
static int VpProbeImage(AC_U32 base, AC_U32 control, RDCUSR_VX_PAGE_QUERY present, AC_U32 *size)
{
    RDCUSR_VX_ENTRY probe;
    const AC_U8 *p;
    AC_U32 pe, optional;

    probe.ImageBase = base;
    probe.ImageLength = control - base;
    p = VpImageBytes(&probe, present, 0, 64, 0);
    if (!p || VpPeWord(p) != 0x5a4d)
        return 0;
    pe = VpPeDword(p + 60);
    if (pe < 64)
        return 0;
    p = VpImageBytes(&probe, present, pe, 24 + 64, 0);
    if (!p || VpPeDword(p) != 0x4550 || VpPeWord(p + 4) != 0x14c ||
        VpPeWord(p + 24) != 0x10b)
        return 0;
    optional = VpPeWord(p + 20);
    if (optional < 64 || optional > probe.ImageLength - pe - 24)
        return 0;
    *size = VpPeDword(p + 24 + 56);
    return 1;
}

#define VP_IMAGE_SCAN_PAGES 4096UL /* 16 MB of 4 KB pages */

int RdcuVpFindImage(AC_U32 control, AC_U32 hintBase, AC_U32 hintLength,
                    RDCUSR_VX_PAGE_QUERY present, AC_U32 *base, AC_U32 *length,
                    RDCUSR_VX_WHY *why)
{
    AC_U32 first = control >> 12;
    AC_U32 page = first, candidate, size, shortBase = 0, shortSize = 0;

    if (why)
        why->Reason = 0;
    if (!present(first))
        return VpRefuse(why, RDCUSR_VP_FIND_PAGE, first, control, 0);
    if (hintBase && (hintBase & 0xfffUL) == 0 && hintBase <= control &&
        control - hintBase < hintLength && hintLength - 1 <= 0xffffffffUL - hintBase &&
        VpProbeImage(hintBase, control, present, &size) && size == hintLength) {
        *base = hintBase;
        *length = size;
        return 1;
    }

    for (; page && first - page < VP_IMAGE_SCAN_PAGES; page--) {
        if (!present(page))
            break;
        candidate = page << 12;
        if (VpProbeImage(candidate, control, present, &size)) {
            if (control - candidate < size && size - 1 <= 0xffffffffUL - candidate) {
                *base = candidate;
                *length = size;
                return 1;
            }
            if (!shortBase) {
                shortBase = candidate;
                shortSize = size;
            }
        }
    }
    if (shortBase)
        return VpRefuse(why, RDCUSR_VP_FIND_RANGE, shortBase, shortSize, control);
    if (page && first - page < VP_IMAGE_SCAN_PAGES)
        return VpRefuse(why, RDCUSR_VP_FIND_PAGE, page, control, 0);
    return VpRefuse(why, RDCUSR_VP_FIND_HEADER, control, first, first - page);
}

#ifndef RDCUSR_ENTRY_ONLY
AC_U32 RdcuVpPresentRun(AC_U32 control, RDCUSR_VX_PAGE_QUERY present, AC_U32 *lowest)
{
    AC_U32 first = control >> 12;
    AC_U32 page = first;

    for (; page && first - page < VP_IMAGE_SCAN_PAGES && present(page); page--)
        *lowest = page;
    return first - page;
}

int RdcuVpPageHex(AC_U32 page, RDCUSR_VX_PAGE_QUERY present, char hex[33])
{
    static const char digits[] = "0123456789abcdef";
    const AC_U8 *bytes;
    unsigned int i;
    AC_U8 value;

    if (!present(page))
        return 0;
    bytes = (const AC_U8 *)(AC_UPTR)(page << 12);
    for (i = 0; i < 16; i++) {
        value = bytes[i];
        hex[2 * i] = digits[value >> 4];
        hex[2 * i + 1] = digits[value & 15];
    }
    hex[32] = 0;
    return 1;
}
#endif

static int VpImageCode(const RDCUSR_VX_ENTRY *entry, RDCUSR_VX_PAGE_QUERY present,
                       AC_U32 *codeRva, AC_U32 *codeLength, RDCUSR_VX_WHY *why)
{
    const AC_U8 *p;
    AC_U32 pe, optional, sections, count, size, headers, rva, length, control;
    AC_U32 flags;

    p = VpImageBytes(entry, present, 0, 64, why);
    if (!p)
        return 0;
    if (VpPeWord(p) != 0x5a4d)
        return VpRefuse(why, RDCUSR_VP_MZ, VpPeWord(p), 0x5a4d, 0);
    pe = VpPeDword(p + 60);
    p = VpImageBytes(entry, present, pe, 24 + 64, why);
    if (!p)
        return 0;
    if (VpPeDword(p) != 0x4550)
        return VpRefuse(why, RDCUSR_VP_PE, VpPeDword(p), 0x4550, pe);
    if (VpPeWord(p + 4) != 0x14c)
        return VpRefuse(why, RDCUSR_VP_MACHINE, VpPeWord(p + 4), 0x14c, pe);
    count = VpPeWord(p + 6);
    optional = VpPeWord(p + 20);
    size = VpPeDword(p + 24 + 56);
    headers = VpPeDword(p + 24 + 60);
    if (VpPeWord(p + 24) != 0x10b)
        return VpRefuse(why, RDCUSR_VP_OPTIONAL_MAGIC, VpPeWord(p + 24), 0x10b, pe);
    if (size > entry->ImageLength)
        return VpRefuse(why, RDCUSR_VP_IMAGE_SIZE, size, entry->ImageLength, entry->ImageBase);
    if (headers > size)
        return VpRefuse(why, RDCUSR_VP_HEADERS_SIZE, headers, size, pe);
    if (optional < 64 || pe + 24 > headers || optional > headers - (pe + 24))
        return VpRefuse(why, RDCUSR_VP_OPTIONAL_RANGE, optional, pe + 24, headers);
    sections = pe + 24 + optional;
    if (!count || count > (headers - sections) / 40)
        return VpRefuse(why, RDCUSR_VP_SECTION_COUNT, count, sections, headers);

    control = entry->DriverControl - entry->ImageBase;
    for (; count; count--, sections += 40) {
        p = VpImageBytes(entry, present, sections, 40, why);
        if (!p)
            return 0;
        length = VpPeDword(p + 8);
        rva = VpPeDword(p + 12);
        flags = VpPeDword(p + 36);
        if (rva >= headers && rva < size && length <= size - rva &&
            control >= rva && control - rva < length) {
            /* IMAGE_SCN_MEM_EXECUTE and IMAGE_SCN_CNT_CODE. */
            if ((flags & 0x20000020UL) != 0x20000020UL)
                return VpRefuse(why, RDCUSR_VP_SECTION_FLAGS, flags, rva, control);
            *codeRva = rva;
            *codeLength = length;
            return 1;
        }
    }
    return VpRefuse(why, RDCUSR_VP_NO_CODE, control, headers, size);
}

int RdcuVpCheckEntry(const RDCUSR_VX_ENTRY *entry, AC_U32 bytes, AC_U32 tag, RDCUSR_VX_WHY *why)
{
    if (why)
        why->Reason = 0;
    if (bytes != sizeof(*entry))
        return VpRefuse(why, RDCUSR_VP_ENTRY_SIZE, 0, bytes, sizeof(*entry));
    if (entry->Size != sizeof(*entry))
        return VpRefuse(why, RDCUSR_VP_ENTRY_SIZE, entry->Size, bytes, sizeof(*entry));
    if (entry->Magic != RDCUSR_VX_ENTRY_MAGIC)
        return VpRefuse(why, RDCUSR_VP_MAGIC, entry->Magic, RDCUSR_VX_ENTRY_MAGIC, 0);
    if (entry->Version != RDCUSR_VX_ENTRY_VERSION)
        return VpRefuse(why, RDCUSR_VP_VERSION, entry->Version, RDCUSR_VX_ENTRY_VERSION, 0);
    if (entry->BootTag != tag)
        return VpRefuse(why, RDCUSR_VP_TAG, entry->BootTag, tag, 0);
    if (entry->ImageBase == 0)
        return VpRefuse(why, RDCUSR_VP_IMAGE_BASE, entry->ImageBase, entry->ImageLength, entry->DriverControl);
    if (entry->ImageLength == 0)
        return VpRefuse(why, RDCUSR_VP_IMAGE_LENGTH, entry->ImageBase, entry->ImageLength, entry->DriverControl);
    if (entry->ImageLength - 1 > 0xffffffffUL - entry->ImageBase)
        return VpRefuse(why, RDCUSR_VP_IMAGE_WRAP, entry->ImageBase, entry->ImageLength, entry->DriverControl);
    if (entry->DriverControl < entry->ImageBase ||
        entry->DriverControl - entry->ImageBase >= entry->ImageLength)
        return VpRefuse(why, RDCUSR_VP_CONTROL_RANGE, entry->ImageBase, entry->ImageLength, entry->DriverControl);
    return 1;
}

int RdcuVpFormatEntry(RDCUSR_VX_ENTRY *entry, AC_U32 control, AC_U32 base,
                      AC_U32 length, AC_U32 tag, RDCUSR_VX_WHY *why)
{
    entry->Magic = RDCUSR_VX_ENTRY_MAGIC;
    entry->Version = RDCUSR_VX_ENTRY_VERSION;
    entry->Size = sizeof(*entry);
    entry->DriverControl = control;
    entry->ImageBase = base;
    entry->ImageLength = length;
    entry->BootTag = tag;
    entry->CodeRva = 0;
    entry->CodeLength = 0;
    entry->IdentityRva = 0;
    return RdcuVpCheckEntry(entry, sizeof(*entry), tag, why);
}

int RDCUSR_VXCC RdcuVpPrepareImage(RDCUSR_VX_ENTRY *entry, AC_U32 identity, RDCUSR_VX_PAGE_QUERY present, RDCUSR_VX_WHY *why)
{
    if (!RdcuVpCheckEntry(entry, sizeof(*entry), entry->BootTag, why))
        return 0;
    if (identity < entry->ImageBase)
        return VpRefuse(why, RDCUSR_VP_IDENTITY_BASE, identity, entry->ImageBase, entry->ImageLength);
    entry->IdentityRva = identity - entry->ImageBase;
    return VpImageCode(entry, present, &entry->CodeRva, &entry->CodeLength, why);
}

int RdcuVpCheckImage(const RDCUSR_VX_ENTRY *entry, RDCUSR_VX_PAGE_QUERY present, RDCUSR_VX_WHY *why)
{
    const AC_U8 *identity;
    AC_U32 rva, length, control;

    if (!RdcuVpCheckEntry(entry, sizeof(*entry), entry->BootTag, why))
        return 0;
    control = entry->DriverControl - entry->ImageBase;
    if (!VpImageBytes(entry, present, control, 1, why) ||
        !VpImageCode(entry, present, &rva, &length, why))
        return 0;
    if (entry->CodeRva != rva)
        return VpRefuse(why, RDCUSR_VP_CODE_RVA, entry->CodeRva, rva, control);
    if (entry->CodeLength != length)
        return VpRefuse(why, RDCUSR_VP_CODE_LENGTH, entry->CodeLength, length, control);
    identity = VpImageBytes(entry, present, entry->IdentityRva, 8, why);
    if (!identity)
        return 0;
    if (VpPeDword(identity) != RDCUSR_VX_ENTRY_MAGIC)
        return VpRefuse(why, RDCUSR_VP_IDENTITY_MAGIC, VpPeDword(identity), RDCUSR_VX_ENTRY_MAGIC, entry->IdentityRva);
    if (VpPeDword(identity + 4) != entry->DriverControl)
        return VpRefuse(why, RDCUSR_VP_IDENTITY_CONTROL, VpPeDword(identity + 4), entry->DriverControl, entry->IdentityRva);
    return 1;
}

#ifndef RDCUSR_ENTRY_ONLY
static VP_SLOT *VpSlotOfCore(RDCUSR_PORT *port);

/* VCOMM.H and the port-driver documentation place the name at opposite
   ends of the last three arguments. Check each candidate before reading
   it. Returning without Add_Port gives VCOMM error 2. */
void RDCUSR_VXCC RdcuVpDriverControl(unsigned long fn, unsigned long devnode, unsigned long ref,
                                     unsigned long a, unsigned long b, unsigned long c)
{
    VP_SLOT *s, *owner;
    RDCUSR_PORT *port;
    void *child;
    AC_U32 f, number;
    int allowed, rename;
    char *name = 0;

    (void)b;
    if (fn != RDCUSR_VX_DC_INITIALIZE || devnode == 0)
        return;
    number = VpControlNumber(a);
    if (!number)
        number = VpControlNumber(c);
    if (!number)
        return;

    child = RdcuSrVwControlChild(devnode, &port);
    if (child) {
        VP_LOCK(f);
        s = VpSlotOfCore(port);
        owner = UvSlotOf(number);
        allowed = s && s->Admit == VP_ADMIT_OPEN && !s->QueryRemove && !s->QueryStop && !s->Stopped &&
                  (s->Devnode == devnode || (s->Devnode == 0 && owner == s)) && (owner == 0 || owner == s);
        rename = allowed && s->Number != number;
        if (rename && (s->Session || s->Opening))
            allowed = rename = 0;
        if (rename)
            s->Renaming = 1;
        VP_UNLOCK(f);

        if (rename)
            allowed = RdcuSrVwRename(child, number);
        VP_LOCK(f);
        if (rename)
            s->Renaming = 0;
        if (allowed) {
            s->Number = number;
            s->Devnode = devnode;
            name = VpNames[number];
            if (!name[0])
                (void)AcFormatPortName(number, name);
        }
        VP_UNLOCK(f);
        RdcuSrVwControlDone();
    }

    if (!name) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcusrvp: refusing COM%lu for devnode %lx\n", number, devnode);
    }
    if (name && RdcuVxAddPort(ref, name)) {
        VP_LOCK(f);
        if (number > VpMaxAdded)
            VpMaxAdded = number;
        VP_UNLOCK(f);
    }
}

int RdcuSrVxDecide(int vmm, int nt, int present, unsigned long value)
{
    if (nt && !vmm) {
        return RDCUSR_VX_OFF_NT;
    }
    if (!vmm || nt) {
        return RDCUSR_VX_OFF_UNSURE;
    }
    if (!present) {
        return RDCUSR_VX_OFF_ABSENT;
    }
    return value == 1 ? RDCUSR_VX_ON : RDCUSR_VX_OFF_VALUE;
}

/* Caller holds the interrupt lock across the choice and the reservation. */
static VP_SLOT *VpPick(const AC_PORT_CHOICE *choice)
{
    AC_PORT_CHOICE available = *choice;
    VP_SLOT *spare = 0;
    AC_U32 i, n;

    for (i = 0; i < RDCUSR_VX_NAMES; i++) {
        VP_SLOT *s = &VpSlots[i];
        if (s->Core == 0 && s->Session == 0 && !s->Opening && s->Admit == VP_ADMIT_NONE) {
            if (!spare)
                spare = s;
        } else {
            n = s->Number;
            available.Foreign[n >> 3] |= (AC_U8)(1u << (n & 7));
        }
    }
    n = AcChoosePort(&available);
    if (!spare || !n)
        return 0;
    spare->Number = n;
    if (!VpNames[n][0])
        (void)AcFormatPortName(n, VpNames[n]);
    return spare;
}

AC_U32 RdcuSrVpReserve(const RDCUSR_PORT_INFO *info, const AC_PORT_CHOICE *choice)
{
    VP_SLOT *s;
    AC_U32 f, highest, number = 0;

    /* Use the same system names as the chooser, outside the interrupt lock. */
    for (highest = AC_COM_MAX; highest != 0; highest--) {
        if ((choice->Foreign[highest >> 3] | choice->Own[highest >> 3]) &
            (1u << (highest & 7)))
            break;
    }
    VP_LOCK(f);
    VpMaxScanned = highest;
    s = VpPick(choice);
    if (s) {
        number = s->Number;
        s->Core = info->Port;
        s->Caps = info->Caps;
        s->Lim = info->Limits;
        s->Calls = 0;
        s->QueryRemove = 1;
        s->QueryStop = 0;
        s->Stopped = 0;
        s->Admit = VP_ADMIT_OPEN;
    }
    VP_UNLOCK(f);
    if (!number)
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcusrvp: no name left for a port\n");
    return number;
}

static VP_SLOT *VpSlotOfCore(RDCUSR_PORT *port)
{
    AC_U32 i;

    for (i = 0; i < RDCUSR_VX_NAMES; i++) {
        if (VpSlots[i].Core == port && port != 0) {
            return &VpSlots[i];
        }
    }
    return 0;
}

int RdcuSrVpQueryPnp(RDCUSR_PORT *port, int stop, int query)
{
    AC_U32 f;
    VP_SLOT *s;
    int allowed = 1;

    VP_LOCK(f);
    s = VpSlotOfCore(port);
    if (s != 0) {
        allowed = !query || (!s->Session && !s->Opening);
        if (allowed) {
            if (stop)
                s->QueryStop = query;
            else
                s->QueryRemove = query;
        }
    }
    VP_UNLOCK(f);
    return allowed;
}

void RdcuSrVpChildStopped(RDCUSR_PORT *port, int removing)
{
    AC_U32 f;
    VP_SLOT *s;

    VP_LOCK(f);
    s = VpSlotOfCore(port);
    if (s) {
        s->Stopped = 1;
        s->Devnode = 0;
        if (removing)
            s->Admit = VP_ADMIT_SHUT;
    }
    VP_UNLOCK(f);
}

void RdcuSrVpChildStarted(RDCUSR_PORT *port)
{
    AC_U32 f;
    VP_SLOT *s;

    VP_LOCK(f);
    s = VpSlotOfCore(port);
    if (s) {
        s->Stopped = 0;
        s->QueryRemove = 0;
        s->QueryStop = 0;
        /* A deferred close still belongs to Left after core detach. */
        if (!s->CloseDeferred)
            s->Admit = VP_ADMIT_OPEN;
    }
    VP_UNLOCK(f);
}

void RdcuSrVpChildGone(RDCUSR_PORT *port)
{
    AC_U32 f;
    VP_SLOT *s;

    VP_LOCK(f);
    s = VpSlotOfCore(port);
    if (s != 0)
        s->Admit = VP_ADMIT_SHUT;
    VP_UNLOCK(f);
}

void RdcuSrVpLeaving(RDCUSR_PORT *port)
{
    VP_SLOT *s = VpSlotOfCore(port);
    AC_U32 f, calls;

    if (s == 0) {
        return;
    }
    VP_LOCK(f);
    s->Admit = VP_ADMIT_SHUT;
    VP_UNLOCK(f);
    for (;;) {
        VP_LOCK(f);
        calls = s->Calls;
        VP_UNLOCK(f);
        if (calls == 0) {
            break;
        }
        RdcuSrVwSleep(RDCUSR_VX_STEP_MS);
    }
}

void RdcuSrVpLeft(RDCUSR_PORT *port)
{
    VP_SLOT *s = VpSlotOfCore(port);
    AC_U32 f;
    RDCUSR_VX_PORT *p = 0;

    if (s == 0) {
        return;
    }
    VP_LOCK(f);
    s->Admit = VP_ADMIT_NONE;
    s->Core = 0;
    s->Devnode = 0;
    if (s->CloseDeferred) {
        p = s->Session;
        s->CloseDeferred = 0;
    }
    VP_UNLOCK(f);
    if (p) {
        (void)RdcuSrClose(p->Core, RDCUSR_RUN_NONE);
        UvFree(p);
        VP_LOCK(f);
        s->Session = 0;
        VP_UNLOCK(f);
    }
}

const char *RdcuSrVpName(unsigned long n, int *bound)
{
    if (n >= RDCUSR_VX_NAMES) {
        if (bound) {
            *bound = 0;
        }
        return "";
    }
    if (bound) {
        *bound = VpSlots[n].Core != 0;
    }
    return VpNames[VpSlots[n].Number];
}
#endif
