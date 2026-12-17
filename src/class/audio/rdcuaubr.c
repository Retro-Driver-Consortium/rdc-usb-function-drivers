/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * The DOS host's USB Audio bridge (design record 0105, section 3).
 */
#include "rdcuaubr.h"

/* Function callbacks run within the engine's serialized calls and cannot wait. */
static int BrStart(PVOID context, int dir)
{
    RDCU_AUBR_DIR *d = &((RDCU_AUBR *)context)->Dir[dir];

    d->Wanted = TRUE;
    return 0;
}

static void BrStop(PVOID context, int dir)
{
    RDCU_AUBR_DIR *d = &((RDCU_AUBR *)context)->Dir[dir];

    d->Wanted = FALSE;
    d->StopOwed = TRUE;
}

static void BrSetVolume(PVOID context, int ctl, u32 lr)
{
    RDCU_AUBR *br = (RDCU_AUBR *)context;
    ULONG dir = ctl == MX_INGAIN;

    if (ctl != MX_MASTER && ctl != MX_INGAIN)
        return;
    br->Volume[dir] = lr;
    br->VolumeOwed[dir] = TRUE;
}

static void BrSetSource(PVOID context, int source)
{
    ((RDCU_AUBR *)context)->Source = source;
}

/* Class callbacks run in work context, serialized with the engine.
   Use explicit little-endian bytes for the USB containers. */
static void BrFill(PVOID context, UCHAR *bytes, ULONG n)
{
    RDCU_AUBR_DIR *d = (RDCU_AUBR_DIR *)context;
    const RDCUAU_FE_WIRE *w = &d->Wire;
    s16 *frames = d->Bridge->Frames;
    ULONG gain[UAC_VOL_CHANNELS];
    ULONG count = n / w->WireFrame, chunk, i, c, k, sample;
    UCHAR pcm[2], *at;

    RdcuAuClGains(d->Bridge->Audio, gain);
    while (count != 0) {
        chunk = count < RDCU_AUBR_FRAMES ? count : RDCU_AUBR_FRAMES;
        /* A start can fail after priming some transfers. Keep the ring at
           the same position until the class stream has started. */
        if (d->Running)
            RdcuAuGlFill(&d->Bridge->Glue, frames, chunk);
        else
            aeng_set(frames, 0, chunk * 2 * sizeof(*frames));
        at = bytes;
        for (i = 0; i < chunk; i++) {
            for (c = 0; c < w->Channels; c++, at += w->WireSubslot) {
                if (w->Channels == 1)
                    sample = (ULONG)(((LONG)frames[2 * i] + frames[2 * i + 1]) / 2);
                else
                    sample = c < 2 ? (ULONG)(LONG)frames[2 * i + c] : 0;
                if (w->Tag == UAC_TAG_PCM) {
                    for (k = 0; k + 2 < w->WireSubslot; k++)
                        at[k] = 0;
                    at[k] = (UCHAR)sample;
                    at[k + 1] = (UCHAR)(sample >> 8);
                } else {
                    pcm[0] = (UCHAR)sample;
                    pcm[1] = (UCHAR)(sample >> 8);
                    RdcuUacVolScale(pcm, 2, 2, 1, &gain[c % UAC_VOL_CHANNELS], 1);
                    RdcuUacConvOut((unsigned int)w->Tag, (unsigned int)w->WireSubslot, pcm, 1, at);
                }
            }
        }
        if (w->Tag == UAC_TAG_PCM)
            RdcuUacVolScale(bytes, chunk * w->WireFrame, (unsigned int)w->WireSubslot,
                            (unsigned int)w->Channels, gain, UAC_VOL_CHANNELS);
        bytes = at;
        count -= chunk;
    }
}

