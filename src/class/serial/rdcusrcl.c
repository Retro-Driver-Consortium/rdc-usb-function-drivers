/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * rdcusrcl.c - the serial core's class table and its entries (rdcuclen.h;
 * design record 0013, sections 4, 10 and 16): a CDC-ACM function or a bridge
 * found in the interfaces the host gave, its ports made and driven.
 *
 * Structured after usb-wdm-free's src/serial/usbcom usbcom.c (commit 8f8ad83),
 * UcLookupQuirks, UcConfigure and UcFdoStart, as
 * scripts/arrival-serial/serial-engine-map.json places them.
 *
 * Copyright (C) 2026 Yeo Kheng Meng
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include "rdcusrpt.h"

/* CDC ACM device exceptions from the cdc-acm device id table. */
static const struct { AC_U16 Vid, Pid; ULONG Quirks; } g_Quirks[] = {
    { 0x0870, 0x0001, AC_Q_NO_UNION_NORMAL },
    { 0x0ACE, 0x1611, AC_Q_SINGLE_RX_URB },
    { 0x16D8, 0x6512, AC_Q_CLEAR_HALT },
    { 0x22B8, 0x7000, AC_Q_NO_CAP_LINE },
    { 0x04E2, 0x1410, AC_Q_IGNORE_DEVICE },
    { 0x04E2, 0x1412, AC_Q_IGNORE_DEVICE },
    { 0x04E2, 0x1414, AC_Q_IGNORE_DEVICE },
    { 0, 0, 0 }
};

static const RDCUCL_SETTING g_Settings[] = {
    { "RdcUsbSerialMinPort", 3, 1, 255 },           /* the front end's */
    { "RdcUsbSerialRxTransfers", 8, 1, UC_IN_MAX },
    { "RdcUsbSerialRxSize", 4096, 64, 16384 }
};
#define UC_SET_TRANSFERS    1
#define UC_SET_SIZE         2

/* CDC-ACM by class; a bridge's rows are its module's (rdcusrmd.h), which the
   host matches by the ids it installs. */
static const RDCUCL_MATCH g_Match[] = {
    { RDCUCL_MATCH_CLASS | RDCUCL_MATCH_SUBCLASS, 0x02, 0x02, 0, 0, 0, 0 }
};

static ULONG UcLookupQuirks(AC_U16 vid, AC_U16 pid)
{
    ULONG i;
    for (i = 0; g_Quirks[i].Vid; i++)
        if (g_Quirks[i].Vid == vid && g_Quirks[i].Pid == pid)
            return g_Quirks[i].Quirks;
    return 0;
}

static BOOLEAN UcMember(const RDCUCL_DEV_INFO *info, ULONG ifn)
{
    return (BOOLEAN)((info->InterfaceMask[ifn / 32] >> (ifn % 32)) & 1UL);
}

/* Every port let go: the pipes closed, the blocks freed or left to a session
   still open. Work; lock not held. */
static void UcStopPorts(RDCUCL_INST *inst)
{
    ULONG i;
    UcSharedDrain(inst, TRUE);
    for (i = 0; i < inst->NumPorts; i++)
        UcPortStop(inst->Ports[i]);
    for (i = 0; i < inst->NumPorts; i++)
        while (!UcPortRelease(inst->Ports[i]))
            RdcuClStall(50);
    inst->NumPorts = 0;
}

/* Work, after the ports are released. The host lock hands off the
   last reference to whichever of teardown and handback finishes second. */
static void UcReleaseInst(RDCUCL_INST *inst)
{
    RDCUCL_TOKEN t = RdcuClLock(inst->Host);
    BOOLEAN kept = inst->SharedKept;

    inst->SharedDetached = TRUE;
    RdcuClUnlock(inst->Host, t);
    if (!kept)
        RdcuClMemFree(inst);
}

