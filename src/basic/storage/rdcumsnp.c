/*
 * rdcumsnp.c - the storage upper side on Windows NT 3.1 to 4.0: a virtual
 * SCSI port (\Device\ScsiPortN) through which NT's disk.sys and cdrom.sys
 * find and reach the USB mass storage slots (design record 0029,
 * section 11; roadmap task 5.2). Hosted on those systems by rdc-winwdm's
 * WDMHOST.SYS, in the storage front end's one image (rdcumsc.sys), whose
 * DriverEntry chooses it under NT (rdcumswd.c). x86 alone.
 *
 * Carried from WINUSB 1.4-pre's src/nt/src/ntscsi.c (SHA-256
 * c6b0ab4355135e5ef443f1e5fa49be530b368851db7a019911582b10e6d5fbea), its
 * NT 3.1 to 4.0 branch (no USB_WDM), function by function: the port device
 * and its name (NtScsiCreate), the class drivers' devices remembered and
 * marked for verification at a media change (NoteClassDevice,
 * ClassDevAlive, OsScsiMediaChange), the SRB's status as the IRP's
 * (SrbToStatus), the log of failed and short commands (LogFailure), the
 * SRB functions (SrbForSlot), its data's address (SrbData), the
 * completion (SrbDone), the device controls (NtScsiDeviceControl,
 * GetInquiryData, PassThrough). Changed, each in record 0029, section 11:
 *
 *   - the port's number is the first that no device has, as neither of
 *     rdc-winwdm's loaders gives IoGetConfigurationInformation
 *     (scripts/imports/winwdm-surface.exports), and the configuration's
 *     count of SCSI ports is not raised (question 657);
 *   - an EXECUTE_SCSI SRB goes through the one SRB part, rdcumsfs.c
 *     (question 589), into the slot layer's request, and back (question
 *     660);
 *   - the slots run on one thread of the side's own, the slot layer's one
 *     executor, each call of the unit core made on the executor of the
 *     instance it names (rdcumsnp.h; question 656), and the inquiry data
 *     read from a snapshot taken there, the slots frozen first with the
 *     slot layer held (question 661);
 *   - the pass-through's ranges are checked without a sum that wraps, and
 *     its values used as checked (question 662);
 *   - hosted disk discovery and lettering use the slot's media generation
 *     and refresh the class geometry after synthetic capacity (section 11.3);
 *   - a slot's CD or DVD drive is served by the CD class loaded late, or
 *     by a CD class alias, its device found by its SCSI address and given a
 *     letter for as long as the drive is in the slot; the CD class's devices
 *     are marked for verification as the disk class's are (section 11.3,
 *     task 5.11);
 *   - not carried: the page lists (the unit core takes an address,
 *     record 0016, section 19), the Windows 2000 and XP branches, the
 *     control device's eject (NtCtlEject) (question 663).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * The text carried keeps WINUSB 1.4-pre's ntscsi.c's own, which has no
 * notice of its own (docs/legal-provenance.md).
 */

/* NT's own kit header, not wdm.h: this file runs on NT 3.1 to 4.0 alone,
   and the volume parameter block a media change looks at (DEVICE_OBJECT's
   Vpb, VPB_MOUNTED, DO_VERIFY_VOLUME) is in ntddk.h, which wdm.h hides
   (record 0029, section 11.7). What it imports is held to both Windows 98 lists all
   the same, since the image is one (scripts/imports/rdcumsc.imports). */
#include <ntddk.h>
#include <srb.h>
#include <ntddscsi.h>
#include <ntdddisk.h>
#include "rdcumssc.h"
#include "rdcumsfs.h"
#include "rdcumsnp.h"
#include "rdcumsnl.h"
#include "rdcumswd.h"
#include "rdcuclsv.h"
#include "rdcuclut.h"
#if defined(RDCUMS_WD_UAS)
#include "rdcuasbp.h"
#endif

#if defined(_WIN64)
#error the NT side is built for x86 alone (rdcumswd.h)
#endif

/* The Windows 2000 kit used for this image does not declare this export. */
NTSYSAPI NTSTATUS NTAPI ZwLoadDriver(IN PUNICODE_STRING DriverServiceName);

#define NT_TAG          0x706E6D52UL    /* 'Rmnp' */
#define NT_PORTS_MAX    64              /* port numbers tried for a free name */
#define NT_DISKS_MAX    64              /* native partition-zero names to probe */
#define NT_LETTERS      24              /* C through Z */
#define NT_SENSE        18              /* SCSI_REQ's sense buffer */

/* ------------------------------------------------------------------ */
/* The instances, and the calls carried to their executors             */
/* ------------------------------------------------------------------ */

#define NT_CALL_INFO        1
#define NT_CALL_EXECUTE     2
#define NT_CALL_FLUSH       3
#define NT_CALL_PREPARE     4
#define NT_CALL_REMOVE      5
#define NT_CALL_POLL        6
#define NT_CALL_ATTENTION   7
#define NT_CALL_SENSE       8
#define NT_CALL_WORK        9

/* A call of the unit core, made on its instance's executor. */
typedef struct NtCall {
    ULONG               Kind;
    RDCUMS_UNIT        *Unit;
    RDCUMS_INST        *Inst;
    RDCUMS_REQ         *Req;
    RDCUMS_UNIT_INFO   *Info;
    const UCHAR        *Sense;
    ULONG               Ms;
    ULONG               Flags;
    RDCUCL_STATUS       Result;
    KEVENT              Done;           /* notification: the call was made */
} NT_CALL;

/* An instance bound by the side's class table: its host, its units while
   they stand, the call carried to it. */
typedef struct NtRec {
    RDCUCL_HOST        *Host;
    RDCUCL_INST        *Inst;           /* once the unit core's Attach has returned RDCUCL_OK */
    UCHAR               Number;         /* the device's number in the slot layer's lines and its
                                           slot information (RdcuMsSlDevice) */
    ULONG               UasBytes;       /* negotiated by this UAS target, under NtRecLock */
    UCHAR               UnitCount;
    UCHAR               Pad[2];
    RDCUMS_UNIT        *Units[RDCUMS_WD_UNITS];
    NT_CALL            *Call;           /* under NtRecLock */
    BOOLEAN             Held;           /* the slot layer held for this instance on its executor now:
                                           in its attach or detach, a call made for it, or a notice
                                           that took the gate; read and written by its executor alone */
    KEVENT              CallReady;      /* synchronization: a call was given */
    struct NtRec       *Next;
} NT_REC;

static KSPIN_LOCK NtRecLock;            /* the list of instances and each one's call */
static NT_REC *NtRecs;
static UCHAR NtNextNumber;

/* The slot layer is entered by one at a time (record 0016, section 5,
   question 307): the side's thread for its turns, an instance's executor
   for its attach and its detach. NtGate is held by it (a synchronization
   event, signalled when free); NtRunner is the instance the slot layer
   runs for (NtSelf for the side's own turn), set and read only by whoever
   holds the gate or makes a call for it. */
static KEVENT NtGate;
static NT_REC NtSelf;
static NT_REC *volatile NtRunner;

/* The slot layer's queue (its hooks), the side's wake, the class table. */
static KSPIN_LOCK NtQueueLock;
static KEVENT NtWake;
static RDCUCL_CLASS NtClass;
static RDCUCL_CLASS NtRtsxClass;
#if defined(RDCUMS_WD_UAS)
static RDCUCL_CLASS NtUasClass;
#endif
static BOOLEAN NtBegun;

static NT_REC *NtRecOfUnit(RDCUMS_UNIT *Unit)
{
    NT_REC *r;
    KIRQL irql;
    ULONG i;

    KeAcquireSpinLock(&NtRecLock, &irql);
    for (r = NtRecs; r != NULL; r = r->Next) {
        for (i = 0; i < r->UnitCount && r->Units[i] != Unit; i++) {
        }
        if (i < r->UnitCount) {
            break;
        }
    }
    KeReleaseSpinLock(&NtRecLock, irql);
    return r;
}

static NT_REC *NtRecOfHost(RDCUCL_HOST *Host)
{
    NT_REC *r;
    KIRQL irql;

    KeAcquireSpinLock(&NtRecLock, &irql);
    for (r = NtRecs; r != NULL && r->Host != Host; r = r->Next) {
    }
    KeReleaseSpinLock(&NtRecLock, irql);
    return r;
}

static NT_REC *NtRecOfInst(RDCUCL_INST *Inst)
{
    NT_REC *r;
    KIRQL irql;

    KeAcquireSpinLock(&NtRecLock, &irql);
    for (r = NtRecs; r != NULL && (r->Inst == NULL || r->Inst != Inst); r = r->Next) {
    }
    KeReleaseSpinLock(&NtRecLock, irql);
    return r;
}

/* The call made, on the executor it was carried to or by its caller. */
static void NtDo(NT_CALL *c)
{
    switch (c->Kind) {
    case NT_CALL_INFO:
        RdcuMsUnitInfo(c->Unit, c->Info);
        break;
    case NT_CALL_EXECUTE:
        RdcuMsExecute(c->Inst, c->Req);
        break;
    case NT_CALL_FLUSH:
        c->Result = RdcuMsFlush(c->Unit);
        break;
    case NT_CALL_PREPARE:
        c->Result = RdcuMsPrepare(c->Unit);
        break;
    case NT_CALL_REMOVE:
        c->Result = RdcuMsRemove(c->Unit);
        break;
    case NT_CALL_POLL:
        RdcuMsSetPoll(c->Unit, c->Ms, c->Flags);
        break;
    case NT_CALL_ATTENTION:
        RdcuMsSetAttention(c->Unit);
        break;
    case NT_CALL_SENSE:
        RdcuMsKeepSense(c->Unit, c->Sense);
        break;
    default:
        RdcuMsUnitWork(c->Unit);
        break;
    }
}

/* The call given to r, if any, made: on r's executor, outside every entry
   of the unit core (rdcumsun.h's "work"). */
static void NtServe(NT_REC *r)
{
    NT_CALL *c;
    KIRQL irql;

    KeAcquireSpinLock(&NtRecLock, &irql);
    c = r->Call;
    r->Call = NULL;
    KeReleaseSpinLock(&NtRecLock, irql);
    if (c != NULL) {
        r->Held = TRUE;
        NtDo(c);
        r->Held = FALSE;
        (void)KeSetEvent(&c->Done, IO_NO_INCREMENT, FALSE);
    }
}

/* The call made on the executor of the instance whose unit it names:
   directly when the slot layer runs for that instance now, else given to
   its executor, which its Work, or its wait for the gate, makes it on,
   and waited for. FALSE: the unit is no instance's (gone), nothing made. */
static BOOLEAN NtCarry(NT_CALL *c)
{
    NT_REC *r = NtRecOfUnit(c->Unit);
    NT_REC *was;
    KIRQL irql;

    if (r == NULL) {
        return FALSE;
    }
    if (r == NtRunner) {
        NtDo(c);
        return TRUE;
    }
    was = NtRunner;
    KeInitializeEvent(&c->Done, NotificationEvent, FALSE);
    NtRunner = r;
    KeAcquireSpinLock(&NtRecLock, &irql);
    r->Call = c;
    KeReleaseSpinLock(&NtRecLock, irql);
    (void)KeSetEvent(&r->CallReady, IO_NO_INCREMENT, FALSE);
    RdcuClWakeWork(r->Host);
    (void)KeWaitForSingleObject(&c->Done, Executive, KernelMode, FALSE, NULL);
    NtRunner = was;
    return TRUE;
}

/* The gate taken: by the side's thread and an attach with a plain wait;
   by a detach (Serve, its instance) making each call given to it while it
   waits, since the holder may be waiting for exactly that. */
static void NtGateTake(NT_REC *Serve)
{
    PVOID objs[2];
    NTSTATUS s;

    if (Serve == NULL) {
        (void)KeWaitForSingleObject(&NtGate, Executive, KernelMode, FALSE, NULL);
        return;
    }
    objs[0] = &NtGate;
    objs[1] = &Serve->CallReady;
    for (;;) {
        s = KeWaitForMultipleObjects(2, objs, WaitAny, Executive, KernelMode, FALSE, NULL, NULL);
        if (s == STATUS_WAIT_0) {
            return;
        }
        NtServe(Serve);
    }
}

static void NtGateGive(void)
{
    NtRunner = NULL;
    (void)KeSetEvent(&NtGate, IO_NO_INCREMENT, FALSE);
}

/* ------------------------------------------------------------------ */
/* The slot layer's calls of the unit core (rdcumsnp.h)                */
/* ------------------------------------------------------------------ */

void RdcuMsNtUnitInfo(RDCUMS_UNIT *Unit, RDCUMS_UNIT_INFO *Out)
{
    NT_CALL c;

    c.Kind = NT_CALL_INFO;
    c.Unit = Unit;
    c.Info = Out;
    if (!NtCarry(&c)) {
        RdcuClUtSet(Out, 0, sizeof(*Out));
        Out->Gone = 1;
    }
}

void RdcuMsNtExecute(RDCUMS_INST *Inst, RDCUMS_REQ *Req)
{
    NT_CALL c;

    c.Kind = NT_CALL_EXECUTE;
    c.Unit = Req->Unit;
    c.Inst = Inst;
    c.Req = Req;
    if (!NtCarry(&c)) {
        Req->Status = RDCUMS_S_NO_DEVICE;
        Req->ScsiStatus = 0;
        Req->SenseLength = 0;
        Req->Transferred = 0;
    }
}

static RDCUCL_STATUS NtCarryStatus(ULONG Kind, RDCUMS_UNIT *Unit)
{
    NT_CALL c;

    c.Kind = Kind;
    c.Unit = Unit;
    c.Result = RDCUCL_E_GONE;
    if (!NtCarry(&c)) {
        return RDCUCL_E_GONE;
    }
    return c.Result;
}

RDCUCL_STATUS RdcuMsNtFlush(RDCUMS_UNIT *Unit)
{
    return NtCarryStatus(NT_CALL_FLUSH, Unit);
}

RDCUCL_STATUS RdcuMsNtPrepare(RDCUMS_UNIT *Unit)
{
    return NtCarryStatus(NT_CALL_PREPARE, Unit);
}

static BOOLEAN NtCanRemove(RDCUMS_UNIT *Unit);

RDCUCL_STATUS RdcuMsNtRemove(RDCUMS_UNIT *Unit)
{
    if (!NtCanRemove(Unit)) {
        return RDCUCL_E_GONE;
    }
    return NtCarryStatus(NT_CALL_REMOVE, Unit);
}

void RdcuMsNtSetPoll(RDCUMS_UNIT *Unit, ULONG Ms, ULONG Flags)
{
    NT_CALL c;

    c.Kind = NT_CALL_POLL;
    c.Unit = Unit;
    c.Ms = Ms;
    c.Flags = Flags;
    (void)NtCarry(&c);
}

void RdcuMsNtSetAttention(RDCUMS_UNIT *Unit)
{
    NT_CALL c;

    c.Kind = NT_CALL_ATTENTION;
    c.Unit = Unit;
    (void)NtCarry(&c);
}

void RdcuMsNtKeepSense(RDCUMS_UNIT *Unit, const UCHAR *Sense)
{
    NT_CALL c;

    c.Kind = NT_CALL_SENSE;
    c.Unit = Unit;
    c.Sense = Sense;
    (void)NtCarry(&c);
}

void RdcuMsNtUnitWork(RDCUMS_UNIT *Unit)
{
    NT_CALL c;

    c.Kind = NT_CALL_WORK;
    c.Unit = Unit;
    (void)NtCarry(&c);
}

/* ------------------------------------------------------------------ */
/* The slot layer's hooks (rdcumssc.h)                                 */
/* ------------------------------------------------------------------ */

void *RdcuMsSlLock(void)
{
    KIRQL irql;

    KeAcquireSpinLock(&NtQueueLock, &irql);
    return (void *)(ULONG_PTR)irql;
}

void RdcuMsSlUnlock(void *Token)
{
    KeReleaseSpinLock(&NtQueueLock, (KIRQL)(ULONG_PTR)Token);
}

void RdcuMsSlWake(void)
{
    (void)KeSetEvent(&NtWake, IO_NO_INCREMENT, FALSE);
}

UCHAR RdcuMsSlDevice(RDCUCL_HOST *Host)
{
    NT_REC *r = NtRecOfHost(Host);

    return (UCHAR)((r != NULL) ? r->Number : 0xFF);
}

/* ------------------------------------------------------------------ */
/* The class tables: the front end's, with the slot layer around them   */
/* ------------------------------------------------------------------ */

/* Each entry below is written once for the table it wraps, Base: the unit
   core's RdcuMsClass, or the Realtek card readers' RdcuRtsxClass, whose
   target unit is a unit of the same unit core, its notices made from its
   Attach, Work and Detach as the unit core's are (rdcumswd.h; design
   record 0022, section 15, question 1230). NtClass and NtRtsxClass hold
   the entries for each. */

/* The core attached with the slot layer held for the new instance, so
   that the slots its units arrive in are filled and counted (the slot
   layer's attach ends, RdcuMsSlAttachBegin and RdcuMsSlAttachEnd) with no
   turn of the side's beside them. Context: the instance's executor. */
static RDCUCL_STATUS NtAttachOf(const RDCUCL_CLASS *Base, RDCUCL_HOST *host, RDCUCL_DEV *dev,
                                ULONG interface_number, RDCUCL_INST **inst)
{
    NT_REC *r;
    NT_REC **at;
    RDCUCL_STATUS s;
    KIRQL irql;

    r = (NT_REC *)ExAllocatePoolWithTag(NonPagedPool, sizeof(NT_REC), NT_TAG);
    if (r == NULL) {
        return RDCUCL_E_NOMEM;
    }
    RdcuClUtSet(r, 0, sizeof(*r));
    r->Host = host;
    KeInitializeEvent(&r->CallReady, SynchronizationEvent, FALSE);
    KeAcquireSpinLock(&NtRecLock, &irql);
    r->Number = NtNextNumber;
    NtNextNumber = (UCHAR)((NtNextNumber >= 0xFE) ? 0 : NtNextNumber + 1);
    r->Next = NtRecs;
    NtRecs = r;
    KeReleaseSpinLock(&NtRecLock, irql);

    NtGateTake(NULL);
    NtRunner = r;
    r->Held = TRUE;
    RdcuMsSlAttachBegin();
    s = Base->Attach(host, dev, interface_number, inst);
    RdcuMsSlAttachEnd();
    r->Held = FALSE;
    NtGateGive();

    KeAcquireSpinLock(&NtRecLock, &irql);
    if (s == RDCUCL_OK) {
        r->Inst = *inst;
    } else {
        for (at = &NtRecs; *at != NULL && *at != r; at = &(*at)->Next) {
        }
        if (*at != NULL) {
            *at = r->Next;
        }
    }
    KeReleaseSpinLock(&NtRecLock, irql);
    if (s != RDCUCL_OK) {
        ExFreePool(r);
    }
    return s;
}

/* The core detached with the slot layer held for the instance, its slots
   let go and told (RdcuMsSlDetachEnd); while it waits for the gate, the
   calls the holder gives it are made. Context: the instance's executor. */
static void NtDetachOf(const RDCUCL_CLASS *Base, RDCUCL_INST *inst)
{
    NT_REC *r = NtRecOfInst(inst);
    NT_REC **at;
    KIRQL irql;

    if (r == NULL) {
        Base->Detach(inst);
        return;
    }
    NtGateTake(r);
    NtRunner = r;
    r->Held = TRUE;
    Base->Detach(inst);
    RdcuMsSlDetachEnd();
    r->Held = FALSE;
    NtGateGive();
    KeAcquireSpinLock(&NtRecLock, &irql);
    for (at = &NtRecs; *at != NULL && *at != r; at = &(*at)->Next) {
    }
    if (*at != NULL) {
        *at = r->Next;
    }
    KeReleaseSpinLock(&NtRecLock, irql);
    ExFreePool(r);
}

/* The instance's work entry. A call given to it is made first and alone,
   its giver waiting with the gate held, and the core's own Work is asked
   for again at once (not_before now). Otherwise the core's Work runs with
   the slot layer held for the instance (the gate taken, the calls given
   while it waits made first), so that a notice the core makes from its
   Work passes on with no wait, and no call is made for the slot layer
   while the core is inside its entry (rdcumsun.h). Context: the
   instance's executor. */
static ULONG NtWorkOf(const RDCUCL_CLASS *Base, RDCUCL_INST *inst, ULONG *not_before)
{
    NT_REC *r = NtRecOfInst(inst);
    BOOLEAN given;
    ULONG next;
    KIRQL irql;

    if (r == NULL) {
        return Base->Work(inst, not_before);
    }
    KeAcquireSpinLock(&NtRecLock, &irql);
    given = (BOOLEAN)(r->Call != NULL);
    KeReleaseSpinLock(&NtRecLock, irql);
    if (given) {
        NtServe(r);
        *not_before = RdcuClClockMs();
        return RDCUCL_WORK_PASS_DONE;
    }
    NtGateTake(r);
    NtRunner = r;
    r->Held = TRUE;
    next = Base->Work(inst, not_before);
    r->Held = FALSE;
    NtGateGive();
    return next;
}

static RDCUCL_STATUS NtAttach(RDCUCL_HOST *host, RDCUCL_DEV *dev, ULONG interface_number, RDCUCL_INST **inst)
{
    return NtAttachOf(&RdcuMsClass, host, dev, interface_number, inst);
}

static void NtDetach(RDCUCL_INST *inst)
{
    NtDetachOf(&RdcuMsClass, inst);
}

static ULONG NtWork(RDCUCL_INST *inst, ULONG *not_before)
{
    return NtWorkOf(&RdcuMsClass, inst, not_before);
}

static RDCUCL_STATUS NtAttachRtsx(RDCUCL_HOST *host, RDCUCL_DEV *dev, ULONG interface_number, RDCUCL_INST **inst)
{
    return NtAttachOf(&RdcuRtsxClass, host, dev, interface_number, inst);
}

static void NtDetachRtsx(RDCUCL_INST *inst)
{
    NtDetachOf(&RdcuRtsxClass, inst);
}

static ULONG NtWorkRtsx(RDCUCL_INST *inst, ULONG *not_before)
{
    return NtWorkOf(&RdcuRtsxClass, inst, not_before);
}

