/* wdm.h - a small kernel for the host test of the UAS WDM front end
 * (tests/host/rdcuaswt.c; design record 0037, section 11): the types,
 * macros and routines src/basic/uas/rdcuasfd.c and rdcuaspd.c use, by
 * their documented meaning, and nothing more. Not the kit's header and no
 * text of it; the layouts are not Windows'. The routines are the test's,
 * on one thread: a system thread runs only when the test runs it or waits
 * for its end, and a wait on an event that is not signalled, outside such
 * a thread, runs every thread not ended once and is a failure of the test
 * if the event is still not signalled, since nothing else could signal it.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef UASWDM_WDM_H
#define UASWDM_WDM_H

#include <stddef.h>

#if !defined(_MSC_VER) && !defined(__WATCOMC__)
#define __stdcall
#endif

#define _NTDEF_
#define VOID void
#define IN
#define NTAPI
#define NTSYSAPI
#define NTKERNELAPI
typedef unsigned char UCHAR, BOOLEAN, KIRQL, *PUCHAR;
typedef char CHAR, CCHAR;
typedef unsigned short USHORT, WCHAR, *PWCHAR;
typedef short SHORT;
typedef unsigned long ULONG, *PULONG;
typedef long LONG, NTSTATUS;
typedef void *PVOID, *HANDLE;
#ifdef _WIN64
typedef unsigned __int64 ULONG_PTR;
#else
typedef unsigned long ULONG_PTR;
#endif
#define TRUE 1
#define FALSE 0
#ifndef NULL
#define NULL ((void *)0)
#endif

#define STATUS_SUCCESS                  ((NTSTATUS)0x00000000L)
#define STATUS_TIMEOUT                  ((NTSTATUS)0x00000102L)
#define STATUS_PENDING                  ((NTSTATUS)0x00000103L)
#define STATUS_DEVICE_BUSY              ((NTSTATUS)0x80000011L)
#define STATUS_UNSUCCESSFUL             ((NTSTATUS)0xC0000001L)
#define STATUS_INFO_LENGTH_MISMATCH     ((NTSTATUS)0xC0000004L)
#define STATUS_INVALID_PARAMETER        ((NTSTATUS)0xC000000DL)
#define STATUS_NO_SUCH_DEVICE           ((NTSTATUS)0xC000000EL)
#define STATUS_INVALID_DEVICE_REQUEST   ((NTSTATUS)0xC0000010L)
#define STATUS_MORE_PROCESSING_REQUIRED ((NTSTATUS)0xC0000016L)
#define STATUS_BUFFER_TOO_SMALL         ((NTSTATUS)0xC0000023L)
#define STATUS_OBJECT_NAME_NOT_FOUND    ((NTSTATUS)0xC0000034L)
#define STATUS_OBJECT_NAME_COLLISION    ((NTSTATUS)0xC0000035L)
#define STATUS_DELETE_PENDING           ((NTSTATUS)0xC0000056L)
#define STATUS_INSUFFICIENT_RESOURCES   ((NTSTATUS)0xC000009AL)
#define STATUS_IO_TIMEOUT               ((NTSTATUS)0xC00000B5L)
#define STATUS_INVALID_USER_BUFFER      ((NTSTATUS)0xC00000E8L)
#define STATUS_NOT_SUPPORTED            ((NTSTATUS)0xC00000BBL)
#define STATUS_CANCELLED                ((NTSTATUS)0xC0000120L)
#define STATUS_IO_DEVICE_ERROR          ((NTSTATUS)0xC0000185L)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)

#define FIELD_OFFSET(t, f) ((LONG)offsetof(t, f))
#define PAGE_SIZE 4096UL
#define IO_NO_INCREMENT 0
enum { NonPagedPool, PagedPool };
enum { Executive };
enum { KernelMode, UserMode };
typedef UCHAR KPROCESSOR_MODE;
typedef enum { IoReadAccess, IoWriteAccess, IoModifyAccess } LOCK_OPERATION;
#define PASSIVE_LEVEL 0
#define DISPATCH_LEVEL 2
enum { NotificationEvent, SynchronizationEvent };

typedef struct { int Held; } KSPIN_LOCK;
typedef struct { int Kind; int Type; int Signalled; } KEVENT, *PKEVENT;
typedef struct { USHORT Length, MaximumLength; WCHAR *Buffer; } UNICODE_STRING, *PUNICODE_STRING;
#if defined(_MSC_VER)
typedef __int64 LONGLONG;
typedef unsigned __int64 ULONGLONG;
#else
typedef long long LONGLONG;
typedef unsigned long long ULONGLONG;
#endif
typedef struct { LONGLONG QuadPart; } LARGE_INTEGER, *PLARGE_INTEGER;

#define FILE_DEVICE_MASS_STORAGE 0x0000002DUL
#define FILE_DEVICE_CONTROLLER 0x00000004UL
#define DO_DIRECT_IO 0x00000010UL
#define DO_DEVICE_INITIALIZING 0x00000080UL
#define DO_POWER_PAGABLE 0x00002000UL

#define IRP_MJ_CREATE 0x00
#define IRP_MJ_CLOSE 0x02
#define IRP_MJ_READ 0x03
#define IRP_MJ_DEVICE_CONTROL 0x0e
#define IRP_MJ_INTERNAL_DEVICE_CONTROL 0x0f
#define IRP_MJ_SCSI IRP_MJ_INTERNAL_DEVICE_CONTROL
#define IRP_MJ_CLEANUP 0x12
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
#define IRP_MN_QUERY_RESOURCES 0x0a
#define IRP_MN_QUERY_DEVICE_TEXT 0x0c
#define IRP_MN_QUERY_ID 0x13
#define IRP_MN_SURPRISE_REMOVAL 0x17
#define IRP_MN_SET_POWER 0x02
#define IRP_MN_QUERY_POWER 0x03

typedef enum { BusRelations, EjectionRelations, PowerRelations, RemovalRelations, TargetDeviceRelation } DEVICE_RELATION_TYPE;
typedef enum { BusQueryDeviceID, BusQueryHardwareIDs, BusQueryCompatibleIDs, BusQueryInstanceID } BUS_QUERY_ID_TYPE;
typedef enum { DeviceTextDescription, DeviceTextLocationInformation } DEVICE_TEXT_TYPE;
typedef enum { PowerSystemUnspecified, PowerSystemWorking, PowerSystemSleeping1, PowerSystemSleeping2,
               PowerSystemSleeping3, PowerSystemHibernate, PowerSystemShutdown, PowerSystemMaximum } SYSTEM_POWER_STATE;
typedef enum { PowerDeviceUnspecified, PowerDeviceD0, PowerDeviceD1, PowerDeviceD2, PowerDeviceD3 } DEVICE_POWER_STATE;
typedef enum { SystemPowerState, DevicePowerState } POWER_STATE_TYPE;
typedef union { SYSTEM_POWER_STATE SystemState; DEVICE_POWER_STATE DeviceState; } POWER_STATE;

typedef struct {
    USHORT Size, Version;
    BOOLEAN DeviceD1, DeviceD2, LockSupported, EjectSupported, Removable, DockDevice, UniqueID,
            SilentInstall, RawDeviceOK, SurpriseRemovalOK, WakeFromD0, WakeFromD1, WakeFromD2, WakeFromD3;
    ULONG Address, UINumber;
    DEVICE_POWER_STATE DeviceState[PowerSystemMaximum];
    SYSTEM_POWER_STATE SystemWake;
    DEVICE_POWER_STATE DeviceWake;
} DEVICE_CAPABILITIES, *PDEVICE_CAPABILITIES;

struct _IRP;
struct _DEVICE_OBJECT;
struct _DRIVER_OBJECT;
typedef NTSTATUS (*PIO_COMPLETION_ROUTINE)(struct _DEVICE_OBJECT *, struct _IRP *, PVOID);
typedef NTSTATUS (*PDRIVER_DISPATCH)(struct _DEVICE_OBJECT *, struct _IRP *);
typedef NTSTATUS (*PDRIVER_ADD_DEVICE)(struct _DRIVER_OBJECT *, struct _DEVICE_OBJECT *);
typedef VOID (*PDRIVER_UNLOAD)(struct _DRIVER_OBJECT *);
typedef VOID (*PKSTART_ROUTINE)(PVOID);

typedef struct _DEVICE_OBJECT {
    struct _DRIVER_OBJECT *DriverObject;
    PVOID DeviceExtension;
    ULONG Flags;
    ULONG DeviceType;
    PDRIVER_DISPATCH Below;         /* the test's: a device of the driver below */
    struct _DEVICE_OBJECT *AttachedTo;
    int Deleted;
    int Refs;                       /* the test's: ObReferenceObject less ObDereferenceObject */
    char Name[40];                  /* the test's: the name it was made with, ASCII, or empty */
    ULONG Characteristics;          /* the test's: as IoCreateDevice was given them */
    CCHAR StackSize;
} DEVICE_OBJECT, *PDEVICE_OBJECT;

