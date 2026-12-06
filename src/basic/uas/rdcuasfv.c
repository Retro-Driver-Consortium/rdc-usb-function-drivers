/*
 * rdcuasfv.c - the UAS units on Windows 98 and ME (design record 0047,
 * sections 5 to 7; roadmap task 4.6): in the x86 image under VMM, the
 * storage unit core (src/basic/storage/rdcumsco.c) attached over the UAS
 * engine by the transport of rdcuasmu.c, on a WDM host of its own with no
 * lower device, and its notices passed to the storage upper side to the
 * I/O Supervisor (record 0034), built into this image a second time with
 * the UAS image's names (RDCUMS_IB_UAS, rdcumsib.h). The side's table is
 * taken at DriverEntry (RdcuMsIvSide, given the driver key DriverEntry
 * was given, by whose DevLoader the side tells NTKERN from WINWDM.386;
 * record 0034, section 2.16); without it (another loader, or no holding
 * device) nothing here runs and each unit is named in the log, as
 * before. A WDM 1.0 file: it imports only what Windows 98 first edition
 * and Second Edition both export. x86 alone: no VMM runs an amd64 image.
 *
 * No device-kind logic: the units, their media and their commands are the
 * unit core's and the engine's; the side's are the side's. Here the side
 * is given what the storage front end (rdcumswd.c) gives it: the requests
 * of its own devices, first; its children in the bus relations; its Gone
 * at the removal; the unit core's three notices with the function device
 * as Fe; RdcuMsWdRescan.
 *
 * The order (section 5): at each start the engine is bound and its
 * instance published (rdcuasfd.c, FdBind) before the unit core's host is
 * made, the device published on it under this file's lock and the host
 * started, so that the notices from inside the unit core's Attach find
 * the device; at a stop the engine is stopped first (rdcuasfd.c, FdUnbind),
 * then the unit core's host, its Detach telling the side its units leave,
 * then the device unpublished and the host deleted, so that a completion
 * of the engine's never comes after the host is gone (section 6).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <wdm.h>
#include <srb.h>
#include "rdcuasfe.h"
#include "rdcumsis.h"
#include "rdcuclut.h"
#include "rdcuplat.h"

#if !defined(_WIN64)

static KSPIN_LOCK FvLock;
static UAS_FDO *FvList;                 /* the devices whose unit core's host stands */
static const RDCUMS_WD_SIDE *FvSide;    /* the side, or NULL */

/* ------------------------------------------------------------------ */
/* The devices by their unit core's host                              */
/* ------------------------------------------------------------------ */

static UAS_FDO *FvOf(RDCUCL_HOST *host)
{
    UAS_FDO *f;
    KIRQL irql;

    if (host == NULL) {
        return NULL;
    }
    KeAcquireSpinLock(&FvLock, &irql);
    for (f = FvList; f != NULL && f->MsHost != host; f = f->FvNext) {
    }
    KeReleaseSpinLock(&FvLock, irql);
    return f;
}

static void FvLink(UAS_FDO *fdo, RDCUCL_HOST *host)
{
    KIRQL irql;

    KeAcquireSpinLock(&FvLock, &irql);
    fdo->MsHost = host;
    fdo->FvNext = FvList;
    FvList = fdo;
    KeReleaseSpinLock(&FvLock, irql);
}

static void FvUnlink(UAS_FDO *fdo)
{
    UAS_FDO **at;
    KIRQL irql;

    KeAcquireSpinLock(&FvLock, &irql);
    for (at = &FvList; *at != NULL && *at != fdo; at = &(*at)->FvNext) {
    }
    if (*at != NULL) {
        *at = fdo->FvNext;
    }
    fdo->FvNext = NULL;
    fdo->MsHost = NULL;
    KeReleaseSpinLock(&FvLock, irql);
}

/* ------------------------------------------------------------------ */
/* The unit core's notices (rdcumsun.h) and the side's rescan          */
/* ------------------------------------------------------------------ */

void RdcuMsUnitArrived(RDCUCL_HOST *Host, RDCUMS_UNIT *Unit)
{
    UAS_FDO *fdo = FvOf(Host);

    if (fdo != NULL && FvSide != NULL) {
        FvSide->Arrived(fdo, Unit);
    }
}

