/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Copyright (C) 2026 Yeo Kheng Meng
 *
 * rdcuvdfm.c - the webcam stream minidriver's formats and their conversions
 * to RGB24 (design record 0044, sections 6, 20 and 22; roadmap tasks 8.2,
 * 8.5 and 8.3). The YUY2 conversion (RdcuVdFmRgbStride, RdcuVdFmYuy2ToRgb24
 * and their helper) arrives from usb-wdm-free's uvcfmt.c (its UvfRgbStride
 * and UvfYuy2ToRgb24, commit 8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b) by
 * the range map, changed to check the source's bytes and the read's room
 * before it runs (section 6); the format table's entries and the UYVY, NV12,
 * I420 and Y800 conversions are written here (section 20), and M420's entry
 * and conversion (section 22). No operating system's
 * header and no C runtime. The second copyright line is uvcfmt.c's, kept
 * with the conversion (docs/legal-provenance.md).
 */
#include "rdcuvdfm.h"

/* a * b, when it fits in ULONG: 0 when it fits, 1 when it overflows */
static int MulOverflow(ULONG a, ULONG b, ULONG *out)
{
    if (a != 0 && b > 0xFFFFFFFFUL / a) return 1;
    *out = a * b;
    return 0;
}

/* width times height times 2, the bytes of a YUY2 frame, overflow checked */
static int Yuy2Bytes(ULONG width, ULONG height, ULONG *out)
{
    ULONG pixels;
    if (MulOverflow(width, height, &pixels)) return 1;
    return MulOverflow(pixels, 2, out);
}

/* The uncompressed formats offered (sections 20 and 22): each one's bits
   for a pixel, whether its width and its height must be even (the chroma is
   shared by two pixels across, and by two rows in NV12, I420 and M420), and
   whether it has colour. */
#define RAW_KINDS 6
static const struct {
    ULONG FourCC;
    UCHAR Bits, EvenWidth, EvenHeight, Colour;
} Raw[RAW_KINDS] = {
    { WINUSB_FCC_YUY2, 16, 1, 0, 1 },
    { WINUSB_FCC_UYVY, 16, 1, 0, 1 },
    { WINUSB_FCC_NV12, 12, 1, 1, 1 },
    { WINUSB_FCC_I420, 12, 1, 1, 1 },
    { WINUSB_FCC_M420, 12, 1, 1, 1 },
    { WINUSB_FCC_GREY,  8, 0, 0, 0 }
};

/* the index of an uncompressed format offered, or -1 */
static int RawKind(ULONG fourcc)
{
    int k;
    for (k = 0; k < RAW_KINDS; k++)
        if (Raw[k].FourCC == fourcc) return k;
    return -1;
}

/* the bytes of a frame of kind k, overflow checked: 1 when it overflows */
static int RawBytes(int k, ULONG width, ULONG height, ULONG *out)
{
    ULONG pixels, half;
    if (Raw[k].Bits == 16) return Yuy2Bytes(width, height, out);
    if (MulOverflow(width, height, &pixels)) return 1;
    if (Raw[k].Bits == 8) {
        *out = pixels;
        return 0;
    }
    /* 12 bits: the Y plane and half as much again for the chroma; a width
       and height both even make the pixels a multiple of four */
    half = pixels / 2;
    if (pixels > 0xFFFFFFFFUL - half) return 1;
    *out = pixels + half;
    return 0;
}

/* an uncompressed frame of kind k offered: a width and a height above 0,
   an even width and height where the kind asks it, at least one interval, a
   largest frame size of the kind's bytes, and it fits the stage */
static int RawUsable(int k, const WINUSB_VID_FRAME *fr, ULONG maxStage)
{
    ULONG bytes;
    if (!fr->Width || !fr->Height || fr->NumIntervals == 0) return 0;
    if (Raw[k].EvenWidth && (fr->Width & 1)) return 0;
    if (Raw[k].EvenHeight && (fr->Height & 1)) return 0;
    if (RawBytes(k, fr->Width, fr->Height, &bytes)) return 0;
    return fr->MaxFrameSize == bytes && bytes <= maxStage;
}

