/*
 * rdcumsio.c - rdcumsio.pdr, the port driver file of the storage upper
 * side on Windows 98 and ME (design record 0034, section 2.12; roadmap
 * question 885, the maintainers' choice: "Own small .PDR bridge"). The I/O
 * Supervisor loads it, as it loads any port driver, for the child devnode
 * the side in the WDM image makes for each unit (DevLoader *IOS, PortDriver
 * RDCUMSIO.PDR; rdcumsio.inf); it registers with the I/O Supervisor once,
 * asks the image for the side's table through the image's named device
 * (question 886), or under WINWDM.386, which gives no NTKERN service, in
 * the hardware key of the devnode's parent (section 2.16, question 1122),
 * and passes every event it is sent to the side. It holds
 * no logic of the side's: which devnode is which unit, the DDB, the DCB,
 * the calldown and the requests are the image's (rdcumsis.c, rdcumsiv.c).
 *
 * A VxD of its own, never the WDM image: one DDB, RDCUMSIO, its reference
 * data the DRP, as the Windows 98 DDK's sample port driver declares it
 * (src\block\port\PORT.ASM, DECLARE_VIRTUAL_DEVICE with the DRP); the
 * registration at Sys_Dynamic_Device_Init (1Bh), made once, since the I/O
 * Supervisor sends that message again for every devnode it loads the file
 * for, as WINUSB 1.4-pre's port driver records (src/pdr/winpdr.c, SHA-256
 * 78d4b2d384b188cc40a2170afa253e5a8b8d8859cffa8a478867f2085145eb8d,
 * pdr_control; its entries in src/pdr/pdrent.asm, SHA-256
 * 7900c7e9eec9e1ef290bd24edcdf23b6f596bfd48822b05e927f92ced68a331a);
 * nothing of their code is taken.
 *
 * The services, by value, from the Windows 98 DDK's headers, nothing of
 * the kit included: IOS_Register 00100007h (IOS.H), the DRP's address on
 * the stack, the caller taking it off; Get_DDB 00010146h (VMM.H), EAX the
 * device id and EDI 0, or EAX 0 and EDI the name, ECX the DDB or 0; _NtKernCreateFile 004B0001h,
 * _NtKernClose 004B0002h and _NtKernDeviceIoControl 004B0005h (NTKERN.H,
 * NTKERN's device id 4Bh), services of the stdcall form, which take their
 * arguments off themselves; _CONFIGMG_Get_Parent 00330003h and
 * _CONFIGMG_Read_Registry_Value 0033003Eh (CONFIGMG.H) and _CopyPageTable
 * 00010061h (VMM.H), of the C form, the caller taking the arguments off. The DDB is VMM.H's VxD_Desc_Block for a 4.00
 * device, the DRP DRP.H's, the ILB ILB.H's, the AEP header and AEP_bi_init
 * AEP.H's.
 *
 * Built with MSVC 6.0's compiler and LINK /VXD, beside the x86 image
 * (scripts/build-msfe.ps1).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "../../include/rdcuver.h"
#include "rdcumsib.h"
#include "rdcutypes.h"

#if defined(RDCUMS_PDR_BOOT)
#include "rdcumsbr.h"
#include "rdcumsil.h"
#include "rdcumsip.h"
const RDCU_MSBV_DESCRIPTOR RdcuMsBootPdr = RDCU_MSBV_DESCRIPTOR_INIT(RDCU_MSBV_ROLE_PDR);
#endif

#if !defined(_M_IX86)
#error rdcumsio.c is built for x86 alone
#endif

#pragma pack(push, 1)
typedef struct IoDdb {              /* VxD_Desc_Block (VMM.H) */
    ULONG  Next;
    USHORT SdkVersion;
    USHORT ReqDeviceNumber;
    UCHAR  DevMajorVersion;
    UCHAR  DevMinorVersion;
    USHORT Flags;
    char   Name[8];
    ULONG  InitOrder;
    ULONG  ControlProc;
    ULONG  V86ApiProc;
    ULONG  PmApiProc;
    ULONG  V86ApiCsip;
    ULONG  PmApiCsip;
    ULONG  ReferenceData;
    ULONG  ServiceTablePtr;
    ULONG  ServiceTableSize;
    ULONG  Win32ServiceTable;
    ULONG  Prev;
    ULONG  Size;
    ULONG  Reserved1;
    ULONG  Reserved2;
    ULONG  Reserved3;
} IO_DDB;
typedef struct IoDrp {              /* DRP (DRP.H) */
    char   Eyecatch[8];
    ULONG  Lgn;
    void  *Aer;
    void  *Ilb;
    char   Name[16];
    UCHAR  Revision;
    ULONG  FeatureCode;
    USHORT IfRequirements;
    UCHAR  BusType;
    USHORT RegResult;
    ULONG  ReferenceData;
    UCHAR  Rsv1[2];
    ULONG  Rsv2;
} IO_DRP;
typedef struct IoIlb {              /* ILB (ILB.H) */
    ULONG  ServiceRtn, DprintfRtn, Wait10thSec, InternalRequest, IoCriteriaRtn, IntIoCriteriaRtn;
    ULONG  Dvt, IosMemVirt, EnqueueIop, DequeueIop, Rsv1, Rsv2;
    USHORT Flags;
    UCHAR  DriverNumb, Rsv3;
} IO_ILB;
typedef struct IoAep {              /* AEPHDR (AEP.H) */
    USHORT Func;
    USHORT Result;
    ULONG  Ddb;
    UCHAR  Lgn;
    UCHAR  Align[3];
} IO_AEP;
typedef struct IoAepInit {          /* AEP_bi_init (AEP.H) */
    IO_AEP Hdr;
    ULONG  RefData;
    UCHAR  Flags;
    UCHAR  MaxTarget;
    UCHAR  MaxLun;
    ULONG  Dcb;
    ULONG  DevNode;
    ULONG  RegKey;
    UCHAR  Align;
} IO_AEP_INIT;
#pragma pack(pop)

