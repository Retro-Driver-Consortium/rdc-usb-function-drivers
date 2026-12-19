/*
 * rdcusrnp.h - the serial upper side on Windows NT 3.1 to 4.0, its part
 * with no system header (design record 0038, section 5.1; roadmap task
 * 9.2): the timeout plans of a read and a write, whether a waiting read is
 * done, the serial requests' settings turned into the core's settings form
 * (AC_DCB, record 0013, question 172) and back, NT's events, errors and
 * modem status, and the properties from a port's limits.
 *
 * The constants and layouts are those of the Windows 2000 DDK's ntddser.h,
 * taken as facts and written here with RDCUSR_NT_ names; rdcusrnt.c holds
 * each equal to the kit's by a compile-time check. Pure: every function
 * reads its arguments alone, calls nothing and may be called in any
 * context with any lock held.
 *
 * Includes rdcusrac.h only; no kit header.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUSRNP_H
#define RDCUSRNP_H

#include "rdcusrac.h"

#define RDCUSR_NT_MAXULONG      0xFFFFFFFFUL
/* A total held below MAXULONG, which would read as "no time-out". */
#define RDCUSR_NT_TOTAL_MAX     0xFFFFFFFEUL

/* The receive ring's size (WINUSB 1.4's ntserial.c, 29), and the largest
   bulk OUT transfer, the transmit side's queue (record 0013, section 6). */
#define RDCUSR_NT_RXRING        8192UL
#define RDCUSR_NT_EV_PERR       0x0200UL
#define RDCUSR_NT_EV_RX80FULL   0x0400UL
#define RDCUSR_NT_WAIT_MASK     0x1FFFUL
#define RDCUSR_NT_TXMAX         4096UL

/* ---- Layouts, as ntddser.h has them --------------------------------- */

typedef struct RDCUSR_NT_TIMEOUTS {         /* SERIAL_TIMEOUTS */
    unsigned long ReadIntervalTimeout;
    unsigned long ReadTotalTimeoutMultiplier;
    unsigned long ReadTotalTimeoutConstant;
    unsigned long WriteTotalTimeoutMultiplier;
    unsigned long WriteTotalTimeoutConstant;
} RDCUSR_NT_TIMEOUTS;

typedef struct RDCUSR_NT_LINE {             /* SERIAL_LINE_CONTROL */
    unsigned char StopBits;
    unsigned char Parity;
    unsigned char WordLength;
} RDCUSR_NT_LINE;

typedef struct RDCUSR_NT_CHARS {            /* SERIAL_CHARS */
    unsigned char EofChar;
    unsigned char ErrorChar;
    unsigned char BreakChar;
    unsigned char EventChar;
    unsigned char XonChar;
    unsigned char XoffChar;
} RDCUSR_NT_CHARS;

typedef struct RDCUSR_NT_HANDFLOW {         /* SERIAL_HANDFLOW */
    unsigned long ControlHandShake;
    unsigned long FlowReplace;
    long          XonLimit;
    long          XoffLimit;
} RDCUSR_NT_HANDFLOW;

typedef struct RDCUSR_NT_STATUS {           /* SERIAL_STATUS */
    unsigned long Errors;
    unsigned long HoldReasons;
    unsigned long AmountInInQueue;
    unsigned long AmountInOutQueue;
    unsigned char EofReceived;
    unsigned char WaitForImmediate;
} RDCUSR_NT_STATUS;

typedef struct RDCUSR_NT_COMMPROP {         /* SERIAL_COMMPROP */
    unsigned short PacketLength;
    unsigned short PacketVersion;
    unsigned long  ServiceMask;
    unsigned long  Reserved1;
    unsigned long  MaxTxQueue;
    unsigned long  MaxRxQueue;
    unsigned long  MaxBaud;
    unsigned long  ProvSubType;
    unsigned long  ProvCapabilities;
    unsigned long  SettableParams;
    unsigned long  SettableBaud;
    unsigned short SettableData;
    unsigned short SettableStopParity;
    unsigned long  CurrentTxQueue;
    unsigned long  CurrentRxQueue;
    unsigned long  ProvSpec1;
    unsigned long  ProvSpec2;
    unsigned short ProvChar[1];
} RDCUSR_NT_COMMPROP;

/* ---- Values, as ntddser.h has them ---------------------------------- */

#define RDCUSR_NT_STOP_BIT_1        0
#define RDCUSR_NT_STOP_BITS_2       2
#define RDCUSR_NT_SPACE_PARITY      4

