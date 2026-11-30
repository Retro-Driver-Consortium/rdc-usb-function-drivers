/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 Yeo Kheng Meng
 * Original implementation; see rdcuaupl.h for the sources. No DDK samples
 * or third-party code used.
 */
#include "rdcuaupl.h"
#include "rdcuaucv.h"
#include "rdcuauli.h"

unsigned int RdcuUacPlanChannelMask(unsigned int config, unsigned int channels)
{
    unsigned int ones = 0, m = config & 0x7ffffffU;
    /* D31 (raw data): no positions. */
    if (config & 0x80000000U) return 0;
    while (m) { ones += m & 1; m >>= 1; }
    /* More named positions than channels: malformed, none kept. */
    if (ones > channels) return 0;
    /* Channels follow the named positions in bit order, then the unnamed
     * ones; positions 18..26 have no Windows bit and come after 0..17, so
     * the 0..17 prefix keeps its place and the rest stay unassigned. */
    return config & 0x3ffff;
}

unsigned int RdcuUacPlanCapacity(unsigned int maxPacket)
{
    return (maxPacket & 0x7ff) * (1 + ((maxPacket >> 11) & 3));
}

unsigned int RdcuUacPlanQueueMs(unsigned long raw)
{
    if (raw == UAC_QUEUE_NONE) return UAC_QUEUE_DEFAULT_MS;
    if (raw < UAC_QUEUE_MIN_MS) return UAC_QUEUE_MIN_MS;
    if (raw > UAC_QUEUE_MAX_MS) return UAC_QUEUE_MAX_MS;
    return (unsigned int)raw;
}

unsigned int RdcuUacPlanIsoLost(unsigned long urbStatus, unsigned int packets, unsigned int failed)
{
    return urbStatus == UAC_ISO_LOST_STATUS && packets && failed == packets;
}

unsigned int RdcuUacPlanDataRefused(unsigned long urbStatus, unsigned int packets)
{
    return urbStatus == UAC_ISO_BAD_START_STATUS && packets;
}

unsigned int RdcuUacPlanFbRefused(unsigned long urbStatus, unsigned int run)
{
    if (urbStatus != UAC_ISO_BAD_START_STATUS) return UAC_FB_NONE;
    return run < UAC_FB_RESTART_LIMIT - 1 ? UAC_FB_RESUBMIT : UAC_FB_OFF;
}

unsigned long RdcuUacPlanResyncFrame(unsigned long current, unsigned long index, unsigned long frames)
{
    return (current + UAC_RESYNC_LEAD + index * frames) & 0xFFFFFFFFUL;
}

unsigned long RdcuUacPlanSpanFrames(unsigned long spanUs)
{
    unsigned long n = spanUs / 1000UL + (spanUs % 1000UL ? 1UL : 0UL);
    return n ? n : 1UL;
}

unsigned int RdcuUacPlanBehind(unsigned long current, unsigned long start, unsigned long frames,
                           unsigned long slack)
{
    unsigned long lag = (current - ((start + frames) & 0xFFFFFFFFUL)) & 0xFFFFFFFFUL;
    return lag <= 0x7FFFFFFFUL && lag > slack;
}

unsigned int RdcuUacPlanDataDone(UAC_RECOVERY *r, unsigned int kind, unsigned int behind)
{
    unsigned int began = 0;
    switch (kind) {
    case UAC_DATA_AUDIO:
        r->ResyncRun = 0;
        r->LagSuspect = 0;
        break;
    case UAC_DATA_REFUSED:
        r->Resync = 1;
        break;
    case UAC_DATA_LOST:
    case UAC_DATA_EMPTY:
        if (!r->Resync && behind) { r->Resync = 1; began = 1; }
        r->LagSuspect = 1;
        break;
    default:
        break;
    }
    return began;
}

unsigned int RdcuUacPlanResyncStart(UAC_RECOVERY *r)
{
    if (r->ResyncRun >= UAC_RESYNC_LIMIT) return 0;
    r->ResyncRun++;
    r->Resync = 0;
    return 1;
}

unsigned int RdcuUacPlanFrameCancel(unsigned int stop, unsigned int cancelled, unsigned int forResync,
                                unsigned long ageMs)
{
    if (cancelled) return 0;
    return stop || (!forResync && ageMs > UAC_FRAME_WAIT_MS);
}

