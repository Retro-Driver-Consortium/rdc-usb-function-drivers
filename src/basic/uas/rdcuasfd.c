/*
 * rdcuasfd.c - the UAS WDM front end's function device (design record
 * 0030, section 2.3; record 0037, sections 2, 3, 6 and 8; roadmap task
 * 4.3): the image's DriverEntry and dispatch, its function device on each
 * UAS interface, its Plug and Play and power, the UAS engine (rdcuasxp.c,
 * RdcuUasClass) bound over the URB adapter by the WDM host
 * (src/adapt/rdcuclwh.h), the units' devices made from what the attach
 * found, and the front end's own thread for the calls the engine takes in
 * work context alone. A unit's device is rdcuaspd.c's. A WDM 1.0 file: it
 * imports only what Windows 98 first edition and Second Edition both
 * export.
 *
 * No device-kind logic: what a unit is and every command are the engine's;
 * which interface the engine is given is its class table's match, made by
 * the WDM host (RDCUCL_WH_IF_MATCH, question 696).
 *
 * On Windows 2000 and later a device for each unit the attach lists, in
 * the bus relations (question 697); on Windows 98 and ME none: the units
 * given to the storage upper side to the I/O Supervisor through the unit
 * core over the engine, rdcuasfv.c (record 0047), or, where the side is
 * not taken, each unit named in the log. A drive's own settings read from the device's own key
 * at each start and given to the WDM host (record 0046, section 4;
 * question 1019). On NT
 * the function device holds a SCSI port number of its own, \Device\
 * ScsiPortN, which its units answer as their address (record 0037,
 * section 13; questions 926 to 928). Each second its thread sends the
 * bus the engine's telemetry and its last failures by IOCTL_RDCU_TELEMETRY
 * (record 0037, sections 17.5 and 17.6; questions 1096 and 1097), built by
 * rdcuasbr.c.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <wdm.h>
#include <srb.h>
#include "rdcuasfe.h"
#include "rdcuomc.h"
#include "rdcuclut.h"
#include "rdcuplat.h"
#include "rdcuiotr.h"

/* The wait on a thread's handle, where its object cannot be referenced:
   exported by both Windows 98 lists, declared by WDK 7.1 in ntifs.h alone
   and by the Windows 2000 DDK nowhere (as src/adapt/rdcuclwh.c declares
   it). */
NTSYSAPI NTSTATUS NTAPI ZwWaitForSingleObject(IN HANDLE Handle, IN BOOLEAN Alertable,
                                              IN PLARGE_INTEGER Timeout);

/* The system's counts of devices (CONFIGURATION_INFORMATION, ntddk.h), of
   which only the first five fields are read, ScsiPortCount the fifth:
   exported by both Windows 98 lists, declared by neither kit's wdm.h
   (question 927). */
typedef struct {
    ULONG DiskCount;
    ULONG FloppyCount;
    ULONG CdRomCount;
    ULONG TapeCount;
    ULONG ScsiPortCount;
} UAS_CONFIG_COUNTS;
NTKERNELAPI PVOID NTAPI IoGetConfigurationInformation(VOID);

PDRIVER_OBJECT UasFeDriver;
static KSPIN_LOCK FdListLock;
static UAS_FDO *FdList;

/* ------------------------------------------------------------------ */
/* Small helpers                                                      */
/* ------------------------------------------------------------------ */

NTSTATUS UasFeComplete(PIRP irp, NTSTATUS status, ULONG_PTR information)
{
    irp->IoStatus.Status = status;
    irp->IoStatus.Information = information;
    IoCompleteRequest(irp, IO_NO_INCREMENT);
    return status;
}

/*
 * Adapted from xHCI98 3.6.0.0, src/uas/uas_entry.c:35-53, UasWaitEvent
 * (GPL-2.0-or-later, original author Yeo Kheng Meng).
 * Windows 98 can return before the event is signalled. The signaller
 * may still own the object that the caller is about to release.
 */
void UasFeWaitSignal(PKEVENT event)
{
    LARGE_INTEGER due;

    while (KeWaitForSingleObject(event, Executive, KernelMode, FALSE,
                                 NULL) != STATUS_SUCCESS) {
        due.QuadPart = -10000;
        (void)KeDelayExecutionThread(KernelMode, FALSE, &due);
    }
}

static BOOLEAN FdHold(UAS_FDO *fdo)
{
    (void)InterlockedIncrement(&fdo->Holds);
    if (fdo->Removed) {
        if (InterlockedDecrement(&fdo->Holds) == 0) {
            (void)KeSetEvent(&fdo->NoHolds, IO_NO_INCREMENT, FALSE);
        }
        return FALSE;
    }
    return TRUE;
}

static void FdRelease(UAS_FDO *fdo)
{
    if (InterlockedDecrement(&fdo->Holds) == 0) {
        (void)KeSetEvent(&fdo->NoHolds, IO_NO_INCREMENT, FALSE);
    }
}

/* ------------------------------------------------------------------ */
/* Calls into the engine (record 0037, section 6)                     */
/* ------------------------------------------------------------------ */

RDCUCL_INST *UasFeEnter(UAS_FDO *fdo)
{
    RDCUCL_INST *inst;
    KIRQL irql;

    KeAcquireSpinLock(&fdo->Lock, &irql);
    inst = fdo->Inst;
    if (inst != NULL) {
        fdo->Users++;
    }
    KeReleaseSpinLock(&fdo->Lock, irql);
    return inst;
}

void UasFeLeave(UAS_FDO *fdo)
{
    KIRQL irql;

    KeAcquireSpinLock(&fdo->Lock, &irql);
    fdo->Users--;
    if (fdo->Users == 0 && fdo->Stopping) {
        (void)KeSetEvent(&fdo->NoUsers, IO_NO_INCREMENT, FALSE);
    }
    KeReleaseSpinLock(&fdo->Lock, irql);
}

/* ------------------------------------------------------------------ */
/* The front end's thread (question 700)                              */
/* ------------------------------------------------------------------ */

BOOLEAN UasFeQueueWork(UAS_FDO *fdo, UAS_CMD *cmd)
{
    KIRQL irql;
    BOOLEAN taken;

    KeAcquireSpinLock(&fdo->Lock, &irql);
    taken = (BOOLEAN)(fdo->ThreadRuns && !fdo->Ending);
    if (taken) {
        cmd->Next = NULL;
        if (fdo->WorkTail != NULL) {
            fdo->WorkTail->Next = cmd;
        } else {
            fdo->WorkHead = cmd;
        }
        fdo->WorkTail = cmd;
    }
    KeReleaseSpinLock(&fdo->Lock, irql);
    if (taken) {
        (void)KeSetEvent(&fdo->Wake, IO_NO_INCREMENT, FALSE);
    }
    return taken;
}

/* Context: PASSIVE_LEVEL, no lock held. Consume the reference to the
   one victim whose abort can give this wait its handback. */
static void FdOpticalWait(UAS_CMD *victim, ULONGLONG start)
{
    LARGE_INTEGER bound;
    NTSTATUS s = STATUS_TIMEOUT;
    ULONGLONG elapsed = KeQueryInterruptTime() - start;

    if (victim == NULL) {
        return;
    }
    /* 3 s for abort, 5 s for drain, 2 s for scheduling. */
    if (elapsed < 100000000UL) {
        bound.QuadPart = -(LONGLONG)(100000000UL - elapsed);
        s = KeWaitForSingleObject(&victim->OpticalDone, Executive, KernelMode, FALSE, &bound);
    }
    if (s != STATUS_SUCCESS) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcuasfd: optical rundown cutoff, lower handback still owed\n");
    }
    UasPdCmdPut(victim);
}

/* Context: DISPATCH_LEVEL or below. Lock: FDO lock held. The core can
   take its instance lock here because it calls the PDO back unlocked. */
static BOOLEAN FdOpticalBusy(UAS_FDO *fdo)
{
    return (BOOLEAN)(fdo->OpticalActive != 0 ||
        (fdo->Inst != NULL && RdcuUasOpticalBusy(fdo->Inst)));
}

/* A set-power below the working state, on the thread (record 0037,
   section 15; question 965): the engine's Suspend made once a sleep (its
   hold, so that no command is started, those accepted meanwhile included;
   its drain within its own bound, a recovery owed meanwhile run inside it;
   each unit's cache flushed; the seal: rdcuasif.h, RdcuUasClass), unless
   made already or no call into the engine is admitted (the stop begun);
   then the request passed down whatever Suspend answered (question 967),
   as xHCI98 passes it down after its sleep phase (uas_fdo.c 957-966), and
   the request's hold of the device let go. Asleep is the thread's alone
   while it runs. Context: the thread. */
