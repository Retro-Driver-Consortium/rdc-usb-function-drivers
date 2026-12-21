/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * rdcusrft.c - the FTDI module of the serial core (rdcusrmd.h; design record
 * 0013, section 3).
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
    { 0x0403, 0x6001, AC_FAM_FTDI },     /* FT232AM/BM/R (INF) */
    { 0x0403, 0x6010, AC_FAM_FTDI },     /* FT2232C/D/H (INF) */
    { 0x0403, 0x6011, AC_FAM_FTDI },     /* FT4232H (INF) */
    { 0x0403, 0x6014, AC_FAM_FTDI },     /* FT232H (INF) */
    { 0x0403, 0x6015, AC_FAM_FTDI },     /* FT-X (INF) */
    { 0x0403, 0x6006, AC_FAM_FTDI },      /* 8U232AM alternate id (INF) */
    { 0x0403, 0x6040, AC_FAM_FTDI },      /* FT2233HP (INF) */
    { 0x0403, 0x6041, AC_FAM_FTDI },      /* FT4233HP (INF) */
    { 0x0403, 0x6042, AC_FAM_FTDI },      /* FT2232HP (INF) */
    { 0x0403, 0x6043, AC_FAM_FTDI },      /* FT4232HP (INF) */
    { 0x0403, 0x6044, AC_FAM_FTDI },      /* FT233HP (INF) */
    { 0x0403, 0x6045, AC_FAM_FTDI },      /* FT232HP (INF) */
    { 0x0403, 0x6048, AC_FAM_FTDI },      /* FT4232HA (INF) */
    { 0x0403, 0x8372, AC_FAM_FTDI },      /* FT8U100AX (INF) */
    { 0, 0, 0 }
};

static int FtHigh(const AC_CHIP *c)
{
    return c->Part == AC_FT_2232H || c->Part == AC_FT_4232H || c->Part == AC_FT_232H;
}

static AC_U8 FtPart(AC_U16 bcd)
{
    if (bcd < 0x0200)
        return AC_FT_SIO;
    switch (bcd) {
    case 0x0200: return AC_FT_AM;
    case 0x0400: return AC_FT_BM;
    case 0x0500: return AC_FT_2232C;
    case 0x0600: return AC_FT_R;
    case 0x0700: return AC_FT_2232H;
    case 0x0800: return AC_FT_4232H;
    case 0x0900: return AC_FT_232H;
    case 0x1000: return AC_FT_X;
    /* The HP and HA revisions use the same divisor and channel encoding
       as the H parts. */
    case 0x2800: case 0x2900: case 0x3000:
    case 0x3100: case 0x3200: case 0x3300: case 0x3600:
        return AC_FT_4232H;
    default:     return 0;
    }
}

static void FtSetup(AC_CHIP *c)
{
    c->Part = FtPart(c->BcdDevice);
    if (c->Part == 0)
        c->Part = AC_FT_BM;                 /* Unknown clock: use the BM divisor. */
    c->Channel = (AC_U8)((c->Part == AC_FT_AM || c->Part == AC_FT_BM ||
                          c->Part == AC_FT_R || c->Part == AC_FT_SIO)
                 ? 0 : 1 + c->Iface);
    Limits(&c->Limits, c->Part == AC_FT_SIO ? 300 : 184,
           c->Part == AC_FT_SIO ? 115200UL : FtHigh(c) ? 12000000UL : 3000000UL,
           DB(7) | DB(8), SB_1 | SB_2, PAR_ALL);
}

static AC_U32 FtFlowCaps(const AC_CHIP *c)
{
    (void)c;
    return UCIF_CAP_FLOW | UCIF_CAP_CTSNOW | UCIF_CAP_PAIRFLOW;
}

AC_U32 AcFtdiDivisor(const AC_CHIP *c, AC_U32 rate)
{
    rate = AcChipRate(c, rate);
    if (c->Part == AC_FT_SIO) {
        /* SIO SET_BAUD_RATE takes a fixed code (serchip.h, ft_set_line). */
        static const AC_U32 rates[] = { 300, 600, 1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200 };
        AC_U32 code;
        for (code = 0; rates[code] < rate; code++)
            ;
        return code;
    }
    if (c->Part == AC_FT_AM)
        return AcFtdi232amDivisor(rate, 48000000UL);
    if (FtHigh(c) && rate >= 1200)
        return AcFtdi2232hDivisor(rate, 120000000UL);
    return AcFtdi232bmDivisor(rate, 48000000UL);
}

