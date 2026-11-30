/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 *
 * Forced into Watcom audio host tests. Some translation units use only
 * part of the watchdog header. These references require no calls or data.
 */
#ifndef RDCUAUWK_H
#define RDCUAUWK_H

#include "../../src/class/audio/rdcuauwa.h"

typedef char RDCU_UAC_WATCH_REFERENCES[
    sizeof(&RdcuUacFeedbackPacketUs) + sizeof(&RdcuUacFeedbackStaleBoth) +
    sizeof(&RdcuUacFeedbackAfter) + sizeof(&RdcuUacFeedbackAdd)];

#endif
