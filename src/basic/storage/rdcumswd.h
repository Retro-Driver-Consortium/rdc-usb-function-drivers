/*
 * rdcumswd.h - the storage WDM front end's upper side (design record
 * 0029, sections 2 and 9; roadmap task 5.1): what the front end,
 * rdcumswd.c, passes the unit core's notices to.
 *
 * The front end is the function device on each mass storage interface
 * (question 588): it binds the unit core (RdcuMsClass), or on a Realtek
 * card reader the readers' module (RdcuRtsxClass), over the URB adapter
 * by the WDM host (src/adapt/rdcuclwh.h) and holds no device-kind logic.
 * What a system sees of a unit is its upper side's: the I/O Supervisor
 * side on Windows 98 and 95 (record 0027; tasks 5.4 and 5.3), the virtual
 * SCSI port on NT 3.1 to 4.0 (task 5.2), chosen at DriverEntry by the
 * platform helper (src/common/rdcuplat.h, record 0021). Both are made in
 * the x86 image: the I/O Supervisor side under VMM (rdcumsis.c and
 * rdcumsiv.c, record 0034, built with RDCUMS_WD_IOS), the NT side under NT
 * and not VMM (rdcumsnp.c, record 0029, section 11). Elsewhere, and under
 * VMM when the I/O Supervisor side is not taken (RdcuMsIvSide returns
 * NULL), the log side holds the place, which names each unit in the log
 * and does nothing else (question 631).
 *
 * Arrived, Left and Changed are called on the instance's executor, inside
 * the unit core's notice (rdcumsun.h): from inside it a side calls RdcuMsUnitInfo,
 * RdcuMsSetPoll, RdcuMsSetAttention and RdcuMsKeepSense only, and sends no
 * request. Fe is the front end's device: the same value for every notice
 * of one start of the device.
 *
 * Includes rdcumsun.h only; no kit header.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUMSWD_H
#define RDCUMSWD_H

#include "rdcumsun.h"

/* The most units of one interface: Bulk-Only's GET MAX LUN answers at most
   15 (USB Mass Storage Class Bulk-Only Transport 1.0, 3.2), so 16. */
#define RDCUMS_WD_UNITS     16

/* A side's table. Name, Arrived, Left and Changed are required; Begin,
   Request and Class may be NULL (the log side has none of them).

   Begin: at DriverEntry, once the side is chosen, with the driver object
   and registry path:
   what the side makes for the system before any device starts (the NT
   side's port device and its executor, task 5.2). 0, or the status
   DriverEntry fails with. Context: DriverEntry (PASSIVE_LEVEL, the
   system process).

   Request: every request the driver is given, before the front end looks
   at it: *Taken set to 1 when Dev is a device of the side's own, and the
   request is then the side's, its status returned; *Taken 0 otherwise,
   the request untouched. Context: the request's.

   Class: the class table the front end binds an interface with in place
   of Base, one of the front end's tables (RdcuMsClass, RdcuRtsxClass, or
   RdcuMsUwClass in an image with RDCUMS_WD_UAS):
   Base itself, or the side's own around Base's entries (the NT side's
   carries Base's entries and its own around them); NULL for the bases
   themselves. Read after Begin has returned 0.

   Pinned: 1 when the image may not be unloaded once Begin has returned 0
   (a device or a thread of the side's stands for the system's run).

   Children: the side's child devices of Fe (PDEVICE_OBJECTs), at most Max,
   each referenced and from then counted as given to the system, for the
   front end's answer to the bus relations query, whose memory the front
   end has taken before it asks (the I/O Supervisor side's child of each
   unit, record 0034, section 2.12); the count. NULL for a side with no
   children. Context: the query, PASSIVE_LEVEL.

   Gone: at Fe's removal, after its core is detached: the side's children
   of Fe that are left are deleted. NULL with Children. Context: the
   removal, PASSIVE_LEVEL. */
typedef struct RdcuMsWdSide {
    const char *Name;
    void      (*Arrived)(PVOID Fe, RDCUMS_UNIT *Unit);
    void      (*Left)(PVOID Fe, RDCUMS_UNIT *Unit);
    void      (*Changed)(PVOID Fe, RDCUMS_UNIT *Unit);
    long      (*Begin)(PVOID Driver, PVOID Path);
    long      (*Request)(PVOID Dev, PVOID Irp, int *Taken);
    const RDCUCL_CLASS *(*Class)(const RDCUCL_CLASS *Base);
    int         Pinned;
    unsigned long (*Children)(PVOID Fe, PVOID *Pdos, unsigned long Max);
    void      (*Gone)(PVOID Fe);
} RDCUMS_WD_SIDE;

/* The Realtek USB card readers' class table (src/manufacturer/storage/
   rtsxusb/rdcurtsx.c; design record 0022, section 15): the front end's
   second table, tried on a device whose interfaces no row of the unit
   core's RdcuMsClass matches (question 1230). Its instance makes a target
   unit of the unit core (rdcumsun.h) whose notices name the host the
   front end created for it, as a unit of RdcuMsClass's do. */
extern const RDCUCL_CLASS RdcuRtsxClass;

/* The unit core over UAS (record 0057), wrapped by the side as the
   other bases are. Attach/Detach/Work: work context of its own host. */
#if defined(RDCUMS_WD_UAS)
extern const RDCUCL_CLASS RdcuMsUwClass;
#endif

/* The side the front end chose at DriverEntry (for the log and the host
   test). Context: any, after DriverEntry. */
const RDCUMS_WD_SIDE *RdcuMsWdSide(void);

/* The system asked to query Fe's bus relations again (a side's child made
   or gone). Context: PASSIVE_LEVEL, while Fe stands. */
void RdcuMsWdRescan(PVOID Fe);

/* Fe's physical device object, the device the side writes its value for
   the port driver file under (a PDEVICE_OBJECT; record 0034, section 2.16,
   question 1122). Context: any, while Fe stands. */
PVOID RdcuMsWdPdo(PVOID Fe);
PVOID RdcuMsWdFdo(PVOID Fe);

/* The virtual SCSI port of Windows NT 3.1 to 4.0 (rdcumsnp.c; design
   record 0029, section 11; task 5.2), the side under NT in an x86 image:
   no NT before Windows 2000 runs a 64-bit image, so an amd64 image does
   not link it and takes the log side there. */
#if !defined(_WIN64)
extern const RDCUMS_WD_SIDE RdcuMsNtSide;
#endif

#endif /* RDCUMSWD_H */
