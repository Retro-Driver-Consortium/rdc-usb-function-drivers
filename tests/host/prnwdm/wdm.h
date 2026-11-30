/* wdm.h - a small kernel for the host test of the printer Windows 98
 * front end (tests/host/rdcuprwt.c; design record 0040, section 4.2): the
 * types, macros and routines src/class/printer/rdcuprwd.c uses, by their
 * documented meaning, and nothing more. Not the kit's header and no text
 * of it; the layouts are not Windows'. The routines are the test's, on one
 * thread: a wait on an event that is not signalled is a failure of the
 * test, since nothing else could signal it; and in the test's races
 * (tests/host/rdcuprrc.h) on real threads.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef PRNWDM_WDM_H
#define PRNWDM_WDM_H

#include <stddef.h>

#if !defined(_MSC_VER) && !defined(__WATCOMC__)
#define __stdcall
#endif

#define _NTDEF_
#define VOID void
#define IN
#define OUT
#define CONST const
typedef unsigned char UCHAR, BOOLEAN, KIRQL, *PUCHAR;
typedef char CHAR, CCHAR;
typedef unsigned short USHORT;
typedef wchar_t WCHAR;
typedef WCHAR *PWSTR;
typedef const WCHAR *PCWSTR;
typedef short SHORT;
typedef unsigned long ULONG, *PULONG, ACCESS_MASK;
typedef unsigned long ULONG_PTR;
typedef long LONG, NTSTATUS;
typedef void *PVOID, *HANDLE;
#define TRUE 1
#define FALSE 0
#ifndef NULL
#define NULL ((void *)0)
#endif

#define STATUS_SUCCESS                  ((NTSTATUS)0x00000000L)
#define STATUS_PENDING                  ((NTSTATUS)0x00000103L)
#define STATUS_UNSUCCESSFUL             ((NTSTATUS)0xC0000001L)
#define STATUS_NOT_IMPLEMENTED          ((NTSTATUS)0xC0000002L)
#define STATUS_INVALID_PARAMETER        ((NTSTATUS)0xC000000DL)
#define STATUS_NO_SUCH_DEVICE           ((NTSTATUS)0xC000000EL)
#define STATUS_INVALID_DEVICE_REQUEST   ((NTSTATUS)0xC0000010L)
#define STATUS_MORE_PROCESSING_REQUIRED ((NTSTATUS)0xC0000016L)
#define STATUS_OBJECT_NAME_NOT_FOUND    ((NTSTATUS)0xC0000034L)
#define STATUS_NO_MORE_ENTRIES          ((NTSTATUS)0x8000001AL)
#define STATUS_DELETE_PENDING           ((NTSTATUS)0xC0000056L)
#define STATUS_IO_TIMEOUT               ((NTSTATUS)0xC00000B5L)
#define STATUS_INSUFFICIENT_RESOURCES   ((NTSTATUS)0xC000009AL)
#define STATUS_DEVICE_NOT_CONNECTED     ((NTSTATUS)0xC000009DL)
#define STATUS_DEVICE_BUSY              ((NTSTATUS)0x80000011L)
#define STATUS_DEVICE_NOT_READY         ((NTSTATUS)0x80000015L)
#define STATUS_DEVICE_DATA_ERROR        ((NTSTATUS)0x80000017L)
#define STATUS_CANCELLED                ((NTSTATUS)0xC0000120L)
#define STATUS_SHARING_VIOLATION        ((NTSTATUS)0xC0000043L)
#define STATUS_NOT_SUPPORTED            ((NTSTATUS)0xC00000BBL)
#define STATUS_BUFFER_TOO_SMALL         ((NTSTATUS)0xC0000023L)
#define STATUS_BUFFER_OVERFLOW          ((NTSTATUS)0x80000005L)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)

#define IO_NO_INCREMENT 0
#define DISPATCH_LEVEL 2
enum { NonPagedPool, PagedPool };
enum { Executive };
enum { KernelMode };
enum { NotificationEvent, SynchronizationEvent };
enum { DelayedWorkQueue, CriticalWorkQueue };
enum { OBJ_CASE_INSENSITIVE = 0x00000040L };

typedef struct { int Held; int Owner; } KSPIN_LOCK;     /* Owner: the test's thread slot */
typedef struct { int Type; int Signalled; } KEVENT, *PKEVENT;
typedef struct { void (*Routine)(void *); void *Context; } WORK_QUEUE_ITEM;

