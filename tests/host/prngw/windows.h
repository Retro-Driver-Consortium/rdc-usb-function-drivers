/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * The transport test's Win32 boundary, no system library linked.
 */
#ifndef PR_TEST_WINDOWS_H
#define PR_TEST_WINDOWS_H
#include <stddef.h>
typedef unsigned long DWORD;
typedef unsigned char BYTE;
typedef int BOOL;
typedef void *HANDLE;
#define TRUE 1
#define FALSE 0
#define INVALID_HANDLE_VALUE ((HANDLE)-1)
#define GENERIC_READ 0x80000000UL
#define GENERIC_WRITE 0x40000000UL
#define FILE_SHARE_READ 1
#define FILE_SHARE_WRITE 2
#define OPEN_EXISTING 3
#define LPTR 0x40
void *LocalAlloc(unsigned int flags, size_t size);
void *LocalFree(void *p);
HANDLE CreateFileA(const char *, DWORD, DWORD, void *, DWORD, DWORD, HANDLE);
BOOL CloseHandle(HANDLE);
BOOL DeviceIoControl(HANDLE, DWORD, void *, DWORD, void *, DWORD, DWORD *, void *);
void Sleep(DWORD);
DWORD GetLastError(void);
BOOL WriteFile(HANDLE, const void *, DWORD, DWORD *, void *);
BOOL ReadFile(HANDLE, void *, DWORD, DWORD *, void *);
#endif
