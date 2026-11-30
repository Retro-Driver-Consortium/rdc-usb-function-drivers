/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Copyright (C) 2026 Yeo Kheng Meng
 *
 * rdcuvdfm.h - the webcam stream minidriver's formats and their conversions
 * to RGB24 (design record 0044, sections 6, 20 and 22; roadmap tasks 8.2,
 * 8.5 and 8.3): the table of the formats the front end offers a client,
 * built from the camera's own description (WINUSB_CAMERA, rdcuvdio.h), and
 * the conversion of a camera's YUY2, UYVY, NV12, I420, M420 or Y800 frame
 * into a bottom-up RGB24 DIB. The YUY2 conversion arrives from usb-wdm-free's
 * uvcfmt.c and uvcfmt.h (their UvfRgbStride and UvfYuy2ToRgb24, commit
 * 8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b) by the range map; the table's
 * entries and the other five conversions are written here. No operating
 * system's header and no C runtime. The second copyright line is uvcfmt.c's
 * and uvcfmt.h's, kept with the conversion (docs/legal-provenance.md). The
 * file and function names are proposals until the maintainers decide them.
 */

#ifndef RDCUVDFM_H
#define RDCUVDFM_H

#include "rdcuvdio.h"

/* The table's bound: RDCUVDFM_MAX entries, an uncompressed frame as its
   RGB24 entry (where its size has none yet) and its own entry, an MJPEG
   frame as its one MJPG entry. */
#define RDCUVDFM_MAX 128

typedef struct RDCUVDFM_ENTRY {
    ULONG FourCC;         /* WINUSB_FCC_YUY2, _UYVY, _NV12, _I420, _M420, _GREY, _MJPG, or _RGB24 (converted) */
    ULONG BitsPerPixel;   /* 16 for YUY2 and UYVY, 12 for NV12, I420 and M420, 8 for Y800, 24 for RGB24, 0 for MJPG */
    ULONG Width, Height;
    ULONG FrameBytes;     /* bytes the pin delivers per frame */
    ULONG SourceBytes;    /* bytes of the camera's frame */
    ULONG MinInterval;    /* the frame's shortest interval (100 ns) */
    ULONG MaxInterval;    /* the frame's longest interval (100 ns) */
    ULONG FormatInterval; /* the format's shortest interval (100 ns) */
    ULONG Format;         /* index into WINUSB_CAMERA.Format */
    ULONG Frame;          /* index into .Frame */
    ULONG SourceFourCC;   /* the camera's format the entry is made from: FourCC itself, or for RGB24 the one converted */
} RDCUVDFM_ENTRY;

typedef struct RDCUVDFM {
    ULONG Count;
    RDCUVDFM_ENTRY Entry[RDCUVDFM_MAX];
} RDCUVDFM;

/* Builds the table from one camera's description, in the camera's order of
   formats and frames: for every uncompressed frame (YUY2, UYVY, NV12, I420,
   M420, Y800) an RGB24 entry and then its own entry, for every MJPEG frame
   an MJPG entry; an RGB24 entry, when one is made, immediately precedes the
   entry of the frame it is made from (the first entry is not always RGB24:
   an MJPEG format listed first, or a Y800 frame of a size a colour format
   has, comes first). One RGB24 entry is made for each width and height: from
   the first colour format (YUY2, UYVY, NV12, I420, M420) that has that size,
   and from Y800 only for a size no colour format of the camera has. An
   uncompressed frame is taken only with a width and height above 0, an even
   width for YUY2, UYVY, NV12, I420 and M420, an even height for NV12, I420
   and M420, at least one interval, a largest frame size of the format's
   bytes (width times height times 2 for YUY2 and UYVY, times 3 / 2 for NV12,
   I420 and M420, times 1 for Y800), and an RGB24 size of the stride times
   height, the products computed with their overflow checked; a frame whose
   largest size is past
   maxStage, or whose own size overflows, is left out, and a frame whose
   RGB24 size overflows loses its RGB24 entry. Formats are chosen by their
   code alone: a frame-based format of one of these codes, or of MJPG,
   which the core takes as MJPEG (rdcuvdco.c), is taken as that format; one
   of any other code (H.264 among them) is not offered. Returns the count. */