/* The kernel's own forms, for NTKERN's services (NTDEF.H, WDM.H). */
typedef struct IoUnicode {
    USHORT Length;
    USHORT MaximumLength;
    USHORT *Buffer;
} IO_UNICODE;
typedef struct IoObjAttr {
    ULONG  Length;
    void  *RootDirectory;
    IO_UNICODE *ObjectName;
    ULONG  Attributes;
    void  *SecurityDescriptor;
    void  *SecurityQualityOfService;
} IO_OBJ_ATTR;
typedef struct IoStatusBlock {
    long   Status;
    ULONG  Information;
} IO_STATUS_BLOCK;

typedef char IoDdbIs80[(sizeof(IO_DDB) == 80) ? 1 : -1];
typedef char IoObjAttrIs24[(sizeof(IO_OBJ_ATTR) == 24) ? 1 : -1];

#define IO_SYS_DYNAMIC_DEVICE_INIT  0x1BUL
#define IO_DRP_MISC_PD              (1UL << 0x13)
#define IO_DRP_IF_STD               0xFF
#define IO_DRP_REMAIN_RESIDENT      1
#define IO_DRP_MINIMIZE             2
#define IO_AEP_INITIALIZE           0
#define IO_AEP_CRITICAL_SHUTDOWN    1  /* AEP.H, at Sys_Critical_Exit */
#define IO_NTKERN_ID                0x4B
#define IO_OBJ_CASE_INSENSITIVE     0x40UL
#define IO_ACCESS                   0xC0100000    /* GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE */
#define IO_SHARE                    3               /* FILE_SHARE_READ | FILE_SHARE_WRITE */
#define IO_FILE_OPEN                1
#define IO_SYNCHRONOUS              0x20            /* FILE_SYNCHRONOUS_IO_NONALERT */
#define IO_NAME_MAX                 40
#define IO_REG_SZ                   1UL
#define IO_REG_BINARY               3UL
#define IO_CM_REGISTRY_HARDWARE     0UL
#define IO_CM_REGISTRY_SOFTWARE     1UL
#define IO_LOADER_MAX               32      /* a DevLoader value's bytes */
#define IO_AEP_FAILURE              0xFFFFU

static ULONG __cdecl IoControl(ULONG Msg);
static void __cdecl IoAerBody(IO_AEP *A);

/* The control procedure: EAX the message; carry set for a failure. Every
   register kept but the flags. */
static __declspec(naked) void IoControlEntry(void)
{
    _asm {
        pushad
        cld
        push eax
        call IoControl
        add esp, 4
        bt eax, 0
        popad
        ret
    }
}