static void BrData(PVOID context, const UCHAR *bytes, ULONG n)
{
    RDCU_AUBR_DIR *d = (RDCU_AUBR_DIR *)context;
    const RDCUAU_FE_WIRE *w = &d->Wire;
    s16 *frames = d->Bridge->Frames;
    ULONG count = n / w->WireFrame, chunk, i, c;
    UCHAR pcm[2];
    const UCHAR *sample;

    while (count != 0) {
        chunk = count < RDCU_AUBR_FRAMES ? count : RDCU_AUBR_FRAMES;
        for (i = 0; i < chunk; i++, bytes += w->WireFrame) {
            for (c = 0; c < 2 && c < w->Channels; c++) {
                sample = bytes + c * w->WireSubslot;
                if (w->Tag == UAC_TAG_PCM) {
                    sample += w->WireSubslot - 2;
                } else {
                    RdcuUacConvIn((unsigned int)w->Tag, (unsigned int)w->WireSubslot, sample, 1, pcm);
                    sample = pcm;
                }
                frames[2 * i + c] = (s16)(sample[0] | sample[1] << 8);
            }
            if (w->Channels == 1)
                frames[2 * i + 1] = frames[2 * i];
        }
        RdcuAuGlData(&d->Bridge->Glue, frames, chunk);
        count -= chunk;
    }
}

static RDCUCL_STATUS BrAdmit(PVOID context, const RDCUAU_ES_PLAN *plan)
{
    RDCU_AUBR_DIR *d = (RDCU_AUBR_DIR *)context;
    const RDCU_AUBR_CFG *cfg = &d->Bridge->Cfg;

    return cfg->Admit(cfg->AdmitContext, d->Start.Capture, plan);
}

static void BrEnded(PVOID context, RDCUCL_STATUS why)
{
    RDCU_AUBR_DIR *d = (RDCU_AUBR_DIR *)context;

    if (why == RDCUCL_E_GONE) {
        d->Bridge->Gone = TRUE;
        return;
    }
    d->StopOwed = TRUE;
    /* Keep the engine running here and on a refused start so idle_stop
       can send BrStop. With the position fixed during the hold, out_service
       sees no advance in hwtotal and cannot keep adding late adaptations. */
    d->Held = TRUE;
    d->FailedAt = aeng_ms();
}

/* Called with the class table serialized. A lower rank chooses the rate
   first, then the channel count and container among formats at that rate. */
static ULONG BrRateRank(ULONG rate)
{
    if (rate == 48000UL)
        return 0;
    if (rate == 44100UL)
        return 1;
    return rate < 48000UL ? 48002UL - rate : rate + 2UL;
}

static RDCUCL_STATUS BrFormat(RDCU_AUBR *br, ULONG dir, const RDCUAU_CL_INFO *info)
{
    RDCUAU_FE_DIR formats;
    RDCUAU_FE_PCM pcm;
    RDCUAU_FE_START pick;
    RDCU_AUBR_DIR *d = &br->Dir[dir];
    RDCUAU_CL_START *s = &d->Start;
    ULONG rates[RDCUAU_FE_RATES], count = 0, term, i, j;
    ULONG rateRank = 0xFFFFFFFFUL, formatRank = 0xFFFFFFFFUL, rank, form;
    LONG best = -1;
    RDCUCL_STATUS st;

    term = RdcuAuFeTerminal(info->Desc, dir, info->HighSpeed);
    if (term == 0)
        return RDCUCL_OK;
    st = RdcuAuClRates(br->Audio, term, rates, RDCUAU_FE_RATES, &count);
    if (st == RDCUCL_E_PARAM || st == RDCUCL_E_NOT_SUPPLIED)
        return RDCUCL_OK;
    if (st != RDCUCL_OK)
        return st;
    RdcuAuFeLearn(info->Desc, dir, info->HighSpeed, rates, count, &formats);
    aeng_set(&pcm, 0, sizeof(pcm));
    for (i = 0; i < formats.Count; i++) {
        const UAC_FORMAT *f = &formats.Format[i];

        form = (f->Channels == 2 ? 0UL : f->Channels == 1 ? 1UL : 2UL) * 4UL + f->Subslot;
        for (j = 0; j < formats.RateCount[i]; j++) {
            rank = BrRateRank(formats.Rate[i][j]);
            if (rank < rateRank || (rank == rateRank && form < formatRank)) {
                rateRank = rank;
                formatRank = form;
                best = (LONG)i;
                pcm.Rate = formats.Rate[i][j];
            }
        }
    }
    if (!RdcuAuFeStartOf(&formats, best, &pcm, &pick, &d->Wire))
        return RDCUCL_OK;
    s->Capture = dir;
    s->Terminal = pick.Terminal;
    s->Channels = pick.Channels;
    s->Subslot = pick.Subslot;
    s->Bits = pick.Bits;
    s->ChannelConfig = pick.ChannelConfig;
    s->Rate = pick.Rate;
    s->Fill = BrFill;
    s->Data = BrData;
    s->Ended = BrEnded;
    s->Context = d;
    s->RingBytes = RDCU_AUGL_RING / 4 * d->Wire.WireFrame;
    s->TargetMs = br->Cfg.TargetMs;
    s->GrowMs = br->Cfg.GrowMs;
    s->LimitMs = br->Cfg.LimitMs;
    s->Admit = br->Cfg.Admit != NULL ? BrAdmit : NULL;
    return RDCUCL_OK;
}

