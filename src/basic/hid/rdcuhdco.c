/*
 * rdcuhdco.c (WINUSB 1.4's usbhid.c) - HID keyboard (boot protocol) and mouse / tablet (report
 * protocol with boot protocol fallback) driver.
 *
 * Changed on arrival in rdc-usb-function-drivers: src/usbhid.c in the
 * WINUSB 1.4 NT-line snapshot as it stood at 1.3, made the HID core of
 * design record 0005: a key event carries its HID usage (the set-1
 * translation is each host's), the entries for devices that are not USB
 * left out, the settings named RdcUsbHid..., the class table's entry added.
 * Each change is an edit of scripts/arrival-hid/hid-ranges.json, with its
 * reason. The file's name takes the rdcu prefix, as its include of
 * rdcuhdin.h (roadmap question 31).
 * Record 0005, section 10 (roadmap task 6.2) adds what rdc-usb-dos's
 * parity needs of WINUSB 1.2's hid.c: its precision touchpads (rdcuhdtp.c),
 * a boot mouse's wheel byte, Print Screen not repeated.
 * Record 0010 (roadmap task 6.5) adds what usb-wdm-free's absptr does for
 * absolute pointers (usb-wdm-free, commit
 * 8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b, src/hid/absptr/apcore.c and
 * usbio.c, whose notices read "SPDX-License-Identifier: GPL-2.0-or-later"
 * and "Copyright (C) 2026 Yeo Kheng Meng"): a touch screen followed
 * only while touched and a pen while in range, Confidence, the secondary
 * barrel switch, a multi-touch screen's contact followed, a transfer split
 * into its reports, the Device Mode feature, the Wacom PenPartner, a short
 * report of an absolute pointer not read.
 * Record 0005, section 10.9 adds what WINUSB 1.4-pre's NT tree
 * (src/nt/src/usbhid.c and hidparse.c, taken as it stands) does for touch
 * screens, pens and tablets that record 0010 had not brought: a second
 * digitizer of one interface, both layouts' buttons together, a touch
 * screen's tap, drag and hold, a pen's own buttons.
 * Record 0016, step 7b moves the core off the interim seam onto the
 * class-driver contract (src/include: the lower edge, the services, the
 * entries) and src/common's helpers: an instance an interface, made by
 * the class table's Attach and given its host's handle; the interrupt
 * pipe opened with the polling interval as a capability, not a changed
 * copy; the tick its instance's Deferred, asked at its next deadline; the
 * service its Work; the events given to the host's RdcuHidKeys and
 * RdcuHidPointer. The calls of a host of the seam are the glue's,
 * rdcuhdsg.c.
 * Record 0023, step 1 splits the core into its report half, fed by
 * reports (RdcuHidRpOpen and its calls; the collections of one
 * descriptor taken by kind, a report read by every collection taken that
 * has fields in it, the lights and the modes sent down through the table
 * its host gives) and its USB half, the class table, which takes one kind
 * an interface as before and sends the same requests down as class
 * requests to the interface.
 * Record 0036 adds the USB half for a minidriver, RdcuHidPassClass: its
 * instance passes its reports up whole to the HID class above it, one a
 * read, its transfer armed only while a read is asked, and runs the class's
 * output and feature reports by its Work as the USB half's class requests;
 * every answer of RdcuHidClass the same.
 */

#define RDCUHID_CONTRACT_ONLY   /* the core: the contract, not the seam (rdcuhdin.h) */
#include "rdcuhdin.h"
#include "rdcuclut.h"

#define HID_KBD         1
#define HID_MOUSE       2
#define HID_TOUCHPAD    3       /* a precision touchpad: its gestures in rdcuhdtp.c */

#define HID_REQ_SET_REPORT      0x09
#define HID_REQ_SET_IDLE        0x0A
#define HID_REQ_SET_PROTOCOL    0x0B
#define HID_REQ_GET_REPORT      0x01

/* What the seam's header gave (record 0016, step 7b): the request types (USB 2.0 9.3.1,
   Table 9-2), the descriptor types (Table 9-5; HID 1.11, 7.1), the endpoint's type
   (9.6.6) */
#define HID_RT_IN               0x80
#define HID_RT_OUT              0x00
#define HID_RT_STD              0x00
#define HID_RT_CLASS            0x20
#define HID_RT_INTERFACE        0x01
#define HID_REQ_GET_DESCRIPTOR  0x06
#define HID_DT_INTERFACE        0x04
#define HID_DT_ENDPOINT         0x05
#define HID_DT_HID              0x21
#define HID_DT_REPORT           0x22
#define HID_EP_INTERRUPT        3

/* The core's settings, their places in RdcuHidSettings */
#define HID_SET_INTERVAL        0
#define HID_SET_TOUCHHOLD       1

#define HID_RESET_WAIT_MS   2000UL  /* a reset's begin waits so long, in sleeps asked, for a holder of the pipe
                                       to settle: the storage core's MSC_RESET_WAIT_MS (record 0114) */
#define HID_RESET_TURN_MS   1UL     /* one turn's sleep asked */
#define HID_EVQ         16      /* a device's pointer events waiting for the host, in order (record 0005, section 10.9.6) */

/* a touch screen or pen of a HID interface (up to two per interface; record 0005,
   section 10.9, as WINUSB 1.4-pre's nt/src/usbhid.c, lines 16-27): the multi-touch
   contact followed (record 0010) and the touch screen's tap, drag and hold */
typedef struct _HID_DIGI {
    UCHAR   Tracking;           /* multi-touch (record 0010): a contact is followed */
    UCHAR   Seen;               /* it was in the frame being read */
    USHORT  Remaining;          /* contacts still to come in a frame of several reports */
    ULONG   TrackId;            /* its Contact Identifier, or its slot without one */
    UCHAR   Down;               /* touch screen: the finger touches */
    UCHAR   Pending;            /* touch screen: no button yet (tap, drag or hold decides) */
    UCHAR   Held;               /* touch screen: the hold was a right click, no left button */
    UCHAR   Pad;
    ULONG   DownMs;
    LONG    X0, Y0;             /* where the finger came down (0..65535) */
    LONG    X, Y;               /* the last position */
} HID_DIGI;

/* One instance: an interface bound as a keyboard, a pointer or a touchpad (record 0016,
   section 3) */
typedef struct RdcuClInst {
    RDCUCL_HOST        *Host;
    RDCUCL_DEV         *Dev;
    UCHAR               Iface;
    UCHAR               Kind;
    UCHAR               BootMode;
    UCHAR               Active;         /* a transfer is the pipe's, or its completion runs */
    UCHAR               NeedService;
    UCHAR               LedSent;
    UCHAR               Gone;
    UCHAR               Paused;
    UCHAR               Subclass;
    UCHAR               PrevButtons;
    UCHAR               Halted;         /* a completion ended in a stall: Work resets the pipe */
    UCHAR               Retrying;       /* after many errors, or an arm refused: Work arms again at RetryAt */
    UCHAR               Kept;           /* a transfer kept by the layer below: its memory is never freed */
    ULONG               ResetGen;       /* a reset's begin counts it, under the lock: what Work sent before is
                                           not taken as sent after it */
    ULONG               PipeUsers;      /* calls on the pipe made outside the lock; a reset's begin waits for
                                           none before it closes the pipe, at most HID_RESET_WAIT_MS */
    UCHAR               Stale;          /* a reset's begin closed the pipe with PipeUsers held: every holder
                                           is of before it, and none is taken and nothing armed until the
                                           last settles, which wakes Work for the arm owed (record 0114) */
    USHORT              Vendor;         /* the device's, for the log */
    USHORT              Product;
    ULONG               Errors;
    ULONG               RetryAt;
    RDCUCL_PIPE        *In;
    RDCUCL_XFER         Xfer;
    const UCHAR        *Ep;             /* the interrupt IN endpoint, in the configuration, for the restore */
    ULONG               Interval;       /* RdcUsbHidMouseInterval's bInterval; 0, the descriptor's */
    UCHAR              *Buf;
    ULONG               BufSize;
    UCHAR               Prev[8];
    HID_MOUSE_LAYOUT    Layout;
    HID_KBD_LAYOUT      Kbd;            /* report protocol keyboard (UseKbd) */
    UCHAR               UseKbd;
    UCHAR               PrevTip;
    LONG                PrevX;
    LONG                PrevY;
    LONG                RemX;
    LONG                RemY;
    struct ptp         *Ptp;            /* HID_TOUCHPAD: its own (rdcuhdtp.c) */
    HID_MOUSE_LAYOUT    Layout2;        /* a second digitizer of the interface (a pen and a touch screen) */
    UCHAR               HasLayout2;
    UCHAR               LayBtn[2];      /* the buttons each layout holds down */
    ULONG               TouchHold;      /* RdcUsbHidTouchHoldTime: a still finger's right click, ms; 0 off */
    HID_DIGI            Dg[2];          /* each layout's touch state */
    UCHAR               EvGiving;       /* a caller is giving the queue's events to the host */
    UCHAR               EvHead;
    UCHAR               EvCount;
    UCHAR               EvLost;         /* events merged into the last because the queue was full */
    UCHAR               EvBtn[HID_EVQ]; /* the buttons the host holds after each queued event */
    USB_MOUSE_EVENT     EvQ[HID_EVQ];   /* pointer events in the order their buttons were taken */
    UCHAR               RepUsage;       /* the key repeating: the instance's, under its lock */
    UCHAR               RepActive;
    ULONG               RepNext;
    ULONG               TypeDelay;      /* RdcuHidSetTypematic: ms, and repeats a second */
    ULONG               TypeRate;
    volatile ULONG      LedWanted;      /* RdcuHidSetLeds */
    UCHAR               KbdToo;         /* a keyboard taken beside the pointer or touchpad (record 0023) */
    const RDCUHID_DOWN *Down;           /* where the report half's reports go down: the USB half's, or its host's */
    void               *DownCtx;
    UCHAR               RpIds;          /* a report half's: its descriptor's input reports, numbered or not, */
    UCHAR               RpNIn;          /* how many, their IDs and their lengths in bits, by which its transfers */
    UCHAR               RpInId[HID_IN_REPORTS];     /* are split */
    USHORT              RpInBits[HID_IN_REPORTS];
    UCHAR               Pass;           /* an instance of RdcuHidPassClass: its reports passed up whole (record 0036) */
    UCHAR               Want;           /* a read asked of it: the pipe takes a transfer only then, under the lock */
    USHORT              Version;        /* the device's bcdDevice, for the class above */
    RDCUHID_PASS_DONE   PassDone;       /* the read asked, under the lock */
    void               *PassCtx;
    RDCUHID_PASS_REQ   *PassHead;       /* the requests Work runs, in order, under the lock */
    RDCUHID_PASS_REQ   *PassTail;
    UCHAR              *PassHid;        /* the HID descriptor and the report descriptor read at the attach */
    UCHAR              *PassRep;
    ULONG               PassRepLen;
    ULONG               PassOff;        /* the transfer's bytes in Buf not yet given, PassOff to PassLen; */
    ULONG               PassLen;        /* no transfer is armed while any are left, under the lock */
} HID_DEV;

/* The run of Deferred the instance's deadlines next need: the key repeating, a touchpad's
   tap, a touch screen's hold (record 0016, step 7b). The instance's lock held; asks nothing
   once the instance is gone */
static void HidAskTimer(HID_DEV *h, ULONG Now)
{
    ULONG at = 0;
    ULONG t;
    BOOLEAN due = FALSE;
    int d;

    if (h->Gone) {
        return;
    }
    if (h->RepActive) {
        at = h->RepNext;
        due = TRUE;
    }
    if (h->Ptp != NULL && ptp_due(h->Ptp, &t) && (!due || (LONG)(t - at) < 0)) {
        at = t;
        due = TRUE;
    }
    for (d = 0; d < 2; d++) {
        const HID_DIGI *s = &h->Dg[d];
        if (h->TouchHold != 0 && s->Down && s->Pending) {
            t = s->DownMs + h->TouchHold;
            if (!due || (LONG)(t - at) < 0) {
                at = t;
                due = TRUE;
            }
        }
    }
    if (due) {
        RdcuClTimerAt(h->Host, (LONG)(at - Now) > 0 ? at - Now : 0);
    }
}


static void AddKey(USB_KEY_EVENT *Ev, ULONG *N, USHORT Code, USHORT Flags)
{
    if (*N >= 48) {
        return;
    }
    Ev[*N].Usage = Code;
    Ev[*N].Flags = Flags;
    (*N)++;
}

static BOOLEAN InReport(const UCHAR *Rep, UCHAR Key)
{
    int i;

    for (i = 2; i < 8; i++) {
        if (Rep[i] == Key) {
            return TRUE;
        }
    }
    return FALSE;
}

