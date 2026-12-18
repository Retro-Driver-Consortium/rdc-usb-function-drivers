/* wdm.h - a small kernel for the host test of the URB adapter's kernel
 * part and the WDM host (tests/host/rdcuclwx.c; design record 0031,
 * section 12): the types, macros and routines rdcuclaw.c and rdcuclwh.c
 * use, by their documented meaning, and nothing more. Not the kit's header
 * and no text of it; the layouts and offsets are not Windows'. The
 * routines are the test's (rdcuclwx.c), on one thread: a wait that would
 * block runs the queued DPCs and the fake bus until it is satisfied or its
 * time passes.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef URBWDM_WDM_H
#define URBWDM_WDM_H

#include <stddef.h>

#if !defined(_MSC_VER) && !defined(__WATCOMC__)
#define __stdcall
typedef long long LONGLONG;
typedef unsigned long long ULONGLONG;
#else
typedef __int64 LONGLONG;
typedef unsigned __int64 ULONGLONG;
#endif

#define _NTDEF_
#define VOID void
#define IN
#define OUT
typedef unsigned char UCHAR, BOOLEAN, KIRQL, *PUCHAR;
typedef char CHAR, CCHAR;
typedef unsigned short USHORT, WCHAR;
typedef const WCHAR *PCWSTR;
typedef short SHORT;
typedef unsigned long ULONG, *PULONG;
typedef long LONG, NTSTATUS;
typedef void *PVOID, *HANDLE;
#if defined(_WIN64)
typedef ULONGLONG ULONG_PTR;
#else
typedef unsigned long ULONG_PTR;
#endif
typedef union { LONGLONG QuadPart; } LARGE_INTEGER;
/* the kit's is a union of the two halves and the whole; here both are
   fields, which the test's routines fill alike */
typedef struct { LONGLONG QuadPart; ULONG LowPart; LONG HighPart; } PHYSICAL_ADDRESS;
#define PAGE_SIZE 4096UL
#define TRUE 1
#define FALSE 0
#ifndef NULL
#define NULL ((void *)0)
#endif

#define STATUS_SUCCESS                  ((NTSTATUS)0x00000000L)
#define STATUS_WAIT_0                   ((NTSTATUS)0x00000000L)
#define STATUS_TIMEOUT                  ((NTSTATUS)0x00000102L)
#define STATUS_PENDING                  ((NTSTATUS)0x00000103L)
#define STATUS_DEVICE_BUSY              ((NTSTATUS)0x80000011L)
#define STATUS_UNSUCCESSFUL             ((NTSTATUS)0xC0000001L)
#define STATUS_INVALID_PARAMETER        ((NTSTATUS)0xC000000DL)
#define STATUS_NO_SUCH_DEVICE           ((NTSTATUS)0xC000000EL)
#define STATUS_INVALID_DEVICE_REQUEST   ((NTSTATUS)0xC0000010L)
#define STATUS_MORE_PROCESSING_REQUIRED ((NTSTATUS)0xC0000016L)
#define STATUS_DELETE_PENDING           ((NTSTATUS)0xC0000056L)
#define STATUS_INSUFFICIENT_RESOURCES   ((NTSTATUS)0xC000009AL)
#define STATUS_DEVICE_NOT_CONNECTED     ((NTSTATUS)0xC000009DL)
#define STATUS_DEVICE_NOT_READY         ((NTSTATUS)0xC00000A3L)
#define STATUS_IO_TIMEOUT               ((NTSTATUS)0xC00000B5L)
#define STATUS_NOT_SUPPORTED            ((NTSTATUS)0xC00000BBL)
#define STATUS_CANCELLED                ((NTSTATUS)0xC0000120L)
#define STATUS_DEVICE_REMOVED           ((NTSTATUS)0xC00002B6L)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)

#define FIELD_OFFSET(t, f) ((LONG)offsetof(t, f))
#define Int32x32To64(a, b) ((LONGLONG)(LONG)(a) * (LONGLONG)(LONG)(b))
#define UInt32x32To64(a, b) ((ULONGLONG)(ULONG)(a) * (ULONGLONG)(ULONG)(b))
#define IO_NO_INCREMENT 0
#define THREAD_ALL_ACCESS 0x1F03FFUL

enum { NonPagedPool };
enum { Executive };
enum { KernelMode };
enum { NotificationEvent, SynchronizationEvent };
enum { NotificationTimer, SynchronizationTimer };
enum { WaitAll, WaitAny };

typedef struct { int Held; } KSPIN_LOCK;
/* Kind 1 an event, 2 a timer: the waits read both alike */
typedef struct { int Kind; int Type; int Signalled; } KEVENT, *PKEVENT;
typedef struct { int Kind; int Type; int Signalled; int Set; ULONGLONG Due; } KTIMER, *PKTIMER;
struct _KDPC;
typedef VOID (*PKDEFERRED_ROUTINE)(struct _KDPC *, PVOID, PVOID, PVOID);
typedef struct _KDPC {
    PKDEFERRED_ROUTINE Routine;
    PVOID Context;
    int Queued;
    struct _KDPC *Next;
} KDPC, *PKDPC;
typedef VOID (*PKSTART_ROUTINE)(PVOID);

