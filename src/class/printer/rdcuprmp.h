/*
 * rdcuprmp.h - the port monitor's part with no system header (design record
 * 0040, section 4.2): the ports its scan has found, the write's limit from
 * the spooler's two timeouts, and the reason a short write reports. Written
 * here by the rules of usb-wdm-free's src/print/usbprn/usbprnmn.c (commit
 * 8f8ad83); the monitor's Windows part, rdcuprmn.c, calls these.
 *
 * No header of any system: the Win32 error numbers below are winerror.h's,
 * written as numbers, and the port names are the printer core's pure part
 * (rdcuprco.h), which is built into the monitor from the same file.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 Yeo Kheng Meng
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUPRMP_H
#define RDCUPRMP_H

#include "rdcuprco.h"

/* The timeouts, in ms (usbprnmn.c's UM_*_MS and UM_TIMEOUT_*_MS). */
#define RDCUPM_WRITE_DEFAULT_MS 45000UL     /* until the spooler sets the port timeouts */
#define RDCUPM_READ_DEFAULT_MS  1000UL
#define RDCUPM_TIMEOUT_MIN_MS   1000UL
#define RDCUPM_TIMEOUT_MAX_MS   3600000UL   /* 1 hour */

/* The Win32 errors a short write reports (winerror.h). Windows 98's spooler
   offers Retry for these two and deletes the job for most others, so every
   cause but paper is ERROR_NOT_READY (usbprnmn.c's UmWin32Error). */
#define RDCUPM_ERR_PAPER        28UL    /* ERROR_OUT_OF_PAPER */
#define RDCUPM_ERR_NOT_READY    21UL    /* ERROR_NOT_READY */

/* The port set: bit n of used[n >> 3], n 1 to RDCUPR_PORT_MAX, as the
   printer core's RdcuPrLowestFree reads it (RDCUPR_PORT_MAX / 8 + 1 bytes). */
void RdcuPmClear(unsigned char *used);

/* Marks port n; n outside 1 to RDCUPR_PORT_MAX is ignored. */
void RdcuPmMark(unsigned char *used, unsigned long n);

/* 1 when port n is marked; 0 outside 1 to RDCUPR_PORT_MAX. */
int RdcuPmUsed(const unsigned char *used, unsigned long n);

/* The marked ports, 0 to RDCUPR_PORT_MAX. */
unsigned long RdcuPmCount(const unsigned char *used);

/*
 * A printer's "Transmission retry" in ms, 0 when it is not usable. On 98 SE
 * the field (and the write timeout SetPortTimeOuts passes) came as
 * 45000000 for the dialog's "45 seconds": a thousand times the value in ms
 * (usbprn's printing.md 7.1). So 1 to 3600 is read as seconds, 3601 to
 * 999999 as ms, and from 1000000 as that larger unit; a result outside 1 s
 * to 1 hour is not used.
 */
unsigned long RdcuPmRetryMs(unsigned long v);

/*
 * The write's limit: the printer's "Transmission retry" when it reads as 1 s
 * to 1 hour; else the write timeout SetPortTimeOuts gave, when that is 1 s
 * to 1 hour in ms; else 45 s.
 */
unsigned long RdcuPmWriteMs(unsigned long retryMs, unsigned long ctoWriteMs);

/* The read's limit: the one SetPortTimeOuts gave, else 1,000 ms. */
unsigned long RdcuPmReadMs(unsigned long ctoReadMs);

/* The Win32 error for a status the core mapped (RdcuPrStatusError): paper to
   RDCUPM_ERR_PAPER, every other cause to RDCUPM_ERR_NOT_READY. */
unsigned long RdcuPmError(int coreStatus);

#endif /* RDCUPRMP_H */
