/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
#include "rdcusrmd.h"

/* Linux 6.12 drivers/usb/serial/oti6858.c, id_table. */
static const AC_ID g_Ids[] = {
    { 0x0EA0, 0x6858, AC_FAM_OTI },
    { 0, 0, 0 }
};

/* Linux 6.12 drivers/usb/serial/oti6858.c, set_termios and open.
   92 is the lowest rate whose rounded divisor fits the 16-bit field. */
/* Work, before publication. */
static void OtiSetup(AC_CHIP *c)
{
    UartLimits(&c->Limits, 92, 3000000, 7);
}

/* Linux 6.12 drivers/usb/serial/oti6858.c, set_termios. */
/* Any context, with stable inputs. */
static AC_U16 OtiDivisor(AC_U32 rate)
{
    if (rate < 92) rate = 92;
    if (rate > 3000000) rate = 3000000;
    return (AC_U16)((6000000 + rate / 2) / rate);
}

/* Linux 6.12 drivers/usb/serial/oti6858.c, set_termios. */
/* Any context, with stable inputs. */
static AC_U32 OtiRate(const AC_CHIP *c, AC_U32 rate)
{
    (void)c;
    return 6000000 / OtiDivisor(rate);
}

/* Any context. The pin definitions describe active-low inputs.
   tiocmget tests the raw bits and leaves their polarity open. */
static AC_U16 OtiState(AC_U8 pins)
{
    return (AC_U16)(((pins & 0x10) ? AC_SS_NOCTS : 0) |
                    ((pins & 0x08) ? 0 : AC_SS_DSR) |
                    ((pins & 0x02) ? 0 : AC_SS_RING) |
                    ((pins & 0x01) ? 0 : AC_SS_DCD));
}

/* Linux 6.12 drivers/usb/serial/oti6858.c, open, setup_line, set_termios and tiocmset.
   Keep bytes with undocumented meanings in the status block. A poll retries
   settings that could not be sent while the device had input waiting. */
/* Work, with exclusive access before publication or the port lock held. */
static int OtiStep(AC_CHIP *c, AC_U32 op, AC_U32 value, const AC_U8 *data, AC_U32 *step, int ok,
                   const AC_U8 *in, AC_U32 inLen, AC_SETUP *s, AC_U16 *state)
{
    static const AC_U8 powerOn[] = { 0x9C, 0, 3, 0x43, 0x4C, 0, 0x5B, 0 };
    AC_LC lc;
    AC_U16 divisor;
    AC_U8 fmt, lines;
    unsigned i;

    switch (op) {
    case AC_OP_INIT:
    case UCOP_BREAK:
        return AC_STEP_DONE;
    case AC_OP_OPEN:
    case AC_OP_POLL:
    case UCOP_LINE_CODING:
    case UCOP_FLOW:
    case UCOP_CONTROL:
    case AC_OP_CLOSE:
        break;
    default:
        return AC_STEP_DONE;
    }
    if (*step == 0) {
        if (op == UCOP_LINE_CODING) {
            Lc(data, &lc);
            c->UartDivisor = OtiDivisor(lc.Rate);
            c->UartLcr = (AC_U8)((lc.Bits - 5) | (lc.Stop ? 0x40 : 0) |
                                (lc.Parity == 2 ? 0x18 : lc.Parity == 1 ? 0x08 : 0));
            c->LinePending |= 1;
        } else if (op == UCOP_CONTROL || op == AC_OP_CLOSE) {
            SetLines(c, op == AC_OP_CLOSE ? 0 : value);
            if (op == AC_OP_CLOSE)
                SetFlow(c, 0);
            c->LinePending |= 2;
        } else if (op == UCOP_FLOW) {
            SetFlow(c, value);
            c->LinePending |= 2;
        }
        return Send(s, T_VENDOR_DEV_IN, 1, 0, 0, 8);
    }
    if (*step != 1)
        return AC_STEP_DONE;
    if (!ok || inLen != 8) {
        if (op != AC_OP_OPEN)
            return AC_STEP_DONE;
        in = powerOn;
    }
    divisor = (AC_U16)(in[0] | (in[1] << 8));
    fmt = in[2];
    lines = (AC_U8)(in[4] & 0x0C);
    if (op == AC_OP_OPEN) {
        c->UartDivisor = divisor;
        c->UartLcr = fmt;
        SetLines(c, (AC_U32)((lines & 8 ? 1 : 0) | (lines & 4 ? 2 : 0)));
        SetFlow(c, 0);
        c->LinePending = 0;
        *state = OtiState(in[6]);
        return AC_STEP_STATE;
    }
    if (c->LinePending & 1) {
        divisor = c->UartDivisor;
        fmt = (AC_U8)((fmt & 4) | c->UartLcr);
    }
    if (c->LinePending & 2) {
        lines = (AC_U8)(((c->Flags & AC_CF_DTR) ? 8 : 0) |
                        ((c->Flags & AC_CF_RTS) ? 4 : 0));
    }
    if ((in[7] == 0 || op == AC_OP_CLOSE) &&
        (in[0] != (AC_U8)divisor || in[1] != (AC_U8)(divisor >> 8) ||
         in[2] != fmt || (in[4] & 0x0C) != lines)) {
        Send(s, T_VENDOR_DEV_OUT, 0, 0, 0, 8);
        for (i = 0; i < 8; i++)
            s->Data[i] = in[i];
        s->Data[0] = (AC_U8)divisor;
        s->Data[1] = (AC_U8)(divisor >> 8);
        s->Data[2] = fmt;
        s->Data[4] = (AC_U8)((in[4] & ~0x0C) | lines);
        return AC_STEP_SEND;
    }
    if (op == AC_OP_POLL) {
        *state = OtiState(in[6]);
        return AC_STEP_STATE;
    }
    return AC_STEP_DONE;
}

