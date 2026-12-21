/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */
#include "rdcusrmd.h"

/* Linux 6.12 drivers/usb/serial/mos7840.c and mos7720.c, id_table. */
static const AC_ID g_Ids78[] = {
    { 0x9710, 0x7840, AC_FAM_MCS78 },
    { 0x9710, 0x7820, AC_FAM_MCS78 },
    { 0x9710, 0x7843, AC_FAM_MCS78 },
    { 0x0557, 0x2011, AC_FAM_MCS78 },
    { 0x0557, 0x7820, AC_FAM_MCS78 },
    { 0x110A, 0x2210, AC_FAM_MCS78 },
    { 0, 0, 0 }
};
static const AC_ID g_Ids77[] = {
    { 0x9710, 0x7720, AC_FAM_MCS77 },
    { 0, 0, 0 }
};
static const AC_ID g_Ids7715[] = {
    { 0x9710, 0x7715, AC_FAM_MCS7715 },
    { 0, 0, 0 }
};

/* The second 7820 connector uses the endpoint Linux addresses in open/write,
   including that endpoint's own packet size. Any context. */
static int Mos7820Endpoint(const AC_ENDPOINT *eps, int count)
{
    int i;
    for (i = 0; i < count; i++)
        if (eps[i].Address == eps[1].Address + 2)
            return i;
    return -1;
}

/* Linux 6.12 mos7840_calc_num_ports and mos77xx_calc_num_ports. Any context. */
static int MosLayout(AC_U16 pid, const AC_PORT_LAYOUT *layout, AC_FUNC *out, int max)
{
    int count, pairs, i, secondIn = 1, secondOut = 1;

    switch (pid) {
    case 0x2011:
    case 0x7840: count = 4; break;
    case 0x7843: count = 3; break;
    case 0x2210: pid = 0x7820; /* fall through */
    case 0x7820:
    case 0x7720: count = 2; break;
    case 0x7715: count = 1; break;
    default: return -1;
    }
    pairs = pid == 0x7715 ? 2 : count;
    if (max < count || layout->NumIn < pairs || layout->NumOut < pairs)
        return -1;
    if (pid == 0x7820) {
        secondIn = Mos7820Endpoint(layout->In, layout->NumIn);
        secondOut = Mos7820Endpoint(layout->Out, layout->NumOut);
        if (secondIn <= 0 || secondOut <= 0)
            return -1;
    }
    for (i = 0; i < count; i++) {
        AC_FUNC *f = &out[i];
        int pair = pid == 0x7715 ? 1 : i;
        const AC_ENDPOINT *bi = &layout->In[pair == 1 ? secondIn : pair];
        const AC_ENDPOINT *bo = &layout->Out[pair == 1 ? secondOut : pair];

        f->CommIf = f->DataIf = layout->Interface;
        f->CommAlt = f->DataAlt = 0;
        f->BulkIn = bi->Address;
        f->BulkOut = bo->Address;
        f->InMax = bi->Max;
        f->OutMax = bo->Max;
        f->NotifyEp = layout->Notify.Address;
        f->NotifyInterval = layout->Notify.Interval;
        f->NotifyMax = layout->Notify.Max;
        f->Caps = AC_CAP_LINE | AC_CAP_BREAK;
        f->Flags = AC_F_COMBINED | AC_F_SHARED_NOTIFY;
        f->PortIndex = (AC_U8)i;
        f->UartSelector = (AC_U8)(pid == 0x7820 && i == 1 ? 3 :
                                 i + (pid == 0x7720 || pid == 0x7715 ? 2 : 1));
    }
    return count;
}

/* Linux 6.12 drivers/usb/serial/mos7840.c, calc_baud_rate_divisor;
   Linux 6.12 drivers/usb/serial/mos7720.c, calc_baud_rate_divisor. */
/* Work, before publication. */
static void MosSetup(AC_CHIP *c)
{
    c->Channel = (AC_U8)(c->Family == AC_FAM_MCS78 ? 1 : 2);
    c->UartLcr = 3;
    UartLimits(&c->Limits, 50, c->Channel == 1 ? 3145728UL : 115200UL, PAR_ALL);
    if (c->Channel == 2)
        c->Limits.MinOtherBaud = 76;
}

