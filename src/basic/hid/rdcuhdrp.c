/*
 * rdcuhdrp.c (USBNT's hidparse.c) - small HID report descriptor parser.
 *
 * HidParseMouse finds the buttons, X, Y, wheel and horizontal pan fields of
 * a mouse or pointer report; when the device has no mouse collection it
 * falls back to a touch screen / pen (absolute, tip switch = left button)
 * or a touch pad (absolute finger position turned into relative motion).
 * HidParseKeyboard finds the modifier bits, the key array or bitmap and the
 * LED output report of a keyboard; HidKbdToBoot turns any such report into
 * the 8 byte boot protocol report the keyboard code works with.
 * Record 0010 (roadmap task 6.5) adds what usb-wdm-free's absptr does for
 * absolute pointers (usb-wdm-free, commit
 * 8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b, src/hid/absptr/apcore.c and
 * usbio.c, whose notices read "SPDX-License-Identifier: GPL-2.0-or-later"
 * and "Copyright (C) 2026 Yeo Kheng Meng"): In Range, the secondary
 * barrel switch, Confidence, a touch screen's contact slots and Contact
 * Count, the Device Mode feature and its report, every input report's
 * length, an absolute X or Y with no range refused.
 * Record 0016, step 7b: the contract's statuses and memory and
 * src/common's helpers in place of the interim seam's.
 */

#define RDCUHID_CONTRACT_ONLY   /* the core: the contract, not the seam (rdcuhdin.h) */
#include "rdcuhdin.h"
#include "rdcuclut.h"

#define MAX_USAGES      32
#define MAX_STACK       4
#define MAX_IDS         16
#define HP_MAXBITS      65535   /* the most bits of one report: what its 16-bit length holds */
#ifndef HP_STEP
#define HP_STEP(n)              /* a host test counts the fields given to the layouts here */
#endif

typedef struct _HP_GLOBAL {
    ULONG   UsagePage;
    LONG    LogMin;
    LONG    LogMax;
    ULONG   LogMaxRaw;
    UCHAR   LogMaxSize;
    ULONG   ReportSize;
    UCHAR   ReportId;
    UCHAR   Pad;
    ULONG   ReportCount;
} HP_GLOBAL;

/* one main item (input, output or feature) as seen by the walker callback */
typedef struct _HP_ITEM {
    ULONG           AppUsage;       /* top level application collection */
    ULONG           CollUsage;      /* innermost collection */
    UCHAR           Main;           /* 8 input, 9 output, 0xB feature */
    UCHAR           LogicalNo;      /* logical collections seen so far in the application (fingers) */
    UCHAR           FingerNo;       /* the Finger or Stylus collection the item is in, 1 the first; 0 outside one */
    ULONG           Flags;
    const HP_GLOBAL *G;
    ULONG           BitOff;
    ULONG           Count;
    ULONG           Size;
    const ULONG    *Usages;
    ULONG           NUsages;
    ULONG           UMin;
    ULONG           UMax;
    int             HasRange;
} HP_ITEM;

typedef void (*HP_CALLBACK)(void *Ctx, const HP_ITEM *It);

typedef struct _HP_REPORT {
    UCHAR   Id;
    USHORT  Bits[3];                /* input, output, feature */
} HP_REPORT;

static LONG SignExtend(ULONG v, int size)
{
    if (size == 1) return (LONG)(signed char)(UCHAR)v;
    if (size == 2) return (LONG)(SHORT)(USHORT)v;
    return (LONG)v;
}

static ULONG UsageAt(const HP_ITEM *It, ULONG k)
{
    if (It->HasRange) {
        ULONG u = It->UMin + k;
        return u > It->UMax ? It->UMax : u;
    }
    if (It->NUsages != 0) {
        return It->Usages[k < It->NUsages ? k : It->NUsages - 1];
    }
    return 0;
}

/* walks the descriptor; returns the report table so callers can get the
   total size of a report */
