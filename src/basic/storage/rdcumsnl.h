/*
 * rdcumsnl.h - native DOS link operations for the hosted NT storage side
 * (design record 0029, section 11.3). Includes follow ntddk.h.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUMSNL_H
#define RDCUMSNL_H

typedef struct NtLinkRoutines {
    NTSTATUS (NTAPI *Create)(PHANDLE Handle, ACCESS_MASK Access,
                            POBJECT_ATTRIBUTES Attributes, PUNICODE_STRING Target);
    NTSTATUS (NTAPI *Open)(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes);
    NTSTATUS (NTAPI *MakeTemporary)(HANDLE Handle);
} NT_LINK_ROUTINES;

/* Passive NT scan thread. On failure leaves the caller's table untouched. */
BOOLEAN RdcuMsNtLinkRoutines(NT_LINK_ROUTINES *Routines);

#endif
