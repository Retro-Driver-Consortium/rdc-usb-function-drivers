/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * rdcusrch.h - CDC-ACM's control requests and the bridges' as one step
 * generator that is run one control transfer at a time, with the bridges'
 * receive framing and status decoding (design record 0013, sections 2 and 3).
 * The bridges are modules on the hook of rdcusrmd.h.
 *
 * From usb-wdm-free's src/serial/usbcom (commit 8f8ad83) by the range map
 * scripts/arrival-serial/serial-ranges.json; section numbers of "the design"
 * are those of usb-wdm-free's docs/design/serial.md.
 *
 * The facts (ids, request codes, register values and masks, bit positions,
 * rate encodings and limits) are those the design lists from Linux 6.12's
 * drivers/usb/serial; from its GPL-2.0-only files only facts are taken.
 * The FTDI divisors are the FTDI module's rdcusrfb.c, adapted from Linux's
 * ftdi_sio.c (GPL-2.0-or-later) with its notices. Where a comment says "the
 * SYS" it is the port engine, and "the VxD" the upper side (record 0013).
 * Every function is pure: any context, the port's state being its caller's.
 *
 * Copyright (C) 2026 Yeo Kheng Meng
 */
#ifndef RDCUSRCH_H
#define RDCUSRCH_H

#include "rdcusrac.h"
#include "rdcusrif.h"

/* Families */
#define AC_FAM_CDC     0
#define AC_FAM_FTDI    1
#define AC_FAM_PL2303  2
#define AC_FAM_CP210X  3
#define AC_FAM_CH341   4     /* the CH340 and CH341, written here (question 211) */

#define AC_FAM_MCT     5
#define AC_FAM_BELKIN  6
#define AC_FAM_ARK     7
#define AC_FAM_OTI     8
#define AC_FAM_FINTEK  9
#define AC_FAM_MCS78  10
#define AC_FAM_MCS77  11
#define AC_FAM_EXAR   12
#define AC_FAM_MCS7715 13

/* Parts (AC_CHIP.Part) */
#define AC_FT_AM     1
#define AC_FT_BM     2
#define AC_FT_2232C  3
#define AC_FT_R      4
#define AC_FT_2232H  5
#define AC_FT_4232H  6
#define AC_FT_232H   7
#define AC_FT_X      8
#define AC_FT_SIO    9

#define AC_PL_H      1
#define AC_PL_HX     2
#define AC_PL_TA     3
#define AC_PL_TB     4
#define AC_PL_HXD    5
#define AC_PL_G      6
#define AC_PL_PROBE  7       /* earlier part or G: decided by the 0x8080 read */

/* CP210x: Part is the part number GET_PARTNUM returns (0 = not read).
   CH341: Part is the version READ_VERSION returns (0 = not read). */
#define AC_CP_2101   0x01
#define AC_CP_2102   0x02
#define AC_CP_2103   0x03
#define AC_CP_2104   0x04
#define AC_CP_2105   0x05
#define AC_CP_2108   0x08
#define AC_CP_2102N_28 0x20
#define AC_CP_2102N_24 0x21
#define AC_CP_2102N_20 0x22

/* Operations the SYS adds to the VxD's UCOP_* (ucif.h). */
#define AC_OP_INIT   0x101   /* synchronous at attach and after device reset */
#define AC_OP_OPEN   0x102   /* each Attach, at the head of the FIFO */
#define AC_OP_CLOSE  0x103   /* each Detach, after the DTR drop */
#define AC_OP_POLL   0x104   /* modem status, every 100 ms while open */
#define AC_OP_POLL_MSR 0x107
#define AC_OP_POLL_LSR 0x108
#define AC_OP_INIT_SHARED 0x106 /* once at attach and after device state loss */
#define AC_OP_RX_FLOW 0x105  /* Value: host receive is backed up */