#if defined(RDCUMS_WD_UAS)
static RDCUCL_STATUS NtAttachUas(RDCUCL_HOST *host, RDCUCL_DEV *dev, ULONG ifn, RDCUCL_INST **inst)
{
    return NtAttachOf(&RdcuMsUwClass, host, dev, ifn, inst);
}

static void NtDetachUas(RDCUCL_INST *inst)
{
    NtDetachOf(&RdcuMsUwClass, inst);
}

static ULONG NtWorkUas(RDCUCL_INST *inst, ULONG *notBefore)
{
    return NtWorkOf(&RdcuMsUwClass, inst, notBefore);
}
#endif

/* The side's table for Base (rdcumswd.h, RDCUMS_WD_SIDE.Class): the
   wrapped unit core's or the wrapped card readers'; Base itself for a
   table this side does not wrap. */
static const RDCUCL_CLASS *NtClassOf(const RDCUCL_CLASS *Base)
{
    if (Base == &RdcuMsClass) {
        return &NtClass;
    }
    if (Base == &RdcuRtsxClass) {
        return &NtRtsxClass;
    }
#if defined(RDCUMS_WD_UAS)
    if (Base == &RdcuMsUwClass) {
        return &NtUasClass;
    }
#endif
    return Base;
}

/* ------------------------------------------------------------------ */
/* The notices, passed to the slot layer                              */
/* ------------------------------------------------------------------ */

/* The slot layer held for r while a notice is passed on: already so
   inside the instance's attach, its detach and a call made for it (r's
   Held, set on r's executor, where every notice of r is made); otherwise,
   a notice from the unit core's own Work (rdcumsun.h allows one there),
   taken, the calls given to r made while it waits. NtRunner is not asked:
   a holder carrying a call to r sets it to r while it waits, and r's
   executor may then be inside the core's Work, outside the hold. TRUE
   when taken here. */
static BOOLEAN NtNoticeHold(NT_REC *r)
{
    if (r->Held) {
        return FALSE;
    }
    RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: a notice of device %u outside its attach, detach and media work\n",
                (unsigned)r->Number);
    NtGateTake(r);
    NtRunner = r;
    r->Held = TRUE;
    return TRUE;
}

enum NtScanState {
    NtScanOff, NtScanReady, NtScanQueued, NtScanRunning, NtScanRunningAgain
};
static enum NtScanState NtScan;        /* under the slot gate after Begin */
enum { NtScanDisk = 1, NtScanLoad = 2, NtScanCd = 4 };
static ULONG NtScanWork;              /* pending reasons, under the slot gate */
/* Allow the boot Software hive to appear between class load attempts. */
#define NT_HIVE_RETRY_MS 2000UL
#define NT_HIVE_WAIT_MS 120000UL
#define NT_HIVE_SLOW_RETRY_MS 30000UL
/* Hive wait state is under the slot gate after Begin. */
static BOOLEAN NtHiveWait;
static BOOLEAN NtHiveWaitSlow;
static ULONG NtHiveWaitStart;
static ULONG NtHiveWaitNext;
static UCHAR NtSkipLogged[NT_DISKS_MAX];
#define NT_CLASS_ALIAS_LEAF L"RdcUsbDiskClassAlias"
#define NT_CD_ALIAS_LEAF    L"RdcUsbCdClassAlias"
/* Where the alias service key is made depends on the class (record 0098).
 * Scsidisk (NT 3.1 to 3.51): the volatile HARDWARE hive, because a volatile
 * subkey under Services makes the NT 3.50 and 3.51 loader trap at the next
 * boot. Disk (NT 4.0): Services, where NT 4.0 loaded the alias before;
 * with the key under HARDWARE its alias load answered C0000034h. Its loader
 * starts with a volatile Services subkey. */
#define NT_CLASS_ALIAS_KEY_HARDWARE L"\\Registry\\Machine\\Hardware\\" NT_CLASS_ALIAS_LEAF
#define NT_CLASS_ALIAS_KEY_SERVICES \
    L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\" NT_CLASS_ALIAS_LEAF
/* The CD class's alias keys stand where the disk class's of the same
   version stand: Scsicdrm's under HARDWARE, Cdrom's under Services. */
#define NT_CD_ALIAS_KEY_HARDWARE L"\\Registry\\Machine\\Hardware\\" NT_CD_ALIAS_LEAF
#define NT_CD_ALIAS_KEY_SERVICES \
    L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\" NT_CD_ALIAS_LEAF
/* A class's aliases for this boot: the number the next takes, how many
   are retained and, for an alias written without ObjectName, the name of
   each retained alias's driver object. The disk class retains one; the CD
   class one for each load that served a slot, at most one for each slot. */
#define NT_ALIASES_MAX SCSI_MAX_SLOTS
typedef struct NtAliasState {
    ULONG Number;
    ULONG Loaded;
    WCHAR Owner[NT_ALIASES_MAX][48];
} NT_ALIAS_STATE;
static NT_ALIAS_STATE NtDiskAlias, NtCdAlias;
static UCHAR NtAliasVacant[NT_DISKS_MAX];
#define NT_CDROMS_MAX 64
static UCHAR NtCdLate[NT_CDROMS_MAX];     /* the CdRom numbers a load of ours made: only the scan thread writes */
static BOOLEAN NtCdfsWanted;              /* the CD file system still to be loaded: only the scan thread writes */
static UCHAR NtCdServed[SCSI_MAX_SLOTS];  /* 1 + the CdRom number last logged serving each slot */
static UCHAR NtDiskTarget[NT_DISKS_MAX];  /* 1 + the target last logged for each late disk */
static ULONG NtScanErrors;            /* only the active attempt writes this */
enum {
    NtScanNoDisk = 1, NtScanNoIrp = 2, NtScanNoThread = 4,
    NtScanVersionRead = 8, NtScanVersionMalformed = 16, NtScanVersionUnsupported = 32,
    NtScanAliasNoDisk = 64, NtScanCdAliasFull = 128
};

/* rdc-winwdm record 0056. Kept local so the storage image needs no
 * WDMHOST header or import, and still loads under its other hosts. */
#define WK_IOCTL_HOST_STORAGE_UNIT_V1 0x00222438UL
typedef NTSTATUS (NTAPI *WK_HOST_STORAGE_UPDATE_V1)(PDEVICE_OBJECT Function,
    PDEVICE_OBJECT Port, UCHAR Path, UCHAR Target, UCHAR Lun, BOOLEAN Publish);
static WK_HOST_STORAGE_UPDATE_V1 NtStorageUpdate;
static PDEVICE_OBJECT NtPort;

static WK_HOST_STORAGE_UPDATE_V1 NtFindStorageService(void)
{
    UNICODE_STRING name;
    PFILE_OBJECT file;
    PDEVICE_OBJECT device;
    WK_HOST_STORAGE_UPDATE_V1 update = NULL;
    IO_STATUS_BLOCK serviceStatus;
    KEVENT serviceReady;
    PIRP irp;
    NTSTATUS st;

    RtlInitUnicodeString(&name, L"\\Device\\WdmHost");
    st = IoGetDeviceObjectPointer(&name, FILE_READ_ATTRIBUTES, &file, &device);
    if (!NT_SUCCESS(st)) return NULL;
    KeInitializeEvent(&serviceReady, NotificationEvent, FALSE);
    serviceStatus.Information = 0;
    irp = IoBuildDeviceIoControlRequest(WK_IOCTL_HOST_STORAGE_UNIT_V1, device,
        &NtPort, sizeof(NtPort), &update, sizeof(update), TRUE, &serviceReady, &serviceStatus);
    st = STATUS_INSUFFICIENT_RESOURCES;
    if (irp) {
        IoGetNextIrpStackLocation(irp)->FileObject = file;
        st = IoCallDriver(device, irp);
        if (st == STATUS_PENDING) {
            (void)KeWaitForSingleObject(&serviceReady, Executive, KernelMode, FALSE, NULL);
            st = serviceStatus.Status;
        }
    }
    ObDereferenceObject(file);
    if (st != STATUS_SUCCESS || serviceStatus.Information != sizeof(update)) return NULL;
    return update;
}

static void NtPublishSlot(PVOID Fe, RDCUMS_UNIT *Unit, BOOLEAN Publish)
{
    int slot;
    if (!NtStorageUpdate) return;
    slot = RdcuMsNsSlot(Unit);
    if (slot >= 0)
        (void)NtStorageUpdate((PDEVICE_OBJECT)RdcuMsWdFdo(Fe), NtPort, 0, (UCHAR)slot, 0, Publish);
}

static void NtMakeChild(PVOID Fe, RDCUMS_UNIT *Unit, ULONG Slot);
static void NtDropChild(PVOID Fe, RDCUMS_UNIT *Unit);
static void NtQueueRescan(ULONG Work);
static void NtStartRescan(ULONG Work);

static void NtArrived(PVOID Fe, RDCUMS_UNIT *Unit)
{
    RDCUMS_UNIT_INFO ui;
    NT_REC *r;
    BOOLEAN took;
    KIRQL irql;

    RdcuMsUnitInfo(Unit, &ui);
    r = NtRecOfHost(ui.Host);
    if (r == NULL) {
        return;
    }
    took = NtNoticeHold(r);
    KeAcquireSpinLock(&NtRecLock, &irql);
    if (r->UnitCount < RDCUMS_WD_UNITS) {
        r->Units[r->UnitCount++] = Unit;
        if (ui.Protocol == RDCUMS_PROTOCOL_UAS) {
            r->UasBytes = ui.MaxXfer;
        }
    }
    KeReleaseSpinLock(&NtRecLock, irql);
    RdcuMsNsArrived(ui.Host, Unit);
    NtPublishSlot(Fe, Unit, TRUE);
    if (ui.Type == 0) {
        int slot = RdcuMsNsSlot(Unit);

        if (slot >= 0) {
            NtMakeChild(Fe, Unit, (ULONG)slot);
        }
        NtQueueRescan(NtScanDisk | NtScanLoad);
    } else if (ui.Type == 5) {
        /* a CD or DVD drive: the CD class's devices looked for, the class
           loaded for it (record 0029, section 11.3) */
        NtQueueRescan(NtScanCd);
    }
    if (took) {
        r->Held = FALSE;
        NtGateGive();
    }
}

static void NtLeft(PVOID Fe, RDCUMS_UNIT *Unit)
{
    NT_REC *r = NtRecOfUnit(Unit);
    BOOLEAN took;
    KIRQL irql;
    ULONG i;

    if (r == NULL) {
        return;
    }
    took = NtNoticeHold(r);
    NtDropChild(Fe, Unit);
    NtPublishSlot(Fe, Unit, FALSE);
    RdcuMsNsLeft(r->Host, Unit);
    NtQueueRescan(0);
    KeAcquireSpinLock(&NtRecLock, &irql);
    for (i = 0; i < r->UnitCount && r->Units[i] != Unit; i++) {
    }
    for (; i + 1 < r->UnitCount; i++) {
        r->Units[i] = r->Units[i + 1];
    }
    if (i < r->UnitCount) {
        r->Units[--r->UnitCount] = NULL;
    }
    KeReleaseSpinLock(&NtRecLock, irql);
    if (took) {
        r->Held = FALSE;
        NtGateGive();
    }
}

static void NtChanged(PVOID Fe, RDCUMS_UNIT *Unit)
{
    NT_REC *r = NtRecOfUnit(Unit);
    BOOLEAN took;
    RDCUMS_UNIT_INFO ui;

    (void)Fe;
    if (r == NULL) {
        return;
    }
    took = NtNoticeHold(r);
    RdcuMsNsChanged(r->Host, Unit);
    RdcuMsUnitInfo(Unit, &ui);
    if (ui.Type == 0) {
        NtQueueRescan(NtScanDisk);
    }
    if (took) {
        r->Held = FALSE;
        NtGateGive();
    }
}

/* ------------------------------------------------------------------ */
/* The side's executor                                                */
/* ------------------------------------------------------------------ */

void RdcuMsNtTurn(void)
{
    BOOLEAN queued;
    ULONG work = 0;
    ULONG now;

    NtGateTake(NULL);
    NtRunner = &NtSelf;
    RdcuMsSlService();
    /* A pass that runs decides whether the wait goes on (NtRescan). */
    if (NtHiveWait && NtScan == NtScanReady) {
        now = RdcuClClockMs();
        if ((LONG)(now - NtHiveWaitNext) >= 0) {
            if (!NtHiveWaitSlow && now - NtHiveWaitStart >= NT_HIVE_WAIT_MS) {
                NtHiveWaitSlow = TRUE;
                RdcuClUtLog(RDCUCL_UT_INFO,
                            "rdcumsnp: Software hive still not loaded after 120 s; "
                            "storage class load retried every 30 s while a disk or CD drive is present\n");
            }
            NtHiveWaitNext = now + (NtHiveWaitSlow ? NT_HIVE_SLOW_RETRY_MS : NT_HIVE_RETRY_MS);
            NtQueueRescan(NtScanDisk | NtScanLoad | NtScanCd);
        }
    }
    queued = (BOOLEAN)(NtScan == NtScanQueued);
    if (queued) {
        NtScan = NtScanRunning;
        work = NtScanWork;
        NtScanWork = 0;
    }
    NtGateGive();
    if (queued) {
        NtStartRescan(work);
    }
}

static VOID NtThread(PVOID Ctx)
{
    LARGE_INTEGER t;

    (void)Ctx;
    for (;;) {
        t.QuadPart = -(LONGLONG)(RDCUMS_NT_TURN_MS * 10000UL);
        (void)KeWaitForSingleObject(&NtWake, Executive, KernelMode, FALSE, &t);
        RdcuMsNtTurn();
    }
}

/* ------------------------------------------------------------------ */
/* The port device                                                    */
/* ------------------------------------------------------------------ */

static WCHAR NtLink[64];
static UNICODE_STRING NtLinkName;
static BOOLEAN NtLinked;
static ULONG NtPortNumber;
static BOOLEAN Claimed[SCSI_MAX_SLOTS];      /* under ClaimLock */
static KSPIN_LOCK ClaimLock;
static IO_SCSI_CAPABILITIES Caps;

#if defined(RDCUMS_WD_UAS)
/* Old class drivers can keep the pointer returned by the port. Keep one
   immutable answer per grid size even when the last drive of that size
   leaves. The query carries no target, so it describes the whole port. */
#define NT_UAS_CAPS_COUNT (1 + (UAS_BR_POLICY_MAX_BYTES - UAS_BR_POLICY_MIN_BYTES) / UAS_BR_POLICY_STEP_BYTES)
static IO_SCSI_CAPABILITIES UasCaps[NT_UAS_CAPS_COUNT];

static IO_SCSI_CAPABILITIES *NtCapabilities(void)
{
    IO_SCSI_CAPABILITIES *caps = &Caps;
    NT_REC *r;
    ULONG bytes = 0;
    KIRQL irql;

    KeAcquireSpinLock(&NtRecLock, &irql);
    for (r = NtRecs; r != NULL; r = r->Next) {
        if (r->UnitCount != 0 && r->UasBytes > bytes) {
            bytes = r->UasBytes;
        }
    }
    if (bytes >= UAS_BR_POLICY_MIN_BYTES && bytes <= UAS_BR_POLICY_MAX_BYTES) {
        caps = &UasCaps[(bytes - UAS_BR_POLICY_MIN_BYTES) / UAS_BR_POLICY_STEP_BYTES];
        if (caps->Length == 0) {
            *caps = Caps;
            caps->MaximumTransferLength = bytes;
            caps->MaximumPhysicalPages = bytes / PAGE_SIZE + 1;
        }
    }
    KeReleaseSpinLock(&NtRecLock, irql);
    return caps;
}
#else
#define NtCapabilities() (&Caps)
#endif

static void MakeName(WCHAR *Buf, const WCHAR *Base, ULONG N)
{
    WCHAR digits[12];
    int n = 0;
    int i = 0;

    while (*Base) {
        Buf[i++] = *Base++;
    }
    do {
        digits[n++] = (WCHAR)(L'0' + N % 10);
        N /= 10;
    } while (N != 0);
    while (n > 0) {
        Buf[i++] = digits[--n];
    }
    Buf[i] = 0;
}

/* The log formatter takes narrow strings. Use a question mark for
   characters outside ASCII in service paths and driver names. */
static const char *NtNarrowName(PUNICODE_STRING Name, char *Text, unsigned Size)
{
    unsigned i, n = Name->Buffer != NULL ? Name->Length / sizeof(WCHAR) : 0;

    for (i = 0; i < n && i < Size - 1; i++) {
        Text[i] = (char)(Name->Buffer[i] < 128 ? Name->Buffer[i] : '?');
    }
    Text[i] = 0;
    return i < n ? "..." : "";
}

/* WDMHOST passes its own service key followed by \Drivers\<service>.
   The host service's Start says whether Disk already ran. */
static BOOLEAN NtLateHost(PUNICODE_STRING Path)
{
    static const WCHAR suffix[] = L"\\WDMHOST\\Drivers";
    UNICODE_STRING host, tail, match, name;
    OBJECT_ATTRIBUTES attrs;
    HANDLE key;
    ULONG end, got;
    ULONG buf[(sizeof(KEY_VALUE_PARTIAL_INFORMATION) + sizeof(ULONG)) / sizeof(ULONG) + 1];
    PKEY_VALUE_PARTIAL_INFORMATION value = (PKEY_VALUE_PARTIAL_INFORMATION)buf;
    ULONG start;
    NTSTATUS st;
    char path[128];
    const char *suffixText;

#if defined(RDCUMS_READ_ONLY_PROBE)
    return FALSE;
#endif
    if (Path == NULL || Path->Buffer == NULL || Path->Length % sizeof(WCHAR) != 0) {
        goto notHosted;
    }
    end = Path->Length / sizeof(WCHAR);
    if (end == 0 || Path->Buffer[end - 1] == L'\\') {
        goto notHosted;
    }
    while (end != 0 && Path->Buffer[end - 1] != L'\\') {
        end--;
    }
    RtlInitUnicodeString(&match, suffix);
    if (end <= match.Length / sizeof(WCHAR)) {
        goto notHosted;
    }
    tail.Length = tail.MaximumLength = match.Length;
    tail.Buffer = Path->Buffer + end - 1 - match.Length / sizeof(WCHAR);
    if (!RtlEqualUnicodeString(&tail, &match, TRUE)) {
        goto notHosted;
    }
    host.Buffer = Path->Buffer;
    host.Length = host.MaximumLength = (USHORT)((end - 1) * sizeof(WCHAR) -
                                                (sizeof(L"\\Drivers") - sizeof(WCHAR)));
    suffixText = NtNarrowName(&host, path, sizeof(path));
    RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: host registry key %s%s\n", path, suffixText);
    InitializeObjectAttributes(&attrs, &host, OBJ_CASE_INSENSITIVE, NULL, NULL);
    st = ZwOpenKey(&key, KEY_QUERY_VALUE, &attrs);
    if (NT_SUCCESS(st)) {
        RtlInitUnicodeString(&name, L"Start");
        st = ZwQueryValueKey(key, &name, KeyValuePartialInformation, value, sizeof(buf), &got);
        (void)ZwClose(key);
        if (st == STATUS_BUFFER_OVERFLOW) {
            RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: host Start is not a DWORD (value too large)\n");
            return FALSE;
        }
        if (NT_SUCCESS(st)) {
            if (value->Type != REG_DWORD || value->DataLength != sizeof(start)) {
                RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: host Start is not a DWORD (type %u, bytes %u)\n",
                            (unsigned)value->Type, (unsigned)value->DataLength);
                return FALSE;
            }
            RdcuClUtCopy(&start, value->Data, sizeof(start));
            RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: host Start %u\n", (unsigned)start);
            return (BOOLEAN)(start >= 1 && start <= 3);
        }
    }
    RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: cannot read the host start type (%x)\n", (unsigned)st);
    return FALSE;

notHosted:
    RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: no WDMHOST service in the storage registry path\n");
    return FALSE;
}

static void NtQueueRescan(ULONG Work)
{
    if (NtScan == NtScanOff) {
        return;
    }
    NtScanWork |= Work;
    if (NtScan == NtScanReady) {
        NtScan = NtScanQueued;
        (void)KeSetEvent(&NtWake, IO_NO_INCREMENT, FALSE);
    } else if (NtScan == NtScanRunning) {
        NtScan = NtScanRunningAgain;
    }
}

/* Only the port and a snapshot of slot readiness survive this check.
   The slot gate must be free when Disk calls back into our dispatch. */
static BOOLEAN NtSlotsOfType(UCHAR Type, UCHAR *Present)
{
    SCSI_SLOT_INFO slot;
    ULONG i;
    BOOLEAN ready = FALSE;

    if (Present != NULL) {
        RdcuClUtSet(Present, 0, SCSI_MAX_SLOTS);
    }
    NtGateTake(NULL);
    NtRunner = &NtSelf;
    if (NtBegun && NtPort != NULL) {
        for (i = 0; i < UsbScsiSlotCount; i++) {
            UsbScsiGetSlot((int)i, &slot);
            if (slot.Present && slot.DevIndex != 0xFF && slot.DeviceType == Type) {
                ready = TRUE;
                if (Present == NULL) {
                    break;
                }
                Present[i] = TRUE;
            }
        }
    }
    NtGateGive();
    return ready;
}

static BOOLEAN NtScanReadyNow(void)
{
    return NtSlotsOfType(0, NULL);
}

/* A CD or DVD drive (type 5) in a slot, as the CD class claims it. */
static BOOLEAN NtCdReadyNow(void)
{
    return NtSlotsOfType(5, NULL);
}

static void NtPartitionName(WCHAR *Path, ULONG Disk, ULONG Part)
{
    WCHAR *end;

    MakeName(Path, L"\\Device\\Harddisk", Disk);
    for (end = Path; *end != 0; end++) {
    }
    MakeName(end, L"\\Partition", Part);
}

static NTSTATUS NtOpenPartition(ULONG N, ULONG Part, PFILE_OBJECT *File, PDEVICE_OBJECT *Device)
{
    WCHAR path[64];
    UNICODE_STRING name;

    NtPartitionName(path, N, Part);
    RtlInitUnicodeString(&name, path);
    return IoGetDeviceObjectPointer(&name, FILE_READ_ATTRIBUTES, File, Device);
}

