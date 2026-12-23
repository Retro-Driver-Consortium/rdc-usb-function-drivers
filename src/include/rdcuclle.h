/*
 * rdcuclle.h - the class-driver contract's lower edge: the USB device and
 * pipe operations a class core is given by the layer below it (design
 * record 0002, section 1; roadmap task 1.2).
 *
 * DRAFT 0.2. Record 0002 is a proposed draft; roadmap questions 14, 17,
 * 18 and 19 are answered. This header is written so that the fake lower
 * edge (tests/host, task 2.1) and the adapters have real declarations to
 * be checked against; any of it may change between drafts without
 * counting as a change of the contract, as long as RDCUCL_CONTRACT_DRAFT
 * is 1 (roadmap question 140: until the first proof of the contract, task
 * 2.4). The cores moved onto the contract include it, as the adapters of
 * src/adapt do.
 *
 * Draft 0.2 (roadmap questions 190 to 197) is draft 0.1 with what records
 * 0008, section 6, and 0012, section 13, proposed and what records 0012
 * and 0013 (section 13 of each) rely on:
 *   - the transfers a core keeps in flight on a pipe, stated at
 *     RdcuClPipeOpen (RDCUCL_PIPE_CAPS; record 0008, item 1);
 *   - RDCUCL_E_NOBW from RdcuClPipeOpen (item 3);
 *   - RDCUCL_Q_MAX_CONTROL and RdcuClDevControl's limits, a timeout of 0
 *     refused (item 4);
 *   - the completion's context, a context that does not wait (item 5);
 *   - kept transfers: RDCUCL_E_KEPT, RdcuClPipeClose's status, the drains
 *     that answer it (item 6);
 *   - the function's interfaces as a set (RDCUCL_DEV_INFO.InterfaceMask;
 *     item 7);
 *   - the device reset's three steps, stated at RdcuClDevReset (item 8);
 *   - RdcuClXferCancel, the cancel of one transfer in the request form
 *     (record 0012, section 4.4; roadmap question 120).
 *
 * Draft 0.3 (record 0016, sections 1 and 6, step 1; roadmap questions 305,
 * 410 and 411) is draft 0.2 with what the storage and HID cores' move off
 * the interim seam met:
 *   - the interval a core wants of an interrupt endpoint
 *     (RDCUCL_PIPE_CAPS.Interval);
 *   - RdcuClStreamsQuery never waits, as RdcuClDevReset already said;
 *   - no Deferred from the moment a detach has begun (rdcuclen.h);
 *   - the bus frame query (record 0008, section 20; roadmap questions 823
 *     to 825): RdcuClBusFrame, the frame an isochronous transfer's
 *     explicit StartFrame is counted in; RDCUCL_E_BAD_FRAME, an
 *     isochronous transfer refused whole for its start frame, apart from
 *     RDCUCL_E_NOBW, which only a select or an open answers; and what an
 *     isochronous completion gives: each packet's status and length, and
 *     the frame the transfer was placed at.
 *
 * Record 0114 (roadmap task 1.7) states two rules records 0112 and the
 * cores already rely on, in the drain rule and the transfer's ownership:
 * ownership of each submission returns to the core at the entry of its
 * Complete, and what an adapter that copies every transfer keeps on
 * RDCUCL_E_KEPT. Neither changes what an adapter of src/adapt does.
 *
 * Record 0008's item 2 (a transfer's device address or page list) and the
 * query that goes with it wait for a later draft (question 190): until
 * then an adapter that needs device addresses copies.
 *
 * What it holds:
 *   - the version, the status values and the handles;
 *   - the transfer description, with the isochronous packet and the stream
 *     id;
 *   - the operations, prefixed RdcuCl: each is defined by the adapter a
 *     host builds the core with and bound at link time, as rdc-usb-core's
 *     services are (its record 0006, principle 1): over rdc-usb-core's
 *     device layer in rdc-usb-dos's bodies, over the bus driver's URB
 *     interface in a WDM front end (record 0002, section 9);
 *   - the stream operations, here beside pipe_open and xfer_submit
 *     (maintainers: "Lower-edge header (Recommended)"; roadmap question
 *     38). They carry the meanings rdc-usb-core states in its rdcustream.h
 *     (rdc-usb-windows record 0011, section 5.6) in this contract's own
 *     names; this file includes neither that header nor rdc-usb-windows's
 *     rdcu_streams.h, and an adapter maps one to the other row by row.
 *
 * The base types are rdc-usb-core's rdcutypes.h (maintainers: "New core
 * rdcutypes.h (Recommended)"; roadmap question 37): UCHAR, USHORT, ULONG,
 * LONG, BOOLEAN, PVOID. Record 0051 makes it this repository's own copy.
 * It is the only header included. Every name here is
 * RDCUCL_ or RdcuCl, so none clashes with rdc-usb-core's RDCU_ and Rdcu
 * names (rdcuhost.h), with a kit's or with the interim seam's.
 *
 * The words of contexts are rdc-usb-core's (its record 0006, "The context
 * vocabulary"; record 0002, section 4):
 *   any        every context; never waits.
 *   deferred   a completion callback, or the core's deferred entry; never
 *              waits.
 *   work       the core's work-context entries (cls_attach, cls_detach,
 *              cls_work and kin); the one context where an operation may
 *              wait, served on a host with no thread as rdc-usb-core's
 *              record 0007 serves its work entry (question 19).
 * "Lock not held" names the core instance's own lock (cls_lock, record
 * 0002, section 2): no operation here is called with it held.
 *
 * C89, ASCII. Built with MSVC 6.0 and Open Watcom 2 by the host tests,
 * and compiled alone on the four toolchains of question 17, after the
 * kit's ntddk.h where a kit is used (scripts\test-contract.ps1; roadmap
 * questions 906 to 908).
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUCLLE_H
#define RDCUCLLE_H

#include "rdcutypes.h"

/* ------------------------------------------------------------------ */
/* The version                                                        */
/* ------------------------------------------------------------------ */

