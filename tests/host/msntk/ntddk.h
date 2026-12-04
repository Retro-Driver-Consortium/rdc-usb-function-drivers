/* ntddk.h - a small kernel for the host test of the storage upper side on
 * Windows NT 3.1 to 4.0 (tests/host/rdcumsnt.c; design record 0029,
 * section 11): the types, macros and routines
 * src/basic/storage/rdcumsnp.c uses, by their documented meaning, and
 * nothing more. Not the kit's header and no text of it; the layouts are
 * not Windows'. The routines are the test's, on one thread: a wait that
 * nothing the test runs can end is a failure of the test.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef MSNTK_NTDDK_H
#define MSNTK_NTDDK_H

#include <stddef.h>

#if !defined(_MSC_VER) && !defined(__WATCOMC__)
#define __stdcall
#endif

#define _NTDEF_
#define VOID void
#define IN
#define OUT
#define NTSYSAPI
#define NTAPI
typedef unsigned char UCHAR, BOOLEAN, KIRQL, *PUCHAR;
typedef char CHAR, CCHAR;
typedef unsigned short USHORT;
typedef wchar_t WCHAR;
typedef WCHAR *PWSTR;
typedef short SHORT, CSHORT;
typedef unsigned long ULONG, *PULONG, ACCESS_MASK;
typedef long LONG, NTSTATUS;
typedef void *PVOID, *HANDLE, **PHANDLE;
#if defined(_WIN64)
typedef unsigned __int64 ULONG_PTR;
typedef __int64 LONGLONG;
#elif defined(_MSC_VER) || defined(__WATCOMC__)
typedef unsigned long ULONG_PTR;
typedef __int64 LONGLONG;
#else
typedef unsigned long ULONG_PTR;
typedef long long LONGLONG;
#endif
typedef union { LONGLONG QuadPart; } LARGE_INTEGER, *PLARGE_INTEGER;
#define TRUE 1
#define FALSE 0
#ifndef NULL
#define NULL ((void *)0)
#endif
#define FIELD_OFFSET(t, f) ((ULONG)offsetof(t, f))

#define STATUS_SUCCESS                  ((NTSTATUS)0x00000000L)
#define STATUS_WAIT_0                   ((NTSTATUS)0x00000000L)
#define STATUS_WAIT_1                   ((NTSTATUS)0x00000001L)
#define STATUS_TIMEOUT                  ((NTSTATUS)0x00000102L)
#define STATUS_PENDING                  ((NTSTATUS)0x00000103L)
#define STATUS_BUFFER_OVERFLOW          ((NTSTATUS)0x80000005L)
#define STATUS_UNSUCCESSFUL             ((NTSTATUS)0xC0000001L)
#define STATUS_NO_SUCH_DEVICE           ((NTSTATUS)0xC000000EL)
#define STATUS_NOT_SUPPORTED            ((NTSTATUS)0xC00000BBL)
#define STATUS_INVALID_PARAMETER        ((NTSTATUS)0xC000000DL)
#define STATUS_INVALID_DEVICE_REQUEST   ((NTSTATUS)0xC0000010L)
#define STATUS_OBJECT_TYPE_MISMATCH     ((NTSTATUS)0xC0000024L)
#define STATUS_OBJECT_NAME_NOT_FOUND    ((NTSTATUS)0xC0000034L)
#define STATUS_OBJECT_PATH_NOT_FOUND    ((NTSTATUS)0xC000003AL)
#define STATUS_OBJECT_NAME_COLLISION    ((NTSTATUS)0xC0000035L)
#define STATUS_IMAGE_ALREADY_LOADED     ((NTSTATUS)0xC000010EL)
#define STATUS_INSUFFICIENT_RESOURCES   ((NTSTATUS)0xC000009AL)
#define STATUS_IO_DEVICE_ERROR          ((NTSTATUS)0xC0000185L)
#define STATUS_DEVICE_BUSY              ((NTSTATUS)0x80000011L)
#define STATUS_BUFFER_TOO_SMALL         ((NTSTATUS)0xC0000023L)
#define STATUS_DEVICE_DOES_NOT_EXIST    ((NTSTATUS)0xC00000C0L)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)

#define IO_NO_INCREMENT 0
#define IO_DISK_INCREMENT 1
#define PASSIVE_LEVEL 0
#define DISPATCH_LEVEL 2
#define PAGE_SIZE 0x1000
enum { NonPagedPool };
enum { Executive };
enum { KernelMode };
enum { NotificationEvent, SynchronizationEvent };
enum { WaitAll, WaitAny };

typedef struct { int Held; } KSPIN_LOCK;
typedef struct { int Type; int Signalled; } KEVENT, *PKEVENT;

typedef struct { USHORT Length, MaximumLength; PWSTR Buffer; } UNICODE_STRING, *PUNICODE_STRING;

typedef struct { PUNICODE_STRING ObjectName; ULONG Attributes; } OBJECT_ATTRIBUTES, *POBJECT_ATTRIBUTES;
#define InitializeObjectAttributes(a, n, f, r, d) ((a)->ObjectName = (n), (a)->Attributes = (f))
#define OBJ_PERMANENT 0x10
#define OBJ_CASE_INSENSITIVE 0x40
#define KEY_QUERY_VALUE 1
#define KEY_SET_VALUE 2
#define DELETE 0x10000
#define REG_OPTION_VOLATILE 1
#define REG_CREATED_NEW_KEY 1
#define REG_OPENED_EXISTING_KEY 2
#define REG_SZ 1
#define REG_EXPAND_SZ 2
#define REG_DWORD 4
enum { KeyValuePartialInformation = 2 };
typedef struct {
    ULONG TitleIndex, Type, DataLength;
    UCHAR Data[1];
} KEY_VALUE_PARTIAL_INFORMATION, *PKEY_VALUE_PARTIAL_INFORMATION;

typedef struct { NTSTATUS Status; ULONG Information; } IO_STATUS_BLOCK, *PIO_STATUS_BLOCK;

#define FILE_READ_ATTRIBUTES    0x00000080UL
#define FILE_DEVICE_CONTROLLER  0x00000004UL
#define FILE_DEVICE_DISK        0x00000007UL
#define FILE_DEVICE_DISK_FILE_SYSTEM 0x00000008UL
#define FILE_WORD_ALIGNMENT     0x00000001UL
#define DO_VERIFY_VOLUME        0x00000002UL
#define DO_DIRECT_IO            0x00000010UL
#define DO_DEVICE_INITIALIZING  0x00000080UL
#define VPB_MOUNTED             0x0001

#define IRP_MJ_CREATE                   0x00
#define IRP_MJ_CLOSE                    0x02
#define IRP_MJ_READ                     0x03
#define IRP_MJ_DEVICE_CONTROL           0x0e
#define IRP_MJ_INTERNAL_DEVICE_CONTROL  0x0f
#define IRP_MJ_SHUTDOWN                 0x10
#define IRP_MJ_CLEANUP                  0x12
#define IRP_MJ_SCSI                     IRP_MJ_INTERNAL_DEVICE_CONTROL

struct _IRP;
struct _DEVICE_OBJECT;
struct _DRIVER_OBJECT;
struct _SCSI_REQUEST_BLOCK;

typedef struct _VPB {
    USHORT Flags;
} VPB, *PVPB;

typedef struct _DEVICE_OBJECT {
    struct _DRIVER_OBJECT *DriverObject;
    struct _DEVICE_OBJECT *NextDevice;
    PVOID DeviceExtension;
    ULONG Flags;
    ULONG DeviceType;
    ULONG AlignmentRequirement;
    PVPB Vpb;
    WCHAR Name[64];                 /* the test's: the name it was made with */
    int References;
    int Deleted;                    /* the test's */
} DEVICE_OBJECT, *PDEVICE_OBJECT;

