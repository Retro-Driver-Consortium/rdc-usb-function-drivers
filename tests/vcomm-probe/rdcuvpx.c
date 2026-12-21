/*
 * rdcuvpx.c - the VxD side of the VCOMM probe build of rdcuser.sys (design
 * record 0013, section 7.1; docs/testing/serial-vcomm-probe.md). Test code
 * only: nothing of it is shipped, and it holds no device-kind logic.
 *
 * Entered only from rdcuvpw.c, and only after its platform check has said
 * VMM: every VMM and VCOMM service here is called with int 20h and a
 * service number, which VMM patches into a direct call at the first call
 * (98 DDK vmm.h, VxDCall). None is an import of the image.
 *
 * It registers DriverControl with _VCOMM_Register_Port_Driver and, as the
 * mode says, adds one port, COM7, with _VCOMM_Add_Port, from the device's
 * start, again in DriverControl, and again after each close. The port is a
 * loopback with no device behind it: what is written is read back. Every
 * port function logs its first calls of each open; the global-event
 * callback, the only place the core's entries would be called, logs the
 * IRQL and takes a spin lock (rdcuvpw.c, VpEventWork).
 *
 * The entry points, structures and constants are the Windows 98 DDK's
 * (vcomm.h; "Communications Port Drivers"), with usb-wdm-free's
 * usbcomv.c at 8f8ad83 as the working model of the calls (record 0013,
 * section 7.1); nothing of usbcomv.c is copied.
 *
 * Built with MSVC 6.0, without /Gz: VCOMM calls the port functions and
 * DriverControl with the C convention.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include <basedef.h>
#include <vmm.h>
#include <vcomm.h>
#include "rdcuvp.h"

#define RDCUSR_VXCC __cdecl
#include "../../src/class/serial/rdcusrvpg.h"

#define VX_QSIZE     4096
#define VX_LOGS      3          /* lines logged per port function per open */

/* COMM.DRV keeps its 16-bit event structure in the shared arena.
   The shadow must be in that arena, above or at its base and below the
   system area at 0xc0000000. */
#define VX_SHARED_BASE 0x80000000UL
#define VX_KERNEL_BASE 0xc0000000UL

typedef void (__cdecl *VX_NOTIFY)(DWORD hPort, DWORD ref, DWORD event, DWORD sub);

typedef struct VX_PORT {
    PortData  Pd;               /* first: VCOMM takes the port as a PortData */
    _DCB      Dcb;
    DWORD     EvMask;
    DWORD    *pEvents;
    BYTE     *pMsr;
    VX_NOTIFY EvNotify;  DWORD EvRef;
    VX_NOTIFY RxNotify;  DWORD RxRef;  DWORD RxTrigger;
    VX_NOTIFY TxNotify;  DWORD TxRef;  DWORD TxTrigger;
} VX_PORT;

static VX_PORT g_Port;
static BYTE    g_Rx[VX_QSIZE], g_Tx[VX_QSIZE];
static char    g_Name[8];
static DWORD   g_Mode, g_Open, g_Opens, g_Closes, g_Adds, g_Event, g_Stopped;
static DWORD   g_Logged[24];
static DWORD   g_DcCalls, g_Ref, g_RefGiven, g_InRegister, g_DcAdded;

/* ---- VMM and VCOMM services -------------------------------------------- */

/* Get_VMM_Version in a function of its own, so that its call site is the
   function's first byte (VxDumpCallSite). */
static void __declspec(naked) VxVmmVersionSite(void)
{
    VMMCall(Get_VMM_Version)
    _asm movzx eax, ax
    _asm ret
}

unsigned long __cdecl VxVmmVersion(void)
{
    DWORD v;
    _asm call VxVmmVersionSite
    _asm mov v, eax
    return v;
}

void __cdecl VxDumpCallSite(const char *when)
{
    const BYTE *b = (const BYTE *)VxVmmVersionSite;
    VpLog("call site %x %s: %b %b %b %b %b %b", (DWORD)b, when, b[0], b[1], b[2], b[3], b[4], b[5]);
}

static DWORD VxRegisterPortDriver(void *ctl)
{
    DWORD r, keep;
    _asm mov keep, esp
    _asm push ctl
    VxDCall(_VCOMM_Register_Port_Driver)
    _asm mov esp, keep
    _asm mov r, eax
    return r;
}

