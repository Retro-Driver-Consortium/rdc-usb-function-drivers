/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 *
 * rdcuauwg.c - the PortCls front end's glue (rdcuauwg.h; design record
 * 0043, section 12.6). A WDM 1.0 file: it imports only what Windows 98
 * first edition and Second Edition both export, through the WDM host.
 */

#include <wdm.h>
#include "rdcuauwg.h"
#include "rdcuclaw.h"

static void WgZero(void *p, ULONG n)
{
    UCHAR *b = (UCHAR *)p;

    while (n--) {
        *b++ = 0;
    }
}

/* ------------------------------------------------------------------ */
/* The gate                                                           */
/* ------------------------------------------------------------------ */

static BOOLEAN WgEnter(RDCUAU_WG *w)
{
    KIRQL irql;
    BOOLEAN in;

    KeAcquireSpinLock(&w->Lock, &irql);
    in = w->Open;
    if (in) {
        w->Users++;
    }
    KeReleaseSpinLock(&w->Lock, irql);
    return in;
}

static void WgLeave(RDCUAU_WG *w)
{
    KIRQL irql;

    KeAcquireSpinLock(&w->Lock, &irql);
    w->Users--;
    if (!w->Open && w->Users == 0) {
        (void)KeSetEvent(&w->Idle, IO_NO_INCREMENT, FALSE);
    }
    KeReleaseSpinLock(&w->Lock, irql);
}

/* ------------------------------------------------------------------ */
/* The engine's callbacks                                             */
/* ------------------------------------------------------------------ */

/* The direction's ring, counted while a callback uses it; NULL when none
   is published. */
static RDCUAU_WG_RING *WgTake(RDCUAU_WG_DIR *d)
{
    RDCUAU_WG_RING *r;
    KIRQL irql;

    KeAcquireSpinLock(&d->Lock, &irql);
    r = d->Ring;
    if (r != NULL) {
        d->Calls++;
    }
    KeReleaseSpinLock(&d->Lock, irql);
    return r;
}

static void WgGive(RDCUAU_WG_DIR *d)
{
    KIRQL irql;

    KeAcquireSpinLock(&d->Lock, &irql);
    d->Calls--;
    if (d->Calls == 0 && d->Ring == NULL) {
        (void)KeSetEvent(&d->Quiet, IO_NO_INCREMENT, FALSE);
    }
    KeReleaseSpinLock(&d->Lock, irql);
}

/* Playback: n bytes for the bus, from the ring (silence with none). */
static void WgFill(PVOID context, UCHAR *bytes, ULONG n)
{
    RDCUAU_WG_DIR *d = (RDCUAU_WG_DIR *)context;
    RDCUAU_WG_RING *r = WgTake(d);
    KIRQL irql;
    ULONG i;
    unsigned long gain[UAC_VOL_CHANNELS];

    if (r == NULL) {
        for (i = 0; i < n; i++) {
            bytes[i] = 0;
        }
        return;
    }
    KeAcquireSpinLock(&r->Lock, &irql);
    if (d->Inst != NULL) {
        RdcuAuClGains(d->Inst, gain);
    } else {
        for (i = 0; i < UAC_VOL_CHANNELS; i++)
            gain[i] = UAC_VOL_UNITY;
    }
    RdcuAuFeFillGain(&r->Ring, r->Buffer, &d->Wire, bytes, n, gain);
    KeReleaseSpinLock(&r->Lock, irql);
    WgGive(d);
}

#ifdef RDCUAU_START_TRACE
/* The x86 start probe's capture lines (record 0063, finding F9): the
   transfers back, their packets and the bus frames a transfer took, beside
   PortCls's position reads, copies, buffer size and notification spacing;
   st the engine's counts, NULL between two. No lock held. */
