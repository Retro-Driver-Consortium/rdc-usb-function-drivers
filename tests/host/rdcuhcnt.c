/*
 * rdcuhcnt.c - host test of the keyboard and pointer port devices of
 * Windows NT 3.1 to 4.0 inside the HID class stand-in, their part with no
 * system header (src/basic/standin/hidclass: rdcuhcnp.c, rdcuhcnk.c,
 * rdcuhcnq.h; design record 0032, section 6), over a fake host (the lock,
 * the raise, the lights and typematic passed down) and a fake class
 * service callback that takes as many records as a check asks.
 *
 * Built and run by scripts/test-ntport.ps1. Prints each failed check as
 * "FAIL: ..." and ends with "N checks, M failures"; exit 0 only when M
 * is 0.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <stddef.h>

#define RDCUHC_INQ_FUNCTIONS
#include "rdcuhcnp.h"

static unsigned long Checks;
static unsigned long Failures;

/* each argument read once: a check's value is often a call */
static void Check(long Got, long Want, const char *What)
{
    Checks++;
    if (Got != Want) {
        Failures++;
        printf("FAIL: %s (got %ld, want %ld)\n", What, Got, Want);
    }
}

#define EQ(Got, Want, What) Check((long)(Got), (long)(Want), (What))

/* ------------------------------------------------------------------ */
/* The fake host                                                        */
/* ------------------------------------------------------------------ */

static int Depth;           /* the input lock held */
static int Raised;          /* raised to DISPATCH_LEVEL */
static int LockFaults;      /* the lock taken twice, or released unheld */
static int RaiseFaults;     /* lowered unraised */
static ULONG LedsSent;
static ULONG LedsCalls;
static ULONG TmDelay;
static ULONG TmRate;
static ULONG TmCalls;
static int HostCallLocked;  /* SetLeds or SetTypematic called with the lock held */

static ULONG FLock(void *C)
{
    (void)C;
    if (Depth != 0) {
        LockFaults++;
    }
    Depth++;
    return 7;
}

/* a request that comes in on another processor right after a release:
   run once, at the next release, with no lock held */
static void (*UnlockHook)(void);

static void FUnlock(void *C, ULONG Saved)
{
    void (*f)(void);

    (void)C;
    if (Depth != 1 || Saved != 7) {
        LockFaults++;
    }
    Depth--;
    f = UnlockHook;
    if (f != 0 && Depth == 0) {
        UnlockHook = 0;
        f();
    }
}

static ULONG FRaise(void *C)
{
    (void)C;
    Raised++;
    return 5;
}

static void FLower(void *C, ULONG Saved)
{
    (void)C;
    if (Raised <= 0 || Saved != 5) {
        RaiseFaults++;
    }
    Raised--;
}

static int InSetLeds;           /* SetLeds entered again from inside itself */
static ULONG SetLedsNested;
static void (*SetLedsHook)(void);    /* a request that comes in while the lights are passed down */

static void FSetLeds(void *C, ULONG Ind)
{
    void (*f)(void);

    (void)C;
    if (Depth != 0) {
        HostCallLocked++;
    }
    if (InSetLeds) {
        SetLedsNested++;
    }
    InSetLeds++;
    LedsSent = Ind;
    LedsCalls++;
    f = SetLedsHook;
    if (f != 0) {
        SetLedsHook = 0;
        f();
    }
    InSetLeds--;
}

static void FSetTm(void *C, ULONG Delay, ULONG Rate)
{
    (void)C;
    if (Depth != 0) {
        HostCallLocked++;
    }
    TmDelay = Delay;
    TmRate = Rate;
    TmCalls++;
}

static const RDCUNT_HOST Host = { 0, FLock, FUnlock, FRaise, FLower, FSetLeds, FSetTm };

/* ------------------------------------------------------------------ */
/* The fake class service callback                                      */
/* ------------------------------------------------------------------ */

#define LOG_MAX 512
static RDCUNT_INPUT In;
static int ClassDev;            /* its address is the class device */
static long Take = -1;          /* records taken at each call; -1 all */
static ULONG SvcCalls;
static ULONG SvcBadContext;     /* called unraised or with the lock held */
static ULONG SvcMost;           /* most records offered in one call */
static RDCUNT_KBD_REC KLog[LOG_MAX];
static ULONG KLogN;
static RDCUNT_MOU_REC MLog[LOG_MAX];
static ULONG MLogN;
static int Reenter;             /* the callback feeds one more key from inside */
static RDCUNT_KBD_STATE ReState;
static ULONG ReenterInner;      /* calls made while one ran */
static int InSvc;

static void Svc(void *Cls, void *Start, void *End, ULONG *Consumed, int Mouse)
{
    ULONG rec = Mouse ? sizeof(RDCUNT_MOU_REC) : sizeof(RDCUNT_KBD_REC);
    ULONG n = (ULONG)(((UCHAR *)End - (UCHAR *)Start) / rec);
    ULONG take = (Take < 0 || (ULONG)Take > n) ? n : (ULONG)Take;
    ULONG i;

    if (InSvc) {
        ReenterInner++;
    }
    InSvc++;
    SvcCalls++;
    if (Cls != &ClassDev || Raised <= 0 || Depth != 0) {
        SvcBadContext++;
    }
    if (n > SvcMost) {
        SvcMost = n;
    }
    for (i = 0; i < take; i++) {
        if (Mouse && MLogN < LOG_MAX) {
            MLog[MLogN++] = ((RDCUNT_MOU_REC *)Start)[i];
        } else if (!Mouse && KLogN < LOG_MAX) {
            KLog[KLogN++] = ((RDCUNT_KBD_REC *)Start)[i];
        }
    }
    *Consumed = take;
    if (Reenter) {
        USB_KEY_EVENT e;
        Reenter = 0;
        e.Usage = 0x05;     /* b */
        e.Flags = UKEY_MAKE;
        RdcuNtKeys(&In, &ReState, &e, 1);
    }
    InSvc--;
}

static void KSvc(void *Cls, void *Start, void *End, ULONG *Consumed)
{
    Svc(Cls, Start, End, Consumed, 0);
}

static void MSvc(void *Cls, void *Start, void *End, ULONG *Consumed)
{
    Svc(Cls, Start, End, Consumed, 1);
}

static ULONG Req(ULONG Port, ULONG Code, void *Type3, void *Buf, ULONG InLen, ULONG OutLen, ULONG *Info);