static int HidWalk(const UCHAR *Desc, ULONG Len, HP_CALLBACK Cb, void *Ctx, HP_REPORT *Reps, int *NReps,
                   UCHAR *UsesIds)
{
    HP_GLOBAL g;
    HP_GLOBAL stack[MAX_STACK];
    int sp = 0;
    ULONG usages[MAX_USAGES];
    ULONG nusages = 0;
    ULONG umin = 0, umax = 0;
    int hasMin = 0, hasMax = 0;
    ULONG appUsage = 0;
    ULONG collStack[8];
    UCHAR logical = 0;
    UCHAR fingers = 0;              /* Finger and Stylus collections seen in the application */
    UCHAR inFinger = 0;             /* the one the walk is in, 1 the first; 0 outside one */
    int fingerDepth = 0;
    int depth = 0;
    int nids = 1;
    ULONG pos = 0;
    int bad = 0;
    int i;

    RdcuClUtSet(&g, 0, sizeof(g));
    RdcuClUtSet(Reps, 0, sizeof(HP_REPORT) * MAX_IDS);
    *UsesIds = 0;
    collStack[0] = 0;

    while (pos < Len) {
        UCHAR prefix = Desc[pos];
        ULONG size, type, tag;
        ULONG data = 0;

        if (prefix == 0xFE) {
            if (pos + 2 >= Len) {
                break;
            }
            pos += 3 + Desc[pos + 1];
            continue;
        }
        size = prefix & 3;
        if (size == 3) {
            size = 4;
        }
        type = (prefix >> 2) & 3;
        tag = prefix >> 4;
        if (pos + 1 + size > Len) {
            break;
        }
        for (i = 0; i < (int)size; i++) {
            data |= (ULONG)Desc[pos + 1 + i] << (8 * i);
        }
        pos += 1 + size;

        if (type == 1) {
            switch (tag) {
            case 0x0: g.UsagePage = data; break;
            case 0x1: g.LogMin = SignExtend(data, (int)size); break;
            case 0x2: g.LogMaxRaw = data; g.LogMaxSize = (UCHAR)size; g.LogMax = SignExtend(data, (int)size); break;
            case 0x7: g.ReportSize = data; break;
            case 0x8: g.ReportId = (UCHAR)data; *UsesIds = 1; break;
            case 0x9: g.ReportCount = data; break;
            case 0xA: if (sp < MAX_STACK) stack[sp++] = g; break;
            case 0xB: if (sp > 0) g = stack[--sp]; break;
            default: break;
            }
            if (g.LogMin >= 0 && g.LogMaxSize != 0) {
                g.LogMax = (LONG)g.LogMaxRaw;
            }
            continue;
        }
        if (type == 2) {
            ULONG full = (size == 4) ? data : ((g.UsagePage << 16) | data);
            switch (tag) {
            case 0x0: if (nusages < MAX_USAGES) usages[nusages++] = full; break;
            case 0x1: umin = full; hasMin = 1; break;
            case 0x2: umax = full; hasMax = 1; break;
            default: break;
            }
            continue;
        }
        if (type != 0) {
            continue;
        }

        /* main item */
        if (tag == 0xA) {
            ULONG u = nusages ? usages[0] : (hasMin ? umin : 0);
            if (depth == 0) {
                appUsage = (data == 1) ? u : 0;
                logical = 0;
                fingers = 0;
                inFinger = 0;
            } else if (data == 2) {
                logical++;
            }
            if (depth > 0 && (u == 0x000D0022 || u == 0x000D0020) && (data == 0 || data == 2)) {
                /* a Finger or Stylus collection, physical or logical: one contact's slot */
                if (fingers < 255) {
                    fingers++;
                }
                if (inFinger == 0) {
                    inFinger = fingers;
                    fingerDepth = depth + 1;
                }
            }
            depth++;
            if (depth < 8) {
                collStack[depth] = u;
            }
        } else if (tag == 0xC) {
            if (inFinger != 0 && depth == fingerDepth) {
                inFinger = 0;
            }
            if (depth > 0) {
                depth--;
            }
            if (depth == 0) {
                appUsage = 0;
            }
        } else if (tag == 0x8 || tag == 0x9 || tag == 0xB) {
            int slot;
            int kind = (tag == 0x8) ? 0 : (tag == 0x9) ? 1 : 2;
            HP_ITEM it;

            for (slot = 0; slot < nids; slot++) {
                if (Reps[slot].Id == g.ReportId) {
                    break;
                }
            }
            if (slot == nids) {
                if (nids == MAX_IDS) {
                    bad = 1;            /* the report ID table full: refused */
                    break;
                } else {
                    Reps[nids].Id = g.ReportId;
                    nids++;
                }
            }
            it.AppUsage = appUsage;
            it.CollUsage = collStack[depth < 8 ? depth : 7];
            it.Main = (UCHAR)tag;
            it.LogicalNo = logical;
            it.FingerNo = inFinger;
            it.Flags = data;
            it.G = &g;
            it.BitOff = Reps[slot].Bits[kind];
            it.Count = g.ReportCount;
            it.Size = g.ReportSize;
            it.Usages = usages;
            it.NUsages = nusages;
            it.UMin = umin;
            it.UMax = umax;
            it.HasRange = hasMin && hasMax;
            /* the report's length bounded before the item is used: a report longer than
               HP_MAXBITS refuses the descriptor, so no count is walked and no length
               wraps in its USHORT */
            if (g.ReportSize > HP_MAXBITS || g.ReportCount > HP_MAXBITS ||
                (g.ReportCount != 0 &&
                 g.ReportSize > (HP_MAXBITS - (ULONG)Reps[slot].Bits[kind]) / g.ReportCount)) {
                bad = 1;
                break;
            }
            if (Cb != NULL && g.ReportSize != 0 && g.ReportSize <= 32) {
                HP_STEP(g.ReportCount);
                Cb(Ctx, &it);
            }
            Reps[slot].Bits[kind] = (USHORT)(Reps[slot].Bits[kind] + g.ReportCount * g.ReportSize);
        }
        nusages = 0;
        hasMin = 0;
        hasMax = 0;
    }
    *NReps = nids;
    return bad ? RDCUCL_E_PARAM : RDCUCL_OK;
}

static void SetField(HID_FIELD *f, const HP_ITEM *It, ULONG k, UCHAR Count)
{
    f->Valid = 1;
    f->ReportId = It->G->ReportId;
    f->Size = (UCHAR)It->Size;
    f->Count = Count;
    f->Offset = (USHORT)(It->BitOff + k * It->Size);
    f->Min = It->G->LogMin;
    f->Max = It->G->LogMax;
    f->Signed = (UCHAR)(It->G->LogMin < 0);
    f->Relative = (UCHAR)((It->Flags & 4) ? 1 : 0);
}

/* ---- mouse ---------------------------------------------------------- */

