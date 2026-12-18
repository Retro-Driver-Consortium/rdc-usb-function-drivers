/*
 * rdcuasbw.c - The UAS policy request and registry values shared by both
 * WDM front ends (record 0046, section 4).
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <wdm.h>
#include "rdcuasbw.h"
#include "rdcuaswp.h"
#include "rdcuclaw.h"
#include "rdcuclut.h"
#include "rdcuplat.h"

/* The send's completion, on success, error and cancel alike: its status
   kept, the waiter told, or, where the waiter has given the send up, the
   block freed; nothing of it touched after. The IRP stays the block's.
   Context: <= DISPATCH_LEVEL, any thread. */
NTSTATUS UasBusRequestDone(PDEVICE_OBJECT dev, PIRP irp, PVOID ctx)
{
    UAS_TELE *t = (UAS_TELE *)ctx;
    BOOLEAN orphan;
    KIRQL irql;

    (void)dev;
    KeAcquireSpinLock(&t->Lock, &irql);
    t->Status = irp->IoStatus.Status;
    t->Completed = TRUE;
    orphan = t->GivenUp;
    KeReleaseSpinLock(&t->Lock, irql);
    if (orphan) {
        ExFreePool(t);
    } else {
        /* after the lock: a waiter that saw Completed waits for this */
        (void)KeSetEvent(&t->Done, IO_NO_INCREMENT, FALSE);
    }
    return STATUS_MORE_PROCESSING_REQUIRED;
}

/* The block of one send, made with the thread: the IRP for the device
   below's stack after it. NULL: no memory, no record sent. Context:
   PASSIVE_LEVEL. */
UAS_TELE *UasBusRequestNew(PDEVICE_OBJECT lower)
{
    UAS_TELE *t;
    ULONG head = (ULONG)((sizeof(UAS_TELE) + 15) & ~15UL);

    t = (UAS_TELE *)ExAllocatePoolWithTag(NonPagedPool, head + IoSizeOfIrp(lower->StackSize),
                                          UAS_FE_TAG);
    if (t == NULL) {
        return NULL;
    }
    RdcuClUtSet(t, 0, sizeof(UAS_TELE));
    KeInitializeSpinLock(&t->Lock);
    KeInitializeEvent(&t->Done, NotificationEvent, FALSE);
    t->Irp = (PIRP)((PUCHAR)t + head);
    return t;
}

static VOID UasNoteDword(HANDLE key, const WCHAR *name, ULONG value)
{
    UNICODE_STRING n;

    RtlInitUnicodeString(&n, name);
    (VOID)ZwSetValueKey(key, &n, 0, REG_DWORD, &value, sizeof(value));
}

/*
 * The question's outcome as a note of its own, in the UAS device's
 * hardware key (on NT its Device Parameters key): the size taken, where
 * from (UAS_BR_TELE_SRC_*), and the request's NTSTATUS - written whatever
 * the outcome, so an older bus, a reply out of contract or a failed
 * request reads in the registry even when no telemetry can reach the bus
 * and the start fails later. A key that will not open writes nothing.
 * PASSIVE_LEVEL.
 */
static VOID UasNotePolicy(PDEVICE_OBJECT pdo, ULONG bytes, ULONG source,
                          NTSTATUS status, ULONG limit, ULONG why)
{
    HANDLE key;

    if (!NT_SUCCESS(IoOpenDeviceRegistryKey(pdo, PLUGPLAY_REGKEY_DEVICE,
                                            KEY_WRITE, &key))) {
        return;
    }
    UasNoteDword(key, L"RdcUsbUasCommandBytes", bytes);
    UasNoteDword(key, L"RdcUsbUasCommandSource", source);
    UasNoteDword(key, L"RdcUsbUasCommandStatus", (ULONG)status);
    /* The device's own usbstor value as read (0 when absent or not four
     * bytes) and what became of it (UAS_DEVLIM_*). */
    UasNoteDword(key, L"RdcUsbUasDeviceLimit", limit);
    UasNoteDword(key, L"RdcUsbUasDeviceLimitWhy", why);
    ZwClose(key);
}

/* What the query routine saw of the one value it was given: whether it
 * ran, the value's type and length and, when four bytes long, those bytes. */
typedef struct _UAS_REG_READ {
    ULONG Found;
    ULONG Type;
    ULONG Length;
    ULONG Value;
} UAS_REG_READ;

/* Record the raw value for the caller to judge. NOEXPAND keeps string
 * values in their stored form. PASSIVE_LEVEL. */
static NTSTATUS NTAPI UasTakeRegistryValue(WCHAR *ValueName, ULONG ValueType,
                                          PVOID ValueData, ULONG ValueLength,
                                          PVOID Context, PVOID EntryContext)
{
    UAS_REG_READ *r;
    PUCHAR from;

    (void)ValueName;
    (void)Context;
    r = (UAS_REG_READ *)EntryContext;
    r->Found = 1;
    r->Type = ValueType;
    r->Length = ValueLength;
    r->Value = 0;
    if (ValueLength == 4 && ValueData != NULL) {
        from = (PUCHAR)ValueData;
        r->Value = (ULONG)from[0] | ((ULONG)from[1] << 8) |
                   ((ULONG)from[2] << 16) | ((ULONG)from[3] << 24);
    }
    return STATUS_SUCCESS;
}

