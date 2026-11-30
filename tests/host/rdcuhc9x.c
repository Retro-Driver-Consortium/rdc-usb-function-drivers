/*
 * rdcuhc9x.c - x86 host checks of the Windows 95 VMOUSE hook entries.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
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

void Rdcu95MouseTurn(RDCU95_INPUT *In)
{
    (void)In;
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
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
