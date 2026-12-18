/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 *
 * rdcumdwg.c - the MIDI WDM front end's glue (rdcumdwg.h; design record
 * 0020, section 7). A WDM 1.0 file: it imports only what Windows 98 first
 * edition and Second Edition both export, through the WDM host.
 */

#include <wdm.h>
#include "rdcumdwg.h"
#include "rdcuclaw.h"

/* ------------------------------------------------------------------ */
/* The gate                                                           */
/* ------------------------------------------------------------------ */

static BOOLEAN WgEnter(RDCUMD_WG *w)
{
    KIRQL irql;
    BOOLEAN in;

    KeAcquireSpinLock(&w->Lock, &irql);
    in = w->Open;
    if (in) {
        w->Users++;
    }
    KeReleaseSpinLock(&w->Lock, irql);
    return in;
}

static void WgLeave(RDCUMD_WG *w)
{
    KIRQL irql;

    KeAcquireSpinLock(&w->Lock, &irql);
    w->Users--;
    if (!w->Open && w->Users == 0) {
        (void)KeSetEvent(&w->Idle, IO_NO_INCREMENT, FALSE);
    }
    KeReleaseSpinLock(&w->Lock, irql);
}

/* ------------------------------------------------------------------ */
/* Start and stop                                                     */
/* ------------------------------------------------------------------ */

static NTSTATUS WgStatus(RDCUCL_STATUS s)
{
    switch (s) {
    case RDCUCL_OK:
        return STATUS_SUCCESS;
    case RDCUCL_E_NOMEM:
        return STATUS_INSUFFICIENT_RESOURCES;
    case RDCUCL_E_GONE:
        return STATUS_DEVICE_NOT_CONNECTED;
    case RDCUCL_E_PARAM:
    case RDCUCL_E_NOT_SUPPLIED:
        /* no MIDI 1.0 interface the engine takes */
        return STATUS_NO_SUCH_DEVICE;
    default:
        return STATUS_UNSUCCESSFUL;
    }
}

NTSTATUS RdcuMdWgStart(RDCUMD_WG *w, PDEVICE_OBJECT lower,
                       const ULONG *values, BOOLEAN vmm)
{
    RDCUCL_HOST *host = NULL;
    RDCUCL_STATUS s;

    w->Host = NULL;
    w->Inst = NULL;
    w->Info.Outputs = 0;
    w->Info.Inputs = 0;
    w->Info.Names = 0;
    w->Users = 0;
    w->Open = FALSE;
    w->Suspended = FALSE;
    w->Vmm = vmm;
    w->Shared = FALSE;
    KeInitializeSpinLock(&w->Lock);
    KeInitializeEvent(&w->Idle, NotificationEvent, FALSE);
    /* set while no notification can be set: until the gate opens, and
       again once the stop has taken every one away */
    KeInitializeEvent(&w->Unbound, NotificationEvent, TRUE);
    s = RdcuClWhCreate(&RdcuMdClass, values, &host);
    RdcuClStartTrace("host create status", s, 0, 0, 0);
    if (s != RDCUCL_OK) {
        return WgStatus(s);
    }
    s = RdcuClWhStart(host, lower, NULL, RDCUCL_WH_IF_MATCH);
    RdcuClStartTrace("host start status", s, 0, 0, 0);
    if (s != RDCUCL_OK) {
        RdcuClWhDelete(host);
        return WgStatus(s);
    }
    KeClearEvent(&w->Unbound);
    w->Host = host;
    w->Inst = RdcuClWhInst(host);
    RdcuMdGetInfo(w->Inst, &w->Info);
    w->Open = TRUE;
    return STATUS_SUCCESS;
}

