/*
 * rdcuclwh.h - the WDM host: the class-driver contract's services
 * (src/include/rdcuclsv.h) over the kernel and its entries (rdcuclen.h)
 * driven for one core instance, over the URB adapter (rdcuclaw.h), so that
 * a WDM front end binds, runs and detaches a class core by its class table
 * (design record 0031, sections 5 and 11; record 0029, section 2, "The
 * services"; record 0030, section 2.1, item 3). It knows no device kind.
 *
 * DRAFT, as the contract is (draft 0.3). How a front end uses it: at its
 * DriverEntry, RdcuPlatInit with its registry path (rdcuplat.h) and
 * RdcuClAwImage with its driver object (rdcuclaw.h, the
 * image's hold; without it no start binds); at its start request, once
 * the bus below has completed it, RdcuClWhCreate with the core's class
 * table and the settings it read, then RdcuClWhStart on
 * the device object below its own; at its stop or removal RdcuClWhStop,
 * then RdcuClWhDelete. Each instance has two system threads (question
 * 616): its executor, which runs Attach, Work, the reset entries through
 * the adapter, the front end's calls (RdcuClWhCall, RdcuClWhSuspend,
 * RdcuClWhResume; question 775) and Detach, one at a time (rdcuclen.h);
 * and its deferred thread, which waits on the instance's timer and runs
 * Deferred.
 *
 * Includes rdcuclaw.h and rdcuclen.h; no kit header.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUCLWH_H
#define RDCUCLWH_H

#include "rdcuclaw.h"
#include "rdcuclen.h"

/* Work or deferred. Pool storage freed by RdcuClMemFree. Only the
   leading clear bytes are initialized. The caller owns the rest. */
PVOID RdcuClWhAllocPrefix(ULONG size, ULONG clear);

/* The standalone MIDI start probe (record 0062). */
#if defined(RDCUMD_START_TRACE) || defined(RDCUAU_START_TRACE)
void RdcuClStartTrace(const char *stage, ULONG a, ULONG b, ULONG c, ULONG d);
#else
#define RdcuClStartTrace(stage, a, b, c, d) ((void)0)
#endif

/* Makes the host of one instance of a core: its lock, events, timer and
   settings stand, nothing is bound and no thread runs. values holds the
   value the front end read from its store for each of cls->Settings, in
   order (the entry's Default for one not stored), or is NULL for every
   Default; it is copied. RDCUCL_OK with *host. RDCUCL_E_PARAM: a table of
   another contract version, without Attach, Detach or Work, with settings
   and no table of them, or with a ResetRestore and no ResetEnd (rdcuclen.h).
   RDCUCL_E_NOMEM.
   Context: work (PASSIVE_LEVEL). */
RDCUCL_STATUS RdcuClWhCreate(const RDCUCL_CLASS *cls, const ULONG *values,
                             RDCUCL_HOST **host);

/* RdcuClWhStart's interface_number when the front end does not know it:
   the executor attaches the core to the first interface of the bound set
   that its class table matches (rdcuclwm.h; design record 0029, section 9;
   roadmap question 630); none matching answers RDCUCL_E_PARAM, as an
   Attach that refuses. */
#define RDCUCL_WH_IF_MATCH      0xFFFFFFFFUL

/* Binds the function on lower (RdcuClAwBind with mask), starts the
   executor and runs the core's Attach on it for interface_number (or the
   interface RDCUCL_WH_IF_MATCH chooses), and returns its answer. RDCUCL_OK: the instance runs, its deferred thread
   started, its reset entries given to the adapter. Any other status: the
   function unbound and no thread left; the host may be started again or
   deleted. RDCUCL_E_BUSY: already started. The bind holds the image for
   the session before its first request and before any thread is made
   (rdcuclaw.h; record 0031, section 14, question 930). On VMM or when
   WDM 1.10 is unavailable, RdcuClWhStop waits for the thread's end event
   and pauses. The image hold covers the thread's final instructions.
   Context: work (PASSIVE_LEVEL) in the system process, where
   PsCreateSystemThread is to be called on Windows 98, ME and 2000: the
   front end's start path, on the thread that delivers its start request
   (inferred for the PnP manager's requests, not read on a running
   system); never a user's request. May wait.
   With lower NULL (design record 0047, section 6) no function is bound:
   an instance over something its front end gives it in place of a device
   (the storage unit core over the UAS engine), Attach given no device
   (dev NULL) and interface_number as it is, the adapter given no reset
   entries; RDCUCL_E_PARAM for RDCUCL_WH_IF_MATCH, there being no
   interface to match. Its executor, its deferred thread, the front end's
   calls and the stop are as for any instance. */
RDCUCL_STATUS RdcuClWhStart(RDCUCL_HOST *host, struct _DEVICE_OBJECT *lower,
                            const ULONG *mask, ULONG interface_number);

/* Before Start. The class handles the late-handback transfer statuses. */
void RdcuClWhEnableHandback(RDCUCL_HOST *host);

