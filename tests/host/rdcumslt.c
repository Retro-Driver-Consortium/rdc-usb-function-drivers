/*
 * rdcumslt.c - host checks of the hosted NT kernel link resolver.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <excpt.h>

/* Count faults even when the resolver handles them. */
static unsigned ProbeFaults;
#undef EXCEPTION_EXECUTE_HANDLER
#define EXCEPTION_EXECUTE_HANDLER (++ProbeFaults, 1)

/* On x86 the loaded export addresses also represent function pointers. */
#pragma warning(disable: 4054 4055)
/* Model the bound imports with pointers to addresses in the test image.
   The production resolver names only ZwCreateFile; ZwLoadDriver is bound
   here so that a resolver anchored on it compiles and is caught. */
#include <ntddk.h>
#define ZwCreateFile (*ZwCreateFileImport)
#define ZwLoadDriver (*ZwLoadDriverImport)
NTSYSAPI NTSTATUS NTAPI ZwLoadDriver(IN PUNICODE_STRING DriverServiceName);
#include "rdcumsnl.c"
#undef ZwLoadDriver
#undef ZwCreateFile

/* Only the Win32 memory APIs needed for the guard pages. The Windows
   headers and the fake kernel header define overlapping types. */
__declspec(dllimport) PVOID __stdcall VirtualAlloc(PVOID Address, size_t Size, ULONG Type, ULONG Protect);
__declspec(dllimport) int __stdcall VirtualFree(PVOID Address, size_t Size, ULONG Type);
#define MEM_COMMIT 0x1000
#define MEM_RESERVE 0x2000
#define MEM_RELEASE 0x8000
#define MEM_TOP_DOWN 0x100000
#define PAGE_NOACCESS 0x01
#define PAGE_READWRITE 0x04

#define HEADER 0x80
#define OPTIONAL (HEADER + 24)
#define EXPORTS 0x200
#define FUNCTIONS 0x240
#define NAMES 0x260
#define ORDINALS 0x280
#define TEXT 0x300
#define IMAGE_BYTES (257UL * PAGE_SIZE)

static const char *const Names[] = {
    "ZwLoadDriver", "ZwCreateSymbolicLinkObject",
    "ZwOpenSymbolicLinkObject", "ZwMakeTemporaryObject"
};
static unsigned Checks, Failures;

static void Check(int Good, const char *Name)
{
    Checks++;
    if (!Good) {
        printf("FAIL: %s\n", Name);
        Failures++;
    }
}

static void Word(PUCHAR Image, ULONG At, USHORT Value)
{
    memcpy(Image + At, &Value, sizeof(Value));
}

static void Dword(PUCHAR Image, ULONG At, ULONG Value)
{
    memcpy(Image + At, &Value, sizeof(Value));
}

static void Image(PUCHAR Base, ULONG Size, ULONG Anchor)
{
    unsigned i;

    memset(Base, 0, PAGE_SIZE);
    Word(Base, 0, 0x5a4d);
    Dword(Base, 0x3c, HEADER);
    Dword(Base, HEADER, 0x4550);
    Word(Base, HEADER + 4, 0x14c);
    Word(Base, HEADER + 20, 224);
    Word(Base, OPTIONAL, 0x10b);
    Dword(Base, OPTIONAL + 56, Size);
    Dword(Base, OPTIONAL + 92, 16);
    Dword(Base, OPTIONAL + 96, EXPORTS);
    Dword(Base, OPTIONAL + 100, 0x300);
    Dword(Base, EXPORTS + 20, 4);
    Dword(Base, EXPORTS + 24, 4);
    Dword(Base, EXPORTS + 28, FUNCTIONS);
    Dword(Base, EXPORTS + 32, NAMES);
    Dword(Base, EXPORTS + 36, ORDINALS);
    Dword(Base, FUNCTIONS + 16, Anchor + 64);
    for (i = 0; i < 4; i++) {
        ULONG text = TEXT + i * 48;
        strcpy((char *)Base + text, Names[i]);
        Word(Base, ORDINALS + 2 * i, (USHORT)(3 - i));
        Dword(Base, NAMES + 4 * i, text);
        Dword(Base, FUNCTIONS + 4 * (3 - i), Anchor + 16 * i);
    }
}

