/*
 * rdcumssv.c - the slot layer's services on the contract (design record
 * 0008, section 19): the seam's services the slot layer (rdcumssl.c) calls,
 * by the names rdcumssn.h gives them, over the class-driver contract's
 * helpers (src/common/rdcuclut.h) and services (rdcuclsv.h), as the NT
 * side's slot layer (rdcumsns.c) had them over the seam. A host of the
 * contract links it beside rdcumssl.c; rdcumsns.c includes it.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "rdcumssc.h"
#include "rdcuclut.h"

void RdcuMsSlMemCpy(void *Dst, const void *Src, ULONG Len)
{
    RdcuClUtCopy(Dst, Src, Len);
}

void RdcuMsSlMemSet(void *Dst, int Val, ULONG Len)
{
    RdcuClUtSet(Dst, (UCHAR)Val, Len);
}

int RdcuMsSlMemCmp(const void *A, const void *B, ULONG Len)
{
    return RdcuClUtCompare(A, B, Len);
}

void RdcuMsSlPutBe16(void *P, USHORT V)
{
    RdcuClUtPutBe16(P, V);
}

void RdcuMsSlPutBe32(void *P, ULONG V)
{
    RdcuClUtPutBe32(P, V);
}

/* The slot layer's lines, at the seam's levels, which are the log's
   (LOG_ERR 1 to LOG_TRACE 4, RDCUCL_UT_ERR 1 to RDCUCL_UT_TRACE 4) */
void RdcuMsSlLog(ULONG Level, const char *Fmt, ...)
{
    char line[RDCUCL_UT_LINE];
    va_list ap;

    if (Level > RdcuClUtLevel) {
        return;
    }
    va_start(ap, Fmt);
    (void)RdcuClUtFormatV(line, (int)sizeof(line), Fmt, ap);
    va_end(ap);
    RdcuClUtLog(Level, "%s", line);
}

ULONG RdcuMsSlClockMs(void)
{
    return RdcuClClockMs();
}

void RdcuMsSlChanged(void)
{
}
