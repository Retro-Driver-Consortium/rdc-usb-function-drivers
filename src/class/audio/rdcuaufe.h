/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Copyright (C) 2026 Yeo Kheng Meng
 *
 * rdcuaufe.h - the PortCls front end's pure part (design record 0043,
 * section 12; roadmap task 7.10, step 3): what the front end offers and
 * asks, with no kit header and no call of the class-driver contract, so
 * that a host test reads it. The second copyright line is of usb-wdm-free's
 * uacwdm.cpp, uacstream.h and uactopo.c, whose rules this file is written
 * after (docs/legal-provenance.md): the formats one direction offers and
 * the start a stream's format asks (Learn, Lookup), the ranges and the
 * intersection's answer (BuildRanges, RateRank, DataRangeIntersection),
 * the stream's format checked (Parse), its ring and position (FillBytes,
 * WriteBytes, CompleteBytes, SetBufferSize, the capacity), a Type I format
 * the core converts carried between the ring and the bus (the 1.0 build's Fill,
 * Captured and Progress), the filter graphs (uactopo.c) and a byte count
 * as time (Normalize).
 *
 * No Windows types and no C runtime; included by C and, inside extern "C",
 * by the C++ file. The caller serializes each object: the ring's functions
 * are called under the ring's lock (rdcuauwg.h).
 */

#ifndef RDCUAUFE_H
#define RDCUAUFE_H

#include "rdcuaupl.h"
#include "rdcuauvo.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ */
/* The formats one direction offers                                    */
/* ------------------------------------------------------------------ */

#define RDCUAU_FE_RATES     32UL    /* rates of a terminal kept (RdcuAuClRates' max) */
#define RDCUAU_FE_RANGES    32UL    /* ranges of a pin, as uacwdm.cpp's UAC_RANGES */

/* One range of a pin: a format at one rate. */
typedef struct RdcuAuFeRange {
    unsigned long   Format;         /* index into Format[] */
    unsigned long   Rate;
} RDCUAU_FE_RANGE;

/* One direction: its terminal, its formats and the rates each runs at, in
   the order a pin offers them, and the pin's ranges. Count 0: no pin. */
typedef struct RdcuAuFeDir {
    unsigned long   Capture;
    unsigned long   Terminal;       /* the USB-streaming terminal of the pin, 0 none */
    unsigned long   Jack;           /* its terminal type (RdcuUacVolJack), 0 none found */
    unsigned long   Count;
    UAC_FORMAT      Format[UAC_PLAN_FORMATS];
    unsigned long   RateCount[UAC_PLAN_FORMATS];
    unsigned long   Rate[UAC_PLAN_FORMATS][RDCUAU_FE_RATES];
    unsigned long   Ranges;
    RDCUAU_FE_RANGE Range[RDCUAU_FE_RANGES];
} RDCUAU_FE_DIR;

/* The terminal a direction's one pin represents: the first of
   RdcuUacPlanEndpoints, 0 when the direction has none. */
unsigned long RdcuAuFeTerminal(const UAC_DESC *desc, unsigned long capture,
                               unsigned long highSpeed);

/* Fills dir for a direction of the function: its terminal (as
   RdcuAuFeTerminal) and its jack, and the formats of that terminal
   (RdcuUacPlanFormatsFor) whose pin subslot is 2 to 4 bytes, each at the
   rates of rates[0..count) RdcuUacPlanPick carries its wire format at (a
   format with none left out), put in RdcuUacPlanOffer's order (native PCM
   first, a converted format only at the rates nothing above it carries);
   then the ranges (RdcuAuFeRanges). rates are the terminal's
   (RdcuAuClRates), ascending; count at most RDCUAU_FE_RATES is read. */
void RdcuAuFeLearn(const UAC_DESC *desc, unsigned long capture, unsigned long highSpeed,
                   const unsigned long *rates, unsigned long count, RDCUAU_FE_DIR *dir);

/* One range for each format and rate, at most RDCUAU_FE_RANGES: for each
   format in order, playback's rates 48,000 first, then 44,100, then the
   rest ascending; capture's ascending (uacwdm.cpp's RateRank). */
void RdcuAuFeRanges(RDCUAU_FE_DIR *dir);