static RDCUCL_STATUS SrAttach(RDCUCL_HOST *host, RDCUCL_DEV *dev, ULONG interface_number,
                              RDCUCL_INST **out)
{
    RDCUCL_INST *inst;
    AC_FUNC funcs[AC_MAX_FUNCS];
    ULONG transfers = 8, size = 4096;
    RDCUCL_STATUS st;
    int nf, k;
    AC_U16 pid;

    (void)interface_number;             /* the set is RDCUCL_DEV_INFO's */
    *out = NULL;
    if ((RdcuClVersion() >> 16) != RDCUCL_CONTRACT_MAJOR)
        return RDCUCL_E_NOT_SUPPLIED;
    inst = (RDCUCL_INST *)RdcuClMemAlloc(sizeof(RDCUCL_INST));
    if (inst == NULL)
        return RDCUCL_E_NOMEM;
    inst->Host = host;
    inst->Dev = dev;
    st = RdcuClDevInfo(dev, &inst->Info);
    if (st != RDCUCL_OK)
        goto fail;
    {
        const UCHAR *d = inst->Info.Device;
        AC_U16 vid = (AC_U16)(d[8] | (d[9] << 8));
        pid = (AC_U16)(d[10] | (d[11] << 8));
        inst->Quirks = UcLookupQuirks(vid, pid);
        inst->Family = AcChipFamily(vid, pid);
    }
    if (inst->Family == AC_FAM_CDC)
        nf = AcFindFunctions(inst->Info.Config, inst->Info.ConfigLength, inst->Quirks, funcs, AC_MAX_FUNCS);
    else
        nf = AcChipFindPorts(inst->Family, pid, inst->Info.Config, inst->Info.ConfigLength, funcs, AC_MAX_FUNCS);
    if (nf < 0 && (inst->Family == AC_FAM_MCS78 || inst->Family == AC_FAM_MCS77 ||
                   inst->Family == AC_FAM_MCS7715)) {
        (void)RdcuClLogLine("rdcusr: unsupported MosChip endpoint layout");
        st = RDCUCL_E_NOT_SUPPLIED;
        goto fail;
    }
    (void)RdcuClConfigGet(host, UC_SET_TRANSFERS, &transfers);
    (void)RdcuClConfigGet(host, UC_SET_SIZE, &size);
    if (transfers < 1 || transfers > UC_IN_MAX)
        transfers = 8;
    for (k = 0; k < nf && st == RDCUCL_OK; k++) {
        RDCUSR_PORT *p;
        /* Another core's, or another instance's, of a device shared out. */
        if (!UcMember(&inst->Info, funcs[k].CommIf) || !UcMember(&inst->Info, funcs[k].DataIf))
            continue;
        st = UcPortCreate(inst, inst->NumPorts, &funcs[k], transfers, size, &p);
        if (st != RDCUCL_OK)
            break;
        /* The full configuration also counts interfaces assigned to other cores. */
        if (inst->Info.ConfigLength >= 9)
            p->Chip.InterfaceCount = inst->Info.Config[4];
        inst->Ports[inst->NumPorts++] = p;
        st = UcPortOpenPipes(p);
        if (st == RDCUCL_OK && (funcs[k].Flags & AC_F_SHARED_NOTIFY) && k == 0)
            st = UcSharedOpen(inst);
        if (st == RDCUCL_OK && (funcs[k].Flags & AC_F_SHARED_NOTIFY) && k == 0)
            st = UcPortInit(p, AC_OP_INIT_SHARED);
        if (st == RDCUCL_OK)
            st = UcPortInit(p, AC_OP_INIT);
    }
    if (st == RDCUCL_OK && inst->NumPorts == 0)
        st = RDCUCL_E_NOT_SUPPLIED;     /* no CDC-ACM function or port here */
    if (st != RDCUCL_OK) {
        UcStopPorts(inst);
        goto fail;
    }
    *out = inst;
    return RDCUCL_OK;

fail:
    UcReleaseInst(inst);
    return st;
}

/* No Deferred is entered from the moment the detach began (rdcuclen.h): the
   poll that was armed and the callbacks a kick asked for are let go, and the
   one callback still owed, Gone, is UcPortStop's to make. */
static void SrDetach(RDCUCL_INST *inst)
{
    UcStopPorts(inst);
    UcReleaseInst(inst);
}

static ULONG SrWork(RDCUCL_INST *inst, ULONG *not_before)
{
    ULONG i;
    (void)not_before;
    UcSharedWork(inst);
    for (i = 0; i < inst->NumPorts; i++)
        UcPortWork(inst->Ports[i]);
    UcSharedWork(inst);
    return RDCUCL_WORK_IDLE;
}

static void SrDeferred(RDCUCL_INST *inst)
{
    ULONG i;
    for (i = 0; i < inst->NumPorts; i++)
        UcPortTick(inst->Ports[i]);
}

/* Suspend every port before waiting for calls with a pipe handle so
   that none can still name a pipe when the device reset closes it. */
static void SrResetBegin(RDCUCL_INST *inst)
{
    ULONG i;
    for (i = 0; i < inst->NumPorts; i++)
        UcPortSuspend(inst->Ports[i]);
    for (i = 0; i < inst->NumPorts; i++)
        UcPortSettle(inst->Ports[i]);
    UcSharedDrain(inst, FALSE);
}

