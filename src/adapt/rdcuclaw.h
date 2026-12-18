/*
 * rdcuclaw.h - the kernel part of the adapter of the class-driver
 * contract's lower edge (src/include/rdcuclle.h) over the bus driver's
 * URBs: what a WDM front end or the WDM host (rdcuclwh.h) calls besides
 * the RdcuCl operations themselves (design record 0031, sections 4 and 10;
 * roadmap task 1.4).
 *
 * DRAFT, as rdcuclle.h is (draft 0.3). rdcuclaw.c defines every operation
 * of rdcuclle.h over IOCTL_INTERNAL_USB_SUBMIT_URB and the port requests,
 * with the decisions of the pure part (rdcuclau.h); a core links one
 * adapter, so a binary that links this file links neither rdcuclad.c nor
 * another definition of the operations.
 *
 * One function a device object (record 0031, question 613): the front end
 * binds the device object its own sits on, which the hub driver (or the
 * composite driver above it) gives one function; a second bind on the same
 * lower device object is refused, and a device reset's three steps
 * (rdcuclle.h, RdcuClDevReset) run for that one function.
 *
 * Includes rdcuclle.h only; the kit's types are named by their structure
 * tags, so a file that includes this one needs no kit header for it.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUCLAW_H
#define RDCUCLAW_H

#include "rdcuclle.h"

struct _DEVICE_OBJECT;
struct _DRIVER_OBJECT;

/* The image's hold (design record 0031, section 14, item 4; questions 930
   and 933, maintainers: "hold images"; question 977): the image that links
   this file stays loaded for the session from before the first request of
   its first bind, by a named device object of its driver's own
   (\Device\RdcuClHold and the driver object's address in hexadecimal),
   never deleted. Every request and transfer has a completion routine of
   the image, and WDM 1.0 has no call that shows a completion routine has
   returned, so no later moment is one at which the image could be let go
   knowing none of its routines runs; nor, on 98 and ME, is one after a
   thread's end taken by the WDM host's pause (question 930). */

/* Gives the adapter the front end's driver object, which the holding
   device is made on. Called once, by the front end's DriverEntry, before
   any bind; a later call, or NULL, changes nothing. Without it every bind
   answers RDCUCL_E_PARAM with nothing sent.
   Context: DriverEntry (PASSIVE_LEVEL). */
void RdcuClAwImage(struct _DRIVER_OBJECT *driver);

/* Opt in on a new binding, before handing it to the core. The processor
   stalls bound synchronous requests and drains on VMM during removal. */
void RdcuClAwUseStallWaits(RDCUCL_DEV *dev);

#ifndef RDCU_AW_INLINE_RETIRE
#define RDCU_AW_INLINE_RETIRE 0
#endif

/* Opt in to inline retirement on single-processor NTKERN only.
   Context: work, before transfers run. */
void RdcuClAwUseInlineRetire(RDCUCL_DEV *dev);

/* Waits on an event or mutex without a bound. Windows 98 can return from
   such a wait before the object is signalled, while its signaller still
   owns what the caller is about to use or release, so the wait is made
   again, after a 1 ms processor stall, until it answers STATUS_SUCCESS.
   No timer is used, so it is safe where VMM can lose one
   (RdcuClAwUseStallWaits). Not for a thread object on Windows 98 or ME.
   Context: PASSIVE_LEVEL, or APC_LEVEL in a stream class callback, no
   lock held. */
void RdcuClAwWaitSignal(void *object);

/* WaitAny on one or two kernel objects, at most ms; zero only looks.
   Returns STATUS_WAIT_0 + the object's index, or STATUS_TIMEOUT.
   Context: PASSIVE_LEVEL, no lock held. */
long RdcuClAwWaitMs(ULONG n, PVOID *objs, ULONG ms);

/* Poll one kernel event, or either of two if other is supplied, with
   a bound of ms of processor stalls. Returns STATUS_WAIT_0 + the
   event's index, or STATUS_TIMEOUT.
   Context: PASSIVE_LEVEL, with no lock held. */
long RdcuClAwStallWait(void *event, void *other, unsigned long ms);

/* The most transfers a core may state at RdcuClPipeOpen
   (RDCUCL_PIPE_CAPS.Transfers): each takes a slot of the pipe, an IRP and a
   URB allocated at the open (record 0031, section 4; question 612). */
#define RDCUCL_AW_SLOTS_MAX     32UL

