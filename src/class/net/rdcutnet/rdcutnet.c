/*
 * rdcutnet.c - the CDC-ECM miniport, rdcutnet.sys (design record
 * 0039, section 7; roadmap questions 721 to 726): an NDIS 5.0 serialized
 * Ethernet miniport with the WDM lower edge, written to read in QEMU the
 * path a USB miniport of the network pack takes: on Windows 2000's own
 * NDIS and USB stack as the control, and on rdc-winwdm's NDIS 5 miniport
 * host over this project's USB stack on Windows NT 3.1 to 4.0 and
 * Windows 95. A class member since design record 0096 (it was a test
 * member): carried for Windows NT 3.1 to 4.0 by rdc-usb-windows's
 * rdcutnew.inf, which binds QEMU's usb-net alone (the CDC-ECM class id
 * waits for a reading of a real ECM adapter), once its pin holds record
 * 0096.
 *
 * What it does (record 0039, section 7.2): finds the CDC-ECM function across
 * the device's configurations and selects it; reads the MAC address from
 * its string; keeps four bulk IN transfers in flight; sends one frame at a
 * time, with a zero-length packet after a frame of a whole number of
 * packets; keeps the interrupt IN armed for the link; answers the general
 * and Ethernet requests with the filters kept here. Failed IN transfers
 * share a retry timer with a bounded backoff. The main timer aborts
 * and resets failed pipes before resubmitting. Full resets use the same
 * control transfer and complete host requests asynchronously. The watchdog
 * cancels stuck control and send IRPs and bounds the wait for NDIS; it
 * runs in its own timer, which the NDIS host keeps running at withdrawal.
 * Halt retires the timers and leaves an orphan to its last IRP if the bus
 * misses the deadline. Checked builds and the -Diag reading image log reset
 * attempts, step failures, watchdog actions, completion status and
 * exhaustion; the shipped image logs nothing.
 *
 * The transfers complete in the bus driver's context; their completion
 * routines only queue the finished context and set a miniport timer, and
 * the timer's function, which NDIS serializes with the miniport's other
 * handlers, gives the frames, the sends and the link to NDIS and sends the
 * transfers again. The structures, request codes and calls are the Windows
 * 2000 DDK's (ndis.h, usbdi.h, usbioctl.h).
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <ndis.h>
#include <usbdi.h>
#include <usbioctl.h>

#include "rdcutnep.h"
#include "../../../include/rdcuver.h"

#define TN_RX_COUNT     4
#define TN_RX_BYTES     1600
#define TN_MCAST_MAX    32
#define TN_LOOKAHEAD    (RDCUTN_FRAME_MAX - RDCUTN_FRAME_HEADER)
#define TN_WAIT_MS      5000
#define TN_CANCEL_WAIT_MS 5000
#define TN_RESET_TICK_MS 250
#define TN_WATCH_TICK_MS 500
#define TN_RESET_LIMIT_MS 30000

#if (defined(DBG) && DBG) || defined(TN_DIAG)
#define TN_LOG(args) DbgPrint args
#else
#define TN_LOG(args)
#endif

/* Where a context stands */
#define TN_IDLE         0   /* not sent */
#define TN_BUSY         1   /* with the bus driver */
#define TN_DONE         2   /* completed, queued for the timer */
#define TN_WAIT         3   /* waiting for the retry timer or pipe fix */
#define TN_DEAD         4   /* retry rounds exhausted */

enum { TN_PIPE_IN, TN_PIPE_NOTIFY, TN_PIPE_OUT, TN_PIPE_COUNT };

struct TnAdapter;

typedef struct TnXfer {
    struct TnAdapter *A;
    struct TnXfer *NextDone;
    PIRP Irp;               /* the IRP with the bus driver, under the lock */
    int Held;               /* Irp is held for cancellation, under the lock */
    PIRP Deferred;          /* completed while held: freed by the canceller */
    int Flushed;            /* input completed during a pipe fix's abort */
    int State;
    NTSTATUS Status;
    ULONG Length;           /* bytes moved */
    union {
        struct _URB_HEADER Hdr;
        struct _URB_BULK_OR_INTERRUPT_TRANSFER Bulk;
        struct _URB_PIPE_REQUEST Pipe;
    } Urb;
} TN_XFER;

typedef struct TnRx {
    TN_XFER X;
    UCHAR Data[TN_RX_BYTES];
} TN_RX;

/* Cancelling a firing can leave a kernel DPC that still reads the timer.
   Keep the timers outside the adapter and retain their storage until unload. */
typedef struct TnTimers {
    struct TnTimers *Next;
    NDIS_MINIPORT_TIMER Main, Retry, Watch;
} TN_TIMERS;

typedef struct TnAdapter {
    NDIS_HANDLE Handle;
    PDEVICE_OBJECT Pdo, Fdo, Next;
    NDIS_SPIN_LOCK Lock;
    TN_TIMERS *Timers;
    KEVENT Idle;            /* set when nothing is with the bus driver */
    LONG Outstanding;       /* under Lock */
    int Stopping, Orphan;   /* under Lock */
    int TimerSet;           /* the timer set and its function not yet entered, under Lock */
    int TimerRunning;       /* the timer's function running, under Lock */
    KEVENT TimerIdle;       /* set when the timer is neither set nor running */
    TN_XFER *Done;          /* the queue for the timer, under Lock */
    int RetrySet, RetryRunning;  /* as TimerSet and TimerRunning, under Lock */
    KEVENT RetryIdle;
    int WatchSet, WatchRunning;  /* as TimerSet and TimerRunning, under Lock */
    KEVENT WatchIdle;
    RDCUTN_RETRY Retry[2];   /* per input pipe: [0] bulk IN, [1] interrupt IN, under Lock. One
                                 pipe's success must not hide the other's failures. */
    /* Pipe recovery, reset and watchdog state, under Lock. */
    ULONG FailedPipes, Flush;
    int PipeFix, InputsStopped, StuckHang;
    int Resetting, ResetPending, ResetStepFailed, CtlResetStep;
    ULONG ResetNext, ResetMs, ResetDelay, ResetUnanswered;
    NDIS_STATUS ResetStatus;
    RDCUTN_RESETS Resets;
    ULONG ResetsStarted, ResetsFailed;
    RDCUTN_WATCH CtlWatch, TxWatch;
    ULONG SubmitSeq, CtlSeq, TxSeq;
    int TxCancelled, TxForced;
    TN_XFER Ctl;

    RDCUTN_FUNC F;
    USBD_CONFIGURATION_HANDLE Config;
    USBD_PIPE_HANDLE NotifyPipe, InPipe, OutPipe;

    TN_RX Rx[TN_RX_COUNT];
    TN_RX *Indicating;      /* the frame NDIS is being given, for TransferData */
    TN_XFER Notify;
    UCHAR NotifyData[RDCUTN_NOTIFY_MAX];
    TN_XFER Tx;
    int TxZlp;              /* the zero-length packet is the stage with the bus driver */
    PNDIS_PACKET TxPacket;  /* the packet being sent; NULL when none */
    int TxWanted;           /* NDIS was told to wait */
    UCHAR TxData[RDCUTN_FRAME_MAX];

    UCHAR Mac[6];
    RDCUTN_LINK Link;
    ULONG Filter;
    ULONG Lookahead;
    UCHAR Mcast[TN_MCAST_MAX * 6];
    ULONG McastBytes;
    ULONG XmitOk, RcvOk, XmitError, RcvError, RcvDropped;
} TN_ADAPTER;

static NDIS_HANDLE TnWrapper;
static NDIS_SPIN_LOCK TnSyncLock;
static ULONG TnLate;
static KEVENT TnLateIdle;
static KEVENT TnUnloadPause;  /* never signalled */
static TN_TIMERS *TnRetiredTimers;
static PDRIVER_UNLOAD TnPreviousUnload;
static const NDIS_PHYSICAL_ADDRESS TnHighest = NDIS_PHYSICAL_ADDRESS_CONST(-1, -1);
static const char TnVendor[] = "RDC USB CDC Ethernet (ECM) miniport";

static const NDIS_OID TnOids[] = {
    OID_GEN_SUPPORTED_LIST, OID_GEN_HARDWARE_STATUS, OID_GEN_MEDIA_SUPPORTED, OID_GEN_MEDIA_IN_USE,
    OID_GEN_MAXIMUM_LOOKAHEAD, OID_GEN_MAXIMUM_FRAME_SIZE, OID_GEN_LINK_SPEED, OID_GEN_TRANSMIT_BUFFER_SPACE,
    OID_GEN_RECEIVE_BUFFER_SPACE, OID_GEN_TRANSMIT_BLOCK_SIZE, OID_GEN_RECEIVE_BLOCK_SIZE, OID_GEN_VENDOR_ID,
    OID_GEN_VENDOR_DESCRIPTION, OID_GEN_CURRENT_PACKET_FILTER, OID_GEN_CURRENT_LOOKAHEAD, OID_GEN_DRIVER_VERSION,
    OID_GEN_MAXIMUM_TOTAL_SIZE, OID_GEN_MAC_OPTIONS, OID_GEN_MEDIA_CONNECT_STATUS, OID_GEN_MAXIMUM_SEND_PACKETS,
    OID_GEN_VENDOR_DRIVER_VERSION, OID_GEN_XMIT_OK, OID_GEN_RCV_OK, OID_GEN_XMIT_ERROR, OID_GEN_RCV_ERROR,
    OID_GEN_RCV_NO_BUFFER, OID_802_3_PERMANENT_ADDRESS, OID_802_3_CURRENT_ADDRESS, OID_802_3_MULTICAST_LIST,
    OID_802_3_MAXIMUM_LIST_SIZE, OID_802_3_RCV_ERROR_ALIGNMENT, OID_802_3_XMIT_ONE_COLLISION,
    OID_802_3_XMIT_MORE_COLLISIONS
};

#define TN_FILTERS (NDIS_PACKET_TYPE_DIRECTED | NDIS_PACKET_TYPE_MULTICAST | NDIS_PACKET_TYPE_ALL_MULTICAST | \
                    NDIS_PACKET_TYPE_BROADCAST | NDIS_PACKET_TYPE_PROMISCUOUS)