/* Major and minor (record 0002, section 6). 0.x until record 0002 is
   agreed; DRAFT 1 until the first proof of the contract (question 140).
   An adapter answers the version it implements from RdcuClVersion; a core
   refuses a major it was not built for. */
#define RDCUCL_CONTRACT_MAJOR   0UL
#define RDCUCL_CONTRACT_MINOR   3UL
#define RDCUCL_CONTRACT_VERSION ((RDCUCL_CONTRACT_MAJOR << 16) | RDCUCL_CONTRACT_MINOR)
#define RDCUCL_CONTRACT_DRAFT   1

/* ------------------------------------------------------------------ */
/* Status                                                             */
/* ------------------------------------------------------------------ */

/* A status is a LONG: RDCUCL_OK or a negative RDCUCL_E_*. The values from
   -1 to -13 are those of rdc-usb-core's RDCU_E_* (rdcuhost.h, contract
   0.3), so that the adapter over the core passes them through; the
   interim seam's USB_ERR_NOBW (-11 in usbnt.h) is not RDCU_E_NOT_SUPPLIED,
   so "no bandwidth" takes a value of its own here and the adapter maps
   it. */
typedef LONG RDCUCL_STATUS;

#define RDCUCL_OK               0L
#define RDCUCL_E_STALL          (-1L)   /* the device answered with a STALL */
#define RDCUCL_E_IO             (-2L)   /* another error on the bus */
#define RDCUCL_E_TIMEOUT        (-3L)
#define RDCUCL_E_CANCELLED      (-4L)   /* ended by xfer_cancel, pipe_cancel, pipe_close, a reset or a stream close */
#define RDCUCL_E_GONE           (-5L)   /* the device is no longer there */
#define RDCUCL_E_NOMEM          (-6L)
#define RDCUCL_E_PARAM          (-7L)   /* a bad argument, a stale handle, or a forbidden state */
#define RDCUCL_E_BABBLE         (-8L)
#define RDCUCL_E_BUSY           (-9L)
#define RDCUCL_E_REFUSED        (-10L)  /* the layer below admits nothing more: the pipe is being drained, or the device is leaving */
#define RDCUCL_E_NOT_SUPPLIED   (-11L)  /* an optional operation or value the layer below has no route for */
#define RDCUCL_E_SHORT          (-12L)  /* fewer bytes moved than asked, RDCUCL_XF_SHORT_OK not set */
#define RDCUCL_E_FAILED         (-13L)
#define RDCUCL_E_NOBW           (-14L)  /* if_select, pipe_open: the periodic endpoints do not fit */
#define RDCUCL_E_KEPT           (-15L)  /* kept by the layer below for the rest of the run (the drain rule) */
#define RDCUCL_E_BAD_FRAME      (-16L)  /* isochronous: refused whole for its start frame (draft 0.3) */
#define RDCUCL_E_KEPT_PENDING   (-17L)  /* a kept transfer with a possible later handback */
#define RDCUCL_E_HANDBACK       (-18L)  /* the stack has returned a provisional keep */
#define RDCUCL_E_HANDBACK_GONE  (-19L)  /* handback after device loss */

/* ------------------------------------------------------------------ */
/* The handles                                                        */
/* ------------------------------------------------------------------ */

/* Each is an incomplete type to the core, defined by the adapter.
   RDCUCL_DEV   the device (or the function, for a core bound to some of a
                device's interfaces) the host gave cls_attach; valid until
                cls_detach returns.
   RDCUCL_PIPE  an open endpoint of a selected alternate; valid from
                RdcuClPipeOpen until RdcuClPipeClose, an RdcuClIfSelect of
                its interface, or an RdcuClDevReset, whichever is first. */
typedef struct RdcuClDev    RDCUCL_DEV;
typedef struct RdcuClPipe   RDCUCL_PIPE;
typedef struct RdcuClXfer   RDCUCL_XFER;

/* ------------------------------------------------------------------ */
/* What the device is                                                 */
/* ------------------------------------------------------------------ */

#define RDCUCL_SPEED_LOW        0UL
#define RDCUCL_SPEED_FULL       1UL
#define RDCUCL_SPEED_HIGH       2UL
#define RDCUCL_SPEED_SUPER      3UL
#define RDCUCL_SPEED_SUPER_PLUS 4UL

