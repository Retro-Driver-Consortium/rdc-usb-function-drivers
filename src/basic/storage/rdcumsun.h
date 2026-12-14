/*
 * rdcumsun.h - the storage unit core's interface (design record 0016,
 * sections 5, 18 and 19; record 0016, section 6, steps 5 and 6).
 *
 * The unit core, rdcumsco.c, is the transports (Bulk-Only and CBI) and the
 * logical units of each mass storage interface: an instance an interface,
 * a unit a logical unit. It knows no target number, no system's disk
 * policy and no partition. A host binds an instance by the core's class
 * table, RdcuMsClass (the class-driver contract, src/include/rdcuclen.h),
 * reaches a unit through the calls below, and is told of a unit's
 * arrival, its leaving and a medium's change through the three notices it
 * defines. An instance may also be attached over an engine the host gives
 * in place of an interface's pipes (RdcuMsAttachOver, design record 0047):
 * the UAS engine in the UAS image on Windows 98 and ME.
 *
 * Since step 6 the core is on the contract (src/include): the lower edge,
 * the services and the entries, with no header of rdc-usb-core's interim
 * seam. The slot layer, rdcumssl.c, is a host of it: the fixed table of
 * targets of rdcumssc.h, made of these calls, for the hosts that reach the
 * core through the glue, rdcumssg.c, the seam host's twin
 * (src/adapt/rdcuclch.h) and the adapter of the lower edge.
 *
 * Contexts, in the words of the contract and of design record 0016,
 * section 5: "work" is the executor that runs the instance's entries; a
 * call marked so is made from it, outside the instance's entries, one at a
 * time, and counts as a work entry (no Detach is entered inside it).
 * RdcuMsSubmit is also called in deferred context; RdcuMsUnitInfo is not,
 * the unit's fields written by the work context unlocked (record 0016,
 * section 19), so a host reading from elsewhere keeps its own copy. No
 * call is made with the instance's lock held, but RdcuMsTargetChanged
 * (below). A notice is made from inside
 * the core's Attach, Work or Detach, or from inside RdcuMsUnitWork; from
 * inside it a host calls RdcuMsUnitInfo, RdcuMsSetPoll, RdcuMsSetAttention
 * and RdcuMsKeepSense only, and sends no request.
 *
 * A medium's change (design record 0022, sections 2, 4 and 13): each unit
 * counts its media (its generation, RDCUMS_UNIT_INFO's MediumGen) and keeps
 * the watch of rdcumscw.h. The generation moves at every sign that the
 * medium may not be the one the system was told of; each request is
 * stamped with the generation told when it is made, by its host
 * (RDCUMS_RQ_STAMPED) or else by the core when it is given; and a request
 * whose stamp is not the unit's generation is answered CHECK CONDITION,
 * UNIT ATTENTION 06h/28h, its command not sent, every one queued for the
 * earlier medium and not only the first. INQUIRY, REQUEST SENSE and REPORT
 * LUNS pass. A host that may take a request between a CHANGED answered
 * and its delivery to the system stamps its requests itself, from the
 * generation it has delivered (Told, below).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUMSUN_H
#define RDCUMSUN_H

#include "rdcuclen.h"
#include "rdcustim.h"

typedef struct RdcuClInst RDCUMS_INST;      /* an instance: one interface (RDCUCL_INST) */
typedef struct _RDCUMS_UNIT RDCUMS_UNIT;    /* a logical unit of an instance */

/* A request's Status: the SRB numbers of roadmap question 122, under this
   interface's names; RDCUMS_S_SENSE_VALID is a bit beside them. */
#define RDCUMS_S_SUCCESS            0x01
#define RDCUMS_S_ABORTED            0x02
#define RDCUMS_S_ERROR              0x04
#define RDCUMS_S_BUSY               0x05
#define RDCUMS_S_INVALID_REQUEST    0x06
#define RDCUMS_S_TIMEOUT            0x09    /* a scoped command or send gate expired */
#define RDCUMS_S_NO_DEVICE          0x08    /* the device went, or is going */
#define RDCUMS_S_REQUEST_FLUSHED    0x16
#define RDCUMS_S_RESOURCE           0x3D    /* private deferred buffer unavailable before submit */
#define RDCUMS_S_ISOLATED           0x3E    /* scoped work returned with private ownership outstanding */
#define RDCUMS_S_KEPT               0x3F    /* the layer below kept a transfer of the instance for
                                               the rest of the run (rdcuclle.h, the drain rule):
                                               the request's buffer may be one of them, and the
                                               host leaves it alone for the run (roadmap
                                               questions 126 and 507) */
