/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 Yeo Kheng Meng
 * Original stream planning over a parsed UAC 2.0 function (rdcuaudd.h):
 * which formats a direction offers, which alternate carries a format at
 * a rate and bus speed, and the payload one service interval needs.
 * USB Audio 2.0 sections 4.9-4.10 and the Format Type I document; USB 2.0
 * section 5.6 (isochronous) and 9.6.6 (bInterval). No Windows types.
 */
#ifndef RDCUAUPL_H
#define RDCUAUPL_H
#include "rdcuaudd.h"

#ifdef __cplusplus
extern "C" {
#endif

#define UAC_PLAN_FORMATS 16

/* One PCM format a direction offers: channels, subslot bytes, valid bits,
 * and the USB-streaming terminal its alternates serve. */
typedef struct UAC_FORMAT {
    UAC_BYTE Channels, Subslot, Bits, Terminal;
    unsigned int ChannelConfig;   /* the first such alternate's bmChannelConfig */
    /* (usb-wdm-free's audio design 26.12): Subslot and Bits are what the pin
     * offers (2 and 16 for a converted format); the wire's are kept here
     * with the alternates' wFormatTag. */
    UAC_BYTE FormatTag, WireSubslot, WireBits;
} UAC_FORMAT;

/* The WAVEFORMATEXTENSIBLE dwChannelMask for a UAC 2.0 bmChannelConfig:
 * the spatial positions FL..TBR (bits 0-17) are the same bits in both;
 * 0 (unassigned) unless exactly channels positions are named there. */
unsigned int RdcuUacPlanChannelMask(unsigned int config, unsigned int channels);

/* Distinct formats of the playback (capture == 0) or capture alternates,
 * in descriptor order. Alternates left out are those RdcuUacPlanWhy gives a
 * reason other than UAC_WHY_FRAME, UAC_WHY_FORMAT or UAC_WHY_ENCODING: a
 * data bInterval outside 1..4 (High Speed) or other than 1 (Full Speed);
 * an async OUT with neither FeedbackEndpoint nor SyncEndpoint (the host
 * pairs the latter, rdcuauim.h), or with an explicit FeedbackEndpoint whose
 * capacity is below 4 bytes (High Speed) or 3 bytes (Full Speed), or whose
 * FeedbackInterval is outside 1..4; or data endpoint capacity above 3072
 * bytes (High Speed) or 1023 bytes (Full Speed). Also left out is an
 * alternate whose tag, subslot and bits RdcuUacConvKnown does not know,
 * when desc->Version == 1 or its tag is not UAC_TAG_PCM.
 * Returns the count (0..max). */
unsigned int RdcuUacPlanFormats(const UAC_DESC *desc, int capture, int highSpeed,
                            UAC_FORMAT *out, unsigned int max);

/* RdcuUacPlanFormats for the alternates of one USB-streaming terminal only (0:
 * every terminal), so another terminal's formats never crowd max out (an
 * on-board codec's several outputs, usb-wdm-free's audio design section 15). */
unsigned int RdcuUacPlanFormatsFor(const UAC_DESC *desc, int capture, int highSpeed,
                               unsigned int terminal, UAC_FORMAT *out, unsigned int max);

/* Payload bytes one service interval can need at rate: ceil(rate *
 * period) frames, plus one frame of margin when the device's clock runs
 * free of the host's (headroom: async endpoints, whose feedback or data
 * rate may run fast), period 2^(interval-1) microframes (High Speed) or
 * frames (Full Speed). 0 for arguments outside RdcuUacRateInitialize's limits. */
unsigned int RdcuUacPlanPacketBytes(unsigned int rate, int highSpeed,
                                unsigned int interval, unsigned int frameBytes,
                                int headroom);

/* The alternate (index into desc->Alt) carrying exactly channels, subslot
 * and bits in the given direction, on the given USB-streaming terminal
 * (0: any), whose endpoint can hold RdcuUacPlanPacketBytes at rate; the
 * smallest such endpoint wins. Returns UAC_OK or UAC_NO_AUDIO. */
/* config: the format's bmChannelConfig (an alternate with another layout
 * is not taken), or UAC_PLAN_ANY_CONFIG. */
#define UAC_PLAN_ANY_CONFIG 0xffffffffU
int RdcuUacPlanPick(const UAC_DESC *desc, int capture, unsigned int terminal,
                unsigned int channels, unsigned int subslot, unsigned int bits,
                unsigned int config, unsigned int rate, int highSpeed, unsigned int *index);
/* USB Audio 1.0: whether the alternate's own rate list holds rate
 * (discrete) or its continuous range contains it. RdcuUacPlanPick takes only
 * such an alternate of a USB Audio 1.0 function. */
int RdcuUacPlanHasRate(const UAC_ALT *alt, unsigned int rate);
/* uac1: RdcuUacPlanPick's bits may carry the alternate's wFormatTag in bits
 * 8 to 15 (UAC_PLAN_BITS); 0 there means PCM. Only an alternate of that
 * tag is taken (PCM8, A-law and mu-law share 1-byte 8-bit subframes). */
#define UAC_PLAN_BITS(tag, bits) ((unsigned int)(bits) | ((unsigned int)(tag) << 8))
/* uac1 (26.12): one direction's formats with the rates each runs at
 * (rates[i * stride + k], counts[i]), put in the order a pin offers them:
 * by rdcuaucv.h's rank, stable (native PCM first, as found), a converted
 * format keeping only the rates no earlier format of the same pin view
 * (channels, Subslot, Bits, ChannelConfig, terminal) carries, and a
 * format left with no rate removed. Returns the formats kept. */
unsigned int RdcuUacPlanOffer(UAC_FORMAT *formats, unsigned long *counts, unsigned long *rates,
                          unsigned int stride, unsigned int count);

/* The first terminal (descriptor order) a direction's runnable alternates
 * serve: the one a single wave pin represents. 0 if none. */
unsigned int RdcuUacPlanTerminal(const UAC_DESC *desc, int capture, int highSpeed);

/* Every USB-streaming terminal a direction's runnable alternates serve,
 * each once, in descriptor order, at most max: the endpoints a device
 * RdcuUacPlanQuirks lists offers one wave filter each (usb-wdm-free's audio design
 * section 15.3). out[0] is RdcuUacPlanTerminal's. Returns the count. */
unsigned int RdcuUacPlanTerminals(const UAC_DESC *desc, int capture, int highSpeed,
                              unsigned int *out, unsigned int max);

/* The endpoints of a direction (section 15.3 items 2 and 3): the
 * terminals of RdcuUacPlanTerminals, in that order, when every streaming
 * interface's runnable alternates, of either direction, link one terminal
 * and no terminal is linked from two interfaces; else only the first
 * terminal, as before.
 * Returns the count. */
unsigned int RdcuUacPlanEndpoints(const UAC_DESC *desc, int capture, int highSpeed,
                              unsigned int *out, unsigned int max);

/* Every endpoint of a direction, not the first only (section 15.3 item 5). */
#define UAC_QUIRK_ENDPOINTS 0x1U

/* The quirks of a device by its idVendor and idProduct: 0 for a device
 * the table does not list. The ids are the boards Linux's sound/usb
 * mixer_maps.c (commit c339f401) names as carrying the Realtek ALC4080;
 * facts only. */
unsigned int RdcuUacPlanQuirks(unsigned int vid, unsigned int pid);

/* What the core runs (rdcuauli.h). */
struct UAC_LIMITS;
void RdcuUacPlanLimits(struct UAC_LIMITS *out);
/* Why an alternate is not run, or could not be at any rate: 0 when it can.
 * The first four keep it out of every list here; FRAME, FORMAT and ENCODING are
 * refused by the pick and the format list. */
#define UAC_WHY_INTERVAL 1U     /* a service interval the cadence does not cover */
#define UAC_WHY_NO_FEEDBACK 2U  /* an asynchronous OUT with no feedback endpoint */
#define UAC_WHY_FEEDBACK 4U     /* its feedback endpoint cannot carry a value, or is polled too seldom */
#define UAC_WHY_PACKET 8U       /* more payload than the speed allows */
#define UAC_WHY_FRAME 16U       /* a frame of more bytes than are handled */
#define UAC_WHY_FORMAT 32U      /* a Type I format that is not converted */
#define UAC_WHY_ENCODING 64U    /* several formats and the one sent not known (RdcuUacEncoding) */
unsigned int RdcuUacPlanWhy(const UAC_ALT *alt, int highSpeed);

/* wMaxPacketSize as payload capacity: bits 10..0 times 1 + bits 12..11. */
unsigned int RdcuUacPlanCapacity(unsigned int maxPacket);

/* The stream queue (usb-wdm-free's audio design section 19): RdcUsbAudioQueueMs's
 * default and range, the most data URBs kept queued, and the raw value
 * that stands for "nothing usable was read". */
#define UAC_QUEUE_DEFAULT_MS 32U
#define UAC_QUEUE_MIN_MS 16U
#define UAC_QUEUE_MAX_MS 128U
#define UAC_QUEUE_MAX_URBS 32U
#define UAC_QUEUE_NONE 0xFFFFFFFFUL

/* RdcUsbAudioQueueMs in force for a raw reading: UAC_QUEUE_NONE gives the
 * default, anything else is clamped to the range (19.3). */
unsigned int RdcuUacPlanQueueMs(unsigned long raw);

/* Data URBs kept queued for a stream (19.4): *packets per URB (unchanged,
 * section 4.4) and *spanUs, one URB's span; ceil(queueMs / span), lowered
 * so the queue stays at least one URB below ringBytes (0: no ring bound).
 * One URB's bytes: bytesPerSecond over the span, rounded up, plus an
 * eighth (the fastest feedback rdcuaura.c accepts) and one frameBytes per
 * packet, at most capacity bytes a packet (0: no such cap). Never below 2
 * or above UAC_QUEUE_MAX_URBS. queueMs is clamped as RdcuUacPlanQueueMs;
 * interval is bInterval (0 taken as 1). */
unsigned int RdcuUacPlanQueue(int highSpeed, unsigned int interval, unsigned int queueMs,
                          unsigned long bytesPerSecond, unsigned int frameBytes,
                          unsigned int capacity, unsigned long ringBytes,
                          unsigned int *packets, unsigned long *spanUs);

/* A lost service interval (usb-wdm-free's audio design section 25). Windows'
 * USB stack completes an isochronous URB whose every packet failed with
 * USBD_STATUS_ISOCH_REQUEST_FAILED (usb.h: "returned by HCD if all packets
 * in an iso transfer complete with an error"), each packet carrying its
 * own status (not accessed by the controller, late). The pipe stays
 * usable: the next URBs are scheduled again. RdcuUacPlanIsoLost: 1 when a
 * completion is such a URB (that URB status, packets > 0 and every one of
 * them failed), else 0. The caller excludes cancellation. */
#define UAC_ISO_LOST_STATUS 0xC0000B00UL
unsigned int RdcuUacPlanIsoLost(unsigned long urbStatus, unsigned int packets, unsigned int failed);
/* How many lost data URBs in a row a stream rides out before it stops:
 * those covering UAC_LOST_LIMIT_MS at spanUs each (rounded up), at least
 * 2; spanUs 0 is taken as 1 ms. */
#define UAC_LOST_LIMIT_MS 1000U
unsigned int RdcuUacPlanLostLimit(unsigned long spanUs);

/* Design 25.7: a feedback URB (only feedback) that comes back with
 * USBD_STATUS_BAD_START_FRAME. run is how many came back so in a row
 * before this one. UAC_FB_RESUBMIT: pass it over and resubmit the slot
 * (ASAP), the last good value kept, while fewer than UAC_FB_RESTART_LIMIT
 * did; UAC_FB_OFF at the limit: stop polling feedback for the rest of the
 * stream, which goes on at the last good or nominal cadence (a stack that
 * keeps refusing has halted the pipe; the next start selects the alternate
 * afresh); UAC_FB_NONE for any other status (the rules before). */
#define UAC_ISO_BAD_START_STATUS 0xC0000A00UL
/* Design 25.8: a data URB the stack refused as a whole for its start frame
 * (that URB status, packets > 0) is a lost interval as 25.3's whole-URB
 * failure is, under the same run limit. 1 when it is, else 0. */
unsigned int RdcuUacPlanDataRefused(unsigned long urbStatus, unsigned int packets);
#define UAC_FB_RESTART_LIMIT 8U
#define UAC_FB_NONE 0U
#define UAC_FB_RESUBMIT 1U
#define UAC_FB_OFF 2U
unsigned int RdcuUacPlanFbRefused(unsigned long urbStatus, unsigned int run);
/* Design 26.13: after a URB refused for its start frame, once no slot is
 * with the stack, every slot of a pipe is submitted at an explicit frame:
 * slot k (in submission order) at RdcuUacPlanResyncFrame(current, k, frames) =
 * current + UAC_RESYNC_LEAD + k * frames, wrapping as a 32-bit frame
 * number; ASAP after that. RdcuUacPlanSpanFrames: the 1 ms frames a URB of
 * spanUs covers, rounded up, at least 1. UAC_RESYNC_LIMIT resyncs with no
 * good data URB between them end the stream. */
#define UAC_RESYNC_LEAD 8UL
#define UAC_RESYNC_LIMIT 4U
/* The longest the worker holds the stream's slots waiting for the stack
 * to give back the last one; past it the stream ends. */
#define UAC_RESYNC_WAIT_MS 1000U
unsigned long RdcuUacPlanResyncFrame(unsigned long current, unsigned long index, unsigned long frames);
unsigned long RdcuUacPlanSpanFrames(unsigned long spanUs);
/* Design 26.13: 1 when a URB's frames (start, frames long) ended more
 * than slack frames before the frame current (for a data URB lost whole:
 * the bus frame read as it was submitted, so the stack placed it behind
 * the bus: its ASAP chain lags, as 98 SE's own UHCI's does after a stall
 * until it refuses a start frame); the frame numbers compared as 32-bit
 * and wrapping. 0 when they end later, or the lag is over 2^31. */
unsigned int RdcuUacPlanBehind(unsigned long current, unsigned long start, unsigned long frames,
                           unsigned long slack);
/* Design 26.13: a stream's recovery state, which each retired data URB
 * updates (RdcuUacPlanDataDone) and each resync reads (RdcuUacPlanResyncStart).
 * ResyncRun: resyncs since the last data URB that carried audio; LagSuspect:
 * the bus frame is read before each ASAP data submission; Resync: a resync
 * is wanted (no idle slot is submitted until it runs). */
typedef struct UAC_RECOVERY {
    unsigned int ResyncRun, LagSuspect, Resync;
} UAC_RECOVERY;
/* What a data URB came back as. AUDIO: successful, and for capture at least
 * one PCM frame delivered (render: any successful URB); EMPTY: a successful
 * capture URB that delivered none (98 SE's own UHCI returns a recording's
 * URBs placed behind the bus so); REFUSED: refused whole for its start
 * frame (RdcuUacPlanDataRefused); LOST: lost whole (RdcuUacPlanIsoLost); OTHER:
 * anything else (a stop, a cancellation, any other failure). */
#define UAC_DATA_AUDIO 0U
#define UAC_DATA_EMPTY 1U
#define UAC_DATA_REFUSED 2U
#define UAC_DATA_LOST 3U
#define UAC_DATA_OTHER 4U
/* behind: for LOST or EMPTY, RdcuUacPlanBehind of the frame read before its
 * submission (0 when none was read). Only AUDIO clears ResyncRun and
 * LagSuspect; REFUSED wants a resync; LOST and EMPTY arm LagSuspect and,
 * behind the bus with no resync wanted yet, want one. Returns 1 when this
 * URB's lag began the resync, else 0. */
unsigned int RdcuUacPlanDataDone(UAC_RECOVERY *r, unsigned int kind, unsigned int behind);
/* At a resync, with the bus frame in hand: 0 when UAC_RESYNC_LIMIT resyncs
 * already ran with no AUDIO URB since (the stream ends); else 1, the resync
 * counted and no longer wanted. */
unsigned int RdcuUacPlanResyncStart(UAC_RECOVERY *r);
/* Design 26.13: the worker sends its frame requests and does not wait for
 * them; one is out at a time and its storage is the stream's until it is
 * back. RdcuUacPlanFrameCancel: 1 when the worker cancels the one out (once): at
 * a stop, or a submission-frame request out past UAC_FRAME_WAIT_MS. A
 * resync's request is bounded by the hold's UAC_RESYNC_WAIT_MS instead. */
#define UAC_FRAME_WAIT_MS 100U
unsigned int RdcuUacPlanFrameCancel(unsigned int stop, unsigned int cancelled, unsigned int forResync,
                                unsigned long ageMs);
/* An idle data slot the worker submits ASAP. lagSuspect: LagSuspect; taken:
 * a submission-frame request came back this pass (the frame is its, or none
 * if it failed); out: a request is with the stack; cancelled: that one was
 * cancelled. SUBMIT: submit with no frame; FRAME: submit with the frame
 * taken; ASK: send a request and hold the slot; HOLD: hold the slot. */
#define UAC_GATE_SUBMIT 0U
#define UAC_GATE_FRAME 1U
#define UAC_GATE_ASK 2U
#define UAC_GATE_HOLD 3U
unsigned int RdcuUacPlanDataGate(unsigned int lagSuspect, unsigned int taken, unsigned int out,
                             unsigned int cancelled);
/* A wanted resync with no slot out. taken: the resync's own request came
 * back this pass; out: a request is with the stack. RUN: resync on the
 * frame taken (a failed request ends the stream); ASK: send the resync's
 * request; WAIT: wait for the one out. */
#define UAC_RSY_RUN 0U
#define UAC_RSY_ASK 1U
#define UAC_RSY_WAIT 2U
unsigned int RdcuUacPlanResyncGate(unsigned int taken, unsigned int out);
/* 1 when a resync is still wanted (resync) elapsedMs after the hold
 * began, past UAC_RESYNC_WAIT_MS: the stream ends, whatever is out or has
 * just come back. */
unsigned int RdcuUacPlanHoldExpired(unsigned int resync, unsigned long elapsedMs);
/* The resync's frame, read by a request that was out ageMs before the
 * worker took it (the stack read it somewhere in that time). 1 with *ahead
 * = frame + ageMs (1 ms frames, 32-bit wrap), at or past the bus's frame
 * when it is taken, when ageMs is at most UAC_FRAME_FRESH_MS; else 0: read
 * afresh. Bounded so, the last slot of the largest queue lies at most
 * UAC_FRAME_FRESH_MS + UAC_RESYNC_LEAD + 31 x 8 frames past the bus when
 * taken, inside the stack's USBD_ISO_START_FRAME_RANGE (1024). */
#define UAC_FRAME_FRESH_MS 64U
unsigned int RdcuUacPlanResyncAhead(unsigned long frame, unsigned long ageMs, unsigned long *ahead);
/* 1 when the worker may exit: stopped, no slot and no frame request with
 * the stack (their storage is freed only after it). */
unsigned int RdcuUacPlanWorkerExit(unsigned int stop, unsigned int slotsOut, unsigned int frameOut);

/* Sync type of an alternate's data endpoint: 1 async, 2 adaptive,
 * 3 synchronous, 0 none. */
#define RdcuUacPlanSync(alt) (((alt)->Attributes >> 2) & 3)

#ifdef __cplusplus
}
#endif
#endif