static BOOLEAN NtIsClassDisk(PUNICODE_STRING Owner)
{
    UNICODE_STRING disk, scsidisk, alias;

    RtlInitUnicodeString(&alias, NtDiskAlias.Owner[0]);

    RtlInitUnicodeString(&disk, L"\\Driver\\Disk");
    RtlInitUnicodeString(&scsidisk, L"\\Driver\\Scsidisk");
    return (BOOLEAN)(Owner->Buffer != NULL &&
                     (RtlEqualUnicodeString(Owner, &disk, TRUE) ||
                     RtlEqualUnicodeString(Owner, &scsidisk, TRUE) ||
                      (NtDiskAlias.Loaded != 0 && NtDiskAlias.Owner[0][0] != 0 &&
                       RtlEqualUnicodeString(Owner, &alias, TRUE))));
}

static BOOLEAN NtFirstScanError(ULONG Error)
{
    if (NtScanErrors & Error) {
        return FALSE;
    }
    NtScanErrors |= Error;
    return TRUE;
}

/* The native service is selected without adding an NT-only version import
   to the shared x86 image. The value belongs to the installed system. */
static NTSTATUS NtQueryNativeValue(HANDLE Key, const WCHAR *ValueName,
                                   PKEY_VALUE_PARTIAL_INFORMATION Data, ULONG Size)
{
    UNICODE_STRING name;
    ULONG got;
    NTSTATUS st;

    RtlInitUnicodeString(&name, ValueName);
    st = ZwQueryValueKey(Key, &name, KeyValuePartialInformation, Data, Size, &got);
    if (NT_SUCCESS(st) && (got < FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) ||
                           got > Size || Data->DataLength > got -
                           FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data))) {
        return STATUS_INVALID_PARAMETER;
    }
    return st;
}

static NTSTATUS NtQueryNative(PUNICODE_STRING KeyName, const WCHAR *ValueName,
                              PKEY_VALUE_PARTIAL_INFORMATION Data, ULONG Size,
                              NTSTATUS *OpenStatus)
{
    OBJECT_ATTRIBUTES attrs;
    HANDLE key;
    NTSTATUS st;

    InitializeObjectAttributes(&attrs, KeyName, OBJ_CASE_INSENSITIVE, NULL, NULL);
    st = ZwOpenKey(&key, KEY_QUERY_VALUE, &attrs);
    if (OpenStatus != NULL) {
        *OpenStatus = st;
    }
    if (NT_SUCCESS(st)) {
        st = NtQueryNativeValue(key, ValueName, Data, Size);
        (void)ZwClose(key);
    }
    return st;
}

static NTSTATUS NtClassServiceValue(PUNICODE_STRING Service, const WCHAR *Name, PULONG Result)
{
    ULONG buf[(sizeof(KEY_VALUE_PARTIAL_INFORMATION) + sizeof(ULONG)) / sizeof(ULONG)];
    PKEY_VALUE_PARTIAL_INFORMATION value = (PKEY_VALUE_PARTIAL_INFORMATION)buf;
    NTSTATUS st;

    st = NtQueryNative(Service, Name, value, sizeof(buf), NULL);
    if (NT_SUCCESS(st)) {
        if (value->Type != REG_DWORD || value->DataLength != sizeof(*Result)) {
            return STATUS_INVALID_PARAMETER;
        }
        RdcuClUtCopy(Result, value->Data, sizeof(*Result));
    }
    return st;
}

typedef struct NtClassService {
    const WCHAR *Key;
    const WCHAR *Owner;
    const WCHAR *Image;
    const WCHAR *File;
    BOOLEAN UseObjectName;
    const char *Name;
    const WCHAR *AliasKey;
    const WCHAR *AliasLink;         /* the drivers directory's link for the alias's image path */
    const WCHAR *AliasDriver;       /* an alias's driver object when it has no ObjectName */
    const char *Label;              /* the class in the log lines: disk or CD */
    const char *Unit;               /* what a load waits for */
    BOOLEAN (*Ready)(void);
    NT_ALIAS_STATE *Alias;
    const WCHAR *Setting;           /* a DWORD of the service the class reads from its registry path, or NULL */
} NT_CLASS_SERVICE;

#define NT_CLASS_DIRECTORY L"\\SystemRoot\\System32\\Drivers"
#define NT_CLASS_ALIAS     L"\\Device\\RdcUsbDiskClassImage"
#define NT_CD_ALIAS        L"\\Device\\RdcUsbCdClassImage"

static const NT_CLASS_SERVICE NtDiskService = {
    L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Disk",
    L"\\Driver\\Disk", NT_CLASS_DIRECTORY L"\\disk.sys",
    L"\\disk.sys", TRUE, "Disk", NT_CLASS_ALIAS_KEY_SERVICES,
    NT_CLASS_ALIAS, L"\\Driver\\" NT_CLASS_ALIAS_LEAF, "disk", "a disk", NtScanReadyNow, &NtDiskAlias, NULL
};
static const NT_CLASS_SERVICE NtScsidiskService = {
    L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Scsidisk",
    L"\\Driver\\Scsidisk", NT_CLASS_DIRECTORY L"\\scsidisk.sys",
    L"\\scsidisk.sys", FALSE, "Scsidisk", NT_CLASS_ALIAS_KEY_HARDWARE,
    NT_CLASS_ALIAS, L"\\Driver\\" NT_CLASS_ALIAS_LEAF, "disk", "a disk", NtScanReadyNow, &NtDiskAlias, NULL
};
/* The CD class of each version (record 0029, section 11.3): NT 4.0's cdrom.sys
   over CLASS2.SYS, NT 3.1 to 3.51's scsicdrm.sys. Neither alias writes
   ObjectName: the running class can hold \Driver\Cdrom or \Driver\Scsicdrm. */
static const NT_CLASS_SERVICE NtCdromService = {
    L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Cdrom",
    L"\\Driver\\Cdrom", NT_CLASS_DIRECTORY L"\\cdrom.sys",
    L"\\cdrom.sys", FALSE, "Cdrom", NT_CD_ALIAS_KEY_SERVICES,
    NT_CD_ALIAS, L"\\Driver\\" NT_CD_ALIAS_LEAF, "CD", "a CD drive", NtCdReadyNow, &NtCdAlias, L"Autorun"
};
static const NT_CLASS_SERVICE NtScsicdrmService = {
    L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Scsicdrm",
    L"\\Driver\\Scsicdrm", NT_CLASS_DIRECTORY L"\\scsicdrm.sys",
    L"\\scsicdrm.sys", FALSE, "Scsicdrm", NT_CD_ALIAS_KEY_HARDWARE,
    NT_CD_ALIAS, L"\\Driver\\" NT_CD_ALIAS_LEAF, "CD", "a CD drive", NtCdReadyNow, &NtCdAlias, NULL
};

static BOOLEAN NtScsidisk31;
static BOOLEAN NtVersionKnown;

static NTSTATUS NtReadDiskClassVersion(const NT_CLASS_SERVICE **Selected, BOOLEAN *HiveMissing)
{
    static const WCHAR versionKey[] =
        L"\\Registry\\Machine\\Software\\Microsoft\\Windows NT\\CurrentVersion";
    static const struct {
        const WCHAR *Name;
        BOOLEAN ZeroPartitionNumber;
    } scsidiskVersions[] = {
        { L"3.51", FALSE }, { L"3.5", FALSE }, { L"3.50", FALSE },
        { L"3.1", TRUE }, { L"3.10", TRUE }
    };
    UNICODE_STRING key, version, match;
    ULONG buf[(sizeof(KEY_VALUE_PARTIAL_INFORMATION) + 16 * sizeof(WCHAR)) / sizeof(ULONG) + 1];
    PKEY_VALUE_PARTIAL_INFORMATION value = (PKEY_VALUE_PARTIAL_INFORMATION)buf;
    const NT_CLASS_SERVICE *service;
    unsigned i;
    NTSTATUS st, openStatus;

    RtlInitUnicodeString(&key, versionKey);
    st = NtQueryNative(&key, L"CurrentVersion", value, sizeof(buf), &openStatus);
    *HiveMissing = (BOOLEAN)(openStatus == STATUS_OBJECT_NAME_NOT_FOUND ||
                             openStatus == STATUS_OBJECT_PATH_NOT_FOUND);
    if (!NT_SUCCESS(st)) {
        if (NtFirstScanError(NtScanVersionRead)) {
            RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: cannot read the NT version for disk class load (%x)\n",
                        (unsigned)st);
        }
        return st;
    }
    if (value->Type != REG_SZ || value->DataLength < sizeof(WCHAR) ||
        value->DataLength % sizeof(WCHAR) != 0) {
        if (NtFirstScanError(NtScanVersionMalformed)) {
            RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: malformed CurrentVersion for disk class load (type %u, bytes %u)\n",
                        (unsigned)value->Type, (unsigned)value->DataLength);
        }
        return STATUS_INVALID_PARAMETER;
    }
    version.Buffer = (PWSTR)value->Data;
    version.Length = version.MaximumLength = (USHORT)value->DataLength;
    if (version.Length != 0 && version.Buffer[version.Length / sizeof(WCHAR) - 1] == 0) {
        version.Length -= sizeof(WCHAR);
    }
    RtlInitUnicodeString(&match, L"4.0");
    if (RtlEqualUnicodeString(&version, &match, FALSE)) {
        service = &NtDiskService;
    } else {
        for (i = 0; i < sizeof(scsidiskVersions) / sizeof(scsidiskVersions[0]); i++) {
            RtlInitUnicodeString(&match, scsidiskVersions[i].Name);
            if (RtlEqualUnicodeString(&version, &match, FALSE)) {
                break;
            }
        }
        if (i == sizeof(scsidiskVersions) / sizeof(scsidiskVersions[0])) {
            if (NtFirstScanError(NtScanVersionUnsupported)) {
                char name[32];
                const char *tail = NtNarrowName(&version, name, sizeof(name));

                RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: unsupported NT version for disk class load: %s%s\n",
                            name[0] ? name : "(empty)", tail);
            }
            return STATUS_NOT_SUPPORTED;
        }
        NtScsidisk31 = scsidiskVersions[i].ZeroPartitionNumber;
        service = &NtScsidiskService;
    }
    NtVersionKnown = TRUE;
    *Selected = service;
    return STATUS_SUCCESS;
}

/* The installed service, loaded as it stands: never enabled or changed. */
static NTSTATUS NtLoadClassService(const NT_CLASS_SERVICE *Service)
{
    UNICODE_STRING key;
    ULONG start, type;
    NTSTATUS st;

    RtlInitUnicodeString(&key, Service->Key);
    st = NtClassServiceValue(&key, L"Start", &start);
    if (!NT_SUCCESS(st)) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: %s class %s service Start unavailable (%x)\n",
                    Service->Label, Service->Name, (unsigned)st);
        return st;
    }
    if (start == 4) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: %s class %s service disabled\n", Service->Label, Service->Name);
        return STATUS_INVALID_PARAMETER;
    }
    st = NtClassServiceValue(&key, L"Type", &type);
    if (NT_SUCCESS(st) && (type != 1 || start > 3)) {
        st = STATUS_INVALID_PARAMETER;
    }
    if (!NT_SUCCESS(st)) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: %s class %s service unusable (%x)\n",
                    Service->Label, Service->Name, (unsigned)st);
        return st;
    }
    if (!Service->Ready()) {
        return STATUS_NO_SUCH_DEVICE;
    }
    st = ZwLoadDriver(&key);
    RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: %s class %s load status %08lx\n",
                Service->Label, Service->Name, (unsigned long)st);
    return st;
}

static NTSTATUS NtLoadDiskClass(const NT_CLASS_SERVICE **Selected, BOOLEAN *HiveMissing)
{
    const NT_CLASS_SERVICE *service;
    NTSTATUS st;

    st = NtReadDiskClassVersion(&service, HiveMissing);
    if (!NT_SUCCESS(st)) {
        return st;
    }
    *Selected = service;
    return NtLoadClassService(service);
}

/* A configured replacement belongs to its service. Only the inbox
   image and driver name have been checked for this second load. */
static BOOLEAN NtClassAliasDefault(HANDLE Key, const WCHAR *ValueName,
                                   const WCHAR *Expected, BOOLEAN ImagePath)
{
    ULONG buf[(sizeof(KEY_VALUE_PARTIAL_INFORMATION) + 128 * sizeof(WCHAR)) / sizeof(ULONG)];
    PKEY_VALUE_PARTIAL_INFORMATION value = (PKEY_VALUE_PARTIAL_INFORMATION)buf;
    UNICODE_STRING have, expected;
    NTSTATUS st;

    st = NtQueryNativeValue(Key, ValueName, value, sizeof(buf));
    if (st == STATUS_OBJECT_NAME_NOT_FOUND) {
        return TRUE;
    }
    if (!NT_SUCCESS(st) || (value->Type != REG_SZ && !(ImagePath && value->Type == REG_EXPAND_SZ)) ||
        value->DataLength == 0 || value->DataLength % sizeof(WCHAR) != 0) {
        return FALSE;
    }
    have.Buffer = (PWSTR)value->Data;
    have.Length = have.MaximumLength = (USHORT)value->DataLength;
    if (have.Buffer[have.Length / sizeof(WCHAR) - 1] == 0) {
        have.Length -= sizeof(WCHAR);
    }
    RtlInitUnicodeString(&expected, Expected);
    if (RtlEqualUnicodeString(&have, &expected, TRUE)) {
        return TRUE;
    }
    if (ImagePath) {
        RtlInitUnicodeString(&expected, Expected + sizeof(L"\\SystemRoot\\") / sizeof(WCHAR) - 1);
        return RtlEqualUnicodeString(&have, &expected, TRUE);
    }
    return FALSE;
}

static NTSTATUS NtClassAliasValue(const NT_CLASS_SERVICE *Service, HANDLE Key, const WCHAR *Name,
                                  ULONG Type, PVOID Data, ULONG Bytes)
{
    UNICODE_STRING name;
    char value[16];
    NTSTATUS st;

    RtlInitUnicodeString(&name, Name);
    st = ZwSetValueKey(Key, &name, 0, Type, Data, Bytes);
    (void)NtNarrowName(&name, value, sizeof(value));
    RdcuClUtLog(NT_SUCCESS(st) ? RDCUCL_UT_INFO : RDCUCL_UT_ERR,
                "rdcumsnp: %s class alias %s status %08lx\n", Service->Label, value, (unsigned long)st);
    return st;
}

static NTSTATUS NtLoadClassAlias(const NT_CLASS_SERVICE *Service)
{
    WCHAR aliasKey[96], aliasLink[48], aliasImage[64];
    WCHAR *end;
    const WCHAR *file;
    NT_ALIAS_STATE *alias = Service->Alias;
    UNICODE_STRING key, link, dir, image, owner;
    OBJECT_ATTRIBUTES attrs;
    ULONG disposition, type = 1, start = 3, errorControl = 0, setting = 0;
    HANDLE handle;
    NTSTATUS st, cleanup;
    BOOLEAN imageDefault, ownerDefault, haveSetting = FALSE, retryName = FALSE;

    if (alias->Loaded >= NT_ALIASES_MAX) {
        if (NtFirstScanError(NtScanCdAliasFull)) {
            RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: %s class %s alias not made: %u aliases retained\n",
                        Service->Label, Service->Name, (unsigned)alias->Loaded);
        }
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlInitUnicodeString(&key, Service->Key);
    InitializeObjectAttributes(&attrs, &key, OBJ_CASE_INSENSITIVE, NULL, NULL);
    st = ZwOpenKey(&handle, KEY_QUERY_VALUE, &attrs);
    if (!NT_SUCCESS(st)) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: %s class %s alias native key open status %08lx\n",
                    Service->Label, Service->Name, (unsigned long)st);
        return st;
    }
    imageDefault = NtClassAliasDefault(handle, L"ImagePath", Service->Image, TRUE);
    ownerDefault = NtClassAliasDefault(handle, L"ObjectName", Service->Owner, FALSE);
    (void)ZwClose(handle);
    if (!imageDefault) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: %s class %s alias refused by native ImagePath\n",
                    Service->Label, Service->Name);
        return STATUS_NOT_SUPPORTED;
    }
    if (!ownerDefault) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: %s class %s alias refused by native ObjectName\n",
                    Service->Label, Service->Name);
        return STATUS_NOT_SUPPORTED;
    }
    /* The user's setting as it stands now, for the key this load makes; an
       absent one is left to the class's default. No key of an earlier load
       is used again, so no older copy of it is either. */
    if (Service->Setting != NULL) {
        haveSetting = (BOOLEAN)NT_SUCCESS(NtClassServiceValue(&key, Service->Setting, &setting));
    }
    if (!Service->Ready()) {
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: %s class %s alias deferred until %s is present\n",
                    Service->Label, Service->Name, Service->Unit);
        return STATUS_NO_SUCH_DEVICE;
    }
    if (alias->Number == 0) {
        RtlInitUnicodeString(&key, Service->AliasKey);
        RtlInitUnicodeString(&link, Service->AliasLink);
    } else {
        MakeName(aliasKey, Service->AliasKey, alias->Number);
        MakeName(aliasLink, Service->AliasLink, alias->Number);
        RtlInitUnicodeString(&key, aliasKey);
        RtlInitUnicodeString(&link, aliasLink);
    }
    end = aliasImage + link.Length / sizeof(WCHAR);
    RdcuClUtCopy(aliasImage, link.Buffer, link.Length);
    for (file = Service->File; (*end++ = *file++) != 0; ) {
    }
    InitializeObjectAttributes(&attrs, &key, OBJ_CASE_INSENSITIVE, NULL, NULL);
    st = ZwCreateKey(&handle, KEY_SET_VALUE | DELETE, &attrs, 0, NULL, REG_OPTION_VOLATILE, &disposition);
    RdcuClUtLog(NT_SUCCESS(st) ? RDCUCL_UT_INFO : RDCUCL_UT_ERR,
                "rdcumsnp: %s class alias key create status %08lx\n", Service->Label, (unsigned long)st);
    if (!NT_SUCCESS(st)) {
        return st;
    }
    if (disposition != REG_CREATED_NEW_KEY) {
        alias->Number++;
        (void)ZwClose(handle);
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: %s class alias key already exists\n", Service->Label);
        return STATUS_OBJECT_NAME_COLLISION;
    }
    RtlInitUnicodeString(&image, aliasImage);
    RtlInitUnicodeString(&owner, Service->Owner);
    st = NtClassAliasValue(Service, handle, L"Type", REG_DWORD, &type, sizeof(type));
    if (NT_SUCCESS(st)) {
        st = NtClassAliasValue(Service, handle, L"Start", REG_DWORD, &start, sizeof(start));
    }
    if (NT_SUCCESS(st)) {
        st = NtClassAliasValue(Service, handle, L"ErrorControl", REG_DWORD, &errorControl, sizeof(errorControl));
    }
    if (NT_SUCCESS(st)) {
        st = NtClassAliasValue(Service, handle, L"ImagePath", REG_SZ, image.Buffer, image.MaximumLength);
    }
    if (NT_SUCCESS(st) && Service->UseObjectName) {
        st = NtClassAliasValue(Service, handle, L"ObjectName", REG_SZ, owner.Buffer, owner.MaximumLength);
    }
    if (NT_SUCCESS(st) && haveSetting) {
        /* logged when it fails; the class loads without it */
        (void)NtClassAliasValue(Service, handle, Service->Setting, REG_DWORD, &setting, sizeof(setting));
    }
    RtlInitUnicodeString(&dir, NT_CLASS_DIRECTORY);
    if (NT_SUCCESS(st)) {
        st = IoCreateSymbolicLink(&link, &dir);
        retryName = (BOOLEAN)(st == STATUS_OBJECT_NAME_COLLISION);
        RdcuClUtLog(NT_SUCCESS(st) ? RDCUCL_UT_INFO : RDCUCL_UT_ERR,
                    "rdcumsnp: %s class alias link create status %08lx\n", Service->Label, (unsigned long)st);
        if (NT_SUCCESS(st)) {
            st = STATUS_NO_SUCH_DEVICE;
            if (Service->Ready()) {
                st = ZwLoadDriver(&key);
            }
            RdcuClUtLog(NT_SUCCESS(st) ? RDCUCL_UT_INFO : RDCUCL_UT_ERR,
                        "rdcumsnp: %s class alias %s result %08lx\n", Service->Label, Service->Name,
                        (unsigned long)st);
            if (st == STATUS_SUCCESS) {
                if (!Service->UseObjectName) {
                    WCHAR *name = alias->Owner[alias->Loaded];

                    if (alias->Number == 0) {
                        RtlInitUnicodeString(&owner, Service->AliasDriver);
                        RdcuClUtCopy(name, owner.Buffer, owner.MaximumLength);
                    } else {
                        MakeName(name, Service->AliasDriver, alias->Number);
                    }
                }
                alias->Loaded++;
                /* the next alias of the class takes the next names */
                alias->Number++;
                RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: %s class alias retained for this boot\n", Service->Label);
                (void)ZwClose(handle);
                return st;
            }
            cleanup = IoDeleteSymbolicLink(&link);
            retryName = (BOOLEAN)!NT_SUCCESS(cleanup);
            RdcuClUtLog(NT_SUCCESS(cleanup) ? RDCUCL_UT_INFO : RDCUCL_UT_ERR,
                        "rdcumsnp: %s class alias link delete status %08lx\n", Service->Label,
                        (unsigned long)cleanup);
        }
    }
    cleanup = ZwDeleteKey(handle);
    RdcuClUtLog(NT_SUCCESS(cleanup) ? RDCUCL_UT_INFO : RDCUCL_UT_ERR,
                "rdcumsnp: %s class alias key delete status %08lx\n", Service->Label, (unsigned long)cleanup);
    (void)ZwClose(handle);
    if (!NT_SUCCESS(cleanup) || retryName) {
        alias->Number++;
    }
    return st;
}

