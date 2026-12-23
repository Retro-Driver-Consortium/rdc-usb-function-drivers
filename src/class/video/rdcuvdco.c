/*
 * rdcuvdco.c (WINUSB 1.4-pre's usbvideo.c) - USB Video Class (UVC 1.0 / 1.1 / 1.5) cameras.
 *
 * The VideoControl interface is parsed for the processing unit (brightness,
 * contrast, ... controls), the VideoStreaming interface for its formats
 * (uncompressed YUY2/UYVY/NV12/I420/Y800 and MJPEG) and frame sizes.  A stream
 * is negotiated with the probe/commit controls, runs on an isochronous
 * alternate setting chosen by bandwidth (or on the bulk endpoint of bulk-only
 * cameras), and the payload headers are put back together into frames.
 * Completed frames are kept triple buffered: the capture side always has a
 * buffer to fill and a reader gets the newest whole frame.
 *
 * Applications reach the cameras through \\.\WinUsb (IOCTL_WINUSB_VIDEO_*,
 * winusbioc.h); usbcam.exe shows and records them.
 *
 * Changed on arrival in rdc-usb-function-drivers (design record 0041, roadmap task 8.1):
 * WINUSB 1.4-pre's src/nt/src/usbvideo.c, less the non-UVC cameras of Linux's gspca
 * tables (questions 210 and 212: they never entered the candidate), with this
 * repository's file names; the probe starts from the camera's own defaults (GET_DEF) and
 * is set at 48, 34 and 26 bytes in turn until one is taken, from WINUSB 1.4-pre's
 * src/core/uvc.c (record 0014, section 4). Then moved off rdc-usb-core's interim seam onto
 * the class-driver contract (record 0041, section 7; questions 831 to 836): one instance a
 * camera, made by the class table RdcuVdClass; the upward calls on an instance, the frame
 * read never waiting and the host told of a frame; streaming from an isochronous alternate
 * over the lower edge's packets, each transfer as soon as possible, and from a bulk
 * endpoint; the payloads put together into frames as they arrived. Then the processing unit's
 * automatic controls, white balance component, power line frequency's range, GET_INFO, a
 * manual set turning its automatic control off and the restore after a reset in that order
 * (record 0044, section 18; questions 1062 to 1069). Each change is an edit of
 * scripts/arrival-video/video-ranges.json, with its reason.
 */

#include "rdcuvdco.h"
#include "rdcuclut.h"

/* The seam's names the arrived lines use, over the contract's helpers (question 831): the
   descriptor walk, byte order, memory and four statuses. */
#define USB_DT_INTERFACE        0x04
#define USB_DT_ENDPOINT         0x05
#define USB_DT_SS_EP_COMP       0x30
#define USB_EP_ISOCH            1
#define USB_EP_BULK             2
#define USB_RT_OUT              0x00
#define USB_RT_IN               0x80
#define USB_RT_CLASS            0x20
#define USB_RT_INTERFACE        0x01
#define USB_OK                  RDCUCL_OK
#define USB_ERR_PARAM           RDCUCL_E_PARAM
#define USB_ERR_IO              RDCUCL_E_IO
#define USB_ERR_NOMEM           RDCUCL_E_NOMEM
#define GET16(p)                RdcuClUtGet16(p)
#define GET32(p)                RdcuClUtGet32(p)
#define PUT32(p, v)             RdcuClUtPut32((p), (v))
#define UsbNextDesc(c, e)       RdcuClUtNextDesc((c), (e))
#define UsbMemCpy(d, s, n)      RdcuClUtCopy((d), (s), (n))
#define UsbMemSet(d, v, n)      RdcuClUtSet((d), (UCHAR)(v), (n))
#ifndef NULL
#define NULL                    0
#endif

#define CC_VIDEO                0x0E
#define SC_VIDEOCONTROL         0x01
#define SC_VIDEOSTREAMING       0x02
#define CS_INTERFACE            0x24

#define VC_HEADER               0x01
#define VC_PROCESSING_UNIT      0x05
#define VS_INPUT_HEADER         0x01
#define VS_FORMAT_UNCOMPRESSED  0x04
#define VS_FRAME_UNCOMPRESSED   0x05
#define VS_FORMAT_MJPEG         0x06
#define VS_FRAME_MJPEG          0x07
#define VS_FORMAT_FRAME_BASED   0x10
#define VS_FRAME_FRAME_BASED    0x11

#define SET_CUR                 0x01
#define GET_CUR                 0x81
#define GET_MIN                 0x82
#define GET_MAX                 0x83
#define GET_RES                 0x84
#define GET_INFO                0x86
#define GET_DEF                 0x87
#define VS_PROBE_CONTROL        0x01
#define VS_COMMIT_CONTROL       0x02

#define MAX_ALTS                16
#define NXFER                   6


#define NXFER                   6
#define NPKT_HS                 32
#define NPKT_FS                 16
#define BULK_XFER               0x8000
#define MAX_FRAME_BYTES         (16UL * 1024 * 1024)
#define RETRY_MS                10UL        /* Work's next try of a refused resubmit (question 835) */

typedef struct _UVC_ALT {
    UCHAR       Alt;
    const UCHAR *Ep;
    ULONG       Bytes;              /* per service interval */
} UVC_ALT;

typedef struct RdcuClInst UVC_DEV;

typedef struct _UVC_XFER {
    struct RdcuClInst *U;
    RDCUCL_XFER X;
    RDCUCL_ISO_PACKET *Pkt;
    ULONG       NPkt;
    UCHAR      *Buf;
    ULONG       Size;
    UCHAR       Busy;
    UCHAR       Done;               /* completed and waiting its turn (question 835) */
    UCHAR       Queued;             /* asked for, waiting for the submitter */
    BOOLEAN     IsoGap;             /* the lower edge held no transfer when this one was given */
    ULONG       Order;              /* its place in the order the transfers were given */
} UVC_XFER;

struct RdcuClInst {
    RDCUCL_HOST *Host;
    RDCUCL_DEV *Dev;
    ULONG       Speed;              /* RDCUCL_SPEED_* */
    USHORT      Vid, Pid;           /* for the log */
    UCHAR       VcIf, VsIf, PuId;
    USHORT      Bcd;
    ULONG       PuControls;
    WINUSB_CAMERA Pub;
    UCHAR       FmtIdx[WINUSB_VID_FORMATS];              /* bFormatIndex */
    UCHAR       FrIdx[WINUSB_VID_FORMATS][WINUSB_VID_FRAMES];
    UCHAR       Mjpeg[WINUSB_VID_FORMATS];
    UCHAR       StillMethod;      /* the VS input header's bStillCaptureMethod, read and logged (question 1116) */
    /* each frame's interval data, for the negotiated answer's check: the descriptor
       (its list and its range both start at byte 26) and the discrete count, 0 continuous
       (question 1114) */
    const UCHAR *IvPtr[WINUSB_VID_FORMATS][WINUSB_VID_FRAMES];
    UCHAR       IvCount[WINUSB_VID_FORMATS][WINUSB_VID_FRAMES];
    UVC_ALT     Alts[MAX_ALTS];
    int         NAlts;
    const UCHAR *BulkEp;
    /* stream */
    BOOLEAN     Running, Stopping, Gone;
    BOOLEAN     Resetting, Want;    /* Want: a stream started and not stopped (question 836) */
    BOOLEAN     Kept;               /* a transfer stays the layer below's: no stream again, memory kept */
    ULONG       AltRetryAt;
    BOOLEAN     AltRetryArmed;
    RDCUCL_STATUS AltLast;          /* the last stop's selection of alternate 0, RDCUCL_OK when none was owed */
    WINUSB_VID_START Request;
    ULONG       ControlSet;
    LONG        ControlValue[32];
    RDCUCL_PIPE *Pipe;
    RDCUVD_HOSTCFG HostCfg;
    ULONG       Transfers;
    UVC_XFER   *X;
    UVC_XFER    DefaultX[NXFER];
    RDCUCL_ISO_PACKET DefaultPkt[NXFER][NPKT_HS];
    ULONG       Pending;
    ULONG       Submitting;
    ULONG       IsoHeld;            /* given to the lower edge, under the lock */
    BOOLEAN     IsoGiven;           /* at least one accepted since this start */
    ULONG       IsoSpanFrames;      /* transfer span rounded up to 1 ms frames */
    ULONG       IsoNextFrame;       /* latest expected start, in assembly order */
    BOOLEAN     IsoFrameKnown;
    BOOLEAN     Owned;              /* the stream's state held by an upward call, the detach or a reset */
    BOOLEAN     ResetOwns;          /* held by the reset running (question 835) */
    BOOLEAN     PipeLost;           /* a reset closed, or may have closed, the pipe while a call held the stream */
    BOOLEAN     RetryStart;         /* a gate refused recovery before ResetBegin */
    ULONG       RetryStartAt;
    BOOLEAN     RestoreOwed;        /* a reset found a call holding the stream: controls and stream owed */
    BOOLEAN     Opening;            /* a pipe is being opened */
    BOOLEAN     Submitter;          /* one context gives the transfers, the others ask it */
    BOOLEAN     Assembling;         /* a completion is putting payloads together */
    ULONG       ResetGen;           /* resets begun */
    ULONG       ResetsDrained;      /* resets whose drain has ended: their ResetEnd entered */
    ULONG       ResetsEnded;        /* resets whose ResetEnd has returned its last use of the instance */
    ULONG       NextSeq, NextDone;  /* the order of the transfers given, and the next to put together */
    UCHAR      *Frame[3];
    ULONG       FrameAlloc;
    ULONG       Expected;           /* bytes of an uncompressed frame, 0 = any */
    int         Fill, Ready, Read;
    ULONG       FillLen;
    UCHAR       Fid, FidValid, FillErr, FillOver, FillStill;
    BOOLEAN     BulkLost, BulkRan, BulkUnsure, BulkFailureCounted;
    ULONG       BulkSkip;           /* default reader: bytes of a failed bulk payload still to discard */
    UCHAR       BulkFailed;         /* default reader: a bulk transfer failed, the halt is cleared at stop */
    BOOLEAN     BulkRetryArmed, HuntHeld, HdrVariable;
    UCHAR       HuntFid, HdrLen, HdrFlags;
    ULONG       BulkRetryAt, HuntLeft;
    BOOLEAN     FidLost, LossOpen, FidErrorCounted, AfterEof;
    ULONG       ReadyLen, ReadySeq, ReadyFlags, ReadyTime, Seq;
    ULONG       ReadSeq, ReadLen;
    ULONG       FourCC;
    USHORT      Width, Height;
    ULONG       Interval;
    ULONG       Frames, Errors, Payloads, SubmitErrors;
    UCHAR       Retry;
    UCHAR       DeferEof, PendingEof;
    ULONG       BulkPayload, PayloadLeft;
};

/* ------------------------------------------------------------------ */
/* descriptor parsing                                                  */
/* ------------------------------------------------------------------ */
static ULONG IsoBytes(ULONG Speed, const UCHAR *Ep, const UCHAR *End)
{
    ULONG mp = GET16(Ep + 4);
    const UCHAR *c = UsbNextDesc(Ep, End);
    if (Speed >= RDCUCL_SPEED_SUPER && c != NULL && c[1] == USB_DT_SS_EP_COMP && c[0] >= 6) {
        ULONG bpi = GET16(c + 4);
        if (bpi) return bpi;
        return (mp & 0x7FF) * (c[2] + 1UL) * ((c[3] & 3) + 1UL);
    }
    if (Speed == RDCUCL_SPEED_HIGH) return (mp & 0x7FF) * (((mp >> 11) & 3) + 1);
    return mp & 0x7FF;
}

/* a * b, or 1 when it overflows ULONG (question 1118) */
static int MulOverflow(ULONG a, ULONG b, ULONG *out)
{
    if (a != 0 && b > 0xFFFFFFFFUL / a) return 1;
    *out = a * b;
    return 0;
}

/* The exact bytes of an uncompressed frame, or 1 when it overflows ULONG or
   its sides cannot carry the format: the pixels, then the format's bits, both
   checked; M420, NV12 and I420 (12 bits) are the pixels plus half again, their
   sides even (question 1118). */
static int VdBytes(ULONG w, ULONG h, ULONG bpp, ULONG *out)
{
    ULONG pixels;
    if (MulOverflow(w, h, &pixels)) return 1;
    if (bpp == 12) {
        if ((w & 1) || (h & 1)) return 1;      /* the chroma planes halve the sides */
        if (pixels > 0xFFFFFFFFUL - pixels / 2) return 1;
        *out = pixels + pixels / 2;
        return 0;
    }
    if (MulOverflow(pixels, bpp, out)) return 1;
    *out /= 8;
    return 0;
}

/* The four uncompressed GUIDs whose bits per pixel the core holds a format to
   (UVC 1.5, Table 2-1): YUY2 16, NV12, I420 and M420 12; the tail
   0000-0010-8000-00aa00389b71. 0 for any other GUID, kept as it is. */
static int GuidBpp(const UCHAR *g, ULONG *want)
{
    static const UCHAR tail[12] = { 0, 0, 0x10, 0, 0x80, 0, 0, 0xAA, 0, 0x38, 0x9B, 0x71 };
    ULONG fcc = GET32(g);
    int i;
    for (i = 0; i < 12; i++) if (g[4 + i] != tail[i]) return 0;
    if (fcc == WINUSB_FCC_YUY2) { *want = 16; return 1; }
    if (fcc == WINUSB_FCC_NV12 || fcc == WINUSB_FCC_I420 || fcc == WINUSB_FCC_M420) { *want = 12; return 1; }
    return 0;
}

/* Whether an interval is the frame's: on its discrete list, or on its
   continuous range and step; the list and the triple both start at byte 26
   of the descriptor (UVC 1.1, Table 3-3) (question 1114). */
static int IntervalOk(const UCHAR *d, UCHAR count, ULONG interval)
{
    ULONG i;
    if (count) {
        for (i = 0; i < count; i++) if (GET32(d + 26 + 4 * i) == interval) return 1;
        return 0;
    }
    {
        ULONG lo = GET32(d + 26), hi = GET32(d + 30), step = GET32(d + 34);
        return interval >= lo && interval <= hi && step != 0 && (interval - lo) % step == 0;
    }
}

