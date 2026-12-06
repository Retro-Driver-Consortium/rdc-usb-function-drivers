/*
 * rdcutnep.c - the CDC-ECM miniport's part with no system header
 * (design record 0039, section 7.2). See rdcutnep.h.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "rdcutnep.h"

static USHORT Le16(const UCHAR *P)
{
    return (USHORT)(P[0] | ((USHORT)P[1] << 8));
}

static ULONG Le32(const UCHAR *P)
{
    return (ULONG)P[0] | ((ULONG)P[1] << 8) | ((ULONG)P[2] << 16) | ((ULONG)P[3] << 24);
}

/* Every descriptor from Start lies inside Length with a length of 2 or more;
   the configuration descriptor's own wTotalLength bounds the walk. */
static ULONG WalkEnd(const UCHAR *C, ULONG Length)
{
    ULONG total, at;
    if (Length < 9 || C[0] < 9 || C[1] != RDCUTN_DT_CONFIG) {
        return 0;
    }
    total = Le16(C + 2);
    if (total > Length || total < 9) {
        return 0;
    }
    for (at = 0; at < total; at += C[at]) {
        if (total - at < 2 || C[at] < 2 || C[at] > total - at) {
            return 0;
        }
    }
    return total;
}

/* The endpoints that follow the interface descriptor at At, until the next
   interface descriptor: the first of each kind asked for. */
static void Endpoints(const UCHAR *C, ULONG End, ULONG At, UCHAR *IntIn, USHORT *IntMax,
                      UCHAR *BulkIn, USHORT *InMax, UCHAR *BulkOut, USHORT *OutMax)
{
    for (At += C[At]; At < End && C[At + 1] != RDCUTN_DT_INTERFACE; At += C[At]) {
        UCHAR addr, kind;
        USHORT max;
        if (C[At + 1] != RDCUTN_DT_ENDPOINT || C[At] < 7) {
            continue;
        }
        addr = C[At + 2];
        kind = (UCHAR)(C[At + 3] & 3);
        max = (USHORT)(Le16(C + At + 4) & 0x07FF);
        if (kind == 3 && (addr & 0x80) && IntIn != 0 && *IntIn == 0) {
            *IntIn = addr;
            *IntMax = max;
        } else if (kind == 2 && (addr & 0x80) && BulkIn != 0 && *BulkIn == 0) {
            *BulkIn = addr;
            *InMax = max;
        } else if (kind == 2 && !(addr & 0x80) && BulkOut != 0 && *BulkOut == 0) {
            *BulkOut = addr;
            *OutMax = max;
        }
    }
}

/* All zero, never written: the start of every answer. */
static RDCUTN_FUNC NoFunc;

int RdcuTnFindEcm(const UCHAR *Config, ULONG Length, RDCUTN_FUNC *F)
{
    const UCHAR *C = Config;
    ULONG end, at, comm = 0;
    int found = 0, haveUnion = 0, haveEth = 0;
    RDCUTN_FUNC f;
    UCHAR dataIf = 0;

    if (C == 0 || F == 0) {
        return RDCUTN_E_BAD;
    }
    end = WalkEnd(C, Length);
    if (end == 0) {
        return RDCUTN_E_BAD;
    }
    f = NoFunc;
    f.ConfigValue = C[5];

    /* The communications interface: alternate 0 of class 02h, subclass 06h,
       its functional descriptors those before the next interface. */
    for (at = C[0]; at < end; at += C[at]) {
        if (C[at + 1] == RDCUTN_DT_INTERFACE && C[at] >= 9) {
            if (found) {
                break;
            }
            if (C[at + 3] == 0 && C[at + 5] == RDCUTN_CLASS_COMM && C[at + 6] == RDCUTN_SUBCLASS_ECM) {
                found = 1;
                comm = at;
                f.CommIf = C[at + 2];
                f.CommEndpoints = C[at + 4];
            }
        } else if (found && C[at + 1] == RDCUTN_DT_CS_INTERFACE && C[at] >= 3) {
            if (C[at + 2] == RDCUTN_CS_UNION && C[at] >= 5 && !haveUnion) {
                /* The union names this interface as its controlling one. */
                if (C[at + 3] == f.CommIf) {
                    haveUnion = 1;
                    dataIf = C[at + 4];
                }
            } else if (C[at + 2] == RDCUTN_CS_ETHERNET && C[at] >= 13 && !haveEth) {
                haveEth = 1;
                f.MacString = C[at + 3];
                f.MaxSegment = Le16(C + at + 8);
            }
        }
    }
    if (!found) {
        return RDCUTN_E_NO_ECM;
    }
    if (!haveUnion || !haveEth || f.MacString == 0) {
        return RDCUTN_E_NO_FUNC;
    }
    Endpoints(C, end, comm, &f.NotifyEp, &f.NotifyMax, 0, 0, 0, 0);
    if (f.NotifyEp == 0) {
        return RDCUTN_E_NO_NOTIFY;
    }

    /* The data interface: the union's subordinate, class 0Ah; its alternate
       0 counted, the first alternate with a bulk IN and a bulk OUT taken. */
    f.DataIf = dataIf;
    for (at = C[0]; at < end; at += C[at]) {
        if (C[at + 1] != RDCUTN_DT_INTERFACE || C[at] < 9 || C[at + 2] != dataIf || C[at + 5] != RDCUTN_CLASS_DATA) {
            continue;
        }
        if (C[at + 3] == 0) {
            f.DataIdleEndpoints = C[at + 4];
        }
        if (f.BulkIn == 0 || f.BulkOut == 0) {
            UCHAR in = 0, out = 0;
            USHORT inMax = 0, outMax = 0;
            Endpoints(C, end, at, 0, 0, &in, &inMax, &out, &outMax);
            if (in != 0 && out != 0 && inMax != 0 && outMax != 0) {
                f.DataAlt = C[at + 3];
                f.DataEndpoints = C[at + 4];
                f.BulkIn = in;
                f.BulkOut = out;
                f.BulkInMax = inMax;
                f.BulkOutMax = outMax;
            }
        }
    }
    if (f.BulkIn == 0 || f.BulkOut == 0) {
        return RDCUTN_E_NO_DATA;
    }
    *F = f;
    return RDCUTN_OK;
}

