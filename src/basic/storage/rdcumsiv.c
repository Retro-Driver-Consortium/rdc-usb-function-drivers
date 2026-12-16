/*
 * rdcumsiv.c - the VxD part of the storage upper side to the I/O
 * Supervisor (design record 0034, sections 2.2 to 2.5 and 2.12; question
 * 670): the side's environment (rdcumsis.h) over the WDM 1.0 kernel and,
 * by int 20h, over VMM, NTKERN and the I/O Supervisor; the child device of
 * each unit, for whose devnode the I/O Supervisor loads rdcumsio.pdr, and
 * the image's named device the port driver file asks for the side's table
 * (rdcumsib.h); the event routine the port driver file passes its events
 * to and the request routine the I/O Supervisor calls; the IOP read into
 * the side's part and written back. x86 alone, and entered only once the
 * platform helper has said VMM (record 0021): on NT no line of it runs.
 *
 * The I/O Supervisor's structures are those of the Windows 95 DDK
 * (INC32\AEP.H, ISP.H, DRP.H, ILB.H, IOR.H; BLOCK\INC\DCB.H, IOP.H,
 * SRB.H), packed to 1 as WINUSB 1.4-pre's src/pdr/winpdr.c (SHA-256
 * 78d4b2d384b188cc40a2170afa253e5a8b8d8859cffa8a478867f2085145eb8d)
 * declares them; written here from those headers, nothing of the kits
 * included. The service numbers (the Windows 98 DDK's VMM.H and NTKERN.H):
 * Get_DDB 00010146h, EAX the device id, ECX the DDB or 0;
 * _NtKernPhysicalDeviceObjectToDevNode 004B0009h, NTKERN's tenth service,
 * of the C form, the device object on the stack, the devnode in EAX.
 * Under WINWDM.386, which gives no NTKERN service (section 2.16), VMM's
 * registry services and CONFIGMG's, all of the C form, the caller taking
 * the arguments off (the 98 DDK's VMM.H and CONFIGMG.H, as rdc-winwdm's
 * src/kernel/vxd_plat.asm numbers them): _RegOpenKey 00010148h,
 * _RegCloseKey 00010149h, _RegQueryValueEx 00010151h,
 * _CONFIGMG_Read_Registry_Value 0033003Eh.
 *
 * The request routine is reached through a naked prologue that clears the
 * direction flag before compiled code runs, as WINUSB's pdrent.asm does;
 * the port driver file's event routine does the same before it calls
 * IvBridgeAer. Each call out keeps EBX, ESI, EDI and EBP.
 *
 * Built with MSVC 6.0 and the Windows 2000 DDK in the x86 image alone.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <wdm.h>
#include "rdcumsis.h"
#include "rdcumsib.h"
#include "rdcumsil.h"
#include "rdcumsdk.h"
#include "rdcuclut.h"
#include "rdcuclsv.h"

#if !defined(_M_IX86)
#error rdcumsiv.c is built for x86 alone
#endif

#define IV_TAG              0x76736D52UL    /* 'Rmsv' */

/* ------------------------------------------------------------------ */
/* The I/O Supervisor's structures (Windows 95 DDK)                   */
/* ------------------------------------------------------------------ */

#pragma pack(push, 1)
typedef struct IvAep {              /* AEPHDR */
    USHORT Func;
    USHORT Result;
    ULONG  Ddb;
    UCHAR  Lgn;
    UCHAR  Align[3];
} IV_AEP;
typedef struct IvAepInit {          /* AEP_bi_init */
    IV_AEP Hdr;
    ULONG  RefData;
    UCHAR  Flags;
    UCHAR  MaxTarget;
    UCHAR  MaxLun;
    ULONG  Dcb;
    ULONG  DevNode;
    ULONG  RegKey;
    UCHAR  Align;
} IV_AEP_INIT;
typedef struct IvAepDcb {           /* AEP_dcb_config and the like */
    IV_AEP Hdr;
    ULONG  Dcb;
} IV_AEP_DCB;
typedef struct IvAepIot {           /* AEP_iop_timeout_occurred (the 98 DDK's AEP.H 243-248) */
    IV_AEP Hdr;
    ULONG  Iop;
} IV_AEP_IOT;
typedef struct IvIsp {
    USHORT Func;
    USHORT Result;
} IV_ISP;
typedef struct IvIspDdb {           /* ISP_ddb_create */
    IV_ISP Hdr;
    USHORT Size;
    ULONG  Ptr;
    UCHAR  Flags;
    UCHAR  Pad;
} IV_ISP_DDB;
typedef struct IvIspCalldown {      /* ISP_calldown_insert */
    IV_ISP Hdr;
    ULONG  Dcb;
    PVOID  Req;
    ULONG  Ddb;
    USHORT ExpanLen;
    ULONG  Flags;
    UCHAR  Lgn;
    UCHAR  Pad;
} IV_ISP_CALLDOWN;
typedef struct IvIspFnd {           /* ISP_GET_FRST_NXT_DCB */
    IV_ISP Hdr;
    ULONG  Offset;
    ULONG  Found;
    UCHAR  Type;
    UCHAR  Pad[3];
} IV_ISP_FND;
typedef struct IvIlb {
    ULONG  ServiceRtn, DprintfRtn, Wait10thSec, InternalRequest, IoCriteriaRtn, IntIoCriteriaRtn;
    ULONG  Dvt, IosMemVirt, EnqueueIop, DequeueIop, Rsv1, Rsv2;
    USHORT Flags;
    UCHAR  DriverNumb, Rsv3;
} IV_ILB;
typedef struct IvDdb {              /* the I/O Supervisor's DDB */
    ULONG  PhysAddr, Next, NextInit, DcbPtr;
    UCHAR  NumberBuses, IosFlags;
    USHORT Sig;
    ULONG  Dvt, DevnodePtr, Rsv;
} IV_DDB;
typedef struct IvSrb {
    USHORT Length;
    UCHAR  Function, SrbStatus, ScsiStatus, PathId, TargetId, Lun;
    UCHAR  QueueTag, QueueAction, CdbLength, SenseLength;
    ULONG  Flags, DataLength, Timeout, DataBuffer, SenseBuffer, Next, Original, Extension, SortKey;
    UCHAR  Cdb[16];
} IV_SRB;
#pragma pack(pop)

/* Sizes the headers give, held at build time. */
typedef char IvIopTimers[(FIELD_OFFSET(IV_IOP, Timer) == 0x0C &&
                          FIELD_OFFSET(IV_IOP, TimerOrig) == 0x0E) ? 1 : -1];
typedef char IvDcbCommonIs80[(FIELD_OFFSET(IV_DCB, MaxXferLen) == 80) ? 1 : -1];
typedef char IvDcbAssociations[(FIELD_OFFSET(IV_DCB, NextLogicalDcb) == 0x10 &&
                                FIELD_OFFSET(IV_DCB, DriveLttrEquiv) == 0x14 &&
                                FIELD_OFFSET(IV_DCB, CAssoc) == 0x46) ? 1 : -1];
typedef char IvDcbIs299[(sizeof(IV_DCB) == 299) ? 1 : -1];
typedef char IvLinkIsListEntry[(sizeof(((RDCUMS_IS_IO *)0)->Link) == sizeof(LIST_ENTRY)) ? 1 : -1];

/* AEP, ISP and other values (the 95 DDK). */
#define IV_ISP_CREATE_DDB       0
#define IV_ISP_INSERT_CALLDOWN  5
#define IV_ISP_GET_FIRST_NEXT   8
#define IV_LGN_MISC_PD          0x13
#define IV_DCB_TYPE_CDROM       5
#define IV_NTKERN_ID            0x4B
#define IV_HKEY_LOCAL_MACHINE   0x80000002UL
#define IV_REG_SZ               1UL
#define IV_CM_REGISTRY_HARDWARE 0UL
#define IV_PATH_MAX             260     /* a driver key's path, its zero included */
#define IV_NAME_MAX             64      /* a DevLoader or Driver value's bytes */

/* ------------------------------------------------------------------ */
/* The side's state here                                              */
/* ------------------------------------------------------------------ */

static KSPIN_LOCK IvLock;
static volatile LONG IvLockOwned;
static KIRQL IvIrql;
static KSPIN_LOCK IvIngressLock;
static KDPC IvDpc;
static KDPC IvWatchdogDpc;
static KTIMER IvWatchdogTimer;
#ifdef RDCUCL_LOG_E9
static KTIMER IvIngressTimer;
static KDPC IvIngressDpc;
static int IvIngressActive; /* side lock */
#endif
static KDPC IvKickDpc;
static KTIMER IvContinueTimer;
static KDPC IvContinueDpc;
static RDCUMS_DPC_GATE IvDpcGate;
static LIST_ENTRY IvStoppedIngress;
static KEVENT IvNever;
static WORK_QUEUE_ITEM IvRefillWork;
/* The ILB of the port driver file's registration, given with each event it
   passes (IvBridgeAer): its service routine the one every ISP is sent to.
   The side sends ISPs only inside an event, so the ILB given is the one
   that stands. */
static IV_ILB *IvIlb;
/* The port name, the image's named device and its children's prefix:
   the image's own (rdcumsib.h, design record 0047, section 7). The port
   name's 8 characters are read, its zero not. */
static const char IvPortName[] = RDCUMS_IB_PORT_NAME;
static WCHAR IvHoldName[] = RDCUMS_IB_DEVICE_NAMEW;
static PDEVICE_OBJECT IvHold;
static PDRIVER_OBJECT IvDriver;
/* The kernel that hosts the image (section 2.16, question 1120):
   RDCUMS_IB_HOST_NTKERN or RDCUMS_IB_HOST_WINWDM, set by RdcuMsIvSide. */
static unsigned int IvHost;
/* Under WINWDM.386, the binary value that holds the bridge's answer in the
   front end's devnode's hardware key (question 1122). */
static WCHAR IvValueName[] = RDCUMS_IB_VALUE_NAMEW;

/* A unit's child device (section 2.12): its extension. Kept on IvChildren
   under IvChildLock from its making until it is deleted; Rec is the
   side's record, which stands while the child does (RdcuMsIsChildGone). */
typedef struct IvChild {
    struct IvChild *Next;
    PDEVICE_OBJECT  Self;
    PVOID           Fe;             /* the front end's device it is a child of */
    RDCUMS_IS_REC  *Rec;
    ULONG           DevNode;        /* its devnode, once NTKERN has made it, else 0 */
    UCHAR           Kind;
    UCHAR           Number;
    UCHAR           Present;        /* in the bus relations from now on */
    UCHAR           Reported;       /* given in a bus relations answer */
    UCHAR           Removed;        /* IRP_MN_REMOVE_DEVICE came for it */
    UCHAR           Pad[3];
    ULONG           Seq;            /* its number of the session, from 1 */
} IV_CHILD;

