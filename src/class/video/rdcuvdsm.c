/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * rdcuvdsm.c - the webcam front end's WDM file, rdcuvdu.sys (design record
 * 0044, sections 3, 5, 6 and 16; roadmap task 8.2, step 4): a stream class
 * minidriver over the video core (rdcuvdco.h), bound by the WDM host
 * (src/adapt/rdcuclwh.h) on the URB adapter, with the request policy
 * (rdcuvdfl.h), the formats and the conversion (rdcuvdfm.h) and the
 * controls map (rdcuvdpc.h). A WDM 1.0 file: it imports only what Windows
 * 98 first edition and Second Edition both export, and the stream class's
 * calls that STREAM.LIB of the 98 DDK names.
 *
 * Arrived from usb-wdm-free's src/video/uvc98 (commit 8f8ad83): the stream
 * class's dispatch of uvcm1.c, the metadata of uvcmini.c, the KS ranges of
 * uvcfmt.c, the thread, bootstrap and class timer of uvcwork.c and the
 * mapping and completion of uvcport.c and uvcportn.c, rewritten over the
 * WDM host and the core in place of uvcusb.c and uvcwork.c's camera half;
 * more edit than arrival, so written here, function by function after
 * uvc98's (record 0044, section 4). uvc98's notices are kept: its files'
 * licence line, above, and its copyright line, below.
 *
 * Contexts. The stream class's synchronization is on: every request
 * callback, the cancel and timeout callbacks, the class timer and the
 * LowToHigh step run inside its serialization, one at a time, and nothing
 * there waits; the policy is called only there. What waits runs on the
 * front end's own system thread (the private thread), made at the start by
 * an executive work item, so in the system process: the WDM host's start
 * and stop, the core's start, stop, control and frame calls, the mapping of
 * a read's buffer. The private thread never calls the policy; each of its
 * jobs is given by the timer and its result taken by the timer. The start's
 * item's last act is a jump into the system's event setting, so that no
 * code of this image runs after it. The private thread's end is waited for
 * on its object, or its handle where the object is not, by a join item of
 * its own in the system process at PASSIVE_LEVEL, whose last act is the
 * same jump, so that none of this image runs after the join either.
 *
 * Who owns what. A request admitted by the policy is the front end's until
 * its completion, which is given to the class once, from inside the
 * serialization, by StreamClassCompleteRequestAndMarkQueueReady; a request
 * refused at admission is completed at once, never one the policy answers
 * UVFLOW_DUPLICATE. A read's buffer is the private thread's alone while it
 * maps it and while it fills it with Fill set (record 0044, section 14).
 * The staging buffer is the private thread's alone. A device property
 * request is held by the front end, one at a time (question 921). The
 * device's storage is the class's: SRB_UNINITIALIZE_DEVICE is completed
 * only from UvFlowAfterJoin, after the private thread's end and with no
 * other callback inside, and that completion is the last access to it.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Copyright (C) 2026 Yeo Kheng Meng
 */

#include <wdm.h>
#include <strmini.h>
#include <ksmedia.h>
#include "rdcuclwh.h"
#include "rdcuplat.h"
#include "rdcuvdco.h"
#include "rdcuvdfl.h"
#include "rdcuvdfm.h"
#include "rdcuvdpc.h"

#if defined(_WDMDDK_)
/* The wait on a thread's handle where its object is not waited on: exported
   by both Windows 98 lists, declared by WDK 7.1 in ntifs.h alone (18446-
   18453) and by the Windows 2000 DDK nowhere, as rdcuclwh.c has it. */
NTSYSAPI NTSTATUS NTAPI ZwWaitForSingleObject(IN HANDLE Handle, IN BOOLEAN Alertable,
                                              IN PLARGE_INTEGER Timeout);
#endif

/* The system's calls into a work item and an event's setting are the kits'
   __stdcall on x86; the item's last act depends on that (VsBootItem). */
#if defined(_MSC_VER) || defined(__WATCOMC__)
#define VS_STDCALL __stdcall
#else
#define VS_STDCALL
#endif

#define VS_TAG          0x64735652UL    /* 'RVsd' */
#define VS_TIMER_US     10000UL         /* the class timer, 10 ms (uvcwork.c 67) */
#define VS_WAIT_MS      100             /* one wait for a frame (record 0044, section 5) */
#define VS_PUMP         4               /* works given at most each tick (uvcwork.c 68) */
#define VS_STAGE_MAX    0x400000UL      /* the staging buffer's bound, 4 MiB (question 925) */
#define VS_VT_I4        3               /* a property value's type, VT_I4 of OLE's VARENUM */
#define VS_STOP_MS      10              /* one wait between two asks of the core's stop */

/* the private thread's jobs */
#define VS_JOB_MAP      1               /* map a read's buffer */
#define VS_JOB_FILL     2               /* fill a read from the core */
#define VS_JOB_STOP     3               /* a teardown's camera stop */
#define VS_JOB_PROP     4               /* a device property's call of the core */
#define VS_JOB_EXIT     5               /* the end: everything undone, then the thread ends */

/* a fill's outcome */
#define VS_FILL_FRAME   1               /* a frame given */
#define VS_FILL_NONE    2               /* no frame yet: the read is still held */
#define VS_FILL_FAILED  3               /* the camera cannot give frames to this open */

/* a read's mapping */
#define VS_RD_FREE      0
#define VS_RD_MAP       1               /* admitted, to be mapped */
#define VS_RD_MAPPING   2               /* given to the private thread */
#define VS_RD_READY     3               /* UvFlowReady called */

typedef struct VsRead {
    PHW_STREAM_REQUEST_BLOCK Srb;
    UVOWN_TOKEN     Token;
    ULONG           Order;              /* admission order: the oldest is mapped first */
    ULONG           State;              /* VS_RD_* */
    PUCHAR          Data;               /* the mapped buffer, while held */
    ULONG           Room;               /* its FrameExtent */
} VS_READ;

/* The start's item: its event first, so that the item's last act can signal
   it with the context itself (VsBootItem). */
typedef struct VsBoot {
    KEVENT          Done;               /* notification: the start's item has ended */
    struct VsDev   *Dev;
} VS_BOOT;

/* The join's item: its event first, as the start's has it, so that the
   item's last act can signal it with the context itself (VsJoinItem). */
typedef struct VsJoin {
    KEVENT          Done;               /* notification: the join's item has ended */
    struct VsDev   *Dev;
} VS_JOIN;

typedef struct VsFmt {
    KS_DATARANGE_VIDEO              Range;
    KS_DATAFORMAT_VIDEOINFOHEADER   Format;
} VS_FMT;

typedef struct VsDev {
    struct VsDev   *Next;               /* the image's devices, under VsLock (question 920) */
    BOOLEAN         Live;               /* from SRB_INITIALIZE_DEVICE to the last completion */
    BOOLEAN         Ready;              /* the start completed with success */
    BOOLEAN         Removed;            /* SRB_SURPRISE_REMOVAL seen */
    BOOLEAN         Exiting;            /* the exit given: the timer waits for the join */
    BOOLEAN         TimerArmed;
    BOOLEAN         HaveFill;           /* a read given with Fill, held between its waits */
    BOOLEAN         WaitThread;         /* NT with WDM 1.10 or later (question 894) */
    BOOLEAN         ThreadMade;
    PDEVICE_OBJECT  Lower;              /* ConfigInfo->PhysicalDeviceObject */
    PHW_STREAM_REQUEST_BLOCK Init;      /* SRB_INITIALIZE_DEVICE, while held */
    NTSTATUS        BootStatus;
    WORK_QUEUE_ITEM Item;               /* the start's */
    VS_BOOT         Boot;               /* the start's item's result */
    KEVENT          BootDone;           /* notification: the private thread's start has its result */
    KEVENT          Exited;             /* notification: the private thread's last act */
    KEVENT          JobReady;           /* synchronization: a job given */
    KEVENT          FrameEvent;         /* synchronization: a frame, or the timer's word to stop waiting */
    PVOID           ThreadObj;          /* referenced only when WaitThread is set */
    HANDLE          ThreadHandle;       /* kept where the object is not: waited for, then closed */
    LONG            JobDone;            /* Interlocked: the job's result published */
    LONG            StopWait;           /* Interlocked: the fill is to end its wait */
    BOOLEAN         Joined;             /* the end's LowToHigh step has run */
    BOOLEAN         JoinOk;             /* the join's item took the thread's end */
    WORK_QUEUE_ITEM JoinItem;           /* the join's */
    VS_JOIN         Join;               /* the join's item's result */
    ULONG           Job;                /* VS_JOB_*, set before JobReady */
    ULONG           StopOutcome;        /* a stop's result, as the policy names it */
    ULONG           Busy;               /* a job given and its result not taken */
    ULONG           Depth;              /* the timer inside, for the rundown */
    UVFLOW          Flow;
    VS_READ         Read[UVOWN_CAPACITY];
    ULONG           ReadOrder;
    UVFLOW_WORK     Work;               /* the work of a fill or a stop */
    ULONG           MapSlot;
    BOOLEAN         MapOk, MapCancel;
    ULONG           FillOutcome, FillBytes, FillPictures, FillDrops;
    /* the private thread's own */
    RDCUCL_HOST    *Host;
    RDCUCL_INST    *Inst;
    BOOLEAN         HostRunning, Streaming, StartFailed, HaveSeq;
    ULONG           LastSeq;
    ULONG           Committed;          /* the camera's interval, from its start */
    PUCHAR          Stage;
    ULONG           StageBytes;
    /* the formats, built at the start; the ranges in the device's storage,
       which the class keeps until it deletes the device, since it is taken
       to hold the stream information it was given after an uninitialize
       too (inferred from its interface, record 0044, section 16) */
    RDCUVDFM        Table;
    VS_FMT          Fmt[RDCUVDFM_MAX];
    PKSDATAFORMAT   Ranges[RDCUVDFM_MAX];
    LONG            OpenIndex;          /* the open stream's entry, -1 none */
    LONG            PendIndex;          /* SRB_OPEN_STREAM's, until it completes */
    ULONG           PendInterval, Interval;
    ULONG           Pictures, Drops;    /* since the stream was opened or stopped */
    /* the controls, built at the start */
    UVDPC_MAP       Pc;
    KSPROPERTY_SET  PcSet;
    KSPROPERTY_ITEM PcItem[UVDPC_ITEMS];
    KSPROPERTY_VALUES PcValues[UVDPC_ITEMS];
    KSPROPERTY_MEMBERSLIST PcMembers[UVDPC_ITEMS][2];
    KSPROPERTY_STEPPING_LONG PcStep[UVDPC_ITEMS][2];    /* white balance component: red, then blue */
    LONG            PcDefault[UVDPC_ITEMS][2];
    /* a device property request, while held (question 921) */
    PHW_STREAM_REQUEST_BLOCK Prop;
    BOOLEAN         PropGiven, PropCancel, PropIsSet;
    ULONG           PropId;
    LONG            PropValue;
    LONG            PropValue2;         /* white balance component's Value2, blue */
    ULONG           PropFlags;
    RDCUCL_STATUS   PropStatus;
    UVDPC_VALUE     PropOut;
} VS_DEV;

