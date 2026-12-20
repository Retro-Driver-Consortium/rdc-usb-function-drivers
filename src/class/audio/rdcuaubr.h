/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * The DOS host's USB Audio bridge (design record 0105, section 3).
 */
#ifndef RDCUAUBR_H
#define RDCUAUBR_H

#include "rdcuaugl.h"
#include "rdcuaucl.h"
#include "rdcuaufe.h"

#define RDCU_AUBR_RETRY_MS 1000UL
#define RDCU_AUBR_FRAMES   256

typedef struct RDCU_AUBR_CFG {
    ULONG TargetMs, GrowMs, LimitMs;
    /* The host may lower Queue and QueueMax to fit its controller's packet
       budget and may never raise them. A Queue below three transfers (or
       below the plan's own Queue when it is smaller), or a QueueMax below
       Queue, is refused with RDCUCL_E_PARAM. */
    RDCUCL_STATUS (*Admit)(PVOID context, ULONG dir, RDCUAU_ES_PLAN *plan);
    PVOID AdmitContext;
} RDCU_AUBR_CFG;

struct RDCU_AUBR;
typedef struct RDCU_AUBR_DIR {
    struct RDCU_AUBR *Bridge;
    RDCUAU_CL_START Start;
    RDCUAU_FE_WIRE Wire;
    ULONG Stream, FailedAt;
    BOOLEAN Wanted, StopOwed, Running, Held;
} RDCU_AUBR_DIR;

typedef struct RDCU_AUBR {
    RDCU_AUGL Glue;
    RDCUCL_INST *Audio;
    BOOLEAN Gone;
    RDCU_AUBR_CFG Cfg;
    RDCUAU_CL_MIXER Mixer;
    RDCU_AUBR_DIR Dir[2];
    u32 Volume[2];
    BOOLEAN VolumeOwed[2];
    int Source;
    s16 Frames[2 * RDCU_AUBR_FRAMES];
} RDCU_AUBR;

/* Work context, may wait. Serialize with the class table and sound engine.
   Caller owns br at the same address through aeng_shutdown. Detach the
   bridge before detaching the audio class instance. Detach before attaching
   the same bridge again. */
RDCUCL_STATUS RdcuAuBrAttach(RDCU_AUBR *br, RDCUCL_INST *audio,
                            const RDCU_AUBR_CFG *cfg, const char *name,
                            USHORT vid, USHORT pid, int *number);
ULONG RdcuAuBrWork(RDCU_AUBR *br);   /* ms until retry is owed, 0xFFFFFFFF none */
void RdcuAuBrDetach(RDCU_AUBR *br);

#endif