static void AddFrame(UVC_DEV *u, int f, const UCHAR *d, UCHAR bNumFrames)
{
    WINUSB_VID_FORMAT *F = &u->Pub.Format[f];
    WINUSB_VID_FRAME *R;
    ULONG n, k, type, defo;
    UCHAR idx;

    /* a bad frame is left out and logged; a format that keeps no frame is
       removed by EndFormat (questions 1111 and 1118); the length is checked
       before any field of the frame is read */
    if (F->NumFrames >= WINUSB_VID_FRAMES) return;
    if (d[0] < 26) {
        RdcuClUtLog(RDCUCL_UT_INFO, "video %04x:%04x: format %u frame left out (short)\n", u->Vid, u->Pid, u->FmtIdx[f]);
        return;
    }
    idx = d[3];
    if (idx == 0 || idx > bNumFrames) {
        RdcuClUtLog(RDCUCL_UT_INFO, "video %04x:%04x: format %u frame %u left out (index)\n", u->Vid, u->Pid, u->FmtIdx[f], idx);
        return;
    }
    for (k = 0; k < F->NumFrames; k++) if (u->FrIdx[f][k] == idx) {
        RdcuClUtLog(RDCUCL_UT_INFO, "video %04x:%04x: format %u frame %u left out (seen before)\n", u->Vid, u->Pid, u->FmtIdx[f], idx);
        return;
    }
    R = &F->Frame[F->NumFrames];
    R->Width = GET16(d + 5);
    R->Height = GET16(d + 7);
    if (R->Width == 0 || R->Height == 0) {
        RdcuClUtLog(RDCUCL_UT_INFO, "video %04x:%04x: format %u frame %u left out (size)\n", u->Vid, u->Pid, u->FmtIdx[f], idx);
        return;
    }
    type = d[2] == VS_FRAME_FRAME_BASED ? d[21] : d[25];
    defo = d[2] == VS_FRAME_FRAME_BASED ? 17 : 21;
    /* the length holds the interval list, or the continuous triple */
    if (type == 0 ? d[0] != 38 : d[0] != 26 + 4 * type) {
        RdcuClUtLog(RDCUCL_UT_INFO, "video %04x:%04x: format %u frame %u left out (length)\n", u->Vid, u->Pid, u->FmtIdx[f], idx);
        return;
    }
    /* an uncompressed frame whose exact size overflows, or is above the
       frame bound, is left out (question 1118) */
    if (d[2] == VS_FRAME_UNCOMPRESSED) {
        ULONG exact;
        if (VdBytes(R->Width, R->Height, F->BitsPerPixel, &exact) || exact > MAX_FRAME_BYTES) {
            RdcuClUtLog(RDCUCL_UT_INFO, "video %04x:%04x: format %u frame %u left out (size)\n", u->Vid, u->Pid, u->FmtIdx[f], idx);
            return;
        }
    }
    /* dwMinBitRate above dwMaxBitRate (uncompressed and MJPEG, UVC 1.1, Table 3-3) */
    if (d[2] != VS_FRAME_FRAME_BASED && GET32(d + 9) > GET32(d + 13)) {
        RdcuClUtLog(RDCUCL_UT_INFO, "video %04x:%04x: format %u frame %u left out (bit rate)\n", u->Vid, u->Pid, u->FmtIdx[f], idx);
        return;
    }
    R->MaxFrameSize = (d[2] == VS_FRAME_FRAME_BASED) ? (ULONG)R->Width * R->Height * 2 : GET32(d + 17);
    n = 0;
    if (type == 0) {
        /* continuous: minimum, maximum and step (UVC 1.1, Table 3-3) */
        ULONG mn = GET32(d + 26), mx = GET32(d + 30), step = GET32(d + 34), def = GET32(d + defo);
        if (mn == 0 || mx < mn || step == 0 || def < mn || def > mx || (def - mn) % step != 0) {
            RdcuClUtLog(RDCUCL_UT_INFO, "video %04x:%04x: format %u frame %u left out (interval)\n", u->Vid, u->Pid, u->FmtIdx[f], idx);
            return;
        }
        R->Interval[n++] = mn;
        if (def > mn && def < mx) R->Interval[n++] = def;
        if (mx > mn) R->Interval[n++] = mx;
    } else {
        /* discrete: zero values and duplicates dropped, the rest sorted,
           shortest first, as before; the whole list is examined, so a default
           past the eight the upward frame holds still names the frame, and a
           shorter value found late pushes the longest out; the frame is left
           out only when nothing remains or the default is not among the
           values kept (question 1111) */
        ULONG def = GET32(d + defo);
        int found = 0;
        for (k = 0; k < type; k++) {
            ULONG v = GET32(d + 26 + 4 * k), j;
            if (v == 0) continue;
            if (v == def) found = 1;
            for (j = 0; j < n; j++) if (R->Interval[j] == v) break;
            if (j < n) continue;
            if (n < WINUSB_VID_INTERVALS) {
                for (j = n; j > 0 && R->Interval[j - 1] > v; j--) R->Interval[j] = R->Interval[j - 1];
                R->Interval[j] = v;
                n++;
            } else if (v < R->Interval[n - 1]) {
                for (j = n - 1; j > 0 && R->Interval[j - 1] > v; j--) R->Interval[j] = R->Interval[j - 1];
                R->Interval[j] = v;
            }
        }
        if (n == 0) {
            RdcuClUtLog(RDCUCL_UT_INFO, "video %04x:%04x: format %u frame %u left out (interval)\n", u->Vid, u->Pid, u->FmtIdx[f], idx);
            return;
        }
        if (!found) {
            RdcuClUtLog(RDCUCL_UT_INFO, "video %04x:%04x: format %u frame %u left out (default)\n", u->Vid, u->Pid, u->FmtIdx[f], idx);
            return;
        }
    }
    R->NumIntervals = n;
    u->FrIdx[f][F->NumFrames] = idx;
    u->IvPtr[f][F->NumFrames] = d;
    u->IvCount[f][F->NumFrames] = (UCHAR)type;
    F->NumFrames++;
}

/* A format finished: a format that kept no frame is removed and its slot
   reused; a frame count short of bNumFrameDescriptors is logged, not refused
   (questions 1111 and 1112). */
static void EndFormat(UVC_DEV *u, int f, UCHAR bNumFrames)
{
    if (f < 0) return;
    if (u->Pub.Format[f].NumFrames == 0) {
        RdcuClUtLog(RDCUCL_UT_INFO, "video %04x:%04x: format %u keeps no frame, removed\n", u->Vid, u->Pid, u->FmtIdx[f]);
        u->Pub.NumFormats--;
        return;
    }
    if (u->Pub.Format[f].NumFrames != bNumFrames) {
        RdcuClUtLog(RDCUCL_UT_INFO, "video %04x:%04x: format %u keeps %u of its %u frames\n",
                    u->Vid, u->Pid, u->FmtIdx[f], u->Pub.Format[f].NumFrames, bNumFrames);
    }
}

static void ParseStreaming(UVC_DEV *u, const UCHAR *If, const UCHAR *End)
{
    const UCHAR *d, *hdr = NULL;
    const UCHAR *csEnd = End;
    UCHAR vsEp, bNumFrames = 0;
    UCHAR fmtSub[WINUSB_VID_FORMATS];
    int f = -1;
    UCHAR alt = If[3];

    /* the VS input header (subtype 1) heads the interface's class block; a
       missing or mismatched one ends the walk, the camera then having no
       format. It is looked for, not taken as the first descriptor: an
       alternate 0 bulk endpoint may come before it (question 1113). */
    d = If;
    while ((d = UsbNextDesc(d, End)) != NULL) {
        if (d[0] < 3) break;                 /* a length below 3 ends the walk */
        if (d[1] == USB_DT_INTERFACE) break;
        if (d[1] == CS_INTERFACE && d[2] == VS_INPUT_HEADER) { hdr = d; break; }
    }
    if (hdr == NULL || hdr[0] < 13 || hdr[0] != 13 + hdr[3] * hdr[12]) {
        RdcuClUtLog(RDCUCL_UT_INFO, "video %04x:%04x: streaming interface without a usable input header\n", u->Vid, u->Pid);
        return;
    }
    vsEp = hdr[6];
    u->StillMethod = hdr[9];
    RdcuClUtLog(RDCUCL_UT_INFO, "video %04x:%04x: still capture method %u\n", u->Vid, u->Pid, u->StillMethod);
    {
        ULONG total = GET16(hdr + 4);
        if (total < hdr[0]) {
            RdcuClUtLog(RDCUCL_UT_INFO, "video %04x:%04x: streaming interface with a bad input header\n", u->Vid, u->Pid);
            return;
        }
        csEnd = hdr + total;
        if (csEnd > End) csEnd = End;
    }

    /* the walk: the formats and frames inside the header's declared block,
       then the alternates' endpoints; what was kept before a descriptor that
       breaks the walk stays (question 1113) */
    d = If;
    while ((d = UsbNextDesc(d, End)) != NULL) {
        if (d[1] == USB_DT_INTERFACE && d[0] >= 9) {
            if (d[2] != u->VsIf) break;
            alt = d[3];
            continue;
        }
        if (d[0] < 3) break;                    /* a bLength below 3 ends the walk */
        if (d[1] == USB_DT_ENDPOINT && d[0] >= 7 && (d[2] & 0x80)) {
            ULONG mp = GET16(d + 4);
            if (d[2] != vsEp) continue;         /* only the endpoint the header names */
            if (d[2] & 0x70) continue;          /* bEndpointAddress's reserved bits 6 to 4 set (USB 2.0, Table 9-13) */
            if ((d[2] & 0x0F) == 0) continue;   /* no endpoint 0 */
            if (mp & 0xE000) continue;          /* wMaxPacketSize's reserved bits 15 to 13 set (USB 2.0, Table 9-13) */
            if ((d[3] & 3) == USB_EP_ISOCH) {
                if (alt == 0) continue;         /* no isochronous endpoint at alternate 0 */
                if (((mp >> 11) & 3) == 3) continue;  /* the reserved fourth transaction encoding (USB 2.0, Table 9-13) */
                if (u->Speed == RDCUCL_SPEED_FULL && ((mp >> 11) & 3) != 0) continue;
                if (u->Speed == RDCUCL_SPEED_HIGH && ((mp >> 11) & 3) == 1 && (mp & 0x7FF) < 513) continue;
                if (u->Speed == RDCUCL_SPEED_HIGH && ((mp >> 11) & 3) == 2 && (mp & 0x7FF) < 683) continue;
                if ((mp & 0x7FF) != 0 && u->NAlts < MAX_ALTS) {
                    u->Alts[u->NAlts].Alt = alt;
                    u->Alts[u->NAlts].Ep = d;
                    u->Alts[u->NAlts].Bytes = IsoBytes(u->Speed, d, End);
                    u->NAlts++;
                }
            } else if ((d[3] & 3) == USB_EP_BULK) {
                if (alt == 0 && u->BulkEp == NULL) u->BulkEp = d;
            }
            continue;
        }
        if (d[1] != CS_INTERFACE || alt != 0) continue;
        if (d == hdr) continue;                 /* the header itself, not a format */
        if (d >= csEnd || (ULONG)(csEnd - d) < d[0]) break;   /* a class descriptor at or past the header's block ends the walk */
        switch (d[2]) {
        case VS_FORMAT_UNCOMPRESSED:
        case VS_FORMAT_FRAME_BASED: {
            ULONG fixed = (d[2] == VS_FORMAT_UNCOMPRESSED ? 27 : 28);
            ULONG want;
            int seen, k;
            EndFormat(u, f, bNumFrames);
            f = -1;
            /* its whole fixed part, 27 bytes uncompressed or 28 frame based (UVC 1.1) */
            if (u->Pub.NumFormats >= WINUSB_VID_FORMATS) break;
            if (d[0] < fixed) {                 /* a fixed part shorter than the checks need */
                RdcuClUtLog(RDCUCL_UT_INFO, "video %04x:%04x: a format left out (short)\n", u->Vid, u->Pid);
                break;
            }
            if (d[3] == 0) {                    /* bFormatIndex 0 */
                RdcuClUtLog(RDCUCL_UT_INFO, "video %04x:%04x: a format left out (index)\n", u->Vid, u->Pid);
                break;
            }
            seen = 0;
            for (k = 0; k < (int)u->Pub.NumFormats; k++) if (u->FmtIdx[k] == d[3]) seen = 1;
            if (seen) {                         /* bFormatIndex seen before */
                RdcuClUtLog(RDCUCL_UT_INFO, "video %04x:%04x: a format left out (seen before)\n", u->Vid, u->Pid);
                break;
            }
            if (d[2] == VS_FORMAT_UNCOMPRESSED && GuidBpp(d + 5, &want) && d[21] != want) {
                RdcuClUtLog(RDCUCL_UT_INFO, "video %04x:%04x: a format left out (bits per pixel)\n", u->Vid, u->Pid);
                break;
            }
            f = u->Pub.NumFormats++;
            u->FmtIdx[f] = d[3];
            bNumFrames = d[4];
            fmtSub[f] = d[2];
            u->Mjpeg[f] = 0;                    /* a reused slot must not keep its MJPEG flag (question 1112) */
            u->Pub.Format[f].FourCC = GET32(d + 5);
            if (u->Pub.Format[f].FourCC == WINUSB_FOURCC('M', 'J', 'P', 'G') ||
                u->Pub.Format[f].FourCC == WINUSB_FOURCC('m', 'j', 'p', 'g')) {
                u->Pub.Format[f].FourCC = WINUSB_FCC_MJPG;
                u->Mjpeg[f] = 1;
            }
            u->Pub.Format[f].BitsPerPixel = (UCHAR)(d[2] == VS_FORMAT_UNCOMPRESSED ? d[21] : 0);
            break;
        }
        case VS_FORMAT_MJPEG: {
            int seen, k;
            EndFormat(u, f, bNumFrames);
            f = -1;
            /* its whole 11 byte fixed part (UVC 1.1) */
            if (u->Pub.NumFormats >= WINUSB_VID_FORMATS) break;
            if (d[0] < 11) {
                RdcuClUtLog(RDCUCL_UT_INFO, "video %04x:%04x: a format left out (short)\n", u->Vid, u->Pid);
                break;
            }
            if (d[3] == 0) {                    /* bFormatIndex 0 */
                RdcuClUtLog(RDCUCL_UT_INFO, "video %04x:%04x: a format left out (index)\n", u->Vid, u->Pid);
                break;
            }
            seen = 0;
            for (k = 0; k < (int)u->Pub.NumFormats; k++) if (u->FmtIdx[k] == d[3]) seen = 1;
            if (seen) {                         /* bFormatIndex seen before */
                RdcuClUtLog(RDCUCL_UT_INFO, "video %04x:%04x: a format left out (seen before)\n", u->Vid, u->Pid);
                break;
            }
            f = u->Pub.NumFormats++;
            u->FmtIdx[f] = d[3];
            bNumFrames = d[4];
            fmtSub[f] = d[2];
            u->Pub.Format[f].FourCC = WINUSB_FCC_MJPG;
            u->Mjpeg[f] = 1;
            u->Pub.Format[f].BitsPerPixel = 0;    /* MJPEG is compressed: 0 (question 1112) */
            break;
        }
        case VS_FRAME_UNCOMPRESSED:
        case VS_FRAME_MJPEG:
        case VS_FRAME_FRAME_BASED:
            if (f < 0) break;
            /* a frame under a format of another subtype is left out and logged (question 1111) */
            if ((d[2] == VS_FRAME_UNCOMPRESSED && fmtSub[f] != VS_FORMAT_UNCOMPRESSED) ||
                (d[2] == VS_FRAME_MJPEG && fmtSub[f] != VS_FORMAT_MJPEG) ||
                (d[2] == VS_FRAME_FRAME_BASED && fmtSub[f] != VS_FORMAT_FRAME_BASED)) {
                RdcuClUtLog(RDCUCL_UT_INFO, "video %04x:%04x: format %u frame left out (subtype)\n", u->Vid, u->Pid, u->FmtIdx[f]);
                break;
            }
            AddFrame(u, f, d, bNumFrames);
            break;
        default:
            break;
        }
    }
    EndFormat(u, f, bNumFrames);
}