#define RDCUMS_S_SENSE_VALID        0x80    /* Sense holds SenseLength bytes */

/* A request's Direction: the values of SCSI_DIR_NONE, _IN and _OUT of
   rdcumssc.h. */
#define RDCUMS_DIR_NONE             0
#define RDCUMS_DIR_IN               1
#define RDCUMS_DIR_OUT              2

/* A request's Flags. */
#define RDCUMS_RQ_QUIET             0x01    /* the host's own command (a partition read): sent
                                               as it is, its sense data read into the request,
                                               nothing of the unit read or changed: the watch
                                               not asked, no kept sense, no medium state; a
                                               sign of a medium's change it is answered is
                                               counted (design record 0022, section 13) */
#define RDCUMS_RQ_STAMPED           0x02    /* Stamp is the host's: the generation of the unit
                                               the host had delivered to its system when the
                                               request was made */
#define RDCUMS_RQ_CONTINUE_IO       0x04    /* a later piece of an I/O already run by Work */
#define RDCUMS_RQ_ASYNC_DISK        0x10    /* own-IOS timed READ/WRITE piece */
#define RDCUMS_RQ_TIMED             0x08    /* Timing is supplied by the own-IOS side */

/* RdcuMsSetPoll's flags. */
#define RDCUMS_POLL_FIXED           0x01    /* the system was shown the medium as fixed: a
                                               medium found gone is a change even when none was
                                               ready */
#define RDCUMS_POLL_ATTENTION       0x02    /* read no more: a unit attention for a medium change
                                               that the poll takes from the device moves the
                                               unit's generation, told at its next request
                                               whatever the flag (design record 0022, section 13;
                                               roadmap question 853) */
#define RDCUMS_POLL_WORK            0x04    /* the unit's media work is made by the instance's
                                               Work, which answers the next poll's time; without
                                               it the host makes it, by RdcuMsUnitWork (roadmap
                                               question 509) */

#define RDCUMS_PROTOCOL_UAS         0x62

/* What a unit is, copied (RdcuMsUnitInfo). */
typedef struct _RDCUMS_UNIT_INFO {
    RDCUMS_INST *Inst;          /* its instance, for RdcuMsExecute and RdcuMsSubmit */
    RDCUCL_HOST *Host;          /* the handle the instance was attached with */
    UCHAR       Number;         /* the logical unit number */
    UCHAR       Type;           /* the peripheral device type, 0 for every disk type (0, 7, 0Eh) */
    UCHAR       Removable;      /* the device's own RMB bit (80h), or 0 */
    UCHAR       MediumReady;
    UCHAR       WriteProtect;
    UCHAR       Prepared;       /* made ready for removal (RdcuMsPrepare, RdcuMsRemove) */
    UCHAR       Resetting;      /* the device is being reset */
    UCHAR       Gone;           /* the instance is going, or a transfer of it is kept */
    UCHAR       Accessed;       /* a read or write succeeded since the unit arrived or was prepared */
    UCHAR       SenseValid;     /* Sense is kept for the unit's next REQUEST SENSE */
    UCHAR       Protocol;       /* the interface protocol: 50h Bulk-Only, 0 or 1 CBI;
                                   RDCUMS_PROTOCOL_TARGET for a target unit */
    UCHAR       Reader;         /* a card reader's unit, never to be shown as fixed: its device
                                   has more than one logical unit, it had no medium at its
                                   arrival, or it is a target unit (roadmap questions 456, 849
                                   and 854) */
    ULONG       BlockSize;
    ULONG       LastLba;        /* FFFFFFFFh at or past 2 TB, as READ CAPACITY(10) answers */
    ULONG       LastLbaLow;     /* the last block's full address, low and high halves */
    ULONG       LastLbaHigh;
    ULONG       MediumGen;      /* the unit's own count of its media, from 1 at its arrival: its
                                   generation, moved at every sign of a medium's change */
    ULONG       MaxXfer;        /* bytes of data in one command to the device */
    ULONG       IosBridgeHeader; /* optional deferred bridge storage */
    ULONG       IosPieceBytes;  /* optional own-IOS data piece cap */
    ULONG       Identity;       /* the device's identity, its logical unit number in bits 31-28 */
    UCHAR       Inquiry[36];    /* INQUIRY's answer at the arrival, RMB set */
    UCHAR       Sense[18];      /* the kept sense data, when SenseValid */
} RDCUMS_UNIT_INFO;

