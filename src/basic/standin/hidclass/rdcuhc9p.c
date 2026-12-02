/*
 * rdcuhc9p.c - the keyboard and pointer upper side of the HID class
 * stand-in on Windows 95 (design record 0035): the part with no system
 * header. See rdcuhc9p.h.
 *
 * Written new here. What it does is WINUSB's Windows 95 side's, read in
 * WINUSB 1.4-pre's src/vxd/platvxd.c (SHA-256 afb3af6d...): a whole key
 * sequence or nothing in a ring of 256 bytes (plat_key, 196-208), up to 64
 * bytes at a time to VKD_Force_Keys and the rest kept (vxd_event,
 * 426-451), the gate (keys_ready, 412-425), the lights from the focus VM's
 * BIOS shift byte (plat_kbd_leds, 2219-2232), the changes of the buttons
 * queued and the motion added up (mouse_event, 213-232); nothing of its
 * code is taken. The keys are translated by the NT side's rdcuhcnk.c.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "rdcuhc9p.h"

#define RDCU95_MOTION_MAX   0x7FFFFFFFL

static const UCHAR Rdcu95Bit[3] = { RDCU95_VMD_LEFT, RDCU95_VMD_RIGHT, RDCU95_VMD_MIDDLE };

ULONG Rdcu95Choose(ULONG VmmVersion, int VmdAnswers)
{
    if ((VmmVersion & 0xFFFF) < 0x0400) {
        return 0;
    }
    return RDCU95_ON_KEYS | (VmdAnswers ? RDCU95_ON_POINTER : 0);
}

void Rdcu95Init(RDCU95_INPUT *In, const RDCU95_VXD *Vxd, ULONG On)
{
    UCHAR *p = (UCHAR *)In;
    ULONG i;

    for (i = 0; i < sizeof(*In); i++) {
        p[i] = 0;
    }
    In->Vxd = Vxd;
    In->On = On;
}

/* ------------------------------------------------------------------ */
/* The keys                                                           */
/* ------------------------------------------------------------------ */

ULONG Rdcu95KeyBytes(const RDCUNT_KBD_REC *Rec, ULONG N, UCHAR *Out)
{
    ULONG i;
    ULONG n = 0;

    for (i = 0; i < N; i++) {
        UCHAR code = (UCHAR)(Rec[i].MakeCode & 0x7F);
        int brk = (Rec[i].Flags & RDCUNT_KEY_BREAK) != 0;

        if ((Rec[i].Flags & RDCUNT_KEY_E0) != 0 && code == 0x37) {
            /* Print Screen alone, with the fake shifts WINUSB's 9x core gives it (hid.c 77-81) */
            Out[n++] = 0xE0;
            Out[n++] = (UCHAR)(brk ? 0xB7 : 0x2A);
            Out[n++] = 0xE0;
            Out[n++] = (UCHAR)(brk ? 0xAA : 0x37);
            continue;
        }
        if ((Rec[i].Flags & RDCUNT_KEY_E1) != 0) {
            Out[n++] = 0xE1;
        }
        if ((Rec[i].Flags & RDCUNT_KEY_E0) != 0) {
            Out[n++] = 0xE0;
        }
        Out[n++] = (UCHAR)(code | (brk ? 0x80 : 0));
    }
    return n;
}

/* The bytes a key's break may take, kept from its make until its break: Print Screen's with its
   fake shifts, none for Pause (its sequence holds its own break), an E0 key's two for the rest */
static ULONG Owe(USHORT Usage)
{
    if (Usage == 0x48) {
        return 0;
    }
    return Usage == 0x46 ? 4 : 2;
}

/* Lock held: the bytes queued */
static ULONG KeyUsed(const RDCU95_INPUT *In)
{
    return (In->KeyHead + RDCU95_KEYQ - In->KeyTail) % RDCU95_KEYQ;
}

/* Lock held: whether Bytes more and Owed more fit beside every break owed */
static int KeyFits(const RDCU95_INPUT *In, ULONG Bytes, ULONG Owed)
{
    return KeyUsed(In) + Bytes + In->Owed + Owed <= RDCU95_KEYQ - 1;
}

/* Lock held */
static void KeyPut(RDCU95_INPUT *In, const UCHAR *Bytes, ULONG N)
{
    ULONG j;

    for (j = 0; j < N; j++) {
        In->KeyQ[In->KeyHead] = Bytes[j];
        In->KeyHead = (In->KeyHead + 1) % RDCU95_KEYQ;
    }
}