#define RDCUSR_NT_DTR_MASK          0x03UL
#define RDCUSR_NT_DTR_CONTROL       0x01UL
#define RDCUSR_NT_DTR_HANDSHAKE     0x02UL
#define RDCUSR_NT_CTS_HANDSHAKE     0x08UL
#define RDCUSR_NT_DSR_HANDSHAKE     0x10UL
#define RDCUSR_NT_DSR_SENSITIVITY   0x40UL
#define RDCUSR_NT_ERROR_ABORT       0x80000000UL
#define RDCUSR_NT_CONTROL_INVALID   0x7FFFFF84UL
#define RDCUSR_NT_AUTO_TRANSMIT     0x01UL
#define RDCUSR_NT_AUTO_RECEIVE      0x02UL
#define RDCUSR_NT_ERROR_CHAR        0x04UL
#define RDCUSR_NT_NULL_STRIPPING    0x08UL
#define RDCUSR_NT_BREAK_CHAR        0x10UL
#define RDCUSR_NT_RTS_MASK          0xC0UL
#define RDCUSR_NT_RTS_CONTROL       0x40UL
#define RDCUSR_NT_RTS_HANDSHAKE     0x80UL
#define RDCUSR_NT_TRANSMIT_TOGGLE   0xC0UL
#define RDCUSR_NT_XOFF_CONTINUE     0x80000000UL
#define RDCUSR_NT_FLOW_INVALID      0x7FFFFF20UL

#define RDCUSR_NT_TX_WAITING_FOR_CTS    0x01UL
#define RDCUSR_NT_TX_WAITING_FOR_XON    0x08UL
#define RDCUSR_NT_TX_WAITING_XOFF_SENT  0x10UL

#define RDCUSR_NT_ERROR_BREAK           0x01UL
#define RDCUSR_NT_ERROR_FRAMING         0x02UL
#define RDCUSR_NT_ERROR_OVERRUN         0x04UL
#define RDCUSR_NT_ERROR_QUEUEOVERRUN    0x08UL
#define RDCUSR_NT_ERROR_PARITY          0x10UL

#define RDCUSR_NT_DTR_STATE         0x01UL
#define RDCUSR_NT_RTS_STATE         0x02UL

#define RDCUSR_NT_PURGE_TXABORT     0x01UL
#define RDCUSR_NT_PURGE_RXABORT     0x02UL
#define RDCUSR_NT_PURGE_TXCLEAR     0x04UL
#define RDCUSR_NT_PURGE_RXCLEAR     0x08UL

#define RDCUSR_NT_SP_SERIALCOMM     0x01UL
#define RDCUSR_NT_SP_RS232          0x01UL
#define RDCUSR_NT_PCF_DTRDSR        0x0001UL
#define RDCUSR_NT_PCF_RTSCTS        0x0002UL
#define RDCUSR_NT_PCF_CD            0x0004UL
#define RDCUSR_NT_PCF_PARITY_CHECK  0x0008UL
#define RDCUSR_NT_PCF_XONXOFF       0x0010UL
#define RDCUSR_NT_PCF_SETXCHAR      0x0020UL
#define RDCUSR_NT_PCF_TOTALTIMEOUTS 0x0040UL
#define RDCUSR_NT_PCF_INTTIMEOUTS   0x0080UL
#define RDCUSR_NT_SP_PARITY         0x0001UL
#define RDCUSR_NT_SP_BAUD           0x0002UL
#define RDCUSR_NT_SP_DATABITS       0x0004UL
#define RDCUSR_NT_SP_STOPBITS       0x0008UL
#define RDCUSR_NT_SP_HANDSHAKING    0x0010UL
#define RDCUSR_NT_SP_PARITY_CHECK   0x0020UL
#define RDCUSR_NT_SP_CARRIER_DETECT 0x0040UL
#define RDCUSR_NT_BAUD_USER         0x10000000UL
#define RDCUSR_NT_DATABITS_5        0x0001U
#define RDCUSR_NT_STOPBITS_10       0x0001U
#define RDCUSR_NT_PARITY_NONE       0x0100U

/* The events of a wait mask are VCOMM's EV_ values for these nine bits
   (ntddser.h SERIAL_EV_RXCHAR to SERIAL_EV_RING; rdcusrac.h AC_EV_*). */
#define RDCUSR_NT_EV_ALL            0x01FFUL

/* ---- Timeouts (record 0038, section 5.3) ----------------------------- */

#define RDCUSR_NT_RD_NOW        0   /* done at once with what is there */
#define RDCUSR_NT_RD_FIRST      1   /* done at the first byte, or at Total */
#define RDCUSR_NT_RD_NORMAL     2   /* done when full, at Total, or at Interval */

