/*
 * rdcumsnl.c - find the NT kernel's DOS link operations without adding
 * them to the shared WDM image's imports (design record 0029, section 11.3).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <ntddk.h>
#include "rdcumsnl.h"

NTSYSAPI NTSTATUS NTAPI ZwCreateFile(OUT PHANDLE FileHandle, IN ACCESS_MASK DesiredAccess,
                                    IN POBJECT_ATTRIBUTES ObjectAttributes, OUT PIO_STATUS_BLOCK IoStatusBlock,
                                    IN PLARGE_INTEGER AllocationSize, IN ULONG FileAttributes,
                                    IN ULONG ShareAccess, IN ULONG CreateDisposition, IN ULONG CreateOptions,
                                    IN PVOID EaBuffer, IN ULONG EaLength);

/* Microsoft PE format, DOS stub, COFF file header and PE32 data directories. */
#define PE_OFFSET          0x3CUL
#define PE_SIGNATURE_SIZE  4UL
#define COFF_OPTIONAL_SIZE 16UL
#define PE_OPTIONAL        24UL
#define PE_IMAGE_SIZE      56UL
#define PE_DIRECTORY_COUNT 92UL
#define PE_EXPORT_RVA      96UL
#define PE_EXPORT_MIN      40UL

static PUCHAR NtExport(PUCHAR Base, ULONG Size, ULONG Rva, ULONG Bytes, const char *Name)
{
    ULONG *directory = (ULONG *)(Base + Rva);
    ULONG funcs = directory[5], names = directory[6];
    ULONG i, functions = directory[7], strings = directory[8], ordinals = directory[9];

    if (functions >= Size || strings >= Size || ordinals >= Size ||
        funcs > (Size - functions) / sizeof(ULONG) ||
        names > (Size - strings) / sizeof(ULONG) || names > (Size - ordinals) / sizeof(USHORT)) {
        return NULL;
    }
    for (i = 0; i < names; i++) {
        ULONG text = ((ULONG *)(Base + strings))[i];
        ULONG n = 0;
        USHORT ordinal;
        ULONG entry;

        while (text < Size && Base[text] != 0 && Base[text] == (UCHAR)Name[n]) {
            text++;
            n++;
        }
        if (text >= Size || Base[text] != 0 || Name[n] != 0) {
            continue;
        }
        ordinal = ((USHORT *)(Base + ordinals))[i];
        if (ordinal >= funcs) {
            return NULL;
        }
        entry = ((ULONG *)(Base + functions))[ordinal];
        if (entry == 0 || entry >= Size || (entry >= Rva && entry - Rva < Bytes)) {
            return NULL;
        }
        return Base + entry;
    }
    return NULL;
}

static BOOLEAN NtLinkExports(PUCHAR Base, PUCHAR Anchor, const char *AnchorName,
                             NT_LINK_ROUTINES *Routines)
{
    PUCHAR pe, coff, optional, create, open, temporary;
    ULONG offset, size, rva, bytes;

    if (*(USHORT *)Base != 0x5A4D) {
        return FALSE;
    }
    offset = *(ULONG *)(Base + PE_OFFSET);
    if (offset < PE_OFFSET + sizeof(ULONG) || offset > PAGE_SIZE - PE_OPTIONAL - PE_EXPORT_RVA - 8) {
        return FALSE;
    }
    pe = Base + offset;
    coff = pe + PE_SIGNATURE_SIZE;
    optional = pe + PE_OPTIONAL;
    if (*(ULONG *)pe != 0x4550 || *(USHORT *)coff != 0x14C ||
        *(USHORT *)(coff + COFF_OPTIONAL_SIZE) < PE_EXPORT_RVA + 8 ||
        *(USHORT *)optional != 0x10B ||
        *(ULONG *)(optional + PE_DIRECTORY_COUNT) == 0) {
        return FALSE;
    }
    size = *(ULONG *)(optional + PE_IMAGE_SIZE);
    rva = *(ULONG *)(optional + PE_EXPORT_RVA);
    bytes = *(ULONG *)(optional + PE_EXPORT_RVA + 4);
    if (size < offset + PE_OPTIONAL + PE_EXPORT_RVA + 8 ||
        size <= (ULONG_PTR)Anchor - (ULONG_PTR)Base || size > 16UL * 1024 * 1024 ||
        rva == 0 || rva >= size || bytes < PE_EXPORT_MIN || bytes > size - rva ||
        NtExport(Base, size, rva, bytes, AnchorName) != Anchor) {
        return FALSE;
    }
    create = NtExport(Base, size, rva, bytes, "ZwCreateSymbolicLinkObject");
    open = NtExport(Base, size, rva, bytes, "ZwOpenSymbolicLinkObject");
    temporary = NtExport(Base, size, rva, bytes, "ZwMakeTemporaryObject");
    if (create == NULL || open == NULL || temporary == NULL) {
        return FALSE;
    }
    Routines->Create = (NTSTATUS (NTAPI *)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES, PUNICODE_STRING))create;
    Routines->Open = (NTSTATUS (NTAPI *)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES))open;
    Routines->MakeTemporary = (NTSTATUS (NTAPI *)(HANDLE))temporary;
    return TRUE;
}

static BOOLEAN NtFindLinkRoutines(PUCHAR Anchor, const char *AnchorName, ULONG_PTR Floor,
                                  NT_LINK_ROUTINES *Routines)
{
    ULONG_PTR page = (ULONG_PTR)Anchor & ~(ULONG_PTR)(PAGE_SIZE - 1);
    ULONG i;

    if (page < Floor) {
        return FALSE;
    }

    /* SizeOfImage is unknown until a candidate header is found. Bound
       the walk independently and stop if a page cannot be read. */
    __try {
        for (i = 0; i < 256; i++) {
            if (NtLinkExports((PUCHAR)page, Anchor, AnchorName, Routines)) {
                return TRUE;
            }
            if (page - Floor < PAGE_SIZE) {
                break;
            }
            page -= PAGE_SIZE;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return FALSE;
    }
    return FALSE;
}

BOOLEAN RdcuMsNtLinkRoutines(NT_LINK_ROUTINES *Routines)
{
    /* WDMHOST rebinds ZwLoadDriver to its own stub on NT before 5.0 and
       does not rebind ZwCreateFile, whose import points into the kernel
       image. The same anchor serves hosted and native NT. */
    return NtFindLinkRoutines((PUCHAR)ZwCreateFile, "ZwCreateFile", 0x80000000UL, Routines);
}
