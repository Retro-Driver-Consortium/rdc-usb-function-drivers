/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Copyright (C) 2026 Yeo Kheng Meng
 *
 * rdcuaues.c - the audio core's stream engine (rdcuaues.h; design record
 * 0043; roadmap task 7.10, step 1). DRAFT, as the contract is.
 *
 * Written over the contract's lower edge by the rules of usb-wdm-free's
 * uacusb.c (its Completed, Resync, Worker, SubmitSlot and UacUsbStart),
 * the WDM stream it stands in the place of, with every decision taken by
 * the arrived modules: the queue and the recovery by rdcuaupl.h, the
 * cadence and the feedback values by rdcuaura.h, the feedback's loss and
 * its format by rdcuaufb.h, the alternate by rdcuaupc.h. Record 0043,
 * section 4, lists what differs from uacusb.c and why; section 5 adds
 * WINUSB 1.4-pre's growing queue.
 *
 *   Deferred (RdcuAuEsDone): marks a transfer back, wakes Work.
 *   Work (RdcuAuEsWork): retires, fills, submits, resyncs, reads the
 *   bus frame, ends the stream when a rule says so.
 */

#include "rdcuaues.h"
#include "rdcuauwa.h"

#ifndef NULL
#define NULL 0
#endif

#define ES_NONE     0xFFFFFFFFUL

/* ------------------------------------------------------------------ */
/* Small helpers                                                      */
/* ------------------------------------------------------------------ */

/* Context: any. Never waits. */
static void EsZero(PVOID p, ULONG n)
{
    UCHAR *b = (UCHAR *)p;

    while (n-- != 0)
        *b++ = 0;
}

/* The 100 ns tick rdcuauwa.h's deadlines read, carried on from the 32-bit
   millisecond clock so that its wrap is not a jump.
   Context: work; lock not held. Never waits. */
static UAC_WATCH_TICK EsTick(RDCUAU_ES *es)
{
    ULONG ms = RdcuClClockMs();

    es->Tick += (UAC_WATCH_TICK)(ULONG)(ms - es->LastMs) * 10000;
    es->LastMs = ms;
    return es->Tick;
}

/* An endpoint descriptor's payload a packet (wMaxPacketSize, USB 2.0
   9.6.6). Context: any. */
static ULONG EsCapacity(const UCHAR *ep)
{
    return RdcuUacPlanCapacity((unsigned int)(ep[4] | (ep[5] << 8)));
}

/* Audio 1.0 forms (record 0043, section 14). Context: any.
   No request or allocation: the start check uses the same validation. */
static int EsForms(const RDCUAU_ES_CFG *cfg, BOOLEAN *ff, BOOLEAN *mi, BOOLEAN *mo)
{
    ULONG sync = (cfg->DataEp[3] >> 2) & 3;
    UAC_CONV_CADENCE cadence;

    *ff = (BOOLEAN)(cfg->Version == 1 && cfg->Capture && sync == 2 &&
                    cfg->FbEp != NULL && !(cfg->FbEp[2] & 0x80) &&
                    EsCapacity(cfg->FbEp) >= (cfg->HighSpeed ? 4UL : 3UL));
    *mi = (BOOLEAN)(cfg->Version == 1 && cfg->Capture && (cfg->EpControls & UAC_CONV_MPO));
    *mo = (BOOLEAN)(cfg->Version == 1 && !cfg->Capture && (cfg->EpControls & UAC_CONV_MPO));
    if (cfg->Capture && cfg->FbEp != NULL && !*ff)
        return 0;
    if (*ff && RdcuUacConvFf(cfg->Rate, (int)cfg->HighSpeed) == 0)
        return 0;
    if (*mi && ((sync != 2 && sync != 3) ||
        (cfg->FormatTag != UAC_TAG_PCM && cfg->FormatTag != UAC_TAG_FLOAT) ||
        !RdcuUacConvCadence(&cadence, cfg->Rate, (int)cfg->HighSpeed, cfg->DataEp[6],
                            *ff ? RdcuUacConvFf(cfg->Rate, (int)cfg->HighSpeed) : 0)))
        return 0;
    return 1;
}

/* The stream ends: no transfer submitted from now; the first failure is
   kept. Context: work; lock not held. Never waits. */
static void EsFail(RDCUAU_ES *es, RDCUCL_STATUS why)
{
    RDCUCL_TOKEN tok = RdcuClLock(es->Cfg.Host);

    if (!es->Stop) {
        es->Stop = TRUE;
        es->Stats.Why = why != RDCUCL_OK ? why : RDCUCL_E_IO;
        if (es->State == RDCUAU_ES_S_RUN)
            es->State = RDCUAU_ES_S_ENDING;
    }
    RdcuClUnlock(es->Cfg.Host, tok);
}

/* Context: any; lock held or not. */
static BOOLEAN EsStopped(RDCUAU_ES *es)
{
    RDCUCL_TOKEN tok = RdcuClLock(es->Cfg.Host);
    BOOLEAN stop = es->Stop;

    RdcuClUnlock(es->Cfg.Host, tok);
    return stop;
}

/* Context: work; lock not held. */
static UCHAR EsPhase(RDCUAU_ES *es, RDCUAU_ES_SLOT *s)
{
    RDCUCL_TOKEN tok = RdcuClLock(es->Cfg.Host);
    UCHAR ph = s->Phase;

    RdcuClUnlock(es->Cfg.Host, tok);
    return ph;
}

/* ------------------------------------------------------------------ */
/* The completion                                                     */
/* ------------------------------------------------------------------ */

void RdcuAuEsDone(RDCUCL_XFER *xfer)
{
    RDCUAU_ES_SLOT *s = (RDCUAU_ES_SLOT *)xfer->Context;
    RDCUAU_ES *es = s->Es;
    RDCUCL_TOKEN tok = RdcuClLock(es->Cfg.Host);

    s->Phase = RDCUAU_ES_P_BACK;
    s->Stamp = ++es->Stamp;
    RdcuClUnlock(es->Cfg.Host, tok);
    RdcuClWakeWork(es->Cfg.Host);
}

/* ------------------------------------------------------------------ */
/* A submission                                                       */
/* ------------------------------------------------------------------ */

/* Fills a slot and submits it: ASAP (asap), else at start. frame_valid,
   frame: the bus frame read before an ASAP data submission (rdcuaupl.h,
   RdcuUacPlanDataGate). RDCUCL_E_CANCELLED: the stop came first, nothing
   submitted; another failure: the submit's.
   Context: work; lock not held. Never waits. */
