/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
#include "rdcusrmd.h"

/* Linux 6.12 drivers/usb/serial/xr_serial.c, id_table. */
static const AC_ID g_Ids[] = {
    { 0x04E2, 0x1400, AC_FAM_EXAR },
    { 0x04E2, 0x1401, AC_FAM_EXAR },
    { 0x04E2, 0x1402, AC_FAM_EXAR },
    { 0x04E2, 0x1403, AC_FAM_EXAR },
    { 0x04E2, 0x1410, AC_FAM_EXAR },
    { 0x04E2, 0x1411, AC_FAM_EXAR },
    { 0x04E2, 0x1412, AC_FAM_EXAR },
    { 0x04E2, 0x1414, AC_FAM_EXAR },
    { 0x04E2, 0x1420, AC_FAM_EXAR },
    { 0x04E2, 0x1422, AC_FAM_EXAR },
    { 0x04E2, 0x1424, AC_FAM_EXAR },
    { 0, 0, 0 }
};

enum { XR_V141X, XR_B142X, XR_B1411, XR_2280X };
typedef struct XR_REGS {
    AC_U8 Width, Recipient, Write, Read;
    AC_U16 Enable, Flow, Break, Mode, Direction, Set, Clear, Status, TxReset, RxReset, Custom;
} XR_REGS;

/* Linux 6.12 drivers/usb/serial/xr_serial.c, xr_types. */
static const XR_REGS g_Regs[] = {
    { 8,  0, 0, 1, 3, 0x0C, 0x14, 0x1A, 0x1B, 0x1D, 0x1E, 0x1F, 0, 0, 0 },
    { 16, 1, 0, 0, 0, 0x06, 0x0A, 0x0C, 0x0D, 0x0E, 0x0F, 0x10, 0x40, 0x43, 0x60 },
    { 12, 0, 0, 1, 0xC00, 0xC06, 0xC0A, 0xC0C, 0xC0D, 0xC0E, 0xC0F, 0xC10,
                    0xC80, 0xCC0, 0x20D },
    { 16, 0, 5, 5, 0x40, 0x46, 0x4A, 0x4C, 0x4D, 0x4E, 0x4F, 0x50, 0x60, 0x63, 0x81 }
};

/* Linux 6.12 drivers/usb/serial/xr_serial.c, id_table, port_probe and line settings. */
/* Work, before publication. */
static void XrSetup(AC_CHIP *c)
{
    if (c->Pid < 0x1410)
        c->Part = XR_2280X;
    else if (c->Pid >= 0x1420)
        c->Part = XR_B142X;
    else if (c->Pid == 0x1411)
        c->Part = XR_B1411;
    else
        c->Part = XR_V141X;
    c->Channel = (AC_U8)(c->Part == XR_V141X ? c->Iface / 2 : c->Iface);
    Limits(&c->Limits, c->Part == XR_V141X ? 46 : 1,
           c->Part == XR_V141X ? 48000000UL : 0xFFFFFFFFUL,
           c->Part == XR_B142X ? DB_5_TO_8 : DB(7) | DB(8), SB_1 | SB_2, PAR_ALL);
}

/* Linux 6.12 drivers/usb/serial/xr_serial.c, set_reg_uart and set_reg_um. */
/* Work, with exclusive access before publication or the port lock held. */
static int XrWrite(const AC_CHIP *c, AC_SETUP *s, AC_U16 reg, AC_U16 value)
{
    const XR_REGS *r = &g_Regs[c->Part];
    return Send(s, (AC_U8)(T_VENDOR_DEV_OUT | r->Recipient), r->Write,
                value, (AC_U16)((c->Channel << 8) | reg), 0);
}

/* Linux 6.12 drivers/usb/serial/xr_serial.c, set_reg_um. */
/* Work, with exclusive access before publication or the port lock held. */
static int XrUm(const AC_CHIP *c, AC_SETUP *s, AC_U16 reg, AC_U16 value)
{
    return Send(s, T_VENDOR_DEV_OUT, 0, value, (AC_U16)(0x400 | (reg + c->Channel)), 0);
}

/* Linux 6.12 drivers/usb/serial/xr_serial.c, uart_enable and uart_disable. */
/* Work, port lock held. */
static int XrEnable(const AC_CHIP *c, AC_SETUP *s, AC_U32 step)
{
    const XR_REGS *r = &g_Regs[c->Part];
    if (c->Part == XR_V141X) {
        if (step == 0) return XrUm(c, s, 0x10, 1);
        if (step == 1) return XrWrite(c, s, r->Enable, 3);
        if (step == 2) return XrUm(c, s, 0x10, 3);
    } else if (step == 0)
        return XrWrite(c, s, r->Enable, 3);
    return AC_STEP_DONE;
}

/* Linux 6.12 drivers/usb/serial/xr_serial.c, uart_disable. */
/* Work, port lock held. */
static int XrDisable(const AC_CHIP *c, AC_SETUP *s, AC_U32 step)
{
    if (step == 0) return XrWrite(c, s, g_Regs[c->Part].Enable, 0);
    if (step == 1 && c->Part == XR_V141X) return XrUm(c, s, 0x10, 0);
    return AC_STEP_DONE;
}

