/* rdcuaubk.h - what the clock walk of usb-wdm-free's uacusb.c, as it arrived
 * (src/test/audio/common/uacusb.c), needs of the kernel, so that the walk
 * runs on the build host (design record 0017, sections 3.3 and 5; roadmap
 * task 7.6). scripts/test-audio.ps1 writes the walk's lines of that file,
 * held to its SHA-256 and unchanged, after this header into one unit that
 * tests/host/rdcuaubc.c includes.
 *
 * Written here, not taken from a kit: the types are the sizes the walk
 * reads them at on x86 (ULONG 32 bits on every compiler, so the walk's sums
 * wrap where the driver's do); a class request goes to the fake device of
 * rdcuauvx.h in place of a URB; the device's gate is inactive (a null gate
 * here; uacusb.c has it inactive always on 98 SE and ME), so the lock and
 * the claim lock are taken at once and no request is refused by it. UAC_USB is a stand-in holding only the members
 * SetClock reads and writes, under their names.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUAUBK_H
#define RDCUAUBK_H
#include <stdlib.h>
#include <string.h>
#include "uacdesc.h"
#include "rdcuauvx.h"
#ifdef _MSC_VER
/* The walk's own lines at this compiler's level 4: a comparison returned as
 * BOOLEAN. Its source builds it at /W3 (usb-wdm-free's uac1 build.cmd), where
 * the conversion is not reported; nothing of it is changed here. */
#pragma warning(disable : 4244)
#endif

typedef unsigned char UCHAR, *PUCHAR, BOOLEAN;
typedef unsigned short USHORT;
typedef unsigned int ULONG;
typedef int LONG, NTSTATUS;
typedef void *PVOID, *PDEVICE_OBJECT, *USBD_CONFIGURATION_HANDLE;
typedef int KMUTEX, KSPIN_LOCK, KIRQL;
#define TRUE 1
#define FALSE 0
#define VOID void

#define STATUS_SUCCESS ((NTSTATUS)0x00000000L)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001L)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BBL)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000DL)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009AL)
#define STATUS_DEVICE_NOT_READY ((NTSTATUS)0xC00000A3L)
#define STATUS_DEVICE_BUSY ((NTSTATUS)0x80000011L)
#define STATUS_DEVICE_CONFIGURATION_ERROR ((NTSTATUS)0xC0000182L)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)

#define PASSIVE_LEVEL 0
static KIRQL Irql = PASSIVE_LEVEL;
#define KeGetCurrentIrql() Irql
#define NonPagedPool 0
#define TAG 0
#define ExAllocatePoolWithTag(pool, bytes, tag) malloc(bytes)
#define ExFreePool(p) free(p)
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define KeAcquireSpinLock(lock, old) (*(old) = 0)
#define KeReleaseSpinLock(lock, old) ((void)(old))
#define KeWaitForSingleObject(lock, a, b, c, d) ((void)(lock))
#define KeReleaseMutex(lock, wait) ((void)(lock))

typedef struct UAC_GATE UAC_GATE;
typedef struct UAC_DEV UAC_DEV;
typedef struct UAC_USB UAC_USB;
struct UAC_USB {
    UAC_DEV *Dev;
    UAC_ALT Alt;
    ULONG Rate;
    UAC_CLOCK_PATH Path;
    BOOLEAN ClockHeld;
    struct { ULONG ClockId, ClockHz; } Stats;
};

/* The gate inactive: uacusb.c's GateOn is false for a null gate, its LockDev
 * then waits on the device mutex alone, and UacGateFailed answers 0. */
static BOOLEAN GateOn(UAC_GATE *g) { (void)g; return FALSE; }
static LONG UacGateFailed(UAC_GATE *g) { (void)g; return 0; }

NTSTATUS UacUsbRates(UAC_DEV *d, UAC_BYTE terminal, ULONG *rates, ULONG max, ULONG *count);

/* Defined after the walk's own lines, which declare UAC_DEV. */
static NTSTATUS LockDev(UAC_DEV *d);
static NTSTATUS EntityRequest(UAC_DEV *d, UCHAR entity, int input, UCHAR request,
                              UCHAR selector, UCHAR channel, PVOID bytes, ULONG *length);
#endif
