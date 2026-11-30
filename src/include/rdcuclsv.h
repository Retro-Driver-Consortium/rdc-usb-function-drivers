/*
 * rdcuclsv.h - the class-driver contract's beside edge: the services a
 * class core asks of the host it is built into (design record 0002,
 * sections 2 and 11; roadmap task 1.2).
 *
 * DRAFT, under the one mark of the contract, RDCUCL_CONTRACT_DRAFT in
 * rdcuclle.h (record 0002, section 11; roadmap question 140): any of it
 * may change between drafts without counting as a change of the contract.
 * The cores moved onto the contract include it, as the adapters of
 * src/adapt do.
 *
 * What it holds:
 *   - the instance's handle, RDCUCL_HOST, and the lock's token;
 *   - the services, prefixed RdcuCl, each defined by the host a core is
 *     built into and bound at link time, as the lower edge's operations
 *     are (rdcuclle.h): memory, memory a transfer may use, the instance's
 *     lock, the clock and a short stall, the waits and their events, the
 *     wake of the work entry, the deferred entry at a time, a setting by
 *     its index, a line of the log.
 *
 * The names are this contract's own, apart from rdc-usb-core's RdcuSvc
 * services (rdcuhost.h), which take the handle of one controller where
 * these take the handle of one core instance (roadmap question 135). A
 * host that serves both, as rdc-usb-dos's bodies do, defines these over
 * its RdcuSvc services where the meanings are the same; a WDM front end
 * defines them over the kernel's calls. Nothing of rdcuhost.h is
 * included.
 *
 * The words of contexts are rdcuclle.h's, with one narrowing for this
 * edge (roadmap question 136): a class core has no interrupt entry
 * (record 0002, section 4), so "any" here is work or deferred, and no
 * service is called in interrupt context.
 *
 * The lock (roadmap questions 137 and 141): one per core instance,
 * RdcuClLock and RdcuClUnlock. It is not reentrant, and no core holds two
 * instances' locks at once. With it held a core calls only RdcuClUnlock,
 * RdcuClClockMs, RdcuClStall, RdcuClEventSet, RdcuClEventReset,
 * RdcuClWakeWork, RdcuClTimerAt and RdcuClLogLine, and no operation of
 * the lower edge. "Lock not held" below names it.
 *
 * C89, ASCII. Built with MSVC 6.0 and Open Watcom 2 by the host tests,
 * and compiled alone on the four toolchains of question 17, after the
 * kit's ntddk.h where a kit is used (scripts\test-contract.ps1; roadmap
 * questions 906 to 908).
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUCLSV_H
#define RDCUCLSV_H

#include "rdcuclle.h"

/* ------------------------------------------------------------------ */
/* The handles                                                        */
/* ------------------------------------------------------------------ */

/* The host's handle of one core instance, an incomplete type to the core:
   given to the core's attach entry (rdcuclen.h) and valid until its
   detach entry returns. Every service that belongs to an instance takes
   it; memory, the clock, the stall and the log take none. */
typedef struct RdcuClHost   RDCUCL_HOST;

/* What RdcuClLock returns, given back to RdcuClUnlock unchanged. */
typedef PVOID               RDCUCL_TOKEN;

/* ------------------------------------------------------------------ */
/* Memory                                                             */
/* ------------------------------------------------------------------ */

/* Ordinary memory: zeroed, aligned to at least a pointer, never moved or
   paged out while allocated. NULL on failure; the caller backs out what
   it acquired.
   Context: work, deferred; lock not held. Never waits. */
PVOID RdcuClMemAlloc(ULONG size);

/* Gives it back; NULL does nothing.
   Context: work, deferred; lock not held. Never waits. Cannot fail. */
void RdcuClMemFree(PVOID p);

/* Memory a transfer may use as its buffer: zeroed, contiguous, below
   4 GB, aligned to align (a power of two); its CPU address is returned
   and its 32-bit device address stored in *devaddr. NULL on failure.
   Context: work; lock not held. May wait. */
PVOID RdcuClDmaAlloc(RDCUCL_HOST *host, ULONG size, ULONG align,
                     ULONG *devaddr);

/* Gives it back, with the size it was asked with; only once no transfer
   uses it.
   Context: work; lock not held. May wait. Cannot fail. */
void RdcuClDmaFree(RDCUCL_HOST *host, PVOID p, ULONG size);

/* ------------------------------------------------------------------ */
/* The instance's lock                                                */
/* ------------------------------------------------------------------ */

/* Takes the instance's lock (cls_lock, record 0002, section 2), which
   guards the core's own state against its deferred entry and its
   completions. Spins, never waits. Not reentrant; no other instance's
   lock held at the same time (question 141).
   Context: work, deferred; lock not held. Cannot fail. */
RDCUCL_TOKEN RdcuClLock(RDCUCL_HOST *host);

/* Lets it go: the same instance, the token RdcuClLock returned.
   Context: work, deferred; the lock held. Cannot fail. */
void RdcuClUnlock(RDCUCL_HOST *host, RDCUCL_TOKEN token);

/* ------------------------------------------------------------------ */
/* Time                                                               */
/* ------------------------------------------------------------------ */

/* A monotonic count of milliseconds, 32 bits, wrapping.
   Context: any; lock held or not. Never waits. Cannot fail. */
ULONG RdcuClClockMs(void);

/* A short busy wait of at least us microseconds; for the gaps a device's
   specification asks between two register-free steps, not for waiting
   on a device.
   Context: any; lock held or not. Never gives up the processor. */
void RdcuClStall(ULONG us);

