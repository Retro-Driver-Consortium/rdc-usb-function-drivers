/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 Yeo Kheng Meng
 * The clock walk, claims and set sequence of the UAC 2.0 transport, from
 * USB Audio 2.0 control facts (sections 4.7.2, 5.2), cut out of it to run
 * on a request hook (rdcuauck.h). No kit sample, vendor implementation or
 * binary code was used.
 */
#include "rdcuauck.h"
#include "rdcuauli.h"
#include "rdcuaupl.h"

typedef char RdcuUacClockRequires32BitUnsigned[(sizeof(unsigned int) == 4) ? 1 : -1];

static unsigned int Word32(const UAC_BYTE *p)
{
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8) | ((unsigned int)p[2] << 16) | ((unsigned int)p[3] << 24);
}

static void Clear(void *p, unsigned int n)
{
    UAC_BYTE *b = (UAC_BYTE *)p;
    while (n--) *b++ = 0;
}

static const UAC_BYTE *Entity(const UAC_CLOCKS *d, unsigned int id)
{
    unsigned int off = id < 256 ? d->Desc->Entity[id] : 0;
    return off ? d->Desc->Bytes + off : 0;
}

void RdcuUacClockInit(UAC_CLOCKS *d, const UAC_DESC *desc, UAC_CLOCK_REQUEST request, void *context)
{
    Clear(d, sizeof(*d));
    d->Desc = desc; d->Request = request; d->Context = context;
}

/* One request: 1 done, 0 not. Once the hook has said the device does not
 * answer, nothing more is sent by this call. */
static int Ask(UAC_CLOCKS *d, UAC_CLOCK_WALK *w, UAC_BYTE entity, int input, UAC_BYTE request,
               UAC_BYTE selector, unsigned char *bytes, unsigned int *length)
{
    int r;
    if (w->Silent) return 0;
    r = d->Request(d->Context, entity, input, request, selector, bytes, length);
    if (r < 0) w->Silent = 1;
    return r > 0;
}

/* Up to 32 frequency subranges (UAC2 5.2.1, layout 3) of a clock source. */
#define RANGES UAC_CLOCK_RANGES
typedef UAC_CLOCK_RANGE3 RANGE3;
#define CLAIMS UAC_CLOCK_CLAIMS
/* A source that refuses a RANGE request (its count or the whole of it)
 * runs at its current frequency, and that alone is offered. */
static int SourceCurrent(UAC_CLOCKS *d, UAC_CLOCK_WALK *w, UAC_BYTE id, RANGE3 *r, unsigned int *count)
{
    UAC_BYTE cur[4];
    unsigned int size = sizeof(cur);
    if (!Ask(d, w, id, 1, 1, 1, cur, &size) || size != sizeof(cur) || !Word32(cur)) return 0;
    r[0].Min = r[0].Max = Word32(cur); r[0].Res = 0;
    *count = 1;
    return 1;
}

/* 1 with *count ranges; 0 when the source is not used. */
static int SourceRanges(UAC_CLOCKS *d, UAC_CLOCK_WALK *w, UAC_BYTE id, RANGE3 *r, unsigned int *count)
{
    UAC_BYTE countBytes[2], range[2 + RANGES * 12];
    unsigned int size, n, i, previousMaximum = 0;
    *count = 0;
    size = sizeof(countBytes);
    if (!Ask(d, w, id, 1, 2, 1, countBytes, &size)) /* RANGE frequency */
        return SourceCurrent(d, w, id, r, count);
    if (size != sizeof(countBytes)) return 0;
    n = countBytes[0] | ((unsigned int)countBytes[1] << 8);
    if (!n) return 0;
    if (n > RANGES) n = RANGES; /* the first of them */
    size = 2 + 12 * n;
    if (!Ask(d, w, id, 1, 2, 1, range, &size)) return SourceCurrent(d, w, id, r, count);
    if (size != 2 + 12 * n || range[0] != countBytes[0] || range[1] != countBytes[1])
        return 0;
    for (i = 0; i < n; i++) {
        r[i].Min = Word32(range + 2 + i * 12);
        r[i].Max = Word32(range + 6 + i * 12);
        r[i].Res = Word32(range + 10 + i * 12);
        if (!r[i].Min || r[i].Max < r[i].Min ||
            (r[i].Min == r[i].Max ? r[i].Res != 0 : r[i].Res == 0) ||
            (i && r[i].Min <= previousMaximum)) return 0;
        previousMaximum = r[i].Max;
    }
    *count = n;
    return 1;
}

