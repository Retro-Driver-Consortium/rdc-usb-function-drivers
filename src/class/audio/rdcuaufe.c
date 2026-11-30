/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Copyright (C) 2026 Yeo Kheng Meng
 *
 * rdcuaufe.c - the PortCls front end's pure part (rdcuaufe.h; design record
 * 0043, section 12). Written after usb-wdm-free's uacwdm.cpp, uacstream.h
 * and uactopo.c (the second copyright line); no line placed by a map.
 */

#include "rdcuaufe.h"
#include "rdcuaucv.h"
#include "rdcuauvo.h"

static void FeZero(void *p, unsigned long n)
{
    unsigned char *b = (unsigned char *)p;

    while (n--)
        *b++ = 0;
}

static void FeCopy(unsigned char *d, const unsigned char *s, unsigned long n)
{
    while (n--)
        *d++ = *s++;
}

/* ------------------------------------------------------------------ */
/* The formats one direction offers                                    */
/* ------------------------------------------------------------------ */

unsigned long RdcuAuFeTerminal(const UAC_DESC *desc, unsigned long capture,
                               unsigned long highSpeed)
{
    unsigned int ends[4];
    unsigned int n;

    n = RdcuUacPlanEndpoints(desc, capture != 0, highSpeed != 0, ends, 4);
    return n != 0 ? (unsigned long)ends[0] : 0UL;
}

void RdcuAuFeLearn(const UAC_DESC *desc, unsigned long capture, unsigned long highSpeed,
                   const unsigned long *rates, unsigned long count, RDCUAU_FE_DIR *dir)
{
    UAC_FORMAT all[UAC_PLAN_FORMATS];
    unsigned int n, i, index;
    unsigned long k, kept, term;

    FeZero(dir, sizeof(*dir));
    dir->Capture = capture != 0;
    term = RdcuAuFeTerminal(desc, capture, highSpeed);
    dir->Terminal = term;
    if (term == 0)
        return;
    dir->Jack = RdcuUacVolJack(desc, capture != 0, (unsigned int)term);
    if (count > RDCUAU_FE_RATES)
        count = RDCUAU_FE_RATES;
    n = RdcuUacPlanFormatsFor(desc, capture != 0, highSpeed != 0, (unsigned int)term, all,
                              UAC_PLAN_FORMATS);
    for (i = 0; i < n; i++) {
        const UAC_FORMAT *f = &all[i];

        /* 8-bit PCM is unsigned in WAVE (uacstream.h's Parse); a 1.0
           PCM8 alternate is offered converted, with a pin subslot of 2 */
        if (f->Subslot < 2 || f->Subslot > 4 || f->Terminal != term)
            continue;
        kept = 0;
        for (k = 0; k < count; k++)
            if (RdcuUacPlanPick(desc, capture != 0, (unsigned int)term, f->Channels, f->WireSubslot,
                                UAC_PLAN_BITS(f->FormatTag, f->WireBits), f->ChannelConfig,
                                (unsigned int)rates[k], highSpeed != 0, &index) == UAC_OK)
                dir->Rate[dir->Count][kept++] = rates[k];
        if (kept == 0)
            continue;
        dir->Format[dir->Count] = *f;
        dir->RateCount[dir->Count] = kept;
        dir->Count++;
    }
    dir->Count = RdcuUacPlanOffer(dir->Format, dir->RateCount, &dir->Rate[0][0],
                                  (unsigned int)RDCUAU_FE_RATES, (unsigned int)dir->Count);
    RdcuAuFeRanges(dir);
}

/* The order a rate is declared in (uacwdm.cpp's RateRank): playback
   48,000 first, then 44,100, then the rest (98 SE's KMixer opens at the
   first range it can); capture ascending (with 48,000 first a
   capture-only mono device faulted 98 SE's WDMAud at arrival). */
static unsigned long FeRank(unsigned long capture, unsigned long rate)
{
    if (capture)
        return 0;
    return rate == 48000UL ? 0UL : rate == 44100UL ? 1UL : 2UL;
}