/* ------------------------------------------------------------------ */
/* attach / detach                                                     */
/* ------------------------------------------------------------------ */
static RDCUCL_STATUS VdAttach(RDCUCL_HOST *Host, RDCUCL_DEV *Dev, ULONG Number, RDCUCL_INST **Inst)
{
    RDCUCL_DEV_INFO info;
    const UCHAR *d, *vs = NULL, *If = NULL, *End;
    UVC_DEV *u;
    int i;

    *Inst = NULL;
    if (RdcuClDevInfo(Dev, &info) != RDCUCL_OK || info.Config == NULL || info.ConfigLength < 9) return USB_ERR_PARAM;
    End = info.Config + info.ConfigLength;
    /* the control interface given, its alternate setting 0 (question 831) */
    d = info.Config;
    while ((d = UsbNextDesc(d, End)) != NULL) {
        if (d[1] == USB_DT_INTERFACE && d[0] >= 9 && d[2] == Number && d[3] == 0) { If = d; break; }
    }
    if (If == NULL || If[5] != CC_VIDEO || If[6] != SC_VIDEOCONTROL ||
        !((info.InterfaceMask[Number / 32] >> (Number % 32)) & 1)) return USB_ERR_PARAM;
    u = (UVC_DEV *)RdcuClMemAlloc(sizeof(UVC_DEV));
    if (u == NULL) return USB_ERR_NOMEM;
    u->Host = Host;
    u->Dev = Dev;
    u->Speed = info.Speed;
    u->Vid = GET16(info.Device + 8);
    u->Pid = GET16(info.Device + 10);
    u->VcIf = If[2];
    u->VsIf = 0xFF;
    d = If;
    while ((d = UsbNextDesc(d, End)) != NULL) {
        if (d[1] == USB_DT_INTERFACE) break;
        if (d[1] != CS_INTERFACE || d[0] < 3) continue;
        if (d[2] == VC_HEADER && d[0] >= 12) {
            u->Bcd = GET16(d + 3);
            if (d[11] >= 1 && d[0] >= 13) u->VsIf = d[12];
        } else if (d[2] == VC_PROCESSING_UNIT && d[0] >= 8 && !u->PuId) {
            ULONG k, n = d[7];
            u->PuId = d[3];
            /* bmControls is bControlSize bytes; take only what the descriptor holds (UVC 1.1) */
            for (k = 0; k < n && k < 3 && 8 + k < d[0]; k++) u->PuControls |= (ULONG)d[8 + k] << (8 * k);
        }
    }
    /* the streaming interface (alternate setting 0), one of the interfaces given to the core */
    d = info.Config;
    while ((d = UsbNextDesc(d, End)) != NULL) {
        if (d[1] == USB_DT_INTERFACE && d[0] >= 9 && d[5] == CC_VIDEO && d[6] == SC_VIDEOSTREAMING && d[3] == 0 &&
            (u->VsIf == 0xFF || d[2] == u->VsIf) && ((info.InterfaceMask[d[2] / 32] >> (d[2] % 32)) & 1)) {
            vs = d;
            u->VsIf = d[2];
            break;
        }
    }
    if (vs == NULL) {
        RdcuClMemFree(u);
        return USB_ERR_PARAM;
    }
    ParseStreaming(u, vs, End);
    if (u->Pub.NumFormats == 0 || (u->NAlts == 0 && u->BulkEp == NULL)) {
        RdcuClUtLog(RDCUCL_UT_INFO, "video %04x:%04x: video camera without usable formats or endpoints\n", u->Vid, u->Pid);
        RdcuClMemFree(u);
        return USB_ERR_PARAM;
    }
    u->Pub.NumFormats = u->Pub.NumFormats;
    u->Pub.UvcMinor = (UCHAR)(u->Bcd & 0xFF);
    /* processing unit bitmap (bit 0 brightness, 1 contrast, 2 hue, 3 saturation, 4 sharpness, 5 gamma,
       6 WB temperature, 7 WB component, 9 gain, 10 power line, 11 hue auto, 12 WB temperature auto,
       13 WB component auto, 18 contrast auto; UVC 1.5, Table 3-8) to selector numbers (Table A-13);
       bit 18 only from UVC 1.5 on, 1.1 reserving it (question 1069) */
    {
        static const UCHAR sel[19] = { 2, 3, 6, 7, 8, 9, 0x0A, 0x0C, 0, 4, 5, 0x10, 0x0B, 0x0D, 0, 0, 0, 0, 0x13 };
        ULONG k;
        for (k = 0; k < 19; k++) {
            if (k == 18 && u->Bcd < 0x0150) continue;
            if ((u->PuControls & (1UL << k)) && sel[k]) u->Pub.Controls |= 1UL << sel[k];
        }
    }
    RdcuClUtFormat(u->Pub.Name, (int)sizeof(u->Pub.Name), "USB Camera %04x:%04x", u->Vid, u->Pid);
    RdcuClUtLog(RDCUCL_UT_INFO, "video %04x:%04x interface %u: video camera, UVC %x.%02x, %u format(s), %d iso setting(s)%s\n",
                u->Vid, u->Pid, u->VcIf, u->Bcd >> 8, u->Bcd & 0xFF, u->Pub.NumFormats, u->NAlts, u->BulkEp ? ", bulk" : "");
    for (i = 0; i < u->Pub.NumFormats; i++) {
        WINUSB_VID_FORMAT *F = &u->Pub.Format[i];
        RdcuClUtLog(RDCUCL_UT_INFO, "  format %u: %c%c%c%c, %u frame size(s), first %ux%u\n", u->FmtIdx[i], (char)F->FourCC,
               (char)(F->FourCC >> 8), (char)(F->FourCC >> 16), (char)(F->FourCC >> 24), F->NumFrames,
               F->NumFrames ? F->Frame[0].Width : 0, F->NumFrames ? F->Frame[0].Height : 0);
    }
    *Inst = u;
    return USB_OK;
}


static void StopNow(UVC_DEV *u, BOOLEAN Select, BOOLEAN Wait);

static void VdDetach(RDCUCL_INST *u)
{
    RDCUCL_TOKEN tok = RdcuClLock(u->Host);
    u->Gone = TRUE;
    RdcuClUnlock(u->Host, tok);
    for (;;) {                                      /* a peer's reset that holds the stream on another processor */
        tok = RdcuClLock(u->Host);
        if (!u->Owned) {
            u->Owned = TRUE;
            RdcuClUnlock(u->Host, tok);
            break;
        }
        RdcuClUnlock(u->Host, tok);
        RdcuClStall(1000);
    }
    StopNow(u, TRUE, TRUE);                         /* waits out a reset's gate: every transfer ended */
    for (;;) {                                      /* a peer's reset still using the instance */
        BOOLEAN done;
        tok = RdcuClLock(u->Host);
        done = (BOOLEAN)(u->ResetsEnded == u->ResetGen);
        RdcuClUnlock(u->Host, tok);
        if (done) break;
        RdcuClStall(1000);
    }
    RdcuClUtLog(RDCUCL_UT_INFO, "video %04x:%04x: video camera removed\n", u->Vid, u->Pid);
    if (!u->Kept) RdcuClMemFree(u);                 /* a kept transfer keeps it (question 835) */
}

void RdcuVdInfo(RDCUCL_INST *u, WINUSB_CAMERA *Out)
{
    RDCUCL_TOKEN tok = RdcuClLock(u->Host);
    *Out = u->Pub;
    Out->Streaming = u->Running;
    RdcuClUnlock(u->Host, tok);
}

/* ------------------------------------------------------------------ */
/* streaming                                                           */
/* ------------------------------------------------------------------ */
/* UVC Motion-JPEG (payload specification, section 2.2): the host needs the
   JPEG stream through its EOI, even when the camera pads the payload. */
static ULONG JpegLength(const UCHAR *p, ULONG len)
{
    ULONG first = len > 64 ? len - 64 : 0;
    if (len < 4 || p[0] != 0xFF || p[1] != 0xD8) return 0;
    while (len > first + 1) {
        if (p[len - 2] == 0xFF && p[len - 1] == 0xD9) return len;
        len--;
    }
    return 0;
}

static void FrameDone(UVC_DEV *u)
{
    RDCUCL_TOKEN tok;
    int t;
    BOOLEAN ready = FALSE;
    if (u->FillLen == 0) {
        if (u->HostCfg.Pieces) goto clear;
        u->FillStill = 0;
        return;
    }
    if (u->Expected && u->FillLen != u->Expected) u->FillErr = 1;
    if (u->HostCfg.Pieces && u->FourCC == WINUSB_FCC_MJPG) {
        ULONG len = JpegLength(u->Frame[u->Fill], u->FillLen);
        if (len) u->FillLen = len;
        else u->FillErr = 1;
    }
    if (u->FillOver) u->FillErr = 1;
    if (u->HostCfg.Pieces && (u->FillErr || u->FidLost)) goto clear;
    tok = RdcuClLock(u->Host);
    t = u->Ready;
    u->Ready = u->Fill;
    u->Fill = t;
    u->ReadyLen = u->FillLen;
    u->ReadySeq = ++u->Seq;
    u->ReadyFlags = (u->FillErr ? 1 : 0) | (u->FillStill ? WINUSB_VID_FRAME_HDR_STILL : 0);
    u->ReadyTime = RdcuClClockMs();
    RdcuClUnlock(u->Host, tok);
    u->Frames++;
    if (u->FillErr) u->Errors++;
    ready = TRUE;
clear:
    /* A failed bulk transfer can have counted this frame already. */
    if (u->HostCfg.Pieces && !ready && !u->FidErrorCounted &&
        (u->FillErr || u->FillOver || u->FidLost)) {
        u->Errors++;
        u->FidErrorCounted = TRUE;
    }
    u->FillLen = 0;
    u->FillErr = 0;
    u->FillOver = 0;
    u->FillStill = 0;
    if (u->HostCfg.Pieces) u->PendingEof = 0;
    if (ready) RdcuVdFrameReady(u->Host);
}

static void FrameEof(UVC_DEV *u)
{
    FrameDone(u);
    if (u->HostCfg.Pieces) {
        u->FidLost = FALSE;
        u->LossOpen = FALSE;
        u->FidErrorCounted = FALSE;
        u->AfterEof = TRUE;
    }
}

static void Payload(UVC_DEV *u, const UCHAR *p, ULONG len);

static void AddData(UVC_DEV *u, const UCHAR *p, ULONG n)
{
    if (u->FillLen + n <= u->FrameAlloc) {
        UsbMemCpy(u->Frame[u->Fill] + u->FillLen, p, n);
        u->FillLen += n;
    } else {
        u->FillOver = 1;
    }
}

/* An intact header closes the loss run. If it toggles the FID, the
   loss may also have included the first payloads of the new frame. */
static void MarkLoss(UVC_DEV *u)
{
    if (u->HostCfg.Pieces) u->FidLost = TRUE;
    else u->FillErr = 1;
    u->LossOpen = TRUE;
}

/* A proved boundary ends the restart's deadline. Work reads it under the lock. */
static void BulkProved(UVC_DEV *u)
{
    RDCUCL_TOKEN tok = RdcuClLock(u->Host);
    u->BulkUnsure = FALSE;
    u->BulkFailureCounted = FALSE;
    u->BulkRetryArmed = FALSE;
    RdcuClUnlock(u->Host, tok);
    u->FidLost = TRUE;
    u->LossOpen = FALSE;
    u->PayloadLeft = 0;
}

static void BulkMalformed(UVC_DEV *u, BOOLEAN ended)
{
    RDCUCL_TOKEN tok;

    MarkLoss(u);
    if (ended) return;
    /* Retire the lost fill before the search forgets its FID. */
    FrameDone(u);
    tok = RdcuClLock(u->Host);
    u->BulkUnsure = TRUE;
    u->HuntHeld = FALSE;
    u->HuntLeft = 0;
    RdcuClUnlock(u->Host, tok);
}

/* UVC 1.5, section 2.4.3.3: PTS adds four bytes and SCR six. */
static ULONG HeaderMin(UCHAR flags)
{
    return 2UL + ((flags & 0x04) ? 4UL : 0) + ((flags & 0x08) ? 6UL : 0);
}

static BOOLEAN BulkHeaderShape(const UVC_DEV *u, const UCHAR *p, ULONG len)
{
    if (len < 2 || p[0] < 2 || p[0] > len) return FALSE;
    if (u->HdrLen)
        return (BOOLEAN)(p[0] == u->HdrLen && (p[1] & 0x8C) == u->HdrFlags);
    return (BOOLEAN)(p[0] == HeaderMin(p[1]));
}