typedef struct { PDEVICE_OBJECT DeviceObject; UNICODE_STRING FileName; int References; } FILE_OBJECT, *PFILE_OBJECT;

typedef struct _DRIVER_OBJECT {
    PDEVICE_OBJECT DeviceObject;
    UNICODE_STRING DriverName;
} DRIVER_OBJECT, *PDRIVER_OBJECT;

typedef struct _MDL {
    PVOID StartVa;
    ULONG ByteOffset;
    ULONG ByteCount;
    PVOID Mapped;                   /* the test's: what a mapping gives, NULL for a failure */
} MDL, *PMDL;

#define MmGetMdlVirtualAddress(m) ((PVOID)((PUCHAR)(m)->StartVa + (m)->ByteOffset))
#define MmGetMdlByteCount(m) ((m)->ByteCount)
#define MmGetSystemAddressForMdl(m) MmMapLockedPages((m), KernelMode)

typedef struct {
    UCHAR MajorFunction, MinorFunction;
    PDEVICE_OBJECT DeviceObject;
    PFILE_OBJECT FileObject;
    union {
        struct { struct _SCSI_REQUEST_BLOCK *Srb; } Scsi;
        struct { ULONG OutputBufferLength; ULONG InputBufferLength; ULONG IoControlCode; } DeviceIoControl;
    } Parameters;
} IO_STACK_LOCATION, *PIO_STACK_LOCATION;

