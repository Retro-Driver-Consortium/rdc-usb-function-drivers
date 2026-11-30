/*
 * rdcuvdtf.c - host test of the webcam stream minidriver's formats and its
 * conversions to RGB24 (src/class/video/rdcuvdfm.c; design record 0044,
 * sections 6 and 20; roadmap tasks 8.2 and 8.5). The controls' part is
 * added by a later change (record 0044, step 3); this file holds the
 * formats' part only.
 *
 * What it holds the formats to, on cameras of the test's own: a table built
 * from a camera's description, RGB24 before the frame it is made from, one
 * RGB24 entry for each size, from the first colour format that has it and
 * from Y800 only where no colour format has it, an entry of its own for
 * every YUY2, UYVY, NV12, I420 and Y800 frame and an MJPG entry for every
 * MJPEG frame, no other format; an uncompressed frame refused when its
 * width is odd (YUY2, UYVY, NV12, I420), its height is odd (NV12, I420),
 * its width, height or largest size is 0, its largest size is not the
 * format's bytes, its products overflow, or it is past the staging bound,
 * and its RGB24 entry left out when the stride times height overflows; the
 * 128 bound; a camera with nothing to offer; a requested format matched or
 * not; and each conversion against known frames, byte for byte (the
 * reference values worked by hand from BT.601's studio-range integer
 * arithmetic, record 0044, section 20.4), a width not a multiple of four,
 * an odd width or height refused, a source or a read too short refused,
 * and a width whose RGB24 row overflows refused.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <string.h>
#include "rdcuvdfm.h"

static int Checks, Fails;
#define CHECK(c, what) do { Checks++; if (!(c)) { Fails++; printf("FAIL: %s (line %d)\n", what, __LINE__); } } while (0)

static const ULONG iv3[3] = { 333333UL, 666666UL, 1000000UL };
static const ULONG iv2[2] = { 666666UL, 2000000UL };
static const ULONG iv1[1] = { 333333UL };

static void CamInit(WINUSB_CAMERA *c)
{
    memset(c, 0, sizeof(*c));
}

static WINUSB_VID_FORMAT *AddFmt(WINUSB_CAMERA *c, ULONG fourcc)
{
    WINUSB_VID_FORMAT *f = &c->Format[c->NumFormats];
    f->FourCC = fourcc;
    f->BitsPerPixel = (UCHAR)(fourcc == WINUSB_FCC_YUY2 || fourcc == WINUSB_FCC_UYVY ? 16 :
                              fourcc == WINUSB_FCC_NV12 || fourcc == WINUSB_FCC_I420 ||
                              fourcc == WINUSB_FCC_M420 ? 12 :
                              fourcc == WINUSB_FCC_GREY ? 8 : 0);
    c->NumFormats++;
    return f;
}

static WINUSB_VID_FRAME *AddFrame(WINUSB_VID_FORMAT *f, ULONG w, ULONG h, ULONG bytes,
                                  ULONG n, const ULONG *iv)
{
    WINUSB_VID_FRAME *r = &f->Frame[f->NumFrames];
    ULONG i;
    r->Width = (USHORT)w;
    r->Height = (USHORT)h;
    r->MaxFrameSize = bytes;
    for (i = 0; i < n && i < WINUSB_VID_INTERVALS; i++) r->Interval[i] = iv[i];
    r->NumIntervals = n;
    f->NumFrames++;
    return r;
}

/* a camera: one YUY2 format of three frames, then one MJPEG format of one */
static void BuildOne(WINUSB_CAMERA *c)
{
    WINUSB_VID_FORMAT *f;
    CamInit(c);
    f = AddFmt(c, WINUSB_FCC_YUY2);
    AddFrame(f, 640, 480, 614400UL, 3, iv3);
    AddFrame(f, 320, 240, 153600UL, 2, iv2);
    AddFrame(f, 4, 2, 16UL, 1, iv1);
    f = AddFmt(c, WINUSB_FCC_MJPG);
    AddFrame(f, 1280, 720, 100000UL, 1, iv1);
}

static void TestBuild(void)
{
    WINUSB_CAMERA c;
    RDCUVDFM t;
    const RDCUVDFM_ENTRY *e;

    BuildOne(&c);
    CHECK(RdcuVdFmBuild(&c, 0xFFFFFFFFUL, &t) == 7,
          "build: three YUY2 frames as RGB24 and YUY2, one MJPEG frame as MJPG");
    e = &t.Entry[0];
    CHECK(e->FourCC == WINUSB_FCC_RGB24 && e->BitsPerPixel == 24 && e->Width == 640 && e->Height == 480,
          "build: the first entry is RGB24");
    CHECK(e->FrameBytes == 1920UL * 480 && e->SourceBytes == 614400UL,
          "build: the RGB24 size is the stride times height");
    CHECK(e->MinInterval == 333333UL && e->MaxInterval == 1000000UL && e->FormatInterval == 333333UL,
          "build: the frame's shortest and longest interval, the format's shortest");
    e = &t.Entry[1];
    CHECK(e->FourCC == WINUSB_FCC_YUY2 && e->BitsPerPixel == 16 && e->FrameBytes == 614400UL,
          "build: then YUY2");
    e = &t.Entry[2];
    CHECK(e->FourCC == WINUSB_FCC_RGB24 && e->Width == 320 && e->FrameBytes == 960UL * 240,
          "build: RGB24 before YUY2 for the second frame");
    e = &t.Entry[4];
    CHECK(e->Width == 4 && e->FrameBytes == 12UL * 2, "build: a 4 by 2 frame, its RGB24 size 24");
    e = &t.Entry[6];
    CHECK(e->FourCC == WINUSB_FCC_MJPG && e->BitsPerPixel == 0 && e->FrameBytes == 100000UL &&
          e->SourceBytes == 100000UL, "build: an MJPG entry, its bytes the frame's");
    CHECK(t.Entry[0].Format == 0 && t.Entry[0].Frame == 0 && t.Entry[6].Format == 1 && t.Entry[6].Frame == 0,
          "build: the entry names its format and frame");
    CHECK(RdcuVdFmStageBytes(&t) == 614400UL, "build: the staging buffer sized to the largest frame");
}