/* The I/O Supervisor's event routine: the AEP's address on the stack. */
static __declspec(naked) void IoAerEntry(void)
{
    _asm {
        push ebp
        mov ebp, esp
        push ebx
        push esi
        push edi
        cld
        push dword ptr [ebp + 8]
        call IoAerBody
        add esp, 4
        pop edi
        pop esi
        pop ebx
        pop ebp
        ret
    }
}

static IO_ILB IoIlb;
static IO_DRP IoDrp = {
    { 'X', 'X', 'X', 'X', 'X', 'X', 'X', 'X' }, IO_DRP_MISC_PD, 0, 0,
    { RDCUMS_IB_DRP_NAME },
    1, 0, IO_DRP_IF_STD, 0, 0, 0, { 0, 0 }, 0
};
static int IoRegistered;            /* 1 once IOS_Register has kept the file */
static const RDCUMS_IB_SIDE *IoSide;   /* the side's table, once the image gave it */
/* The loader of the image whose table IoSide is (rdcumsib.h,
   RDCUMS_IB_HOST_*), NONE while none is kept (question 1122). */
static unsigned int IoKept;
static const char IoValueName[] = RDCUMS_IB_VALUE_NAME;
static const char IoDeviceName[] = RDCUMS_IB_DEVICE_NAME;

/* The DDB, the module's one export (rdcumsio.def): a 4.00 device with no
   device id and no services, its reference data the DRP (written again at
   each message, as WINUSB 1.4-pre's pdr_control writes it). */
IO_DDB RDCUMSIO_DDB = {
    0, 0x400, 0, RDCU_VERSION_MAJOR, RDCU_VERSION_MINOR, 0, { RDCUMS_IB_MODULE }, 0x80000000UL,
    (ULONG)IoControlEntry, 0, 0, 0, 0, (ULONG)&IoDrp, 0, 0, 0,
    0x50726576UL,                   /* 'Prev' */
    sizeof(IO_DDB),
    0x52737631UL, 0x52737632UL, 0x52737633UL   /* 'Rsv1' 'Rsv2' 'Rsv3' */
};

/* ------------------------------------------------------------------ */
/* The probe build's lines                                            */
/* ------------------------------------------------------------------ */

/* Built with RDCUMS_PROBE (tests/guests/msprobe), a line "msprobe: pdr-...
   a=... b=..." on port 0E9h, which the rig reads with the image's lines;
   nothing of it in a file built without. */
#ifdef RDCUMS_PROBE
static void IoOut(char c)
{
    _asm {
        mov al, c
        out 0E9h, al
    }
}

static void IoStr(const char *p)
{
    for (; *p != 0; p++) {
        IoOut(*p);
    }
}

static void IoHex(ULONG V)
{
    static const char hex[] = "0123456789abcdef";
    int i;

    for (i = 28; i >= 0; i -= 4) {
        IoOut(hex[(V >> i) & 15]);
    }
}

static void IoLine(const char *What, ULONG A, ULONG B)
{
    IoStr("msprobe: pdr-");
    IoStr(What);
    IoStr(" a=");
    IoHex(A);
    IoStr(" b=");
    IoHex(B);
    IoOut('\n');
}
#define IO_P(w, a, b) IoLine(w, (ULONG)(a), (ULONG)(b))
#else
#define IO_P(w, a, b) ((void)0)
#endif

/* ------------------------------------------------------------------ */
/* Calls out                                                          */
/* ------------------------------------------------------------------ */

static void IoIosRegister(IO_DRP *Drp)
{
    _asm {
        push ebx
        push esi
        push edi
        push Drp
        int 20h
        _emit 0x07
        _emit 0x00
        _emit 0x10
        _emit 0x00
        add esp, 4
        pop edi
        pop esi
        pop ebx
    }
}

/* NTKERN's DDB, or 0 where there is none (Windows 95). */
static ULONG IoNtkern(void)
{
    ULONG ddb;

    _asm {
        push ebx
        push esi
        push edi
        mov eax, IO_NTKERN_ID
        xor edi, edi
        xor ecx, ecx
        int 20h
        _emit 0x46
        _emit 0x01
        _emit 0x01
        _emit 0x00
        mov ddb, ecx
        pop edi
        pop esi
        pop ebx
    }
    return ddb;
}

