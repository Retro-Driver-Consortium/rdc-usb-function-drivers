/*
 * rdcuhc9v.c - the VxD calls of the keyboard and pointer upper side of the
 * HID class stand-in on Windows 95 (design record 0035, section 2.1;
 * question 676): every call the image makes to VMM, VKD, VMOUSE and SHELL, each an
 * int 20h site in the form the DDK's VxDCall emits (CD 20 and the service
 * dword). The VMM enters the System VM event and the two VMOUSE service
 * hooks. x86 alone, and entered only once the platform helper has said VMM (record
 * 0021) and Get_VMM_Version has answered 4.00 or later: on NT no line of it
 * runs. The side's part with no system header (rdcuhc9p.c) reaches it only
 * through RDCU95_VXD, which the WDM file fills.
 *
 * The service numbers, the control block's fields, the flags and the
 * registers are the Windows 95 DDK's (INC32\VMM.INC, VKD.INC, VMD.INC, SHELL.INC;
 * DOCS\DESGUIDE\MOUSE.DOC, KEYCNT.DOC), stated here by value, nothing of
 * the kit included:
 *
 *   Get_VMM_Version            00010000h   AX the version
 *   Get_Cur_VM_Handle          00010001h   EBX the current VM
 *   Get_Sys_VM_Handle          00010003h   EBX the system VM
 *   Call_Priority_VM_Event     00010014h   EAX boost, EBX VM, ECX flags,
 *                                          EDX reference, ESI callback,
 *                                          EDI time-out
 *   Simulate_Far_Call          00010048h   ECX selector, EDX offset
 *   Begin_Nest_Exec            00010083h   EBX VM, EBP client frame
 *   Resume_Exec                00010085h   EBX VM, EBP client frame
 *   End_Nest_Exec              00010086h   EBX VM, EBP client frame
 *   Save_Client_State          0001008Dh   EDI saved frame
 *   Restore_Client_State       0001008Eh   ESI saved frame
 *   Hook_Device_Service        00010090h   EAX service, ESI hook body;
 *                                          carry set on failure
 *   VMM_GetSystemInitState     00010111h   EAX the state
 *   VKD_Force_Keys             000D0007h   ESI bytes, ECX count; carry set
 *                                          when full, ECX the bytes left
 *   VKD_Get_Kbd_Owner          000D0008h   EBX the focus VM
 *   VMD_Get_Version            000C0000h   AX the version, carry clear
 *   VMD_Get_Mouse_Owner        000C0002h   EBX the mouse owner
 *   VMD_Post_Pointer_Message   000C0003h   ESI, EDI motion, AL buttons,
 *                                          EDX a Mouse_Instance
 *   VMD_Set_Mouse_Data         000C0006h   AH type, AL IRQ, EBX BallPoint
 *                                          flag, ECX its id, DH buttons,
 *                                          DL port
 *   VMD_Get_Mouse_Data         000C0007h   AH type, AL IRQ, ECX, DH, DL
 *   VMD_Manipulate_Pointer_Message (hook) 000C0008h   AL status,
 *                                          EDX Mouse_Instance, ESI/EDI motion
 *   VMD_Set_Middle_Button (hook) 000C0009h  BL status, BH middle result
 *   _SHELL_CallAtAppyTime      0017000Eh   C stack: callback, reference,
 *                                          flags, optional timeout
 *   _SHELL_LoadLibrary         00170015h   C stack: module name
 *   _SHELL_FreeLibrary         00170016h   C stack: module handle
 *   _SHELL_GetProcAddress      00170017h   C stack: module handle, export
 *
 * The VMM client-state services below follow VMM.INC and the VPOSTD
 * sample's service order, as recorded in record 0035, section 2.5.
 *
 * As WINUSB 1.4-pre's src/vxd/vxdent.asm (SHA-256 be73461f...) makes the
 * same calls (vmm_priority_event, vkd_force_keys, vkd_kbd_owner,
 * vmm_init_state, thk_vmevent): High_Pri_Device_Boost with
 * PEF_Wait_For_STI and PEF_Always_Sched, and an event entry that keeps
 * every register and clears the direction flag; nothing of its code is
 * taken. Each C-callable wrapper keeps EBX, ESI, EDI and EBP. The VMM
 * rewrites each site in place at its first call (rdc-winwdm record 0020, section 3.9).
 *
 * Built with MSVC 6.0 and the Windows 2000 DDK in the x86 image alone.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "rdcuhc9p.h"
#include <stddef.h>

#if !defined(_M_IX86)
#error rdcuhc9v.c is built for x86 alone
#endif

/* VMM.INC: keep USER out of a critical section and nested execution. */
#define V9_EVENT_FLAGS (0x01 | 0x02 | 0x08 | 0x40) /* PEF_WAIT_FOR_STI,
    PEF_WAIT_NOT_CRIT, PEF_ALWAYS_SCHED, PEF_WAIT_NOT_NESTED_EXEC */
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
/* VMM.INC Client_Reg_Struc, including its alternate return frame. */
typedef struct V9ClientRegsS {
    ULONG Edi, Esi, Ebp, Reserved, Ebx, Edx, Ecx, Eax, Error, Eip;
    USHORT Cs, CsPad;
    ULONG Flags, Esp;
    USHORT Ss, SsPad, Es, EsPad, Ds, DsPad, Fs, FsPad, Gs, GsPad;
    ULONG AltEip;
    USHORT AltCs, AltCsPad;
    ULONG AltFlags, AltEsp;
    USHORT AltSs, AltSsPad, AltEs, AltEsPad, AltDs, AltDsPad;
    USHORT AltFs, AltFsPad, AltGs, AltGsPad;
} V9_CLIENT_REGS;
#pragma pack(pop)

