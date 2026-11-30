/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * See rdcuaupc.h.
 */
#include "rdcuaupc.h"

/* What is left of `figure` since `then`, by 32 bits. A clock that went back
 * leaves nothing: no step waits for it to catch up. */
static unsigned long Left(unsigned long now, unsigned long then, unsigned long figure)
{
    unsigned long d = (now - then) & 0xFFFFFFFFUL;
    return d >= figure ? 0 : figure - d;
}

static void Clamp(unsigned long *v, unsigned long given, unsigned long low, unsigned long high)
{
    if (*v == UAC_PACE_NONE) *v = given;
    else if (*v < low) *v = low;
    else if (*v > high) *v = high;
}

void RdcuUacPaceSettings(UAC_PACE_SETTINGS *s)
{
    Clamp(&s->WriteMs, 10, 0, 1000);
    Clamp(&s->PollMs, 1000, 1000, 60000);
    Clamp(&s->HoldMs, 200, 0, 10000);
    Clamp(&s->ReleaseMs, 2000, 0, 60000);
}

void RdcuUacPaceInit(UAC_PACE *p, const UAC_PACE_SETTINGS *settings)
{
    unsigned char *b = (unsigned char *)p;
    unsigned int i;
    for (i = 0; i < sizeof(*p); i++) b[i] = 0;
    if (settings) p->Settings = *settings;
    else {
        p->Settings.WriteMs = p->Settings.PollMs = UAC_PACE_NONE;
        p->Settings.HoldMs = p->Settings.ReleaseMs = UAC_PACE_NONE;
    }
    RdcuUacPaceSettings(&p->Settings);
}

int RdcuUacPaceWrite(UAC_PACE *p, unsigned int entity, unsigned int selector, unsigned int channel, int value)
{
    unsigned int i, empty = UAC_PACE_SLOTS;
    if (p->Silent || entity > 255 || selector > 255 || channel > 255) return 0;
    for (i = 0; i < UAC_PACE_SLOTS; i++) {
        if (!p->Waiting[i]) { if (empty == UAC_PACE_SLOTS) empty = i; continue; }
        if (p->Slot[i].Entity != entity || p->Slot[i].Selector != selector || p->Slot[i].Channel != channel)
            continue;
        p->Slot[i].Value = value;
        p->Coalesced++;
        return 1;
    }
    if (empty == UAC_PACE_SLOTS) return 0;
    p->Slot[empty].Entity = (unsigned char)entity;
    p->Slot[empty].Selector = (unsigned char)selector;
    p->Slot[empty].Channel = (unsigned char)channel;
    p->Slot[empty].Value = value;
    p->Waiting[empty] = 1;
    return 1;
}

unsigned int RdcuUacPaceNext(UAC_PACE *p, unsigned long now, UAC_PACE_WRITE *write, unsigned long *waitMs)
{
    unsigned int i, k, any = 0;
    unsigned long left, least = 0xFFFFFFFFUL;
    if (p->Silent) return UAC_PACE_SILENT;
    if (p->Busy) return UAC_PACE_BUSY;
    for (k = 0; k < UAC_PACE_SLOTS; k++) {
        i = (p->Turn + k) % UAC_PACE_SLOTS;
        if (!p->Waiting[i]) continue;
        any = 1;
        left = p->Written[p->Slot[i].Entity] ? Left(now, p->SentAt[p->Slot[i].Entity], p->Settings.WriteMs) : 0;
        if (left) { if (left < least) least = left; continue; }
        *write = p->Slot[i];
        p->Waiting[i] = 0;
        p->Turn = (i + 1) % UAC_PACE_SLOTS;
        p->Written[write->Entity] = 1;
        p->SentAt[write->Entity] = now & 0xFFFFFFFFUL;
        p->Busy = 1;
        p->Sent++;
        return UAC_PACE_SEND;
    }
    if (!any) return UAC_PACE_IDLE;
    *waitMs = least;
    return UAC_PACE_WAIT;
}

unsigned int RdcuUacPaceBegin(UAC_PACE *p)
{
    if (p->Silent) return UAC_PACE_SILENT;
    if (p->Busy) return UAC_PACE_BUSY;
    p->Busy = 1;
    p->Sent++;
    return UAC_PACE_SEND;
}

void RdcuUacPaceDone(UAC_PACE *p, unsigned int result)
{
    unsigned int i;
    p->Busy = 0;
    if (result == UAC_PACE_REFUSED) p->Refused++;
    if (result != UAC_PACE_TIMEOUT) return;
    p->Silent = 1;
    for (i = 0; i < UAC_PACE_SLOTS; i++) if (p->Waiting[i]) { p->Waiting[i] = 0; p->Lost++; }
}

void RdcuUacPaceChanged(UAC_PACE *p)
{
    p->Change = 1;
}

int RdcuUacPacePoll(UAC_PACE *p, unsigned long now)
{
    if (p->Silent || !p->Change) return 0;
    if (p->Polled && Left(now, p->PolledAt, p->Settings.PollMs)) return 0;
    p->Change = 0;
    p->Polled = 1;
    p->PolledAt = now & 0xFFFFFFFFUL;
    return 1;
}

void RdcuUacPaceAltInit(UAC_PACE_ALT *a)
{
    a->Selected = a->Running = 0;
    a->At = a->Stopped = 0;
}

unsigned int RdcuUacPaceAltStart(UAC_PACE_ALT *a, const UAC_PACE *p, unsigned int alternate, unsigned long now,
                                 unsigned long *waitMs)
{
    if (!alternate || a->Running || p->Silent) return UAC_ALT_NONE;
    if (a->Selected == alternate) { a->Running = 1; return UAC_ALT_KEEP; }
    if (a->Selected) {
        *waitMs = Left(now, a->At, p->Settings.HoldMs);
        if (*waitMs) return UAC_ALT_WAIT;
    }
    return UAC_ALT_SET;
}

void RdcuUacPaceAltStop(UAC_PACE_ALT *a, unsigned long now)
{
    if (!a->Running) return;
    a->Running = 0;
    a->Stopped = now & 0xFFFFFFFFUL;
}

unsigned int RdcuUacPaceAltRelease(const UAC_PACE_ALT *a, const UAC_PACE *p, unsigned long now,
                                   unsigned long *waitMs)
{
    unsigned long hold, stop;
    if (!a->Selected || a->Running || p->Silent) return UAC_ALT_NONE;
    hold = Left(now, a->At, p->Settings.HoldMs);
    stop = Left(now, a->Stopped, p->Settings.ReleaseMs);
    *waitMs = hold > stop ? hold : stop;
    return *waitMs ? UAC_ALT_WAIT : UAC_ALT_SET;
}

void RdcuUacPaceAltDone(UAC_PACE_ALT *a, unsigned int alternate, unsigned int running, unsigned long now)
{
    a->Selected = alternate;
    a->Running = alternate != 0 && running;
    a->At = now & 0xFFFFFFFFUL;
    /* Selected with no stream on it: as one that has just stopped. */
    if (!a->Running) a->Stopped = a->At;
}
