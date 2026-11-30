/* wdm.h - a small kernel for the host test of the storage WDM front end
 * (tests/host/rdcumswt.c; design record 0029, section 9): the types,
 * macros and routines src/basic/storage/rdcumswd.c uses, by their
 * documented meaning, and nothing more. Not the kit's header and no text
 * of it; the layouts are not Windows'. The routines are the test's, on one
 * thread: a wait on an event that is not signalled is a failure of the
 * test, since nothing else could signal it.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef MSWDM_WDM_H
#define MSWDM_WDM_H

#include <stddef.h>

#if !defined(_MSC_VER) && !defined(__WATCOMC__)
#define __stdcall
#endif

#define _NTDEF_
#define VOID void
#define IN
#define OUT
typedef unsigned char UCHAR, BOOLEAN, KIRQL, *PUCHAR;
typedef char CHAR, CCHAR;
typedef unsigned short USHORT, WCHAR;
typedef WCHAR *PWSTR;
typedef const WCHAR *PCWSTR;
typedef short SHORT;
typedef unsigned long ULONG, *PULONG;
typedef long LONG, NTSTATUS;
typedef void *PVOID, *HANDLE;
typedef size_t ULONG_PTR;
#define TRUE 1
#define FALSE 0
#ifndef NULL
#define NULL ((void *)0)
#endif

#define STATUS_NOT_IMPLEMENTED         ((NTSTATUS)0xC0000002L)
#define STATUS_INVALID_PARAMETER       ((NTSTATUS)0xC000000DL)
#define STATUS_DEVICE_BUSY             ((NTSTATUS)0x80000011L)
#define STATUS_DEVICE_PROTOCOL_ERROR   ((NTSTATUS)0xC0000186L)
#define STATUS_BUFFER_TOO_SMALL ((NTSTATUS)0xC0000023L)
#define STATUS_SUCCESS                  ((NTSTATUS)0x00000000L)
#define STATUS_PENDING                  ((NTSTATUS)0x00000103L)
#define STATUS_UNSUCCESSFUL             ((NTSTATUS)0xC0000001L)
#define STATUS_NO_SUCH_DEVICE           ((NTSTATUS)0xC000000EL)
#define STATUS_INVALID_DEVICE_REQUEST   ((NTSTATUS)0xC0000010L)
#define STATUS_MORE_PROCESSING_REQUIRED ((NTSTATUS)0xC0000016L)
#define STATUS_OBJECT_NAME_NOT_FOUND    ((NTSTATUS)0xC0000034L)
#define STATUS_DELETE_PENDING           ((NTSTATUS)0xC0000056L)
#define STATUS_INSUFFICIENT_RESOURCES   ((NTSTATUS)0xC000009AL)
#define STATUS_NOT_SUPPORTED            ((NTSTATUS)0xC00000BBL)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)

#define IO_NO_INCREMENT 0
enum { NonPagedPool, PagedPool };
enum { Executive };
enum { PASSIVE_LEVEL };
enum { PowerDeviceD0 = 1, PowerDeviceD3 = 4 };
enum { KernelMode, UserMode };
enum { NotificationEvent, SynchronizationEvent };

typedef struct { int Held; } KSPIN_LOCK;
typedef struct { int Type; int Signalled; } KEVENT, *PKEVENT;

typedef struct { USHORT Length, MaximumLength; PWSTR Buffer; } UNICODE_STRING, *PUNICODE_STRING;

#define REG_BINARY 3
#define REG_DWORD 4
#define KEY_READ 0x20019UL
#define PLUGPLAY_REGKEY_DRIVER 2
enum { KeyValueBasicInformation, KeyValueFullInformation, KeyValuePartialInformation };
typedef struct { ULONG TitleIndex, Type, DataLength; UCHAR Data[1]; }
    KEY_VALUE_PARTIAL_INFORMATION, *PKEY_VALUE_PARTIAL_INFORMATION;

#define FILE_DEVICE_MASS_STORAGE 0x0000002DUL
#define DO_DEVICE_INITIALIZING 0x00000080UL
#define DO_POWER_PAGABLE 0x00002000UL

#define IRP_MJ_CREATE 0x00
#define IRP_MJ_CLOSE 0x02
#define IRP_MJ_DEVICE_CONTROL 0x0e
#define IRP_MJ_INTERNAL_DEVICE_CONTROL 0x0f
#define IRP_MJ_POWER 0x16
#define IRP_MJ_SYSTEM_CONTROL 0x17
#define IRP_MJ_PNP 0x1b
#define IRP_MJ_MAXIMUM_FUNCTION 0x1b

#define IRP_MN_START_DEVICE 0x00
#define IRP_MN_QUERY_REMOVE_DEVICE 0x01
#define IRP_MN_REMOVE_DEVICE 0x02
#define IRP_MN_CANCEL_REMOVE_DEVICE 0x03
#define IRP_MN_STOP_DEVICE 0x04
#define IRP_MN_QUERY_STOP_DEVICE 0x05
#define IRP_MN_CANCEL_STOP_DEVICE 0x06
#define IRP_MN_QUERY_DEVICE_RELATIONS 0x07
#define IRP_MN_QUERY_CAPABILITIES 0x09
#define IRP_MN_SURPRISE_REMOVAL 0x17
#define IRP_MN_SET_POWER 0x02

struct _IRP;
struct _DEVICE_OBJECT;
struct _DRIVER_OBJECT;
typedef NTSTATUS (*PIO_COMPLETION_ROUTINE)(struct _DEVICE_OBJECT *, struct _IRP *, PVOID);
typedef NTSTATUS (*PDRIVER_DISPATCH)(struct _DEVICE_OBJECT *, struct _IRP *);
typedef NTSTATUS (*PDRIVER_ADD_DEVICE)(struct _DRIVER_OBJECT *, struct _DEVICE_OBJECT *);
typedef VOID (*PDRIVER_UNLOAD)(struct _DRIVER_OBJECT *);

typedef struct _DEVICE_OBJECT {
    struct _DRIVER_OBJECT *DriverObject;
    PVOID DeviceExtension;
    ULONG Flags;
    ULONG DeviceType;
    CCHAR StackSize;
    PDRIVER_DISPATCH Below;         /* the test's: a device of the driver below */
    struct _DEVICE_OBJECT *AttachedTo;
    int Deleted;
} DEVICE_OBJECT, *PDEVICE_OBJECT;