/* No C runtime in a driver: the two loops it needs. */
static void TnZero(void *P, ULONG N)
{
    UCHAR *p = (UCHAR *)P;
    while (N-- != 0) {
        *p++ = 0;
    }
}

static void TnCopy(void *D, const void *S, ULONG N)
{
    UCHAR *d = (UCHAR *)D;
    const UCHAR *s = (const UCHAR *)S;
    while (N-- != 0) {
        *d++ = *s++;
    }
}

static void *TnAlloc(ULONG Bytes)
{
    PVOID p = NULL;
    if (NdisAllocateMemory(&p, Bytes, 0, TnHighest) != NDIS_STATUS_SUCCESS) {
        return NULL;
    }
    TnZero(p, Bytes);
    return p;
}

/* ------------------------------------------------------------------ */
/* URBs sent and waited for, at PASSIVE_LEVEL (initialize and halt)     */
/* ------------------------------------------------------------------ */

typedef struct TnSyncRequest {
    KEVENT Done;
    PIRP Irp;
    ULONG Size;
    int Completed;
    int Abandoned;
    /* The URB and any buffer it points to follow this context. */
} TN_SYNC_REQUEST;

/* Called with TnSyncLock held. */
static void TnAddLate(void)
{
    if (TnLate++ == 0) {
        KeClearEvent(&TnLateIdle);
    }
}

/* The unload pause gives a late completion's final return time to finish. */
static void TnRemoveLate(void)
{
    NdisAcquireSpinLock(&TnSyncLock);
    if (--TnLate == 0) {
        KeSetEvent(&TnLateIdle, IO_NO_INCREMENT, FALSE);
    }
    NdisReleaseSpinLock(&TnSyncLock);
}

static void TnFreeSync(TN_SYNC_REQUEST *Request)
{
    IoFreeIrp(Request->Irp);
    NdisFreeMemory(Request, Request->Size, 0);
}

