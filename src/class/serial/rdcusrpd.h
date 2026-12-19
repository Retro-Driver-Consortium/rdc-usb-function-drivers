/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUSRPD_H
#define RDCUSRPD_H

#include "rdcusrvp.h"

/* Pure. A null primary means absent. A present but invalid primary
   must fail even if a persistent copy is available. */
AC_U32 RdcuPdEntry(const RDCUSR_VX_ENTRY *backup, const RDCUSR_VX_ENTRY *primary,
                   AC_U32 bytes, AC_U32 tag);

#endif
