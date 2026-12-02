/*
 * rdcuaspd.c - a unit's device of the UAS WDM front end (design record
 * 0030, sections 2.4 and 2.5; record 0037, sections 3 to 8; roadmap task
 * 4.3): made by the function device (rdcuasfd.c) on Windows 2000 and
 * later for each logical unit the engine's attach found; its Plug and Play
 * ids from the pure part (rdcuaswp.c, UasBuildId), its capabilities, the
 * SRBs Windows' disk and CD class drivers send it, the storage property
 * queries and the SCSI address they ask first, and a program's SCSI and
 * ATA pass-through and the SMART requests (record 0046, section 6), planned
 * and answered by the pure part and run by the engine. As xHCI98's
 * uas_pdo.c (candidate/xhci98/uas), its engine calls read as the UAS
 * core's upward interface (rdcuasif.h).
 *
 * The SRBs (question 699): SRB_FUNCTION_EXECUTE_SCSI through the storage
 * front end's SRB part (rdcumsfs.c) and the field map (rdcuasfm.c) to
 * RdcuUasSubmit, in the caller's context; abort, the resets and the flush
 * on the function device's thread, the engine taking them in work context
 * alone (question 700); the queue's hold the engine's, LOCK_QUEUE and
 * UNLOCK_QUEUE to RdcuUasHoldLun and RdcuUasReleaseLun (record 0046,
 * section 2; question 1018); a request the engine answers KEPT left
 * pending with its record for the rest of the run (question 704).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <wdm.h>
#include <srb.h>
#include <ntddstor.h>
#include <ntddscsi.h>
#include "rdcuasfe.h"
#include "rdcuomc.h"
#include "rdcuaswp.h"
#include "rdcuclut.h"
#include "rdcuplat.h"

#ifndef SRB_FUNCTION_RESET_LOGICAL_UNIT
#define SRB_FUNCTION_RESET_LOGICAL_UNIT 0x20    /* not in the Windows 2000 DDK's srb.h; WDK 7.1's value */
#endif
/* The ATA pass-through codes are not in the Windows 2000 DDK's ntddscsi.h:
   WDK 7.1's values (CTL_CODE(IOCTL_SCSI_BASE, 40Bh and 40Ch,
   METHOD_BUFFERED, FILE_READ_ACCESS | FILE_WRITE_ACCESS)), as the
   candidate's uas_pdo.c 60-72. */
#ifndef IOCTL_ATA_PASS_THROUGH
#define IOCTL_ATA_PASS_THROUGH          0x0004D02CUL
#endif
#ifndef IOCTL_ATA_PASS_THROUGH_DIRECT
#define IOCTL_ATA_PASS_THROUGH_DIRECT   0x0004D030UL
#endif
#ifndef FILE_DEVICE_SECURE_OPEN
#define FILE_DEVICE_SECURE_OPEN         0x00000100UL
#endif

#define PD_ID_BUFFER    512     /* an id's ASCII, as the candidate's UAS_ID_BUFFER room */

/* The field map's numbers are the kit's (rdcuasfm.h). */
typedef char PdCheckSuccess[(RDCUUAS_FM_ST_SUCCESS == STATUS_SUCCESS) ? 1 : -1];
typedef char PdCheckBusy[(RDCUUAS_FM_ST_DEVICE_BUSY == STATUS_DEVICE_BUSY) ? 1 : -1];
typedef char PdCheckNoDevice[(RDCUUAS_FM_ST_NO_SUCH_DEVICE == STATUS_NO_SUCH_DEVICE) ? 1 : -1];
typedef char PdCheckInvalid[(RDCUUAS_FM_ST_INVALID_REQUEST == STATUS_INVALID_DEVICE_REQUEST) ? 1 : -1];
typedef char PdCheckTimeout[(RDCUUAS_FM_ST_IO_TIMEOUT == STATUS_IO_TIMEOUT) ? 1 : -1];
typedef char PdCheckCancelled[(RDCUUAS_FM_ST_CANCELLED == STATUS_CANCELLED) ? 1 : -1];
typedef char PdCheckDeviceError[(RDCUUAS_FM_ST_IO_DEVICE_ERROR == STATUS_IO_DEVICE_ERROR) ? 1 : -1];
typedef char PdCheckAta[(IOCTL_ATA_PASS_THROUGH == 0x0004D02CUL &&
                         IOCTL_ATA_PASS_THROUGH_DIRECT == 0x0004D030UL) ? 1 : -1];
#ifndef UASWDM_WDM_H
/* The pure part reads the requests' headers at byte offsets (rdcuaswp.h);
   these hold those offsets to the kit's own declarations where its headers
   carry them, as the candidate's uas_pdo.c 74-123: SCSI pass-through in
   both kits, ATA pass-through and the 32-bit forms in WDK 7.1's amd64
   headers. The test's kernel has its own layouts and is not held. */
#if defined(_WIN64)
typedef char PdCheckSpt64[(sizeof(SCSI_PASS_THROUGH) == 56 && FIELD_OFFSET(SCSI_PASS_THROUGH, DataBufferOffset) == 24 &&
                           FIELD_OFFSET(SCSI_PASS_THROUGH, SenseInfoOffset) == 32 &&
                           FIELD_OFFSET(SCSI_PASS_THROUGH, Cdb) == 36) ? 1 : -1];
typedef char PdCheckSptd64[(sizeof(SCSI_PASS_THROUGH_DIRECT) == 56 &&
                            FIELD_OFFSET(SCSI_PASS_THROUGH_DIRECT, DataBuffer) == 24) ? 1 : -1];
typedef char PdCheckSpt32[(sizeof(SCSI_PASS_THROUGH32) == 44 && FIELD_OFFSET(SCSI_PASS_THROUGH32, DataBufferOffset) == 20 &&
                           FIELD_OFFSET(SCSI_PASS_THROUGH32, SenseInfoOffset) == 24 &&
                           FIELD_OFFSET(SCSI_PASS_THROUGH32, Cdb) == 28) ? 1 : -1];
typedef char PdCheckApt64[(sizeof(ATA_PASS_THROUGH_EX) == 48 && FIELD_OFFSET(ATA_PASS_THROUGH_EX, AtaFlags) == 2 &&
                           FIELD_OFFSET(ATA_PASS_THROUGH_EX, DataTransferLength) == 8 &&
                           FIELD_OFFSET(ATA_PASS_THROUGH_EX, TimeOutValue) == 12 &&
                           FIELD_OFFSET(ATA_PASS_THROUGH_EX, DataBufferOffset) == 24 &&
                           FIELD_OFFSET(ATA_PASS_THROUGH_EX, PreviousTaskFile) == 32 &&
                           FIELD_OFFSET(ATA_PASS_THROUGH_EX, CurrentTaskFile) == 40) ? 1 : -1];
typedef char PdCheckApt32[(sizeof(ATA_PASS_THROUGH_EX32) == 40 && FIELD_OFFSET(ATA_PASS_THROUGH_EX32, DataBufferOffset) == 20 &&
                           FIELD_OFFSET(ATA_PASS_THROUGH_EX32, PreviousTaskFile) == 24 &&
                           FIELD_OFFSET(ATA_PASS_THROUGH_EX32, CurrentTaskFile) == 32) ? 1 : -1];
#else
typedef char PdCheckSpt[(sizeof(SCSI_PASS_THROUGH) == 44 && FIELD_OFFSET(SCSI_PASS_THROUGH, ScsiStatus) == 2 &&
                         FIELD_OFFSET(SCSI_PASS_THROUGH, CdbLength) == 6 &&
                         FIELD_OFFSET(SCSI_PASS_THROUGH, SenseInfoLength) == 7 &&
                         FIELD_OFFSET(SCSI_PASS_THROUGH, DataIn) == 8 &&
                         FIELD_OFFSET(SCSI_PASS_THROUGH, DataTransferLength) == 12 &&
                         FIELD_OFFSET(SCSI_PASS_THROUGH, TimeOutValue) == 16 &&
                         FIELD_OFFSET(SCSI_PASS_THROUGH, DataBufferOffset) == 20 &&
                         FIELD_OFFSET(SCSI_PASS_THROUGH, SenseInfoOffset) == 24 &&
                         FIELD_OFFSET(SCSI_PASS_THROUGH, Cdb) == 28) ? 1 : -1];
typedef char PdCheckSptd[(sizeof(SCSI_PASS_THROUGH_DIRECT) == 44 &&
                          FIELD_OFFSET(SCSI_PASS_THROUGH_DIRECT, DataBuffer) == 20) ? 1 : -1];
#endif
#endif
typedef char PdCheckFlags[(RDCUMS_FS_FL_NO_AUTOSENSE == SRB_FLAGS_DISABLE_AUTOSENSE &&
                           RDCUMS_FS_FL_BYPASS_LOCKED == SRB_FLAGS_BYPASS_LOCKED_QUEUE &&
                           RDCUUAS_SRB_KEPT != SRB_STATUS_PENDING &&
                           RDCUUAS_SRB_ABORT_FAILED == SRB_STATUS_ABORT_FAILED &&
                           RDCUUAS_SRB_REQUEST_FLUSHED == SRB_STATUS_REQUEST_FLUSHED) ? 1 : -1];

/* ------------------------------------------------------------------ */
/* Records and rundown                                                */
/* ------------------------------------------------------------------ */

static UAS_CMD *PdCmdNew(UAS_PDO *pdo, ULONG kind, PIRP irp, PSCSI_REQUEST_BLOCK srb)
{
    UAS_CMD *cmd = (UAS_CMD *)ExAllocatePoolWithTag(NonPagedPool, sizeof(UAS_CMD), UAS_FE_TAG);

    if (cmd != NULL) {
        RdcuClUtSet(cmd, 0, sizeof(UAS_CMD));
        cmd->Kind = kind;
        cmd->Irp = irp;
        cmd->Srb = srb;
        cmd->Pdo = pdo;
        cmd->Refs = 1;
        cmd->Req.Lun = pdo->Lun;
        cmd->Req.Context = cmd;
    }
    return cmd;
}

/* A pass-through's own resources given back: the direct form's pages
   unlocked and its MDL freed, SMART's data freed. Never for a kept
   request (record 0046, section 6.2). Context: DISPATCH_LEVEL or below. */
static void PdPassRelease(UAS_CMD *cmd)
{
    if (cmd->UserMdl != NULL) {
        MmUnlockPages(cmd->UserMdl);
        IoFreeMdl(cmd->UserMdl);
        cmd->UserMdl = NULL;
    }
    if (cmd->Data != NULL) {
        ExFreePool(cmd->Data);
        cmd->Data = NULL;
    }
}

/* A reference let go; the record freed with the last, never when a kept
   request reaches it (question 704). */
void UasPdCmdPut(UAS_CMD *cmd)
{
    if (InterlockedDecrement(&cmd->Refs) == 0 && !cmd->Kept) {
        if (cmd->DeviceRefs) {
            ObDereferenceObject(cmd->Pdo->Self);
            ObDereferenceObject(cmd->Fdo->Self);
        }
        ExFreePool(cmd);
    }
}

/* The candidate's rundown (uas_pdo.c, uasPdoEnter): a dispatch that reads
   pdo->Fdo enters, and the unit's unlink or the function device's removal
   waits for the last to leave. */
static BOOLEAN PdEnter(UAS_PDO *pdo)
{
    (void)InterlockedIncrement(&pdo->Busy);
    if (InterlockedCompareExchange(&pdo->Unlinking, 0, 0) != 0) {
        if (InterlockedDecrement(&pdo->Busy) == 0) {
            (void)KeSetEvent(&pdo->Idle, IO_NO_INCREMENT, FALSE);
        }
        return FALSE;
    }
    return TRUE;
}

