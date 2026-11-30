/*
 * rdcuclut.c - the helpers of rdcuclut.h.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "rdcuclut.h"

#define UT_DT_INTERFACE     4       /* USB 2.0 Table 9-5 */

ULONG RdcuClUtLevel = RDCUCL_UT_INFO;

/* ------------------------------------------------------------------ */
/* Memory and byte order                                              */
/* ------------------------------------------------------------------ */

void RdcuClUtCopy(PVOID to, const void *from, ULONG length)
{
    UCHAR *t = (UCHAR *)to;
    const UCHAR *f = (const UCHAR *)from;
    ULONG i;

    for (i = 0; i < length; i++) {
        t[i] = f[i];
    }
}

void RdcuClUtSet(PVOID to, UCHAR value, ULONG length)
{
    UCHAR *t = (UCHAR *)to;
    ULONG i;

    for (i = 0; i < length; i++) {
        t[i] = value;
    }
}

int RdcuClUtCompare(const void *a, const void *b, ULONG length)
{
    const UCHAR *x = (const UCHAR *)a;
    const UCHAR *y = (const UCHAR *)b;
    ULONG i;

    for (i = 0; i < length; i++) {
        if (x[i] != y[i]) {
            return (int)x[i] - (int)y[i];
        }
    }
    return 0;
}

USHORT RdcuClUtGet16(const void *p)
{
    const UCHAR *b = (const UCHAR *)p;

    return (USHORT)(b[0] | (b[1] << 8));
}

ULONG RdcuClUtGet32(const void *p)
{
    const UCHAR *b = (const UCHAR *)p;

    return (ULONG)RdcuClUtGet16(b) | ((ULONG)RdcuClUtGet16(b + 2) << 16);
}

USHORT RdcuClUtGetBe16(const void *p)
{
    const UCHAR *b = (const UCHAR *)p;

    return (USHORT)((b[0] << 8) | b[1]);
}

ULONG RdcuClUtGetBe32(const void *p)
{
    const UCHAR *b = (const UCHAR *)p;

    return ((ULONG)RdcuClUtGetBe16(b) << 16) | (ULONG)RdcuClUtGetBe16(b + 2);
}

void RdcuClUtPut16(PVOID p, USHORT value)
{
    UCHAR *b = (UCHAR *)p;

    b[0] = (UCHAR)(value & 0xFF);
    b[1] = (UCHAR)(value >> 8);
}

void RdcuClUtPut32(PVOID p, ULONG value)
{
    UCHAR *b = (UCHAR *)p;

    RdcuClUtPut16(b, (USHORT)(value & 0xFFFF));
    RdcuClUtPut16(b + 2, (USHORT)(value >> 16));
}

void RdcuClUtPutBe16(PVOID p, USHORT value)
{
    UCHAR *b = (UCHAR *)p;

    b[0] = (UCHAR)(value >> 8);
    b[1] = (UCHAR)(value & 0xFF);
}

void RdcuClUtPutBe32(PVOID p, ULONG value)
{
    UCHAR *b = (UCHAR *)p;

    RdcuClUtPutBe16(b, (USHORT)(value >> 16));
    RdcuClUtPutBe16(b + 2, (USHORT)(value & 0xFFFF));
}

/* ------------------------------------------------------------------ */
/* Descriptors                                                        */
/* ------------------------------------------------------------------ */

const UCHAR *RdcuClUtNextDesc(const UCHAR *cur, const UCHAR *end)
{
    ULONG left;
    ULONG length;

    if (cur == NULL || cur >= end) {
        return NULL;
    }
    left = (ULONG)(end - cur);
    length = cur[0];
    if (length < 2 || left < length + 2) {
        return NULL;
    }
    cur += length;
    left -= length;
    if (cur[0] < 2 || cur[0] > left) {
        return NULL;
    }
    return cur;
}

const UCHAR *RdcuClUtFindDesc(const UCHAR *start, const UCHAR *end, UCHAR type)
{
    const UCHAR *d = start;

    while ((d = RdcuClUtNextDesc(d, end)) != NULL) {
        if (d[1] == type) {
            return d;
        }
        if (d[1] == UT_DT_INTERFACE) {
            return NULL;
        }
    }
    return NULL;
}

/* ------------------------------------------------------------------ */
/* Formatting and the log                                              */
/* ------------------------------------------------------------------ */

typedef struct UtOut {
    char   *Buf;
    int     Room;       /* characters, the end not counted */
    int     At;
} UT_OUT;

