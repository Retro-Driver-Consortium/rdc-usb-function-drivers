/* wdm.h - a small kernel for the host test of the webcam's WDM file
 * (tests/host/rdcuvdtw.c; design record 0044, section 16): the types,
 * macros and routines src/class/video/rdcuvdsm.c uses, by their documented
 * meaning, and nothing more. Not the kit's header and no text of it; the
 * layouts are not Windows'. The routines are the test's (rdcuvdtw.c): the
 * system threads it makes run in turn with the test, one at a time
 * (tests/host/rdcuvdtx.c), so that a wait blocks only its own thread.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef VDSMWDM_WDM_H
#define VDSMWDM_WDM_H

#include <stddef.h>

#if defined(_MSC_VER) || defined(__WATCOMC__)
#define VDSM_STDCALL __stdcall
typedef __int64 LONGLONG;
typedef unsigned __int64 ULONGLONG;
#else
#define VDSM_STDCALL
typedef long long LONGLONG;
typedef unsigned long long ULONGLONG;
#endif

#define _NTDEF_
#define VOID void
#define IN
#define OUT
#define OPTIONAL
typedef unsigned char UCHAR, BOOLEAN, KIRQL, *PUCHAR;
typedef char CHAR, CCHAR;
typedef unsigned short USHORT, WCHAR;
typedef const WCHAR *PCWSTR;
typedef WCHAR *PWSTR;
typedef short SHORT;
#if defined(__LP64__)
/* a 64-bit host's quick build: ULONG and LONG kept at 32 bits, as
   rdc-usb-core's rdcutypes.h asserts (with _WIN64 given for its pointer) */
typedef unsigned int ULONG, *PULONG, DWORD, ACCESS_MASK;
typedef int LONG, *PLONG, NTSTATUS;
#else
typedef unsigned long ULONG, *PULONG, DWORD, ACCESS_MASK;
typedef long LONG, *PLONG, NTSTATUS;
#endif
typedef int BOOL;
typedef void *PVOID, *HANDLE;
#define TRUE 1
#define FALSE 0
#ifndef NULL
#define NULL ((void *)0)
#endif

/* not a union here: the routines that take one read QuadPart, and
   RtlExtendedLargeIntegerDivide gives LowPart and HighPart too */
typedef struct {
    ULONG LowPart;
    LONG HighPart;
    LONGLONG QuadPart;
} LARGE_INTEGER, *PLARGE_INTEGER;

typedef struct _GUID {
    ULONG Data1;
    USHORT Data2;
    USHORT Data3;
    UCHAR Data4[8];
} GUID;

typedef struct { LONG left, top, right, bottom; } RECT;
typedef struct { LONG cx, cy; } SIZE;

#define STATUS_SUCCESS                  ((NTSTATUS)0x00000000L)
#define STATUS_TIMEOUT                  ((NTSTATUS)0x00000102L)
#define STATUS_PENDING                  ((NTSTATUS)0x00000103L)
#define STATUS_DEVICE_BUSY              ((NTSTATUS)0x80000011L)
#define STATUS_UNSUCCESSFUL             ((NTSTATUS)0xC0000001L)
#define STATUS_NOT_IMPLEMENTED          ((NTSTATUS)0xC0000002L)
#define STATUS_INVALID_PARAMETER        ((NTSTATUS)0xC000000DL)
#define STATUS_INVALID_HANDLE           ((NTSTATUS)0xC0000008L)
#define STATUS_BUFFER_TOO_SMALL         ((NTSTATUS)0xC0000023L)
#define STATUS_INSUFFICIENT_RESOURCES   ((NTSTATUS)0xC000009AL)
#define STATUS_DEVICE_NOT_READY         ((NTSTATUS)0xC00000A3L)
#define STATUS_NOT_SUPPORTED            ((NTSTATUS)0xC00000BBL)
#define STATUS_CANCELLED                ((NTSTATUS)0xC0000120L)
#define STATUS_INVALID_BUFFER_SIZE      ((NTSTATUS)0xC0000206L)
#define STATUS_NO_MATCH                 ((NTSTATUS)0xC0000272L)
#define STATUS_DEVICE_REMOVED           ((NTSTATUS)0xC00002B6L)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)

#define IO_NO_INCREMENT 0
#define THREAD_ALL_ACCESS 0x001F03FFUL
#define SYNCHRONIZE 0x00100000UL