/* RdcuClDevInfo's answer. Config points at the whole active configuration
   descriptor (wTotalLength bytes), the layer below's copy, read-only and
   valid until cls_detach or an RdcuClDevReset of kind CYCLE; endpoint
   descriptors given to RdcuClPipeOpen point into it.

   The interfaces given to this core are an exact set, not a range (record
   0008, section 3.1): a core that takes every interface of its class, or
   an IAD function, may have members that are not consecutive, with
   another core's interfaces between them. InterfaceMask has bit n % 32 of
   word n / 32 set for each member n (bInterfaceNumber is one byte, USB
   2.0 9.6.5); FirstInterface is the lowest member and InterfaceCount the
   number of members. RdcuClIfSelect and RdcuClPipeOpen act on members
   only. */
typedef struct RdcuClDevInfo {
    ULONG           Speed;          /* RDCUCL_SPEED_* */
    UCHAR           Device[18];     /* the device descriptor, USB 2.0 9.6.1 */
    UCHAR           Reserved[2];
    const UCHAR    *Config;         /* the active configuration descriptor */
    ULONG           ConfigLength;
    ULONG           FirstInterface; /* the lowest interface number given to this core */
    ULONG           InterfaceCount; /* how many are given */
    ULONG           InterfaceMask[8];   /* which: bit n % 32 of word n / 32 for interface n */
} RDCUCL_DEV_INFO;

/* ------------------------------------------------------------------ */
/* The transfer                                                       */
/* ------------------------------------------------------------------ */

/* One isochronous packet: WINUSB 1.4's packet list (record 0002, open choice
   2, following rdc-usb-core's choice 1), the layout of rdc-usb-core's
   RDCU_ISO_PACKET. Packet i goes in the i-th service interval after the
   transfer's start.

   The completion of an isochronous transfer (draft 0.3; record 0008,
   section 20): each packet's Status and Actual are its own, set for every
   packet, and the transfer's Actual is the sum of the packets' Actual.
   The transfer's Status is RDCUCL_OK when the transfer ran, whatever
   some of its packets answered; a failure when it did not: every packet
   then carries a failure and Actual 0. RDCUCL_E_BAD_FRAME is the failure
   of a transfer the layer below refused whole for its start frame (an
   explicit StartFrame out of its range, RdcuClBusFrame, or an ASAP
   transfer it could not place); a transfer placed in range whose first
   frames had already passed runs, its late packets failing each on its
   own; RDCUCL_E_CANCELLED, RDCUCL_E_GONE and RDCUCL_E_KEPT
   keep their meanings; any other failure with every packet failed is a
   service interval lost whole. StartFrame is set by the layer below at
   the completion to the frame the transfer's first packet was placed at,
   in RdcuClBusFrame's count, ASAP included; a layer below that does not
   know it leaves StartFrame as the core gave it, and a core that submits
   ASAP and wants to tell gives RDCUCL_FRAME_UNKNOWN there. */
#define RDCUCL_FRAME_UNKNOWN    0xFFFFFFFFUL
typedef struct RdcuClIsoPacket {
    ULONG           Offset;         /* byte offset in the transfer's buffer */
    ULONG           Length;         /* OUT: bytes to send; IN: room */
    ULONG           Actual;         /* set by the layer below */
    LONG            Status;         /* set by the layer below, RDCUCL_STATUS */
} RDCUCL_ISO_PACKET;

/* The completion: runs exactly once for every accepted transfer,
   completed, failed, cancelled or kept, outside every lock, in a context
   that does not wait: deferred, or a host's stall and poll (a work-context
   wait of the layer below that runs the completions it finds, as record
   0002, section 4, allows; record 0008, section 4). It never runs inside
   the RdcuClXferSubmit that queued it, nor inside an RdcuClXferCancel.
   It may submit again (RdcuClXferSubmit is allowed in deferred context),
   except on a pipe being drained, where the submit is refused (the drain
   rule below); it may cancel (RdcuClXferCancel) and ask for the core's
   work entry; it may not call an operation that is work only, nor wait
   (record 0002, section 1, "From a completion to work"). */

