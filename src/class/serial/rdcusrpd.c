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
/* The linker copies DDB_SDK_Version into the LE header, and Windows 95's
   VxD loader takes 0300h to 0400h there. The 98 kit's own value, 040Ah,
   is refused without a message. For 0400h it also wants 'Prev' in
   DDB_Prev, which VMM.INC's form sets and the C declaration leaves out
   (record 0038, section 11.2). */
#define PD_SDK_VERSION 0x0400

/* Give the image check the stamp independently of the linked DDB. */
#define PD_STRING_INNER(value) #value
#define PD_STRING(value) PD_STRING_INNER(value)
#pragma message("RDCUSRPD SDK_VERSION=" PD_STRING(PD_SDK_VERSION))

/* The plain declaration leaves the SDK version zero. The table form
 * counts a null pointer argument as one service. */
struct VxD_Desc_Block RDCUSRPD_DDB = {
    0, PD_SDK_VERSION, UNDEFINED_DEVICE_ID,
    DDK_VERSION >> 8, DDK_VERSION & 0xFF, 0,
    "RDCUSRPD", UNDEFINED_INIT_ORDER, (ULONG)PdControl,
    0, 0, 0, 0, 0,                   /* API entries and reference data */
    0, 0, 0, 'Prev',                 /* service tables, previous DDB */
    sizeof(struct VxD_Desc_Block), 'Rsv1', 'Rsv2', 'Rsv3'
};

typedef char PdRegistryConstants[
    RDCUSR_VX_HKLM == HKEY_LOCAL_MACHINE &&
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

    /* VCOMM loads the stub for a child only after Begin publishes. */
    key = RdcuPdRegOpen(RDCUSR_VX_HKLM, RDCUSR_VX_ENTRY_KEY);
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
