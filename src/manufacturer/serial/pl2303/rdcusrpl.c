/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * rdcusrpl.c - the Prolific PL2303 module of the serial core (rdcusrmd.h;
 * design record 0013, section 3).
 *
 * From usb-wdm-free's src/serial/usbcom (commit 8f8ad83) by the range map
 * scripts/arrival-serial/serial-ranges.json; section numbers of "the design"
 * are those of usb-wdm-free's docs/design/serial.md.
 *
 * The facts (ids, request codes, register values and masks, bit positions,
 * rate encodings and limits) are those the design lists from Linux 6.12's
 * drivers/usb/serial; from its GPL-2.0-only files only facts are taken.
 *
 * Copyright (C) 2026 Yeo Kheng Meng
 */
#include "rdcusrmd.h"

static const AC_ID g_Ids[] = {
    { 0x067B, 0x2303, AC_FAM_PL2303 },   /* H, HX, HXD, TA (INF) */
    { 0x067B, 0x2304, AC_FAM_PL2303 },   /* TB (INF) */
    { 0x067B, 0x23A3, AC_FAM_PL2303 },   /* GC (INF) */
    { 0x067B, 0x23B3, AC_FAM_PL2303 },   /* GB (INF) */
    { 0x067B, 0x23C3, AC_FAM_PL2303 },   /* GT (INF) */
    { 0x067B, 0x23D3, AC_FAM_PL2303 },   /* GL (INF) */
    { 0x067B, 0x23E3, AC_FAM_PL2303 },   /* GE (INF) */
    { 0x067B, 0x23F3, AC_FAM_PL2303 },   /* GS (INF) */
    { 0x067B, 0xAAA0, AC_FAM_PL2303 },    /* ALDIGA (INF) */
    { 0x0557, 0x2008, AC_FAM_PL2303 },    /* ATEN UC232A (INF) */
    { 0x04BB, 0x0A03, AC_FAM_PL2303 },    /* IO-DATA USB-RSAQ2 (INF) */
    { 0x0731, 0x0528, AC_FAM_PL2303 },    /* Susteen DCU-11 (INF) */
    { 0x05AD, 0x0FBA, AC_FAM_PL2303 },    /* Y.C. Cable (INF) */
    { 0, 0, 0 }
};

static void PlLimits(AC_CHIP *c)
{
    AC_U32 hi = 12000000;
    if (c->Part == AC_PL_H) hi = 1228800;
    else if (c->Part == AC_PL_HX || c->Part == AC_PL_TA) hi = 6000000;
    Limits(&c->Limits, 75, hi, DB_5_TO_8, SB_1 | SB_15 | SB_2, PAR_ALL);
}

/* PL2303 part from the descriptor (Linux pl2303_detect_type). */
static AC_U8 PlPart(const AC_CHIP *c)
{
    if (c->DevClass == 0x02 || c->MaxPacket0 != 0x40)
        return AC_PL_H;
    if (c->BcdUsb == 0x0101 || c->BcdUsb == 0x0110)
        return (AC_U8)(c->BcdDevice == 0x0400 ? AC_PL_HXD : AC_PL_HX);
    if (c->BcdUsb == 0x0200) {
        switch (c->BcdDevice) {
        case 0x0300: case 0x0500:
            return AC_PL_PROBE;
        case 0x0100: case 0x0105: case 0x0305: case 0x0400: case 0x0405:
        case 0x0505: case 0x0600: case 0x0605: case 0x0700: case 0x0705:
        case 0x0905: case 0x1005:
            return AC_PL_G;
        default:
            return AC_PL_PROBE;
        }
    }
    return AC_PL_HX;
}

static void PlSetup(AC_CHIP *c)
{
    c->Part = PlPart(c);
    PlLimits(c);
}

static AC_U32 PlFlowCaps(const AC_CHIP *c)
{
    (void)c;
    return UCIF_CAP_FLOW | UCIF_CAP_PAIRFLOW;
}

static int PlResetsPipes(const AC_CHIP *c)
{
    return c->Part == AC_PL_H;    /* Linux pl2303_open */
}

/* The rates the PL2303 takes as they are (Linux's direct list). */
static const AC_U32 g_PlDirect[] = {
    75, 150, 300, 600, 1200, 1800, 2400, 3600, 4800, 7200, 9600, 14400, 19200,
    28800, 38400, 57600, 115200, 230400, 460800, 614400, 921600, 1228800,
    2457600, 3000000, 6000000
};

