/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Win32 printer transport, direct or through the Windows 95 gateway.
 */
#ifndef RDCUPRGW_H
#define RDCUPRGW_H
HANDLE RdcuPrOpen(DWORD number, BOOL writing);
void RdcuPrClose(HANDLE door);
BOOL RdcuPrControl(HANDLE door, DWORD code, void *in, DWORD inLen,
                   void *out, DWORD outLen, DWORD *got);
BOOL RdcuPrData(HANDLE door, BOOL writing, void *data, DWORD length, DWORD *got);
#endif