static void KbdReport(HID_DEV *h, const UCHAR *Rep, ULONG Len)
{
    USB_KEY_EVENT ev[48];
    ULONG n = 0;
    UCHAR cur[8];
    UCHAR changed;
    BOOLEAN began = FALSE;
    int i;
    RDCUCL_TOKEN tok;

    if (Len < 3) {
        return;
    }
    RdcuClUtSet(cur, 0, sizeof(cur));
    RdcuClUtCopy(cur, Rep, Len > 8 ? 8 : Len);
    RdcuClUtLog(RDCUCL_UT_TRACE, "kbd report of %u bytes at %u ms\n", Len, RdcuClClockMs());
    changed = (UCHAR)(cur[0] ^ h->Prev[0]);
    for (i = 0; i < 8; i++) {
        if (changed & (1 << i)) {
            AddKey(ev, &n, (USHORT)(0xE0 + i), (USHORT)((cur[0] & (1 << i)) ? UKEY_MAKE : UKEY_BREAK));
        }
    }
    if (cur[2] == 0x01 || cur[3] == 0x01) {
        /* ErrorRollOver (too many keys, or a ghosting matrix): the key array means nothing, the
           modifier byte still counts - a shift let go now must not stay down */
        h->Prev[0] = cur[0];
        if (n != 0) {
            RdcuHidKeys(h->Host, ev, n);
        }
        return;
    }

    tok = RdcuClLock(h->Host);
    for (i = 2; i < 8; i++) {
        UCHAR k = h->Prev[i];
        if (k <= 3 || InReport(cur, k)) {
            continue;
        }
        if (h->RepActive && h->RepUsage == k) {
            h->RepActive = 0;
        }
        AddKey(ev, &n, k, UKEY_BREAK);
    }
    for (i = 2; i < 8; i++) {
        UCHAR k = cur[i];
        if (k <= 3 || InReport(h->Prev, k)) {
            continue;
        }
        AddKey(ev, &n, k, UKEY_MAKE);
        if (k == 0x48 || k == 0x46) {
            continue;
        }
        h->RepActive = 1;
        h->RepUsage = k;
        h->RepNext = RdcuClClockMs() + h->TypeDelay;
        began = TRUE;
    }
    RdcuClUnlock(h->Host, tok);

    /* the host told after the hold, which calls nothing of it (record 0016, section 17,
       question 480) */
    if (began) {
        RdcuHidRepeatBegins(h->Host);
    }
    RdcuClUtCopy(h->Prev, cur, 8);
    if (n != 0) {
        RdcuHidKeys(h->Host, ev, n);
    }
}

static LONG ScaleAbs(LONG v, const HID_FIELD *f)
{
    ULONG range = (ULONG)f->Max - (ULONG)f->Min;
    ULONG val;

    if (f->Max <= f->Min) {
        return 0;
    }
    if (v < f->Min) {
        v = f->Min;
    }
    if (v > f->Max) {
        v = f->Max;
    }
    val = (ULONG)v - (ULONG)f->Min;
    while (range > 65535) {
        range >>= 1;
        val >>= 1;
    }
    return (LONG)(val * 65535UL / range);
}

/* buttons 1-5 of a report (bit 0 = button 1); the buttons may come in two
   fields and need not start at button 1 */
static UCHAR HidButtons(const HID_MOUSE_LAYOUT *L, const UCHAR *Rep, ULONG Len)
{
    UCHAR b = 0;
    int f, i;

    for (f = 0; f < 2; f++) {
        const HID_FIELD *fl = f ? &L->Buttons2 : &L->Buttons;
        ULONG first = f ? L->Buttons2First : L->ButtonsFirst;
        if (!fl->Valid) {
            continue;
        }
        if (first == 0) {
            first = 1;
        }
        for (i = 0; i < fl->Count && first + i <= 5; i++) {
            if (HidGetField(Rep, Len, fl, (ULONG)i)) {
                b |= (UCHAR)(1 << (first + i - 1));
            }
        }
    }
    return b;
}

/* highest button number (up to 5) of a layout */
static ULONG HidButtonCount(const HID_MOUSE_LAYOUT *L)
{
    ULONG n = 0;
    ULONG top;

    if (L->Buttons.Valid) {
        n = (L->ButtonsFirst ? L->ButtonsFirst : 1) + L->Buttons.Count - 1;
    }
    if (L->Buttons2.Valid) {
        top = (L->Buttons2First ? L->Buttons2First : 1) + L->Buttons2.Count - 1;
        if (top > n) {
            n = top;
        }
    }
    return n > 5 ? 5 : n;
}

/* The buttons layout Li of an interface holds, B, and the event's flags for the change of
   both layouts' buttons together from those last given (a pen and a touch screen of one
   interface hold one set of buttons; WINUSB 1.4-pre, nt/src/usbhid.c, lines 296-320). Called
   with the core's lock held, which the tick's hold shares with the reports */
static USHORT BtnFlags(HID_DEV *h, int Li, UCHAR B)
{
    static const USHORT down[5] = { UMOU_LEFT_DOWN, UMOU_RIGHT_DOWN, UMOU_MIDDLE_DOWN, UMOU_B4_DOWN, UMOU_B5_DOWN };
    static const USHORT up[5] = { UMOU_LEFT_UP, UMOU_RIGHT_UP, UMOU_MIDDLE_UP, UMOU_B4_UP, UMOU_B5_UP };
    USHORT flags = 0;
    UCHAR all, diff;
    int i;

    h->LayBtn[Li] = B;
    all = (UCHAR)(h->LayBtn[0] | h->LayBtn[1]);
    diff = (UCHAR)(all ^ h->PrevButtons);
    for (i = 0; i < 5; i++) {
        if (diff & (1 << i)) {
            flags |= (all & (1 << i)) ? down[i] : up[i];
        }
    }
    h->PrevButtons = all;
    return flags;
}

/* Sums that stop at the ends of their type rather than wrap: a merge of a full queue's events
   (record 0005, section 10.9.6) */
static LONG SatAdd(LONG A, LONG B)
{
    if (B > 0 && A > 0x7FFFFFFFL - B) {
        return 0x7FFFFFFFL;
    }
    if (B < 0 && A < (-0x7FFFFFFFL - 1) - B) {
        return -0x7FFFFFFFL - 1;
    }
    return A + B;
}

static SHORT SatShort(LONG V)
{
    return (SHORT)(V > 32767 ? 32767 : V < -32768 ? -32768 : V);
}

/* A pointer event joins the device's queue, in the order its buttons were taken (BtnFlags);
   After is the buttons the host holds once it has the event. A full queue never loses the
   buttons: the event is merged into the last queued one, whose button flags become the change
   from the buttons before that event to After, its wheel and pan added, its position the
   newest when absolute and summed when relative (record 0005, section 10.9.6). Called with
   the core's lock held */
static void EvPut(HID_DEV *h, const USB_MOUSE_EVENT *E, UCHAR After)
{
    static const USHORT down[5] = { UMOU_LEFT_DOWN, UMOU_RIGHT_DOWN, UMOU_MIDDLE_DOWN, UMOU_B4_DOWN, UMOU_B5_DOWN };
    static const USHORT up[5] = { UMOU_LEFT_UP, UMOU_RIGHT_UP, UMOU_MIDDLE_UP, UMOU_B4_UP, UMOU_B5_UP };
    USB_MOUSE_EVENT *t;
    UCHAR before, diff;
    int i, k;

    if (h->EvCount < HID_EVQ) {
        k = (h->EvHead + h->EvCount) % HID_EVQ;
        h->EvQ[k] = *E;
        h->EvBtn[k] = After;
        h->EvCount++;
        return;
    }
    k = (h->EvHead + HID_EVQ - 1) % HID_EVQ;
    before = h->EvBtn[(k + HID_EVQ - 1) % HID_EVQ];     /* the full queue holds HID_EVQ, two or more */
    t = &h->EvQ[k];
    t->ButtonFlags = (USHORT)((t->ButtonFlags | E->ButtonFlags) & UMOU_WHEEL);
    diff = (UCHAR)(before ^ After);
    for (i = 0; i < 5; i++) {
        if (diff & (1 << i)) {
            t->ButtonFlags |= (After & (1 << i)) ? down[i] : up[i];
        }
    }
    t->Wheel = SatShort((LONG)t->Wheel + E->Wheel);
    t->Pan = SatShort((LONG)t->Pan + E->Pan);
    if (E->Absolute) {
        t->Absolute = 1;
        t->X = E->X;
        t->Y = E->Y;
    } else if (!t->Absolute) {
        t->X = SatAdd(t->X, E->X);
        t->Y = SatAdd(t->Y, E->Y);
    }
    h->EvBtn[k] = After;
    if (h->EvLost != 0xFF) {
        h->EvLost++;
    }
}

/* Called with the core's lock held, which it lets go: the device's queued events given to the
   host in their order, by one caller at a time and never under the lock. A caller that finds
   another giving them leaves its own to it, so the host sees the buttons change in the order
   PrevButtons did (record 0005, section 10.9.6) */
static void EvFlush(HID_DEV *h, RDCUCL_TOKEN Tok)
{
    USB_MOUSE_EVENT e;

    if (h->EvGiving) {
        RdcuClUnlock(h->Host, Tok);
        return;
    }
    h->EvGiving = 1;
    while (h->EvCount != 0) {
        e = h->EvQ[h->EvHead];
        h->EvHead = (UCHAR)((h->EvHead + 1) % HID_EVQ);
        h->EvCount--;
        RdcuClUnlock(h->Host, Tok);
        RdcuHidPointer(h->Host, &e);
        Tok = RdcuClLock(h->Host);
    }
    h->EvGiving = 0;
    RdcuClUnlock(h->Host, Tok);
}

/* An event of buttons alone, at an absolute position when Abs (WINUSB 1.4-pre's PtrButtons):
   a touch screen's tap, given before the report that lets it go */
static void PtrButtons(HID_DEV *h, int Li, UCHAR B, BOOLEAN Abs, LONG X, LONG Y)
{
    USB_MOUSE_EVENT e;
    RDCUCL_TOKEN tok;

    RdcuClUtSet(&e, 0, sizeof(e));
    e.Absolute = (UCHAR)(Abs ? 1 : 0);
    e.X = X;
    e.Y = Y;
    tok = RdcuClLock(h->Host);
    e.ButtonFlags = BtnFlags(h, Li, B);
    if (e.ButtonFlags != 0 || Abs) {
        EvPut(h, &e, h->PrevButtons);
    }
    EvFlush(h, tok);
}

/* The hold of a touch screen's finger: a right click once the finger has stayed still for
   RdcUsbHidTouchHoldTime ms (the instance's Deferred; WINUSB 1.4-pre's DigiTick,
   nt/src/usbhid.c, lines 421-448). Read under the instance's lock, the events given after
   it is let go */
static void DigiTick(HID_DEV *h, ULONG Now)
{
    USB_MOUSE_EVENT e[2];
    RDCUCL_TOKEN tok;
    BOOLEAN fire;
    UCHAR after0 = 0;
    int d;

    for (d = 0; d < 2; d++) {
        fire = FALSE;
        tok = RdcuClLock(h->Host);
        if (h->Kind == HID_MOUSE && !h->Gone && h->TouchHold != 0) {
            HID_DIGI *s = &h->Dg[d];
            if (s->Down && s->Pending && (LONG)(Now - s->DownMs) >= (LONG)h->TouchHold) {
                s->Pending = 0;
                s->Held = 1;
                RdcuClUtSet(e, 0, sizeof(e));
                e[0].ButtonFlags = BtnFlags(h, d, 2);
                after0 = h->PrevButtons;
                e[1].ButtonFlags = BtnFlags(h, d, 0);
                e[0].Absolute = e[1].Absolute = 1;
                e[0].X = e[1].X = s->X;
                e[0].Y = e[1].Y = s->Y;
                fire = TRUE;
            }
        }
        if (fire) {
            EvPut(h, &e[0], after0);
            EvPut(h, &e[1], h->PrevButtons);
            EvFlush(h, tok);        /* lets the lock go */
        } else {
            RdcuClUnlock(h->Host, tok);
        }
    }
}

#define PP_XMAX         5040    /* the PenPartner's range (Linux's wacom_features_0x00, as absptr has it) */
#define PP_YMAX         3780

/* a field wholly within a report of Len bytes, or absent */
static BOOLEAN FieldIn(const HID_FIELD *f, ULONG Len)
{
    return (BOOLEAN)(!f->Valid || (ULONG)f->Offset + (ULONG)f->Size * (f->Count ? f->Count : 1) <= Len * 8);
}

/* every field an absolute pointer reads within the report: a shorter report is not read,
   so that a field past its end is not taken as 0 (record 0010, as usb-wdm-free's absptr,
   apcore.c 521-537, 628-629) */
static BOOLEAN AbsFieldsIn(const HID_MOUSE_LAYOUT *l, ULONG Len)
{
    return (BOOLEAN)(FieldIn(&l->X, Len) && FieldIn(&l->Y, Len) && FieldIn(&l->Buttons, Len) &&
                     FieldIn(&l->Buttons2, Len) && FieldIn(&l->Wheel, Len) && FieldIn(&l->Pan, Len) &&
                     FieldIn(&l->Tip, Len) && FieldIn(&l->Barrel, Len) && FieldIn(&l->Eraser, Len) &&
                     FieldIn(&l->InRange, Len) && FieldIn(&l->Barrel2, Len) && FieldIn(&l->Confidence, Len) &&
                     FieldIn(&l->Count, Len));
}

/* A multi-touch screen (record 0010, from usb-wdm-free's absptr, apcore.c 621-714): the
   pointer follows one contact, by its Contact Identifier (by its slot without one), from
   its touch to its release; the other contacts are not read. Contact Count gives the
   slots of a report that hold contacts; a count of 0 continues a frame of several reports
   (hybrid reporting) whose first gave the total, or, with no frame in progress, means no
   contact. A contact followed and missing from a whole frame is let go at the next
   frame's start, in an event of its own. Nothing is kept from a report a field of which
   lies past its end; returns 0 for such a report */
