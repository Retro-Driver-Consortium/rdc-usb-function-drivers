/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 *
 * Both PortCls front ends use this release hold. Run it with the fake kernel.
 */
#include "rdcumdho.h"

typedef struct MD_HOLD_TEST {
    ULONG Samples, Streams, Dispatches, Activity;
    BOOLEAN Drain;
} MD_HOLD_TEST;

static BOOLEAN HoldTestSample(PVOID context, ULONG *activity)
{
    MD_HOLD_TEST *test = (MD_HOLD_TEST *)context;
    ULONG step = test->Samples++;
    if (test->Drain) {
        if (step == 2) {
            test->Streams = 0;     /* queued destruction finished */
            ++test->Activity;
        } else if (step == 5) {
            test->Dispatches = 0;  /* close returned */
            ++test->Activity;
        } else if (step == 20) {
            ++test->Activity;      /* another close started and finished */
        }
    }
    *activity = test->Activity;
    return (BOOLEAN)(!test->Streams && !test->Dispatches);
}

static void TestRemoveHold(void)
{
    MD_HOLD_TEST test = {0, 1, 1, 0, TRUE};
    BOOLEAN held = FALSE;
    ULONG steps;
    int delays = Delays;

    CHECK(!MdHoldTake(FALSE, TRUE, TRUE, &held, FALSE, FALSE, 1, TRUE, 1) &&
          !held && Delays == delays, "NT does not take the release hold");
    CHECK(!MdHoldTake(TRUE, FALSE, TRUE, &held, FALSE, FALSE, 1, TRUE, 1) &&
          !MdHoldTake(TRUE, TRUE, FALSE, &held, FALSE, FALSE, 1, TRUE, 1) && !held,
          "only the passive removal thread may take the hold");
    CHECK(MdHoldTake(TRUE, TRUE, TRUE, &held, FALSE, FALSE, 1, TRUE, 1) &&
          !MdHoldTake(TRUE, TRUE, TRUE, &held, FALSE, FALSE, 1, TRUE, 1),
          "the VMM removal thread takes the hold once");
    steps = MdHoldWait(HoldTestSample, &test);
    CHECK(steps == 45 && Delays - delays == 45 && LastDelay == -100000,
          "wait 25 quiet steps after stream destruction and the last close");

    test.Samples = 0;
    test.Streams = 1;
    test.Dispatches = 1;
    test.Drain = FALSE;
    delays = Delays;
    FrozenInterruptClock = 1;
    steps = MdHoldWait(HoldTestSample, &test);
    CHECK(steps == 500 && Delays - delays == 500 && KeQueryInterruptTime() == 0,
          "a busy VMM hold stops at 500 delays with a frozen interrupt clock");
    FrozenInterruptClock = 0;
}