/* Linux 6.12 drivers/usb/serial/mos7840.c, set_uart_reg and set_reg_sync;
   Linux 6.12 drivers/usb/serial/mos7720.c, write_mos_reg. */
/* Work, with exclusive access before publication or the port lock held. */
static int MosWrite(AC_SETUP *s, AC_U8 channel, AC_U8 reg, AC_U8 val)
{
    return Send(s, T_VENDOR_DEV_OUT, 0x0E, (AC_U16)((channel << 8) | val), reg, 0);
}

/* Linux 6.12 drivers/usb/serial/mos7840.c, get_uart_reg and get_reg_sync;
   Linux 6.12 drivers/usb/serial/mos7720.c, read_mos_reg. */
/* Work, with exclusive access before publication or the port lock held. */
static int MosRead(AC_SETUP *s, AC_U8 channel, AC_U8 reg)
{
    return Send(s, T_VENDOR_DEV_IN, 0x0D, (AC_U16)(channel << 8), reg, 1);
}

/* Indexed by physical UART selector minus one, including the 7820's hole. */
static const AC_U8 MosSp[] = { 0, 8, 0x0A, 0x0C };
static const AC_U8 MosControl[] = { 1, 9, 0x0B, 0x0D };
static const AC_U8 MosDcr[] = { 4, 0x16, 0x19, 0x1C };

/* Linux 6.12 mos7840.c, attach and port_probe. Work, before publication or
   with the instance's control worker quiesced. */
static int MosInitShared(AC_CHIP *c, AC_U32 step, int ok, AC_SETUP *s)
{
    if (c->Family != AC_FAM_MCS78)
        return AC_STEP_DONE;
    if (step && !ok)
        return AC_STEP_FAIL;
    switch (step) {
    case 0: return MosWrite(s, 0, 0x3E, 0x0F);
    case 1: return MosWrite(s, 0, 3, 0);
    case 2: return MosWrite(s, 0, 2, 0x20);
    }
    return AC_STEP_DONE;
}

/* Work, before publication or with the instance's control worker quiesced. */
static int MosInit(AC_CHIP *c, AC_U32 step, int ok, const AC_U8 *in, AC_U32 len, AC_SETUP *s)
{
    static const AC_U8 vals[] = { 1, 5, 0x24 };
    AC_U8 uart = (AC_U8)(c->Channel - 1);

    if (c->Family != AC_FAM_MCS78)
        return AC_STEP_DONE;
    if (step && !ok)
        return AC_STEP_FAIL;
    if (!step) return MosRead(s, 0, MosControl[uart]);
    if (step == 1)
        return len == 1 ? MosWrite(s, 0, MosControl[uart], (AC_U8)(in[0] | 0x0C)) : AC_STEP_FAIL;
    if (step - 2 < sizeof(vals))
        return MosWrite(s, 0, (AC_U8)(MosDcr[uart] + step - 2), vals[step - 2]);
    if (step == 5) return MosWrite(s, c->Channel, 7, 0);
    if (step == 6) return MosWrite(s, 0, (AC_U8)(0x3A + uart), 0xFF);
    return AC_STEP_DONE;
}

/* Linux 6.12 drivers/usb/serial/mos7840.c, open;
   Linux 6.12 drivers/usb/serial/mos7720.c, open. */
