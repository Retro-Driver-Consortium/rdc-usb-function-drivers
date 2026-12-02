/*
 * rdcuhc9t.c - host test of the keyboard and pointer upper side of the HID
 * class stand-in on Windows 95, its part with no system header
 * (src/basic/standin/hidclass: rdcuhc9p.c over rdcuhcnk.c; design record
 * 0035, section 3, step 1), over a fake of RDCU95_VXD: VMM's init state
 * and VMs, VKD_Force_Keys taking as many bytes as a check asks, the BIOS
 * shift byte, VMOUSE's mouse data and its posts, the lock, and the DPC and
 * System VM event asked for.
 *
 * Built and run by scripts/test-95port.ps1. Prints each failed check as
 * "FAIL: ..." and ends with "N checks, M failures"; exit 0 only when M
 * is 0.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <string.h>

#include "rdcuhc9p.h"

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
/* The fake of VMM, VKD, VMOUSE and the WDM side                        */
/* ------------------------------------------------------------------ */

#define SYS_VM      0x2000UL
#define FOCUS_VM    0x1000UL
#define GOT_MAX     4096
#define POST_MAX    64

static int Depth;               /* the lock held */
static ULONG LockFaults;        /* taken twice, or released unheld */
static ULONG CallLocked;        /* another call of the table made with the lock held */

static ULONG InitV;             /* VMM_GetSystemInitState's answer */
static ULONG FocusV;            /* VKD_Get_Kbd_Owner's VM */
static ULONG FocusStatus;
static ULONG SysStatus;
static ULONG FocusShift;
static ULONG SysShift;
static ULONG ShiftVm;           /* the VM the last BiosShift read */

static UCHAR Got[GOT_MAX];      /* every byte VKD took, in order */
static ULONG GotN;
static ULONG Accept;            /* bytes VKD takes at its next call */
static ULONG ForceCalls;
static ULONG MostOffered;

static ULONG LedsV;
static ULONG LedsCalls;
static ULONG AskKeysN;
static ULONG AskMouseN;

static ULONG MouseTypeV;
static ULONG MouseTypeCalls;
static ULONG MouseDataCalls;
static ULONG MdType;
static ULONG MdIrq;
static ULONG MdButtons;

typedef struct PostS {
    int     Abs;
    LONG    X;
    LONG    Y;
    ULONG   Buttons;
} POST;
static POST Posts[POST_MAX];
static ULONG PostN;

static void NotLocked(void)
{
    if (Depth != 0) {
        CallLocked++;
    }
}

static ULONG FLock(void *C)
{
    (void)C;
    if (Depth != 0) {
        LockFaults++;
    }
    Depth++;
    return 0x246;
}

static void FUnlock(void *C, ULONG Saved)
{
    (void)C;
    if (Depth != 1 || Saved != 0x246) {
        LockFaults++;
    }
    Depth--;
}

static ULONG FInitState(void *C)
{
    (void)C;
    NotLocked();
    return InitV;
}

static ULONG FSysVm(void *C)
{
    (void)C;
    NotLocked();
    return SYS_VM;
}

static ULONG FFocusVm(void *C)
{
    (void)C;
    NotLocked();
    return FocusV;
}

static ULONG FVmStatus(void *C, ULONG Vm)
{
    (void)C;
    NotLocked();
    return Vm == SYS_VM ? SysStatus : Vm == FOCUS_VM ? FocusStatus : 0;
}

static ULONG FBiosShift(void *C, ULONG Vm)
{
    (void)C;
    NotLocked();
    ShiftVm = Vm;
    return Vm == SYS_VM ? SysShift : Vm == FOCUS_VM ? FocusShift : 0;
}

static ULONG FForceKeys(void *C, const UCHAR *Bytes, ULONG Count)
{
    ULONG take = Count < Accept ? Count : Accept;
    ULONG i;

    (void)C;
    NotLocked();
    ForceCalls++;
    if (Count > MostOffered) {
        MostOffered = Count;
    }
    for (i = 0; i < take && GotN < GOT_MAX; i++) {
        Got[GotN++] = Bytes[i];
    }
    return Count - take;
}

static void FSetLeds(void *C, ULONG Leds)
{
    (void)C;
    NotLocked();
    LedsV = Leds;
    LedsCalls++;
}

static void FAskKeys(void *C)
{
    (void)C;
    NotLocked();
    AskKeysN++;
}

static void FAskMouse(void *C)
{
    (void)C;
    NotLocked();
    AskMouseN++;
}

static ULONG FMouseType(void *C)
{
    (void)C;
    NotLocked();
    MouseTypeCalls++;
    return MouseTypeV;
}

static void FMouseData(void *C, ULONG Type, ULONG Irq, ULONG Buttons)
{
    (void)C;
    NotLocked();
    MouseDataCalls++;
    MdType = Type;
    MdIrq = Irq;
    MdButtons = Buttons;
}

static void Post(int Abs, LONG X, LONG Y, ULONG Buttons)
{
    NotLocked();
    if (PostN < POST_MAX) {
        Posts[PostN].Abs = Abs;
        Posts[PostN].X = X;
        Posts[PostN].Y = Y;
        Posts[PostN].Buttons = Buttons;
    }
    PostN++;
}

static void FPostRel(void *C, LONG Dx, LONG Dy, ULONG Buttons)
{
    (void)C;
    Post(0, Dx, Dy, Buttons);
}

static void FPostAbs(void *C, LONG X, LONG Y, ULONG Buttons)
{
    (void)C;
    Post(1, X, Y, Buttons);
}

