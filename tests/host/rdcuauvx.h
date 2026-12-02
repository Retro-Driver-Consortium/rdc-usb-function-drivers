/* rdcuauvx.h - the audio vectors (design record 0017, section 5; roadmap task
 * 7.6): configurations built here from the specifications' descriptor tables
 * as facts, and a fake device that answers the class requests; the check
 * helpers and the captured-set loader are rdcuautx.h, included here. The vectors
 * run on usb-wdm-free's shared files as they arrived (rdcuaubt.c) and on
 * the merged core (rdcuauvt.c).
 *
 * Define RDCU_AUDIO_FIXTURES_DEFINE in one unit to provide the shared
 * vectors and fake device.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUAUVX_H
#define RDCUAUVX_H

#include "rdcuautx.h"
#include <string.h>

/* A layout: what varies between the vectors. */
typedef struct VXL {
    unsigned int Outs;          /* playback terminals: 1, or 2 (a second output) */
    unsigned int Capture;       /* a capture stream */
    unsigned int Clock;         /* 0 a source; 1 a one-input selector over it; 2 a multiplier over
                                 * it; 3 a two-input selector over sources 40 and 41; 4 a selector
                                 * whose input is itself */
    unsigned int ReadOnly;      /* the source's frequency is read only */
    unsigned int Attr;          /* the playback data endpoint's bmAttributes */
    unsigned int Extra;         /* a second IN isochronous endpoint: 0 none, 1 feedback usage, 2 data usage */
    unsigned int FbPacket;      /* its wMaxPacketSize */
    unsigned int Packet;        /* the playback endpoint's wMaxPacketSize */
    unsigned int Packet2;       /* a second alternate of the same format with this packet; 0 none */
    unsigned int Formats;       /* bmFormats */
    unsigned int Subslot, Bits;
    unsigned int CapFormats;    /* the capture alternate's bmFormats; 0 the same */
    unsigned int TwoFu;         /* two feature units on the playback path */
    int TotalDelta;             /* added to the AC header's total (a wrong total) */
    unsigned int CapAttr;       /* the capture endpoint's bmAttributes */
    unsigned int BadAlt;        /* a further alternate whose format descriptor is one byte short */
} VXL;

#define VX_MAXR 40
typedef struct VXDEV {
    unsigned int Cur[256];              /* a source's frequency, a selector's input */
    unsigned int Ranges[256];           /* a source's subranges; 0 none: the RANGE request stalls */
    unsigned int R[2][VX_MAXR][3];      /* [0] source 40, [1] every other one: min, max, res */
    unsigned int Num[256], Den[256];    /* a multiplier's ratio */
    unsigned int Invalid[256];
    unsigned int IgnoreSet[256];        /* a SET is answered and does nothing */
    unsigned int RangeStalls;           /* a RANGE request longer than the count stalls */
    unsigned int RangeCut;              /* it is answered, two bytes short */
    unsigned int CurStalls[256];        /* CUR of the entity stalls */
    unsigned int FailUnit, FailSel;     /* a feature unit whose SET of this control stalls; 0 none */
    unsigned int Requests, MulRequests, Sets, SetCur[256], FuSets[256];
    unsigned int Mute[256], Vol[256];
} VXDEV;

extern unsigned char VxB[8192];
extern unsigned int VxN;
extern VXDEV Fd;
extern int VxMultiplier;

void VxD(const char *hex);
void VxB1(unsigned int v);
void VxB2(unsigned int v);
void VxConfig(void);
void VxEnd(void);
void VxIface(unsigned int num, unsigned int alt, unsigned int eps, unsigned int sub, unsigned int proto);
void VxEp(unsigned int addr, unsigned int attr, unsigned int packet, unsigned int interval);
void Vx2(const VXL *l);
VXL VxPlain(void);
void Vx1(unsigned int attr, unsigned int sync, unsigned int extra);
void VxDevice(void);
void Vx32(unsigned char *p, unsigned int v);
int VxRequest(unsigned int entity, int in, unsigned int request, unsigned int selector,
                     unsigned int channel, unsigned char *b, unsigned int len);

#ifdef RDCU_AUDIO_FIXTURES_DEFINE

