/* ntddk.h - a small kernel for the host test of the serial front end and
 * its NT side (tests/host/rdcusrwt.c; design record 0038, section 7): the
 * types, macros and routines src/class/serial/rdcusrwd.c and rdcusrnt.c
 * use, by their documented meaning, and nothing more. Not the kit's header
 * and no text of it; the layouts are not Windows'. The routines are the
 * test's, on one thread: a wait that nothing the test runs can end is a
 * failure of the test.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef SRNTK_NTDDK_H
#define SRNTK_NTDDK_H

#include <stddef.h>

#if !defined(_MSC_VER) && !defined(__WATCOMC__)
#define __stdcall
#endif

#define _NTDEF_
#define VOID void
typedef unsigned char UCHAR, BOOLEAN, KIRQL, *PUCHAR;
typedef char CHAR, CCHAR;
typedef unsigned short USHORT;
typedef unsigned short WCHAR;
typedef WCHAR *PWSTR;
typedef short SHORT, CSHORT;
typedef unsigned long ULONG, *PULONG;
typedef long LONG, NTSTATUS;
typedef void *PVOID, *HANDLE, **PHANDLE;
#if defined(_MSC_VER) || defined(__WATCOMC__)
typedef __int64 LONGLONG;
#else
typedef long long LONGLONG;
#endif
typedef unsigned long ULONG_PTR;
typedef union { LONGLONG QuadPart; } LARGE_INTEGER, *PLARGE_INTEGER;
#define TRUE 1
#define FALSE 0
#ifndef NULL
#define NULL ((void *)0)
#endif
#define FIELD_OFFSET(t, f) ((ULONG)offsetof(t, f))
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))

#define STATUS_SUCCESS                  ((NTSTATUS)0x00000000L)
#define STATUS_TIMEOUT                  ((NTSTATUS)0x00000102L)
#define STATUS_PENDING                  ((NTSTATUS)0x00000103L)
#define STATUS_DEVICE_BUSY              ((NTSTATUS)0x80000011L)
#define STATUS_UNSUCCESSFUL             ((NTSTATUS)0xC0000001L)
#define STATUS_INVALID_PARAMETER        ((NTSTATUS)0xC000000DL)
#define STATUS_NO_SUCH_DEVICE           ((NTSTATUS)0xC000000EL)
#define STATUS_INVALID_DEVICE_REQUEST   ((NTSTATUS)0xC0000010L)
#define STATUS_MORE_PROCESSING_REQUIRED ((NTSTATUS)0xC0000016L)
#define STATUS_ACCESS_DENIED            ((NTSTATUS)0xC0000022L)
#define STATUS_BUFFER_TOO_SMALL         ((NTSTATUS)0xC0000023L)
#define STATUS_OBJECT_NAME_COLLISION    ((NTSTATUS)0xC0000035L)
#define STATUS_DELETE_PENDING           ((NTSTATUS)0xC0000056L)
#define STATUS_INSUFFICIENT_RESOURCES   ((NTSTATUS)0xC000009AL)
#define STATUS_CANCELLED                ((NTSTATUS)0xC0000120L)
#define STATUS_IO_DEVICE_ERROR          ((NTSTATUS)0xC0000185L)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)

#define IO_NO_INCREMENT 0
#define IO_SERIAL_INCREMENT 2
enum { NonPagedPool };
enum { Executive };
enum { KernelMode };
enum { NotificationEvent, SynchronizationEvent };

typedef struct { int Held; } KSPIN_LOCK, *PKSPIN_LOCK;
typedef struct { int Type; int Signalled; } KEVENT, *PKEVENT;

typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
#define InitializeListHead(h) ((h)->Flink = (h)->Blink = (h))
#define IsListEmpty(h) ((h)->Flink == (h))
void InsertTailList(PLIST_ENTRY h, PLIST_ENTRY e);
void RemoveEntryList(PLIST_ENTRY e);
/* a statement, not an expression, as in the kits of NT 4.0 and 2000 */
#define RemoveHeadList(h) (h)->Flink; {RemoveEntryList((h)->Flink);}

struct _KDPC;
typedef void (*PKDEFERRED_ROUTINE)(struct _KDPC *, PVOID, PVOID, PVOID);
typedef struct _KDPC { PKDEFERRED_ROUTINE Routine; PVOID Context; int Queued; } KDPC, *PKDPC;
typedef struct _KTIMER { int Set; LONGLONG Due; PKDPC Dpc; } KTIMER, *PKTIMER;

typedef struct { USHORT Length, MaximumLength; PWSTR Buffer; } UNICODE_STRING, *PUNICODE_STRING;

