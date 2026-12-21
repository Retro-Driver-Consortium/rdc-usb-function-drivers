/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * rdcusrch.c - the step generator's frame, CDC-ACM's control requests and the
 * look-up of the modules built in (rdcusrch.h, rdcusrmd.h).
 *
 * From usb-wdm-free's src/serial/usbcom (commit 8f8ad83) by the range map
 * scripts/arrival-serial/serial-ranges.json; section numbers of "the design"
 * are those of usb-wdm-free's docs/design/serial.md.
 *
 * The facts (ids, request codes, register values and masks, bit positions,
 * rate encodings and limits) are those the design lists from Linux 6.12's
 * drivers/usb/serial; from its GPL-2.0-only files only facts are taken.
 * It calls nothing but the modules' functions.
 *
 * Copyright (C) 2026 Yeo Kheng Meng
 */
#include "rdcusrch.h"
#include "rdcusrmd.h"

static AC_U16 Le16(const AC_U8 *p) { return (AC_U16)(p[0] | (p[1] << 8)); }
AC_U32 Le32(const AC_U8 *p)
{
    return (AC_U32)p[0] | ((AC_U32)p[1] << 8) | ((AC_U32)p[2] << 16) | ((AC_U32)p[3] << 24);
}
void Put32(AC_U8 *p, AC_U32 v)
{
    p[0] = (AC_U8)v; p[1] = (AC_U8)(v >> 8); p[2] = (AC_U8)(v >> 16); p[3] = (AC_U8)(v >> 24);
}

/* ---- the family table ---------------------------------------------------- */

const RDCUSR_MODULE *RdcuSrModule(int family)
{
    int i;
    for (i = 0; RdcuSrModules[i] != 0; i++)
        if (RdcuSrModules[i]->Family == family)
            return RdcuSrModules[i];
    return 0;
}

int AcChipFamily(AC_U16 vid, AC_U16 pid)
{
    int i, n;
    for (n = 0; RdcuSrModules[n] != 0; n++) {
        const AC_ID *g_Ids = RdcuSrModules[n]->Ids;
        for (i = 0; g_Ids[i].Vid; i++)
            if (g_Ids[i].Vid == vid && g_Ids[i].Pid == pid)
                return g_Ids[i].Family;
    }
    return AC_FAM_CDC;
}

/* ---- limits ---------------------------------------------------------------- */

void Limits(UCIF_LIMITS *l, AC_U32 lo, AC_U32 hi, AC_U32 bits, AC_U32 stops, AC_U32 par)
{
    l->MinBaud = lo;
    l->MaxBaud = hi;
    l->DataBits = bits;
    l->StopBits = stops;
    l->Parity = par;
    l->Max56Baud = 0;
    l->MinOtherBaud = 0;
}

/* Work, before the port is published. */
void UartLimits(UCIF_LIMITS *l, AC_U32 lo, AC_U32 hi, AC_U32 par)
{
    Limits(l, lo, hi, DB_5_TO_8, SB_1 | SB_15 | SB_2 | UCIF_STOP_UART, par);
}

void AcChipSetup(AC_CHIP *c, int family, const AC_U8 *dev, AC_U8 iface, AC_U16 inMax)
{
    AC_U8 *p = (AC_U8 *)c;
    const RDCUSR_MODULE *m = RdcuSrModule(family);
    AC_U32 i;
    for (i = 0; i < sizeof(*c); i++)
        p[i] = 0;
    c->Family = (AC_U8)family;
    c->Iface = iface;
    c->InMax = (AC_U16)(inMax ? inMax : 64);
    c->DevClass = dev[4];
    c->MaxPacket0 = dev[7];
    c->SerialIndex = dev[16];
    c->BcdUsb = Le16(dev + 2);
    c->Pid = Le16(dev + 10);
    c->BcdDevice = Le16(dev + 12);
    c->Flags = AC_CF_DTR | AC_CF_RTS;
    c->FtData = 8;                              /* 8N1 */
    if (m != 0) {
        m->Setup(c);
        return;
    }
    Limits(&c->Limits, 1, 0xFFFFFFFFUL, DB_5_TO_8 | DB(16), SB_1 | SB_15 | SB_2, PAR_ALL);
}