static int Hex(USHORT W)
{
    if (W >= '0' && W <= '9') {
        return W - '0';
    }
    if (W >= 'A' && W <= 'F') {
        return W - 'A' + 10;
    }
    if (W >= 'a' && W <= 'f') {
        return W - 'a' + 10;
    }
    return -1;
}

int RdcuTnParseMac(const UCHAR *String, ULONG Length, UCHAR Mac[6])
{
    UCHAR m[6];
    ULONG i;
    int any = 0;
    if (String == 0 || Mac == 0 || Length < 26 || String[0] < 26 || String[0] > Length || String[1] != RDCUTN_DT_STRING) {
        return 0;
    }
    for (i = 0; i < 6; i++) {
        int hi = Hex(Le16(String + 2 + 4 * i));
        int lo = Hex(Le16(String + 4 + 4 * i));
        if (hi < 0 || lo < 0) {
            return 0;
        }
        m[i] = (UCHAR)((hi << 4) | lo);
        if (m[i] != 0) {
            any = 1;
        }
    }
    if (!any || (m[0] & 1)) {
        return 0;
    }
    for (i = 0; i < 6; i++) {
        Mac[i] = m[i];
    }
    return 1;
}

int RdcuTnNotify(const UCHAR *Buffer, ULONG Length, RDCUTN_LINK *L)
{
    if (Buffer == 0 || L == 0 || Length < 8 || Buffer[0] != RDCUTN_NOTIFY_TYPE) {
        return RDCUTN_N_NONE;
    }
    /* wIndex (bytes 4 and 5) is not checked: QEMU's usb-net sends 1 there,
       not the communications interface's number (dev-network.c line 1158). */
    if (Buffer[1] == RDCUTN_NOTIFY_CONNECT) {
        UCHAR c = (UCHAR)(Le16(Buffer + 2) != 0);
        if (c == L->Connected) {
            return RDCUTN_N_NONE;
        }
        L->Connected = c;
        return RDCUTN_N_LINK;
    }
    if (Buffer[1] == RDCUTN_NOTIFY_SPEED) {
        ULONG down;
        if (Length < 16 || Le16(Buffer + 6) < 8) {
            return RDCUTN_N_NONE;
        }
        down = Le32(Buffer + 8);
        if (down == 0 || down == L->DownBits) {
            return RDCUTN_N_NONE;
        }
        L->DownBits = down;
        return RDCUTN_N_SPEED;
    }
    return RDCUTN_N_NONE;
}

ULONG RdcuTnLinkSpeed(const RDCUTN_LINK *L)
{
    if (L == 0 || L->DownBits < 100) {
        return 100000;
    }
    return L->DownBits / 100;
}

ULONG RdcuTnNotifyLength(USHORT NotifyMax)
{
    /* CDC 1.2, 6.3.1 and 6.3.3: the 8-byte header plus up to 8 bytes
       of data. Leave room for whole packets so an IN packet fits. */
    ULONG length = 16;
    if (NotifyMax != 0) {
        length = ((length + NotifyMax - 1) / NotifyMax) * NotifyMax;
    }
    if (length > RDCUTN_NOTIFY_MAX) {
        return RDCUTN_NOTIFY_MAX;
    }
    return length;
}