void RdcuAuFeRanges(RDCUAU_FE_DIR *dir)
{
    unsigned long i, pass, k;

    dir->Ranges = 0;
    for (i = 0; i < dir->Count; i++)
        for (pass = 0; pass < 3; pass++)
            for (k = 0; k < dir->RateCount[i] && dir->Ranges < RDCUAU_FE_RANGES; k++) {
                if (FeRank(dir->Capture, dir->Rate[i][k]) != pass)
                    continue;
                dir->Range[dir->Ranges].Format = i;
                dir->Range[dir->Ranges].Rate = dir->Rate[i][k];
                dir->Ranges++;
            }
}

/* ------------------------------------------------------------------ */
/* A stream's format                                                   */
/* ------------------------------------------------------------------ */

int RdcuAuFeParse(const RDCUAU_FE_WAVE *w, RDCUAU_FE_PCM *pcm)
{
    unsigned long container = w->Bits, bits = w->Bits, positions = RDCUAU_FE_NO_MASK;
    unsigned long mask, ones = 0;

    if (w->Channels == 0 || w->Channels > 32 ||
        (container != 16 && container != 24 && container != 32) ||
        w->Rate < 8000UL || w->Rate > 384000UL ||
        w->BlockAlign != w->Channels * (container / 8) ||
        w->AvgBytes != w->Rate * w->BlockAlign || w->CbSize > w->Room)
        return 0;
    if (w->Tag == RDCUAU_FE_TAG_PCM) {
        if (w->CbSize != 0)
            return 0;
    } else {
        /* the extensible part: 22 bytes after the WAVEFORMATEX */
        if (w->Tag != RDCUAU_FE_TAG_EXTENSIBLE || w->CbSize < 22 || w->Room < 22)
            return 0;
        bits = w->ValidBits;
        if (bits == 0 || bits > container || !w->SubPcm)
            return 0;
        for (mask = w->Mask; mask != 0; mask >>= 1)
            ones += mask & 1UL;
        /* fewer positions than channels: the rest are unassigned */
        if (ones > w->Channels)
            return 0;
        positions = w->Mask;
    }
    pcm->Channels = w->Channels;
    pcm->Bits = bits;
    pcm->Container = container;
    pcm->Rate = w->Rate;
    pcm->BlockAlign = w->BlockAlign;
    pcm->BytesPerSecond = w->AvgBytes;
    pcm->Mask = positions;
    return 1;
}

long RdcuAuFeLookup(const RDCUAU_FE_DIR *dir, const RDCUAU_FE_PCM *pcm)
{
    unsigned long pass, i, k, device;

    for (pass = 0; pass < 2; pass++)
        for (i = 0; i < dir->Count; i++) {
            const UAC_FORMAT *x = &dir->Format[i];

            device = RdcuUacPlanChannelMask(x->ChannelConfig, x->Channels);
            if (x->Channels != pcm->Channels || (unsigned long)x->Subslot * 8UL != pcm->Container)
                continue;
            if (pcm->Mask != RDCUAU_FE_NO_MASK && pcm->Mask != 0 && device != 0 && pcm->Mask != device)
                continue;
            if (pass == 0 ? x->Bits != pcm->Bits : (dir->Capture && x->Bits > pcm->Bits))
                continue;
            for (k = 0; k < dir->RateCount[i]; k++)
                if (dir->Rate[i][k] == pcm->Rate)
                    return (long)i;
        }
    return -1L;
}

int RdcuAuFeStartOf(const RDCUAU_FE_DIR *dir, long index, const RDCUAU_FE_PCM *pcm,
                    RDCUAU_FE_START *start, RDCUAU_FE_WIRE *wire)
{
    const UAC_FORMAT *f;

    if (index < 0 || (unsigned long)index >= dir->Count)
        return 0;
    f = &dir->Format[index];
    start->Capture = dir->Capture;
    start->Terminal = f->Terminal;
    start->Channels = f->Channels;
    start->Subslot = f->WireSubslot;
    start->Bits = UAC_PLAN_BITS(f->FormatTag, f->WireBits);
    start->ChannelConfig = f->ChannelConfig;
    start->Rate = pcm->Rate;
    wire->Tag = f->FormatTag;
    wire->WireSubslot = f->WireSubslot;
    wire->Channels = f->Channels;
    wire->WireFrame = (unsigned long)f->Channels * f->WireSubslot;
    wire->RingFrame = (unsigned long)f->Channels * f->Subslot;
    return 1;
}

/* ------------------------------------------------------------------ */
/* The intersection's answer                                           */
/* ------------------------------------------------------------------ */