/* Read one value without DIRECT, which could write a string structure
 * over a four-byte destination. PASSIVE_LEVEL. */
static VOID UasReadRegistryValue(ULONG relative, WCHAR *path, WCHAR *name, UAS_REG_READ *r)
{
    RTL_QUERY_REGISTRY_TABLE table[2];

    RdcuClUtSet(r, 0, sizeof(*r));
    RdcuClUtSet(table, 0, sizeof(table));
    table[0].QueryRoutine = UasTakeRegistryValue;
    table[0].Flags = RTL_QUERY_REGISTRY_REQUIRED | RTL_QUERY_REGISTRY_NOEXPAND;
    table[0].Name = name;
    table[0].EntryContext = r;
    (VOID)RtlQueryRegistryValues(relative, path, table, NULL, NULL);
}

/* Use the services-relative lookup rdcuxhci uses on 9x and NT. A
 * REG_NONE callback with no data is the absent-value sentinel. A stored
 * value of any other form shadows the machine value. PASSIVE_LEVEL. */
const char *UasReadFieldSetting(HANDLE key, const char *name, ULONG *value)
{
    WCHAR wide[64];
    ULONG i;
    UAS_REG_READ r;
    const char *source = "hardware key";

    for (i = 0; name[i] != 0; i++) {
        if (i >= sizeof(wide) / sizeof(wide[0]) - 1 || (UCHAR)name[i] >= 0x80) {
            return "default";
        }
        wide[i] = (WCHAR)(UCHAR)name[i];
    }
    wide[i] = 0;
    RdcuClUtSet(&r, 0, sizeof(r));
    if (key != NULL) {
        UasReadRegistryValue(RTL_REGISTRY_HANDLE, (WCHAR *)key, wide, &r);
    }
    if (!r.Found || (r.Type == REG_NONE && r.Length == 0)) {
        source = "machine key";
        UasReadRegistryValue(RTL_REGISTRY_SERVICES, L"RdcUsb", wide, &r);
    }
    if (r.Found && r.Length == sizeof(ULONG) &&
        (r.Type == REG_DWORD || r.Type == REG_BINARY)) {
        *value = r.Value;
        return source;
    }
    return "default";
}

/*
 * Record 0046, section 4, question 1020: Microsoft's per-device
 * MaximumTransferLength, from
 * HKLM\SYSTEM\CurrentControlSet\Control\usbstor\VVVVPPPP (KB 2581464; the
 * device's idVendor and idProduct, four uppercase hex digits each) - the
 * key Windows' own usbstor.sys reads and the tools that set it write.
 * *r stays all zero when the
 * key or the value is absent. PASSIVE_LEVEL.
 */
static VOID UasReadLimit(USHORT vid, USHORT pid, UAS_REG_READ *r)
{
    static const char hex[] = "0123456789ABCDEF";
    static const char head[] = "usbstor\\";
    WCHAR path[20];
    ULONG ids;
    ULONG i;

    for (i = 0; i < 8; i++) {
        path[i] = (WCHAR)head[i];
    }
    ids = ((ULONG)vid << 16) | (ULONG)pid;
    for (i = 0; i < 8; i++) {
        path[8 + i] = (WCHAR)hex[(ids >> (28 - 4 * i)) & 0xFUL];
    }
    path[16] = 0;
    UasReadRegistryValue(RTL_REGISTRY_CONTROL, path, L"MaximumTransferLength", r);
}

/* The independent allocation survives a late cancel. Completion owns
   it once GivenUp is set (record 0046, section 4). */