static const RDCU95_VXD Vxd = {
    0, FLock, FUnlock, FInitState, FSysVm, FFocusVm, FVmStatus, FBiosShift, FForceKeys, FSetLeds,
    FAskKeys, FAskMouse, FMouseType, FMouseData, FPostRel, FPostAbs
};

static RDCU95_INPUT In;

/* The fake back to an open gate, VKD taking everything, nothing seen; the side made anew */
static void Fresh(ULONG On)
{
    InitV = RDCU95_SYSSTATE_PREINITCOMPLETE;
    FocusV = FOCUS_VM;
    FocusStatus = 0;
    SysStatus = 0;
    FocusShift = 0;
    SysShift = 0;
    ShiftVm = 0;
    GotN = 0;
    Accept = 0xFFFF;
    ForceCalls = 0;
    MostOffered = 0;
    LedsV = 0;
    LedsCalls = 0;
    AskKeysN = 0;
    AskMouseN = 0;
    MouseTypeV = RDCU95_VMD_TYPE_UNDEFINED;
    MouseTypeCalls = 0;
    MouseDataCalls = 0;
    MdType = 0;
    MdIrq = 0;
    MdButtons = 0;
    PostN = 0;
    Rdcu95Init(&In, &Vxd, On);
}

static void Key(RDCU95_KBD *K, USHORT Usage, int Break)
{
    USB_KEY_EVENT e;

    e.Usage = Usage;
    e.Flags = (USHORT)(Break ? UKEY_BREAK : UKEY_MAKE);
    Rdcu95Keys(&In, K, &e, 1);
}

/* Turns until nothing is left (or the gate holds the bytes); answers the last turn's answer */
static int Drain(void)
{
    int i;
    int more = 0;

    for (i = 0; i < 64; i++) {
        more = Rdcu95KeyTurn(&In);
        if (!more) {
            break;
        }
    }
    return more;
}

/* What VKD took since the last call, against Want; the record of it emptied */
static void Bytes(const UCHAR *Want, ULONG N, const char *What)
{
    ULONG i;
    ULONG bad = 0;

    Drain();
    EQ(GotN, N, What);
    for (i = 0; i < N && i < GotN; i++) {
        if (Got[i] != Want[i]) {
            bad++;
        }
    }
    EQ(bad, 0, What);
    GotN = 0;
}

static void Press(RDCU95_KBD *K, USHORT Usage, const UCHAR *Make, ULONG MakeN, const UCHAR *Brk,
                  ULONG BrkN, const char *What)
{
    Key(K, Usage, 0);
    Bytes(Make, MakeN, What);
    Key(K, Usage, 1);
    Bytes(Brk, BrkN, What);
}

static USB_MOUSE_EVENT Ev(USHORT Buttons, LONG X, LONG Y, int Abs)
{
    USB_MOUSE_EVENT e;

    memset(&e, 0, sizeof(e));
    e.ButtonFlags = Buttons;
    e.X = X;
    e.Y = Y;
    e.Absolute = (UCHAR)(Abs ? 1 : 0);
    return e;
}

static void Ptr(RDCU95_PTR *P, USHORT Buttons, LONG X, LONG Y, int Abs)
{
    USB_MOUSE_EVENT e = Ev(Buttons, X, Y, Abs);

    Rdcu95Pointer(&In, P, &e);
}

/* ------------------------------------------------------------------ */
/* The keys                                                             */
/* ------------------------------------------------------------------ */

