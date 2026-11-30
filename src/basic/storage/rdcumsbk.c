/*
 * Windows 9x storage boot link discovery (record 0049, section 14.2).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include "rdcumsbr.h"
#include "rdcumsib.h"

/* Whether the page holding Address is present: _CopyPageTable(page, 1,
   &entry, 0), its present bit. */
static int IoPresent(ULONG Address)
{
    ULONG entry = 0;
    ULONG *pe = &entry;
    ULONG page = Address >> 12;
    ULONG r;

    _asm {
        push ebx
        push esi
        push edi
        push 0
        push pe
        push 1
        push page
        int 20h
        _emit 0x61
        _emit 0x00
        _emit 0x01
        _emit 0x00
        add esp, 16
        mov r, eax
        pop edi
        pop esi
        pop ebx
    }
    return r != 0 && (entry & 1UL) != 0;
}

static int IoReadable(ULONG Address, ULONG Bytes)
{
    return RdcuMsIbInSystem(Address, Bytes) &&
           IoPresent(Address) && IoPresent(Address + Bytes - 1UL);
}

/* The DDB's table and its entries are resident for the boot session.
   Get_DDB by name uses EAX=0 and EDI=name (VMM.H). */
const RDCU_MSBV_LINK *RdcuMsBkLink(void)
{
    static const char name[] = "RDCUMSBV";
    const char *p = name;
    const UCHAR *ddb;
    ULONG table;

    _asm {
        push ebx
        push esi
        push edi
        xor eax, eax
        mov edi, p
        xor ecx, ecx
        int 20h
        _emit 0x46
        _emit 0x01
        _emit 0x01
        _emit 0x00
        mov ddb, ecx
        pop edi
        pop esi
        pop ebx
    }
    if (!IoReadable((ULONG)ddb, RDCU_MSBV_DDB_REFERENCE + sizeof(ULONG))) {
        return 0;
    }
    table = *(const ULONG *)(ddb + RDCU_MSBV_DDB_REFERENCE);
    if (!IoReadable(table, RDCU_MSBV_LINK_SIZE) || (table & 3UL) != 0) {
        return 0;
    }
    return RdcuMsBrLink((const void *)table, RDCU_MSBV_LINK_SIZE);
}

void RDCU_MSBV_CALL RdcuMsBkByte(char Value)
{
    _asm {
        mov al, Value
        out 0E9h, al
    }
}
