/*
 * rdcuhcsr.h - the HID class stand-in's status record (design record 0023,
 * section 13; roadmap task 6.6): which registry key the stand-in read
 * RdcUsbHidPollMs from and the poll interval it applies, for a program
 * that shows or edits that setting. Plain C types and no include, so that
 * a Win32 program includes it as it is.
 *
 * The stand-in that is loaded answers it once a minidriver's registration
 * has been taken and its device was made; each loader keeps the image,
 * and the device, until Windows exits. The device answers by its own
 * name, and by its link where that was made too. Where no stand-in is
 * loaded (Windows 98 and later, with a HID class of their own), before a
 * registration is taken, and where the device or its link could not be
 * made, the link is not the stand-in's: it does not open, or it opens
 * something else that made a link of that name. Check Size and Version
 * before taking the record.
 *
 *   - Reaching it: on NT 3.1 to 4.0, CreateFile on \\.\RdcuHidClass,
 *     any access (the request asks none); on Windows 95, rdc-winwdm's
 *     gateway, WK_GATE_OPEN with the name RdcuHidClass (its
 *     docs/using/vmm-gateway.md).
 *   - The request: DeviceIoControl with RDCUHC_IOCTL_STATUS, any input
 *     ignored, an output of at least RDCUHC_ST_HEAD bytes. The stand-in copies its
 *     record, as much of it as the output holds, and answers the bytes
 *     copied; a shorter output is refused (STATUS_BUFFER_TOO_SMALL). Read
 *     Size and Version first: a field is there when the record's Size
 *     and the bytes answered both reach past it.
 *   - The record does not change once it can be read.
 *
 * Names are drafts (roadmap task 0.7): rdcu, hc for the HID class
 * stand-in, sr for its status record.
 *
 * C89, ASCII.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUHCSR_H
#define RDCUHCSR_H

/* The device and its link (drafts, task 0.7) */
#define RDCUHC_ST_DEVICE        L"\\Device\\RdcuHidClass"
#define RDCUHC_ST_LINK          L"\\DosDevices\\RdcuHidClass"
#define RDCUHC_ST_NAME          "RdcuHidClass"            /* after \\.\, or WK_GATE_OPEN's name */

/* CTL_CODE(FILE_DEVICE_UNKNOWN, 0x8C0, METHOD_BUFFERED, FILE_ANY_ACCESS) (devioctl.h) */
#define RDCUHC_IOCTL_STATUS     0x00222300UL

#define RDCUHC_ST_VERSION       1UL
#define RDCUHC_ST_HEAD          8UL     /* Size and Version: the least output answered */
#define RDCUHC_ST_PATH_CHARS    260     /* Path's room, its terminator included */

/* Flags */
#define RDCUHC_STF_PATH         0x00000001UL    /* the registration gave a registry path */
#define RDCUHC_STF_PATH_CUT     0x00000002UL    /* Path holds its first RDCUHC_ST_PATH_CHARS - 1
                                                   characters only; PathBytes is the whole */
#define RDCUHC_STF_KEY          0x00000004UL    /* the key the path names was opened */
#define RDCUHC_STF_READ         0x00000008UL    /* RdcUsbHidPollMs was there, a REG_DWORD or four
                                                   bytes of REG_BINARY: StoredMs */
#define RDCUHC_STF_STORED_USED  0x00000010UL    /* StoredMs was within MinMs to MaxMs and is
                                                   AppliedMs; clear: AppliedMs is DefaultMs */
#define RDCUHC_STF_REGISTERED   0x00000020UL    /* the registration that made the stand-in was
                                                   itself taken; clear: it was refused after the
                                                   stand-in was made, and a later one was taken */

/* Version 1. Nine fields of four bytes (unsigned long, 32 bits with Windows' x86 and amd64
   compilers alike), then Path, two-byte characters on a four-byte boundary, so that no compiler
   pads it: Path at 36, 556 bytes in all */
typedef struct RdcuHcStatusS {
    unsigned long   Size;           /* bytes of this record as the stand-in has it */
    unsigned long   Version;        /* RDCUHC_ST_VERSION */
    unsigned long   Flags;          /* RDCUHC_STF_* */
    unsigned long   AppliedMs;      /* the interval of a polled device's reads, in force */
    unsigned long   StoredMs;       /* the number read, where RDCUHC_STF_READ; else 0 */
    unsigned long   DefaultMs;      /* taken where none was read or it lay outside the bounds */
    unsigned long   MinMs;          /* the bounds a stored number is held to */
    unsigned long   MaxMs;
    unsigned long   PathBytes;      /* the registry path's length as given, in whole characters'
                                       bytes (an odd last byte dropped), without a terminator; 0
                                       where none was given */
    unsigned short  Path[RDCUHC_ST_PATH_CHARS]; /* that path, UTF-16, as the loader gave it to the
                                       DriverEntry of the minidriver whose registration made the
                                       stand-in, ended by a 0 */
} RDCUHC_STATUS;

#endif /* RDCUHCSR_H */
