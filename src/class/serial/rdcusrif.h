/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * rdcusrif.h - the serial core's upper edge: the entries, the callbacks, the
 * control operations, the capabilities and the limits (design record 0013,
 * sections 5 and 16). From ucif.h, the interface between usbcom's VCOMM port
 * driver and its WDM driver, less its table, which the one binary does not
 * have (question 176); the entries are written here.
 *
 * From usb-wdm-free's src/serial/usbcom (commit 8f8ad83) by the range map
 * scripts/arrival-serial/serial-ranges.json; section numbers of "the design"
 * are those of usb-wdm-free's docs/design/serial.md. In a comment "the SYS" is the
 * port engine and "the VxD" the upper side.
 *
 * It uses only plain C types.
 *
 * Copyright (C) 2026 Yeo Kheng Meng
 */
#ifndef RDCUSRIF_H
#define RDCUSRIF_H

/* Kick flags */
#define UCK_TX        0x01   /* the transmit queue has data: pull it */
#define UCK_RX        0x02   /* the receive queue has room again */
#define UCK_PURGE_TX  0x04   /* PurgeComm(TX): abort OUT transfers in flight */
#define UCK_PURGE_RX  0x08   /* PurgeComm(RX): drop data held by the SYS */
#define UCK_TX_HOLD   0x10   /* software XOFF holds staged output */
#define UCK_TX_RESUME 0x20   /* software XON releases staged output */

/* Control operations, sent in call order and never coalesced (7.2) */
#define UCOP_LINE_CODING  1  /* Data[0..6] = SET_LINE_CODING payload */
#define UCOP_CONTROL      2  /* Value bit0 = DTR, bit1 = RTS */
#define UCOP_BREAK        3  /* Value = SEND_BREAK wValue (0xFFFF on, 0 off) */
#define UCOP_FLOW         4  /* chips (CDC ignores it): Value bit0 = fOutxCtsFlow, bit1 = fRtsFlow */

/* Or-ed into UCIF_OP.Op by PortClose's flush: the SYS takes the operation
   into the places it keeps for it (an open's last settings, such as a
   1200-baud touch, are never lost at close). The VxD keeps at most
   UCIF_VXD_OPS operations, plus a line coding and a flow setting a full
   queue held back, and then sends the DTR drop: UCIF_CLOSE_OPS in all. */
#define UCOP_F_CLOSING    0x80000000UL
#define UCIF_VXD_OPS      16
#define UCIF_CLOSE_OPS    (UCIF_VXD_OPS + 3)

typedef struct UCIF_OP {
    unsigned long Op;
    unsigned long Value;
    unsigned char Data[8];
} UCIF_OP;

/* The run a callback is made in (section 5.1): given to RdcuSrClose by a
   callback that closes its own session. */
#define RDCUSR_RUN_NONE      0UL            /* from work, outside every callback: may wait */
#define RDCUSR_RUN_DEFERRED  0xFFFFFFFFUL   /* from deferred, outside every callback: refused */

typedef struct UCIF_CALLBACKS {
    unsigned long Size;
    void *Context;
    /* Received bytes; returns how many were taken. The rest stays with
       the core until UCK_RX. */
    unsigned long (*RxData)(void *ctx, unsigned long run, const unsigned char *data,
                            unsigned long len);
    /* Fills buf with up to max bytes to send; returns the count. */
    unsigned long (*TxPull)(void *ctx, unsigned long run, unsigned char *buf,
                            unsigned long max);
    /* `sent` bytes reached the device (0 on error); `idle` is 1 when no
       OUT transfer is in flight any more. */
    void (*TxDone)(void *ctx, unsigned long run, unsigned long sent, unsigned long idle);
    /* A SERIAL_STATE notification (PSTN 1.2 6.5.4). */
    void (*SerialState)(void *ctx, unsigned long run, unsigned short state);
    /* The device is gone: RdcuSrClose is all that may be called after it. */
    void (*Gone)(void *ctx, unsigned long run);
} UCIF_CALLBACKS;

/* Pass &Base to RdcuSrOpen with Base.Size set to sizeof(UCIF_FILTERED_RX).
   In the same run context as RxData, compact the mutable span in place and
   return its remaining length. Runs once per span, even behind a full queue. */
typedef unsigned long (*UCIF_RX_FILTER)(void *ctx, unsigned long run,
                                       unsigned char *data, unsigned long len);
typedef struct UCIF_FILTERED_RX {
    UCIF_CALLBACKS Base;
    UCIF_RX_FILTER Filter;
} UCIF_FILTERED_RX;

/* Optional ordered status for bridges that carry it in the data packet.
   Use Rx.Filter before delivery, as for plain data. Packet returns -1
   when the initial status record cannot fit yet, or the bytes taken.
   First is clear on subsequent calls for a partially delivered packet. */
/* SerialState includes this bit for packet receivers when the core reports
   a receive overrun of its own. Packet status never includes it. */
#define UCIF_SS_RX_LOST 0x4000

typedef struct UCIF_PACKET_RX {
    UCIF_FILTERED_RX Rx;
    long (*Packet)(void *ctx, unsigned long run, unsigned short state,
                   int first, const unsigned char *data, unsigned long len);
    /* Optional filter for a packet with status, in place of Rx.Filter. */
    unsigned long (*FilterPacket)(void *ctx, unsigned long run, unsigned short state,
                                  unsigned char *data, unsigned long len);
} UCIF_PACKET_RX;

