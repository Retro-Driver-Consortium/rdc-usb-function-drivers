/*
 * rdcuclaw.c - the kernel part of the adapter of the class-driver
 * contract's lower edge (src/include/rdcuclle.h) over the bus driver's URBs
 * (design record 0031, sections 4 and 10; roadmap task 1.4): every RdcuCl
 * operation sent down the device stack as URBs through
 * IOCTL_INTERNAL_USB_SUBMIT_URB and as the port requests, with every
 * decision about a request and its answer taken by the pure part
 * (rdcuclau.c, question 600). A WDM 1.0 file: it imports only what Windows
 * 98 first edition and Second Edition both export (scripts\imports,
 * rdcuclwk.imports; question 617).
 *
 * DRAFT, as rdcuclle.h is (draft 0.3). What it holds (record 0031, section
 * 10):
 *   - the kits' numbers that rdcuclau.h writes as numbers, each checked
 *     against the kit's own name at compile time (a negative array size
 *     where they differ), on the kit the build uses;
 *   - the function (RDCUCL_DEV): the lower device object, the descriptors,
 *     the configuration handle, each interface's alternate and pipe
 *     handles, one spin lock, the reset's gate, the deferred call that runs
 *     every completion;
 *   - the pipe (RDCUCL_PIPE): the pure part's RDCUCL_AU_PIPE, its handle,
 *     and one slot for each of its Transfers, an IRP of the driver's own
 *     memory and a URB, made at the open (question 612);
 *   - the waits: every request of an operation that may wait sent on an
 *     IRP of its own, in a block with its URB and a copy of its data, and
 *     waited for on an event; a control transfer's timeout the wait's,
 *     which then cancels the IRP (question 614). Every wait is bounded
 *     (record 0031, section 14): a request not ended by its time and a
 *     second after its cancel is left to the stack, which frees its block,
 *     and the function is then dead, sending nothing more (question 931);
 *     a drain's transfers not ended five seconds after its first abort are
 *     kept, completed RDCUCL_E_KEPT, their memory the stack's for the run
 *     (question 932);
 *   - draft 0.3's bus frame query, URB_FUNCTION_GET_CURRENT_FRAME_NUMBER
 *     sent and waited for, and an isochronous transfer's end with the
 *     frame the stack placed it at (record 0031, section 15);
 *   - the image's hold (record 0031, section 14, item 4; questions 930
 *     and 933, maintainers: "hold images"; question 977): a named device
 *     object of the front end's driver, made before the first request of
 *     the image's first bind and kept for the session.
 *   - the streams through the bus (record 0031, section 16): at the bind
 *     of a SuperSpeed function with a stream endpoint, GUID_USBD_INTERFACE_V1
 *     at 0x602, the capability's count (0x49104B) and the extension's
 *     QUERY (IOCTL_RDCU_STREAMS_EXT), streams only where all three answered;
 *     an open of DECLARE, URB_FUNCTION_OPEN_STATIC_STREAMS and READ per
 *     pipe, all or nothing; a stream's transfer on its own handle; an
 *     acknowledged pipe held after a cancel until its reset, its later
 *     transfers waiting unsent; the streams closed before a pipe closes.
 *
 * Locks: one spin lock a function, Lock, guards every pipe's state, its
 * slots and the function's lists; no call out (a core's Complete, a
 * reset entry, IoCallDriver, IoCancelIrp) is made with it held. AwList
 * guards the lists of functions and of pipes, by which a handle is checked
 * before it is read. A closed pipe's record stays, marked closed and with
 * no slot, until its function is unbound, so a closed handle is refused and
 * never names a pipe opened later, and an operation that found it open
 * before a close reads only that record.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <wdm.h>
#include <usbdi.h>
#include <usbioctl.h>
#if defined(NTDDI_VERSION)
/* WDK 7.1 (its builds name NTDDI_VERSION): the bus interface the layout of
   AW_USBDI_V1 is checked against; the Windows 2000 DDK has no such header */
#include <usbbusif.h>
#endif
#include "rdcuclaw.h"
#include "rdcuclau.h"
#include "rdcuclwh.h"  /* start probe */
#define RDCUMEM_NO_COPY
#define RDCUMEM_FILL
#include "rdcumem.h"
#if defined(RDCU_IOS_PERF) || (defined(RDCU_IOS_INSTRUMENT) && defined(RDCUCL_LOG_E9))
#include "rdcuiotr.h"
#endif

/* A test build alone (RDCUMS_PROBE, scripts/build-msfe.ps1 -Probe, which
   also sets RDCUCL_LOG_E9): a line for each URB of a pipe's transfer as it
   is sent, what IoCallDriver returned, its completion's IRP and URB
   status and length, and a transfer accepted and not sent (held, ended
   unsent, refused). Nothing of it is in an image built without it. */
#if defined(RDCUMS_PROBE)
#include "rdcuclut.h"
#define AW_P(f, a, b, c, d) RdcuClUtLog(RDCUCL_UT_INFO, "clawprobe: " f "\n", (unsigned long)(a), \
                                        (unsigned long)(b), (unsigned long)(c), (unsigned long)(d))
#else
#define AW_P(f, a, b, c, d) ((void)0)
#endif

/* ------------------------------------------------------------------ */
/* The kits' numbers (record 0031, sections 1 and 4)                   */
/* ------------------------------------------------------------------ */

#define AW_SAME(name, kit, ours) \
    typedef char AwSame_##name[((ULONG)(kit) == (ULONG)(ours)) ? 1 : -1]

AW_SAME(FnSelCfg, URB_FUNCTION_SELECT_CONFIGURATION, RDCUCL_AU_FN_SELECT_CONFIGURATION);
AW_SAME(FnSelIf, URB_FUNCTION_SELECT_INTERFACE, RDCUCL_AU_FN_SELECT_INTERFACE);
AW_SAME(FnAbort, URB_FUNCTION_ABORT_PIPE, RDCUCL_AU_FN_ABORT_PIPE);
AW_SAME(FnFrame, URB_FUNCTION_GET_CURRENT_FRAME_NUMBER, RDCUCL_AU_FN_GET_CURRENT_FRAME_NUMBER);
AW_SAME(FnCtl, URB_FUNCTION_CONTROL_TRANSFER, RDCUCL_AU_FN_CONTROL_TRANSFER);
AW_SAME(FnBulk, URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, RDCUCL_AU_FN_BULK_OR_INTERRUPT);
AW_SAME(FnIso, URB_FUNCTION_ISOCH_TRANSFER, RDCUCL_AU_FN_ISOCH_TRANSFER);
AW_SAME(FnGdDev, URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE, RDCUCL_AU_FN_GET_DESCRIPTOR_DEVICE);
AW_SAME(FnSdDev, URB_FUNCTION_SET_DESCRIPTOR_TO_DEVICE, RDCUCL_AU_FN_SET_DESCRIPTOR_DEVICE);
AW_SAME(FnSfDev, URB_FUNCTION_SET_FEATURE_TO_DEVICE, RDCUCL_AU_FN_SET_FEATURE_DEVICE);
AW_SAME(FnSfIf, URB_FUNCTION_SET_FEATURE_TO_INTERFACE, RDCUCL_AU_FN_SET_FEATURE_INTERFACE);
AW_SAME(FnSfEp, URB_FUNCTION_SET_FEATURE_TO_ENDPOINT, RDCUCL_AU_FN_SET_FEATURE_ENDPOINT);
AW_SAME(FnCfDev, URB_FUNCTION_CLEAR_FEATURE_TO_DEVICE, RDCUCL_AU_FN_CLEAR_FEATURE_DEVICE);
AW_SAME(FnCfIf, URB_FUNCTION_CLEAR_FEATURE_TO_INTERFACE, RDCUCL_AU_FN_CLEAR_FEATURE_INTERFACE);
AW_SAME(FnCfEp, URB_FUNCTION_CLEAR_FEATURE_TO_ENDPOINT, RDCUCL_AU_FN_CLEAR_FEATURE_ENDPOINT);
AW_SAME(FnGsDev, URB_FUNCTION_GET_STATUS_FROM_DEVICE, RDCUCL_AU_FN_GET_STATUS_DEVICE);
AW_SAME(FnGsIf, URB_FUNCTION_GET_STATUS_FROM_INTERFACE, RDCUCL_AU_FN_GET_STATUS_INTERFACE);
AW_SAME(FnGsEp, URB_FUNCTION_GET_STATUS_FROM_ENDPOINT, RDCUCL_AU_FN_GET_STATUS_ENDPOINT);
AW_SAME(FnVDev, URB_FUNCTION_VENDOR_DEVICE, RDCUCL_AU_FN_VENDOR_DEVICE);
AW_SAME(FnVIf, URB_FUNCTION_VENDOR_INTERFACE, RDCUCL_AU_FN_VENDOR_INTERFACE);
AW_SAME(FnVEp, URB_FUNCTION_VENDOR_ENDPOINT, RDCUCL_AU_FN_VENDOR_ENDPOINT);
AW_SAME(FnCDev, URB_FUNCTION_CLASS_DEVICE, RDCUCL_AU_FN_CLASS_DEVICE);
AW_SAME(FnCIf, URB_FUNCTION_CLASS_INTERFACE, RDCUCL_AU_FN_CLASS_INTERFACE);
AW_SAME(FnCEp, URB_FUNCTION_CLASS_ENDPOINT, RDCUCL_AU_FN_CLASS_ENDPOINT);
AW_SAME(FnReset, URB_FUNCTION_RESET_PIPE, RDCUCL_AU_FN_RESET_PIPE);
AW_SAME(FnCOth, URB_FUNCTION_CLASS_OTHER, RDCUCL_AU_FN_CLASS_OTHER);
AW_SAME(FnVOth, URB_FUNCTION_VENDOR_OTHER, RDCUCL_AU_FN_VENDOR_OTHER);
AW_SAME(FnGsOth, URB_FUNCTION_GET_STATUS_FROM_OTHER, RDCUCL_AU_FN_GET_STATUS_OTHER);
AW_SAME(FnCfOth, URB_FUNCTION_CLEAR_FEATURE_TO_OTHER, RDCUCL_AU_FN_CLEAR_FEATURE_OTHER);
AW_SAME(FnSfOth, URB_FUNCTION_SET_FEATURE_TO_OTHER, RDCUCL_AU_FN_SET_FEATURE_OTHER);
AW_SAME(FnGdEp, URB_FUNCTION_GET_DESCRIPTOR_FROM_ENDPOINT, RDCUCL_AU_FN_GET_DESCRIPTOR_ENDPOINT);
AW_SAME(FnSdEp, URB_FUNCTION_SET_DESCRIPTOR_TO_ENDPOINT, RDCUCL_AU_FN_SET_DESCRIPTOR_ENDPOINT);
AW_SAME(FnGCfg, URB_FUNCTION_GET_CONFIGURATION, RDCUCL_AU_FN_GET_CONFIGURATION);
AW_SAME(FnGIf, URB_FUNCTION_GET_INTERFACE, RDCUCL_AU_FN_GET_INTERFACE);
AW_SAME(FnGdIf, URB_FUNCTION_GET_DESCRIPTOR_FROM_INTERFACE, RDCUCL_AU_FN_GET_DESCRIPTOR_INTERFACE);
AW_SAME(FnSdIf, URB_FUNCTION_SET_DESCRIPTOR_TO_INTERFACE, RDCUCL_AU_FN_SET_DESCRIPTOR_INTERFACE);
#ifdef URB_FUNCTION_OPEN_STATIC_STREAMS
AW_SAME(FnOpenStreams, URB_FUNCTION_OPEN_STATIC_STREAMS, RDCUCL_AU_FN_OPEN_STATIC_STREAMS);
AW_SAME(FnCloseStreams, URB_FUNCTION_CLOSE_STATIC_STREAMS, RDCUCL_AU_FN_CLOSE_STATIC_STREAMS);
#endif

AW_SAME(TfIn, USBD_TRANSFER_DIRECTION_IN, RDCUCL_AU_TF_IN);
AW_SAME(TfShort, USBD_SHORT_TRANSFER_OK, RDCUCL_AU_TF_SHORT_OK);
AW_SAME(TfAsap, USBD_START_ISO_TRANSFER_ASAP, RDCUCL_AU_TF_ASAP);

/* The control transfer's default pipe (question 614): WDK 7.1 names the
   flag (usb.h 273); the Windows 2000 DDK, like 98's, does not. */
#define AW_TF_DEFAULT_PIPE      0x00000008UL
#ifdef USBD_DEFAULT_PIPE_TRANSFER
AW_SAME(TfDefault, USBD_DEFAULT_PIPE_TRANSFER, AW_TF_DEFAULT_PIPE);
#endif

AW_SAME(UsSuccess, USBD_STATUS_SUCCESS, RDCUCL_AU_US_SUCCESS);
AW_SAME(UsPending, USBD_STATUS_PENDING, RDCUCL_AU_US_PENDING);
AW_SAME(UsStall, USBD_STATUS_STALL_PID, RDCUCL_AU_US_STALL_PID);
AW_SAME(UsNotResp, USBD_STATUS_DEV_NOT_RESPONDING, RDCUCL_AU_US_DEV_NOT_RESPONDING);
AW_SAME(UsOverrun, USBD_STATUS_DATA_OVERRUN, RDCUCL_AU_US_DATA_OVERRUN);
AW_SAME(UsUnderrun, USBD_STATUS_DATA_UNDERRUN, RDCUCL_AU_US_DATA_UNDERRUN);
AW_SAME(UsHalted, USBD_STATUS_ENDPOINT_HALTED, RDCUCL_AU_US_ENDPOINT_HALTED);
AW_SAME(UsUrbFn, USBD_STATUS_INVALID_URB_FUNCTION, RDCUCL_AU_US_INVALID_URB_FUNCTION);
AW_SAME(UsParam, USBD_STATUS_INVALID_PARAMETER, RDCUCL_AU_US_INVALID_PARAMETER);
AW_SAME(UsBusy, USBD_STATUS_ERROR_BUSY, RDCUCL_AU_US_ERROR_BUSY);
AW_SAME(UsPipe, USBD_STATUS_INVALID_PIPE_HANDLE, RDCUCL_AU_US_INVALID_PIPE_HANDLE);
AW_SAME(UsNoBw, USBD_STATUS_NO_BANDWIDTH, RDCUCL_AU_US_NO_BANDWIDTH);
AW_SAME(UsShort, USBD_STATUS_ERROR_SHORT_TRANSFER, RDCUCL_AU_US_ERROR_SHORT_TRANSFER);
AW_SAME(UsBadFrame, USBD_STATUS_BAD_START_FRAME, RDCUCL_AU_US_BAD_START_FRAME);
AW_SAME(UsIsoFailed, USBD_STATUS_ISOCH_REQUEST_FAILED, RDCUCL_AU_US_ISOCH_REQUEST_FAILED);
#ifdef USBD_STATUS_NO_MEMORY
AW_SAME(UsNoMem, USBD_STATUS_NO_MEMORY, RDCUCL_AU_US_NO_MEMORY);
#endif
/* WDK 7.1's codes, named only in its header; there CANCELED has its error
   state, in the Windows 2000 and 98 DDKs it has none and CANCELING beside
   it (record 0031, section 1) */
#ifdef USBD_STATUS_DEVICE_GONE
AW_SAME(UsBabble, USBD_STATUS_BABBLE_DETECTED, RDCUCL_AU_US_BABBLE_DETECTED);
AW_SAME(UsNotSup, USBD_STATUS_NOT_SUPPORTED, RDCUCL_AU_US_NOT_SUPPORTED);
AW_SAME(UsRes, USBD_STATUS_INSUFFICIENT_RESOURCES, RDCUCL_AU_US_INSUFFICIENT_RESOURCES);
AW_SAME(UsTimeout, USBD_STATUS_TIMEOUT, RDCUCL_AU_US_TIMEOUT);
AW_SAME(UsGone, USBD_STATUS_DEVICE_GONE, RDCUCL_AU_US_DEVICE_GONE);
AW_SAME(UsCanceled, USBD_STATUS_CANCELED, RDCUCL_AU_US_CANCELED);
AW_SAME(UsIsoNa, USBD_STATUS_ISO_NOT_ACCESSED_BY_HW, RDCUCL_AU_US_ISO_NOT_ACCESSED);
#else
AW_SAME(UsCanceled98, USBD_STATUS_CANCELED, RDCUCL_AU_US_CANCELED_98);
AW_SAME(UsCanceling98, USBD_STATUS_CANCELING, RDCUCL_AU_US_CANCELING_98);
#endif

AW_SAME(NtBusy, STATUS_DEVICE_BUSY, RDCUCL_AU_NT_DEVICE_BUSY);
AW_SAME(NtUnsucc, STATUS_UNSUCCESSFUL, RDCUCL_AU_NT_UNSUCCESSFUL);
AW_SAME(NtParam, STATUS_INVALID_PARAMETER, RDCUCL_AU_NT_INVALID_PARAMETER);
AW_SAME(NtNoDev, STATUS_NO_SUCH_DEVICE, RDCUCL_AU_NT_NO_SUCH_DEVICE);
AW_SAME(NtBadReq, STATUS_INVALID_DEVICE_REQUEST, RDCUCL_AU_NT_INVALID_DEVICE_REQUEST);
AW_SAME(NtDelete, STATUS_DELETE_PENDING, RDCUCL_AU_NT_DELETE_PENDING);
AW_SAME(NtNoRes, STATUS_INSUFFICIENT_RESOURCES, RDCUCL_AU_NT_INSUFFICIENT_RESOURCES);
AW_SAME(NtNotConn, STATUS_DEVICE_NOT_CONNECTED, RDCUCL_AU_NT_DEVICE_NOT_CONNECTED);
AW_SAME(NtIoTimeout, STATUS_IO_TIMEOUT, RDCUCL_AU_NT_IO_TIMEOUT);
AW_SAME(NtNotSup, STATUS_NOT_SUPPORTED, RDCUCL_AU_NT_NOT_SUPPORTED);
AW_SAME(NtCancelled, STATUS_CANCELLED, RDCUCL_AU_NT_CANCELLED);
AW_SAME(NtRemoved, STATUS_DEVICE_REMOVED, RDCUCL_AU_NT_DEVICE_REMOVED);

/* The bus's USBDI interface, version 1, for the speed (record 0031,
   question 603): the layout of WDK 7.1's USB_BUS_INTERFACE_USBDI_V1
   (inc/ddk/usbbusif.h 290-310), which the Windows 2000 DDK does not have;
   where the kit has it, its offsets are checked against the kit's. */
typedef BOOLEAN (__stdcall *AW_IS_HIGH_SPEED)(PVOID bus);
typedef struct AwUsbdiV1 {
    USHORT                  Size;
    USHORT                  Version;
    PVOID                   BusContext;
    PINTERFACE_REFERENCE    InterfaceReference;
    PINTERFACE_DEREFERENCE  InterfaceDereference;
    PVOID                   GetUSBDIVersion;
    PVOID                   QueryBusTime;
    PVOID                   SubmitIsoOutUrb;
    PVOID                   QueryBusInformation;
    AW_IS_HIGH_SPEED        IsDeviceHighSpeed;
} AW_USBDI_V1;
#define AW_USBDI_VERSION_1      1
#ifdef USB_BUSIF_USBDI_VERSION_1
AW_SAME(UsbdiV1, USB_BUSIF_USBDI_VERSION_1, AW_USBDI_VERSION_1);
AW_SAME(UsbdiV1Size, sizeof(USB_BUS_INTERFACE_USBDI_V1), sizeof(AW_USBDI_V1));
AW_SAME(UsbdiV1Fn, FIELD_OFFSET(USB_BUS_INTERFACE_USBDI_V1, IsDeviceHighSpeed),
        FIELD_OFFSET(AW_USBDI_V1, IsDeviceHighSpeed));
AW_SAME(UsbdiV1Deref, FIELD_OFFSET(USB_BUS_INTERFACE_USBDI_V1, InterfaceDereference),
        FIELD_OFFSET(AW_USBDI_V1, InterfaceDereference));
#endif
/* USB_BUS_INTERFACE_USBDI_GUID, usbbusif.h 257-259 */
static const GUID AwUsbdiGuid = {
    0xb1a96a13, 0x3de0, 0x4574, { 0x9b, 0x01, 0xc0, 0x8f, 0xea, 0xb3, 0x18, 0xd6 }
};

/* ------------------------------------------------------------------ */
/* The layouts of the streams through the bus (record 0031, section   */
/* 16.2): in no kit read, so declared here and held to rdcuclau.h's    */
/* numbers for the build's width                                      */
/* ------------------------------------------------------------------ */

#define AW_W(n32, n64)          (sizeof(PVOID) == 8 ? (n64) : (n32))

/* GUID_USBD_INTERFACE_V1 at the client contract 0x602: the INTERFACE
   header, the client's fields, the bus's context and six routines
   (rdc-usb-windows record 0011, section 3.1; xHCI98's static reading).
   Only Unregister is called here. */
typedef VOID (__stdcall *AW_V1_UNREGISTER)(PVOID bus);
typedef struct AwV1 {
    USHORT                  Size;
    USHORT                  Version;
    PVOID                   Context;
    PINTERFACE_REFERENCE    InterfaceReference;
    PINTERFACE_DEREFERENCE  InterfaceDereference;
    ULONG                   ClientContract;
    PVOID                   BusHandleContext;
    PVOID                   ClientDeviceObject;
    ULONG                   ClientPoolTag;
    PVOID                   ClientHandle;
    ULONG                   VerifierOn;
    ULONG                   Verifier[5];
    PVOID                   Reserved;
    AW_V1_UNREGISTER        Unregister;
    PVOID                   UrbAllocate;
    PVOID                   IsochUrbAllocate;
    PVOID                   SelectConfigUrbAllocateAndBuild;
    PVOID                   SelectInterfaceUrbAllocateAndBuild;
    PVOID                   UrbFree;
} AW_V1;
AW_SAME(V1Size, sizeof(AW_V1), AW_W(RDCUCL_AU_V1_BYTES_32, RDCUCL_AU_V1_BYTES_64));
AW_SAME(V1Contract, FIELD_OFFSET(AW_V1, ClientContract), AW_W(RDCUCL_AU_V1_AT_CONTRACT_32, RDCUCL_AU_V1_AT_CONTRACT_64));
AW_SAME(V1BusCtx, FIELD_OFFSET(AW_V1, BusHandleContext), AW_W(RDCUCL_AU_V1_AT_BUSCTX_32, RDCUCL_AU_V1_AT_BUSCTX_64));
AW_SAME(V1Device, FIELD_OFFSET(AW_V1, ClientDeviceObject), AW_W(RDCUCL_AU_V1_AT_DEVICE_32, RDCUCL_AU_V1_AT_DEVICE_64));
AW_SAME(V1Tag, FIELD_OFFSET(AW_V1, ClientPoolTag), AW_W(RDCUCL_AU_V1_AT_TAG_32, RDCUCL_AU_V1_AT_TAG_64));
AW_SAME(V1Handle, FIELD_OFFSET(AW_V1, ClientHandle), AW_W(RDCUCL_AU_V1_AT_HANDLE_32, RDCUCL_AU_V1_AT_HANDLE_64));
AW_SAME(V1Unreg, FIELD_OFFSET(AW_V1, Unregister), AW_W(RDCUCL_AU_V1_AT_UNREGISTER_32, RDCUCL_AU_V1_AT_UNREGISTER_64));