static NTSTATUS NtDiskControl(PFILE_OBJECT File, PDEVICE_OBJECT Disk, ULONG Code,
                              PVOID Out, ULONG Size, PULONG Bytes, BOOLEAN *Dispatched)
{
    IO_STATUS_BLOCK ios;
    KEVENT done;
    PIRP irp;
    NTSTATUS st;

    *Bytes = 0;
    if (Dispatched != NULL) {
        *Dispatched = FALSE;
    }
    ios.Information = 0;
    KeInitializeEvent(&done, NotificationEvent, FALSE);
    irp = IoBuildDeviceIoControlRequest(Code, Disk, NULL, 0, Out, Size, FALSE, &done, &ios);
    if (irp == NULL) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    IoGetNextIrpStackLocation(irp)->FileObject = File;
    if (Dispatched != NULL) {
        *Dispatched = TRUE;
    }
    st = IoCallDriver(Disk, irp);
    if (st == STATUS_PENDING) {
        (void)KeWaitForSingleObject(&done, Executive, KernelMode, FALSE, NULL);
        st = ios.Status;
    }
    *Bytes = (ULONG)ios.Information;
    return st;
}

static UCHAR NtLateDisks[NT_DISKS_MAX]; /* only the scan thread writes these */
typedef struct NtLetter {
    ULONG Disk;                 /* HarddiskN, or CdRomN for a CD letter */
    ULONG Part;
    PVOID Object;
    ULONG Slot;
    ULONG MediaGen;             /* a partition's medium; a CD letter outlives its media */
    BOOLEAN Cd;
} NT_LETTER;
static NT_LETTER NtLetters[NT_LETTERS];
static KSPIN_LOCK NtLetterLock; /* the scan writes, the volume thread snapshots */
static NT_LINK_ROUTINES NtLinkRoutines;
static BOOLEAN NtLinkDiscoveryLogged;

static BOOLEAN NtSlotState(ULONG Slot, PULONG Gen, BOOLEAN *PlaceholderSeen)
{
    SCSI_SLOT_INFO info;
    BOOLEAN live = FALSE;

    NtGateTake(NULL);
    NtRunner = &NtSelf;
    if (NtBegun && NtPort != NULL && Slot < UsbScsiSlotCount) {
        UsbScsiGetSlot((int)Slot, &info);
        live = (BOOLEAN)(info.Present && info.DevIndex != 0xFF && info.DeviceType == 0 && info.MediaReady);
        *Gen = info.MediaGen;
        if (PlaceholderSeen != NULL) {
            *PlaceholderSeen = info.PlaceholderSeen;
        }
    }
    NtGateGive();
    return live;
}

static BOOLEAN NtSlotMedium(ULONG Slot, PULONG Gen)
{
    return NtSlotState(Slot, Gen, NULL);
}

/* The slot holds a CD or DVD drive, with or without a medium. */
static BOOLEAN NtSlotCd(ULONG Slot)
{
    SCSI_SLOT_INFO info;
    BOOLEAN live = FALSE;

    NtGateTake(NULL);
    NtRunner = &NtSelf;
    if (NtBegun && NtPort != NULL && Slot < UsbScsiSlotCount) {
        UsbScsiGetSlot((int)Slot, &info);
        live = (BOOLEAN)(info.Present && info.DevIndex != 0xFF && info.DeviceType == 5);
    }
    NtGateGive();
    return live;
}

/* A letter stays while what it names stays in its slot: a partition's
   medium, a CD letter's drive (an eject or a new medium keeps it). */
static BOOLEAN NtLetterLive(const NT_LETTER *Link)
{
    ULONG gen;

    if (Link->Cd) {
        return NtSlotCd(Link->Slot);
    }
    return (BOOLEAN)(NtSlotMedium(Link->Slot, &gen) && gen == Link->MediaGen);
}

static void NtForgetLetter(NT_LETTER *Link)
{
    PVOID object;
    KIRQL irql;

    KeAcquireSpinLock(&NtLetterLock, &irql);
    object = Link->Object;
    Link->Object = NULL;
    KeReleaseSpinLock(&NtLetterLock, irql);
    if (object != NULL) {
        ObDereferenceObject(object);
    }
}

static void NtCleanLetters(void)
{
    WCHAR path[] = L"\\DosDevices\\C:";
    UNICODE_STRING name;
    OBJECT_ATTRIBUTES attrs;
    ULONG i;
    NTSTATUS st;
    HANDLE handle;
    PVOID object;

    if (NtLinkRoutines.Open == NULL) {
        return;
    }
    RtlInitUnicodeString(&name, path);
    InitializeObjectAttributes(&attrs, &name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    for (i = 0; i < NT_LETTERS; i++) {
        NT_LETTER *link = &NtLetters[i];

        if (link->Object == NULL || NtLetterLive(link)) {
            continue;
        }
        path[12] = (WCHAR)(L'C' + i);
        st = NtLinkRoutines.Open(&handle, DELETE, &attrs);
        if (st == STATUS_OBJECT_NAME_NOT_FOUND || st == STATUS_OBJECT_PATH_NOT_FOUND) {
            NtForgetLetter(link);
            continue;
        }
        if (st == STATUS_OBJECT_TYPE_MISMATCH) {
            RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: DOS letter %c: reassigned, left in place\n",
                        (unsigned)path[12]);
            NtForgetLetter(link);
            continue;
        }
        if (NT_SUCCESS(st)) {
            st = ObReferenceObjectByHandle(handle, 0, NULL, KernelMode, &object, NULL);
            if (NT_SUCCESS(st)) {
                ObDereferenceObject(object); /* The handle keeps it alive. */
                if (object != link->Object) {
                    RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: DOS letter %c: reassigned, left in place\n",
                                (unsigned)path[12]);
                    (void)ZwClose(handle);
                    NtForgetLetter(link);
                    continue;
                }
                /* The handle still names this object if the DOS name changes. */
                st = NtLinkRoutines.MakeTemporary(handle);
                (void)ZwClose(handle);
                if (NT_SUCCESS(st)) {
                    if (link->Cd) {
                        RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: DOS letter %c: released from CdRom%u\n",
                                    (unsigned)path[12], (unsigned)link->Disk);
                    } else {
                        RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: DOS letter %c: released from Harddisk%u Partition%u\n",
                                    (unsigned)path[12], (unsigned)link->Disk, (unsigned)link->Part);
                    }
                    NtForgetLetter(link);
                } else {
                    RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: cannot delete DOS letter %c: (%x)\n",
                                (unsigned)path[12], (unsigned)st);
                }
                continue;
            }
            (void)ZwClose(handle);
        }
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: cannot verify DOS letter %c: (%x)\n",
                    (unsigned)path[12], (unsigned)st);
    }
}

#define NT_LETTER_STALE  NT_LETTERS         /* what the letter would name left its slot */
#define NT_LETTER_FAILED (NT_LETTERS + 1)   /* refused, and logged */
#define NT_LETTER_NONE   (NT_LETTERS + 2)   /* every letter taken */

/* The first free letter, C to Z, made to Target and kept as Record says;
   the record is looked at again before each letter is tried. The create
   both claims the name and identifies the object it created. */
static ULONG NtMakeLetter(PUNICODE_STRING Target, const NT_LETTER *Record)
{
    WCHAR path[] = L"\\DosDevices\\C:";
    UNICODE_STRING name;
    OBJECT_ATTRIBUTES attrs;
    ULONG i;
    KIRQL irql;
    NTSTATUS st;
    HANDLE handle;
    PVOID object = NULL;

    RtlInitUnicodeString(&name, path);
    InitializeObjectAttributes(&attrs, &name, OBJ_CASE_INSENSITIVE | OBJ_PERMANENT, NULL, NULL);
    for (i = 0; i < NT_LETTERS; i++) {
        NT_LETTER *link = &NtLetters[i];

        if (link->Object != NULL) {
            continue;
        }
        if (!NtLetterLive(Record)) {
            return NT_LETTER_STALE;
        }
        path[12] = (WCHAR)(L'C' + i);
        st = NtLinkRoutines.Create(&handle, DELETE, &attrs, Target);
        if (st == STATUS_OBJECT_NAME_COLLISION) {
            continue;
        }
        if (NT_SUCCESS(st)) {
            st = ObReferenceObjectByHandle(handle, 0, NULL, KernelMode, &object, NULL);
            if (!NT_SUCCESS(st)) {
                NTSTATUS rollback = NtLinkRoutines.MakeTemporary(handle);

                if (!NT_SUCCESS(rollback)) {
                    RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: cannot roll back DOS letter %c: (%x)\n",
                                (unsigned)path[12], (unsigned)rollback);
                }
            }
            (void)ZwClose(handle);
        }
        if (st != STATUS_SUCCESS) {
            RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: cannot create DOS letter %c: (%x)\n",
                        (unsigned)path[12], (unsigned)st);
            return NT_LETTER_FAILED;
        }
        KeAcquireSpinLock(&NtLetterLock, &irql);
        *link = *Record;
        link->Object = object;
        KeReleaseSpinLock(&NtLetterLock, irql);
        return i;
    }
    return NT_LETTER_NONE;
}

static void NtLinkPartition(ULONG Disk, ULONG Part, ULONG Slot, ULONG Gen, PDRIVER_OBJECT Owner)
{
    WCHAR part[64];
    UNICODE_STRING target;
    NT_LETTER record;
    ULONG i;
    NTSTATUS st;
    PFILE_OBJECT file;
    PDEVICE_OBJECT device, partition;

    if (NtLinkRoutines.Create == NULL) {
        return;
    }
    for (i = 0; i < NT_LETTERS; i++) {
        if (NtLetters[i].Object != NULL && !NtLetters[i].Cd && NtLetters[i].Part == Part &&
            NtLetters[i].Disk == Disk) {
            return;
        }
    }
    RdcuClUtSet(&record, 0, sizeof(record));
    record.Disk = Disk;
    record.Part = Part;
    record.Slot = Slot;
    record.MediaGen = Gen;
    if (!NtLetterLive(&record)) {
        return;
    }
    NtPartitionName(part, Disk, Part);
    RtlInitUnicodeString(&target, part);
    st = IoGetDeviceObjectPointer(&target, FILE_READ_ATTRIBUTES, &file, &device);
    if (!NT_SUCCESS(st)) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: cannot open Harddisk%u Partition%u for a DOS letter (%x)\n",
                    (unsigned)Disk, (unsigned)Part, (unsigned)st);
        return;
    }
    partition = file->DeviceObject;
    if (partition->DriverObject != Owner || file->FileName.Length != 0) {
        ObDereferenceObject(file);
        return;
    }
    i = NtMakeLetter(&target, &record);
    ObDereferenceObject(file);
    if (i < NT_LETTERS) {
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: DOS letter %c: assigned to Harddisk%u Partition%u\n",
                    (unsigned)('C' + i), (unsigned)Disk, (unsigned)Part);
    } else if (i == NT_LETTER_NONE) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: no free DOS letter for Harddisk%u Partition%u\n",
                    (unsigned)Disk, (unsigned)Part);
    }
}

static BOOLEAN NtLetterType(PPARTITION_INFORMATION Part)
{
    return (BOOLEAN)(Part->RecognizedPartition &&
                     (Part->PartitionType == PARTITION_FAT_12 || Part->PartitionType == PARTITION_FAT_16 ||
                      Part->PartitionType == PARTITION_HUGE || Part->PartitionType == PARTITION_IFS));
}

static BOOLEAN NtRefreshLetters(ULONG N, PDRIVER_OBJECT Owner, ULONG Slot, ULONG Gen,
                                PDRIVE_LAYOUT_INFORMATION Layout, ULONG Missing)
{
    PFILE_OBJECT file;
    PDEVICE_OBJECT device;
    PARTITION_INFORMATION part;
    ULONG n, i, bytes, current;
    NTSTATUS st;
    BOOLEAN matched = FALSE, zeroNumber;
    UNICODE_STRING scsidisk;

    /* NT 3.1 Scsidisk can report zero on an existing numbered partition. */
    RtlInitUnicodeString(&scsidisk, NtScsidiskService.Owner);
    zeroNumber = (BOOLEAN)(NtScsidisk31 && RtlEqualUnicodeString(&Owner->DriverName, &scsidisk, TRUE));

    /* The layout reports a number only for an extent already known to Disk.
       A numbered removable partition refreshes that extent on GET_PARTITION_INFO. */
    for (n = 1; n <= RDCUMS_NT_PARTS && Missing != 0; n++) {
        for (i = 0; i < Layout->PartitionCount; i++) {
            if (Layout->PartitionEntry[i].PartitionNumber == n) {
                break;
            }
        }
        if (i != Layout->PartitionCount) {
            continue;
        }
        if (!NtSlotMedium(Slot, &current) || current != Gen) {
            break;
        }
        if (!NT_SUCCESS(NtOpenPartition(N, n, &file, &device))) {
            continue;
        }
        if (file->DeviceObject->DriverObject != Owner) {
            ObDereferenceObject(file);
            continue;
        }
        /* On NT 3.1 a mounted VPB can return the filesystem for this raw open. */
        if (zeroNumber && file->FileName.Length == 0 && device->DeviceType == FILE_DEVICE_DISK_FILE_SYSTEM) {
            device = file->DeviceObject;
        }
        RdcuClUtSet(&part, 0, sizeof(part));
        st = NtDiskControl(file, device, IOCTL_DISK_GET_PARTITION_INFO, &part, sizeof(part), &bytes, NULL);
        if (!NT_SUCCESS(st)) {
            RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: Harddisk%u Partition%u query on device type %x failed (%08lx)\n",
                        (unsigned)N, (unsigned)n, (unsigned)device->DeviceType, (unsigned long)st);
        }
        ObDereferenceObject(file);
        if (!NT_SUCCESS(st) || bytes != sizeof(part) ||
            (part.PartitionNumber != n && !(zeroNumber && part.PartitionNumber == 0)) ||
            part.StartingOffset.QuadPart <= 0 || part.PartitionLength.QuadPart <= 0 || !NtLetterType(&part)) {
            continue;
        }
        for (i = 0; i < Layout->PartitionCount; i++) {
            PPARTITION_INFORMATION entry = &Layout->PartitionEntry[i];

            if (entry->PartitionNumber == 0 && NtLetterType(entry) && entry->PartitionType == part.PartitionType &&
                entry->StartingOffset.QuadPart == part.StartingOffset.QuadPart &&
                entry->PartitionLength.QuadPart == part.PartitionLength.QuadPart) {
                entry->PartitionNumber = n;
                Missing--;
                matched = TRUE;
                NtLinkPartition(N, n, Slot, Gen, Owner);
                break;
            }
        }
    }
    return matched;
}

/* The layout includes unused entries and can include EBRs. */
#define NT_LAYOUT_PARTS 128
#define NT_LAYOUT_HEADER FIELD_OFFSET(DRIVE_LAYOUT_INFORMATION, PartitionEntry)
#define NT_LAYOUT_SIZE (NT_LAYOUT_HEADER + NT_LAYOUT_PARTS * sizeof(PARTITION_INFORMATION))

static BOOLEAN NtValidLayout(PDRIVE_LAYOUT_INFORMATION layout, ULONG bytes)
{
    const ULONG header = NT_LAYOUT_HEADER;

    return (BOOLEAN)(bytes >= header && bytes <= NT_LAYOUT_SIZE &&
                     layout->PartitionCount <= (bytes - header) / sizeof(PARTITION_INFORMATION));
}

static BOOLEAN NtWholeDisk(PDRIVE_LAYOUT_INFORMATION layout)
{
    PPARTITION_INFORMATION first = &layout->PartitionEntry[0];

    /* The class can describe unpartitioned media as one volume at sector zero. */
    return (BOOLEAN)(layout->PartitionCount == 0 ||
                     (layout->PartitionCount == 1 && first->StartingOffset.QuadPart == 0 &&
                      first->PartitionLength.QuadPart > 0 && first->HiddenSectors == 0 && !first->BootIndicator &&
                      (first->PartitionType == PARTITION_ENTRY_UNUSED || first->PartitionType == PARTITION_FAT_16 ||
                       first->PartitionType == PARTITION_HUGE)));
}

static void NtReadLetters(ULONG N, PFILE_OBJECT File, PDEVICE_OBJECT Disk)
{
    PDRIVE_LAYOUT_INFORMATION layout;
    SCSI_ADDRESS addr;
    ULONG bytes, gen, current, i, missing = 0;
    int valid;
    BOOLEAN eligible = FALSE, placeholderSeen = FALSE;
    NTSTATUS st;

    RdcuClUtSet(&addr, 0, sizeof(addr));
    st = NtDiskControl(File, Disk, IOCTL_SCSI_GET_ADDRESS, &addr, sizeof(addr), &bytes, NULL);
    valid = NT_SUCCESS(st) && bytes == sizeof(addr) && addr.Length == sizeof(addr);
    if (!valid || addr.PortNumber != NtPortNumber || addr.PathId != 0 || addr.Lun != 0 ||
        addr.TargetId >= UsbScsiSlotCount) {
        RdcuClUtLog(valid && addr.PortNumber != NtPortNumber ? RDCUCL_UT_INFO : RDCUCL_UT_ERR,
                    "rdcumsnp: Harddisk%u SCSI address rejected (%08lx), bytes %u length %u port %u (ours %u) path %u target %u lun %u\n",
                    (unsigned)N, (unsigned long)st, (unsigned)bytes, (unsigned)addr.Length,
                    (unsigned)addr.PortNumber, (unsigned)NtPortNumber, (unsigned)addr.PathId,
                    (unsigned)addr.TargetId, (unsigned)addr.Lun);
        return;
    }
    if (NtDiskTarget[N] != addr.TargetId + 1) {
        NtDiskTarget[N] = (UCHAR)(addr.TargetId + 1);
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: Harddisk%u is SCSI port %u target %u\n",
                    (unsigned)N, (unsigned)addr.PortNumber, (unsigned)addr.TargetId);
    }
    if (!NtSlotState(addr.TargetId, &gen, &placeholderSeen)) {
        return;
    }
    if (placeholderSeen) {
        UNICODE_STRING owner;

        RtlInitUnicodeString(&owner, L"\\Driver\\Disk");
        placeholderSeen = RtlEqualUnicodeString(&File->DeviceObject->DriverObject->DriverName, &owner, TRUE);
    }
    if (placeholderSeen || NtScsidisk31) {
        DISK_GEOMETRY geometry;

        /* Disk rereads capacity for removable media on this control. Its
           cached geometry from the placeholder can bound the layout read.
           NT 3.1 Scsidisk also drops its geometry on a media change and
           answers the layout of a replugged stick with STATUS_INVALID_PARAMETER
           (C000000D, no bytes) until this control has read the capacity again. */
        st = NtDiskControl(File, Disk, IOCTL_DISK_GET_DRIVE_GEOMETRY,
                           &geometry, sizeof(geometry), &bytes, NULL);
        if (!NT_SUCCESS(st) || bytes != sizeof(geometry)) {
            RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: cannot refresh Harddisk%u geometry (%x), bytes %u\n",
                        (unsigned)N, (unsigned)st, (unsigned)bytes);
            if (placeholderSeen) {
                return;
            }
        }
        if (!NtSlotMedium(addr.TargetId, &current) || current != gen) {
            return;
        }
    }
    layout = (PDRIVE_LAYOUT_INFORMATION)ExAllocatePoolWithTag(NonPagedPool, NT_LAYOUT_SIZE, NT_TAG);
    if (layout == NULL) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: cannot allocate Harddisk%u partition layout\n", (unsigned)N);
        return;
    }
    st = NtDiskControl(File, Disk, IOCTL_DISK_GET_DRIVE_LAYOUT, layout, NT_LAYOUT_SIZE, &bytes, NULL);
    if (NT_SUCCESS(st) && NtValidLayout(layout, bytes)) {
        if (NtWholeDisk(layout)) {
            RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: Harddisk%u has no partition table, trying Partition0\n",
                        (unsigned)N);
            NtLinkPartition(N, 0, addr.TargetId, gen, File->DeviceObject->DriverObject);
        } else {
            for (i = 0; i < layout->PartitionCount; i++) {
                PPARTITION_INFORMATION part = &layout->PartitionEntry[i];

                if (NtLetterType(part)) {
                    if (part->PartitionNumber == 0 && part->StartingOffset.QuadPart > 0 &&
                        part->PartitionLength.QuadPart > 0) {
                        missing++;
                    } else if (part->PartitionNumber != 0 && part->PartitionNumber <= layout->PartitionCount) {
                        eligible = TRUE;
                        NtLinkPartition(N, part->PartitionNumber, addr.TargetId, gen, File->DeviceObject->DriverObject);
                    }
                }
            }
            if (missing != 0 && NtRefreshLetters(N, File->DeviceObject->DriverObject, addr.TargetId, gen, layout, missing)) {
                eligible = TRUE;
            }
            if (!eligible) {
                RdcuClUtLog(RDCUCL_UT_ERR, missing != 0 ?
                            "rdcumsnp: Harddisk%u has unnumbered extents with no matching partition device\n" :
                            "rdcumsnp: Harddisk%u has no recognized partition\n", (unsigned)N);
            }
        }
    } else {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: cannot read Harddisk%u partition layout (%x), bytes %u\n",
                    (unsigned)N, (unsigned)st, (unsigned)bytes);
    }
    ExFreePool(layout);
}

/* Mark only names known to be absent before this pass, and keep them
   eligible on subsequent passes in case Disk reuses its device on replug. */
static PFILE_OBJECT NtFindClassDisk(PDEVICE_OBJECT *Disk, UCHAR *Vacant, const char *After)
{
    PFILE_OBJECT file = NULL, probe;
    PDEVICE_OBJECT other;
    NTSTATUS st;
    ULONG n;

    for (n = 0; n < NT_DISKS_MAX; n++) {
        st = NtOpenPartition(n, 0, &probe, &other);
        if (NT_SUCCESS(st)) {
            /* The device used for dispatch may be a filter above this owner. */
            PUNICODE_STRING owner = &probe->DeviceObject->DriverObject->DriverName;
            BOOLEAN classDisk = NtIsClassDisk(owner);

            if (classDisk && Vacant[n] && After != NULL) {
                NtLateDisks[n] = TRUE;
                Vacant[n] = FALSE;
                RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: Harddisk%u Partition0 appeared after %s\n",
                            (unsigned)n, After);
            }
            if (file == NULL && classDisk) {
                file = probe;
                *Disk = other;
            } else {
                if (!classDisk && !NtSkipLogged[n]) {
                    char name[128];
                    const char *tail = NtNarrowName(owner, name, sizeof(name));

                    NtSkipLogged[n] = TRUE;
                    RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: Harddisk%u Partition0 skipped, owner %s%s\n",
                                (unsigned)n, name[0] ? name : "(unnamed)", tail);
                }
                ObDereferenceObject(probe);
            }
        } else if (st == STATUS_OBJECT_NAME_NOT_FOUND || st == STATUS_OBJECT_PATH_NOT_FOUND) {
            Vacant[n] = TRUE;
            NtLateDisks[n] = FALSE;
        }
    }
    return file;
}

