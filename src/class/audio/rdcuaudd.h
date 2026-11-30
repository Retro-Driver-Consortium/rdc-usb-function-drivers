/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 Yeo Kheng Meng
 * Original code from USB Audio 2.0 sections 4.7, 4.9 and 4.10.
 * No Windows types, allocation, packed structures or unaligned reads.
 */
#ifndef RDCUAUDD_H
#define RDCUAUDD_H

#define UAC_MAX_ALTS 128
#define UAC_OK 0
#define UAC_BAD_DESCRIPTOR 1
#define UAC_TOO_MANY_ALTS 2
#define UAC_NO_AUDIO 3
/* Faults that do not refuse a function (roadmap question 355). */
#define UAC_FAULT_TOTAL 1      /* the AC header's total is not the descriptors' */
#define UAC_FAULT_ALT 2        /* an alternate is malformed: that alternate left out */
#define UAC_FAULT_INTERFACE 4  /* an interface of the function is not audio streaming */
#define UAC_FAULT_MANY 8       /* more alternates than are kept */
#define UAC_CLOCK_INVALID 4
#define UAC_CLOCK_SELECTION 5

typedef unsigned char UAC_BYTE;
typedef unsigned short UAC_WORD;

typedef struct UAC_ALT {
    UAC_BYTE Interface, Alternate, Terminal;
    UAC_BYTE Channels, Subslot, Bits;
    UAC_BYTE DataEndpoint, FeedbackEndpoint;
    UAC_BYTE Attributes, Interval, FeedbackInterval;
    UAC_WORD MaxPacket, FeedbackMaxPacket;
    unsigned int ChannelConfig; /* AS_GENERAL bmChannelConfig (UAC2 4.1) */
    /* USB Audio 1.0 (usb-wdm-free's audio design section 26): the
     * alternate's own rates from its Type I format descriptor, discrete
     * (RateCount 1..UAC1_RATES) or continuous (RateCount 0, RateMin to
     * RateMax), and its class-specific endpoint bmAttributes (D0 Sampling
     * Frequency, D7 MaxPacketsOnly). ChannelConfig holds the stream's
     * cluster wChannelConfig. Entity offsets point at UAC 1.0 layouts.
     * FormatTag: the Type I wFormatTag (rdcuaucv.h: PCM, PCM8, IEEE_FLOAT,
     * ALAW, MULAW; section 26.12); Subslot and Bits are the wire's. For
     * USB Audio 2.0 FormatTag alone is set, by bmFormats: UAC_TAG_NONE for
     * a capture alternate that names several formats, whose encoding is not
     * known. */
#define UAC1_RATES 32   /* rdcuaufm.h UAC_FMT_MAX_RATES: every rate the parser keeps */
    unsigned int RateCount, RateMin, RateMax, Rate[UAC1_RATES];
    UAC_BYTE EpControls, FormatTag;
    /* USB Audio 2.0: bmFormats as the alternate gives it (2.0 4.9.2); 0 for
     * 1.0. */
    unsigned int Formats;
    /* The capture endpoint that paces an OUT alternate, and the bytes of its
     * frame: 0 until the host turns implicit feedback on (rdcuauim.h). */
    UAC_BYTE SyncInterface, SyncAlternate, SyncEndpoint;
    UAC_WORD SyncFrame;
} UAC_ALT;

typedef struct UAC_DESC {
    const UAC_BYTE *Bytes; /* caller owns the immutable configuration */
    unsigned int Length;
    UAC_BYTE Control, First, Count;
    UAC_WORD Entity[256]; /* descriptor offsets; zero means absent */
    unsigned int AltCount, Skipped;
    unsigned int Faults;   /* UAC_FAULT_*: what was passed over, for a log */
    UAC_ALT Alt[UAC_MAX_ALTS];
    /* The release of the specification the function is of, 1, 2 or 3: what the
     * entities' layouts and the controls' forms are read by. 3 reads as 2: a
     * 3.0 function is written out in 2.0's layouts (rdcuaud3.h). */
    unsigned int Version;
    /* Each alternate lists its own rates and no clock is asked, though the
     * Version is not 1 (a BADD profile of 3.0). */
    unsigned int Listed;
    /* The bus speed a USB Audio 1.0 function was parsed for: 1 Full, 2 High. */
    unsigned int Speed;
} UAC_DESC;