static RDCUCL_STATUS EsSubmit(RDCUAU_ES *es, RDCUAU_ES_SLOT *s, BOOLEAN asap,
                              ULONG start, BOOLEAN frame_valid, ULONG frame)
{
    RDCUCL_XFER *x = &s->X;
    RDCUCL_TOKEN tok;
    RDCUCL_STATUS st;
    ULONG i, j, n, size = 0;

    s->AudioBytes = 0;

    for (i = 0; i < s->Packets; i++) {
        if (s->Feedback)
            n = es->FbStride;
        else if (es->Cfg.Capture)
            n = es->Capacity;
        else
            n = RdcuUacRateNextBytes(&es->Rate);
        /* the cadence never gives more than the capacity (rdcuaura.h) */
        if (n > (s->Feedback ? es->FbStride : es->Capacity) || n > s->BufBytes - size)
            return RDCUCL_E_PARAM;
        s->Audio[i] = n;
        if (!s->Feedback && !es->Cfg.Capture) {
            s->AudioBytes += n;
            if (es->MpoOut && n != 0)
                n = es->Capacity;
        }
        if (n > s->BufBytes - size)
            return RDCUCL_E_PARAM;
        s->Pk[i].Offset = size;
        s->Pk[i].Length = n;
        s->Pk[i].Actual = 0;
        s->Pk[i].Status = RDCUCL_OK;
        size += n;
    }
    EsZero(x, sizeof(*x));
    x->Pipe = s->Feedback ? es->FbPipe : es->DataPipe;
    x->Buffer = s->Buf;
    x->Length = size;
    x->Flags = asap ? RDCUCL_XF_ISO_ASAP : 0;
    x->Packets = s->Pk;
    x->PacketCount = s->Packets;
    /* draft 0.3: the layer below gives back where it placed an ASAP one */
    x->StartFrame = asap ? RDCUCL_FRAME_UNKNOWN : start;
    x->Complete = RdcuAuEsDone;
    x->Context = s;
    if (s->Feedback && es->Feedforward) {
        for (i = 0; i < s->Packets; i++)
            for (j = 0; j < es->FbStride; j++)
                s->Buf[s->Pk[i].Offset + j] = (UCHAR)(es->FfValue >> (8 * j));
    } else if (!s->Feedback && !es->Cfg.Capture) {
        if (es->MpoOut) {
            EsZero(s->Buf, size);
            for (i = 0; i < s->Packets; i++)
                if (s->Audio[i] != 0)
                    es->Cfg.Fill(es->Cfg.Context, s->Buf + s->Pk[i].Offset, s->Audio[i]);
        } else {
            es->Cfg.Fill(es->Cfg.Context, s->Buf, size);
        }
    }
    s->SubmitFrameValid = (UCHAR)(!s->Feedback && asap && frame_valid);
    s->SubmitFrame = frame;
    s->CancelAsked = 0;
    /* published as the layer below's only here, a stop read last */
    tok = RdcuClLock(es->Cfg.Host);
    if (es->Stop) {
        RdcuClUnlock(es->Cfg.Host, tok);
        return RDCUCL_E_CANCELLED;
    }
    s->Phase = RDCUAU_ES_P_OUT;
    if (!s->Feedback)
        s->Seq = es->NextSeq++;
    RdcuClUnlock(es->Cfg.Host, tok);
    st = RdcuClXferSubmit(x);
    if (st != RDCUCL_OK) {
        /* refused: the transfer is the core's at once, its number unused */
        tok = RdcuClLock(es->Cfg.Host);
        s->Phase = RDCUAU_ES_P_IDLE;
        if (!s->Feedback)
            es->NextSeq--;
        RdcuClUnlock(es->Cfg.Host, tok);
    }
    return st;
}

/* ------------------------------------------------------------------ */
/* Retiring what came back                                            */
/* ------------------------------------------------------------------ */

/* Context: any. */
static ULONG EsFailedPackets(const RDCUAU_ES_SLOT *s)
{
    ULONG i, n = 0;

    for (i = 0; i < s->Packets; i++)
        if (s->Pk[i].Status != RDCUCL_OK)
            n++;
    return n;
}

/* One feedback transfer back (uacusb.c's Completed, feedback half).
   Context: work; lock not held. */
static void EsFeedbackBack(RDCUAU_ES *es, RDCUAU_ES_SLOT *s, BOOLEAN stop)
{
    RDCUCL_STATUS st = s->X.Status;
    BOOLEAN quiet = (BOOLEAN)(stop || st == RDCUCL_E_CANCELLED || st == RDCUCL_E_KEPT);
    BOOLEAN good = (BOOLEAN)(!stop && st == RDCUCL_OK);
    BOOLEAN valid = FALSE, lostwhole;
    unsigned int refused = UAC_FB_NONE;
    ULONG i;
    int r;

    /* Removal remains visible to the bridge after a quiet drain. */
    if (st == RDCUCL_E_GONE)
        es->Gone = TRUE;
    if (es->Feedforward) {
        es->Stats.FbXfers++;
        if (!stop && st != RDCUCL_E_CANCELLED && st != RDCUCL_E_KEPT && st != RDCUCL_E_GONE) {
            if (good && EsFailedPackets(s) < s->Packets) {
                es->FfRun = 0;
                es->FfDelivered = TRUE;
                es->Stats.FbGood++;
            } else {
                es->Stats.FbBad++;
                if (!es->FfDelivered && ++es->FfRun >= UAC_FB_RESTART_LIMIT)
                    EsFail(es, st == RDCUCL_OK ? RDCUCL_E_IO : st);
                if (st == RDCUCL_E_BAD_FRAME)
                    es->Rec.Resync = 1;
            }
        }
        s->Phase = RDCUAU_ES_P_IDLE;
        if (st == RDCUCL_E_KEPT) {
            s->Used = 0;
            es->Kept = TRUE;
            EsFail(es, st);
        } else if (!stop && (st == RDCUCL_E_CANCELLED || st == RDCUCL_E_GONE)) {
            EsFail(es, st);
        }
        return;
    }

    es->Stats.FbXfers++;
    /* 25: every packet failed, the transfer not run: a lost interval */
    lostwhole = (BOOLEAN)(!quiet && st != RDCUCL_OK && st != RDCUCL_E_BAD_FRAME &&
                          st != RDCUCL_E_GONE &&
                          RdcuUacPlanIsoLost(UAC_ISO_LOST_STATUS, s->Packets, EsFailedPackets(s)));
    if (!quiet) {
        /* 25.7: a refused start frame passed over a few times in a row */
        refused = RdcuUacPlanFbRefused(st == RDCUCL_E_BAD_FRAME ? UAC_ISO_BAD_START_STATUS : 0UL,
                                       es->FbRefusedRun);
        if (refused != UAC_FB_NONE)
            es->FbRefusedRun++;
        else if (good)
            es->FbRefusedRun = 0;
    }
    if (good) {
        for (i = 0; i < s->Packets; i++) {
            RDCUCL_ISO_PACKET *k = &s->Pk[i];

            if (k->Status != RDCUCL_OK) {
                es->Rate.BadFeedback++;
                continue;
            }
            r = RdcuUacDetectPacket(&es->Detect, &es->Rate, s->Buf, s->BufBytes,
                                    k->Offset, k->Actual, es->FbStride);
            if (r == UAC_FEEDBACK_VALUE || r == UAC_FEEDBACK_KEEPALIVE || r == UAC_FEEDBACK_EMPTY)
                valid = TRUE;
        }
    } else if (lostwhole) {
        es->Rate.BadFeedback += s->Packets;
    }
    es->Stats.FbGood = es->Rate.GoodFeedback;
    es->Stats.FbBad = es->Rate.BadFeedback;
    /* section 25: the deadline counts what came back unusable, in the
       order it came back; one older than the newest retired is passed */
    if (RdcuUacFeedbackAfter(s->Stamp, es->FbStamp)) {
        es->FbStamp = s->Stamp;
        if (valid)
            (void)RdcuUacLossValue(&es->Loss, EsTick(es), s->Stamp);
        else if (!quiet)
            RdcuUacLossBad(&es->Loss, s->Packets);
    }
    s->Phase = RDCUAU_ES_P_IDLE;
    if (st == RDCUCL_E_KEPT) {
        /* the slot stays the layer below's: never submitted or reused */
        s->Used = 0;
        es->Kept = TRUE;
        EsFail(es, st);
    } else if (lostwhole) {
        /* counted against the deadline above; the stream goes on */
    } else if (refused == UAC_FB_RESUBMIT) {
        /* passed over: submitted again at the resync (26.13) */
        es->Rec.Resync = 1;
    } else if (refused == UAC_FB_OFF) {
        /* 25.7: no more polls; the cadence keeps its last good value */
        es->FbOffNow = TRUE;
        es->Stats.FbOff = 1;
        RdcuUacLossOff(&es->Loss);
    } else if (!stop && st != RDCUCL_OK) {
        /* any other failure ends the stream, a cancel nobody asked for
           included, as uacusb.c's Completed has it */
        EsFail(es, st);
    }
}

