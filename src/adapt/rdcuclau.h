/*
 * rdcuclau.h - the pure part of the adapter of the class-driver contract's
 * lower edge (src/include/rdcuclle.h) over the bus driver's URBs (design
 * record 0031; roadmap task 1.4): what the adapter decides about a request
 * and its answer, written with no header of any system, so that it runs on
 * the build host with the same code a WDM front end links.
 *
 * DRAFT, as rdcuclle.h is (draft 0.3). What it holds (record 0031,
 * section 3):
 *   - the URB function codes, transfer flags, USBD status values and
 *     NTSTATUS values the adapter uses, as numbers, each the same in the
 *     Windows 98 DDK's usbdi.h and WDK 7.1's usb.h unless its comment
 *     says otherwise (record 0031, section 2); the kernel part checks
 *     each against the kit's own name when it is built (section 4);
 *   - a request's answer as the contract's status (question 601);
 *   - a SETUP packet to its URB function and fields (question 602);
 *   - a bulk or interrupt transfer's flags, the zero-length packet after
 *     it and the short IN judged by the adapter (question 604);
 *   - an isochronous transfer's packets checked against the URB's form and
 *     its answer per packet (question 605);
 *   - the walk of the configuration descriptor that names a pipe's place
 *     in the select's interface information, and an endpoint's streams;
 *   - the stream flags and statuses of rdc-usb-windows's rdcu_streams.h
 *     to and from this contract's (record 0002, section 9, the streams
 *     mapping);
 *   - the requests of the streams through the bus (record 0031, section
 *     16): the extension's request filled and its answer read, the V1
 *     interface's, the capability block's and the stream URBs' layouts as
 *     numbers, the capability's count and an open's answer checked;
 *   - a pipe's admission of a transfer under the drain rule (rdcuclle.h).
 * No lock, no allocation, no wait and no call out: the kernel part
 * (rdcuclaw.c, later) calls these under its own lock where a pipe's state
 * is touched.
 *
 * Includes rdcuclle.h (and so this repository's rdcutypes.h (record 0051)). C89, ASCII.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUCLAU_H
#define RDCUCLAU_H

#include "rdcuclle.h"

/* ------------------------------------------------------------------ */
/* Numbers of the kits (record 0031, section 2)                       */
/* ------------------------------------------------------------------ */

/* URB function codes: Windows 98 DDK usbdi.h 69-141, WDK 7.1 usb.h
   141-183. RESET_PIPE is 98's name; WDK 7.1 calls the same value
   URB_FUNCTION_SYNC_RESET_PIPE_AND_CLEAR_STALL (172). The two stream
   functions are the Windows 8 kit's (rdc-usb-windows record 0011,
   section 3), in neither kit read here. */
#define RDCUCL_AU_FN_SELECT_CONFIGURATION       0x0000UL
#define RDCUCL_AU_FN_SELECT_INTERFACE           0x0001UL
#define RDCUCL_AU_FN_ABORT_PIPE                 0x0002UL
#define RDCUCL_AU_FN_GET_CURRENT_FRAME_NUMBER   0x0007UL
#define RDCUCL_AU_FN_CONTROL_TRANSFER           0x0008UL
#define RDCUCL_AU_FN_BULK_OR_INTERRUPT          0x0009UL
#define RDCUCL_AU_FN_ISOCH_TRANSFER             0x000AUL
#define RDCUCL_AU_FN_GET_DESCRIPTOR_DEVICE      0x000BUL
#define RDCUCL_AU_FN_SET_DESCRIPTOR_DEVICE      0x000CUL
#define RDCUCL_AU_FN_SET_FEATURE_DEVICE         0x000DUL
#define RDCUCL_AU_FN_SET_FEATURE_INTERFACE      0x000EUL
#define RDCUCL_AU_FN_SET_FEATURE_ENDPOINT       0x000FUL
#define RDCUCL_AU_FN_CLEAR_FEATURE_DEVICE       0x0010UL
#define RDCUCL_AU_FN_CLEAR_FEATURE_INTERFACE    0x0011UL
#define RDCUCL_AU_FN_CLEAR_FEATURE_ENDPOINT     0x0012UL
#define RDCUCL_AU_FN_GET_STATUS_DEVICE          0x0013UL
#define RDCUCL_AU_FN_GET_STATUS_INTERFACE       0x0014UL
#define RDCUCL_AU_FN_GET_STATUS_ENDPOINT        0x0015UL
#define RDCUCL_AU_FN_VENDOR_DEVICE              0x0017UL
#define RDCUCL_AU_FN_VENDOR_INTERFACE           0x0018UL
#define RDCUCL_AU_FN_VENDOR_ENDPOINT            0x0019UL
#define RDCUCL_AU_FN_CLASS_DEVICE               0x001AUL
#define RDCUCL_AU_FN_CLASS_INTERFACE            0x001BUL
#define RDCUCL_AU_FN_CLASS_ENDPOINT             0x001CUL
#define RDCUCL_AU_FN_RESET_PIPE                 0x001EUL
#define RDCUCL_AU_FN_CLASS_OTHER                0x001FUL
#define RDCUCL_AU_FN_VENDOR_OTHER               0x0020UL
#define RDCUCL_AU_FN_GET_STATUS_OTHER           0x0021UL
#define RDCUCL_AU_FN_CLEAR_FEATURE_OTHER        0x0022UL
#define RDCUCL_AU_FN_SET_FEATURE_OTHER          0x0023UL
#define RDCUCL_AU_FN_GET_DESCRIPTOR_ENDPOINT    0x0024UL
#define RDCUCL_AU_FN_SET_DESCRIPTOR_ENDPOINT    0x0025UL
#define RDCUCL_AU_FN_GET_CONFIGURATION          0x0026UL
#define RDCUCL_AU_FN_GET_INTERFACE              0x0027UL
#define RDCUCL_AU_FN_GET_DESCRIPTOR_INTERFACE   0x0028UL
#define RDCUCL_AU_FN_SET_DESCRIPTOR_INTERFACE   0x0029UL
#define RDCUCL_AU_FN_OPEN_STATIC_STREAMS        0x0035UL
#define RDCUCL_AU_FN_CLOSE_STATIC_STREAMS       0x0036UL

