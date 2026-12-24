/*
 * rdcuhcwm.c - the HID class stand-in's WDM file, its part with no system
 * header (design record 0023, section 10, step 3): the minidriver's
 * request made from the part's, a Plug and Play request's meaning, the
 * work entry's and the timer's runs, what the registry gives, and a log
 * line with its end. The interface and the rules are rdcuhcwm.h's.
 *
 * Written new here; nothing of it is taken from a source project.
 *
 * C89, ASCII.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "rdcuhcwm.h"

/* ------------------------------------------------------------------ */
/* A request of the part as the minidriver's request                  */
/* ------------------------------------------------------------------ */

int RdcuHcFormOf(const RDCUHC_REQ *Req, RDCUHC_XFER *Packet, RDCUHC_FORM *Form)
{
    ULONG code;

    switch (Req->Op) {
    case RDCUHC_RQ_DEVICE_DESC:
        code = RDCUHC_IOCTL_DEVICE_DESC;
        break;
    case RDCUHC_RQ_ATTRIBUTES:
        code = RDCUHC_IOCTL_ATTRIBUTES;
        break;
    case RDCUHC_RQ_REPORT_DESC:
        code = RDCUHC_IOCTL_REPORT_DESC;
        break;
    case RDCUHC_RQ_READ:
        code = RDCUHC_IOCTL_READ;
        break;
    case RDCUHC_RQ_WRITE:
        code = RDCUHC_IOCTL_WRITE;
        break;
    case RDCUHC_RQ_GET_FEATURE:
        code = RDCUHC_IOCTL_GET_FEATURE;
        break;
    case RDCUHC_RQ_SET_FEATURE:
        code = RDCUHC_IOCTL_SET_FEATURE;
        break;
    default:
        return 0;
    }
    Form->Code = code;
    if (Req->Op == RDCUHC_RQ_WRITE || Req->Op == RDCUHC_RQ_GET_FEATURE || Req->Op == RDCUHC_RQ_SET_FEATURE) {
        /* the minidriver finds the report through the packet (hidclass.h 118-122) */
        Packet->reportBuffer = Req->Buf;
        Packet->reportBufferLen = Req->Len;
        Packet->reportId = Req->Id;
        Form->UserBuffer = Packet;
        if (Req->Op == RDCUHC_RQ_GET_FEATURE) {
            Form->InLength = 0;
            Form->OutLength = (ULONG)sizeof(RDCUHC_XFER);
        } else {
            Form->InLength = (ULONG)sizeof(RDCUHC_XFER);
            Form->OutLength = 0;
        }
    } else {
        /* METHOD_NEITHER: the minidriver writes Irp->UserBuffer up to the output length */
        Form->UserBuffer = Req->Buf;
        Form->InLength = 0;
        Form->OutLength = Req->Len;
    }
    return 1;
}

/* ------------------------------------------------------------------ */
/* Plug and Play                                                      */
/* ------------------------------------------------------------------ */

ULONG RdcuHcPnpAction(UCHAR Minor, int Stopped)
{
    switch (Minor) {
    case RDCUHC_MN_START:
        return RDCUHC_PA_START;
    case RDCUHC_MN_STOP:
    case RDCUHC_MN_SURPRISE_REMOVAL:
        /* a surprise removal stops the part as a stop does; the minidriver is given the
           request it came as. One that follows a stop finds the part stopped already */
        return Stopped ? RDCUHC_PA_PASS : RDCUHC_PA_STOP;
    case RDCUHC_MN_REMOVE:
        return RDCUHC_PA_REMOVE;
    default:
        return RDCUHC_PA_PASS;
    }
}

/* ------------------------------------------------------------------ */
/* The runs                                                           */
/* ------------------------------------------------------------------ */

/* A due time no later than another on the wrapping clock (the horizon is under 2^31) */
static int NoLater(ULONG A, ULONG B)
{
    return (LONG)(A - B) <= 0;
}