static DWORD VxAddPort(DWORD ref, void *open, char *name)
{
    DWORD r, keep;
    _asm mov keep, esp
    _asm push name
    _asm push open
    _asm push ref
    VxDCall(_VCOMM_Add_Port)
    _asm mov esp, keep
    _asm mov r, eax
    return r;
}

static void VxMapWin32ToRing0(void *w32, void *r0)
{
    _asm mov eax, w32
    _asm mov edx, r0
    VxDCall(VCOMM_Map_Win32DCB_To_Ring0)
}

static void VxMapRing0ToWin32(void *r0, void *w32)
{
    _asm mov eax, r0
    _asm mov edx, w32
    VxDCall(VCOMM_Map_Ring0DCB_To_Win32)
}

void VxEventThunk(void);

static void VxSchedule(DWORD ref)
{
    DWORD h;
    if (g_Event)
        return;
    _asm mov esi, offset VxEventThunk
    _asm mov edx, ref
    VMMCall(Schedule_Global_Event)
    _asm mov h, esi
    g_Event = h;
}

static void VxCancel(void)
{
    DWORD h = g_Event;
    g_Event = 0;
    if (h) {
        _asm mov esi, h
        VMMCall(Cancel_Global_Event)
    }
}

/* ---- the port --------------------------------------------------------- */

#define VX_LOG(i, text) \
    if (g_Logged[i] < VX_LOGS) { g_Logged[i]++; VpLog(text); }

static DWORD VxIrqOff(void)
{
    DWORD f;
    _asm pushfd
    _asm pop f
    _asm cli
    return f;
}

static void VxIrqRestore(DWORD f)
{
    if (f & 0x200)
        _asm sti
}

static DWORD VxRxPut(const BYTE *b, DWORD n)
{
    PortData *pd = &g_Port.Pd;
    DWORD i, f = VxIrqOff();
    for (i = 0; i < n && pd->QInCount < pd->QInSize; i++) {
        ((BYTE *)pd->QInAddr)[pd->QInPut] = b[i];
        pd->QInPut = (pd->QInPut + 1) % pd->QInSize;
        pd->QInCount++;
    }
    VxIrqRestore(f);
    return i;
}

static BOOL VxOk(void) { g_Port.Pd.dwLastError = 0; return TRUE; }
static BOOL VxFail(long e) { g_Port.Pd.dwLastError = (DWORD)e; return FALSE; }

static BOOL __cdecl PortSetCommState(VX_PORT *p, _DCB *dcb, DWORD mask)
{
    VpLog("PortSetCommState mask %x baud %u bits %u", mask, dcb ? dcb->BaudRate : 0,
          dcb ? dcb->ByteSize : 0);
    if (dcb == NULL)
        return VxFail(IE_INVALIDPARAM);
    p->Dcb = *dcb;
    p->Dcb.DCBLength = sizeof(_DCB);
    return VxOk();
}

static BOOL __cdecl PortGetCommState(VX_PORT *p, _DCB *dcb)
{
    VX_LOG(1, "PortGetCommState")
    if (dcb == NULL)
        return VxFail(IE_INVALIDPARAM);
    *dcb = p->Dcb;
    return VxOk();
}

static BOOL __cdecl PortSetup(VX_PORT *p, BYTE *rx, DWORD cbRx, BYTE *tx, DWORD cbTx)
{
    DWORD f;
    VpLog("PortSetup rx %x/%u tx %x/%u", (DWORD)rx, cbRx, (DWORD)tx, cbTx);
    f = VxIrqOff();
    /* A client buffer is taken only with its size; otherwise the probe's
       own, with its own size, so the address and the capacity always
       belong to one buffer. */
    p->Pd.QInAddr = rx && cbRx ? (DWORD)rx : (DWORD)g_Rx;
    p->Pd.QInSize = rx && cbRx ? cbRx : VX_QSIZE;
    p->Pd.QOutAddr = tx && cbTx ? (DWORD)tx : (DWORD)g_Tx;
    p->Pd.QOutSize = tx && cbTx ? cbTx : VX_QSIZE;
    p->Pd.QInCount = p->Pd.QInGet = p->Pd.QInPut = 0;
    p->Pd.QOutCount = p->Pd.QOutGet = p->Pd.QOutPut = 0;
    VxIrqRestore(f);
    return VxOk();
}

static BOOL __cdecl PortTransmitChar(VX_PORT *p, DWORD ch)
{
    BYTE c = (BYTE)ch;
    (void)p;
    VX_LOG(3, "PortTransmitChar")
    VxRxPut(&c, 1);
    VxSchedule(1);
    return VxOk();
}

