/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Read on QEMU's usb-uacx models (design record 0090). On by default.
 * RdcUsbAudioUac3 = 0 turns it off. See rdcuaud3.h for the source facts.
 */
#include "rdcuaud3.h"

static unsigned int Word(const UAC_BYTE *p)
{
    return p[0] | ((unsigned int)p[1] << 8);
}

static void Put(UAC3_WORK *w, unsigned int v)
{
    if (w->Used == UAC3_BYTES) { w->Full = 1; return; }
    w->Bytes[w->Used++] = (UAC_BYTE)v;
}

static void Put2(UAC3_WORK *w, unsigned int v) { Put(w, v & 0xff); Put(w, v >> 8 & 0xff); }
static void Put4(UAC3_WORK *w, unsigned int v) { Put2(w, v & 0xffff); Put2(w, v >> 16); }

static void Copy(UAC3_WORK *w, const UAC_BYTE *p, unsigned int n)
{
    while (n--) Put(w, *p++);
}

/* A cluster's channels, asked for once; 0 when it is not known. */
static unsigned int Channels(UAC3_WORK *w, unsigned int id, UAC3_CLUSTER cluster, void *context)
{
    unsigned char b[8];
    unsigned int i, n = sizeof(b);
    int r;
    if (!id || !cluster || w->Silent) return 0;
    for (i = 0; i < w->ClusterCount; i++) if (w->ClusterId[i] == id) return w->ClusterChannels[i];
    if (i == UAC3_CLUSTERS) return 0;
    r = cluster(context, id, b, &n);
    if (r < 0) { w->Silent = 1; return 0; }
    /* bNrChannels is the byte after wLength, two type bytes and the id. */
    w->ClusterId[i] = (UAC_WORD)id;
    w->ClusterChannels[i] = (UAC_BYTE)(r > 0 && n >= 7 && n <= sizeof(b) ? b[6] : 0);
    w->ClusterCount++;
    return w->ClusterChannels[i];
}

void RdcuUac3ClusterSetup(unsigned int control, unsigned int id, unsigned int length, unsigned char setup[8])
{
    setup[0] = 0xa1; setup[1] = 0x06;
    setup[2] = (unsigned char)id; setup[3] = (unsigned char)(id >> 8);
    setup[4] = (unsigned char)control; setup[5] = 0;
    setup[6] = (unsigned char)length; setup[7] = (unsigned char)(length >> 8);
}

/* An Extension Unit of n sources: how a unit stands whose work and channels
 * are not read. */
static void Opaque(UAC3_WORK *w, unsigned int id, unsigned int n, const UAC_BYTE *sources)
{
    Put(w, 15 + n); Put(w, 0x24); Put(w, 0x09); Put(w, id);
    Put2(w, 0); Put(w, n);
    Copy(w, sources, n);
    Put(w, 0); Put4(w, 0); Put(w, 0); Put(w, 0); Put(w, 0);
}

/* A 3.0 entity as its 2.0 one: 0 when it is shorter than its form, which
 * refuses the function (question 355). A subtype that is not known is passed
 * over. */
