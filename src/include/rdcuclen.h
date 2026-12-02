/*
 * rdcuclen.h - the class-driver contract's entries: how a host binds a
 * class core to a device and drives it (design record 0002, sections 3, 4
 * and 11; roadmap task 1.2).
 *
 * DRAFT, under the one mark of the contract, RDCUCL_CONTRACT_DRAFT in
 * rdcuclle.h (record 0002, section 11; roadmap question 140). The cores
 * moved onto the contract include it, as the adapters of src/adapt do.
 *
 * Binding (roadmap question 138): each core defines one constant class
 * table, RDCUCL_CLASS, under a name of its own, which holds what it
 * matches (cls_match, data, not a call), its settings, and its entries as
 * pointers; a host is given the tables of the cores it is built with
 * (rdc-usb-dos's body several, a WDM front end one) and calls a core only
 * through its table. The lower edge and the services stay bound at link
 * time (rdcuclle.h, rdcuclsv.h): a binary holds one adapter and one host,
 * but more than one core.
 *
 * Contexts (record 0002, section 4): every entry but Deferred is called
 * in work context, outside every lock, one at a time for an instance (no
 * entry of an instance is entered while another of its work entries
 * runs), on the executor that runs Work; each may wait through
 * RdcuClSleep and RdcuClEventWait, served on a host with no thread as
 * rdc-usb-core's record 0007 serves its work entry (roadmap question 19).
 * Deferred is called in deferred context, never inside another Deferred
 * of the same instance and never once the host has begun to detach the
 * instance (below); on a host with a thread it may run while a work
 * entry runs, and the instance's lock (rdcuclsv.h) guards what both
 * touch.
 *
 * The detach (record 0016, section 1, fact 2; roadmap questions 305 and
 * 411) begins at one moment, before Detach is entered, the same as the one
 * from which the instance's waits answer RDCUCL_WAIT_CANCELLED
 * (rdcuclsv.h). From that moment the host enters no Deferred of the
 * instance, and a run asked by RdcuClTimerAt, before it or after, is not
 * made; a Deferred running then has returned before Detach is entered. So
 * Detach waits for no Deferred, and what Deferred alone would finish (a
 * queued event, a key held down) Detach finishes itself. Completions of the
 * instance's transfers still run, in a completion's context (rdcuclle.h:
 * deferred, or a work-context wait of the layer below that runs those it
 * finds), until its pipes are closed.
 *
 * Attach has the same rule at its other end: the host enters no Deferred
 * of the instance before its Attach has returned RDCUCL_OK. A run asked
 * inside Attach is made after it; one asked by an Attach that fails is
 * never made. So an Attach that fails gives back its memory with no
 * Deferred to wait for.
 *
 * The one exception to "one at a time": a device reset (RdcuClDevReset;
 * record 0008, section 3.8). The core calls it from one of its own work
 * entries (Work, or another work entry), in work context with its lock
 * not held, as every lower-edge operation is called. Inside that call, on
 * the same thread and before it returns, the adapter runs ResetBegin,
 * ResetRestore and ResetEnd of every instance bound on the device: for
 * the calling instance these are nested inside its own work entry, which
 * is suspended in the call; for a peer they run on the calling thread,
 * beside whatever the peer runs or has parked, its own operations on the
 * device answering RDCUCL_E_BUSY or RDCUCL_E_REFUSED meanwhile (the gate
 * of section 3.8). So a core's reset entries take its lock for the state
 * they share with its other entries, and do not assume that its work
 * entry is idle. No other work-context entry of an instance (Attach,
 * Detach, Work, a reset entry, Suspend, Resume) is entered inside its reset
 * entries, and a reset asked from inside them answers RDCUCL_E_BUSY.
 * Deferred is not a work-context entry and this rule does not bar it: it
 * may run beside the reset entries as beside any work entry, under the
 * instance's lock, and by its own rules above.
 * The reset entries are entered only during a device reset: inside
 * RdcuClDevReset, or through the adapter's reset upcalls for a reset the
 * host makes itself (record 0008, section 18). They may wait, as any work
 * entry; a host with no thread serves those waits on the calling work
 * entry's own stack, the stack parked at a wait being the caller's.
 *
 * A detach beside a reset (record 0002, section 11; roadmap question
 * 1030): a core cannot keep the host's handle or its transfers'
 * completions past Detach, which a reset's drains and its remaining entries
 * would reach, so the host keeps the two apart. No Detach of an instance
 * is entered while a reset of its device runs: a detach due meanwhile is
 * made once the reset has returned; its beginning may be marked meanwhile,
 * and the reset still enters the instance's remaining reset entries, so a
 * ResetBegin entered is always followed by its ResetEnd. Inside the
 * device's absence, which comes inside a reset only once its entries are
 * over (a cycle has none), Detach may be entered as for any absence. Once
 * the host is about to enter Detach, no reset of the device begins until
 * the instance is unbound, so no reset entry is entered once Detach has
 * been.
 *
 * C89, ASCII. Built with MSVC 6.0 and Open Watcom 2 by the host tests,
 * and compiled alone on the four toolchains of question 17, after the
 * kit's ntddk.h where a kit is used (scripts\test-contract.ps1; roadmap
 * questions 906 to 908).
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUCLEN_H
#define RDCUCLEN_H

#include "rdcuclle.h"
#include "rdcuclsv.h"

/* The core's state for one bound device or function, an incomplete type
   to the host: made by Attach, given to every other entry, and the
   core's own again once Detach has returned. */