static BOOL __cdecl PortClose(VX_PORT *p)
{
    DWORD f = VxIrqOff();

    p->pMsr = &p->Pd.bMSRShadow;
    VxIrqRestore(f);
    g_Closes++;
    VpLog("PortClose: close %u of the port (opens %u)", g_Closes, g_Opens);
    VpEventWork(4);
    VxCancel();
    g_Open = 0;
    if (g_Mode & VP_MODE_READD_ON_CLOSE)
        VxSchedule(2);  /* the add comes after VCOMM has finished the close */
    return TRUE;
}

static BOOL __cdecl PortGetQueueStatus(VX_PORT *p, _COMSTAT *cs)
{
    VX_LOG(5, "PortGetQueueStatus")
    if (cs == NULL)
        return VxFail(IE_INVALIDPARAM);
    cs->BitMask = 0;
    cs->cbInque = p->Pd.QInCount;
    cs->cbOutque = 0;
    return VxOk();
}

static BOOL __cdecl PortClearError(VX_PORT *p, _COMSTAT *cs, DWORD *errs)
{
    VX_LOG(6, "PortClearError")
    if (errs) *errs = 0;
    if (cs) {
        cs->BitMask = 0;
        cs->cbInque = p->Pd.QInCount;
        cs->cbOutque = 0;
    }
    return VxOk();
}

static BOOL __cdecl PortSetModemStatusShadow(VX_PORT *p, BYTE *msr)
{
    DWORD address = (DWORD)msr, f;
    BYTE *target = &p->Pd.bMSRShadow;

    VpLog("PortSetModemStatusShadow at %x", address);
    /* The DDK does not list the page-table service as callable with
       interrupts disabled. COMM.DRV keeps the event structure fixed until
       CloseComm, and the Windows 98 DDK serial sample writes through this
       address at interrupt time without another check. PortClose detaches it. */
    if (address >= VX_SHARED_BASE && address < VX_KERNEL_BASE && VxPagePresent(address >> 12))
        target = msr;

    f = VxIrqOff();
    p->pMsr = target;
    *p->pMsr = p->Pd.bMSRShadow;
    VxIrqRestore(f);
    return VxOk();
}

static BOOL __cdecl PortGetProperties(VX_PORT *p, _COMMPROP *cp)
{
    BYTE *b = (BYTE *)cp;
    DWORD i;
    VX_LOG(8, "PortGetProperties")
    if (cp == NULL)
        return VxFail(IE_INVALIDPARAM);
    for (i = 0; i < sizeof(*cp); i++) b[i] = 0;
    cp->wPacketLength = sizeof(*cp);
    cp->wPacketVersion = 2;
    cp->dwServiceMask = SP_SERIALCOMM;
    cp->dwMaxBaud = BAUD_USER;
    cp->dwProvSubType = PST_RS232;
    cp->dwProvCapabilities = PCF_DTRDSR;
    cp->dwSettableParams = SP_BAUD;
    cp->dwSettableBaud = BAUD_USER;
    cp->wSettableData = DATABITS_8;
    cp->wSettableStopParity = STOPBITS_10 | PARITY_NONE;
    cp->dwCurrentTxQueue = p->Pd.QOutSize;
    cp->dwCurrentRxQueue = p->Pd.QInSize;
    return VxOk();
}

static BOOL __cdecl PortEscapeFunction(VX_PORT *p, DWORD fn, DWORD in, DWORD *out)
{
    (void)p;
    VpLog("PortEscapeFunction %u in %x", fn, in);
    if (fn == GETCOMBASEIRQ || fn == GETCOMBASEIRQ1) {
        if (out) *out = 0;
        return VxOk();
    }
    if (fn >= 1 && fn <= 6)          /* SETXOFF to CLRDTR: nothing behind the port */
        return VxOk();
    if (fn == SETBREAK || fn == CLEARBREAK)
        return VxOk();
    return VxFail(IE_EXTINVALID);
}

static BOOL __cdecl PortPurge(VX_PORT *p, DWORD which)
{
    DWORD f;
    VpLog("PortPurge %u", which);
    if (which != 0) {
        f = VxIrqOff();
        p->Pd.QInCount = p->Pd.QInGet = p->Pd.QInPut = 0;
        VxIrqRestore(f);
    }
    return VxOk();
}

