/*
 * rdcutnep.h - the CDC-ECM test miniport's part with no system header
 * (design record 0039, section 7; roadmap questions 722 and 723): the walk
 * of a configuration descriptor for a CDC-ECM function, the MAC address
 * string, the notifications of the communications interface, the rule for a
 * zero-length packet after a frame, and the bounds of a received frame.
 * rdcutnet.c, the NDIS and WDM glue, calls these and nothing of them calls
 * the system.
 *
 * A class member since design record 0096, not a core of this repository
 * (question 472). The values are from the USB 2.0
 * specification, chapter 9 (the standard descriptors), the CDC 1.2
 * specification (Errata 1: the class codes, tables 3, 4 and 6; CS_INTERFACE,
 * table 12; the functional descriptor subtypes, table 13; the Union
 * descriptor, 5.2.3.2; the notifications, 6.3.1 and 6.3.3 with table 21)
 * and the ECM 1.2 subclass specification (the Ethernet Networking
 * functional descriptor and its MAC string, 5.4, table 3; segment
 * delineation by a short or zero-length packet, 3.3.1).
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUTNEP_H
#define RDCUTNEP_H

#include "rdcutypes.h"

/* Descriptor types (USB 2.0, table 9-5) and the CDC ones */
#define RDCUTN_DT_CONFIG        0x02
#define RDCUTN_DT_STRING        0x03
#define RDCUTN_DT_INTERFACE     0x04
#define RDCUTN_DT_ENDPOINT      0x05
#define RDCUTN_DT_CS_INTERFACE  0x24

#define RDCUTN_CLASS_COMM       0x02
#define RDCUTN_SUBCLASS_ECM     0x06
#define RDCUTN_CLASS_DATA       0x0A

#define RDCUTN_CS_HEADER        0x00
#define RDCUTN_CS_UNION         0x06
#define RDCUTN_CS_ETHERNET      0x0F

/* Notifications: bmRequestType of every one, and two bNotification codes */
#define RDCUTN_NOTIFY_TYPE      0xA1
#define RDCUTN_NOTIFY_CONNECT   0x00
#define RDCUTN_NOTIFY_SPEED     0x2A
#define RDCUTN_NOTIFY_MAX       64  /* capacity of the adapter's notification buffer */

/* The Ethernet frame without its frame check sequence */
#define RDCUTN_FRAME_HEADER     14
#define RDCUTN_FRAME_MAX        1514

/* What RdcuTnFindEcm answers */
#define RDCUTN_OK               0
#define RDCUTN_E_BAD            1   /* a descriptor's length runs past the data or is below 2 */
#define RDCUTN_E_NO_ECM         2   /* no communications interface of the Ethernet subclass */
#define RDCUTN_E_NO_FUNC        3   /* its union or Ethernet functional descriptor is missing */
#define RDCUTN_E_NO_NOTIFY      4   /* no interrupt IN endpoint on it */
#define RDCUTN_E_NO_DATA        5   /* no data interface with one bulk IN and one bulk OUT */

/* A CDC-ECM function as one configuration descriptor gives it */
typedef struct RdcuTnFuncS {
    UCHAR  ConfigValue;     /* bConfigurationValue */
    UCHAR  CommIf;          /* the communications interface, alternate 0 */
    UCHAR  CommEndpoints;   /* its bNumEndpoints */
    UCHAR  NotifyEp;        /* its interrupt IN endpoint */
    USHORT NotifyMax;
    UCHAR  DataIf;          /* the union's first subordinate interface */
    UCHAR  DataIdleEndpoints; /* bNumEndpoints of its alternate 0 */
    UCHAR  DataAlt;         /* the alternate with the two bulk endpoints */
    UCHAR  DataEndpoints;   /* bNumEndpoints of the chosen alternate */
    UCHAR  BulkIn;
    UCHAR  BulkOut;
    USHORT BulkInMax;
    USHORT BulkOutMax;
    UCHAR  MacString;       /* iMACAddress */
    USHORT MaxSegment;      /* wMaxSegmentSize */
} RDCUTN_FUNC;

/* The link as the notifications tell it */
typedef struct RdcuTnLinkS {
    UCHAR Connected;        /* 1 connected, 0 not */
    ULONG DownBits;         /* bits per second toward the host; 0 until told */
} RDCUTN_LINK;

/* One zero-initialized state per input pipe, shared by that pipe's IN
   transfers; the caller serializes access to it. */
typedef struct RdcuTnRetryS {
    UCHAR Rounds;           /* retry rounds armed since the last success */
    UCHAR Armed;            /* a retry timer is pending */
} RDCUTN_RETRY;

#define RDCUTN_RETRY_ROUNDS       16
#define RDCUTN_RETRY_HANG_ROUNDS   4

#define RDCUTN_NOMEM_MS         1000

/* What RdcuTnRetryFailure and RdcuTnRetryNoMem answer */
#define RDCUTN_RETRY_STOP        0   /* removal or shutdown */
#define RDCUTN_RETRY_WAIT        1   /* arm the timer for the given delay */
#define RDCUTN_RETRY_JOIN        2   /* wait for the timer already armed */
#define RDCUTN_RETRY_DEAD        3   /* no rounds left */

