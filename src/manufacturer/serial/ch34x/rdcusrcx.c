/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * rdcusrcx.c - the WCH CH340 and CH341 module of the serial core (rdcusrmd.h;
 * design record 0013, section 3; question 211; record 0014, section 5).
 *
 * The constants and the divisor arithmetic are facts of WINUSB 1.4-pre's
 * src/core/serchip.h (SHA-256
 * dd2a959015072f778a1ef16c749c1beb8105336b70cc0b146d6576ead464bfcf, 673
 * lines): the request codes, the registers, the LCR bits, the clock and
 * ch_divisor, ch_lcr, ch_set_line, the modem control and the break at lines
 * 372-564, and the status decode at lines 641-656; the id rows are lines
 * 125-132. They follow the Linux drivers/usb/serial/ch341.c of Linux 7.4-rc3
 * that its head names (GPL-2.0), whose authors it names there; from that
 * GPL-2.0-only file only facts are taken.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include "rdcusrmd.h"

#define CH341_REQ_READ_VERSION  0x5F
#define CH341_REQ_WRITE_REG     0x9A
#define CH341_REQ_READ_REG      0x95
#define CH341_REQ_SERIAL_INIT   0xA1
#define CH341_REQ_MODEM_CTRL    0xA4
#define CH341_REG_BREAK         0x05
#define CH341_REG_PRESCALER     0x12
#define CH341_REG_DIVISOR       0x13
#define CH341_REG_LCR           0x18
#define CH341_REG_LCR2          0x25
#define CH341_REG_STATUS        0x0706   /* the modem lines' pair, as Linux's ch341_get_status reads it */
#define CH341_TRIES             3        /* a set-up transfer sent at most so often */
#define CH341_NBREAK_BITS       0x01
#define CH341_LCR_ENABLE_RX     0x80
#define CH341_LCR_ENABLE_TX     0x40
#define CH341_LCR_MARK_SPACE    0x20
#define CH341_LCR_PAR_EVEN      0x10
#define CH341_LCR_ENABLE_PAR    0x08
#define CH341_LCR_STOP_BITS_2   0x04
#define CH341_CLKRATE           48000000UL

#define CH341_MIN_BPS           46
#define CH341_MAX_BPS           3000000UL
#define CH341_VER_NO_BUFFER     0x27     /* above it bit 7 of the divisor is set */
#define CH341_VER_LCR           0x30     /* below it the line control is not set */

static const AC_ID g_Ids[] = {
    { 0x1A86, 0x7523, AC_FAM_CH341 },   /* CH340 */
    { 0x1A86, 0x7522, AC_FAM_CH341 },   /* CH340K */
    { 0x1A86, 0x5523, AC_FAM_CH341 },   /* CH341 in serial mode */
    { 0x1A86, 0xE523, AC_FAM_CH341 },   /* CH330 */
    { 0x4348, 0x5523, AC_FAM_CH341 },   /* CH341 (old vendor id) */
    { 0x2184, 0x0057, AC_FAM_CH341 },   /* GW Instek */
    { 0x9986, 0x7523, AC_FAM_CH341 },
    { 0, 0, 0 }
};

/*
 * The 16-bit divisor and prescaler value of ch_divisor, bits 8-15 the
 * divisor as 0x100 - div, bit 2 the factor and bits 0-1 the prescaler; 0
 * when no divisor fits, which the clamp leaves impossible.
 */
static AC_U32 CxDivisorValue(AC_U32 rate, int limited)
{
    AC_U32 fact, div, clk_div;
    int ps;

    if (rate < CH341_MIN_BPS)
        rate = CH341_MIN_BPS;
    if (rate > CH341_MAX_BPS)
        rate = CH341_MAX_BPS;
    /* the smallest prescaler with which the divisor fits */
    for (ps = 3; ps >= 0; ps--) {
        AC_U32 min = CH341_CLKRATE / ((1UL << (12 - 3 * ps - 1)) * 512);
        if (rate > min)
            break;
    }
    if (ps < 0)
        return 0;
    clk_div = 1UL << (12 - 3 * ps - 1);
    div = CH341_CLKRATE / (clk_div * rate);
    fact = 1;
    /* a restricted part takes no factor with a prescaler below 3 */
    if (div < 9 || div > 255 || (limited && ps < 3)) {
        div /= 2;
        clk_div *= 2;
        fact = 0;
    }
    if (div < 2)
        return 0;
    /* round to the nearer of the two divisors */
    if (16 * CH341_CLKRATE / (clk_div * div) - 16 * rate >=
        16 * rate - 16 * CH341_CLKRATE / (clk_div * (div + 1)))
        div++;
    /* bit 2 is only allowed with an even divisor */
    if (fact == 1 && div % 2 == 0) {
        div /= 2;
        fact = 0;
    }
    return (0x100 - div) << 8 | fact << 2 | (AC_U32)ps;
}

