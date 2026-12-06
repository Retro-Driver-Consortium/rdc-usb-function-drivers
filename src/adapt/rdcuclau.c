/*
 * rdcuclau.c - the pure part of the adapter of the class-driver contract's
 * lower edge over the bus driver's URBs (design record 0031, section 3;
 * roadmap task 1.4). See rdcuclau.h for what each function decides.
 *
 * DRAFT, as rdcuclle.h is. No header of any system, no lock, no
 * allocation, no wait, no call out. C89, ASCII.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "rdcuclau.h"

/* ------------------------------------------------------------------ */
/* An answer as the contract's status                                 */
/* ------------------------------------------------------------------ */

/* The USBD code of an error (state 10 or 11) as the contract's status;
   RDCUCL_E_IO where the code says no more than an error. */
static RDCUCL_STATUS AuMapUsbdError(ULONG code)
{
    switch (code) {
    case RDCUCL_AU_USBD_CODE(RDCUCL_AU_US_STALL_PID):
    case RDCUCL_AU_USBD_CODE(RDCUCL_AU_US_ENDPOINT_HALTED):
        return RDCUCL_E_STALL;
    case RDCUCL_AU_USBD_CODE(RDCUCL_AU_US_DATA_OVERRUN):
    case RDCUCL_AU_USBD_CODE(RDCUCL_AU_US_BABBLE_DETECTED):
        return RDCUCL_E_BABBLE;
    case RDCUCL_AU_USBD_CODE(RDCUCL_AU_US_DATA_UNDERRUN):
    case RDCUCL_AU_USBD_CODE(RDCUCL_AU_US_ERROR_SHORT_TRANSFER):
        return RDCUCL_E_SHORT;
    case RDCUCL_AU_USBD_CODE(RDCUCL_AU_US_NO_MEMORY):
    case RDCUCL_AU_USBD_CODE(RDCUCL_AU_US_INSUFFICIENT_RESOURCES):
        return RDCUCL_E_NOMEM;
    case RDCUCL_AU_USBD_CODE(RDCUCL_AU_US_INVALID_URB_FUNCTION):
    case RDCUCL_AU_USBD_CODE(RDCUCL_AU_US_NOT_SUPPORTED):
        return RDCUCL_E_NOT_SUPPLIED;
    case RDCUCL_AU_USBD_CODE(RDCUCL_AU_US_INVALID_PARAMETER):
    case RDCUCL_AU_USBD_CODE(RDCUCL_AU_US_INVALID_PIPE_HANDLE):
        return RDCUCL_E_PARAM;
    case RDCUCL_AU_USBD_CODE(RDCUCL_AU_US_ERROR_BUSY):
        return RDCUCL_E_BUSY;
    case RDCUCL_AU_USBD_CODE(RDCUCL_AU_US_NO_BANDWIDTH):
        return RDCUCL_E_NOBW;
    case RDCUCL_AU_USBD_CODE(RDCUCL_AU_US_TIMEOUT):
        return RDCUCL_E_TIMEOUT;
    case RDCUCL_AU_USBD_CODE(RDCUCL_AU_US_DEVICE_GONE):
        return RDCUCL_E_GONE;
    case RDCUCL_AU_USBD_CODE(RDCUCL_AU_US_CANCELED):
        return RDCUCL_E_CANCELLED;
    case RDCUCL_AU_USBD_CODE(RDCUCL_AU_US_BAD_START_FRAME):
        /* draft 0.3: a start frame refused, apart from a lost interval */
        return RDCUCL_E_BAD_FRAME;
    case RDCUCL_AU_USBD_CODE(RDCUCL_AU_US_ISOCH_REQUEST_FAILED):
        /* every packet failed: an interval lost whole, which the packets'
           own statuses show (rdcuclle.h, draft 0.3) */
        return RDCUCL_E_IO;
    default:
        return RDCUCL_E_IO;
    }
}

/* The IRP's NTSTATUS, a failure, as the contract's status. */
static RDCUCL_STATUS AuMapNt(ULONG nt)
{
    switch (nt) {
    case RDCUCL_AU_NT_CANCELLED:
        return RDCUCL_E_CANCELLED;
    case RDCUCL_AU_NT_NO_SUCH_DEVICE:
    case RDCUCL_AU_NT_DEVICE_NOT_CONNECTED:
    case RDCUCL_AU_NT_DEVICE_REMOVED:
    case RDCUCL_AU_NT_DELETE_PENDING:
        return RDCUCL_E_GONE;
    case RDCUCL_AU_NT_INSUFFICIENT_RESOURCES:
        return RDCUCL_E_NOMEM;
    case RDCUCL_AU_NT_INVALID_PARAMETER:
        return RDCUCL_E_PARAM;
    case RDCUCL_AU_NT_NOT_SUPPORTED:
    case RDCUCL_AU_NT_INVALID_DEVICE_REQUEST:
        return RDCUCL_E_NOT_SUPPLIED;
    case RDCUCL_AU_NT_DEVICE_BUSY:
        return RDCUCL_E_BUSY;
    case RDCUCL_AU_NT_IO_TIMEOUT:
        return RDCUCL_E_TIMEOUT;
    default:
        return RDCUCL_E_IO;
    }
}