static void WgTraceLines(const RDCUAU_WG_TRACE *t, ULONG used, ULONG capacity, const RDCUAU_ES_STATS *st)
{
    ULONG ms = t->Start != 0 ? (ULONG)((KeQueryInterruptTime() - t->Start) / 10000) : 0;

    RdcuClStartTrace("capture xfers failed ms used", t->Xfers, t->Failed, ms, used);
    RdcuClStartTrace("capture packets minlen maxlen", t->Packets, t->MinLen, t->MaxLen, 0);
    RdcuClStartTrace("capture ring bytes high low", (ULONG)(t->Bytes >> 32), (ULONG)t->Bytes, 0, 0);
    RdcuClStartTrace("capture per xfer min max notifies cap", t->XferMin, t->XferMax, t->Notifies, capacity);
    RdcuClStartTrace("capture position calls max last lap reads", t->PosCalls, t->PosMax,
                     t->PosLast, t->PosLapReads);
    RdcuClStartTrace("capture position advance high low", (ULONG)(t->PosAdvance >> 32),
                     (ULONG)t->PosAdvance, 0, 0);
    RdcuClStartTrace("capture copies refused end", t->Copies, t->Refused, t->CopyEnd, 0);
    RdcuClStartTrace("capture copy requested high low copied high low",
                     (ULONG)(t->CopyRequested >> 32), (ULONG)t->CopyRequested,
                     (ULONG)(t->CopyBytes >> 32), (ULONG)t->CopyBytes);
    RdcuClStartTrace("capture size calls asked freq bytes", t->SizeCalls, t->SizeAsked, t->FreqMs, t->FreqBytes);
    if (st != NULL) {
        RdcuClStartTrace("capture engine xfers bytes errors packets", st->DataXfers, st->Bytes,
                         st->PacketErrors, st->Packets);
        RdcuClStartTrace("capture engine span frame step delivered", st->SpanUs, st->LastFrame,
                         st->FrameStep, st->Delivered);
    }
}

/* A capture stream halted: its lines, the engine's counts read just before
   its stop. Context: the caller's; no lock held. */
static void WgTraceHalt(RDCUAU_WG_DIR *d, const RDCUAU_ES_STATS *st, RDCUCL_STATUS counted)
{
    RDCUAU_WG_RING *r = WgTake(d);
    RDCUAU_WG_TRACE t;
    ULONG used, capacity;
    KIRQL irql;

    if (r == NULL) {
        return;
    }
    KeAcquireSpinLock(&r->Lock, &irql);
    t = r->Trace;
    used = r->Ring.Used;
    capacity = r->Ring.Capacity;
    KeReleaseSpinLock(&r->Lock, irql);
    RdcuClStartTrace("capture halt counted", (ULONG)counted, 0, 0, 0);
    WgTraceLines(&t, used, capacity, st);
    WgGive(d);
}

/* A capture transfer back: counted, and the lines every 250. Context:
   work; no lock held. */
static void WgTraceXfer(RDCUAU_WG_DIR *d, ULONG errors)
{
    RDCUAU_WG_RING *r = WgTake(d);
    RDCUAU_WG_TRACE t;
    ULONG per, used = 0, capacity = 0;
    BOOLEAN emit = FALSE;
    KIRQL irql;

    if (r == NULL) {
        return;
    }
    KeAcquireSpinLock(&r->Lock, &irql);
    if (r->Trace.Start == 0) {
        r->Trace.Start = KeQueryInterruptTime();
    }
    r->Trace.Xfers++;
    r->Trace.Failed += errors;
    per = r->Trace.Packets - r->Trace.PacketsAt;
    r->Trace.PacketsAt = r->Trace.Packets;
    if (r->Trace.Xfers == 1 || per < r->Trace.XferMin) {
        r->Trace.XferMin = per;
    }
    if (per > r->Trace.XferMax) {
        r->Trace.XferMax = per;
    }
    if (r->Trace.Xfers >= r->Trace.Next) {
        r->Trace.Next = r->Trace.Xfers + 250;
        t = r->Trace;
        used = r->Ring.Used;
        capacity = r->Ring.Capacity;
        emit = TRUE;
    }
    KeReleaseSpinLock(&r->Lock, irql);
    if (emit) {
        WgTraceLines(&t, used, capacity, NULL);
    }
    WgGive(d);
}
#endif