static int TouchFollow(HID_DEV *h, int Li, const UCHAR *Rep, ULONG Len, USB_MOUSE_EVENT *E, UCHAR *Buttons)
{
    const HID_MOUSE_LAYOUT *l = Li ? &h->Layout2 : &h->Layout;
    HID_DIGI *g = &h->Dg[Li];
    ULONG valid = l->NumSlots;
    ULONG rest = g->Remaining;
    ULONG trackId = g->TrackId;
    ULONG id, cc, i;
    UCHAR tracking = g->Tracking;
    UCHAR seen = g->Seen;
    BOOLEAN newFrame = TRUE;
    BOOLEAN found = FALSE;
    BOOLEAN tip;
    LONG x = 0, y = 0;

    E->Absolute = 0;
    E->X = 0;
    E->Y = 0;
    if (l->Count.Valid) {
        if (!FieldIn(&l->Count, Len)) {
            return 0;
        }
        cc = (ULONG)HidGetField(Rep, Len, &l->Count, 0);
        if (cc > 255) {
            cc = 255;
        }
        if (cc != 0) {
            valid = cc < valid ? cc : valid;
            rest = cc - valid;
        } else if (rest != 0) {
            newFrame = FALSE;
            valid = rest < valid ? rest : valid;
            rest -= valid;
        } else {
            g->Tracking = 0;
            g->Seen = 0;
            *Buttons = 0;
            return 1;
        }
    }
    if (newFrame) {
        if (tracking && !seen) {
            for (i = 0; i < valid; i++) {
                if (!FieldIn(&l->Slot[i].Tip, Len) || !FieldIn(&l->Slot[i].Id, Len)) {
                    return 0;
                }
            }
            g->Tracking = 0;
            g->Seen = 0;
            g->Remaining = (USHORT)rest;
            *Buttons = 0;
            return 1;
        }
        seen = 0;
    }
    for (i = 0; i < valid; i++) {
        const HID_TOUCH_SLOT *s = &l->Slot[i];
        if (!FieldIn(&s->Tip, Len) || !FieldIn(&s->Id, Len) || !FieldIn(&s->Confidence, Len) ||
            !FieldIn(&s->X, Len) || !FieldIn(&s->Y, Len)) {
            return 0;
        }
        id = s->Id.Valid ? (ULONG)HidGetField(Rep, Len, &s->Id, 0) : i;
        tip = (BOOLEAN)(HidGetField(Rep, Len, &s->Tip, 0) != 0);
        if (s->Confidence.Valid && HidGetField(Rep, Len, &s->Confidence, 0) == 0) {
            tip = FALSE;
        }
        if ((tracking && id == trackId) || (!tracking && tip)) {
            seen = 1;
            if (!tip) {
                tracking = 0;
            } else {
                tracking = 1;
                trackId = id;
                found = TRUE;
                x = ScaleAbs(HidGetField(Rep, Len, &s->X, 0), &s->X);
                y = ScaleAbs(HidGetField(Rep, Len, &s->Y, 0), &s->Y);
            }
            break;
        }
    }
    g->Tracking = tracking;
    g->Seen = seen;
    g->Remaining = (USHORT)rest;
    g->TrackId = trackId;
    if (found) {
        E->Absolute = 1;
        E->X = x;
        E->Y = y;
    }
    *Buttons = (UCHAR)(tracking ? 1 : 0);
    return 1;
}

/* A touch screen's finger as a mouse (record 0005, section 10.9; WINUSB 1.4-pre,
   nt/src/usbhid.c, lines 384-415): a tap is a left click where the finger was, a finger
   that moves drags with the left button, a finger held still is a right click after
   RdcUsbHidTouchHoldTime ms (DigiTick) and gives no left button. Buttons' bit 0 is the
   touch on entry and the left button on return; E holds the finger's position while it
   touches. With the setting 0 the touch is the left button at once, as record 0010 has
   it. A lift is a lift whatever In Range says: a touch screen is followed by its touch */
static void TouchTap(HID_DEV *h, int Li, USB_MOUSE_EVENT *E, UCHAR *Buttons)
{
    HID_DIGI *s = &h->Dg[Li];
    UCHAR tip = (UCHAR)(*Buttons & 1);
    UCHAR click = 0;
    LONG cx, cy;
    RDCUCL_TOKEN tok;

    if (h->TouchHold == 0) {
        return;
    }
    tok = RdcuClLock(h->Host);
    if (tip && !s->Down) {
        s->Down = 1;
        s->Pending = 1;
        s->Held = 0;
        s->DownMs = RdcuClClockMs();
        s->X0 = E->X;
        s->Y0 = E->Y;
    }
    if (tip && s->Pending) {
        LONG mx = E->X - s->X0, my = E->Y - s->Y0;
        if (mx < 0) mx = -mx;
        if (my < 0) my = -my;
        if (mx + my > 65535 / 60) {
            s->Pending = 0;                     /* moving: a drag with the left button */
        }
    }
    if (!tip && s->Down) {
        click = s->Pending;                     /* a short tap: one left click */
        s->Down = s->Pending = s->Held = 0;
    }
    if (tip) {
        s->X = E->X;
        s->Y = E->Y;
    }
    cx = s->X;
    cy = s->Y;
    *Buttons = (UCHAR)((*Buttons & ~1) | ((tip && !s->Pending && !s->Held) ? 1 : 0));
    RdcuClUnlock(h->Host, tok);
    if (click) {
        PtrButtons(h, Li, (UCHAR)(*Buttons | 1), TRUE, cx, cy);
    }
}

/* A touch screen or a pen (record 0010, from usb-wdm-free's absptr, apcore.c 758-777):
   a touch screen's position is given only while it is touched, a pen's while it is in
   range (In Range, or a switch pressed where it has none); otherwise the position is
   kept and every button is up. Confidence 0 (a palm) is no touch; the Secondary Barrel
   Switch is the middle button. A digitizer with neither Tip Switch nor In Range is
   followed always, as before. Li is the layout the report is of: the interface's first
   pointer, or its second digitizer (record 0005, section 10.9) */
static int DigiReport(HID_DEV *h, int Li, const UCHAR *Rep, ULONG Len, USB_MOUSE_EVENT *E, UCHAR *Buttons)
{
    const HID_MOUSE_LAYOUT *l = Li ? &h->Layout2 : &h->Layout;
    BOOLEAN touch;
    BOOLEAN follow;

    if (l->NumSlots != 0) {
        if (!TouchFollow(h, Li, Rep, Len, E, Buttons)) {
            return 0;
        }
        TouchTap(h, Li, E, Buttons);
        return 1;
    }
    if (!l->Tip.Valid && !l->InRange.Valid) {
        return 1;
    }
    if (l->Barrel2.Valid && HidGetField(Rep, Len, &l->Barrel2, 0) != 0) {
        *Buttons |= 4;
    }
    touch = (BOOLEAN)((l->Tip.Valid && HidGetField(Rep, Len, &l->Tip, 0) != 0) ||
                      (l->Eraser.Valid && HidGetField(Rep, Len, &l->Eraser, 0) != 0));
    if (l->Confidence.Valid && HidGetField(Rep, Len, &l->Confidence, 0) == 0) {
        touch = FALSE;
        *Buttons &= (UCHAR)~1;
    }
    if (l->Touch && l->Tip.Valid) {
        follow = touch;
    } else if (l->InRange.Valid) {
        follow = (BOOLEAN)(touch || HidGetField(Rep, Len, &l->InRange, 0) != 0);
    } else {
        follow = (BOOLEAN)(touch || *Buttons != 0);
    }
    if (!follow) {
        E->Absolute = 0;
        E->X = 0;
        E->Y = 0;
        *Buttons = 0;
    }
    if (l->Touch && l->Tip.Valid) {
        TouchTap(h, Li, E, Buttons);
    }
    return 1;
}

/* The Wacom PenPartner's reports in its tablet mode (record 0010, from usb-wdm-free's
   absptr, apcore.c 592-619, its facts from Linux's wacom_penpartner_irq): byte 0 the
   report ID, X in bytes 1-2 and Y in 3-4, byte 5 bit 0x40 the side switch, byte 6 the
   pressure, signed. Report 1 with bit 0x80 of byte 5 clear: the pen has left, the
   position kept and every button up; report 1 touches above -127, report 2 above -80.
   Returns 0 for any other report (the four bytes of its mouse mode) */
static int PenPartnerReport(const UCHAR *Rep, ULONG Len, USB_MOUSE_EVENT *E, UCHAR *Buttons)
{
    ULONG x, y;
    signed char press;
    UCHAR status;
    UCHAR b = 0;

    if (Len < 7 || (Rep[0] != 1 && Rep[0] != 2)) {
        return 0;
    }
    x = Rep[1] | ((ULONG)Rep[2] << 8);
    y = Rep[3] | ((ULONG)Rep[4] << 8);
    status = Rep[5];
    press = (signed char)Rep[6];
    E->Absolute = 0;
    E->X = 0;
    E->Y = 0;
    if (Rep[0] == 1 && !(status & 0x80)) {
        *Buttons = 0;
        return 1;
    }
    if (Rep[0] == 1 ? press > -127 : press > -80) {
        b |= 1;
    }
    if (status & 0x40) {
        b |= 2;
    }
    if (x > PP_XMAX) {
        x = PP_XMAX;
    }
    if (y > PP_YMAX) {
        y = PP_YMAX;
    }
    E->Absolute = 1;
    E->X = (LONG)(x * 65535UL / PP_XMAX);
    E->Y = (LONG)(y * 65535UL / PP_YMAX);
    *Buttons = b;
    return 1;
}
static void MouseReport(HID_DEV *h, const UCHAR *Rep, ULONG Len)
{
    USB_MOUSE_EVENT e;
    UCHAR buttons = 0;
    RDCUCL_TOKEN tok;
    int li = 0;                         /* the layout the report is of: 1, the second digitizer */

    RdcuClUtSet(&e, 0, sizeof(e));
    if (h->BootMode) {
        if (Len < 3) {
            return;
        }
        /* bits 3 and 4 are buttons 4 and 5 on the mice that have them (the
           boot report leaves bits 3-7 to the device) */
        buttons = (UCHAR)(Rep[0] & 0x1F);
        /* signed char, not CHAR: a compiler may make plain char unsigned */
        e.X = (signed char)Rep[1];
        e.Y = (signed char)Rep[2];
        /* a fourth byte is the wheel on the boot mice that report one (HID 1.11,
           appendix B.2, leaves the bytes after the third to the device) */
        if (Len >= 4) {
            e.Wheel = (signed char)Rep[3];
        }
    } else {
        HID_MOUSE_LAYOUT *l = &h->Layout;
        if (l->UsesIds) {
            if (Len < 1) {
                return;
            }
            if (Rep[0] != l->ReportId) {
                if (!h->HasLayout2 || Rep[0] != h->Layout2.ReportId) {
                    return;
                }
                l = &h->Layout2;
                li = 1;
            }
            Rep++;
            Len--;
        }
        buttons = HidButtons(l, Rep, Len);
        if (l->Kind == HID_PTR_DIGITIZER) {
            if (l->Tip.Valid) {
                buttons &= 0x1E;        /* a pen's own buttons beyond the tip: the tip is the left one */
            }
            if (l->Tip.Valid && HidGetField(Rep, Len, &l->Tip, 0)) {
                buttons |= 1;
            }
            if (l->Barrel.Valid && HidGetField(Rep, Len, &l->Barrel, 0)) {
                buttons |= 2;
            }
            if (l->Eraser.Valid && HidGetField(Rep, Len, &l->Eraser, 0)) {
                buttons |= 2;
            }
        }
        if (l->Kind == HID_PTR_TOUCHPAD) {
            /* finger position to relative motion while the finger is down */
            LONG x = HidGetField(Rep, Len, &l->X, 0);
            LONG y = HidGetField(Rep, Len, &l->Y, 0);
            UCHAR tip = (UCHAR)(l->Tip.Valid ? (HidGetField(Rep, Len, &l->Tip, 0) != 0) : 1);
            LONG range = l->X.Max - l->X.Min;
            if (x < l->X.Min) x = l->X.Min;
            if (x > l->X.Max) x = l->X.Max;
            if (y < l->Y.Min) y = l->Y.Min;
            if (y > l->Y.Max) y = l->Y.Max;
            if (tip && h->PrevTip && range > 0) {
                LONG dx = (x - h->PrevX) * 1600 + h->RemX;
                LONG dy = (y - h->PrevY) * 1600 + h->RemY;
                e.X = dx / range;
                e.Y = dy / range;
                h->RemX = dx - e.X * range;
                h->RemY = dy - e.Y * range;
            } else {
                h->RemX = h->RemY = 0;
            }
            h->PrevTip = tip;
            h->PrevX = x;
            h->PrevY = y;
        } else if (l->X.Relative) {
            e.X = HidGetField(Rep, Len, &l->X, 0);
            e.Y = HidGetField(Rep, Len, &l->Y, 0);
        } else {
            if (!AbsFieldsIn(l, Len)) {
                return;
            }
            e.Absolute = 1;
            e.X = ScaleAbs(HidGetField(Rep, Len, &l->X, 0), &l->X);
            e.Y = ScaleAbs(HidGetField(Rep, Len, &l->Y, 0), &l->Y);
            if (l->Kind == HID_PTR_PENPARTNER && !PenPartnerReport(Rep, Len, &e, &buttons)) {
                return;
            }
            if (l->Kind == HID_PTR_DIGITIZER && !DigiReport(h, li, Rep, Len, &e, &buttons)) {
                return;
            }
        }
        if (l->Wheel.Valid) {
            e.Wheel = (SHORT)HidGetField(Rep, Len, &l->Wheel, 0);
        }
        if (l->Pan.Valid) {
            e.Pan = (SHORT)HidGetField(Rep, Len, &l->Pan, 0);
        }
    }
    /* the buttons of both pointers of the interface together (a pen and a touch screen),
       under the lock the tick's hold of a touch screen shares */
    if (e.Wheel != 0) {
        e.ButtonFlags |= UMOU_WHEEL;
    }
    tok = RdcuClLock(h->Host);
    e.ButtonFlags |= BtnFlags(h, li, buttons);
    if (e.ButtonFlags != 0 || e.X != 0 || e.Y != 0 || e.Absolute || e.Pan != 0) {
        EvPut(h, &e, h->PrevButtons);
    }
    EvFlush(h, tok);       /* lets the lock go */
}

/* A report read by the keyboard of a report-protocol layout: of another ID it gives nothing */
static void KbdOf(HID_DEV *h, const UCHAR *Rep, ULONG Len)
{
    UCHAR boot[8];

    if (HidKbdToBoot(&h->Kbd, Rep, Len, boot)) {
        KbdReport(h, boot, 8);
    }
}