/* ------------------------------------------------------------------ */
/* A stream's format                                                   */
/* ------------------------------------------------------------------ */

#define RDCUAU_FE_TAG_PCM           0x0001UL    /* WAVE_FORMAT_PCM */
#define RDCUAU_FE_TAG_EXTENSIBLE    0xFFFEUL    /* WAVE_FORMAT_EXTENSIBLE */
#define RDCUAU_FE_NO_MASK           0xFFFFFFFFUL /* a plain WAVEFORMATEX: no positions */

/* A WAVEFORMATEX as the caller read it from a KSDATAFORMAT_WAVEFORMATEX
   whose major format, subformat and specifier it has checked. Room: the
   bytes the format has after its WAVEFORMATEX. For WAVE_FORMAT_EXTENSIBLE,
   ValidBits, Mask and SubPcm (its SubFormat is PCM) are read from the
   WAVEFORMATEXTENSIBLE, which Room must hold. */
typedef struct RdcuAuFeWave {
    unsigned long   Tag, Channels, Rate, AvgBytes, BlockAlign, Bits, CbSize, Room;
    unsigned long   ValidBits, Mask, SubPcm;
} RDCUAU_FE_WAVE;

/* The PCM format a stream carries. */
typedef struct RdcuAuFePcm {
    unsigned long   Channels, Bits, Container, Rate, BlockAlign, BytesPerSecond;
    unsigned long   Mask;           /* dwChannelMask, or RDCUAU_FE_NO_MASK */
} RDCUAU_FE_PCM;

/* uacstream.h's Parse: PCM or extensible PCM, 1 to 32 channels, 16, 24 or
   32 bits a sample slot, valid bits 1 up to it, 8,000 to 384,000 frames a
   second, block align and byte rate consistent, no more positions than
   channels. 1 with *pcm, else 0. */
int RdcuAuFeParse(const RDCUAU_FE_WAVE *w, RDCUAU_FE_PCM *pcm);

/* The format of dir a stream's format runs as, or -1 (uacwdm.cpp's
   Lookup): channels and container the format's, its positions the
   format's where both name them; exact valid bits first, then for
   playback any format of the container, for capture one whose bits the
   stream has room for; at a rate the format runs at. */
long RdcuAuFeLookup(const RDCUAU_FE_DIR *dir, const RDCUAU_FE_PCM *pcm);

/* What a start asks of the class table (rdcuaucl.h, RDCUAU_CL_START,
   without the callbacks), and the wire's form for the callbacks. */
typedef struct RdcuAuFeStart {
    unsigned long   Capture, Terminal, Channels, Subslot, Bits, ChannelConfig, Rate;
} RDCUAU_FE_START;

typedef struct RdcuAuFeWire {
    unsigned long   Tag;            /* UAC_TAG_PCM: nothing converted */
    unsigned long   WireSubslot;    /* bytes of one sample on the bus */
    unsigned long   Channels;
    unsigned long   WireFrame;      /* bytes of one frame on the bus */
    unsigned long   RingFrame;      /* bytes of one frame in the ring */
} RDCUAU_FE_WIRE;

/* The start for format index of dir at pcm's rate: its wire subslot and
   UAC_PLAN_BITS of its tag and wire bits, as uacwdm.cpp's 1.0 build gave
   UacUsbCreate (for a PCM format the same as its subslot and bits, as the
   2.0 build gave them). 0 for an index out of range. */
int RdcuAuFeStartOf(const RDCUAU_FE_DIR *dir, long index, const RDCUAU_FE_PCM *pcm,
                    RDCUAU_FE_START *start, RDCUAU_FE_WIRE *wire);

/* ------------------------------------------------------------------ */
/* The intersection's answer                                           */
/* ------------------------------------------------------------------ */

/* What a pin's range k answers with, and whether a client's range admits
   it. */
typedef struct RdcuAuFeOffer {
    unsigned long   Channels, Container, Bits, Rate, Mask;
    unsigned long   Extensible;     /* WAVEFORMATEXTENSIBLE, else a plain WAVEFORMATEX */
} RDCUAU_FE_OFFER;