RDCUCL_STATUS RdcuClAuMapStatus(ULONG nt, ULONG usbd, ULONG how)
{
    ULONG state = RDCUCL_AU_USBD_STATE(usbd);
    ULONG code = RDCUCL_AU_USBD_CODE(usbd);
    RDCUCL_STATUS r;

    if (usbd == RDCUCL_AU_US_SUCCESS && RDCUCL_AU_NT_SUCCESS(nt)) {
        return RDCUCL_OK;
    }
    if (how == RDCUCL_AU_HOW_TIMEOUT) {
        return RDCUCL_E_TIMEOUT;
    }
    /* 98's two cancel codes carry no state bit (usbdi.h 307-314), so they
       read as success to USBD_SUCCESS; the code decides */
    if (state == 0 &&
        (usbd == RDCUCL_AU_US_CANCELED_98 || usbd == RDCUCL_AU_US_CANCELING_98)) {
        return RDCUCL_E_CANCELLED;
    }
    if (state >= 2) {
        r = AuMapUsbdError(code);
        if (r != RDCUCL_E_IO) {
            return r;
        }
        /* an error the code says nothing more of: the IRP's status may
           (a device that left, a request cancelled) */
        if (!RDCUCL_AU_NT_SUCCESS(nt)) {
            return AuMapNt(nt);
        }
        return RDCUCL_E_IO;
    }
    /* success or pending in the URB with a failed IRP, or a URB left
       pending or with another code at completion */
    if (!RDCUCL_AU_NT_SUCCESS(nt)) {
        return AuMapNt(nt);
    }
    return RDCUCL_E_IO;
}

/* ------------------------------------------------------------------ */
/* A control transfer                                                 */
/* ------------------------------------------------------------------ */

#define AU_RT_IN            0x80U
#define AU_RT_TYPE(b)       (((b) >> 5) & 3U)
#define AU_RT_RECIPIENT(b)  ((b) & 0x1FU)

/* USB 2.0 Table 9-4 */
#define AU_REQ_GET_STATUS           0U
#define AU_REQ_CLEAR_FEATURE        1U
#define AU_REQ_SET_FEATURE          3U
#define AU_REQ_SET_ADDRESS          5U
#define AU_REQ_GET_DESCRIPTOR       6U
#define AU_REQ_SET_DESCRIPTOR       7U
#define AU_REQ_GET_CONFIGURATION    8U
#define AU_REQ_SET_CONFIGURATION    9U
#define AU_REQ_GET_INTERFACE        10U
#define AU_REQ_SET_INTERFACE        11U

/* The function for a recipient, device, interface, endpoint, other; 0xFF
   none (the recipient's form does not exist). */
static const UCHAR AuVendorFn[4] = { 0x17, 0x18, 0x19, 0x20 };
static const UCHAR AuClassFn[4] = { 0x1A, 0x1B, 0x1C, 0x1F };
static const UCHAR AuStatusFn[4] = { 0x13, 0x14, 0x15, 0x21 };
static const UCHAR AuClearFn[4] = { 0x10, 0x11, 0x12, 0x22 };
static const UCHAR AuSetFeatFn[4] = { 0x0D, 0x0E, 0x0F, 0x23 };
static const UCHAR AuGetDescFn[4] = { 0x0B, 0x28, 0x24, 0xFF };
static const UCHAR AuSetDescFn[4] = { 0x0C, 0x29, 0x25, 0xFF };

