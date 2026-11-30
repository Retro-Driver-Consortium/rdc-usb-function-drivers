/*
 * rdcuhc9v.c - the VxD calls of the keyboard and pointer upper side of the
 * HID class stand-in on Windows 95 (design record 0035, section 2.1;
 * question 676): every call the image makes to VMM, VKD and VMOUSE, each an
 * int 20h site in the form the DDK's VxDCall emits (CD 20 and the service
 * dword). The VMM enters the System VM event and the two VMOUSE service
 * hooks. x86 alone, and entered only once the platform helper has said VMM (record
 * 0021) and Get_VMM_Version has answered 4.00 or later: on NT no line of it
 * runs. The side's part with no system header (rdcuhc9p.c) reaches it only
 * through RDCU95_VXD, which the WDM file fills.
 *
 * The service numbers, the control block's fields, the flags and the
 * registers are the Windows 95 DDK's (INC32\VMM.INC, VKD.INC, VMD.INC;
 * DOCS\DESGUIDE\MOUSE.DOC, KEYCNT.DOC), stated here by value, nothing of
 * the kit included:
 *
 *   Get_VMM_Version            00010000h   AX the version
 *   Get_Sys_VM_Handle          00010003h   EBX the system VM
 *   Call_Priority_VM_Event     00010014h   EAX boost, EBX VM, ECX flags,
 *                                          EDX reference, ESI callback,
 *                                          EDI time-out
 *   Hook_Device_Service        00010090h   EAX service, ESI hook body;
 *                                          carry set on failure
 *   VMM_GetSystemInitState     00010111h   EAX the state
 *   VKD_Force_Keys             000D0007h   ESI bytes, ECX count; carry set
 *                                          when full, ECX the bytes left
 *   VKD_Get_Kbd_Owner          000D0008h   EBX the focus VM
 *   VMD_Get_Version            000C0000h   AX the version, carry clear
 *   VMD_Post_Pointer_Message   000C0003h   ESI, EDI motion, AL buttons,
 *                                          EDX a Mouse_Instance
 *   VMD_Set_Mouse_Data         000C0006h   AH type, AL IRQ, EBX BallPoint
 *                                          flag, ECX its id, DH buttons,
 *                                          DL port
 *   VMD_Get_Mouse_Data         000C0007h   AH type, AL IRQ, ECX, DH, DL
 *   VMD_Manipulate_Pointer_Message (hook) 000C0008h   AL status,
 *                                          EDX Mouse_Instance, ESI/EDI motion
 *   VMD_Set_Middle_Button (hook) 000C0009h  BL status, BH middle result
 *   VMD_Post_Absolute_Pointer_Message  000C000Bh   ESI, EDI position,
 *                                          AL buttons
 *
 * As WINUSB 1.4-pre's src/vxd/vxdent.asm (SHA-256 be73461f...) makes the
 * same calls (vmm_priority_event, vkd_force_keys, vkd_kbd_owner,
 * vmm_init_state, thk_vmevent): High_Pri_Device_Boost with
 * PEF_Wait_For_STI and PEF_Always_Sched, and an event entry that keeps
 * every register and clears the direction flag; nothing of its code is
 * taken. Each call out keeps EBX, ESI, EDI and EBP; the VMM rewrites each
 * site in place at its first call (rdc-winwdm record 0020, section 3.9).
 *
 * Built with MSVC 6.0 and the Windows 2000 DDK in the x86 image alone.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "rdcuhc9p.h"

#if !defined(_M_IX86)
#error rdcuhc9v.c is built for x86 alone
#endif

/* VMM.INC's High_Pri_Device_Boost (1000h) and PEF_WAIT_FOR_STI | PEF_ALWAYS_SCHED (9) are written
   in Rdcu95VAskMouse's site, where a C suffix would not assemble */
#define V9_BIOS_SHIFT               0x417UL         /* the BIOS shift byte, at 0:0417h */

/* VMD.INC's MIF_Alloc, MIF_Active, MIF_Detected and MIF_OTHERMOUSE */
#define V9_MI_FLAGS                 0x0807

#pragma pack(push, 1)
typedef struct V9MouseInstanceS {   /* Mouse_Instance (VMD.INC; MOUSE.DOC) */
    USHORT Flags;
    USHORT IoBase;
    UCHAR  Irq;
    UCHAR  Port;
    USHORT Type;
    ULONG  Reference;
    ULONG  DevNode;
    ULONG  IrqHandle;
    ULONG  HwInt;
    ULONG  Reset;
    ULONG  Disable;
    ULONG  Initialize;
    ULONG  LoadHandle;
} V9_MOUSE_INSTANCE;

/* The control block a VM handle points to (VMM.INC, cb_s): its first two fields */
typedef struct V9CbS {
    ULONG  VmStatus;
    ULONG  HighLinear;
} V9_CB;
#pragma pack(pop)