static BOOL __cdecl PortSetEventMask(VX_PORT *p, DWORD mask, DWORD *events)
{
    VX_LOG(11, "PortSetEventMask")
    p->EvMask = mask;
    p->Pd.dwClientEventMask = mask;
    if (events)
        p->pEvents = events;
    return VxOk();
}

static BOOL __cdecl PortGetEventMask(VX_PORT *p, DWORD mask, DWORD *events)
{
    DWORD f = VxIrqOff(), ev = *p->pEvents & mask;
    *p->pEvents &= ~mask;
    VxIrqRestore(f);
    VX_LOG(12, "PortGetEventMask")
    if (events) *events = ev;
    return VxOk();
}

static BOOL __cdecl PortWrite(VX_PORT *p, BYTE *buf, DWORD n, DWORD *written)
{
    DWORD put;
    (void)p;
    if (written) *written = 0;
    if (VpDeviceGone()) {
        VpLog("PortWrite %u: the device is gone", n);
        return VxFail(IE_HARDWARE);
    }
    if (buf == NULL && n)
        return VxFail(IE_INVALIDPARAM);
    put = VxRxPut(buf, n);
    if (g_Logged[13] < VX_LOGS) { g_Logged[13]++; VpLog("PortWrite %u: looped back %u", n, put); }
    if (written) *written = n;
    VxSchedule(1);
    return VxOk();
}

static BOOL __cdecl PortRead(VX_PORT *p, BYTE *buf, DWORD n, DWORD *got)
{
    PortData *pd = &p->Pd;
    DWORD i, f;
    if (got) *got = 0;
    if (buf == NULL && n)
        return VxFail(IE_INVALIDPARAM);
    f = VxIrqOff();
    for (i = 0; i < n && pd->QInCount; i++) {
        buf[i] = ((BYTE *)pd->QInAddr)[pd->QInGet];
        pd->QInGet = (pd->QInGet + 1) % pd->QInSize;
        pd->QInCount--;
    }
    VxIrqRestore(f);
    if (got) *got = i;
    if (g_Logged[14] < VX_LOGS) { g_Logged[14]++; VpLog("PortRead %u: %u", n, i); }
    return VxOk();
}

static BOOL __cdecl PortEnableNotification(VX_PORT *p, VX_NOTIFY fn, DWORD ref)
{
    VX_LOG(15, "PortEnableNotification")
    p->EvNotify = fn;
    p->EvRef = ref;
    p->Pd.lpClientEventNotify = (DWORD)fn;
    p->Pd.dwClientRefData = ref;
    return VxOk();
}

static BOOL __cdecl PortSetReadCallBack(VX_PORT *p, DWORD trigger, VX_NOTIFY fn, DWORD ref)
{
    VX_LOG(16, "PortSetReadCallBack")
    p->RxTrigger = trigger;
    p->RxNotify = fn;
    p->RxRef = ref;
    p->Pd.lpClientReadNotify = (DWORD)fn;
    VxSchedule(1);
    return VxOk();
}

static BOOL __cdecl PortSetWriteCallBack(VX_PORT *p, DWORD trigger, VX_NOTIFY fn, DWORD ref)
{
    VX_LOG(17, "PortSetWriteCallBack")
    p->TxTrigger = trigger;
    p->TxNotify = fn;
    p->TxRef = ref;
    p->Pd.lpClientWriteNotify = (DWORD)fn;
    VxSchedule(1);
    return VxOk();
}

static BOOL __cdecl PortGetModemStatus(VX_PORT *p, DWORD *ms)
{
    VX_LOG(18, "PortGetModemStatus")
    if (ms == NULL)
        return VxFail(IE_INVALIDPARAM);
    *ms = *p->pMsr;
    return VxOk();
}

static BOOL __cdecl PortGetCommConfig(VX_PORT *p, BYTE *buf, DWORD *size)
{
    VpLog("PortGetCommConfig size %u", size ? *size : 0);
    if (buf == NULL || size == NULL || *size < 28) {
        if (size) *size = 28;
        return VxFail(IE_INVALIDPARAM);
    }
    VxMapRing0ToWin32(&p->Dcb, buf);
    *size = 28;
    return VxOk();
}

static BOOL __cdecl PortSetCommConfig(VX_PORT *p, BYTE *buf, DWORD size)
{
    _DCB r0;
    VpLog("PortSetCommConfig size %u", size);
    if (buf == NULL || size < 28)
        return VxFail(IE_INVALIDPARAM);
    r0 = p->Dcb;
    VxMapWin32ToRing0(buf, &r0);
    return PortSetCommState(p, &r0, 0xFFFFFFFF);
}

