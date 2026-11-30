/*
 * rdcusrtm.c - the list of modules of the test program rdcusrtv (rdcusrmd.h;
 * design record 0013, sections 3 and 15): the four bridges.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include "rdcusrmd.h"

extern const RDCUSR_MODULE RdcuSrFtdi;
extern const RDCUSR_MODULE RdcuSrPl2303;
extern const RDCUSR_MODULE RdcuSrCp210x;
extern const RDCUSR_MODULE RdcuSrCh34x;

const RDCUSR_MODULE *const RdcuSrModules[] = { &RdcuSrFtdi, &RdcuSrPl2303, &RdcuSrCp210x, &RdcuSrCh34x, 0 };