/* Count only the transfers the slots could hold, without overflowing a
   millisecond value supplied by the host. Context: work, deferred. */
static ULONG EsTimeCount(ULONG ms, ULONG span, BOOLEAN roundUp)
{
    ULONG n, whole = 0, part = 0;

    for (n = 0; n < RDCUAU_ES_DATA_MAX; n++) {
        whole += span / 1000UL;
        part += span % 1000UL;
        whole += part / 1000UL;
        part %= 1000UL;
        if (whole > ms || (whole == ms && part != 0))
            return n + roundUp;
        if (whole == ms && part == 0)
            return n + 1;
    }
    return RDCUAU_ES_DATA_MAX;
}

/* One data transfer back (uacusb.c's Completed, data half).
   Context: work; lock not held. */
static void EsDataBack(RDCUAU_ES *es, RDCUAU_ES_SLOT *s, BOOLEAN stop)
{
    RDCUCL_STATUS st = s->X.Status;
    BOOLEAN quiet = (BOOLEAN)(stop || st == RDCUCL_E_CANCELLED || st == RDCUCL_E_KEPT);
    BOOLEAN good = (BOOLEAN)(!stop && st == RDCUCL_OK);
    ULONG failed = EsFailedPackets(s);
    ULONG delivered = 0;
    ULONG i, len;
    unsigned int kind = UAC_DATA_OTHER, behind = 0;
    BOOLEAN refused, lostwhole, lost;

    if (st == RDCUCL_E_GONE)
        es->Gone = TRUE;
    es->Stats.DataXfers++;
    /* the bus frames a transfer took, as the layer below placed it: a
       transfer's span against the stream's own (finding F9) */
    es->Stats.FrameStep = 0;
    if (good && s->X.StartFrame != RDCUCL_FRAME_UNKNOWN) {
        if (es->Stats.LastFrame != RDCUCL_FRAME_UNKNOWN)
            es->Stats.FrameStep = (s->X.StartFrame - es->Stats.LastFrame) & 0xFFFFFFFFUL;
        es->Stats.LastFrame = s->X.StartFrame;
    } else {
        es->Stats.LastFrame = RDCUCL_FRAME_UNKNOWN;
    }
    /* 25.8: refused whole for its start frame; 25: lost whole, every packet
       failed (a stop's, a cancel's and a device that left excluded) */
    refused = (BOOLEAN)(!quiet && st == RDCUCL_E_BAD_FRAME &&
                        RdcuUacPlanDataRefused(UAC_ISO_BAD_START_STATUS, s->Packets));
    lostwhole = (BOOLEAN)(!quiet && st != RDCUCL_OK && st != RDCUCL_E_BAD_FRAME &&
                          st != RDCUCL_E_GONE &&
                          RdcuUacPlanIsoLost(UAC_ISO_LOST_STATUS, s->Packets, failed));
    lost = (BOOLEAN)(refused || lostwhole);
    if (good) {
        es->Stats.PacketErrors += failed;
        if (es->Cfg.Capture) {
            /* whole frames of each packet that delivered, in order */
            for (i = 0; i < s->Packets; i++) {
                RDCUCL_ISO_PACKET *k = &s->Pk[i];

                len = k->Actual;
                if (es->MpoIn) {
                    (void)RdcuUacConvNominal(&es->Cadence);
                    if (k->Status != RDCUCL_OK || len == 0 || len > es->Capacity ||
                        k->Offset > s->BufBytes || len > s->BufBytes - k->Offset)
                        RdcuUacConvLost(&es->Cadence);
                }
                if (k->Status != RDCUCL_OK || len == 0)
                    continue;
                if (len > es->Capacity || k->Offset > s->BufBytes || len > s->BufBytes - k->Offset)
                    continue;
                len -= len % es->Cfg.FrameBytes;
                if (es->MpoIn)
                    len = RdcuUacConvMpoFrames(&es->Cadence, s->Buf + k->Offset, len,
                                               es->Cfg.FrameBytes, NULL) * es->Cfg.FrameBytes;
                if (len != 0) {
                    es->Cfg.Data(es->Cfg.Context, s->Buf + k->Offset, len);
                    es->Stats.Delivered++;
                }
                delivered += len;
            }
            es->Stats.Bytes += delivered;
        } else {
            es->Stats.Bytes += s->AudioBytes;
        }
    }
    if (lost && es->MpoIn)
        RdcuUacConvLostPackets(&es->Cadence, s->Packets);
    /* the position moves on in submission order, a lost interval's time
       included; time-specific audio is never sent again */
    if ((good || lost) && es->Cfg.Progress != NULL)
        es->Cfg.Progress(es->Cfg.Context, es->Cfg.Capture ? 0 : s->AudioBytes, failed);
    if (refused) {
        kind = UAC_DATA_REFUSED;
        es->Stats.Refused++;
    } else if (lostwhole) {
        kind = UAC_DATA_LOST;
        es->Stats.Lost++;
    } else if (good) {
        kind = !es->Cfg.Capture || delivered != 0 ? UAC_DATA_AUDIO : UAC_DATA_EMPTY;
    }
    /* 26.13: a transfer lost or empty that was placed behind the frame read
       before its submission: its chain lags the bus */
    if ((kind == UAC_DATA_LOST || kind == UAC_DATA_EMPTY) && s->SubmitFrameValid &&
        s->X.StartFrame != RDCUCL_FRAME_UNKNOWN)
        behind = RdcuUacPlanBehind(s->SubmitFrame, s->X.StartFrame,
                                   RdcuUacPlanSpanFrames(es->Stats.SpanUs), UAC_RESYNC_LEAD);
    if (RdcuUacPlanDataDone(&es->Rec, kind, behind))
        es->Stats.Behind++;
    /* section 25: bus time since the last usable feedback */
    if (es->FbPipe != NULL && !es->Feedforward && (good || lost))
        RdcuUacLossData(&es->Loss, s->Stamp, es->Stats.SpanUs);
    if (lost)
        es->LostRun++;
    else if (good)
        es->LostRun = 0;
    if (good && failed == 0)
        es->GrowRun = FALSE;
    /* a stop's own losses are not a schedule that ran dry */
    if (!stop && (lost || (good && failed != 0))) {
        ULONG add = 0;

        if (es->Cfg.GrowMs != 0) {
            /* The completions from one dry schedule owe only one growth. */
            if (!es->GrowRun)
                add = EsTimeCount(es->Cfg.GrowMs, es->Stats.SpanUs, TRUE);
            es->GrowRun = TRUE;
        } else if (es->Cfg.Grow) {
            add = 1;
        }
        while (add != 0 && es->Queue < es->QueueMax) {
            es->Slot[RDCUAU_ES_FB_SLOTS + es->Queue].Used = 1;
            es->Queue++;
            es->Stats.Grown++;
            es->Stats.Queue = es->Queue;
            add--;
        }
    }
    es->DoneSeq++;
    s->Phase = RDCUAU_ES_P_IDLE;
    if (st == RDCUCL_E_KEPT) {
        /* the slot stays the layer below's: never submitted or reused */
        s->Used = 0;
        es->Kept = TRUE;
        EsFail(es, st);
    } else if (lost) {
        if (es->LostRun >= es->LostLimit)
            EsFail(es, refused ? RDCUCL_E_BAD_FRAME : st);
    } else if (!stop && st != RDCUCL_OK) {
        EsFail(es, st);
    }
}

