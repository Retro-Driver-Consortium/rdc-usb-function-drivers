/*
 * rdcumsbl.h - the Windows 9x boot storage link and preflight descriptor.
 * Design record 0049, section 14, and rdc-usb-windows record 0075.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUMSBL_H
#define RDCUMSBL_H

#include "rdcutypes.h"

#if defined(_MSC_VER) || defined(__WATCOMC__)
#define RDCU_MSBV_CALL __cdecl
#else
#define RDCU_MSBV_CALL
#endif

#define RDCU_MSBV_VERSION                 1UL
#define RDCU_MSBV_LINK_SIZE               52UL
#define RDCU_MSBV_DDB_REFERENCE           44UL
#define RDCU_MSBV_PDO_IOCTL               0x00222B40UL
#define RDCU_MSBV_ACCEPTED                0UL
#define RDCU_MSBV_ACCEPTED_UNPROVEN_HALT  1UL
#define RDCU_MSBV_REFUSED                 2UL
#define RDCU_MSBV_NOT_OURS                3UL

#define RDCU_MSBV_CAP_TAKEOVER            0x01UL
#define RDCU_MSBV_CAP_PUBLICATION         0x02UL
#define RDCU_MSBV_CAP_PDO                 0x04UL
#define RDCU_MSBV_CAP_RESERVE             0x08UL
#define RDCU_MSBV_CAP_IOS                 0x10UL
#define RDCU_MSBV_CAP_REVERSE             0x20UL
#define RDCU_MSBV_CAP_FINAL               0x40UL
#define RDCU_MSBV_CAP_RESIDENT            0x80UL
#define RDCU_MSBV_BOOT_CAPS               0x7FUL

#define RDCU_MSBV_WORK_OPEN               1UL
#define RDCU_MSBV_WORK_CLOSE              2UL
#define RDCU_MSBV_WORK_CONFIG             3UL
#define RDCU_MSBV_WORK_ALT                4UL
#define RDCU_MSBV_WORK_PIPE_RESET         5UL
#define RDCU_MSBV_WORK_DEV_RESET          6UL

#define RDCU_MSBV_READ                    1UL
#define RDCU_MSBV_WRITE                   2UL
#define RDCU_MSBV_FLUSH                   3UL

struct RdcuCtl;
struct RdcuDev;
struct RdcuDevInfo;
struct RdcuPipe;
struct RdcuXfer;
struct RdcuBiosRecord;

typedef struct RdcuMsbvId {
    UCHAR Bus, Device, Function, Reserved;
    USHORT Vendor, Product;
} RDCU_MSBV_ID;

typedef struct RdcuMsbvMatch {
    RDCU_MSBV_ID Id;
    ULONG Session, Serial, LbaLow, LbaHigh, Bios, Lun, Letter;
} RDCU_MSBV_MATCH;

typedef struct RdcuMsbvPdo {
    ULONG Version, Size;
    struct RdcuCtl *Controller;
    struct RdcuDev *Device;
    ULONG Serial;
} RDCU_MSBV_PDO;

typedef struct RdcuMsbvWork {
    ULONG Size, Operation;
    struct RdcuPipe *Pipe;
    const UCHAR *Bytes, *Select;
    ULONG Length, Count, Interface, Alternate, ResetKind;
    void (RDCU_MSBV_CALL *Complete)(void *Context, LONG Status, struct RdcuPipe *Pipe);
    void *Context;
} RDCU_MSBV_WORK;

#define RDCU_MSBV_OPS_SIZE_V1             36UL
#define RDCU_MSBV_OPS_SIZE_RESIDENT       44UL

/* Direct core entry points in this table must use x86 cdecl, as must
   the host callbacks. A core with another default needs cdecl wrappers.
   Publish Size 44 only with CAP_RESIDENT and both entries implemented.
   Otherwise publish Size 36, even when built with this declaration. */
