/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * rdcusrac.c - the serial core's pure part (see rdcusrac.h).
 *
 * From usb-wdm-free's src/serial/usbcom (commit 8f8ad83) by the range map
 * scripts/arrival-serial/serial-ranges.json; section numbers of "the design"
 * are those of usb-wdm-free's docs/design/serial.md.
 *
 * The descriptor rules are USB 2.0 chapter 9 and CDC 1.2 / PSTN 1.2 as
 * summarised in the design, 6.1; the fallbacks there (no Union, Union
 * reversed, combined interface) are implemented from that description, not
 * from another implementation. The queue and event semantics follow the
 * Windows 98 DDK's VCOMM documentation. It calls nothing: any context, no
 * lock, what it works on being its caller's.
 *
 * Copyright (C) 2026 Yeo Kheng Meng
 */
#include "rdcusrac.h"

#define AC_DT_CONFIG     0x02
#define AC_DT_INTERFACE  0x04
#define AC_DT_ENDPOINT   0x05
#define AC_DT_CS_IFACE   0x24

#define AC_CS_CALLMGMT   0x01
#define AC_CS_ACM        0x02
#define AC_CS_UNION      0x06

#define AC_MAX_ALTS      32  /* bound descriptor scanning stack use */
#define AC_MAX_EPS       5

typedef struct AC_ALT {
    AC_IFACE If;
    AC_U32   Start, End;      /* byte range of this alternate setting */
    int      NumEps;
    AC_U8    EpAddr[AC_MAX_EPS];
    AC_U8    EpAttr[AC_MAX_EPS];
    AC_U16   EpMax[AC_MAX_EPS];
    AC_U8    EpInterval[AC_MAX_EPS];
} AC_ALT;

static AC_U16 AcLe16(const AC_U8 *p) { return (AC_U16)(p[0] | (p[1] << 8)); }

static int AcFindEp(const AC_ALT *a, AC_U8 xferType, int in);
static int AcHasBulkPair(const AC_ALT *a);
static int AcFindEpAfter(const AC_ALT *a, AC_U8 xferType, int in, int prev);

/* Whether the whole configuration walks: its length in *total, or -1. */
static int AcCheck(const AC_U8 *cfg, AC_U32 len, AC_U32 *total)
{
    AC_U32 off;
    int seen = 0;

    if (cfg == 0 || len < 9 || cfg[0] < 9 || cfg[1] != AC_DT_CONFIG)
        return -1;
    *total = AcLe16(cfg + 2);
    if (*total < 9 || *total > len)
        return -1;
    off = cfg[0];
    while (off < *total) {
        AC_U32 dlen;
        if (*total - off < 2)
            return -1;
        dlen = cfg[off];
        if (dlen < 2 || dlen > *total - off)
            return -1;
        if (cfg[off + 1] == AC_DT_INTERFACE) {
            if (dlen < 9)
                return -1;
            seen = 1;
        } else if (cfg[off + 1] == AC_DT_ENDPOINT && seen && dlen < 7) {
            return -1;
        }
        off += dlen;
    }
    return 0;
}

/* Whether a port can be found in this alternate, or its notification. */
static int AcUseful(const AC_ALT *a)
{
    return (a->If.Class == 0x02 && a->If.SubClass == 0x02) || AcHasBulkPair(a) ||
           (a->If.Number == 0 && a->If.Alt == 0 && AcFindEp(a, 3, 1) >= 0);
}

/* Fills alts[]; returns the count, or -1 if malformed. A configuration of more
   alternates than the table holds is not refused: those no port can be found
   in give up their places, and past a table of useful ones the rest is left
   out. Keep the first usable endpoint of each type and direction, plus a
   second interrupt IN for bridges that use it for data. */
static int AcScan(const AC_U8 *cfg, AC_U32 len, AC_ALT *alts, int max, unsigned flags)
{
    AC_U32 total, off;
    AC_ALT *a = 0;
    int n = 0, i, k;

    if (AcCheck(cfg, len, &total) < 0)
        return -1;
    for (off = cfg[0]; off < total; off += cfg[off]) {
        if (cfg[off + 1] == AC_DT_INTERFACE) {
            if (a != 0)
                a->End = off;
            a = 0;
            if (n >= max) {
                for (i = 0, k = 0; i < n; i++)
                    if (AcUseful(&alts[i]) ||
                        ((flags & AC_PORT_CDC_UNION) && alts[i].If.Class == 2) ||
                        ((flags & AC_PORT_INTERRUPT_RX) &&
                        AcFindEp(&alts[i], 2, 0) >= 0 &&
                        AcFindEpAfter(&alts[i], 3, 1, AcFindEp(&alts[i], 3, 1)) >= 0)) {
                        if (k != i)
                            alts[k] = alts[i];
                        k++;
                    }
                n = k;
            }
            if (n >= max)
                continue;
            a = &alts[n++];
            a->If.Number = cfg[off + 2];
            a->If.Alt = cfg[off + 3];
            a->If.NumEp = cfg[off + 4];
            a->If.Class = cfg[off + 5];
            a->If.SubClass = cfg[off + 6];
            a->If.Protocol = cfg[off + 7];
            a->Start = off;
            a->End = total;
            a->NumEps = 0;
        } else if (cfg[off + 1] == AC_DT_ENDPOINT && a != 0) {
            AC_U8 type = (AC_U8)(cfg[off + 3] & 3);
            AC_U16 mp = (AC_U16)(AcLe16(cfg + off + 4) & 0x07FF);
            int in = cfg[off + 2] & 0x80;
            int first = AcFindEp(a, type, in);
            int second = type == 3 && in && (flags & AC_PORT_INTERRUPT_RX);
            if (type >= 2 && mp != 0 && a->NumEps < AC_MAX_EPS &&
                (first < 0 || (second && a->EpAddr[first] != cfg[off + 2] &&
                 AcFindEpAfter(a, type, in, first) < 0))) {
                a->EpAddr[a->NumEps] = cfg[off + 2];
                a->EpAttr[a->NumEps] = cfg[off + 3];
                a->EpMax[a->NumEps] = mp;
                a->EpInterval[a->NumEps] = cfg[off + 6];
                a->NumEps++;
            }
        }
    }
    return n;
}

