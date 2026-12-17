/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * The DOS host's USB MIDI bridge (design record 0105, section 4).
 */
#include "rdcuaumb.h"

#define MB_RETRY_MS 1000UL

static struct adevops MbDetachedOps;

/* Deferred or work. The core can notify inside a drain, including when
   it gives up on the pipe. The public work entry owns the queued bytes. */
static void MbNotify(PVOID context)
{
    ((RDCU_AUMB_PORT *)context)->DrainOwed = TRUE;
}

/* Serialized with the sound engine. RdcuMdWrite can take only a prefix;
   keep the remainder contiguous so a later write sees it in order. */
static ULONG MbDrain(RDCU_AUMB_PORT *p)
{
    RDCUCL_STATUS st;
    ULONG used, i;

    if (p->Gone || p->ReviveOwed)
        return 0;
    st = RdcuMdWrite(p->Midi, p->Index, p->Queue, p->Queued, &used);
    if (st == RDCUCL_E_GONE) {
        /* A dead pipe and a removed device give the same write status.
           Only RUN can distinguish them. */
        p->ReviveOwed = TRUE;
        p->FailedAt = aeng_ms();
    } else if (st == RDCUCL_OK && used != 0) {
        p->Queued -= used;
        for (i = 0; i < p->Queued; i++)
            p->Queue[i] = p->Queue[i + used];
    }
    return st == RDCUCL_OK ? used : 0;
}

/* Sound engine operations: serialized, never wait. */
static int MbMidi(struct adev *a, const u8 *msg, int len)
{
    RDCU_AUMB_PORT *p = (RDCU_AUMB_PORT *)a->priv;
    ULONG i, n;

    if (p->Gone || len < 0 || len > RDCU_AUMB_QUEUE)
        return 2;
    (void)MbDrain(p);
    n = (ULONG)len;
    if (n > RDCU_AUMB_QUEUE - p->Queued)
        return 1;
    for (i = 0; i < n; i++)
        p->Queue[p->Queued + i] = msg[i];
    p->Queued += n;
    (void)MbDrain(p);
    return 0;
}

static int MbMidiIn(struct adev *a, u8 *buf, int max, int cmd)
{
    RDCU_AUMB_PORT *p = (RDCU_AUMB_PORT *)a->priv;
    ULONG used;

    if (a->gone)
        return -1;
    if (cmd == 1 || cmd == 2) {
        p->InWanted = (BOOLEAN)(cmd == 1);
        return 0;
    }
    if (cmd != 0 || !p->InWanted || !p->InRunning || max < 0)
        return -1;
    return RdcuMdRead(p->Midi, p->Index, buf, (ULONG)max, &used) == RDCUCL_OK ? (int)used : -1;
}

/* Work context. STOP and unbind are both needed even if a RUN failed. */
static void MbStop(RDCU_AUMB_PORT *p, BOOLEAN input)
{
    (void)RdcuMdSetState(p->Midi, input, p->Index, RDCUMD_STOP);
    (void)RdcuMdBind(p->Midi, input, p->Index, NULL, NULL);
}

static RDCUCL_STATUS MbRun(RDCU_AUMB_PORT *p, BOOLEAN input)
{
    RDCUCL_STATUS st;

    st = RdcuMdBind(p->Midi, input, p->Index, MbNotify, p);
    if (st == RDCUCL_OK)
        st = RdcuMdSetState(p->Midi, input, p->Index, RDCUMD_RUN);
    if (st != RDCUCL_OK)
        MbStop(p, input);
    return st;
}

static void MbName(struct adev *a, RDCUCL_INST *midi, ULONG port, const char *fallback)
{
    unsigned short name[32];
    ULONG i;

    aeng_set(a->name, 0, sizeof(a->name));
    if (RdcuMdGetName(midi, port, name)) {
        for (i = 0; name[i] != 0; i++)
            a->name[i] = (char)(name[i] > 0x7E ? '?' : name[i]);
    } else if (fallback != NULL) {
        for (i = 0; i < sizeof(a->name) - 1 && fallback[i] != 0; i++)
            a->name[i] = (char)((UCHAR)fallback[i] > 0x7E ? '?' : fallback[i]);
    }
}