unsigned int RdcuUacPlanDataGate(unsigned int lagSuspect, unsigned int taken, unsigned int out,
                             unsigned int cancelled)
{
    if (!lagSuspect) return UAC_GATE_SUBMIT;
    if (taken) return UAC_GATE_FRAME;
    if (out) return cancelled ? UAC_GATE_SUBMIT : UAC_GATE_HOLD;
    return UAC_GATE_ASK;
}

unsigned int RdcuUacPlanResyncGate(unsigned int taken, unsigned int out)
{
    if (taken) return UAC_RSY_RUN;
    return out ? UAC_RSY_WAIT : UAC_RSY_ASK;
}

unsigned int RdcuUacPlanHoldExpired(unsigned int resync, unsigned long elapsedMs)
{
    return resync && elapsedMs > UAC_RESYNC_WAIT_MS;
}

unsigned int RdcuUacPlanResyncAhead(unsigned long frame, unsigned long ageMs, unsigned long *ahead)
{
    if (ageMs > UAC_FRAME_FRESH_MS) return 0;
    *ahead = (frame + ageMs) & 0xFFFFFFFFUL;
    return 1;
}

unsigned int RdcuUacPlanWorkerExit(unsigned int stop, unsigned int slotsOut, unsigned int frameOut)
{
    return stop && !slotsOut && !frameOut;
}

unsigned int RdcuUacPlanLostLimit(unsigned long spanUs)
{
    unsigned long n;
    if (!spanUs) spanUs = 1000UL;
    n = (UAC_LOST_LIMIT_MS * 1000UL + spanUs - 1) / spanUs;
    return n < 2 ? 2U : (unsigned int)n;
}

unsigned int RdcuUacPlanQueue(int highSpeed, unsigned int interval, unsigned int queueMs,
                          unsigned long bytesPerSecond, unsigned int frameBytes,
                          unsigned int capacity, unsigned long ringBytes,
                          unsigned int *packets, unsigned long *spanUs)
{
    unsigned int n, shift, ms;
    unsigned long span, urb, limit;
    shift = interval ? interval - 1 : 0;
    if (shift > 15) shift = 15;
    if (highSpeed) {
        n = shift < 6 ? 32U >> shift : 0;
        if (n < 8) n = 8;
        span = (125UL * n) << shift;
    } else {
        n = 4;
        span = 1000UL * n << shift;
    }
    if (packets) *packets = n;
    if (spanUs) *spanUs = span;
    queueMs = RdcuUacPlanQueueMs(queueMs);
    limit = ((unsigned long)queueMs * 1000UL + span - 1) / span;
    if (ringBytes) {
        /* span at most 32768 ms (bInterval 16): no product below wraps. */
        ms = (unsigned int)((span + 999) / 1000);
        urb = bytesPerSecond / 1000 * ms + (bytesPerSecond % 1000 * ms + 999) / 1000;
        urb += (urb + 7) / 8 + (unsigned long)frameBytes * n;
        if (capacity && urb > (unsigned long)capacity * n) urb = (unsigned long)capacity * n;
        if (!urb || urb >= ringBytes) limit = 0;  /* a ring under two URBs */
        else if ((ringBytes - urb) / urb < limit) limit = (ringBytes - urb) / urb;
    }
    if (limit < 2) limit = 2;
    if (limit > UAC_QUEUE_MAX_URBS) limit = UAC_QUEUE_MAX_URBS;
    return (unsigned int)limit;
}

void RdcuUacPlanLimits(UAC_LIMITS *out)
{
    out->RateMin = UAC_LIMIT_RATE_MIN; out->RateMax = UAC_LIMIT_RATE_MAX;
    out->IntervalHigh = UAC_LIMIT_INTERVAL_HIGH; out->IntervalFull = UAC_LIMIT_INTERVAL_FULL;
    out->FeedbackInterval = UAC_LIMIT_FEEDBACK_INTERVAL;
    out->FrameBytes = UAC_LIMIT_FRAME_BYTES;
    out->PacketHigh = UAC_LIMIT_PACKET_HIGH; out->PacketFull = UAC_LIMIT_PACKET_FULL;
}