static void TestKeyBytes(void)
{
    static const UCHAR aM[] = { 0x1E }, aB[] = { 0x9E };
    static const UCHAR rtM[] = { 0xE0, 0x4D }, rtB[] = { 0xE0, 0xCD };
    static const UCHAR pause[] = { 0xE1, 0x1D, 0x45, 0xE1, 0x9D, 0xC5 };
    static const UCHAR lcM[] = { 0x1D }, lcB[] = { 0x9D };
    static const UCHAR brk[] = { 0xE0, 0x46, 0xE0, 0xC6 };
    static const UCHAR psM[] = { 0xE0, 0x2A, 0xE0, 0x37 }, psB[] = { 0xE0, 0xB7, 0xE0, 0xAA };
    static const UCHAR laM[] = { 0x38 }, laB[] = { 0xB8 };
    static const UCHAR srM[] = { 0x54 }, srB[] = { 0xD4 };
    static const UCHAR rcM[] = { 0xE0, 0x1D }, rcB[] = { 0xE0, 0x9D };
    static const UCHAR lsM[] = { 0x2A }, lsB[] = { 0xAA };
    static const UCHAR f13M[] = { 0x64 }, f13B[] = { 0xE4 };
    static const UCHAR f24M[] = { 0x76 }, f24B[] = { 0xF6 };
    static const UCHAR kcM[] = { 0x7E }, kcB[] = { 0xFE };
    static const UCHAR u8cM[] = { 0x5C }, u8cB[] = { 0xDC };
    RDCU95_KBD k;
    RDCUNT_KBD_REC rec[RDCUNT_KEY_MAX_OUT];
    UCHAR out[RDCU95_KEY_MAX_SEQ];
    RDCUNT_KBD_STATE s;
    USB_KEY_EVENT e;
    ULONG n;

    Fresh(RDCU95_ON_KEYS);
    Rdcu95KbdArrive(&In, &k);
    Press(&k, 0x04, aM, 1, aB, 1, "keys: a letter's make and break");
    EQ(AskKeysN, 2, "keys: the DPC asked for at each key queued");
    Press(&k, 0x4F, rtM, 2, rtB, 2, "keys: an E0 key's make and break");
    {
        static const UCHAR rep[] = { 0x1E, 0x1E, 0x1E, 0x9E };
        Key(&k, 0x04, 0);
        Key(&k, 0x04, 0);
        Key(&k, 0x04, 0);
        Key(&k, 0x04, 1);
        Bytes(rep, 4, "keys: a repeat as a further make, one break");
        EQ(In.Owed, 0, "keys: a repeat owes no more room");
    }
    Key(&k, 0x48, 0);
    Bytes(pause, 6, "keys: Pause, its whole sequence at its make");
    Key(&k, 0x48, 1);
    Bytes(pause, 0, "keys: Pause's break gives nothing");
    Key(&k, 0xE0, 0);
    Bytes(lcM, 1, "keys: left Ctrl's make");
    Key(&k, 0x48, 0);
    Bytes(brk, 4, "keys: Ctrl+Pause as Break, make and break at once");
    Key(&k, 0x48, 1);
    Key(&k, 0xE0, 1);
    Bytes(lcB, 1, "keys: left Ctrl's break, nothing for Pause's");
    Press(&k, 0x46, psM, 4, psB, 4, "keys: Print Screen with the fake shifts");
    Key(&k, 0xE2, 0);
    Bytes(laM, 1, "keys: left Alt's make");
    Press(&k, 0x46, srM, 1, srB, 1, "keys: Alt+Print Screen as SysRq");
    Key(&k, 0xE2, 1);
    Bytes(laB, 1, "keys: left Alt's break");
    Press(&k, 0xE4, rcM, 2, rcB, 2, "keys: right Ctrl, an E0 modifier");
    Press(&k, 0xE1, lsM, 1, lsB, 1, "keys: left Shift");
    Press(&k, 0x68, f13M, 1, f13B, 1, "keys: F13, from the NT translation");
    Press(&k, 0x73, f24M, 1, f24B, 1, "keys: F24, from the NT translation");
    Press(&k, 0x85, kcM, 1, kcB, 1, "keys: the keypad comma");
    Press(&k, 0x8C, u8cM, 1, u8cB, 1, "keys: usage 8Ch");
    Key(&k, 0x01, 0);
    Key(&k, 0x0100, 0);
    Bytes(aM, 0, "keys: a usage with no code, and one above a byte, give nothing");
    EQ(Rdcu95KeysLost(&In), 0, "keys: nothing lost");

    /* the records of Pause as bytes, directly */
    s.ModsDown = 0;
    e.Usage = 0x48;
    e.Flags = UKEY_MAKE;
    n = RdcuNtKeyToSet1(&s, &e, rec);
    n = Rdcu95KeyBytes(rec, n, out);
    EQ(n, 6, "keys: Pause's records give six bytes");
    EQ(memcmp(out, pause, 6), 0, "keys: Pause's records give E1 1D 45 E1 9D C5");
    Rdcu95KbdLeave(&In, &k);
}

static void TestWhole(void)
{
    static const UCHAR none[] = { 0 };
    RDCU95_KBD k;
    ULONG i;
    ULONG e0 = 0;

    Fresh(RDCU95_ON_KEYS);
    Rdcu95KbdArrive(&In, &k);
    InitV = 0;
    /* 126 letters made and let go: 252 bytes queued, 3 free */
    for (i = 0; i < 126; i++) {
        Key(&k, 0x05, 0);
        Key(&k, 0x05, 1);
    }
    EQ(Drain(), 1, "whole: the gate shut keeps the bytes");
    EQ(ForceCalls, 0, "whole: nothing given while the gate is shut");
    Key(&k, 0x46, 0);
    EQ(Rdcu95KeysLost(&In), 1, "whole: Print Screen's four bytes do not fit in three: lost");
    Key(&k, 0x46, 1);
    InitV = RDCU95_SYSSTATE_PREINITCOMPLETE;
    Drain();
    EQ(GotN, 252, "whole: the letters given, nothing of Print Screen's");
    for (i = 0; i < GotN; i++) {
        if (Got[i] == 0xE0) {
            e0++;
        }
    }
    EQ(e0, 0, "whole: no part of a sequence given");
    GotN = 0;
    Bytes(none, 0, "whole: a break whose make was refused is not given");
    Rdcu95KbdLeave(&In, &k);
}

/* The stream decoded: makes and breaks of each code, E0 apart */
static void Decode(ULONG *Makes, ULONG *Breaks, ULONG *Unmatched)
{
    UCHAR down[512];
    ULONG i;

    memset(down, 0, sizeof(down));
    *Makes = 0;
    *Breaks = 0;
    *Unmatched = 0;
    for (i = 0; i < GotN; i++) {
        ULONG ext = 0;
        ULONG c = Got[i];
        if (c == 0xE0 && i + 1 < GotN) {
            ext = 256;
            c = Got[++i];
        }
        if ((c & 0x80) == 0) {
            (*Makes)++;
            down[ext + c] = 1;
        } else {
            (*Breaks)++;
            if (!down[ext + (c & 0x7F)]) {
                (*Unmatched)++;
            }
            down[ext + (c & 0x7F)] = 0;
        }
    }
    for (i = 0; i < 512; i++) {
        if (down[i]) {
            (*Unmatched)++;
        }
    }
}

