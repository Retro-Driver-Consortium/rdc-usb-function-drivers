/*
 * rdcumsbv.c - RDCUMSBV.VXD, its probe build (design record 0049, section
 * 8, unknowns U2 and U3; the name accepted, section 12): a static VxD,
 * loaded by a device= line in SYSTEM.INI's [386Enh], initialised before the
 * I/O Supervisor, that reads, before the VxD's serving code is written:
 *
 *   - at Device_Init, the BIOS scan of section 3, step 1, while the BIOS
 *     still runs its controllers: each hard disk the BIOS data area counts
 *     (40:75h), its INT 13h 08h, 41h and 48h answers and its sector 0 (42h,
 *     else 02h), and IO.SYS's DOS drives (INT 2Fh AX=0803h), by nested V86
 *     execution in the system VM; a line for each drive;
 *   - the V86 hook of INT 13h (Hook_V86_Int_Chain), which passes every call
 *     on to the BIOS and serves none, with a line for a hard disk's call:
 *     the function, the drive, the count, VMM's init state, the VM, the
 *     thread, the critical section's claim, the VM's status (its VxD_Exec
 *     bit, nested execution by a VxD), VMM's reentry count and the caller's
 *     CS:IP; the first RDCUMS_BP_FIRST calls in full, then a summary line
 *     per RDCUMS_BP_EVERY calls, and RDCUMS_BP_WINDOW calls in full after
 *     each marker event (rdcumsbp.h);
 *   - U3's blocking test: the first call to drive 80h after Init_Complete,
 *     and the first after it from a thread not the system VM's, in two
 *     stages. First a spin of up to 200 ms with no blocking, timed by the
 *     PIT (port 40h), with a 10 ms global time-out armed that calls a
 *     global event: whether the time-out and the event ran during it is
 *     logged. Only when the event ran (the context runs events, so what
 *     ends a wait can come) is the call then held for BV_HOLD_MS by
 *     Wait_Semaphore (Block_Svc_Ints | Block_Enable_Ints) on a semaphore
 *     the event signals; else "events do not run in this context" is
 *     logged and the call passed on. The wait's elapsed time by VMM's
 *     system time, the time-outs and events counted, the events run in
 *     another thread counted; once before Init_Complete as well, tried only
 *     when the critical section is not claimed and the VxD's own events
 *     have been seen to run (else logged only); every hold ended by the
 *     time-out itself RDCUMS_BP_BACKSTOP_MS past its end, and at once when
 *     the time-out cannot be set again. Neither the critical section's
 *     status (a synchronous service) nor a hold is taken in a hook entered
 *     again while one is in progress or at interrupt time (VMM's reentry
 *     count, an asynchronous service, not 0): such a call is logged with
 *     its status skipped;
 *   - the BIOS's answer to each call the hook logged in full, where the
 *     call may call a service: Call_When_VM_Returns installed by the hook
 *     (TimeOut 0), its callback on the BIOS's iret logging AH, the carry
 *     and, for a read (02h, 42h), the CRC-32 of the first 512 bytes moved,
 *     "rdcumsbv: i13-ret ..."; at most BV_RET_SLOTS calls outstanding;
 *   - U2's timing: a line at Init_Complete and at each change of VMM's init
 *     state, the first reach of SYSSTATE_VXDINITCOMPLETED marked, read by
 *     the hook and by a 100 ms global time-out for the first 120 s.
 *
 * Every line goes to the debug port 0E9h, "rdcumsbv: ..."; nothing else is
 * written anywhere, and nothing is refused: the control procedure answers
 * every message done.
 *
 * Written in C with the assembly design record 0049, section 3, allows:
 * the control procedure's, the hook's, the time-outs' and the events'
 * entries as naked functions, and the int 20h service calls; the ports
 * (0E9h for the lines, the PIT's 40h and 43h for the spin) by the
 * compiler's intrinsics _outp and _inp, not by assembly. The services,
 * by value, from the Windows 98 DDK's VMM.H, nothing of the kit included:
 * Get_Cur_VM_Handle 00010001h (EBX), Get_Sys_VM_Handle 00010003h (EBX),
 * Get_VMM_Reenter_Count 00010006h (ECX), Call_When_VM_Returns 0001000Dh
 * (EAX the time-out, 0 none, EDX its data, ESI the procedure; the
 * callback with EDX the data and EBP the client registers, the 95 DDK's
 * KERNEL.DOC), Call_Global_Event 00010010h (ESI
 * the procedure, EDX its data), Create_Semaphore 00010025h (ECX the
 * tokens; EAX, carry on failure), Wait_Semaphore 00010027h (EAX, ECX the
 * flags), Signal_Semaphore 00010028h (EAX), Get_Crit_Section_Status
 * 00010029h (ECX the claims, EBX the owner), Set_Global_Time_Out 0001003Ch
 * (EAX the milliseconds, ESI the procedure, EDX its data; ESI the handle,
 * 0 for none), Get_System_Time 0001003Fh (EAX), Hook_V86_Int_Chain
 * 00010041h (EAX the interrupt, ESI the procedure; carry on failure),
 * Begin_Nest_V86_Exec 00010082h, Exec_Int 00010084h (EAX the interrupt)
 * and End_Nest_Exec 00010086h (EBX the VM, EBP its client registers),
 * Save_Client_State 0001008Dh (EDI the buffer) and Restore_Client_State
 * 0001008Eh (ESI the buffer), Get_Cur_Thread_Handle 00010108h (EDI),
 * Get_Sys_Thread_Handle 0001010Ah (EDI), VMM_GetSystemInitState 00010111h
 * (EAX). The DDB is VMM.H's VxD_Desc_Block for a 4.00 device, its init
 * order 15000000h: after VTD (14000000h), before VXDLDR (16000000h),
 * CONFIGMG (16400000h) and the I/O Supervisor (17000000h), as WINUSB
 * 1.2's vxdent.asm chose for the same reason (record 0049, section 2.1);
 * its control messages, the VM control block's first three fields
 * (CB_VM_Status, CB_High_Linear, CB_Client_Pointer), the client register
 * structure and the BLOCK_* flags are VMM.H's. The interfaces of
 * src/vxd/vxdent.asm and platvxd.c in the WINUSB 1.2 snapshot
 * (its DDB, its service
 * wrappers, its bios_scan) were read for the order of the calls; nothing
 * of their code is taken.
 *
 * Built with MSVC 6.0's compiler and LINK /VXD by scripts/build-msbv.ps1,
 * with rdcumsbp.c.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "../../include/rdcuver.h"
#include "rdcumsbp.h"

#if !defined(_M_IX86)
#error rdcumsbv.c is built for x86 alone
#endif

typedef unsigned long ULONG;
typedef unsigned short USHORT;
typedef unsigned char UCHAR;

#pragma pack(push, 1)
typedef struct BvDdb {              /* VxD_Desc_Block (VMM.H) */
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
} BV_DDB;
typedef struct BvCrs {              /* Client_Reg_Struc (VMM.H) */
    ULONG  Edi, Esi, Ebp, Res0, Ebx, Edx, Ecx, Eax, Error, Eip;
    USHORT Cs, Pad0;
    ULONG  EFlags, Esp;
    USHORT Ss, Pad1, Es, Pad2, Ds, Pad3, Fs, Pad4, Gs, Pad5;
    ULONG  Alt[9];
} BV_CRS;
#pragma pack(pop)

/* the compiler's port intrinsics (no C library is linked; no header is
   included) */
int __cdecl _inp(unsigned short Port);
int __cdecl _outp(unsigned short Port, int Value);
void __cdecl _disable(void);
void __cdecl _enable(void);
#pragma intrinsic(_inp, _outp, _disable, _enable)

typedef char BvDdbIs80[(sizeof(BV_DDB) == 80) ? 1 : -1];
typedef char BvCrsIs6C[(sizeof(BV_CRS) == 0x6C) ? 1 : -1];