/* request B of the two-requests checks: lights Caps and Num, typematic
   1000 ms at 5 a second */
static void SetLedsB(void)
{
    RDCUNT_INDICATORS b;
    ULONG info;

    b.UnitId = 0;
    b.LedFlags = RDCUNT_CAPS_LOCK_ON | RDCUNT_NUM_LOCK_ON;
    Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_SET_INDICATORS, 0, &b, 4, 0, &info);
}

static void SetTmB(void)
{
    RDCUNT_TYPEMATIC b;
    ULONG info;

    b.UnitId = 0;
    b.Rate = 5;
    b.Delay = 1000;
    Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_SET_TYPEMATIC, 0, &b, 6, 0, &info);
}

static ULONG Req(ULONG Port, ULONG Code, void *Type3, void *Buf, ULONG InLen, ULONG OutLen, ULONG *Info)
{
    return RdcuNtRequest(&In, Port, Code, Type3, Buf, InLen, OutLen, Info);
}

static void Fresh(ULONG Os)
{
    RdcuNtInit(&In, &Host, Os);
    Take = -1;
    SvcCalls = 0;
    SvcMost = 0;
    KLogN = 0;
    MLogN = 0;
    Reenter = 0;
    ReenterInner = 0;
    LedsCalls = 0;
    TmCalls = 0;
}

/* connects the class driver to a port and enables it once */
static void Open(ULONG Port)
{
    RDCUNT_CONNECT cd;
    ULONG info;

    cd.ClassDeviceObject = &ClassDev;
    cd.ClassService = Port == RDCUNT_PORT_KEYBOARD ? KSvc : MSvc;
    EQ(Req(Port, Port == RDCUNT_PORT_KEYBOARD ? RDCUNT_IOCTL_KBD_CONNECT : RDCUNT_IOCTL_MOU_CONNECT, &cd, 0,
           sizeof(cd), 0, &info), RDCUNT_STATUS_SUCCESS, "open: connect");
    EQ(Req(Port, Port == RDCUNT_PORT_KEYBOARD ? RDCUNT_IOCTL_KBD_ENABLE : RDCUNT_IOCTL_MOU_ENABLE, 0, 0, 0, 0,
           &info), RDCUNT_STATUS_SUCCESS, "open: enable");
}

static void Key(RDCUNT_KBD_STATE *S, USHORT Usage, USHORT Flags)
{
    USB_KEY_EVENT e;

    e.Usage = Usage;
    e.Flags = Flags;
    RdcuNtKeys(&In, S, &e, 1);
}

static void Mouse(USHORT Flags, SHORT Wheel, SHORT Pan, int Abs, LONG X, LONG Y)
{
    USB_MOUSE_EVENT e;

    e.ButtonFlags = Flags;
    e.Wheel = Wheel;
    e.Pan = Pan;
    e.Absolute = (UCHAR)Abs;
    e.Pad = 0;
    e.X = X;
    e.Y = Y;
    RdcuNtPointer(&In, &e);
}

/* ------------------------------------------------------------------ */
/* The layouts and the values of the DDK                                */
/* ------------------------------------------------------------------ */

static void TestLayouts(void)
{
    EQ(sizeof(RDCUNT_KBD_REC), 12, "KEYBOARD_INPUT_DATA is 12 bytes");
    EQ(offsetof(RDCUNT_KBD_REC, MakeCode), 2, "MakeCode at 2");
    EQ(offsetof(RDCUNT_KBD_REC, Flags), 4, "Flags at 4");
    EQ(offsetof(RDCUNT_KBD_REC, ExtraInformation), 8, "ExtraInformation at 8");
    EQ(sizeof(RDCUNT_MOU_REC), 24, "MOUSE_INPUT_DATA is 24 bytes");
    EQ(offsetof(RDCUNT_MOU_REC, ButtonFlags), 4, "ButtonFlags at 4");
    EQ(offsetof(RDCUNT_MOU_REC, ButtonData), 6, "ButtonData at 6");
    EQ(offsetof(RDCUNT_MOU_REC, LastX), 12, "LastX at 12");
    EQ(offsetof(RDCUNT_MOU_REC, LastY), 16, "LastY at 16");
    EQ(sizeof(RDCUNT_TYPEMATIC), 6, "KEYBOARD_TYPEMATIC_PARAMETERS is 6 bytes");
    EQ(sizeof(RDCUNT_INDICATORS), 4, "KEYBOARD_INDICATOR_PARAMETERS is 4 bytes");
    EQ(sizeof(RDCUNT_KBD_ATTR), 28, "KEYBOARD_ATTRIBUTES is 28 bytes");
    EQ(offsetof(RDCUNT_KBD_ATTR, InputDataQueueLength), 12, "InputDataQueueLength at 12");
    EQ(offsetof(RDCUNT_KBD_ATTR, KeyRepeatMaximum), 22, "KeyRepeatMaximum at 22");
    EQ(sizeof(RDCUNT_MOU_ATTR), 12, "MOUSE_ATTRIBUTES is 12 bytes");
    EQ(offsetof(RDCUNT_MOU_ATTR, InputDataQueueLength), 8, "its InputDataQueueLength at 8");
    EQ(RDCUNT_TRANSLATION_BYTES, 14, "the translation of three indicators is 14 bytes");
    EQ(RDCUNT_IOCTL_KBD_CONNECT, 0x000B0203L, "IOCTL_INTERNAL_KEYBOARD_CONNECT");
    EQ(RDCUNT_IOCTL_KBD_DISCONNECT, 0x000B0403L, "IOCTL_INTERNAL_KEYBOARD_DISCONNECT");
    EQ(RDCUNT_IOCTL_KBD_ENABLE, 0x000B0803L, "IOCTL_INTERNAL_KEYBOARD_ENABLE");
    EQ(RDCUNT_IOCTL_KBD_DISABLE, 0x000B1003L, "IOCTL_INTERNAL_KEYBOARD_DISABLE");
    EQ(RDCUNT_IOCTL_KBD_ATTRIBUTES, 0x000B0000L, "IOCTL_KEYBOARD_QUERY_ATTRIBUTES");
    EQ(RDCUNT_IOCTL_KBD_SET_TYPEMATIC, 0x000B0004L, "IOCTL_KEYBOARD_SET_TYPEMATIC");
    EQ(RDCUNT_IOCTL_KBD_SET_INDICATORS, 0x000B0008L, "IOCTL_KEYBOARD_SET_INDICATORS");
    EQ(RDCUNT_IOCTL_KBD_TYPEMATIC, 0x000B0020L, "IOCTL_KEYBOARD_QUERY_TYPEMATIC");
    EQ(RDCUNT_IOCTL_KBD_INDICATORS, 0x000B0040L, "IOCTL_KEYBOARD_QUERY_INDICATORS");
    EQ(RDCUNT_IOCTL_KBD_TRANSLATION, 0x000B0080L, "IOCTL_KEYBOARD_QUERY_INDICATOR_TRANSLATION");
    EQ(RDCUNT_IOCTL_MOU_CONNECT, 0x000F0203L, "IOCTL_INTERNAL_MOUSE_CONNECT");
    EQ(RDCUNT_IOCTL_MOU_ATTRIBUTES, 0x000F0000L, "IOCTL_MOUSE_QUERY_ATTRIBUTES");
}

