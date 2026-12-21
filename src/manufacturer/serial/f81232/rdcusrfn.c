/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
#include "rdcusrmd.h"

/* Linux 6.12 drivers/usb/serial/f81232.c, f81232_id_table. */
static const AC_ID g_Ids[] = {
    { 0x1934, 0x0706, AC_FAM_FINTEK },
    { 0, 0, 0 }
};

/* Linux 6.12 drivers/usb/serial/f81232.c, set_termios and find_clk. */
/* Work, before publication. */
static void FinSetup(AC_CHIP *c)
{
    c->UartLcr = 3;
    UartLimits(&c->Limits, 2, 1500000, PAR_ALL);
}

/* Linux 6.12 drivers/usb/serial/f81232.c, find_clk and set_baudrate. */
/* Any context, with stable inputs. */
static int FinClock(AC_U32 rate, AC_U8 *clock, AC_U16 *divisor)
{
    static const AC_U32 bases[] = { 115200, 921600, 1152000, 1500000 };
    static const AC_U8 clocks[] = { 0, 3, 1, 2 };
    unsigned i;
    for (i = 0; rate && i < sizeof(bases) / sizeof(*bases); i++) {
        if (bases[i] % rate == 0 && bases[i] / rate <= 65535) {
            *clock = clocks[i];
            *divisor = (AC_U16)(bases[i] / rate);
            return 1;
        }
    }
    return 0;
}

/* Linux 6.12 drivers/usb/serial/f81232.c, set_baudrate fallback. */
/* Any context, with stable inputs. */
static AC_U32 FinRate(const AC_CHIP *c, AC_U32 rate)
{
    AC_U8 clock;
    AC_U16 divisor;
    if (FinClock(rate, &clock, &divisor))
        return rate;
    if (FinClock(Le32(c->PlLine), &clock, &divisor))
        return Le32(c->PlLine);
    return 9600;
}

/* Linux 6.12 drivers/usb/serial/f81232.c, get_register and set_register. */
/* Work, with exclusive access before publication or the port lock held. */
static int FinRead(AC_SETUP *s, AC_U16 reg)
{
    return Send(s, T_VENDOR_DEV_IN, 0xA0, reg, 0, 1);
}

/* Linux 6.12 drivers/usb/serial/f81232.c, set_register. */
/* Work, with exclusive access before publication or the port lock held. */
static int FinWrite(AC_SETUP *s, AC_U16 reg, AC_U8 value)
{
    Send(s, T_VENDOR_DEV_OUT, 0xA0, reg, 0, 1);
    s->Data[0] = value;
    return AC_STEP_SEND;
}

/* Linux 6.12 drivers/usb/serial/f81232.c, set_baudrate and set_termios. */
/* Work, port lock held. */
static int FinLine(AC_CHIP *c, const AC_U8 *data, AC_U32 *step, int ok,
                   const AC_U8 *in, AC_U32 len, AC_SETUP *s)
{
    AC_LC lc;
    AC_U8 clock;
    AC_U16 divisor;
    AC_U32 rate;
    Lc(data, &lc);
    rate = FinRate(c, lc.Rate);
    if (!FinClock(rate, &clock, &divisor))
        return AC_STEP_DONE;
    if (*step == 7) {
        if (ok)
            c->UartDlab = 0;
        return AC_STEP_FAIL;
    }
    if (*step && !ok) {
        if (c->UartDlab) {
            *step = 6;
            return FinWrite(s, 0x123, c->UartLcr);
        }
        return AC_STEP_FAIL;
    }
    switch (*step) {
    case 0: return FinRead(s, 0x106);
    case 1:
        if (len == 1)
            return FinWrite(s, 0x106, (AC_U8)((in[0] & 0xFC) | clock));
        return AC_STEP_FAIL;
    case 2:
        c->UartDlab = 1;
        return FinWrite(s, 0x123, (AC_U8)(c->UartLcr | 0x80));
    case 3: return FinWrite(s, 0x120, (AC_U8)divisor);
    case 4: return FinWrite(s, 0x121, (AC_U8)(divisor >> 8));
    case 5:
        c->UartLcr = (AC_U8)(AcChipUartLcr(&lc) | (c->UartLcr & 0x40));
        return FinWrite(s, 0x123, c->UartLcr);
    case 6: Put32(c->PlLine, rate); break;
    }
    c->UartDlab = 0;
    return AC_STEP_DONE;
}

/* Linux 6.12 drivers/usb/serial/f81232.c, open, close, set_mctrl,
   break_ctl, read_msr and lsr_worker. */