/* Control messages (VMM.H) */
#define BV_SYS_CRITICAL_INIT    0x00UL
#define BV_DEVICE_INIT          0x01UL
#define BV_INIT_COMPLETE        0x02UL
#define BV_SYSTEM_EXIT          0x05UL
#define BV_SYS_CRITICAL_EXIT    0x06UL

#define BV_CB_HIGH_LINEAR       4   /* the VM control block's fields (VMM.H) */
#define BV_CB_CLIENT_POINTER    8
#define BV_VMSTAT_VXD_EXEC      0x100UL     /* VMSTAT_VXD_EXEC: "Call from VxD" */
#define BV_BLOCK_FLAGS          0x05UL      /* BLOCK_SVC_INTS | BLOCK_ENABLE_INTS */
#define BV_CARRY                1UL

#define BV_HOLD_MS              200UL   /* the blocking test's hold */
#define BV_TICK_MS              10UL    /* its time-out */
#define BV_SPIN_LOOPS           400000UL    /* the spin's own bound, in PIT reads */
#define BV_PIT_COUNTER0         0x40
#define BV_PIT_COMMAND          0x43
#define BV_PIT_LATCH0           0x00        /* 8254: counter 0, counter latch command */
#define BV_DEBUG_PORT           0xE9

/* The phases of a slot's test (the time-out and the event look at it). */
#define BV_PHASE_IDLE           0
#define BV_PHASE_SPIN           1
#define BV_PHASE_HOLD           2
#define BV_POLL_MS              100UL   /* the init state's poll */
#define BV_POLL_FOR_MS          120000UL
#define BV_EVENTS_SEEN          2UL     /* poll events run before a hold ahead of Init_Complete */

/* The scratch below the system VM's stack for the scan's buffers: 48h's
   buffer at 00h, the extensions' packet at 50h, sector 0 at 60h. */
#define BV_SCRATCH              0x260U
#define BV_AT_INFO              0x00U
#define BV_AT_PACKET            0x50U
#define BV_AT_SECTOR            0x60U
#define BV_STACK_LEFT           0x100U  /* what the stack keeps below its pointer at least */

static ULONG __cdecl BvControl(ULONG Msg, ULONG Vm);
static ULONG __cdecl BvHook(ULONG Vm, BV_CRS *C);
#ifdef RDCUMS_OWN
/* The Own builder in rdc-usb-windows defines RDCUMS_OWN and links its
   body and VMM host against these declarations (its record 0085). */
void RdcuMsOwn(void);
void RdcuMsBhLog(const char *Text);
/* The drives the Own build serves (plan step F). */
int RdcuMsOwnDrive(unsigned int Number);
/* 1 when the Own build served the call and wrote the client's registers
   and flags, 0 to pass it on; 0 until a drive is matched. */
unsigned int RdcuMsOwnServeCall(int I, int Nested, RDCUMS_BI_REGS *R, const RDCUMS_BI_MEM *Mem);
#endif
static void BvHookCall(ULONG Vm, BV_CRS *C, unsigned int Depth);
static void __cdecl BvBlockTimer(ULONG Gen);
static void __cdecl BvBlockEvent(ULONG Gen);
static void __cdecl BvPollTimer(void);
static void __cdecl BvRet(ULONG Ref, BV_CRS *C);
static void __cdecl BvPollEvent(void);

/* ------------------------------------------------------------------ */
/* Entries                                                            */
/* ------------------------------------------------------------------ */

/* The control procedure: EAX the message, EBX the VM; carry clear, every
   register kept. */
static __declspec(naked) void BvControlEntry(void)
{
    _asm {
        pushad
        cld
        push ebx
        push eax
        call BvControl
        add esp, 8
        bt eax, 0
        popad
        ret
    }
}

/* The V86 hook of INT 13h: EBX the VM, EBP its client registers. The
   answer to VMM is the carry, apart from the client's own flags: set, the
   call passed on to the next handler and in the end to the BIOS; clear,
   served here (the client's registers already written). */
static ULONG BvServed;              /* BvHook's answer, read by the entry */
static __declspec(naked) void BvHookEntry(void)
{
    _asm {
        pushad
        cld
        push ebp
        push ebx
        call BvHook
        add esp, 8
        mov BvServed, eax
        popad
        cmp BvServed, 0
        jne served
        stc
        ret
    served:
        clc
        ret
    }
}

/* The test's time-out and event: EDX their data, the test's generation. */
static __declspec(naked) void BvBlockTimerEntry(void)
{
    _asm {
        pushad
        cld
        push edx
        call BvBlockTimer
        add esp, 4
        popad
        ret
    }
}

static __declspec(naked) void BvBlockEventEntry(void)
{
    _asm {
        pushad
        cld
        push edx
        call BvBlockEvent
        add esp, 4
        popad
        ret
    }
}

/* The BIOS's return (Call_When_VM_Returns): EDX the data, EBP the client
   registers. */
static __declspec(naked) void BvRetEntry(void)
{
    _asm {
        pushad
        cld
        push ebp
        push edx
        call BvRet
        add esp, 8
        popad
        ret
    }
}

static __declspec(naked) void BvPollTimerEntry(void)
{
    _asm {
        pushad
        cld
        call BvPollTimer
        popad
        ret
    }
}

static __declspec(naked) void BvPollEventEntry(void)
{
    _asm {
        pushad
        cld
        call BvPollEvent
        popad
        ret
    }
}

/* The DDB, the module's one export (rdcumsbv.def): a 4.00 device with no
   device id and no services. */
BV_DDB RDCUMSBV_DDB = {
    0, 0x400, 0, RDCU_VERSION_MAJOR, RDCU_VERSION_MINOR, 0, { 'R', 'D', 'C', 'U', 'M', 'S', 'B', 'V' }, 0x15000000UL,
    (ULONG)BvControlEntry, 0, 0, 0, 0, 0, 0, 0, 0,
    0x50726576UL,                   /* 'Prev' */
    sizeof(BV_DDB),
    0x52737631UL, 0x52737632UL, 0x52737633UL   /* 'Rsv1' 'Rsv2' 'Rsv3' */
};

/* ------------------------------------------------------------------ */
/* Services                                                           */
/* ------------------------------------------------------------------ */

static ULONG BvCurVm(void)
{
    ULONG v;

    _asm {
        push ebx
        int 20h
        _emit 0x01
        _emit 0x00
        _emit 0x01
        _emit 0x00
        mov v, ebx
        pop ebx
    }
    return v;
}

static ULONG BvSysVm(void)
{
    ULONG v;

    _asm {
        push ebx
        int 20h
        _emit 0x03
        _emit 0x00
        _emit 0x01
        _emit 0x00
        mov v, ebx
        pop ebx
    }
    return v;
}

static ULONG BvReenter(void)
{
    ULONG n;

    _asm {
        int 20h
        _emit 0x06
        _emit 0x00
        _emit 0x01
        _emit 0x00
        mov n, ecx
    }
    return n;
}

static ULONG BvCurThread(void)
{
    ULONG t;

    _asm {
        push edi
        int 20h
        _emit 0x08
        _emit 0x01
        _emit 0x01
        _emit 0x00
        mov t, edi
        pop edi
    }
    return t;
}

static ULONG BvSysThread(void)
{
    ULONG t;

    _asm {
        push edi
        int 20h
        _emit 0x0A
        _emit 0x01
        _emit 0x01
        _emit 0x00
        mov t, edi
        pop edi
    }
    return t;
}

static ULONG BvInitState(void)
{
    ULONG s;

    _asm {
        int 20h
        _emit 0x11
        _emit 0x01
        _emit 0x01
        _emit 0x00
        mov s, eax
    }
    return s;
}

static ULONG BvTime(void)
{
    ULONG t;

    _asm {
        int 20h
        _emit 0x3F
        _emit 0x00
        _emit 0x01
        _emit 0x00
        mov t, eax
    }
    return t;
}