/* ------------------------------------------------------------------ */
/* Usages to scan code set 1                                            */
/* ------------------------------------------------------------------ */

static ULONG One(RDCUNT_KBD_STATE *S, USHORT Usage, USHORT Flags, RDCUNT_KBD_REC *Out)
{
    USB_KEY_EVENT e;

    e.Usage = Usage;
    e.Flags = Flags;
    return RdcuNtKeyToSet1(S, &e, Out);
}

static void TestKeys(void)
{
    RDCUNT_KBD_STATE s;
    RDCUNT_KBD_STATE t;
    RDCUNT_KBD_REC o[RDCUNT_KEY_MAX_OUT];

    s.ModsDown = 0;
    t.ModsDown = 0;
    EQ(One(&s, 0x04, UKEY_MAKE, o), 1, "a: one record");
    EQ(o[0].MakeCode, 0x1E, "a: 1E");
    EQ(o[0].Flags, RDCUNT_KEY_MAKE, "a: make");
    EQ(One(&s, 0x04, UKEY_BREAK, o), 1, "a up: one record");
    EQ(o[0].Flags, RDCUNT_KEY_BREAK, "a up: break");
    EQ(One(&s, 0x1D, UKEY_MAKE, o), 1, "z");
    EQ(o[0].MakeCode, 0x2C, "z: 2C");
    EQ(One(&s, 0x28, UKEY_MAKE, o), 1, "Enter");
    EQ(o[0].MakeCode, 0x1C, "Enter: 1C");
    EQ(One(&s, 0x45, UKEY_MAKE, o), 1, "F12");
    EQ(o[0].MakeCode, 0x58, "F12: 58");
    EQ(One(&s, 0x52, UKEY_MAKE, o), 1, "Up");
    EQ(o[0].MakeCode, 0x48, "Up: 48");
    EQ(o[0].Flags, RDCUNT_KEY_E0, "Up: E0 make");
    EQ(One(&s, 0x52, UKEY_BREAK, o), 1, "Up let go");
    EQ(o[0].Flags, RDCUNT_KEY_E0 | RDCUNT_KEY_BREAK, "Up: E0 break");
    EQ(One(&s, 0x58, UKEY_MAKE, o), 1, "keypad Enter");
    EQ(o[0].MakeCode * 16 + o[0].Flags, 0x1C * 16 + RDCUNT_KEY_E0, "keypad Enter: E0 1C");
    EQ(One(&s, 0x73, UKEY_MAKE, o), 1, "F24, the table's last");
    EQ(o[0].MakeCode, 0x76, "F24: 76");
    EQ(One(&s, 0x74, UKEY_MAKE, o), 0, "past the table, not mapped: none");
    EQ(One(&s, 0x87, UKEY_MAKE, o), 1, "International1");
    EQ(o[0].MakeCode, 0x73, "International1: 73");
    EQ(One(&s, 0x85, UKEY_MAKE, o), 1, "keypad comma");
    EQ(o[0].MakeCode, 0x7E, "keypad comma: 7E");
    EQ(One(&s, 0x8C, UKEY_MAKE, o), 1, "International6");
    EQ(o[0].MakeCode, 0x5C, "International6: 5C");
    EQ(One(&s, 0x86, UKEY_MAKE, o), 0, "keypad equals (AS/400): none");
    EQ(One(&s, 0x00, UKEY_MAKE, o), 0, "usage 0: none");
    EQ(One(&s, 0x104, UKEY_MAKE, o), 0, "past page 7's byte, its low byte a key's: none");
    EQ(One(&s, 0x1E4, UKEY_MAKE, o), 0, "a usage whose low byte is a modifier's: none");
    EQ(s.ModsDown, 0, "and no modifier taken from it");

    /* modifiers */
    EQ(One(&s, 0xE0, UKEY_MAKE, o), 1, "left Ctrl");
    EQ(o[0].MakeCode * 16 + o[0].Flags, 0x1D * 16, "left Ctrl: 1D");
    EQ(One(&s, 0xE4, UKEY_MAKE, o), 1, "right Ctrl");
    EQ(o[0].MakeCode * 16 + o[0].Flags, 0x1D * 16 + RDCUNT_KEY_E0, "right Ctrl: E0 1D");
    EQ(One(&s, 0xE7, UKEY_MAKE, o), 1, "right GUI");
    EQ(o[0].MakeCode * 16 + o[0].Flags, 0x5C * 16 + RDCUNT_KEY_E0, "right GUI: E0 5C");
    EQ(s.ModsDown, 0x91, "three modifiers down");
    EQ(One(&s, 0xE7, UKEY_BREAK, o), 1, "right GUI up");
    EQ(o[0].Flags, RDCUNT_KEY_E0 | RDCUNT_KEY_BREAK, "right GUI up: E0 break");
    EQ(s.ModsDown, 0x11, "two left");

    /* Pause with Ctrl: Break, E0 46 make and break */
    EQ(One(&s, 0x48, UKEY_MAKE, o), 2, "Ctrl+Pause: two records");
    EQ(o[0].MakeCode * 16 + o[0].Flags, 0x46 * 16 + RDCUNT_KEY_E0, "Break: E0 46 make");
    EQ(o[1].MakeCode * 16 + o[1].Flags, 0x46 * 16 + (RDCUNT_KEY_E0 | RDCUNT_KEY_BREAK), "Break: E0 46 break");
    EQ(One(&s, 0x48, UKEY_BREAK, o), 0, "Pause's break: none");
    One(&s, 0xE0, UKEY_BREAK, o);
    EQ(s.ModsDown, 0x10, "right Ctrl alone");
    EQ(One(&s, 0x48, UKEY_MAKE, o), 2, "right Ctrl + Pause: Break too");
    One(&s, 0xE4, UKEY_BREAK, o);
    EQ(s.ModsDown, 0, "none down");
    EQ(One(&s, 0x48, UKEY_MAKE, o), 4, "Pause: four records");
    EQ(o[0].MakeCode * 16 + o[0].Flags, 0x1D * 16 + RDCUNT_KEY_E1, "Pause: E1 1D");
    EQ(o[1].MakeCode * 16 + o[1].Flags, 0x45 * 16, "Pause: 45");
    EQ(o[2].MakeCode * 16 + o[2].Flags, 0x1D * 16 + (RDCUNT_KEY_E1 | RDCUNT_KEY_BREAK), "Pause: E1 9D");
    EQ(o[3].MakeCode * 16 + o[3].Flags, 0x45 * 16 + RDCUNT_KEY_BREAK, "Pause: C5");

    /* Print Screen: E0 37; with Alt, SysRq 54 */
    EQ(One(&s, 0x46, UKEY_MAKE, o), 1, "Print Screen");
    EQ(o[0].MakeCode * 16 + o[0].Flags, 0x37 * 16 + RDCUNT_KEY_E0, "Print Screen: E0 37");
    One(&s, 0x46, UKEY_BREAK, o);
    One(&s, 0xE2, UKEY_MAKE, o);
    EQ(One(&s, 0x46, UKEY_MAKE, o), 1, "Alt+Print Screen");
    EQ(o[0].MakeCode * 16 + o[0].Flags, 0x54 * 16, "Alt+Print Screen: SysRq 54, no E0");
    EQ(One(&s, 0x46, UKEY_BREAK, o), 1, "SysRq let go");
    EQ(o[0].MakeCode * 16 + o[0].Flags, 0x54 * 16 + RDCUNT_KEY_BREAK, "SysRq: 54 break");
    One(&s, 0xE2, UKEY_BREAK, o);
    One(&s, 0xE6, UKEY_MAKE, o);
    EQ(One(&s, 0x46, UKEY_MAKE, o), 1, "right Alt+Print Screen");
    EQ(o[0].MakeCode, 0x54, "right Alt+Print Screen: SysRq");
    EQ(One(&s, 0x46, UKEY_BREAK, o), 1, "SysRq let go, right Alt");
    EQ(o[0].MakeCode * 16 + o[0].Flags, 0x54 * 16 + RDCUNT_KEY_BREAK, "SysRq, right Alt: 54 break");
    One(&s, 0xE6, UKEY_BREAK, o);
    EQ(One(&s, 0xE1, UKEY_MAKE, o), 1, "left Shift");
    EQ(o[0].MakeCode * 16 + o[0].Flags, 0x2A * 16, "left Shift: 2A");
    EQ(One(&s, 0xE3, UKEY_MAKE, o), 1, "left GUI");
    EQ(o[0].MakeCode * 16 + o[0].Flags, 0x5B * 16 + RDCUNT_KEY_E0, "left GUI: E0 5B");
    EQ(One(&s, 0xE5, UKEY_MAKE, o), 1, "right Shift");
    EQ(o[0].MakeCode * 16 + o[0].Flags, 0x36 * 16, "right Shift: 36");
    EQ(One(&s, 0xE6, UKEY_MAKE, o), 1, "right Alt");
    EQ(o[0].MakeCode * 16 + o[0].Flags, 0x38 * 16 + RDCUNT_KEY_E0, "right Alt: E0 38");
    EQ(s.ModsDown, 0x6A, "Shifts, left GUI and right Alt down");
    One(&s, 0xE1, UKEY_BREAK, o);
    One(&s, 0xE3, UKEY_BREAK, o);
    One(&s, 0xE5, UKEY_BREAK, o);
    One(&s, 0xE6, UKEY_BREAK, o);
    EQ(s.ModsDown, 0, "all let go");

    /* each keyboard's own modifiers (question 611) */
    One(&s, 0xE0, UKEY_MAKE, o);
    EQ(One(&t, 0x48, UKEY_MAKE, o), 4, "Ctrl held on another keyboard: Pause here stays Pause");
    One(&t, 0xE2, UKEY_MAKE, o);
    EQ(One(&s, 0x46, UKEY_MAKE, o), 1, "Alt held on another keyboard");
    EQ(o[0].MakeCode * 16 + o[0].Flags, 0x37 * 16 + RDCUNT_KEY_E0, "Print Screen here stays Print Screen");
    One(&t, 0xE0, UKEY_MAKE, o);
    One(&s, 0xE0, UKEY_BREAK, o);
    EQ(t.ModsDown, 0x05, "the other keyboard's Ctrl stays down when this one lets its Ctrl go");
    EQ(One(&t, 0x48, UKEY_MAKE, o), 2, "so its Pause is Break");
}

