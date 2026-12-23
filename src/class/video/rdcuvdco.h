/*
 * rdcuvdco.h (WINUSB 1.4-pre's usbvideo.h) - USB Video Class cameras (rdcuvdco.c)
 */
#ifndef USBVIDEO_H
#define USBVIDEO_H

#include "rdcuclle.h"
#include "rdcuclsv.h"
#include "rdcuclen.h"
#include "rdcuvdio.h"

/* The core on the class-driver contract (design record 0041, section 7; question 831): one
   instance a VideoControl interface, made by the class table's Attach; no table of cameras, no
   camera id and no worker of its own (question 832). */
extern const RDCUCL_CLASS RdcuVdClass;      /* interfaces of class 0Eh, subclass 01h (UVC 1.5, A.1, A.2) */

#define RDCUVD_XFER_MAX 16
#define RDCUVD_XFER_CEIL 64   /* hard bound for host arrays and the plan */
#define RDCUVD_PKT_MAX  64

typedef struct RDCUVD_PLAN {
    ULONG FourCC;
    USHORT Width, Height;
    ULONG Interval;              /* negotiated */
    ULONG FrameBytes;
    ULONG FrameAlloc;            /* bytes in each of the three buffers */
    ULONG Frames;
    ULONG Payload;               /* negotiated dwMaxPayloadTransferSize */
    ULONG Iso;                   /* 1 isochronous, 0 bulk */
    ULONG Alternate;             /* 0 for bulk */
    ULONG EpInterval;            /* the endpoint's bInterval */
    ULONG PacketBytes;           /* bytes per service interval, 0 for bulk */
    ULONG Packets;               /* packets per transfer, 0 for bulk */
    ULONG Transfers;             /* transfers actually allocated */
    ULONG TransferBytes;
    ULONG QueuedUs;              /* 0 for bulk */
    ULONG Speed;                 /* RDCUCL_SPEED_* */
    RDCUCL_PIPE *Pipe;
} RDCUVD_PLAN;

typedef struct RDCUVD_HOSTCFG {
    ULONG QueueMs;               /* 0 uses the core's own figures */
    ULONG Pieces;                /* 1 keeps frames in error out of the ready slot */
    RDCUCL_STATUS (*Plan)(PVOID context, const RDCUVD_PLAN *plan);
    PVOID Context;
    ULONG XferMax;               /* isochronous transfer limit, 0 uses RDCUVD_XFER_MAX, capped at RDCUVD_XFER_CEIL */
} RDCUVD_HOSTCFG;

/* The upward calls (question 832). The camera's id, its device's number and its table are the
   host's: In->Id, Ctl->Id and Get->Id are not read, and Info answers Id and DevIndex 0.
   Info: context work, deferred; lock not held; never waits.
   Start, Stop, Control: context work, on a thread of the host's that may wait (the instance's
   executor outside its entries, or a thread of the front end's own), one call at a time, never
   beside Attach or Detach (the host makes none once it begins the detach, and waits for one
   running); Work and a device reset's entries may run beside them, or above one parked; lock
   not held; may wait. Each answers RDCUCL_E_GONE once the detach has begun, RDCUCL_E_BUSY
   while a device reset runs (Stop is then taken: it waits until every reset begun has ended,
   then stops the stream itself under its hold and answers only then, or answers
   RDCUCL_E_BUSY, to be asked again, while Work's recovery holds the stream or a reset begun
   after it took the stream refuses its close, or answers the layer below's refusal of
   alternate 0, tried again by its next try, or RDCUCL_E_KEPT once a transfer is kept and the
   streaming alternate stays selected; the stream is not
   started again after it).
   Once a transfer of the instance was kept, Start answers RDCUCL_E_KEPT, Stop and Control are
   carried out (no stream runs; Stop answers RDCUCL_E_KEPT where the streaming alternate stays
   selected) and GetFrame answers RDCUCL_E_PARAM.
   GetFrame: as Start, but never waits: the newest whole frame after Get->LastSequence, the
   bytes written to Out with the header, 0 when there is none yet (Get->TimeoutMs is not read:
   the wait is the host's, told by RdcuVdFrameReady), below 0 a status: RDCUCL_E_PARAM when
   the camera does not stream. */
void    RdcuVdInfo(RDCUCL_INST *inst, WINUSB_CAMERA *out);
RDCUCL_STATUS RdcuVdStart(RDCUCL_INST *inst, const WINUSB_VID_START *In, WINUSB_VID_STATUS *Out);
RDCUCL_STATUS RdcuVdStop(RDCUCL_INST *inst);
RDCUCL_STATUS RdcuVdControl(RDCUCL_INST *inst, WINUSB_VID_CONTROL *Ctl);
LONG    RdcuVdGetFrame(RDCUCL_INST *inst, const WINUSB_VID_GET *Get, UCHAR *Out, ULONG Size);

/* SetHost: context work, lock not held, never waits. RDCUCL_E_BUSY while a stream
   runs, its pipe is open, a transfer is kept, a device reset runs, or
   a wanted stream is waiting for recovery.
   RDCUCL_E_GONE after detach has begun. NULL cfg restores the defaults.
   Plan, if supplied, runs in work context outside the lock before the first
   submit. It may neither wait nor call into the instance. A refusal is
   returned by Start. */
RDCUCL_STATUS RdcuVdSetHost(RDCUCL_INST *inst, const RDCUVD_HOSTCFG *cfg);

/* ReadFrame: as GetFrame, with Pieces set and one kind of reader per instance.
   Offset 0 takes the newest unread frame and writes Hdr with its whole length.
   Later offsets copy only from that held frame. Returns bytes copied, or
   RDCUCL_E_BUSY without a new frame or hold or while a wanted stream
   waits for recovery, RDCUCL_E_PARAM when stopped,
   when Offset is 0 and Hdr is NULL, or when Size is nonzero and Out is NULL.
   The hold ends at the frame's end, at the next offset 0, or on stop. */
LONG RdcuVdReadFrame(RDCUCL_INST *inst, ULONG Offset, UCHAR *Out, ULONG Size, WINUSB_VID_FRAME_HDR *Hdr);

/* The host's: a new whole frame is ready to be read. Context: a completion's (deferred, or a
   host's stall and poll); lock not held; never waits. */
void    RdcuVdFrameReady(RDCUCL_HOST *host);

#endif
