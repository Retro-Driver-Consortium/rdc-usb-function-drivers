/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 Yeo Kheng Meng
 * Monotonic 100 ns clock used for audio feedback deadlines.
 */
#ifndef RDCUAUWT_H
#define RDCUAUWT_H
#ifdef _MSC_VER
typedef unsigned __int64 UAC_WATCH_TICK;
#else
typedef unsigned long long UAC_WATCH_TICK;
#endif
#endif