/* Any context, with the descriptor and output owned by the caller. */
int AcReadPortLayout(const AC_U8 *cfg, AC_U32 len, AC_PORT_LAYOUT *layout)
{
    AC_U32 total, off, seen = 0;
    int active = 0, expected = -1, count = 0;

    if (AcCheck(cfg, len, &total) < 0)
        return -1;
    layout->NumIn = layout->NumOut = 0;
    layout->Notify.Address = 0;
    for (off = cfg[0]; off < total; off += cfg[off]) {
        const AC_U8 *d = cfg + off;
        if (d[1] == AC_DT_INTERFACE) {
            active = d[3] == 0;
            if (active) {
                if (expected >= 0)
                    return -1;
                expected = d[4];
                layout->Interface = d[2];
            }
        } else if (active && d[1] == AC_DT_ENDPOINT) {
            AC_ENDPOINT *ep;
            AC_U8 addr = d[2], type = (AC_U8)(d[3] & 3);
            AC_U16 max = (AC_U16)(AcLe16(d + 4) & 0x07FF);
            AC_U32 bit = 1UL << ((addr & 15) + ((addr & 0x80) ? 16 : 0));

            if (max == 0 || (addr & 15) == 0 || (addr & 0x70) || (seen & bit))
                return -1;
            seen |= bit;
            count++;
            if (type == 2 && (addr & 0x80))
                ep = &layout->In[layout->NumIn++];
            else if (type == 2)
                ep = &layout->Out[layout->NumOut++];
            else if (type == 3 && (addr & 0x80) && layout->Notify.Address == 0)
                ep = &layout->Notify;
            else
                return -1;
            ep->Address = addr;
            ep->Max = max;
            ep->Interval = d[6];
        }
    }
    return count == expected && layout->Notify.Address != 0 ? 0 : -1;
}

int AcListInterfaces(const AC_U8 *cfg, AC_U32 len, AC_IFACE *out, int max)
{
    AC_U32 total, off;
    int n = 0;

    if (AcCheck(cfg, len, &total) < 0)
        return -1;
    for (off = cfg[0]; off < total; off += cfg[off]) {
        if (cfg[off + 1] != AC_DT_INTERFACE)
            continue;
        if (n >= max)
            return -1;
        out[n].Number = cfg[off + 2];
        out[n].Alt = cfg[off + 3];
        out[n].NumEp = cfg[off + 4];
        out[n].Class = cfg[off + 5];
        out[n].SubClass = cfg[off + 6];
        out[n].Protocol = cfg[off + 7];
        n++;
    }
    return n;
}

/* Index of the first endpoint of `a` with this type/direction, or -1. */
static int AcFindEp(const AC_ALT *a, AC_U8 xferType, int in)
{
    return AcFindEpAfter(a, xferType, in, -1);
}

static int AcFindEpAfter(const AC_ALT *a, AC_U8 xferType, int in, int prev)
{
    int i;
    for (i = prev + 1; i < a->NumEps; i++) {
        if ((a->EpAttr[i] & 3) == xferType &&
            ((a->EpAddr[i] & 0x80) != 0) == (in != 0) &&
            a->EpMax[i] != 0)
            return i;
    }
    return -1;
}

static int AcHasBulkPair(const AC_ALT *a)
{
    return AcFindEp(a, 2, 1) >= 0 && AcFindEp(a, 2, 0) >= 0;
}

static int AcClaimed(const AC_FUNC *f, int n, AC_U8 number)
{
    int i;
    for (i = 0; i < n; i++)
        if (f[i].CommIf == number || f[i].DataIf == number)
            return 1;
    return 0;
}

