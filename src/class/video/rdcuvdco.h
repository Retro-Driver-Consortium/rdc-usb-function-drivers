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

/* The host's: a new whole frame is ready to be read. Context: a completion's (deferred, or a
   host's stall and poll); lock not held; never waits. */
void    RdcuVdFrameReady(RDCUCL_HOST *host);

#endif