/* Capture: whole frames from the bus into the ring. */
static void WgData(PVOID context, const UCHAR *bytes, ULONG n)
{
    RDCUAU_WG_DIR *d = (RDCUAU_WG_DIR *)context;
    RDCUAU_WG_RING *r = WgTake(d);
    KIRQL irql;
    int notify;
    ULONG *count = NULL;
#ifdef RDCUAU_START_TRACE
    ULONG written;
    count = &written;
#endif

    if (r == NULL) {
        return;
    }
    KeAcquireSpinLock(&r->Lock, &irql);
    notify = RdcuAuFeData(&r->Ring, r->Buffer, &d->Wire, bytes, n, count);
#ifdef RDCUAU_START_TRACE
    if (written != 0) {
        if (r->Trace.Packets == 0 || written < r->Trace.MinLen) {
            r->Trace.MinLen = written;
        }
        if (written > r->Trace.MaxLen) {
            r->Trace.MaxLen = written;
        }
        r->Trace.Packets++;
        r->Trace.Bytes += written;
    }
#endif
    KeReleaseSpinLock(&r->Lock, irql);
    if (notify && r->Notify != NULL) {
        r->Notify(r->NotifyContext);
    }
    WgGive(d);
}

/* A transfer back: playback's position moves on (capture's moved with its
   data, rdcuaues.h giving it 0 bytes here). */
static void WgProgress(PVOID context, ULONG bytes, ULONG errors)
{
    RDCUAU_WG_DIR *d = (RDCUAU_WG_DIR *)context;
    RDCUAU_WG_RING *r;
    KIRQL irql;
    int notify;

    if (d->Formats.Capture) {
#ifdef RDCUAU_START_TRACE
        WgTraceXfer(d, errors);
#endif
        return;
    }
    r = WgTake(d);
    if (r == NULL) {
        return;
    }
    KeAcquireSpinLock(&r->Lock, &irql);
    notify = RdcuAuFeProgress(&r->Ring, &d->Wire, bytes, errors);
    KeReleaseSpinLock(&r->Lock, irql);
    if (notify && r->Notify != NULL) {
        r->Notify(r->NotifyContext);
    }
    WgGive(d);
}

/* The core ended the stream by itself (a suspend, a reset, the device
   gone, feedback lost): marked; its next RUN starts it again. */
static void WgEnded(PVOID context, RDCUCL_STATUS why)
{
    RDCUAU_WG_DIR *d = (RDCUAU_WG_DIR *)context;
    RDCUAU_WG_RING *r = WgTake(d);
    KIRQL irql;

    KeAcquireSpinLock(&d->Lock, &irql);
    d->Why = why;
    d->Ended = TRUE;
    KeReleaseSpinLock(&d->Lock, irql);
    if (r != NULL) {
        WgGive(d);
    }
}

/* The direction's lock guards the stream state shared by the end
   callback, RUN and halt. */
static BOOLEAN WgRunning(RDCUAU_WG_DIR *d, BOOLEAN *ended, ULONG *stream)
{
    KIRQL irql;
    BOOLEAN running;

    KeAcquireSpinLock(&d->Lock, &irql);
    running = d->Running;
    if (ended != NULL) {
        *ended = d->Ended;
    }
    if (stream != NULL) {
        *stream = d->Stream;
    }
    KeReleaseSpinLock(&d->Lock, irql);
    return running;
}

static void WgSetRunning(RDCUAU_WG_DIR *d, BOOLEAN running, ULONG stream)
{
    KIRQL irql;

    KeAcquireSpinLock(&d->Lock, &irql);
    d->Running = running;
    if (running) {
        /* the end mark was cleared before the start; an end the core told
           since, on the executor before this publication, is kept */
        d->Stream = stream;
    }
    KeReleaseSpinLock(&d->Lock, irql);
}

/* ------------------------------------------------------------------ */
/* Start and stop                                                     */
/* ------------------------------------------------------------------ */

static NTSTATUS WgStatus(RDCUCL_STATUS s)
{
    switch (s) {
    case RDCUCL_OK:
        return STATUS_SUCCESS;
    case RDCUCL_E_NOMEM:
        return STATUS_INSUFFICIENT_RESOURCES;
    case RDCUCL_E_GONE:
        return STATUS_DEVICE_NOT_CONNECTED;
    case RDCUCL_E_PARAM:
    case RDCUCL_E_NOT_SUPPLIED:
        /* no audio function the table takes */
        return STATUS_NO_SUCH_DEVICE;
    default:
        return STATUS_UNSUCCESSFUL;
    }
}