static void PdLeave(UAS_PDO *pdo)
{
    if (InterlockedDecrement(&pdo->Busy) == 0) {
        (void)KeSetEvent(&pdo->Idle, IO_NO_INCREMENT, FALSE);
    }
}

/* A dispatch that already entered can still take its parent's lock.
   Context: PASSIVE_LEVEL, no lock held. */
void UasPdRundown(UAS_PDO *pdo)
{
    (void)InterlockedCompareExchange(&pdo->Unlinking, 1, 0);
    if (InterlockedDecrement(&pdo->Busy) != 0) {
        UasFeWaitSignal(&pdo->Idle);
    }
    pdo->Fdo = NULL;
}

static void PdActiveTake(UAS_PDO *pdo, UAS_CMD *cmd)
{
    UAS_CMD **at;

    for (at = &pdo->Active; *at != NULL && *at != cmd; at = &(*at)->Next) {
    }
    if (*at != NULL) {
        *at = cmd->Next;
        if (cmd->OpticalLong) {
            cmd->Fdo->OpticalActive--;
            (void)KeSetEvent(&cmd->OpticalDone, IO_NO_INCREMENT, FALSE);
        }
    }
    cmd->Next = NULL;
    cmd->InEngine = FALSE;
}

/* A request the unit refuses before the engine sees it, named in the log
   with up to three numbers, the first UAS_REFUSALS_LOGGED of the unit's
   run (question 929): what no trace of the device shows. Context: any up
   to DISPATCH_LEVEL. */
static void PdRefused(UAS_PDO *pdo, const char *what, ULONG a, ULONG b, ULONG c)
{
    LONG seen;

    /* a slot claimed below the cap by one exchange, the count held at the
       cap from then on, so that it never wraps back below it */
    for (;;) {
        seen = *(volatile LONG *)&pdo->Refusals;
        if (seen >= UAS_REFUSALS_LOGGED) {
            return;
        }
        if (InterlockedCompareExchange(&pdo->Refusals, seen + 1, seen) == seen) {
            break;
        }
    }
    RdcuClUtLog(RDCUCL_UT_INFO, "rdcuaspd: unit %lu refused %s %08lx %08lx %08lx\n",
                (unsigned long)pdo->Lun, what, (unsigned long)a, (unsigned long)b, (unsigned long)c);
}

/* ------------------------------------------------------------------ */
/* Ending a request                                                   */
/* ------------------------------------------------------------------ */

/* An SRB answered by the front end itself, nothing moved: xHCI98's
   uasSrbDone (record 0037, section 5). */
static NTSTATUS PdSrbAtOnce(PIRP irp, PSCSI_REQUEST_BLOCK srb, ULONG srbStatus)
{
    srb->SrbStatus = (UCHAR)srbStatus;
    return UasFeComplete(irp, RdcuUasFmAtOnce(srbStatus), 0);
}

static void PdMapperHandback(UAS_PDO *pdo)
{
    KIRQL irql;

    KeAcquireSpinLock(&pdo->Fdo->Lock, &irql);
    pdo->MapperOutstanding--;
    KeReleaseSpinLock(&pdo->Fdo->Lock, irql);
}

/* Context: DISPATCH_LEVEL or below, no lock held on entry. Completion
   and cancel serialize here before the IRP can return to the caller. */
static void PdPassDisarm(UAS_CMD *cmd)
{
    KIRQL irql;
    UAS_CMD *ctl;

    if (cmd->Kind != UAS_CMD_PT || (cmd->Req.Flags & RDCUUAS_RF_NT_OPTICAL) == 0) {
        return;
    }
    IoAcquireCancelSpinLock(&irql);
    cmd->PassComplete = TRUE;
    if (cmd->Irp->Tail.Overlay.DriverContext[0] == cmd) {
        (void)IoSetCancelRoutine(cmd->Irp, NULL);
        cmd->Irp->Tail.Overlay.DriverContext[0] = NULL;
    }
    ctl = cmd->PassAbort;
    cmd->PassAbort = NULL;
    IoReleaseCancelSpinLock(irql);
    if (ctl != NULL) {
        UasPdCmdPut(ctl);
    }
}

/* Context: DISPATCH_LEVEL or below, no lock held. The control owns the
   victim's storage through engine handback, even if the IRP has returned. */
static void PdPassAbortDone(RDCUUAS_REQ *req)
{
    UAS_CMD *ctl = (UAS_CMD *)req->Context;

    UasPdCmdPut(ctl->Victim);
    UasPdCmdPut(ctl);
}

void UasPdEndCmd(UAS_CMD *cmd, ULONG srbStatus)
{
    if (cmd->Kind == UAS_CMD_EXECUTE && cmd->Pdo->Fdo->Mapper) {
        PdMapperHandback(cmd->Pdo);
    }
    if (cmd->Kind == UAS_CMD_PT_ABORT) {
        PdPassAbortDone(&cmd->Req);
        return;
    }
    if (cmd->Srb != NULL) {
        (void)PdSrbAtOnce(cmd->Irp, cmd->Srb, srbStatus);
    } else {
        /* a pass-through ended before the engine took it: nothing written
           back, the status of an SRB answered at once */
        PdPassDisarm(cmd);
        PdPassRelease(cmd);
        (void)UasFeComplete(cmd->Irp, srbStatus == RDCUUAS_SRB_ABORTED ? STATUS_CANCELLED :
                             RdcuUasFmAtOnce(srbStatus), 0);
    }
    UasPdCmdPut(cmd);
}

/* Take one of the unit's diagnostic slots without logging under the lock. */
static BOOLEAN PdMapperLog(UAS_PDO *pdo, ULONG *count)
{
    KIRQL irql;
    BOOLEAN log;

    KeAcquireSpinLock(&pdo->Fdo->Lock, &irql);
    log = (BOOLEAN)(*count < 16);
    if (log) {
        (*count)++;
    }
    KeReleaseSpinLock(&pdo->Fdo->Lock, irql);
    return log;
}

/* The engine's completion of a command: the answer into the SRB (the SRB
   part's rules, rdcumsfs.c), then the IRP completed, or, answered KEPT,
   left pending with its record for the rest of the run (question 704).
   Context: deferred or work, outside the engine's lock (rdcuasif.h). */
static void PdDone(RDCUUAS_REQ *req)
{
    UAS_CMD *cmd = (UAS_CMD *)req->Context;
    UAS_PDO *pdo = cmd->Pdo;
    UAS_FDO *fdo = cmd->Fdo;
    PSCSI_REQUEST_BLOCK srb = cmd->Srb;
    RDCUMS_FS_ANSWER a;
    KIRQL irql;
    BOOLEAN aborted;
    BOOLEAN cancel;

    RdcuUasFmAnswer(&cmd->Fs, &cmd->Plan, req, &a);
    srb->SrbStatus = a.SrbStatus;
    srb->ScsiStatus = a.ScsiStatus;
    srb->DataTransferLength = a.DataTransferLength;
    srb->SenseInfoBufferLength = a.SenseInfoBufferLength;
    if (a.SenseCopy != 0) {
        RdcuClUtCopy(srb->SenseInfoBuffer, cmd->Sense, a.SenseCopy);
    }
    KeAcquireSpinLock(&fdo->Lock, &irql);
    PdActiveTake(pdo, cmd);
    aborted = cmd->MapperAborted;
    if (a.Kept) {
        cmd->Kept = TRUE;
        pdo->Kept = TRUE;
        fdo->Kept = TRUE;
    }
    KeReleaseSpinLock(&fdo->Lock, irql);
    if (a.Kept) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcuaspd: unit %lu: a request kept by the layer below, its IRP held for the run\n",
                    (unsigned long)pdo->Lun);
        return;
    }
    cancel = cmd->Irp->Cancel;
    if (fdo->Mapper && (cancel || aborted || RDCUUAS_SRB_STATUS(req->SrbStatus) == RDCUUAS_SRB_ABORTED ||
                        RDCUUAS_SRB_STATUS(req->SrbStatus) == RDCUUAS_SRB_TIMEOUT) &&
        PdMapperLog(pdo, &pdo->MapperCompletions)) {
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcuaspd: mapper unit %lu opcode %02x completed, Cancel %u, SRB status %02lx\n",
                    (unsigned long)pdo->Lun, (unsigned)cmd->Req.Cdb[0], (unsigned)cancel,
                    (unsigned long)req->SrbStatus);
    }
    if (fdo->Mapper) {
        PdMapperHandback(pdo);
    }
    (void)UasFeComplete(cmd->Irp, RdcuUasFmDone(a.SrbStatus), a.DataTransferLength);
    UasPdCmdPut(cmd);
}

/* A held abort or reset, or a flush, completed by the engine: its outcome
   into the SRB. Context: deferred or work, outside the engine's lock. */
static void PdCtlDone(RDCUUAS_REQ *req)
{
    UAS_CMD *cmd = (UAS_CMD *)req->Context;

    (void)PdSrbAtOnce(cmd->Irp, cmd->Srb, RDCUUAS_SRB_STATUS(req->SrbStatus));
    UasPdCmdPut(cmd);
}

/* ------------------------------------------------------------------ */
/* Commands (record 0037, sections 5 and 7)                           */
/* ------------------------------------------------------------------ */

/* A prepared command given to the engine, which keeps it while the unit's
   queue is held unless it passes the hold (RDCUUAS_RF_PAST_HOLD). Its IRP
   is marked pending. */
static void PdSubmit(UAS_FDO *fdo, UAS_CMD *cmd)
{
    UAS_PDO *pdo = cmd->Pdo;
    RDCUCL_INST *inst;
    RDCUCL_STATUS st;
    KIRQL irql;
    BOOLEAN timed = (BOOLEAN)(fdo->Mapper && cmd->Kind == UAS_CMD_EXECUTE);

    KeAcquireSpinLock(&fdo->Lock, &irql);
    /* admission first, under the lock the stop and the unit's close take:
       no request reaches the engine once either has begun */
    inst = fdo->Inst;
    if (inst == NULL || !pdo->Open || fdo->OpticalStopping) {
        KeReleaseSpinLock(&fdo->Lock, irql);
        UasPdEndCmd(cmd, RDCUUAS_SRB_NO_DEVICE);
        return;
    }
    if (cmd->OpticalLong && (fdo->OpticalQuery != 0 || fdo->PowerLow != 0 ||
                             fdo->PowerDown[0] != NULL || fdo->PowerDown[1] != NULL)) {
        KeReleaseSpinLock(&fdo->Lock, irql);
        UasPdEndCmd(cmd, RDCUUAS_SRB_BUSY);
        return;
    }
    if (timed) {
        cmd->Req.TimeoutS = RdcuUasFmBudget(cmd->Req.Cdb[0], cmd->Fs.TimeOutValue,
                                           fdo->MapperAfterResume, &cmd->MapperTotal);
        fdo->MapperAfterResume = FALSE;
        /* A synchronous completion can release the IRP's reference. */
        (void)InterlockedIncrement(&cmd->Refs);
    }
    fdo->Users++;
    cmd->Fdo = fdo;
    if (RdcuPlatIsNt()) {
        ObReferenceObject(pdo->Self);
        ObReferenceObject(fdo->Self);
        cmd->DeviceRefs = TRUE;
    }
    if (cmd->OpticalLong) {
        KeInitializeEvent(&cmd->OpticalDone, NotificationEvent, FALSE);
        fdo->OpticalActive++;
    }
    cmd->Next = pdo->Active;
    pdo->Active = cmd;
    cmd->InEngine = TRUE;
    KeReleaseSpinLock(&fdo->Lock, irql);
    st = RdcuUasSubmit(inst, &cmd->Req);
    if (timed) {
        KeAcquireSpinLock(&fdo->Lock, &irql);
        cmd->MapperSubmitted = (BOOLEAN)(st == RDCUCL_OK);
        KeReleaseSpinLock(&fdo->Lock, irql);
        UasPdCmdPut(cmd);
    }
    if (st != RDCUCL_OK) {
        PdRefused(pdo, "command at the engine (opcode, status)", cmd->Req.Cdb[0], (ULONG)st, 0);
        KeAcquireSpinLock(&fdo->Lock, &irql);
        PdActiveTake(pdo, cmd);
        KeReleaseSpinLock(&fdo->Lock, irql);
        UasPdEndCmd(cmd, st == RDCUCL_E_PARAM ? RDCUUAS_SRB_INVALID_REQUEST :
                         st == RDCUCL_E_CANCELLED ? RDCUUAS_SRB_ABORTED :
                         st == RDCUCL_E_GONE ? RDCUUAS_SRB_NO_DEVICE : RDCUUAS_SRB_ERROR);
    }
    UasFeLeave(fdo);
}

