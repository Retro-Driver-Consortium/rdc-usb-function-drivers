/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 *
 * The VMM PortCls release hold and standalone MIDI reopen wait.
 */
#ifndef RDCUMDHO_H
#define RDCUMDHO_H

#ifndef RDCUMD_SHARED_AUDIO
/* Yield at PASSIVE so the queued closer can run on the same CPU.
   The count avoids a clock read; the relative delay still needs a running
   timer, as the hold's steps do. */
static void MdWaitClosing(LONG *slot, LONG closing)
{
    ULONG i;
    LARGE_INTEGER delay;
    delay.QuadPart = -100000;  /* 10 ms, relative */
    for (i = 0; i < 200; ++i) {
        if (InterlockedCompareExchange(slot, closing, closing) != closing)
            break;
        KeDelayExecutionThread(KernelMode, FALSE, &delay);
    }
}
#endif

static BOOLEAN MdHoldTake(BOOLEAN vmm, BOOLEAN passive, BOOLEAN remover,
                          BOOLEAN *held, BOOLEAN surprised, BOOLEAN down,
                          ULONG streams, BOOLEAN opens, ULONG dispatches)
{
    if (!vmm || !passive || !remover || *held) return FALSE;
    *held = TRUE;
    return (BOOLEAN)(!surprised && !down && (streams || opens || dispatches));
}

typedef BOOLEAN (*MD_HOLD_SAMPLE)(PVOID context, ULONG *activity);

static ULONG MdHoldWait(MD_HOLD_SAMPLE sample, PVOID context)
{
    ULONG steps = 0, quiet = 0, activity;
    BOOLEAN idle = sample(context, &activity);
    LARGE_INTEGER delay;
    delay.QuadPart = -100000;  /* 10 ms, relative */
    while (steps < 500 && quiet < 25) {
        ULONG next;
        BOOLEAN nextIdle;
        KeDelayExecutionThread(KernelMode, FALSE, &delay);
        ++steps;
        nextIdle = sample(context, &next);
        /* A complete dispatch between two samples also breaks the quiet run. */
        quiet = idle && nextIdle && activity == next ? quiet + 1 : 0;
        idle = nextIdle;
        activity = next;
    }
    return steps;
}

#endif
