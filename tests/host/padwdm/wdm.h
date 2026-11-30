/* wdm.h - a small kernel for the host test of the game pad driver's front
 * end (tests/host/rdcupdwt.c): the types, macros and routines rdcupdmd.c and
 * rdcupdub.c use, by their documented meaning, and nothing more. Not the
 * kit's header and no text of it; the offsets are not Windows'.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef PADWDM_H
#define PADWDM_H

#include <stddef.h>
#include <string.h>

#define VOID void
#define IN
#define OUT
typedef unsigned char UCHAR, BOOLEAN, KIRQL, *PUCHAR;
typedef char CCHAR;
typedef unsigned short USHORT, WCHAR, *PWCHAR;
typedef const unsigned short *PCWSTR;
typedef unsigned long ULONG, ULONG_PTR, SIZE_T;
typedef long LONG, NTSTATUS;
typedef void *PVOID, *HANDLE;
typedef __int64 LONGLONG;
typedef struct { LONGLONG QuadPart; } LARGE_INTEGER;
#define TRUE 1
#define FALSE 0

#define STATUS_SUCCESS                    ((NTSTATUS)0x00000000L)
#define STATUS_TIMEOUT                    ((NTSTATUS)0x00000102L)
#define STATUS_PENDING                    ((NTSTATUS)0x00000103L)
#define STATUS_INVALID_PARAMETER          ((NTSTATUS)0xC000000DL)
#define STATUS_MORE_PROCESSING_REQUIRED   ((NTSTATUS)0xC0000016L)
#define STATUS_BUFFER_TOO_SMALL           ((NTSTATUS)0xC0000023L)
#define STATUS_DEVICE_DATA_ERROR          ((NTSTATUS)0xC000009CL)
#define STATUS_DEVICE_NOT_CONNECTED       ((NTSTATUS)0xC000009DL)
#define STATUS_INSUFFICIENT_RESOURCES     ((NTSTATUS)0xC000009AL)
#define STATUS_DEVICE_NOT_READY           ((NTSTATUS)0xC00000A3L)
#define STATUS_IO_TIMEOUT                 ((NTSTATUS)0xC00000B5L)
#define STATUS_NOT_SUPPORTED              ((NTSTATUS)0xC00000BBL)
#define STATUS_INTERNAL_ERROR             ((NTSTATUS)0xC00000E5L)
#define STATUS_CANCELLED                  ((NTSTATUS)0xC0000120L)
#define STATUS_DEVICE_CONFIGURATION_ERROR ((NTSTATUS)0xC0000182L)
#define STATUS_INVALID_BUFFER_SIZE        ((NTSTATUS)0xC0000206L)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)

#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define FIELD_OFFSET(t, f) ((ULONG)offsetof(t, f))
#define CONTAINING_RECORD(p, t, f) ((t *)((char *)(p) - offsetof(t, f)))
#define RtlZeroMemory(p, n) memset((p), 0, (n))
#define RtlCopyMemory(d, s, n) memcpy((d), (s), (n))
#define PAGE_SIZE 4096
#define IO_NO_INCREMENT 0
#define PASSIVE_LEVEL 0
#define DISPATCH_LEVEL 2
#define DO_DEVICE_INITIALIZING 0x80
#define KEY_READ 1
#define PLUGPLAY_REGKEY_DEVICE 1
#define PLUGPLAY_REGKEY_DRIVER 2
#define REG_BINARY 3
#define REG_DWORD 4
enum { NonPagedPool };
enum { Executive };
enum { KernelMode };
enum { NotificationEvent };
enum { KeyValuePartialInformation };
enum { SystemPowerState, DevicePowerState };
enum { PowerDeviceUnspecified, PowerDeviceD0, PowerDeviceD1, PowerDeviceD2, PowerDeviceD3 };

#define IRP_MJ_INTERNAL_DEVICE_CONTROL 15
#define IRP_MJ_POWER 22
#define IRP_MJ_PNP 27
#define IRP_MN_START_DEVICE 0
#define IRP_MN_QUERY_REMOVE_DEVICE 1
#define IRP_MN_REMOVE_DEVICE 2
#define IRP_MN_CANCEL_REMOVE_DEVICE 3
#define IRP_MN_STOP_DEVICE 4
#define IRP_MN_QUERY_STOP_DEVICE 5
#define IRP_MN_CANCEL_STOP_DEVICE 6
#define IRP_MN_QUERY_CAPABILITIES 9
#define IRP_MN_SURPRISE_REMOVAL 23
#define IRP_MN_SET_POWER 2

typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
#define InitializeListHead(h) ((h)->Flink = (h)->Blink = (h))
#define IsListEmpty(h) ((h)->Flink == (h))
#define RemoveEntryList(e) ((e)->Blink->Flink = (e)->Flink, (e)->Flink->Blink = (e)->Blink)
PLIST_ENTRY RemoveHeadList(PLIST_ENTRY h);
#define InsertTailList(h, e) ((e)->Flink = (h), (e)->Blink = (h)->Blink, (h)->Blink->Flink = (e), (h)->Blink = (e))

typedef struct { LONG Held; } KSPIN_LOCK;
typedef struct { LONG Signalled; } KEVENT, *PKEVENT;
typedef struct { USHORT Length, MaximumLength; PCWSTR Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct { ULONG TitleIndex, Type, DataLength; UCHAR Data[1]; }
    KEY_VALUE_PARTIAL_INFORMATION, *PKEY_VALUE_PARTIAL_INFORMATION;
typedef struct { ULONG SurpriseRemovalOK; } DEVICE_CAPABILITIES, *PDEVICE_CAPABILITIES;

typedef struct _DEVICE_OBJECT { CCHAR StackSize; ULONG Flags; PVOID DeviceExtension; } DEVICE_OBJECT, *PDEVICE_OBJECT;
struct _IRP;
typedef NTSTATUS (*PIO_COMPLETION_ROUTINE)(PDEVICE_OBJECT, struct _IRP *, PVOID);
typedef VOID (*PDRIVER_CANCEL)(PDEVICE_OBJECT, struct _IRP *);
typedef struct {
    UCHAR MajorFunction, MinorFunction, Pending;
    union {
        struct { ULONG OutputBufferLength, InputBufferLength, IoControlCode; PVOID Type3InputBuffer; } DeviceIoControl;
        struct { PVOID Argument1; } Others;
        struct { int Type; struct { int DeviceState; } State; } Power;
        struct { PDEVICE_CAPABILITIES Capabilities; } DeviceCapabilities;
    } Parameters;
    PIO_COMPLETION_ROUTINE Routine;
    PVOID Context;
} IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct _IRP {
    struct { NTSTATUS Status; ULONG Information; } IoStatus;
    BOOLEAN Cancel, PendingReturned;
    KIRQL CancelIrql;
    PDRIVER_CANCEL CancelRoutine;
    PVOID UserBuffer;
    struct { struct { LIST_ENTRY ListEntry; } Overlay; } Tail;
    /* the test's own */
    int Cur, Count, Below, Completed;
    struct _IRP *Next;
    IO_STACK_LOCATION Stack[4];
} IRP, *PIRP;
#define IoSizeOfIrp(n) ((USHORT)sizeof(IRP))
#define IoGetCurrentIrpStackLocation(i) (&(i)->Stack[(i)->Cur])
#define IoGetNextIrpStackLocation(i) (&(i)->Stack[(i)->Cur - 1])
#define IoCopyCurrentIrpStackLocationToNext(i) ((i)->Stack[(i)->Cur - 1] = (i)->Stack[(i)->Cur], \
    (i)->Stack[(i)->Cur - 1].Routine = NULL)
