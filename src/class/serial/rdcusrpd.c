/*
 * rdcusrpd.c - VCOMM's dynamic port driver (record 0038, section 11).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include "rdcusrpd.h"

#ifdef RDCUSRPD_VXD
#include <basedef.h>
#include <vmm.h>
#include <vmmreg.h>
#include <vcomm.h>
#include "rdcusrvpg.h"

void PdControl(void);
Declare_Virtual_Device("RDCUSRPD", RDCUSRPD, PdControl, UNDEFINED_DEVICE_ID,
                       UNDEFINED_INIT_ORDER, 0, 0, 0)

typedef char PdRegistryConstants[
    RDCUSR_PD_DYN_DATA == HKEY_DYN_DATA &&
    RDCUSR_PD_BINARY == REG_BINARY && RDCUSR_PD_DWORD == REG_DWORD ? 1 : -1];

static AC_U32 RdcuPdRegOpen(AC_U32 root, const char *path)
{
    VMMHKEY key;

    return VMM_RegOpenKey(root, (char *)path, &key) == ERROR_SUCCESS ? key : 0;
}

static int RdcuPdRegQuery(AC_U32 key, const char *name, AC_U32 *kind, void *data, AC_U32 *bytes)
{
    DWORD actualKind, actualBytes = *bytes;

    if (VMM_RegQueryValueEx(key, (char *)name, 0, &actualKind,
                            (PBYTE)data, &actualBytes) != ERROR_SUCCESS)
        return 0;
    *kind = actualKind;
    *bytes = actualBytes;
    return 1;
}

static void RdcuPdRegClose(AC_U32 key)
{
    (void)VMM_RegCloseKey(key);
}
#else
#define VxPagePresent RdcuVxPagePresent
#endif

static int PdRead(AC_U32 key, const char *name, AC_U32 kind, void *data, AC_U32 bytes)
{
    AC_U32 actualKind, actualBytes = bytes;

    return RdcuPdRegQuery(key, name, &actualKind, data, &actualBytes) &&
           actualKind == kind && actualBytes == bytes;
}

AC_U32 RdcuPdLoadEntry(void)
{
    RDCUSR_VX_ENTRY entry;
    AC_U32 tag, key;
    int have;

    key = RdcuPdRegOpen(RDCUSR_PD_DYN_DATA, RDCUSR_VX_ENTRY_KEY);
    if (!key)
        return 0;
    have = PdRead(key, RDCUSR_VX_BOOT_VALUE, RDCUSR_PD_DWORD, &tag, sizeof(tag)) &&
           PdRead(key, RDCUSR_VX_ENTRY_VALUE, RDCUSR_PD_BINARY, &entry, sizeof(entry));
    RdcuPdRegClose(key);
    if (!have || !RdcuVpCheckEntry(&entry, sizeof(entry), tag) ||
        !RdcuVpCheckImage(&entry, VxPagePresent))
        return 0;
    return entry.DriverControl;
}

#ifdef RDCUSRPD_VXD
static int PdInit(void)
{
    AC_U32 control = RdcuPdLoadEntry();
    ULONG savedStack, registered;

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
