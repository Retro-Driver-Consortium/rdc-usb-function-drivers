/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * One way into the descriptor model, the version read from the function
 * itself (design record 0017, section 9.3). Written here over the parsers of
 * rdcuaudd.h and rdcuaud1.h. No system types, no allocation.
 */
#ifndef RDCUAUDV_H
#define RDCUAUDV_H
#include "rdcuaudd.h"
#include "rdcuaud1.h"
#ifdef __cplusplus
extern "C" {
#endif

/* The version of the audio function at interface `first`: 1 or 2 by its
 * AudioControl interface's protocol (00 and 20h), 3 for 30h (not parsed
 * here: roadmap task 7.11), 0 when there is no such interface or the
 * framing cannot be followed. */
unsigned int RdcuUacVersion(const UAC_BYTE *bytes, unsigned int length, unsigned int first);

/* The first audio function of a whole device, of either version, in
 * descriptor order: its first interface. UAC_OK, UAC_NO_AUDIO or
 * UAC_BAD_DESCRIPTOR. */
int RdcuUacFirst(const UAC_BYTE *bytes, unsigned int length, unsigned int *first);

/* Parses the function at interface `first` into desc, by its own version.
 * highSpeed is the speed the configuration was read at (the limits of a USB
 * Audio 1.0 endpoint); work is the 1.0 parser's storage, the caller's.
 * UAC_OK, or why not: UAC_NO_AUDIO, UAC_BAD_DESCRIPTOR. On failure the
 * output must not be consumed. */
int RdcuUacOpen(const UAC_BYTE *bytes, unsigned int length, unsigned int first, int highSpeed,
                UAC1_DESC *work, UAC_DESC *desc);

#ifdef __cplusplus
}
#endif
#endif