/* an MJPEG frame offered: a width, a height, a largest size, at least one
   interval, and it fits the stage */
static int MjpgUsable(const WINUSB_VID_FRAME *fr, ULONG maxStage)
{
    return fr->Width && fr->Height && fr->MaxFrameSize && fr->NumIntervals != 0 &&
        fr->MaxFrameSize <= maxStage;
}

/* an RGB24 entry of this size already in the table */
static int RgbTaken(const RDCUVDFM *t, ULONG width, ULONG height)
{
    ULONG i;
    for (i = 0; i < t->Count; i++)
        if (t->Entry[i].FourCC == WINUSB_FCC_RGB24 && t->Entry[i].Width == width &&
            t->Entry[i].Height == height)
            return 1;
    return 0;
}

/* a colour format of the camera offers a frame of this size, so that a Y800
   frame of it makes no RGB24 entry, wherever in the camera's order it is */
static int ColourHas(const WINUSB_CAMERA *cam, ULONG width, ULONG height, ULONG maxStage)
{
    ULONG fmt, frame;
    for (fmt = 0; fmt < cam->NumFormats && fmt < WINUSB_VID_FORMATS; fmt++) {
        const WINUSB_VID_FORMAT *F = &cam->Format[fmt];
        int k = RawKind(F->FourCC);
        if (k < 0 || !Raw[k].Colour) continue;
        for (frame = 0; frame < F->NumFrames && frame < WINUSB_VID_FRAMES; frame++) {
            const WINUSB_VID_FRAME *fr = &F->Frame[frame];
            if (fr->Width == width && fr->Height == height && RawUsable(k, fr, maxStage)) return 1;
        }
    }
    return 0;
}

static void Add(RDCUVDFM *t, ULONG fourcc, ULONG bpp, ULONG frameBytes, ULONG source,
                const WINUSB_VID_FRAME *fr, ULONG fmt, ULONG frame, ULONG fmin)
{
    RDCUVDFM_ENTRY *e = &t->Entry[t->Count++];
    e->FourCC = fourcc;
    e->BitsPerPixel = bpp;
    e->Width = fr->Width;
    e->Height = fr->Height;
    e->FrameBytes = frameBytes;
    e->SourceBytes = fr->MaxFrameSize;
    e->MinInterval = fr->Interval[0];
    e->MaxInterval = fr->Interval[fr->NumIntervals - 1];
    e->FormatInterval = fmin;
    e->Format = fmt;
    e->Frame = frame;
    e->SourceFourCC = source;
}

ULONG RdcuVdFmBuild(const WINUSB_CAMERA *cam, ULONG maxStage, RDCUVDFM *table)
{
    ULONG fmt, frame;
    if (!cam || !table) return 0;
    table->Count = 0;
    for (fmt = 0; fmt < cam->NumFormats && fmt < WINUSB_VID_FORMATS; fmt++) {
        const WINUSB_VID_FORMAT *F = &cam->Format[fmt];
        int k = RawKind(F->FourCC);
        ULONG fmin = 0;
        if (table->Count >= RDCUVDFM_MAX) break;
        if (k >= 0) {
            for (frame = 0; frame < F->NumFrames && frame < WINUSB_VID_FRAMES; frame++) {
                const WINUSB_VID_FRAME *fr = &F->Frame[frame];
                if (RawUsable(k, fr, maxStage) && (!fmin || fr->Interval[0] < fmin))
                    fmin = fr->Interval[0];
            }
            for (frame = 0; frame < F->NumFrames && frame < WINUSB_VID_FRAMES; frame++) {
                const WINUSB_VID_FRAME *fr = &F->Frame[frame];
                ULONG rgb;
                if (!RawUsable(k, fr, maxStage)) continue;
                if (table->Count >= RDCUVDFM_MAX) break;
                /* RGB24 first, once for each size, from a colour format
                   where the camera has one; its size checked, so a size past
                   ULONG loses only this entry, not the frame's own */
                if (!RgbTaken(table, fr->Width, fr->Height) &&
                    (Raw[k].Colour || !ColourHas(cam, fr->Width, fr->Height, maxStage)) &&
                    !MulOverflow(RdcuVdFmRgbStride(fr->Width), fr->Height, &rgb))
                    Add(table, WINUSB_FCC_RGB24, 24, rgb, F->FourCC, fr, fmt, frame, fmin);
                if (table->Count < RDCUVDFM_MAX)
                    Add(table, F->FourCC, Raw[k].Bits, fr->MaxFrameSize, F->FourCC, fr, fmt, frame, fmin);
            }
        } else if (F->FourCC == WINUSB_FCC_MJPG) {
            for (frame = 0; frame < F->NumFrames && frame < WINUSB_VID_FRAMES; frame++) {
                const WINUSB_VID_FRAME *fr = &F->Frame[frame];
                if (MjpgUsable(fr, maxStage) && (!fmin || fr->Interval[0] < fmin))
                    fmin = fr->Interval[0];
            }
            for (frame = 0; frame < F->NumFrames && frame < WINUSB_VID_FRAMES; frame++) {
                const WINUSB_VID_FRAME *fr = &F->Frame[frame];
                if (!MjpgUsable(fr, maxStage)) continue;
                if (table->Count >= RDCUVDFM_MAX) break;
                Add(table, WINUSB_FCC_MJPG, 0, fr->MaxFrameSize, WINUSB_FCC_MJPG, fr, fmt, frame, fmin);
            }
        }
    }
    return table->Count;
}

