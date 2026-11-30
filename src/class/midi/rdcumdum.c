/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Adapted from WINUSB 1.4-pre; record 0050, section 16.
 */
#include "rdcumdum.h"

/* All functions: context any; caller serializes state; never wait. */
/* MIDI 2.0 "min-center-max" scaling (the bit repeat of the MIDI 2.0 specification) */
ULONG RdcuMdUmpUp(ULONG v, int sb, int db)
{
    int sc = db - sb, rb = sb - 1;
    ULONG r = v << sc, rv;
    if (v <= (1UL << (sb - 1))) return r;
    rv = v & ((1UL << rb) - 1);
    rv = sc > rb ? rv << (sc - rb) : rv >> (rb - sc);
    while (rv) {
        r |= rv;
        rv >>= rb;
    }
    return r;
}

int RdcuMdUmpWords(UCHAR type)
{
    static const UCHAR n[16] = { 1, 1, 1, 2, 2, 4, 1, 1, 2, 2, 2, 3, 3, 4, 4, 4 };
    return n[type & 15];
}

/* one USB-MIDI event (cable << 4 | code index, three bytes; the cable is the UMP group) as
   UMP words; returns their count (0: nothing to send) */
int RdcuMdUmpFromEvent(struct RdcuMdUmp *s, const UCHAR *e, ULONG *w)
{
    UCHAR g = (UCHAR)(e[0] >> 4), cin = (UCHAR)(e[0] & 15), st = e[1];
    ULONG gb = (ULONG)g << 24;
    if (cin >= 0x8 && cin <= 0xE) {
        UCHAR ch = (UCHAR)(st & 15), op = (UCHAR)(st >> 4);
        if (s->proto != 2) {
            w[0] = 0x20000000UL | gb | ((ULONG)st << 16) | ((ULONG)e[2] << 8) | (cin == 0xC || cin == 0xD ? 0 : e[3]);
            return 1;
        }
        /* MIDI 2.0 channel voice (Linux cvt_legacy_cmd_to_ump) */
        w[0] = 0x40000000UL | gb | ((ULONG)op << 20) | ((ULONG)ch << 16);
        w[1] = 0;
        switch (op) {
        case 0x9:
            if (!e[3]) {                                /* note on, velocity 0: note off */
                w[0] = 0x40000000UL | gb | (0x8UL << 20) | ((ULONG)ch << 16) | ((ULONG)e[2] << 8);
                return 2;
            }
            /* fall through */
        case 0x8:
            w[0] |= (ULONG)e[2] << 8;
            w[1] = RdcuMdUmpUp(e[3], 7, 16) << 16;
            return 2;
        case 0xA:
            w[0] |= (ULONG)e[2] << 8;
            w[1] = RdcuMdUmpUp(e[3], 7, 32);
            return 2;
        case 0xB:
            if (g == 0 && (e[2] == 0 || e[2] == 32)) {  /* bank select: sent with the program */
                s->bank[ch][e[2] ? 1 : 0] = e[3];
                s->bankv = 1;
                return 0;
            }
            w[0] |= (ULONG)e[2] << 8;
            w[1] = RdcuMdUmpUp(e[3], 7, 32);
            return 2;
        case 0xC:
            w[1] = (ULONG)e[2] << 24;
            if (g == 0 && s->bankv) {
                w[0] |= 1;
                w[1] |= ((ULONG)s->bank[ch][0] << 8) | s->bank[ch][1];
            }
            return 2;
        case 0xD:
            w[1] = RdcuMdUmpUp(e[2], 7, 32);
            return 2;
        default:                                        /* pitch bend */
            w[1] = RdcuMdUmpUp((ULONG)e[2] | ((ULONG)e[3] << 7), 14, 32);
            return 2;
        }
    }
    if (cin >= 0x4 && cin <= 0x7 && !(cin == 0x5 && st != 0xF7 && st != 0xF0 && (st & 0x80))) {
        /* SysEx: the data bytes without F0 / F7, start / continue / end by the event */
        UCHAR d[3], n = 0, k, end = (UCHAR)(cin != 4), sx = (UCHAR)((s->sxo >> g) & 1), stt;
        for (k = 0; k < (cin == 4 ? 3 : cin - 4); k++)
            if (e[1 + k] != 0xF0 && e[1 + k] != 0xF7) d[n++] = e[1 + k];
        stt = (UCHAR)(sx ? (end ? 3 : 2) : (end ? 0 : 1));
        if (end) s->sxo &= (USHORT)~(1u << g);
        else s->sxo |= (USHORT)(1u << g);
        w[0] = 0x30000000UL | gb | ((ULONG)stt << 20) | ((ULONG)n << 16) | (n > 0 ? (ULONG)d[0] << 8 : 0) | (n > 1 ? d[1] : 0);
        w[1] = n > 2 ? (ULONG)d[2] << 24 : 0;
        return 2;
    }
    /* system common / real time */
    w[0] = 0x10000000UL | gb | ((ULONG)st << 16) | ((ULONG)e[2] << 8) | e[3];
    return 1;
}

