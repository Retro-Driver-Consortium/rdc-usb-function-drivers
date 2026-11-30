/*
 * rdcuhcnk.c - HID keyboard usages to scan code set 1, for the keyboard
 * port of the HID class stand-in on Windows NT 3.1 to 4.0 (design record
 * 0032, section 4.4).
 *
 * The HID core gives a key as its HID usage and leaves the translation to
 * each host (design record 0005, section 2). Carried from rdc-usb-windows,
 * src/nt/ntkeys.c: the two tables and MapUsage are WINUSB 1.4's (its NT
 * line as it stood at 1.3, src/usbhid.c 62-97), as written, and the same
 * in WINUSB 1.4-pre's src/nt/src/usbhid.c 81-114; the rest was written new
 * in rdc-usb-windows on the core's usage events (the special cases
 * WINUSB 1.4 had inside KbdReport). One change here: the modifiers that
 * are down are each keyboard's own (RDCUNT_KBD_STATE, given by the
 * caller), where rdc-usb-windows kept one state for every keyboard
 * (record 0032, question 611).
 *
 * No copyright line: the files it was carried from carry none
 * (docs/legal-provenance.md).
 */

#include "rdcuhcnp.h"

/* USB usage (page 7) to scan code set 1; 0x100 marks an E0 prefix */
static const USHORT KeyMap[0x74] = {
    0, 0, 0, 0,
    0x1E, 0x30, 0x2E, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26,     /* 04 a..l */
    0x32, 0x31, 0x18, 0x19, 0x10, 0x13, 0x1F, 0x14, 0x16, 0x2F, 0x11, 0x2D,     /* 10 m..x */
    0x15, 0x2C,                                                                 /* 1c y z */
    0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x0B,                 /* 1e 1..0 */
    0x1C, 0x01, 0x0E, 0x0F, 0x39, 0x0C, 0x0D, 0x1A, 0x1B, 0x2B, 0x2B, 0x27,     /* 28 */
    0x28, 0x29, 0x33, 0x34, 0x35, 0x3A,                                         /* 34 */
    0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0x40, 0x41, 0x42, 0x43, 0x44, 0x57, 0x58,     /* 3a F1..F12 */
    0x137, 0x46, 0x45,                                                          /* 46 prtsc scroll pause */
    0x152, 0x147, 0x149, 0x153, 0x14F, 0x151, 0x14D, 0x14B, 0x150, 0x148,       /* 49 ins..up */
    0x45, 0x135, 0x37, 0x4A, 0x4E, 0x11C, 0x4F, 0x50, 0x51, 0x4B, 0x4C, 0x4D,   /* 53 numlock.. */
    0x47, 0x48, 0x49, 0x52, 0x53,                                               /* 5f kp7..kp. */
    0x56, 0x15D, 0x15E, 0x59,                                                   /* 64 */
    0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6A, 0x6B, 0x6C, 0x6D, 0x6E, 0x76      /* 68 F13..F24 */
};

static const USHORT ModMap[8] = { 0x1D, 0x2A, 0x38, 0x15B, 0x11D, 0x36, 0x138, 0x15C };

static USHORT MapUsage(UCHAR u)
{
    if (u < 0x74) {
        return KeyMap[u];
    }
    switch (u) {
    case 0x85: return 0x7E;
    case 0x87: return 0x73;
    case 0x88: return 0x70;
    case 0x89: return 0x7D;
    case 0x8A: return 0x79;
    case 0x8B: return 0x7B;
    case 0x8C: return 0x5C;
    default:   return 0;
    }
}

/* Any context; no lock needed (writes the caller's buffer alone). */
static ULONG PutKey(RDCUNT_KBD_REC *Out, ULONG N, USHORT Code, USHORT Flags)
{
    Out[N].UnitId = 0;
    Out[N].MakeCode = (USHORT)(Code & 0xFF);
    Out[N].Flags = (USHORT)(Flags | ((Code & 0x100) ? RDCUNT_KEY_E0 : 0));
    Out[N].Reserved = 0;
    Out[N].ExtraInformation = 0;
    return N + 1;
}

/* A typematic repeat arrives as a further make of the usage and is
   translated as any make; Pause is not repeated by the core, and its break
   is not reported, as in WINUSB 1.4. Print Screen with Alt is SysRq, its
   make and its break each read against the modifiers down at that event,
   as WINUSB 1.4 reads the report's modifier byte at each. */
ULONG RdcuNtKeyToSet1(RDCUNT_KBD_STATE *S, const USB_KEY_EVENT *E, RDCUNT_KBD_REC *Out)
{
    USHORT usage = E->Usage;
    USHORT flags = (USHORT)((E->Flags & UKEY_BREAK) ? RDCUNT_KEY_BREAK : RDCUNT_KEY_MAKE);
    USHORT code;
    ULONG n = 0;

    if (usage >= 0xE0 && usage <= 0xE7) {
        UCHAR bit = (UCHAR)(1 << (usage - 0xE0));
        if (flags & RDCUNT_KEY_BREAK) {
            S->ModsDown = (UCHAR)(S->ModsDown & ~bit);
        } else {
            S->ModsDown = (UCHAR)(S->ModsDown | bit);
        }
        return PutKey(Out, 0, ModMap[usage - 0xE0], flags);
    }
    if (usage > 0xFF) {
        return 0;
    }
    if (usage == 0x48) {
        /* Pause: with Ctrl it is Break (E0 46), make and break at once;
           otherwise the sequence E1 1D 45, E1 9D C5 */
        if (flags & RDCUNT_KEY_BREAK) {
            return 0;
        }
        if (S->ModsDown & 0x11) {
            n = PutKey(Out, n, 0x146, RDCUNT_KEY_MAKE);
            n = PutKey(Out, n, 0x146, RDCUNT_KEY_BREAK);
        } else {
            n = PutKey(Out, n, 0x1D, RDCUNT_KEY_MAKE | RDCUNT_KEY_E1);
            n = PutKey(Out, n, 0x45, RDCUNT_KEY_MAKE);
            n = PutKey(Out, n, 0x1D, RDCUNT_KEY_BREAK | RDCUNT_KEY_E1);
            n = PutKey(Out, n, 0x45, RDCUNT_KEY_BREAK);
        }
        return n;
    }
    code = MapUsage((UCHAR)usage);
    if (usage == 0x46 && (S->ModsDown & 0x44)) {
        code = 0x54;                            /* Print Screen with Alt: SysRq */
    }
    if (code == 0) {
        return 0;
    }
    return PutKey(Out, 0, code, flags);
}