typedef struct _MOUSE_CTX {
    HID_MOUSE_LAYOUT Mouse;         /* mouse / pointer collection */
    HID_MOUSE_LAYOUT *Digi;         /* HID_DIGI_SLOTS: touch screen, pen, tablet or touch pad, by application
                                       and report; allocated with the parse, off the stack (section 10.9.7) */
    ULONG DigiApp[HID_DIGI_SLOTS];
    UCHAR ScreenX[32];              /* by report ID, a bit each: an absolute X with a range among a touch */
    UCHAR ScreenY[32];              /* screen's or a pen's inputs; and the same of Y */
    UCHAR Screen;                   /* one report has both */
    ULONG ScreenApp;                /* the application the two maps are of */
    UCHAR DigiId[HID_DIGI_SLOTS];   /* report id of each digitizer */
    HID_FIELD DevMode;              /* the Device Mode feature, kept for a digitizer */
} MOUSE_CTX;

/* A multi-touch screen's contact slots (record 0010, from usb-wdm-free's absptr, apcore.c
   168-186): each Finger collection's Tip Switch, Contact Identifier, X, Y and Confidence,
   and the Contact Count outside them */
static void TouchItem(HID_MOUSE_LAYOUT *l, const HP_ITEM *It)
{
    ULONG k;

    for (k = 0; k < It->Count; k++) {
        ULONG u = UsageAt(It, k);
        HID_FIELD *f = NULL;
        if (It->FingerNo == 0) {
            if (u == 0x000D0054) f = &l->Count;
        } else if (It->FingerNo <= HID_TOUCH_SLOTS) {
            HID_TOUCH_SLOT *s = &l->Slot[It->FingerNo - 1];
            if (u == 0x00010030 && !(It->Flags & 4)) f = &s->X;
            else if (u == 0x00010031 && !(It->Flags & 4)) f = &s->Y;
            else if (u == 0x000D0042) f = &s->Tip;
            else if (u == 0x000D0051) f = &s->Id;
            else if (u == 0x000D0047) f = &s->Confidence;
        }
        if (f != NULL && !f->Valid) {
            SetField(f, It, k, 1);
        }
    }
}
static void MouseItem(void *Ctx, const HP_ITEM *It)
{
    MOUSE_CTX *c = (MOUSE_CTX *)Ctx;
    HID_MOUSE_LAYOUT *l;
    BOOLEAN digi = FALSE;
    ULONG k;

    if (It->Main == 0xB && It->AppUsage == 0x000D000E && !(It->Flags & 1) && (It->Flags & 2)) {
        /* the Device Mode feature (Digitizers 0x52) of a Device Configuration collection (0x0E) */
        for (k = 0; k < It->Count; k++) {
            if (UsageAt(It, k) == 0x000D0052 && !c->DevMode.Valid) {
                SetField(&c->DevMode, It, k, 1);
            }
        }
        return;
    }
    if (It->Main != 8 || (It->Flags & 1) || !(It->Flags & 2)) {
        return;                                     /* input, variable, not constant */
    }
    if (It->AppUsage == 0x000D0004 || It->AppUsage == 0x000D0002) {
        /* before any limit of the digitizer slots below: whether there is a screen at all.
           It is one where Finish would take a pointer: an absolute X and Y with a range in
           one report of one application, as the digitizer slots below key them */
        UCHAR at = (UCHAR)(It->G->ReportId >> 3);
        UCHAR bit = (UCHAR)(1 << (It->G->ReportId & 7));
        if (c->ScreenApp != It->AppUsage) {
            c->ScreenApp = It->AppUsage;
            RdcuClUtSet(c->ScreenX, 0, sizeof(c->ScreenX));
            RdcuClUtSet(c->ScreenY, 0, sizeof(c->ScreenY));
        }
        for (k = 0; k < It->Count; k++) {
            ULONG u = UsageAt(It, k);
            if ((u == 0x00010030 || u == 0x00010031) && !(It->Flags & 4) && It->G->LogMax > It->G->LogMin) {
                (u == 0x00010030 ? c->ScreenX : c->ScreenY)[at] |= bit;
            }
        }
        if (c->ScreenX[at] & c->ScreenY[at] & bit) {
            c->Screen = 1;
        }
    }
    if (It->AppUsage == 0x00010002 || It->AppUsage == 0x00010001) {
        l = &c->Mouse;
    } else if (It->AppUsage == 0x000D0004 || It->AppUsage == 0x000D0002 || It->AppUsage == 0x000D0001 ||
               It->AppUsage == 0x000D0005) {
        int d;
        /* a slot for each digitizer application and report: a pen and a touch screen, and a
           report of buttons alone beside them; which are pointers, DigiPick decides */
        for (d = 0; d < HID_DIGI_SLOTS; d++) {
            if (c->DigiApp[d] == 0 ||
                (c->DigiApp[d] == It->AppUsage && c->DigiId[d] == It->G->ReportId)) {
                break;
            }
        }
        if (d == HID_DIGI_SLOTS) {
            return;
        }
        c->DigiApp[d] = It->AppUsage;
        c->DigiId[d] = It->G->ReportId;
        if (It->AppUsage == 0x000D0004) {
            TouchItem(&c->Digi[d], It);     /* a touch screen's contact slots, every finger's */
        }
        if (It->LogicalNo > 1) {
            return;                                 /* only the first contact of a report */
        }
        l = &c->Digi[d];
        digi = TRUE;
    } else {
        return;
    }
    for (k = 0; k < It->Count; k++) {
        ULONG u = UsageAt(It, k);
        if ((u >> 16) == 0x09) {
            /* buttons: a mouse may report 1-3 in one field and 4, 5 in another */
            UCHAR n = (UCHAR)(It->Count - k > 8 ? 8 : It->Count - k);
            UCHAR first = (UCHAR)((u & 0xFFFF) == 0 || (u & 0xFFFF) > 8 ? 1 : (u & 0xFFFF));
            if (!l->Buttons.Valid) {
                SetField(&l->Buttons, It, k, n);
                l->ButtonsFirst = first;
            } else if (!l->Buttons2.Valid && It->G->ReportId == l->Buttons.ReportId &&
                       first > l->ButtonsFirst && first <= 5) {
                SetField(&l->Buttons2, It, k, n);
                l->Buttons2First = first;
            }
            break;
        }
        if (u == 0x00010030 && !l->X.Valid) {
            SetField(&l->X, It, k, 1);
        } else if (u == 0x00010031 && !l->Y.Valid) {
            SetField(&l->Y, It, k, 1);
        } else if (u == 0x00010038 && !l->Wheel.Valid) {
            SetField(&l->Wheel, It, k, 1);
        } else if (u == 0x000C0238 && !l->Pan.Valid) {
            SetField(&l->Pan, It, k, 1);
        } else if (digi && u == 0x000D0042 && !l->Tip.Valid) {
            SetField(&l->Tip, It, k, 1);
        } else if (digi && u == 0x000D0044 && !l->Barrel.Valid) {
            SetField(&l->Barrel, It, k, 1);
        } else if (digi && u == 0x000D0045 && !l->Eraser.Valid) {
            SetField(&l->Eraser, It, k, 1);
        } else if (digi && u == 0x000D0032 && !l->InRange.Valid) {
            SetField(&l->InRange, It, k, 1);
        } else if (digi && u == 0x000D005A && !l->Barrel2.Valid) {
            SetField(&l->Barrel2, It, k, 1);
        } else if (digi && u == 0x000D0047 && !l->Confidence.Valid) {
            SetField(&l->Confidence, It, k, 1);
        }
    }
}

