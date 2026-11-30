/*
 * rdcuclhdr.c - one of the class-driver contract's three headers compiled as
 * a host file includes it (roadmap task 1.2; questions 906 and 907): the
 * kit's ntddk.h first when RDCUCL_HDR_KIT is defined, then the header named
 * by RDCUCL_HDR_LE, RDCUCL_HDR_SV or RDCUCL_HDR_EN, with no clash of types
 * or names. The three headers include only rdcutypes.h, which keeps the
 * kit's own base types when a kit header has been read first.
 *
 * Build with scripts/test-contract.ps1; nothing is linked or run.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#if defined(RDCUCL_HDR_KIT)
#include <ntddk.h>
#endif

#if defined(RDCUCL_HDR_LE)
#include "rdcuclle.h"
#elif defined(RDCUCL_HDR_SV)
#include "rdcuclsv.h"
#elif defined(RDCUCL_HDR_EN)
#include "rdcuclen.h"
#else
#error one of RDCUCL_HDR_LE, RDCUCL_HDR_SV or RDCUCL_HDR_EN is needed
#endif

/* ISO C asks for one external definition in a unit; Open Watcom 2's -za
   holds a unit of only declarations to it. Nothing is linked. */
int RdcuClHeaderUnit;