unsigned int RdcuUacPlanWhy(const UAC_ALT *a, int highSpeed)
{
    unsigned int sync = RdcuUacPlanSync(a), why = 0;
    if (a->Interval < 1 || a->Interval > (highSpeed ? UAC_LIMIT_INTERVAL_HIGH : UAC_LIMIT_INTERVAL_FULL))
        why |= UAC_WHY_INTERVAL;
    if (!(a->DataEndpoint & 0x80) && sync == 1) {
        /* Explicit feedback: 4 bytes (16.16) at High Speed, 3 (10.14) at
         * Full Speed, an interval the feedback slots can poll. */
        if (!a->FeedbackEndpoint) {
            if (!a->SyncEndpoint) why |= UAC_WHY_NO_FEEDBACK;
        } else if (RdcuUacPlanCapacity(a->FeedbackMaxPacket) < (highSpeed ? 4U : 3U) ||
                 a->FeedbackInterval < 1 || a->FeedbackInterval > UAC_LIMIT_FEEDBACK_INTERVAL)
            why |= UAC_WHY_FEEDBACK;
    }
    if (RdcuUacPlanCapacity(a->MaxPacket) > (highSpeed ? UAC_LIMIT_PACKET_HIGH : UAC_LIMIT_PACKET_FULL))
        why |= UAC_WHY_PACKET;
    if ((unsigned int)a->Channels * a->Subslot > UAC_LIMIT_FRAME_BYTES) why |= UAC_WHY_FRAME;
    if (a->FormatTag == UAC_TAG_NONE) why |= UAC_WHY_ENCODING;
    else if (a->FormatTag != UAC_TAG_PCM && !RdcuUacConvKnown(a->FormatTag, a->Subslot, a->Bits))
        why |= UAC_WHY_FORMAT;
    return why;
}

static int Runnable(const UAC_ALT *a, int highSpeed)
{
    return (RdcuUacPlanWhy(a, highSpeed) & ~(UAC_WHY_FRAME | UAC_WHY_FORMAT | UAC_WHY_ENCODING)) == 0;
}

unsigned int RdcuUacPlanFormats(const UAC_DESC *desc, int capture, int highSpeed,
                            UAC_FORMAT *out, unsigned int max)
{
    return RdcuUacPlanFormatsFor(desc, capture, highSpeed, 0, out, max);
}

unsigned int RdcuUacPlanFormatsFor(const UAC_DESC *desc, int capture, int highSpeed,
                               unsigned int terminal, UAC_FORMAT *out, unsigned int max)
{
    unsigned int i, j, n = 0;
    if (!desc || !out) return 0;
    for (i = 0; i < desc->AltCount && n < max; i++) {
        const UAC_ALT *a = &desc->Alt[i];
        if (((a->DataEndpoint & 0x80) != 0) != (capture != 0)) continue;
        if (terminal && a->Terminal != terminal) continue;
        if (!Runnable(a, highSpeed)) continue;
        /* The wire format with its tag (26.12); the pin view is the
         * same for PCM, 16-bit for a format the driver converts. */
        if ((desc->Version == 1 || a->FormatTag != UAC_TAG_PCM) &&
            !RdcuUacConvKnown(a->FormatTag, a->Subslot, a->Bits)) continue;
        for (j = 0; j < n; j++)
            if (out[j].Channels == a->Channels && out[j].WireSubslot == a->Subslot &&
                out[j].WireBits == a->Bits && out[j].FormatTag == a->FormatTag &&
                out[j].Terminal == a->Terminal && out[j].ChannelConfig == a->ChannelConfig) break;
        if (j < n) continue;
        out[n].FormatTag = a->FormatTag;
        out[n].WireSubslot = a->Subslot; out[n].WireBits = a->Bits;
        out[n].Channels = a->Channels;
        out[n].Subslot = (UAC_BYTE)(a->FormatTag == UAC_TAG_PCM ? a->Subslot : 2);
        out[n].Bits = (UAC_BYTE)(a->FormatTag == UAC_TAG_PCM ? a->Bits : 16);
        out[n].ChannelConfig = a->ChannelConfig; out[n].Terminal = a->Terminal;
        n++;
    }
    return n;
}

