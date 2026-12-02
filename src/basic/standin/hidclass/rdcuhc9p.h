/*
 * rdcuhc9p.h - the keyboard and pointer upper side of the HID class
 * stand-in on Windows 95, under rdc-winwdm's WINWDM.386 (design record
 * 0035; roadmap task 6.4): the part with no system header. The HID core's
 * key events become scan code set 1 bytes, queued and forced into VKD's
 * buffer; the focus VM's lock state becomes the keyboards' lights; the
 * pointer events become VMOUSE's posts. Every VxD call is made by the
 * stand-in's VxD file (rdcuhc9v.c) through the table RDCU95_VXD, which the
 * host test replaces with a fake.
 *
 * The delivery, the gate and the lights are WINUSB's Windows 95 side's
 * (WINUSB 1.4-pre src/vxd/platvxd.c: plat_key, keys_ready, vxd_event,
 * plat_kbd_leds, mouse_event; record 0035, section 1), written new here
 * around the NT side's translation (rdcuhcnk.c). The VMM, VKD and VMOUSE
 * values are the Windows 95 DDK's (VMM.INC, VKD.INC, VMD.INC, MOUSE.DOC),
 * stated by value.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUHC9P_H
#define RDCUHC9P_H

#include "rdcuhcnp.h"

#define RDCU95_KEYQ         256     /* the byte ring, as WINUSB's keyq */
#define RDCU95_KEY_CHUNK    64      /* bytes given to VKD_Force_Keys at once, as WINUSB's event */
#define RDCU95_KEY_MAX_SEQ  16      /* the longest sequence one key event gives */
#define RDCU95_BTNQ         16      /* changes of the buttons kept between posts, as WINUSB's */
#define RDCU95_LED_MS       50      /* the lights read this often while a keyboard is served */

/* VMM.INC: SYSSTATE_PREINITCOMPLETE; CB_VM_Status's VMSTAT_CREATING and VMSTAT_NOT_EXECUTEABLE */
#define RDCU95_SYSSTATE_PREINITCOMPLETE 0x20000000UL
#define RDCU95_VMSTAT_CREATING          0x0004UL
#define RDCU95_VMSTAT_NOT_EXECUTEABLE   0x0010UL

/* The BIOS shift byte at 0:0417h: Scroll, Num and Caps Lock on */
#define RDCU95_BIOS_SCROLL  0x10
#define RDCU95_BIOS_NUM     0x20
#define RDCU95_BIOS_CAPS    0x40

/* VMOUSE's button status ("0 0 b1 b3 b2 b4 0 0"; MOUSE.DOC, SERIAL.ASM): left, right, middle */
#define RDCU95_VMD_LEFT     0x20
#define RDCU95_VMD_RIGHT    0x10
#define RDCU95_VMD_MIDDLE   0x08

/* VMD.INC's mouse types */
#define RDCU95_VMD_TYPE_UNDEFINED   0
#define RDCU95_VMD_TYPE_PS2         4

/* What runs (Rdcu95Choose) */
#define RDCU95_ON_KEYS      0x0001UL
#define RDCU95_ON_POINTER   0x0002UL

/* The VxD calls and the WDM side's, each with Ctx. Lock and Unlock: any context, the processor's
   interrupts off and restored, never held over another call of the table. The rest: called with
   the lock not held. InitState: VMM_GetSystemInitState. SysVm: Get_Sys_VM_Handle. FocusVm:
   VKD_Get_Kbd_Owner (0 for none). VmStatus: a VM's CB_VM_Status. BiosShift: the byte at 0:0417h of
   a VM. ForceKeys: VKD_Force_Keys, answering the bytes it did not take. SetLeds: the lights to
   every keyboard (RdcuHcSetLeds), ULED_* bits. AskKeys: the side's DPC queued. AskMouse: the System
   VM event scheduled, whose callback calls Rdcu95MouseTurn. MouseType: VMD_Get_Mouse_Data's type.
   MouseData: VMD_Set_Mouse_Data. PostRel and PostAbs give relative and absolute input.
   Both take the current merged VMOUSE button state. */
