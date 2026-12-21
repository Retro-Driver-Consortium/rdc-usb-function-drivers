/*
 * rdcusrvx.c - the VCOMM side's int 20h part (design record 0038, section
 * 10; record 0013, section 7.1; roadmap tasks 9.1 and 9.2): the calls of
 * VMM and VCOMM services the rest of the side makes through rdcusrvh.h,
 * the thunks VMM's global events and time-outs enter, and the
 * compile-time checks that hold the side's copies of vcomm.h's values and
 * layouts (rdcusrvp.h) equal to the kit's.
 *
 * Entered only on VMM, after the front end's platform check has said so
 * (record 0013, question 180): every service here is called with int 20h
 * and a service number, which VMM patches into a direct call at the first
 * call (98 DDK vmm.h, VxDCall), so none is an import of the image; on 95
 * the image's loader, rdc-winwdm's WINWDM.386, leaves the sites where VMM
 * can patch them (record 0038, section 6).
 *
 * From usb-wdm-free's src/serial/usbcom/usbcomv.c (commit 8f8ad83),
 * placed by the correspondence map
 * scripts/arrival-serial/serial-engine-map.json: its VMM and VCOMM
 * wrappers (UvHeapAlloc to UvMapRing0ToWin32, 114-215), its thunks
 * (569-585) and its interrupt lock (271-272), in the probe's form
 * (tests/vcomm-probe/rdcuvpx.c). Every wrapper saves and restores ESP, so
 * the C convention (caller pops) is safe whatever the service pops.
 *
 * Compiled with MSVC 6.0 against the Windows 98 DDK's basedef.h, vmm.h
 * and vcomm.h, without /Gz: VMM and VCOMM call what this part gives them
 * with the C convention, and every function that crosses rdcusrvh.h is
 * __cdecl by name. Not built into the amd64 image.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 Yeo Kheng Meng
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

/* The side's header first: vcomm.h sets #pragma pack(1) and leaves it. */
#include "rdcusrvp.h"
#ifdef RDCUSR_VX_HOST
#include "rdcusrvx-host.h"
#else
#include <basedef.h>
#include <vmm.h>
#include <vmmreg.h>
#include <vcomm.h>

/* ------------------------------------------------------------------ */
/* rdcusrvp.h's facts held equal to vcomm.h's                         */
/* ------------------------------------------------------------------ */

#define VX_SAME3(c, l) typedef char VxSame##l[(c) ? 1 : -1]
#define VX_SAME2(c, l) VX_SAME3(c, l)
#define VX_SAME(a, b) VX_SAME2((a) == (b), __LINE__)
#define VX_OFF(t, m) ((unsigned long)&(((t *)0)->m))
#define VX_FIELD(t, u, m) VX_SAME(VX_OFF(t, m), VX_OFF(u, m))