typedef struct { USHORT Length, MaximumLength; PWSTR Buffer; } UNICODE_STRING, *PUNICODE_STRING;

typedef struct _OBJECT_ATTRIBUTES {
    ULONG Length;
    HANDLE RootDirectory;
    PUNICODE_STRING ObjectName;
    ULONG Attributes;
    PVOID SecurityDescriptor;
    PVOID SecurityQualityOfService;
} OBJECT_ATTRIBUTES;

void RtlInitUnicodeString(PUNICODE_STRING u, PCWSTR s);
#define InitializeObjectAttributes(p, n, a, r, s) \
    ((p)->Length = sizeof(OBJECT_ATTRIBUTES), (p)->RootDirectory = (r), \
     (p)->ObjectName = (n), (p)->Attributes = (a), (p)->SecurityDescriptor = NULL, \
     (p)->SecurityQualityOfService = NULL)

#define REG_SZ 1
#define REG_BINARY 3
#define REG_DWORD 4
#define KEY_READ 0x20019UL
#define KEY_WRITE 0x20006UL
#define PLUGPLAY_REGKEY_DRIVER 2
#define PLUGPLAY_REGKEY_DEVICE 1
enum { KeyValueBasicInformation, KeyValueFullInformation, KeyValuePartialInformation, KeyBasicInformation };

typedef struct { ULONG TitleIndex, Type, DataLength; UCHAR Data[1]; }
    KEY_VALUE_PARTIAL_INFORMATION, *PKEY_VALUE_PARTIAL_INFORMATION;
typedef struct { ULONG NameLength; WCHAR Name[1]; } KEY_BASIC_INFORMATION, *PKEY_BASIC_INFORMATION;

#define FILE_DEVICE_UNKNOWN 0x00000022UL
#define DO_DEVICE_INITIALIZING 0x00000080UL
#define DO_POWER_PAGABLE 0x00002000UL
#define DO_BUFFERED_IO 0x00000004UL
#define FILE_WRITE_DATA 0x00000002UL
#define FILE_ANY_ACCESS 0UL

#define IRP_MJ_CREATE 0x00
#define IRP_MJ_CREATE_NAMED_PIPE 0x01
#define IRP_MJ_CLOSE 0x02
#define IRP_MJ_READ 0x03
#define IRP_MJ_WRITE 0x04
#define IRP_MJ_QUERY_INFORMATION 0x05
#define IRP_MJ_SET_INFORMATION 0x06
#define IRP_MJ_QUERY_EA 0x07
#define IRP_MJ_SET_EA 0x08
#define IRP_MJ_FLUSH_BUFFERS 0x09
#define IRP_MJ_QUERY_VOLUME_INFORMATION 0x0a
#define IRP_MJ_SET_VOLUME_INFORMATION 0x0b
#define IRP_MJ_DIRECTORY_CONTROL 0x0c
#define IRP_MJ_FILE_SYSTEM_CONTROL 0x0d
#define IRP_MJ_DEVICE_CONTROL 0x0e
#define IRP_MJ_INTERNAL_DEVICE_CONTROL 0x0f
#define IRP_MJ_SHUTDOWN 0x10
#define IRP_MJ_LOCK_CONTROL 0x11
#define IRP_MJ_CLEANUP 0x12
#define IRP_MJ_CREATE_MAILSLOT 0x13
#define IRP_MJ_QUERY_SECURITY 0x14
#define IRP_MJ_SET_SECURITY 0x15
#define IRP_MJ_POWER 0x16
#define IRP_MJ_SYSTEM_CONTROL 0x17
#define IRP_MJ_DEVICE_CHANGE 0x18
#define IRP_MJ_QUERY_QUOTA 0x19
#define IRP_MJ_SET_QUOTA 0x1a
#define IRP_MJ_PNP 0x1b
#define IRP_MJ_MAXIMUM_FUNCTION 0x1b

