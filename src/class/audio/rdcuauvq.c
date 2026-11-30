/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * See rdcuauvq.h.
 *
 * The rows are facts read in WINUSB 1.4-pre: src/nt/src/usbaudio.c (its
 * VolQuirks) and src/nt/src/uaquirk.h (the linear-volume flags, the dB ranges
 * of its mixer maps), which name Linux's sound/usb/mixer.c, quirks.c and
 * mixer_maps.c as where they read them. No function body of either is here.
 */
#include "rdcuauvq.h"

#define MINIMUM 1       /* the range's bottom is A */
#define MAXIF 2         /* the top is B when the bottom said is A */
#define BOTH 3          /* A to B */
#define BYTES 4         /* the bottom is in 1/256 of the unit; the top is 0 */
#define LINEAR 5        /* the values are an amplitude, not dB */
#define DB 6            /* the values run from A to B, in 1/100 dB, evenly */
#define PLAY 1
#define RECORD 2

static const struct {
    unsigned short Vid, Pid;
    unsigned char Unit, Directions, Kind;       /* Unit 0: any */
    int A, B;
} rows[] = {
    { 0x0d8c, 0x0103, 0, PLAY, MINIMUM, -256, 0 },
    { 0x0471, 0x0101, 0, PLAY, MAXIF, -15616, -256 },
    { 0x0471, 0x0104, 0, PLAY, MAXIF, -15616, -256 },
    { 0x0471, 0x0105, 0, PLAY, MAXIF, -15616, -256 },
    { 0x0672, 0x1041, 0, PLAY, MAXIF, -15616, -256 },
    { 0x0495, 0x3042, 0, PLAY | RECORD, BYTES, 0, 0 },
    { 0x0e6f, 0x024a, 0, PLAY, MINIMUM, -2560, 0 },
    { 0x0e6f, 0x0249, 0, PLAY, MINIMUM, -2560, 0 },
    { 0x3302, 0x12db, 0, PLAY, MINIMUM, -14208, 0 },
    { 0x12d1, 0x3a07, 0, PLAY, MINIMUM, -11264, 0 },
    { 0x31b2, 0x0111, 0, PLAY, MINIMUM, -10880, 0 },
    { 0x046d, 0x09a4, 0, RECORD, BOTH, 6080, 8768 },
    { 0x05fc, 0x0231, 0, PLAY | RECORD, LINEAR, -15360, 0 },
    { 0x84ef, 0x0082, 0, PLAY | RECORD, LINEAR, -15360, 0 },
    { 0x041e, 0x3010, 10, PLAY | RECORD, DB, -1781, 618 },
    { 0x041e, 0x3010, 11, PLAY | RECORD, DB, -1781, 618 },
    { 0x041e, 0x3010, 13, PLAY | RECORD, DB, -4781, 0 },
    { 0x041e, 0x3010, 14, PLAY | RECORD, DB, -4781, 0 },
    { 0x05a7, 0x1020, 3, PLAY | RECORD, DB, -5006, -6 },
    { 0x05a7, 0x40fa, 2, PLAY | RECORD, DB, -8283, 0 },
    { 0x1532, 0x0552, 2, PLAY | RECORD, DB, -6562, 0 },
    { 0x1395, 0x0025, 9, PLAY | RECORD, DB, -9500, 0 },
    { 0x045e, 0x083c, 9, PLAY | RECORD, DB, -3225, 0 }
};
#define ROWS (sizeof(rows) / sizeof(rows[0]))

static int Word(const unsigned char *p)
{
    unsigned int v = (unsigned int)p[0] | ((unsigned int)p[1] << 8);
    return v & 0x8000u ? (int)v - 65536 : (int)v;
}

static void PutWord(unsigned char *p, int v)
{
    p[0] = (unsigned char)(unsigned int)v;
    p[1] = (unsigned char)((unsigned int)v >> 8);
}

static unsigned int Row(const UAC_VQ *q, unsigned int unit)
{
    unsigned int i;
    for (i = 0; i < ROWS; i++)
        if (rows[i].Vid == q->Vid && rows[i].Pid == q->Pid && (!rows[i].Unit || rows[i].Unit == unit) &&
            (rows[i].Directions & (q->Capture ? RECORD : PLAY))) return i;
    return ROWS;
}