typedef struct RDCUSR_NT_PLAN {
    unsigned long Mode;
    unsigned long Total;            /* ms from the start; 0: none */
    unsigned long Interval;         /* ms from the last byte taken; 0: none */
} RDCUSR_NT_PLAN;

/* 1 when the time-outs may be set (not all three read values MAXULONG). */
int RdcuSrNtTimeoutsValid(const RDCUSR_NT_TIMEOUTS *t);

/* The plan of a read of len bytes (len > 0). */
void RdcuSrNtReadPlan(const RDCUSR_NT_TIMEOUTS *t, unsigned long len, RDCUSR_NT_PLAN *plan);

/* A write's total time in ms for len bytes; 0: none. */
unsigned long RdcuSrNtWriteTotal(const RDCUSR_NT_TIMEOUTS *t, unsigned long len);

/* Why a waiting read is done. */
#define RDCUSR_NT_WAIT      0   /* not done */
#define RDCUSR_NT_DONE      1   /* done, STATUS_SUCCESS */
#define RDCUSR_NT_TIMEOUT   2   /* done, STATUS_TIMEOUT */

/*
 * Whether a read is done: want its length, got the bytes it has taken, now
 * the time in ms, start the time it began, last the time it last took a
 * byte (valid when got > 0). Times are free running and compared by
 * difference.
 */
int RdcuSrNtReadDone(const RDCUSR_NT_PLAN *plan, unsigned long want, unsigned long got,
                     unsigned long now, unsigned long start, unsigned long last);

/* The ms from now until the read's next deadline, RDCUSR_NT_MAXULONG for
   none; 0 when one has passed. Arguments as RdcuSrNtReadDone's. */
unsigned long RdcuSrNtReadDue(const RDCUSR_NT_PLAN *plan, unsigned long got,
                              unsigned long now, unsigned long start, unsigned long last);

/* ---- Settings (record 0038, sections 5.4 and 5.5) ------------------- */

/*
 * Each SET writes the DCB fields it changes into *dcb and ORs their AC_m*
 * bits into *mask, for RdcuSrSetState; on a value refused it returns
 * AC_IE_INVALIDPARAM (or AC_IE_BAUDRATE) and changes nothing. The checks
 * against the port's limits are the core's (AcApplyDcb, AcCheckLine).
 */
long RdcuSrNtSetBaud(AC_DCB *dcb, unsigned long *mask, unsigned long baud);
long RdcuSrNtSetLine(AC_DCB *dcb, unsigned long *mask, const RDCUSR_NT_LINE *line);
long RdcuSrNtSetChars(AC_DCB *dcb, unsigned long *mask, const RDCUSR_NT_CHARS *chars);
long RdcuSrNtSetHandflow(AC_DCB *dcb, unsigned long *mask, const RDCUSR_NT_HANDFLOW *hf);

/* The GET forms from the DCB. */
void RdcuSrNtGetLine(const AC_DCB *dcb, RDCUSR_NT_LINE *line);

/* DTR and RTS as a UCOP_CONTROL value from the DCB's disable bits, and the
   DCB's bits set from such a value. */
unsigned long RdcuSrNtLines(const AC_DCB *dcb);
void RdcuSrNtSetLines(AC_DCB *dcb, unsigned long lines);

/* ---- The transmit side (record 0038, section 5.2) -------------------- */

/* Of `sent` bytes that reached the device from a pull that carried
   `prefix` flow and immediate bytes first and then `data` bytes of a
   write, how many of the write's: the prefix is credited first. */
unsigned long RdcuSrNtTxCredit(unsigned long prefix, unsigned long data, unsigned long sent);

/* 1 when CTS holds the transmitter, by usbcomv.c's rule (UvCtsHold):
   caps the port's UCIF_CAP_*, bitMask the DCB's, state the last
   SERIAL_STATE (AC_SS_NOCTS when CTS is off), ctsKnown 1 once the chip
   has reported a state since the open. */
int RdcuSrNtCtsHold(unsigned long caps, unsigned long bitMask, unsigned long state, int ctsKnown);

/* ---- State (record 0038, section 5.5) -------------------------------- */

/* The core's errors (AC_CE_*) in NT's values (SERIAL_ERROR_*). */
unsigned long RdcuSrNtErrors(unsigned long ce);

/* The hold reasons from the flow state's bits (AC_FLOW.Status) and
   whether CTS holds the transmitter. */
unsigned long RdcuSrNtHolds(unsigned long flowStatus, int ctsHold);

/* The properties of a port with these limits and capabilities. */
void RdcuSrNtProps(const UCIF_LIMITS *l, unsigned long caps, RDCUSR_NT_COMMPROP *cp);

#endif /* RDCUSRNP_H */
