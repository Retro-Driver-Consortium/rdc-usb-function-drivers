/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * rdcusrcp.c - the Silicon Labs CP210x module of the serial core (rdcusrmd.h;
 * design record 0013, section 3).
 *
 * From usb-wdm-free's src/serial/usbcom (commit 8f8ad83) by the range map
 * scripts/arrival-serial/serial-ranges.json; section numbers of "the design"
 * are those of usb-wdm-free's docs/design/serial.md.
 *
 * The facts (ids, request codes, register values and masks, bit positions,
 * rate encodings and limits) are those the design lists from Linux 6.12's
 * drivers/usb/serial; from its GPL-2.0-only files only facts are taken.
 * The AN205 rate table is as Linux has it.
 *
 * Copyright (C) 2026 Yeo Kheng Meng
 */
#include "rdcusrmd.h"

static const AC_ID g_Ids[] = {
    { 0x10C4, 0xEA60, AC_FAM_CP210X },   /* CP2101 to CP2104, CP2102N (INF) */
    { 0x10C4, 0xEA70, AC_FAM_CP210X },   /* CP2105 (INF) */
    { 0x10C4, 0xEA71, AC_FAM_CP210X },   /* CP2108 (INF) */
    { 0x10C4, 0xEA61, AC_FAM_CP210X },    /* CP210x (INF) */
    { 0x10C4, 0xEA63, AC_FAM_CP210X },    /* CP210x (INF) */
    { 0x10C4, 0xEA7A, AC_FAM_CP210X },    /* CP210x (INF) */
    { 0x10C4, 0xEA7B, AC_FAM_CP210X },    /* CP210x (INF) */
    { 0x10C4, 0xEA80, AC_FAM_CP210X },    /* CP210x (INF) */
    { 0x10C4, 0x80A9, AC_FAM_CP210X },    /* CP210x (INF) */
    { 0, 0, 0 }
};

/* CP210x limits by part (Linux cp210x_init_max_speed). */
static void CpLimits(AC_CHIP *c)
{
    AC_U32 lo = 300, hi = 2000000, bits = DB_5_TO_8, par = PAR_ALL, stops = SB_1 | SB_2, max56 = 0;

    c->Flags &= (AC_U8)~AC_CF_ACTUAL;
    switch (c->Part) {
    case AC_CP_2101:
        hi = 921600; bits = DB(8); par = 0x07; stops = SB_1;   /* Linux cp210x_set_termios */
        break;
    case AC_CP_2102: case AC_CP_2103:
        hi = 1000000;
        break;
    case AC_CP_2104:
        c->Flags |= AC_CF_ACTUAL;
        break;
    case AC_CP_2105:
        if (c->Iface == 0) {
            c->Flags |= AC_CF_ACTUAL;
            max56 = 921600;                     /* CP2105 data sheet, Table 10 */
        } else {
            lo = 2400; hi = 921600;             /* the SCI: 8 bits, 1 stop, N/O/E */
            bits = DB(8); par = 0x07; stops = SB_1;
        }
        break;
    case AC_CP_2102N_28: case AC_CP_2102N_24: case AC_CP_2102N_20:
        c->Flags |= AC_CF_ACTUAL;
        hi = 3000000;
        break;
    default:                                    /* CP2108, unknown */
        break;
    }
    Limits(&c->Limits, lo, hi, bits, stops, par);
    c->Limits.Max56Baud = max56;
}

static void CpSetup(AC_CHIP *c)
{
    CpLimits(c);
}

/* The CP2102N: its flow control is not used (Linux disables it on early
   firmware, which reads the flow block wrongly; the firmware is not read here). */
static int CpNoFlow(const AC_CHIP *c)
{
    return c->Part == AC_CP_2102N_28 || c->Part == AC_CP_2102N_24 || c->Part == AC_CP_2102N_20;
}

static AC_U32 CpFlowCaps(const AC_CHIP *c)
{
    return UCIF_CAP_FLOW | UCIF_CAP_CTSNOW | (CpNoFlow(c) ? 0 : UCIF_CAP_CTSFLOW);
}

static int CpBreak(const AC_CHIP *c)
{
    /* The CP2105's second interface has no break (Linux cp210x_break_ctl). */
    return !(c->Part == AC_CP_2105 && c->Iface == 1);
}

/* AN205 Table 1 as Linux has it: the rate a CP2102/3 runs for requests up
   to `High`. */