static int InRanges(const RANGE3 *r, unsigned int n, unsigned int rate)
{
    unsigned int i;
    for (i = 0; i < n; i++)
        if (rate >= r[i].Min && rate <= r[i].Max &&
            (r[i].Min == r[i].Max || !((rate - r[i].Min) % r[i].Res))) return 1;
    return 0;
}

static const unsigned int CommonRates[] = { 8000, 11025, 16000, 22050, 32000, 44100, 48000,
                                     88200, 96000, 176400, 192000 };

static void AddRate(unsigned int *rates, unsigned int max, unsigned int *count, unsigned int rate)
{
    unsigned int i, j;
    if (rate < UAC_LIMIT_RATE_MIN || rate > UAC_LIMIT_RATE_MAX) return;
    for (i = 0; i < *count && rates[i] < rate; i++) ;
    if (i < *count && rates[i] == rate) return;
    if (*count == max) return;
    for (j = *count; j > i; j--) rates[j] = rates[j - 1];
    rates[i] = rate; (*count)++;
}

/* A multiplier counts only at 1/1 (CM_NUMERATOR/DENOMINATOR, UAC2 5.2.5.3). */
static int UnityMultiplier(UAC_CLOCKS *d, UAC_CLOCK_WALK *w, UAC_BYTE id)
{
    UAC_BYTE a[2], b[2];
    unsigned int size = 2, size2 = 2;
    if (!Ask(d, w, id, 1, 1, 1, a, &size) || size != 2) return 0;
    if (!Ask(d, w, id, 1, 1, 2, b, &size2) || size2 != 2) return 0;
    return (a[0] | (a[1] << 8)) == (b[0] | (b[1] << 8)) && (a[0] | a[1]);
}

/* Walk from a clock entity towards its sources. With rate 0, collect every
 * reachable source's rates; with a rate, find the first path that carries
 * it and record the selector inputs taken. Bounded by depth. */
static int WalkEntity(UAC_CLOCKS *d, unsigned int id, UAC_CLOCK_WALK *w, unsigned int depth);
static int PathFree(const UAC_CLOCKS *d, const UAC_CLOCK_PATH *path, unsigned int count, UAC_BYTE source,
                    unsigned int rate);

/* A clock selector's bmControls, after baCSourceID[] (0 if absent). */
static unsigned int SelectorControls(const UAC_BYTE *p)
{
    return p[0] > 5U + p[4] ? p[5 + p[4]] : 0;
}

static int Walk(UAC_CLOCKS *d, unsigned int id, UAC_CLOCK_WALK *w, unsigned int depth)
{
    int found;
    if (id >= 256 || depth >= UAC_CLOCK_HOPS || w->OnPath[id] || ++w->Visits > UAC_CLOCK_VISITS || w->Silent)
        return 0;
    w->OnPath[id] = 1;
    found = WalkEntity(d, id, w, depth);
    w->OnPath[id] = 0;
    return found;
}

