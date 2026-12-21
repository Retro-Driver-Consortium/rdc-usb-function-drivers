/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
#include "rdcusrmd.h"

/* Linux 6.12 drivers/usb/serial/belkin_sa.c and belkin_sa.h, id_table. */
static const AC_ID g_Ids[] = {
    { 0x050D, 0x0103, AC_FAM_BELKIN },
    { 0x056C, 0x8007, AC_FAM_BELKIN },
    { 0x0565, 0x0001, AC_FAM_BELKIN },
    { 0x0921, 0x1000, AC_FAM_BELKIN },
    { 0x0921, 0x1200, AC_FAM_BELKIN },
    { 0x050D, 0x1203, AC_FAM_BELKIN },
    { 0, 0, 0 }
};

/* Linux 6.12 drivers/usb/serial/belkin_sa.c, port_probe and set_termios.
   The divisor fits wValue from 4 baud upward. */
/* Work, before publication. */
static void BelSetup(AC_CHIP *c)
{
    c->Part = (AC_U8)(c->BcdDevice <= 0x0206);
    Limits(&c->Limits, 4, 230400, DB_5_TO_8, SB_1 | SB_2, 7);
}

/* Linux 6.12 drivers/usb/serial/belkin_sa.c, set_termios, and belkin_sa.h, BELKIN_SA_BAUD. */
/* Any context, with stable inputs. */
static AC_U32 BelRate(const AC_CHIP *c, AC_U32 rate)
{
    (void)c;
    return 230400 / (230400 / rate);
}

/* Linux 6.12 drivers/usb/serial/belkin_sa.c, set_termios, tiocmset and break_ctl. */
/* Work, with exclusive access before publication or the port lock held. */
static int BelStep(AC_CHIP *c, AC_U32 op, AC_U32 value, const AC_U8 *data, AC_U32 *step, int ok,
                   const AC_U8 *in, AC_U32 inLen, AC_SETUP *s, AC_U16 *state)
{
    AC_LC lc;
    AC_U16 flow;
    (void)ok; (void)in; (void)inLen; (void)state;
    switch (op) {
    case UCOP_LINE_CODING:
        Lc(data, &lc);
        switch (*step) {
        case 0: return Send(s, T_VENDOR_DEV_OUT, 0, (AC_U16)(230400 / AcChipRate(c, lc.Rate)), 0, 0);
        case 1: return Send(s, T_VENDOR_DEV_OUT, 3, (AC_U16)(lc.Parity == 1 ? 2 : lc.Parity == 2), 0, 0);
        case 2: return Send(s, T_VENDOR_DEV_OUT, 2, (AC_U16)(lc.Bits - 5), 0, 0);
        case 3: return Send(s, T_VENDOR_DEV_OUT, 1, (AC_U16)(lc.Stop != 0), 0, 0);
        }
        break;
    case UCOP_CONTROL:
        if (*step < 2)
            return Send(s, T_VENDOR_DEV_OUT, (AC_U8)(10 + *step), (AC_U16)((value >> *step) & 1), 0, 0);
        break;
    case UCOP_FLOW:
        if (*step == 0) {
            flow = (AC_U16)((value & UCIF_FLOW_CTS) ? 1 : 0);
            if (!c->Part && (value & UCIF_FLOW_RTS))
                flow |= 0x10;
            return Send(s, T_VENDOR_DEV_OUT, 16, flow, 0, 0);
        }
        break;
    case UCOP_BREAK:
    case AC_OP_CLOSE:
        if (*step == 0)
            return Send(s, T_VENDOR_DEV_OUT, 12, (AC_U16)(op == UCOP_BREAK && value), 0, 0);
        break;
    }
    return AC_STEP_DONE;
}

/* Linux 6.12 drivers/usb/serial/belkin_sa.c, read_int_callback, and belkin_sa.h, MSR/LSR. */
/* Transfer completion, port lock held. */
static int BelNotify(AC_CHIP *c, const AC_U8 *buf, AC_U32 len, AC_U32 *off, AC_U16 *state)
{
    (void)c;
    if (*off || len < 4)
        return 0;
    *off = len;
    *state = AcChipUartState(buf[3], buf[2]);
    return 1;
}

/* Linux 6.12 drivers/usb/serial/belkin_sa.c, set_termios. */
/* Any context, with stable inputs. */
static AC_U32 BelFlow(const AC_CHIP *c)
{
    return UCIF_CAP_FLOW | UCIF_CAP_CTSFLOW | (c->Part ? UCIF_CAP_NORTS : 0);
}

const RDCUSR_MODULE RdcuSrBelkin = {
    AC_FAM_BELKIN, 0, 0, AC_PORT_REQUIRE_NOTIFY, g_Ids, BelSetup, BelStep,
    0, 0, BelNotify, BelFlow, 0, 0, BelRate, 0, 0, 0, 0
};