/* The capability request's block (0x49104B, Argument1). */
typedef struct AwCapBlock {
    USHORT                  Version;
    USHORT                  Size;
    PVOID                   Context;
    UCHAR                   CapabilityType[16];
    ULONG                   OutputLength;
    ULONG                   ResultLength;
} AW_CAP_BLOCK;
AW_SAME(CapSize, sizeof(AW_CAP_BLOCK), AW_W(RDCUCL_AU_CAP_BYTES_32, RDCUCL_AU_CAP_BYTES_64));
AW_SAME(CapCtx, FIELD_OFFSET(AW_CAP_BLOCK, Context), AW_W(RDCUCL_AU_CAP_AT_CONTEXT_32, RDCUCL_AU_CAP_AT_CONTEXT_64));
AW_SAME(CapGuid, FIELD_OFFSET(AW_CAP_BLOCK, CapabilityType), AW_W(RDCUCL_AU_CAP_AT_GUID_32, RDCUCL_AU_CAP_AT_GUID_64));
AW_SAME(CapOut, FIELD_OFFSET(AW_CAP_BLOCK, OutputLength), AW_W(RDCUCL_AU_CAP_AT_OUTLEN_32, RDCUCL_AU_CAP_AT_OUTLEN_64));
AW_SAME(CapRes, FIELD_OFFSET(AW_CAP_BLOCK, ResultLength), AW_W(RDCUCL_AU_CAP_AT_RESULT_32, RDCUCL_AU_CAP_AT_RESULT_64));

/* USBD_STREAM_INFORMATION and struct _URB_OPEN_STATIC_STREAMS, as the
   Windows 8 kit's usb.h has them (record 0011, section 3.1). */
typedef struct AwStreamInfo {
    USBD_PIPE_HANDLE        PipeHandle;
    ULONG                   StreamID;
    ULONG                   MaximumTransferSize;
    ULONG                   PipeFlags;
} AW_STREAM_INFO;
typedef struct AwUrbOpenStreams {
    struct _URB_HEADER      Hdr;
    USBD_PIPE_HANDLE        PipeHandle;
    ULONG                   NumberOfStreams;
    USHORT                  StreamInfoVersion;
    USHORT                  StreamInfoSize;
    AW_STREAM_INFO         *Streams;
} AW_URB_OPEN_STREAMS;
AW_SAME(OpenSize, sizeof(AW_URB_OPEN_STREAMS), AW_W(RDCUCL_AU_OPEN_BYTES_32, RDCUCL_AU_OPEN_BYTES_64));
AW_SAME(OpenPipe, FIELD_OFFSET(AW_URB_OPEN_STREAMS, PipeHandle), AW_W(RDCUCL_AU_OPEN_AT_PIPE_32, RDCUCL_AU_OPEN_AT_PIPE_64));
AW_SAME(OpenCount, FIELD_OFFSET(AW_URB_OPEN_STREAMS, NumberOfStreams), AW_W(RDCUCL_AU_OPEN_AT_COUNT_32, RDCUCL_AU_OPEN_AT_COUNT_64));
AW_SAME(OpenStreams, FIELD_OFFSET(AW_URB_OPEN_STREAMS, Streams), AW_W(RDCUCL_AU_OPEN_AT_STREAMS_32, RDCUCL_AU_OPEN_AT_STREAMS_64));
AW_SAME(SinfoSize, sizeof(AW_STREAM_INFO), AW_W(RDCUCL_AU_SINFO_BYTES_32, RDCUCL_AU_SINFO_BYTES_64));
AW_SAME(SinfoId, FIELD_OFFSET(AW_STREAM_INFO, StreamID), AW_W(RDCUCL_AU_SINFO_AT_ID_32, RDCUCL_AU_SINFO_AT_ID_64));
/* a pipe's handles of its streams, RdcuClPipe.Stream, hold the most the
   bus grants */
AW_SAME(StreamsMax, RDCUCL_AU_WS_MAX, 31);

/* GUID_USBD_INTERFACE_V1 and GUID_USB_CAPABILITY_STATIC_STREAMS (record
   0011, section 3.1) */
static const GUID AwV1Guid = {
    0xdeee98ea, 0xc0a1, 0x42c3, { 0x97, 0x38, 0xa0, 0x46, 0x06, 0xc8, 0x4e, 0x93 }
};
static const GUID AwCapStreamsGuid = {
    0x09051e1f, 0x0dc9, 0x4e6b, { 0x8b, 0x12, 0x96, 0x0c, 0xbd, 0x81, 0xaa, 0x8f }
};

/* ------------------------------------------------------------------ */
/* Objects                                                            */
/* ------------------------------------------------------------------ */

#define AW_TAG              0x776C6352UL    /* 'Rclw' */
#define AW_DEV_MAGIC        0x44774C43UL
#define AW_PIPE_MAGIC       0x50774C43UL
#define AW_IF_MAX           32UL            /* interfaces in a function's set */
#define AW_IDLE_DRAINED     1U
#define AW_IDLE_PROGRESS    2U

#define AW_DRAIN_SLICE_MS   50L             /* an abort sent again this often while a drain waits */
#define AW_REQ_MS           5000UL          /* a request sent with no time of the core's (question 931) */
#define AW_CANCEL_MS        1000UL          /* the wait for a request's end after its cancel */
#define AW_DRAIN_MS         5000UL          /* a drain's bound: a transfer not ended by then is kept (question 932) */
#define AW_ISO_PACKETS_MAX  1024UL          /* MaxPackets a core may state */
#define AW_FRAME_MS         1000UL          /* the bound of the frame query's wait */

/* A slot's state, guarded by the function's Lock. */
#define AW_S_FREE           0
#define AW_S_BUSY           1               /* its transfer is the layer below's */
#define AW_S_QUEUED         2               /* its IRP ended; ready for retirement */
#define AW_S_KEPT           3               /* still owned below at the drain deadline */
#define AW_S_HELD           4               /* accepted on a held pipe, not sent (record 0031, section 16.5) */
#define AW_S_RETURNED       5               /* a provisional handback queued or delivered */

#define AW_PH_DATA          0
#define AW_PH_ZLP           1

typedef struct AwSlot AW_SLOT;
struct AwSlot {
    struct RdcuClPipe  *Pipe;
    RDCUCL_XFER        *Xfer;
    PIRP                Irp;            /* the driver's own memory, IoSizeOfIrp(StackSize) */
    PURB                Urb;
    AW_SLOT            *Next;           /* the free list, or the function's done list */
    ULONG               Gen;            /* its submission, as Xfer->Lower[1] */
#ifdef RDCU_IOS_PERF
    RDCU_IOT_ROUTE     *TraceRoute;
    RDCU_IOTICK         TraceSent, TraceIrp;
    UCHAR               TraceData, TraceKind;
    RDCU_IOTICK        *TraceStatusIrp;
#endif
    ULONG               DataActual;     /* the data URB's bytes, while the zero-length packet runs */
    UCHAR               State;          /* AW_S_* */
    UCHAR               Phase;          /* AW_PH_* */
    UCHAR               Zlp;            /* a zero-length packet follows the data */
    UCHAR               InSubmit;       /* a send runs: the sender's hold on the IRP */
    UCHAR               Ended;          /* the IRP has completed, not yet taken */
    UCHAR               CancelAsked;    /* RdcuClXferCancel asked for it */
    UCHAR               Cancelling;     /* cancels holding the IRP in IoCancelIrp */
    UCHAR               KeepReady;      /* provisional callback has returned */
    UCHAR               NotSent;        /* ended with no request sent: a held transfer cancelled */
};

struct RdcuClPipe {
    ULONG               Magic;
    RDCUCL_DEV         *Dev;
    RDCUCL_PIPE        *Next;           /* the function's open pipes */
    RDCUCL_PIPE        *Live;           /* every open pipe, under AwList */
    RDCUCL_AU_PIPE      Au;             /* the pure part's view, guarded by Lock */
    USBD_PIPE_HANDLE    Handle;
    ULONG               Interface;
    UCHAR               Address;
    UCHAR               Closing;        /* marked by AwCloseAll */
    UCHAR               Drained;        /* drained by AwCloseAll */
    UCHAR               IdleWait;       /* a drain waits on Idle */
    UCHAR               Kept;           /* this pipe was kept and cannot take more transfers */
    UCHAR               Acked;          /* its streams' READ acknowledged it (record 0031, section 16.7) */
    UCHAR               AckHeld;        /* acknowledged and held after a cancel until a reset (16.5) */
    UCHAR               Reserved;
#ifdef RDCUAU_START_TRACE
    UCHAR               IsoTraceSamples; /* only the function's DPC writes it */
#endif
    ULONG               EpStreams;      /* the endpoint's streams, from its companion */
    USBD_PIPE_HANDLE    Stream[31];     /* stream id n's handle at n - 1, while Au.Streams is n or more */
    AW_SLOT            *HeldHead;       /* transfers accepted on a held pipe, in their order */
    AW_SLOT            *HeldTail;
    ULONG               Pending;        /* accepted, Complete not yet returned */
    ULONG               Holds;          /* cancels holding one of its IRPs */
    KEVENT              Idle;
    AW_SLOT            *Free;
    AW_SLOT            *Slots;
    ULONG               SlotCount;
    ULONG               UrbSize;
};

/* One interface of the set: its alternate and the pipe handles the last
   select answered, each with its endpoint address. */
typedef struct AwIf {
    ULONG               Number;
    ULONG               Alt;
    ULONG               Count;
    UCHAR               Address[32];
    USBD_PIPE_HANDLE    Handle[32];
} AW_IF;

#define AW_RESET_NONE       0UL
#define AW_RESET_BEGIN      1UL
#define AW_RESET_CLOSE      2UL
#define AW_RESET_RESTORE    3UL
#define AW_RESET_END        4UL

/* A DPC run retires the slots answered before it began and at most this
   many answered while it runs; then it pauses 1 ms (record 0089,
   section 17). */
#define AW_DPC_LATE         32UL


struct RdcuClDev {
    ULONG               Magic;          /* set once bound; a reservation has none */
    RDCUCL_DEV         *Next;           /* every function bound or being bound, under AwList */
    PDEVICE_OBJECT      Lower;
    CCHAR               StackSize;
    KSPIN_LOCK          Lock;
    KDPC                Dpc;            /* runs the done list */
    KEVENT              DpcIdle;
    KTIMER              DpcTimer;       /* resumes a run that used its budget */
    AW_SLOT            *DoneHead;
    AW_SLOT            *DoneTail;
    ULONG               DoneCount;      /* slots on the done list */
    BOOLEAN             DpcBusy;
    BOOLEAN             DpcWait;
#if RDCU_AW_INLINE_RETIRE
    BOOLEAN             InlineRetire;
    ULONG               InlineRun;
#endif
    BOOLEAN             DpcPaused;      /* DpcTimer owns the next run */
    BOOLEAN             InEntry;        /* the function's reset entry runs */
    BOOLEAN             Dead;           /* a request or transfer the stack did not end in time:
                                           nothing more is sent (question 931) */
    volatile BOOLEAN    StallWaits;      /* bound the waits without a kernel timer */
    BOOLEAN             Handoff;        /* lower stack reserved for the resident owner */
    ULONG               Requests;       /* synchronous requests admitted under Lock */
    ULONG               KeptSlots;      /* retained slots, including callbacks still running */
    BOOLEAN             Unbound;        /* the unbind handed final freeing to the DPC */
    void              (*KeepRelease)(PVOID);
    PVOID               KeepContext;
    ULONG               Phase;          /* AW_RESET_* */
    ULONG               Gen;
    RDCUCL_PIPE        *Pipes;
    RDCUCL_PIPE        *Closed;         /* closed pipes' records, freed at the unbind */
    const RDCUCL_AW_RESET_OPS *ResetOps;
    PVOID               ResetCtx;
    ULONG               Speed;
    BOOLEAN             Streams;        /* V1, the capability's count and the extension answered (16.3) */
    UCHAR               Reserved3[3];
    ULONG               BusStreams;     /* the capability's count */
    ULONG               MaxTransfer;    /* selected size for this function */
    ULONG               HcFlags;        /* RDCUCL_STREAMS_HC_FLAGGED from the extension's QUERY */
    PVOID               V1Bus;          /* V1's BusHandleContext; NULL with no V1 */
    AW_V1_UNREGISTER    V1Unregister;
    UCHAR               Device[18];
    UCHAR               Reserved2[2];
    UCHAR              *Config;
    ULONG               ConfigLength;
    USBD_CONFIGURATION_HANDLE ConfigHandle;
    ULONG               Mask[8];
    ULONG               First;
    ULONG               IfCount;
    AW_IF               If[AW_IF_MAX];
};

static RDCUCL_DEV *AwDevs;
static RDCUCL_PIPE *AwPipes;
static KSPIN_LOCK AwList;       /* zero: the state KeInitializeSpinLock gives */

/* The gate's kinds (record 0008, section 3.8, as the seam adapter had them):
   QUIESCE, a function's own cancel and close from its begin entry; RESTORE,
   the restore's operations from its restore entry; OTHER, the rest. */
#define AW_G_QUIESCE        1UL
#define AW_G_RESTORE        2UL
#define AW_G_OTHER          3UL

/* ------------------------------------------------------------------ */
/* Small helpers                                                      */
/* ------------------------------------------------------------------ */

static void AwZero(PVOID p, ULONG n)
{
    RdcuMemFill(p, 0, n);
}

static void AwCopy(PVOID dst, const VOID *src, ULONG n)
{
    UCHAR *d = (UCHAR *)dst;
    const UCHAR *s = (const UCHAR *)src;

    while (n-- != 0) {
        *d++ = *s++;
    }
}

static PVOID AwAlloc(ULONG n)
{
    PVOID p = ExAllocatePoolWithTag(NonPagedPool, n, AW_TAG);

    if (p != NULL) {
        AwZero(p, n);
    }
    return p;
}

/* A handle is valid while it is on its list; it is found there before
   anything of it is read. */
static BOOLEAN AwDevValid(const RDCUCL_DEV *dev)
{
    const RDCUCL_DEV *f;
    KIRQL irql;
    BOOLEAN ok = FALSE;

    KeAcquireSpinLock(&AwList, &irql);
    for (f = AwDevs; f != NULL; f = f->Next) {
        if (f == dev) {
            ok = (BOOLEAN)(f->Magic == AW_DEV_MAGIC);
            break;
        }
    }
    KeReleaseSpinLock(&AwList, irql);
    return ok;
}

static BOOLEAN AwPipeValid(const RDCUCL_PIPE *pipe)
{
    const RDCUCL_PIPE *q;
    KIRQL irql;

    KeAcquireSpinLock(&AwList, &irql);
    for (q = AwPipes; q != NULL && q != pipe; q = q->Live) {
    }
    KeReleaseSpinLock(&AwList, irql);
    /* a closed record is refused; one closed after this reading is still
       a record, and the operation meets its closed state under Lock */
    return (BOOLEAN)(q != NULL && q->Au.State != RDCUCL_AU_P_CLOSED);
}

/* Takes a function or a pipe off its list, under AwList. */
static void AwUnlistDev(RDCUCL_DEV *dev)
{
    RDCUCL_DEV **pp;
    KIRQL irql;

    KeAcquireSpinLock(&AwList, &irql);
    for (pp = &AwDevs; *pp != NULL && *pp != dev; pp = &(*pp)->Next) {
    }
    if (*pp != NULL) {
        *pp = dev->Next;
    }
    KeReleaseSpinLock(&AwList, irql);
}

static void AwUnlistPipe(RDCUCL_PIPE *p)
{
    RDCUCL_PIPE **pp;
    KIRQL irql;

    KeAcquireSpinLock(&AwList, &irql);
    for (pp = &AwPipes; *pp != NULL && *pp != p; pp = &(*pp)->Live) {
    }
    if (*pp != NULL) {
        *pp = p->Live;
    }
    KeReleaseSpinLock(&AwList, irql);
}

static BOOLEAN AwInSet(const RDCUCL_DEV *dev, ULONG n)
{
    return (BOOLEAN)(n < 256 && (dev->Mask[n >> 5] & (1UL << (n & 31))) != 0);
}

static AW_IF *AwIfOf(RDCUCL_DEV *dev, ULONG n)
{
    ULONG i;

    for (i = 0; i < dev->IfCount; i++) {
        if (dev->If[i].Number == n) {
            return &dev->If[i];
        }
    }
    return NULL;
}

/* The size of one USBD_INTERFACE_INFORMATION with n pipes. */
/* An interface information's size for n pipes, as usbdi.h's
   GET_USBD_INTERFACE_SIZE and USBD_CreateConfigurationRequestEx have it:
   16 bytes with no pipe. A composite parent (usbccgp on Windows 2000)
   walks a select's interface informations by this size and the pipe
   count, not by Length, so a larger one for an interface with no pipe
   put the next interface's answer at the wrong place. */
static ULONG AwIfInfoSize(ULONG n)
{
    return (ULONG)FIELD_OFFSET(USBD_INTERFACE_INFORMATION, Pipes) +
           n * (ULONG)sizeof(USBD_PIPE_INFORMATION);
}

/* ------------------------------------------------------------------ */
/* The image's hold (record 0031, section 14, item 4)                 */
/* ------------------------------------------------------------------ */

/* The image is held for the session from before the first request of its
   first bind (questions 930 and 933, maintainers: "hold images"; question
   977): a named device object of the front end's driver, never deleted,
   as the serial side's device keeps its image on 98 and ME (record 0013,
   question 183), and as an image with a device object is kept on NT (a
   device object references its driver object; inferred from the WDM
   model, not read on a running system). Its DO_DEVICE_INITIALIZING is
   left set, so that the I/O manager opens nothing on it and no request
   reaches the front end's dispatch through it (the NT rule for a device
   still initializing; inferred for 98, where nothing opens it by name).

   Every request the adapter sends and every transfer has a completion
   routine of this image, and WDM 1.0 has no call that shows a completion
   routine has returned (IoSetCompletionRoutineEx is in neither Windows 98
   list), so no moment after the first request is one at which the image
   could be let go knowing that none of its routines still runs; nor is
   one, on 98 and ME, after a thread's end taken by the WDM host's pause
   (question 930). The device is made at PASSIVE_LEVEL, behind AwHoldGate,
   by the first bind that finds none; a bind refused before it sends
   nothing, and a failed bind leaves it standing. */
static PDRIVER_OBJECT AwImage;
static KEVENT AwHoldGate;       /* synchronization: made at RdcuClAwImage, set while no one makes the device */
static PDEVICE_OBJECT AwHoldDev;
static WCHAR AwHoldName[40];    /* \Device\RdcuClHold and up to 16 digits */

void RdcuClAwImage(struct _DRIVER_OBJECT *driver)
{
    static const char head[] = "\\Device\\RdcuClHold";
    static const char hex[] = "0123456789ABCDEF";
    ULONG_PTR v = (ULONG_PTR)driver;
    ULONG i;
    ULONG n;

    if (driver == NULL || AwImage != NULL) {
        return;
    }
    for (i = 0; head[i] != 0; i++) {
        AwHoldName[i] = (WCHAR)head[i];
    }
    /* the driver object's address: one name for each image loaded */
    for (n = (ULONG)sizeof(ULONG_PTR) * 2; n != 0; n--) {
        AwHoldName[i++] = (WCHAR)hex[(v >> ((n - 1) * 4)) & 0xF];
    }
    AwHoldName[i] = 0;
    KeInitializeEvent(&AwHoldGate, SynchronizationEvent, TRUE);
    AwImage = (PDRIVER_OBJECT)driver;
}

/* The image held for the session, the device made where none stands yet.
   RDCUCL_OK, also when held already; RDCUCL_E_PARAM: no driver object
   given; RDCUCL_E_NOMEM: the device not made, nothing held.
   Context: work (PASSIVE_LEVEL). May wait. */
static RDCUCL_STATUS AwHold(void)
{
    UNICODE_STRING name;
    PDEVICE_OBJECT d = NULL;
    USHORT len = 0;
    RDCUCL_STATUS s = RDCUCL_OK;
    NTSTATUS status;

    if (AwImage == NULL) {
        return RDCUCL_E_PARAM;
    }
    RdcuClAwWaitSignal(&AwHoldGate);
    if (AwHoldDev == NULL) {
        while (AwHoldName[len] != 0) {
            len++;
        }
        name.Buffer = AwHoldName;
        name.Length = (USHORT)(len * sizeof(WCHAR));
        name.MaximumLength = (USHORT)((len + 1) * sizeof(WCHAR));
        status = IoCreateDevice(AwImage, 0, &name, FILE_DEVICE_UNKNOWN, 0, FALSE, &d);
        RdcuClStartTrace("image hold ntstatus", status, 0, 0, 0);
        if (NT_SUCCESS(status)) {
            AwHoldDev = d;
        } else {
            s = RDCUCL_E_NOMEM;
        }
    }
    (void)KeSetEvent(&AwHoldGate, IO_NO_INCREMENT, FALSE);
    return s;
}

#if defined(RDCUCL_AW_TEST_HOOKS)
/* The host test's kernel alone (tests/host/urbwdm/wdm.h defines the
   name): the device deleted, so that one run can read the hold's making
   more than once. Never in an image. */
void RdcuClAwTestUnhold(void)
{
    PDEVICE_OBJECT d;

    RdcuClAwWaitSignal(&AwHoldGate);
    d = AwHoldDev;
    AwHoldDev = NULL;
    if (d != NULL) {
        IoDeleteDevice(d);
    }
    (void)KeSetEvent(&AwHoldGate, IO_NO_INCREMENT, FALSE);
}
#endif

/* ------------------------------------------------------------------ */
/* A request that waits (question 614)                                */
/* ------------------------------------------------------------------ */

/* A request an operation waits on (questions 614 and 931): its event, its
   IRP, its URB and its data in one block of nonpaged memory, so that a
   request the stack does not end in time is left to the stack whole and
   nothing of the caller's is reached by it afterwards. Who frees the block
   is decided once, under its own lock: the waiter, once the completion has
   run; or the completion itself, when the waiter has left the request. */
#define AW_RQ_WAITED        0UL             /* sent; the waiter waits */
#define AW_RQ_ENDED         1UL             /* the completion has run */
#define AW_RQ_LEFT          2UL             /* the waiter has left it: the completion frees it */

typedef struct AwReq {
    KEVENT              Done;           /* notification: set by the completion */
    KSPIN_LOCK          Lock;           /* guards State; the completion's last touch is its release */
    ULONG               State;          /* AW_RQ_* */
    ULONG               DataLength;
    PIRP                Irp;
    PURB                Urb;            /* NULL for a port request or an IRP of another kind */
    PVOID               Data;           /* the request's data, the caller's copied in */
#ifdef RDCU_IOS_PERF
    RDCU_IOT_ROUTE     *TraceRoute;     /* only the sender can read it */
#endif
} AW_REQ;

#define AW_ROUND(n)     (((n) + 7UL) & ~7UL)

/* The completion of a request's IRP: the waiter told, or, where it left
   the request, the block freed. The IRP stays the adapter's (no code of
   the I/O manager touches it after this routine). */
static NTSTATUS AwReqDone(PDEVICE_OBJECT unused, PIRP irp, PVOID ctx)
{
    AW_REQ *r = (AW_REQ *)ctx;
    KIRQL irql;
    BOOLEAN left;

    (void)unused;
    (void)irp;
    KeAcquireSpinLock(&r->Lock, &irql);
    left = (BOOLEAN)(r->State == AW_RQ_LEFT);
    r->State = AW_RQ_ENDED;
    if (!left) {
        (void)KeSetEvent(&r->Done, IO_NO_INCREMENT, FALSE);
    }
    KeReleaseSpinLock(&r->Lock, irql);
    if (left) {
        ExFreePool(r);
    }
    return STATUS_MORE_PROCESSING_REQUIRED;
}

