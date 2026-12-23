/* Shared serial port identity (record 0038, sections 11.4, 11.10 and 12).
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUSRID_H
#define RDCUSRID_H

#include "rdcusrif.h"
#include "rdcuclle.h"

#define RDCUSR_ID_BASE  18
#define RDCUSR_ID_CHARS (RDCUSR_ID_BASE + 9)

#define RDCUSR_ID_TEXT 128

typedef struct RdcuSrIdTrace {
    const char *Source;
    char Location[RDCUSR_ID_TEXT];
    char Instance[RDCUSR_ID_TEXT];
    char Route[RDCUSR_ID_TEXT];
    char Serial[RDCUSR_ID_TEXT];
} RDCUSR_ID_TRACE;

/* PASSIVE_LEVEL, before building any child identities. */
void RdcuSrIdInit(PKEVENT numberLock);

/* PASSIVE_LEVEL. With a trace, build a named NT port identity in a buffer
   of RDCUSR_ID_CHARS WCHARs. With NULL, build a child adapter identity in
   a buffer of RDCUSR_WD_ADAPTER_ID_CHARS WCHARs; nt then picks the NT
   Enum path for the devnode of record 0038, section 11.10. */
BOOLEAN RdcuSrIdentity(PDEVICE_OBJECT parent, PDEVICE_OBJECT lower, RDCUCL_DEV *dev,
                       const RDCUSR_PORT_INFO *info, int mosChannels, int nt, WCHAR *id,
                       RDCUSR_ID_TRACE *trace);

#endif /* RDCUSRID_H */