typedef enum { BusRelations, EjectionRelations, PowerRelations, RemovalRelations, TargetDeviceRelation }
    DEVICE_RELATION_TYPE;
typedef struct { ULONG Count; PDEVICE_OBJECT Objects[1]; } DEVICE_RELATIONS, *PDEVICE_RELATIONS;

typedef struct { PDRIVER_ADD_DEVICE AddDevice; } DRIVER_EXTENSION;
typedef struct _DRIVER_OBJECT {
    PDRIVER_DISPATCH MajorFunction[IRP_MJ_MAXIMUM_FUNCTION + 1];
    DRIVER_EXTENSION *DriverExtension;
    PDRIVER_UNLOAD DriverUnload;
} DRIVER_OBJECT, *PDRIVER_OBJECT;

#define SL_PENDING_RETURNED 0x01
typedef struct {
    UCHAR MajorFunction, MinorFunction;
    UCHAR Control;                  /* SL_PENDING_RETURNED: this location's driver returned pending */
    PIO_COMPLETION_ROUTINE Routine;
    PVOID Context;
    union {
        struct { DEVICE_RELATION_TYPE Type; } QueryDeviceRelations;
        struct { PVOID Argument1; } Others;
        struct { ULONG OutputBufferLength, InputBufferLength, IoControlCode; } DeviceIoControl;
        struct { int Type; union { int SystemState; int DeviceState; } State; } Power;
    } Parameters;
} IO_STACK_LOCATION, *PIO_STACK_LOCATION;

enum { DevicePropertyCompatibleIDs };
enum { SystemPowerState, DevicePowerState };
enum { PowerSystemUnspecified, PowerSystemWorking, PowerSystemSleeping1,
       PowerSystemSleeping2, PowerSystemSleeping3, PowerSystemHibernate, PowerSystemShutdown };
typedef union { __int64 QuadPart; } LARGE_INTEGER;
typedef VOID (*PKSTART_ROUTINE)(PVOID);
typedef struct { PKSTART_ROUTINE Run; PVOID Context; } WORK_QUEUE_ITEM;
enum { DelayedWorkQueue };
typedef struct { NTSTATUS Status; ULONG_PTR Information; } IO_STATUS_BLOCK;
void ExInitializeWorkItem(WORK_QUEUE_ITEM *item, PKSTART_ROUTINE run, PVOID context);
void ExQueueWorkItem(WORK_QUEUE_ITEM *item, int queue);
KIRQL KeGetCurrentIrql(void);
void KeClearEvent(PKEVENT e);
#include <string.h>
#define RtlCopyMemory(d, s, n) memcpy((d), (s), (n))
#define RtlZeroMemory(d, n) memset((d), 0, (n))
#define THREAD_ALL_ACCESS 0x1fffff
NTSTATUS IoGetDeviceProperty(PDEVICE_OBJECT d, int prop, ULONG size, PVOID buf, PULONG got);
NTSTATUS PsCreateSystemThread(HANDLE *h, ULONG access, PVOID a, PVOID b, PVOID c, PKSTART_ROUTINE fn, PVOID ctx);
NTSTATUS PsTerminateSystemThread(NTSTATUS status);
NTSTATUS ObReferenceObjectByHandle(HANDLE h, ULONG access, PVOID type, int mode, PVOID *obj, PVOID info);
void ObDereferenceObject(PVOID obj);
BOOLEAN IoIsWdmVersionAvailable(UCHAR major, UCHAR minor);
NTSTATUS ZwWaitForSingleObject(HANDLE h, BOOLEAN alertable, PVOID timeout);
NTSTATUS KeDelayExecutionThread(int mode, BOOLEAN alertable, LARGE_INTEGER *delay);