typedef struct Rdcu95VxdS {
    void   *Ctx;
    ULONG   (*Lock)(void *Ctx);
    void    (*Unlock)(void *Ctx, ULONG Saved);
    ULONG   (*InitState)(void *Ctx);
    ULONG   (*SysVm)(void *Ctx);
    ULONG   (*FocusVm)(void *Ctx);
    ULONG   (*VmStatus)(void *Ctx, ULONG Vm);
    ULONG   (*BiosShift)(void *Ctx, ULONG Vm);
    ULONG   (*ForceKeys)(void *Ctx, const UCHAR *Bytes, ULONG Count);
    void    (*SetLeds)(void *Ctx, ULONG Leds);
    void    (*AskKeys)(void *Ctx);
    void    (*AskMouse)(void *Ctx);
    ULONG   (*MouseType)(void *Ctx);
    void    (*MouseData)(void *Ctx, ULONG Type, ULONG Irq, ULONG Buttons);
    void    (*PostRel)(void *Ctx, LONG Dx, LONG Dy, ULONG Buttons);
    void    (*PostAbs)(void *Ctx, LONG X, LONG Y, ULONG Buttons);
} RDCU95_VXD;

/* One keyboard the side serves: its own modifiers (the NT side's state, which decides Pause and
   Print Screen) and the usages it has given down, whose breaks are owed room in the queue */
typedef struct Rdcu95KbdS {
    RDCUNT_KBD_STATE Nt;
    UCHAR   Down[32];
} RDCU95_KBD;

/* One pointer the side serves: the buttons it holds, in VMOUSE's bits */
typedef struct Rdcu95PtrS {
    UCHAR   Held;
} RDCU95_PTR;

typedef struct Rdcu95InputS {
    const RDCU95_VXD *Vxd;
    ULONG   On;                         /* RDCU95_ON_* */
    /* the keys, under the lock */
    UCHAR   KeyQ[RDCU95_KEYQ];
    ULONG   KeyHead;                    /* next byte written */
    ULONG   KeyTail;                    /* next byte given */
    ULONG   KeysLost;                   /* makes and repeats that did not fit */
    ULONG   Owed;                       /* bytes kept for the breaks of the keys given down */
    UCHAR   ModCount[8];                /* keyboards holding each modifier, usage 0xE0 + n */
    /* the lights: the timer's alone */
    ULONG   Keyboards;                  /* keyboards served, under the lock */
    ULONG   LedsGiven;
    UCHAR   LedsKnown;
    /* the pointer, under the lock */
    UCHAR   Told;                       /* VMOUSE asked about its mouse */
    UCHAR   BtnCount[3];                /* pointers holding left, right, middle */
    UCHAR   Given;                      /* the buttons any pointer holds */
    UCHAR   BtnQ[RDCU95_BTNQ];          /* changes of Given, in order */
    ULONG   BtnN;
    LONG    Dx;
    LONG    Dy;
    LONG    AbsX;
    LONG    AbsY;
    LONG    DeferredX;
    LONG    DeferredY;
    UCHAR   AbsNew;
    UCHAR   AbsDeferred;
    UCHAR   MousePending;               /* a System VM event scheduled */
} RDCU95_INPUT;

/* Any context: what runs, from Get_VMM_Version's answer and whether VMOUSE answered
   VMD_Get_Version (record 0035, section 2.7) */
ULONG Rdcu95Choose(ULONG VmmVersion, int VmdAnswers);

/* Work: the side empty, On as Rdcu95Choose answered */
void  Rdcu95Init(RDCU95_INPUT *In, const RDCU95_VXD *Vxd, ULONG On);

/* Any context: one key event's records (RdcuNtKeyToSet1) as set-1 bytes in Out, which has room for
   RDCU95_KEY_MAX_SEQ; answers their count */
ULONG Rdcu95KeyBytes(const RDCUNT_KBD_REC *Rec, ULONG N, UCHAR *Out);

/* Work: a keyboard served, K emptied (the lights are read while one is); no longer served, every
   key it has given down let go (a modifier in the count across keyboards) */