VX_SAME(sizeof(PortData), sizeof(RDCUSR_VX_PD));
VX_FIELD(PortData, RDCUSR_VX_PD, PDLength);
VX_FIELD(PortData, RDCUSR_VX_PD, PDVersion);
VX_FIELD(PortData, RDCUSR_VX_PD, PDfunctions);
VX_FIELD(PortData, RDCUSR_VX_PD, PDNumFunctions);
VX_FIELD(PortData, RDCUSR_VX_PD, dwLastError);
VX_FIELD(PortData, RDCUSR_VX_PD, dwClientEventMask);
VX_FIELD(PortData, RDCUSR_VX_PD, lpClientEventNotify);
VX_FIELD(PortData, RDCUSR_VX_PD, lpClientReadNotify);
VX_FIELD(PortData, RDCUSR_VX_PD, lpClientWriteNotify);
VX_FIELD(PortData, RDCUSR_VX_PD, dwClientRefData);
VX_FIELD(PortData, RDCUSR_VX_PD, dwDetectedEvents);
VX_FIELD(PortData, RDCUSR_VX_PD, dwCommError);
VX_FIELD(PortData, RDCUSR_VX_PD, bMSRShadow);
VX_FIELD(PortData, RDCUSR_VX_PD, wFlags);
VX_FIELD(PortData, RDCUSR_VX_PD, LossByte);
VX_FIELD(PortData, RDCUSR_VX_PD, QInAddr);
VX_FIELD(PortData, RDCUSR_VX_PD, QInSize);
VX_FIELD(PortData, RDCUSR_VX_PD, QOutAddr);
VX_FIELD(PortData, RDCUSR_VX_PD, QOutSize);
VX_FIELD(PortData, RDCUSR_VX_PD, QInCount);
VX_FIELD(PortData, RDCUSR_VX_PD, QInGet);
VX_FIELD(PortData, RDCUSR_VX_PD, QInPut);
VX_FIELD(PortData, RDCUSR_VX_PD, QOutCount);
VX_FIELD(PortData, RDCUSR_VX_PD, QOutGet);
VX_FIELD(PortData, RDCUSR_VX_PD, QOutPut);
VX_FIELD(PortData, RDCUSR_VX_PD, cmto);
VX_FIELD(PortData, RDCUSR_VX_PD, dwLastReceiveTime);
VX_SAME(sizeof(COMMTIMEOUTS), sizeof(RDCUSR_VX_TIMEOUTS));
VX_SAME(sizeof(_DCB), sizeof(AC_DCB));
VX_FIELD(_DCB, AC_DCB, BaudRate);
VX_FIELD(_DCB, AC_DCB, BitMask);
VX_FIELD(_DCB, AC_DCB, XonLim);
VX_FIELD(_DCB, AC_DCB, XoffLim);
VX_FIELD(_DCB, AC_DCB, ByteSize);
VX_FIELD(_DCB, AC_DCB, Parity);
VX_FIELD(_DCB, AC_DCB, StopBits);
VX_FIELD(_DCB, AC_DCB, XonChar);
VX_FIELD(_DCB, AC_DCB, XoffChar);
VX_FIELD(_DCB, AC_DCB, EvtChar1);
VX_FIELD(_DCB, AC_DCB, TxDelay);
VX_SAME(sizeof(_COMSTAT), sizeof(RDCUSR_VX_COMSTAT));
VX_FIELD(_COMSTAT, RDCUSR_VX_COMSTAT, cbInque);
VX_FIELD(_COMSTAT, RDCUSR_VX_COMSTAT, cbOutque);
VX_SAME(sizeof(_COMMPROP), sizeof(RDCUSR_VX_COMMPROP));
VX_FIELD(_COMMPROP, RDCUSR_VX_COMMPROP, dwMaxBaud);
VX_FIELD(_COMMPROP, RDCUSR_VX_COMMPROP, dwSettableBaud);
VX_FIELD(_COMMPROP, RDCUSR_VX_COMMPROP, wSettableData);
VX_FIELD(_COMMPROP, RDCUSR_VX_COMMPROP, wSettableStopParity);
VX_FIELD(_COMMPROP, RDCUSR_VX_COMMPROP, dwCurrentTxQueue);
VX_FIELD(_COMMPROP, RDCUSR_VX_COMMPROP, dwCurrentRxQueue);
VX_SAME(sizeof(PortFunctions), sizeof(RDCUSR_VX_FUNCS));
VX_SAME(VX_OFF(PortFunctions, pPortClose), VX_OFF(RDCUSR_VX_FUNCS, Close));
VX_SAME(VX_OFF(PortFunctions, pPortWrite), VX_OFF(RDCUSR_VX_FUNCS, Write));
VX_SAME(VX_OFF(PortFunctions, pPortRead), VX_OFF(RDCUSR_VX_FUNCS, Read));
VX_SAME(VX_OFF(PortFunctions, pPortGetModemStatus), VX_OFF(RDCUSR_VX_FUNCS, GetModemStatus));
VX_SAME(VX_OFF(PortFunctions, pPortDeviceIOCtl), VX_OFF(RDCUSR_VX_FUNCS, DeviceIOCtl));