/* The data's address (record 0037, section 5): the system address of the
   IRP's MDL plus the SRB's offset into it, checked inside the MDL; the
   SRB's own address where the IRP has no MDL. NULL with *bad set when the
   SRB's data lies outside its MDL; NULL with *bad clear when the mapping
   failed with a NULL return. Task 4.10-R tracks whether resource
   exhaustion returns NULL or stops the system on each 9x guest. */
static PVOID PdData(PIRP irp, PSCSI_REQUEST_BLOCK srb, BOOLEAN *bad)
{
    PMDL mdl = irp->MdlAddress;
    PUCHAR va;
    PUCHAR sys;
    ULONG_PTR offset;
    ULONG count;

    *bad = FALSE;
    if (mdl == NULL) {
        return srb->DataBuffer;
    }
    va = (PUCHAR)MmGetMdlVirtualAddress(mdl);
    count = MmGetMdlByteCount(mdl);
    offset = (ULONG_PTR)((PUCHAR)srb->DataBuffer - va);
    if ((PUCHAR)srb->DataBuffer < va || offset > count ||
        !RdcuUasFmInMdl(count, (ULONG)offset, srb->DataTransferLength)) {
        *bad = TRUE;
        return NULL;
    }
    if ((mdl->MdlFlags & (MDL_MAPPED_TO_SYSTEM_VA | MDL_SOURCE_IS_NONPAGED_POOL)) != 0) {
        sys = (PUCHAR)mdl->MappedSystemVa;
    } else {
        sys = (PUCHAR)MmMapLockedPages(mdl, KernelMode);
    }
    if (sys == NULL) {
        return NULL;
    }
    return sys + offset;
}

/* Record the incoming MDL state before MmMapLockedPages can change it. */
static void PdMapperData(UAS_PDO *pdo, PIRP irp, PSCSI_REQUEST_BLOCK srb, BOOLEAN admit)
{
    PMDL mdl;
    ULONG flags;
    ULONG depth;
    ULONG_PTR va;
    const char *state;
    KIRQL irql;
    BOOLEAN log;

    KeAcquireSpinLock(&pdo->Fdo->Lock, &irql);
    depth = pdo->MapperOutstanding;
    pdo->MapperOutstanding += admit;
    log = (BOOLEAN)(pdo->MapperSrbs < 16);
    if (log) {
        pdo->MapperSrbs++;
    }
    KeReleaseSpinLock(&pdo->Fdo->Lock, irql);
    if (log) {
        mdl = irp->MdlAddress;
        flags = mdl != NULL ? (ULONG)(USHORT)mdl->MdlFlags : 0;
        va = mdl != NULL ? (ULONG_PTR)MmGetMdlVirtualAddress(mdl) : 0;
        state = mdl == NULL ? "no MDL" :
                (flags & MDL_SOURCE_IS_NONPAGED_POOL) != 0 ? "nonpaged" :
                (flags & MDL_MAPPED_TO_SYSTEM_VA) != 0 ? "mapped" : "unmapped";
        RdcuClUtLog(RDCUCL_UT_INFO,
                    "rdcuaspd: mapper unit %lu MDL flags %04lx %s VA offset %03lx data offset %03lx bytes %lu depth %lu\n",
                    (unsigned long)pdo->Lun, (unsigned long)flags, state,
                    (unsigned long)(va & (PAGE_SIZE - 1)),
                    (unsigned long)((ULONG_PTR)srb->DataBuffer & (PAGE_SIZE - 1)),
                    (unsigned long)srb->DataTransferLength, (unsigned long)depth);
    }
}

/* Context: DISPATCH_LEVEL or below. No lock held on entry. Use the
   latest probe even when the PDO retains its original PnP identifiers. */
static BOOLEAN PdNtOptical(const UAS_PDO *pdo)
{
    BOOLEAN optical;
    KIRQL irql;

    if (RdcuPlatIsVmm()) {
        return FALSE;
    }
    KeAcquireSpinLock(&pdo->Fdo->Lock, &irql);
    optical = pdo->ProbedOptical;
    KeReleaseSpinLock(&pdo->Fdo->Lock, irql);
    return optical;
}

/* Classify through the existing data mapping. A direct FORMAT snapshot
   is for classification only; the engine still owns the original mapping.
   Context: DISPATCH_LEVEL or below. Locks: none held. */
static void PdOpticalTimeout(UAS_CMD *cmd, ULONG seconds)
{
    UCHAR snapshot[RDCU_OM_FORMAT_BYTES];
    RDCU_OM_POLICY policy;
    RDCUUAS_REQ *req = &cmd->Req;
    ULONG bytes;

    RdcuOmClassify(RDCU_OM_PDT, req->Cdb, req->CdbLength, req->Length, seconds, NULL, 0, &policy);
    if (policy.Operation == RdcuOmFormat && req->Direction == UAS_DIR_OUT && req->Buffer != NULL) {
        bytes = req->Length < sizeof(snapshot) ? req->Length : sizeof(snapshot);
        RdcuClUtCopy(snapshot, req->Buffer, bytes);
        RdcuOmClassify(RDCU_OM_PDT, req->Cdb, req->CdbLength, req->Length, seconds, snapshot, bytes, &policy);
    }
    if (policy.Seconds != 0) {
        req->TimeoutS = policy.Seconds;
    }
    req->Flags |= RDCUUAS_RF_NT_OPTICAL;
    cmd->OpticalLong = (BOOLEAN)(policy.Long || policy.Immed == RdcuOmImmediate);
}

static NTSTATUS PdExecute(UAS_PDO *pdo, UAS_FDO *fdo, PIRP irp, PSCSI_REQUEST_BLOCK srb)
{
    UAS_CMD *cmd;
    unsigned int go;
    unsigned int size = RdcuUasFmAdmit(fdo->Mapper, fdo->MaxTransfer, srb->DataTransferLength);
    BOOLEAN bad;
    ULONGLONG admit = fdo->Mapper ? KeQueryInterruptTime() : 0;

    if (fdo->Mapper) {
        PdMapperData(pdo, irp, srb, (BOOLEAN)(size != RDCUUAS_FM_REFUSE_SIZE));
    }
    if (size == RDCUUAS_FM_REFUSE_SIZE) {
        if (PdMapperLog(pdo, &pdo->MapperRefused)) {
            RdcuClUtLog(RDCUCL_UT_INFO, "rdcuaspd: mapper unit %lu refused %lu bytes above engine limit %lu\n",
                        (unsigned long)pdo->Lun, (unsigned long)srb->DataTransferLength,
                        (unsigned long)fdo->MaxTransfer);
        }
        return PdSrbAtOnce(irp, srb, RDCUUAS_SRB_INVALID_REQUEST);
    }
    if (size == RDCUUAS_FM_ADMIT_LARGE && PdMapperLog(pdo, &pdo->MapperLarge)) {
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcuaspd: mapper unit %lu SRB of %lu bytes exceeds 64 KiB advertisement\n",
                    (unsigned long)pdo->Lun, (unsigned long)srb->DataTransferLength);
    }
    cmd = PdCmdNew(pdo, UAS_CMD_EXECUTE, irp, srb);
    if (cmd == NULL) {
        if (fdo->Mapper) {
            PdMapperHandback(pdo);
        }
        return PdSrbAtOnce(irp, srb, RDCUUAS_SRB_BUSY);
    }
    cmd->AdmitTick = admit;
    cmd->Fs.Function = srb->Function;
    cmd->Fs.CdbLength = srb->CdbLength;
    cmd->Fs.QueueAction = srb->QueueAction;
    cmd->Fs.SenseInfoBufferLength = srb->SenseInfoBufferLength;
    cmd->Fs.SrbFlags = srb->SrbFlags;
    cmd->Fs.DataTransferLength = srb->DataTransferLength;
    cmd->Fs.TimeOutValue = srb->TimeOutValue;
    cmd->Fs.Cdb = srb->Cdb;
    /* the data is the IRP's MDL where it has one, DataBuffer then only the
       offset into it, which may be 0: a paging read's MDL need have no
       address of its own (record 0037, section 14); the SRB's own address otherwise */
    cmd->Fs.HasData = (srb->DataBuffer != NULL || irp->MdlAddress != NULL) ? 1 : 0;
    cmd->Fs.HasSense = (srb->SenseInfoBuffer != NULL) ? 1 : 0;
    go = RdcuMsFsPlan(&cmd->Fs, (unsigned int)RDCUUAS_FM_SENSE, UasCdbDataDirection, &cmd->Plan);
    if (go != RDCUMS_FS_GO) {
        PdRefused(pdo, "command (opcode, flags, length)", srb->CdbLength != 0 ? srb->Cdb[0] : 0xFFUL,
                  srb->SrbFlags, srb->DataTransferLength);
        UasPdEndCmd(cmd, go);
        return STATUS_INVALID_DEVICE_REQUEST;
    }
    RdcuUasFmRequest(&cmd->Plan, srb->SrbFlags, cmd->Sense, &cmd->Req);
    cmd->Req.Complete = PdDone;
    if (cmd->Req.Length != 0) {
        cmd->Req.Buffer = PdData(irp, srb, &bad);
        if (cmd->Req.Buffer == NULL) {
            if (bad) {
                PdRefused(pdo, "data outside its MDL (opcode, length, MDL bytes)", srb->Cdb[0],
                          srb->DataTransferLength, MmGetMdlByteCount(irp->MdlAddress));
            }
            UasPdEndCmd(cmd, bad ? RDCUUAS_SRB_INVALID_REQUEST : RDCUUAS_SRB_BUSY);
            return bad ? STATUS_INVALID_DEVICE_REQUEST : STATUS_DEVICE_BUSY;
        }
    }
    if ((cmd->Req.Flags & RDCUUAS_RF_TIMED) == 0 && (irp->Flags & IRP_PAGING_IO) != 0) {
        cmd->Req.Flags |= RDCUUAS_RF_PAGING;
    }
    if (PdNtOptical(pdo) && (cmd->Req.Flags & RDCUUAS_RF_TIMED) == 0) {
        PdOpticalTimeout(cmd, srb->TimeOutValue);
    }
    IoMarkIrpPending(irp);
    PdSubmit(fdo, cmd);
    return STATUS_PENDING;
}

/* ABORT_COMMAND (record 0037, section 5; record 0046, sections 2 and 3):
   a victim the engine holds, started or kept by the unit's hold, named to
   RdcuUasAbort on the thread, its record referenced until the call has
   returned; an SRB the unit has not given the engine, or no SRB named,
   answered ABORT_FAILED. Only an SRB's record matches: a pass-through
   carries no SRB of the class driver's. */