static NTSTATUS TnSyncDone(PDEVICE_OBJECT D, PIRP Irp, PVOID Context)
{
    TN_SYNC_REQUEST *request = (TN_SYNC_REQUEST *)Context;
    int abandoned;
    UNREFERENCED_PARAMETER(D);
    UNREFERENCED_PARAMETER(Irp);

    NdisAcquireSpinLock(&TnSyncLock);
    abandoned = request->Abandoned;
    request->Completed = 1;
    if (!abandoned) {
        KeSetEvent(&request->Done, IO_NO_INCREMENT, FALSE);
    }
    NdisReleaseSpinLock(&TnSyncLock);
    if (abandoned) {
        TnFreeSync(request);
        TnRemoveLate();
        return STATUS_MORE_PROCESSING_REQUIRED;
    }
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static NTSTATUS TnSync(TN_ADAPTER *A, PURB Urb)
{
    TN_SYNC_REQUEST *request;
    PIRP irp;
    PURB copy;
    PIO_STACK_LOCATION sp;
    NTSTATUS st;
    LARGE_INTEGER wait;
    ULONG bytes = Urb->UrbHeader.Length, bufferBytes = 0, size;
    PVOID buffer = NULL;
    int descriptor = Urb->UrbHeader.Function == URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE;
    int select = Urb->UrbHeader.Function == URB_FUNCTION_SELECT_CONFIGURATION;

    if (descriptor) {
        buffer = Urb->UrbControlDescriptorRequest.TransferBuffer;
        bufferBytes = Urb->UrbControlDescriptorRequest.TransferBufferLength;
    } else if (select) {
        buffer = Urb->UrbSelectConfiguration.ConfigurationDescriptor;
        if (buffer != NULL) {
            bufferBytes = ((PUSB_CONFIGURATION_DESCRIPTOR)buffer)->wTotalLength;
        }
    }
    size = sizeof(*request) + bytes + bufferBytes;
    request = (TN_SYNC_REQUEST *)TnAlloc(size);
    if (request == NULL) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    irp = IoAllocateIrp(A->Next->StackSize, FALSE);
    if (irp == NULL) {
        NdisFreeMemory(request, size, 0);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    request->Irp = irp;
    request->Size = size;
    copy = (PURB)(request + 1);
    TnCopy(copy, Urb, bytes);
    /* A shallow URB copy would leave these buffers with the caller. */
    if (descriptor) {
        copy->UrbControlDescriptorRequest.TransferBuffer = (PUCHAR)copy + bytes;
    } else if (buffer != NULL) {
        copy->UrbSelectConfiguration.ConfigurationDescriptor =
            (PUSB_CONFIGURATION_DESCRIPTOR)((PUCHAR)copy + bytes);
        TnCopy(copy->UrbSelectConfiguration.ConfigurationDescriptor, buffer, bufferBytes);
    }
    KeInitializeEvent(&request->Done, NotificationEvent, FALSE);
    irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    sp = IoGetNextIrpStackLocation(irp);
    sp->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    sp->Parameters.DeviceIoControl.IoControlCode = IOCTL_INTERNAL_USB_SUBMIT_URB;
    sp->Parameters.Others.Argument1 = copy;
    IoSetCompletionRoutine(irp, TnSyncDone, request, TRUE, TRUE, TRUE);
    (void)IoCallDriver(A->Next, irp);
    wait.QuadPart = -10000 * (LONGLONG)TN_WAIT_MS;
    if (KeWaitForSingleObject(&request->Done, Executive, KernelMode, FALSE, &wait) == STATUS_TIMEOUT) {
        IoCancelIrp(irp);
        wait.QuadPart = -10000 * (LONGLONG)TN_CANCEL_WAIT_MS;
        (void)KeWaitForSingleObject(&request->Done, Executive, KernelMode, FALSE, &wait);
    }

    NdisAcquireSpinLock(&TnSyncLock);
    if (!request->Completed) {
        /* The late completion owns the request and keeps unload waiting. */
        request->Abandoned = 1;
        TnAddLate();
        NdisReleaseSpinLock(&TnSyncLock);
        return STATUS_IO_TIMEOUT;
    }
    NdisReleaseSpinLock(&TnSyncLock);

    st = irp->IoStatus.Status;
    if (NT_SUCCESS(st) && copy->UrbHeader.Status != USBD_STATUS_SUCCESS) {
        st = STATUS_UNSUCCESSFUL;
    }
    if (NT_SUCCESS(st) && descriptor) {
        ULONG got = copy->UrbControlDescriptorRequest.TransferBufferLength;
        if (got > bufferBytes) {
            st = STATUS_UNSUCCESSFUL;
        } else {
            TnCopy(buffer, (PUCHAR)copy + bytes, got);
            copy->UrbControlDescriptorRequest.TransferBuffer = buffer;
        }
    }
    if (NT_SUCCESS(st)) {
        if (select) {
            copy->UrbSelectConfiguration.ConfigurationDescriptor = (PUSB_CONFIGURATION_DESCRIPTOR)buffer;
        }
        TnCopy(Urb, copy, bytes);
    }
    TnFreeSync(request);
    return st;
}

static NTSTATUS TnGetDescriptor(TN_ADAPTER *A, UCHAR Type, UCHAR Index, USHORT Lang, PVOID Buffer, ULONG Length, ULONG *Got)
{
    struct _URB_CONTROL_DESCRIPTOR_REQUEST u;
    NTSTATUS st;
    TnZero(&u, sizeof(u));
    u.Hdr.Length = sizeof(u);
    u.Hdr.Function = URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE;
    u.TransferBuffer = Buffer;
    u.TransferBufferLength = Length;
    u.DescriptorType = Type;
    u.Index = Index;
    u.LanguageId = Lang;
    st = TnSync(A, (PURB)&u);
    *Got = NT_SUCCESS(st) ? u.TransferBufferLength : 0;
    return st;
}

/* The size of one interface's entry with N pipes, as usbdlib.h's
   GET_USBD_INTERFACE_SIZE gives it. */
#define TN_IF_SIZE(N) (sizeof(USBD_INTERFACE_INFORMATION) - sizeof(USBD_PIPE_INFORMATION) + (N) * sizeof(USBD_PIPE_INFORMATION))

static void TnTakePipes(TN_ADAPTER *A, PUSBD_INTERFACE_INFORMATION I)
{
    ULONG i;
    for (i = 0; i < I->NumberOfPipes; i++) {
        UCHAR ep = I->Pipes[i].EndpointAddress;
        if (ep == A->F.NotifyEp) {
            A->NotifyPipe = I->Pipes[i].PipeHandle;
        } else if (ep == A->F.BulkIn) {
            A->InPipe = I->Pipes[i].PipeHandle;
        } else if (ep == A->F.BulkOut) {
            A->OutPipe = I->Pipes[i].PipeHandle;
        }
    }
}

static void TnPipeSizes(PUSBD_INTERFACE_INFORMATION I, ULONG Pipes)
{
    ULONG i;
    for (i = 0; i < Pipes; i++) {
        I->Pipes[i].MaximumTransferSize = USBD_DEFAULT_MAXIMUM_TRANSFER_SIZE;
    }
}

/* Selects the configuration with the communications interface and the data
   interface's alternate 0, then the data interface's alternate with the
   bulk endpoints (record 0039, section 7.2, item 2). */
static NTSTATUS TnSelect(TN_ADAPTER *A, PUSB_CONFIGURATION_DESCRIPTOR Cd)
{
    ULONG s1 = TN_IF_SIZE(A->F.CommEndpoints), s2 = TN_IF_SIZE(A->F.DataIdleEndpoints);
    ULONG size = sizeof(struct _URB_SELECT_CONFIGURATION) - sizeof(USBD_INTERFACE_INFORMATION) + s1 + s2;
    struct _URB_SELECT_CONFIGURATION *u;
    struct _URB_SELECT_INTERFACE *si;
    PUSBD_INTERFACE_INFORMATION i1, i2;
    NTSTATUS st;

    u = (struct _URB_SELECT_CONFIGURATION *)TnAlloc(size);
    if (u == NULL) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    u->Hdr.Length = (USHORT)size;
    u->Hdr.Function = URB_FUNCTION_SELECT_CONFIGURATION;
    u->ConfigurationDescriptor = Cd;
    i1 = &u->Interface;
    i1->Length = (USHORT)s1;
    i1->InterfaceNumber = A->F.CommIf;
    i1->AlternateSetting = 0;
    TnPipeSizes(i1, A->F.CommEndpoints);
    i2 = (PUSBD_INTERFACE_INFORMATION)((PUCHAR)i1 + s1);
    i2->Length = (USHORT)s2;
    i2->InterfaceNumber = A->F.DataIf;
    i2->AlternateSetting = 0;
    TnPipeSizes(i2, A->F.DataIdleEndpoints);
    st = TnSync(A, (PURB)u);
    if (NT_SUCCESS(st)) {
        A->Config = u->ConfigurationHandle;
        TnTakePipes(A, i1);
        TnTakePipes(A, i2);
    }
    NdisFreeMemory(u, size, 0);
    if (!NT_SUCCESS(st) || A->F.DataAlt == 0) {
        return st;
    }

    s2 = TN_IF_SIZE(A->F.DataEndpoints);
    size = sizeof(struct _URB_SELECT_INTERFACE) - sizeof(USBD_INTERFACE_INFORMATION) + s2;
    si = (struct _URB_SELECT_INTERFACE *)TnAlloc(size);
    if (si == NULL) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    si->Hdr.Length = (USHORT)size;
    si->Hdr.Function = URB_FUNCTION_SELECT_INTERFACE;
    si->ConfigurationHandle = A->Config;
    si->Interface.Length = (USHORT)s2;
    si->Interface.InterfaceNumber = A->F.DataIf;
    si->Interface.AlternateSetting = A->F.DataAlt;
    TnPipeSizes(&si->Interface, A->F.DataEndpoints);
    st = TnSync(A, (PURB)si);
    if (NT_SUCCESS(st)) {
        TnTakePipes(A, &si->Interface);
    }
    NdisFreeMemory(si, size, 0);
    return st;
}

static void TnDeselect(TN_ADAPTER *A)
{
    struct _URB_SELECT_CONFIGURATION u;
    TnZero(&u, sizeof(u));
    u.Hdr.Length = sizeof(u);
    u.Hdr.Function = URB_FUNCTION_SELECT_CONFIGURATION;
    u.ConfigurationDescriptor = NULL;
    (void)TnSync(A, (PURB)&u);
}

/* Reads every configuration until one holds a CDC-ECM function, selects
   it and reads its MAC address. */
static NDIS_STATUS TnFindAndSelect(TN_ADAPTER *A)
{
    USB_DEVICE_DESCRIPTOR dd;
    UCHAR head[9];
    UCHAR str[64];
    ULONG got, i, total;
    PUCHAR cd;
    NTSTATUS st;

    st = TnGetDescriptor(A, USB_DEVICE_DESCRIPTOR_TYPE, 0, 0, &dd, sizeof(dd), &got);
    if (!NT_SUCCESS(st) || got < sizeof(dd)) {
        return NDIS_STATUS_ADAPTER_NOT_FOUND;
    }
    for (i = 0; i < dd.bNumConfigurations; i++) {
        st = TnGetDescriptor(A, USB_CONFIGURATION_DESCRIPTOR_TYPE, (UCHAR)i, 0, head, sizeof(head), &got);
        if (st == STATUS_IO_TIMEOUT) {
            return NDIS_STATUS_ADAPTER_NOT_FOUND;
        }
        if (!NT_SUCCESS(st) || got < sizeof(head)) {
            continue;
        }
        total = head[2] | ((ULONG)head[3] << 8);
        if (total < sizeof(head)) {
            continue;
        }
        cd = (PUCHAR)TnAlloc(total);
        if (cd == NULL) {
            return NDIS_STATUS_RESOURCES;
        }
        st = TnGetDescriptor(A, USB_CONFIGURATION_DESCRIPTOR_TYPE, (UCHAR)i, 0, cd, total, &got);
        if (NT_SUCCESS(st) && RdcuTnFindEcm(cd, got, &A->F) == RDCUTN_OK) {
            st = TnSelect(A, (PUSB_CONFIGURATION_DESCRIPTOR)cd);
            NdisFreeMemory(cd, total, 0);
            if (!NT_SUCCESS(st) || A->NotifyPipe == NULL || A->InPipe == NULL || A->OutPipe == NULL) {
                return NDIS_STATUS_ADAPTER_NOT_FOUND;
            }
            st = TnGetDescriptor(A, USB_STRING_DESCRIPTOR_TYPE, A->F.MacString, 0x0409, str, sizeof(str), &got);
            if (!NT_SUCCESS(st) || !RdcuTnParseMac(str, got, A->Mac)) {
                return NDIS_STATUS_ADAPTER_NOT_FOUND;
            }
            return NDIS_STATUS_SUCCESS;
        }
        NdisFreeMemory(cd, total, 0);
        if (st == STATUS_IO_TIMEOUT) {
            return NDIS_STATUS_ADAPTER_NOT_FOUND;
        }
    }
    return NDIS_STATUS_ADAPTER_NOT_FOUND;
}

/* ------------------------------------------------------------------ */
/* The transfers in flight                                              */
/* ------------------------------------------------------------------ */

/* Reserve a main timer firing with Lock held. The caller sets the timer. */
static int TnArmTimer(TN_ADAPTER *A)
{
    if (A->TimerSet || A->Stopping) {
        return 0;
    }
    A->TimerSet = 1;
    KeClearEvent(&A->TimerIdle);
    return 1;
}

/* Reserve a retry firing with Lock held and set it outside the lock. */
static int TnArmRetry(TN_ADAPTER *A)
{
    if (A->Stopping || A->RetrySet) {
        return 0;
    }
    A->RetrySet = 1;
    KeClearEvent(&A->RetryIdle);
    return 1;
}

/* Reserve a watchdog firing with Lock held. */
static int TnArmWatch(TN_ADAPTER *A)
{
    if (A->Stopping || A->WatchSet) {
        return 0;
    }
    A->WatchSet = 1;
    KeClearEvent(&A->WatchIdle);
    return 1;
}

static ULONG TnInputBit(TN_ADAPTER *A, TN_XFER *X)
{
    return 1UL << (X == &A->Notify ? TN_PIPE_NOTIFY : TN_PIPE_IN);
}

static void TnKeepRetiredTimers(TN_TIMERS *Timers)
{
    NdisAcquireSpinLock(&TnSyncLock);
    Timers->Next = TnRetiredTimers;
    TnRetiredTimers = Timers;
    NdisReleaseSpinLock(&TnSyncLock);
}

static void TnFreeAdapter(TN_ADAPTER *A)
{
    NdisFreeSpinLock(&A->Lock);
    NdisFreeMemory(A, sizeof(*A), 0);
}

static int TnXferOk(const TN_XFER *X)
{
    /* The old DDK also gives cancellation a nonnegative USBD status. */
    return NT_SUCCESS(X->Status) && X->Urb.Hdr.Status == USBD_STATUS_SUCCESS;
}

static NTSTATUS TnXferDone(PDEVICE_OBJECT D, PIRP Irp, PVOID Context)
{
    TN_XFER *x = (TN_XFER *)Context;
    TN_ADAPTER *A = x->A;
    PIRP free = Irp;
    int arm, orphan = 0;
    UNREFERENCED_PARAMETER(D);

    NdisAcquireSpinLock(&A->Lock);
    x->Status = Irp->IoStatus.Status;
    x->Length = x != &A->Ctl && TnXferOk(x) ? x->Urb.Bulk.TransferBufferLength : 0;
    x->Irp = NULL;
    if (x == &A->Ctl) {
        A->CtlSeq = 0;
    } else if (x == &A->Tx) {
        A->TxSeq = 0;
    } else {
        x->Flushed = (A->Flush & TnInputBit(A, x)) != 0;
    }
    x->State = TN_DONE;
    x->NextDone = A->Done;
    A->Done = x;
    if (x->Held) {
        /* The canceller frees this IRP after IoCancelIrp returns. */
        x->Deferred = Irp;
        free = NULL;
    }
    arm = TnArmTimer(A);
    NdisReleaseSpinLock(&A->Lock);
    if (free != NULL) {
        IoFreeIrp(free);
    }
    if (arm) {
        NdisMSetTimer(&A->Timers->Main, 0);
    }
    /* Count out after the last use of A, including a reserved timer wake. */
    NdisAcquireSpinLock(&A->Lock);
    if (--A->Outstanding == 0) {
        orphan = A->Orphan;
        KeSetEvent(&A->Idle, IO_NO_INCREMENT, FALSE);
    }
    NdisReleaseSpinLock(&A->Lock);
    if (orphan) {
        TnFreeAdapter(A);
        TnRemoveLate();
        return STATUS_MORE_PROCESSING_REQUIRED;
    }
    return STATUS_MORE_PROCESSING_REQUIRED;
}

/* Sends the prepared URB. 0 when it was not sent. */
static int TnSubmitUrb(TN_ADAPTER *A, TN_XFER *X, ULONG FixBit)
{
    PIRP irp;
    PIO_STACK_LOCATION sp;

    irp = IoAllocateIrp(A->Next->StackSize, FALSE);
    if (irp == NULL) {
        return 0;
    }
    irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    sp = IoGetNextIrpStackLocation(irp);
    sp->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    sp->Parameters.DeviceIoControl.IoControlCode = IOCTL_INTERNAL_USB_SUBMIT_URB;
    sp->Parameters.Others.Argument1 = &X->Urb;
    IoSetCompletionRoutine(irp, TnXferDone, X, TRUE, TRUE, TRUE);

    NdisAcquireSpinLock(&A->Lock);
    if (A->Stopping) {
        NdisReleaseSpinLock(&A->Lock);
        IoFreeIrp(irp);
        return 0;
    }
    if (X == &A->Ctl || X == &A->Tx) {
        if (++A->SubmitSeq == 0) {
            ++A->SubmitSeq;
        }
        if (X == &A->Ctl) {
            A->CtlSeq = A->SubmitSeq;
            A->CtlResetStep = A->Resetting;
            if (X->Urb.Hdr.Function == URB_FUNCTION_ABORT_PIPE) {
                A->Flush |= FixBit;
            } else {
                A->Flush &= ~FixBit;
            }
            A->FailedPipes &= ~FixBit;
        } else {
            A->TxSeq = A->SubmitSeq;
            A->TxCancelled = 0;
        }
    }
    X->Irp = irp;
    X->State = TN_BUSY;
    if (A->Outstanding++ == 0) {
        KeClearEvent(&A->Idle);
    }
    NdisReleaseSpinLock(&A->Lock);
    (void)IoCallDriver(A->Next, irp);
    return 1;
}

static int TnSubmit(TN_ADAPTER *A, TN_XFER *X, USBD_PIPE_HANDLE Pipe, ULONG Flags, PVOID Buffer, ULONG Length)
{
    struct _URB_BULK_OR_INTERRUPT_TRANSFER *u = &X->Urb.Bulk;

    TnZero(u, sizeof(*u));
    u->Hdr.Length = sizeof(*u);
    u->Hdr.Function = URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER;
    u->PipeHandle = Pipe;
    u->TransferFlags = Flags;
    u->TransferBuffer = Buffer;
    u->TransferBufferLength = Length;
    return TnSubmitUrb(A, X, 0);
}

static int TnSubmitRx(TN_ADAPTER *A, TN_RX *R)
{
    return TnSubmit(A, &R->X, A->InPipe, USBD_TRANSFER_DIRECTION_IN | USBD_SHORT_TRANSFER_OK, R->Data, TN_RX_BYTES);
}

static int TnSubmitNotify(TN_ADAPTER *A)
{
    return TnSubmit(A, &A->Notify, A->NotifyPipe, USBD_TRANSFER_DIRECTION_IN | USBD_SHORT_TRANSFER_OK,
                    A->NotifyData, RdcuTnNotifyLength(A->F.NotifyMax));
}

/* Lock held. A host request can join a reset already in progress. */
static int TnStartReset(TN_ADAPTER *A, int Host)
{
    if (A->Stopping || A->Resetting || (!Host && A->ResetPending)) {
        return 0;
    }
    if (!RdcuTnResetBegin(&A->Resets, Host)) {
        TN_LOG(("rdcutnet: gave up after %u reset attempts\n", (UINT)A->Resets.Fails));
        return 0;
    }
    A->Resetting = 1;
    A->StuckHang = 0;
    A->ResetNext = 0;
    A->ResetUnanswered = 0;
    A->ResetMs = 0;
    A->ResetDelay = 0;
    A->ResetStepFailed = 0;
    A->CtlResetStep = 0;
    A->ResetStatus = NDIS_STATUS_SUCCESS;
    A->PipeFix = 0;
    A->FailedPipes = 0;
    A->Flush = 0;
    A->ResetsStarted++;
    TN_LOG(("rdcutnet: %s reset start, attempt %u\n",
            Host ? "host" : "self", (UINT)A->Resets.Fails));
    return 1;
}

static void TnInFailed(TN_ADAPTER *A, TN_XFER *X, NTSTATUS Status, USBD_STATUS UsbStatus)
{
    ULONG delay = 0, bit = TnInputBit(A, X);
    int arm = 0, wake = 0;
    int which = X == &A->Notify ? 1 : 0;

    NdisAcquireSpinLock(&A->Lock);
    if (A->Stopping || A->Resetting || A->InputsStopped ||
        RdcuTnStatusGone(Status, UsbStatus)) {
        NdisReleaseSpinLock(&A->Lock);
        return;
    }
    if (X->Flushed || (A->Flush & bit)) {
        X->State = TN_WAIT;
    } else if (A->PipeFix) {
        A->FailedPipes |= bit;
        X->State = TN_WAIT;
    } else {
        switch (RdcuTnRetryFailure(&A->Retry[which], Status, UsbStatus, 0, &delay)) {
        case RDCUTN_RETRY_WAIT:
            arm = TnArmRetry(A);
            /* fall through */
        case RDCUTN_RETRY_JOIN:
            A->FailedPipes |= bit;
            X->State = TN_WAIT;
            break;
        case RDCUTN_RETRY_DEAD:
            /* Exhausted device rounds can start a reset without a hang
               check. An exhausted reset budget leaves this input dead. */
            X->State = TN_DEAD;
            if (TnStartReset(A, 0)) {
                wake = TnArmTimer(A);
            }
            break;
        }
    }
    NdisReleaseSpinLock(&A->Lock);
    if (arm) {
        NdisMSetTimer(&A->Timers->Retry, delay);
    }
    if (wake) {
        NdisMSetTimer(&A->Timers->Main, 0);
    }
}

static void TnInSuccess(TN_ADAPTER *A, TN_XFER *X)
{
    NdisAcquireSpinLock(&A->Lock);
    RdcuTnRetrySuccess(&A->Retry[X == &A->Notify ? 1 : 0]);
    RdcuTnResetGood(&A->Resets);
    NdisReleaseSpinLock(&A->Lock);
}

/* The miniport timers are serialized by NDIS. Only the bus completion can change
   a busy transfer's state here, and the Done queue owns that transfer. */
static void TnRestartIn(TN_ADAPTER *A, TN_XFER *X, int WaitingOnly)
{
    int submit;

    NdisAcquireSpinLock(&A->Lock);
    submit = 0;
    if (!A->Stopping && !A->Resetting && !A->ResetPending && !A->InputsStopped && X->Irp == NULL &&
        (X->State == TN_WAIT || (!WaitingOnly && (X->State == TN_IDLE || X->State == TN_DEAD)))) {
        /* A good completion can arrive while another input is being fixed. */
        X->State = A->PipeFix ? TN_WAIT : TN_IDLE;
        submit = !A->PipeFix;
    }
    NdisReleaseSpinLock(&A->Lock);
    if (submit && !(X == &A->Notify ? TnSubmitNotify(A) : TnSubmitRx(A, (TN_RX *)X))) {
        ULONG delay;
        int arm = 0;

        NdisAcquireSpinLock(&A->Lock);
        X->State = TN_WAIT;
        if (RdcuTnRetryNoMem(&A->Retry[X == &A->Notify ? 1 : 0], A->Stopping,
                            &delay) == RDCUTN_RETRY_WAIT) {
            arm = TnArmRetry(A);
        }
        NdisReleaseSpinLock(&A->Lock);
        if (arm) {
            NdisMSetTimer(&A->Timers->Retry, delay);
        }
    }
}

static void TnRestartInputs(TN_ADAPTER *A, int WaitingOnly)
{
    ULONG i;

    for (i = 0; i < TN_RX_COUNT; i++) {
        TnRestartIn(A, &A->Rx[i].X, WaitingOnly);
    }
    TnRestartIn(A, &A->Notify, WaitingOnly);
}

static VOID TnRetryTimer(PVOID S1, PVOID Context, PVOID S2, PVOID S3)
{
    TN_ADAPTER *A = (TN_ADAPTER *)Context;
    int restart = 0, wake = 0, arm = 0;
    UNREFERENCED_PARAMETER(S1);
    UNREFERENCED_PARAMETER(S2);
    UNREFERENCED_PARAMETER(S3);

    NdisAcquireSpinLock(&A->Lock);
    A->RetrySet = 0;
    A->RetryRunning = 1;
    RdcuTnRetryFired(&A->Retry[0]);
    RdcuTnRetryFired(&A->Retry[1]);
    if (!A->Stopping && (A->Resetting || A->ResetPending)) {
        arm = TnArmRetry(A);
        A->ResetDelay = A->ResetDelay > TN_RESET_TICK_MS ? A->ResetDelay - TN_RESET_TICK_MS : 0;
        wake = TnArmTimer(A);
    } else if (!A->Stopping && !A->InputsStopped && !A->PipeFix) {
        if ((A->FailedPipes | A->Flush) != 0) {
            A->PipeFix = 1;
            wake = TnArmTimer(A);
        } else {
            restart = 1;
        }
    }
    NdisReleaseSpinLock(&A->Lock);

    if (arm) {
        NdisMSetTimer(&A->Timers->Retry, TN_RESET_TICK_MS);
    }
    if (wake) {
        NdisMSetTimer(&A->Timers->Main, 0);
    }
    if (restart) {
        TnRestartInputs(A, 1);
    }

    NdisAcquireSpinLock(&A->Lock);
    A->RetryRunning = 0;
    if (!A->RetrySet) {
        KeSetEvent(&A->RetryIdle, IO_NO_INCREMENT, FALSE);
    }
    NdisReleaseSpinLock(&A->Lock);
}

static void TnTxReady(TN_ADAPTER *A)
{
    int ready;

    NdisAcquireSpinLock(&A->Lock);
    ready = !A->Resetting && !A->ResetPending && !A->Stopping &&
        A->Tx.State == TN_IDLE && !A->TxForced && A->TxPacket == NULL && A->TxWanted;
    if (ready) {
        A->TxWanted = 0;
    }
    NdisReleaseSpinLock(&A->Lock);
    if (ready) {
        NdisMSendResourcesAvailable(A->Handle);
    }
}

/* Lock held. Clear the control step's ownership even if its IRP is late. */
static void TnEndReset(TN_ADAPTER *A, NDIS_STATUS Status, int StopInputs)
{
    A->Resetting = 0;
    A->ResetDelay = 0;
    A->CtlResetStep = 0;
    A->ResetStatus = Status;
    A->InputsStopped = StopInputs;
    A->FailedPipes = 0;
    A->Flush = 0;
    A->PipeFix = 0;
    if (Status != NDIS_STATUS_SUCCESS) {
        A->ResetsFailed++;
    }
    if (!A->ResetPending) {
        TN_LOG(("rdcutnet: self reset complete, status %08lx\n", (ULONG)Status));
    }
}

static void TnControlDone(TN_ADAPTER *A)
{
    TN_XFER *x = &A->Ctl;

    NdisAcquireSpinLock(&A->Lock);
    if (A->Resetting && A->CtlResetStep && !TnXferOk(x)) {
        int gone = RdcuTnStatusGone(x->Status, x->Urb.Hdr.Status);

        TN_LOG(("rdcutnet: reset step %lu %s, NT %08lx USB %08lx\n",
                A->ResetNext, gone ? "gone" : "failed", (ULONG)x->Status,
                (ULONG)x->Urb.Hdr.Status));
        if (gone) {
            TnEndReset(A, NDIS_STATUS_SUCCESS, 1);
        } else {
            A->ResetStepFailed = 1;
            if (RdcuTnStatusNoResponse(x->Status, x->Urb.Hdr.Status)) {
                A->ResetUnanswered++;
            }
        }
    } else if (A->PipeFix && RdcuTnStatusGone(x->Status, x->Urb.Hdr.Status)) {
        A->InputsStopped = 1;
        A->FailedPipes = 0;
        A->Flush = 0;
        A->PipeFix = 0;
    }
    NdisReleaseSpinLock(&A->Lock);
}

/* Only the main timer advances either chain. Ctl stays reserved until its
   completion comes off Done. A full reset takes over at that boundary. */
static void TnAdvancePipes(TN_ADAPTER *A)
{
    static const struct {
        ULONG Pipe;
        USHORT Function;
    } steps[] = {
        { TN_PIPE_IN, URB_FUNCTION_ABORT_PIPE },
        { TN_PIPE_IN, URB_FUNCTION_RESET_PIPE },
        { TN_PIPE_NOTIFY, URB_FUNCTION_ABORT_PIPE },
        { TN_PIPE_NOTIFY, URB_FUNCTION_RESET_PIPE },
        { TN_PIPE_OUT, URB_FUNCTION_ABORT_PIPE },
        { TN_PIPE_OUT, URB_FUNCTION_RESET_PIPE }
    };
    USBD_PIPE_HANDLE pipes[TN_PIPE_COUNT];
    struct _URB_PIPE_REQUEST *u = &A->Ctl.Urb.Pipe;
    const ULONG count = sizeof(steps) / sizeof(steps[0]);
    ULONG step, bit = 0, delay;
    int fixing, restart, arm = 0;

    NdisAcquireSpinLock(&A->Lock);
    if (A->Stopping || A->Ctl.State != TN_IDLE || A->ResetDelay != 0 ||
        (!A->Resetting && !A->PipeFix)) {
        NdisReleaseSpinLock(&A->Lock);
        return;
    }
    fixing = !A->Resetting;
    if (fixing) {
        for (step = 0; step < count; step += 2) {
            bit = 1UL << steps[step].Pipe;
            if (A->Flush & bit) {
                ++step;
                break;
            }
            if (A->FailedPipes & bit) {
                break;
            }
        }
    } else {
        step = A->ResetNext;
    }
    if (step == count) {
        /* Classify queued completions before reopening I/O. */
        if (A->Done != NULL || (!fixing && A->TxPacket != NULL)) {
            NdisReleaseSpinLock(&A->Lock);
            return;
        }
        if (fixing) {
            A->PipeFix = 0;
        } else {
            RdcuTnRetryReset(&A->Retry[0]);
            RdcuTnRetryReset(&A->Retry[1]);
            if (A->ResetUnanswered == count) {
                /* Even the host-side aborts failed with no response. */
                TN_LOG(("rdcutnet: reset steps all unanswered, device taken as gone\n"));
                TnEndReset(A, NDIS_STATUS_SUCCESS, 1);
            } else {
                TnEndReset(A, A->ResetStepFailed ? NDIS_STATUS_FAILURE : NDIS_STATUS_SUCCESS, 0);
            }
        }
        restart = !A->ResetPending && !A->InputsStopped;
        NdisReleaseSpinLock(&A->Lock);
        if (restart) {
            TnRestartInputs(A, fixing);
        }
        return;
    }
    if (!fixing) {
        A->ResetNext++;
    }
    NdisReleaseSpinLock(&A->Lock);

    pipes[TN_PIPE_IN] = A->InPipe;
    pipes[TN_PIPE_NOTIFY] = A->NotifyPipe;
    pipes[TN_PIPE_OUT] = A->OutPipe;
    TnZero(u, sizeof(*u));
    u->Hdr.Length = sizeof(*u);
    u->Hdr.Function = steps[step].Function;
    u->PipeHandle = pipes[steps[step].Pipe];
    if (TnSubmitUrb(A, &A->Ctl, bit)) {
        return;
    }

    NdisAcquireSpinLock(&A->Lock);
    if (fixing) {
        /* Preserve an abort already sent. The retry resumes at its reset. */
        A->FailedPipes |= bit;
        A->PipeFix = 0;
        if (RdcuTnRetryNoMem(&A->Retry[steps[step].Pipe == TN_PIPE_NOTIFY ? 1 : 0],
                            A->Stopping, &delay) == RDCUTN_RETRY_WAIT) {
            arm = TnArmRetry(A);
        }
    } else {
        A->ResetNext--;
        /* The retry timer counts out the no-memory delay. The watch timer
           keeps tracking the overall reset deadline. */
        if (RdcuTnRetryNoMem(&A->Retry[0], A->Stopping, &delay) == RDCUTN_RETRY_WAIT) {
            A->ResetDelay = delay;
        } else if (!A->Stopping) {
            A->ResetDelay = RDCUTN_NOMEM_MS;
        }
        arm = TnArmRetry(A);
    }
    NdisReleaseSpinLock(&A->Lock);
    if (arm) {
        NdisMSetTimer(&A->Timers->Retry, fixing ? delay : TN_RESET_TICK_MS);
    }
}

static void TnSendDone(TN_ADAPTER *A, NDIS_STATUS Status)
{
    PNDIS_PACKET p = A->TxPacket;
    A->TxPacket = NULL;
    A->TxZlp = 0;
    if (Status == NDIS_STATUS_SUCCESS) {
        A->XmitOk++;
    } else {
        A->XmitError++;
    }
    NdisMSendComplete(A->Handle, p, Status);
    TnTxReady(A);
}

/* The timer's function: in NDIS's context for the miniport, at
   DISPATCH_LEVEL, serialized with its other handlers. */
static VOID TnTimer(PVOID S1, PVOID Context, PVOID S2, PVOID S3)
{
    TN_ADAPTER *A = (TN_ADAPTER *)Context;
    TN_XFER *list, *x, *rev = NULL;
    int indicated = 0, linked = 0, arm = 0, complete = 0, forced, stopping, restart = 0;
    NDIS_STATUS resetStatus = NDIS_STATUS_SUCCESS;
    UNREFERENCED_PARAMETER(S1);
    UNREFERENCED_PARAMETER(S2);
    UNREFERENCED_PARAMETER(S3);

    NdisAcquireSpinLock(&A->Lock);
    list = A->Done;
    A->Done = NULL;
    A->TimerSet = 0;
    A->TimerRunning = 1;
    forced = A->TxForced && A->TxPacket != NULL;
    stopping = A->Stopping;
    if (forced && !A->InputsStopped) {
        (void)TnStartReset(A, 0);
    }
    NdisReleaseSpinLock(&A->Lock);
    if (!stopping && forced) {
        TnSendDone(A, NDIS_STATUS_FAILURE);
    }
    /* in the order they completed */
    while (list != NULL) {
        x = list;
        list = x->NextDone;
        x->NextDone = rev;
        rev = x;
    }
    for (x = rev; !stopping && x != NULL; x = list) {
        int resetting;

        list = x->NextDone;
        NdisAcquireSpinLock(&A->Lock);
        x->State = TN_IDLE;
        resetting = A->Resetting || A->ResetPending;
        if (x == &A->Tx) {
            forced = A->TxForced;
            A->TxForced = 0;
            if (!forced && (A->TxCancelled || !TnXferOk(x)) &&
                !A->InputsStopped && !RdcuTnStatusGone(x->Status, x->Urb.Hdr.Status)) {
                (void)TnStartReset(A, 0);
            }
        }
        NdisReleaseSpinLock(&A->Lock);
        if (x == &A->Ctl) {
            TnControlDone(A);
            continue;
        }
        if (x == &A->Tx) {
            if (forced) {
                TnTxReady(A);
            } else if (resetting || A->TxCancelled || !TnXferOk(x)) {
                TnSendDone(A, NDIS_STATUS_FAILURE);
            } else if (!A->TxZlp && RdcuTnNeedZlp(x->Length, A->F.BulkOutMax)) {
                /* The frame ends only at a short packet: send one of none. */
                A->TxZlp = 1;
                if (!TnSubmit(A, &A->Tx, A->OutPipe, USBD_TRANSFER_DIRECTION_OUT, A->TxData, 0)) {
                    TnSendDone(A, NDIS_STATUS_FAILURE);
                }
            } else {
                TnSendDone(A, NDIS_STATUS_SUCCESS);
            }
        } else if (x == &A->Notify) {
            if (TnXferOk(x)) {
                int n = RdcuTnNotify(A->NotifyData, x->Length, &A->Link);
                TnInSuccess(A, x);
                if (n == RDCUTN_N_LINK) {
                    NdisMIndicateStatus(A->Handle, A->Link.Connected ? NDIS_STATUS_MEDIA_CONNECT : NDIS_STATUS_MEDIA_DISCONNECT, NULL, 0);
                    linked = 1;
                }
                TnRestartIn(A, x, 0);
            } else {
                TnInFailed(A, x, x->Status, x->Urb.Hdr.Status);
            }
        } else {
            TN_RX *r = (TN_RX *)x;
            if (TnXferOk(x)) {
                TnInSuccess(A, x);
                if (RdcuTnFrameOk(x->Length, A->F.MaxSegment) && x->Length <= TN_RX_BYTES) {
                    A->Indicating = r;
                    NdisMEthIndicateReceive(A->Handle, (NDIS_HANDLE)r, r->Data, RDCUTN_FRAME_HEADER,
                        r->Data + RDCUTN_FRAME_HEADER, x->Length - RDCUTN_FRAME_HEADER, x->Length - RDCUTN_FRAME_HEADER);
                    A->Indicating = NULL;
                    A->RcvOk++;
                    indicated = 1;
                } else if (x->Length != 0) {
                    A->RcvDropped++;
                }
                TnRestartIn(A, x, 0);
            } else {
                A->RcvError++;
                TnInFailed(A, x, x->Status, x->Urb.Hdr.Status);
            }
        }
    }
    if (indicated) {
        NdisMEthIndicateReceiveComplete(A->Handle);
    }
    if (linked) {
        NdisMIndicateStatusComplete(A->Handle);
    }
    TnAdvancePipes(A);
    NdisAcquireSpinLock(&A->Lock);
    if (!A->Stopping && A->ResetPending && !A->Resetting &&
        A->Done == NULL && A->TxPacket == NULL) {
        A->ResetPending = 0;
        resetStatus = A->ResetStatus;
        restart = !A->InputsStopped;
        complete = 1;
    }
    if (A->Resetting || A->ResetPending) {
        arm = TnArmRetry(A);
    }
    NdisReleaseSpinLock(&A->Lock);
    if (arm) {
        NdisMSetTimer(&A->Timers->Retry, TN_RESET_TICK_MS);
    }
    if (complete) {
        TN_LOG(("rdcutnet: host reset complete, status %08lx\n", (ULONG)resetStatus));
        NdisMResetComplete(A->Handle, resetStatus, FALSE);
    }
    if (restart) {
        TnRestartInputs(A, 0);
    }
    TnTxReady(A);
    NdisAcquireSpinLock(&A->Lock);
    A->TimerRunning = 0;
    if (!A->TimerSet) {
        KeSetEvent(&A->TimerIdle, IO_NO_INCREMENT, FALSE);
    }
    NdisReleaseSpinLock(&A->Lock);
}

/* ------------------------------------------------------------------ */
/* The miniport's handlers                                              */
/* ------------------------------------------------------------------ */

static VOID TnHalt(NDIS_HANDLE Context);
static VOID TnWatchTimer(PVOID S1, PVOID Context, PVOID S2, PVOID S3);

static NDIS_STATUS TnInitialize(PNDIS_STATUS OpenError, PUINT Selected, PNDIS_MEDIUM Media, UINT MediaCount,
                                NDIS_HANDLE Handle, NDIS_HANDLE Wrapper)
{
    TN_ADAPTER *A;
    NDIS_STATUS st;
    UINT i;
    int arm;

    UNREFERENCED_PARAMETER(Wrapper);
    *OpenError = NDIS_STATUS_SUCCESS;
    for (i = 0; i < MediaCount && Media[i] != NdisMedium802_3; i++) {
    }
    if (i == MediaCount) {
        return NDIS_STATUS_UNSUPPORTED_MEDIA;
    }
    *Selected = i;

    A = (TN_ADAPTER *)TnAlloc(sizeof(TN_ADAPTER));
    if (A == NULL) {
        return NDIS_STATUS_RESOURCES;
    }
    A->Handle = Handle;
    A->Lookahead = TN_LOOKAHEAD;
    NdisAllocateSpinLock(&A->Lock);
    KeInitializeEvent(&A->Idle, NotificationEvent, TRUE);
    KeInitializeEvent(&A->TimerIdle, NotificationEvent, TRUE);
    KeInitializeEvent(&A->RetryIdle, NotificationEvent, TRUE);
    KeInitializeEvent(&A->WatchIdle, NotificationEvent, TRUE);
    for (i = 0; i < TN_RX_COUNT; i++) {
        A->Rx[i].X.A = A;
    }
    A->Notify.A = A;
    A->Tx.A = A;
    A->Ctl.A = A;

    NdisMGetDeviceProperty(Handle, &A->Pdo, &A->Fdo, &A->Next, NULL, NULL);
    if (A->Next == NULL) {
        st = NDIS_STATUS_ADAPTER_NOT_FOUND;
        goto fail;
    }
    A->Timers = (TN_TIMERS *)TnAlloc(sizeof(*A->Timers));
    if (A->Timers == NULL) {
        st = NDIS_STATUS_RESOURCES;
        goto fail;
    }
    NdisMSetAttributesEx(Handle, (NDIS_HANDLE)A, 0,
                         NDIS_ATTRIBUTE_IGNORE_PACKET_TIMEOUT | NDIS_ATTRIBUTE_IGNORE_REQUEST_TIMEOUT, NdisInterfaceInternal);
    NdisMInitializeTimer(&A->Timers->Main, Handle, TnTimer, A);
    NdisMInitializeTimer(&A->Timers->Retry, Handle, TnRetryTimer, A);
    NdisMInitializeTimer(&A->Timers->Watch, Handle, TnWatchTimer, A);

    st = TnFindAndSelect(A);
    if (st != NDIS_STATUS_SUCCESS) {
        goto fail;
    }
    for (i = 0; i < TN_RX_COUNT; i++) {
        if (!TnSubmitRx(A, &A->Rx[i])) {
            st = NDIS_STATUS_RESOURCES;
            goto halt;
        }
    }
    if (!TnSubmitNotify(A)) {
        st = NDIS_STATUS_RESOURCES;
        goto halt;
    }
    NdisAcquireSpinLock(&A->Lock);
    arm = TnArmWatch(A);
    NdisReleaseSpinLock(&A->Lock);
    if (arm) {
        NdisMSetTimer(&A->Timers->Watch, TN_WATCH_TICK_MS);
    }
    return NDIS_STATUS_SUCCESS;

halt:
    TnHalt((NDIS_HANDLE)A);
    return st;
fail:
    if (A->Config != NULL) {
        TnDeselect(A);
    }
    if (A->Timers != NULL) {
        /* No asynchronous transfer or timer has been started on this path. */
        TnKeepRetiredTimers(A->Timers);
    }
    TnFreeAdapter(A);
    return st;
}

static void TnRetireTimer(TN_ADAPTER *A, PNDIS_MINIPORT_TIMER Timer,
                          int *Set, int *Running, KEVENT *Idle)
{
    LARGE_INTEGER wait;
    BOOLEAN cancelled;

    /* A reservation made before Stopping may reach NDIS after the first
       cancel. Retry the cancel if that firing has yet to run. */
    do {
        cancelled = FALSE;
        NdisMCancelTimer(Timer, &cancelled);
        NdisAcquireSpinLock(&A->Lock);
        if (cancelled && *Set) {
            *Set = 0;
            if (!*Running) {
                KeSetEvent(Idle, IO_NO_INCREMENT, FALSE);
            }
        }
        NdisReleaseSpinLock(&A->Lock);
        wait.QuadPart = -10000 * (LONGLONG)TN_WATCH_TICK_MS;
    } while (KeWaitForSingleObject(Idle, Executive, KernelMode, FALSE, &wait) == STATUS_TIMEOUT);
}

/* Retire the timers before taking over IRP cancellation from the watchdog. */
static VOID TnHalt(NDIS_HANDLE Context)
{
    TN_ADAPTER *A = (TN_ADAPTER *)Context;
    ULONG i;
    TN_XFER *all[TN_RX_COUNT + 3];
    PIRP irps[TN_RX_COUNT + 3];
    LARGE_INTEGER wait;
    int busy;

    for (i = 0; i < TN_RX_COUNT; i++) {
        all[i] = &A->Rx[i].X;
    }
    all[TN_RX_COUNT] = &A->Notify;
    all[TN_RX_COUNT + 1] = &A->Tx;
    all[TN_RX_COUNT + 2] = &A->Ctl;

    NdisAcquireSpinLock(&A->Lock);
    A->Stopping = 1;
    A->PipeFix = 0;
    A->Resetting = 0;
    A->ResetPending = 0;
    A->FailedPipes = 0;
    A->Flush = 0;
    NdisReleaseSpinLock(&A->Lock);

    TnRetireTimer(A, &A->Timers->Main, &A->TimerSet, &A->TimerRunning, &A->TimerIdle);
    TnRetireTimer(A, &A->Timers->Retry, &A->RetrySet, &A->RetryRunning, &A->RetryIdle);
    TnRetireTimer(A, &A->Timers->Watch, &A->WatchSet, &A->WatchRunning, &A->WatchIdle);

    /* Hold each IRP through cancellation, including a completion that
       runs inside IoCancelIrp and takes the lock. */
    NdisAcquireSpinLock(&A->Lock);
    for (i = 0; i < sizeof(all) / sizeof(all[0]); i++) {
        irps[i] = all[i]->Irp;
        if (irps[i] != NULL) {
            all[i]->Held = 1;
        }
    }
    NdisReleaseSpinLock(&A->Lock);
    for (i = 0; i < sizeof(all) / sizeof(all[0]); i++) {
        if (irps[i] != NULL) {
            IoCancelIrp(irps[i]);
        }
    }
    NdisAcquireSpinLock(&A->Lock);
    for (i = 0; i < sizeof(all) / sizeof(all[0]); i++) {
        irps[i] = NULL;
        if (all[i]->Held) {
            all[i]->Held = 0;
            irps[i] = all[i]->Deferred;
            all[i]->Deferred = NULL;
        }
    }
    NdisReleaseSpinLock(&A->Lock);
    for (i = 0; i < sizeof(all) / sizeof(all[0]); i++) {
        if (irps[i] != NULL) {
            IoFreeIrp(irps[i]);
        }
    }
    for (i = 0; i < 2; i++) {
        wait.QuadPart = -10000 * (LONGLONG)TN_CANCEL_WAIT_MS;
        if (KeWaitForSingleObject(&A->Idle, Executive, KernelMode, FALSE, &wait) != STATUS_TIMEOUT) {
            break;
        }
    }

    if (A->TxPacket != NULL) {
        TnSendDone(A, NDIS_STATUS_FAILURE);
    }
    NdisAcquireSpinLock(&A->Lock);
    busy = A->Outstanding != 0;
    NdisReleaseSpinLock(&A->Lock);
    if (!busy && A->Config != NULL) {
        TnDeselect(A);
    }
    TnKeepRetiredTimers(A->Timers);
    NdisAcquireSpinLock(&A->Lock);
    busy = A->Outstanding != 0;
    if (busy) {
        /* The last outstanding completion takes ownership after this
           lock release. */
        NdisAcquireSpinLock(&TnSyncLock);
        TnAddLate();
        NdisReleaseSpinLock(&TnSyncLock);
        A->Orphan = 1;
    }
    NdisReleaseSpinLock(&A->Lock);
    if (!busy) {
        TnFreeAdapter(A);
    }
}

/* Held covers synchronous completion inside IoCancelIrp. This runs in
   the watch timer, which Halt retires before taking over the IRPs. */
static void TnCancelWatched(TN_ADAPTER *A, TN_XFER *X, PIRP Irp)
{
    PIRP free;

    IoCancelIrp(Irp);
    NdisAcquireSpinLock(&A->Lock);
    if (A->Stopping) {
        /* Leave Held and Deferred for Halt, which waits for this timer
           to return before inspecting either field. */
        NdisReleaseSpinLock(&A->Lock);
        return;
    }
    X->Held = 0;
    free = X->Deferred;
    X->Deferred = NULL;
    NdisReleaseSpinLock(&A->Lock);
    if (free != NULL) {
        IoFreeIrp(free);
    }
}

static void TnWatchdog(TN_ADAPTER *A, ULONG AddMs, int ResetActive)
{
    PIRP ctl = NULL, tx = NULL;
    int action, wake = 0, deadline = 0;

    NdisAcquireSpinLock(&A->Lock);
    if (A->Stopping) {
        NdisReleaseSpinLock(&A->Lock);
        return;
    }
    if (ResetActive && A->ResetMs < TN_RESET_LIMIT_MS) {
        A->ResetMs += AddMs;
        deadline = A->ResetMs >= TN_RESET_LIMIT_MS;
    }
    action = RdcuTnWatch(&A->CtlWatch, A->CtlSeq, AddMs);
    if (action == RDCUTN_WATCH_CANCEL) {
        ctl = A->Ctl.Irp;
        A->Ctl.Held = 1;
        TN_LOG(("rdcutnet: watchdog cancels Ctl %lu\n", A->CtlSeq));
    }
    if ((A->Resetting || A->PipeFix) && (action == RDCUTN_WATCH_GIVEUP || deadline)) {
        TN_LOG(("rdcutnet: watchdog gives up Ctl %lu%s\n",
                A->CtlSeq, deadline ? " at reset deadline" : ""));
        A->StuckHang = 1;
        if (A->Resetting) {
            TnEndReset(A, NDIS_STATUS_FAILURE, 1);
        } else {
            A->PipeFix = 0;
            A->FailedPipes = 0;
            A->Flush = 0;
            A->InputsStopped = 1;
        }
        wake = TnArmTimer(A);
    } else if (deadline && A->ResetPending && A->ResetStatus == NDIS_STATUS_SUCCESS) {
        TN_LOG(("rdcutnet: reset deadline waiting for send\n"));
        A->StuckHang = 1;
        TnEndReset(A, NDIS_STATUS_FAILURE, 1);
    }

    action = RdcuTnWatch(&A->TxWatch, A->TxSeq, AddMs);
    if (action == RDCUTN_WATCH_CANCEL) {
        tx = A->Tx.Irp;
        A->Tx.Held = 1;
        A->TxCancelled = 1;
        TN_LOG(("rdcutnet: watchdog cancels Tx %lu\n", A->TxSeq));
    }
    if ((action == RDCUTN_WATCH_GIVEUP || deadline) &&
        A->Tx.Irp != NULL && A->TxPacket != NULL && !A->TxForced) {
        /* The bus still owns TxData. The original packet can go back. */
        TN_LOG(("rdcutnet: watchdog gives up Tx %lu\n", A->TxSeq));
        A->TxForced = 1;
        if (TnArmTimer(A)) {
            wake = 1;
        }
    }
    NdisReleaseSpinLock(&A->Lock);
    if (ctl != NULL) {
        TnCancelWatched(A, &A->Ctl, ctl);
    }
    if (tx != NULL) {
        TnCancelWatched(A, &A->Tx, tx);
    }
    if (wake) {
        NdisMSetTimer(&A->Timers->Main, 0);
    }
}

/* WKNDIS continues to run timers while withdrawal waits for a send. */
static VOID TnWatchTimer(PVOID S1, PVOID Context, PVOID S2, PVOID S3)
{
    TN_ADAPTER *A = (TN_ADAPTER *)Context;
    int resetActive, arm;
    UNREFERENCED_PARAMETER(S1);
    UNREFERENCED_PARAMETER(S2);
    UNREFERENCED_PARAMETER(S3);

    NdisAcquireSpinLock(&A->Lock);
    A->WatchSet = 0;
    A->WatchRunning = 1;
    resetActive = A->Resetting || A->ResetPending;
    NdisReleaseSpinLock(&A->Lock);

    TnWatchdog(A, TN_WATCH_TICK_MS, resetActive);

    NdisAcquireSpinLock(&A->Lock);
    arm = TnArmWatch(A);
    NdisReleaseSpinLock(&A->Lock);
    if (arm) {
        NdisMSetTimer(&A->Timers->Watch, TN_WATCH_TICK_MS);
    }

    NdisAcquireSpinLock(&A->Lock);
    A->WatchRunning = 0;
    if (!A->WatchSet) {
        KeSetEvent(&A->WatchIdle, IO_NO_INCREMENT, FALSE);
    }
    NdisReleaseSpinLock(&A->Lock);
}

static BOOLEAN TnCheckForHang(NDIS_HANDLE Context)
{
    TN_ADAPTER *A = (TN_ADAPTER *)Context;
    BOOLEAN hung = FALSE;
    ULONG i;

    NdisAcquireSpinLock(&A->Lock);
    if (!A->Resetting && !A->ResetPending && !A->Stopping &&
        !RdcuTnResetGaveUp(&A->Resets)) {
        hung = A->StuckHang != 0;
        if (!hung && !A->InputsStopped) {
            hung = RdcuTnHung(&A->Retry[0]) || RdcuTnHung(&A->Retry[1]) || A->Notify.State == TN_DEAD;
            for (i = 0; i < TN_RX_COUNT && !hung; i++) {
                hung = A->Rx[i].X.State == TN_DEAD;
            }
        }
    }
    NdisReleaseSpinLock(&A->Lock);
    return hung;
}

static NDIS_STATUS TnReset(PBOOLEAN AddressingReset, NDIS_HANDLE Context)
{
    TN_ADAPTER *A = (TN_ADAPTER *)Context;
    int wake, arm;

    *AddressingReset = FALSE;
    NdisAcquireSpinLock(&A->Lock);
    if (A->Stopping) {
        NdisReleaseSpinLock(&A->Lock);
        return NDIS_STATUS_SUCCESS;
    }
    if (!A->ResetPending) {
        A->ResetPending = 1;
        (void)TnStartReset(A, 1);
    }
    wake = TnArmTimer(A);
    arm = TnArmRetry(A);
    NdisReleaseSpinLock(&A->Lock);
    if (arm) {
        NdisMSetTimer(&A->Timers->Retry, TN_RESET_TICK_MS);
    }
    if (wake) {
        NdisMSetTimer(&A->Timers->Main, 0);
    }
    return NDIS_STATUS_PENDING;
}

/* Copies a packet's buffers into Out; the length, or 0 when it does not fit. */
static ULONG TnGather(PNDIS_PACKET P, PUCHAR Out, ULONG Room)
{
    PNDIS_BUFFER b;
    UINT len;
    PVOID va;
    ULONG at = 0;

    /* The packet's first buffer read from its head, not by NdisQueryPacket,
       whose length count imports names RLTKLAN's build does not
       (record 0039, section 7.4). */
    b = P->Private.Head;
    while (b != NULL) {
        NdisQueryBuffer(b, &va, &len);
        if (len > Room - at) {
            return 0;
        }
        TnCopy(Out + at, va, len);
        at += len;
        NdisGetNextBuffer(b, &b);
    }
    return at;
}

static NDIS_STATUS TnSend(NDIS_HANDLE Context, PNDIS_PACKET Packet, UINT Flags)
{
    TN_ADAPTER *A = (TN_ADAPTER *)Context;
    ULONG n;
    UNREFERENCED_PARAMETER(Flags);

    NdisAcquireSpinLock(&A->Lock);
    if (A->Resetting || A->ResetPending) {
        A->TxWanted = 1;
        NdisReleaseSpinLock(&A->Lock);
        return NDIS_STATUS_RESET_IN_PROGRESS;
    }
    if (A->TxPacket != NULL || A->Tx.State != TN_IDLE || A->TxForced) {
        /* A forced completion returns the packet before the bus buffer. */
        A->TxWanted = 1;
        NdisReleaseSpinLock(&A->Lock);
        return NDIS_STATUS_RESOURCES;
    }
    NdisReleaseSpinLock(&A->Lock);
    n = TnGather(Packet, A->TxData, sizeof(A->TxData));
    if (n < RDCUTN_FRAME_HEADER) {
        A->XmitError++;
        return NDIS_STATUS_FAILURE;
    }
    A->TxPacket = Packet;
    A->TxZlp = 0;
    if (!TnSubmit(A, &A->Tx, A->OutPipe, USBD_TRANSFER_DIRECTION_OUT, A->TxData, n)) {
        A->TxPacket = NULL;
        A->XmitError++;
        return NDIS_STATUS_FAILURE;
    }
    return NDIS_STATUS_PENDING;
}

static NDIS_STATUS TnTransferData(PNDIS_PACKET Packet, PUINT Transferred, NDIS_HANDLE Context, NDIS_HANDLE Receive,
                                  UINT Offset, UINT Want)
{
    TN_ADAPTER *A = (TN_ADAPTER *)Context;
    TN_RX *r = (TN_RX *)Receive;
    PNDIS_BUFFER b;
    PVOID va;
    UINT len, have, done = 0;
    PUCHAR from;

    *Transferred = 0;
    if (r == NULL || r != A->Indicating || r->X.Length < RDCUTN_FRAME_HEADER) {
        return NDIS_STATUS_FAILURE;
    }
    have = r->X.Length - RDCUTN_FRAME_HEADER;
    if (Offset >= have) {
        return NDIS_STATUS_SUCCESS;
    }
    if (Want > have - Offset) {
        Want = have - Offset;
    }
    from = r->Data + RDCUTN_FRAME_HEADER + Offset;
    b = Packet->Private.Head;
    while (b != NULL && done < Want) {
        NdisQueryBuffer(b, &va, &len);
        if (len > Want - done) {
            len = Want - done;
        }
        TnCopy(va, from + done, len);
        done += len;
        NdisGetNextBuffer(b, &b);
    }
    *Transferred = done;
    return NDIS_STATUS_SUCCESS;
}

static NDIS_STATUS TnQuery(NDIS_HANDLE Context, NDIS_OID Oid, PVOID Buffer, ULONG Length, PULONG Written, PULONG Needed)
{
    TN_ADAPTER *A = (TN_ADAPTER *)Context;
    ULONG v = 0;
    USHORT v16;
    const void *src = &v;
    ULONG n = sizeof(ULONG);

    switch (Oid) {
    case OID_GEN_SUPPORTED_LIST: src = TnOids; n = sizeof(TnOids); break;
    case OID_GEN_HARDWARE_STATUS: v = NdisHardwareStatusReady; break;
    case OID_GEN_MEDIA_SUPPORTED:
    case OID_GEN_MEDIA_IN_USE: v = NdisMedium802_3; break;
    case OID_GEN_MAXIMUM_LOOKAHEAD:
    case OID_GEN_MAXIMUM_FRAME_SIZE: v = TN_LOOKAHEAD; break;
    case OID_GEN_CURRENT_LOOKAHEAD: v = A->Lookahead; break;
    case OID_GEN_LINK_SPEED: v = RdcuTnLinkSpeed(&A->Link); break;
    case OID_GEN_TRANSMIT_BUFFER_SPACE: v = RDCUTN_FRAME_MAX; break;
    case OID_GEN_RECEIVE_BUFFER_SPACE: v = TN_RX_COUNT * RDCUTN_FRAME_MAX; break;
    case OID_GEN_TRANSMIT_BLOCK_SIZE:
    case OID_GEN_RECEIVE_BLOCK_SIZE:
    case OID_GEN_MAXIMUM_TOTAL_SIZE: v = RDCUTN_FRAME_MAX; break;
    case OID_GEN_VENDOR_ID: v = 0x00FFFFFF; break;
    case OID_GEN_VENDOR_DESCRIPTION: src = TnVendor; n = sizeof(TnVendor); break;
    case OID_GEN_CURRENT_PACKET_FILTER: v = A->Filter; break;
    case OID_GEN_DRIVER_VERSION: v16 = 0x0500; src = &v16; n = sizeof(v16); break;
    case OID_GEN_VENDOR_DRIVER_VERSION: v = ((ULONG)RDCU_VERSION_MAJOR << 16) | RDCU_VERSION_MINOR; break;
    case OID_GEN_MAC_OPTIONS:
        v = NDIS_MAC_OPTION_COPY_LOOKAHEAD_DATA | NDIS_MAC_OPTION_TRANSFERS_NOT_PEND | NDIS_MAC_OPTION_NO_LOOPBACK;
        break;
    case OID_GEN_MEDIA_CONNECT_STATUS: v = A->Link.Connected ? NdisMediaStateConnected : NdisMediaStateDisconnected; break;
    case OID_GEN_MAXIMUM_SEND_PACKETS: v = 1; break;
    case OID_GEN_XMIT_OK: v = A->XmitOk; break;
    case OID_GEN_RCV_OK: v = A->RcvOk; break;
    case OID_GEN_XMIT_ERROR: v = A->XmitError; break;
    case OID_GEN_RCV_ERROR: v = A->RcvError + A->RcvDropped; break;
    case OID_GEN_RCV_NO_BUFFER: v = 0; break;
    case OID_802_3_PERMANENT_ADDRESS:
    case OID_802_3_CURRENT_ADDRESS: src = A->Mac; n = 6; break;
    case OID_802_3_MULTICAST_LIST: src = A->Mcast; n = A->McastBytes; break;
    case OID_802_3_MAXIMUM_LIST_SIZE: v = TN_MCAST_MAX; break;
    case OID_802_3_RCV_ERROR_ALIGNMENT:
    case OID_802_3_XMIT_ONE_COLLISION:
    case OID_802_3_XMIT_MORE_COLLISIONS: v = 0; break;
    default:
        *Written = 0;
        *Needed = 0;
        return NDIS_STATUS_NOT_SUPPORTED;
    }
    if (n > Length) {
        *Written = 0;
        *Needed = n;
        return NDIS_STATUS_INVALID_LENGTH;
    }
    TnCopy(Buffer, src, n);
    *Written = n;
    *Needed = 0;
    return NDIS_STATUS_SUCCESS;
}

static NDIS_STATUS TnSet(NDIS_HANDLE Context, NDIS_OID Oid, PVOID Buffer, ULONG Length, PULONG Read, PULONG Needed)
{
    TN_ADAPTER *A = (TN_ADAPTER *)Context;
    ULONG v;

    *Read = 0;
    *Needed = 0;
    switch (Oid) {
    case OID_GEN_CURRENT_PACKET_FILTER:
    case OID_GEN_CURRENT_LOOKAHEAD:
        if (Length < sizeof(ULONG)) {
            *Needed = sizeof(ULONG);
            return NDIS_STATUS_INVALID_LENGTH;
        }
        TnCopy(&v, Buffer, sizeof(v));
        *Read = sizeof(ULONG);
        if (Oid == OID_GEN_CURRENT_LOOKAHEAD) {
            if (v > TN_LOOKAHEAD) {
                return NDIS_STATUS_INVALID_DATA;
            }
            A->Lookahead = v;
        } else {
            /* Kept here, not sent to the device: NDIS's Ethernet filter
               gives each protocol what its filter asks (record 0039,
               section 7.2, item 7). */
            if (v & ~(ULONG)TN_FILTERS) {
                return NDIS_STATUS_NOT_SUPPORTED;
            }
            A->Filter = v;
        }
        return NDIS_STATUS_SUCCESS;
    case OID_802_3_MULTICAST_LIST:
        if (Length % 6 != 0) {
            return NDIS_STATUS_INVALID_LENGTH;
        }
        if (Length > sizeof(A->Mcast)) {
            return NDIS_STATUS_MULTICAST_FULL;
        }
        TnCopy(A->Mcast, Buffer, Length);
        A->McastBytes = Length;
        *Read = Length;
        return NDIS_STATUS_SUCCESS;
    default:
        return NDIS_STATUS_NOT_SUPPORTED;
    }
}

static void TnWaitLate(void)
{
    for (;;) {
        ULONG late;

        KeWaitForSingleObject(&TnLateIdle, Executive, KernelMode, FALSE, NULL);
        NdisAcquireSpinLock(&TnSyncLock);
        late = TnLate;
        NdisReleaseSpinLock(&TnSyncLock);
        if (late == 0) {
            return;
        }
    }
}

static VOID TnUnload(PDRIVER_OBJECT DriverObject)
{
    LARGE_INTEGER wait;
    TN_TIMERS *timers;

    TnWaitLate();
    if (TnPreviousUnload != NULL) {
        TnPreviousUnload(DriverObject);
    }
    /* The wrapper can halt an adapter during its unload. */
    TnWaitLate();

    /* Give queued timer DPCs and late completion returns time to finish
       before releasing timer storage and returning from the driver. */
    wait.QuadPart = -10000 * (LONGLONG)50;
    (void)KeWaitForSingleObject(&TnUnloadPause, Executive, KernelMode, FALSE, &wait);
    NdisAcquireSpinLock(&TnSyncLock);
    timers = TnRetiredTimers;
    TnRetiredTimers = NULL;
    NdisReleaseSpinLock(&TnSyncLock);
    while (timers != NULL) {
        TN_TIMERS *next = timers->Next;

        NdisFreeMemory(timers, sizeof(*timers), 0);
        timers = next;
    }
    NdisFreeSpinLock(&TnSyncLock);
}

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    NDIS_MINIPORT_CHARACTERISTICS c;
    NDIS_STATUS st;

    NdisMInitializeWrapper(&TnWrapper, DriverObject, RegistryPath, NULL);
    if (TnWrapper == NULL) {
        return STATUS_UNSUCCESSFUL;
    }
    TnZero(&c, sizeof(c));
    c.MajorNdisVersion = 5;
    c.MinorNdisVersion = 0;
    c.CheckForHangHandler = TnCheckForHang;
    c.HaltHandler = TnHalt;
    c.InitializeHandler = TnInitialize;
    c.QueryInformationHandler = TnQuery;
    c.ResetHandler = TnReset;
    c.SendHandler = TnSend;
    c.SetInformationHandler = TnSet;
    c.TransferDataHandler = TnTransferData;
    NdisAllocateSpinLock(&TnSyncLock);
    KeInitializeEvent(&TnLateIdle, NotificationEvent, TRUE);
    KeInitializeEvent(&TnUnloadPause, NotificationEvent, FALSE);
    st = NdisMRegisterMiniport(TnWrapper, &c, sizeof(c));
    if (st != NDIS_STATUS_SUCCESS) {
        NdisFreeSpinLock(&TnSyncLock);
        NdisTerminateWrapper(TnWrapper, NULL);
        return STATUS_UNSUCCESSFUL;
    }
    TnPreviousUnload = DriverObject->DriverUnload;
    DriverObject->DriverUnload = TnUnload;
    return STATUS_SUCCESS;
}