static KSPIN_LOCK IvChildLock;
static IV_CHILD *IvChildren;
static ULONG IvChildSeq;
static const WCHAR IvChildPrefix[] = RDCUMS_IB_CHILD_PREFIXW;

static RDCUMS_IS_REC *IvOwner(ULONG DevNode);
#ifdef RDCUMS_PROBE
static void IvProbeDcb(const IV_DCB *D);
#endif

/* ------------------------------------------------------------------ */
/* The probe (a test build alone)                                     */
/* ------------------------------------------------------------------ */

/* Built with RDCUMS_PROBE (scripts/build-msfe.ps1 -Probe, for
   tests/guests/msprobe; record 0027, section 5), a line "msprobe: ..." for
   each crossing between the I/O Supervisor and the side, with the context
   it is made in: the IRQL, the interrupt flag and whether the current VM
   is the system VM (VMM's Get_Cur_VM_Handle and Get_Sys_VM_Handle, both
   callable at any time). Nothing of it is in an image built without it. */
#ifdef RDCUMS_PROBE
#define IV_P(f, a, b, c, d) RdcuClUtLog(RDCUCL_UT_INFO, "msprobe: " f "\n", (unsigned long)(a), \
                                        (unsigned long)(b), (unsigned long)(c), (unsigned long)(d))

static void IvProbeCtx(const char *Where)
{
    ULONG fl, cur, sys;

    _asm {
        push ebx
        pushfd
        pop eax
        mov fl, eax
        int 20h
        _emit 0x01
        _emit 0x00
        _emit 0x01
        _emit 0x00
        mov cur, ebx
        int 20h
        _emit 0x03
        _emit 0x00
        _emit 0x01
        _emit 0x00
        mov sys, ebx
        pop ebx
    }
    RdcuClUtLog(RDCUCL_UT_INFO, "msprobe: ctx %s irql=%lu if=%lu sysvm=%lu\n", Where,
                (unsigned long)KeGetCurrentIrql(), (unsigned long)((fl >> 9) & 1), (unsigned long)(cur == sys));
}
#define IV_CTX(w) IvProbeCtx(w)
#else
#define IV_P(f, a, b, c, d) ((void)0)
#define IV_CTX(w) ((void)0)
#endif

/* ------------------------------------------------------------------ */
/* Calls out                                                          */
/* ------------------------------------------------------------------ */

/* A C call of one argument to an address the I/O Supervisor gave (its
   service routine, an IOP's callback), the registers kept. */
static void IvCall1(ULONG Fn, void *Arg)
{
    _asm {
        push ebx
        push esi
        push edi
        push ebp
        push Arg
        call Fn
        add esp, 4
        pop ebp
        pop edi
        pop esi
        pop ebx
    }
}

static USHORT IvIsp(void *Packet)
{
    if (IvIlb == NULL || IvIlb->ServiceRtn == 0) {
        /* no registration taken yet: no service routine to send to */
        ((IV_ISP *)Packet)->Result = 0xFFFF;
        return 0xFFFF;
    }
    IvCall1(IvIlb->ServiceRtn, Packet);
    return ((IV_ISP *)Packet)->Result;
}

/* _NtKernPhysicalDeviceObjectToDevNode: the devnode NTKERN made for a
   device object, 0 for none yet. */
static ULONG IvDevNodeOf(PDEVICE_OBJECT Pdo)
{
    ULONG dn;

    _asm {
        push ebx
        push esi
        push edi
        push Pdo
        int 20h
        _emit 0x09
        _emit 0x00
        _emit 0x4B
        _emit 0x00
        add esp, 4
        mov dn, eax
        pop edi
        pop esi
        pop ebx
    }
    return dn;
}

/* Get_DDB: NTKERN's DDB, 0 where there is none (Windows 95 under
   WINWDM.386). */