#define MSNTK_STACK 4
typedef struct _IRP {
    IO_STATUS_BLOCK IoStatus;
    PMDL MdlAddress;
    union { PVOID SystemBuffer; } AssociatedIrp;
    CHAR CurrentLocation;           /* 1 to StackCount; the location in use is Stack[CurrentLocation - 1] */
    CHAR StackCount;
    int Pending;                    /* the test's: IoMarkIrpPending */
    int Completed;                  /* the test's: IoCompleteRequest calls */
    IO_STACK_LOCATION Stack[MSNTK_STACK];
} IRP, *PIRP;

#define IoGetCurrentIrpStackLocation(i) (&(i)->Stack[(i)->CurrentLocation - 1])
#define IoGetNextIrpStackLocation(i) (&(i)->Stack[(i)->CurrentLocation - 2])
#define IoMarkIrpPending(i) ((i)->Pending = 1)
#define IoCompleteRequest(i, n) IofCompleteRequest((i), (n))

typedef VOID (*PKSTART_ROUTINE)(PVOID);

void KeInitializeSpinLock(KSPIN_LOCK *l);
void KeAcquireSpinLock(KSPIN_LOCK *l, KIRQL *irql);
void KeReleaseSpinLock(KSPIN_LOCK *l, KIRQL irql);
void KeInitializeEvent(PKEVENT e, int type, BOOLEAN state);
LONG KeSetEvent(PKEVENT e, LONG inc, BOOLEAN wait);
NTSTATUS KeWaitForSingleObject(PVOID o, int reason, int mode, BOOLEAN alertable, PLARGE_INTEGER timeout);
NTSTATUS KeWaitForMultipleObjects(ULONG count, PVOID objs[], int type, int reason, int mode, BOOLEAN alertable,
                                  PLARGE_INTEGER timeout, PVOID blocks);
KIRQL KeGetCurrentIrql(void);
PVOID ExAllocatePoolWithTag(int type, ULONG n, ULONG tag);
void ExFreePool(PVOID p);
NTSTATUS IoCreateDevice(PDRIVER_OBJECT driver, ULONG extension, PUNICODE_STRING name, ULONG type,
                        ULONG characteristics, BOOLEAN exclusive, PDEVICE_OBJECT *out);
void IoDeleteDevice(PDEVICE_OBJECT d);
NTSTATUS IoCreateSymbolicLink(PUNICODE_STRING link, PUNICODE_STRING target);
NTSTATUS IoDeleteSymbolicLink(PUNICODE_STRING link);
void RtlInitUnicodeString(PUNICODE_STRING s, const WCHAR *text);
void IofCompleteRequest(PIRP irp, int boost);
PVOID MmMapLockedPages(PMDL mdl, int mode);
NTSTATUS PsCreateSystemThread(PHANDLE h, ULONG access, PVOID attributes, HANDLE process, PVOID client,
                              PKSTART_ROUTINE routine, PVOID context);
NTSTATUS ZwClose(HANDLE h);
NTSTATUS ZwCreateKey(PHANDLE Key, ULONG Access, POBJECT_ATTRIBUTES Attrs, ULONG Title,
                     PUNICODE_STRING Class, ULONG Options, PULONG Disposition);
NTSTATUS ZwDeleteKey(HANDLE Key);
NTSTATUS ZwSetValueKey(HANDLE Key, PUNICODE_STRING Name, ULONG Title, ULONG Type, PVOID Data, ULONG Bytes);
NTSTATUS ZwOpenKey(PHANDLE Key, ULONG Access, POBJECT_ATTRIBUTES Attrs);
NTSTATUS ZwQueryValueKey(HANDLE Key, PUNICODE_STRING Name, int Class, PVOID Data, ULONG Size, PULONG Got);
BOOLEAN RtlEqualUnicodeString(PUNICODE_STRING First, PUNICODE_STRING Second, BOOLEAN IgnoreCase);
NTSTATUS PsTerminateSystemThread(NTSTATUS Status);
NTSTATUS IoGetDeviceObjectPointer(PUNICODE_STRING Name, ULONG Access, PFILE_OBJECT *File, PDEVICE_OBJECT *Device);
NTSTATUS ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK Access, PVOID Type,
                                   int Mode, PVOID *Object, PVOID Information);
void ObDereferenceObject(PVOID Object);
PIRP IoBuildDeviceIoControlRequest(ULONG Code, PDEVICE_OBJECT Device, PVOID In, ULONG InLen, PVOID Out,
                                  ULONG OutLen, BOOLEAN Internal, PKEVENT Done, PIO_STATUS_BLOCK Ios);
NTSTATUS IoCallDriver(PDEVICE_OBJECT Device, PIRP Irp);

#endif