/* the UMP stream messages (UMP 1.1 section 7.1): endpoint info, stream configuration,
   function block info and names */
void RdcuMdUmpStream(struct RdcuMdUmp *s, const ULONG *w)
{
    USHORT st = (USHORT)((w[0] >> 16) & 0x3FF);
    UCHAR fmt = (UCHAR)((w[0] >> 26) & 3), fb = (UCHAR)((w[0] >> 8) & 0x7F);
    switch (st) {
    case 0x001:                                     /* endpoint info notification */
        s->ver = (UCHAR)((((w[0] >> 8) & 15) << 4) | (w[0] & 15));
        s->fbs = (UCHAR)((w[1] >> 24) & 0x7F);
        s->caps = (UCHAR)(((w[1] >> 8) & 1) | (((w[1] >> 9) & 1) << 1));
        break;
    case 0x006:                                     /* stream configuration notification */
        s->proto = (UCHAR)((w[0] >> 8) & 0xFF);
        break;
    case 0x011:                                     /* function block info */
        if (fb < RDCUMD_MAXFB) {
            struct RdcuMdUmpFb *f = &s->fb[fb];
            f->active = (UCHAR)(0x80 | ((w[0] >> 15) & 1));
            f->dir = (UCHAR)(w[0] & 3);
            f->midi1 = (UCHAR)((w[0] >> 2) & 3);
            f->first = (UCHAR)((w[1] >> 24) & 15);
            f->num = (UCHAR)((w[1] >> 16) & 0xFF);
        }
        break;
    case 0x012:                                     /* function block name */
        if (fb < RDCUMD_MAXFB) {
            char *nm = s->fb[fb].name;
            int l, k;
            UCHAR c[13];
            if (fmt == 0 || fmt == 1) nm[0] = 0;
            c[0] = (UCHAR)w[0];
            for (k = 0; k < 12; k++) c[1 + k] = (UCHAR)(w[1 + k / 4] >> (24 - 8 * (k % 4)));
            for (l = 0; nm[l]; l++) ;
            for (k = 0; k < 13 && l < (int)sizeof(s->fb[0].name) - 1; k++)
                if (c[k]) nm[l++] = (char)c[k];
            nm[l] = 0;
        }
        break;
    }
}

/* one UMP message from the device as MIDI 1.0 bytes in m (at most 12); the group in *grp;
   stream messages update s and give nothing */