typedef struct { ULONG Count; PDEVICE_OBJECT Objects[1]; } DEVICE_RELATIONS, *PDEVICE_RELATIONS;

typedef struct { PDRIVER_ADD_DEVICE AddDevice; } DRIVER_EXTENSION;
typedef struct _DRIVER_OBJECT {
    PDRIVER_DISPATCH MajorFunction[IRP_MJ_MAXIMUM_FUNCTION + 1];
    DRIVER_EXTENSION *DriverExtension;
    PDRIVER_UNLOAD DriverUnload;
} DRIVER_OBJECT, *PDRIVER_OBJECT;

#define MDL_MAPPED_TO_SYSTEM_VA 0x0001
#define MDL_SOURCE_IS_NONPAGED_POOL 0x0004
typedef struct _MDL {
    USHORT MdlFlags;
    PVOID MappedSystemVa;
    PVOID Va;                       /* the test's: the address it describes */
    ULONG ByteCount;
    PUCHAR Backing;                 /* the test's: what a mapping gives */
} MDL, *PMDL;
#define MmGetMdlVirtualAddress(m) ((m)->Va)
#define MmGetMdlByteCount(m) ((m)->ByteCount)
PVOID MmMapLockedPages(PMDL m, int mode);

struct _SCSI_REQUEST_BLOCK;