/* Work, port lock held. */
static int MosOpen(AC_CHIP *c, AC_U32 *step, int ok, const AC_U8 *in, AC_U32 len, AC_SETUP *s)
{
    AC_U8 ch = c->Channel;
    if (*step && !ok) {
        if (c->UartDlab && *step != 31) {
            *step = 30;
            return MosWrite(s, ch, 3, c->UartLcr);
        }
        return AC_STEP_FAIL;
    }
    if (*step == 31) {
        c->UartDlab = 0;
        return AC_STEP_FAIL;
    }
    if (c->Family == AC_FAM_MCS78) {
        switch (*step) {
        case 0:
            c->UartMsr = 0;
            return MosRead(s, 0, MosSp[ch - 1]);
        case 1:
            if (len != 1) return AC_STEP_FAIL;
            c->UartAux = (AC_U8)(in[0] & 0x7F);
            return MosWrite(s, 0, MosSp[ch - 1], (AC_U8)(c->UartAux | 0x80));
        case 2: return MosWrite(s, 0, MosSp[ch - 1], c->UartAux);
        case 3: return MosRead(s, 0, MosControl[ch - 1]);
        case 4:
            if (len != 1) return AC_STEP_FAIL;
            c->UartAux = (AC_U8)(in[0] | 0x0C);
            return MosWrite(s, 0, MosControl[ch - 1], (AC_U8)(c->UartAux | 0x20));
        }
    } else {
        switch (*step) {
        case 0:
            c->UartMsr = 0;
            return MosRead(s, ch, 5);
        case 1:
            if (len != 1) return AC_STEP_FAIL;
            *step = 2;
            return MosWrite(s, 0, (AC_U8)(ch - 1), 2);
        case 3: return MosWrite(s, ch, 1, 0);
        case 4:
            *step = 5;
            return MosWrite(s, ch, 2, 0);
        case 6: return MosWrite(s, ch, 2, 0xCF);
        case 7:
            c->UartLcr = 3;
            return MosWrite(s, ch, 3, c->UartLcr);
        case 8: return MosWrite(s, ch, 4, 0x0B);
        /* SP control is shared, even with a UART selector in wValue. */
        case 9: return MosRead(s, 0, 8);
        case 10:
            if (len != 1) return AC_STEP_FAIL;
            return MosWrite(s, 0, 8, (AC_U8)(in[0] | (ch - 1)));
        case 11:
            c->UartDlab = 1;
            return MosWrite(s, ch, 3, 0x83);
        case 12: return MosWrite(s, ch, 0, 12);
        case 13: return MosWrite(s, ch, 1, 0);
        case 14: return MosWrite(s, ch, 3, c->UartLcr);
        case 15:
            c->UartDlab = 0;
            return MosWrite(s, ch, 1, 0x0C);
        }
        return AC_STEP_DONE;
    }
    switch (*step) {
    case 5: return MosWrite(s, ch, 1, 0);
    case 6: return MosWrite(s, ch, 2, 0);
    case 7: return MosWrite(s, ch, 2, 0xCF);
    case 8:
        c->UartLcr = 3;
        return MosWrite(s, ch, 3, c->UartLcr);
    case 9: return MosWrite(s, ch, 4, 0x0B);
    case 10:
        c->UartDlab = 1;
        return MosWrite(s, ch, 3, (AC_U8)(c->UartLcr | 0x80));
    case 11: return MosWrite(s, ch, 0, 12);
    case 12: return MosWrite(s, ch, 1, 0);
    case 13: return MosWrite(s, ch, 3, c->UartLcr);
    case 14:
        c->UartDlab = 0;
        return MosRead(s, 0, MosSp[ch - 1]);
    case 15:
        if (len != 1) return AC_STEP_FAIL;
        c->LinePending = (AC_U8)(in[0] & ~0x0C);
        return MosWrite(s, 0, MosSp[ch - 1], (AC_U8)(in[0] | 0x0C));
    case 16: return MosWrite(s, 0, MosSp[ch - 1], c->LinePending);
    case 17: return MosWrite(s, ch, 1, 0x0C);
    case 18: return MosWrite(s, 0, MosControl[ch - 1], (AC_U8)((c->UartAux & ~0x20) | 0x10));
    }
    return AC_STEP_DONE;
}

/* Linux 6.12 drivers/usb/serial/mos7720.c, divisor_table and calc_baud_rate_divisor. */
/* Any context, with stable inputs. */
static AC_U16 Mos77Divisor(AC_U32 rate)
{
    static const AC_U32 rates[] = {
        50, 110, 150, 300, 600, 1200, 1800, 2400, 4800,
        7200, 9600, 19200, 38400, 57600, 115200
    };
    unsigned i;
    if (rate == 134)
        return 857;
    for (i = 0; i < sizeof(rates) / sizeof(*rates); i++)
        if (rates[i] == rate)
            return (AC_U16)(115200 / rate);
    if (rate <= 75)
        return 0;
    return (AC_U16)((230400 + rate / 2) / rate);
}

/* Linux 6.12 drivers/usb/serial/mos7840.c, send_cmd_write_baud_rate;
   Linux 6.12 drivers/usb/serial/mos7720.c, send_cmd_write_baud_rate. */