/* Range k of dir: 1 with *out, 0 for no such range. Extensible beyond two
   channels, a container other than 16 bits, valid bits below the
   container, or positions other than mono's front centre or the front
   pair; Mask the format's positions (RdcuUacPlanChannelMask), 0 when it
   names none (uacwdm.cpp's DataRangeIntersection). */
int RdcuAuFeOffer(const RDCUAU_FE_DIR *dir, unsigned long k, RDCUAU_FE_OFFER *out);

/* A client's KSDATARANGE_AUDIO bounds: 1 when they admit the offer
   (maxChannels 0xFFFFFFFF any). */
int RdcuAuFeAdmit(const RDCUAU_FE_OFFER *o, unsigned long maxChannels,
                  unsigned long minBits, unsigned long maxBits,
                  unsigned long minRate, unsigned long maxRate);

/* ------------------------------------------------------------------ */
/* The stream's ring and its position                                  */
/* ------------------------------------------------------------------ */

#define RDCUAU_FE_RING_MIN  16384UL
#define RDCUAU_FE_RING_MAX  1048576UL

/* The cursors of one stream's ring (uacstream.h; record 0043, section
   12.5). Used: the buffer size PortCls set, whole frames, at most
   Capacity. Filled: playback's fetch cursor, where Fill takes the next
   bytes, and its position. Completed: capture's write cursor and its
   position; playback's completion count, which spaces its
   notifications. */
typedef struct RdcuAuFeRing {
    unsigned long   Capacity, Used, BlockAlign;
    unsigned long   Filled, Completed, Errors;
    unsigned long   NotifyBytes, Pending;
} RDCUAU_FE_RING;

/* The ring's capacity for a format (uacstream.h): the byte rate over 16
   (about 62 ms), plus 5/4 of queueMs above 32 (at most 128) of it, 16 KB
   to 1 MB, whole frames. */
unsigned long RdcuAuFeRingSize(unsigned long bytesPerSecond, unsigned long blockAlign,
                               unsigned long queueMs);

/* The bound given the engine (RDCUAU_CL_START.RingBytes): the buffer size
   in wire bytes (whole frames), as uacwdm.cpp gave UacUsbCreate the
   stream's buffer size; 1, which the engine refuses, for none. */
unsigned long RdcuAuFeRingBound(const RDCUAU_FE_RING *r, const RDCUAU_FE_WIRE *wire);

/* Starts a ring of capacity bytes: every cursor 0, Used the capacity, a
   notification every 10 ms of rate. */
void RdcuAuFeRingInit(RDCUAU_FE_RING *r, unsigned long capacity, unsigned long blockAlign,
                      unsigned long rate);

/* SetNotificationFreq: interval ms (0 taken as 10, at most 1,000), whole
   frames, pending cleared; returns the interval taken, *bytes its bytes. */
unsigned long RdcuAuFeRingNotify(RDCUAU_FE_RING *r, unsigned long rate, unsigned long interval,
                                 unsigned long *bytes);

/* SetBufferSize: size at most the capacity, whole frames; the cursors kept
   inside it. */
void RdcuAuFeRingSetUsed(RDCUAU_FE_RING *r, unsigned long size);

/* STOP: the cursors, errors and pending notification cleared, buffer
   zeroed (Capacity bytes). */
void RdcuAuFeRingStop(RDCUAU_FE_RING *r, unsigned char *buffer);

/* The position PortCls reads: capture's write cursor, playback's fetch
   cursor (record 0043, section 12.5: it leads what is heard by the
   engine's queue). */
unsigned long RdcuAuFeRingPosition(const RDCUAU_FE_RING *r, unsigned long capture);

/* Playback: n bytes from the ring at the fetch cursor into out, each taken
   byte zeroed in the ring; silence when no buffer size is set. */
void RdcuAuFeRingFill(RDCUAU_FE_RING *r, unsigned char *buffer, unsigned char *out,
                      unsigned long n);

/* Capture: n bytes into the ring at the write cursor; 1 when a
   notification is owed. */
int RdcuAuFeRingWrite(RDCUAU_FE_RING *r, unsigned char *buffer, const unsigned char *in,
                      unsigned long n);

/* Playback: n bytes have completed, errors packets failed; 1 when a
   notification is owed. */
int RdcuAuFeRingComplete(RDCUAU_FE_RING *r, unsigned long n, unsigned long errors);

