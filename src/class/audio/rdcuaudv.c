/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * See rdcuaudv.h. From USB Audio 1.0 (4.3.1, A.3) and 2.0 (4.7.1, A.6): the
 * AudioControl interface's class 01, subclass 01 and protocol.
 */
#include "rdcuaudv.h"

/* wTotalLength when every descriptor is framed; 0 otherwise. */
static unsigned int Framed(const UAC_BYTE *b, unsigned int size)
{
    unsigned int off, n, end;
    if (!b || size < 9 || b[0] != 9 || b[1] != 2) return 0;
    end = b[2] | ((unsigned int)b[3] << 8);
    if (end < 9 || end > size) return 0;
    for (off = 9; off < end; off += n) {
        if (end - off < 2) return 0;
        n = b[off];
        if (n < 2 || n > end - off || (b[off + 1] == 4 && n < 9)) return 0;
    }
    return end;
}

static unsigned int OfControl(const UAC_BYTE *p)
{
    if (p[1] != 4 || p[3] || p[5] != 1 || p[6] != 1) return 0;
    return p[7] == 0x00 ? 1 : p[7] == 0x20 ? 2 : p[7] == 0x30 ? 3 : 0;
}

unsigned int RdcuUacVersion(const UAC_BYTE *b, unsigned int size, unsigned int first)
{
    unsigned int off, end = Framed(b, size);
    if (!end) return 0;
    for (off = 9; off < end; off += b[off])
        if (b[off + 1] == 4 && b[off + 2] == first && !b[off + 3]) return OfControl(b + off);
    return 0;
}

int RdcuUacFirst(const UAC_BYTE *b, unsigned int size, unsigned int *first)
{
    unsigned int off, end = Framed(b, size), v;
    if (!first) return UAC_BAD_DESCRIPTOR;
    *first = 256;
    if (!end) return UAC_BAD_DESCRIPTOR;
    for (off = 9; off < end; off += b[off]) {
        v = OfControl(b + off);
        if (v == 1 || v == 2) { *first = b[off + 2]; return UAC_OK; }
    }
    return UAC_NO_AUDIO;
}

int RdcuUacOpen(const UAC_BYTE *b, unsigned int size, unsigned int first, int highSpeed,
                UAC1_DESC *work, UAC_DESC *desc)
{
    unsigned int control, count;
    int rc;
    if (!work || !desc) return UAC_BAD_DESCRIPTOR;
    if (!Framed(b, size)) return UAC_BAD_DESCRIPTOR;
    switch (RdcuUacVersion(b, size, first)) {
    case 1:
        rc = RdcuUac1Parse(b, size, first, highSpeed, work);
        if (rc == UAC1_OK) rc = RdcuUac1Model(work, highSpeed, desc);
        return rc == UAC1_OK ? UAC_OK : rc == UAC1_NO_AUDIO ? UAC_NO_AUDIO : UAC_BAD_DESCRIPTOR;
    case 2:
        rc = RdcuUacFunction(b, size, first, &control, &count);
        return rc != UAC_OK ? rc : RdcuUacParse(b, size, control, first, count, desc);
    default:
        return UAC_NO_AUDIO;
    }
}