/* Not held: one event of one keyboard; answers nonzero when bytes were queued. A break of a key
   given down always fits: its make left room for it (In->Owed), and Owe bounds its bytes */
static int KeyEvent(RDCU95_INPUT *In, RDCU95_KBD *K, const USB_KEY_EVENT *E)
{
    const RDCU95_VXD *v = In->Vxd;
    RDCUNT_KBD_REC rec[RDCUNT_KEY_MAX_OUT];
    UCHAR bytes[RDCU95_KEY_MAX_SEQ];
    USHORT u = E->Usage;
    int brk = (E->Flags & UKEY_BREAK) != 0;
    UCHAR bit;
    int down;
    int put = 0;
    ULONG n;
    ULONG b;
    ULONG lk;

    n = RdcuNtKeyToSet1(&K->Nt, E, rec);
    if (n == 0 || u > 0xFF) {
        return 0;
    }
    b = Rdcu95KeyBytes(rec, n, bytes);
    bit = (UCHAR)(1 << (u & 7));
    lk = v->Lock(v->Ctx);
    down = (K->Down[u >> 3] & bit) != 0;
    if (u >= 0xE0 && u <= 0xE7) {
        /* a modifier, counted across the keyboards as WINUSB's hid.c counts it */
        UCHAR *c = &In->ModCount[u - 0xE0];
        if (!brk && !down) {
            if (*c != 0) {
                (*c)++;
                K->Down[u >> 3] = (UCHAR)(K->Down[u >> 3] | bit);
            } else if (KeyFits(In, b, Owe(u))) {
                KeyPut(In, bytes, b);
                In->Owed += Owe(u);
                *c = 1;
                K->Down[u >> 3] = (UCHAR)(K->Down[u >> 3] | bit);
                put = 1;
            } else {
                In->KeysLost++;
            }
        } else if (brk && down) {
            K->Down[u >> 3] = (UCHAR)(K->Down[u >> 3] & ~bit);
            if (*c != 0 && --(*c) == 0) {
                KeyPut(In, bytes, b);
                In->Owed -= Owe(u);
                put = 1;
            }
        }
    } else if (!brk) {
        /* a make, or a repeat of a key down whose break is owed already */
        ULONG owe = down ? 0 : Owe(u);
        if (KeyFits(In, b, owe)) {
            KeyPut(In, bytes, b);
            if (owe != 0) {
                In->Owed += owe;
                K->Down[u >> 3] = (UCHAR)(K->Down[u >> 3] | bit);
            }
            put = 1;
        } else {
            In->KeysLost++;
        }
    } else if (down) {
        /* a break whose make was given; one whose make was not is not given */
        K->Down[u >> 3] = (UCHAR)(K->Down[u >> 3] & ~bit);
        KeyPut(In, bytes, b);
        In->Owed -= Owe(u);
        put = 1;
    }
    v->Unlock(v->Ctx, lk);
    return put;
}

void Rdcu95KbdArrive(RDCU95_INPUT *In, RDCU95_KBD *K)
{
    const RDCU95_VXD *v = In->Vxd;
    UCHAR *p = (UCHAR *)K;
    ULONG lk;
    ULONG i;

    for (i = 0; i < sizeof(*K); i++) {
        p[i] = 0;
    }
    lk = v->Lock(v->Ctx);
    In->Keyboards++;
    v->Unlock(v->Ctx, lk);
}

void Rdcu95KbdLeave(RDCU95_INPUT *In, RDCU95_KBD *K)
{
    const RDCU95_VXD *v = In->Vxd;
    USB_KEY_EVENT e;
    ULONG lk;
    ULONG u;
    int ask = 0;

    if ((In->On & RDCU95_ON_KEYS) != 0) {
        for (u = 0; u < 256; u++) {
            if ((K->Down[u >> 3] & (1 << (u & 7))) != 0) {
                e.Usage = (USHORT)u;
                e.Flags = UKEY_BREAK;
                ask |= KeyEvent(In, K, &e);
            }
        }
    }
    lk = v->Lock(v->Ctx);
    if (In->Keyboards != 0) {
        In->Keyboards--;
    }
    v->Unlock(v->Ctx, lk);
    if (ask) {
        v->AskKeys(v->Ctx);
    }
}

