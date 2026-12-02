/*
 * rdcuhc9x.c - x86 host checks of the Windows 95 VMOUSE hook entries.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#define _NTDEF_
#include <stdio.h>
#include <string.h>
/* The fixture's two service return sites stand in for VMOUSE's worker. */
static unsigned long RelativeMiddleDelta;
#define V9_REL_MIDDLE_DELTA RelativeMiddleDelta
#include "rdcuhc9v.c"

typedef const UCHAR *ENTRY;

static V9_MOUSE_INSTANCE Native;
static ULONG MappedMotion;
static ULONG ServiceStack[64];
static UCHAR MappedButtons, MapperCarry, MiddleCarry, MiddleResult;
static unsigned Checks, Failures;

/* The native mapper supplies mapped left/right state and discards bit 3. */
static __declspec(naked) void NativeMap(void)
{
    _asm {
        and al, 30h
        or al, 80h
        add esi, 17
        stc
        ret
    }
}

/* A pre-existing hook makes it possible to detect any failure to chain. */
static __declspec(naked) void NativeMiddle(void)
{
    _asm {
        mov bh, 0
        clc
        ret
    }
}

/* The three calls have the same stack depth and different return addresses.
   A foreign middle call deliberately has the same input as the real one. */
static void Service(ENTRY Entry, V9_MOUSE_INSTANCE *Instance, ULONG Buttons, int Which)
{
    _asm {
        lea eax, middleDone
        lea ecx, mapDone
        sub eax, ecx
        mov RelativeMiddleDelta, eax
        mov edx, Instance
        mov eax, Buttons
        mov esi, 42
        mov bl, MappedButtons
        mov bh, 0
        mov ecx, Entry
        mov edi, esp
        cmp Which, 1
        lea esp, ServiceStack[256]  ; one VMOUSE stack across the fixture's calls
        je middleEntry
        ja foreignEntry
        call ecx
    mapDone:
        setc MapperCarry
        mov MappedButtons, al
        mov MappedMotion, esi
        jmp serviceDone
    middleEntry:
        stc
        call ecx
    middleDone:
        jmp middleResult
    foreignEntry:
        stc
        call ecx
    middleResult:
        setc MiddleCarry
        mov MiddleResult, bh
    serviceDone:
        mov esp, edi
    }
}

#define Map(entry, instance, buttons) Service(entry, instance, buttons, 0)
#define Middle(entry, which) (Service(entry, NULL, 0, which), MiddleResult)

static void Check(int Passed, const char *What)
{
    ++Checks;
    if (!Passed) {
        ++Failures;
        printf("FAIL: %s\n", What);
    }
}


static ULONG UserX, UserY, UserFlags, UserTarget, UserEdi, UserEsi, UserEdx;
static LONG RelX, RelY;
static ULONG Client[27], Vm[3];
static ULONG Owner, ButtonStatus;
static unsigned UserPosts, ButtonPosts;
static const ULONG TestTarget = 0x12345678UL;
static ULONG AppyEntry, AppyRef, ResumedRef;
static ULONG AppyResult, ExportResult;
static unsigned AppyRequests, LookupCalls, Releases;

/* NT faults at the 9x-only service sites. Emulate these services at the
   real call sites and check the frame passed to the 16-bit callback. */
