/*
 * rdcuprdi.h - the printer device's interface (design record 0040, section
 * 4.2): the requests rdcuprn.sys answers and its port monitor, rdcuprmn.dll,
 * sends. Written here by the rules of usb-wdm-free's src/print/usbprn/
 * usbprn.h (commit 8f8ad83), which arrived as a candidate and is not built:
 * the front end keeps usbprn's controls as that file gives them.
 *
 * The public codes are those Windows' own USB printing driver answers on
 * later systems (function numbers 12 to 16, FILE_DEVICE_UNKNOWN,
 * METHOD_BUFFERED, FILE_ANY_ACCESS), so a tool written for it works here.
 * The values are written out here, not taken from a header.
 *
 * No header of any system: the port monitor includes this beside windows.h,
 * and the front end beside the WDM headers.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 Yeo Kheng Meng
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUPRDI_H
#define RDCUPRDI_H

/* CTL_CODE(FILE_DEVICE_UNKNOWN (0x22), function, METHOD_BUFFERED, FILE_ANY_ACCESS) */
#define RDCUPR_CTL(fn) ((0x22UL << 16) | ((unsigned long)(fn) << 2))

/* The public codes, as Windows' usbprint.sys numbers them. */
#define RDCUPR_IOCTL_GET_LPT_STATUS         RDCUPR_CTL(12)  /* out: 1 status byte */
#define RDCUPR_IOCTL_GET_1284_ID            RDCUPR_CTL(13)  /* out: length (2, big-endian) + id */
#define RDCUPR_IOCTL_VENDOR_SET_COMMAND     RDCUPR_CTL(14)  /* STATUS_NOT_SUPPORTED */
#define RDCUPR_IOCTL_VENDOR_GET_COMMAND     RDCUPR_CTL(15)  /* STATUS_NOT_SUPPORTED */
#define RDCUPR_IOCTL_SOFT_RESET             RDCUPR_CTL(16)

/* The private ones (design record 0040, section 4.2). */
#define RDCUPR_IOCTL_SET_TIMEOUTS           RDCUPR_CTL(0x800)   /* in: RDCUPR_TIMEOUTS */
#define RDCUPR_IOCTL_GET_INFO               RDCUPR_CTL(0x801)   /* out: RDCUPR_INFO */

/* Buffered data for the Windows 95 gateway (record 0058). */
#define RDCUPR_IOCTL_WRITE_DATA (RDCUPR_CTL(0x802) | 0x8000UL)
#define RDCUPR_IOCTL_READ_DATA  (RDCUPR_CTL(0x803) | 0x4000UL)
#define RDCUPR_DATA_MAX 65536UL

typedef struct RDCUPR_TIMEOUTS {
    unsigned long WriteMs;      /* a write that moves nothing for this long returns short; 0 = never */
    unsigned long ReadMs;       /* a read with no data for this long returns 0 bytes; 0 = 1000 ms */
} RDCUPR_TIMEOUTS;

#define RDCUPR_INFO_VERSION     1

/* RDCUPR_INFO's flags. */
#define RDCUPR_F_PRESENT        0x0001  /* device present and started */
#define RDCUPR_F_BIDI           0x0002  /* a bulk IN pipe is in use */
#define RDCUPR_F_1284_4         0x0004  /* protocol 03 only: data refused */
#define RDCUPR_F_STATUS_VALID   0x0008  /* LastStatus was read */
#define RDCUPR_F_WRITE_SHORT    0x0010  /* the last write returned short (timed out) */
#define RDCUPR_F_RESET_OTHER    0x0020  /* SOFT_RESET goes as 23h (the 1.0 code) */

typedef struct RDCUPR_INFO {
    unsigned long  Version;     /* RDCUPR_INFO_VERSION */
    unsigned long  Flags;       /* RDCUPR_F_* */
    unsigned short Vid, Pid;
    unsigned char  Interface, Alternate, Protocol, LastStatus;
    unsigned long  PortNumber;  /* n of USB00n */
    unsigned long  LastWriteBytes;
    unsigned long  WriteMs, ReadMs;
    char           Description[96];     /* from the 1284 id */
} RDCUPR_INFO;

#endif /* RDCUPRDI_H */