/* AC_CHIP.Flags */
#define AC_CF_CTSFLOW 0x01   /* UCOP_FLOW bit 0: transmit held by CTS */
#define AC_CF_BREAK   0x02   /* break being sent */
#define AC_CF_DTR     0x04
#define AC_CF_RTS     0x08
#define AC_CF_ACTUAL  0x10   /* CP210x: the actual-rate rule, not AN205 */
#define AC_CF_STATE   0x20   /* LastState holds a reported state */
#define AC_CF_RTSFLOW 0x40   /* UCOP_FLOW bit 1: RTS driven by the receive side */
#define AC_CF_PLLINE  0x80   /* PL2303: PlLine holds the line the part has */
#define AC_CF_CHLIMIT 0x80   /* CH341: a restricted part, its BREAK register not readable (the same bit, another family) */

/* SERIAL_STATE bit 15: CTS off (acmcore.h; CDC never sets it). */

/* One port's chip state. Zeroed, then AcChipSetup. */
typedef struct AC_CHIP {
    AC_U8  Family;
    AC_U8  Part;
    AC_U8  Iface;        /* bInterfaceNumber of the port (CDC: CommIf) */
    AC_U8  InterfaceCount; /* bNumInterfaces, supplied before AC_OP_INIT */
    AC_U8  Channel;      /* FTDI wIndex low byte: 0, or 1 + interface */
    AC_U8  Flags;
    AC_U8  Stalled;      /* the previous step's transfer ended in a STALL (set by the core) */
    AC_U8  Tries;        /* a module's retries of its current transfer */
    AC_U8  DevClass, MaxPacket0;
    AC_U8  SerialIndex;  /* iSerialNumber */
    AC_U16 BcdUsb, BcdDevice;
    AC_U16 InMax;        /* bulk IN wMaxPacketSize (FTDI framing) */
    AC_U16 FtData;       /* FTDI SET_DATA value without the break bit */
    AC_U16 LastState;    /* the state last reported (FTDI, CP210x) */
    AC_U8  PlLine[7];    /* PL2303: the line coding the part has */
    AC_U8  PlNext[7];    /* PL2303: the one being sent */
    AC_U16 Pid;
    AC_U16 OutLimit;     /* optional maximum bytes in one OUT transfer */
    AC_U16 UartDivisor;
    AC_U8  UartLcr, UartMsr, LinePending, UartDlab, RxPoll;
    AC_U8  RxThrottled;
    AC_U8  UartAux;     /* a register value kept across setup steps */
    UCIF_LIMITS Limits;
} AC_CHIP;

/* One control transfer. Type is bmRequestType; Data holds an OUT stage. */
typedef struct AC_SETUP {
    AC_U8  Type;
    AC_U8  Request;
    AC_U16 Value;
    AC_U16 Index;
    AC_U16 Length;
    AC_U8  Data[16];
} AC_SETUP;

#define AC_SETUP_MAX 16

/* The family of a device, by its ids; AC_FAM_CDC if no chip claims it. */
int    AcChipFamily(AC_U16 vid, AC_U16 pid);

/*
 * Fills `c` for one port: `dev` is the 18-byte device descriptor, `iface`
 * the port's interface (CDC: its communication interface) and `inMax` its
 * bulk IN wMaxPacketSize. Sets the part where the descriptor decides it,
 * and the limits.
 */
void   AcChipSetup(AC_CHIP *c, int family, const AC_U8 *dev, AC_U8 iface,
                   AC_U16 inMax);

/*
 * Finds the functions of a bridge. A layout module uses the product ID
 * and returns a complete group in channel order, or -1 if the layout
 * is malformed, unsupported or will not fit. Other modules use the
 * interface order and fill up to max functions. Any context.
 */
int    AcChipFindPorts(int family, AC_U16 pid, const AC_U8 *cfg, AC_U32 len, AC_FUNC *out, int max);