static long IoCreate(ULONG *Handle, IO_OBJ_ATTR *Attr, IO_STATUS_BLOCK *Iosb)
{
    long r;

    _asm {
        push ebx
        push esi
        push edi
        push 0                      /* EaLength */
        push 0                      /* EaBuffer */
        push IO_SYNCHRONOUS
        push IO_FILE_OPEN
        push IO_SHARE
        push 0                      /* FileAttributes */
        push 0                      /* AllocationSize */
        push Iosb
        push Attr
        push IO_ACCESS
        push Handle
        int 20h
        _emit 0x01
        _emit 0x00
        _emit 0x4B
        _emit 0x00
        mov r, eax
        pop edi
        pop esi
        pop ebx
    }
    return r;
}

static long IoAsk(ULONG Handle, IO_STATUS_BLOCK *Iosb, void *Answer, ULONG AnswerLen)
{
    long r;

    _asm {
        push ebx
        push esi
        push edi
        push AnswerLen
        push Answer
        push 0                      /* InputBufferLength */
        push 0                      /* InputBuffer */
        push RDCUMS_IB_IOCTL
        push Iosb
        push 0                      /* ApcContext */
        push 0                      /* ApcRoutine */
        push 0                      /* Event */
        push Handle
        int 20h
        _emit 0x05
        _emit 0x00
        _emit 0x4B
        _emit 0x00
        mov r, eax
        pop edi
        pop esi
        pop ebx
    }
    return r;
}

static void IoClose(ULONG Handle)
{
    _asm {
        push ebx
        push esi
        push edi
        push Handle
        int 20h
        _emit 0x02
        _emit 0x00
        _emit 0x4B
        _emit 0x00
        pop edi
        pop esi
        pop ebx
    }
}

/* _CONFIGMG_Get_Parent(&Parent, DevNode, 0): 0 (CR_SUCCESS) on success. */
static ULONG IoParent(ULONG DevNode, ULONG *Parent)
{
    ULONG r;

    _asm {
        push ebx
        push esi
        push edi
        push 0
        push DevNode
        push Parent
        int 20h
        _emit 0x03
        _emit 0x00
        _emit 0x33
        _emit 0x00
        add esp, 12
        mov r, eax
        pop edi
        pop esi
        pop ebx
    }
    return r;
}

/* _CONFIGMG_Read_Registry_Value(DevNode, NULL, Name, ValueType, Buf, Len,
   Which): 0 (CR_SUCCESS) on success, *Len the bytes read. */
static ULONG IoCmRead(ULONG DevNode, const char *Name, ULONG ValueType, void *Buf, ULONG *Len, ULONG Which)
{
    ULONG r;

    _asm {
        push ebx
        push esi
        push edi
        push Which
        push Len
        push Buf
        push ValueType
        push Name
        push 0
        push DevNode
        int 20h
        _emit 0x3E
        _emit 0x00
        _emit 0x33
        _emit 0x00
        add esp, 28
        mov r, eax
        pop edi
        pop esi
        pop ebx
    }
    return r;
}

/* Whether the page holding Address is present: _CopyPageTable(page, 1,
   &entry, 0), its present bit. */
static int IoPresent(ULONG Address)
{
    ULONG entry = 0;
    ULONG *pe = &entry;
    ULONG page = Address >> 12;
    ULONG r;

    _asm {
        push ebx
        push esi
        push edi
        push 0
        push pe
        push 1
        push page
        int 20h
        _emit 0x61
        _emit 0x00
        _emit 0x01
        _emit 0x00
        add esp, 16
        mov r, eax
        pop edi
        pop esi
        pop ebx
    }
    return r != 0 && (entry & 1UL) != 0;
}

/* ------------------------------------------------------------------ */
/* The side's table                                                   */
/* ------------------------------------------------------------------ */

/* The table the image gives through its named device (question 886): the
   device opened, asked by the bridge's control code, closed; NULL where
   NTKERN or the device is not there or the answer is not a table. For a
   devnode whose parent NTKERN loaded (section 2.16). */