static KSPIN_LOCK VsLock;
static VS_DEV *VsDevs;

static VOID STREAMAPI VsTimer(PVOID Context);
static VOID STREAMAPI VsHigh(PVOID Context);

/* ------------------------------------------------------------------ */
/* Small helpers, no C library                                         */
/* ------------------------------------------------------------------ */

static void VsZero(PVOID p, ULONG n)
{
    PUCHAR b = (PUCHAR)p;
    while (n) {
        *b++ = 0;
        n--;
    }
}

static void VsCopy(PVOID to, const VOID *from, ULONG n)
{
    PUCHAR t = (PUCHAR)to;
    const UCHAR *f = (const UCHAR *)from;
    while (n) {
        *t++ = *f++;
        n--;
    }
}

static int VsSame(const GUID *a, const GUID *b)
{
    const UCHAR *x = (const UCHAR *)a, *y = (const UCHAR *)b;
    ULONG i;
    for (i = 0; i < sizeof(GUID); i++)
        if (x[i] != y[i]) return 0;
    return 1;
}

/* GUID_NULL is the KS wildcard (ks.h, KSDATAFORMAT_TYPE_WILDCARD) */
static int VsNull(const GUID *a)
{
    const UCHAR *x = (const UCHAR *)a;
    ULONG i;
    for (i = 0; i < sizeof(GUID); i++)
        if (x[i]) return 0;
    return 1;
}

/* monotonic milliseconds modulo 2^32, for the policy (uvcwork.c 117-122) */
static ULONG VsTick(void)
{
    LARGE_INTEGER t;
    t.QuadPart = (LONGLONG)KeQueryInterruptTime();
    return RtlExtendedLargeIntegerDivide(t, 10000, NULL).LowPart;
}

/* ------------------------------------------------------------------ */
/* The metadata (uvcmini.c 20-32; uvcfmt.c 11-16; uvcm1.c 49-71)       */
/* ------------------------------------------------------------------ */

static const GUID VsTypeVideo = { STATIC_KSDATAFORMAT_TYPE_VIDEO };
static const GUID VsVideoInfo = { STATIC_KSDATAFORMAT_SPECIFIER_VIDEOINFO };
/* the four character code subtypes (uvcmini.c 22-24): the code, then
   0000-0010-8000-00aa00389b71 (record 0044, section 20.5) */
static const GUID VsFccBase = { 0, 0, 0x10, { 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71 } };
/* e436eb7d-524f-11ce-9f53-0020af0ba770, MEDIASUBTYPE_RGB24 (uvcfmt.c 15-16) */
static const GUID VsRgb24 = { 0xe436eb7d, 0x524f, 0x11ce, { 0x9f, 0x53, 0x00, 0x20, 0xaf, 0x0b, 0xa7, 0x70 } };
static GUID VsCapturePin = { STATIC_PINNAME_VIDEO_CAPTURE };
static const GUID VsCategories[] = {
    { STATIC_KSCATEGORY_VIDEO }, { STATIC_KSCATEGORY_CAPTURE }
};
static KSTOPOLOGY VsTopology = { 2, VsCategories, 0, NULL, 0, NULL, NULL, 0 };

/* The capture pin's properties (uvcm1.c 49-71): its buffers' framing and
   its dropped frames. */
static const GUID VsConnectionSet = { STATIC_KSPROPSETID_Connection };
static const GUID VsDroppedSet = { STATIC_PROPSETID_VIDCAP_DROPPEDFRAMES };
static const KSPROPERTY_ITEM VsConnectionItems[] = {
    DEFINE_KSPROPERTY_ITEM(KSPROPERTY_CONNECTION_ALLOCATORFRAMING, TRUE,
        sizeof(KSPROPERTY), sizeof(KSALLOCATOR_FRAMING), FALSE, NULL, 0, NULL, NULL,
        sizeof(KSALLOCATOR_FRAMING))
};
static const KSPROPERTY_ITEM VsDroppedItems[] = {
    DEFINE_KSPROPERTY_ITEM(KSPROPERTY_DROPPEDFRAMES_CURRENT, TRUE,
        sizeof(KSPROPERTY_DROPPEDFRAMES_CURRENT_S), sizeof(KSPROPERTY_DROPPEDFRAMES_CURRENT_S),
        FALSE, NULL, 0, NULL, NULL, 0)
};
#define VS_PROPSET_CONNECTION 0
#define VS_PROPSET_DROPPED 1
static KSPROPERTY_SET VsStreamProperties[] = {
    DEFINE_KSPROPERTY_SET(&VsConnectionSet, 1, VsConnectionItems, 0, NULL),
    DEFINE_KSPROPERTY_SET(&VsDroppedSet, 1, VsDroppedItems, 0, NULL)
};

/* The device's property set, its items made per camera at the start from
   the controls map, since a range and a default are a camera's (record
   0044, section 6). */
static const GUID VsProcAmpSet = { STATIC_PROPSETID_VIDCAP_VIDEOPROCAMP };
static const GUID VsGeneralType = { STATIC_KSPROPTYPESETID_General };
static const KSPROPERTY_ITEM VsProcAmpItem =
    DEFINE_KSPROPERTY_ITEM(0, TRUE, sizeof(KSPROPERTY_VIDEOPROCAMP_S),
        sizeof(KSPROPERTY_VIDEOPROCAMP_S), TRUE, NULL, 0, NULL, NULL, sizeof(ULONG));

/* KSPROPERTY_VIDEOPROCAMP_S2 (WDK 7.1 inc\api\ksmedia.h 4584-4590), white
   balance component's layout, which the Windows 2000 DDK's header the image
   is built with does not have: its first members are those of
   KSPROPERTY_VIDEOPROCAMP_S, Value1 red and Value2 blue (record 0044,
   section 18.4; question 1067). */
typedef struct VS_PROCAMP_S2 {
    KSPROPERTY Property;
    LONG Value1;
    ULONG Flags;
    ULONG Capabilities;
    LONG Value2;
} VS_PROCAMP_S2;

/* The data a property carries: S2's for one of two values, else S's. */
static ULONG VsProcAmpSize(const UVDPC_ITEM *c)
{
    return c->Values == 2 ? (ULONG)sizeof(VS_PROCAMP_S2) : (ULONG)sizeof(KSPROPERTY_VIDEOPROCAMP_S);
}

/* ------------------------------------------------------------------ */
/* The formats as KS ranges (uvcfmt.c 36-76, 113-180)                 */
/* ------------------------------------------------------------------ */

/* an entry's subtype: MEDIASUBTYPE_RGB24, else its four character code's
   (the table's codes are the headers' own, little endian, rdcuvdio.h) */
static void VsSubtype(ULONG fourcc, GUID *g)
{
    if (fourcc == WINUSB_FCC_RGB24) {
        *g = VsRgb24;
        return;
    }
    *g = VsFccBase;
    g->Data1 = fourcc;
}

/* the four character code a client's subtype names, or 0 when it is no
   code's: the table's own code for RGB24 ('RGB3') is not a subtype of
   this form, so it is never taken from one */
static ULONG VsSubtypeCode(const GUID *g)
{
    GUID base = *g;
    base.Data1 = 0;
    if (!VsSame(&base, &VsFccBase) || g->Data1 == WINUSB_FCC_RGB24) return 0;
    return g->Data1;
}

static ULONG VsCompression(ULONG fourcc)
{
    if (fourcc == WINUSB_FCC_RGB24) return KS_BI_RGB;
    return fourcc;
}

/* the bit count a format's header carries: an uncompressed format's own
   (16, 12 or 8, the entry's), and a compressed format's the 24 of the
   picture it decodes to, not a property of the stream read here */
static USHORT VsBitCount(const RDCUVDFM_ENTRY *e)
{
    return (USHORT)(e->BitsPerPixel ? e->BitsPerPixel : 24);
}

/* bits a second, held under 2^32 (uvcfmt.c 40, 50) */
static ULONG VsBitRate(ULONG frameBytes, ULONG interval)
{
    ULONG fps = interval ? (10000000UL + interval / 2) / interval : 1;
    if (fps == 0) fps = 1;
    if (frameBytes > 0xFFFFFFFFUL / 8 / fps) return 0xFFFFFFFFUL;
    return frameBytes * 8 * fps;
}

/* a rate held at the largest a LONG holds, not wrapped */
static LONG VsSigned(ULONG v)
{
    return v > 0x7FFFFFFFUL ? 0x7FFFFFFFL : (LONG)v;
}

static void VsFill(VS_FMT *m, const RDCUVDFM_ENTRY *e)
{
    KS_DATAFORMAT_VIDEOINFOHEADER *f = &m->Format;
    KS_DATARANGE_VIDEO *r = &m->Range;
    VsZero(m, sizeof(*m));
    f->DataFormat.FormatSize = sizeof(*f);
    f->DataFormat.SampleSize = e->FrameBytes;
    f->DataFormat.MajorFormat = VsTypeVideo;
    VsSubtype(e->FourCC, &f->DataFormat.SubFormat);
    f->DataFormat.Specifier = VsVideoInfo;
    f->VideoInfoHeader.rcSource.right = (LONG)e->Width;
    f->VideoInfoHeader.rcSource.bottom = (LONG)e->Height;
    f->VideoInfoHeader.rcTarget = f->VideoInfoHeader.rcSource;
    f->VideoInfoHeader.dwBitRate = VsBitRate(e->FrameBytes, e->FormatInterval);
    f->VideoInfoHeader.AvgTimePerFrame = e->FormatInterval;
    f->VideoInfoHeader.bmiHeader.biSize = sizeof(KS_BITMAPINFOHEADER);
    f->VideoInfoHeader.bmiHeader.biWidth = (LONG)e->Width;
    f->VideoInfoHeader.bmiHeader.biHeight = (LONG)e->Height;     /* RGB24: bottom-up */
    f->VideoInfoHeader.bmiHeader.biPlanes = 1;
    f->VideoInfoHeader.bmiHeader.biBitCount = VsBitCount(e);
    f->VideoInfoHeader.bmiHeader.biCompression = VsCompression(e->FourCC);
    f->VideoInfoHeader.bmiHeader.biSizeImage = e->FrameBytes;
    r->DataRange = f->DataFormat;
    r->DataRange.FormatSize = sizeof(*r);
    r->bFixedSizeSamples = (BOOL)(e->FourCC != WINUSB_FCC_MJPG);
    r->bTemporalCompression = FALSE;
    r->ConfigCaps.guid = VsVideoInfo;
    r->ConfigCaps.InputSize.cx = (LONG)e->Width;
    r->ConfigCaps.InputSize.cy = (LONG)e->Height;
    r->ConfigCaps.MinCroppingSize = r->ConfigCaps.InputSize;
    r->ConfigCaps.MaxCroppingSize = r->ConfigCaps.InputSize;
    r->ConfigCaps.CropGranularityX = r->ConfigCaps.CropGranularityY = 1;
    r->ConfigCaps.CropAlignX = r->ConfigCaps.CropAlignY = 1;
    r->ConfigCaps.MinOutputSize = r->ConfigCaps.InputSize;
    r->ConfigCaps.MaxOutputSize = r->ConfigCaps.InputSize;
    r->ConfigCaps.OutputGranularityX = r->ConfigCaps.OutputGranularityY = 1;
    r->ConfigCaps.MinFrameInterval = e->MinInterval;
    r->ConfigCaps.MaxFrameInterval = e->MaxInterval;
    r->ConfigCaps.MinBitsPerSecond = VsSigned(VsBitRate(e->FrameBytes, e->MaxInterval));
    r->ConfigCaps.MaxBitsPerSecond = VsSigned(VsBitRate(e->FrameBytes, e->MinInterval));
    r->VideoInfoHeader = f->VideoInfoHeader;
}