static BOOL __cdecl PortGetError(VX_PORT *p, DWORD *err)
{
    VX_LOG(21, "PortGetError")
    if (err)
        *err = p->Pd.dwLastError ? 31 : 0;
    return TRUE;
}

static BOOL __cdecl PortDeviceIOCtl(VX_PORT *p)
{
    (void)p;
    VpLog("PortDeviceIOCtl");
    return VxFail(IE_INVALIDSERVICE);
}

static PortFunctions g_Funcs = {
    PortSetCommState, PortGetCommState, PortSetup, PortTransmitChar, PortClose,
    PortGetQueueStatus, PortClearError, PortSetModemStatusShadow, PortGetProperties,
    PortEscapeFunction, PortPurge, PortSetEventMask, PortGetEventMask, PortWrite,
    PortRead, PortEnableNotification, PortSetReadCallBack, PortSetWriteCallBack,
    PortGetModemStatus, PortGetCommConfig, PortSetCommConfig, PortGetError,
    PortDeviceIOCtl
};

static int VxNameEq(const char *a, const char *b)
{
    while (*a && *b) {
        if ((*a | 0x20) != (*b | 0x20)) return 0;
        a++; b++;
    }
    return *a == *b;
}

static VX_PORT * __cdecl PortOpen(char *name, DWORD vm, DWORD *err)
{
    VX_PORT *p = &g_Port;
    DWORD i;

    g_Opens++;
    VpLog("PortOpen %s vm %x: open %u", name ? name : "(by number)", vm, g_Opens);
    VpEventWork(1);
    if (name == NULL || !VxNameEq(name, g_Name)) {
        if (err) *err = (DWORD)IE_BADID;
        return NULL;
    }
    if (VpDeviceGone()) {
        VpLog("PortOpen: the device is gone, refused");
        if (err) *err = (DWORD)IE_HARDWARE;
        return NULL;
    }
    if (g_Open) {
        if (err) *err = (DWORD)IE_OPEN;
        return NULL;
    }
    for (i = 0; i < sizeof(g_Logged) / sizeof(g_Logged[0]); i++)
        g_Logged[i] = 0;
    for (i = 0; i < sizeof(*p); i++)
        ((BYTE *)p)[i] = 0;
    p->Pd.PDLength = sizeof(PortData);
    p->Pd.PDVersion = 0x0100;
    p->Pd.PDfunctions = &g_Funcs;
    p->Pd.PDNumFunctions = sizeof(g_Funcs) / sizeof(void *);
    p->Pd.bMSRShadow = MS_CTS_ON | MS_DSR_ON;
    p->pMsr = &p->Pd.bMSRShadow;
    p->pEvents = &p->Pd.dwDetectedEvents;
    p->RxTrigger = p->TxTrigger = 0xFFFFFFFF;
    p->Pd.QInAddr = (DWORD)g_Rx;  p->Pd.QInSize = VX_QSIZE;
    p->Pd.QOutAddr = (DWORD)g_Tx; p->Pd.QOutSize = VX_QSIZE;
    p->Dcb.DCBLength = sizeof(_DCB);
    p->Dcb.BaudRate = 9600;
    p->Dcb.ByteSize = 8;
    p->Dcb.XonChar = 0x11;
    p->Dcb.XoffChar = 0x13;
    g_Open = 1;
    return p;
}

/* ---- the global event (unknown 5) -------------------------------------- */

static void __cdecl VxEvent(DWORD ref)
{
    VX_PORT *p = &g_Port;
    DWORD hit;
    char *name = g_Name;

    g_Event = 0;
    VpEventWork(ref == 2 ? 3 : 2);
    if (ref == 2) {
        if (!g_Stopped) {
            g_Adds++;
            VpLog("after the close: _VCOMM_Add_Port %s again, reference data %x: %x", name, g_Ref,
                  VxAddPort(g_Ref, (void *)PortOpen, name));
        }
        return;
    }
    if (!g_Open)
        return;
    hit = p->Pd.QInCount ? (EV_RXCHAR & p->EvMask) : 0;
    if (hit) {
        *p->pEvents |= hit;
        if (p->EvNotify)
            p->EvNotify((DWORD)p, p->EvRef, CN_EVENT, hit);
    }
    if (p->RxNotify && p->RxTrigger != 0xFFFFFFFF && p->Pd.QInCount && p->Pd.QInCount >= p->RxTrigger)
        p->RxNotify((DWORD)p, p->RxRef, CN_RECEIVE, 0);
    if (p->TxNotify && p->TxTrigger != 0xFFFFFFFF && p->TxTrigger > 0)
        p->TxNotify((DWORD)p, p->TxRef, CN_TRANSMIT, 0);
}