unsigned int RdcuUacPlanPacketBytes(unsigned int rate, int highSpeed,
                                unsigned int interval, unsigned int frameBytes,
                                int headroom)
{
    unsigned int base = highSpeed ? 8000U : 1000U, period, frames;
    if (rate < UAC_LIMIT_RATE_MIN || rate > UAC_LIMIT_RATE_MAX || !frameBytes ||
        frameBytes > UAC_LIMIT_FRAME_BYTES || !interval ||
        interval > (highSpeed ? UAC_LIMIT_INTERVAL_HIGH : UAC_LIMIT_INTERVAL_FULL)) return 0;
    period = 1U << (interval - 1);
    /* rate * period <= 384000 * 8: no overflow. */
    frames = (rate * period + base - 1) / base + (headroom ? 1 : 0);
    return frames * frameBytes;
}

unsigned int RdcuUacPlanTerminal(const UAC_DESC *desc, int capture, int highSpeed)
{
    unsigned int i;
    if (!desc) return 0;
    for (i = 0; i < desc->AltCount; i++) {
        const UAC_ALT *a = &desc->Alt[i];
        if (((a->DataEndpoint & 0x80) != 0) == (capture != 0) && Runnable(a, highSpeed))
            return a->Terminal;
    }
    return 0;
}

unsigned int RdcuUacPlanTerminals(const UAC_DESC *desc, int capture, int highSpeed,
                              unsigned int *out, unsigned int max)
{
    unsigned int i, j, n = 0;
    if (!desc || !out) return 0;
    for (i = 0; i < desc->AltCount && n < max; i++) {
        const UAC_ALT *a = &desc->Alt[i];
        if (((a->DataEndpoint & 0x80) != 0) != (capture != 0)) continue;
        if (!Runnable(a, highSpeed)) continue;
        for (j = 0; j < n; j++)
            if (out[j] == a->Terminal) break;
        if (j < n) continue;
        out[n++] = a->Terminal;
    }
    return n;
}

unsigned int RdcuUacPlanEndpoints(const UAC_DESC *desc, int capture, int highSpeed,
                              unsigned int *out, unsigned int max)
{
    unsigned int t[8], n, i, j;
    if (!out || !max) return 0;
    n = RdcuUacPlanTerminals(desc, capture, highSpeed, t, 8);
    if (n < 2) {
        if (n) out[0] = t[0];
        return n;
    }
    /* Over both directions: an interface whose alternates link two
     * terminals, a playback and a capture one included, would be switched
     * under one pair by another. */
    for (i = 0; i < desc->AltCount; i++) {
        const UAC_ALT *a = &desc->Alt[i];
        if (!Runnable(a, highSpeed)) continue;
        for (j = 0; j < desc->AltCount; j++) {
            const UAC_ALT *b = &desc->Alt[j];
            if (!Runnable(b, highSpeed)) continue;
            /* One interface, two terminals; or one terminal, two interfaces. */
            if ((a->Interface == b->Interface) != (a->Terminal == b->Terminal)) {
                out[0] = t[0];
                return 1;
            }
        }
    }
    for (i = 0; i < n && i < max; i++) out[i] = t[i];
    return i;
}

static const struct {
    unsigned short Vid, Pid;
    unsigned int Quirks;
} quirks[] = {
    { 0x0db0, 0x419c, UAC_QUIRK_ENDPOINTS },  /* MSI MPG X570S Carbon Max WiFi */
    { 0x0db0, 0xa073, UAC_QUIRK_ENDPOINTS },  /* MSI MAG X570S Torpedo Max */
    { 0x0db0, 0xcc78, UAC_QUIRK_ENDPOINTS },  /* MSI MAG B850M Mortar WiFi */
};

unsigned int RdcuUacPlanQuirks(unsigned int vid, unsigned int pid)
{
    unsigned int i;
    for (i = 0; i < sizeof(quirks) / sizeof(quirks[0]); i++)
        if (quirks[i].Vid == vid && quirks[i].Pid == pid) return quirks[i].Quirks;
    return 0;
}