void Rdcu95Keys(RDCU95_INPUT *In, RDCU95_KBD *K, const USB_KEY_EVENT *Events, ULONG Count)
{
    const RDCU95_VXD *v = In->Vxd;
    int ask = 0;
    ULONG i;

    if ((In->On & RDCU95_ON_KEYS) == 0) {
        return;
    }
    for (i = 0; i < Count; i++) {
        ask |= KeyEvent(In, K, &Events[i]);
    }
    if (ask) {
        v->AskKeys(v->Ctx);
    }
}

/* Not held: WINUSB's keys_ready, on VMM 4.00 and later */
static int KeysReady(const RDCU95_INPUT *In)
{
    const RDCU95_VXD *v = In->Vxd;
    ULONG vm;

    if (v->InitState(v->Ctx) < RDCU95_SYSSTATE_PREINITCOMPLETE) {
        return 0;
    }
    vm = v->FocusVm(v->Ctx);
    return vm == 0 || (v->VmStatus(v->Ctx, vm) & (RDCU95_VMSTAT_CREATING | RDCU95_VMSTAT_NOT_EXECUTEABLE)) == 0;
}

int Rdcu95KeyTurn(RDCU95_INPUT *In)
{
    const RDCU95_VXD *v = In->Vxd;
    UCHAR buf[RDCU95_KEY_CHUNK];
    ULONG n;
    ULONG i;
    ULONG left;
    ULONG lk;
    int more;

    if ((In->On & RDCU95_ON_KEYS) == 0) {
        return 0;
    }
    lk = v->Lock(v->Ctx);
    n = KeyUsed(In);
    v->Unlock(v->Ctx, lk);
    if (n == 0) {
        return 0;
    }
    if (!KeysReady(In)) {
        return 1;
    }
    /* copied out, the tail left where it is: what VKD does not take stays first; this turn is the
       one reader, and the writers only add at the head */
    lk = v->Lock(v->Ctx);
    n = KeyUsed(In);
    if (n > RDCU95_KEY_CHUNK) {
        n = RDCU95_KEY_CHUNK;
    }
    for (i = 0; i < n; i++) {
        buf[i] = In->KeyQ[(In->KeyTail + i) % RDCU95_KEYQ];
    }
    v->Unlock(v->Ctx, lk);
    left = v->ForceKeys(v->Ctx, buf, n);
    if (left > n) {
        left = n;
    }
    lk = v->Lock(v->Ctx);
    In->KeyTail = (In->KeyTail + n - left) % RDCU95_KEYQ;
    more = KeyUsed(In) != 0;
    v->Unlock(v->Ctx, lk);
    return more;
}

int Rdcu95LedTurn(RDCU95_INPUT *In)
{
    const RDCU95_VXD *v = In->Vxd;
    ULONG lk;
    ULONG k;
    ULONG vm = 0;
    ULONG b;
    ULONG leds;

    lk = v->Lock(v->Ctx);
    k = In->Keyboards;
    v->Unlock(v->Ctx, lk);
    if (k == 0 || (In->On & RDCU95_ON_KEYS) == 0) {
        In->LedsKnown = 0;
        return 0;
    }
    /* the focus VM's, the system VM's before the gate and while the focus VM is being created or
       cannot run, as plat_kbd_leds */
    if (v->InitState(v->Ctx) >= RDCU95_SYSSTATE_PREINITCOMPLETE) {
        vm = v->FocusVm(v->Ctx);
    }
    if (vm == 0 || (v->VmStatus(v->Ctx, vm) & (RDCU95_VMSTAT_CREATING | RDCU95_VMSTAT_NOT_EXECUTEABLE)) != 0) {
        vm = v->SysVm(v->Ctx);
    }
    if (vm == 0) {
        return 1;
    }
    b = v->BiosShift(v->Ctx, vm);
    leds = ((b & RDCU95_BIOS_SCROLL) != 0 ? ULED_SCROLL : 0) | ((b & RDCU95_BIOS_NUM) != 0 ? ULED_NUM : 0) |
           ((b & RDCU95_BIOS_CAPS) != 0 ? ULED_CAPS : 0);
    if (!In->LedsKnown || leds != In->LedsGiven) {
        In->LedsGiven = leds;
        In->LedsKnown = 1;
        v->SetLeds(v->Ctx, leds);
    }
    return 1;
}