/* Extended callbacks for one automatic XON/XOFF byte. When the port
   offers UCIF_CAP_FLOW_TX and FlowPull is present, TxPull leaves automatic
   flow bytes for FlowPull. There is no separate completion for FlowPull. */
typedef struct UCIF_FLOW_TX {
    UCIF_PACKET_RX Rx;
    int (*FlowPull)(void *ctx, unsigned long run, unsigned char *byte);
} UCIF_FLOW_TX;

/* Return an unstaged flow byte to the upper side after an epoch change.
   Called in the same run as FlowPull, with no core lock held. */
typedef struct UCIF_FLOW_REQUEUE {
    UCIF_FLOW_TX Tx;
    void (*FlowRequeue)(void *ctx, unsigned long run, unsigned char byte);
} UCIF_FLOW_REQUEUE;

/* UCIF_TABLE.Caps */
#define UCIF_CAP_BREAK  0x0001   /* ACM bmCapabilities D2; a chip that sends break */
#define UCIF_CAP_LINE   0x0002   /* ACM bmCapabilities D1; every chip */
#define UCIF_CAP_FLOW   0x0004   /* a chip: RTS/CTS handshake (UCOP_FLOW), real CTS */
#define UCIF_CAP_CTSFLOW 0x0008  /* the chip holds its transmitter by CTS on its own (CP210x) */
#define UCIF_CAP_CTSNOW 0x0010   /* the chip reports CTS soon after open, unasked (FTDI, CP210x) */
#define UCIF_CAP_PAIRFLOW 0x0020 /* one RTS/CTS mode for both directions (FTDI, PL2303) */

#define UCIF_CAP_FLOW_TX 0x0080 /* automatic flow bytes have their own admission */
#define UCIF_CAP_NORTS 0x0040   /* no receive RTS handshake */

#define UCIF_FLOW_CTS   0x0001   /* UCOP_FLOW: transmit held while CTS is off */
#define UCIF_FLOW_RTS   0x0002   /* UCOP_FLOW: RTS driven by the receive side */

/*
 * What the port takes (design 6.3). A bit set in DataBits for each data
 * bit count (bit n: n bits), in StopBits and Parity for each DCB value
 * (StopBits 0 = 1, 1 = 1.5, 2 = 2; Parity 0 to 4). Max56Baud, if not 0,
 * is the highest rate with 5 or 6 data bits. The VxD copies them at open:
 * the table is not read after Gone.
 */
#define UCIF_STOP_UART 0x0100   /* stop selector depends on the data width */

typedef struct UCIF_LIMITS {
    unsigned long MinBaud;
    unsigned long MaxBaud;
    unsigned long DataBits;
    unsigned long StopBits;
    unsigned long Parity;
    unsigned long Max56Baud;
    unsigned long MinOtherBaud; /* MinBaud itself is also supported */
} UCIF_LIMITS;

/* A port's block, the core's: valid from RdcuSrPortInfo until Detach, and with
   a session open until that session's close. */
typedef struct RdcuSrPort RDCUSR_PORT;
struct RdcuClInst;
struct AC_DCB;

/* Statuses beside the contract's. */
#define RDCUSR_E_BUSY   (-100L)     /* a session is open, or the last one's close still runs */
#define RDCUSR_E_FULL   (-101L)     /* the queue is full: the caller keeps the operation */

typedef struct RDCUSR_PORT_INFO {
    RDCUSR_PORT  *Port;
    unsigned long Caps;             /* UCIF_CAP_* */
    UCIF_LIMITS   Limits;
    unsigned long Interface;        /* bInterfaceNumber */
    unsigned long PortIndex;        /* channel identity within this binding */
    unsigned long Family;           /* AC_FAM_* */
    unsigned long Vendor, Product;
    unsigned long SerialIndex;      /* iSerialNumber, 0 none */
} RDCUSR_PORT_INFO;

/*
 * The entries (record 0013, sections 5 and 5.1). Context work or deferred, the
 * core's lock not held; a callback may call them. None calls a callback, and
 * none waits but RdcuSrClose given RDCUSR_RUN_NONE (work). An entry begun is
 * waited for by Detach. A host calls Detach only once every entry it let
 * begin has returned, and lets none begin from then until Detach has
 * returned but from inside one of the core's callbacks (section 16.2).
 */
unsigned long RdcuSrPortCount(struct RdcuClInst *inst);
long RdcuSrPortInfo(struct RdcuClInst *inst, unsigned long n, RDCUSR_PORT_INFO *info);
long RdcuSrOpen(RDCUSR_PORT *port, const UCIF_CALLBACKS *cb);
long RdcuSrClose(RDCUSR_PORT *port, unsigned long run);
long RdcuSrKick(RDCUSR_PORT *port, unsigned long flags);
/* A session's ordered flow updates use the upper side's serial number. */
long RdcuSrKickOrdered(RDCUSR_PORT *port, unsigned long flags, unsigned long serial);
long RdcuSrControl(RDCUSR_PORT *port, const UCIF_OP *op);
/* The settings the mask names; 0, a status, or AcApplyDcb's and AcCheckLine's
   error (AC_IE_*), nothing changed. */
long RdcuSrSetState(RDCUSR_PORT *port, const struct AC_DCB *dcb, unsigned long mask);

#endif /* RDCUSRIF_H */