/* At the committed payload boundary, optional fields may come and go. */
static BOOLEAN BulkSpillHeader(const UVC_DEV *u, const UCHAR *p, ULONG len)
{
    ULONG min;
    if (len < 2 || p[0] > len) return FALSE;
    min = HeaderMin(p[1]);
    return (BOOLEAN)(p[0] == min || (p[0] == u->HdrLen && p[0] >= min));
}

/* a bulk payload larger than one transfer: the following transfers carry
   more of its data without a header, a short transfer ends it */
static void BulkData(UVC_DEV *u, const UCHAR *p, ULONG len, ULONG size)
{
    ULONG mps = u->HostCfg.Pieces ? GET16(u->BulkEp + 4) & 0x7FF : 0;
    BOOLEAN packetEnd = (BOOLEAN)(mps && len % mps != 0);

    if (u->BulkLost) return;
    if (u->BulkSkip) {
        ULONG packet = GET16(u->BulkEp + 4) & 0x7FF;
        /* A short packet ends a payload (USB 2.0, 5.8.3). Bound the
           discard for cameras that never send one. */
        if (len < size || (packet && len % packet != 0) || len >= u->BulkSkip) u->BulkSkip = 0;
        else u->BulkSkip -= len;
        return;
    }
    if (u->BulkUnsure) {
        if (len < size || packetEnd) {
            BulkProved(u);
            u->FidValid = 0;
            return;
        }
        if (u->HdrVariable || u->BulkPayload % size != 0) return;
        /* Continuation bytes can resemble a header. Require a second
           header at the committed spacing, on the start of a new FID. */
        if (u->HuntLeft) {
            u->HuntLeft--;
            return;
        }
        if (!BulkHeaderShape(u, p, len)) {
            u->HuntHeld = FALSE;
            return;
        }
        if (u->HuntHeld && (p[1] & 1) != u->HuntFid) {
            BulkProved(u);
            u->FidValid = 1;
            u->Fid = u->HuntFid;
        } else {
            u->HuntHeld = TRUE;
            u->HuntFid = (UCHAR)(p[1] & 1);
            u->HuntLeft = u->BulkPayload ? (u->BulkPayload - 1) / size : 0;
            return;
        }
    }
    if (u->PayloadLeft) {
        ULONG left = u->PayloadLeft;
        BOOLEAN spill = (BOOLEAN)(u->HostCfg.Pieces && len > left);
        BOOLEAN eof = (BOOLEAN)(u->PendingEof != 0);
        if (!u->HostCfg.Pieces || !u->FidLost)
            AddData(u, p, len > left ? left : len);
        u->PayloadLeft = (len < size || packetEnd || len >= left) ? 0 : left - len;
        if (!u->PayloadLeft && eof) {
            u->PendingEof = 0;
            FrameEof(u);
        }
        if (!spill) return;
        if (!BulkSpillHeader(u, p + left, len - left)) {
            BulkMalformed(u, (BOOLEAN)(len < size || packetEnd));
            return;
        }
        p += left;
        len -= left;
        size -= left;
    }
    if (u->HostCfg.Pieces && len &&
        (len < 2 || p[0] > len || p[0] < HeaderMin(p[1]))) {
        BulkMalformed(u, (BOOLEAN)(len < size || packetEnd));
        return;
    }
    if (len == size && !packetEnd && u->BulkPayload > len &&
        (u->HostCfg.Pieces || (len >= 2 && p[0] >= 2 && p[0] <= len))) {
        u->PayloadLeft = u->BulkPayload - len;
        u->DeferEof = 1;
    }
    Payload(u, p, len);
    u->DeferEof = 0;
}

static void Payload(UVC_DEV *u, const UCHAR *p, ULONG len)
{
    ULONG hl, n;
    UCHAR fl;
    if (len < 2 || p[0] < 2 || p[0] > len) {
        if (len && u->HostCfg.Pieces) MarkLoss(u);
        return;
    }
    hl = p[0];
    fl = p[1];
    if (u->HostCfg.Pieces && hl < HeaderMin(fl)) {
        MarkLoss(u);
        return;
    }
    if (u->HostCfg.Pieces && u->NAlts == 0) {
        UCHAR shape = (UCHAR)(fl & 0x8C);
        if (u->HdrLen && (hl != u->HdrLen || shape != u->HdrFlags))
            u->HdrVariable = TRUE;
        u->HdrLen = (UCHAR)hl;
        u->HdrFlags = shape;
    }
    u->Payloads++;
    if (u->FidValid && (fl & 1) != u->Fid) {             /* a new frame began */
        /* A loss after EOF belongs to the new frame. */
        if (!u->AfterEof || u->FillLen != 0) FrameDone(u);
        if (u->HostCfg.Pieces) {
            u->FidLost = u->LossOpen;
            u->FidErrorCounted = FALSE;
        } else if (u->LossOpen) {
            u->FillErr = 1;
        }
    }
    u->LossOpen = FALSE;
    u->AfterEof = FALSE;
    u->Fid = (UCHAR)(fl & 1);
    u->FidValid = 1;
    if (fl & 0x40) u->FillErr = 1;
    if (fl & 0x20) u->FillStill = 1;
    n = len - hl;
    if (n) AddData(u, p + hl, n);
    if (fl & 0x02) {                                            /* end of frame */
        if (u->DeferEof) u->PendingEof = 1;                     /* after the rest of the payload */
        else FrameEof(u);
    }
}

static RDCUCL_STATUS Submit(UVC_XFER *x);
static void Drain(UVC_DEV *u);

static void XferDone(RDCUCL_XFER *X)
{
    UVC_XFER *x = (UVC_XFER *)X->Context;
    UVC_DEV *u = x->U;
    RDCUCL_TOKEN tok = RdcuClLock(u->Host);
    if (u->HostCfg.Pieces && x->NPkt) u->IsoHeld--;
    if (X->Status == RDCUCL_E_KEPT) u->Kept = TRUE;
    x->Done = 1;
    RdcuClUnlock(u->Host, tok);
    Drain(u);
}

/* One completed transfer's payloads put together, then the transfer given again. */
static void Assemble(UVC_XFER *x)
{
    UVC_DEV *u = x->U;
    RDCUCL_XFER *X = &x->X;
    RDCUCL_TOKEN tok;
    BOOLEAN again;
    ULONG i;

    if (X->Status == RDCUCL_E_KEPT) {
        /* the transfer and its buffer stay the layer below's for the run (rdcuclle.h, the drain rule) */
        tok = RdcuClLock(u->Host);
        if (u->Pending) u->Pending--;
        RdcuClUnlock(u->Host, tok);
        return;
    }
    if (X->Status != RDCUCL_E_CANCELLED && X->Status != RDCUCL_E_GONE && !u->Stopping) {
        if (u->HostCfg.Pieces && X->Packets == NULL && X->Status != USB_OK) {
            if (X->Status == RDCUCL_E_SHORT) {
                MarkLoss(u);
                u->PayloadLeft = 0;
                u->PendingEof = 0;
                if (!u->BulkLost && u->BulkUnsure) {
                    BulkProved(u);
                    u->FidValid = 0;
                }
            } else {
                tok = RdcuClLock(u->Host);
                if (!u->Stopping) {
                    u->BulkLost = TRUE;
                    if (!u->BulkFailureCounted) {
                        u->Errors++;
                        u->BulkFailureCounted = TRUE;
                    }
                    u->FidErrorCounted = TRUE;
                    u->PayloadLeft = 0;
                    u->PendingEof = 0;
                    RdcuClWakeWork(u->Host);
                }
                RdcuClUnlock(u->Host, tok);
            }
        }
        if (!u->HostCfg.Pieces && X->Packets == NULL && X->Status != USB_OK) {
            MarkLoss(u);
            u->PayloadLeft = 0;
            u->PendingEof = 0;
            u->BulkSkip = X->Status == RDCUCL_E_SHORT ? 0 : u->FrameAlloc;
        }
        if (X->Packets != NULL) {
            if (u->HostCfg.Pieces) {
                /* A whole failure already loses every packet. Its start
                   may describe a refused placement (rdcuclle.h). */
                BOOLEAN known = (BOOLEAN)(X->Status == USB_OK && X->StartFrame != RDCUCL_FRAME_UNKNOWN);
                if (x->IsoGap || (known && u->IsoFrameKnown &&
                    (LONG)(X->StartFrame - u->IsoNextFrame) > 0)) MarkLoss(u);
                u->IsoFrameKnown = known;
                if (known) u->IsoNextFrame = X->StartFrame + u->IsoSpanFrames;
            }
            for (i = 0; i < x->NPkt; i++) {
                if (x->Pkt[i].Status == USB_OK && x->Pkt[i].Actual) {
                    Payload(u, x->Buf + x->Pkt[i].Offset, x->Pkt[i].Actual);
                } else if (x->Pkt[i].Status != USB_OK) MarkLoss(u);
            }
        } else if (X->Status == USB_OK) {
            BulkData(u, x->Buf, X->Actual, x->Size);
        }
    }
    tok = RdcuClLock(u->Host);
    /* The stop can still use the halt mark while it waits for submissions. */
    if (!u->HostCfg.Pieces && X->Packets == NULL && X->Status != USB_OK && X->Status != RDCUCL_E_SHORT &&
        X->Status != RDCUCL_E_CANCELLED && X->Status != RDCUCL_E_GONE)
        u->BulkFailed = 1;
    x->Busy = 0;
    if (u->Pending) u->Pending--;
    again = (BOOLEAN)(u->Running && !u->Stopping && !u->Gone && !u->Kept && !u->PipeLost && !u->BulkLost);
    RdcuClUnlock(u->Host, tok);
    if (again && Submit(x) != USB_OK) {
        u->Retry = 1;                                   /* Work tries again */
        RdcuClWakeWork(u->Host);
    }
}

/* The completions put together one at a time and in the order the transfers were given,
   whatever order and processors they come on: a completion that finds another putting
   together leaves its transfer to it (question 835). The order given is the order submitted:
   one context submits at a time (Submit). */
static void Drain(UVC_DEV *u)
{
    RDCUCL_TOKEN tok = RdcuClLock(u->Host);
    UVC_XFER *x;
    ULONG k;
    if (u->Assembling) {
        RdcuClUnlock(u->Host, tok);
        return;
    }
    u->Assembling = TRUE;
    for (;;) {
        x = NULL;
        for (k = 0; k < u->Transfers; k++) if (u->X[k].Done && u->X[k].Order == u->NextDone) x = &u->X[k];
        if (x == NULL) break;
        x->Done = 0;
        u->NextDone++;
        RdcuClUnlock(u->Host, tok);
        Assemble(x);
        tok = RdcuClLock(u->Host);
    }
    u->Assembling = FALSE;
    RdcuClUnlock(u->Host, tok);
}

/* One transfer given to the layer below: its packets back to back, one a service interval, the
   transfer as soon as the layer below can, no frame number asked (question 833); a bulk
   transfer's short end no error, a short transfer ending a payload (question 834). */
static RDCUCL_STATUS Give(UVC_XFER *x)
{
    UVC_DEV *u = x->U;
    ULONG i;
    UsbMemSet(&x->X, 0, sizeof(x->X));
    x->X.Pipe = u->Pipe;
    x->X.Buffer = x->Buf;
    x->X.Complete = XferDone;
    x->X.Context = x;
    if (x->NPkt) {
        ULONG per = x->Size / x->NPkt;
        for (i = 0; i < x->NPkt; i++) {
            x->Pkt[i].Offset = i * per;
            x->Pkt[i].Length = per;
            x->Pkt[i].Actual = 0;
            x->Pkt[i].Status = 0;
        }
        x->X.Packets = x->Pkt;
        x->X.PacketCount = x->NPkt;
        if (u->HostCfg.Pieces) x->X.StartFrame = RDCUCL_FRAME_UNKNOWN;
        x->X.Flags = RDCUCL_XF_ISO_ASAP | RDCUCL_XF_SHORT_OK;  /* a packet's room not filled is no error */
    } else {
        x->X.Flags = RDCUCL_XF_SHORT_OK;
    }
    x->X.Length = x->Size;
    return RdcuClXferSubmit(&x->X);
}

/* Asks for a transfer to be given. One context gives at a time (Submitter), so the order the
   transfers take (Order) is the order the layer below accepts them; a context that finds another
   giving leaves its transfer queued to it and answers USB_OK, the giver asking Work to try
   again what it could not give (question 835). The caller's own transfer's answer otherwise. */
static RDCUCL_STATUS Submit(UVC_XFER *x)
{
    UVC_DEV *u = x->U;
    RDCUCL_TOKEN tok;
    RDCUCL_STATUS r, mine = USB_OK;
    UVC_XFER *y;
    BOOLEAN wake = FALSE;
    ULONG k, gen;
    tok = RdcuClLock(u->Host);
    if (!u->Running || u->Stopping || u->Gone || u->Kept || u->PipeLost) {
        RdcuClUnlock(u->Host, tok);
        return RDCUCL_E_GONE;
    }
    if (u->BulkLost || x->Busy) {                                  /* already queued (Work and completion race) */
        RdcuClUnlock(u->Host, tok);
        return USB_OK;
    }
    x->Busy = 1;
    x->Queued = 1;
    u->Pending++;
    if (u->Submitter) {                             /* the context giving now gives it, in turn */
        RdcuClUnlock(u->Host, tok);
        return USB_OK;
    }
    u->Submitter = TRUE;
    u->Submitting++;
    for (;;) {
        y = NULL;
        for (k = 0; k < u->Transfers && y == NULL; k++) if (u->X[k].Queued) y = &u->X[k];
        if (y == NULL) break;
        y->Queued = 0;
        if (!u->Running || u->Stopping || u->Gone || u->Kept || u->PipeLost) {
            y->Busy = 0;
            u->Pending--;
            if (y == x) mine = RDCUCL_E_GONE;
            continue;
        }
        if (u->BulkLost) {
            y->Busy = 0;
            u->Pending--;
            continue;
        }
        y->Order = u->NextSeq++;
        y->Done = 0;
        if (u->HostCfg.Pieces && y->NPkt) {
            y->IsoGap = (BOOLEAN)(u->IsoHeld == 0 && u->IsoGiven);
            u->IsoHeld++;       /* completion may run before Give returns */
        }
        gen = u->ResetGen;
        RdcuClUnlock(u->Host, tok);
        r = Give(y);
        tok = RdcuClLock(u->Host);
        if (r == USB_OK && !y->NPkt && u->ResetGen == gen) u->BulkRan = TRUE;
        if (u->HostCfg.Pieces && y->NPkt) {
            if (r == USB_OK) u->IsoGiven = TRUE;
            else u->IsoHeld--;
        }
        if (r != USB_OK) {
            u->NextSeq--;                           /* the one giver: its place was the last */
            y->Busy = 0;
            u->Pending--;
            if (y == x) mine = r;
            else { u->Retry = 1; wake = TRUE; }
            if (u->SubmitErrors++ < 5) {
                RdcuClUnlock(u->Host, tok);
                RdcuClUtLog(RDCUCL_UT_ERR, "video %04x:%04x: submit failed (%d)\n", u->Vid, u->Pid, r);
                tok = RdcuClLock(u->Host);
            }
        }
    }
    u->Submitter = FALSE;
    u->Submitting--;
    RdcuClUnlock(u->Host, tok);
    if (wake) RdcuClWakeWork(u->Host);
    return mine;
}