/* TransferFlags: 98 usbdi.h 146-157, WDK 7.1 usb.h 263-279. */
#define RDCUCL_AU_TF_IN                         0x00000001UL
#define RDCUCL_AU_TF_SHORT_OK                   0x00000002UL
#define RDCUCL_AU_TF_ASAP                       0x00000004UL

/* USBD status (98 usbdi.h 220-314, WDK 7.1 usb.h 340-472). The top two
   bits are the state: 00 success, 01 pending, 10 error, 11 error with the
   endpoint halted; the rest is the code (98's USBD_STATUS(), the low 28
   bits, usbdi.h 217). The map decides by the code, so that both states of one code agree. Two
   codes differ between the kits: CANCELED is 0x00010000 in 98's header,
   with no state bit ("no error or stall bit is set"), and 0xC0010000 in
   WDK 7.1's; the code 0x00020000 is 98's CANCELING with no state bit and
   WDK 7.1's ISO_NOT_ACCESSED_BY_HW (0xC0020000). The codes marked 7.1 are
   not in 98's header; NO_MEMORY is in 98's alone. */
#define RDCUCL_AU_USBD_CODE(s)          ((s) & 0x0FFFFFFFUL)
#define RDCUCL_AU_USBD_STATE(s)         (((s) >> 30) & 3UL)
#define RDCUCL_AU_US_SUCCESS            0x00000000UL
#define RDCUCL_AU_US_PENDING            0x40000000UL
#define RDCUCL_AU_US_STALL_PID          0xC0000004UL
#define RDCUCL_AU_US_DEV_NOT_RESPONDING 0xC0000005UL
#define RDCUCL_AU_US_DATA_OVERRUN       0xC0000008UL
#define RDCUCL_AU_US_DATA_UNDERRUN      0xC0000009UL
#define RDCUCL_AU_US_BABBLE_DETECTED    0xC0000012UL    /* 7.1 */
#define RDCUCL_AU_US_ENDPOINT_HALTED    0xC0000030UL
#define RDCUCL_AU_US_NO_MEMORY          0x80000100UL    /* 98 */
#define RDCUCL_AU_US_INVALID_URB_FUNCTION 0x80000200UL
#define RDCUCL_AU_US_INVALID_PARAMETER  0x80000300UL
#define RDCUCL_AU_US_ERROR_BUSY         0x80000400UL
#define RDCUCL_AU_US_INVALID_PIPE_HANDLE 0x80000600UL
#define RDCUCL_AU_US_NO_BANDWIDTH       0x80000700UL
#define RDCUCL_AU_US_ERROR_SHORT_TRANSFER 0x80000900UL
#define RDCUCL_AU_US_BAD_START_FRAME    0xC0000A00UL    /* 98 usbdi.h 290, 7.1 usb.h 416 */
#define RDCUCL_AU_US_ISOCH_REQUEST_FAILED 0xC0000B00UL  /* 98 usbdi.h 294, 7.1 usb.h 420 */
#define RDCUCL_AU_US_NOT_SUPPORTED      0xC0000E00UL    /* 7.1 */
#define RDCUCL_AU_US_INSUFFICIENT_RESOURCES 0xC0001000UL /* 7.1 */
#define RDCUCL_AU_US_TIMEOUT            0xC0006000UL    /* 7.1 */
#define RDCUCL_AU_US_DEVICE_GONE        0xC0007000UL    /* 7.1 */
#define RDCUCL_AU_US_CANCELED_98        0x00010000UL    /* 98 */
#define RDCUCL_AU_US_CANCELING_98       0x00020000UL    /* 98 */
#define RDCUCL_AU_US_CANCELED           0xC0010000UL    /* 7.1 */
#define RDCUCL_AU_US_ISO_NOT_ACCESSED   0xC0020000UL    /* 7.1 */