typedef struct RdcuMsbvOps {
    ULONG Size, CoreVersion;
    LONG (RDCU_MSBV_CALL *DevInfo)(struct RdcuDev *, struct RdcuDevInfo *);
    struct RdcuPipe *(RDCU_MSBV_CALL *Pipe0)(struct RdcuDev *);
    LONG (RDCU_MSBV_CALL *Submit)(struct RdcuPipe *, struct RdcuXfer *);
    ULONG (RDCU_MSBV_CALL *CancelRequest)(struct RdcuPipe *);
    ULONG (RDCU_MSBV_CALL *CancelOne)(struct RdcuPipe *, struct RdcuXfer *);
    LONG (RDCU_MSBV_CALL *QueueWork)(void *Host, struct RdcuDev *, const RDCU_MSBV_WORK *);
    void (RDCU_MSBV_CALL *Acknowledge)(void *Host, ULONG Ticket);
    /* Access these entries only with CAP_RESIDENT and Size 44. A Size 36
       table on the WDM-owned boot controller means Reverse must refuse.
       Resident(1) switches host services only in Reverse preparation
       after the WDM drain and flush. Resident(0) restores them on rollback
       before System_Exit. Both are idempotent and return ACCEPTED or
       REFUSED, with the WDM owner unchanged on refusal.
       QueueWork open, close, select and reset run before entry, in normal
       mode. Reverse borrows existing bulk handles after WDM drains and
       flushes with its pipes open. WDM resumes on REFUSED and stops pipe
       submissions on commit.
       Resident mode takes Submit, Poll and the registered Stop. QueueWork
       refuses without a callback. CancelRequest and CancelOne refuse.
       Poll delivers completions inline, may run with interrupts disabled
       and refuses outside resident mode. Hardware waits in Poll and Stop
       use bounded polled spins. */
    ULONG (RDCU_MSBV_CALL *Resident)(void *Host, ULONG Enter);
    ULONG (RDCU_MSBV_CALL *Poll)(void *Host);
} RDCU_MSBV_OPS;

typedef struct RdcuMsbvDevice {
    ULONG Version, Size;
    struct RdcuCtl *Controller;
    struct RdcuDev *Device;
    ULONG Serial;
    const RDCU_MSBV_OPS *Ops;
    void *Host;
} RDCU_MSBV_DEVICE;

typedef struct RdcuMsbvRequest {
    ULONG Operation, LbaLow, LbaHigh, Blocks;
    void *Buffer;
    ULONG Bytes;
} RDCU_MSBV_REQUEST;

typedef ULONG (RDCU_MSBV_CALL *RDCU_MSBV_SERVICE)(void *Context, const RDCU_MSBV_REQUEST *Request);
typedef ULONG (RDCU_MSBV_CALL *RDCU_MSBV_STOP)(void *Context);

/* Immutable for the boot session. Context, ownership and refusal are
   specified for each call in record 0049, section 14.2. */
typedef struct RdcuMsbvLink {
    ULONG Version, Size, Capabilities;
    ULONG (RDCU_MSBV_CALL *Takeover)(const RDCU_MSBV_ID *, struct RdcuBiosRecord *, ULONG, ULONG *);
    ULONG (RDCU_MSBV_CALL *Publish)(const RDCU_MSBV_DEVICE *);
    void (RDCU_MSBV_CALL *EnumerationEnd)(struct RdcuCtl *);
    void (RDCU_MSBV_CALL *Withdraw)(struct RdcuCtl *, struct RdcuDev *, ULONG Serial, ULONG Ticket);
    ULONG (RDCU_MSBV_CALL *Reserve)(const RDCU_MSBV_PDO *, RDCU_MSBV_MATCH *);
    ULONG (RDCU_MSBV_CALL *Resume)(const RDCU_MSBV_MATCH *, ULONG Bound, RDCU_MSBV_SERVICE, void *);
    ULONG (RDCU_MSBV_CALL *IosActive)(const RDCU_MSBV_MATCH *);
    ULONG (RDCU_MSBV_CALL *Shutdown)(struct RdcuCtl *, RDCU_MSBV_STOP, void *);
    ULONG (RDCU_MSBV_CALL *Reverse)(const RDCU_MSBV_MATCH *, RDCU_MSBV_SERVICE *, void **);
    ULONG (RDCU_MSBV_CALL *CriticalExit)(const RDCU_MSBV_MATCH *);
} RDCU_MSBV_LINK;