static void FreeBuffers(UVC_DEV *u)
{
    ULONG i;
    for (i = 0; i < u->Transfers; i++) {
        if (u->X[i].Buf) RdcuClMemFree(u->X[i].Buf);
        u->X[i].Buf = NULL;
    }
    u->Transfers = 0;
    if (u->X != u->DefaultX) RdcuClMemFree(u->X);
    u->X = NULL;
    for (i = 0; i < 3; i++) {
        if (u->Frame[i]) RdcuClMemFree(u->Frame[i]);
        u->Frame[i] = NULL;
    }
}

static BOOLEAN HasHostSettings(UVC_DEV *u)
{
    return (BOOLEAN)(u->HostCfg.Pieces || u->HostCfg.Plan != NULL || u->HostCfg.QueueMs ||
                     u->HostCfg.XferMax);
}

static void SelectZero(UVC_DEV *u)
{
    RDCUCL_STATUS r;
    if (u->Gone || !u->NAlts) r = RDCUCL_OK;
    else if (u->Kept) r = RDCUCL_E_KEPT;
    else r = RdcuClIfSelect(u->Dev, u->VsIf, 0);
    if (r == RDCUCL_E_KEPT) u->Kept = TRUE;
    if (r == RDCUCL_E_GONE) r = RDCUCL_OK;
    u->AltLast = r;
    u->AltRetryArmed = (BOOLEAN)(r != RDCUCL_OK && !u->Kept && HasHostSettings(u));
    if (u->AltRetryArmed) u->AltRetryAt = RdcuClClockMs() + RETRY_MS;
}

/* Never free a buffer a transfer may still hold. Submissions must leave before the close,
   which runs every completion before it returns. A close refused by a peer's device reset's
   gate leaves the pipe and the buffers, and with Wait is tried again until the reset has
   ended; a pipe a reset closed, or may have closed, while a call held the stream is not
   closed by its handle (question 835); a kept transfer leaves the table and buffers for the run. */
static void StopNow(UVC_DEV *u, BOOLEAN Select, BOOLEAN Wait)
{
    RDCUCL_TOKEN tok;
    RDCUCL_STATUS r;
    RDCUCL_PIPE *p;
    BOOLEAN lost, resetPipe;
    ULONG busy;
    tok = RdcuClLock(u->Host);
    u->Stopping = TRUE;
    u->Running = FALSE;
    u->ReadLen = 0;
    RdcuClUnlock(u->Host, tok);
    for (;;) {
        tok = RdcuClLock(u->Host);
        busy = u->Submitting;
        RdcuClUnlock(u->Host, tok);
        if (!busy) break;
        RdcuClStall(10);                            /* a submit on another processor: it never waits */
    }
    resetPipe = (BOOLEAN)(Select && u->HostCfg.Pieces && u->NAlts == 0);
    for (;;) {
        tok = RdcuClLock(u->Host);
        p = u->Pipe;
        lost = u->PipeLost;
        busy = u->ResetsDrained != u->ResetGen;
        if (!lost && p != NULL && u->BulkFailed) {
            u->BulkFailed = 0;
            resetPipe = TRUE;
        }
        RdcuClUnlock(u->Host, tok);
        if (lost) {
            /* a reset closed, or may have closed, the pipe: once every reset begun has drained,
               whatever pipe of the streaming interface stands is ended by selecting its
               alternate 0, which needs no handle (question 835) */
            if (busy) {
                RdcuClStall(1000);
                continue;
            }
            r = RdcuClIfSelect(u->Dev, u->VsIf, 0);
            if (r == RDCUCL_E_BUSY) {
                RdcuClStall(1000);
                continue;
            }
            if (r == RDCUCL_E_KEPT) u->Kept = TRUE;
            break;
        }
        if (p == NULL) break;
        if (resetPipe && !busy) {
            /* A bulk interface has no streaming alternate to leave. */
            RdcuClPipeReset(p);
            resetPipe = FALSE;
            tok = RdcuClLock(u->Host);
            lost = u->PipeLost;
            RdcuClUnlock(u->Host, tok);
            if (lost) continue;
        }
        r = RdcuClPipeClose(p);
        if (r == RDCUCL_E_BUSY) {
            if (!Wait) return;
            RdcuClStall(1000);                      /* a peer's reset on another processor */
            continue;
        }
        if (r == RDCUCL_E_KEPT) u->Kept = TRUE;
        break;
    }
    tok = RdcuClLock(u->Host);
    u->Pipe = NULL;
    u->PipeLost = FALSE;
    RdcuClUnlock(u->Host, tok);
    /* A refused select is answered by Stop. A kept transfer prevents another select. */
    if (Select) SelectZero(u);
    if (!u->Kept) FreeBuffers(u);
    u->Pub.Streaming = 0;
    /* StartNow reopens admission only after new buffers and pipes are ready. */
}

/* One control transfer of the camera's (the seam's UsbControl, on the lower edge). */
static RDCUCL_STATUS VdControl(UVC_DEV *u, UCHAR Type, UCHAR Req, USHORT Value, USHORT Index, USHORT Len, void *Data,
                               ULONG Ms, ULONG *Got)
{
    UCHAR setup[8];
    setup[0] = Type;
    setup[1] = Req;
    setup[2] = (UCHAR)Value;
    setup[3] = (UCHAR)(Value >> 8);
    setup[4] = (UCHAR)Index;
    setup[5] = (UCHAR)(Index >> 8);
    setup[6] = (UCHAR)Len;
    setup[7] = (UCHAR)(Len >> 8);
    return RdcuClDevControl(u->Dev, setup, Data, Len, Ms, Got);
}

static int VsCtl(UVC_DEV *u, UCHAR req, UCHAR cs, UCHAR *buf, USHORT len, ULONG *Got)
{
    ULONG got = 0;
    int r = VdControl(u, (UCHAR)((req & 0x80 ? USB_RT_IN : USB_RT_OUT) | USB_RT_CLASS | USB_RT_INTERFACE), req,
                      (USHORT)(cs << 8), u->VsIf, len, buf, 1000, &got);
    if (Got != NULL) *Got = got;
    return r;
}


/* SET_CUR of the probe control at the length the camera's version names, then at each shorter form
   in turn (48, 34 and 26 bytes; some cameras take only a shorter one than their version says) until
   the camera takes one; *Len is then the length taken, the one the rest of the negotiation uses.
   Never longer than the version names. The last answer when none is taken (uvc.c probe_set; record
   0014, section 4; question 799) */
static int ProbeSet(UVC_DEV *u, UCHAR *probe, USHORT *Len)
{
    static const USHORT lens[3] = { 48, 34, 26 };
    int i, r = USB_ERR_PARAM;
    for (i = 0; i < 3; i++) {
        if (lens[i] > *Len) continue;
        r = VsCtl(u, SET_CUR, VS_PROBE_CONTROL, probe, lens[i], NULL);
        if (r == USB_OK) {
            *Len = lens[i];
            return r;
        }
    }
    return r;
}

/* USB 2.0, Table 9-13. Keep the default interval for an endpoint with
   a reserved value so existing devices still use the same alternate. */
static ULONG ServiceUs(ULONG speed, ULONG interval)
{
    ULONG base = speed >= RDCUCL_SPEED_HIGH ? 125 : 1000;
    return interval >= 1 && interval <= 16 ? base << (interval - 1) : base;
}

static ULONG IsoTransferLimit(ULONG xferMax)
{
    if (xferMax == 0) return RDCUVD_XFER_MAX;
    return xferMax > RDCUVD_XFER_CEIL ? RDCUVD_XFER_CEIL : xferMax;
}

static ULONG IsoTransfers(ULONG queueMs, ULONG xferMax, ULONG serviceUs, ULONG maxPackets, ULONG *packets)
{
    ULONG count, span, limit = IsoTransferLimit(xferMax);
    ULONG minimum = limit < NXFER ? limit : NXFER;
    if (queueMs == 0) return minimum;
    for (;;) {
        span = *packets * serviceUs;
        for (count = minimum; count <= limit; count++) {
            /* Compare whole milliseconds without overflowing QueueMs * 1000
               or the span of the whole queue in microseconds. */
            if (queueMs <= (span / 1000) * count + (span % 1000) * count / 1000) return count;
        }
        if (*packets > maxPackets / 2) return limit;
        *packets *= 2;
    }
}

/* Submit FALSE: a device reset's restore, whose transfers are refused until its end; Work
   gives them after it (question 836). */