/* Retires what came back: feedback first, oldest back first, then data
   in the order submitted. Context: work; lock not held. */
static void EsRetire(RDCUAU_ES *es)
{
    RDCUAU_ES_SLOT *s, *oldest;
    RDCUCL_TOKEN tok;
    BOOLEAN progress, stop;
    ULONG i;

    do {
        progress = FALSE;
        oldest = NULL;
        /* one look under the lock, so no completion makes a newer one look
           the oldest */
        tok = RdcuClLock(es->Cfg.Host);
        for (i = 0; i < RDCUAU_ES_FB_SLOTS; i++) {
            s = &es->Slot[i];
            if (s->Used && s->Phase == RDCUAU_ES_P_BACK &&
                (oldest == NULL || RdcuUacFeedbackAfter(oldest->Stamp, s->Stamp)))
                oldest = s;
        }
        stop = es->Stop;
        RdcuClUnlock(es->Cfg.Host, tok);
        if (oldest != NULL) {
            EsFeedbackBack(es, oldest, stop);
            progress = TRUE;
            continue;
        }
        for (i = RDCUAU_ES_FB_SLOTS; i < RDCUAU_ES_FB_SLOTS + RDCUAU_ES_DATA_MAX; i++) {
            s = &es->Slot[i];
            if (!s->Used || EsPhase(es, s) != RDCUAU_ES_P_BACK || s->Seq != es->DoneSeq)
                continue;
            EsDataBack(es, s, EsStopped(es));
            progress = TRUE;
        }
    } while (progress);
}

/* ------------------------------------------------------------------ */
/* The resync                                                         */
/* ------------------------------------------------------------------ */

/* 26.13: every slot submitted at explicit frames past the frame read,
   feedback and data each in its own run; ASAP after that.
   Context: work; lock not held. Never waits. */
static void EsResync(RDCUAU_ES *es, ULONG frame)
{
    RDCUAU_ES_SLOT *s;
    ULONG i, k = 0, kf = 0, start;
    RDCUCL_STATUS st;

    if (!RdcuUacPlanResyncStart(&es->Rec)) {
        EsFail(es, RDCUCL_E_BAD_FRAME);
        return;
    }
    es->HoldOn = FALSE;
    es->Stats.Resyncs++;
    for (i = 0; i < RDCUAU_ES_FB_SLOTS + RDCUAU_ES_DATA_MAX; i++) {
        s = &es->Slot[i];
        if (!s->Used || (s->Feedback && es->FbOffNow))
            continue;
        start = s->Feedback
            ? RdcuUacPlanResyncFrame(frame, kf++, RdcuUacPlanSpanFrames(s->Packets * es->FbPacketUs))
            : RdcuUacPlanResyncFrame(frame, k++, RdcuUacPlanSpanFrames(es->Stats.SpanUs));
        st = EsSubmit(es, s, FALSE, start, FALSE, 0);
        if (st == RDCUCL_E_CANCELLED && EsStopped(es))
            return;
        if (st != RDCUCL_OK) {
            EsFail(es, st);
            return;
        }
    }
}

/* The bus frame (draft 0.3), counted. Context: work; lock not held. May
   wait. */
static RDCUCL_STATUS EsFrame(RDCUAU_ES *es, ULONG *frame)
{
    RDCUCL_STATUS st = RdcuClBusFrame(es->Cfg.Dev, frame);

    if (st == RDCUCL_OK)
        es->Stats.FrameQueries++;
    else
        es->Stats.FrameFailed++;
    return st;
}