/* Whether a copy of count bytes at offset lies inside the ring's buffer
   size (CopyTo, CopyFrom). */
int RdcuAuFeRingContains(const RDCUAU_FE_RING *r, unsigned long offset, unsigned long count);

/* ------------------------------------------------------------------ */
/* The engine's callbacks through the ring                             */
/* ------------------------------------------------------------------ */

/* Fill: n wire bytes for the bus, every one written; a converted format's
   frames taken from the ring as 16-bit PCM in runs of at most 128 samples
   and written in the wire's format (RdcuUacConvOut). */
void RdcuAuFeFill(RDCUAU_FE_RING *r, unsigned char *buffer, const RDCUAU_FE_WIRE *wire,
                  unsigned char *bytes, unsigned long n);

/* Fill with per-channel Q16 gains, before any wire conversion. gain NULL
   is unity. Context and serialization as Fill. */
void RdcuAuFeFillGain(RDCUAU_FE_RING *r, unsigned char *buffer, const RDCUAU_FE_WIRE *wire,
                      unsigned char *bytes, unsigned long n, const unsigned long *gain);

/* Data: n wire bytes of whole frames from the bus into the ring, a
   converted format's as 16-bit PCM (RdcuUacConvIn); 1 when a notification
   is owed. If written is supplied, it receives the ring bytes written. */
int RdcuAuFeData(RDCUAU_FE_RING *r, unsigned char *buffer, const RDCUAU_FE_WIRE *wire,
                 const unsigned char *bytes, unsigned long n, unsigned long *written);

/* Progress: a transfer back with n wire bytes and errors packets failed,
   counted as the ring's own frames; 1 when a notification is owed. */
int RdcuAuFeProgress(RDCUAU_FE_RING *r, const RDCUAU_FE_WIRE *wire, unsigned long n,
                     unsigned long errors);

/* ------------------------------------------------------------------ */
/* The filter graphs (uactopo.c), without controls                     */
/* ------------------------------------------------------------------ */

#define RDCUAU_FE_FILTER_NODE   0xFFFFFFFFUL    /* PCFILTER_NODE */
#define RDCUAU_FE_NODE_IN       1UL             /* KSNODEPIN_STANDARD_IN */
#define RDCUAU_FE_NODE_OUT      0UL             /* KSNODEPIN_STANDARD_OUT */

/* PCCONNECTION_DESCRIPTOR's layout: four ULONGs. */
typedef struct RdcuAuFeLink {
    unsigned long   FromNode, FromPin, ToNode, ToPin;
} RDCUAU_FE_LINK;

/* The wave and topology filters for the directions a device has; a pin or
   node number is -1 where its direction is absent. Wave nodes: the DAC and
   the ADC; topology nodes: a SUM node on each line, so no two filter pins
   are joined with no node between them (98 SE's SysAudio faulted on that,
   uactopo.h). A capture-only device keeps a stub render line (98 SE's
   WDMAud faulted on a capture pair alone, uactopo.c). */
typedef struct RdcuAuFeGraph {
    unsigned long           WavePins, WaveNodes, WaveLinkCount;
    const RDCUAU_FE_LINK   *WaveLinks;
    unsigned long           TopoPins, TopoNodes, TopoLinkCount;
    const RDCUAU_FE_LINK   *TopoLinks;
    long                    RenderPin, RenderBridge, CapturePin, CaptureBridge;
    long                    TopoRenderIn, TopoSpeaker, TopoMic, TopoCaptureOut;
    long                    Dac, Adc;
} RDCUAU_FE_GRAPH;

/* NULL when neither direction is present. */
const RDCUAU_FE_GRAPH *RdcuAuFeGraphFor(unsigned long render, unsigned long capture);

#define RDCUAU_FE_MIX_NODES 5
#define RDCUAU_FE_MIX_LINKS 16
#define RDCUAU_FE_MIX_PINS 11
#define RDCUAU_FE_SUM 0UL
#define RDCUAU_FE_VOLUME 1UL
#define RDCUAU_FE_MUTE 2UL
#define RDCUAU_FE_MUX 3UL