static u8 BrSource(ULONG type)
{
    switch (type) {
    case 0x0201: return AS_MIC;
    case 0x0603: return AS_LINE;
    case 0x0703: return AS_CD;
    default: return AS_AUX;
    }
}

RDCUCL_STATUS RdcuAuBrAttach(RDCU_AUBR *br, RDCUCL_INST *audio,
                            const RDCU_AUBR_CFG *cfg, const char *name,
                            USHORT vid, USHORT pid, int *number)
{
    RDCUAU_CL_INFO info;
    RDCU_AUGL_INFO glue;
    RDCU_AUGL_FUNC func;
    ULONG term[2], channels[2], i;
    RDCUCL_STATUS st;
    LONG source;

    if (br == NULL || audio == NULL || cfg == NULL || number == NULL)
        return RDCUCL_E_PARAM;
    *number = -1;
    aeng_set(&glue, 0, sizeof(glue));
    aeng_set(&func, 0, sizeof(func));
    aeng_set(br->Dir, 0, sizeof(br->Dir));
    aeng_set(&br->Mixer, 0, sizeof(br->Mixer));
    br->VolumeOwed[0] = br->VolumeOwed[1] = FALSE;
    br->Source = 0;
    br->Gone = FALSE;
    br->Audio = audio;
    br->Cfg = *cfg;
    RdcuAuClGetInfo(audio, &info);
    for (i = 0; i < 2; i++) {
        br->Dir[i].Bridge = br;
        st = BrFormat(br, i, &info);
        if (st != RDCUCL_OK)
            goto fail;
        term[i] = br->Dir[i].Start.Terminal;
        channels[i] = br->Dir[i].Start.Channels;
        glue.Rate[i] = br->Dir[i].Start.Rate;
    }
    if (glue.Rate[0] == 0 && glue.Rate[1] == 0) {
        st = RDCUCL_E_NOT_SUPPLIED;
        goto fail;
    }
    st = RdcuAuClMixerPrepare(audio, term, channels, &br->Mixer);
    if (st != RDCUCL_OK)
        goto fail;
    for (i = 0; i < br->Mixer.Sources; i++)
        glue.InSources |= BrSource(br->Mixer.Type[i]);
    if (br->Mixer.Sources && RdcuAuClMixer(audio, 1, RDCUAU_CL_SOURCE, -1, 0, &source, NULL) == RDCUCL_OK &&
        source > 0 && (ULONG)source <= br->Mixer.Sources)
        glue.InSource = BrSource(br->Mixer.Type[source - 1]);
    glue.HwVolume = RdcuAuClHwVolume(audio);
    glue.Name = name;
    glue.Vid = vid;
    glue.Pid = pid;
    func.Context = br;
    func.Start = BrStart;
    func.Stop = BrStop;
    func.SetVolume = BrSetVolume;
    func.SelectInput = BrSetSource;
    *number = RdcuAuGlAttach(&br->Glue, &glue, &func);
    if (*number >= 0)
        return RDCUCL_OK;
    st = RDCUCL_E_BUSY;
fail:
    br->Audio = NULL;
    return st;
}

/* Work context, may wait. The class table exposes KS units, so convert
   the engine's hundredths of a dB through USB's 1/256 dB before the SET. */