/* ------------------------------------------------------------------ */
/* The pass                                                           */
/* ------------------------------------------------------------------ */

/* Slots the layer below holds. Context: work; lock not held. */
static ULONG EsPending(RDCUAU_ES *es)
{
    ULONG i, n = 0;

    for (i = 0; i < RDCUAU_ES_FB_SLOTS + RDCUAU_ES_DATA_MAX; i++)
        if (es->Slot[i].Used && EsPhase(es, &es->Slot[i]) != RDCUAU_ES_P_IDLE)
            n++;
    return n;
}

ULONG RdcuAuEsWork(RDCUAU_ES *es)
{
    RDCUAU_ES_SLOT *s;
    RDCUCL_STATUS st;
    BOOLEAN stop, taken = FALSE, taken_ok = FALSE;
    ULONG i, pending = 0, frame = 0, t0, age, ahead;
    unsigned int gate, loss;
    UCHAR ph;

    if (es->State != RDCUAU_ES_S_RUN && es->State != RDCUAU_ES_S_ENDING)
        return ES_NONE;
    EsRetire(es);
    stop = EsStopped(es);
    for (i = 0; i < RDCUAU_ES_FB_SLOTS + RDCUAU_ES_DATA_MAX; i++) {
        s = &es->Slot[i];
        if (!s->Used)
            continue;
        ph = EsPhase(es, s);
        if (stop && ph == RDCUAU_ES_P_OUT && !s->CancelAsked) {
            s->CancelAsked = 1;
            RdcuClXferCancel(&s->X);
        }
        if (ph != RDCUAU_ES_P_IDLE)
            pending++;
        /* 26.13: while a resync is wanted an idle slot stays idle */
        if (stop || ph != RDCUAU_ES_P_IDLE || es->Rec.Resync || (s->Feedback && es->FbOffNow))
            continue;
        if (!s->Feedback) {
            /* 26.13: while LagSuspect a data slot goes with the bus frame
               read before it; one read this pass serves the rest of it */
            gate = RdcuUacPlanDataGate(es->Rec.LagSuspect, taken, 0, 0);
            if (gate == UAC_GATE_ASK) {
                taken = TRUE;
                taken_ok = (BOOLEAN)(EsFrame(es, &frame) == RDCUCL_OK);
                gate = UAC_GATE_FRAME;
            }
            st = EsSubmit(es, s, TRUE, 0, (BOOLEAN)(gate == UAC_GATE_FRAME && taken_ok), frame);
        } else {
            st = EsSubmit(es, s, TRUE, 0, FALSE, 0);
        }
        if (st == RDCUCL_E_CANCELLED && EsStopped(es)) {
            stop = TRUE;
        } else if (st != RDCUCL_OK) {
            EsFail(es, st);
            stop = TRUE;
        } else {
            pending++;
        }
    }
    /* 26.13: the hold is bounded: a resync still wanted UAC_RESYNC_WAIT_MS
       after it began ends the stream */
    if (!es->Rec.Resync) {
        es->HoldOn = FALSE;
    } else if (!es->HoldOn) {
        es->HoldOn = TRUE;
        es->HoldAt = RdcuClClockMs();
    }
    if (!stop && es->HoldOn &&
        RdcuUacPlanHoldExpired(es->Rec.Resync, (unsigned long)(RdcuClClockMs() - es->HoldAt))) {
        EsFail(es, RDCUCL_E_TIMEOUT);
        stop = TRUE;
    }
    if (!stop && es->Rec.Resync && pending == 0) {
        /* the resync's own frame, read once every slot is back; read
           afresh when the read took longer than a frame may be old */
        if (RdcuUacPlanResyncGate(0, 0) == UAC_RSY_ASK) {
            t0 = RdcuClClockMs();
            st = EsFrame(es, &frame);
            age = RdcuClClockMs() - t0;
            if (st != RDCUCL_OK)
                EsFail(es, st);
            else if (EsStopped(es))
                ;
            else if (RdcuUacPlanHoldExpired(es->Rec.Resync,
                                            (unsigned long)(RdcuClClockMs() - es->HoldAt)))
                /* the hold ran out while the frame was read: read
                   again before the resync, as uacusb.c's worker does */
                EsFail(es, RDCUCL_E_TIMEOUT);
            else if (RdcuUacPlanResyncAhead(frame, age, &ahead))
                EsResync(es, ahead);
        }
        stop = EsStopped(es);
        pending = EsPending(es);
    }
    /* the feedback deadline, in bus time and the clock both (section 25) */
    if (!stop && es->FbPipe != NULL && !es->Feedforward && !es->FbOffNow) {
        loss = RdcuUacLossCheck(&es->Loss, EsTick(es));
        es->Stats.Losses = es->Loss.Losses;
        if (loss == UAC_LOSS_STOP) {
            EsFail(es, RDCUCL_E_TIMEOUT);
            stop = TRUE;
        }
    }
    if (stop) {
        /* what is out is cancelled; the pass that finds none ends it */
        for (i = 0; i < RDCUAU_ES_FB_SLOTS + RDCUAU_ES_DATA_MAX; i++) {
            s = &es->Slot[i];
            if (s->Used && EsPhase(es, s) == RDCUAU_ES_P_OUT && !s->CancelAsked) {
                s->CancelAsked = 1;
                RdcuClXferCancel(&s->X);
            }
        }
        EsRetire(es);
        if (es->State == RDCUAU_ES_S_ENDING && EsPending(es) == 0) {
            es->State = RDCUAU_ES_S_ENDED;
            if (es->Cfg.Ended != NULL)
                es->Cfg.Ended(es->Cfg.Context, es->Stats.Why);
        }
        return ES_NONE;
    }
    /* a resync wanted with nothing out (its frame too old to use): the
       next pass at once, the hold bounding it */
    if (es->Rec.Resync && pending == 0)
        return 1;
    if (es->HoldOn) {
        /* the rest of the hold, so that a pass between does not put the
           deadline off */
        age = RdcuClClockMs() - es->HoldAt;
        return age <= UAC_RESYNC_WAIT_MS ? UAC_RESYNC_WAIT_MS + 1 - age : 1;
    }
    if (es->FbPipe != NULL && !es->Feedforward && !es->FbOffNow)
        return UAC_FEEDBACK_TIMEOUT_100NS / 10000;
    return ES_NONE;
}

/* ------------------------------------------------------------------ */
/* Start and stop                                                     */
/* ------------------------------------------------------------------ */

/* Closes what a start opened and frees what it allocated, unless kept.
   Context: work; lock not held. May wait. */