/* One report read by every collection taken that has fields in it: the pointer's, then a
   keyboard taken beside it, each by the offsets of the whole descriptor (record 0023,
   section 2.2) */
static void PtrReport(HID_DEV *h, const UCHAR *Rep, ULONG Len)
{
    MouseReport(h, Rep, Len);
    if (h->KbdToo) {
        KbdOf(h, Rep, Len);
    }
}

/* A transfer may hold more than one report: a report that fills its packets does not end
   it (HID 1.11, 8.4). It is split at the reports' lengths by the descriptor and each read
   on its own; the first may be short and is read as it is, a later one cut off at the end
   of the transfer is dropped, and an ID no input report has ends the walk (record 0010,
   from usb-wdm-free's absptr, its usbio.c 360-377) */
static void MouseReports(HID_DEV *h, const UCHAR *Buf, ULONG Len)
{
    ULONG off = 0, n;

    if (h->BootMode || h->Layout.NIn == 0) {
        PtrReport(h, Buf, Len);
        return;
    }
    while (off < Len && (n = HidMouseInBytes(&h->Layout, Buf + off, Len - off)) != 0) {
        if (n > Len - off) {
            if (off != 0) {
                break;
            }
            n = Len;
        }
        PtrReport(h, Buf + off, n);
        off += n;
    }
}

/* One transfer's reports given to what the instance took (record 0023, section 2.2): the
   USB half's, from its completion, and the report half's, from RdcuHidRpInput. A keyboard in
   report protocol is read by its layout; in the boot protocol, the USB half's alone, as it
   comes */
static void HidFeed(HID_DEV *h, const UCHAR *Buf, ULONG Len)
{
    if (h->Kind == HID_KBD && h->UseKbd) {
        KbdOf(h, Buf, Len);
    } else if (h->Kind == HID_KBD) {
        KbdReport(h, Buf, Len);
    } else if (h->Kind == HID_TOUCHPAD) {
        ptp_input(h->Ptp, Buf, Len);
        if (h->KbdToo) {
            KbdOf(h, Buf, Len);
        }
    } else {
        MouseReports(h, Buf, Len);
    }
}
static void HidArm(HID_DEV *h, BOOLEAN FromDone);

static ULONG RpInBytes(const HID_DEV *h, const UCHAR *Rep, ULONG Avail);
static RDCUCL_STATUS HidArm2(HID_DEV *h, BOOLEAN FromDone);
#define HID_GIVE_MORE   ((RDCUCL_STATUS)1)  /* HidArm2: a minidriver's read is asked and a report of the last
                                               transfer is left, Active kept for its giver */

/* A minidriver's instance (record 0036), by the one that holds Active (the completion, or a
   read asked with a report left): while a read is asked and the last transfer has a report
   left, the read ended and the next report given to it, the lock not held. The transfer split
   as a report half's (RdcuHidRpInput): the first report may be short and is given as it is, a
   later one cut off at the end is dropped, an ID of no input report ends the walk; with no
   input report known, the transfer is one report */
static void HidPassGive(HID_DEV *h)
{
    RDCUCL_TOKEN tok;
    RDCUHID_PASS_DONE done;
    void *ctx;
    ULONG off, avail, n;

    for (;;) {
        tok = RdcuClLock(h->Host);
        if (!h->Want || h->PassDone == NULL || h->PassOff >= h->PassLen || h->Gone || h->Paused) {
            RdcuClUnlock(h->Host, tok);
            return;
        }
        off = h->PassOff;
        avail = h->PassLen - off;
        n = h->RpNIn != 0 ? RpInBytes(h, h->Buf + off, avail) : avail;
        if (n > avail && off == 0) {
            n = avail;
        }
        if (n == 0 || n > avail) {
            h->PassOff = h->PassLen = 0;
            RdcuClUnlock(h->Host, tok);
            return;
        }
        h->PassOff = off + n;
        if (h->PassOff >= h->PassLen) {
            h->PassOff = h->PassLen = 0;
        }
        done = h->PassDone;
        ctx = h->PassCtx;
        h->PassDone = NULL;
        h->PassCtx = NULL;
        h->Want = 0;
        RdcuClUnlock(h->Host, tok);
        /* Buf is not given to the pipe again while Active is held, so the bytes stand until
           Done returns */
        done(ctx, h->Buf + off, n);
    }
}

/* The giver's loop: the reports given while reads are asked, then the transfer armed again
   for a read asked with nothing left, or Active let go */
static void HidPassPump(HID_DEV *h)
{
    do {
        HidPassGive(h);
    } while (HidArm2(h, TRUE) == HID_GIVE_MORE);
}

/* The interrupt pipe's completion (rdcuclle.h: deferred, or a wait of the layer below that
   runs completions; lock not held). Active stays set while it runs, so that Work arms no
   second transfer beside the one it gives the pipe again. A transfer cancelled (a drain, a
   reset of the device by a peer) or refused is no error; one that stalled has the pipe
   reset in Work, the one status that halts it (record 0016, section 3) */
static void HidDone(RDCUCL_XFER *X)
{
    HID_DEV *h = (HID_DEV *)X->Context;
    RDCUCL_TOKEN tok;
    RDCUCL_STATUS st;
    BOOLEAN gone;

    tok = RdcuClLock(h->Host);
    gone = (BOOLEAN)(h->Gone || h->Paused);
    if (gone) {
        h->Active = 0;
    }
    RdcuClUnlock(h->Host, tok);
    if (gone) {
        return;
    }
    if (X->Status == RDCUCL_OK) {
        h->Errors = 0;
        if (h->Pass) {
            /* a minidriver's: the transfer's reports given, Active held until none is left
               for a read asked (record 0036) */
            tok = RdcuClLock(h->Host);
            if (h->Gone || h->Paused) {
                /* a reset or the detach began since the look above: its reports are dropped
                   with the ones the reset's begin dropped */
                h->Active = 0;
                RdcuClUnlock(h->Host, tok);
                return;
            }
            h->PassOff = 0;
            h->PassLen = X->Actual;
            RdcuClUnlock(h->Host, tok);
            HidPassPump(h);
            return;
        }
        if (X->Actual != 0) {
            HidFeed(h, h->Buf, X->Actual);
            tok = RdcuClLock(h->Host);
            HidAskTimer(h, RdcuClClockMs());
            RdcuClUnlock(h->Host, tok);
        }
        HidArm(h, TRUE);
        return;
    }
    /* the status read before Active is cleared: from then on the transfer is Work's to give
       again */
    st = X->Status;
    tok = RdcuClLock(h->Host);
    if (st != RDCUCL_E_GONE) {
        if (st != RDCUCL_E_CANCELLED) {
            h->Errors++;
        }
        if (st == RDCUCL_E_STALL) {
            h->Halted = 1;
        }
        h->NeedService = 1;
    }
    h->Active = 0;
    RdcuClUnlock(h->Host, tok);
    if (st != RDCUCL_E_GONE) {
        RdcuClWakeWork(h->Host);
    }
}

/* A holder of the pipe (PipeUsers) settled, the lock held: TRUE when a reset began since it
   took the pipe at gen, so that what it did belongs to the pipe that reset closed. The last
   holder to settle after a reset's begin stopped waiting for it ends Stale (record 0114) */
static BOOLEAN HidUserDone(HID_DEV *h, ULONG gen)
{
    h->PipeUsers--;
    if (h->PipeUsers == 0) {
        h->Stale = 0;
    }
    return (BOOLEAN)(h->ResetGen != gen);
}

/* The transfer given to the pipe: from Work (FromDone FALSE, Active clear) or from the
   completion (FromDone TRUE, Active still set); none once a transfer was kept (record 0016,
   section 4: a dead instance sends nothing), nor for a minidriver's instance with no read
   asked or a report of its last transfer left; from its giver, HID_GIVE_MORE when a read was
   asked meanwhile with a report left (record 0036). Refused, Active is cleared and, from the
   completion, Work asked to arm again (a pipe being drained refuses it: Work arms only an
   instance neither gone nor paused). The pipe is taken under the lock and counted in
   PipeUsers until the submit returns, so that a peer's reset does not close it meanwhile.
   A submit that a reset began inside or beside, its begin's wait ended with it still held
   (a host with no thread, the submit parked beneath the reset; record 0114), finds the reset
   count moved on its return: nothing restored was armed while it was held (Stale), so the
   Active it set is its own and is cleared, and Work is asked for the arm owed. Returns the
   submit's status, RDCUCL_OK when nothing was to be armed or the submit crossed a reset */
static RDCUCL_STATUS HidArm2(HID_DEV *h, BOOLEAN FromDone)
{
    RDCUCL_TOKEN tok;
    RDCUCL_STATUS r;
    RDCUCL_PIPE *pipe;
    ULONG gen;
    BOOLEAN crossed;

    tok = RdcuClLock(h->Host);
    if (FromDone && h->Pass && h->Want && h->PassDone != NULL && h->PassLen != 0 && !h->Gone &&
        !h->Paused) {
        /* a read asked while its giver let the lock go: Active kept, the next report given */
        RdcuClUnlock(h->Host, tok);
        return HID_GIVE_MORE;
    }
    if ((h->Active && !FromDone) || h->Gone || h->Paused || h->Kept || h->Stale || h->In == NULL ||
        (h->Pass && (!h->Want || h->PassLen != 0))) {
        if (FromDone) {
            h->Active = 0;
        }
        RdcuClUnlock(h->Host, tok);
        return RDCUCL_OK;
    }
    h->Active = 1;
    h->PipeUsers++;
    gen = h->ResetGen;
    pipe = h->In;
    RdcuClUnlock(h->Host, tok);
    RdcuClUtSet(&h->Xfer, 0, sizeof(h->Xfer));
    h->Xfer.Pipe = pipe;
    h->Xfer.Buffer = h->Buf;
    h->Xfer.Length = h->BufSize;
    h->Xfer.Flags = RDCUCL_XF_SHORT_OK;
    h->Xfer.Complete = HidDone;
    h->Xfer.Context = h;
    r = RdcuClXferSubmit(&h->Xfer);
    tok = RdcuClLock(h->Host);
    crossed = HidUserDone(h, gen);
    if (r != RDCUCL_OK || crossed) {
        h->Active = 0;
    }
    RdcuClUnlock(h->Host, tok);
    if (crossed) {
        RdcuClWakeWork(h->Host);
        return RDCUCL_OK;
    }
    if (r != RDCUCL_OK) {
        if (FromDone) {
            RdcuClWakeWork(h->Host);
        }
    }
    return r;
}

static void HidArm(HID_DEV *h, BOOLEAN FromDone)
{
    (void)HidArm2(h, FromDone);
}

/* A class request to the interface, its data OUT (USB 2.0 9.3; HID 1.11, 7.2) */
static RDCUCL_STATUS HidControl(RDCUCL_DEV *Dev, UCHAR Type, UCHAR Req, USHORT Value, UCHAR Iface, USHORT Len,
                                void *Data, ULONG Ms, ULONG *Got)
{
    UCHAR setup[8];
    ULONG got = 0;
    RDCUCL_STATUS r;

    setup[0] = Type;
    setup[1] = Req;
    RdcuClUtPut16(setup + 2, Value);
    RdcuClUtPut16(setup + 4, Iface);
    RdcuClUtPut16(setup + 6, Len);
    r = RdcuClDevControl(Dev, setup, Data, Len, Ms, &got);
    if (Got != NULL) {
        *Got = got;
    }
    return r;
}

static RDCUCL_STATUS HidClassReq(RDCUCL_DEV *Dev, UCHAR Req, USHORT Value, UCHAR Iface, USHORT Len, void *Data)
{
    return HidControl(Dev, HID_RT_OUT | HID_RT_CLASS | HID_RT_INTERFACE, Req, Value, Iface, Len, Data, 1000, NULL);
}

/* A precision touchpad put in touchpad mode (Input Mode 3) and its surface and button
   reported (Selective Reporting): feature reports of its configuration collection, at
   attach and again after a device reset, which puts it back in mouse mode; as WINUSB's
   hid_probe sends them (hid.c 481-486), the Button Switch in a report of its own
   where it is not in the Surface Switch's (record 0005, section 10.6) */
static void PtpSetMode(HID_DEV *h)
{
    UCHAR fr[16];
    int w, fl;

    for (w = 0; w < 3; w++) {
        fl = ptp_feature(h->Ptp, w, fr, sizeof(fr));
        if (fl > 0) {
            (void)h->Down->FeatureSet(h->DownCtx, fr[0], fr[0] ? fr : fr + 1, (ULONG)(fr[0] ? fl : fl - 1));
        }
    }
}

/* The Wacom PenPartner put in its tablet mode (record 0010, from usb-wdm-free's absptr,
   usbio.c 410-439, its facts from Linux's wacom_set_device_mode): feature report 2 written
   with 02 02 and read back, up to three tries while the write fails or the answer is not
   mode 2. A write that went through but was never confirmed is taken (an emulated tablet
   answers GET_REPORT with its input report); one that never went through is not, as the
   tablet is then still in its mouse mode */
static RDCUCL_STATUS PenPartnerMode(RDCUCL_DEV *Dev, UCHAR Iface)
{
    UCHAR d[2];
    UCHAR a[2];
    ULONG got;
    int t;
    int sent = 0;

    for (t = 0; t < 3; t++) {
        d[0] = 0x02;
        d[1] = 0x02;
        if (HidClassReq(Dev, HID_REQ_SET_REPORT, 0x0302, Iface, 2, d) != RDCUCL_OK) {
            continue;
        }
        sent = 1;
        got = 0;
        a[0] = a[1] = 0;
        if (HidControl(Dev, HID_RT_IN | HID_RT_CLASS | HID_RT_INTERFACE, HID_REQ_GET_REPORT, 0x0302, Iface, 2, a,
                       1000, &got) == RDCUCL_OK && got >= 2 && a[1] == 0x02) {
            return RDCUCL_OK;
        }
    }
    return sent ? RDCUCL_OK : RDCUCL_E_IO;
}