int RdcuUacVqInit(UAC_VQ *q, unsigned int vid, unsigned int pid, int capture, unsigned int version,
                  UAC_VQ_FEATURE feature, void *context)
{
    unsigned int i;
    q->Feature = feature; q->Context = context;
    q->Vid = vid; q->Pid = pid; q->Capture = capture != 0; q->Version = version;
    q->Count = 0;
    for (i = 0; i < ROWS; i++)
        if (rows[i].Vid == vid && rows[i].Pid == pid && (rows[i].Directions & (capture ? RECORD : PLAY))) return 1;
    return 0;
}

/* The device's own range, corrected by the row: unchanged when the correction
 * would turn it over. */
static void Correct(unsigned int row, int *min, int *max)
{
    int lo = *min, hi = *max;
    switch (rows[row].Kind) {
    case MINIMUM: lo = rows[row].A; break;
    case MAXIF: if (lo == rows[row].A) hi = rows[row].B; break;
    case BOTH: lo = rows[row].A; hi = rows[row].B; break;
    case BYTES: lo = (lo < 0 ? lo - 255 : lo) / 256; hi = 0; break;
    default: break;
    }
    if (lo <= hi) { *min = lo; *max = hi; }
}

static int Scaled(unsigned int row) { return rows[row].Kind == LINEAR || rows[row].Kind == DB; }

/* What a scaled control runs from and to, in 1/256 dB. */
static int Bottom(unsigned int row) { return rows[row].Kind == DB ? rows[row].A * 256 / 100 : rows[row].A; }
static int Upper(unsigned int row) { return rows[row].Kind == DB ? rows[row].B * 256 / 100 : rows[row].B; }

static void Keep(UAC_VQ *q, unsigned int unit, unsigned long channel, int min, int max)
{
    unsigned int i;
    for (i = 0; i < q->Count; i++)
        if (q->Held[i].Unit == unit && q->Held[i].Channel == channel) break;
    if (i == UAC_VQ_HELD) return;
    if (i == q->Count) q->Count++;
    q->Held[i].Unit = (UAC_BYTE)unit; q->Held[i].Channel = (UAC_BYTE)channel;
    q->Held[i].Min = min; q->Held[i].Max = max;
}

/* The corrected range of a control, kept or read: 0, or the hook's failure. */
static long Learn(UAC_VQ *q, unsigned int row, UAC_BYTE unit, unsigned long channel, int *min, int *max)
{
    unsigned char b[8];
    unsigned long got = 0;
    unsigned int i;
    long s;
    for (i = 0; i < q->Count; i++)
        if (q->Held[i].Unit == unit && q->Held[i].Channel == channel) {
            *min = q->Held[i].Min; *max = q->Held[i].Max;
            return 0;
        }
    if (q->Version == 1) {
        s = q->Feature(q->Context, unit, 2, channel, 1, 0x82, b + 2, 2, 0);
        if (s >= 0) s = q->Feature(q->Context, unit, 2, channel, 1, 0x83, b + 4, 2, 0);
        if (s < 0) return s;
    } else {
        s = q->Feature(q->Context, unit, 2, channel, 1, UAC_CTL_RANGE_ATTRIBUTE, b, 8, &got);
        if (s < 0) return s;
        if (got < 8) return -1;
        /* Several subranges: not the device the row is about, as in Range;
         * kept as one point, so its values pass as they are. */
        if (b[0] != 1 || b[1]) {
            *min = *max = 0;
            Keep(q, unit, channel, 0, 0);
            return 0;
        }
    }
    *min = Word(b + 2); *max = Word(b + 4);
    Correct(row, min, max);
    if (*min > *max) return -1;
    Keep(q, unit, channel, *min, *max);
    return 0;
}

/* 1/256 dB to the device's value. */
static int ToRaw(unsigned int row, int value, int min, int max)
{
    int lo = Bottom(row), hi = Upper(row);
    unsigned int span = (unsigned int)(max - min), part;
    if (value <= lo) return min;
    if (value >= hi) return max;
    if (rows[row].Kind == LINEAR) {
        /* At most 65535 * 32768 + 16384: within 32 bits. */
        part = (span * (unsigned int)(RdcuUacVolGain((long)value * 256) >> 1) + 16384u) >> 15;
    } else {
        /* At most 65535 * 24320, and half of the divisor. */
        part = (span * (unsigned int)(value - lo) + (unsigned int)(hi - lo) / 2) / (unsigned int)(hi - lo);
    }
    return min + (int)part;
}

