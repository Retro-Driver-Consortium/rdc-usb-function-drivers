/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <string.h>
#include "rdcuvwjp.h"

#define SOI 0xff, 0xd8
#define SOS 0xff, 0xda, 0, 8, 1, 1, 0, 0, 63, 0
#define EOI 0xff, 0xd9
#define DHT 0xff, 0xc4, 0, 20, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0

/* APP payload includes a false DHT. Entropy includes FF00 followed by C4
 * and a restart marker, then fill bytes ahead of EOI.
 */
static const unsigned char missing[] = {
    SOI, 0xff, 0xff, 0xe0, 0, 5, 0xff, 0xc4, 0,
    SOS, 0x12, 0xff, 0, 0xc4, 0xff, 0xd0, 0x34, 0xff, EOI
};
static const unsigned char dnl[] = {
    SOI, SOS, 0x12, 0xff, 0xdc, 0, 4, 0, 16, 0x34, 0xff, 0, EOI
};
static const unsigned char badDnl[] = { SOI, SOS, 0x12, 0xff, 0xdc, 0, 3, 0, EOI };
/* One DC table alone must still suppress insertion. */
static const unsigned char partial[] = { SOI, DHT, SOS, 0x12, EOI };
static const unsigned char later[] = { SOI, SOS, 0x11, 0xff, DHT, SOS, 0x22, EOI };
static const unsigned char noSoi[] = { SOS, 0x12, EOI };
static const unsigned char noSos[] = { SOI, DHT, EOI };
static const unsigned char badLength[] = { SOI, 0xff, 0xe0, 0, 1, SOS, EOI };
static const unsigned char badSos[] = { SOI, 0xff, 0xda, 0, 3, 1, EOI };
static unsigned char output[sizeof(missing) + RDCUVW_JPEG_DHT_BYTES];
static unsigned int checks, failures;

static void Check(int ok, const char *name)
{
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL: %s\n", name);
    }
}

static void TestSnapshots(void)
{
    static const struct {
        const char *name;
        RDCUVW_SNAPSHOT_INPUT input;
        RDCUVW_SNAPSHOT_OUTCOME expected;
    } cases[] = {
        /* Input: RGB, MJPEG, grabbed, saved, readable, saved/sidecar/decoded bytes.
         * Outcome: try sidecar, try decode, missing required JPEG, BMP bytes, error.
         */
        { "RGB BMP saved", {1, 0, 1, 1, 1, 100, 0, 0}, {0, 0, 0, 100, NULL} },
        { "RGB grab failed", {1, 0, 0, 0, 0, 0, 0, 0}, {0, 0, 0, 0, "Frame grab failed"} },
        { "RGB save failed", {1, 0, 1, 0, 0, 0, 0, 0}, {0, 0, 0, 0, "BMP save failed"} },
        { "saved BMP unreadable", {1, 0, 1, 1, 0, 0, 0, 0}, {0, 0, 0, 0, "BMP saved but not readable"} },
        { "readable BMP size unavailable", {1, 0, 1, 1, 1, 0, 0, 0},
          {0, 0, 0, 0, "BMP saved; unable to read its size"} },
        { "MJPEG needs sidecar even with BMP", {0, 1, 1, 1, 1, 100, 0, 0},
          {1, 0, 1, 100, NULL} },
        { "MJPEG sidecar preserves current BMP", {0, 1, 1, 1, 1, 100, 50, 0},
          {1, 0, 0, 100, NULL} },
        { "MJPEG sidecar preserves stale BMP after save failure", {0, 1, 1, 0, 1, 100, 50, 0},
          {1, 0, 0, 0, "BMP save failed"} },
        { "MJPEG sidecar preserves stale BMP after grab failure", {0, 1, 0, 0, 1, 100, 50, 0},
          {1, 0, 0, 0, "Frame grab failed"} },
        { "MJPEG unreadable BMP is eligible for decode", {0, 1, 1, 1, 0, 0, 50, 0},
          {1, 1, 0, 0, "BMP saved but not readable"} },
        { "MJPEG decoded BMP is reported saved", {0, 1, 1, 0, 0, 0, 50, 120},
          {1, 1, 0, 120, NULL} },
        { "MJPEG no decode without sidecar", {0, 1, 1, 0, 0, 0, 0, 0},
          {1, 0, 1, 0, "BMP save failed"} },
        { "other compression needs no sidecar with BMP", {0, 0, 1, 1, 1, 100, 0, 0},
          {0, 0, 0, 100, NULL} },
        { "other compression may recover from JPEG", {0, 0, 1, 1, 0, 0, 50, 120},
          {1, 1, 0, 120, NULL} },
        { "other compression does not require JPEG", {0, 0, 1, 0, 0, 0, 0, 0},
          {1, 0, 0, 0, "BMP save failed"} }
    };
    unsigned int i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        RDCUVW_SNAPSHOT_OUTCOME got;
        const RDCUVW_SNAPSHOT_OUTCOME *want = &cases[i].expected;
        RdcuVwSnapshot(&cases[i].input, &got);
        Check(got.trySidecar == want->trySidecar && got.tryDecode == want->tryDecode &&
              got.jpegRequiredMissing == want->jpegRequiredMissing && got.bmpBytes == want->bmpBytes &&
              (want->bmpError ? got.bmpError && !strcmp(got.bmpError, want->bmpError) :
                               !got.bmpError),
              cases[i].name);
    }
}