static NTSTATUS PdAbort(UAS_PDO *pdo, UAS_FDO *fdo, PIRP irp, PSCSI_REQUEST_BLOCK srb)
{
    PSCSI_REQUEST_BLOCK victimSrb = srb->NextSrb;
    UAS_CMD *victim = NULL;
    UAS_CMD *ctl;
    KIRQL irql;

    if (fdo->Mapper && PdMapperLog(pdo, &pdo->MapperAborts)) {
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcuaspd: mapper unit %lu ABORT_COMMAND for SRB %p\n",
                    (unsigned long)pdo->Lun, (PVOID)victimSrb);
    }
    if (victimSrb != NULL) {
        KeAcquireSpinLock(&fdo->Lock, &irql);
        for (victim = pdo->Active; victim != NULL; victim = victim->Next) {
            if (victim->Kind == UAS_CMD_EXECUTE && victim->Srb == victimSrb) {
                break;
            }
        }
        if (victim != NULL) {
            (void)InterlockedIncrement(&victim->Refs);
        }
        KeReleaseSpinLock(&fdo->Lock, irql);
    }
    if (victim == NULL) {
        return PdSrbAtOnce(irp, srb, RDCUUAS_SRB_ABORT_FAILED);
    }
    ctl = PdCmdNew(pdo, UAS_CMD_ABORT, irp, srb);
    if (ctl == NULL) {
        UasPdCmdPut(victim);
        return PdSrbAtOnce(irp, srb, RDCUUAS_SRB_BUSY);
    }
    ctl->Victim = victim;
    IoMarkIrpPending(irp);
    if (!UasFeQueueWork(fdo, ctl)) {
        UasPdCmdPut(victim);
        UasPdEndCmd(ctl, RDCUUAS_SRB_NO_DEVICE);
    }
    return STATUS_PENDING;
}

/* A reset or a flush, given to the thread. */
static NTSTATUS PdToThread(UAS_PDO *pdo, UAS_FDO *fdo, PIRP irp, PSCSI_REQUEST_BLOCK srb, ULONG kind)
{
    UAS_CMD *cmd = PdCmdNew(pdo, kind, irp, srb);

    if (cmd == NULL) {
        return PdSrbAtOnce(irp, srb, RDCUUAS_SRB_BUSY);
    }
    IoMarkIrpPending(irp);
    if (!UasFeQueueWork(fdo, cmd)) {
        UasPdEndCmd(cmd, RDCUUAS_SRB_NO_DEVICE);
    }
    return STATUS_PENDING;
}

/* Context: work, no lock held on entry. Pin the selected victim until
   the control returns. A racing IRP cancel may already own its abort. */
UAS_CMD *UasPdOpticalAbort(UAS_FDO *fdo, BOOLEAN takeQueued, UAS_CMD **victim)
{
    UAS_CMD *ctl = NULL;
    UAS_CMD *cmd;
    UAS_CMD *prior = NULL;
    ULONG i;
    KIRQL irql;

    *victim = NULL;
    KeAcquireSpinLock(&fdo->Lock, &irql);
    for (cmd = fdo->WorkHead; cmd != NULL; cmd = cmd->Next) {
        if (cmd->Kind == UAS_CMD_PT_ABORT && cmd->Victim->OpticalLong &&
                cmd->Victim->InEngine) {
            *victim = cmd->Victim;
            /* The power worker must run this control before it waits. */
            if (takeQueued) {
                if (prior == NULL) {
                    fdo->WorkHead = cmd->Next;
                } else {
                    prior->Next = cmd->Next;
                }
                if (fdo->WorkTail == cmd) {
                    fdo->WorkTail = prior;
                }
                cmd->Next = NULL;
                ctl = cmd;
            }
            break;
        }
        prior = cmd;
    }
    for (i = 0; i < fdo->UnitCount && *victim == NULL; ++i) {
        for (cmd = fdo->Units[i]->Active; cmd != NULL; cmd = cmd->Next) {
            if (!cmd->OpticalLong) {
                continue;
            }
            if (InterlockedCompareExchange(&cmd->OpticalAbortQueued, 1, 0) == 0) {
                ctl = PdCmdNew(cmd->Pdo, UAS_CMD_PT_ABORT, NULL, NULL);
                if (ctl != NULL) {
                    (void)InterlockedIncrement(&cmd->Refs);
                    ctl->Victim = cmd;
                    *victim = cmd;
                } else {
                    (void)InterlockedCompareExchange(&cmd->OpticalAbortQueued, 0, 1);
                }
            } else if (!takeQueued) {
                /* The orderly PnP caller is separate from the abort worker. */
                *victim = cmd;
            }
            break;
        }
    }
    if (*victim != NULL) {
        (void)InterlockedIncrement(&(*victim)->Refs);
    }
    KeReleaseSpinLock(&fdo->Lock, irql);
    return ctl;
}

/* On the function device's thread, in work context (question 700): the
   call the engine takes there alone; with no instance (the stop has
   begun) the request ended NO_DEVICE. */
void UasPdWork(UAS_FDO *fdo, UAS_CMD *cmd, RDCUCL_INST *inst)
{
    UAS_PDO *pdo = cmd->Pdo;
    UAS_CMD *victim;
    RDCUCL_STATUS st;
    KIRQL irql;
    BOOLEAN live;

    if (inst == NULL) {
        if (cmd->Kind == UAS_CMD_ABORT && cmd->Victim != NULL) {
            UasPdCmdPut(cmd->Victim);
        }
        UasPdEndCmd(cmd, RDCUUAS_SRB_NO_DEVICE);
        return;
    }
    cmd->Req.Complete = PdCtlDone;
    switch (cmd->Kind) {
    case UAS_CMD_PT_ABORT:
        cmd->Req.Complete = PdPassAbortDone;
        KeAcquireSpinLock(&fdo->Lock, &irql);
        live = cmd->Victim->InEngine;
        KeReleaseSpinLock(&fdo->Lock, irql);
        if (!live || RdcuUasAbort(inst, &cmd->Victim->Req, &cmd->Req) != RDCUCL_OK) {
            PdPassAbortDone(&cmd->Req);
        }
        return;
    case UAS_CMD_ABORT:
        /* the abort may complete, and its record go, inside the call */
        victim = cmd->Victim;
        st = RdcuUasAbort(inst, &victim->Req, &cmd->Req);
        UasPdCmdPut(victim);
        if (st != RDCUCL_OK) {
            UasPdEndCmd(cmd, RDCUUAS_SRB_ABORT_FAILED);
        }
        return;
    case UAS_CMD_RESET_LUN:
    case UAS_CMD_RESET_DEV:
        st = (cmd->Kind == UAS_CMD_RESET_LUN) ? RdcuUasResetLun(inst, &cmd->Req)
                                              : RdcuUasResetDevice(inst, &cmd->Req);
        if (st != RDCUCL_OK) {
            UasPdEndCmd(cmd, st == RDCUCL_E_GONE ? RDCUUAS_SRB_NO_DEVICE : RDCUUAS_SRB_ERROR);
        }
        return;
    default:
        /* the flush: the engine's queued requests of the unit, those its
           hold keeps among them */
        st = RdcuUasFlush(inst, pdo->Lun);
        UasPdEndCmd(cmd, st == RDCUCL_OK ? RDCUUAS_SRB_SUCCESS : RDCUUAS_SRB_ERROR);
        return;
    }
}

/* LOCK_QUEUE and UNLOCK_QUEUE: the engine's hold of the unit's queue
   (record 0046, section 2; question 1018), in the caller's context, which
   both calls allow (rdcuasif.h: deferred or work, never waiting). */
static NTSTATUS PdHold(UAS_PDO *pdo, UAS_FDO *fdo, PIRP irp, PSCSI_REQUEST_BLOCK srb, BOOLEAN hold)
{
    RDCUCL_INST *inst;
    RDCUCL_STATUS st;

    inst = UasFeEnter(fdo);
    if (inst == NULL) {
        return PdSrbAtOnce(irp, srb, RDCUUAS_SRB_NO_DEVICE);
    }
    st = hold ? RdcuUasHoldLun(inst, pdo->Lun) : RdcuUasReleaseLun(inst, pdo->Lun);
    UasFeLeave(fdo);
    return PdSrbAtOnce(irp, srb, st == RDCUCL_OK ? RDCUUAS_SRB_SUCCESS :
                                 st == RDCUCL_E_PARAM ? RDCUUAS_SRB_INVALID_REQUEST :
                                 st == RDCUCL_E_GONE ? RDCUUAS_SRB_NO_DEVICE : RDCUUAS_SRB_ERROR);
}

static NTSTATUS PdScsi(UAS_PDO *pdo, UAS_FDO *fdo, PIRP irp, PSCSI_REQUEST_BLOCK srb)
{
    ULONG result;
    KIRQL irql;

    switch (srb->Function) {
    case SRB_FUNCTION_EXECUTE_SCSI:
        return PdExecute(pdo, fdo, irp, srb);

    case SRB_FUNCTION_CLAIM_DEVICE:
        KeAcquireSpinLock(&fdo->Lock, &irql);
        if (pdo->Claimed) {
            result = RDCUUAS_SRB_BUSY;
        } else {
            pdo->Claimed = TRUE;
            srb->DataBuffer = pdo->Self;
            result = RDCUUAS_SRB_SUCCESS;
        }
        KeReleaseSpinLock(&fdo->Lock, irql);
        return PdSrbAtOnce(irp, srb, result);

    case SRB_FUNCTION_RELEASE_DEVICE:
        KeAcquireSpinLock(&fdo->Lock, &irql);
        pdo->Claimed = FALSE;
        KeReleaseSpinLock(&fdo->Lock, irql);
        return PdSrbAtOnce(irp, srb, RDCUUAS_SRB_SUCCESS);

    case SRB_FUNCTION_LOCK_QUEUE:
        return PdHold(pdo, fdo, irp, srb, TRUE);

    case SRB_FUNCTION_UNLOCK_QUEUE:
        return PdHold(pdo, fdo, irp, srb, FALSE);

    case SRB_FUNCTION_RELEASE_QUEUE:
    case SRB_FUNCTION_FLUSH:
    case SRB_FUNCTION_SHUTDOWN:
        /* no queue is frozen (record 0029, section 4) */
        return PdSrbAtOnce(irp, srb, RDCUUAS_SRB_SUCCESS);

    case SRB_FUNCTION_FLUSH_QUEUE:
        return PdToThread(pdo, fdo, irp, srb, UAS_CMD_FLUSH);

    case SRB_FUNCTION_ABORT_COMMAND:
        return PdAbort(pdo, fdo, irp, srb);

    case SRB_FUNCTION_RESET_DEVICE:
    case SRB_FUNCTION_RESET_LOGICAL_UNIT:
        return PdToThread(pdo, fdo, irp, srb, UAS_CMD_RESET_LUN);

    case SRB_FUNCTION_RESET_BUS:
        return PdToThread(pdo, fdo, irp, srb, UAS_CMD_RESET_DEV);

    default:
        PdRefused(pdo, "SRB function", srb->Function, 0, 0);
        return PdSrbAtOnce(irp, srb, RDCUUAS_SRB_INVALID_REQUEST);
    }
}

/* ------------------------------------------------------------------ */
/* Pass-through and SMART (record 0046, section 6.2)                  */
/* ------------------------------------------------------------------ */

/* The pure part's answers as statuses: xHCI98's uasPassStatus and
   uasPlanStatus (uas_pdo.c 854-886). */