typedef struct _RDCUMS_REQ RDCUMS_REQ;

/* Optional own-IOS bridge header and DMA lease. Deferred or work,
   no lock held. Return each successful Take with the same timing
   identity, after clean handback or when storage is kept for the session. */
typedef struct _RDCUMS_PRIVATE {
    void *(*Take)(void *Context, const RDCUST_TIMING *Timing);
    void (*Put)(void *Memory, const RDCUST_TIMING *Timing, BOOLEAN Kept);
} RDCUMS_PRIVATE;

#if defined(RDCU_IOS_INSTRUMENT) || defined(RDCU_IOS_PERF)
#include "rdcuiotr.h"
#endif

/* A request (RdcuMsExecute, RdcuMsSubmit). The host fills Unit to Context,
   and Stamp with RDCUMS_RQ_STAMPED; the core answers Status, ScsiStatus,
   SenseLength, Transferred and Told. Next is the core's while the request
   is queued. */
struct _RDCUMS_REQ {
#ifdef RDCU_IOTR
    RDCU_IOTICK TraceGather;
    RDCU_IOTICK TracePreviousDone;
    RDCU_IOTICK TraceEngineDone;
#ifdef RDCU_IOS_PERF
    RDCU_IOT_SPLIT TraceSplit;
    ULONG       TraceUrbs;
    int         TraceDisk;
#endif
#endif
    RDCUMS_UNIT *Unit;
    UCHAR       Cdb[16];
    UCHAR       CdbLength;
    UCHAR       Direction;      /* RDCUMS_DIR_* */
    UCHAR       Flags;          /* RDCUMS_RQ_* */
    UCHAR       SenseRoom;      /* bytes at Sense: at least 18 */
    void       *Data;           /* an address; no page list (record 0016, section 4) */
    ULONG       DataLength;
    ULONG       TimeoutMs;      /* 0: the core's own; else the bound of each transfer of the data and
                                   status stages, in place of 20 s */
    RDCUST_TIMING Timing;       /* with RDCUMS_RQ_TIMED */
    RDCUST_PROOF Proof;         /* answered for a scoped request */
    UCHAR      *Sense;          /* the host's buffer; 18 bytes filled */
    void      (*Complete)(RDCUMS_REQ *Req);     /* RdcuMsSubmit: called once, in work context */
    void       *Context;        /* the host's */
    const RDCUMS_PRIVATE *AsyncPrivate; /* only for RDCUMS_RQ_ASYNC_DISK */
    RDCUMS_REQ *Next;
    UCHAR       Status;         /* RDCUMS_S_* */
    UCHAR       ScsiStatus;
    UCHAR       SenseLength;
    UCHAR       Pad;
    UCHAR       AsyncWasDirty;  /* the core's: Dirty before this async write, or 1 for a read */
    UCHAR       AsyncDataMoved; /* the core's: data movement kept across the async REQUEST SENSE */
    ULONG       Transferred;
    ULONG       Stamp;          /* the generation told when the request was made: the host's with
                                   RDCUMS_RQ_STAMPED, else written by the core when RdcuMsSubmit
                                   queues it or RdcuMsExecute is called */
    ULONG       Told;           /* answered: the generation the unit's system had been told of when
                                   the request was answered, the one a CHANGED told; not written
                                   for a request refused as invalid or met by a gone or dead
                                   instance */
};

/* An engine below the unit core in place of Bulk-Only's or CBI's pipes
   (design record 0047, sections 2 to 4): a transport the host gives,
   which takes one command of a unit and answers it. */
#define RDCUMS_XPORT_UNITS          8       /* a transport's units at most */
#define RDCUMS_XS_OVERRUN           0x12    /* an answer's Status beside RDCUMS_S_*: srb.h's
                                               SRB_STATUS_DATA_OVERRUN, the command GOOD with
                                               fewer bytes moved than asked */

/* One command given to a transport. The core fills Unit to TimeoutMs; the
   transport answers Status (an srb.h number with no flag bit: RDCUMS_S_*,
   RDCUMS_XS_OVERRUN or another; RDCUMS_S_KEPT for a transfer the layer
   below kept), ScsiStatus, SenseLength (bytes of Sense given, at most 18;
   0 for none) and Transferred. */