/*
 * The drain rule. An operation that completes a pipe's transfers before
 * it returns (a drain) refuses every submission to that pipe for as long
 * as it drains, so that a completion that submits again cannot feed the
 * drain and the drain always ends:
 *
 *   - A destructive drain (RdcuClPipeClose; RdcuClIfSelect of the pipe's
 *     interface; RdcuClDevReset; RdcuClStreamsClose) marks every pipe it
 *     affects as draining before any completion runs. From then on
 *     RdcuClXferSubmit on any of them returns RDCUCL_E_REFUSED and runs
 *     no completion; after the operation returns the pipe is invalid
 *     (close, select, reset) or takes no transfer (stream close), as each
 *     operation says.
 *   - A drain that keeps the pipe (RdcuClPipeCancel, RdcuClPipeReset)
 *     refuses submissions to that pipe the same way, RDCUCL_E_REFUSED
 *     with no completion, until it returns; then the pipe accepts again.
 *
 * A refused submit leaves the transfer the core's at once, as any refused
 * submit does. Submissions to other pipes are not affected. A drain also
 * ends the transfers an RdcuClXferCancel holds on its pipe (below), as
 * cancelled.
 *
 * Kept transfers (record 0008, section 4.1; roadmap question 54). The
 * layer below may find that it cannot end a transfer whose memory its
 * controller may still reach (a halt not proven, a doorbell not
 * answered). A drain then completes that transfer once with
 * RDCUCL_E_KEPT, Actual 0, so that the drain ends, but ownership does not
 * come back: the transfer, its buffer and the memory they are part of stay
 * the layer below's for the rest of the run, and the core frees, reuses
 * and changes none of them, except as an adapter that copies (below)
 * allows. Every operation that drains (RdcuClPipeClose,
 * RdcuClPipeCancel, RdcuClPipeReset, RdcuClIfSelect, RdcuClDevReset,
 * RdcuClStreamsClose) answers RDCUCL_E_KEPT when a transfer of a pipe it
 * acts on is kept; a pipe with a kept transfer takes no transfer again
 * (RDCUCL_E_REFUSED) until it is closed, and the transfers it had already
 * accepted on its other streams end, as cancelled, at the latest by its
 * next drain (roadmap question 195). cls_detach still returns with
 * every transfer completed, and a core that saw RDCUCL_E_KEPT keeps its
 * instance memory that holds a kept transfer or buffer instead of
 * freeing it.
 *
 * An adapter that copies (record 0114; record 0112, section 5.3 (i)). A
 * layer below that moves every transfer's data through storage of its own
 * (a copy, or a bounce buffer it maps) and never lets its controller
 * reach the core's buffer may say so, in the design record of its
 * binding. On RDCUCL_E_KEPT such a layer keeps only that storage, its copy
 * and its transfer slot; the core's transfer, its Lower[], its Context,
 * its buffer and the memory they are part of return to the core at the
 * entry of the kept transfer's Complete, as for any completion, and the
 * layer below never reads, writes or copies into them again, the late end
 * of the kept request included. The pipe is still kept (it takes no
 * transfer until closed) and the drains still answer RDCUCL_E_KEPT. A core
 * cannot tell such a layer from another and keeps its instance memory as
 * above; what the clause allows is the reuse, after a keep, of buffers
 * outside that memory (a shared bounce buffer, a request's data), which
 * is correct only over a layer that has said so.
 *
 * A host and adapter may opt in together to late handback. The first
 * Complete then reports RDCUCL_E_KEPT_PENDING and keeps ownership below.
 * A second Complete reports RDCUCL_E_HANDBACK or RDCUCL_E_HANDBACK_GONE,
 * Actual 0, after the lower request ends and the first Complete returns.
 * This returns ownership and may run after detach. The binding keeps
 * the host valid until then. Drain return values are unchanged.
 */
typedef void (*RDCUCL_XFER_DONE)(RDCUCL_XFER *xfer);

/* Flags. */
#define RDCUCL_XF_SHORT_OK      0x00000001UL    /* a short IN is not an error */
#define RDCUCL_XF_ZERO_PACKET   0x00000002UL    /* an OUT that ends on a packet boundary ends with a zero-length packet */
#define RDCUCL_XF_ISO_ASAP      0x00000004UL    /* isochronous: the first frame the layer below can; else StartFrame */

/*
 * The transfer description. The core owns the storage.
 *
 * Ownership: from an accepted RdcuClXferSubmit until its Complete is
 * entered, the transfer, its Lower[] and its buffer belong to the layer
 * below; before, and from the entry of that Complete, to the core, except
 * for RDCUCL_E_KEPT and RDCUCL_E_KEPT_PENDING (the drain rule and its
 * adapter that copies, above). So, for each submission, the layer below finishes
 * its bookkeeping of the transfer before it calls Complete: its slot, the
 * copy of the data into the core's buffer for an IN transfer, the
 * transfer's place in the count RDCUCL_PIPE_CAPS.Transfers limits, every
 * reference to the transfer or its Lower[]. After Complete returns it
 * touches nothing of the transfer, which may already hold a new accepted
 * submission, and it accepts a new submit of the same transfer from inside
 * Complete. Its own record that a callback is running, which a drain waits
 * on until the callback has returned, is not the transfer's and may end
 * after it. On a host with no thread a drain cannot wait for a callback
 * suspended beneath it on its own stack (a device reset begun from inside
 * that callback, where the adapter's submit parks): it does not wait for
 * that one, whose transfer was the core's from the callback's entry, and
 * the callback returns after the drain has. The host then enters no
 * Detach of the instance, and the binding keeps the host valid, until
 * every callback a drain so passed over has returned: a detach due
 * meanwhile is made after it, as one due during a reset is (rdcuclen.h)
 * (record 0114; record 0112, section 5.1). RdcuClXferCancel's
 * own rule of reuse stands beside this. A provisional keep returns
 * ownership at the start of its handback callback. A refused submit (any status but RDCUCL_OK) runs no Complete and the
 * transfer is the core's at once (record 0002, section 1, "A refused
 * submit").
 *
 * The core fills: Pipe, Buffer, Length, Flags, StreamId (0 none),
 * Packets, PacketCount and StartFrame for isochronous, Complete, Context.
 * The direction is the endpoint's. The layer below fills Status and
 * Actual (and each packet's Actual and Status) before Complete. Lower[]
 * is the layer below's alone while it owns the transfer.
 *
 * Buffer is an ordinary address of the core's; a device address or page
 * list beside it is record 0008's item 2, for a later draft (question
 * 190), and until then an adapter that needs device addresses maps or
 * copies.
 */