typedef struct RdcuAuFeMixerGraph {
    RDCUAU_FE_GRAPH Graph;
    RDCUAU_FE_LINK Link[RDCUAU_FE_MIX_LINKS];
    unsigned long Kind[RDCUAU_FE_MIX_NODES], Capture[RDCUAU_FE_MIX_NODES];
    unsigned long SourcePin[8], Sources;
} RDCUAU_FE_MIXER_GRAPH;
/* Build controls over the existing wave graph. render 0 preserves the
   capture-only SUM stub. sources 0 means one fixed capture source.
   MUX inputs are 1..Sources, the values KSPROPERTY_AUDIO_MUX_SOURCE uses.
   Context: work; lock held or not. Never waits. */
void RdcuAuFeMixerGraph(const RDCUAU_FE_GRAPH *base, unsigned long render,
                        unsigned long volume, unsigned long mute, unsigned long sources,
                        RDCUAU_FE_MIXER_GRAPH *out);
int RdcuAuFeMixerCheck(const RDCUAU_FE_MIXER_GRAPH *g);

/* The wave filter's categories (uacwdm.cpp's Prepare): AUDIO always,
   RENDER only where render formats are (a capture-only device's render pin
   is a stub with no instance and the analog bridge range alone), CAPTURE
   where capture is. */
#define RDCUAU_FE_CAT_AUDIO     1UL
#define RDCUAU_FE_CAT_RENDER    2UL
#define RDCUAU_FE_CAT_CAPTURE   4UL
unsigned long RdcuAuFeCategories(unsigned long render, unsigned long capture);

/* ------------------------------------------------------------------ */
/* The remove hold of 98 SE and ME (uacwdm.cpp's design 30)            */
/* ------------------------------------------------------------------ */

#define RDCUAU_FE_REMOVE_QUIET_MS   250UL
#define RDCUAU_FE_REMOVE_HOLD_MS    5000UL

/* uacplan.c's UacPlanRemoveHold: 1 to keep waiting while a stream is not
   yet destroyed, a create or close executes, or one ended under 250 ms
   ago (quietMs: since the later of that and the hold's start); 0 at 5 s
   (heldMs: since the hold's start) whatever is left. */
int RdcuAuFeRemoveHold(unsigned long streams, unsigned long busy, unsigned long quietMs,
                       unsigned long heldMs);

/* UacPlanRemoveHoldTake: 1 to take the hold at all: PortCls's last device
   power state for the device was D0 and something of it is left to tear
   down (a stream, a handle open, a create or close executing). */
int RdcuAuFeRemoveTake(unsigned long d0, unsigned long streams, unsigned long opens,
                       unsigned long busy);

/* UacPlanRemoveWake: 1 to ask PortCls for D0 before it is given the
   remove: a remove with no surprise removal before it (old: the kernel
   is VMM, 98 SE and ME) of a device PortCls left powered down. */
int RdcuAuFeRemoveWake(unsigned long old, unsigned long surprised, unsigned long down);

#define RDCUAU_FE_TOPO_OK           0
#define RDCUAU_FE_TOPO_BAD_NODE     1
#define RDCUAU_FE_TOPO_BAD_PIN      2
#define RDCUAU_FE_TOPO_PIN_TO_PIN   3
#define RDCUAU_FE_TOPO_UNLINKED     4

/* uactopo.c's UacLinksCheck: every index in range, node pins only the
   standard in and out, no link from a filter pin to a filter pin, every
   node with an input and an output. */
int RdcuAuFeLinksCheck(const RDCUAU_FE_LINK *links, unsigned long count,
                       unsigned long nodes, unsigned long pins);

/* ------------------------------------------------------------------ */
/* A byte count as time                                                */
/* ------------------------------------------------------------------ */

/* bytes (high:low) * 10,000,000 / bytesPerSecond in 100 ns units, with
   32-bit limbs only (uacstream.h's Normalize): 1 with *outHigh:*outLow,
   0 when bytes' high part has its top bit set, bytesPerSecond is 0 or the
   result does not fit 63 bits. */
int RdcuAuFeTime(unsigned long high, unsigned long low, unsigned long bytesPerSecond,
                 unsigned long *outHigh, unsigned long *outLow);

#ifdef __cplusplus
}
#endif
#endif /* RDCUAUFE_H */