VX_SAME(IE_BADID, RDCUSR_VX_IE_BADID);
VX_SAME(IE_OPEN, RDCUSR_VX_IE_OPEN);
VX_SAME(IE_MEMORY, RDCUSR_VX_IE_MEMORY);
VX_SAME(IE_DEFAULT, RDCUSR_VX_IE_DEFAULT);
VX_SAME(IE_INVALIDSERVICE, RDCUSR_VX_IE_INVALIDSERVICE);
VX_SAME(IE_HARDWARE, RDCUSR_VX_IE_HARDWARE);
VX_SAME(IE_BYTESIZE, RDCUSR_VX_IE_BYTESIZE);
VX_SAME(IE_BAUDRATE, RDCUSR_VX_IE_BAUDRATE);
VX_SAME(IE_EXTINVALID, RDCUSR_VX_IE_EXTINVALID);
VX_SAME(IE_INVALIDPARAM, RDCUSR_VX_IE_INVALIDPARAM);
VX_SAME(IE_TRANSMITCHARFAILED, RDCUSR_VX_IE_TRANSMITCHARFAILED);
/* the core's settings errors are VCOMM's, returned as they are */
VX_SAME(IE_DEFAULT, AC_IE_DEFAULT);
VX_SAME(IE_HARDWARE, AC_IE_HARDWARE);
VX_SAME(IE_BYTESIZE, AC_IE_BYTESIZE);
VX_SAME(IE_BAUDRATE, AC_IE_BAUDRATE);
VX_SAME(IE_EXTINVALID, AC_IE_EXTINVALID);
VX_SAME(IE_INVALIDPARAM, AC_IE_INVALIDPARAM);
VX_SAME(IE_TRANSMITCHARFAILED, AC_IE_TRANSMITCHARFAILED);
VX_SAME(CN_RECEIVE, RDCUSR_VX_CN_RECEIVE);
VX_SAME(CN_TRANSMIT, RDCUSR_VX_CN_TRANSMIT);
VX_SAME(CN_EVENT, RDCUSR_VX_CN_EVENT);
VX_SAME(DC_Initialize, RDCUSR_VX_DC_INITIALIZE);
VX_SAME(SETXOFF, RDCUSR_VX_SETXOFF);
VX_SAME(SETXON, RDCUSR_VX_SETXON);
VX_SAME(SETRTS, RDCUSR_VX_SETRTS);
VX_SAME(CLRRTS, RDCUSR_VX_CLRRTS);
VX_SAME(SETDTR, RDCUSR_VX_SETDTR);
VX_SAME(CLRDTR, RDCUSR_VX_CLRDTR);
VX_SAME(GETCOMBASEIRQ, RDCUSR_VX_GETCOMBASEIRQ);
VX_SAME(GETCOMBASEIRQ1, RDCUSR_VX_GETCOMBASEIRQ1);
VX_SAME(SETBREAK, RDCUSR_VX_SETBREAK);
VX_SAME(CLEARBREAK, RDCUSR_VX_CLEARBREAK);
VX_SAME(CLRTIMERLOGIC, RDCUSR_VX_CLRTIMERLOGIC);
VX_SAME(SETUPDATETIMEADDR, RDCUSR_VX_SETUPDATETIMEADDR);
VX_SAME(IGNOREERRORONREADS, RDCUSR_VX_IGNOREERRORONREADS);
VX_SAME(ENABLETIMERLOGIC, RDCUSR_VX_ENABLETIMERLOGIC);
VX_SAME(PEEKCHAR, RDCUSR_VX_PEEKCHAR);
VX_SAME(SP_SERIALCOMM, RDCUSR_VX_SP_SERIALCOMM);
VX_SAME(PST_RS232, RDCUSR_VX_PST_RS232);
VX_SAME(PCF_DTRDSR, RDCUSR_VX_PCF_DTRDSR);
VX_SAME(PCF_RTSCTS, RDCUSR_VX_PCF_RTSCTS);
VX_SAME(PCF_RLSD, RDCUSR_VX_PCF_RLSD);
VX_SAME(PCF_PARITY_CHECK, RDCUSR_VX_PCF_PARITY_CHECK);
VX_SAME(PCF_XONXOFF, RDCUSR_VX_PCF_XONXOFF);
VX_SAME(PCF_SETXCHAR, RDCUSR_VX_PCF_SETXCHAR);
VX_SAME(PCF_TOTALTIMEOUTS, RDCUSR_VX_PCF_TOTALTIMEOUTS);
VX_SAME(PCF_INTTIMEOUTS, RDCUSR_VX_PCF_INTTIMEOUTS);
VX_SAME(PCF_SPECIALCHARS, RDCUSR_VX_PCF_SPECIALCHARS);
VX_SAME(SP_PARITY, RDCUSR_VX_SP_PARITY);
VX_SAME(SP_BAUD, RDCUSR_VX_SP_BAUD);
VX_SAME(SP_DATABITS, RDCUSR_VX_SP_DATABITS);
VX_SAME(SP_STOPBITS, RDCUSR_VX_SP_STOPBITS);
VX_SAME(SP_HANDSHAKING, RDCUSR_VX_SP_HANDSHAKING);
VX_SAME(SP_PARITY_CHECK, RDCUSR_VX_SP_PARITY_CHECK);
VX_SAME(SP_RLSD, RDCUSR_VX_SP_RLSD);
VX_SAME(BAUD_USER, RDCUSR_VX_BAUD_USER);
VX_SAME(DATABITS_5, RDCUSR_VX_DATABITS_5);
VX_SAME(DATABITS_6, RDCUSR_VX_DATABITS_6);
VX_SAME(DATABITS_7, RDCUSR_VX_DATABITS_7);
VX_SAME(DATABITS_8, RDCUSR_VX_DATABITS_8);
VX_SAME(DATABITS_16, RDCUSR_VX_DATABITS_16);
VX_SAME(STOPBITS_10, RDCUSR_VX_STOPBITS_10);
VX_SAME(STOPBITS_15, RDCUSR_VX_STOPBITS_15);
VX_SAME(STOPBITS_20, RDCUSR_VX_STOPBITS_20);
VX_SAME(PARITY_NONE, RDCUSR_VX_PARITY_NONE);
VX_SAME(PARITY_ODD, RDCUSR_VX_PARITY_ODD);
VX_SAME(PARITY_EVEN, RDCUSR_VX_PARITY_EVEN);
VX_SAME(PARITY_MARK, RDCUSR_VX_PARITY_MARK);
VX_SAME(PARITY_SPACE, RDCUSR_VX_PARITY_SPACE);
/* the core's DCB bits, masks, events, errors and holds are VCOMM's */
VX_SAME(fBinary, AC_fBinary);
VX_SAME(fRTSDisable, AC_fRTSDisable);
VX_SAME(fOutXCTSFlow, AC_fOutXCTSFlow);
VX_SAME(fDTRDisable, AC_fDTRDisable);
VX_SAME(fOutX, AC_fOutX);
VX_SAME(fInX, AC_fInX);
VX_SAME(fNullStrip, AC_fNullStrip);
VX_SAME(fRTSFlow, AC_fRTSFlow);
VX_SAME(fDtrEnable, AC_fDtrEnable);
VX_SAME(fRTSEnable, AC_fRTSEnable);
VX_SAME(fBaudRate, AC_mBaudRate);
VX_SAME(fBitMask, AC_mBitMask);
VX_SAME(EV_RXCHAR, AC_EV_RXCHAR);
VX_SAME(EV_RXFLAG, AC_EV_RXFLAG);
VX_SAME(EV_TXEMPTY, AC_EV_TXEMPTY);
VX_SAME(EV_CTS, AC_EV_CTS);
VX_SAME(EV_DSR, AC_EV_DSR);
VX_SAME(EV_RLSD, AC_EV_RLSD);
VX_SAME(EV_BREAK, AC_EV_BREAK);
VX_SAME(EV_ERR, AC_EV_ERR);
VX_SAME(EV_RING, AC_EV_RING);
VX_SAME(CE_RXOVER, AC_CE_RXOVER);
VX_SAME(CE_OVERRUN, AC_CE_OVERRUN);
VX_SAME(CE_RXPARITY, AC_CE_RXPARITY);
VX_SAME(CE_FRAME, AC_CE_FRAME);
VX_SAME(CE_BREAK, AC_CE_BREAK);
VX_SAME(CE_TXFULL, RDCUSR_VX_CE_TXFULL);
VX_SAME(MS_CTS_ON, AC_MS_CTS_ON);
VX_SAME(MS_DSR_ON, AC_MS_DSR_ON);
VX_SAME(MS_RING_ON, AC_MS_RING_ON);
VX_SAME(MS_RLSD_ON, AC_MS_RLSD_ON);
VX_SAME(fCtsHold, AC_fCtsHold);
VX_SAME(fXoffHold, AC_fXoffHold);
VX_SAME(fXoffSent, AC_fXoffSent);
VX_SAME(fEof, AC_fEof);
VX_SAME(fTximmed, AC_fTximmed);

