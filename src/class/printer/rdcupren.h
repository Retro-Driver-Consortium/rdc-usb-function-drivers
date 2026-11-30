/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Copyright (C) 2026 Yeo Kheng Meng
 *
 * rdcupren.h - the printer core's engine: one printer class interface
 * (class 07, subclass 01) over the class-driver contract's lower edge, and
 * the upward interface the host's printer side calls (design record 0040,
 * sections 3 and 9; roadmap task 11.1). The second copyright line is of
 * usb-wdm-free's usbprn.c, whose rules the engine follows
 * (docs/legal-provenance.md). DRAFT, as the contract is
 * (RDCUCL_CONTRACT_DRAFT).
 *
 * Downward and beside: rdcuclle.h and rdcuclsv.h only; no operating
 * system's header and no C runtime. Upward: the functions below, called by
 * the host's printer side (a WDM front end, a DOS driver). The pure part
 * (the alternate choice, the 1284 id, the port names, the write's transfer
 * size, the status byte) is rdcuprco.h's.
 *
 * Contexts are the contract's words (record 0002, section 4). The core
 * takes its own lock; none is held by a caller. A callback never runs
 * inside one of the functions below: it runs from Work, Deferred, a
 * completion or Detach, with the core's lock not held.
 */

#ifndef RDCUPREN_H
#define RDCUPREN_H

#include "rdcuclle.h"
#include "rdcuclsv.h"
#include "rdcuclen.h"
#include "rdcuprco.h"

/* The core's class table: an interface of class 07, subclass 01 (printer
   class 1.1, 4.2). */
extern const RDCUCL_CLASS RdcuPrClass;

/* The core's statuses beside the contract's, from -100 down, as the serial
   core's are. */
#define RDCUPR_E_NO_DATA    (-100L) /* protocol 03 only: no raw data (usbprn.c's dispatch) */
#define RDCUPR_E_NO_IN      (-101L) /* no bulk IN pipe in use */

/* RdcuPrCancel's which. */
#define RDCUPR_WRITE        0x01UL
#define RDCUPR_READ         0x02UL

/* RDCUPR_INFO.Flags. */
#define RDCUPR_F_BIDI           0x01UL  /* a bulk IN pipe in use */
#define RDCUPR_F_1284_4         0x02UL  /* protocol 03 only: data refused */
#define RDCUPR_F_RESET_OTHER    0x04UL  /* SOFT_RESET taken as 23h */
#define RDCUPR_F_STATUS_VALID   0x08UL  /* a status byte was read */

#define RDCUPR_DESC_MAX     96      /* usbprn.h's UP_INFO.Description */

typedef struct RdcuPrInfo {
    USHORT  Vendor;
    USHORT  Product;
    ULONG   Interface;
    ULONG   Alternate;
    ULONG   Protocol;           /* RDCUPR_PROTO_* */
    ULONG   Flags;              /* RDCUPR_F_* */
    ULONG   OutSize;            /* bytes of one bulk OUT transfer */
    ULONG   InSize;             /* of one bulk IN transfer; 0 with no IN pipe */
    char    Description[RDCUPR_DESC_MAX];   /* from the 1284 id read at the attach, NUL-ended */
} RDCUPR_INFO;

/* A write's or a read's end: moved is the bytes moved in every case. */
typedef void (*RDCUPR_DONE)(PVOID context, ULONG moved, RDCUCL_STATUS status);
typedef void (*RDCUPR_GONE)(PVOID context);

/* Size is sizeof(RDCUPR_CALLBACKS); each function is required. A callback
   may call RdcuPrWrite, RdcuPrRead, RdcuPrCancel, RdcuPrGetInfo and
   RdcuPrLastStatus; it may not call a function that waits. */
typedef struct RdcuPrCallbacks {
    ULONG       Size;
    PVOID       Context;
    RDCUPR_DONE WriteDone;
    RDCUPR_DONE ReadDone;
    RDCUPR_GONE Gone;
} RDCUPR_CALLBACKS;

/* Context: work, deferred. Never waits. */
void RdcuPrGetInfo(RDCUCL_INST *inst, RDCUPR_INFO *info);

/* Sets the callbacks, or with cb NULL takes them away and returns once
   none of them runs. RDCUCL_E_BUSY: cb NULL while a write or a read has
   been taken and has not ended (the host cancels it and waits for its
   callback first). RDCUCL_E_PARAM: a cb of another size or with a
   function missing.
   Context: work, not inside a callback. May wait. */