/* On the executor: the function read, each direction's formats learned. */
static void WgLearn(RDCUCL_INST *inst, PVOID context)
{
    RDCUAU_WG *w = (RDCUAU_WG *)context;
    ULONG rates[RDCUAU_FE_RATES], count, k, term, terminal[2], channels[2], f, i;
    RDCUCL_INST *audio = RdcuAuFnAudio(inst);

    w->MidiCount = RdcuAuFnMidiCount(inst);
    if (w->MidiCount != 0) {
        w->Midi = (RDCUMD_WG *)RdcuClMemAlloc(w->MidiCount * sizeof(*w->Midi));
        if (w->Midi == NULL)
            return;
        for (i = 0; i < w->MidiCount; i++)
            RdcuMdWgShare(&w->Midi[i], w->Host, RdcuAuFnMidi(inst, i));
    }
    if (audio == NULL)
        return;
    RdcuAuClGetInfo(audio, &w->Info);
#ifdef RDCUAU_START_TRACE
    if (w->Info.Desc != NULL) {
        const UAC_DESC *desc = w->Info.Desc;
        RdcuClStartTrace("descriptor version alts skipped faults", desc->Version,
                         desc->AltCount, desc->Skipped, desc->Faults);
        for (i = 0; i < desc->AltCount; i++) {
            const UAC_ALT *alt = &desc->Alt[i];
            if (alt->DataEndpoint == 0)
                continue;
            RdcuClStartTrace("alt if/set ep/fb term/tag ch/bits",
                             (alt->Interface << 8) | alt->Alternate,
                             (alt->DataEndpoint << 8) | alt->FeedbackEndpoint,
                             (alt->Terminal << 8) | alt->FormatTag,
                             (alt->Channels << 8) | alt->Bits);
        }
    }
#endif
    for (k = 0; k < 2; k++) {
        count = 0;
        term = RdcuAuFeTerminal(w->Info.Desc, k, w->Info.HighSpeed);
        if (term != 0) {
            RDCUCL_STATUS rateStatus = RdcuAuClRates(audio, term, rates, RDCUAU_FE_RATES, &count);
#ifdef RDCUAU_START_TRACE
            if (w->Info.Desc->Version == 2) {
                UAC_BYTE source = 0;
                if (RdcuUacClock(w->Info.Desc, (UAC_BYTE)term, NULL, &source) != UAC_OK)
                    source = 0; /* no source resolved without reading a selector */
                RdcuClStartTrace("UAC2 direct clock direction terminal source", k, term, source, 0);
            }
            RdcuClStartTrace("rates direction terminal count status", k, term, count, rateStatus);
            if (rateStatus == RDCUCL_OK) {
                for (i = 0; i < count; i++)
                    RdcuClStartTrace("rate direction terminal hz", k, term, rates[i], 0);
            }
#endif
            if (rateStatus != RDCUCL_OK)
                count = 0;
        }
        RdcuAuFeLearn(w->Info.Desc, k, w->Info.HighSpeed, rates, count, &w->Dir[k].Formats);
        w->Dir[k].Inst = audio;
        terminal[k] = w->Dir[k].Formats.Count ? term : 0;
        channels[k] = 0;
        for (f = 0; f < w->Dir[k].Formats.Count; f++)
            if (w->Dir[k].Formats.Format[f].Channels > channels[k])
                channels[k] = w->Dir[k].Formats.Format[f].Channels;
    }
    w->MixerStatus = RdcuAuClMixerPrepare(audio, terminal, channels, &w->Mixer);
}