static RDCUCL_STATUS EsClose(RDCUAU_ES *es)
{
    RDCUCL_STATUS st, result = RDCUCL_OK;

    if (es->DataPipe != NULL) {
        st = RdcuClPipeClose(es->DataPipe);
        /* a close refused by a device reset's gate (RDCUCL_E_BUSY) did
           nothing and left its transfers in flight, and the reset then
           closes the pipe: the buffers are held as for a kept transfer,
           never freed under a transfer that may still run */
        if (st == RDCUCL_E_KEPT || st == RDCUCL_E_BUSY)
            es->Kept = TRUE;
        es->DataPipe = NULL;
    }
    if (es->FbPipe != NULL) {
        st = RdcuClPipeClose(es->FbPipe);
        /* as for the data pipe, a refused close holds the buffers */
        if (st == RDCUCL_E_KEPT || st == RDCUCL_E_BUSY)
            es->Kept = TRUE;
        es->FbPipe = NULL;
    }
    /* every transfer completed by the drains: retire them, submitting
       nothing (the stop is set) */
    EsRetire(es);
    if (es->Kept) {
        /* the contract's rule: a kept transfer, its descriptor in Slot[]
           and its buffer in Memory, stays the layer below's for the rest
           of the run; the engine is never started again (RdcuAuEsStart
           answers RDCUCL_E_KEPT) and Memory is not given back */
        result = RDCUCL_E_KEPT;
    } else {
        if (es->Memory != NULL)
            RdcuClMemFree(es->Memory);
        es->Memory = NULL;
    }
    return result;
}

/* Context: work; lock not held. May wait. */
static RDCUCL_STATUS EsSelect(RDCUAU_ES *es)
{
    unsigned long wait = 0;
    unsigned int a;
    RDCUCL_STATUS st;

    a = RdcuUacPaceAltStart(es->Alt, es->Pace, es->Cfg.Alternate, RdcuClClockMs(), &wait);
    if (a == UAC_ALT_WAIT) {
        /* another alternate held for its 200 ms: wait it out once */
        if (RdcuClSleep(es->Cfg.Host, (ULONG)wait) == RDCUCL_WAIT_CANCELLED)
            return RDCUCL_E_CANCELLED;
        a = RdcuUacPaceAltStart(es->Alt, es->Pace, es->Cfg.Alternate, RdcuClClockMs(), &wait);
    }
    if (a == UAC_ALT_KEEP)
        return RDCUCL_OK;
    if (a == UAC_ALT_NONE)
        return es->Pace->Silent ? RDCUCL_E_TIMEOUT : RDCUCL_E_BUSY;
    if (a != UAC_ALT_SET)
        return RDCUCL_E_BUSY;
    switch (RdcuUacPaceBegin(es->Pace)) {
    case UAC_PACE_SEND:
        break;
    case UAC_PACE_SILENT:
        return RDCUCL_E_TIMEOUT;
    default:
        return RDCUCL_E_BUSY;
    }
    st = RdcuClIfSelect(es->Cfg.Dev, es->Cfg.Interface, es->Cfg.Alternate);
    RdcuUacPaceDone(es->Pace, st == RDCUCL_OK ? UAC_PACE_DONE
                              : st == RDCUCL_E_TIMEOUT ? UAC_PACE_TIMEOUT : UAC_PACE_REFUSED);
    if (st == RDCUCL_OK)
        RdcuUacPaceAltDone(es->Alt, es->Cfg.Alternate, 1, RdcuClClockMs());
    return st;
}

/* The data transfers the host's ring holds with one transfer's room left
   over (record 0043, section 12.5; question 1047), each transfer counted as
   RdcuUacPlanQueue counts one for its ring bound: its bytes over the span
   in whole milliseconds rounded up, an eighth more (the fastest feedback
   rdcuaura.c accepts) and a frame a packet, at most the endpoint's capacity
   a packet. RDCUAU_ES_DATA_MAX with no ring; 0 for a ring that holds less
   than two transfers. */
static ULONG EsRingLimit(const RDCUAU_ES_CFG *cfg, ULONG packets, ULONG span, ULONG capacity)
{
    ULONG bps, ms, urb, n;

    if (cfg->RingBytes == 0)
        return RDCUAU_ES_DATA_MAX;
    bps = cfg->Rate * cfg->FrameBytes;
    ms = (span + 999UL) / 1000UL;
    urb = bps / 1000UL * ms + (bps % 1000UL * ms + 999UL) / 1000UL;
    urb += (urb + 7UL) / 8UL + cfg->FrameBytes * packets;
    if (capacity != 0 && urb > capacity * packets)
        urb = capacity * packets;
    if (urb == 0 || urb >= cfg->RingBytes)
        return 0;
    n = (cfg->RingBytes - urb) / urb;
    return n > RDCUAU_ES_DATA_MAX ? RDCUAU_ES_DATA_MAX : n;
}

/* What a start would run, with no effect and no request: the packets a
   transfer, its span, the endpoint's capacity, the transfers queued and
   the most the queue may grow to. RDCUCL_E_PARAM for a configuration the
   engine cannot run, a ring bound under three transfers among them. */