int RdcuVdFmMatch(const RDCUVDFM *table, ULONG fourcc, ULONG width,
                  ULONG height, ULONG frameBytes)
{
    ULONG i;
    if (!table) return -1;
    for (i = 0; i < table->Count; i++) {
        const RDCUVDFM_ENTRY *e = &table->Entry[i];
        if (e->FourCC == fourcc && e->Width == width && e->Height == height &&
            (!frameBytes || frameBytes == e->FrameBytes))
            return (int)i;
    }
    return -1;
}

ULONG RdcuVdFmStageBytes(const RDCUVDFM *table)
{
    ULONG i, max = 0;
    if (!table) return 0;
    for (i = 0; i < table->Count; i++)
        if (table->Entry[i].SourceBytes > max) max = table->Entry[i].SourceBytes;
    return max;
}

/* The conversion, from usb-wdm-free's uvcfmt.c. */

ULONG RdcuVdFmRgbStride(ULONG width)
{ return ((ULONG)width * 3u + 3u) & ~3ul; }

static UCHAR Clamp(int v)
{ return (UCHAR)(v < 0 ? 0 : v > 255 ? 255 : v); }

ULONG RdcuVdFmYuy2ToRgb24(const UCHAR *src, ULONG srcBytes, UCHAR *dst,
                          ULONG dstBytes, ULONG width, ULONG height)
{
    ULONG stride, srcNeed, dstNeed, x, y;
    /* a width whose RGB24 row (width times 3 plus 3) would overflow ULONG
       wraps into a small stride, which a short read would then pass, so it
       is refused before the source or the read is touched */
    if (width > (0xFFFFFFFFUL - 3u) / 3u) return 0;
    stride = RdcuVdFmRgbStride(width);
    if (Yuy2Bytes(width, height, &srcNeed) || srcBytes < srcNeed) return 0;
    if (MulOverflow(stride, height, &dstNeed) || dstBytes < dstNeed) return 0;
    for (y = 0; y < height; y++) {
        const UCHAR *s = src + (ULONG)y * width * 2u;
        UCHAR *d = dst + (ULONG)(height - 1 - y) * stride;
        for (x = 0; x + 1 < width; x += 2, s += 4) {
            int u = s[1] - 128, v = s[3] - 128;
            int rv = 409 * v + 128, gv = -100 * u - 208 * v + 128, bv = 516 * u + 128;
            int c0 = 298 * (s[0] - 16), c1 = 298 * (s[2] - 16);
            *d++ = Clamp((c0 + bv) >> 8); *d++ = Clamp((c0 + gv) >> 8); *d++ = Clamp((c0 + rv) >> 8);
            *d++ = Clamp((c1 + bv) >> 8); *d++ = Clamp((c1 + gv) >> 8); *d++ = Clamp((c1 + rv) >> 8);
        }
        for (x = width * 3u; x < stride; x++) *d++ = 0; /* row padding */
    }
    return dstNeed;
}

