/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * The glue of question 218 (rdcuaugl.h; design record 0017, section 10.3).
 */
#include "rdcuaugl.h"

static RDCU_AUGL *Of(struct adev *a)
{
    return (RDCU_AUGL *)a->priv;
}

static int GlStart(struct adev *a, int dir)
{
    RDCU_AUGL *g = Of(a);
    /* the engine has cleared the ring and counts from 0 (hw_start) */
    g->Pos[dir] = 0;
    return g->Func.Start(g->Func.Context, dir) == 0 ? 0 : -1;
}

static void GlStop(struct adev *a, int dir)
{
    RDCU_AUGL *g = Of(a);
    g->Func.Stop(g->Func.Context, dir);
}

static u32 GlPos(struct adev *a, int dir)
{
    return Of(a)->Pos[dir];
}

static void GlSetVol(struct adev *a, int ctl, u32 lr)
{
    RDCU_AUGL *g = Of(a);
    /* the master is the engine's, in its mix, unless the function has its own */
    if (ctl == MX_MASTER && !a->hwvol) return;
    if (g->Func.SetVolume) g->Func.SetVolume(g->Func.Context, ctl, lr);
}

static void GlSetSrc(struct adev *a, int src)
{
    RDCU_AUGL *g = Of(a);
    if (g->Func.SelectInput) g->Func.SelectInput(g->Func.Context, src);
}

static int GlMidi(struct adev *a, const u8 *msg, int len)
{
    RDCU_AUGL *g = Of(a);
    return g->Func.MidiOut ? g->Func.MidiOut(g->Func.Context, msg, len) : 2;
}

int RdcuAuGlAttach(RDCU_AUGL *g, const RDCU_AUGL_INFO *info, const RDCU_AUGL_FUNC *func)
{
    struct adev *a = &g->Dev;
    int i, d, again;
    if (!info->Rate[0] && !info->Rate[1]) return -1;
    /* attached before and detached: the engine still holds the device and gives it its number
       and its settings again (adev_register), so those stay; the rest is made again */
    for (i = 0; i < MAXADEV && adev_get(i) != a; i++) ;
    again = i < MAXADEV;
    if (!again) {
        aeng_set(g, 0, sizeof(*g));
    } else {
        a->caps = 0;
        a->midiout = 0;
        aeng_set(&a->out, 0, sizeof(a->out));
        aeng_set(&a->in, 0, sizeof(a->in));
        aeng_set(a->name, 0, sizeof(a->name));
        g->Pos[0] = g->Pos[1] = 0;
    }
    g->Func = *func;
    g->Ops.start = GlStart;
    g->Ops.stop = GlStop;
    g->Ops.pos = GlPos;
    g->Ops.set_vol = GlSetVol;
    g->Ops.set_src = GlSetSrc;
    g->Ops.midi = GlMidi;
    a->ops = &g->Ops;
    a->priv = g;
    a->type = AT_USB;
    a->vid = info->Vid;
    a->pid = info->Pid;
    for (i = 0; info->Name && info->Name[i] && i < (int)sizeof(a->name) - 1; i++) a->name[i] = info->Name[i];
    for (d = 0; d < 2; d++) {
        struct ahw *h = d ? &a->in : &a->out;
        if (!info->Rate[d]) continue;
        h->buf = g->Ring[d];
        h->size = RDCU_AUGL_RING;
        h->period = RDCU_AUGL_PERIOD;
        h->rate = info->Rate[d];
        h->noflush = 1;             /* the rings are the CPU's: no device reads them by DMA */
        h->present = 1;
        a->caps |= d ? WINAC_IN : WINAC_OUT;
    }
    a->insrcs = (u8)(info->Rate[1] ? info->InSources : 0);
    if (!again || !(a->insrc & a->insrcs)) a->insrc = (u8)(info->InSource & a->insrcs);
    a->hwvol = info->HwVolume;
    if (info->MidiOut) {
        a->midiout = 1;
        a->caps |= WINAC_MIDI;
    }
    a->irq = 0xFF;
    a->loc = 0xFFFF;
    /* the engine adds the synthesizer at the first registration only */
    if (again && (a->caps & WINAC_OUT)) a->caps |= WINAC_SYNTH;
    return adev_register(a);
}

void RdcuAuGlDetach(RDCU_AUGL *g)
{
    aeng_remove(&g->Dev);
}

void RdcuAuGlFailed(RDCU_AUGL *g, int dir)
{
    struct ahw *h = dir ? &g->Dev.in : &g->Dev.out;

    h->running = 0;
}

void RdcuAuGlResumed(RDCU_AUGL *g, int dir)
{
    struct ahw *h = dir ? &g->Dev.in : &g->Dev.out;

    /* As in hw_start, discard the old ring and start position accounting
       from zero. The USB start already queued silence, so the engine can
       fill the ring from the first frame without reserving a silent lead. */
    aeng_set(h->buf, 0, h->size);
    g->Pos[dir] = 0;
    h->fill = h->hwtotal = h->lastpos = h->zeroed = 0;
    h->running = 1;
}

void RdcuAuGlFill(RDCU_AUGL *g, s16 *frames, u32 n)
{
    const u8 *ring = g->Ring[0];
    u32 pos = g->Pos[0], i;
    if (!g->Dev.out.running) {
        for (i = 0; i < n * 2; i++) frames[i] = 0;
        return;
    }
    for (i = 0; i < n; i++) {
        const u8 *f = ring + pos;
        frames[i * 2] = (s16)(f[0] | f[1] << 8);
        frames[i * 2 + 1] = (s16)(f[2] | f[3] << 8);
        pos = (pos + 4) % RDCU_AUGL_RING;
    }
    g->Pos[0] = pos;
}

void RdcuAuGlData(RDCU_AUGL *g, const s16 *frames, u32 n)
{
    u8 *ring = g->Ring[1];
    u32 pos = g->Pos[1], i;
    if (!g->Dev.in.running) return;
    for (i = 0; i < n; i++) {
        u8 *f = ring + pos;
        f[0] = (u8)frames[i * 2];
        f[1] = (u8)((u32)(s32)frames[i * 2] >> 8);
        f[2] = (u8)frames[i * 2 + 1];
        f[3] = (u8)((u32)(s32)frames[i * 2 + 1] >> 8);
        pos = (pos + 4) % RDCU_AUGL_RING;
    }
    g->Pos[1] = pos;
}
