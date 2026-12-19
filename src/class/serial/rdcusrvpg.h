/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUSRVPG_H
#define RDCUSRVPG_H

/* VMM.INC and VXDWRAPS.H describe _CopyPageTable's four arguments.
   Test the present bit before treating an argument as a name pointer. */
static int RDCUSR_VXCC VxPagePresent(unsigned long page)
{
    DWORD pte = 0, ok, keep;
    DWORD *entry = &pte;

    _asm push ebx
    _asm push esi
    _asm push edi
    _asm mov keep, esp
    _asm push 0
    _asm push entry
    _asm push 1
    _asm push page
    VMMCall(_CopyPageTable)
    _asm mov esp, keep
    _asm mov ok, eax
    _asm pop edi
    _asm pop esi
    _asm pop ebx
    return ok != 0 && (pte & 1UL) != 0;
}

#endif