static int StartNow(UVC_DEV *u, const WINUSB_VID_START *In, WINUSB_VID_STATUS *Out, BOOLEAN Give,
                    BOOLEAN *PlanRefused)
{
    UCHAR probe[48];
    USHORT plen = u->Bcd >= 0x0150 ? 48 : u->Bcd >= 0x0110 ? 34 : 26;
    WINUSB_VID_FORMAT *F;
    WINUSB_VID_FRAME *R;
    RDCUCL_PIPE_CAPS caps;
    RDCUCL_TOKEN tok;
    ULONG gen;
    ULONG payload, maxFrame, interval, i, best = 0xFFFFFFFFUL, fi = In->Format, pixels, maxXfer = 0;
    ULONG exact = 0;                    /* the uncompressed frame's bytes, overflow checked (question 1118) */
    ULONG serviceUs = 0;
    ULONG epInterval;
    RDCUVD_PLAN plan;
    RDCUCL_ISO_PACKET *pkt;
    int r, a = -1;

    UsbMemSet(Out, 0, sizeof(*Out));
    if (In->Format >= u->Pub.NumFormats) return USB_ERR_PARAM;
    F = &u->Pub.Format[In->Format];
    if (In->Frame >= F->NumFrames) return USB_ERR_PARAM;
    R = &F->Frame[In->Frame];
    if (u->Running || u->Pipe != NULL) StopNow(u, TRUE, FALSE);
    if (u->Pipe != NULL) return RDCUCL_E_BUSY;     /* its close refused by a reset's gate */
    if (u->Kept) return RDCUCL_E_KEPT;             /* the stop found a kept transfer: nothing of it reused */
    interval = In->Interval ? In->Interval : R->Interval[0];
    /* probe: what we want, then what the camera makes of it */
    UsbMemSet(probe, 0, sizeof(probe));
    /* the camera's own defaults first (GET_DEF: the key frame rate, the compression and the other fields
       some cameras do not take as zero), as uvc.c's probe_commit starts; a camera that does not answer
       leaves the structure zero (record 0014, section 4; question 798) */
    if (VsCtl(u, GET_DEF, VS_PROBE_CONTROL, probe, plen, NULL) != USB_OK) UsbMemSet(probe, 0, sizeof(probe));
    probe[0] = 1; probe[1] = 0;                                 /* bmHint: frame interval fixed */
    probe[2] = u->FmtIdx[In->Format];
    probe[3] = u->FrIdx[In->Format][In->Frame];
    PUT32(probe + 4, interval);
    r = ProbeSet(u, probe, &plen);
    if (r != USB_OK) {
        RdcuClUtLog(RDCUCL_UT_ERR, "video %04x:%04x: probe rejected (%d)\n", u->Vid, u->Pid, r);
        return r;
    }
    /* GET_CUR: the negotiated answer, held to the camera's own formats and
       intervals before the commit and before any allocation (questions 1114
       and 1118) */
    {
        ULONG got = 0;
        ULONG f, k, fr;
        int found = 0;
        r = VsCtl(u, GET_CUR, VS_PROBE_CONTROL, probe, plen, &got);
        if (r != USB_OK) {
            RdcuClUtLog(RDCUCL_UT_ERR, "video %04x:%04x: probe rejected: GET_CUR refused (%d)\n", u->Vid, u->Pid, r);
            return r;
        }
        if (got < plen) {
            RdcuClUtLog(RDCUCL_UT_ERR, "video %04x:%04x: probe rejected: GET_CUR answered %u of %u bytes\n",
                        u->Vid, u->Pid, got, plen);
            return USB_ERR_IO;
        }
        /* the camera's choice, a kept format and frame: its own when it
           differs from the one asked (question 1114) */
        for (f = 0; f < u->Pub.NumFormats && !found; f++) {
            if (u->FmtIdx[f] != probe[2]) continue;
            for (k = 0; k < u->Pub.Format[f].NumFrames && !found; k++) {
                if (u->FrIdx[f][k] == probe[3]) {
                    fi = f;
                    F = &u->Pub.Format[f];
                    R = &F->Frame[k];
                    fr = k;
                    found = 1;
                }
            }
        }
        if (!found) {
            RdcuClUtLog(RDCUCL_UT_ERR, "video %04x:%04x: probe rejected: format %u frame %u not offered\n",
                        u->Vid, u->Pid, probe[2], probe[3]);
            return USB_ERR_PARAM;
        }
        interval = GET32(probe + 4);
        if (interval == 0 || !IntervalOk(u->IvPtr[fi][fr], u->IvCount[fi][fr], interval)) {
            RdcuClUtLog(RDCUCL_UT_ERR, "video %04x:%04x: probe rejected: interval %u not the frame's\n",
                        u->Vid, u->Pid, interval);
            return USB_ERR_PARAM;
        }
        if (probe[2] != u->FmtIdx[In->Format] || probe[3] != u->FrIdx[In->Format][In->Frame]) {
            RdcuClUtLog(RDCUCL_UT_INFO, "video %04x:%04x: camera chose format %u frame %u\n", u->Vid, u->Pid, probe[2], probe[3]);
        }
        maxFrame = GET32(probe + 18);
        payload = GET32(probe + 22);
        if (payload < 2) {
            RdcuClUtLog(RDCUCL_UT_ERR, "video %04x:%04x: probe rejected: payload %u\n", u->Vid, u->Pid, payload);
            return USB_ERR_PARAM;
        }
        /* the exact uncompressed size, overflow checked; a size that overflows
           or is above the bound fails before the commit (question 1118) */
        if (!u->Mjpeg[fi] && F->BitsPerPixel &&
            (VdBytes(R->Width, R->Height, F->BitsPerPixel, &exact) || exact > MAX_FRAME_BYTES)) {
            RdcuClUtLog(RDCUCL_UT_ERR, "video %04x:%04x: %ux%u needs more than one frame holds\n",
                        u->Vid, u->Pid, R->Width, R->Height);
            return USB_ERR_NOMEM;
        }
    }
    r = VsCtl(u, SET_CUR, VS_COMMIT_CONTROL, probe, plen, NULL);
    if (r != USB_OK) {
        RdcuClUtLog(RDCUCL_UT_ERR, "video %04x:%04x: commit rejected (%d)\n", u->Vid, u->Pid, r);
        return r;
    }
    /* frame buffers: what the camera says (some say too little), at least an
       uncompressed frame; JPEG frames have at most about a byte per pixel */
    pixels = (ULONG)R->Width * R->Height;
    if (maxFrame > MAX_FRAME_BYTES) maxFrame = 0;
    if (R->MaxFrameSize > maxFrame && R->MaxFrameSize <= MAX_FRAME_BYTES) maxFrame = R->MaxFrameSize;
    if (u->Mjpeg[fi]) {
        if (maxFrame > pixels + 65536) maxFrame = pixels + 65536;
        if (maxFrame < pixels / 4 + 65536) maxFrame = pixels / 4 + 65536;
    } else if (F->BitsPerPixel) {
        if (maxFrame < exact) maxFrame = exact;
    } else if (maxFrame == 0) {
        maxFrame = pixels * 2;
    }
    if (maxFrame > MAX_FRAME_BYTES) {
        RdcuClUtLog(RDCUCL_UT_ERR, "video %04x:%04x: %ux%u needs %u bytes per frame, more than %u\n", u->Vid, u->Pid,
                    R->Width, R->Height, maxFrame, MAX_FRAME_BYTES);
        return USB_ERR_NOMEM;
    }
    u->FourCC = F->FourCC;
    u->Width = R->Width;
    u->Height = R->Height;
    u->Interval = interval;
    u->Expected = (F->BitsPerPixel && !u->Mjpeg[fi]) ? exact : 0;
    u->FrameAlloc = maxFrame + 4096;
    for (i = 0; i < 3; i++) {
        u->Frame[i] = (UCHAR *)RdcuClMemAlloc(u->FrameAlloc);
        if (u->Frame[i] == NULL) {
            RdcuClUtLog(RDCUCL_UT_ERR, "video %04x:%04x: no memory for 3 frames of %u bytes\n", u->Vid, u->Pid, u->FrameAlloc);
            FreeBuffers(u);
            return USB_ERR_NOMEM;
        }
    }
    u->Fill = 0; u->Ready = 1; u->Read = 2;
    u->FillLen = 0; u->FidValid = 0; u->FillErr = 0; u->FillOver = 0; u->FillStill = 0;
    u->BulkSkip = 0; u->BulkFailed = 0;
    u->BulkPayload = payload; u->PayloadLeft = 0; u->PendingEof = 0; u->DeferEof = 0;
    u->LossOpen = FALSE;
    u->AfterEof = FALSE;
    u->ReadyLen = 0;
    u->ReadSeq = u->Seq;
    /* the largest transfer the layer below takes, where it says (in place of the controller's) */
    if (RdcuClDevQuery(u->Dev, RDCUCL_Q_MAX_TRANSFER, &maxXfer) != RDCUCL_OK) maxXfer = 0;
    /* endpoint: smallest isochronous setting that carries the payload, else bulk */
    if (u->NAlts) {
        ULONG largest = 0;
        for (i = 0; i < (ULONG)u->NAlts; i++) {
            if (u->Alts[i].Bytes >= payload && u->Alts[i].Bytes < best) { best = u->Alts[i].Bytes; a = (int)i; }
            if (u->Alts[i].Bytes > largest) largest = u->Alts[i].Bytes;
        }
        if (a < 0) {
            for (i = 0; i < (ULONG)u->NAlts; i++) if (u->Alts[i].Bytes == largest) a = (int)i;
            RdcuClUtLog(RDCUCL_UT_INFO, "video %04x:%04x: payload %u larger than any setting, using %u\n", u->Vid, u->Pid,
                        payload, largest);
        }
    }
    if (a >= 0) {
        ULONG npkt = (u->Speed == RDCUCL_SPEED_FULL || u->Speed == RDCUCL_SPEED_LOW) ? NPKT_FS : NPKT_HS;
        ULONG maxPackets = RDCUVD_PKT_MAX;
        epInterval = u->Alts[a].Ep[6];
        serviceUs = ServiceUs(u->Speed, epInterval);
        if (maxXfer && maxXfer / u->Alts[a].Bytes < maxPackets) maxPackets = maxXfer / u->Alts[a].Bytes;
        /* fewer packets where the layer below's largest transfer would not hold them (question 833) */
        if (maxXfer && npkt * u->Alts[a].Bytes > maxXfer) npkt = maxXfer / u->Alts[a].Bytes ? maxXfer / u->Alts[a].Bytes : 1;
        caps.Transfers = IsoTransfers(u->HostCfg.QueueMs, u->HostCfg.XferMax, serviceUs, maxPackets, &npkt);
        caps.MaxLength = npkt * u->Alts[a].Bytes;
        caps.MaxPackets = npkt;
        caps.Interval = 0;
        tok = RdcuClLock(u->Host);
        gen = u->ResetGen;
        u->Opening = TRUE;
        RdcuClUnlock(u->Host, tok);
        r = RdcuClIfSelect(u->Dev, u->VsIf, u->Alts[a].Alt);
        if (r == USB_OK) r = RdcuClPipeOpen(u->Dev, u->Alts[a].Ep, &caps, &u->Pipe);
        tok = RdcuClLock(u->Host);
        u->Opening = FALSE;
        if (u->ResetGen != gen) u->PipeLost = TRUE; /* a reset began meanwhile: the pipe's state unknown */
        RdcuClUnlock(u->Host, tok);
        if (r != USB_OK) {
            u->Pipe = NULL;
            if (HasHostSettings(u)) SelectZero(u);
            else RdcuClIfSelect(u->Dev, u->VsIf, 0);
            FreeBuffers(u);
            return r;
        }
        RdcuClUtLog(RDCUCL_UT_INFO, "video %04x:%04x: %ux%u %c%c%c%c every %u.%04u ms, setting %u (%u bytes), payload %u, frame %u\n",
               u->Vid, u->Pid, u->Width, u->Height, (char)u->FourCC, (char)(u->FourCC >> 8), (char)(u->FourCC >> 16),
               (char)(u->FourCC >> 24), interval / 10000, interval % 10000, u->Alts[a].Alt, u->Alts[a].Bytes, payload,
               maxFrame);
    } else if (u->BulkEp != NULL) {
        ULONG size = payload && payload <= 0x40000 ? payload : BULK_XFER;
        epInterval = u->BulkEp[6];
        if (maxXfer && size > maxXfer) {
            /* a payload larger than the layer below's transfers: it then spans
               several transfers, each ending on a whole number of packets */
            size = maxXfer;
        }
        caps.Transfers = NXFER;
        caps.MaxLength = size;
        caps.MaxPackets = 0;
        caps.Interval = 0;
        tok = RdcuClLock(u->Host);
        gen = u->ResetGen;
        u->Opening = TRUE;
        RdcuClUnlock(u->Host, tok);
        r = RdcuClPipeOpen(u->Dev, u->BulkEp, &caps, &u->Pipe);
        tok = RdcuClLock(u->Host);
        u->Opening = FALSE;
        if (u->ResetGen != gen) u->PipeLost = TRUE;
        RdcuClUnlock(u->Host, tok);
        if (r != USB_OK) {
            u->Pipe = NULL;
            FreeBuffers(u);
            return r;
        }
        RdcuClUtLog(RDCUCL_UT_INFO, "video %04x:%04x: %ux%u bulk stream, payload %u, frame %u\n", u->Vid, u->Pid, u->Width,
                    u->Height, payload, maxFrame);
    } else {
        FreeBuffers(u);
        return USB_ERR_PARAM;
    }
    pkt = NULL;
    if (caps.Transfers <= NXFER && caps.MaxPackets <= NPKT_HS) {
        u->X = u->DefaultX;
        UsbMemSet(u->DefaultX, 0, sizeof(u->DefaultX));
    } else {
        /* The packet arrays follow the descriptors so a kept transfer retains both. */
        u->X = (UVC_XFER *)RdcuClMemAlloc(caps.Transfers *
                 ((ULONG)sizeof(*u->X) + caps.MaxPackets * (ULONG)sizeof(*pkt)));
        if (u->X == NULL) {
            StopNow(u, TRUE, FALSE);
            return USB_ERR_NOMEM;
        }
        pkt = (RDCUCL_ISO_PACKET *)(u->X + caps.Transfers);
    }
    for (i = 0; i < caps.Transfers; i++) {
        UVC_XFER *x = &u->X[i];
        x->Buf = (UCHAR *)RdcuClMemAlloc(caps.MaxLength);
        if (x->Buf == NULL) break;
        x->U = u;
        x->Size = caps.MaxLength;
        x->NPkt = caps.MaxPackets;
        if (caps.MaxPackets) {
            if (pkt != NULL) {
                x->Pkt = pkt;
                pkt += caps.MaxPackets;
            } else {
                x->Pkt = u->DefaultPkt[i];
            }
        }
        u->Transfers++;
    }
    if (u->Transfers == 0) {
        StopNow(u, TRUE, FALSE);
        return USB_ERR_NOMEM;
    }
    if (u->HostCfg.Plan != NULL) {
        ULONG packets = u->Transfers * caps.MaxPackets;
        plan.FourCC = u->FourCC;
        plan.Width = u->Width;
        plan.Height = u->Height;
        plan.Interval = interval;
        plan.FrameBytes = maxFrame;
        plan.FrameAlloc = u->FrameAlloc;
        plan.Frames = 3;
        plan.Payload = payload;
        plan.Iso = (a >= 0);
        plan.Alternate = a >= 0 ? u->Alts[a].Alt : 0;
        plan.EpInterval = epInterval;
        plan.PacketBytes = a >= 0 ? u->Alts[a].Bytes : 0;
        plan.Packets = caps.MaxPackets;
        plan.Transfers = u->Transfers;
        plan.TransferBytes = caps.MaxLength;
        /* A very long service interval can exceed the plan's ULONG field. */
        plan.QueuedUs = packets && serviceUs > 0xFFFFFFFFUL / packets ?
                        0xFFFFFFFFUL : packets * serviceUs;
        plan.Speed = u->Speed;
        tok = RdcuClLock(u->Host);
        plan.Pipe = u->PipeLost || u->ResetGen != gen ? NULL : u->Pipe;
        /* ResetBegin waits for submissions before the reset can close the pipe. */
        if (plan.Pipe != NULL) u->Submitting++;
        RdcuClUnlock(u->Host, tok);
        if (plan.Pipe == NULL) r = RDCUCL_E_BUSY;
        else {
            r = u->HostCfg.Plan(u->HostCfg.Context, &plan);
            if (PlanRefused != NULL) *PlanRefused = (BOOLEAN)(r != USB_OK);
            tok = RdcuClLock(u->Host);
            u->Submitting--;
            if (r == USB_OK && (u->PipeLost || u->ResetGen != gen)) r = RDCUCL_E_BUSY;
            RdcuClUnlock(u->Host, tok);
        }
        if (r != USB_OK) {
            if (Give) {
                StopNow(u, TRUE, FALSE);
                return r;
            }
            /* The reset gate refuses pipe close until ResetEnd. */
            tok = RdcuClLock(u->Host);
            u->Want = FALSE;
            RdcuClUnlock(u->Host, tok);
            return USB_OK;
        }
    }
    tok = RdcuClLock(u->Host);
    u->BulkLost = FALSE;
    u->BulkUnsure = (BOOLEAN)(u->HostCfg.Pieces && a < 0 && u->BulkRan);
    if (!u->BulkUnsure || In != &u->Request) u->BulkFailureCounted = FALSE;
    u->FidLost = u->BulkUnsure;
    u->FidErrorCounted = u->BulkUnsure;
    u->IsoHeld = 0;
    u->IsoGiven = FALSE;
    u->IsoFrameKnown = FALSE;
    u->IsoSpanFrames = u->HostCfg.Pieces && a >= 0 ? (u->X[0].NPkt * serviceUs + 999) / 1000 : 0;
    u->HuntHeld = FALSE;
    u->HuntLeft = 0;
    RdcuClUnlock(u->Host, tok);
    u->Running = TRUE;
    u->Stopping = FALSE;
    u->Pub.Streaming = 1;
    for (i = 0; Give && i < u->Transfers; i++) {
        r = Submit(&u->X[i]);
        if (r != USB_OK) { StopNow(u, TRUE, FALSE); return r; }
    }
    u->Request = *In;
    Out->Result = 0;
    Out->FourCC = u->FourCC;
    Out->Width = u->Width;
    Out->Height = u->Height;
    Out->MaxFrameSize = maxFrame;
    Out->Interval = interval;
    return USB_OK;
}

/* The automatic control of a manual one, or 0: a set of the manual control while its automatic
   control is 1 stalls with wrong state (UVC 1.5, 4.2.2.3.4, .8, .13 and .15). */
static ULONG AutoOf(ULONG Sel)
{
    switch (Sel) {
    case WINUSB_VCTL_CONTRAST: return WINUSB_VCTL_CONTRAST_AUTO;
    case WINUSB_VCTL_HUE:      return WINUSB_VCTL_HUE_AUTO;
    case WINUSB_VCTL_WB_TEMP:  return WINUSB_VCTL_WB_TEMP_AUTO;
    case WINUSB_VCTL_WB_COMP:  return WINUSB_VCTL_WB_COMP_AUTO;
    default:                   return 0;
    }
}

static int IsAuto(ULONG Sel)
{
    return Sel == WINUSB_VCTL_CONTRAST_AUTO || Sel == WINUSB_VCTL_HUE_AUTO || Sel == WINUSB_VCTL_WB_TEMP_AUTO ||
           Sel == WINUSB_VCTL_WB_COMP_AUTO;
}

