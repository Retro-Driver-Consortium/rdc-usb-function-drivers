/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUVWJP_H
#define RDCUVWJP_H

#define RDCUVW_JPEG_DHT_BYTES 420

/* Copy a JPEG, supplying Annex K tables if there is no DHT. Source and
 * destination must be distinct. Return bytes written, or 0 for malformed
 * marker framing, incomplete input or insufficient output space.
 */
unsigned long RdcuVwJpeg(const unsigned char *source, unsigned long bytes,
                         unsigned char *output, unsigned long capacity);

typedef struct {
    int rgb, mjpeg;
    int grabbed, saved, readable;
    unsigned long savedBytes, jpegBytes, decodedBytes;
} RDCUVW_SNAPSHOT_INPUT;

typedef struct {
    int trySidecar, tryDecode, jpegRequiredMissing;
    unsigned long bmpBytes;
    const char *bmpError;
} RDCUVW_SNAPSHOT_OUTCOME;

/* Evaluate as I/O results become available, with pending byte counts at 0.
 * A readable BMP at the target may predate this capture.
 */
void RdcuVwSnapshot(const RDCUVW_SNAPSHOT_INPUT *input,
                    RDCUVW_SNAPSHOT_OUTCOME *outcome);

#endif