int main(void)
{
    unsigned long i, hash = 2166136261UL;
    Check(RdcuVwJpeg(missing, sizeof(missing), output, sizeof(output)) == sizeof(output),
          "insert DHT at exact capacity");
    Check(!memcmp(output, missing, 2) &&
          !memcmp(output + 2 + RDCUVW_JPEG_DHT_BYTES, missing + 2, sizeof(missing) - 2),
          "keep original bytes with DHT after SOI");
    for (i = 2; i < 2 + RDCUVW_JPEG_DHT_BYTES; i++)
        hash = ((hash ^ output[i]) * 16777619UL) & 0xffffffffUL;
    Check(hash == 0x0609c46bUL, "DHT segment matches Annex K tables");
    Check(RdcuVwJpeg(output, sizeof(output), NULL, 0) == 0, "null output");
    Check(!RdcuVwJpeg(missing, sizeof(missing), output, sizeof(output) - 1),
          "insertion needs all its space");
    Check(RdcuVwJpeg(partial, sizeof(partial), output, sizeof(partial)) == sizeof(partial) &&
          !memcmp(output, partial, sizeof(partial)), "preserve a partial DHT");
    Check(RdcuVwJpeg(dnl, sizeof(dnl), output, sizeof(output)) ==
          sizeof(dnl) + RDCUVW_JPEG_DHT_BYTES &&
          !memcmp(output + 2 + RDCUVW_JPEG_DHT_BYTES, dnl + 2, sizeof(dnl) - 2),
          "continue scanning entropy after DNL and insert DHT");
    Check(!RdcuVwJpeg(badDnl, sizeof(badDnl), output, sizeof(output)),
          "reject a DNL with the wrong length");
    Check(RdcuVwJpeg(later, sizeof(later), output, sizeof(later)) == sizeof(later) &&
          !memcmp(output, later, sizeof(later)), "preserve DHT between scans");
    for (i = 0; i < sizeof(missing); i++)
        Check(!RdcuVwJpeg(missing, i, output, sizeof(output)), "reject truncated frame");
    Check(!RdcuVwJpeg(noSoi, sizeof(noSoi), output, sizeof(output)), "require SOI");
    Check(!RdcuVwJpeg(noSos, sizeof(noSos), output, sizeof(output)), "require SOS");
    Check(!RdcuVwJpeg(badLength, sizeof(badLength), output, sizeof(output)), "reject short segment");
    Check(!RdcuVwJpeg(badSos, sizeof(badSos), output, sizeof(output)), "reject short SOS");
    TestSnapshots();
    printf("viewer JPEG and snapshot: %u checks, %u failures\n", checks, failures);
    return failures != 0;
}