static LONG ObservePost(EXCEPTION_POINTERS *Exception)
{
    CONTEXT *regs = Exception->ContextRecord;
    const UCHAR *site = (const UCHAR *)regs->Eip;
    ULONG service;

    if (site[0] != 0xCD || site[1] != 0x20) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    memcpy(&service, site + 2, sizeof(service));
    switch (service) {
    case 0x00010001:
    case 0x00010003:
        regs->Ebx = (ULONG)Vm;
        break;
    case 0x000C0002:
        regs->Ebx = Owner;
        break;
    case 0x0001008D:
        memcpy((void *)regs->Edi, Client, sizeof(Client));
        regs->Ebx = regs->Ebp = 0;
        break;
    case 0x00010083:
    case 0x00010085:
    case 0x00010086:
        Check(regs->Ebx == (ULONG)Vm && regs->Ebp == (ULONG)Client,
              "nested execution gets the current VM and frame");
        regs->Ebx = regs->Ebp = 0;
        break;
    case 0x00010048:
        UserX = Client[4];
        UserY = Client[6];
        UserFlags = Client[7];
        UserEdi = Client[0];
        UserEsi = Client[1];
        UserEdx = Client[5];
        UserTarget = (regs->Ecx << 16) | regs->Edx;
        Client[26] = 0;
        ++UserPosts;
        regs->Ebx = regs->Ebp = 0;
        break;
    case 0x0001008E:
        Check(regs->Ebx == (ULONG)Vm && regs->Ebp == (ULONG)Client,
              "restore gets the original VM and frame");
        memcpy(Client, (const void *)regs->Esi, sizeof(Client));
        break;
    case 0x0017000E:
        AppyEntry = ((const ULONG *)regs->Esp)[0];
        AppyRef = ((const ULONG *)regs->Esp)[1];
        Check(((const ULONG *)regs->Esp)[2] == 0 && ((const ULONG *)regs->Esp)[3] == 0,
              "application-time request passes flags and optional timeout");
        ++AppyRequests;
        regs->Eax = AppyResult;
        regs->Ebx = regs->Esi = regs->Edi = regs->Ebp = 0;
        break;
    case 0x00170015:
        Check((regs->EFlags & 0x400) == 0, "SHELL callback clears direction flag");
        Check(strcmp(*(const char **)regs->Esp, "USER.EXE") == 0,
              "absolute lookup opens the resident USER module");
        ++LookupCalls;
        regs->Eax = 0x42;
        regs->Ebx = regs->Esi = regs->Edi = regs->Ebp = 0;
        break;
    case 0x00170017:
        Check(((const ULONG *)regs->Esp)[0] == 0x42 &&
              strcmp(((const char **)regs->Esp)[1], "MOUSE_EVENT") == 0,
              "absolute lookup resolves the USER mouse callback");
        regs->Eax = ExportResult;
        regs->Ebx = regs->Esi = regs->Edi = regs->Ebp = 0;
        break;
    case 0x00170016:
        Check(*(const ULONG *)regs->Esp == 0x42, "absolute lookup releases its module reference");
        ++Releases;
        regs->Ebx = regs->Esi = regs->Edi = regs->Ebp = 0;
        break;
    case 0x00010014:
        Check(regs->Ebx == (ULONG)Vm && regs->Ecx == 0x4B,
              "System VM event waits for STI and for critical and nested execution to end");
        ResumedRef = regs->Edx;
        break;
    case 0x000C0007:
        regs->Eax = 0x0400;
        regs->Edx = 0x0300;
        regs->Ecx = 0;
        break;
    case 0x000C0003:
        Check(regs->Edx == (ULONG)&V9Instance, "tablet input uses the USB mouse instance");
        RelX = (LONG)regs->Esi;
        RelY = (LONG)regs->Edi;
        ButtonStatus = regs->Eax;
        ++ButtonPosts;
        break;
    default:
        return EXCEPTION_CONTINUE_SEARCH;
    }
    regs->Eip += 6;
    return EXCEPTION_CONTINUE_EXECUTION;
}

static void AbsolutePost(LONG X, LONG Y, ULONG Buttons)
{
    __try {
        Rdcu95VPostAbs(NULL, X, Y, Buttons);
    } __except (ObservePost(GetExceptionInformation())) {
    }
}

