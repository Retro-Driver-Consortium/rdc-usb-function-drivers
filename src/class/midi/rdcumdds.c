/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 Yeo Kheng Meng
 * Original MIDIStreaming descriptor parser from USB-IF MIDI 1.0 section 6
 * (Tables 6-1..6-7). Tolerance rules follow the behaviour of Linux
 * sound/usb/midi.c (skip, not fail); no Linux code is copied.
 * rdcumdds.c, the MIDI 1.0 core's descriptor model (design record 0020, section 2).
 */
#include "rdcumdco.h"

/* No C runtime in a core (AGENTS.md, Coding style). */
/* Context: any; lock held or not. Never waits. */
static void RdcuMdZero(void *p, unsigned int n)
{
    unsigned char *b = (unsigned char *)p;

    while (n--) *b++ = 0;
}

/* Context: any; lock held or not. Never waits. */
static unsigned int Word(const unsigned char *p)
{
    return p[0] | ((unsigned int)p[1] << 8);
}

/* Validates the configuration header and every descriptor boundary. */
/* Context: any; lock held or not. Never waits. */
static int Bounded(const unsigned char *b, unsigned int length)
{
    unsigned int off, n;
    if (!b || length < 9 || length > 65535 || b[0] != 9 || b[1] != 2 ||
        Word(b + 2) != length) return 0;
    for (off = 9; off < length; off += n) {
        if (length - off < 2 || (n = b[off]) < 2 || n > length - off) return 0;
        if (b[off + 1] == 4 && n < 9) return 0;
    }
    return 1;
}

/* Context: any; lock held or not. Never waits. */
int RdcuMdParseInterface(const unsigned char *b, unsigned int length,
                     unsigned int number, unsigned int alternate,
                     RDCUMD_INTERFACE *out)
{
    RDCUMD_INTERFACE t;
    unsigned char kind[256], type[256], str[256], seen[256];
    unsigned int source[256];
    unsigned int off, n, start = 0, end = 0, found = 0, header = 0;
    unsigned int i, j, k, id;
    int pending = -1;          /* -1 none, 0 skip, 1 candidate */
    RDCUMD_ENDPOINT cand;
    const unsigned char *p;
    if (!out) return 0;
    RdcuMdZero(out, sizeof(*out));
    if (number > 255 || alternate > 255 || !Bounded(b, length)) return 0;
    RdcuMdZero(&t, sizeof(t));
    for (off = 9; off < length; off += n) {
        n = b[off]; p = b + off;
        if (p[1] == 4 || p[1] == 0x0b) {
            if (found && !end) end = off;
            if (p[1] == 4 && p[2] == number && p[3] == alternate) {
                if (found || p[5] != 1 || p[6] != 3) return 0;
                found = 1; start = off + n;
                t.Number = (unsigned char)number;
                t.Alternate = (unsigned char)alternate;
                t.Declared = p[4];
            }
        }
    }
    if (!found) return 0;
    if (!end) end = length;
    RdcuMdZero(kind, sizeof(kind)); RdcuMdZero(type, sizeof(type));
    RdcuMdZero(str, sizeof(str)); RdcuMdZero(seen, sizeof(seen));
    RdcuMdZero(source, sizeof(source)); RdcuMdZero(&cand, sizeof(cand));
    for (off = start; off < end; off += n) {
        p = b + off; n = p[0];
        if (p[1] == 0x24) {                      /* CS_INTERFACE */
            if (n < 3) return 0;
            if (p[2] == 1) {                     /* MS header, Table 6-2 */
                if (header || n < 7 || Word(p + 3) != 0x0100) return 0;
                header = 1;
            } else if (p[2] == 2 || p[2] == 3) { /* MIDI IN / OUT jack */
                if (n < 6 || !p[4]) return 0;
                id = p[4];
                if (kind[id]) return 0;          /* duplicate ID: ambiguous */
                if (p[2] == 2) {
                    kind[id] = 2; str[id] = p[5];
                } else {
                    if (n < 7u + 2u * p[5]) return 0;
                    kind[id] = 3; source[id] = off; str[id] = p[6 + 2 * p[5]];
                }
                type[id] = p[3];
            } else if (p[2] == 4) {              /* Element: skipped */
                if (n >= 4 && p[3] && !kind[p[3]]) kind[p[3]] = 4;
            }                                    /* other subtypes skipped */
        } else if (p[1] == 5) {                  /* standard endpoint */
            unsigned int mp;
            if (n < 7) return 0;
            pending = 0;
            mp = Word(p + 4) & 0x7ff;
            if ((p[2] & 0x70) || !(p[2] & 15) || seen[p[2]] ||
                ((p[3] & 3) != 2 && (p[3] & 3) != 3) || mp < 4) continue;
            RdcuMdZero(&cand, sizeof(cand));
            cand.Address = p[2]; cand.Type = (unsigned char)(p[3] & 3);
            cand.Interval = p[6]; cand.MaxPacket = (unsigned short)mp;
            pending = 1;
        } else if (p[1] == 0x25) {               /* CS_ENDPOINT, Table 6-7 */
            if (pending == 1 && n >= 4 && p[2] == 1 && p[3] && p[3] <= 16 &&
                n >= 4u + p[3] && t.Count < RDCUMD_MAX_ENDPOINTS) {
                cand.Cables = p[3];
                for (i = 0; i < p[3]; i++) cand.Jack[i] = p[4 + i];
                seen[cand.Address] = 1;
                t.Endpoint[t.Count++] = cand;
            }
            pending = -1;
        }                                        /* other types skipped */
    }
    if (!header || !t.Count) return 0;
    /* Names: the embedded jack's iJack, else the External jack wired to it. */
    for (i = 0; i < t.Count; i++) {
        RDCUMD_ENDPOINT *e = &t.Endpoint[i];
        int in = (e->Address & 0x80) != 0;
        for (j = 0; j < e->Cables; j++) {
            unsigned char name = 0;
            id = e->Jack[j];
            if (kind[id] == (in ? 3u : 2u)) name = str[id];
            if (!name && !in) {
                for (k = 1; k < 256 && !name; k++) if (kind[k] == 3 && type[k] == 2) {
                    const unsigned char *q = b + source[k]; unsigned int s;
                    for (s = 0; s < q[5]; s++) if (q[6 + 2 * s] == id) { name = str[k]; break; }
                }
            } else if (!name && in && kind[id] == 3) {
                const unsigned char *q = b + source[id]; unsigned int s;
                for (s = 0; s < q[5] && !name; s++)
                    if (kind[q[6 + 2 * s]] == 2) name = str[q[6 + 2 * s]];
            }
            e->Name[j] = name;
        }
    }
    *out = t;
    return 1;
}

