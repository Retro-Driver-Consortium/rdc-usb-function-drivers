/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 *
 * rdcuaucl.h - the audio core's class table: one USB audio function, its
 * AudioControl interface and the streaming interfaces beside it, bound by
 * a host of the class-driver contract (design record 0043, section 11;
 * roadmap task 7.10, its second step). DRAFT, as the contract is
 * (RDCUCL_CONTRACT_DRAFT).
 *
 * What it holds for the function: the descriptor model (rdcuaudv.h, of
 * USB Audio 1.0 or 2.0, and rdcuaud3.h's for 3.0, enabled by default
 * and off when RdcUsbAudioUac3 is 0), the clocks and their claims
 * (rdcuauck.h), the pacing of the device's requests (rdcuaupc.h, question
 * 360) and one stream engine for each streaming interface (rdcuaues.h).
 * Its Work runs
 * RdcuAuEsWork for each running stream and RdcuAuEsRelease when an
 * alternate's time comes.
 *
 * Downward and beside: rdcuclle.h, rdcuclsv.h and rdcuclen.h; no operating
 * system's header and no C runtime. Upward: the functions below, called
 * by the audio core's host side (the PortCls front end of record 0043,
 * section 8, through RdcuClWhCall; the DOS glue later). Contexts are the
 * contract's words; the lock is the instance's, which the table takes
 * itself.
 */

#ifndef RDCUAUCL_H
#define RDCUAUCL_H

#include "rdcuclle.h"
#include "rdcuclsv.h"
#include "rdcuclen.h"
#include "rdcuaudv.h"
#include "rdcuaues.h"
#include "rdcuauvo.h"

/* The core's class table: an interface of class 01, subclass 01, the
   AudioControl interface (USB Audio 1.0, 4.3.1; 2.0, 4.7.1). Attach takes
   the function that interface begins. Protocol 30h (USB Audio 3.0) opens
   through rdcuaud3 by default. If RdcUsbAudioUac3 is 0, Attach returns
   RDCUCL_E_NOT_SUPPLIED. */
extern const RDCUCL_CLASS RdcuAuClass;

/* The settings, by their index in RdcuAuClass.Settings (names approved by
   the maintainers; roadmap question 1333). */
#define RDCUAU_CL_SET_QUEUE_MS      0UL     /* RdcUsbAudioQueueMs: 32; 16 to 128, the nearer end outside */
#define RDCUAU_CL_SET_LOSS          1UL     /* RdcUsbAudioFeedbackLoss: 0 the stream ends, 1 it plays on */
#define RDCUAU_CL_SET_GROW          2UL     /* RdcUsbAudioQueueGrow: 0 off, 1 the growing queue */
#define RDCUAU_CL_SET_HOLD_MS       3UL     /* RdcUsbAudioAltHoldMs: 200; at most 10,000 */
#define RDCUAU_CL_SET_RELEASE_MS    4UL     /* RdcUsbAudioAltReleaseMs: 2,000; at most 60,000 */
#define RDCUAU_CL_SET_UAC3          5UL     /* RdcUsbAudioUac3: 0 off, 1 on (default) */
#define RDCUAU_CL_SETTINGS          6UL
#define RDCUAU_CL_SETTING_ROWS \
    { "RdcUsbAudioQueueMs", UAC_QUEUE_DEFAULT_MS, 0, 0xFFFFFFFEUL }, \
    { "RdcUsbAudioFeedbackLoss", UAC_LOSS_END, UAC_LOSS_END, UAC_LOSS_PLAY }, \
    { "RdcUsbAudioQueueGrow", 0, 0, 1 }, \
    { "RdcUsbAudioAltHoldMs", 200, 0, 0xFFFFFFFEUL }, \
    { "RdcUsbAudioAltReleaseMs", 2000, 0, 0xFFFFFFFEUL }, \
    { "RdcUsbAudioUac3", 1, 0, 1 }
extern const RDCUCL_SETTING RdcuAuClSettings[RDCUAU_CL_SETTINGS];