/*
 * The PL2303 rate field. A rate the part takes as it is (the G series:
 * every rate; the others: the list above) is sent as a 32-bit number.
 * Otherwise byte 3 is 0x80 and the field holds m and e of
 * rate = 384 MHz / (m * 4^e), m below 512 in bits 0-8 and e (0 to 7) in
 * bits 9-11; on the TA and TB rate = 384 MHz / (m * 2^e), m below 2048 in
 * bits 0-10 and e (0 to 15) split over bits 13-15 and 16 (design 6.3).
 */
void AcPl2303Rate(const AC_CHIP *c, AC_U32 rate, AC_U8 out[4])
{
    int alt = c->Part == AC_PL_TA || c->Part == AC_PL_TB;
    AC_U32 i, q, m, e, top = alt ? 2048 : 512, emax = alt ? 15 : 7, bits = alt ? 1 : 2;

    rate = AcChipRate(c, rate);
    for (i = 0; i < sizeof(g_PlDirect) / sizeof(g_PlDirect[0]); i++)
        if (g_PlDirect[i] == rate)
            break;
    if (c->Part == AC_PL_G || i < sizeof(g_PlDirect) / sizeof(g_PlDirect[0])) {
        Put32(out, rate);
        return;
    }
    q = 384000000UL / rate;                       /* m * 4^e (or 2^e), rounded down */
    for (e = 0; e < emax && (q >> (bits * e)) >= top; e++)
        ;
    m = q >> (bits * e);
    if (m >= top) m = top - 1;
    if (m == 0) m = 1;
    out[0] = (AC_U8)m;
    out[3] = 0x80;
    if (alt) {
        out[1] = (AC_U8)((m >> 8) | ((e >> 1) << 5));
        out[2] = (AC_U8)(e & 1);
    } else {
        out[1] = (AC_U8)((m >> 8) | (e << 1));
        out[2] = 0;
    }
}

/* The PL2303 register sequence of the non-G parts' start (reads, writes). */
static const AC_U16 g_PlInit[11][2] = {
    { 0x8484, 0xFFFF }, { 0x0404, 0 }, { 0x8484, 0xFFFF }, { 0x8383, 0xFFFF },
    { 0x8484, 0xFFFF }, { 0x0404, 1 }, { 0x8484, 0xFFFF }, { 0x8383, 0xFFFF },
    { 0x0000, 1 }, { 0x0001, 0 }, { 0x0002, 0x44 }
};

static int PlRead(AC_CHIP *c, AC_SETUP *s, AC_U16 reg)
{
    return Send(s, T_VENDOR_DEV_IN, (AC_U8)(c->Part == AC_PL_G ? 0x81 : 0x01), reg, 0, 1);
}

static int PlWrite(AC_CHIP *c, AC_SETUP *s, AC_U16 reg, AC_U16 val)
{
    return Send(s, T_VENDOR_DEV_OUT, (AC_U8)(c->Part == AC_PL_G ? 0x80 : 0x01), reg, val, 0);
}

