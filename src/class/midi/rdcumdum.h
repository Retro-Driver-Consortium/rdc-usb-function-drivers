/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Adapted from WINUSB 1.4-pre; record 0050, section 16.
 */
#ifndef RDCUMDUM_H
#define RDCUMDUM_H
#include "rdcutypes.h"
#ifdef __cplusplus
extern "C" {
#endif
/* ---------------------------------------------------------------- USB MIDI 2.0 (UMP) */
/* Linux midi2.c / ump.c / ump_convert.c: MIDI 1.0 byte messages to Universal MIDI Packets and
   back, the UMP stream messages of endpoint and function block discovery */

#define RDCUMD_MAXFB 8

struct RdcuMdUmpFb {
    UCHAR active;                 /* 80h: announced, | 1 active */
    UCHAR dir;                    /* 1 the block receives (host out), 2 it sends (host in), 3 both */
    UCHAR first, num;             /* groups */
    UCHAR midi1;
    char name[16];
};

struct RdcuMdUmp {
    UCHAR proto;                  /* the protocol the endpoint runs: 1 MIDI 1.0, 2 MIDI 2.0 */
    UCHAR ver;                    /* UMP version (major << 4 | minor), 0: no endpoint info */
    UCHAR fbs;                    /* function blocks announced */
    UCHAR caps;                   /* protocols it supports: 1 MIDI 1.0, 2 MIDI 2.0 */
    USHORT sxo;                    /* output: a SysEx is open on the group */
    UCHAR bank[16][2];            /* output, MIDI 2.0 protocol: bank select of the channels (group 0) */
    UCHAR bankv;
    struct RdcuMdUmpFb fb[RDCUMD_MAXFB];
};

/* the requests of the discovery: endpoint (UMP 1.1, every item), every function block
   (info and name), the stream configuration for the MIDI 1.0 protocol */
#define RDCUMD_UMP_EP_DISCOVERY0    0xF0000101UL
#define RDCUMD_UMP_EP_DISCOVERY1    0x0000001FUL
#define RDCUMD_UMP_FB_DISCOVERY0    0xF010FF03UL
#define RDCUMD_UMP_CONFIG_MIDI1     0xF0050100UL

/* All codec calls: context any; no lock required; never wait. */
ULONG RdcuMdUmpUp(ULONG v, int sb, int db);
int RdcuMdUmpWords(UCHAR type);
int RdcuMdUmpFromEvent(struct RdcuMdUmp *s, const UCHAR *e, ULONG *w);
void RdcuMdUmpStream(struct RdcuMdUmp *s, const ULONG *w);
int RdcuMdUmpToMidi(struct RdcuMdUmp *s, const ULONG *w, UCHAR *m, UCHAR *grp);
int RdcuMdUmpGtbs(const UCHAR *g, int len, struct RdcuMdUmpFb *fb, int max, UCHAR *proto);
int RdcuMdUmpPorts(struct RdcuMdUmp *s, struct RdcuMdUmpFb *gt, int ngt, int max, const char **src);
#ifdef __cplusplus
}
#endif
#endif