/* ------------------------------------------------------------------ */
/* The queue alone                                                      */
/* ------------------------------------------------------------------ */

static int QKeep(const void *R)
{
    return (((const RDCUNT_KBD_REC *)R)->Flags & RDCUNT_KEY_BREAK) != 0;
}

static void QPut(RDCUHC_INQ *Q, USHORT Code, USHORT Flags)
{
    RDCUNT_KBD_REC r;

    r.UnitId = 0;
    r.MakeCode = Code;
    r.Flags = Flags;
    r.Reserved = 0;
    r.ExtraInformation = 0;
    RdcuHcInqPut(Q, &r);
}

static unsigned long QCodes(RDCUHC_INQ *Q)
{
    unsigned long v = 0;
    unsigned long i;

    for (i = 0; i < Q->Count; i++) {
        v = v * 10 + ((RDCUNT_KBD_REC *)RdcuHcInqAt(Q, i))->MakeCode;
    }
    return v;
}

static void TestQueue(void)
{
    RDCUNT_KBD_REC buf[4];
    RDCUNT_KBD_REC out[4];
    RDCUHC_INQ q;

    RdcuHcInqInit(&q, buf, sizeof(RDCUNT_KBD_REC), 4, QKeep);
    QPut(&q, 1, 0);
    QPut(&q, 2, RDCUNT_KEY_BREAK);
    QPut(&q, 3, 0);
    EQ(RdcuHcInqOffer(&q, out, 2), 2, "queue: two of three offered");
    EQ(RdcuHcInqOffer(&q, out, 2), 0, "queue: none while two are in flight");
    EQ(RdcuHcInqTaken(&q, 1), 1, "queue: one taken");
    EQ(QCodes(&q), 23, "queue: 2 and 3 stay, in order");
    QPut(&q, 4, 0);
    QPut(&q, 5, 0);
    EQ(QCodes(&q), 2345, "queue: full");
    QPut(&q, 6, RDCUNT_KEY_BREAK);
    EQ(QCodes(&q), 2456, "queue: full, a break in: the oldest make gives way");
    EQ(q.Dropped, 1, "queue: one lost");
    RdcuHcInqOffer(&q, out, 4);
    QPut(&q, 7, RDCUNT_KEY_BREAK);
    EQ(QCodes(&q), 2456, "queue: every record in flight: the new one is lost, a break too");
    EQ(q.Dropped, 2, "queue: two lost");
    EQ(RdcuHcInqTaken(&q, 9), 4, "queue: a count above what was offered is all of it");
    EQ(q.Count, 0, "queue: empty");
}