static int WalkEntity(UAC_CLOCKS *d, unsigned int id, UAC_CLOCK_WALK *w, unsigned int depth)
{
    const UAC_BYTE *p = Entity(d, id);
    unsigned int i, n;
    RANGE3 *r = w->Scratch;
    if (!p) return 0;
    if (p[2] == 10) {
        if (!SourceRanges(d, w, (UAC_BYTE)id, r, &n)) return 0;
        if (!w->Rate) {
            for (i = 0; i < n; i++) {
                unsigned int k, lo, hi, steps;
                if (!w->Phase) {
                    /* Pass 0, every source: exact rates and the common
                     * rates a range holds, so no stepped extra displaces
                     * them from the bounded list. */
                    if (r[i].Min == r[i].Max) { AddRate(w->Rates, w->Max, w->Count, r[i].Min); continue; }
                    w->Stepped = 1;
                    for (k = 0; k < sizeof(CommonRates) / sizeof(CommonRates[0]); k++)
                        if (InRanges(&r[i], 1, CommonRates[k])) AddRate(w->Rates, w->Max, w->Count, CommonRates[k]);
                    continue;
                }
                /* Pass 1: a range's step-aligned rates inside 8..384 kHz,
                 * all of them when 16 or fewer, else the two ends. */
                if (r[i].Min == r[i].Max || r[i].Max < UAC_LIMIT_RATE_MIN || r[i].Min > UAC_LIMIT_RATE_MAX) continue;
                /* From below 8 kHz: a step above the whole span reaches no
                 * rate in it (and would wrap the sum). */
                if (r[i].Min < UAC_LIMIT_RATE_MIN && r[i].Res > UAC_LIMIT_RATE_MAX) continue;
                lo = r[i].Min;
                if (lo < UAC_LIMIT_RATE_MIN) lo += (UAC_LIMIT_RATE_MIN - lo + r[i].Res - 1) / r[i].Res * r[i].Res;
                hi = r[i].Max > UAC_LIMIT_RATE_MAX ? UAC_LIMIT_RATE_MAX : r[i].Max;
                if (lo > hi) continue;
                hi = lo + (hi - lo) / r[i].Res * r[i].Res;
                steps = (hi - lo) / r[i].Res + 1;
                if (steps <= 16)
                    for (k = 0; k < steps; k++) AddRate(w->Rates, w->Max, w->Count, lo + k * r[i].Res);
                else {
                    AddRate(w->Rates, w->Max, w->Count, lo);
                    AddRate(w->Rates, w->Max, w->Count, hi);
                }
            }
            return 0; /* keep walking every input */
        }
        if (!InRanges(r, n, w->Rate)) return 0;
        /* A source whose frequency is not writable must already run the
         * rate; otherwise another path is tried. */
        if ((p[5] & 3) != 3) {
            UAC_BYTE cur[4];
            unsigned int size = sizeof(cur);
            if (!Ask(d, w, (UAC_BYTE)id, 1, 1, 1, cur, &size) || size != sizeof(cur) ||
                Word32(cur) != w->Rate) return 0;
        }
        /* A source Start will not set (external, or frequency not
         * writable) must already be valid where it says (D3..2): an
         * unlocked one leaves the selector's other inputs to try. */
        if (((p[5] >> 2) & 3) && (!(p[4] & 3) || (p[5] & 3) != 3)) {
            UAC_BYTE valid = 0;
            unsigned int size = 1;
            if (!Ask(d, w, (UAC_BYTE)id, 1, 1, 2, &valid, &size) || size != 1 ||
                valid != 1) return 0;
        }
        /* A path another running stream holds at other values is not
         * usable: keep looking for an independent one. */
        if (!PathFree(d, &w->Path, depth, (UAC_BYTE)id, w->Rate)) { w->Held = 1; return 0; }
        w->Path.Source = (UAC_BYTE)id;
        w->Path.Count = (UAC_BYTE)depth;
        return 1;
    }
    if (p[2] == 12) {
        if (!UnityMultiplier(d, w, (UAC_BYTE)id)) return 0;
        w->Path.Id[depth] = (UAC_BYTE)id; w->Path.Kind[depth] = 12; w->Path.Pin[depth] = 1;
        return Walk(d, p[4], w, depth + 1);
    }
    if (p[2] == 11) {
        /* bmControls follows baCSourceID[]; a selector whose control is not
         * writable (D1..0 != 3) runs only on its current input. A writable
         * one tries its current input first. */
        UAC_BYTE current = 0, pin;
        unsigned int size = 1, controls = SelectorControls(p);
        /* A one-input selector without a readable control is on input 1;
         * no request is made (it may stall). */
        if (p[4] == 1 && !(controls & 3)) current = 1;
        else if (!Ask(d, w, (UAC_BYTE)id, 1, 1, 1, &current, &size) || size != 1 ||
                 current < 1 || current > p[4])
            current = 0;
        /* Step 0: the current input; then, if writable, every other one. */
        for (i = 0; i <= p[4]; i++) {
            if (!i) { if (!current) continue; pin = current; }
            else { if ((controls & 3) != 3 || i == current) continue; pin = (UAC_BYTE)i; }
            w->Path.Id[depth] = (UAC_BYTE)id; w->Path.Kind[depth] = 11; w->Path.Pin[depth] = pin;
            if (Walk(d, p[4 + pin], w, depth + 1)) return 1;
        }
    }
    return 0;
}