static ULONG Arm(RDCUHC_RUN *R, ULONG Now, ULONG Ms, ULONG *ArmMs)
{
    ULONG due = Now + Ms;

    if (R->Armed) {
        if (NoLater(R->Due, due)) {
            return RDCUHC_RN_NONE;      /* an earlier one stands */
        }
        R->Due = due;
        *ArmMs = Ms;
        return RDCUHC_RN_REARM;
    }
    R->Armed = 1;
    R->Due = due;
    *ArmMs = Ms;
    return RDCUHC_RN_ARM;
}

ULONG RdcuHcWkAsk(RDCUHC_RUN *R, ULONG Now, ULONG Ms, ULONG *ArmMs)
{
    if (R->Flushed) {
        return RDCUHC_RN_NONE;
    }
    if (Ms != 0) {
        return Arm(R, Now, Ms, ArmMs);
    }
    if (R->Running) {
        R->Again = 1;
        return RDCUHC_RN_NONE;
    }
    if (R->Queued) {
        return RDCUHC_RN_NONE;
    }
    R->Queued = 1;
    return RDCUHC_RN_QUEUE;
}

ULONG RdcuHcWkFired(RDCUHC_RUN *R)
{
    R->Armed = 0;
    if (R->Flushed) {
        return RDCUHC_RN_NONE;
    }
    if (R->Running) {
        R->Again = 1;
        return RDCUHC_RN_NONE;
    }
    if (R->Queued) {
        return RDCUHC_RN_NONE;
    }
    R->Queued = 1;
    return RDCUHC_RN_QUEUE;
}

ULONG RdcuHcWkBegin(RDCUHC_RUN *R)
{
    R->Queued = 0;
    if (R->Flushed) {
        return RDCUHC_RN_NONE;
    }
    R->Running = 1;
    R->Again = 0;
    return RDCUHC_RN_RUN;
}

ULONG RdcuHcWkEnd(RDCUHC_RUN *R)
{
    R->Running = 0;
    if (R->Again && !R->Flushed) {
        R->Again = 0;
        R->Queued = 1;
        return RDCUHC_RN_QUEUE;
    }
    R->Again = 0;
    return RDCUHC_RN_NONE;
}

ULONG RdcuHcTmAt(RDCUHC_RUN *R, ULONG Now, ULONG Ms, ULONG *ArmMs)
{
    ULONG due = Now + Ms;

    if (R->Flushed) {
        return RDCUHC_RN_NONE;
    }
    if (R->Running) {
        /* not armed while its call runs, so that a second call never runs beside it: the
           earliest asked is kept and armed when the run ends */
        if (!R->Again || !NoLater(R->Due, due)) {
            R->Again = 1;
            R->Due = due;
        }
        return RDCUHC_RN_NONE;
    }
    return Arm(R, Now, Ms, ArmMs);
}

ULONG RdcuHcTmBegin(RDCUHC_RUN *R)
{
    R->Armed = 0;
    if (R->Flushed) {
        return RDCUHC_RN_NONE;
    }
    R->Running = 1;
    return RDCUHC_RN_RUN;
}

ULONG RdcuHcTmEnd(RDCUHC_RUN *R, ULONG Now, ULONG *ArmMs)
{
    R->Running = 0;
    if (R->Again && !R->Flushed) {
        R->Again = 0;
        R->Armed = 1;
        *ArmMs = (LONG)(R->Due - Now) > 0 ? R->Due - Now : 0;
        return RDCUHC_RN_ARM;
    }
    R->Again = 0;
    return RDCUHC_RN_NONE;
}

void RdcuHcRunFlush(RDCUHC_RUN *R)
{
    R->Flushed = 1;
    R->Again = 0;
}

void RdcuHcRunCancelled(RDCUHC_RUN *R)
{
    R->Armed = 0;
}

int RdcuHcRunIdle(const RDCUHC_RUN *R)
{
    return !R->Armed && !R->Queued && !R->Running;
}