static void TestOwed(void)
{
    RDCU95_KBD k;
    USHORT u;
    ULONG pressed = 0;
    ULONG makes;
    ULONG breaks;
    ULONG unmatched;
    ULONG lost;

    /* more keys down than 32 bytes of breaks, the gate shut */
    Fresh(RDCU95_ON_KEYS);
    Rdcu95KbdArrive(&In, &k);
    InitV = 0;
    for (u = 0x04; u <= 0x65; u++) {
        if (u == 0x46 || u == 0x48 || u == 0x32) {
            /* 32h gives 31h's code: one of the two, so the stream decodes */
            continue;
        }
        Key(&k, u, 0);
        pressed++;
    }
    lost = Rdcu95KeysLost(&In);
    EQ(lost != 0, 1, "owed: some makes refused with the ring full of owed breaks");
    EQ(In.Owed > 32, 1, "owed: more than 32 bytes of breaks owed");
    /* the gate open, VKD full: nothing taken, the queue kept */
    InitV = RDCU95_SYSSTATE_PREINITCOMPLETE;
    Accept = 0;
    EQ(Rdcu95KeyTurn(&In), 1, "owed: VKD full keeps the bytes");
    for (u = 0x04; u <= 0x65; u++) {
        if (u == 0x32) {
            continue;
        }
        Key(&k, u, 1);
    }
    EQ(Rdcu95KeysLost(&In), lost, "owed: no break lost");
    EQ(In.Owed, 0, "owed: nothing owed once every key is let go");
    Accept = 0xFFFF;
    Drain();
    Decode(&makes, &breaks, &unmatched);
    EQ(makes + lost, pressed, "owed: every make given or counted lost");
    EQ(breaks, makes, "owed: a break for every make given");
    EQ(unmatched, 0, "owed: no break without its make, no make left down");
    GotN = 0;

    /* a repeat refused where it would take a break's room */
    Fresh(RDCU95_ON_KEYS);
    Rdcu95KbdArrive(&In, &k);
    InitV = 0;
    Key(&k, 0x04, 0);           /* 1 byte, 2 owed */
    for (u = 0; u < 42; u++) {
        Key(&k, 0x48, 0);       /* Pause: 6 bytes, none owed */
    }                           /* 253 queued, 2 owed: full */
    EQ(Rdcu95KeysLost(&In), 0, "owed: the ring filled to the room owed");
    Key(&k, 0x04, 0);
    EQ(Rdcu95KeysLost(&In), 1, "owed: a repeat that would take its break's room refused");
    Key(&k, 0x06, 0);
    EQ(Rdcu95KeysLost(&In), 2, "owed: a new make refused too");
    Key(&k, 0x04, 1);
    Key(&k, 0x06, 1);
    InitV = RDCU95_SYSSTATE_PREINITCOMPLETE;
    Drain();
    EQ(GotN, 254, "owed: the make, the Pauses and the break given");
    EQ(Got[0], 0x1E, "owed: the make first");
    EQ(Got[GotN - 1], 0x9E, "owed: its break last, in the room owed to it");
    GotN = 0;
    Rdcu95KbdLeave(&In, &k);
}

static void TestModifiers(void)
{
    static const UCHAR lsM[] = { 0x2A }, lsB[] = { 0xAA }, none[] = { 0 };
    static const UCHAR laM[] = { 0x38 };
    static const UCHAR psM[] = { 0xE0, 0x2A, 0xE0, 0x37 };
    static const UCHAR aM[] = { 0x1E }, aB[] = { 0x9E };
    static const UCHAR leave[] = { 0x9E, 0xAA };
    RDCU95_KBD k1;
    RDCU95_KBD k2;

    Fresh(RDCU95_ON_KEYS);
    Rdcu95KbdArrive(&In, &k1);
    Rdcu95KbdArrive(&In, &k2);
    Key(&k1, 0xE1, 0);
    Bytes(lsM, 1, "mods: the first keyboard's Shift given");
    Key(&k2, 0xE1, 0);
    Bytes(none, 0, "mods: the second's Shift not given again");
    Key(&k1, 0xE1, 1);
    Bytes(none, 0, "mods: the first letting go while the second holds gives nothing");
    Key(&k2, 0xE1, 1);
    Bytes(lsB, 1, "mods: the last letting go gives the break");
    Key(&k2, 0xE1, 1);
    Bytes(none, 0, "mods: a break of a modifier not down gives nothing");
    Key(&k1, 0xE1, 0);
    Key(&k2, 0xE1, 0);
    Key(&k2, 0xE1, 1);
    Bytes(lsM, 1, "mods: the other order, one make");
    Key(&k1, 0xE1, 1);
    Bytes(lsB, 1, "mods: the other order, the first to press lets go last and gives the break");
    EQ(In.Owed, 0, "mods: the break's room freed once");

    /* a first make that does not fit is not counted; the next keyboard's make is given */
    InitV = 0;
    {
        ULONG i;
        for (i = 0; i < 127; i++) {
            Key(&k1, 0x04, 0);
            Key(&k1, 0x04, 1);
        }
    }
    Key(&k1, 0xE1, 0);
    EQ(Rdcu95KeysLost(&In), 1, "mods: the first make of Shift refused, the ring full");
    InitV = RDCU95_SYSSTATE_PREINITCOMPLETE;
    Drain();
    GotN = 0;
    Key(&k2, 0xE1, 0);
    Bytes(lsM, 1, "mods: the second keyboard's make given, the count 0 before it");
    Key(&k1, 0xE1, 1);
    Bytes(none, 0, "mods: the refused keyboard's break gives nothing");
    Key(&k2, 0xE1, 1);
    Bytes(lsB, 1, "mods: the counted keyboard's break given");
    EQ(In.Owed, 0, "mods: nothing owed after the refused make");

    /* each keyboard's own modifiers decide Print Screen */
    Key(&k1, 0xE2, 0);
    Bytes(laM, 1, "mods: Alt on the first keyboard");
    Key(&k2, 0x46, 0);
    Bytes(psM, 4, "mods: Print Screen on the second, not SysRq");
    Key(&k2, 0x46, 1);
    Key(&k1, 0xE2, 1);
    Drain();
    GotN = 0;

    /* a keyboard that leaves lets every key it has given down go */
    Key(&k1, 0xE1, 0);
    Key(&k2, 0xE1, 0);
    Bytes(lsM, 1, "mods: Shift on both");
    Rdcu95KbdLeave(&In, &k1);
    Bytes(none, 0, "mods: one leaving while the other holds Shift gives nothing");
    Key(&k2, 0x04, 0);
    Bytes(aM, 1, "mods: a letter on the one left");
    Rdcu95KbdLeave(&In, &k2);
    Bytes(leave, 2, "mods: the last leaving lets its letter and its Shift go");
    EQ(In.Owed, 0, "mods: nothing owed when every keyboard has left");
    EQ(In.Keyboards, 0, "mods: no keyboard served");
    Rdcu95KbdArrive(&In, &k1);
    Press(&k1, 0x04, aM, 1, aB, 1, "mods: a keyboard arriving again starts empty");
    Rdcu95KbdLeave(&In, &k1);
}