ULONG Rdcu95KeysLost(RDCU95_INPUT *In)
{
    const RDCU95_VXD *v = In->Vxd;
    ULONG lk = v->Lock(v->Ctx);
    ULONG n = In->KeysLost;

    v->Unlock(v->Ctx, lk);
    return n;
}

/* ------------------------------------------------------------------ */
/* The pointer                                                        */
/* ------------------------------------------------------------------ */

/* Lock held: one of a pointer's buttons down or up, counted once for that pointer */
static void Hold(RDCU95_INPUT *In, RDCU95_PTR *P, ULONG Which, int Down)
{
    UCHAR bit = Rdcu95Bit[Which];

    if (Down && (P->Held & bit) == 0) {
        P->Held = (UCHAR)(P->Held | bit);
        In->BtnCount[Which]++;
    } else if (!Down && (P->Held & bit) != 0) {
        P->Held = (UCHAR)(P->Held & ~bit);
        if (In->BtnCount[Which] != 0) {
            In->BtnCount[Which]--;
        }
    }
}

/* Lock held: the buttons any pointer holds; a change queued in order, the newest queued replaced
   when the queue is full, as mouse_event; answers nonzero on a change */
static int Changed(RDCU95_INPUT *In)
{
    UCHAR g = 0;
    ULONG i;

    for (i = 0; i < 3; i++) {
        if (In->BtnCount[i] != 0) {
            g = (UCHAR)(g | Rdcu95Bit[i]);
        }
    }
    if (g == In->Given) {
        return 0;
    }
    In->Given = g;
    if (In->BtnN < RDCU95_BTNQ) {
        In->BtnQ[In->BtnN++] = g;
    } else {
        In->BtnQ[RDCU95_BTNQ - 1] = g;
    }
    return 1;
}

/* Lock held: a sum held to the posts' 32-bit range */
static LONG Sum(LONG A, LONG B)
{
    if (B > 0 && A > RDCU95_MOTION_MAX - B) {
        return RDCU95_MOTION_MAX;
    }
    if (B < 0 && A < -RDCU95_MOTION_MAX - B) {
        return -RDCU95_MOTION_MAX;
    }
    return A + B;
}

void Rdcu95PtrArrive(RDCU95_INPUT *In, RDCU95_PTR *P, ULONG Buttons)
{
    const RDCU95_VXD *v = In->Vxd;
    ULONG lk;
    int first;

    P->Held = 0;
    if ((In->On & RDCU95_ON_POINTER) == 0) {
        return;
    }
    lk = v->Lock(v->Ctx);
    first = !In->Told;
    In->Told = 1;
    v->Unlock(v->Ctx, lk);
    /* VMOUSE stores one mouse: told of this one only where it has none */
    if (first && v->MouseType(v->Ctx) == RDCU95_VMD_TYPE_UNDEFINED) {
        v->MouseData(v->Ctx, RDCU95_VMD_TYPE_PS2, 0, Buttons >= 3 ? 3 : 2);
    }
}

void Rdcu95PtrLeave(RDCU95_INPUT *In, RDCU95_PTR *P)
{
    const RDCU95_VXD *v = In->Vxd;
    ULONG lk;
    ULONG i;
    int ask = 0;

    if ((In->On & RDCU95_ON_POINTER) == 0) {
        return;
    }
    lk = v->Lock(v->Ctx);
    for (i = 0; i < 3; i++) {
        Hold(In, P, i, 0);
    }
    if (Changed(In) && !In->MousePending) {
        In->MousePending = 1;
        ask = 1;
    }
    v->Unlock(v->Ctx, lk);
    if (ask) {
        v->AskMouse(v->Ctx);
    }
}