NTSTATUS RdcuAuWgStart(RDCUAU_WG *w, PDEVICE_OBJECT lower, const ULONG *values, BOOLEAN vmm)
{
    RDCUCL_HOST *host = NULL;
    RDCUCL_STATUS s;
    ULONG k;

    w->Host = NULL;
    w->Inst = NULL;
    WgZero(&w->Mixer, sizeof(w->Mixer));
    w->MixerStatus = RDCUCL_OK;
    w->Midi = NULL;
    w->MidiCount = 0;
    WgZero(&w->Info, sizeof(w->Info));
    w->Users = 0;
    w->Open = FALSE;
    w->Suspended = FALSE;
    w->Vmm = vmm;
    w->QueueMs = RdcuUacPlanQueueMs(values != NULL ? values[RDCUAU_CL_SET_QUEUE_MS] : UAC_QUEUE_NONE);
    KeInitializeSpinLock(&w->Lock);
    KeInitializeEvent(&w->Idle, NotificationEvent, FALSE);
    for (k = 0; k < 2; k++) {
        WgZero(&w->Dir[k].Formats, sizeof(w->Dir[k].Formats));
        KeInitializeSpinLock(&w->Dir[k].Lock);
        KeInitializeEvent(&w->Dir[k].Quiet, NotificationEvent, TRUE);
        w->Dir[k].Inst = NULL;
        w->Dir[k].Ring = NULL;
        w->Dir[k].Calls = 0;
        w->Dir[k].Running = FALSE;
        w->Dir[k].Ended = FALSE;
        w->Dir[k].Why = RDCUCL_OK;
        w->Dir[k].Stream = 0;
    }
    s = RdcuClWhCreate(&RdcuAuFnClass, values, &host);
    RdcuClStartTrace("host create status", s, 0, 0, 0);
    if (s != RDCUCL_OK) {
        return WgStatus(s);
    }
    s = RdcuClWhStart(host, lower, NULL, RDCUCL_WH_IF_MATCH);
    RdcuClStartTrace("host start status", s, 0, 0, 0);
    if (s != RDCUCL_OK) {
        RdcuClWhDelete(host);
        return WgStatus(s);
    }
    w->Host = host;
    s = RdcuClWhCall(host, WgLearn, w);
    if (s == RDCUCL_OK) s = w->MixerStatus;
    RdcuClStartTrace("learn status render capture midi", s,
                     w->Dir[0].Formats.Count, w->Dir[1].Formats.Count, w->MidiCount);
    if (s != RDCUCL_OK || (w->MidiCount != 0 && w->Midi == NULL) ||
        (w->MidiCount == 0 && w->Dir[0].Formats.Count == 0 && w->Dir[1].Formats.Count == 0)) {
        NTSTATUS failure = s != RDCUCL_OK ? WgStatus(s) :
            w->MidiCount != 0 ? STATUS_INSUFFICIENT_RESOURCES : STATUS_NO_SUCH_DEVICE;
        RdcuAuWgStop(w);
        RdcuClMemFree(w->Midi);
        w->Midi = NULL;
        return failure;
    }
    w->Host = host;
    w->Inst = RdcuClWhInst(host);
    w->Open = TRUE;
    return STATUS_SUCCESS;
}

void RdcuAuWgStop(RDCUAU_WG *w)
{
    KIRQL irql;
    BOOLEAN wait;
    ULONG i;

    if (w->Host == NULL) {
        return;
    }
    if (w->Vmm) RdcuClWhUseStallWaits(w->Host);
    KeAcquireSpinLock(&w->Lock, &irql);
    w->Open = FALSE;
    wait = (BOOLEAN)(w->Users != 0);
    if (wait) {
        KeClearEvent(&w->Idle);
    }
    KeReleaseSpinLock(&w->Lock, irql);
    if (wait) {
        RdcuClAwWaitSignal(&w->Idle);
    }
    /* Shared MIDI gates drain and unbind before the outer Detach. */
    if (w->Midi != NULL) {
        for (i = 0; i < w->MidiCount; i++)
            RdcuMdWgStop(&w->Midi[i]);
    }
    /* the table's Detach stops every engine; no callback runs after */
    RdcuClWhStop(w->Host);
    RdcuClWhDelete(w->Host);
    w->Host = NULL;
    w->Inst = NULL;
    WgSetRunning(&w->Dir[0], FALSE, 0);
    WgSetRunning(&w->Dir[1], FALSE, 0);
}

void RdcuAuWgRelease(RDCUAU_WG *w)
{
    RdcuAuWgStop(w);
    RdcuClMemFree(w->Midi);
    w->Midi = NULL;
}

BOOLEAN RdcuAuWgMidiRemoval(const RDCUAU_WG *w)
{
    return (BOOLEAN)(w->MidiCount != 0);
}

const RDCUAU_FE_DIR *RdcuAuWgFormats(const RDCUAU_WG *w, BOOLEAN capture)
{
    return &w->Dir[capture ? 1 : 0].Formats;
}

ULONG RdcuAuWgQueueMs(const RDCUAU_WG *w)
{
    return w->QueueMs;
}

