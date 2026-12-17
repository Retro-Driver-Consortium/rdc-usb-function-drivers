/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Copyright (C) 2026 Yeo Kheng Meng
 *
 * rdcuaucl.c - the audio core's class table (rdcuaucl.h; design record
 * 0043, section 11; roadmap task 7.10, its second step). The second
 * copyright line is of usb-wdm-free's uacusb.c, whose start order (the
 * clock, the alternate, a 1.0 endpoint's rate, then the stream) and class
 * requests the table follows (docs/legal-provenance.md); every decision
 * is an arrived module's (rdcuaudv.h, rdcuaupl.h, rdcuauck.h, rdcuaupc.h)
 * or the stream engine's (rdcuaues.h).
 *
 * The instance's state is touched by its work entries one at a time
 * (Attach, Work, Detach, Suspend, Resume and the upward calls, which the
 * host runs as work entries). A peer's device reset runs the reset entries
 * beside them (rdcuclen.h), so the two are kept apart: every work entry's
 * calls on the engines and the device run in the instance's section,
 * which waits while a reset runs, and ResetBegin waits for a section
 * running to end before it marks the running streams halted; what they
 * share (Resetting, Section, Ended, each slot's Running and Halted) is
 * under the instance's lock (record 0043, section 11.5).
 */

#include "rdcuaucl.h"
#include "rdcuauck.h"
#include "rdcuaupl.h"
#include "rdcuaupc.h"
#include "rdcuaud3.h"
#include "rdcuaucm.h"

/* One streaming interface of the function. */
typedef struct AuSlot {
    RDCUAU_ES          *Es;             /* allocated at its first start; NULL never started */
    UAC_PACE_ALT        Alt;            /* the pacing's state of the interface's alternate */
    UAC_CLOCK_PATH      Path;           /* the clock claimed while Claimed */
    ULONG               Rate;
    RDCUAU_CL_START     Start;          /* what the running stream was asked */
    BOOLEAN             Given;          /* the interface is one the host gave this core */
    BOOLEAN             Running;        /* under the lock: an engine started and not yet stopped */
    BOOLEAN             Halted;         /* under the lock: running when a reset began; its pipes the reset's */
    BOOLEAN             Claimed;
} AU_SLOT;

struct RdcuClInst {
    RDCUCL_HOST        *Host;
    RDCUCL_DEV         *Dev;
    const UCHAR        *Config;
    ULONG               ConfigLength;
    ULONG               HighSpeed;
    UAC_DESC           *Desc;
    UAC3_WORK          *Uac3;          /* owns Desc->Bytes until detach */
    UAC_CLOCKS          Clocks;
    UAC_CLOCK_WALK      Walk;
    UAC_PACE            Pace;
    AU_MIXER           *Mixer;
    RDCUAU_CL_INFO      Info;
    ULONG               QueueMs;
    ULONG               Loss;
    ULONG               Grow;
    AU_SLOT            *Slot;           /* one an interface of the function, by number - First */
    ULONG               Slots;
    ULONG               Held;           /* engines whose memory a kept transfer holds: never freed */
    RDCUCL_STATUS       LastCtl;        /* the last class request's failure */
    BOOLEAN             CtlEndpoint;    /* the request hook's recipient: the endpoint, else the AudioControl interface */
    BOOLEAN             Gone;           /* the device left: no start from now */
    BOOLEAN             Suspended;      /* between Suspend and Resume: nothing sent */
    BOOLEAN             Resetting;      /* under the lock: a device reset runs (ResetBegin to ResetEnd) */
    BOOLEAN             Section;        /* under the lock: a work entry's section runs */
    BOOLEAN             Reserved[2];
    ULONG               Ended;          /* under the lock: resets ended */
    ULONG               AltSeq;         /* the resets whose end has been taken (AuAfterReset) */
};

static const RDCUCL_MATCH AuMatch[] = {
    { RDCUCL_MATCH_CLASS | RDCUCL_MATCH_SUBCLASS, 0x01, 0x01, 0, 0, 0, 0 }
};

const RDCUCL_SETTING RdcuAuClSettings[RDCUAU_CL_SETTINGS] = {
    /* outside the range the planner and the pacing bring a raw reading to
       its nearer end, as uac2's registry values are read */
    RDCUAU_CL_SETTING_ROWS
};

#define AU_NONE     0xFFFFFFFFUL

static void AuMixerInvalidate(RDCUCL_INST *inst);
static void AuMixerApply(RDCUCL_INST *inst);

/* ------------------------------------------------------------------ */
/* Small helpers                                                      */
/* ------------------------------------------------------------------ */

static void AuZero(PVOID p, ULONG n)
{
    UCHAR *b = (UCHAR *)p;

    while (n-- != 0)
        *b++ = 0;
}

/* The endpoint descriptor of address addr in interface iface's alternate
   alt (USB 2.0 9.6.5, 9.6.6), inside the configuration; NULL none.
   Context: any. Never waits. */
static const UCHAR *AuEndpoint(const UCHAR *b, ULONG size, ULONG iface, ULONG alt,
                               ULONG addr)
{
    ULONG off, end, n;
    BOOLEAN in = FALSE;

    if (size < 9)
        return NULL;
    end = (ULONG)b[2] | ((ULONG)b[3] << 8);
    if (end > size)
        end = size;
    for (off = b[0]; off + 2 <= end; off += n) {
        n = b[off];
        if (n < 2 || n > end - off)
            return NULL;
        if (b[off + 1] == 4 && n >= 9)
            in = (BOOLEAN)(b[off + 2] == iface && b[off + 3] == alt);
        else if (in && b[off + 1] == 5 && n >= 7 && b[off + 2] == addr)
            return b + off;
    }
    return NULL;
}

/* Whether interface number n is one the host gave this core. */
static BOOLEAN AuGiven(const RDCUCL_DEV_INFO *info, ULONG n)
{
    if (n >= 256)
        return FALSE;
    return (BOOLEAN)((info->InterfaceMask[n / 32] >> (n % 32)) & 1UL);
}

static RDCUCL_STATUS AuSetting(RDCUCL_INST *inst, ULONG index, ULONG *value)
{
    RDCUCL_STATUS st = RdcuClConfigGet(inst->Host, index, value);

    if (st != RDCUCL_OK)
        *value = RdcuAuClSettings[index].Default;
    return RDCUCL_OK;
}

/* ------------------------------------------------------------------ */
/* The device's class requests, under the pacing                      */
/* ------------------------------------------------------------------ */

/* rdcuauck.h's request hook: a class request to an entity of the
   AudioControl interface (USB Audio 2.0, 5.2.1; 1.0, 5.2.1.1), or with
   CtlEndpoint to the endpoint whose address is entity (1.0, 5.2.1.2),
   the requested channel (clock calls pass 0), through question 360: one request
   outstanding, a device that did not answer left alone.
   Context: work; lock not held. May wait. */
static int AuRequestChannel(void *context, UAC_BYTE entity, int input, UAC_BYTE request,
                     UAC_BYTE selector, unsigned char *bytes, unsigned int *length, UCHAR channel)
{
    RDCUCL_INST *inst = (RDCUCL_INST *)context;
    UCHAR setup[8];
    ULONG moved = 0;
    RDCUCL_STATUS st;

    switch (RdcuUacPaceBegin(&inst->Pace)) {
    case UAC_PACE_SEND:
        break;
    case UAC_PACE_SILENT:
        inst->LastCtl = RDCUCL_E_TIMEOUT;
        return -1;
    default:
        inst->LastCtl = RDCUCL_E_BUSY;
        return 0;
    }
    setup[0] = (UCHAR)((input ? 0x80 : 0x00) | 0x20 | (inst->CtlEndpoint ? 0x02 : 0x01));
    setup[1] = request;
    setup[2] = channel;
    setup[3] = selector;
    if (inst->CtlEndpoint) {
        setup[4] = entity;
        setup[5] = 0;
    } else {
        setup[4] = (UCHAR)inst->Info.Control;
        setup[5] = entity;
    }
    setup[6] = (UCHAR)*length;
    setup[7] = (UCHAR)(*length >> 8);
    st = RdcuClDevControl(inst->Dev, setup, bytes, (ULONG)*length, RDCUAU_CL_CONTROL_MS, &moved);
    if (st == RDCUCL_E_SHORT)
        st = RDCUCL_OK;
    RdcuUacPaceDone(&inst->Pace, st == RDCUCL_OK ? UAC_PACE_DONE
                                 : st == RDCUCL_E_TIMEOUT ? UAC_PACE_TIMEOUT : UAC_PACE_REFUSED);
    if (st == RDCUCL_OK) {
        *length = (unsigned int)moved;
        return 1;
    }
    inst->LastCtl = st;
    if (st == RDCUCL_E_GONE)
        inst->Gone = TRUE;
    /* a device that does not answer, or that left: nothing more asked by
       the call under way */
    return st == RDCUCL_E_TIMEOUT || st == RDCUCL_E_GONE || st == RDCUCL_E_CANCELLED ? -1 : 0;
}

static int AuRequest(void *context, UAC_BYTE entity, int input, UAC_BYTE request,
                     UAC_BYTE selector, unsigned char *bytes, unsigned int *length)
{
    return AuRequestChannel(context, entity, input, request, selector, bytes, length, 0);
}

/* A clock call's answer as the contract's. */
static RDCUCL_STATUS AuClockStatus(RDCUCL_INST *inst, int rc)
{
    switch (rc) {
    case UAC_OK:
        return RDCUCL_OK;
    case UAC_CLOCK_BUSY:
    case UAC_CLOCK_FULL:
        return RDCUCL_E_BUSY;
    case UAC_CLOCK_SILENT:
        if (inst->Gone)
            return RDCUCL_E_GONE;
        return inst->LastCtl == RDCUCL_E_CANCELLED ? RDCUCL_E_CANCELLED : RDCUCL_E_TIMEOUT;
    case UAC_CLOCK_IO:
        return inst->Gone ? RDCUCL_E_GONE : RDCUCL_E_IO;
    default:
        return RDCUCL_E_PARAM;
    }
}

/* SET_INTERFACE to the alternate before the stream, under the pacing, for
   a USB Audio 1.0 endpoint whose rate is set once the alternate is there
   (1.0, 5.2.3.2.3.1; uacusb.c's EndpointRate after SelectAlt). The
   alternate is then the pacing's, selected and not running, so that the
   engine's own select keeps it. As the engine's select (rdcuaues.c).
   Context: work; lock not held. May wait. */
static RDCUCL_STATUS AuPreSelect(RDCUCL_INST *inst, AU_SLOT *slot, ULONG iface, ULONG alt)
{
    unsigned long wait = 0;
    unsigned int a;
    RDCUCL_STATUS st;

    a = RdcuUacPaceAltStart(&slot->Alt, &inst->Pace, (unsigned int)alt, RdcuClClockMs(), &wait);
    if (a == UAC_ALT_WAIT) {
        if (RdcuClSleep(inst->Host, (ULONG)wait) == RDCUCL_WAIT_CANCELLED)
            return RDCUCL_E_CANCELLED;
        a = RdcuUacPaceAltStart(&slot->Alt, &inst->Pace, (unsigned int)alt, RdcuClClockMs(), &wait);
    }
    if (a == UAC_ALT_KEEP) {
        /* there already: AltStart marked it running, which the engine's
           own start does again */
        slot->Alt.Running = 0;
        return RDCUCL_OK;
    }
    if (a == UAC_ALT_NONE)
        return inst->Pace.Silent ? RDCUCL_E_TIMEOUT : RDCUCL_E_BUSY;
    if (a != UAC_ALT_SET)
        return RDCUCL_E_BUSY;
    switch (RdcuUacPaceBegin(&inst->Pace)) {
    case UAC_PACE_SEND:
        break;
    case UAC_PACE_SILENT:
        return RDCUCL_E_TIMEOUT;
    default:
        return RDCUCL_E_BUSY;
    }
    st = RdcuClIfSelect(inst->Dev, iface, alt);
    RdcuUacPaceDone(&inst->Pace, st == RDCUCL_OK ? UAC_PACE_DONE
                                 : st == RDCUCL_E_TIMEOUT ? UAC_PACE_TIMEOUT : UAC_PACE_REFUSED);
    if (st == RDCUCL_OK)
        RdcuUacPaceAltDone(&slot->Alt, (unsigned int)alt, 0, RdcuClClockMs());
    if (st == RDCUCL_E_GONE)
        inst->Gone = TRUE;
    return st;
}

/* ------------------------------------------------------------------ */
/* A stream's end                                                     */
/* ------------------------------------------------------------------ */

/* An engine that a kept transfer holds is left to the layer below for the
   rest of the run (the contract's rule): never started or freed again; the
   slot takes a new one at its next start. */
static void AuHold(RDCUCL_INST *inst, AU_SLOT *slot)
{
    if (slot->Es != NULL && slot->Es->Kept) {
        slot->Es = NULL;
        inst->Held++;
    }
}

/* Stops the slot's engine and releases its clock. gone: a device reset has
   closed its pipes. Answers RdcuAuEsStop's.
   Context: work; lock not held. May wait. */
static RDCUCL_STATUS AuStopSlot(RDCUCL_INST *inst, AU_SLOT *slot, BOOLEAN gone)
{
    RDCUCL_STATUS st = RDCUCL_OK;
    RDCUCL_TOKEN tok;

    if (slot->Es != NULL) {
        if (gone)
            RdcuAuEsForget(slot->Es);
        st = RdcuAuEsStop(slot->Es);
        if (st == RDCUCL_E_GONE)
            inst->Gone = TRUE;
    }
    tok = RdcuClLock(inst->Host);
    slot->Running = FALSE;
    RdcuClUnlock(inst->Host, tok);
    if (slot->Claimed) {
        RdcuUacClockRelease(&inst->Clocks, &slot->Path, (unsigned int)slot->Rate);
        slot->Claimed = FALSE;
    }
    AuHold(inst, slot);
    return st;
}

/* A stream the table ends itself (a suspend, a device reset) is told
   once, unless its engine has told its own end already.
   Context: work; lock not held. */
static void AuTell(AU_SLOT *slot, BOOLEAN told, RDCUCL_STATUS why)
{
    if (!told && slot->Start.Ended != NULL)
        slot->Start.Ended(slot->Start.Context, why);
}

/* After a device reset has ended (ResetEnd), what it left: the streams it
   halted stopped with their pipes forgotten, which the reset has drained
   and closed, and told; every alternate forgotten (the reset set the
   configuration again, every interface at alternate 0); once a reset.
   Called in the section, so no reset runs. Context: work; lock not held.
   May wait. */
static void AuAfterReset(RDCUCL_INST *inst)
{
    RDCUCL_TOKEN tok;
    BOOLEAN halted, told;
    ULONG ended, i;
    AU_SLOT *slot;

    tok = RdcuClLock(inst->Host);
    ended = inst->Ended;
    RdcuClUnlock(inst->Host, tok);
    if (ended == inst->AltSeq)
        return;
    for (i = 0; i < inst->Slots; i++) {
        slot = &inst->Slot[i];
        tok = RdcuClLock(inst->Host);
        halted = (BOOLEAN)(slot->Halted && slot->Running);
        slot->Halted = FALSE;
        RdcuClUnlock(inst->Host, tok);
        if (halted) {
            told = (BOOLEAN)(slot->Es->State == RDCUAU_ES_S_ENDED);
            (void)AuStopSlot(inst, slot, TRUE);
            AuTell(slot, told, RDCUCL_E_CANCELLED);
        }
        RdcuUacPaceAltInit(&slot->Alt);
    }
    AuMixerInvalidate(inst);
    inst->AltSeq = ended;
}

/* The instance's section (section 11.5): a work entry's calls on the
   engines and the device never run beside a device reset. Waits while a
   reset runs, then holds the section, which a reset begun meanwhile waits
   for in ResetBegin; then takes what an ended reset left.
   RDCUCL_E_CANCELLED: the instance is being detached and the reset still
   runs. Context: work; lock not held. May wait. */
static RDCUCL_STATUS AuEnter(RDCUCL_INST *inst)
{
    RDCUCL_TOKEN tok;
    BOOLEAN resetting;

    for (;;) {
        tok = RdcuClLock(inst->Host);
        resetting = inst->Resetting;
        if (!resetting)
            inst->Section = TRUE;
        RdcuClUnlock(inst->Host, tok);
        if (!resetting)
            break;
        if (RdcuClSleep(inst->Host, 1) == RDCUCL_WAIT_CANCELLED)
            return RDCUCL_E_CANCELLED;
    }
    AuAfterReset(inst);
    return RDCUCL_OK;
}

static void AuLeave(RDCUCL_INST *inst)
{
    RDCUCL_TOKEN tok = RdcuClLock(inst->Host);

    inst->Section = FALSE;
    RdcuClUnlock(inst->Host, tok);
}

/* A wait on this executor must keep both directions moving. The original
   level engine's delay ran beside its USB worker; here that worker is us.
   No mixer recursion, alternate release or reset section is entered. */
static int AuMixerWait(RDCUCL_INST *inst, ULONG ms)
{
    ULONG n;
    while (ms-- != 0) {
        for (n = 0; n < inst->Slots; n++)
            if (inst->Slot[n].Running && inst->Slot[n].Es != NULL &&
                inst->Slot[n].Es->State == RDCUAU_ES_S_RUN)
                (void)RdcuAuEsWork(inst->Slot[n].Es);
        if (RdcuClSleep(inst->Host, 1) == RDCUCL_WAIT_CANCELLED) return 0;
    }
    return 1;
}

/* Mixer hook: the level engine uses nonnegative success, negative failure.
   Feature writes are serialized and bounded per unit. Desired-state SETs
   are coalesced before this hook is reached by Work. */
static long AuFeature(void *context, UAC_BYTE unit, unsigned long selector,
                       unsigned long channel, int read, unsigned long attribute,
                       void *bytes, unsigned long size, unsigned long *got)
{
    RDCUCL_INST *inst = (RDCUCL_INST *)context;
    ULONG elapsed, wait, sent;
    unsigned int n = (unsigned int)size;
    UCHAR req, sel = (UCHAR)selector;
    int rc, is_selector;

    if (inst->Gone || inst->Suspended) return -1;
    is_selector = inst->Desc->Entity[unit] != 0 &&
        inst->Desc->Bytes[inst->Desc->Entity[unit] + 2] == 5;
    if (!read && !is_selector) {
        elapsed = RdcuClClockMs() - inst->Pace.SentAt[unit];
        if (inst->Pace.Written[unit] && elapsed < inst->Pace.Settings.WriteMs) {
            wait = inst->Pace.Settings.WriteMs - elapsed;
            if (!AuMixerWait(inst, wait)) {
                inst->LastCtl = RDCUCL_E_CANCELLED;
                return -1;
            }
        }
    }
    req = (UCHAR)attribute;
    if (inst->Info.Version == 1) {
        if (read) req |= 0x80;
        if (is_selector) sel = 0; /* ADC-1 5.2.2.3: wValue zero */
    }
    inst->CtlEndpoint = FALSE;
    sent = inst->Pace.Sent;
    rc = AuRequestChannel(inst, unit, read, req, sel, (unsigned char *)bytes, &n, (UCHAR)channel);
    if (!read && !is_selector && inst->Pace.Sent != sent) {
        inst->Pace.Written[unit] = 1;
        inst->Pace.SentAt[unit] = RdcuClClockMs();
    }
    if (rc != 1 || (got == NULL && n != size)) {
        if (rc == 1) inst->LastCtl = RDCUCL_E_SHORT;
        return -1;
    }
    if (got != NULL) *got = n;
    return 0;
}

static int AuLevelReady(void *p)
{
    RDCUCL_INST *i = (RDCUCL_INST *)p;
    return !i->Suspended && !i->Gone;
}
static int AuLevelRunning(void *p)
{
    RDCUCL_INST *i = (RDCUCL_INST *)p;
    ULONG n;
    for (n = 0; n < i->Slots; n++)
        if (i->Slot[n].Running && !i->Slot[n].Start.Capture) return 1;
    return 0;
}
static int AuLevelRemoved(void *p) { return ((RDCUCL_INST *)p)->Gone; }
static void AuLevelNoLock(void *p) { (void)p; } /* executor serialization */
static void AuLevelDelay(void *p)
{
    RDCUCL_INST *i = (RDCUCL_INST *)p;
    ULONG n, ms = 40, span;
    for (n = 0; n < i->Slots; n++) {
        AU_SLOT *s = &i->Slot[n];
        if (!s->Running || s->Start.Capture || s->Es == NULL) continue;
        span = (s->Es->QueueMax * s->Es->Stats.SpanUs + 999) / 1000 + 2;
        if (span > ms) ms = span;
    }
    (void)AuMixerWait(i, ms);
}
static void AuLevelPublish(void *p, long *to, const unsigned long *gain)
{
    ULONG n;
    (void)p;
    for (n = 0; n < UAC_VOL_CHANNELS; n++) to[n] = (long)gain[n];
}
static unsigned long AuLevelDword(void *p, const char *name)
{ (void)p; (void)name; return 0; }
static int AuLevelGetSaved(void *p, int pair, void *b, unsigned long n)
{ (void)p; (void)pair; (void)b; (void)n; return 0; }
static void AuLevelPutSaved(void *p, int pair, void *b, unsigned long n)
{ (void)p; (void)pair; (void)b; (void)n; }
static void AuLevelDiag(void *p, void *b, unsigned long n)
{ (void)p; (void)b; (void)n; }
static int AuLevelTaken(void *p, UAC_BYTE u) { (void)p; (void)u; return 0; }

static void AuMixerInvalidate(RDCUCL_INST *inst)
{
    AU_MIXER *m = inst->Mixer;
    unsigned int s;
    if (m == NULL) return;
    RdcuUacLevelPowerDown(&m->Render);
    m->Selected = 0;
    m->RestoreSource = m->OwnedSource;
    for (s = 0; s < UAC_CAP_SOURCES; s++) m->Source[s].Dirty = m->Source[s].Owned;
    m->Pending = 1;
}

static unsigned int AuMixerSource(RDCUCL_INST *inst)
{
    AU_MIXER *m = inst->Mixer;
    UAC_BYTE pos[256], b;
    unsigned int n;
    if (!m->Graph.Chooser) return 1;
    AuZero(pos, sizeof(pos));
    for (n = 0; n < m->Graph.SelectorCount; n++) {
        b = 0;
        if (AuFeature(inst, m->Graph.Selector[n], 1, 0, 1, UAC_CTL_CUR, &b, 1, NULL) < 0)
            return 0;
        pos[m->Graph.Selector[n]] = b;
    }
    return RdcuUacCapConfirmed(&m->Graph, pos);
}

/* All storage is heap-owned. CapClaims reserves render controls before
   capture and keeps source-local controls from changing another line. */
static RDCUCL_STATUS AuMixerPrepare(RDCUCL_INST *inst, const ULONG *terminal,
                                    const ULONG *channels, RDCUAU_CL_MIXER *caps)
{
    AU_MIXER *m;
    UAC_CAP_ENDPOINT ep[2];
    UAC_CAP_CONTROL controls[2 * UAC_VOL_SLOTS];
    UAC_LEVEL_OPS *o;
    unsigned int s, n, k, c, count, mode, unit, extra;
    if (inst->Mixer != NULL) { *caps = inst->Mixer->Caps; return RDCUCL_OK; }
    m = (AU_MIXER *)RdcuClMemAlloc(sizeof(*m));
    if (m == NULL) return RDCUCL_E_NOMEM;
    AuZero(m, sizeof(*m));
    inst->Mixer = m;
    o = &m->Ops;
    o->Context = inst; o->Feature = AuFeature; o->Ready = AuLevelReady;
    o->Running = AuLevelRunning; o->Removed = AuLevelRemoved;
    o->Delay40 = AuLevelDelay; o->Lock = o->Unlock = AuLevelNoLock;
    o->Publish = AuLevelPublish; o->GetDword = AuLevelDword;
    o->GetValue = AuLevelGetSaved; o->PutValue = AuLevelPutSaved;
    o->PutDiag = AuLevelDiag; o->Taken = AuLevelTaken;
    RdcuUacLevelSetup(&m->Render, o, 0, inst->Desc, terminal[0] != 0,
                      channels[0], (unsigned int)terminal[0]);
    m->Caps.Channels[0] = m->Render.Channels;
    m->Caps.Volume[0] = m->Caps.Mute[0] = m->Render.Present != 0;
    m->Caps.Channels[1] = channels[1] > UAC_VOL_CHANNELS ? UAC_VOL_CHANNELS : channels[1];
    AuZero(ep, sizeof(ep));
    count = 0;
    for (k = 0; k < 2; k++) {
        mode = k ? m->Render.Map.VolumeMode : m->Render.Map.MuteMode;
        unit = k ? m->Render.Map.VolumeUnit : m->Render.Map.MuteUnit;
        extra = k ? m->Render.Map.VolumeExtra : m->Render.Map.MuteExtra;
        c = k ? m->Render.Map.VolumeChannels : m->Render.Map.MuteChannels;
        for (n = 0; n < UAC_VOL_SLOTS; n++) {
            UAC_CAP_CONTROL ctl;
            ctl.Entity = (UAC_BYTE)unit; ctl.Selector = (UAC_BYTE)(k + 1); ctl.Channel = (UAC_BYTE)n;
            if ((mode == UAC_VOL_MASTER && n == 0) || (mode == UAC_VOL_CHANNEL && n && n <= c))
                controls[count++] = ctl;
            else if (mode == UAC_VOL_MASTER && n && (extra & (1u << (n - 1))))
                controls[count++] = ctl;
        }
    }
    ep[0].Channels = (unsigned int)m->Render.Channels;
    ep[0].Level = controls; ep[0].LevelCount = count;

    ep[1].Capture = 1; ep[1].Channels = (unsigned int)m->Caps.Channels[1];
    if (terminal[1]) {
        (void)RdcuUacCapBuild(inst->Desc, (unsigned int)terminal[1], &m->Graph);
        ep[1].Graph = &m->Graph;
    }
    RdcuUacCapClaims(inst->Desc, ep, 2, &m->Claims);
    m->Capture.Feature = AuFeature; m->Capture.Context = inst;
    m->Capture.Claims = &m->Claims; m->Capture.Holder = 1;
    m->Caps.Sources = m->Graph.SourceCount;
    m->Caps.Volume[1] = m->Caps.Mute[1] = terminal[1] != 0;
    count = m->Graph.SourceCount ? m->Graph.SourceCount : 1;
    for (s = 0; s < count; s++) {
        AU_CAPTURE_LEVEL *l = &m->Source[s];
        RdcuUacCapPick(inst->Desc, &m->Graph, s + 1, (unsigned int)m->Caps.Channels[1],
                       &m->Claims, 1, &l->Map);
        if (!l->Map.VolumeMode) m->Caps.Volume[1] = 0;
        if (!l->Map.MuteMode) m->Caps.Mute[1] = 0;
        for (n = 0; n < UAC_VOL_SLOTS; n++)
            if (RdcuUacCapRange(&m->Capture, inst->Desc, &l->Map, n, &l->Range[n]))
                l->Have |= 1u << n;
        for (n = 0; n < UAC_VOL_SLOTS; n++)
            if (RdcuUacCapSlot(&l->Map, 0, n) && !(l->Have & (1u << n))) m->Caps.Volume[1] = 0;
        if (s < m->Graph.SourceCount) m->Caps.Type[s] = m->Graph.Source[s].Type;
    }
    m->Selected = AuMixerSource(inst);
    RdcuUacLevelApply(&m->Render);
    *caps = m->Caps;
    return inst->Gone ? RDCUCL_E_GONE : inst->Pace.Silent ? RDCUCL_E_TIMEOUT : RDCUCL_OK;
}

/* A single pass, no automatic retry loop on a refused device. Dirty state
   survives for the next explicit SET, resume, reset or stream start. */
static void AuMixerApply(RDCUCL_INST *inst)
{
    AU_MIXER *m = inst->Mixer;
    AU_CAPTURE_LEVEL *l;
    unsigned int asked, done, slot, expected;
    if (m == NULL || inst->Suspended || inst->Gone || !m->Pending) return;
    m->Pending = 0;
    inst->LastCtl = RDCUCL_OK;
    RdcuUacLevelApply(&m->Render);
    if (m->RestoreSource) {
        m->Selected = 0;
        if (RdcuUacCapSelect(&m->Capture, inst->Desc, &m->Graph, m->RestoreSource) != UAC_OK) {
            m->Failure = RDCUCL_E_IO;
            return;
        }
        m->Selected = m->RestoreSource; m->RestoreSource = 0;
    }
    if (!m->Selected) m->Selected = AuMixerSource(inst);
    if (m->Selected) {
        l = &m->Source[m->Selected - 1];
        if (l->Dirty & UAC_LEVEL_VOLUME) {
            expected = 0;
            for (slot = 0; slot < UAC_VOL_SLOTS; slot++)
                if (l->OwnedVolume & (1u << slot)) expected++;
            done = RdcuUacCapVolume(&m->Capture, &l->Map, l->Range, l->Have & l->OwnedVolume, l->Level,
                                    (unsigned int)m->Caps.Channels[1], &asked);
            if (done == expected) l->Dirty &= ~UAC_LEVEL_VOLUME;
        }
        if (l->Dirty & UAC_LEVEL_MUTE) {
            done = RdcuUacCapMute(&m->Capture, &l->Map, (int)l->Mute, &asked);
            if (done == asked) l->Dirty &= ~UAC_LEVEL_MUTE;
        }
    }
    m->Failure = inst->LastCtl;
}

RDCUCL_STATUS RdcuAuClMixerPrepare(RDCUCL_INST *inst, const ULONG *terminal,
                                  const ULONG *channels, RDCUAU_CL_MIXER *caps)
{
    RDCUCL_STATUS st;
    if (terminal == NULL || channels == NULL || caps == NULL ||
        terminal[0] > 255 || terminal[1] > 255 ||
        (terminal[0] && !channels[0]) || (terminal[1] && !channels[1])) return RDCUCL_E_PARAM;
    st = AuEnter(inst);
    if (st != RDCUCL_OK) return st;
    st = inst->Gone ? RDCUCL_E_GONE : inst->Suspended ? RDCUCL_E_REFUSED :
         inst->Pace.Silent ? RDCUCL_E_TIMEOUT : AuMixerPrepare(inst, terminal, channels, caps);
    AuLeave(inst);
    return st;
}

static RDCUCL_STATUS AuMixerCall(RDCUCL_INST *inst, ULONG capture, ULONG control,
                                LONG channel, ULONG set, LONG *value, UAC_VOL_RANGE *range)
{
    AU_MIXER *m = inst->Mixer;
    AU_CAPTURE_LEVEL *l;
    unsigned int s, n, slot, first, last, volume, asked;
    int v;
    long level = -2147483647L;
    if (m == NULL || capture > 1 || control < RDCUAU_CL_VOLUME || control > RDCUAU_CL_SOURCE)
        return RDCUCL_E_PARAM;
    if (inst->Gone) return RDCUCL_E_GONE;
    if (inst->Suspended) return RDCUCL_E_REFUSED;
    if (inst->Pace.Silent) return RDCUCL_E_TIMEOUT;
    if (control == RDCUAU_CL_SOURCE) {
        if (!capture || m->Caps.Sources < 2) return RDCUCL_E_NOT_SUPPLIED;
        if (set) {
            if (*value < 1 || (ULONG)*value > m->Caps.Sources) return RDCUCL_E_PARAM;
            m->Selected = 0;
            if (RdcuUacCapSelect(&m->Capture, inst->Desc, &m->Graph, (unsigned int)*value) != UAC_OK)
                return RDCUCL_E_IO;
            m->Selected = m->OwnedSource = (unsigned int)*value;
            m->Source[m->Selected - 1].Dirty |= m->Source[m->Selected - 1].Owned;
            m->RestoreSource = 0;
            m->Pending = 1;
            RdcuClWakeWork(inst->Host);
        } else {
            m->Selected = AuMixerSource(inst);
            if (!m->Selected) return RDCUCL_E_IO;
            *value = (LONG)m->Selected;
        }
        return RDCUCL_OK;
    }
    volume = control == RDCUAU_CL_VOLUME;
    if (!(volume ? m->Caps.Volume[capture] : m->Caps.Mute[capture])) return RDCUCL_E_NOT_SUPPLIED;
    if (channel < -1 || (channel >= 0 && (ULONG)channel >= m->Caps.Channels[capture])) return RDCUCL_E_PARAM;
    if (!capture) {
        if (set) {
            RdcuUacLevelSet(&m->Render, (int)volume, channel, *value);
            m->Pending = 1;
            RdcuClWakeWork(inst->Host);
        } else {
            *value = RdcuUacLevelGet(&m->Render, (int)volume, channel);
            if (volume && range != NULL) *range = *RdcuUacLevelKsRange(&m->Render, channel < 0 ? 0 : (ULONG)channel);
            if (m->Failure != RDCUCL_OK) return m->Failure;
        }
        return RDCUCL_OK;
    }
    s = AuMixerSource(inst);
    if (!s) return RDCUCL_E_IO;
    m->Selected = s;
    l = &m->Source[s - 1];
    first = channel < 0 ? 0 : (unsigned int)channel;
    last = channel < 0 ? (unsigned int)m->Caps.Channels[1] : first + 1;
    if (set) {
        if (volume && l->Map.VolumeMode == UAC_VOL_MASTER) {
            first = 0; last = (unsigned int)m->Caps.Channels[1];
        }
        if (volume)
            for (n = first; n < last; n++) {
                slot = l->Map.VolumeMode == UAC_VOL_MASTER ? 0 : n + 1;
                l->Level[n] = RdcuUacVolToKs(RdcuUacVolFromKs(*value, &l->Range[slot]));
                l->OwnedVolume |= 1u << slot;
            }
        else l->Mute = *value != 0;
        asked = volume ? UAC_LEVEL_VOLUME : UAC_LEVEL_MUTE;
        l->Owned |= asked; l->Dirty |= asked;
        m->Pending = 1;
        RdcuClWakeWork(inst->Host);
        return RDCUCL_OK;
    }
    for (n = first; n < last; n++) {
        slot = (volume ? l->Map.VolumeMode : l->Map.MuteMode) == UAC_VOL_MASTER ? 0 : n + 1;
        if (!RdcuUacCapRead(&m->Capture, &l->Map, !volume, slot, &v)) return RDCUCL_E_IO;
        if (volume && v == UAC_VOL_SILENCE) {
            if (l->Range[slot].KsMin > level) level = l->Range[slot].KsMin;
        } else if ((volume ? RdcuUacVolToKs(v) : v) > level) level = volume ? RdcuUacVolToKs(v) : v;
    }
    *value = level;
    if (volume && range != NULL) {
        slot = l->Map.VolumeMode == UAC_VOL_MASTER ? 0 : first + 1;
        *range = l->Range[slot];
    }
    return m->Failure;
}

RDCUCL_STATUS RdcuAuClMixer(RDCUCL_INST *inst, ULONG capture, ULONG control,
                           LONG channel, ULONG set, LONG *value, UAC_VOL_RANGE *range)
{
    RDCUCL_STATUS st;
    if (value == NULL) return RDCUCL_E_PARAM;
    st = AuEnter(inst);
    if (st != RDCUCL_OK) return st;
    st = AuMixerCall(inst, capture, control, channel, set, value, range);
    AuLeave(inst);
    return st;
}

BOOLEAN RdcuAuClHwVolume(RDCUCL_INST *inst)
{
    return (BOOLEAN)(inst->Mixer != NULL && inst->Mixer->Render.Map.VolumeMode != UAC_VOL_NONE);
}

void RdcuAuClGains(RDCUCL_INST *inst, unsigned long *gain)
{
    ULONG n;
    for (n = 0; n < UAC_VOL_CHANNELS; n++)
        gain[n] = inst->Mixer != NULL ? (unsigned long)inst->Mixer->Render.Gain[n] : UAC_VOL_UNITY;
}

/* ------------------------------------------------------------------ */
/* The entries                                                        */
/* ------------------------------------------------------------------ */

static void AuFree(RDCUCL_INST *inst)
{
    ULONG i;

    if (inst->Slot != NULL) {
        for (i = 0; i < inst->Slots; i++) {
            AuHold(inst, &inst->Slot[i]);
            RdcuClMemFree(inst->Slot[i].Es);
        }
        RdcuClMemFree(inst->Slot);
    }
    RdcuClMemFree(inst->Uac3);
    RdcuClMemFree(inst->Mixer);
    RdcuClMemFree(inst->Desc);
    RdcuClMemFree(inst);
}

/* rdcuaud3.h's cluster hook: GET HIGH_CAPABILITY_DESCRIPTOR of a cluster,
   through the device. The pacing is not up yet at the attach, and the open
   asks at most UAC3_CLUSTERS of them, each once.
   Context: work; lock not held. May wait. */
static int AuCluster(void *context, unsigned int id, unsigned char *bytes, unsigned int *length)
{
    RDCUCL_INST *inst = (RDCUCL_INST *)context;
    UCHAR setup[8];
    ULONG moved = 0;
    RDCUCL_STATUS st;

    RdcuUac3ClusterSetup(inst->Info.Control, id, *length, setup);
    st = RdcuClDevControl(inst->Dev, setup, bytes, (ULONG)*length, RDCUAU_CL_CONTROL_MS, &moved);
    if (st == RDCUCL_E_SHORT)
        st = RDCUCL_OK;
    if (st == RDCUCL_OK) {
        *length = (unsigned int)moved;
        return 1;
    }
    inst->LastCtl = st;
    if (st == RDCUCL_E_GONE)
        inst->Gone = TRUE;
    return st == RDCUCL_E_TIMEOUT || st == RDCUCL_E_GONE || st == RDCUCL_E_CANCELLED ? -1 : 0;
}

/* Context: work; lock not held. May wait. */
static RDCUCL_STATUS AuAttach(RDCUCL_HOST *host, RDCUCL_DEV *dev,
                              ULONG interface_number, RDCUCL_INST **out)
{
    RDCUCL_DEV_INFO info;
    RDCUCL_INST *inst;
    UAC1_DESC *work;
    UAC3_WORK *w3;
    UAC_PACE_SETTINGS pace;
    RDCUCL_STATUS st;
    ULONG v, i, raw;
    int rc;

    if ((RdcuClVersion() >> 16) != RDCUCL_CONTRACT_MAJOR)
        return RDCUCL_E_NOT_SUPPLIED;
    st = RdcuClDevInfo(dev, &info);
    if (st != RDCUCL_OK)
        return st;
    if (interface_number >= 256 || info.Config == NULL)
        return RDCUCL_E_PARAM;
    v = RdcuUacVersion(info.Config, (unsigned int)info.ConfigLength, (unsigned int)interface_number);
    if (v != 1 && v != 2 && v != 3)
        return RDCUCL_E_PARAM;
    /* USB Audio 3.0 is on by default. RdcUsbAudioUac3 = 0 disables it. */
    if (v == 3) {
        ULONG uac3 = 0;

        (void)RdcuClConfigGet(host, RDCUAU_CL_SET_UAC3, &uac3);
        if (!uac3)
            return RDCUCL_E_NOT_SUPPLIED;
    }
    inst = (RDCUCL_INST *)RdcuClMemAlloc(sizeof(*inst));
    if (inst == NULL)
        return RDCUCL_E_NOMEM;
    AuZero(inst, sizeof(*inst));
    inst->Desc = (UAC_DESC *)RdcuClMemAlloc(sizeof(UAC_DESC));
    work = (UAC1_DESC *)RdcuClMemAlloc(sizeof(UAC1_DESC));
    if (inst->Desc == NULL || work == NULL) {
        RdcuClMemFree(work);
        AuFree(inst);
        return RDCUCL_E_NOMEM;
    }
    inst->Host = host;
    inst->Dev = dev;
    inst->Config = info.Config;
    inst->ConfigLength = info.ConfigLength;
    inst->HighSpeed = (ULONG)(info.Speed >= RDCUCL_SPEED_HIGH);
    if (v == 3) {
        w3 = (UAC3_WORK *)RdcuClMemAlloc(sizeof(UAC3_WORK));
        if (w3 == NULL) {
            RdcuClMemFree(work);
            AuFree(inst);
            return RDCUCL_E_NOMEM;
        }
        inst->Info.Control = interface_number;      /* the cluster hook's wIndex */
        rc = RdcuUac3Open(info.Config, (unsigned int)info.ConfigLength, (unsigned int)interface_number,
                          AuCluster, inst, w3, inst->Desc);
        inst->Uac3 = w3;
    } else {
        rc = RdcuUacOpen(info.Config, (unsigned int)info.ConfigLength, (unsigned int)interface_number,
                         (int)inst->HighSpeed, work, inst->Desc);
    }
    RdcuClMemFree(work);
    if (rc != UAC_OK) {
        /* A cluster request that did not answer keeps the contract status it
           answered: gone, cancelled, else the timeout, taken before the
           instance is freed. */
        RDCUCL_STATUS fail = RDCUCL_E_PARAM;

        if (rc == UAC3_SILENT)
            fail = inst->Gone ? RDCUCL_E_GONE :
                inst->LastCtl == RDCUCL_E_CANCELLED ? RDCUCL_E_CANCELLED : RDCUCL_E_TIMEOUT;
        AuFree(inst);
        return fail;
    }
    inst->Info.Version = v;
    inst->Info.HighSpeed = inst->HighSpeed;
    inst->Info.Control = inst->Desc->Control;
    inst->Info.First = inst->Desc->First;
    inst->Info.Count = inst->Desc->Count;
    inst->Info.Faults = inst->Desc->Faults;
    inst->Info.Desc = inst->Desc;
    /* a slot for every interface from the first to the last that an
       alternate names: a 1.0 collection need not be consecutive */
    inst->Slots = inst->Desc->Count;
    for (i = 0; i < inst->Desc->AltCount; i++)
        if (inst->Desc->Alt[i].Interface >= inst->Desc->First &&
            (ULONG)inst->Desc->Alt[i].Interface - inst->Desc->First + 1 > inst->Slots)
            inst->Slots = (ULONG)inst->Desc->Alt[i].Interface - inst->Desc->First + 1;
    inst->Slot = (AU_SLOT *)RdcuClMemAlloc(inst->Slots * sizeof(AU_SLOT));
    if (inst->Slots == 0 || inst->Slot == NULL) {
        st = inst->Slots == 0 ? RDCUCL_E_PARAM : RDCUCL_E_NOMEM;
        AuFree(inst);
        return st;
    }
    AuZero(inst->Slot, inst->Slots * sizeof(AU_SLOT));
    for (i = 0; i < inst->Slots; i++) {
        RdcuUacPaceAltInit(&inst->Slot[i].Alt);
        inst->Slot[i].Given = AuGiven(&info, inst->Desc->First + i);
    }
    /* the settings (record 0043, section 8): the queue, the loss policy,
       the growth, the alternate's figures of question 360 */
    (void)AuSetting(inst, RDCUAU_CL_SET_QUEUE_MS, &inst->QueueMs);
    (void)AuSetting(inst, RDCUAU_CL_SET_LOSS, &inst->Loss);
    (void)AuSetting(inst, RDCUAU_CL_SET_GROW, &inst->Grow);
    pace.WriteMs = UAC_PACE_NONE;
    pace.PollMs = UAC_PACE_NONE;
    (void)AuSetting(inst, RDCUAU_CL_SET_HOLD_MS, &raw);
    pace.HoldMs = raw;
    (void)AuSetting(inst, RDCUAU_CL_SET_RELEASE_MS, &raw);
    pace.ReleaseMs = raw;
    RdcuUacPaceSettings(&pace);
    RdcuUacPaceInit(&inst->Pace, &pace);
    RdcuUacClockInit(&inst->Clocks, inst->Desc, AuRequest, inst);
    /* 1.0 and 2.0 ask nothing at attach; 3.0 has asked its clusters.
       A start asks for the clock and alternate it needs. */
    *out = inst;
    return RDCUCL_OK;
}

/* Every stream stopped, its pipes closed; nothing is selected (the device
   leaves, or the driver stops). A detach cannot wait for a device reset
   (its waits answer cancelled), and the contract has every transfer ended
   and the host's handle no longer used once it returns; so a detach
   beside a reset is the host's to keep away, as for every core (question
   1016). Should one meet a reset all the same, it leaves what is out to
   the reset's drains and holds the instance's memory, which the reset's
   entries still reach, as a kept transfer's is held; the host's own
   lifetime this cannot keep.
   Context: work; lock not held. May wait. */
static void AuDetach(RDCUCL_INST *inst)
{
    RDCUCL_TOKEN tok;
    BOOLEAN reset;
    ULONG i;

    tok = RdcuClLock(inst->Host);
    reset = inst->Resetting;
    if (!reset)
        inst->Section = TRUE;
    RdcuClUnlock(inst->Host, tok);
    if (reset)
        return;
    AuAfterReset(inst);
    /* a reset begun now waits for the section; the closes its gate
       refuses hold the engines' memory (rdcuaues.h) */
    for (i = 0; i < inst->Slots; i++)
        if (inst->Slot[i].Es != NULL)
            (void)AuStopSlot(inst, &inst->Slot[i], FALSE);
    tok = RdcuClLock(inst->Host);
    inst->Section = FALSE;
    reset = inst->Resetting;
    RdcuClUnlock(inst->Host, tok);
    if (!reset)
        AuFree(inst);
}

/* Context: work; lock not held. May wait. */
static ULONG AuWork(RDCUCL_INST *inst, ULONG *not_before)
{
    ULONG i, r, wait, next = AU_NONE;
    RDCUCL_STATUS st;
    AU_SLOT *slot;

    if (AuEnter(inst) != RDCUCL_OK)
        return RDCUCL_WORK_IDLE;
    AuMixerApply(inst);
    for (i = 0; i < inst->Slots; i++) {
        slot = &inst->Slot[i];
        if (slot->Es == NULL)
            continue;
        if (slot->Running) {
            r = RdcuAuEsWork(slot->Es);
            if (slot->Es->State == RDCUAU_ES_S_ENDED) {
                /* ended by itself, told: stopped here, the clock released,
                   the alternate's release owed below */
                (void)AuStopSlot(inst, slot, FALSE);
            } else if (r < next) {
                next = r;
            }
        }
        /* the pacing's release of the alternate (question 360), never
           while suspended: nothing is sent to a quiet device */
        if (!slot->Running && !inst->Suspended && slot->Es != NULL &&
            slot->Es->Alt == &slot->Alt && slot->Alt.Selected != 0) {
            wait = 0;
            st = RdcuAuEsRelease(slot->Es, &wait);
            if (st == RDCUCL_E_GONE)
                inst->Gone = TRUE;
            if (st == RDCUCL_OK && wait != 0 && wait < next)
                next = wait;
        }
    }
    AuLeave(inst);
    if (next == AU_NONE)
        return RDCUCL_WORK_IDLE;
    *not_before = RdcuClClockMs() + next;
    return RDCUCL_WORK_PASS_DONE;
}

/* A peer's device reset (rdcuclen.h), run beside this instance's work
   entries: from now no section begins; a section running is waited for,
   its calls answered by the reset's gate meanwhile; then every running
   stream is marked halted, its pipes the reset's to drain and close, and
   nothing else is touched. Waits a millisecond at a time. Once this
   instance's detach has begun its waits answer at once: the detach's
   section is not waited for, since what it does beside the reset is
   refused by the gate (a close refused holds the engine's memory) and the
   detach then holds the instance (AuDetach).
   Context: work; lock not held. May wait. */
static void AuResetBegin(RDCUCL_INST *inst)
{
    RDCUCL_TOKEN tok;
    BOOLEAN busy;
    ULONG i;

    tok = RdcuClLock(inst->Host);
    inst->Resetting = TRUE;
    RdcuClUnlock(inst->Host, tok);
    for (;;) {
        tok = RdcuClLock(inst->Host);
        busy = inst->Section;
        if (!busy)
            for (i = 0; i < inst->Slots; i++)
                inst->Slot[i].Halted = inst->Slot[i].Running;
        RdcuClUnlock(inst->Host, tok);
        if (!busy)
            break;
        if (RdcuClSleep(inst->Host, 1) == RDCUCL_WAIT_CANCELLED) {
            tok = RdcuClLock(inst->Host);
            for (i = 0; i < inst->Slots; i++)
                inst->Slot[i].Halted = inst->Slot[i].Running;
            RdcuClUnlock(inst->Host, tok);
            break;
        }
    }
}

/* Nothing is restarted: a stream the reset ended is told so by the next
   section and its host starts it again, as after a suspend. Resetting is
   cleared last, the wake asked before it under the lock: from then a
   detach may free the instance. Context: work; lock not held. Never
   waits. */
static void AuResetEnd(RDCUCL_INST *inst, RDCUCL_STATUS result)
{
    RDCUCL_HOST *host = inst->Host;
    RDCUCL_TOKEN tok = RdcuClLock(host);

    if (result == RDCUCL_E_GONE)
        inst->Gone = TRUE;
    inst->Ended++;
    RdcuClWakeWork(host);
    inst->Resetting = FALSE;
    RdcuClUnlock(host, tok);
}

/* Every stream stopped, each told RDCUCL_E_CANCELLED unless it had told
   its own end, the clocks released, and nothing sent until Resume:
   RDCUCL_SUSPEND_QUIET, never KEEP, since nothing here checks that a
   device kept across a re-initialization is the one it had (record 0033,
   question 649); 0 while a kept transfer's engine is held. A device reset
   running is waited out first (the section).
   Context: work; lock not held. May wait. */
static ULONG AuSuspend(RDCUCL_INST *inst)
{
    BOOLEAN quiet = TRUE, told;
    AU_SLOT *slot;
    ULONG i;

    if (AuEnter(inst) != RDCUCL_OK)
        return 0;
    inst->Suspended = TRUE;
    AuMixerInvalidate(inst);
    for (i = 0; i < inst->Slots; i++) {
        slot = &inst->Slot[i];
        if (!slot->Running)
            continue;
        told = (BOOLEAN)(slot->Es->State == RDCUAU_ES_S_ENDED);
        if (AuStopSlot(inst, slot, FALSE) == RDCUCL_E_KEPT)
            quiet = FALSE;
        AuTell(slot, told, RDCUCL_E_CANCELLED);
    }
    if (inst->Held != 0)
        quiet = FALSE;
    AuLeave(inst);
    return quiet ? RDCUCL_SUSPEND_QUIET : 0UL;
}

/* Starts nothing: a stream the suspend ended is started again by its host.
   SAME: the alternates as they were, a release owed still owed; any other
   hint, the device re-initialized: every alternate forgotten (at 0 again),
   so a start selects it afresh. RDCUCL_OK whatever the hint (record 0033,
   question 649). Context: work; lock not held. Never waits. */
static RDCUCL_STATUS AuResume(RDCUCL_INST *inst, ULONG hint)
{
    ULONG i;

    inst->Suspended = FALSE;
    if (hint != RDCUCL_RESUME_SAME)
        for (i = 0; i < inst->Slots; i++)
            RdcuUacPaceAltInit(&inst->Slot[i].Alt);
    RdcuClWakeWork(inst->Host);
    return RDCUCL_OK;
}

/* ------------------------------------------------------------------ */
/* The upward interface                                               */
/* ------------------------------------------------------------------ */

void RdcuAuClGetInfo(RDCUCL_INST *inst, RDCUAU_CL_INFO *info)
{
    *info = inst->Info;
}

static RDCUCL_STATUS AuRates(RDCUCL_INST *inst, ULONG terminal, ULONG *rates,
                            ULONG max, ULONG *count)
{
    unsigned int got[64], n = 0, i;
    int rc;

    if (inst->Gone)
        return RDCUCL_E_GONE;
    if (inst->Suspended)
        return RDCUCL_E_REFUSED;
    if (max > 64)
        max = 64;
    inst->CtlEndpoint = FALSE;
    inst->LastCtl = RDCUCL_OK;
    if (inst->Info.Version == 1)
        rc = RdcuUacListRates(inst->Desc, (UAC_BYTE)terminal, got, (unsigned int)max, &n);
    else
        rc = RdcuUacClockRates(&inst->Clocks, &inst->Walk, (UAC_BYTE)terminal, got,
                               (unsigned int)max, &n);
    if (rc != UAC_OK)
        return AuClockStatus(inst, rc);
    for (i = 0; i < n; i++)
        rates[i] = got[i];
    *count = n;
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuAuClRates(RDCUCL_INST *inst, ULONG terminal, ULONG *rates,
                            ULONG max, ULONG *count)
{
    RDCUCL_STATUS st;

    if (rates == NULL || count == NULL || terminal == 0 || terminal > 255)
        return RDCUCL_E_PARAM;
    *count = 0;
    st = AuEnter(inst);
    if (st != RDCUCL_OK)
        return st;
    st = AuRates(inst, terminal, rates, max, count);
    AuLeave(inst);
    return st;
}

typedef struct AuStartSetup {
    RDCUCL_INST *Inst;
    AU_SLOT *Slot;
    const UAC_ALT *Alt;
    const RDCUAU_CL_START *Start;
} AU_START_SETUP;

/* The clock belongs to the slot until stop or start failure.
   Context: work, outside the lock. May wait. */
static RDCUCL_STATUS AuStartClock(const AU_START_SETUP *setup)
{
    RDCUCL_INST *inst = setup->Inst;
    AU_SLOT *slot = setup->Slot;
    const UAC_ALT *alt = setup->Alt;
    const RDCUAU_CL_START *start = setup->Start;
    int rc;

    /* the clock first (uacusb.c's SetClock before SelectAlt): USB Audio
       2.0's path claimed, set and read back; a function whose alternates
       list their own rates asks none */
    inst->CtlEndpoint = FALSE;
    inst->LastCtl = RDCUCL_OK;
    /* 3.0's power domains first (usbaudio.c's before a stream): every one
       put to D0; a device that does not answer, or that left, fails the
       start, a refused domain the default D0 keeps harmless. */
    if (inst->Info.Version == 3) {
        (void)RdcuUac3Power(inst->Uac3, AuRequest, inst);
        if (inst->Gone)
            return RDCUCL_E_GONE;
        if (inst->LastCtl == RDCUCL_E_TIMEOUT || inst->LastCtl == RDCUCL_E_CANCELLED)
            return inst->LastCtl;
    }
    if (inst->Info.Version != 1 && !inst->Desc->Listed) {
        rc = RdcuUacClockSet(&inst->Clocks, &inst->Walk, alt->Terminal, (unsigned int)start->Rate,
                             &slot->Path);
        if (rc != UAC_OK)
            return AuClockStatus(inst, rc);
        slot->Claimed = TRUE;
        slot->Rate = start->Rate;
    }
    return RDCUCL_OK;
}

/* Audio 1.0 requires its endpoint's frequency after selecting the alternate.
   For an admitted start, both operations must follow the admission callback.
   Context: work, outside the lock. May wait. */
static RDCUCL_STATUS AuStartPrepare(PVOID context)
{
    const AU_START_SETUP *setup = (const AU_START_SETUP *)context;
    RDCUCL_INST *inst = setup->Inst;
    const UAC_ALT *alt = setup->Alt;
    RDCUCL_STATUS st;
    unsigned int actual;
    int rc;

    if (inst->Info.Version == 1) {
        st = AuPreSelect(inst, setup->Slot, alt->Interface, alt->Alternate);
        if (st != RDCUCL_OK)
            return st;
        inst->CtlEndpoint = TRUE;
        rc = RdcuUacEndpointRate(AuRequest, inst, alt, (unsigned int)setup->Start->Rate, &actual);
        inst->CtlEndpoint = FALSE;
        st = AuClockStatus(inst, rc);
        if (st != RDCUCL_OK)
            return st;
    }
    setup->Slot->Start = *setup->Start;
    if (inst->Mixer != NULL) {
        inst->Mixer->Pending = 1;
        AuMixerApply(inst);
    }
    return RDCUCL_OK;
}

/* Once the host has admitted the plan, issue the class requests in the
   same order as an ordinary start. Context: work, may wait. */
static RDCUCL_STATUS AuStartAdmitted(PVOID context)
{
    RDCUCL_STATUS st = AuStartClock((const AU_START_SETUP *)context);

    return st == RDCUCL_OK ? AuStartPrepare(context) : st;
}

static RDCUCL_STATUS AuStart(RDCUCL_INST *inst, const RDCUAU_CL_START *start,
                            ULONG *stream)
{
    RDCUAU_ES_CFG cfg;
    AU_START_SETUP setup;
    const UAC_ALT *alt;
    AU_SLOT *slot;
    RDCUCL_TOKEN tok;
    RDCUCL_STATUS st;
    unsigned int index = 0;
    ULONG n;

    if (inst->Gone)
        return RDCUCL_E_GONE;
    if (inst->Suspended)
        return RDCUCL_E_REFUSED;
    if (RdcuUacPlanPick(inst->Desc, (int)(start->Capture != 0), (unsigned int)start->Terminal,
                        (unsigned int)start->Channels, (unsigned int)start->Subslot,
                        (unsigned int)start->Bits, (unsigned int)start->ChannelConfig,
                        (unsigned int)start->Rate, (int)inst->HighSpeed, &index) != UAC_OK)
        return RDCUCL_E_PARAM;
    alt = &inst->Desc->Alt[index];
    n = (ULONG)alt->Interface - inst->Desc->First;
    if (alt->Interface < inst->Desc->First || n >= inst->Slots || !inst->Slot[n].Given)
        return RDCUCL_E_PARAM;
    slot = &inst->Slot[n];
    if (slot->Running) {
        /* one ended by itself and not yet stopped by Work is stopped
           here; a stream that runs is the caller's to stop */
        if (slot->Es->State != RDCUAU_ES_S_ENDED)
            return RDCUCL_E_BUSY;
        (void)AuStopSlot(inst, slot, FALSE);
        if (inst->Gone)
            return RDCUCL_E_GONE;
    }
    AuZero(&cfg, sizeof(cfg));
    cfg.Host = inst->Host;
    cfg.Dev = inst->Dev;
    cfg.Interface = alt->Interface;
    cfg.Alternate = alt->Alternate;
    cfg.DataEp = AuEndpoint(inst->Config, inst->ConfigLength, alt->Interface, alt->Alternate,
                            alt->DataEndpoint);
    cfg.Version = inst->Info.Version;
    cfg.EpControls = alt->EpControls;
    cfg.FormatTag = alt->FormatTag;
    if (alt->FeedbackEndpoint != 0 && (!start->Capture ||
        (cfg.Version == 1 && RdcuUacPlanSync(alt) == 2))) {
        cfg.FbEp = AuEndpoint(inst->Config, inst->ConfigLength, alt->Interface, alt->Alternate,
                              alt->FeedbackEndpoint);
        if (cfg.FbEp == NULL)
            return RDCUCL_E_PARAM;
    }
    if (cfg.DataEp == NULL || alt->Channels == 0 || alt->Subslot == 0)
        return RDCUCL_E_PARAM;
    cfg.Capture = (ULONG)(start->Capture != 0);
    cfg.HighSpeed = inst->HighSpeed;
    cfg.Rate = start->Rate;
    cfg.FrameBytes = (ULONG)alt->Channels * alt->Subslot;
    cfg.QueueMs = inst->QueueMs;
    cfg.LossPolicy = inst->Loss;
    cfg.Detect = 0;             /* question 440: off unless a host turns it on */
    cfg.Grow = inst->Grow;
    cfg.Fill = start->Fill;
    cfg.Data = start->Data;
    cfg.Progress = start->Progress;
    cfg.Ended = start->Ended;
    cfg.Context = start->Context;
    cfg.RingBytes = start->RingBytes;
    cfg.TargetMs = start->TargetMs;
    cfg.GrowMs = start->GrowMs;
    cfg.LimitMs = start->LimitMs;
    cfg.Admit = start->Admit;
    /* what the engine would refuse before sending anything, the host's
       ring among it, refused here before the clock or the alternate is
       asked (record 0043, section 12.5) */
    st = RdcuAuEsCheck(&cfg);
    if (st != RDCUCL_OK)
        return st;
    if (slot->Es == NULL) {
        slot->Es = (RDCUAU_ES *)RdcuClMemAlloc(sizeof(RDCUAU_ES));
        if (slot->Es == NULL)
            return RDCUCL_E_NOMEM;
        AuZero(slot->Es, sizeof(RDCUAU_ES));
    }
    setup.Inst = inst;
    setup.Slot = slot;
    setup.Alt = alt;
    setup.Start = start;
    if (cfg.Admit != NULL) {
        st = RdcuAuEsStartPrepared(slot->Es, &cfg, &inst->Pace, &slot->Alt,
                                   AuStartAdmitted, &setup);
    } else {
        st = AuStartClock(&setup);
        if (st != RDCUCL_OK)
            return st;
        st = AuStartPrepare(&setup);
        if (st == RDCUCL_OK)
            st = RdcuAuEsStart(slot->Es, &cfg, &inst->Pace, &slot->Alt);
    }
    if (st != RDCUCL_OK)
        goto fail;
    tok = RdcuClLock(inst->Host);
    slot->Running = TRUE;
    slot->Halted = FALSE;
    RdcuClUnlock(inst->Host, tok);
    *stream = n;
    return RDCUCL_OK;

fail:
    if (st == RDCUCL_E_GONE)
        inst->Gone = TRUE;
    if (slot->Claimed) {
        RdcuUacClockRelease(&inst->Clocks, &slot->Path, (unsigned int)slot->Rate);
        slot->Claimed = FALSE;
    }
    AuHold(inst, slot);
    /* a 1.0 alternate selected here and left by a failed start is released
       by Work in its time, as a stopped stream's: the engine's release
       reads its device, interface, pacing and alternate, given it here
       when its own start did not get as far */
    if (slot->Es != NULL && slot->Alt.Selected != 0 && !slot->Alt.Running) {
        if (slot->Es->State == RDCUAU_ES_S_IDLE && slot->Es->Alt == NULL) {
            slot->Es->Cfg = cfg;
            slot->Es->Pace = &inst->Pace;
            slot->Es->Alt = &slot->Alt;
        }
        RdcuClWakeWork(inst->Host);
    }
    return st;
}

RDCUCL_STATUS RdcuAuClStart(RDCUCL_INST *inst, const RDCUAU_CL_START *start,
                            ULONG *stream)
{
    RDCUCL_STATUS st;

    if (start == NULL || stream == NULL || start->Rate == 0 ||
        (start->Capture ? start->Data == NULL : start->Fill == NULL))
        return RDCUCL_E_PARAM;
    st = AuEnter(inst);
    if (st != RDCUCL_OK)
        return st;
    st = AuStart(inst, start, stream);
    AuLeave(inst);
    return st;
}

RDCUCL_STATUS RdcuAuClStop(RDCUCL_INST *inst, ULONG stream)
{
    RDCUCL_STATUS st;

    if (stream >= inst->Slots)
        return RDCUCL_E_PARAM;
    st = AuEnter(inst);
    if (st != RDCUCL_OK)
        return st;
    if (inst->Slot[stream].Running) {
        st = AuStopSlot(inst, &inst->Slot[stream], FALSE);
        RdcuClWakeWork(inst->Host);     /* the alternate's release, in its time */
    }
    AuLeave(inst);
    return st;
}

RDCUCL_STATUS RdcuAuClGetStats(RDCUCL_INST *inst, ULONG stream,
                               RDCUAU_ES_STATS *stats)
{
    if (stream >= inst->Slots || stats == NULL || inst->Slot[stream].Es == NULL)
        return RDCUCL_E_PARAM;
    RdcuAuEsGetStats(inst->Slot[stream].Es, stats);
    return RDCUCL_OK;
}

const RDCUCL_CLASS RdcuAuClass = {
    RDCUCL_CONTRACT_VERSION, "audio",
    AuMatch, 1,
    RdcuAuClSettings, RDCUAU_CL_SETTINGS,
    AuAttach, AuDetach, AuWork, NULL,
    AuResetBegin, NULL, AuResetEnd,
    AuSuspend, AuResume
};
