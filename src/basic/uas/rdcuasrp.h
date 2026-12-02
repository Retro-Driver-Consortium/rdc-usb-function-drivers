/* Pure recovery decision for non-TIMED NT optical protection, record 0083. */

#ifndef RDCUASRP_H
#define RDCUASRP_H

#include "rdcutypes.h"

typedef enum {
    RdcuUasRpExpire, RdcuUasRpCancel, RdcuUasRpFault, RdcuUasRpReconsider
} RDCUUAS_RP_TRIGGER;

typedef enum {
    RdcuUasRpUntried, RdcuUasRpPending, RdcuUasRpSucceeded, RdcuUasRpFailed
} RDCUUAS_RP_TMF;

typedef enum {
    RdcuUasRpNone, RdcuUasRpRetire, RdcuUasRpDrain, RdcuUasRpAbort,
    RdcuUasRpLunReset, RdcuUasRpDeviceReset, RdcuUasRpDefer
} RDCUUAS_RP_ACTION;

typedef struct {
    ULONG Lun;
    ULONG Tag;
    ULONG Generation;
    BOOLEAN Marker;           /* a per-LUN IMMED marker has no tag */
} RDCUUAS_RP_GENERATION;

typedef struct {
    RDCUUAS_RP_TRIGGER Trigger;
    RDCUUAS_RP_TMF Abort;
    RDCUUAS_RP_TMF LunReset;
    BOOLEAN Gone;
    BOOLEAN WithinRundown;
    BOOLEAN Owed;
    BOOLEAN HasVictim;
    BOOLEAN LiveTask;          /* the command still expects a final IU */
    BOOLEAN FinalIu;
    BOOLEAN DrainOrGrace;      /* data cancellation and final grace not yet settled */
    BOOLEAN PrivatePoll;       /* expiry and cancel may only abort this poll */
    BOOLEAN TmfTag;
    BOOLEAN OnlyVictim;
    BOOLEAN ProtectedVictim;   /* matching long-command slot generation */
    BOOLEAN OtherProtected;
    BOOLEAN OtherProtectedOnLun;
    BOOLEAN TmfSendCompleted;
    BOOLEAN ResponseExpired;   /* 3 s reached without a TMF Response IU */
    BOOLEAN NexusProgress;    /* valid response or final status since TMF send */
    BOOLEAN SharedPathFailed; /* command/status failure prevents all progress */
    BOOLEAN DeviceResetTried;
    BOOLEAN Deferred;
    const RDCUUAS_RP_GENERATION *Blockers; /* generations saved on deferral */
    ULONG BlockerCount;
    const RDCUUAS_RP_GENERATION *Retired;  /* one retirement event, or NULL */
    BOOLEAN Handback;          /* transfers safely returned for this victim */
    BOOLEAN NewProtectedFault;
    BOOLEAN ResetOccurred;
} RDCUUAS_RP_FACTS;

typedef struct {
    RDCUUAS_RP_ACTION Action;
    BOOLEAN Rearm;
    BOOLEAN ClearDeferred;
    BOOLEAN Unresponsive;
} RDCUUAS_RP_DECISION;

/* Engine snapshots facts under its lock and revalidates before any send.
   Context: any with accessible inputs. Locks: none required. */
void RdcuUasRpDecide(const RDCUUAS_RP_FACTS *facts, RDCUUAS_RP_DECISION *decision);

#endif