typedef char V9ClientRegsLayout[
    sizeof(V9_CLIENT_REGS) == 0x6C &&
    offsetof(V9_CLIENT_REGS, Edi) == 0 &&
    offsetof(V9_CLIENT_REGS, Esi) == 4 &&
    offsetof(V9_CLIENT_REGS, Ebx) == 0x10 &&
    offsetof(V9_CLIENT_REGS, Edx) == 0x14 &&
    offsetof(V9_CLIENT_REGS, Ecx) == 0x18 &&
    offsetof(V9_CLIENT_REGS, Eax) == 0x1C ? 1 : -1];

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

static ULONG V9PostedButtons;

void Rdcu95VPostRel(void *Ctx, LONG DeltaX, LONG DeltaY, ULONG Buttons)
{
    (void)Ctx;
    V9PostedButtons = Buttons;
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

enum V9LookupState { V9_LOOKUP_IDLE, V9_LOOKUP_PENDING, V9_LOOKUP_FALLBACK };
static enum V9LookupState V9Lookup;
static ULONG V9UserMouse;
static int V9TabletKnown;
static LONG V9TabletX, V9TabletY;
static const char V9UserModule[] = "USER.EXE";
static const char V9UserEntry[] = "MOUSE_EVENT";

static void __cdecl V9ResolveMouse(ULONG Ref)
{
    ULONG module, proc = 0;
    _asm {
        push ebx
        push esi
        push edi
        push ebp
        push offset V9UserModule
        int 20h
        _emit 0x15
        _emit 0x00
        _emit 0x17
        _emit 0x00
        add esp, 4
        pop ebp
        pop edi
        pop esi
        pop ebx
        mov module, eax
    }
    if (module >= 32) {
        _asm {
            push ebx
            push esi
            push edi
            push ebp
            push offset V9UserEntry
            push module
            int 20h
            _emit 0x17
            _emit 0x00
            _emit 0x17
            _emit 0x00
            add esp, 8
            pop ebp
            pop edi
            pop esi
            pop ebx
            mov proc, eax

            push ebx
            push esi
            push edi
            push ebp
            push module
            int 20h
            _emit 0x16
            _emit 0x00
            _emit 0x17
            _emit 0x00
            add esp, 4
            pop ebp
            pop edi
            pop esi
            pop ebx
        }
    }
    V9UserMouse = (proc >> 16) != 0 ? proc : 0;
    V9Lookup = V9UserMouse != 0 ? V9_LOOKUP_IDLE : V9_LOOKUP_FALLBACK;
    Rdcu95ResumeMouse((RDCU95_INPUT *)Ref);
}

static __declspec(naked) void __cdecl V9ResolveMouseEntry(ULONG Ref)
{
    (void)Ref;
    _asm {
        cld
        push dword ptr [esp+4]
        call V9ResolveMouse
        add esp, 4
        ret
    }
}

static int V9RequestMouse(RDCU95_INPUT *Input)
{
    ULONG queued;

    _asm {
        push ebx
        push esi
        push edi
        push ebp
        push 0
        push 0
        push Input
        push offset V9ResolveMouseEntry
        int 20h
        _emit 0x0E
        _emit 0x00
        _emit 0x17
        _emit 0x00
        add esp, 16
        pop ebp
        pop edi
        pop esi
        pop ebx
        mov queued, eax
    }
    return queued != 0;
}

/* USER's Mouse_Event takes normalized axes in BX/CX. Its absolute
   move bit is in AH, beyond the Win95 VMOUSE absolute service's AL. */
static void V9CallUserMouse(LONG X, LONG Y)
{
    V9_CLIENT_REGS state;
    ULONG proc = V9UserMouse;
    _asm {
        push ebx
        push esi
        push edi
        push ebp
        lea edi, state
        push edi
        mov esi, X
        mov ecx, Y
        push proc
        push ecx
        push esi
        int 20h                 ; Get_Cur_VM_Handle
        _emit 0x01
        _emit 0x00
        _emit 0x01
        _emit 0x00
        mov edi, [esp+12]      ; saved frame address
        mov ebp, [ebx+8]       ; CB_Client_Pointer
        push ebx
        push ebp
        int 20h                 ; Save_Client_State
        _emit 0x8D
        _emit 0x00
        _emit 0x01
        _emit 0x00
        pop ebp
        pop ebx
        push ebx
        push ebp
        int 20h                 ; Begin_Nest_Exec
        _emit 0x83
        _emit 0x00
        _emit 0x01
        _emit 0x00
        pop ebp
        pop ebx
        pop dword ptr [ebp+10h] ; Client_EBX
        pop dword ptr [ebp+18h] ; Client_ECX
        mov dword ptr [ebp+1Ch], 8001h ; Client_EAX: absolute move
        mov dword ptr [ebp+14h], 0 ; Client_EDX
        mov dword ptr [ebp], 0 ; Client_EDI
        mov dword ptr [ebp+4], 0 ; Client_ESI
        pop ecx
        movzx edx, cx
        shr ecx, 16
        push ebx
        push ebp
        int 20h                 ; Simulate_Far_Call
        _emit 0x48
        _emit 0x00
        _emit 0x01
        _emit 0x00
        pop ebp
        pop ebx
        push ebx
        push ebp
        int 20h                 ; Resume_Exec
        _emit 0x85
        _emit 0x00
        _emit 0x01
        _emit 0x00
        pop ebp
        pop ebx
        push ebx
        push ebp
        int 20h                 ; End_Nest_Exec
        _emit 0x86
        _emit 0x00
        _emit 0x01
        _emit 0x00
        pop ebp
        pop ebx
        pop esi
        int 20h                 ; Restore_Client_State
        _emit 0x8E
        _emit 0x00
        _emit 0x01
        _emit 0x00
        pop ebp
        pop edi
        pop esi
        pop ebx
    }
}

static ULONG V9MouseOwner(void)
{
    ULONG vm;

    _asm {
        push ebx
        push esi
        push edi
        push ebp
        int 20h
        _emit 0x02
        _emit 0x00
        _emit 0x0C
        _emit 0x00
        mov vm, ebx
        pop ebp
        pop edi
        pop esi
        pop ebx
    }
    return vm;
}

void Rdcu95VPostAbs(void *Ctx, LONG X, LONG Y, ULONG Buttons)
{
    LONG dx = 0, dy = 0;

    if (V9MouseOwner() != Rdcu95VSysVm(Ctx)) {
        V9TabletKnown = 0;
    } else {
        if (V9UserMouse != 0) {
            V9CallUserMouse(X, Y);
        } else if (V9TabletKnown) {
            /* The VMOUSE absolute service cannot carry USER's absolute
               flag. Use relative motion in steps of 256 tablet units. */
            dx = X / 256 - V9TabletX / 256;
            dy = Y / 256 - V9TabletY / 256;
        }
        V9TabletX = X;
        V9TabletY = Y;
        V9TabletKnown = 1;
    }
    if (dx != 0 || dy != 0 || Buttons != V9PostedButtons) {
        Rdcu95VPostRel(Ctx, dx, dy, Buttons);
    }
}

/* ------------------------------------------------------------------ */
/* The System VM event                                                */
/* ------------------------------------------------------------------ */

/* The event's body: the reference data is the side the table's Ctx names */
static void __cdecl V9EventBody(RDCU95_INPUT *In)
{
    int defer = V9UserMouse == 0 && V9Lookup != V9_LOOKUP_FALLBACK;

    if (V9Lookup == V9_LOOKUP_FALLBACK) {
        V9Lookup = V9_LOOKUP_IDLE;
    }
    if (Rdcu95MouseTurn(In, defer) && V9Lookup == V9_LOOKUP_IDLE) {
        V9Lookup = V9_LOOKUP_PENDING;
        if (!V9RequestMouse(In)) {
            V9Lookup = V9_LOOKUP_FALLBACK;
            Rdcu95ResumeMouse(In);
        }
    }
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
        mov ecx, V9_EVENT_FLAGS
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