/* ------------------------------------------------------------------ */
/* The keyboard port                                                    */
/* ------------------------------------------------------------------ */

static void TestKbdPort(void)
{
    RDCUNT_KBD_STATE s;
    RDCUNT_CONNECT cd;
    ULONG info = 99;
    ULONG i;

    s.ModsDown = 0;
    Fresh(0x400);
    Key(&s, 0x04, UKEY_MAKE);
    EQ(SvcCalls, 0, "no class driver: nothing offered");
    EQ(In.Kbd.Q.Count, 0, "no class driver: nothing kept");

    cd.ClassDeviceObject = &ClassDev;
    cd.ClassService = KSvc;
    EQ(Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_CONNECT, &cd, 0, sizeof(cd) - 1, 0, &info),
       RDCUNT_STATUS_INVALID_PARAMETER, "connect: short input refused");
    EQ(info, 0, "connect: Information 0");
    EQ(Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_CONNECT, 0, 0, sizeof(cd), 0, &info),
       RDCUNT_STATUS_INVALID_PARAMETER, "connect: no buffer refused");
    EQ(Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_CONNECT, &cd, 0, sizeof(cd), 0, &info),
       RDCUNT_STATUS_SUCCESS, "connect");
    EQ(Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_CONNECT, &cd, 0, sizeof(cd), 0, &info),
       RDCUNT_STATUS_SHARING_VIOLATION, "a second connect refused");
    EQ(Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_DISCONNECT, 0, 0, 0, 0, &info),
       RDCUNT_STATUS_NOT_IMPLEMENTED, "disconnect: not implemented, as NT's ports");
    EQ(In.Kbd.Service == KSvc, 1, "the connection stays");
    Key(&s, 0x04, UKEY_MAKE);
    EQ(SvcCalls, 0, "connected, not enabled: nothing offered");
    EQ(In.Kbd.Q.Count, 0, "connected, not enabled: nothing kept");
    EQ(Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_ENABLE, 0, 0, 0, 0, &info), RDCUNT_STATUS_SUCCESS, "enable");
    Key(&s, 0x04, UKEY_MAKE);
    EQ(SvcCalls, 1, "enabled: offered");
    EQ(KLogN, 1, "one record");
    EQ(KLog[0].MakeCode, 0x1E, "the record: 1E");
    EQ(SvcBadContext, 0, "the callback raised, the lock not held");
    EQ(Raised, 0, "lowered after");

    /* enable counted, disable not below 0 */
    Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_ENABLE, 0, 0, 0, 0, &info);
    Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_DISABLE, 0, 0, 0, 0, &info);
    Key(&s, 0x05, UKEY_MAKE);
    EQ(KLogN, 2, "enabled twice, disabled once: still offered");
    Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_DISABLE, 0, 0, 0, 0, &info);
    Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_DISABLE, 0, 0, 0, 0, &info);
    EQ(In.Kbd.Enabled, 0, "disabled: the count stops at 0");
    Key(&s, 0x06, UKEY_MAKE);
    EQ(KLogN, 2, "disabled: not offered");
    Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_ENABLE, 0, 0, 0, 0, &info);
    Key(&s, 0x07, UKEY_MAKE);
    EQ(KLogN, 3, "one enable after the disables: offered");

    /* kept while enabled, then disabled: not offered until enabled again */
    Take = 0;
    Key(&s, 0x08, UKEY_MAKE);
    EQ(In.Kbd.Q.Count, 1, "taken none: kept");
    Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_DISABLE, 0, 0, 0, 0, &info);
    Take = -1;
    SvcCalls = 0;
    RdcuNtRetry(&In, RDCUNT_PORT_KEYBOARD);
    EQ(SvcCalls, 0, "disabled: a kept record not offered");
    Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_ENABLE, 0, 0, 0, 0, &info);
    RdcuNtRetry(&In, RDCUNT_PORT_KEYBOARD);
    EQ(KLogN * 256 + KLog[3].MakeCode, 4 * 256 + 0x12, "enabled again: offered (e)");

    /* the class driver takes fewer than offered: the rest stay, in order */
    Take = 1;
    {
        USB_KEY_EVENT ev[3];
        ev[0].Usage = 0x1E; ev[0].Flags = UKEY_MAKE;   /* 1 */
        ev[1].Usage = 0x1F; ev[1].Flags = UKEY_MAKE;   /* 2 */
        ev[2].Usage = 0x20; ev[2].Flags = UKEY_MAKE;   /* 3 */
        SvcCalls = 0;
        RdcuNtKeys(&In, &s, ev, 3);
    }
    EQ(KLogN, 7, "taking one at a time, all three reach it");
    EQ(KLog[4].MakeCode * 256 + KLog[5].MakeCode * 16 + KLog[6].MakeCode, 0x02 * 256 + 0x03 * 16 + 0x04, "in order");
    EQ(SvcCalls, 3, "three offers");
    Take = 0;
    Key(&s, 0x21, UKEY_MAKE);                                  /* 4: 05 */
    EQ(In.Kbd.Q.Count, 1, "taken none: kept");
    Take = -1;
    EQ(RdcuNtRetry(&In, RDCUNT_PORT_KEYBOARD), 0, "retry: none lost");
    EQ(KLogN, 8, "retry: offered again and taken");
    EQ(KLog[7].MakeCode, 0x05, "the kept record");
    EQ(In.Kbd.Q.Count, 0, "retry: the queue empty");

    /* a delivery from inside the callback leaves its record to the one at work */
    Reenter = 1;
    ReState.ModsDown = 0;
    Key(&s, 0x22, UKEY_MAKE);                                  /* 5: 06 */
    EQ(ReenterInner, 0, "the callback is not entered again from inside itself");
    EQ(KLogN, 10, "both records reach it");
    EQ(KLog[8].MakeCode * 256 + KLog[9].MakeCode, 0x06 * 256 + 0x30, "the outer key, then the inner (b)");

    /* chunks of 32 */
    Take = 0;
    for (i = 0; i < 40; i++) {
        Key(&s, 0x04, (USHORT)((i & 1) ? UKEY_BREAK : UKEY_MAKE));
    }
    EQ(In.Kbd.Q.Count, 40, "forty kept");
    Take = -1;
    SvcMost = 0;
    SvcCalls = 0;
    RdcuNtRetry(&In, RDCUNT_PORT_KEYBOARD);
    EQ(SvcMost, RDCUNT_CHUNK, "at most 32 offered at once");
    EQ(SvcCalls, 2, "forty in two offers");
    EQ(In.Kbd.Q.Count, 0, "all taken");

    /* full: a make gives way before a break; losses counted */
    Take = 0;
    for (i = 0; i < RDCUNT_KBD_QUEUE; i++) {
        Key(&s, 0x04, (USHORT)(i < 4 ? UKEY_MAKE : UKEY_BREAK));
    }
    Key(&s, 0x05, UKEY_BREAK);
    EQ(In.Kbd.Q.Count, RDCUNT_KBD_QUEUE, "full");
    {
        ULONG makes = 0;
        for (i = 0; i < In.Kbd.Q.Count; i++) {
            if (!(((RDCUNT_KBD_REC *)RdcuHcInqAt(&In.Kbd.Q, i))->Flags & RDCUNT_KEY_BREAK)) {
                makes++;
            }
        }
        EQ(makes, 3, "full, a break in: the oldest make gave way");
    }
    EQ(RdcuNtRetry(&In, RDCUNT_PORT_KEYBOARD) >= 1, 1, "losses counted");
    EQ(LockFaults, 0, "the lock taken once at a time and released");
    EQ(RaiseFaults, 0, "raised and lowered in pairs");
}