AC_U32 AcCh341Divisor(AC_U32 rate)
{
    return CxDivisorValue(rate, 0);
}

AC_U32 AcCh341DivisorLimited(AC_U32 rate)
{
    return CxDivisorValue(rate, 1);
}

static void CxLimits(AC_CHIP *c)
{
    if (c->Part < CH341_VER_LCR) {
        /* The line control is not sent before version 0x30 (serchip.h 458):
           such a part is offered the 8N1 it starts with alone. */
        Limits(&c->Limits, CH341_MIN_BPS, CH341_MAX_BPS, DB(8), SB_1, 0x01);
    } else {
        Limits(&c->Limits, CH341_MIN_BPS, CH341_MAX_BPS, DB_5_TO_8, SB_1 | SB_2, PAR_ALL);
    }
}

static void CxSetup(AC_CHIP *c)
{
    c->Part = 0;                       /* the version, read at INIT */
    Limits(&c->Limits, CH341_MIN_BPS, CH341_MAX_BPS, DB_5_TO_8, SB_1 | SB_2, PAR_ALL);
}

/* The divisor and prescaler write (wValue the register pair, wIndex the value). */
static int CxDivisor(AC_CHIP *c, AC_SETUP *s, AC_U32 rate)
{
    AC_U32 v = CxDivisorValue(AcChipRate(c, rate), (c->Flags & AC_CF_CHLIMIT) ? 1 : 0);

    if (v == 0)
        return AC_STEP_DONE;
    if (c->Part > CH341_VER_NO_BUFFER)
        v |= 0x80;                     /* no buffered mode after 0x27 */
    return Send(s, T_VENDOR_DEV_OUT, CH341_REQ_WRITE_REG,
                (AC_U16)(CH341_REG_DIVISOR << 8 | CH341_REG_PRESCALER), (AC_U16)v, 0);
}

static AC_U8 CxLcr(AC_U8 bits, AC_U8 par, AC_U8 stop)
{
    AC_U8 lcr = CH341_LCR_ENABLE_RX | CH341_LCR_ENABLE_TX;

    if (bits == 6) lcr |= 0x01;
    else if (bits == 7) lcr |= 0x02;
    else if (bits != 5) lcr |= 0x03;
    if (par != 0) {                    /* 1 odd, 2 even, 3 mark, 4 space */
        lcr |= CH341_LCR_ENABLE_PAR;
        if (par == 2 || par == 4) lcr |= CH341_LCR_PAR_EVEN;
        if (par == 3 || par == 4) lcr |= CH341_LCR_MARK_SPACE;
    }
    if (stop == 2) lcr |= CH341_LCR_STOP_BITS_2;
    return lcr;
}

/* The line control write, skipped before version 0x30. */
static int CxLine(AC_CHIP *c, AC_SETUP *s, AC_U8 bits, AC_U8 par, AC_U8 stop)
{
    if (c->Part < CH341_VER_LCR)
        return AC_STEP_DONE;
    return Send(s, T_VENDOR_DEV_OUT, CH341_REQ_WRITE_REG,
                (AC_U16)(CH341_REG_LCR2 << 8 | CH341_REG_LCR), (AC_U16)CxLcr(bits, par, stop), 0);
}

/* DTR and RTS, active low in the chip (0x20 and 0x40). */
static int CxModem(AC_CHIP *c, AC_SETUP *s, AC_U32 value)
{
    AC_U16 off;

    SetLines(c, value);
    off = (AC_U16)(((c->Flags & AC_CF_DTR) ? 0x20 : 0) | ((c->Flags & AC_CF_RTS) ? 0x40 : 0));
    return Send(s, T_VENDOR_DEV_OUT, CH341_REQ_MODEM_CTRL, (AC_U16)~off, 0, 0);
}

/* The state of the modem lines' byte, active low: CTS, DSR, RI and DCD in
   bits 0 to 3, the same in the status packet and in register 0706h. */
static AC_U16 CxLines(AC_U8 b)
{
    AC_U8 s = (AC_U8)(~b & 0x0F);
    return (AC_U16)(((s & 0x01) ? 0 : AC_SS_NOCTS) | ((s & 0x02) ? AC_SS_DSR : 0) |
                    ((s & 0x04) ? AC_SS_RING : 0) | ((s & 0x08) ? AC_SS_DCD : 0));
}

static int CxNotify(AC_CHIP *c, const AC_U8 *buf, AC_U32 len, AC_U32 *off, AC_U16 *state)
{
    (void)c;
    if (*off != 0 || len < 4)
        return 0;
    *off = len;
    *state = CxLines(buf[2]);          /* the modem lines, active low */
    return 1;
}