int RdcuMdUmpToMidi(struct RdcuMdUmp *s, const ULONG *w, UCHAR *m, UCHAR *grp)
{
    UCHAR t = (UCHAR)(w[0] >> 28), st = (UCHAR)(w[0] >> 16), hi = (UCHAR)(st >> 4);
    int n = 0, k;
    *grp = (UCHAR)((w[0] >> 24) & 15);
    switch (t) {
    case 0x1:                                       /* system common / real time */
        m[n++] = st;
        if (st == 0xF1 || st == 0xF2 || st == 0xF3) m[n++] = (UCHAR)((w[0] >> 8) & 0x7F);
        if (st == 0xF2) m[n++] = (UCHAR)(w[0] & 0x7F);
        break;
    case 0x2:                                       /* MIDI 1.0 channel voice */
        if (st < 0x80 || st >= 0xF0) break;
        m[n++] = st;
        m[n++] = (UCHAR)((w[0] >> 8) & 0x7F);
        if (hi != 0xC && hi != 0xD) m[n++] = (UCHAR)(w[0] & 0x7F);
        break;
    case 0x3:                                       /* SysEx 7 */
    {
        UCHAR stt = (UCHAR)((w[0] >> 20) & 15), c = (UCHAR)((w[0] >> 16) & 15), d[6];
        d[0] = (UCHAR)(w[0] >> 8); d[1] = (UCHAR)w[0];
        d[2] = (UCHAR)(w[1] >> 24); d[3] = (UCHAR)(w[1] >> 16); d[4] = (UCHAR)(w[1] >> 8); d[5] = (UCHAR)w[1];
        if (stt == 0 || stt == 1) m[n++] = 0xF0;
        for (k = 0; k < c && k < 6; k++) m[n++] = (UCHAR)(d[k] & 0x7F);
        if (stt == 0 || stt == 3) m[n++] = 0xF7;
        break;
    }
    case 0x4:                                       /* MIDI 2.0 channel voice (Linux cvt_ump_midi2_to_midi1) */
    {
        UCHAR op = (UCHAR)((w[0] >> 20) & 15), ch = (UCHAR)((w[0] >> 16) & 15), idx = (UCHAR)((w[0] >> 8) & 0x7F);
        switch (op) {
        case 0x8: case 0x9:
            m[0] = (UCHAR)((op << 4) | ch); m[1] = idx; m[2] = (UCHAR)(w[1] >> 25);
            if (op == 0x9 && !m[2]) m[2] = 1;       /* a note on stays a note on */
            n = 3;
            break;
        case 0xA: case 0xB:
            m[0] = (UCHAR)((op << 4) | ch); m[1] = idx; m[2] = (UCHAR)(w[1] >> 25);
            n = 3;
            break;
        case 0xC:
            if (w[0] & 1) {                         /* bank valid: bank select first */
                m[0] = (UCHAR)(0xB0 | ch); m[1] = 0; m[2] = (UCHAR)((w[1] >> 8) & 0x7F);
                m[3] = (UCHAR)(0xB0 | ch); m[4] = 32; m[5] = (UCHAR)(w[1] & 0x7F);
                n = 6;
            }
            m[n++] = (UCHAR)(0xC0 | ch);
            m[n++] = (UCHAR)((w[1] >> 24) & 0x7F);
            break;
        case 0xD:
            m[0] = (UCHAR)(0xD0 | ch); m[1] = (UCHAR)(w[1] >> 25);
            n = 2;
            break;
        case 0xE:
            m[0] = (UCHAR)(0xE0 | ch); m[1] = (UCHAR)((w[1] >> 18) & 0x7F); m[2] = (UCHAR)((w[1] >> 25) & 0x7F);
            n = 3;
            break;
        case 0x2: case 0x3:                         /* (N)RPN: the four controllers */
        {
            ULONG v = w[1] >> 18;
            UCHAR cc = (UCHAR)(op == 2 ? 101 : 99);
            m[0] = (UCHAR)(0xB0 | ch); m[1] = cc; m[2] = (UCHAR)((w[0] >> 8) & 0x7F);
            m[3] = (UCHAR)(0xB0 | ch); m[4] = (UCHAR)(cc - 1); m[5] = (UCHAR)(w[0] & 0x7F);
            m[6] = (UCHAR)(0xB0 | ch); m[7] = 6; m[8] = (UCHAR)((v >> 7) & 0x7F);
            m[9] = (UCHAR)(0xB0 | ch); m[10] = 38; m[11] = (UCHAR)(v & 0x7F);
            n = 12;
            break;
        }
        }
        break;
    }
    case 0xF:
        RdcuMdUmpStream(s, w);
        break;
    }
    return n;
}

/* the group terminal blocks (USB MIDI 2.0 section 5.4, read with GET_DESCRIPTOR 26h) into
   function block form; returns their count */
int RdcuMdUmpGtbs(const UCHAR *g, int len, struct RdcuMdUmpFb *fb, int max, UCHAR *proto)
{
    const UCHAR *p;
    int n = 0;
    *proto = 0;
    for (p = g; len >= 2 && p[0] >= 2 && p[0] <= len; len -= p[0], p += p[0])
        if (p[0] >= 13 && p[1] == 0x26 && p[2] == 0x02 && n < max) {
            fb[n].active = 0x81;
            fb[n].dir = (UCHAR)(p[4] == 0 ? 3 : p[4] == 1 ? 1 : 2);
            fb[n].first = (UCHAR)(p[5] & 15);
            fb[n].num = p[6];
            fb[n].midi1 = 0;
            fb[n].name[0] = 0;
            if (!*proto) *proto = (UCHAR)(p[8] >= 0x11 ? 2 : 1);
            n++;
        }
    return n;
}

/* the ports of a UMP endpoint: the active function blocks, else the group terminal blocks;
   returns their count (0: one port with every group), in ufb the chosen blocks */
int RdcuMdUmpPorts(struct RdcuMdUmp *s, struct RdcuMdUmpFb *gt, int ngt, int max, const char **src)
{
    int k, n = 0;
    for (k = 0; k < RDCUMD_MAXFB && k < (int)s->fbs; k++)
        if (s->fb[k].active == 0x81 && n < max) {
            if (n != k) s->fb[n] = s->fb[k];
            n++;
        }
    if (n) {
        *src = "function blocks";
        return n;
    }
    for (k = 0; k < ngt && k < max; k++) s->fb[k] = gt[k];
    *src = ngt ? "group terminal blocks" : "port (every group)";
    return ngt < max ? ngt : max;
}