static RDCUCL_STATUS SrResetRestore(RDCUCL_INST *inst)
{
    ULONG i;
    RDCUCL_STATUS st = RDCUCL_OK;

    for (i = 0; i < inst->NumPorts; i++) {
        RDCUSR_PORT *p = inst->Ports[i];
        p->InPipe = p->OutPipe = p->NotifyPipe = NULL;      /* the reset closed them */
    }
    for (i = 0; i < inst->NumPorts && st == RDCUCL_OK; i++)
        st = UcPortOpenPipes(inst->Ports[i]);
    inst->SharedPipe = NULL;            /* the reset closed it */
    if (st == RDCUCL_OK && inst->NumPorts != 0)
        st = UcSharedOpen(inst);
    if (st == RDCUCL_OK && inst->SharedPipe != NULL)
        st = UcPortInit(inst->Ports[0], AC_OP_INIT_SHARED);
    for (i = 0; i < inst->NumPorts && st == RDCUCL_OK; i++)
        st = UcPortInit(inst->Ports[i], AC_OP_INIT);
    return st;
}

static void SrResetEnd(RDCUCL_INST *inst, RDCUCL_STATUS result)
{
    ULONG i;
    if (result != RDCUCL_OK)
        UcSharedDrain(inst, TRUE);
    for (i = 0; i < inst->NumPorts; i++) {
        RDCUSR_PORT *p = inst->Ports[i];
        if (result != RDCUCL_OK) {
            RDCUCL_TOKEN t = RdcuClLock(inst->Host);
            p->Gone = TRUE;             /* the host's Detach follows */
            RdcuClUnlock(inst->Host, t);
            (void)UcPortClosePipes(p);
        } else {
            UcPortResume(p);
        }
    }
}

/* Every port quiet when it returns: RDCUCL_SUSPEND_QUIET, never KEEP, since
   nothing here checks that a device kept across a re-initialization is the
   one it had (record 0033, question 649); 0 while a port has a transfer
   kept (KeepMem), by this cancel or before, since the layer below may still
   reach it. */
static ULONG SrSuspend(RDCUCL_INST *inst)
{
    RDCUCL_TOKEN tok;
    BOOLEAN kept = FALSE;
    ULONG i;
    for (i = 0; i < inst->NumPorts; i++)
        UcPortSuspend(inst->Ports[i]);
    for (i = 0; i < inst->NumPorts; i++)
        UcPortSettle(inst->Ports[i]);
    UcSharedDrain(inst, FALSE);
    for (i = 0; i < inst->NumPorts; i++)
        UcPortQuiet(inst->Ports[i]);
    tok = RdcuClLock(inst->Host);
    for (i = 0; i < inst->NumPorts; i++)
        if (inst->Ports[i]->KeepMem)
            kept = TRUE;
    kept = (BOOLEAN)(kept || inst->SharedKept);
    RdcuClUnlock(inst->Host, tok);
    return kept ? 0UL : RDCUCL_SUSPEND_QUIET;
}

/* Work. Restore the shared registers before admitting MosChip UART
   replay after a loss of device state. Other bridges keep their existing
   resume behavior (record 0033, question 649). */
static RDCUCL_STATUS SrResume(RDCUCL_INST *inst, ULONG hint)
{
    ULONG i;
    RDCUCL_STATUS st;
    if (hint == RDCUCL_RESUME_LOST && inst->SharedPipe != NULL) {
        st = UcPortInit(inst->Ports[0], AC_OP_INIT_SHARED);
        for (i = 0; st == RDCUCL_OK && i < inst->NumPorts; i++)
            st = UcPortInit(inst->Ports[i], AC_OP_INIT);
        if (st != RDCUCL_OK)
            return st;
    }
    for (i = 0; i < inst->NumPorts; i++)
        UcPortResume(inst->Ports[i]);
    return RDCUCL_OK;
}

const RDCUCL_CLASS RdcuSrClass = {
    RDCUCL_CONTRACT_VERSION, "serial", g_Match, sizeof(g_Match) / sizeof(g_Match[0]),
    g_Settings, sizeof(g_Settings) / sizeof(g_Settings[0]),
    SrAttach, SrDetach, SrWork, SrDeferred, SrResetBegin, SrResetRestore, SrResetEnd, SrSuspend, SrResume
};

/* ---- the upper edge's questions ------------------------------------------------ */

unsigned long RdcuSrPortCount(struct RdcuClInst *inst)
{
    return inst->NumPorts;
}

long RdcuSrPortInfo(struct RdcuClInst *inst, unsigned long n, RDCUSR_PORT_INFO *info)
{
    RDCUSR_PORT *p;
    const UCHAR *d;

    if (info == NULL || n >= inst->NumPorts)
        return RDCUCL_E_PARAM;
    p = inst->Ports[n];
    d = inst->Info.Device;
    info->Port = p;
    info->Caps = p->Caps;
    info->Limits = p->Limits;
    info->Interface = p->Func.CommIf;
    info->PortIndex = (p->Func.Flags & AC_F_SHARED_NOTIFY) ? p->Func.PortIndex : n;
    info->Family = (unsigned long)inst->Family;
    info->Vendor = (unsigned long)(d[8] | (d[9] << 8));
    info->Product = (unsigned long)(d[10] | (d[11] << 8));
    info->SerialIndex = d[16];
    return RDCUCL_OK;
}
