/*
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUCLCK_H
#define RDCUCLCK_H

#include "rdcutypes.h"

typedef struct {
    ULONG Last;
    ULONG High;
} RDCUCL_TICK_STATE;

#ifdef RDCUCL_TICK_LOW
/* Read less than half a wrap apart (2^31 ticks is about 248 days at
   10 ms or 388 days at 15.625 ms). A smaller decrease or the half-range
   tie holds the last sample. After a missed wrap it holds until the
   low word passes it again. Deadlines and short pacing windows stay
   pending during the hold and timers re-arm without spinning.

   Observe Last before sampling the clock. Only the exchange winner
   carries a wrap. Reload and resample once after a lost exchange so
   an old sample from before the wrap cannot advance the new low word. */
static __inline ULONG RdcuClTickHigh(volatile RDCUCL_TICK_STATE *State, ULONG *Low)
{
    ULONG last, high, sample;
    unsigned int attempt;

    for (attempt = 0; attempt < 2; attempt++) {
        last = State->Last;
        high = State->High;
        sample = RDCUCL_TICK_LOW();
        if (sample <= last && last - sample <= 0x80000000UL) {
            *Low = last;
            return high;
        }
        if ((ULONG)InterlockedCompareExchange((LONG *)&State->Last,
                                              (LONG)sample, (LONG)last) == last) {
            if (sample < last) {
                high = (ULONG)InterlockedIncrement((LONG *)&State->High);
            }
            *Low = sample;
            return high;
        }
    }

    high = State->High;
    *Low = State->Last;
    return high;
}
#endif

/* Cache milliseconds per tick in 16.16 so sampling needs no division.
   Split the increment before shifting to keep the arithmetic 32-bit. */
static __inline ULONG RdcuClTickFactor(ULONG Increment)
{
    return ((Increment / 10000UL) << 16) +
        (((Increment % 10000UL) << 16) / 10000UL);
}

/* Split the product at bit 16 so no wide multiply or divide is needed.
   Keep bits 16 through 47, as the clock wraps at 32 bits of milliseconds. */
static __inline ULONG RdcuClTickMs(ULONG Low, ULONG High, ULONG Factor)
{
    ULONG low16 = Low & 0xFFFFUL;

    return ((High * Factor) << 16) + ((Low >> 16) * Factor) +
        (low16 * (Factor >> 16)) + ((low16 * (Factor & 0xFFFFUL)) >> 16);
}

#endif