/* A request's block: an IRP for the lower device, a URB of urblen bytes
   (none for 0) and datalen bytes of data, each zeroed but the IRP, which
   IoInitializeIrp makes ready; NULL: no memory. The IRP's next stack
   location is the caller's to fill. */
static AW_REQ *AwReqNew(RDCUCL_DEV *dev, ULONG urblen, ULONG datalen)
{
    USHORT irpsize = IoSizeOfIrp(dev->StackSize);
    ULONG head = AW_ROUND(sizeof(AW_REQ));
    ULONG at;
    AW_REQ *r;

    if (urblen > 0xFFFFUL || datalen > 0x7FFFFFFFUL - 0x20000UL) {
        return NULL;
    }
    r = (AW_REQ *)AwAlloc(head + AW_ROUND(irpsize) + AW_ROUND(urblen) + datalen);
    if (r == NULL) {
        return NULL;
    }
    at = head;
    r->Irp = (PIRP)(PVOID)((PUCHAR)r + at);
    at += AW_ROUND(irpsize);
    r->Urb = urblen != 0 ? (PURB)(PVOID)((PUCHAR)r + at) : NULL;
    at += AW_ROUND(urblen);
    r->Data = datalen != 0 ? (PVOID)((PUCHAR)r + at) : NULL;
    r->DataLength = datalen;
#ifdef RDCU_IOS_PERF
    r->TraceRoute = NULL;
#endif
    KeInitializeEvent(&r->Done, NotificationEvent, FALSE);
    KeInitializeSpinLock(&r->Lock);
    IoInitializeIrp(r->Irp, irpsize, dev->StackSize);
    return r;
}

/* Read the failure state before preparing a synchronous request. */
static BOOLEAN AwDead(RDCUCL_DEV *dev)
{
    KIRQL irql;
    BOOLEAN dead;

    KeAcquireSpinLock(&dev->Lock, &irql);
    dead = dev->Dead;
    KeReleaseSpinLock(&dev->Lock, irql);
    return dead;
}

RDCUCL_STATUS RdcuClAwHandoff(RDCUCL_DEV *dev, int hold)
{
    RDCUCL_PIPE *p;
    KIRQL irql;
    RDCUCL_STATUS s = RDCUCL_OK;

    if (!AwDevValid(dev)) {
        return RDCUCL_E_PARAM;
    }
    KeAcquireSpinLock(&dev->Lock, &irql);
    if (!hold) {
        dev->Handoff = FALSE;
    } else if (dev->Dead || dev->DpcBusy || dev->Requests != 0 ||
               dev->Phase != AW_RESET_NONE) {
        s = RDCUCL_E_BUSY;
    } else {
        for (p = dev->Pipes; p != NULL; p = p->Next) {
            if (p->Pending != 0 || p->Holds != 0 || p->Closing) {
                s = RDCUCL_E_BUSY;
                break;
            }
        }
        if (s == RDCUCL_OK) {
            dev->Handoff = TRUE;
        }
    }
    KeReleaseSpinLock(&dev->Lock, irql);
    return s;
}

void RdcuClAwUseStallWaits(RDCUCL_DEV *dev)
{
    dev->StallWaits = TRUE;
}

void RdcuClAwUseInlineRetire(RDCUCL_DEV *dev)
{
#if RDCU_AW_INLINE_RETIRE
    KIRQL irql;

    KeAcquireSpinLock(&dev->Lock, &irql);
    dev->InlineRetire = TRUE;
    KeReleaseSpinLock(&dev->Lock, irql);
#else
    (void)dev;
#endif
}

/* The 1 ms between two tries of a wait that returned early: a processor
   stall, since VMM can lose the timer behind a delay during a removal
   and the delay would then never end. The wait made next gives up the
   processor when it blocks. Context: any, no lock held. */
static void AwWaitRetry(void)
{
    ULONG i;

    for (i = 0; i < 100; i++) {
        KeStallExecutionProcessor(10);
    }
}

/* A zero timeout polls without starting a timer. Each iteration counts
   its own stall even when interrupt time is no longer advancing. */
long RdcuClAwStallWait(void *event, void *other, ULONG ms)
{
    LARGE_INTEGER poll;
    ULONG stalls = 20;
    PVOID events[2];
    NTSTATUS status;

    poll.QuadPart = 0;
    events[0] = event;
    events[1] = other;
    for (;;) {
        status = other != NULL ?
            KeWaitForMultipleObjects(2, events, WaitAny, Executive, KernelMode, FALSE, &poll, NULL) :
            KeWaitForSingleObject(event, Executive, KernelMode, FALSE, &poll);
        if ((ULONG)(status - STATUS_WAIT_0) < (other != NULL ? 2UL : 1UL)) return status;
        if (ms == 0) return STATUS_TIMEOUT;
        KeStallExecutionProcessor(50);
        if (--stalls == 0) {
            --ms;
            stalls = 20;
        }
    }
}

/* Adapted from xHCI98 3.6.0.0, src/uas/uas_entry.c:35-53, UasWaitEvent.
   Context: at or below APC_LEVEL, no lock held. */
void RdcuClAwWaitSignal(void *object)
{
    while (KeWaitForSingleObject(object, Executive, KernelMode, FALSE, NULL) != STATUS_SUCCESS) {
        AwWaitRetry();
    }
}

/* A finite wait is on a timer object, as the deferred thread's is, not a
   kernel wait's Timeout. The wait's form is not what ended the hang of
   rdc-usb-windows issue 0103: both forms and a delay hung until another
   thread could run the turn (record 0031, section 18).
   Context: PASSIVE_LEVEL, no lock held. */
static NTSTATUS AwWaitDue(ULONG n, PVOID *objs, LARGE_INTEGER due)
{
    KTIMER timer;
    PVOID wait[3];
    ULONG i;
    NTSTATUS r;

    if (due.QuadPart == 0) {
        r = KeWaitForMultipleObjects(n, objs, WaitAny, Executive, KernelMode, FALSE, &due, NULL);
        return (ULONG)(r - STATUS_WAIT_0) < n ? r : STATUS_TIMEOUT;
    }
    for (i = 0; i < n; i++) {
        wait[i] = objs[i];
    }
    KeInitializeTimerEx(&timer, NotificationTimer);
    wait[n] = &timer;
    (void)KeSetTimer(&timer, due, NULL);
    for (;;) {
        r = KeWaitForMultipleObjects(n + 1, wait, WaitAny, Executive, KernelMode, FALSE, NULL, NULL);
        if ((ULONG)(r - STATUS_WAIT_0) <= n) {
            break;
        }
        /* Returned early, no object named. The timer keeps the bound. */
        AwWaitRetry();
    }
    (void)KeCancelTimer(&timer);
    return r == STATUS_WAIT_0 + (NTSTATUS)n ? STATUS_TIMEOUT : r;
}

/* Context: PASSIVE_LEVEL, no lock held. */
long RdcuClAwWaitMs(ULONG n, PVOID *objs, ULONG ms)
{
    LARGE_INTEGER due;

    due.QuadPart = -(LONGLONG)UInt32x32To64(ms, 10000UL);
    return AwWaitDue(n, objs, due);
}

/* Sends a request's IRP and waits for it, at most timeout_ms (0: the
   adapter's own bound, AW_REQ_MS). Include the time IoCallDriver took
   where interrupt time can be trusted. At the bound the IRP is cancelled
   (*timed_out set) and waited for at most AW_CANCEL_MS more. TRUE: it
   ended, its status in *nt, the block the caller's to read and free.
   FALSE: it did not end; it is left to the stack, which frees the block
   by its completion whenever that comes, and the function is marked dead
   (question 931). During handoff the unsent block is freed here.
   Context: work. */
static BOOLEAN AwReqRun(RDCUCL_DEV *dev, AW_REQ *r, ULONG timeout_ms, BOOLEAN *timed_out, NTSTATUS *nt,
                        BOOLEAN *submitted)
{
    LARGE_INTEGER due;
    PVOID done = &r->Done;
    KIRQL irql;
    BOOLEAN ended, stalls;
    ULONGLONG sent;
    ULONGLONG took;
    ULONGLONG bound;

    KeAcquireSpinLock(&dev->Lock, &irql);
    if (dev->Handoff) {
        KeReleaseSpinLock(&dev->Lock, irql);
        *nt = STATUS_DEVICE_NOT_CONNECTED;
        ExFreePool(r);
        return FALSE;
    }
    dev->Requests++;
    KeReleaseSpinLock(&dev->Lock, irql);
    if (timeout_ms == 0) {
        timeout_ms = AW_REQ_MS;
    }
    bound = UInt32x32To64(timeout_ms, 10000UL);
    r->State = AW_RQ_WAITED;
    IoSetCompletionRoutine(r->Irp, AwReqDone, r, TRUE, TRUE, TRUE);
    sent = dev->StallWaits ? 0 : KeQueryInterruptTime();
#ifdef RDCU_IOS_PERF
    if (r->TraceRoute != NULL && r->TraceRoute->Start != 0) {
        KeAcquireSpinLock(&dev->Lock, &irql);
        if (r->TraceRoute->First == 0) {
            r->TraceRoute->First = RdcuIoTrNow();
        }
        KeReleaseSpinLock(&dev->Lock, irql);
    }
#endif
    if (submitted != NULL) {
        *submitted = TRUE;
    }
    (void)IoCallDriver(dev->Lower, r->Irp);
    /* what is left of the bound once IoCallDriver has returned, in 100 ns
       units (no 64-bit division linked); none left: the wait only looks */
    stalls = dev->StallWaits;
    took = stalls ? 0 : KeQueryInterruptTime() - sent;
    due.QuadPart = took >= bound ? 0 : -(LONGLONG)(bound - took);
    if (stalls ? RdcuClAwStallWait(&r->Done, NULL, timeout_ms) == STATUS_TIMEOUT :
        AwWaitDue(1, &done, due) == STATUS_TIMEOUT) {
        if (timed_out != NULL) {
            *timed_out = TRUE;
        }
        /* the IRP is the adapter's until its completion has run, so
           cancelling it here cannot reach another request */
        (void)IoCancelIrp(r->Irp);
        if (dev->StallWaits ? RdcuClAwStallWait(&r->Done, NULL, AW_CANCEL_MS) == STATUS_TIMEOUT :
            RdcuClAwWaitMs(1, &done, AW_CANCEL_MS) == STATUS_TIMEOUT) {
            /* the completion, once it takes the lock after this, frees
               the block; one that ran before it has let the lock go */
            KeAcquireSpinLock(&r->Lock, &irql);
            ended = (BOOLEAN)(r->State == AW_RQ_ENDED);
            if (!ended) {
                r->State = AW_RQ_LEFT;
            }
            KeReleaseSpinLock(&r->Lock, irql);
            if (!ended) {
                KeAcquireSpinLock(&dev->Lock, &irql);
                dev->Dead = TRUE;
                dev->Requests--;
                KeReleaseSpinLock(&dev->Lock, irql);
                return FALSE;
            }
        }
    }
    /* the completion's lock let go before the block is read or freed: the
       event is set while the lock is held */
    KeAcquireSpinLock(&r->Lock, &irql);
    KeReleaseSpinLock(&r->Lock, irql);
    *nt = r->Irp->IoStatus.Status;
    KeAcquireSpinLock(&dev->Lock, &irql);
    dev->Requests--;
    KeReleaseSpinLock(&dev->Lock, irql);
    return TRUE;
}

/* One URB, or a port request (urb NULL), sent and waited for as AwReqRun
   has it: the URB copied into the request's block (UrbHeader.Length
   bytes), and, where length is not 0, data's length bytes too, the
   pointer at byte at of the block's URB set to that copy; on its end the
   URB copied back, that pointer as the caller had it, and the data back
   when back is TRUE. The mapped status (question 601); a function marked
   dead, or a request left to the stack, RDCUCL_E_GONE (question 931).
   Where ended is not NULL, *ended says whether the request was sent and
   ended (not left to the stack), and *nt its IRP's NTSTATUS then; the
   URB's USBD status is in the URB copied back (record 0031, section
   16.7: an open judged by what the stack left, not by the mapped answer
   alone). */
static RDCUCL_STATUS AwUrbRunEx(RDCUCL_DEV *dev, ULONG ioctl, PURB urb, PVOID data, ULONG length,
                                ULONG at, BOOLEAN back, ULONG timeout_ms, BOOLEAN *ended, NTSTATUS *ntout,
                                BOOLEAN *submitted
#ifdef RDCU_IOS_PERF
                                , RDCU_IOT_ROUTE *route
#endif
                                )
{
    ULONG urblen = urb != NULL ? (ULONG)urb->UrbHeader.Length : 0UL;
    PIO_STACK_LOCATION next;
    BOOLEAN timed_out = FALSE;
    AW_REQ *r;
    PVOID theirs = NULL;
    NTSTATUS nt = STATUS_SUCCESS;
    RDCUCL_STATUS s;

    if (ended != NULL) {
        *ended = FALSE;
        *ntout = STATUS_PENDING;
    }
    if (data == NULL) {
        length = 0;
    }
    if (AwDead(dev)) {
        return RDCUCL_E_GONE;
    }
    if (length != 0 && (urb == NULL || urblen < (ULONG)sizeof(PVOID) || at > urblen - (ULONG)sizeof(PVOID))) {
        return RDCUCL_E_PARAM;
    }
    /* the block's URB never smaller than the union, the rest zero */
    r = AwReqNew(dev, urb == NULL ? 0UL : urblen > (ULONG)sizeof(URB) ? urblen : (ULONG)sizeof(URB), length);
    if (r == NULL) {
        return RDCUCL_E_NOMEM;
    }
    if (urb != NULL) {
        AwCopy(r->Urb, urb, urblen);
    }
    if (length != 0) {
        AwCopy(&theirs, (PUCHAR)r->Urb + at, sizeof(PVOID));
        AwCopy(r->Data, data, length);
        AwCopy((PUCHAR)r->Urb + at, &r->Data, sizeof(PVOID));
    }
    next = IoGetNextIrpStackLocation(r->Irp);
    next->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    next->Parameters.DeviceIoControl.IoControlCode = ioctl;
    next->Parameters.Others.Argument1 = r->Urb;
#ifdef RDCU_IOS_PERF
    r->TraceRoute = route;
#endif
    if (!AwReqRun(dev, r, timeout_ms, &timed_out, &nt, submitted)) {
        return RDCUCL_E_GONE;
    }
    if (ended != NULL) {
        *ended = TRUE;
        *ntout = nt;
    }
    if (urb != NULL) {
        AwCopy(urb, r->Urb, urblen);
        if (length != 0) {
            AwCopy((PUCHAR)urb + at, &theirs, sizeof(PVOID));
            if (back) {
                AwCopy(data, r->Data, length);
            }
        }
    }
    s = RdcuClAuMapStatus((ULONG)nt, urb != NULL ? (ULONG)urb->UrbHeader.Status : RDCUCL_AU_US_SUCCESS,
                          timed_out ? RDCUCL_AU_HOW_TIMEOUT : RDCUCL_AU_HOW_NONE);
#if defined(RDCUMD_START_TRACE) || defined(RDCUAU_START_TRACE)
    if (urb != NULL &&
        (urb->UrbHeader.Function == URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE ||
         urb->UrbHeader.Function == URB_FUNCTION_SELECT_CONFIGURATION ||
         urb->UrbHeader.Function == URB_FUNCTION_SELECT_INTERFACE)) {
        RdcuClStartTrace("urb complete fn nt usbd status", urb->UrbHeader.Function,
                         nt, urb->UrbHeader.Status, s);
    }
#endif
    ExFreePool(r);
    return s;
}

static RDCUCL_STATUS AwUrbRun(RDCUCL_DEV *dev, ULONG ioctl, PURB urb, PVOID data, ULONG length,
                              ULONG at, BOOLEAN back, ULONG timeout_ms)
{
    return AwUrbRunEx(dev, ioctl, urb, data, length, at, back, timeout_ms, NULL, NULL, NULL
#ifdef RDCU_IOS_PERF
                      , NULL
#endif
                      );
}

#define AW_IOCTL_RESUME_STATE   0x00223E73UL

/* An internal device control that is not a URB, sent and waited for as
   AwReqRun has it: Argument1 a copy in the request's block of arg's
   arglen bytes, and, where outlen is not 0, AssociatedIrp.SystemBuffer a
   copy of out's outlen bytes; both copied back once it has ended (record
   0031, section 16.3: the capability request and the extension's).
   TRUE: it ended, its status in *nt. FALSE: the function marked dead
   already, no memory (*nt STATUS_INSUFFICIENT_RESOURCES), or the request
   left to the stack. Context: work. */
static BOOLEAN AwIoctlRun(RDCUCL_DEV *dev, ULONG ioctl, PVOID arg, ULONG arglen, PVOID out, ULONG outlen,
                          NTSTATUS *nt)
{
    PIO_STACK_LOCATION next;
    AW_REQ *r;
    PUCHAR o;

    *nt = STATUS_PENDING;
    if (AwDead(dev)) {
        return FALSE;
    }
    r = AwReqNew(dev, 0, AW_ROUND(arglen) + outlen);
    if (r == NULL) {
        *nt = STATUS_INSUFFICIENT_RESOURCES;
        return FALSE;
    }
    o = (PUCHAR)r->Data + AW_ROUND(arglen);
    AwCopy(r->Data, arg, arglen);
    if (outlen != 0) {
        AwCopy(o, out, outlen);
        r->Irp->AssociatedIrp.SystemBuffer = o;
    }
    next = IoGetNextIrpStackLocation(r->Irp);
    next->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    next->Parameters.DeviceIoControl.IoControlCode = ioctl;
    next->Parameters.Others.Argument1 = r->Data;
    /* A stack can complete an unknown request with the IRP's status. */
    if (ioctl == AW_IOCTL_RESUME_STATE) {
        r->Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    }
    if (!AwReqRun(dev, r, 0, NULL, nt, NULL)) {
        return FALSE;
    }
    AwCopy(arg, r->Data, arglen);
    if (outlen != 0) {
        AwCopy(out, o, outlen);
    }
    ExFreePool(r);
    return TRUE;
}

/* IOCTL_RDCU_RESUME_STATE, Argument1 (rdcu_xfer.h, RDCU_RESUME_STATE). */
typedef struct AwResumeRequest {
    ULONG Signature, Version, Size, Op, Value, Status, State, Epoch;
    ULONG Reserved[2];
} AW_RESUME_REQUEST;

#define AW_RESUME_SIGNATURE     0x52383958UL
#define AW_RESUME_UNANSWERED    1UL

/* Context: PASSIVE_LEVEL, outside spin locks; the request can wait. */
RDCUCL_STATUS RdcuClAwResumeState(RDCUCL_DEV *dev, ULONG op, ULONG value,
                                 ULONG *state, ULONG *epoch)
{
    AW_RESUME_REQUEST rq = {
        AW_RESUME_SIGNATURE, 1, sizeof(rq), 0, 0, AW_RESUME_UNANSWERED, 0, 0, { 0, 0 }
    };
    NTSTATUS nt;

    if (dev == NULL) {
        return RDCUCL_E_NOT_SUPPLIED;
    }
    rq.Op = op;
    rq.Value = value;
    if (!AwIoctlRun(dev, AW_IOCTL_RESUME_STATE, &rq, sizeof(rq), NULL, 0, &nt)) {
        return RDCUCL_E_IO;
    }
    if (nt == STATUS_NOT_SUPPORTED || nt == STATUS_INVALID_DEVICE_REQUEST ||
        nt == STATUS_INVALID_PARAMETER || (NT_SUCCESS(nt) && rq.Status == AW_RESUME_UNANSWERED)) {
        return RDCUCL_E_NOT_SUPPLIED;
    }
    if (!NT_SUCCESS(nt) || rq.Status != 0) {
        return RDCUCL_E_IO;
    }
    if (state != NULL) {
        *state = rq.State;
    }
    if (epoch != NULL) {
        *epoch = rq.Epoch;
    }
    return RDCUCL_OK;
}

/* One request of the extension (record 0031, sections 16.2 and 16.3) on
   handle (NULL for QUERY), its answer read by the pure part. Context:
   work. */
static RDCUCL_STATUS AwSext(RDCUCL_DEV *dev, ULONG op, USBD_PIPE_HANDLE handle, ULONG flags,
                            RDCUCL_AU_SEXT *answer)
{
    UCHAR buf[RDCUCL_AU_SEXT_BYTES_64];
    ULONG size = RdcuClAuSextBytes((ULONG)sizeof(PVOID));
    ULONG at;
    NTSTATUS nt;

    at = RdcuClAuSextFill(buf, size, (ULONG)sizeof(PVOID), op, flags);
    AwCopy(buf + at, &handle, sizeof(PVOID));
    if (!AwIoctlRun(dev, RDCUCL_AU_IOCTL_STREAMS_EXT, buf, size, NULL, 0, &nt)) {
        /* nothing read: no extension at the bind, a failure at an open */
        (void)RdcuClAuSextRead(buf, size, (ULONG)sizeof(PVOID), op, RDCUCL_AU_NT_NOT_SUPPORTED, answer);
        answer->Status = AwDead(dev) ? RDCUCL_E_GONE : RDCUCL_E_NOMEM;
        return answer->Status;
    }
    return RdcuClAuSextRead(buf, size, (ULONG)sizeof(PVOID), op, (ULONG)nt, answer);
}

/* ------------------------------------------------------------------ */
/* The bind                                                           */
/* ------------------------------------------------------------------ */

static RDCUCL_STATUS AwGetDescriptor(RDCUCL_DEV *dev, UCHAR type, PVOID buf, ULONG length,
                                     ULONG *got)
{
    URB urb;
    RDCUCL_STATUS s;

    AwZero(&urb, sizeof(urb));
    urb.UrbHeader.Length = (USHORT)sizeof(struct _URB_CONTROL_DESCRIPTOR_REQUEST);
    urb.UrbHeader.Function = (USHORT)URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE;
    urb.UrbControlDescriptorRequest.TransferBufferLength = length;
    urb.UrbControlDescriptorRequest.TransferBuffer = buf;
    urb.UrbControlDescriptorRequest.DescriptorType = type;
    s = AwUrbRun(dev, IOCTL_INTERNAL_USB_SUBMIT_URB, &urb, buf, length,
                 (ULONG)FIELD_OFFSET(URB, UrbControlDescriptorRequest.TransferBuffer), TRUE, 5000UL);
    /* none counted where the request may not have run (AwUrbRun) */
    *got = (s == RDCUCL_E_GONE || s == RDCUCL_E_NOMEM || s == RDCUCL_E_PARAM) ? 0UL :
           urb.UrbControlDescriptorRequest.TransferBufferLength;
    RdcuClStartTrace("descriptor type request actual status", type, length, *got, s);
    return s;
}

/* The bus's answer to the speed, by its USBDI interface version 1
   (question 603): 1 high speed, 0 not, -1 no answer (the 98 and 2000
   stacks, or a bus that does not answer the query). */