static void TestRefused(void)
{
    WINUSB_CAMERA c;
    WINUSB_VID_FORMAT *f;
    RDCUVDFM t;

    CamInit(&c);
    f = AddFmt(&c, WINUSB_FCC_YUY2);
    AddFrame(f, 3, 2, 12UL, 1, iv1);                        /* odd width */
    AddFrame(f, 0, 2, 8UL, 1, iv1);                         /* width 0 */
    AddFrame(f, 2, 0, 8UL, 1, iv1);                         /* height 0 */
    AddFrame(f, 2, 2, 7UL, 1, iv1);                         /* size not width * height * 2 */
    AddFrame(f, 2, 2, 0UL, 1, iv1);                         /* size 0 */
    AddFrame(f, 2, 2, 8UL, 0, NULL);                        /* no interval */
    AddFrame(f, 65535, 65535, 0xFFFFFFFFUL, 1, iv1);        /* size overflows */
    AddFrame(f, 4, 4, 32UL, 1, iv1);                        /* offered */
    CHECK(RdcuVdFmBuild(&c, 0xFFFFFFFFUL, &t) == 2, "refused: only the 4 by 4 frame offered");
    CHECK(t.Entry[0].FourCC == WINUSB_FCC_RGB24 && t.Entry[1].FourCC == WINUSB_FCC_YUY2,
          "refused: RGB24 before YUY2");

    CamInit(&c);
    AddFmt(&c, WINUSB_FCC_YUY2);                            /* no frames */
    CHECK(RdcuVdFmBuild(&c, 0xFFFFFFFFUL, &t) == 0, "refused: a format with no frames offers none");

    CamInit(&c);
    f = AddFmt(&c, WINUSB_FOURCC('H', '2', '6', '4'));
    AddFrame(f, 640, 480, 614400UL, 1, iv1);
    CHECK(RdcuVdFmBuild(&c, 0xFFFFFFFFUL, &t) == 0, "refused: a frame-based H.264 format offers none");

    CamInit(&c);
    CHECK(RdcuVdFmBuild(&c, 0xFFFFFFFFUL, &t) == 0, "refused: a camera with no format offers none");
}

static void TestStage(void)
{
    WINUSB_CAMERA c;
    WINUSB_VID_FORMAT *f;
    RDCUVDFM t;

    CamInit(&c);
    f = AddFmt(&c, WINUSB_FCC_YUY2);
    AddFrame(f, 640, 480, 614400UL, 1, iv1);
    AddFrame(f, 1280, 720, 1843200UL, 1, iv1);
    CHECK(RdcuVdFmBuild(&c, 0xFFFFFFFFUL, &t) == 4, "stage: both frames offered with room");
    CHECK(RdcuVdFmBuild(&c, 1000000UL, &t) == 2, "stage: the 1280 by 720 frame past the bound left out");
    CHECK(RdcuVdFmBuild(&c, 614400UL, &t) == 2, "stage: a frame of exactly the bound kept");
}

static void TestRgbOverflow(void)
{
    WINUSB_CAMERA c;
    WINUSB_VID_FORMAT *f;
    RDCUVDFM t;

    CamInit(&c);
    f = AddFmt(&c, WINUSB_FCC_YUY2);
    AddFrame(f, 46340, 46340, 4294791200UL, 1, iv1);
    CHECK(RdcuVdFmBuild(&c, 0xFFFFFFFFUL, &t) == 1,
          "rgb overflow: the YUY2 entry only, its RGB24 size past ULONG");
    CHECK(t.Entry[0].FourCC == WINUSB_FCC_YUY2 && t.Entry[0].FrameBytes == 4294791200UL,
          "rgb overflow: the YUY2 frame kept");
}

