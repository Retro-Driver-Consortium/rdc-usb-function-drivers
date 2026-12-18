/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 *
 * rdcumdwg.h - the MIDI WDM front end's glue (design record 0020, section
 * 7; roadmap task 7.9; question 778): every call of the front end into the
 * MIDI engine (rdcumden.h) and the WDM host (src/adapt/rdcuclwh.h), behind
 * one gate, so that the PortCls file (rdcumdwd.cpp) holds no call of its
 * own into either and the glue is read by a host test. It knows the KS
 * states by number and no other PortCls or KS name.
 *
 * Include wdm.h first. C; included by the C++ file inside extern "C".
 *
 * The gate: a call that reaches the engine enters it, and RdcuMdWgStop
 * closes it and waits for every call inside to leave before it takes the
 * notifications away and stops the host, so that no call reaches an
 * instance once its Detach has begun. A call refused at a closed gate
 * answers as usbmidi's transport answered once stopped: a write takes
 * every byte and drops it, a read gives none, leaving RUN is taken and
 * RUN refused (question 779).
 */

#ifndef RDCUMDWG_H
#define RDCUMDWG_H

#include "rdcuclwh.h"
#include "rdcumden.h"

/* The KS states as ks.h numbers them (KSSTATE_STOP to KSSTATE_RUN);
   rdcumdwd.cpp checks them against the kit's ks.h at its compile. */
#define RDCUMD_WG_KS_STOP       0UL
#define RDCUMD_WG_KS_ACQUIRE    1UL
#define RDCUMD_WG_KS_PAUSE      2UL
#define RDCUMD_WG_KS_RUN        3UL

typedef struct RdcuMdWg {
    RDCUCL_HOST    *Host;           /* NULL: not started, or stopped */
    RDCUCL_INST    *Inst;
    RDCUMD_INFO     Info;           /* as Attach found it; zero when not started */
    KSPIN_LOCK      Lock;           /* the gate and power state */
    KEVENT          Idle;           /* notification: the last call left a closed gate */
    KEVENT          Unbound;        /* notification: no notification is set and none runs (not started, or stopped) */
    ULONG           Users;          /* calls inside the gate */
    BOOLEAN         Open;           /* calls may enter */
    BOOLEAN         Suspended;      /* the engine's Suspend run and no Resume since */
    BOOLEAN         Vmm;
    BOOLEAN         Shared;         /* borrowed host and child: stop only unbinds */
} RDCUMD_WG;

/* Starts the engine on the function below lower: the WDM host made and
   started with the engine's class table, its Attach on the first
   interface of the function that the table matches (RDCUCL_WH_IF_MATCH),
   the gate opened. Values holds the class table's settings, or NULL for
   defaults; the host copies it before returning. STATUS_SUCCESS, or a
   failure with nothing left. On VMM, use waits that can run with no timer.
   Context: PASSIVE_LEVEL in the system process, the front end's start
   path (rdcuclwh.h, RdcuClWhStart). */
NTSTATUS RdcuMdWgStart(RDCUMD_WG *w, PDEVICE_OBJECT lower,
                       const ULONG *values, BOOLEAN vmm);

/* Closes the gate, waits for every call inside it to leave, takes every
   port's notification away, stops and frees the host. Nothing for a glue
   not started or already stopped. Context: as RdcuMdWgStart (the front
   end's stop, removal or final release); not inside a notification. */
void RdcuMdWgStop(RDCUMD_WG *w);

/* Borrow a child of the audio function. Context: PASSIVE_LEVEL; called
   before filters are registered. Stop never stops or deletes this host. */
void RdcuMdWgShare(RDCUMD_WG *w, RDCUCL_HOST *host, RDCUCL_INST *inst);

/* What the start found: the filters (one for each port number, the
   larger of the outputs and the inputs), and whether a port is there.
   Context: any. */
ULONG RdcuMdWgFilters(const RDCUMD_WG *w);
BOOLEAN RdcuMdWgHasPort(const RDCUMD_WG *w, BOOLEAN capture, ULONG port);

/* Filter n's name, NUL-terminated, at most 31 units; empty at a closed
   gate. Context: PASSIVE_LEVEL or DISPATCH_LEVEL. */
void RdcuMdWgName(RDCUMD_WG *w, ULONG n, unsigned short name[32]);

/* A port's notification set, or with notify NULL taken away (returns once
   none of it runs). STATUS_INVALID_PARAMETER: no such port. At a closed
   gate taking one away returns once the stop has taken every one away
   and none runs, and setting one answers STATUS_DEVICE_NOT_READY. Context: PASSIVE_LEVEL, not inside a
   notification. */
NTSTATUS RdcuMdWgBind(RDCUMD_WG *w, BOOLEAN capture, ULONG port,
                      RDCUMD_NOTIFY notify, PVOID context);

/* A stream's KS state, on the executor (RdcuClWhCall, question 775):
   STOP to RDCUMD_STOP, ACQUIRE and PAUSE to RDCUMD_PAUSE, RUN to
   RDCUMD_RUN. STATUS_INVALID_PARAMETER: no such port or state.
   STATUS_DEVICE_NOT_READY: RUN of a port whose device has left, or at a
   closed gate. On the turn owner a busy RUN answers STATUS_DEVICE_BUSY.
   Other states post and answer success, or STATUS_INSUFFICIENT_RESOURCES
   if allocation fails. Context: PASSIVE_LEVEL, no lock held. */
NTSTATUS RdcuMdWgState(RDCUMD_WG *w, BOOLEAN capture, ULONG port, ULONG ks);

/* An output stream's bytes, queued (RdcuMdWrite): *used as the engine
   took them; every byte when the port's pipe has ended or at a closed
   gate, dropped (question 779). Context: <= DISPATCH_LEVEL. */
NTSTATUS RdcuMdWgWrite(RDCUMD_WG *w, ULONG port, const UCHAR *bytes,
                       ULONG size, ULONG *used);

/* An input stream's bytes (RdcuMdRead). A valid read at a closed gate
   returns STATUS_SUCCESS with zero bytes (question 779).
   Context: <= DISPATCH_LEVEL. */
NTSTATUS RdcuMdWgRead(RDCUMD_WG *w, ULONG port, UCHAR *bytes, ULONG size,
                      ULONG *used);

/* The device leaves D0 (on FALSE) or is back in it (TRUE): the engine's
   Suspend or Resume through the host (RdcuClWhSuspend, RdcuClWhResume;
   question 776), each once for a change. A busy call is posted.
   Context: PASSIVE_LEVEL, no lock held. The front end serializes it
   with RdcuMdWgStop. */
void RdcuMdWgPower(RDCUMD_WG *w, BOOLEAN on);

#endif /* RDCUMDWG_H */