/* ------------------------------------------------------------------ */
/* Streams                                                            */
/* ------------------------------------------------------------------ */

void RdcuAuWgPublish(RDCUAU_WG *w, BOOLEAN capture, RDCUAU_WG_RING *ring)
{
    RDCUAU_WG_DIR *d = &w->Dir[capture ? 1 : 0];
    KIRQL irql;
    BOOLEAN wait;

    KeAcquireSpinLock(&d->Lock, &irql);
    d->Ring = ring;
    wait = (BOOLEAN)(ring == NULL && d->Calls != 0);
    if (wait) {
        KeClearEvent(&d->Quiet);
    }
    KeReleaseSpinLock(&d->Lock, irql);
    if (wait) {
        RdcuClAwWaitSignal(&d->Quiet);
    }
}

typedef struct WgRun {
    RDCUAU_CL_START Start;
    RDCUAU_FE_WIRE  Wire;
    ULONG           Stream;
    RDCUCL_STATUS   Result;
} WG_RUN;

/* On the executor, between two work entries (rdcuaucl.h). */
static void WgStart(RDCUCL_INST *inst, PVOID context)
{
    WG_RUN *a = (WG_RUN *)context;

    RDCUCL_INST *audio = RdcuAuFnAudio(inst);
#ifdef RDCUAU_START_TRACE
    if (audio != NULL && a->Start.Capture) {
        RDCUAU_WG_DIR *d = (RDCUAU_WG_DIR *)a->Start.Context;
        RDCUAU_WG_RING *r = WgTake(d);
        if (r != NULL) {
            KIRQL irql;
            ULONG interval;

            KeAcquireSpinLock(&r->Lock, &irql);
            /* PortCls can set the notification interval before RUN. */
            interval = r->Trace.FreqMs;
            WgZero(&r->Trace, sizeof(r->Trace));
            r->Trace.FreqMs = interval;
            r->Trace.FreqBytes = r->Ring.NotifyBytes;
            KeReleaseSpinLock(&r->Lock, irql);
            WgGive(d);
        }
    }
#endif

    if (audio != NULL) {
        RDCUAU_WG_DIR *d = (RDCUAU_WG_DIR *)a->Start.Context;
        RDCUAU_FE_WIRE oldWire;
        RDCUCL_STATUS oldWhy;
        BOOLEAN oldEnded;
        KIRQL irql;

        /* Keep the old callback state until this turn is admitted. */
        KeAcquireSpinLock(&d->Lock, &irql);
        oldWire = d->Wire;
        oldEnded = d->Ended;
        oldWhy = d->Why;
        d->Wire = a->Wire;
        d->Ended = FALSE;
        d->Why = RDCUCL_OK;
        KeReleaseSpinLock(&d->Lock, irql);
        a->Result = RdcuAuClStart(audio, &a->Start, &a->Stream);
        if (a->Result != RDCUCL_OK) {
            KeAcquireSpinLock(&d->Lock, &irql);
            d->Wire = oldWire;
            d->Ended = oldEnded;
            d->Why = oldWhy;
            KeReleaseSpinLock(&d->Lock, irql);
        }
    } else {
        a->Result = RDCUCL_E_NOT_SUPPLIED;
    }
}

typedef struct WgStop {
    ULONG           Stream;
    RDCUCL_STATUS   Result;
#ifdef RDCUAU_START_TRACE
    RDCUCL_STATUS   Counted;    /* RdcuAuClGetStats's answer; Stats read before the stop */
    RDCUAU_ES_STATS Stats;
#endif
} WG_STOP;

static void WgStopFn(RDCUCL_INST *inst, PVOID context)
{
    WG_STOP *a = (WG_STOP *)context;

    RDCUCL_INST *audio = RdcuAuFnAudio(inst);

#ifdef RDCUAU_START_TRACE
    a->Counted = audio != NULL ? RdcuAuClGetStats(audio, a->Stream, &a->Stats) : RDCUCL_E_NOT_SUPPLIED;
#endif
    a->Result = audio != NULL ? RdcuAuClStop(audio, a->Stream) : RDCUCL_E_NOT_SUPPLIED;
}

