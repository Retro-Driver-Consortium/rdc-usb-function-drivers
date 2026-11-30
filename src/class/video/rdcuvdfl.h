/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * rdcuvdfl.h - the request policy and ownership of the webcam front end
 * (rdcuvdu.sys; design record 0044, sections 3 and 14): which requests of
 * the stream class are held, in what order they are worked, who owns each
 * request and a read's buffer at each point, cancellation, and the release
 * of each request once, the last (SRB_UNINITIALIZE_DEVICE) only after the
 * worker has ended.
 *
 * From usb-wdm-free's src/video/uvc98 (commit 8f8ad83), uvcown.h and then
 * uvcflow.h, by the range map scripts/arrival-uvc98/flow-ranges.json; their
 * notices and notes are kept below. Added here: the interval of the reads
 * (UvFlowSetInterval, question 890), the Fill member of a work (question
 * 891) and whether the work in hand was cancelled (UvFlowWorkCancelled,
 * question 895).
 *
 * No system header and no C library; nothing here calls out. Context: every
 * function is called under the one lock its caller keeps for the object (in
 * the front end, the stream class's own serialization: its request
 * callbacks and its timer), or before the object is published, and returns
 * without waiting or allocating; so any level up to DISPATCH_LEVEL serves,
 * from nonpaged code.
 *
 * Who owns what (record 0044, section 14):
 *  - From a successful UvFlowRead or UvFlowControl to the UvFlowFinish or
 *    UvFlowAfterJoin that retires it, a request, its header and a read's
 *    buffer are the front end's; nothing gives one back to the class sooner,
 *    a cancel included.
 *  - A read admitted and not yet Ready: its mapper alone, outside the lock,
 *    maps its buffer; no work names it until UvFlowReady, even cancelled.
 *  - A read given by UvFlowNext with Fill set: the worker alone writes its
 *    buffer, until UvFlowFinish. A cancel meanwhile only marks it
 *    (UvFlowWorkCancelled tells the worker); Finish then completes it
 *    cancelled, with no bytes.
 *  - A read given with Fill clear (cancelled, or its mapping failed): its
 *    buffer is not touched; the worker only finishes it.
 *  - After UvFlowFinish: the completion is the caller's to give the class
 *    once, after Finish has returned; the request is no longer in the
 *    table and a late cancel finds nothing. The class's notification may
 *    call in again (admit, cancel); until UvFlowReturned no further work is
 *    given (UVFLOW_BUSY).
 *  - SRB_UNINITIALIZE_DEVICE is held to the end and cannot be cancelled; its
 *    completion comes from UvFlowAfterJoin only, given the worker's end and
 *    the callbacks' rundown. On Windows 98 SE the front end takes the
 *    worker's end from an event the thread sets as its last act, not from a
 *    wait on the thread object (record 0044, section 13; question 894).
 *  - A staging buffer the worker fills from the video core is the worker's
 *    alone, never a request's.
 */
/*
 * Copyright (C) 2026 Yeo Kheng Meng
 * Original bounded ownership bookkeeping, independent of Windows objects.
 * EVERY operation requires the caller's same external lock, including
 * lookup/snapshot/retire. The core never dereferences request addresses.
 * Output token/entry storage must be separate caller-owned memory and
 * must not alias any part of the table. Initialize only before first use
 * or after the engine has proved all external callbacks are drained.
 * This is not callback rundown or proof of a kernel driver's lifetime.
 */
#ifndef RDCUVDFL_H
#define RDCUVDFL_H
#define UVOWN_CAPACITY 32u

enum UVOWN_RESULT {
    UVOWN_OK = 0, UVOWN_INVALID, UVOWN_NOT_FOUND, UVOWN_DUPLICATE,
    UVOWN_CLOSED, UVOWN_FULL, UVOWN_CANCELLED, UVOWN_BAD_PHASE,
    UVOWN_EXHAUSTED
};
enum UVOWN_KIND { UVOWN_READ = 1, UVOWN_CONTROL = 2, UVOWN_ALL = 3 };
enum UVOWN_PHASE { UVOWN_ADMITTING = 1, UVOWN_QUEUED, UVOWN_WORKING };