void  Rdcu95KbdArrive(RDCU95_INPUT *In, RDCU95_KBD *K);
void  Rdcu95KbdLeave(RDCU95_INPUT *In, RDCU95_KBD *K);

/* The HID core's event contexts (deferred or work), not held: one keyboard's events queued as
   bytes, a sequence whole or not at all, a modifier's make given by the first keyboard to press
   it and its break by the last to let it go, a make or a repeat only where it leaves room for
   every break owed (record 0035, section 2.2); then AskKeys */
void  Rdcu95Keys(RDCU95_INPUT *In, RDCU95_KBD *K, const USB_KEY_EVENT *Events, ULONG Count);

/* The side's DPC or timer, one at a time, not held: up to RDCU95_KEY_CHUNK bytes to VKD where the
   gate is open, the bytes not taken kept first; answers nonzero while bytes are left */
int   Rdcu95KeyTurn(RDCU95_INPUT *In);

/* The side's timer, not held: the lights read and given on a change, while a keyboard is served;
   answers nonzero while one is */
int   Rdcu95LedTurn(RDCU95_INPUT *In);

/* Any context: the sequences lost so far, for a log line when it grows */
ULONG Rdcu95KeysLost(RDCU95_INPUT *In);

/* Work, not held: a pointer served, with the buttons RdcuHidInfo gives; VMOUSE told of a mouse at
   the first, where it has none (record 0035, section 2.6). Leave: its buttons let go */
void  Rdcu95PtrArrive(RDCU95_INPUT *In, RDCU95_PTR *P, ULONG Buttons);
void  Rdcu95PtrLeave(RDCU95_INPUT *In, RDCU95_PTR *P);

/* The HID core's event contexts, not held: one pointer event gathered, AskMouse where no event is
   scheduled */
void  Rdcu95Pointer(RDCU95_INPUT *In, RDCU95_PTR *P, const USB_MOUSE_EVENT *E);

/* The System VM event posts buttons and relative motion, returning nonzero if it
   deferred absolute motion. Application time resumes that motion when lookup ends. */
int   Rdcu95MouseTurn(RDCU95_INPUT *In, int DeferAbsolute);
void  Rdcu95ResumeMouse(RDCU95_INPUT *In);

/* rdcuhc9v.c, x86 alone, entered only where the platform helper has said VMM: Get_VMM_Version's
   answer; whether VMOUSE answers VMD_Get_Version; the table's VxD entries (the WDM file gives
   SetLeds and AskKeys). Rdcu95VAskMouse's Ctx is the side, the System VM event's reference data,
   whose callback calls Rdcu95MouseTurn */
ULONG Rdcu95VmmVersion(void);
int   Rdcu95VmdAnswers(void);

/* Setup on the resident Windows 95 host library: install the VMOUSE hooks once. */
#define RDCU95_HOOKS_NONE         0
#define RDCU95_HOOKS_MIDDLE_ONLY  1
#define RDCU95_HOOKS_BOTH         2
int   Rdcu95VInstallMiddle(void);

ULONG Rdcu95VLock(void *Ctx);
void  Rdcu95VUnlock(void *Ctx, ULONG Saved);
ULONG Rdcu95VInitState(void *Ctx);
ULONG Rdcu95VSysVm(void *Ctx);
ULONG Rdcu95VFocusVm(void *Ctx);
ULONG Rdcu95VVmStatus(void *Ctx, ULONG Vm);
ULONG Rdcu95VBiosShift(void *Ctx, ULONG Vm);
ULONG Rdcu95VForceKeys(void *Ctx, const UCHAR *Bytes, ULONG Count);
void  Rdcu95VAskMouse(void *Ctx);
ULONG Rdcu95VMouseType(void *Ctx);
void  Rdcu95VMouseData(void *Ctx, ULONG Type, ULONG Irq, ULONG Buttons);
void  Rdcu95VPostRel(void *Ctx, LONG Dx, LONG Dy, ULONG Buttons);
void  Rdcu95VPostAbs(void *Ctx, LONG X, LONG Y, ULONG Buttons);

#endif