/* Whether an interface association of RNDIS's function classes, E0/01/03
   (wireless controller, RNDIS) or EF/04/01 (miscellaneous, RNDIS over
   Ethernet), groups interface `number`: the one sign in the descriptors that
   tells an RNDIS control interface, 02/02/FF, from an ACM port of a
   vendor's protocol, FF (a Nokia PC Suite channel), whose descriptors are
   alike. Only a sound association counts: 8 bytes, a count of 1 or more,
   a range that ends at interface 255 or below, and an interface descriptor
   for every number in it. The configuration walks (AcScan has checked it). */
static int AcHasInterface(const AC_U8 *cfg, AC_U32 total, AC_U32 number)
{
    AC_U32 off;

    for (off = cfg[0]; off < total; off += cfg[off])
        if (cfg[off + 1] == AC_DT_INTERFACE && cfg[off + 2] == number)
            return 1;
    return 0;
}

static int AcRndisIad(const AC_U8 *cfg, AC_U8 number)
{
    AC_U32 total = AcLe16(cfg + 2), off, k;

    for (off = cfg[0]; off < total; off += cfg[off]) {
        const AC_U8 *d = cfg + off;
        if (d[1] != 0x0B || d[0] != 8 || d[3] == 0 ||
            (AC_U32)d[2] + d[3] > 256)
            continue;
        if (number < d[2] || (AC_U32)number >= (AC_U32)d[2] + d[3])
            continue;
        if (!((d[4] == 0xE0 && d[5] == 0x01 && d[6] == 0x03) ||
              (d[4] == 0xEF && d[5] == 0x04 && d[6] == 0x01)))
            continue;
        for (k = d[2]; k < (AC_U32)d[2] + d[3]; k++)
            if (!AcHasInterface(cfg, total, k))
                break;
        if (k == (AC_U32)d[2] + d[3])
            return 1;
    }
    return 0;
}

int AcFindVendorPorts(const AC_U8 *cfg, AC_U32 len, int notifyFromFirst,
                      AC_FUNC *out, int max)
{
    return AcFindVendorPortsEx(cfg, len, notifyFromFirst, 0, out, max);
}

int AcFindVendorPortsEx(const AC_U8 *cfg, AC_U32 len, int notifyFromFirst,
                        unsigned flags, AC_FUNC *out, int max)
{
    AC_ALT alts[AC_MAX_ALTS];
    int nalts, i, n = 0, firstIntr = -1, k;
    AC_U8 firstIntrIf = 0;

    nalts = AcScan(cfg, len, alts, AC_MAX_ALTS, flags);
    if (nalts < 0)
        return -1;
    for (i = 0; i < nalts; i++) {
        if (alts[i].If.Number == 0 && alts[i].If.Alt == 0 && (k = AcFindEp(&alts[i], 3, 1)) >= 0) {
            firstIntr = i;
            firstIntrIf = (AC_U8)k;
            break;
        }
    }
    for (i = 0; i < nalts && n < max; i++) {
        const AC_ALT *a = &alts[i];
        AC_FUNC *f = &out[n];
        int bi, bo, ni;
        if (a->If.Alt != 0 || AcClaimed(out, n, a->If.Number))
            continue;
        bi = AcFindEp(a, 2, 1);
        bo = AcFindEp(a, 2, 0);
        ni = AcFindEp(a, 3, 1);
        if (flags & AC_PORT_INTERRUPT_RX) {
            bi = ni < 0 ? -1 : AcFindEpAfter(a, 3, 1, ni);
        }
        if (bi < 0 || bo < 0 ||
            (ni < 0 && (flags & (AC_PORT_INTERRUPT_RX | AC_PORT_REQUIRE_NOTIFY))))
            continue;
        f->CommIf = f->DataIf = a->If.Number;
        f->CommAlt = f->DataAlt = 0;
        f->BulkIn = a->EpAddr[bi];
        f->InMax = a->EpMax[bi];
        f->BulkOut = a->EpAddr[bo];
        f->OutMax = a->EpMax[bo];
        f->NotifyEp = 0;
        f->NotifyInterval = 0;
        f->NotifyMax = 0;
        if (ni >= 0) {
            f->NotifyEp = a->EpAddr[ni];
            f->NotifyInterval = a->EpInterval[ni];
            f->NotifyMax = a->EpMax[ni];
        } else if (notifyFromFirst && firstIntr >= 0) {
            f->NotifyEp = alts[firstIntr].EpAddr[firstIntrIf];
            f->NotifyInterval = alts[firstIntr].EpInterval[firstIntrIf];
            f->NotifyMax = alts[firstIntr].EpMax[firstIntrIf];
        }
        f->Caps = AC_CAP_LINE | AC_CAP_BREAK;
        f->Flags = AC_F_COMBINED;
        f->PortIndex = f->UartSelector = 0;
        n++;
    }
    return n;
}

