/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 *
 * Define RDCU_AUDIO_WATCH_DEFINE in one MSVC unit to supply the helpers.
 * Watcom force-includes this header, so its copies stay local and inline.
 */
#ifndef RDCUAUWK_H
#define RDCUAUWK_H

#ifdef __WATCOMC__
#define RDCU_UAC_WATCH_DEFINITION static __inline
#include "../../src/class/audio/rdcuauwa.h"
#elif defined(RDCU_AUDIO_WATCH_DEFINE)
#define RDCU_UAC_WATCH_DEFINITION
#include "../../src/class/audio/rdcuauwa.h"
#else
#include "../../src/class/audio/rdcuauwt.h"
int RdcuUacFeedbackLate(UAC_WATCH_TICK now, UAC_WATCH_TICK last, int active);
#endif

#endif