static void TestGate(void)
{
    static const UCHAR aM[] = { 0x1E };
    RDCU95_KBD k;

    Fresh(RDCU95_ON_KEYS);
    Rdcu95KbdArrive(&In, &k);
    InitV = RDCU95_SYSSTATE_PREINITCOMPLETE - 1;
    Key(&k, 0x04, 0);
    EQ(Rdcu95KeyTurn(&In), 1, "gate: before the init state, bytes left");
    EQ(ForceCalls, 0, "gate: before the init state, nothing given");
    InitV = RDCU95_SYSSTATE_PREINITCOMPLETE;
    FocusStatus = RDCU95_VMSTAT_CREATING;
    EQ(Rdcu95KeyTurn(&In), 1, "gate: the focus VM being created, bytes left");
    FocusStatus = RDCU95_VMSTAT_NOT_EXECUTEABLE;
    EQ(Rdcu95KeyTurn(&In), 1, "gate: the focus VM unable to run, bytes left");
    EQ(ForceCalls, 0, "gate: nothing given at any of its three causes");
    FocusStatus = 0x0001;
    Bytes(aM, 1, "gate: open, the byte kept is given");
    FocusV = 0;
    Key(&k, 0x04, 0);
    Bytes(aM, 1, "gate: no focus VM, the gate open");
    EQ(Rdcu95KeyTurn(&In), 0, "gate: nothing left, the turn says so");
    Rdcu95KbdLeave(&In, &k);
}

static void TestPartial(void)
{
    RDCU95_KBD k;
    ULONG i;
    ULONG bad = 0;

    Fresh(RDCU95_ON_KEYS);
    Rdcu95KbdArrive(&In, &k);
    InitV = 0;
    for (i = 0; i < 50; i++) {
        Key(&k, (USHORT)(0x04 + (i % 26)), 0);
        Key(&k, (USHORT)(0x04 + (i % 26)), 1);
    }
    InitV = RDCU95_SYSSTATE_PREINITCOMPLETE;
    Accept = 10;
    EQ(Rdcu95KeyTurn(&In), 1, "partial: VKD taking ten of a hundred leaves bytes");
    EQ(MostOffered, 64, "partial: 64 bytes offered at once");
    EQ(GotN, 10, "partial: ten taken");
    Accept = 0xFFFF;
    Drain();
    EQ(MostOffered, 64, "partial: never more than 64 at once");
    EQ(ForceCalls, 3, "partial: the rest in two more calls");
    EQ(GotN, 100, "partial: every byte given once");
    for (i = 0; i < 100 && i < GotN; i++) {
        UCHAR m = 0;
        /* the letters a..z in usage order: their set-1 makes */
        static const UCHAR az[26] = { 0x1E, 0x30, 0x2E, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25,
                                      0x26, 0x32, 0x31, 0x18, 0x19, 0x10, 0x13, 0x1F, 0x14, 0x16, 0x2F,
                                      0x11, 0x2D, 0x15, 0x2C };
        m = az[(i / 2) % 26];
        if (Got[i] != ((i & 1) != 0 ? (UCHAR)(m | 0x80) : m)) {
            bad++;
        }
    }
    EQ(bad, 0, "partial: the bytes not taken given first, in order");
    GotN = 0;
    Rdcu95KbdLeave(&In, &k);
}

static void TestLeds(void)
{
    RDCU95_KBD k;

    Fresh(RDCU95_ON_KEYS);
    EQ(Rdcu95LedTurn(&In), 0, "leds: no keyboard, nothing read");
    EQ(LedsCalls, 0, "leds: no keyboard, nothing given");
    Rdcu95KbdArrive(&In, &k);
    InitV = 0;
    SysShift = RDCU95_BIOS_CAPS;
    FocusShift = RDCU95_BIOS_NUM;
    EQ(Rdcu95LedTurn(&In), 1, "leds: a keyboard served, read again later");
    EQ(ShiftVm, SYS_VM, "leds: before the gate, the system VM's byte");
    EQ(LedsV, ULED_CAPS, "leds: Caps Lock from bit 6");
    EQ(LedsCalls, 1, "leds: given once");
    Rdcu95LedTurn(&In);
    EQ(LedsCalls, 1, "leds: no change, nothing given");
    InitV = RDCU95_SYSSTATE_PREINITCOMPLETE;
    Rdcu95LedTurn(&In);
    EQ(ShiftVm, FOCUS_VM, "leds: after the gate, the focus VM's byte");
    EQ(LedsV, ULED_NUM, "leds: Num Lock from bit 5");
    EQ(LedsCalls, 2, "leds: the change given");
    FocusStatus = RDCU95_VMSTAT_CREATING;
    Rdcu95LedTurn(&In);
    EQ(ShiftVm, SYS_VM, "leds: the focus VM being created, the system VM's");
    FocusStatus = RDCU95_VMSTAT_NOT_EXECUTEABLE;
    SysShift = RDCU95_BIOS_SCROLL | RDCU95_BIOS_NUM | RDCU95_BIOS_CAPS | 0x8F;
    Rdcu95LedTurn(&In);
    EQ(ShiftVm, SYS_VM, "leds: the focus VM unable to run, the system VM's");
    EQ(LedsV, ULED_SCROLL | ULED_NUM | ULED_CAPS, "leds: the three bits alone");
    FocusStatus = 0;
    FocusV = 0;
    SysShift = 0;
    Rdcu95LedTurn(&In);
    EQ(ShiftVm, SYS_VM, "leds: no focus VM, the system VM's");
    EQ(LedsV, 0, "leds: all off given");
    EQ(LedsCalls, 5, "leds: each change given once");
    Rdcu95KbdLeave(&In, &k);
    EQ(Rdcu95LedTurn(&In), 0, "leds: the last keyboard gone, the timer told to stop");
}