static void Reject(PUCHAR Base, PUCHAR Anchor, const char *Name)
{
    NT_LINK_ROUTINES got, before;

    memset(&got, 0x5a, sizeof(got));
    memcpy(&before, &got, sizeof(got));
    Check(!NtLinkExports(Base, Anchor, Names[0], &got) &&
          memcmp(&got, &before, sizeof(got)) == 0, Name);
}

static void Match(PUCHAR Base, const ULONG *Rvas, const char *AnchorName)
{
    NT_LINK_ROUTINES got = {0};

    Check(NtFindLinkRoutines(Base + Rvas[0], AnchorName, (ULONG_PTR)Base, &got), "find the loaded image");
    Check((PUCHAR)got.Create == Base + Rvas[1], "create export");
    Check((PUCHAR)got.Open == Base + Rvas[2], "open export");
    Check((PUCHAR)got.MakeTemporary == Base + Rvas[3], "make-temporary export");
}

static void Synthetic(PUCHAR Base)
{
    enum { anchor = 3 * PAGE_SIZE + 64 };
    ULONG rvas[] = {anchor, anchor + 16, anchor + 32, anchor + 48};
    NT_LINK_ROUTINES got = {0};
    const struct {
        ULONG At, Value;
        int Short;
        const char *Name;
    } bad[] = {
        {0, 0, 1, "missing DOS signature"},
        {0x3c, 0x3c, 0, "PE offset overlaps the DOS header"},
        {0x3c, PAGE_SIZE - 127, 0, "PE export fields cross the page"},
        {HEADER, 0, 0, "missing PE signature"},
        {HEADER + 4, 0x8664, 1, "wrong machine"},
        {HEADER + 20, 103, 1, "short optional header with PE32 magic"},
        {OPTIONAL, 0x20b, 1, "wrong optional header magic"},
        {OPTIONAL + 56, anchor, 0, "anchor outside declared image"},
        {OPTIONAL + 56, 0xffffffffUL, 0, "oversized image"},
        {OPTIONAL + 92, 0, 0, "missing export directory slot"},
        {OPTIONAL + 96, 0, 0, "zero export directory RVA"},
        {OPTIONAL + 96, IMAGE_BYTES, 0, "export directory outside image"},
        {OPTIONAL + 100, 39, 0, "short export directory"},
        {OPTIONAL + 100, 0xffffffffUL, 0, "export directory extends past image"},
        {EXPORTS + 20, 0xffffffffUL, 0, "function count exceeds image"},
        {EXPORTS + 24, 0xffffffffUL, 0, "name count exceeds image"},
        {EXPORTS + 28, IMAGE_BYTES, 0, "function table outside image"},
        {EXPORTS + 32, IMAGE_BYTES - 4, 0, "name table overruns image"},
        {EXPORTS + 36, IMAGE_BYTES - 2, 0, "ordinal table overruns image"},
        {NAMES + 4, IMAGE_BYTES, 0, "name RVA outside image"},
        {ORDINALS + 2, 4, 1, "ordinal exceeds function count"},
        {FUNCTIONS + 8, 0, 0, "zero function RVA"},
        {FUNCTIONS + 8, IMAGE_BYTES, 0, "function RVA outside image"},
        {FUNCTIONS + 8, EXPORTS + 4, 0, "forwarded export refused"},
    };
    unsigned i;
    ULONG last = 255 * PAGE_SIZE + 64;

    Image(Base, IMAGE_BYTES, anchor);
    Image(Base + PAGE_SIZE, IMAGE_BYTES - PAGE_SIZE, anchor - PAGE_SIZE + 1);
    Image(Base + 4 * PAGE_SIZE, IMAGE_BYTES - 4 * PAGE_SIZE, 64);
    Match(Base, rvas, Names[0]);
    Reject(Base, Base + anchor + 1, "wrong anchor");
    Check(!NtFindLinkRoutines(Base + anchor, Names[0], (ULONG_PTR)(Base + PAGE_SIZE), &got),
          "stop at the address floor before the real base");

    for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        Image(Base, IMAGE_BYTES, anchor);
        if (bad[i].Short) {
            Word(Base, bad[i].At, (USHORT)bad[i].Value);
        } else {
            Dword(Base, bad[i].At, bad[i].Value);
        }
        Reject(Base, Base + anchor, bad[i].Name);
    }
    Image(Base, IMAGE_BYTES, anchor);
    Dword(Base, NAMES + 4, IMAGE_BYTES - (ULONG)strlen(Names[1]));
    memcpy(Base + IMAGE_BYTES - strlen(Names[1]), Names[1], strlen(Names[1]));
    Reject(Base, Base + anchor, "matching name lacks a terminator inside the image");

    Image(Base, IMAGE_BYTES, anchor);
    memcpy(Base + IMAGE_BYTES - 64, Base + EXPORTS, 40);
    Dword(Base, OPTIONAL + 96, IMAGE_BYTES - 64);
    Dword(Base, OPTIONAL + 100, 65);
    Reject(Base, Base + anchor, "export directory crosses the end by one byte");

    Image(Base, IMAGE_BYTES, last);
    Check(NtFindLinkRoutines(Base + last, Names[0], (ULONG_PTR)Base, &got),
          "accept the base on the last of 256 pages");
    last += PAGE_SIZE;
    Image(Base, IMAGE_BYTES, last);
    Check(!NtFindLinkRoutines(Base + last, Names[0], (ULONG_PTR)Base, &got),
          "reject a base beyond 256 pages");
}