#define IoSkipCurrentIrpStackLocation(i) ((i)->Cur++)
#define IoMarkIrpPending(i) ((i)->Stack[(i)->Cur].Pending = 1)
#define IoSetCompletionRoutine(i, r, c, a, b, d) ((i)->Stack[(i)->Cur - 1].Routine = (r), \
    (i)->Stack[(i)->Cur - 1].Context = (c))

typedef struct _DRIVER_OBJECT *PDRIVER_OBJECT;
typedef struct _DRIVER_OBJECT {
    NTSTATUS (*MajorFunction[28])(PDEVICE_OBJECT, PIRP);
    struct { NTSTATUS (*AddDevice)(PDRIVER_OBJECT, PDEVICE_OBJECT); } *DriverExtension;
    VOID (*DriverUnload)(PDRIVER_OBJECT);
} DRIVER_OBJECT;

void KeInitializeSpinLock(KSPIN_LOCK *l);
void KeAcquireSpinLock(KSPIN_LOCK *l, KIRQL *irql);
void KeReleaseSpinLock(KSPIN_LOCK *l, KIRQL irql);
KIRQL KeGetCurrentIrql(void);
void KeInitializeEvent(PKEVENT e, int type, BOOLEAN state);
LONG KeSetEvent(PKEVENT e, LONG inc, BOOLEAN wait);
void KeClearEvent(PKEVENT e);
NTSTATUS KeWaitForSingleObject(PVOID e, int reason, int mode, BOOLEAN alertable, LARGE_INTEGER *timeout);
LONG InterlockedIncrement(LONG *v);
LONG InterlockedDecrement(LONG *v);
PVOID ExAllocatePoolWithTag(int type, ULONG n, ULONG tag);
void ExFreePool(PVOID p);
PIRP IoAllocateIrp(CCHAR stack, BOOLEAN quota);
void IoFreeIrp(PIRP irp);
void IoInitializeIrp(PIRP irp, USHORT size, CCHAR stack);
NTSTATUS IoCallDriver(PDEVICE_OBJECT d, PIRP irp);
void IoCompleteRequest(PIRP irp, CCHAR boost);
BOOLEAN IoCancelIrp(PIRP irp);
PDRIVER_CANCEL IoSetCancelRoutine(PIRP irp, PDRIVER_CANCEL r);
void IoReleaseCancelSpinLock(KIRQL irql);
BOOLEAN IoIsWdmVersionAvailable(UCHAR major, UCHAR minor);
NTSTATUS IoOpenDeviceRegistryKey(PDEVICE_OBJECT d, ULONG which, ULONG access, HANDLE *key);
NTSTATUS ZwQueryValueKey(HANDLE key, PUNICODE_STRING name, int cls, PVOID v, ULONG n, ULONG *got);
NTSTATUS ZwClose(HANDLE h);
void RtlInitUnicodeString(PUNICODE_STRING s, PCWSTR p);
NTSTATUS PoCallDriver(PDEVICE_OBJECT d, PIRP irp);
void PoStartNextPowerIrp(PIRP irp);

#endif
