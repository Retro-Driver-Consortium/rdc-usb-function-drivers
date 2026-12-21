/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
#include "rdcusrmd.h"

/* Linux 6.12 drivers/usb/serial/mct_u232.c and mct_u232.h, id_table. */
static const AC_ID g_Ids[] = {
    { 0x0711, 0x0210, AC_FAM_MCT },
    { 0x0711, 0x0230, AC_FAM_MCT },
    { 0x0711, 0x0200, AC_FAM_MCT },
    { 0x050D, 0x0109, AC_FAM_MCT },
    { 0, 0, 0 }
};

/* Linux 6.12 drivers/usb/serial/mct_u232.c, calculate_baud_rate, open and set_termios. */
/* Work, before publication. */
static void MctSetup(AC_CHIP *c)
{
    c->UartLcr = 3;
    c->Part = (AC_U8)(c->Pid == 0x0230 || c->Pid == 0x0109);
    c->OutLimit = (AC_U16)(c->Pid == 0x0230 ? 16 : 0);
    c->UartDivisor = (AC_U16)(c->Part ? 8 : 12);
    UartLimits(&c->Limits, 300, 115200, 7);
}

/* Linux 6.12 drivers/usb/serial/mct_u232.c, calculate_baud_rate. */
static const AC_U32 g_Rates[] = { 300, 600, 1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200 };
/* Any context, with stable inputs. */
static AC_U32 MctRate(const AC_CHIP *c, AC_U32 rate)
{
    unsigned i;
    (void)c;
    for (i = 0; i < sizeof(g_Rates) / sizeof(*g_Rates); i++)
        if (g_Rates[i] == rate)
            return rate;
    return 9600;
}

/* Linux 6.12 drivers/usb/serial/mct_u232.c, set_baud_rate. */
/* Any context, with stable inputs. */
static AC_U32 MctDivisor(const AC_CHIP *c, AC_U32 rate)
{
    static const AC_U8 codes[] = { 1, 2, 3, 4, 6, 8, 9, 10, 11, 12 };
    unsigned i;
    rate = MctRate(c, rate);
    if (!c->Part)
        return 115200 / rate;
    for (i = 0; i < sizeof(codes); i++)
        if (g_Rates[i] == rate)
            return codes[i];
    return 8;
}

/* Linux 6.12 drivers/usb/serial/mct_u232.c, set_line_ctrl and set_modem_ctrl. */
/* Work, with exclusive access before publication or the port lock held. */
static int MctByte(AC_SETUP *s, AC_U8 req, AC_U8 byte)
{
    Send(s, T_VENDOR_DEV_OUT, req, 0, 0, 1);
    s->Data[0] = byte;
    return AC_STEP_SEND;
}

/* Linux 6.12 drivers/usb/serial/mct_u232.c, set_modem_ctrl, throttle and unthrottle. */
/* Work, port lock held. */
static int MctModem(const AC_CHIP *c, int throttled, AC_SETUP *s)
{
    AC_U16 lines = LineBits(c);
    if ((c->Flags & AC_CF_RTSFLOW) && throttled)
        lines &= (AC_U16)~2;
    return MctByte(s, 10, (AC_U8)(8 | lines));
}

/* Linux 6.12 drivers/usb/serial/mct_u232.c, open, set_termios, break_ctl and tiocmset. */
/* Work, with exclusive access before publication or the port lock held. */
static int MctStep(AC_CHIP *c, AC_U32 op, AC_U32 value, const AC_U8 *data, AC_U32 *step, int ok,
                   const AC_U8 *in, AC_U32 inLen, AC_SETUP *s, AC_U16 *state)
{
    AC_LC lc;
    switch (op) {
    case AC_OP_OPEN:
        switch (*step) {
        case 0:
            SetLines(c, 3);
            c->RxThrottled = 0;
            SetFlow(c, 0);
            return MctModem(c, c->RxThrottled, s);
        case 1:
            c->UartLcr = 3;
            return MctByte(s, 7, c->UartLcr);
        case 2: return Send(s, T_VENDOR_DEV_IN, 2, 0, 0, 1);
        case 3:
            if (ok && inLen == 1) {
                *state = AcChipUartState(in[0], 0);
                return AC_STEP_STATE;
            }
        }
        break;
    case UCOP_LINE_CODING:
    case UCOP_FLOW:
        Lc(data, &lc);
        switch (*step) {
        case 0:
            if (op == UCOP_FLOW)
                SetFlow(c, value);
            else
                c->UartDivisor = (AC_U16)MctDivisor(c, lc.Rate);
            Send(s, T_VENDOR_DEV_OUT, 5, 0, 0, 4);
            Put32(s->Data, c->UartDivisor);
            return AC_STEP_SEND;
        case 1: return MctByte(s, 11, 0);
        case 2: return MctByte(s, 12, (AC_U8)((c->Flags & AC_CF_CTSFLOW) != 0));
        case 3:
            if (op == UCOP_FLOW) {
                if (c->RxThrottled)
                    return MctModem(c, c->RxThrottled, s);
            } else {
                c->UartLcr = (AC_U8)(AcChipUartLcr(&lc) | (c->UartLcr & 0x40));
                return MctByte(s, 7, c->UartLcr);
            }
            break;
        }
        break;
    case UCOP_CONTROL:
        if (*step == 0) {
            SetLines(c, value);
            return MctModem(c, c->RxThrottled, s);
        }
        break;
    case AC_OP_RX_FLOW:
        if (*step == 0 && (c->Flags & AC_CF_RTSFLOW))
            return MctModem(c, value != 0, s);
        if (ok)
            c->RxThrottled = (AC_U8)(value != 0);
        break;
    case UCOP_BREAK:
    case AC_OP_CLOSE:
        if (*step == 0) {
            c->UartLcr &= (AC_U8)~0x40;
            if (op == UCOP_BREAK && value)
                c->UartLcr |= 0x40;
            return MctByte(s, 7, c->UartLcr);
        }
        break;
    }
    return AC_STEP_DONE;
}

/* Linux 6.12 drivers/usb/serial/mct_u232.c, read_int_callback, and mct_u232.h, MSR/LSR. */
/* Transfer completion, port lock held. */
static int MctNotify(AC_CHIP *c, const AC_U8 *buf, AC_U32 len, AC_U32 *off, AC_U16 *state)
{
    (void)c;
    if (*off || len != 2)
        return 0;
    *off = len;
    *state = AcChipUartState(buf[0], buf[1]);
    return 1;
}

/* Linux 6.12 drivers/usb/serial/mct_u232.c, set_baud_rate and throttle.
   The transmitter's CTS gate is in the chip. */
/* Any context, with stable inputs. */
static AC_U32 MctFlow(const AC_CHIP *c)
{
    (void)c;
    return UCIF_CAP_FLOW | UCIF_CAP_CTSFLOW | UCIF_CAP_CTSNOW;
}

/* Linux 6.12 drivers/usb/serial/mct_u232.c, port_probe and open. */
const RDCUSR_MODULE RdcuSrMct = {
    AC_FAM_MCT, 0, 0, AC_PORT_INTERRUPT_RX | AC_PORT_SOFT_RTS, g_Ids, MctSetup, MctStep,
    0, 0, MctNotify, MctFlow, 0, 0, MctRate, 0, 0, 0, 0
};