static int Finish(HID_MOUSE_LAYOUT *l, const HP_REPORT *Reps, int NReps, UCHAR UsesIds)
{
    int i;

    if (!l->X.Valid || !l->Y.Valid || l->X.ReportId != l->Y.ReportId) {
        return RDCUCL_E_PARAM;
    }
    if (!l->X.Relative && (l->X.Max <= l->X.Min || l->Y.Max <= l->Y.Min)) {
        return RDCUCL_E_PARAM;       /* an absolute X or Y with no range to scale over (record 0010) */
    }
    l->UsesIds = UsesIds;
    l->ReportId = l->X.ReportId;
    if (l->Buttons.Valid && l->Buttons.ReportId != l->ReportId) l->Buttons.Valid = 0;
    if (l->Buttons2.Valid && l->Buttons2.ReportId != l->ReportId) l->Buttons2.Valid = 0;
    if (l->Wheel.Valid && l->Wheel.ReportId != l->ReportId) l->Wheel.Valid = 0;
    if (l->Pan.Valid && l->Pan.ReportId != l->ReportId) l->Pan.Valid = 0;
    if (l->Tip.Valid && l->Tip.ReportId != l->ReportId) l->Tip.Valid = 0;
    if (l->Barrel.Valid && l->Barrel.ReportId != l->ReportId) l->Barrel.Valid = 0;
    if (l->Eraser.Valid && l->Eraser.ReportId != l->ReportId) l->Eraser.Valid = 0;
    if (l->InRange.Valid && l->InRange.ReportId != l->ReportId) l->InRange.Valid = 0;
    if (l->Barrel2.Valid && l->Barrel2.ReportId != l->ReportId) l->Barrel2.Valid = 0;
    if (l->Confidence.Valid && l->Confidence.ReportId != l->ReportId) l->Confidence.Valid = 0;
    for (i = 0; i < NReps; i++) {
        if (Reps[i].Id == l->ReportId) {
            l->ReportBits = Reps[i].Bits[0];
        }
    }
    l->NIn = 0;
    for (i = 0; i < NReps && i < HID_IN_REPORTS; i++) {
        if (Reps[i].Bits[0] != 0) {
            l->InId[l->NIn] = Reps[i].Id;
            l->InBits[l->NIn] = Reps[i].Bits[0];
            l->NIn++;
        }
    }
    return RDCUCL_OK;
}

/* a logical range the relative touch pad's arithmetic takes: 1 to 32,767 units */
static int SpanOk(const HID_FIELD *f)
{
    return f->Max > f->Min && (ULONG)f->Max - (ULONG)f->Min <= 32767;
}

/* a logical range a position can be scaled over */
static int Ranged(const HID_FIELD *f)
{
    return f->Valid && f->Max > f->Min;
}

/* A touch screen's contact slots made usable (record 0010, from usb-wdm-free's absptr,
   apcore.c 235-257): contiguous from the first, each with Tip Switch, X and Y in the
   pointer's report; with fewer than two and no Contact Identifier, the single touch of
   the layout's own fields */