int AcChipFindPorts(int family, AC_U16 pid, const AC_U8 *cfg, AC_U32 len, AC_FUNC *out, int max)
{
    const RDCUSR_MODULE *m = RdcuSrModule(family);
    if (m != 0 && m->Layout != 0) {
        AC_PORT_LAYOUT layout;
        if (AcReadPortLayout(cfg, len, &layout) < 0)
            return -1;
        return m->Layout(pid, &layout, out, max);
    }
    if (m != 0 && (m->PortFlags & AC_PORT_CDC_UNION)) {
        int i, n = AcFindFunctions(cfg, len, AC_Q_REQUIRE_UNION, out, max);
        for (i = 0; i < n; i++) {
            out[i].Caps = AC_CAP_LINE | AC_CAP_BREAK;
            out[i].NotifyEp = 0;
            out[i].NotifyMax = 0;
            out[i].NotifyInterval = 0;
        }
        return n;
    }
    return AcFindVendorPortsEx(cfg, len, m != 0 && m->NotifyFromFirst,
                              m != 0 ? m->PortFlags : 0, out, max);
}

int AcChipPolls(const AC_CHIP *c)
{
    const RDCUSR_MODULE *m = RdcuSrModule(c->Family);
    return m != 0 && m->Polls;
}

AC_U32 AcChipFlowCaps(const AC_CHIP *c)
{
    const RDCUSR_MODULE *m = RdcuSrModule(c->Family);
    return m != 0 && m->FlowCaps != 0 ? m->FlowCaps(c) : 0;
}

int AcChipResetsPipes(const AC_CHIP *c)
{
    const RDCUSR_MODULE *m = RdcuSrModule(c->Family);
    return m != 0 && m->ResetsPipes != 0 ? m->ResetsPipes(c) : 0;
}

int AcChipBreak(const AC_CHIP *c)
{
    const RDCUSR_MODULE *m = RdcuSrModule(c->Family);
    return m != 0 && m->Break != 0 ? m->Break(c) : 1;
}

/* ---- rates ---------------------------------------------------------------- */

AC_U32 AcChipRate(const AC_CHIP *c, AC_U32 rate)
{
    const RDCUSR_MODULE *m = RdcuSrModule(c->Family);
    if (rate < c->Limits.MinBaud) rate = c->Limits.MinBaud;
    if (rate > c->Limits.MaxBaud) rate = c->Limits.MaxBaud;
    if (m != 0 && m->Rate != 0)
        rate = m->Rate(c, rate);
    return rate;
}

/* ---- the step generator ---------------------------------------------------- */

int Send(AC_SETUP *s, AC_U8 type, AC_U8 req, AC_U16 value, AC_U16 index, AC_U16 len)
{
    AC_U32 i;
    s->Type = type;
    s->Request = req;
    s->Value = value;
    s->Index = index;
    s->Length = len;
    for (i = 0; i < AC_SETUP_MAX; i++)
        s->Data[i] = 0;
    return AC_STEP_SEND;
}

void Lc(const AC_U8 *d, AC_LC *lc)
{
    lc->Rate = Le32(d);
    lc->Stop = d[4];
    lc->Parity = d[5];
    lc->Bits = d[6];
}

void SetLines(AC_CHIP *c, AC_U32 value)
{
    c->Flags &= (AC_U8)~(AC_CF_DTR | AC_CF_RTS);
    if (value & 1) c->Flags |= AC_CF_DTR;
    if (value & 2) c->Flags |= AC_CF_RTS;
}

AC_U16 LineBits(const AC_CHIP *c)
{
    return (AC_U16)(((c->Flags & AC_CF_DTR) ? 1 : 0) | ((c->Flags & AC_CF_RTS) ? 2 : 0));
}

static int StepCdc(AC_CHIP *c, AC_U32 op, AC_U32 value, const AC_U8 *data, AC_U32 *step, int ok,
                   AC_SETUP *s)
{
    AC_U32 i;

    if (op == AC_OP_CLOSE || op == AC_OP_OPEN) {
        /* Cleanup can miss the break end. If it fails at close, the
           next open must try again so break does not outlive its session. */
        if (*step == 0 && (c->Flags & AC_CF_BREAK))
            return Send(s, T_CLASS_IF_OUT, 0x23, 0, c->Iface, 0);
        if (*step == 1 && ok)
            c->Flags &= (AC_U8)~AC_CF_BREAK;
        if (op == AC_OP_CLOSE && *step <= 1 && !(c->Flags & AC_CF_CDC_NO_CONTROL)) {
            *step = 1;
            return Send(s, T_CLASS_IF_OUT, 0x22, 0, c->Iface, 0);
        }
    }
    if (*step == 1 && op == UCOP_BREAK && ok) {
        if ((AC_U16)value) c->Flags |= AC_CF_BREAK;
        else c->Flags &= (AC_U8)~AC_CF_BREAK;
    }
    if (*step > 0)
        return AC_STEP_DONE;
    switch (op) {
    case UCOP_LINE_CODING:
        Send(s, T_CLASS_IF_OUT, 0x20, 0, c->Iface, 7);       /* SET_LINE_CODING */
        for (i = 0; i < 7; i++)
            s->Data[i] = data[i];
        return AC_STEP_SEND;
    case UCOP_CONTROL:
        if (c->Flags & AC_CF_CDC_NO_CONTROL)
            return AC_STEP_DONE;
        return Send(s, T_CLASS_IF_OUT, 0x22, (AC_U16)(value & 3), c->Iface, 0);
    case UCOP_BREAK:
        return Send(s, T_CLASS_IF_OUT, 0x23, (AC_U16)value, c->Iface, 0);
    default:
        return AC_STEP_DONE;                 /* FLOW, INIT, OPEN, POLL */
    }
}

