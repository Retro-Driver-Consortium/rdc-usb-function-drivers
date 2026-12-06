/*
 * rdcumsnp.h - the storage upper side on Windows NT 3.1 to 4.0, the virtual
 * SCSI port (design record 0029, section 11; roadmap task 5.2): what its
 * two files, rdcumsnp.c and rdcumsns.c, give each other and the host test.
 *
 * rdcumsnp.c is the side: \Device\ScsiPortN, through which NT's disk.sys
 * and cdrom.sys find and reach the USB mass storage slots, carried from
 * WINUSB 1.4-pre's src/nt/src/ntscsi.c; the side's table RdcuMsNtSide
 * (rdcumswd.h); one thread of its own, the slot layer's one executor; and
 * the class table the front end binds an interface with, the unit core's
 * entries with the side's around them.
 *
 * rdcumsns.c is the slot layer, rdcumssl.c, built unchanged for the side:
 * its calls of the unit core renamed to the RdcuMsNt* calls below and its
 * three notices to the RdcuMsNs* names, so that the front end's notices
 * stay the image's and the side passes them on; and the few services of
 * the interim seam it calls (UsbLog, UsbMem*, PUTBE16, PUTBE32,
 * OsGetConfig, OsTimeMs, UsbNotifyChange).
 *
 * The unit core's calls marked "work" are made on the instance's executor
 * (rdcumsun.h); the slot layer runs on one executor for the image
 * (record 0016, section 5, question 307). On the WDM host each instance
 * has an executor of its own (src/adapt/rdcuclwh.h), so each RdcuMsNt*
 * call is made directly when the instance whose unit it names is the one
 * the slot layer runs for at that moment, and otherwise carried to that
 * instance's executor and waited for (record 0029, section 11.2).
 *
 * Includes rdcumsun.h only; no kit header.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUMSNP_H
#define RDCUMSNP_H

#include "rdcumsun.h"

/* The partitions a slot's placeholder medium has until the disk driver has
   read its table (WINUSB 1.4-pre's ntscsi.c, MaxPartitions, 24), and the
   longest the side's executor waits between two turns (its worker's
   200 ms, ntmain.c). */
#define RDCUMS_NT_PARTS         24UL
#define RDCUMS_NT_TURN_MS       200UL

/* One turn of the side's executor: the slot layer's service (its queue,
   then the media work of its slots). Run by the side's thread at each
   wake and every RDCUMS_NT_TURN_MS; called by the host test, which runs no
   thread. Context: PASSIVE_LEVEL, a system thread; no lock held. */
void RdcuMsNtTurn(void);

/* Execute a pending PnP volume command. PASSIVE_LEVEL on the volume
   thread, with no slot gate held. Also driven by the small kernel. */
void RdcuMsNtEjectTurn(void);

/* The slot layer's calls of the unit core (rdcumsns.c renames them to
   these), each with the meaning and the answer of its rdcumsun.h name.
   Context: wherever the slot layer runs (above). */
void          RdcuMsNtUnitInfo(RDCUMS_UNIT *Unit, RDCUMS_UNIT_INFO *Out);
void          RdcuMsNtExecute(RDCUMS_INST *Inst, RDCUMS_REQ *Req);
RDCUCL_STATUS RdcuMsNtFlush(RDCUMS_UNIT *Unit);
RDCUCL_STATUS RdcuMsNtPrepare(RDCUMS_UNIT *Unit);
RDCUCL_STATUS RdcuMsNtRemove(RDCUMS_UNIT *Unit);
void          RdcuMsNtSetPoll(RDCUMS_UNIT *Unit, ULONG Ms, ULONG Flags);
void          RdcuMsNtSetAttention(RDCUMS_UNIT *Unit);
void          RdcuMsNtKeepSense(RDCUMS_UNIT *Unit, const UCHAR *Sense);
void          RdcuMsNtUnitWork(RDCUMS_UNIT *Unit);

/* The slot layer's notices (rdcumssl.c's RdcuMsUnitArrived, RdcuMsUnitLeft
   and RdcuMsMediumChanged, renamed by rdcumsns.c): the side calls them
   from its own, with the slot layer held for the instance. */
void          RdcuMsNsArrived(RDCUCL_HOST *Host, RDCUMS_UNIT *Unit);
void          RdcuMsNsLeft(RDCUCL_HOST *Host, RDCUMS_UNIT *Unit);
void          RdcuMsNsChanged(RDCUCL_HOST *Host, RDCUMS_UNIT *Unit);
int           RdcuMsNsSlot(RDCUMS_UNIT *Unit);   /* under the slot gate, -1 if unassigned */

#endif /* RDCUMSNP_H */
