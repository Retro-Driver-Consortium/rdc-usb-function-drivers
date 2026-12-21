/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUSR_VX_HOST_H
#define RDCUSR_VX_HOST_H

#define VX_CONTROL_ADDRESS  0xc0001000UL
#define VX_IDENTITY_ADDRESS 0xc0002000UL
#define VX_ENTRY_PAGE RdcuVxPagePresent

#define HKEY_LOCAL_MACHINE RDCUSR_VX_HKLM
#define ERROR_SUCCESS 0UL
#define ERROR_FILE_NOT_FOUND 2UL
#include <ntddk.h>

typedef unsigned long DWORD, VMMHKEY;
typedef unsigned char *PBYTE;

void RdcuWtSetBootTag(AC_U32 tag);
#define VX_SET_BOOT_TAG(tag) RdcuWtSetBootTag(tag)

DWORD VMM_RegCreateKey(VMMHKEY root, const char *path, VMMHKEY *key);
DWORD VMM_RegOpenKey(VMMHKEY root, const char *path, VMMHKEY *key);
DWORD VMM_RegDeleteValue(VMMHKEY key, const char *name);
DWORD VMM_RegSetValueEx(VMMHKEY key, const char *name, DWORD reserved,
                      DWORD type, PBYTE data, DWORD bytes);
DWORD VMM_RegCloseKey(VMMHKEY key);

#endif