NTSTATUS RdcuAuWgRun(RDCUAU_WG *w, BOOLEAN capture, const RDCUAU_FE_PCM *pcm)
{
    RDCUAU_WG_DIR *d = &w->Dir[capture ? 1 : 0];
    RDCUAU_WG_RING *r;
    RDCUAU_FE_START fs;
    RDCUAU_FE_WIRE wire;
    WG_RUN a;
    WG_STOP b;
    RDCUCL_STATUS s;
    KIRQL irql;
    long index;
    BOOLEAN running, ended;
    ULONG stream;

    index = RdcuAuFeLookup(&d->Formats, pcm);
    if (index < 0 || !RdcuAuFeStartOf(&d->Formats, index, pcm, &fs, &wire)) {
        return STATUS_NOT_SUPPORTED;
    }
    KeAcquireSpinLock(&d->Lock, &irql);
    r = d->Ring;
    KeReleaseSpinLock(&d->Lock, irql);
    if (r == NULL) {
        return STATUS_INVALID_DEVICE_REQUEST;
    }
    /* inside the gate from the first look at the stream's state to the
       publication of the answer, so a stop cannot come between */
    if (!WgEnter(w)) {
        return STATUS_DEVICE_NOT_READY;
    }
    running = WgRunning(d, &ended, &stream);
    if (running && !ended) {
        WgLeave(w);
        return STATUS_SUCCESS;
    }
    if (running) {
        /* The old stream still needs a stop before this start. */
        b.Stream = stream;
        b.Result = RDCUCL_E_CANCELLED;
        s = RdcuClWhCall(w->Host, WgStopFn, &b);
        if (s == RDCUCL_E_BUSY) {
            WgLeave(w);
            return STATUS_DEVICE_BUSY;
        }
        WgSetRunning(d, FALSE, 0);
    }
    WgZero(&a, sizeof(a));
    a.Start.Capture = fs.Capture;
    a.Start.Terminal = fs.Terminal;
    a.Start.Channels = fs.Channels;
    a.Start.Subslot = fs.Subslot;
    a.Start.Bits = fs.Bits;
    a.Start.ChannelConfig = fs.ChannelConfig;
    a.Start.Rate = fs.Rate;
    a.Start.Fill = WgFill;
    a.Start.Data = WgData;
    a.Start.Progress = WgProgress;
    a.Start.Ended = WgEnded;
    a.Start.Context = d;
    KeAcquireSpinLock(&r->Lock, &irql);
    a.Start.RingBytes = RdcuAuFeRingBound(&r->Ring, &wire);
    KeReleaseSpinLock(&r->Lock, irql);
    a.Result = RDCUCL_E_CANCELLED;
    a.Wire = wire;
    s = RdcuClWhCall(w->Host, WgStart, &a);
    if (s == RDCUCL_OK) {
        s = a.Result;
    }
    RdcuClStartTrace("stream start direction terminal hz status", fs.Capture, fs.Terminal, fs.Rate, s);
    if (s == RDCUCL_OK) {
        WgSetRunning(d, TRUE, a.Stream);
    }
    WgLeave(w);
    switch (s) {
    case RDCUCL_OK:
        return STATUS_SUCCESS;
    case RDCUCL_E_PARAM:
        return STATUS_NOT_SUPPORTED;
    case RDCUCL_E_BUSY:
        return STATUS_DEVICE_BUSY;
    case RDCUCL_E_NOMEM:
        return STATUS_INSUFFICIENT_RESOURCES;
    default:
        return STATUS_DEVICE_NOT_READY;
    }
}

