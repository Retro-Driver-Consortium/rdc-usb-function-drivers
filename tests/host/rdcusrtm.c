/*
 * rdcusrtm.c - the list of modules of the test program rdcusrtv (rdcusrmd.h;
 * design record 0013, sections 3 and 15): the bridge modules.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include "rdcusrmd.h"

extern const RDCUSR_MODULE RdcuSrFtdi;
extern const RDCUSR_MODULE RdcuSrPl2303;
extern const RDCUSR_MODULE RdcuSrCp210x;
extern const RDCUSR_MODULE RdcuSrCh34x;

extern const RDCUSR_MODULE RdcuSrMct;
extern const RDCUSR_MODULE RdcuSrBelkin;
extern const RDCUSR_MODULE RdcuSrArk;
extern const RDCUSR_MODULE RdcuSrOti;
extern const RDCUSR_MODULE RdcuSrFintek;
extern const RDCUSR_MODULE RdcuSrMcs78;
extern const RDCUSR_MODULE RdcuSrMcs77;
extern const RDCUSR_MODULE RdcuSrMcs7715;
extern const RDCUSR_MODULE RdcuSrExar;

const RDCUSR_MODULE *const RdcuSrModules[] = {
    &RdcuSrFtdi, &RdcuSrPl2303, &RdcuSrCp210x, &RdcuSrCh34x,
    &RdcuSrMct, &RdcuSrBelkin, &RdcuSrArk, &RdcuSrOti,
    &RdcuSrFintek, &RdcuSrMcs78, &RdcuSrMcs77, &RdcuSrMcs7715, &RdcuSrExar, 0
};