/* The other conversions, written here (section 20), with the YUY2
   conversion's arithmetic. */

/* the sizes a conversion of kind k checks before it runs: 0 when the frame
   may be converted, with the RGB24 stride and bytes */
static int ConvSizes(int k, ULONG srcBytes, ULONG dstBytes, ULONG width, ULONG height,
                     ULONG *stride, ULONG *dstNeed)
{
    ULONG srcNeed;
    /* as the YUY2 conversion: a row that would wrap is refused first */
    if (width > (0xFFFFFFFFUL - 3u) / 3u) return 1;
    if (Raw[k].EvenWidth && (width & 1)) return 1;
    if (Raw[k].EvenHeight && (height & 1)) return 1;
    *stride = RdcuVdFmRgbStride(width);
    if (RawBytes(k, width, height, &srcNeed) || srcBytes < srcNeed) return 1;
    if (MulOverflow(*stride, height, dstNeed) || dstBytes < *dstNeed) return 1;
    return 0;
}

/* one pixel as B, G, R from its Y and its chroma less 128 */
static void Pixel(UCHAR *d, int y, int u, int v)
{
    int c = 298 * (y - 16);
    d[0] = Clamp((c + 516 * u + 128) >> 8);
    d[1] = Clamp((c - 100 * u - 208 * v + 128) >> 8);
    d[2] = Clamp((c + 409 * v + 128) >> 8);
}

/* the row padding after a row's width times 3 bytes */
static void Pad(UCHAR *d, ULONG width, ULONG stride)
{
    ULONG x;
    for (x = width * 3u; x < stride; x++) d[x] = 0;
}

ULONG RdcuVdFmUyvyToRgb24(const UCHAR *src, ULONG srcBytes, UCHAR *dst,
                          ULONG dstBytes, ULONG width, ULONG height)
{
    ULONG stride, dstNeed, x, y;
    if (ConvSizes(RawKind(WINUSB_FCC_UYVY), srcBytes, dstBytes, width, height, &stride, &dstNeed))
        return 0;
    for (y = 0; y < height; y++) {
        const UCHAR *s = src + y * width * 2u;
        UCHAR *d = dst + (height - 1 - y) * stride;
        for (x = 0; x < width; x += 2, s += 4) {
            int u = s[0] - 128, v = s[2] - 128;
            Pixel(d + x * 3u, s[1], u, v);
            Pixel(d + x * 3u + 3u, s[3], u, v);
        }
        Pad(d, width, stride);
    }
    return dstNeed;
}

ULONG RdcuVdFmNv12ToRgb24(const UCHAR *src, ULONG srcBytes, UCHAR *dst,
                          ULONG dstBytes, ULONG width, ULONG height)
{
    ULONG stride, dstNeed, x, y;
    const UCHAR *uv;
    if (ConvSizes(RawKind(WINUSB_FCC_NV12), srcBytes, dstBytes, width, height, &stride, &dstNeed))
        return 0;
    uv = src + width * height;
    for (y = 0; y < height; y++) {
        const UCHAR *s = src + y * width;
        const UCHAR *c = uv + (y / 2u) * width;    /* one row of pairs for two rows */
        UCHAR *d = dst + (height - 1 - y) * stride;
        for (x = 0; x < width; x += 2) {
            int u = c[x] - 128, v = c[x + 1] - 128;
            Pixel(d + x * 3u, s[x], u, v);
            Pixel(d + x * 3u + 3u, s[x + 1], u, v);
        }
        Pad(d, width, stride);
    }
    return dstNeed;
}

