/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
/* USBWIN 1.3 sound bridge wire layout (record 0105, section 9). */
#ifndef RDCUAUBW_H
#define RDCUAUBW_H

/* Maximum supported PCM data bytes (record 0105, section 9). */
#define WINBR_PCM_MAX   (1024UL * 1024)

struct winring;
struct winbridge;
/* Mapped receives the actual byte extent starting at the returned header.
   Leave it zero when no mapping is available. */
typedef struct winring *(*WINBR_MAP_RING)(struct winbridge *peer, unsigned long *mapped);

#pragma pack(push, 1)
#define WINBR_MAGIC     0x47524257UL    /* 'WBRG' */
struct winbridge {
    unsigned long  magic;       /* 0  WINBR_MAGIC: the block is in use */
    unsigned long  peer;        /* 4  DOS: seg:off of the other driver's control block */
    unsigned long  phys;        /* 8  producer: ring (struct winring + data), physical */
    unsigned long  lin;         /* 12 producer: ring, linear in the VxD (VMM's address space) */
    unsigned long  size;        /* 16 producer: ring data bytes */
    unsigned long  rate;        /* 20 producer: 16-bit stereo at this rate */
    unsigned short seq;         /* 24 producer: changes when the ring is set up again */
    unsigned char  state;       /* 26 producer: 1 the ring runs; consumer: 1 it plays the ring */
    unsigned char  outs;        /* 27 consumer: USB Audio outputs present (bits 6-0), bit 7
                                   (WINBR_HASMIDI) a USB MIDI output */
    unsigned long  beat;        /* 28 consumer: counts its services of the ring */
};
#define WINBR_HASMIDI   0x80
/* MIDI bytes for the consumer's USB MIDI output (WINAUDIO /USBMIDI: the MPU-401 of the Sound
   Blaster emulation): when the producer's ring has rsv[0] = WINBR_MIDI, this queue follows
   its data (ring + 32 + size) */
#define WINBR_MIDI      0x4944494DUL    /* 'MIDI' */
#define WINBR_MQ        496
struct winbrmidi {
    unsigned long  magic;       /* 0  WINBR_MIDI */
    unsigned long  wr;          /* 4  producer: bytes written */
    unsigned long  rd;          /* 8  consumer: bytes taken */
    unsigned long  rsv;         /* 12 producer: WINBR_MIDIIN when struct winbrmidiin follows and
                                   it wants USB MIDI input (/USBMIDIIN) */
    unsigned char  q[WINBR_MQ]; /* 16 the bytes, at wr / rd modulo WINBR_MQ */
};
/* USB MIDI input for the producer (the MPU-401 of the Sound Blaster emulation): the consumer
   reads its first USB MIDI input into this queue, right after struct winbrmidi */
#define WINBR_MIDIIN    0x4E44494DUL    /* 'MIDN' */
struct winbrmidiin {
    unsigned long  magic;       /* 0  WINBR_MIDIIN */
    unsigned long  wr;          /* 4  consumer: bytes written */
    unsigned long  rd;          /* 8  producer: bytes taken */
    unsigned long  rsv;         /* 12 */
    unsigned char  q[WINBR_MQ]; /* 16 the bytes, at wr / rd modulo WINBR_MQ */
};

#pragma pack(pop)

#endif