void RdcuAuWgHalt(RDCUAU_WG *w, BOOLEAN capture)
{
    RDCUAU_WG_DIR *d = &w->Dir[capture ? 1 : 0];
    WG_STOP b;
    RDCUCL_STATUS s;
    KIRQL irql;
    ULONG stream;

    WgZero(&b, sizeof(b));
#ifdef RDCUAU_START_TRACE
    b.Counted = RDCUCL_E_CANCELLED;
#endif
    if (WgEnter(w)) {
        if (WgRunning(d, NULL, &stream)) {
            b.Stream = stream;
            b.Result = RDCUCL_E_CANCELLED;
            s = RdcuClWhCall(w->Host, WgStopFn, &b);
            if (s == RDCUCL_E_BUSY) {
                s = RdcuClWhPost(w->Host, WgStopFn, &b, sizeof(b));
                if (s == RDCUCL_E_NOMEM) {
                    /* RUN must stop this stream before starting another. */
                    KeAcquireSpinLock(&d->Lock, &irql);
                    d->Ended = TRUE;
                    KeReleaseSpinLock(&d->Lock, irql);
                    (void)RdcuClLogLine("rdcuauwg: no memory to post stream stop");
                }
            }
            if (s == RDCUCL_OK || s == RDCUCL_E_CANCELLED) {
                WgSetRunning(d, FALSE, 0);
            }
        }
        WgLeave(w);
    }
#ifdef RDCUAU_START_TRACE
    if (capture && b.Counted != RDCUCL_E_CANCELLED) {
        WgTraceHalt(d, b.Counted == RDCUCL_OK ? &b.Stats : NULL, b.Counted);
    }
#endif
    /* at a closed gate the stop has stopped every stream (RdcuAuWgStop) */
}

void RdcuAuWgPower(RDCUAU_WG *w, BOOLEAN on)
{
    KIRQL irql;
    BOOLEAN suspended;
    RDCUCL_STATUS s;

    if (!WgEnter(w)) {
        return;
    }
    KeAcquireSpinLock(&w->Lock, &irql);
    suspended = w->Suspended;
    KeReleaseSpinLock(&w->Lock, irql);
    if (on == suspended) {
        s = on ? RdcuClWhResume(w->Host, RDCUCL_RESUME_SAME) :
            RdcuClWhSuspend(w->Host, NULL);
        if (s == RDCUCL_E_BUSY) {
            s = on ? RdcuClWhPostResume(w->Host, RDCUCL_RESUME_SAME) :
                RdcuClWhPostSuspend(w->Host);
            if (s == RDCUCL_E_NOMEM) {
                (void)RdcuClLogLine("rdcuauwg: no memory to post power change");
            }
        } else if (on) {
            /* A synchronous Resume answer clears the power mark. */
            s = RDCUCL_OK;
        }
        if (s == RDCUCL_OK) {
            KeAcquireSpinLock(&w->Lock, &irql);
            w->Suspended = (BOOLEAN)!on;
            KeReleaseSpinLock(&w->Lock, irql);
        }
    }
    WgLeave(w);
}

typedef struct WgMixerCall {
    ULONG Capture, Control, Set;
    LONG Channel, Value;
    UAC_VOL_RANGE Range;
    RDCUCL_STATUS Status;
} WG_MIXER_CALL;
static void WgMixerFn(RDCUCL_INST *inst, PVOID context)
{
    WG_MIXER_CALL *c = (WG_MIXER_CALL *)context;
    RDCUCL_INST *audio = RdcuAuFnAudio(inst);

    c->Status = audio != NULL ? RdcuAuClMixer(audio, c->Capture, c->Control, c->Channel, c->Set, &c->Value, &c->Range) : RDCUCL_E_NOT_SUPPLIED;
}
NTSTATUS RdcuAuWgMixer(RDCUAU_WG *w, ULONG capture, ULONG control, LONG channel,
                       ULONG set, LONG *value, UAC_VOL_RANGE *range)
{
    WG_MIXER_CALL c;
    RDCUCL_STATUS st;
    if (value == NULL) return STATUS_INVALID_PARAMETER;
    if (!WgEnter(w)) return STATUS_DEVICE_NOT_READY;
    WgZero(&c, sizeof(c));
    c.Capture = capture; c.Control = control; c.Channel = channel; c.Set = set; c.Value = *value;
    c.Status = RDCUCL_E_REFUSED;
    st = RdcuClWhCall(w->Host, WgMixerFn, &c);
    if (st == RDCUCL_OK) st = c.Status;
    if (st == RDCUCL_OK) {
        *value = c.Value;
        if (range != NULL) *range = c.Range;
    }
    WgLeave(w);
    return st == RDCUCL_OK ? STATUS_SUCCESS : st == RDCUCL_E_PARAM ?
           STATUS_INVALID_PARAMETER : st == RDCUCL_E_NOT_SUPPLIED ?
           STATUS_INVALID_DEVICE_REQUEST : st == RDCUCL_E_BUSY ?
           STATUS_DEVICE_BUSY : STATUS_DEVICE_NOT_READY;
}