static void CheckAbsolutePost(void)
{
    UserPosts = ButtonPosts = V9PostedButtons = 0;
    V9UserMouse = TestTarget;
    Owner = (ULONG)Vm;
    Vm[2] = (ULONG)Client;
    Client[0] = Client[1] = Client[5] = Client[7] = 0xCAFE;
    Client[26] = 0xFACE;

    AbsolutePost(16383, 49151, 0);
    Check(UserX == 16383 && UserY == 49151, "USER gets both normalized axes");
    Check(UserFlags == 0x8001, "USER receives absolute motion and its move flag");
    Check(UserTarget == TestTarget, "VMM calls the resolved USER export");
    Check(UserEdi == 0 && UserEsi == 0 && UserEdx == 0,
          "USER receives zero extra motion and button count");
    Check(Client[0] == 0xCAFE && Client[7] == 0xCAFE && Client[26] == 0xFACE,
          "the full interrupted VM client frame is restored");
    Check(ButtonPosts == 0, "absolute movement alone does not post relative input");

    AbsolutePost(0, 65535, RDCU95_VMD_LEFT);
    Check(UserX == 0 && UserY == 65535 && UserPosts == 2,
          "absolute endpoints pass through before the button");
    Check(ButtonPosts == 1 && ButtonStatus == RDCU95_VMD_LEFT && RelX == 0 && RelY == 0,
          "VMOUSE receives the tablet press");
    AbsolutePost(65535, 0, RDCU95_VMD_LEFT);
    Check(ButtonPosts == 1 && UserPosts == 3, "held button is not posted again on motion");
    Owner = 1;
    AbsolutePost(200, 300, 0);
    Check(UserPosts == 3 && ButtonPosts == 2 && ButtonStatus == 0 && V9PostedButtons == 0,
          "a DOS owner suppresses tablet position but receives the button release");
    Owner = (ULONG)Vm;
    AbsolutePost(200, 300, RDCU95_VMD_LEFT);
    Check(UserPosts == 4 && ButtonPosts == 3 && ButtonStatus == RDCU95_VMD_LEFT,
          "a fresh Windows press is delivered after the owner changes back");
    V9UserMouse = 0;
    AbsolutePost(1224, 44, 0);
    Check(UserPosts == 4 && ButtonPosts == 4 && ButtonStatus == 0 && RelX == 4 && RelY == -1,
          "without USER the tablet still moves relatively and releases buttons");
}

int Rdcu95MouseTurn(RDCU95_INPUT *In, int DeferAbsolute)
{
    if (!In->AbsNew || DeferAbsolute) {
        return In->AbsNew != 0;
    }
    In->AbsNew = 0;
    Rdcu95VPostAbs(NULL, In->AbsX, In->AbsY, In->Given);
    return 0;
}

void Rdcu95ResumeMouse(RDCU95_INPUT *In)
{
    Rdcu95VAskMouse(In);
}

static void CallAppy(void)
{
    _asm {
        push AppyRef
        std
        call AppyEntry
        cld
        add esp, 4
    }
}

static void CheckAbsoluteLookup(void)
{
    static RDCU95_INPUT input;

    Owner = (ULONG)Vm;
    Vm[2] = (ULONG)Client;
    input.AbsX = 100;
    input.AbsY = 200;
    input.AbsNew = 1;
    input.Given = RDCU95_VMD_LEFT;

    __try {
        V9EventBody(&input);
        Check(AppyRequests == 1, "the initial position attempts USER lookup");
        Check(AppyRef == (ULONG)&input && AppyEntry != 0 && UserPosts == 0,
              "application-time refusal leaves the first position queued for fallback");
        Check(ResumedRef == (ULONG)&input, "request refusal schedules a fallback turn");
        V9EventBody(&input);
        Check(!input.AbsNew && UserPosts == 0 && ButtonPosts == 1 &&
              ButtonStatus == RDCU95_VMD_LEFT,
              "refused application time drains the pending turn without calling USER");
        AppyResult = 1;
        input.AbsX = 1124;
        input.AbsY = 456;
        input.AbsNew = 1;
        input.Given = 0;
        V9EventBody(&input);
        V9EventBody(&input);
        Check(AppyRequests == 2 && input.AbsNew, "pending lookup is requested just once");
        if (AppyRequests == 2 && AppyEntry != 0) {
            CallAppy();
        }
        Check(V9UserMouse == 0 && LookupCalls == 1 && Releases == 1,
              "missing export frees USER's module reference");
        V9EventBody(&input);
        Check(!input.AbsNew && UserPosts == 0 && ButtonPosts == 2 && RelX == 4 && RelY == 1,
              "missing export drains the pending position through relative VMOUSE");

        input.AbsX = 16383;
        input.AbsY = 49151;
        input.AbsNew = 1;
        ExportResult = TestTarget;
        V9EventBody(&input);
        if (AppyRequests == 3) {
            CallAppy();
        }
        Check(AppyRequests == 3 && V9UserMouse == TestTarget && ResumedRef == (ULONG)&input,
              "a later tablet report retries and resolves the export");
        V9EventBody(&input);
        Check(!input.AbsNew && UserPosts == 1 && UserX == 16383 && UserY == 49151,
              "the waiting report supplies both axes on lookup success");
    } __except (ObservePost(GetExceptionInformation())) {
    }
}