int RdcuTnStatusGone(ULONG NtStatus, ULONG UsbdStatus)
{
    /* WDK ntstatus.h and usb.h, kept here as values for the host build. */
    return NtStatus == 0xC000009DUL ||  /* STATUS_DEVICE_NOT_CONNECTED */
           NtStatus == 0xC00002B6UL ||  /* STATUS_DEVICE_REMOVED */
           NtStatus == 0xC000000EUL ||  /* STATUS_NO_SUCH_DEVICE */
           NtStatus == 0xC0000056UL ||  /* STATUS_DELETE_PENDING */
           UsbdStatus == 0xC0007000UL;  /* USBD_STATUS_DEVICE_GONE */
}

int RdcuTnStatusNoResponse(ULONG NtStatus, ULONG UsbdStatus)
{
    (void)NtStatus;
    return UsbdStatus == 0xC0000005UL;  /* USBD_STATUS_DEV_NOT_RESPONDING */
}

int RdcuTnRetryFailure(RDCUTN_RETRY *Retry, ULONG NtStatus, ULONG UsbdStatus,
                       int Stopping, ULONG *DelayMs)
{
    ULONG delay;

    *DelayMs = 0;
    if (Stopping || RdcuTnStatusGone(NtStatus, UsbdStatus)) {
        return RDCUTN_RETRY_STOP;
    }
    if (Retry->Armed) {
        return RDCUTN_RETRY_JOIN;
    }
    if (Retry->Rounds >= RDCUTN_RETRY_ROUNDS) {
        return RDCUTN_RETRY_DEAD;
    }
    /* Joiners share this delay and the last armed round can still take
       joiners even though it used the last round of the budget. */
    delay = 10UL << Retry->Rounds;
    *DelayMs = delay > 1000 ? 1000 : delay;
    Retry->Rounds++;
    Retry->Armed = 1;
    return RDCUTN_RETRY_WAIT;
}

void RdcuTnRetryFired(RDCUTN_RETRY *Retry)
{
    Retry->Armed = 0;
}

void RdcuTnRetrySuccess(RDCUTN_RETRY *Retry)
{
    Retry->Rounds = 0;
}

int RdcuTnHung(const RDCUTN_RETRY *Retry)
{
    return Retry->Rounds >= RDCUTN_RETRY_HANG_ROUNDS;
}

void RdcuTnRetryReset(RDCUTN_RETRY *Retry)
{
    RdcuTnRetrySuccess(Retry);
    RdcuTnRetryFired(Retry);
}

int RdcuTnRetryNoMem(RDCUTN_RETRY *Retry, int Stopping, ULONG *DelayMs)
{
    *DelayMs = 0;
    if (Stopping) {
        return RDCUTN_RETRY_STOP;
    }
    if (Retry->Armed) {
        return RDCUTN_RETRY_JOIN;
    }
    Retry->Armed = 1;
    *DelayMs = RDCUTN_NOMEM_MS;
    return RDCUTN_RETRY_WAIT;
}

int RdcuTnResetBegin(RDCUTN_RESETS *R, int Host)
{
    if (!Host && RdcuTnResetGaveUp(R)) {
        return 0;
    }
    if (R->Fails < 255) {
        R->Fails++;
    }
    return 1;
}

void RdcuTnResetGood(RDCUTN_RESETS *R)
{
    R->Fails = 0;
}

int RdcuTnResetGaveUp(const RDCUTN_RESETS *R)
{
    return R->Fails >= RDCUTN_RESET_MAX;
}

int RdcuTnWatch(RDCUTN_WATCH *W, ULONG Seq, ULONG AddMs)
{
    const ULONG maxMs = ~(ULONG)0;

    if (Seq == 0 || Seq != W->Seq) {
        W->Seq = Seq;
        W->Ms = 0;
        W->Cancelled = 0;
        return RDCUTN_WATCH_NONE;
    }
    W->Ms = AddMs > maxMs - W->Ms ? maxMs : W->Ms + AddMs;
    if (W->Ms >= RDCUTN_GIVEUP_MS) {
        return RDCUTN_WATCH_GIVEUP;
    }
    if (W->Ms >= RDCUTN_STUCK_MS && !W->Cancelled) {
        W->Cancelled = 1;
        return RDCUTN_WATCH_CANCEL;
    }
    return RDCUTN_WATCH_NONE;
}

int RdcuTnNeedZlp(ULONG FrameLength, USHORT MaxPacket)
{
    if (MaxPacket == 0 || FrameLength == 0) {
        return 0;
    }
    return (FrameLength % MaxPacket) == 0;
}

int RdcuTnFrameOk(ULONG Length, USHORT MaxSegment)
{
    ULONG max = MaxSegment != 0 ? MaxSegment : RDCUTN_FRAME_MAX;
    return Length >= RDCUTN_FRAME_HEADER && Length <= max;
}
