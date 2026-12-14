/*
 * rdcuclsx.h - a bulk or interrupt transfer waited for, over
 * RdcuClXferSubmit (design record 0016, section 4, and section 16; roadmap
 * task 2.2).
 *
 * The context is the core's, in its instance: nothing is on the stack, and
 * a call leaves no transfer in flight behind it.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUCLSX_H
#define RDCUCLSX_H

#include "rdcuclsv.h"
#ifdef RDCU_IOS_PERF
#include "rdcuiotr.h"
#endif

typedef struct RdcuClSync {
    RDCUCL_HOST        *Host;
    ULONG               MaxLength;      /* the pipes' RDCUCL_PIPE_CAPS.MaxLength */
    RDCUCL_XFER         X;
    RDCUCL_EVENT        Ev;
    volatile BOOLEAN    Done;           /* X's Complete has run */
    BOOLEAN             Busy;           /* a call is in */

    /* What the core reads after a call, each once set never cleared. */
    BOOLEAN             Detached;       /* a wait was cancelled: the instance is being detached */
    BOOLEAN             Kept;           /* X or a buffer is the layer below's for the run */
#ifdef RDCU_IOS_PERF
    RDCU_IOT_ROUTE *PerfRoute;
    int PerfData;
#endif
} RDCUCL_SYNC;

/* max_length: at most what every pipe used with the context was opened
   with, a multiple of 1,024, the largest bulk packet (USB 3.2 9.6.6), so
   that a transfer split there goes in the packets of one. Once, before the
   first call.
   Context: work, deferred; lock not held. Never waits. */
void RdcuClSyncInit(RDCUCL_SYNC *ctx, RDCUCL_HOST *host, ULONG max_length);

/* Moves length bytes, in parts of at most MaxLength in order, each waited
   for at most ms, ended by a short part; *moved is the count, also on a
   failure. flags: RDCUCL_XF_SHORT_OK and RDCUCL_XF_ZERO_PACKET, the second
   of the last part alone. length 0 is one transfer of no bytes.
   RDCUCL_E_TIMEOUT: a part's time passed, and the part was cancelled; one
   that ended by itself first has its own status.
   RDCUCL_E_CANCELLED with Detached set: the instance is being detached;
   every later call answers the same with nothing sent. A transfer that
   ended by itself, its last part or a short one, as the detach began
   answers its own status, Detached set all the same (question 471). With
   Detached not set: ended by another's cancel, a drain or a device reset;
   an ordinary failure. RDCUCL_E_KEPT: Kept set, every later call answers the same.
   RDCUCL_E_BUSY: a call with the context is in. Other statuses are the
   transfer's or the submit's.
   Context: work; lock not held. May wait. */
RDCUCL_STATUS RdcuClSyncTransfer(RDCUCL_SYNC *ctx, RDCUCL_PIPE *pipe,
                                 PVOID buffer, ULONG length, ULONG flags,
                                 ULONG ms, ULONG *moved);

/* As above. If supplied, submitted records whether any part was accepted,
   independent of the transfer's completion status. */
RDCUCL_STATUS RdcuClSyncTransferEx(RDCUCL_SYNC *ctx, RDCUCL_PIPE *pipe,
                                  PVOID buffer, ULONG length, ULONG flags,
                                  ULONG ms, ULONG *moved, BOOLEAN *submitted);

#endif /* RDCUCLSX_H */
