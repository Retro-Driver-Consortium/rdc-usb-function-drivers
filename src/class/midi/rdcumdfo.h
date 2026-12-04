/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 *
 * PortCls pin file accounting for VMM removal. The caller
 * serializes the list and owns the lifetime of each entry.
 */
#ifndef RDCUMDFO_H
#define RDCUMDFO_H

enum { MdUnknownFile, MdUnknownPin, MdCapturePin, MdRenderPin };

/* All instantiable render streams use pin 0. On the shared adapter
   pin 2 also names the WaveCyclic capture stream; its bridges and
   topology pins are not instantiable stream pins. */
static int MdFileNamedPin(unsigned long pin, BOOLEAN sharedAudio)
{
    if (pin == 1 || pin == 3 || (sharedAudio && pin == 2)) return MdCapturePin;
    if (sharedAudio && pin == 0) return MdRenderPin;
    return MdUnknownPin;
}

typedef struct MD_FILE_OPEN {
    struct MD_FILE_OPEN *Next, *CreateNext;
    PVOID File, Thread;
    LONG Refs, PinState;
    int Kind;
    BOOLEAN Created, Resetting, ResetTried;
#ifdef RDCUMD_START_TRACE
    BOOLEAN StreamSeen;
#endif
} MD_FILE_OPEN;

typedef struct MD_FILE_OPENS {
    MD_FILE_OPEN *Head, *Creating;
#ifdef RDCUMD_START_TRACE
    LONG Count;
#endif
} MD_FILE_OPENS;

static void MdFileOpen(MD_FILE_OPENS *opens, MD_FILE_OPEN *entry)
{
    entry->Next = opens->Head;
    opens->Head = entry;
#ifdef RDCUMD_START_TRACE
    ++opens->Count;
#endif
}

static void MdFileCreateBegin(MD_FILE_OPENS *opens, MD_FILE_OPEN *entry, PVOID thread)
{
    MdFileOpen(opens, entry);
    entry->Thread = thread;
    entry->CreateNext = opens->Creating;
    opens->Creating = entry;
}

static void MdFileCreateEnd(MD_FILE_OPENS *opens, MD_FILE_OPEN *entry, BOOLEAN created)
{
    MD_FILE_OPEN **link = &opens->Creating;
    while (*link != entry) link = &(*link)->CreateNext;
    *link = entry->CreateNext;
    if (created) entry->Created = TRUE;
}

static MD_FILE_OPEN *MdFileStream(MD_FILE_OPENS *opens, PVOID thread, BOOLEAN capture)
{
    MD_FILE_OPEN *entry;
    for (entry = opens->Creating; entry; entry = entry->CreateNext) {
        if (entry->Thread == thread) {
            entry->Kind = capture ? MdCapturePin : MdRenderPin;
#ifdef RDCUMD_START_TRACE
            entry->StreamSeen = TRUE;
#endif
            return entry;
        }
    }
    return NULL;
}

static MD_FILE_OPEN *MdFileClose(MD_FILE_OPENS *opens, PVOID file,
                                const MD_FILE_OPEN *exact)
{
    MD_FILE_OPEN **link = &opens->Head;
    while (*link) {
        MD_FILE_OPEN *entry = *link;
        if (exact ? entry == exact : entry->File == file) {
            *link = entry->Next;
#ifdef RDCUMD_START_TRACE
            --opens->Count;
#endif
            return entry;
        }
        link = &entry->Next;
    }
    return NULL;
}

static MD_FILE_OPEN *MdFileFind(MD_FILE_OPENS *opens, PVOID file)
{
    MD_FILE_OPEN *entry;
    for (entry = opens->Head; entry; entry = entry->Next) {
        if (entry->File == file) return entry;
    }
    return NULL;
}

static void MdFileRead(MD_FILE_OPEN *entry, BOOLEAN ksStream, BOOLEAN pending)
{
    if (entry->Kind == MdRenderPin) return;
    /* A pending read alone can still be waiting for PortCls power replay. */
    if (ksStream && (!pending || entry->Kind != MdUnknownFile))
        entry->Kind = MdCapturePin;
    if (entry->Kind == MdCapturePin) entry->Created = TRUE;
}

/* The caller uses this path only on VMM. */
static BOOLEAN MdFileWake(BOOLEAN surprised, BOOLEAN down)
{
    return (BOOLEAN)(!surprised && down);
}

static BOOLEAN MdFileCanReset(const MD_FILE_OPEN *entry, BOOLEAN includeUnknown)
{
    return (BOOLEAN)(entry->Created && !entry->ResetTried &&
                     (entry->Kind == MdCapturePin || (includeUnknown && entry->Kind == MdUnknownPin)));
}

static MD_FILE_OPEN *MdFileClaimReset(MD_FILE_OPENS *opens, BOOLEAN includeUnknown)
{
    MD_FILE_OPEN *entry, *fallback = NULL;
    for (entry = opens->Head; entry; entry = entry->Next) {
        if (!MdFileCanReset(entry, includeUnknown)) continue;
        if (entry->Kind == MdCapturePin) break;
        if (!fallback) fallback = entry;
    }
    if (!entry) entry = fallback;
    if (entry) entry->Resetting = entry->ResetTried = TRUE;
    return entry;
}

/* Use the last state accepted by the miniport when NewStream matched the pin.
   A replayed create can leave the state unknown to the miniport wrapper. */
#define MD_PIN_STATE_UNKNOWN (-1L)
typedef enum MD_REMOVE_STEP {
    MdQueryState, MdSetPause, MdSetStop, MdResetBegin, MdResetEnd, MdPinDone
} MD_REMOVE_STEP;

static MD_REMOVE_STEP MdRemovePinStart(LONG state)
{
    if (state == RDCUMD_WG_KS_STOP) return MdResetBegin;
    if (state == RDCUMD_WG_KS_RUN) return MdSetPause;
    return state == MD_PIN_STATE_UNKNOWN ? MdQueryState : MdSetStop;
}

static MD_REMOVE_STEP MdRemovePinNext(MD_REMOVE_STEP step, LONG state)
{
    switch (step) {
    case MdQueryState:
        return state == MD_PIN_STATE_UNKNOWN ? MdSetStop : MdRemovePinStart(state);
    case MdSetPause: return MdSetStop;
    case MdSetStop: return MdResetBegin;
    case MdResetBegin: return MdResetEnd;
    default: return MdPinDone;
    }
}

#endif
