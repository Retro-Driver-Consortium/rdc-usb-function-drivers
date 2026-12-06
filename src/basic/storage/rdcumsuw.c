/*
 * rdcumsuw.c - the UAS engine under the storage front end (record 0057,
 * sections 2 to 4). Two hosts: the engine completes commands while the
 * unit core waits on its own executor. The front end publishes the unit
 * host before Attach and keeps it until the engine has stopped.
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include <wdm.h>
#include "rdcumswd.h"
#include "rdcumsuw.h"

#if defined(RDCUMS_WD_UAS)
#include "rdcuasbw.h"

RDCUCL_INST *RdcuMsUwEnter(PVOID Context)
{
    RDCUMS_UW *u = (RDCUMS_UW *)Context;
    RDCUCL_INST *inst;
    KIRQL irql;

    KeAcquireSpinLock(&u->Lock, &irql);
    inst = u->Inst;
    if (inst != NULL) {
        u->Users++;
    }
    KeReleaseSpinLock(&u->Lock, irql);
    return inst;
}

void RdcuMsUwLeave(PVOID Context)
{
    RDCUMS_UW *u = (RDCUMS_UW *)Context;
    KIRQL irql;

    KeAcquireSpinLock(&u->Lock, &irql);
    u->Users--;
    if (u->Users == 0 && u->Inst == NULL) {
        (void)KeSetEvent(&u->NoUsers, IO_NO_INCREMENT, FALSE);
    }
    KeReleaseSpinLock(&u->Lock, irql);
}

RDCUCL_STATUS RdcuMsUwStart(RDCUMS_UW *u, PDEVICE_OBJECT lower, PDEVICE_OBJECT pdo,
                            const ULONG *values)
{
    UAS_WDM_POLICY policy;
    RDCUCL_STATUS s;

    KeInitializeSpinLock(&u->Lock);
    KeInitializeEvent(&u->NoUsers, NotificationEvent, FALSE);
    u->Inst = NULL;
    u->Users = 0;
    u->EngHost = NULL;
    s = RdcuClWhCreate(&RdcuUasClass, values, &u->EngHost);
    if (s != RDCUCL_OK) {
        return s;
    }
    policy.Lower = lower;
    policy.Pdo = pdo;
    policy.Mapper = FALSE;
    policy.MaxRequestKB = 0;
    policy.MaxPieceKB = 0;
    policy.Telemetry = NULL;
    s = RdcuClWhStartSized(u->EngHost, lower, NULL, RDCUCL_WH_IF_MATCH, UasWdmPolicy, &policy);
    if (s != RDCUCL_OK) {
        RdcuMsUwDelete(u);
        return s;
    }
    u->Inst = RdcuClWhInst(u->EngHost);
    return RDCUCL_OK;
}

void RdcuMsUwUnits(RDCUMS_UW *u, RDCUCL_HOST *host)
{
    RDCUUAS_LUN_INFO info;
    RDCUCL_DEV_INFO devInfo;

    RdcuUasLunInfo(u->Inst, &info);
    RdcuUasMuInit(&u->Mu, host, RdcuMsUwEnter, RdcuMsUwLeave, u, &info, &u->Xport);
    if (RdcuClDevInfo(RdcuClWhDev(u->EngHost), &devInfo) == RDCUCL_OK) {
        u->Xport.Vendor = (USHORT)(devInfo.Device[8] | ((USHORT)devInfo.Device[9] << 8));
        u->Xport.Product = (USHORT)(devInfo.Device[10] | ((USHORT)devInfo.Device[11] << 8));
    }
}

void RdcuMsUwClose(RDCUMS_UW *u)
{
    KIRQL irql;

    KeAcquireSpinLock(&u->Lock, &irql);
    u->Inst = NULL;
    KeReleaseSpinLock(&u->Lock, irql);
}

void RdcuMsUwStop(RDCUMS_UW *u)
{
    BOOLEAN wait;
    KIRQL irql;

    KeAcquireSpinLock(&u->Lock, &irql);
    u->Inst = NULL;
    wait = (BOOLEAN)(u->Users != 0);
    KeReleaseSpinLock(&u->Lock, irql);
    if (wait) {
        (void)KeWaitForSingleObject(&u->NoUsers, Executive, KernelMode, FALSE, NULL);
    }
    RdcuClWhStop(u->EngHost);
}

void RdcuMsUwDelete(RDCUMS_UW *u)
{
    RdcuClWhDelete(u->EngHost);
    u->EngHost = NULL;
}

static RDCUCL_STATUS UwAttach(RDCUCL_HOST *host, RDCUCL_DEV *dev, ULONG ifn, RDCUCL_INST **inst)
{
    RDCUMS_XPORT *xport = RdcuMsWdTransport(host);

    (void)dev;
    (void)ifn;
    if (xport == NULL) {
        *inst = NULL;
        return RDCUCL_E_PARAM;
    }
    return RdcuMsAttachOver(host, xport, inst);
}

static void UwDetach(RDCUCL_INST *inst)
{
    RdcuMsClass.Detach(inst);
}

static ULONG UwWork(RDCUCL_INST *inst, ULONG *notBefore)
{
    return RdcuMsClass.Work(inst, notBefore);
}

const RDCUCL_CLASS RdcuMsUwClass = {
    RDCUCL_CONTRACT_VERSION, "uas-units", NULL, 0, NULL, 0,
    UwAttach, UwDetach, UwWork, NULL,
    NULL, NULL, NULL, NULL, NULL
};
#endif