static void TestBound(void)
{
    WINUSB_CAMERA c;
    WINUSB_VID_FORMAT *f;
    RDCUVDFM t;
    ULONG i, j;

    CamInit(&c);
    for (i = 0; i < WINUSB_VID_FORMATS; i++) {
        f = AddFmt(&c, WINUSB_FCC_YUY2);
        /* every size its own, so that each frame makes an RGB24 entry */
        for (j = 0; j < WINUSB_VID_FRAMES; j++)
            AddFrame(f, 2 + 2 * j, 2 + i, (2 + 2 * j) * (2 + i) * 2UL, 1, iv1);
    }
    CHECK(RdcuVdFmBuild(&c, 0xFFFFFFFFUL, &t) == 128, "bound: the table stops at 128 entries");
}

static void TestMatch(void)
{
    WINUSB_CAMERA c;
    RDCUVDFM t;
    BuildOne(&c);
    RdcuVdFmBuild(&c, 0xFFFFFFFFUL, &t);
    CHECK(RdcuVdFmMatch(&t, WINUSB_FCC_YUY2, 640, 480, 614400UL) == 1, "match: the YUY2 entry");
    CHECK(RdcuVdFmMatch(&t, WINUSB_FCC_RGB24, 640, 480, 1920UL * 480) == 0, "match: the RGB24 entry");
    CHECK(RdcuVdFmMatch(&t, WINUSB_FCC_RGB24, 640, 480, 0) == 0, "match: a size of 0 takes the entry");
    CHECK(RdcuVdFmMatch(&t, WINUSB_FCC_MJPG, 1280, 720, 100000UL) == 6, "match: the MJPG entry");
    CHECK(RdcuVdFmMatch(&t, WINUSB_FCC_YUY2, 999, 480, 0) == -1, "match: a width that is not offered");
    CHECK(RdcuVdFmMatch(&t, WINUSB_FCC_UYVY, 640, 480, 0) == -1, "match: a format that is not offered");
    CHECK(RdcuVdFmMatch(&t, WINUSB_FCC_YUY2, 640, 480, 12345UL) == -1, "match: a size that is not the entry's");
}

static UCHAR Rgb[64];

static void TestConvert(void)
{
    static const UCHAR src[8] = { 16,128,235,128, 235,128,16,128 };
    ULONG n;

    memset(Rgb, 0xCC, sizeof(Rgb));
    n = RdcuVdFmYuy2ToRgb24(src, sizeof(src), Rgb, sizeof(Rgb), 2, 2);
    CHECK(n == 16, "convert: a 2 by 2 frame writes the stride times height");
    CHECK(Rgb[0]==255 && Rgb[1]==255 && Rgb[2]==255 && Rgb[3]==0 && Rgb[4]==0 && Rgb[5]==0 && Rgb[6]==0 && Rgb[7]==0,
          "convert: the bottom source row first, bottom-up");
    CHECK(Rgb[8]==0 && Rgb[9]==0 && Rgb[10]==0 && Rgb[11]==255 && Rgb[12]==255 && Rgb[13]==255 && Rgb[14]==0 && Rgb[15]==0,
          "convert: the top source row last, with the row padding");

    memset(Rgb, 0xCC, sizeof(Rgb));
    n = RdcuVdFmYuy2ToRgb24(src, 4, Rgb, sizeof(Rgb), 2, 1);
    CHECK(n == 8, "convert: one row, width 2 not a multiple of four");
    CHECK(Rgb[0]==0 && Rgb[1]==0 && Rgb[2]==0 && Rgb[3]==255 && Rgb[4]==255 && Rgb[5]==255 && Rgb[6]==0 && Rgb[7]==0,
          "convert: black and white, then the padding");

    CHECK(RdcuVdFmYuy2ToRgb24(src, sizeof(src), Rgb, 15, 2, 2) == 0, "convert: a read too short refused");
    CHECK(RdcuVdFmYuy2ToRgb24(src, 7, Rgb, sizeof(Rgb), 2, 2) == 0, "convert: a source too short refused");
    CHECK(RdcuVdFmYuy2ToRgb24(NULL, 0, Rgb, sizeof(Rgb), 65535, 65535) == 0,
          "convert: a size that overflows refused");

    /* 0x55555556 by 1: width times height times 2 fits (0xAAAAAAAC), but the
       RGB24 row wraps into the stride 4, which a four-byte read would pass;
       the width is refused before the source or the read is touched */
    CHECK(RdcuVdFmYuy2ToRgb24(NULL, 0xAAAAAAACUL, Rgb, 4, 0x55555556UL, 1) == 0,
          "convert: a width whose RGB24 row overflows refused");

    CHECK(RdcuVdFmRgbStride(2) == 8 && RdcuVdFmRgbStride(4) == 12 && RdcuVdFmRgbStride(640) == 1920,
          "convert: the RGB24 stride DWORD aligned");
}

/* the other uncompressed formats (record 0044, section 20.3): a camera of
   NV12, YUY2, Y800, UYVY and I420, in that order */