/* Work, port lock held. */
static int MosLine(AC_CHIP *c, const AC_U8 *data, AC_U32 *step, int ok,
                   const AC_U8 *in, AC_U32 len, AC_SETUP *s)
{
    static const AC_U32 clocks[] = { 115200, 230400, 403200, 460800,
                                    806400, 921600, 1572864, 3145728 };
    AC_LC lc;
    AC_U16 divisor;
    AC_U8 ch = c->Channel;
    AC_U32 at = *step;
    unsigned clk = 0;
    Lc(data, &lc);
    if (c->Family == AC_FAM_MCS78) {
        if (at == 0) return MosRead(s, 0, MosSp[ch - 1]);
        while (clk + 1 < sizeof(clocks) / sizeof(*clocks) && lc.Rate > clocks[clk])
            clk++;
        if (at == 1)
            return ok && len == 1 ? MosWrite(s, 0, MosSp[ch - 1], (AC_U8)((in[0] & 0x8F) | (clk << 4))) : AC_STEP_FAIL;
        divisor = (AC_U16)(clocks[clk] / (lc.Rate ? lc.Rate : 9600));
        at -= 2;
    } else
        divisor = Mos77Divisor(lc.Rate);
    if (!divisor)
        return AC_STEP_DONE;
    if (*step == 9) {
        if (ok)
            c->UartDlab = 0;
        return AC_STEP_FAIL;
    }
    if (c->UartDlab && *step && !ok) {
        *step = 8;
        return MosWrite(s, ch, 3, c->UartLcr);
    }
    if (*step && !ok)
        return AC_STEP_FAIL;
    switch (at) {
    case 0:
        c->UartDlab = 1;
        c->UartLcr = (AC_U8)(AcChipUartLcr(&lc) | (c->UartLcr & 0x40));
        return MosWrite(s, ch, 3, (AC_U8)(c->UartLcr | 0x80));
    case 1: return MosWrite(s, ch, 0, (AC_U8)divisor);
    case 2: return MosWrite(s, ch, 1, (AC_U8)(divisor >> 8));
    case 3: return MosWrite(s, ch, 3, c->UartLcr);
    }
    c->UartDlab = 0;
    return AC_STEP_DONE;
}

/* Linux 6.12 drivers/usb/serial/mos7840.c, change_port_settings and tiocmset;
   Linux 6.12 drivers/usb/serial/mos7720.c, change_port_settings and tiocmset. */
/* Work, port lock held. */
static int MosLines(AC_CHIP *c, AC_SETUP *s)
{
    return MosWrite(s, c->Channel, 4, (AC_U8)(8 | LineBits(c) | (BothFlow(c) ? 0x20 : 0)));
}

/* Linux 6.12 drivers/usb/serial/mos7840.c and mos7720.c, break, close and tiocmget. */
/* Work, with exclusive access before publication or the port lock held. */
static int MosStep(AC_CHIP *c, AC_U32 op, AC_U32 value, const AC_U8 *data,
                   AC_U32 *step, int ok, const AC_U8 *in, AC_U32 len,
                   AC_SETUP *s, AC_U16 *state)
{
    AC_U8 ch = c->Channel;
    if (c->UartDlab && (op == AC_OP_OPEN || op == AC_OP_CLOSE)) {
        if (*step == 0) {
            *step = 32;
            return MosWrite(s, ch, 3, c->UartLcr);
        }
        if (*step == 33) {
            if (!ok) return AC_STEP_FAIL;
            c->UartDlab = 0;
            *step = 0;
        }
    }
    switch (op) {
    case AC_OP_INIT_SHARED: return MosInitShared(c, *step, ok, s);
    case AC_OP_INIT: return MosInit(c, *step, ok, in, len, s);
    case AC_OP_OPEN: return MosOpen(c, step, ok, in, len, s);
    case UCOP_LINE_CODING: return MosLine(c, data, step, ok, in, len, s);
    case UCOP_CONTROL:
        if (*step == 0) {
            SetLines(c, value);
            return MosLines(c, s);
        }
        break;
    case UCOP_FLOW:
        if (*step == 0) {
            SetFlow(c, value);
            return MosLines(c, s);
        }
        /* Disabling flow only needs MCR. Keep the other port's SP bits. */
        if (*step == 1 && c->Family != AC_FAM_MCS78 && BothFlow(c) && ok)
            return MosRead(s, 0, 8);
        if (*step == 2 && ok && len == 1)
            return MosWrite(s, 0, 8, (AC_U8)(in[0] | (ch == 3 ? 1 : 2)));
        break;
    case UCOP_BREAK:
        if (*step == 0) {
            c->UartLcr = (AC_U8)((c->UartLcr & ~0x40) | (value ? 0x40 : 0));
            return MosWrite(s, ch, 3, c->UartLcr);
        }
        break;
    case AC_OP_CLOSE:
        if (*step == 0) return MosWrite(s, ch, 4, 0);
        if (*step == 1) return MosWrite(s, ch, 1, 0);
        if (*step == 2 && (c->UartLcr & 0x40)) {
            c->UartLcr &= (AC_U8)~0x40;
            return MosWrite(s, ch, 3, c->UartLcr);
        }
        break;
    case AC_OP_POLL_MSR:
        if (*step == 0) return MosRead(s, ch, 6);
        if (ok && len == 1) {
            c->UartMsr = in[0];
            *state = AcChipUartState(c->UartMsr, 0);
            return AC_STEP_STATE;
        }
        break;
    case AC_OP_POLL_LSR:
        if (*step == 0) return MosRead(s, ch, 5);
        if (ok && len == 1) {
            *state = AcChipUartState(c->UartMsr, in[0]);
            return AC_STEP_STATE;
        }
        break;
    case AC_OP_POLL:
        if (*step == 0) return MosRead(s, ch, 6);
        if (*step == 1) {
            if (ok && len == 1) c->UartMsr = in[0];
            return MosRead(s, ch, 5);
        }
        if (*step == 2) {
            *state = AcChipUartState(c->UartMsr, (AC_U8)(ok && len == 1 ? in[0] : 0));
            return AC_STEP_STATE;
        }
        break;
    }
    return AC_STEP_DONE;
}

