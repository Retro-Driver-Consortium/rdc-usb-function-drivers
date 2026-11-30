/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * What is around explicit feedback (design record 0017, sections 4.2 and 9.5):
 * what a stream does when feedback stops, the host's choice (roadmap question
 * 351), and the detection of a device whose values are in another format, off
 * unless the host turns it on (question 440). Written here over rdcuaura.h and
 * rdcuauwa.h. No system types, no allocation; one caller owns all state.
 *
 * Contexts in the words of the contract (src/include/rdcuclsv.h): every
 * function here calls no service and no hook, so each may be called in work
 * or deferred, the lock held or not, and never waits; the calls on one
 * UAC_LOSS or one UAC_DETECT (with its UAC_RATE) are made one at a time, the
 * host serialising them.
 */
#ifndef RDCUAUFB_H
#define RDCUAUFB_H
#include "rdcuaura.h"
#include "rdcuauwa.h"
#ifdef __cplusplus
extern "C" {
#endif

/* -- feedback lost ---------------------------------------------------------- */

/* The host's policy. Either way the cadence keeps the last good rate (or the
 * nominal one, before any) and the loss is counted and reported. */
#define UAC_LOSS_END 0U          /* the stream is to be ended, as usb-wdm-free's uac2 */
#define UAC_LOSS_PLAY 1U         /* it plays on */

/* What RdcuUacLossCheck answers. */
#define UAC_LOSS_NONE 0U         /* nothing new */
#define UAC_LOSS_BEGAN 1U        /* UAC_LOSS_PLAY: feedback was lost just now; said once a loss */
#define UAC_LOSS_STOP 2U         /* UAC_LOSS_END: the stream is to be ended; said until it is */

typedef struct UAC_LOSS {
    unsigned int Policy;
    unsigned int Active;        /* a usable value has come */
    unsigned int Lost, Off;
    unsigned int Losses, Returns;
    UAC_WATCH_TICK Last;        /* the last usable value, or the stream's start */
    unsigned long PacketUs, UnusableUs, QuietUs, From;
} UAC_LOSS;

/* now: rdcuauwa.h's monotonic 100 ns clock. interval: the feedback endpoint's
 * bInterval. A policy that is neither is UAC_LOSS_END.
 * Context: work, deferred; lock held or not. Never waits. */
void RdcuUacLossInit(UAC_LOSS *loss, unsigned int policy, int highSpeed, unsigned int interval,
                     UAC_WATCH_TICK now);
/* A usable feedback packet (a value, or a keepalive once there has been one),
 * come back as completion number stamp. 1 when it ended a loss.
 * Context: work, deferred; lock held or not. Never waits. */
int RdcuUacLossValue(UAC_LOSS *loss, UAC_WATCH_TICK now, unsigned long stamp);
/* A feedback transfer of `packets` packets came back with nothing usable (not
 * one that was cancelled).
 * Context: work, deferred; lock held or not. Never waits. */
void RdcuUacLossBad(UAC_LOSS *loss, unsigned long packets);
/* A data transfer of spanUs came back, as completion number stamp.
 * Context: work, deferred; lock held or not. Never waits. */
void RdcuUacLossData(UAC_LOSS *loss, unsigned long stamp, unsigned long spanUs);
/* The host stopped polling feedback for the rest of the stream (UAC_FB_OFF of
 * RdcuUacPlanFbRefused: the stack's refusal, not the device's silence). Counted
 * as a loss; the stream plays on under either policy.
 * Context: work, deferred; lock held or not. Never waits. */
void RdcuUacLossOff(UAC_LOSS *loss);
/* Whether feedback is lost by now: past both deadlines of rdcuauwa.h.
 * Context: work, deferred; lock held or not. Never waits. */
unsigned int RdcuUacLossCheck(UAC_LOSS *loss, UAC_WATCH_TICK now);

/* -- a format that is not the speed's --------------------------------------- */

/* Facts (WINUSB 1.4-pre, usbaudio.c): devices send 10.14 at High Speed, 16.16
 * in three bytes at Full Speed, or a rate per frame in place of per
 * microframe: the value is the right one shifted. A value is looked at only
 * when the specification's reading of it is refused. At most one shift can
 * bring a value within an eighth of nominal, since two differ by a factor of
 * two or more. */
#define UAC_DETECT_SHIFT 8      /* bits, either way */
#define UAC_DETECT_RUN 3U       /* values in a row that agree on a shift before it is used */
#define UAC_DETECT_DROP 8U      /* refused in a row before it is given up */

typedef struct UAC_DETECT {
    unsigned int On;            /* the host's choice; 0 as initialised */
    unsigned int Locked;        /* Shift is in use */
    int Shift, Candidate;       /* bits to the left */
    unsigned int Run, Refused;
    unsigned int Shifted;       /* values used shifted, for a log */
} UAC_DETECT;

/* Context: work, deferred; lock held or not. Never waits. */
void RdcuUacDetectInit(UAC_DETECT *detect, int on);
/* The answer of RdcuUacRateFeedback, through the detection: off, exactly
 * that. A value used shifted passes the same limits. On, a value of a size
 * other than 0, 3 or 4, or no buffer for one, is refused as one: it ends a run and counts against a shift
 * in use. Context: work, deferred; lock held or not. Never waits. */
int RdcuUacDetectFeedback(UAC_DETECT *detect, UAC_RATE *rate, const unsigned char *bytes,
                          unsigned int length);
/* The answer of RdcuUacRateFeedbackPacket, through the detection: off, exactly
 * that. On, a packet with bytes outside its bounds is refused as a value is;
 * an empty packet is none. Context: work, deferred; lock held or not. Never
 * waits. */
int RdcuUacDetectPacket(UAC_DETECT *detect, UAC_RATE *rate, const unsigned char *buffer,
                        unsigned int bufferBytes, unsigned int offset, unsigned int length,
                        unsigned int stride);

#ifdef __cplusplus
}
#endif
#endif