#define FILE_DEVICE_SERIAL_PORT 0x0000001BUL
#define FILE_DEVICE_UNKNOWN     0x00000022UL
#define DO_BUFFERED_IO          0x00000004UL
#define DO_DEVICE_INITIALIZING  0x00000080UL
#define DO_POWER_PAGABLE        0x00002000UL

#define IRP_MJ_CREATE                   0x00
#define IRP_MJ_CLOSE                    0x02
#define IRP_MJ_READ                     0x03
#define IRP_MJ_WRITE                    0x04
#define IRP_MJ_DEVICE_CONTROL           0x0e
#define IRP_MJ_CLEANUP                  0x12
#define IRP_MJ_POWER                    0x16
#define IRP_MJ_SYSTEM_CONTROL           0x17
#define IRP_MJ_PNP                      0x1b
#define IRP_MJ_MAXIMUM_FUNCTION         0x1b
#define IRP_MN_START_DEVICE             0x00
#define IRP_MN_QUERY_REMOVE_DEVICE      0x01
#define IRP_MN_REMOVE_DEVICE            0x02
#define IRP_MN_CANCEL_REMOVE_DEVICE     0x03
#define IRP_MN_STOP_DEVICE              0x04
#define IRP_MN_QUERY_STOP_DEVICE        0x05
#define IRP_MN_CANCEL_STOP_DEVICE       0x06
#define IRP_MN_SURPRISE_REMOVAL         0x17

struct _IRP;
struct _DEVICE_OBJECT;
struct _DRIVER_OBJECT;
typedef NTSTATUS (*PDRIVER_DISPATCH)(struct _DEVICE_OBJECT *, struct _IRP *);
typedef VOID (*PDRIVER_CANCEL)(struct _DEVICE_OBJECT *, struct _IRP *);
typedef NTSTATUS (*PIO_COMPLETION_ROUTINE)(struct _DEVICE_OBJECT *, struct _IRP *, PVOID);
typedef NTSTATUS (*PDRIVER_ADD_DEVICE)(struct _DRIVER_OBJECT *, struct _DEVICE_OBJECT *);
typedef VOID (*PDRIVER_UNLOAD)(struct _DRIVER_OBJECT *);

typedef struct _DEVICE_OBJECT {
    struct _DRIVER_OBJECT *DriverObject;
    PVOID DeviceExtension;
    ULONG Flags;
    ULONG DeviceType;
    WCHAR Name[64];                 /* the test's: the name it was made with */
    int Deleted;                    /* the test's */
} DEVICE_OBJECT, *PDEVICE_OBJECT;

typedef struct _DRIVER_EXTENSION { PDRIVER_ADD_DEVICE AddDevice; } DRIVER_EXTENSION, *PDRIVER_EXTENSION;

typedef struct _DRIVER_OBJECT {
    PDRIVER_EXTENSION DriverExtension;
    PDRIVER_UNLOAD DriverUnload;
    PVOID DriverStart;
    ULONG DriverSize;
    PDRIVER_DISPATCH MajorFunction[IRP_MJ_MAXIMUM_FUNCTION + 1];
} DRIVER_OBJECT, *PDRIVER_OBJECT;

typedef struct {
    UCHAR MajorFunction, MinorFunction;
    UCHAR Control;
    PIO_COMPLETION_ROUTINE CompletionRoutine;
    PVOID Context;
    union {
        struct { ULONG Length; } Read;
        struct { ULONG Length; } Write;
        struct { ULONG OutputBufferLength; ULONG InputBufferLength; ULONG IoControlCode; } DeviceIoControl;
    } Parameters;
} IO_STACK_LOCATION, *PIO_STACK_LOCATION;

#define SRNTK_STACK 4
typedef struct _IRP {
    struct { NTSTATUS Status; ULONG_PTR Information; } IoStatus;
    union { PVOID SystemBuffer; } AssociatedIrp;
    BOOLEAN Cancel;
    KIRQL CancelIrql;
    PDRIVER_CANCEL CancelRoutine;
    union {
        struct {
            PVOID DriverContext[4];
            LIST_ENTRY ListEntry;
        } Overlay;
    } Tail;
    CHAR CurrentLocation;           /* 1 to SRNTK_STACK; the location in use is Stack[CurrentLocation - 1] */
    int Pending;                    /* the test's: IoMarkIrpPending */
    int Completed;                  /* the test's: IoCompleteRequest calls */
    IO_STACK_LOCATION Stack[SRNTK_STACK];
} IRP, *PIRP;