int AcFindFunctions(const AC_U8 *cfg, AC_U32 len, AC_U32 quirks,
                    AC_FUNC *out, int max)
{
    AC_ALT alts[AC_MAX_ALTS];
    int n, i, found = 0;

    n = AcScan(cfg, len, alts, AC_MAX_ALTS,
               (quirks & AC_Q_REQUIRE_UNION) ? AC_PORT_CDC_UNION : 0);
    if (n < 0)
        return -1;
    if (quirks & AC_Q_IGNORE_DEVICE)
        return 0;

    for (i = 0; i < n && found < max; i++) {
        const AC_ALT *c = &alts[i];
        AC_FUNC f;
        AC_U32 off;
        int haveUnion = 0, haveCm = 0, haveData = 0, j, k;
        AC_U8 uCtl = 0, uSub = 0, cmData = 0, dataNum = 0;

        if (c->If.Class != 0x02 ||
            (c->If.SubClass != 0x02 && !(quirks & AC_Q_REQUIRE_UNION)))
            continue;
        /* Protocol FF is a vendor's own. RNDIS presents its control
           interface as 02/02/FF, and so do real ACM ports (a Nokia PC Suite
           channel); only an RNDIS association tells them apart (design
           record 0101). Grouped so, it is not a serial port; with no other
           function the attach is refused. A plain 02/02/FF interface is
           served: no class line of the INFs names it, so it is here by a
           user's choice. */
        if (c->If.Protocol == 0xFF && AcRndisIad(cfg, c->If.Number))
            continue;
        if (AcClaimed(out, found, c->If.Number))
            continue;
        /* Use the first alternate setting listed for the interface. */
        for (j = 0; j < i; j++)
            if (alts[j].If.Number == c->If.Number)
                break;
        if (j < i)
            continue;

        f.CommIf = c->If.Number;
        f.CommAlt = c->If.Alt;
        f.Caps = 0;
        f.Flags = 0;
        f.PortIndex = f.UartSelector = 0;
        f.NotifyEp = 0;
        f.NotifyMax = 0;
        f.NotifyInterval = 0;

        for (off = c->Start + cfg[c->Start]; off < c->End; off += cfg[off]) {
            AC_U32 dlen = cfg[off];
            if (cfg[off + 1] != AC_DT_CS_IFACE || dlen < 3)
                continue;
            switch (cfg[off + 2]) {
            case AC_CS_CALLMGMT:
                if (dlen >= 5) { haveCm = 1; cmData = cfg[off + 4]; }
                break;
            case AC_CS_ACM:
                if (dlen >= 4) f.Caps = cfg[off + 3];
                break;
            case AC_CS_UNION:
                if (dlen >= 5 && !haveUnion) {
                    haveUnion = 1; uCtl = cfg[off + 3]; uSub = cfg[off + 4];
                }
                break;
            }
        }
        if (quirks & AC_Q_NO_CAP_LINE)
            f.Caps &= (AC_U8)~AC_CAP_LINE;

        k = AcFindEp(c, 3, 1);
        if (k >= 0) {
            f.NotifyEp = c->EpAddr[k];
            f.NotifyMax = c->EpMax[k];
            f.NotifyInterval = c->EpInterval[k];
        }

        if (haveUnion && !(quirks & AC_Q_NO_UNION_NORMAL)) {
            if (uCtl == c->If.Number) {
                dataNum = uSub; haveData = 1; f.Flags |= AC_F_UNION;
            } else if (uSub == c->If.Number) {
                dataNum = uCtl; haveData = 1;
                f.Flags |= AC_F_UNION | AC_F_SWAPPED;
            }
        }
        if ((quirks & AC_Q_REQUIRE_UNION) && (!haveUnion || uCtl != c->If.Number))
            continue;
        if (!haveData && haveCm && cmData != c->If.Number) {
            dataNum = cmData; haveData = 1; f.Flags |= AC_F_CALLMGMT;
        }
        if (!haveData && c->If.Number != 0xFF) {
            dataNum = (AC_U8)(c->If.Number + 1); haveData = 1;
            f.Flags |= AC_F_NEXT;
        }

        /* The data interface: the first alternate setting with a bulk pair. */
        k = -1;
        if (haveData && dataNum != c->If.Number &&
            !AcClaimed(out, found, dataNum)) {
            for (j = 0; j < n; j++) {
                if (alts[j].If.Number == dataNum && AcHasBulkPair(&alts[j])) {
                    k = j;
                    break;
                }
            }
        }
        if (k < 0) {
            if ((quirks & AC_Q_REQUIRE_UNION) || !AcHasBulkPair(c))
                continue;           /* no usable data path: not a port */
            k = i;
            f.Flags = (AC_U8)((f.Flags & ~(AC_F_UNION | AC_F_SWAPPED |
                       AC_F_CALLMGMT | AC_F_NEXT)) | AC_F_COMBINED);
        }
        {
            const AC_ALT *d = &alts[k];
            int in = AcFindEp(d, 2, 1), outEp = AcFindEp(d, 2, 0);
            f.DataIf = d->If.Number;
            f.DataAlt = d->If.Alt;
            f.BulkIn = d->EpAddr[in];
            f.InMax = d->EpMax[in];
            f.BulkOut = d->EpAddr[outEp];
            f.OutMax = d->EpMax[outEp];
        }
        out[found++] = f;
    }
    return found;
}