static int EntityOf(UAC3_WORK *w, const UAC_BYTE *d, UAC3_CLUSTER cluster, void *context)
{
    unsigned int n = d[0], id, k;
    if (n < 4) return 0;
    id = d[3];
    switch (d[2]) {
    case 0x02:                          /* Input Terminal: clock 7, controls 8, cluster 12 */
        if (n < 20) return 0;
        Put(w, 17); Put(w, 0x24); Put(w, 0x02); Put(w, id);
        Copy(w, d + 4, 4);
        Put(w, Channels(w, Word(d + 12), cluster, context));
        Put4(w, 0); Put(w, 0); Put2(w, 0); Put(w, 0);
        return 1;
    case 0x03:                          /* Output Terminal: source 7, clock 8 */
        if (n < 19) return 0;
        Put(w, 12); Put(w, 0x24); Put(w, 0x03); Put(w, id);
        Copy(w, d + 4, 5);
        Put2(w, 0); Put(w, 0);
        return 1;
    case 0x05:                          /* Mixer Unit: sources 5; 13 + pins + a cluster's channels */
        if (n < 13 || n < 13U + d[4] || d[4] > 200) return 0;
        Opaque(w, id, d[4], d + 5);
        return 1;
    case 0x06: case 0x0c:               /* Selector Unit, Clock Selector: 11 + pins; sources 5 */
        if (n < 11) return 0;
        k = d[4];
        if (!k || k > 200 || n < 11 + k) return 0;
        Put(w, 7 + k); Put(w, 0x24); Put(w, d[2] == 0x06 ? 0x05 : 0x0b); Put(w, id); Put(w, k);
        Copy(w, d + 5, k);
        Put(w, d[5 + k]); Put(w, 0);
        return 1;
    case 0x07:                          /* Feature Unit: source 4, controls from 5, a 2-byte string */
        if (n < 11 || (n - 7) % 4) return 0;
        Put(w, n - 1); Put(w, 0x24); Put(w, 0x06); Put(w, id);
        Copy(w, d + 4, n - 6);
        Put(w, 0);
        return 1;
    case 0x08:                          /* Effect Unit: source 6; 17 + 4 per channel */
        if (n < 17 || (n - 17) % 4) return 0;
        Opaque(w, id, 1, d + 6);
        return 1;
    case 0x09:                          /* Processing Unit: pins 6, sources 7; 9 + pins + controls */
        if (n < 9 || n < 9U + d[6] || d[6] > 200) return 0;
        Opaque(w, id, d[6], d + 7);
        return 1;
    case 0x0a:                          /* Extension Unit: pins 6, sources 7; 15 + pins */
        if (n < 15 || n < 15U + d[6] || d[6] > 200) return 0;
        Opaque(w, id, d[6], d + 7);
        return 1;
    case 0x0b:                          /* Clock Source: attributes 4, controls 5; 12 */
        if (n < 12) return 0;
        Put(w, 8); Put(w, 0x24); Put(w, 0x0a); Put(w, id);
        Copy(w, d + 4, 2);
        Put(w, 0); Put(w, 0);
        return 1;
    case 0x0d:                          /* Clock Multiplier: source 4, controls 5; 11 */
        if (n < 11) return 0;
        Put(w, 7); Put(w, 0x24); Put(w, 0x0c); Put(w, id);
        Copy(w, d + 4, 2);
        Put(w, 0);
        return 1;
    case 0x0e:                          /* Sampling Rate Converter: source 4; 9 */
        if (n < 9) return 0;
        Opaque(w, id, 1, d + 4);
        return 1;
    case 0x10:                          /* Power Domain: 11 + entities */
        if (n < 11 || n < 11U + d[8]) return 0;
        for (k = 0; k < w->DomainCount; k++) if (w->Domain[k] == id) return 1;
        /* More than are held is refused: each one listed is put to D0. */
        if (w->DomainCount == UAC3_DOMAINS) return 0;
        w->Domain[w->DomainCount++] = (UAC_BYTE)id;
        return 1;
    default:
        return 1;
    }
}

/* The AS_GENERAL and FORMAT_TYPE descriptors of a Type I alternate of 2.0. */
static void Stream(UAC3_WORK *w, unsigned int terminal, unsigned int formats, unsigned int channels,
                   unsigned int subslot, unsigned int bits)
{
    Put(w, 16); Put(w, 0x24); Put(w, 1); Put(w, terminal); Put(w, 0); Put(w, 1);
    Put4(w, formats); Put(w, channels); Put4(w, 0); Put(w, 0);
    Put(w, 6); Put(w, 0x24); Put(w, 2); Put(w, 1); Put(w, subslot); Put(w, bits);
}

