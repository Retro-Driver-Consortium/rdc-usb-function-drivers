/*
 * rdcusrml.c - the list of modules rdcuser.sys is built with (rdcusrmd.h;
 * design record 0013, sections 3 and 15; record 0038, section 7): the
 * four bridges of src/manufacturer/serial.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include "rdcusrmd.h"

extern const RDCUSR_MODULE RdcuSrFtdi;
extern const RDCUSR_MODULE RdcuSrPl2303;
extern const RDCUSR_MODULE RdcuSrCp210x;
extern const RDCUSR_MODULE RdcuSrCh34x;

const RDCUSR_MODULE *const RdcuSrModules[] = { &RdcuSrFtdi, &RdcuSrPl2303, &RdcuSrCp210x, &RdcuSrCh34x, 0 };