/* ---- Line coding ----------------------------------------------------- */

AC_U32 AcMapBaud(AC_U32 b)
{
    static const AC_U32 cbr[24] = {
        110, 300, 600, 1200, 2400, 4800, 9600, 14400, 19200,
        0, 0, 38400, 0, 0, 0, 56000, 0, 0, 0, 128000, 0, 0, 0, 256000
    };
    if (b >= 0xFF10 && b <= 0xFF27)
        return cbr[b - 0xFF10];
    return b;
}

void AcEncodeLineCoding(AC_U32 rate, AC_U8 stopBits, AC_U8 parity,
                        AC_U8 dataBits, AC_U8 out[7])
{
    out[0] = (AC_U8)rate;
    out[1] = (AC_U8)(rate >> 8);
    out[2] = (AC_U8)(rate >> 16);
    out[3] = (AC_U8)(rate >> 24);
    out[4] = stopBits;
    out[5] = parity;
    out[6] = dataBits;
}

void AcDcbToLine(const AC_DCB *dcb, AC_LINE *line)
{
    line->Rate = AcMapBaud(dcb->BaudRate);
    line->StopBits = dcb->StopBits;
    line->Parity = dcb->Parity;
    line->DataBits = dcb->ByteSize;
    line->Dtr = (AC_U8)((dcb->BitMask & AC_fDTRDisable) ? 0 : 1);
    line->Rts = (AC_U8)((dcb->BitMask & AC_fRTSDisable) ? 0 : 1);
}

long AcCheckLine(const UCIF_LIMITS *l, AC_U32 rate, AC_U8 bits, AC_U8 parity, AC_U8 stop)
{
    if (rate == 0 || rate < l->MinBaud || rate > l->MaxBaud ||
        (rate != l->MinBaud && rate < l->MinOtherBaud))
        return AC_IE_BAUDRATE;
    if (bits > 16 || !(l->DataBits & (1UL << bits)))
        return AC_IE_BYTESIZE;
    if ((bits == 5 || bits == 6) && l->Max56Baud && rate > l->Max56Baud)
        return AC_IE_BAUDRATE;
    if (parity > 4 || !(l->Parity & (1UL << parity)))
        return AC_IE_DEFAULT;
    if (stop > 2 || !(l->StopBits & (1UL << stop)) ||
        ((l->StopBits & UCIF_STOP_UART) &&
         ((stop == 1 && bits != 5) || (stop == 2 && bits == 5))))
        return AC_IE_DEFAULT;
    return 0;
}

/* Any context. A paired mode cannot apply receive RTS on its own. */
int AcFlowSupported(AC_U32 caps, AC_U32 flow)
{
    return !(flow & UCIF_FLOW_RTS) ||
           (!(caps & UCIF_CAP_NORTS) &&
            (!(caps & UCIF_CAP_PAIRFLOW) || (flow & UCIF_FLOW_CTS)));
}

AC_U32 AcDcbFlow(const AC_DCB *dcb)
{
    return ((dcb->BitMask & AC_fOutXCTSFlow) ? UCIF_FLOW_CTS : 0) |
           ((dcb->BitMask & AC_fRTSFlow) ? UCIF_FLOW_RTS : 0);
}

void AcDefaultDcb(AC_DCB *d, AC_U32 rxQueueSize)
{
    AC_U8 *p = (AC_U8 *)d;
    AC_U32 i;
    for (i = 0; i < sizeof(*d); i++)
        p[i] = 0;
    d->DCBLength = sizeof(*d);
    d->BaudRate = 9600;
    d->BitMask = AC_fBinary | AC_fDtrEnable | AC_fRTSEnable;
    d->XonLim = rxQueueSize / 4;
    d->XoffLim = rxQueueSize / 4;
    d->ByteSize = 8;
    d->XonChar = 0x11;
    d->XoffChar = 0x13;
}