typedef struct {
    UCHAR MajorFunction, MinorFunction;
    union {
        struct { struct _SCSI_REQUEST_BLOCK *Srb; } Scsi;
        struct { ULONG OutputBufferLength, InputBufferLength, IoControlCode; } DeviceIoControl;
        struct { DEVICE_RELATION_TYPE Type; } QueryDeviceRelations;
        struct { BUS_QUERY_ID_TYPE IdType; } QueryId;
        struct { DEVICE_TEXT_TYPE DeviceTextType; } QueryDeviceText;
        struct { PDEVICE_CAPABILITIES Capabilities; } DeviceCapabilities;
        struct { POWER_STATE_TYPE Type; POWER_STATE State; } Power;
        struct { PVOID Argument1, Argument2, Argument3, Argument4; } Others;
    } Parameters;
    UCHAR Control;                  /* the test's: 1 marked pending in this location */
    PIO_COMPLETION_ROUTINE Routine;
    PVOID Context;
} IO_STACK_LOCATION, *PIO_STACK_LOCATION;

#define UASWDM_STACK 4
#define IRP_PAGING_IO 0x00000002UL
typedef VOID (*PDRIVER_CANCEL)(PDEVICE_OBJECT, struct _IRP *);
typedef struct _IRP {
    struct { NTSTATUS Status; ULONG_PTR Information; } IoStatus;
    PMDL MdlAddress;
    struct { PVOID SystemBuffer; } AssociatedIrp;
    int Cur;                        /* the current location; Cur - 1 the next */
    int Completed;                  /* the test's: IoCompleteRequest calls */
    int Pending;                    /* the test's: IoMarkIrpPending */
    BOOLEAN Cancel;
    KIRQL CancelIrql;
    PDRIVER_CANCEL CancelRoutine;
    ULONG Flags;
    BOOLEAN PendingReturned;        /* set by the test where a driver below returned pending */
    KPROCESSOR_MODE RequestorMode;
    struct { struct { PVOID Thread; PVOID DriverContext[4]; } Overlay; } Tail;
    IO_STACK_LOCATION Stack[UASWDM_STACK];
} IRP, *PIRP;