/* NTSTATUS, the IRP's (WDK 7.1 ntstatus.h). */
#define RDCUCL_AU_NT_SUCCESS(s)         (((s) & 0x80000000UL) == 0)
#define RDCUCL_AU_NT_DEVICE_BUSY        0x80000011UL
#define RDCUCL_AU_NT_UNSUCCESSFUL       0xC0000001UL
#define RDCUCL_AU_NT_INVALID_PARAMETER  0xC000000DUL
#define RDCUCL_AU_NT_NO_SUCH_DEVICE     0xC000000EUL
#define RDCUCL_AU_NT_INVALID_DEVICE_REQUEST 0xC0000010UL
#define RDCUCL_AU_NT_DELETE_PENDING     0xC0000056UL
#define RDCUCL_AU_NT_INSUFFICIENT_RESOURCES 0xC000009AUL
#define RDCUCL_AU_NT_DEVICE_NOT_CONNECTED 0xC000009DUL
#define RDCUCL_AU_NT_IO_TIMEOUT         0xC00000B5UL
#define RDCUCL_AU_NT_NOT_SUPPORTED      0xC00000BBUL
#define RDCUCL_AU_NT_CANCELLED          0xC0000120UL
#define RDCUCL_AU_NT_DEVICE_REMOVED     0xC00002B6UL

/* rdc-usb-windows's rdcu_streams.h: the flags (273-277) and the statuses
   (226-244), for the extension and the private pair alike. */
#define RDCUCL_AU_WS_F_CLIENT_RECOVERS  0x00000001UL
#define RDCUCL_AU_WS_F_CLIENT_MASK      0x0000FFFFUL
#define RDCUCL_AU_WS_F_ACK_CONTRACT     0x00010000UL
#define RDCUCL_AU_WS_F_HC_FLAGGED       0x00020000UL
#define RDCUCL_AU_WS_SUCCESS            0UL
#define RDCUCL_AU_WS_NO_CONTROLLER      1UL
#define RDCUCL_AU_WS_NO_ENDPOINT        2UL
#define RDCUCL_AU_WS_INVALID_PIPE       3UL
#define RDCUCL_AU_WS_INVALID_REQUEST    4UL
#define RDCUCL_AU_WS_ALREADY_OPEN       5UL
#define RDCUCL_AU_WS_NOT_OPEN           6UL
#define RDCUCL_AU_WS_NO_RESOURCES       7UL
#define RDCUCL_AU_WS_FAILED             8UL
#define RDCUCL_AU_WS_MAX                31UL    /* RDCU_STREAMS_MAX, 202 */

/* ------------------------------------------------------------------ */
/* The adapter's own limits (record 0031, section 3)                  */
/* ------------------------------------------------------------------ */

/* The default selected size and the largest size a bind may request
   (record 0031, section 17). One URB a transfer. */
#define RDCUCL_AU_DEFAULT_TRANSFER      0x10000UL
#define RDCUCL_AU_MAX_TRANSFER          0x200000UL

/* The largest data stage of a control transfer, RDCUCL_Q_MAX_CONTROL:
   wLength is 16 bits (USB 2.0 9.3.5); the URB's TransferBufferLength
   takes it whole. */
#define RDCUCL_AU_MAX_CONTROL           0xFFFFUL

/* ------------------------------------------------------------------ */
/* An answer as the contract's status (question 601)                  */
/* ------------------------------------------------------------------ */

/* How the adapter itself ended the request, beside the stack's answer. */
#define RDCUCL_AU_HOW_NONE      0UL     /* the stack ended it */
#define RDCUCL_AU_HOW_TIMEOUT   1UL     /* the adapter's timer cancelled it (RdcuClDevControl) */

/* The IRP's NTSTATUS and the URB's USBD status as one RDCUCL_STATUS:
   RDCUCL_OK only when both are success and the USBD status is
   USBD_STATUS_SUCCESS; a request the adapter timed out, RDCUCL_E_TIMEOUT
   unless it succeeded; then the USBD code; where that says nothing more
   than an error, the NTSTATUS. Context: any. */
RDCUCL_STATUS RdcuClAuMapStatus(ULONG nt, ULONG usbd, ULONG how);

/* ------------------------------------------------------------------ */
/* A control transfer (question 602)                                  */
/* ------------------------------------------------------------------ */

/* What the kernel part fills in a URB for one SETUP packet. Function is
   an RDCUCL_AU_FN_*; the other fields are read as the function's URB has
   them:
     CONTROL_TRANSFER       Setup[] as given; TransferFlags; Length.
     VENDOR_* and CLASS_*   Request, Value, Index; RequestTypeReservedBits
                            0; TransferFlags; Length.
     GET_STATUS_*           Index; Length (2).
     *_FEATURE_*            Value (the feature selector), Index.
     GET_DESCRIPTOR_*,      DescriptorType, DescriptorIndex, LanguageId
     SET_DESCRIPTOR_*       (wIndex: the language, or the interface for
                            the interface's form); Length.
     GET_CONFIGURATION      Length (1).
     GET_INTERFACE          Index (the interface); Length (1). */
