/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * The pacing of a device's control requests (design record 0017, sections 4.2
 * and 9.9; roadmap questions 360 and 444): one request outstanding, volume and
 * mute writes coalesced, polls only of what changes, the streaming alternate
 * kept a while after a stop, and a device that does not answer left alone.
 * Decisions only: the host makes the requests and serialises the calls. The
 * figures have been read on no device, emulated or real. Written here. No
 * system types, no allocation.
 *
 * now is a millisecond count of 32 bits that may wrap, every 49 days or so: a
 * step last made a whole turn ago is held back at most by its own figure.
 *
 * Contexts in the words of the contract (src/include/rdcuclsv.h): no function
 * here calls a service or a hook; each is "Context: work, deferred; lock held
 * or not. Never waits.", and the calls on one UAC_PACE, with its UAC_PACE_ALTs,
 * are made one at a time, the host serialising them.
 */
#ifndef RDCUAUPC_H
#define RDCUAUPC_H
#ifdef __cplusplus
extern "C" {
#endif

#define UAC_PACE_NONE 0xFFFFFFFFUL      /* a setting that was not read: its default */
typedef struct UAC_PACE_SETTINGS {
    unsigned long WriteMs;      /* between two level writes to one unit: 10, at most 1000 */
    unsigned long PollMs;       /* between two polls: 1000, at least that, at most 60000 */
    unsigned long HoldMs;       /* an alternate is kept after it is selected: 200, at most 10000 */
    unsigned long ReleaseMs;    /* and after a stop: 2000, at most 60000 */
} UAC_PACE_SETTINGS;
/* Raw readings brought into range. Context: work, deferred; lock held or not.
 * Never waits. */
void RdcuUacPaceSettings(UAC_PACE_SETTINGS *settings);

#define UAC_PACE_SLOTS 64       /* controls with a write waiting or under way */
typedef struct UAC_PACE_WRITE {
    unsigned char Entity, Selector, Channel;
    int Value;
} UAC_PACE_WRITE;

/* What RdcuUacPaceNext and RdcuUacPaceBegin answer. */
#define UAC_PACE_SEND 0U        /* make the request now; RdcuUacPaceDone when it is over */
#define UAC_PACE_WAIT 1U        /* not before *waitMs */
#define UAC_PACE_IDLE 2U        /* nothing to send */
#define UAC_PACE_BUSY 3U        /* a request is outstanding */
#define UAC_PACE_SILENT 4U      /* the device did not answer: nothing more is sent */
/* How a request ended. */
#define UAC_PACE_DONE 0U
#define UAC_PACE_REFUSED 1U     /* a stall or an error: it answered */
#define UAC_PACE_TIMEOUT 2U     /* it did not */

typedef struct UAC_PACE {
    UAC_PACE_SETTINGS Settings;
    unsigned int Busy, Silent;
    unsigned int Coalesced, Sent, Refused, Lost;    /* for a log */
    unsigned int Change, Polled;
    unsigned long PolledAt;
    unsigned int Turn;                              /* the slot looked at first */
    unsigned long SentAt[256];                      /* the last write to each unit */
    unsigned char Written[256];
    unsigned char Waiting[UAC_PACE_SLOTS];
    UAC_PACE_WRITE Slot[UAC_PACE_SLOTS];
} UAC_PACE;

/* At an arrival, and only then: nothing else clears a device that did not
 * answer. settings NULL: the defaults. Context: work, deferred; lock held or
 * not. Never waits. */
void RdcuUacPaceInit(UAC_PACE *pace, const UAC_PACE_SETTINGS *settings);

/* A volume or mute asked for. One already waiting for the same control takes
 * the new value. 1 kept; 0 not (no slot, or the device did not answer).
 * Context: work, deferred; lock held or not. Never waits. */
int RdcuUacPaceWrite(UAC_PACE *pace, unsigned int entity, unsigned int selector, unsigned int channel, int value);
/* The next write to make, by turns, if one may be made now. SEND: *write is it
 * and the request is outstanding. A value asked for while it is under way
 * waits in its turn, so the last is always sent. *waitMs is set for WAIT.
 * Context: work, deferred; lock held or not. Never waits. */
unsigned int RdcuUacPaceNext(UAC_PACE *pace, unsigned long now, UAC_PACE_WRITE *write, unsigned long *waitMs);
/* Any other request (a clock, a selector, a range, a poll, SET_INTERFACE): SEND,
 * BUSY or SILENT. Context: work, deferred; lock held or not. Never waits. */
unsigned int RdcuUacPaceBegin(UAC_PACE *pace);
/* The outstanding request is over. A write that was refused is not sent again.
 * TIMEOUT: the device is not answering; what waits is dropped.
 * Context: work, deferred; lock held or not. Never waits. */
void RdcuUacPaceDone(UAC_PACE *pace, unsigned int result);

/* Something a poll would find may have changed (a host's change, an interrupt).
 * RdcuUacPacePoll: 1 when a poll may be made now, which it then counts as
 * made: never while nothing changes, nor within PollMs of the last.
 * Each: Context: work, deferred; lock held or not. Never waits. */
void RdcuUacPaceChanged(UAC_PACE *pace);
int RdcuUacPacePoll(UAC_PACE *pace, unsigned long now);

/* One streaming interface's alternate. */
typedef struct UAC_PACE_ALT {
    unsigned int Selected;      /* the alternate the device is at; 0 none */
    unsigned int Running;
    unsigned long At, Stopped;
} UAC_PACE_ALT;
#define UAC_ALT_SET 0U          /* make SET_INTERFACE, then RdcuUacPaceAltDone */
#define UAC_ALT_KEEP 1U         /* it is there already: none needed */
#define UAC_ALT_WAIT 2U         /* not before *waitMs */
#define UAC_ALT_NONE 3U         /* nothing to do */
/* Context of each of the five below: work, deferred; lock held or not. Never
 * waits. */
void RdcuUacPaceAltInit(UAC_PACE_ALT *alt);
/* A start at `alternate` (not 0). */
unsigned int RdcuUacPaceAltStart(UAC_PACE_ALT *alt, const UAC_PACE *pace, unsigned int alternate,
                                 unsigned long now, unsigned long *waitMs);
void RdcuUacPaceAltStop(UAC_PACE_ALT *alt, unsigned long now);
/* Whether the interface is to be put back to alternate 0: SET, WAIT or NONE. */
unsigned int RdcuUacPaceAltRelease(const UAC_PACE_ALT *alt, const UAC_PACE *pace, unsigned long now,
                                   unsigned long *waitMs);
/* SET_INTERFACE to `alternate` (0 included) succeeded; and a stream is
 * running on it (running), or not. */
void RdcuUacPaceAltDone(UAC_PACE_ALT *alt, unsigned int alternate, unsigned int running, unsigned long now);

#ifdef __cplusplus
}
#endif
#endif
