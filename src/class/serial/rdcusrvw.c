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
static WCHAR VwKeepName[] = L"\\Device\\RdcuSerialVcomm";

static long VwBegin(void *Driver)
{
    UNICODE_STRING name;
    NTSTATUS s;

    name.Buffer = VwKeepName;
    name.Length = (USHORT)(sizeof(VwKeepName) - sizeof(WCHAR));
    name.MaximumLength = (USHORT)sizeof(VwKeepName);
    s = IoCreateDevice((PDRIVER_OBJECT)Driver, 0, &name, FILE_DEVICE_UNKNOWN, 0, FALSE, &VwKeep);
    if (!NT_SUCCESS(s)) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcusrvw: the device that keeps the image was not made, %08lx\n",
                    (unsigned long)s);
        return (long)s;
    }
    VwKeep->Flags &= ~DO_DEVICE_INITIALIZING;
    return 0;
}

static void VwArrived(void *Fe, const RDCUSR_PORT_INFO *Info, unsigned long MinPort)
{
    (void)Fe;
    RdcuSrVpArrived(Info, MinPort);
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