typedef struct UVOWN_TOKEN { unsigned int Slot, Serial; } UVOWN_TOKEN;
typedef struct UVOWN_ENTRY {
    const void *Request;
    unsigned int Serial, Kind, Phase, Cancelled;
} UVOWN_ENTRY;
typedef struct UVOWN_TABLE {
    UVOWN_ENTRY Entry[UVOWN_CAPACITY];
    unsigned int Serial, ClosedKinds, Count, Reads, Controls;
} UVOWN_TABLE;

void UvOwnInitialize(UVOWN_TABLE *table);
/* Admission registers ownership BEFORE caller inspects/maps class storage.
 * A successful token owns the address until Retire, including ADMITTING.
 * Serial exhaustion fails closed; never wrap a generation onto an old token.
 */
int UvOwnAdmit(UVOWN_TABLE *table, const void *request, unsigned int kind,
               UVOWN_TOKEN *token);
/* CANCELLED leaves ADMITTING unchanged. After mapping/admission work ends,
 * that caller MUST retire and complete the cancelled request directly;
 * Next cannot select an ADMITTING entry, even with cancelledOnly set.
 * Never leave cancelled admission awaiting a future RUN transition.
 */
int UvOwnQueue(UVOWN_TABLE *table, UVOWN_TOKEN token);
int UvOwnBegin(UVOWN_TABLE *table, UVOWN_TOKEN token);
/* Cancel only searches driver-owned entries. Missing/retired addresses cause
 * no class-memory access. Caller must separately prevent stale callbacks
 * from applying to a newly reused address (callback rundown/ABA contract).
 */
int UvOwnCancel(UVOWN_TABLE *table, const void *request, UVOWN_TOKEN *token,
                unsigned int *kind, unsigned int *phase);
unsigned int UvOwnCancelKinds(UVOWN_TABLE *table, unsigned int kinds);
int UvOwnSnapshot(UVOWN_TABLE *table, UVOWN_TOKEN token, UVOWN_ENTRY *entry);
/* FIFO selection of registered QUEUED entries, without an external pointer
 * queue that could retain freed SRB extensions. cancelledOnly permits
 * paused/error cancellation completion without requiring a RUN state.
 */
int UvOwnNext(UVOWN_TABLE *table, unsigned int kinds, int cancelledOnly,
              UVOWN_TOKEN *token);
/* Copy the owned facts, REMOVE ownership under lock, release lock, and only
 * then notify the class. The token becomes invalid before notification.
 * Class-pointer/header/extension use after notification is forbidden.
 */
int UvOwnRetire(UVOWN_TABLE *table, UVOWN_TOKEN token, UVOWN_ENTRY *entry);
/* Read/control admission gates are independent. Closing does not drain or
 * retire existing entries. Reopening is an engine policy decision.
 */
int UvOwnGate(UVOWN_TABLE *table, unsigned int kinds, int closed);

/* From here, uvc98's uvcflow.h. */
/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 Yeo Kheng Meng
 * Original asynchronous synthetic-stream policy; no Windows objects/USB.
 * All operations require one external lock. Request/stream addresses are
 * opaque. Output storage must not alias the flow or ownership table.
 * One persistent worker calls Next/Finish. It never waits in notification.
 */
