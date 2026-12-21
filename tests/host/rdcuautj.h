/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * USB Audio functions shared by the class-table and DOS bridge tests.
 */
#ifndef RDCUAUTJ_H
#define RDCUAUTJ_H

/* USB Audio 2.0 (4.7.2.1, 4.7.2.4, 4.7.2.5, 4.9.2, 4.10.1.2; Format Type
   I, 2.3.1.6), high speed: clock source 30, playback terminal 14 to a
   speaker 15, a microphone 20 to the capture terminal 21; 48 kHz-capable
   alternates of two channels of 16 bits. */
static const UCHAR Uac2[] = {
    /* 0 */ 9, 2, 218, 0, 3, 1, 0, 0x80, 50,
    /* 9: IAD */ 8, 0x0B, 0, 3, 1, 0, 0x20, 0,
    /* 17: AudioControl */ 9, 4, 0, 0, 0, 1, 1, 0x20, 0,
    /* 26: header, 2.00, 75 bytes */ 9, 0x24, 1, 0x00, 0x02, 0x04, 75, 0, 0,
    /* 35: clock source 30, internal programmable, frequency rw, valid r */ 8, 0x24, 0x0A, 30, 0x03, 0x07, 0, 0,
    /* 43: input terminal 14, USB streaming */ 17, 0x24, 2, 14, 0x01, 0x01, 0, 30, 2, 3, 0, 0, 0, 0, 0, 0, 0,
    /* 60: output terminal 15, speaker */ 12, 0x24, 3, 15, 0x01, 0x03, 0, 14, 30, 0, 0, 0,
    /* 72: input terminal 20, microphone */ 17, 0x24, 2, 20, 0x01, 0x02, 0, 30, 2, 3, 0, 0, 0, 0, 0, 0, 0,
    /* 89: output terminal 21, USB streaming */ 12, 0x24, 3, 21, 0x01, 0x01, 0, 20, 30, 0, 0, 0,
    /* 101: playback, alternate 0 */ 9, 4, 1, 0, 0, 1, 2, 0x20, 0,
    /* 110: alternate 1 */ 9, 4, 1, 1, 2, 1, 2, 0x20, 0,
    /* 119: AS_GENERAL, terminal 14, PCM, two channels */ 16, 0x24, 1, 14, 0, 1, 1, 0, 0, 0, 2, 3, 0, 0, 0, 0,
    /* 135: Type I, 2 bytes, 16 bits */ 6, 0x24, 2, 1, 2, 16,
    /* 141: isochronous OUT, asynchronous, 200 bytes, every microframe */ 7, 5, 0x01, 0x05, 200, 0, 1,
    /* 148 */ 8, 0x25, 1, 0, 0, 0, 0, 0,
    /* 156: its explicit feedback, every 8 microframes */ 7, 5, 0x81, 0x11, 4, 0, 4,
    /* 163: capture, alternate 0 */ 9, 4, 2, 0, 0, 1, 2, 0x20, 0,
    /* 172: alternate 1 */ 9, 4, 2, 1, 1, 1, 2, 0x20, 0,
    /* 181: AS_GENERAL, terminal 21 */ 16, 0x24, 1, 21, 0, 1, 1, 0, 0, 0, 2, 3, 0, 0, 0, 0,
    /* 197 */ 6, 0x24, 2, 1, 2, 16,
    /* 203: isochronous IN, asynchronous, 200 bytes */ 7, 5, 0x82, 0x05, 200, 0, 1,
    /* 210 */ 8, 0x25, 1, 0, 0, 0, 0, 0
};
#define UAC2_EP_IN  203

/* USB Audio 1.0 (4.3.2, 4.3.2.1, 4.3.2.2, 4.5.2, 4.6.1.2; Formats 2.2.5),
   full speed: one playback interface at 48 kHz, its endpoint's Sampling
   Frequency control (bmAttributes D0). */
static const UCHAR Uac1[] = {
    /* 0 */ 9, 2, 100, 0, 2, 1, 0, 0x80, 50,
    /* 9: AudioControl */ 9, 4, 0, 0, 0, 1, 1, 0, 0,
    /* 18: header, 1.00, 30 bytes, interface 1 */ 9, 0x24, 1, 0x00, 0x01, 30, 0, 1, 1,
    /* 27: input terminal 1, USB streaming */ 12, 0x24, 2, 1, 0x01, 0x01, 0, 2, 3, 0, 0, 0,
    /* 39: output terminal 2, speaker */ 9, 0x24, 3, 2, 0x01, 0x03, 0, 1, 0,
    /* 48: alternate 0 */ 9, 4, 1, 0, 0, 1, 2, 0, 0,
    /* 57: alternate 1 */ 9, 4, 1, 1, 1, 1, 2, 0, 0,
    /* 66: AS_GENERAL, terminal 1, PCM */ 7, 0x24, 1, 1, 1, 1, 0,
    /* 73: Type I, two channels, 2 bytes, 16 bits, 48 kHz */ 11, 0x24, 2, 1, 2, 2, 16, 1, 0x80, 0xBB, 0x00,
    /* 84: isochronous OUT, adaptive, 200 bytes */ 9, 5, 0x01, 0x09, 200, 0, 1, 0, 0,
    /* 93: Sampling Frequency control */ 7, 0x25, 1, 0x01, 0, 0, 0
};