long AcApplyDcbForQueue(AC_DCB *cur, const AC_DCB *req, AC_U32 mask, AC_U32 rxQueueSize)
{
    if (((mask & AC_mXonLim) && req->XonLim > rxQueueSize) ||
        ((mask & AC_mXoffLim) && req->XoffLim > rxQueueSize))
        return AC_IE_INVALIDPARAM;
    if (mask & AC_mBaudRate) {
        if (AcMapBaud(req->BaudRate) == 0)
            return AC_IE_BAUDRATE;
    }
    if (mask & AC_mByteSize) {
        if (!((req->ByteSize >= 5 && req->ByteSize <= 8) || req->ByteSize == 16))
            return AC_IE_BYTESIZE;
    }
    if ((mask & AC_mParity) && req->Parity > 4)
        return AC_IE_DEFAULT;
    if ((mask & AC_mStopBits) && req->StopBits > 2)
        return AC_IE_DEFAULT;

    if (mask & AC_mBaudRate)   cur->BaudRate = req->BaudRate;
    if (mask & AC_mBitMask)    cur->BitMask = req->BitMask;
    if (mask & AC_mXonLim)     cur->XonLim = req->XonLim;
    if (mask & AC_mXoffLim)    cur->XoffLim = req->XoffLim;
    if (mask & AC_mByteSize)   cur->ByteSize = req->ByteSize;
    if (mask & AC_mParity)     cur->Parity = req->Parity;
    if (mask & AC_mStopBits)   cur->StopBits = req->StopBits;
    if (mask & AC_mXonChar)    cur->XonChar = req->XonChar;
    if (mask & AC_mXoffChar)   cur->XoffChar = req->XoffChar;
    if (mask & AC_mErrorChar)  cur->ErrorChar = req->ErrorChar;
    if (mask & AC_mEofChar)    cur->EofChar = req->EofChar;
    if (mask & AC_mEvtChar1)   cur->EvtChar1 = req->EvtChar1;
    if (mask & AC_mEvtChar2)   cur->EvtChar2 = req->EvtChar2;
    if (mask & AC_mRlsTimeout) cur->RlsTimeout = req->RlsTimeout;
    if (mask & AC_mCtsTimeout) cur->CtsTimeout = req->CtsTimeout;
    if (mask & AC_mDsrTimeout) cur->DsrTimeout = req->DsrTimeout;
    if (mask & AC_mTxDelay)    cur->TxDelay = req->TxDelay;
    return 0;
}

long AcApplyDcb(AC_DCB *cur, const AC_DCB *req, AC_U32 mask)
{
    return AcApplyDcbForQueue(cur, req, mask, 0xFFFFFFFFUL);
}

/* ---- SERIAL_STATE ---------------------------------------------------- */

int AcNextNotify(const AC_U8 *buf, AC_U32 len, AC_U32 *off, AC_U8 commIf,
                 AC_U16 *state)
{
    while (*off <= len && len - *off >= 8) {
        const AC_U8 *h = buf + *off;
        AC_U32 wlen = AcLe16(h + 6);
        if (h[0] != 0xA1 || wlen > len - *off - 8) {
            *off = len;                  /* not a notification, or truncated */
            return 0;
        }
        *off += 8 + wlen;
        if (h[1] == 0x20 && AcLe16(h + 4) == commIf && wlen >= 2) {
            *state = AcLe16(h + 8);
            return 1;
        }
    }
    return 0;
}

int AcParseNotify(const AC_U8 *buf, AC_U32 len, AC_U8 commIf, AC_U16 *state)
{
    AC_U32 off = 0;
    int found = 0;

    while (AcNextNotify(buf, len, &off, commIf, state))
        found++;
    return found;
}

AC_U8 AcStateToMsr(AC_U16 prev, AC_U16 state, AC_U32 *events, AC_U32 *errors)
{
    AC_U8 msr = (AC_U8)((state & AC_SS_NOCTS) ? 0 : AC_MSR_CTS);
    AC_U16 changed = (AC_U16)(prev ^ state);

    if (changed & AC_SS_NOCTS) { msr |= AC_MSR_DCTS; *events |= AC_EV_CTS; }
    if (state & AC_SS_DSR)  msr |= AC_MSR_DSR;
    if (state & AC_SS_RING) msr |= AC_MSR_RI;
    if (state & AC_SS_DCD)  msr |= AC_MSR_DCD;

    if (changed & AC_SS_DSR) { msr |= AC_MSR_DDSR; *events |= AC_EV_DSR; }
    if (changed & AC_SS_DCD) { msr |= AC_MSR_DDCD; *events |= AC_EV_RLSD; }
    if (changed & AC_SS_RING) {
        if (state & AC_SS_RING) {
            *events |= AC_EV_RING;
        } else {
            msr |= AC_MSR_TERI;
            *events |= AC_EV_RingTe;
        }
    }
    /* The state bits that go with a line change (Win16's EV_CTSS, EV_DSRS,
       EV_RLSDS): the lines as they are now. */
    if (changed & (AC_SS_DSR | AC_SS_DCD | AC_SS_NOCTS)) {
        if (!(state & AC_SS_NOCTS)) *events |= AC_EV_CTSS;
        if (state & AC_SS_DSR) *events |= AC_EV_DSRS;
        if (state & AC_SS_DCD) *events |= AC_EV_RLSDS;
    }
    /* Irregular signals are one-shot (PSTN 1.2 6.5.4): each report counts. */
    if (state & AC_SS_BREAK)   { *events |= AC_EV_BREAK; *errors |= AC_CE_BREAK; }
    if (state & AC_SS_FRAMING) { *events |= AC_EV_ERR; *errors |= AC_CE_FRAME; }
    if (state & AC_SS_PARITY)  { *events |= AC_EV_ERR; *errors |= AC_CE_RXPARITY; }
    if (state & AC_SS_OVERRUN) { *events |= AC_EV_ERR; *errors |= AC_CE_OVERRUN; }
    return msr;
}