RDCUCL_STATUS RdcuClAuControlPlan(const UCHAR *setup, ULONG length,
                                  BOOLEAN has_buffer, ULONG timeout_ms,
                                  RDCUCL_AU_CONTROL *out)
{
    UCHAR bm;
    UCHAR rq;
    ULONG rcp;
    ULONG fn = 0xFFUL;
    USHORT wv;
    USHORT wi;
    USHORT wl;
    ULONG i;
    BOOLEAN in;

    if (setup == 0 || out == 0 || timeout_ms == 0) {
        return RDCUCL_E_PARAM;
    }
    bm = setup[0];
    rq = setup[1];
    wv = (USHORT)(setup[2] | ((USHORT)setup[3] << 8));
    wi = (USHORT)(setup[4] | ((USHORT)setup[5] << 8));
    wl = (USHORT)(setup[6] | ((USHORT)setup[7] << 8));
    /* no wLength is above RDCUCL_AU_MAX_CONTROL, its whole range */
    if ((ULONG)wl > length || (wl != 0 && !has_buffer)) {
        return RDCUCL_E_PARAM;
    }
    in = (BOOLEAN)((bm & AU_RT_IN) != 0);
    rcp = AU_RT_RECIPIENT(bm);

    if (AU_RT_TYPE(bm) == 0 &&
        (rq == AU_REQ_SET_ADDRESS || rq == AU_REQ_SET_CONFIGURATION ||
         rq == AU_REQ_SET_INTERFACE)) {
        /* the bus's and RdcuClIfSelect's (question 602) */
        return RDCUCL_E_NOT_SUPPLIED;
    }

    for (i = 0; i < 8; i++) {
        out->Setup[i] = setup[i];
    }
    out->Request = rq;
    out->Value = wv;
    out->Index = wi;
    out->Length = wl;
    out->DescriptorType = 0;
    out->DescriptorIndex = 0;
    out->LanguageId = 0;
    out->Reserved = 0;
    out->TransferFlags = in ? (RDCUCL_AU_TF_IN | RDCUCL_AU_TF_SHORT_OK) : 0UL;

    if (rcp <= 3) {
        switch (AU_RT_TYPE(bm)) {
        case 1:
            fn = AuClassFn[rcp];
            break;
        case 2:
            fn = AuVendorFn[rcp];
            break;
        case 0:
            switch (rq) {
            case AU_REQ_GET_STATUS:
                if (in && wv == 0 && wl == 2) {
                    fn = AuStatusFn[rcp];
                }
                break;
            case AU_REQ_CLEAR_FEATURE:
                if (!in && wl == 0) {
                    fn = AuClearFn[rcp];
                }
                break;
            case AU_REQ_SET_FEATURE:
                if (!in && wl == 0) {
                    fn = AuSetFeatFn[rcp];
                }
                break;
            case AU_REQ_GET_DESCRIPTOR:
                if (in) {
                    fn = AuGetDescFn[rcp];
                }
                break;
            case AU_REQ_SET_DESCRIPTOR:
                if (!in) {
                    fn = AuSetDescFn[rcp];
                }
                break;
            case AU_REQ_GET_CONFIGURATION:
                if (in && rcp == 0 && wv == 0 && wi == 0 && wl == 1) {
                    fn = RDCUCL_AU_FN_GET_CONFIGURATION;
                }
                break;
            case AU_REQ_GET_INTERFACE:
                if (in && rcp == 1 && wv == 0 && wl == 1) {
                    fn = RDCUCL_AU_FN_GET_INTERFACE;
                }
                break;
            default:
                break;
            }
            if (rq == AU_REQ_GET_DESCRIPTOR || rq == AU_REQ_SET_DESCRIPTOR) {
                out->DescriptorType = (UCHAR)(wv >> 8);
                out->DescriptorIndex = (UCHAR)(wv & 0xFFU);
                out->LanguageId = wi;
            }
            break;
        default:
            break;
        }
    }
    /* every other request, and a standard one not in its URB's form,
       goes whole as URB_FUNCTION_CONTROL_TRANSFER */
    out->Function = (fn == 0xFFUL) ? RDCUCL_AU_FN_CONTROL_TRANSFER : fn;
    return RDCUCL_OK;
}

/* ------------------------------------------------------------------ */
/* A pipe and its transfers                                           */
/* ------------------------------------------------------------------ */

RDCUCL_STATUS RdcuClAuPipeInit(const UCHAR *endpoint, ULONG speed,
                               const RDCUCL_PIPE_CAPS *caps, ULONG max_slots,
                               RDCUCL_AU_PIPE *pipe)
{
    ULONG type;
    ULONG mps;

    if (endpoint == 0 || caps == 0 || pipe == 0 ||
        endpoint[0] < 7 || endpoint[1] != 5) {
        return RDCUCL_E_PARAM;
    }
    type = (ULONG)endpoint[3] & 3UL;
    mps = ((ULONG)endpoint[4] | ((ULONG)endpoint[5] << 8)) & 0x7FFUL;
    if (type == RDCUCL_AU_EP_CONTROL || mps == 0) {
        return RDCUCL_E_PARAM;
    }
    if (caps->Transfers < 1 || caps->Transfers > max_slots ||
        caps->MaxLength < 1 || caps->MaxLength > RDCUCL_AU_MAX_TRANSFER) {
        return RDCUCL_E_PARAM;
    }
    if (type == RDCUCL_AU_EP_ISOCH ? caps->MaxPackets < 1 : caps->MaxPackets != 0) {
        return RDCUCL_E_PARAM;
    }
    if (type != RDCUCL_AU_EP_INTERRUPT) {
        if (caps->Interval != 0) {
            return RDCUCL_E_PARAM;
        }
    } else if (speed >= RDCUCL_SPEED_HIGH ? caps->Interval > 16 : caps->Interval > 255) {
        return RDCUCL_E_PARAM;
    }
    pipe->State = RDCUCL_AU_P_OPEN;
    pipe->Type = type;
    pipe->In = (endpoint[2] & 0x80U) != 0 ? 1UL : 0UL;
    pipe->MaxPacket = mps;
    pipe->Transfers = caps->Transfers;
    pipe->MaxLength = caps->MaxLength;
    pipe->MaxPackets = caps->MaxPackets;
    pipe->Streams = 0;
    pipe->Inflight = 0;
    return RDCUCL_OK;
}

