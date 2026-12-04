/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * AudioControl function, record 0050, sections 4.2 and 15.
 * All children use the outer host's services. No child lock is held
 * across another child's entry. The host excludes Detach from resets.
 */
#include "rdcuaufn.h"
#include "rdcuaud3.h"

typedef struct FnSide {
    const RDCUCL_CLASS *Class;
    RDCUCL_INST *Inst;
    RDCUCL_STATUS Restored;
} FN_SIDE;
typedef struct AuFunction {
    FN_SIDE Side[1 + RDCUAU_FN_MIDI_MAX];
    ULONG Count;
    ULONG Midi;
    RDCUCL_INST *Audio;
} AU_FUNCTION;
static const RDCUCL_MATCH FnMatch[] = {
    { RDCUCL_MATCH_CLASS | RDCUCL_MATCH_SUBCLASS, 1, 1, 0, 0, 0, 0 }
};

/* Context: work; lock not held. May wait. */
static void FnDetach(RDCUCL_INST *opaque)
{
    AU_FUNCTION *f = (AU_FUNCTION *)opaque;
    ULONG k;
    for (k = 0; k < f->Count; k++)
        f->Side[k].Class->Detach(f->Side[k].Inst);
    RdcuClMemFree(f);
}

/* USB Audio 1.0 4.3.2 (baInterfaceNr); 2.0 4.6 (IAD).
   Context: work; lock not held. May wait. */