static void FloorGuard(void)
{
    const char *anchorName = "ZwCreateFile";
    const ULONG rvas[] = {0x600, 0x610, 0x620, 0x630};
    NT_LINK_ROUTINES got = {0};
    PUCHAR pages, base, anchor;
    ULONG_PTR floor;

    pages = VirtualAlloc(NULL, 2 * PAGE_SIZE, MEM_RESERVE, PAGE_NOACCESS);
    Check(pages != NULL, "reserve a guard page and an image page");
    if (pages == NULL) {
        return;
    }
    base = VirtualAlloc(pages + PAGE_SIZE, PAGE_SIZE, MEM_COMMIT, PAGE_READWRITE);
    Check(base != NULL, "commit the image page above the guard");
    if (base != NULL) {
        floor = (ULONG_PTR)base;
        anchor = base + rvas[0];
        Image(base, PAGE_SIZE, rvas[0]);
        /* The image exports ZwCreateFile at the import address and has
           no ZwLoadDriver export, like an image unrelated to that import. */
        strcpy((char *)base + TEXT, anchorName);
        Match(base, rvas, anchorName);

        ProbeFaults = 0;
        Check(!NtFindLinkRoutines(anchor, Names[0], floor, &got) && ProbeFaults == 0,
              "a mismatched export on the floor never reads the guard below it");
        Check(!NtFindLinkRoutines(anchor, Names[0], floor - 1, &got) && ProbeFaults == 0,
              "a floor within the guard page still prevents reading it");
        Check(!NtFindLinkRoutines(anchor, anchorName, floor + 1, &got) && ProbeFaults == 0,
              "reject a matching image whose anchor page lies below the floor");
        Check(!NtFindLinkRoutines(pages + rvas[0], anchorName, floor, &got) && ProbeFaults == 0,
              "an unreadable anchor page below the floor is never read");
    }
    Check(VirtualFree(pages, 0, MEM_RELEASE), "release the guarded image");
}