static NTSTATUS PdPassStatus(ULONG result)
{
    switch (result) {
    case UAS_PTR_SUCCESS:
        return STATUS_SUCCESS;
    case UAS_PTR_CANCELLED:
        return STATUS_CANCELLED;
    case UAS_PTR_TIMEOUT:
        return STATUS_IO_TIMEOUT;
    case UAS_PTR_NO_DEVICE:
        return STATUS_NO_SUCH_DEVICE;
    case UAS_PTR_BUSY:
        return STATUS_DEVICE_BUSY;
    case UAS_PTR_INVALID:
        return STATUS_INVALID_PARAMETER;
    case UAS_PTR_NOT_SUPPORTED:
        return STATUS_NOT_SUPPORTED;
    default:
        return STATUS_IO_DEVICE_ERROR;
    }
}

static NTSTATUS PdPlanStatus(ULONG check)
{
    switch (check) {
    case UAS_PT_OK:
        return STATUS_SUCCESS;
    case UAS_PT_TOO_SMALL:
        return STATUS_BUFFER_TOO_SMALL;
    case UAS_PT_UNKNOWN:
        return STATUS_INVALID_DEVICE_REQUEST;
    default:
        return STATUS_INVALID_PARAMETER;
    }
}

/* The envelope's reply fields (xHCI98's uasSiocReply): its Timeout, its
   ReturnCode and its Length; the rest as sent. */
static void PdSiocReply(PUCHAR buf, ULONG returnCode, ULONG length)
{
    PULONG w = (PULONG)buf;

    w[3] = 0;
    w[5] = returnCode;
    w[6] = length;
}

/* The engine's completion of a pass-through or a SMART command: its outcome
   written into the system buffer by the pure part, the direct form's pages
   unlocked, the IRP completed; or, answered KEPT, nothing written, unlocked
   or freed and the IRP left pending with its record for the rest of the run
   (record 0046, section 6.2; question 704). Context: deferred or work,
   outside the engine's lock. */
static void PdPassDone(RDCUUAS_REQ *req)
{
    UAS_CMD *cmd = (UAS_CMD *)req->Context;
    UAS_PDO *pdo = cmd->Pdo;
    UAS_FDO *fdo = cmd->Fdo;
    PIRP irp = cmd->Irp;
    PUCHAR buf = (PUCHAR)irp->AssociatedIrp.SystemBuffer;
    ULONG status = RDCUUAS_SRB_STATUS(req->SrbStatus);
    ULONG senseLength;
    ULONG information = 0;
    ULONG bytes = 0;
    ULONG err = 0;
    ULONG result;
    KIRQL irql;

    KeAcquireSpinLock(&fdo->Lock, &irql);
    PdActiveTake(pdo, cmd);
    if (status == RDCUUAS_SRB_KEPT) {
        cmd->Kept = TRUE;
        pdo->Kept = TRUE;
        fdo->Kept = TRUE;
    }
    KeReleaseSpinLock(&fdo->Lock, irql);
    PdPassDisarm(cmd);
    if (status == RDCUUAS_SRB_KEPT) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcuaspd: unit %lu: a pass-through kept by the layer below, its IRP held for the run\n",
                    (unsigned long)pdo->Lun);
        return;
    }
    senseLength = ((req->SrbStatus & RDCUUAS_SRB_AUTOSENSE_VALID) != 0) ? req->SenseLength : 0;
    if (senseLength > RDCUUAS_FM_SENSE) {
        senseLength = RDCUUAS_FM_SENSE;
    }
    if ((cmd->Req.Flags & RDCUUAS_RF_NT_OPTICAL) != 0 && status == RDCUUAS_SRB_ABORTED) {
        result = UAS_PTR_CANCELLED;
    } else if (cmd->Kind == UAS_CMD_PT) {
        result = UasPtResult(&cmd->PtPlan, buf, cmd->OutLength, status, req->ScsiStatus, req->Transferred, cmd->Sense,
                             senseLength, &information);
    } else {
        result = UasSmartResult(&cmd->Smart, buf + UAS_SIOC_LENGTH, cmd->Room, status, req->ScsiStatus,
                                req->Transferred, cmd->Data, cmd->Sense, senseLength, &bytes, &err);
        PdSiocReply(buf, err, bytes);
        if (result == UAS_PTR_SUCCESS) {
            information = UAS_SIOC_LENGTH + bytes;
        }
    }
    PdPassRelease(cmd);
    (void)UasFeComplete(irp, PdPassStatus(result), (result == UAS_PTR_SUCCESS) ? information : 0);
    UasPdCmdPut(cmd);
}

/* Queue only once the engine has seen the request. QueueWork takes the
   FDO lock but never waits. The cancel lock nests outside the FDO lock.
   Context: DISPATCH_LEVEL, cancel spin lock held. */
static void PdPassQueueAbort(UAS_CMD *cmd)
{
    UAS_CMD *ctl = cmd->PassAbort;

    if (!cmd->PassReady || cmd->PassComplete || ctl == NULL ||
        InterlockedCompareExchange(&cmd->OpticalAbortQueued, 1, 0) != 0) {
        return;
    }
    ctl->Victim = cmd;
    (void)InterlockedIncrement(&cmd->Refs);
    if (UasFeQueueWork(cmd->Fdo, ctl)) {
        cmd->PassAbort = NULL;
    } else {
        UasPdCmdPut(cmd);
    }
}

/* Context: DISPATCH_LEVEL. I/O manager enters with the cancel lock held. */
static VOID PdPassCancel(PDEVICE_OBJECT dev, PIRP irp)
{
    UAS_CMD *cmd = (UAS_CMD *)irp->Tail.Overlay.DriverContext[0];

    (void)dev;
    cmd->PassCancelled = TRUE;
    PdPassQueueAbort(cmd);
    IoReleaseCancelSpinLock(irp->CancelIrql);
}

/* Context: DISPATCH_LEVEL or below, no lock held. Do not hand a request
   cancelled before registration to the engine. A racing cancel during
   Submit latches its intent until the engine can find the victim. */
static void PdPassAdmit(UAS_FDO *fdo, UAS_CMD *cmd)
{
    PIRP irp = cmd->Irp;
    KIRQL irql;
    BOOLEAN cancel;

    cmd->PassAbort = PdCmdNew(cmd->Pdo, UAS_CMD_PT_ABORT, NULL, NULL);
    if (cmd->PassAbort == NULL) {
        UasPdEndCmd(cmd, RDCUUAS_SRB_BUSY);
        return;
    }
    IoAcquireCancelSpinLock(&irql);
    cancel = irp->Cancel;
    if (!cancel) {
        irp->Tail.Overlay.DriverContext[0] = cmd;
        (void)IoSetCancelRoutine(irp, PdPassCancel);
    }
    IoReleaseCancelSpinLock(irql);
    if (cancel) {
        UasPdEndCmd(cmd, RDCUUAS_SRB_ABORTED);
        return;
    }
    /* Submit can complete inline and release the IRP and its reference. */
    (void)InterlockedIncrement(&cmd->Refs);
    PdSubmit(fdo, cmd);
    IoAcquireCancelSpinLock(&irql);
    cmd->PassReady = TRUE;
    if (cmd->PassCancelled) {
        PdPassQueueAbort(cmd);
    }
    IoReleaseCancelSpinLock(irql);
    UasPdCmdPut(cmd);
}

/* The command of a pass-through or SMART request given to the engine, as a
   class driver's SRB is, never past the unit's hold. Its IRP is marked
   pending. */
static void PdPassSubmit(UAS_FDO *fdo, UAS_CMD *cmd, const UCHAR *cdb, ULONG cdbLength, PVOID data, ULONG length,
                         ULONG dir, ULONG timeout)
{
    ULONG i;

    for (i = 0; i < RDCUUAS_CDB_MAX; i++) {
        cmd->Req.Cdb[i] = (UCHAR)((i < cdbLength) ? cdb[i] : 0);
    }
    cmd->Req.CdbLength = cdbLength;
    cmd->Req.Buffer = data;
    cmd->Req.Length = length;
    cmd->Req.Direction = dir;
    cmd->Req.Attribute = UAS_TASK_SIMPLE;
    cmd->Req.TimeoutS = timeout;
    /* a program's: its origin in the failure ring (record 0037, section
       17.3; question 1094) */
    cmd->Req.Flags = RDCUUAS_RF_PROGRAM;
    /* sense always: an ATA answer's registers come back in it */
    cmd->Req.Sense = cmd->Sense;
    cmd->Req.SenseRoom = RDCUUAS_FM_SENSE;
    if (cmd->Kind == UAS_CMD_PT && (cmd->PtPlan.Kind == UAS_PT_SCSI || cmd->PtPlan.Kind == UAS_PT_SCSI_DIRECT) &&
        PdNtOptical(cmd->Pdo)) {
        PdOpticalTimeout(cmd, cmd->PtPlan.RawTimeout);
    }
    cmd->Req.Complete = PdPassDone;
    IoMarkIrpPending(cmd->Irp);
    if ((cmd->Req.Flags & RDCUUAS_RF_NT_OPTICAL) != 0) {
        PdPassAdmit(fdo, cmd);
    } else {
        PdSubmit(fdo, cmd);
    }
}

/* The caller's own buffer of a direct pass-through described and locked
   with the request's mode, the device writing it for data in; a raise of
   the probe answered STATUS_INVALID_USER_BUFFER (the candidate's
   UasLockBuffer, uas_mem.c 95-128). Context: PASSIVE_LEVEL, in the thread
   that sent a user's request. */
static NTSTATUS PdLockUser(PVOID address, ULONG length, KPROCESSOR_MODE mode, BOOLEAN deviceWrites, PMDL *out)
{
    PMDL m;
    NTSTATUS s = STATUS_SUCCESS;

    *out = NULL;
    m = IoAllocateMdl(address, length, FALSE, FALSE, NULL);
    if (m == NULL) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    __try {
        MmProbeAndLockPages(m, mode, deviceWrites ? IoWriteAccess : IoReadAccess);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        s = STATUS_INVALID_USER_BUFFER;
    }
    if (!NT_SUCCESS(s)) {
        IoFreeMdl(m);
        return s;
    }
    *out = m;
    return STATUS_SUCCESS;
}

/* SCSI and ATA pass-through, buffered and direct (xHCI98's uasPassThrough,
   uas_pdo.c 990-1075): the header planned by the pure part, the output past
   the input zeroed, the data in the system buffer or, for a direct form,
   the caller's own pages locked and their system address taken. */