int main(int Argc, char **Argv)
{
    ENTRY map = V9HookBody((ENTRY)(ULONG)V9MapHook, &V9MapChain);
    ENTRY middle = V9HookBody((ENTRY)(ULONG)V9MiddleHook, &V9MiddleChain);

    ULONG reported = (Argc > 1) ? 0x0207 : V9ThirdButtonData(0x040C, 0x0207);
    Check(map == (ENTRY)(ULONG)V9MapHook + 8 && middle == (ENTRY)(ULONG)V9MiddleHook + 8,
          "both hook bodies follow the emitted prefixes and relocated chains");
    Check(V9HookBody((ENTRY)(ULONG)V9MapHook, &V9MiddleChain) == NULL,
          "a prefix with the wrong chain cell is refused");
    if (map == NULL || middle == NULL) {
        printf("%u checks, %u failures\n", Checks, Failures);
        return 1;
    }
    V9MapChain = (ULONG)NativeMap;
    V9MiddleChain = (ULONG)NativeMiddle;
    if (Argc > 1 && strcmp(Argv[1], "native") == 0) {
        /* Run the pre-fix path through the same native chain. */
        map = (ENTRY)(ULONG)NativeMap;
        middle = (ENTRY)(ULONG)NativeMiddle;
    }

    Map(map, &V9Instance, RDCU95_VMD_MIDDLE | RDCU95_VMD_LEFT);
    Check(MappedButtons == 0xA0 && MappedMotion == 59 && MapperCarry,
          "USB press uses the native mapped buttons and motion");
    Check(Middle(middle, 2) == 0 && !MiddleCarry,
          "an unrelated middle service call chains without taking the sample");
    Check(Middle(middle, 1) == 4 && MiddleCarry, "USB middle press reaches VMOUSE");
    Check(Middle(middle, 1) == 0 && !MiddleCarry, "USB sample is consumed once");

    Map(map, &V9Instance, RDCU95_VMD_MIDDLE);
    Check(Middle(middle, 1) == 4, "USB motion preserves the held middle bit");
    Map(map, &V9Instance, RDCU95_VMD_RIGHT);
    Check(MappedButtons == 0x90 && Middle(middle, 1) == 0 && MiddleCarry,
          "USB middle release reaches VMOUSE while right is held");

    Map(map, &V9Instance, RDCU95_VMD_MIDDLE);
    Map(map, &Native, RDCU95_VMD_LEFT);
    Check(MappedButtons == 0xA0 && MappedMotion == 59 && MapperCarry,
          "native mouse still uses the mapped buttons and motion");
    Check(Middle(middle, 1) == 0 && !MiddleCarry,
          "native mouse uses the existing middle handler even after USB");
    Check(reported == 0x0307, "USER gets a third button without losing the registered port");
    Check(V9ThirdButtonData(0x0105, 0x0401) == 0x0401, "an existing fourth button is preserved");
    Check(V9ThirdButtonData(0, 0x0200) == 0x0200, "no mouse is registered by changing the count");
    Check(!V9ShouldAnnounceMiddle(RDCU95_VMD_LEFT, 0) &&
          !V9ShouldAnnounceMiddle(RDCU95_VMD_LEFT, V9MapChain) &&
          !V9ShouldAnnounceMiddle(RDCU95_VMD_MIDDLE, 0) &&
          V9ShouldAnnounceMiddle(RDCU95_VMD_MIDDLE | RDCU95_VMD_LEFT, V9MapChain),
          "announce the count only for middle down with the mapper installed");
    CheckAbsoluteLookup();
    CheckAbsolutePost();
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