static void EndTouch(HID_MOUSE_LAYOUT *l)
{
    UCHAR i;

    l->NumSlots = 0;
    for (i = 0; l->Touch && i < HID_TOUCH_SLOTS; i++) {
        HID_TOUCH_SLOT *s = &l->Slot[i];
        if (s->Id.Valid && s->Id.ReportId != l->ReportId) s->Id.Valid = 0;
        if (s->Confidence.Valid && s->Confidence.ReportId != l->ReportId) s->Confidence.Valid = 0;
        if (!s->Tip.Valid || !Ranged(&s->X) || !Ranged(&s->Y) || s->Tip.ReportId != l->ReportId ||
            s->X.ReportId != l->ReportId || s->Y.ReportId != l->ReportId) {
            break;
        }
        l->NumSlots = (UCHAR)(i + 1);
    }
    if (l->Count.Valid && l->Count.ReportId != l->ReportId) l->Count.Valid = 0;
    if (l->NumSlots < 2 && !(l->NumSlots == 1 && l->Slot[0].Id.Valid)) {
        l->NumSlots = 0;
        l->Count.Valid = 0;
    }
    for (i = l->NumSlots; i < HID_TOUCH_SLOTS; i++) {
        RdcuClUtSet(&l->Slot[i], 0, sizeof(l->Slot[i]));
    }
}
/* The layout of digitizer d (WINUSB 1.4-pre's DigiLayout, nt/src/hidparse.c, lines
   353-370, with what record 0010 and record 0005, section 10, add here) */
static int DigiLayout(MOUSE_CTX *c, int d, const HP_REPORT *reps, int nreps, UCHAR ids, HID_MOUSE_LAYOUT *Out)
{
    int i;

    if (c->DigiApp[d] == 0 || Finish(&c->Digi[d], reps, nreps, ids) != RDCUCL_OK || c->Digi[d].X.Relative) {
        return RDCUCL_E_PARAM;
    }
    *Out = c->Digi[d];
    Out->Kind = (c->DigiApp[d] == 0x000D0005) ? HID_PTR_TOUCHPAD : HID_PTR_DIGITIZER;
    if (Out->Kind == HID_PTR_TOUCHPAD && (!SpanOk(&Out->X) || !SpanOk(&Out->Y))) {
        return RDCUCL_E_PARAM;
    }
    if (Out->Kind == HID_PTR_DIGITIZER) {
        /* record 0010: a touch screen follows only a touch; its contact slots; the Device
           Mode feature, set when the digitizer's own reports are the ones read */
        Out->Touch = (UCHAR)(c->DigiApp[d] == 0x000D0004);
        EndTouch(Out);
        if (c->DevMode.Valid) {
            Out->DevMode = c->DevMode;
            Out->DevModeValid = 1;
            for (i = 0; i < nreps; i++) {
                if (reps[i].Id == c->DevMode.ReportId) {
                    Out->DevModeBits = reps[i].Bits[2];
                }
            }
        }
    }
    if (Out->Kind == HID_PTR_DIGITIZER && Out->Tip.Valid) {
        /* the tip switch is the left button, the barrel switch the right one; a pen's
           buttons in the Button page beyond the first (some tablets) stay (section 10.9) */
        if (Out->Touch) {
            Out->Buttons.Valid = 0;
        }
        Out->Buttons2.Valid = 0;
    }
    return RDCUCL_OK;
}

/* The Nth digitizer of the descriptor whose layout is complete (DigiLayout), from 0: the
   slots of reports that cannot be a pointer (buttons alone, Contact Count alone) passed
   over (record 0005, section 10.9.7) */
static int DigiPick(MOUSE_CTX *c, int Nth, const HP_REPORT *reps, int nreps, UCHAR ids, HID_MOUSE_LAYOUT *Out)
{
    int d;

    for (d = 0; d < HID_DIGI_SLOTS; d++) {
        if (DigiLayout(c, d, reps, nreps, ids, Out) == RDCUCL_OK && Nth-- == 0) {
            return RDCUCL_OK;
        }
    }
    RdcuClUtSet(Out, 0, sizeof(*Out));
    return RDCUCL_E_PARAM;
}

int HidParseMouse(const UCHAR *Desc, ULONG Len, HID_MOUSE_LAYOUT *Out)
{
    MOUSE_CTX c;
    HP_REPORT reps[MAX_IDS];
    int nreps;
    UCHAR ids;
    int r;

    RdcuClUtSet(&c, 0, sizeof(c));
    RdcuClUtSet(Out, 0, sizeof(*Out));
    c.Digi = (HID_MOUSE_LAYOUT *)RdcuClMemAlloc(sizeof(HID_MOUSE_LAYOUT) * HID_DIGI_SLOTS);
    if (c.Digi == NULL) {
        return RDCUCL_E_NOMEM;
    }
    if (HidWalk(Desc, Len, MouseItem, &c, reps, &nreps, &ids) != RDCUCL_OK) {
        RdcuClMemFree(c.Digi);
        return RDCUCL_E_PARAM;
    }
    if (Finish(&c.Mouse, reps, nreps, ids) == RDCUCL_OK) {
        c.Mouse.Tip.Valid = 0;
        /* relative motion, the wheel and the pan as signed counts whatever the Logical
           Minimum says, as WINUSB reads them (hid.c 420-423): a descriptor that gives
           0 to 255 for a relative field still moves left and up */
        if (c.Mouse.X.Relative) {
            c.Mouse.X.Signed = 1;
        }
        if (c.Mouse.Y.Relative) {
            c.Mouse.Y.Signed = 1;
        }
        c.Mouse.Wheel.Signed = 1;
        c.Mouse.Pan.Signed = 1;
        *Out = c.Mouse;
        Out->Screen = c.Screen;
        RdcuClMemFree(c.Digi);
        return RDCUCL_OK;
    }
    r = DigiPick(&c, 0, reps, nreps, ids, Out);
    if (r == RDCUCL_OK) {
        Out->Screen = c.Screen;
    }
    RdcuClMemFree(c.Digi);
    return r;
}

/* The second digitizer of an interface, when its first pointer is a digitizer too: a pen
   and a touch screen in reports of their own (record 0005, section 10.9; WINUSB 1.4-pre,
   nt/src/hidparse.c, lines 392-408). RDCUCL_OK when there is one; it is a digitizer, never a
   touch pad, and its report is not the first's */
