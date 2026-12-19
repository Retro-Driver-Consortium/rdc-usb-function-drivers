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

    DWORD result = VMM_RegQueryValueEx(key, (char *)name, 0, &actualKind,
                                       (PBYTE)data, &actualBytes);

    if (result != ERROR_SUCCESS && (result != ERROR_MORE_DATA || actualBytes <= *bytes))
        return 0;
    *kind = actualKind;
    *bytes = actualBytes;
    return 1;
}

static void RdcuPdRegClose(AC_U32 key)
{
    (void)VMM_RegCloseKey(key);
}
/* The VxD cannot call the WDM image before the hand-over is validated. */
static void RdcuPdLogRefusal(const RDCUSR_VX_WHY *why)
{
    const char *label = "rdcusrpd: hand-over refused, hex reason and operands";
    const char *hex = "0123456789abcdef";
    AC_U32 values[4];
    char line[96], *out = line;
    int i, shift;

    values[0] = why->Reason;
    values[1] = why->A;
    values[2] = why->B;
    values[3] = why->C;
    while (*label)
        *out++ = *label++;
    for (i = 0; i < 4; i++) {
        *out++ = ' ';
        for (shift = 28; shift >= 0; shift -= 4)
            *out++ = hex[(values[i] >> shift) & 15];
    }
    *out++ = '\n';
    *out = '\0';
    Out_Debug_String(line);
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
    RDCUSR_VX_WHY why;
    AC_U32 tag, key, kind, bytes = sizeof(entry);
    int have;

    key = RdcuPdRegOpen(RDCUSR_PD_DYN_DATA, RDCUSR_VX_ENTRY_KEY);
    if (!key)
        return 0;
    have = PdRead(key, RDCUSR_VX_BOOT_VALUE, RDCUSR_PD_DWORD, &tag, sizeof(tag)) &&
           RdcuPdRegQuery(key, RDCUSR_VX_ENTRY_VALUE, &kind, &entry, &bytes) &&
           kind == RDCUSR_PD_BINARY;
    RdcuPdRegClose(key);
    if (!have)
        return 0;
    if (!RdcuVpCheckEntry(&entry, bytes, tag, VxPagePresent, &why)) {
        RdcuPdLogRefusal(&why);
        return 0;
    }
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
