/* Pure recovery decision for non-TIMED NT optical protection, record 0083. */

#include "rdcuasrp.h"

/* A retired tag can be reused before the next pass, and a marker on the
   same LUN has its own sequence. Context: any. Locks: none required. */
static BOOLEAN RpBlockerRetired(const RDCUUAS_RP_FACTS *f)
{
    const RDCUUAS_RP_GENERATION *retired = f->Retired;
    const RDCUUAS_RP_GENERATION *blocker;
    ULONG i;

    if (retired == NULL) {
        return FALSE;
    }
    for (i = 0; i < f->BlockerCount; ++i) {
        blocker = &f->Blockers[i];
        if (blocker->Lun == retired->Lun && blocker->Marker == retired->Marker &&
            blocker->Generation == retired->Generation &&
            (blocker->Marker || blocker->Tag == retired->Tag)) {
            return TRUE;
        }
    }
    return FALSE;
}

/* Context: any with accessible inputs. Locks: none required. */
void RdcuUasRpDecide(const RDCUUAS_RP_FACTS *f, RDCUUAS_RP_DECISION *d)
{
    BOOLEAN ending = (BOOLEAN)(f->Trigger == RdcuUasRpExpire || f->Trigger == RdcuUasRpCancel);

    d->Action = RdcuUasRpNone;
    d->Unresponsive = (BOOLEAN)(f->SharedPathFailed ||
        (f->TmfSendCompleted && f->ResponseExpired && !f->NexusProgress));
    d->ClearDeferred = (BOOLEAN)(f->Deferred && (f->Gone || !f->Owed || f->ResetOccurred));
    d->Rearm = (BOOLEAN)(f->Deferred && !d->ClearDeferred &&
        (RpBlockerRetired(f) || f->NewProtectedFault || d->Unresponsive));
    if (f->Gone || !f->WithinRundown || f->DeviceResetTried) {
        return;
    }
    if (f->HasVictim && f->Handback) {
        d->Action = RdcuUasRpRetire;
        return;
    }
    if (f->HasVictim &&
        (ending || (f->ProtectedVictim && f->Trigger == RdcuUasRpFault && !f->SharedPathFailed)) &&
        !f->FinalIu && f->LiveTask &&
        f->Abort == RdcuUasRpUntried && f->TmfTag) {
        d->Action = RdcuUasRpAbort;
        return;
    }
    if (f->Abort == RdcuUasRpPending || f->LunReset == RdcuUasRpPending ||
        (f->FinalIu && f->DrainOrGrace) ||
        (f->Abort == RdcuUasRpSucceeded && (ending || f->DrainOrGrace)) ||
        f->LunReset == RdcuUasRpSucceeded) {
        d->Action = RdcuUasRpDrain;
        return;
    }
    if (ending && (!f->HasVictim || f->PrivatePoll)) {
        d->Action = RdcuUasRpRetire;
        return;
    }
    if ((!f->Owed && !f->HasVictim) ||
        (f->Deferred && !d->Rearm && f->Trigger == RdcuUasRpReconsider)) {
        return;
    }
    if ((f->OtherProtected || f->OtherProtectedOnLun) && !d->Unresponsive) {
        d->Action = RdcuUasRpDefer;
        return;
    }
    if (f->HasVictim && f->TmfTag && f->LunReset == RdcuUasRpUntried &&
        !d->Unresponsive) {
        d->Action = RdcuUasRpLunReset;
    } else if (f->ProtectedVictim && !f->TmfTag && !d->Unresponsive &&
               (!f->HasVictim || !f->OnlyVictim || !ending || !f->LiveTask || f->FinalIu)) {
        d->Action = RdcuUasRpDefer;
    } else {
        d->Action = RdcuUasRpDeviceReset;
    }
}