static void UtPut(UT_OUT *o, char c)
{
    if (o->At < o->Room) {
        o->Buf[o->At++] = c;
    }
}

/* One field: sign, then text of len characters, to width, filled with
   zeros after the sign or with spaces before it. */
static void UtField(UT_OUT *o, char sign, const char *text, int len, int width, int zero)
{
    int fill = width - len - (sign != 0 ? 1 : 0);

    if (sign != 0 && zero) {
        UtPut(o, sign);
    }
    for (; fill > 0; fill--) {
        UtPut(o, (char)(zero ? '0' : ' '));
    }
    if (sign != 0 && !zero) {
        UtPut(o, sign);
    }
    for (; len > 0; len--) {
        UtPut(o, *text++);
    }
}

#define UT_DIGITS   20      /* at least 16, a pointer of 8 bytes in hex */

/* v's digits at the end of t, the first of them returned. */
static char *UtDigits(char *t, ULONG v, ULONG base, const char *digits)
{
    char *p = t + UT_DIGITS;

    do {
        *--p = digits[v % base];
        v /= base;
    } while (v != 0);
    return p;
}

int RdcuClUtFormatV(char *buf, int size, const char *fmt, va_list ap)
{
    static const char lower[] = "0123456789abcdef";
    static const char upper[] = "0123456789ABCDEF";
    UT_OUT o;
    char t[UT_DIGITS];
    char *p;
    const char *s;
    char c;
    char sign;
    int width, zero, len;
    ULONG v;
    void *pv;
    const UCHAR *pb;
    ULONG i;

    if (size <= 0) {
        return 0;
    }
    o.Buf = buf;
    o.Room = size - 1;
    o.At = 0;
    while (*fmt != 0) {
        c = *fmt++;
        if (c != '%') {
            UtPut(&o, c);
            continue;
        }
        zero = 0;
        width = 0;
        sign = 0;
        if (*fmt == '0') {
            zero = 1;
            fmt++;
        }
        while (*fmt >= '0' && *fmt <= '9') {
            if (width < 1000) {
                width = width * 10 + (*fmt - '0');
            }
            fmt++;
        }
        if (*fmt == 'l') {
            fmt++;
        }
        if (*fmt == 0) {
            break;          /* a format cut short */
        }
        c = *fmt++;
        switch (c) {
        case 'd':
        case 'u':
        case 'x':
        case 'X':
            v = va_arg(ap, ULONG);
            if (c == 'd' && (LONG)v < 0) {
                sign = '-';
                v = 0UL - v;
            }
            p = UtDigits(t, v, c == 'd' || c == 'u' ? 10 : 16, c == 'X' ? upper : lower);
            UtField(&o, sign, p, (int)(t + UT_DIGITS - p), width, zero);
            break;
        case 'p':
            /* the bytes of the pointer, the last the most significant on
               the little-endian processors the cores are built for; at
               its full width, 8 or 16 digits */
            pv = va_arg(ap, void *);
            pb = (const UCHAR *)&pv;
            for (len = 0, i = sizeof(pv); i > 0; i--) {
                t[len++] = lower[pb[i - 1] >> 4];
                t[len++] = lower[pb[i - 1] & 15];
            }
            UtField(&o, 0, t, len, 0, 0);
            break;
        case 's':
            s = va_arg(ap, const char *);
            if (s == NULL) {
                s = "(null)";
            }
            for (len = 0; s[len] != 0; len++) {
            }
            UtField(&o, 0, s, len, width, 0);
            break;
        case 'c':
            t[0] = (char)va_arg(ap, int);
            UtField(&o, 0, t, 1, width, 0);
            break;
        case '%':
            UtPut(&o, '%');
            break;
        default:
            UtPut(&o, '?');
            break;
        }
    }
    buf[o.At] = 0;
    return o.At;
}

int RdcuClUtFormat(char *buf, int size, const char *fmt, ...)
{
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = RdcuClUtFormatV(buf, size, fmt, ap);
    va_end(ap);
    return n;
}

void RdcuClUtLog(ULONG level, const char *fmt, ...)
{
    char line[RDCUCL_UT_LINE];
    va_list ap;
    int n;

    if (level > RdcuClUtLevel) {
        return;
    }
    va_start(ap, fmt);
    n = RdcuClUtFormatV(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (n > 0 && line[n - 1] == '\n') {
        line[n - 1] = 0;
    }
    (void)RdcuClLogLine(line);
}
