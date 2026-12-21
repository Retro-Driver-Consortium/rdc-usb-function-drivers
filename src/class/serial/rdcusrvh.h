/*
 * rdcusrvh.h - the line between the VCOMM side's int 20h part and the rest
 * of rdcuser.sys (design record 0038, section 10; record 0013, section 7.1;
 * roadmap tasks 9.1 and 9.2).
 *
 * rdcusrvx.c calls VMM and VCOMM with int 20h and is compiled against the
 * Windows 98 DDK's basedef.h, vmm.h and vcomm.h without /Gz; the rest of
 * the image is compiled against wdm.h with /Gz (stdcall by default). The
 * two sets of headers do not mix in one file, so this header names only
 * plain C types, and every function that crosses the line is __cdecl by
 * name (the probe's rule, tests/vcomm-probe/rdcuvp.h).
 *
 * Includes nothing.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUSRVH_H
#define RDCUSRVH_H

/* The C convention, written by name: VCOMM calls the port functions,
   PortOpen and DriverControl with it, and the two halves of the image
   differ in their default. A host compiler with no such keyword has one
   convention only. */
#if defined(_MSC_VER) || defined(__WATCOMC__)
#define RDCUSR_VXCC __cdecl
#else
#define RDCUSR_VXCC
#endif

/* ---- rdcusrvx.c: VMM and VCOMM, called by the rest ------------------ */
/* Each is entered only on VMM, after the front end's platform check has
   said so (record 0013, question 180). */

/* _HeapAllocate with HEAPZEROINIT; 0 when there is none. Not at
   interrupt time. */
unsigned long RDCUSR_VXCC RdcuVxHeapAlloc(unsigned long bytes);
/* _HeapFree; 0 is let be. Not at interrupt time. */
void RDCUSR_VXCC RdcuVxHeapFree(unsigned long block);
/* Get_System_Time, in ms. Any time. */
unsigned long RDCUSR_VXCC RdcuVxSystemTime(void);
/* VMM linear page number. Reports whether the page is present. */
int RDCUSR_VXCC RdcuVxPagePresent(unsigned long page);
/* Schedule_Global_Event: RdcuVpEvent(ref) is called once, outside
   interrupt time; the handle, or 0. Any time. */
unsigned long RDCUSR_VXCC RdcuVxScheduleEvent(unsigned long ref);
/* Cancel_Global_Event on a handle not yet run. Any time. */
void RDCUSR_VXCC RdcuVxCancelEvent(unsigned long handle);
/* Set_Global_Time_Out: RdcuVpTimeout(ref) once after ms; the handle, or
   0. Any time. */
unsigned long RDCUSR_VXCC RdcuVxSetTimeout(unsigned long ms, unsigned long ref);
/* Cancel_Time_Out on a handle not yet run. Any time. */
void RDCUSR_VXCC RdcuVxCancelTimeout(unsigned long handle);
/* VMM registry services, at passive level (VMMREG.H). */
#define RDCUSR_VX_HKLM          0x80000002UL
#define RDCUSR_VX_REG_SZ        1UL
#define RDCUSR_VX_MORE_DATA     234UL
#define RDCUSR_VX_KEY_BYTES     256

#define RDCUSR_VX_DEVICE_ID_BYTES 200
int RDCUSR_VXCC RdcuVxDeviceId(unsigned long devnode, char *id);
void RDCUSR_VXCC RdcuVxClearEntry(void);
int RDCUSR_VXCC RdcuVxPublishEntry(unsigned long bootTag);
int RDCUSR_VXCC RdcuVxRegKeyState(unsigned long parent, const char *path);
unsigned long RDCUSR_VXCC RdcuVxRegOpen(unsigned long parent, const char *path);
void RDCUSR_VXCC RdcuVxRegClose(unsigned long key);
unsigned long RDCUSR_VXCC RdcuVxRegEnumKey(unsigned long key, unsigned long index, char *name);
void RDCUSR_VXCC RdcuVxRegDeleteValue(unsigned long key, const char *name);
unsigned long RDCUSR_VXCC RdcuVxRegString(unsigned long key, const char *name,
                                         char *data, unsigned long *bytes);
unsigned long RDCUSR_VXCC RdcuVxRegEnumValue(unsigned long key, unsigned long index,
                                          char *name, char *data, unsigned long *bytes);

/* _VCOMM_Add_Port(ref, RdcuVpPortOpen, name); VCOMM's answer. The name
   must live as long as the image (VCOMM keeps the pointer). */
unsigned long RDCUSR_VXCC RdcuVxAddPort(unsigned long ref, char *name);
/* VCOMM_Map_Win32DCB_To_Ring0 and VCOMM_Map_Ring0DCB_To_Win32. */
void RDCUSR_VXCC RdcuVxWin32ToRing0(void *win32, void *ring0);
void RDCUSR_VXCC RdcuVxRing0ToWin32(void *ring0, void *win32);
/* The flags, interrupts then off; and back as they were. The VCOMM
   side's lock: VMM runs on one processor. Any time. */
unsigned long RDCUSR_VXCC RdcuVxIrqOff(void);
void RDCUSR_VXCC RdcuVxIrqRestore(unsigned long flags);

/* ---- rdcusrvp.c: called by rdcusrvx.c and by VCOMM ------------------- */

/* The global event and the time-out RdcuVxScheduleEvent and
   RdcuVxSetTimeout ask for, from rdcusrvx.c's thunks. */
void RDCUSR_VXCC RdcuVpEvent(unsigned long ref);
void RDCUSR_VXCC RdcuVpTimeout(unsigned long ref);
/* DriverControl(function, devnode, reference data, then three more),
   given to _VCOMM_Register_Port_Driver. */
void RDCUSR_VXCC RdcuVpDriverControl(unsigned long fn, unsigned long devnode,
                                     unsigned long ref, unsigned long a,
                                     unsigned long b, unsigned long c);
/* PortOpen(name, VM, *error), given to _VCOMM_Add_Port: the port's
   PortData, or 0 with *error an IE_ value. */
void *RDCUSR_VXCC RdcuVpPortOpen(char *name, unsigned long vm, unsigned long *err);

#endif /* RDCUSRVH_H */