static void TestBelow(void)
{
    RDCU95_KBD k;
    RDCU95_PTR p;

    EQ(Rdcu95Choose(0x030A, 1), 0, "choose: VMM 3.10, no upper side");
    EQ(Rdcu95Choose(0x0300, 0), 0, "choose: VMM 3.00, no upper side");
    EQ(Rdcu95Choose(0x0400, 0), RDCU95_ON_KEYS, "choose: VMM 4.00 without VMOUSE, the keys alone");
    EQ(Rdcu95Choose(0x0400, 1), RDCU95_ON_KEYS | RDCU95_ON_POINTER, "choose: VMM 4.00 with VMOUSE, both");
    EQ(Rdcu95Choose(0x0A0A, 1), RDCU95_ON_KEYS | RDCU95_ON_POINTER, "choose: a later VMM, both");

    Fresh(0);
    Rdcu95KbdArrive(&In, &k);
    Key(&k, 0x04, 0);
    EQ(AskKeysN, 0, "below: no key queued");
    EQ(Rdcu95KeyTurn(&In), 0, "below: no turn");
    EQ(Rdcu95LedTurn(&In), 0, "below: no lights");
    EQ(LedsCalls, 0, "below: nothing given");
    Rdcu95PtrArrive(&In, &p, 3);
    Ptr(&p, UMOU_LEFT_DOWN, 5, 5, 0);
    EQ(MouseTypeCalls + MouseDataCalls + AskMouseN, 0, "below: VMOUSE not asked, no event");
    Rdcu95PtrLeave(&In, &p);
    Rdcu95KbdLeave(&In, &k);
    EQ(GotN + PostN, 0, "below: nothing given");
}

/* ------------------------------------------------------------------ */
/* The pointer                                                          */
/* ------------------------------------------------------------------ */

static void PostIs(ULONG I, int Abs, LONG X, LONG Y, ULONG Buttons, const char *What)
{
    if (I >= PostN || I >= POST_MAX) {
        EQ(PostN, I + 1, What);
        return;
    }
    EQ(Posts[I].Abs, Abs, What);
    EQ(Posts[I].X, X, What);
    EQ(Posts[I].Y, Y, What);
    EQ(Posts[I].Buttons, Buttons, What);
}

static void TestPointerOff(void)
{
    RDCU95_PTR p;
    RDCU95_KBD k;

    Fresh(Rdcu95Choose(0x0400, 0));
    Rdcu95PtrArrive(&In, &p, 3);
    EQ(MouseTypeCalls + MouseDataCalls, 0, "ptr off: VMOUSE not asked where it does not answer");
    Ptr(&p, UMOU_LEFT_DOWN, 3, 4, 0);
    EQ(AskMouseN, 0, "ptr off: no event asked for");
    Rdcu95MouseTurn(&In, 0);
    EQ(PostN, 0, "ptr off: nothing posted");
    Rdcu95PtrLeave(&In, &p);
    Rdcu95KbdArrive(&In, &k);
    Key(&k, 0x04, 0);
    EQ(GotN == 0 && Drain() == 0 && GotN == 1, 1, "ptr off: the keys still given");
    GotN = 0;
    Rdcu95KbdLeave(&In, &k);
}

static void TestTold(void)
{
    RDCU95_PTR p1;
    RDCU95_PTR p2;

    Fresh(RDCU95_ON_KEYS | RDCU95_ON_POINTER);
    Rdcu95PtrArrive(&In, &p1, 3);
    EQ(MouseDataCalls, 1, "told: VMOUSE with no mouse told of one");
    EQ(MdType, RDCU95_VMD_TYPE_PS2, "told: as a PS/2 mouse");
    EQ(MdIrq, 0, "told: IRQ 0");
    EQ(MdButtons, 3, "told: three buttons");
    Rdcu95PtrArrive(&In, &p2, 2);
    EQ(MouseTypeCalls, 1, "told: asked at the first pointer alone");
    EQ(MouseDataCalls, 1, "told: once");
    Rdcu95PtrLeave(&In, &p1);
    Rdcu95PtrLeave(&In, &p2);

    Fresh(RDCU95_ON_KEYS | RDCU95_ON_POINTER);
    MouseTypeV = RDCU95_VMD_TYPE_PS2;
    Rdcu95PtrArrive(&In, &p1, 3);
    EQ(MouseTypeCalls, 1, "told: asked");
    EQ(MouseDataCalls, 0, "told: VMOUSE with a mouse of its own not told");
    Rdcu95PtrLeave(&In, &p1);

    Fresh(RDCU95_ON_KEYS | RDCU95_ON_POINTER);
    Rdcu95PtrArrive(&In, &p1, 2);
    EQ(MdButtons, 2, "told: two buttons");
    Rdcu95PtrLeave(&In, &p1);
    Fresh(RDCU95_ON_KEYS | RDCU95_ON_POINTER);
    Rdcu95PtrArrive(&In, &p1, 5);
    EQ(MdButtons, 3, "told: five buttons told as three");
    Rdcu95PtrLeave(&In, &p1);
}