void Rdcu95Pointer(RDCU95_INPUT *In, RDCU95_PTR *P, const USB_MOUSE_EVENT *E)
{
    static const USHORT down[3] = { UMOU_LEFT_DOWN, UMOU_RIGHT_DOWN, UMOU_MIDDLE_DOWN };
    static const USHORT up[3] = { UMOU_LEFT_UP, UMOU_RIGHT_UP, UMOU_MIDDLE_UP };
    const RDCU95_VXD *v = In->Vxd;
    ULONG lk;
    ULONG i;
    int any;
    int ask = 0;

    if ((In->On & RDCU95_ON_POINTER) == 0) {
        return;
    }
    lk = v->Lock(v->Ctx);
    for (i = 0; i < 3; i++) {
        if ((E->ButtonFlags & down[i]) != 0) {
            Hold(In, P, i, 1);
        }
        if ((E->ButtonFlags & up[i]) != 0) {
            Hold(In, P, i, 0);
        }
    }
    any = Changed(In);
    /* buttons 4 and 5, the wheel and the horizontal wheel are not given (record 0035, section 2.5) */
    if (E->Absolute) {
        In->AbsX = E->X;
        In->AbsY = E->Y;
        In->AbsNew = 1;
        any = 1;
    } else if (E->X != 0 || E->Y != 0) {
        In->Dx = Sum(In->Dx, E->X);
        In->Dy = Sum(In->Dy, E->Y);
        any = 1;
    }
    if (any && !In->MousePending) {
        In->MousePending = 1;
        ask = 1;
    }
    v->Unlock(v->Ctx, lk);
    if (ask) {
        v->AskMouse(v->Ctx);
    }
}

/* Application time can finish while another pointer turn is already queued. */
void Rdcu95ResumeMouse(RDCU95_INPUT *In)
{
    const RDCU95_VXD *v = In->Vxd;
    ULONG lk = v->Lock(v->Ctx);
    int ask = In->AbsNew && !In->MousePending;

    if (ask) {
        In->MousePending = 1;
    }
    v->Unlock(v->Ctx, lk);
    if (ask) {
        v->AskMouse(v->Ctx);
    }
}

int Rdcu95MouseTurn(RDCU95_INPUT *In, int DeferAbsolute)
{
    const RDCU95_VXD *v = In->Vxd;
    UCHAR q[RDCU95_BTNQ];
    ULONG n;
    ULONG i;
    LONG dx;
    LONG dy;
    LONG ax;
    LONG ay;
    int absNew;
    int first;
    UCHAR given;
    ULONG lk;

    lk = v->Lock(v->Ctx);
    absNew = In->AbsNew;
    ax = In->AbsX;
    ay = In->AbsY;
    if (absNew && DeferAbsolute && !In->AbsDeferred) {
        In->DeferredX = ax;
        In->DeferredY = ay;
        In->AbsDeferred = 1;
    }
    first = absNew && !DeferAbsolute && In->AbsDeferred &&
            (ax != In->DeferredX || ay != In->DeferredY);
    if (!DeferAbsolute) {
        In->AbsDeferred = 0;
    }
    n = In->BtnN;
    /* VMOUSE can have only one relative message pending. Give it a turn
       between the tablet's button changes and before later relative motion. */
    if (absNew && !DeferAbsolute &&
        (first || (n != 0 && (n > 1 || In->Dx != 0 || In->Dy != 0)))) {
        if (first) {
            ax = In->DeferredX;
            ay = In->DeferredY;
        }
        given = (UCHAR)(n == 0 ? In->Given : In->BtnQ[0]);
        if (n != 0) {
            for (i = 1; i < n; i++) {
                In->BtnQ[i - 1] = In->BtnQ[i];
            }
            In->BtnN = n - 1;
        }
        In->AbsNew = (UCHAR)(first || n > 1);
        v->Unlock(v->Ctx, lk);
        v->PostAbs(v->Ctx, ax, ay, given);
        v->AskMouse(v->Ctx);
        return 0;
    }
    for (i = 0; i < n; i++) {
        q[i] = In->BtnQ[i];
    }
    In->BtnN = 0;
    dx = In->Dx;
    dy = In->Dy;
    In->Dx = 0;
    In->Dy = 0;
    if (!DeferAbsolute) {
        In->AbsNew = 0;
    }
    given = In->Given;
    In->MousePending = 0;
    v->Unlock(v->Ctx, lk);

    /* an absolute position first, with each change of the buttons in its own post, so that a
       tablet's press lands where the pen is */
    if (absNew && !DeferAbsolute) {
        v->PostAbs(v->Ctx, ax, ay, n == 0 ? given : q[0]);
        n = 0;
    }
    /* each change in its own post, the motion so far with the first, as vxd_vmevent gives each */
    for (i = 0; i < n; i++) {
        v->PostRel(v->Ctx, dx, dy, q[i]);
        dx = 0;
        dy = 0;
    }
    if (dx != 0 || dy != 0) {
        v->PostRel(v->Ctx, dx, dy, given);
    }
    return absNew && DeferAbsolute;
}