/* Get_Crit_Section_Status: the claims, the owner and the carry. */
static ULONG BvCrit(ULONG *Owner, ULONG *Claims)
{
    ULONG o, n, cf;

    _asm {
        push ebx
        int 20h
        _emit 0x29
        _emit 0x00
        _emit 0x01
        _emit 0x00
        sbb eax, eax
        mov cf, eax
        mov o, ebx
        mov n, ecx
        pop ebx
    }
    *Owner = o;
    *Claims = n;
    return cf & 1UL;
}

/* Set_Global_Time_Out: the handle, 0 for none. */
static ULONG BvTimeout(ULONG Ms, void (*Proc)(void), ULONG Ref)
{
    ULONG h;

    _asm {
        push esi
        mov eax, Ms
        mov esi, Proc
        mov edx, Ref
        int 20h
        _emit 0x3C
        _emit 0x00
        _emit 0x01
        _emit 0x00
        mov h, esi
        pop esi
    }
    return h;
}

/* Call_When_VM_Returns, EBP the client registers of the call (the service
   reads and changes the client's CS:EIP through it). */
static void BvWhenReturns(void (*Proc)(void), ULONG Ref, BV_CRS *C)
{
    _asm {
        push esi
        mov edx, Ref
        mov esi, Proc
        mov ecx, C
        push ebp
        mov ebp, ecx
        xor eax, eax
        int 20h
        _emit 0x0D
        _emit 0x00
        _emit 0x01
        _emit 0x00
        pop ebp
        pop esi
    }
}

static void BvGlobalEvent(void (*Proc)(void), ULONG Ref)
{
    _asm {
        push esi
        mov esi, Proc
        mov edx, Ref
        int 20h
        _emit 0x10
        _emit 0x00
        _emit 0x01
        _emit 0x00
        pop esi
    }
}

/* Create_Semaphore with no token: the handle, 0 for none. */
static ULONG BvSemCreate(void)
{
    ULONG h;

    _asm {
        xor ecx, ecx
        int 20h
        _emit 0x25
        _emit 0x00
        _emit 0x01
        _emit 0x00
        jnc made
        xor eax, eax
    made:
        mov h, eax
    }
    return h;
}

static void BvSemWait(ULONG Sem)
{
    _asm {
        mov eax, Sem
        mov ecx, BV_BLOCK_FLAGS
        int 20h
        _emit 0x27
        _emit 0x00
        _emit 0x01
        _emit 0x00
    }
}

static void BvSemSignal(ULONG Sem)
{
    _asm {
        mov eax, Sem
        int 20h
        _emit 0x28
        _emit 0x00
        _emit 0x01
        _emit 0x00
    }
}

/* Hook_V86_Int_Chain: 0 when hooked. */
static ULONG BvHookV86(ULONG Vector, void (*Proc)(void))
{
    ULONG r;

    _asm {
        push esi
        mov eax, Vector
        mov esi, Proc
        int 20h
        _emit 0x41
        _emit 0x00
        _emit 0x01
        _emit 0x00
        sbb eax, eax
        mov r, eax
        pop esi
    }
    return r;
}

static void BvSaveClient(void *Buf, BV_CRS *C)
{
    _asm {
        push edi
        mov edi, Buf
        mov eax, C
        push ebp
        mov ebp, eax
        int 20h
        _emit 0x8D
        _emit 0x00
        _emit 0x01
        _emit 0x00
        pop ebp
        pop edi
    }
}

static void BvRestoreClient(void *Buf, BV_CRS *C)
{
    _asm {
        push esi
        mov esi, Buf
        mov eax, C
        push ebp
        mov ebp, eax
        int 20h
        _emit 0x8E
        _emit 0x00
        _emit 0x01
        _emit 0x00
        pop ebp
        pop esi
    }
}

static void BvBeginNest(ULONG Vm, BV_CRS *C)
{
    _asm {
        push ebx
        mov ebx, Vm
        mov eax, C
        push ebp
        mov ebp, eax
        int 20h
        _emit 0x82
        _emit 0x00
        _emit 0x01
        _emit 0x00
        pop ebp
        pop ebx
    }
}

static void BvEndNest(ULONG Vm, BV_CRS *C)
{
    _asm {
        push ebx
        mov ebx, Vm
        mov eax, C
        push ebp
        mov ebp, eax
        int 20h
        _emit 0x86
        _emit 0x00
        _emit 0x01
        _emit 0x00
        pop ebp
        pop ebx
    }
}

/* Exec_Int: the interrupt run in V86 mode, the carry of the client's flags
   cleared first. */
static void BvExecInt(ULONG Vm, BV_CRS *C, ULONG Vector)
{
    C->EFlags &= ~BV_CARRY;
    _asm {
        push ebx
        mov ebx, Vm
        mov edx, C
        mov eax, Vector
        push ebp
        mov ebp, edx
        int 20h
        _emit 0x84
        _emit 0x00
        _emit 0x01
        _emit 0x00
        pop ebp
        pop ebx
    }
}

/* ------------------------------------------------------------------ */
/* The lines                                                          */
/* ------------------------------------------------------------------ */

/* A line and its newline on port 0E9h. No masking: no line is written at
   interrupt time, and VMM runs no event inside this loop. */
static void BvPut(const RDCUMS_BP_LINE *L)
{
    unsigned int i;

    for (i = 0; i < L->Len; i++) {
        (void)_outp(BV_DEBUG_PORT, (unsigned char)L->Text[i]);
    }
    (void)_outp(BV_DEBUG_PORT, '\n');
}

/* "rdcumsbv: What t=<ms> state=<init state>" begun in L; the state not
   read ("skipped") unless State, for a hook call that may call no service
   but the asynchronous ones (Get_System_Time is one). */
static void BvBeginAt(RDCUMS_BP_LINE *L, const char *What, int State)
{
    RdcuMsBpBegin(L, What);
    RdcuMsBpKey(L, "t");
    RdcuMsBpDec(L, BvTime());
    RdcuMsBpKey(L, "state");
    if (State) {
        RdcuMsBpHex(L, BvInitState(), 8);
    } else {
        RdcuMsBpStr(L, "skipped");
    }
}

static void BvBegin(RDCUMS_BP_LINE *L, const char *What)
{
    BvBeginAt(L, What, 1);
}

/* ------------------------------------------------------------------ */
/* The state                                                          */
/* ------------------------------------------------------------------ */

static RDCUMS_BP_DRIVE BvDrives[RDCUMS_BP_DRIVES];
static unsigned int BvDriveCount;
static RDCUMS_BP_SAMPLE BvSample;
static RDCUMS_BP_BLOCKS BvBlocks;
static RDCUMS_BP_STATE BvState;
static ULONG BvSem;
static int BvInitDone;              /* Init_Complete has come */
static ULONG BvStart;               /* the system time at Device_Init */
static ULONG BvAllCalls;            /* every INT 13h call the hook saw */
static ULONG BvPollTicks, BvPollEvents;
/* the hold in progress */
static ULONG BvHoldThread, BvDeadline, BvTicks, BvEvents, BvOtherEvents, BvDuring;
static int BvSignalled;             /* 1 by the event, 2 by the back-stop, 3 the time-out not set again */
static ULONG BvGen;                 /* the test's generation: a stale time-out or event is ignored */
static volatile int BvPhase;        /* BV_PHASE_* */
static unsigned int BvDepth;        /* the hook's entries in progress */
/* the calls whose return is awaited */
static RDCUMS_BP_RETS BvRets;
/* the move to the hold against a failed re-arm of the test's time-out
   (either phase), shared with the time-out */
static volatile RDCUMS_BP_TX BvTx;

/* VMM's init state read at Where: a line at each change and at the first
   reach of SYSSTATE_VXDINITCOMPLETED, which is a marker event. */