#define RDCU_MSBV_DESCRIPTOR_SIZE        28UL
#define RDCU_MSBV_DESCRIPTOR_VERSION     1UL
#define RDCU_MSBV_ROLE_SYS                1UL
#define RDCU_MSBV_ROLE_PDR                2UL
#define RDCU_MSBV_DESCRIPTOR_MAGIC       {'R','D','C','U','9','X','F','D'}
/* Zero is unavailable. Version 1 is the implemented FD capability
   checked on the host. Record 0049, section 14.5, lists the readings
   owed under task 5.6-R. */
#define RDCU_MSBV_BRIDGE_MIN             1UL
#define RDCU_MSBV_HANDOFF_MIN            1UL
#define RDCU_MSBV_BRIDGE_VERSION         1UL
#define RDCU_MSBV_HANDOFF_VERSION        1UL
#define RDCU_MSBV_DESCRIPTOR_INIT(role)  {RDCU_MSBV_DESCRIPTOR_MAGIC, \
    RDCU_MSBV_DESCRIPTOR_SIZE, RDCU_MSBV_DESCRIPTOR_VERSION, role, \
    RDCU_MSBV_BRIDGE_VERSION, RDCU_MSBV_HANDOFF_VERSION}

typedef struct RdcuMsbvDescriptor {
    UCHAR Magic[8];
    ULONG Size, Version, Role, Bridge, Handoff;
} RDCU_MSBV_DESCRIPTOR;

RDCU_TYPES_ASSERT(MsbvDescriptor, sizeof(RDCU_MSBV_DESCRIPTOR) == RDCU_MSBV_DESCRIPTOR_SIZE);
RDCU_TYPES_ASSERT(MsbvId, sizeof(RDCU_MSBV_ID) == 8);
RDCU_TYPES_ASSERT(MsbvMatch, sizeof(RDCU_MSBV_MATCH) == 36);
#if !defined(_WIN64)
RDCU_TYPES_ASSERT(MsbvLink, sizeof(RDCU_MSBV_LINK) == RDCU_MSBV_LINK_SIZE);
RDCU_TYPES_ASSERT(MsbvPdo, sizeof(RDCU_MSBV_PDO) == 20);
RDCU_TYPES_ASSERT(MsbvWork, sizeof(RDCU_MSBV_WORK) == 48);
RDCU_TYPES_ASSERT(MsbvDevice, sizeof(RDCU_MSBV_DEVICE) == 28);
#if defined(__GNUC__)
#define RDCU_MSBV_OFFSET(type, field) __builtin_offsetof(type, field)
#else
#define RDCU_MSBV_OFFSET(type, field) ((ULONG)&(((type *)0)->field))
#endif
RDCU_TYPES_ASSERT(MsbvOps, sizeof(RDCU_MSBV_OPS) == RDCU_MSBV_OPS_SIZE_RESIDENT);
RDCU_TYPES_ASSERT(MsbvOpsResident, RDCU_MSBV_OFFSET(RDCU_MSBV_OPS, Resident) == RDCU_MSBV_OPS_SIZE_V1);
RDCU_TYPES_ASSERT(MsbvOpsPoll, RDCU_MSBV_OFFSET(RDCU_MSBV_OPS, Poll) == 40);
#undef RDCU_MSBV_OFFSET
RDCU_TYPES_ASSERT(MsbvRequest, sizeof(RDCU_MSBV_REQUEST) == 24);
#endif

#endif