/* Linux 6.12 drivers/usb/serial/mos7840.c and mos7720.c, change_port_settings. */
/* Any context, with stable inputs. */
static AC_U32 MosFlow(const AC_CHIP *c)
{
    (void)c;
    return UCIF_CAP_FLOW | UCIF_CAP_CTSNOW | UCIF_CAP_PAIRFLOW;
}

/* Linux 6.12 mos7720.c, the two interrupt callbacks. The MCS78 wire
   format is unknown, so request both UART registers on every hint. */
/* Deferred or work, with the instance host lock held for session
   validation and access to the shared status packet. */
static int MosNotify(AC_CHIP *c, const AC_U8 *buf, AC_U32 len, AC_U32 *off, AC_U16 *reason)
{
    AC_U8 iir;
    if (*off != 0 || len == 0)
        return 0;
    *off = len;
    if (c->Family == AC_FAM_MCS78) {
        *reason = AC_POLL_MSR | AC_POLL_LSR;
        return AC_NOTIFY_POLL;
    }
    if (len != 4)
        return 0;
    iir = buf[c->Family == AC_FAM_MCS7715 ? 0 : 5 - c->Channel];
    switch (iir & 0x0F) {
    case 0: *reason = AC_POLL_MSR; return AC_NOTIFY_POLL;
    case 6: *reason = AC_POLL_LSR; return AC_NOTIFY_POLL;
    }
    return 0;
}

/* Any context. Both Linux open paths clear the serial bulk halts. */
static int MosResetsPipes(const AC_CHIP *c)
{
    (void)c;
    return 1;
}

/* Use the engine's bulk transfer size. The reference driver's 32-byte
   buffers do not specify an endpoint or device transfer limit. */
const RDCUSR_MODULE RdcuSrMcs78 = {
    AC_FAM_MCS78, 0, 1, 0, g_Ids78, MosSetup, MosStep,
    0, 0, MosNotify, MosFlow, MosResetsPipes, 0, 0, 0, 0, 0, MosLayout
};
const RDCUSR_MODULE RdcuSrMcs77 = {
    AC_FAM_MCS77, 0, 1, 0, g_Ids77, MosSetup, MosStep,
    0, 0, MosNotify, MosFlow, MosResetsPipes, 0, 0, 0, 0, 0, MosLayout
};
const RDCUSR_MODULE RdcuSrMcs7715 = {
    AC_FAM_MCS7715, 0, 1, 0, g_Ids7715, MosSetup, MosStep,
    0, 0, MosNotify, MosFlow, MosResetsPipes, 0, 0, 0, 0, 0, MosLayout
};