/* Transfer k of the init: the version, the BREAK register, the serial
   init, 9600 8N1 and both lines off. */
static int CxInitX(AC_CHIP *c, AC_U32 k, AC_SETUP *s)
{
    int newlcr = c->Part >= CH341_VER_LCR ? 1 : 0;

    if (k == 0)
        return Send(s, T_VENDOR_DEV_IN, CH341_REQ_READ_VERSION, 0, 0, 2);
    if (k == 1)
        return Send(s, T_VENDOR_DEV_IN, CH341_REQ_READ_REG, CH341_REG_BREAK, 0, 2);
    if (k == 2)
        return Send(s, T_VENDOR_DEV_OUT, CH341_REQ_SERIAL_INIT, 0, 0, 0);
    if (k == 3)
        return CxDivisor(c, s, 9600);
    if (k == 4 && newlcr)
        return CxLine(c, s, 8, 0, 1);
    if (k == (AC_U32)(4 + newlcr))
        return CxModem(c, s, 0);
    return AC_STEP_DONE;
}

/* Transfer k of an open: the init less its two reads, then the modem lines'
   register. */
static int CxOpenX(AC_CHIP *c, AC_U32 k, AC_SETUP *s)
{
    int newlcr = c->Part >= CH341_VER_LCR ? 1 : 0;

    if (k == 0)
        return Send(s, T_VENDOR_DEV_OUT, CH341_REQ_SERIAL_INIT, 0, 0, 0);
    if (k == 1)
        return CxDivisor(c, s, 9600);
    if (k == 2 && newlcr)
        return CxLine(c, s, 8, 0, 1);
    if (k == (AC_U32)(2 + newlcr))
        return CxModem(c, s, 0);
    if (k == (AC_U32)(3 + newlcr))
        return Send(s, T_VENDOR_DEV_IN, CH341_REQ_READ_REG, CH341_REG_STATUS, 0, 2);
    return AC_STEP_DONE;
}

/* Transfer k of a line coding: the divisor, then the line control. */
static int CxCodingX(AC_CHIP *c, AC_U32 k, const AC_LC *lc, AC_SETUP *s)
{
    if (k == 0)
        return CxDivisor(c, s, lc->Rate);
    if (k == 1)
        return CxLine(c, s, lc->Bits, lc->Parity, lc->Stop);
    return AC_STEP_DONE;
}

/* After a transfer that failed: 1 if it is to be sent again (*step goes back
   to it, the core adds 1), 0 once it has been tried CH341_TRIES times. */
static int CxAgain(AC_CHIP *c, AC_U32 *step)
{
    if (c->Tries + 1 >= CH341_TRIES) {
        c->Tries = 0;
        return 0;
    }
    c->Tries++;
    *step -= 1;
    return 1;
}

