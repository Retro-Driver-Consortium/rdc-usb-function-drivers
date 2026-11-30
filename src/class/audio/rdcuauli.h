/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * What the audio core runs, in one place (design record 0017, sections 4.2
 * and 9.4): the numbers its modules had each for itself. A host asks for them
 * by RdcuUacPlanLimits and why an alternate is not run by RdcuUacPlanWhy
 * (rdcuaupl.h). They are the arithmetic's bounds as well: each product the
 * modules form is within 32 bits inside them.
 */
#ifndef RDCUAULI_H
#define RDCUAULI_H

#define UAC_LIMIT_RATE_MIN 8000U        /* Hz */
#define UAC_LIMIT_RATE_MAX 384000U
#define UAC_LIMIT_INTERVAL_HIGH 4U      /* the largest bInterval at High Speed: 8 microframes */
#define UAC_LIMIT_INTERVAL_FULL 1U      /* at Full Speed: one frame */
#define UAC_LIMIT_FEEDBACK_INTERVAL 4U  /* the largest bInterval of a feedback endpoint */
#define UAC_LIMIT_FRAME_BYTES 64U       /* channels times the bytes of a sample */
#define UAC_LIMIT_PACKET_HIGH 3072U     /* payload bytes of a service interval */
#define UAC_LIMIT_PACKET_FULL 1023U

typedef struct UAC_LIMITS {
    unsigned int RateMin, RateMax;
    unsigned int IntervalHigh, IntervalFull, FeedbackInterval;
    unsigned int FrameBytes, PacketHigh, PacketFull;
} UAC_LIMITS;

#endif