static void TestBuildRaw(void)
{
    WINUSB_CAMERA c;
    WINUSB_VID_FORMAT *f;
    RDCUVDFM t;
    const RDCUVDFM_ENTRY *e;
    static const struct { ULONG FourCC, Source, Bits, W, H, Bytes; } want[14] = {
        { WINUSB_FCC_RGB24, WINUSB_FCC_NV12, 24, 640, 480, 1920UL * 480 },
        { WINUSB_FCC_NV12,  WINUSB_FCC_NV12, 12, 640, 480, 460800UL },
        { WINUSB_FCC_RGB24, WINUSB_FCC_NV12, 24, 320, 240, 960UL * 240 },
        { WINUSB_FCC_NV12,  WINUSB_FCC_NV12, 12, 320, 240, 115200UL },
        { WINUSB_FCC_YUY2,  WINUSB_FCC_YUY2, 16, 640, 480, 614400UL },   /* its size's RGB24 is NV12's */
        { WINUSB_FCC_RGB24, WINUSB_FCC_YUY2, 24, 160, 120, 480UL * 120 },
        { WINUSB_FCC_YUY2,  WINUSB_FCC_YUY2, 16, 160, 120, 38400UL },
        { WINUSB_FCC_GREY,  WINUSB_FCC_GREY,  8, 640, 480, 307200UL },   /* a colour format has its size */
        { WINUSB_FCC_RGB24, WINUSB_FCC_GREY, 24, 80, 60, 240UL * 60 },
        { WINUSB_FCC_GREY,  WINUSB_FCC_GREY,  8, 80, 60, 4800UL },
        { WINUSB_FCC_RGB24, WINUSB_FCC_UYVY, 24, 8, 2, 24UL * 2 },
        { WINUSB_FCC_UYVY,  WINUSB_FCC_UYVY, 16, 8, 2, 32UL },
        { WINUSB_FCC_RGB24, WINUSB_FCC_I420, 24, 4, 4, 12UL * 4 },
        { WINUSB_FCC_I420,  WINUSB_FCC_I420, 12, 4, 4, 24UL }
    };
    ULONG i;
    int ok = 1;

    CamInit(&c);
    f = AddFmt(&c, WINUSB_FCC_NV12);
    AddFrame(f, 640, 480, 460800UL, 2, iv2);
    AddFrame(f, 320, 240, 115200UL, 1, iv1);
    f = AddFmt(&c, WINUSB_FCC_YUY2);
    AddFrame(f, 640, 480, 614400UL, 1, iv1);
    AddFrame(f, 160, 120, 38400UL, 1, iv1);
    f = AddFmt(&c, WINUSB_FCC_GREY);
    AddFrame(f, 640, 480, 307200UL, 1, iv1);
    AddFrame(f, 80, 60, 4800UL, 1, iv1);
    f = AddFmt(&c, WINUSB_FCC_UYVY);
    AddFrame(f, 8, 2, 32UL, 1, iv1);
    f = AddFmt(&c, WINUSB_FCC_I420);
    AddFrame(f, 4, 4, 24UL, 1, iv1);
    CHECK(RdcuVdFmBuild(&c, 0xFFFFFFFFUL, &t) == 14,
          "raw: fourteen entries, one RGB24 for each of the six sizes");
    for (i = 0; i < 14 && i < t.Count; i++) {
        e = &t.Entry[i];
        if (e->FourCC != want[i].FourCC || e->SourceFourCC != want[i].Source ||
            e->BitsPerPixel != want[i].Bits || e->Width != want[i].W || e->Height != want[i].H ||
            e->FrameBytes != want[i].Bytes) {
            ok = 0;
            printf("   entry %lu: %08lx from %08lx, %lu bits, %lux%lu, %lu bytes\n", (unsigned long)i,
                   (unsigned long)e->FourCC, (unsigned long)e->SourceFourCC, (unsigned long)e->BitsPerPixel,
                   (unsigned long)e->Width, (unsigned long)e->Height, (unsigned long)e->FrameBytes);
        }
    }
    CHECK(ok, "raw: each entry's format, source, bits, size and bytes in the camera's order");
    e = &t.Entry[0];
    CHECK(e->SourceBytes == 460800UL && e->Format == 0 && e->Frame == 0 && e->MinInterval == 666666UL &&
          e->MaxInterval == 2000000UL && e->FormatInterval == 333333UL,
          "raw: the RGB24 entry names the NV12 frame it is made from, its intervals the frame's");
    CHECK(t.Entry[4].Format == 1 && t.Entry[4].Frame == 0 && t.Entry[7].Format == 2,
          "raw: the entries name their format and frame");
    CHECK(RdcuVdFmMatch(&t, WINUSB_FCC_RGB24, 640, 480, 0) == 0, "raw: the one RGB24 640 by 480 entry");
    CHECK(RdcuVdFmMatch(&t, WINUSB_FCC_NV12, 320, 240, 115200UL) == 3, "raw: the NV12 entry matched");
    CHECK(RdcuVdFmMatch(&t, WINUSB_FCC_GREY, 80, 60, 0) == 9, "raw: the Y800 entry matched");
    CHECK(RdcuVdFmMatch(&t, WINUSB_FCC_I420, 4, 4, 24UL) == 13, "raw: the I420 entry matched");
    CHECK(RdcuVdFmMatch(&t, WINUSB_FCC_UYVY, 8, 2, 31UL) == -1, "raw: a UYVY size not the entry's");
    CHECK(RdcuVdFmStageBytes(&t) == 614400UL, "raw: the stage sized to the YUY2 frame, the largest");

    /* Y800 first: its frame of a size a later colour format has makes no
       RGB24 entry; the colour format's does, after the Y800 entry */
    CamInit(&c);
    f = AddFmt(&c, WINUSB_FCC_GREY);
    AddFrame(f, 64, 48, 3072UL, 1, iv1);
    f = AddFmt(&c, WINUSB_FCC_YUY2);
    AddFrame(f, 64, 48, 6144UL, 1, iv1);
    CHECK(RdcuVdFmBuild(&c, 0xFFFFFFFFUL, &t) == 3 && t.Entry[0].FourCC == WINUSB_FCC_GREY &&
          t.Entry[1].FourCC == WINUSB_FCC_RGB24 && t.Entry[1].SourceFourCC == WINUSB_FCC_YUY2 &&
          t.Entry[2].FourCC == WINUSB_FCC_YUY2,
          "raw: Y800 then YUY2 of one size: the RGB24 entry from YUY2");

    /* a colour frame of the size past the stage does not keep Y800 from it */
    CHECK(RdcuVdFmBuild(&c, 3072UL, &t) == 2 && t.Entry[0].FourCC == WINUSB_FCC_RGB24 &&
          t.Entry[0].SourceFourCC == WINUSB_FCC_GREY && t.Entry[1].FourCC == WINUSB_FCC_GREY,
          "raw: Y800 makes the RGB24 entry where the colour frame is left out");

    /* two colour formats of one size: the first in the camera's order */
    CamInit(&c);
    f = AddFmt(&c, WINUSB_FCC_UYVY);
    AddFrame(f, 64, 48, 6144UL, 1, iv1);
    f = AddFmt(&c, WINUSB_FCC_I420);
    AddFrame(f, 64, 48, 4608UL, 1, iv1);
    CHECK(RdcuVdFmBuild(&c, 0xFFFFFFFFUL, &t) == 3 && t.Entry[0].SourceFourCC == WINUSB_FCC_UYVY &&
          t.Entry[1].FourCC == WINUSB_FCC_UYVY && t.Entry[2].FourCC == WINUSB_FCC_I420,
          "raw: UYVY then I420 of one size: the RGB24 entry from UYVY");
}