#define IoGetCurrentIrpStackLocation(i) (&(i)->Stack[(i)->CurrentLocation - 1])
#define IoMarkIrpPending(i) ((i)->Pending = 1)
#define IoCompleteRequest(i, n) IofCompleteRequest((i), (n))
#define IoSetCancelRoutine(i, r) SrntkSetCancelRoutine((i), (r))
#define IoCopyCurrentIrpStackLocationToNext(i) SrntkCopyToNext(i)
#define IoSkipCurrentIrpStackLocation(i) SrntkSkip(i)
#define IoSetCompletionRoutine(i, r, c, a, b, d) SrntkSetCompletion((i), (r), (c))

/* the registry, as far as the front end reads it */
typedef struct { ULONG TitleIndex; ULONG Type; ULONG DataLength; UCHAR Data[1]; } KEY_VALUE_PARTIAL_INFORMATION,
    *PKEY_VALUE_PARTIAL_INFORMATION;
enum { KeyValuePartialInformation = 2 };
#define REG_SZ                  1
#define REG_BINARY              3
#define REG_DWORD               4
#define PLUGPLAY_REGKEY_DRIVER  2
#define KEY_READ                0x20019UL
#define RTL_REGISTRY_DEVICEMAP  4

void KeInitializeSpinLock(PKSPIN_LOCK l);
void KeAcquireSpinLock(PKSPIN_LOCK l, KIRQL *irql);
void KeReleaseSpinLock(PKSPIN_LOCK l, KIRQL irql);
void KeAcquireSpinLockAtDpcLevel(PKSPIN_LOCK l);
void KeReleaseSpinLockFromDpcLevel(PKSPIN_LOCK l);
void KeInitializeEvent(PKEVENT e, int type, BOOLEAN state);
LONG KeSetEvent(PKEVENT e, LONG inc, BOOLEAN wait);
void KeClearEvent(PKEVENT e);
NTSTATUS KeWaitForSingleObject(PVOID o, int reason, int mode, BOOLEAN alertable, PLARGE_INTEGER timeout);
NTSTATUS KeDelayExecutionThread(int mode, BOOLEAN alertable, PLARGE_INTEGER interval);
void KeInitializeTimer(PKTIMER t);
BOOLEAN KeSetTimer(PKTIMER t, LARGE_INTEGER due, PKDPC dpc);
BOOLEAN KeCancelTimer(PKTIMER t);
void KeInitializeDpc(PKDPC d, PKDEFERRED_ROUTINE r, PVOID ctx);
BOOLEAN KeInsertQueueDpc(PKDPC d, PVOID a1, PVOID a2);
LONG InterlockedIncrement(LONG *v);
LONG InterlockedDecrement(LONG *v);
PDRIVER_CANCEL SrntkSetCancelRoutine(PIRP irp, PDRIVER_CANCEL r);
void IoReleaseCancelSpinLock(KIRQL irql);
void IofCompleteRequest(PIRP irp, int boost);
PVOID ExAllocatePoolWithTag(int type, ULONG n, ULONG tag);
void ExFreePool(PVOID p);
NTSTATUS IoCreateDevice(PDRIVER_OBJECT driver, ULONG extension, PUNICODE_STRING name, ULONG type,
                        ULONG characteristics, BOOLEAN exclusive, PDEVICE_OBJECT *out);
void IoDeleteDevice(PDEVICE_OBJECT d);
NTSTATUS IoCreateSymbolicLink(PUNICODE_STRING link, PUNICODE_STRING target);
NTSTATUS IoDeleteSymbolicLink(PUNICODE_STRING link);
void RtlInitUnicodeString(PUNICODE_STRING s, const WCHAR *text);
NTSTATUS RtlWriteRegistryValue(ULONG rel, const WCHAR *path, const WCHAR *name, ULONG type, PVOID data, ULONG len);
NTSTATUS RtlDeleteRegistryValue(ULONG rel, const WCHAR *path, const WCHAR *name);
NTSTATUS IoOpenDeviceRegistryKey(PDEVICE_OBJECT pdo, ULONG which, ULONG access, PHANDLE key);
NTSTATUS ZwQueryValueKey(HANDLE key, PUNICODE_STRING name, int cls, PVOID info, ULONG len, PULONG got);
NTSTATUS ZwClose(HANDLE h);
PDEVICE_OBJECT IoAttachDeviceToDeviceStack(PDEVICE_OBJECT self, PDEVICE_OBJECT target);
void IoDetachDevice(PDEVICE_OBJECT target);
NTSTATUS IoCallDriver(PDEVICE_OBJECT d, PIRP irp);
void PoStartNextPowerIrp(PIRP irp);
NTSTATUS PoCallDriver(PDEVICE_OBJECT d, PIRP irp);
void SrntkCopyToNext(PIRP irp);
void SrntkSkip(PIRP irp);
void SrntkSetCompletion(PIRP irp, PIO_COMPLETION_ROUTINE r, PVOID ctx);

#endif