/* ------------------------------------------------------------------ */
/* The keyboard requests                                                */
/* ------------------------------------------------------------------ */

static void TestKbdRequests(void)
{
    RDCUNT_KBD_ATTR a;
    RDCUNT_TYPEMATIC tm;
    RDCUNT_INDICATORS ind;
    USHORT tr[8];
    ULONG info = 0;

    Fresh(0x400);
    EQ(Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_ATTRIBUTES, 0, &a, 0, sizeof(a) - 1, &info),
       RDCUNT_STATUS_BUFFER_TOO_SMALL, "attributes: short buffer");
    EQ(Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_ATTRIBUTES, 0, &a, 0, sizeof(a), &info), RDCUNT_STATUS_SUCCESS,
       "attributes");
    EQ(info, 28, "attributes: 28 bytes");
    EQ(a.Type * 256 + a.Subtype, 4 * 256, "an enhanced 101 or 102 key keyboard, type 4");
    EQ(a.KeyboardMode, 1, "scan code set 1");
    EQ(a.NumberOfFunctionKeys, 12, "12 function keys");
    EQ(a.NumberOfIndicators, 3, "3 indicators");
    EQ(a.NumberOfKeysTotal, 101, "101 keys");
    EQ(a.InputDataQueueLength, 128 * 12, "queue length in bytes, the queue's 128 records");
    EQ(a.KeyRepeatMinimum.Rate * 10000L + a.KeyRepeatMinimum.Delay, 2 * 10000L + 250, "repeat minimum 2 per s, 250 ms");
    EQ(a.KeyRepeatMaximum.Rate * 10000L + a.KeyRepeatMaximum.Delay, 30 * 10000L + 1000, "repeat maximum 30 per s, 1000 ms");

    EQ(Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_TYPEMATIC, 0, &tm, 0, sizeof(tm), &info), RDCUNT_STATUS_SUCCESS,
       "typematic");
    EQ(tm.Rate * 10000L + tm.Delay, 30 * 10000L + 500, "typematic at start: 30 per s, 500 ms");
    EQ(info, 6, "typematic: 6 bytes");
    EQ(Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_TYPEMATIC, 0, &tm, 0, 5, &info),
       RDCUNT_STATUS_BUFFER_TOO_SMALL, "typematic: short buffer");
    tm.UnitId = 0;
    tm.Rate = 12;
    tm.Delay = 750;
    EQ(Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_SET_TYPEMATIC, 0, &tm, 5, 0, &info),
       RDCUNT_STATUS_BUFFER_TOO_SMALL, "set typematic: short input");
    EQ(TmCalls, 0, "set typematic refused: nothing passed down");
    EQ(Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_SET_TYPEMATIC, 0, &tm, 6, 0, &info), RDCUNT_STATUS_SUCCESS,
       "set typematic");
    EQ(TmCalls, 1, "passed down once");
    EQ(TmDelay * 1000 + TmRate, 750 * 1000 + 12, "the delay and the rate, in that order");
    tm.Rate = 0;
    tm.Delay = 0;
    Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_TYPEMATIC, 0, &tm, 0, sizeof(tm), &info);
    EQ(tm.Rate * 10000L + tm.Delay, 12 * 10000L + 750, "typematic read back");

    EQ(Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_INDICATORS, 0, &ind, 0, sizeof(ind), &info),
       RDCUNT_STATUS_SUCCESS, "indicators");
    EQ(ind.LedFlags, 0, "no lights at start");
    EQ(info, 4, "indicators: 4 bytes");
    EQ(Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_INDICATORS, 0, &ind, 0, 3, &info),
       RDCUNT_STATUS_BUFFER_TOO_SMALL, "indicators: short buffer");
    ind.UnitId = 0;
    ind.LedFlags = RDCUNT_CAPS_LOCK_ON | RDCUNT_SCROLL_LOCK_ON;
    EQ(Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_SET_INDICATORS, 0, &ind, 3, 0, &info),
       RDCUNT_STATUS_BUFFER_TOO_SMALL, "set indicators: short input");
    EQ(LedsCalls, 0, "set indicators refused: nothing passed down");
    EQ(Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_SET_INDICATORS, 0, &ind, 4, 0, &info), RDCUNT_STATUS_SUCCESS,
       "set indicators");
    EQ(LedsCalls * 16 + LedsSent, 16 + 5, "the lights passed down once, as NT's bits");
    ind.LedFlags = 0;
    Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_INDICATORS, 0, &ind, 0, sizeof(ind), &info);
    EQ(ind.LedFlags, 5, "indicators read back");
    EQ(HostCallLocked, 0, "lights and typematic passed down with the lock not held");

    /* two requests at once: B sets its lights after A has kept its own and
       before A passes them down; the keyboards end with B's, which a query
       answers */
    LedsCalls = 0;
    ind.LedFlags = 1;
    UnlockHook = SetLedsB;
    Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_SET_INDICATORS, 0, &ind, 4, 0, &info);
    EQ(LedsSent, 6, "B set after A kept its own: the keyboards end with B's lights");
    ind.LedFlags = 0;
    Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_INDICATORS, 0, &ind, 0, sizeof(ind), &info);
    EQ(ind.LedFlags, 6, "and a query answers B's");
    /* B set while A's lights are being passed down: passed after, not inside */
    LedsCalls = 0;
    SetLedsNested = 0;
    ind.LedFlags = 1;
    SetLedsHook = SetLedsB;
    Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_SET_INDICATORS, 0, &ind, 4, 0, &info);
    EQ(SetLedsNested, 0, "B set while A's are passed down: not passed from inside A's");
    EQ(LedsCalls * 16 + LedsSent, 2 * 16 + 6, "A's, then B's");
    /* the same for the typematic */
    TmCalls = 0;
    tm.Rate = 20;
    tm.Delay = 250;
    UnlockHook = SetTmB;
    Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_SET_TYPEMATIC, 0, &tm, 6, 0, &info);
    EQ(TmDelay * 1000 + TmRate, 1000 * 1000 + 5, "B's typematic set after A kept its own: B's passed down last");
    Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_TYPEMATIC, 0, &tm, 0, sizeof(tm), &info);
    EQ(tm.Rate * 10000L + tm.Delay, 5 * 10000L + 1000, "and a query answers B's");

    EQ(Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_TRANSLATION, 0, tr, 0, 13, &info),
       RDCUNT_STATUS_BUFFER_TOO_SMALL, "translation: short buffer");
    EQ(Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_KBD_TRANSLATION, 0, tr, 0, 14, &info), RDCUNT_STATUS_SUCCESS,
       "translation");
    EQ(info, 14, "translation: 14 bytes");
    EQ(tr[0], 3, "three indicator keys");
    EQ(tr[1] * 16 + tr[2], 0x3A * 16 + RDCUNT_CAPS_LOCK_ON, "Caps Lock 3A");
    EQ(tr[3] * 16 + tr[4], 0x45 * 16 + RDCUNT_NUM_LOCK_ON, "Num Lock 45");
    EQ(tr[5] * 16 + tr[6], 0x46 * 16 + RDCUNT_SCROLL_LOCK_ON, "Scroll Lock 46");

    EQ(Req(RDCUNT_PORT_KEYBOARD, RDCUNT_IOCTL_MOU_ATTRIBUTES, 0, &a, 0, sizeof(a), &info),
       RDCUNT_STATUS_INVALID_REQUEST, "a pointer request to the keyboard port: refused");
    EQ(Req(RDCUNT_PORT_KEYBOARD, RDCUNT_CTL(RDCUNT_DEVICE_KEYBOARD, 0x0040, RDCUNT_METHOD_BUFFERED), 0, &a, 0,
           sizeof(a), &info), RDCUNT_STATUS_INVALID_REQUEST, "IOCTL_KEYBOARD_INSERT_DATA: refused");
    EQ(info, 0, "refused: Information 0");
}