typedef struct RdcuClAuControl {
    ULONG           Function;
    ULONG           TransferFlags;  /* RDCUCL_AU_TF_IN; _SHORT_OK on every IN */
    UCHAR           Setup[8];
    UCHAR           Request;
    UCHAR           DescriptorType;
    UCHAR           DescriptorIndex;
    UCHAR           Reserved;
    USHORT          Value;
    USHORT          Index;
    USHORT          LanguageId;
    USHORT          Length;         /* wLength */
} RDCUCL_AU_CONTROL;

/* One SETUP packet of RdcuClDevControl to its URB. RDCUCL_E_PARAM:
   setup or out NULL, wLength above length (none is above
   RDCUCL_AU_MAX_CONTROL, wLength's whole range), a data stage with no
   buffer (has_buffer 0), or timeout_ms 0, with
   nothing to send (rdcuclle.h). RDCUCL_E_NOT_SUPPLIED: a standard
   SET_ADDRESS, SET_CONFIGURATION or SET_INTERFACE, which the bus and
   RdcuClIfSelect own. Context: any. */
RDCUCL_STATUS RdcuClAuControlPlan(const UCHAR *setup, ULONG length,
                                  BOOLEAN has_buffer, ULONG timeout_ms,
                                  RDCUCL_AU_CONTROL *out);

/* ------------------------------------------------------------------ */
/* A pipe and its transfers (questions 603 to 605)                    */
/* ------------------------------------------------------------------ */

/* Endpoint types, bmAttributes 1:0 (USB 2.0 9.6.6). */
#define RDCUCL_AU_EP_CONTROL    0UL
#define RDCUCL_AU_EP_ISOCH      1UL
#define RDCUCL_AU_EP_BULK       2UL
#define RDCUCL_AU_EP_INTERRUPT  3UL

/* A pipe's state, after the seam adapter's, rdcuclac.c, since removed
   (record 0008, section 2):
   OPEN      takes transfers;
   DRAINING  a drain runs on it (the drain rule): refused;
   GATED     a device reset's gate, or opened by a restore: refused;
   HELD      a transfer of it is kept: refused until it is closed;
   SHUT      its streams closed, or an undo could not open it again:
             refused until a select of its interface;
   CLOSED    the handle is no longer valid: RDCUCL_E_PARAM. */
#define RDCUCL_AU_P_CLOSED      0UL
#define RDCUCL_AU_P_OPEN        1UL
#define RDCUCL_AU_P_DRAINING    2UL
#define RDCUCL_AU_P_GATED       3UL
#define RDCUCL_AU_P_HELD        4UL
#define RDCUCL_AU_P_SHUT        5UL

/* What the adapter keeps of one pipe that its decisions read; the kernel
   part keeps it inside its own pipe and holds its lock around each call
   that changes it. */
typedef struct RdcuClAuPipe {
    ULONG           State;          /* RDCUCL_AU_P_* */
    ULONG           Type;           /* RDCUCL_AU_EP_* */
    ULONG           In;             /* bEndpointAddress bit 7 */
    ULONG           MaxPacket;      /* wMaxPacketSize 10:0 */
    ULONG           Transfers;      /* RDCUCL_PIPE_CAPS, as opened */
    ULONG           MaxLength;
    ULONG           MaxPackets;
    ULONG           Streams;        /* granted; 0 none */
    ULONG           Inflight;       /* accepted and not yet completing */
} RDCUCL_AU_PIPE;

/* The capacity a core states at RdcuClPipeOpen, checked against the
   endpoint and the adapter (rdcuclle.h, RDCUCL_PIPE_CAPS): Transfers 1 to
   max_slots, MaxLength 1 to RDCUCL_AU_MAX_TRANSFER, MaxPackets 1 or more
   for isochronous and 0 otherwise, Interval 0 for every type but
   interrupt and within the speed's encoding for interrupt. RDCUCL_OK and
   *pipe set OPEN; else RDCUCL_E_PARAM and *pipe untouched. endpoint is
   its 7-byte descriptor. Context: any. */
RDCUCL_STATUS RdcuClAuPipeInit(const UCHAR *endpoint, ULONG speed,
                               const RDCUCL_PIPE_CAPS *caps, ULONG max_slots,
                               RDCUCL_AU_PIPE *pipe);

/* A submit's admission, in the seam adapter's order (record 0008,
   section 3.5):
   DRAINING, GATED, HELD, SHUT: RDCUCL_E_REFUSED; CLOSED, no Complete, a
   Length above MaxLength or a buffer missing: RDCUCL_E_PARAM; a stream
   id that names none of those open (0 on a pipe with streams included):
   RDCUCL_E_PARAM; packets on a pipe that is not isochronous, or none on
   one that is, or isochronous packets not in the URB's form (the rule of
   RdcuClAuIsoPlan): RDCUCL_E_PARAM; Transfers already in flight:
   RDCUCL_E_BUSY. So a pipe that refuses refuses before any argument is
   judged (the drain rule, rdcuclle.h). RDCUCL_OK counts the transfer in
   Inflight; any other answer leaves Inflight as it was.
   Context: any (the caller holds its lock). */