struct RdcuClXfer {
    RDCUCL_PIPE        *Pipe;
    PVOID               Buffer;
    ULONG               Length;
    ULONG               Flags;          /* RDCUCL_XF_* */
    ULONG               StreamId;       /* 1..n on a pipe with streams open; 0 otherwise */
    RDCUCL_ISO_PACKET  *Packets;        /* isochronous: PacketCount entries; NULL otherwise */
    ULONG               PacketCount;
    ULONG               StartFrame;     /* isochronous, without RDCUCL_XF_ISO_ASAP */
    RDCUCL_XFER_DONE    Complete;
    PVOID               Context;        /* the core's */
    RDCUCL_STATUS       Status;         /* set by the layer below */
    ULONG               Actual;         /* set by the layer below: bytes moved */
    PVOID               Lower[4];       /* the layer below's, while it owns the transfer */
};

/* What a core states of a pipe at RdcuClPipeOpen (record 0008, sections
   3.5 and 6, item 1; roadmap questions 51 and 191), so that the layer
   below allocates what the pipe needs there, in work context, and never in
   a submit.
   Transfers   the most transfers the core keeps accepted on the pipe at
               once, on all its streams together: 1 or more.
   MaxLength   the most bytes of one transfer: 1 or more, and not above
               RDCUCL_Q_MAX_TRANSFER where the layer below answers it.
   MaxPackets  isochronous: the most packets of one transfer, 1 or more;
               0 for every other type.
   Interval    interrupt: 0, the descriptor's own bInterval; else the
               bInterval wanted in its place, in the encoding of the
               device's speed (USB 2.0 Table 9-13; USB 3.2 Table 9-21): 1
               to 255 (milliseconds) at low and full speed, 1 to 16
               (2^(n-1) units of 125 us) at high speed and above. A
               preference: a layer below with no route for it opens the
               pipe at the descriptor's. Where the pipe cannot have the
               bandwidth of the one wanted the open answers RDCUCL_E_NOBW,
               on an alternate the core selected too, and nothing is
               opened; another failure is answered as at any open. The
               core may open again with 0, which may fail as any open may
               (its own bandwidth may be gone meanwhile). It is the
               open's: a core states it again at each. 0 for every other type of
               endpoint (record 0016, section 1; roadmap questions 305 and
               410).
   A value outside these bounds, or above what the layer below can give,
   refuses the open RDCUCL_E_PARAM. A submit beyond Transfers is refused
   RDCUCL_E_BUSY; a Length above MaxLength, or a PacketCount above
   MaxPackets, RDCUCL_E_PARAM. A transfer stops counting when its Complete
   starts, so a core that keeps at most Transfers in flight and submits
   again from a completion is never refused RDCUCL_E_BUSY. */
typedef struct RdcuClPipeCaps {
    ULONG           Transfers;
    ULONG           MaxLength;
    ULONG           MaxPackets;
    ULONG           Interval;
} RDCUCL_PIPE_CAPS;

/* ------------------------------------------------------------------ */
/* The operations                                                     */
/* ------------------------------------------------------------------ */

/* The version the adapter implements, RDCUCL_CONTRACT_VERSION.
   Context: any. */
ULONG RdcuClVersion(void);

/* The device: its speed, descriptors and the interfaces given to this
   core, copied into *info.
   Context: any. Never waits. */
RDCUCL_STATUS RdcuClDevInfo(RDCUCL_DEV *dev, RDCUCL_DEV_INFO *info);

/* One control transfer on endpoint 0. setup is the 8-byte SETUP packet
   (USB 2.0 9.3); its wLength is the data stage's length, at most length
   and at most RDCUCL_Q_MAX_CONTROL where the layer below answers it, in
   either direction; buffer holds the OUT data or takes the IN data.
   *bytes is the count moved. timeout_ms bounds the whole transfer; at its
   end the transfer is ended and RDCUCL_E_TIMEOUT returned. A wLength
   above either limit, or a timeout_ms of 0, is refused RDCUCL_E_PARAM
   with nothing sent (record 0008, section 3.2).
   Context: work; lock not held. May wait. */
RDCUCL_STATUS RdcuClDevControl(RDCUCL_DEV *dev, const UCHAR *setup,
                               PVOID buffer, ULONG length, ULONG timeout_ms,
                               ULONG *bytes);