/* A digitizer's Device Mode feature report read, made to ask for multi-input and sent
   back, so that the device sends its digitizer's reports and not its mouse's (record
   0010, from usb-wdm-free's absptr, usbio.c 441-463); any failure leaves the device as
   it is. A device that leaves the ID byte's value out of its answer has it put back.
   The report, up to 255 bytes and its ID as absptr takes it (HidDevModeLength), is read
   into memory allocated here in work context, not onto the stack */
static void DigiSetMode(HID_DEV *h)
{
    const HID_MOUSE_LAYOUT *L = &h->Layout;
    ULONG n = HidDevModeLength(L);
    ULONG got = 0;
    UCHAR id = (UCHAR)(L->UsesIds ? L->DevMode.ReportId : 0);
    UCHAR *fr;

    if (n == 0) {
        return;
    }
    fr = (UCHAR *)RdcuClMemAlloc(n);
    if (fr == NULL) {
        return;
    }
    RdcuClUtSet(fr, 0, n);
    if (h->Down->FeatureGet(h->DownCtx, id, fr, n, &got) == RDCUCL_OK && got == n) {
        if (L->UsesIds) {
            fr[0] = L->DevMode.ReportId;
        }
        if (HidDevModeApply(L, fr, n)) {
            (void)h->Down->FeatureSet(h->DownCtx, id, fr, n);
        }
    }
    RdcuClMemFree(fr);
}

/* The modes, in order, each as the core sets it (record 0023, section 2.2): a touchpad's
   written with no read, a digitizer's Device Mode read whole, changed and written back */
static void HidModes(HID_DEV *h)
{
    if (h->Kind == HID_TOUCHPAD) {
        PtpSetMode(h);
    }
    if (h->Kind == HID_MOUSE && h->Layout.DevModeValid) {
        DigiSetMode(h);
    }
}

/* The lock state sent down as the keyboard's output report: by its layout in report
   protocol, the one byte of the boot protocol's otherwise (HID 1.11, appendix B.1) */
static void HidLeds(HID_DEV *h, UCHAR Leds)
{
    UCHAR rep[8];
    ULONG n;

    if (h->UseKbd) {
        n = HidKbdLedReport(&h->Kbd, Leds, rep, sizeof(rep));
        if (n != 0) {
            (void)h->Down->Output(h->DownCtx, (UCHAR)(h->Kbd.UsesIds ? h->Kbd.LedId : 0), rep, n);
        }
    } else {
        (void)h->Down->Output(h->DownCtx, 0, &Leds, 1);
    }
}

/* The USB half's way down (record 0023, section 2.2): each report as a class request to the
   interface (HID 1.11, 7.2.1 and 7.2.2: SET_REPORT and GET_REPORT, the report's type in the
   high byte of wValue, output 2 and feature 3, its ID in the low byte) */
static RDCUCL_STATUS HidUsbOutput(void *Ctx, UCHAR Id, const UCHAR *Data, ULONG Len)
{
    HID_DEV *h = (HID_DEV *)Ctx;

    return HidClassReq(h->Dev, HID_REQ_SET_REPORT, (USHORT)(0x0200 | Id), h->Iface, (USHORT)Len, (void *)Data);
}

static RDCUCL_STATUS HidUsbFeatureGet(void *Ctx, UCHAR Id, UCHAR *Data, ULONG Room, ULONG *Got)
{
    HID_DEV *h = (HID_DEV *)Ctx;

    return HidControl(h->Dev, HID_RT_IN | HID_RT_CLASS | HID_RT_INTERFACE, HID_REQ_GET_REPORT, (USHORT)(0x0300 | Id),
                      h->Iface, (USHORT)Room, Data, 1000, Got);
}

static RDCUCL_STATUS HidUsbFeatureSet(void *Ctx, UCHAR Id, const UCHAR *Data, ULONG Len)
{
    HID_DEV *h = (HID_DEV *)Ctx;

    return HidClassReq(h->Dev, HID_REQ_SET_REPORT, (USHORT)(0x0300 | Id), h->Iface, (USHORT)Len, (void *)Data);
}

static const RDCUHID_DOWN HidUsbDown = { HidUsbOutput, HidUsbFeatureGet, HidUsbFeatureSet };

/* The interrupt pipe, opened at attach and again by the restore: one transfer of the
   buffer's size, at the interval RdcUsbHidMouseInterval asks for or the descriptor's
   (RDCUCL_PIPE_CAPS.Interval; record 0016, section 1, fact 1). The layer below opens
   the endpoint at that interval itself, so no changed copy of the descriptor is made */
static RDCUCL_STATUS HidOpenIn(HID_DEV *h)
{
    RDCUCL_PIPE_CAPS caps;

    caps.Transfers = 1;
    caps.MaxLength = h->BufSize < 8 ? 8 : h->BufSize;
    caps.MaxPackets = 0;
    caps.Interval = h->Interval;
    return RdcuClPipeOpen(h->Dev, h->Ep, &caps, &h->In);
}

/* The interface's descriptor in the configuration, the first with its number; the walk
   begins at the configuration's first descriptor */
static const UCHAR *HidFindIf(const RDCUCL_DEV_INFO *Info, ULONG Ifn)
{
    const UCHAR *end = Info->Config + Info->ConfigLength;
    const UCHAR *d;

    if (Info->Config == NULL || Info->ConfigLength < 9 || Info->Config[0] < 2 || Info->Config[0] > Info->ConfigLength) {
        return NULL;
    }
    for (d = Info->Config; d != NULL; d = RdcuClUtNextDesc(d, end)) {
        if (d[0] >= 9 && d[1] == HID_DT_INTERFACE && d[2] == Ifn) {
            return d;
        }
    }
    return NULL;
}

/* What a report descriptor gives the core (record 0023, section 2.2), read before the instance
   is made: its touchpad or its pointer, with a second digitizer, and its keyboard */
typedef struct HidTakeS {
    UCHAR               Kind;           /* the first kind taken: HID_TOUCHPAD, HID_MOUSE, HID_KBD; 0, none */
    UCHAR               UseKbd;         /* a keyboard by its layout */
    UCHAR               KbdToo;         /* that keyboard beside the touchpad or pointer */
    UCHAR               Has2;
    struct ptp         *Ptp;
    HID_MOUSE_LAYOUT    Layout;
    HID_MOUSE_LAYOUT    Layout2;
    HID_KBD_LAYOUT      Kbd;
} HID_TAKE;

/* Each collection the core serves among Kinds (RDCUHID_K_*) taken of the whole descriptor, in
   the order the USB half has always tried them: a touchpad the host allows, else a pointer
   with a second digitizer, then a keyboard, which RDCUHID_K_ONE takes only when nothing else
   was. Returns RDCUCL_E_NOMEM when a parser had no memory, with nothing kept; else the
   parsers' last answer, T->Kind telling what was taken */
static int HidTake(RDCUCL_HOST *Host, const UCHAR *Desc, ULONG Len, ULONG Kinds, HID_TAKE *T)
{
    int pr = RDCUCL_OK;

    if ((Kinds & RDCUHID_K_TOUCHPAD) && ptp_is_touchpad(Desc, (int)Len) && RdcuHidPadAllowed(Host) &&
        (T->Ptp = ptp_new(Desc, (int)Len, &pr, Host)) != NULL) {
        T->Kind = HID_TOUCHPAD;
    } else if ((Kinds & RDCUHID_K_POINTER) && pr != RDCUCL_E_NOMEM &&
               (pr = HidParseMouse(Desc, Len, &T->Layout)) == RDCUCL_OK) {
        T->Kind = HID_MOUSE;
        pr = HidParseMouse2(Desc, Len, &T->Layout, &T->Layout2);
        T->Has2 = (UCHAR)(pr == RDCUCL_OK);
    }
    if ((Kinds & RDCUHID_K_KEYBOARD) && pr != RDCUCL_E_NOMEM && (T->Kind == 0 || !(Kinds & RDCUHID_K_ONE)) &&
        HidParseKeyboard(Desc, Len, &T->Kbd) == RDCUCL_OK) {
        if (T->Kind == 0) {
            T->Kind = HID_KBD;
        } else {
            T->KbdToo = 1;
        }
        T->UseKbd = 1;
    }
    if (pr == RDCUCL_E_NOMEM) {
        T->Kind = 0;            /* no touchpad was made: ptp_new answers NULL with no memory */
    }
    return pr;
}

/* The instance's state from what was taken, its defaults, and its way down; both halves */
static void HidInit(HID_DEV *h, RDCUCL_HOST *Host, const HID_TAKE *T, const RDCUHID_DOWN *Down, void *DownCtx)
{
    h->Host = Host;
    h->Kind = T->Kind;
    h->Layout = T->Layout;
    if (T->Has2) {
        h->Layout2 = T->Layout2;
        h->HasLayout2 = 1;
    }
    /* RdcUsbHidTouchHoldTime: a touch screen's finger held still this many ms is a right
       click; 0, the touch is the left button at once (record 0005, section 10.9) */
    if (T->Kind != HID_MOUSE || RdcuClConfigGet(Host, HID_SET_TOUCHHOLD, &h->TouchHold) != RDCUCL_OK) {
        h->TouchHold = T->Kind == HID_MOUSE ? 900 : 0;
    }
    h->Kbd = T->Kbd;
    h->UseKbd = T->UseKbd;
    h->KbdToo = T->KbdToo;
    h->Ptp = T->Ptp;
    h->LedSent = 0xFF;
    h->TypeDelay = 500;
    h->TypeRate = 30;
    h->Down = Down;
    h->DownCtx = DownCtx;
}

static RDCUCL_STATUS HidClAttach(RDCUCL_HOST *Host, RDCUCL_DEV *Dev, ULONG Ifn, RDCUCL_INST **Inst)
{
    RDCUCL_DEV_INFO info;
    const UCHAR *If;
    const UCHAR *End;
    const UCHAR *hd;
    const UCHAR *ep;
    UCHAR sub;
    UCHAR proto;
    UCHAR iface;
    USHORT vid, pid;
    ULONG maxc = 0;
    ULONG mp;
    HID_DEV *h;
    HID_TAKE t;
    UCHAR boot = 0;
    RDCUCL_STATUS r;

    *Inst = NULL;
    if (RdcuClDevInfo(Dev, &info) != RDCUCL_OK || (If = HidFindIf(&info, Ifn)) == NULL) {
        return RDCUCL_E_PARAM;
    }
    End = info.Config + info.ConfigLength;
    hd = RdcuClUtFindDesc(If, End, HID_DT_HID);
    ep = If;
    sub = If[6];
    proto = If[7];
    iface = If[2];
    vid = RdcuClUtGet16(info.Device + 8);
    pid = RdcuClUtGet16(info.Device + 10);
    if (RdcuClDevQuery(Dev, RDCUCL_Q_MAX_CONTROL, &maxc) != RDCUCL_OK || maxc > 0xFFFF) {
        maxc = 0xFFFF;
    }
    while ((ep = RdcuClUtFindDesc(ep, End, HID_DT_ENDPOINT)) != NULL) {
        if ((ep[3] & 3) == HID_EP_INTERRUPT && (ep[2] & 0x80)) {
            break;
        }
    }
    if (ep == NULL) {
        return RDCUCL_E_PARAM;
    }
    RdcuClUtSet(&t, 0, sizeof(t));

    if (vid == 0x056A && pid == 0x0000) {
        /* the Wacom PenPartner: its tablet mode is its own protocol, no report descriptor is read */
        t.Kind = HID_MOUSE;
        t.Layout.Kind = HID_PTR_PENPARTNER;
    } else
    if (sub == 1 && proto == 1) {
        t.Kind = HID_KBD;
        boot = 1;
    } else {
        USHORT rlen = 0;
        if (hd != NULL && hd[0] >= 9 && hd[6] == HID_DT_REPORT) {
            rlen = RdcuClUtGet16(hd + 7);
        }
        if (rlen != 0 && rlen <= maxc) {
            UCHAR *desc = (UCHAR *)RdcuClMemAlloc(rlen);
            ULONG got = 0;
            if (desc != NULL) {
                int pr = RDCUCL_OK;     /* the parsers' answer: RDCUCL_E_NOMEM fails the attach */
                r = HidControl(Dev, HID_RT_IN | HID_RT_STD | HID_RT_INTERFACE, HID_REQ_GET_DESCRIPTOR,
                               HID_DT_REPORT << 8, iface, rlen, desc, 1000, &got);
                if (r == RDCUCL_OK) {
                    /* the USB half's choice of one kind an interface */
                    pr = HidTake(Host, desc, got, RDCUHID_K_ALL | RDCUHID_K_ONE, &t);
                }
                RdcuClMemFree(desc);
                if (pr == RDCUCL_E_NOMEM) {
                    RdcuClUtLog(RDCUCL_UT_ERR, "hid %04x:%04x interface %u: no memory to read its report descriptor\n",
                                vid, pid, iface);
                    return RDCUCL_E_NOMEM;
                }
            }
        }
        if (t.Kind == 0 && sub == 1 && proto == 2) {
            t.Kind = HID_MOUSE;
            boot = 1;
        }
    }
    if (t.Kind == 0) {
        RdcuClUtLog(RDCUCL_UT_INFO, "hid %04x:%04x interface %u (%u/%u) not supported\n", vid, pid, iface, sub, proto);
        return RDCUCL_E_PARAM;
    }

    h = (HID_DEV *)RdcuClMemAlloc(sizeof(HID_DEV));
    if (h == NULL) {
        ptp_free(t.Ptp);
        return RDCUCL_E_NOMEM;
    }
    HidInit(h, Host, &t, &HidUsbDown, h);
    h->Dev = Dev;
    h->Iface = iface;
    h->BootMode = boot;
    h->Subclass = sub;
    h->Vendor = vid;
    h->Product = pid;
    h->Ep = ep;

    if (sub == 1) {
        r = HidClassReq(Dev, HID_REQ_SET_PROTOCOL, (USHORT)(boot ? 0 : 1), iface, 0, NULL);
        if (r != RDCUCL_OK) {
            RdcuClUtLog(RDCUCL_UT_DBG, "hid %04x:%04x interface %u: SET_PROTOCOL failed (%d)\n", vid, pid, iface, r);
        }
    }
    HidClassReq(Dev, HID_REQ_SET_IDLE, 0, iface, 0, NULL);
    if (h->Layout.Kind == HID_PTR_PENPARTNER) {
        r = PenPartnerMode(Dev, iface);
        if (r != RDCUCL_OK) {
            RdcuClUtLog(RDCUCL_UT_INFO, "hid %04x:%04x interface %u: PenPartner tablet mode not set (%d)\n",
                        vid, pid, iface, r);
            RdcuClMemFree(h);
            return r;
        }
    }
    HidModes(h);

    {
        /* RdcUsbHidMouseInterval: poll a mouse every N ms (1..32) instead of the interval it asks for */
        ULONG ms = 0;
        if (h->Kind == HID_MOUSE && RdcuClConfigGet(Host, HID_SET_INTERVAL, &ms) != RDCUCL_OK) {
            ms = 0;
        }
        if (ms != 0) {
            UCHAR b;
            if (ms > 32) ms = 32;
            if (info.Speed >= RDCUCL_SPEED_HIGH) {
                for (b = 4; b < 9 && (1UL << (b - 4)) < ms; b++) {
                }
            } else {
                b = (UCHAR)ms;
            }
            h->Interval = b;
            RdcuClUtLog(RDCUCL_UT_INFO, "hid %04x:%04x interface %u: mouse polled every %u ms (RdcUsbHidMouseInterval)\n",
                        vid, pid, iface, ms);
        }
    }
    /* the buffer's size from the descriptor's packet size, before the open states it */
    mp = RdcuClUtGet16(ep + 4) & 0x7FF;
    h->BufSize = mp;
    if (h->BufSize > 1024) {
        h->BufSize = 1024;
    }
    if (h->Kind == HID_MOUSE && !boot && mp != 0 && mp <= 1024 &&
        HidMouseMaxInBytes(&h->Layout) > h->BufSize) {
        /* sized by the longest input report in whole packets, so that a report that starts
           a transfer is read whole (record 0010, as usb-wdm-free's absptr, usbio.c 305-320) */
        h->BufSize = (HidMouseMaxInBytes(&h->Layout) + mp - 1) / mp * mp;
        if (h->BufSize > 1024) {
            h->BufSize = 1024 / mp * mp;
        }
    }
    r = HidOpenIn(h);
    if (r != RDCUCL_OK) {
        ptp_free(h->Ptp);
        RdcuClMemFree(h);
        return r;
    }
    h->Buf = (UCHAR *)RdcuClMemAlloc(h->BufSize < 8 ? 8 : h->BufSize);
    if (h->Buf == NULL) {
        RdcuClPipeClose(h->In);
        ptp_free(h->Ptp);
        RdcuClMemFree(h);
        return RDCUCL_E_NOMEM;
    }

    if (h->Kind == HID_KBD) {
        RdcuClUtLog(RDCUCL_UT_INFO, "hid %04x:%04x interface %u: keyboard\n", vid, pid, iface);
    } else if (h->Kind == HID_TOUCHPAD) {
        RdcuClUtLog(RDCUCL_UT_INFO, "hid %04x:%04x interface %u: touchpad\n", vid, pid, iface);
    } else if (boot) {
        RdcuClUtLog(RDCUCL_UT_INFO, "hid %04x:%04x interface %u: mouse (boot protocol)\n", vid, pid, iface);
    } else {
        RdcuClUtLog(RDCUCL_UT_INFO, "hid %04x:%04x interface %u: %s, %u buttons%s%s\n", vid, pid, iface,
                    h->Layout.X.Relative ? "mouse" : "absolute pointer",
                    HidButtonCount(&h->Layout),
                    h->Layout.Wheel.Valid ? ", wheel" : "", h->Layout.Pan.Valid ? ", pan" : "");
    }
    HidArm(h, FALSE);
    RdcuClWakeWork(Host);
    *Inst = h;
    return RDCUCL_OK;
}

