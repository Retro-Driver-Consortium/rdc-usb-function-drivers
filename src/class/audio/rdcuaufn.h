/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Audio function table, record 0050, section 15. C; no OS header.
 */
#ifndef RDCUAUFN_H
#define RDCUAUFN_H
#include "rdcuaucl.h"
#include "rdcumden.h"
extern const RDCUCL_CLASS RdcuAuFnClass;
/* Function resource bound and local MIDI settings offset. */
#define RDCUAU_FN_MIDI_MAX 4UL
#define RDCUAU_FN_SET_MIDI_BASE RDCUAU_CL_SETTINGS
#define RDCUAU_FN_SETTINGS (RDCUAU_FN_SET_MIDI_BASE + 1UL)
/* Borrowed children, valid until outer Detach. Context: work, deferred;
   lock not held. Never wait. Audio may be NULL; MIDI is by ordinal. */
RDCUCL_INST *RdcuAuFnAudio(RDCUCL_INST *inst);
ULONG RdcuAuFnMidiCount(RDCUCL_INST *inst);
RDCUCL_INST *RdcuAuFnMidi(RDCUCL_INST *inst, ULONG index);
#endif