static void BvWatch(const char *Where)
{
    RDCUMS_BP_LINE l;
    ULONG st = BvInitState();
    unsigned int r = RdcuMsBpState(&BvState, st);

    if (r & RDCUMS_BP_STATE_CHANGED) {
        BvBegin(&l, "sysstate");
        RdcuMsBpKey(&l, "from");
        RdcuMsBpStr(&l, Where);
        BvPut(&l);
    }
    if (r & RDCUMS_BP_STATE_REACHED) {
        BvBegin(&l, "vxdinit-completed");
        RdcuMsBpKey(&l, "from");
        RdcuMsBpStr(&l, Where);
        RdcuMsBpKey(&l, "calls");
        RdcuMsBpDec(&l, BvSample.Calls);
        BvPut(&l);
        RdcuMsBpMark(&BvSample);
    }
}

/* ------------------------------------------------------------------ */
/* The BIOS scan (record 0049, section 3, step 1)                     */
/* ------------------------------------------------------------------ */

static UCHAR *BvV86(ULONG Vm, ULONG Seg, ULONG Off)
{
    return (UCHAR *)(*(ULONG *)(Vm + BV_CB_HIGH_LINEAR) + ((Seg & 0xFFFFUL) << 4) + (Off & 0xFFFFUL));
}

static unsigned int BvWord(const UCHAR *P)
{
    return (unsigned int)P[0] | ((unsigned int)P[1] << 8);
}

/* Resident records are read only once the scan has returned. */
unsigned int RdcuMsBvDriveCount(void)
{
    return BvDriveCount;
}

const RDCUMS_BP_DRIVE *RdcuMsBvDrive(unsigned int I)
{
    return I < BvDriveCount ? &BvDrives[I] : 0;
}

/* VMM _CopyPageTable (VMM.INC service 61h; VXDWRAPS.H's four C
   arguments): inspect each page's present bit before reading the DDT.
   Device_Init is serialized in the system VM; no table is kept mapped
   across a nested execution. */
/* _PageCheckLinRange's answer for one page (00010061h, the C convention:
   EAX, ECX and EDX its own), in a function of its own that saves EBX, ESI
   and EDI as rdcumsio.c's IoPresent does, so that no value of the caller
   lives in a register across the service: 1 when the page is present. */
static int BvPagePresent(ULONG Page)
{
    ULONG pte = 0, ok;
    ULONG *pp = &pte;

    __asm {
        push ebx
        push esi
        push edi
        push 0
        push pp
        push 1
        push Page
        int 20h
        _emit 061h
        _emit 000h
        _emit 001h
        _emit 000h
        add esp, 16
        mov ok, eax
        pop edi
        pop esi
        pop ebx
    }
    return ok != 0 && (pte & 1UL) != 0;
}

static int BvDosRead(void *Context, unsigned int Seg, unsigned int Off,
                     unsigned char *Buf, unsigned int Count)
{
    RDCUMS_BP_LINE l;
    ULONG vm = *(ULONG *)Context, base, first, last, page;
    unsigned int i;
    UCHAR *p;

    if (Seg > 0xFFFFU || Off > 0xFFFFU || Count == 0 ||
        ((ULONG)Seg << 4) + Off > 0x10FFF0UL - Count) {
        return 0;
    }
    base = *(ULONG *)(vm + BV_CB_HIGH_LINEAR);
    first = ((ULONG)Seg << 4) + Off;
    if (base > 0xFFFFFFFFUL - first || base + first > 0xFFFFFFFFUL - (Count - 1U)) {
        return 0;
    }
    first += base;
    last = (first + Count - 1U) >> 12;
    for (page = first >> 12; page <= last; page++) {
        if (!BvPagePresent(page)) {
            return 0;
        }
    }
    p = (UCHAR *)first;
    for (i = 0; i < Count; i++) {
        Buf[i] = p[i];
    }
    RdcuMsBpBegin(&l, "dos");
    RdcuMsBpKey(&l, "unit");
    RdcuMsBpHex(&l, Buf[4], 2);
    RdcuMsBpKey(&l, "drive");
    RdcuMsBpDec(&l, Buf[5]);
    RdcuMsBpKey(&l, "bps");
    RdcuMsBpDec(&l, BvWord(Buf + 6));
    RdcuMsBpKey(&l, "at");
    RdcuMsBpHex(&l, Seg, 4);
    RdcuMsBpStr(&l, ":");
    RdcuMsBpHex(&l, Off, 4);
    BvPut(&l);
    return 1;
}

static void BvScanDrive(ULONG Vm, BV_CRS *C, RDCUMS_BP_DRIVE *D, UCHAR *Buf, unsigned int At)
{
    unsigned int i;

    C->Eax = 0x0800;
    C->Edx = D->Number;
    C->Es = 0;
    C->Edi = 0;
    BvExecInt(Vm, C, 0x13);
    RdcuMsBpAnswer(D, 0x08U, (unsigned int)C->Eax, (unsigned int)C->Ebx,
                    (unsigned int)C->Ecx, (unsigned int)C->Edx, (C->EFlags & BV_CARRY) != 0);
    C->Eax = 0x1500;
    C->Edx = D->Number;
    BvExecInt(Vm, C, 0x13);
    RdcuMsBpAnswer(D, 0x15U, (unsigned int)C->Eax, (unsigned int)C->Ebx,
                    (unsigned int)C->Ecx, (unsigned int)C->Edx, (C->EFlags & BV_CARRY) != 0);
    C->Eax = 0x4100;
    C->Ebx = 0x55AA;
    C->Edx = D->Number;
    BvExecInt(Vm, C, 0x13);
    RdcuMsBpAnswer(D, 0x41U, (unsigned int)C->Eax, (unsigned int)C->Ebx,
                    (unsigned int)C->Ecx, (unsigned int)C->Edx, (C->EFlags & BV_CARRY) != 0);
    if (Buf == 0) {
        return;
    }
    if (D->Ext) {
        for (i = 0; i < BV_AT_PACKET; i++) {
            Buf[BV_AT_INFO + i] = 0;
        }
        Buf[BV_AT_INFO] = RDCUMS_BP_INFO_BYTES;
        C->Ds = C->Ss;
        C->Esi = At + BV_AT_INFO;
        C->Eax = 0x4800;
        C->Edx = D->Number;
        BvExecInt(Vm, C, 0x13);
        RdcuMsBpInfoAnswer(D, (unsigned int)C->Eax, (C->EFlags & BV_CARRY) != 0,
                            Buf + BV_AT_INFO, RDCUMS_BP_INFO_BYTES);
    }
#ifndef RDCUMS_OWN
    /* sector 0 into the 512-byte buffer only for a drive of 512-byte
       sectors (or of none reported); else skipped, logged in its line */
    if (!RdcuMsBpSectorFits(D)) {
        D->Sector0Skipped = 1;
        return;
    }
    /* by the extensions' read where the drive has them (41h's bit 0, the
       packet functions), else by 02h at cylinder 0, head 0, sector 1 */
    if (D->Ext && (D->ExtSupport & 1U) != 0) {
        UCHAR *pk = Buf + BV_AT_PACKET;

        for (i = 0; i < 16; i++) {
            pk[i] = 0;
        }
        pk[0] = 0x10;
        pk[2] = 1;
        pk[4] = (UCHAR)((At + BV_AT_SECTOR) & 0xFF);
        pk[5] = (UCHAR)((At + BV_AT_SECTOR) >> 8);
        pk[6] = (UCHAR)(C->Ss & 0xFF);
        pk[7] = (UCHAR)(C->Ss >> 8);
        C->Ds = C->Ss;
        C->Esi = At + BV_AT_PACKET;
        C->Eax = 0x4200;
        C->Edx = D->Number;
        BvExecInt(Vm, C, 0x13);
        if ((C->EFlags & BV_CARRY) == 0) {
            D->Sector0Ok = 1;
            D->ReadFn = 0x42;
        }
    }
    if (!D->Sector0Ok) {
        C->Eax = 0x0201;
        C->Ecx = 0x0001;
        C->Edx = D->Number;
        C->Es = C->Ss;
        C->Ebx = At + BV_AT_SECTOR;
        BvExecInt(Vm, C, 0x13);
        if ((C->EFlags & BV_CARRY) == 0) {
            D->Sector0Ok = 1;
            D->ReadFn = 0x02;
        }
    }
    if (D->Sector0Ok) {
        D->Crc = RdcuMsBpCrc32(Buf + BV_AT_SECTOR, 512);
    }
#endif
}