static const RDCUMS_IB_SIDE *IoAskSide(void)
{
    USHORT name[IO_NAME_MAX];
    IO_UNICODE us;
    IO_OBJ_ATTR oa;
    IO_STATUS_BLOCK iosb;
    RDCUMS_IB_VALUE v;
#if defined(RDCUMS_PDR_BOOT)
    struct {
        RDCUMS_IB_VALUE Value;
        ULONG Reserved;
    } boot;
#endif
    ULONG h = 0;
    long r;
    int n;

    if (IoNtkern() == 0) {
        IO_P("no-ntkern", 0, 0);
        return 0;
    }
    for (n = 0; IoDeviceName[n] != 0 && n < IO_NAME_MAX; n++) {
        name[n] = (USHORT)(UCHAR)IoDeviceName[n];
    }
    us.Length = (USHORT)(n * 2);
    us.MaximumLength = us.Length;
    us.Buffer = name;
    oa.Length = sizeof(oa);
    oa.RootDirectory = 0;
    oa.ObjectName = &us;
    oa.Attributes = IO_OBJ_CASE_INSENSITIVE;
    oa.SecurityDescriptor = 0;
    oa.SecurityQualityOfService = 0;
    iosb.Status = 0;
    iosb.Information = 0;
    r = IoCreate(&h, &oa, &iosb);
    IO_P("open", r, h);
    if (r < 0 || h == 0) {
        return 0;
    }
    v.Magic = 0;
    v.Version = 0;
    v.Side = 0;
    iosb.Status = 0;
    iosb.Information = 0;
#if defined(RDCUMS_PDR_BOOT)
    boot.Value = v;
    boot.Reserved = 0;
    r = IoAsk(h, &iosb, &boot, sizeof(boot));
    v = boot.Value;
#else
    r = IoAsk(h, &iosb, &v, sizeof(v));
#endif
    IO_P("ask", r, iosb.Information);
    IoClose(h);
    if (r < 0) {
        return 0;
    }
    return RdcuMsIbCheck(&v, iosb.Information);
}

/* The loader the software key of DevNode's parent names (rdcumsib.h,
   RDCUMS_IB_HOST_*), and that parent; NONE where either cannot be read
   (question 1122). */
static unsigned int IoParentHost(ULONG DevNode, ULONG *Parent)
{
    static const char devloader[] = "DevLoader";
    char value[IO_LOADER_MAX];
    ULONG len = sizeof(value);

    *Parent = 0;
    if (DevNode == 0 || IoParent(DevNode, Parent) != 0 || *Parent == 0) {
        return RDCUMS_IB_HOST_NONE;
    }
    if (IoCmRead(*Parent, devloader, IO_REG_SZ, value, &len, IO_CM_REGISTRY_SOFTWARE) != 0 ||
        len > sizeof(value)) {
        return RDCUMS_IB_HOST_NONE;
    }
    return RdcuMsIbHost(value, len);
}

/* The table the image wrote under WINWDM.386 in the hardware key of the
   children's parent devnode (section 2.16, question 1122): taken only at
   the answer's exact length, then only if the table's whole extent lies in
   the system arena on pages present, then checked as the control code's
   answer is; NULL otherwise. */
static const RDCUMS_IB_SIDE *IoReadSide(ULONG Parent)
{
    RDCUMS_IB_VALUE v;
    ULONG len = sizeof(v);
    ULONG at;
    ULONG r;

    v.Magic = 0;
    v.Version = 0;
    v.Side = 0;
    r = IoCmRead(Parent, IoValueName, IO_REG_BINARY, &v, &len, IO_CM_REGISTRY_HARDWARE);
    IO_P("value", r, len);
    if (r != 0 || len != sizeof(v)) {
        return 0;
    }
    at = (ULONG)v.Side;
    if (!RdcuMsIbInSystem(at, sizeof(RDCUMS_IB_SIDE)) || !IoPresent(at) ||
        !IoPresent(at + sizeof(RDCUMS_IB_SIDE) - 1UL)) {
        IO_P("value-out", at, 0);
        return 0;
    }
    return RdcuMsIbCheck(&v, len);
}

/* ------------------------------------------------------------------ */
/* Calls in                                                           */
/* ------------------------------------------------------------------ */

#if defined(RDCUMS_PDR_BOOT)
static IV_DCB *IoPhysical;
static ULONG IoMaxXfer;
static RDCUMS_IB_REQUEST IoForward;
static RDCUMS_BR IoRoute;
static const RDCU_MSBV_LINK *IoLink;
static RDCU_MSBV_SERVICE IoService;
static void *IoContext;
static IV_IOP *IoHead, *IoTail;
static unsigned int IoForwarding;
static int IoHeld, IoRunning, IoResident, IoClosing;