/* A class request to the device, its time (uacusb.c's 5 s). */
#define RDCUAU_CL_CONTROL_MS        5000UL

/* What the function is. Desc is the instance's, valid until Detach. */
typedef struct RdcuAuClInfo {
    ULONG           Version;        /* 1, 2 or 3, of the AudioControl interface */
    ULONG           HighSpeed;      /* the device at high speed or above */
    ULONG           Control;        /* the AudioControl interface */
    ULONG           First;          /* the function's first interface */
    ULONG           Count;          /* its interfaces, the AudioControl one included */
    ULONG           Faults;         /* UAC_FAULT_*: what the parser passed over */
    const UAC_DESC *Desc;
} RDCUAU_CL_INFO;

/* What a start asks: a format of a direction as RdcuUacPlanPick takes it
   (rdcuaupl.h; Bits may carry a USB Audio 1.0 wFormatTag by
   UAC_PLAN_BITS), its rate, and the host's callbacks, which the stream
   engine calls (rdcuaues.h, RDCUAU_ES_CFG). Ended is also called by the
   table, once, for a stream it ends itself (a suspend, a device reset). */
typedef struct RdcuAuClStart {
    ULONG           Capture;        /* 0 playback, 1 capture */
    ULONG           Terminal;       /* the USB-streaming terminal, 0 any */
    ULONG           Channels;
    ULONG           Subslot;
    ULONG           Bits;
    ULONG           ChannelConfig;  /* bmChannelConfig, or UAC_PLAN_ANY_CONFIG */
    ULONG           Rate;
    void          (*Fill)(PVOID context, UCHAR *bytes, ULONG n);
    void          (*Data)(PVOID context, const UCHAR *bytes, ULONG n);
    void          (*Progress)(PVOID context, ULONG bytes, ULONG errors);
    void          (*Ended)(PVOID context, RDCUCL_STATUS why);
    PVOID           Context;
    /* The host's ring in bytes on the bus, 0 for none, given to the
       engine (rdcuaues.h, RDCUAU_ES_CFG.RingBytes; record 0043, section
       12.5): a ring under three transfers answers RDCUCL_E_PARAM. */
    ULONG           RingBytes;
    ULONG           TargetMs, GrowMs, LimitMs;
    /* The host may lower Queue and QueueMax to fit its controller's packet
       budget and may never raise them. A Queue below three transfers (or
       below the plan's own Queue when it is smaller), or a QueueMax below
       Queue, is refused with RDCUCL_E_PARAM. */
    RDCUCL_STATUS (*Admit)(PVOID context, RDCUAU_ES_PLAN *plan);
} RDCUAU_CL_START;

/* The function's model and where it sits.
   Context: work, deferred; lock not held. Never waits. */
void RdcuAuClGetInfo(RDCUCL_INST *inst, RDCUAU_CL_INFO *info);

/* The rates a USB-streaming terminal's clocks reach (USB Audio 2.0, asked
   of the device under the pacing: RdcuUacClockRates), or its alternates
   list (1.0: RdcuUacListRates), ascending, at most max. RDCUCL_OK with
   *count; RDCUCL_E_PARAM for a terminal with no clock or no rate;
   RDCUCL_E_TIMEOUT for a device that does not answer; RDCUCL_E_IO a
   request refused on the way.
   Context: work, not beside another work entry of the instance (the WDM
   host's RdcuClWhCall); lock not held. May wait. */
RDCUCL_STATUS RdcuAuClRates(RDCUCL_INST *inst, ULONG terminal, ULONG *rates,
                            ULONG max, ULONG *count);