#define UVFLOW_NORMAL_LIMIT 24u
#define UVFLOW_INTERVAL_MS 100u
enum UVFLOW_COMMAND {
    UVFLOW_OPEN=1, UVFLOW_SET_STATE, UVFLOW_GET_STATE, UVFLOW_CLOSE,
    UVFLOW_POWER_DOWN, UVFLOW_POWER_UP, UVFLOW_UNINITIALIZE,
    UVFLOW_FLUSH, UVFLOW_END_FLUSH
};
enum UVFLOW_STATE { UVFLOW_STOP=0, UVFLOW_ACQUIRE, UVFLOW_PAUSE, UVFLOW_RUN };
enum UVFLOW_RESULT {
    UVFLOW_OK=0, UVFLOW_INVALID, UVFLOW_CLOSED, UVFLOW_FULL,
    UVFLOW_CANCELLED, UVFLOW_MAPPING, UVFLOW_NOT_READY, UVFLOW_BUSY,
    UVFLOW_DUPLICATE, UVFLOW_EXHAUSTED
};
enum UVFLOW_ACTION { UVFLOW_WAIT=0, UVFLOW_READ, UVFLOW_CONTROL, UVFLOW_EXIT };
typedef struct UVFLOW_SLOT {
    const void *Stream;
    unsigned int Command, State, AdmissionDone, MappingFailed;
} UVFLOW_SLOT;
typedef struct UVFLOW_WORK {
    UVOWN_TOKEN Token;
    const void *Request, *Stream;
    unsigned int Action, Command, State, Frame, Tick, Fill;
} UVFLOW_WORK;
typedef struct UVFLOW_COMPLETION {
    const void *Request, *Stream;
    unsigned int Command, State, Result, Bytes, Final;
} UVFLOW_COMPLETION;
typedef struct UVFLOW {
    UVOWN_TABLE Own;
    UVFLOW_SLOT Slot[UVOWN_CAPACITY];
    const void *Stream;
    UVOWN_TOKEN Active, Uninitialize;
    UVFLOW_WORK Running;
    unsigned int State, PowerBlocked, Flushing, Closing, Removing, Faulted;
    unsigned int Busy, Notifying, ExitIssued, FinalIssued;
    unsigned int Deadline, Frame, Interval;
} UVFLOW;
void UvFlowInitialize(UVFLOW *flow);
/* Ordinary requests leave teardown capacity. CLOSE can use slot31;
 * UNINITIALIZE can use slot32, closes both gates, and is never cancelled.
 * Teardown begins blocking/cancelling reads at admission, not at execution.
 * DUPLICATE leaves existing ownership intact: a caller MUST NOT complete
 * a second rejected callback on that same already-owned class request.
 */
int UvFlowControl(UVFLOW *flow, const void *request, const void *stream,
                  unsigned int command, unsigned int state);
/* Register before mapping; Ready must eventually be called even if mapping
 * fails/cancellation arrives. The worker never touches an unfinished admission.
 */
int UvFlowRead(UVFLOW *flow, const void *request, const void *stream,
               UVOWN_TOKEN *token);
int UvFlowReady(UVFLOW *flow, UVOWN_TOKEN token, int mappingSucceeded);
int UvFlowCancel(UVFLOW *flow, const void *request);
/* 1 when the work given by Next and not yet finished has been cancelled
 * since it was given (a cancel, a teardown's admission, the uninitialize),
 * else 0; asked under the lock, so that a worker waiting for a frame for a
 * read ends its wait and finishes it, which Finish completes cancelled. A
 * read is held while it waits; it is not completed empty (question 895).
 */
int UvFlowWorkCancelled(UVFLOW *flow);
/* Tick is monotonic milliseconds modulo32, sampled at least every2^31ms
 * while RUN. Frame scheduling never catches up with a burst after a delay.
 * Next has no side effects on class memory. WAIT includes admission/PAUSE/
 * deadline waits. EXIT retains UNINITIALIZE: it is NOT a completion ticket.
 */
int UvFlowNext(UVFLOW *flow, unsigned int now, UVFLOW_WORK *work);
/* A READ work's Fill is 1 when the read was given uncancelled with its
 * buffer mapped: only then may the worker write the buffer, up to Finish.
 * Fill 0 (cancelled, mapping failed; every CONTROL and EXIT work): no
 * buffer is touched, the work is only finished (question 891).
 * The interval is the least time in milliseconds from one read given to the
 * next, below 2^31: UVFLOW_INTERVAL_MS after UvFlowInitialize, as uvc98
 * paced its synthetic frames; 0 gives each held read at once, the video
 * core's wait for its next frame pacing the reads. A change counts from the
 * next read given or the next change to RUN (question 890).
 */
int UvFlowSetInterval(UVFLOW *flow, unsigned int interval);
/* Finish retires ownership BEFORE returning the completion ticket, sets a
 * notification gate, and never calls external code. Caller writes status and
 * notifies outside the lock, then calls Returned after ordinary notification.
 * Reentrant callbacks may enqueue/cancel but cannot run another worker step.
 */
int UvFlowFinish(UVFLOW *flow, UVFLOW_WORK work, unsigned int result,
                 unsigned int bytes, UVFLOW_COMPLETION *completion);
int UvFlowReturned(UVFLOW *flow);
/* External joiner only, after worker exit AND separately proven callback
 * rundown. False flags fail closed. These flags are caller obligations, NOT
 * a portable proof of Stream Class/FDO lifetime. Final ticket has no Returned:
 * notification may destroy all device-private storage.
 */
int UvFlowAfterJoin(UVFLOW *flow, int workerJoined, int callbacksDrained,
                    UVFLOW_COMPLETION *completion);
#endif