typedef struct RdcuClInst   RDCUCL_INST;

/* ------------------------------------------------------------------ */
/* What a core matches (cls_match)                                    */
/* ------------------------------------------------------------------ */

/* One row: the fields named in Fields are compared, the rest ignored.
   Class, SubClass and Protocol are an interface's (USB 2.0 9.6.5);
   Vendor and Product the device descriptor's (9.6.1). Who compares is the
   host's: rdc-usb-dos's body against the descriptors, on Windows the INF
   (record 0002, section 3). */
#define RDCUCL_MATCH_CLASS      0x00000001UL
#define RDCUCL_MATCH_SUBCLASS   0x00000002UL
#define RDCUCL_MATCH_PROTOCOL   0x00000004UL
#define RDCUCL_MATCH_VENDOR     0x00000008UL
#define RDCUCL_MATCH_PRODUCT    0x00000010UL

typedef struct RdcuClMatch {
    ULONG           Fields;         /* RDCUCL_MATCH_* */
    UCHAR           Class;
    UCHAR           SubClass;
    UCHAR           Protocol;
    UCHAR           Reserved;
    USHORT          Vendor;
    USHORT          Product;
} RDCUCL_MATCH;

/* ------------------------------------------------------------------ */
/* What a core reads as settings                                      */
/* ------------------------------------------------------------------ */

/* One setting, its index its place in RDCUCL_CLASS.Settings
   (RdcuClConfigGet; roadmap question 139). Name is the whole name the
   host reads it by, RdcUsb and the device kind (README.md, "Names"),
   written by the installation file and documented in docs/using/
   (AGENTS.md). A stored value outside Min..Max reads as Default. */
typedef struct RdcuClSetting {
    const char     *Name;
    ULONG           Default;
    ULONG           Min;
    ULONG           Max;
} RDCUCL_SETTING;

/* ------------------------------------------------------------------ */
/* The work entry's result                                            */
/* ------------------------------------------------------------------ */

/* As rdc-usb-core's RDCU_WORK_* (its record 0007), so that a host serves
   both the same way (record 0002, section 4). *not_before is an
   RdcuClClockMs value. */
#define RDCUCL_WORK_IDLE        0UL     /* nothing owed: call again on a wake */
#define RDCUCL_WORK_PASS_DONE   1UL     /* call again at or after *not_before, or sooner on a wake */
#define RDCUCL_WORK_PARKED      2UL     /* a wait is parked: call again at or after *not_before, or on a wake or its event */

/* ------------------------------------------------------------------ */
/* The class table                                                    */
/* ------------------------------------------------------------------ */

