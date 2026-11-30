/*
 * rdcumscw.c - the medium change watch of a storage unit (design record
 * 0022, sections 4, 9 and 13; rdcumscw.h says what each call does).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include "rdcumscw.h"

void RdcuMsCwInit(RDCUMS_CW *w, unsigned long generation)
{
    w->Told = generation;
}

unsigned long RdcuMsCwStamp(const RDCUMS_CW *w)
{
    return w->Told;
}

unsigned int RdcuMsCwAsk(RDCUMS_CW *w, unsigned long generation,
                         unsigned long stamp, unsigned int kind)
{
    if (kind == RDCUMS_CW_PASS) {
        return RDCUMS_CW_GO;
    }
    if (w->Told == generation && stamp == generation) {
        return RDCUMS_CW_GO;
    }
    /* A request stamped before the change was made for the earlier medium
     * and is refused however many were queued with it, whether or not the
     * change has been told by another. A look that tells without taking
     * leaves the change for the request or the look that takes it;
     * everything else takes it, so that it is told once and a request made
     * after it runs on the new medium. */
    if (kind != RDCUMS_CW_PEEK) {
        w->Told = generation;
    }
    return RDCUMS_CW_CHANGED;
}

unsigned int RdcuMsCwKindOf(unsigned char opcode)
{
    switch (opcode) {
    case 0x03:      /* REQUEST SENSE */
    case 0x12:      /* INQUIRY */
    case 0xA0:      /* REPORT LUNS */
        return RDCUMS_CW_PASS;
    default:
        return RDCUMS_CW_REQUEST;
    }
}

void RdcuMsCwTell(RDCUMS_CW *w, unsigned long generation)
{
    w->Told = generation;
}

unsigned int RdcuMsCwSign(unsigned char key, unsigned char asc, unsigned int removable)
{
    if (key != 0x06) {
        return 0;
    }
    if (asc == 0x28) {
        return 1;
    }
    /* a reset hides an exchange only where a medium can be exchanged */
    return (asc == 0x29 && removable != 0) ? 1U : 0U;
}
