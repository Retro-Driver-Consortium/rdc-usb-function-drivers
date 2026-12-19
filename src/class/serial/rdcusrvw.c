/*
 * rdcusrvw.c - the VCOMM side's WDM part (design record 0038, section 10;
 * record 0013, section 7.1; roadmap tasks 9.1 and 9.2): its side table for
 * the front end (rdcusrwd.h), the device object that keeps the image
 * loaded, and the side's wait.
 *
 * Begin, at DriverEntry on VMM, makes a named device object of the
 * driver's own and never deletes it (record 0013, question 183): with it
 * NTKERN kept one copy of the image and ran DriverEntry once, so the
 * PortOpen and name pointers VCOMM holds stay valid; without it NTKERN ran
 * DriverEntry again at another address after a removal and VCOMM faulted
 * at the next open (98 SE, ME; docs/testing/serial-vcomm-probe.md). A
 * second copy that runs all the same finds the name taken and fails its
 * DriverEntry, so it registers nothing. The side is pinned: DriverUnload
 * is cleared.
 *
 * x86 alone: the image's amd64 build has no VCOMM side.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <wdm.h>
#include "rdcusrwd.h"
#include "rdcusrvp.h"
#include "rdcuclut.h"

static PDEVICE_OBJECT VwKeep;
static KEVENT VwNumberLock;
static WCHAR VwKeepName[] = L"\\Device\\RdcuSerialVcomm";

static long VwBegin(void *Driver)
{
    PDRIVER_OBJECT driver = (PDRIVER_OBJECT)Driver;
    RDCUSR_VX_ENTRY entry;
    UNICODE_STRING name;
    NTSTATUS s;

    name.Buffer = VwKeepName;
    name.Length = (USHORT)(sizeof(VwKeepName) - sizeof(WCHAR));
    name.MaximumLength = (USHORT)sizeof(VwKeepName);
    s = IoCreateDevice(driver, 0, &name, FILE_DEVICE_UNKNOWN, 0, FALSE, &VwKeep);
    if (!NT_SUCCESS(s)) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcusrvw: the device that keeps the image was not made, %08lx\n",
                    (unsigned long)s);
        return (long)s;
    }
    KeInitializeEvent(&VwNumberLock, SynchronizationEvent, TRUE);
    VwKeep->Flags &= ~DO_DEVICE_INITIALIZING;
    if (!RdcuVpFormatEntry(&entry, (AC_U32)RdcuVpDriverControl, (AC_U32)driver->DriverStart,
                          driver->DriverSize, RdcuVxSystemTime()) || !RdcuVxPublishEntry(&entry)) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcusrvw: VCOMM hand-over was not published\n");
    }
    return 0;
}

typedef struct VW_PORT_SCAN {
    AC_PORT_CHOICE Choice;
    char Name[RDCUSR_VX_KEY_BYTES];
    char Data[RDCUSR_VX_KEY_BYTES];
} VW_PORT_SCAN;

static void VwNotePort(VW_PORT_SCAN *scan, unsigned long bytes)
{
    /* Registry strings may have a trailing NUL or no terminator. */
    if (bytes && bytes <= sizeof(scan->Data)) {
        if (scan->Data[bytes - 1] == 0)
            bytes--;
        AcNotePortName(&scan->Choice, scan->Data, bytes, 0);
    }
}

/* Win9x devnodes are Enum\\enumerator\\device\\instance. The instance's
   hardware key carries PortName, including for devices of class Modem. */
static void VwEnumPorts(VW_PORT_SCAN *scan, unsigned long key, unsigned depth)
{
    unsigned long i, child, result, bytes;

    if (depth == 0) {
        bytes = sizeof(scan->Data);
        if (RdcuVxRegPortName(key, scan->Data, &bytes) == 0)
            VwNotePort(scan, bytes);
        return;
    }
    for (i = 0;; i++) {
        result = RdcuVxRegEnumKey(key, i, scan->Name);
        if (result == RDCUSR_VX_MORE_DATA)
            continue;
        if (result != 0)
            break;
        child = RdcuVxRegOpen(key, scan->Name);
        if (child) {
            VwEnumPorts(scan, child, depth - 1);
            RdcuVxRegClose(child);
        }
    }
}

static void VwArrived(void *Fe, const RDCUSR_PORT_INFO *Info, unsigned long MinPort)
{
    VW_PORT_SCAN scan;
    AC_PORT_CHOICE empty = { { 0 }, { 0 }, 0, 0 };
    unsigned long key, i, bytes, result;

    (void)Fe;
    scan.Choice = empty;
    scan.Choice.Minimum = MinPort;
    (void)KeWaitForSingleObject(&VwNumberLock, Executive, KernelMode, FALSE, NULL);
    key = RdcuVxRegOpen(RDCUSR_VX_HKLM, "HARDWARE\\DEVICEMAP\\SERIALCOMM");
    if (key) {
        for (i = 0;; i++) {
            bytes = sizeof(scan.Data);
            result = RdcuVxRegEnumValue(key, i, scan.Name, scan.Data, &bytes);
            if (result == RDCUSR_VX_MORE_DATA)
                continue;
            if (result != 0)
                break;
            VwNotePort(&scan, bytes);
        }
        RdcuVxRegClose(key);
    }
    key = RdcuVxRegOpen(RDCUSR_VX_HKLM, "Enum");
    if (key) {
        VwEnumPorts(&scan, key, 3);
        RdcuVxRegClose(key);
    }
    (void)RdcuSrVpArrived(Info, &scan.Choice, 0);
    KeSetEvent(&VwNumberLock, IO_NO_INCREMENT, FALSE);
}

static void VwLeaving(void *Fe, RDCUSR_PORT *Port)
{
    (void)Fe;
    RdcuSrVpLeaving(Port);
}

static void VwLeft(void *Fe, RDCUSR_PORT *Port)
{
    (void)Fe;
    RdcuSrVpLeft(Port);
}

/* A wait of ms at PASSIVE_LEVEL, outside interrupt time. */
void RdcuSrVwSleep(unsigned long ms)
{
    LARGE_INTEGER due;

    due.QuadPart = -(LONGLONG)ms * 10000;
    (void)KeDelayExecutionThread(KernelMode, FALSE, &due);
}

const RDCUSR_WD_SIDE RdcuSrVxSide = { "vcomm", VwBegin, NULL, VwArrived, VwLeaving, VwLeft, 1 };