static void FdSleep(UAS_FDO *fdo, PIRP irp)
{
    RDCUCL_INST *inst;
    RDCUCL_STATUS s;
    ULONG answer;
    BOOLEAN optical;
    ULONGLONG start;
    UAS_CMD *ctl, *victim;
    KIRQL irql;

    inst = UasFeEnter(fdo);
    if (inst != NULL) {
        if (!fdo->Asleep) {
            KeAcquireSpinLock(&fdo->Lock, &irql);
            optical = FdOpticalBusy(fdo);
            KeReleaseSpinLock(&fdo->Lock, irql);
            if (optical) {
                start = KeQueryInterruptTime();
                RdcuUasHoldDispatch(inst);
                ctl = UasPdOpticalAbort(fdo, TRUE, &victim);
                if (ctl != NULL) {
                    UasPdWork(fdo, ctl, inst);
                }
                FdOpticalWait(victim, start);
                /* No fresh identity baseline was read in forced rundown. */
                RdcuUasSealDispatch(inst);
                fdo->Asleep = TRUE;
            } else {
                s = RdcuClWhSuspend(fdo->Host, &answer);
                if (s == RDCUCL_OK) {
                    RdcuClWhPowerDeclare(fdo->Host, &fdo->BusPower, answer);
                    fdo->Asleep = TRUE;
                } else {
                    RdcuClUtLog(RDCUCL_UT_ERR, "rdcuasfd: the engine's Suspend not made, status %d\n", (int)s);
                }
            }
        }
        UasFeLeave(fdo);
    }
    PoStartNextPowerIrp(irp);
    /* copied, not skipped: the request was marked pending in this
       driver's location, which the driver below must not take over */
    IoCopyCurrentIrpStackLocationToNext(irp);
    (void)PoCallDriver(fdo->Lower, irp);
    FdRelease(fdo);
}

/* After a set-power back to the working state has completed below: the
   engine's Resume (with the bus's hint) once neither the
   system nor the device state is below working, which lifts its hold and
   starts the commands held meanwhile (question 966). Context: the
   thread. */
static void FdWake(UAS_FDO *fdo)
{
    RDCUCL_INST *inst;
    RDCUCL_STATUS s;
    BOOLEAN low;
    KIRQL irql;

    inst = UasFeEnter(fdo);
    if (inst == NULL) {
        return;
    }
    KeAcquireSpinLock(&fdo->Lock, &irql);
    low = (BOOLEAN)(fdo->PowerLow != 0);
    KeReleaseSpinLock(&fdo->Lock, irql);
    if (fdo->Asleep && !low) {
        fdo->Asleep = FALSE;
        if (fdo->Mapper) {
            KeAcquireSpinLock(&fdo->Lock, &irql);
            fdo->MapperAfterResume = TRUE;
            KeReleaseSpinLock(&fdo->Lock, irql);
        }
        s = RdcuClWhPowerWake(fdo->Host, &fdo->BusPower);
        if (s != RDCUCL_OK) {
            if (fdo->Mapper) {
                KeAcquireSpinLock(&fdo->Lock, &irql);
                fdo->MapperAfterResume = FALSE;
                KeReleaseSpinLock(&fdo->Lock, irql);
            }
            RdcuClUtLog(RDCUCL_UT_ERR, "rdcuasfd: the engine's Resume status %d\n", (int)s);
        }
    }
    UasFeLeave(fdo);
}

/* ------------------------------------------------------------------ */
/* The bus's records (record 0037, sections 17.5 and 17.6)            */
/* ------------------------------------------------------------------ */

/* How the bus answered, folded for rdcuasbr.c. */
static ULONG FdTeleAnswer(NTSTATUS s)
{
    if (NT_SUCCESS(s)) {
        return UAS_BR_ANS_OK;
    }
    if (s == STATUS_NOT_SUPPORTED || s == STATUS_INVALID_DEVICE_REQUEST) {
        return UAS_BR_ANS_UNKNOWN;
    }
    if (s == STATUS_INVALID_PARAMETER) {
        return UAS_BR_ANS_REFUSED;
    }
    return UAS_BR_ANS_OTHER;
}

/* One send of the record rdcuasbr.c built, to the device below, waited
   for 5 s, then cancelled and waited for 5 s more; a send still not
   completed then is given up to its completion, which frees the block, and
   no record is sent again (question 1097, as the URB adapter gives up a
   request whose cancel never ends, question 931). Context: the thread. */
static void FdTeleSend(UAS_FDO *fdo)
{
    UAS_TELE *t = fdo->Tele;
    PIO_STACK_LOCATION next;
    LARGE_INTEGER bound;
    NTSTATUS w;
    BOOLEAN done;
    KIRQL irql;
    ULONG i;

    for (i = 0; i < UAS_BR_WORDS; i++) {
        t->Rec[i] = fdo->Br.Rec[i];
    }
    t->Completed = FALSE;
    t->Status = STATUS_NOT_SUPPORTED;
    KeClearEvent(&t->Done);
    IoInitializeIrp(t->Irp, IoSizeOfIrp(fdo->Lower->StackSize), fdo->Lower->StackSize);
    t->Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    next = IoGetNextIrpStackLocation(t->Irp);
    next->MajorFunction = IRP_MJ_INTERNAL_DEVICE_CONTROL;
    next->Parameters.DeviceIoControl.IoControlCode = UAS_BR_IOCTL;
    next->Parameters.Others.Argument1 = t->Rec;
    IoSetCompletionRoutine(t->Irp, UasBusRequestDone, t, TRUE, TRUE, TRUE);
    (void)IoCallDriver(fdo->Lower, t->Irp);
    bound.QuadPart = -50000000;     /* 5 s, relative, in 100 ns */
    w = KeWaitForSingleObject(&t->Done, Executive, KernelMode, FALSE, &bound);
    if (w == STATUS_TIMEOUT) {
        (void)IoCancelIrp(t->Irp);
        w = KeWaitForSingleObject(&t->Done, Executive, KernelMode, FALSE, &bound);
    }
    if (w == STATUS_TIMEOUT) {
        KeAcquireSpinLock(&t->Lock, &irql);
        done = t->Completed;
        if (!done) {
            t->GivenUp = TRUE;
        }
        KeReleaseSpinLock(&t->Lock, irql);
        if (!done) {
            fdo->Tele = NULL;
            fdo->Br.TeleOff = TRUE;
            fdo->Br.Kind = UAS_BR_NONE;
            RdcuClUtLog(RDCUCL_UT_ERR, "rdcuasfd: the bus's records not sent again, a send never completed\n");
            return;
        }
        /* completed between the wait and the lock: its event is set next */
        (void)KeWaitForSingleObject(&t->Done, Executive, KernelMode, FALSE, NULL);
    }
    UasBrDone(&fdo->Br, FdTeleAnswer(t->Status));
}

/* Once a second while a call into the engine is admitted and neither the
   system nor the device is below working: the engine's counts, ring and
   units read, the record to send built, and sent outside the engine's
   admission. Context: the thread. */
static void FdTelePass(UAS_FDO *fdo)
{
    RDCUCL_INST *inst;
    ULONGLONG now;
    BOOLEAN below;
    ULONG kind;
    KIRQL irql;

    if (fdo->Tele == NULL || fdo->Br.TeleOff || fdo->Asleep) {
        return;
    }
    now = KeQueryInterruptTime();
    if (now - fdo->TeleAt < 10000000) {
        return;
    }
    KeAcquireSpinLock(&fdo->Lock, &irql);
    below = (BOOLEAN)(fdo->PowerLow != 0);
    KeReleaseSpinLock(&fdo->Lock, irql);
    if (below) {
        return;
    }
    inst = UasFeEnter(fdo);
    if (inst == NULL) {
        return;
    }
    fdo->TeleAt = now;
    RdcuUasStats(inst, &fdo->TeleStats);
    RdcuUasFailures(inst, &fdo->TeleFails);
    RdcuUasLunInfo(inst, &fdo->TeleLuns);
    UasFeLeave(fdo);
    kind = UasBrBuild(&fdo->Br, &fdo->TeleStats, &fdo->TeleFails, &fdo->TeleLuns);
    if (kind != UAS_BR_NONE) {
        FdTeleSend(fdo);
    }
}

static void FdMapperAbortDone(RDCUUAS_REQ *req)
{
    UasPdCmdPut((UAS_CMD *)req->Context);
}

/* Select an outstanding request under the front-end lock. The engine
   may complete it before the abort call, so keep its identity live
   through the call and keep the control request live until handback. */
static void FdMapperTick(UAS_FDO *fdo)
{
    RDCUCL_INST *inst;
    UAS_CMD *victim;
    KIRQL irql;
    ULONGLONG now = KeQueryInterruptTime();
    ULONG i;
    ULONG lun = 0;
    BOOLEAN log = FALSE;

    inst = UasFeEnter(fdo);
    if (inst == NULL) {
        return;
    }
    for (;;) {
        victim = NULL;
        KeAcquireSpinLock(&fdo->Lock, &irql);
        for (i = 0; i < fdo->UnitCount && victim == NULL; i++) {
            UAS_PDO *pdo = fdo->Units[i];
            UAS_CMD *cmd;

            for (cmd = pdo->Active; cmd != NULL; cmd = cmd->Next) {
                if (cmd->MapperSubmitted && !cmd->MapperAborted &&
                    now >= cmd->AdmitTick && now - cmd->AdmitTick >= cmd->MapperTotal * 10000000UL) {
                    cmd->MapperAborted = TRUE;
                    (void)InterlockedIncrement(&cmd->Refs);
                    (void)InterlockedIncrement(&cmd->Refs);
                    victim = cmd;
                    lun = pdo->Lun;
                    log = (BOOLEAN)(pdo->MapperDeadlines < 16);
                    if (log) {
                        pdo->MapperDeadlines++;
                    }
                    break;
                }
            }
        }
        KeReleaseSpinLock(&fdo->Lock, irql);
        if (victim == NULL) {
            break;
        }
        victim->MapperAbort.Context = victim;
        victim->MapperAbort.Complete = FdMapperAbortDone;
        if (log) {
            RdcuClUtLog(RDCUCL_UT_INFO, "rdcuasfd: mapper unit %lu opcode %02x reached %lu s, abort\n",
                        (unsigned long)lun, (unsigned)victim->Req.Cdb[0], (unsigned long)victim->MapperTotal);
        }
        if (RdcuUasAbort(inst, &victim->Req, &victim->MapperAbort) != RDCUCL_OK) {
            UasPdCmdPut(victim);
        }
        UasPdCmdPut(victim);
    }
    UasFeLeave(fdo);
}