/* Selects an alternate setting of one of this core's interfaces. Every
   pipe open on that interface is closed first (its transfers completed as
   cancelled). RDCUCL_E_NOBW: the alternate's periodic endpoints do not
   fit, and the interface stays at the alternate it had. RDCUCL_E_KEPT: a
   transfer of the interface is kept (the drain rule), and the interface
   stays at the alternate it had, its pipes closed.
   Context: work; lock not held. May wait. */
RDCUCL_STATUS RdcuClIfSelect(RDCUCL_DEV *dev, ULONG interface_number,
                             ULONG alternate);

/* Opens an endpoint of a selected alternate, with what the core states
   of it in *caps (RDCUCL_PIPE_CAPS). endpoint points at its endpoint
   descriptor inside RDCUCL_DEV_INFO.Config, where a SuperSpeed endpoint's
   companion descriptor follows it. RDCUCL_E_NOBW: an interrupt or
   isochronous endpoint of the alternate an interface had at attach, never
   selected by the core, does not fit (record 0008, section 3.4), or
   the Interval stated does not.
   Context: work; lock not held. May wait. */
RDCUCL_STATUS RdcuClPipeOpen(RDCUCL_DEV *dev, const UCHAR *endpoint,
                             const RDCUCL_PIPE_CAPS *caps,
                             RDCUCL_PIPE **pipe);

/* Closes a pipe: every transfer on it, on every stream, completed (as
   cancelled where it had not finished) before it returns; streams open on
   it are closed. RDCUCL_OK; RDCUCL_E_KEPT when a transfer of the pipe is
   kept (the drain rule); after either the handle is invalid.
   RDCUCL_E_PARAM: a handle that is not valid. RDCUCL_E_BUSY: refused by a
   device reset's gate (RdcuClDevReset), nothing done, the handle still
   valid until the reset closes the pipe.
   Context: work; lock not held. May wait. */
RDCUCL_STATUS RdcuClPipeClose(RDCUCL_PIPE *pipe);

/* Queues a bulk, interrupt or isochronous transfer (xfer->Pipe). RDCUCL_OK:
   accepted, Complete runs exactly once. Any other status: refused, no
   Complete. On a pipe being drained, RDCUCL_E_REFUSED (the drain
   rule). On a pipe with streams open, StreamId names one (1..granted)
   and a transfer with StreamId 0 is refused RDCUCL_E_PARAM: an endpoint
   with streams has no stream 0 (rdc-usb-windows record 0011, section
   4.1). Beyond the pipe's stated Transfers, RDCUCL_E_BUSY
   (RDCUCL_PIPE_CAPS).
   Context: deferred, work; lock not held. Never waits. */
RDCUCL_STATUS RdcuClXferSubmit(RDCUCL_XFER *xfer);

/*
 * Asks the layer below to end one accepted transfer, and returns at once:
 * the request form of the cancel (record 0012, section 4.4; roadmap
 * questions 120 and 192).
 *
 *   - The transfer then completes once: RDCUCL_E_CANCELLED, or its own
 *     status if it ended first (RDCUCL_E_KEPT if it is kept). Its
 *     Complete never runs inside this call. A cancel of a transfer that
 *     is not the layer below's (refused, never submitted, or its Complete
 *     started) does nothing; so does a second cancel of the same
 *     submission.
 *   - The route of a transfer is its pipe, or on a pipe with streams open
 *     its stream of that pipe. A layer below that cannot end one transfer
 *     alone may also end, as cancelled, transfers accepted on the same
 *     route before this call, and no other: never a transfer of another
 *     stream, and a transfer on a stream always by the stream's own route,
 *     never by a cancel of the whole endpoint. A layer below with no route
 *     of its own for a stream answers RdcuClStreamsQuery with 0, so a core
 *     never holds a stream transfer it cannot cancel within this rule.
 *   - The target set is fixed when the cancel is asked, by submission and
 *     not by the storage a transfer occupies: the transfer named and,
 *     under the rule above, transfers accepted on its route before the
 *     call. A transfer submitted to the route after the call, the same
 *     storage submitted again included, is accepted as usual (RDCUCL_OK,
 *     the ownership rules unchanged), is not in the target set and is
 *     never ended by this cancel: the layer below holds it until the
 *     cancel's own work on the route has ended, then runs it, in the
 *     order accepted (rdc-usb-core record 0045, section 3.2, taken for
 *     the lower edge).
 *   - The one exception to the two rules above: a target the layer below
 *     cannot end, because its controller may still reach its memory,
 *     completes with RDCUCL_E_KEPT and its pipe then takes no transfer
 *     again (the drain rule); every other transfer still accepted on that
 *     pipe, on any stream, those submitted after this call included, may
 *     then be completed as cancelled at once, since the pipe runs nothing
 *     more (roadmap question 195).
 *   - On a pipe acknowledged at RdcuClStreamsOpen the pipe is then held,
 *     once the cancel's work on the route has ended and whether or not it
 *     ended a transfer, running nothing until the core's RdcuClPipeReset
 *     or RdcuClDevReset (G10 of rdcustream.h; rdc-usb-windows record
 *     0011, section 4.3), as after RdcuClPipeCancel.
 *   - The core reuses the transfer's storage only once its Complete has
 *     returned, and not before this call has returned: a rule of the
 *     cancel's own, stricter than the transfer's ownership, which returns
 *     at the entry of Complete.
 *
 * Context: deferred, work; lock not held. Never waits.
 */