typedef struct { unsigned long Data1; unsigned short Data2, Data3; unsigned char Data4[8]; } GUID, *LPGUID;
typedef VOID (*PINTERFACE_REFERENCE)(PVOID);
typedef VOID (*PINTERFACE_DEREFERENCE)(PVOID);
typedef struct { USHORT Size, Version; PVOID Context;
    PINTERFACE_REFERENCE InterfaceReference; PINTERFACE_DEREFERENCE InterfaceDereference; } INTERFACE, *PINTERFACE;

struct _IRP;
struct _DEVICE_OBJECT;
typedef NTSTATUS (*PIO_COMPLETION_ROUTINE)(struct _DEVICE_OBJECT *, struct _IRP *, PVOID);
typedef NTSTATUS (*URBWDM_DISPATCH)(struct _DEVICE_OBJECT *, struct _IRP *);
typedef struct _DEVICE_OBJECT {
    CCHAR StackSize;
    URBWDM_DISPATCH Dispatch;       /* the test's: the driver below */
    PVOID Context;
} DEVICE_OBJECT, *PDEVICE_OBJECT;

/* the driver object: the test's, which the image's hold is made on */
typedef struct _DRIVER_OBJECT { int Test; } DRIVER_OBJECT, *PDRIVER_OBJECT;
typedef struct { USHORT Length, MaximumLength; WCHAR *Buffer; } UNICODE_STRING, *PUNICODE_STRING;
#ifdef RDCU_IOT_PERF_TEST
typedef ULONG ACCESS_MASK;
typedef struct { HANDLE RootDirectory; PUNICODE_STRING ObjectName; } OBJECT_ATTRIBUTES;
typedef struct {
    ULONG TitleIndex, Type, DataLength;
    UCHAR Data[1];
} KEY_VALUE_PARTIAL_INFORMATION, *PKEY_VALUE_PARTIAL_INFORMATION;
#define KEY_QUERY_VALUE 1
#define KEY_SET_VALUE 2
#define KEY_CREATE_SUB_KEY 4
#define OBJ_CASE_INSENSITIVE 0x40
#define OBJ_KERNEL_HANDLE 0x200
#define KeyValuePartialInformation 2
#define REG_OPTION_NON_VOLATILE 0
#define REG_SZ 1
#define REG_BINARY 3
#define REG_DWORD 4
#define InitializeObjectAttributes(a, n, f, r, s) \
    ((void)(f), (void)(s), (a)->ObjectName = (n), (a)->RootDirectory = (r))
void RtlInitUnicodeString(PUNICODE_STRING n, PCWSTR s);
NTSTATUS ZwOpenKey(HANDLE *key, ACCESS_MASK access, OBJECT_ATTRIBUTES *a);
NTSTATUS ZwQueryValueKey(HANDLE key, PUNICODE_STRING name, int kind, PVOID data,
                        ULONG room, ULONG *bytes);
NTSTATUS ZwCreateKey(HANDLE *key, ACCESS_MASK access, OBJECT_ATTRIBUTES *a,
                     ULONG title, PUNICODE_STRING cls, ULONG options, ULONG *disposition);
NTSTATUS ZwSetValueKey(HANDLE key, PUNICODE_STRING name, ULONG title, ULONG type,
                       PVOID data, ULONG size);
#endif
#define PASSIVE_LEVEL 0
#define DISPATCH_LEVEL 2
KIRQL KeGetCurrentIrql(void);
PVOID KeGetCurrentThread(void);
ULONG RdcuTestVmmVersion(void);

#define FILE_DEVICE_UNKNOWN 0x00000022UL
#define STATUS_OBJECT_NAME_COLLISION ((NTSTATUS)0xC0000035L)

#define IRP_MJ_INTERNAL_DEVICE_CONTROL 15
#define IRP_MJ_PNP 27
#define IRP_MN_QUERY_INTERFACE 8

typedef struct {
    UCHAR MajorFunction, MinorFunction;
    union {
        struct { ULONG OutputBufferLength, InputBufferLength, IoControlCode; } DeviceIoControl;
        struct { PVOID Argument1; } Others;
        struct { const GUID *InterfaceType; USHORT Size, Version; PINTERFACE Interface;
                 PVOID InterfaceSpecificData; } QueryInterface;
    } Parameters;
    PIO_COMPLETION_ROUTINE Routine;
    PVOID Context;
} IO_STACK_LOCATION, *PIO_STACK_LOCATION;

#define URBWDM_STACK 6
typedef struct _IRP {
    struct { NTSTATUS Status; ULONG_PTR Information; } IoStatus;
    struct { PVOID SystemBuffer; } AssociatedIrp;
    BOOLEAN Cancel;
    int Cur;                        /* the current location; Cur - 1 the next */
    int Size;
    int Magic;                      /* the test's: set by IoInitializeIrp */
    IO_STACK_LOCATION Stack[URBWDM_STACK];
} IRP, *PIRP;
#define IoSizeOfIrp(n) ((USHORT)sizeof(IRP))
#define IoGetNextIrpStackLocation(i) (&(i)->Stack[(i)->Cur - 1])
#define IoSetCompletionRoutine(i, r, c, a, b, d) ((i)->Stack[(i)->Cur - 1].Routine = (r), \
    (i)->Stack[(i)->Cur - 1].Context = (c))
