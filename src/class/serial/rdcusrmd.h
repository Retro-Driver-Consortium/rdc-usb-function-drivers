/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * rdcusrmd.h - the hook of the serial core: a bridge is a module, one constant
 * table (design record 0013, section 3; questions 174 and 371). The table is
 * written here; the id row, the bits and the request types came from
 * chipcore.c.
 *
 * From usb-wdm-free's src/serial/usbcom (commit 8f8ad83) by the range map
 * scripts/arrival-serial/serial-ranges.json; section numbers of "the design"
 * are those of usb-wdm-free's docs/design/serial.md.
 *
 * Copyright (C) 2026 Yeo Kheng Meng
 */
#ifndef RDCUSRMD_H
#define RDCUSRMD_H

#include "rdcusrch.h"

typedef struct AC_ID { AC_U16 Vid, Pid; AC_U8 Family; } AC_ID;

#define DB(n)        (1UL << (n))
#define DB_5_TO_8    (DB(5) | DB(6) | DB(7) | DB(8))
#define SB_1         0x01UL      /* DCB StopBits 0 */
#define SB_15        0x02UL      /* DCB StopBits 1 */
#define SB_2         0x04UL      /* DCB StopBits 2 */
#define PAR_ALL      0x1FUL      /* none, odd, even, mark, space */

#define AC_NOTIFY_STATE 1
#define AC_NOTIFY_POLL  2
#define AC_POLL_MSR     1
#define AC_POLL_LSR     2

#define T_CLASS_IF_OUT   0x21
#define T_VENDOR_DEV_OUT 0x40
#define T_VENDOR_DEV_IN  0xC0
#define T_VENDOR_IF_OUT  0x41
#define T_VENDOR_IF_IN   0xC1

/* The line in a UCOP_LINE_CODING payload. */
typedef struct AC_LC { AC_U32 Rate; AC_U8 Stop, Parity, Bits; } AC_LC;

/* The helpers of the step generator (rdcusrch.c): usb-wdm-free's names in the
   code, a prefixed name outside it. */
#define Le32                          AcChipLe32
#define Put32                         AcChipPut32
#define Limits(l, lo, hi, b, s, p)    AcChipLimits(l, lo, hi, b, s, p)
#define Send                          AcChipSend
#define Lc                            AcChipLc
#define SetLines                      AcChipSetLines
#define LineBits                      AcChipLineBits
#define SetFlow                       AcChipSetFlow
#define BothFlow                      AcChipBothFlow

AC_U32 Le32(const AC_U8 *p);
void   Put32(AC_U8 *p, AC_U32 v);
void   Limits(UCIF_LIMITS *l, AC_U32 lo, AC_U32 hi, AC_U32 bits, AC_U32 stops, AC_U32 par);
void   UartLimits(UCIF_LIMITS *l, AC_U32 lo, AC_U32 hi, AC_U32 par); /* setup, work */
int    Send(AC_SETUP *s, AC_U8 type, AC_U8 req, AC_U16 value, AC_U16 index, AC_U16 len);
void   Lc(const AC_U8 *d, AC_LC *lc);
void   SetLines(AC_CHIP *c, AC_U32 value);
AC_U16 LineBits(const AC_CHIP *c);
void   SetFlow(AC_CHIP *c, AC_U32 value);
int    BothFlow(const AC_CHIP *c);
AC_U8  AcChipUartLcr(const AC_LC *lc);             /* 8250 layout; any context */
AC_U16 AcChipUartState(AC_U8 msr, AC_U8 lsr);      /* 8250 layout; any context */

/* One module: a constant table. A member that may be 0 says so.
   Callbacks are pure and acquire no locks. The caller owns the chip state
   during setup and serializes access to it with the port lock once published. */
typedef struct RDCUSR_MODULE {
    AC_U8        Family;            /* AC_FAM_*, not AC_FAM_CDC */
    AC_U8        NotifyFromFirst;   /* AcFindVendorPorts's notifyFromFirst */
    AC_U8        Polls;             /* AC_OP_POLL while the port is open */
    AC_U8        PortFlags;         /* AC_PORT_* endpoint requirements */
    const AC_ID *Ids;               /* ends with a row of zeros */
    /* Work before publication: the part and limits after common setup. */
    void   (*Setup)(AC_CHIP *c);
    /* Work before publication or with the port lock held; data is never 0. */
    int    (*Step)(AC_CHIP *c, AC_U32 op, AC_U32 value, const AC_U8 *data, AC_U32 *step, int ok,
                   const AC_U8 *in, AC_U32 inLen, AC_SETUP *s, AC_U16 *state);
    /* Transfer completion with the port lock held; 0: unframed bytes. */
    AC_U32 (*Rx)(AC_CHIP *c, AC_U8 *buf, AC_U32 len, AC_U16 *states, int *nstates, int max);
    AC_U32 (*Strip)(const AC_CHIP *c, AC_U8 *buf, AC_U32 len);
    /* Transfer completion with the port lock held: state or deferred poll. */
    int    (*Notify)(AC_CHIP *c, const AC_U8 *buf, AC_U32 len, AC_U32 *off, AC_U16 *state);
    AC_U32 (*FlowCaps)(const AC_CHIP *c);               /* 0: none */
    int    (*ResetsPipes)(const AC_CHIP *c);            /* 0: no */
    int    (*Break)(const AC_CHIP *c);                  /* 0: yes */
    AC_U32 (*Rate)(const AC_CHIP *c, AC_U32 rate);      /* of a rate within the limits; 0: as it is */
    /* Fixed header bytes per OUT packet. A null buffer queries the size;
       a non-null buffer receives the header for count payload bytes. 0: unframed. */
    AC_U32 (*TxFrame)(const AC_CHIP *c, AC_U8 *header, AC_U32 count);
    /* Optional status-driven I/O, with the port lock held.
       IoReady runs in transfer completion or work and returns available
       receive bytes, -1 for a transmit opportunity, or zero. TxCheck runs
       in work and builds the admission read or interprets its reply. */
    int (*IoReady)(const AC_CHIP *c, const AC_U8 *buf, AC_U32 len);
    int (*TxCheck)(AC_SETUP *s, AC_U32 count, const AC_U8 *in, AC_U32 len);
    /* Optional, all-or-nothing channel mapping. Any context. */
    int (*Layout)(AC_U16 pid, const AC_PORT_LAYOUT *layout, AC_FUNC *out, int max);
} RDCUSR_MODULE;

/* The modules a binary is built with, ended by 0: defined by that binary. A
   binary with none serves CDC-ACM alone. */
extern const RDCUSR_MODULE *const RdcuSrModules[];

/* The module of a family, 0 when none built in has it. Any context. */
const RDCUSR_MODULE *RdcuSrModule(int family);

#endif /* RDCUSRMD_H */