#define IoGetCurrentIrpStackLocation(i) (&(i)->Stack[(i)->Cur])
#define IoSkipCurrentIrpStackLocation(i) ((i)->Cur++)
#define IoCopyCurrentIrpStackLocationToNext(i) ((i)->Stack[(i)->Cur - 1] = (i)->Stack[(i)->Cur], \
    (i)->Stack[(i)->Cur - 1].Routine = NULL, (i)->Stack[(i)->Cur - 1].Context = NULL, \
    (i)->Stack[(i)->Cur - 1].Control = 0)
#define IoSetCompletionRoutine(i, r, c, a, b, d) ((i)->Stack[(i)->Cur - 1].Routine = (r), \
    (i)->Stack[(i)->Cur - 1].Context = (c))
#define IoMarkIrpPending(i) ((i)->Pending = 1, (i)->Stack[(i)->Cur].Control |= 1)
#define IoGetNextIrpStackLocation(i) (&(i)->Stack[(i)->Cur - 1])
#define IoSizeOfIrp(n) ((USHORT)(sizeof(IRP) + 0 * (n)))
void IoInitializeIrp(PIRP irp, USHORT size, CCHAR stack);
BOOLEAN IoCancelIrp(PIRP irp);
PDRIVER_CANCEL IoSetCancelRoutine(PIRP irp, PDRIVER_CANCEL routine);
VOID IoAcquireCancelSpinLock(KIRQL *irql);
VOID IoReleaseCancelSpinLock(KIRQL irql);
ULONGLONG KeQueryInterruptTime(void);
#define IoCallDriver(d, i) IofCallDriver((d), (i))
#define IoCompleteRequest(i, n) IofCompleteRequest((i), (n))
#define ObReferenceObject(o) ObfReferenceObject(o)
#define ObDereferenceObject(o) ObfDereferenceObject(o)

#define THREAD_ALL_ACCESS 0x1F03FFUL

void KeInitializeSpinLock(KSPIN_LOCK *l);
void KeAcquireSpinLock(KSPIN_LOCK *l, KIRQL *irql);
void KeReleaseSpinLock(KSPIN_LOCK *l, KIRQL irql);
void KeInitializeEvent(PKEVENT e, int type, BOOLEAN state);
LONG KeSetEvent(PKEVENT e, LONG inc, BOOLEAN wait);
void KeClearEvent(PKEVENT e);
NTSTATUS KeWaitForSingleObject(PVOID o, int reason, int mode, BOOLEAN alertable, PVOID timeout);
LONG InterlockedCompareExchange(LONG *p, LONG exchange, LONG comperand);
typedef LONG *PLONG;
LONG InterlockedIncrement(LONG *p);
LONG InterlockedDecrement(LONG *p);
PVOID ExAllocatePoolWithTag(int type, ULONG n, ULONG tag);
void ExFreePool(PVOID p);
NTSTATUS IoCreateDevice(PDRIVER_OBJECT driver, ULONG extension, PUNICODE_STRING name, ULONG type,
                        ULONG characteristics, BOOLEAN exclusive, PDEVICE_OBJECT *out);
PDEVICE_OBJECT IoAttachDeviceToDeviceStack(PDEVICE_OBJECT source, PDEVICE_OBJECT target);
void IoDetachDevice(PDEVICE_OBJECT target);
void IoDeleteDevice(PDEVICE_OBJECT d);
void IoInvalidateDeviceRelations(PDEVICE_OBJECT d, DEVICE_RELATION_TYPE type);
NTSTATUS IofCallDriver(PDEVICE_OBJECT d, PIRP irp);
void IofCompleteRequest(PIRP irp, int boost);
void PoStartNextPowerIrp(PIRP irp);
NTSTATUS PoCallDriver(PDEVICE_OBJECT d, PIRP irp);
void ObfReferenceObject(PVOID o);
void ObfDereferenceObject(PVOID o);
NTSTATUS ObReferenceObjectByHandle(HANDLE h, ULONG access, PVOID type, int mode, PVOID *obj, PVOID info);
NTSTATUS PsCreateSystemThread(HANDLE *h, ULONG access, PVOID attr, HANDLE process, PVOID client,
                              PKSTART_ROUTINE routine, PVOID ctx);