static NTSTATUS PdPassThrough(UAS_PDO *pdo, UAS_FDO *fdo, PIRP irp, ULONG kind, ULONG inLength, ULONG outLength)
{
    PUCHAR buf = (PUCHAR)irp->AssociatedIrp.SystemBuffer;
    BOOLEAN direct = (BOOLEAN)(kind == UAS_PT_SCSI_DIRECT || kind == UAS_PT_ATA_DIRECT);
    ULONG layout = UAS_PT_LAYOUT_32;
    UAS_CMD *cmd;
    ULONG check;
    ULONG_PTR address;
    PVOID data = NULL;
    PUCHAR sys;
    NTSTATUS s;

    if (buf == NULL) {
        return UasFeComplete(irp, STATUS_INVALID_PARAMETER, 0);
    }
    if (direct && KeGetCurrentIrql() != PASSIVE_LEVEL) {
        PdRefused(pdo, "direct pass-through above passive (kind)", kind, 0, 0);
        return UasFeComplete(irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    }
#if defined(_WIN64)
    /* only a request a process sent can be asked; a driver's own is native */
    if (irp->RequestorMode != UserMode || !IoIs32bitProcess(irp)) {
        layout = UAS_PT_LAYOUT_64;
    }
#endif
    cmd = PdCmdNew(pdo, UAS_CMD_PT, irp, NULL);
    if (cmd == NULL) {
        return UasFeComplete(irp, STATUS_INSUFFICIENT_RESOURCES, 0);
    }
    cmd->OutLength = outLength;
    check = UasPtPlanPdt(kind, layout, buf, inLength, outLength,
                         RdcuUasFmTransfer(fdo->Mapper, fdo->MaxTransfer),
                         (UCHAR)(PdNtOptical(pdo) ? RDCU_OM_PDT : 0), &cmd->PtPlan);
    if (check != UAS_PT_OK) {
        PdRefused(pdo, "pass-through header (kind, check, in)", kind, check, inLength);
        UasPdCmdPut(cmd);
        return UasFeComplete(irp, PdPlanStatus(check), 0);
    }
    /* no pool byte the caller never wrote goes back */
    if (outLength > inLength) {
        RdcuClUtSet(buf + inLength, 0, outLength - inLength);
    }
    if (cmd->PtPlan.DataLength != 0 && direct) {
        if (irp->MdlAddress != NULL ||
            (irp->RequestorMode == UserMode && (PVOID)irp->Tail.Overlay.Thread != (PVOID)KeGetCurrentThread())) {
            /* not in the thread that sent it: its address cannot be read in
               the caller's space here */
            UasPdCmdPut(cmd);
            return UasFeComplete(irp, STATUS_INVALID_DEVICE_REQUEST, 0);
        }
#if defined(_WIN64)
        address = ((ULONG_PTR)cmd->PtPlan.DataPtrHi << 32) | (ULONG_PTR)cmd->PtPlan.DataPtrLo;
#else
        address = (ULONG_PTR)cmd->PtPlan.DataPtrLo;
#endif
        s = PdLockUser((PVOID)address, cmd->PtPlan.DataLength, irp->RequestorMode,
                       (BOOLEAN)(cmd->PtPlan.Dir == UAS_DIR_IN), &cmd->UserMdl);
        if (!NT_SUCCESS(s)) {
            UasPdCmdPut(cmd);
            return UasFeComplete(irp, s, 0);
        }
        sys = (PUCHAR)MmMapLockedPages(cmd->UserMdl, KernelMode);
        if (sys == NULL) {
            PdPassRelease(cmd);
            UasPdCmdPut(cmd);
            return UasFeComplete(irp, STATUS_INSUFFICIENT_RESOURCES, 0);
        }
        /* the mapping's address is the buffer's, its offset in its page in it */
        data = sys;
    } else if (cmd->PtPlan.DataLength != 0) {
        data = buf + cmd->PtPlan.DataOffset;
    }
    PdPassSubmit(fdo, cmd, cmd->PtPlan.Cdb, cmd->PtPlan.CdbLength, data, cmd->PtPlan.DataLength, cmd->PtPlan.Dir,
                 cmd->PtPlan.Timeout);
    return STATUS_PENDING;
}

/* The SMART requests as disk.sys sends them (xHCI98's uasMiniport,
   uas_pdo.c 1090-1185): IOCTL_SCSI_MINIPORT, signature SCSIDISK; SMART's
   version answered here, or not supported for a drive set
   RdcUsbUasNoAtaPassThrough; any other code planned into an ATA
   PASS-THROUGH (16) for the engine, which answers it itself for a drive set
   so or one that refused it (class D). Anything else keeps
   STATUS_INVALID_DEVICE_REQUEST. */
static NTSTATUS PdMiniport(UAS_PDO *pdo, UAS_FDO *fdo, PIRP irp, ULONG inLength, ULONG outLength)
{
    PUCHAR buf = (PUCHAR)irp->AssociatedIrp.SystemBuffer;
    RDCUUAS_STATS stats;
    RDCUCL_INST *inst;
    UAS_CMD *cmd;
    ULONG check;
    ULONG control;
    ULONG timeout;
    ULONG capacity;
    ULONG room;
    ULONG err;

    if (buf == NULL) {
        return UasFeComplete(irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    }
    check = UasSiocCheck(buf, inLength, outLength, &control, &timeout, &capacity);
    if (check != UAS_PT_OK) {
        PdRefused(pdo, "miniport request (check, in, out)", check, inLength, outLength);
        return UasFeComplete(irp, PdPlanStatus(check), 0);
    }
    if (outLength > inLength) {
        RdcuClUtSet(buf + inLength, 0, outLength - inLength);
    }
    room = outLength - UAS_SIOC_LENGTH;
    if (capacity < room) {
        room = capacity;
    }
    if (control == UAS_SIOC_SMART_VERSION) {
        /* a drive no ATA command reaches offers no SMART, and says so at the
           first question, as Windows's own usbstor.sys answers a Bulk-Only
           stick (the candidate's reason, uas_pdo.c 1128-1135) */
        inst = UasFeEnter(fdo);
        if (inst == NULL) {
            return UasFeComplete(irp, STATUS_NO_SUCH_DEVICE, 0);
        }
        RdcuUasStats(inst, &stats);
        UasFeLeave(fdo);
        if (stats.NoAtaPassThrough) {
            return UasFeComplete(irp, STATUS_NOT_SUPPORTED, 0);
        }
        if (inLength - UAS_SIOC_LENGTH < UAS_SMART_VERSION_LENGTH || room < UAS_SMART_VERSION_LENGTH) {
            return UasFeComplete(irp, STATUS_INVALID_PARAMETER, 0);
        }
        UasSmartVersion(buf + UAS_SIOC_LENGTH);
        PdSiocReply(buf, 0, UAS_SMART_VERSION_LENGTH);
        return UasFeComplete(irp, STATUS_SUCCESS, UAS_SIOC_LENGTH + UAS_SMART_VERSION_LENGTH);
    }
    cmd = PdCmdNew(pdo, UAS_CMD_SMART, irp, NULL);
    if (cmd == NULL) {
        return UasFeComplete(irp, STATUS_INSUFFICIENT_RESOURCES, 0);
    }
    cmd->OutLength = outLength;
    cmd->Room = room;
    err = UasSmartPlan(control, buf + UAS_SIOC_LENGTH, inLength - UAS_SIOC_LENGTH, room, &cmd->Smart);
    if (err != UAS_SMART_NO_ERROR) {
        /* refused: the IRP fails, so nothing of this reaches the caller;
           written for a sender that reads its buffer anyway */
        if (room >= UAS_SMART_OUT_HEADER) {
            RdcuClUtSet(buf + UAS_SIOC_LENGTH, 0, UAS_SMART_OUT_HEADER);
            buf[UAS_SIOC_LENGTH + 4] = (UCHAR)err;
            PdSiocReply(buf, err, UAS_SMART_OUT_HEADER);
        }
        UasPdCmdPut(cmd);
        return UasFeComplete(irp, STATUS_INVALID_PARAMETER, 0);
    }
    if (cmd->Smart.DataLength != 0) {
        cmd->Data = (PUCHAR)ExAllocatePoolWithTag(NonPagedPool, cmd->Smart.DataLength, UAS_FE_TAG);
        if (cmd->Data == NULL) {
            UasPdCmdPut(cmd);
            return UasFeComplete(irp, STATUS_INSUFFICIENT_RESOURCES, 0);
        }
    }
    PdPassSubmit(fdo, cmd, cmd->Smart.Cdb, 16, cmd->Data, cmd->Smart.DataLength,
                 (cmd->Smart.DataLength != 0) ? UAS_DIR_IN : UAS_DIR_NONE, UasPtTimeout(timeout));
    return STATUS_PENDING;
}

/* ------------------------------------------------------------------ */
/* Device control: the storage property queries, the SCSI address     */
/* ------------------------------------------------------------------ */

static ULONG PdPutString(PUCHAR base, ULONG at, const UCHAR *s, ULONG n)
{
    ULONG i;

    for (i = 0; i < n; i++) {
        base[at + i] = (UCHAR)((s[i] >= 0x20 && s[i] < 0x7F) ? s[i] : ' ');
    }
    base[at + n] = 0;
    return at + n + 1;
}

/* StorageDeviceProperty, as the candidate's uasDeviceProperty (uas_pdo.c
   673-723), the serial that of the unit's making (record 0046, section 5):
   built whole, then as much copied out as the caller's buffer holds. */
static NTSTATUS PdDeviceProperty(UAS_PDO *pdo, UAS_FDO *fdo, PVOID out, ULONG outLength, ULONG *written)
{
    PSTORAGE_DEVICE_DESCRIPTOR d;
    PUCHAR b;
    ULONG size;
    ULONG at;
    ULONG serialLength;

    for (serialLength = 0; serialLength < UAS_SERIAL_MAX - 1 && pdo->Serial[serialLength] != 0; serialLength++) {
    }
    size = (ULONG)FIELD_OFFSET(STORAGE_DEVICE_DESCRIPTOR, RawDeviceProperties) + RDCUUAS_INQUIRY_LENGTH + 9 + 17 + 5 +
           (serialLength != 0 ? serialLength + 1 : 0);
    d = (PSTORAGE_DEVICE_DESCRIPTOR)ExAllocatePoolWithTag(NonPagedPool, size, UAS_FE_TAG);
    if (d == NULL) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RdcuClUtSet(d, 0, size);
    b = (PUCHAR)d;
    d->Version = sizeof(STORAGE_DEVICE_DESCRIPTOR);
    d->Size = size;
    d->DeviceType = (UCHAR)(pdo->Inquiry[0] & 0x1F);
    d->DeviceTypeModifier = (UCHAR)(pdo->Inquiry[1] & 0x7F);
    d->RemovableMedia = (BOOLEAN)((pdo->Inquiry[1] & 0x80) != 0);
    d->CommandQueueing = fdo->Streamed;
    d->BusType = BusTypeUsb;
    d->RawPropertiesLength = RDCUUAS_INQUIRY_LENGTH;
    at = (ULONG)FIELD_OFFSET(STORAGE_DEVICE_DESCRIPTOR, RawDeviceProperties);
    RdcuClUtCopy(b + at, pdo->Inquiry, RDCUUAS_INQUIRY_LENGTH);
    at += RDCUUAS_INQUIRY_LENGTH;
    d->VendorIdOffset = at;
    at = PdPutString(b, at, pdo->Inquiry + 8, 8);
    d->ProductIdOffset = at;
    at = PdPutString(b, at, pdo->Inquiry + 16, 16);
    d->ProductRevisionOffset = at;
    at = PdPutString(b, at, pdo->Inquiry + 32, 4);
    if (serialLength != 0) {
        d->SerialNumberOffset = at;
        (void)PdPutString(b, at, (const UCHAR *)pdo->Serial, serialLength);
    } else {
        d->SerialNumberOffset = 0;
    }
    if (outLength > size) {
        outLength = size;
    }
    RdcuClUtCopy(out, d, outLength);
    *written = outLength;
    ExFreePool(d);
    return STATUS_SUCCESS;
}

/* StorageAdapterProperty, as the candidate's uasAdapterProperty (uas_pdo.c
   725-753): the engine's largest command and its transport. */
static NTSTATUS PdAdapterProperty(UAS_FDO *fdo, PVOID out, ULONG outLength, ULONG *written)
{
    STORAGE_ADAPTER_DESCRIPTOR a;
    ULONG bytes;

    bytes = RdcuUasFmTransfer(fdo->Mapper, fdo->MaxTransfer);
    RdcuClUtSet(&a, 0, sizeof(a));
    a.Version = sizeof(STORAGE_ADAPTER_DESCRIPTOR);
    a.Size = sizeof(STORAGE_ADAPTER_DESCRIPTOR);
    a.MaximumTransferLength = bytes;
    a.MaximumPhysicalPages = bytes / PAGE_SIZE + 1;
    a.AlignmentMask = 0;
    a.AdapterUsesPio = FALSE;
    a.AdapterScansDown = FALSE;
    a.CommandQueueing = fdo->Streamed;
    a.AcceleratedTransfer = FALSE;
    a.BusType = (UCHAR)BusTypeUsb;
    a.BusMajorVersion = 2;
    a.BusMinorVersion = 0;
    if (outLength > sizeof(a)) {
        outLength = sizeof(a);
    }
    RdcuClUtCopy(out, &a, outLength);
    *written = outLength;
    return STATUS_SUCCESS;
}

/* One bit per denied code, with the property and SRB channels kept. */
static ULONG PdMapperIoctlBit(ULONG code)
{
    switch (code) {
    case IOCTL_SCSI_PASS_THROUGH:        return 1;
    case IOCTL_SCSI_PASS_THROUGH_DIRECT: return 2;
    case IOCTL_ATA_PASS_THROUGH:         return 4;
    case IOCTL_ATA_PASS_THROUGH_DIRECT:  return 8;
    case IOCTL_SCSI_MINIPORT:            return 16;
    default:                           return 0;
    }
}

static BOOLEAN PdMapperRefuseIoctl(UAS_PDO *pdo, UAS_FDO *fdo, ULONG code)
{
    ULONG bit = PdMapperIoctlBit(code);
    KIRQL irql;
    BOOLEAN log;

    if (bit == 0) {
        return FALSE;
    }
    KeAcquireSpinLock(&fdo->Lock, &irql);
    log = (BOOLEAN)((pdo->MapperIoctls & bit) == 0);
    pdo->MapperIoctls |= bit;
    KeReleaseSpinLock(&fdo->Lock, irql);
    if (log) {
        RdcuClUtLog(RDCUCL_UT_INFO, "rdcuaspd: mapper unit %lu denied IOCTL %08lx\n",
                    (unsigned long)pdo->Lun, (unsigned long)code);
    }
    return TRUE;
}

static NTSTATUS PdControl(UAS_PDO *pdo, UAS_FDO *fdo, PIRP irp)
{
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(irp);
    ULONG inLength = sl->Parameters.DeviceIoControl.InputBufferLength;
    ULONG outLength = sl->Parameters.DeviceIoControl.OutputBufferLength;
    PSTORAGE_PROPERTY_QUERY query;
    PSCSI_ADDRESS address;
    STORAGE_PROPERTY_ID id;
    STORAGE_QUERY_TYPE type;
    ULONG written = 0;
    NTSTATUS s;

    ULONG code = sl->Parameters.DeviceIoControl.IoControlCode;

    if (fdo->Mapper && PdMapperRefuseIoctl(pdo, fdo, code)) {
        return UasFeComplete(irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    }
    switch (code) {
    case IOCTL_STORAGE_QUERY_PROPERTY:
        if (inLength < (ULONG)FIELD_OFFSET(STORAGE_PROPERTY_QUERY, AdditionalParameters)) {
            s = STATUS_INFO_LENGTH_MISMATCH;
            break;
        }
        /* METHOD_BUFFERED: in and out share the buffer, so the query is
           read before anything is written */
        query = (PSTORAGE_PROPERTY_QUERY)irp->AssociatedIrp.SystemBuffer;
        id = query->PropertyId;
        type = query->QueryType;
        if (id != StorageDeviceProperty && id != StorageAdapterProperty) {
            PdRefused(pdo, "property query (property, type)", (ULONG)id, (ULONG)type, 0);
            s = STATUS_NOT_SUPPORTED;
        } else if (type == PropertyExistsQuery) {
            s = STATUS_SUCCESS;
        } else if (type != PropertyStandardQuery) {
            PdRefused(pdo, "property query (property, type)", (ULONG)id, (ULONG)type, 0);
            s = STATUS_NOT_SUPPORTED;
        } else if (outLength < sizeof(STORAGE_DESCRIPTOR_HEADER)) {
            s = STATUS_INFO_LENGTH_MISMATCH;
        } else if (id == StorageDeviceProperty) {
            s = PdDeviceProperty(pdo, fdo, irp->AssociatedIrp.SystemBuffer, outLength, &written);
        } else {
            s = PdAdapterProperty(fdo, irp->AssociatedIrp.SystemBuffer, outLength, &written);
        }
        break;

    case IOCTL_SCSI_GET_ADDRESS:
        /* the port number the function device holds (question 926),
           which no other driver taking SCSI port numbers by name holds;
           port 0, as xHCI98 answered, is the address of the first disk on
           the system's own first port */
        if (fdo->PortDev == NULL && !fdo->Mapper) {
            s = STATUS_INVALID_DEVICE_REQUEST;
            break;
        }
        if (outLength < sizeof(SCSI_ADDRESS)) {
            s = STATUS_BUFFER_TOO_SMALL;
            break;
        }
        address = (PSCSI_ADDRESS)irp->AssociatedIrp.SystemBuffer;
        address->Length = sizeof(SCSI_ADDRESS);
        address->PortNumber = (UCHAR)(fdo->Mapper ? 0 : fdo->PortNumber);
        address->PathId = 0;
        address->TargetId = 0;
        address->Lun = (UCHAR)pdo->Lun;
        written = sizeof(SCSI_ADDRESS);
        s = STATUS_SUCCESS;
        break;

    case IOCTL_SCSI_PASS_THROUGH:
        return PdPassThrough(pdo, fdo, irp, UAS_PT_SCSI, inLength, outLength);
    case IOCTL_SCSI_PASS_THROUGH_DIRECT:
        return PdPassThrough(pdo, fdo, irp, UAS_PT_SCSI_DIRECT, inLength, outLength);
    case IOCTL_ATA_PASS_THROUGH:
        return PdPassThrough(pdo, fdo, irp, UAS_PT_ATA, inLength, outLength);
    case IOCTL_ATA_PASS_THROUGH_DIRECT:
        return PdPassThrough(pdo, fdo, irp, UAS_PT_ATA_DIRECT, inLength, outLength);
    case IOCTL_SCSI_MINIPORT:
        return PdMiniport(pdo, fdo, irp, inLength, outLength);

    default:
        if (fdo->Mapper) {
            if (PdMapperLog(pdo, &pdo->MapperUnknown)) {
                RdcuClUtLog(RDCUCL_UT_INFO, "rdcuaspd: mapper unit %lu unknown IOCTL %08lx\n",
                            (unsigned long)pdo->Lun, (unsigned long)code);
            }
        } else {
            PdRefused(pdo, "device control (code, in, out)", code, inLength, outLength);
        }
        s = STATUS_INVALID_DEVICE_REQUEST;
        break;
    }
    return UasFeComplete(irp, s, written);
}

/* ------------------------------------------------------------------ */
/* Plug and Play and power of a unit's device                         */
/* ------------------------------------------------------------------ */

/* An id from the pure part, widened into pool Plug and Play frees. */
static NTSTATUS PdQueryId(UAS_PDO *pdo, ULONG kind, PIRP irp)
{
    char *ascii;
    PWCHAR wide;
    ULONG length;
    ULONG i;

    ascii = (char *)ExAllocatePoolWithTag(PagedPool, PD_ID_BUFFER, UAS_FE_TAG);
    if (ascii == NULL) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    /* the serial of the unit's making, or none: the instance is then the
       unit's number alone (record 0046, section 5) */
    length = UasBuildId(kind, pdo->Inquiry, RDCUUAS_INQUIRY_LENGTH, pdo->Serial[0] != 0 ? pdo->Serial : NULL,
                        pdo->Lun, ascii, PD_ID_BUFFER);
    if (length == 0) {
        ExFreePool(ascii);
        return STATUS_UNSUCCESSFUL;
    }
    wide = (PWCHAR)ExAllocatePoolWithTag(PagedPool, length * sizeof(WCHAR), UAS_FE_TAG);
    if (wide == NULL) {
        ExFreePool(ascii);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    for (i = 0; i < length; i++) {
        wide[i] = (WCHAR)(UCHAR)ascii[i];
    }
    ExFreePool(ascii);
    irp->IoStatus.Information = (ULONG_PTR)wide;
    return STATUS_SUCCESS;
}

/* As the candidate's uasCapabilities (uas_pdo.c 263-296): UniqueID with
   the serial of the unit's making alone. */
static NTSTATUS PdCapabilities(UAS_PDO *pdo, PDEVICE_CAPABILITIES caps)
{
    ULONG i;

    if (caps->Version != 1 || caps->Size < sizeof(DEVICE_CAPABILITIES)) {
        return STATUS_UNSUCCESSFUL;
    }
    caps->LockSupported = FALSE;
    caps->EjectSupported = FALSE;
    caps->Removable = FALSE;
    caps->DockDevice = FALSE;
    caps->UniqueID = (BOOLEAN)(pdo->Serial[0] != 0);
    caps->SilentInstall = FALSE;
    caps->RawDeviceOK = FALSE;
    caps->SurpriseRemovalOK = TRUE;
    caps->DeviceD1 = FALSE;
    caps->DeviceD2 = FALSE;
    caps->WakeFromD0 = FALSE;
    caps->WakeFromD1 = FALSE;
    caps->WakeFromD2 = FALSE;
    caps->WakeFromD3 = FALSE;
    caps->Address = pdo->Lun;
    caps->UINumber = pdo->Lun;
    caps->DeviceState[PowerSystemWorking] = PowerDeviceD0;
    for (i = PowerSystemSleeping1; i < PowerSystemMaximum; i++) {
        caps->DeviceState[i] = PowerDeviceD3;
    }
    caps->SystemWake = PowerSystemUnspecified;
    caps->DeviceWake = PowerDeviceUnspecified;
    return STATUS_SUCCESS;
}

/* The unit closed in the engine (question 702): admission closed, then
   RdcuUasCloseLun, which ends the unit's requests, those its hold keeps
   included, and lifts the hold, and may wait. Context: PASSIVE. */
static void PdClose(UAS_PDO *pdo, UAS_FDO *fdo, ULONG srbStatus)
{
    RDCUCL_INST *inst;
    KIRQL irql;

    KeAcquireSpinLock(&fdo->Lock, &irql);
    pdo->Open = FALSE;
    KeReleaseSpinLock(&fdo->Lock, irql);
    inst = UasFeEnter(fdo);
    if (inst != NULL) {
        (void)RdcuUasCloseLun(inst, pdo->Lun, srbStatus);
        UasFeLeave(fdo);
    }
}

/* Off its function device's list and its dispatches run down, for a unit
   no longer listed whose removal has come (the candidate's uasPdoUnlink,
   uas_pdo.c 239-261). Context: PASSIVE. */
static void PdUnlink(UAS_PDO *pdo, UAS_FDO *fdo)
{
    KIRQL irql;
    ULONG i;

    KeAcquireSpinLock(&fdo->Lock, &irql);
    for (i = 0; i < fdo->UnitCount; i++) {
        if (fdo->Units[i] == pdo) {
            fdo->UnitCount--;
            fdo->Units[i] = fdo->Units[fdo->UnitCount];
            fdo->Units[fdo->UnitCount] = NULL;
            break;
        }
    }
    KeReleaseSpinLock(&fdo->Lock, irql);
    UasPdRundown(pdo);
}

static NTSTATUS PdPnp(UAS_PDO *pdo, UAS_FDO *fdo, PIRP irp)
{
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(irp);
    NTSTATUS s = irp->IoStatus.Status;
    PDEVICE_RELATIONS rel;
    PDEVICE_OBJECT self = pdo->Self;
    BOOLEAN deleteIt = FALSE;
    RDCUCL_INST *inst;
    RDCUCL_STATUS st;
    KIRQL irql;

    switch (sl->MinorFunction) {
    case IRP_MN_START_DEVICE:
        inst = UasFeEnter(fdo);
        if (inst == NULL) {
            s = STATUS_NO_SUCH_DEVICE;
            break;
        }
        st = RdcuUasOpenLun(inst, pdo->Lun);
        UasFeLeave(fdo);
        if (st != RDCUCL_OK) {
            /* the engine takes no request for the unit (gone, or ended as a
               failed reset ends it): the start fails */
            s = (st == RDCUCL_E_GONE) ? STATUS_NO_SUCH_DEVICE : STATUS_UNSUCCESSFUL;
            break;
        }
        KeAcquireSpinLock(&fdo->Lock, &irql);
        pdo->Open = TRUE;
        KeReleaseSpinLock(&fdo->Lock, irql);
        pdo->Gone = FALSE;
        pdo->Started = TRUE;
        pdo->Removed = FALSE;
        s = STATUS_SUCCESS;
        break;

    case IRP_MN_QUERY_STOP_DEVICE:
    case IRP_MN_CANCEL_STOP_DEVICE:
    case IRP_MN_QUERY_REMOVE_DEVICE:
    case IRP_MN_CANCEL_REMOVE_DEVICE:
        s = STATUS_SUCCESS;
        break;

    case IRP_MN_STOP_DEVICE:
        pdo->Started = FALSE;
        PdClose(pdo, fdo, RDCUUAS_SRB_REQUEST_FLUSHED);
        s = STATUS_SUCCESS;
        break;

    case IRP_MN_SURPRISE_REMOVAL:
        /* from here every request but a close or a cleanup is answered
           no device, before any reaches the engine or the thread */
        pdo->Gone = TRUE;
        pdo->Started = FALSE;
        PdClose(pdo, fdo, RDCUUAS_SRB_NO_DEVICE);
        s = STATUS_SUCCESS;
        break;

    case IRP_MN_REMOVE_DEVICE:
        /* closed and its requests finished before the claim is cleared;
           the device stays while its function device lists it, and one no
           longer listed goes now (the candidate's) */
        pdo->Started = FALSE;
        PdClose(pdo, fdo, RDCUUAS_SRB_NO_DEVICE);
        KeAcquireSpinLock(&fdo->Lock, &irql);
        pdo->Claimed = FALSE;
        deleteIt = (BOOLEAN)!pdo->Present;
        KeReleaseSpinLock(&fdo->Lock, irql);
        pdo->Removed = TRUE;
        s = STATUS_SUCCESS;
        break;

    case IRP_MN_QUERY_ID:
        switch (sl->Parameters.QueryId.IdType) {
        case BusQueryDeviceID:
            s = PdQueryId(pdo, UAS_ID_DEVICE, irp);
            break;
        case BusQueryHardwareIDs:
            s = PdQueryId(pdo, UAS_ID_HARDWARE, irp);
            break;
        case BusQueryCompatibleIDs:
            s = PdQueryId(pdo, UAS_ID_COMPATIBLE, irp);
            break;
        case BusQueryInstanceID:
            s = PdQueryId(pdo, UAS_ID_INSTANCE, irp);
            break;
        default:
            break;
        }
        break;

    case IRP_MN_QUERY_DEVICE_TEXT:
        if (sl->Parameters.QueryDeviceText.DeviceTextType == DeviceTextDescription) {
            s = PdQueryId(pdo, UAS_ID_TEXT, irp);
        }
        break;

    case IRP_MN_QUERY_CAPABILITIES:
        s = PdCapabilities(pdo, sl->Parameters.DeviceCapabilities.Capabilities);
        break;

    case IRP_MN_QUERY_DEVICE_RELATIONS:
        if (sl->Parameters.QueryDeviceRelations.Type == TargetDeviceRelation) {
            rel = (PDEVICE_RELATIONS)ExAllocatePoolWithTag(PagedPool, sizeof(DEVICE_RELATIONS), UAS_FE_TAG);
            if (rel == NULL) {
                s = STATUS_INSUFFICIENT_RESOURCES;
                break;
            }
            ObReferenceObject(self);
            rel->Count = 1;
            rel->Objects[0] = self;
            irp->IoStatus.Information = (ULONG_PTR)rel;
            s = STATUS_SUCCESS;
        }
        break;

    default:
        break;
    }
    if (deleteIt) {
        PdUnlink(pdo, fdo);
    }
    irp->IoStatus.Status = s;
    IoCompleteRequest(irp, IO_NO_INCREMENT);
    if (deleteIt && !pdo->Kept) {
        IoDeleteDevice(self);
    }
    return s;
}

/* The unit has no power of its own (the candidate's UasPdoPower): the
   device's is the bus's, and the class driver sends START STOP UNIT
   itself. */
static NTSTATUS PdPower(PIRP irp)
{
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(irp);
    NTSTATUS s = irp->IoStatus.Status;

    if (sl->MinorFunction == IRP_MN_SET_POWER || sl->MinorFunction == IRP_MN_QUERY_POWER) {
        s = STATUS_SUCCESS;
    }
    PoStartNextPowerIrp(irp);
    irp->IoStatus.Status = s;
    IoCompleteRequest(irp, IO_NO_INCREMENT);
    return s;
}

NTSTATUS UasPdDispatch(UAS_PDO *pdo, PIRP irp)
{
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(irp);
    PSCSI_REQUEST_BLOCK srb;
    UAS_FDO *fdo;
    NTSTATUS s;

    if (sl->MajorFunction == IRP_MJ_POWER) {
        return PdPower(irp);
    }
    if (sl->MajorFunction == IRP_MJ_PNP) {
        /* Plug and Play reaches a unit's device only while its function
           device is there (the candidate's LIFETIME note), and takes no
           part in the rundown its own removal waits for */
        fdo = pdo->Fdo;
        if (fdo == NULL) {
            /* its function device is gone (record 0037, section 8): its
               own removal deletes it, but for what a kept request reaches;
               decided before the completion, which ends the IRP's stack */
            PDEVICE_OBJECT self = pdo->Self;
            BOOLEAN deleteIt = FALSE;

            s = irp->IoStatus.Status;
            if (sl->MinorFunction == IRP_MN_REMOVE_DEVICE) {
                pdo->Removed = TRUE;
                deleteIt = (BOOLEAN)!pdo->Kept;
                s = STATUS_SUCCESS;
            }
            irp->IoStatus.Status = s;
            IoCompleteRequest(irp, IO_NO_INCREMENT);
            if (deleteIt) {
                IoDeleteDevice(self);
            }
            return s;
        }
        return PdPnp(pdo, fdo, irp);
    }
    if (!PdEnter(pdo)) {
        if (sl->MajorFunction == IRP_MJ_SCSI && sl->Parameters.Scsi.Srb != NULL) {
            return PdSrbAtOnce(irp, sl->Parameters.Scsi.Srb, RDCUUAS_SRB_NO_DEVICE);
        }
        return UasFeComplete(irp, STATUS_NO_SUCH_DEVICE, 0);
    }
    fdo = pdo->Fdo;
    switch (sl->MajorFunction) {
    case IRP_MJ_SCSI:
        srb = sl->Parameters.Scsi.Srb;
        if (srb == NULL) {
            s = UasFeComplete(irp, STATUS_INVALID_PARAMETER, 0);
        } else if (fdo == NULL || !pdo->Present || pdo->Gone) {
            s = PdSrbAtOnce(irp, srb, RDCUUAS_SRB_NO_DEVICE);
        } else {
            s = PdScsi(pdo, fdo, irp, srb);
        }
        break;
    case IRP_MJ_DEVICE_CONTROL:
        s = (fdo == NULL || !pdo->Present || pdo->Gone) ? UasFeComplete(irp, STATUS_NO_SUCH_DEVICE, 0)
                                                        : PdControl(pdo, fdo, irp);
        break;
    case IRP_MJ_CREATE:
        s = UasFeComplete(irp, pdo->Gone ? STATUS_NO_SUCH_DEVICE : STATUS_SUCCESS, 0);
        break;
    case IRP_MJ_CLOSE:
    case IRP_MJ_CLEANUP:
        s = UasFeComplete(irp, STATUS_SUCCESS, 0);
        break;
    case IRP_MJ_SYSTEM_CONTROL:
        s = irp->IoStatus.Status;
        IoCompleteRequest(irp, IO_NO_INCREMENT);
        break;
    default:
        PdRefused(pdo, "request (major, minor)", sl->MajorFunction, sl->MinorFunction, 0);
        s = UasFeComplete(irp, STATUS_INVALID_DEVICE_REQUEST, 0);
        break;
    }
    PdLeave(pdo);
    return s;
}

static LONG PdNames;     /* the last number a unit's name took, for the driver's run */

/* A unit's device, named \Device\RdcuUas<n> with FILE_DEVICE_SECURE_OPEN on NT,
   so that an open of any name below it is checked against the named
   device's own security, which a program's pass-through rests on (record
   0046, section 6.3; question 1024; the candidate's UasPdoCreate, uas_pdo.c
   161-169): the next number for a name held, at most UAS_PD_NAMES_MAX
   tries, then a device with no name. Made for the SRB child family (record 0037,
   section 3). */
NTSTATUS UasPdCreate(UAS_FDO *fdo, ULONG lun, const UCHAR *inquiry, UAS_PDO **made)
{
    PDEVICE_OBJECT self = NULL;
    UAS_PDO *pdo;
    WCHAR name[32];
    UNICODE_STRING u;
    NTSTATUS s = STATUS_OBJECT_NAME_COLLISION;
    ULONG tries;
    ULONG characteristics = RdcuPlatIsVmm() ? 0 : FILE_DEVICE_SECURE_OPEN;

    *made = NULL;
    for (tries = 0; tries < UAS_PD_NAMES_MAX; tries++) {
        u.Length = (USHORT)(UasFeName(name, "\\Device\\RdcuUas", (ULONG)InterlockedIncrement(&PdNames)) *
                            sizeof(WCHAR));
        u.MaximumLength = (USHORT)(u.Length + sizeof(WCHAR));
        u.Buffer = name;
        s = IoCreateDevice(UasFeDriver, sizeof(UAS_PDO), &u, FILE_DEVICE_MASS_STORAGE, characteristics, FALSE,
                           &self);
        if (s != STATUS_OBJECT_NAME_COLLISION) {
            break;
        }
    }
    if (!NT_SUCCESS(s)) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcuaspd: unit %lu: no name (%08lx), made with none\n", (unsigned long)lun,
                    (unsigned long)s);
        s = IoCreateDevice(UasFeDriver, sizeof(UAS_PDO), NULL, FILE_DEVICE_MASS_STORAGE, 0, FALSE, &self);
    }
    if (!NT_SUCCESS(s)) {
        return s;
    }
    pdo = (UAS_PDO *)self->DeviceExtension;
    RdcuClUtSet(pdo, 0, sizeof(UAS_PDO));
    pdo->Kind = UAS_FE_KIND_PDO;
    pdo->Self = self;
    pdo->Fdo = fdo;
    pdo->Lun = lun;
    /* the serial of this unit's making, kept for its life (question 1021) */
    RdcuClUtCopy(pdo->Serial, fdo->Serial, UAS_SERIAL_MAX);
    pdo->Serial[UAS_SERIAL_MAX - 1] = 0;
    pdo->Present = TRUE;
    pdo->Open = TRUE;      /* every unit is open from the engine's Attach (rdcuasif.h) */
    pdo->Busy = 1;
    KeInitializeEvent(&pdo->Idle, NotificationEvent, FALSE);
    RdcuClUtCopy(pdo->Inquiry, inquiry, RDCUUAS_INQUIRY_LENGTH);
    self->Flags |= DO_DIRECT_IO | DO_POWER_PAGABLE;
    self->Flags &= ~DO_DEVICE_INITIALIZING;
    *made = pdo;
    return STATUS_SUCCESS;
}