/* A control's bytes on the wire (UVC 1.5, 4.2.2.3): one for power line frequency and the automatic
   controls, four for white balance component (blue, then red), two for the others. */
static USHORT CtlLen(ULONG Sel)
{
    if (Sel == WINUSB_VCTL_POWERLINE || IsAuto(Sel)) return 1;
    return (USHORT)(Sel == WINUSB_VCTL_WB_COMP ? 4 : 2);
}

/* SET_CUR of a control, kept for a reset once the camera took it. */
static int CtlSet(UVC_DEV *u, ULONG Sel, LONG Value)
{
    UCHAR b[4];
    ULONG got = 0;
    int r;
    b[0] = (UCHAR)Value; b[1] = (UCHAR)(Value >> 8); b[2] = (UCHAR)(Value >> 16); b[3] = (UCHAR)(Value >> 24);
    r = VdControl(u, USB_RT_OUT | USB_RT_CLASS | USB_RT_INTERFACE, SET_CUR, (USHORT)(Sel << 8),
                  (USHORT)((u->PuId << 8) | u->VcIf), CtlLen(Sel), b, 500, &got);
    if (r != USB_OK) return r;
    u->ControlSet |= 1UL << Sel;
    u->ControlValue[Sel] = Value;
    return USB_OK;
}

/* One GET of a control: each GET must answer its whole value: a refused or short GET leaves the
   field clear, and a cleared field must not be read back as the camera's. Two bytes are read
   unsigned, signed in ControlNow where the specification makes the control signed; four are blue in bits 0-15 and red in 16-31. */
static int CtlGet(UVC_DEV *u, ULONG Sel, UCHAR Req, USHORT Len, LONG *Dst)
{
    UCHAR b[4];
    ULONG got = 0;
    int r;
    b[0] = b[1] = b[2] = b[3] = 0;
    r = VdControl(u, USB_RT_IN | USB_RT_CLASS | USB_RT_INTERFACE, Req, (USHORT)(Sel << 8),
                  (USHORT)((u->PuId << 8) | u->VcIf), Len, b, 500, &got);
    if (r != USB_OK) return r;
    if (got != Len) return USB_ERR_IO;
    if (Len == 1) *Dst = b[0];
    else if (Len == 4) *Dst = (LONG)((ULONG)b[0] | ((ULONG)b[1] << 8) | ((ULONG)b[2] << 16) | ((ULONG)b[3] << 24));
    else *Dst = (LONG)(b[0] | (b[1] << 8));
    return USB_OK;
}

static int ControlNow(UVC_DEV *u, WINUSB_VID_CONTROL *c)
{
    ULONG s = c->Selector, a;
    USHORT len;
    LONG on, info;
    int r;
    if (s >= 32 || !u->PuId || !(u->Pub.Controls & (1UL << s))) return USB_ERR_PARAM;
    len = CtlLen(s);
    if (c->Set) {
        /* a manual value while the camera adjusts it itself: its automatic control turned off
           first, which a camera of UVC 1.5 would refuse the value for and one of 1.1 ignore it
           for otherwise (1.5, 4.2.2.3.4, .8, .13, .15; 1.1, 4.2.2.3.7, .12, .14; question 1063) */
        a = AutoOf(s);
        if (a != 0 && (u->Pub.Controls & (1UL << a))) {
            r = CtlGet(u, a, GET_CUR, 1, &on);
            if (r != USB_OK) return r;
            if (on != 0) {
                r = CtlSet(u, a, 0);
                if (r != USB_OK) return r;
            }
        }
        r = CtlSet(u, s, c->Value);
        if (r != USB_OK) return r;
        if (a != 0 && (u->Pub.Controls & (1UL << a))) {
            /* manual mode kept for a reset with the value, even where no set of the automatic
               control was needed: a reset may give the camera its automatic mode again
               (question 1066) */
            u->ControlSet |= 1UL << a;
            u->ControlValue[a] = 0;
        }
    }
    r = CtlGet(u, s, GET_CUR, len, &c->Value);
    if (r != USB_OK) return r;
    if (IsAuto(s)) {
        /* SET_CUR, GET_CUR, GET_INFO and GET_DEF alone are mandatory; the value is 0 or 1
           (UVC 1.5, Tables 4-33, 4-37, 4-42 and 4-44; question 1064) */
        c->Min = 0; c->Max = 1; c->Res = 1;
    } else if (s == WINUSB_VCTL_POWERLINE) {
        /* GET_MIN and GET_MAX are not mandatory (Table 4-35): the camera's where it answers both
           whole with 0 <= min <= max <= the version's last value, 2 before UVC 1.5 (1.1 Table
           4-31) and 3 (auto) from it, else 0 to that value (question 1064) */
        LONG lo = 0, hi = 0, top = u->Bcd >= 0x0150 ? 3 : 2;
        if (CtlGet(u, s, GET_MIN, 1, &lo) != USB_OK || CtlGet(u, s, GET_MAX, 1, &hi) != USB_OK || lo > hi || hi > top) {
            lo = 0;
            hi = top;
        }
        c->Min = lo; c->Max = hi; c->Res = 1;
    } else {
        r = CtlGet(u, s, GET_MIN, len, &c->Min);
        if (r != USB_OK) return r;
        r = CtlGet(u, s, GET_MAX, len, &c->Max);
        if (r != USB_OK) return r;
    }
    r = CtlGet(u, s, GET_DEF, len, &c->Def);
    if (r != USB_OK) return r;
    if (!IsAuto(s) && s != WINUSB_VCTL_POWERLINE) {
        r = CtlGet(u, s, GET_RES, len, &c->Res);
        if (r != USB_OK) return r;
    }
    /* what the camera says of the control (UVC 1.5, 4.1.2, Table 4-3): a refusal leaves the call
       done, as before GET_INFO was asked (question 1065) */
    c->Info = CtlGet(u, s, GET_INFO, 1, &info) == USB_OK ? ((ULONG)info & 0xFFUL) | WINUSB_VCTL_INFO_READ : 0;
    /* the signed controls (UVC 1.5, 4.2.2.3): brightness and hue are signed
       16-bit for CUR, MIN, MAX and DEF; every other control, and every RES,
       is unsigned (question 1117) */
    if (s == WINUSB_VCTL_BRIGHTNESS || s == WINUSB_VCTL_HUE) {
        c->Value = (LONG)(SHORT)(c->Value & 0xFFFF);
        c->Min   = (LONG)(SHORT)(c->Min & 0xFFFF);
        c->Max   = (LONG)(SHORT)(c->Max & 0xFFFF);
        c->Def   = (LONG)(SHORT)(c->Def & 0xFFFF);
    }
    return USB_OK;
}

/* ------------------------------------------------------------------ */
/* the upward calls: a work thread of the host's makes them one at a   */
/* time, never beside Attach or Detach; a device reset's entries may   */
/* run beside them, or above one parked: the stream's state is held by */
/* one of them at a time (Owned), and a reset that finds it held by a  */
/* call leaves the stream to it (questions 832 and 835)                */
/* ------------------------------------------------------------------ */
#define ENTERED_STOP_IN_RESET   1L

static RDCUCL_STATUS Enter(UVC_DEV *u, BOOLEAN Stop)
{
    RDCUCL_TOKEN tok = RdcuClLock(u->Host);
    RDCUCL_STATUS r = USB_OK;
    if (u->Gone) r = RDCUCL_E_GONE;
    else if (u->Resetting) {
        r = RDCUCL_E_BUSY;
        if (Stop) { u->Want = FALSE; r = ENTERED_STOP_IN_RESET; }
    } else if (u->Owned) r = RDCUCL_E_BUSY;
    else u->Owned = TRUE;
    RdcuClUnlock(u->Host, tok);
    return r;
}

/* The controls set since the attach, set again after a reset (question 1066): the automatic
   controls first, since a set of a related control while its automatic control is on stalls
   (UVC 1.5, 4.2.2.3.4, .8, .13 and .15), then the others, a control left out while its
   automatic control was last set on, the camera holding it; SET_CUR alone. Stop: the first
   refusal ends it and is answered; otherwise each is tried and USB_OK answered. */
static int RestoreControls(UVC_DEV *u, BOOLEAN Stop)
{
    ULONG k, a;
    int pass, r;
    for (pass = 0; pass < 2; pass++) {
        for (k = 0; k < 32; k++) {
            if (!(u->ControlSet & (1UL << k)) || (IsAuto(k) ? pass != 0 : pass != 1)) continue;
            a = AutoOf(k);
            if (a != 0 && (u->ControlSet & (1UL << a)) && u->ControlValue[a] != 0) continue;
            r = CtlSet(u, k, u->ControlValue[k]);
            if (r != USB_OK && Stop) return r;
        }
    }
    return USB_OK;
}

/* After a reset that found a call holding the stream: the controls set again, a pipe it
   closed ended, and the stream started again if it is still wanted (question 835). Work runs it
   once the call has left, or ResetEnd when the call left during the reset. */
static void Recover(UVC_DEV *u)
{
    WINUSB_VID_STATUS st;
    RDCUCL_TOKEN tok;
    BOOLEAN want, planRefused = FALSE, gated;
    int r;
    RestoreControls(u, FALSE);
    StopNow(u, TRUE, FALSE);
    tok = RdcuClLock(u->Host);
    want = (BOOLEAN)(u->Want && !u->Kept);
    RdcuClUnlock(u->Host, tok);
    if (!want) return;
    r = StartNow(u, &u->Request, &st, TRUE, &planRefused);
    if (r == USB_OK) return;
    gated = (BOOLEAN)(r == RDCUCL_E_BUSY || r == RDCUCL_E_REFUSED);
    tok = RdcuClLock(u->Host);
    if (planRefused) {
        u->Want = FALSE;
    } else if (u->RestoreOwed) {
        /* An overlapping reset can interrupt any step of the restart. */
    } else if (gated && HasHostSettings(u) && u->Want && !u->Kept) {
        u->RetryStart = TRUE;
        u->RetryStartAt = RdcuClClockMs() + RETRY_MS;
    } else {
        u->Want = FALSE;
    }
    RdcuClUnlock(u->Host, tok);
}

/* Called under the lock, while the stream is unowned or by its owner. */
static BOOLEAN RecoveryOwed(UVC_DEV *u)
{
    return (BOOLEAN)(u->RestoreOwed || (u->Want && !u->Kept &&
                     (u->RetryStart || (u->Running && u->BulkLost))));
}

static BOOLEAN AltRetryOwed(UVC_DEV *u)
{
    return (BOOLEAN)(u->AltRetryArmed && !u->Gone && !u->Want && !u->Running &&
                     u->Pipe == NULL && !u->Kept && u->ResetsEnded == u->ResetGen);
}

/* The call lets the stream's state go. Work may wait where the call may not. */
static void Leave(UVC_DEV *u)
{
    RDCUCL_TOKEN tok = RdcuClLock(u->Host);
    BOOLEAN owed = (BOOLEAN)((!u->Resetting && !u->Gone && RecoveryOwed(u)) || AltRetryOwed(u));
    u->Owned = FALSE;
    if (owed) RdcuClWakeWork(u->Host);
    RdcuClUnlock(u->Host, tok);
}

static ULONG VdWork(RDCUCL_INST *u, ULONG *NotBefore)
{
    RDCUCL_TOKEN tok;
    BOOLEAN go, retry = FALSE, recover, alt, bulk;
    ULONG k;
    tok = RdcuClLock(u->Host);
    recover = (BOOLEAN)(!u->Resetting && !u->Gone && !u->Owned && RecoveryOwed(u));
    bulk = (BOOLEAN)(recover && u->BulkLost);
    if (bulk && !u->RestoreOwed && u->BulkRetryArmed &&
        (LONG)(RdcuClClockMs() - u->BulkRetryAt) < 0) {
        *NotBefore = u->BulkRetryAt;
        RdcuClUnlock(u->Host, tok);
        return RDCUCL_WORK_PASS_DONE;
    }
    if (recover && !u->RestoreOwed && u->RetryStart &&
        (LONG)(RdcuClClockMs() - u->RetryStartAt) < 0) {
        *NotBefore = u->RetryStartAt;
        RdcuClUnlock(u->Host, tok);
        return RDCUCL_WORK_PASS_DONE;
    }
    if (recover) {
        u->Owned = TRUE;
        u->RestoreOwed = FALSE;
        u->RetryStart = FALSE;
    }
    RdcuClUnlock(u->Host, tok);
    if (recover) {
        Recover(u);
        tok = RdcuClLock(u->Host);
        if (bulk && u->Running && u->BulkUnsure) {
            u->BulkRetryAt = RdcuClClockMs() + RETRY_MS;
            u->BulkRetryArmed = TRUE;
        }
        retry = (BOOLEAN)(u->RetryStart && !u->RestoreOwed);
        if (retry) *NotBefore = u->RetryStartAt;
        RdcuClUnlock(u->Host, tok);
        Leave(u);
        if (retry) return RDCUCL_WORK_PASS_DONE;
    }
    tok = RdcuClLock(u->Host);
    alt = (BOOLEAN)(!u->Owned && AltRetryOwed(u));
    if (alt) {
        if ((LONG)(RdcuClClockMs() - u->AltRetryAt) < 0) {
            *NotBefore = u->AltRetryAt;
            RdcuClUnlock(u->Host, tok);
            return RDCUCL_WORK_PASS_DONE;
        }
        u->Owned = TRUE;
    }
    go = (BOOLEAN)(!u->Resetting && !u->Gone && u->Retry && u->Running && !u->Stopping && !u->Kept && !u->PipeLost && !u->BulkLost);
    if (go) {
        u->Retry = 0;
        u->Submitting++;                           /* StopNow must wait for the table scan too. */
    }
    RdcuClUnlock(u->Host, tok);
    if (alt) {
        SelectZero(u);
        tok = RdcuClLock(u->Host);
        retry = AltRetryOwed(u);
        if (retry) *NotBefore = u->AltRetryAt;
        if (!u->Resetting && !u->Gone && u->RestoreOwed) RdcuClWakeWork(u->Host);
        u->Owned = FALSE;
        RdcuClUnlock(u->Host, tok);
        return retry ? RDCUCL_WORK_PASS_DONE : RDCUCL_WORK_IDLE;
    }
    if (go) {
        for (k = 0; k < u->Transfers; k++) {
            if (u->X[k].Buf != NULL && !u->X[k].Busy && Submit(&u->X[k]) != USB_OK) retry = TRUE;
        }
        tok = RdcuClLock(u->Host);
        if (retry) u->Retry = 1;
        u->Submitting--;
        RdcuClUnlock(u->Host, tok);
    }
    if (!retry) return RDCUCL_WORK_IDLE;
    *NotBefore = RdcuClClockMs() + RETRY_MS;
    return RDCUCL_WORK_PASS_DONE;
}

