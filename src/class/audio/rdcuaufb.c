/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * See rdcuaufb.h.
 */
#include "rdcuaufb.h"
#include "rdcuauwa.h"

void RdcuUacLossInit(UAC_LOSS *l, unsigned int policy, int highSpeed, unsigned int interval,
                     UAC_WATCH_TICK now)
{
    l->Policy = policy == UAC_LOSS_PLAY ? UAC_LOSS_PLAY : UAC_LOSS_END;
    l->Active = l->Lost = l->Off = l->Losses = l->Returns = 0;
    l->Last = now;
    l->PacketUs = RdcuUacFeedbackPacketUs(highSpeed, interval);
    l->UnusableUs = l->QuietUs = l->From = 0;
}

int RdcuUacLossValue(UAC_LOSS *l, UAC_WATCH_TICK now, unsigned long stamp)
{
    int ended = l->Lost != 0;
    if (l->Off) return 0;
    l->Active = 1;
    l->Last = now; l->From = stamp;
    l->UnusableUs = l->QuietUs = 0;
    if (ended) { l->Lost = 0; l->Returns++; }
    return ended;
}

void RdcuUacLossBad(UAC_LOSS *l, unsigned long packets)
{
    l->UnusableUs = RdcuUacFeedbackAdd(l->UnusableUs, packets, l->PacketUs);
}

void RdcuUacLossData(UAC_LOSS *l, unsigned long stamp, unsigned long spanUs)
{
    /* Before the first usable value every data transfer counts. */
    if (l->Active && !RdcuUacFeedbackAfter(stamp, l->From)) return;
    l->QuietUs = RdcuUacFeedbackAdd(l->QuietUs, 1, spanUs);
}

void RdcuUacLossOff(UAC_LOSS *l)
{
    if (l->Off) return;
    l->Off = 1;
    if (!l->Lost) { l->Lost = 1; l->Losses++; }
}

unsigned int RdcuUacLossCheck(UAC_LOSS *l, UAC_WATCH_TICK now)
{
    unsigned int began;
    if (l->Off) return UAC_LOSS_NONE;
    began = !l->Lost;
    if (began) {
        if (!RdcuUacFeedbackStaleBoth(now, l->Last, l->UnusableUs, l->QuietUs, (int)l->Active))
            return UAC_LOSS_NONE;
        l->Lost = 1;
        l->Losses++;
    }
    if (l->Policy == UAC_LOSS_END) return UAC_LOSS_STOP;
    return began ? UAC_LOSS_BEGAN : UAC_LOSS_NONE;
}

void RdcuUacDetectInit(UAC_DETECT *d, int on)
{
    d->On = on != 0;
    d->Locked = d->Run = d->Refused = d->Shifted = 0;
    d->Shift = d->Candidate = 0;
}

/* value shifted left by `shift` bits (right when below 0); 0 when bits are
 * lost off the top. */
static unsigned int Shifted(unsigned int value, int shift)
{
    if (shift < 0) return value >> -shift;
    if (shift && value >> (32 - shift)) return 0;
    return value << shift;
}

/* The one shift that brings the value within an eighth of nominal: 1 with
 * *shift. */
static int Fits(const UAC_RATE *r, unsigned int value, int *shift)
{
    unsigned int v, tolerance = r->Nominal / 8;
    int s;
    for (s = -UAC_DETECT_SHIFT; s <= UAC_DETECT_SHIFT; s++) {
        v = Shifted(value, s);
        if (v >= r->Nominal - tolerance && v <= r->Nominal + tolerance) { *shift = s; return 1; }
    }
    return 0;
}

/* The value as 16.16 in four bytes, which either speed takes. */
static int Use(UAC_RATE *r, unsigned int v)
{
    unsigned char b[4];
    b[0] = (unsigned char)v; b[1] = (unsigned char)(v >> 8);
    b[2] = (unsigned char)(v >> 16); b[3] = (unsigned char)(v >> 24);
    return RdcuUacRateFeedback(r, b, 4);
}

/* A value refused: a run ends; in use, one more refused in a row, given up
 * at UAC_DETECT_DROP. */
static void Reject(UAC_DETECT *d)
{
    if (!d->Locked) { d->Run = 0; return; }
    if (++d->Refused >= UAC_DETECT_DROP) { d->Locked = 0; d->Run = 0; }
}

int RdcuUacDetectFeedback(UAC_DETECT *d, UAC_RATE *r, const unsigned char *bytes, unsigned int length)
{
    unsigned int value, bad;
    int shift;
    if (!d || !d->On || !r || !r->Ready)
        return RdcuUacRateFeedback(r, bytes, length);
    /* Not a value: refused as one, so it breaks a run and counts against a
     * shift in use; nothing at all is no value and not a refusal. */
    if (!bytes || (length != 3u && length != 4u)) {
        if (length) Reject(d);
        return RdcuUacRateFeedback(r, bytes, length);
    }
    value = bytes[0] | ((unsigned int)bytes[1] << 8) | ((unsigned int)bytes[2] << 16);
    if (length == 4u) value |= (unsigned int)bytes[3] << 24;
    if (d->Locked) {
        if (Use(r, Shifted(value, d->Shift))) { d->Refused = 0; d->Shifted++; return 1; }
        Reject(d);
        return 0;
    }
    bad = r->BadFeedback;
    if (RdcuUacRateFeedback(r, bytes, length)) { d->Run = 0; return 1; }
    if (!Fits(r, value, &shift)) { d->Run = 0; return 0; }
    d->Run = d->Run && shift == d->Candidate ? d->Run + 1 : 1;
    d->Candidate = shift;
    if (d->Run < UAC_DETECT_RUN) return 0;
    /* Refused still by the endpoint's capacity. */
    if (!Use(r, Shifted(value, shift))) { r->BadFeedback = bad + 1; d->Run = 0; return 0; }
    /* Not a bad value after all. */
    r->BadFeedback = bad;
    d->Locked = 1; d->Shift = shift; d->Refused = 0; d->Shifted++;
    return 1;
}

int RdcuUacDetectPacket(UAC_DETECT *d, UAC_RATE *r, const unsigned char *buffer, unsigned int bufferBytes,
                        unsigned int offset, unsigned int length, unsigned int stride)
{
    /* The bounds and the empty packet are RdcuUacRateFeedbackPacket's; a
     * packet with bytes outside its bounds is refused as a value is. */
    if (!d || !d->On || !r || !r->Ready || !length)
        return RdcuUacRateFeedbackPacket(r, buffer, bufferBytes, offset, length, stride);
    if (!buffer || !stride || stride > bufferBytes || offset > bufferBytes - stride || length > stride) {
        Reject(d);                      /* outside its bounds */
        return RdcuUacRateFeedbackPacket(r, buffer, bufferBytes, offset, length, stride);
    }
    return RdcuUacDetectFeedback(d, r, buffer + offset, length) ? UAC_FEEDBACK_VALUE : UAC_FEEDBACK_BAD;
}