/* The isochronous packets in the URB's form (question 605): at least
   one and at most MaxPackets, back to back in order from inside the
   buffer, each one byte or more, the last ending at Length. */
static BOOLEAN AuIsoLayout(const RDCUCL_AU_PIPE *pipe, const RDCUCL_XFER *xfer)
{
    ULONG i;
    ULONG at;

    if (xfer->Packets == 0 || xfer->PacketCount == 0 ||
        xfer->PacketCount > pipe->MaxPackets) {
        return FALSE;
    }
    at = xfer->Packets[0].Offset;
    if (at >= xfer->Length) {
        return FALSE;
    }
    for (i = 0; i < xfer->PacketCount; i++) {
        const RDCUCL_ISO_PACKET *p = &xfer->Packets[i];
        if (p->Offset != at || p->Length == 0 || p->Length > xfer->Length - at) {
            return FALSE;
        }
        at += p->Length;
    }
    return (BOOLEAN)(at == xfer->Length);
}

RDCUCL_STATUS RdcuClAuAdmit(RDCUCL_AU_PIPE *pipe, const RDCUCL_XFER *xfer)
{
    if (pipe == 0 || xfer == 0) {
        return RDCUCL_E_PARAM;
    }
    if (pipe->State == RDCUCL_AU_P_DRAINING || pipe->State == RDCUCL_AU_P_GATED ||
        pipe->State == RDCUCL_AU_P_HELD || pipe->State == RDCUCL_AU_P_SHUT) {
        return RDCUCL_E_REFUSED;
    }
    if (pipe->State != RDCUCL_AU_P_OPEN || xfer->Complete == 0 ||
        xfer->Length > pipe->MaxLength || (xfer->Length != 0 && xfer->Buffer == 0)) {
        return RDCUCL_E_PARAM;
    }
    if (pipe->Streams == 0 ? xfer->StreamId != 0
                           : (xfer->StreamId == 0 || xfer->StreamId > pipe->Streams)) {
        return RDCUCL_E_PARAM;
    }
    if (pipe->Type == RDCUCL_AU_EP_ISOCH) {
        if (!AuIsoLayout(pipe, xfer)) {
            return RDCUCL_E_PARAM;
        }
    } else if (xfer->Packets != 0 || xfer->PacketCount != 0) {
        return RDCUCL_E_PARAM;
    }
    if (pipe->Inflight >= pipe->Transfers) {
        return RDCUCL_E_BUSY;
    }
    pipe->Inflight++;
    return RDCUCL_OK;
}

void RdcuClAuRetire(RDCUCL_AU_PIPE *pipe)
{
    if (pipe != 0 && pipe->Inflight != 0) {
        pipe->Inflight--;
    }
}

void RdcuClAuBulkPlan(const RDCUCL_AU_PIPE *pipe, const RDCUCL_XFER *xfer,
                      RDCUCL_AU_BULK *out)
{
    out->TransferFlags = 0;
    out->ZeroPacket = 0;
    if (pipe->In) {
        /* the short judged by RdcuClAuBulkEnd, the pipe never halted for
           it (question 604) */
        out->TransferFlags = RDCUCL_AU_TF_IN | RDCUCL_AU_TF_SHORT_OK;
        return;
    }
    if ((xfer->Flags & RDCUCL_XF_ZERO_PACKET) != 0 && xfer->Length != 0 &&
        pipe->MaxPacket != 0 && xfer->Length % pipe->MaxPacket == 0) {
        out->ZeroPacket = 1;
    }
}