int RdcuUacPlanHasRate(const UAC_ALT *a, unsigned int rate)
{
    unsigned int i;
    if (!a || !rate) return 0;
    if (!a->RateCount) return rate >= a->RateMin && rate <= a->RateMax;
    for (i = 0; i < a->RateCount && i < UAC1_RATES; i++)
        if (a->Rate[i] == rate) return 1;
    return 0;
}

static int SameView(const UAC_FORMAT *a, const UAC_FORMAT *b)
{
    return a->Channels == b->Channels && a->Subslot == b->Subslot && a->Bits == b->Bits &&
           a->ChannelConfig == b->ChannelConfig && a->Terminal == b->Terminal;
}

unsigned int RdcuUacPlanOffer(UAC_FORMAT *formats, unsigned long *counts, unsigned long *rates,
                          unsigned int stride, unsigned int count)
{
    unsigned int i, j, k, m, n = 0;
    if (!formats || !counts || !rates || !stride) return 0;
    /* Stable insertion sort by rank, each format's rates with it. */
    for (i = 1; i < count; i++) {
        for (j = i; j && RdcuUacConvRank(formats[j - 1].FormatTag) > RdcuUacConvRank(formats[j].FormatTag); j--) {
            UAC_FORMAT f = formats[j]; unsigned long c = counts[j];
            formats[j] = formats[j - 1]; formats[j - 1] = f;
            counts[j] = counts[j - 1]; counts[j - 1] = c;
            for (k = 0; k < stride; k++) {
                unsigned long r = rates[j * stride + k];
                rates[j * stride + k] = rates[(j - 1) * stride + k];
                rates[(j - 1) * stride + k] = r;
            }
        }
    }
    for (i = 0; i < count; i++) {
        unsigned long kept = 0;
        if (counts[i] > stride) counts[i] = stride;
        for (k = 0; k < counts[i]; k++) {
            unsigned long rate = rates[i * stride + k];
            int covered = 0;
            if (formats[i].FormatTag != UAC_TAG_PCM)
                for (j = 0; j < n && !covered; j++)
                    if (SameView(&formats[j], &formats[i]))
                        for (m = 0; m < counts[j]; m++)
                            if (rates[j * stride + m] == rate) { covered = 1; break; }
            if (!covered) rates[i * stride + kept++] = rate;
        }
        if (!kept) continue;
        /* Kept: moved down to slot n (n <= i). */
        formats[n] = formats[i]; counts[n] = kept;
        if (n != i) for (k = 0; k < kept; k++) rates[n * stride + k] = rates[i * stride + k];
        n++;
    }
    return n;
}

int RdcuUacPlanPick(const UAC_DESC *desc, int capture, unsigned int terminal,
                unsigned int channels, unsigned int subslot, unsigned int bits,
                unsigned int config, unsigned int rate, int highSpeed, unsigned int *index)
{
    unsigned int i, need, best = 0, bestCap = 0;
    int found = 0;
    unsigned int tag = bits >> 8 ? bits >> 8 : UAC_TAG_PCM;
    bits &= 0xff;
    if (!desc || !index) return UAC_NO_AUDIO;
    for (i = 0; i < desc->AltCount; i++) {
        const UAC_ALT *a = &desc->Alt[i];
        unsigned int cap;
        if (((a->DataEndpoint & 0x80) != 0) != (capture != 0)) continue;
        if (a->FormatTag != tag) continue;
        if (a->Channels != channels || a->Subslot != subslot || a->Bits != bits) continue;
        if (config != UAC_PLAN_ANY_CONFIG && a->ChannelConfig != config) continue;
        if (terminal && a->Terminal != terminal) continue;
        if (!Runnable(a, highSpeed)) continue;
        if ((desc->Version == 1 || desc->Listed) && !RdcuUacPlanHasRate(a, rate)) continue;
        need = RdcuUacPlanPacketBytes(rate, highSpeed, a->Interval,
                                  (unsigned int)a->Channels * a->Subslot, RdcuUacPlanSync(a) == 1);
        cap = RdcuUacPlanCapacity(a->MaxPacket);
        if (!need || cap < need) continue;
        if (!found || cap < bestCap) { best = i; bestCap = cap; found = 1; }
    }
    if (!found) return UAC_NO_AUDIO;
    *index = best;
    return UAC_OK;
}
