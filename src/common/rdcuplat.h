/*
 * rdcuplat.h - which kernel a WDM image runs under: VMM (Windows 95 by
 * rdc-winwdm's WINWDM.386, 98, ME) or the NT kernel (NT 3.1 to 4.0 by
 * rdc-winwdm's WDMHOST.SYS, 2000 and later). One file, the same bytes, in
 * rdc-usb-function-drivers (src/common; its design record 0021) and
 * rdc-usb-windows (src/wdm; its design record 0025).
 *
 * The WDM version is not asked: 98, ME and the hosts of rdc-winwdm answer a
 * level, which says nothing of the kernel. Two facts are read, both at
 * DriverEntry, with no import and nothing that can fault:
 *
 *   - the registry path DriverEntry is given: NT's begins with \REGISTRY\
 *     in any case; NTKERN's and WINWDM.386's is the driver key under
 *     System\CurrentControlSet\Services\Class, with no \REGISTRY\;
 *   - on x86, the code selector the image runs under: 0x0008 is NT's
 *     kernel's; VMM's ring 0 is another (0x0028 as read).
 *
 * Both must say the same. When they do not, or no path was given, neither
 * question below is answered TRUE: a path written for one kernel is taken
 * only when that kernel is sure. A 64-bit image runs under NT alone, so
 * there NT is the answer and no selector is read (its value there is not
 * 0x0008).
 *
 * No header of any system is included and no type of one is used, so each
 * kit and the host tests build the same text.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUPLAT_H
#define RDCUPLAT_H

#ifdef __cplusplus
extern "C" {
#endif

/* The answer. */
#define RDCU_PLAT_UNREAD    0U  /* RdcuPlatInit not called yet */
#define RDCU_PLAT_VMM       1U
#define RDCU_PLAT_NT        2U
#define RDCU_PLAT_UNSURE    3U  /* the facts disagree, or no path */

/* The registry path's form. */
#define RDCU_PLAT_FORM_NONE 0U  /* no path, or an empty one */
#define RDCU_PLAT_FORM_VMM  1U  /* does not begin with \REGISTRY\, any case */
#define RDCU_PLAT_FORM_NT   2U  /* begins with it */

/* NT's kernel code selector on x86. */
#define RDCU_PLAT_CS_NT     0x0008U

/* The path's form: `path` is its UTF-16 text, `bytes` its length in bytes,
 * as a UNICODE_STRING holds them; it need not be terminated. Pure: it reads
 * the text and nothing else. Any IRQL at which that text may be read: with
 * text that may be paged out below DISPATCH_LEVEL, else (resident text, or
 * no path) any. No lock needed, any may be held. */
unsigned int __stdcall RdcuPlatPathForm(const unsigned short *path,
                                        unsigned int bytes);

/* The answer from the two facts; `wide` is 1 in a 64-bit image. Pure: it
 * reads its arguments alone. Any IRQL; no lock needed, any may be held. */
unsigned int __stdcall RdcuPlatDecide(unsigned int form,
                                      unsigned int selector,
                                      unsigned int wide);

/* Reads the facts and keeps the answer: once, first thing in DriverEntry,
 * with the registry path it was given (Buffer and Length; 0 and 0 for none).
 * PASSIVE_LEVEL, no lock held; the text may be paged (the loader's is). */
void __stdcall RdcuPlatInit(const unsigned short *path, unsigned int bytes);

/* 1 when the kernel is surely that one, else 0 (both 0 when unsure or not
 * read yet). Any IRQL, any lock: a read of a word no one writes after
 * DriverEntry. */
int __stdcall RdcuPlatIsVmm(void);
int __stdcall RdcuPlatIsNt(void);

/* The facts for a log line: the answer in bits 0 to 7, the path's form in
 * 8 to 15, the selector in 16 to 31 (0 in a 64-bit image). Any IRQL. */
unsigned long __stdcall RdcuPlatFacts(void);

#if defined(RDCU_PLAT_HOST)
/* Host tests: the selector RdcuPlatInit reads. */
extern unsigned int RdcuPlatHostSelector;
#endif

#ifdef __cplusplus
}
#endif

#endif
