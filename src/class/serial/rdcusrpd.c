/*
 * rdcusrpd.c - VCOMM's dynamic port driver (record 0038, section 11).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include "rdcusrpd.h"

AC_U32 RdcuPdEntry(const RDCUSR_VX_ENTRY *backup, const RDCUSR_VX_ENTRY *primary,
                   AC_U32 bytes, AC_U32 tag)
{
    const RDCUSR_VX_ENTRY *entry = primary ? primary : backup;

    if (entry == 0 || !RdcuVpCheckEntry(entry, bytes, tag))
        return 0;
    return entry->DriverControl;
}

#ifdef RDCUSRPD_VXD
#include <basedef.h>
#include <vmm.h>
#include <vmmreg.h>
#include <vcomm.h>

void PdControl(void);
Declare_Virtual_Device("RDCUSRPD", RDCUSRPD, PdControl, UNDEFINED_DEVICE_ID,
                       UNDEFINED_INIT_ORDER, 0, 0, 0)

/* A malformed value cannot be treated as missing and replaced by HKLM. */
static LONG PdRead(VMMHKEY key, char *name, DWORD kind, void *data, DWORD bytes)
{
    DWORD actualKind;
    DWORD actualBytes = bytes;
    LONG result = VMM_RegQueryValueEx(key, name, 0, &actualKind, (PBYTE)data, &actualBytes);

    if (result == ERROR_SUCCESS && (actualKind != kind || actualBytes != bytes))
        return ERROR_CANTREAD;
    return result;
}

static int PdInit(void)
{
    VMMHKEY key;
    RDCUSR_VX_ENTRY entry;
    AC_U32 tag, control;
    LONG result;
    ULONG savedStack, registered;

    if (VMM_RegOpenKey(HKEY_DYN_DATA, RDCUSR_VX_ENTRY_KEY, &key) != ERROR_SUCCESS)
        return 0;
    result = PdRead(key, RDCUSR_VX_BOOT_VALUE, REG_DWORD, &tag, sizeof(tag));
    if (result != ERROR_SUCCESS) {
        (void)VMM_RegCloseKey(key);
        return 0;
    }

    result = PdRead(key, RDCUSR_VX_ENTRY_VALUE, REG_BINARY, &entry, sizeof(entry));
    (void)VMM_RegCloseKey(key);
    if (result == ERROR_FILE_NOT_FOUND) {
        if (VMM_RegOpenKey(HKEY_LOCAL_MACHINE, RDCUSR_VX_ENTRY_BACKUP, &key) != ERROR_SUCCESS)
            return 0;
        result = PdRead(key, RDCUSR_VX_ENTRY_VALUE, REG_BINARY, &entry, sizeof(entry));
        (void)VMM_RegCloseKey(key);
        control = result == ERROR_SUCCESS ? RdcuPdEntry(&entry, 0, sizeof(entry), tag) : 0;
    } else {
        control = result == ERROR_SUCCESS ? RdcuPdEntry(0, &entry, sizeof(entry), tag) : 0;
    }
    if (control == 0)
        return 0;

    /* VxDCall embeds the service ordinal. Keep the C stack across it. */
    _asm pushad
    _asm mov savedStack, esp
    _asm push control
    VxDCall(_VCOMM_Register_Port_Driver)
    _asm mov esp, savedStack
    _asm mov [esp + 28], eax
    _asm popad
    _asm mov registered, eax
    return registered != 0;
}

/* VMM passes the message in EAX and reads carry on return. */
void __declspec(naked) PdControl(void)
{
    _asm {
        cmp eax, SYS_DYNAMIC_DEVICE_INIT
        je initialize
        cmp eax, SYS_DYNAMIC_DEVICE_EXIT
        je refuse
        cmp eax, W32_DEVICEIOCONTROL
        jne accept
        xor eax, eax
    accept:
        clc
        ret
    refuse:
        stc
        ret
    initialize:
        pushad
        call PdInit
        mov [esp + 28], eax
        popad
        cmp eax, 1
        ret
    }
}
#endif