/* ------------------------------------------------------------------ */
/* VMM and VCOMM services (usbcomv.c 114-215)                         */
/* ------------------------------------------------------------------ */

unsigned long RDCUSR_VXCC RdcuVxHeapAlloc(unsigned long bytes)
{
    DWORD r, keep;
    _asm mov keep, esp
    _asm push HEAPZEROINIT
    _asm push bytes
    VMMCall(_HeapAllocate)
    _asm mov esp, keep
    _asm mov r, eax
    return r;
}

void RDCUSR_VXCC RdcuVxHeapFree(unsigned long block)
{
    DWORD keep;
    if (block == 0) {
        return;
    }
    _asm mov keep, esp
    _asm push 0
    _asm push block
    VMMCall(_HeapFree)
    _asm mov esp, keep
}

#include "rdcusrvpg.h"

int RDCUSR_VXCC RdcuVxPagePresent(unsigned long page)
{
    return VxPagePresent(page);
}

unsigned long RDCUSR_VXCC RdcuVxSystemTime(void)
{
    DWORD r;
    VMMCall(Get_System_Time)
    _asm mov r, eax
    return r;
}

void VxEventThunk(void);
void VxTimeoutThunk(void);

unsigned long RDCUSR_VXCC RdcuVxScheduleEvent(unsigned long ref)
{
    DWORD h;
    _asm mov esi, offset VxEventThunk
    _asm mov edx, ref
    VMMCall(Schedule_Global_Event)
    _asm mov h, esi
    return h;
}

