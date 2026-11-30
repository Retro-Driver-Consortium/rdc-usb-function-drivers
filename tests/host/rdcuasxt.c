/*
 * The host suite's engine translation unit. The include path selects the
 * original or altered engine. A quiet Suspend leaves no transfers in
 * flight, so this entry injects a status submit for the sealed refusal test.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "rdcuasxp.c"

void UasTestPostSharedStatus(RDCUCL_INST *u)
{
    UAS_ACT a;
    RDCUCL_TOKEN tok;

    uasActInit(&a);
    tok = RdcuClLock(u->Host);
    uasPostStatus(u, NULL, &a);
    RdcuClUnlock(u->Host, tok);
    uasActRun(u, &a);
}