/* -- the configuration under construction ----------------------------------- */

unsigned char VxB[8192];
unsigned int VxN;

/* One descriptor: its first byte is its length. */
void VxD(const char *hex)
{
    unsigned int v;
    while (*hex) {
        if (*hex == ' ') { hex++; continue; }
        sscanf(hex, "%2x", &v);
        VxB[VxN++] = (unsigned char)v;
        hex += 2;
    }
}

void VxB1(unsigned int v) { VxB[VxN++] = (unsigned char)v; }
void VxB2(unsigned int v) { VxB1(v & 0xff); VxB1(v >> 8 & 0xff); }
static void VxB4(unsigned int v) { VxB2(v); VxB2(v >> 16); }

void VxConfig(void) { VxN = 0; VxD("09 02 00 00 00 01 00 80 32"); }

/* The total length and the interface count, from what is there. */
void VxEnd(void)
{
    unsigned int off, n = 0;
    for (off = 9; off < VxN; off += VxB[off]) if (VxB[off + 1] == 4 && !VxB[off + 3]) n++;
    VxB[2] = (unsigned char)VxN; VxB[3] = (unsigned char)(VxN >> 8); VxB[4] = (unsigned char)n;
}

void VxIface(unsigned int num, unsigned int alt, unsigned int eps, unsigned int sub, unsigned int proto)
{
    VxD("09 04"); VxB1(num); VxB1(alt); VxB1(eps); VxB1(1); VxB1(sub); VxB1(proto); VxB1(0);
}

void VxEp(unsigned int addr, unsigned int attr, unsigned int packet, unsigned int interval)
{
    VxD("07 05"); VxB1(addr); VxB1(attr); VxB2(packet); VxB1(interval);
}

/* -- USB Audio 2.0 ---------------------------------------------------------- */

static void VxStream(unsigned int iface, unsigned int alt, unsigned int term, const VXL *l,
                     unsigned int packet, unsigned int addr)
{
    VxIface(iface, alt, l->Extra ? 2 : 1, 2, 0x20);
    VxD("10 24 01"); VxB1(term); VxB1(0); VxB1(1); VxB4(l->Formats); VxB1(2); VxB4(3); VxB1(0);
    VxD("06 24 02 01"); VxB1(l->Subslot); VxB1(l->Bits);
    VxEp(addr, l->Attr, packet, 1);
    VxD("08 25 01 00 00 00 00 00");
    if (l->Extra) VxEp(addr | 0x80, l->Extra == 1 ? 0x11 : 0x05, l->FbPacket, 4);
}