static unsigned int TerminalClock(const UAC_CLOCKS *d, UAC_BYTE terminal)
{
    const UAC_BYTE *p = Entity(d, terminal);
    if (!p) return 0;
    if (p[2] == 2) return p[7];
    if (p[2] == 3) return p[8];
    return 0;
}

/* USB Audio 1.0: the rates the terminal's alternates list, no request: a
 * discrete list as given, a continuous range as the common rates in it. */
int RdcuUacListRates(const UAC_DESC *d, UAC_BYTE terminal, unsigned int *rates, unsigned int max,
                     unsigned int *count)
{
    unsigned int i, k;
    if (!d || !rates || !count) return UAC_CLOCK_INVALID;
    *count = 0;
    for (i = 0; i < d->AltCount; i++) {
        const UAC_ALT *a = &d->Alt[i];
        if (a->Terminal != terminal) continue;
        if (a->RateCount)
            for (k = 0; k < a->RateCount && k < UAC1_RATES; k++) AddRate(rates, max, count, a->Rate[k]);
        else
            for (k = 0; k < sizeof(CommonRates) / sizeof(CommonRates[0]); k++)
                if (CommonRates[k] >= a->RateMin && CommonRates[k] <= a->RateMax)
                    AddRate(rates, max, count, CommonRates[k]);
    }
    return *count ? UAC_OK : UAC_CLOCK_RATE;
}

int RdcuUacClockRates(UAC_CLOCKS *d, UAC_CLOCK_WALK *w, UAC_BYTE terminal, unsigned int *rates,
                      unsigned int max, unsigned int *count)
{
    unsigned int clock;
    if (!d || !w || !rates || !count) return UAC_CLOCK_INVALID;
    if (d->Desc->Listed) return RdcuUacListRates(d->Desc, terminal, rates, max, count);
    *count = 0;
    clock = TerminalClock(d, terminal);
    if (!clock) return UAC_CLOCK_INVALID;
    Clear(w, sizeof(*w));
    w->Rates = rates; w->Max = max; w->Count = count;
    (void)Walk(d, clock, w, 0);
    /* The second pass only for stepped ranges: a device of discrete rates
     * sees one walk's requests. */
    if (w->Stepped) {
        w->Phase = 1; w->Visits = 0;
        (void)Walk(d, clock, w, 0);
    }
    /* A device that stopped answering during the walk: no discovery. */
    if (w->Silent) { *count = 0; return UAC_CLOCK_SILENT; }
    return *count ? UAC_OK : UAC_CLOCK_RATE;
}

/* The entities of a path with their values: each
 * selector at its input, the source at the rate. */
static unsigned int PathClaims(const UAC_CLOCK_PATH *path, unsigned int rate, UAC_BYTE *ids, unsigned int *values)
{
    unsigned int i, n = 0;
    for (i = 0; i < path->Count; i++)
        if (path->Kind[i] == 11) { ids[n] = path->Id[i]; values[n++] = path->Pin[i]; }
    ids[n] = path->Source; values[n++] = rate;
    return n;
}

static const UAC_CLOCK_CLAIM *FindClaim(const UAC_CLOCKS *d, UAC_BYTE id)
{
    unsigned int i;
    for (i = 0; i < CLAIMS; i++) if (d->Claim[i].Users && d->Claim[i].Id == id) return &d->Claim[i];
    return 0;
}