/* INT 2Fh AX=0803h returns IO.SYS's first DDT in DS:DI. */
static void BvScanDos(ULONG Vm, BV_CRS *C)
{
    C->Eax = 0x0803;
    C->Ds = 0;
    C->Edi = 0;
    BvExecInt(Vm, C, 0x2F);
    RdcuMsBpDosWalk(BvDrives, BvDriveCount, C->Ds, (unsigned int)(C->Edi & 0xFFFFUL),
                     BvDosRead, &Vm);
}

static void BvScan(ULONG Vm)
{
    RDCUMS_BP_LINE l;
    BV_CRS *c = (BV_CRS *)*(ULONG *)(Vm + BV_CB_CLIENT_POINTER);
    ULONG save[0x6C / 4];
    UCHAR *buf = 0;
    unsigned int n, k, sp, at = 0;

    n = *BvV86(Vm, 0x40, 0x75);
    if (n > RDCUMS_BP_DRIVES) {
        n = RDCUMS_BP_DRIVES;
    }
    BvDriveCount = n;
    BvSaveClient(save, c);
    BvBeginNest(Vm, c);
    /* the buffers in the system VM's stack, below its pointer, the pointer
       moved below them so that the BIOS's own pushes miss them; none where
       the stack is too short (logged) */
    sp = (unsigned int)(c->Esp & 0xFFFFUL);
    if (sp >= BV_SCRATCH + BV_STACK_LEFT) {
        at = (sp - BV_SCRATCH) & 0xFFF0U;
        c->Esp = (c->Esp & 0xFFFF0000UL) | at;
        buf = BvV86(Vm, c->Ss, at);
    }
    BvBegin(&l, "scan-begin");
    RdcuMsBpKey(&l, "disks");
    RdcuMsBpDec(&l, n);
    RdcuMsBpKey(&l, "stack");
    RdcuMsBpHex(&l, c->Ss, 4);
    RdcuMsBpStr(&l, ":");
    RdcuMsBpHex(&l, sp, 4);
    RdcuMsBpKey(&l, "buffers");
    RdcuMsBpStr(&l, buf != 0 ? "yes" : "no");
    BvPut(&l);
    for (k = 0; k < n; k++) {
        RdcuMsBpDriveInit(&BvDrives[k], 0x80U + k);
        BvScanDrive(Vm, c, &BvDrives[k], buf, at);
    }
    BvScanDos(Vm, c);
    BvEndNest(Vm, c);
    BvRestoreClient(save, c);
    for (k = 0; k < n; k++) {
        RdcuMsBpScanLine(&l, &BvDrives[k]);
        BvPut(&l);
    }
}

/* ------------------------------------------------------------------ */
/* The blocking test (U3)                                             */
/* ------------------------------------------------------------------ */

static void BvEnd(int How)
{
    BvSignalled = How;
    BvSemSignal(BvSem);
}

static void __cdecl BvBlockTimer(ULONG Gen)
{
    long since;
    unsigned int act;

    if (Gen != BvGen || BvPhase == BV_PHASE_IDLE || BvSignalled) {
        return;
    }
    BvTicks++;
    BvGlobalEvent(BvBlockEventEntry, Gen);
    since = (long)(BvTime() - BvDeadline);
    if (BvPhase == BV_PHASE_HOLD && RdcuMsBpHoldTick(since, 1) == RDCUMS_BP_HOLD_END_BACKSTOP) {
        /* the back-stop: should the event not end the hold, the time-out does */
        BvEnd(2);
        return;
    }
    act = RdcuMsBpHoldTick(since, BvTimeout(BV_TICK_MS, BvBlockTimerEntry, Gen) != 0);
    if (act == RDCUMS_BP_HOLD_END_REARM && RdcuMsBpTxFailed((RDCUMS_BP_TX *)&BvTx)) {
        /* no time-out live from here: a hold entered is ended at once,
           a spin may not move to one */
        BvEnd(3);
    }
}

static void __cdecl BvBlockEvent(ULONG Gen)
{
    if (Gen != BvGen || BvPhase == BV_PHASE_IDLE) {
        return;
    }
    BvEvents++;
    if (BvCurThread() != BvHoldThread) {
        BvOtherEvents++;
    }
    if (BvPhase == BV_PHASE_HOLD && !BvSignalled && (long)(BvTime() - BvDeadline) >= 0) {
        BvEnd(1);
    }
}

static void BvSkip(unsigned int Slot, const char *Why)
{
    RDCUMS_BP_LINE l;

    BvBegin(&l, "block-skip");
    RdcuMsBpKey(&l, "slot");
    RdcuMsBpStr(&l, RdcuMsBpSlotName(Slot));
    RdcuMsBpKey(&l, "why");
    RdcuMsBpStr(&l, Why);
    BvPut(&l);
}

/* The first stage: a spin of up to RDCUMS_BP_SPIN_MS by the PIT, the
   time-out armed, nothing blocked; 1 when the event ran meanwhile. */
static int BvSpin(unsigned int Slot)
{
    RDCUMS_BP_LINE l;
    RDCUMS_BP_PIT pit;
    ULONG t0, n;

    RdcuMsBpPitInit(&pit);
    t0 = BvTime();
    for (n = 0; n < BV_SPIN_LOOPS && !RdcuMsBpSpinDone(&pit); n++) {
        unsigned int lo, hi;

        (void)_outp(BV_PIT_COMMAND, BV_PIT_LATCH0);
        lo = (unsigned int)_inp(BV_PIT_COUNTER0) & 0xFFU;
        hi = (unsigned int)_inp(BV_PIT_COUNTER0) & 0xFFU;
        (void)RdcuMsBpPitAdvance(&pit, lo | (hi << 8));
    }
    BvBegin(&l, "spin");
    RdcuMsBpKey(&l, "slot");
    RdcuMsBpStr(&l, RdcuMsBpSlotName(Slot));
    RdcuMsBpKey(&l, "pit-clocks");
    RdcuMsBpDec(&l, pit.Ticks);
    RdcuMsBpKey(&l, "pit-period");
    RdcuMsBpDec(&l, (ULONG)pit.Max + 1UL);
    RdcuMsBpKey(&l, "reads");
    RdcuMsBpDec(&l, n);
    RdcuMsBpKey(&l, "ms");
    RdcuMsBpDec(&l, BvTime() - t0);
    RdcuMsBpKey(&l, "timeouts");
    RdcuMsBpDec(&l, BvTicks);
    RdcuMsBpKey(&l, "events");
    RdcuMsBpDec(&l, BvEvents);
    RdcuMsBpKey(&l, "rearm-failed");
    RdcuMsBpDec(&l, (ULONG)BvTx.RearmFailed);
    BvPut(&l);
    return RdcuMsBpSpinSaysRun(BvTicks, BvEvents, BvTx.RearmFailed);
}

/* The call held for BV_HOLD_MS in its own context, after a spin has shown
   that events run in it. */