void RdcuClXferCancel(RDCUCL_XFER *xfer);

/* Cancels every transfer of the pipe, on every stream, and returns after
   each has completed (record 0002, section 1, "Cancellation and drain").
   The pipe stays open, its streams too; a pipe acknowledged at
   RdcuClStreamsOpen is then held, running nothing, until the core's
   RdcuClPipeReset or RdcuClDevReset (rdc-usb-windows record 0011,
   section 4.3). RDCUCL_E_KEPT: a transfer of the pipe is kept (the drain
   rule).
   Context: work; lock not held. May wait. */
RDCUCL_STATUS RdcuClPipeCancel(RDCUCL_PIPE *pipe);

/* Clears a halt and resets the data toggle: the endpoint on both sides
   (CLEAR_FEATURE(ENDPOINT_HALT), USB 2.0 9.4.1). Every transfer of the
   pipe is completed first, as cancelled; streams stay open. RDCUCL_E_KEPT:
   a transfer of the pipe is kept, and nothing is sent.
   Context: work; lock not held. May wait. */
RDCUCL_STATUS RdcuClPipeReset(RDCUCL_PIPE *pipe);

/*
 * Resets the device's port, or cycles it. Every transfer of the device is
 * completed first, as cancelled; afterwards every pipe of the device is
 * invalid until opened again, streams with them. RESET: the device keeps
 * its address and configuration, and the alternates are selected again
 * by the core. CYCLE: the device leaves and comes back; the instance is
 * detached.
 *
 * A port reset runs in three steps for every function bound on the
 * device, the caller's and its peers' (record 0008, sections 3.8 and 6,
 * item 8), through the entries of rdcuclen.h, run inside this call on
 * the caller's thread in work context, the caller's own nested in its
 * suspended work entry (rdcuclen.h states how):
 *   1. The gate: every pipe of the device marked draining before any
 *      entry runs; from here every submit to the device is refused
 *      RDCUCL_E_REFUSED. Each function's ResetBegin, the caller's last;
 *      inside it only the function's own RdcuClPipeCancel and
 *      RdcuClPipeClose pass the gate, every other operation answering
 *      RDCUCL_E_BUSY; a pipe so cancelled goes on refusing transfers
 *      until it is closed below. Every pipe is then drained and closed,
 *      the port reset and the configuration set again (every interface at
 *      alternate 0). A failure here, a transfer kept by these drains
 *      included, goes to step 3 with the restores not run, the pipes
 *      closed and the alternates as the device has them.
 *   2. Each function's ResetRestore, still gated, in the order bound: it
 *      selects its alternates and opens its pipes (RdcuClIfSelect,
 *      RdcuClPipeOpen, RdcuClDevControl and RdcuClStreamsOpen pass the
 *      gate), its transfers refused until step 3. A restore that does not
 *      answer RDCUCL_OK fails the reset, and the restores after it are not
 *      run.
 *   3. The gate lifted; each function's ResetEnd with the result: on
 *      RDCUCL_OK its transfers are admitted again, else it closes what it
 *      has.
 * A reset asked while one of the device runs, from a reset entry
 * included, is refused RDCUCL_E_BUSY with nothing done. Step 1's drains
 * always run to their end once begun. The result is the first failure, or
 * RDCUCL_OK: RDCUCL_E_GONE when the device left (the host then detaches
 * it), RDCUCL_E_KEPT when a transfer of the device is kept (the port is
 * then not reset), another failure mapped. The operations that only read
 * and never wait (RdcuClVersion, RdcuClDevInfo, RdcuClDevQuery,
 * RdcuClStreamsQuery) pass at every step.
 *
 * Context: work; lock not held. May wait.
 */
#define RDCUCL_RESET_PORT       1UL
#define RDCUCL_RESET_CYCLE      2UL
RDCUCL_STATUS RdcuClDevReset(RDCUCL_DEV *dev, ULONG kind);

/* A value the layer below states (record 0002, section 1, dev_query).
   RDCUCL_E_NOT_SUPPLIED: the layer below has no such value.
   Context: any. Never waits. */
#define RDCUCL_Q_MAX_TRANSFER   1UL     /* the largest transfer, in bytes */
#define RDCUCL_Q_RESUME_STATE   2UL     /* a Bulk-Only drive's resume state (xHCI98's RESUME_STATE) */
#define RDCUCL_Q_MAX_CONTROL    3UL     /* the largest data stage of RdcuClDevControl, in bytes */
RDCUCL_STATUS RdcuClDevQuery(RDCUCL_DEV *dev, ULONG name, ULONG *value);