void RdcuMdWgStop(RDCUMD_WG *w)
{
    KIRQL irql;
    BOOLEAN wait;
    ULONG i;

#ifdef RDCUMD_START_TRACE
    RdcuClStartTrace("wg stop in", (ULONG)(ULONG_PTR)w, w->Host != NULL, 0, 0);
#endif
    if (w->Host == NULL) {
#ifdef RDCUMD_START_TRACE
        RdcuClStartTrace("wg stop out", (ULONG)(ULONG_PTR)w, 0, 0, 0);
#endif
        return;
    }
    if (w->Vmm && !w->Shared) RdcuClWhUseStallWaits(w->Host);
    KeAcquireSpinLock(&w->Lock, &irql);
    w->Open = FALSE;
    wait = (BOOLEAN)(w->Users != 0);
    if (wait) {
        KeClearEvent(&w->Idle);
    }
    KeReleaseSpinLock(&w->Lock, irql);
    if (wait) {
        RdcuClAwWaitSignal(&w->Idle);
    }
    /* the engine's rule: every notification taken away before Detach */
    for (i = 0; i < w->Info.Outputs; i++) {
        (void)RdcuMdBind(w->Inst, FALSE, i, NULL, NULL);
    }
    for (i = 0; i < w->Info.Inputs; i++) {
        (void)RdcuMdBind(w->Inst, TRUE, i, NULL, NULL);
    }
    (void)KeSetEvent(&w->Unbound, IO_NO_INCREMENT, FALSE);
    if (!w->Shared) {
        RdcuClWhStop(w->Host);
        RdcuClWhDelete(w->Host);
    }
    w->Host = NULL;
    w->Inst = NULL;
#ifdef RDCUMD_START_TRACE
    RdcuClStartTrace("wg stop out", (ULONG)(ULONG_PTR)w, 1, 0, 0);
#endif
}

/* A shared child uses its own gate, and the outer host's executor. */
void RdcuMdWgShare(RDCUMD_WG *w, RDCUCL_HOST *host, RDCUCL_INST *inst)
{
    w->Host = host;
    w->Inst = inst;
    w->Users = 0;
    w->Suspended = FALSE;
    w->Shared = TRUE;
    w->Vmm = FALSE;
    KeInitializeSpinLock(&w->Lock);
    KeInitializeEvent(&w->Idle, NotificationEvent, FALSE);
    KeInitializeEvent(&w->Unbound, NotificationEvent, FALSE);
    RdcuMdGetInfo(inst, &w->Info);
    w->Open = TRUE;
}

/* ------------------------------------------------------------------ */
/* What the start found                                               */
/* ------------------------------------------------------------------ */

ULONG RdcuMdWgFilters(const RDCUMD_WG *w)
{
    return w->Info.Names;
}

BOOLEAN RdcuMdWgHasPort(const RDCUMD_WG *w, BOOLEAN capture, ULONG port)
{
    return (BOOLEAN)(port < (capture ? w->Info.Inputs : w->Info.Outputs) &&
        (!w->Info.Ump || ((capture ? w->Info.InputMask : w->Info.OutputMask) & (1UL << port))));
}

void RdcuMdWgName(RDCUMD_WG *w, ULONG n, unsigned short name[32])
{
    name[0] = 0;
    if (!WgEnter(w)) {
        return;
    }
    if (!RdcuMdGetName(w->Inst, n, name)) {
        name[0] = 0;
    }
    name[31] = 0;
    WgLeave(w);
}

/* ------------------------------------------------------------------ */
/* Streams                                                            */
/* ------------------------------------------------------------------ */

NTSTATUS RdcuMdWgBind(RDCUMD_WG *w, BOOLEAN capture, ULONG port,
                      RDCUMD_NOTIFY notify, PVOID context)
{
    RDCUCL_STATUS s;

    if (!RdcuMdWgHasPort(w, capture, port)) {
        return STATUS_INVALID_PARAMETER;
    }
    if (!WgEnter(w)) {
        if (notify != NULL) {
            return STATUS_DEVICE_NOT_READY;
        }
        /* the stop takes it away: returns once it has, as a taking away
           on an open gate returns once none of it runs */
        RdcuClAwWaitSignal(&w->Unbound);
        return STATUS_SUCCESS;
    }
    s = RdcuMdBind(w->Inst, capture, port, notify, context);
    WgLeave(w);
    return s == RDCUCL_OK ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
}

/* RdcuMdSetState's arguments and answer, for the executor. */
typedef struct WgState {
    RDCUCL_INST    *Midi;
    BOOLEAN         Capture;
    ULONG           Port;
    ULONG           State;
    RDCUCL_STATUS   Result;
} WG_STATE;

/* On the executor, between two work entries (rdcumden.h: "not beside
   another work entry of the instance"). */
static void WgSetState(RDCUCL_INST *inst, PVOID context)
{
    WG_STATE *a = (WG_STATE *)context;
    (void)inst;
    a->Result = RdcuMdSetState(a->Midi, a->Capture, a->Port, a->State);
}