RDCUCL_STATUS RdcuClAuAdmit(RDCUCL_AU_PIPE *pipe, const RDCUCL_XFER *xfer);

/* A completion starts: the transfer no longer counts (rdcuclle.h,
   RDCUCL_PIPE_CAPS). Context: any (the caller holds its lock). */
void RdcuClAuRetire(RDCUCL_AU_PIPE *pipe);

/* A bulk or interrupt transfer's URB (question 604). */
typedef struct RdcuClAuBulk {
    ULONG           TransferFlags;  /* RDCUCL_AU_TF_IN and _SHORT_OK on every IN */
    ULONG           ZeroPacket;     /* 1: a second URB of length 0 follows */
} RDCUCL_AU_BULK;

/* The URB's flags, and whether a zero-length packet follows: an OUT with
   RDCUCL_XF_ZERO_PACKET whose Length is not 0 and a whole number of
   packets. Every IN asks USBD_SHORT_TRANSFER_OK, the short judged by
   RdcuClAuBulkEnd. Context: any. */
void RdcuClAuBulkPlan(const RDCUCL_AU_PIPE *pipe, const RDCUCL_XFER *xfer,
                      RDCUCL_AU_BULK *out);

/* The transfer's status from its URB's mapped status and the bytes the
   URB moved (*actual, held at the transfer's Length): an IN that moved
   fewer bytes than its Length without RDCUCL_XF_SHORT_OK is
   RDCUCL_E_SHORT, its bytes kept. A successful IN reported over Length
   is RDCUCL_E_BABBLE. The zero-length packet's URB, when it
   ran, is passed as zlp_status (RDCUCL_OK when none): its failure is the
   transfer's when the data's URB succeeded. Context: any. */
RDCUCL_STATUS RdcuClAuBulkEnd(const RDCUCL_AU_PIPE *pipe,
                              const RDCUCL_XFER *xfer, RDCUCL_STATUS status,
                              RDCUCL_STATUS zlp_status, ULONG *actual);

/* An isochronous transfer against the URB's form (question 605): the URB
   gives each packet its Offset alone and USBD takes a packet's length from
   the next packet's Offset (the last's from the buffer's end; WDK 7.1
   usb.h 972-979), so the packets must lie back to back in order, the last
   ending at Length, each Length 1 or more. RDCUCL_E_PARAM otherwise, or
   with no packets, more than MaxPackets, or a pipe that is not
   isochronous. *flags: RDCUCL_AU_TF_IN on an IN pipe (with _SHORT_OK),
   RDCUCL_AU_TF_ASAP for RDCUCL_XF_ISO_ASAP. Context: any. */
RDCUCL_STATUS RdcuClAuIsoPlan(const RDCUCL_AU_PIPE *pipe,
                              const RDCUCL_XFER *xfer, ULONG *flags);

/* One packet's answer: its USBD status and the Length the URB gave back
   (IN: the bytes received; OUT: not read). Sets the packet's Status (the
   USBD status mapped) and Actual (IN: the length the stack gave; a length
   above the packet's Length proves none of its bytes, so the packet gets
   RDCUCL_E_BABBLE when it answered success and Actual 0; OUT: its Length
   on success, else 0) and returns Actual. Context: any. */
ULONG RdcuClAuIsoPacketEnd(const RDCUCL_AU_PIPE *pipe, RDCUCL_ISO_PACKET *pkt,
                           ULONG usbd, ULONG length);

/* The isochronous transfer's end (rdcuclle.h, draft 0.3; record 0031,
   section 15), once every packet has had RdcuClAuIsoPacketEnd: status is
   the URB's mapped status, start_frame the URB's StartFrame as the stack
   gave it back (ASAP included). RDCUCL_OK: the transfer ran, the packets
   as they are, *actual their sum. A failure: the transfer did not run,
   so every packet that answered success takes the transfer's status and
   every packet's Actual is 0, *actual 0. StartFrame is set to start_frame
   either way. Returns the transfer's status. Context: any. */
RDCUCL_STATUS RdcuClAuIsoEnd(RDCUCL_XFER *xfer, RDCUCL_STATUS status,
                             ULONG start_frame, ULONG *actual);

/* ------------------------------------------------------------------ */
/* The configuration descriptor                                       */
/* ------------------------------------------------------------------ */

/* The endpoints of one interface's alternate, in the order of their
   descriptors, the order of USBD_INTERFACE_INFORMATION.Pipes[] that the
   select answers (record 0031, section 3.5): their count in *count, the
   alternate's bNumEndpoints, which must all be present before the next
   interface descriptor. RDCUCL_E_PARAM: not found, or a descriptor whose
   bLength is below 2 or runs past length, an interface, endpoint or
   SuperSpeed endpoint companion descriptor shorter than its form (9, 7
   and 6 bytes), or fewer endpoints than it states.
   Context: any. */
RDCUCL_STATUS RdcuClAuAltEndpoints(const UCHAR *config, ULONG length,
                                   ULONG interface_number, ULONG alternate,
                                   ULONG *count);

