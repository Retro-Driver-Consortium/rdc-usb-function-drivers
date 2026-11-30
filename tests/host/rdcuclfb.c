/*
 * rdcuclfb.c - the fake lower edge bound to the fake host (rdcuclfb.h).
 * DRAFT, as the contract is. A host test's code.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "rdcuclfb.h"

/* Asked once for each operation called: it counts in the stretch between
   two parks, as a service does. */
static ULONG FbCall(BOOLEAN *lock_held)
{
    ClFhCountCall();
    *lock_held = (BOOLEAN)(ClFhLocksHeld() > 0);
    switch (ClFhContext()) {
    case CLFH_CTX_WORK:     return FAKE_CTX_WORK;
    case CLFH_CTX_DEFERRED: return FAKE_CTX_DEFERRED;
    default:                return 0;       /* none, interrupt */
    }
}

static int FbDeferred(void)
{
    int saved = ClFhContext();

    ClFhSetContext(CLFH_CTX_DEFERRED);
    return saved;
}

static void FbRestore(int saved)
{
    ClFhSetContext(saved);
}

static const FAKE_LE_HOST FbHost = { FbCall, FbDeferred, FbRestore, ClFhLowerWait };

void ClFbBind(void)
{
    FakeLe.Host = &FbHost;
}