/* The first count hops of path and the source at rate
 * agree with every claim. */
static int PathFree(const UAC_CLOCKS *d, const UAC_CLOCK_PATH *path, unsigned int count, UAC_BYTE source,
                    unsigned int rate)
{
    unsigned int i;
    const UAC_CLOCK_CLAIM *c;
    for (i = 0; i < count; i++) {
        if (path->Kind[i] != 11) continue;
        c = FindClaim(d, path->Id[i]);
        if (c && c->Value != path->Pin[i]) return 0;
    }
    c = FindClaim(d, source);
    return !c || c->Value == rate;
}

/* Every entity is checked before any is taken: a stream
 * never moves a selector or a rate another running stream depends on. */
static int ClaimPath(UAC_CLOCKS *d, const UAC_CLOCK_PATH *path, unsigned int rate)
{
    UAC_BYTE ids[UAC_CLOCK_HOPS + 1];
    unsigned int values[UAC_CLOCK_HOPS + 1], n = PathClaims(path, rate, ids, values), i, j, free = 0;
    for (i = 0; i < n; i++) {
        const UAC_CLOCK_CLAIM *c = FindClaim(d, ids[i]);
        if (c && c->Value != values[i]) return UAC_CLOCK_BUSY;
        if (!c) free++;
    }
    for (j = 0; j < CLAIMS; j++) if (!d->Claim[j].Users) { if (free) free--; }
    if (free) return UAC_CLOCK_FULL;
    for (i = 0; i < n; i++) {
        for (j = 0; j < CLAIMS && !(d->Claim[j].Users && d->Claim[j].Id == ids[i]); j++) ;
        if (j == CLAIMS) {
            for (j = 0; j < CLAIMS && d->Claim[j].Users; j++) ;
            d->Claim[j].Id = ids[i]; d->Claim[j].Value = values[i]; d->Claim[j].Users = 0;
        }
        d->Claim[j].Users++;
    }
    return UAC_OK;
}

void RdcuUacClockRelease(UAC_CLOCKS *d, const UAC_CLOCK_PATH *path, unsigned int rate)
{
    UAC_BYTE ids[UAC_CLOCK_HOPS + 1];
    unsigned int values[UAC_CLOCK_HOPS + 1], n, i, j;
    n = PathClaims(path, rate, ids, values);
    for (i = 0; i < n; i++)
        for (j = 0; j < CLAIMS; j++)
            if (d->Claim[j].Users && d->Claim[j].Id == ids[i]) { d->Claim[j].Users--; break; }
}

/* USB Audio 1.0 has no clock entity: the rate is the data endpoint's
 * Sampling Frequency control, set after the alternate is selected. */

/* ADC-1 5.2.3.2.3.1: SET_CUR (0x01) of SAMPLING_FREQ_CONTROL (0x01) to the
 * data endpoint, 3 bytes, where its class-specific endpoint descriptor
 * sets D0 (an endpoint without it runs its one rate). Then GET_CUR (0x81),
 * advisory: many devices stall it; a different answer is given in
 * *actual and the stream runs at the asked rate, as the specification has
 * a discrete endpoint round only a rate it does not list. */
int RdcuUacEndpointRate(UAC_CLOCK_REQUEST request, void *context, const UAC_ALT *alt, unsigned int rate,
                        unsigned int *actual)
{
    UAC_BYTE b[3];
    unsigned int size = 3;
    int r;
    *actual = rate;
    if (!(alt->EpControls & 1)) return UAC_OK;
    b[0] = (UAC_BYTE)rate; b[1] = (UAC_BYTE)(rate >> 8); b[2] = (UAC_BYTE)(rate >> 16);
    r = request(context, alt->DataEndpoint, 0, 0x01, 1, b, &size);
    if (r <= 0) return r < 0 ? UAC_CLOCK_SILENT : UAC_CLOCK_IO;
    b[0] = b[1] = b[2] = 0;
    size = 3;
    r = request(context, alt->DataEndpoint, 1, 0x81, 1, b, &size);
    if (r < 0) return UAC_CLOCK_SILENT;
    if (r > 0 && size == 3)
        *actual = (unsigned int)b[0] | ((unsigned int)b[1] << 8) | ((unsigned int)b[2] << 16);
    return UAC_OK;
}