typedef struct RdcuClClass {
    ULONG                   Version;        /* RDCUCL_CONTRACT_VERSION the core was built for */
    const char             *Name;           /* for the log */
    const RDCUCL_MATCH     *Match;
    ULONG                   MatchCount;
    const RDCUCL_SETTING   *Settings;       /* may be NULL with SettingCount 0 */
    ULONG                   SettingCount;

    /* cls_attach: claims the interface (the first of a function's, with
       the others in RDCUCL_DEV_INFO) and starts. RDCUCL_OK with *inst.
       On failure the pipes close, and the host drops the timer. Kept
       transfers follow the ownership rules in rdcuclle.h. The host and
       device are valid until Detach returns. Required. */
    RDCUCL_STATUS (*Attach)(RDCUCL_HOST *host, RDCUCL_DEV *dev,
                            ULONG interface_number, RDCUCL_INST **inst);

    /* cls_detach: the device is gone or the driver stops. Every transfer
       of the instance has completed and every pipe is closed when it
       returns. A binding that opted in may still deliver final handback
       for provisional keeps (rdcuclle.h). Its waits answer
       RDCUCL_WAIT_CANCELLED, and no Deferred is entered, from the moment
       the host began the detach (above). Required. */
    void (*Detach)(RDCUCL_INST *inst);

    /* cls_work: everything that waits. RDCUCL_WORK_*. Required. */
    ULONG (*Work)(RDCUCL_INST *inst, ULONG *not_before);

    /* cls_deferred: completion follow-up and periodic work that does not
       wait, run on RdcuClTimerAt. Context: deferred. Never once a detach
       has begun. May be NULL for a core that asks no timer. */
    void (*Deferred)(RDCUCL_INST *inst);

    /* cls_reset_begin, the restore, cls_reset_end: a device reset in three
       steps (record 0008, sections 3.8 and 6, item 8), as rdcuclle.h's
       draft 0.2 states them at RdcuClDevReset; src/adapt's
       RDCUCL_AC_RESET_OPS is how a host gives them to that adapter until
       the host binds a core by its class table (roadmap question 196):
       Begin with the device gated, every pipe of the instance draining;
       Restore after the reset, still
       gated, selecting the alternates and opening the pipes again (not
       RDCUCL_OK fails the reset); End with the result RdcuClDevReset
       returns. Each may be NULL; a Restore given without an End is
       refused at bind, End alone closing what a failed restore opened. */
    void (*ResetBegin)(RDCUCL_INST *inst);
    RDCUCL_STATUS (*ResetRestore)(RDCUCL_INST *inst);
    void (*ResetEnd)(RDCUCL_INST *inst, RDCUCL_STATUS result);

    /* cls_suspend, cls_resume: the system or the device sleeps and wakes
       (record 0033). A host without power management calls neither;
       Resume only after a Suspend of the instance; Suspend may come again
       before Resume, and Detach after a Suspend with no Resume. Each may
       be NULL.
       Suspend answers RDCUCL_SUSPEND_* bits, each proven at its return:
       QUIET, every transfer of the instance ended and none submitted
       until Resume, Detach or a later Suspend; KEEP, only with QUIET, the
       device may be kept across a re-initialization of the layer below,
       the instance reaching the device no more until its Resume, which
       checks it when told KEPT. Other bits 0; 0 when it cannot prove
       QUIET. A later Suspend ends the earlier answer's promise at its
       entry (it may reach the device again) and gives its own.
       Resume is told by hint what became of the device over the whole
       hold it ends, stacked sleeps included (RDCUCL_RESUME_*; any other
       value is taken as LOST) and answers RDCUCL_OK when the instance
       runs on, RDCUCL_E_GONE when it does not (a check failed or the
       device lost): it then takes no request until the host detaches it.
       A core that never answers KEEP may resume the same way whatever
       the hint and answer RDCUCL_OK, a device lost below showing by its
       transfers' ends and the host's detach (the MIDI and serial cores,
       record 0033, question 649). */
    ULONG (*Suspend)(RDCUCL_INST *inst);
    RDCUCL_STATUS (*Resume)(RDCUCL_INST *inst, ULONG hint);
} RDCUCL_CLASS;

/* Suspend's answer (record 0033, section 2.1). */
#define RDCUCL_SUSPEND_QUIET    0x00000001UL
#define RDCUCL_SUSPEND_KEEP     0x00000002UL

/* Resume's hint (record 0033, section 2.2), from what the host knows of
   the whole hold: SAME, nothing below says the device was re-initialized
   while kept (no word from below, nothing declared to be kept during the
   hold, or not re-initialized): release what was held;
   KEPT, kept across a re-initialization of the layer below: check it is
   the device the instance had, then release; LOST, not brought back as it
   was: end the instance as a failed device reset does. */
#define RDCUCL_RESUME_SAME      0UL
#define RDCUCL_RESUME_KEPT      1UL
#define RDCUCL_RESUME_LOST      2UL

#endif /* RDCUCLEN_H */