int RdcuAuFeOffer(const RDCUAU_FE_DIR *dir, unsigned long k, RDCUAU_FE_OFFER *out)
{
    const UAC_FORMAT *f;
    unsigned long positions;

    if (k >= dir->Ranges)
        return 0;
    f = &dir->Format[dir->Range[k].Format];
    out->Channels = f->Channels;
    out->Container = (unsigned long)f->Subslot * 8UL;
    out->Bits = f->Bits;
    out->Rate = dir->Range[k].Rate;
    /* the device's own positions, 0 (unassigned) where it names none:
       KMixer mixes into an unassigned layout as silence (uacwdm.cpp) */
    positions = RdcuUacPlanChannelMask(f->ChannelConfig, f->Channels);
    out->Mask = positions;
    out->Extensible = out->Channels > 2 || out->Container != 16 || out->Bits != out->Container ||
                      (positions != 0 && positions != (out->Channels == 1 ? 0x4UL : 0x3UL));
    return 1;
}

int RdcuAuFeAdmit(const RDCUAU_FE_OFFER *o, unsigned long maxChannels,
                  unsigned long minBits, unsigned long maxBits,
                  unsigned long minRate, unsigned long maxRate)
{
    if (maxChannels != 0xFFFFFFFFUL && maxChannels < o->Channels)
        return 0;
    if (o->Container < minBits || o->Container > maxBits)
        return 0;
    if (o->Rate < minRate || o->Rate > maxRate)
        return 0;
    return 1;
}

/* ------------------------------------------------------------------ */
/* The stream's ring and its position                                  */
/* ------------------------------------------------------------------ */

/* ms milliseconds of a format, rounded up. */
static unsigned long FeMsBytes(unsigned long bytesPerSecond, unsigned long ms)
{
    return bytesPerSecond / 1000UL * ms + (bytesPerSecond % 1000UL * ms + 999UL) / 1000UL;
}

unsigned long RdcuAuFeRingSize(unsigned long bytesPerSecond, unsigned long blockAlign,
                               unsigned long queueMs)
{
    unsigned long want = bytesPerSecond / 16UL, extra;

    /* uacstream.h: about 62 ms, plus 1.25 times the queue's milliseconds
       above 32 (the room UacPlanQueue's bound needs, its design 19.5) */
    if (queueMs > 32UL) {
        extra = ((queueMs > 128UL ? 128UL : queueMs) - 32UL) * 5UL / 4UL;
        want += FeMsBytes(bytesPerSecond, extra);
    }
    if (want < RDCUAU_FE_RING_MIN)
        want = RDCUAU_FE_RING_MIN;
    if (want > RDCUAU_FE_RING_MAX)
        want = RDCUAU_FE_RING_MAX;
    if (blockAlign == 0)
        return 0;
    return want - want % blockAlign;
}

unsigned long RdcuAuFeRingBound(const RDCUAU_FE_RING *r, const RDCUAU_FE_WIRE *wire)
{
    unsigned long frames;

    if (wire->RingFrame == 0)
        return 1UL;
    frames = r->Used / wire->RingFrame;
    if (frames == 0)
        return 1UL;
    return frames * wire->WireFrame;
}

void RdcuAuFeRingInit(RDCUAU_FE_RING *r, unsigned long capacity, unsigned long blockAlign,
                      unsigned long rate)
{
    unsigned long bytes;

    FeZero(r, sizeof(*r));
    r->Capacity = capacity;
    r->Used = capacity;
    r->BlockAlign = blockAlign;
    (void)RdcuAuFeRingNotify(r, rate, 10UL, &bytes);
}

unsigned long RdcuAuFeRingNotify(RDCUAU_FE_RING *r, unsigned long rate, unsigned long interval,
                                 unsigned long *bytes)
{
    if (interval == 0)
        interval = 10UL;
    if (interval > 1000UL)
        interval = 1000UL;
    /* whole frames: ceil(rate * interval / 1000) */
    r->NotifyBytes = ((rate * interval + 999UL) / 1000UL) * r->BlockAlign;
    r->Pending = 0;
    if (bytes != 0)
        *bytes = r->NotifyBytes;
    return interval;
}