static int ImportSelection(void)
{
    enum { createFile = 0x600, loadDriver = 0x700 };
    NT_LINK_ROUTINES got = {0};
    PUCHAR pages, base, createAnchor, loadAnchor;

    /* The production address floor is 2 GiB. Reserve a guard below the
       image so a rejected anchor cannot make the walk read other images. */
    pages = VirtualAlloc(NULL, 2 * PAGE_SIZE, MEM_RESERVE | MEM_TOP_DOWN, PAGE_NOACCESS);
    if (pages == NULL) {
        fprintf(stderr, "could not reserve the import test image\n");
        return 0;
    }
    base = VirtualAlloc(pages + PAGE_SIZE, PAGE_SIZE, MEM_COMMIT, PAGE_READWRITE);
    if ((ULONG_PTR)base < 0x80000000UL) {
        fprintf(stderr, "could not commit the import test image above the kernel address floor\n");
        VirtualFree(pages, 0, MEM_RELEASE);
        return 0;
    }

    createAnchor = base + createFile;
    loadAnchor = base + loadDriver;
    memcpy(&ZwCreateFileImport, &createAnchor, sizeof(createAnchor));
    memcpy(&ZwLoadDriverImport, &loadAnchor, sizeof(loadAnchor));

    /* The same call serves a native scan and a scan hosted under WDMHOST:
       it starts from ZwCreateFile whatever the host. */
    Image(base, PAGE_SIZE, createFile);
    strcpy((char *)base + TEXT, "ZwCreateFile");
    ProbeFaults = 0;
    Check(RdcuMsNtLinkRoutines(&got) && (PUCHAR)got.Create == createAnchor + 16 &&
          (PUCHAR)got.Open == createAnchor + 32 && (PUCHAR)got.MakeTemporary == createAnchor + 48 &&
          ProbeFaults == 0,
          "the lookup resolves link routines from ZwCreateFile without a fault");

    /* A stub bound to ZwLoadDriver, as WDMHOST does, is not followed. */
    Image(base, PAGE_SIZE, loadDriver);
    Check(!RdcuMsNtLinkRoutines(&got), "the lookup rejects an image reached only from ZwLoadDriver");
    Image(base, PAGE_SIZE, createFile);
    Check(!RdcuMsNtLinkRoutines(&got), "the lookup rejects an image that exports another name at ZwCreateFile");
    Check(VirtualFree(pages, 0, MEM_RELEASE), "release the import test image");
    return 1;
}

static int Sample(PUCHAR Base, char **Args)
{
    FILE *input = fopen(Args[0], "rb");
    long size;
    ULONG rvas[4];
    unsigned i;

    if (input == NULL) {
        return 0;
    }
    if (fseek(input, 0, SEEK_END) != 0 || (size = ftell(input)) <= 0 ||
        (ULONG)size > IMAGE_BYTES || fseek(input, 0, SEEK_SET) != 0 ||
        fread(Base, 1, (size_t)size, input) != (size_t)size) {
        fclose(input);
        return 0;
    }
    fclose(input);
    for (i = 0; i < 4; i++) {
        char *end;
        rvas[i] = strtoul(Args[i + 1], &end, 16);
        if (*end != '\0' || rvas[i] >= (ULONG)size - 1) {
            return 0;
        }
    }
    /* The production anchor, ZwCreateFile, on the real kernel. */
    ProbeFaults = 0;
    Match(Base, rvas, "ZwCreateFile");
    Check(ProbeFaults == 0, "the walk from ZwCreateFile to the kernel header faults on no page");
    printf("ZwCreateFile RVA %#lx: %lu pages from the header, %lu counting the header page\n",
           (unsigned long)rvas[0], (unsigned long)(rvas[0] / PAGE_SIZE),
           (unsigned long)(rvas[0] / PAGE_SIZE + 1));
    Check(rvas[0] / PAGE_SIZE + 1 <= 256, "ZwCreateFile lies within the 256-page bound");
    {
        NT_LINK_ROUTINES got = {0};

        Check(!NtLinkExports(Base, Base + rvas[0] + 1, "ZwCreateFile", &got), "wrong native anchor");
        Check(!NtLinkExports(Base, Base + rvas[0], "ZwLoadDriver", &got), "another name at the anchor");
        Base[0] = 0;
        Check(!NtLinkExports(Base, Base + rvas[0], "ZwCreateFile", &got), "missing native DOS signature");
    }
    return 1;
}

int main(int argc, char **argv)
{
    PUCHAR storage = (PUCHAR)calloc(1, IMAGE_BYTES + PAGE_SIZE);
    PUCHAR base;

    if (storage == NULL) {
        return 2;
    }
    base = (PUCHAR)(((ULONG_PTR)storage + PAGE_SIZE - 1) & ~(ULONG_PTR)(PAGE_SIZE - 1));
    if (argc == 1) {
        Synthetic(base);
        FloorGuard();
        if (!ImportSelection()) {
            free(storage);
            return 2;
        }
    } else if (argc != 6 || !Sample(base, argv + 1)) {
        free(storage);
        fprintf(stderr, "usage: rdcumslt [mapped-image anchor create open temporary]\n");
        return 2;
    }
    free(storage);
    printf("NT link exports: %u checks, %u failed\n", Checks, Failures);
    return Failures != 0;
}
