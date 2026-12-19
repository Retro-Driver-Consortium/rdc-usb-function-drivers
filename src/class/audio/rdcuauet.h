/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * What the sound engine and the synthesizer (rdcuauen.c, rdcuausy.c, from
 * WINUSB 1.4-pre's aeng.c and synth.c) take from outside themselves (design
 * record 0017, section 10; roadmap questions 473 and 474), written here:
 *   - the base types and MIN of WINUSB 1.4-pre's src/core/core.h (its lines
 *     5-12 and 20), the 64-bit ones by the names each compiler has;
 *   - facts of its src/inc/winapi.h (lines 616-618, 621, 643-655, 657-661,
 *     663-667, 669-677 and 689-693), with the values there: the shared
 *     ring's header and flags (struct winring, RF_*), the device
 *     capabilities, input sources, mixer controls and stream controls
 *     (WINAC_*, AS_*, MX_*, AC_*) and the answers (WINE_*). They are the
 *     layout the host's programming interface shares with its clients (on
 *     rdc-usb-dos, WINSOUND.DRV), which the host keeps; the engine reads them
 *     as WINUSB 1.4-pre's does;
 *   - struct aehost, the host's table, given to aeng_init: in place of
 *     WINUSB 1.4-pre's plat_ms, plat_sysrm, plat_mode, the CPU's cache flush
 *     and the control block's /NOSYNTH.
 * No system header, no C library.
 */
#ifndef RDCUAUET_H
#define RDCUAUET_H

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned long u32;
typedef signed char s8;
typedef signed short s16;
typedef signed long s32;
#if defined(_MSC_VER) || defined(__WATCOMC__)
typedef unsigned __int64 u64;
typedef __int64 s64;
#else
typedef unsigned long long u64;
typedef long long s64;
#endif

#ifndef NULL
#define NULL ((void *)0)
#endif

#define MIN(a, b) ((a) < (b) ? (a) : (b))

/* winapi.h, "sound" */
#define WINRING_MAGIC    0x47523357UL    /* 'WINRG' */
struct winring {                 /* 32-byte header + data */
    unsigned long  magic;
    unsigned long  size;        /* data bytes, multiple of the frame size */
    unsigned long  wr;          /* producer: total bytes written */
    unsigned long  rd;          /* consumer: total bytes taken */
    unsigned long  pos;         /* playback: bytes heard so far; capture: bytes recorded */
    unsigned long  flags;       /* RF_* */
    unsigned long  rsv[2];
};
#define RF_UNDERRUN     0x0001
#define RF_OVERRUN      0x0002
#define RF_GONE         0x0004  /* device removed */

#define WINAC_OUT        0x01
#define WINAC_IN         0x02
#define WINAC_MIDI       0x04    /* MIDI output (USB MIDI) */
#define WINAC_SYNTH      0x08    /* built-in synthesizer on this device */
#define WINAC_MIDIIN     0x10    /* MIDI input (USB MIDI) */

#define AS_MIC          0x01    /* input sources */
#define AS_LINE         0x02
#define AS_CD           0x04
#define AS_AUX          0x08
#define AS_MIX          0x10

#define MX_MASTER       0       /* volumes: left | right << 16, 0..65535 */
#define MX_WAVE         1
#define MX_SYNTH        2
#define MX_INGAIN       3
#define MX_CD           4
#define MX_LINE         5
#define MX_COUNT        6
#define MX_SRC          0x100   /* aeng_mix: input source (AS_*) */
#define MX_MUTE         0x101   /* aeng_mix: master mute */

#define AC_START        1       /* aeng_ctl */
#define AC_PAUSE        2
#define AC_RESET        3       /* stop and forget queued data */
#define AC_CLOSE        4
#define AC_VOLUME       5       /* stream volume: left | right << 16 */

#define WINE_OK          0
#define WINE_BADFN       1
#define WINE_NODEV       2
#define WINE_BUSY        5

#include "rdcuaubw.h"

/* The host's table (question 474). Every function is called from the
   engine's own calls (aeng_poll, aeng_tick, aeng_open and the others), in
   the context the host makes them in; none may call into the engine. */
struct aehost {
    u32 (*ms)(void);                /* a count of milliseconds, wrapping; NULL: always 0 */
    struct winring *(*ring)(u32 at);    /* the ring of a stream opened by aeng_open at address at:
                                       NULL when there is none there */
    void (*flush)(void *p, u32 n);  /* write back the CPU's caches over a ring a device reads
                                       or writes by DMA; NULL: none needed */
    u32 lat;                        /* how far ahead to mix, ms (WINUSB 1.4-pre: 70 in its VxD,
                                       400 on DOS) */
    u32 latlow;                     /* the same while serviced at the RTC rate (aeng_lowlat;
                                       70 in its VxD, 40 on DOS) */
    u32 cush;                       /* cushion of a real-time stream's start, ms (25, 120) */
    u32 cushlow;                    /* the same at the RTC rate (25, 15) */
    u8 nosynth;                     /* no synthesizer (WINUSB 1.4-pre's /NOSYNTH) */
    u32 magic;                      /* 0 keeps WINRING_MAGIC */
    /* A bridge needs all three calls. Peer returns the current producer or NULL.
       Ring maps its header, data and advertised queues. A returned ring stays
       mapped until the next peer lookup or shutdown, including between polls.
       Publish exposes the consumer block, which lives in the engine. */
    struct winbridge *(*bridge_peer)(void);
    struct winring *(*bridge_ring)(struct winbridge *peer);
    void (*bridge_publish)(struct winbridge *consumer);
};

#endif
