/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * See rdcuauim.h.
 */
#include "rdcuauim.h"
#include "rdcuaupl.h"

#define USAGE(a) (((a)->Attributes >> 4) & 3)

/* The clock entity a terminal names, 0 none (USB Audio 2.0, Tables 4-9 and
 * 4-10). */
static unsigned int ClockOf(const UAC_DESC *d, unsigned int terminal)
{
    unsigned int off = d->Entity[terminal];
    const UAC_BYTE *p;
    if (!off) return 0;
    p = d->Bytes + off;
    if (p[2] == 2) return p[7];
    if (p[2] == 3) return p[8];
    return 0;
}

static int Paces(const UAC_DESC *d, const UAC_ALT *p, const UAC_ALT *c, int highSpeed)
{
    unsigned int clock = ClockOf(d, p->Terminal);
    if (!(c->DataEndpoint & 0x80) || USAGE(c) != 2 || RdcuUacPlanSync(c) != 1) return 0;
    if (c->Interface == p->Interface || c->Interval != p->Interval) return 0;
    if (!clock || ClockOf(d, c->Terminal) != clock) return 0;
    return (RdcuUacPlanWhy(c, highSpeed) & ~(UAC_WHY_FORMAT | UAC_WHY_ENCODING)) == 0;
}

/* next: 1 the interface after the playback one, 0 the endpoint of its number. */
static const UAC_ALT *Find(const UAC_DESC *d, const UAC_ALT *p, int highSpeed, int next)
{
    const UAC_ALT *c, *same = 0, *one = 0;
    unsigned int i, count = 0, iface = 256;
    for (i = 0; i < d->AltCount; i++) {
        c = &d->Alt[i];
        if (!Paces(d, p, c, highSpeed)) continue;
        if (next ? c->Interface != p->Interface + 1
                 : (c->DataEndpoint & 15) != (p->DataEndpoint & 15)) continue;
        if (iface != 256 && iface != c->Interface) return 0;    /* two interfaces fit alike */
        iface = c->Interface;
        count++; one = c;
        if (c->Alternate == p->Alternate) same = c;
    }
    return same ? same : count == 1 ? one : 0;
}

unsigned int RdcuUacImplicitPair(UAC_DESC *d, int highSpeed)
{
    unsigned int i, n = 0;
    const UAC_ALT *c;
    UAC_ALT *p;
    if (!d || !d->Bytes) return 0;
    RdcuUacImplicitUnpair(d);
    if (d->Version < 2) return 0;       /* 1.0's endpoints have no usage bits */
    for (i = 0; i < d->AltCount; i++) {
        p = &d->Alt[i];
        if ((p->DataEndpoint & 0x80) || RdcuUacPlanSync(p) != 1 || p->FeedbackEndpoint) continue;
        c = Find(d, p, highSpeed, 0);
        if (!c) c = Find(d, p, highSpeed, 1);
        if (!c) continue;
        p->SyncInterface = c->Interface;
        p->SyncAlternate = c->Alternate;
        p->SyncEndpoint = c->DataEndpoint;
        p->SyncFrame = (UAC_WORD)((unsigned int)c->Channels * c->Subslot);
        n++;
    }
    return n;
}

void RdcuUacImplicitUnpair(UAC_DESC *d)
{
    unsigned int i;
    if (!d) return;
    for (i = 0; i < d->AltCount; i++) {
        d->Alt[i].SyncInterface = d->Alt[i].SyncAlternate = d->Alt[i].SyncEndpoint = 0;
        d->Alt[i].SyncFrame = 0;
    }
}

int RdcuUacImplicitInit(UAC_IMPLICIT *s, UAC_RATE *rate, unsigned int captureFrameBytes)
{
    if (!s || !rate || !rate->Ready || rate->FeedbackActive || !captureFrameBytes) return 0;
    s->Rate = rate;
    s->CaptureFrame = captureFrameBytes;
    s->Head = s->Count = 0;
    s->Mirrored = s->Filled = s->Refused = s->Dropped = 0;
    return 1;
}

int RdcuUacImplicitCapture(UAC_IMPLICIT *s, int ok, unsigned int bytes)
{
    unsigned int frames = bytes / s->CaptureFrame, low, high, n = UAC_IMPLICIT_NONE;
    /* Nominal frames a service interval, rounded outwards: at most 384, so a
     * count is never the mark of one that is not known. */
    low = s->Rate->Numerator / s->Rate->Base;
    high = (s->Rate->Numerator + s->Rate->Base - 1) / s->Rate->Base;
    low -= low / 8; high += high / 8;
    low = low ? low - 1 : 0; high++;
    if (ok && bytes % s->CaptureFrame == 0 && frames >= low && frames <= high &&
        frames <= s->Rate->MaxFrames) n = frames;
    else s->Refused++;
    if (s->Count == UAC_IMPLICIT_QUEUE) {
        s->Head = (s->Head + 1) % UAC_IMPLICIT_QUEUE;
        s->Count--;
        s->Dropped++;
    }
    s->Frames[(s->Head + s->Count++) % UAC_IMPLICIT_QUEUE] = (UAC_WORD)n;
    return n != UAC_IMPLICIT_NONE;
}

unsigned int RdcuUacImplicitNextBytes(UAC_IMPLICIT *s)
{
    unsigned int n = UAC_IMPLICIT_NONE;
    if (s->Count) {
        n = s->Frames[s->Head];
        s->Head = (s->Head + 1) % UAC_IMPLICIT_QUEUE;
        s->Count--;
    }
    if (n == UAC_IMPLICIT_NONE) { s->Filled++; return RdcuUacRateNextBytes(s->Rate); }
    s->Mirrored++;
    return n * s->Rate->FrameBytes;
}