static const UCHAR MixUac1[] = {
    9, 2, 174, 0, 3, 1, 0, 0x80, 50,
     9, 4, 0, 0, 0, 1, 1, 0, 0,
     10, 0x24, 1, 0x00, 0x01, 52, 0, 2, 1, 2,
     12, 0x24, 2, 1, 0x01, 0x01, 0, 2, 3, 0, 0, 0,
     9, 0x24, 3, 2, 0x01, 0x03, 0, 1, 0,
     12, 0x24, 2, 3, 0x01, 0x02, 0, 2, 3, 0, 0, 0,
     9, 0x24, 3, 4, 0x01, 0x01, 0, 3, 0,
     9, 4, 1, 0, 0, 1, 2, 0, 0,
    9, 4, 1, 1, 1, 1, 2, 0, 0,
    7, 0x24, 1, 1, 1, 1, 0,
    11, 0x24, 2, 1, 2, 2, 16, 1, 0x80, 0xBB, 0x00,
    9, 5, 0x01, 0x09, 200, 0, 1, 0, 0,
    7, 0x25, 1, 0x01, 0, 0, 0,
     9, 4, 2, 0, 0, 1, 2, 0, 0,
    9, 4, 2, 1, 1, 1, 2, 0, 0,
    7, 0x24, 1, 4, 1, 1, 0,
    11, 0x24, 2, 1, 2, 2, 16, 1, 0x80, 0xBB, 0x00,
    9, 5, 0x82, 0x05, 200, 0, 1, 0, 0,
    7, 0x25, 1, 0x00, 0, 0, 0
};
static UCHAR MixConfig[512];
static ULONG MixerConfig(int version, unsigned int sources)
{
    const UCHAR *base = version == 1 ? MixUac1 : Uac2;
    ULONG size = version == 1 ? sizeof(MixUac1) : sizeof(Uac2), off, acend = 0, n, at, i, ac = 0;
    UCHAR fu1[] = { 10, 0x24, 6, 16, 1, 1, 3, 0, 0, 0 };
    UCHAR fu2[] = { 18, 0x24, 6, 16, 14, 15, 0, 0, 0, 12, 0, 0, 0, 12, 0, 0, 0, 0 };
    UCHAR selector[10] = { 0, 0x24, 5, 32, 0, 0, 0, 0, 0, 0 };
    UCHAR input[17] = { 0 };
    for (off = 9; off < size; off += base[off]) {
        if (base[off + 1] == 4 && base[off + 6] == 2) { acend = off; break; }
        if (base[off + 1] == 0x24 && base[off + 2] == 1) ac = off;
    }
    memcpy(MixConfig, base, acend); at = acend;
    for (off = 9; off < acend; off += MixConfig[off]) {
        UCHAR *d = MixConfig + off;
        if (d[1] != 0x24) continue;
        if (d[2] == 3 && d[3] == (version == 1 ? 2 : 15)) d[7] = 16;
        if (d[2] == 3 && d[3] == (version == 1 ? 4 : 21)) d[7] = 31;
        if (d[2] == 2 && d[3] == (version == 1 ? 3 : 20)) memcpy(input, d, d[0]);
    }
    n = version == 1 ? sizeof(fu1) : sizeof(fu2);
    memcpy(MixConfig + at, version == 1 ? fu1 : fu2, n); at += n;
    if (version == 1) { fu1[3] = 31; fu1[4] = 32; }
    else { fu2[3] = 31; fu2[4] = 32; }
    memcpy(MixConfig + at, version == 1 ? fu1 : fu2, n); at += n;
    selector[0] = (UCHAR)((version == 1 ? 6 : 7) + sources); selector[4] = (UCHAR)sources;
    selector[5] = version == 1 ? 3 : 20;
    for (i = 1; i < sources; i++) selector[5 + i] = (UCHAR)(32 + i);
    if (version == 2) selector[5 + sources] = 3;
    memcpy(MixConfig + at, selector, selector[0]); at += selector[0];
    for (i = 1; i < sources; i++) {
        input[3] = (UCHAR)(32 + i); input[4] = 3; input[5] = i == 1 ? 6 : 7;
        memcpy(MixConfig + at, input, input[0]); at += input[0];
    }
    n = at - acend;
    memcpy(MixConfig + at, base + acend, size - acend);
    size += n; MixConfig[2] = (UCHAR)size; MixConfig[3] = (UCHAR)(size >> 8);
    off = ac + (version == 1 ? 5 : 6);
    n += (ULONG)MixConfig[off] | ((ULONG)MixConfig[off + 1] << 8);
    MixConfig[off] = (UCHAR)n; MixConfig[off + 1] = (UCHAR)(n >> 8);
    return size;
}
#endif