/* What a BADD endpoint's packet size says: 48 kHz at one packet a
 * millisecond, 1 or 2 channels of 16 or 24 bits, the larger of a pair with
 * room for one more sample a frame. 0 for any other size. */
static int BaddSize(unsigned int packet, unsigned int *channels, unsigned int *subslot)
{
    switch (packet) {
    case 0x60: case 0x62: *channels = 1; *subslot = 2; return 1;
    case 0x90: case 0x93: *channels = 1; *subslot = 3; return 1;
    case 0xc0: case 0xc4: *channels = 2; *subslot = 2; return 1;
    case 0x120: case 0x126: *channels = 2; *subslot = 3; return 1;
    default: return 0;
    }
}

/* The first endpoint of the alternate at `off` that is isochronous data. */
static const UAC_BYTE *DataEndpoint(const UAC_BYTE *b, unsigned int end, unsigned int off)
{
    for (off += b[off]; off < end && b[off + 1] != 4 && b[off + 1] != 11; off += b[off])
        if (b[off + 1] == 5 && b[off] >= 7 && (b[off + 3] & 3) == 1 && ((b[off + 3] >> 4) & 3) != 1)
            return b + off;
    return 0;
}

static int Ours(const UAC_BYTE *p, unsigned int first, unsigned int count)
{
    return p[1] == 4 && p[2] >= first && p[2] < first + count && p[5] == 1 && p[7] == 0x30;
}

/* The widest channels of the direction's alternates; 0 none. */
static unsigned int BaddChannels(const UAC_BYTE *b, unsigned int end, unsigned int first, unsigned int count,
                                 unsigned int in)
{
    unsigned int off, channels, subslot, got = 0;
    const UAC_BYTE *e;
    for (off = 9; off < end; off += b[off]) {
        if (!Ours(b + off, first, count) || b[off + 6] != 2 || !b[off + 3]) continue;
        e = DataEndpoint(b, end, off);
        if (e && (unsigned int)(e[2] >> 7) == in && BaddSize(Word(e + 4), &channels, &subslot) && channels > got)
            got = channels;
    }
    return got;
}

/* A profile's terminal types (5.1 to 5.3; Tables 8-27 to 8-33): the capture
   input terminal and the playback output terminal, and whether the headset
   pair carries its bAssocTerminal. */
static unsigned int BaddIt(unsigned int profile)
{
    switch (profile) {
    case 0x24: case 0x25: return 0x0402;    /* headset, headset adapter */
    case 0x26: return 0x0403;               /* speakerphone */
    case 0x23: return 0x0201;               /* microphone */
    default: return 0x0200;                 /* generic: I/O undefined */
    }
}

static unsigned int BaddOt(unsigned int profile)
{
    switch (profile) {
    case 0x21: return 0x0302;               /* headphone */
    case 0x22: return 0x0301;               /* speaker */
    case 0x24: case 0x25: return 0x0402;    /* headset, headset adapter */
    case 0x26: return 0x0403;               /* speakerphone */
    default: return 0x0300;                 /* generic: I/O undefined */
    }
}

static unsigned int BaddAssoc(unsigned int profile)
{
    return profile == 0x24 || profile == 0x25 || profile == 0x26;
}

static void BaddPath(UAC3_WORK *w, unsigned int profile, unsigned int channels, unsigned int in)
{
    unsigned int i, base = in ? 4 : 1, assoc = BaddAssoc(profile);
    Put(w, 17); Put(w, 0x24); Put(w, 0x02); Put(w, base);
    Put2(w, in ? BaddIt(profile) : 0x0101); Put(w, in && assoc ? 3 : 0);
    Put(w, 9); Put(w, channels);
    Put4(w, 0); Put(w, 0); Put2(w, 0); Put(w, 0);
    /* A mute on the master, a volume on each channel. */
    Put(w, 6 + 4 * (channels + 1)); Put(w, 0x24); Put(w, 0x06); Put(w, base + 1); Put(w, base);
    Put4(w, 0x03);
    for (i = 0; i < channels; i++) Put4(w, 0x0c);
    Put(w, 0);
    Put(w, 12); Put(w, 0x24); Put(w, 0x03); Put(w, base + 2);
    Put2(w, in ? 0x0101 : BaddOt(profile)); Put(w, !in && assoc ? 4 : 0);
    Put(w, base + 1); Put(w, 9);
    Put2(w, 0); Put(w, 0);
}