#define IoCallDriver(d, i) IofCallDriver((d), (i))

void KeInitializeSpinLock(KSPIN_LOCK *l);
void KeAcquireSpinLock(KSPIN_LOCK *l, KIRQL *irql);
void KeReleaseSpinLock(KSPIN_LOCK *l, KIRQL irql);
void KeInitializeEvent(PKEVENT e, int type, BOOLEAN state);
LONG KeSetEvent(PKEVENT e, LONG inc, BOOLEAN wait);
void KeClearEvent(PKEVENT e);
NTSTATUS KeWaitForSingleObject(PVOID o, int reason, int mode, BOOLEAN alertable, LARGE_INTEGER *timeout);
NTSTATUS KeWaitForMultipleObjects(ULONG n, PVOID *o, int type, int reason, int mode, BOOLEAN alertable,
                                  LARGE_INTEGER *timeout, PVOID blocks);
void KeInitializeDpc(PKDPC d, PKDEFERRED_ROUTINE r, PVOID ctx);
BOOLEAN KeInsertQueueDpc(PKDPC d, PVOID a1, PVOID a2);
void KeInitializeTimerEx(PKTIMER t, int type);
BOOLEAN KeSetTimer(PKTIMER t, LARGE_INTEGER due, PKDPC dpc);
BOOLEAN KeCancelTimer(PKTIMER t);
#if defined(RDCU_IOTR_HOST_TEST) || defined(RDCU_IOT_PERF_TEST)
BOOLEAN KeRemoveQueueDpc(PKDPC d);
LARGE_INTEGER KeQueryPerformanceCounter(LARGE_INTEGER *hz);
LONG InterlockedExchange(LONG *value, LONG next);
void RdcuTestLogE9(const char *text, ULONG length);
#endif
#ifdef RDCU_CLOCK_TICKS
LONG InterlockedCompareExchange(LONG *value, LONG exchange, LONG comparand);
#endif
LONG InterlockedIncrement(LONG *value);
LONG InterlockedDecrement(LONG *value);
ULONGLONG KeQueryInterruptTime(void);
#ifdef RDCU_CLOCK_TICKS
#if defined(_M_IX86)
typedef struct {
    ULONG LowPart;
    LONG High1Time;
    LONG High2Time;
} KSYSTEM_TIME;
/* Model the import slot for the data symbol. */
extern volatile ULONG *KeTickCount;
#else
void KeQueryTickCount(LARGE_INTEGER *Ticks);
#endif
ULONG KeQueryTimeIncrement(void);
#endif
void KeStallExecutionProcessor(ULONG us);
PVOID ExAllocatePoolWithTag(int type, ULONG n, ULONG tag);
void ExFreePool(PVOID p);
void IoInitializeIrp(PIRP irp, USHORT size, CCHAR stack);
NTSTATUS IofCallDriver(PDEVICE_OBJECT d, PIRP irp);
BOOLEAN IoCancelIrp(PIRP irp);
NTSTATUS IoCreateDevice(PDRIVER_OBJECT driver, ULONG extension, PUNICODE_STRING name, ULONG type,
                        ULONG characteristics, BOOLEAN exclusive, PDEVICE_OBJECT *device);
void IoDeleteDevice(PDEVICE_OBJECT device);

/* The URB adapter's test hook, built only over this kernel: the image's
   holding device deleted, so that one run reads its making more than once
   (src/adapt/rdcuclaw.c, RdcuClAwTestUnhold). */
#define RDCUCL_AW_TEST_HOOKS 1
int RdcuAwTestInterruptsEnabled(void);
void RdcuClAwTestUnhold(void);
NTSTATUS PsCreateSystemThread(HANDLE *h, ULONG access, PVOID attr, HANDLE process, PVOID client,
                              PKSTART_ROUTINE routine, PVOID ctx);
NTSTATUS PsTerminateSystemThread(NTSTATUS s);
NTSTATUS ZwClose(HANDLE h);
ULONG DbgPrint(const char *format, ...);
PVOID MmAllocateContiguousMemory(ULONG n, PHYSICAL_ADDRESS highest);
void MmFreeContiguousMemory(PVOID p);
PHYSICAL_ADDRESS MmGetPhysicalAddress(PVOID p);
NTSTATUS ObReferenceObjectByHandle(HANDLE h, ULONG access, PVOID type, int mode, PVOID *obj, PVOID info);
void ObDereferenceObject(PVOID obj);
NTSTATUS ZwWaitForSingleObject(HANDLE h, BOOLEAN alertable, LARGE_INTEGER *timeout);
BOOLEAN IoIsWdmVersionAvailable(UCHAR major, UCHAR minor);
NTSTATUS KeDelayExecutionThread(int mode, BOOLEAN alertable, LARGE_INTEGER *interval);

#endif