void RdcuMsUnitLeft(RDCUCL_HOST *Host, RDCUMS_UNIT *Unit)
{
    UAS_FDO *fdo = FvOf(Host);

    if (fdo != NULL && FvSide != NULL) {
        FvSide->Left(fdo, Unit);
    }
}

void RdcuMsMediumChanged(RDCUCL_HOST *Host, RDCUMS_UNIT *Unit)
{
    UAS_FDO *fdo = FvOf(Host);

    if (fdo != NULL && FvSide != NULL) {
        FvSide->Changed(fdo, Unit);
    }
}

void RdcuMsWdRescan(PVOID Fe)
{
    IoInvalidateDeviceRelations(((UAS_FDO *)Fe)->Pdo, BusRelations);
}

PVOID RdcuMsWdPdo(PVOID Fe)
{
    return ((UAS_FDO *)Fe)->Pdo;
}

/* ------------------------------------------------------------------ */
/* The unit core's class table over the engine (record 0047, section 2) */
/* ------------------------------------------------------------------ */

static RDCUCL_INST *FvEnter(PVOID fe)
{
    return UasFeEnter((UAS_FDO *)fe);
}

static void FvLeave(PVOID fe)
{
    UasFeLeave((UAS_FDO *)fe);
}

/* The attach over the engine: the device found by its unit core's host,
   published before the host was started, and its transport given. */
static RDCUCL_STATUS FvAttach(RDCUCL_HOST *host, RDCUCL_DEV *dev, ULONG ifn, RDCUCL_INST **inst)
{
    UAS_FDO *fdo = FvOf(host);

    (void)dev;
    (void)ifn;
    if (fdo == NULL) {
        *inst = NULL;
        return RDCUCL_E_PARAM;
    }
    return RdcuMsAttachOver(host, &fdo->Xport, inst);
}

static void FvDetach(RDCUCL_INST *inst)
{
    RdcuMsClass.Detach(inst);
}

static ULONG FvWork(RDCUCL_INST *inst, ULONG *notBefore)
{
    return RdcuMsClass.Work(inst, notBefore);
}

static const RDCUCL_CLASS FvClass = {
    RDCUCL_CONTRACT_VERSION, "uas-units", NULL, 0, NULL, 0,
    FvAttach, FvDetach, FvWork, NULL,
    NULL, NULL, NULL, NULL, NULL
};

/* ------------------------------------------------------------------ */
/* For rdcuasfd.c                                                      */
/* ------------------------------------------------------------------ */

void UasFvBegin(PDRIVER_OBJECT driver, PUNICODE_STRING path)
{
    KeInitializeSpinLock(&FvLock);
    FvList = NULL;
    FvSide = NULL;
    if (!RdcuPlatIsVmm()) {
        return;
    }
    FvSide = RdcuMsIvSide(driver, path != NULL ? (const unsigned short *)path->Buffer : NULL,
                          path != NULL ? (unsigned int)path->Length : 0U);
    /* the side's second phase opens its holding device: called only once
       FvSide is published and the dispatch table stands (record 0034,
       section 2.15; question 1060) */
    if (FvSide != NULL && FvSide->Begin != NULL && FvSide->Begin(driver, path) != 0) {
        FvSide = NULL;
    }
    if (RdcuMsIvIsBootSide(FvSide)) {
        RdcuMsIsEnableAsyncDisk();
    }
    RdcuClUtLog(RDCUCL_UT_INFO, "rdcuasfv: the units on 98 and ME %s\n",
                FvSide != NULL ? "to the I/O Supervisor side" : "named in the log alone");
}

BOOLEAN UasFvRequest(PDEVICE_OBJECT dev, PIRP irp, NTSTATUS *status)
{
    int taken = 0;

    if (FvSide == NULL || FvSide->Request == NULL) {
        return FALSE;
    }
    *status = (NTSTATUS)FvSide->Request(dev, irp, &taken);
    return (BOOLEAN)(taken != 0);
}