/* The directions and channel counts a profile fixes (BADD 8.1 to 8.7,
   Tables 8-27 to 8-33): out and in are the widest channels of each
   direction present. */
static int BaddOk(unsigned int profile, unsigned int out, unsigned int in)
{
    switch (profile) {
    case 0x20:                          /* generic: out, in or both, mono or stereo */
        return 1;
    case 0x21:                          /* headphone: output only, stereo */
        return out == 2 && in == 0;
    case 0x22:                          /* speaker: output only, mono or stereo */
        return (out == 1 || out == 2) && in == 0;
    case 0x23:                          /* microphone: input only, mono or stereo */
        return out == 0 && (in == 1 || in == 2);
    case 0x24:                          /* headset: both, mono input, mono or stereo output */
        return (out == 1 || out == 2) && in == 1;
    case 0x25:                          /* headset adapter: both, mono input, stereo output */
        return out == 2 && in == 1;
    case 0x26:                          /* speakerphone: both, mono */
        return out == 1 && in == 1;
    default:
        return 0;
    }
}

/* Entities a profile has and its descriptors do not say: the paths of its
 * streams (feature unit 2 for playback, 5 for capture), clock 9, power
 * domains 10 for playback and 11 for capture. Refused when the directions
 * or channel counts are not the profile's. */
static int Badd(UAC3_WORK *w, const UAC_BYTE *b, unsigned int end, unsigned int first, unsigned int count,
                unsigned int profile)
{
    unsigned int in, channels, outCh = 0, inCh = 0, at = w->Used, total;
    Put(w, 9); Put(w, 0x24); Put(w, 1); Put2(w, 0x0200); Put(w, 0); Put2(w, 0); Put(w, 0);
    Put(w, 8); Put(w, 0x24); Put(w, 0x0a); Put(w, 9); Put(w, 1); Put(w, 1); Put(w, 0); Put(w, 0);
    for (in = 0; in < 2; in++) {
        channels = BaddChannels(b, end, first, count, in);
        if (in) inCh = channels; else outCh = channels;
    }
    if (!BaddOk(profile, outCh, inCh)) return UAC_BAD_DESCRIPTOR;
    if (outCh) BaddPath(w, profile, outCh, 0);
    if (inCh) BaddPath(w, profile, inCh, 1);
    total = w->Used - at;
    if (!w->Full) { w->Bytes[at + 6] = (UAC_BYTE)total; w->Bytes[at + 7] = (UAC_BYTE)(total >> 8); }
    if (w->DomainCount < UAC3_DOMAINS) w->Domain[w->DomainCount++] = 10;
    if (inCh && w->DomainCount < UAC3_DOMAINS) w->Domain[w->DomainCount++] = 11;
    return UAC_OK;
}