/* Takes a completed wake before a queued sleep so the next sleep can
   declare for its own bus pass. Otherwise takes the waiting set-power
   requests first, then the requests in order and makes each one's call;
   at the end each request
   still on the list is ended NO_DEVICE (UasPdWork finds no instance once
   the stop has begun) and a set-power still waiting is passed down with no
   Suspend. Context: the system process, PASSIVE_LEVEL, its own thread. */
static VOID FdThread(PVOID ctx)
{
    UAS_FDO *fdo = (UAS_FDO *)ctx;
    UAS_CMD *cmd;
    PIRP down;
    RDCUCL_INST *inst;
    BOOLEAN resume;
    BOOLEAN ending;
    LARGE_INTEGER second;
    KIRQL irql;
    ULONG i;

    for (;;) {
        /* Tick for mapper deadlines even when telemetry is off. */
        second.QuadPart = -10000000;    /* 1 s, relative, in 100 ns */
        (void)KeWaitForSingleObject(&fdo->Wake, Executive, KernelMode, FALSE,
                                    (fdo->Mapper || (fdo->Tele != NULL && !fdo->Br.TeleOff)) ? &second : NULL);
        for (;;) {
            KeAcquireSpinLock(&fdo->Lock, &irql);
            down = NULL;
            cmd = NULL;
            resume = (BOOLEAN)(fdo->ResumeCheck && fdo->PowerLow == 0);
            if (resume) {
                fdo->ResumeCheck = FALSE;
            } else {
                for (i = 0; i < 2 && down == NULL; i++) {
                    down = fdo->PowerDown[i];
                    fdo->PowerDown[i] = NULL;
                    if (down != NULL) {
                        fdo->PowerLow |= i == 0 ? UAS_FE_LOW_SYSTEM : UAS_FE_LOW_DEVICE;
                    }
                }
            }
            if (!resume && down == NULL) {
                cmd = fdo->WorkHead;
                if (cmd != NULL) {
                    fdo->WorkHead = cmd->Next;
                    if (fdo->WorkHead == NULL) {
                        fdo->WorkTail = NULL;
                    }
                } else {
                    resume = fdo->ResumeCheck;
                    fdo->ResumeCheck = FALSE;
                }
            }
            ending = fdo->Ending;
            KeReleaseSpinLock(&fdo->Lock, irql);
            if (down != NULL) {
                FdSleep(fdo, down);
                continue;
            }
            if (cmd != NULL) {
                inst = UasFeEnter(fdo);
                UasPdWork(fdo, cmd, inst);
                if (inst != NULL) {
                    UasFeLeave(fdo);
                }
                continue;
            }
            if (resume) {
                FdWake(fdo);
                continue;
            }
            break;
        }
        if (ending) {
            break;
        }
        if (fdo->Mapper) {
            FdMapperTick(fdo);
        }
        FdTelePass(fdo);
    }
    /* the last act: nothing of fdo is touched after it (question 1003) */
    (void)KeSetEvent(&fdo->Ended, IO_NO_INCREMENT, FALSE);
    (void)PsTerminateSystemThread(STATUS_SUCCESS);
}

/* Made at the start, in the system process; its object referenced so that
   its end can be waited for, or, where the reference fails, its handle
   kept for that wait (as the WDM host's threads, rdcuclwh.c). The WDM
   version is asked here, at PASSIVE_LEVEL, for the join (question 1003):
   2000 and later, and NT under rdc-winwdm's host, answer 1.10; 98 and ME
   answer 1.00 alone (record 0031, section 14, item 1). The bind before it
   (FdBind, RdcuClWhStart) has held the image for the session. */
static BOOLEAN FdThreadStart(UAS_FDO *fdo)
{
    HANDLE h;

    fdo->ThreadObj = NULL;
    fdo->ThreadHandle = NULL;
    fdo->Ending = FALSE;
    fdo->WorkHead = NULL;
    fdo->WorkTail = NULL;
    /* a new engine: a Suspend with no Resume ended with the last one's
       detach (record 0033, question 650; question 968) */
    fdo->PowerDown[0] = NULL;
    fdo->PowerDown[1] = NULL;
    fdo->OpticalQuery = 0;
    fdo->OpticalStopping = FALSE;
    fdo->ResumeCheck = FALSE;
    RdcuClUtSet(&fdo->BusPower, 0, sizeof(fdo->BusPower));
    fdo->Asleep = FALSE;
    fdo->JoinThread = (BOOLEAN)(RdcuPlatIsNt() && IoIsWdmVersionAvailable(1, 0x10));
    KeInitializeEvent(&fdo->Wake, SynchronizationEvent, FALSE);
    KeInitializeEvent(&fdo->Ended, NotificationEvent, FALSE);
    /* the bus's records: a new instance's (question 1099), the first pass
       a second after the start; none where the bus has refused them, or
       with no memory for the block */
    UasBrBind(&fdo->Br);
    fdo->TeleAt = KeQueryInterruptTime();
    fdo->Tele = fdo->Br.TeleOff ? NULL : UasBusRequestNew(fdo->Lower);
    if (!NT_SUCCESS(PsCreateSystemThread(&h, THREAD_ALL_ACCESS, NULL, NULL, NULL, FdThread, fdo))) {
        if (fdo->Tele != NULL) {
            ExFreePool(fdo->Tele);
            fdo->Tele = NULL;
        }
        return FALSE;
    }
    if (NT_SUCCESS(ObReferenceObjectByHandle(h, THREAD_ALL_ACCESS, NULL, KernelMode, &fdo->ThreadObj, NULL))) {
        (void)ZwClose(h);
    } else {
        fdo->ThreadObj = NULL;
        fdo->ThreadHandle = h;
    }
    fdo->ThreadRuns = TRUE;
    return TRUE;
}

/* No request taken from here; the thread ends the ones on its list and
   its end is waited for, as the WDM host joins its own threads (rdcuclwh.c,
   WhJoin; question 1003): the event the thread sets as its last act first;
   then, on NT with WDM 1.10 or later, the thread itself, so that it has
   left the driver's code; elsewhere a pause of 10 ms in its place, for the
   few instructions the thread runs after its event (98 SE never ended a
   wait on a thread's object, record 0031, section 14, question 930); the
   image is held for the session from the bind before the thread was made,
   so a thread still in its last instructions is never unloaded under.
   The object is let go, or the handle closed, either way. Context: the
   system process (a kept handle is a handle of that process). */
static void FdThreadEnd(UAS_FDO *fdo)
{
    LARGE_INTEGER pause;
    KIRQL irql;

    if (!fdo->ThreadRuns) {
        return;
    }
    KeAcquireSpinLock(&fdo->Lock, &irql);
    fdo->Ending = TRUE;
    KeReleaseSpinLock(&fdo->Lock, irql);
    (void)KeSetEvent(&fdo->Wake, IO_NO_INCREMENT, FALSE);
    (void)KeWaitForSingleObject(&fdo->Ended, Executive, KernelMode, FALSE, NULL);
    if (!fdo->JoinThread) {
        pause.QuadPart = -100000;   /* 10 ms, relative, in 100 ns */
        (void)KeDelayExecutionThread(KernelMode, FALSE, &pause);
    }
    if (fdo->ThreadObj != NULL) {
        if (fdo->JoinThread) {
            (void)KeWaitForSingleObject(fdo->ThreadObj, Executive, KernelMode, FALSE, NULL);
        }
        ObDereferenceObject(fdo->ThreadObj);
        fdo->ThreadObj = NULL;
    } else if (fdo->ThreadHandle != NULL) {
        if (fdo->JoinThread) {
            (void)ZwWaitForSingleObject(fdo->ThreadHandle, FALSE, NULL);
        }
        (void)ZwClose(fdo->ThreadHandle);
        fdo->ThreadHandle = NULL;
    }
    /* no send in flight: each was waited for, or given up (FdTeleSend) */
    if (fdo->Tele != NULL) {
        ExFreePool(fdo->Tele);
        fdo->Tele = NULL;
    }
    fdo->ThreadRuns = FALSE;
}

/* ------------------------------------------------------------------ */
/* A drive's own settings (record 0046, section 4)                    */
/* ------------------------------------------------------------------ */

#define FD_NAME_MAX 64