static int AwBusHighSpeed(RDCUCL_DEV *dev)
{
    AW_USBDI_V1 bi;
    AW_REQ *q = AwReqNew(dev, 0, sizeof(bi));
    PIO_STACK_LOCATION next;
    NTSTATUS nt = STATUS_NOT_SUPPORTED;
    BOOLEAN ok;
    int r;

    if (q == NULL) {
        return -1;
    }
    /* a PnP IRP starts not supported, so that a stack that passes it to
       the bottom unanswered fails it (the PnP rule); the interface is
       written into the request's block (question 931) */
    q->Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    next = IoGetNextIrpStackLocation(q->Irp);
    next->MajorFunction = IRP_MJ_PNP;
    next->MinorFunction = IRP_MN_QUERY_INTERFACE;
    next->Parameters.QueryInterface.InterfaceType = (LPGUID)&AwUsbdiGuid;
    next->Parameters.QueryInterface.Size = (USHORT)sizeof(bi);
    next->Parameters.QueryInterface.Version = AW_USBDI_VERSION_1;
    next->Parameters.QueryInterface.Interface = (PINTERFACE)q->Data;
    next->Parameters.QueryInterface.InterfaceSpecificData = NULL;
    ok = AwReqRun(dev, q, 0, NULL, &nt, NULL);
    if (!ok) {
        /* left to the stack: an interface it may give later is not let go */
        return -1;
    }
    AwCopy(&bi, q->Data, sizeof(bi));
    ExFreePool(q);
    if (!NT_SUCCESS(nt) || bi.Size < sizeof(bi) || bi.Version < AW_USBDI_VERSION_1 ||
        bi.IsDeviceHighSpeed == NULL) {
        return -1;
    }
    r = bi.IsDeviceHighSpeed(bi.BusContext) ? 1 : 0;
    if (bi.InterfaceDereference != NULL) {
        bi.InterfaceDereference(bi.BusContext);
    }
    return r;
}

/* Takes each interface's pipe handles from a select's answer: the
   handle of each endpoint by its address, which USBD fills (record 0031,
   question 612). */
static void AwTakePipes(AW_IF *f, ULONG alt, const USBD_INTERFACE_INFORMATION *info)
{
    ULONG i;
    ULONG n = info->NumberOfPipes;

    if (n > 32) {
        n = 32;
    }
    f->Alt = alt;
    f->Count = n;
    for (i = 0; i < n; i++) {
        f->Address[i] = info->Pipes[i].EndpointAddress;
        f->Handle[i] = info->Pipes[i].PipeHandle;
    }
}

static void AwFillIfInfo(PUSBD_INTERFACE_INFORMATION info, ULONG number, ULONG alt, ULONG count,
                         ULONG max_transfer)
{
    ULONG i;

    info->Length = (USHORT)AwIfInfoSize(count);
    info->InterfaceNumber = (UCHAR)number;
    info->AlternateSetting = (UCHAR)alt;
    info->NumberOfPipes = count;
    for (i = 0; i < count; i++) {
        info->Pipes[i].MaximumTransferSize = max_transfer;
        info->Pipes[i].PipeFlags = 0;
    }
}

/* SELECT_INTERFACE of f's interface at alt with count pipes; on success
   its handles kept, else its record left as it was. Context: work. */
static RDCUCL_STATUS AwSelectAlt(RDCUCL_DEV *dev, AW_IF *f, ULONG number, ULONG alt, ULONG count)
{
    ULONG size = (ULONG)sizeof(struct _URB_SELECT_INTERFACE) - (ULONG)sizeof(USBD_INTERFACE_INFORMATION) +
                 AwIfInfoSize(count);
    PURB urb;
    RDCUCL_STATUS s;

    urb = (PURB)AwAlloc(size);
    if (urb == NULL) {
        return RDCUCL_E_NOMEM;
    }
    urb->UrbHeader.Length = (USHORT)size;
    urb->UrbHeader.Function = (USHORT)URB_FUNCTION_SELECT_INTERFACE;
    urb->UrbSelectInterface.ConfigurationHandle = dev->ConfigHandle;
    AwFillIfInfo(&urb->UrbSelectInterface.Interface, number, alt, count, dev->MaxTransfer);
    s = AwUrbRun(dev, IOCTL_INTERNAL_USB_SUBMIT_URB, urb, NULL, 0, 0, FALSE, 0);
    RdcuClStartTrace("select interface number alt pipes status", number, alt, count, s);
    if (s == RDCUCL_OK) {
        AwTakePipes(f, alt, &urb->UrbSelectInterface.Interface);
    }
    ExFreePool(urb);
    return s;
}

/* Whether a select left f without a handle for any of its count pipes. */
static BOOLEAN AwUnfilled(const AW_IF *f, ULONG count)
{
    ULONG j;

    if (f->Count < count) {
        return TRUE;
    }
    for (j = 0; j < count; j++) {
        if (f->Handle[j] == NULL) {
            return TRUE;
        }
    }
    return FALSE;
}

/* SELECT_CONFIGURATION with every interface of the set at alternate 0;
   on success the handles kept. Context: work. */
static RDCUCL_STATUS AwSelectConfig(RDCUCL_DEV *dev)
{
    ULONG counts[AW_IF_MAX];
    ULONG size = (ULONG)sizeof(struct _URB_SELECT_CONFIGURATION) - (ULONG)sizeof(USBD_INTERFACE_INFORMATION);
    ULONG i;
    PURB urb;
    PUCHAR at;
    RDCUCL_STATUS s;

    for (i = 0; i < dev->IfCount; i++) {
        if (RdcuClAuAltEndpoints(dev->Config, dev->ConfigLength, dev->If[i].Number, 0, &counts[i]) != RDCUCL_OK ||
            counts[i] > 32) {
            return RDCUCL_E_PARAM;
        }
        size += AwIfInfoSize(counts[i]);
    }
    if (size > 0xFFFFUL) {
        return RDCUCL_E_PARAM;
    }
    urb = (PURB)AwAlloc(size);
    if (urb == NULL) {
        return RDCUCL_E_NOMEM;
    }
    urb->UrbHeader.Length = (USHORT)size;
    urb->UrbHeader.Function = (USHORT)URB_FUNCTION_SELECT_CONFIGURATION;
    urb->UrbSelectConfiguration.ConfigurationDescriptor = (PUSB_CONFIGURATION_DESCRIPTOR)(PVOID)dev->Config;
    at = (PUCHAR)&urb->UrbSelectConfiguration.Interface;
    for (i = 0; i < dev->IfCount; i++) {
        RdcuClStartTrace("select config request interface pipes", dev->If[i].Number, counts[i], 0, 0);
        AwFillIfInfo((PUSBD_INTERFACE_INFORMATION)(PVOID)at, dev->If[i].Number, 0, counts[i], dev->MaxTransfer);
        at += AwIfInfoSize(counts[i]);
    }
    /* the configuration descriptor the stack reads copied into the
       request's block too (question 931) */
    s = AwUrbRun(dev, IOCTL_INTERNAL_USB_SUBMIT_URB, urb, dev->Config, dev->ConfigLength,
                 (ULONG)FIELD_OFFSET(URB, UrbSelectConfiguration.ConfigurationDescriptor), FALSE, 0);
    if (s == RDCUCL_OK) {
        /* the answer is read by the length each interface information
           carries, not by the length that was asked, and each is checked
           to be the interface asked for within the request */
        PUCHAR end = (PUCHAR)urb + size;

        dev->ConfigHandle = urb->UrbSelectConfiguration.ConfigurationHandle;
        at = (PUCHAR)&urb->UrbSelectConfiguration.Interface;
        for (i = 0; i < dev->IfCount && s == RDCUCL_OK; i++) {
            PUSBD_INTERFACE_INFORMATION got = (PUSBD_INTERFACE_INFORMATION)(PVOID)at;
            ULONG head = (ULONG)FIELD_OFFSET(USBD_INTERFACE_INFORMATION, Pipes);

            if ((ULONG)(end - at) < head || got->Length < head ||
                (ULONG)(end - at) < got->Length ||
                got->NumberOfPipes > counts[i] ||
                got->Length < head + got->NumberOfPipes * (ULONG)sizeof(USBD_PIPE_INFORMATION) ||
                got->InterfaceNumber != dev->If[i].Number) {
                RdcuClStartTrace("select config bad interface info", dev->If[i].Number,
                                 (ULONG)(end - at), head, counts[i]);
                s = RDCUCL_E_IO;
                break;
            }
            AwTakePipes(&dev->If[i], 0, got);
            at += got->Length;
        }
        /* some composite parents fill only the first interface of a
           group in the answer and leave the others' pipe handles empty;
           each such interface is selected again at alternate 0, as the
           framework of Windows does */
        for (i = 0; i < dev->IfCount && s == RDCUCL_OK; i++) {
            RdcuClStartTrace("select config interface expected returned missing", dev->If[i].Number,
                             counts[i], dev->If[i].Count, AwUnfilled(&dev->If[i], counts[i]));
            if (counts[i] != 0 && AwUnfilled(&dev->If[i], counts[i])) {
                s = AwSelectAlt(dev, &dev->If[i], dev->If[i].Number, 0, counts[i]);
                RdcuClStartTrace("reselect interface returned missing status", dev->If[i].Number,
                                 dev->If[i].Count, AwUnfilled(&dev->If[i], counts[i]), s);
            }
        }
    }
    ExFreePool(urb);
    return s;
}

/* The function's interface set from mask, or every interface of the
   configuration; RDCUCL_E_PARAM for a member it does not have, or none. */
static RDCUCL_STATUS AwSet(RDCUCL_DEV *dev, const ULONG *mask)
{
    ULONG n;
    ULONG count;

    for (n = 0; n < 256; n++) {
        if (RdcuClAuAltEndpoints(dev->Config, dev->ConfigLength, n, 0, &count) == RDCUCL_OK) {
            if (mask == NULL || (mask[n >> 5] & (1UL << (n & 31))) != 0) {
                if (dev->IfCount == AW_IF_MAX) {
                    return RDCUCL_E_PARAM;
                }
                dev->Mask[n >> 5] |= 1UL << (n & 31);
                if (dev->IfCount == 0) {
                    dev->First = n;
                }
                dev->If[dev->IfCount].Number = n;
                dev->IfCount++;
            }
        } else if (mask != NULL && (mask[n >> 5] & (1UL << (n & 31))) != 0) {
            return RDCUCL_E_PARAM;
        }
    }
    return dev->IfCount != 0 ? RDCUCL_OK : RDCUCL_E_PARAM;
}

/* Whether a bulk endpoint of an interface of the set, in any alternate,
   has streams (record 0031, section 16.3). */
static BOOLEAN AwStreamEndpoint(RDCUCL_DEV *dev)
{
    const UCHAR *c = dev->Config;
    ULONG at = c[0];
    BOOLEAN in = FALSE;

    while (at + 2 <= dev->ConfigLength && c[at] >= 2 && c[at] <= dev->ConfigLength - at) {
        if (c[at + 1] == 4 && c[at] >= 9) {
            in = AwInSet(dev, c[at + 2]);
        } else if (c[at + 1] == 5 && in && RdcuClAuEndpointStreams(c, dev->ConfigLength, c + at) != 0) {
            return TRUE;
        }
        at += c[at];
    }
    return FALSE;
}

/* The bus asked for streams at the bind (record 0031, section 16.3):
   GUID_USBD_INTERFACE_V1 at 0x602, then 0x49104B for STATIC_STREAMS,
   then the extension's QUERY. The function has streams only where all
   three answered and the count is not 0. Nothing here fails the bind.
   Context: work. */
static void AwStreamsAsk(RDCUCL_DEV *dev)
{
    AW_V1 v1;
    AW_CAP_BLOCK cap;
    UCHAR count[2];
    RDCUCL_AU_SEXT ext;
    RDCUCL_STATUS st;
    AW_REQ *q;
    PIO_STACK_LOCATION next;
    NTSTATUS nt = STATUS_NOT_SUPPORTED;

    q = AwReqNew(dev, 0, sizeof(v1));
    if (q == NULL) {
        return;
    }
    AwZero(&v1, sizeof(v1));
    v1.Size = (USHORT)sizeof(v1);
    v1.Version = (USHORT)RDCUCL_AU_V1_CONTRACT;
    v1.ClientContract = RDCUCL_AU_V1_CONTRACT;
    /* a device object of the client's own driver, kept for the session
       (section 14, item 4) */
    v1.ClientDeviceObject = AwHoldDev;
    v1.ClientPoolTag = AW_TAG;
    v1.ClientHandle = dev;
    AwCopy(q->Data, &v1, sizeof(v1));
    q->Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    next = IoGetNextIrpStackLocation(q->Irp);
    next->MajorFunction = IRP_MJ_PNP;
    next->MinorFunction = IRP_MN_QUERY_INTERFACE;
    next->Parameters.QueryInterface.InterfaceType = (LPGUID)&AwV1Guid;
    next->Parameters.QueryInterface.Size = (USHORT)sizeof(v1);
    next->Parameters.QueryInterface.Version = (USHORT)RDCUCL_AU_V1_CONTRACT;
    next->Parameters.QueryInterface.Interface = (PINTERFACE)q->Data;
    next->Parameters.QueryInterface.InterfaceSpecificData = NULL;
    if (!AwReqRun(dev, q, 0, NULL, &nt, NULL)) {
        /* left to the stack: an interface it may give later is not let go */
        return;
    }
    AwCopy(&v1, q->Data, sizeof(v1));
    ExFreePool(q);
    if (!NT_SUCCESS(nt) || v1.BusHandleContext == NULL || v1.Unregister == NULL) {
        return;
    }
    dev->V1Bus = v1.BusHandleContext;
    dev->V1Unregister = v1.Unregister;

    AwZero(&cap, sizeof(cap));
    cap.Version = (USHORT)RDCUCL_AU_CAP_VERSION;
    cap.Size = (USHORT)sizeof(cap);
    cap.Context = dev->V1Bus;
    AwCopy(cap.CapabilityType, &AwCapStreamsGuid, sizeof(cap.CapabilityType));
    cap.OutputLength = sizeof(count);
    count[0] = 0;
    count[1] = 0;
    if (!AwIoctlRun(dev, RDCUCL_AU_IOCTL_CAPABILITY, &cap, sizeof(cap), count, sizeof(count), &nt)) {
        return;
    }
    dev->BusStreams = RdcuClAuCapRead((ULONG)nt, cap.ResultLength, count);
    if (dev->BusStreams == 0) {
        return;
    }
    /* the extension answered: this project's bus (16.3, 16.4); refused,
       group B alone, which gets no streams here */
    st = AwSext(dev, RDCUCL_AU_SEXT_OP_QUERY, NULL, 0, &ext);
    if (st == RDCUCL_OK) {
        dev->HcFlags = ext.HcFlags;
        dev->Streams = TRUE;
        (void)RdcuClLogLine("rdcuclaw: streams extension query answered");
    } else if (st == RDCUCL_E_NOMEM || st == RDCUCL_E_GONE) {
        (void)RdcuClLogLine("rdcuclaw: streams extension query not sent");
    } else {
        (void)RdcuClLogLine("rdcuclaw: streams extension query refused");
    }
}

/* V1's handle let go, once (record 0031, section 16.4): after every
   request of the function has ended or been left to the stack. */
static void AwV1Let(RDCUCL_DEV *dev)
{
    AW_V1_UNREGISTER unreg = dev->V1Unregister;
    PVOID bus = dev->V1Bus;

    dev->V1Unregister = NULL;
    dev->V1Bus = NULL;
    dev->Streams = FALSE;
    if (unreg != NULL) {
        unreg(bus);
    }
}

static VOID AwDpcRun(PKDPC dpc, PVOID ctx, PVOID a1, PVOID a2);

static void AwPipeFree(RDCUCL_PIPE *p);

static void AwDevFree(RDCUCL_DEV *dev)
{
    RDCUCL_PIPE *p;
    void (*release)(PVOID) = dev->KeepRelease;
    PVOID context = dev->KeepContext;

    while (dev->Closed != NULL) {
        p = dev->Closed;
        dev->Closed = p->Next;
        AwPipeFree(p);
    }
    if (dev->Config != NULL) {
        ExFreePool(dev->Config);
    }
    dev->Magic = 0;
    ExFreePool(dev);
    if (release != NULL) {
        release(context);
    }
}

void RdcuClAwKeepHandbacks(RDCUCL_DEV *dev, void (*release)(PVOID), PVOID context)
{
    dev->KeepContext = context;
    dev->KeepRelease = release;
}

RDCUCL_STATUS RdcuClAwBind(struct _DEVICE_OBJECT *lower, const ULONG *mask, RDCUCL_DEV **out)
{
    return RdcuClAwBindSized(lower, mask, NULL, NULL, out);
}

