/*
 * The storage boot route's serialized ownership and evidence (record 0049).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUMSBR_H
#define RDCUMSBR_H

#include "rdcumsbl.h"

#define RDCUMS_BR_NONE        0U
#define RDCUMS_BR_BOUND       1U
#define RDCUMS_BR_ACTIVE      2U
#define RDCUMS_BR_DRAINING    3U
#define RDCUMS_BR_POLLED      4U
#define RDCUMS_BR_FINAL       5U
#define RDCUMS_BR_DONE        6U
#define RDCUMS_BR_RESERVED    7U
#define RDCUMS_BR_FAULTED     8U

typedef struct RdcuMsBr {
    RDCU_MSBV_MATCH Match;
    ULONG Pending;
    unsigned int State;
    unsigned int Failed;
    unsigned int Flushed;
} RDCUMS_BR;

typedef void (RDCU_MSBV_CALL *RDCUMS_BR_BYTE)(char);

enum RdcuMsBrEvent {
    RDCUMS_BR_ACCEPTED,
    RDCUMS_BR_UNPROVEN,
    RDCUMS_BR_MATCHED,
    RDCUMS_BR_IOS_ACTIVE,
    RDCUMS_BR_LATE_DRAINED,
    RDCUMS_BR_HANDED_BACK
};

/* The caller checks that the whole table lies in resident memory.
   Available is the length known readable. Any context, locked memory. */
const RDCU_MSBV_LINK *RdcuMsBrLink(const void *Table, ULONG Available);

/* Windows ring 0 only, in system work context. */
const RDCU_MSBV_LINK *RdcuMsBkLink(void);

/* Zero-initialize a route before its first call.
   All calls on a route use its owner's serialized sequence. A pending
   request includes ingress, callbacks and buffers still held by the
   transport, even if IOS was already answered. */
ULONG RdcuMsBrReserve(RDCUMS_BR *Route, const RDCU_MSBV_LINK *Link, const RDCU_MSBV_PDO *Pdo);
int RdcuMsBrResume(RDCUMS_BR *Route, const RDCU_MSBV_LINK *Link,
                   RDCU_MSBV_SERVICE Service, void *Context);
/* Open either publishes a service for the exact match or fails. Close
   synchronously releases everything Open acquired before rollback. */
typedef int (*RDCUMS_BR_OPEN)(void *, const RDCU_MSBV_MATCH *);
typedef int (*RDCUMS_BR_CLOSE)(void *);
ULONG RdcuMsBrBind(RDCUMS_BR *Route, const RDCU_MSBV_LINK *Link,
                  const RDCU_MSBV_PDO *Pdo, RDCUMS_BR_OPEN Open,
                  RDCUMS_BR_CLOSE Close, RDCU_MSBV_SERVICE Service, void *Context);
int RdcuMsBrActive(RDCUMS_BR *Route, const RDCU_MSBV_LINK *Link, ULONG Letter, ULONG LbaLow, ULONG LbaHigh);
/* IOS supplies both the original logical DCB's owner and the physical
   DCB that received the request. Drive numbers are zero-based. */
int RdcuMsBrVolume(RDCUMS_BR *Route, const RDCU_MSBV_LINK *Link,
                   const void *Physical, const void *Logical, const void *Owner,
                   unsigned int Drive, unsigned int Designator, ULONG Partition);
void RDCU_MSBV_CALL RdcuMsBkByte(char Value);
int RdcuMsBrBeginIo(RDCUMS_BR *Route);
void RdcuMsBrEndIo(RDCUMS_BR *Route, int Success);
int RdcuMsBrDrain(RDCUMS_BR *Route, int Final);
/* Ask the VxD only after the WDM cache flush. A refusal reopens WDM
   admission. The resident service and context are outputs on commit. */
int RdcuMsBrReverse(RDCUMS_BR *Route, const RDCU_MSBV_LINK *Link,
                    RDCU_MSBV_SERVICE *Service, void **Context);
/* Issue the ordered cache command only when the request owner is idle.
   The service must distinguish a durable result from a refused flush. */
int RdcuMsBrFlush(RDCUMS_BR *Route, RDCU_MSBV_SERVICE Service, void *Context);
int RdcuMsBrDrained(const RDCUMS_BR *Route);
/* Send CriticalExit once after the resident flush. The VxD owns Stop. */
int RdcuMsBrFinish(RDCUMS_BR *Route, const RDCU_MSBV_LINK *Link);
/* Call after the locked IOS queue has delivered all admitted I/O. */
int RdcuMsBrExit(RDCUMS_BR *Route, const RDCU_MSBV_LINK *Link,
                 RDCU_MSBV_SERVICE Service, void *Context, RDCUMS_BR_BYTE Out);

struct _RDCUMS_IP_IOR;
/* The locked IOS calldown uses the same block planner as the WDM path. */
unsigned int RdcuMsBrRequest(RDCUMS_BR *Route, RDCU_MSBV_SERVICE Service, void *Context,
                             const struct _RDCUMS_IP_IOR *Ior, ULONG MaxXfer);

/* Producer for one serialized event in the reading build. The caller
   supplies a resident byte sink and selects the event after its transition.
   An invalid match or event number emits no bytes. At most 95 bytes are
   emitted, including LF. */
void RdcuMsBrLine(const RDCU_MSBV_MATCH *Match, enum RdcuMsBrEvent Event, RDCUMS_BR_BYTE Out);

#endif