/* One setting's stored value in the device's own key, which rdcuas.inf's
   hardware sections write: a REG_DWORD, or a REG_BINARY of 4 bytes as a
   Windows 98 INF writes a number (the storage front end's WdReadOne,
   rdcumswd.c); FALSE when there is none of that form. */
static BOOLEAN FdReadOne(HANDLE key, const char *name, ULONG *value)
{
    WCHAR w[FD_NAME_MAX];
    UNICODE_STRING us;
    ULONG buf[(sizeof(KEY_VALUE_PARTIAL_INFORMATION) + sizeof(ULONG) + sizeof(ULONG) - 1) / sizeof(ULONG)];
    PKEY_VALUE_PARTIAL_INFORMATION kv = (PKEY_VALUE_PARTIAL_INFORMATION)buf;
    ULONG got = 0;
    ULONG n;

    for (n = 0; name[n] != 0; n++) {
        if (n >= FD_NAME_MAX || (UCHAR)name[n] >= 0x80) {
            return FALSE;
        }
        w[n] = (WCHAR)(UCHAR)name[n];
    }
    us.Buffer = w;
    us.Length = (USHORT)(n * sizeof(WCHAR));
    us.MaximumLength = us.Length;
    if (!NT_SUCCESS(ZwQueryValueKey(key, &us, KeyValuePartialInformation, kv, sizeof(buf), &got))) {
        return FALSE;
    }
    if ((kv->Type != REG_DWORD && kv->Type != REG_BINARY) || kv->DataLength != sizeof(ULONG)) {
        return FALSE;
    }
    *value = (ULONG)kv->Data[0] | ((ULONG)kv->Data[1] << 8) | ((ULONG)kv->Data[2] << 16) |
             ((ULONG)kv->Data[3] << 24);
    return TRUE;
}

/* START runs serially. A later install can change the key while the
   object still owns a child family, so retain the first selection. */
static void FdMapper(UAS_FDO *fdo, ULONG value, BOOLEAN found)
{
    if (fdo->MapperLatched) {
        if (value != fdo->MapperValue) {
            RdcuClUtLog(RDCUCL_UT_INFO, "rdcuasfd: changed RdcUsbUasMapper %lu ignored until AddDevice\n",
                        (unsigned long)value);
        }
        return;
    }
    fdo->MapperValue = value;
    fdo->Mapper = (BOOLEAN)(RdcuPlatIsVmm() && value == 1);
    fdo->MapperLatched = TRUE;
    if (!RdcuPlatIsVmm()) {
        if (found) {
            RdcuClUtLog(RDCUCL_UT_INFO, "rdcuasfd: RdcUsbUasMapper ignored on NT\n");
        }
    } else {
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcuasfd: %s mode, RdcUsbUasMapper %lu (%s)\n",
                    fdo->Mapper ? "mapper" : "own-IOS", (unsigned long)value, found ? "hardware key" : "default");
    }
}

static BOOLEAN UasFeSrbChildren(UAS_FDO *fdo)
{
    return (BOOLEAN)(!RdcuPlatIsVmm() || fdo->Mapper);
}

/* The values of the engine's settings, in the class table's order, each
   its default where none is stored (question 1019): the WDM host copies
   them and holds each to its range, and the engine reads them at its
   Attach. NULL with no setting or no memory, the host then taking every
   default. The field settings fall back to the machine key. Context:
   PASSIVE, the start request. */
static ULONG *FdSettings(UAS_FDO *fdo, const RDCUCL_CLASS *cls, ULONG *requestKB)
{
    ULONG *v;
    HANDLE key = NULL;
    BOOLEAN open;
    BOOLEAN found;
    ULONG mapper = 0;
    ULONG i;

    open = (BOOLEAN)NT_SUCCESS(IoOpenDeviceRegistryKey(fdo->Pdo, PLUGPLAY_REGKEY_DEVICE, KEY_READ, &key));
    found = (BOOLEAN)(open && FdReadOne(key, "RdcUsbUasMapper", &mapper));
    FdMapper(fdo, mapper, found);
    *requestKB = 0;
#if !defined(_WIN64)
    if (!fdo->Mapper && UasFvNative()) {
        (void)UasReadFieldSetting(open ? key : NULL, "RdcUsbUasMaxRequestKB", requestKB);
    }
#endif
    v = cls->SettingCount != 0 ?
        (ULONG *)ExAllocatePoolWithTag(NonPagedPool, cls->SettingCount * sizeof(ULONG), UAS_FE_TAG) : NULL;
    for (i = 0; v != NULL && i < cls->SettingCount; i++) {
        const char *name = cls->Settings[i].Name;
        const char *source = "default";

        v[i] = cls->Settings[i].Default;
        if (i >= RDCUUAS_SET_MAX_COMMANDS && i <= RDCUUAS_SET_MAX_PIECE_KB) {
            source = UasReadFieldSetting(open ? key : NULL, name, &v[i]);
        } else if (open && FdReadOne(key, name, &v[i])) {
            source = "hardware key";
        }
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcuasfd: setting %s %lu (%s)\n",
                    name, (unsigned long)v[i], source);
    }
    if (open) {
        (void)ZwClose(key);
    }
    return v;
}

/* ------------------------------------------------------------------ */
/* The engine bound and stopped                                       */
/* ------------------------------------------------------------------ */

static NTSTATUS FdStatusOf(RDCUCL_STATUS s)
{
    switch (s) {
    case RDCUCL_OK:
        return STATUS_SUCCESS;
    case RDCUCL_E_NOMEM:
        return STATUS_INSUFFICIENT_RESOURCES;
    case RDCUCL_E_GONE:
        return STATUS_NO_SUCH_DEVICE;
    default:
        return STATUS_UNSUCCESSFUL;
    }
}

/* Reuse an SRB child for the same listed number. Mapper publication
   further qualifies each inquiry before making or marking a PDO present. */
static void FdUnits(UAS_FDO *fdo, const RDCUUAS_LUN_INFO *info)
{
    BOOLEAN seen[RDCUUAS_MAX_LUNS];
    BOOLEAN optical[RDCUUAS_MAX_LUNS];
    UAS_PDO *pdo;
    KIRQL irql;
    ULONG i;
    ULONG j;

    if (!UasFeSrbChildren(fdo)) {
        for (i = 0; i < info->Count && i < RDCUUAS_MAX_LUNS; i++) {
            RdcuClUtLog(RDCUCL_UT_INFO, "rdcuasfd: unit %lu, type %02x, no unit device under VMM\n",
                        (unsigned long)info->Lun[i], (unsigned)(info->Inquiry[i][0] & 0x1F));
        }
        return;
    }
    for (j = 0; j < RDCUUAS_MAX_LUNS; j++) {
        seen[j] = FALSE;
        optical[j] = FALSE;
    }
    for (i = 0; i < info->Count && i < RDCUUAS_MAX_LUNS; i++) {
        /* RdcuUasLunInfo lists only LUNs with a successful INQUIRY. */
        if (fdo->Mapper && !UasFeMapperPublishes(info->Inquiry[i])) {
            RdcuClUtLog(RDCUCL_UT_INFO, "rdcuasfd: mapper omits unit %lu, type %02x, RMB %u\n",
                        (unsigned long)info->Lun[i], (unsigned)(info->Inquiry[i][0] & 0x1F),
                        (unsigned)(info->Inquiry[i][1] >> 7));
            continue;
        }
        KeAcquireSpinLock(&fdo->Lock, &irql);
        for (j = 0; j < fdo->UnitCount && fdo->Units[j]->Lun != info->Lun[i]; j++) {
        }
        if (j < fdo->UnitCount) {
            seen[j] = TRUE;
            optical[j] = (BOOLEAN)((info->Inquiry[i][0] & 0x1F) == RDCU_OM_PDT);
        }
        KeReleaseSpinLock(&fdo->Lock, irql);
        if (j < fdo->UnitCount || fdo->UnitCount >= RDCUUAS_MAX_LUNS) {
            continue;
        }
        if (!NT_SUCCESS(UasPdCreate(fdo, info->Lun[i], info->Inquiry[i], &pdo))) {
            RdcuClUtLog(RDCUCL_UT_ERR, "rdcuasfd: no device for unit %lu\n", (unsigned long)info->Lun[i]);
            continue;
        }
        KeAcquireSpinLock(&fdo->Lock, &irql);
        seen[fdo->UnitCount] = TRUE;
        optical[fdo->UnitCount] = (BOOLEAN)((info->Inquiry[i][0] & 0x1F) == RDCU_OM_PDT);
        fdo->Units[fdo->UnitCount++] = pdo;
        KeReleaseSpinLock(&fdo->Lock, irql);
    }
    KeAcquireSpinLock(&fdo->Lock, &irql);
    for (j = 0; j < fdo->UnitCount; j++) {
        fdo->Units[j]->Present = seen[j];
        fdo->Units[j]->ProbedOptical = optical[j];
    }
    KeReleaseSpinLock(&fdo->Lock, irql);
}

/* ------------------------------------------------------------------ */
/* The SCSI port number (record 0037, section 13)                     */
/* ------------------------------------------------------------------ */

/* A device's name, base and n's decimal digits, into buf (32 WCHARs, base
   at most 21 characters); its length in WCHARs returned. */