static void NtSetHiveWait(void)
{
    ULONG now = RdcuClClockMs();

    NtGateTake(NULL);
    if (!NtHiveWait) {
        NtHiveWait = TRUE;
        NtHiveWaitSlow = FALSE;
        NtHiveWaitStart = now;
        RdcuClUtLog(RDCUCL_UT_INFO,
                    "rdcumsnp: Software hive not loaded; storage class load retried every 2 s for the first 120 s\n");
    }
    NtHiveWaitNext = now + (NtHiveWaitSlow ? NT_HIVE_SLOW_RETRY_MS : NT_HIVE_RETRY_MS);
    NtGateGive();
}

static void NtEndHiveWait(BOOLEAN NoUnit)
{
    NtGateTake(NULL);
    if (NtHiveWait && NoUnit) {
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: storage class load wait cancelled, no disk or CD drive present\n");
    }
    NtHiveWait = FALSE;
    NtGateGive();
}

/* The disk work of a pass: TRUE when it needs the Software hive, which is
   not loaded yet. */
static BOOLEAN NtRescanDisk(ULONG Work)
{
    PFILE_OBJECT file;
    PDEVICE_OBJECT disk;
    NTSTATUS st;
    ULONG n, bytes;
    UCHAR initiallyVacant[NT_DISKS_MAX];
    UCHAR *vacant = initiallyVacant;
    BOOLEAN dispatched, hiveMissing = FALSE;
    const NT_CLASS_SERVICE *service = NULL;

    if (!NtScanReadyNow()) {
        return FALSE;
    }
    if (NtDiskAlias.Loaded != 0) {
        vacant = NtAliasVacant;
        file = NtFindClassDisk(&disk, vacant, "retained disk class lookup");
    } else {
        RdcuClUtSet(vacant, 0, sizeof(initiallyVacant));
        file = NtFindClassDisk(&disk, vacant, NULL);
    }
    if (file == NULL && NtDiskAlias.Loaded == 0) {
        if (NtFirstScanError(NtScanNoDisk)) {
            RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: no SCSI class disk to rescan\n");
        }
        if (!(Work & NtScanLoad)) {
            return FALSE;
        }
        st = NtLoadDiskClass(&service, &hiveMissing);
        if (!(st == STATUS_SUCCESS || st == STATUS_IMAGE_ALREADY_LOADED)) {
            return hiveMissing;
        }
        file = NtFindClassDisk(&disk, vacant, "disk class load");
        if (file == NULL && st == STATUS_IMAGE_ALREADY_LOADED) {
            RdcuClUtLog(RDCUCL_UT_ERR,
                        "rdcumsnp: disk class image already loaded without a SCSI class disk\n");
            if (NtLoadClassAlias(service) == STATUS_SUCCESS) {
                RdcuClUtCopy(NtAliasVacant, vacant, sizeof(NtAliasVacant));
                vacant = NtAliasVacant;
            }
            file = NtFindClassDisk(&disk, vacant, "disk class load");
        }
        if (file != NULL) {
            RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: SCSI class disk found after disk class load\n");
        } else if (NtDiskAlias.Loaded == 0) {
            RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: no SCSI class disk after disk class load\n");
        }
    } else if (file != NULL && !NtVersionKnown) {
        (void)NtReadDiskClassVersion(&service, &hiveMissing);
    }
    if (file == NULL) {
        if (NtDiskAlias.Loaded != 0 && NtFirstScanError(NtScanAliasNoDisk)) {
            RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: disk alias loaded, waiting for a class disk\n");
        }
        return hiveMissing;
    }
    /* A pull during the lookup may have removed every real disk unit. */
    if (!NtScanReadyNow()) {
        ObDereferenceObject(file);
        return FALSE;
    }
    st = NtDiskControl(file, disk, IOCTL_DISK_FIND_NEW_DEVICES, NULL, 0, &bytes, &dispatched);
    ObDereferenceObject(file);
    if (dispatched) {
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: disk rescan issued for SCSI port %u, status %08lx\n",
                    (unsigned)NtPortNumber, (unsigned long)st);
    } else if (NtFirstScanError(NtScanNoIrp)) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: cannot allocate the disk rescan request\n");
    }
    if (NT_SUCCESS(st)) {
        file = NtFindClassDisk(&disk, vacant, "disk rescan");
        if (file != NULL) {
            ObDereferenceObject(file);
        }
    }
    if (hiveMissing) {
        return TRUE;
    }
    for (n = 0; n < NT_DISKS_MAX; n++) {
        if (NtLateDisks[n] && NT_SUCCESS(NtOpenPartition(n, 0, &file, &disk))) {
            if (NtIsClassDisk(&file->DeviceObject->DriverObject->DriverName)) {
                NtReadLetters(n, file, disk);
            }
            ObDereferenceObject(file);
        }
    }
    return FALSE;
}

/* ------------------------------------------------------------------ */
/* The CD class loaded late (record 0029, section 11.3; task 5.11)      */
/* ------------------------------------------------------------------ */

/* The CD classes name each device \Device\CdRom<n>, n the configuration's
   CD-ROM count, and raise the count only once the device is made, so the
   names in use run from CdRom0 with no gap; the lookup ends at the first
   name not found, and at NT_CDROMS_MAX. */

static BOOLEAN NtIsCdClass(PUNICODE_STRING Owner)
{
    UNICODE_STRING name;
    ULONG i;

    if (Owner->Buffer == NULL) {
        return FALSE;
    }
    RtlInitUnicodeString(&name, NtCdromService.Owner);
    if (RtlEqualUnicodeString(Owner, &name, TRUE)) {
        return TRUE;
    }
    RtlInitUnicodeString(&name, NtScsicdrmService.Owner);
    if (RtlEqualUnicodeString(Owner, &name, TRUE)) {
        return TRUE;
    }
    for (i = 0; i < NtCdAlias.Loaded && i < NT_ALIASES_MAX; i++) {
        RtlInitUnicodeString(&name, NtCdAlias.Owner[i]);
        if (RtlEqualUnicodeString(Owner, &name, TRUE)) {
            return TRUE;
        }
    }
    return FALSE;
}

/* A letter for CdRomN, which serves Slot: none when one is already held
   for it; made while the slot holds the drive; released when the drive
   leaves the slot (NtCleanLetters), kept over an eject or a new medium. */
static void NtLinkCd(ULONG N, ULONG Slot)
{
    WCHAR path[32];
    UNICODE_STRING target;
    NT_LETTER record;
    ULONG i;

    if (NtLinkRoutines.Create == NULL) {
        return;
    }
    for (i = 0; i < NT_LETTERS; i++) {
        if (NtLetters[i].Object != NULL && NtLetters[i].Cd && NtLetters[i].Disk == N) {
            return;
        }
    }
    RdcuClUtSet(&record, 0, sizeof(record));
    record.Disk = N;
    record.Slot = Slot;
    record.Cd = TRUE;
    MakeName(path, L"\\Device\\CdRom", N);
    RtlInitUnicodeString(&target, path);
    i = NtMakeLetter(&target, &record);
    if (i < NT_LETTERS) {
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: DOS letter %c: assigned to CdRom%u\n",
                    (unsigned)('C' + i), (unsigned)N);
    } else if (i == NT_LETTER_NONE) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: no free DOS letter for CdRom%u\n", (unsigned)N);
    }
}

/* The CD class devices on this port: each asked for its SCSI address,
   one at this port's path 0, LUN 0 and a slot's target serving that slot.
   One made by a load of ours (a number from Late on, kept in NtCdLate) is
   lettered while the slot holds a CD drive; the system letters those its
   own start of the class made. Served is filled and Count takes the names
   in use; TRUE when a slot in Present has no device. */
static BOOLEAN NtFindCdDevices(const UCHAR *Present, UCHAR *Served, ULONG Late, ULONG *Count)
{
    WCHAR path[32];
    UNICODE_STRING name;
    PFILE_OBJECT file;
    PDEVICE_OBJECT device, cd;
    SCSI_ADDRESS addr;
    ULONG n, i, bytes;
    BOOLEAN missing = FALSE;
    NTSTATUS st;

    RdcuClUtSet(Served, 0, SCSI_MAX_SLOTS);
    for (n = 0; n < NT_CDROMS_MAX; n++) {
        MakeName(path, L"\\Device\\CdRom", n);
        RtlInitUnicodeString(&name, path);
        st = IoGetDeviceObjectPointer(&name, FILE_READ_ATTRIBUTES, &file, &device);
        if (st == STATUS_OBJECT_NAME_NOT_FOUND || st == STATUS_OBJECT_PATH_NOT_FOUND) {
            break;
        }
        if (!NT_SUCCESS(st)) {
            RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: CdRom%u open status %08lx\n", (unsigned)n, (unsigned long)st);
            continue;
        }
        cd = file->DeviceObject;
        if (!NtIsCdClass(&cd->DriverObject->DriverName)) {
            ObDereferenceObject(file);
            continue;
        }
        if (n >= Late) {
            NtCdLate[n] = TRUE;
        }
        /* A mounted volume can answer the open; the address is the class device's. */
        if (device->DeviceType == FILE_DEVICE_CD_ROM_FILE_SYSTEM) {
            device = cd;
        }
        RdcuClUtSet(&addr, 0, sizeof(addr));
        st = NtDiskControl(file, device, IOCTL_SCSI_GET_ADDRESS, &addr, sizeof(addr), &bytes, NULL);
        if (!NT_SUCCESS(st) || bytes != sizeof(addr) || addr.Length != sizeof(addr)) {
            RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: CdRom%u SCSI address unreadable (%08lx), bytes %u length %u\n",
                        (unsigned)n, (unsigned long)st, (unsigned)bytes, (unsigned)addr.Length);
        } else if (addr.PortNumber == NtPortNumber && addr.PathId == 0 && addr.Lun == 0 &&
                   addr.TargetId < UsbScsiSlotCount) {
            i = addr.TargetId;
            Served[i] = TRUE;
            if (NtCdServed[i] != n + 1) {
                NtCdServed[i] = (UCHAR)(n + 1);
                RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: CdRom%u serves slot %u (SCSI port %u target %u)\n",
                            (unsigned)n, (unsigned)i, (unsigned)addr.PortNumber, (unsigned)addr.TargetId);
            }
            if (Present[i] && NtCdLate[n]) {
                NtLinkCd(n, i);
            }
        }
        ObDereferenceObject(file);
    }
    *Count = n;
    for (i = 0; i < UsbScsiSlotCount; i++) {
        if (Present[i] && !Served[i]) {
            missing = TRUE;
        }
    }
    return missing;
}

/* The CD file system, for the first CD device of the boot when a load of
   the side's made it. The system's recognizer (Cdfs_Rec on NT 3.1, Fs_Rec
   later) starts with the system and registers for CD volumes only when the
   configuration counts a CD drive then; without it nothing loads Cdfs and
   the drive's letter leads to no volume. The recognizer loads the service
   whatever its Start value, 4 as installed, and so does this (record 0029,
   section 11.3). */
#define NT_CDFS_TYPE 2UL                /* a file system driver */