static int StepPl(AC_CHIP *c, AC_U32 op, AC_U32 value, const AC_U8 *data, AC_U32 *step, int ok,
                  const AC_U8 *in, AC_U32 inLen, AC_SETUP *s)
{
    AC_LC lc;
    AC_U32 i;

    switch (op) {
    case AC_OP_INIT:
        if (*step == 0) {
            if (c->Part == AC_PL_PROBE)
                return PlRead(c, s, 0x8080);      /* Earlier parts answer it, the G series does not. */
            *step = 1;
        } else if (*step == 1 && c->Part == AC_PL_PROBE) {
            /* G does not answer 0x8080, so a failed probe selects its
               request set and skips the legacy initialization. */
            if (!ok || inLen < 1)
                c->Part = AC_PL_G;
            else if (c->BcdDevice == 0x0300)
                c->Part = AC_PL_TA;
            else if (c->BcdDevice == 0x0500)
                c->Part = AC_PL_TB;
            else
                c->Part = AC_PL_HX;
            PlLimits(c);
        }
        if (c->Part == AC_PL_G || *step > 11)
            return AC_STEP_DONE;
        i = *step - 1;
        if (g_PlInit[i][1] == 0xFFFF)
            return PlRead(c, s, g_PlInit[i][0]);
        return PlWrite(c, s, g_PlInit[i][0],
                       (AC_U16)(i == 10 && c->Part == AC_PL_H ? 0x24 : g_PlInit[i][1]));
    case UCOP_LINE_CODING:
        /* The class requests go to wIndex 0 (Linux), whichever interface
           holds the bulk endpoints. */
        if (*step == 1 && ok) {
            for (i = 0; i < 7; i++)
                c->PlLine[i] = c->PlNext[i];
            c->Flags |= AC_CF_PLLINE;
        }
        if (*step > 0) return AC_STEP_DONE;
        Lc(data, &lc);
        Send(s, T_CLASS_IF_OUT, 0x20, 0, 0, 7);
        AcPl2303Rate(c, lc.Rate, s->Data);
        s->Data[4] = lc.Stop;
        s->Data[5] = lc.Parity;
        s->Data[6] = lc.Bits;
        /* Not again when nothing changes: the part is known to lose bytes
           on a rewrite of the same settings (Linux pl2303_set_termios). */
        for (i = 0; i < 7 && (c->Flags & AC_CF_PLLINE) && s->Data[i] == c->PlLine[i]; i++)
            ;
        if (i == 7)
            return AC_STEP_DONE;
        for (i = 0; i < 7; i++)
            c->PlNext[i] = s->Data[i];
        return AC_STEP_SEND;
    case UCOP_CONTROL:
        if (*step > 0) return AC_STEP_DONE;
        SetLines(c, value);
        return Send(s, T_CLASS_IF_OUT, 0x22, LineBits(c), 0, 0);
    case UCOP_BREAK:
        if (*step > 0) return AC_STEP_DONE;
        return Send(s, T_CLASS_IF_OUT, 0x23, (AC_U16)(value ? 0xFFFF : 0), 0, 0);
    case UCOP_FLOW:
        /* One mode for both directions: on only when both are asked for. */
        if (*step == 0) {
            SetFlow(c, value);
            return PlRead(c, s, (AC_U16)(c->Part == AC_PL_G ? 0x0A : 0x80));
        }
        if (*step == 1 && ok && inLen >= 1) {
            AC_U8 mask, on, off, v = in[0];
            if (c->Part == AC_PL_G) { mask = 0x1C; on = 0x18; off = 0x1C; }
            else { mask = 0xF0; on = (AC_U8)(c->Part == AC_PL_H ? 0x40 : 0x60); off = 0; }
            v = (AC_U8)((v & ~mask) | ((BothFlow(c) ? on : off) & mask));
            return PlWrite(c, s, (AC_U16)(c->Part == AC_PL_G ? 0x0A : 0), v);
        }
        if (*step == 1) {
            *step = 2;                      /* the fallback already writes the lines */
            return Send(s, T_CLASS_IF_OUT, 0x22, LineBits(c), 0, 0);
        }
        if (*step == 2 && !BothFlow(c))
            return Send(s, T_CLASS_IF_OUT, 0x22, LineBits(c), 0, 0);
        return AC_STEP_DONE;
    case AC_OP_OPEN:
        c->Flags &= (AC_U8)~AC_CF_PLLINE;           /* each open sets the line afresh */
        if (c->Part == AC_PL_H)
            return AC_STEP_DONE;
        if (c->Part == AC_PL_G)
            return *step == 0 ? PlWrite(c, s, 0x07, 0x03) : AC_STEP_DONE;
        if (*step == 0) return PlWrite(c, s, 0x08, 0);
        if (*step == 1) return PlWrite(c, s, 0x09, 0);
        return AC_STEP_DONE;
    case AC_OP_CLOSE:
        if (*step == 0) return Send(s, T_CLASS_IF_OUT, 0x23, 0, 0, 0);
        if (*step == 1) {
            SetLines(c, 0);
            return Send(s, T_CLASS_IF_OUT, 0x22, 0, 0, 0);
        }
        return AC_STEP_DONE;
    default:
        return AC_STEP_DONE;
    }
}

static int PlStep(AC_CHIP *c, AC_U32 op, AC_U32 value, const AC_U8 *data, AC_U32 *step, int ok,
                  const AC_U8 *in, AC_U32 inLen, AC_SETUP *s, AC_U16 *state)
{
    (void)state;
    return StepPl(c, op, value, data, step, ok, in, inLen, s);
}

static int PlNotify(AC_CHIP *c, const AC_U8 *buf, AC_U32 len, AC_U32 *off, AC_U16 *state)
{
    AC_U8 b;
    (void)c;
    if (*off != 0 || len < 9)
        return 0;
    *off = len;
    b = buf[8];
    *state = (AC_U16)((b & 0x7F) | ((b & 0x80) ? 0 : AC_SS_NOCTS));
    return 1;
}

const RDCUSR_MODULE RdcuSrPl2303 = {
    AC_FAM_PL2303, 1, 0, 0, g_Ids,
    PlSetup, PlStep, 0, 0, PlNotify, PlFlowCaps, PlResetsPipes, 0, 0, 0, 0
};
