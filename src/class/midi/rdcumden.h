/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Copyright (C) 2026 Yeo Kheng Meng
 *
 * rdcumden.h - the MIDI 1.0 core's engine: one MIDIStreaming interface of
 * a USB MIDI 1.0 device, its ports and their byte streams, over the
 * class-driver contract's lower edge (design record 0020; roadmap task
 * 7.9). The second copyright line is of usb-wdm-free's umusb.c and
 * umusb.h, whose rules the engine follows (docs/legal-provenance.md).
 * DRAFT, as the contract is (RDCUCL_CONTRACT_DRAFT).
 *
 * Downward and beside: rdcuclle.h and rdcuclsv.h only; no operating
 * system's header and no C runtime. Upward: the functions below, called
 * by the host's MIDI interface (a WDM front end, a DOS driver). The codec
 * and the descriptor parser are rdcumdco.h's.
 *
 * Contexts are the contract's words; the lock is not held for any
 * function here, the engine takes it itself.
 */

#ifndef RDCUMDEN_H
#define RDCUMDEN_H

#include "rdcuclle.h"
#include "rdcuclsv.h"
#include "rdcuclen.h"

/* The core's class table: an interface of class 01, subclass 03 (USB MIDI
   1.0, 6.1.1). */
extern const RDCUCL_CLASS RdcuMdClass;

/* Internal composition entries. Context: work; lock not held. May wait.
   Local setting indices are relative to the base supplied at Attach. */
RDCUCL_STATUS RdcuMdAttachAt(RDCUCL_HOST *host, RDCUCL_DEV *dev,
    ULONG interface_number, ULONG settings_base, RDCUCL_INST **out);
RDCUCL_STATUS RdcuMdConfigGet(RDCUCL_INST *inst, ULONG index, ULONG *value);

/* A port's states. */
#define RDCUMD_STOP     0UL     /* nothing moves; what was queued is dropped */
#define RDCUMD_PAUSE    1UL     /* nothing moves; what was queued is kept */
#define RDCUMD_RUN      2UL

/* Data to read, room to write, or a port's loss count or pipe to look at
   again. Context: work or deferred, lock not held. It may call
   RdcuMdWrite, RdcuMdRead and RdcuMdLost. */
typedef void (*RDCUMD_NOTIFY)(PVOID context);

typedef struct RdcuMdInfo {
    ULONG   Outputs;        /* ports a client writes to */
    ULONG   Inputs;         /* ports a client reads from */
    ULONG   Names;          /* the larger of the two: name n is port n's, each way */
    ULONG   OutPipes;
    ULONG   InPipes;
    ULONG   Interface;
    ULONG   Ump;            /* masks below select directions by function-block port */
    ULONG   OutputMask;
    ULONG   InputMask;
    ULONG   Alternate;
} RDCUMD_INFO;

/* Counted since the attach. */
typedef struct RdcuMdStats {
    ULONG   TxBytes;
    ULONG   RxBytes;
    ULONG   TxXfers;
    ULONG   RxXfers;
    ULONG   BadEvents;      /* bytes or packets that are no MIDI message */
    ULONG   InLost;         /* events a full input ring could not take */
    ULONG   OutLost;        /* events of transfers that failed and were not sent again */
    ULONG   Stalls;
    ULONG   Errors;
    ULONG   Timeouts;       /* OUT transfers the device did not take in time */
    LONG    LastStatus;     /* of the last failure */
} RDCUMD_STATS;

/* Context: work, deferred. Never wait. */
void RdcuMdGetInfo(RDCUCL_INST *inst, RDCUMD_INFO *info);
void RdcuMdGetStats(RDCUCL_INST *inst, RDCUMD_STATS *stats);

/* Name n as 16-bit units, NUL-terminated, at most 31. FALSE: no such.
   Context: work, deferred. Never waits. */
BOOLEAN RdcuMdGetName(RDCUCL_INST *inst, ULONG n, unsigned short name[32]);

/* Sets a port's notification, or with notify NULL takes it away and
   returns once none of it runs. The host takes every one away before
   Detach.
   Context: work, not inside a notification. May wait. */
RDCUCL_STATUS RdcuMdBind(RDCUCL_INST *inst, BOOLEAN input, ULONG port,
                         RDCUMD_NOTIFY notify, PVOID context);

/* A port's state. An output port's STOP or PAUSE returns once no transfer
   that holds its bytes is the layer below's: the one in flight is given
   RDCUMD_OUT_MS to end and is then cancelled, at once when the instance
   is being detached. RUN of a port whose pipe
   gave up after errors tries the pipe again. RDCUCL_E_GONE: RUN of a port
   whose device left; the other states are always taken.
   Context: work, not beside another work entry of the instance. May
   wait. */
RDCUCL_STATUS RdcuMdSetState(RDCUCL_INST *inst, BOOLEAN input, ULONG port,
                             ULONG state);

/* Queues bytes of an output port's stream. *used is how many were taken:
   all, or when the port's ring cannot hold them all the largest multiple
   of four it can, and the notification says when there is room; what is
   not taken stays the caller's, and nothing taken is dropped but by a
   STOP or a failed transfer (RdcuMdLost). A port not in RUN takes none.
   RDCUCL_E_GONE: the port's pipe has ended, nothing was taken.
   Context: work, deferred. Never waits. */
RDCUCL_STATUS RdcuMdWrite(RDCUCL_INST *inst, ULONG port, const UCHAR *bytes,
                          ULONG size, ULONG *used);

/* Takes received bytes of an input port's stream; *used how many, 0 when
   there are none. A ring that was full has lost whole events, never a
   part of one, and RdcuMdLost counts them.
   Context: work, deferred. Never waits. */
RDCUCL_STATUS RdcuMdRead(RDCUCL_INST *inst, ULONG port, UCHAR *bytes,
                         ULONG size, ULONG *used);

/* How many events of the port were lost since the attach: received while
   its ring was full, or sent in a transfer that failed and could not be
   sent again. The notification runs when it grows.
   Context: work, deferred. Never waits. */
ULONG RdcuMdLost(RDCUCL_INST *inst, BOOLEAN input, ULONG port);

/* The engine's limits. */
#define RDCUMD_RING         4096UL  /* bytes of one port's stream, each way */
#define RDCUMD_SLOTS        2       /* transfers kept in flight on an IN pipe */
#define RDCUMD_PACKET_MAX   1024    /* the largest maximum packet of an IN endpoint */
#define RDCUMD_OUT_MAX      512     /* the largest OUT transfer */
#define RDCUMD_ERRORS_MAX   10UL    /* failures in a row: at the tenth a pipe is given up */
#define RDCUMD_RETRY_MS     100UL   /* between two tries of a failing pipe */
#define RDCUMD_OUT_MS       2000UL  /* an OUT transfer's time */

#endif /* RDCUMDEN_H */
