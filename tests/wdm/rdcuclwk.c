/*
 * rdcuclwk.c - the link check of the URB adapter's kernel part and the WDM
 * host (design record 0031, section 12; question 617): a WDM driver image
 * that holds rdcuclaw.c, rdcuclwh.c and rdcuclau.c and refers to every
 * operation of the lower edge and every service, so that the link keeps
 * each with what it imports and scripts\check-imports.ps1 holds the image
 * to the Windows 98 first edition and Second Edition lists. Built by
 * scripts\build-urbad.ps1; never packaged, never loaded: its DriverEntry
 * fails.
 *
 * A stand-in class table (Attach answering RDCUCL_E_NOT_SUPPLIED) gives the
 * host's entries to the link.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <wdm.h>
#include "rdcuclwh.h"
#include "rdcuplat.h"

static RDCUCL_STATUS WkAttach(RDCUCL_HOST *host, RDCUCL_DEV *dev, ULONG n, RDCUCL_INST **inst)
{
    (void)host;
    (void)dev;
    (void)n;
    *inst = NULL;
    return RDCUCL_E_NOT_SUPPLIED;
}

static void WkDetach(RDCUCL_INST *inst)
{
    (void)inst;
}

static ULONG WkWork(RDCUCL_INST *inst, ULONG *not_before)
{
    (void)inst;
    (void)not_before;
    return RDCUCL_WORK_IDLE;
}

static const RDCUCL_CLASS WkClass = {
    RDCUCL_CONTRACT_VERSION, "rdcuclwk", NULL, 0, NULL, 0,
    WkAttach, WkDetach, WkWork, NULL, NULL, NULL, NULL, NULL, NULL
};

/* Every operation and service by its address, so that none is left out
   of the image. */
typedef struct WkRefs {
    ULONG (*Version)(void);
    RDCUCL_STATUS (*DevInfo)(RDCUCL_DEV *, RDCUCL_DEV_INFO *);
    RDCUCL_STATUS (*DevControl)(RDCUCL_DEV *, const UCHAR *, PVOID, ULONG, ULONG, ULONG *);
    RDCUCL_STATUS (*IfSelect)(RDCUCL_DEV *, ULONG, ULONG);
    RDCUCL_STATUS (*PipeOpen)(RDCUCL_DEV *, const UCHAR *, const RDCUCL_PIPE_CAPS *, RDCUCL_PIPE **);
    RDCUCL_STATUS (*PipeClose)(RDCUCL_PIPE *);
    RDCUCL_STATUS (*XferSubmit)(RDCUCL_XFER *);
    void (*XferCancel)(RDCUCL_XFER *);
    RDCUCL_STATUS (*PipeCancel)(RDCUCL_PIPE *);
    RDCUCL_STATUS (*PipeReset)(RDCUCL_PIPE *);
    RDCUCL_STATUS (*DevReset)(RDCUCL_DEV *, ULONG);
    RDCUCL_STATUS (*DevQuery)(RDCUCL_DEV *, ULONG, ULONG *);
    RDCUCL_STATUS (*StreamsQuery)(RDCUCL_PIPE *const *, ULONG, ULONG *, ULONG *);
    RDCUCL_STATUS (*StreamsOpen)(RDCUCL_PIPE *const *, ULONG, ULONG, ULONG, RDCUCL_STREAMS *);
    RDCUCL_STATUS (*StreamsClose)(RDCUCL_PIPE *const *, ULONG);
    PVOID (*MemAlloc)(ULONG);
    void (*MemFree)(PVOID);
    PVOID (*DmaAlloc)(RDCUCL_HOST *, ULONG, ULONG, ULONG *);
    void (*DmaFree)(RDCUCL_HOST *, PVOID, ULONG);
    RDCUCL_TOKEN (*Lock)(RDCUCL_HOST *);
    void (*Unlock)(RDCUCL_HOST *, RDCUCL_TOKEN);
    ULONG (*ClockMs)(void);
    void (*Stall)(ULONG);
    ULONG (*Sleep)(RDCUCL_HOST *, ULONG);
    void (*EventInit)(RDCUCL_HOST *, RDCUCL_EVENT *, ULONG);
    void (*EventSet)(RDCUCL_HOST *, RDCUCL_EVENT *);
    void (*EventReset)(RDCUCL_HOST *, RDCUCL_EVENT *);
    ULONG (*EventWait)(RDCUCL_HOST *, RDCUCL_EVENT *, ULONG);
    void (*WakeWork)(RDCUCL_HOST *);
    void (*TimerAt)(RDCUCL_HOST *, ULONG);
    RDCUCL_STATUS (*ConfigGet)(RDCUCL_HOST *, ULONG, ULONG *);
    BOOLEAN (*LogLine)(const char *);
    RDCUCL_STATUS (*Create)(const RDCUCL_CLASS *, const ULONG *, RDCUCL_HOST **);
    RDCUCL_STATUS (*Start)(RDCUCL_HOST *, struct _DEVICE_OBJECT *, const ULONG *, ULONG);
    void (*Stop)(RDCUCL_HOST *);
    void (*Delete)(RDCUCL_HOST *);
    RDCUCL_INST *(*Inst)(const RDCUCL_HOST *);
    RDCUCL_DEV *(*Dev)(const RDCUCL_HOST *);
    void (*Image)(struct _DRIVER_OBJECT *);
    const RDCUCL_CLASS *Class;
} WK_REFS;

static const WK_REFS WkRefs = {
    RdcuClVersion, RdcuClDevInfo, RdcuClDevControl, RdcuClIfSelect, RdcuClPipeOpen,
    RdcuClPipeClose, RdcuClXferSubmit, RdcuClXferCancel, RdcuClPipeCancel, RdcuClPipeReset,
    RdcuClDevReset, RdcuClDevQuery, RdcuClStreamsQuery, RdcuClStreamsOpen, RdcuClStreamsClose,
    RdcuClMemAlloc, RdcuClMemFree, RdcuClDmaAlloc, RdcuClDmaFree, RdcuClLock, RdcuClUnlock,
    RdcuClClockMs, RdcuClStall, RdcuClSleep, RdcuClEventInit, RdcuClEventSet, RdcuClEventReset,
    RdcuClEventWait, RdcuClWakeWork, RdcuClTimerAt, RdcuClConfigGet, RdcuClLogLine,
    RdcuClWhCreate, RdcuClWhStart, RdcuClWhStop, RdcuClWhDelete, RdcuClWhInst, RdcuClWhDev,
    RdcuClAwImage, &WkClass
};

/* Never loaded: an image for the link and the import check alone. */
NTSTATUS DriverEntry(PDRIVER_OBJECT driver, PUNICODE_STRING path)
{
    /* read through a volatile pointer, so that no compiler drops the table */
    const WK_REFS *volatile refs = &WkRefs;

    (void)driver;
    RdcuPlatInit(path ? (const unsigned short *)path->Buffer : NULL,
                 path ? (unsigned int)path->Length : 0);
    return refs->Class != NULL ? STATUS_NOT_SUPPORTED : STATUS_UNSUCCESSFUL;
}