RDCUCL_STATUS RdcuPrBind(RDCUCL_INST *inst, const RDCUPR_CALLBACKS *cb);

/* The write's limit in ms, 0 none, from the submission of each transfer;
   the read's, 0 meaning RDCUPR_READ_MS. Each is taken by the next write or
   read, not by one in flight.
   Context: work, deferred. Never waits. */
void RdcuPrSetTimeouts(RDCUCL_INST *inst, ULONG write_ms, ULONG read_ms);

/* Begins a write of len bytes: buf is read until WriteDone and is the
   caller's again then; each transfer's bytes are copied into the core's
   own transfer buffer. Refused, with no callback: RDCUCL_E_PARAM no
   callbacks bound, buf NULL or len 0 (a write of nothing is the host's to
   answer, as usbprn.c's loop sends nothing; question 843); RDCUCL_E_BUSY a
   write not ended; RDCUPR_E_NO_DATA protocol 03 only; RDCUCL_E_GONE the
   device gone or the detach begun; RDCUCL_E_KEPT the bulk OUT pipe's
   transfer kept by the layer below; RDCUCL_E_REFUSED the instance asleep
   (question 845); the lower edge's status when the first transfer is
   refused.
   Context: work, deferred. Never waits. */
RDCUCL_STATUS RdcuPrWrite(RDCUCL_INST *inst, const UCHAR *buf, ULONG len);

/* Begins one read of the bulk IN pipe, at most the pipe's transfer size,
   into the core's own buffer, copied to buf before ReadDone. Refused as
   RdcuPrWrite is, max 0 as len 0, and RDCUPR_E_NO_IN with no IN pipe.
   Context: work, deferred. Never waits. */
RDCUCL_STATUS RdcuPrRead(RDCUCL_INST *inst, UCHAR *buf, ULONG max);

/* Ends the write, the read or both (RDCUPR_WRITE, RDCUPR_READ) taken; each
   one's callback reports RDCUCL_E_CANCELLED with the bytes moved, or
   RDCUCL_E_KEPT, or OK when it had ended first. Nothing taken: nothing.
   Context: work, deferred. Never waits. */
void RdcuPrCancel(RDCUCL_INST *inst, ULONG which);

/* GET_DEVICE_ID read again (printer class 1.1, 4.2.1), its two length
   bytes included: at most cap, RDCUPR_ID_MAX + 2 and RDCUCL_Q_MAX_CONTROL
   where the layer below states one (question 847). RDCUCL_E_PARAM: cap
   under 2. RDCUCL_E_SHORT: an answer under 2 bytes.
   Context: work. May wait (a class request, RDCUPR_CTRL_MS at most). */
RDCUCL_STATUS RdcuPrDeviceId(RDCUCL_INST *inst, UCHAR *buf, ULONG cap,
                             ULONG *got);

/* GET_PORT_STATUS (4.2.2), the status byte.
   Context: work. May wait (a class request). */
RDCUCL_STATUS RdcuPrPortStatus(RDCUCL_INST *inst, UCHAR *status);

/* The latest status byte the core read; FALSE when none was read.
   Context: work, deferred. Never waits. */
BOOLEAN RdcuPrLastStatus(RDCUCL_INST *inst, UCHAR *status);

/* SOFT_RESET (4.2.3) as 21h and, on a failure, as 23h; the form that
   worked kept.
   Context: work. May wait (a class request). */
RDCUCL_STATUS RdcuPrSoftReset(RDCUCL_INST *inst);

/* The engine's limits, usbprn.c's. */
#define RDCUPR_XFER_WANT    16384UL /* UP_XFER_WANT: each pipe's transfer size asked */
#define RDCUPR_XFER_DEFAULT 4096UL  /* the stack's default, USBD_DEFAULT_MAXIMUM_TRANSFER_SIZE on x86 */
#define RDCUPR_SLICE_MS     1500UL  /* UP_SLICE_MS: the status read while a write's transfer waits */
#define RDCUPR_CTRL_MS      5000UL  /* UP_CTRL_MS: a class request given up */
#define RDCUPR_READ_MS      1000UL  /* UP_READ_DEFAULT_MS */

#endif /* RDCUPREN_H */