/* Binds the function the front end's device object sits on: reads the
   device descriptor and the configuration (9 bytes, then wTotalLength),
   asks the bus for the speed (record 0031, question 603), and selects the
   configuration with every interface of the set at alternate 0 and
   MaximumTransferSize 64 KiB on every pipe (question 604).
   lower is the device object the front end's is attached to; it stays
   referenced by the front end until RdcuClAwUnbind has returned. mask is
   the function's interface set, eight words, bit n % 32 of word n / 32
   for interface n (as RDCUCL_DEV_INFO.InterfaceMask); NULL takes every
   interface of the configuration (question 613).
   The image is held for the session (above) before the first request is
   sent.
   RDCUCL_OK with *dev. RDCUCL_E_PARAM: a mask that names an interface the
   configuration does not have, or none, or a device object already bound,
   or no driver object given (RdcuClAwImage). RDCUCL_E_NOMEM (the holding
   device among it), or the mapped status of a request that failed; on any
   failure nothing is left bound or allocated, but a request left to the
   stack keeps its block until its completion, and the image stays held.
   Context: work (PASSIVE_LEVEL); no lock held. May wait. */
RDCUCL_STATUS RdcuClAwBind(struct _DEVICE_OBJECT *lower, const ULONG *mask,
                           RDCUCL_DEV **dev);

/* A start-time callback, called after descriptor reads and before select.
   device is the 18-byte device descriptor. Return a pipe size in bytes,
   at most ceiling; zero takes the default. Context: work. May wait. */
typedef ULONG (*RDCUCL_AW_SIZE)(PVOID context, const UCHAR *device, ULONG ceiling);

RDCUCL_STATUS RdcuClAwBindSized(struct _DEVICE_OBJECT *lower, const ULONG *mask,
                                RDCUCL_AW_SIZE size, PVOID context, RDCUCL_DEV **dev);

/* Before opening pipes, in work context. The binding owns the context
   until unbind and the last provisional handback have both finished.
   The release callback can run in work or deferred context. */
void RdcuClAwKeepHandbacks(RDCUCL_DEV *dev, void (*release)(PVOID), PVOID context);

/* Ends a function: every pipe still open marked draining before any
   completion runs, then drained and closed. The function is freed once
   it has no kept slots. The image stays held for the session.
   The configuration is not unselected: the device may have left, and the bus
   unconfigures a device it removes. Not from a reset entry: refused,
   nothing done (the host unbinds after RdcuClDevReset has returned).
   Context: work; no lock held. May wait. */
void RdcuClAwUnbind(RDCUCL_DEV *dev);

/* Close lower-stack admission on an idle adapter while retaining its
   open pipes for the boot handoff. Reopen only after confirmed rollback.
   The caller serializes this with unbind. Context: work. */
RDCUCL_STATUS RdcuClAwHandoff(RDCUCL_DEV *dev, int hold);

/* Synchronous control with the independent result of handing the IRP down. */
RDCUCL_STATUS RdcuClDevControlEx(RDCUCL_DEV *dev, const UCHAR *setup,
                                 PVOID buffer, ULONG length, ULONG timeout_ms, ULONG *bytes,
                                 BOOLEAN *submitted);

/* A function's reset entries: rdcuclen.h's ResetBegin, ResetRestore and
   ResetEnd, with the meaning rdcuclac.h gives RDCUCL_AC_RESET_OPS, given to
   this adapter by the host (rdcuclwh.c) with the context it passes back.
   Any may be NULL; a Restore without an End is refused. */
typedef struct RdcuClAwResetOps {
    void          (*Begin)(PVOID ctx);
    RDCUCL_STATUS (*Restore)(PVOID ctx);
    void          (*End)(PVOID ctx, RDCUCL_STATUS result);
} RDCUCL_AW_RESET_OPS;

/* Gives the function its reset entries (ops NULL: none). RDCUCL_E_PARAM:
   not a bound function, or a Restore without an End; RDCUCL_E_BUSY: a reset
   of the function runs. The table stays the caller's until the unbind or
   the next call.
   Context: work. */
RDCUCL_STATUS RdcuClAwSetReset(RDCUCL_DEV *dev, const RDCUCL_AW_RESET_OPS *ops,
                               PVOID ctx);

/* The WDM bus ABI (rdcu_xfer.h, record 0033, section 4). Context: work. */
#define RDCUCL_AW_RESUME_QUERY      0UL
#define RDCUCL_AW_RESUME_DECLARE    1UL
#define RDCUCL_AW_RESUME_WITHDRAW   2UL
#define RDCUCL_AW_RESUME_REPORT     3UL
#define RDCUCL_AW_RESUME_RUNNING    0UL
#define RDCUCL_AW_RESUME_PENDING    1UL
#define RDCUCL_AW_RESUME_RPT_SAME       2UL
#define RDCUCL_AW_RESUME_RPT_VERIFIED   3UL
#define RDCUCL_AW_RESUME_RPT_FAILED     4UL

RDCUCL_STATUS RdcuClAwResumeState(RDCUCL_DEV *dev, ULONG op, ULONG value,
                                 ULONG *state, ULONG *epoch);

#endif /* RDCUCLAW_H */