/* The interfaces of the function and its profile. */
static int Scope(const UAC_BYTE *b, unsigned int end, unsigned int first, unsigned int *count, unsigned int *profile)
{
    unsigned int off, afterAc = 0, iad = 0;
    *count = 0; *profile = 0;
    for (off = 9; off < end; off += b[off]) {
        const UAC_BYTE *p = b + off;
        if (p[1] == 11) {
            if (p[2] != first) {
                if (p[2] < first && (unsigned int)p[2] + p[3] > first) return UAC_BAD_DESCRIPTOR;
                continue;
            }
            if (iad || !p[3] || p[3] > 256 - first || p[4] != 1 || p[6] != 0x30) return UAC_BAD_DESCRIPTOR;
            iad = p[3];
            if (p[5] >= 0x20 && p[5] <= 0x26) *profile = p[5];
            continue;
        }
        if (p[1] != 4 || p[3]) continue;
        if (!afterAc) {
            if (p[2] != first) continue;
            if (p[5] != 1 || p[6] != 1 || p[7] != 0x30) return UAC_NO_AUDIO;
            afterAc = off + p[0]; *count = 1;
            if (iad) { *count = iad; break; }
        } else {
            if (p[2] != first + *count || p[5] != 1 || p[6] != 2 || p[7] != 0x30) break;
            (*count)++;
        }
    }
    if (!afterAc) return UAC_NO_AUDIO;
    if (!iad) {
        unsigned int sub = 1;  /* start at the AudioControl interface */
        /* XP's usbccgp can omit the IAD. A class-specific interface
         * descriptor in this function still calls for full 3.0 parsing. */
        for (off = afterAc; off < end; off += b[off]) {
            const UAC_BYTE *p = b + off;
            if (p[1] == 4)
                sub = Ours(p, first + 1, *count - 1) && p[6] == 2 ? 2 : 0;
            else if (p[1] == 0x24 && (sub == 1 || sub == 2))
                return UAC_OK;
        }
        *profile = 0x20;
    }
    return UAC_OK;
}

/* wTotalLength when every descriptor is framed; 0 otherwise. */
static unsigned int Framed(const UAC_BYTE *b, unsigned int size)
{
    unsigned int off, n, end;
    if (!b || size < 9 || b[0] < 9 || b[1] != 2) return 0;
    end = Word(b + 2);
    if (end < 9 || end > size || b[0] != 9) return 0;
    for (off = 9; off < end; off += n) {
        if (end - off < 2) return 0;
        n = b[off];
        if (n < 2 || n > end - off || (b[off + 1] == 4 && n < 9) || (b[off + 1] == 11 && n < 8)) return 0;
    }
    return end;
}

int RdcuUac3Function(const UAC_BYTE *b, unsigned int size, unsigned int first, unsigned int *count)
{
    unsigned int end = Framed(b, size), profile;

    if (!end || first > 255 || !count) return UAC_BAD_DESCRIPTOR;
    return Scope(b, end, first, count, &profile);
}

