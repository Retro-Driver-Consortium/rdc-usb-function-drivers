/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUSRPD_H
#define RDCUSRPD_H

#include "rdcusrvp.h"

#define RDCUSR_PD_DYN_DATA 0x80000006UL
#define RDCUSR_PD_BINARY   3
#define RDCUSR_PD_DWORD    4

AC_U32 RdcuPdLoadEntry(void);

#ifndef RDCUSRPD_VXD
/* The host test supplies the registry calls beneath the loader. */
AC_U32 RdcuPdRegOpen(AC_U32 root, const char *path);
int RdcuPdRegQuery(AC_U32 key, const char *name, AC_U32 *kind, void *data, AC_U32 *bytes);
void RdcuPdRegClose(AC_U32 key);
void RdcuPdLogRefusal(const RDCUSR_VX_WHY *why);
#endif

#endif