static int StepFtdi(AC_CHIP *c, AC_U32 op, AC_U32 value, const AC_U8 *data, AC_U32 step, int ok,
                    AC_U32 inLen, AC_SETUP *s)
{
    AC_U16 ch = c->Channel;
    AC_LC lc;
    AC_U32 div;

    switch (op) {
    case AC_OP_INIT:
        /* Only the configuration can distinguish channel A from channel
           zero on an unrecognised revision's first interface. */
        if (c->InterfaceCount > 1 && FtPart(c->BcdDevice) == 0)
            c->Channel = (AC_U8)(1 + c->Iface);
        /* An FT232BM without a serial number reports 0x0200, as the AM;
           its latency timer reads, the AM's does not (Linux). */
        if (c->Part != AC_FT_AM || c->SerialIndex != 0)
            return AC_STEP_DONE;
        if (step == 0)
            return Send(s, T_VENDOR_DEV_IN, 0x0A, 0, 0, 1);    /* GET_LATENCY_TIMER */
        if (ok && inLen >= 1) {
            c->Part = AC_FT_BM;
            c->Channel = 0;
        }
        return AC_STEP_DONE;
    case UCOP_LINE_CODING:
        Lc(data, &lc);
        if (step == 0) {
            c->FtData = (AC_U16)((lc.Bits == 7 ? 7 : 8) | ((AC_U16)(lc.Parity <= 4 ? lc.Parity : 0) << 8) |
                                 ((AC_U16)(lc.Stop == 2 ? 2 : 0) << 11));
            return Send(s, T_VENDOR_DEV_OUT, 4, (AC_U16)(c->FtData | ((c->Flags & AC_CF_BREAK) ? 0x4000 : 0)), ch, 0);
        }
        if (step == 1) {
            div = AcFtdiDivisor(c, lc.Rate);
            return Send(s, T_VENDOR_DEV_OUT, 3, (AC_U16)div,
                        (AC_U16)(ch ? (((div >> 16) & 0xFF) << 8) | ch : (div >> 16)), 0);
        }
        return AC_STEP_DONE;
    case UCOP_CONTROL:
        if (step > 0) return AC_STEP_DONE;
        SetLines(c, value);
        return Send(s, T_VENDOR_DEV_OUT, 1, (AC_U16)(0x0300 | LineBits(c)), ch, 0);
    case UCOP_BREAK:
        if (step > 0) return AC_STEP_DONE;
        if (value) c->Flags |= AC_CF_BREAK; else c->Flags &= (AC_U8)~AC_CF_BREAK;
        return Send(s, T_VENDOR_DEV_OUT, 4, (AC_U16)(c->FtData | (value ? 0x4000 : 0)), ch, 0);
    case UCOP_FLOW:
        /* One mode for both directions: on only when both are asked for.
           Off, the lines are written again: RTS writes made while the
           chip drove RTS itself were ignored (ftdi_sio.h). */
        if (step == 0) {
            SetFlow(c, value);
            return Send(s, T_VENDOR_DEV_OUT, 2, 0, (AC_U16)((BothFlow(c) ? 0x0100 : 0) | ch), 0);
        }
        if (step == 1 && !BothFlow(c))
            return Send(s, T_VENDOR_DEV_OUT, 1, (AC_U16)(0x0300 | LineBits(c)), ch, 0);
        return AC_STEP_DONE;
    case AC_OP_OPEN:
        if (step == 1 && c->Part != AC_FT_SIO && c->Part != AC_FT_AM)
            return Send(s, T_VENDOR_DEV_OUT, 9, 4, ch, 0); /* SET_LATENCY_TIMER */
        if (step != 0) return AC_STEP_DONE;
        c->Flags &= (AC_U8)~(AC_CF_BREAK | AC_CF_STATE);
        return Send(s, T_VENDOR_DEV_OUT, 0, 0, ch, 0);        /* RESET */
    case AC_OP_CLOSE:
        /* Flow control off first: the chip ignores RTS writes while it is
           on (ftdi_sio.h), so DTR and RTS are dropped again after it. */
        if (step == 0) {
            c->Flags &= (AC_U8)~(AC_CF_CTSFLOW | AC_CF_RTSFLOW);
            return Send(s, T_VENDOR_DEV_OUT, 2, 0, ch, 0);
        }
        if (step == 1) {
            SetLines(c, 0);
            return Send(s, T_VENDOR_DEV_OUT, 1, 0x0300, ch, 0);
        }
        if (step == 2) {
            c->Flags &= (AC_U8)~AC_CF_BREAK;
            return Send(s, T_VENDOR_DEV_OUT, 4, c->FtData, ch, 0);
        }
        return AC_STEP_DONE;
    default:
        return AC_STEP_DONE;
    }
}