/* ------------------------------------------------------------------ */
/* The pointer port                                                     */
/* ------------------------------------------------------------------ */

static void TestPointer(void)
{
    RDCUNT_MOU_ATTR a;
    ULONG info;

    Fresh(0x400);
    Mouse(UMOU_LEFT_DOWN, 0, 0, 0, 3, -2);
    EQ(SvcCalls, 0, "no class driver: nothing offered");
    Open(RDCUNT_PORT_POINTER);
    Mouse(UMOU_LEFT_DOWN, 0, 0, 0, 3, -2);
    EQ(MLogN, 1, "a record");
    EQ(MLog[0].ButtonFlags, UMOU_LEFT_DOWN, "the left button down");
    EQ(MLog[0].Flags, RDCUNT_MOUSE_MOVE_RELATIVE, "relative");
    EQ(MLog[0].LastX * 100 + MLog[0].LastY, 3 * 100 - 2, "the motion");
    EQ(MLog[0].ButtonData + MLog[0].RawButtons + MLog[0].ExtraInformation + MLog[0].UnitId, 0, "the rest zero");
    EQ(SvcBadContext, 0, "the callback raised, the lock not held");
    Mouse(0, 0, 0, 0, 0, 0);
    EQ(MLogN, 1, "nothing to tell: no record");
    Mouse(0, 0, 5, 0, 0, 0);
    EQ(MLogN, 1, "the horizontal wheel alone: no record");
    Mouse(0, 0, 0, 1, 0, 0);
    EQ(MLogN, 2, "absolute at 0,0: a record");
    EQ(MLog[1].Flags, RDCUNT_MOUSE_MOVE_ABSOLUTE, "absolute");
    Mouse(0, 0, 0, 1, 65535, 32768);
    EQ(MLog[2].LastX, 65535, "absolute X");
    EQ(MLog[2].LastY, 32768, "absolute Y");
    Mouse(UMOU_WHEEL, -2, 0, 0, 0, 0);
    EQ(MLogN, 4, "NT 4.0, the wheel: a record");
    EQ(MLog[3].ButtonFlags, RDCUNT_MOUSE_WHEEL, "MOUSE_WHEEL");
    EQ(MLog[3].ButtonData, 0xFF10, "two detents towards the user: -240");
    Mouse(UMOU_WHEEL, 1, 0, 0, 0, 0);
    EQ(MLog[4].ButtonData, 120, "one detent away: 120");
    Mouse(UMOU_B4_DOWN | UMOU_LEFT_UP, 0, 0, 0, 0, 0);
    EQ(MLog[5].ButtonFlags, UMOU_LEFT_UP, "button 4 not given on NT 4.0, the left button's let go is");
    Mouse(UMOU_B5_DOWN, 0, 0, 0, 0, 0);
    EQ(MLogN, 6, "button 5 alone: no record");
    Mouse(UMOU_B4_UP | UMOU_B5_UP, 0, 0, 0, 1, 0);
    EQ(MLog[6].ButtonFlags, 0, "buttons 4 and 5 let go, with motion: the motion alone");
    Mouse(UMOU_RIGHT_DOWN | UMOU_MIDDLE_DOWN | UMOU_RIGHT_UP | UMOU_MIDDLE_UP, 0, 0, 0, 0, 0);
    EQ(MLog[7].ButtonFlags, 0x3C, "right and middle given");

    EQ(Req(RDCUNT_PORT_POINTER, RDCUNT_IOCTL_MOU_ATTRIBUTES, 0, &a, 0, sizeof(a) - 1, &info),
       RDCUNT_STATUS_BUFFER_TOO_SMALL, "attributes: short buffer");
    EQ(Req(RDCUNT_PORT_POINTER, RDCUNT_IOCTL_MOU_ATTRIBUTES, 0, &a, 0, sizeof(a), &info), RDCUNT_STATUS_SUCCESS,
       "attributes");
    EQ(info, 12, "attributes: 12 bytes");
    EQ(a.MouseIdentifier, RDCUNT_MOUSE_I8042, "no wheel told: a mouse");
    EQ(a.NumberOfButtons, 3, "three buttons");
    EQ(a.SampleRate, 100, "100 reports a second");
    EQ(a.InputDataQueueLength, 64 * 24, "queue length in bytes, the queue's 64 records");
    RdcuNtPointerWheel(&In, 1);
    Req(RDCUNT_PORT_POINTER, RDCUNT_IOCTL_MOU_ATTRIBUTES, 0, &a, 0, sizeof(a), &info);
    EQ(a.MouseIdentifier, RDCUNT_WHEELMOUSE_I8042, "NT 4.0, a wheel: a wheel mouse");
    EQ(a.NumberOfButtons, 3, "still three buttons");
    EQ(Req(RDCUNT_PORT_POINTER, RDCUNT_IOCTL_MOU_DISCONNECT, 0, 0, 0, 0, &info), RDCUNT_STATUS_NOT_IMPLEMENTED,
       "pointer disconnect: not implemented");
    EQ(Req(RDCUNT_PORT_POINTER, RDCUNT_IOCTL_KBD_ATTRIBUTES, 0, &a, 0, sizeof(a), &info),
       RDCUNT_STATUS_INVALID_REQUEST, "a keyboard request to the pointer port: refused");
    Req(RDCUNT_PORT_POINTER, RDCUNT_IOCTL_MOU_DISABLE, 0, 0, 0, 0, &info);
    Mouse(UMOU_LEFT_DOWN, 0, 0, 0, 0, 0);
    EQ(MLogN, 8, "disabled: nothing offered");
    EQ(In.Mou.Q.Count, 0, "disabled: nothing kept");

    /* NT 3.51: no wheel */
    Fresh(0x333);
    Open(RDCUNT_PORT_POINTER);
    Mouse(UMOU_WHEEL, 1, 0, 0, 0, 0);
    EQ(MLogN, 0, "NT 3.51, the wheel alone: no record");
    Mouse(UMOU_WHEEL | UMOU_LEFT_DOWN, 1, 0, 0, 0, 0);
    EQ(MLog[0].ButtonFlags, UMOU_LEFT_DOWN, "NT 3.51, the wheel with a button: the button alone");
    EQ(MLog[0].ButtonData, 0, "and no wheel data");
    RdcuNtPointerWheel(&In, 1);
    Req(RDCUNT_PORT_POINTER, RDCUNT_IOCTL_MOU_ATTRIBUTES, 0, &a, 0, sizeof(a), &info);
    EQ(a.MouseIdentifier, RDCUNT_MOUSE_I8042, "NT 3.51, a wheel: a mouse without one");
    /* NT 3.1, no PsGetVersion: taken as 3.10 */
    Fresh(0x30A);
    Open(RDCUNT_PORT_POINTER);
    Mouse(UMOU_WHEEL, -1, 0, 0, 2, 0);
    EQ(MLog[0].ButtonFlags, 0, "NT 3.1, the wheel with motion: the motion alone");

    /* the pointer queue: a button change kept over motion */
    Fresh(0x400);
    Open(RDCUNT_PORT_POINTER);
    Take = 0;
    {
        int i;
        for (i = 0; i < RDCUNT_MOU_QUEUE + 4; i++) {
            Mouse((USHORT)(i == 1 ? UMOU_LEFT_DOWN : 0), 0, 0, 0, 1, 0);
        }
    }
    Take = -1;
    MLogN = 0;
    EQ(RdcuNtRetry(&In, RDCUNT_PORT_POINTER) > 0, 1, "pointer: losses counted");
    {
        ULONG i;
        ULONG seen = 0;
        for (i = 0; i < MLogN; i++) {
            if (MLog[i].ButtonFlags == UMOU_LEFT_DOWN) {
                seen++;
            }
        }
        EQ(seen, 1, "pointer: the button's record kept when the queue overflowed");
    }
    EQ(LockFaults, 0, "the lock taken once at a time and released");
    EQ(RaiseFaults, 0, "raised and lowered in pairs");
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuhcntBody)
{
    TestLayouts();
    TestKeys();
    TestQueue();
    TestKbdPort();
    TestKbdRequests();
    TestPointer();
    /* the context rules over the whole run, every check above included */
    EQ(SvcBadContext, 0, "the callback always raised, with no lock held");
    EQ(LockFaults, 0, "the lock always taken once at a time and released");
    EQ(RaiseFaults, 0, "the raise always lowered in pairs");
    EQ(HostCallLocked, 0, "the host's calls always made with the lock not held");
    EQ(Depth + Raised, 0, "nothing left held or raised");
    printf("%lu checks, %lu failures\n", Checks, Failures);
    return Failures == 0 ? 0 : 1;
}
