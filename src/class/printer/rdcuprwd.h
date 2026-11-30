/*
 * rdcuprwd.h - the device interface of rdcuprn.sys, shared with its port
 * monitor (design record 0040, section 4.2): the IOCTL_USBPRINT_* control
 * codes and the UP_TIMEOUTS and UP_INFO forms of usb-wdm-free's usbprn.h,
 * which the front end keeps as usbprn.h gives them. The public codes have
 * the values Windows' own USB printing driver answers on later systems
 * (function numbers 12 to 16, FILE_DEVICE_UNKNOWN, METHOD_BUFFERED,
 * FILE_ANY_ACCESS), so tools written for that interface work here. The
 * values are written out, not taken from a header.
 *
 * No operating system's header: the forms are this file's own, so the
 * front end, the port monitor (a Win32 DLL) and the host test build the
 * one header.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUPRWD_H
#define RDCUPRWD_H

/* CTL_CODE(FILE_DEVICE_UNKNOWN (0x22), function, METHOD_BUFFERED,
   FILE_ANY_ACCESS). */
#define UP_CTL(fn) ((0x22UL << 16) | ((unsigned long)(fn) << 2))

#define IOCTL_USBPRINT_GET_LPT_STATUS       UP_CTL(12)  /* out: 1 status byte */
#define IOCTL_USBPRINT_GET_1284_ID          UP_CTL(13)  /* out: length (2, big-endian) + id */
#define IOCTL_USBPRINT_VENDOR_SET_COMMAND   UP_CTL(14)  /* STATUS_NOT_SUPPORTED */
#define IOCTL_USBPRINT_VENDOR_GET_COMMAND   UP_CTL(15)  /* STATUS_NOT_SUPPORTED */
#define IOCTL_USBPRINT_SOFT_RESET           UP_CTL(16)

/* Private. */
#define IOCTL_USBPRN_SET_TIMEOUTS           UP_CTL(0x800)   /* in: UP_TIMEOUTS */
#define IOCTL_USBPRN_GET_INFO               UP_CTL(0x801)   /* out: UP_INFO */

/* Buffered data for the Windows 95 gateway (record 0058). */
#define IOCTL_USBPRN_WRITE_DATA (UP_CTL(0x802) | 0x8000UL)
#define IOCTL_USBPRN_READ_DATA  (UP_CTL(0x803) | 0x4000UL)
#define RDCUPR_DATA_MAX 65536UL

typedef struct UP_TIMEOUTS {
    unsigned long WriteMs;      /* a write that moves nothing for this long returns short; 0 = never */
    unsigned long ReadMs;       /* a read with no data for this long returns 0 bytes; 0 = 1000 ms */
} UP_TIMEOUTS;

#define UP_INFO_VERSION     1UL

#define UP_F_PRESENT        0x0001UL    /* device present and started */
#define UP_F_BIDI           0x0002UL    /* a bulk IN pipe is in use */
#define UP_F_1284_4         0x0004UL    /* protocol 03 only: data refused */
#define UP_F_STATUS_VALID   0x0008UL    /* LastStatus was read */
#define UP_F_WRITE_SHORT    0x0010UL    /* the last write returned short (timed out) */
#define UP_F_RESET_OTHER    0x0020UL    /* SOFT_RESET goes as 23h (the 1.0 code) */

typedef struct UP_INFO {
    unsigned long  Version;     /* UP_INFO_VERSION */
    unsigned long  Flags;       /* UP_F_* */
    unsigned short Vid, Pid;
    unsigned char  Interface, Alternate, Protocol, LastStatus;
    unsigned long  PortNumber;  /* n of USB00n */
    unsigned long  LastWriteBytes;
    unsigned long  WriteMs, ReadMs;
    char           Description[96];    /* from the 1284 id, usbprn.h's UP_INFO */
} UP_INFO;

#endif /* RDCUPRWD_H */