void Vx2(const VXL *l)
{
    unsigned int start, total, hdr, clk = l->Clock == 0 ? 40 : 42, ifs = 1 + l->Outs + (l->Capture ? 1 : 0);
    VxConfig();
    VxD("08 0b 00"); VxB1(ifs); VxD("01 00 20 00");
    VxIface(0, 0, 0, 1, 0x20);
    start = VxN;
    VxD("09 24 01 00 02 08 00 00 00"); hdr = start;
    VxD("08 24 0a 28 01"); VxB1(l->ReadOnly ? 1 : 7); VxD("00 00");
    if (l->Clock == 3) VxD("08 24 0a 29 01 07 00 00");
    if (l->Clock == 1) VxD("08 24 0b 2a 01 28 03 00");
    if (l->Clock == 2) VxD("07 24 0c 2a 28 05 00");
    if (l->Clock == 3) VxD("09 24 0b 2a 02 28 29 03 00");
    if (l->Clock == 4) VxD("08 24 0b 2a 01 2a 03 00");
    /* Playback: 1 -> FU 2 (-> FU 4) -> OT 3, and 11 -> OT 13. */
    VxD("11 24 02 01 01 01 00"); VxB1(clk); VxD("02 03 00 00 00 00 00 00 00");
    VxD("12 24 06 02 01 0f 00 00 00 0f 00 00 00 0f 00 00 00 00");
    if (l->TwoFu) VxD("12 24 06 04 02 0f 00 00 00 0f 00 00 00 0f 00 00 00 00");
    VxD("0c 24 03 03 01 03 00"); VxB1(l->TwoFu ? 4 : 2); VxB1(clk); VxD("00 00 00");
    if (l->Outs > 1) {
        VxD("11 24 02 0b 01 01 00"); VxB1(clk); VxD("02 03 00 00 00 00 00 00 00");
        VxD("0c 24 03 0d 02 06 00 0b"); VxB1(clk); VxD("00 00 00");
    }
    if (l->Capture) {
        VxD("11 24 02 15 01 02 00"); VxB1(clk); VxD("02 03 00 00 00 00 00 00 00");
        VxD("0c 24 03 16 01 01 00 15"); VxB1(clk); VxD("00 00 00");
    }
    total = VxN - start + (unsigned int)l->TotalDelta;
    VxB[hdr + 6] = (unsigned char)total; VxB[hdr + 7] = (unsigned char)(total >> 8);
    VxIface(1, 0, 0, 2, 0x20);
    VxStream(1, 1, 1, l, l->Packet, 1);
    if (l->Packet2) VxStream(1, 2, 1, l, l->Packet2, 1);
    if (l->BadAlt) {
        VxIface(1, 3, 1, 2, 0x20);
        VxD("10 24 01"); VxB1(1); VxB1(0); VxB1(1); VxB4(1); VxB1(2); VxB4(3); VxB1(0);
        VxD("05 24 02 01 02");
        VxEp(1, 5, 200, 1);
        VxD("08 25 01 00 00 00 00 00");
    }
    if (l->Outs > 1) {
        VxIface(2, 0, 0, 2, 0x20);
        VxStream(2, 1, 11, l, l->Packet, 2);
    }
    if (l->Capture) {
        VXL c = *l;
        c.Extra = 0; c.Attr = l->CapAttr;
        if (l->CapFormats) c.Formats = l->CapFormats;
        VxIface(1 + l->Outs, 0, 0, 2, 0x20);
        VxStream(1 + l->Outs, 1, 22, &c, 200, 0x83);
    }
    VxEnd();
}

/* A plain stereo 16-bit layout: asynchronous, an explicit feedback endpoint. */
VXL VxPlain(void)
{
    VXL l;
    memset(&l, 0, sizeof(l));
    l.Outs = 1; l.Attr = 0x05; l.Extra = 1; l.FbPacket = 4; l.Packet = 112;
    l.Formats = 1; l.Subslot = 2; l.Bits = 16; l.CapAttr = 0x05;
    return l;
}

/* -- USB Audio 1.0 ---------------------------------------------------------- */

/* Stereo 16-bit playback at 44.1 and 48 kHz, full speed: attr the data
 * endpoint's bmAttributes, sync its bSynchAddress, extra a further IN
 * isochronous endpoint's address (0 none). */
void Vx1(unsigned int attr, unsigned int sync, unsigned int extra)
{
    VxConfig();
    VxIface(0, 0, 0, 1, 0);
    VxD("09 24 01 00 01 28 00 01 01");
    VxD("0c 24 02 01 01 01 00 02 03 00 00 00");
    VxD("0a 24 06 02 01 01 01 02 02 00");
    VxD("09 24 03 03 01 03 00 02 00");
    VxIface(1, 0, 0, 2, 0);
    VxIface(1, 1, extra ? 2 : 1, 2, 0);
    VxD("07 24 01 01 01 01 00");
    VxD("0e 24 02 01 02 02 10 02 44 ac 00 80 bb 00");
    VxD("09 05 01"); VxB1(attr); VxB2(200); VxB1(1); VxB1(0); VxB1(sync);
    VxD("07 25 01 01 00 00 00");
    if (extra) { VxD("09 05"); VxB1(extra); VxB1(1); VxB2(3); VxB1(1); VxB1(1); VxB1(0); }
    VxEnd();
}

/* -- the fake device -------------------------------------------------------- */


VXDEV Fd;

void VxDevice(void)
{
    unsigned int i;
    memset(&Fd, 0, sizeof(Fd));
    for (i = 0; i < 256; i++) { Fd.Num[i] = Fd.Den[i] = 1; Fd.Cur[i] = 48000; Fd.Ranges[i] = 2; }
    Fd.Cur[42] = 1;
    for (i = 0; i < 2; i++) {
        Fd.R[i][0][0] = Fd.R[i][0][1] = 44100;
        Fd.R[i][1][0] = Fd.R[i][1][1] = 48000;
    }
}

