/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * The DOS host's USB MIDI bridge (design record 0105, section 4).
 */
#ifndef RDCUAUMB_H
#define RDCUAUMB_H

#include "rdcuauen.h"
#include "rdcumden.h"

#define RDCU_AUMB_POLL_MS 10UL
#define RDCU_AUMB_REVIVES 10

#define RDCU_AUMB_PORTS 8
#define RDCU_AUMB_QUEUE 1024

typedef struct RDCU_AUMB_PORT {
    struct adev Dev;
    struct adevops Ops;
    RDCUCL_INST *Midi;
    ULONG Index, Queued, FailedAt, Revives;
    BOOLEAN Input, Output, Attached, Gone, ReviveOwed, InWanted, InRunning;
    volatile BOOLEAN DrainOwed;
    UCHAR Queue[RDCU_AUMB_QUEUE];
} RDCU_AUMB_PORT;

typedef struct RDCU_AUMB {
    RDCU_AUMB_PORT Port[RDCU_AUMB_PORTS];
} RDCU_AUMB;

/* Work context, may wait. Serialize with the MIDI class table and sound
   engine. Storage belongs to the caller until aeng_shutdown returns.
   Detach the bridge before detaching the MIDI class instance. Detach before
   attaching the same bridge again. */
RDCUCL_STATUS RdcuAuMbAttach(RDCU_AUMB *mb, RDCUCL_INST *midi,
                            const char *name, USHORT vid, USHORT pid,
                            int *first, int *count);
/* Call again while bytes are queued or a revive is owed. The notification
   only sets a flag. Returns the shortest wait across the ports: 0 after a
   notification or drain progress, RDCU_AUMB_POLL_MS for back pressure,
   milliseconds until a revive try, or 0xFFFFFFFF when no pass is owed. */
ULONG RdcuAuMbWork(RDCU_AUMB *mb);
void RdcuAuMbDetach(RDCU_AUMB *mb);

#endif