RDCUCL_STATUS RdcuClAuBulkEnd(const RDCUCL_AU_PIPE *pipe,
                              const RDCUCL_XFER *xfer, RDCUCL_STATUS status,
                              RDCUCL_STATUS zlp_status, ULONG *actual)
{
    if (*actual > xfer->Length) {
        /* A successful IN with an impossible count proves no prefix. */
        if (pipe->In && status == RDCUCL_OK) {
            status = RDCUCL_E_BABBLE;
        }
        *actual = xfer->Length;
    }
    if (status != RDCUCL_OK) {
        return status;
    }
    if (pipe->In && *actual < xfer->Length &&
        (xfer->Flags & RDCUCL_XF_SHORT_OK) == 0) {
        return RDCUCL_E_SHORT;
    }
    if (!pipe->In && zlp_status != RDCUCL_OK) {
        return zlp_status;
    }
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuClAuIsoPlan(const RDCUCL_AU_PIPE *pipe,
                              const RDCUCL_XFER *xfer, ULONG *flags)
{
    if (pipe == 0 || xfer == 0 || flags == 0 ||
        pipe->Type != RDCUCL_AU_EP_ISOCH || !AuIsoLayout(pipe, xfer)) {
        return RDCUCL_E_PARAM;
    }
    *flags = pipe->In ? (RDCUCL_AU_TF_IN | RDCUCL_AU_TF_SHORT_OK) : 0UL;
    if ((xfer->Flags & RDCUCL_XF_ISO_ASAP) != 0) {
        *flags |= RDCUCL_AU_TF_ASAP;
    }
    return RDCUCL_OK;
}

ULONG RdcuClAuIsoPacketEnd(const RDCUCL_AU_PIPE *pipe, RDCUCL_ISO_PACKET *pkt,
                           ULONG usbd, ULONG length)
{
    /* a packet's status has no IRP of its own: success for the NTSTATUS */
    pkt->Status = RdcuClAuMapStatus(0UL, usbd, RDCUCL_AU_HOW_NONE);
    if (pipe->In) {
        if (length > pkt->Length) {
            /* An impossible count proves none of the packet's bytes. */
            if (pkt->Status == RDCUCL_OK) {
                pkt->Status = RDCUCL_E_BABBLE;
            }
            pkt->Actual = 0;
        } else {
            pkt->Actual = length;
        }
    } else {
        pkt->Actual = pkt->Status == RDCUCL_OK ? pkt->Length : 0UL;
    }
    return pkt->Actual;
}

RDCUCL_STATUS RdcuClAuIsoEnd(RDCUCL_XFER *xfer, RDCUCL_STATUS status,
                             ULONG start_frame, ULONG *actual)
{
    ULONG i;
    ULONG sum = 0;

    for (i = 0; i < xfer->PacketCount; i++) {
        RDCUCL_ISO_PACKET *p = &xfer->Packets[i];

        if (status != RDCUCL_OK) {
            /* the transfer did not run: no packet stands as delivered */
            if (p->Status == RDCUCL_OK) {
                p->Status = status;
            }
            p->Actual = 0;
        }
        sum += p->Actual;
    }
    xfer->StartFrame = start_frame;
    *actual = sum;
    return status;
}

/* ------------------------------------------------------------------ */
/* The configuration descriptor                                       */
/* ------------------------------------------------------------------ */

#define AU_DT_INTERFACE     4U
#define AU_DT_ENDPOINT      5U
#define AU_DT_SS_COMPANION  0x30U

/* The walk's one rule for every descriptor: bLength 2 or more and within
   the configuration. Returns the next offset, or 0 when the walk must
   stop with an error. */
static ULONG AuNext(const UCHAR *config, ULONG length, ULONG at)
{
    ULONG b;

    if (length - at < 2) {
        return 0;
    }
    b = config[at];
    if (b < 2 || b > length - at) {
        return 0;
    }
    if ((config[at + 1] == AU_DT_INTERFACE && b < 9) ||
        (config[at + 1] == AU_DT_ENDPOINT && b < 7) ||
        (config[at + 1] == AU_DT_SS_COMPANION && b < 6)) {
        return 0;
    }
    return at + b;
}

/* Walks to the interface descriptor of (interface_number, alternate),
   or to the one holding endpoint; answers its offset, the endpoint's
   index, and the endpoints present after it before the next interface. */
static RDCUCL_STATUS AuWalk(const UCHAR *config, ULONG length,
                            ULONG want_if, ULONG want_alt,
                            const UCHAR *endpoint, ULONG *found_if,
                            ULONG *found_alt, ULONG *index, ULONG *count)
{
    ULONG at;
    ULONG next;
    LONG cur = -1;          /* offset of the current interface descriptor */
    ULONG seen = 0;         /* endpoints after it */
    LONG hit = -1;          /* the interface descriptor matched */
    ULONG hit_seen = 0;

    if (config == 0 || length < 9 || config[1] != 2) {
        return RDCUCL_E_PARAM;
    }
    if (config[0] < 9 || config[0] > length) {
        return RDCUCL_E_PARAM;
    }
    at = config[0];
    while (at < length) {
        next = AuNext(config, length, at);
        if (next == 0) {
            return RDCUCL_E_PARAM;
        }
        if (config[at + 1] == AU_DT_INTERFACE) {
            if (hit >= 0 && endpoint == 0) {
                break;
            }
            cur = (LONG)at;
            seen = 0;
            if (endpoint == 0 && config[at + 2] == want_if &&
                config[at + 3] == want_alt) {
                hit = cur;
            }
        } else if (config[at + 1] == AU_DT_ENDPOINT && cur >= 0) {
            if (endpoint != 0 && config + at == endpoint) {
                if (seen >= config[cur + 4]) {
                    return RDCUCL_E_PARAM;
                }
                *found_if = config[cur + 2];
                *found_alt = config[cur + 3];
                *index = seen;
                return RDCUCL_OK;
            }
            seen++;
            if (hit == cur) {
                hit_seen = seen;
            }
        }
        at = next;
    }
    if (endpoint != 0 || hit < 0) {
        return RDCUCL_E_PARAM;
    }
    if (hit_seen < config[hit + 4]) {
        return RDCUCL_E_PARAM;
    }
    *count = config[hit + 4];
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuClAuAltEndpoints(const UCHAR *config, ULONG length,
                                   ULONG interface_number, ULONG alternate,
                                   ULONG *count)
{
    ULONG a;
    ULONG b;
    ULONG c;

    if (count == 0) {
        return RDCUCL_E_PARAM;
    }
    return AuWalk(config, length, interface_number, alternate, 0, &a, &b, &c, count);
}

RDCUCL_STATUS RdcuClAuPipePlace(const UCHAR *config, ULONG length,
                                const UCHAR *endpoint, ULONG *interface_number,
                                ULONG *alternate, ULONG *index)
{
    ULONG n;

    if (endpoint == 0 || interface_number == 0 || alternate == 0 ||
        index == 0) {
        return RDCUCL_E_PARAM;
    }
    return AuWalk(config, length, 0, 0, endpoint, interface_number, alternate, index, &n);
}

ULONG RdcuClAuEndpointStreams(const UCHAR *config, ULONG length,
                              const UCHAR *endpoint)
{
    ULONG at;
    ULONG n;
    ULONG a;
    ULONG b;
    ULONG c;

    if (RdcuClAuPipePlace(config, length, endpoint, &a, &b, &c) != RDCUCL_OK) {
        return 0;
    }
    if ((endpoint[3] & 3U) != RDCUCL_AU_EP_BULK) {
        return 0;
    }
    at = (ULONG)(endpoint - config) + endpoint[0];
    if (length - at < 6 || config[at] < 6 || config[at] > length - at ||
        config[at + 1] != AU_DT_SS_COMPANION) {
        return 0;
    }
    n = config[at + 3] & 0x1FUL;
    if (n == 0) {
        return 0;
    }
    /* USB 3.2 9.6.7: MaxStreams 1 to 16 for bulk; more is reserved */
    if (n > 16) {
        return 0;
    }
    return 1UL << n;
}

ULONG RdcuClAuSpeedOf(const UCHAR *config, ULONG length)
{
    ULONG at;
    ULONG next;
    ULONG high = 0;
    ULONG super = 0;
    ULONG type;
    ULONG raw;

    if (config == 0 || length < 9 || config[1] != 2 ||
        config[0] < 9 || config[0] > length) {
        return RDCUCL_SPEED_FULL;
    }
    at = config[0];
    while (at < length) {
        next = AuNext(config, length, at);
        if (next == 0) {
            return RDCUCL_SPEED_FULL;
        }
        if (config[at + 1] == AU_DT_SS_COMPANION) {
            /* noted; the walk still checks the rest */
            super = 1;
        }
        if (config[at + 1] == AU_DT_ENDPOINT) {
            type = config[at + 3] & 3UL;
            raw = (ULONG)config[at + 4] | ((ULONG)config[at + 5] << 8);
            if (type == RDCUCL_AU_EP_BULK && (raw & 0x7FFUL) == 512) {
                high = 1;
            } else if (type == RDCUCL_AU_EP_INTERRUPT &&
                       ((raw & 0x7FFUL) > 64 || (raw & 0x1800UL) != 0)) {
                high = 1;
            } else if (type == RDCUCL_AU_EP_ISOCH &&
                       ((raw & 0x7FFUL) > 1023 || (raw & 0x1800UL) != 0)) {
                high = 1;
            }
        }
        at = next;
    }
    if (super) {
        return RDCUCL_SPEED_SUPER;
    }
    return high ? RDCUCL_SPEED_HIGH : RDCUCL_SPEED_FULL;
}

ULONG RdcuClAuDropSuperCompanions(UCHAR *config, ULONG length)
{
    ULONG at;
    ULONG kept;
    ULONG end;

    if (config == 0 || length < 9 || length > 0xFFFFUL ||
        config[1] != 2 || config[0] < 9 || config[0] > length) {
        return 0;
    }

    /* Check the whole walk before moving bytes so failure leaves the copy intact. */
    at = config[0];
    while (at < length) {
        end = AuNext(config, length, at);
        if (end == 0) {
            return 0;
        }
        at = end;
    }

    at = config[0];
    kept = at;
    while (at < length) {
        end = at + config[at];
        if (config[at + 1] == AU_DT_SS_COMPANION) {
            at = end;
        } else {
            while (at < end) {
                config[kept++] = config[at++];
            }
        }
    }
    config[2] = (UCHAR)kept;
    config[3] = (UCHAR)(kept >> 8);
    return kept;
}

ULONG RdcuClAuFitHighBulk(UCHAR *config, ULONG length)
{
    ULONG at;
    ULONG next;
    ULONG raw;
    ULONG changed = 0;

    if (config == 0 || length < 9 || config[1] != 2 ||
        config[0] < 9 || config[0] > length) {
        return 0;
    }
    at = config[0];
    while (at < length) {
        next = AuNext(config, length, at);
        if (next == 0) {
            break;
        }
        if (config[at + 1] == AU_DT_ENDPOINT &&
            (config[at + 3] & 3U) == RDCUCL_AU_EP_BULK) {
            raw = (ULONG)config[at + 4] | ((ULONG)config[at + 5] << 8);
            if ((raw & 0x7FFUL) > 512) {
                /* bits 15:11 are reserved for a bulk endpoint: 0 */
                config[at + 4] = 0x00;
                config[at + 5] = 0x02;
                changed++;
            }
        }
        at = next;
    }
    return changed;
}

/* ------------------------------------------------------------------ */
/* Streams: the mapping                                               */
/* ------------------------------------------------------------------ */

ULONG RdcuClAuStreamsLimit(ULONG endpoint_streams, ULONG bus_streams)
{
    ULONG n = endpoint_streams;

    if (bus_streams < n) {
        n = bus_streams;
    }
    if (RDCUCL_AU_WS_MAX < n) {
        n = RDCUCL_AU_WS_MAX;
    }
    return n;
}

ULONG RdcuClAuDeclToWin(ULONG contract_flags)
{
    return (contract_flags & RDCUCL_STREAMS_CLIENT_RECOVERS) != 0
        ? RDCUCL_AU_WS_F_CLIENT_RECOVERS : 0UL;
}

ULONG RdcuClAuDeclToContract(ULONG windows_flags)
{
    return (windows_flags & RDCUCL_AU_WS_F_CLIENT_RECOVERS) != 0
        ? RDCUCL_STREAMS_CLIENT_RECOVERS : 0UL;
}

ULONG RdcuClAuAnswerToContract(ULONG windows_flags)
{
    return (windows_flags & RDCUCL_AU_WS_F_HC_FLAGGED) != 0
        ? RDCUCL_STREAMS_HC_FLAGGED : 0UL;
}

ULONG RdcuClAuAnswerToWin(ULONG contract_flags)
{
    return (contract_flags & RDCUCL_STREAMS_HC_FLAGGED) != 0
        ? RDCUCL_AU_WS_F_HC_FLAGGED : 0UL;
}

ULONG RdcuClAuAcked(ULONG windows_flags)
{
    return (windows_flags & RDCUCL_AU_WS_F_ACK_CONTRACT) != 0 ? 1UL : 0UL;
}

RDCUCL_STATUS RdcuClAuStreamsStatus(ULONG windows_status)
{
    switch (windows_status) {
    case RDCUCL_AU_WS_SUCCESS:
        return RDCUCL_OK;
    case RDCUCL_AU_WS_NO_CONTROLLER:
    case RDCUCL_AU_WS_NO_ENDPOINT:
        return RDCUCL_E_NOT_SUPPLIED;
    case RDCUCL_AU_WS_INVALID_PIPE:
    case RDCUCL_AU_WS_INVALID_REQUEST:
    case RDCUCL_AU_WS_NOT_OPEN:
        return RDCUCL_E_PARAM;
    case RDCUCL_AU_WS_ALREADY_OPEN:
        return RDCUCL_E_BUSY;
    case RDCUCL_AU_WS_NO_RESOURCES:
        return RDCUCL_E_NOMEM;
    default:
        return RDCUCL_E_FAILED;
    }
}

/* ------------------------------------------------------------------ */
/* Streams through the bus (record 0031, section 16)                  */
/* ------------------------------------------------------------------ */

static void AuPut32(UCHAR *at, ULONG v)
{
    at[0] = (UCHAR)(v & 0xFFUL);
    at[1] = (UCHAR)((v >> 8) & 0xFFUL);
    at[2] = (UCHAR)((v >> 16) & 0xFFUL);
    at[3] = (UCHAR)((v >> 24) & 0xFFUL);
}

static ULONG AuGet32(const UCHAR *at)
{
    return (ULONG)at[0] | ((ULONG)at[1] << 8) | ((ULONG)at[2] << 16) | ((ULONG)at[3] << 24);
}

ULONG RdcuClAuSextBytes(ULONG pointer_bytes)
{
    if (pointer_bytes == 4) {
        return RDCUCL_AU_SEXT_BYTES_32;
    }
    if (pointer_bytes == 8) {
        return RDCUCL_AU_SEXT_BYTES_64;
    }
    return 0;
}

static int AuSextOp(ULONG op)
{
    return op == RDCUCL_AU_SEXT_OP_QUERY || op == RDCUCL_AU_SEXT_OP_DECLARE ||
           op == RDCUCL_AU_SEXT_OP_READ;
}

ULONG RdcuClAuSextFill(UCHAR *buf, ULONG bytes, ULONG pointer_bytes,
                       ULONG op, ULONG contract_flags)
{
    ULONG size = RdcuClAuSextBytes(pointer_bytes);
    ULONG i;

    if (buf == 0 || size == 0 || bytes < size || !AuSextOp(op)) {
        return 0;
    }
    for (i = 0; i < size; i++) {
        buf[i] = 0;
    }
    AuPut32(buf + RDCUCL_AU_SEXT_AT_SIGNATURE, RDCUCL_AU_SEXT_SIGNATURE);
    AuPut32(buf + RDCUCL_AU_SEXT_AT_VERSION, RDCUCL_AU_SEXT_VERSION);
    AuPut32(buf + RDCUCL_AU_SEXT_AT_SIZE, size);
    AuPut32(buf + RDCUCL_AU_SEXT_AT_OPERATION, op);
    /* the client's half alone, and only where it declares (record 0011,
       section 5.4: a bus never sees a bit of its own half set by us) */
    AuPut32(buf + RDCUCL_AU_SEXT_AT_FLAGS(pointer_bytes),
            op == RDCUCL_AU_SEXT_OP_DECLARE ? RdcuClAuDeclToWin(contract_flags) : 0UL);
    AuPut32(buf + RDCUCL_AU_SEXT_AT_STATUS(pointer_bytes), RDCUCL_AU_SEXT_UNANSWERED);
    return RDCUCL_AU_SEXT_AT_HANDLE;
}

RDCUCL_STATUS RdcuClAuSextRead(const UCHAR *buf, ULONG bytes,
                               ULONG pointer_bytes, ULONG op,
                               ULONG ntstatus, RDCUCL_AU_SEXT *answer)
{
    ULONG size = RdcuClAuSextBytes(pointer_bytes);
    ULONG flags;
    ULONG status;
    ULONG version;
    RDCUCL_STATUS r;

    if (answer == 0) {
        return RDCUCL_E_PARAM;
    }
    answer->Present = 0;
    answer->Status = RDCUCL_E_PARAM;
    answer->HcFlags = 0;
    answer->Acked = 0;
    answer->Streams = 0;
    answer->Version = 0;
    if (buf == 0 || size == 0 || bytes < size || !AuSextOp(op)) {
        return RDCUCL_E_PARAM;
    }
    flags = AuGet32(buf + RDCUCL_AU_SEXT_AT_FLAGS(pointer_bytes));
    status = AuGet32(buf + RDCUCL_AU_SEXT_AT_STATUS(pointer_bytes));
    version = AuGet32(buf + RDCUCL_AU_SEXT_AT_VERSION);
    if (ntstatus == RDCUCL_AU_NT_NOT_SUPPORTED || ntstatus == RDCUCL_AU_NT_INVALID_DEVICE_REQUEST ||
        status == RDCUCL_AU_SEXT_UNANSWERED) {
        /* a bus without the extension: group B alone */
        answer->Status = RDCUCL_E_NOT_SUPPLIED;
        return RDCUCL_E_NOT_SUPPLIED;
    }
    answer->Present = 1;
    answer->Version = version;
    if (op != RDCUCL_AU_SEXT_OP_READ) {
        answer->HcFlags = RdcuClAuAnswerToContract(flags);
    }
    if (ntstatus == RDCUCL_AU_NT_NO_SUCH_DEVICE) {
        r = RDCUCL_E_GONE;
    } else if (RDCUCL_AU_NT_SUCCESS(ntstatus) && status == RDCUCL_AU_WS_SUCCESS) {
        r = (version >= 1 && version <= RDCUCL_AU_SEXT_VERSION) ? RDCUCL_OK : RDCUCL_E_FAILED;
    } else {
        r = RdcuClAuStreamsStatus(status);
        if (r == RDCUCL_OK) {
            /* Status says success where the IRP says not */
            r = RDCUCL_E_FAILED;
        }
    }
    if (r == RDCUCL_OK) {
        answer->Streams = AuGet32(buf + RDCUCL_AU_SEXT_AT_STREAMS(pointer_bytes));
        if (op == RDCUCL_AU_SEXT_OP_READ) {
            answer->Acked = RdcuClAuAcked(flags);
        }
    }
    answer->Status = r;
    return r;
}

ULONG RdcuClAuCapRead(ULONG ntstatus, ULONG result_length,
                      const UCHAR *out)
{
    if (!RDCUCL_AU_NT_SUCCESS(ntstatus) || result_length != 2 || out == 0) {
        return 0;
    }
    return (ULONG)out[0] | ((ULONG)out[1] << 8);
}

RDCUCL_STATUS RdcuClAuOpenEntry(ULONG index, ULONG stream_id,
                                ULONG handle_present)
{
    if (index >= RDCUCL_AU_WS_MAX || stream_id != index + 1UL || handle_present == 0) {
        return RDCUCL_E_IO;
    }
    return RDCUCL_OK;
}
