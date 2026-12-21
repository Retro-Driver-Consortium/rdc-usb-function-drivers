/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
#include "rdcusrmd.h"

/* Linux 6.12 drivers/usb/serial/ark3116.c, id_table. */
static const AC_ID g_Ids[] = {
    { 0x6547, 0x0232, AC_FAM_ARK },
    { 0x18EC, 0x3118, AC_FAM_ARK },
    { 0, 0, 0 }
};

/* Linux 6.12 drivers/usb/serial/ark3116.c, is_irda and set_termios. */
/* Work, before publication. */
static void ArkSetup(AC_CHIP *c)
{
    c->Part = (AC_U8)(c->Pid == 0x3118);
    c->UartLcr = 3;
    UartLimits(&c->Limits, 75, 3000000, PAR_ALL);
}

/* Linux 6.12 drivers/usb/serial/ark3116.c, write_reg. */
/* Work, with exclusive access before publication or the port lock held. */
static int ArkWrite(AC_SETUP *s, AC_U8 reg, AC_U8 value)
{
    return Send(s, T_VENDOR_DEV_OUT, 0xFE, value, reg, 0);
}

/* Linux 6.12 drivers/usb/serial/ark3116.c, port_probe. */
/* Work, with exclusive access before publication or the port lock held. */
static int ArkInit(AC_CHIP *c, AC_U32 step, int ok, AC_SETUP *s)
{
    static const AC_U8 regs[] = { 1, 2, 8, 4, 11, 12, 13, 10, 3, 0, 1, 3, 14, 9 };
    static const AC_U8 vals[] = { 0, 0, 0, 0, 1, 0, 0x41, 1, 0x80, 0x39, 1, 3, 0, 0 };
    if (step != 0 && !ok)
        return AC_STEP_FAIL;
    if (step >= sizeof(regs) || (!c->Part && step == 13))
        return AC_STEP_DONE;
    return ArkWrite(s, regs[step], (AC_U8)(step == 4 ? c->Part : vals[step]));
}

/* Linux 6.12 drivers/usb/serial/ark3116.c, calc_divisor and set_termios.
   Always restore LCR after the divisor latch writes, including on reprogramming. */
/* Work, port lock held. */
static int ArkLine(AC_CHIP *c, const AC_U8 *data, AC_U32 *step, int ok, AC_SETUP *s)
{
    AC_LC lc;
    AC_U32 rate, divisor;
    Lc(data, &lc);
    rate = AcChipRate(c, lc.Rate);
    divisor = (3000000 + rate / 2) / rate;
    /* A failed latch write can leave register 0 mapped to TX. Restore
       LCR without writing a divisor byte to the uncertain register bank. */
    if (!ok && *step == 1) {
        *step = 9;
        return ArkWrite(s, 2, 8);
    }
    /* Restoring the bank and DMA does not undo partial line settings. */
    if (*step == 10 || (!ok && *step == 7))
        return AC_STEP_FAIL;
    if (!ok && *step == 6) {
        *step = 9;
        return ArkWrite(s, 2, 8);
    }
    if (!ok && *step >= 2 && *step <= 5) {
        *step = 8;
        return ArkWrite(s, 3, c->UartLcr);
    }
    switch (*step) {
    case 0: return ArkWrite(s, 2, 0);
    case 1:
        c->UartLcr = (AC_U8)(AcChipUartLcr(&lc) | (c->UartLcr & 0x40));
        c->LinePending = 1; /* The USB result may leave the register bank uncertain. */
        return ArkWrite(s, 3, (AC_U8)(c->UartLcr | 0x80));
    case 2: return ArkWrite(s, 0, (AC_U8)divisor);
    case 3: return ArkWrite(s, 1, (AC_U8)(divisor >> 8));
    case 4: return ArkWrite(s, 3, c->UartLcr);
    case 5:
        c->LinePending = 0;
        return ArkWrite(s, 14, (AC_U8)(rate == 921600 ? 2 : rate == 460800 ? 1 : 0));
    case 6: return ArkWrite(s, 2, 8);
    case 9:
        if (!ok)
            return AC_STEP_FAIL;
        c->LinePending = 0;
        return ArkWrite(s, 2, 8);
    }
    return AC_STEP_DONE;
}