/* The device's value to 1/256 dB. */
static int FromRaw(unsigned int row, int raw, int min, int max)
{
    int lo = Bottom(row), hi = Upper(row), mid;
    unsigned int span = (unsigned int)(max - min), part;
    if (raw <= min && min < max) return lo;
    if (raw >= max) return hi;
    part = (unsigned int)(raw - min);
    if (rows[row].Kind == DB)
        return lo + (int)((part * (unsigned int)(hi - lo) + span / 2) / span);
    /* The lowest level whose amplitude is at least this one. */
    part = part * 65536u / span;
    while (lo < hi) {
        mid = lo + (hi - lo) / 2;
        if (RdcuUacVolGain((long)mid * 256) >= part) hi = mid;
        else lo = mid + 1;
    }
    return lo;
}

/* A RANGE answer of one subrange, in place; another is left as it is: it is
 * not the device the row is about, and the control is kept as one point, as
 * Learn keeps it, so its values pass as they are. */
static void Range(UAC_VQ *q, unsigned int row, UAC_BYTE unit, unsigned long channel, unsigned char *b,
                  unsigned long n)
{
    int min, max, res;
    if (n < 8) return;
    if (b[0] != 1 || b[1]) { Keep(q, unit, channel, 0, 0); return; }
    min = Word(b + 2); max = Word(b + 4); res = Word(b + 6);
    if (min > max) return;
    Correct(row, &min, &max);
    Keep(q, unit, channel, min, max);
    if (Scaled(row)) {
        if (min == max) return;
        min = Bottom(row); max = Upper(row); res = 1;
    }
    if (res > max - min) res = max - min;
    PutWord(b + 2, min); PutWord(b + 4, max); PutWord(b + 6, res);
}

long RdcuUacVqFeature(void *context, UAC_BYTE unit, unsigned long selector, unsigned long channel, int read,
                      unsigned long attribute, void *bytes, unsigned long size, unsigned long *got)
{
    UAC_VQ *q = (UAC_VQ *)context;
    unsigned char *b = (unsigned char *)bytes, w[2];
    unsigned int row = selector == 2 ? Row(q, unit) : ROWS;
    int min, max;
    long s;
    if (row != ROWS && q->Version == 1 && read && size == 2 && attribute >= 0x82 && attribute <= 0x84) {
        s = Learn(q, row, unit, channel, &min, &max);
        if (s < 0) return s;
        if (Scaled(row) && min < max) { min = Bottom(row); max = Upper(row); }
        if (attribute == 0x84) {
            s = q->Feature(q->Context, unit, selector, channel, read, attribute, bytes, size, got);
            if (s < 0) return s;
            if (Scaled(row) && min < max) PutWord(b, 1);
            else if (Word(b) > max - min) PutWord(b, max - min);
            return s;
        }
        PutWord(b, attribute == 0x82 ? min : max);
        if (got) *got = 2;
        return 0;
    }
    if (row != ROWS && q->Version != 1 && read && attribute == UAC_CTL_RANGE_ATTRIBUTE) {
        unsigned long n = size;
        s = q->Feature(q->Context, unit, selector, channel, read, attribute, bytes, size, got);
        if (got) n = *got;
        if (s >= 0) Range(q, row, unit, channel, b, n <= size ? n : size);
        return s;
    }
    if (row != ROWS && Scaled(row) && attribute == UAC_CTL_CUR && size == 2) {
        s = Learn(q, row, unit, channel, &min, &max);
        if (s < 0) return s;
        if (min == max) return q->Feature(q->Context, unit, selector, channel, read, attribute, bytes, size, got);
        if (!read) {
            PutWord(w, ToRaw(row, Word(b), min, max));
            return q->Feature(q->Context, unit, selector, channel, read, attribute, w, size, got);
        }
        s = q->Feature(q->Context, unit, selector, channel, read, attribute, bytes, size, got);
        if (s >= 0 && (!got || *got == 2)) PutWord(b, FromRaw(row, Word(b), min, max));
        return s;
    }
    return q->Feature(q->Context, unit, selector, channel, read, attribute, bytes, size, got);
}