/* AcChipStep results */
#define AC_STEP_DONE   0     /* the operation is finished */
#define AC_STEP_SEND   1     /* send *s, then call again with *step + 1 */
#define AC_STEP_STATE  2     /* ORed in: *state is a new SERIAL_STATE */
#define AC_STEP_FAIL   4     /* terminal failure: the port cannot safely transfer */

/*
 * The step generator. For operation `op` (UCOP_* or AC_OP_*) with `value`
 * and `data` (UCOP_LINE_CODING: the 7-byte CDC payload), returns the
 * control transfer of step *step, or DONE. On entry *step is the step
 * wanted (0 first); the generator may skip steps and stores the one it
 * returns. `ok`, `in` and `inLen` are the result of the previous step (the
 * IN stage's bytes; ignored for step 0), and c->Stalled whether it ended in
 * a STALL. It updates `c` as steps complete.
 */
int    AcChipStep(AC_CHIP *c, AC_U32 op, AC_U32 value, const AC_U8 *data,
                  AC_U32 *step, int ok, const AC_U8 *in, AC_U32 inLen,
                  AC_SETUP *s, AC_U16 *state);

/*
 * Strip bridge framing from the receive buffer and return the data length.
 * The module writes up to max SERIAL_STATE readings in order and returns
 * their count in *nstates. Unframed ports return len.
 */
AC_U32 AcChipRx(AC_CHIP *c, AC_U8 *buf, AC_U32 len, AC_U16 *states, int *nstates, int max);

/* The same framing removal with no status taken (a transfer from before a
   suspend or an open: its status is stale and must not touch LastState). */
AC_U32 AcChipStrip(const AC_CHIP *c, AC_U8 *buf, AC_U32 len);

/*
 * Iterate over interrupt IN notifications. A CDC or bridge state advances
 * off and returns 1 with *state set. A bridge notification that needs a
 * control read advances off and returns AC_NOTIFY_POLL. Zero ends the walk.
 */
int    AcChipNotify(AC_CHIP *c, const AC_U8 *buf, AC_U32 len, AC_U32 *off, AC_U16 *state);

/* Whether the family wants AC_OP_POLL while the port is open. */
int    AcChipPolls(const AC_CHIP *c);

/* Whether the port can send a break (CDC: decided by its ACM descriptor). */
int    AcChipBreak(const AC_CHIP *c);

/* The UCIF_CAP_FLOW, _CTSFLOW and _CTSNOW of the port (none for CDC). */
AC_U32 AcChipFlowCaps(const AC_CHIP *c);

/* Whether the SYS resets the bulk pipes at each open (the PL2303 H). */
int    AcChipResetsPipes(const AC_CHIP *c);

/* The rate the chip is given for a requested one (clamped, quantised). */
AC_U32 AcChipRate(const AC_CHIP *c, AC_U32 rate);

/* ftdibaud.c: the divisors (adapted from Linux ftdi_sio.c, GPL-2.0+). */
AC_U32 AcFtdi232amDivisor(AC_U32 baud, AC_U32 base);
AC_U32 AcFtdi232bmDivisor(AC_U32 baud, AC_U32 base);
AC_U32 AcFtdi2232hDivisor(AC_U32 baud, AC_U32 base);

/* The divisor the FTDI part takes for `rate` (wValue and the high bits). */
AC_U32 AcFtdiDivisor(const AC_CHIP *c, AC_U32 rate);

/* PL2303: the 4-byte rate field for `rate`. */
void   AcPl2303Rate(const AC_CHIP *c, AC_U32 rate, AC_U8 out[4]);

/* CH341: the divisor and prescaler value for `rate` (0: none); and for a
   restricted part (AC_CF_CHLIMIT), whose prescalers below 3 take no factor. */
AC_U32 AcCh341Divisor(AC_U32 rate);
AC_U32 AcCh341DivisorLimited(AC_U32 rate);

#endif /* CHIPCORE_H */