RDCUCL_STATUS RdcuAuMbAttach(RDCU_AUMB *mb, RDCUCL_INST *midi,
                            const char *name, USHORT vid, USHORT pid,
                            int *first, int *count)
{
    RDCUMD_INFO info;
    RDCUCL_STATUS st;
    ULONG i;
    int n, slot;

    if (mb == NULL || midi == NULL || first == NULL || count == NULL)
        return RDCUCL_E_PARAM;
    *first = -1;
    *count = 0;
    RdcuMdGetInfo(midi, &info);
    if (info.Names == 0)
        return RDCUCL_E_NOT_SUPPLIED;
    for (i = 0; i < RDCU_AUMB_PORTS; i++)
        mb->Port[i].Attached = FALSE;
    for (i = 0; i < info.Names && i < RDCU_AUMB_PORTS; i++) {
        RDCU_AUMB_PORT *p = &mb->Port[i];
        struct adev *a = &p->Dev;
        /* The core translates UMP to and from the same MIDI byte stream.
           Its function-block masks can leave one direction absent. */
        BOOLEAN input = (BOOLEAN)(info.Ump ? (info.InputMask & (1UL << i)) != 0 : i < info.Inputs);
        BOOLEAN output = (BOOLEAN)(info.Ump ? (info.OutputMask & (1UL << i)) != 0 : i < info.Outputs);

        if (!input && !output)
            continue;

        /* An omitted pair must not open or bind its output. A slot still
           owned by this pair at detach is available to it again. */
        for (slot = 0; slot < MAXADEV; slot++)
            if (adev_get(slot) == NULL || adev_get(slot) == a)
                break;
        if (slot == MAXADEV) {
            (void)RdcuClLogLine("USB MIDI port pair omitted: sound engine device limit");
            continue;
        }
        /* The engine retains Dev after detach. Keep its gone flag and
           saved settings until registration brings it back. */
        if (adev_get(slot) == NULL)
            aeng_set(a, 0, sizeof(*a));
        aeng_set((UCHAR *)p + sizeof(*a), 0, sizeof(*p) - sizeof(*a));
        p->Midi = midi;
        p->Index = i;
        p->Input = input;
        p->Output = output;
        if (p->Output) {
            st = MbRun(p, FALSE);
            if (st != RDCUCL_OK) {
                p->Midi = NULL;
                RdcuAuMbDetach(mb);
                *first = -1;
                *count = 0;
                return st;
            }
        }
        a->ops = &MbDetachedOps;
        a->type = AT_USB;
        a->vid = vid;
        a->pid = pid;
        a->irq = 0xFF;
        a->loc = 0xFFFF;
        a->midiout = p->Output;
        a->caps = (u8)((p->Output ? WINAC_MIDI : 0) | (p->Input ? WINAC_MIDIIN : 0));
        MbName(a, midi, i, name);
        n = adev_register(a);
        if (n < 0) {
            if (p->Output)
                MbStop(p, FALSE);
            p->Midi = NULL;
            (void)RdcuClLogLine("USB MIDI port pair omitted: sound engine device limit");
            continue;
        }
        p->Ops.midi = p->Output ? MbMidi : NULL;
        p->Ops.midiin = p->Input ? MbMidiIn : NULL;
        a->priv = p;
        a->ops = &p->Ops;
        a->index = n;
        p->Attached = TRUE;
        if (*first < 0)
            *first = n;
        (*count)++;
    }
    if (i < info.Names)
        (void)RdcuClLogLine("USB MIDI port pairs omitted: bridge port limit");
    return *count != 0 ? RDCUCL_OK : RDCUCL_E_BUSY;
}

ULONG RdcuAuMbWork(RDCU_AUMB *mb)
{
    ULONG i, elapsed, used, wait = 0xFFFFFFFFUL;
    RDCUCL_STATUS st;

    for (i = 0; i < RDCU_AUMB_PORTS; i++) {
        RDCU_AUMB_PORT *p = &mb->Port[i];
        BOOLEAN notified, removed;

        if (!p->Attached)
            continue;
        notified = p->DrainOwed;
        p->DrainOwed = FALSE;
        if (p->InWanted && !p->InRunning) {
            p->InRunning = (BOOLEAN)(MbRun(p, TRUE) == RDCUCL_OK);
            if (!p->InRunning)
                p->InWanted = FALSE;
        } else if (!p->InWanted && p->InRunning) {
            MbStop(p, TRUE);
            p->InRunning = FALSE;
        }
        if (!p->Output || p->Gone)
            continue;
        if (p->ReviveOwed && aeng_ms() - p->FailedAt >= MB_RETRY_MS) {
            st = MbRun(p, FALSE);
            removed = (BOOLEAN)(st == RDCUCL_E_GONE);
            /* RUN can succeed without reviving a kept or closed pipe. */
            if (st == RDCUCL_OK)
                st = RdcuMdWrite(p->Midi, p->Index, p->Queue, 0, &used);
            if (st == RDCUCL_OK) {
                p->ReviveOwed = FALSE;
                p->Revives = 0;
            } else if (removed || ++p->Revives >= RDCU_AUMB_REVIVES) {
                p->Gone = TRUE;
                p->ReviveOwed = FALSE;
                p->Queued = 0;
                continue;
            } else {
                p->FailedAt = aeng_ms();
            }
        }
        used = MbDrain(p);
        if (p->ReviveOwed) {
            elapsed = aeng_ms() - p->FailedAt;
            elapsed = elapsed < MB_RETRY_MS ? MB_RETRY_MS - elapsed : 0;
            if (elapsed < wait)
                wait = elapsed;
        } else if (notified || p->DrainOwed || used != 0) {
            wait = 0;
        } else if (p->Queued != 0 && RDCU_AUMB_POLL_MS < wait) {
            wait = RDCU_AUMB_POLL_MS;
        }
    }
    return wait;
}

void RdcuAuMbDetach(RDCU_AUMB *mb)
{
    ULONG i;

    for (i = 0; i < RDCU_AUMB_PORTS; i++) {
        RDCU_AUMB_PORT *p = &mb->Port[i];

        if (!p->Attached)
            continue;
        p->Queued = 0;
        if (p->Input)
            MbStop(p, TRUE);
        if (p->Output)
            MbStop(p, FALSE);
        aeng_remove(&p->Dev);
        p->Dev.ops = &MbDetachedOps;
        p->Dev.priv = NULL;
        p->Midi = NULL;
        p->Attached = FALSE;
    }
}