/* Opt in to bounded stalls for the core's waits, URB requests and
   drains, and the legacy join grace period. Serialize with Start and Stop. */
void RdcuClWhUseStallWaits(RDCUCL_HOST *host);

/* Enable the adapter's single-slot inline retire for this host.
   Serialize with Start and Stop. Context: work, before transfers run. */
void RdcuClWhUseInlineRetire(RDCUCL_HOST *host);

/* As RdcuClWhStart, with a size callback passed to RdcuClAwBindSized. */
RDCUCL_STATUS RdcuClWhStartSized(RDCUCL_HOST *host, struct _DEVICE_OBJECT *lower,
                                 const ULONG *mask, ULONG interface_number,
                                 RDCUCL_AW_SIZE size, PVOID context);

/* Detaches the instance: the detach begun at one moment (rdcuclen.h:
   every wait of the instance answers RDCUCL_WAIT_CANCELLED, no Deferred is
   entered, a run asked is dropped; a Deferred admitted before it has
   returned), the deferred thread's end waited for,
   then Detach on the executor, the function unbound and the executor's end
   waited for, each thread's own end waited for on the thread. Nothing is
   done for a host not started.
   Context: work (PASSIVE_LEVEL) in the system process, as RdcuClWhStart
   (a thread's handle, kept where its object could not be referenced, is a
   handle of that process on Windows 98, ME and 2000): the front end's
   stop or removal path; not the instance's own threads. May wait. */
void RdcuClWhStop(RDCUCL_HOST *host);

/* Frees a host that is not started (stopped, or never started).
   Context: work. */
void RdcuClWhDelete(RDCUCL_HOST *host);

/* For a front end: the core's instance (NULL until Attach has returned
   RDCUCL_OK) and the function's handle (NULL until bound).
   Context: any, while the host stands. */
RDCUCL_INST *RdcuClWhInst(const RDCUCL_HOST *host);
RDCUCL_DEV *RdcuClWhDev(const RDCUCL_HOST *host);

/* A front end's function run on the executor (RdcuClWhCall), given the
   core's instance and the context the front end passed. It is a work
   entry of the instance as rdcuclen.h has them: work context, outside
   every lock, no other work entry of the instance running beside it;
   it may wait, and its waits answer RDCUCL_WAIT_CANCELLED once the
   detach has begun. */
typedef void (*RDCUCL_WH_FN)(RDCUCL_INST *inst, PVOID context);

/* Runs fn on the instance's executor, between two of its work entries,
   and returns when it has returned (design record 0031, section 13;
   roadmap question 775): for an upward function of a core that is to run
   "not beside another work entry of the instance", which a front end's
   own thread cannot promise. Calls are run one at a time in the order
   they were made, each before the executor's next Work.
   RDCUCL_OK: fn ran. RDCUCL_E_CANCELLED: fn was not run, because the
   host is not running, its Attach has not answered RDCUCL_OK, or the
   detach had begun before the executor took the call (a call waiting
   then is answered so before Detach is entered). RDCUCL_E_PARAM: no
   host or no fn.
   Context: work (PASSIVE_LEVEL), never on the instance's own threads (on
   the executor, as from inside a core's notification that its Work runs,
   the call would wait for itself), nor with RdcuClWhStop running on the
   same thread. May wait. */
RDCUCL_STATUS RdcuClWhCall(RDCUCL_HOST *host, RDCUCL_WH_FN fn, PVOID context);

/* The class table's Suspend and Resume (rdcuclen.h), run as RdcuClWhCall
   runs a function, so that neither is entered beside another work entry
   (question 776). A front end calls them from its power requests: Suspend
   before its device leaves D0, Resume once it is in D0 again (record
   0031, section 13). Suspend copies the flags to answer if supplied
   (zero if the entry did not run). Resume returns the core's answer.
   Both return the call's error if it was not admitted, or RDCUCL_OK for
   a NULL entry. Context: as RdcuClWhCall. */
RDCUCL_STATUS RdcuClWhSuspend(RDCUCL_HOST *host, ULONG *answer);
RDCUCL_STATUS RdcuClWhResume(RDCUCL_HOST *host, ULONG hint);

/* The front end owns this state, zeroed on start. Its power worker
   serializes Declare and Wake and holds the host bound. Withdraw runs
   as the storage worker exits or after the UAS function worker joins,
   before detach. All may wait at PASSIVE_LEVEL with no spin lock held
   (record 0033, section 4). */
typedef struct RdcuClWhPower {
    ULONG SleepEpoch;
    BOOLEAN Declared;
} RDCUCL_WH_POWER;

void RdcuClWhPowerDeclare(RDCUCL_HOST *host, RDCUCL_WH_POWER *power, ULONG answer);
RDCUCL_STATUS RdcuClWhPowerWake(RDCUCL_HOST *host, RDCUCL_WH_POWER *power);
void RdcuClWhPowerWithdraw(RDCUCL_HOST *host, RDCUCL_WH_POWER *power);

#endif /* RDCUCLWH_H */