ULONG UasWdmPolicy(PVOID context, const UCHAR *device, ULONG ceiling)
{
    UAS_WDM_POLICY *policy = (UAS_WDM_POLICY *)context;
    PDEVICE_OBJECT lower = policy->Lower;
    UAS_TELE *t = UasBusRequestNew(lower);
    UAS_BR_POLICY reply;
    UAS_BR_POLICY *rq = NULL;
    UAS_REG_READ limit;
    PIO_STACK_LOCATION next;
    LARGE_INTEGER bound;
    NTSTATUS status = STATUS_INSUFFICIENT_RESOURCES;
    NTSTATUS w;
    BOOLEAN answered;
    KIRQL irql;
    ULONG sent = UAS_POLICY_SENT_FAILED;
    ULONG busBytes, bytes, source, why;
    ULONG piece, request;
    BOOLEAN ownIos;

    RdcuClUtSet(&reply, 0, sizeof(reply));
    if (t != NULL) {
        rq = (UAS_BR_POLICY *)t->Rec;
        rq->Signature = UAS_BR_POLICY_SIGNATURE;
        rq->Version = UAS_BR_POLICY_VERSION;
        rq->Size = sizeof(*rq);
        t->Status = STATUS_NOT_SUPPORTED;
        IoInitializeIrp(t->Irp, IoSizeOfIrp(lower->StackSize), lower->StackSize);
        t->Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
        next = IoGetNextIrpStackLocation(t->Irp);
        next->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
        next->Parameters.DeviceIoControl.IoControlCode = UAS_BR_POLICY_IOCTL;
        next->Parameters.Others.Argument1 = rq;
        IoSetCompletionRoutine(t->Irp, UasBusRequestDone, t, TRUE, TRUE, TRUE);
        (void)IoCallDriver(lower, t->Irp);
        bound.QuadPart = -50000000;
        w = KeWaitForSingleObject(&t->Done, Executive, KernelMode, FALSE, &bound);
        if (w == STATUS_TIMEOUT) {
            (void)IoCancelIrp((PIRP)t->Irp);
            w = KeWaitForSingleObject(&t->Done, Executive, KernelMode, FALSE, &bound);
        }
        if (w == STATUS_TIMEOUT) {
            KeAcquireSpinLock(&t->Lock, &irql);
            answered = t->Completed;
            if (!answered) {
                t->GivenUp = TRUE;
            }
            KeReleaseSpinLock(&t->Lock, irql);
            if (!answered) {
                t = NULL;
            } else {
                RdcuClAwWaitSignal(&t->Done);
            }
        }
        if (t != NULL) {
            status = t->Status;
            reply = *(UAS_BR_POLICY *)t->Rec;
            ExFreePool(t);
        } else {
            status = STATUS_IO_TIMEOUT;
        }
        if (NT_SUCCESS(status)) {
            sent = UAS_POLICY_SENT_OK;
        } else if (status == STATUS_NOT_SUPPORTED || status == STATUS_INVALID_DEVICE_REQUEST) {
            sent = UAS_POLICY_SENT_UNSUPPORTED;
        } else if (status == STATUS_INVALID_PARAMETER) {
            sent = UAS_POLICY_SENT_REFUSED;
        }
    }
    busBytes = bytes = UasPolicyValue(sent, &reply, &source);
    RdcuClUtLog(RDCUCL_UT_INFO,
        "rdcuas: transfer policy %s (status %08lx, source %lu)\n",
        source == UAS_BR_TELE_SRC_BUS ? "answered" :
        source == UAS_BR_TELE_SRC_UNSUPPORTED ? "not supported" :
        source == UAS_BR_TELE_SRC_MALFORMED ? "refused or malformed" :
        source == UAS_BR_TELE_SRC_TRANSPORT ? "not delivered" : "not asked",
        (unsigned long)status, (unsigned long)source);
    UasReadLimit((USHORT)(device[8] | ((USHORT)device[9] << 8)),
                 (USHORT)(device[10] | ((USHORT)device[11] << 8)), &limit);
    bytes = UasDeviceLimit(bytes, source, limit.Found, limit.Type,
                           limit.Length, limit.Value, &source, &why);
    ownIos = (BOOLEAN)(RdcuPlatIsVmm() && !policy->Mapper);
    request = ownIos ? UasRequestKB(policy->MaxRequestKB) : 0;

    /* Mapper and opted-in IOS both require a bus grant for larger I/O. */
    if ((policy->Mapper || request > 64) && bytes > busBytes) {
        bytes = busBytes;
        source = UAS_BR_TELE_SRC_BUS;
    }
    bytes = UasCommandLimit(bytes, ceiling, request);
    piece = policy->MaxPieceKB == 0 && bytes > 0x10000UL ? bytes / 1024UL : UasPieceKB(policy->MaxPieceKB);
    /* The legacy route applied this cap to the engine. Large IOS keeps
       the request capacity and applies the explicit cap to its pieces. */
    if (ownIos && bytes <= 0x10000UL && bytes > piece * 1024UL) {
        bytes = piece * 1024UL;
    }
    if (ownIos && policy->MaxRequestKB != 0) {
        RdcuClUtLog(RDCUCL_UT_INFO,
            "rdcuas: RdcUsbUasMaxRequestKB %lu, using %lu KiB, engine limit %lu bytes\n",
            (unsigned long)policy->MaxRequestKB, (unsigned long)request, (unsigned long)bytes);
    }
    RdcuClUtLog(RDCUCL_UT_INFO,
        "rdcuas: RdcUsbUasMaxPieceKB %lu, own-IOS ceiling %lu KiB (%s)\n",
        (unsigned long)policy->MaxPieceKB, ownIos ? (unsigned long)piece : 0UL,
        !ownIos ? "inactive" : policy->MaxPieceKB == 0 ? "default" :
        piece != policy->MaxPieceKB ? "clamped" : "set");
    if (policy->Telemetry != NULL) {
        UAS_BR *br = policy->Telemetry;

        br->CommandBytes = bytes;
        br->PolicySource = source;
        if (source == UAS_BR_TELE_SRC_UNSUPPORTED) {
            br->PolicyUnsupported++;
        } else if (source == UAS_BR_TELE_SRC_MALFORMED) {
            br->PolicyMalformed++;
        } else if (source == UAS_BR_TELE_SRC_TRANSPORT) {
            br->PolicyTransport++;
        }
    }
    UasNotePolicy(policy->Pdo, bytes, source, status,
                  (limit.Found && limit.Length == 4) ? limit.Value : 0, why);
    return bytes;
}