static void TestRefusedRaw(void)
{
    WINUSB_CAMERA c;
    WINUSB_VID_FORMAT *f;
    RDCUVDFM t;

    CamInit(&c);
    f = AddFmt(&c, WINUSB_FCC_NV12);
    AddFrame(f, 4, 3, 18UL, 1, iv1);                        /* odd height */
    AddFrame(f, 3, 2, 9UL, 1, iv1);                         /* odd width */
    AddFrame(f, 4, 2, 16UL, 1, iv1);                        /* size width * height * 2 */
    /* size overflows: its pixels and half again wrap to 2147090438, the
       largest size given, which an unchecked sum would match */
    AddFrame(f, 65534, 65534, 2147090438UL, 1, iv1);
    AddFrame(f, 4, 2, 12UL, 1, iv1);                        /* offered */
    CHECK(RdcuVdFmBuild(&c, 0xFFFFFFFFUL, &t) == 2 && t.Entry[1].FourCC == WINUSB_FCC_NV12 &&
          t.Entry[1].Width == 4 && t.Entry[1].Height == 2, "refused: NV12 only the 4 by 2 frame");

    CamInit(&c);
    f = AddFmt(&c, WINUSB_FCC_I420);
    AddFrame(f, 2, 3, 9UL, 1, iv1);                         /* odd height */
    AddFrame(f, 2, 2, 4UL, 1, iv1);                         /* size width * height */
    AddFrame(f, 2, 2, 6UL, 0, NULL);                        /* no interval */
    AddFrame(f, 2, 2, 6UL, 1, iv1);                         /* offered */
    CHECK(RdcuVdFmBuild(&c, 0xFFFFFFFFUL, &t) == 2 && t.Entry[1].FourCC == WINUSB_FCC_I420,
          "refused: I420 only the 2 by 2 frame");

    CamInit(&c);
    f = AddFmt(&c, WINUSB_FCC_UYVY);
    AddFrame(f, 3, 2, 12UL, 1, iv1);                        /* odd width */
    AddFrame(f, 2, 1, 2UL, 1, iv1);                         /* size width * height */
    AddFrame(f, 2, 1, 4UL, 1, iv1);                         /* offered */
    CHECK(RdcuVdFmBuild(&c, 0xFFFFFFFFUL, &t) == 2 && t.Entry[1].FourCC == WINUSB_FCC_UYVY,
          "refused: UYVY only the 2 by 1 frame");

    CamInit(&c);
    f = AddFmt(&c, WINUSB_FCC_GREY);
    AddFrame(f, 3, 1, 6UL, 1, iv1);                         /* size width * height * 2 */
    AddFrame(f, 0, 1, 0UL, 1, iv1);                         /* width 0 */
    AddFrame(f, 3, 1, 3UL, 1, iv1);                         /* offered, an odd width */
    CHECK(RdcuVdFmBuild(&c, 0xFFFFFFFFUL, &t) == 2 && t.Entry[1].FourCC == WINUSB_FCC_GREY &&
          t.Entry[1].Width == 3 && t.Entry[0].FrameBytes == 12UL,
          "refused: Y800 only the 3 by 1 frame, an odd width allowed");

    /* a Y800 frame whose RGB24 size overflows keeps its own entry */
    CamInit(&c);
    f = AddFmt(&c, WINUSB_FCC_GREY);
    AddFrame(f, 65535, 65535, 4294836225UL, 1, iv1);
    CHECK(RdcuVdFmBuild(&c, 0xFFFFFFFFUL, &t) == 1 && t.Entry[0].FourCC == WINUSB_FCC_GREY,
          "refused: a Y800 frame whose RGB24 size overflows, only its own entry");
}