NTSTATUS RdcuMdWgState(RDCUMD_WG *w, BOOLEAN capture, ULONG port, ULONG ks)
{
    WG_STATE a;
    RDCUCL_STATUS s;

    if (!RdcuMdWgHasPort(w, capture, port) || ks > RDCUMD_WG_KS_RUN) {
        return STATUS_INVALID_PARAMETER;
    }
    a.Capture = capture;
    a.Port = port;
    a.State = ks == RDCUMD_WG_KS_RUN ? RDCUMD_RUN : ks == RDCUMD_WG_KS_STOP ? RDCUMD_STOP : RDCUMD_PAUSE;
    a.Result = RDCUCL_E_CANCELLED;
    if (!WgEnter(w)) {
        return ks == RDCUMD_WG_KS_RUN ? STATUS_DEVICE_NOT_READY : STATUS_SUCCESS;
    }
    /* A shared gate can close before the outer host stops. The child
       instance itself lives until that host detaches. */
    a.Midi = w->Inst;
    s = RdcuClWhCall(w->Host, WgSetState, &a);
    if (s == RDCUCL_E_BUSY && ks != RDCUMD_WG_KS_RUN) {
        s = RdcuClWhPost(w->Host, WgSetState, &a, sizeof(a));
        if (s == RDCUCL_E_NOMEM) {
            (void)RdcuClLogLine("rdcumdwg: no memory to post stream state");
        }
    } else if (s == RDCUCL_OK) {
        s = a.Result;
    }
    WgLeave(w);
    if (s == RDCUCL_E_BUSY) {
        return STATUS_DEVICE_BUSY;
    }
    if (s == RDCUCL_OK) {
        return STATUS_SUCCESS;
    }
    if (s == RDCUCL_E_NOMEM) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    /* the device has left, or the host has begun to detach it */
    if (s == RDCUCL_E_GONE || s == RDCUCL_E_CANCELLED) {
        return ks == RDCUMD_WG_KS_RUN ? STATUS_DEVICE_NOT_READY : STATUS_SUCCESS;
    }
    return STATUS_INVALID_PARAMETER;
}

NTSTATUS RdcuMdWgWrite(RDCUMD_WG *w, ULONG port, const UCHAR *bytes,
                       ULONG size, ULONG *used)
{
    RDCUCL_STATUS s;

    *used = 0;
    if (!RdcuMdWgHasPort(w, FALSE, port)) {
        return STATUS_INVALID_PARAMETER;
    }
    if (!WgEnter(w)) {
        /* gone: the bytes dropped, so that a client can drain and close */
        *used = size;
        return STATUS_SUCCESS;
    }
    s = RdcuMdWrite(w->Inst, port, bytes, size, used);
    WgLeave(w);
    if (s == RDCUCL_E_GONE) {
        *used = size;
        return STATUS_SUCCESS;
    }
    return s == RDCUCL_OK ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
}

NTSTATUS RdcuMdWgRead(RDCUMD_WG *w, ULONG port, UCHAR *bytes, ULONG size,
                      ULONG *used)
{
    RDCUCL_STATUS s;

    *used = 0;
    if (!RdcuMdWgHasPort(w, TRUE, port)) {
        return STATUS_INVALID_PARAMETER;
    }
    if (!WgEnter(w)) {
        return STATUS_SUCCESS;
    }
    s = RdcuMdRead(w->Inst, port, bytes, size, used);
    WgLeave(w);
    return s == RDCUCL_OK ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
}

void RdcuMdWgPower(RDCUMD_WG *w, BOOLEAN on)
{
    KIRQL irql;
    BOOLEAN suspended;
    RDCUCL_STATUS s;

    if (!WgEnter(w)) {
        return;
    }
    KeAcquireSpinLock(&w->Lock, &irql);
    suspended = w->Suspended;
    KeReleaseSpinLock(&w->Lock, irql);
    if (on == suspended) {
        s = on ? RdcuClWhResume(w->Host, RDCUCL_RESUME_SAME) :
            RdcuClWhSuspend(w->Host, NULL);
        if (s == RDCUCL_E_BUSY) {
            s = on ? RdcuClWhPostResume(w->Host, RDCUCL_RESUME_SAME) :
                RdcuClWhPostSuspend(w->Host);
            if (s == RDCUCL_E_NOMEM) {
                (void)RdcuClLogLine("rdcumdwg: no memory to post power change");
            }
        } else if (on) {
            /* A synchronous Resume answer clears the power mark. */
            s = RDCUCL_OK;
        }
        if (s == RDCUCL_OK) {
            KeAcquireSpinLock(&w->Lock, &irql);
            w->Suspended = (BOOLEAN)!on;
            KeReleaseSpinLock(&w->Lock, irql);
        }
    }
    WgLeave(w);
}