/* Set the stream's clock path: selector inputs, then the source frequency
 * (written only if it differs and the control is writable), then read back
 * the frequency and, if readable, the validity. */
int RdcuUacClockSet(UAC_CLOCKS *d, UAC_CLOCK_WALK *w, UAC_BYTE terminal, unsigned int rate,
                    UAC_CLOCK_PATH *path)
{
    UAC_BYTE current[4], valid, pin;
    const UAC_BYTE *src;
    unsigned int size, clock, i;
    int status;
    if (!d || !w || !path || !rate) return UAC_CLOCK_INVALID;
    if (d->Desc->Listed) {
        /* Nothing to set and nothing held: the rate is an alternate's or it is not. */
        Clear(path, sizeof(*path));
        for (i = 0; i < d->Desc->AltCount; i++)
            if (d->Desc->Alt[i].Terminal == terminal && RdcuUacPlanHasRate(&d->Desc->Alt[i], rate)) return UAC_OK;
        return UAC_CLOCK_RATE;
    }
    clock = TerminalClock(d, terminal);
    if (!clock) return UAC_CLOCK_INVALID;
    Clear(w, sizeof(*w));
    w->Rate = rate;
    if (!Walk(d, clock, w, 0)) return w->Silent ? UAC_CLOCK_SILENT : w->Held ? UAC_CLOCK_BUSY : UAC_CLOCK_RATE;
    status = ClaimPath(d, &w->Path, rate);
    if (status != UAC_OK) return status;
    status = UAC_CLOCK_IO;
    for (i = 0; i < w->Path.Count; i++) {
        const UAC_BYTE *sel;
        if (w->Path.Kind[i] != 11) continue;
        sel = Entity(d, w->Path.Id[i]);
        /* The walk already established a one-input or read-only selector
         * is on this input: only a writable one is read and set. */
        if (!sel || (SelectorControls(sel) & 3) != 3) continue;
        size = 1; pin = 0;
        if (!Ask(d, w, w->Path.Id[i], 1, 1, 1, &pin, &size) || size != 1) goto done;
        if (pin != w->Path.Pin[i]) {
            pin = w->Path.Pin[i]; size = 1;
            if (!Ask(d, w, w->Path.Id[i], 0, 1, 1, &pin, &size)) goto done;
            /* Read back: a selector that took the SET and stayed is refused. */
            size = 1; pin = 0;
            if (!Ask(d, w, w->Path.Id[i], 1, 1, 1, &pin, &size) || size != 1 ||
                pin != w->Path.Pin[i]) goto done;
        }
    }
    src = Entity(d, w->Path.Source);
    size = sizeof(current);
    if (!Ask(d, w, w->Path.Source, 1, 1, 1, current, &size) || size != sizeof(current)) goto done;
    if (Word32(current) != rate) {
        if ((src[5] & 3) != 3) { status = UAC_CLOCK_RATE; goto done; } /* frequency read only */
        current[0] = (UAC_BYTE)rate; current[1] = (UAC_BYTE)(rate >> 8);
        current[2] = (UAC_BYTE)(rate >> 16); current[3] = (UAC_BYTE)(rate >> 24);
        size = sizeof(current);
        if (!Ask(d, w, w->Path.Source, 0, 1, 1, current, &size)) goto done;
        size = sizeof(current);
        if (!Ask(d, w, w->Path.Source, 1, 1, 1, current, &size) || size != sizeof(current) ||
            Word32(current) != rate) goto done;
    }
    if ((src[5] >> 2) & 3) {
        size = 1; valid = 0;
        if (!Ask(d, w, w->Path.Source, 1, 1, 2, &valid, &size) || size != 1 || valid != 1) goto done;
    }
    *path = w->Path;
    return UAC_OK;
done:
    RdcuUacClockRelease(d, &w->Path, rate);
    return w->Silent ? UAC_CLOCK_SILENT : status;
}