static int VsRect(const RECT *rect, ULONG w, ULONG h)
{
    return !rect->left && !rect->top &&
        ((!rect->right && !rect->bottom) || (rect->right == (LONG)w && rect->bottom == (LONG)h));
}

/* The entry a client's format names, or -1 (uvcfmt.c 125-145): its four
   character code, width and height by the table (RdcuVdFmMatch), the rest
   of its header checked here. */
static LONG VsMatch(VS_DEV *d, const KSDATAFORMAT *in)
{
    const KS_DATAFORMAT_VIDEOINFOHEADER *f = (const KS_DATAFORMAT_VIDEOINFOHEADER *)in;
    const KS_BITMAPINFOHEADER *b;
    const RDCUVDFM_ENTRY *e;
    ULONG fourcc;
    int i;
    if (!in || in->FormatSize < sizeof(*f) ||
        !VsSame(&in->MajorFormat, &VsTypeVideo) || !VsSame(&in->Specifier, &VsVideoInfo)) return -1;
    b = &f->VideoInfoHeader.bmiHeader;
    if (VsSame(&in->SubFormat, &VsRgb24) && b->biCompression == KS_BI_RGB) fourcc = WINUSB_FCC_RGB24;
    else if ((fourcc = VsSubtypeCode(&in->SubFormat)) == 0 || b->biCompression != fourcc) return -1;
    if (b->biWidth <= 0 || b->biHeight <= 0) return -1;
    i = RdcuVdFmMatch(&d->Table, fourcc, (ULONG)b->biWidth, (ULONG)b->biHeight, 0);
    if (i < 0) return -1;
    e = &d->Table.Entry[i];
    if ((in->SampleSize && in->SampleSize != e->FrameBytes) ||
        !VsRect(&f->VideoInfoHeader.rcSource, e->Width, e->Height) ||
        !VsRect(&f->VideoInfoHeader.rcTarget, e->Width, e->Height) ||
        b->biSize != sizeof(KS_BITMAPINFOHEADER) || b->biPlanes != 1 ||
        b->biBitCount != VsBitCount(e) ||
        (b->biSizeImage != e->FrameBytes && (b->biSizeImage || fourcc != WINUSB_FCC_RGB24)))
        return -1;
    return i;
}

/* SRB_GET_DATA_INTERSECTION (uvcfmt.c 147-180) */
static NTSTATUS VsIntersect(VS_DEV *d, PHW_STREAM_REQUEST_BLOCK s)
{
    PSTREAM_DATA_INTERSECT_INFO info = s->CommandData.IntersectInfo;
    PKSDATARANGE r;
    const VS_FMT *m = NULL;
    ULONG i;
    if (!info || info->StreamNumber || !(r = info->DataRange) ||
        r->FormatSize < sizeof(KSDATARANGE)) return STATUS_INVALID_PARAMETER;
    if ((!VsNull(&r->MajorFormat) && !VsSame(&r->MajorFormat, &VsTypeVideo)) ||
        (!VsNull(&r->Specifier) && !VsSame(&r->Specifier, &VsVideoInfo)))
        return STATUS_NO_MATCH;
    for (i = 0; i < d->Table.Count && !m; i++) {
        const VS_FMT *c = &d->Fmt[i];
        if (!VsNull(&r->SubFormat) && !VsSame(&r->SubFormat, &c->Format.DataFormat.SubFormat)) continue;
        if (r->FormatSize >= sizeof(KS_DATARANGE_VIDEO) && VsSame(&r->Specifier, &VsVideoInfo)) {
            PKS_DATARANGE_VIDEO v = (PKS_DATARANGE_VIDEO)r;
            if (v->VideoInfoHeader.bmiHeader.biWidth == c->Format.VideoInfoHeader.bmiHeader.biWidth &&
                v->VideoInfoHeader.bmiHeader.biHeight == c->Format.VideoInfoHeader.bmiHeader.biHeight &&
                v->VideoInfoHeader.bmiHeader.biCompression ==
                    c->Format.VideoInfoHeader.bmiHeader.biCompression)
                m = c;
        } else m = c;   /* a bare or wildcard range takes the first match */
    }
    if (!m) return STATUS_NO_MATCH;
    if (info->SizeOfDataFormatBuffer == sizeof(ULONG) && info->DataFormatBuffer) {
        *(PULONG)info->DataFormatBuffer = sizeof(m->Format);
        s->ActualBytesTransferred = sizeof(ULONG);
        return STATUS_SUCCESS;
    }
    s->ActualBytesTransferred = sizeof(m->Format);
    if (info->SizeOfDataFormatBuffer < sizeof(m->Format)) return STATUS_BUFFER_TOO_SMALL;
    if (!info->DataFormatBuffer) return STATUS_INVALID_PARAMETER;
    VsCopy(info->DataFormatBuffer, &m->Format, sizeof(m->Format));
    return STATUS_SUCCESS;
}

/* The device's property tables from the controls map (record 0044,
   sections 6 and 18.4): each control's stepped range and default, held
   here, two of each for white balance component (red's, then blue's, in
   S2's order; question 1067), and its item pointing at them, its set
   offered only where the map gives it a mode a set may ask. */
static void VsControls(VS_DEV *d)
{
    ULONG i;
    for (i = 0; i < d->Pc.Count && i < UVDPC_ITEMS; i++) {
        const UVDPC_ITEM *c = &d->Pc.Item[i];
        ULONG n = c->Values == 2 ? 2 : 1;
        d->PcStep[i][0].SteppingDelta = c->Step;
        d->PcStep[i][0].Reserved = 0;
        d->PcStep[i][0].Bounds.SignedMinimum = c->Min;
        d->PcStep[i][0].Bounds.SignedMaximum = c->Max;
        d->PcDefault[i][0] = c->Default;
        d->PcStep[i][1].SteppingDelta = c->Step2;
        d->PcStep[i][1].Reserved = 0;
        d->PcStep[i][1].Bounds.SignedMinimum = c->Min2;
        d->PcStep[i][1].Bounds.SignedMaximum = c->Max2;
        d->PcDefault[i][1] = c->Default2;
        d->PcMembers[i][0].MembersHeader.MembersFlags = KSPROPERTY_MEMBER_STEPPEDRANGES;
        d->PcMembers[i][0].MembersHeader.MembersSize = sizeof(KSPROPERTY_STEPPING_LONG);
        d->PcMembers[i][0].MembersHeader.MembersCount = n;
        d->PcMembers[i][0].MembersHeader.Flags = 0;
        d->PcMembers[i][0].Members = d->PcStep[i];
        d->PcMembers[i][1].MembersHeader.MembersFlags = KSPROPERTY_MEMBER_VALUES;
        d->PcMembers[i][1].MembersHeader.MembersSize = sizeof(LONG);
        d->PcMembers[i][1].MembersHeader.MembersCount = n;
        d->PcMembers[i][1].MembersHeader.Flags = KSPROPERTY_MEMBER_FLAG_DEFAULT;
        d->PcMembers[i][1].Members = d->PcDefault[i];
        d->PcValues[i].PropTypeSet.Set = VsGeneralType;
        d->PcValues[i].PropTypeSet.Id = VS_VT_I4;
        d->PcValues[i].PropTypeSet.Flags = 0;
        d->PcValues[i].MembersListCount = 2;
        d->PcValues[i].MembersList = d->PcMembers[i];
        d->PcItem[i] = VsProcAmpItem;
        d->PcItem[i].PropertyId = c->Property;
        d->PcItem[i].MinProperty = VsProcAmpSize(c);
        d->PcItem[i].MinData = VsProcAmpSize(c);
        if (c->Capabilities == 0) d->PcItem[i].SetPropertyHandler = NULL;    /* the camera says it cannot be set */
        d->PcItem[i].Values = &d->PcValues[i];
    }
    d->PcSet.Set = &VsProcAmpSet;
    d->PcSet.PropertiesCount = i;
    d->PcSet.PropertyItem = d->PcItem;
    d->PcSet.FastIoCount = 0;
    d->PcSet.FastIoTable = NULL;
}

/* ------------------------------------------------------------------ */
/* Completion (uvcport.c 111-143; uvcportn.c 28-53; uvcm1.c 35-47)    */
/* ------------------------------------------------------------------ */

/* One call completes the request and opens its queue again, after
   SRB_UNINITIALIZE_DEVICE too, so that a program that still has the stream
   open can close it (uvcportn.c 40-53). The last access to the request. */
static void VsDone(PHW_STREAM_REQUEST_BLOCK s, NTSTATUS status)
{
    s->Status = status;
    StreamClassCompleteRequestAndMarkQueueReady(s);
}

/* A request the policy refused (uvcm1.c 40-47); one it already holds is
   not completed again. */
static void VsAccepted(PHW_STREAM_REQUEST_BLOCK s, int r)
{
    if (r == UVFLOW_OK || r == UVFLOW_DUPLICATE) return;
    VsDone(s, r == UVFLOW_FULL ? STATUS_DEVICE_BUSY :
        (r == UVFLOW_CLOSED || r == UVFLOW_NOT_READY) ? STATUS_DEVICE_NOT_READY :
        STATUS_INVALID_PARAMETER);
}

static NTSTATUS VsStatus(unsigned int r)
{
    switch (r) {
    case UVFLOW_OK: return STATUS_SUCCESS;
    case UVFLOW_CANCELLED: return STATUS_CANCELLED;
    case UVFLOW_MAPPING: return STATUS_INVALID_BUFFER_SIZE;
    case UVFLOW_FULL: return STATUS_DEVICE_BUSY;
    case UVFLOW_CLOSED: case UVFLOW_NOT_READY: return STATUS_DEVICE_NOT_READY;
    default: return STATUS_INVALID_PARAMETER;
    }
}

static NTSTATUS VsCoreStatus(RDCUCL_STATUS r)
{
    switch (r) {
    case RDCUCL_OK: return STATUS_SUCCESS;
    case RDCUCL_E_GONE: case RDCUCL_E_REFUSED: return STATUS_DEVICE_REMOVED;
    case RDCUCL_E_BUSY: return STATUS_DEVICE_BUSY;
    case RDCUCL_E_PARAM: return STATUS_INVALID_PARAMETER;
    case RDCUCL_E_NOMEM: return STATUS_INSUFFICIENT_RESOURCES;
    default: return STATUS_UNSUCCESSFUL;
    }
}

/* A finished work's completion given to the class, then the policy told
   it has returned. slot is the work's, for a read's binding. */