static const AC_U32 g_An205[][2] = {
    { 300, 300 }, { 600, 600 }, { 1200, 1200 }, { 1800, 1800 }, { 2400, 2400 },
    { 4000, 4000 }, { 4800, 4803 }, { 7200, 7207 }, { 9600, 9612 },
    { 14400, 14428 }, { 16000, 16062 }, { 19200, 19250 }, { 28800, 28912 },
    { 38400, 38601 }, { 51200, 51558 }, { 56000, 56280 }, { 57600, 58053 },
    { 64000, 64111 }, { 76800, 77608 }, { 115200, 117028 }, { 128000, 129347 },
    { 153600, 156868 }, { 230400, 237832 }, { 250000, 254234 },
    { 256000, 273066 }, { 460800, 491520 }, { 500000, 567138 },
    { 576000, 670254 }, { 921600, 0xFFFFFFFFUL }
};

static AC_U32 CpRate(const AC_CHIP *c, AC_U32 rate)
{
    if (c->Flags & AC_CF_ACTUAL) {
        AC_U32 prescale = rate <= 365 ? 4 : 1;
        AC_U32 div = (48000000UL + prescale * rate) / (2 * prescale * rate);
        if (div == 0) div = 1;
        rate = 48000000UL / (2 * prescale * div);
    } else if (rate < 1000000) {
        AC_U32 i;
        for (i = 0; i < sizeof(g_An205) / sizeof(g_An205[0]); i++)
            if (rate <= g_An205[i][1])
                break;
        rate = g_An205[i][0];
    }
    return rate;
}

/* CP210x SET_FLOW from the block GET_FLOW read (ulControlHandshake,
   ulFlowReplace; Linux cp210x_set_flow_control and _tiocmset_port). */
static int CpSetFlow(AC_CHIP *c, AC_SETUP *s, const AC_U8 *in, int lines)
{
    AC_U32 hs = Le32(in), repl = Le32(in + 4), i;

    Send(s, T_VENDOR_IF_OUT, 0x13, 0, c->Iface, 16);
    for (i = 0; i < 16; i++)
        s->Data[i] = in[i];
    hs &= ~0x03UL;                                      /* DTR mode */
    if (c->Flags & AC_CF_DTR) hs |= 0x01;               /* active */
    repl &= ~0xC0UL;                                    /* RTS mode */
    if (!lines) {
        hs &= ~(0x10UL | 0x20UL | 0x40UL);              /* DSR, DCD handshake; DSR sensitivity */
        /* Auto transmit/receive (XON/XOFF is the VxD's), error character,
           null stripping, break character: none in the chip. */
        repl &= ~0x1FUL;
        if (c->Flags & AC_CF_CTSFLOW) hs |= 0x08; else hs &= ~0x08UL;   /* CTS handshake */
    }
    if (c->Flags & AC_CF_RTS)
        repl |= (c->Flags & AC_CF_RTSFLOW) ? 0x80UL : 0x40UL;    /* flow control or active */
    Put32(s->Data, hs);
    Put32(s->Data + 4, repl);
    return AC_STEP_SEND;
}