static void TestButtons(void)
{
    RDCU95_PTR p1;
    RDCU95_PTR p2;
    ULONG i;

    Fresh(RDCU95_ON_KEYS | RDCU95_ON_POINTER);
    Rdcu95PtrArrive(&In, &p1, 3);
    Rdcu95PtrArrive(&In, &p2, 3);
    Ptr(&p1, UMOU_LEFT_DOWN, 0, 0, 0);
    EQ(AskMouseN, 1, "buttons: an event asked for");
    Ptr(&p2, UMOU_LEFT_DOWN, 0, 0, 0);
    Ptr(&p1, UMOU_LEFT_UP, 0, 0, 0);
    EQ(AskMouseN, 1, "buttons: one event at a time");
    Rdcu95MouseTurn(&In, 0);
    EQ(PostN, 1, "buttons: one change, one post");
    PostIs(0, 0, 0, 0, RDCU95_VMD_LEFT, "buttons: left held by the second while the first let go");
    Ptr(&p2, UMOU_LEFT_UP, 0, 0, 0);
    EQ(AskMouseN, 2, "buttons: after the event, another asked for");
    Rdcu95MouseTurn(&In, 0);
    PostIs(1, 0, 0, 0, 0, "buttons: let go by the last");
    PostN = 0;

    Ptr(&p1, UMOU_RIGHT_DOWN, 0, 0, 0);
    Ptr(&p2, UMOU_MIDDLE_DOWN, 0, 0, 0);
    Ptr(&p1, UMOU_B4_DOWN | UMOU_B5_DOWN | UMOU_WHEEL, 0, 0, 0);
    Rdcu95MouseTurn(&In, 0);
    EQ(PostN, 2, "buttons: two changes, buttons 4 and 5 and the wheel none");
    PostIs(0, 0, 0, 0, RDCU95_VMD_RIGHT, "buttons: right in bit 4");
    PostIs(1, 0, 0, 0, RDCU95_VMD_RIGHT | RDCU95_VMD_MIDDLE, "buttons: middle in bit 3");
    PostN = 0;
    Rdcu95PtrLeave(&In, &p1);
    Rdcu95MouseTurn(&In, 0);
    PostIs(0, 0, 0, 0, RDCU95_VMD_MIDDLE, "buttons: a pointer leaving lets its buttons go");
    Rdcu95PtrLeave(&In, &p2);
    Rdcu95MouseTurn(&In, 0);
    PostIs(1, 0, 0, 0, 0, "buttons: the last leaving lets go");
    PostN = 0;

    /* changes in order, the motion with the first */
    Rdcu95PtrArrive(&In, &p1, 3);
    Ptr(&p1, 0, 5, -3, 0);
    for (i = 0; i < 3; i++) {
        Ptr(&p1, UMOU_LEFT_DOWN, 0, 0, 0);
        Ptr(&p1, UMOU_LEFT_UP, 0, 0, 0);
    }
    Ptr(&p1, 0, 2, 2, 0);
    Rdcu95MouseTurn(&In, 0);
    EQ(PostN, 6, "order: each change its own post");
    PostIs(0, 0, 7, -1, RDCU95_VMD_LEFT, "order: the motion with the first change");
    PostIs(1, 0, 0, 0, 0, "order: then the release");
    PostIs(5, 0, 0, 0, 0, "order: the last release last");
    PostN = 0;
    Ptr(&p1, 0, 4, 0, 0);
    EQ(Rdcu95MouseTurn(&In, 1), 0, "relative motion does not wait for USER lookup");
    EQ(PostN, 1, "order: motion alone, one post");
    PostIs(0, 0, 4, 0, 0, "order: with the buttons held now");
    PostN = 0;
    Rdcu95MouseTurn(&In, 0);
    EQ(PostN, 0, "order: nothing gathered, nothing posted");

    /* the queue full: the newest replaced */
    for (i = 0; i < 10; i++) {
        Ptr(&p1, UMOU_LEFT_DOWN, 0, 0, 0);
        Ptr(&p1, UMOU_LEFT_UP, 0, 0, 0);
    }
    Ptr(&p1, UMOU_RIGHT_DOWN, 0, 0, 0);
    Rdcu95MouseTurn(&In, 0);
    EQ(PostN, RDCU95_BTNQ, "full: sixteen posts kept");
    PostIs(0, 0, 0, 0, RDCU95_VMD_LEFT, "full: the oldest kept");
    PostIs(14, 0, 0, 0, RDCU95_VMD_LEFT, "full: the fifteenth kept");
    PostIs(15, 0, 0, 0, RDCU95_VMD_RIGHT, "full: the newest in the last place, the buttons held now");
    PostN = 0;
    Ptr(&p1, UMOU_RIGHT_UP, 0, 0, 0);
    Rdcu95MouseTurn(&In, 0);
    PostN = 0;

    /* the motion held to the posts' range */
    Ptr(&p1, 0, 0x7FFFFFF0L, -0x7FFFFFF0L, 0);
    Ptr(&p1, 0, 0x100, -0x100, 0);
    Rdcu95MouseTurn(&In, 0);
    PostIs(0, 0, 0x7FFFFFFFL, -0x7FFFFFFFL, 0, "sum: held to the 32-bit range");
    PostN = 0;
    Rdcu95PtrLeave(&In, &p1);
}