static void BrVolume(RDCU_AUBR *br, ULONG dir, LONG channel, u32 linear)
{
    UAC_VOL_RANGE range;
    LONG level;
    u32 cdb = aeng_att_cdb(linear);

    if (RdcuAuClMixer(br->Audio, dir, RDCUAU_CL_VOLUME, channel, 0, &level, &range) != RDCUCL_OK)
        return;
    level = cdb == 0xFFFFFFFFUL ? range.KsMin : RdcuUacVolToKs(-(int)((cdb * 256UL + 50UL) / 100UL));
    if (level < range.KsMin)
        level = range.KsMin;
    if (level > range.KsMax)
        level = range.KsMax;
    (void)RdcuAuClMixer(br->Audio, dir, RDCUAU_CL_VOLUME, channel, 1, &level, NULL);
}

ULONG RdcuAuBrWork(RDCU_AUBR *br)
{
    ULONG i, wait = 0xFFFFFFFFUL, elapsed;
    RDCUCL_STATUS st;
    LONG value;
    u32 left, right;

    if (br->Audio == NULL)
        return wait;
stops:
    if (RdcuAuClGone(br->Audio))
        br->Gone = TRUE;
    if (br->Gone && !br->Glue.Dev.gone)
        RdcuAuGlGone(&br->Glue);
    for (i = 0; i < 2; i++) {
        RDCU_AUBR_DIR *d = &br->Dir[i];

        if ((d->StopOwed || br->Gone) && d->Running) {
            st = RdcuAuClStop(br->Audio, d->Stream);
            if (st == RDCUCL_E_GONE || RdcuAuClGone(br->Audio))
                br->Gone = TRUE;
            d->Running = FALSE;
        }
        d->StopOwed = FALSE;
    }
    if (br->Gone) {
        if (!br->Glue.Dev.gone)
            goto stops;
        return 0xFFFFFFFFUL;
    }
    if (br->Source != 0) {
        for (i = 0; i < br->Mixer.Sources; i++)
            if (BrSource(br->Mixer.Type[i]) == br->Source) {
                value = (LONG)i + 1;
                (void)RdcuAuClMixer(br->Audio, 1, RDCUAU_CL_SOURCE, -1, 1, &value, NULL);
                break;
            }
        br->Source = 0;
    }
    for (i = 0; i < 2; i++) {
        if (!br->VolumeOwed[i])
            continue;
        br->VolumeOwed[i] = FALSE;
        left = br->Volume[i] & 0xFFFFUL;
        right = br->Volume[i] >> 16;
        if (i == 0 && br->Mixer.Channels[i] > 1) {
            BrVolume(br, i, 0, left);
            BrVolume(br, i, 1, right);
        } else {
            BrVolume(br, i, -1, left > right ? left : right);
        }
    }
    if (br->Gone || RdcuAuClGone(br->Audio))
        goto stops;
    for (i = 0; i < 2; i++) {
        RDCU_AUBR_DIR *d = &br->Dir[i];

        if (!d->Wanted || d->Running)
            continue;
        if (d->Held) {
            elapsed = aeng_ms() - d->FailedAt;
            if (elapsed < RDCU_AUBR_RETRY_MS) {
                if (RDCU_AUBR_RETRY_MS - elapsed < wait)
                    wait = RDCU_AUBR_RETRY_MS - elapsed;
                continue;
            }
        }
        st = RdcuAuClStart(br->Audio, &d->Start, &d->Stream);
        if (st == RDCUCL_OK) {
            d->Running = TRUE;
            d->Held = FALSE;
        }
        if (st == RDCUCL_E_GONE || br->Gone || RdcuAuClGone(br->Audio)) {
            br->Gone = TRUE;
            goto stops;
        }
        if (st != RDCUCL_OK) {
            d->Held = TRUE;
            d->FailedAt = aeng_ms();
            if (RDCU_AUBR_RETRY_MS < wait)
                wait = RDCU_AUBR_RETRY_MS;
        }
    }
    return wait;
}

void RdcuAuBrDetach(RDCU_AUBR *br)
{
    ULONG i;

    if (br->Audio == NULL)
        return;
    for (i = 0; i < 2; i++) {
        if (br->Dir[i].Running)
            (void)RdcuAuClStop(br->Audio, br->Dir[i].Stream);
    }
    RdcuAuGlDetach(&br->Glue);
    br->Audio = NULL;
}