/* ------------------------------------------------------------------ */
/* What the registry gives                                            */
/* ------------------------------------------------------------------ */

int RdcuHcRegNumber(ULONG Type, const UCHAR *Data, ULONG Length, ULONG *Value)
{
    if ((Type != RDCUHC_REG_DWORD && Type != RDCUHC_REG_BINARY) || Length != 4 || Data == 0) {
        return 0;
    }
    *Value = (ULONG)Data[0] | ((ULONG)Data[1] << 8) | ((ULONG)Data[2] << 16) | ((ULONG)Data[3] << 24);
    return 1;
}

ULONG RdcuHcSettingOf(const RDCUCL_SETTING *S, int Have, ULONG Value)
{
    if (Have && Value >= S->Min && Value <= S->Max) {
        return Value;
    }
    return S->Default;
}

ULONG RdcuHcNtVersion(const USHORT *Text, ULONG Bytes)
{
    ULONG n = Bytes / 2, i = 0, major = 0, minor = 0, digits = 0;

    /* a REG_SZ's length may count its terminating zero */
    while (n != 0 && Text[n - 1] == 0) {
        n--;
    }
    if (n == 0 || Text[0] < '0' || Text[0] > '9') {
        return 0;
    }
    while (i < n && Text[i] >= '0' && Text[i] <= '9') {
        major = major * 10 + (ULONG)(Text[i] - '0');
        if (major > 255) {
            return 0;
        }
        i++;
    }
    if (i >= n || Text[i] != '.') {
        return 0;
    }
    i++;
    while (i < n && Text[i] >= '0' && Text[i] <= '9') {
        if (digits == 2) {
            return 0;
        }
        minor = minor * 10 + (ULONG)(Text[i] - '0');
        digits++;
        i++;
    }
    if (i != n || digits == 0) {
        return 0;
    }
    if (digits == 1) {
        minor *= 10;                    /* "3.1" is 3.10, "4.0" is 4.00 */
    }
    return (major << 8) | minor;
}

/* ------------------------------------------------------------------ */
/* The log                                                            */
/* ------------------------------------------------------------------ */

ULONG RdcuHcLogText(char *Buf, ULONG Size, const char *Text)
{
    ULONG n = 0;

    if (Size == 0) {
        return 0;
    }
    if (Text == 0 || Size < 2) {
        Buf[0] = 0;
        return 0;
    }
    while (n < Size - 2 && Text[n] != 0) {
        Buf[n] = Text[n];
        n++;
    }
    Buf[n++] = '\n';
    Buf[n] = 0;
    return n;
}

/* ------------------------------------------------------------------ */
/* The entries of a driver object the stand-in takes                  */
/* ------------------------------------------------------------------ */

void RdcuHcTake(const void *Entries[], const void *Prev[], const void *Self)
{
    ULONG m;

    for (m = 0; m < RDCUHC_MJ_COUNT; m++) {
        Prev[m] = Entries[m] != Self ? Entries[m] : 0;
        Entries[m] = Self;
    }
}

ULONG RdcuHcRoute(ULONG Kind, UCHAR Major)
{
    switch (Kind) {
    case RDCUHC_DV_PORT:
        return RDCUHC_RT_PORT;
    case RDCUHC_DV_STATUS:
        return RDCUHC_RT_STATUS;
    case RDCUHC_DV_FDO:
        switch (Major) {
        case RDCUHC_MJ_PNP:
            return RDCUHC_RT_FDO_PNP;
        case RDCUHC_MJ_POWER:
            return RDCUHC_RT_FDO_POWER;
        case RDCUHC_MJ_INTERNAL_CONTROL:
            /* no collection is given to clients (question 505): nothing above sends here */
            return RDCUHC_RT_REFUSE;
        default:
            return RDCUHC_RT_PREV;
        }
    default:
        switch (Major) {
        case RDCUHC_MJ_INTERNAL_CONTROL:
        case RDCUHC_MJ_PNP:
        case RDCUHC_MJ_POWER:
            return RDCUHC_RT_MINI;
        default:
            return RDCUHC_RT_PREV;
        }
    }
}