int HidParseMouse2(const UCHAR *Desc, ULONG Len, const HID_MOUSE_LAYOUT *First, HID_MOUSE_LAYOUT *Out)
{
    MOUSE_CTX c;
    HP_REPORT reps[MAX_IDS];
    int nreps;
    UCHAR ids;
    int r = RDCUCL_OK;

    RdcuClUtSet(&c, 0, sizeof(c));
    RdcuClUtSet(Out, 0, sizeof(*Out));
    if (First == NULL || First->Kind != HID_PTR_DIGITIZER) {
        return RDCUCL_E_PARAM;
    }
    c.Digi = (HID_MOUSE_LAYOUT *)RdcuClMemAlloc(sizeof(HID_MOUSE_LAYOUT) * HID_DIGI_SLOTS);
    if (c.Digi == NULL) {
        return RDCUCL_E_NOMEM;
    }
    if (HidWalk(Desc, Len, MouseItem, &c, reps, &nreps, &ids) != RDCUCL_OK || !ids ||
        DigiPick(&c, 1, reps, nreps, ids, Out) != RDCUCL_OK || Out->Kind != HID_PTR_DIGITIZER ||
        Out->ReportId == First->ReportId) {
        RdcuClUtSet(Out, 0, sizeof(*Out));
        r = RDCUCL_E_PARAM;
    }
    RdcuClMemFree(c.Digi);
    return r;
}
/* The length in bytes of the input report that starts at Rep, by the descriptor, its ID
   byte included; 0 when its ID is not that of an input report (record 0010) */
ULONG HidMouseInBytes(const HID_MOUSE_LAYOUT *L, const UCHAR *Rep, ULONG Avail)
{
    ULONG i;

    if (Avail == 0) {
        return 0;
    }
    for (i = 0; i < L->NIn; i++) {
        if (!L->UsesIds || L->InId[i] == Rep[0]) {
            return ((ULONG)L->InBits[i] + 7) / 8 + (L->UsesIds ? 1 : 0);
        }
    }
    return 0;
}

static void HidNoItem(void *Ctx, const HP_ITEM *It)
{
    (void)Ctx;
    (void)It;
}

/* Every input report of the whole descriptor, whatever collection it is of, up to Max: its
   ID in Ids and its length in bits in Bits, *UsesIds whether the reports are numbered. The
   count, or -1 for a descriptor the walk refuses (record 0023, section 8: a report half's
   transfer split into its reports) */
int HidInputReports(const UCHAR *Desc, ULONG Len, UCHAR *UsesIds, UCHAR *Ids, USHORT *Bits, int Max)
{
    HP_REPORT reps[MAX_IDS];
    int nreps, i, n = 0;

    if (HidWalk(Desc, Len, HidNoItem, NULL, reps, &nreps, UsesIds) != RDCUCL_OK) {
        return -1;
    }
    for (i = 0; i < nreps && n < Max; i++) {
        if (reps[i].Bits[0] != 0) {
            Ids[n] = reps[i].Id;
            Bits[n] = reps[i].Bits[0];
            n++;
        }
    }
    return n;
}

/* the longest input report of the descriptor, in bytes with its ID byte */
ULONG HidMouseMaxInBytes(const HID_MOUSE_LAYOUT *L)
{
    ULONG i, n, max = 0;

    for (i = 0; i < L->NIn; i++) {
        n = ((ULONG)L->InBits[i] + 7) / 8 + (L->UsesIds ? 1 : 0);
        if (n > max) {
            max = n;
        }
    }
    return max;
}

/* The Device Mode feature report's length in bytes, its ID byte included; 0 when the
   layout has none or its data is longer than HID_DEVMODE_MAX bytes (record 0010) */
ULONG HidDevModeLength(const HID_MOUSE_LAYOUT *L)
{
    ULONG n;

    if (!L->DevModeValid) {
        return 0;
    }
    n = ((ULONG)L->DevModeBits + 7) / 8;
    if (n == 0 || n > HID_DEVMODE_MAX) {
        return 0;
    }
    return n + (L->UsesIds ? 1 : 0);
}

/* The Device Mode feature report read from the device made to ask for multi-input (2)
   when the field's range holds it, else single input (1), every other bit kept
   (record 0010, from usb-wdm-free's absptr, apcore.c 796-825); returns 1 when Buf
   (Len bytes, the ID first when the descriptor has IDs) was changed */
int HidDevModeApply(const HID_MOUSE_LAYOUT *L, UCHAR *Buf, ULONG Len)
{
    const HID_FIELD *f = &L->DevMode;
    ULONG o = L->UsesIds ? 1 : 0;
    ULONG v, i, b;

    if (!L->DevModeValid || f->Size == 0 || f->Size > 32 || Len < o) {
        return 0;
    }
    if (f->Min <= 2 && f->Max >= 2) {
        v = 2;
    } else if (f->Min <= 1 && f->Max >= 1) {
        v = 1;
    } else {
        return 0;
    }
    if ((ULONG)f->Offset + f->Size > (Len - o) * 8 || (o && Buf[0] != f->ReportId)) {
        return 0;
    }
    for (i = 0; i < f->Size; i++) {
        b = f->Offset + i;
        if (i < 2 && (v & (1UL << i))) {
            Buf[o + (b >> 3)] |= (UCHAR)(1 << (b & 7));
        } else {
            Buf[o + (b >> 3)] &= (UCHAR)~(1 << (b & 7));
        }
    }
    return 1;
}

