/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * The glue of roadmap question 218 (design record 0017, section 10.3;
 * question 475): one function of the audio core given to the sound engine
 * (rdcuauen.c) as one of its devices, a struct adev, for rdc-usb-dos's
 * hosts. WINUSB's uaudio.c registers a USB audio function with its engine
 * the same way and is the model; none of its code is carried.
 *
 * Each direction has a ring of 16-bit stereo frames at the function's rate,
 * the engine's "hardware ring": the engine mixes its streams and the
 * synthesizer into the playback ring ahead of the position, and converts
 * the capture ring into each recording stream. The core's stream engine
 * (roadmap task 7.10) gives the function's side, RDCU_AUGL_FUNC, and moves
 * the frames: it takes playback frames by RdcuAuGlFill and gives captured
 * frames by RdcuAuGlData, each converting to and from the format on the
 * bus, as winusbaud.h's Fill and Data callbacks do. Until that engine
 * exists the side is a fake in the host tests (tests/host/rdcuautg.c).
 *
 * Contexts in the words of the contract (src/include/rdcuclsv.h):
 * RdcuAuGlAttach and RdcuAuGlDetach are called where the engine's calls
 * are (the host's work context, one at a time with aeng_poll); the engine
 * calls RDCU_AUGL_FUNC's functions from its own calls, so they never wait.
 * RdcuAuGlFill and RdcuAuGlData are called under the same serialization
 * as the engine's calls (rdcuauen.h) and one at a time: they read the
 * engine's state of a direction and its ring, which aeng_poll writes, so a
 * core whose completion runs beside the engine's calls takes the host's
 * serialization first, or hands the frames to its work context. No system
 * header, no allocation: the caller owns the RDCU_AUGL, which stays where
 * it is from its first attach until aeng_shutdown has returned, its detach
 * notwithstanding: the engine keeps every device it was given (rdcuauen.h).
 * A function that comes back is attached again with the same RDCU_AUGL and
 * keeps its number and its settings in the engine.
 */
#ifndef RDCUAUGL_H
#define RDCUAUGL_H
#include "rdcuauen.h"

#define RDCU_AUGL_RING   0x10000UL      /* bytes of each direction's ring (uaudio.c's RINGSZ) */
#define RDCU_AUGL_PERIOD 1024UL         /* bytes of the engine's period (uaudio.c's RINGPER) */

/* The function's side, as the core's stream engine gives it. dir 0
   playback, 1 capture. */
typedef struct RDCU_AUGL_FUNC {
    void *Context;
    /* Begin moving frames in dir at the rate of the attach: 0 begun, else
       the direction does not start. */
    int (*Start)(void *ctx, int dir);
    void (*Stop)(void *ctx, int dir);
    /* ctl MX_*, lr 0..65535 left | right << 16; MX_MASTER only when the
       function has a master volume of its own (Info.HwVolume). May be NULL. */
    void (*SetVolume)(void *ctx, int ctl, u32 lr);
    void (*SelectInput)(void *ctx, int src);       /* AS_*; may be NULL */
    int (*MidiOut)(void *ctx, const u8 *msg, int len);     /* 0 taken, 1 busy, 2 too large; may be NULL */
} RDCU_AUGL_FUNC;

/* The function as the core read it. */
typedef struct RDCU_AUGL_INFO {
    u32 Rate[2];                /* frames a second each direction; 0: none */
    u8 InSources;               /* AS_* the capture side can select */
    u8 InSource;                /* the one selected, 0 none */
    u8 HwVolume;                /* the function's own master volume does MX_MASTER */
    u8 MidiOut;                 /* a MIDI output: the engine sends it MIDI, not the synthesizer */
    u16 Vid, Pid;
    const char *Name;           /* copied, at most 47 characters */
} RDCU_AUGL_INFO;

typedef struct RDCU_AUGL {
    struct adev Dev;            /* the engine's device; its priv is the RDCU_AUGL */
    struct adevops Ops;
    RDCU_AUGL_FUNC Func;
    u32 Pos[2];                 /* bytes into each ring the function has played or captured */
    u8 Ring[2][RDCU_AUGL_RING];
} RDCU_AUGL;

/* Registers the function with the engine: its number there, or -1 when
   the engine has no room or the function has no direction; for a function
   attached before and detached, the number it had, its volumes, mute and
   input source kept where the input is still there. The engine
   then starts and stops each direction as its streams and the synthesizer
   need it. */
int RdcuAuGlAttach(RDCU_AUGL *g, const RDCU_AUGL_INFO *info, const RDCU_AUGL_FUNC *func);

/* The function is gone: the engine stops both directions, marks its
   streams' rings RF_GONE and stops playing to it (aeng_remove). The
   function's Stop is called for a direction that was running. The engine
   still holds g after this; it is given up only by aeng_shutdown. */
void RdcuAuGlDetach(RDCU_AUGL *g);

/* A start failed asynchronously. Serialized with the other glue calls. */
void RdcuAuGlFailed(RDCU_AUGL *g, int dir);
/* A failed direction restarted. Serialized with the other glue calls. */
void RdcuAuGlResumed(RDCU_AUGL *g, int dir);

/* Playback: n frames of 16-bit stereo for the bus, the engine's from its
   ring at the position, which moves on; silence while the direction is
   not running. */
void RdcuAuGlFill(RDCU_AUGL *g, s16 *frames, u32 n);

/* Capture: n frames of 16-bit stereo from the bus into the ring at the
   position, which moves on; dropped while the direction is not running. */
void RdcuAuGlData(RDCU_AUGL *g, const s16 *frames, u32 n);

#endif