static int CxStep(AC_CHIP *c, AC_U32 op, AC_U32 value, const AC_U8 *data, AC_U32 *step, int ok,
                  const AC_U8 *in, AC_U32 inLen, AC_SETUP *s, AC_U16 *state)
{
    AC_LC lc;
    AC_U8 b0, b1;

    if (*step == 0)
        c->Tries = 0;
    switch (op) {
    case AC_OP_INIT:
        /* Read the version; read the BREAK register, which a restricted part
           does not answer (Linux's ch341_detect_quirks: a STALL there means
           no BREAK and no factor below prescaler 3); then the serial init,
           9600 8N1 and both lines off. Each transfer that fails, or a read
           short of its two bytes, is sent again, CH341_TRIES times in all;
           then the part is not set up and the port not started, as Linux's
           ch341_configure gives up. A STALL of the BREAK read is its answer,
           not a failure. */
        if (*step == 0) {
            c->Part = 0;
            return CxInitX(c, 0, s);
        }
        if (*step == 1 && ok && inLen >= 2) {
            c->Part = in[0];
            CxLimits(c);
        } else if (*step == 2 && !ok && c->Stalled) {
            c->Flags |= AC_CF_CHLIMIT;
        } else if (*step == 2 && ok && inLen >= 2) {
            c->Flags &= (AC_U8)~AC_CF_CHLIMIT;
        } else if (!ok || *step <= 2) {
            if (!CxAgain(c, step))
                return AC_STEP_DONE | AC_STEP_FAIL;
            return CxInitX(c, *step, s);
        }
        c->Tries = 0;
        return CxInitX(c, *step, s);
    case AC_OP_OPEN:
        /* As the init, less the version and BREAK reads: each open configures
           the part again; then the modem lines are read (register 0706h, as
           Linux's ch341_open does), so that lines held steady are known with
           no status packet. A write that fails is sent again, CH341_TRIES
           times in all, and the open stops at one that still fails; a read
           that fails leaves the state as it was. */
        if (*step == (AC_U32)(4 + (c->Part >= CH341_VER_LCR ? 1 : 0))) {
            if (!ok || inLen < 2)
                return AC_STEP_DONE;
            *state = CxLines(in[0]);
            return AC_STEP_DONE | AC_STEP_STATE;
        }
        if (*step > 0 && !ok) {
            if (!CxAgain(c, step))
                return AC_STEP_DONE;
        } else {
            c->Tries = 0;
        }
        return CxOpenX(c, *step, s);
    case UCOP_LINE_CODING:
        /* A write that fails is sent again, CH341_TRIES times in all; a
           divisor that still fails ends the operation before the line
           control, which the core then does not keep as sent. */
        Lc(data, &lc);
        if (*step > 0 && !ok) {
            if (!CxAgain(c, step))
                return AC_STEP_DONE;
        } else {
            c->Tries = 0;
        }
        return CxCodingX(c, *step, &lc, s);
    case UCOP_CONTROL:
        if (*step > 0)
            return AC_STEP_DONE;
        return CxModem(c, s, value);
    case UCOP_BREAK:
        if (c->Flags & AC_CF_CHLIMIT) {
            /* A NUL in 8N1 holds the line low for nine bit times. */
            if (!value)
                return AC_STEP_DONE;
            if (*step == 0)
                return CxDivisor(c, s, CH341_MIN_BPS);
            if (*step == 1 && ok && c->Part >= CH341_VER_LCR)
                return CxLine(c, s, 8, 0, 0);
            if (*step <= 2 && ok) {
                *step = 2;
                s->Value = (9000 + CH341_MIN_BPS - 1) / CH341_MIN_BPS;
                return AC_STEP_TX_ZERO;
            }
            if (*step < 3)
                *step = 3;              /* restore even after a timed-out write */
            Lc(data, &lc);
            return CxCodingX(c, *step - 3, &lc, s);
        }
        /* Read LCR and BREAK, clear BREAK and the transmitter, write both back. */
        if (*step == 0)
            return Send(s, T_VENDOR_DEV_IN, CH341_REQ_READ_REG,
                        (AC_U16)(CH341_REG_LCR << 8 | CH341_REG_BREAK), 0, 2);
        if (*step == 1 && ok && inLen >= 2) {
            b0 = in[0];
            b1 = in[1];
            if (value) {
                b0 &= (AC_U8)~CH341_NBREAK_BITS;
                b1 &= (AC_U8)~CH341_LCR_ENABLE_TX;
            } else {
                b0 |= CH341_NBREAK_BITS;
                b1 |= CH341_LCR_ENABLE_TX;
            }
            return Send(s, T_VENDOR_DEV_OUT, CH341_REQ_WRITE_REG,
                        (AC_U16)(CH341_REG_LCR << 8 | CH341_REG_BREAK),
                        (AC_U16)(b0 | ((AC_U16)b1 << 8)), 0);
        }
        return AC_STEP_DONE;
    case AC_OP_CLOSE:
        /* The reserved close: DTR and RTS off again (the drop before it may
           not have fitted), then BREAK and the transmitter released as a
           break off writes them, since the separate break off of a close
           can be refused by a full queue. A failed read writes nothing. */
        if (*step == 0)
            return CxModem(c, s, 0);
        if (c->Flags & AC_CF_CHLIMIT)
            return AC_STEP_DONE;
        if (*step == 1)
            return Send(s, T_VENDOR_DEV_IN, CH341_REQ_READ_REG,
                        (AC_U16)(CH341_REG_LCR << 8 | CH341_REG_BREAK), 0, 2);
        if (*step == 2 && ok && inLen >= 2) {
            b0 = (AC_U8)(in[0] | CH341_NBREAK_BITS);
            b1 = (AC_U8)(in[1] | CH341_LCR_ENABLE_TX);
            return Send(s, T_VENDOR_DEV_OUT, CH341_REQ_WRITE_REG,
                        (AC_U16)(CH341_REG_LCR << 8 | CH341_REG_BREAK),
                        (AC_U16)(b0 | ((AC_U16)b1 << 8)), 0);
        }
        return AC_STEP_DONE;
    default:
        return AC_STEP_DONE;           /* FLOW: the chip has none, the core sees it */
    }
}

const RDCUSR_MODULE RdcuSrCh34x = {
    AC_FAM_CH341, 0, 0, 0, g_Ids,
    CxSetup, CxStep, 0, 0, CxNotify, 0, 0, 0, 0, 0, 0
};