/* Work, with exclusive access before publication or the port lock held. */
static int FinStep(AC_CHIP *c, AC_U32 op, AC_U32 value, const AC_U8 *data,
                   AC_U32 *step, int ok, const AC_U8 *in, AC_U32 len,
                   AC_SETUP *s, AC_U16 *state)
{
    if (c->UartDlab && (op == AC_OP_OPEN || op == AC_OP_CLOSE)) {
        if (*step == 0) {
            *step = 8;
            return FinWrite(s, 0x123, c->UartLcr);
        }
        if (*step == 9) {
            if (!ok) return AC_STEP_FAIL;
            c->UartDlab = 0;
            *step = 0;
        }
    }
    switch (op) {
    case AC_OP_OPEN:
        if (*step && *step <= 2 && !ok) return AC_STEP_FAIL;
        if (*step == 0) return FinWrite(s, 0x122, 0x87);
        if (*step == 1) return FinWrite(s, 0x121, 8);
        if (*step == 2) return FinRead(s, 0x126);
        if (*step != 3) break;
        /* fall through */
    case AC_OP_POLL:
        if (*step == 0) return FinRead(s, 0x126);
        if (*step == 1 || *step == 3) {
            int result = AC_STEP_DONE;
            if (ok && len == 1) {
                c->UartMsr = in[0];
                *state = AcChipUartState(c->UartMsr, 0);
                result = AC_STEP_STATE;
            }
            if (c->LinePending) {
                /* Move the pending overrun into this read. New input can
                   queue another overrun while the control is in flight. */
                c->LinePending = 0;
                *step = 3;
                return result | FinRead(s, 0x125);
            }
            return result;
        }
        if (*step == 4 && (!ok || len != 1))
            c->LinePending = 1; /* retry on the next periodic poll */
        break;
    case UCOP_LINE_CODING:
        return FinLine(c, data, step, ok, in, len, s);
    case UCOP_CONTROL:
        if (*step == 0) return FinWrite(s, 0x124, (AC_U8)(8 | (value & 3)));
        break;
    case UCOP_BREAK:
        if (*step == 0) {
            c->UartLcr = (AC_U8)((c->UartLcr & ~0x40) | (value ? 0x40 : 0));
            return FinWrite(s, 0x123, c->UartLcr);
        }
        break;
    case AC_OP_CLOSE:
        if (*step == 0) return FinWrite(s, 0x121, 0);
        if (*step == 1 && (c->UartLcr & 0x40)) {
            c->UartLcr &= (AC_U8)~0x40;
            return FinWrite(s, 0x123, c->UartLcr);
        }
        break;
    }
    return AC_STEP_DONE;
}

/* Linux 6.12 drivers/usb/serial/f81232.c, update_line_status. */
/* Transfer completion, port lock held. */
static int FinNotify(AC_CHIP *c, const AC_U8 *buf, AC_U32 len, AC_U32 *off, AC_U16 *state)
{
    (void)c;
    (void)state;
    if (*off || !len || (buf[0] & 7))
        return 0;
    *off = len;
    return AC_NOTIFY_POLL;
}

/* Linux 6.12 drivers/usb/serial/f81232.c, process_read_urb and handle_lsr. */
/* Transfer completion, port lock held. */
static AC_U32 FinUnframe(const AC_CHIP *c, AC_U8 *buf, AC_U32 len, AC_U8 *errors)
{
    AC_U32 off, count = 0;
    for (off = 0; off < len;) {
        AC_U32 n = len - off, i;
        if (n > c->InMax) n = c->InMax;
        if (!(n & 1)) {
            for (i = 0; i < n; i += 2) {
                *errors |= (AC_U8)(buf[off + i] & 0x1E);
                buf[count++] = buf[off + i + 1];
            }
        }
        off += n;
    }
    return count;
}

/* Linux 6.12 drivers/usb/serial/f81232.c, process_read_urb. */
/* Transfer completion, port lock held. */
static AC_U32 FinStrip(const AC_CHIP *c, AC_U8 *buf, AC_U32 len)
{
    AC_U8 errors = 0;
    return FinUnframe(c, buf, len, &errors);
}

/* Linux 6.12 drivers/usb/serial/f81232.c, handle_lsr. */
/* Transfer completion, port lock held. */
static AC_U32 FinRx(AC_CHIP *c, AC_U8 *buf, AC_U32 len, AC_U16 *states, int *count, int max)
{
    AC_U8 errors = 0;
    AC_U32 n = FinUnframe(c, buf, len, &errors);
    if (errors & 2) {
        c->LinePending = 1;
        c->RxPoll = 1;
    }
    if (errors & 0x10)
        errors &= (AC_U8)~0x0C;
    else if (errors & 4)
        errors &= (AC_U8)~8;
    if (errors && max > 0) {
        states[0] = AcChipUartState(c->UartMsr, errors);
        *count = 1;
    }
    return n;
}

/* Any context. Fintek provides manual modem outputs. */
static AC_U32 FinFlow(const AC_CHIP *c)
{
    (void)c;
    return UCIF_CAP_NORTS;
}

const RDCUSR_MODULE RdcuSrFintek = {
    AC_FAM_FINTEK, 0, 1, AC_PORT_REQUIRE_NOTIFY, g_Ids, FinSetup, FinStep,
    FinRx, FinStrip, FinNotify, FinFlow, 0, 0, FinRate, 0, 0, 0, 0
};