/* Where an endpoint descriptor (a pointer into config) is: its interface,
   alternate and index among that alternate's endpoints. RDCUCL_E_PARAM:
   not the start of an endpoint descriptor of config under an interface.
   Context: any. */
RDCUCL_STATUS RdcuClAuPipePlace(const UCHAR *config, ULONG length,
                                const UCHAR *endpoint, ULONG *interface_number,
                                ULONG *alternate, ULONG *index);

/* The streams an endpoint allows: 2^MaxStreams of the SuperSpeed
   endpoint companion descriptor that follows it (USB 3.2 9.6.7), for a
   bulk endpoint; 0 with no companion, MaxStreams 0 or another type.
   Context: any. */
ULONG RdcuClAuEndpointStreams(const UCHAR *config, ULONG length,
                              const UCHAR *endpoint);

/* The device's speed as its configuration shows it, where the bus gives
   no answer of its own (question 603): RDCUCL_SPEED_SUPER when any
   SuperSpeed endpoint companion is present (a device sends them only at
   SuperSpeed, USB 3.2 9.6.7); RDCUCL_SPEED_HIGH when a bulk endpoint's
   wMaxPacketSize is 512, or an interrupt or isochronous endpoint's is
   above what full speed allows (64 and 1,023, USB 2.0 5.7.3 and 5.6.3) or
   asks more than one transaction a microframe (bits 12:11); else
   RDCUCL_SPEED_FULL, low speed included. The whole configuration is
   walked by RdcuClAuAltEndpoints' rule first; one the walk refuses
   answers RDCUCL_SPEED_FULL, a companion seen before the fault included. Context: any. */
ULONG RdcuClAuSpeedOf(const UCHAR *config, ULONG length);

/* Remove SuperSpeed endpoint companions before the bus selects the
   configuration (record 0052, section 7). Validate the whole walk by
   RdcuClAuSpeedOf's rule before writing. Return the compacted length
   and update wTotalLength, or return 0 with the configuration unchanged
   if the walk or configuration header is invalid. Context: work. */
ULONG RdcuClAuDropSuperCompanions(UCHAR *config, ULONG length);

/* A configuration fitted to a High Speed link before it is selected
   (record 0052, section 5; question 1179): every bulk endpoint whose
   wMaxPacketSize is above 512 gets 512, the one size USB 2.0 allows a
   High Speed bulk endpoint (5.8.3, 9.6.6). Such an endpoint comes only
   from a SuperSpeed configuration given at High Speed, which a real link
   never gives (the device answers its High Speed configuration there);
   the bus opens each pipe from the configuration its select is given, so
   the copy written here is what the pipes and the core then read. Every
   other descriptor, companions included, keeps its bytes and place. The
   walk is RdcuClAuSpeedOf's; it stops at a descriptor the walk refuses,
   leaving what follows unchanged. Answers the endpoints changed. Called
   only at RDCUCL_SPEED_HIGH. Context: any. */
ULONG RdcuClAuFitHighBulk(UCHAR *config, ULONG length);

/* ------------------------------------------------------------------ */
/* Streams: the mapping (record 0002, section 9)                      */
/* ------------------------------------------------------------------ */

/* The grant to offer: the smallest of the endpoint's streams, the bus's
   (the capability query's count) and RDCUCL_AU_WS_MAX; 0 when any is 0.
   Context: any. */
ULONG RdcuClAuStreamsLimit(ULONG endpoint_streams, ULONG bus_streams);

/* The declaration, this contract's to Windows' client half and back; a
   bit no row names is dropped. Context: any. */
ULONG RdcuClAuDeclToWin(ULONG contract_flags);
ULONG RdcuClAuDeclToContract(ULONG windows_flags);

/* The bus's half of Flags as this contract's out flags
   (RDCUCL_STREAMS_HC_FLAGGED from RDCU_STREAMS_F_HC_FLAGGED only) and
   back. The acknowledgment is not a flag here: RdcuClAuAcked answers it
   for RDCUCL_STREAMS.AckMask, from RDCU_STREAMS_F_ACK_CONTRACT only.
   Context: any. */
ULONG RdcuClAuAnswerToContract(ULONG windows_flags);
ULONG RdcuClAuAnswerToWin(ULONG contract_flags);
ULONG RdcuClAuAcked(ULONG windows_flags);

/* A stream request's Status as the contract's: SUCCESS RDCUCL_OK;
   NO_CONTROLLER and NO_ENDPOINT RDCUCL_E_NOT_SUPPLIED; INVALID_PIPE,
   INVALID_REQUEST and NOT_OPEN RDCUCL_E_PARAM; ALREADY_OPEN
   RDCUCL_E_BUSY; NO_RESOURCES RDCUCL_E_NOMEM; FAILED and any other
   RDCUCL_E_FAILED. Context: any. */
RDCUCL_STATUS RdcuClAuStreamsStatus(ULONG windows_status);

/* ------------------------------------------------------------------ */
/* Streams through the bus (record 0031, section 16)                  */
/* ------------------------------------------------------------------ */