static void BvHold(unsigned int Slot, ULONG Thread)
{
    RDCUMS_BP_LINE l;
    ULONG t0, t1;
    int wait;

    BvGen++;
    BvHoldThread = Thread;
    BvTicks = 0;
    BvEvents = 0;
    BvOtherEvents = 0;
    BvDuring = 0;
    BvSignalled = 0;
    BvTx.Hold = 0;
    BvTx.RearmFailed = 0;
    BvDeadline = BvTime() + 0x7FFFFFFFUL;
    BvBlocks.Busy = 1;
    BvPhase = BV_PHASE_SPIN;
    if (BvSem == 0 || BvTimeout(BV_TICK_MS, BvBlockTimerEntry, BvGen) == 0) {
        BvPhase = BV_PHASE_IDLE;
        BvBlocks.Busy = 0;
        BvSkip(Slot, BvSem == 0 ? "no-semaphore" : "no-timeout");
        return;
    }
    if (!BvSpin(Slot)) {
        /* the time-out left pending sees the phase idle and stops */
        BvPhase = BV_PHASE_IDLE;
        BvBlocks.Busy = 0;
        BvSkip(Slot, "events-do-not-run-in-this-context");
        return;
    }
    t0 = BvTime();
    BvTicks = 0;
    BvEvents = 0;
    BvOtherEvents = 0;
    BvDeadline = t0 + BV_HOLD_MS;
    /* the move with the interrupts masked, so that no time-out runs inside
       it: a failure before it refuses the wait, one after it signals the
       semaphore (the interrupts are on here: the spin saw the event run) */
    _disable();
    BvPhase = BV_PHASE_HOLD;
    /* RdcuMsBpTxEnter's rule written out on the volatile fields: the
       compiler moves no call across _enable, but it keeps these accesses
       inside it (read in the optimized build's code) */
    BvTx.Hold = 1;
    wait = !BvTx.RearmFailed;
    _enable();
    if (!wait) {
        /* the time-out lapsed between the spin and the hold: no wait */
        BvPhase = BV_PHASE_IDLE;
        BvTx.Hold = 0;
        BvBlocks.Busy = 0;
        BvSkip(Slot, "timeout-not-set-again");
        return;
    }
    BvBegin(&l, "block-begin");
    RdcuMsBpKey(&l, "slot");
    RdcuMsBpStr(&l, RdcuMsBpSlotName(Slot));
    RdcuMsBpKey(&l, "thr");
    RdcuMsBpHex(&l, Thread, 8);
    BvPut(&l);
    BvSemWait(BvSem);
    t1 = BvTime();
    BvPhase = BV_PHASE_IDLE;
    BvTx.Hold = 0;
    BvBlocks.Busy = 0;
    BvBegin(&l, "block-end");
    RdcuMsBpKey(&l, "slot");
    RdcuMsBpStr(&l, RdcuMsBpSlotName(Slot));
    RdcuMsBpKey(&l, "returned");
    RdcuMsBpStr(&l, "1");
    RdcuMsBpKey(&l, "ms");
    RdcuMsBpDec(&l, t1 - t0);
    RdcuMsBpKey(&l, "ticks");
    RdcuMsBpDec(&l, BvTicks);
    RdcuMsBpKey(&l, "events");
    RdcuMsBpDec(&l, BvEvents);
    RdcuMsBpKey(&l, "other-thread-events");
    RdcuMsBpDec(&l, BvOtherEvents);
    RdcuMsBpKey(&l, "calls-during");
    RdcuMsBpDec(&l, BvDuring);
    RdcuMsBpKey(&l, "by");
    RdcuMsBpStr(&l, BvSignalled == 2 ? "backstop" : (BvSignalled == 3 ? "rearm-failed" : "event"));
    BvPut(&l);
    RdcuMsBpMark(&BvSample);
}

/* ------------------------------------------------------------------ */
/* The hook                                                           */
/* ------------------------------------------------------------------ */

static void BvCallLine(RDCUMS_BP_LINE *L, ULONG Vm, BV_CRS *C, ULONG SysVm, ULONG Thread, ULONG SysThread,
                       ULONG Claims, ULONG Owner, ULONG CritCarry, int Crit, unsigned int Depth)
{
    unsigned int ah = (unsigned int)((C->Eax >> 8) & 0xFFUL);
    unsigned long pc = 0, lba = 0;

    if (RdcuMsBpPacket(ah)) {
        UCHAR *pk = BvV86(Vm, C->Ds, C->Esi);

        pc = BvWord(pk + 2);
        lba = (ULONG)BvWord(pk + 8) | ((ULONG)BvWord(pk + 10) << 16);
    }
    BvBeginAt(L, "i13", Crit);
    RdcuMsBpKey(L, "n");
    RdcuMsBpDec(L, BvSample.Calls);
    RdcuMsBpKey(L, "fn");
    RdcuMsBpStr(L, RdcuMsBpFnName(ah));
    RdcuMsBpKey(L, "ah");
    RdcuMsBpHex(L, ah, 2);
    RdcuMsBpKey(L, "drive");
    RdcuMsBpHex(L, C->Edx & 0xFFUL, 2);
    RdcuMsBpKey(L, "count");
    RdcuMsBpDec(L, RdcuMsBpCount(ah, (unsigned int)(C->Eax & 0xFFUL), pc));
    RdcuMsBpKey(L, "at");
    if (RdcuMsBpPacket(ah)) {
        RdcuMsBpStr(L, "lba:");
        RdcuMsBpHex(L, lba, 8);
    } else {
        RdcuMsBpStr(L, "chs:");
        RdcuMsBpHex(L, C->Ecx & 0xFFFFUL, 4);
        RdcuMsBpStr(L, "/");
        RdcuMsBpHex(L, (C->Edx >> 8) & 0xFFUL, 2);
    }
    RdcuMsBpKey(L, "vm");
    if (Vm == SysVm) {
        RdcuMsBpStr(L, "sys");
    } else {
        RdcuMsBpHex(L, Vm, 8);
    }
    RdcuMsBpKey(L, "thr");
    RdcuMsBpHex(L, Thread, 8);
    RdcuMsBpKey(L, "systhr");
    RdcuMsBpHex(L, SysThread, 8);
    RdcuMsBpKey(L, "crit");
    if (Crit) {
        RdcuMsBpDec(L, Claims);
        RdcuMsBpStr(L, "/");
        RdcuMsBpHex(L, Owner, 8);
        RdcuMsBpStr(L, "/");
        RdcuMsBpDec(L, CritCarry);
    } else {
        RdcuMsBpStr(L, "skipped");
    }
    RdcuMsBpKey(L, "depth");
    RdcuMsBpDec(L, Depth);
    RdcuMsBpKey(L, "vmstat");
    RdcuMsBpHex(L, *(ULONG *)Vm, 8);
    RdcuMsBpKey(L, "vxdexec");
    RdcuMsBpDec(L, (*(ULONG *)Vm & BV_VMSTAT_VXD_EXEC) != 0 ? 1UL : 0UL);
    RdcuMsBpKey(L, "reenter");
    RdcuMsBpDec(L, BvReenter());
    RdcuMsBpKey(L, "csip");
    RdcuMsBpHex(L, C->Cs, 4);
    RdcuMsBpStr(L, ":");
    RdcuMsBpHex(L, C->Eip & 0xFFFFUL, 4);
    RdcuMsBpKey(L, "held");
    RdcuMsBpDec(L, BvBlocks.Busy ? 1UL : 0UL);
}

/* The BIOS's answer awaited for a call logged in full: its entry taken,
   Call_When_VM_Returns installed before the call is passed on. */
static void BvAwait(ULONG Vm, BV_CRS *C, ULONG N)
{
    unsigned int ah = (unsigned int)((C->Eax >> 8) & 0xFFUL);
    unsigned long count = 0, segoff = 0, buf;
    const UCHAR *pk = 0;
    int k;

    if (RdcuMsBpPacket(ah)) {
        pk = BvV86(Vm, C->Ds, C->Esi);
        count = BvWord(pk + 2);
    } else {
        count = RdcuMsBpCount(ah, (unsigned int)(C->Eax & 0xFFUL), 0);
    }
    buf = 0;
    if (RdcuMsBpReadAddr(ah, count, C->Es, (unsigned int)(C->Ebx & 0xFFFFUL), pk, &segoff)) {
        buf = (ULONG)BvV86(Vm, segoff >> 16, segoff & 0xFFFFUL);
    }
    k = RdcuMsBpRetPut(&BvRets, N, ah, buf);
    if (k < 0) {
        return;
    }
    BvWhenReturns(BvRetEntry, (ULONG)k + 1UL, C);
}