void RDCUSR_VXCC RdcuVxCancelEvent(unsigned long handle)
{
    _asm mov esi, handle
    VMMCall(Cancel_Global_Event)
}

unsigned long RDCUSR_VXCC RdcuVxSetTimeout(unsigned long ms, unsigned long ref)
{
    DWORD h;
    _asm mov eax, ms
    _asm mov edx, ref
    _asm mov esi, offset VxTimeoutThunk
    VMMCall(Set_Global_Time_Out)
    _asm mov h, esi
    return h;
}

void RDCUSR_VXCC RdcuVxCancelTimeout(unsigned long handle)
{
    _asm mov esi, handle
    VMMCall(Cancel_Time_Out)
}

int RDCUSR_VXCC RdcuVxRegKeyState(unsigned long parent, const char *path)
{
    VMMHKEY key;
    DWORD result = VMM_RegOpenKey(parent, (PCHAR)path, &key);

    if (result == ERROR_SUCCESS) {
        (void)VMM_RegCloseKey(key);
        return 1;
    }
    return result == ERROR_FILE_NOT_FOUND ? 0 : -1;
}

unsigned long RDCUSR_VXCC RdcuVxRegOpen(unsigned long parent, const char *path)
{
    VMMHKEY key;

    if (VMM_RegOpenKey(parent, (PCHAR)path, &key) != ERROR_SUCCESS)
        return 0;
    return key;
}

