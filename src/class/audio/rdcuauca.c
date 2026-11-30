/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * See rdcuauca.h. USB Audio 2.0 4.7.2.7, 5.2.5.6 and 5.2.5.7; USB Audio 1.0
 * 4.3.2.4, 5.2.2.3 and 5.2.2.4.
 */
#include "rdcuauca.h"

static int May(const UAC_CAP_HOST *h, unsigned int entity, unsigned int selector, unsigned int channel)
{
    UAC_CAP_CONTROL c;
    if (!h->Claims) return 1;
    c.Entity = (UAC_BYTE)entity; c.Selector = (UAC_BYTE)selector; c.Channel = (UAC_BYTE)channel;
    return RdcuUacClaimMay(h->Claims, &c, h->Holder);
}

static long Request(UAC_CAP_HOST *h, UAC_BYTE unit, unsigned long selector, unsigned long channel, int read,
                    unsigned long attribute, void *bytes, unsigned long size, unsigned long *got)
{
    long s;
    if (!read) h->Writes++;
    s = h->Feature(h->Context, unit, selector, channel, read, attribute, bytes, size, got);
    if (s < 0) { h->Failures++; h->LastStatus = s; }
    return s;
}

static int Position(UAC_CAP_HOST *h, UAC_BYTE id, unsigned char *pin)
{
    return Request(h, id, 1, 0, 1, UAC_CTL_CUR, pin, 1, 0) >= 0;
}

/* Whether a Selector Unit's control can be set: 1.0 has no form that cannot. */
static int Settable(const UAC_DESC *d, unsigned int id)
{
    unsigned int off = d->Entity[id];
    const UAC_BYTE *p;
    if (!off) return 0;
    p = d->Bytes + off;
    if (d->Version == 1) return p[2] == 5;
    /* The graph's walk held it to 7 + bNrInPins bytes. */
    return p[2] == 5 && p[0] >= 7 && p[0] >= 7U + p[4] && (p[5 + p[4]] & 3) == 3;
}

int RdcuUacCapSelect(UAC_CAP_HOST *h, const UAC_DESC *desc, const UAC_CAP_GRAPH *g, unsigned int s)
{
    const UAC_CAP_SOURCE *src;
    unsigned char old[UAC_CAP_SELECTORS], read[UAC_CAP_SELECTORS], put[UAC_CAP_SELECTORS], pin;
    unsigned int i;
    if (!h || !desc || !g || (g->Flags & UAC_CAP_INCOMPLETE) || !g->Chooser || !s || s > g->SourceCount)
        return UAC_SELECT_NONE;
    src = &g->Source[s - 1];
    for (i = 0; i < src->Count; i++)
        if (!May(h, src->Selector[i], 1, 0)) return UAC_SELECT_HELD;
    /* Where each is now, before any moves. */
    for (i = 0; i < src->Count; i++) {
        read[i] = put[i] = 0; old[i] = 0;
        if (Position(h, src->Selector[i], &old[i])) read[i] = 1;
        if (!(read[i] && old[i] == src->Input[i]) && !Settable(desc, src->Selector[i])) return UAC_SELECT_FIXED;
    }
    for (i = src->Count; i-- > 0; ) {
        if (read[i] && old[i] == src->Input[i]) continue;
        pin = src->Input[i];
        put[i] = 1;
        if (Request(h, src->Selector[i], 1, 0, 0, UAC_CTL_CUR, &pin, 1, 0) < 0) break;
        pin = 0;
        if (read[i] && (!Position(h, src->Selector[i], &pin) || pin != src->Input[i])) break;
    }
    if (i == (unsigned int)-1) return UAC_OK;
    /* The ones written, the last first; one whose place was not known stays. */
    for (; i < src->Count; i++)
        if (put[i] && read[i]) (void)Request(h, src->Selector[i], 1, 0, 0, UAC_CTL_CUR, &old[i], 1, 0);
    return UAC_SELECT_FAILED;
}

int RdcuUacCapSlot(const UAC_CAP_LEVEL *l, int mute, unsigned int slot)
{
    unsigned int mode = mute ? l->MuteMode : l->VolumeMode;
    unsigned int n = mute ? l->MuteChannels : l->VolumeChannels;
    if (slot >= UAC_VOL_SLOTS) return 0;
    if (mode == UAC_VOL_MASTER) return slot == 0;
    return mode == UAC_VOL_CHANNEL && slot >= 1 && slot <= n;
}

