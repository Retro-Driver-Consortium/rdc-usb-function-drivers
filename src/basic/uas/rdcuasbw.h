/*
 * rdcuasbw.h - UAS transfer policy and bus records on the WDM host.
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUASBW_H
#define RDCUASBW_H

#include "rdcuasbr.h"

#define UAS_FE_TAG          0x65736152UL    /* 'Rase' */

/* One send of the bus's records (record 0037, section 17.6; question
   1097): its IRP (after the block, in the same allocation), the record
   sent and how it ended, in nonpaged memory of its own so that a send
   given up can be left to its completion, which then frees it. Lock over
   Completed and GivenUp. */
typedef struct UasTele {
    KSPIN_LOCK          Lock;
    KEVENT              Done;           /* notification: the completion ran, the send not given up */
    NTSTATUS            Status;
    BOOLEAN             Completed;
    BOOLEAN             GivenUp;        /* the thread's wait ended: the completion frees the block */
    UCHAR               Reserved[2];
    PIRP                Irp;
    ULONG               Rec[UAS_BR_WORDS];
} UAS_TELE;

UAS_TELE *UasBusRequestNew(PDEVICE_OBJECT lower);
NTSTATUS UasBusRequestDone(PDEVICE_OBJECT dev, PIRP irp, PVOID ctx);

/* The field switch's source label. Leave *value at its default if no
 * four-byte setting applies. Context: PASSIVE_LEVEL. */
const char *UasReadFieldSetting(HANDLE key, const char *name, ULONG *value);

typedef struct UasWdmPolicy {
    PDEVICE_OBJECT Lower;
    PDEVICE_OBJECT Pdo;
    BOOLEAN        Mapper;
    ULONG          MaxRequestKB;   /* raw setting, zero on the other routes */
    ULONG          MaxPieceKB;     /* own-IOS diagnostic setting, as read */
    UAS_BR        *Telemetry;       /* optional */
} UAS_WDM_POLICY;

/* Adapter size callback. Context: work, before configuration selection. */
ULONG UasWdmPolicy(PVOID context, const UCHAR *device, ULONG ceiling);

#endif
