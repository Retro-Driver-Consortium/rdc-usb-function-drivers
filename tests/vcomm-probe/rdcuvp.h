/*
 * rdcuvp.h - the VCOMM probe build of rdcuser.sys (design record 0013,
 * section 7.1; docs/testing/serial-vcomm-probe.md). Test code only: nothing
 * of it is shipped, and it holds no device-kind logic.
 *
 * The two halves of the probe image share this header. rdcuvpw.c is the WDM
 * side, compiled against the Windows 98 DDK's wdm.h; rdcuvpx.c is the side
 * that calls VMM and VCOMM with int 20h, compiled against the 98 DDK's
 * basedef.h, vmm.h and vcomm.h. The two sets of headers do not mix in one
 * file, so this header names only plain C types.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef RDCUVP_H
#define RDCUVP_H

/* The probe's modes, the bits of the test-only value RdcUsbSerialProbeMode
   in the device's driver key (rdcuvp.inf writes the default). */
#define VP_MODE_ADD_AT_START   0x01  /* _VCOMM_Add_Port from the start */
#define VP_MODE_READD_ON_CLOSE 0x02  /* _VCOMM_Add_Port again after each close */
#define VP_MODE_CHILD          0x04  /* a child devnode of class Ports */
#define VP_MODE_NO_REGISTER    0x08  /* no _VCOMM_Register_Port_Driver */
#define VP_MODE_KEEP_DEVICE    0x10  /* a device object of the driver's own,
                                        made at DriverEntry and never deleted
                                        on 9x, to keep the image loaded */
#define VP_MODE_COM3           0x20  /* the port named COM3, not COM7: 98's
                                        HyperTerminal offers COM1 to COM4 */

/* The log: one line per call to port 0xE9, QEMU's isa-debugcon (rdcuvpw.c). */
void __cdecl VpLog(const char *fmt, ...);

/* Every function the other half calls is __cdecl by name: the WDM side is
   compiled with /Gz (stdcall by default), the VxD side without it. */

/* WDM side, called by the VxD side. */
void __cdecl VpEventWork(unsigned long where);  /* IRQL and a spin lock, logged */
int __cdecl VpDeviceGone(void);                 /* the device has been removed */

/* VxD side, entered only after the platform check has said VMM. */
unsigned long __cdecl VxVmmVersion(void);
void __cdecl VxDumpCallSite(const char *when);
int __cdecl VxStart(unsigned long mode, const char *name);
void __cdecl VxStop(void);

#endif