RDCUCL_STATUS RdcuVdSetHost(RDCUCL_INST *u, const RDCUVD_HOSTCFG *cfg)
{
    RDCUCL_STATUS r = Enter(u, FALSE);
    RDCUCL_TOKEN tok;
    if (r != USB_OK) return r;
    tok = RdcuClLock(u->Host);
    if (u->Running || u->Pipe != NULL || u->Kept || u->Resetting ||
        (u->Want && (u->RetryStart || u->RestoreOwed))) r = RDCUCL_E_BUSY;
    else if (cfg != NULL) u->HostCfg = *cfg;
    else UsbMemSet(&u->HostCfg, 0, sizeof(u->HostCfg));
    RdcuClUnlock(u->Host, tok);
    Leave(u);
    return r;
}

RDCUCL_STATUS RdcuVdStart(RDCUCL_INST *u, const WINUSB_VID_START *In, WINUSB_VID_STATUS *Out)
{
    RDCUCL_STATUS r = Enter(u, FALSE);
    RDCUCL_TOKEN tok;
    if (r != USB_OK) return r;
    tok = RdcuClLock(u->Host);
    u->RetryStart = FALSE;
    u->BulkRetryArmed = FALSE;
    RdcuClUnlock(u->Host, tok);
    r = StartNow(u, In, Out, TRUE, NULL);           /* a kept transfer answered there */
    tok = RdcuClLock(u->Host);
    u->Want = (BOOLEAN)(r == USB_OK);
    RdcuClUnlock(u->Host, tok);
    Leave(u);
    return r;
}

RDCUCL_STATUS RdcuVdStop(RDCUCL_INST *u)
{
    RDCUCL_STATUS r;
    RDCUCL_TOKEN tok;
    for (;;) {
        r = Enter(u, TRUE);
        if (r != ENTERED_STOP_IN_RESET) break;
        /* A reset runs, or a failed one left Resetting set: Want is cleared, so
           neither a reset's restore nor a recovery starts the stream again. Once
           every reset begun has ended, however many begin and end meanwhile, the
           stop takes the stream and stops it itself; should Work's recovery or
           another holder have the stream then (a reset's end that leaves it to
           its holder is no stop), the stop answers RDCUCL_E_BUSY and is asked
           again. So it never answers done while a reset or a recovery may still
           run the camera. */
        tok = RdcuClLock(u->Host);
        if (u->ResetsEnded == u->ResetGen) {
            if (u->Owned) r = RDCUCL_E_BUSY;
            else { u->Owned = TRUE; r = USB_OK; }
        }
        RdcuClUnlock(u->Host, tok);
        if (r != ENTERED_STOP_IN_RESET) break;
        RdcuClStall(1000);
    }
    if (r != USB_OK) return r;
    tok = RdcuClLock(u->Host);
    u->Want = FALSE;
    u->RetryStart = FALSE;
    RdcuClUnlock(u->Host, tok);
    StopNow(u, TRUE, FALSE);
    /* a reset begun after the stop took the stream refuses the close at its
       gate, and StopNow leaves the pipe standing: no stop, so RDCUCL_E_BUSY,
       to be asked again, the camera no longer wanted and its next stop closing
       the pipe once the gate is open */
    tok = RdcuClLock(u->Host);
    r = u->Pipe != NULL ? RDCUCL_E_BUSY : u->AltLast;
    RdcuClUnlock(u->Host, tok);
    Leave(u);
    return r;
}

RDCUCL_STATUS RdcuVdControl(RDCUCL_INST *u, WINUSB_VID_CONTROL *Ctl)
{
    RDCUCL_STATUS r = Enter(u, FALSE);
    if (r != USB_OK) return r;
    r = ControlNow(u, Ctl);
    Leave(u);
    return r;
}

static LONG GetFrame(UVC_DEV *u, const WINUSB_VID_GET *Get, UCHAR *Out, ULONG Size)
{
    WINUSB_VID_FRAME_HDR *h = (WINUSB_VID_FRAME_HDR *)Out;
    ULONG len;
    RDCUCL_TOKEN tok;
    int t;
    if (!u->Running || u->Stopping) return USB_ERR_PARAM;
    tok = RdcuClLock(u->Host);
    if (u->ReadySeq > Get->LastSequence && u->ReadyLen) {
        t = u->Read;
        u->Read = u->Ready;
        u->Ready = t;
        h->Sequence = u->ReadySeq;
        h->Bytes = u->ReadyLen;
        h->Flags = u->ReadyFlags;
        h->TimeMs = u->ReadyTime;
        u->ReadyLen = 0;
        RdcuClUnlock(u->Host, tok);
    } else {
        RdcuClUnlock(u->Host, tok);
        return 0;                                               /* none yet: the host waits */
    }
    h->FourCC = u->FourCC;
    h->Width = u->Width;
    h->Height = u->Height;
    len = h->Bytes;
    if (len > Size - sizeof(*h)) {
        len = Size - sizeof(*h);
        h->Flags |= 2;                                          /* truncated */
    }
    if (u->Frame[u->Read] == NULL) return RDCUCL_E_GONE;
    UsbMemCpy(Out + sizeof(*h), u->Frame[u->Read], len);
    h->Bytes = len;
    return (LONG)(sizeof(*h) + len);
}

/* newest frame after LastSequence; returns the bytes written to Out including the header, 0
   when there is none yet, < 0 on error */
LONG RdcuVdGetFrame(RDCUCL_INST *u, const WINUSB_VID_GET *Get, UCHAR *Out, ULONG Size)
{
    LONG r;
    if (Size < sizeof(WINUSB_VID_FRAME_HDR)) return USB_ERR_PARAM;
    r = Enter(u, FALSE);
    if (r != USB_OK) return r;
    r = GetFrame(u, Get, Out, Size);
    Leave(u);
    return r;
}

static LONG ReadFrame(UVC_DEV *u, ULONG Offset, UCHAR *Out, ULONG Size, WINUSB_VID_FRAME_HDR *Hdr)
{
    ULONG len;
    RDCUCL_TOKEN tok = RdcuClLock(u->Host);
    if (u->Want && (u->RetryStart || u->RestoreOwed)) {
        RdcuClUnlock(u->Host, tok);
        return RDCUCL_E_BUSY;
    }
    if (!u->Running || u->Stopping) {
        RdcuClUnlock(u->Host, tok);
        return USB_ERR_PARAM;
    }
    if (Offset == 0) {
        int t;
        u->ReadLen = 0;
        if (u->ReadyLen == 0) {
            RdcuClUnlock(u->Host, tok);
            return RDCUCL_E_BUSY;
        }
        /* The reader owns the third buffer while completions use the other two. */
        t = u->Read;
        u->Read = u->Ready;
        u->Ready = t;
        u->ReadSeq = u->ReadySeq;
        u->ReadLen = u->ReadyLen;
        u->ReadyLen = 0;
        Hdr->Sequence = u->ReadSeq;
        Hdr->Bytes = u->ReadLen;
        Hdr->Flags = u->ReadyFlags;
        Hdr->TimeMs = u->ReadyTime;
        Hdr->FourCC = u->FourCC;
        Hdr->Width = u->Width;
        Hdr->Height = u->Height;
    }
    RdcuClUnlock(u->Host, tok);
    if (u->ReadLen == 0) return RDCUCL_E_BUSY;
    if (Offset > u->ReadLen) return 0;
    len = u->ReadLen - Offset;
    if (len > Size) len = Size;
    if (len) UsbMemCpy(Out, u->Frame[u->Read] + Offset, len);
    if (len == u->ReadLen - Offset) u->ReadLen = 0;
    return (LONG)len;
}

#ifdef RDCUVD_HOST_TEST
void RdcuVdTestSequence(RDCUCL_INST *u, ULONG Seed)
{
    u->Seq = Seed;
}

ULONG RdcuVdTestErrors(RDCUCL_INST *u)
{
    return u->Errors;
}

ULONG RdcuVdTestFlags(RDCUCL_INST *u)
{
    return (u->PendingEof ? 1UL : 0) | (u->FidValid ? 2UL : 0) |
           (u->LossOpen ? 4UL : 0) | (u->RetryStart ? 8UL : 0) |
           (u->BulkRetryArmed ? 16UL : 0) | (u->AltLast != USB_OK ? 32UL : 0);
}
#endif

LONG RdcuVdReadFrame(RDCUCL_INST *u, ULONG Offset, UCHAR *Out, ULONG Size, WINUSB_VID_FRAME_HDR *Hdr)
{
    LONG r;
    if ((Offset == 0 && Hdr == NULL) || (Out == NULL && Size != 0)) return RDCUCL_E_PARAM;
    r = Enter(u, FALSE);
    if (r != USB_OK) return r;
    r = ReadFrame(u, Offset, Out, Size, Hdr);
    Leave(u);
    return r;
}

/* A device reset (rdcuclle.h, RdcuClDevReset): retain the camera's controls and stream. When no
   call holds the stream, the reset holds it from ResetBegin to ResetEnd: it stops the stream,
   restores it and lets Work give its transfers. When a call holds it (beside the reset, or
   parked beneath it), the reset waits for no call: its pipe is marked, no submit is made from
   then, and once the call has left Work (or ResetEnd, when the call left during the reset) sets
   the controls again and starts the stream again (question 835). The last use of the instance
   in ResetEnd is inside its final hold of the lock, so that a detach waiting for it frees
   nothing in use. */
static void VdResetBegin(RDCUCL_INST *u)
{
    RDCUCL_TOKEN tok;
    BOOLEAN own;
    tok = RdcuClLock(u->Host);
    u->Resetting = TRUE;
    u->ResetGen++;
    u->BulkRan = FALSE;
    u->RetryStart = FALSE;
    u->BulkRetryArmed = FALSE;
    if (!u->Owned && !u->PipeLost) { u->Owned = TRUE; u->ResetOwns = TRUE; }   /* a pipe an earlier reset marked: left to ResetEnd */
    own = u->ResetOwns;
    if (!own) {
        u->RestoreOwed = TRUE;
        if (u->Pipe != NULL || u->Opening) u->PipeLost = TRUE;  /* no submit from here */
    }
    RdcuClUnlock(u->Host, tok);
    if (own) {
        StopNow(u, FALSE, FALSE);
        return;
    }
    for (;;) {                                      /* a submit already being made ends first: it never waits */
        ULONG busy;
        tok = RdcuClLock(u->Host);
        busy = u->Submitting;
        RdcuClUnlock(u->Host, tok);
        if (!busy) break;
        RdcuClStall(10);
    }
}

static RDCUCL_STATUS VdResetRestore(RDCUCL_INST *u)
{
    int r;
    WINUSB_VID_STATUS status;
    RDCUCL_TOKEN tok;
    BOOLEAN want;
    if (!u->ResetOwns) return USB_OK;               /* a call holds the stream: it is the call's */
    if (u->Gone || !u->Resetting) return RDCUCL_E_GONE;
    if (u->Kept) return RDCUCL_E_KEPT;              /* an instance with a kept transfer opens nothing */
    r = RestoreControls(u, TRUE);
    if (r != USB_OK) return r;
    tok = RdcuClLock(u->Host);
    want = u->Want;
    RdcuClUnlock(u->Host, tok);
    if (want) {
        r = StartNow(u, &u->Request, &status, FALSE, NULL);
        if (r != USB_OK) return r;
    }
    return USB_OK;
}

static void VdResetEnd(RDCUCL_INST *u, RDCUCL_STATUS Result)
{
    RDCUCL_TOKEN tok = RdcuClLock(u->Host);
    BOOLEAN took;
    u->ResetsDrained++;                             /* its drain has ended: a lost pipe may be ended now */
    if (u->Owned && !u->ResetOwns) {                /* the call that holds the stream leaves it to Work */
        if (Result == USB_OK) u->Resetting = FALSE;
        RdcuClWakeWork(u->Host);
        u->ResetsEnded++;
        RdcuClUnlock(u->Host, tok);
        return;
    }
    took = (BOOLEAN)!u->ResetOwns;                  /* the call left during the reset */
    u->Owned = TRUE;
    if (took) u->RestoreOwed = FALSE;
    u->ResetOwns = TRUE;
    RdcuClUnlock(u->Host, tok);
    if (Result != USB_OK) {
        StopNow(u, TRUE, FALSE);                    /* Resetting stays set, as WINUSB 1.4-pre's */
        tok = RdcuClLock(u->Host);
    } else {
        if (took) Recover(u);
        for (;;) {                                  /* end a stream stopped or refused during restore */
            tok = RdcuClLock(u->Host);
            if (!u->Want && (u->Running || u->Pipe != NULL)) {
                RdcuClUnlock(u->Host, tok);
                StopNow(u, TRUE, FALSE);
                continue;
            }
            u->Resetting = FALSE;
            u->Retry = u->Running;                  /* Work gives the transfers */
            break;
        }
    }
    u->Owned = FALSE;
    u->ResetOwns = FALSE;
    RdcuClWakeWork(u->Host);
    u->ResetsEnded++;                               /* the last use of the instance */
    RdcuClUnlock(u->Host, tok);
}

/* the class table (rdcuclen.h): UVC control interfaces, which claim their streaming interfaces
   among those the host gives. WINUSB's table also matched no camera on Windows 2000 / XP with
   WindowsCamera = 1, the cameras then going to Windows' usbvideo.sys, and read DisableVideo: a
   host that wants neither does not attach (questions 800 and 836); no setting of the core's */
static const RDCUCL_MATCH VdMatch[1] = {
    { RDCUCL_MATCH_CLASS | RDCUCL_MATCH_SUBCLASS, CC_VIDEO, SC_VIDEOCONTROL, 0, 0, 0, 0 }
};

const RDCUCL_CLASS RdcuVdClass = {
    RDCUCL_CONTRACT_VERSION, "video", VdMatch, 1, NULL, 0,
    VdAttach, VdDetach, VdWork, NULL, VdResetBegin, VdResetRestore, VdResetEnd, NULL, NULL
};