typedef enum { NonPagedPool } POOL_TYPE;
typedef enum { Executive } KWAIT_REASON;
typedef enum { KernelMode } KPROCESSOR_MODE;
typedef enum { NotificationEvent, SynchronizationEvent } EVENT_TYPE;
typedef enum { CriticalWorkQueue, DelayedWorkQueue } WORK_QUEUE_TYPE;
typedef enum { PowerDeviceUnspecified, PowerDeviceD0, PowerDeviceD1, PowerDeviceD2, PowerDeviceD3 } DEVICE_POWER_STATE;

typedef struct { int Held; } KSPIN_LOCK;
typedef struct {
    int Type;
    int Signalled;
} KEVENT, *PKEVENT;
typedef struct { USHORT Length, MaximumLength; PWSTR Buffer; } UNICODE_STRING, *PUNICODE_STRING;

#define MDL_MAPPED_TO_SYSTEM_VA     0x0001
#define MDL_SOURCE_IS_NONPAGED_POOL 0x0004
typedef struct _MDL {
    struct _MDL *Next;
    SHORT MdlFlags;
    PVOID MappedSystemVa;
    ULONG ByteCount;
    PVOID Pages;                    /* the test's: what MmMapLockedPages maps */
} MDL, *PMDL;
#define MmGetMdlByteCount(m) ((m)->ByteCount)

typedef struct _IRP {
    BOOLEAN Cancel;
    PMDL MdlAddress;
} IRP, *PIRP;

typedef struct _DEVICE_OBJECT { int Tag; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct _DRIVER_OBJECT { int Tag; } DRIVER_OBJECT, *PDRIVER_OBJECT;

typedef VOID (*PKSTART_ROUTINE)(PVOID);
/* the worker, the item's last act and the event it signals are the
   system's calls: their convention is the kits' __stdcall on x86, as the
   image's own item's tail jump needs (rdcuvdsm.c, VsBootItem) */
typedef VOID (VDSM_STDCALL *PWORKER_THREAD_ROUTINE)(PVOID);
typedef struct _WORK_QUEUE_ITEM {
    PWORKER_THREAD_ROUTINE WorkerRoutine;
    PVOID Parameter;
    int Queued;                     /* the test's */
} WORK_QUEUE_ITEM, *PWORK_QUEUE_ITEM;
#define ExInitializeWorkItem(i, r, p) ((i)->WorkerRoutine = (r), (i)->Parameter = (p), (i)->Queued = 0)

void KeInitializeSpinLock(KSPIN_LOCK *l);
void KeAcquireSpinLock(KSPIN_LOCK *l, KIRQL *irql);
void KeReleaseSpinLock(KSPIN_LOCK *l, KIRQL irql);
void KeInitializeEvent(PKEVENT e, EVENT_TYPE type, BOOLEAN state);
LONG VDSM_STDCALL KeSetEvent(PKEVENT e, LONG inc, BOOLEAN wait);
NTSTATUS KeWaitForSingleObject(PVOID o, KWAIT_REASON reason, KPROCESSOR_MODE mode, BOOLEAN alertable,
                               PLARGE_INTEGER timeout);
NTSTATUS KeDelayExecutionThread(KPROCESSOR_MODE mode, BOOLEAN alertable, PLARGE_INTEGER interval);
ULONGLONG KeQueryInterruptTime(void);
LARGE_INTEGER RtlExtendedLargeIntegerDivide(LARGE_INTEGER dividend, ULONG divisor, PULONG remainder);
PVOID ExAllocatePoolWithTag(POOL_TYPE type, ULONG n, ULONG tag);
void ExFreePool(PVOID p);
void ExQueueWorkItem(PWORK_QUEUE_ITEM item, WORK_QUEUE_TYPE type);
NTSTATUS PsCreateSystemThread(HANDLE *h, ACCESS_MASK access, PVOID attributes, HANDLE process,
                              PVOID client, PKSTART_ROUTINE routine, PVOID context);
NTSTATUS VDSM_STDCALL PsTerminateSystemThread(NTSTATUS status);
NTSTATUS ObReferenceObjectByHandle(HANDLE h, ACCESS_MASK access, PVOID type, KPROCESSOR_MODE mode,
                                   PVOID *object, PVOID info);
void ObDereferenceObject(PVOID object);
NTSTATUS ZwClose(HANDLE h);
NTSTATUS ZwWaitForSingleObject(HANDLE h, BOOLEAN alertable, PLARGE_INTEGER timeout);
BOOLEAN IoIsWdmVersionAvailable(UCHAR major, UCHAR minor);
PVOID MmMapLockedPages(PMDL mdl, KPROCESSOR_MODE mode);
LONG InterlockedExchange(PLONG target, LONG value);
LONG InterlockedCompareExchange(PLONG target, LONG exchange, LONG comparand);

#endif