/* Context: any; lock held or not. Never waits. */
int RdcuMdFindInterface(const unsigned char *b, unsigned int length, RDCUMD_INTERFACE *out)
{
    unsigned char tried[256], alts[256];
    unsigned int off, n, number, alt, off2;
    if (!out) return 0;
    RdcuMdZero(out, sizeof(*out));
    if (!Bounded(b, length)) return 0;
    RdcuMdZero(tried, sizeof(tried));
    for (off = 9; off < length; off += n) {
        n = b[off];
        if (b[off + 1] != 4 || b[off + 5] != 1 || b[off + 6] != 3) continue;
        number = b[off + 2];
        if (tried[number]) continue;
        tried[number] = 1;
        RdcuMdZero(alts, sizeof(alts));
        for (off2 = 9; off2 < length; off2 += b[off2])
            if (b[off2 + 1] == 4 && b[off2 + 2] == number) alts[b[off2 + 3]] = 1;
        for (alt = 0; alt < 256; alt++)
            if (alts[alt] && RdcuMdParseInterface(b, length, number, alt, out)) return 1;
    }
    RdcuMdZero(out, sizeof(*out));
    return 0;
}

/* Context: any; lock held or not. Never waits. */
unsigned int RdcuMdMapPorts(const RDCUMD_INTERFACE *iface, RDCUMD_PORTMAP *map)
{
    unsigned int i, c;
    if (!map) return 0;
    RdcuMdZero(map, sizeof(*map));
    if (!iface) return 0;
    for (i = 0; i < iface->Count && i < RDCUMD_MAX_ENDPOINTS; i++) {
        const RDCUMD_ENDPOINT *e = &iface->Endpoint[i];
        int in = (e->Address & 0x80) != 0;
        unsigned int *pipes = in ? &map->InPipes : &map->OutPipes;
        unsigned int *ports = in ? &map->Inputs : &map->Outputs;
        RDCUMD_PORT *list = in ? map->In : map->Out;
        if (*pipes >= RDCUMD_MAX_PIPES || !e->Cables || e->Cables > 16 ||
            *ports >= RDCUMD_MAX_PORTS) continue;
        (in ? map->InPipe : map->OutPipe)[*pipes] = (unsigned char)i;
        for (c = 0; c < e->Cables && *ports < RDCUMD_MAX_PORTS; c++) {
            list[*ports].Pipe = (unsigned char)*pipes;
            list[*ports].Cable = (unsigned char)c;
            list[*ports].Name = e->Name[c];
            (*ports)++;
        }
        (*pipes)++;
    }
    return map->Outputs > map->Inputs ? map->Outputs : map->Inputs;
}

/* Context: any; lock held or not. Never waits. */
static unsigned int Append(unsigned short out[32], unsigned int at,
                           const unsigned short *s, unsigned int n, unsigned int limit)
{
    unsigned int i;
    for (i = 0; i < n && s[i] && at < limit; i++) out[at++] = s[i];
    return at;
}

