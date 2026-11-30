/* wdm.h - a small kernel for the host test of this project's HID
 * minidriver (tests/host/rdcuhmwt.c; design record 0036, section 2.4):
 * the types, macros and routines src/basic/hid/rdcuhdmw.c uses, by their
 * documented meaning, and nothing more. Not the kit's header and no text of
 * it; the layouts are not Windows'. The routines are the test's, on one
 * thread: a wait on an event that is not signalled runs the test's hook,
 * standing for another thread, and is a failure of the test if the event
 * is still not signalled after it.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef HMWDM_WDM_H
#define HMWDM_WDM_H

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
typedef short SHORT;
typedef unsigned long ULONG, *PULONG;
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
#define STATUS_INVALID_PARAMETER        ((NTSTATUS)0xC000000DL)
#define STATUS_NO_SUCH_DEVICE           ((NTSTATUS)0xC000000EL)
#define STATUS_MORE_PROCESSING_REQUIRED ((NTSTATUS)0xC0000016L)
#define STATUS_INSUFFICIENT_RESOURCES   ((NTSTATUS)0xC000009AL)
#define STATUS_NOT_SUPPORTED            ((NTSTATUS)0xC00000BBL)
#define STATUS_CANCELLED                ((NTSTATUS)0xC0000120L)
#define STATUS_DEVICE_NOT_CONNECTED     ((NTSTATUS)0xC000009DL)
#define STATUS_BUFFER_TOO_SMALL         ((NTSTATUS)0xC0000023L)
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)

#define IO_NO_INCREMENT 0
enum { NonPagedPool };
enum { Executive };
enum { KernelMode };
enum { NotificationEvent, SynchronizationEvent };

typedef struct { int Held; } KSPIN_LOCK;
typedef struct { int Type; int Signalled; } KEVENT, *PKEVENT;
typedef struct { USHORT Length, MaximumLength; PWSTR Buffer; } UNICODE_STRING, *PUNICODE_STRING;

typedef struct _LIST_ENTRY {
    struct _LIST_ENTRY *Flink;
    struct _LIST_ENTRY *Blink;
} LIST_ENTRY, *PLIST_ENTRY;
#define InitializeListHead(h) ((h)->Flink = (h)->Blink = (h))
#define IsListEmpty(h) ((h)->Flink == (h))
#define RemoveEntryList(e) ((e)->Blink->Flink = (e)->Flink, (e)->Flink->Blink = (e)->Blink)
#define InsertTailList(h, e) ((e)->Flink = (h), (e)->Blink = (h)->Blink, (h)->Blink->Flink = (e), (h)->Blink = (e))
PLIST_ENTRY RemoveHeadList(PLIST_ENTRY h);
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))

#define DO_DEVICE_INITIALIZING 0x00000080UL

#define IRP_MJ_INTERNAL_DEVICE_CONTROL 0x0f
#define IRP_MJ_POWER 0x16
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

struct _IRP;
struct _DEVICE_OBJECT;
struct _DRIVER_OBJECT;
typedef NTSTATUS (*PIO_COMPLETION_ROUTINE)(struct _DEVICE_OBJECT *, struct _IRP *, PVOID);
typedef NTSTATUS (*PDRIVER_DISPATCH)(struct _DEVICE_OBJECT *, struct _IRP *);
typedef NTSTATUS (*PDRIVER_ADD_DEVICE)(struct _DRIVER_OBJECT *, struct _DEVICE_OBJECT *);
typedef VOID (*PDRIVER_UNLOAD)(struct _DRIVER_OBJECT *);
typedef VOID (*PDRIVER_CANCEL)(struct _DEVICE_OBJECT *, struct _IRP *);

typedef struct _DEVICE_OBJECT {
    PVOID DeviceExtension;
    ULONG Flags;
    PDRIVER_DISPATCH Below;         /* the test's: a device of the driver below */
} DEVICE_OBJECT, *PDEVICE_OBJECT;

typedef struct { PDRIVER_ADD_DEVICE AddDevice; } DRIVER_EXTENSION;
typedef struct _DRIVER_OBJECT {
    PDRIVER_DISPATCH MajorFunction[IRP_MJ_MAXIMUM_FUNCTION + 1];
    DRIVER_EXTENSION *DriverExtension;
    PDRIVER_UNLOAD DriverUnload;
} DRIVER_OBJECT, *PDRIVER_OBJECT;

typedef struct {
    UCHAR MajorFunction, MinorFunction;
    PIO_COMPLETION_ROUTINE Routine;
    PVOID Context;
    union {
        struct {
            ULONG OutputBufferLength;
            ULONG InputBufferLength;
            ULONG IoControlCode;
            PVOID Type3InputBuffer;
        } DeviceIoControl;
    } Parameters;
} IO_STACK_LOCATION, *PIO_STACK_LOCATION;

#define HMWDM_STACK 4
typedef struct _IRP {
    struct { NTSTATUS Status; ULONG Information; } IoStatus;
    PVOID UserBuffer;
    BOOLEAN Cancel;
    KIRQL CancelIrql;
    PDRIVER_CANCEL CancelRoutine;
    int Pending;                    /* IoMarkIrpPending */
    int Completed;                  /* the test's: IoCompleteRequest calls */
    struct { struct { LIST_ENTRY ListEntry; } Overlay; } Tail;
    int Cur;                        /* the current location; Cur - 1 the next */
    IO_STACK_LOCATION Stack[HMWDM_STACK];
} IRP, *PIRP;

#define IoGetCurrentIrpStackLocation(i) (&(i)->Stack[(i)->Cur])
#define IoSkipCurrentIrpStackLocation(i) ((i)->Cur++)
#define IoCopyCurrentIrpStackLocationToNext(i) ((i)->Stack[(i)->Cur - 1] = (i)->Stack[(i)->Cur], \
    (i)->Stack[(i)->Cur - 1].Routine = NULL, (i)->Stack[(i)->Cur - 1].Context = NULL)
#define IoSetCompletionRoutine(i, r, c, a, b, d) ((i)->Stack[(i)->Cur - 1].Routine = (r), \
    (i)->Stack[(i)->Cur - 1].Context = (c))
#define IoMarkIrpPending(i) ((i)->Pending = 1)
#define IoCallDriver(d, i) IofCallDriver((d), (i))
#define IoCompleteRequest(i, n) IofCompleteRequest((i), (n))

void KeInitializeSpinLock(KSPIN_LOCK *l);
void KeAcquireSpinLock(KSPIN_LOCK *l, KIRQL *irql);
void KeReleaseSpinLock(KSPIN_LOCK *l, KIRQL irql);
void KeInitializeEvent(PKEVENT e, int type, BOOLEAN state);
LONG KeSetEvent(PKEVENT e, LONG inc, BOOLEAN wait);
NTSTATUS KeWaitForSingleObject(PVOID o, int reason, int mode, BOOLEAN alertable, PVOID timeout);
PVOID ExAllocatePoolWithTag(int type, ULONG n, ULONG tag);
void ExFreePool(PVOID p);
NTSTATUS IofCallDriver(PDEVICE_OBJECT d, PIRP irp);
void IofCompleteRequest(PIRP irp, int boost);
void IoReleaseCancelSpinLock(KIRQL irql);
PDRIVER_CANCEL IoSetCancelRoutine(PIRP irp, PDRIVER_CANCEL routine);
void PoStartNextPowerIrp(PIRP irp);
NTSTATUS PoCallDriver(PDEVICE_OBJECT d, PIRP irp);

#endif