AC_U32 AcMsrToModemStatus(AC_U8 msr)
{
    AC_U32 ms = 0;
    if (msr & AC_MSR_CTS) ms |= AC_MS_CTS_ON;
    if (msr & AC_MSR_DSR) ms |= AC_MS_DSR_ON;
    if (msr & AC_MSR_RI)  ms |= AC_MS_RING_ON;
    if (msr & AC_MSR_DCD) ms |= AC_MS_RLSD_ON;
    return ms;
}

/* ---- Queues ------------------------------------------------------------ */

static int AcQueueOk(const AC_QUEUE *q)
{
    return *q->Addr != 0 && *q->Size != 0 && *q->Count <= *q->Size &&
           *q->Get < *q->Size && *q->Put < *q->Size;
}

static int AcRxFlowChar(const AC_DCB *dcb, AC_FLOW *flow, AC_U8 b, AC_U32 *actions)
{
    if (b == (AC_U8)dcb->XoffChar) {
        flow->Status |= AC_fXoffHold;
        return 1;
    }
    if (b == (AC_U8)dcb->XonChar) {
        if (flow->Status & AC_fXoffHold)
            *actions |= AC_RX_KICK_TX;
        flow->Status &= ~AC_fXoffHold;
        return 1;
    }
    return 0;
}

AC_U32 AcRxFilter(const AC_DCB *dcb, AC_FLOW *flow, AC_U8 *data, AC_U32 len,
                  AC_U32 *actions)
{
    AC_U32 from, to = 0;

    if (!(dcb->BitMask & AC_fOutX))
        return len;
    for (from = 0; from < len; from++) {
        if (!AcRxFlowChar(dcb, flow, data[from], actions))
            data[to++] = data[from];
    }
    return to;
}

static AC_U32 AcRxPutSpan(const AC_QUEUE *q, const AC_DCB *dcb, AC_FLOW *flow,
                         const AC_U8 *data, AC_U32 len, AC_U32 *events,
                         AC_U32 *actions, int outX)
{
    AC_U8 *base;
    AC_U32 used = 0;

    if (!AcQueueOk(q))
        return 0;
    base = (AC_U8 *)*q->Addr;
    while (used < len) {
        AC_U8 b = data[used];
        if (outX && AcRxFlowChar(dcb, flow, b, actions)) {
            used++;
            continue;
        }
        if ((dcb->BitMask & AC_fNullStrip) && b == 0) {
            used++;
            continue;
        }
        if (*q->Count >= *q->Size)
            break;                          /* full: the rest stays queued */
        base[*q->Put] = b;
        *q->Put = (*q->Put + 1 == *q->Size) ? 0 : *q->Put + 1;
        (*q->Count)++;
        *events |= AC_EV_RXCHAR;
        if (b == (AC_U8)dcb->EvtChar1)
            *events |= AC_EV_RXFLAG;
        if (!(dcb->BitMask & AC_fBinary) && b == (AC_U8)dcb->EofChar)
            flow->Status |= AC_fEof;
        used++;
    }
    if (outX && used < len) {
        AC_U32 end = len;

        /* Legacy callers pass a read-only span. */
        while (end > used) {
            if (AcRxFlowChar(dcb, flow, data[--end], actions))
                break;
        }
    }
    if ((dcb->BitMask & AC_fInX) && !(flow->Status & AC_fXoffSent) &&
        *q->Size - *q->Count < dcb->XoffLim) {
        flow->FlowChar = (AC_U8)dcb->XoffChar;
        flow->FlowPending = 1;
        flow->Status |= AC_fXoffSent;
        *actions |= AC_RX_KICK_TX;
    }
    return used;
}

AC_U32 AcRxPut(const AC_QUEUE *q, const AC_DCB *dcb, AC_FLOW *flow,
               const AC_U8 *data, AC_U32 len, AC_U32 *events, AC_U32 *actions)
{
    return AcRxPutSpan(q, dcb, flow, data, len, events, actions, (dcb->BitMask & AC_fOutX) != 0);
}

AC_U32 AcRxPutFiltered(const AC_QUEUE *q, const AC_DCB *dcb, AC_FLOW *flow,
                       const AC_U8 *data, AC_U32 len, AC_U32 *events, AC_U32 *actions)
{
    return AcRxPutSpan(q, dcb, flow, data, len, events, actions, 0);
}

AC_U32 AcRxGet(const AC_QUEUE *q, const AC_DCB *dcb, AC_FLOW *flow,
               AC_U8 *out, AC_U32 len, AC_U32 *actions)
{
    const AC_U8 *base;
    AC_U32 n = 0;

    if (!AcQueueOk(q))
        return 0;
    base = (const AC_U8 *)*q->Addr;
    while (n < len && *q->Count > 0) {
        out[n++] = base[*q->Get];
        *q->Get = (*q->Get + 1 == *q->Size) ? 0 : *q->Get + 1;
        (*q->Count)--;
    }
    if ((flow->Status & AC_fXoffSent) && (*q->Count < dcb->XonLim || *q->Count == 0)) {
        flow->FlowChar = (AC_U8)dcb->XonChar;
        flow->FlowPending = 1;
        flow->Status &= ~AC_fXoffSent;
        *actions |= AC_RX_KICK_TX;
    }
    return n;
}

