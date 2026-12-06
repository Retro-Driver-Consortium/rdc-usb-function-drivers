/*
 * rdcuasmu.h - the UAS engine as the storage unit core's transport
 * (design record 0047, sections 3, 5 and 6; questions 1049, 1051 and
 * 1052): each command of the unit core given to the engine as an
 * RDCUUAS_REQ and its answer waited for, so that an instance of the unit
 * core attached over it (RdcuMsAttachOver, rdcumsun.h) serves the UAS
 * units in the unit core's form, as the I/O Supervisor side on Windows 98
 * and ME takes them.
 *
 * Pure: the class-driver contract and the two cores' interfaces, no
 * system's header. The host gives the engine's instance through Enter,
 * which counts the call so that its stop can wait for it, and Leave; the
 * transport holds the count across RdcuUasSubmit alone, never across its
 * wait (section 5).
 *
 * Contexts: RdcuUasMuInit in work context, before the unit core's
 * instance is attached; the transport's command (RDCUMS_XPORT's Command)
 * in work context of the unit core's instance, outside every lock, where
 * it waits on an event of the unit core's host (Host) for the engine's
 * completion, which runs in the engine's deferred or work context.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUASMU_H
#define RDCUASMU_H

#include "rdcumsun.h"
#include "rdcuasif.h"

/* The transport's state: the host's, standing from RdcuUasMuInit until the
   unit core's instance has been detached. Host is the unit core's host;
   Enter answers the engine's instance with the call counted, or NULL when
   none is admitted (the stop begun), and Leave ends the count. */
typedef struct RdcuUasMu {
    RDCUCL_HOST    *Host;
    RDCUCL_INST  *(*Enter)(PVOID Fe);
    void          (*Leave)(PVOID Fe);
    PVOID           Fe;
    PVOID         (*AllocPrefix)(ULONG Size, ULONG Clear); /* optional WDM pool allocation */
    ULONG           MaxXfer;                    /* negotiated engine capacity */
    ULONG           IosPieceBytes;              /* optional cap shared with the IOS side */
    ULONG           Count;                      /* the units, by place */
    ULONG           Lun[RDCUUAS_MAX_LUNS];      /* the engine's number of each */
} RDCUUAS_MU;

/* Mu filled from the engine's list of units, and Xport over it: its
   command RdcuUasMuCommand, its context Mu, its units the list's count
   (at most RDCUUAS_MAX_LUNS), its largest command the engine's; Vendor
   and Product 0, the host's to fill. Context: work. */
void RdcuUasMuInit(RDCUUAS_MU *Mu, RDCUCL_HOST *Host, RDCUCL_INST *(*Enter)(PVOID Fe),
                   void (*Leave)(PVOID Fe), PVOID Fe, const RDCUUAS_LUN_INFO *Info, RDCUMS_XPORT *Xport);

/* The transport's command (rdcumsun.h, RDCUMS_XPORT): the command given
   to the engine and answered. Context: work of the unit core's instance;
   no lock held. May wait. */
void RdcuUasMuCommand(void *Context, RDCUMS_XCMD *Cmd);
ULONG RdcuUasMuBridgeHeader(void);
void RdcuUasMuSubmit(void *Context, const RDCUMS_XCMD *Cmd,
                     RDCUMS_XDONE Done, void *DoneContext);

#endif /* RDCUASMU_H */