typedef struct _RDCUMS_XCMD {
#ifdef RDCU_IOTR
    RDCU_IOTICK TraceGather;
    RDCU_IOTICK TracePreviousDone;
    RDCU_IOTICK TraceEngineDone;
    int         TracePiece;
#ifdef RDCU_IOS_PERF
    RDCU_IOT_SPLIT TraceSplit;
    ULONG       TraceUrbs;
    int         TraceDisk;      /* own-IOS disk snapshot */
#endif
#endif
    UCHAR       Unit;           /* the unit's place in the transport's list, 0 to Units - 1 */
    UCHAR       CdbLength;      /* 1 to 16 */
    UCHAR       Direction;      /* RDCUMS_DIR_*; NONE with DataLength 0 */
    UCHAR       Status;
    UCHAR       Cdb[16];
    void       *Data;           /* an address, NULL with DataLength 0 */
    ULONG       DataLength;
    ULONG       TimeoutMs;      /* the command's bound, as RDCUMS_REQ's */
    ULONG       ProbeGeneration; /* private qualification, zero for ordinary commands */
    ULONG       ProbeUntil;
    const RDCUMS_PRIVATE *AsyncPrivate;
    void       *PrivateContext;
    BOOLEAN     SharedData;     /* Data is in the side reserve under the lease */
    BOOLEAN     Timed;          /* explicit opt-in */
    RDCUST_TIMING Timing;
    RDCUST_PROOF Proof;
    UCHAR       ScsiStatus;
    UCHAR       SenseLength;
    UCHAR       Pad[2];
    ULONG       Transferred;
    UCHAR       Sense[18];
    UCHAR       Pad2[2];
} RDCUMS_XCMD;

/* The transport (RdcuMsAttachOver), copied by the core. Command is called
   in work context of the instance, outside every lock, one command at a
   time; it returns once the command is answered and may wait. The table's
   Context stands from the attach until the instance's Detach has
   returned. */
/* Deferred or work, no lock held. The transport copies the command
   before returning and calls Done once, including on local refusal.
   The command and its private buffers stand through Done. */
typedef void (*RDCUMS_XDONE)(const RDCUMS_XCMD *Cmd, void *Context);

typedef struct _RDCUMS_XPORT {
    void      (*Command)(void *Context, RDCUMS_XCMD *Cmd);
    void       *Context;
    ULONG       Units;          /* at most RDCUMS_XPORT_UNITS */
    ULONG       MaxXfer;        /* bytes of data in one command at most, not 0 */
    USHORT      Vendor;         /* the device's, for the log */
    USHORT      Product;
    /* Deferred or work, no lock held. Zero means readiness is known. */
    ULONG     (*WakeGeneration)(void *Context, ULONG Unit);
    /* Serialized work, no lock held. Prove device-wide recovery, or
       release its admission gate for precisely this generation. */
    BOOLEAN   (*Qualification)(void *Context, ULONG Generation, BOOLEAN Release);
    void      (*Submit)(void *Context, const RDCUMS_XCMD *Cmd,
                        RDCUMS_XDONE Done, void *DoneContext);
    ULONG       IosBridgeHeader; /* optional deferred bridge storage */
    ULONG       IosPieceBytes;  /* optional own-IOS data piece cap */
} RDCUMS_XPORT;

/* Work: the attach of an instance over a transport, from inside the Attach
   of a host's own class table whose Detach and Work are RdcuMsClass's: no
   pipe opened and no descriptor read, each unit of the transport's list
   attached as a Bulk-Only unit is, its number its place, the host told
   of each (RdcuMsUnitArrived). RDCUCL_OK with *Inst; RDCUCL_E_PARAM for a
   transport of more than RDCUMS_XPORT_UNITS units, with no Command or a
   MaxXfer of 0; RDCUCL_E_NOMEM; RDCUCL_E_GONE or RDCUCL_E_FAILED as the
   class table's Attach answers a detach begun or a transfer kept during
   the units' probe (design record 0047, section 4). */
RDCUCL_STATUS RdcuMsAttachOver(RDCUCL_HOST *Host, const RDCUMS_XPORT *Xport, RDCUMS_INST **Inst);

/* The class table (rdcuclen.h): every mass storage interface, an instance
   each; one setting, RdcUsbStorageMaxTransferKB */
extern const RDCUCL_CLASS RdcuMsClass;          /* rdcumsco.c */

/* Optional synchronous control with submission evidence. The host may
   supply it when the CBI unit arrives, before publishing the unit. */
typedef RDCUCL_STATUS (*RDCUMS_CONTROL_EX)(RDCUCL_DEV *Dev, const UCHAR *Setup,
                                          PVOID Buffer, ULONG Length, ULONG TimeoutMs,
                                          ULONG *Bytes, BOOLEAN *Submitted);
