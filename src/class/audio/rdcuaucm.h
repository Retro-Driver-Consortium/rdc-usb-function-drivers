/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Private mixer storage of rdcuaucl.c (record 0043, section 13).
 * Allocated from the host, never on a kernel stack.
 */
#ifndef RDCUAUCM_H
#define RDCUAUCM_H
#include "rdcuaulv.h"
#include "rdcuauca.h"

typedef struct AuCaptureLevel {
    UAC_CAP_LEVEL Map;
    UAC_VOL_RANGE Range[UAC_VOL_SLOTS];
    unsigned int Have, Owned, Dirty, OwnedVolume;
    long Level[UAC_VOL_CHANNELS], Mute;
} AU_CAPTURE_LEVEL;

typedef struct AuMixer {
    RDCUAU_CL_MIXER Caps;
    UAC_LEVEL Render;
    UAC_LEVEL_OPS Ops;
    UAC_CAP_GRAPH Graph;
    UAC_CLAIMS Claims;
    UAC_CAP_HOST Capture;
    AU_CAPTURE_LEVEL Source[UAC_CAP_SOURCES];
    unsigned int Selected, OwnedSource, RestoreSource, Pending;
    RDCUCL_STATUS Failure;
} AU_MIXER;
#endif