void Vx32(unsigned char *p, unsigned int v)
{
    p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24);
}

/* One class request to the control interface: entity, in (1 a read), the
 * request code, selector, channel. Returns the bytes moved, or -1 (a stall).
 * The entity's kind is given by its id, as the layouts here have them: 40 and
 * 41 clock sources, 42 a selector or multiplier (MulRequests counts requests
 * answered with a ratio), any other a feature unit. */
int VxMultiplier;                /* entity 42 is a multiplier */
int VxRequest(unsigned int entity, int in, unsigned int request, unsigned int selector,
                     unsigned int channel, unsigned char *b, unsigned int len)
{
    unsigned int i, n, v = 0;
    (void)channel;
    Fd.Requests++;
    if (entity == 40 || entity == 41) {
        if (selector == 2) {
            if (!in || len < 1) return -1;
            b[0] = (unsigned char)!Fd.Invalid[entity];
            return 1;
        }
        if (request == 2) {
            unsigned char a[2 + 12 * VX_MAXR];
            if (!in || !Fd.Ranges[entity]) return -1;
            n = Fd.Ranges[entity];
            a[0] = (unsigned char)n; a[1] = 0;
            for (i = 0; i < n; i++) {
                Vx32(a + 2 + 12 * i, Fd.R[entity - 40][i][0]);
                Vx32(a + 6 + 12 * i, Fd.R[entity - 40][i][1]);
                Vx32(a + 10 + 12 * i, Fd.R[entity - 40][i][2]);
            }
            n = 2 + 12 * n;
            if (len > 2 && Fd.RangeStalls) return -1;
            if (n > len) n = len;
            if (len > 2 && Fd.RangeCut) n -= 2;
            memcpy(b, a, n);
            return (int)n;
        }
        if (Fd.CurStalls[entity] || len < 4) return -1;
        if (in) { Vx32(b, Fd.Cur[entity]); return 4; }
        Fd.Sets++; Fd.SetCur[entity]++;
        if (!Fd.IgnoreSet[entity]) Fd.Cur[entity] = b[0] | b[1] << 8 | b[2] << 16 | (unsigned int)b[3] << 24;
        return 4;
    }
    if (entity == 42) {
        if (VxMultiplier) {
            Fd.MulRequests++;
            if (!in || len < 2) return -1;
            v = selector == 1 ? Fd.Num[entity] : Fd.Den[entity];
            b[0] = (unsigned char)v; b[1] = (unsigned char)(v >> 8);
            return 2;
        }
        if (len < 1) return -1;
        if (in) { b[0] = (unsigned char)Fd.Cur[entity]; return 1; }
        Fd.Sets++; Fd.SetCur[entity]++;
        if (!Fd.IgnoreSet[entity]) Fd.Cur[entity] = b[0];
        return 1;
    }
    if (in) {
        if (selector == 1) { b[0] = (unsigned char)Fd.Mute[entity]; return 1; }
        if (request == 2) {
            static const unsigned char range[8] = { 1, 0, 0x00, 0xc0, 0x00, 0x06, 0x80, 0x00 };
            n = len < 8 ? len : 8;
            memcpy(b, range, n);
            return (int)n;
        }
        if (request == 0x82) { b[0] = 0x00; b[1] = 0xc0; return 2; }
        if (request == 0x83) { b[0] = 0x00; b[1] = 0x06; return 2; }
        if (request == 0x84) { b[0] = 0x80; b[1] = 0x00; return 2; }
        b[0] = (unsigned char)Fd.Vol[entity]; b[1] = (unsigned char)(Fd.Vol[entity] >> 8);
        return 2;
    }
    if (Fd.FailUnit == entity && Fd.FailSel == selector) return -1;
    Fd.Sets++; Fd.FuSets[entity]++;
    if (selector == 1) Fd.Mute[entity] = b[0];
    else Fd.Vol[entity] = b[0] | b[1] << 8;
    return (int)len;
}

#endif
#endif