static UCHAR Out[256];

/* each byte of a converted frame, B, G, R, against the expected */
static int Same(const UCHAR *got, const UCHAR *want, ULONG n)
{
    ULONG i;
    for (i = 0; i < n; i++)
        if (got[i] != want[i]) {
            printf("   byte %lu: %u, expected %u\n", (unsigned long)i, got[i], want[i]);
            return 0;
        }
    return 1;
}

/* The reference pixels, worked by hand from the arithmetic (record 0044,
   section 20.4): Y 81, U 90, V 240 is red (B 0, G 0, R 255); Y 41, U 240,
   V 110 is blue (255, 0, 0); Y 100, U 150, V 100 is (142, 112, 53); Y 16 is
   black, Y 128 with no chroma (130, 130, 130), Y 235 white. */
#define RED   0, 0, 255
#define BLUE  255, 0, 0
#define MID   142, 112, 53

static void TestConvertRaw(void)
{
    /* UYVY 2 by 2: the top row red, the bottom (100, 150, 100) */
    static const UCHAR uyvy[8] = { 90, 81, 240, 81,  150, 100, 100, 100 };
    static const UCHAR uyvyOut[16] = { MID, MID, 0, 0,  RED, RED, 0, 0 };
    /* NV12 4 by 2: red then blue across, both rows */
    static const UCHAR nv12a[12] = { 81, 81, 41, 41,  81, 81, 41, 41,  90, 240, 240, 110 };
    static const UCHAR wideOut[24] = { RED, RED, BLUE, BLUE,  RED, RED, BLUE, BLUE };
    /* NV12 2 by 4: rows 0 and 1 red, rows 2 and 3 blue, a pair of chroma for each two rows */
    static const UCHAR nv12b[12] = { 81, 81, 81, 81, 41, 41, 41, 41,  90, 240,  240, 110 };
    static const UCHAR tallOut[32] = { BLUE, BLUE, 0, 0,  BLUE, BLUE, 0, 0,  RED, RED, 0, 0,  RED, RED, 0, 0 };
    /* I420 4 by 2 and 2 by 4: the U plane, then the V plane */
    static const UCHAR i420a[12] = { 81, 81, 41, 41,  81, 81, 41, 41,  90, 240,  240, 110 };
    static const UCHAR i420b[12] = { 81, 81, 81, 81, 41, 41, 41, 41,  90, 240,  240, 110 };
    /* I420 2 by 2 of the middle colour */
    static const UCHAR i420c[6] = { 100, 100, 100, 100,  150,  100 };
    static const UCHAR midOut[16] = { MID, MID, 0, 0,  MID, MID, 0, 0 };
    /* Y800 3 by 1: black, grey, white, then the row's three bytes of padding */
    static const UCHAR grey[3] = { 16, 128, 235 };
    static const UCHAR greyOut[12] = { 0, 0, 0,  130, 130, 130,  255, 255, 255,  0, 0, 0 };
    /* Y800 1 by 2: the bottom row first */
    static const UCHAR grey2[2] = { 16, 235 };
    static const UCHAR grey2Out[8] = { 255, 255, 255, 0,  0, 0, 0, 0 };
    /* M420 4 by 2 and 2 by 4: a row of interleaved U, V pairs after each pair of Y rows */
    static const UCHAR m420a[12] = { 81, 81, 41, 41,  81, 81, 41, 41,  90, 240,  240, 110 };
    static const UCHAR m420b[12] = { 81, 81, 81, 81,  90, 240,  41, 41, 41, 41,  240, 110 };
    /* M420 2 by 2 of the middle colour */
    static const UCHAR m420c[6] = { 100, 100, 100, 100,  150,  100 };

    memset(Out, 0xCC, sizeof(Out));
    CHECK(RdcuVdFmUyvyToRgb24(uyvy, sizeof(uyvy), Out, sizeof(Out), 2, 2) == 16 && Same(Out, uyvyOut, 16),
          "convert uyvy: U, Y, V, Y, bottom-up, padded");
    memset(Out, 0xCC, sizeof(Out));
    CHECK(RdcuVdFmNv12ToRgb24(nv12a, sizeof(nv12a), Out, sizeof(Out), 4, 2) == 24 && Same(Out, wideOut, 24),
          "convert nv12: a pair of U and V for each two pixels across");
    memset(Out, 0xCC, sizeof(Out));
    CHECK(RdcuVdFmNv12ToRgb24(nv12b, sizeof(nv12b), Out, sizeof(Out), 2, 4) == 32 && Same(Out, tallOut, 32),
          "convert nv12: a row of pairs for each two rows");
    memset(Out, 0xCC, sizeof(Out));
    CHECK(RdcuVdFmI420ToRgb24(i420a, sizeof(i420a), Out, sizeof(Out), 4, 2) == 24 && Same(Out, wideOut, 24),
          "convert i420: the U plane then the V plane, one of each for two pixels across");
    memset(Out, 0xCC, sizeof(Out));
    CHECK(RdcuVdFmI420ToRgb24(i420b, sizeof(i420b), Out, sizeof(Out), 2, 4) == 32 && Same(Out, tallOut, 32),
          "convert i420: one chroma row for each two rows");
    memset(Out, 0xCC, sizeof(Out));
    CHECK(RdcuVdFmI420ToRgb24(i420c, sizeof(i420c), Out, sizeof(Out), 2, 2) == 16 && Same(Out, midOut, 16),
          "convert i420: a colour that no channel clamps");
    /* M420 4 by 2 and 2 by 4: a row of interleaved U, V pairs after each pair of Y rows */
    memset(Out, 0xCC, sizeof(Out));
    CHECK(RdcuVdFmM420ToRgb24(m420a, sizeof(m420a), Out, sizeof(Out), 4, 2) == 24 && Same(Out, wideOut, 24),
          "convert m420: a row of pairs after each pair of Y rows");
    memset(Out, 0xCC, sizeof(Out));
    CHECK(RdcuVdFmM420ToRgb24(m420b, sizeof(m420b), Out, sizeof(Out), 2, 4) == 32 && Same(Out, tallOut, 32),
          "convert m420: each pair of rows with its own chroma row");
    memset(Out, 0xCC, sizeof(Out));
    CHECK(RdcuVdFmM420ToRgb24(m420c, sizeof(m420c), Out, sizeof(Out), 2, 2) == 16 && Same(Out, midOut, 16),
          "convert m420: a colour that no channel clamps");
    memset(Out, 0xCC, sizeof(Out));
    CHECK(RdcuVdFmGreyToRgb24(grey, sizeof(grey), Out, sizeof(Out), 3, 1) == 12 && Same(Out, greyOut, 12),
          "convert y800: grey from Y alone, an odd width padded");
    memset(Out, 0xCC, sizeof(Out));
    CHECK(RdcuVdFmGreyToRgb24(grey2, sizeof(grey2), Out, sizeof(Out), 1, 2) == 8 && Same(Out, grey2Out, 8),
          "convert y800: bottom-up");

    /* the dispatch by the source's four character code */
    memset(Out, 0xCC, sizeof(Out));
    CHECK(RdcuVdFmToRgb24(WINUSB_FCC_NV12, nv12a, sizeof(nv12a), Out, sizeof(Out), 4, 2) == 24 &&
          Same(Out, wideOut, 24), "convert: NV12 by its code");
    CHECK(RdcuVdFmToRgb24(WINUSB_FCC_UYVY, uyvy, sizeof(uyvy), Out, sizeof(Out), 2, 2) == 16 &&
          Same(Out, uyvyOut, 16), "convert: UYVY by its code");
    CHECK(RdcuVdFmToRgb24(WINUSB_FCC_I420, i420c, sizeof(i420c), Out, sizeof(Out), 2, 2) == 16 &&
          Same(Out, midOut, 16), "convert: I420 by its code");
    CHECK(RdcuVdFmToRgb24(WINUSB_FCC_M420, m420c, sizeof(m420c), Out, sizeof(Out), 2, 2) == 16 &&
          Same(Out, midOut, 16), "convert: M420 by its code");
    CHECK(RdcuVdFmToRgb24(WINUSB_FCC_GREY, grey, sizeof(grey), Out, sizeof(Out), 3, 1) == 12 &&
          Same(Out, greyOut, 12), "convert: Y800 by its code");
    CHECK(RdcuVdFmToRgb24(WINUSB_FCC_YUY2, uyvy, sizeof(uyvy), Out, sizeof(Out), 2, 2) == 16,
          "convert: YUY2 by its code");
    CHECK(RdcuVdFmToRgb24(WINUSB_FCC_MJPG, uyvy, sizeof(uyvy), Out, sizeof(Out), 2, 2) == 0 &&
          RdcuVdFmToRgb24(WINUSB_FCC_RGB24, uyvy, sizeof(uyvy), Out, sizeof(Out), 2, 2) == 0,
          "convert: MJPG and RGB24 are not converted");

    /* refused before anything is read or written */
    CHECK(RdcuVdFmUyvyToRgb24(uyvy, sizeof(uyvy), Out, sizeof(Out), 3, 1) == 0, "convert uyvy: an odd width refused");
    CHECK(RdcuVdFmNv12ToRgb24(nv12a, sizeof(nv12a), Out, sizeof(Out), 4, 1) == 0, "convert nv12: an odd height refused");
    CHECK(RdcuVdFmNv12ToRgb24(nv12a, sizeof(nv12a), Out, sizeof(Out), 3, 2) == 0, "convert nv12: an odd width refused");
    CHECK(RdcuVdFmI420ToRgb24(i420a, sizeof(i420a), Out, sizeof(Out), 4, 3) == 0, "convert i420: an odd height refused");
    CHECK(RdcuVdFmM420ToRgb24(m420a, sizeof(m420a), Out, sizeof(Out), 3, 2) == 0, "convert m420: an odd width refused");
    CHECK(RdcuVdFmM420ToRgb24(m420b, sizeof(m420b), Out, sizeof(Out), 2, 3) == 0, "convert m420: an odd height refused");
    CHECK(RdcuVdFmM420ToRgb24(m420a, 11, Out, sizeof(Out), 4, 2) == 0, "convert m420: a source too short refused");
    CHECK(RdcuVdFmM420ToRgb24(m420a, sizeof(m420a), Out, 23, 4, 2) == 0, "convert m420: a read too short refused");
    CHECK(RdcuVdFmUyvyToRgb24(uyvy, 7, Out, sizeof(Out), 2, 2) == 0, "convert uyvy: a source too short refused");
    CHECK(RdcuVdFmNv12ToRgb24(nv12a, 11, Out, sizeof(Out), 4, 2) == 0, "convert nv12: a source too short refused");
    CHECK(RdcuVdFmI420ToRgb24(i420a, 11, Out, sizeof(Out), 4, 2) == 0, "convert i420: a source too short refused");
    CHECK(RdcuVdFmGreyToRgb24(grey, 2, Out, sizeof(Out), 3, 1) == 0, "convert y800: a source too short refused");
    CHECK(RdcuVdFmUyvyToRgb24(uyvy, sizeof(uyvy), Out, 15, 2, 2) == 0, "convert uyvy: a read too short refused");
    CHECK(RdcuVdFmNv12ToRgb24(nv12a, sizeof(nv12a), Out, 23, 4, 2) == 0, "convert nv12: a read too short refused");
    CHECK(RdcuVdFmI420ToRgb24(i420a, sizeof(i420a), Out, 23, 4, 2) == 0, "convert i420: a read too short refused");
    CHECK(RdcuVdFmGreyToRgb24(grey, sizeof(grey), Out, 11, 3, 1) == 0, "convert y800: a read too short refused");
    CHECK(RdcuVdFmNv12ToRgb24(NULL, 0xFFFFFFFFUL, Out, sizeof(Out), 65534, 65534) == 0,
          "convert nv12: a size whose chroma overflows refused");
    /* 0x55555556 by 1: Y800's bytes fit, but the RGB24 row wraps into the
       stride 4, which a four-byte read would pass */
    CHECK(RdcuVdFmGreyToRgb24(NULL, 0x55555556UL, Out, 4, 0x55555556UL, 1) == 0,
          "convert y800: a width whose RGB24 row overflows refused");
}