void RdcuAuFeRingSetUsed(RDCUAU_FE_RING *r, unsigned long size)
{
    if (size > r->Capacity)
        size = r->Capacity;
    r->Used = r->BlockAlign != 0 ? size - size % r->BlockAlign : 0;
    if (r->Used != 0) {
        r->Filled %= r->Used;
        r->Completed %= r->Used;
    } else {
        r->Filled = 0;
        r->Completed = 0;
    }
}

void RdcuAuFeRingStop(RDCUAU_FE_RING *r, unsigned char *buffer)
{
    r->Filled = 0;
    r->Completed = 0;
    r->Errors = 0;
    r->Pending = 0;
    if (buffer != 0)
        FeZero(buffer, r->Capacity);
}

unsigned long RdcuAuFeRingPosition(const RDCUAU_FE_RING *r, unsigned long capture)
{
    return capture ? r->Completed : r->Filled;
}

void RdcuAuFeRingFill(RDCUAU_FE_RING *r, unsigned char *buffer, unsigned char *out,
                      unsigned long n)
{
    unsigned long part;

    if (r->Used == 0 || buffer == 0) {
        FeZero(out, n);
        return;
    }
    /* a byte taken is cleared before the new position can be read: a
       byte nobody wrote since goes out a lap later as silence */
    while (n != 0) {
        part = r->Used - r->Filled;
        if (part > n)
            part = n;
        FeCopy(out, buffer + r->Filled, part);
        FeZero(buffer + r->Filled, part);
        out += part;
        n -= part;
        r->Filled += part;
        if (r->Filled == r->Used)
            r->Filled = 0;
    }
}

int RdcuAuFeRingWrite(RDCUAU_FE_RING *r, unsigned char *buffer, const unsigned char *in,
                      unsigned long n)
{
    unsigned long part, total = n;
    int notify = 0;

    if (r->Used == 0 || buffer == 0 || n == 0)
        return 0;
    while (n != 0) {
        part = r->Used - r->Completed;
        if (part > n)
            part = n;
        FeCopy(buffer + r->Completed, in, part);
        in += part;
        n -= part;
        r->Completed += part;
        if (r->Completed == r->Used)
            r->Completed = 0;
    }
    r->Filled = r->Completed;
    if (r->NotifyBytes != 0) {
        r->Pending += total;
        if (r->Pending >= r->NotifyBytes) {
            r->Pending %= r->NotifyBytes;
            notify = 1;
        }
    }
    return notify;
}

int RdcuAuFeRingComplete(RDCUAU_FE_RING *r, unsigned long n, unsigned long errors)
{
    int notify = 0;

    if (r->Used != 0)
        r->Completed = (r->Completed + n % r->Used) % r->Used;
    if (errors > 0xFFFFFFFFUL - r->Errors)
        r->Errors = 0xFFFFFFFFUL;
    else
        r->Errors += errors;
    if (r->NotifyBytes != 0) {
        notify = n >= r->NotifyBytes;
        r->Pending += n % r->NotifyBytes;
        if (r->Pending >= r->NotifyBytes) {
            r->Pending -= r->NotifyBytes;
            notify = 1;
        }
    }
    return notify;
}

int RdcuAuFeRingContains(const RDCUAU_FE_RING *r, unsigned long offset, unsigned long count)
{
    return offset <= r->Used && count <= r->Used - offset;
}

/* ------------------------------------------------------------------ */
/* The engine's callbacks through the ring                             */
/* ------------------------------------------------------------------ */

/* uacwdm.cpp's 1.0 build: a converted format's frames pass through a run
   of at most 128 16-bit samples on the stack. */
#define FE_CONV_SAMPLES 128UL