void RdcuMsSetControlEx(RDCUMS_UNIT *Unit, RDCUMS_CONTROL_EX Control);

/* Work; the lock not held */
void    RdcuMsUnitInfo(RDCUMS_UNIT *Unit, RDCUMS_UNIT_INFO *Out);
/* Work, at arrival before the upper side publishes the unit. */
void    RdcuMsUnitLimitXfer(RDCUMS_UNIT *Unit, ULONG Bytes);
/* Work or deferred; the lock not held. Queued at the tail, or at the head
   with RDCUMS_RQ_CONTINUE_IO. Run by the instance's Work and completed
   once there; RDCUCL_OK. A request with no completion
   is refused RDCUCL_E_PARAM, one given to an instance that is going, or
   whose transfer was kept, RDCUCL_E_REFUSED; a refused one is not
   completed. A request RdcuMsExecute would answer as invalid is answered
   so and completed. A flagged async disk piece runs in deferred context
   and may complete inline. RDCUCL_E_BUSY leaves it with the caller
   for deferred retry when the worker or another piece owns execution. */
RDCUCL_STATUS RdcuMsSubmit(RDCUMS_INST *Inst, RDCUMS_REQ *Req);

/* Work, no side lock held. The caller has accounted for the prior
   owners and pins Inst across this call. On release the callback
   carries an identity only; it never dereferences a removed side. */
BOOLEAN RdcuMsStartQualification(RDCUMS_INST *Inst, ULONG Generation,
                                 void (*Released)(RDCUMS_INST *, ULONG));
/* Work. Run and answered before it returns; the completion is not called.
   A request with no unit, whose unit is not the instance's or does not
   stand, with a sense buffer of fewer than 18 bytes, or with data to move
   and no address, is answered RDCUMS_S_INVALID_REQUEST and sent nowhere */
void    RdcuMsExecute(RDCUMS_INST *Inst, RDCUMS_REQ *Req);

/* Deferred or work, no lock held. The caller pins Unit for the query. */
ULONG   RdcuMsUnitWakeGeneration(RDCUMS_UNIT *Unit);
/* Work. SYNCHRONIZE CACHE, and its answer (today's UsbScsiSync):
   RDCUCL_OK, RDCUCL_E_GONE (the device went, or a transfer of the instance
   is kept) or RDCUCL_E_IO */
RDCUCL_STATUS RdcuMsFlush(RDCUMS_UNIT *Unit);
/* Work. The flush, then the unit made ready for removal (today's
   UsbScsiEject) */
RDCUCL_STATUS RdcuMsPrepare(RDCUMS_UNIT *Unit);
/* Work. The flush, the medium's removal allowed and the medium ejected,
   then the unit made ready for removal (today's UsbScsiRemove) */
RDCUCL_STATUS RdcuMsRemove(RDCUMS_UNIT *Unit);
/* Work. The media poll: TEST UNIT READY every Ms (0: never) to a unit
   whose device reports a removable medium, with RDCUMS_POLL_* flags. Until
   it is first set a unit is not polled. Also from inside a notice. */
void    RdcuMsSetPoll(RDCUMS_UNIT *Unit, ULONG Ms, ULONG Flags);
/* Work. A change of the unit's medium counted (design record 0022,
   section 13): its generation moved, so that its next request is answered
   UNIT ATTENTION 06h/28h; its medium is not read again for it. Also from
   inside a notice. */
void    RdcuMsSetAttention(RDCUMS_UNIT *Unit);
/* Work. 18 bytes of the host's sense data kept for the unit's next
   REQUEST SENSE, for a check condition the host answered for the unit
   itself. Also from inside a notice. */
void    RdcuMsKeepSense(RDCUMS_UNIT *Unit, const UCHAR *Sense);
/* Work. The unit's media work, made now: the poll when it is due, then a
   medium that may be new read again (its capacity and protection), and
   RdcuMsMediumChanged. Nothing while the device resets or goes, or for a
   unit that is not a disk. The slot layer makes it, unit by unit, in the
   order of its slots (record 0016, section 18). */
void    RdcuMsUnitWork(RDCUMS_UNIT *Unit);

/* The host's notices. Host is the handle the instance was attached with.
   A unit stands from Arrived until Left returns; the host keeps no pointer
   to it after that. */
void    RdcuMsUnitArrived(RDCUCL_HOST *Host, RDCUMS_UNIT *Unit);
void    RdcuMsUnitLeft(RDCUCL_HOST *Host, RDCUMS_UNIT *Unit);
void    RdcuMsMediumChanged(RDCUCL_HOST *Host, RDCUMS_UNIT *Unit);