/* Each layout by the width of a pointer, 4 or 8; the kernel part checks
   its own declarations against these at compile time, and no kit read
   for this record declares any of them (rdc-usb-windows record 0011,
   section 3.1). */

/* The extension's request, rdc-usb-windows's RDCU_STREAMS_EXT
   (rdcu_streams.h 102-166): CTL_CODE(0x22, 0xF9D, METHOD_NEITHER,
   FILE_ANY_ACCESS). */
#define RDCUCL_AU_IOCTL_STREAMS_EXT     0x00223E77UL
#define RDCUCL_AU_SEXT_SIGNATURE        0x58434452UL    /* 'RDCX' */
#define RDCUCL_AU_SEXT_VERSION          1UL
#define RDCUCL_AU_SEXT_OP_QUERY         1UL
#define RDCUCL_AU_SEXT_OP_DECLARE       2UL
#define RDCUCL_AU_SEXT_OP_READ          3UL
#define RDCUCL_AU_SEXT_BYTES_32         0x24UL
#define RDCUCL_AU_SEXT_BYTES_64         0x28UL
#define RDCUCL_AU_SEXT_AT_SIGNATURE     0x00UL
#define RDCUCL_AU_SEXT_AT_VERSION       0x04UL
#define RDCUCL_AU_SEXT_AT_SIZE          0x08UL
#define RDCUCL_AU_SEXT_AT_OPERATION     0x0CUL
#define RDCUCL_AU_SEXT_AT_HANDLE        0x10UL          /* both widths */
/* Flags, Status, Streams and Reserved follow the handle */
#define RDCUCL_AU_SEXT_AT_FLAGS(w)      (RDCUCL_AU_SEXT_AT_HANDLE + (w))
#define RDCUCL_AU_SEXT_AT_STATUS(w)     (RDCUCL_AU_SEXT_AT_HANDLE + (w) + 4UL)
#define RDCUCL_AU_SEXT_AT_STREAMS(w)    (RDCUCL_AU_SEXT_AT_HANDLE + (w) + 8UL)
#define RDCUCL_AU_SEXT_AT_RESERVED(w)   (RDCUCL_AU_SEXT_AT_HANDLE + (w) + 12UL)
/* written into Status by the fill, so that a bus that wrote no answer is
   told from one that did: no status of rdcu_streams.h has this value */
#define RDCUCL_AU_SEXT_UNANSWERED       0xFFFFFFFFUL

/* GUID_USBD_INTERFACE_V1 at the client contract 0x602 (record 0011,
   section 3.1; xHCI98's static reading): the interface's size, which the
   bus requires exactly, and the offsets of the fields the client writes
   and reads (rdc-usb-windows rdcu_hcd_urb.c, HCD_USBDX_V1 and its checks). */
#define RDCUCL_AU_V1_CONTRACT           0x0602UL
#define RDCUCL_AU_V1_BYTES_32           0x58UL
#define RDCUCL_AU_V1_BYTES_64           0x98UL
#define RDCUCL_AU_V1_AT_CONTRACT_32     0x10UL
#define RDCUCL_AU_V1_AT_CONTRACT_64     0x20UL
#define RDCUCL_AU_V1_AT_BUSCTX_32       0x14UL
#define RDCUCL_AU_V1_AT_BUSCTX_64       0x28UL
#define RDCUCL_AU_V1_AT_DEVICE_32       0x18UL
#define RDCUCL_AU_V1_AT_DEVICE_64       0x30UL
#define RDCUCL_AU_V1_AT_TAG_32          0x1CUL
#define RDCUCL_AU_V1_AT_TAG_64          0x38UL
#define RDCUCL_AU_V1_AT_HANDLE_32       0x20UL
#define RDCUCL_AU_V1_AT_HANDLE_64       0x40UL
#define RDCUCL_AU_V1_AT_UNREGISTER_32   0x40UL
#define RDCUCL_AU_V1_AT_UNREGISTER_64   0x68UL

/* The capability request (FILE_DEVICE_USBEX 0x49, function 0x412,
   METHOD_NEITHER) and its block: version 1, the bus's context, the
   capability's GUID, the output's length and the result's (record 0011,
   section 3.1; docs/gap-analysis/streams.md of rdc-usb-windows, line
   108). */
#define RDCUCL_AU_IOCTL_CAPABILITY      0x0049104BUL
#define RDCUCL_AU_CAP_VERSION           1UL
#define RDCUCL_AU_CAP_BYTES_32          0x20UL
#define RDCUCL_AU_CAP_BYTES_64          0x28UL
#define RDCUCL_AU_CAP_AT_CONTEXT_32     0x04UL
#define RDCUCL_AU_CAP_AT_CONTEXT_64     0x08UL
#define RDCUCL_AU_CAP_AT_GUID_32        0x08UL
#define RDCUCL_AU_CAP_AT_GUID_64        0x10UL
#define RDCUCL_AU_CAP_AT_OUTLEN_32      0x18UL
#define RDCUCL_AU_CAP_AT_OUTLEN_64      0x20UL
#define RDCUCL_AU_CAP_AT_RESULT_32      0x1CUL
#define RDCUCL_AU_CAP_AT_RESULT_64      0x24UL