/* Only the caller's function is parsed. Count must include Control.
 * A fault of one alternate leaves that alternate out; the function is
 * refused only when its framing cannot be followed or an entity cannot be
 * read (roadmap question 355).
 * On failure the output must not be consumed. Length may include trailing
 * transport storage; wTotalLength is the parsing boundary.
 */
int RdcuUacParse(const UAC_BYTE *bytes, unsigned int length,
             unsigned int control, unsigned int first, unsigned int count,
             UAC_DESC *result);

/* No encoding is known for the alternate: it is in no list and no pick. */
#define UAC_TAG_NONE 0

/* The encoding a capture alternate sends that names several formats (USB
 * Audio 2.0, 5.2.6.1.3): the host selects the alternate, sends GET CUR of the
 * read-only Audio Data Format control of its streaming interface
 * (RdcuUacCtlSetup, UAC_CTL_AS_INTERFACE, selector 3; 4 bytes) and gives what
 * came back here: length 0 for a refusal. The tag, set in *alt too, when the
 * answer is exactly one format that the alternate names and this core runs in
 * its layout; else UAC_TAG_NONE. The descriptors do not say whether the
 * control is there; the device may change what it sends, so the host asks
 * again each time it selects the alternate. Any other alternate is left as it
 * is.
 */
unsigned int RdcuUacEncoding(UAC_ALT *alt, const UAC_BYTE *answer, unsigned int length);

/* Find the function anchored by the PDO's MI number. Supports a full
 * configuration with an IAD and a parent-filtered/no-IAD configuration.
 * The latter must start at that AC interface and have consecutive AS
 * interfaces; a second AC or foreign interface ends the inferred scope.
 */
int RdcuUacFunction(const UAC_BYTE *bytes, unsigned int length,
                unsigned int first, unsigned int *control, unsigned int *count);

/* A whole-device PDO has no MI number: 98 SE under NUSB's EHCI, whose hub
 * does not split a class EF/02/01 (IAD) device, binds the device itself.
 * Its audio function starts at the first UAC2 audio IAD's bFirstInterface,
 * else at the first UAC2 AudioControl interface (alternate 0).
 */
int RdcuUacWholeFirst(const UAC_BYTE *bytes, unsigned int length, unsigned int *first);

/* Every interface of the PDO's configuration at alternate 0, in descriptor
 * order, with its endpoint count: what SELECT_CONFIGURATION lists, for a
 * function view and for the whole device alike (USBD may refuse a subset).
 * Fails on bad framing, a repeated alternate 0, more than max interfaces,
 * or a count other than bNumInterfaces.
 */
int RdcuUacAltZero(const UAC_BYTE *bytes, unsigned int length, UAC_BYTE *numbers,
               UAC_BYTE *pipes, unsigned int max, unsigned int *count);

/* selections[id] is a one-based CUR response for a multi-input selector.
 * A one-input selector needs no control request. Multipliers are rejected
 * until their ratio is implemented; never silently assume a 1:1 ratio.
 */
int RdcuUacClock(const UAC_DESC *desc, UAC_BYTE terminal,
             const UAC_BYTE *selections, UAC_BYTE *source);

/* The clock entities from a terminal to its clock source, in order: each
 * selector with the one-based input taken, each multiplier (UAC2 4.7.2.3;
 * the caller reads its numerator/denominator, only 1/1 is used). RdcuUacClock
 * is this walk without the path.
 */
#define UAC_CLOCK_HOPS 16
typedef struct UAC_CLOCK_PATH {
    UAC_BYTE Source, Count;
    UAC_BYTE Id[UAC_CLOCK_HOPS], Kind[UAC_CLOCK_HOPS], Pin[UAC_CLOCK_HOPS];
} UAC_CLOCK_PATH;
int RdcuUacClockPath(const UAC_DESC *desc, UAC_BYTE terminal,
                 const UAC_BYTE *selections, UAC_CLOCK_PATH *path);
#endif