static void NtLoadCdfs(void)
{
    UNICODE_STRING key;
    ULONG type = 0;
    NTSTATUS st;

    RtlInitUnicodeString(&key, L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Cdfs");
    st = NtClassServiceValue(&key, L"Type", &type);
    if (NT_SUCCESS(st) && type != NT_CDFS_TYPE) {
        st = STATUS_INVALID_PARAMETER;
    }
    if (NT_SUCCESS(st)) {
        st = ZwLoadDriver(&key);
    }
    if (st == STATUS_IMAGE_ALREADY_LOADED || st == STATUS_SUCCESS) {
        NtCdfsWanted = FALSE;
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: CD file system load status %08lx\n", (unsigned long)st);
    } else {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: CD file system not loaded (%08lx)\n", (unsigned long)st);
    }
}

/* A CD drive in a slot no CD class device serves: the CD class of the
   installed version loaded as its service stands, and, when its image is
   already loaded (running for another drive, or left by a load that found
   none), a CD alias (record 0029, section 11.3; record 0098). TRUE when
   it needs the Software hive, which is not loaded yet. */
static BOOLEAN NtRescanCd(void)
{
    UCHAR present[SCSI_MAX_SLOTS], served[SCSI_MAX_SLOTS];
    const NT_CLASS_SERVICE *disk = NULL, *service;
    BOOLEAN hiveMissing = FALSE;
    NTSTATUS st;
    ULONG i, count;
    BOOLEAN first, unserved;

    if (!NtSlotsOfType(5, present)) {
        return FALSE;
    }
    unserved = NtFindCdDevices(present, served, NT_CDROMS_MAX, &count);
    /* a load that failed on an earlier pass, whichever drive arrived now */
    if (NtCdfsWanted) {
        NtLoadCdfs();
    }
    if (!unserved) {
        return FALSE;
    }
    first = (BOOLEAN)(count == 0);
    st = NtReadDiskClassVersion(&disk, &hiveMissing);
    if (!NT_SUCCESS(st)) {
        return hiveMissing;
    }
    service = disk == &NtDiskService ? &NtCdromService : &NtScsicdrmService;
    st = NtLoadClassService(service);
    if (st != STATUS_SUCCESS && st != STATUS_IMAGE_ALREADY_LOADED) {
        return FALSE;
    }
    /* the file system before the letter that leads to it */
    if (st == STATUS_SUCCESS && first) {
        NtCdfsWanted = TRUE;
        NtLoadCdfs();
    }
    /* Only a load that succeeded made the devices it is followed by. The
       drive may leave during a load: its device is found and noted all the
       same, for the next drive in its slot. */
    (void)NtSlotsOfType(5, present);
    if (NtFindCdDevices(present, served, st == STATUS_SUCCESS ? count : NT_CDROMS_MAX, &count) &&
        st == STATUS_IMAGE_ALREADY_LOADED) {
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: CD class image already loaded, a CD drive unserved\n");
        if (NtLoadClassAlias(service) == STATUS_SUCCESS) {
            if (first) {
                NtCdfsWanted = TRUE;
                NtLoadCdfs();
            }
            (void)NtSlotsOfType(5, present);
            (void)NtFindCdDevices(present, served, count, &count);
        }
    }
    for (i = 0; i < UsbScsiSlotCount; i++) {
        if (present[i] && !served[i]) {
            RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: no CD class device for slot %u\n", (unsigned)i);
        }
    }
    return FALSE;
}

static void NtRescan(ULONG Work)
{
    BOOLEAN waiting, missing = FALSE;

    /* A removal can queue only letter cleanup and still end the wait. */
    if (!NtScanReadyNow() && !NtCdReadyNow()) {
        NtEndHiveWait(TRUE);
        return;
    }
    /* One wait serves both classes: a pass during it does the work of both,
       and it goes on only while one of them still needs the hive. */
    NtGateTake(NULL);
    waiting = NtHiveWait;
    NtGateGive();
    if (waiting && Work != 0) {
        Work |= NtScanDisk | NtScanLoad | NtScanCd;
    }
    if (Work & NtScanDisk) {
        missing = NtRescanDisk(Work);
    }
    if ((Work & NtScanCd) && NtRescanCd()) {
        missing = TRUE;
    }
    if (missing) {
        NtSetHiveWait();
    } else if (waiting && Work != 0) {
        NtEndHiveWait((BOOLEAN)(!NtScanReadyNow() && !NtCdReadyNow()));
    }
}

static void NtFinishRescan(void)
{
    NtGateTake(NULL);
    if (NtScan == NtScanRunningAgain) {
        NtScan = NtScanQueued;
        (void)KeSetEvent(&NtWake, IO_NO_INCREMENT, FALSE);
    } else {
        NtScan = NtScanReady;
    }
    NtGateGive();
}

static VOID NtScanThread(PVOID Context)
{
    ULONG work = (ULONG)(ULONG_PTR)Context;

    if ((work & (NtScanDisk | NtScanCd)) && NtLinkRoutines.Create == NULL &&
        !RdcuMsNtLinkRoutines(&NtLinkRoutines) && !NtLinkDiscoveryLogged) {
        NtLinkDiscoveryLogged = TRUE;
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: native DOS link routines unavailable\n");
    }
    NtCleanLetters();
    NtRescan(work);
    NtCleanLetters();
    NtFinishRescan();
    (void)PsTerminateSystemThread(STATUS_SUCCESS);
}

/* Disk can ask the slot executor for I/O. Keep both that executor and
   shared system workers free while the request waits for completion. */
static void NtStartRescan(ULONG Work)
{
    HANDLE h;
    NTSTATUS st;

    st = PsCreateSystemThread(&h, 0, NULL, NULL, NULL, NtScanThread, (PVOID)(ULONG_PTR)Work);
    if (!NT_SUCCESS(st)) {
        if (NtFirstScanError(NtScanNoThread)) {
            RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: cannot start the disk rescan thread (%x)\n", (unsigned)st);
        }
        NtFinishRescan();
        return;
    }
    (void)ZwClose(h);
}

/* \Device\ScsiPortN, N the first number no device has (question 657),
   and \DosDevices\ScsiN: for it, as WINUSB 1.4 makes them. */
static NTSTATUS NtPortCreate(PDRIVER_OBJECT Drv)
{
    WCHAR name[64];
    UNICODE_STRING uname;
    NTSTATUS st = STATUS_OBJECT_NAME_COLLISION;
    ULONG n;
    ULONG len;

    for (n = 0; n < NT_PORTS_MAX && st == STATUS_OBJECT_NAME_COLLISION; n++) {
        MakeName(name, L"\\Device\\ScsiPort", n);
        RtlInitUnicodeString(&uname, name);
        st = IoCreateDevice(Drv, 0, &uname, FILE_DEVICE_CONTROLLER, 0, FALSE, &NtPort);
        if (NT_SUCCESS(st)) {
            NtPortNumber = n;
        }
    }
    if (!NT_SUCCESS(st)) {
        NtPort = NULL;
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: cannot create a SCSI port device (%x)\n", (unsigned)st);
        return st;
    }
    NtPort->Flags |= DO_DIRECT_IO;
    NtPort->AlignmentRequirement = FILE_WORD_ALIGNMENT;

#if defined(RDCUMS_READ_ONLY_PROBE)
    MakeName(NtLink, L"\\DosDevices\\RdcMsProbe", 0);
#else
    MakeName(NtLink, L"\\DosDevices\\Scsi", NtPortNumber);
#endif
    len = 0;
    while (NtLink[len]) {
        len++;
    }
    NtLink[len++] = L':';
    NtLink[len] = 0;
    RtlInitUnicodeString(&NtLinkName, NtLink);
    NtLinked = (BOOLEAN)NT_SUCCESS(IoCreateSymbolicLink(&NtLinkName, &uname));

    Caps.Length = sizeof(Caps);
    Caps.MaximumTransferLength = 0x100000;
    Caps.MaximumPhysicalPages = 0x100000 / PAGE_SIZE + 1;
    Caps.SupportedAsynchronousEvents = 0;
    Caps.AlignmentMask = 1;
    Caps.TaggedQueuing = FALSE;
    Caps.AdapterScansDown = FALSE;
    Caps.AdapterUsesPio = TRUE;

    NtPort->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

/* ------------------------------------------------------------------ */
/* Media change: the class driver device objects (disk partitions) that  */
/* talked to a slot are remembered; when the medium goes away or comes   */
/* back every mounted one gets DO_VERIFY_VOLUME, so the file system      */
/* re-verifies the volume (same stick: carries on; another stick or no   */
/* stick: the old volume is dismounted) instead of serving its cache or  */
/* reading the new medium through stale FAT/MFT data.                    */
/* ------------------------------------------------------------------ */
#define NT_CLASS_DEVS   26              /* partition 0 and up to 24 partitions (MaxPartitions) */

typedef struct _CLASS_DEV {
    PDEVICE_OBJECT Dev;
    PDRIVER_OBJECT Drv;
} CLASS_DEV;

static CLASS_DEV ClassDevs[SCSI_MAX_SLOTS][NT_CLASS_DEVS];
static KSPIN_LOCK ClassLock;

static void NoteClassDevice(ULONG Slot, PIRP Irp)
{
    PIO_STACK_LOCATION up;
    PDEVICE_OBJECT d;
    KIRQL irql;
    int i, free = -1;

    if (Slot >= SCSI_MAX_SLOTS || Irp->CurrentLocation >= Irp->StackCount) {
        return;
    }
    up = IoGetCurrentIrpStackLocation(Irp) + 1;
    d = up->DeviceObject;
    if (d == NULL || d == NtPort || (d->DeviceType != FILE_DEVICE_DISK && d->DeviceType != FILE_DEVICE_CD_ROM) ||
        d->DriverObject == NULL) {
        return;
    }
    KeAcquireSpinLock(&ClassLock, &irql);
    for (i = 0; i < NT_CLASS_DEVS; i++) {
        if (ClassDevs[Slot][i].Dev == d) {
            free = -2;
            break;
        }
        if (ClassDevs[Slot][i].Dev == NULL && free == -1) {
            free = i;
        }
    }
    if (free >= 0) {
        ClassDevs[Slot][free].Dev = d;
        ClassDevs[Slot][free].Drv = d->DriverObject;
    }
    KeReleaseSpinLock(&ClassLock, irql);
}

/* the device object still exists: it is on its driver's list */
static BOOLEAN ClassDevAlive(CLASS_DEV *c)
{
    PDEVICE_OBJECT d;

    for (d = c->Drv->DeviceObject; d != NULL; d = d->NextDevice) {
        if (d == c->Dev) {
            return TRUE;
        }
    }
    return FALSE;
}

void OsScsiMediaChange(int Slot)
{
    KIRQL irql;
    int i, n = 0;

    if (Slot < 0 || Slot >= SCSI_MAX_SLOTS || !NtBegun) {
        return;
    }
    KeAcquireSpinLock(&ClassLock, &irql);
    for (i = 0; i < NT_CLASS_DEVS; i++) {
        CLASS_DEV *c = &ClassDevs[Slot][i];
        if (c->Dev == NULL) {
            continue;
        }
        if (!ClassDevAlive(c)) {
            c->Dev = NULL;
            continue;
        }
        if (c->Dev->Vpb != NULL && (c->Dev->Vpb->Flags & VPB_MOUNTED)) {
            c->Dev->Flags |= DO_VERIFY_VOLUME;
            n++;
        }
    }
    KeReleaseSpinLock(&ClassLock, irql);
    if (n != 0) {
        RdcuClUtLog(RDCUCL_UT_INFO, "slot %d: medium changed, %d mounted volume(s) marked for verification\n", Slot, n);
    }
}

/* ------------------------------------------------------------------ */
/* SRBs                                                               */
/* ------------------------------------------------------------------ */

/* A request of the slot layer's, with what it was made of. */
typedef struct _NT_SREQ {
    SCSI_REQ                Req;
    PIRP                    Irp;
    PSCSI_REQUEST_BLOCK     Srb;
    PKEVENT                 Event;          /* a waiter's: set at the completion, nothing else done */
    RDCUMS_FS_SRB           Fs;
    RDCUMS_FS_PLAN          Plan;
} NT_SREQ;

static NTSTATUS SrbToStatus(UCHAR SrbStatus)
{
    switch (SrbStatus & 0x3F) {
    case SRB_STATUS_SUCCESS:
    case SRB_STATUS_DATA_OVERRUN:
        return STATUS_SUCCESS;
    case SRB_STATUS_SELECTION_TIMEOUT:
    case SRB_STATUS_NO_DEVICE:
        return STATUS_DEVICE_DOES_NOT_EXIST;
    case SRB_STATUS_INVALID_REQUEST:
        return STATUS_INVALID_DEVICE_REQUEST;
    default:
        return STATUS_IO_DEVICE_ERROR;
    }
}

/* failed or short commands of the disk driver and file systems go to the log:
   what the disk saw is the first thing to know when a medium cannot be read.
   No medium (02/3A) and the media change note (06/28) are normal and left
   out. */
static ULONG LoggedFailures;

static void LogFailure(PSCSI_REQUEST_BLOCK Srb, SCSI_REQ *Req)
{
    UCHAR op = Srb->Cdb[0], key = 0, asc = 0, ascq = 0;
    ULONG lba = 0, cnt = 0;
    BOOLEAN failed = (BOOLEAN)((Req->SrbStatus & 0x3F) != SRB_STATUS_SUCCESS);
    BOOLEAN shortRw = (BOOLEAN)(!failed && (op == 0x28 || op == 0x2A || op == 0x88 || op == 0x8A || op == 0xA8 ||
                                            op == 0xAA) && Req->Transferred < Req->DataLength);

    if ((!failed && !shortRw) || LoggedFailures >= 200) {
        return;
    }
    if ((Req->SrbStatus & SRB_STATUS_AUTOSENSE_VALID) && Req->SenseLength >= 14) {
        key = (UCHAR)(Req->Sense[2] & 0x0F);
        asc = Req->Sense[12];
        ascq = Req->Sense[13];
    }
    if ((key == 0x02 && asc == 0x3A) || (key == 0x06 && asc == 0x28) || op == 0x00) {
        return;
    }
    if (op == 0x28 || op == 0x2A) {
        lba = ((ULONG)Srb->Cdb[2] << 24) | ((ULONG)Srb->Cdb[3] << 16) | ((ULONG)Srb->Cdb[4] << 8) | Srb->Cdb[5];
        cnt = ((ULONG)Srb->Cdb[7] << 8) | Srb->Cdb[8];
    } else if (op == 0x88 || op == 0x8A) {
        lba = ((ULONG)Srb->Cdb[6] << 24) | ((ULONG)Srb->Cdb[7] << 16) | ((ULONG)Srb->Cdb[8] << 8) | Srb->Cdb[9];
        cnt = ((ULONG)Srb->Cdb[12] << 8) | Srb->Cdb[13];
    }
    LoggedFailures++;
    RdcuClUtLog(RDCUCL_UT_INFO, "disk %u: command %02x lba %u count %u (%u bytes) %s: srb %02x scsi %02x sense %x/%02x/%02x, %u bytes done\n",
                (unsigned)Srb->TargetId, (unsigned)op, (unsigned)lba, (unsigned)cnt, (unsigned)Req->DataLength,
                failed ? "failed" : "short", (unsigned)Req->SrbStatus, (unsigned)Req->ScsiStatus, (unsigned)key,
                (unsigned)asc, (unsigned)ascq, (unsigned)Req->Transferred);
}

/* The slot layer's completion, on the side's thread (PASSIVE_LEVEL): the
   answer through the SRB part (question 660), the sense copied as far as
   the SRB's buffer, the IRP completed. A waiter's request is only
   signalled. */
static void SrbDone(SCSI_REQ *Req)
{
    NT_SREQ *r = (NT_SREQ *)Req;
    PSCSI_REQUEST_BLOCK srb = r->Srb;
    PIRP irp = r->Irp;
    RDCUMS_FS_ANSWER a;

    if (r->Event != NULL) {
        (void)KeSetEvent(r->Event, IO_NO_INCREMENT, FALSE);
        return;
    }
    RdcuMsFsAnswer(&r->Fs, &r->Plan, Req->SrbStatus, Req->ScsiStatus, Req->SenseLength, Req->Transferred, 0, &a);
    if (Req->Internal == 2) {
        if (a.SrbStatus != SRB_STATUS_SUCCESS) {
            ULONG level = (a.SrbStatus == SRB_STATUS_SELECTION_TIMEOUT ||
                           a.SrbStatus == SRB_STATUS_NO_DEVICE) ? RDCUCL_UT_INFO : RDCUCL_UT_ERR;

            RdcuClUtLog(level, "rdcumsnp: disk %u cache flush failed for SRB function %02x, status %02x\n",
                        (unsigned)Req->Target, (unsigned)srb->Function, (unsigned)a.SrbStatus);
        }
    } else {
        LogFailure(srb, Req);
    }
    srb->SrbStatus = a.SrbStatus;
    srb->ScsiStatus = a.ScsiStatus;
    srb->DataTransferLength = a.DataTransferLength;
    if (a.SenseCopy != 0) {
        RdcuClUtCopy(srb->SenseInfoBuffer, Req->Sense, a.SenseCopy);
    }
    srb->SenseInfoBufferLength = a.SenseInfoBufferLength;
    irp->IoStatus.Status = SrbToStatus(srb->SrbStatus);
    irp->IoStatus.Information = (r->Plan.Direction != RDCUMS_FS_DIR_NONE) ? a.DataTransferLength : 0;
    ExFreePool(r);
    IoCompleteRequest(irp, IO_DISK_INCREMENT);
}

static NTSTATUS CompleteSrb(PIRP Irp, PSCSI_REQUEST_BLOCK Srb, UCHAR SrbStatus, NTSTATUS Status)
{
    Srb->SrbStatus = SrbStatus;
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

#define NT_DATA_OK      0
#define NT_DATA_NOMEM   1   /* the MDL could not be mapped */
#define NT_DATA_BAD     2   /* no address, or data outside its MDL */

/* The SRB's data's system address: in the IRP's MDL where it has one, the
   SRB's own address otherwise (WINUSB 1.4's SrbData); data that does not
   lie inside the MDL is refused, as its SrbPages refused a page list. */
static int SrbData(PIRP Irp, PSCSI_REQUEST_BLOCK Srb, void **Out)
{
    PMDL mdl = Irp->MdlAddress;
    UCHAR *sys;
    UCHAR *base;
    ULONG ofs;

    *Out = NULL;
    if (mdl != NULL) {
        base = (UCHAR *)MmGetMdlVirtualAddress(mdl);
        if ((UCHAR *)Srb->DataBuffer < base) {
            return NT_DATA_BAD;
        }
        ofs = (ULONG)((UCHAR *)Srb->DataBuffer - base);
        if (ofs > MmGetMdlByteCount(mdl) || Srb->DataTransferLength > MmGetMdlByteCount(mdl) - ofs) {
            return NT_DATA_BAD;
        }
        sys = (UCHAR *)MmGetSystemAddressForMdl(mdl);
        if (sys == NULL) {
            return NT_DATA_NOMEM;
        }
        *Out = sys + ofs;
        return NT_DATA_OK;
    }
    if (Srb->DataBuffer == NULL) {
        return NT_DATA_BAD;
    }
    *Out = Srb->DataBuffer;
    return NT_DATA_OK;
}

static NTSTATUS QueueSrb(NT_SREQ *r, PIRP Irp, PSCSI_REQUEST_BLOCK Srb, ULONG Target, UCHAR Internal)
{
    r->Irp = Irp;
    r->Srb = Srb;
    r->Req.Target = (UCHAR)Target;
    r->Req.Lun = 0;
    r->Req.Internal = Internal;
    r->Req.Complete = SrbDone;
    Srb->SrbStatus = SRB_STATUS_PENDING;
    IoMarkIrpPending(Irp);
    UsbScsiQueue(&r->Req);
    return STATUS_PENDING;
}

#if !defined(RDCUMS_READ_ONLY_PROBE)
static NTSTATUS QueueCacheSrb(PIRP Irp, PSCSI_REQUEST_BLOCK Srb, ULONG Target)
{
    NT_SREQ *r = (NT_SREQ *)ExAllocatePoolWithTag(NonPagedPool, sizeof(NT_SREQ), NT_TAG);

    if (r == NULL) {
        return CompleteSrb(Irp, Srb, SRB_STATUS_ERROR, STATUS_INSUFFICIENT_RESOURCES);
    }
    RdcuClUtSet(r, 0, sizeof(*r));
    /* Use the same FIFO as writes, including writes arriving during shutdown. */
    return QueueSrb(r, Irp, Srb, Target, 2);
}
#endif

static NTSTATUS SrbForSlot(PDEVICE_OBJECT Dev, PIRP Irp, PSCSI_REQUEST_BLOCK srb, ULONG t)
{
    NT_SREQ *r;
    void *data = NULL;
    unsigned int plan;
    BOOLEAN busy;
    KIRQL irql;

    switch (srb->Function) {
    case SRB_FUNCTION_EXECUTE_SCSI:
        break;
    case SRB_FUNCTION_CLAIM_DEVICE:
    case SRB_FUNCTION_ATTACH_DEVICE:
        /* the look and the claim in one hold, so that of two claims at
           once one is answered busy */
        KeAcquireSpinLock(&ClaimLock, &irql);
        busy = (BOOLEAN)(Claimed[t] && srb->Function == SRB_FUNCTION_CLAIM_DEVICE);
        if (!busy) {
            Claimed[t] = TRUE;
        }
        KeReleaseSpinLock(&ClaimLock, irql);
        if (busy) {
            return CompleteSrb(Irp, srb, SRB_STATUS_BUSY, STATUS_DEVICE_BUSY);
        }
        srb->DataBuffer = Dev;
        return CompleteSrb(Irp, srb, SRB_STATUS_SUCCESS, STATUS_SUCCESS);
    case SRB_FUNCTION_RELEASE_DEVICE:
    case SRB_FUNCTION_REMOVE_DEVICE:
        KeAcquireSpinLock(&ClaimLock, &irql);
        Claimed[t] = FALSE;
        KeReleaseSpinLock(&ClaimLock, irql);
        return CompleteSrb(Irp, srb, SRB_STATUS_SUCCESS, STATUS_SUCCESS);
    case SRB_FUNCTION_SHUTDOWN:
    case SRB_FUNCTION_FLUSH:
#if !defined(RDCUMS_READ_ONLY_PROBE)
        return QueueCacheSrb(Irp, srb, t);
#endif
    case SRB_FUNCTION_RELEASE_QUEUE:
    case SRB_FUNCTION_FLUSH_QUEUE:
    case SRB_FUNCTION_ABORT_COMMAND:
    case SRB_FUNCTION_RESET_BUS:
    case SRB_FUNCTION_RESET_DEVICE:
    case SRB_FUNCTION_RELEASE_RECOVERY:
    case SRB_FUNCTION_TERMINATE_IO:
        return CompleteSrb(Irp, srb, SRB_STATUS_SUCCESS, STATUS_SUCCESS);
    default:
        return CompleteSrb(Irp, srb, SRB_STATUS_INVALID_REQUEST, STATUS_INVALID_DEVICE_REQUEST);
    }

    if (srb->DataTransferLength != 0) {
        int got = SrbData(Irp, srb, &data);
        if (got == NT_DATA_NOMEM) {
            return CompleteSrb(Irp, srb, SRB_STATUS_ERROR, STATUS_INSUFFICIENT_RESOURCES);
        }
    }
    r = (NT_SREQ *)ExAllocatePoolWithTag(NonPagedPool, sizeof(NT_SREQ), NT_TAG);
    if (r == NULL) {
        return CompleteSrb(Irp, srb, SRB_STATUS_ERROR, STATUS_INSUFFICIENT_RESOURCES);
    }
    RdcuClUtSet(r, 0, sizeof(*r));
    r->Fs.Function = srb->Function;
    r->Fs.CdbLength = srb->CdbLength;
    r->Fs.QueueAction = srb->QueueAction;
    r->Fs.SenseInfoBufferLength = srb->SenseInfoBufferLength;
    r->Fs.SrbFlags = srb->SrbFlags;
    r->Fs.DataTransferLength = srb->DataTransferLength;
    r->Fs.TimeOutValue = srb->TimeOutValue;
    r->Fs.Cdb = srb->Cdb;
    r->Fs.HasData = (data != NULL);
    r->Fs.HasSense = (srb->SenseInfoBuffer != NULL);
    /* no kind's direction function: data whose direction the flags do not
       say is refused (question 591) */
    plan = RdcuMsFsPlan(&r->Fs, NT_SENSE, NULL, &r->Plan);
    if (plan != RDCUMS_FS_GO) {
        ExFreePool(r);
        return CompleteSrb(Irp, srb, (UCHAR)plan, SrbToStatus((UCHAR)plan));
    }
    NoteClassDevice(t, Irp);
    r->Req.CdbLength = r->Plan.CdbLength;
    RdcuClUtCopy(r->Req.Cdb, r->Plan.Cdb, 16);
    r->Req.Direction = r->Plan.Direction;
    r->Req.DataLength = r->Plan.DataLength;
    r->Req.Data = (r->Plan.DataLength != 0) ? data : NULL;
    return QueueSrb(r, Irp, srb, t, 0);
}

static NTSTATUS NtScsiSrb(PDEVICE_OBJECT Dev, PIRP Irp)
{
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    PSCSI_REQUEST_BLOCK srb = sp->Parameters.Scsi.Srb;
    ULONG t;

    if (srb == NULL) {
        Irp->IoStatus.Status = STATUS_INVALID_PARAMETER;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_INVALID_PARAMETER;
    }
    t = srb->TargetId;
    if (srb->PathId != 0 || t >= UsbScsiSlotCount || srb->Lun != 0) {
        return CompleteSrb(Irp, srb, SRB_STATUS_SELECTION_TIMEOUT, STATUS_DEVICE_DOES_NOT_EXIST);
    }
    return SrbForSlot(Dev, Irp, srb, t);
}

/* ------------------------------------------------------------------ */
/* Device controls                                                    */
/* ------------------------------------------------------------------ */

/* A request of the slot layer's run and waited for: PASSIVE_LEVEL. */
static void RunAndWait(NT_SREQ *r)
{
    KEVENT ev;

    KeInitializeEvent(&ev, NotificationEvent, FALSE);
    r->Event = &ev;
    r->Req.Complete = SrbDone;
    UsbScsiQueue(&r->Req);
    (void)KeWaitForSingleObject(&ev, Executive, KernelMode, FALSE, NULL);
}

/* The raw disk PDOs and the volume work (record 0097). */
#define NT_FSCTL_LOCK_VOLUME     CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 6, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define NT_FSCTL_UNLOCK_VOLUME   CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 7, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define NT_FSCTL_DISMOUNT_VOLUME CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 8, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define NT_LOCK_TRIES 20

/* WD_DEV starts with an aligned Self pointer, so its low bit is clear. */
#define NT_CHILD_SIGNATURE 0x4B44734FUL

typedef struct NtVolume {
    HANDLE Handle;
    PFILE_OBJECT File;
    ULONG Disk;
    ULONG Part;
    unsigned Letter;
} NT_VOLUME;

typedef struct NtChild {
    ULONG Signature;
    struct NtChild *Next;
    PDEVICE_OBJECT Self;
    PVOID Fe;
    RDCUMS_UNIT *Unit;
    ULONG Slot;
    BOOLEAN Present;                   /* under NtChildLock */
    BOOLEAN Reported;
    BOOLEAN Queried;                   /* from here on, under NtEjectGate */
    unsigned VolumeCount;
    NT_VOLUME Volumes[NT_LAYOUT_PARTS];
} NT_CHILD;

static PDRIVER_OBJECT NtDriver;
static KSPIN_LOCK NtChildLock;
static NT_CHILD *NtChildren;
static ULONG NtChildNumber;
static KEVENT NtEjectGate, NtEjectReady, NtEjectDone;
static BOOLEAN NtEjectStarted;
static NT_CHILD *NtEjectChild;
static NT_CHILD *NtRemoving;          /* under NtChildLock */
static UCHAR NtEjectMinor;
static NTSTATUS NtEjectStatus;

static BOOLEAN NtChildPresent(NT_CHILD *Child)
{
    KIRQL irql;
    BOOLEAN present;

    KeAcquireSpinLock(&NtChildLock, &irql);
    present = Child->Present;
    KeReleaseSpinLock(&NtChildLock, irql);
    return present;
}

/* The queued request may reach the executor after the slot was reused. */
static BOOLEAN NtCanRemove(RDCUMS_UNIT *Unit)
{
    KIRQL irql;
    BOOLEAN allowed;

    KeAcquireSpinLock(&NtChildLock, &irql);
    allowed = (BOOLEAN)(NtRemoving == NULL ||
                        (NtRemoving->Unit == Unit && NtRemoving->Present));
    KeReleaseSpinLock(&NtChildLock, irql);
    return allowed;
}

static void NtMakeChild(PVOID Fe, RDCUMS_UNIT *Unit, ULONG Slot)
{
    WCHAR path[32];
    UNICODE_STRING name;
    PDEVICE_OBJECT pdo;
    NT_CHILD *child;
    KIRQL irql;
    NTSTATUS st;

    /* NtGate serializes creators across the check and allocation. */
    KeAcquireSpinLock(&NtChildLock, &irql);
    for (child = NtChildren; child != NULL; child = child->Next) {
        if (child->Fe == Fe && child->Unit == Unit && child->Present) {
            break;
        }
    }
    KeReleaseSpinLock(&NtChildLock, irql);
    if (child != NULL) {
        return;
    }

    /* The object name is unique across devices and replug. The PnP
       instance id below is the slot number. */
    MakeName(path, L"\\Device\\RdcuMsNtDisk", ++NtChildNumber);
    RtlInitUnicodeString(&name, path);
    /* Keep the raw PnP node out of the disk mount path. */
    st = IoCreateDevice(NtDriver, sizeof(*child), &name, FILE_DEVICE_MASS_STORAGE, 0, FALSE, &pdo);
    if (!NT_SUCCESS(st)) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: eject slot %u cannot create disk node (%x)\n",
                    (unsigned)Slot, (unsigned)st);
        return;
    }
    child = (NT_CHILD *)pdo->DeviceExtension;
    RdcuClUtSet(child, 0, sizeof(*child));
    child->Signature = NT_CHILD_SIGNATURE;
    child->Self = pdo;
    child->Fe = Fe;
    child->Unit = Unit;
    child->Slot = Slot;
    child->Present = TRUE;
    KeAcquireSpinLock(&NtChildLock, &irql);
    child->Next = NtChildren;
    NtChildren = child;
    pdo->Flags &= ~DO_DEVICE_INITIALIZING;
    KeReleaseSpinLock(&NtChildLock, irql);
    RdcuMsWdRescan(Fe);
}

static void NtDropChild(PVOID Fe, RDCUMS_UNIT *Unit)
{
    NT_CHILD **at, *child;
    PDEVICE_OBJECT pdo = NULL;
    KIRQL irql;
    BOOLEAN rescan = FALSE;

    KeAcquireSpinLock(&NtChildLock, &irql);
    for (at = &NtChildren; (child = *at) != NULL; at = &child->Next) {
        if (child->Fe == Fe && child->Unit == Unit && child->Present) {
            child->Present = FALSE;
            if (!child->Reported) {
                *at = child->Next;
                pdo = child->Self;
            } else {
                rescan = TRUE;
            }
            break;
        }
    }
    KeReleaseSpinLock(&NtChildLock, irql);
    /* The notice holds NtGate. Volume cleanup can issue I/O through the
       slot executor, so a reported child is cleaned up by remove or Gone. */
    if (pdo != NULL) {
        IoDeleteDevice(pdo);
    } else if (rescan) {
        RdcuMsWdRescan(Fe);
    }
}

static unsigned long NtChildRelations(PVOID Fe, PVOID *Pdos, unsigned long Max)
{
    NT_CHILD *child;
    unsigned long count = 0;
    KIRQL irql;

    KeAcquireSpinLock(&NtChildLock, &irql);
    for (child = NtChildren; child != NULL && count < Max; child = child->Next) {
        if (child->Fe == Fe && child->Present) {
            ObReferenceObject(child->Self);
            child->Reported = TRUE;
            Pdos[count++] = child->Self;
        }
    }
    KeReleaseSpinLock(&NtChildLock, irql);
    return count;
}

static NTSTATUS NtVolumeIrp(PFILE_OBJECT File, ULONG Code)
{
    PDEVICE_OBJECT device = IoGetRelatedDeviceObject(File);
    KEVENT completed;
    IO_STATUS_BLOCK ioStatus;
    PIRP irp;
    PIO_STACK_LOCATION next;
    NTSTATUS st;

    KeInitializeEvent(&completed, NotificationEvent, FALSE);
    if (Code == 0) {
        irp = IoBuildSynchronousFsdRequest(IRP_MJ_FLUSH_BUFFERS, device, NULL, 0, NULL, &completed, &ioStatus);
    } else {
        irp = IoBuildDeviceIoControlRequest(Code, device, NULL, 0, NULL, 0, FALSE, &completed, &ioStatus);
    }
    if (irp == NULL) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    next = IoGetNextIrpStackLocation(irp);
    next->FileObject = File;
    if (Code != 0) {
        /* The file-system control parameters have the device-control layout. */
        next->MajorFunction = IRP_MJ_FILE_SYSTEM_CONTROL;
        next->MinorFunction = IRP_MN_USER_FS_REQUEST;
    }
    st = IoCallDriver(device, irp);
    if (st == STATUS_PENDING) {
        (void)KeWaitForSingleObject(&completed, Executive, KernelMode, FALSE, NULL);
        st = ioStatus.Status;
    }
    return st;
}

/* A mount that never happened has no file-system data to write. */
static BOOLEAN NtNothingMounted(NTSTATUS Status)
{
    return (BOOLEAN)(Status == STATUS_NO_MEDIA_IN_DEVICE || Status == STATUS_UNRECOGNIZED_MEDIA ||
                     Status == STATUS_UNRECOGNIZED_VOLUME || Status == STATUS_OBJECT_NAME_NOT_FOUND ||
                     Status == STATUS_OBJECT_PATH_NOT_FOUND || Status == STATUS_NO_SUCH_DEVICE ||
                     Status == STATUS_DEVICE_DOES_NOT_EXIST || Status == STATUS_DEVICE_NOT_READY ||
                     Status == STATUS_WRONG_VOLUME || Status == STATUS_VERIFY_REQUIRED);
}

static const char *NtVolumeName(const NT_VOLUME *Volume, char *Name, unsigned Size)
{
    WCHAR wide[40], *end;
    UNICODE_STRING name;

    if (Volume->Letter != 0) {
        Name[0] = (char)Volume->Letter;
        Name[1] = 0;
    } else {
        MakeName(wide, L"Harddisk", Volume->Disk);
        for (end = wide; *end != 0; end++) {
        }
        MakeName(end, L" Partition", Volume->Part);
        RtlInitUnicodeString(&name, wide);
        (void)NtNarrowName(&name, Name, Size);
    }
    return Name;
}

static void NtLogVolumeOpen(ULONG Slot, const NT_VOLUME *Volume, const char *Mode, NTSTATUS Status)
{
    char name[40];

    NtVolumeName(Volume, name, sizeof(name));
    if (Volume->Letter != 0) {
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: eject slot %u open %s%s: Harddisk%u Partition%u status %x\n",
                    (unsigned)Slot, name, Mode, (unsigned)Volume->Disk, (unsigned)Volume->Part, (unsigned)Status);
    } else {
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: eject slot %u open %s%s: status %x\n",
                    (unsigned)Slot, name, Mode, (unsigned)Status);
    }
}