/* Linux 6.12 drivers/usb/serial/xr_serial.c, xr21v141x_txrx_clk_masks. */
static const AC_U16 g_ClockMasks[][3] = {
    { 0x000, 0x000, 0x000 },
    { 0x000, 0x000, 0x000 },
    { 0x100, 0x000, 0x100 },
    { 0x020, 0x400, 0x020 },
    { 0x010, 0x100, 0x010 },
    { 0x208, 0x040, 0x208 },
    { 0x104, 0x820, 0x108 },
    { 0x844, 0x210, 0x884 },
    { 0x444, 0x110, 0x444 },
    { 0x122, 0x888, 0x224 },
    { 0x912, 0x448, 0x924 },
    { 0x492, 0x248, 0x492 },
    { 0x252, 0x928, 0x292 },
    { 0x94a, 0x4a4, 0xa52 },
    { 0x52a, 0xaa4, 0x54a },
    { 0xaaa, 0x954, 0x4aa },
    { 0xaaa, 0x554, 0xaaa },
    { 0x555, 0xad4, 0x5aa },
    { 0xb55, 0xab4, 0x55a },
    { 0x6b5, 0x5ac, 0xb56 },
    { 0x5b5, 0xd6c, 0x6d6 },
    { 0xb6d, 0xb6a, 0xdb6 },
    { 0x76d, 0x6da, 0xbb6 },
    { 0xedd, 0xdda, 0x76e },
    { 0xddd, 0xbba, 0xeee },
    { 0x7bb, 0xf7a, 0xdde },
    { 0xf7b, 0xef6, 0x7de },
    { 0xdf7, 0xbf6, 0xf7e },
    { 0x7f7, 0xfee, 0xefe },
    { 0xfdf, 0xfbe, 0x7fe },
    { 0xf7f, 0xefe, 0xffe },
    { 0xfff, 0xffe, 0xffd },
};

/* Linux 6.12 drivers/usb/serial/xr_serial.c, xr21v141x_set_baudrate
   and xr21v141x_set_line_settings. */
/* Work, port lock held. */
static int XrFractional(const AC_CHIP *c, const AC_U8 *data, AC_U32 step, AC_SETUP *s)
{
    AC_LC lc;
    AC_U32 divisor;
    const AC_U16 *mask;
    AC_U16 rx;
    Lc(data, &lc);
    if (lc.Rate < 46) lc.Rate = 46;
    if (lc.Rate > 48000000UL) lc.Rate = 48000000UL;
    divisor = 48000000UL / lc.Rate;
    mask = g_ClockMasks[(1536000000UL / lc.Rate) & 31];
    rx = mask[(divisor & 1) ? 2 : 1];
    if (step < 3)
        return XrWrite(c, s, (AC_U16)(4 + step), (AC_U8)(divisor >> (8 * step)));
    switch (step) {
    case 3: return XrWrite(c, s, 7, (AC_U8)mask[0]);
    case 4: return XrWrite(c, s, 8, (AC_U8)(mask[0] >> 8));
    case 5: return XrWrite(c, s, 9, (AC_U8)rx);
    case 6: return XrWrite(c, s, 10, (AC_U8)(rx >> 8));
    case 7: return XrWrite(c, s, 11, (AC_U16)(lc.Bits | (lc.Parity << 4) | (lc.Stop ? 0x80 : 0)));
    }
    return AC_STEP_DONE;
}

/* Linux 6.12 drivers/usb/serial/xr_serial.c, xr_cdc_set_line_coding. */
/* Work, port lock held. */
static int XrCdcLine(const AC_CHIP *c, const AC_U8 *data, AC_SETUP *s)
{
    unsigned i;
    Send(s, T_CLASS_IF_OUT, 0x20, 0, c->Iface, 7);
    for (i = 0; i < 7; i++)
        s->Data[i] = data[i];
    return AC_STEP_SEND;
}

/* Linux 6.12 drivers/usb/serial/xr_serial.c, xr_set_termios and xr_set_flow_mode.
   The engine runs XON/XOFF itself. Disable the UART while changing its format
   or hardware flow, then re-enable it even after a failed register write. */