/* ------------------------------------------------------------------ */
/* Waiting                                                            */
/* ------------------------------------------------------------------ */

/* The result of RdcuClSleep and RdcuClEventWait, cancelled before
   signalled before timed out. Cancelled: the host has begun to detach the
   instance (the device left or the driver stops); every wait of it
   returns at once from then on, and the core ends what it was doing
   (record 0002, section 7, choice 3: an operation of a detached instance
   answers RDCUCL_E_CANCELLED). */
#define RDCUCL_WAIT_SIGNALLED   0UL
#define RDCUCL_WAIT_ELAPSED     1UL     /* sleep: the time passed */
#define RDCUCL_WAIT_TIMED_OUT   1UL     /* event wait: the time passed first */
#define RDCUCL_WAIT_CANCELLED   2UL

/* Waits at least ms milliseconds, unless the instance is being detached.
   On a host with no thread it is served as rdc-usb-core's record 0007
   serves its work entry (roadmap question 19): the deferred entry of the
   instance may run inside it, never a work entry.
   Context: work; lock not held. May wait. Returns RDCUCL_WAIT_ELAPSED or
   RDCUCL_WAIT_CANCELLED. */
ULONG RdcuClSleep(RDCUCL_HOST *host, ULONG ms);

/* An event a work entry waits on, set from a completion or the deferred
   entry; its storage in the core's object, opaque to it. Its kind is
   stated at RdcuClEventInit and kept for its life:
   RDCUCL_EVENT_SYNCHRONIZATION  a wait that returns signalled consumes
                                 the signal;
   RDCUCL_EVENT_NOTIFICATION     once set it stays set until
                                 RdcuClEventReset.
   RdcuClEventInit leaves it not signalled. */
#define RDCUCL_EVENT_SIZE           32
#define RDCUCL_EVENT_SYNCHRONIZATION 1UL
#define RDCUCL_EVENT_NOTIFICATION    2UL

typedef struct RdcuClEvent {
    PVOID       Storage[RDCUCL_EVENT_SIZE / sizeof(PVOID)];    /* the host's, aligned to a pointer */
} RDCUCL_EVENT;

/* Init: context any; lock not held. Set and reset: context any; lock held
   or not. None waits; none fails. */
void RdcuClEventInit(RDCUCL_HOST *host, RDCUCL_EVENT *ev, ULONG kind);
void RdcuClEventSet(RDCUCL_HOST *host, RDCUCL_EVENT *ev);
void RdcuClEventReset(RDCUCL_HOST *host, RDCUCL_EVENT *ev);

/* Waits until ev is set, ms milliseconds pass or the instance is being
   detached. Signalled from a synchronization event has consumed the
   signal; timed out or cancelled leaves the event as it was. Served on a
   host with no thread as RdcuClSleep is.
   Context: work; lock not held. May wait. Returns RDCUCL_WAIT_SIGNALLED,
   RDCUCL_WAIT_TIMED_OUT or RDCUCL_WAIT_CANCELLED. */
ULONG RdcuClEventWait(RDCUCL_HOST *host, RDCUCL_EVENT *ev, ULONG ms);

/* ------------------------------------------------------------------ */
/* The entries, asked for                                             */
/* ------------------------------------------------------------------ */

/* Asks for the instance's work entry to run soon (wake_work): from a
   completion that needs work context, as clearing a halt does (record
   0002, section 1, "From a completion to work"). Idempotent; a wake asked
   while the work entry runs brings the next call forward, never lost.
   Context: any; lock held or not. Never waits. Cannot fail. */
void RdcuClWakeWork(RDCUCL_HOST *host);

/* Asks for one run of the instance's deferred entry when ms milliseconds
   from now have passed (timer_at; 0: soon). Only the earliest asked run
   is kept: a later ask never delays one due earlier. The run is never
   early; it may be late by the host's tick. Not cancellable: the core
   checks its own deadlines on every run against RdcuClClockMs.
   A run asked inside Attach is made only after Attach has returned
   RDCUCL_OK. Once the host has begun to detach the instance no run is made, an
   earlier ask's included, and an ask does nothing (rdcuclen.h).
   The horizon: ms is at most RDCUCL_TIMER_MAX, under 2^31, so that two
   deadlines on the wrapping clock always compare; a larger delay is the
   core's error and is not taken (a core that waits longer asks again
   from its deferred entry).
   Context: any; lock held or not. Never waits. Cannot fail. */
#define RDCUCL_TIMER_MAX        0x7FFFFFFFUL
void RdcuClTimerAt(RDCUCL_HOST *host, ULONG ms);

/* ------------------------------------------------------------------ */
/* Settings                                                           */
/* ------------------------------------------------------------------ */

/* A setting by its index in the core's own table of settings (rdcuclen.h,
   RDCUCL_CLASS.Settings; roadmap question 139), each named RdcUsb and
   the device kind (README.md, "Names"). RDCUCL_OK with *value: the value
   the host's store holds when it lies within the entry's Min and Max,
   else the entry's Default. RDCUCL_E_PARAM: no such index, *value
   untouched.
   Context: work; lock not held. May wait. */
RDCUCL_STATUS RdcuClConfigGet(RDCUCL_HOST *host, ULONG setting,
                              ULONG *value);

/* ------------------------------------------------------------------ */
/* Log                                                                */
/* ------------------------------------------------------------------ */

/* One finished line of ASCII text, a bounded enqueue: the host copies or
   drops it and never waits on a sink inside the call. FALSE: dropped.
   Context: any; lock held or not. Never waits. */
BOOLEAN RdcuClLogLine(const char *text);

#endif /* RDCUCLSV_H */