/* Called only after transfer/callback rundown on the worker. */
static void HidReleaseInput(HID_DEV *h)
{
    RDCUCL_TOKEN tok;
    if (h->Kind == HID_KBD || h->KbdToo) {
        RdcuHidStopRepeat(h);
        {
            UCHAR empty[8];
            RdcuClUtSet(empty, 0, sizeof(empty));
            KbdReport(h, empty, 8);
        }
    }
    if (h->Kind == HID_TOUCHPAD) {
        ptp_release(h->Ptp);
    } else if (h->Kind != HID_KBD) {
        /* the buttons let go through the device's queue, after any events of a tick
           already queued, so the host's buttons and PrevButtons agree (section 10.9.6) */
        USB_MOUSE_EVENT e;
        RdcuClUtSet(&e, 0, sizeof(e));
        tok = RdcuClLock(h->Host);
        if (h->PrevButtons & 1) e.ButtonFlags |= UMOU_LEFT_UP;
        if (h->PrevButtons & 2) e.ButtonFlags |= UMOU_RIGHT_UP;
        if (h->PrevButtons & 4) e.ButtonFlags |= UMOU_MIDDLE_UP;
        if (h->PrevButtons & 8) e.ButtonFlags |= UMOU_B4_UP;
        if (h->PrevButtons & 16) e.ButtonFlags |= UMOU_B5_UP;
        h->PrevButtons = 0;
        h->LayBtn[0] = h->LayBtn[1] = 0;
        if (e.ButtonFlags != 0) {
            EvPut(h, &e, 0);
        }
        EvFlush(h, tok);
    }
    h->PrevTip = 0;
    h->RemX = h->RemY = 0;
    tok = RdcuClLock(h->Host);
    h->LayBtn[0] = h->LayBtn[1] = 0;
    RdcuClUtSet(h->Dg, 0, sizeof(h->Dg));
    RdcuClUnlock(h->Host, tok);
}

/* The pipe closed: it drains first, every completion run (rdcuclle.h). A transfer the layer
   below keeps leaves its memory, the instance's, never freed (record 0016, section 4) */
static void HidCloseIn(HID_DEV *h)
{
    if (h->In != NULL) {
        if (RdcuClPipeClose(h->In) == RDCUCL_E_KEPT) {
            h->Kept = 1;
        }
        h->In = NULL;
    }
}

/* A device reset (record 0008, section 3.8): the device is gated, the instance paused and
   its pipe closed, what it holds down let go */
static void HidClResetBegin(RDCUCL_INST *h)
{
    RDCUCL_TOKEN tok;
    ULONG waited;
    BOOLEAN busy;

    tok = RdcuClLock(h->Host);
    h->Paused = 1; /* gates both work and completion-driven submissions */
    h->ResetGen++;
    h->PassOff = h->PassLen = 0;    /* a minidriver's reports from before the reset dropped (record 0036) */
    /* holders already stale hold only a pipe an earlier reset closed, not the one closed here */
    busy = (BOOLEAN)(h->PipeUsers != 0 && !h->Stale);
    RdcuClUnlock(h->Host, tok);
    /* a call of this instance on its pipe, taken before the pause, ends before the pipe is
       closed: a peer's reset runs beside that Work (rdcuclen.h). At most HID_RESET_WAIT_MS of
       sleeps asked, each turn counted whatever its sleep answered: on a host with no thread
       a holder parked beneath this reset cannot return before it does (record 0114), and
       once the detach has begun every sleep answers at once */
    for (waited = 0; busy; waited += HID_RESET_TURN_MS) {
        if (waited >= HID_RESET_WAIT_MS) {
            /* the holders left are stale: each settles against the moved reset count, and
               nothing is taken or armed until the last has */
            tok = RdcuClLock(h->Host);
            if (h->PipeUsers != 0) {
                h->Stale = 1;
            }
            RdcuClUnlock(h->Host, tok);
            break;
        }
        if (RdcuClSleep(h->Host, HID_RESET_TURN_MS) != RDCUCL_WAIT_ELAPSED) {
            RdcuClStall(100);
        }
        tok = RdcuClLock(h->Host);
        busy = (BOOLEAN)(h->PipeUsers != 0);
        RdcuClUnlock(h->Host, tok);
    }
    HidCloseIn(h);
    HidReleaseInput(h);
}

/* Restore while all owners remain gated; only End can admit new transfers. */
static RDCUCL_STATUS HidClResetRestore(RDCUCL_INST *h)
{
    RDCUCL_DEV *Dev = h->Dev;
    RDCUCL_STATUS r;
    RDCUCL_TOKEN tok;

    if (h->Gone || !h->Paused) return RDCUCL_E_GONE;
    if (h->Kept) return RDCUCL_E_KEPT;
    if (h->Subclass == 1) {
        r = HidClassReq(Dev, HID_REQ_SET_PROTOCOL,
                        (USHORT)(h->BootMode ? 0 : 1), h->Iface, 0, NULL);
        if (r != RDCUCL_OK) return r;
    }
    r = HidClassReq(Dev, HID_REQ_SET_IDLE, 0, h->Iface, 0, NULL);
    if (r != RDCUCL_OK) return r;
    if (h->Kind == HID_MOUSE && h->Layout.Kind == HID_PTR_PENPARTNER) {
        r = PenPartnerMode(Dev, h->Iface);
        if (r != RDCUCL_OK) return r;
    }
    HidModes(h);
    r = HidOpenIn(h);
    if (r != RDCUCL_OK) {
        return r;
    }
    /* under the lock: a peer's reset may run beside this instance's Work (rdcuclen.h) */
    tok = RdcuClLock(h->Host);
    h->LedSent = 0xFF;
    h->Errors = h->NeedService = h->Halted = h->Retrying = 0;
    RdcuClUnlock(h->Host, tok);
    return RDCUCL_OK;
}

/* The end of a reset: on success the pause lifted and the pipe armed. While a holder of
   before the reset is unsettled (Stale) the arm is refused and so owed: Stale is its record,
   and Work, woken here and again when the last holder settles, makes it (record 0114) */
static void HidClResetEnd(RDCUCL_INST *h, RDCUCL_STATUS Result)
{
    RDCUCL_TOKEN tok;

    if (Result != RDCUCL_OK) {
        HidCloseIn(h);
        return; /* retain pause until a successful retry or removal */
    }
    tok = RdcuClLock(h->Host);
    h->Paused = 0;
    RdcuClUnlock(h->Host, tok);
    HidArm(h, FALSE);
    RdcuClWakeWork(h->Host);
}

/* A minidriver's instance at its detach (record 0036), its pipe closed: the requests still
   queued done cancelled, a read asked forgotten, the descriptors given back. Gone is set, so
   nothing more is queued */
static void HidPassEnd(HID_DEV *h)
{
    RDCUHID_PASS_REQ *q;
    RDCUHID_PASS_REQ *next;
    RDCUCL_TOKEN tok;

    tok = RdcuClLock(h->Host);
    q = h->PassHead;
    h->PassHead = h->PassTail = NULL;
    h->PassDone = NULL;
    h->PassCtx = NULL;
    h->Want = 0;
    h->PassOff = h->PassLen = 0;
    RdcuClUnlock(h->Host, tok);
    for (; q != NULL; q = next) {
        next = q->Next;
        q->Next = NULL;
        q->Got = 0;
        q->Status = RDCUCL_E_CANCELLED;
        q->Done(q);
    }
    RdcuClMemFree(h->PassHid);
    RdcuClMemFree(h->PassRep);
    h->PassHid = NULL;
    h->PassRep = NULL;
}

/* The detach (rdcuclen.h): no Deferred runs from its beginning, and the pipe's close runs
   every completion before it returns, so nothing is waited for here */
static void HidClDetach(RDCUCL_INST *h)
{
    RDCUCL_TOKEN tok;

    tok = RdcuClLock(h->Host);
    h->Gone = 1;
    h->Paused = 1;
    RdcuClUnlock(h->Host, tok);
    HidCloseIn(h);
    HidReleaseInput(h);
    ptp_free(h->Ptp);
    h->Ptp = NULL;
    if (!h->Kept) {
        RdcuClMemFree(h->Buf);
        RdcuClMemFree(h);
    }
}

/* A minidriver's requests (record 0036), each taken from the queue under the lock and run
   outside it, in order, as the USB half sends the report half's (HidUsbDown), then done; Work,
   the lock not held. None is taken once a reset has begun since the loop began (ended or
   not), its holders are stale, the instance is gone or a transfer was kept: those left stay
   queued for the next Work, which the reset's end asks for, or the detach (record 0114) */
static void HidPassRun(HID_DEV *h)
{
    RDCUHID_PASS_REQ *q;
    RDCUCL_TOKEN tok;
    ULONG gen;

    tok = RdcuClLock(h->Host);
    gen = h->ResetGen;
    RdcuClUnlock(h->Host, tok);
    for (;;) {
        tok = RdcuClLock(h->Host);
        q = (h->Gone || h->Paused || h->Kept || h->Stale || h->ResetGen != gen) ? NULL : h->PassHead;
        if (q != NULL) {
            h->PassHead = q->Next;
            if (h->PassHead == NULL) {
                h->PassTail = NULL;
            }
            q->Next = NULL;
        }
        RdcuClUnlock(h->Host, tok);
        if (q == NULL) {
            return;
        }
        q->Got = 0;
        if (q->Kind == RDCUHID_PR_OUTPUT) {
            q->Status = HidUsbOutput(h, q->Id, q->Data, q->Len);
        } else if (q->Kind == RDCUHID_PR_FEATURE_GET) {
            q->Status = HidUsbFeatureGet(h, q->Id, q->Data, q->Len, &q->Got);
        } else {
            q->Status = HidUsbFeatureSet(h, q->Id, q->Data, q->Len);
        }
        q->Done(q);
    }
}