/* M420 offered natively and as RGB24, under NV12's and I420's rules (record
   0044, section 22; question 1115) */
static void TestM420(void)
{
    WINUSB_CAMERA c;
    WINUSB_VID_FORMAT *f;
    RDCUVDFM t;

    CamInit(&c);
    f = AddFmt(&c, WINUSB_FCC_M420);
    AddFrame(f, 4, 2, 12UL, 1, iv1);
    CHECK(RdcuVdFmBuild(&c, 0xFFFFFFFFUL, &t) == 2, "m420: RGB24 and M420");
    CHECK(t.Entry[0].FourCC == WINUSB_FCC_RGB24 && t.Entry[0].SourceFourCC == WINUSB_FCC_M420 &&
          t.Entry[0].FrameBytes == 12UL * 2, "m420: the RGB24 entry from M420");
    CHECK(t.Entry[1].FourCC == WINUSB_FCC_M420 && t.Entry[1].BitsPerPixel == 12 && t.Entry[1].FrameBytes == 12UL,
          "m420: the M420 entry, 12 bits");

    CamInit(&c);
    f = AddFmt(&c, WINUSB_FCC_M420);
    AddFrame(f, 3, 2, 9UL, 1, iv1);                         /* odd width */
    AddFrame(f, 4, 3, 18UL, 1, iv1);                        /* odd height */
    AddFrame(f, 4, 2, 16UL, 1, iv1);                        /* size width * height * 2 */
    AddFrame(f, 65534, 65534, 2147090438UL, 1, iv1);        /* the size overflows */
    AddFrame(f, 4, 2, 12UL, 1, iv1);                        /* offered */
    CHECK(RdcuVdFmBuild(&c, 0xFFFFFFFFUL, &t) == 2 && t.Entry[1].FourCC == WINUSB_FCC_M420 &&
          t.Entry[1].Width == 4 && t.Entry[1].Height == 2, "m420: only the 4 by 2 frame offered");
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuvdtfBody)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    TestBuild();
    TestRefused();
    TestStage();
    TestRgbOverflow();
    TestBound();
    TestMatch();
    TestConvert();
    TestBuildRaw();
    TestRefusedRaw();
    TestConvertRaw();
    TestM420();
    printf("rdcuvdtf: %d checks, %d failures\n", Checks, Fails);
    return Fails ? 1 : 0;
}