#define IRP_MN_START_DEVICE 0x00
#define IRP_MN_QUERY_REMOVE_DEVICE 0x01
#define IRP_MN_REMOVE_DEVICE 0x02
#define IRP_MN_CANCEL_REMOVE_DEVICE 0x03
#define IRP_MN_STOP_DEVICE 0x04
#define IRP_MN_QUERY_STOP_DEVICE 0x05
#define IRP_MN_CANCEL_STOP_DEVICE 0x06
#define IRP_MN_QUERY_CAPABILITIES 0x09
#define IRP_MN_SURPRISE_REMOVAL 0x17
#define IRP_MN_SET_POWER 0x02
#define IRP_MN_QUERY_POWER 0x03

enum { SystemPowerState, DevicePowerState };
enum { PowerSystemWorking, PowerSystemSleeping1, PowerSystemSleeping2, PowerSystemSleeping3, PowerSystemHibernate, PowerSystemShutdown };
enum { PowerDeviceUnspecified, PowerDeviceD0, PowerDeviceD1, PowerDeviceD2, PowerDeviceD3 };

typedef union _POWER_STATE {
    int SystemState;
    int DeviceState;
} POWER_STATE, *PPOWER_STATE;

struct _IRP;
struct _DEVICE_OBJECT;
struct _DRIVER_OBJECT;
struct _FILE_OBJECT;
typedef NTSTATUS (*PIO_COMPLETION_ROUTINE)(struct _DEVICE_OBJECT *, struct _IRP *, PVOID);
typedef VOID (*PDRIVER_CANCEL)(struct _DEVICE_OBJECT *, struct _IRP *);
typedef NTSTATUS (*PDRIVER_DISPATCH)(struct _DEVICE_OBJECT *, struct _IRP *);
typedef NTSTATUS (*PDRIVER_ADD_DEVICE)(struct _DRIVER_OBJECT *, struct _DEVICE_OBJECT *);
typedef VOID (*PDRIVER_UNLOAD)(struct _DRIVER_OBJECT *);

typedef struct _FILE_OBJECT {
    PVOID FsContext2;
} FILE_OBJECT;

typedef struct _ACCESS_STATE {
    ACCESS_MASK DesiredAccess;
} ACCESS_STATE;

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
        struct {
            ULONG Length;
            ULONG Key;
            LONG ByteOffset_low;
            LONG ByteOffset_high;
        } Read;
        struct {
            ULONG Length;
            ULONG Key;
            LONG ByteOffset_low;
            LONG ByteOffset_high;
        } Write;
        struct {
            ULONG IoControlCode;
            ULONG InputBufferLength;
            ULONG OutputBufferLength;
        } DeviceIoControl;
        struct {
            ACCESS_STATE *SecurityContext;
        } Create;
        struct {
            UCHAR Type;
            UCHAR MinorFunction;
            POWER_STATE State;
        } Power;
        struct {
            PVOID Arg1;
        } Others;
    } Parameters;
    struct _FILE_OBJECT *FileObject;
} IO_STACK_LOCATION, *PIO_STACK_LOCATION;