/*
 * A target unit (design record 0022, sections 2.2 and 14; roadmap
 * questions 457, 854 and 995): a unit whose commands a module answers
 * itself, as the SD card behind a Realtek USB reader does, in place of a
 * USB mass storage device. WINUSB 1.4's virtual block target (usbmsc.c,
 * usbblk.h), brought into the unit core: the module's command function is
 * the unit's transport, and every rule of the unit core stands around it
 * (the queue, the watch, the split of a read or write at MaxXfer, the
 * media work, the removal). Its instance has no interface of its own: the
 * module, bound to its device by its own class table, gives the handle it
 * was attached with, the notices go to that host, and the module's work
 * entry runs the target's queue and media work (RdcuMsTargetWork;
 * question 996). RDCUMS_UNIT_INFO's Protocol is RDCUMS_PROTOCOL_TARGET and
 * its Reader is set (questions 456, 849 and 854).
 */
#define RDCUMS_PROTOCOL_TARGET      0xFE

/* The answers of a target's Command (usbblk.h's BLK_*). */
#define RDCUMS_TG_OK                0       /* done; *Done bytes moved */
#define RDCUMS_TG_FAILED            1       /* check condition: Sense holds 18 bytes of fixed sense data */
#define RDCUMS_TG_ERROR             2       /* not run: a failure of the module's own */
#define RDCUMS_TG_NODEV             3       /* the module's device has gone: the instance is gone */

typedef struct _RDCUMS_TARGET_OPS {
    /* One SCSI command: Cdb of CdbLength bytes (16 at most), Direction an
       RDCUMS_DIR_*, Data Length bytes at an address (NULL with Length 0);
       *Done the bytes moved, Sense 18 bytes for RDCUMS_TG_FAILED. Work
       context, on the executor of the module's instance, the lock not held;
       never REQUEST SENSE, which the unit core answers from the sense
       kept. */
    int (*Command)(void *Context, const UCHAR *Cdb, UCHAR CdbLength, UCHAR Direction, ULONG Length,
                   UCHAR *Data, ULONG *Done, UCHAR *Sense);
} RDCUMS_TARGET_OPS;

/* Work, from the module's own work entry (its Attach included). A target
   instance of one unit, logical unit 0, made from the module's answers to
   INQUIRY, TEST UNIT READY and the medium's reading, its host told
   (RdcuMsUnitArrived on Host) before it returns; MaxXfer the bytes of one
   command (0: 64 KB; at most 64 KB; a read or write whose block is larger
   is refused ILLEGAL REQUEST 24h), Identity's bits 27-0 the unit's
   identity, Name (23 characters at most) for the log. NULL when the memory
   is short or no unit stands (the module's INQUIRY failed). */
RDCUMS_UNIT *RdcuMsTargetAttach(RDCUCL_HOST *Host, const char *Name, ULONG Identity, ULONG MaxXfer,
                                const RDCUMS_TARGET_OPS *Ops, void *Context);
/* Work. The module's word that the unit's medium may have changed (a card
   put in or taken out, a reset's end): its generation moved always, the
   medium read again by the media work, a unit made ready for removal shown
   again, the work woken. NULL does nothing. The lock held or not: it
   writes the unit's fields and asks for the work (RdcuClWakeWork), takes
   no lock and never waits, so a module may tell a change in the same
   hold of its lock as the check that decides it. */
void    RdcuMsTargetChanged(RDCUMS_UNIT *Unit);
/* Work, from the module's work entry: the target's queued requests
   (RdcuMsSubmit) and media work, as the storage class's Work runs an
   interface's (RDCUCL_WORK_*, *NotBefore). NULL is RDCUCL_WORK_IDLE. */
ULONG   RdcuMsTargetWork(RDCUMS_UNIT *Unit, ULONG *NotBefore);
/* Work, from the module's work entries (its Detach included). The unit's
   host told it leaves (RdcuMsUnitLeft), every queued request answered
   RDCUMS_S_NO_DEVICE, the target's memory freed. NULL does nothing. */
void    RdcuMsTargetDetach(RDCUMS_UNIT *Unit);
/* 18 bytes of fixed sense data (response code 70h, the additional length
   10) with Key, Asc and Ascq, for a target's Command. Any context. */
void    RdcuMsTargetSense(UCHAR *Sense, UCHAR Key, UCHAR Asc, UCHAR Ascq);

#endif