void RdcuAuFeFillGain(RDCUAU_FE_RING *r, unsigned char *buffer, const RDCUAU_FE_WIRE *wire,
                      unsigned char *bytes, unsigned long n, const unsigned long *gain)
{
    unsigned char ring[2 * FE_CONV_SAMPLES];
    unsigned long frames, step, m;

    if (wire->Tag == UAC_TAG_PCM || wire->WireFrame == 0 || wire->Channels == 0 ||
        wire->Channels > FE_CONV_SAMPLES) {
        RdcuAuFeRingFill(r, buffer, bytes, n);
        if (gain != 0) RdcuUacVolScale(bytes, n, (unsigned int)wire->WireSubslot,
                                      (unsigned int)wire->Channels, gain, UAC_VOL_CHANNELS);
        return;
    }
    frames = n / wire->WireFrame;
    step = FE_CONV_SAMPLES / wire->Channels;
    while (frames != 0) {
        m = frames < step ? frames : step;
        RdcuAuFeRingFill(r, buffer, ring, m * wire->RingFrame);
        if (gain != 0) RdcuUacVolScale(ring, m * wire->RingFrame, 2,
                                      (unsigned int)wire->Channels, gain, UAC_VOL_CHANNELS);
        RdcuUacConvOut((unsigned int)wire->Tag, (unsigned int)wire->WireSubslot, ring,
                       (unsigned int)(m * wire->Channels), bytes);
        bytes += m * wire->WireFrame;
        frames -= m;
    }
    /* a part frame the engine never asks for, written as zero */
    FeZero(bytes, n % wire->WireFrame);
}

void RdcuAuFeFill(RDCUAU_FE_RING *r, unsigned char *buffer, const RDCUAU_FE_WIRE *wire,
                  unsigned char *bytes, unsigned long n)
{
    RdcuAuFeFillGain(r, buffer, wire, bytes, n, 0);
}

int RdcuAuFeData(RDCUAU_FE_RING *r, unsigned char *buffer, const RDCUAU_FE_WIRE *wire,
                 const unsigned char *bytes, unsigned long n, unsigned long *written)
{
    unsigned char ring[2 * FE_CONV_SAMPLES];
    unsigned long frames, step, m;
    int notify = 0;

    if (written != 0)
        *written = 0;
    if (r->Used == 0 || buffer == 0)
        return 0;
    if (wire->Tag == UAC_TAG_PCM || wire->WireFrame == 0 || wire->Channels == 0 ||
        wire->Channels > FE_CONV_SAMPLES) {
        if (written != 0)
            *written = n;
        return RdcuAuFeRingWrite(r, buffer, bytes, n);
    }
    frames = n / wire->WireFrame;
    if (written != 0)
        *written = frames * wire->RingFrame;
    step = FE_CONV_SAMPLES / wire->Channels;
    while (frames != 0) {
        m = frames < step ? frames : step;
        RdcuUacConvIn((unsigned int)wire->Tag, (unsigned int)wire->WireSubslot, bytes,
                      (unsigned int)(m * wire->Channels), ring);
        if (RdcuAuFeRingWrite(r, buffer, ring, m * wire->RingFrame))
            notify = 1;
        bytes += m * wire->WireFrame;
        frames -= m;
    }
    return notify;
}

int RdcuAuFeProgress(RDCUAU_FE_RING *r, const RDCUAU_FE_WIRE *wire, unsigned long n,
                     unsigned long errors)
{
    if (wire->Tag != UAC_TAG_PCM && wire->WireFrame != 0)
        n = n / wire->WireFrame * wire->RingFrame;
    return RdcuAuFeRingComplete(r, n, errors);
}

/* ------------------------------------------------------------------ */
/* The filter graphs, without controls                                 */
/* ------------------------------------------------------------------ */

#define FN RDCUAU_FE_FILTER_NODE
#define NI RDCUAU_FE_NODE_IN
#define NO RDCUAU_FE_NODE_OUT

/* Render only: wave pin 0 render sink, pin 1 bridge out, node 0 the DAC;
   topology pin 0 bridge in, pin 1 the speaker line, node 0 a SUM node. */
static const RDCUAU_FE_LINK RenderWave[2] = {
    { FN, 0, 0, NI }, { 0, NO, FN, 1 }
};
static const RDCUAU_FE_LINK RenderTopo[2] = {
    { FN, 0, 0, NI }, { 0, NO, FN, 1 }
};
/* Both, and capture only with a stub render line: wave pins 0 render,
   1 render bridge, 2 capture, 3 capture bridge, nodes 0 DAC and 1 ADC;
   topology pins 0 render in, 1 speaker, 2 the capture jack's line in,
   3 the line out to the wave filter, nodes 0 and 1 SUM. */
static const RDCUAU_FE_LINK BothWave[4] = {
    { FN, 0, 0, NI }, { 0, NO, FN, 1 },
    { FN, 3, 1, NI }, { 1, NO, FN, 2 }
};
static const RDCUAU_FE_LINK BothTopo[4] = {
    { FN, 0, 0, NI }, { 0, NO, FN, 1 },
    { FN, 2, 1, NI }, { 1, NO, FN, 3 }
};