/* Win9x VxD requests are serialized on one CPU. Preserve IF, including
   when called from IOS with interrupts already off. No foreign call runs
   inside these short queue/state updates. */
static ULONG IoLock(void)
{
    ULONG flags;

    _asm {
        pushfd
        pop eax
        cli
        mov flags, eax
    }
    return flags;
}

static void IoUnlock(ULONG Flags)
{
    _asm {
        push Flags
        popfd
    }
}

static IV_IOP **IoNext(IV_IOP *Iop)
{
    const IV_CD *cd = (const IV_CD *)Iop->CalldownPtr;

    return (IV_IOP **)((UCHAR *)Iop + cd->ExpanOff);
}

static void IoReply(IV_IOP *Iop, unsigned int Status)
{
    ULONG callback;

    Iop->Ior.Status = (USHORT)Status;
    Iop->CallbackPtr -= 8;
    callback = *(const ULONG *)Iop->CallbackPtr;
    _asm {
        push ebx
        push esi
        push edi
        push ebp
        push Iop
        call callback
        add esp, 4
        pop ebp
        pop edi
        pop esi
        pop ebx
    }
}

static void IoDeliver(IV_IOP *Iop, RDCUMS_IB_REQUEST Forward)
{
    RDCUMS_IP_IOR request;

    if (Forward != NULL) {
        Forward(Iop);
        return;
    }
    request.Func = Iop->Ior.Func;
    request.Flags = Iop->Ior.Flags;
    request.StartLow = Iop->Ior.StartAddr[0];
    request.StartHigh = Iop->Ior.StartAddr[1];
    request.Count = Iop->Ior.XferCount;
    request.Buffer = (void *)Iop->Ior.BufferPtr;
    IoReply(Iop, RdcuMsBrRequest(&IoRoute, IoService, IoContext, &request, IoMaxXfer));
}

static void IoPump(void)
{
    ULONG flags = IoLock();

    if (IoRunning || IoHeld) {
        IoUnlock(flags);
        return;
    }
    IoRunning = 1;
    while (IoHead != NULL && !IoHeld) {
        IV_IOP *request = IoHead;
        RDCUMS_IB_REQUEST forward = IoResident ? NULL : IoForward;

        IoHead = *IoNext(request);
        if (IoHead == NULL) {
            IoTail = NULL;
        }
        if (forward != NULL) {
            IoForwarding++;
        }
        IoUnlock(flags);
        IoDeliver(request, forward);
        flags = IoLock();
        if (forward != NULL) {
            IoForwarding--;
        }
    }
    if (IoClosing) {
        IoUnlock(flags);
        (void)RdcuMsBrExit(&IoRoute, IoLink, IoService, IoContext, RdcuMsBkByte);
        flags = IoLock();
    }
    IoRunning = 0;
    IoUnlock(flags);
}

static void __cdecl IoBootRequest(void *Packet)
{
    IV_IOP *request = (IV_IOP *)Packet;
    ULONG flags = IoLock();

    if (IoClosing || (IV_DCB *)request->PhysicalDcb != IoPhysical) {
        IoUnlock(flags);
        IoReply(request, RDCUMS_IP_S_NO_DEVICE);
        return;
    }
    *IoNext(request) = NULL;
    if (IoTail != NULL) {
        *IoNext(IoTail) = request;
    } else {
        IoHead = request;
    }
    IoTail = request;
    IoUnlock(flags);
    IoPump();
}

static __declspec(naked) void __cdecl IoBootEntry(void)
{
    _asm {
        cld
        push dword ptr [esp + 4]
        call IoBootRequest
        add esp, 4
        ret
    }
}

static void __cdecl IoAttach(void *Physical, RDCUMS_IB_REQUEST Forward)
{
    ULONG flags = IoLock();

    if (!IoResident) {
        IoPhysical = (IV_DCB *)Physical;
        IoMaxXfer = IoPhysical->MaxXferLen;
        IoForward = Forward;
    }
    IoUnlock(flags);
}

static void __cdecl IoHold(int Hold)
{
    ULONG flags = IoLock();

    IoHeld = Hold;
    IoUnlock(flags);
    if (!Hold) {
        IoPump();
    }
}