/*
 * The bus frame query (draft 0.3; record 0008, section 20; roadmap
 * questions 823 to 825): the bus's current frame number in *frame, 32
 * bits and wrapping, in 1 ms frames at every speed (a high-speed bus's
 * microframes counted eight to a frame), the count an isochronous
 * transfer's explicit StartFrame is given in. The range of an explicit
 * StartFrame is the layer below's: one it refuses completes
 * RDCUCL_E_BAD_FRAME (over URBs USBD_STATUS_BAD_START_FRAME, a start frame
 * not within USBD_ISO_START_FRAME_RANGE, 1,024, of the current frame: the
 * Windows 98 DDK's usbdi.h 160 and 286-290, WDK 7.1's usb.h 286 and
 * 412-416); one taken whose first frames have passed runs with those
 * packets failed (above). A core places a stream's transfers a few frames
 * ahead of the frame read.
 *
 * RDCUCL_E_NOT_SUPPLIED: the layer below has no route for the frame (the
 * adapter over rdc-usb-core's interim seam, which has no isochronous
 * transfer either); *frame is then 0, and a core runs its isochronous
 * transfers ASAP alone. RDCUCL_E_BUSY: asked during steps 1 and 2 of a
 * device reset (RdcuClDevReset), nothing asked of the bus. Another
 * failure is the request's, mapped as any is.
 *
 * Context: work; lock not held. May wait: the request goes down the stack
 * and is waited for. A layer below that bounds the wait ends the request at
 * its bound and answers RDCUCL_E_TIMEOUT once the request has ended; the
 * wait is then as long as the stack takes to end a cancelled request.
 */
RDCUCL_STATUS RdcuClBusFrame(RDCUCL_DEV *dev, ULONG *frame);

/* ------------------------------------------------------------------ */
/* Streams (roadmap question 38; record 0006, section 6)              */
/* ------------------------------------------------------------------ */

/* The three meanings rdc-usb-windows record 0011, section 5.6, keeps
   apart, here as three things that are never derived from each other:
   the declaration (the core recovers a failed stream itself, by
   RdcuClPipeReset or RdcuClDevReset after RdcuClPipeCancel on every
   pipe of the set), the controller's restriction (this controller would
   hold a declaring core's endpoints to the contract), and the per-pipe
   acknowledgment (this pipe is held: after a cancel it runs nothing until
   the core resets it). The values are this contract's own: an adapter
   maps each to and from rdc-usb-core's and Windows' names (record 0002,
   section 9), and HC_FLAGGED deliberately equals no Windows bit, so that a
   missed mapping does not pass for a right one. */
#define RDCUCL_STREAMS_CLIENT_RECOVERS  0x00000001UL    /* in: the declaration */
#define RDCUCL_STREAMS_HC_FLAGGED       0x00000002UL    /* out: the controller's restriction */

/* What RdcuClStreamsOpen answers. AckMask: bit i set when pipes[i] was
   acknowledged. */
typedef struct RdcuClStreams {
    ULONG           Granted;        /* streams open on every pipe of the set, ids 1..Granted */
    ULONG           Flags;          /* RDCUCL_STREAMS_HC_FLAGGED */
    ULONG           AckMask;
} RDCUCL_STREAMS;

#define RDCUCL_STREAMS_PIPES_MAX    8UL     /* pipes in one set (UAS needs three) */

/* How many streams can be opened on every pipe of the set: the smallest
   of each endpoint's MaxStreams (its SuperSpeed companion descriptor) and
   the layer below's limit; 0 when streams cannot be used (not
   SuperSpeed, a controller or stack without them, or no route of its own
   for one stream, which RdcuClXferCancel needs). *flags gets
   RDCUCL_STREAMS_HC_FLAGGED as the controller states it; reading it binds
   nothing.
   Answered from what the layer below read when the function was bound.
   Context: work; lock not held. Never waits. */
RDCUCL_STATUS RdcuClStreamsQuery(RDCUCL_PIPE *const *pipes, ULONG count,
                                 ULONG *streams, ULONG *flags);

/* Opens want streams on every pipe of the set, none of which has
   transfers pending or streams open, with the declaration in flags. All
   or nothing: on any failure no pipe of the set has streams open. The
   grant is exact (want, when want is not above RdcuClStreamsQuery's
   answer) unless the layer below runs out of resources, which fails the
   open (rdc-usb-windows record 0011, section 3.4).
   Context: work; lock not held. May wait. */
RDCUCL_STATUS RdcuClStreamsOpen(RDCUCL_PIPE *const *pipes, ULONG count,
                                ULONG want, ULONG flags,
                                RDCUCL_STREAMS *answer);

/* Closes the streams of every pipe of the set: every transfer on them
   completed first, as cancelled. The pipes stay open but take no
   transfer until an RdcuClIfSelect of their interface opens them again:
   Windows 8's rule for a client of Windows' own stack (no I/O on the
   endpoint's own handle once streams have been opened, even after they
   are closed; rdc-usb-windows record 0011, section 4.2), kept on every
   host so that a core behaves the same on each. RDCUCL_E_KEPT: a
   transfer of the set is kept (the drain rule).
   Context: work; lock not held. May wait. */
RDCUCL_STATUS RdcuClStreamsClose(RDCUCL_PIPE *const *pipes, ULONG count);

#endif /* RDCUCLLE_H */
