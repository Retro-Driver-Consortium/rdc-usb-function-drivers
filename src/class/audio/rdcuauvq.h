/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Devices whose volume range or scale is not what they say (design record
 * 0017, sections 4.2 and 9.7; roadmap question 443): a step between the level
 * engine (rdcuaulv.h) or the capture writes (rdcuauca.h) and the host's
 * requests, which answers a listed device's range corrected and turns its
 * values into 1/256 dB, so nothing above it knows. A device that is not
 * listed is passed through untouched. Written here; the devices and figures
 * are facts. No system types, no allocation. Contexts are in the words of the
 * contract (src/include/rdcuclsv.h).
 */
#ifndef RDCUAUVQ_H
#define RDCUAUVQ_H
#include "rdcuaulv.h"
#ifdef __cplusplus
extern "C" {
#endif

/* UAC_LEVEL_OPS.Feature's form. */
typedef long (*UAC_VQ_FEATURE)(void *context, UAC_BYTE unit, unsigned long selector, unsigned long channel,
                               int read, unsigned long attribute, void *bytes, unsigned long size,
                               unsigned long *got);

#define UAC_VQ_HELD 32          /* controls whose range is kept */
typedef struct UAC_VQ {
    UAC_VQ_FEATURE Feature;
    void *Context;
    unsigned int Vid, Pid, Capture, Version, Count;
    struct { UAC_BYTE Unit, Channel; int Min, Max; } Held[UAC_VQ_HELD];
} UAC_VQ;

/* feature and context are the host's own hook. capture: the direction of the
 * units asked about. 1 when the device is listed. Context: work, deferred;
 * lock held or not. Never waits. */
int RdcuUacVqInit(UAC_VQ *q, unsigned int vid, unsigned int pid, int capture, unsigned int version,
                  UAC_VQ_FEATURE feature, void *context);

/* The hook to give in its place, with the UAC_VQ as its context. It calls the
 * host's hook, for the request asked and, before a CUR of a listed control
 * whose range is not kept, for that range. Context: that of the host's hook:
 * work; lock not held. May wait, in the host's hook. The calls on one UAC_VQ
 * are made one at a time, the host serialising them. */
long RdcuUacVqFeature(void *q, UAC_BYTE unit, unsigned long selector, unsigned long channel, int read,
                      unsigned long attribute, void *bytes, unsigned long size, unsigned long *got);

#ifdef __cplusplus
}
#endif
#endif