AC_U32 AcTxPut(const AC_QUEUE *q, const AC_U8 *data, AC_U32 len)
{
    AC_U8 *base;
    AC_U32 n = 0;

    if (!AcQueueOk(q))
        return 0;
    base = (AC_U8 *)*q->Addr;
    while (n < len && *q->Count < *q->Size) {
        base[*q->Put] = data[n++];
        *q->Put = (*q->Put + 1 == *q->Size) ? 0 : *q->Put + 1;
        (*q->Count)++;
    }
    return n;
}

int AcTxFlow(AC_FLOW *flow, AC_U8 *out)
{
    if (!flow->FlowPending || (flow->Status & AC_fCtsHold))
        return 0;
    *out = flow->FlowChar;
    flow->FlowPending = 0;
    return 1;
}

void AcTxFlowRequeue(AC_FLOW *flow, AC_U8 byte)
{
    /* A newer flow transition takes precedence over the returned byte. */
    if (!flow->FlowPending) {
        flow->FlowChar = byte;
        flow->FlowPending = 1;
    }
}

AC_U32 AcTxData(const AC_QUEUE *q, AC_FLOW *flow, AC_U8 *out, AC_U32 max)
{
    AC_U32 n = 0;

    if (max == 0 || (flow->Status & AC_fCtsHold))
        return 0;
    if ((flow->Status & AC_fTximmed) && n < max) {
        out[n++] = flow->Immediate;
        flow->Status &= ~AC_fTximmed;
    }
    if (!(flow->Status & (AC_fXoffHold | AC_fCtsHold)) && AcQueueOk(q)) {
        const AC_U8 *base = (const AC_U8 *)*q->Addr;
        while (n < max && *q->Count > 0) {
            out[n++] = base[*q->Get];
            *q->Get = (*q->Get + 1 == *q->Size) ? 0 : *q->Get + 1;
            (*q->Count)--;
        }
    }
    return n;
}

AC_U32 AcTxPull(const AC_QUEUE *q, AC_FLOW *flow, AC_U8 *out, AC_U32 max)
{
    AC_U32 n;

    if (max == 0)
        return 0;
    n = (AC_U32)AcTxFlow(flow, out);
    return n + AcTxData(q, flow, out + n, max - n);
}

void AcQueueClear(const AC_QUEUE *q)
{
    *q->Count = 0;
    *q->Get = 0;
    *q->Put = 0;
}

int AcQueuePeek(const AC_QUEUE *q, AC_U8 *ch)
{
    if (!AcQueueOk(q) || *q->Count == 0)
        return 0;
    *ch = ((const AC_U8 *)*q->Addr)[*q->Get];
    return 1;
}

/* ---- COM numbers ---------------------------------------------------------- */

AC_U32 AcParsePortName(const char *s, AC_U32 len)
{
    AC_U32 i, n = 0;

    if (len < 5)
        return 0;
    if ((s[0] | 0x20) != 'c' || (s[1] | 0x20) != 'o' || (s[2] | 0x20) != 'm')
        return 0;
    if (len > AC_COM_NAME_BYTES)
        len = AC_COM_NAME_BYTES;
    for (i = 3; i < len; i++) {
        if (s[i] == 0)
            return n;
        if (s[i] < '0' || s[i] > '9')
            return 0;
        n = n * 10 + (AC_U32)(s[i] - '0');
        if (n > AC_COM_MAX)
            return 0;
    }
    return 0;
}

AC_U32 AcFormatPortName(AC_U32 n, char *out)
{
    AC_U32 len = 3;
    out[0] = 'C'; out[1] = 'O'; out[2] = 'M';
    if (n >= 100) out[len++] = (char)('0' + n / 100);
    if (n >= 10)  out[len++] = (char)('0' + (n / 10) % 10);
    out[len++] = (char)('0' + n % 10);
    out[len] = 0;
    return len;
}

void AcNotePortNumber(AC_PORT_CHOICE *choice, AC_U32 n, int own)
{
    AC_U8 *used = own ? choice->Own : choice->Foreign;

    if (n >= 1 && n <= AC_COM_MAX)
        used[n >> 3] |= (AC_U8)(1u << (n & 7));
}

void AcNotePortName(AC_PORT_CHOICE *choice, const char *name, AC_U32 len, int own)
{
    AcNotePortNumber(choice, AcParsePortName(name, len), own);
}

AC_U32 AcChoosePort(const AC_PORT_CHOICE *choice)
{
    AC_U32 n = choice->Kept;

    if (n >= 1 && n <= AC_COM_MAX && !(choice->Foreign[n >> 3] & (1u << (n & 7))))
        return n;
    for (n = choice->Minimum < 1 ? 1 : choice->Minimum; n <= AC_COM_MAX; n++)
        if (!((choice->Foreign[n >> 3] | choice->Own[n >> 3]) & (1u << (n & 7))))
            return n;
    return 0;
}