NTSTATUS PsTerminateSystemThread(NTSTATUS s);
NTSTATUS ZwWaitForSingleObject(HANDLE h, BOOLEAN alertable, PLARGE_INTEGER timeout);
NTSTATUS ZwClose(HANDLE h);
BOOLEAN IoIsWdmVersionAvailable(UCHAR major, UCHAR minor);
NTSTATUS KeDelayExecutionThread(int mode, BOOLEAN alertable, PLARGE_INTEGER interval);

/* A program's buffer (record 0046, section 6.2): an MDL of the test's
   describes it, its Backing the address itself; the probe raises when
   UasWdmTry, which opens each guarded block, answers 0. */
#define EXCEPTION_EXECUTE_HANDLER 1
int UasWdmTry(void);
#define __try if (UasWdmTry())
#define __except(x) else
KIRQL KeGetCurrentIrql(void);
PVOID KeGetCurrentThread(void);
PMDL IoAllocateMdl(PVOID va, ULONG length, BOOLEAN secondary, BOOLEAN charge, PIRP irp);
void MmProbeAndLockPages(PMDL m, KPROCESSOR_MODE mode, LOCK_OPERATION op);
void MmUnlockPages(PMDL m);
void IoFreeMdl(PMDL m);
BOOLEAN IoIs32bitProcess(PIRP irp);

/* The registry, as a device's own key gives it (record 0046, section 4). */
#define PLUGPLAY_REGKEY_DEVICE 1UL
#define PLUGPLAY_REGKEY_DRIVER 2UL
#define KEY_READ 0x00020019UL
#define REG_NONE 0UL
#define REG_BINARY 3UL
#define REG_DWORD 4UL
typedef enum { KeyValueBasicInformation, KeyValueFullInformation, KeyValuePartialInformation } KEY_VALUE_INFORMATION_CLASS;
typedef struct { ULONG TitleIndex; ULONG Type; ULONG DataLength; UCHAR Data[1]; } KEY_VALUE_PARTIAL_INFORMATION,
    *PKEY_VALUE_PARTIAL_INFORMATION;
NTSTATUS IoOpenDeviceRegistryKey(PDEVICE_OBJECT d, ULONG which, ULONG access, HANDLE *key);
NTSTATUS ZwQueryValueKey(HANDLE key, PUNICODE_STRING name, KEY_VALUE_INFORMATION_CLASS cls, PVOID info, ULONG length,
                         PULONG result);


#define KEY_WRITE 0x00020006UL
#define RTL_REGISTRY_SERVICES 1UL
#define RTL_REGISTRY_CONTROL 2UL
#define RTL_REGISTRY_HANDLE 0x40000000UL
#define RTL_QUERY_REGISTRY_REQUIRED 4UL
#define RTL_QUERY_REGISTRY_NOEXPAND 16UL
typedef NTSTATUS (NTAPI *PRTL_QUERY_REGISTRY_ROUTINE)(WCHAR *, ULONG, PVOID, ULONG, PVOID, PVOID);
typedef struct {
    PRTL_QUERY_REGISTRY_ROUTINE QueryRoutine;
    ULONG Flags;
    WCHAR *Name;
    PVOID EntryContext;
    ULONG DefaultType;
    PVOID DefaultData;
    ULONG DefaultLength;
} RTL_QUERY_REGISTRY_TABLE;
void RtlInitUnicodeString(PUNICODE_STRING u, const WCHAR *s);
NTSTATUS ZwSetValueKey(HANDLE key, PUNICODE_STRING name, ULONG index, ULONG type, PVOID data, ULONG len);
NTSTATUS RtlQueryRegistryValues(ULONG relative, const WCHAR *path, RTL_QUERY_REGISTRY_TABLE *table,
                               PVOID context, PVOID environment);
#endif