static NTSTATUS NtOpenVolume(ULONG Slot, NT_VOLUME *Volume)
{
    WCHAR path[64];
    UNICODE_STRING name;
    OBJECT_ATTRIBUTES attrs;
    IO_STATUS_BLOCK ios;
    HANDLE handle;
    PVOID object;
    NTSTATUS st;

    NtPartitionName(path, Volume->Disk, Volume->Part);
    RtlInitUnicodeString(&name, path);
    InitializeObjectAttributes(&attrs, &name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    st = ZwCreateFile(&handle, SYNCHRONIZE | FILE_READ_DATA | FILE_WRITE_DATA, &attrs, &ios,
                      NULL, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_OPEN,
                      FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0);
    NtLogVolumeOpen(Slot, Volume, "", st);
    /* Flush, lock and dismount also work through a read-only handle. */
    if (st == STATUS_MEDIA_WRITE_PROTECTED || st == STATUS_ACCESS_DENIED) {
        st = ZwCreateFile(&handle, SYNCHRONIZE | FILE_READ_DATA, &attrs, &ios,
                          NULL, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_OPEN,
                          FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0);
        NtLogVolumeOpen(Slot, Volume, " read-only", st);
    }
    if (NT_SUCCESS(st)) {
        st = ObReferenceObjectByHandle(handle, 0, NULL, KernelMode, &object, NULL);
        if (NT_SUCCESS(st)) {
            Volume->Handle = handle;
            Volume->File = (PFILE_OBJECT)object;
        } else {
            (void)ZwClose(handle);
        }
    }
    return st;
}

static void NtCloseVolumes(NT_CHILD *Child)
{
    unsigned i;

    for (i = 0; i < Child->VolumeCount; i++) {
        ObDereferenceObject(Child->Volumes[i].File);
        (void)ZwClose(Child->Volumes[i].Handle);
    }
    RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: eject slot %u close %u volume(s)\n",
                (unsigned)Child->Slot, Child->VolumeCount);
    Child->VolumeCount = 0;
    Child->Queried = FALSE;
}

static NTSTATUS NtLockVolume(NT_CHILD *Child, NT_VOLUME *Volume)
{
    LARGE_INTEGER delay;
    NTSTATUS st, flush;
    unsigned tries;
    char name[40];

    NtVolumeName(Volume, name, sizeof(name));

    delay.QuadPart = -5000000L;
    for (tries = 1; ; tries++) {
        flush = NtVolumeIrp(Volume->File, 0);
        if (!NT_SUCCESS(flush)) {
            RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: eject slot %u flush %s: status %x\n",
                        (unsigned)Child->Slot, name, (unsigned)flush);
        }
        st = NtVolumeIrp(Volume->File, NT_FSCTL_LOCK_VOLUME);
        if (NT_SUCCESS(st) || tries == NT_LOCK_TRIES) {
            break;
        }
        (void)KeDelayExecutionThread(KernelMode, FALSE, &delay);
    }
    RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: eject slot %u lock %s: tries %u status %x\n",
                (unsigned)Child->Slot, name, tries, (unsigned)st);
    return st;
}

static NTSTATUS NtFindEjectDisk(ULONG Slot, ULONG *Number, PFILE_OBJECT *File, PDEVICE_OBJECT *Device)
{
    ULONG n, bytes, failedDisk = 0;
    PFILE_OBJECT file;
    PDEVICE_OBJECT disk;
    SCSI_ADDRESS addr;
    NTSTATUS st, failure = STATUS_SUCCESS;

    *File = NULL;
    for (n = 0; n < NT_DISKS_MAX; n++) {
        st = NtOpenPartition(n, 0, &file, &disk);
        if (NT_SUCCESS(st)) {
            if (file->FileName.Length == 0 && NtIsClassDisk(&file->DeviceObject->DriverObject->DriverName)) {
                /* A mounted VPB can return the file system above the class disk. */
                if (disk->DeviceType == FILE_DEVICE_DISK_FILE_SYSTEM) {
                    disk = file->DeviceObject;
                }
                RdcuClUtSet(&addr, 0, sizeof(addr));
                st = NtDiskControl(file, disk, IOCTL_SCSI_GET_ADDRESS, &addr, sizeof(addr), &bytes, NULL);
                if (NT_SUCCESS(st)) {
                    /* A malformed reply cannot establish which slot owns the disk. */
                    if (bytes != sizeof(addr) || addr.Length != sizeof(addr)) {
                        st = STATUS_INVALID_PARAMETER;
                    } else if (addr.PortNumber == NtPortNumber && addr.PathId == 0 &&
                               addr.TargetId == Slot && addr.Lun == 0) {
                        *Number = n;
                        *File = file;
                        *Device = disk;
                        return STATUS_SUCCESS;
                    }
                } else if (st == STATUS_INVALID_DEVICE_REQUEST || st == STATUS_NOT_SUPPORTED ||
                           st == STATUS_NOT_IMPLEMENTED) {
                    st = STATUS_SUCCESS;
                }
            }
            ObDereferenceObject(file);
        } else if (st == STATUS_OBJECT_NAME_NOT_FOUND || st == STATUS_OBJECT_PATH_NOT_FOUND) {
            continue;
        }
        if (!NT_SUCCESS(st) && st != STATUS_NO_SUCH_DEVICE && st != STATUS_DEVICE_DOES_NOT_EXIST &&
            NT_SUCCESS(failure)) {
            failedDisk = n;
            failure = st;
        }
    }
    if (!NT_SUCCESS(failure)) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: eject slot %u refused: cannot identify Harddisk%u (%x)\n",
                    (unsigned)Slot, (unsigned)failedDisk, (unsigned)failure);
    }
    return failure;
}

static NTSTATUS NtLockPartition(NT_CHILD *Child, ULONG Disk, ULONG Part, const NT_LETTER *Letters)
{
    NT_VOLUME *volume;
    NTSTATUS st;
    unsigned i;
    char name[40];

    if (!NtChildPresent(Child)) {
        return STATUS_DEVICE_DOES_NOT_EXIST;
    }
    for (i = 0; i < Child->VolumeCount; i++) {
        if (Child->Volumes[i].Disk == Disk && Child->Volumes[i].Part == Part) {
            return STATUS_SUCCESS;
        }
    }
    if (Child->VolumeCount == NT_LAYOUT_PARTS) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: eject slot %u refused: too many volumes on Harddisk%u\n",
                    (unsigned)Child->Slot, (unsigned)Disk);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    volume = &Child->Volumes[Child->VolumeCount];
    volume->Disk = Disk;
    volume->Part = Part;
    volume->Letter = 0;
    for (i = 0; i < NT_LETTERS; i++) {
        if (Letters[i].Object != NULL && !Letters[i].Cd && Letters[i].Slot == Child->Slot &&
            Letters[i].Disk == Disk && Letters[i].Part == Part) {
            volume->Letter = (unsigned)'C' + i;
            break;
        }
    }
    st = NtOpenVolume(Child->Slot, volume);
    if (NT_SUCCESS(st)) {
        Child->VolumeCount++;
        st = NtLockVolume(Child, volume);
    } else if (NtNothingMounted(st)) {
        return STATUS_SUCCESS;
    }
    if (!NT_SUCCESS(st)) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: eject slot %u refused at %s: status %x\n",
                    (unsigned)Child->Slot, NtVolumeName(volume, name, sizeof(name)), (unsigned)st);
    }
    return st;
}

static NTSTATUS NtLockDiskVolumes(NT_CHILD *Child)
{
    PFILE_OBJECT file;
    PDEVICE_OBJECT disk;
    PDRIVE_LAYOUT_INFORMATION layout;
    NT_LETTER letters[NT_LETTERS];
    ULONG number, bytes, i;
    KIRQL irql;
    NTSTATUS st;

    KeAcquireSpinLock(&NtLetterLock, &irql);
    RdcuClUtCopy(letters, NtLetters, sizeof(letters));
    KeReleaseSpinLock(&NtLetterLock, irql);

    st = NtFindEjectDisk(Child->Slot, &number, &file, &disk);
    if (!NT_SUCCESS(st)) {
        return st;
    }
    if (file == NULL) {
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: eject slot %u no class disk\n", (unsigned)Child->Slot);
        st = STATUS_SUCCESS;
        goto lockLetters;
    }
    layout = (PDRIVE_LAYOUT_INFORMATION)ExAllocatePoolWithTag(NonPagedPool, NT_LAYOUT_SIZE, NT_TAG);
    if (layout == NULL) {
        ObDereferenceObject(file);
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: eject slot %u cannot allocate Harddisk%u partition layout\n",
                    (unsigned)Child->Slot, (unsigned)number);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    st = NtDiskControl(file, disk, IOCTL_DISK_GET_DRIVE_LAYOUT, layout, NT_LAYOUT_SIZE, &bytes, NULL);
    ObDereferenceObject(file);
    if (NT_SUCCESS(st) && !NtValidLayout(layout, bytes)) {
        st = STATUS_INVALID_PARAMETER;
    }
    if (!NT_SUCCESS(st)) {
        BOOLEAN absent = NtNothingMounted(st);

        RdcuClUtLog(absent ? RDCUCL_UT_INFO : RDCUCL_UT_ERR,
                    "rdcumsnp: eject slot %u cannot read Harddisk%u partition layout (%x), bytes %u\n",
                    (unsigned)Child->Slot, (unsigned)number, (unsigned)st, (unsigned)bytes);
        ExFreePool(layout);
        if (!absent) {
            return st;
        }
        st = STATUS_SUCCESS;
        goto lockLetters;
    }

    if (NtWholeDisk(layout)) {
        st = NtLockPartition(Child, number, 0, letters);
        if (NT_SUCCESS(st) && layout->PartitionCount == 1 && layout->PartitionEntry[0].PartitionNumber != 0) {
            st = NtLockPartition(Child, number, layout->PartitionEntry[0].PartitionNumber, letters);
        }
    } else {
        BOOLEAN unnumbered = FALSE;

        for (i = 0; i < layout->PartitionCount && NT_SUCCESS(st); i++) {
            PPARTITION_INFORMATION part = &layout->PartitionEntry[i];

            if (part->PartitionType != PARTITION_ENTRY_UNUSED &&
                !IsContainerPartition(part->PartitionType)) {
                if (part->PartitionNumber != 0) {
                    st = NtLockPartition(Child, number, part->PartitionNumber, letters);
                } else {
                    unnumbered = TRUE;
                }
            }
        }
        /* Disk can leave an extent unnumbered even when its partition device exists. */
        for (i = 1; unnumbered && i <= layout->PartitionCount && i <= RDCUMS_NT_PARTS && NT_SUCCESS(st); i++) {
            st = NtLockPartition(Child, number, i, letters);
        }
    }
    ExFreePool(layout);

lockLetters:
    /* The scan can assign letters to extents that Disk reports without a number. */
    for (i = 0; i < NT_LETTERS && NT_SUCCESS(st); i++) {
        if (letters[i].Object != NULL && !letters[i].Cd && letters[i].Slot == Child->Slot) {
            st = NtLockPartition(Child, letters[i].Disk, letters[i].Part, letters);
        }
    }
    return st;
}

static NTSTATUS NtQueryRemove(NT_CHILD *Child)
{
    NT_SREQ req;
    NTSTATUS st;
    unsigned i;
    char name[40];

    if (!NtChildPresent(Child)) {
        return STATUS_DEVICE_DOES_NOT_EXIST;
    }
    if (Child->Queried) {
        return STATUS_SUCCESS;
    }
    st = NtLockDiskVolumes(Child);
    if (!NT_SUCCESS(st) || !NtChildPresent(Child)) {
        NtCloseVolumes(Child);
        return NT_SUCCESS(st) ? STATUS_DEVICE_DOES_NOT_EXIST : st;
    }
    for (i = 0; i < Child->VolumeCount; i++) {
        NT_VOLUME *volume = &Child->Volumes[i];

        st = NtVolumeIrp(volume->File, NT_FSCTL_DISMOUNT_VOLUME);
        RdcuClUtLog(NT_SUCCESS(st) ? RDCUCL_UT_INFO : RDCUCL_UT_ERR,
                    "rdcumsnp: eject slot %u dismount %s: status %x\n",
                    (unsigned)Child->Slot, NtVolumeName(volume, name, sizeof(name)), (unsigned)st);
    }
    if (!NtChildPresent(Child)) {
        NtCloseVolumes(Child);
        return STATUS_DEVICE_DOES_NOT_EXIST;
    }

    /* Prove the device can write its cache while the file systems stay locked. */
    RdcuClUtSet(&req, 0, sizeof(req));
    req.Req.Target = (UCHAR)Child->Slot;
    req.Req.Internal = 2;
    RunAndWait(&req);
    RdcuClUtLog(req.Req.SrbStatus == SRB_STATUS_SUCCESS ? RDCUCL_UT_INFO : RDCUCL_UT_ERR,
                "rdcumsnp: eject slot %u cache flush SRB status %x\n",
                (unsigned)Child->Slot, (unsigned)req.Req.SrbStatus);
    if (req.Req.SrbStatus != SRB_STATUS_SUCCESS) {
        for (i = 0; i < Child->VolumeCount; i++) {
            NT_VOLUME *volume = &Child->Volumes[i];

            st = NtVolumeIrp(volume->File, NT_FSCTL_UNLOCK_VOLUME);
            RdcuClUtLog(NT_SUCCESS(st) ? RDCUCL_UT_INFO : RDCUCL_UT_ERR,
                        "rdcumsnp: eject slot %u unlock %s: status %x\n",
                        (unsigned)Child->Slot, NtVolumeName(volume, name, sizeof(name)), (unsigned)st);
        }
        NtCloseVolumes(Child);
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: eject slot %u refused: cache flush SRB status %x\n",
                    (unsigned)Child->Slot, (unsigned)req.Req.SrbStatus);
        return req.Req.SrbStatus == SRB_STATUS_SELECTION_TIMEOUT || req.Req.SrbStatus == SRB_STATUS_NO_DEVICE ?
               STATUS_DEVICE_DOES_NOT_EXIST : STATUS_IO_DEVICE_ERROR;
    }
    Child->Queried = TRUE;
    return STATUS_SUCCESS;
}

/* One command on the volume thread. The PnP caller owns NtEjectGate. */
void RdcuMsNtEjectTurn(void)
{
    NT_CHILD *child = NtEjectChild;

    NtEjectStatus = STATUS_SUCCESS;
    if (NtEjectMinor == IRP_MN_QUERY_REMOVE_DEVICE) {
        NtEjectStatus = NtQueryRemove(child);
    } else {
        if (NtEjectMinor == IRP_MN_REMOVE_DEVICE && child->Queried && NtChildPresent(child)) {
            NT_SREQ req;
            KIRQL irql;

            RdcuClUtSet(&req, 0, sizeof(req));
            req.Req.Target = (UCHAR)child->Slot;
            req.Req.Internal = 3;
            KeAcquireSpinLock(&NtChildLock, &irql);
            NtRemoving = child;
            KeReleaseSpinLock(&NtChildLock, irql);
            RunAndWait(&req);
            KeAcquireSpinLock(&NtChildLock, &irql);
            NtRemoving = NULL;
            KeReleaseSpinLock(&NtChildLock, irql);
            RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: eject slot %u remove SRB status %x\n",
                        (unsigned)child->Slot, (unsigned)req.Req.SrbStatus);
        }
        NtCloseVolumes(child);
    }
    (void)KeSetEvent(&NtEjectDone, IO_NO_INCREMENT, FALSE);
}

static VOID NtEjectThread(PVOID Context)
{
    for (;;) {
        (void)KeWaitForSingleObject(Context, Executive, KernelMode, FALSE, NULL);
        RdcuMsNtEjectTurn();
    }
}

static void NtChildRemoved(NT_CHILD *Child)
{
    NT_CHILD **at;
    KIRQL irql;
    BOOLEAN del = FALSE;

    KeAcquireSpinLock(&NtChildLock, &irql);
    /* A reported child can be started again after a node-only removal. */
    if (Child->Present) {
        KeReleaseSpinLock(&NtChildLock, irql);
        return;
    }
    for (at = &NtChildren; *at != NULL; at = &(*at)->Next) {
        if (*at == Child) {
            *at = Child->Next;
            del = TRUE;
            break;
        }
    }
    KeReleaseSpinLock(&NtChildLock, irql);
    if (del) {
        IoDeleteDevice(Child->Self);
    }
}

/* Start before the first open, and keep the thread in the pinned NT image
   so cleanup needs no allocation and can always close system handles. */
static NTSTATUS NtEject(NT_CHILD *Child, UCHAR Minor)
{
    NTSTATUS st = STATUS_SUCCESS;
    HANDLE h;

    (void)KeWaitForSingleObject(&NtEjectGate, Executive, KernelMode, FALSE, NULL);
    if (!NtEjectStarted && Minor == IRP_MN_QUERY_REMOVE_DEVICE) {
        st = PsCreateSystemThread(&h, 0, NULL, NULL, NULL, NtEjectThread, &NtEjectReady);
        if (NT_SUCCESS(st)) {
            NtEjectStarted = TRUE;
            (void)ZwClose(h);
        }
    }
    if (NtEjectStarted) {
        NtEjectChild = Child;
        NtEjectMinor = Minor;
        (void)KeSetEvent(&NtEjectReady, IO_NO_INCREMENT, FALSE);
        (void)KeWaitForSingleObject(&NtEjectDone, Executive, KernelMode, FALSE, NULL);
        st = NtEjectStatus;
    } else if (!NT_SUCCESS(st)) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: eject slot %u cannot start volume thread (%x)\n",
                    (unsigned)Child->Slot, (unsigned)st);
    } else {
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: eject slot %u close 0 volume(s)\n", (unsigned)Child->Slot);
    }
    if (Minor == IRP_MN_REMOVE_DEVICE) {
        NtChildRemoved(Child);
    }
    (void)KeSetEvent(&NtEjectGate, IO_NO_INCREMENT, FALSE);
    return st;
}

static void NtChildrenGone(PVOID Fe)
{
    NT_CHILD **at, *child, *gone = NULL;
    KIRQL irql;

    KeAcquireSpinLock(&NtChildLock, &irql);
    for (at = &NtChildren; (child = *at) != NULL;) {
        if (child->Fe == Fe) {
            *at = child->Next;
            child->Present = FALSE;
            child->Next = gone;
            gone = child;
        } else {
            at = &child->Next;
        }
    }
    KeReleaseSpinLock(&NtChildLock, irql);
    while (gone != NULL) {
        child = gone;
        gone = child->Next;
        (void)NtEject(child, IRP_MN_SURPRISE_REMOVAL);
        IoDeleteDevice(child->Self);
    }
}