/* Starts a stream: the alternate picked for the format and rate, the
   clock set (2.0: the path claimed, its selectors and source set and read
   back; 1.0: the endpoint's sampling frequency after the alternate is
   selected), then the stream engine started on it (the select under the
   pacing, the pipes, the transfers). RDCUCL_OK with *stream, the
   streaming interface's index in the function, for RdcuAuClStop and
   RdcuAuClGetStats. RDCUCL_E_PARAM before the clock or an alternate is
   asked, so nothing sent: no alternate carries the format at the rate, a
   callback the direction needs is missing, or a ring under three
   transfers; a clock that cannot carry the rate also answers
   RDCUCL_E_PARAM, after the requests that find it out, so a failed start
   may already have contacted the device; RDCUCL_E_BUSY: a stream runs on
   that interface,
   or another stream holds the clock at another rate; RDCUCL_E_REFUSED:
   the instance is suspended; RDCUCL_E_GONE: the device left;
   RDCUCL_E_TIMEOUT: the device does not answer (the pacing's silence);
   RDCUCL_E_CANCELLED: the instance is being detached; else the engine's
   answer (rdcuaues.h), nothing left running and the clock released.
   A device reset of the function running is waited out first, as by
   every upward call below that reaches the device and by Work and
   Suspend (record 0043, section 11.5).
   Context: work, not beside another work entry of the instance; lock not
   held. May wait. */
RDCUCL_STATUS RdcuAuClStart(RDCUCL_INST *inst, const RDCUAU_CL_START *start,
                            ULONG *stream);

/* Stops a stream: the engine stopped (rdcuaues.h, RdcuAuEsStop), its clock
   released; the alternate is put back to 0 by Work once the pacing allows
   it. Answers the failure that had ended the stream, RDCUCL_E_KEPT as the
   engine does, RDCUCL_E_CANCELLED once the detach has begun with a reset
   running, or RDCUCL_OK. Idempotent; RDCUCL_E_PARAM for no such stream.
   Context: work, not beside another work entry of the instance; lock not
   held. May wait. */
RDCUCL_STATUS RdcuAuClStop(RDCUCL_INST *inst, ULONG stream);

/* A stream's counts since its start (rdcuaues.h). RDCUCL_E_PARAM for no
   such stream or one never started.
   Context: work, not beside another work entry of the instance; lock not
   held. Never waits. */
RDCUCL_STATUS RdcuAuClGetStats(RDCUCL_INST *inst, ULONG stream,
                               RDCUAU_ES_STATS *stats);

/* Mixer calls: context work, serialized with other instance work entries,
   lock not held. May wait, including while a peer reset runs. Prepare is
   once after format discovery; terminals/channels are zero for an absent
   direction. Level SETs are coalesced and applied by Work. Source SET is
   transactional. Range is optional on a volume GET. Channel -1 means all
   channels on SET, loudest on GET. Sources are one-based here. */
#define RDCUAU_CL_VOLUME 1UL
#define RDCUAU_CL_MUTE   2UL
#define RDCUAU_CL_SOURCE 3UL
#define RDCUAU_CL_SOURCES 8

typedef struct RdcuAuClMixer {
    ULONG Channels[2], Volume[2], Mute[2];
    ULONG Sources, Type[RDCUAU_CL_SOURCES];
} RDCUAU_CL_MIXER;

RDCUCL_STATUS RdcuAuClMixerPrepare(RDCUCL_INST *inst, const ULONG *terminal,
                                  const ULONG *channels, RDCUAU_CL_MIXER *caps);
RDCUCL_STATUS RdcuAuClMixer(RDCUCL_INST *inst, ULONG capture, ULONG control,
                           LONG channel, ULONG set, LONG *value, UAC_VOL_RANGE *range);
/* Context: work, serialized with the table; lock not held. Never waits.
   The stream Fill callback uses these gains before wire conversion. */
void RdcuAuClGains(RDCUCL_INST *inst, unsigned long *gain);
/* Whether playback has hardware volume. Same context as RdcuAuClGains. */
BOOLEAN RdcuAuClHwVolume(RDCUCL_INST *inst);
/* Whether removal has been latched. Same context as RdcuAuClGains. */
BOOLEAN RdcuAuClGone(RDCUCL_INST *inst);

#endif /* RDCUAUCL_H */