/* Work, port lock held. */
static int XrConfigure(AC_CHIP *c, AC_U32 op, AC_U32 value, const AC_U8 *data,
                       AC_U32 *step, int ok, AC_SETUP *s)
{
    const XR_REGS *r = &g_Regs[c->Part];
    AC_U32 disable = c->Part == XR_V141X ? 2 : 1;
    AC_U32 end = disable + (op == UCOP_FLOW ? 2 : (c->Part == XR_V141X ? 8 : 1));
    AC_U32 at;
    AC_U32 enable = c->Part == XR_V141X ? 3 : 1;
    AC_U32 recovery = end + enable + 1;

    /* A failed re-enable cannot be hidden by subsequent writes. After a
       settings failure, re-enable if possible but retire the partial session. */
    if (*step && !ok) {
        if (*step > end)
            return AC_STEP_FAIL;
        *step = recovery;
    }
    if (*step >= recovery) {
        if (*step == recovery + enable)
            return AC_STEP_FAIL;
        return XrEnable(c, s, *step - recovery);
    }
    if (*step < disable)
        return XrDisable(c, s, *step);
    if (*step >= end)
        return XrEnable(c, s, *step - end);
    at = *step - disable;
    if (op == UCOP_FLOW) {
        if (at == 0) {
            SetFlow(c, value);
            return XrWrite(c, s, r->Flow, (AC_U16)(BothFlow(c) ? 1 : 0));
        }
        return XrWrite(c, s, r->Mode, (AC_U16)((c->Part == XR_B142X ? 0x300 : 0) |
                                                (BothFlow(c) ? 1 : 0)));
    }
    if (c->Part == XR_V141X)
        return XrFractional(c, data, at, s);
    return XrCdcLine(c, data, s);
}

/* Linux 6.12 drivers/usb/serial/xr_serial.c, xr_port_probe, gpio_init, open,
   close, break_ctl, tiocmget and tiocmset_port. */
/* Work, with exclusive access before publication or the port lock held. */
static int XrStep(AC_CHIP *c, AC_U32 op, AC_U32 value, const AC_U8 *data,
                  AC_U32 *step, int ok, const AC_U8 *in, AC_U32 len,
                  AC_SETUP *s, AC_U16 *state)
{
    const XR_REGS *r = &g_Regs[c->Part];
    AC_U16 pins;
    switch (op) {
    case AC_OP_INIT:
        if (*step && !ok) return AC_STEP_FAIL;
        if (*step == 0) {
            if (r->Custom) return XrWrite(c, s, r->Custom, 1);
            *step = 1;
        }
        if (*step == 1) return XrWrite(c, s, r->Mode, (AC_U16)(c->Part == XR_B142X ? 0x300 : 0));
        if (*step == 2) return XrWrite(c, s, r->Direction, 0x28);
        if (*step == 3) return XrWrite(c, s, r->Set, 0x28);
        break;
    case AC_OP_OPEN:
        if (*step && !ok) {
            if (*step <= 5) {
                *step = 5;
                return XrDisable(c, s, 0);
            }
        }
        if (*step == 6)
            return c->Part == XR_V141X ? XrDisable(c, s, 1) : AC_STEP_FAIL;
        if (*step == 7) return AC_STEP_FAIL;
        if (*step == 0)
            return c->Part == XR_V141X ? XrUm(c, s, 0x1C, 1) : XrWrite(c, s, r->TxReset, 1);
        if (*step == 1)
            return c->Part == XR_V141X ? XrUm(c, s, 0x18, 1) : XrWrite(c, s, r->RxReset, 1);
        return XrEnable(c, s, *step - 2);
    case AC_OP_CLOSE: return XrDisable(c, s, *step);
    case UCOP_LINE_CODING:
    case UCOP_FLOW:
        return XrConfigure(c, op, value, data, step, ok, s);
    case UCOP_CONTROL:
        pins = (AC_U16)(((value & 1) ? 8 : 0) | ((value & 2) ? 0x20 : 0));
        if (*step == 0 && pins)
            return XrWrite(c, s, r->Clear, pins);
        if (*step <= 1 && pins != 0x28) {
            *step = 1;
            return XrWrite(c, s, r->Set, (AC_U16)(0x28 ^ pins));
        }
        break;
    case UCOP_BREAK:
        if (*step == 0)
            return XrWrite(c, s, r->Break, (AC_U16)(value ? (1UL << r->Width) - 1 : 0));
        break;
    case AC_OP_POLL:
        if (*step == 0)
            return Send(s, (AC_U8)(T_VENDOR_DEV_IN | r->Recipient), r->Read, 0,
                        (AC_U16)((c->Channel << 8) | r->Status), (AC_U16)(r->Width == 8 ? 1 : 2));
        if (*step == 1 && ok && len == (AC_U32)(r->Width == 8 ? 1 : 2)) {
            *state = (AC_U16)(((in[0] & 1) ? 0 : AC_SS_RING) |
                             ((in[0] & 2) ? 0 : AC_SS_DCD) |
                             ((in[0] & 4) ? 0 : AC_SS_DSR) |
                             ((in[0] & 0x10) ? AC_SS_NOCTS : 0));
            return AC_STEP_STATE;
        }
        break;
    }
    return AC_STEP_DONE;
}

/* Linux 6.12 drivers/usb/serial/xr_serial.c, xr_set_flow_mode. */
/* Any context, with stable inputs. */
static AC_U32 XrFlow(const AC_CHIP *c)
{
    (void)c;
    return UCIF_CAP_FLOW | UCIF_CAP_CTSNOW | UCIF_CAP_PAIRFLOW;
}

const RDCUSR_MODULE RdcuSrExar = {
    AC_FAM_EXAR, 0, 1, AC_PORT_CDC_UNION, g_Ids, XrSetup, XrStep,
    0, 0, 0, XrFlow, 0, 0, 0, 0, 0, 0, 0
};