/* Context: any; lock held or not. Never waits. */
static int Separator(unsigned int c)
{
    return c == ' ' || c == '-' || c == ',' || c == ':' || c == ';' || c == '_' || c == '/';
}

/* Context: any; lock held or not. Never waits. */
static unsigned int Fold(unsigned int c)
{
    return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
}

/* Context: any; lock held or not. Never waits. */
unsigned int RdcuMdMakerPrefix(const unsigned short *p, unsigned int n,
                           const unsigned short *m, unsigned int mn)
{
    unsigned int i, skip = 0;
    if (!p || !m) return 0;
    for (i = 0; i < mn; i++) if (!m[i]) { mn = i; break; }
    while (mn && m[mn - 1] == ' ') mn--;
    for (i = 0; i < n && i < mn && Fold(p[i]) == Fold(m[i]); i++)
        if ((i + 1 == mn || m[i + 1] == ' ') && i + 1 < n && Separator(p[i + 1])) skip = i + 1;
    if (!skip || i == n) return 0;     /* none, or the product is the maker's name */
    while (skip < n && Separator(p[skip])) skip++;
    for (i = skip; i < n; i++)
        if ((p[i] >= '0' && p[i] <= '9') || (Fold(p[i]) >= 'A' && Fold(p[i]) <= 'Z') || p[i] >= 0xc0)
            return skip;
    return 0;
}

/* Context: any; lock held or not. Never waits. */
unsigned int RdcuMdPortName(const unsigned short *product, unsigned int pn,
                        const unsigned short *maker, unsigned int mn,
                        const unsigned short *jack, unsigned int jn,
                        int several, unsigned int index, unsigned short out[32])
{
    static const unsigned short fallback[] = {'U','S','B',' ','M','I','D','I'};
    static const unsigned short midi[] = {' ','M','I','D','I',' '};
    static const char mark[] = RDCUMD_NAME_MARK;
    const unsigned int marks = sizeof(mark) - 1, room = 31 - marks;
    unsigned short digits[4];
    unsigned int at = 0, i, d = 0, v = index + 1;
    if (!product) pn = 0;
    if (!jack) jn = 0;
    for (i = 0; i < pn; i++) if (!product[i]) { pn = i; break; }
    for (i = 0; i < jn; i++) if (!jack[i]) { jn = i; break; }
    while (pn && product[pn - 1] == ' ') pn--;   /* trailing padding */
    while (jn && jack[jn - 1] == ' ') jn--;
    if (!pn) { product = fallback; pn = 8; maker = 0; }
    if (!maker) mn = 0;
    if (several && !jn) do { digits[d++] = (unsigned short)('0' + v % 10); v /= 10; } while (v && d < 4);
    /* The name before the mark has room characters. When the whole does
     * not fit, the maker's name comes off the product's front first
     * (from usb-wdm-free), then the product is cut from its end; the part
     * that tells one port from another (the jack, " MIDI n") is kept. */
    if (jn) {
        int prefixed = jn >= pn;
        for (i = 0; prefixed && i < pn; i++) if (jack[i] != product[i]) prefixed = 0;
        if ((prefixed ? jn : pn + 1 + jn) > room) {
            unsigned int skip = RdcuMdMakerPrefix(product, pn, maker, mn);
            product += skip; pn -= skip;
            if (prefixed) { jack += skip; jn -= skip; }
        }
        if (!prefixed && jn + 1 < room) {
            if (pn > room - 1 - jn) pn = room - 1 - jn;
            while (pn && product[pn - 1] == ' ') pn--;
            at = Append(out, at, product, pn, room);
            if (at) out[at++] = ' ';
        }
        at = Append(out, at, jack, jn, room);
    } else if (several) {
        if (pn + 6 + d > room) {
            unsigned int skip = RdcuMdMakerPrefix(product, pn, maker, mn);
            product += skip; pn -= skip;
        }
        if (pn > room - 6 - d) pn = room - 6 - d;
        while (pn && product[pn - 1] == ' ') pn--;
        at = Append(out, at, product, pn, room);
        at = Append(out, at, at ? midi : midi + 1, at ? 6 : 5, room);
        while (d && at < room) out[at++] = digits[--d];
    } else {
        if (pn > room) {
            unsigned int skip = RdcuMdMakerPrefix(product, pn, maker, mn);
            product += skip; pn -= skip;
        }
        at = Append(out, at, product, pn, room);
    }
    while (at && out[at - 1] == ' ') at--;
    if (!at) at = Append(out, 0, fallback, 8, room);
    for (i = 0; i < marks; i++) out[at++] = (unsigned short)(unsigned char)mark[i];
    out[at] = 0;
    return at;
}
