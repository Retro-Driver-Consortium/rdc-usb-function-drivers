/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * The capture side's writes (design record 0017, sections 4.2 and 9.8; roadmap
 * question 442): the chooser moved to a source of the capture graph
 * (rdcuaucp.h), and the volume and mute of a source's level controls. Nothing
 * is written until the host asks. Each call but RdcuUacCapSlot makes its
 * requests through the host's hook and returns when they are over: in the
 * words of the contract (src/include/rdcuclsv.h), context work, lock not
 * held, and it may wait; the calls for one function are made one at a time,
 * the host serialising them. Written here. No system types, no allocation.
 */
#ifndef RDCUAUCA_H
#define RDCUAUCA_H
#include "rdcuaucp.h"
#ifdef __cplusplus
extern "C" {
#endif

/* The host's side: UAC_LEVEL_OPS.Feature's form, the unit any entity of the
 * function (a Selector Unit's one control is selector 1, channel 0). A status
 * of 0 or above is success; got NULL: exactly size bytes or a failure. */
typedef struct UAC_CAP_HOST {
    long (*Feature)(void *context, UAC_BYTE unit, unsigned long selector, unsigned long channel, int read,
                    unsigned long attribute, void *bytes, unsigned long size, unsigned long *got);
    void *Context;
    const UAC_CLAIMS *Claims;       /* NULL: nothing is held by another endpoint */
    unsigned int Holder;            /* this endpoint's number there */
    unsigned long Writes, Failures; /* SETs made, requests that failed */
    long LastStatus;                /* the last failure's */
} UAC_CAP_HOST;

/* RdcuUacCapSelect's answers beside UAC_OK. */
#define UAC_SELECT_NONE 20      /* no such source, or the graph is incomplete: nothing sent */
#define UAC_SELECT_HELD 21      /* another endpoint holds one of its selectors: nothing sent */
#define UAC_SELECT_FIXED 22     /* a selector that cannot be set is elsewhere: nothing written */
#define UAC_SELECT_FAILED 23    /* refused, or it did not move: put back as it was */

/* Moves the chooser to source s (1..SourceCount): its inner selectors first,
 * so the stream changes once, at the chooser. A selector already there is not
 * written; one that can be read is read back.
 * Context: work; lock not held. May wait, in the host's hook. */
int RdcuUacCapSelect(UAC_CAP_HOST *host, const UAC_DESC *desc, const UAC_CAP_GRAPH *graph, unsigned int s);

/* The range of one volume control of a source's level (RdcuUacCapPick): slot 0
 * the master, else a logical channel. A capture range is offered whole, gain
 * above 0 dB included: a microphone's is there to be used. 1 read, 0 not.
 * Context: work; lock not held. May wait, in the host's hook. */
int RdcuUacCapRange(UAC_CAP_HOST *host, const UAC_DESC *desc, const UAC_CAP_LEVEL *level, unsigned int slot,
                    UAC_VOL_RANGE *range);

/* Whether slot is one of the level's volume (mute 0) or mute (1) controls.
 * Context: work, deferred; lock held or not. Never waits. */
int RdcuUacCapSlot(const UAC_CAP_LEVEL *level, int mute, unsigned int slot);

/* Writes levels (KS units, one a node channel) by the ranges read, in the
 * slots whose bit of have is set: the master to the loudest, a channel to
 * its own. One that fails does not stop the others. Returns the controls
 * set; *asked how many there were to set.
 * Context: work; lock not held. May wait, in the host's hook. */
unsigned int RdcuUacCapVolume(UAC_CAP_HOST *host, const UAC_CAP_LEVEL *level, const UAC_VOL_RANGE *ranges,
                              unsigned int have, const long *levels, unsigned int channels,
                              unsigned int *asked);
/* Every mute control of the level, as RdcuUacCapVolume.
 * Context: work; lock not held. May wait, in the host's hook. */
unsigned int RdcuUacCapMute(UAC_CAP_HOST *host, const UAC_CAP_LEVEL *level, int mute, unsigned int *asked);

/* What the device says: 1 with *value (volume in 1/256 dB, UAC_VOL_SILENCE
 * included; mute 0 or 1), 0 when it cannot be read.
 * Context: work; lock not held. May wait, in the host's hook. */
int RdcuUacCapRead(UAC_CAP_HOST *host, const UAC_CAP_LEVEL *level, int mute, unsigned int slot, int *value);

#ifdef __cplusplus
}
#endif
#endif