ULONG RdcuVdFmI420ToRgb24(const UCHAR *src, ULONG srcBytes, UCHAR *dst,
                          ULONG dstBytes, ULONG width, ULONG height)
{
    ULONG stride, dstNeed, x, y, half;
    const UCHAR *pu, *pv;
    if (ConvSizes(RawKind(WINUSB_FCC_I420), srcBytes, dstBytes, width, height, &stride, &dstNeed))
        return 0;
    half = width / 2u;
    pu = src + width * height;
    pv = pu + half * (height / 2u);
    for (y = 0; y < height; y++) {
        const UCHAR *s = src + y * width;
        const UCHAR *cu = pu + (y / 2u) * half, *cv = pv + (y / 2u) * half;
        UCHAR *d = dst + (height - 1 - y) * stride;
        for (x = 0; x < width; x += 2) {
            int u = cu[x / 2u] - 128, v = cv[x / 2u] - 128;
            Pixel(d + x * 3u, s[x], u, v);
            Pixel(d + x * 3u + 3u, s[x + 1], u, v);
        }
        Pad(d, width, stride);
    }
    return dstNeed;
}

ULONG RdcuVdFmGreyToRgb24(const UCHAR *src, ULONG srcBytes, UCHAR *dst,
                          ULONG dstBytes, ULONG width, ULONG height)
{
    ULONG stride, dstNeed, x, y;
    if (ConvSizes(RawKind(WINUSB_FCC_GREY), srcBytes, dstBytes, width, height, &stride, &dstNeed))
        return 0;
    for (y = 0; y < height; y++) {
        const UCHAR *s = src + y * width;
        UCHAR *d = dst + (height - 1 - y) * stride;
        for (x = 0; x < width; x++) Pixel(d + x * 3u, s[x], 0, 0);
        Pad(d, width, stride);
    }
    return dstNeed;
}

ULONG RdcuVdFmM420ToRgb24(const UCHAR *src, ULONG srcBytes, UCHAR *dst,
                          ULONG dstBytes, ULONG width, ULONG height)
{
    ULONG stride, dstNeed, x, y;
    if (ConvSizes(RawKind(WINUSB_FCC_M420), srcBytes, dstBytes, width, height, &stride, &dstNeed))
        return 0;
    /* M420 carries its chroma between the Y rows: each pair of Y rows (w
       bytes each) is followed by one row of interleaved U, V pairs (w bytes),
       the next pair and its row after it (UVC 1.5, Table 2-1) */
    for (y = 0; y < height; y++) {
        const UCHAR *s = src + (y / 2u) * 3u * width + (y & 1 ? width : 0);
        const UCHAR *c = src + (y / 2u) * 3u * width + 2u * width;
        UCHAR *d = dst + (height - 1 - y) * stride;
        for (x = 0; x < width; x += 2) {
            int u = c[x] - 128, v = c[x + 1] - 128;
            Pixel(d + x * 3u, s[x], u, v);
            Pixel(d + x * 3u + 3u, s[x + 1], u, v);
        }
        Pad(d, width, stride);
    }
    return dstNeed;
}

ULONG RdcuVdFmToRgb24(ULONG fourcc, const UCHAR *src, ULONG srcBytes,
                      UCHAR *dst, ULONG dstBytes, ULONG width, ULONG height)
{
    if (fourcc == WINUSB_FCC_YUY2) return RdcuVdFmYuy2ToRgb24(src, srcBytes, dst, dstBytes, width, height);
    if (fourcc == WINUSB_FCC_UYVY) return RdcuVdFmUyvyToRgb24(src, srcBytes, dst, dstBytes, width, height);
    if (fourcc == WINUSB_FCC_NV12) return RdcuVdFmNv12ToRgb24(src, srcBytes, dst, dstBytes, width, height);
    if (fourcc == WINUSB_FCC_I420) return RdcuVdFmI420ToRgb24(src, srcBytes, dst, dstBytes, width, height);
    if (fourcc == WINUSB_FCC_M420) return RdcuVdFmM420ToRgb24(src, srcBytes, dst, dstBytes, width, height);
    if (fourcc == WINUSB_FCC_GREY) return RdcuVdFmGreyToRgb24(src, srcBytes, dst, dstBytes, width, height);
    return 0;
}