USHORT UasFeName(WCHAR *buf, const char *base, ULONG n)
{
    WCHAR digits[10];
    USHORT i = 0;
    USHORT d = 0;

    while (base[i] != 0) {
        buf[i] = (WCHAR)base[i];
        i++;
    }
    do {
        digits[d++] = (WCHAR)(L'0' + n % 10);
        n /= 10;
    } while (n != 0);
    while (d > 0) {
        buf[i++] = digits[--d];
    }
    buf[i] = 0;
    return i;
}

/* The count raised to n + 1 unless already past n, by one exchange, so
   that two devices of this driver starting at once cannot lower it: the
   one that read the count before the other raised it finds the exchange
   refused, reads it again and stops (question 927). Context: any. */
static void FdCountPast(ULONG *count, ULONG n)
{
    LONG seen;

    for (;;) {
        seen = *(volatile LONG *)count;
        if ((ULONG)seen > n) {
            return;
        }
        if (InterlockedCompareExchange((PLONG)count, (LONG)(n + 1), seen) == seen) {
            return;
        }
    }
}

/* The function device's own SCSI port number on NT, taken at its first
   start (question 926): N the first number for which \Device\ScsiPortN can
   be made, the name held by a device of this driver's that takes no
   request, so that no other driver taking numbers by name, the storage
   front end's NT side (rdcumsnp.c) included, can take the same one at once
   (question 928); the system's count of SCSI ports raised past it, as
   WINUSB 1.4's NT side raises it (question 927). With no number free the
   start goes on and the units answer no address. Nothing under VMM, where
   no unit device is made. Context: PASSIVE, the start request. */
static void FdPortTake(UAS_FDO *fdo)
{
    WCHAR name[32];
    UNICODE_STRING u;
    PDEVICE_OBJECT d = NULL;
    UAS_CONFIG_COUNTS *counts;
    UAS_PORT *port;
    NTSTATUS s = STATUS_OBJECT_NAME_COLLISION;
    ULONG n;

    if (fdo->PortDev != NULL || RdcuPlatIsVmm()) {
        return;
    }
    for (n = 0; n < UAS_PORTS_MAX; n++) {
        u.Length = (USHORT)(UasFeName(name, "\\Device\\ScsiPort", n) * sizeof(WCHAR));
        u.MaximumLength = (USHORT)(u.Length + sizeof(WCHAR));
        u.Buffer = name;
        s = IoCreateDevice(UasFeDriver, sizeof(UAS_PORT), &u, FILE_DEVICE_CONTROLLER, 0, FALSE, &d);
        if (s != STATUS_OBJECT_NAME_COLLISION) {
            break;
        }
    }
    if (!NT_SUCCESS(s)) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcuasfd: no SCSI port number (%08lx): the units answer no address\n",
                    (unsigned long)s);
        return;
    }
    port = (UAS_PORT *)d->DeviceExtension;
    port->Kind = UAS_FE_KIND_PORT;
    port->Number = n;
    d->Flags &= ~DO_DEVICE_INITIALIZING;
    counts = (UAS_CONFIG_COUNTS *)IoGetConfigurationInformation();
    if (counts != NULL) {
        FdCountPast(&counts->ScsiPortCount, n);
    }
    fdo->PortNumber = n;
    fdo->PortDev = d;
    RdcuClUtLog(RDCUCL_UT_INFO, "rdcuasfd: SCSI port number %lu\n", (unsigned long)n);
}

/* The number given back at the function device's removal: its device
   deleted (the count is not lowered, as WINUSB 1.4 never lowers it). */
static void FdPortGive(UAS_FDO *fdo)
{
    if (fdo->PortDev != NULL) {
        IoDeleteDevice(fdo->PortDev);
        fdo->PortDev = NULL;
    }
}

/* ------------------------------------------------------------------ */
/* The serial (record 0046, section 5)                                */
/* ------------------------------------------------------------------ */

#define FD_SERIAL_ROOM      255UL       /* a string descriptor's largest, bLength one byte */
#define FD_SERIAL_MS        5000UL

typedef struct {
    UAS_FDO            *Fdo;
    RDCUCL_HOST        *Host;
} FD_SERIAL_CALL;

/* On the instance's executor, between two work entries (RdcuClWhCall), so
   that no call of the engine's on the function runs beside it (question
   1021): the device descriptor's iSerialNumber (USB 2.0 9.6.1) and, where
   it is not 0, that string descriptor in language 0409h (9.4.3, 9.6.7), as
   xHCI98's uasReadSerial keeps it: each character above 20h and below 7Fh
   as it is, any other '_', at most UAS_SERIAL_MAX - 1. Empty where the
   device has none or the read fails. */
static void FdSerialFn(RDCUCL_INST *inst, PVOID context)
{
    FD_SERIAL_CALL *c = (FD_SERIAL_CALL *)context;
    char *serial = c->Fdo->Serial;
    RDCUCL_DEV *dev;
    RDCUCL_DEV_INFO info;
    UCHAR setup[8];
    UCHAR *buf;
    ULONG room = FD_SERIAL_ROOM;
    ULONG max = 0;
    ULONG got = 0;
    ULONG i;
    ULONG n = 0;
    USHORT ch;

    (void)inst;
    serial[0] = 0;
    dev = RdcuClWhDev(c->Host);
    if (dev == NULL || RdcuClDevInfo(dev, &info) != RDCUCL_OK) {
        return;
    }
    /* the vendor and product with it, for the units' log on 98 and ME */
    c->Fdo->Vendor = (USHORT)(info.Device[8] | (info.Device[9] << 8));
    c->Fdo->Product = (USHORT)(info.Device[10] | (info.Device[11] << 8));
    if (info.Device[16] == 0) {
        return;
    }
    if (RdcuClDevQuery(dev, RDCUCL_Q_MAX_CONTROL, &max) == RDCUCL_OK && max < room) {
        room = max;
    }
    if (room < 4) {
        return;
    }
    buf = (UCHAR *)ExAllocatePoolWithTag(NonPagedPool, FD_SERIAL_ROOM, UAS_FE_TAG);
    if (buf == NULL) {
        return;
    }
    setup[0] = 0x80;                    /* device to host, standard, device */
    setup[1] = 0x06;                    /* GET_DESCRIPTOR */
    setup[2] = info.Device[16];         /* the index */
    setup[3] = 0x03;                    /* STRING */
    setup[4] = 0x09;                    /* language 0409h */
    setup[5] = 0x04;
    setup[6] = (UCHAR)room;
    setup[7] = (UCHAR)(room >> 8);
    if (RdcuClDevControl(dev, setup, buf, room, FD_SERIAL_MS, &got) == RDCUCL_OK && got >= 2 && got <= room &&
        buf[1] == 0x03) {
        if (got > buf[0]) {
            got = buf[0];
        }
        for (i = 2; i + 1 < got && n < UAS_SERIAL_MAX - 1; i += 2) {
            ch = (USHORT)(buf[i] | (buf[i + 1] << 8));
            serial[n++] = (char)((ch > 0x20 && ch < 0x7F) ? ch : '_');
        }
    }
    serial[n] = 0;
    ExFreePool(buf);
}

/* The serial read once for this start; empty where the host runs no call. */
static void FdSerial(UAS_FDO *fdo, RDCUCL_HOST *host)
{
    FD_SERIAL_CALL c;
    RDCUCL_STATUS s;

    c.Fdo = fdo;
    c.Host = host;
    fdo->Serial[0] = 0;
    s = RdcuClWhCall(host, FdSerialFn, &c);
    if (s != RDCUCL_OK) {
        fdo->Serial[0] = 0;
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcuasfd: the serial not read, status %d\n", (int)s);
    } else {
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcuasfd: serial \"%s\"\n", fdo->Serial);
    }
}

/* Keep the shared bus and device policy within the mapper command limit. */
static ULONG FdPolicy(PVOID context, const UCHAR *device, ULONG ceiling)
{
    UAS_WDM_POLICY *policy = (UAS_WDM_POLICY *)context;

    return UasWdmPolicy(context, device, RdcuUasFmPipeCeiling(policy->Mapper, ceiling));
}

/* The engine bound on the started device, the thread made, the serial
   read, the units made and calls admitted. Context: the start request, in
   the system process (rdcuclwh.h, RdcuClWhStart). */