void RDCUSR_VXCC RdcuVxRegClose(unsigned long key)
{
    (void)VMM_RegCloseKey(key);
}

unsigned long RDCUSR_VXCC RdcuVxRegEnumKey(unsigned long key, unsigned long index, char *name)
{
    return VMM_RegEnumKey(key, index, name, RDCUSR_VX_KEY_BYTES);
}

void RDCUSR_VXCC RdcuVxRegDeleteValue(unsigned long key, const char *name)
{
    (void)VMM_RegDeleteValue(key, (PCHAR)name);
}

unsigned long RDCUSR_VXCC RdcuVxRegString(unsigned long key, const char *name,
                                         char *data, unsigned long *bytes)
{
    DWORD kind, result;

    result = VMM_RegQueryValueEx(key, (PCHAR)name, 0, &kind, (PBYTE)data, bytes);
    if (result == ERROR_SUCCESS && kind != REG_SZ)
        *bytes = 0;
    return result;
}

unsigned long RDCUSR_VXCC RdcuVxRegEnumValue(unsigned long key, unsigned long index,
                                          char *name, char *data, unsigned long *bytes)
{
    DWORD kind, nameBytes = RDCUSR_VX_KEY_BYTES;
    DWORD result = VMM_RegEnumValue(key, index, name, &nameBytes, 0, &kind, (PBYTE)data, bytes);

    if (result == ERROR_SUCCESS && kind != REG_SZ)
        *bytes = 0;
    return result;
}

/* Keep the identity visible in the link map for the resident section check. */
struct {
    AC_U32 Magic;
    void (RDCUSR_VXCC *Control)(unsigned long, unsigned long, unsigned long,
                               unsigned long, unsigned long, unsigned long);
    AC_U32 BootTag;
} VxIdentity = { RDCUSR_VX_ENTRY_MAGIC, RdcuVpDriverControl, 0 };
typedef char VxIdentitySize[sizeof(VxIdentity) == 12 ? 1 : -1];

#define VX_CONTROL_ADDRESS ((AC_U32)RdcuVpDriverControl)
#define VX_IDENTITY_ADDRESS ((AC_U32)&VxIdentity)
#define VX_SET_BOOT_TAG(tag) (VxIdentity.BootTag = (tag))
#define VX_ENTRY_PAGE VxPagePresent
#endif

static DWORD VxDeleteEntry(VMMHKEY key)
{
    DWORD entry = VMM_RegDeleteValue(key, RDCUSR_VX_ENTRY_VALUE);
    DWORD tag = VMM_RegDeleteValue(key, RDCUSR_VX_BOOT_VALUE);

    if (entry != ERROR_SUCCESS && entry != ERROR_FILE_NOT_FOUND)
        return entry;
    return tag == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : tag;
}

void RDCUSR_VXCC RdcuVxClearEntry(void)
{
    VMMHKEY key;
    DWORD result = VMM_RegOpenKey(HKEY_LOCAL_MACHINE, RDCUSR_VX_ENTRY_KEY, &key);

    if (result == ERROR_FILE_NOT_FOUND)
        return;
    if (result == ERROR_SUCCESS) {
        result = VxDeleteEntry(key);
        (void)VMM_RegCloseKey(key);
    }
    if (result != ERROR_SUCCESS)
        RdcuVwLogRegistry("ClearEntry", result);
}

