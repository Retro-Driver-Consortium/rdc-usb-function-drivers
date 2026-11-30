/*
 * rdcumssn.h - the slot layer's names of the interim seam, on the contract
 * (design record 0008, section 19): what rdcumssc.h includes in place of
 * usbnt.h, so that the slot layer (rdcumssl.c, WINUSB 1.4's usbmsc.c) and
 * its interface build for a host of the contract with no header of the
 * seam and no line of theirs changed but rdcumssc.h's include. Since the
 * interim seam's end (rdc-usb-core's record 0056, step 11) it is included
 * whether or not RDCU_ON_CONTRACT is defined.
 *
 * What it gives: the statuses, the log's levels and the byte-order reads
 * the slot layer and its hosts use, with the seam's values (rdc-usb-core's
 * usbnt.h; facts, so that a host's comparisons read as they did); and the
 * seam's services the slot layer calls, each renamed to a name of the slot
 * layer's own, so that none was the seam's symbol while rdc-usb-core's
 * seam library was still linked beside the contract (its record 0056,
 * steps 10 and 11):
 *
 *   UsbMemCpy, UsbMemSet, UsbMemCmp, PUTBE16, PUTBE32, UsbLog, OsTimeMs and
 *   UsbNotifyChange, defined by rdcumssv.c over the class-driver contract's
 *   helpers (src/common/rdcuclut.h) and services (rdcuclsv.h);
 *   OsGetConfig, as RdcuMsSlConfig, the host's setting; the NT side's
 *   slot layer (rdcumsns.c) supplies its default.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUMSSN_H
#define RDCUMSSN_H

#include "rdcutypes.h"

/* The statuses: the seam's values (usbnt.h) */
#define USB_OK              0
#define USB_ERR_STALL       (-1)
#define USB_ERR_IO          (-2)
#define USB_ERR_TIMEOUT     (-3)
#define USB_ERR_ABORTED     (-4)
#define USB_ERR_NODEV       (-5)
#define USB_ERR_NOMEM       (-6)
#define USB_ERR_PARAM       (-7)
#define USB_ERR_BABBLE      (-8)
#define USB_ERR_BUSY        (-9)

/* The log's levels: the seam's, which are the class log's (RDCUCL_UT_ERR 1
   to RDCUCL_UT_TRACE 4) */
#define LOG_ERR             1
#define LOG_INFO            2
#define LOG_DBG             3
#define LOG_TRACE           4

/* Little-endian and big-endian reads at any alignment */
#define GET16(p)    ((USHORT)(((const UCHAR *)(p))[0] | (((const UCHAR *)(p))[1] << 8)))
#define GET32(p)    ((ULONG)GET16(p) | ((ULONG)GET16((const UCHAR *)(p) + 2) << 16))
#define GETBE16(p)  ((USHORT)((((const UCHAR *)(p))[0] << 8) | ((const UCHAR *)(p))[1]))
#define GETBE32(p)  (((ULONG)GETBE16(p) << 16) | GETBE16((const UCHAR *)(p) + 2))

/* The seam's services, by the slot layer's own names (rdcumssv.c) */
#define UsbMemCpy           RdcuMsSlMemCpy
#define UsbMemSet           RdcuMsSlMemSet
#define UsbMemCmp           RdcuMsSlMemCmp
#define PUTBE16             RdcuMsSlPutBe16
#define PUTBE32             RdcuMsSlPutBe32
#define UsbLog              RdcuMsSlLog
#define OsTimeMs            RdcuMsSlClockMs
#define UsbNotifyChange     RdcuMsSlChanged
#define OsGetConfig         RdcuMsSlConfig

void    UsbMemCpy(void *Dst, const void *Src, ULONG Len);
void    UsbMemSet(void *Dst, int Val, ULONG Len);
int     UsbMemCmp(const void *A, const void *B, ULONG Len);
void    PUTBE16(void *P, USHORT V);
void    PUTBE32(void *P, ULONG V);
/* A line at a level (LOG_*), formatted as the class log formats
   (rdcuclut.h), dropped above RdcuClUtLevel. Any context */
void    UsbLog(ULONG Level, const char *Fmt, ...);
/* RdcuClClockMs. Any context */
ULONG   OsTimeMs(void);
/* The seam's notice of a change of the slots, for its tools' views; no
   tool reads one on the contract, and the host is told by
   OsScsiMediaChange. Any context */
void    UsbNotifyChange(void);
/* The host's: a setting of the slot layer by its name (RdcUsbStorageMaxDisks),
   else Default; the slot layer bounds it. Work */
ULONG   OsGetConfig(const char *Name, ULONG Default);

#endif /* RDCUMSSN_H */