/* The side's own, named by every relative post (record 0035, section 2.5) */
static V9_MOUSE_INSTANCE V9Instance = { V9_MI_FLAGS, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };

/* ------------------------------------------------------------------ */
/* Asked once, before the table is filled                             */
/* ------------------------------------------------------------------ */

ULONG Rdcu95VmmVersion(void)
{
    ULONG v;

    _asm {
        push ebx
        push esi
        push edi
        push ebp
        int 20h
        _emit 0x00
        _emit 0x00
        _emit 0x01
        _emit 0x00
        pop ebp
        mov v, eax
        pop edi
        pop esi
        pop ebx
    }
    return v & 0xFFFF;
}

int Rdcu95VmdAnswers(void)
{
    ULONG v;
    ULONG cf;

    _asm {
        push ebx
        push esi
        push edi
        push ebp
        xor eax, eax
        int 20h
        _emit 0x00
        _emit 0x00
        _emit 0x0C
        _emit 0x00
        pop ebp
        sbb ecx, ecx
        mov cf, ecx
        mov v, eax
        pop edi
        pop esi
        pop ebx
    }
    return cf == 0 && (v & 0xFFFF) != 0;
}

/* ------------------------------------------------------------------ */
/* The table's VxD entries                                            */
/* ------------------------------------------------------------------ */

/* The side's lock: the processor's interrupt flag, kept and cleared (record 0035, section 2.5) */
ULONG Rdcu95VLock(void *Ctx)
{
    ULONG f;

    (void)Ctx;
    _asm {
        pushfd
        cli
        pop eax
        mov f, eax
    }
    return f;
}

void Rdcu95VUnlock(void *Ctx, ULONG Saved)
{
    (void)Ctx;
    _asm {
        push Saved
        popfd
    }
}

ULONG Rdcu95VInitState(void *Ctx)
{
    ULONG s;

    (void)Ctx;
    _asm {
        push ebx
        push esi
        push edi
        push ebp
        int 20h
        _emit 0x11
        _emit 0x01
        _emit 0x01
        _emit 0x00
        pop ebp
        mov s, eax
        pop edi
        pop esi
        pop ebx
    }
    return s;
}

ULONG Rdcu95VSysVm(void *Ctx)
{
    ULONG vm;

    (void)Ctx;
    _asm {
        push ebx
        push esi
        push edi
        push ebp
        int 20h
        _emit 0x03
        _emit 0x00
        _emit 0x01
        _emit 0x00
        pop ebp
        mov vm, ebx
        pop edi
        pop esi
        pop ebx
    }
    return vm;
}

ULONG Rdcu95VFocusVm(void *Ctx)
{
    ULONG vm;

    (void)Ctx;
    _asm {
        push ebx
        push esi
        push edi
        push ebp
        xor ebx, ebx
        int 20h
        _emit 0x08
        _emit 0x00
        _emit 0x0D
        _emit 0x00
        pop ebp
        mov vm, ebx
        pop edi
        pop esi
        pop ebx
    }
    return vm;
}

/* A VM handle is the address of its control block */
ULONG Rdcu95VVmStatus(void *Ctx, ULONG Vm)
{
    (void)Ctx;
    return ((const V9_CB *)Vm)->VmStatus;
}

ULONG Rdcu95VBiosShift(void *Ctx, ULONG Vm)
{
    (void)Ctx;
    return *(const volatile UCHAR *)(((const V9_CB *)Vm)->HighLinear + V9_BIOS_SHIFT);
}

ULONG Rdcu95VForceKeys(void *Ctx, const UCHAR *Bytes, ULONG Count)
{
    ULONG left;

    (void)Ctx;
    _asm {
        push ebx
        push esi
        push edi
        push ebp
        mov esi, Bytes
        mov ecx, Count
        int 20h
        _emit 0x07
        _emit 0x00
        _emit 0x0D
        _emit 0x00
        pop ebp
        jc v9full
        xor ecx, ecx
    v9full:
        mov left, ecx
        pop edi
        pop esi
        pop ebx
    }
    return left;
}

/* The mapper receives the queued event's raw status and its Mouse_Instance.
   Retail MSMOUSE maps the state down to two buttons before VMOUSE calls
   VMD_Set_Middle_Button. Carry the USB bit between those two calls, where
   the event's origin is known, independently of the submitting thread. */
/* For the session, WINWDM keeps this library's ordinary code and data
   locked and mapped. The VMM retains these entries and writes the chain
   cells; keep them out of pageable or discardable sections. */
static ULONG V9MapChain;
static ULONG V9MiddleChain;
static UCHAR V9MiddleSample;  /* 0: no sample, 1: USB up, 2: USB down */
static ULONG V9MiddleReturn;
static ULONG V9MiddleStack;