static void __cdecl BvRet(ULONG Ref, BV_CRS *C)
{
    RDCUMS_BP_LINE l;
    unsigned int st = (unsigned int)((C->Eax >> 8) & 0xFFUL);
    ULONG carry = C->EFlags & BV_CARRY;
    unsigned long n, ah, buf;

    if (!RdcuMsBpRetGet(&BvRets, Ref - 1UL, &n, &ah, &buf)) {
        return;
    }
    BvBegin(&l, "i13-ret");
    RdcuMsBpKey(&l, "n");
    RdcuMsBpDec(&l, n);
    RdcuMsBpKey(&l, "fn");
    RdcuMsBpStr(&l, RdcuMsBpFnName((unsigned int)ah));
    RdcuMsBpKey(&l, "ah");
    RdcuMsBpHex(&l, st, 2);
    RdcuMsBpKey(&l, "cf");
    RdcuMsBpDec(&l, carry);
    RdcuMsBpKey(&l, "crc");
    if (buf != 0 && carry == 0) {
        RdcuMsBpHex(&l, RdcuMsBpCrc32((const unsigned char *)buf, 512), 8);
    } else {
        RdcuMsBpStr(&l, "-");
    }
    RdcuMsBpKey(&l, "lost");
    RdcuMsBpDec(&l, BvRets.Lost);
    BvPut(&l);
}

#ifdef RDCUMS_OWN
/* The V86 address space of the calling VM for rdcumsbi.c: its high linear
   alias (the VM's own, from the VM handle the hook was entered with), the
   range checked first (below 10FFF0h, no wrap). */
static int BvMemRead(void *Context, unsigned int Seg, unsigned int Off, unsigned char *Bytes, unsigned int Count)
{
    ULONG vm = *(ULONG *)Context;
    UCHAR *p;
    unsigned int i;

    if (!RdcuMsBiRange(Seg, Off, Count)) return 0;
    p = (UCHAR *)(*(ULONG *)(vm + BV_CB_HIGH_LINEAR) + (ULONG)Seg * 16UL + Off);
    for (i = 0; i < Count; i++) Bytes[i] = p[i];
    return 1;
}

static int BvMemWrite(void *Context, unsigned int Seg, unsigned int Off, const unsigned char *Bytes, unsigned int Count)
{
    ULONG vm = *(ULONG *)Context;
    UCHAR *p;
    unsigned int i;

    if (!RdcuMsBiRange(Seg, Off, Count)) return 0;
    p = (UCHAR *)(*(ULONG *)(vm + BV_CB_HIGH_LINEAR) + (ULONG)Seg * 16UL + Off);
    for (i = 0; i < Count; i++) p[i] = Bytes[i];
    return 1;
}

static volatile ULONG BvOwnBusy;        /* a served call runs */
static ULONG BvOwnCalls, BvOwnFailed;   /* served calls, and those answered with an error */

/* The served call's line (plan step H): the first 64 in full, then a count
   every 256. Drive is the caller's DL, Ah and Carry this call's answer,
   Status the saved status written to 40:74h (which queries keep). */
static void BvOwnLine(unsigned int Fn, unsigned int Drive, unsigned int Ah, int Carry,
                      unsigned int Status, int Nested)
{
    RDCUMS_BP_LINE l;

    BvOwnCalls++;
    if (Carry) {
        BvOwnFailed++;
    }
    if (BvOwnCalls <= 64UL) {
        BvBegin(&l, "served");
        RdcuMsBpKey(&l, "n");
        RdcuMsBpDec(&l, BvOwnCalls);
        RdcuMsBpKey(&l, "fn");
        RdcuMsBpHex(&l, Fn, 2);
        RdcuMsBpKey(&l, "drive");
        RdcuMsBpHex(&l, Drive, 2);
        RdcuMsBpKey(&l, "ah");
        RdcuMsBpHex(&l, Ah, 2);
        RdcuMsBpKey(&l, "cf");
        RdcuMsBpDec(&l, (unsigned long)(Carry != 0));
        RdcuMsBpKey(&l, "status");
        RdcuMsBpHex(&l, Status, 2);
        RdcuMsBpKey(&l, "nested");
        RdcuMsBpDec(&l, (unsigned long)(Nested != 0));
        BvPut(&l);
    } else if ((BvOwnCalls & 255UL) == 0) {
        BvBegin(&l, "served-count");
        RdcuMsBpKey(&l, "calls");
        RdcuMsBpDec(&l, BvOwnCalls);
        RdcuMsBpKey(&l, "failed");
        RdcuMsBpDec(&l, BvOwnFailed);
        BvPut(&l);
    }
}

/* A call to a drive the -Own build serves: answered here, 1; any other
   drive, 0 (passed on). One call at a time: a call that finds one running
   (a nested INT 13h, another VM) is answered AAh before anything else is
   read. The status goes to the drive's last status and to 40:74h. */
static ULONG BvOwnServe(ULONG Vm, BV_CRS *C)
{
    RDCUMS_BI_REGS r;
    RDCUMS_BI_MEM m;
    unsigned int status, fn, drive;
    int i, nested;
    ULONG vm = Vm, fl;

    drive = (unsigned int)(C->Edx & 0xFFUL);
    i = RdcuMsOwnDrive(drive);
    if (i < 0) {
        return 0;
    }
    fn = (unsigned int)((C->Eax >> 8) & 0xFFUL);
    /* one served call at a time: the test-and-set with interrupts masked,
       the caller's IF given back */
    _asm {
        pushfd
        pop eax
        mov fl, eax
        cli
    }
    nested = BvOwnBusy != 0;
    BvOwnBusy = 1;
    if (fl & 0x200UL) {
        _asm sti
    }
    r.Ax = (unsigned short)C->Eax; r.Bx = (unsigned short)C->Ebx; r.Cx = (unsigned short)C->Ecx;
    r.Dx = (unsigned short)C->Edx; r.Si = (unsigned short)C->Esi; r.Di = (unsigned short)C->Edi;
    r.Ds = C->Ds; r.Es = C->Es; r.Flags = (unsigned short)C->EFlags;
    m.Context = &vm; m.Read = BvMemRead; m.Write = BvMemWrite;
    status = RdcuMsOwnServeCall(i, nested, &r, &m);
    C->Eax = (C->Eax & 0xFFFF0000UL) | r.Ax;
    C->Ebx = (C->Ebx & 0xFFFF0000UL) | r.Bx;
    C->Ecx = (C->Ecx & 0xFFFF0000UL) | r.Cx;
    C->Edx = (C->Edx & 0xFFFF0000UL) | r.Dx;
    C->EFlags = (C->EFlags & ~1UL) | (r.Flags & 1U);
    *(BvV86(Vm, 0x40, 0x74)) = (UCHAR)status;
    BvOwnLine(fn, drive, (unsigned int)(r.Ax >> 8), (r.Flags & 1U) != 0, status, nested);
    if (!nested) {
        BvOwnBusy = 0;
    }
    return 1;
}
#endif

static ULONG __cdecl BvHook(ULONG Vm, BV_CRS *C)
{
    unsigned int depth;
    ULONG served = 0;

    depth = ++BvDepth;
#ifdef RDCUMS_OWN
    served = BvOwnServe(Vm, C);
#endif
    if (!served) {
        BvHookCall(Vm, C, depth);
    }
    BvDepth--;
    return served;
}

