/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * The DOS host's USB MIDI bridge (design record 0105, section 4).
 */
#ifndef RDCUAUMB_H
#define RDCUAUMB_H

#include "rdcuauen.h"
#include "rdcumden.h"

#define RDCU_AUMB_PORTS 8
#define RDCU_AUMB_QUEUE 1024

typedef struct RDCU_AUMB_PORT {
    struct adev Dev;
    struct adevops Ops;
    RDCUCL_INST *Midi;
    ULONG Index, Queued;
    BOOLEAN Input, Output, Attached, Gone, InWanted, InRunning;
    volatile BOOLEAN DrainOwed;
    UCHAR Queue[RDCU_AUMB_QUEUE];
} RDCU_AUMB_PORT;

typedef struct RDCU_AUMB {
    RDCU_AUMB_PORT Port[RDCU_AUMB_PORTS];
} RDCU_AUMB;

/* Work context, may wait. Serialize with the MIDI class table and sound
   engine. Storage belongs to the caller until aeng_shutdown returns. */
RDCUCL_STATUS RdcuAuMbAttach(RDCU_AUMB *mb, RDCUCL_INST *midi,
                            const char *name, USHORT vid, USHORT pid,
                            int *first, int *count);
ULONG RdcuAuMbWork(RDCU_AUMB *mb);
void RdcuAuMbDetach(RDCU_AUMB *mb);

#endif