/* In retail RTM and OSR2 VMOUSE, the relative worker's mapper return is at
   0A11h and its middle service returns to 0B94h in the same object. Both
   service calls enter with the same stack depth. Match both so other calls
   to the middle service cannot take this worker's sample. */
#ifndef V9_REL_MIDDLE_DELTA
#define V9_REL_MIDDLE_DELTA 183h
#endif

static __declspec(naked) void V9MapHook(void)
{
    _asm {
        _emit 0xEB               ; retail DDK HOOK_PROC prefix
        _emit 0x06
        jmp dword ptr [V9MapChain]
        pushfd
        cmp edx, offset V9Instance
        je v9usbMap
        popfd
        mov byte ptr [V9MiddleSample], 0
        jmp dword ptr [V9MapChain]
    v9usbMap:
        popfd
        push eax                 ; raw AL, before the mapper runs
        call dword ptr [V9MapChain]
        pushfd
        push eax                 ; preserve the mapper's result
        lea eax, [esp+12]        ; the mapper service's entry stack
        mov dword ptr [V9MiddleStack], eax
        mov eax, dword ptr [eax]
        add eax, V9_REL_MIDDLE_DELTA
        mov dword ptr [V9MiddleReturn], eax
        pop eax
        test byte ptr [esp+4], RDCU95_VMD_MIDDLE
        setnz byte ptr [V9MiddleSample]
        inc byte ptr [V9MiddleSample]
        popfd
        lea esp, [esp+4]         ; keep the mapper's flags and outputs
        ret
    }
}

static __declspec(naked) void V9MiddleHook(void)
{
    _asm {
        _emit 0xEB
        _emit 0x06
        jmp dword ptr [V9MiddleChain]
        pushfd
        push eax
        lea eax, [esp+8]
        cmp eax, dword ptr [V9MiddleStack]
        jne v9middleOrigin
        mov eax, dword ptr [eax]
        cmp eax, dword ptr [V9MiddleReturn]
    v9middleOrigin:
        pop eax
        jne v9nativeMiddle
        cmp byte ptr [V9MiddleSample], 0
        jz v9nativeMiddle
        cmp byte ptr [V9MiddleSample], 1
        mov byte ptr [V9MiddleSample], 0
        mov bh, 0
        je v9middleDone
        mov bh, 4
    v9middleDone:
        popfd
        ret
    v9nativeMiddle:
        popfd
        jmp dword ptr [V9MiddleChain]
    }
}

/* HOOK_PROC starts with EB 06 FF 25 and the relocated chain cell address.
   Reject an incremental-link thunk or a changed prefix before giving the
   VMM an entry point. This x86 unit reads the prefix as two dwords. */
static const UCHAR *V9HookBody(const UCHAR *Entry, const ULONG *Chain)
{
    const ULONG *prefix = (const ULONG *)Entry;

    if (prefix[0] != 0x25FF06EBUL || prefix[1] != (ULONG)Chain) {
        return 0;
    }
    return Entry + 2 * sizeof(*prefix);
}

static int V9HookService(ULONG Service, const UCHAR *Body)
{
    int installed;

    _asm {
        push ebx
        push esi
        push edi
        push ebp
        mov eax, Service
        mov esi, Body
        int 20h
        _emit 0x90               ; Hook_Device_Service
        _emit 0x00
        _emit 0x01
        _emit 0x00
        sbb eax, eax
        inc eax
        pop ebp
        mov installed, eax
        pop edi
        pop esi
        pop ebx
    }
    return installed;
}

int Rdcu95VInstallMiddle(void)
{
    const UCHAR *middle = V9HookBody((const UCHAR *)(ULONG)V9MiddleHook, &V9MiddleChain);
    const UCHAR *map = V9HookBody((const UCHAR *)(ULONG)V9MapHook, &V9MapChain);

    if (middle == 0 || map == 0 || !V9HookService(0x000C0009UL, middle)) {
        return RDCU95_HOOKS_NONE;
    }
    /* The middle hook passes through until the mapper supplies a sample. */
    if (!V9HookService(0x000C0008UL, map)) {
        return RDCU95_HOOKS_MIDDLE_ONLY;
    }
    return RDCU95_HOOKS_BOTH;
}


static ULONG V9ReadMouseData(ULONG *Data, ULONG *BallPointId)
{
    ULONG a;
    ULONG d;
    ULONG id;

    _asm {
        push ebx
        push esi
        push edi
        push ebp
        int 20h
        _emit 0x07
        _emit 0x00
        _emit 0x0C
        _emit 0x00
        pop ebp
        mov a, eax
        mov d, edx
        mov id, ecx
        pop edi
        pop esi
        pop ebx
    }
    *Data = d;
    *BallPointId = id;
    return a;
}