static RDCUCL_STATUS FnAttach(RDCUCL_HOST *host, RDCUCL_DEV *dev,
                              ULONG control, RDCUCL_INST **out)
{
    RDCUCL_DEV_INFO info;
    AU_FUNCTION *f;
    const UCHAR *b, *d;
    UCHAR member[256], kind[256];
    ULONG off, n, end, k, ac = 0xFFFFFFFFUL, protocol = 256, current = 256;
    ULONG first = 0, count = 0, audio = 0, midi = 0;
    RDCUCL_STATUS st;

    st = RdcuClDevInfo(dev, &info);
    if (st != RDCUCL_OK)
        return st;
    b = info.Config;
    if (control >= 256 || b == NULL || info.ConfigLength < 9 ||
        b[0] < 9 || b[1] != 2)
        return RDCUCL_E_PARAM;
    end = (ULONG)b[2] | ((ULONG)b[3] << 8);
    if (end < b[0] || end > info.ConfigLength)
        return RDCUCL_E_PARAM;
    for (k = 0; k < 256; k++) {
        member[k] = 0;
        kind[k] = 0;
    }
    for (off = b[0]; off < end; off += n) {
        if (end - off < 2)
            return RDCUCL_E_PARAM;
        d = b + off;
        n = d[0];
        if (n < 2 || n > end - off)
            return RDCUCL_E_PARAM;
        if (d[1] == 11 && n >= 8 && d[2] == control && d[4] == 1) {
            first = d[2]; count = d[3];
        }
        if (d[1] == 4) {
            current = 256;
            if (n < 9)
                return RDCUCL_E_PARAM;
            if (d[3] == 0) {
                current = d[2];
                if (d[5] == 1)
                    kind[current] = d[6];
                if (current == control && kind[current] == 1) {
                    ac = off;
                    protocol = d[7];
                }
            }
        } else if (current == control && d[1] == 0x24 && n >= 8 && d[2] == 1 && protocol == 0) {
            if (n < 8UL + d[7])
                return RDCUCL_E_PARAM;
            for (k = 0; k < d[7]; k++)
                member[d[8 + k]] = 1;
        }
    }
    if (ac == 0xFFFFFFFFUL || (protocol != 0 && protocol != 0x20 && protocol != 0x30))
        return RDCUCL_E_PARAM;
    if (protocol == 0x20) {
        unsigned int ac_number, members;

        /* XP's composite parent can omit the IAD. Use the same
           collection discovery as the UAC2 descriptor parser. */
        if (RdcuUacFunction(b, info.ConfigLength, control, &ac_number, &members) != UAC_OK)
            return RDCUCL_E_PARAM;
        first = ac_number;
        count = members;
    } else if (protocol == 0x30 && count == 0) {
        unsigned int members;

        /* Use the UAC3 parser's scope when the composite parent omits the IAD. */
        if (RdcuUac3Function(b, info.ConfigLength, control, &members) != UAC_OK)
            return RDCUCL_E_PARAM;
        first = control;
        count = members;
    }
    if (protocol != 0) {
        if (count == 0 || first + count > 256)
            return RDCUCL_E_PARAM;
        for (k = first; k < first + count; k++)
            member[k] = 1;
    }
    for (k = 0; k < 256; k++) {
        member[k] = (UCHAR)(member[k] && k != control &&
            ((info.InterfaceMask[k / 32] >> (k % 32)) & 1UL));
        if (member[k] && kind[k] == 2)
            audio = 1;
        if (member[k] && kind[k] == 3)
            midi++;
    }
    if (!((info.InterfaceMask[control / 32] >> (control % 32)) & 1UL))
        return RDCUCL_E_PARAM;
    if (midi > RDCUAU_FN_MIDI_MAX)
        return RDCUCL_E_NOT_SUPPLIED;
    f = (AU_FUNCTION *)RdcuClMemAlloc(sizeof(*f));
    if (f == NULL)
        return RDCUCL_E_NOMEM;
    if (audio) {
        f->Side[0].Class = &RdcuAuClass;
        st = RdcuAuClass.Attach(host, dev, control, &f->Side[0].Inst);
        if (st != RDCUCL_OK)
            goto fail;
        f->Audio = f->Side[0].Inst;
        f->Count++;
    }
    for (k = 0; k < 256; k++) {
        FN_SIDE *s;
        if (!member[k] || kind[k] != 3)
            continue;
        s = &f->Side[f->Count];
        s->Class = &RdcuMdClass;
        st = RdcuMdAttachAt(host, dev, k, RDCUAU_FN_SET_MIDI_BASE, &s->Inst);
        if (st != RDCUCL_OK)
            goto fail;
        f->Count++;
        f->Midi++;
    }
    if (f->Count == 0) {
        st = RDCUCL_E_PARAM;
        goto fail;
    }
    *out = (RDCUCL_INST *)f;
    return RDCUCL_OK;
fail:
    FnDetach((RDCUCL_INST *)f);
    return st;
}

/* Context: work; lock not held. May wait. All sides run even if idle. */
static ULONG FnWork(RDCUCL_INST *opaque, ULONG *not_before)
{
    AU_FUNCTION *f = (AU_FUNCTION *)opaque;
    ULONG k, when = 0, next = 0, result = RDCUCL_WORK_IDLE, r;
    for (k = 0; k < f->Count; k++) {
        r = f->Side[k].Class->Work(f->Side[k].Inst, &when);
        if (r != RDCUCL_WORK_IDLE) {
            if (result == RDCUCL_WORK_IDLE || (LONG)(when - next) < 0)
                next = when;
            if (r == RDCUCL_WORK_PARKED || result != RDCUCL_WORK_PARKED)
                result = r;
        }
    }
    if (result != RDCUCL_WORK_IDLE)
        *not_before = next;
    return result;
}

/* Context: deferred; lock not held. Never waits. The one earliest timer
   serves every side; each side must re-ask a deadline not reached yet. */
static void FnDeferred(RDCUCL_INST *opaque)
{
    AU_FUNCTION *f = (AU_FUNCTION *)opaque;
    ULONG k;
    for (k = 0; k < f->Count; k++)
        if (f->Side[k].Class->Deferred != NULL)
            f->Side[k].Class->Deferred(f->Side[k].Inst);
}