RDCUCL_STATUS RdcuClAwBindSized(struct _DEVICE_OBJECT *lower, const ULONG *mask,
                                RDCUCL_AW_SIZE size, PVOID context, RDCUCL_DEV **out)
{
    RDCUCL_DEV *dev;
    RDCUCL_DEV *f;
    UCHAR head[9];
    ULONG got = 0;
    ULONG total;
    ULONG speed;
    ULONG chosen;
    int hs;
    KIRQL irql;
    RDCUCL_STATUS s;

    if (out == NULL) {
        return RDCUCL_E_PARAM;
    }
    *out = NULL;
    if (lower == NULL) {
        return RDCUCL_E_PARAM;
    }
    /* the image held for the session before any request is sent
       (questions 933 and 977) */
    s = AwHold();
    if (s != RDCUCL_OK) {
        return s;
    }
    dev = (RDCUCL_DEV *)AwAlloc(sizeof(*dev));
    if (dev == NULL) {
        return RDCUCL_E_NOMEM;
    }
    dev->Lower = lower;
    dev->MaxTransfer = RDCUCL_AU_DEFAULT_TRANSFER;
    /* one function a device object (question 613): the device object
       reserved before any request is sent, so a second bind sends nothing */
    KeAcquireSpinLock(&AwList, &irql);
    for (f = AwDevs; f != NULL && f->Lower != lower; f = f->Next) {
    }
    if (f == NULL) {
        dev->Next = AwDevs;
        AwDevs = dev;
    }
    KeReleaseSpinLock(&AwList, irql);
    if (f != NULL) {
        ExFreePool(dev);
        return RDCUCL_E_PARAM;
    }
    dev->StackSize = lower->StackSize;
    KeInitializeSpinLock(&dev->Lock);
    KeInitializeDpc(&dev->Dpc, AwDpcRun, dev);
    KeInitializeEvent(&dev->DpcIdle, NotificationEvent, FALSE);
    KeInitializeTimerEx(&dev->DpcTimer, NotificationTimer);

    /* the device descriptor, then the configuration's head and the whole */
    s = AwGetDescriptor(dev, 1, dev->Device, 18, &got);
    if (s == RDCUCL_OK && got != 18) {
        s = RDCUCL_E_IO;
    }
    if (s == RDCUCL_OK) {
        s = AwGetDescriptor(dev, 2, head, 9, &got);
        if (s == RDCUCL_OK && (got != 9 || head[0] < 9 || head[1] != 2)) {
            s = RDCUCL_E_IO;
        }
    }
    if (s == RDCUCL_OK) {
        total = (ULONG)head[2] | ((ULONG)head[3] << 8);
        if (total < 9) {
            s = RDCUCL_E_IO;
        } else {
            dev->Config = (UCHAR *)AwAlloc(total);
            if (dev->Config == NULL) {
                s = RDCUCL_E_NOMEM;
            } else {
                s = AwGetDescriptor(dev, 2, dev->Config, total, &got);
                if (s == RDCUCL_OK && got != total) {
                    s = RDCUCL_E_IO;
                }
                dev->ConfigLength = total;
            }
        }
    }
    if (s == RDCUCL_OK) {
        s = AwSet(dev, mask);
        RdcuClStartTrace("config interfaces bytes status", dev->IfCount, dev->ConfigLength, s, 0);
#if defined(RDCUMD_START_TRACE) || defined(RDCUAU_START_TRACE)
        {
            ULONG length = dev->ConfigLength < 96 ? dev->ConfigLength : 96;
            ULONG offset;

            for (offset = 0; offset < length; offset += 16) {
                ULONG words[4] = {0, 0, 0, 0};
                ULONG byte;

                for (byte = 0; byte < 16 && offset + byte < length; byte++) {
                    words[byte / 4] |= (ULONG)dev->Config[offset + byte] << (8 * (byte % 4));
                }
                RdcuClStartTrace("config bytes", words[0], words[1], words[2], words[3]);
            }
        }
#endif
    }
    if (s == RDCUCL_OK) {
        /* A positive answer identifies High Speed (record 0052,
           section 7). False cannot distinguish SuperSpeed from Full
           Speed, so keep the companions' inference in that case. */
        hs = AwBusHighSpeed(dev);
        speed = RdcuClAuSpeedOf(dev->Config, dev->ConfigLength);
        if (hs > 0) {
            if (speed == RDCUCL_SPEED_SUPER) {
                total = RdcuClAuDropSuperCompanions(dev->Config, dev->ConfigLength);
                if (total == 0) {
                    s = RDCUCL_E_IO;
                } else {
                    dev->ConfigLength = total;
                }
            }
            speed = RDCUCL_SPEED_HIGH;
        } else if (hs == 0 && speed != RDCUCL_SPEED_SUPER) {
            speed = RDCUCL_SPEED_FULL;
        }
        dev->Speed = speed;
    }
    if (s == RDCUCL_OK) {
        speed = dev->Speed;
        if (speed == RDCUCL_SPEED_HIGH) {
            /* a SuperSpeed configuration given at High Speed: its bulk
               endpoints opened at 512, by the copy every select is given
               and the core reads (record 0052, section 5) */
            (void)RdcuClAuFitHighBulk(dev->Config, dev->ConfigLength);
        }
        if (speed == RDCUCL_SPEED_SUPER && AwStreamEndpoint(dev)) {
            AwStreamsAsk(dev);
        }
        if (size != NULL) {
            chosen = size(context, dev->Device, RDCUCL_AU_MAX_TRANSFER);
            if (chosen != 0) {
                dev->MaxTransfer = chosen <= RDCUCL_AU_MAX_TRANSFER ? chosen : RDCUCL_AU_MAX_TRANSFER;
            }
        }
        s = AwSelectConfig(dev);
        RdcuClStartTrace("select config status", s, 0, 0, 0);
    }
    if (s != RDCUCL_OK) {
        AwV1Let(dev);
        AwUnlistDev(dev);
        AwDevFree(dev);
        return s;
    }
    KeAcquireSpinLock(&AwList, &irql);
    dev->Magic = AW_DEV_MAGIC;
    KeReleaseSpinLock(&AwList, irql);
    *out = dev;
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuClAwSetReset(RDCUCL_DEV *dev, const RDCUCL_AW_RESET_OPS *ops, PVOID ctx)
{
    KIRQL irql;

    if (!AwDevValid(dev) || (ops != NULL && ops->Restore != NULL && ops->End == NULL)) {
        return RDCUCL_E_PARAM;
    }
    KeAcquireSpinLock(&dev->Lock, &irql);
    if (dev->Phase != AW_RESET_NONE) {
        KeReleaseSpinLock(&dev->Lock, irql);
        return RDCUCL_E_BUSY;
    }
    dev->ResetOps = ops;
    dev->ResetCtx = ctx;
    KeReleaseSpinLock(&dev->Lock, irql);
    return RDCUCL_OK;
}

/* ------------------------------------------------------------------ */
/* What only reads                                                    */
/* ------------------------------------------------------------------ */

ULONG RdcuClVersion(void)
{
    return RDCUCL_CONTRACT_VERSION;
}

RDCUCL_STATUS RdcuClDevInfo(RDCUCL_DEV *dev, RDCUCL_DEV_INFO *info)
{
    ULONG i;

    if (!AwDevValid(dev) || info == NULL) {
        return RDCUCL_E_PARAM;
    }
    info->Speed = dev->Speed;
    AwCopy(info->Device, dev->Device, 18);
    info->Reserved[0] = 0;
    info->Reserved[1] = 0;
    info->Config = dev->Config;
    info->ConfigLength = dev->ConfigLength;
    info->FirstInterface = dev->First;
    info->InterfaceCount = dev->IfCount;
    for (i = 0; i < 8; i++) {
        info->InterfaceMask[i] = dev->Mask[i];
    }
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuClDevQuery(RDCUCL_DEV *dev, ULONG name, ULONG *value)
{
    if (!AwDevValid(dev) || value == NULL) {
        return RDCUCL_E_PARAM;
    }
    switch (name) {
    case RDCUCL_Q_MAX_TRANSFER:
        *value = dev->MaxTransfer;
        return RDCUCL_OK;
    case RDCUCL_Q_MAX_CONTROL:
        *value = RDCUCL_AU_MAX_CONTROL;
        return RDCUCL_OK;
    default:
        /* RDCUCL_Q_RESUME_STATE has no bus request yet (record 0031,
           section 2) */
        return RDCUCL_E_NOT_SUPPLIED;
    }
}

/* ------------------------------------------------------------------ */
/* The gate                                                           */
/* ------------------------------------------------------------------ */

static RDCUCL_STATUS AwGate(RDCUCL_DEV *dev, ULONG kind, ULONG *phase)
{
    KIRQL irql;
    ULONG ph;
    BOOLEAN ok;

    KeAcquireSpinLock(&dev->Lock, &irql);
    ph = dev->Phase;
    ok = (BOOLEAN)(ph == AW_RESET_NONE || ph == AW_RESET_END);
    if (ph == AW_RESET_BEGIN && kind == AW_G_QUIESCE && dev->InEntry) {
        ok = TRUE;
    }
    if (ph == AW_RESET_RESTORE && kind == AW_G_RESTORE && dev->InEntry) {
        ok = TRUE;
    }
    KeReleaseSpinLock(&dev->Lock, irql);
    if (phase != NULL) {
        *phase = ph;
    }
    return ok ? RDCUCL_OK : RDCUCL_E_BUSY;
}

/* ------------------------------------------------------------------ */
/* The bus frame (draft 0.3; record 0031, section 15)                 */
/* ------------------------------------------------------------------ */

RDCUCL_STATUS RdcuClBusFrame(RDCUCL_DEV *dev, ULONG *frame)
{
    URB urb;
    RDCUCL_STATUS s;

    if (frame != NULL) {
        *frame = 0;
    }
    if (!AwDevValid(dev) || frame == NULL) {
        return RDCUCL_E_PARAM;
    }
    /* nothing asked of the bus while a reset's steps 1 and 2 run */
    if (AwGate(dev, AW_G_OTHER, NULL) != RDCUCL_OK) {
        return RDCUCL_E_BUSY;
    }
    AwZero(&urb, sizeof(urb));
    urb.UrbHeader.Length = (USHORT)sizeof(struct _URB_GET_CURRENT_FRAME_NUMBER);
    urb.UrbHeader.Function = (USHORT)URB_FUNCTION_GET_CURRENT_FRAME_NUMBER;
    s = AwUrbRun(dev, IOCTL_INTERNAL_USB_SUBMIT_URB, &urb, NULL, 0, 0, FALSE, AW_FRAME_MS);
    if (s == RDCUCL_OK) {
        *frame = urb.UrbGetCurrentFrameNumber.FrameNumber;
    }
    return s;
}

/* ------------------------------------------------------------------ */
/* The control transfer (question 602)                                 */
/* ------------------------------------------------------------------ */

static RDCUCL_STATUS AwControl(RDCUCL_DEV *dev, const UCHAR *setup,
                               PVOID buffer, ULONG length, ULONG timeout_ms,
                               ULONG *bytes, BOOLEAN *submitted
#ifdef RDCU_IOS_PERF
                               , RDCU_IOT_ROUTE *route
#endif
                               )
{
    RDCUCL_AU_CONTROL plan;
    URB urb;
    ULONG moved = 0;
    ULONG i;
    ULONG at = 0;
    PVOID buf;
    RDCUCL_STATUS s;

    if (submitted != NULL) {
        *submitted = FALSE;
    }
    if (bytes != NULL) {
        *bytes = 0;
    }
    if (!AwDevValid(dev) || bytes == NULL) {
        return RDCUCL_E_PARAM;
    }
    if (AwGate(dev, AW_G_RESTORE, NULL) != RDCUCL_OK) {
        return RDCUCL_E_BUSY;
    }
    s = RdcuClAuControlPlan(setup, length, (BOOLEAN)(buffer != NULL), timeout_ms, &plan);
    if (s != RDCUCL_OK) {
        return s;
    }
    buf = plan.Length != 0 ? buffer : NULL;
    AwZero(&urb, sizeof(urb));
    urb.UrbHeader.Function = (USHORT)plan.Function;
    switch (plan.Function) {
    case RDCUCL_AU_FN_CONTROL_TRANSFER:
        urb.UrbHeader.Length = (USHORT)sizeof(struct _URB_CONTROL_TRANSFER);
        urb.UrbControlTransfer.PipeHandle = NULL;
        urb.UrbControlTransfer.TransferFlags = plan.TransferFlags | AW_TF_DEFAULT_PIPE;
        urb.UrbControlTransfer.TransferBufferLength = plan.Length;
        urb.UrbControlTransfer.TransferBuffer = buf;
        at = (ULONG)FIELD_OFFSET(URB, UrbControlTransfer.TransferBuffer);
        for (i = 0; i < 8; i++) {
            urb.UrbControlTransfer.SetupPacket[i] = plan.Setup[i];
        }
        break;
    case RDCUCL_AU_FN_VENDOR_DEVICE:
    case RDCUCL_AU_FN_VENDOR_INTERFACE:
    case RDCUCL_AU_FN_VENDOR_ENDPOINT:
    case RDCUCL_AU_FN_VENDOR_OTHER:
    case RDCUCL_AU_FN_CLASS_DEVICE:
    case RDCUCL_AU_FN_CLASS_INTERFACE:
    case RDCUCL_AU_FN_CLASS_ENDPOINT:
    case RDCUCL_AU_FN_CLASS_OTHER:
        urb.UrbHeader.Length = (USHORT)sizeof(struct _URB_CONTROL_VENDOR_OR_CLASS_REQUEST);
        urb.UrbControlVendorClassRequest.TransferFlags = plan.TransferFlags;
        urb.UrbControlVendorClassRequest.TransferBufferLength = plan.Length;
        urb.UrbControlVendorClassRequest.TransferBuffer = buf;
        at = (ULONG)FIELD_OFFSET(URB, UrbControlVendorClassRequest.TransferBuffer);
        urb.UrbControlVendorClassRequest.RequestTypeReservedBits = 0;
        urb.UrbControlVendorClassRequest.Request = plan.Request;
        urb.UrbControlVendorClassRequest.Value = plan.Value;
        urb.UrbControlVendorClassRequest.Index = plan.Index;
        break;
    case RDCUCL_AU_FN_GET_STATUS_DEVICE:
    case RDCUCL_AU_FN_GET_STATUS_INTERFACE:
    case RDCUCL_AU_FN_GET_STATUS_ENDPOINT:
    case RDCUCL_AU_FN_GET_STATUS_OTHER:
        urb.UrbHeader.Length = (USHORT)sizeof(struct _URB_CONTROL_GET_STATUS_REQUEST);
        urb.UrbControlGetStatusRequest.TransferBufferLength = plan.Length;
        urb.UrbControlGetStatusRequest.TransferBuffer = buf;
        at = (ULONG)FIELD_OFFSET(URB, UrbControlGetStatusRequest.TransferBuffer);
        urb.UrbControlGetStatusRequest.Index = plan.Index;
        break;
    case RDCUCL_AU_FN_SET_FEATURE_DEVICE:
    case RDCUCL_AU_FN_SET_FEATURE_INTERFACE:
    case RDCUCL_AU_FN_SET_FEATURE_ENDPOINT:
    case RDCUCL_AU_FN_SET_FEATURE_OTHER:
    case RDCUCL_AU_FN_CLEAR_FEATURE_DEVICE:
    case RDCUCL_AU_FN_CLEAR_FEATURE_INTERFACE:
    case RDCUCL_AU_FN_CLEAR_FEATURE_ENDPOINT:
    case RDCUCL_AU_FN_CLEAR_FEATURE_OTHER:
        urb.UrbHeader.Length = (USHORT)sizeof(struct _URB_CONTROL_FEATURE_REQUEST);
        urb.UrbControlFeatureRequest.FeatureSelector = plan.Value;
        urb.UrbControlFeatureRequest.Index = plan.Index;
        break;
    case RDCUCL_AU_FN_GET_DESCRIPTOR_DEVICE:
    case RDCUCL_AU_FN_GET_DESCRIPTOR_INTERFACE:
    case RDCUCL_AU_FN_GET_DESCRIPTOR_ENDPOINT:
    case RDCUCL_AU_FN_SET_DESCRIPTOR_DEVICE:
    case RDCUCL_AU_FN_SET_DESCRIPTOR_INTERFACE:
    case RDCUCL_AU_FN_SET_DESCRIPTOR_ENDPOINT:
        urb.UrbHeader.Length = (USHORT)sizeof(struct _URB_CONTROL_DESCRIPTOR_REQUEST);
        urb.UrbControlDescriptorRequest.TransferBufferLength = plan.Length;
        urb.UrbControlDescriptorRequest.TransferBuffer = buf;
        at = (ULONG)FIELD_OFFSET(URB, UrbControlDescriptorRequest.TransferBuffer);
        urb.UrbControlDescriptorRequest.Index = plan.DescriptorIndex;
        urb.UrbControlDescriptorRequest.DescriptorType = plan.DescriptorType;
        urb.UrbControlDescriptorRequest.LanguageId = plan.LanguageId;
        break;
    case RDCUCL_AU_FN_GET_CONFIGURATION:
        urb.UrbHeader.Length = (USHORT)sizeof(struct _URB_CONTROL_GET_CONFIGURATION_REQUEST);
        urb.UrbControlGetConfigurationRequest.TransferBufferLength = plan.Length;
        urb.UrbControlGetConfigurationRequest.TransferBuffer = buf;
        at = (ULONG)FIELD_OFFSET(URB, UrbControlGetConfigurationRequest.TransferBuffer);
        break;
    default:
        /* RDCUCL_AU_FN_GET_INTERFACE, the last form the plan gives */
        urb.UrbHeader.Length = (USHORT)sizeof(struct _URB_CONTROL_GET_INTERFACE_REQUEST);
        urb.UrbControlGetInterfaceRequest.TransferBufferLength = plan.Length;
        urb.UrbControlGetInterfaceRequest.TransferBuffer = buf;
        at = (ULONG)FIELD_OFFSET(URB, UrbControlGetInterfaceRequest.TransferBuffer);
        urb.UrbControlGetInterfaceRequest.Interface = plan.Index;
        break;
    }
    /* the data stage through the request's block, so that a request left
       to the stack reaches none of the core's memory (question 931) */
    s = AwUrbRunEx(dev, IOCTL_INTERNAL_USB_SUBMIT_URB, &urb, buf, plan.Length, at,
                   (BOOLEAN)((plan.TransferFlags & RDCUCL_AU_TF_IN) != 0), timeout_ms, NULL, NULL, submitted
#ifdef RDCU_IOS_PERF
                   , route
#endif
                   );
    /* the count the stack gives, in the same field of every form with a
       data stage; none moved without one, nor where the request may not
       have run */
    if (plan.Length != 0 && s != RDCUCL_E_GONE && s != RDCUCL_E_NOMEM && s != RDCUCL_E_PARAM) {
        moved = urb.UrbControlTransfer.TransferBufferLength;
        switch (plan.Function) {
        case RDCUCL_AU_FN_CONTROL_TRANSFER:
            break;
        case RDCUCL_AU_FN_VENDOR_DEVICE:
        case RDCUCL_AU_FN_VENDOR_INTERFACE:
        case RDCUCL_AU_FN_VENDOR_ENDPOINT:
        case RDCUCL_AU_FN_VENDOR_OTHER:
        case RDCUCL_AU_FN_CLASS_DEVICE:
        case RDCUCL_AU_FN_CLASS_INTERFACE:
        case RDCUCL_AU_FN_CLASS_ENDPOINT:
        case RDCUCL_AU_FN_CLASS_OTHER:
            moved = urb.UrbControlVendorClassRequest.TransferBufferLength;
            break;
        case RDCUCL_AU_FN_GET_STATUS_DEVICE:
        case RDCUCL_AU_FN_GET_STATUS_INTERFACE:
        case RDCUCL_AU_FN_GET_STATUS_ENDPOINT:
        case RDCUCL_AU_FN_GET_STATUS_OTHER:
            moved = urb.UrbControlGetStatusRequest.TransferBufferLength;
            break;
        case RDCUCL_AU_FN_GET_CONFIGURATION:
            moved = urb.UrbControlGetConfigurationRequest.TransferBufferLength;
            break;
        case RDCUCL_AU_FN_GET_INTERFACE:
            moved = urb.UrbControlGetInterfaceRequest.TransferBufferLength;
            break;
        default:
            moved = urb.UrbControlDescriptorRequest.TransferBufferLength;
            break;
        }
        if (moved > plan.Length) {
            if ((plan.TransferFlags & RDCUCL_AU_TF_IN) != 0) {
                /* An impossible IN count proves no prefix. */
                if (s == RDCUCL_OK || s == RDCUCL_E_SHORT) {
                    s = RDCUCL_E_BABBLE;
                }
                moved = 0;
            } else {
                moved = plan.Length;
            }
        }
    }
    *bytes = moved;
    return s;
}

RDCUCL_STATUS RdcuClDevControlEx(RDCUCL_DEV *dev, const UCHAR *setup,
                                 PVOID buffer, ULONG length, ULONG timeout_ms, ULONG *bytes,
                                 BOOLEAN *submitted)
{
    return AwControl(dev, setup, buffer, length, timeout_ms, bytes, submitted
#ifdef RDCU_IOS_PERF
                     , NULL
#endif
                     );
}

RDCUCL_STATUS RdcuClDevControl(RDCUCL_DEV *dev, const UCHAR *setup,
                               PVOID buffer, ULONG length, ULONG timeout_ms, ULONG *bytes)
{
    return RdcuClDevControlEx(dev, setup, buffer, length, timeout_ms, bytes, NULL);
}

#ifdef RDCU_IOS_PERF
LONG RdcuIoPerfControl(RDCUCL_DEV *dev, const UCHAR *setup, PVOID buffer,
                       ULONG length, ULONG timeout_ms, ULONG *bytes, RDCU_IOT_ROUTE *route, BOOLEAN *submitted)
{
    return AwControl(dev, setup, buffer, length, timeout_ms, bytes, submitted,
                     RdcuIoPerfActive() ? route : NULL);
}
#endif

/* ------------------------------------------------------------------ */
/* Pipes                                                              */
/* ------------------------------------------------------------------ */

static void AwSlotsFree(AW_SLOT *slots, ULONG count)
{
    ULONG i;

    if (slots != NULL) {
        for (i = 0; i < count; i++) {
            if (slots[i].Irp != NULL) {
                ExFreePool(slots[i].Irp);
            }
            if (slots[i].Urb != NULL) {
                ExFreePool(slots[i].Urb);
            }
        }
        ExFreePool(slots);
    }
}

/* A pipe that was never listed: everything freed. */
static void AwPipeFree(RDCUCL_PIPE *p)
{
    AwSlotsFree(p->Slots, p->SlotCount);
    p->Magic = 0;
    ExFreePool(p);
}

RDCUCL_STATUS RdcuClPipeOpen(RDCUCL_DEV *dev, const UCHAR *endpoint,
                             const RDCUCL_PIPE_CAPS *caps,
                             RDCUCL_PIPE **pipe)
{
    RDCUCL_AU_PIPE au;
    RDCUCL_PIPE *p;
    RDCUCL_PIPE *q;
    AW_IF *f;
    ULONG ifn, alt, idx, i;
    ULONG phase;
    USBD_PIPE_HANDLE handle = NULL;
    USHORT irpsize;
    KIRQL irql;
    BOOLEAN dup = FALSE;

    if (pipe != NULL) {
        *pipe = NULL;
    }
    if (!AwDevValid(dev) || endpoint == NULL || caps == NULL || pipe == NULL) {
        return RDCUCL_E_PARAM;
    }
    if (AwGate(dev, AW_G_RESTORE, &phase) != RDCUCL_OK) {
        return RDCUCL_E_BUSY;
    }
    if (RdcuClAuPipePlace(dev->Config, dev->ConfigLength, endpoint, &ifn, &alt, &idx) != RDCUCL_OK) {
        return RDCUCL_E_PARAM;
    }
    f = AwInSet(dev, ifn) ? AwIfOf(dev, ifn) : NULL;
    if (f == NULL || f->Alt != alt) {
        return RDCUCL_E_PARAM;
    }
    for (i = 0; i < f->Count; i++) {
        if (f->Address[i] == endpoint[2]) {
            handle = f->Handle[i];
        }
    }
    if (handle == NULL) {
        return RDCUCL_E_PARAM;
    }
    /* Interval is not sent: the select gives no interval of the client's,
       so the pipe opens at the descriptor's (record 0031, section 3.3) */
    if (RdcuClAuPipeInit(endpoint, dev->Speed, caps, RDCUCL_AW_SLOTS_MAX, &au) != RDCUCL_OK ||
        au.MaxLength > dev->MaxTransfer ||
        au.MaxPackets > AW_ISO_PACKETS_MAX) {
        return RDCUCL_E_PARAM;
    }
    p = (RDCUCL_PIPE *)AwAlloc(sizeof(*p));
    if (p == NULL) {
        return RDCUCL_E_NOMEM;
    }
    p->Dev = dev;
    p->Au = au;
    p->Handle = handle;
    p->Interface = ifn;
    p->Address = endpoint[2];
    p->EpStreams = RdcuClAuEndpointStreams(dev->Config, dev->ConfigLength, endpoint);
    KeInitializeEvent(&p->Idle, NotificationEvent, FALSE);
    /* one slot a transfer: a slot whose IRP a cancel holds is not finished,
       so not taken again, until the cancel lets go (question 612) */
    p->SlotCount = au.Transfers;
    p->UrbSize = au.Type == RDCUCL_AU_EP_ISOCH
        ? (ULONG)sizeof(struct _URB_ISOCH_TRANSFER) + (au.MaxPackets - 1) * (ULONG)sizeof(USBD_ISO_PACKET_DESCRIPTOR)
        : (ULONG)sizeof(struct _URB_BULK_OR_INTERRUPT_TRANSFER);
    irpsize = IoSizeOfIrp(dev->StackSize);
    p->Slots = (AW_SLOT *)AwAlloc(p->SlotCount * (ULONG)sizeof(AW_SLOT));
    if (p->Slots == NULL) {
        AwPipeFree(p);
        return RDCUCL_E_NOMEM;
    }
    for (i = 0; i < p->SlotCount; i++) {
        AW_SLOT *s = &p->Slots[i];
        s->Pipe = p;
        s->Irp = (PIRP)ExAllocatePoolWithTag(NonPagedPool, irpsize, AW_TAG);
        s->Urb = (PURB)AwAlloc(p->UrbSize);
        if (s->Irp == NULL || s->Urb == NULL) {
            AwPipeFree(p);
            return RDCUCL_E_NOMEM;
        }
        s->Next = p->Free;
        p->Free = s;
    }
    KeAcquireSpinLock(&dev->Lock, &irql);
    for (q = dev->Pipes; q != NULL; q = q->Next) {
        if (q->Address == p->Address) {
            dup = TRUE;
        }
    }
    if (!dup) {
        if (phase == AW_RESET_RESTORE) {
            /* opened by a restore: refuses transfers until the reset's end */
            p->Au.State = RDCUCL_AU_P_GATED;
        }
        p->Magic = AW_PIPE_MAGIC;
        p->Next = dev->Pipes;
        dev->Pipes = p;
    }
    KeReleaseSpinLock(&dev->Lock, irql);
    if (dup) {
        AwPipeFree(p);
        return RDCUCL_E_PARAM;
    }
    KeAcquireSpinLock(&AwList, &irql);
    p->Live = AwPipes;
    AwPipes = p;
    KeReleaseSpinLock(&AwList, irql);
    *pipe = p;
    return RDCUCL_OK;
}

/* ------------------------------------------------------------------ */
/* Transfers                                                          */
/* ------------------------------------------------------------------ */

/* Lock held: a slot whose IRP has ended and that nothing holds goes to
   the function's done list, run by its DPC (a completion never runs
   inside a submit or a cancel, rdcuclle.h). */
static void AwQueue(RDCUCL_DEV *dev, AW_SLOT *s)
{
    if (!s->Ended || s->InSubmit || s->Cancelling != 0) {
        return;
    }
    if (s->State == AW_S_KEPT && s->KeepReady) {
        s->State = AW_S_RETURNED;
    } else if (s->State == AW_S_BUSY) {
        s->State = AW_S_QUEUED;
    } else {
        return;
    }
    s->Next = NULL;
    if (dev->DoneTail != NULL) {
        dev->DoneTail->Next = s;
    } else {
        dev->DoneHead = s;
    }
    dev->DoneTail = s;
    dev->DoneCount++;
    if (!dev->DpcBusy) {
        dev->DpcBusy = TRUE;
        (void)KeInsertQueueDpc(&dev->Dpc, NULL, NULL);
    }
}

/* Lock held. A drain past its VMM bound needs to reconsider slots
   as their submitters, cancellers and callbacks let them go. */
static void AwIdleCheck(RDCUCL_PIPE *p)
{
    if (p->IdleWait == AW_IDLE_PROGRESS ||
        (p->IdleWait == AW_IDLE_DRAINED && p->Pending == 0 && p->Holds == 0)) {
        p->IdleWait = 0;
        (void)KeSetEvent(&p->Idle, IO_NO_INCREMENT, FALSE);
    }
}

static void AwSend(AW_SLOT *s);

/* Lock held: a slot of a held pipe ended with no request sent, as
   cancelled (record 0031, section 16.5), through the done list. */
static void AwNotSent(RDCUCL_DEV *dev, AW_SLOT *s)
{
    AW_P("not-sent slot=%08lx ep=%02lx len=%lu x=%lu", s, s->Pipe->Address, s->Xfer != NULL ? s->Xfer->Length : 0, 0);
    s->State = AW_S_BUSY;
    s->InSubmit = 0;
    s->Ended = 1;
    s->NotSent = 1;
    AwQueue(dev, s);
}

/* Lock held: every transfer waiting on a held pipe ended so. */
static void AwHeldEnd(RDCUCL_PIPE *p)
{
    AW_SLOT *s;

    while (p->HeldHead != NULL) {
        s = p->HeldHead;
        p->HeldHead = s->Next;
        if (p->HeldHead == NULL) {
            p->HeldTail = NULL;
        }
        s->Next = NULL;
        AwNotSent(p->Dev, s);
    }
}

/* A transfer accepted on a held pipe, its URB filled: it waits unsent, in
   the order accepted, until a cancel or a drain ends it (16.5). One whose
   cancel was asked meanwhile, or whose pipe a drain has marked, ends at
   once; one whose pipe is no longer held is sent. Context: deferred or
   work; lock not held. */
static void AwHoldSlot(AW_SLOT *s)
{
    RDCUCL_PIPE *p = s->Pipe;
    RDCUCL_DEV *dev = p->Dev;
    KIRQL irql;
    BOOLEAN send = FALSE;

    KeAcquireSpinLock(&dev->Lock, &irql);
    if (s->CancelAsked || p->Au.State == RDCUCL_AU_P_DRAINING) {
        AwNotSent(dev, s);
    } else if (!p->AckHeld) {
        send = TRUE;
    } else {
        AW_P("held slot=%08lx ep=%02lx", s, p->Address, 0, 0);
        s->State = AW_S_HELD;
        s->InSubmit = 0;
        s->Next = NULL;
        if (p->HeldTail != NULL) {
            p->HeldTail->Next = s;
        } else {
            p->HeldHead = s;
        }
        p->HeldTail = s;
    }
    KeReleaseSpinLock(&dev->Lock, irql);
    if (send) {
        AwSend(s);
    }
}

#if RDCU_AW_INLINE_RETIRE
/* One inline completion on the single-processor NTKERN stack. */
static volatile LONG AwInlineActive;
static volatile LONG AwDrainsActive;

static void AwInlineFinish(RDCUCL_DEV *dev, AW_SLOT *s);

static int AwInterruptsEnabled(void)
{
#ifdef RDCUCL_AW_TEST_HOOKS
    return RdcuAwTestInterruptsEnabled();
#elif defined(_M_IX86)
    ULONG flags;

    __asm {
        pushfd
        pop eax
        mov flags, eax
    }
    return (flags & 0x200) != 0;
#else
    /* Native IOS never enables inline retirement on amd64. */
    return 0;
#endif
}
#endif

/* At or below DISPATCH_LEVEL, with no adapter lock held on entry. */
static NTSTATUS AwSlotDone(PDEVICE_OBJECT unused, PIRP irp, PVOID ctx)
{
    AW_SLOT *s = (AW_SLOT *)ctx;
    RDCUCL_DEV *dev = s->Pipe->Dev;
    KIRQL irql;

#if RDCU_AW_INLINE_RETIRE
    int interruptsEnabled;
#ifdef RDCU_IP_STACK
    RDCU_IP_STACK_SCOPE stack;
    ULONG top;
#endif
#endif

    (void)unused;
    (void)irp;
#ifdef RDCU_IOS_PERF
    if (s->TraceSent != 0) {
        s->TraceIrp = RdcuIoTrNow();
    }
#endif
#if RDCU_AW_INLINE_RETIRE
    interruptsEnabled = AwInterruptsEnabled();
#endif
#if defined(RDCU_IOTR) && defined(RDCUCL_LOG_E9)
    RdcuIoTrUrb();
#endif
    AW_P("done slot=%08lx irp=%08lx urb=%08lx len=%lu", s, s->Irp->IoStatus.Status, s->Urb->UrbHeader.Status,
         s->Urb->UrbBulkOrInterruptTransfer.TransferBufferLength);
    KeAcquireSpinLock(&dev->Lock, &irql);
    s->Ended = 1;
#if RDCU_AW_INLINE_RETIRE
    /* The saved IRQL is the entry level. Owning DpcBusy here keeps
       reentrant answers on the list and makes rundown wait for us.
       A pipe abort can answer another pipe while the lower stack still
       owns its abort serializer. Defer callbacks during a drain on any
       function of this driver. The count excludes aborts sent by other
       drivers on the same controller, which rely on the lower stack's
       completion-ordering assumption and its qualification (0089, 18.3). */
    if (dev->InlineRetire && irql == DISPATCH_LEVEL &&
        interruptsEnabled && dev->InlineRun < AW_DPC_LATE &&
        !dev->DpcBusy && !dev->DpcPaused && !dev->DpcWait && dev->DoneHead == NULL &&
        !dev->Unbound && !dev->Dead && !dev->Handoff && dev->KeptSlots == 0 &&
        s->Pipe->Au.State != RDCUCL_AU_P_DRAINING && !s->Pipe->IdleWait &&
        !dev->InEntry && AwInlineActive == 0 && AwDrainsActive == 0 &&
        s->State == AW_S_BUSY && !s->InSubmit && s->Cancelling == 0 && !s->NotSent) {
        /* InterlockedIncrement returns the new count. */
        if (InterlockedIncrement((LONG *)&AwInlineActive) != 1) {
            (void)InterlockedDecrement((LONG *)&AwInlineActive);
            goto queue;
        }
        dev->InlineRun++;
        dev->DpcBusy = TRUE;
        s->State = AW_S_QUEUED;
        KeReleaseSpinLock(&dev->Lock, irql);
#ifdef RDCU_IP_STACK
        RDCU_IP_READ_ESP(top);
        RdcuIoPerfStackBegin(&stack, RDCU_IP_STACK_INLINE, top);
#endif
        AwInlineFinish(dev, s);
#ifdef RDCU_IP_STACK
        RdcuIoPerfStackEnd(&stack);
#endif
        return STATUS_MORE_PROCESSING_REQUIRED;
    }
queue:
#endif
    AwQueue(dev, s);
    KeReleaseSpinLock(&dev->Lock, irql);
    /* the IRP stays the adapter's, reused for the slot's next transfer */
    return STATUS_MORE_PROCESSING_REQUIRED;
}

/* Sends the slot's URB on its IRP; the slot's InSubmit is set by the
   caller under the lock, the sender's hold. A cancel asked meanwhile is
   made here, still holding, once the IRP is the stack's. The hold is let
   go in the same hold of the lock that found no cancel asked, so a cancel
   asked after it finds no sender and is made by the canceller; one asked
   before is made here, and InSubmit stays set across its IoCancelIrp.
   Context: deferred or work; lock not held. */
static void AwSend(AW_SLOT *s)
{
    RDCUCL_PIPE *p = s->Pipe;
    RDCUCL_DEV *dev = p->Dev;
    PIO_STACK_LOCATION next;
    KIRQL irql;
    BOOLEAN cancel;
#ifdef RDCU_IP_STACK
    ULONG esp;
#endif

    IoInitializeIrp(s->Irp, IoSizeOfIrp(dev->StackSize), dev->StackSize);
    next = IoGetNextIrpStackLocation(s->Irp);
    next->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    next->Parameters.DeviceIoControl.IoControlCode = IOCTL_INTERNAL_USB_SUBMIT_URB;
    next->Parameters.Others.Argument1 = s->Urb;
    IoSetCompletionRoutine(s->Irp, AwSlotDone, s, TRUE, TRUE, TRUE);
    AW_P("send slot=%08lx ep=%02lx len=%lu flags=%lx", s, p->Address,
         s->Urb->UrbBulkOrInterruptTransfer.TransferBufferLength, s->Urb->UrbBulkOrInterruptTransfer.TransferFlags);
#ifdef RDCU_IP_STACK
    RDCU_IP_READ_ESP(esp);
    RdcuIoPerfStackSend(esp);
#endif
#ifdef RDCU_IOS_PERF
    if (s->TraceKind != RDCU_IP_URB_NONE ||
        (s->TraceRoute != NULL && s->TraceRoute->Start != 0)) {
        s->TraceIrp = 0;
        s->TraceSent = RdcuIoTrNow();
    }
#endif
#if defined(RDCUMS_PROBE)
    {
        NTSTATUS called = IoCallDriver(dev->Lower, s->Irp);

        AW_P("sent slot=%08lx call=%08lx", s, called, 0, 0);
    }
#else
    (void)IoCallDriver(dev->Lower, s->Irp);
#endif
#ifdef RDCU_IOS_PERF
    if (s->TraceRoute != NULL) {
        /* InSubmit still owns the slot even for synchronous completion.
           Other senders can finish the call down in a different order. */
        KeAcquireSpinLock(&dev->Lock, &irql);
        if (s->TraceSent != 0 &&
            (s->TraceRoute->First == 0 || s->TraceSent < s->TraceRoute->First)) {
            s->TraceRoute->First = s->TraceSent;
        }
        if (s->TraceData) {
            s->TraceRoute->Urbs++;
        }
        KeReleaseSpinLock(&dev->Lock, irql);
    }
#endif
    KeAcquireSpinLock(&dev->Lock, &irql);
    cancel = (BOOLEAN)(s->CancelAsked && !s->Ended);
    if (!cancel) {
        s->InSubmit = 0;
        AwQueue(dev, s);
        if (p->IdleWait == AW_IDLE_PROGRESS) AwIdleCheck(p);
    }
    KeReleaseSpinLock(&dev->Lock, irql);
    if (!cancel) {
        return;
    }
    /* CancelAsked is set: no later cancel is made, so this is the one */
    (void)IoCancelIrp(s->Irp);
    KeAcquireSpinLock(&dev->Lock, &irql);
    s->InSubmit = 0;
    AwQueue(dev, s);
    if (p->IdleWait == AW_IDLE_PROGRESS) AwIdleCheck(p);
    KeReleaseSpinLock(&dev->Lock, irql);
}

static void AwFillBulk(RDCUCL_PIPE *p, AW_SLOT *s, ULONG flags, PVOID buffer, ULONG length)
{
    PURB u = s->Urb;

    AwZero(u, p->UrbSize);
    u->UrbHeader.Length = (USHORT)sizeof(struct _URB_BULK_OR_INTERRUPT_TRANSFER);
    u->UrbHeader.Function = (USHORT)URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER;
    /* a transfer on a stream on that stream's handle, its zero-length
       packet too (record 0031, section 16.5) */
    u->UrbBulkOrInterruptTransfer.PipeHandle = s->Xfer->StreamId != 0 ? p->Stream[s->Xfer->StreamId - 1] : p->Handle;
    u->UrbBulkOrInterruptTransfer.TransferFlags = flags;
    u->UrbBulkOrInterruptTransfer.TransferBufferLength = length;
    u->UrbBulkOrInterruptTransfer.TransferBuffer = length != 0 ? buffer : NULL;
}

static void AwFillIso(RDCUCL_PIPE *p, AW_SLOT *s, const RDCUCL_XFER *x, ULONG flags)
{
    PURB u = s->Urb;
    ULONG i;

    AwZero(u, p->UrbSize);
    u->UrbHeader.Length = (USHORT)((ULONG)sizeof(struct _URB_ISOCH_TRANSFER) +
                                   (x->PacketCount - 1) * (ULONG)sizeof(USBD_ISO_PACKET_DESCRIPTOR));
    u->UrbHeader.Function = (USHORT)URB_FUNCTION_ISOCH_TRANSFER;
    u->UrbIsochronousTransfer.PipeHandle = p->Handle;
    u->UrbIsochronousTransfer.TransferFlags = flags;
    u->UrbIsochronousTransfer.TransferBufferLength = x->Length;
    u->UrbIsochronousTransfer.TransferBuffer = x->Buffer;
    u->UrbIsochronousTransfer.StartFrame = (flags & RDCUCL_AU_TF_ASAP) != 0 ? 0 : x->StartFrame;
    u->UrbIsochronousTransfer.NumberOfPackets = x->PacketCount;
    for (i = 0; i < x->PacketCount; i++) {
        u->UrbIsochronousTransfer.IsoPacket[i].Offset = x->Packets[i].Offset;
    }
}

static RDCUCL_STATUS AwSubmit(RDCUCL_XFER *x
#ifdef RDCU_IOS_PERF
                              , RDCU_IOT_ROUTE *route, int data, ULONG kind, RDCU_IOTICK *statusIrp
#endif
                              )
{
    RDCUCL_PIPE *p;
    RDCUCL_DEV *dev;
    AW_SLOT *s;
    RDCUCL_AU_BULK bulk;
    ULONG isoflags = 0;
    KIRQL irql;
    BOOLEAN held;
    RDCUCL_STATUS r;

    if (x == NULL || !AwPipeValid(x->Pipe)) {
        return RDCUCL_E_PARAM;
    }
    p = x->Pipe;
    dev = p->Dev;
    KeAcquireSpinLock(&dev->Lock, &irql);
    /* A dead function or a boot handoff admits no further transfers. */
    r = (dev->Dead || dev->Handoff) ? RDCUCL_E_REFUSED : RdcuClAuAdmit(&p->Au, x);
    if (r == RDCUCL_OK && p->Free == NULL) {
        /* not reached: Transfers admitted at most, a slot each, freed
           before its Complete runs */
        RdcuClAuRetire(&p->Au);
        r = RDCUCL_E_BUSY;
    }
    if (r != RDCUCL_OK) {
        KeReleaseSpinLock(&dev->Lock, irql);
        AW_P("refused ep=%02lx len=%lu r=%ld", p->Address, x->Length, (long)r, 0);
        return r;
    }
    s = p->Free;
    p->Free = s->Next;
    s->Next = NULL;
    s->State = AW_S_BUSY;
    s->Xfer = x;
#ifdef RDCU_IOS_PERF
    s->TraceRoute = route;
    s->TraceSent = s->TraceIrp = 0;
    s->TraceData = (UCHAR)data;
    s->TraceKind = (UCHAR)kind;
    s->TraceStatusIrp = statusIrp;
#endif
    s->Gen = ++dev->Gen;
    s->Phase = AW_PH_DATA;
    s->Ended = 0;
    s->CancelAsked = 0;
    s->InSubmit = 1;
    s->DataActual = 0;
    s->NotSent = 0;
    /* an acknowledged pipe held after a cancel admits and does not send
       (record 0031, section 16.5) */
    held = (BOOLEAN)(p->AckHeld != 0);
    p->Pending++;
    x->Lower[0] = s;
    x->Lower[1] = (PVOID)(ULONG_PTR)s->Gen;
    KeReleaseSpinLock(&dev->Lock, irql);

    x->Status = RDCUCL_OK;
    x->Actual = 0;
    if (p->Au.Type == RDCUCL_AU_EP_ISOCH) {
        (void)RdcuClAuIsoPlan(&p->Au, x, &isoflags);
        AwFillIso(p, s, x, isoflags);
        s->Zlp = 0;
    } else {
        RdcuClAuBulkPlan(&p->Au, x, &bulk);
        s->Zlp = (UCHAR)bulk.ZeroPacket;
        AwFillBulk(p, s, bulk.TransferFlags, x->Buffer, x->Length);
    }
    if (held) {
        AwHoldSlot(s);
    } else {
        AwSend(s);
    }
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuClXferSubmit(RDCUCL_XFER *x)
{
#ifdef RDCU_IOS_PERF
    return AwSubmit(x, NULL, 0, RDCU_IP_URB_NONE, NULL);
#else
    return AwSubmit(x);
#endif
}

#ifdef RDCU_IOS_PERF
LONG RdcuIoPerfSubmit(RDCUCL_XFER *x, RDCU_IOT_ROUTE *route, int data)
{
    return AwSubmit(x, RdcuIoPerfActive() ? route : NULL, data,
                    RDCU_IP_URB_NONE, NULL);
}

/* Deferred or work, with no adapter lock held. The engine owns StatusIrp
   through the completion callback and reads it there before reusing X. */
LONG RdcuIoPerfUasSubmit(RDCUCL_XFER *x, RDCU_IOT_ROUTE *route, ULONG kind,
                        RDCU_IOTICK *statusIrp)
{
    if (!RdcuIoPerfActive()) {
        return RdcuClXferSubmit(x);
    }
    return AwSubmit(x, route, kind == RDCU_IP_URB_DATA, kind, statusIrp);
}

/* DISPATCH_LEVEL, no adapter lock held. The legacy queue metric measures
   the wait for a DPC to start. A slot can finish during that DPC run. */
static void AwPerfRetire(AW_SLOT *s, RDCU_IOTICK at, int inlineRetire)
{
    RDCU_IOT_ROUTE *r = s->TraceRoute;
    RDCU_IOTICK irp = s->TraceIrp;
    RDCUCL_DEV *dev = s->Pipe->Dev;
    int data = r != NULL && r->Start != 0 && s->TraceData &&
               irp >= s->TraceSent;
    KIRQL irql;

    if (irp == 0) {
        return;
    }
    if (s->TraceKind != RDCU_IP_URB_NONE) {
        RDCU_IOTICK retired = RdcuIoTrNow();

        if (s->TraceStatusIrp != NULL) {
            *s->TraceStatusIrp = irp;
        }
        RdcuIoPerfUrb(s->TraceKind, s->TraceSent, irp, retired, inlineRetire);
    }
    s->TraceIrp = 0;
    if (r != NULL && r->Start != 0) {
        KeAcquireSpinLock(&dev->Lock, &irql);
        if (data) {
            r->DataTicks += irp - s->TraceSent;
            r->DataSamples++;
        }
        if (at < irp) {
            at = irp;
        }
        r->QueueTicks += at - irp;
        r->QueueSamples++;
        r->LastDpc = at;
        KeReleaseSpinLock(&dev->Lock, irql);
    }
    if (data) {
        RdcuIoPerfLeg(irp - s->TraceSent);
    }
}
#endif

#ifdef RDCUAU_START_TRACE
/* F9: sample payload-bearing completions before the adapter maps them.
   Context: deferred, in AwFinish; the device lock is not held. */
static void AwTraceIsoIn(AW_SLOT *s)
{
    RDCUCL_PIPE *p = s->Pipe;
    struct _URB_ISOCH_TRANSFER *iso = &s->Urb->UrbIsochronousTransfer;
    ULONG i;

    if (!p->Au.In || p->IsoTraceSamples >= 4 || s->Xfer->PacketCount != 8) {
        return;
    }
    /* Save the sample budget for completions with payload. */
    for (i = 0; i < 8 && iso->IsoPacket[i].Length == 0; i++) {
    }
    if (i == 8) {
        return;
    }
    p->IsoTraceSamples++;
    RdcuClStartTrace("iso in frame packets bytes errors", iso->StartFrame, iso->NumberOfPackets,
                     iso->TransferBufferLength, iso->ErrorCount);
    for (i = 0; i < 8; i++) {
        const USBD_ISO_PACKET_DESCRIPTOR *packet = &iso->IsoPacket[i];

        RdcuClStartTrace("iso in index offset bytes status", i, packet->Offset, packet->Length,
                         (ULONG)packet->Status);
    }
}
#endif

/* A slot's transfer ended: its answer mapped, the zero-length packet sent
   after the data where it is owed, else the transfer completed.
   Context: deferred at DISPATCH_LEVEL; lock not held. */
static int AwFinish(AW_SLOT *s)
{
    RDCUCL_PIPE *p = s->Pipe;
    RDCUCL_DEV *dev = p->Dev;
    RDCUCL_XFER *x = s->Xfer;
    PURB u = s->Urb;
    RDCUCL_STATUS st;
    RDCUCL_STATUS result;
    ULONG actual;
    ULONG i;
    KIRQL irql;
    BOOLEAN zlp = FALSE;
    BOOLEAN dropped = FALSE;

    st = s->NotSent ? RDCUCL_E_CANCELLED
                    : RdcuClAuMapStatus((ULONG)s->Irp->IoStatus.Status, (ULONG)u->UrbHeader.Status,
                                        RDCUCL_AU_HOW_NONE);
    if (s->NotSent) {
        /* a transfer of a held pipe ended before it was sent (record
           0031, section 16.5): no request ran */
        s->NotSent = 0;
        /* a zero-length packet held after its data keeps the data's bytes */
        actual = s->Phase == AW_PH_ZLP ? s->DataActual : 0UL;
        result = RDCUCL_E_CANCELLED;
    } else if (p->Au.Type == RDCUCL_AU_EP_ISOCH) {
#ifdef RDCUAU_START_TRACE
        if (st == RDCUCL_OK) {
            AwTraceIsoIn(s);
        }
#endif
        for (i = 0; i < x->PacketCount; i++) {
            (void)RdcuClAuIsoPacketEnd(&p->Au, &x->Packets[i],
                                       (ULONG)u->UrbIsochronousTransfer.IsoPacket[i].Status,
                                       u->UrbIsochronousTransfer.IsoPacket[i].Length);
        }
        /* draft 0.3: a transfer that did not run delivers no packet, and
           the frame the stack placed it at goes back (record 0031,
           section 15) */
        result = RdcuClAuIsoEnd(x, st, u->UrbIsochronousTransfer.StartFrame, &actual);
    } else if (s->Phase == AW_PH_DATA) {
        actual = u->UrbBulkOrInterruptTransfer.TransferBufferLength;
        if (s->Zlp && st == RDCUCL_OK) {
            /* the zero-length packet, unless the transfer is being
               cancelled or its pipe drained: then it ends cancelled, its
               data's bytes kept (question 604) */
            KeAcquireSpinLock(&dev->Lock, &irql);
            if (!s->CancelAsked && s->Cancelling == 0 && p->Au.State != RDCUCL_AU_P_DRAINING && p->AckHeld) {
                /* a held pipe sends nothing, its zero-length packet
                   included: the packet waits with the transfers held, and
                   a cancel or a drain ends it, its data's bytes kept
                   (record 0031, section 16.5) */
                s->Phase = AW_PH_ZLP;
#ifdef RDCU_IOS_PERF
                s->TraceData = 0;
#endif
                s->DataActual = actual > x->Length ? x->Length : actual;
                s->State = AW_S_HELD;
                s->Ended = 0;
                s->InSubmit = 0;
                s->Next = NULL;
                if (p->HeldTail != NULL) {
                    p->HeldTail->Next = s;
                } else {
                    p->HeldHead = s;
                }
                p->HeldTail = s;
                KeReleaseSpinLock(&dev->Lock, irql);
                return 0;
            }
            if (!s->CancelAsked && s->Cancelling == 0 && p->Au.State != RDCUCL_AU_P_DRAINING) {
                zlp = TRUE;
                s->Phase = AW_PH_ZLP;
#ifdef RDCU_IOS_PERF
                s->TraceData = 0;
#endif
                s->DataActual = actual > x->Length ? x->Length : actual;
                s->State = AW_S_BUSY;
                s->Ended = 0;
                s->InSubmit = 1;
            } else {
                dropped = TRUE;
            }
            KeReleaseSpinLock(&dev->Lock, irql);
            if (zlp) {
                AwFillBulk(p, s, 0, NULL, 0);
                AwSend(s);
                return 0;
            }
        }
        result = RdcuClAuBulkEnd(&p->Au, x, st, RDCUCL_OK, &actual);
        if (dropped) {
            result = RDCUCL_E_CANCELLED;
        }
    } else {
        actual = s->DataActual;
        result = RdcuClAuBulkEnd(&p->Au, x, RDCUCL_OK, st, &actual);
    }

    /* the slot free before Complete runs, so that a core that submits
       again from it finds one; no cancel holds it (AwQueue) */
    KeAcquireSpinLock(&dev->Lock, &irql);
    RdcuClAuRetire(&p->Au);
    s->Xfer = NULL;
    s->State = AW_S_FREE;
    s->Next = p->Free;
    p->Free = s;
    KeReleaseSpinLock(&dev->Lock, irql);

    x->Status = result;
    x->Actual = actual;
    x->Complete(x);

    KeAcquireSpinLock(&dev->Lock, &irql);
    p->Pending--;
    AwIdleCheck(p);
    KeReleaseSpinLock(&dev->Lock, irql);
    return 1;
}

/* The pipe stays dead. Reclaim this slot's storage without sending any
   more traffic or retiring it from the drain's count a second time. */
static void AwHandback(AW_SLOT *s)
{
    RDCUCL_DEV *dev = s->Pipe->Dev;
    RDCUCL_XFER *x = s->Xfer;
    RDCUCL_STATUS st;
    KIRQL irql;

    st = RdcuClAuMapStatus((ULONG)s->Irp->IoStatus.Status,
                          (ULONG)s->Urb->UrbHeader.Status, RDCUCL_AU_HOW_NONE);
    ExFreePool(s->Irp);
    ExFreePool(s->Urb);
    KeAcquireSpinLock(&dev->Lock, &irql);
    s->Irp = NULL;
    s->Urb = NULL;
    s->Xfer = NULL;
    KeReleaseSpinLock(&dev->Lock, irql);
    x->Status = st == RDCUCL_E_GONE ? RDCUCL_E_HANDBACK_GONE : RDCUCL_E_HANDBACK;
    x->Actual = 0;
    x->Complete(x);

    KeAcquireSpinLock(&dev->Lock, &irql);
    --dev->KeptSlots;
    KeReleaseSpinLock(&dev->Lock, irql);
}

/* Lock held. A waiter for the DPC's last run (the drain, the unbind)
   must not depend on the pause's timer: the VMM can lose its timer
   during removal. A run the timer has already queued is left to it. */
static void AwDpcResume(RDCUCL_DEV *dev)
{
    if (dev->DpcPaused && KeCancelTimer(&dev->DpcTimer)) {
        dev->DpcPaused = FALSE;
        (void)KeInsertQueueDpc(&dev->Dpc, NULL, NULL);
    }
}

/* The last touch of a run with an empty list. A waiter may release
   the device as soon as it sees the run end. Enter with the lock held. */
static void AwDpcEnd(RDCUCL_DEV *dev, KIRQL irql)
{
    BOOLEAN freeIt = (BOOLEAN)(dev->Unbound && dev->KeptSlots == 0);

    dev->DpcBusy = FALSE;
    if (dev->DpcWait) {
        dev->DpcWait = FALSE;
        (void)KeSetEvent(&dev->DpcIdle, IO_NO_INCREMENT, FALSE);
    }
    KeReleaseSpinLock(&dev->Lock, irql);
    if (freeIt) {
        AwDevFree(dev);
    }
}

#if RDCU_AW_INLINE_RETIRE
/* The busy mark belongs to this one slot. Work published by its callback
   has to take the DPC's bounded path even if it is already on the list. */
static void AwInlineFinish(RDCUCL_DEV *dev, AW_SLOT *s)
{
    KIRQL irql;
#ifdef RDCU_IOTR
    RDCU_IOTICK start = RdcuIoTrNow();
#endif
#ifdef RDCU_IOS_PERF
    int measure = RdcuIoPerfActive();
    ULONG retired;

    if (measure) {
        AwPerfRetire(s, start, 1);
    }
    retired = (ULONG)AwFinish(s);
#else
    (void)AwFinish(s);
#endif
    (void)InterlockedDecrement((LONG *)&AwInlineActive);
    KeAcquireSpinLock(&dev->Lock, &irql);
#ifdef RDCU_IOS_PERF
    if (measure) {
        RdcuIoPerfAdapter(retired);
    }
#endif
    if (dev->DoneHead != NULL) {
        (void)KeInsertQueueDpc(&dev->Dpc, NULL, NULL);
        KeReleaseSpinLock(&dev->Lock, irql);
    } else {
        AwDpcEnd(dev, irql);
    }
#if defined(RDCU_IOTR) && defined(RDCUCL_LOG_E9)
    RdcuIoTrTurn(RDCU_IOT_URB, start, 1, 1, 0, 0);
#endif
}
#endif

static VOID AwDpcRun(PKDPC dpc, PVOID ctx, PVOID a1, PVOID a2)
{
    RDCUCL_DEV *dev = (RDCUCL_DEV *)ctx;
    AW_SLOT *s;
    KIRQL irql;
    ULONG budget;
    LARGE_INTEGER due;
#ifdef RDCU_IOTR
    RDCU_IOTICK start = RdcuIoTrNow();
#ifdef RDCUCL_LOG_E9
    ULONG items = 0, done = 0;
#endif
#ifdef RDCU_IOS_PERF
    ULONG retired = 0;
    int measure = RdcuIoPerfActive();
#endif
#endif

#ifdef RDCU_IP_STACK
    RDCU_IP_STACK_SCOPE stack;
    ULONG top;

    RDCU_IP_READ_ESP(top);
    RdcuIoPerfStackBegin(&stack, RDCU_IP_STACK_DPC, top);
#endif
    (void)dpc;
    (void)a1;
    (void)a2;
    KeAcquireSpinLock(&dev->Lock, &irql);
    dev->DpcPaused = FALSE;
#if RDCU_AW_INLINE_RETIRE
    /* The DPC keeps ownership through any budget pause. */
    dev->InlineRun = 0;
#endif
    budget = dev->DoneCount + AW_DPC_LATE;
    KeReleaseSpinLock(&dev->Lock, irql);
    for (;;) {
        KeAcquireSpinLock(&dev->Lock, &irql);
        s = dev->DoneHead;
        if (s != NULL && budget == 0 && !dev->DpcWait) {
            /* Slots answered during this run (a lower stack completing
               inside IoCallDriver, a core submitting from its completion)
               wait for the timer: DpcBusy stays set, so the drain and the
               unbind still see one run in progress (record 0089, section
               17). An unbind waiting for the last run gets it whole. */
            dev->DpcPaused = TRUE;
            due.QuadPart = -10000;
            (void)KeSetTimer(&dev->DpcTimer, due, &dev->Dpc);
#ifdef RDCU_IOS_PERF
            if (measure) {
                RdcuIoPerfAdapter(retired);
            }
#endif
            KeReleaseSpinLock(&dev->Lock, irql);
#if defined(RDCU_IOTR) && defined(RDCUCL_LOG_E9)
            RdcuIoTrTurn(RDCU_IOT_URB, start, items, done, 1, 0);
#endif
#ifdef RDCU_IP_STACK
            RdcuIoPerfStackEnd(&stack);
#endif
            return;
        }
        if (s == NULL) {
#ifdef RDCU_IOS_PERF
            /* Publish the turn before unbind can observe the DPC drained. */
            if (measure) {
                RdcuIoPerfAdapter(retired);
            }
#endif
            AwDpcEnd(dev, irql);
#if defined(RDCU_IOTR) && defined(RDCUCL_LOG_E9)
            RdcuIoTrTurn(RDCU_IOT_URB, start, items, done, 0, 0);
#endif
#ifdef RDCU_IP_STACK
            RdcuIoPerfStackEnd(&stack);
#endif
            return;
        }
        dev->DoneHead = s->Next;
        if (dev->DoneHead == NULL) {
            dev->DoneTail = NULL;
        }
        dev->DoneCount--;
        budget--;
#if defined(RDCU_IOTR) && defined(RDCUCL_LOG_E9)
        items++;
        done += !s->NotSent;
#endif
        KeReleaseSpinLock(&dev->Lock, irql);
#ifdef RDCU_IOS_PERF
        if (measure) {
            AwPerfRetire(s, start, 0);
        }
#endif
        if (s->State == AW_S_RETURNED) {
            AwHandback(s);
        } else {
#ifdef RDCU_IOS_PERF
            if (AwFinish(s) && measure) {
                retired++;
            }
#else
            (void)AwFinish(s);
#endif
        }
    }
}

void RdcuClXferCancel(RDCUCL_XFER *x)
{
    RDCUCL_PIPE *p;
    RDCUCL_DEV *dev;
    AW_SLOT *s;
    KIRQL irql;
    BOOLEAN hold = FALSE;

    if (x == NULL || !AwPipeValid(x->Pipe)) {
        return;
    }
    p = x->Pipe;
    dev = p->Dev;
    KeAcquireSpinLock(&dev->Lock, &irql);
    s = (AW_SLOT *)x->Lower[0];
    /* the transfer named, by its slot and its submission: one no longer
       the layer below's, or already asked, does nothing */
    if (s != NULL && s >= p->Slots && s < p->Slots + p->SlotCount && s->Xfer == x &&
        s->Gen == (ULONG)(ULONG_PTR)x->Lower[1] &&
        (s->State == AW_S_BUSY || s->State == AW_S_QUEUED || s->State == AW_S_HELD) && !s->CancelAsked) {
        /* asked while its data's URB waits on the done list: no
           zero-length packet follows it */
        s->CancelAsked = 1;
        /* an acknowledged pipe is held after a cancel, whether or not it
           ends a transfer at the bus (rdcuclle.h; record 0031, section
           16.5) */
        if (p->Acked) {
            p->AckHeld = 1;
        }
        if (s->State == AW_S_HELD) {
            /* never sent: ended here, through the done list */
            AW_SLOT **pp = &p->HeldHead;
            AW_SLOT *prev = NULL;
            while (*pp != s) {
                prev = *pp;
                pp = &(*pp)->Next;
            }
            *pp = s->Next;
            if (p->HeldTail == s) {
                p->HeldTail = prev;
            }
            s->Next = NULL;
            AwNotSent(dev, s);
        } else if (s->State == AW_S_BUSY && !s->InSubmit && !s->Ended) {
            /* (where a send runs, its sender cancels once the IRP is the
               stack's) */
            s->Cancelling++;
            p->Holds++;
            hold = TRUE;
        }
    }
    KeReleaseSpinLock(&dev->Lock, irql);
    if (!hold) {
        return;
    }
    /* one IRP a transfer: the cancel ends this transfer and no other; the
       hold keeps the slot from being finished and its IRP sent again until
       IoCancelIrp has returned */
    (void)IoCancelIrp(s->Irp);
    KeAcquireSpinLock(&dev->Lock, &irql);
    s->Cancelling--;
    p->Holds--;
    /* an end that came while the IRP was held is queued now */
    AwQueue(dev, s);
    AwIdleCheck(p);
    KeReleaseSpinLock(&dev->Lock, irql);
}

/* ------------------------------------------------------------------ */
/* Drains                                                             */
/* ------------------------------------------------------------------ */

/* Lock held. Put the slots still owned by the stack on *list, through
   Next. Stop traffic on the function even if the stack returns a slot
   later. Only an opted-in binding can reclaim a kept slot. */
static ULONG AwKeep(RDCUCL_PIPE *p, AW_SLOT **list)
{
    RDCUCL_DEV *dev = p->Dev;
    AW_SLOT *s;
    ULONG i;
    ULONG n = 0;

    for (i = 0; i < p->SlotCount; i++) {
        s = &p->Slots[i];
        /* one a sender or a canceller holds is theirs a moment more; one
           that has ended goes to the DPC */
        if (s->State == AW_S_BUSY && !s->Ended && !s->InSubmit && s->Cancelling == 0) {
            s->State = AW_S_KEPT;
#ifdef RDCU_IOS_PERF
            s->TraceRoute = NULL;
#endif
            s->Next = *list;
            *list = s;
            n++;
        }
    }
    if (n != 0) {
        p->Kept = 1;
        dev->KeptSlots += n;
        dev->Dead = TRUE;
    }
    return n;
}

/* Every transfer of a pipe already marked draining completed: ABORT_PIPE
   sent, and sent again every slice while one is still accepted, since a
   submit admitted before the mark may reach the stack after an abort,
   until AW_DRAIN_MS has passed; then each transfer the stack still holds
   is kept (AwKeep) and completed RDCUCL_E_KEPT, Actual 0, as rdcuclle.h's
   drain rule has it (question 932). Each abort waits at most what is left
   of AW_DRAIN_MS (then AW_CANCEL_MS after its cancel), and none is sent
   once it has passed, so the drain ends within AW_DRAIN_MS, AW_CANCEL_MS
   and a slice, plus whatever time IoCallDriver and IoCancelIrp themselves
   take past that (no bound here covers a call that does not return).
   With stall waits, count slices and give each abort at most one slice.
   After an abort times out or the device is gone, go directly to keeping
   slots and waiting for any ownership transitions still in progress.
   RDCUCL_E_KEPT when a transfer of the pipe is kept, by this drain or one
   before; else RDCUCL_OK. Context: work; lock not held. */
static RDCUCL_STATUS AwDrain(RDCUCL_PIPE *p)
{
    RDCUCL_DEV *dev = p->Dev;
    URB urb;
    PVOID idle = &p->Idle;
    KIRQL irql;
    AW_SLOT *kept;
    AW_SLOT *s;
    RDCUCL_XFER *x;
    ULONGLONG start;
    ULONGLONG gone;
    ULONG slices = AW_DRAIN_MS / AW_DRAIN_SLICE_MS;
    ULONG left;
    RDCUCL_STATUS abortStatus;
    ULONG i;
    BOOLEAN late;
    BOOLEAN dead;
    UCHAR was;

#if RDCU_AW_INLINE_RETIRE
    (void)InterlockedIncrement((LONG *)&AwDrainsActive);
#endif
    start = dev->StallWaits ? 0 : KeQueryInterruptTime();
    for (;;) {
        BOOLEAN stalls = dev->StallWaits;

        if (stalls) {
            late = (BOOLEAN)(slices == 0);
            left = AW_DRAIN_SLICE_MS;
        } else {
            /* in 100 ns units, so no 64-bit division is linked */
            gone = KeQueryInterruptTime() - start;
            late = (BOOLEAN)(gone >= (ULONGLONG)AW_DRAIN_MS * 10000UL);
            left = late ? 0UL : (ULONG)((ULONGLONG)AW_DRAIN_MS * 10000UL - gone) / 10000UL + 1UL;
        }
        kept = NULL;
        KeAcquireSpinLock(&dev->Lock, &irql);
        /* the transfers waiting on a held pipe, which no stack holds,
           ended by the drain itself (record 0031, section 16.6) */
        AwDpcResume(dev);
        AwHeldEnd(p);
        if (p->Pending == 0 && p->Holds == 0) {
            was = p->Kept;
#if RDCU_AW_INLINE_RETIRE
            (void)InterlockedDecrement((LONG *)&AwDrainsActive);
#endif
            KeReleaseSpinLock(&dev->Lock, irql);
            return was ? RDCUCL_E_KEPT : RDCUCL_OK;
        }
        if (late) {
            (void)AwKeep(p, &kept);
        }
        dead = dev->Dead;
        KeClearEvent(&p->Idle);
        p->IdleWait = (UCHAR)(stalls && late ? AW_IDLE_PROGRESS : AW_IDLE_DRAINED);
        KeReleaseSpinLock(&dev->Lock, irql);
        /* each kept transfer completed once, outside every lock, as the
           DPC completes the others (the drain's own context may wait;
           rdcuclle.h allows a completion in a work-context wait of the
           layer below) */
        while (kept != NULL) {
            s = kept;
            kept = s->Next;
            KeAcquireSpinLock(&dev->Lock, &irql);
            x = s->Xfer;
            if (dev->KeepRelease == NULL) {
                s->Xfer = NULL;
            }
            RdcuClAuRetire(&p->Au);
            KeReleaseSpinLock(&dev->Lock, irql);
            x->Status = dev->KeepRelease != NULL ? RDCUCL_E_KEPT_PENDING : RDCUCL_E_KEPT;
            x->Actual = 0;
            if (p->Au.Type == RDCUCL_AU_EP_ISOCH) {
                /* a transfer that did not run: every packet has its status
                   and no bytes (rdcuclle.h, as AwFinish gives them) */
                for (i = 0; i < x->PacketCount; i++) {
                    x->Packets[i].Status = x->Status;
                    x->Packets[i].Actual = 0;
                }
            }
            x->Complete(x);
            KeAcquireSpinLock(&dev->Lock, &irql);
            if (dev->KeepRelease != NULL) {
                s->KeepReady = 1;
                AwQueue(dev, s);
            }
            p->Pending--;
            AwIdleCheck(p);
            KeReleaseSpinLock(&dev->Lock, irql);
        }
        if (!dead && !late) {
            AwZero(&urb, sizeof(urb));
            urb.UrbHeader.Length = (USHORT)sizeof(struct _URB_PIPE_REQUEST);
            urb.UrbHeader.Function = (USHORT)URB_FUNCTION_ABORT_PIPE;
            urb.UrbPipeRequest.PipeHandle = p->Handle;
            abortStatus = AwUrbRun(dev, IOCTL_INTERNAL_USB_SUBMIT_URB, &urb, NULL, 0, 0, FALSE, left);
            if (dev->StallWaits && (abortStatus == RDCUCL_E_TIMEOUT || abortStatus == RDCUCL_E_GONE)) {
                /* The abort exhausted its own wait or the device is gone.
                   Keep outstanding slots on the next pass. */
                slices = 0;
                continue;
            }
        }
        if (dev->StallWaits) {
            /* Recompute the idle condition if teardown switched modes
               while the abort was running. */
            if (!stalls) continue;
            if (late) {
                /* Only in-progress send, cancel or completion work can
                   still own slots. Its handback wakes this pass. */
                RdcuClAwWaitSignal(&p->Idle);
            } else {
                --slices;
                (void)RdcuClAwStallWait(&p->Idle, NULL, AW_DRAIN_SLICE_MS);
            }
        } else {
            (void)RdcuClAwWaitMs(1, &idle, AW_DRAIN_SLICE_MS);
        }
    }
}

/* CLOSE_STATIC_STREAMS on a pipe's own handle (record 0031, section
   16.8): its answer mapped; nothing sent once the function is dead.
   Context: work; lock not held. */
static RDCUCL_STATUS AwStreamsCloseReq(RDCUCL_PIPE *p)
{
    URB urb;

    AwZero(&urb, sizeof(urb));
    urb.UrbHeader.Length = (USHORT)sizeof(struct _URB_PIPE_REQUEST);
    urb.UrbHeader.Function = (USHORT)RDCUCL_AU_FN_CLOSE_STATIC_STREAMS;
    urb.UrbPipeRequest.PipeHandle = p->Handle;
    return AwUrbRun(p->Dev, IOCTL_INTERNAL_USB_SUBMIT_URB, &urb, NULL, 0, 0, FALSE, 0);
}

/* Close a drained pipe. A pipe with a kept slot lives on the closed list
   until unbind and any supported handback have ended.
   Context: work; lock not held. */
static void AwClose(RDCUCL_PIPE *p)
{
    RDCUCL_DEV *dev = p->Dev;
    RDCUCL_PIPE **pp;
    AW_SLOT *slots;
    ULONG count;
    KIRQL irql;
    UCHAR kept;

    /* its streams closed first, unless a transfer of it is kept or the
       function is dead (record 0031, section 16.8) */
    if (p->Au.Streams != 0 && !p->Kept) {
        (void)AwStreamsCloseReq(p);
    }
    KeAcquireSpinLock(&dev->Lock, &irql);
    p->Au.Streams = 0;
    p->Acked = 0;
    p->AckHeld = 0;
    for (pp = &dev->Pipes; *pp != NULL && *pp != p; pp = &(*pp)->Next) {
    }
    if (*pp != NULL) {
        *pp = p->Next;
    }
    p->Au.State = RDCUCL_AU_P_CLOSED;
    slots = p->Slots;
    count = p->SlotCount;
    kept = p->Kept;
    if (!kept) {
        p->Slots = NULL;
        p->SlotCount = 0;
    }
    p->Free = NULL;
    p->Next = dev->Closed;
    dev->Closed = p;
    KeReleaseSpinLock(&dev->Lock, irql);
    if (!kept) {
        AwSlotsFree(slots, count);
    }
}

/* Marks every pipe of the function, or of one interface (ifn below 256),
   draining; then drains and closes them. RDCUCL_E_KEPT when a drain kept
   a transfer (question 932), else RDCUCL_OK. Context: work. */
static RDCUCL_STATUS AwCloseAll(RDCUCL_DEV *dev, ULONG ifn)
{
    RDCUCL_PIPE *p;
    KIRQL irql;
    RDCUCL_STATUS s = RDCUCL_OK;

    KeAcquireSpinLock(&dev->Lock, &irql);
    for (p = dev->Pipes; p != NULL; p = p->Next) {
        if (ifn >= 256 || p->Interface == ifn) {
            p->Au.State = RDCUCL_AU_P_DRAINING;
            p->Closing = 1;
            p->Drained = 0;
        }
    }
    KeReleaseSpinLock(&dev->Lock, irql);
    /* every pipe drained before any is closed, so a completion of one
       that submits to another meets a handle that refuses it */
    for (;;) {
        KeAcquireSpinLock(&dev->Lock, &irql);
        for (p = dev->Pipes; p != NULL && (!p->Closing || p->Drained); p = p->Next) {
        }
        if (p != NULL) {
            p->Drained = 1;
        }
        KeReleaseSpinLock(&dev->Lock, irql);
        if (p == NULL) {
            break;
        }
        if (AwDrain(p) == RDCUCL_E_KEPT) {
            s = RDCUCL_E_KEPT;
        }
    }
    for (;;) {
        KeAcquireSpinLock(&dev->Lock, &irql);
        for (p = dev->Pipes; p != NULL && !p->Closing; p = p->Next) {
        }
        KeReleaseSpinLock(&dev->Lock, irql);
        if (p == NULL) {
            break;
        }
        AwClose(p);
    }
    return s;
}

RDCUCL_STATUS RdcuClPipeClose(RDCUCL_PIPE *pipe)
{
    RDCUCL_DEV *dev;
    KIRQL irql;
    RDCUCL_STATUS s;

    if (!AwPipeValid(pipe)) {
        return RDCUCL_E_PARAM;
    }
    dev = pipe->Dev;
    if (AwGate(dev, AW_G_QUIESCE, NULL) != RDCUCL_OK) {
        return RDCUCL_E_BUSY;
    }
    KeAcquireSpinLock(&dev->Lock, &irql);
    pipe->Au.State = RDCUCL_AU_P_DRAINING;
    KeReleaseSpinLock(&dev->Lock, irql);
    s = AwDrain(pipe);
    AwClose(pipe);
    return s;
}

/* Marks a pipe draining for a drain that keeps it: its state before, or
   RDCUCL_AU_P_DRAINING when another drain runs on it. */
static ULONG AwMark(RDCUCL_PIPE *p)
{
    RDCUCL_DEV *dev = p->Dev;
    KIRQL irql;
    ULONG st;

    KeAcquireSpinLock(&dev->Lock, &irql);
    st = p->Au.State;
    if (st == RDCUCL_AU_P_OPEN) {
        p->Au.State = RDCUCL_AU_P_DRAINING;
    }
    KeReleaseSpinLock(&dev->Lock, irql);
    return st;
}

/* After a drain that keeps the pipe: open again, or, where a transfer of
   it is kept, held, refusing every transfer until it is closed (the drain
   rule; RDCUCL_AU_P_HELD). */
static void AwUnmark(RDCUCL_PIPE *p)
{
    RDCUCL_DEV *dev = p->Dev;
    KIRQL irql;

    KeAcquireSpinLock(&dev->Lock, &irql);
    /* The device reset owns the drain mark from ResetBegin through close. */
    if (p->Au.State == RDCUCL_AU_P_DRAINING &&
        dev->Phase != AW_RESET_BEGIN && dev->Phase != AW_RESET_CLOSE) {
        p->Au.State = p->Kept ? RDCUCL_AU_P_HELD : RDCUCL_AU_P_OPEN;
    }
    KeReleaseSpinLock(&dev->Lock, irql);
}

/* An acknowledged pipe marked held (16.5), or no longer held once its
   reset has succeeded. Context: any; lock not held. */
static void AwHoldAcked(RDCUCL_PIPE *p)
{
    KIRQL irql;

    KeAcquireSpinLock(&p->Dev->Lock, &irql);
    if (p->Acked) {
        p->AckHeld = 1;
    }
    KeReleaseSpinLock(&p->Dev->Lock, irql);
}

static void AwHoldLift(RDCUCL_PIPE *p)
{
    KIRQL irql;

    KeAcquireSpinLock(&p->Dev->Lock, &irql);
    p->AckHeld = 0;
    KeReleaseSpinLock(&p->Dev->Lock, irql);
}

RDCUCL_STATUS RdcuClPipeCancel(RDCUCL_PIPE *pipe)
{
    ULONG phase;
    ULONG st;
    RDCUCL_STATUS s;

    if (!AwPipeValid(pipe)) {
        return RDCUCL_E_PARAM;
    }
    if (AwGate(pipe->Dev, AW_G_QUIESCE, &phase) != RDCUCL_OK) {
        return RDCUCL_E_BUSY;
    }
    if (phase == AW_RESET_BEGIN) {
        /* a begin entry quiescing its own pipe, marked draining by the
           gate: drained, and it stays marked until the reset closes it */
        return AwDrain(pipe);
    }
    st = AwMark(pipe);
    if (st == RDCUCL_AU_P_HELD) {
        /* a transfer of it was kept: nothing of it ends again */
        return RDCUCL_E_KEPT;
    }
    if (st != RDCUCL_AU_P_OPEN) {
        return RDCUCL_E_BUSY;
    }
    s = AwDrain(pipe);
    /* an acknowledged pipe is held after its cancel, an empty one's too,
       until the core resets it (rdcuclle.h; record 0031, section 16.5) */
    AwHoldAcked(pipe);
    AwUnmark(pipe);
    return s;
}

RDCUCL_STATUS RdcuClPipeReset(RDCUCL_PIPE *pipe)
{
    URB urb;
    ULONG st;
    RDCUCL_STATUS s;

    if (!AwPipeValid(pipe)) {
        return RDCUCL_E_PARAM;
    }
    if (AwGate(pipe->Dev, AW_G_OTHER, NULL) != RDCUCL_OK) {
        return RDCUCL_E_BUSY;
    }
    st = AwMark(pipe);
    if (st == RDCUCL_AU_P_HELD) {
        return RDCUCL_E_KEPT;
    }
    if (st != RDCUCL_AU_P_OPEN) {
        return RDCUCL_E_BUSY;
    }
    /* the transfers completed first, then RESET_PIPE on the endpoint's
       handle, as the 98 DDK's bulkusb resets a pipe (record 0031, section
       2); whether 98's clears the device's halt is a guest reading. A
       transfer kept by the drain: nothing is sent (rdcuclle.h) */
    s = AwDrain(pipe);
    if (s == RDCUCL_OK) {
        AwZero(&urb, sizeof(urb));
        urb.UrbHeader.Length = (USHORT)sizeof(struct _URB_PIPE_REQUEST);
        urb.UrbHeader.Function = (USHORT)URB_FUNCTION_RESET_PIPE;
        urb.UrbPipeRequest.PipeHandle = pipe->Handle;
        s = AwUrbRun(pipe->Dev, IOCTL_INTERNAL_USB_SUBMIT_URB, &urb, NULL, 0, 0, FALSE, 0);
        if (s == RDCUCL_OK) {
            /* the hold of an acknowledged pipe ends with its reset; one
               that failed leaves it held (record 0031, section 16.5) */
            AwHoldLift(pipe);
        }
    }
    AwUnmark(pipe);
    return s;
}

/* ------------------------------------------------------------------ */
/* The interface select                                               */
/* ------------------------------------------------------------------ */

RDCUCL_STATUS RdcuClIfSelect(RDCUCL_DEV *dev, ULONG interface_number, ULONG alternate)
{
    AW_IF *f;
    ULONG count;

    if (!AwDevValid(dev) || !AwInSet(dev, interface_number) || alternate > 255) {
        return RDCUCL_E_PARAM;
    }
    if (AwGate(dev, AW_G_RESTORE, NULL) != RDCUCL_OK) {
        return RDCUCL_E_BUSY;
    }
    f = AwIfOf(dev, interface_number);
    if (f == NULL ||
        RdcuClAuAltEndpoints(dev->Config, dev->ConfigLength, interface_number, alternate, &count) != RDCUCL_OK ||
        count > 32) {
        return RDCUCL_E_PARAM;
    }
    /* every pipe of the interface drained and closed first (rdcuclle.h); a
       transfer kept, the interface left at the alternate it had */
    if (AwCloseAll(dev, interface_number) == RDCUCL_E_KEPT) {
        return RDCUCL_E_KEPT;
    }
    /* on a refusal the interface's record stays at the alternate it had,
       its pipes closed (rdcuclle.h: RDCUCL_E_NOBW) */
    return AwSelectAlt(dev, f, interface_number, alternate, count);
}

/* ------------------------------------------------------------------ */
/* The device reset (rdcuclle.h's three steps; question 613)           */
/* ------------------------------------------------------------------ */

#define AW_E_BEGIN      0
#define AW_E_RESTORE    1
#define AW_E_END        2

static void AwPhase(RDCUCL_DEV *dev, ULONG phase)
{
    KIRQL irql;

    KeAcquireSpinLock(&dev->Lock, &irql);
    dev->Phase = phase;
    KeReleaseSpinLock(&dev->Lock, irql);
}

static RDCUCL_STATUS AwEntry(RDCUCL_DEV *dev, int which, RDCUCL_STATUS result)
{
    const RDCUCL_AW_RESET_OPS *ops = dev->ResetOps;
    RDCUCL_STATUS r = RDCUCL_OK;
    KIRQL irql;

    if (ops == NULL) {
        return RDCUCL_OK;
    }
    KeAcquireSpinLock(&dev->Lock, &irql);
    dev->InEntry = TRUE;
    KeReleaseSpinLock(&dev->Lock, irql);
    if (which == AW_E_BEGIN && ops->Begin != NULL) {
        ops->Begin(dev->ResetCtx);
    } else if (which == AW_E_RESTORE && ops->Restore != NULL) {
        r = ops->Restore(dev->ResetCtx);
    } else if (which == AW_E_END && ops->End != NULL) {
        ops->End(dev->ResetCtx, result);
    }
    KeAcquireSpinLock(&dev->Lock, &irql);
    dev->InEntry = FALSE;
    KeReleaseSpinLock(&dev->Lock, irql);
    return r;
}

RDCUCL_STATUS RdcuClDevReset(RDCUCL_DEV *dev, ULONG kind)
{
    RDCUCL_PIPE *p;
    RDCUCL_STATUS result;
    KIRQL irql;
    ULONG i;

    if (!AwDevValid(dev) || (kind != RDCUCL_RESET_PORT && kind != RDCUCL_RESET_CYCLE)) {
        return RDCUCL_E_PARAM;
    }
    /* 1. The gate: no nested reset; every pipe marked draining before any
       entry runs */
    KeAcquireSpinLock(&dev->Lock, &irql);
    if (dev->Handoff || dev->Phase != AW_RESET_NONE) {
        KeReleaseSpinLock(&dev->Lock, irql);
        return RDCUCL_E_BUSY;
    }
    dev->Phase = AW_RESET_BEGIN;
    for (p = dev->Pipes; p != NULL; p = p->Next) {
        p->Au.State = RDCUCL_AU_P_DRAINING;
    }
    KeReleaseSpinLock(&dev->Lock, irql);
    (void)AwEntry(dev, AW_E_BEGIN, RDCUCL_OK);
    /* every pipe drained, then closed; every handle invalid; a transfer
       kept by these drains, the port not reset (rdcuclle.h) */
    AwPhase(dev, AW_RESET_CLOSE);
    if (AwCloseAll(dev, 256) == RDCUCL_E_KEPT) {
        result = RDCUCL_E_KEPT;
        for (i = 0; i < dev->IfCount; i++) {
            dev->If[i].Count = 0;
        }
    } else if (kind == RDCUCL_RESET_CYCLE) {
        /* the device leaves and comes back: no restore; the bus removes
           the function, and the host detaches it */
        result = AwUrbRun(dev, IOCTL_INTERNAL_USB_CYCLE_PORT, NULL, NULL, 0, 0, FALSE, 0);
    } else {
        result = AwUrbRun(dev, IOCTL_INTERNAL_USB_RESET_PORT, NULL, NULL, 0, 0, FALSE, 0);
        if (result == RDCUCL_OK) {
            /* the port reset leaves the device unconfigured: the
               configuration selected again, every interface at alternate 0 */
            result = AwSelectConfig(dev);
        }
        if (result != RDCUCL_OK) {
            for (i = 0; i < dev->IfCount; i++) {
                dev->If[i].Count = 0;
            }
        }
        /* 2. Each restore, still gated; its pipes open gated */
        if (result == RDCUCL_OK) {
            AwPhase(dev, AW_RESET_RESTORE);
            result = AwEntry(dev, AW_E_RESTORE, RDCUCL_OK);
        }
    }
    /* 3. The gate lifted, then the end entry with the result */
    KeAcquireSpinLock(&dev->Lock, &irql);
    dev->Phase = AW_RESET_END;
    for (p = dev->Pipes; p != NULL; p = p->Next) {
        if (p->Au.State == RDCUCL_AU_P_GATED) {
            p->Au.State = RDCUCL_AU_P_OPEN;
        }
    }
    KeReleaseSpinLock(&dev->Lock, irql);
    (void)AwEntry(dev, AW_E_END, result);
    AwPhase(dev, AW_RESET_NONE);
    return result;
}

/* ------------------------------------------------------------------ */
/* Streams through the bus (record 0031, section 16)                  */
/* ------------------------------------------------------------------ */

static BOOLEAN AwSetOk(RDCUCL_PIPE *const *pipes, ULONG count)
{
    ULONG i;
    ULONG j;

    if (pipes == NULL || count == 0 || count > RDCUCL_STREAMS_PIPES_MAX) {
        return FALSE;
    }
    for (i = 0; i < count; i++) {
        if (!AwPipeValid(pipes[i]) || pipes[i]->Dev != pipes[0]->Dev) {
            return FALSE;
        }
        for (j = 0; j < i; j++) {
            if (pipes[j] == pipes[i]) {
                return FALSE;
            }
        }
    }
    return TRUE;
}

/* The streams every pipe of the set can open: 0 for a function the bus
   gave no streams (16.3), a pipe that is not SuperSpeed bulk, or one
   whose endpoint has none. Reads nothing that changes after the bind. */
static ULONG AwStreamsMax(RDCUCL_PIPE *const *pipes, ULONG count)
{
    RDCUCL_DEV *dev = pipes[0]->Dev;
    ULONG n = RDCUCL_AU_WS_MAX;
    ULONG m;
    ULONG i;

    if (!dev->Streams || dev->Speed != RDCUCL_SPEED_SUPER) {
        return 0;
    }
    for (i = 0; i < count; i++) {
        if (pipes[i]->Au.Type != RDCUCL_AU_EP_BULK) {
            return 0;
        }
        m = RdcuClAuStreamsLimit(pipes[i]->EpStreams, dev->BusStreams);
        if (m < n) {
            n = m;
        }
    }
    return n;
}

RDCUCL_STATUS RdcuClStreamsQuery(RDCUCL_PIPE *const *pipes, ULONG count,
                                 ULONG *streams, ULONG *flags)
{
    if (streams != NULL) {
        *streams = 0;
    }
    if (flags != NULL) {
        *flags = 0;
    }
    if (!AwSetOk(pipes, count) || streams == NULL || flags == NULL) {
        return RDCUCL_E_PARAM;
    }
    /* answered from the bind, never waiting (rdcuclle.h) */
    *streams = AwStreamsMax(pipes, count);
    *flags = pipes[0]->Dev->Streams ? pipes[0]->Dev->HcFlags : 0UL;
    return RDCUCL_OK;
}

/* One pipe's open (16.7, items 1 to 3): DECLARE with the declaration,
   URB_FUNCTION_OPEN_STATIC_STREAMS for want with its entries in the
   request's block, READ. *opened: the bus opened the streams, judged by
   the URB and the IRP the stack left whatever the answer (a request
   timed out, cancelled and then ended successfully included). On
   RDCUCL_OK the pipe's handles are kept and *acked says what READ
   answered. Context: work; lock not held. */
static RDCUCL_STATUS AwStreamsOpenOne(RDCUCL_PIPE *p, ULONG want, ULONG flags, AW_STREAM_INFO *info,
                                      BOOLEAN *opened, ULONG *acked)
{
    RDCUCL_DEV *dev = p->Dev;
    AW_URB_OPEN_STREAMS os;
    RDCUCL_AU_SEXT ext;
    RDCUCL_STATUS s;
    RDCUCL_STATUS e;
    BOOLEAN ended = FALSE;
    NTSTATUS nt = STATUS_PENDING;
    ULONG i;

    *opened = FALSE;
    *acked = 0;
    /* 1. the declaration, 0 included: the bus keeps the last one until a
       select, across a close of the streams */
    s = AwSext(dev, RDCUCL_AU_SEXT_OP_DECLARE, p->Handle, flags, &ext);
    if (s != RDCUCL_OK) {
        return s;
    }
    /* 2. the open, its entries copied into the request's block and back */
    AwZero(&os, sizeof(os));
    AwZero(info, want * (ULONG)sizeof(AW_STREAM_INFO));
    os.Hdr.Length = (USHORT)sizeof(os);
    os.Hdr.Function = (USHORT)RDCUCL_AU_FN_OPEN_STATIC_STREAMS;
    os.PipeHandle = p->Handle;
    os.NumberOfStreams = want;
    os.StreamInfoVersion = (USHORT)RDCUCL_AU_SINFO_VERSION;
    os.StreamInfoSize = (USHORT)sizeof(AW_STREAM_INFO);
    os.Streams = info;
    s = AwUrbRunEx(dev, IOCTL_INTERNAL_USB_SUBMIT_URB, (PURB)(PVOID)&os, info, want * (ULONG)sizeof(AW_STREAM_INFO),
                   (ULONG)FIELD_OFFSET(AW_URB_OPEN_STREAMS, Streams), TRUE, 0, &ended, &nt, NULL
#ifdef RDCU_IOS_PERF
                   , NULL
#endif
                   );
    *opened = (BOOLEAN)(ended && NT_SUCCESS(nt) && os.Hdr.Status == (USBD_STATUS)RDCUCL_AU_US_SUCCESS);
    if (s != RDCUCL_OK) {
        return s;
    }
    if (!*opened) {
        return RDCUCL_E_IO;
    }
    /* The grant identifies stream handles. The selected pipe's limit
       also governs transfers on those handles (record 0031, section 17). */
    for (i = 0; i < want; i++) {
        e = RdcuClAuOpenEntry(i, info[i].StreamID, info[i].PipeHandle != NULL);
        if (e != RDCUCL_OK) {
            return e;
        }
    }
    /* 3. the acknowledgment, and the streams open */
    s = AwSext(dev, RDCUCL_AU_SEXT_OP_READ, p->Handle, 0, &ext);
    if (s != RDCUCL_OK) {
        return s;
    }
    if (ext.Streams != want) {
        return RDCUCL_E_IO;
    }
    for (i = 0; i < want; i++) {
        p->Stream[i] = info[i].PipeHandle;
    }
    *acked = ext.Acked;
    return RDCUCL_OK;
}

RDCUCL_STATUS RdcuClStreamsOpen(RDCUCL_PIPE *const *pipes, ULONG count,
                                ULONG want, ULONG flags,
                                RDCUCL_STREAMS *answer)
{
    RDCUCL_DEV *dev;
    RDCUCL_PIPE *p;
    AW_STREAM_INFO *info;
    ULONG before[RDCUCL_STREAMS_PIPES_MAX];
    BOOLEAN opened[RDCUCL_STREAMS_PIPES_MAX];
    ULONG acked[RDCUCL_STREAMS_PIPES_MAX];
    RDCUCL_STATUS result = RDCUCL_OK;
    ULONG i;
    ULONG max;
    ULONG done = 0;
    KIRQL irql;
    BOOLEAN dead;

    if (answer != NULL) {
        answer->Granted = 0;
        answer->Flags = 0;
        answer->AckMask = 0;
    }
    if (answer == NULL || !AwSetOk(pipes, count) || (flags & ~RDCUCL_STREAMS_CLIENT_RECOVERS) != 0) {
        return RDCUCL_E_PARAM;
    }
    dev = pipes[0]->Dev;
    if (AwGate(dev, AW_G_RESTORE, NULL) != RDCUCL_OK) {
        return RDCUCL_E_BUSY;
    }
    max = AwStreamsMax(pipes, count);
    if (max == 0) {
        return RDCUCL_E_NOT_SUPPLIED;
    }
    if (want == 0 || want > max) {
        return RDCUCL_E_PARAM;
    }
    /* the memory first, so that a shortage sends nothing */
    info = (AW_STREAM_INFO *)AwAlloc(want * (ULONG)sizeof(AW_STREAM_INFO));
    if (info == NULL) {
        return RDCUCL_E_NOMEM;
    }
    /* every pipe open (or opened gated by a restore), with no transfer and
       no streams; all marked in the same hold of the lock, so that a
       submit is refused while the streams are made */
    KeAcquireSpinLock(&dev->Lock, &irql);
    for (i = 0; i < count; i++) {
        p = pipes[i];
        if ((p->Au.State != RDCUCL_AU_P_OPEN && p->Au.State != RDCUCL_AU_P_GATED) || p->Pending != 0 ||
            p->Au.Streams != 0) {
            KeReleaseSpinLock(&dev->Lock, irql);
            ExFreePool(info);
            return RDCUCL_E_PARAM;
        }
    }
    for (i = 0; i < count; i++) {
        before[i] = pipes[i]->Au.State;
        pipes[i]->Au.State = RDCUCL_AU_P_DRAINING;
        opened[i] = FALSE;
        acked[i] = 0;
    }
    KeReleaseSpinLock(&dev->Lock, irql);

    for (i = 0; i < count && result == RDCUCL_OK; i++) {
        result = AwStreamsOpenOne(pipes[i], want, flags, info, &opened[i], &acked[i]);
        done = i + 1;
    }
    ExFreePool(info);
    dead = AwDead(dev);
    if (result != RDCUCL_OK && !dead) {
        /* undone: every pipe whose streams the bus opened closed, whether
           or not that close succeeds (its streams the bus's until a
           select then) */
        for (i = 0; i < done; i++) {
            if (opened[i]) {
                (void)AwStreamsCloseReq(pipes[i]);
            }
        }
    }
    KeAcquireSpinLock(&dev->Lock, &irql);
    for (i = 0; i < count; i++) {
        p = pipes[i];
        if (result == RDCUCL_OK) {
            p->Au.Streams = want;
            p->Acked = (UCHAR)(acked[i] != 0);
            p->AckHeld = 0;
            p->Au.State = before[i];
            if (p->Acked) {
                answer->AckMask |= 1UL << i;
            }
        } else if (dead || opened[i]) {
            /* no I/O on the endpoint's handle after an open (record 0011,
               section 4.2); a request left to the stack shuts the set */
            p->Au.State = RDCUCL_AU_P_SHUT;
        } else {
            p->Au.State = before[i];
        }
    }
    KeReleaseSpinLock(&dev->Lock, irql);
    if (result == RDCUCL_OK) {
        answer->Granted = want;
        answer->Flags = dev->HcFlags;
    }
    return result;
}

RDCUCL_STATUS RdcuClStreamsClose(RDCUCL_PIPE *const *pipes, ULONG count)
{
    RDCUCL_DEV *dev;
    RDCUCL_PIPE *p;
    RDCUCL_STATUS s;
    RDCUCL_STATUS result = RDCUCL_OK;
    BOOLEAN kept = FALSE;
    ULONG i;
    KIRQL irql;

    if (!AwSetOk(pipes, count)) {
        return RDCUCL_E_PARAM;
    }
    dev = pipes[0]->Dev;
    if (AwGate(dev, AW_G_OTHER, NULL) != RDCUCL_OK) {
        return RDCUCL_E_BUSY;
    }
    KeAcquireSpinLock(&dev->Lock, &irql);
    for (i = 0; i < count; i++) {
        p = pipes[i];
        if (p->Au.Streams == 0) {
            KeReleaseSpinLock(&dev->Lock, irql);
            return RDCUCL_E_PARAM;
        }
        if (p->Au.State == RDCUCL_AU_P_DRAINING) {
            KeReleaseSpinLock(&dev->Lock, irql);
            return RDCUCL_E_BUSY;
        }
    }
    /* every pipe of the set marked before any is drained */
    for (i = 0; i < count; i++) {
        pipes[i]->Au.State = RDCUCL_AU_P_DRAINING;
    }
    KeReleaseSpinLock(&dev->Lock, irql);
    for (i = 0; i < count; i++) {
        if (AwDrain(pipes[i]) == RDCUCL_E_KEPT) {
            kept = TRUE;
        }
    }
    for (i = 0; i < count; i++) {
        p = pipes[i];
        if (!p->Kept) {
            /* a refused close answered as mapped; the pipe shut all the
               same, its streams the bus's until a select (16.8) */
            s = AwStreamsCloseReq(p);
            if (result == RDCUCL_OK) {
                result = s;
            }
        }
        KeAcquireSpinLock(&dev->Lock, &irql);
        p->Au.Streams = 0;
        p->Acked = 0;
        p->AckHeld = 0;
        p->Au.State = RDCUCL_AU_P_SHUT;
        KeReleaseSpinLock(&dev->Lock, irql);
    }
    return kept ? RDCUCL_E_KEPT : result;
}

/* ------------------------------------------------------------------ */
/* The unbind                                                         */
/* ------------------------------------------------------------------ */

void RdcuClAwUnbind(RDCUCL_DEV *dev)
{
    KIRQL irql;
    BOOLEAN wait;
    BOOLEAN freeIt;
    RDCUCL_PIPE *kept = NULL;

    if (!AwDevValid(dev)) {
        return;
    }
    KeAcquireSpinLock(&dev->Lock, &irql);
    wait = (BOOLEAN)(dev->Phase != AW_RESET_NONE);
    KeReleaseSpinLock(&dev->Lock, irql);
    if (wait) {
        return;
    }
    (void)AwCloseAll(dev, 256);
    /* the DPC's last run seen, so that it touches nothing freed */
    KeAcquireSpinLock(&dev->Lock, &irql);
    wait = dev->DpcBusy;
    if (wait) {
        AwDpcResume(dev);
        KeClearEvent(&dev->DpcIdle);
        dev->DpcWait = TRUE;
    }
    KeReleaseSpinLock(&dev->Lock, irql);
    if (wait) {
        RdcuClAwWaitSignal(&dev->DpcIdle);
    }
    /* Unlist every handle. A kept pipe and the function's lock must
       survive any lower completions that are still outstanding. */
    while (dev->Closed != NULL) {
        RDCUCL_PIPE *p = dev->Closed;
        dev->Closed = p->Next;
        AwUnlistPipe(p);
        p->Magic = 0;
        if (p->Kept) {
            p->Next = kept;
            kept = p;
        } else {
            ExFreePool(p);
        }
    }
    /* V1's handle let go once every request has ended or been left to
       the stack (record 0031, section 16.4) */
    AwV1Let(dev);
    AwUnlistDev(dev);
    KeAcquireSpinLock(&dev->Lock, &irql);
    dev->Closed = kept;
    dev->Unbound = TRUE;
    freeIt = (BOOLEAN)(dev->KeptSlots == 0 && !dev->DpcBusy);
    KeReleaseSpinLock(&dev->Lock, irql);
    if (freeIt) {
        AwDevFree(dev);
    }
}