static const RDCUAU_FE_GRAPH Graphs[3] = {
    { 2, 1, 2, RenderWave, 2, 1, 2, RenderTopo, 0, 1, -1, -1, 0, 1, -1, -1, 0, -1 },
    { 4, 2, 4, BothWave, 4, 2, 4, BothTopo, 0, 1, 2, 3, 0, 1, 2, 3, 0, 1 },
    { 4, 2, 4, BothWave, 4, 2, 4, BothTopo, 0, 1, 2, 3, 0, 1, 2, 3, 0, 1 }
};

const RDCUAU_FE_GRAPH *RdcuAuFeGraphFor(unsigned long render, unsigned long capture)
{
    if (render && capture)
        return &Graphs[2];
    if (render)
        return &Graphs[0];
    if (capture)
        return &Graphs[1];
    return 0;
}

unsigned long RdcuAuFeCategories(unsigned long render, unsigned long capture)
{
    return RDCUAU_FE_CAT_AUDIO | (render ? RDCUAU_FE_CAT_RENDER : 0UL) |
           (capture ? RDCUAU_FE_CAT_CAPTURE : 0UL);
}

static int FeEnd(unsigned long node, unsigned long pin, unsigned long nodes, unsigned long pins)
{
    if (node == FN)
        return pin < pins ? RDCUAU_FE_TOPO_OK : RDCUAU_FE_TOPO_BAD_PIN;
    if (node >= nodes)
        return RDCUAU_FE_TOPO_BAD_NODE;
    return pin == NI || pin == NO ? RDCUAU_FE_TOPO_OK : RDCUAU_FE_TOPO_BAD_PIN;
}

int RdcuAuFeLinksCheck(const RDCUAU_FE_LINK *links, unsigned long count,
                       unsigned long nodes, unsigned long pins)
{
    unsigned long i, n;
    int r, in, out;

    if (links == 0 && count != 0)
        return RDCUAU_FE_TOPO_BAD_NODE;
    for (i = 0; i < count; i++) {
        const RDCUAU_FE_LINK *l = &links[i];

        if ((r = FeEnd(l->FromNode, l->FromPin, nodes, pins)) != RDCUAU_FE_TOPO_OK)
            return r;
        if ((r = FeEnd(l->ToNode, l->ToPin, nodes, pins)) != RDCUAU_FE_TOPO_OK)
            return r;
        if (l->FromNode != FN && l->FromPin != NO)
            return RDCUAU_FE_TOPO_BAD_PIN;
        if (l->ToNode != FN && l->ToPin != NI)
            return RDCUAU_FE_TOPO_BAD_PIN;
        if (l->FromNode == FN && l->ToNode == FN)
            return RDCUAU_FE_TOPO_PIN_TO_PIN;
    }
    for (n = 0; n < nodes; n++) {
        in = 0;
        out = 0;
        for (i = 0; i < count; i++) {
            if (links[i].ToNode == n)
                in = 1;
            if (links[i].FromNode == n)
                out = 1;
        }
        if (!in || !out)
            return RDCUAU_FE_TOPO_UNLINKED;
    }
    return RDCUAU_FE_TOPO_OK;
}

#undef FN
#undef NI
#undef NO

/* ------------------------------------------------------------------ */
/* The remove hold of 98 SE and ME                                     */
/* ------------------------------------------------------------------ */

int RdcuAuFeRemoveHold(unsigned long streams, unsigned long busy, unsigned long quietMs,
                       unsigned long heldMs)
{
    if (heldMs >= RDCUAU_FE_REMOVE_HOLD_MS)
        return 0;
    return streams != 0 || busy != 0 || quietMs < RDCUAU_FE_REMOVE_QUIET_MS;
}

int RdcuAuFeRemoveTake(unsigned long d0, unsigned long streams, unsigned long opens,
                       unsigned long busy)
{
    return d0 != 0 && (streams != 0 || opens != 0 || busy != 0);
}

int RdcuAuFeRemoveWake(unsigned long old, unsigned long surprised, unsigned long down)
{
    return old != 0 && surprised == 0 && down != 0;
}