static void VsDeliver(VS_DEV *d, const UVFLOW_COMPLETION *c, ULONG slot)
{
    PHW_STREAM_REQUEST_BLOCK s = (PHW_STREAM_REQUEST_BLOCK)c->Request;
    unsigned int bytes = c->Result == UVFLOW_OK ? c->Bytes : 0;
    s->ActualBytesTransferred = bytes;
    if (c->Command == 0) {
        /* a read (its slot's command is 0): its header and frame information */
        PKSSTREAM_HEADER h = s->CommandData.DataBufferArray;
        if (h && s->NumberOfBuffers == 1) {
            h->DataUsed = bytes;
            if (bytes) {
                h->Duration = d->Committed;
                h->OptionsFlags = d->Committed ? KSSTREAM_HEADER_OPTIONSF_DURATIONVALID : 0;
                if (h->Size >= sizeof(KSSTREAM_HEADER) + sizeof(KS_FRAME_INFO)) {
                    PKS_FRAME_INFO fi = (PKS_FRAME_INFO)(h + 1);
                    fi->ExtendedHeaderSize = sizeof(KS_FRAME_INFO);
                    fi->dwFrameFlags = KS_VIDEO_FLAG_FRAME | KS_VIDEO_FLAG_I_FRAME;
                    fi->PictureNumber = (LONGLONG)(d->Pictures + d->Drops);
                    fi->DropCount = (LONGLONG)d->Drops;
                }
            }
        }
        if (slot < UVOWN_CAPACITY) VsZero(&d->Read[slot], sizeof(d->Read[slot]));
    } else if (c->Result == UVFLOW_OK) {
        if (c->Command == UVFLOW_GET_STATE) s->CommandData.StreamState = (KSSTATE)c->State;
        else if (c->Command == UVFLOW_OPEN) {
            d->OpenIndex = d->PendIndex;
            d->Interval = d->PendInterval;
            d->Pictures = d->Drops = 0;
        } else if (c->Command == UVFLOW_CLOSE) d->OpenIndex = -1;
        else if (c->Command == UVFLOW_SET_STATE && c->State == UVFLOW_STOP)
            d->Pictures = d->Drops = 0;
    }
    if (c->Command == UVFLOW_OPEN) d->PendIndex = -1;
    VsDone(s, VsStatus(c->Result));
    UvFlowReturned(&d->Flow);
}

/* A work finished with result and bytes, and its completion given. */
static void VsFinish(VS_DEV *d, UVFLOW_WORK *w, unsigned int result, unsigned int bytes)
{
    UVFLOW_COMPLETION c;
    if (UvFlowFinish(&d->Flow, *w, result, bytes, &c) == UVFLOW_OK)
        VsDeliver(d, &c, w->Token.Slot);
}

/* ------------------------------------------------------------------ */
/* The image's devices, for the core's frame calls (question 920)     */
/* ------------------------------------------------------------------ */

static void VsListAdd(VS_DEV *d)
{
    KIRQL irql;
    KeAcquireSpinLock(&VsLock, &irql);
    d->Next = VsDevs;
    VsDevs = d;
    KeReleaseSpinLock(&VsLock, irql);
}

static void VsListRemove(VS_DEV *d)
{
    VS_DEV **p;
    KIRQL irql;
    KeAcquireSpinLock(&VsLock, &irql);
    for (p = &VsDevs; *p; p = &(*p)->Next)
        if (*p == d) {
            *p = d->Next;
            break;
        }
    d->Next = NULL;
    KeReleaseSpinLock(&VsLock, irql);
}

/* The core's: a new whole frame (rdcuvdco.h). Context: a completion's,
   up to DISPATCH_LEVEL; never waits. Wakes the private thread's wait. */
void RdcuVdFrameReady(RDCUCL_HOST *host)
{
    VS_DEV *d;
    KIRQL irql;
    KeAcquireSpinLock(&VsLock, &irql);
    for (d = VsDevs; d; d = d->Next)
        if (d->Host == host) {
            KeSetEvent(&d->FrameEvent, IO_NO_INCREMENT, FALSE);
            break;
        }
    KeReleaseSpinLock(&VsLock, irql);
}

/* ------------------------------------------------------------------ */
/* The private thread (uvcwork.c 123-220, rewritten over the core)    */
/* ------------------------------------------------------------------ */

/* Everything the start made, undone: the core stopped and detached, the
   host deleted, the buffers freed. A stop the core refuses as busy here is
   the host's recovery holding the stream; the host's stop that follows
   detaches the core, whose detach stops the stream (rdcuvdco.c's
   VdDetach). Context: the private thread. */
static void VsUndo(VS_DEV *d)
{
    if (d->Streaming && d->Inst) (void)RdcuVdStop(d->Inst);
    d->Streaming = FALSE;
    if (d->HostRunning) RdcuClWhStop(d->Host);
    d->HostRunning = FALSE;
    d->Inst = NULL;
    if (d->Host) {
        VsListRemove(d);
        RdcuClWhDelete(d->Host);
        d->Host = NULL;
    }
    if (d->Stage) ExFreePool(d->Stage);
    d->Stage = NULL;
}

/* The start, on the private thread at PASSIVE_LEVEL in the system process
   (record 0044, section 3): the WDM host made with the core's class table
   and started on the device below, the camera's formats and controls read.
   On a failure everything made is undone. */