ULONG Rdcu95VMouseType(void *Ctx)
{
    ULONG d, id;

    (void)Ctx;
    return (V9ReadMouseData(&d, &id) >> 8) & 0xFF;
}

static void V9WriteMouseData(ULONG TypeIrq, ULONG Data, ULONG BallPointId)
{
    /* VMD_Get_Mouse_Data gives zero when the registered mouse is not a BallPoint. */
    ULONG ballPoint = BallPointId != 0;

    _asm {
        push ebx
        push esi
        push edi
        push ebp
        mov eax, TypeIrq
        mov edx, Data
        mov ebx, ballPoint
        mov ecx, BallPointId
        int 20h
        _emit 0x06
        _emit 0x00
        _emit 0x0C
        _emit 0x00
        pop ebp
        pop edi
        pop esi
        pop ebx
    }
}

void Rdcu95VMouseData(void *Ctx, ULONG Type, ULONG Irq, ULONG Buttons)
{
    (void)Ctx;
    V9WriteMouseData(((Type & 0xFF) << 8) | (Irq & 0xFF), (Buttons & 0xFF) << 8, 0);
}

static ULONG V9ThirdButtonData(ULONG TypeIrq, ULONG Data)
{
    if ((TypeIrq & 0xFF00) != 0 && (Data & 0xFF00) < 0x0300) {
        return (Data & ~0xFF00UL) | 0x0300;
    }
    return Data;
}

static void V9AnnounceMiddle(void)
{
    ULONG data, id;
    ULONG typeIrq = V9ReadMouseData(&data, &id);
    ULONG updated = V9ThirdButtonData(typeIrq, data);

    /* VMOUSE passes its shared count to USER, which ignores third-button
       transitions with a two-button count. Keep the registered mouse's
       type, IRQ, port and reported BallPoint ID when raising the count. */
    if (updated != data) {
        V9WriteMouseData(typeIrq, updated, id);
    }
}


static int V9ShouldAnnounceMiddle(ULONG Buttons, ULONG MapChain)
{
    return (Buttons & RDCU95_VMD_MIDDLE) != 0 && MapChain != 0;
}

void Rdcu95VPostRel(void *Ctx, LONG DeltaX, LONG DeltaY, ULONG Buttons)
{
    (void)Ctx;
    if (V9ShouldAnnounceMiddle(Buttons, V9MapChain)) {
        V9AnnounceMiddle();
    }
    _asm {
        push ebx
        push esi
        push edi
        push ebp
        mov esi, DeltaX
        mov edi, DeltaY
        mov eax, Buttons
        lea edx, V9Instance
        int 20h
        _emit 0x03
        _emit 0x00
        _emit 0x0C
        _emit 0x00
        pop ebp
        pop edi
        pop esi
        pop ebx
    }
}

void Rdcu95VPostAbs(void *Ctx, LONG X, LONG Y, ULONG Buttons)
{
    (void)Ctx;
    _asm {
        push ebx
        push esi
        push edi
        push ebp
        mov esi, X
        mov edi, Y
        mov eax, Buttons
        int 20h
        _emit 0x0B
        _emit 0x00
        _emit 0x0C
        _emit 0x00
        pop ebp
        pop edi
        pop esi
        pop ebx
    }
}

/* ------------------------------------------------------------------ */
/* The System VM event                                                */
/* ------------------------------------------------------------------ */

/* The event's body: the reference data is the side the table's Ctx names */
static void __cdecl V9EventBody(RDCU95_INPUT *In)
{
    Rdcu95MouseTurn(In);
}

/* Entered by the VMM with EBX the VM, EDX the reference data, EBP the client registers: every
   register kept, the direction flag cleared before compiled code runs */
static __declspec(naked) void V9EventEntry(void)
{
    _asm {
        pushad
        cld
        push edx
        call V9EventBody
        add esp, 4
        popad
        ret
    }
}

/* Ctx is the side (RDCU95_INPUT): the event's reference data. The VMM holds the entry's address
   only while the event is scheduled; the image is kept for the session (R3) */
void Rdcu95VAskMouse(void *Ctx)
{
    ULONG sys = Rdcu95VSysVm(Ctx);

    _asm {
        push ebx
        push esi
        push edi
        push ebp
        mov eax, 1000h          ; High_Pri_Device_Boost
        mov ebx, sys
        mov ecx, 9              ; PEF_WAIT_FOR_STI | PEF_ALWAYS_SCHED
        mov edx, Ctx
        lea esi, V9EventEntry
        xor edi, edi
        int 20h
        _emit 0x14
        _emit 0x00
        _emit 0x01
        _emit 0x00
        pop ebp
        pop edi
        pop esi
        pop ebx
    }
}