static void TestAbsolute(void)
{
    RDCU95_PTR tab;
    RDCU95_PTR mou;

    Fresh(RDCU95_ON_KEYS | RDCU95_ON_POINTER);
    Rdcu95PtrArrive(&In, &tab, 2);
    Rdcu95PtrArrive(&In, &mou, 3);
    /* a tablet's position with left down, then a mouse's right press */
    Ptr(&tab, UMOU_LEFT_DOWN, 100, 200, 1);
    Ptr(&mou, UMOU_RIGHT_DOWN, 0, 0, 0);
    EQ(AskMouseN, 1, "abs: one System VM event for two changes");
    Rdcu95MouseTurn(&In, 0);
    EQ(PostN, 1, "abs: VMOUSE can consume the first transition before the next");
    EQ(AskMouseN, 2, "abs: another event for the next transition");
    Rdcu95MouseTurn(&In, 0);
    EQ(PostN, 2, "abs: one post for each change");
    PostIs(0, 1, 100, 200, RDCU95_VMD_LEFT, "abs: the position with the tablet's press");
    PostIs(1, 1, 100, 200, RDCU95_VMD_LEFT | RDCU95_VMD_RIGHT, "abs: the last post with both held");
    PostN = 0;
    Ptr(&tab, 0, 300, 400, 1);
    Rdcu95MouseTurn(&In, 0);
    EQ(PostN, 1, "abs: a move alone, one post");
    PostIs(0, 1, 300, 400, RDCU95_VMD_LEFT | RDCU95_VMD_RIGHT, "abs: with the buttons held now");
    PostN = 0;
    Ptr(&tab, 0, 10, 20, 1);
    Ptr(&mou, 0, 3, 3, 0);
    Rdcu95MouseTurn(&In, 0);
    EQ(PostN, 2, "abs: a position and relative motion, two posts");
    PostIs(0, 1, 10, 20, RDCU95_VMD_LEFT | RDCU95_VMD_RIGHT, "abs: the position first");
    PostIs(1, 0, 3, 3, RDCU95_VMD_LEFT | RDCU95_VMD_RIGHT, "abs: then the motion");
    PostN = 0;
    Ptr(&tab, UMOU_LEFT_UP, 30, 40, 1);
    Ptr(&mou, 0, -4, 2, 0);
    Rdcu95MouseTurn(&In, 0);
    EQ(PostN, 1, "abs: finish the button post before relative motion");
    PostIs(0, 1, 30, 40, RDCU95_VMD_RIGHT, "abs: leave the other pointer's button held");
    Rdcu95MouseTurn(&In, 0);
    PostIs(1, 0, -4, 2, RDCU95_VMD_RIGHT, "abs: resume the queued relative motion");
    PostN = 0;
    Rdcu95PtrLeave(&In, &tab);
    Rdcu95PtrLeave(&In, &mou);
    Rdcu95MouseTurn(&In, 0);
    EQ(PostN, 1, "abs: the remaining pointer lets go");
    PostIs(0, 0, 0, 0, 0, "abs: nothing held at the end");
    PostN = 0;
}

static void TestDeferredAbsolute(void)
{
    RDCU95_PTR tab;
    RDCU95_PTR mou;

    Fresh(RDCU95_ON_POINTER);
    Rdcu95PtrArrive(&In, &tab, 2);
    Rdcu95PtrArrive(&In, &mou, 3);
    Ptr(&tab, 0, 100, 200, 1);
    Ptr(&mou, UMOU_LEFT_DOWN, 3, 4, 0);
    EQ(Rdcu95MouseTurn(&In, 1), 1, "lookup: first position is deferred");
    EQ(PostN, 1, "lookup: mixed relative motion and press drain");
    PostIs(0, 0, 3, 4, RDCU95_VMD_LEFT, "lookup: relative press keeps its motion");
    EQ(In.MousePending, 0, "lookup: release the scheduled-event slot");

    Ptr(&tab, 0, 300, 400, 1);
    Ptr(&mou, UMOU_LEFT_UP, -2, 1, 0);
    EQ(AskMouseN, 2, "lookup: later relative input can schedule another turn");
    EQ(Rdcu95MouseTurn(&In, 1), 1, "lookup: still deferred without a callback");
    PostIs(1, 0, -2, 1, 0, "lookup: release and motion still drain");
    EQ(PostN, 2, "lookup: only relative posts while waiting");

    Rdcu95ResumeMouse(&In);
    Rdcu95ResumeMouse(&In);
    EQ(AskMouseN, 3, "lookup: callback queues exactly one waiting turn");
    Rdcu95MouseTurn(&In, 0);
    PostIs(2, 1, 100, 200, 0, "lookup: keep the first deferred position");
    EQ(PostN, 3, "lookup: replay the first position in its own turn");
    EQ(AskMouseN, 4, "lookup: queue another turn for the latest position");
    Rdcu95MouseTurn(&In, 0);
    PostIs(3, 1, 300, 400, 0, "lookup: deliver the latest coalesced position");
    Rdcu95ResumeMouse(&In);
    EQ(AskMouseN, 4, "lookup: no event when no position is waiting");
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuhc9tBody)
{
    TestKeyBytes();
    TestWhole();
    TestOwed();
    TestModifiers();
    TestGate();
    TestPartial();
    TestLeds();
    TestBelow();
    TestPointerOff();
    TestTold();
    TestButtons();
    TestAbsolute();
    TestDeferredAbsolute();
    /* the context rules over the whole run */
    EQ(LockFaults, 0, "the lock always taken once at a time and released");
    EQ(CallLocked, 0, "no call of the table made with the lock held");
    EQ(Depth, 0, "nothing left held");
    printf("%lu checks, %lu failures\n", Checks, Failures);
    return Failures == 0 ? 0 : 1;
}
