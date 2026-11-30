/*
 * rdcutnet.c - the CDC-ECM test miniport, rdcutnet.sys (design record
 * 0039, section 7; roadmap questions 721 to 726): an NDIS 5.0 serialized
 * Ethernet miniport with the WDM lower edge, written to read in QEMU the
 * path a USB miniport of the network pack takes: on Windows 2000's own
 * NDIS and USB stack as the control, and on rdc-winwdm's NDIS 5 miniport
 * host over this project's USB stack on Windows NT 3.1 to 4.0 and
 * Windows 95. A test member (src/test/README.md): never staged or shipped,
 * bound only to QEMU's usb-net.
 *
 * What it does (record 0039, section 7.2): finds the CDC-ECM function across
 * the device's configurations and selects it; reads the MAC address from
 * its string; keeps four bulk IN transfers in flight; sends one frame at a
 * time, with a zero-length packet after a frame of a whole number of
 * packets; keeps the interrupt IN armed for the link; answers the general
 * and Ethernet requests with the filters kept here; stops sending
 * transfers again when they fail, as when the device is pulled out.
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
#define TN_NOTIFY_BYTES 16
#define TN_MCAST_MAX    32
#define TN_LOOKAHEAD    (RDCUTN_FRAME_MAX - RDCUTN_FRAME_HEADER)
#define TN_WAIT_MS      5000

/* Where a context stands */
#define TN_IDLE         0   /* not sent */
#define TN_BUSY         1   /* with the bus driver */
#define TN_DONE         2   /* completed, queued for the timer */

struct TnAdapter;

typedef struct TnXfer {
    struct TnAdapter *A;
    struct TnXfer *NextDone;
    PIRP Irp;               /* the IRP with the bus driver, under the lock */
    int Held;               /* the halt handler is cancelling Irp, under the lock */
    PIRP Deferred;          /* completed while held: freed by the halt handler */
    int State;
    NTSTATUS Status;
    ULONG Length;           /* bytes moved */
    struct _URB_BULK_OR_INTERRUPT_TRANSFER Urb;
} TN_XFER;

typedef struct TnRx {
    TN_XFER X;
    UCHAR Data[TN_RX_BYTES];
} TN_RX;