/* ------------------------------------------------------------------ */
/* A byte count as time                                                */
/* ------------------------------------------------------------------ */

#define FE_M32 0xFFFFFFFFUL

/* 64 by 32 division in 32-bit limbs: *q = (high:low) / d, *rest. */
static void FeDivide(unsigned long high, unsigned long low, unsigned long d,
                     unsigned long *qh, unsigned long *ql, unsigned long *rest)
{
    unsigned long r = 0, h = 0, l = 0, carry, bit;

    for (bit = 0; bit < 64; bit++) {
        carry = r >> 31;
        r = ((r << 1) | (high >> 31)) & FE_M32;
        high = ((high << 1) | (low >> 31)) & FE_M32;
        low = (low << 1) & FE_M32;
        h = ((h << 1) | (l >> 31)) & FE_M32;
        l = (l << 1) & FE_M32;
        if (carry || r >= d) {
            r = (r - d) & FE_M32;
            l |= 1UL;
        }
    }
    *qh = h;
    *ql = l;
    *rest = r;
}

/* x * y in two limbs, by 16-bit halves: no product passes 32 bits */
static void FeMul(unsigned long x, unsigned long y, unsigned long *hi, unsigned long *lo)
{
    unsigned long xl = x & 0xFFFFUL, xh = (x >> 16) & 0xFFFFUL;
    unsigned long yl = y & 0xFFFFUL, yh = (y >> 16) & 0xFFFFUL;
    unsigned long ll = xl * yl, lh = xl * yh, hl = xh * yl, hh = xh * yh;
    unsigned long mid = (ll >> 16) + (lh & 0xFFFFUL) + (hl & 0xFFFFUL);

    *lo = ((ll & 0xFFFFUL) | ((mid & 0xFFFFUL) << 16)) & FE_M32;
    *hi = (hh + (lh >> 16) + (hl >> 16) + (mid >> 16)) & FE_M32;
}

/* a += b, 64 bits in two limbs; 1 when the result passes 63 bits */
static int FeAdd(unsigned long *ah, unsigned long *al, unsigned long bh, unsigned long bl)
{
    unsigned long low = (*al + bl) & FE_M32;
    unsigned long high = (*ah + bh + (low < *al ? 1UL : 0UL)) & FE_M32;

    if (high < *ah || high > 0x7FFFFFFFUL)
        return 1;
    *ah = high;
    *al = low;
    return 0;
}

int RdcuAuFeTime(unsigned long high, unsigned long low, unsigned long bytesPerSecond,
                 unsigned long *outHigh, unsigned long *outLow)
{
    unsigned long qh, ql, rest, h1, l1, h2, l2, ph, pl, fh, fl, fr;
    unsigned long rh = 0, rl = 0;

    high &= FE_M32;
    low &= FE_M32;
    if ((high & 0x80000000UL) != 0 || bytesPerSecond == 0)
        return 0;
    /* the whole seconds' bytes, then the rest, as uacstream.h's Normalize */
    FeDivide(high, low, bytesPerSecond, &qh, &ql, &rest);
    FeMul(ql, 10000000UL, &h1, &l1);
    FeMul(qh, 10000000UL, &h2, &l2);
    if (h2 != 0)
        return 0;
    rl = l1;
    rh = h1;
    if (FeAdd(&rh, &rl, l2, 0UL))
        return 0;
    /* rest < bytesPerSecond, so rest * 10^7 / bytesPerSecond < 10^7 */
    FeMul(rest, 10000000UL, &ph, &pl);
    FeDivide(ph, pl, bytesPerSecond, &fh, &fl, &fr);
    if (FeAdd(&rh, &rl, fh, fl))
        return 0;
    *outHigh = rh;
    *outLow = rl;
    return 1;
}