static RDCUCL_STATUS EsPlan(const RDCUAU_ES_CFG *cfg, RDCUAU_ES_PLAN *pl)
{
    unsigned int packets = 0;
    unsigned long span = 0;
    ULONG max_transfer, n, ring, capacity, limit;
    BOOLEAN ff, mi, mo;

    if (cfg == NULL || cfg->Host == NULL || cfg->Dev == NULL || cfg->DataEp == NULL ||
        cfg->Alternate == 0 || cfg->Rate == 0 || cfg->FrameBytes == 0 ||
        (cfg->Capture ? cfg->Data == NULL : cfg->Fill == NULL))
        return RDCUCL_E_PARAM;
    if (!EsForms(cfg, &ff, &mi, &mo))
        return RDCUCL_E_PARAM;
    capacity = EsCapacity(cfg->DataEp);
    /* the queue (19.4): packets a transfer and its span, then how many */
    n = RdcuUacPlanQueue((int)cfg->HighSpeed, (unsigned int)cfg->DataEp[6],
                         (unsigned int)RdcuUacPlanQueueMs(cfg->QueueMs),
                         (unsigned long)cfg->Rate * cfg->FrameBytes, (unsigned int)cfg->FrameBytes,
                         (unsigned int)capacity, 0UL, &packets, &span);
    if (packets == 0 || packets > RDCUAU_ES_PACKETS_MAX || capacity == 0)
        return RDCUCL_E_PARAM;
    /* one transfer within what the layer below takes: fewer packets, the
       span with them (record 0043, section 4) */
    if (RdcuClDevQuery(cfg->Dev, RDCUCL_Q_MAX_TRANSFER, &max_transfer) != RDCUCL_OK)
        max_transfer = 0xFFFFFFFFUL;
    if ((ULONG)packets * capacity > max_transfer) {
        while (packets > 1 && (ULONG)packets * capacity > max_transfer) {
            packets /= 2;
            span /= 2;
        }
        /* the transfers counted again for the shorter span, by the
           planner's rule (19.4): the queue's time kept, 2 to 32 */
        n = (ULONG)((RdcuUacPlanQueueMs(cfg->QueueMs) * 1000UL + span - 1) / span);
        if (n < 2)
            n = 2;
        if (n > RDCUAU_ES_DATA_MAX)
            n = RDCUAU_ES_DATA_MAX;
    }
    if (cfg->TargetMs != 0) {
        n = EsTimeCount(cfg->TargetMs, span, TRUE);
        while (n > RDCUAU_ES_DATA_MAX / 2 && packets * 2U <= RDCUAU_ES_PACKETS_MAX &&
               (ULONG)packets * 2UL * capacity <= max_transfer) {
            packets *= 2U;
            span *= 2UL;
            n = EsTimeCount(cfg->TargetMs, span, TRUE);
        }
        if (n < 2)
            n = 2;
    }
    /* the host's ring bounds the queue and its growth, counted with the
       packets and span run; one that holds fewer than three transfers
       would be wrapped by the planner's floor of two (question 1047) */
    ring = EsRingLimit(cfg, (ULONG)packets, (ULONG)span, capacity);
    if (ring < 2)
        return RDCUCL_E_PARAM;
    if (cfg->LimitMs != 0) {
        limit = EsTimeCount(cfg->LimitMs, span, FALSE);
        if (limit < 2)
            limit = 2;
        if (ring > limit)
            ring = limit;
    }
    if (n > ring)
        n = ring;
    pl->Packets = packets;
    pl->SpanUs = span;
    pl->Capacity = capacity;
    pl->Queue = n;
    pl->QueueMax = cfg->GrowMs || cfg->Grow ? ring : n;
    pl->Interval = cfg->DataEp[6];
    pl->HighSpeed = cfg->HighSpeed;
    pl->TransferBytes = (ULONG)packets * capacity;
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuAuEsCheck(const RDCUAU_ES_CFG *cfg)
{
    RDCUAU_ES_PLAN pl;

    return EsPlan(cfg, &pl);
}

RDCUCL_STATUS RdcuAuEsStart(RDCUAU_ES *es, const RDCUAU_ES_CFG *cfg,
                            UAC_PACE *pace, UAC_PACE_ALT *alt)
{
    RDCUCL_PIPE_CAPS caps;
    RDCUAU_ES_SLOT *s;
    RDCUCL_STATUS st;
    RDCUAU_ES_PLAN pl;
    ULONG packets, span;
    ULONG i, slot_bytes, fb_bytes, total;
    ULONG frame = 0;
    UCHAR *at;
    BOOLEAN asked = FALSE;

    if (es == NULL || cfg == NULL || pace == NULL || alt == NULL || cfg->Host == NULL ||
        cfg->Dev == NULL || cfg->DataEp == NULL || cfg->Alternate == 0 || cfg->Rate == 0 ||
        cfg->FrameBytes == 0 || (cfg->Capture ? cfg->Data == NULL : cfg->Fill == NULL))
        return RDCUCL_E_PARAM;
    /* a kept transfer's descriptor and buffer are the layer below's for
       the rest of the run: this engine's storage is never used again */
    if (es->Kept)
        return RDCUCL_E_KEPT;
    if (es->State != RDCUAU_ES_S_IDLE || es->Memory != NULL)
        return RDCUCL_E_BUSY;
    EsZero(es, sizeof(*es));
    es->Cfg = *cfg;
    es->Pace = pace;
    es->Alt = alt;
    es->LastMs = RdcuClClockMs();
    es->Interval = cfg->DataEp[6];
    es->Capacity = EsCapacity(cfg->DataEp);
    es->Stats.StartFrame = RDCUCL_FRAME_UNKNOWN;
    es->Stats.LastFrame = RDCUCL_FRAME_UNKNOWN;
    st = EsPlan(cfg, &pl);
    if (st != RDCUCL_OK)
        return st;
    (void)EsForms(cfg, &es->Feedforward, &es->MpoIn, &es->MpoOut);
    if (es->Feedforward)
        es->FfValue = RdcuUacConvFf(cfg->Rate, (int)cfg->HighSpeed);
    if (es->MpoIn)
        (void)RdcuUacConvCadence(&es->Cadence, cfg->Rate, (int)cfg->HighSpeed,
                                 (unsigned int)es->Interval, es->FfValue);
    packets = pl.Packets;
    span = pl.SpanUs;
    es->Queue = pl.Queue;
    es->QueueMax = pl.QueueMax;
    es->LostLimit = RdcuUacPlanLostLimit(span);
    es->Stats.Packets = packets;
    es->Stats.SpanUs = span;
    es->Stats.Queue = es->Queue;
    if (cfg->FbEp != NULL) {
        es->FbInterval = cfg->FbEp[6];
        es->FbStride = es->Feedforward ? (cfg->HighSpeed ? 4 : 3)
            : RdcuUacRateFeedbackStride((int)cfg->HighSpeed, (unsigned int)EsCapacity(cfg->FbEp));
        es->FbPacketUs = RdcuUacFeedbackPacketUs((int)cfg->HighSpeed, (unsigned int)es->FbInterval);
        if (es->FbStride == 0)
            return RDCUCL_E_PARAM;
    }
    if (!cfg->Capture &&
        !RdcuUacRateInitialize(&es->Rate, (unsigned int)cfg->Rate, (int)cfg->HighSpeed,
                               (unsigned int)es->Interval, (unsigned int)cfg->FrameBytes,
                               (unsigned int)es->Capacity))
        return RDCUCL_E_PARAM;
    RdcuUacDetectInit(&es->Detect, (int)cfg->Detect);
    slot_bytes = pl.TransferBytes;
    fb_bytes = RDCUAU_ES_FB_PACKETS * es->FbStride;
    total = es->QueueMax * slot_bytes + (cfg->FbEp != NULL ? RDCUAU_ES_FB_SLOTS * fb_bytes : 0);
    es->Memory = (UCHAR *)RdcuClMemAlloc(total);
    if (es->Memory == NULL)
        return RDCUCL_E_NOMEM;
    at = es->Memory;
    for (i = 0; i < RDCUAU_ES_FB_SLOTS + RDCUAU_ES_DATA_MAX; i++) {
        s = &es->Slot[i];
        s->Es = es;
        s->Feedback = (UCHAR)(i < RDCUAU_ES_FB_SLOTS);
        if (s->Feedback ? cfg->FbEp == NULL : i - RDCUAU_ES_FB_SLOTS >= es->QueueMax)
            continue;
        s->Packets = s->Feedback ? RDCUAU_ES_FB_PACKETS : packets;
        s->BufBytes = s->Feedback ? fb_bytes : slot_bytes;
        s->Buf = at;
        at += s->BufBytes;
        s->Used = s->Feedback;
    }
    /* question 360: the alternate selected under the pacing */
    st = EsSelect(es);
    if (st != RDCUCL_OK)
        goto fail;
    asked = TRUE;
    caps.Transfers = es->QueueMax;
    caps.MaxLength = slot_bytes;
    caps.MaxPackets = packets;
    caps.Interval = 0;
    st = RdcuClPipeOpen(cfg->Dev, cfg->DataEp, &caps, &es->DataPipe);
    if (st != RDCUCL_OK)
        goto fail;
    if (cfg->FbEp != NULL) {
        caps.Transfers = RDCUAU_ES_FB_SLOTS;
        caps.MaxLength = fb_bytes;
        caps.MaxPackets = RDCUAU_ES_FB_PACKETS;
        st = RdcuClPipeOpen(cfg->Dev, cfg->FbEp, &caps, &es->FbPipe);
        if (st != RDCUCL_OK)
            goto fail;
        if (!es->Feedforward)
            RdcuUacLossInit(&es->Loss, (unsigned int)cfg->LossPolicy, (int)cfg->HighSpeed,
                        (unsigned int)es->FbInterval, EsTick(es));
    }
    if (cfg->Admit != NULL) {
        pl.MemoryBytes = total;
        pl.DataPipe = es->DataPipe;
        pl.FbPipe = es->FbPipe;
        st = cfg->Admit(cfg->Context, &pl);
        if (st != RDCUCL_OK)
            goto fail;
    }
    /* Pipe caps and buffers keep their original allocation. Only the
       active data slots and the ceiling for growth follow admission. */
    if (pl.Queue > es->Queue)
        pl.Queue = es->Queue;
    if (pl.QueueMax > es->QueueMax)
        pl.QueueMax = es->QueueMax;
    if (pl.Queue < (es->Queue < 3 ? es->Queue : 3)) {
        st = RDCUCL_E_PARAM;
        goto fail;
    }
    if (pl.QueueMax < pl.Queue) {
        st = RDCUCL_E_PARAM;
        goto fail;
    }
    es->Queue = pl.Queue;
    es->QueueMax = pl.QueueMax;
    es->Stats.Queue = pl.Queue;
    for (i = 0; i < RDCUAU_ES_DATA_MAX; i++)
        es->Slot[RDCUAU_ES_FB_SLOTS + i].Used = (UCHAR)(i < es->Queue);
    /* the frame at the start, for the record only: a layer below with no
       route runs ASAP alone (draft 0.3) */
    if (EsFrame(es, &frame) == RDCUCL_OK)
        es->Stats.StartFrame = frame;
    es->State = RDCUAU_ES_S_RUN;
    /* feedback first, then the data, every one ASAP */
    for (i = 0; i < RDCUAU_ES_FB_SLOTS + RDCUAU_ES_DATA_MAX; i++) {
        s = &es->Slot[i];
        if (!s->Used)
            continue;
        st = EsSubmit(es, s, TRUE, 0, FALSE, 0);
        if (st != RDCUCL_OK)
            goto fail;
    }
    return RDCUCL_OK;

fail:
    {
        RDCUCL_TOKEN tok = RdcuClLock(cfg->Host);

        es->Stop = TRUE;
        RdcuClUnlock(cfg->Host, tok);
    }
    /* a transfer kept by the drains outranks the failure that began it */
    if (EsClose(es) == RDCUCL_E_KEPT)
        st = RDCUCL_E_KEPT;
    if (asked)
        RdcuUacPaceAltStop(es->Alt, RdcuClClockMs());
    es->State = RDCUAU_ES_S_IDLE;
    return st;
}

RDCUCL_STATUS RdcuAuEsStop(RDCUAU_ES *es)
{
    RDCUCL_STATUS st;
    RDCUCL_TOKEN tok;

    if (es == NULL || es->State == RDCUAU_ES_S_IDLE)
        return RDCUCL_OK;
    tok = RdcuClLock(es->Cfg.Host);
    es->Stop = TRUE;
    RdcuClUnlock(es->Cfg.Host, tok);
    st = EsClose(es);
    RdcuUacPaceAltStop(es->Alt, RdcuClClockMs());
    es->State = RDCUAU_ES_S_IDLE;
    if (st == RDCUCL_E_KEPT)
        return st;
    return es->Stats.Why;
}

RDCUCL_STATUS RdcuAuEsRelease(RDCUAU_ES *es, ULONG *wait_ms)
{
    unsigned long wait = 0;
    unsigned int a;
    RDCUCL_STATUS st;

    if (wait_ms == NULL)
        return RDCUCL_E_PARAM;
    *wait_ms = 0;
    if (es == NULL || es->Alt == NULL || es->Pace == NULL)
        return RDCUCL_E_PARAM;
    a = RdcuUacPaceAltRelease(es->Alt, es->Pace, RdcuClClockMs(), &wait);
    if (a == UAC_ALT_WAIT) {
        *wait_ms = (ULONG)wait;
        return RDCUCL_OK;
    }
    if (a != UAC_ALT_SET)
        return RDCUCL_OK;
    switch (RdcuUacPaceBegin(es->Pace)) {
    case UAC_PACE_SEND:
        break;
    case UAC_PACE_SILENT:
        return RDCUCL_OK;
    default:
        return RDCUCL_E_BUSY;
    }
    st = RdcuClIfSelect(es->Cfg.Dev, es->Cfg.Interface, 0);
    RdcuUacPaceDone(es->Pace, st == RDCUCL_OK ? UAC_PACE_DONE
                              : st == RDCUCL_E_TIMEOUT ? UAC_PACE_TIMEOUT : UAC_PACE_REFUSED);
    if (st == RDCUCL_OK)
        RdcuUacPaceAltDone(es->Alt, 0, 0, RdcuClClockMs());
    return st;
}

void RdcuAuEsGetStats(RDCUAU_ES *es, RDCUAU_ES_STATS *stats)
{
    *stats = es->Stats;
}

void RdcuAuEsForget(RDCUAU_ES *es)
{
    if (es == NULL)
        return;
    es->DataPipe = NULL;
    es->FbPipe = NULL;
}
