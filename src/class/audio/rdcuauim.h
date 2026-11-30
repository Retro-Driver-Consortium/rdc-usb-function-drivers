/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Implicit feedback (design record 0017, sections 4.2 and 9.6; roadmap
 * questions 352 and 441): the capture endpoint that carries a playback
 * endpoint's feedback, found by the endpoints' usage bits (USB 2.0, 9.6.6)
 * and the function's interfaces, and the count of each capture packet
 * mirrored to a playback packet (USB 2.0, 5.12.4.3). UNTESTED on any device
 * or model, and off: nothing here acts until the host calls
 * RdcuUacImplicitPair. Written here. No system types, no allocation.
 *
 * Contexts in the words of the contract (src/include/rdcuclsv.h): no function
 * here calls a service or a hook; the calls on one UAC_DESC, and on one
 * UAC_IMPLICIT with its UAC_RATE, are made one at a time, the host
 * serialising them.
 */
#ifndef RDCUAUIM_H
#define RDCUAUIM_H
#include "rdcuaudd.h"
#include "rdcuaura.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Gives each asynchronous OUT alternate with no feedback endpoint the capture
 * alternate that paces it (UAC_ALT.Sync...), of a 2.0 or 3.0 function: an IN
 * endpoint of implicit feedback usage, asynchronous, of the same service
 * interval and the same clock entity, whose endpoint number is the playback
 * endpoint's, else on the interface after it; of that interface the
 * alternate of the same number, else the only one. Two interfaces that fit
 * alike: none. Such an alternate is then run (RdcuUacPlanWhy). Returns the
 * alternates paired. Context: work, deferred; lock held or not. Never waits. */
unsigned int RdcuUacImplicitPair(UAC_DESC *desc, int highSpeed);
/* Off again: every pairing forgotten. Context: work, deferred; lock held or
 * not. Never waits. */
void RdcuUacImplicitUnpair(UAC_DESC *desc);

/* The counts on their way from capture to playback. */
#define UAC_IMPLICIT_QUEUE 1024U
#define UAC_IMPLICIT_NONE 0xffffU   /* a place whose count is not known */
typedef struct UAC_IMPLICIT {
    UAC_RATE *Rate;             /* the playback stream's: the nominal cadence and the limits */
    unsigned int CaptureFrame;  /* bytes of a capture frame */
    unsigned int Head, Count;
    unsigned int Mirrored, Filled, Refused, Dropped;
    UAC_WORD Frames[UAC_IMPLICIT_QUEUE];
} UAC_IMPLICIT;

/* rate: initialised for the playback endpoint and not fed by explicit
 * feedback. 0 on invalid arguments. Context: work, deferred; lock held or
 * not. Never waits. */
int RdcuUacImplicitInit(UAC_IMPLICIT *state, UAC_RATE *rate, unsigned int captureFrameBytes);
/* One capture packet, in bus order: ok 0 for one that failed. Its count is
 * taken when its bytes are whole frames, no more than an eighth and a frame
 * from nominal, and fit the playback endpoint; else its place is kept, to be
 * filled at the nominal cadence. 1 when the count was taken (usable feedback,
 * for rdcuaufb.h's deadline). A count that finds the queue full takes the
 * place of the oldest. Context: work, deferred; lock held or not. Never
 * waits. */
int RdcuUacImplicitCapture(UAC_IMPLICIT *state, int ok, unsigned int bytes);
/* The next playback packet's bytes: the oldest count, or the nominal cadence
 * where there is none (the lead-in, a failed packet, a capture that ran
 * dry). Context: work, deferred; lock held or not. Never waits. */
unsigned int RdcuUacImplicitNextBytes(UAC_IMPLICIT *state);

#ifdef __cplusplus
}
#endif
#endif