int RdcuUacCapRange(UAC_CAP_HOST *h, const UAC_DESC *desc, const UAC_CAP_LEVEL *l, unsigned int slot,
                    UAC_VOL_RANGE *range)
{
    unsigned char b[2 + 6 * UAC_VOL_RANGES];
    unsigned long got = 0, n, i;
    if (!RdcuUacCapSlot(l, 0, slot)) return 0;
    for (i = 0; i < sizeof(b); i++) b[i] = 0;
    if (desc->Version == 1) {
        b[0] = 1;
        for (i = 0; i < 3; i++)
            if (Request(h, l->VolumeUnit, 2, slot, 1, 0x82 + i, b + 2 + 2 * i, 2, 0) < 0) return 0;
        n = 1;
    } else {
        /* As the level engine: every subrange, else the first alone. */
        if (Request(h, l->VolumeUnit, 2, slot, 1, UAC_CTL_RANGE_ATTRIBUTE, b, sizeof(b), &got) < 0 &&
            Request(h, l->VolumeUnit, 2, slot, 1, UAC_CTL_RANGE_ATTRIBUTE, b, 8, &got) < 0) return 0;
        if (got < 8) return 0;
        n = (unsigned long)b[0] | ((unsigned long)b[1] << 8);
        if (n > 1 && got < 2 + 6 * n) { n = 1; b[0] = 1; b[1] = 0; }
        if (!n || n > UAC_VOL_RANGES) return 0;
    }
    if (!RdcuUacVolRange(b, (unsigned int)(2 + 6 * n), range)) return 0;
    range->KsMax = range->KsTop;
    return 1;
}

unsigned int RdcuUacCapVolume(UAC_CAP_HOST *h, const UAC_CAP_LEVEL *l, const UAC_VOL_RANGE *ranges,
                              unsigned int have, const long *levels, unsigned int channels,
                              unsigned int *asked)
{
    unsigned int slot, i, n = 0, set = 0;
    unsigned char b[2];
    long level;
    int v;
    for (slot = 0; slot < UAC_VOL_SLOTS && channels; slot++) {
        if (!RdcuUacCapSlot(l, 0, slot)) continue;
        n++;
        if (!(have & (1u << slot)) || !May(h, l->VolumeUnit, 2, slot)) continue;
        if (slot) level = levels[(slot - 1) % channels];
        else for (level = levels[0], i = 1; i < channels; i++) if (levels[i] > level) level = levels[i];
        v = RdcuUacVolFromKs(level, &ranges[slot]);
        b[0] = (unsigned char)(unsigned int)v; b[1] = (unsigned char)((unsigned int)v >> 8);
        if (Request(h, l->VolumeUnit, 2, slot, 0, UAC_CTL_CUR, b, 2, 0) >= 0) set++;
    }
    if (asked) *asked = n;
    return set;
}

unsigned int RdcuUacCapMute(UAC_CAP_HOST *h, const UAC_CAP_LEVEL *l, int mute, unsigned int *asked)
{
    unsigned int slot, n = 0, set = 0;
    unsigned char b;
    for (slot = 0; slot < UAC_VOL_SLOTS; slot++) {
        if (!RdcuUacCapSlot(l, 1, slot)) continue;
        n++;
        if (!May(h, l->MuteUnit, 1, slot)) continue;
        b = (unsigned char)(mute != 0);
        if (Request(h, l->MuteUnit, 1, slot, 0, UAC_CTL_CUR, &b, 1, 0) >= 0) set++;
    }
    if (asked) *asked = n;
    return set;
}

int RdcuUacCapRead(UAC_CAP_HOST *h, const UAC_CAP_LEVEL *l, int mute, unsigned int slot, int *value)
{
    unsigned char b[2];
    UAC_BYTE unit;
    unsigned long selector = mute ? 1 : 2, size = mute ? 1 : 2;
    if (!RdcuUacCapSlot(l, mute, slot)) return 0;
    b[1] = 0;
    unit = l->VolumeUnit;
    if (mute) unit = l->MuteUnit;
    if (Request(h, unit, selector, slot, 1, UAC_CTL_CUR, b, size, 0) < 0 ||
        !RdcuUacCtlValue(UAC_CTL_FEATURE, selector, b, size, 0)) return 0;
    if (mute) { *value = b[0]; return 1; }
    *value = (int)((unsigned int)b[0] | ((unsigned int)b[1] << 8));
    if (*value >= 32768) *value -= 65536;
    return 1;
}
