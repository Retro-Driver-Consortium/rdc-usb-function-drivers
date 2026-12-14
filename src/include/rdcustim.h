/*
 * rdcustim.h - scoped storage command timing (design record 0079).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUSTIM_H
#define RDCUSTIM_H

#include "rdcutypes.h"

/* All limits are in the host's 32-bit monotonic millisecond domain.
   Intervals are shorter than half a clock wrap. */
#define RDCUST_MIN_ACTIVE_MS 1000UL
#define RDCUST_RESERVED_MS   18000UL
#define RDCUST_COMPLETION_MS  2000UL
#define RDCUST_LEFT(Now, Deadline) ((LONG)((Deadline) - (Now)))

typedef struct RdcuStorageTiming {
    ULONG Id;
    ULONG Attempt;
    ULONG WakeGeneration;
    ULONG ProbeGeneration;        /* private admission during qualification */
    ULONG AcceptedMs;
    ULONG DeadlineMs;
    ULONG ActiveMs;
    ULONG AdmissionMs;
    /* Hold is interlocked and may run under the engine lock. Cutoff
       and Drop run after that lock and the bridge lock are dropped. */
    BOOLEAN (*TryDispatch)(PVOID Context);
    BOOLEAN (*LadderSpent)(PVOID Context); /* nonwaiting, any engine lock state */
    BOOLEAN (*ClaimLadder)(PVOID Context); /* interlocked, with engine lock held */
    void (*Hold)(PVOID Context);
    void (*Cutoff)(PVOID Context, ULONG Id, ULONG Attempt, ULONG Until);
    void (*Drop)(PVOID Context);
    ULONG (*Left)(PVOID Context, ULONG Now);
    void (*Handback)(PVOID Context, ULONG Flags);
    PVOID Context;
} RDCUST_TIMING;

/* Timing points to a pinned policy token. Admission to a later
   piece preserves only the completion margin once recovery was used. */
#define RDCUST_RESERVE(Timing) (((Timing)->LadderSpent != NULL && \
    (Timing)->LadderSpent((Timing)->Context)) ? RDCUST_COMPLETION_MS : RDCUST_RESERVED_MS)

/* Lack of evidence leaves the corresponding bit clear. Handback and
   task end are independent, especially after task management. */
#define RDCUST_NEVER_STARTED 0x01UL
#define RDCUST_TASK_ENDED    0x02UL
#define RDCUST_HANDBACK      0x04UL
#define RDCUST_DISPATCHED    0x08UL
#define RDCUST_PROGRESS      0x10UL
#define RDCUST_UNCERTAIN     0x20UL
#define RDCUST_REPLAY_SAFE   0x40UL
#define RDCUST_ENGINE_LOCAL  0x80UL

typedef struct RdcuStorageProof {
    ULONG Flags;
    ULONG QueuedMs;
    ULONG DispatchMs;
    ULONG ActiveMs;
    ULONG AdmissionMs;
    ULONG Generation;
} RDCUST_PROOF;

#endif