/* ---- precision touch pad -------------------------------------------- */

static void PtpItem(void *Ctx, const HP_ITEM *It)
{
    HID_PTP_LAYOUT *l = (HID_PTP_LAYOUT *)Ctx;
    ULONG k;

    if (It->Main == 0xB && (It->Flags & 2) && !(It->Flags & 1)) {
        /* Input Mode (0x52) in the configuration collection */
        for (k = 0; k < It->Count; k++) {
            if (UsageAt(It, k) == 0x000D0052 && !l->ModeValid) {
                l->ModeValid = 1;
                l->ModeId = It->G->ReportId;
                l->ModeOff = (USHORT)(It->BitOff + k * It->Size);
                l->ModeSize = (UCHAR)It->Size;
            }
        }
        return;
    }
    if (It->Main != 8 || It->AppUsage != 0x000D0005 || (It->Flags & 1) || !(It->Flags & 2)) {
        return;
    }
    if (l->Valid && It->G->ReportId != l->ReportId) {
        return;                                     /* another report (diagnostics, ...) */
    }
    for (k = 0; k < It->Count; k++) {
        ULONG u = UsageAt(It, k);
        HID_FIELD *f = NULL;
        if (It->LogicalNo >= 1 && It->LogicalNo <= HID_PTP_FINGERS) {
            HID_PTP_FINGER *fg = &l->F[It->LogicalNo - 1];
            if (u == 0x000D0042) f = &fg->Tip;
            else if (u == 0x000D0047) f = &fg->Conf;
            else if (u == 0x000D0051) f = &fg->Id;
            else if (u == 0x00010030) f = &fg->X;
            else if (u == 0x00010031) f = &fg->Y;
            if (f != NULL && It->LogicalNo > l->NFingers) {
                l->NFingers = (UCHAR)It->LogicalNo;
            }
        }
        if (f == NULL && u == 0x000D0054) f = &l->Count;
        if (f == NULL && u == 0x00090001) f = &l->Button;
        if (f != NULL && !f->Valid) {
            SetField(f, It, k, 1);
            f->Relative = 0;
            if (!l->Valid) {
                l->Valid = 1;
                l->ReportId = It->G->ReportId;
            }
        }
    }
}

int HidParsePtp(const UCHAR *Desc, ULONG Len, HID_PTP_LAYOUT *Out)
{
    HP_REPORT reps[MAX_IDS];
    int nreps, i;
    UCHAR ids;

    RdcuClUtSet(Out, 0, sizeof(*Out));
    if (HidWalk(Desc, Len, PtpItem, Out, reps, &nreps, &ids) != RDCUCL_OK) {
        Out->Valid = 0;
        return RDCUCL_E_PARAM;
    }
    Out->UsesIds = ids;
    if (!Out->Valid || Out->NFingers == 0 || !Out->F[0].X.Valid || !Out->F[0].Y.Valid || !Out->F[0].Tip.Valid) {
        Out->Valid = 0;
        return RDCUCL_E_PARAM;
    }
    for (i = 0; i < nreps; i++) {
        if (Out->ModeValid && reps[i].Id == Out->ModeId) {
            Out->ModeBits = reps[i].Bits[2];
        }
    }
    return RDCUCL_OK;
}

/* ---- keyboard ------------------------------------------------------- */

static void KbdItem(void *Ctx, const HP_ITEM *It)
{
    HID_KBD_LAYOUT *l = (HID_KBD_LAYOUT *)Ctx;
    ULONG k;

    if (It->AppUsage != 0x00010006 || (It->Flags & 1)) {
        return;
    }
    if (It->Main == 9) {
        /* LEDs: num, caps, scroll lock */
        for (k = 0; k < It->Count; k++) {
            ULONG u = UsageAt(It, k);
            if (u >= 0x00080001 && u <= 0x00080003 && It->Size == 1) {
                if (!l->LedValid) {
                    l->LedValid = 1;
                    l->LedId = It->G->ReportId;
                }
                if (It->G->ReportId == l->LedId) {
                    l->LedOff[u - 0x00080001] = (USHORT)(It->BitOff + k + 1);
                }
            }
        }
        return;
    }
    if (It->Main != 8) {
        return;
    }
    if (l->Found && It->G->ReportId != l->ReportId) {
        return;
    }
    if (It->Flags & 2) {
        /* variable: modifier bits or a key bitmap */
        for (k = 0; k < It->Count; k++) {
            ULONG u = UsageAt(It, k);
            if (It->Size != 1 || (u >> 16) != 0x07) {
                continue;
            }
            u &= 0xFFFF;
            if (u >= 0xE0 && u <= 0xE7) {
                l->ModOff[u - 0xE0] = (USHORT)(It->BitOff + k + 1);
            } else if (u < 0xE0 && !l->Bmp) {
                l->Bmp = 1;
                l->BmpOff = (USHORT)(It->BitOff + k);
                l->BmpMin = (UCHAR)u;
                l->BmpCount = (UCHAR)((It->Count - k) > 0xE0 - u ? 0xE0 - u : It->Count - k);
                break;
            } else {
                continue;
            }
            l->Found = 1;
            l->ReportId = It->G->ReportId;
        }
        if (l->Bmp && !l->Found) {
            l->Found = 1;
            l->ReportId = It->G->ReportId;
        }
        return;
    }
    /* array of key codes */
    if (!l->Arr && It->Size >= 8 && It->Size <= 16 &&
        (It->HasRange ? (It->UMin >> 16) == 0x07 : (It->NUsages && (It->Usages[0] >> 16) == 0x07) ||
         (It->NUsages == 0 && It->G->UsagePage == 0x07))) {
        l->Arr = 1;
        l->ArrOff = (USHORT)It->BitOff;
        l->ArrSize = (UCHAR)It->Size;
        l->ArrCount = (UCHAR)(It->Count > 16 ? 16 : It->Count);
        l->ArrMin = It->HasRange ? (UCHAR)(It->UMin & 0xFF) : 0;
        l->ArrLogMin = It->G->LogMin;
        l->Found = 1;
        l->ReportId = It->G->ReportId;
    }
}