#define MSWDM_STACK 4
typedef struct _IRP {
    struct { NTSTATUS Status; ULONG_PTR Information; } IoStatus;
    struct { PVOID SystemBuffer; } AssociatedIrp;
    int RequestorMode;
    int Cur;                        /* the current location; Cur - 1 the next */
    int Completed;                  /* the test's: IoCompleteRequest calls */
    BOOLEAN PendingReturned;        /* set from each location's mark as completion goes up */
    IO_STACK_LOCATION Stack[MSWDM_STACK];
} IRP, *PIRP;

PIRP IoBuildDeviceIoControlRequest(ULONG code, PDEVICE_OBJECT dev, PVOID in, ULONG inBytes,
                                  PVOID out, ULONG outBytes, BOOLEAN internal,
                                  PKEVENT done, IO_STATUS_BLOCK *reply);

#define IoGetCurrentIrpStackLocation(i) (&(i)->Stack[(i)->Cur])
#define IoGetNextIrpStackLocation(i) (&(i)->Stack[(i)->Cur - 1])
#define IoSkipCurrentIrpStackLocation(i) ((i)->Cur++)
#define IoCopyCurrentIrpStackLocationToNext(i) ((i)->Stack[(i)->Cur - 1].MajorFunction = \
    (i)->Stack[(i)->Cur].MajorFunction, (i)->Stack[(i)->Cur - 1].MinorFunction = \
    (i)->Stack[(i)->Cur].MinorFunction, \
    (i)->Stack[(i)->Cur - 1].Parameters = (i)->Stack[(i)->Cur].Parameters, \
    (i)->Stack[(i)->Cur - 1].Control = 0, \
    (i)->Stack[(i)->Cur - 1].Routine = NULL, (i)->Stack[(i)->Cur - 1].Context = NULL)
#define IoMarkIrpPending(i) ((i)->Stack[(i)->Cur].Control |= SL_PENDING_RETURNED)
#define IoSetCompletionRoutine(i, r, c, a, b, d) ((i)->Stack[(i)->Cur - 1].Routine = (r), \
    (i)->Stack[(i)->Cur - 1].Context = (c))
#define IoCallDriver(d, i) IofCallDriver((d), (i))
#define IoCompleteRequest(i, n) IofCompleteRequest((i), (n))

void KeInitializeSpinLock(KSPIN_LOCK *l);
void KeAcquireSpinLock(KSPIN_LOCK *l, KIRQL *irql);
void KeReleaseSpinLock(KSPIN_LOCK *l, KIRQL irql);
void KeInitializeEvent(PKEVENT e, int type, BOOLEAN state);
LONG KeSetEvent(PKEVENT e, LONG inc, BOOLEAN wait);
NTSTATUS KeWaitForSingleObject(PVOID o, int reason, int mode, BOOLEAN alertable, PVOID timeout);
LONG InterlockedIncrement(LONG *p);
LONG InterlockedDecrement(LONG *p);
PVOID ExAllocatePoolWithTag(int type, ULONG n, ULONG tag);
void ExFreePool(PVOID p);
NTSTATUS IoCreateDevice(PDRIVER_OBJECT driver, ULONG extension, PUNICODE_STRING name, ULONG type,
                        ULONG characteristics, BOOLEAN exclusive, PDEVICE_OBJECT *out);
PDEVICE_OBJECT IoAttachDeviceToDeviceStack(PDEVICE_OBJECT source, PDEVICE_OBJECT target);
void IoDetachDevice(PDEVICE_OBJECT target);
void IoDeleteDevice(PDEVICE_OBJECT d);
NTSTATUS IofCallDriver(PDEVICE_OBJECT d, PIRP irp);
void IofCompleteRequest(PIRP irp, int boost);
void PoStartNextPowerIrp(PIRP irp);
NTSTATUS PoCallDriver(PDEVICE_OBJECT d, PIRP irp);
NTSTATUS IoOpenDeviceRegistryKey(PDEVICE_OBJECT d, ULONG which, ULONG access, HANDLE *key);
NTSTATUS ZwQueryValueKey(HANDLE key, PUNICODE_STRING name, int cls, PVOID info, ULONG length, PULONG got);
NTSTATUS ZwClose(HANDLE h);
void IoInvalidateDeviceRelations(PDEVICE_OBJECT d, DEVICE_RELATION_TYPE type);

#endif