void SetFlow(AC_CHIP *c, AC_U32 value)
{
    c->Flags &= (AC_U8)~(AC_CF_CTSFLOW | AC_CF_RTSFLOW);
    if (value & UCIF_FLOW_CTS) c->Flags |= AC_CF_CTSFLOW;
    if (value & UCIF_FLOW_RTS) c->Flags |= AC_CF_RTSFLOW;
}

int BothFlow(const AC_CHIP *c)
{
    return (c->Flags & (AC_CF_CTSFLOW | AC_CF_RTSFLOW)) == (AC_CF_CTSFLOW | AC_CF_RTSFLOW);
}

int AcChipStep(AC_CHIP *c, AC_U32 op, AC_U32 value, const AC_U8 *data,
               AC_U32 *step, int ok, const AC_U8 *in, AC_U32 inLen,
               AC_SETUP *s, AC_U16 *state)
{
    static const AC_U8 zero[8] = { 0 };
    const RDCUSR_MODULE *m = RdcuSrModule(c->Family);
    if (data == 0)
        data = zero;
    if (m != 0)
        return m->Step(c, op, value, data, step, ok, in, inLen, s, state);
    return StepCdc(c, op, value, data, step, ok, s);
}

/* Linux 6.12 drivers/usb/serial/mct_u232.h, the UART register layout. */
/* Any context. */
AC_U8 AcChipUartLcr(const AC_LC *lc)
{
    static const AC_U8 parity[] = { 0, 0x08, 0x18, 0x28, 0x38 };
    return (AC_U8)(((lc->Bits - 5) & 3) | (lc->Stop ? 4 : 0) |
                   (lc->Parity < sizeof(parity) ? parity[lc->Parity] : 0));
}

/* Linux 6.12 drivers/usb/serial/mct_u232.h, the UART register layout. */
/* Any context. */
AC_U16 AcChipUartState(AC_U8 msr, AC_U8 lsr)
{
    AC_U16 state = (AC_U16)(((msr & 0x80) ? AC_SS_DCD : 0) | ((msr & 0x20) ? AC_SS_DSR : 0) |
                           ((msr & 0x40) ? AC_SS_RING : 0) | ((msr & 0x10) ? 0 : AC_SS_NOCTS));
    if (lsr & 0x02) state |= AC_SS_OVERRUN;
    if (lsr & 0x04) state |= AC_SS_PARITY;
    if (lsr & 0x08) state |= AC_SS_FRAMING;
    if (lsr & 0x10) state |= AC_SS_BREAK;
    return state;
}

/* ---- status ----------------------------------------------------------------- */

AC_U32 AcChipRx(AC_CHIP *c, AC_U8 *buf, AC_U32 len, AC_U16 *states, int *nstates, int max)
{
    const RDCUSR_MODULE *m = RdcuSrModule(c->Family);

    *nstates = 0;
    if (m != 0 && m->Rx != 0)
        return m->Rx(c, buf, len, states, nstates, max);
    return len;
}

AC_U32 AcChipStrip(const AC_CHIP *c, AC_U8 *buf, AC_U32 len)
{
    const RDCUSR_MODULE *m = RdcuSrModule(c->Family);
    if (m != 0 && m->Strip != 0)
        return m->Strip(c, buf, len);
    return len;
}

int AcChipNotify(AC_CHIP *c, const AC_U8 *buf, AC_U32 len, AC_U32 *off, AC_U16 *state)
{
    const RDCUSR_MODULE *m = RdcuSrModule(c->Family);
    if (m != 0)
        return m->Notify != 0 ? m->Notify(c, buf, len, off, state) : 0;
    if (c->Family != AC_FAM_CDC)
        return 0;
    if (!AcNextNotify(buf, len, off, c->Iface, state))
        return 0;
    *state &= 0x007F;                          /* D0-D6; bit 15 is ours */
    return 1;
}