static int StepCp(AC_CHIP *c, AC_U32 op, AC_U32 value, const AC_U8 *data, AC_U32 *step, int ok,
                  const AC_U8 *in, AC_U32 inLen, AC_SETUP *s, AC_U16 *state)
{
    AC_LC lc;
    AC_U16 st;

    switch (op) {
    case AC_OP_INIT:
        if (*step == 0)
            return Send(s, T_VENDOR_DEV_IN, 0xFF, 0x370B, c->Iface, 1);    /* GET_PARTNUM */
        if (*step == 1) {
            c->Part = (AC_U8)(ok && inLen >= 1 ? in[0] : 0);
            CpLimits(c);
        }
        return AC_STEP_DONE;
    case AC_OP_OPEN:
        if (*step > 0) return AC_STEP_DONE;
        c->Flags &= (AC_U8)~AC_CF_STATE;
        return Send(s, T_VENDOR_IF_OUT, 0x00, 1, c->Iface, 0);              /* IFC_ENABLE */
    case UCOP_LINE_CODING:
        Lc(data, &lc);
        if (*step == 0) {
            Send(s, T_VENDOR_IF_OUT, 0x1E, 0, c->Iface, 4);                 /* SET_BAUDRATE */
            Put32(s->Data, AcChipRate(c, lc.Rate));
            return AC_STEP_SEND;
        }
        if (*step == 1)
            return Send(s, T_VENDOR_IF_OUT, 0x03,                           /* SET_LINE_CTL */
                        (AC_U16)(((AC_U16)lc.Bits << 8) | ((AC_U16)(lc.Parity <= 4 ? lc.Parity : 0) << 4) |
                                 (lc.Stop == 2 ? 2 : lc.Stop == 1 ? 1 : 0)), c->Iface, 0);
        return AC_STEP_DONE;
    case UCOP_CONTROL:
        if (*step == 0) {
            SetLines(c, value);
            if (!(c->Flags & AC_CF_RTSFLOW) || CpNoFlow(c))
                return Send(s, T_VENDOR_IF_OUT, 0x07, (AC_U16)(0x0300 | LineBits(c)), c->Iface, 0);
            return Send(s, T_VENDOR_IF_IN, 0x14, 0, c->Iface, 16);          /* GET_FLOW */
        }
        if (*step == 1 && (c->Flags & AC_CF_RTSFLOW) && !CpNoFlow(c)) {
            if (ok && inLen >= 16)
                return CpSetFlow(c, s, in, 1);
            return Send(s, T_VENDOR_IF_OUT, 0x07, (AC_U16)(0x0300 | LineBits(c)), c->Iface, 0);
        }
        return AC_STEP_DONE;
    case UCOP_FLOW:
        if (*step == 0) {
            SetFlow(c, value);
            if (CpNoFlow(c))
                return AC_STEP_DONE;
            return Send(s, T_VENDOR_IF_IN, 0x14, 0, c->Iface, 16);
        }
        if (*step == 1 && ok && inLen >= 16)
            return CpSetFlow(c, s, in, 0);
        return AC_STEP_DONE;
    case UCOP_BREAK:
        if (*step > 0) return AC_STEP_DONE;
        return Send(s, T_VENDOR_IF_OUT, 0x05, (AC_U16)(value ? 1 : 0), c->Iface, 0);
    case AC_OP_CLOSE:
        /* DTR and RTS inactive and no handshake, through the flow block
           (SET_MHS cannot move an RTS in flow mode), then purge, disable. */
        if (*step == 0) {
            SetLines(c, 0);
            c->Flags &= (AC_U8)~(AC_CF_CTSFLOW | AC_CF_RTSFLOW);
            if (CpNoFlow(c)) {
                *step = 1;
                return Send(s, T_VENDOR_IF_OUT, 0x07, 0x0300, c->Iface, 0);
            }
            return Send(s, T_VENDOR_IF_IN, 0x14, 0, c->Iface, 16);          /* GET_FLOW */
        }
        if (*step == 1) {
            if (ok && inLen >= 16)
                return CpSetFlow(c, s, in, 0);
            return Send(s, T_VENDOR_IF_OUT, 0x07, 0x0300, c->Iface, 0);
        }
        if (*step <= 2) {
            *step = 2;
            return Send(s, T_VENDOR_IF_OUT, 0x12, 0x000F, c->Iface, 0);   /* PURGE */
        }
        if (*step == 3) return Send(s, T_VENDOR_IF_OUT, 0x00, 0, c->Iface, 0);
        return AC_STEP_DONE;
    case AC_OP_POLL:
        if (*step == 0)
            return Send(s, T_VENDOR_IF_IN, 0x08, 0, c->Iface, 1);            /* GET_MDMSTS */
        if (*step == 1) {
            c->Tries = 0;
            if (ok && inLen >= 1) {
                AC_U8 b = in[0];
                st = (AC_U16)(((b & 0x80) ? AC_SS_DCD : 0) | ((b & 0x20) ? AC_SS_DSR : 0) |
                              ((b & 0x40) ? AC_SS_RING : 0) | ((b & 0x10) ? 0 : AC_SS_NOCTS));
                c->Tries = (AC_U8)(!(c->Flags & AC_CF_STATE) || st != c->LastState);
                c->Flags |= AC_CF_STATE;
                c->LastState = st;
            }
            return Send(s, T_VENDOR_IF_IN, 0x10, 0, c->Iface, 19);        /* GET_COMM_STATUS */
        }
        if (*step == 2) {
            /* ulErrors is the first LE32 of the packed communication status. */
            AC_U32 errors = ok && inLen >= 4 ? Le32(in) : 0;
            st = (AC_U16)(((errors & 0x01) ? AC_SS_BREAK : 0) |
                          ((errors & 0x02) ? AC_SS_FRAMING : 0) |
                          ((errors & 0x0C) ? AC_SS_OVERRUN : 0) |
                          ((errors & 0x10) ? AC_SS_PARITY : 0));
            if (st || c->Tries) {
                *state = (AC_U16)(st | ((c->Flags & AC_CF_STATE) ? c->LastState : AC_SS_NOCTS));
                return AC_STEP_DONE | AC_STEP_STATE;
            }
        }
        return AC_STEP_DONE;
    default:
        return AC_STEP_DONE;
    }
}

const RDCUSR_MODULE RdcuSrCp210x = {
    AC_FAM_CP210X, 0, 1, 0, g_Ids,
    CpSetup, StepCp, 0, 0, 0, CpFlowCaps, 0, CpBreak, CpRate
};