static int FtStep(AC_CHIP *c, AC_U32 op, AC_U32 value, const AC_U8 *data, AC_U32 *step, int ok,
                  const AC_U8 *in, AC_U32 inLen, AC_SETUP *s, AC_U16 *state)
{
    (void)in;
    (void)state;
    return StepFtdi(c, op, value, data, *step, ok, inLen, s);
}

static AC_U32 FtRx(AC_CHIP *c, AC_U8 *buf, AC_U32 len, AC_U16 *states, int *nstates, int max)
{
    AC_U32 off = 0, put = 0, n, i;
    AC_U16 lines, errors;
    /* Packet by packet, so a change and its undoing within one transfer
       are both passed on, in order. */
    while (off < len) {
        n = len - off;
        if (n > c->InMax)
            n = c->InMax;
        if (n >= 2) {
            AC_U8 s0 = buf[off], s1 = buf[off + 1];
            lines = (AC_U16)(((s0 & 0x80) ? AC_SS_DCD : 0) | ((s0 & 0x20) ? AC_SS_DSR : 0) |
                             ((s0 & 0x40) ? AC_SS_RING : 0) | ((s0 & 0x10) ? 0 : AC_SS_NOCTS));
            errors = 0;
            if (n > 2) {                       /* errors only with data (Linux) */
                if (s1 & 0x02) errors |= AC_SS_OVERRUN;
                if (s1 & 0x04) errors |= AC_SS_PARITY;
                if (s1 & 0x08) errors |= AC_SS_FRAMING;
                if ((s1 & 0x10) && buf[off + n - 1] == 0) errors |= AC_SS_BREAK;
                for (i = 2; i < n; i++)
                    buf[put++] = buf[off + i];
            }
            if (errors || !(c->Flags & AC_CF_STATE) || lines != c->LastState) {
                c->Flags |= AC_CF_STATE;
                c->LastState = lines;
                if (*nstates < max)
                    states[(*nstates)++] = (AC_U16)(lines | errors);
                else if (max > 0)              /* full: the last one carries the newest */
                    states[max - 1] = (AC_U16)(lines | errors | (states[max - 1] & 0x0074));
            }
        }
        off += n;
    }
    return put;
}

static AC_U32 FtStrip(const AC_CHIP *c, AC_U8 *buf, AC_U32 len)
{
    AC_U32 off = 0, put = 0, n, i;
    while (off < len) {
        n = len - off;
        if (n > c->InMax)
            n = c->InMax;
        for (i = 2; i < n; i++)
            buf[put++] = buf[off + i];
        off += n;
    }
    return put;
}

/* SIO puts the byte count in every packet so the bridge can strip the header. */
static AC_U32 FtTxFrame(const AC_CHIP *c, AC_U8 *header, AC_U32 count)
{
    if (c->Part != AC_FT_SIO)
        return 0;
    if (header != 0)
        *header = (AC_U8)((count << 2) | 1);
    return 1;
}

const RDCUSR_MODULE RdcuSrFtdi = {
    AC_FAM_FTDI, 0, 0, 0, g_Ids,
    FtSetup, FtStep, FtRx, FtStrip, 0, FtFlowCaps, 0, 0, 0, FtTxFrame, 0
};