/* What waits, or asks for requests (rdcuclen.h, Work): the pipe reset after a stall; after
   more than 20 errors in a row the next transfer 100 ms on, a time for the host to call
   again at, where the service slept (record 0016, section 3); the lock state asked for, as
   an output report; the transfer given to the pipe again */
static ULONG HidClWork(RDCUCL_INST *h, ULONG *NotBefore)
{
    UCHAR hidLeds;
    UCHAR sent;
    ULONG want;
    ULONG gen;
    ULONG now = RdcuClClockMs();
    RDCUCL_TOKEN tok;
    RDCUCL_PIPE *pipe;
    RDCUCL_STATUS r;
    BOOLEAN halted = FALSE;
    BOOLEAN again;

    tok = RdcuClLock(h->Host);
    if (h->Gone || h->Paused || h->Kept || h->Stale) {
        /* stale: the holder's settling wakes Work again for the arm owed */
        RdcuClUnlock(h->Host, tok);
        return RDCUCL_WORK_IDLE;
    }
    /* the reset count taken in the hold that saw no pause: a reset that begins later, at any
       step of this Work, moves it */
    gen = h->ResetGen;
    if (h->NeedService) {
        h->NeedService = 0;
        halted = (BOOLEAN)h->Halted;
        h->Halted = 0;
        if (h->Errors > 20 && !h->Retrying) {
            h->Retrying = 1;
            h->RetryAt = now + 100;
        }
    }
    pipe = NULL;
    if (halted && h->In != NULL) {
        pipe = h->In;
        h->PipeUsers++;
    }
    RdcuClUnlock(h->Host, tok);
    if (pipe != NULL) {
        r = RdcuClPipeReset(pipe);
        tok = RdcuClLock(h->Host);
        again = HidUserDone(h, gen);
        if (r == RDCUCL_E_KEPT && !again) {
            h->Kept = 1;
        }
        RdcuClUnlock(h->Host, tok);
        if (again) {
            /* a reset began inside or beside the pipe's reset: its result is of the pipe that
               reset closed, whose close reported any keep itself (HidCloseIn), and nothing is
               sent or armed from this pass; Work comes again for the restored instance */
            RdcuClWakeWork(h->Host);
            return RDCUCL_WORK_IDLE;
        }
        if (r == RDCUCL_E_KEPT) {
            return RDCUCL_WORK_IDLE;
        }
    }
    want = h->LedWanted;
    hidLeds = (UCHAR)(((want & ULED_NUM) ? 1 : 0) | ((want & ULED_CAPS) ? 2 : 0) | ((want & ULED_SCROLL) ? 4 : 0));
    tok = RdcuClLock(h->Host);
    sent = h->LedSent;
    RdcuClUnlock(h->Host, tok);
    if (h->Kind == HID_KBD && sent != hidLeds) {
        HidLeds(h, hidLeds);
        /* sent, or failed, it is not sent again, as before; unless a peer's reset began
           meanwhile, whose restore asks for it again (record 0016, section 17) */
        tok = RdcuClLock(h->Host);
        again = (BOOLEAN)(h->ResetGen != gen);
        if (!again) {
            h->LedSent = hidLeds;
        }
        RdcuClUnlock(h->Host, tok);
        if (again) {
            RdcuClWakeWork(h->Host);
            return RDCUCL_WORK_IDLE;
        }
    }
    if (h->Retrying) {
        if ((LONG)(now - h->RetryAt) < 0) {
            *NotBefore = h->RetryAt;
            return RDCUCL_WORK_PASS_DONE;
        }
        h->Retrying = 0;
    }
    if (HidArm2(h, FALSE) != RDCUCL_OK) {
        /* refused (a reset of the device by a peer, the pipe being drained): again 10 ms on */
        h->Retrying = 1;
        h->RetryAt = now + 10;
        *NotBefore = h->RetryAt;
        return RDCUCL_WORK_PASS_DONE;
    }
    return RDCUCL_WORK_IDLE;
}

/* The instance's repeat, if due at Now, into Ev; the instance's lock held. A host that
   merges keyboards may have given the repeat to another (Allowed, asked of it before the
   hold): then it ends */
static BOOLEAN HidRepeat(HID_DEV *h, ULONG Now, USB_KEY_EVENT *Ev, BOOLEAN Allowed)
{
    if (!h->RepActive || (LONG)(Now - h->RepNext) < 0) {
        return FALSE;
    }
    if (!Allowed) {
        h->RepActive = 0;
        return FALSE;
    }
    Ev->Usage = h->RepUsage;
    Ev->Flags = UKEY_MAKE;
    h->RepNext = Now + (h->TypeRate ? 1000 / h->TypeRate : 33);
    RdcuClUtLog(RDCUCL_UT_TRACE, "typematic at %u ms\n", Now);
    return TRUE;
}

/* What was the tick's (rdcuclen.h, Deferred): the repeat, a touchpad's tap ended, a touch
   screen's hold; then the next run asked at the next deadline */
static void HidClDeferred(RDCUCL_INST *h)
{
    USB_KEY_EVENT ev;
    RDCUCL_TOKEN tok;
    ULONG now = RdcuClClockMs();
    BOOLEAN rep;
    BOOLEAN allowed;

    allowed = RdcuHidRepeatAllowed(h->Host);
    tok = RdcuClLock(h->Host);
    rep = HidRepeat(h, now, &ev, allowed);
    RdcuClUnlock(h->Host, tok);
    if (rep) {
        RdcuHidKeys(h->Host, &ev, 1);
    }
    if (h->Ptp != NULL) {
        tok = RdcuClLock(h->Host);
        ptp_tick(h->Ptp, now, tok);         /* lets the lock go */
    }
    DigiTick(h, now);
    tok = RdcuClLock(h->Host);
    HidAskTimer(h, now);
    RdcuClUnlock(h->Host, tok);
}

/* Any context, lock held or not; takes no lock. The report goes out in Work */
void RdcuHidSetLeds(RDCUCL_INST *h, ULONG Indicators)
{
    h->LedWanted = Indicators;
    RdcuClWakeWork(h->Host);
}

/* Any context, lock held or not; takes no lock. A delay of 100 to 2,000 ms and a rate of 2
   to 50 a second, else kept: the rate from the next repeat, the delay from the next key
   pressed */
void RdcuHidSetTypematic(RDCUCL_INST *h, ULONG DelayMs, ULONG RateCps)
{
    if (DelayMs >= 100 && DelayMs <= 2000) {
        h->TypeDelay = DelayMs;
    }
    if (RateCps >= 2 && RateCps <= 50) {
        h->TypeRate = RateCps;
    }
}

/* Deferred or work, the lock not held. The key held stays down and repeats no more */
void RdcuHidStopRepeat(RDCUCL_INST *h)
{
    RDCUCL_TOKEN tok = RdcuClLock(h->Host);

    h->RepActive = 0;
    RdcuClUnlock(h->Host, tok);
}

/* Any context, lock held or not: what the instance is, fixed at its attach */
void RdcuHidInfo(RDCUCL_INST *h, RDCUHID_INFO *Out)
{
    Out->Kind = h->Kind == HID_KBD ? RDCUHID_KEYBOARD : h->Kind == HID_TOUCHPAD ? RDCUHID_TOUCHPAD : RDCUHID_POINTER;
    Out->Buttons = 0;
    Out->Flags = 0;
    if (h->Kind == HID_TOUCHPAD) {
        Out->Buttons = 5;               /* the three-finger swipe: buttons 4 and 5 */
        Out->Flags = RDCUHID_F_WHEEL;   /* two-finger scrolling */
    }
    if (h->Kind == HID_MOUSE && !h->BootMode) {
        Out->Buttons = HidButtonCount(&h->Layout);
        if (h->Layout.Wheel.Valid) {
            Out->Flags |= RDCUHID_F_WHEEL;
        }
        if (!h->Layout.X.Relative && h->Layout.Kind != HID_PTR_TOUCHPAD) {
            Out->Flags |= RDCUHID_F_ABSOLUTE;
        }
        if (h->Layout.Screen) {
            Out->Flags |= RDCUHID_F_SCREEN;
        }
    }
}

/* The report half's calls (rdcuhdin.h; record 0023, section 2.2): the instance's state and
   functions above with no device below it, its reports given by its host, its requests sent
   down through the table it was given */
RDCUCL_STATUS RdcuHidRpOpen(RDCUCL_HOST *Host, const UCHAR *Desc, ULONG Len, USHORT Vendor, USHORT Product,
                            ULONG Kinds, const RDCUHID_DOWN *Down, void *DownCtx, RDCUHID_INFO *Took,
                            ULONG *NTook, RDCUHID_RP **Rp)
{
    HID_TAKE t;
    HID_DEV *h;
    ULONG n = 1;
    int pr;
    UCHAR ids;
    UCHAR inId[HID_IN_REPORTS];
    USHORT inBits[HID_IN_REPORTS];

    *Rp = NULL;
    *NTook = 0;
    if (Desc == NULL || Len == 0 || Len > RDCUHID_RP_MAX_DESC || Down == NULL) {
        RdcuClUtLog(RDCUCL_UT_INFO, "hid %04x:%04x: a report descriptor of %u bytes not read\n", Vendor, Product, Len);
        return RDCUCL_E_PARAM;
    }
    RdcuClUtSet(&t, 0, sizeof(t));
    if (HidTake(Host, Desc, Len, Kinds, &t) == RDCUCL_E_NOMEM) {
        RdcuClUtLog(RDCUCL_UT_ERR, "hid %04x:%04x: no memory to read its report descriptor\n", Vendor, Product);
        return RDCUCL_E_NOMEM;
    }
    if (t.Kind == 0) {
        RdcuClUtLog(RDCUCL_UT_INFO, "hid %04x:%04x: no collection of its report descriptor taken\n", Vendor, Product);
        return RDCUCL_E_PARAM;
    }
    /* every input report of the descriptor, by which its transfers are split: one the walk
       refuses, or with no input report, is not opened, though a parser of a kind took it */
    pr = HidInputReports(Desc, Len, &ids, inId, inBits, HID_IN_REPORTS);
    if (pr <= 0) {
        RdcuClUtLog(RDCUCL_UT_INFO, "hid %04x:%04x: its report descriptor's input reports not read\n", Vendor, Product);
        ptp_free(t.Ptp);
        return RDCUCL_E_PARAM;
    }
    h = (HID_DEV *)RdcuClMemAlloc(sizeof(HID_DEV));
    if (h == NULL) {
        ptp_free(t.Ptp);
        return RDCUCL_E_NOMEM;
    }
    HidInit(h, Host, &t, Down, DownCtx);
    h->Vendor = Vendor;
    h->Product = Product;
    h->RpIds = ids;
    h->RpNIn = (UCHAR)pr;
    RdcuClUtCopy(h->RpInId, inId, (ULONG)pr);
    RdcuClUtCopy(h->RpInBits, inBits, (ULONG)pr * sizeof(USHORT));
    RdcuHidInfo(h, &Took[0]);
    if (h->KbdToo) {
        Took[1].Kind = RDCUHID_KEYBOARD;
        Took[1].Buttons = 0;
        Took[1].Flags = 0;
        n = 2;
    }
    RdcuClUtLog(RDCUCL_UT_INFO, "hid %04x:%04x: reports of a %s%s\n", Vendor, Product,
                h->Kind == HID_KBD ? "keyboard" : h->Kind == HID_TOUCHPAD ? "touchpad" : "pointer",
                h->KbdToo ? " and a keyboard" : "");
    *NTook = n;
    *Rp = h;
    return RDCUCL_OK;
}

void RdcuHidRpModes(RDCUHID_RP *Rp)
{
    HidModes(Rp);
}

/* The length in bytes, its ID byte included, of the input report of a report half's descriptor
   that starts at Rep; 0 for an ID of no input report */
static ULONG RpInBytes(const HID_DEV *h, const UCHAR *Rep, ULONG Avail)
{
    ULONG i;

    for (i = 0; Avail != 0 && i < h->RpNIn; i++) {
        if (!h->RpIds || h->RpInId[i] == Rep[0]) {
            return ((ULONG)h->RpInBits[i] + 7) / 8 + (h->RpIds ? 1 : 0);
        }
    }
    return 0;
}

/* One report of a report half given to every collection taken that has fields in it */
static void RpReport(HID_DEV *h, const UCHAR *Rep, ULONG Len)
{
    if (h->Kind == HID_KBD) {
        KbdOf(h, Rep, Len);
    } else if (h->Kind == HID_TOUCHPAD) {
        ptp_input(h->Ptp, Rep, Len);
        if (h->KbdToo) {
            KbdOf(h, Rep, Len);
        }
    } else {
        PtrReport(h, Rep, Len);
    }
}

/* A transfer split at the lengths of every input report of the descriptor, whatever was taken,
   as MouseReports splits a pointer's: the first may be short and is read as it is, a later one
   cut off at the end is dropped, an ID of no input report ends the walk (record 0023, section 8) */
void RdcuHidRpInput(RDCUHID_RP *Rp, const UCHAR *Report, ULONG Len)
{
    RDCUCL_TOKEN tok;
    ULONG off = 0, n;

    if (Len == 0 || Rp->Gone) {
        return;
    }
    while (off < Len && (n = RpInBytes(Rp, Report + off, Len - off)) != 0) {
        if (n > Len - off) {
            if (off != 0) {
                break;
            }
            n = Len;
        }
        RpReport(Rp, Report + off, n);
        off += n;
    }
    tok = RdcuClLock(Rp->Host);
    HidAskTimer(Rp, RdcuClClockMs());
    RdcuClUnlock(Rp->Host, tok);
}

void RdcuHidRpTimer(RDCUHID_RP *Rp)
{
    HidClDeferred(Rp);
}