/* ------------------------------------------------------------------ */
/* The status record                                                  */
/* ------------------------------------------------------------------ */

int RdcuHcStSet(RDCUHC_STKEEP *K, const USHORT *Path, ULONG PathBytes, ULONG Flags, ULONG StoredMs,
                ULONG AppliedMs)
{
    RDCUHC_STATUS *r = &K->Rec;
    UCHAR *b = (UCHAR *)r;
    ULONG i, n;

    if (K->Set) {
        return 0;
    }
    for (i = 0; i < (ULONG)sizeof(*r); i++) {
        b[i] = 0;
    }
    r->Size = (ULONG)sizeof(*r);
    r->Version = RDCUHC_ST_VERSION;
    r->Flags = Flags & (RDCUHC_STF_KEY | RDCUHC_STF_READ);
    r->AppliedMs = AppliedMs;
    r->DefaultMs = RDCUHC_POLL_DEFAULT;
    r->MinMs = RDCUHC_POLL_MIN;
    r->MaxMs = RDCUHC_POLL_MAX;
    if (r->Flags & RDCUHC_STF_READ) {
        r->StoredMs = StoredMs;
        /* the stored number is in force only where the part took it as it is */
        if (StoredMs >= RDCUHC_POLL_MIN && StoredMs <= RDCUHC_POLL_MAX && StoredMs == AppliedMs) {
            r->Flags |= RDCUHC_STF_STORED_USED;
        }
    }
    n = Path != 0 ? PathBytes / 2 : 0;
    if (n != 0) {
        r->Flags |= RDCUHC_STF_PATH;
        r->PathBytes = n * 2;
        if (n > RDCUHC_ST_PATH_CHARS - 1) {
            n = RDCUHC_ST_PATH_CHARS - 1;
            r->Flags |= RDCUHC_STF_PATH_CUT;
        }
        for (i = 0; i < n; i++) {
            r->Path[i] = Path[i];
        }
    }
    K->Set = 1;
    return 1;
}

int RdcuHcStAfter(RDCUHC_STKEEP *K, int Making, int Taken)
{
    if (!K->Set || K->Shown || !Taken) {
        return 0;
    }
    if (Making) {
        K->Rec.Flags |= RDCUHC_STF_REGISTERED;
    }
    K->Shown = 1;
    return 1;
}

LONG RdcuHcStAnswer(const RDCUHC_STKEEP *K, ULONG Code, void *Out, ULONG OutLength, ULONG *Info)
{
    const UCHAR *from = (const UCHAR *)&K->Rec;
    UCHAR *to = (UCHAR *)Out;
    ULONG i, n;

    *Info = 0;
    if (Code != RDCUHC_IOCTL_STATUS || !K->Shown) {
        return RDCUHC_E_INVALID_REQUEST;
    }
    if (Out == 0 || OutLength < RDCUHC_ST_HEAD) {
        return RDCUHC_E_SMALL;
    }
    n = OutLength < K->Rec.Size ? OutLength : K->Rec.Size;
    for (i = 0; i < n; i++) {
        to[i] = from[i];
    }
    *Info = n;
    return RDCUHC_S_OK;
}

ULONG RdcuHcMarkOf(const RDCUHID_INFO *Took, ULONG NTook, ULONG *Value)
{
    *Value = NTook == 1;
    if (NTook != 0 && Took[0].Kind == RDCUHID_TOUCHPAD) {
        return RDCUHC_MARK_PAD;
    }
    if (NTook != 0 && Took[0].Kind == RDCUHID_POINTER && (Took[0].Flags & RDCUHID_F_SCREEN) != 0) {
        return RDCUHC_MARK_SCREEN;
    }
    return RDCUHC_MARK_NONE;
}
