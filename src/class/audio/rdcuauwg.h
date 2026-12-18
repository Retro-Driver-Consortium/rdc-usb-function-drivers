/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 *
 * rdcuauwg.h - the PortCls front end's glue (design record 0043, section
 * 12.6; roadmap task 7.10, step 3; question 1041): every call of the front
 * end into the audio core's class table (rdcuaucl.h) and the WDM host
 * (src/adapt/rdcuclwh.h), behind one gate, and the engine's callbacks into
 * a stream's ring, so that the PortCls file (rdcuauwd.cpp) holds no call of
 * its own into either and the glue is read by a host test. It knows no
 * PortCls or KS name; the formats are the pure part's (rdcuaufe.h).
 *
 * Include wdm.h first. C; included by the C++ file inside extern "C".
 *
 * The gate, as the MIDI glue's (rdcumdwg.h): a call that reaches the table
 * enters it, and RdcuAuWgStop closes it and waits for every call inside to
 * leave before it stops the host, so that no call reaches an instance once
 * its Detach has begun. At a closed gate RUN is refused and leaving RUN is
 * taken (question 779's form).
 *
 * The rings: each direction publishes the ring of its open stream to the
 * engine's callbacks under the direction's lock (RdcuAuWgPublish), a
 * callback counted while it uses it; taking a ring away waits for a
 * callback still using it, so no callback touches a ring that is freed.
 */

#ifndef RDCUAUWG_H
#define RDCUAUWG_H

#include "rdcuclwh.h"
#include "rdcuaufn.h"
#include "rdcumdwg.h"
#include "rdcuaufe.h"

/* PortCls's notification of a stream: asked with no lock of the glue's
   held, since PortCls may read the position from inside it. */
typedef void (*RDCUAU_WG_NOTIFY)(PVOID context);

#ifdef RDCUAU_START_TRACE
/* The x86 start probe's capture counts (record 0063, finding F9): what the
   engine gave the ring, against what PortCls asked of it and took. Under
   the ring's Lock. */
typedef struct RdcuAuWgTrace {
    ULONGLONG           Start;      /* interrupt time of the first transfer back, 0 none yet */
    ULONGLONG           Bytes, PosBytesAt, PosAdvance, CopyRequested, CopyBytes;
    ULONG               Xfers, Failed, Packets, MinLen, MaxLen;
    ULONG               XferMin, XferMax, PacketsAt, Notifies, Next;
    ULONG               PosCalls, PosLast, PosMax, PosLapReads;
    ULONG               Copies, Refused, CopyEnd;
    ULONG               SizeCalls, SizeAsked, FreqMs, FreqBytes;
} RDCUAU_WG_TRACE;
#endif

/* A stream's ring, its owner's (the C++ stream), published to the
   callbacks while the stream is open. Lock guards Ring and Buffer's
   bytes; the owner takes it for its own reads and copies. */
typedef struct RdcuAuWgRing {
    KSPIN_LOCK          Lock;
    RDCUAU_FE_RING      Ring;
    UCHAR              *Buffer;
    RDCUAU_WG_NOTIFY    Notify;
    PVOID               NotifyContext;
#ifdef RDCUAU_START_TRACE
    RDCUAU_WG_TRACE     Trace;
#endif
} RDCUAU_WG_RING;

/* One direction. */
typedef struct RdcuAuWgDir {
    RDCUCL_INST        *Inst;
    RDCUAU_FE_DIR       Formats;    /* as the start learned them; Count 0: no pin */
    KSPIN_LOCK          Lock;       /* Ring and Calls */
    RDCUAU_WG_RING     *Ring;       /* published to the callbacks, or NULL */
    LONG                Calls;      /* callbacks using Ring */
    KEVENT              Quiet;      /* notification: no callback uses a ring taken away */
    RDCUAU_FE_WIRE      Wire;       /* the running stream's form on the bus */
    ULONG               Stream;     /* the table's stream (RdcuAuClStart) */
    BOOLEAN             Running;    /* started, and not stopped since */
    BOOLEAN             Ended;      /* core ended the stream or a stop could not be posted */
    UCHAR               Reserved[2];
    RDCUCL_STATUS       Why;        /* what it told */
} RDCUAU_WG_DIR;

typedef struct RdcuAuWg {
    RDCUCL_HOST        *Host;       /* NULL: not started, or stopped */
    RDCUCL_INST        *Inst;
    RDCUMD_WG         *Midi;        /* one gate per MIDIStreaming interface */
    ULONG               MidiCount;
    RDCUAU_CL_INFO      Info;
    RDCUAU_CL_MIXER     Mixer;
    RDCUCL_STATUS       MixerStatus;
    ULONG               QueueMs;    /* RdcUsbAudioQueueMs in force */
    RDCUAU_WG_DIR       Dir[2];     /* 0 playback, 1 capture */
    KSPIN_LOCK          Lock;       /* the gate and power state */
    KEVENT              Idle;       /* notification: the last call left a closed gate */
    ULONG               Users;      /* calls inside the gate */
    BOOLEAN             Open;       /* calls may enter */
    BOOLEAN             Suspended;  /* the table's Suspend run and no Resume since */
    BOOLEAN             Vmm;
} RDCUAU_WG;

/* Starts the core on the function below lower: the WDM host made with the
   class table and values (RDCUAU_CL_SETTINGS of them, in the table's
   order; NULL for every default) and started on the AudioControl
   interface the table matches; on the executor, the function read and
   each direction's formats learned (rdcuaufe.h, RdcuAuFeLearn, over
   RdcuAuClRates); the gate opened. STATUS_SUCCESS; STATUS_NO_SUCH_DEVICE
   when neither direction has a format and there is no MIDI child; else a failure, nothing left.
   Context: PASSIVE_LEVEL in the system process, the front end's start
   path (rdcuclwh.h, RdcuClWhStart). */
NTSTATUS RdcuAuWgStart(RDCUAU_WG *w, PDEVICE_OBJECT lower, const ULONG *values, BOOLEAN vmm);

/* Closes the gate, waits for every call inside it to leave, stops and
   frees the host; from then no callback runs. Nothing for a glue not
   started or already stopped. A published ring stays published.
   Context: as RdcuAuWgStart; not inside a callback. */
void RdcuAuWgStop(RDCUAU_WG *w);
/* After every filter has released its gate. Context: PASSIVE_LEVEL. */
void RdcuAuWgRelease(RDCUAU_WG *w);

/* Whether surprise removal bypasses PortCls until remove (record 0050,
   question 1176). Kept after Stop for the PnP path. Context: any. */
BOOLEAN RdcuAuWgMidiRemoval(const RDCUAU_WG *w);

/* What the start learned. Context: any. */
const RDCUAU_FE_DIR *RdcuAuWgFormats(const RDCUAU_WG *w, BOOLEAN capture);
ULONG RdcuAuWgQueueMs(const RDCUAU_WG *w);

/* A stream's ring given to the callbacks, or with ring NULL taken away:
   returns once no callback uses the ring it took away. Context:
   PASSIVE_LEVEL, not inside a callback; the owner stops its stream
   (RdcuAuWgHalt) before taking its ring away. */
void RdcuAuWgPublish(RDCUAU_WG *w, BOOLEAN capture, RDCUAU_WG_RING *ring);

/* RUN: the stream's format looked up (RdcuAuFeLookup) and the table's
   start run on the executor (RdcuClWhCall) with the glue's callbacks and
   the ring's bound (RdcuAuFeRingBound, the buffer size in wire
   bytes). STATUS_SUCCESS, also for a stream already running;
   STATUS_NOT_SUPPORTED: no format of the direction runs it, or the table
   answered RDCUCL_E_PARAM; STATUS_DEVICE_BUSY; STATUS_INSUFFICIENT_RESOURCES;
   STATUS_INVALID_DEVICE_REQUEST: no ring published; STATUS_DEVICE_NOT_READY
   for any other answer (suspended, the device gone or silent, the detach
   begun, a closed gate). Context: PASSIVE_LEVEL, no lock held. */
NTSTATUS RdcuAuWgRun(RDCUAU_WG *w, BOOLEAN capture, const RDCUAU_FE_PCM *pcm);

/* Leaving RUN: the table's stop runs on the executor or is posted on
   a busy answer. If the post runs out of memory, the stream keeps running
   until the next RUN or halt. The fetch cursor stays (a position moving back reads
   as a wrap). Context: as RdcuAuWgRun. */
void RdcuAuWgHalt(RDCUAU_WG *w, BOOLEAN capture);

/* The device leaves D0 (on FALSE) or is back in it (TRUE): the table's
   Suspend or Resume through the host (RdcuClWhSuspend, RdcuClWhResume;
   question 776), each once for a change. A busy call is posted.
   Context: PASSIVE_LEVEL, no lock held. The front end serializes it
   with RdcuAuWgStop. */
void RdcuAuWgPower(RDCUAU_WG *w, BOOLEAN on);

/* Mixer property, through the same gate and executor as RUN.
   A busy answer is returned as STATUS_DEVICE_BUSY.
   Context: PASSIVE_LEVEL, no lock held. */
NTSTATUS RdcuAuWgMixer(RDCUAU_WG *w, ULONG capture, ULONG control, LONG channel,
                       ULONG set, LONG *value, UAC_VOL_RANGE *range);

#endif /* RDCUAUWG_H */