static int __cdecl IoIdle(void)
{
    ULONG flags = IoLock();
    int idle = IoForwarding == 0;

    IoUnlock(flags);
    return idle;
}

static void __cdecl IoPublish(const RDCUMS_BR *Route, const RDCU_MSBV_LINK *Link,
                               RDCU_MSBV_SERVICE Service, void *Context)
{
    ULONG flags = IoLock();

    IoRoute = *Route;
    IoLink = Link;
    IoService = Service;
    IoContext = Context;
    IoForward = NULL;
    IoResident = 1;
    IoUnlock(flags);
    IoHold(0);
}

static const RDCUMS_IB_BOOT IoBoot = {
    (RDCUMS_IB_REQUEST)IoBootEntry, IoAttach, IoHold, IoIdle, IoPublish
};
#endif

static void __cdecl IoAerBody(IO_AEP *A)
{
#if defined(RDCUMS_PDR_BOOT)
    if (IoResident && A->Func == IO_AEP_CRITICAL_SHUTDOWN) {
        ULONG flags = IoLock();

        IoClosing = 1;
        IoSide = NULL;
        IoUnlock(flags);
        IoPump();
    }
    if (IoClosing) {
        A->Result = (USHORT)RdcuMsIbDefault(A->Func);
        return;
    }
#endif
    IO_P("aer", A->Func, A->Ddb);
    if (A->Func == IO_AEP_INITIALIZE) {
        ULONG dn = ((IO_AEP_INIT *)A)->DevNode;
        ULONG parent = 0;
        unsigned int host = IoParentHost(dn, &parent);
        unsigned int route = RdcuMsIbRoute(host, IoKept);

        IO_P("init-devnode", dn, IoSide);
        IO_P("init-route", host, route);
        /* the devnode's parent is the device of the image whose child it
           is, so its loader is that image's: one table is kept, of the
           first loader's image, and a devnode of another's is refused
           (section 2.16); asked at a devnode's initialization alone, never
           in a timer or shutdown event */
        if (route == RDCUMS_IB_ROUTE_REFUSE) {
            A->Result = IO_AEP_FAILURE;
            return;
        }
        if (route == RDCUMS_IB_ROUTE_NTKERN || route == RDCUMS_IB_ROUTE_VALUE) {
            IoSide = route == RDCUMS_IB_ROUTE_NTKERN ? IoAskSide() : IoReadSide(parent);
            if (IoSide != 0) {
                IoKept = host;
#if defined(RDCUMS_PDR_BOOT)
                if (host == RDCUMS_IB_HOST_NTKERN &&
                    IoSide->Size == sizeof(RDCUMS_IB_BOOT_SIDE) && RdcuMsBkLink() != NULL) {
                    const RDCUMS_IB_BOOT_SIDE *boot = (const RDCUMS_IB_BOOT_SIDE *)IoSide;
                    boot->Install(&IoBoot);
                }
#endif
            }
            IO_P("side", IoSide, IoKept);
        }
    }
    if (IoSide != 0) {
        /* the side decides which devnode is a unit's */
        IoSide->Aer(A, &IoIlb);
        IO_P("aer-answer", A->Func, A->Result);
        return;
    }
    A->Result = (USHORT)RdcuMsIbDefault(A->Func);
}

/* The message's answer: 0, or 1 for a failure (carry set). */
static ULONG __cdecl IoControl(ULONG Msg)
{
    /* the reference data the DRP, as the DDK's port drivers have it */
    RDCUMSIO_DDB.ReferenceData = (ULONG)&IoDrp;
    if (Msg != IO_SYS_DYNAMIC_DEVICE_INIT) {
        return 0;
    }
    IO_P("dynamic-init", IoRegistered, 0);
    if (IoRegistered) {
        /* sent again for each devnode: one registration serves them all */
        return 0;
    }
    IoDrp.Aer = (void *)(ULONG)IoAerEntry;
    IoDrp.Ilb = &IoIlb;
    IoDrp.RegResult = 0;
    IoIosRegister(&IoDrp);
    IO_P("register", IoDrp.RegResult, IoIlb.ServiceRtn);
    if (IoDrp.RegResult != IO_DRP_REMAIN_RESIDENT && IoDrp.RegResult != IO_DRP_MINIMIZE) {
        return 1;
    }
    IoRegistered = 1;
    return 0;
}