#define PRNWDM_STACK 6
typedef struct _IRP {
    struct { NTSTATUS Status; ULONG Information; } IoStatus;
    int Cur;                        /* the current location; Cur - 1 the next */
    int Completed;                  /* the test's: IoCompleteRequest calls */
    BOOLEAN PendingReturned;        /* set from each location's mark as completion goes up */
    BOOLEAN Cancel;
    UCHAR CancelIrql;
    UCHAR Reserved;
    PDRIVER_CANCEL CancelRoutine;
    union {
        struct {
            PVOID SystemBuffer;
        } AssociatedIrp2;
    } Tail;
    IO_STACK_LOCATION Stack[PRNWDM_STACK];
} IRP, *PIRP;

#define AssociatedIrp Tail.AssociatedIrp2

#define IoGetCurrentIrpStackLocation(i) (&(i)->Stack[(i)->Cur])
#define IoGetNextIrpStackLocation(i) (&(i)->Stack[(i)->Cur - 1])
#define IoSkipCurrentIrpStackLocation(i) ((i)->Cur++)
#define IoCopyCurrentIrpStackLocationToNext(i) ((i)->Stack[(i)->Cur - 1].MajorFunction = \
    (i)->Stack[(i)->Cur].MajorFunction, (i)->Stack[(i)->Cur - 1].MinorFunction = \
    (i)->Stack[(i)->Cur].MinorFunction, (i)->Stack[(i)->Cur - 1].Control = 0, \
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
void KeClearEvent(PKEVENT e);
NTSTATUS KeWaitForSingleObject(PVOID o, int reason, int mode, BOOLEAN alertable, PVOID timeout);
LONG InterlockedIncrement(LONG *p);
LONG InterlockedDecrement(LONG *p);
PVOID ExAllocatePoolWithTag(int type, ULONG n, ULONG tag);
void ExFreePool(PVOID p);
void ExInitializeWorkItem(WORK_QUEUE_ITEM *w, void (*r)(void *), void *c);
void ExQueueWorkItem(WORK_QUEUE_ITEM *w, int queue);
PDRIVER_CANCEL IoSetCancelRoutine(PIRP irp, PDRIVER_CANCEL r);
void IoAcquireCancelSpinLock(KIRQL *irql);
void IoReleaseCancelSpinLock(KIRQL irql);
NTSTATUS IoCreateDevice(PDRIVER_OBJECT driver, ULONG extension, PUNICODE_STRING name, ULONG type,
                        ULONG characteristics, BOOLEAN exclusive, PDEVICE_OBJECT *out);
PDEVICE_OBJECT IoAttachDeviceToDeviceStack(PDEVICE_OBJECT source, PDEVICE_OBJECT target);
void IoDetachDevice(PDEVICE_OBJECT target);
void IoDeleteDevice(PDEVICE_OBJECT d);
NTSTATUS IoCreateSymbolicLink(PUNICODE_STRING link, PUNICODE_STRING name);
NTSTATUS IoDeleteSymbolicLink(PUNICODE_STRING link);
NTSTATUS IofCallDriver(PDEVICE_OBJECT d, PIRP irp);
void IofCompleteRequest(PIRP irp, int boost);
void PoStartNextPowerIrp(PIRP irp);
NTSTATUS PoCallDriver(PDEVICE_OBJECT d, PIRP irp);
NTSTATUS IoOpenDeviceRegistryKey(PDEVICE_OBJECT d, ULONG which, ULONG access, HANDLE *key);
NTSTATUS ZwOpenKey(HANDLE *h, ACCESS_MASK access, OBJECT_ATTRIBUTES *oa);
NTSTATUS ZwQueryValueKey(HANDLE key, PUNICODE_STRING name, int cls, PVOID info, ULONG length, PULONG got);
NTSTATUS ZwSetValueKey(HANDLE key, PUNICODE_STRING name, ULONG index, ULONG type, PVOID data, ULONG len);
NTSTATUS ZwEnumerateKey(HANDLE key, ULONG index, int cls, PVOID info, ULONG length, PULONG got);
NTSTATUS ZwClose(HANDLE h);

#endif