/* The stream URBs (Windows 8 kit usb.h, as record 0011, section 3.1,
   reads it): struct _URB_OPEN_STATIC_STREAMS and USBD_STREAM_INFORMATION;
   the close is a struct _URB_PIPE_REQUEST. */
#define RDCUCL_AU_OPEN_BYTES_32         0x20UL
#define RDCUCL_AU_OPEN_BYTES_64         0x30UL
#define RDCUCL_AU_OPEN_AT_PIPE_32       0x10UL
#define RDCUCL_AU_OPEN_AT_PIPE_64       0x18UL
#define RDCUCL_AU_OPEN_AT_COUNT_32      0x14UL
#define RDCUCL_AU_OPEN_AT_COUNT_64      0x20UL
#define RDCUCL_AU_OPEN_AT_STREAMS_32    0x1CUL
#define RDCUCL_AU_OPEN_AT_STREAMS_64    0x28UL
#define RDCUCL_AU_SINFO_VERSION         0x0100UL
#define RDCUCL_AU_SINFO_BYTES_32        0x10UL
#define RDCUCL_AU_SINFO_BYTES_64        0x18UL
#define RDCUCL_AU_SINFO_AT_ID_32        0x04UL
#define RDCUCL_AU_SINFO_AT_ID_64        0x08UL

/* The extension's structure's size for a width; 0 for another width. */
ULONG RdcuClAuSextBytes(ULONG pointer_bytes);

/* Writes the extension's request for op (QUERY, DECLARE or READ) into
   buf, every field but PipeHandle, which the kernel part writes at the
   offset answered: Signature, Version RDCUCL_AU_SEXT_VERSION, Size,
   Operation, PipeHandle zeroed, Flags the declaration of contract_flags
   (RdcuClAuDeclToWin) for DECLARE and 0 otherwise, the bus's half always
   0 (rdc-usb-windows record 0011, section 5.4), Status
   RDCUCL_AU_SEXT_UNANSWERED, Streams and Reserved 0. 0 and nothing
   written for an unknown width or op, or bytes below the size.
   Context: any. */
ULONG RdcuClAuSextFill(UCHAR *buf, ULONG bytes, ULONG pointer_bytes,
                       ULONG op, ULONG contract_flags);

/* What one answer of the extension says. */
typedef struct RdcuClAuSext {
    ULONG           Present;        /* the bus has the extension */
    RDCUCL_STATUS   Status;         /* the request's answer as the contract's */
    ULONG           HcFlags;        /* RDCUCL_STREAMS_HC_FLAGGED (QUERY, DECLARE) */
    ULONG           Acked;          /* 1: RDCU_STREAMS_F_ACK_CONTRACT (READ, success) */
    ULONG           Streams;        /* QUERY the device's count, READ those open; 0 on a failure */
    ULONG           Version;        /* the version the bus answered in */
} RDCUCL_AU_SEXT;

/* Reads the answer to a request of op that RdcuClAuSextFill wrote, with
   its IRP's NTSTATUS. STATUS_NOT_SUPPORTED or STATUS_INVALID_DEVICE_REQUEST
   (a bus without the extension, record 0011, section 5.4), or Status
   still RDCUCL_AU_SEXT_UNANSWERED: not present, RDCUCL_E_NOT_SUPPLIED.
   Else present: RDCUCL_OK where the IRP and Status both say success and
   the version answered is 1 to RDCUCL_AU_SEXT_VERSION; STATUS_NO_SUCH_DEVICE
   RDCUCL_E_GONE; else Status by RdcuClAuStreamsStatus, RDCUCL_E_FAILED
   where it says success. HcFlags from the bus's half for QUERY and
   DECLARE (RdcuClAuAnswerToContract), whatever the status; Acked
   (RdcuClAuAcked) and Streams only on RDCUCL_OK, Acked for READ alone.
   RDCUCL_E_PARAM, nothing present, for an unknown width or op or bytes
   below the size. *answer is written in every case. Context: any. */
RDCUCL_STATUS RdcuClAuSextRead(const UCHAR *buf, ULONG bytes,
                               ULONG pointer_bytes, ULONG op,
                               ULONG ntstatus, RDCUCL_AU_SEXT *answer);

/* The count of a STATIC_STREAMS capability answer: the USHORT at out
   where the IRP succeeded and the result's length is 2; 0 otherwise.
   Context: any. */
ULONG RdcuClAuCapRead(ULONG ntstatus, ULONG result_length,
                      const UCHAR *out);

/* An open's answer at entry index (0 to want - 1): RDCUCL_OK when its
   StreamID is index + 1 and it holds a handle; else RDCUCL_E_IO (the bus
   grants exactly what was asked or fails, record 0011, section 3.3).
   Context: any. */
RDCUCL_STATUS RdcuClAuOpenEntry(ULONG index, ULONG stream_id,
                                ULONG handle_present);

#endif /* RDCUCLAU_H */
