/*
 * rdcumsuw.h - private UAS path of the storage image (record 0057).
 * Included after wdm.h; x86 only, under RDCUMS_WD_UAS.
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUMSUW_H
#define RDCUMSUW_H
#include "rdcuclwh.h"
#include "rdcuasmu.h"

typedef struct RdcuMsUw {
    RDCUCL_HOST *EngHost;
    RDCUCL_INST *Inst;
    KSPIN_LOCK Lock;
    KEVENT NoUsers;
    ULONG Users;
    RDCUUAS_MU Mu;
    RDCUMS_XPORT Xport;
} RDCUMS_UW;

/* Start/Units/Stop/Delete: work context, system process, serialised by
   the front end's start/stop requests. Start creates and starts only the
   engine; Units initialises the transport before the unit host starts.
   Stop closes admission, drains counted calls and stops only the engine.
   Delete follows the unit host's stop, unpublication and deletion. */
RDCUCL_STATUS RdcuMsUwStart(RDCUMS_UW *Uw, PDEVICE_OBJECT Lower, PDEVICE_OBJECT Pdo,
                            const ULONG *Values);
void RdcuMsUwUnits(RDCUMS_UW *Uw, RDCUCL_HOST *Host);
/* Close only admission before the power worker is drained. */
void RdcuMsUwClose(RDCUMS_UW *Uw);
void RdcuMsUwStop(RDCUMS_UW *Uw);
void RdcuMsUwDelete(RDCUMS_UW *Uw);
/* Enter/Leave: work or deferred context, no lock held. Count across the
   engine's submit only, never a wait. NULL after Stop begins. */
RDCUCL_INST *RdcuMsUwEnter(PVOID Uw);
void RdcuMsUwLeave(PVOID Uw);
/* The unit table's Attach finds its transport through the front end's
   published unit host. Context: work, during Attach while Host stands. */
RDCUMS_XPORT *RdcuMsWdTransport(RDCUCL_HOST *Host);
#endif