int RdcuUac3Open(const UAC_BYTE *b, unsigned int size, unsigned int first,
                 UAC3_CLUSTER cluster, void *context, UAC3_WORK *w, UAC_DESC *desc)
{
    unsigned int end = Framed(b, size), off, i, count, profile, ours = 0, sub = 0, alt = 0;
    unsigned int header = 0, said = 0, bytes = 0, at = 0, written = 0, before, badd = 0;
    unsigned int channels, subslot;
    const UAC_BYTE *p, *e;
    int rc;
    if (!w || !desc || !end || first > 255) return UAC_BAD_DESCRIPTOR;
    for (i = 0; i < sizeof(*w); i++) ((UAC_BYTE *)w)[i] = 0;
    rc = Scope(b, end, first, &count, &profile);
    if (rc != UAC_OK) return rc;
    if (count > 255) return UAC_BAD_DESCRIPTOR;
    w->Profile = profile;
    Copy(w, b, 9);
    for (off = 9; off < end; off += b[off]) {
        p = b + off;
        if (p[1] == 4) {
            ours = Ours(p, first, count);
            sub = p[6]; alt = p[3];
            if (!ours) continue;
            Put(w, 9); Copy(w, p + 1, 6); Put(w, 0x20); Put(w, 0);
            if (!profile) continue;
            /* A profile has one control interface: a second is refused, as a
             * second header is below. */
            if (sub == 1 && !alt && p[2] == first) {
                if (badd++) return UAC_BAD_DESCRIPTOR;
                if (Badd(w, b, end, first, count, profile)) return UAC_BAD_DESCRIPTOR;
                continue;
            }
            e = sub == 2 && alt ? DataEndpoint(b, end, off) : 0;
            if (e && BaddSize(Word(e + 4), &channels, &subslot))
                Stream(w, e[2] & 0x80 ? 6 : 1, 1, channels, subslot, subslot * 8);
            continue;
        }
        if (!ours) continue;
        if (p[1] == 5) { Copy(w, p, p[0]); continue; }
        if (p[1] != 0x24 || profile) continue;
        if (p[0] < 3) { Put(w, 2); Put(w, 0x24); continue; }    /* the parser's to refuse */
        before = w->Used;
        if (sub == 1 && !alt) {
            bytes += p[0];
            if (p[2] == 1) {                    /* header: wTotalLength 4 */
                if (p[0] < 10 || header++) return UAC_BAD_DESCRIPTOR;
                said = Word(p + 4);
                at = w->Used;
                Put(w, 9); Put(w, 0x24); Put(w, 1); Put2(w, 0x0200); Put(w, 0); Put2(w, 0); Put(w, 0);
            } else {
                if (!header || !EntityOf(w, p, cluster, context)) return UAC_BAD_DESCRIPTOR;
                if (w->Silent) return UAC3_SILENT;
            }
            written += w->Used - before;
        } else if (sub == 2 && alt && p[2] == 1) {
            unsigned int formats;
            /* Terminal 3, cluster 8, the eight format bytes at 10, subslot
               18, bits 19. 3.0's Type I bits are D0 PCM to D4 mu-law and D6
               raw data (Audio Data Formats 3.0, Table A-2); the raw data bit
               becomes the 2.0 form's D31. D5 DSD, D7-D31 the other formats
               and D32 MPEG-4 AAC ELD are defined but cannot be carried here,
               so an alternate that names one is left out, not read as PCM;
               only D33-D63 are reserved and dropped. */
            if (p[0] < 23) { Put(w, 3); Put(w, 0x24); Put(w, 1); continue; }
            if (p[10] & 0xa0 || p[11] || p[12] || p[13] || (p[14] & 1)) {
                Stream(w, p[3], 0, 0, p[18], p[19]);
                continue;
            }
            formats = (unsigned int)p[10] & 0x5fu;
            formats = (formats & 0x1Fu) | (((formats >> 6) & 1u) << 31);
            Stream(w, p[3], formats, Channels(w, Word(p + 8), cluster, context), p[18], p[19]);
            if (w->Silent) return UAC3_SILENT;
        }
    }
    if (w->Full) return UAC_BAD_DESCRIPTOR;
    if (header) {
        /* A total that was wrong stays wrong, for the parser to say so. */
        if (said != bytes) written++;
        w->Bytes[at + 6] = (UAC_BYTE)written; w->Bytes[at + 7] = (UAC_BYTE)(written >> 8);
    }
    w->Bytes[2] = (UAC_BYTE)w->Used; w->Bytes[3] = (UAC_BYTE)(w->Used >> 8);
    rc = RdcuUacParse(w->Bytes, w->Used, first, first, count, desc);
    if (rc != UAC_OK) return rc;
    desc->Version = 3;
    if (profile) {
        /* The one rate, with no request to set it. */
        desc->Listed = 1;
        for (i = 0; i < desc->AltCount; i++) {
            desc->Alt[i].RateCount = 1;
            desc->Alt[i].Rate[0] = desc->Alt[i].RateMin = desc->Alt[i].RateMax = 48000;
        }
    }
    return UAC_OK;
}

unsigned int RdcuUac3Power(const UAC3_WORK *w, UAC_CLOCK_REQUEST request, void *context)
{
    unsigned int i, n, done = 0;
    unsigned char state;
    int r;
    for (i = 0; i < w->DomainCount; i++) {
        state = 0; n = 1;
        r = request(context, w->Domain[i], 0, 1, 2, &state, &n);
        if (r < 0) break;
        if (r > 0) done++;
    }
    return done;
}