/* Linux 6.12 drivers/usb/serial/oti6858.c, read_int_callback. */
/* Transfer completion, port lock held. */
static int OtiNotify(AC_CHIP *c, const AC_U8 *buf, AC_U32 len, AC_U32 *off, AC_U16 *state)
{
    (void)c;
    if (*off || len != 8)
        return 0;
    *off = len;
    *state = OtiState(buf[6]);
    return 1;
}

/* Linux 6.12 drivers/usb/serial/oti6858.c, read_int_callback.
   Receive first when possible. Hold output until the new line is echoed. */
/* Work or transfer completion, port lock held. */
static int OtiReady(const AC_CHIP *c, const AC_U8 *buf, AC_U32 len)
{
    AC_U8 lines;
    if (len != 8)
        return 0;
    if (buf[7])
        return buf[7];
    if ((c->Flags & AC_CF_CTSFLOW) && (buf[6] & 0x10))
        return 0;
    if ((c->LinePending & 1) && (buf[0] != (AC_U8)c->UartDivisor ||
        buf[1] != (AC_U8)(c->UartDivisor >> 8) || (buf[2] & 0xFB) != c->UartLcr))
        return 0;
    lines = (AC_U8)(((c->Flags & AC_CF_DTR) ? 8 : 0) |
                    ((c->Flags & AC_CF_RTS) ? 4 : 0));
    if ((c->LinePending & 2) && (buf[4] & 0x0C) != lines)
        return 0;
    return -1;
}

/* Linux 6.12 drivers/usb/serial/oti6858.c, send_data. */
/* Work, port lock held. */
static int OtiTxCheck(AC_SETUP *s, AC_U32 count, const AC_U8 *in, AC_U32 len)
{
    if (in == 0)
        return Send(s, T_VENDOR_IF_IN, 0, (AC_U16)count, 0, 1);
    return len == 1 && in[0] == 0;
}

/* Linux 6.12 drivers/usb/serial/oti6858.c, set_termios and tiocmget.
   The upper side can gate on CTS reported by the device. */
/* Any context, with stable inputs. */
static AC_U32 OtiFlow(const AC_CHIP *c)
{
    (void)c;
    return UCIF_CAP_FLOW | UCIF_CAP_CTSNOW | UCIF_CAP_NORTS;
}

/* Linux 6.12 drivers/usb/serial/oti6858.c, serial driver operations. */
/* Any context, with stable inputs. */
static int OtiBreak(const AC_CHIP *c)
{
    (void)c;
    return 0;
}

/* Linux 6.12 drivers/usb/serial/oti6858.c, open, clears the two bulk halts. */
/* Any context, with stable inputs. */
static int OtiResets(const AC_CHIP *c)
{
    (void)c;
    return 1;
}

const RDCUSR_MODULE RdcuSrOti = {
    AC_FAM_OTI, 0, 1, AC_PORT_REQUIRE_NOTIFY, g_Ids, OtiSetup, OtiStep,
    0, 0, OtiNotify, OtiFlow, OtiResets, OtiBreak, OtiRate, 0, OtiReady, OtiTxCheck
};