/* The topology builder, with the wave graph and bridge numbers retained. */
static void FeMixerLink(RDCUAU_FE_MIXER_GRAPH *g, unsigned long from, unsigned long fp,
                         unsigned long to, unsigned long tp)
{
    RDCUAU_FE_LINK *l = &g->Link[g->Graph.TopoLinkCount++];
    l->FromNode = from; l->FromPin = fp; l->ToNode = to; l->ToPin = tp;
}
static unsigned long FeMixerNode(RDCUAU_FE_MIXER_GRAPH *g, unsigned long kind, unsigned long cap)
{
    unsigned long n = g->Graph.TopoNodes++;
    g->Kind[n] = kind; g->Capture[n] = cap;
    return n;
}
void RdcuAuFeMixerGraph(const RDCUAU_FE_GRAPH *base, unsigned long render,
                        unsigned long volume, unsigned long mute, unsigned long sources,
                        RDCUAU_FE_MIXER_GRAPH *out)
{
    unsigned long n, last, first, s;
    FeZero(out, sizeof(*out));
    if (base == 0) return;
    out->Graph = *base;
    out->Graph.TopoLinks = out->Link;
    out->Graph.TopoNodes = out->Graph.TopoLinkCount = 0;
    first = FeMixerNode(out, render ? RDCUAU_FE_VOLUME : RDCUAU_FE_SUM, 0);
    FeMixerLink(out, RDCUAU_FE_FILTER_NODE, (unsigned long)base->TopoRenderIn, first, 1);
    last = first;
    if (render) {
        last = FeMixerNode(out, RDCUAU_FE_MUTE, 0);
        FeMixerLink(out, first, 0, last, 1);
    }
    FeMixerLink(out, last, 0, RDCUAU_FE_FILTER_NODE, (unsigned long)base->TopoSpeaker);
    if (base->TopoMic < 0) return;
    if (sources > 8) sources = 0;
    out->Sources = sources >= 2 ? sources : 1;
    first = FeMixerNode(out, sources >= 2 ? RDCUAU_FE_MUX : volume ? RDCUAU_FE_VOLUME :
                         mute ? RDCUAU_FE_MUTE : RDCUAU_FE_SUM, 1);
    for (s = 0; s < out->Sources; s++) {
        out->SourcePin[s] = s == 0 ? (unsigned long)base->TopoMic : out->Graph.TopoPins++;
        FeMixerLink(out, RDCUAU_FE_FILTER_NODE, out->SourcePin[s], first, sources >= 2 ? s + 1 : 1);
    }
    last = first;
    if (sources >= 2 && volume) {
        n = FeMixerNode(out, RDCUAU_FE_VOLUME, 1);
        FeMixerLink(out, last, 0, n, 1); last = n;
    }
    if (mute && (sources >= 2 || volume)) {
        n = FeMixerNode(out, RDCUAU_FE_MUTE, 1);
        FeMixerLink(out, last, 0, n, 1); last = n;
    }
    FeMixerLink(out, last, 0, RDCUAU_FE_FILTER_NODE, (unsigned long)base->TopoCaptureOut);
}
int RdcuAuFeMixerCheck(const RDCUAU_FE_MIXER_GRAPH *g)
{
    unsigned long n, i, in, out;
    if (g->Graph.TopoPins > RDCUAU_FE_MIX_PINS || g->Graph.TopoNodes > RDCUAU_FE_MIX_NODES ||
        g->Graph.TopoLinkCount > RDCUAU_FE_MIX_LINKS) return 0;
    for (i = 0; i < g->Graph.TopoLinkCount; i++) {
        const RDCUAU_FE_LINK *l = &g->Link[i];
        if (l->FromNode == RDCUAU_FE_FILTER_NODE) {
            if (l->FromPin >= g->Graph.TopoPins) return 0;
        } else if (l->FromNode >= g->Graph.TopoNodes || l->FromPin != 0) return 0;
        if (l->ToNode == RDCUAU_FE_FILTER_NODE) {
            if (l->ToPin >= g->Graph.TopoPins || l->FromNode == RDCUAU_FE_FILTER_NODE) return 0;
        } else {
            if (l->ToNode >= g->Graph.TopoNodes || l->ToPin < 1 ||
                l->ToPin > (g->Kind[l->ToNode] == RDCUAU_FE_MUX ? g->Sources : 1)) return 0;
        }
    }
    for (n = 0; n < g->Graph.TopoNodes; n++) {
        in = out = 0;
        for (i = 0; i < g->Graph.TopoLinkCount; i++) {
            if (g->Link[i].ToNode == n) in |= 1UL << (g->Link[i].ToPin - 1);
            if (g->Link[i].FromNode == n) out++;
        }
        if (out != 1 || in != (g->Kind[n] == RDCUAU_FE_MUX ? (1UL << g->Sources) - 1 : 1)) return 0;
    }
    return 1;
}