int RDCUSR_VXCC RdcuVxPublishEntry(unsigned long bootTag)
{
    VMMHKEY key;
    RDCUSR_VX_ENTRY entry;
    RDCUSR_VX_WHY why;
    DWORD result, cleanup;
    int published = 0;

    result = VMM_RegCreateKey(HKEY_LOCAL_MACHINE, RDCUSR_VX_ENTRY_KEY, &key);
    if (result != ERROR_SUCCESS) {
        RdcuVwLogRegistry("RegCreateKey", result);
        RdcuVxClearEntry();
    } else {
        /* Invalidate the old callback before changing either tag. */
        result = VxDeleteEntry(key);
        if (result != ERROR_SUCCESS) {
            RdcuVwLogRegistry("ClearEntry", result);
        } else {
            VX_SET_BOOT_TAG(bootTag);
            if (RdcuVpFormatEntry(&entry, VX_CONTROL_ADDRESS, VX_IDENTITY_ADDRESS,
                                  bootTag, VX_ENTRY_PAGE, &why)) {
                result = VMM_RegSetValueEx(key, RDCUSR_VX_BOOT_VALUE, 0, REG_DWORD,
                                          (PBYTE)&entry.BootTag, sizeof(entry.BootTag));
                if (result == ERROR_SUCCESS)
                    result = VMM_RegSetValueEx(key, RDCUSR_VX_ENTRY_VALUE, 0, REG_BINARY,
                                              (PBYTE)&entry, sizeof(entry));
                published = result == ERROR_SUCCESS;
                if (!published)
                    RdcuVwLogRegistry("RegSetValueEx", result);
            } else {
                RdcuVwLogRefusal("FormatEntry", &why);
            }
        }
        if (!published) {
            cleanup = VxDeleteEntry(key);
            if (cleanup != ERROR_SUCCESS)
                RdcuVwLogRegistry("ClearEntry", cleanup);
        }
        (void)VMM_RegCloseKey(key);
    }
    return published;
}

#ifndef RDCUSR_VX_HOST
/* CONFIGMG.H: Get_Device_ID is service 7. */
#define ___CONFIGMG_Get_Device_ID ((CONFIGMG_DEVICE_ID << 16) | 7)

int RDCUSR_VXCC RdcuVxDeviceId(unsigned long devnode, char *id)
{
    DWORD r, keep, capacity = RDCUSR_VX_DEVICE_ID_BYTES;

    _asm mov keep, esp
    _asm push 0
    _asm push capacity
    _asm push id
    _asm push devnode
    VxDCall(_CONFIGMG_Get_Device_ID)
    _asm mov esp, keep
    _asm mov r, eax
    id[capacity - 1] = 0;
    return r == 0;
}

unsigned long RDCUSR_VXCC RdcuVxAddPort(unsigned long ref, char *name)
{
    DWORD r, keep;
    _asm mov keep, esp
    _asm push name
    _asm push offset RdcuVpPortOpen
    _asm push ref
    VxDCall(_VCOMM_Add_Port)
    _asm mov esp, keep
    _asm mov r, eax
    return r;
}

void RDCUSR_VXCC RdcuVxWin32ToRing0(void *win32, void *ring0)
{
    _asm mov eax, win32
    _asm mov edx, ring0
    VxDCall(VCOMM_Map_Win32DCB_To_Ring0)
}

void RDCUSR_VXCC RdcuVxRing0ToWin32(void *ring0, void *win32)
{
    _asm mov eax, ring0
    _asm mov edx, win32
    VxDCall(VCOMM_Map_Ring0DCB_To_Win32)
}

/* Interrupts off and back (usbcomv.c 271-272): the side's lock. */
unsigned long RDCUSR_VXCC RdcuVxIrqOff(void)
{
    DWORD f;
    _asm pushfd
    _asm pop f
    _asm cli
    return f;
}

void RDCUSR_VXCC RdcuVxIrqRestore(unsigned long flags)
{
    if (flags & 0x200) {
        _asm sti
    }
}

/* ------------------------------------------------------------------ */
/* The thunks (usbcomv.c 568-585)                                     */
/* ------------------------------------------------------------------ */

/* EDX = the reference data (98 DDK, "Event Callbacks"); a callback may use
   EAX to EDI and leaves the direction flag clear. */
void __declspec(naked) VxEventThunk(void)
{
    _asm push edx
    _asm call RdcuVpEvent
    _asm add esp, 4
    _asm cld
    _asm ret
}

void __declspec(naked) VxTimeoutThunk(void)
{
    _asm push edx
    _asm call RdcuVpTimeout
    _asm add esp, 4
    _asm cld
    _asm ret
}
#endif