/* A call to the hook: Depth its entries in progress, this one included. */
static void BvHookCall(ULONG Vm, BV_CRS *C, unsigned int Depth)
{
    RDCUMS_BP_LINE l;
    unsigned int ah = (unsigned int)((C->Eax >> 8) & 0xFFUL);
    unsigned int dl = (unsigned int)(C->Edx & 0xFFUL);
    unsigned int sample, act = 0;
    ULONG sysvm, thread, systhread, owner = 0, claims = 0, cf = 0;
    int other, may, full = 0;
    ULONG n;

    BvAllCalls++;
    if (!RdcuMsBpHardDisk(dl)) {
        return;
    }
    /* entered again, or at interrupt time: no synchronous service and no
       hold (Get_VMM_Reenter_Count is asynchronous) */
    may = RdcuMsBpMayCall(Depth, BvReenter());
    if (may) {
        BvWatch("hook");
    }
    if (BvBlocks.Busy) {
        BvDuring++;
    }
    sample = RdcuMsBpSample(&BvSample, ah);
    n = BvSample.Calls;             /* this call's number, before any hold */
    /* Get_Sys_VM_Handle is asynchronous; the thread services are asked
       only where any service may be */
    sysvm = BvSysVm();
    thread = may ? BvCurThread() : 0;
    systhread = may ? BvSysThread() : 0;
    other = Vm != sysvm || thread != systhread;
    if (may) {
        cf = BvCrit(&owner, &claims);
        act = RdcuMsBpBlockWhich(&BvBlocks, dl, BvInitDone, claims != 0, other, BvPollEvents >= BV_EVENTS_SEEN);
    }
    if (sample == RDCUMS_BP_FULL || RDCUMS_BP_ACT(act) != RDCUMS_BP_ACT_NONE || BvBlocks.Busy || !may) {
        BvCallLine(&l, Vm, C, sysvm, thread, systhread, claims, owner, cf, may, Depth);
        BvPut(&l);
        full = 1;
    } else if (sample == RDCUMS_BP_SUMMARY) {
        BvBegin(&l, "i13-summary");
        RdcuMsBpKey(&l, "n");
        RdcuMsBpDec(&l, BvSample.Calls);
        RdcuMsBpKey(&l, "reads");
        RdcuMsBpDec(&l, BvSample.Reads);
        RdcuMsBpKey(&l, "writes");
        RdcuMsBpDec(&l, BvSample.Writes);
        RdcuMsBpKey(&l, "others");
        RdcuMsBpDec(&l, BvSample.Others);
        RdcuMsBpKey(&l, "all");
        RdcuMsBpDec(&l, BvAllCalls);
        BvPut(&l);
    }
    switch (RDCUMS_BP_ACT(act)) {
    case RDCUMS_BP_ACT_BLOCK:
        BvHold(RDCUMS_BP_ACT_SLOT(act), thread);
        break;
    case RDCUMS_BP_ACT_LOG_CRIT:
    case RDCUMS_BP_ACT_LOG_IDLE:
        BvBegin(&l, "block-skip");
        RdcuMsBpKey(&l, "slot");
        RdcuMsBpStr(&l, RdcuMsBpSlotName(RDCUMS_BP_ACT_SLOT(act)));
        RdcuMsBpKey(&l, "why");
        RdcuMsBpStr(&l, RDCUMS_BP_ACT(act) == RDCUMS_BP_ACT_LOG_CRIT ? "crit-held" : "no-event-yet");
        RdcuMsBpKey(&l, "crit");
        RdcuMsBpDec(&l, claims);
        RdcuMsBpKey(&l, "pollevents");
        RdcuMsBpDec(&l, BvPollEvents);
        BvPut(&l);
        break;
    default:
        break;
    }
    if (full && may) {
        BvAwait(Vm, C, n);
    }
}

/* ------------------------------------------------------------------ */
/* The init state's poll (U2)                                         */
/* ------------------------------------------------------------------ */

static void __cdecl BvPollTimer(void)
{
    BvPollTicks++;
    BvGlobalEvent(BvPollEventEntry, 0);
    if (BvTime() - BvStart < BV_POLL_FOR_MS) {
        (void)BvTimeout(BV_POLL_MS, BvPollTimerEntry, 0);
    }
}

static void __cdecl BvPollEvent(void)
{
    RDCUMS_BP_LINE l;

    BvPollEvents++;
    if (BvPollEvents == 1) {
        BvBegin(&l, "first-event");
        RdcuMsBpKey(&l, "thr");
        RdcuMsBpHex(&l, BvCurThread(), 8);
        RdcuMsBpKey(&l, "ticks");
        RdcuMsBpDec(&l, BvPollTicks);
        BvPut(&l);
    }
    BvWatch("poll");
}

/* ------------------------------------------------------------------ */
/* The control procedure                                              */
/* ------------------------------------------------------------------ */

static void BvDeviceInit(ULONG Vm)
{
    RDCUMS_BP_LINE l;
    ULONG hooked, poll;

    BvStart = BvTime();
    BvBegin(&l, "device-init");
    RdcuMsBpKey(&l, "vm");
    RdcuMsBpHex(&l, Vm, 8);
    RdcuMsBpKey(&l, "sysvm");
    RdcuMsBpHex(&l, BvSysVm(), 8);
    RdcuMsBpKey(&l, "thr");
    RdcuMsBpHex(&l, BvCurThread(), 8);
    BvPut(&l);
    BvWatch("device-init");
    BvScan(BvCurVm());
    BvSem = BvSemCreate();
    /* the hook first, passing every call on until a drive is matched; with
       no hook nothing of ours is taken, so no controller the BIOS serves is
       lost with every call still sent to the BIOS (plan step B) */
    hooked = BvHookV86(0x13, BvHookEntry);
#ifdef RDCUMS_OWN
    if (hooked == 0) {
        RdcuMsOwn();                /* after the scan and the hook, take our controllers */
    } else {
        RdcuMsBhLog("rdcumsbv: INT 13h not hooked: no controller taken");
    }
#endif
    poll = BvTimeout(BV_POLL_MS, BvPollTimerEntry, 0);
    BvBegin(&l, "hooked");
    RdcuMsBpKey(&l, "int13");
    RdcuMsBpStr(&l, hooked == 0 ? "yes" : "refused");
    RdcuMsBpKey(&l, "semaphore");
    RdcuMsBpHex(&l, BvSem, 8);
    RdcuMsBpKey(&l, "poll");
    RdcuMsBpHex(&l, poll, 8);
    BvPut(&l);
}

static ULONG __cdecl BvControl(ULONG Msg, ULONG Vm)
{
    RDCUMS_BP_LINE l;

    switch (Msg) {
    case BV_SYS_CRITICAL_INIT:
        BvBegin(&l, "sys-critical-init");
        BvPut(&l);
        break;
    case BV_DEVICE_INIT:
        BvDeviceInit(Vm);
        break;
    case BV_INIT_COMPLETE:
        BvInitDone = 1;
        BvBegin(&l, "init-complete");
        RdcuMsBpKey(&l, "calls");
        RdcuMsBpDec(&l, BvSample.Calls);
        RdcuMsBpKey(&l, "all");
        RdcuMsBpDec(&l, BvAllCalls);
        RdcuMsBpKey(&l, "polls");
        RdcuMsBpDec(&l, BvPollTicks);
        RdcuMsBpKey(&l, "pollevents");
        RdcuMsBpDec(&l, BvPollEvents);
        BvPut(&l);
        RdcuMsBpMark(&BvSample);
        BvWatch("init-complete");
        break;
    case BV_SYSTEM_EXIT:
    case BV_SYS_CRITICAL_EXIT:
        BvBegin(&l, Msg == BV_SYSTEM_EXIT ? "system-exit" : "sys-critical-exit");
        RdcuMsBpKey(&l, "calls");
        RdcuMsBpDec(&l, BvSample.Calls);
        BvPut(&l);
        break;
    default:
        break;
    }
    /* nothing refused: the start goes on whatever the probe read */
    return 0;
}