void RdcuHidRpSetLeds(RDCUHID_RP *Rp, ULONG Indicators)
{
    UCHAR leds = (UCHAR)(((Indicators & ULED_NUM) ? 1 : 0) | ((Indicators & ULED_CAPS) ? 2 : 0) |
                         ((Indicators & ULED_SCROLL) ? 4 : 0));

    if (Rp->Kind == HID_KBD || Rp->KbdToo) {
        HidLeds(Rp, leds);
    }
}

void RdcuHidRpReset(RDCUHID_RP *Rp)
{
    HidReleaseInput(Rp);
}

void RdcuHidRpClose(RDCUHID_RP *Rp)
{
    RDCUCL_TOKEN tok;

    tok = RdcuClLock(Rp->Host);
    Rp->Gone = 1;
    RdcuClUnlock(Rp->Host, tok);
    HidReleaseInput(Rp);
    ptp_free(Rp->Ptp);
    RdcuClMemFree(Rp);
}

/* The settings, by their places (HID_SET_*): each read as RdcuClConfigGet gives it, the
   whole range, the core keeping its own limits */
static const RDCUCL_SETTING RdcuHidSettings[2] = {
    { "RdcUsbHidMouseInterval", 0, 0, 0xFFFFFFFFUL },
    { "RdcUsbHidTouchHoldTime", 900, 0, 0xFFFFFFFFUL }
};

static const RDCUCL_MATCH RdcuHidMatch[1] = {
    { RDCUCL_MATCH_CLASS, 0x03, 0, 0, 0, 0, 0 }
};

/* The class table (rdcuclen.h): every HID interface, an instance each */
const RDCUCL_CLASS RdcuHidClass = {
    RDCUCL_CONTRACT_VERSION, "hid", RdcuHidMatch, 1, RdcuHidSettings, 2,
    HidClAttach, HidClDetach, HidClWork, HidClDeferred,
    HidClResetBegin, HidClResetRestore, HidClResetEnd, NULL, NULL
};

/* ------------------------------------------------------------------ */
/* The USB half for a minidriver (record 0036)                         */
/* ------------------------------------------------------------------ */

static void HidPassFree(HID_DEV *h)
{
    RdcuClMemFree(h->PassHid);
    RdcuClMemFree(h->PassRep);
    RdcuClMemFree(h);
}

/* The attach of a minidriver's instance (record 0036, section 2.1): the interface, its HID
   descriptor and its interrupt IN endpoint found as HidClAttach finds them; the report
   descriptor the HID descriptor names read whole, within the control limit of the layer
   below; SET_PROTOCOL (report) to a boot interface and SET_IDLE 0 as HidClAttach sends them,
   their failures not failing it; the pipe opened, with no transfer until a read is asked. No
   collection taken, no mode set: the class above reads the reports. Refused, nothing is left */
static RDCUCL_STATUS HidClPassAttach(RDCUCL_HOST *Host, RDCUCL_DEV *Dev, ULONG Ifn, RDCUCL_INST **Inst)
{
    RDCUCL_DEV_INFO info;
    const UCHAR *If;
    const UCHAR *End;
    const UCHAR *hd;
    const UCHAR *ep;
    UCHAR iface;
    UCHAR ids = 0;
    USHORT vid, pid;
    ULONG maxc = 0;
    ULONG rlen;
    ULONG got = 0;
    ULONG mp;
    ULONG n;
    ULONG longest = 0;
    int nin;
    int i;
    HID_DEV *h;
    RDCUCL_STATUS r;

    *Inst = NULL;
    if (RdcuClDevInfo(Dev, &info) != RDCUCL_OK || (If = HidFindIf(&info, Ifn)) == NULL) {
        return RDCUCL_E_PARAM;
    }
    End = info.Config + info.ConfigLength;
    hd = RdcuClUtFindDesc(If, End, HID_DT_HID);
    iface = If[2];
    vid = RdcuClUtGet16(info.Device + 8);
    pid = RdcuClUtGet16(info.Device + 10);
    if (RdcuClDevQuery(Dev, RDCUCL_Q_MAX_CONTROL, &maxc) != RDCUCL_OK || maxc > 0xFFFF) {
        maxc = 0xFFFF;
    }
    ep = If;
    while ((ep = RdcuClUtFindDesc(ep, End, HID_DT_ENDPOINT)) != NULL) {
        if (ep[0] < 7) {
            /* an endpoint descriptor shorter than its seven bytes (USB 2.0, 9.6.6): refused,
               none of its fields read */
            ep = NULL;
            break;
        }
        if ((ep[3] & 3) == HID_EP_INTERRUPT && (ep[2] & 0x80)) {
            break;
        }
    }
    /* HID 1.11, 6.2.1: bNumDescriptors at 5, then the first class descriptor's type and length */
    if (ep == NULL || hd == NULL || hd[0] < 9 || hd[5] == 0 || hd[6] != HID_DT_REPORT) {
        RdcuClUtLog(RDCUCL_UT_INFO, "hid %04x:%04x interface %u: no report descriptor or interrupt IN endpoint, not passed up\n",
                    vid, pid, iface);
        return RDCUCL_E_PARAM;
    }
    rlen = RdcuClUtGet16(hd + 7);
    if (rlen == 0 || rlen > maxc) {
        RdcuClUtLog(RDCUCL_UT_INFO, "hid %04x:%04x interface %u: a report descriptor of %u bytes not read\n",
                    vid, pid, iface, rlen);
        return RDCUCL_E_PARAM;
    }
    h = (HID_DEV *)RdcuClMemAlloc(sizeof(HID_DEV));
    if (h == NULL) {
        return RDCUCL_E_NOMEM;
    }
    h->PassHid = (UCHAR *)RdcuClMemAlloc(hd[0]);
    h->PassRep = (UCHAR *)RdcuClMemAlloc(rlen);
    if (h->PassHid == NULL || h->PassRep == NULL) {
        HidPassFree(h);
        return RDCUCL_E_NOMEM;
    }
    RdcuClUtCopy(h->PassHid, hd, hd[0]);
    r = HidControl(Dev, HID_RT_IN | HID_RT_STD | HID_RT_INTERFACE, HID_REQ_GET_DESCRIPTOR, HID_DT_REPORT << 8, iface,
                   (USHORT)rlen, h->PassRep, 1000, &got);
    if (r == RDCUCL_OK && got != rlen) {
        r = RDCUCL_E_SHORT;
    }
    if (r != RDCUCL_OK) {
        RdcuClUtLog(RDCUCL_UT_ERR, "hid %04x:%04x interface %u: its report descriptor not read whole (%d)\n",
                    vid, pid, iface, r);
        HidPassFree(h);
        return r;
    }
    h->PassRepLen = rlen;
    h->Host = Host;
    h->Dev = Dev;
    h->Iface = iface;
    h->Subclass = If[6];
    h->Vendor = vid;
    h->Product = pid;
    h->Version = RdcuClUtGet16(info.Device + 12);
    h->Ep = ep;
    h->Pass = 1;
    h->LedSent = 0xFF;
    h->Down = &HidUsbDown;
    h->DownCtx = h;
    if (h->Subclass == 1) {
        r = HidClassReq(Dev, HID_REQ_SET_PROTOCOL, 1, iface, 0, NULL);
        if (r != RDCUCL_OK) {
            RdcuClUtLog(RDCUCL_UT_DBG, "hid %04x:%04x interface %u: SET_PROTOCOL failed (%d)\n", vid, pid, iface, r);
        }
    }
    HidClassReq(Dev, HID_REQ_SET_IDLE, 0, iface, 0, NULL);
    /* the buffer as a pointer's in HidClAttach: the packet size, raised to the longest input
       report in whole packets, at most 1,024 bytes */
    mp = RdcuClUtGet16(ep + 4) & 0x7FF;
    h->BufSize = mp > 1024 ? 1024 : mp;
    /* the input reports' lengths, by which a transfer is split as a report half's; none known
       (a descriptor the walk refuses), a transfer is one report */
    nin = HidInputReports(h->PassRep, rlen, &ids, h->RpInId, h->RpInBits, HID_IN_REPORTS);
    h->RpIds = ids;
    h->RpNIn = (UCHAR)(nin > 0 ? nin : 0);
    for (i = 0; i < (int)h->RpNIn; i++) {
        n = ((ULONG)h->RpInBits[i] + 7) / 8 + (ids ? 1 : 0);
        if (n > longest) {
            longest = n;
        }
    }
    if (mp != 0 && mp <= 1024 && longest > h->BufSize) {
        h->BufSize = (longest + mp - 1) / mp * mp;
        if (h->BufSize > 1024) {
            h->BufSize = 1024 / mp * mp;
        }
    }
    r = HidOpenIn(h);
    if (r != RDCUCL_OK) {
        HidPassFree(h);
        return r;
    }
    h->Buf = (UCHAR *)RdcuClMemAlloc(h->BufSize < 8 ? 8 : h->BufSize);
    if (h->Buf == NULL) {
        RdcuClPipeClose(h->In);
        HidPassFree(h);
        return RDCUCL_E_NOMEM;
    }
    RdcuClUtLog(RDCUCL_UT_INFO, "hid %04x:%04x interface %u: passed up whole, a report descriptor of %u bytes\n",
                vid, pid, iface, rlen);
    *Inst = h;
    return RDCUCL_OK;
}

void RdcuHidPassDescs(RDCUCL_INST *h, RDCUHID_PASS_DESCS *Out)
{
    Out->Hid = h->PassHid;
    Out->HidLen = h->PassHid != NULL ? h->PassHid[0] : 0;
    Out->Report = h->PassRep;
    Out->ReportLen = h->PassRep != NULL ? h->PassRepLen : 0;
    Out->Vendor = h->Vendor;
    Out->Product = h->Product;
    Out->Version = h->Version;
    Out->Pad = 0;
}

RDCUCL_STATUS RdcuHidPassRead(RDCUCL_INST *h, RDCUHID_PASS_DONE Done, void *Ctx)
{
    RDCUCL_TOKEN tok;
    BOOLEAN give;

    if (Done == NULL || !h->Pass) {
        return RDCUCL_E_PARAM;
    }
    tok = RdcuClLock(h->Host);
    if (h->Gone || h->Kept) {
        RdcuClUnlock(h->Host, tok);
        return RDCUCL_E_REFUSED;
    }
    if (h->Want) {
        RdcuClUnlock(h->Host, tok);
        return RDCUCL_E_BUSY;
    }
    h->Want = 1;
    h->PassDone = Done;
    h->PassCtx = Ctx;
    /* a report of the last transfer left, and no giver: this call gives it, Done inside it */
    give = (BOOLEAN)(h->PassLen != 0 && !h->Active);
    if (give) {
        h->Active = 1;
    }
    RdcuClUnlock(h->Host, tok);
    if (give) {
        HidPassPump(h);
    } else if (HidArm2(h, FALSE) != RDCUCL_OK) {
        /* a transfer running (Active) is given again by its giver; one refused is Work's to
           give again (HidClWork: again 10 ms on) */
        RdcuClWakeWork(h->Host);
    }
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuHidPassRequest(RDCUCL_INST *h, RDCUHID_PASS_REQ *Req)
{
    RDCUCL_TOKEN tok;

    if (Req == NULL || Req->Done == NULL || !h->Pass || Req->Len > 0xFFFF || (Req->Len != 0 && Req->Data == NULL) ||
        (Req->Kind != RDCUHID_PR_OUTPUT && Req->Kind != RDCUHID_PR_FEATURE_GET && Req->Kind != RDCUHID_PR_FEATURE_SET)) {
        return RDCUCL_E_PARAM;
    }
    Req->Next = NULL;
    Req->Got = 0;
    tok = RdcuClLock(h->Host);
    if (h->Gone) {
        RdcuClUnlock(h->Host, tok);
        return RDCUCL_E_REFUSED;
    }
    if (h->PassTail != NULL) {
        h->PassTail->Next = Req;
    } else {
        h->PassHead = Req;
    }
    h->PassTail = Req;
    RdcuClUnlock(h->Host, tok);
    RdcuClWakeWork(h->Host);
    return RDCUCL_OK;
}

/* A minidriver's Work: its requests run, in order, then the USB half's Work (the pipe reset
   after a stall, the transfer armed again for a read asked). None runs while the instance is
   paused by a reset or gone, or once a transfer was kept: those still queued at the detach are
   done cancelled */
static ULONG HidClPassWork(RDCUCL_INST *h, ULONG *NotBefore)
{
    RDCUCL_TOKEN tok;
    BOOLEAN run;

    tok = RdcuClLock(h->Host);
    run = (BOOLEAN)(!h->Gone && !h->Paused && !h->Kept && !h->Stale);
    RdcuClUnlock(h->Host, tok);
    if (run) {
        HidPassRun(h);
    }
    return HidClWork(h, NotBefore);
}

/* A minidriver's detach (rdcuclen.h): as HidClDetach, with no key or button to let go and no
   touchpad; its pipe closed, every completion run, then its requests done cancelled and its
   descriptors given back */
static void HidClPassDetach(RDCUCL_INST *h)
{
    RDCUCL_TOKEN tok;

    tok = RdcuClLock(h->Host);
    h->Gone = 1;
    h->Paused = 1;
    RdcuClUnlock(h->Host, tok);
    HidCloseIn(h);
    HidPassEnd(h);
    if (!h->Kept) {
        RdcuClMemFree(h->Buf);
        RdcuClMemFree(h);
    }
}

/* The class table of a minidriver's instance (record 0036): every HID interface, as
   RdcuHidClass; no settings, no Deferred (it asks no timer); its transfer, recovery and reset
   the USB half's */
const RDCUCL_CLASS RdcuHidPassClass = {
    RDCUCL_CONTRACT_VERSION, "hid-pass", RdcuHidMatch, 1, NULL, 0,
    HidClPassAttach, HidClPassDetach, HidClPassWork, NULL,
    HidClResetBegin, HidClResetRestore, HidClResetEnd, NULL, NULL
};