ULONG RdcuVdFmBuild(const WINUSB_CAMERA *cam, ULONG maxStage, RDCUVDFM *table);

/* Index of the entry this requested format names, or -1: the four character
   code, the width and the height match, and frameBytes matches the entry's
   when it is not 0. The interval is not matched: the camera's committed
   interval is the one delivered. */
int RdcuVdFmMatch(const RDCUVDFM *table, ULONG fourcc, ULONG width,
                  ULONG height, ULONG frameBytes);

/* The largest frame of the table, or 0 when it is empty: the staging buffer
   is sized to it. */
ULONG RdcuVdFmStageBytes(const RDCUVDFM *table);

/* Bytes of one RGB24 DIB row (DWORD aligned), for a width whose row (width
   times 3 plus 3) fits in ULONG; the conversion refuses the rest. */
ULONG RdcuVdFmRgbStride(ULONG width);

/* YUY2 (BT.601 studio range, top-down) to a bottom-up RGB24 DIB (B,G,R),
   integer only, width even. Returns the bytes written (the stride times
   height), or 0 when a width's RGB24 row (width times 3 plus 3, aligned)
   would overflow, src holds fewer than width times height times 2 bytes, or
   dst fewer than the stride times height, every product computed with its
   overflow checked. */
ULONG RdcuVdFmYuy2ToRgb24(const UCHAR *src, ULONG srcBytes, UCHAR *dst,
                          ULONG dstBytes, ULONG width, ULONG height);

/* UYVY, NV12, I420, M420 and Y800 to a bottom-up RGB24 DIB (B,G,R), with
   YUY2's arithmetic (BT.601 studio range, integer only), each top-down as
   UVC carries it: UYVY as U, Y, V, Y for each two pixels; NV12 as the Y
   plane and then one plane of U and V interleaved, one pair for each two by
   two pixels; I420 as the Y plane, then the U plane, then the V plane, each
   chroma plane a quarter of the Y plane; M420 with one row of interleaved U,
   V pairs after each pair of Y rows; Y800 as the Y plane alone, drawn grey.
   Returns the bytes written (the stride times height), or 0 when the width's
   RGB24 row would overflow, the width is odd (UYVY, NV12, I420, M420), the
   height is odd (NV12, I420, M420), src holds fewer than the format's bytes,
   or dst fewer than the stride times height, every product computed with its
   overflow checked. */
ULONG RdcuVdFmUyvyToRgb24(const UCHAR *src, ULONG srcBytes, UCHAR *dst,
                          ULONG dstBytes, ULONG width, ULONG height);
ULONG RdcuVdFmNv12ToRgb24(const UCHAR *src, ULONG srcBytes, UCHAR *dst,
                          ULONG dstBytes, ULONG width, ULONG height);
ULONG RdcuVdFmI420ToRgb24(const UCHAR *src, ULONG srcBytes, UCHAR *dst,
                          ULONG dstBytes, ULONG width, ULONG height);
ULONG RdcuVdFmGreyToRgb24(const UCHAR *src, ULONG srcBytes, UCHAR *dst,
                          ULONG dstBytes, ULONG width, ULONG height);
ULONG RdcuVdFmM420ToRgb24(const UCHAR *src, ULONG srcBytes, UCHAR *dst,
                          ULONG dstBytes, ULONG width, ULONG height);

/* The conversion of the camera's format fourcc (an entry's SourceFourCC)
   to RGB24, by the six above; 0 for any other format. */
ULONG RdcuVdFmToRgb24(ULONG fourcc, const UCHAR *src, ULONG srcBytes,
                      UCHAR *dst, ULONG dstBytes, ULONG width, ULONG height);

#endif /* RDCUVDFM_H */