/* Reset entries: context work; lock not held. May wait. */
static void FnResetBegin(RDCUCL_INST *opaque)
{
    AU_FUNCTION *f = (AU_FUNCTION *)opaque;
    ULONG k;
    for (k = 0; k < f->Count; k++) {
        f->Side[k].Restored = RDCUCL_OK;
        if (f->Side[k].Class->ResetBegin != NULL)
            f->Side[k].Class->ResetBegin(f->Side[k].Inst);
    }
}
static RDCUCL_STATUS FnResetRestore(RDCUCL_INST *opaque)
{
    AU_FUNCTION *f = (AU_FUNCTION *)opaque;
    ULONG k;
    RDCUCL_STATUS any = RDCUCL_E_FAILED;
    for (k = 0; k < f->Count; k++) {
        FN_SIDE *s = &f->Side[k];
        s->Restored = s->Class->ResetRestore != NULL ?
            s->Class->ResetRestore(s->Inst) : RDCUCL_OK;
        if (s->Restored == RDCUCL_OK)
            any = RDCUCL_OK;
    }
    return any;
}
static void FnResetEnd(RDCUCL_INST *opaque, RDCUCL_STATUS result)
{
    AU_FUNCTION *f = (AU_FUNCTION *)opaque;
    ULONG k;
    for (k = 0; k < f->Count; k++) {
        FN_SIDE *s = &f->Side[k];
        if (s->Class->ResetEnd != NULL)
            s->Class->ResetEnd(s->Inst,
                s->Restored == RDCUCL_OK ? result : s->Restored);
    }
}

/* Context: work; lock not held. May wait. Only promises all sides prove. */
static ULONG FnSuspend(RDCUCL_INST *opaque)
{
    AU_FUNCTION *f = (AU_FUNCTION *)opaque;
    ULONG k, bits = RDCUCL_SUSPEND_QUIET | RDCUCL_SUSPEND_KEEP;
    for (k = 0; k < f->Count; k++)
        bits &= f->Side[k].Class->Suspend != NULL ?
            f->Side[k].Class->Suspend(f->Side[k].Inst) : 0;
    return bits;
}
static RDCUCL_STATUS FnResume(RDCUCL_INST *opaque, ULONG hint)
{
    AU_FUNCTION *f = (AU_FUNCTION *)opaque;
    ULONG k;
    RDCUCL_STATUS any = RDCUCL_E_GONE;
    for (k = 0; k < f->Count; k++)
        if (f->Side[k].Class->Resume != NULL &&
            f->Side[k].Class->Resume(f->Side[k].Inst, hint) == RDCUCL_OK)
            any = RDCUCL_OK;
    return any;
}
RDCUCL_INST *RdcuAuFnAudio(RDCUCL_INST *inst)
{
    return ((AU_FUNCTION *)inst)->Audio;
}
ULONG RdcuAuFnMidiCount(RDCUCL_INST *inst)
{
    return ((AU_FUNCTION *)inst)->Midi;
}
RDCUCL_INST *RdcuAuFnMidi(RDCUCL_INST *inst, ULONG index)
{
    AU_FUNCTION *f = (AU_FUNCTION *)inst;
    if (index >= f->Midi)
        return NULL;
    return f->Side[index + (f->Audio != NULL ? 1 : 0)].Inst;
}
/* Audio settings precede the MIDI child settings. */
static const RDCUCL_SETTING FnSettings[] = {
    RDCUAU_CL_SETTING_ROWS,
    { "RdcUsbMidiUmp", 0, 0, 1 }
};
const RDCUCL_CLASS RdcuAuFnClass = {
    RDCUCL_CONTRACT_VERSION, "audio function", FnMatch, 1,
    FnSettings, sizeof(FnSettings) / sizeof(FnSettings[0]),
    FnAttach, FnDetach, FnWork, FnDeferred,
    FnResetBegin, FnResetRestore, FnResetEnd, FnSuspend, FnResume
};
