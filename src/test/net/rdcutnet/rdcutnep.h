/*
 * rdcutnep.h - the CDC-ECM test miniport's part with no system header
 * (design record 0039, section 7; roadmap questions 722 and 723): the walk
 * of a configuration descriptor for a CDC-ECM function, the MAC address
 * string, the notifications of the communications interface, the rule for a
 * zero-length packet after a frame, and the bounds of a received frame.
 * rdcutnet.c, the NDIS and WDM glue, calls these and nothing of them calls
 * the system.
 *
 * A test member (src/test/README.md): never staged or shipped, not a core of
 * this repository (question 472). The values are from the USB 2.0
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