int HidParseKeyboard(const UCHAR *Desc, ULONG Len, HID_KBD_LAYOUT *Out)
{
    HP_REPORT reps[MAX_IDS];
    int nreps, i;
    UCHAR ids;

    RdcuClUtSet(Out, 0, sizeof(*Out));
    if (HidWalk(Desc, Len, KbdItem, Out, reps, &nreps, &ids) != RDCUCL_OK) {
        return RDCUCL_E_PARAM;
    }
    if (!Out->Found || (!Out->Arr && !Out->Bmp)) {
        return RDCUCL_E_PARAM;
    }
    Out->UsesIds = ids;
    for (i = 0; i < nreps; i++) {
        if (reps[i].Id == Out->ReportId) {
            Out->ReportBits = reps[i].Bits[0];
        }
        if (Out->LedValid && reps[i].Id == Out->LedId) {
            Out->LedBits = reps[i].Bits[1];
        }
    }
    return RDCUCL_OK;
}

static ULONG GetBits(const UCHAR *Rep, ULONG Len, ULONG Bit, ULONG Size)
{
    ULONG v = 0, i;

    if (Bit + Size > Len * 8) {
        return 0;
    }
    for (i = 0; i < Size; i++) {
        ULONG b = Bit + i;
        if (Rep[b >> 3] & (1 << (b & 7))) {
            v |= 1UL << i;
        }
    }
    return v;
}

BOOLEAN HidKbdToBoot(const HID_KBD_LAYOUT *L, const UCHAR *Rep, ULONG Len, UCHAR *Boot)
{
    ULONG i, n = 2;

    if (L->UsesIds) {
        if (Len < 1 || Rep[0] != L->ReportId) {
            return FALSE;
        }
        Rep++;
        Len--;
    }
    RdcuClUtSet(Boot, 0, 8);
    for (i = 0; i < 8; i++) {
        if (L->ModOff[i] && GetBits(Rep, Len, L->ModOff[i] - 1, 1)) {
            Boot[0] |= (UCHAR)(1 << i);
        }
    }
    if (L->Arr) {
        for (i = 0; i < L->ArrCount; i++) {
            LONG v = (LONG)GetBits(Rep, Len, L->ArrOff + i * L->ArrSize, L->ArrSize);
            ULONG u = (ULONG)(v - L->ArrLogMin) + L->ArrMin;
            if (v == 0 && L->ArrLogMin == 0 && L->ArrMin == 0) {
                continue;
            }
            if (u == 0 || u >= 0xE0) {
                if (u >= 0xE0 && u <= 0xE7) {
                    Boot[0] |= (UCHAR)(1 << (u - 0xE0));
                }
                continue;
            }
            if (u == 1) {                           /* roll over: hand it on */
                RdcuClUtSet(Boot + 2, 1, 6);
                return TRUE;
            }
            if (n < 8) {
                Boot[n++] = (UCHAR)u;
            }
        }
    }
    if (L->Bmp) {
        for (i = 0; i < L->BmpCount; i++) {
            if (GetBits(Rep, Len, L->BmpOff + i, 1)) {
                ULONG u = L->BmpMin + i;
                if (u < 4) {
                    continue;
                }
                if (n < 8) {
                    Boot[n++] = (UCHAR)u;
                } else {
                    RdcuClUtSet(Boot + 2, 1, 6);
                    return TRUE;
                }
            }
        }
    }
    return TRUE;
}

/* builds the LED output report (report id byte first when the device uses
   ids); returns its length */
ULONG HidKbdLedReport(const HID_KBD_LAYOUT *L, UCHAR HidLeds, UCHAR *Out, ULONG Max)
{
    ULONG bytes, i, o = 0;

    if (!L->LedValid) {
        return 0;
    }
    bytes = (L->LedBits + 7) / 8;
    if (L->UsesIds) {
        o = 1;
    }
    if (bytes + o > Max || bytes == 0) {
        return 0;
    }
    RdcuClUtSet(Out, 0, bytes + o);
    if (o) {
        Out[0] = L->LedId;
    }
    for (i = 0; i < 3; i++) {
        if (L->LedOff[i] && (HidLeds & (1 << i))) {
            ULONG b = L->LedOff[i] - 1;
            if ((b >> 3) < bytes) {
                Out[o + (b >> 3)] |= (UCHAR)(1 << (b & 7));
            }
        }
    }
    return bytes + o;
}

LONG HidGetField(const UCHAR *Report, ULONG Len, const HID_FIELD *F, ULONG Index)
{
    ULONG bit = F->Offset + Index * F->Size;
    ULONG v;

    if (!F->Valid || F->Size == 0 || bit + F->Size > Len * 8) {
        return 0;
    }
    v = GetBits(Report, Len, bit, F->Size);
    if (F->Signed && F->Size < 32 && (v & (1UL << (F->Size - 1)))) {
        v |= ~0UL << F->Size;
    }
    return (LONG)v;
}