static NTSTATUS NtChildRequest(NT_CHILD *Child, PIRP Irp)
{
    static const WCHAR diskId[] = L"RDCUMS\\NtDisk";
    static const WCHAR hardwareIds[] = L"RDCUMS\\NtDisk\0";
    static const WCHAR description[] = L"USB disk";
    WCHAR instance[12];
    const WCHAR *text = NULL;
    ULONG size = 0;
    PVOID copy;
    PDEVICE_CAPABILITIES caps;
    PDEVICE_RELATIONS rel;
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS st = Irp->IoStatus.Status;

    /* A PDO preserves the incoming status for unhandled PnP requests,
       including unknown query-id types. */
    if (sp->MajorFunction == IRP_MJ_PNP) {
        switch (sp->MinorFunction) {
        case IRP_MN_QUERY_ID:
            switch (sp->Parameters.QueryId.IdType) {
            case BusQueryDeviceID:
                text = diskId;
                size = sizeof(diskId);
                break;
            case BusQueryHardwareIDs:
                text = hardwareIds;
                size = sizeof(hardwareIds);
                break;
            case BusQueryInstanceID:
                MakeName(instance, L"", Child->Slot);
                while (size < sizeof(instance) / sizeof(instance[0]) && instance[size] != 0) {
                    size++;
                }
                if (size < sizeof(instance) / sizeof(instance[0])) {
                    text = instance;
                    size = (size + 1) * sizeof(WCHAR);
                }
                break;
            default:
                break;
            }
            break;
        case IRP_MN_QUERY_DEVICE_TEXT:
            if (sp->Parameters.QueryDeviceText.DeviceTextType == DeviceTextDescription) {
                text = description;
                size = sizeof(description);
            }
            break;
        case IRP_MN_QUERY_CAPABILITIES:
            caps = sp->Parameters.DeviceCapabilities.Capabilities;
            caps->RawDeviceOK = TRUE;
            caps->SurpriseRemovalOK = TRUE;
            caps->UniqueID = FALSE;
            caps->Removable = FALSE;
            caps->Address = Child->Slot;
            caps->UINumber = Child->Slot;
            st = STATUS_SUCCESS;
            break;
        case IRP_MN_QUERY_DEVICE_RELATIONS:
            if (sp->Parameters.QueryDeviceRelations.Type == TargetDeviceRelation) {
                rel = (PDEVICE_RELATIONS)ExAllocatePoolWithTag(PagedPool, sizeof(*rel), NT_TAG);
                st = STATUS_INSUFFICIENT_RESOURCES;
                if (rel != NULL) {
                    rel->Count = 1;
                    rel->Objects[0] = Child->Self;
                    ObReferenceObject(Child->Self);
                    Irp->IoStatus.Information = (ULONG_PTR)rel;
                    st = STATUS_SUCCESS;
                }
            }
            break;
        case IRP_MN_START_DEVICE:
        case IRP_MN_QUERY_STOP_DEVICE:
        case IRP_MN_STOP_DEVICE:
        case IRP_MN_CANCEL_STOP_DEVICE:
            st = STATUS_SUCCESS;
            break;
        case IRP_MN_QUERY_REMOVE_DEVICE:
        case IRP_MN_CANCEL_REMOVE_DEVICE:
        case IRP_MN_SURPRISE_REMOVAL:
        case IRP_MN_REMOVE_DEVICE:
            st = NtEject(Child, sp->MinorFunction);
            break;
        default:
            break;
        }
    } else if (sp->MajorFunction == IRP_MJ_POWER) {
        PoStartNextPowerIrp(Irp);
        if (sp->MinorFunction == IRP_MN_SET_POWER || sp->MinorFunction == IRP_MN_QUERY_POWER) {
            st = STATUS_SUCCESS;
        }
    } else {
        st = STATUS_INVALID_DEVICE_REQUEST;
        Irp->IoStatus.Information = 0;
    }
    if (text != NULL) {
        copy = ExAllocatePoolWithTag(PagedPool, size, NT_TAG);
        st = STATUS_INSUFFICIENT_RESOURCES;
        if (copy != NULL) {
            RdcuClUtCopy(copy, text, size);
            Irp->IoStatus.Information = (ULONG_PTR)copy;
            st = STATUS_SUCCESS;
        }
    }
    Irp->IoStatus.Status = st;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return st;
}

static NT_CHILD *NtFindChild(PDEVICE_OBJECT Dev)
{
    NT_CHILD *child;
    KIRQL irql;

    KeAcquireSpinLock(&NtChildLock, &irql);
    for (child = NtChildren; child != NULL; child = child->Next) {
        if (child->Self == Dev) {
            ObReferenceObject(Dev);
            break;
        }
    }
    KeReleaseSpinLock(&NtChildLock, irql);
    return child;
}

/* The slots as the class drivers find them: each slot's INQUIRY data,
   taken from a snapshot of the slots made on the side's thread, where the
   slots are (the internal request 4, record 0004, section 11), not read
   from this thread (question 661). The slots are frozen first, as WINUSB
   1.4's GetInquiryData froze them (their types and placeholders held from
   the first inquiry on), with the gate held, so that the freeze is made
   before the snapshot is asked for and outside every turn; asked above
   PASSIVE_LEVEL, where no wait is allowed, refused with nothing frozen. */
static NTSTATUS GetInquiryData(PIRP Irp, ULONG OutLen)
{
    PSCSI_ADAPTER_BUS_INFO info = (PSCSI_ADAPTER_BUS_INFO)Irp->AssociatedIrp.SystemBuffer;
    ULONG entry = (FIELD_OFFSET(SCSI_INQUIRY_DATA, InquiryData) + 36 + 3) & ~3UL;
    ULONG first = (sizeof(SCSI_ADAPTER_BUS_INFO) + 3) & ~3UL;
    ULONG need = first + entry * UsbScsiSlotCount;
    SCSI_SLOT_INFO *slots;
    BOOLEAN claimed[SCSI_MAX_SLOTS];
    NT_SREQ *r;
    KIRQL irql;
    ULONG i;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL) {
        return STATUS_INVALID_DEVICE_REQUEST;
    }
    NtGateTake(NULL);
    NtRunner = &NtSelf;
    UsbScsiFreeze();
    NtGateGive();
    if (OutLen < need) {
        Irp->IoStatus.Information = 0;
        return STATUS_BUFFER_TOO_SMALL;
    }
    r = (NT_SREQ *)ExAllocatePoolWithTag(NonPagedPool, sizeof(NT_SREQ) + SCSI_MAX_SLOTS * sizeof(SCSI_SLOT_INFO), NT_TAG);
    if (r == NULL) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RdcuClUtSet(r, 0, sizeof(NT_SREQ) + SCSI_MAX_SLOTS * sizeof(SCSI_SLOT_INFO));
    slots = (SCSI_SLOT_INFO *)(r + 1);
    r->Req.Internal = 4;
    r->Req.Data = slots;
    r->Req.DataLength = SCSI_MAX_SLOTS * sizeof(SCSI_SLOT_INFO);
    RunAndWait(r);
    if (r->Req.SrbStatus != SRBST_SUCCESS || r->Req.Transferred < UsbScsiSlotCount * sizeof(SCSI_SLOT_INFO)) {
        ExFreePool(r);
        return STATUS_IO_DEVICE_ERROR;
    }
    KeAcquireSpinLock(&ClaimLock, &irql);
    for (i = 0; i < SCSI_MAX_SLOTS; i++) {
        claimed[i] = Claimed[i];
    }
    KeReleaseSpinLock(&ClaimLock, irql);
    RdcuClUtSet(info, 0, need);
    info->NumberOfBuses = 1;
    info->BusData[0].NumberOfLogicalUnits = (UCHAR)UsbScsiSlotCount;
    info->BusData[0].InitiatorBusId = 7;
    info->BusData[0].InquiryDataOffset = first;
    for (i = 0; i < UsbScsiSlotCount; i++) {
        PSCSI_INQUIRY_DATA d = (PSCSI_INQUIRY_DATA)((UCHAR *)info + first + i * entry);
        d->PathId = 0;
        d->TargetId = (UCHAR)i;
        d->Lun = 0;
        d->DeviceClaimed = claimed[i];
        d->InquiryDataLength = 36;
        d->NextInquiryDataOffset = (i + 1 < UsbScsiSlotCount) ? first + (i + 1) * entry : 0;
        RdcuClUtCopy(d->InquiryData, slots[i].Inquiry, 36);
    }
    ExFreePool(r);
    Irp->IoStatus.Information = need;
    return STATUS_SUCCESS;
}

/* A range of Len bytes at Off inside Size bytes, with no sum that wraps. */
static BOOLEAN RangeInside(ULONG Off, ULONG Len, ULONG Size)
{
    return (BOOLEAN)(Off <= Size && Len <= Size - Off);
}

/* A program's SCSI command (WINUSB 1.4's PassThrough and PassThroughAt):
   its data and sense inside the system buffer, checked without a sum
   that wraps, and the values checked used from then on, since the sense
   written back may lie over the structure (question 662). The buffer is
   the I/O manager's copy (METHOD_BUFFERED): data sent out must lie in the
   InLen bytes the program gave, data read in and the sense in the OutLen
   bytes it takes back, and the bytes past InLen are cleared before the
   command, so that no byte the program did not give or the device did
   not write goes back to it. */
static NTSTATUS PassThrough(PIRP Irp, ULONG InLen, ULONG OutLen)
{
    PSCSI_PASS_THROUGH pt = (PSCSI_PASS_THROUGH)Irp->AssociatedIrp.SystemBuffer;
    NT_SREQ *r;
    ULONG dataOff, dataLen, senseOff, senseLen, n, info;
    UCHAR dataIn;

    if (InLen < sizeof(SCSI_PASS_THROUGH) || pt->Length != sizeof(SCSI_PASS_THROUGH)) {
        return STATUS_INVALID_PARAMETER;
    }
    if (pt->PathId != 0 || pt->Lun != 0 || pt->TargetId >= UsbScsiSlotCount) {
        return STATUS_INVALID_PARAMETER;
    }
    if (pt->CdbLength == 0 || pt->CdbLength > 16) {
        return STATUS_INVALID_PARAMETER;
    }
    dataOff = (ULONG)pt->DataBufferOffset;
    dataLen = pt->DataTransferLength;
    senseOff = pt->SenseInfoOffset;
    senseLen = pt->SenseInfoLength;
    dataIn = pt->DataIn;
    if (dataLen != 0 && dataIn != SCSI_IOCTL_DATA_IN && dataIn != SCSI_IOCTL_DATA_OUT) {
        /* data whose direction is not said (question 591) */
        return STATUS_INVALID_PARAMETER;
    }
    if (dataLen != 0 && (dataOff < sizeof(SCSI_PASS_THROUGH) ||
                         !RangeInside(dataOff, dataLen, (dataIn == SCSI_IOCTL_DATA_IN) ? OutLen : InLen))) {
        return STATUS_INVALID_PARAMETER;
    }
    if (senseLen != 0 && !RangeInside(senseOff, senseLen, OutLen)) {
        return STATUS_INVALID_PARAMETER;
    }
    if (KeGetCurrentIrql() != PASSIVE_LEVEL) {
        return STATUS_INVALID_DEVICE_REQUEST;
    }
    r = (NT_SREQ *)ExAllocatePoolWithTag(NonPagedPool, sizeof(NT_SREQ), NT_TAG);
    if (r == NULL) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RdcuClUtSet(r, 0, sizeof(*r));
    if (OutLen > InLen) {
        RdcuClUtSet((UCHAR *)pt + InLen, 0, OutLen - InLen);
    }
    r->Req.Target = pt->TargetId;
    r->Req.CdbLength = pt->CdbLength;
    RdcuClUtCopy(r->Req.Cdb, pt->Cdb, pt->CdbLength);
    r->Req.DataLength = dataLen;
    r->Req.Data = (dataLen != 0) ? (UCHAR *)pt + dataOff : NULL;
    r->Req.Direction = (UCHAR)((dataLen == 0) ? SCSI_DIR_NONE : (dataIn == SCSI_IOCTL_DATA_IN) ? SCSI_DIR_IN : SCSI_DIR_OUT);
    RunAndWait(r);

    if ((r->Req.SrbStatus & 0x3F) == SRB_STATUS_SELECTION_TIMEOUT) {
        ExFreePool(r);
        return STATUS_DEVICE_DOES_NOT_EXIST;
    }
    pt->ScsiStatus = r->Req.ScsiStatus;
    pt->DataTransferLength = r->Req.Transferred;
    n = 0;
    if (senseLen != 0 && r->Req.SenseLength != 0) {
        n = r->Req.SenseLength;
        if (n > senseLen) {
            n = senseLen;
        }
        RdcuClUtCopy((UCHAR *)pt + senseOff, r->Req.Sense, n);
    }
    pt->SenseInfoLength = (UCHAR)n;
    info = (dataIn == SCSI_IOCTL_DATA_IN && r->Req.Transferred != 0) ? dataOff + r->Req.Transferred :
           (ULONG)sizeof(SCSI_PASS_THROUGH);
    ExFreePool(r);
    if (n != 0 && senseOff + n > info) {
        info = senseOff + n;
    }
    if (info > OutLen) {
        info = OutLen;
    }
    Irp->IoStatus.Information = info;
    return STATUS_SUCCESS;
}

static NTSTATUS NtScsiDeviceControl(PIRP Irp)
{
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(Irp);
    ULONG code = sp->Parameters.DeviceIoControl.IoControlCode;
    ULONG inLen = sp->Parameters.DeviceIoControl.InputBufferLength;
    ULONG outLen = sp->Parameters.DeviceIoControl.OutputBufferLength;
    NTSTATUS st;

    Irp->IoStatus.Information = 0;
    switch (code) {
    case IOCTL_SCSI_GET_CAPABILITIES:
        if (outLen == sizeof(PVOID)) {
            *(PVOID *)Irp->AssociatedIrp.SystemBuffer = NtCapabilities();
            Irp->IoStatus.Information = sizeof(PVOID);
            st = STATUS_SUCCESS;
        } else if (outLen >= sizeof(IO_SCSI_CAPABILITIES)) {
            RdcuClUtCopy(Irp->AssociatedIrp.SystemBuffer, NtCapabilities(), sizeof(Caps));
            Irp->IoStatus.Information = sizeof(Caps);
            st = STATUS_SUCCESS;
        } else {
            st = STATUS_BUFFER_TOO_SMALL;
        }
        break;
    case IOCTL_SCSI_GET_INQUIRY_DATA:
        st = GetInquiryData(Irp, outLen);
        break;
    case IOCTL_SCSI_GET_ADDRESS:
        /* Inquiry advertises one target per slot. Only the class
         * device knows which target this metadata request names. */
        if (NtStorageUpdate) {
            st = STATUS_INVALID_DEVICE_REQUEST;
        } else if (outLen < sizeof(SCSI_ADDRESS)) {
            st = STATUS_BUFFER_TOO_SMALL;
        } else {
            PSCSI_ADDRESS a = (PSCSI_ADDRESS)Irp->AssociatedIrp.SystemBuffer;
            a->Length = sizeof(SCSI_ADDRESS);
            a->PortNumber = (UCHAR)NtPortNumber;
            a->PathId = 0;
            a->TargetId = 0;
            a->Lun = 0;
            Irp->IoStatus.Information = sizeof(SCSI_ADDRESS);
            st = STATUS_SUCCESS;
        }
        break;
    case IOCTL_SCSI_PASS_THROUGH:
        st = PassThrough(Irp, inLen, outLen);
        break;
    case IOCTL_SCSI_RESCAN_BUS:
        st = STATUS_SUCCESS;
        break;
    default:
        st = STATUS_INVALID_DEVICE_REQUEST;
        break;
    }
    Irp->IoStatus.Status = st;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return st;
}

/* ------------------------------------------------------------------ */
/* The side's table                                                   */
/* ------------------------------------------------------------------ */

/* Every request on the port device (WINUSB 1.4's dispatch routines for
   it, ntmain.c): opens, closes and cleanups succeed; device controls and
   SRBs are the port's; anything else is refused. */
static long NtRequest(PVOID Dev, PVOID Irp, int *Taken)
{
    PDEVICE_OBJECT dev = (PDEVICE_OBJECT)Dev;
    PIRP irp = (PIRP)Irp;
    PIO_STACK_LOCATION sp;

    if (NtPort == NULL || dev != NtPort) {
        NT_CHILD *child;
        NTSTATUS st;

        if (dev->DriverObject != NtDriver || dev->DeviceExtension == NULL ||
            ((NT_CHILD *)dev->DeviceExtension)->Signature != NT_CHILD_SIGNATURE) {
            *Taken = 0;
            return 0;
        }

        child = NtFindChild(dev);
        *Taken = 1;
        if (child != NULL) {
            st = NtChildRequest(child, irp);
            ObDereferenceObject(dev);
            return st;
        }

        /* References can keep a deleted PDO alive after it leaves the list. */
        sp = IoGetCurrentIrpStackLocation(irp);
        if (sp->MajorFunction == IRP_MJ_POWER) {
            PoStartNextPowerIrp(irp);
        }
        irp->IoStatus.Status = STATUS_NO_SUCH_DEVICE;
        irp->IoStatus.Information = 0;
        IoCompleteRequest(irp, IO_NO_INCREMENT);
        return STATUS_NO_SUCH_DEVICE;
    }
    *Taken = 1;
    sp = IoGetCurrentIrpStackLocation(irp);
    switch (sp->MajorFunction) {
    case IRP_MJ_CREATE:
    case IRP_MJ_CLOSE:
    case IRP_MJ_CLEANUP:
        irp->IoStatus.Status = STATUS_SUCCESS;
        irp->IoStatus.Information = 0;
        IoCompleteRequest(irp, IO_NO_INCREMENT);
        return STATUS_SUCCESS;
    case IRP_MJ_DEVICE_CONTROL:
        return NtScsiDeviceControl(irp);
    case IRP_MJ_INTERNAL_DEVICE_CONTROL:
        return NtScsiSrb(NtPort, irp);
    default:
        irp->IoStatus.Status = STATUS_INVALID_DEVICE_REQUEST;
        irp->IoStatus.Information = 0;
        IoCompleteRequest(irp, IO_NO_INCREMENT);
        return STATUS_INVALID_DEVICE_REQUEST;
    }
}

/* At DriverEntry under NT: the slots (RdcUsbStorageMaxDisks, the
   placeholder of RDCUMS_NT_PARTS partitions), the class table, the port
   device and the side's thread, before any device starts, so that the
   port and its slots are there when the class drivers look. They look at
   their own start: the disk class is a boot start driver, so under
   WDMHOST.SYS its startup scan finds the port in the boot case, the host
   a boot start in "SCSI miniport" with the images from the boot piece (record
   0029, section 11.3). A late host can request a class scan after a
   disk notice. */
static long NtBegin(PVOID Driver, PVOID Path)
{
    HANDLE h;
    NTSTATUS st;

    NtDriver = (PDRIVER_OBJECT)Driver;
    NtChildren = NULL;
    NtChildNumber = 0;
    NtEjectStarted = FALSE;
    NtRemoving = NULL;
    KeInitializeSpinLock(&NtChildLock);
    KeInitializeSpinLock(&NtLetterLock);
    KeInitializeEvent(&NtEjectGate, SynchronizationEvent, FALSE);
    (void)KeSetEvent(&NtEjectGate, IO_NO_INCREMENT, FALSE);
    KeInitializeEvent(&NtEjectReady, SynchronizationEvent, FALSE);
    KeInitializeEvent(&NtEjectDone, SynchronizationEvent, FALSE);
    KeInitializeSpinLock(&NtRecLock);
    KeInitializeSpinLock(&NtQueueLock);
    KeInitializeSpinLock(&ClassLock);
    KeInitializeSpinLock(&ClaimLock);
    KeInitializeEvent(&NtGate, SynchronizationEvent, TRUE);
    KeInitializeEvent(&NtWake, SynchronizationEvent, FALSE);
    NtRecs = NULL;
    NtRunner = NULL;
    NtClass = RdcuMsClass;
    NtClass.Attach = NtAttach;
    NtClass.Detach = NtDetach;
    NtClass.Work = NtWork;
    NtRtsxClass = RdcuRtsxClass;
    NtRtsxClass.Attach = NtAttachRtsx;
    NtRtsxClass.Detach = NtDetachRtsx;
    NtRtsxClass.Work = NtWorkRtsx;
#if defined(RDCUMS_WD_UAS)
    NtUasClass = RdcuMsUwClass;
    NtUasClass.Attach = NtAttachUas;
    NtUasClass.Detach = NtDetachUas;
    NtUasClass.Work = NtWorkUas;
#endif
    UsbScsiInit();
    UsbScsiSplitSlots();
    UsbScsiPlaceholder(RDCUMS_NT_PARTS);
    st = NtPortCreate((PDRIVER_OBJECT)Driver);
    if (!NT_SUCCESS(st)) {
        return st;
    }
    NtStorageUpdate = NtFindStorageService();
    RdcuClUtSet(NtSkipLogged, 0, sizeof(NtSkipLogged));
    RdcuClUtSet(&NtDiskAlias, 0, sizeof(NtDiskAlias));
    RdcuClUtSet(&NtCdAlias, 0, sizeof(NtCdAlias));
    RdcuClUtSet(NtCdServed, 0, sizeof(NtCdServed));
    RdcuClUtSet(NtCdLate, 0, sizeof(NtCdLate));
    NtCdfsWanted = FALSE;
    RdcuClUtSet(NtDiskTarget, 0, sizeof(NtDiskTarget));
    NtScanErrors = 0;
    NtScsidisk31 = FALSE;
    NtVersionKnown = FALSE;
    NtScanWork = 0;
    NtHiveWait = FALSE;
    NtHiveWaitSlow = FALSE;
    NtHiveWaitStart = 0;
    NtHiveWaitNext = 0;
    RdcuClUtSet(NtLateDisks, 0, sizeof(NtLateDisks));
    RdcuClUtSet(NtLetters, 0, sizeof(NtLetters));
    RdcuClUtSet(&NtLinkRoutines, 0, sizeof(NtLinkRoutines));
    NtLinkDiscoveryLogged = FALSE;
    NtScan = NtLateHost((PUNICODE_STRING)Path) ? NtScanReady : NtScanOff;
    NtBegun = TRUE;
    st = PsCreateSystemThread(&h, 0, NULL, NULL, NULL, NtThread, NULL);
    if (!NT_SUCCESS(st)) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcumsnp: no thread for the slots (%x)\n", (unsigned)st);
        NtBegun = FALSE;
        if (NtLinked) {
            (void)IoDeleteSymbolicLink(&NtLinkName);
            NtLinked = FALSE;
        }
        IoDeleteDevice(NtPort);
        NtPort = NULL;
        return st;
    }
    (void)ZwClose(h);
    RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: SCSI port %u created, %u slot(s)\n", (unsigned)NtPortNumber,
                (unsigned)UsbScsiSlotCount);
    return STATUS_SUCCESS;
}

const RDCUMS_WD_SIDE RdcuMsNtSide = {
    "nt", NtArrived, NtLeft, NtChanged, NtBegin, NtRequest, NtClassOf, 1,
    NtChildRelations, NtChildrenGone
};