void UasFvBind(UAS_FDO *fdo, const RDCUUAS_LUN_INFO *info, ULONG pieceKB)
{
    RDCUCL_HOST *ms = NULL;
    RDCUCL_STATUS s;

    if (FvSide == NULL) {
        return;
    }
    s = RdcuClWhCreate(&FvClass, NULL, &ms);
    if (s != RDCUCL_OK) {
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcuasfv: no host for the units, status %d\n", (int)s);
        return;
    }
    RdcuUasMuInit(&fdo->Mu, ms, FvEnter, FvLeave, fdo, info, &fdo->Xport);
    fdo->Mu.AllocPrefix = RdcuClWhAllocPrefix;
    if (RdcuMsIvIsBootSide(FvSide)) {
        fdo->Xport.Submit = RdcuUasMuSubmit;
        fdo->Xport.IosBridgeHeader = RdcuUasMuBridgeHeader();
        if (fdo->Xport.MaxXfer > RDCUMS_IP_MAX_XFER && pieceKB != 0) {
            fdo->Xport.IosPieceBytes = UasPieceKB(pieceKB) * 1024UL;
            fdo->Mu.IosPieceBytes = fdo->Xport.IosPieceBytes;
        }
    }
    fdo->Xport.Vendor = fdo->Vendor;
    fdo->Xport.Product = fdo->Product;
    FvLink(fdo, ms);
    s = RdcuClWhStart(ms, NULL, NULL, 0);
    if (s != RDCUCL_OK) {
        /* its own unwinding done and its failed Attach's notices given:
           unpublished, then deleted; the engine runs on */
        FvUnlink(fdo);
        RdcuClWhDelete(ms);
        RdcuClUtLog(RDCUCL_UT_ERR, "rdcuasfv: the units not attached, status %d; named in the log\n", (int)s);
        return;
    }
    RdcuClUtLog(RDCUCL_UT_INFO, "rdcuasfv: %lu units given to the I/O Supervisor side\n",
                (unsigned long)fdo->Xport.Units);
}

void UasFvUnbind(UAS_FDO *fdo)
{
    RDCUCL_HOST *ms = fdo->MsHost;

    if (ms == NULL) {
        return;
    }
    RdcuClWhStop(ms);
    FvUnlink(fdo);
    RdcuClWhDelete(ms);
}

BOOLEAN UasFvRelations(UAS_FDO *fdo, PIRP irp)
{
    PDEVICE_RELATIONS old = (PDEVICE_RELATIONS)irp->IoStatus.Information;
    PDEVICE_RELATIONS rel;
    PVOID kids[RDCUUAS_MAX_LUNS];
    ULONG have = (NT_SUCCESS(irp->IoStatus.Status) && old != NULL) ? old->Count : 0;
    ULONG n;
    ULONG i;

    if (FvSide == NULL || FvSide->Children == NULL) {
        return TRUE;
    }
    /* the answer's memory taken before the side is asked, so that a child
       the side marks given is given (rdcumswd.c, WdRelations) */
    rel = (PDEVICE_RELATIONS)ExAllocatePoolWithTag(PagedPool, sizeof(DEVICE_RELATIONS) +
                                                   (have + RDCUUAS_MAX_LUNS) * sizeof(PDEVICE_OBJECT), UAS_FE_TAG);
    if (rel == NULL) {
        return FALSE;
    }
    n = (ULONG)FvSide->Children(fdo, kids, RDCUUAS_MAX_LUNS);
    rel->Count = 0;
    for (i = 0; i < have; i++) {
        rel->Objects[rel->Count++] = old->Objects[i];
    }
    for (i = 0; i < n; i++) {
        rel->Objects[rel->Count++] = (PDEVICE_OBJECT)kids[i];
    }
    if (old != NULL && NT_SUCCESS(irp->IoStatus.Status)) {
        ExFreePool(old);
    }
    irp->IoStatus.Information = (ULONG_PTR)rel;
    irp->IoStatus.Status = STATUS_SUCCESS;
    return TRUE;
}

void UasFvGone(UAS_FDO *fdo)
{
    if (FvSide != NULL && FvSide->Gone != NULL) {
        FvSide->Gone(fdo);
    }
}

BOOLEAN UasFvNative(void)
{
    return (BOOLEAN)RdcuMsIvIsBootSide(FvSide);
}

BOOLEAN UasFvOn(void)
{
    return (BOOLEAN)(FvSide != NULL);
}

#else

/* nothing in an amd64 image; a declaration so that the unit is not empty */
typedef int RDCUAS_FV_NONE;

#endif /* !_WIN64 */