typedef struct TnAdapter {
    NDIS_HANDLE Handle;
    PDEVICE_OBJECT Pdo, Fdo, Next;
    NDIS_SPIN_LOCK Lock;
    NDIS_MINIPORT_TIMER Timer;
    KEVENT Idle;            /* set when nothing is with the bus driver */
    LONG Outstanding;       /* under Lock */
    int Stopping;           /* under Lock */
    int TimerSet;           /* the timer set and its function not yet entered, under Lock */
    int TimerRunning;       /* the timer's function running, under Lock */
    KEVENT TimerIdle;       /* set when the timer is neither set nor running */
    TN_XFER *Done;          /* the queue for the timer, under Lock */

    RDCUTN_FUNC F;
    USBD_CONFIGURATION_HANDLE Config;
    USBD_PIPE_HANDLE NotifyPipe, InPipe, OutPipe;

    TN_RX Rx[TN_RX_COUNT];
    TN_RX *Indicating;      /* the frame NDIS is being given, for TransferData */
    TN_XFER Notify;
    UCHAR NotifyData[TN_NOTIFY_BYTES];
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
static const NDIS_PHYSICAL_ADDRESS TnHighest = NDIS_PHYSICAL_ADDRESS_CONST(-1, -1);
static const char TnVendor[] = "RDC USB Ethernet test miniport";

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

static NTSTATUS TnSyncDone(PDEVICE_OBJECT D, PIRP Irp, PVOID Context)
{
    UNREFERENCED_PARAMETER(D);
    UNREFERENCED_PARAMETER(Irp);
    KeSetEvent((PKEVENT)Context, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static NTSTATUS TnSync(TN_ADAPTER *A, PURB Urb)
{
    KEVENT ev;
    PIRP irp;
    PIO_STACK_LOCATION sp;
    NTSTATUS st;
    LARGE_INTEGER wait;

    irp = IoAllocateIrp(A->Next->StackSize, FALSE);
    if (irp == NULL) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    KeInitializeEvent(&ev, NotificationEvent, FALSE);
    irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    sp = IoGetNextIrpStackLocation(irp);
    sp->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    sp->Parameters.DeviceIoControl.IoControlCode = IOCTL_INTERNAL_USB_SUBMIT_URB;
    sp->Parameters.Others.Argument1 = Urb;
    IoSetCompletionRoutine(irp, TnSyncDone, &ev, TRUE, TRUE, TRUE);
    (void)IoCallDriver(A->Next, irp);
    wait.QuadPart = -10000 * (LONGLONG)TN_WAIT_MS;
    if (KeWaitForSingleObject(&ev, Executive, KernelMode, FALSE, &wait) == STATUS_TIMEOUT) {
        /* A request that never ends is cancelled and still waited for:
           the IRP is freed only once the bus driver has given it back. */
        IoCancelIrp(irp);
        KeWaitForSingleObject(&ev, Executive, KernelMode, FALSE, NULL);
    }
    st = irp->IoStatus.Status;
    if (NT_SUCCESS(st) && !USBD_SUCCESS(Urb->UrbHeader.Status)) {
        st = STATUS_UNSUCCESSFUL;
    }
    IoFreeIrp(irp);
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

    size = sizeof(struct _URB_SELECT_INTERFACE) - sizeof(USBD_INTERFACE_INFORMATION) + TN_IF_SIZE(2);
    si = (struct _URB_SELECT_INTERFACE *)TnAlloc(size);
    if (si == NULL) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    si->Hdr.Length = (USHORT)size;
    si->Hdr.Function = URB_FUNCTION_SELECT_INTERFACE;
    si->ConfigurationHandle = A->Config;
    si->Interface.Length = (USHORT)TN_IF_SIZE(2);
    si->Interface.InterfaceNumber = A->F.DataIf;
    si->Interface.AlternateSetting = A->F.DataAlt;
    TnPipeSizes(&si->Interface, 2);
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
    }
    return NDIS_STATUS_ADAPTER_NOT_FOUND;
}

/* ------------------------------------------------------------------ */
/* The transfers in flight                                              */
/* ------------------------------------------------------------------ */

static NTSTATUS TnXferDone(PDEVICE_OBJECT D, PIRP Irp, PVOID Context)
{
    TN_XFER *x = (TN_XFER *)Context;
    TN_ADAPTER *A = x->A;
    PIRP free = Irp;
    int arm;
    UNREFERENCED_PARAMETER(D);

    NdisAcquireSpinLock(&A->Lock);
    x->Status = Irp->IoStatus.Status;
    if (NT_SUCCESS(x->Status) && !USBD_SUCCESS(x->Urb.Hdr.Status)) {
        x->Status = STATUS_UNSUCCESSFUL;
    }
    x->Length = NT_SUCCESS(x->Status) ? x->Urb.TransferBufferLength : 0;
    x->Irp = NULL;
    x->State = TN_DONE;
    x->NextDone = A->Done;
    A->Done = x;
    if (x->Held) {
        /* The halt handler is passing this IRP to IoCancelIrp outside the
           lock: it frees the IRP once that call has returned. */
        x->Deferred = Irp;
        free = NULL;
    }
    arm = !A->TimerSet && !A->Stopping;
    if (arm) {
        A->TimerSet = 1;
        KeClearEvent(&A->TimerIdle);
    }
    NdisReleaseSpinLock(&A->Lock);
    if (free != NULL) {
        IoFreeIrp(free);
    }
    if (arm) {
        NdisMSetTimer(&A->Timer, 0);
    }
    /* Counted out last, under the lock: the halt handler frees the adapter
       only after it has seen the count at 0 and taken the lock itself. */
    NdisAcquireSpinLock(&A->Lock);
    if (--A->Outstanding == 0) {
        KeSetEvent(&A->Idle, IO_NO_INCREMENT, FALSE);
    }
    NdisReleaseSpinLock(&A->Lock);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

/* Sends one transfer on Pipe. 0 when it was not sent. */
static int TnSubmit(TN_ADAPTER *A, TN_XFER *X, USBD_PIPE_HANDLE Pipe, ULONG Flags, PVOID Buffer, ULONG Length)
{
    PIRP irp;
    PIO_STACK_LOCATION sp;

    irp = IoAllocateIrp(A->Next->StackSize, FALSE);
    if (irp == NULL) {
        return 0;
    }
    TnZero(&X->Urb, sizeof(X->Urb));
    X->Urb.Hdr.Length = sizeof(X->Urb);
    X->Urb.Hdr.Function = URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER;
    X->Urb.PipeHandle = Pipe;
    X->Urb.TransferFlags = Flags;
    X->Urb.TransferBuffer = Buffer;
    X->Urb.TransferBufferLength = Length;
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
    X->Irp = irp;
    X->State = TN_BUSY;
    if (A->Outstanding++ == 0) {
        KeClearEvent(&A->Idle);
    }
    NdisReleaseSpinLock(&A->Lock);
    (void)IoCallDriver(A->Next, irp);
    return 1;
}

static int TnSubmitRx(TN_ADAPTER *A, TN_RX *R)
{
    return TnSubmit(A, &R->X, A->InPipe, USBD_TRANSFER_DIRECTION_IN | USBD_SHORT_TRANSFER_OK, R->Data, TN_RX_BYTES);
}

static int TnSubmitNotify(TN_ADAPTER *A)
{
    return TnSubmit(A, &A->Notify, A->NotifyPipe, USBD_TRANSFER_DIRECTION_IN | USBD_SHORT_TRANSFER_OK, A->NotifyData, TN_NOTIFY_BYTES);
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
    if (A->TxWanted) {
        A->TxWanted = 0;
        NdisMSendResourcesAvailable(A->Handle);
    }
}

/* The timer's function: in NDIS's context for the miniport, at
   DISPATCH_LEVEL, serialized with its other handlers. */
static VOID TnTimer(PVOID S1, PVOID Context, PVOID S2, PVOID S3)
{
    TN_ADAPTER *A = (TN_ADAPTER *)Context;
    TN_XFER *list, *x, *rev = NULL;
    int indicated = 0, linked = 0, stopping;
    UNREFERENCED_PARAMETER(S1);
    UNREFERENCED_PARAMETER(S2);
    UNREFERENCED_PARAMETER(S3);

    NdisAcquireSpinLock(&A->Lock);
    list = A->Done;
    A->Done = NULL;
    A->TimerSet = 0;
    A->TimerRunning = 1;
    stopping = A->Stopping;
    NdisReleaseSpinLock(&A->Lock);
    /* in the order they completed */
    while (list != NULL) {
        x = list;
        list = x->NextDone;
        x->NextDone = rev;
        rev = x;
    }
    for (x = rev; x != NULL; x = list) {
        list = x->NextDone;
        x->State = TN_IDLE;
        if (x == &A->Tx) {
            if (!NT_SUCCESS(x->Status)) {
                TnSendDone(A, NDIS_STATUS_FAILURE);
            } else if (!A->TxZlp && RdcuTnNeedZlp(x->Length, A->F.BulkOutMax)) {
                /* The frame ends only at a short packet: send one of none. */
                A->TxZlp = 1;
                if (stopping || !TnSubmit(A, &A->Tx, A->OutPipe, USBD_TRANSFER_DIRECTION_OUT, A->TxData, 0)) {
                    TnSendDone(A, NDIS_STATUS_FAILURE);
                }
            } else {
                TnSendDone(A, NDIS_STATUS_SUCCESS);
            }
        } else if (x == &A->Notify) {
            if (NT_SUCCESS(x->Status)) {
                int n = RdcuTnNotify(A->NotifyData, x->Length, &A->Link);
                if (n == RDCUTN_N_LINK) {
                    NdisMIndicateStatus(A->Handle, A->Link.Connected ? NDIS_STATUS_MEDIA_CONNECT : NDIS_STATUS_MEDIA_DISCONNECT, NULL, 0);
                    linked = 1;
                }
                if (!stopping) {
                    (void)TnSubmitNotify(A);
                }
            }
        } else {
            TN_RX *r = (TN_RX *)x;
            if (NT_SUCCESS(x->Status)) {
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
                if (!stopping) {
                    (void)TnSubmitRx(A, r);
                }
            } else {
                /* A failed receive is not sent again: the device is gone or
                   its pipe is halted, and neither is recovered here. */
                A->RcvError++;
            }
        }
    }
    if (indicated) {
        NdisMEthIndicateReceiveComplete(A->Handle);
    }
    if (linked) {
        NdisMIndicateStatusComplete(A->Handle);
    }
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

static NDIS_STATUS TnInitialize(PNDIS_STATUS OpenError, PUINT Selected, PNDIS_MEDIUM Media, UINT MediaCount,
                                NDIS_HANDLE Handle, NDIS_HANDLE Wrapper)
{
    TN_ADAPTER *A;
    NDIS_STATUS st;
    UINT i;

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
    for (i = 0; i < TN_RX_COUNT; i++) {
        A->Rx[i].X.A = A;
    }
    A->Notify.A = A;
    A->Tx.A = A;

    NdisMGetDeviceProperty(Handle, &A->Pdo, &A->Fdo, &A->Next, NULL, NULL);
    if (A->Next == NULL) {
        st = NDIS_STATUS_ADAPTER_NOT_FOUND;
        goto fail;
    }
    NdisMSetAttributesEx(Handle, (NDIS_HANDLE)A, 0,
                         NDIS_ATTRIBUTE_IGNORE_PACKET_TIMEOUT | NDIS_ATTRIBUTE_IGNORE_REQUEST_TIMEOUT, NdisInterfaceInternal);
    NdisMInitializeTimer(&A->Timer, Handle, TnTimer, A);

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
    return NDIS_STATUS_SUCCESS;

halt:
    TnHalt((NDIS_HANDLE)A);
    return st;
fail:
    if (A->Config != NULL) {
        TnDeselect(A);
    }
    NdisFreeSpinLock(&A->Lock);
    NdisFreeMemory(A, sizeof(TN_ADAPTER), 0);
    return st;
}

static VOID TnHalt(NDIS_HANDLE Context)
{
    TN_ADAPTER *A = (TN_ADAPTER *)Context;
    BOOLEAN cancelled = FALSE;
    ULONG i;
    TN_XFER *all[TN_RX_COUNT + 2];
    PIRP irps[TN_RX_COUNT + 2];

    for (i = 0; i < TN_RX_COUNT; i++) {
        all[i] = &A->Rx[i].X;
    }
    all[TN_RX_COUNT] = &A->Notify;
    all[TN_RX_COUNT + 1] = &A->Tx;

    /* No transfer is sent again from here. Each one with the bus driver is
       held under the lock, so that its completion does not free it, and
       cancelled outside the lock, which a completion run inside IoCancelIrp
       takes. */
    NdisAcquireSpinLock(&A->Lock);
    A->Stopping = 1;
    for (i = 0; i < TN_RX_COUNT + 2; i++) {
        irps[i] = all[i]->Irp;
        if (irps[i] != NULL) {
            all[i]->Held = 1;
        }
    }
    NdisReleaseSpinLock(&A->Lock);
    for (i = 0; i < TN_RX_COUNT + 2; i++) {
        if (irps[i] != NULL) {
            IoCancelIrp(irps[i]);
        }
    }
    NdisAcquireSpinLock(&A->Lock);
    for (i = 0; i < TN_RX_COUNT + 2; i++) {
        irps[i] = NULL;
        if (all[i]->Held) {
            all[i]->Held = 0;
            irps[i] = all[i]->Deferred;
            all[i]->Deferred = NULL;
        }
    }
    NdisReleaseSpinLock(&A->Lock);
    for (i = 0; i < TN_RX_COUNT + 2; i++) {
        if (irps[i] != NULL) {
            IoFreeIrp(irps[i]);
        }
    }
    KeWaitForSingleObject(&A->Idle, Executive, KernelMode, FALSE, NULL);

    /* Nothing sets the timer now. A set timer that is cancelled will not
       run; one that is not cancelled is running or about to, and its
       function sets TimerIdle when it ends. */
    NdisMCancelTimer(&A->Timer, &cancelled);
    NdisAcquireSpinLock(&A->Lock);
    if (cancelled && A->TimerSet) {
        A->TimerSet = 0;
        if (!A->TimerRunning) {
            KeSetEvent(&A->TimerIdle, IO_NO_INCREMENT, FALSE);
        }
    }
    NdisReleaseSpinLock(&A->Lock);
    KeWaitForSingleObject(&A->TimerIdle, Executive, KernelMode, FALSE, NULL);

    if (A->TxPacket != NULL) {
        TnSendDone(A, NDIS_STATUS_FAILURE);
    }
    if (A->Config != NULL) {
        TnDeselect(A);
    }
    /* The last completion or timer function released the lock before this
       takes it: nothing touches the adapter after this. */
    NdisAcquireSpinLock(&A->Lock);
    NdisReleaseSpinLock(&A->Lock);
    NdisFreeSpinLock(&A->Lock);
    NdisFreeMemory(A, sizeof(TN_ADAPTER), 0);
}

static NDIS_STATUS TnReset(PBOOLEAN AddressingReset, NDIS_HANDLE Context)
{
    UNREFERENCED_PARAMETER(Context);
    *AddressingReset = FALSE;
    return NDIS_STATUS_SUCCESS;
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

    if (A->TxPacket != NULL) {
        /* One at a time: NDIS keeps the packet until it is told. */
        A->TxWanted = 1;
        return NDIS_STATUS_RESOURCES;
    }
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
    c.HaltHandler = TnHalt;
    c.InitializeHandler = TnInitialize;
    c.QueryInformationHandler = TnQuery;
    c.ResetHandler = TnReset;
    c.SendHandler = TnSend;
    c.SetInformationHandler = TnSet;
    c.TransferDataHandler = TnTransferData;
    st = NdisMRegisterMiniport(TnWrapper, &c, sizeof(c));
    if (st != NDIS_STATUS_SUCCESS) {
        NdisTerminateWrapper(TnWrapper, NULL);
        return STATUS_UNSUCCESSFUL;
    }
    return STATUS_SUCCESS;
}