static NTSTATUS FdBind(UAS_FDO *fdo)
{
    UAS_WDM_POLICY policy;
    RDCUCL_HOST *host = NULL;
    RDCUUAS_LUN_INFO info;
    RDCUCL_INST *inst;
    RDCUCL_STATUS s;
    ULONG *values;
    KIRQL irql;

    /* the drive's settings, copied by the host (rdcuclwh.h) */
    values = FdSettings(fdo, &RdcuUasClass, &policy.MaxRequestKB);
    policy.MaxPieceKB = values != NULL ? values[RDCUUAS_SET_MAX_PIECE_KB] : 0;
    s = RdcuClWhCreate(&RdcuUasClass, values, &host);
    if (values != NULL) {
        ExFreePool(values);
    }
    if (s != RDCUCL_OK) {
        return FdStatusOf(s);
    }
#if RDCU_AW_INLINE_RETIRE && !defined(_WIN64)
    /* DriverEntry has already published the loader-selected IOS side. */
    if (!fdo->Mapper && UasFvNative()) {
        RdcuClWhUseInlineRetire(host);
    }
#endif
    if (RdcuPlatIsNt()) {
        RdcuClWhEnableHandback(host);
    }
    policy.Lower = fdo->Lower;
    policy.Pdo = fdo->Pdo;
    policy.Mapper = fdo->Mapper;
    policy.Telemetry = &fdo->Br;
    s = RdcuClWhStartSized(host, fdo->Lower, NULL, RDCUCL_WH_IF_MATCH, FdPolicy, &policy);
    if (s != RDCUCL_OK) {
        RdcuClWhDelete(host);
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcuasfd: the UAS engine was not bound, status %d\n", (int)s);
        return FdStatusOf(s);
    }
    inst = RdcuClWhInst(host);
    if (!FdThreadStart(fdo)) {
        RdcuClWhStop(host);
        RdcuClWhDelete(host);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    FdPortTake(fdo);
    FdSerial(fdo, host);
    RdcuUasLunInfo(inst, &info);
    FdUnits(fdo, &info);
    KeAcquireSpinLock(&fdo->Lock, &irql);
    fdo->Host = host;
    fdo->Inst = inst;
    fdo->Users = 0;
    fdo->Stopping = FALSE;
    fdo->MaxTransfer = info.MaxTransfer;
    fdo->MapperAfterResume = FALSE;
    fdo->Streamed = info.Streamed;
    /* a started device is working (question 968) */
    fdo->PowerLow = 0;
    KeReleaseSpinLock(&fdo->Lock, irql);
    RdcuClUtLog(RDCUCL_UT_INFO, "rdcuasfd: UAS engine bound, %lu units, largest command %lu, %s\n",
                (unsigned long)info.Count, (unsigned long)info.MaxTransfer,
                info.Streamed ? "streamed" : "streamless");
    if (!RdcuPlatIsVmm()) {
        IoInvalidateDeviceRelations(fdo->Pdo, BusRelations);
    }
#if !defined(_WIN64)
    /* on 98 and ME the unit core over the engine, now that calls into the
       engine are admitted (record 0047, section 5) */
    if (!UasFeSrbChildren(fdo)) {
        UasFvBind(fdo, &info, policy.MaxPieceKB);
    }
#endif
    return STATUS_SUCCESS;
}

/* Context: DISPATCH_LEVEL or below with the FDO lock held. */
static BOOLEAN FdOptical(UAS_FDO *fdo);

/* Close optical admission before either rundown or the worker join.
   Context: PASSIVE_LEVEL, no lock held on entry. */
static void FdOpticalRemove(UAS_FDO *fdo, BOOLEAN surprise)
{
    RDCUCL_INST *inst;
    UAS_CMD *ctl, *victim;
    BOOLEAN optical;
    KIRQL irql;

    if (RdcuPlatIsVmm()) {
        return;
    }
    inst = UasFeEnter(fdo);
    if (inst == NULL) {
        return;
    }
    KeAcquireSpinLock(&fdo->Lock, &irql);
    optical = FdOptical(fdo);
    if (optical) {
        fdo->OpticalStopping = TRUE;
    }
    KeReleaseSpinLock(&fdo->Lock, irql);
    if (optical && surprise) {
        RdcuUasDepart(inst);
    } else if (optical) {
        ULONGLONG start = KeQueryInterruptTime();

        RdcuUasHoldDispatch(inst);
        ctl = UasPdOpticalAbort(fdo, FALSE, &victim);
        if (ctl != NULL && !UasFeQueueWork(fdo, ctl)) {
            UasPdEndCmd(ctl, RDCUUAS_SRB_NO_DEVICE);
            UasPdCmdPut(victim);
        } else {
            FdOpticalWait(victim, start);
        }
        RdcuUasDepart(inst);
    }
    UasFeLeave(fdo);
}

/* No call into the engine admitted from here; the thread's list ended
   and its end waited for, the calls in flight waited for, then the engine
   detached (its Detach ends every request NO_DEVICE, those its hold of a
   unit keeps included) and the host freed. Nothing when none is bound.
   Context: the stop or removal request, in the system process. */
static void FdUnbind(UAS_FDO *fdo)
{
    RDCUCL_HOST *host;
    BOOLEAN wait;
    KIRQL irql;

    KeAcquireSpinLock(&fdo->Lock, &irql);
    host = fdo->Host;
    if (host != NULL) {
        fdo->Inst = NULL;
        fdo->Stopping = TRUE;
        KeClearEvent(&fdo->NoUsers);
    }
    KeReleaseSpinLock(&fdo->Lock, irql);
    if (host == NULL) {
        return;
    }
    FdThreadEnd(fdo);
    RdcuClWhPowerWithdraw(host, &fdo->BusPower);
    KeAcquireSpinLock(&fdo->Lock, &irql);
    wait = (BOOLEAN)(fdo->Users != 0);
    KeReleaseSpinLock(&fdo->Lock, irql);
    if (wait) {
        UasFeWaitSignal(&fdo->NoUsers);
    }
    RdcuClWhStop(host);
    RdcuClWhDelete(host);
#if !defined(_WIN64)
    /* the unit core's instance after the engine (record 0047, section 5):
       every command it sent answered by the engine's Detach, its own
       Detach telling the side its units leave */
    if (!UasFeSrbChildren(fdo)) {
        UasFvUnbind(fdo);
    }
#endif
    KeAcquireSpinLock(&fdo->Lock, &irql);
    fdo->Host = NULL;
    fdo->Stopping = FALSE;
    KeReleaseSpinLock(&fdo->Lock, irql);
}

/* ------------------------------------------------------------------ */
/* Plug and Play and power of the function device                     */
/* ------------------------------------------------------------------ */

static NTSTATUS FdStarted(PDEVICE_OBJECT dev, PIRP irp, PVOID ctx)
{
    (void)dev;
    (void)irp;
    (void)KeSetEvent((PKEVENT)ctx, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

/* The request passed down and waited for; it stays this driver's to
   complete. */
static NTSTATUS FdDownWait(UAS_FDO *fdo, PIRP irp)
{
    KEVENT done;
    NTSTATUS s;

    KeInitializeEvent(&done, NotificationEvent, FALSE);
    IoCopyCurrentIrpStackLocationToNext(irp);
    IoSetCompletionRoutine(irp, FdStarted, &done, TRUE, TRUE, TRUE);
    s = IoCallDriver(fdo->Lower, irp);
    if (s == STATUS_PENDING) {
        UasFeWaitSignal(&done);
        s = irp->IoStatus.Status;
    }
    return s;
}

static NTSTATUS FdDown(UAS_FDO *fdo, PIRP irp)
{
    IoSkipCurrentIrpStackLocation(irp);
    return IoCallDriver(fdo->Lower, irp);
}

/* The present units' devices, each referenced, added to a list the
   request already carries (record 0037, section 8): taken under the lock
   into a list on the stack, then copied into the paged list with the lock
   let go. Context: PASSIVE. */
static NTSTATUS FdBusRelations(UAS_FDO *fdo, PIRP irp)
{
    PDEVICE_RELATIONS old = (PDEVICE_RELATIONS)irp->IoStatus.Information;
    PDEVICE_RELATIONS rel;
    PDEVICE_OBJECT units[RDCUUAS_MAX_LUNS];
    ULONG had = (old != NULL) ? old->Count : 0;
    ULONG count = 0;
    ULONG n;
    ULONG i;
    KIRQL irql;

    rel = (PDEVICE_RELATIONS)ExAllocatePoolWithTag(PagedPool,
              sizeof(DEVICE_RELATIONS) + (had + RDCUUAS_MAX_LUNS) * sizeof(PDEVICE_OBJECT), UAS_FE_TAG);
    if (rel == NULL) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    for (n = 0; n < had; n++) {
        rel->Objects[n] = old->Objects[n];
    }
    KeAcquireSpinLock(&fdo->Lock, &irql);
    for (i = 0; i < fdo->UnitCount; i++) {
        if (fdo->Units[i]->Present) {
            ObReferenceObject(fdo->Units[i]->Self);
            units[count++] = fdo->Units[i]->Self;
        }
    }
    KeReleaseSpinLock(&fdo->Lock, irql);
    for (i = 0; i < count; i++) {
        rel->Objects[n++] = units[i];
    }
    rel->Count = n;
    if (old != NULL) {
        ExFreePool(old);
    }
    irp->IoStatus.Information = (ULONG_PTR)rel;
    return STATUS_SUCCESS;
}

/* At the function device's removal: each unit's dispatches run down and
   the unit cut off from the function device, then its device deleted where
   its own removal has come; one whose removal has not come (a surprise
   removal whose handles are still open) is left for its own removal to
   delete, and one a kept request reaches is left (question 704). */
static void FdDeleteUnits(UAS_FDO *fdo)
{
    UAS_PDO *pdo;
    KIRQL irql;

    for (;;) {
        KeAcquireSpinLock(&fdo->Lock, &irql);
        pdo = NULL;
        if (fdo->UnitCount != 0) {
            pdo = fdo->Units[--fdo->UnitCount];
            fdo->Units[fdo->UnitCount] = NULL;
        }
        KeReleaseSpinLock(&fdo->Lock, irql);
        if (pdo == NULL) {
            return;
        }
        UasPdRundown(pdo);
        if (pdo->Kept || !pdo->Removed) {
            continue;
        }
        IoDeleteDevice(pdo->Self);
    }
}

/* Context: DISPATCH_LEVEL or below with the FDO lock held. The published
   Inquiry snapshot is immutable. Active entries persist through handback. */
static BOOLEAN FdOptical(UAS_FDO *fdo)
{
    ULONG i;

    for (i = 0; i < fdo->UnitCount; ++i) {
        if (fdo->Units[i]->ProbedOptical && fdo->Units[i]->Present) {
            return TRUE;
        }
    }
    return FALSE;
}

static NTSTATUS FdPnp(UAS_FDO *fdo, PIRP irp)
{
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(irp);
    NTSTATUS s;
    KIRQL irql;
    UAS_FDO **at;

    if (!FdHold(fdo)) {
        return UasFeComplete(irp, STATUS_DELETE_PENDING, 0);
    }
    switch (sl->MinorFunction) {
    case IRP_MN_START_DEVICE:
        s = FdDownWait(fdo, irp);
        if (NT_SUCCESS(s)) {
            s = FdBind(fdo);
        }
        (void)UasFeComplete(irp, s, 0);
        FdRelease(fdo);
        return s;

    case IRP_MN_SURPRISE_REMOVAL:
    case IRP_MN_STOP_DEVICE:
        FdOpticalRemove(fdo, (BOOLEAN)(sl->MinorFunction == IRP_MN_SURPRISE_REMOVAL));
        FdUnbind(fdo);
        irp->IoStatus.Status = STATUS_SUCCESS;
        s = FdDown(fdo, irp);
        FdRelease(fdo);
        return s;

    case IRP_MN_QUERY_REMOVE_DEVICE:
    case IRP_MN_QUERY_STOP_DEVICE:
        if (!RdcuPlatIsVmm()) {
            BOOLEAN busy;
            KIRQL irql;

            KeAcquireSpinLock(&fdo->Lock, &irql);
            busy = FdOpticalBusy(fdo);
            KeReleaseSpinLock(&fdo->Lock, irql);
            if (busy) {
                (void)UasFeComplete(irp, STATUS_DEVICE_BUSY, 0);
                FdRelease(fdo);
                return STATUS_DEVICE_BUSY;
            }
        }
        /* fall through */
    case IRP_MN_CANCEL_STOP_DEVICE:
    case IRP_MN_CANCEL_REMOVE_DEVICE:
        irp->IoStatus.Status = STATUS_SUCCESS;
        s = FdDown(fdo, irp);
        FdRelease(fdo);
        return s;

    case IRP_MN_QUERY_DEVICE_RELATIONS:
        if (sl->Parameters.QueryDeviceRelations.Type == BusRelations && UasFeSrbChildren(fdo)) {
            s = FdBusRelations(fdo, irp);
            if (!NT_SUCCESS(s)) {
                (void)UasFeComplete(irp, s, irp->IoStatus.Information);
                FdRelease(fdo);
                return s;
            }
            irp->IoStatus.Status = STATUS_SUCCESS;
        }
#if !defined(_WIN64)
        /* under VMM the side's children (record 0047, section 7) */
        if (sl->Parameters.QueryDeviceRelations.Type == BusRelations && !UasFeSrbChildren(fdo) &&
            !UasFvRelations(fdo, irp)) {
            (void)UasFeComplete(irp, STATUS_INSUFFICIENT_RESOURCES, irp->IoStatus.Information);
            FdRelease(fdo);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
#endif
        s = FdDown(fdo, irp);
        FdRelease(fdo);
        return s;

    case IRP_MN_REMOVE_DEVICE:
        /* no request of the device admitted from here; the engine
           detached (98 sends no surprise removal), the request passed
           down, the requests in flight waited for (this one's hold and
           the device's own), the units' devices deleted, then this one,
           but for what a kept request reaches (question 704) */
        fdo->Removed = TRUE;
        FdOpticalRemove(fdo, FALSE);
        FdUnbind(fdo);
#if !defined(_WIN64)
        /* the side's children that are left, once the unit core's
           instance is stopped, while this device stands */
        if (!UasFeSrbChildren(fdo)) {
            UasFvGone(fdo);
        }
#endif
        irp->IoStatus.Status = STATUS_SUCCESS;
        s = FdDown(fdo, irp);
        FdRelease(fdo);
        FdRelease(fdo);
        UasFeWaitSignal(&fdo->NoHolds);
        KeAcquireSpinLock(&FdListLock, &irql);
        for (at = &FdList; *at != NULL && *at != fdo; at = &(*at)->Next) {
        }
        if (*at != NULL) {
            *at = fdo->Next;
        }
        KeReleaseSpinLock(&FdListLock, irql);
        FdDeleteUnits(fdo);
        FdPortGive(fdo);
        IoDetachDevice(fdo->Lower);
        if (!fdo->Kept) {
            IoDeleteDevice(fdo->Self);
        }
        return s;

    default:
        s = FdDown(fdo, irp);
        FdRelease(fdo);
        return s;
    }
}

/* A set-power back to the working state completed below (at DISPATCH_LEVEL
   or below), low its UAS_FE_LOW_* bit: the state taken as working only
   when the driver below succeeded (a failed one leaves it below working,
   so no resume follows it), before the next power request is let go; the
   thread asked to look for a resume (FdWake), as xHCI98 asks for its wake
   check from its completion (uas_fdo.c 928-940); and the request's hold of
   the device, kept for this routine, let go. */
static NTSTATUS FdPowerUpDone(UAS_FDO *fdo, PIRP irp, ULONG low)
{
    BOOLEAN wake;
    KIRQL irql;

    if (irp->PendingReturned) {
        IoMarkIrpPending(irp);
    }
    KeAcquireSpinLock(&fdo->Lock, &irql);
    if (NT_SUCCESS(irp->IoStatus.Status)) {
        fdo->PowerLow &= ~low;
        fdo->OpticalQuery &= ~low;
    }
    wake = (BOOLEAN)(fdo->ThreadRuns && !fdo->Ending);
    if (wake) {
        fdo->ResumeCheck = TRUE;
    }
    KeReleaseSpinLock(&fdo->Lock, irql);
    PoStartNextPowerIrp(irp);
    if (wake) {
        (void)KeSetEvent(&fdo->Wake, IO_NO_INCREMENT, FALSE);
    }
    FdRelease(fdo);
    return STATUS_SUCCESS;
}

static NTSTATUS FdPowerUpSystem(PDEVICE_OBJECT dev, PIRP irp, PVOID ctx)
{
    (void)dev;
    return FdPowerUpDone((UAS_FDO *)ctx, irp, UAS_FE_LOW_SYSTEM);
}

static NTSTATUS FdPowerUpDevice(PDEVICE_OBJECT dev, PIRP irp, PVOID ctx)
{
    (void)dev;
    return FdPowerUpDone((UAS_FDO *)ctx, irp, UAS_FE_LOW_DEVICE);
}

/* Context: DISPATCH_LEVEL or below, no lock held on entry. A successful
   query keeps its admission hold until the working state is reaffirmed. */
static NTSTATUS FdOpticalQueryDone(PDEVICE_OBJECT dev, PIRP irp, PVOID ctx)
{
    UAS_FDO *fdo = (UAS_FDO *)ctx;
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(irp);
    KIRQL irql;

    (void)dev;
    if (irp->PendingReturned) {
        IoMarkIrpPending(irp);
    }
    if (!NT_SUCCESS(irp->IoStatus.Status)) {
        KeAcquireSpinLock(&fdo->Lock, &irql);
        fdo->OpticalQuery &= ~(sl->Parameters.Power.Type == SystemPowerState ?
                              UAS_FE_LOW_SYSTEM : UAS_FE_LOW_DEVICE);
        KeReleaseSpinLock(&fdo->Lock, irql);
    }
    FdRelease(fdo);
    return STATUS_SUCCESS;
}

/* Power of the function device (record 0037, section 15; questions 965 to
   968). A set-power of the system below the working state, or of the
   device below D0, is marked pending and given to the thread, which
   suspends the engine before it passes the request down (FdSleep), so
   that nothing of the engine's is in flight below a device leaving D0
   beyond what Suspend's bound leaves; a set-power back to the working
   state or D0 goes down with FdPowerUpDone, after which the thread resumes
   the engine. With no thread running (no engine bound, or its stop begun), and
   for every other power request, passed down as it is. The states set are
   kept in PowerLow whether or not an engine is bound, for a queued
   power-down when the worker takes it. Context: the power
   request's (PASSIVE_LEVEL on a device that is DO_POWER_PAGABLE, up to
   DISPATCH_LEVEL otherwise): nothing here waits. */
static NTSTATUS FdPower(UAS_FDO *fdo, PIRP irp)
{
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(irp);
    NTSTATUS s;
    ULONG low = 0;
    ULONG slot = 0;
    BOOLEAN down = FALSE;
    BOOLEAN queued;
    KIRQL irql;

    if (!FdHold(fdo)) {
        PoStartNextPowerIrp(irp);
        return UasFeComplete(irp, STATUS_DELETE_PENDING, 0);
    }
    if (sl->MinorFunction == IRP_MN_QUERY_POWER && !RdcuPlatIsVmm()) {
        BOOLEAN busy;
        BOOLEAN optical;
        ULONG hold = 0;

        if (sl->Parameters.Power.Type == SystemPowerState &&
            (sl->Parameters.Power.State.SystemState == PowerSystemSleeping3 ||
             sl->Parameters.Power.State.SystemState == PowerSystemHibernate)) {
            hold = UAS_FE_LOW_SYSTEM;
        } else if (sl->Parameters.Power.Type == DevicePowerState &&
                   sl->Parameters.Power.State.DeviceState > PowerDeviceD0) {
            hold = UAS_FE_LOW_DEVICE;
        }
        if (hold != 0) {
            KeAcquireSpinLock(&fdo->Lock, &irql);
            optical = (BOOLEAN)((fdo->OpticalQuery & hold) != 0 || FdOptical(fdo));
            busy = FdOpticalBusy(fdo);
            if (busy) {
                fdo->OpticalQuery &= ~hold;
            } else if (optical) {
                fdo->OpticalQuery |= hold;
            }
            KeReleaseSpinLock(&fdo->Lock, irql);
            if (busy) {
                PoStartNextPowerIrp(irp);
                (void)UasFeComplete(irp, STATUS_DEVICE_BUSY, 0);
                FdRelease(fdo);
                return STATUS_DEVICE_BUSY;
            }
            if (optical) {
                PoStartNextPowerIrp(irp);
                IoCopyCurrentIrpStackLocationToNext(irp);
                IoSetCompletionRoutine(irp, FdOpticalQueryDone, fdo, TRUE, TRUE, TRUE);
                return PoCallDriver(fdo->Lower, irp);
            }
        }
    }
    /* low stays 0 for a state that is neither working nor below it
       (unspecified) */
    if (sl->MinorFunction == IRP_MN_SET_POWER) {
        if (sl->Parameters.Power.Type == SystemPowerState &&
            sl->Parameters.Power.State.SystemState >= PowerSystemWorking) {
            low = UAS_FE_LOW_SYSTEM;
            slot = 0;
            down = (BOOLEAN)(sl->Parameters.Power.State.SystemState > PowerSystemWorking);
        } else if (sl->Parameters.Power.Type == DevicePowerState &&
                   sl->Parameters.Power.State.DeviceState >= PowerDeviceD0) {
            low = UAS_FE_LOW_DEVICE;
            slot = 1;
            down = (BOOLEAN)(sl->Parameters.Power.State.DeviceState > PowerDeviceD0);
        }
    }
    if (low != 0) {
        KeAcquireSpinLock(&fdo->Lock, &irql);
        queued = (BOOLEAN)(fdo->ThreadRuns && !fdo->Ending);
        if (down) {
            queued = (BOOLEAN)(queued && fdo->PowerDown[slot] == NULL);
            if (queued) {
                IoMarkIrpPending(irp);
                fdo->PowerDown[slot] = irp;
            } else {
                fdo->PowerLow |= low;
            }
        } else if (!queued) {
            /* with no engine the state is taken as set; with one, only
               once the driver below has completed it (FdPowerUpDone) */
            fdo->PowerLow &= ~low;
            fdo->OpticalQuery &= ~low;
        }
        KeReleaseSpinLock(&fdo->Lock, irql);
        if (queued && down) {
            /* the thread passes it down and lets the hold go */
            (void)KeSetEvent(&fdo->Wake, IO_NO_INCREMENT, FALSE);
            return STATUS_PENDING;
        }
        if (queued) {
            /* the hold let go by FdPowerUpDone */
            IoCopyCurrentIrpStackLocationToNext(irp);
            IoSetCompletionRoutine(irp, slot == 0 ? FdPowerUpSystem : FdPowerUpDevice, fdo, TRUE, TRUE, TRUE);
            return PoCallDriver(fdo->Lower, irp);
        }
    }
    PoStartNextPowerIrp(irp);
    IoSkipCurrentIrpStackLocation(irp);
    s = PoCallDriver(fdo->Lower, irp);
    FdRelease(fdo);
    return s;
}

/* ------------------------------------------------------------------ */
/* Dispatch                                                           */
/* ------------------------------------------------------------------ */

static NTSTATUS FeDispatch(PDEVICE_OBJECT dev, PIRP irp)
{
    UAS_FDO *fdo = (UAS_FDO *)dev->DeviceExtension;
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(irp);
    NTSTATUS s;

#if !defined(_WIN64)
    /* the side's own devices first, before any extension is read: its
       holding device has none (record 0047, section 7) */
    if (UasFvRequest(dev, irp, &s)) {
        return s;
    }
#endif
    /* a device with no extension is the side's holding device, reached
       before the side's table is published at DriverEntry, as soon as
       the side's start has made it: refused, never read */
    if (fdo == NULL) {
        if (sl->MajorFunction == IRP_MJ_POWER) {
            PoStartNextPowerIrp(irp);
        }
        return UasFeComplete(irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    }
    if (fdo->Kind == UAS_FE_KIND_PDO) {
        return UasPdDispatch((UAS_PDO *)dev->DeviceExtension, irp);
    }
    if (fdo->Kind == UAS_FE_KIND_PORT) {
        /* the port number's holder takes no request (question 926); a
           power request still lets the next one go, as the kit asks of
           every driver that completes one */
        if (sl->MajorFunction == IRP_MJ_POWER) {
            PoStartNextPowerIrp(irp);
        }
        return UasFeComplete(irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    }
    switch (sl->MajorFunction) {
    case IRP_MJ_PNP:
        return FdPnp(fdo, irp);
    case IRP_MJ_POWER:
        return FdPower(fdo, irp);
    case IRP_MJ_SYSTEM_CONTROL:
        if (!FdHold(fdo)) {
            return UasFeComplete(irp, STATUS_DELETE_PENDING, 0);
        }
        s = FdDown(fdo, irp);
        FdRelease(fdo);
        return s;
    default:
        return UasFeComplete(irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    }
}

static NTSTATUS FdAddDevice(PDRIVER_OBJECT driver, PDEVICE_OBJECT pdo)
{
    PDEVICE_OBJECT self = NULL;
    UAS_FDO *fdo;
    NTSTATUS s;
    KIRQL irql;

    s = IoCreateDevice(driver, sizeof(UAS_FDO), NULL, FILE_DEVICE_MASS_STORAGE, 0, FALSE, &self);
    if (!NT_SUCCESS(s)) {
        return s;
    }
    fdo = (UAS_FDO *)self->DeviceExtension;
    RdcuClUtSet(fdo, 0, sizeof(UAS_FDO));
    UasBrInit(&fdo->Br);
    fdo->Kind = UAS_FE_KIND_FDO;
    fdo->Self = self;
    fdo->Pdo = pdo;
    fdo->Holds = 1;
    KeInitializeSpinLock(&fdo->Lock);
    KeInitializeEvent(&fdo->NoHolds, NotificationEvent, FALSE);
    KeInitializeEvent(&fdo->NoUsers, NotificationEvent, FALSE);
    KeInitializeEvent(&fdo->Wake, SynchronizationEvent, FALSE);
    fdo->Lower = IoAttachDeviceToDeviceStack(self, pdo);
    if (fdo->Lower == NULL) {
        IoDeleteDevice(self);
        return STATUS_NO_SUCH_DEVICE;
    }
    KeAcquireSpinLock(&FdListLock, &irql);
    fdo->Next = FdList;
    FdList = fdo;
    KeReleaseSpinLock(&FdListLock, irql);
    /* the device below's power flag: never pageable above a stack that is
       not */
    self->Flags |= fdo->Lower->Flags & DO_POWER_PAGABLE;
    self->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

static VOID FdUnload(PDRIVER_OBJECT driver)
{
    (void)driver;
#ifdef RDCU_IOTR
    RdcuIoTrStop();
#endif
}

NTSTATUS DriverEntry(PDRIVER_OBJECT driver, PUNICODE_STRING path)
{
    ULONG i;

    /* the image held while anything of it can be called back (rdcuclaw.h;
       record 0031, section 14, questions 930 and 933) */
    RdcuClAwImage(driver);
    UasFeDriver = driver;
    KeInitializeSpinLock(&FdListLock);
    FdList = NULL;
    RdcuPlatInit(path != NULL ? (const unsigned short *)path->Buffer : NULL,
                 path != NULL ? (unsigned int)path->Length : 0U);
    RdcuClUtLog(RDCUCL_UT_INFO, "rdcuasfd: platform facts %08lx, unit devices %s\n",
                (unsigned long)RdcuPlatFacts(), RdcuPlatIsVmm() ? "none (VMM)" : "made");
    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++) {
        driver->MajorFunction[i] = FeDispatch;
    }
    driver->DriverExtension->AddDevice = FdAddDevice;
    driver->DriverUnload = FdUnload;
#if !defined(_WIN64)
    /* the side's own devices made once the dispatch table stands, since a
       request may reach one as soon as it exists (record 0047, section 7) */
    UasFvBegin(driver, path);
#endif
    return STATUS_SUCCESS;
}