static NTSTATUS VsStart(VS_DEV *d)
{
    WINUSB_CAMERA *cam;
    RDCUCL_STATUS r;
    ULONG i, n;
    r = RdcuClWhCreate(&RdcuVdClass, NULL, &d->Host);
    if (r != RDCUCL_OK) {
        d->Host = NULL;
        return r == RDCUCL_E_NOMEM ? STATUS_INSUFFICIENT_RESOURCES : STATUS_UNSUCCESSFUL;
    }
    VsListAdd(d);
    r = RdcuClWhStart(d->Host, d->Lower, NULL, RDCUCL_WH_IF_MATCH);
    if (r != RDCUCL_OK) {
        VsUndo(d);
        return r == RDCUCL_E_NOMEM ? STATUS_INSUFFICIENT_RESOURCES : STATUS_UNSUCCESSFUL;
    }
    d->HostRunning = TRUE;
    d->Inst = RdcuClWhInst(d->Host);
    cam = (WINUSB_CAMERA *)ExAllocatePoolWithTag(NonPagedPool, sizeof(*cam), VS_TAG);
    if (!cam) {
        VsUndo(d);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    VsZero(cam, sizeof(*cam));
    RdcuVdInfo(d->Inst, cam);
    n = RdcuVdFmBuild(cam, VS_STAGE_MAX, &d->Table);
    if (n == 0 || n > RDCUVDFM_MAX) {
        /* a camera with no format to offer */
        ExFreePool(cam);
        d->Table.Count = 0;
        VsUndo(d);
        return STATUS_NOT_SUPPORTED;
    }
    d->StageBytes = RdcuVdFmStageBytes(&d->Table) + sizeof(WINUSB_VID_FRAME_HDR);
    d->Stage = (PUCHAR)ExAllocatePoolWithTag(NonPagedPool, d->StageBytes, VS_TAG);
    if (!d->Stage) {
        ExFreePool(cam);
        VsUndo(d);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    for (i = 0; i < n; i++) {
        VsFill(&d->Fmt[i], &d->Table.Entry[i]);
        d->Ranges[i] = (PKSDATAFORMAT)&d->Fmt[i].Range;
    }
    UvdPcInit(&d->Pc, d->Inst, cam->Controls);
    VsControls(d);
    ExFreePool(cam);
    return STATUS_SUCCESS;
}

/* A frame of the core placed into a read as its open format asks (record
   0044, sections 5 and 20.5): copied for an entry of the camera's own
   format, converted from the format it is made from for RGB24. The bytes
   given, 0 for a frame that does not fit the format or the read.
   Context: the private thread. */
static ULONG VsPlace(const RDCUVDFM_ENTRY *e, const WINUSB_VID_FRAME_HDR *h,
                     const UCHAR *src, PUCHAR dst, ULONG room)
{
    if (e->FourCC == WINUSB_FCC_MJPG) {
        if (h->FourCC != WINUSB_FCC_MJPG || h->Width != e->Width || h->Height != e->Height ||
            !h->Bytes || h->Bytes > e->FrameBytes || h->Bytes > room)
            return 0;
        VsCopy(dst, src, h->Bytes);
        return h->Bytes;
    }
    if (h->FourCC != e->SourceFourCC || h->Width != e->Width || h->Height != e->Height ||
        h->Bytes != e->SourceBytes)
        return 0;
    if (e->FourCC == WINUSB_FCC_RGB24)
        return RdcuVdFmToRgb24(e->SourceFourCC, src, h->Bytes, dst, room, e->Width, e->Height);
    if (h->Bytes > room) return 0;
    VsCopy(dst, src, h->Bytes);
    return h->Bytes;
}

static RDCUCL_STATUS VsStopCore(VS_DEV *d);

/* VS_JOB_FILL: the newest frame after the last given, into the read the
   timer gave with Fill set, waiting at most VS_WAIT_MS at a time; the
   camera started for the open format first when it is not streaming
   (question 922). Ends on a frame, a failure, the timer's word or a wait
   with no frame; the read is then still held (questions 895, 923). */
static void VsFillJob(VS_DEV *d)
{
    const RDCUVDFM_ENTRY *e = &d->Table.Entry[d->OpenIndex];
    VS_READ *rd = &d->Read[d->Work.Token.Slot];
    WINUSB_VID_GET get;
    LARGE_INTEGER wait;
    LONG n;
    d->FillOutcome = VS_FILL_FAILED;
    d->FillBytes = d->FillPictures = d->FillDrops = 0;
    if (!d->Inst || d->StartFailed) return;
    if (!d->Streaming) {
        WINUSB_VID_START in;
        WINUSB_VID_STATUS out;
        VsZero(&in, sizeof(in));
        VsZero(&out, sizeof(out));
        in.Format = e->Format;
        in.Frame = e->Frame;
        in.Interval = d->Interval;
        if (RdcuVdStart(d->Inst, &in, &out) != RDCUCL_OK) {
            /* kept until a stop: later reads of this open fail too (question 924) */
            d->StartFailed = TRUE;
            return;
        }
        d->Streaming = TRUE;
        d->Committed = out.Interval;
        d->HaveSeq = FALSE;
        /* the camera chose another listed frame than the one opened: the open
           cannot be filled, so the core is stopped and the reads fail at once,
           kept failed until a stop (question 1119) */
        if (out.FourCC != e->SourceFourCC || out.Width != e->Width || out.Height != e->Height) {
            RDCUCL_STATUS sr = VsStopCore(d);
            if (sr == RDCUCL_OK || sr == RDCUCL_E_GONE) d->Streaming = FALSE;
            d->StartFailed = TRUE;
            return;
        }
    }
    for (;;) {
        const WINUSB_VID_FRAME_HDR *h = (const WINUSB_VID_FRAME_HDR *)d->Stage;
        ULONG bytes;
        /* the timer's word is heard before each frame asked, so that frames
           not given, one after another, cannot keep it from a cancel */
        if (InterlockedCompareExchange(&d->StopWait, 0, 0)) {
            d->FillOutcome = VS_FILL_NONE;
            return;
        }
        get.Id = 0;
        get.LastSequence = d->HaveSeq ? d->LastSeq : 0;
        get.TimeoutMs = 0;
        n = RdcuVdGetFrame(d->Inst, &get, d->Stage, d->StageBytes);
        if (n < 0 || (n > 0 && ((ULONG)n < sizeof(*h) || (ULONG)n - sizeof(*h) != h->Bytes))) {
            d->FillOutcome = VS_FILL_FAILED;
            return;
        }
        if (n > 0) {
            /* frames the camera completed that no read took: drops */
            if (d->HaveSeq && h->Sequence > d->LastSeq + 1) d->FillDrops += h->Sequence - d->LastSeq - 1;
            d->LastSeq = h->Sequence;
            d->HaveSeq = TRUE;
            if (h->Flags & 3) {
                /* an error in it (bit 0) or cut short (bit 1): not given */
                d->FillDrops++;
                continue;
            }
            bytes = VsPlace(e, h, d->Stage + sizeof(*h), rd->Data, rd->Room);
            if (!bytes) {
                d->FillDrops++;
                continue;
            }
            d->FillPictures++;
            d->FillBytes = bytes;
            d->FillOutcome = VS_FILL_FRAME;
            return;
        }
        wait.QuadPart = -(LONGLONG)VS_WAIT_MS * 10000;
        if (KeWaitForSingleObject(&d->FrameEvent, Executive, KernelMode, FALSE, &wait) == STATUS_TIMEOUT) {
            d->FillOutcome = VS_FILL_NONE;
            return;
        }
    }
}

/* VS_JOB_MAP: a read's buffer mapped as uvc98 maps it (uvcport.c 45-59;
   uvcportn.c 8-17): one buffer, its MDL whole, its extent at least the
   open format's frame and within the MDL. Context: the private thread. */
static void VsMapJob(VS_DEV *d)
{
    VS_READ *rd = &d->Read[d->MapSlot];
    PHW_STREAM_REQUEST_BLOCK s = rd->Srb;
    PKSSTREAM_HEADER h = s->CommandData.DataBufferArray;
    ULONG need = d->OpenIndex >= 0 ? d->Table.Entry[d->OpenIndex].FrameBytes : 0;
    PMDL mdl;
    d->MapOk = FALSE;
    d->MapCancel = (BOOLEAN)(s->Irp && s->Irp->Cancel);
    if (s->NumberOfBuffers != 1 || !s->Irp || !h) return;
    mdl = s->Irp->MdlAddress;
    if (!mdl || mdl->Next || h->Size < sizeof(*h) || h->OptionsFlags || !need ||
        h->FrameExtent < need || h->FrameExtent > MmGetMdlByteCount(mdl)) return;
    /* MmMapLockedPages is in every WDM system; MmGetSystemAddressForMdlSafe's
       import is not in Windows 98 SE's (uvcportn.c 11-13) */
    if (mdl->MdlFlags & (MDL_MAPPED_TO_SYSTEM_VA | MDL_SOURCE_IS_NONPAGED_POOL))
        rd->Data = (PUCHAR)mdl->MappedSystemVa;
    else
        rd->Data = (PUCHAR)MmMapLockedPages(mdl, KernelMode);
    rd->Room = h->FrameExtent;
    if (s->Irp->Cancel) d->MapCancel = TRUE;
    d->MapOk = (BOOLEAN)(rd->Data != NULL);
}

/* The camera stopped, asked again while the core's recovery holds the
   stream (question 922): RdcuVdStop answers RDCUCL_E_BUSY while the host's
   executor has the instance for a recovery, and the stream is then left
   started with its want kept; the ask is made again until the recovery has
   ended, so that the stop clears the want and the camera stops. The busy
   answer is the recovery's, which ends by the host's own calls, so the wait
   is for it alone. The core's answer, the core's own. Context: the private
   thread. */
static RDCUCL_STATUS VsStopCore(VS_DEV *d)
{
    RDCUCL_STATUS r;
    for (;;) {
        r = RdcuVdStop(d->Inst);
        if (r != RDCUCL_E_BUSY) return r;
        {
            /* the recovery is the host's executor's; let it run */
            LARGE_INTEGER t;
            t.QuadPart = -(LONGLONG)VS_STOP_MS * 10000;
            (void)KeDelayExecutionThread(KernelMode, FALSE, &t);
        }
    }
}

/* VS_JOB_STOP: a close, a stop or a power-down stops the camera before it
   completes (uvcwork.c 139-145); after a surprise removal the WDM host is
   stopped too (record 0044, section 3). The teardown is completed only once
   the core has taken the stop (VsStopCore) or found the camera gone, so a
   program is never told a camera has stopped that may still stream; a
   failure the core can give is completed with, and the stream is then left
   as the core left it. Context: the private thread. */
static void VsStopJob(VS_DEV *d)
{
    RDCUCL_STATUS r = RDCUCL_OK;
    if (d->Streaming && d->Inst) r = VsStopCore(d);
    if (r == RDCUCL_OK || r == RDCUCL_E_GONE) {
        /* the stream stopped, or the camera is gone */
        d->Streaming = FALSE;
        d->StartFailed = FALSE;
        d->StopOutcome = UVFLOW_OK;
    } else {
        /* another answer than the core's own: the camera may still stream */
        d->StopOutcome = UVFLOW_FULL;
    }
    if (d->Removed && d->HostRunning) {
        RdcuClWhStop(d->Host);
        d->HostRunning = FALSE;
        d->Inst = NULL;
    }
}

/* VS_JOB_PROP: a control's value read or set through the core (record
   0044, section 6; question 921). Context: the private thread. */
static void VsPropJob(VS_DEV *d)
{
    if (!d->Inst) d->PropStatus = RDCUCL_E_GONE;
    else if (d->PropIsSet)
        d->PropStatus = UvdPcSet(&d->Pc, d->Inst, d->PropId, d->PropValue, d->PropValue2, d->PropFlags);
    else d->PropStatus = UvdPcGet(&d->Pc, d->Inst, d->PropId, &d->PropOut);
}

/* On x86 9x, KeSetEvent signals Exited first and returns directly into
   the kernel's PsTerminateSystemThread. No instruction of this image
   runs after the signal, so the join needs no pause. */
static void VsThreadEnd(PKEVENT exited)
{
#if defined(_MSC_VER) && defined(_M_IX86)
    if (!RdcuPlatIsNt()) {
        LONG (VS_STDCALL *signal)(PKEVENT, LONG, BOOLEAN) = KeSetEvent;
        NTSTATUS (VS_STDCALL *terminate)(NTSTATUS) = PsTerminateSystemThread;
        __asm {
            mov edx, exited
            mov eax, signal
            mov ecx, terminate
            push 0              ; PsTerminateSystemThread: STATUS_SUCCESS
            push 0              ; unused return address: PsTerminateSystemThread does not return
            push 0              ; KeSetEvent: Wait = FALSE
            push 0              ; KeSetEvent: Increment = IO_NO_INCREMENT
            push edx
            push ecx            ; KeSetEvent returns to PsTerminateSystemThread
            jmp eax
        }
    }
#endif
    KeSetEvent(exited, IO_NO_INCREMENT, FALSE);
    (void)PsTerminateSystemThread(STATUS_SUCCESS);
}

static VOID VsThread(PVOID Context)
{
    VS_DEV *d = (VS_DEV *)Context;
    d->BootStatus = VsStart(d);
    if (!NT_SUCCESS(d->BootStatus)) {
        KeSetEvent(&d->BootDone, IO_NO_INCREMENT, FALSE);
        VsThreadEnd(&d->Exited);
        return;
    }
    KeSetEvent(&d->BootDone, IO_NO_INCREMENT, FALSE);
    for (;;) {
        KeWaitForSingleObject(&d->JobReady, Executive, KernelMode, FALSE, NULL);
        if (d->Job == VS_JOB_EXIT) break;
        if (d->Job == VS_JOB_MAP) VsMapJob(d);
        else if (d->Job == VS_JOB_FILL) VsFillJob(d);
        else if (d->Job == VS_JOB_STOP) VsStopJob(d);
        else if (d->Job == VS_JOB_PROP) VsPropJob(d);
        InterlockedExchange(&d->JobDone, 1);
    }
    VsUndo(d);
    VsThreadEnd(&d->Exited);
}

/* The join (question 894; uvcwork.c 225-237; rdcuclwh.c's WhJoin), run by
   its own executive work item in the system process at PASSIVE_LEVEL, never
   in a Low step: STRMINI.H lets Low run at APC_LEVEL in a process it does
   not state, where a process-local handle can resolve to another thread's,
   and ZwClose may not be called. On 9x, KeSetEvent signals Exited first
   and returns directly into the kernel's PsTerminateSystemThread. No
   instruction of this image runs after the signal, so Exited needs no
   following pause. NT also waits on the referenced object or kept handle
   to join the thread itself.
   If the NT handle wait fails, the caller retries the join.
   Context: the system process. */
static VOID VS_STDCALL VsJoinBody(VS_JOIN *j)
{
    VS_DEV *d = j->Dev;
    KeWaitForSingleObject(&d->Exited, Executive, KernelMode, FALSE, NULL);
    if (d->ThreadObj) {
        KeWaitForSingleObject(d->ThreadObj, Executive, KernelMode, FALSE, NULL);
        ObDereferenceObject(d->ThreadObj);
        d->ThreadObj = NULL;
        d->JoinOk = TRUE;
    } else if (d->ThreadHandle) {
        NTSTATUS st = ZwWaitForSingleObject(d->ThreadHandle, FALSE, NULL);
        if (NT_SUCCESS(st)) {
            (void)ZwClose(d->ThreadHandle);
            d->ThreadHandle = NULL;
            d->JoinOk = TRUE;
        } else {
            d->JoinOk = FALSE;          /* the handle kept for the next try */
        }
    } else {
        d->JoinOk = TRUE;               /* the Exited wait is sufficient on 9x */
    }
}

/* The join asked from a Low step: its item queued in the system process,
   its result waited for. Context: a Low step, never the private thread. */
static void VsJoinAsk(VS_DEV *d)
{
    d->Join.Dev = d;
    d->JoinOk = FALSE;
    ExQueueWorkItem(&d->JoinItem, DelayedWorkQueue);
    KeWaitForSingleObject(&d->Join.Done, Executive, KernelMode, FALSE, NULL);
}

/* The end's LowToHigh step, inside the serialization: the join's item has
   run, the join published only once it took the thread's end, and no timer
   armed, so only this step is inside; SRB_UNINITIALIZE_DEVICE completed as
   the last access to the device's storage. Should the join not have taken
   the thread's end, or the policy not yet release the request, the timer is
   armed to ask again. */
static VOID STREAMAPI VsEnd(PVOID Context)
{
    VS_DEV *d = (VS_DEV *)Context;
    UVFLOW_COMPLETION c;
    d->Joined = d->JoinOk;
    if (d->Joined &&
        UvFlowAfterJoin(&d->Flow, 1, !d->TimerArmed && d->Depth == 0, &c) == UVFLOW_OK) {
        PHW_STREAM_REQUEST_BLOCK s = (PHW_STREAM_REQUEST_BLOCK)c.Request;
        d->Live = FALSE;
        d->Ready = FALSE;
        s->ActualBytesTransferred = 0;
        VsDone(s, STATUS_SUCCESS);  /* the last access */
        return;
    }
    if (!d->TimerArmed) {
        d->TimerArmed = TRUE;
        StreamClassScheduleTimer(NULL, d, VS_TIMER_US, VsTimer, d);
    }
}

/* The end's Low step (uvcwork.c 239-261, there an executive work item):
   the join's item asked for and its result waited for, then LowToHigh as
   its last access. The join's item signals its end with a jump into the
   system's event setting (VsJoinItem), so no code of this image runs after
   it; this step and the LowToHigh step are the stream class's own calls
   into the minidriver, which the class holds until they return, as it
   holds the start's (inferred from its interface, the class's code not
   read; record 0044, section 16). */
static VOID STREAMAPI VsEndLow(PVOID Context)
{
    VS_DEV *d = (VS_DEV *)Context;
    VsJoinAsk(d);
    StreamClassCallAtNewPriority(NULL, d, LowToHigh, VsEnd, d);
}

/* The start's item (record 0044, section 3; uvcwork.c 17-26, 305-315): the
   private thread is made in the system process. On NT keep the handle
   when there is no object reference. On 9x the join uses Exited alone
   and closes the handle here (record 0102).
   Context: the system process, at PASSIVE_LEVEL, from the executive work
   item. */
static VOID VS_STDCALL VsBootBody(VS_BOOT *b)
{
    VS_DEV *d = b->Dev;
    HANDLE h = NULL;
    NTSTATUS st;
    st = PsCreateSystemThread(&h, THREAD_ALL_ACCESS, NULL, NULL, NULL, VsThread, d);
    if (NT_SUCCESS(st)) {
        d->ThreadMade = TRUE;
        if (!RdcuPlatIsNt()) {
            d->ThreadObj = NULL;
            d->ThreadHandle = NULL;
            (void)ZwClose(h);
        } else {
            if (d->WaitThread &&
                !NT_SUCCESS(ObReferenceObjectByHandle(h, SYNCHRONIZE, NULL, KernelMode, &d->ThreadObj, NULL)))
                d->ThreadObj = NULL;    /* the join then waits its handle */
            if (d->ThreadObj) (void)ZwClose(h);
            else d->ThreadHandle = h;
        }
    } else d->BootStatus = st;
}

#if defined(_MSC_VER) && defined(_M_IX86)
/* The start's item's last act (as rdcumdwd.cpp's DeferStub, record 0020):
   the item's event signalled by a jump into the system's event setting,
   with the executive worker's return address on the stack, so that no
   instruction of this image runs after it. Nothing a WDM 1.0 driver may
   call waits for an executive work item's return; a last act in this
   image's code could run after the device's uninitialize and the image's
   unloading, and the jump leaves the uninitialize nothing to race with.
   VsBootBody's own last act is its return here. Context: the system
   process. */
static VOID (VS_STDCALL *VsBootRun)(VS_BOOT *);
static LONG (VS_STDCALL *VsSetEvent)(PKEVENT, LONG, BOOLEAN);

static __declspec(naked) VOID VS_STDCALL VsBootItem(PVOID Context)
{
    __asm {
        push dword ptr [esp+4]      ; the body context
        call dword ptr [VsBootRun]  ; the thread made, its handle kept or closed
        pop  edx                    ; the executive worker return address
        mov  eax, [esp]             ; the context, its event first
        add  esp, 4                 ; the worker argument, as its call would
        push 0                      ; Wait: FALSE
        push 0                      ; IO_NO_INCREMENT
        push eax                    ; the item event
        push edx                    ; the system return, not this image one
        jmp  dword ptr [VsSetEvent]
    }
}
#else
/* A C compiler cannot hand the worker's return address to a jump; the item
   signals and returns, the image's own last act. The image is MSVC's alone
   (record 0044, section 9, step 5); this path is the host test's. */
static VOID VS_STDCALL VsBootItem(PVOID Context)
{
    VS_BOOT *b = (VS_BOOT *)Context;
    VsBootBody(b);
    (void)KeSetEvent(&b->Done, IO_NO_INCREMENT, FALSE);
}
#endif

#if defined(_MSC_VER) && defined(_M_IX86)
/* The join's item's last act, as the start's: the thread's end taken and
   its handle closed, then a jump into the system's event setting, so that
   no code of this image runs after the join's item signals. */
static VOID (VS_STDCALL *VsJoinRun)(VS_JOIN *);

static __declspec(naked) VOID VS_STDCALL VsJoinItem(PVOID Context)
{
    __asm {
        push dword ptr [esp+4]      ; the body context
        call dword ptr [VsJoinRun]  ; the thread end taken, its handle closed
        pop  edx                    ; the executive worker return address
        mov  eax, [esp]             ; the context, its event first
        add  esp, 4                 ; the worker argument, as its call would
        push 0                      ; Wait: FALSE
        push 0                      ; IO_NO_INCREMENT
        push eax                    ; the item event
        push edx                    ; the system return, not this image one
        jmp  dword ptr [VsSetEvent]
    }
}
#else
static VOID VS_STDCALL VsJoinItem(PVOID Context)
{
    VS_JOIN *j = (VS_JOIN *)Context;
    VsJoinBody(j);
    (void)KeSetEvent(&j->Done, IO_NO_INCREMENT, FALSE);
}
#endif

/* SRB_INITIALIZE_DEVICE at Low (uvcwork.c 291-372): PASSIVE_LEVEL or
   APC_LEVEL, where waiting is allowed but the WDM host may not be called.
   The start's item queued and its result, its signal, waited for; a failed
   start's thread joined, the join asked again after a pause of 10 ms for as
   long as it has not taken the thread's end (a refused wait on the handle),
   as the end's timer asks it again, so that a failed start is never answered
   while the thread may still run this image's code; then LowToHigh, where
   the request is completed. Nothing is waited for after the item's signal:
   the item runs none of this image's code after it. */
static VOID STREAMAPI VsLow(PVOID Context)
{
    VS_DEV *d = (VS_DEV *)Context;
    d->Boot.Dev = d;
    ExInitializeWorkItem(&d->Item, VsBootItem, &d->Boot);
    ExQueueWorkItem(&d->Item, DelayedWorkQueue);
    KeWaitForSingleObject(&d->Boot.Done, Executive, KernelMode, FALSE, NULL);
    if (d->ThreadMade) {
        KeWaitForSingleObject(&d->BootDone, Executive, KernelMode, FALSE, NULL);
        if (!NT_SUCCESS(d->BootStatus)) {
            VsJoinAsk(d);
            while (!d->JoinOk) {
                LARGE_INTEGER t;
                t.QuadPart = -10 * 10000;
                (void)KeDelayExecutionThread(KernelMode, FALSE, &t);
                VsJoinAsk(d);
            }
        }
    }
    /* the last access here: the step may run at once */
    StreamClassCallAtNewPriority(NULL, d, LowToHigh, VsHigh, d);
}

/* LowToHigh, inside the serialization (uvcwork.c 373-392): the start
   completed, and on success only the class timer armed for the first
   time. */
static VOID STREAMAPI VsHigh(PVOID Context)
{
    VS_DEV *d = (VS_DEV *)Context;
    PHW_STREAM_REQUEST_BLOCK s = d->Init;
    d->Init = NULL;
    s->ActualBytesTransferred = 0;
    if (!NT_SUCCESS(d->BootStatus)) {
        d->Live = FALSE;
        VsDone(s, d->BootStatus);
        return;
    }
    d->Ready = TRUE;
    d->TimerArmed = TRUE;
    StreamClassScheduleTimer(NULL, d, VS_TIMER_US, VsTimer, d);
    VsDone(s, STATUS_SUCCESS);
}

/* ------------------------------------------------------------------ */
/* The class timer: results taken, jobs given (uvcwork.c 474-576)     */
/* ------------------------------------------------------------------ */

static void VsGive(VS_DEV *d, ULONG job)
{
    d->Job = job;
    d->Busy = 1;
    InterlockedExchange(&d->JobDone, 0);
    KeSetEvent(&d->JobReady, IO_NO_INCREMENT, FALSE);
}

/* The oldest read admitted and not mapped given to the private thread. */
static int VsGiveMap(VS_DEV *d)
{
    ULONG i, best = UVOWN_CAPACITY;
    for (i = 0; i < UVOWN_CAPACITY; i++)
        if (d->Read[i].State == VS_RD_MAP &&
            (best == UVOWN_CAPACITY || (LONG)(d->Read[i].Order - d->Read[best].Order) < 0))
            best = i;
    if (best == UVOWN_CAPACITY) return 0;
    d->Read[best].State = VS_RD_MAPPING;
    d->MapSlot = best;
    VsGive(d, VS_JOB_MAP);
    return 1;
}

static void VsPropDone(VS_DEV *d, NTSTATUS status)
{
    PHW_STREAM_REQUEST_BLOCK s = d->Prop;
    d->Prop = NULL;
    d->PropGiven = d->PropCancel = FALSE;
    s->ActualBytesTransferred = 0;
    if (status == STATUS_SUCCESS && !d->PropIsSet) {
        PKSPROPERTY_VIDEOPROCAMP_S out =
            (PKSPROPERTY_VIDEOPROCAMP_S)s->CommandData.PropertyInfo->PropertyInfo;
        const UVDPC_ITEM *c = UvdPcFind(&d->Pc, d->PropId);
        out->Value = d->PropOut.Value;
        out->Flags = d->PropOut.Flags;
        out->Capabilities = d->PropOut.Capabilities;
        s->ActualBytesTransferred = sizeof(KSPROPERTY_VIDEOPROCAMP_S);
        if (c != NULL && c->Values == 2) {
            ((VS_PROCAMP_S2 *)out)->Value2 = d->PropOut.Value2;
            s->ActualBytesTransferred = sizeof(VS_PROCAMP_S2);
        }
    }
    VsDone(s, status);
}

/* The private thread's result taken. */
static void VsCollect(VS_DEV *d)
{
    if (!d->Busy || !InterlockedCompareExchange(&d->JobDone, 0, 0)) return;
    InterlockedExchange(&d->JobDone, 0);
    d->Busy = 0;
    if (d->Job == VS_JOB_MAP) {
        VS_READ *rd = &d->Read[d->MapSlot];
        if (d->MapCancel) (void)UvFlowCancel(&d->Flow, rd->Srb);
        rd->State = VS_RD_READY;
        (void)UvFlowReady(&d->Flow, rd->Token, d->MapOk);
    } else if (d->Job == VS_JOB_FILL) {
        d->Pictures += d->FillPictures;
        d->Drops += d->FillDrops;
        if (d->FillOutcome == VS_FILL_FRAME) {
            d->HaveFill = FALSE;
            VsFinish(d, &d->Work, UVFLOW_OK, d->FillBytes);
        } else if (d->FillOutcome == VS_FILL_FAILED) {
            d->HaveFill = FALSE;
            VsFinish(d, &d->Work, UVFLOW_NOT_READY, 0);
        } else d->HaveFill = TRUE;      /* held for its next wait, or its cancel */
    } else if (d->Job == VS_JOB_STOP) {
        VsFinish(d, &d->Work, d->StopOutcome, 0);
    } else if (d->Job == VS_JOB_PROP) {
        VsPropDone(d, VsCoreStatus(d->PropStatus));
    }
}

/* The exit (uvcwork.c 265-274): the private thread told to end and the
   end's Low step asked; the timer arms no other until VsEnd. */
static void VsExit(VS_DEV *d)
{
    d->Exiting = TRUE;
    d->Job = VS_JOB_EXIT;
    KeSetEvent(&d->JobReady, IO_NO_INCREMENT, FALSE);
    StreamClassCallAtNewPriority(NULL, d, Low, VsEndLow, d);
}

/* Works given while the private thread is idle (uvcwork.c 546-569). */
static void VsPump(VS_DEV *d)
{
    UVFLOW_WORK w;
    int n;
    for (n = 0; n < VS_PUMP && !d->Busy && !d->Exiting; n++) {
        if (VsGiveMap(d)) return;
        if (d->Prop && !d->PropGiven) {
            if (d->PropCancel) {
                VsPropDone(d, STATUS_CANCELLED);
                continue;
            }
            d->PropGiven = TRUE;
            VsGive(d, VS_JOB_PROP);
            return;
        }
        if (d->HaveFill) {
            if (UvFlowWorkCancelled(&d->Flow)) {
                d->HaveFill = FALSE;
                VsFinish(d, &d->Work, UVFLOW_OK, 0);    /* completed cancelled */
                continue;
            }
            InterlockedExchange(&d->StopWait, 0);
            VsGive(d, VS_JOB_FILL);
            return;
        }
        if (UvFlowNext(&d->Flow, VsTick(), &w) != UVFLOW_OK || w.Action == UVFLOW_WAIT) return;
        if (w.Action == UVFLOW_EXIT) {
            VsExit(d);
            return;
        }
        if (w.Action == UVFLOW_READ) {
            if (!w.Fill) {
                /* cancelled, or its mapping failed: finished at once, its
                   buffer not touched */
                VsFinish(d, &w, UVFLOW_OK, 0);
                continue;
            }
            d->Work = w;
            InterlockedExchange(&d->StopWait, 0);
            VsGive(d, VS_JOB_FILL);
            return;
        }
        if (w.Command == UVFLOW_CLOSE || w.Command == UVFLOW_POWER_DOWN ||
            (w.Command == UVFLOW_SET_STATE && w.State == UVFLOW_STOP)) {
            d->Work = w;
            VsGive(d, VS_JOB_STOP);
            return;
        }
        VsFinish(d, &w, UVFLOW_OK, 0);
    }
}

/* Each tick, inside the serialization, at DISPATCH_LEVEL. Exactly one timer
   is armed while the device runs; once the exit is given none is armed, so
   that the end's LowToHigh step finds only itself inside, unless that step
   asked for one, which completes SRB_UNINITIALIZE_DEVICE, arms none and
   makes no access after that completion. */
static VOID STREAMAPI VsTimer(PVOID Context)
{
    VS_DEV *d = (VS_DEV *)Context;
    d->TimerArmed = FALSE;
    d->Depth++;
    if (d->Exiting) {
        if (d->Joined) {
            UVFLOW_COMPLETION c;
            /* the private thread joined; inside the serialization only this
               timer, no other armed */
            int drained = d->Depth == 1 && !d->TimerArmed;
            if (UvFlowAfterJoin(&d->Flow, 1, drained, &c) == UVFLOW_OK) {
                PHW_STREAM_REQUEST_BLOCK s = (PHW_STREAM_REQUEST_BLOCK)c.Request;
                d->Depth--;
                d->Live = FALSE;
                d->Ready = FALSE;
                s->ActualBytesTransferred = 0;
                VsDone(s, STATUS_SUCCESS);  /* the last access */
                return;
            }
        } else {
            /* the join's item did not take the thread's end: run it again */
            d->Depth--;
            StreamClassCallAtNewPriority(NULL, d, Low, VsEndLow, d);
            return;
        }
    } else {
        VsCollect(d);
        /* the fill's wait ended when its read is cancelled or a property
           request waits (questions 895, 921) */
        if (d->Busy && d->Job == VS_JOB_FILL &&
            (UvFlowWorkCancelled(&d->Flow) || (d->Prop && !d->PropGiven))) {
            InterlockedExchange(&d->StopWait, 1);
            KeSetEvent(&d->FrameEvent, IO_NO_INCREMENT, FALSE);
        }
        VsPump(d);
        if (d->Exiting) {
            /* the exit given: no timer until the end's step */
            d->Depth--;
            return;
        }
    }
    d->Depth--;
    d->TimerArmed = TRUE;
    StreamClassScheduleTimer(NULL, d, VS_TIMER_US, VsTimer, d);
}

/* ------------------------------------------------------------------ */
/* The stream class's requests (uvcm1.c 72-306)                       */
/* ------------------------------------------------------------------ */

static VS_DEV *VsOf(PHW_STREAM_REQUEST_BLOCK s)
{
    return (VS_DEV *)s->HwDeviceExtension;
}

/* SRB_GET_STREAM_PROPERTY, answered at once from the counts (uvcm1.c
   72-103). */
static NTSTATUS VsStreamProperty(VS_DEV *d, PHW_STREAM_REQUEST_BLOCK s)
{
    PSTREAM_PROPERTY_DESCRIPTOR p = s->CommandData.PropertyInfo;
    ULONG bytes = d->OpenIndex >= 0 ? d->Table.Entry[d->OpenIndex].FrameBytes : 0;
    if (!p || !p->Property || !p->PropertyInfo) return STATUS_INVALID_PARAMETER;
    if (p->PropertySetID == VS_PROPSET_CONNECTION && p->Property->Id == KSPROPERTY_CONNECTION_ALLOCATORFRAMING) {
        PKSALLOCATOR_FRAMING f = (PKSALLOCATOR_FRAMING)p->PropertyInfo;
        if (p->PropertyOutputSize < sizeof(*f)) return STATUS_BUFFER_TOO_SMALL;
        VsZero(f, sizeof(*f));
        f->RequirementsFlags = KSALLOCATOR_REQUIREMENTF_SYSTEM_MEMORY | KSALLOCATOR_REQUIREMENTF_PREFERENCES_ONLY;
        f->PoolType = NonPagedPool;
        f->Frames = 3;
        f->FrameSize = bytes;
        f->FileAlignment = 0;
        s->ActualBytesTransferred = sizeof(*f);
        return STATUS_SUCCESS;
    }
    if (p->PropertySetID == VS_PROPSET_DROPPED && p->Property->Id == KSPROPERTY_DROPPEDFRAMES_CURRENT) {
        PKSPROPERTY_DROPPEDFRAMES_CURRENT_S c = (PKSPROPERTY_DROPPEDFRAMES_CURRENT_S)p->PropertyInfo;
        if (p->PropertyOutputSize < sizeof(*c)) return STATUS_BUFFER_TOO_SMALL;
        c->PictureNumber = (LONGLONG)(d->Pictures + d->Drops);
        c->DropCount = (LONGLONG)d->Drops;
        c->AverageFrameSize = bytes;
        s->ActualBytesTransferred = sizeof(*c);
        return STATUS_SUCCESS;
    }
    return STATUS_NOT_SUPPORTED;
}

static VOID STREAMAPI VsRead(PHW_STREAM_REQUEST_BLOCK s)
{
    VS_DEV *d = VsOf(s);
    UVOWN_TOKEN t;
    int r;
    s->ActualBytesTransferred = 0;
    if (s->Command != SRB_READ_DATA) {
        VsDone(s, STATUS_NOT_SUPPORTED);
        return;
    }
    /* after SRB_SURPRISE_REMOVAL a read fails STATUS_DEVICE_REMOVED, so that
       a client stops reading (uvcm1.c 118-122) */
    if (d->Removed) {
        VsDone(s, STATUS_DEVICE_REMOVED);
        return;
    }
    if (!d->Ready) {
        VsDone(s, STATUS_DEVICE_NOT_READY);
        return;
    }
    r = UvFlowRead(&d->Flow, s, s->StreamObject, &t);
    if (r != UVFLOW_OK) {
        VsAccepted(s, r);
        return;
    }
    s->TimeoutCounter = 0;
    VsZero(&d->Read[t.Slot], sizeof(d->Read[t.Slot]));
    d->Read[t.Slot].Srb = s;
    d->Read[t.Slot].Token = t;
    d->Read[t.Slot].Order = ++d->ReadOrder;
    d->Read[t.Slot].State = VS_RD_MAP;
}

static VOID STREAMAPI VsControl(PHW_STREAM_REQUEST_BLOCK s)
{
    VS_DEV *d = VsOf(s);
    unsigned int command = 0, state = 0;
    LONG i;
    s->ActualBytesTransferred = 0;
    switch (s->Command) {
    case SRB_GET_STREAM_STATE:
        command = UVFLOW_GET_STATE;
        break;
    case SRB_SET_STREAM_STATE:
        command = UVFLOW_SET_STATE;
        state = (unsigned int)s->CommandData.StreamState;
        /* the camera is gone: the client's way out must not fail (uvcm1.c 135-137) */
        if (d->Removed) {
            VsDone(s, STATUS_SUCCESS);
            return;
        }
        break;
    case SRB_BEGIN_FLUSH:
        command = UVFLOW_FLUSH;
        break;
    case SRB_END_FLUSH:
        command = UVFLOW_END_FLUSH;
        break;
    case SRB_PROPOSE_DATA_FORMAT:
    case SRB_SET_DATA_FORMAT:
        /* any format of the table may be proposed; no change while open, so
           a set succeeds only for the format already open (uvcm1.c 141-151) */
        i = VsMatch(d, s->CommandData.OpenFormat);
        VsDone(s, i < 0 ? STATUS_NO_MATCH :
            (s->Command == SRB_SET_DATA_FORMAT && i != d->OpenIndex) ? STATUS_NOT_SUPPORTED :
            STATUS_SUCCESS);
        return;
    case SRB_INDICATE_MASTER_CLOCK:
    case SRB_CLOSE_MASTER_CLOCK:
        /* no time stamps are given (uvcm1.c 155-158) */
        VsDone(s, STATUS_SUCCESS);
        return;
    case SRB_GET_STREAM_PROPERTY:
        VsDone(s, VsStreamProperty(d, s));
        return;
    default:
        VsDone(s, STATUS_NOT_IMPLEMENTED);
        return;
    }
    if (!d->Ready) {
        VsDone(s, STATUS_DEVICE_NOT_READY);
        return;
    }
    VsAccepted(s, UvFlowControl(&d->Flow, s, s->StreamObject, command, state));
}

/* SRB_GET_DEVICE_PROPERTY and SRB_SET_DEVICE_PROPERTY: held, one at a time,
   and given to the private thread by the timer (question 921); the sizes as
   the 98 DDK's testcap sample checks them (CAPPROP.C 642, 694, 722). */
static void VsDeviceProperty(VS_DEV *d, PHW_STREAM_REQUEST_BLOCK s)
{
    PSTREAM_PROPERTY_DESCRIPTOR p = s->CommandData.PropertyInfo;
    PKSPROPERTY_VIDEOPROCAMP_S v;
    const UVDPC_ITEM *c;
    BOOLEAN set = (BOOLEAN)(s->Command == SRB_SET_DEVICE_PROPERTY);
    if (d->Removed) {
        VsDone(s, STATUS_DEVICE_REMOVED);
        return;
    }
    if (!d->Ready || d->Exiting) {
        VsDone(s, STATUS_DEVICE_NOT_READY);
        return;
    }
    if (!p || !p->Property || !p->PropertyInfo || p->PropertySetID != 0 || !d->PcSet.PropertiesCount ||
        !UvdPcFind(&d->Pc, p->Property->Id)) {
        VsDone(s, STATUS_NOT_SUPPORTED);
        return;
    }
    c = UvdPcFind(&d->Pc, p->Property->Id);
    if (set && c->Capabilities == 0) {
        VsDone(s, STATUS_NOT_SUPPORTED);             /* its item offers no set (question 1065) */
        return;
    }
    if ((set ? p->PropertyInputSize : p->PropertyOutputSize) < VsProcAmpSize(c)) {
        VsDone(s, STATUS_BUFFER_TOO_SMALL);
        return;
    }
    if (d->Prop) {
        VsDone(s, STATUS_DEVICE_BUSY);
        return;
    }
    v = (PKSPROPERTY_VIDEOPROCAMP_S)p->PropertyInfo;
    s->TimeoutCounter = 0;
    d->Prop = s;
    d->PropGiven = d->PropCancel = FALSE;
    d->PropIsSet = set;
    d->PropId = p->Property->Id;
    d->PropValue = set ? v->Value : 0;
    d->PropValue2 = set && c->Values == 2 ? ((VS_PROCAMP_S2 *)v)->Value2 : 0;
    d->PropFlags = set ? v->Flags : 0;
    VsZero(&d->PropOut, sizeof(d->PropOut));
}

static VOID STREAMAPI VsReceive(PHW_STREAM_REQUEST_BLOCK s)
{
    VS_DEV *d = VsOf(s);
    unsigned int command = 0;
    LONG i;
    PPORT_CONFIGURATION_INFORMATION ci;
    if (s->Command == SRB_INITIALIZE_DEVICE && d->Live && s == d->Init) return;
    s->ActualBytesTransferred = 0;
    switch (s->Command) {
    case SRB_INITIALIZE_DEVICE:
        ci = s->CommandData.ConfigInfo;
        if (d->Live || !ci || !ci->ClassDeviceObject || !ci->PhysicalDeviceObject) {
            VsDone(s, STATUS_INVALID_PARAMETER);
            return;
        }
        /* a start after an earlier uninitialize begins from nothing */
        VsZero(d, sizeof(*d));
        d->Live = TRUE;
        d->OpenIndex = d->PendIndex = -1;
        /* requests to the device go to the one the class attached to
           (98 STRMINI.H 799-807) */
        d->Lower = ci->PhysicalDeviceObject;
        ci->StreamDescriptorSize = sizeof(HW_STREAM_DESCRIPTOR);
        KeInitializeEvent(&d->Boot.Done, NotificationEvent, FALSE);
        KeInitializeEvent(&d->BootDone, NotificationEvent, FALSE);
        KeInitializeEvent(&d->Exited, NotificationEvent, FALSE);
        KeInitializeEvent(&d->JobReady, SynchronizationEvent, FALSE);
        KeInitializeEvent(&d->FrameEvent, SynchronizationEvent, FALSE);
        KeInitializeEvent(&d->Join.Done, SynchronizationEvent, FALSE);
        ExInitializeWorkItem(&d->JoinItem, VsJoinItem, &d->Join);
        d->WaitThread = (BOOLEAN)(RdcuPlatIsNt() && IoIsWdmVersionAvailable(1, 0x10));
        UvFlowInitialize(&d->Flow);
        d->BootStatus = STATUS_SUCCESS;
        d->Init = s;
        s->TimeoutCounter = 0;
        /* the device's queue stays not ready while the start is held */
        StreamClassCallAtNewPriority(NULL, d, Low, VsLow, d);
        return;
    case SRB_GET_STREAM_INFO:
        if (!d->Ready || !s->CommandData.StreamBuffer) {
            VsDone(s, d->Ready ? STATUS_BUFFER_TOO_SMALL : STATUS_DEVICE_NOT_READY);
            return;
        } else {
            PHW_STREAM_DESCRIPTOR h = s->CommandData.StreamBuffer;
            VsZero(h, sizeof(*h));
            h->StreamHeader.NumberOfStreams = 1;
            h->StreamHeader.SizeOfHwStreamInformation = sizeof(HW_STREAM_INFORMATION);
            h->StreamHeader.Topology = &VsTopology;
            h->StreamHeader.NumDevPropArrayEntries = d->PcSet.PropertiesCount ? 1 : 0;
            h->StreamHeader.DevicePropertiesArray = d->PcSet.PropertiesCount ? &d->PcSet : NULL;
            h->StreamInfo.NumberOfPossibleInstances = 1;
            h->StreamInfo.DataFlow = KSPIN_DATAFLOW_OUT;
            h->StreamInfo.DataAccessible = TRUE;
            h->StreamInfo.NumberOfFormatArrayEntries = d->Table.Count;
            h->StreamInfo.StreamFormatsArray = d->Ranges;
            h->StreamInfo.NumStreamPropArrayEntries = sizeof(VsStreamProperties) / sizeof(VsStreamProperties[0]);
            h->StreamInfo.StreamPropertiesArray = VsStreamProperties;
            h->StreamInfo.Category = &VsCapturePin;
            h->StreamInfo.Name = &VsCapturePin;
            s->ActualBytesTransferred = sizeof(*h);
            VsDone(s, STATUS_SUCCESS);
            return;
        }
    case SRB_GET_DATA_INTERSECTION:
        VsDone(s, d->Ready ? VsIntersect(d, s) : STATUS_NO_MATCH);
        return;
    case SRB_OPEN_STREAM:
        i = d->Ready ? VsMatch(d, s->CommandData.OpenFormat) : -1;
        if (!s->StreamObject || s->StreamObject->StreamNumber || i < 0) {
            VsDone(s, STATUS_NO_MATCH);
            return;
        }
        s->StreamObject->ReceiveDataPacket = VsRead;
        s->StreamObject->ReceiveControlPacket = VsControl;
        s->StreamObject->Dma = FALSE;
        s->StreamObject->Pio = TRUE;
        s->StreamObject->Allocator = FALSE;
        /* a capture pin's extended header is a KS_FRAME_INFO (uvcm1.c 273-275) */
        s->StreamObject->StreamHeaderMediaSpecific = sizeof(KS_FRAME_INFO);
        s->StreamObject->StreamHeaderWorkspace = 0;
        {
            const KS_DATAFORMAT_VIDEOINFOHEADER *f =
                (const KS_DATAFORMAT_VIDEOINFOHEADER *)s->CommandData.OpenFormat;
            LONGLONG t = f->VideoInfoHeader.AvgTimePerFrame;
            /* the interval asked goes to the core's start; 0 the fastest */
            d->PendInterval = (t > 0 && t <= 0xFFFFFFFF) ? (ULONG)t : 0;
        }
        d->PendIndex = i;
        /* the core's wait for its next frame paces the reads (question 890) */
        (void)UvFlowSetInterval(&d->Flow, 0);
        command = UVFLOW_OPEN;
        break;
    case SRB_CLOSE_STREAM:
        /* after a surprise removal the class uninitializes the device with the
           stream still open and closes it later: nothing is left to close
           (uvcm1.c 281-287) */
        if (!d->Ready) {
            VsDone(s, STATUS_SUCCESS);
            return;
        }
        command = UVFLOW_CLOSE;
        break;
    case SRB_CHANGE_POWER_STATE:
        command = s->CommandData.DeviceState == PowerDeviceD0 ? UVFLOW_POWER_UP : UVFLOW_POWER_DOWN;
        break;
    case SRB_SURPRISE_REMOVAL:
        d->Removed = TRUE;
        command = UVFLOW_POWER_DOWN;
        break;
    case SRB_UNINITIALIZE_DEVICE:
        if (!d->Ready) {
            VsDone(s, STATUS_SUCCESS);
            return;
        }
        command = UVFLOW_UNINITIALIZE;
        break;
    case SRB_GET_DEVICE_PROPERTY:
    case SRB_SET_DEVICE_PROPERTY:
        VsDeviceProperty(d, s);
        return;
    case SRB_OPEN_DEVICE_INSTANCE:
    case SRB_CLOSE_DEVICE_INSTANCE:
    case SRB_INITIALIZATION_COMPLETE:
        VsDone(s, STATUS_SUCCESS);
        return;
    default:
        VsDone(s, STATUS_NOT_IMPLEMENTED);
        return;
    }
    if (!d->Ready) {
        VsDone(s, STATUS_DEVICE_NOT_READY);
        return;
    }
    VsAccepted(s, UvFlowControl(&d->Flow, s, s->StreamObject, command, 0));
}

/* A cancel or a timeout (uvcm1.c 303-306): the start is not cancelled,
   completing when its thread has its result; a property request held is
   completed cancelled when not yet given; everything else is the
   policy's, which marks it. */
static VOID STREAMAPI VsCancel(PHW_STREAM_REQUEST_BLOCK s)
{
    VS_DEV *d = VsOf(s);
    if (!d->Live || s == d->Init) return;
    if (s == d->Prop) {
        if (!d->PropGiven) d->PropCancel = TRUE;
        return;
    }
    if (d->Ready) (void)UvFlowCancel(&d->Flow, s);
}

static VOID STREAMAPI VsTimeout(PHW_STREAM_REQUEST_BLOCK s)
{
    VsCancel(s);
}

NTSTATUS DriverEntry(PDRIVER_OBJECT Driver, PUNICODE_STRING Path)
{
    HW_INITIALIZATION_DATA init;

    RdcuPlatInit(Path != NULL ? (const unsigned short *)Path->Buffer : NULL,
                 Path != NULL ? (unsigned int)Path->Length : 0);
    /* the image held while anything of it can be called back (rdcuclaw.h;
       record 0031, section 14, questions 930 and 933): without it the
       WDM host's start binds nothing */
    RdcuClAwImage(Driver);
    KeInitializeSpinLock(&VsLock);
    VsDevs = NULL;
#if defined(_MSC_VER) && defined(_M_IX86)
    VsBootRun = VsBootBody;
    VsJoinRun = VsJoinBody;
    VsSetEvent = KeSetEvent;
#endif
    VsZero(&init, sizeof(init));
    init.HwInitializationDataSize = sizeof(init);
    init.HwReceivePacket = VsReceive;
    init.HwCancelPacket = VsCancel;
    init.HwRequestTimeoutHandler = VsTimeout;
    init.DeviceExtensionSize = sizeof(VS_DEV);
    /* the class's synchronization on, no interrupt (uvcm1.c 317-319) */
    init.TurnOffSynchronization = FALSE;
    return StreamClassRegisterAdapter(Driver, Path, &init);
}