/* EDX: the reference data (98 DDK, "Event Callbacks"). */
void __declspec(naked) VxEventThunk(void)
{
    _asm push edx
    _asm call VxEvent
    _asm add esp, 4
    _asm cld
    _asm ret
}

/* ---- registration (unknown 1) ------------------------------------------ */

/* DriverControl(function, devnode, reference data, then three more): the
   98 DDK gives two orders for the last three (usbcomv.c read the vcomm.h
   comment's on 98 SE: base, IRQ, name). All six are logged. A call with
   devnode 0 is the one made for a driver not loaded for a devnode
   (usbcomv.c: it carries no port; the first reading here: it comes from
   inside _VCOMM_Register_Port_Driver), and its last three are not read:
   only its reference data is kept, for the add from the start. With a
   devnode, the name is whichever of the fourth and sixth is a pointer. */
static void __cdecl DriverControl(DWORD fn, DWORD devnode, DWORD ref, DWORD a, DWORD b, DWORD c)
{
    char *name;
    g_DcCalls++;
    VpLog("DriverControl %u: fn %u devnode %x ref %x, %s _VCOMM_Register_Port_Driver",
          g_DcCalls, fn, devnode, ref, g_InRegister ? "inside" : "outside");
    if (fn != DC_Initialize)
        return;
    if (devnode == 0) {
        g_Ref = ref;
        g_RefGiven = 1;
        VpLog("DriverControl: devnode 0, reference data %x kept, no port", ref);
        return;
    }
    VpLog("DriverControl: args %x %x %x", a, b, c);
    name = (char *)(a >= 0x10000 ? a : c);
    if ((DWORD)name < 0x10000) {
        VpLog("DriverControl: no name");
        return;
    }
    VpLog("DriverControl: name %s", name);
    if (VxNameEq(name, g_Name)) {
        g_Ref = ref;
        g_Adds++;
        g_DcAdded = 1;
        VpLog("DriverControl: _VCOMM_Add_Port %s: %x", g_Name, VxAddPort(ref, (void *)PortOpen, g_Name));
    }
}

int __cdecl VxStart(unsigned long mode, const char *name)
{
    DWORD i, r = 1;

    g_Mode = mode;
    for (i = 0; i < sizeof(g_Name) - 1 && name[i]; i++)
        g_Name[i] = name[i];
    g_Name[i] = 0;
    VpLog("VCOMM side: mode %x, port %s, VMM %x", mode, g_Name, VxVmmVersion());
    VpEventWork(0);
    if (!(mode & VP_MODE_NO_REGISTER)) {
        g_InRegister = 1;
        r = VxRegisterPortDriver((void *)DriverControl);
        g_InRegister = 0;
        VpLog("_VCOMM_Register_Port_Driver: %x", r);
    }
    /* The reference data is VCOMM's own: an add with a value VCOMM did not
       give faulted VCOMM on 98 SE (the first reading), so an add from the
       start is made only after a registration that answered nonzero and a
       devnode-0 DriverControl call that gave reference data (question 181). */
    if (r == 0 || !g_RefGiven) {
        VpLog("_VCOMM_Add_Port: not made (registration %x, reference data given %u)", r, g_RefGiven);
        return 0;
    }
    if ((mode & VP_MODE_ADD_AT_START) && g_DcAdded) {
        VpLog("_VCOMM_Add_Port from the start: not made, DriverControl added %s", g_Name);
    } else if (mode & VP_MODE_ADD_AT_START) {
        g_Adds++;
        VpLog("_VCOMM_Add_Port %s from the start, reference data %x: %x", g_Name, g_Ref,
              VxAddPort(g_Ref, (void *)PortOpen, g_Name));
    }
    return (int)r;
}

/* The device is gone: no add after it. VCOMM has no service that takes a
   port or a port driver away (vcomm.h), so the port stays known to it and
   PortOpen refuses it (rdcuvpw.c, VpDeviceGone). */
void __cdecl VxStop(void)
{
    g_Stopped = 1;
    VpLog("VCOMM side: stopped; opens %u, closes %u, adds %u, DriverControl calls %u",
          g_Opens, g_Closes, g_Adds, g_DcCalls);
}