/* Zero-initialized per adapter. The caller serializes access. */
typedef struct {
    UCHAR Fails;
} RDCUTN_RESETS;

#define RDCUTN_RESET_MAX        4

/* Zero-initialized per watched transfer. The caller serializes access. */
typedef struct {
    ULONG Seq;
    ULONG Ms;
    UCHAR Cancelled;
} RDCUTN_WATCH;

#define RDCUTN_STUCK_MS         6000
#define RDCUTN_GIVEUP_MS        12000
#define RDCUTN_WATCH_NONE       0
#define RDCUTN_WATCH_CANCEL     1
#define RDCUTN_WATCH_GIVEUP     2

/* What RdcuTnNotify answers */
#define RDCUTN_N_NONE           0   /* not a notification of this function, or one not followed */
#define RDCUTN_N_LINK           1   /* Connected changed */
#define RDCUTN_N_SPEED          2   /* DownBits changed */

/* Finds a CDC-ECM function in one whole configuration descriptor of Length
   bytes. Fills *F only when it answers RDCUTN_OK. Any context. */
int RdcuTnFindEcm(const UCHAR *Config, ULONG Length, RDCUTN_FUNC *F);

/* Reads a MAC address from a string descriptor of Length bytes: twelve
   hexadecimal digits (ECM 1.2, table 3, names 0-9 and A-F; lower case is
   taken too). Answers 1 and fills Mac, or 0 when the
   descriptor is not that or the address is a group or all-zero address.
   Any context. */
int RdcuTnParseMac(const UCHAR *String, ULONG Length, UCHAR Mac[6]);

/* Takes one notification of Length bytes into *L; answers RDCUTN_N_*.
   Any context. */
int RdcuTnNotify(const UCHAR *Buffer, ULONG Length, RDCUTN_LINK *L);

/* Fits the longest ECM notification in whole packets, up to the adapter's
   buffer capacity. Any context. */
ULONG RdcuTnNotifyLength(USHORT NotifyMax);

/* 1 for removal status on either edge of a completion. Any context. */
int RdcuTnStatusGone(ULONG NtStatus, ULONG UsbdStatus);

/* 1 for the USB device-not-responding status. Any context. */
int RdcuTnStatusNoResponse(ULONG NtStatus, ULONG UsbdStatus);

/* Queues a failed IN transfer by returning RDCUTN_RETRY_*. DelayMs must not
   be NULL: it is the delay for WAIT and zero otherwise. The caller keeps one
   RDCUTN_RETRY per input pipe, so that one pipe's success does not hide the
   other's failures. A notification length above RDCUTN_NOTIFY_MAX is shorter
   than one packet of the endpoint (documented cap). Any context. */
int RdcuTnRetryFailure(RDCUTN_RETRY *Retry, ULONG NtStatus, ULONG UsbdStatus,
                       int Stopping, ULONG *DelayMs);

/* Queues a resource retry without spending a device-failure round. DelayMs
   is the delay for WAIT and zero otherwise. Any context. */
int RdcuTnRetryNoMem(RDCUTN_RETRY *Retry, int Stopping, ULONG *DelayMs);

/* Opens the next round before the caller resubmits waiting transfers.
   Any context. */
void RdcuTnRetryFired(RDCUTN_RETRY *Retry);

/* A successful IN transfer clears the failure count. A pending timer still
   owes its waiting transfers a retry. Any context. */
void RdcuTnRetrySuccess(RDCUTN_RETRY *Retry);

/* 1 when consecutive failed rounds warrant a miniport reset. Any context. */
int RdcuTnHung(const RDCUTN_RETRY *Retry);

/* Clears the whole policy state as part of resetting the miniport. The
   caller owns the timer and the waiting transfers. Any context. */
void RdcuTnRetryReset(RDCUTN_RETRY *Retry);

/* Counts an allowed full reset, saturating at 255. Host requests always
   proceed; a self reset proceeds only while budget remains. Any context. */
int RdcuTnResetBegin(RDCUTN_RESETS *R, int Host);

/* A good bulk IN or notification completion restores the reset budget.
   Any context. */
void RdcuTnResetGood(RDCUTN_RESETS *R);

/* 1 when the self-reset budget is spent. Any context. */
int RdcuTnResetGaveUp(const RDCUTN_RESETS *R);

/* Seq changes on each submit and is zero when idle. Only a repeated
   nonzero Seq adds AddMs. CANCEL is sent once per step and GIVEUP
   persists until the step changes or goes idle. Any context. */
int RdcuTnWatch(RDCUTN_WATCH *W, ULONG Seq, ULONG AddMs);

/* The link speed NDIS is told, in units of 100 bits per second: the rate
   the device gave, else 10 Mbit/s. Any context. */
ULONG RdcuTnLinkSpeed(const RDCUTN_LINK *L);

/* 1 when a frame of FrameLength bytes on a bulk OUT endpoint of MaxPacket
   bytes needs a zero-length packet after it to end. Any context. */
int RdcuTnNeedZlp(ULONG FrameLength, USHORT MaxPacket);

/* 1 when a received frame of Length bytes is passed up: from the header to
   the descriptor's wMaxSegmentSize (1514 when it says 0). Any context. */
int RdcuTnFrameOk(ULONG Length, USHORT MaxSegment);

#endif