static ULONG IvNtkern(void)
{
    ULONG ddb;

    _asm {
        push ebx
        push esi
        push edi
        mov eax, IV_NTKERN_ID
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

/* _RegOpenKey(HKEY_LOCAL_MACHINE, Path, &Key): 0 on success. */
static ULONG IvRegOpen(const char *Path, ULONG *Key)
{
    ULONG r;

    _asm {
        push ebx
        push esi
        push edi
        push Key
        push Path
        push IV_HKEY_LOCAL_MACHINE
        int 20h
        _emit 0x48
        _emit 0x01
        _emit 0x01
        _emit 0x00
        add esp, 12
        mov r, eax
        pop edi
        pop esi
        pop ebx
    }
    return r;
}

/* _RegQueryValueEx(Key, Name, 0, &type, Data, Len): 0 on success, *Len
   the bytes read. */
static ULONG IvRegQuery(ULONG Key, const char *Name, void *Data, ULONG *Len)
{
    ULONG type = 0;
    ULONG *pt = &type;
    ULONG r;

    _asm {
        push ebx
        push esi
        push edi
        push Len
        push Data
        push pt
        push 0
        push Name
        push Key
        int 20h
        _emit 0x51
        _emit 0x01
        _emit 0x01
        _emit 0x00
        add esp, 24
        mov r, eax
        pop edi
        pop esi
        pop ebx
    }
    return r;
}

static void IvRegClose(ULONG Key)
{
    _asm {
        push ebx
        push esi
        push edi
        push Key
        int 20h
        _emit 0x49
        _emit 0x01
        _emit 0x01
        _emit 0x00
        add esp, 4
        pop edi
        pop esi
        pop ebx
    }
}

/* _CONFIGMG_Read_Registry_Value(DevNode, NULL, "Driver", REG_SZ, Buf, Len,
   CM_REGISTRY_HARDWARE): the devnode's software key name, which the device
   installer wrote; 0 (CR_SUCCESS) on success, *Len the bytes read. */
static ULONG IvCmDriver(ULONG DevNode, char *Buf, ULONG *Len)
{
    static const char name[] = "Driver";
    const char *pn = name;
    ULONG r;

    _asm {
        push ebx
        push esi
        push edi
        push IV_CM_REGISTRY_HARDWARE
        push Len
        push Buf
        push IV_REG_SZ
        push pn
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

/* Which kernel hosts the image (question 1120): the DevLoader value of the
   driver key DriverEntry was given (Path, Bytes), read through VMM's
   registry services; RDCUMS_IB_HOST_NONE where it cannot be read. */
static unsigned int IvHostOf(const unsigned short *Path, unsigned int Bytes)
{
    static const char devloader[] = "DevLoader";
    char path[IV_PATH_MAX];
    char value[IV_NAME_MAX];
    ULONG key = 0;
    ULONG len = sizeof(value);
    ULONG r;

    if (!RdcuMsIbPathAnsi(Path, Bytes, path, sizeof(path))) {
        return RDCUMS_IB_HOST_NONE;
    }
    if (IvRegOpen(path, &key) != 0) {
        return RDCUMS_IB_HOST_NONE;
    }
    r = IvRegQuery(key, devloader, value, &len);
    IvRegClose(key);
    if (r != 0 || len > sizeof(value)) {
        return RDCUMS_IB_HOST_NONE;
    }
    return RdcuMsIbHost(value, len);
}

/* Under WINWDM.386, whether a child's devnode is DevNode, whose Driver
   value is Driver (DriverLen bytes) (question 1121): the child's driver
   key name, which WINWDM.386 reads from the child's own devnode, the same
   name. */
static int IvSameDriver(PDEVICE_OBJECT Pdo, const char *Driver, ULONG DriverLen)
{
    WCHAR name[IV_NAME_MAX];
    ULONG got = 0;
    NTSTATUS s;

    s = IoGetDeviceProperty(Pdo, DevicePropertyDriverKeyName, sizeof(name), name, &got);
    if (!NT_SUCCESS(s) || got > sizeof(name)) {
        return 0;
    }
    return RdcuMsIbSameKey((const unsigned short *)name, got, Driver, DriverLen);
}

/* ------------------------------------------------------------------ */
/* Calls in                                                           */
/* ------------------------------------------------------------------ */

/* Whether a DCB is one of the side's: its port name, compared byte by
   byte (no import for it). */
static int IvOurs(const IV_DCB *D)
{
    int i;

    for (i = 0; i < 8; i++) {
        if (D->PortName[i] != IvPortName[i]) {
            return 0;
        }
    }
    return 1;
}

static void __cdecl IvAerBody(IV_AEP *A)
{
    RDCUMS_IS_AEP e;
    unsigned int r;

    /* IOS delivers this notice with interrupts off, even in probe builds. */
    if (A->Func == RDCUMS_IS_AEP_SYSTEM_CRIT_SHUTDOWN) {
#if defined(RDCU_IOTR) && (defined(RDCU_IOS_PERF) || defined(RDCUCL_LOG_E9))
        RdcuIoTrStopNote();
#endif
        A->Result = RDCUMS_IS_AEP_SUCCESS;
        return;
    }

    IV_P("aer func=%lu ddb=%08lx lgn=%lx", A->Func, A->Ddb, A->Lgn, 0);
    IV_CTX("aer");
#if defined(RDCU_IOTR) && (defined(RDCU_IOS_PERF) || defined(RDCUCL_LOG_E9))
    if (A->Func == RDCUMS_IS_AEP_SYSTEM_SHUTDOWN ||
        A->Func == RDCUMS_IS_AEP_SYSTEM_REBOOT) {
#ifdef RDCU_IOS_PERF
        RdcuIoPerfStopRequest();
#else
        RdcuIoTrStop();
#endif
    }
#endif
#ifdef RDCUMS_PROBE
    if (A->Func == RDCUMS_IS_AEP_INITIALIZE) {
        IV_AEP_INIT *pi = (IV_AEP_INIT *)A;
        IV_P("aer-init devnode=%08lx dcb=%08lx flags=%lx refdata=%08lx", pi->DevNode, pi->Dcb, pi->Flags,
             pi->RefData);
    }
#endif
    e.Func = A->Func;
    e.Lgn = A->Lgn;
    e.Unit = 0;
    e.Ddb = (void *)A->Ddb;
    e.Dcb = NULL;
    e.DevNode = 0;
    e.Rec = NULL;
    e.Iop = NULL;
    if (A->Func == RDCUMS_IS_AEP_IOP_TIMEOUT) {
        e.Iop = (void *)((IV_AEP_IOT *)A)->Iop;
        IV_P("aer-iot iop=%08lx", e.Iop, 0, 0, 0);
    }
    if (A->Func == RDCUMS_IS_AEP_INITIALIZE) {
        e.DevNode = ((IV_AEP_INIT *)A)->DevNode;
        e.Rec = IvOwner(e.DevNode);
        IV_P("aer-init owner devnode=%08lx rec=%08lx", e.DevNode, e.Rec, 0, 0);
    }
    if (A->Func == RDCUMS_IS_AEP_CONFIG_DCB || A->Func == RDCUMS_IS_AEP_UNCONFIG_DCB ||
        A->Func == RDCUMS_IS_AEP_PEND_UNCONFIG_DCB || A->Func == RDCUMS_IS_AEP_DEVICE_INQUIRY) {
        IV_DCB *d = (IV_DCB *)((IV_AEP_DCB *)A)->Dcb;
        e.Dcb = d;
        /* a logical DCB has the common part alone: the port name read
           only in a physical one; the inquiry DCB's unit number */
        if (d != NULL && A->Func == RDCUMS_IS_AEP_DEVICE_INQUIRY) {
            e.Unit = d->UnitOnCtl;
        } else if (d != NULL && (d->DeviceFlags & RDCUMS_IP_DEV_PHYSICAL) != 0 && IvOurs(d)) {
            e.Rec = (RDCUMS_IS_REC *)d->PortSpecific;
        }
        IV_P("aer-dcb dcb=%08lx ours=%lu flags=%08lx unit=%lu", d, e.Rec != NULL, d != NULL ? d->DeviceFlags : 0,
             e.Unit);
#ifdef RDCUMS_PROBE
        if (e.Rec != NULL && A->Func == RDCUMS_IS_AEP_CONFIG_DCB) {
            IvProbeDcb(d);
        }
#endif
    }
    r = RdcuMsIsAer(&e);
    if (A->Func == RDCUMS_IS_AEP_INITIALIZE && r == RDCUMS_IS_AEP_SUCCESS) {
        IV_AEP_INIT *i = (IV_AEP_INIT *)A;
        A->Ddb = (ULONG)e.Ddb;
        i->MaxTarget = 0;
        i->MaxLun = 0;
    }
    A->Result = (USHORT)r;
    IV_P("aer-answer func=%lu result=%lx ddb=%08lx", A->Func, r, A->Ddb, 0);
}

/* The table's entry the port driver file calls with each event (rdcumsib.h):
   the direction flag cleared and the registers kept by its own prologue. */
static void __cdecl IvBridgeAer(void *Aep, void *Ilb)
{
    IvIlb = (IV_ILB *)Ilb;
    IvAerBody((IV_AEP *)Aep);
}

#if defined(RDCUMS_WD_BOOT)
static const RDCUMS_IB_BOOT *IvBoot;

static void RDCUMS_IB_CALL IvInstallBoot(const RDCUMS_IB_BOOT *Boot)
{
    if (IvHost == RDCUMS_IB_HOST_NTKERN && Boot != NULL &&
        Boot->Entry != NULL && Boot->Attach != NULL && Boot->Hold != NULL && Boot->Idle != NULL && Boot->Publish != NULL) {
        IvBoot = Boot;
    }
}

static const RDCUMS_IB_BOOT_SIDE IvBootSide = {
    { RDCUMS_IB_MAGIC, RDCUMS_IB_VERSION, sizeof(RDCUMS_IB_BOOT_SIDE), IvBridgeAer },
    IvInstallBoot
};
#endif

static const RDCUMS_IB_SIDE IvBridge = {
    RDCUMS_IB_MAGIC, RDCUMS_IB_VERSION, sizeof(RDCUMS_IB_SIDE), IvBridgeAer
};

/* Under WINWDM.386, the bridge's answer written as a binary value in the
   hardware key of the front end device Fe's devnode, the parent of each
   child's, before a child is reported (question 1122): 0 once written. */
static int IvPublish(PVOID Fe)
{
    RDCUMS_IB_VALUE v;
    UNICODE_STRING name;
    HANDLE key;
    NTSTATUS s;

    s = IoOpenDeviceRegistryKey((PDEVICE_OBJECT)RdcuMsWdPdo(Fe), PLUGPLAY_REGKEY_DEVICE, KEY_ALL_ACCESS, &key);
    if (!NT_SUCCESS(s)) {
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsiv: the side's value not written (%08lx)\n", (unsigned long)s);
        return 1;
    }
    RdcuMsIbValue(&IvBridge, &v);
    name.Buffer = IvValueName;
    name.Length = (USHORT)(sizeof(IvValueName) - sizeof(WCHAR));
    name.MaximumLength = (USHORT)sizeof(IvValueName);
    s = ZwSetValueKey(key, &name, 0, REG_BINARY, &v, sizeof(v));
    (void)ZwClose(key);
    if (!NT_SUCCESS(s)) {
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsiv: the side's value not written (%08lx)\n", (unsigned long)s);
        return 1;
    }
    return 0;
}

static void __cdecl IvRequestBody(void *Packet)
{
    IV_IOP *P = (IV_IOP *)Packet;
    IV_DCB *d = (IV_DCB *)P->PhysicalDcb;
    IV_CD *cd = (IV_CD *)P->CalldownPtr;
    RDCUMS_IS_IO *io = (RDCUMS_IS_IO *)((UCHAR *)P + cd->ExpanOff);
    IV_IOR *r = &P->Ior;

    IV_P("ior-entry iop=%08lx dcb=%08lx cd=%08lx expanoff=%lu", P, d, cd, cd->ExpanOff);
    RtlZeroMemory(io, sizeof(*io));
    io->Iop = P;
    io->Rec = (RDCUMS_IS_REC *)d->PortSpecific;
    io->Ior.Func = r->Func;
    io->Ior.Flags = r->Flags;
    io->Ior.StartLow = r->StartAddr[0];
    io->Ior.StartHigh = r->StartAddr[1];
    io->Ior.Count = r->XferCount;
    io->Ior.Buffer = (void *)r->BufferPtr;
    if ((r->Flags & RDCUMS_IP_F_SRB_VALID) != 0 && P->Srb != 0 && d->DeviceType == IV_DCB_TYPE_CDROM) {
        IV_SRB *s = (IV_SRB *)P->Srb;
        io->HasSrb = 1;
        io->Srb.Function = s->Function;
        io->Srb.CdbLength = s->CdbLength;
        io->Srb.QueueAction = s->QueueAction;
        io->Srb.SenseInfoBufferLength = s->SenseLength;
        io->Srb.SrbFlags = s->Flags;
        io->Srb.DataTransferLength = s->DataLength;
        io->Srb.TimeOutValue = s->Timeout;
        io->Srb.Cdb = s->Cdb;
        io->Srb.HasData = s->DataLength != 0 && (s->DataBuffer != 0 || r->BufferPtr != 0);
        io->Srb.HasSense = s->SenseBuffer != 0;
        io->SrbData = (unsigned char *)s->DataBuffer;
    }
    IV_P("ior func=%lu flags=%08lx start=%08lx count=%lu", r->Func, r->Flags, r->StartAddr[0], r->XferCount);
    IV_P("ior-mem buf=%08lx sgd=%08lx nsgd=%lu starthi=%08lx", r->BufferPtr, r->SgdLinPhys, r->NumSgds,
         r->StartAddr[1]);
    IV_P("ior-iop iop=%08lx dcb=%08lx expanoff=%lu rec=%08lx", P, d, cd->ExpanOff, d->PortSpecific);
#ifdef RDCUMS_PROBE
    if (io->HasSrb) {
        IV_SRB *ps = (IV_SRB *)P->Srb;
        IV_P("srb op=%02lx cdblen=%lu len=%lu flags=%08lx", ps->Cdb[0], ps->CdbLength, ps->DataLength, ps->Flags);
        IV_P("srb-mem data=%08lx sense=%08lx senselen=%lu func=%lu", ps->DataBuffer, ps->SenseBuffer,
             ps->SenseLength, ps->Function);
    }
#endif
#ifdef RDCUCL_LOG_E9
    if (IvHost == RDCUMS_IB_HOST_NTKERN
#ifdef RDCU_IOS_PERF
        && RdcuIoPerfActive()
#endif
       ) {
        const IV_DCB *original = P->OriginalDcb != 0 ? (const IV_DCB *)P->OriginalDcb : d;
        unsigned int shift = original->ApparentBlkShift;

        io->IngressBlock = shift >= 9 && shift <= 12 ? 1UL << shift : d->ActualBlkSize;
        io->IngressMax = d->MaxXferLen;
        io->IngressSg = d->MaxSgElements;
        io->IngressDemands = original->DmdFlags;
    }
#endif
    IV_CTX("req");
    RdcuMsIsRequest(io);
}

static __declspec(naked) void IvRequestEntry(void)
{
    _asm {
        cld
#ifdef RDCUMS_PROBE
        /* the probe build alone: "@" on port 0xE9 before anything of the
           IOP is touched, so a request that faults in the body still shows */
        push eax
        mov al, 40h
        out 0E9h, al
        pop eax
#endif
        push dword ptr [esp + 4]
        call IvRequestBody
        add esp, 4
        ret
    }
}

/* Native IOS can publish with IF clear. Keep each gate transition
   indivisible on its single processor and restore the caller's IF. */
static ULONG IvDisableInterrupts(void)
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

static void IvRestoreInterrupts(ULONG flags)
{
    _asm {
        push flags
        popfd
    }
}

static void IvQueueRelay(void)
{
#ifdef RDCU_IOS_PERF
    if (KeInsertQueueDpc(&IvKickDpc, NULL, NULL)) {
        RdcuIoPerfEvent(RDCU_IP_RELAY);
    }
#else
    (void)KeInsertQueueDpc(&IvKickDpc, NULL, NULL);
#endif
}

#ifdef RDCU_IOTR
static RDCU_IOTICK IvPauseAt;
#endif

/* DISPATCH_LEVEL, the turn owned: the native gate entered, or any turn
   of the WINWDM route. The gate's end decides the next wake. */
static void IvTurn(int native, int timer, ULONG kind)
{
    LARGE_INTEGER due;
    int more, next;
#if defined(RDCU_IOTR) && !defined(RDCU_IOS_PERF)
    LONG depth;
#endif

#ifdef RDCU_IOTR
#ifndef RDCU_IOS_PERF
    depth = RdcuIoTrDepth();
#endif
    if (timer && IvPauseAt != 0) {
        RdcuIoTrContinue(IvPauseAt, RdcuIoTrNow());
        IvPauseAt = 0;
    }
#endif
    IV_CTX("dpc");
#ifdef RDCU_IP_PREAMBLE
    more = RdcuMsIsTimedDpc(kind);
#else
    (void)kind;
    more = RdcuMsIsDpc();
#endif
    if (native) {
        ULONG flags = IvDisableInterrupts();

        next = RdcuMsDkEnd(&IvDpcGate, more);
        IvRestoreInterrupts(flags);
    } else {
        next = more ? RDCUMS_DK_RELAY : RDCUMS_DK_IDLE;
    }
    if (next == RDCUMS_DK_TIMER) {
        due.QuadPart = -10000; /* let other dispatch and work run */
#ifdef RDCU_IOS_PERF
        RdcuIoPerfEvent(RDCU_IP_ARM);
        IvPauseAt = RdcuIoTrNow();
#elif defined(RDCU_IOTR)
        {
            LONG after = RdcuIoTrDepth();

            if (depth <= 1 && after <= 1 && (depth == 1 || after == 1)) {
                IvPauseAt = RdcuIoTrNow();
            }
        }
#endif
        (void)KeSetTimer(&IvContinueTimer, due, &IvContinueDpc);
    } else if (next == RDCUMS_DK_RELAY) {
        IvQueueRelay();
    }
}

static VOID IvDpcRoutine(PKDPC Dpc, PVOID Ctx, PVOID A1, PVOID A2)
{
    int native = IvHost == RDCUMS_IB_HOST_NTKERN;
    int timer = Dpc == &IvContinueDpc;

    (void)Ctx;
    (void)A1;
    (void)A2;
#ifdef RDCU_IOS_PERF
    RdcuIoPerfEvent(RDCU_IP_IOS);
    if (timer) {
        RdcuIoPerfEvent(RDCU_IP_EXPIRE);
    }
#endif
    if (native) {
        ULONG flags = IvDisableInterrupts();
        int entered = RdcuMsDkBegin(&IvDpcGate, timer);

        IvRestoreInterrupts(flags);
        if (!entered) {
            return;
        }
    }
    IvTurn(native, timer, RDCU_IP_PRE_DPC);
}

/* Default 0 until a real-machine reading shows a non-zero direct= count
   and identifies the contexts that make accepted requests. In mode 1,
   only callers outside our code can be accepted, so our lock ordering
   cannot guard the turn's other locks. Mode 2's raise with interrupts
   masked is unproven on Windows 98. */
#ifndef RDCU_IV_DIRECT
#define RDCU_IV_DIRECT 0
#endif
#if RDCU_IV_DIRECT < 0 || RDCU_IV_DIRECT > 2
#error Invalid RDCU_IV_DIRECT
#endif

/* The owner uses the calldown's budgets and exit handshake so a
   publisher inside the turn can only owe another wake. */
static int IvTryTurn(int Raise, int Completion, ULONG Top)
{
    KIRQL previous;
    KIRQL current;
    ULONG flags;

#ifdef RDCU_IP_STACK
    RDCU_IP_STACK_SCOPE stack;

    if (Completion) {
        RDCU_IP_READ_ESP(Top);
    }
#else
    (void)Top;
#endif
    if (IvHost != RDCUMS_IB_HOST_NTKERN) {
        return 0;
    }
    current = KeGetCurrentIrql();
    if (current > DISPATCH_LEVEL || (!Raise && current != DISPATCH_LEVEL)) {
        return 0;
    }
    /* Native IOS can publish with IF clear. A whole turn needs interrupts. */
    flags = IvDisableInterrupts();
    if ((flags & 0x200) == 0 || IvLockOwned != 0 || !RdcuMsDkInline(&IvDpcGate)) {
        IvRestoreInterrupts(flags);
        return 0;
    }

    /* Raising does not dispatch DPCs. Keep interrupts masked until the
       owner runs at DISPATCH_LEVEL so it cannot be descheduled here. */
    previous = DISPATCH_LEVEL;
    if (current < DISPATCH_LEVEL) {
        KeRaiseIrql(DISPATCH_LEVEL, &previous);
    }
    IvRestoreInterrupts(flags);
#ifdef RDCU_IOS_PERF
    RdcuIoPerfEvent(Completion ? RDCU_IP_INLINE : RDCU_IP_DIRECT);
#else
    (void)Completion;
#endif
#ifdef RDCU_IP_STACK
    RdcuIoPerfStackBegin(&stack, Completion ? RDCU_IP_STACK_INLINETURN : RDCU_IP_STACK_DIRECT, Top);
#endif
    IvTurn(1, 0, Completion ? RDCU_IP_PRE_INLINE : RDCU_IP_PRE_DIRECT);
#ifdef RDCU_IP_STACK
    RdcuIoPerfStackEnd(&stack);
#endif
    if (previous < DISPATCH_LEVEL) {
        KeLowerIrql(previous);
    }
    return 1;
}

/* A work-context completion (a drain) keeps the queued calldown.
   IvTryTurn also refuses the inline turn with interrupts off or
   the side lock owned. */
static int IvInline(void)
{
    return IvTryTurn(0, 1, 0);
}

/* Publication protects the acceptance stamp and insertion separately.
   Lowering IRQL can dispatch other DPCs after the IOP is visible. */
static int IvDirect(ULONG Top)
{
#if RDCU_IV_DIRECT == 0
    (void)Top;
    return 0;
#else
    return IvTryTurn(RDCU_IV_DIRECT == 2, 0, Top);
#endif
}

/* The relay runs after the exiting calldown returns. If the calldown
   exhausted its budget, the continuation DPC already owns its wake. */
static VOID IvKickRoutine(PKDPC Dpc, PVOID Ctx, PVOID A1, PVOID A2)
{
    (void)Dpc;
    (void)Ctx;
    (void)A1;
    (void)A2;
#ifdef RDCU_IOS_PERF
    RdcuIoPerfEvent(RDCU_IP_RELAY_RUN);
#endif
    if (IvHost != RDCUMS_IB_HOST_NTKERN || IvDpcGate.Pending) {
#ifdef RDCU_IOS_PERF
        if (KeInsertQueueDpc(&IvDpc, NULL, NULL)) {
            RdcuIoPerfEvent(RDCU_IP_KICK);
        }
#else
        (void)KeInsertQueueDpc(&IvDpc, NULL, NULL);
#endif
    }
}

/* DISPATCH_LEVEL, no side lock held. The IOS holding device keeps
   the code and the one-shot timer resident even for stale invocations. */
static VOID IvWatchdogRoutine(PKDPC Dpc, PVOID Ctx, PVOID A1, PVOID A2)
{
    (void)Dpc;
    (void)Ctx;
    (void)A1;
    (void)A2;
    RdcuMsIsWatchdog();
}

/* DPC or work, side lock held. KeCancelTimer may leave the DPC queued,
   so the callback always consults current ownership and time. */
static void IvWatchdogProgram(unsigned long Ms, RDCU_IOT_TIMER_STAMPS *Timer)
{
    LARGE_INTEGER due;

#ifndef RDCU_IP_PREAMBLE
    (void)Timer;
#endif
    if (Ms == 0) {
        (void)KeCancelTimer(&IvWatchdogTimer);
    } else {
        due.QuadPart = -(LONGLONG)Ms * 10000;
#ifdef RDCU_IP_PREAMBLE
        if (Timer != 0) {
            Timer->Start = RdcuIoTrNow();
        }
#endif
        (void)KeSetTimer(&IvWatchdogTimer, due, &IvWatchdogDpc);
#ifdef RDCU_IP_PREAMBLE
        if (Timer != 0) {
            Timer->End = RdcuIoTrNow();
        }
#endif
    }
}

/* ------------------------------------------------------------------ */
/* The environment                                                    */
/* ------------------------------------------------------------------ */

/* Count the acquire and release windows as well as the held lock. */
static void IvLockFn(void)
{
    (void)InterlockedIncrement((PLONG)&IvLockOwned);
    KeAcquireSpinLock(&IvLock, &IvIrql);
}

static void IvUnlockFn(void)
{
    KeReleaseSpinLock(&IvLock, IvIrql);
    (void)InterlockedDecrement((PLONG)&IvLockOwned);
}

/* IOS ingress, DPC or work, with or without the side lock. */
static unsigned long IvNow(void)
{
    /* IsReq passes the acceptance stamp and deadline to the engine.
       IsTimedLeft, the watchdog and MuLeft need the same clock as IvPush.
       IsFinish age, IsAsyncComplete queue stamps and engine AgedMs/FinalMs
       tolerate equal samples and quantize by one tick. The watchdog
       re-arms for the remaining time when it wakes before the cutoff. */
#ifdef RDCU_CLOCK_TICKS
    return RdcuClClockMs();
#else
    return (ULONG)(KeQueryInterruptTime() / 10000);
#endif
}

#ifndef RDCU_IV_PUBLISH_MODE
#if defined(RDCU_IV_PUBLISH_RAISE_IRQL) && !RDCU_IV_PUBLISH_RAISE_IRQL
#define RDCU_IV_PUBLISH_MODE 0
#else
#define RDCU_IV_PUBLISH_MODE 2
#endif
#endif
#if RDCU_IV_PUBLISH_MODE < 0 || RDCU_IV_PUBLISH_MODE > 2
#error Invalid RDCU_IV_PUBLISH_MODE
#endif

static void IvPush(RDCUMS_IS_IO *Io, int Stopped, int Timed)
{
    PLIST_ENTRY head = Stopped ? &IvStoppedIngress : (PLIST_ENTRY)Io->Rec->Ingress;
    if (Timed && !Stopped) {
#if RDCU_IV_PUBLISH_MODE == 1
        KIRQL previous = DISPATCH_LEVEL;

        /* Keep the clock read and publication in one nonpreemptible turn. */
        if (KeGetCurrentIrql() < DISPATCH_LEVEL) {
            KeRaiseIrql(DISPATCH_LEVEL, &previous);
        }
#elif RDCU_IV_PUBLISH_MODE == 2
        /* Avoid an IRQL transition that could dispatch DPCs here. */
        ULONG flags = IvDisableInterrupts();
#endif
        Io->AcceptedMs = IvNow();
        ExInterlockedInsertTailList(head, (PLIST_ENTRY)Io->Link, &IvIngressLock);
#if RDCU_IV_PUBLISH_MODE == 1
        if (previous < DISPATCH_LEVEL) {
            KeLowerIrql(previous);
        }
#elif RDCU_IV_PUBLISH_MODE == 2
        IvRestoreInterrupts(flags);
#endif
    } else {
        ExInterlockedInsertTailList(head, (PLIST_ENTRY)Io->Link, &IvIngressLock);
    }
}
static RDCUMS_IS_IO *IvPop(RDCUMS_IS_REC *Rec)
{
    PLIST_ENTRY head = Rec != NULL ? (PLIST_ENTRY)Rec->Ingress : &IvStoppedIngress;

    return (RDCUMS_IS_IO *)ExInterlockedRemoveHeadList(head, &IvIngressLock);
}
static void IvPublishWake(int Raw)
{
    if (IvHost == RDCUMS_IB_HOST_NTKERN) {
        ULONG flags = IvDisableInterrupts();
        int publish = RdcuMsDkPublish(&IvDpcGate, Raw);

        IvRestoreInterrupts(flags);
        if (!publish) {
            return;
        }
        if (KeInsertQueueDpc(&IvDpc, NULL, NULL)) {
#ifdef RDCU_IOS_PERF
            RdcuIoPerfEvent(RDCU_IP_KICK);
#endif
            return;
        }
    }
    IvQueueRelay();
}
static void IvKick(void) { IvPublishWake(0); }
static void IvKickRaw(void) { IvPublishWake(1); }
static void IvScanRaw(void)
{
    ULONG flags = IvDisableInterrupts();

    RdcuMsDkScanRaw(&IvDpcGate);
    IvRestoreInterrupts(flags);
}
static long IvInc(long *P) { return InterlockedIncrement((PLONG)P); }
static long IvDec(long *P) { return InterlockedDecrement((PLONG)P); }
static void *IvAlloc(unsigned long Bytes) { return ExAllocatePoolWithTag(NonPagedPool, Bytes, IV_TAG); }
static void IvFree(void *P) { ExFreePool(P); }
/* PASSIVE_LEVEL, the side's lock not held. */
static void IvRetryPause(unsigned long Ms)
{
    LARGE_INTEGER t;

    t.QuadPart = -(LONGLONG)Ms * 10000;
    (void)KeWaitForSingleObject(&IvNever, Executive, KernelMode, FALSE, &t);
}

static void IvPause(void)
{
    IvRetryPause(1UL);
}

/* Read the associated letters as IOS does before destroying the DCBs.
   All the fields used below belong to DCB_COMMON. */
static unsigned long IvDrives(const void *Dcb)
{
    const IV_DCB *d = (const IV_DCB *)Dcb;
    unsigned long mask = 0;

    do {
        if (d->CAssoc != 0 && d->DriveLttrEquiv < 26U) {
            mask |= 1UL << d->DriveLttrEquiv;
        }
        d = (const IV_DCB *)d->NextLogicalDcb;
    } while (d != NULL);
    return mask;
}

/* IFSMGR.INC service 4Fh, IFS.H device 40h. IOS uses this non-forced
   query from CONFIG_TEST (record 0084). The caller removes the DWORD. */
static long IvQueryVolume(unsigned int Drive)
{
    long result;

    _asm {
        push ebp
        push ebx
        push esi
        push edi
        push Drive
        int 20h
        _emit 0x4F
        _emit 0x00
        _emit 0x40
        _emit 0x00
        add esp, 4
        pop edi
        pop esi
        pop ebx
        pop ebp
        mov result, eax
    }
    return result;
}

/* DISPATCH_LEVEL or below, the side's lock held and the IOP owned. */
static void IvRearm(void *Iop)
{
    IV_IOP *p = (IV_IOP *)Iop;

    p->Timer = p->TimerOrig;
}

/* PASSIVE_LEVEL, the side's lock not held on entry. The IOS holding
   device keeps the image resident for this work item. */
static VOID IvRefill(PVOID Context)
{
#if defined(RDCU_IOTR) && defined(RDCUCL_LOG_E9)
    RDCU_IOTICK start = RdcuIoTrNow();
#endif
    (void)Context;
    RdcuMsIsWork();
#if defined(RDCU_IOTR) && defined(RDCUCL_LOG_E9)
    RdcuIoTrTurn(RDCU_IOT_REPLENISH, start, 1, 0, 0, 0);
#endif
}

/* DISPATCH_LEVEL or below, the side's lock held. */
static void IvQueueWork(void)
{
    ExQueueWorkItem(&IvRefillWork, DelayedWorkQueue);
}

/* A DDB for a devnode, its devnode field the devnode's, as WINUSB 1.4-pre's
   aer_initialize fills its DDB (winpdr.c 313-314). */
static void *IvCreateDdb(unsigned long DevNode)
{
    IV_ISP_DDB c;

    RtlZeroMemory(&c, sizeof(c));
    c.Hdr.Func = IV_ISP_CREATE_DDB;
    c.Size = (USHORT)sizeof(IV_DDB);
    (void)IvIsp(&c);
    IV_P("isp create-ddb result=%lu ptr=%08lx devnode=%08lx", c.Hdr.Result, c.Ptr, DevNode, 0);
    if (c.Hdr.Result != 0 || c.Ptr == 0) {
        return NULL;
    }
    ((IV_DDB *)c.Ptr)->DevnodePtr = DevNode;
    return (void *)c.Ptr;
}

/* The inquiry DCB of AEP_DEVICE_INQUIRY filled as winpdr.c's aer_inquiry
   fills it: the I/O Supervisor's unit number (DCB_unit_on_ctl) kept, the
   target id its number; the I/O Supervisor makes the DCB from it. */
static void IvFillDcb(void *Dcb, const RDCUMS_IP_DCB *F, RDCUMS_IS_REC *Rec)
{
    IV_DCB *d = (IV_DCB *)Dcb;

    d->DeviceType = F->DeviceType;
    d->BusType = F->BusType;
    d->DeviceFlags |= F->DeviceFlags;
    d->DmdFlags |= F->DmdFlags;
    d->ActualSectorCnt[0] = F->SectorsLow;
    d->ActualSectorCnt[1] = F->SectorsHigh;
    d->ActualBlkSize = F->BlockSize;
    d->ActualHeadCnt = F->Heads;
    d->ActualSpt = F->SectorsPerTrack;
    d->ActualCylCnt = F->Cylinders;
    d->MaxXferLen = F->MaxXfer;
    d->MaxSgElements = F->MaxSg;
    d->ScsiTargetId = d->UnitOnCtl;
    d->ScsiLun = 0;
    d->InquiryFlags[0] = F->InquiryFlags[0];
    d->InquiryFlags[1] = F->InquiryFlags[1];
    RtlCopyMemory(d->VendorId, F->Vendor, 8);
    RtlCopyMemory(d->ProductId, F->Product, 16);
    RtlCopyMemory(d->RevLevel, F->Revision, 4);
    RtlCopyMemory(d->PortName, IvPortName, 8);
    d->PortSpecific = (ULONG)Rec;
#if defined(RDCUMS_WD_BOOT)
    {
        const RDCU_MSBV_MATCH *match = RdcuMsWdBootMatch(Rec);

        if (match != NULL) {
            d->DeviceFlags = (d->DeviceFlags | RDCUMS_IP_DEV_INT13 | RDCUMS_IP_DEV_PHYSICAL) &
                             ~RDCUMS_IP_DEV_REMOVABLE;
            d->BddFlags = d->DeviceFlags;
            d->DmdFlags |= RDCUMS_IP_DMD_PHYSICAL | RDCUMS_IP_DMD_PROT_MODE;
            d->BddInt13 = (UCHAR)match->Bios;
            d->UnitNumber = (UCHAR)match->Bios;
            d->InquiryFlags[1] &= ~0x80U;
        }
    }
#endif
    IV_P("dcb-fill dcb=%08lx type=%lu blk=%lu sectors=%08lx", d, F->DeviceType, F->BlockSize, F->SectorsLow);
    IV_P("dcb-fill2 sectorshi=%08lx maxxfer=%lu devflags=%08lx dmd=%08lx", F->SectorsHigh, F->MaxXfer,
         d->DeviceFlags, d->DmdFlags);
}

static void IvSizeDcb(void *Dcb, unsigned long Low, unsigned long High, int Writeable)
{
    IV_DCB *d = (IV_DCB *)Dcb;

    d->ActualSectorCnt[0] = Low;
    d->ActualSectorCnt[1] = High;
    if (d->DeviceType != IV_DCB_TYPE_CDROM) {
        if (Writeable) {
            d->DeviceFlags |= RDCUMS_IP_DEV_WRITEABLE;
        } else {
            d->DeviceFlags &= ~RDCUMS_IP_DEV_WRITEABLE;
        }
    }
}

/* Whether a DCB's calldown list holds the side's request routine (DCB_ptr_cd
   and each entry's DCB_cd_next; DCB.H allows ten layers, sixteen read). */
static int IvHolds(const IV_DCB *D)
{
    const IV_CD *cd = (const IV_CD *)D->PtrCd;
    int n;

    for (n = 0; cd != NULL && n < 16; n++) {
        if (cd->IoAddress == (PVOID)IvRequestEntry
#if defined(RDCUMS_WD_BOOT)
            || (IvBoot != NULL && cd->IoAddress == (PVOID)IvBoot->Entry)
#endif
            ) {
            return 1;
        }
        cd = (const IV_CD *)cd->Next;
    }
    return 0;
}

/* The calldown inserted with the event's DDB and load group (winpdr.c's
   aer_config passes AEP_lgn; the port driver's group where it says 0). */
static int IvInsert(void *Dcb, void *Ddb, unsigned int Lgn)
{
    IV_ISP_CALLDOWN c;

    if (IvHolds((IV_DCB *)Dcb)) {
        IV_P("isp insert-calldown held dcb=%08lx", Dcb, 0, 0, 0);
        return 0;
    }
    RtlZeroMemory(&c, sizeof(c));
    c.Hdr.Func = IV_ISP_INSERT_CALLDOWN;
    c.Dcb = (ULONG)Dcb;
    c.Req = (PVOID)IvRequestEntry;
#if defined(RDCUMS_WD_BOOT)
    {
        RDCUMS_IS_REC *rec = (RDCUMS_IS_REC *)((IV_DCB *)Dcb)->PortSpecific;

        if (rec != NULL && RdcuMsWdBootMatch(rec) != NULL) {
            if (!RdcuMsWdBootDcb(rec, IvBoot)) {
                return 1;
            }
            IvBoot->Attach(Dcb, IvRequestBody);
            c.Req = (PVOID)IvBoot->Entry;
        }
    }
#endif
    c.Ddb = (ULONG)Ddb;
    c.ExpanLen = (USHORT)sizeof(RDCUMS_IS_IO);
    c.Flags = RDCUMS_IP_DMD_PHYSICAL | RDCUMS_IP_DMD_PROT_MODE;
    if (((IV_DCB *)Dcb)->ActualBlkSize == 4096) {
        c.Flags |= RDCUMS_IP_DMD_NOT_512;
    }
    c.Lgn = (UCHAR)(Lgn != 0 ? Lgn : IV_LGN_MISC_PD);
    (void)IvIsp(&c);
    IV_P("isp insert-calldown result=%lu dcb=%08lx ddb=%08lx lgn=%lx", c.Hdr.Result, Dcb, Ddb, c.Lgn);
    return c.Hdr.Result != 0;
}

/* The probe build alone: a DCB's fields the I/O Supervisor keeps, and its
   calldown list, each entry's load group and whether it is the side's. */
#ifdef RDCUMS_PROBE
static void IvProbeDcb(const IV_DCB *D)
{
    const IV_CD *cd = (const IV_CD *)D->PtrCd;
    int n;

    IV_P("dcb-state dcb=%08lx flags2=%08lx dmd=%08lx freeze=%lu", D, D->DeviceFlags2, D->DmdFlags, D->QueueFreeze);
    IV_P("dcb-state2 devnode=%08lx int13=%02lx bddflags=%08lx apparent=%08lx", D->DevNode, D->BddInt13, D->BddFlags,
         D->ApparentSectorCnt[0]);
    IV_P("dcb-state3 apblk=%lu shift=%lu tsd=%04lx expan=%lu", D->ApparentBlkSize, D->ApparentBlkShift, D->TsdFlags,
         D->ExpansionLength);
    for (n = 0; cd != NULL && n < 16; n++) {
        IV_P("dcb-cd lgn=%02lx flags=%08lx ours=%lu ddb=%08lx", cd->Lgn, cd->Flags,
             cd->IoAddress == (PVOID)IvRequestEntry, cd->Ddb);
        cd = (const IV_CD *)cd->Next;
    }
}
#else
#define IvProbeDcb(d) ((void)0)
#endif

/* A physical DCB of the real mode mapper of the unit's size (record 0034,
   section 2.8); the fields past DCB_COMMON read only for a physical DCB. */
static int IvBiosDisk(const RDCUMS_UNIT_INFO *U)
{
    IV_ISP_FND g;
    ULONG cur = 0;
    int n;

    for (n = 0; n < 64; n++) {
        IV_DCB *d;

        RtlZeroMemory(&g, sizeof(g));
        g.Hdr.Func = IV_ISP_GET_FIRST_NEXT;
        g.Offset = cur;
        g.Type = 0xFF;
        if (IvIsp(&g) != 0 || g.Found == 0) {
            IV_P("bios-walk end after=%lu result=%lu", n, g.Hdr.Result, 0, 0);
            return 0;
        }
        cur = g.Found;
        d = (IV_DCB *)cur;
        IV_P("bios-walk dcb=%08lx flags=%08lx type=%lu letter=%lu", d, d->DeviceFlags, d->DeviceType,
             d->DriveLttrEquiv);
        if ((d->DeviceFlags & RDCUMS_IP_DEV_PHYSICAL) == 0) {
            continue;
        }
        IV_P("bios-walk-phys int13=%02lx sectors=%08lx sectorshi=%08lx blk=%lu", d->BddInt13, d->ActualSectorCnt[0],
             d->ActualSectorCnt[1], d->ActualBlkSize);
        IV_P("bios-walk-geom heads=%lu spt=%lu cyls=%lu apparent=%08lx", d->ActualHeadCnt, d->ActualSpt,
             d->ActualCylCnt, d->ApparentSectorCnt[0]);
        if (RdcuMsIpBiosMatch(d->DeviceFlags, d->BddInt13, d->ActualSectorCnt[0], d->ActualSectorCnt[1],
                              d->ActualBlkSize, d->ActualHeadCnt, d->ActualSpt, U)) {
            IV_P("bios-match dcb=%08lx", d, 0, 0, 0);
            return 1;
        }
    }
    return 0;
}

/* Io's answer into its IOP, then the IOP's callback: the next entry down
   the callback table, as winpdr.c's pdr_request completes. */
static void IvDone(RDCUMS_IS_IO *Io)
{
    IV_IOP *p = (IV_IOP *)Io->Iop;
    ULONG *cb;
#ifdef RDCU_IOTR
    RDCU_IOTICK start, scatterEnd;
#endif

    p->Ior.Status = (USHORT)Io->IorStatus;
#ifdef RDCUCL_LOG_E9
    if (Io->IorStatus >= 0x10U) {
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsis: unit %lu: IOP status %02lx\n",
                   (unsigned long)Io->Rec->Number, (unsigned long)Io->IorStatus);
    }
#endif
    if (Io->HasSrb && p->Srb != 0) {
        IV_SRB *s = (IV_SRB *)p->Srb;
        s->SrbStatus = Io->Answer.SrbStatus;
        s->ScsiStatus = Io->Answer.ScsiStatus;
        s->DataLength = Io->Answer.DataTransferLength;
        s->SenseLength = Io->Answer.SenseInfoBufferLength;
        if (Io->Answer.SenseCopy != 0 && s->SenseBuffer != 0) {
            RtlCopyMemory((void *)s->SenseBuffer, Io->Sense, Io->Answer.SenseCopy);
        }
    }
#if defined(RDCUMS_WD_BOOT)
    if ((Io->IorStatus == RDCUMS_IP_S_SUCCESS || Io->IorStatus == RDCUMS_IP_S_RETRIED) &&
        Io->Cur.Done != 0 &&
        (p->Ior.Func == RDCUMS_IP_READ || p->Ior.Func == RDCUMS_IP_WRITE) &&
        p->OriginalDcb != 0 && p->OriginalDcb != p->PhysicalDcb) {
        const RDCU_MSBV_MATCH *match = RdcuMsWdBootMatch(Io->Rec);
        const IV_DCB *physical = (const IV_DCB *)p->PhysicalDcb;
        const IV_DCB *logical = (const IV_DCB *)p->OriginalDcb;

        if (match != NULL && physical != NULL &&
            physical == (Io->Rec->Dcb != NULL ? Io->Rec->Dcb : Io->Rec->InqDcb) &&
            (physical->DeviceFlags & (RDCUMS_IP_DEV_INT13 | RDCUMS_IP_DEV_PHYSICAL |
                                      RDCUMS_IP_DEV_REMOVABLE)) ==
                                     (RDCUMS_IP_DEV_INT13 | RDCUMS_IP_DEV_PHYSICAL) &&
            (physical->BddFlags & RDCUMS_IP_DEV_INT13) != 0 &&
            (physical->DmdFlags & (RDCUMS_IP_DMD_PHYSICAL | RDCUMS_IP_DMD_PROT_MODE)) ==
                                  (RDCUMS_IP_DMD_PHYSICAL | RDCUMS_IP_DMD_PROT_MODE) &&
            physical->BddInt13 == match->Bios && physical->UnitNumber == match->Bios &&
            (logical->DeviceFlags & (RDCUMS_IP_DEV_LOGICAL | RDCUMS_IP_DEV_PHYSICAL)) ==
                                    RDCUMS_IP_DEV_LOGICAL) {
            RdcuMsWdBootVolume(Io->Rec, physical, logical, (const void *)logical->PhysicalDcb,
                               logical->DriveLttrEquiv, p->Ior.VolDesigntr, logical->PartitionStart);
        }
    }
#endif
    p->CallbackPtr -= 8;
    cb = (ULONG *)p->CallbackPtr;
    IV_P("done iop=%08lx func=%lu status=%lu srbst=%lu", p, p->Ior.Func, Io->IorStatus,
         Io->HasSrb ? Io->Answer.SrbStatus : 0);
    IV_CTX("done");
#ifdef RDCU_IOTR
    start = Io->TraceAccepted != 0 ? RdcuIoTrNow() : 0;
    scatterEnd = Io->TraceScatterEnd;
#endif
    IvCall1(cb[0], p);
#ifdef RDCU_IOTR
    if (start != 0) {
        RdcuIoTrSpan(RDCU_IOT_CALLBACK, start, RdcuIoTrNow());
        RdcuIoTrSpan(RDCU_IOT_DELIVERY, scatterEnd, start);
    }
#endif
    IV_P("done-back iop=%08lx", p, 0, 0, 0);
}

static void IvLog(const char *What, unsigned long A, unsigned long B)
{
    RdcuClUtLog(RDCUCL_UT_INFO, What, A, B);
}

#ifdef RDCUMS_PROBE
/* VMM_GetSystemInitState (00010111h, the 98 DDK's VMM.H; EAX the state,
   SYSSTATE_*), for the inquiry's line of the probe build (design record
   0049, section 8, U2). */
static unsigned long IvInitState(void)
{
    ULONG state;

    _asm {
        push ebx
        push esi
        push edi
        int 20h
        _emit 0x11
        _emit 0x01
        _emit 0x01
        _emit 0x00
        mov state, eax
        pop edi
        pop esi
        pop ebx
    }
    return state;
}
#endif

static void IvTrace(const char *What, unsigned long A, unsigned long B)
{
#if defined(RDCUMS_PROBE) || defined(RDCUCL_LOG_E9)
    RdcuClUtLog(RDCUCL_UT_INFO, What, A, B);
#else
    (void)What;
    (void)A;
    (void)B;
#endif
}

/* ------------------------------------------------------------------ */
/* The children (section 2.12)                                        */
/* ------------------------------------------------------------------ */

#define IV_OWNER_MAX    32          /* children asked of NTKERN in one pass */

/* The record whose present child's devnode is DevNode, or NULL. A child's
   devnode is asked of NTKERN once it has one, outside the list's lock,
   the child's device object referenced meanwhile; in passes of at most
   IV_OWNER_MAX children by their numbers of the session, so that every
   child is asked whatever the list holds. Under WINWDM.386 (section 2.16,
   question 1121) a child is asked instead whether its driver key name is
   the devnode's Driver value, read once here; a child with no name yet is
   asked again at the next event. The side checks the record against its
   own list. Called in the I/O Supervisor's event context. */
static RDCUMS_IS_REC *IvOwner(ULONG DevNode)
{
    PDEVICE_OBJECT ask[IV_OWNER_MAX];
    RDCUMS_IS_REC *rec = NULL;
    IV_CHILD *c;
    KIRQL irql;
    ULONG from = 0;
    ULONG last;
    ULONG n;
    ULONG i;
    char driver[IV_NAME_MAX];
    ULONG driverLen = sizeof(driver);

    if (DevNode == 0) {
        return NULL;
    }
    if (IvHost == RDCUMS_IB_HOST_WINWDM &&
        (IvCmDriver(DevNode, driver, &driverLen) != 0 || driverLen > sizeof(driver))) {
        IV_P("owner devnode=%08lx no driver key", DevNode, 0, 0, 0);
        return NULL;
    }
    last = (ULONG)IvChildSeq;
    while (rec == NULL && from < last) {
        n = 0;
        KeAcquireSpinLock(&IvChildLock, &irql);
        for (c = IvChildren; c != NULL; c = c->Next) {
            if (c->DevNode == DevNode) {
                rec = c->Present ? c->Rec : NULL;
                break;
            }
            if (c->DevNode == 0 && c->Seq > from && c->Seq <= from + IV_OWNER_MAX) {
                ObReferenceObject(c->Self);
                ask[n++] = c->Self;
            }
        }
        KeReleaseSpinLock(&IvChildLock, irql);
        for (i = 0; i < n; i++) {
            ULONG dn = 0;

            if (rec == NULL) {
                if (IvHost == RDCUMS_IB_HOST_WINWDM) {
                    dn = IvSameDriver(ask[i], driver, driverLen) ? DevNode : 0;
                } else {
                    dn = IvDevNodeOf(ask[i]);
                }
            }

            if (dn != 0) {
                KeAcquireSpinLock(&IvChildLock, &irql);
                for (c = IvChildren; c != NULL && c->Self != ask[i]; c = c->Next) {
                }
                if (c != NULL) {
                    c->DevNode = dn;
                    if (dn == DevNode && c->Present) {
                        rec = c->Rec;
                    }
                }
                KeReleaseSpinLock(&IvChildLock, irql);
            }
            ObDereferenceObject(ask[i]);
        }
        from += IV_OWNER_MAX;
    }
    return rec;
}

/* A child off the list deleted, and its record told. */
static void IvDeleteChild(IV_CHILD *c)
{
    RDCUMS_IS_REC *rec = c->Rec;
    PDEVICE_OBJECT pdo = c->Self;

    IV_P("child-deleted pdo=%08lx rec=%08lx", pdo, rec, 0, 0);
    IoDeleteDevice(pdo);
    RdcuMsIsChildGone(rec);
}

/* The environment's Child: a named device object (\Device\RdcuMsU and a
   number of the session, as the VCOMM probe's child, which 98 SE and 98
   first edition enumerated: docs/testing/serial-vcomm-probe.md), on the
   list, and the front end's bus relations asked again. */
static int IvChildFn(RDCUMS_IS_REC *Rec, void *Fe, unsigned int Kind, unsigned int Number)
{
    static const WCHAR hex[] = L"0123456789ABCDEF";
    WCHAR buf[32];
    UNICODE_STRING name;
    PDEVICE_OBJECT pdo;
    IV_CHILD *c;
    NTSTATUS st;
    KIRQL irql;
    ULONG seq;
    ULONG n;
    int i;

    /* under WINWDM.386 the port driver file finds the side's table in the
       parent devnode's hardware key: written before any child of Fe can be
       reported, else no child (question 1122) */
    if (IvHost == RDCUMS_IB_HOST_WINWDM && IvPublish(Fe) != 0) {
        return 1;
    }
    seq = (ULONG)InterlockedIncrement((PLONG)&IvChildSeq);
    for (n = 0; IvChildPrefix[n] != 0; n++) {
        buf[n] = IvChildPrefix[n];
    }
    for (i = 28; i >= 0; i -= 4) {
        buf[n++] = hex[(seq >> i) & 15];
    }
    buf[n] = 0;
    name.Buffer = buf;
    name.Length = (USHORT)(n * sizeof(WCHAR));
    name.MaximumLength = (USHORT)((n + 1) * sizeof(WCHAR));
    st = IoCreateDevice(IvDriver, sizeof(IV_CHILD), &name, FILE_DEVICE_MASS_STORAGE, 0, FALSE, &pdo);
    IV_P("child pdo=%08lx status=%08lx rec=%08lx seq=%lu", NT_SUCCESS(st) ? pdo : NULL, st, Rec, seq);
    if (!NT_SUCCESS(st)) {
        return 1;
    }
    c = (IV_CHILD *)pdo->DeviceExtension;
    RtlZeroMemory(c, sizeof(*c));
    c->Self = pdo;
    c->Fe = Fe;
    c->Rec = Rec;
    c->Kind = (UCHAR)Kind;
    c->Number = (UCHAR)Number;
    c->Present = 1;
    c->Seq = seq;
    pdo->Flags &= ~DO_DEVICE_INITIALIZING;
    KeAcquireSpinLock(&IvChildLock, &irql);
    c->Next = IvChildren;
    IvChildren = c;
    KeReleaseSpinLock(&IvChildLock, irql);
    RdcuMsWdRescan(Fe);
    return 0;
}

/* The environment's Unchild: Rec's child left out of the bus relations
   from now on; deleted at once when the system never had it or has
   removed it, else at its removal (IvChildPnp) or its parent's (IvGone). */
static void IvUnchildFn(RDCUMS_IS_REC *Rec)
{
    IV_CHILD **at;
    IV_CHILD *c;
    KIRQL irql;
    PVOID fe = NULL;
    PDEVICE_OBJECT pdo = NULL;
    int del = 0;

    KeAcquireSpinLock(&IvChildLock, &irql);
    for (at = &IvChildren; (c = *at) != NULL && (c->Rec != Rec || !c->Present); at = &c->Next) {
    }
    if (c != NULL) {
        c->Present = 0;
        fe = c->Fe;
        pdo = c->Self;
        del = c->Removed || !c->Reported;
        if (del) {
            *at = c->Next;
        }
    }
    KeReleaseSpinLock(&IvChildLock, irql);
    if (c == NULL) {
        return;
    }
    /* c read after this only when this call took it off the list: one left
       on it may be deleted by its removal at any time */
    IV_P("child-gone pdo=%08lx deleted=%lu", pdo, del, 0, 0);
    if (del) {
        IvDeleteChild(c);
    } else {
        RdcuMsWdRescan(fe);
    }
}

/* The side table's Children: Fe's present children, each referenced for
   the front end's bus relations answer and marked reported. */
static unsigned long IvChildren9x(PVOID Fe, PVOID *Pdos, unsigned long Max)
{
    IV_CHILD *c;
    KIRQL irql;
    unsigned long n = 0;

    KeAcquireSpinLock(&IvChildLock, &irql);
    for (c = IvChildren; c != NULL && n < Max; c = c->Next) {
        if (c->Fe == Fe && c->Present) {
            ObReferenceObject(c->Self);
            c->Reported = 1;
            Pdos[n++] = c->Self;
        }
    }
    KeReleaseSpinLock(&IvChildLock, irql);
    IV_P("bus-relations fe=%08lx children=%lu", Fe, n, 0, 0);
    return n;
}

/* The side table's Gone: at the front end device's removal, its children
   that are left deleted (the system removes a parent's children before
   it). */
static void IvGone(PVOID Fe)
{
    IV_CHILD **at;
    IV_CHILD *c;
    IV_CHILD *gone = NULL;
    KIRQL irql;

    KeAcquireSpinLock(&IvChildLock, &irql);
    for (at = &IvChildren; (c = *at) != NULL;) {
        if (c->Fe == Fe) {
            *at = c->Next;
            c->Next = gone;
            gone = c;
            continue;
        }
        at = &c->Next;
    }
    KeReleaseSpinLock(&IvChildLock, irql);
    while (gone != NULL) {
        c = gone;
        gone = c->Next;
        IvDeleteChild(c);
    }
}

static NTSTATUS IvFinish(PIRP Irp, NTSTATUS St, ULONG_PTR Info)
{
    Irp->IoStatus.Status = St;
    Irp->IoStatus.Information = Info;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return St;
}

/* A child's Plug and Play request (section 2.12): its ids, its
   capabilities, itself as its target, the state changes answered, its
   removal; what it does not answer left as the request came. */
static NTSTATUS IvChildPnp(IV_CHILD *c, PIRP Irp)
{
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS st = Irp->IoStatus.Status;
    ULONG_PTR info = Irp->IoStatus.Information;
    PDEVICE_RELATIONS rel;
    PDEVICE_CAPABILITIES caps;
    unsigned short *id;
    unsigned int which;
    unsigned int n;
    KIRQL irql;
    int del;

    IV_P("child-pnp pdo=%08lx minor=%lu devnode=%08lx", c->Self, sl->MinorFunction, c->DevNode, 0);
#if defined(RDCUMS_WD_BOOT)
    if (RdcuMsWdBootKeep(c->Rec) &&
        (sl->MinorFunction == IRP_MN_STOP_DEVICE || sl->MinorFunction == IRP_MN_REMOVE_DEVICE)) {
        return IvFinish(Irp, STATUS_SUCCESS, 0);
    }
#endif
    switch (sl->MinorFunction) {
    case IRP_MN_QUERY_ID:
        switch (sl->Parameters.QueryId.IdType) {
        case BusQueryDeviceID:
            which = RDCUMS_IB_ID_DEVICE;
            break;
        case BusQueryHardwareIDs:
            which = RDCUMS_IB_ID_HARDWARE;
            break;
        case BusQueryInstanceID:
            which = RDCUMS_IB_ID_INSTANCE;
            break;
        default:
            which = 0xFFU;
            break;
        }
        n = which != 0xFFU ? RdcuMsIbChildId(c->Kind, c->Number, which, NULL, 0) : 0;
        if (n != 0) {
            id = (unsigned short *)ExAllocatePoolWithTag(PagedPool, n * sizeof(WCHAR), IV_TAG);
            if (id == NULL) {
                st = STATUS_INSUFFICIENT_RESOURCES;
            } else {
                (void)RdcuMsIbChildId(c->Kind, c->Number, which, id, n);
                info = (ULONG_PTR)id;
                st = STATUS_SUCCESS;
            }
        }
        break;
    case IRP_MN_QUERY_CAPABILITIES:
        caps = sl->Parameters.DeviceCapabilities.Capabilities;
        caps->UniqueID = FALSE;
        caps->SilentInstall = TRUE;
        caps->Address = c->Number;
        caps->UINumber = c->Number;
        st = STATUS_SUCCESS;
        break;
    case IRP_MN_QUERY_DEVICE_RELATIONS:
        if (sl->Parameters.QueryDeviceRelations.Type == TargetDeviceRelation) {
            rel = (PDEVICE_RELATIONS)ExAllocatePoolWithTag(PagedPool, sizeof(DEVICE_RELATIONS), IV_TAG);
            if (rel == NULL) {
                st = STATUS_INSUFFICIENT_RESOURCES;
            } else {
                rel->Count = 1;
                rel->Objects[0] = c->Self;
                ObReferenceObject(c->Self);
                info = (ULONG_PTR)rel;
                st = STATUS_SUCCESS;
            }
        }
        break;
    case IRP_MN_START_DEVICE:
        KeAcquireSpinLock(&IvChildLock, &irql);
        c->Removed = 0;
        KeReleaseSpinLock(&IvChildLock, irql);
        st = STATUS_SUCCESS;
        break;
    case IRP_MN_STOP_DEVICE:
        /* its devnode goes with the stop; the next start's devnode is looked
           up again (section 2.12) */
        KeAcquireSpinLock(&IvChildLock, &irql);
        c->DevNode = 0;
        KeReleaseSpinLock(&IvChildLock, irql);
        st = STATUS_SUCCESS;
        break;
    case IRP_MN_QUERY_STOP_DEVICE:
    case IRP_MN_CANCEL_STOP_DEVICE:
    case IRP_MN_QUERY_REMOVE_DEVICE:
    case IRP_MN_CANCEL_REMOVE_DEVICE:
    case IRP_MN_SURPRISE_REMOVAL:
        st = STATUS_SUCCESS;
        break;
    case IRP_MN_REMOVE_DEVICE:
        /* deleted once its unit is gone; a present child is kept, its
           devnode made again at the next bus relations and looked up again */
        KeAcquireSpinLock(&IvChildLock, &irql);
        c->Removed = 1;
        c->DevNode = 0;
        del = !c->Present;
        if (del) {
            IV_CHILD **at;

            for (at = &IvChildren; *at != NULL && *at != c; at = &(*at)->Next) {
            }
            if (*at != NULL) {
                *at = c->Next;
            } else {
                del = 0;
            }
        }
        KeReleaseSpinLock(&IvChildLock, irql);
        (void)IvFinish(Irp, STATUS_SUCCESS, info);
        if (del) {
            IvDeleteChild(c);
        }
        return STATUS_SUCCESS;
    default:
        break;
    }
    return IvFinish(Irp, st, info);
}

/* The named device's requests: opens and closes, and the bridge's control
   code answered with the side's table (rdcumsib.h, question 886). */
static NTSTATUS IvHoldIrp(PIRP Irp)
{
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(Irp);

    switch (sl->MajorFunction) {
    case IRP_MJ_CREATE:
    case IRP_MJ_CLOSE:
    case IRP_MJ_CLEANUP:
        return IvFinish(Irp, STATUS_SUCCESS, 0);
    case IRP_MJ_DEVICE_CONTROL:
        IV_P("side-asked code=%08lx out=%lu", sl->Parameters.DeviceIoControl.IoControlCode,
             sl->Parameters.DeviceIoControl.OutputBufferLength, 0, 0);
        if (sl->Parameters.DeviceIoControl.IoControlCode == RDCUMS_IB_IOCTL &&
            sl->Parameters.DeviceIoControl.OutputBufferLength >= sizeof(RDCUMS_IB_VALUE) &&
            Irp->AssociatedIrp.SystemBuffer != NULL) {
            const RDCUMS_IB_SIDE *side = &IvBridge;
#if defined(RDCUMS_WD_BOOT)
            if (IvHost == RDCUMS_IB_HOST_NTKERN &&
                sl->Parameters.DeviceIoControl.OutputBufferLength == RDCUMS_IB_BOOT_ROOM) {
                side = &IvBootSide.Base;
            }
#endif
            RdcuMsIbValue(side, (RDCUMS_IB_VALUE *)Irp->AssociatedIrp.SystemBuffer);
            return IvFinish(Irp, STATUS_SUCCESS, sizeof(RDCUMS_IB_VALUE));
        }
        return IvFinish(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    default:
        return IvFinish(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    }
}

/* The side table's Request: the named device's and the children's
   requests taken, every other device's left to the front end. */
static long IvRequestIrp(PVOID Dev, PVOID IrpV, int *Taken)
{
    PIRP Irp = (PIRP)IrpV;
    PIO_STACK_LOCATION sl;
    IV_CHILD *c;
    KIRQL irql;
    NTSTATUS st;

    if (Dev == (PVOID)IvHold) {
        *Taken = 1;
        return (long)IvHoldIrp(Irp);
    }
    KeAcquireSpinLock(&IvChildLock, &irql);
    for (c = IvChildren; c != NULL && (PVOID)c->Self != Dev; c = c->Next) {
    }
    KeReleaseSpinLock(&IvChildLock, irql);
    if (c == NULL) {
        *Taken = 0;
        return 0;
    }
    /* a child on the list is deleted only by its own removal, its unit's
       Unchild or its parent's removal, none of which runs beside one of
       its requests */
    *Taken = 1;
    sl = IoGetCurrentIrpStackLocation(Irp);
    switch (sl->MajorFunction) {
    case IRP_MJ_PNP:
        return (long)IvChildPnp(c, Irp);
    case IRP_MJ_POWER:
        PoStartNextPowerIrp(Irp);
        st = (sl->MinorFunction == IRP_MN_SET_POWER || sl->MinorFunction == IRP_MN_QUERY_POWER) ?
             STATUS_SUCCESS : Irp->IoStatus.Status;
        return (long)IvFinish(Irp, st, Irp->IoStatus.Information);
    case IRP_MJ_SYSTEM_CONTROL:
        return (long)IvFinish(Irp, Irp->IoStatus.Status, Irp->IoStatus.Information);
    default:
        return (long)IvFinish(Irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    }
}

static const RDCUMS_IS_ENV IvEnv = {
    IvLockFn, IvUnlockFn, IvPush, IvPop, IvKick, IvInc, IvDec, IvAlloc, IvFree, IvPause,
    IvChildFn, IvUnchildFn, IvCreateDdb, IvFillDcb, IvSizeDcb, IvInsert,
    IvBiosDisk, IvDone, IvLog, IvTrace, IvNow, IvRearm, IvQueueWork, IvRetryPause,
    IvDrives, IvQueryVolume, IvKickRaw, IvScanRaw, IvInline, IvDirect
#ifdef RDCUMS_PROBE
    , IvInitState
#endif
};

/* The side's table for the front end: rdcumsis.c's entries and this
   part's devices. */
static RDCUMS_WD_SIDE IvSide;

int RdcuMsIvIsBootSide(const RDCUMS_WD_SIDE *Side)
{
    return Side == &IvSide && IvHost == RDCUMS_IB_HOST_NTKERN;
}

/* The side table's Begin, the start's second phase (question 1060): the
   holding device opened to the system, once the caller has published the
   table and its dispatch stands, so that no request reaches the device
   before the table that takes it is there. Context: DriverEntry, after
   RdcuMsIvSide has returned the table. */
#ifdef RDCUCL_LOG_E9
/* Side lock held. A queued DPC may survive cancellation. */
static void IvIngressProgram(int Active)
{
    LARGE_INTEGER due;

    if (Active == IvIngressActive) {
        return;
    }
    IvIngressActive = Active;
    if (!Active) {
        (void)KeCancelTimer(&IvIngressTimer);
    } else {
        due.QuadPart = -10000000;
        (void)KeSetTimer(&IvIngressTimer, due, &IvIngressDpc);
    }
}

static VOID IvIngressRoutine(PKDPC Dpc, PVOID Ctx, PVOID A1, PVOID A2)
{
    LARGE_INTEGER due;
    int active;

    (void)Dpc;
    (void)Ctx;
    (void)A1;
    (void)A2;
    IvLockFn();
    active = IvIngressActive;
    if (active) {
        due.QuadPart = -10000000;
        (void)KeSetTimer(&IvIngressTimer, due, &IvIngressDpc);
    }
    IvUnlockFn();
    if (active) {
        RdcuMsIsTraceWindow();
    }
}
#endif

static long IvBegin(PVOID Driver, PVOID Path)
{
    (void)Driver;
    (void)Path;
#ifdef RDCU_IOTR
    if (IvHost == RDCUMS_IB_HOST_NTKERN) {
        RdcuIoTrStart();
    }
#endif
#ifdef RDCUCL_LOG_E9
    if (IvHost == RDCUMS_IB_HOST_NTKERN
#ifdef RDCU_IOS_PERF
        && RdcuIoPerfActive()
#endif
       ) {
        KeInitializeTimerEx(&IvIngressTimer, NotificationTimer);
        KeInitializeDpc(&IvIngressDpc, IvIngressRoutine, NULL);
        RdcuMsIsEnableIngressTimer(IvIngressProgram);
    }
#endif
    IvHold->Flags &= ~DO_DEVICE_INITIALIZING;
    return 0;
}

const RDCUMS_WD_SIDE *RdcuMsIvSide(PVOID Driver, const unsigned short *Path, unsigned int Bytes)
{
    UNICODE_STRING name;
    PDEVICE_OBJECT hold;
    NTSTATUS s;
    unsigned int host;

    /* The kernel that loaded the image, by the loader its own devnode names
       (section 2.16, question 1120): NTKERN, section 2.12's path, which
       asks NTKERN for a child's devnode; WINWDM.386, which gives no NTKERN
       service (Windows 95, with or without the USB supplement's NTKERN),
       the driver key names and the value; any other, no side */
    host = IvHostOf(Path, Bytes);
    if (host == RDCUMS_IB_HOST_NTKERN && IvNtkern() == 0) {
        host = RDCUMS_IB_HOST_NONE;
    }
    if (host == RDCUMS_IB_HOST_NONE) {
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsiv: loaded by neither NTKERN nor WINWDM.386; the I/O Supervisor side not taken\n");
        return NULL;
    }
    /* The image held for the session while the I/O Supervisor and the port
       driver file may hold pointers into it: a named device object never
       deleted, as the serial side holds its image on 98 (record 0013,
       section 7.1), which the port driver file opens for the side's table.
       Without it: NULL, and the front end keeps the log side. */
    name.Buffer = IvHoldName;
    name.Length = (USHORT)(sizeof(IvHoldName) - sizeof(WCHAR));
    name.MaximumLength = (USHORT)sizeof(IvHoldName);
    s = IoCreateDevice((PDRIVER_OBJECT)Driver, 0, &name, FILE_DEVICE_UNKNOWN, 0, FALSE, &hold);
    if (!NT_SUCCESS(s)) {
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsiv: no holding device (%08lx); the I/O Supervisor side not taken\n",
                    (unsigned long)s);
        return NULL;
    }
    /* left initializing: opened by IvBegin, the start's second phase */
    IvHold = hold;
    IvHost = host;
    IvDriver = (PDRIVER_OBJECT)Driver;
    KeInitializeSpinLock(&IvLock);
    KeInitializeSpinLock(&IvIngressLock);
    KeInitializeSpinLock(&IvChildLock);
    InitializeListHead(&IvStoppedIngress);
    IvDpcGate.Running = IvDpcGate.Owed = IvDpcGate.Paused = IvDpcGate.Pending = 0;
    KeInitializeDpc(&IvDpc, IvDpcRoutine, NULL);
    KeInitializeDpc(&IvKickDpc, IvKickRoutine, NULL);
    ExInitializeWorkItem(&IvRefillWork, IvRefill, NULL);
    KeInitializeEvent(&IvNever, NotificationEvent, FALSE);
    IvChildren = NULL;
    IvChildSeq = 0;
    IV_P("side image=%08lx hold=%08lx host=%lu", (ULONG)RdcuMsIvSide, (ULONG)hold, host, 0);
    RdcuMsIsInit(&IvEnv, host == RDCUMS_IB_HOST_NTKERN);
    if (host == RDCUMS_IB_HOST_NTKERN) {
        KeInitializeTimerEx(&IvContinueTimer, NotificationTimer);
        KeInitializeDpc(&IvContinueDpc, IvDpcRoutine, NULL);
        KeInitializeTimerEx(&IvWatchdogTimer, NotificationTimer);
        KeInitializeDpc(&IvWatchdogDpc, IvWatchdogRoutine, NULL);
        RdcuMsIsEnableTiming(IvWatchdogProgram);
    }
    IvSide = RdcuMsIsSide;
    IvSide.Begin = IvBegin;
    IvSide.Request = IvRequestIrp;
    IvSide.Children = IvChildren9x;
    IvSide.Gone = IvGone;
    return &IvSide;
}