/* Linux 6.12 drivers/usb/serial/ark3116.c, read_reg, open, close, tiocmset and break_ctl. */
/* Work, with exclusive access before publication or the port lock held. */
static int ArkStep(AC_CHIP *c, AC_U32 op, AC_U32 value, const AC_U8 *data, AC_U32 *step, int ok,
                   const AC_U8 *in, AC_U32 inLen, AC_SETUP *s, AC_U16 *state)
{
    static const AC_U8 reads[] = { 0, 6, 5 };
    /* Resume and reset can interrupt the divisor sequence. Clear DLAB
       before any path that uses the normal registers 0 and 1. */
    if (c->LinePending && (op == AC_OP_INIT || op == AC_OP_OPEN || op == AC_OP_CLOSE)) {
        if (*step == 0) {
            *step = 14;
            return ArkWrite(s, 3, c->UartLcr);
        }
        if (*step == 15) {
            if (!ok)
                return AC_STEP_FAIL;
            c->LinePending = 0;
            *step = 0;
        }
    }
    switch (op) {
    case AC_OP_INIT:
        if (!c->Part && *step == 5)
            *step = 8;
        return ArkInit(c, *step, ok, s);
    case AC_OP_OPEN:
        if (*step < sizeof(reads)) {
            Send(s, T_VENDOR_DEV_IN, 0xFE, 0, reads[*step], 1);
            if (*step == 2 && ok && inLen == 1) {
                c->UartMsr = in[0];
                *state = AcChipUartState(in[0], 0);
                return AC_STEP_SEND | AC_STEP_STATE;
            }
            return AC_STEP_SEND;
        }
        if (*step == 3) return ArkWrite(s, 1, 12);
        if (*step == 4 && ok) return ArkWrite(s, 2, 8);
        if (*step >= 4 && !ok) return AC_STEP_FAIL;
        break;
    case AC_OP_CLOSE:
        if (*step == 0) return ArkWrite(s, 2, 0);
        if (*step == 1) return ArkWrite(s, 1, 0);
        if (*step == 2) {
            c->UartLcr &= (AC_U8)~0x40;
            return ArkWrite(s, 3, c->UartLcr);
        }
        break;
    case UCOP_LINE_CODING:
        return ArkLine(c, data, step, ok, s);
    case UCOP_CONTROL:
        if (*step == 0) return ArkWrite(s, 4, (AC_U8)(value & 3));
        break;
    case UCOP_FLOW:
        if (*step == 0) return ArkWrite(s, 8, (AC_U8)((value & 3) == 3 ? 3 : 0));
        break;
    case UCOP_BREAK:
        if (*step == 0) {
            c->UartLcr &= (AC_U8)~0x40;
            if (value) c->UartLcr |= 0x40;
            return ArkWrite(s, 3, c->UartLcr);
        }
        break;
    }
    return AC_STEP_DONE;
}

/* Linux 6.12 drivers/usb/serial/ark3116.c, read_int_callback. */
/* Transfer completion, port lock held. */
static int ArkNotify(AC_CHIP *c, const AC_U8 *buf, AC_U32 len, AC_U32 *off, AC_U16 *state)
{
    AC_U8 id;
    if (*off || len != 4 || buf[0] != 0xE8)
        return 0;
    *off = len;
    id = (AC_U8)(buf[1] & 0x0E);
    if (id == 0)
        c->UartMsr = buf[3];
    else if (id != 6)
        return 0;
    *state = AcChipUartState(c->UartMsr, (AC_U8)(id == 6 ? buf[2] : 0));
    return 1;
}

/* Linux 6.12 drivers/usb/serial/ark3116.c, set_termios. */
/* Any context, with stable inputs. */
static AC_U32 ArkFlow(const AC_CHIP *c)
{
    (void)c;
    return UCIF_CAP_FLOW | UCIF_CAP_CTSNOW | UCIF_CAP_PAIRFLOW;
}

const RDCUSR_MODULE RdcuSrArk = {
    AC_FAM_ARK, 0, 0, AC_PORT_REQUIRE_NOTIFY, g_Ids, ArkSetup, ArkStep,
    0, 0, ArkNotify, ArkFlow, 0, 0, 0, 0, 0, 0, 0
};
