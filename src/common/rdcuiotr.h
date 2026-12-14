/*
 * rdcuiotr.h - own-IOS UAS timing and its WDM recording interface.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUIOTR_H
#define RDCUIOTR_H

#include "rdcutypes.h"

#if defined(RDCU_IOS_INSTRUMENT)
#define RDCU_IOTR 1
#endif

#if defined(RDCU_IOS_PERF) && !defined(RDCU_IOS_INSTRUMENT)
#error RDCU_IOS_PERF requires RDCU_IOS_INSTRUMENT
#endif

#if defined(RDCU_IOTR) || defined(RDCU_IOTR_TEST)
typedef unsigned __int64 RDCU_IOTICK;

enum {
    RDCU_IOT_INGRESS, RDCU_IOT_PREP, RDCU_IOT_ENGINE, RDCU_IOT_DONE,
    RDCU_IOT_SCATTER, RDCU_IOT_CALLBACK, RDCU_IOT_GAP, RDCU_IOT_RESERVE,
    RDCU_IOT_REFILL, RDCU_IOT_PAUSE, RDCU_IOT_LATE, RDCU_IOT_HANDOFF,
    RDCU_IOT_DELIVERY, RDCU_IOT_SUBMIT_SEND, RDCU_IOT_SEND_IRP,
    RDCU_IOT_IRP_DPC, RDCU_IOT_DPC_ENGINE, RDCU_IOT_IDLE, RDCU_IOT_TURN,
    RDCU_IOT_PHASES
};

/* A gap at or above this many milliseconds is idle time of the workload,
   not of the request path: RdcuIoTrGap leaves it out. */
#define RDCU_IOT_GAP_MS 100UL

typedef struct {
    RDCU_IOTICK Sum;
    RDCU_IOTICK Count;
    RDCU_IOTICK Max;
} RDCU_IOT_ACC;

void RdcuIoTrStart(void);
void RdcuIoTrStop(void);
#if defined(RDCU_IOS_PERF) || defined(RDCUCL_LOG_E9)
/* May be called with interrupts off. */
void RdcuIoTrStopNote(void);
#endif
/* Zero when timing is inactive, without reading the performance counter. */
RDCU_IOTICK RdcuIoTrNow(void);
#ifdef RDCUCL_LOG_E9
ULONG RdcuIoTrElapsedUs(RDCU_IOTICK Start);
void RdcuIoTrAlloc(int Side, RDCU_IOTICK Start, ULONG Payload, ULONG Total,
                   int Ok, ULONG Id, ULONG Attempt, ULONG Held);
#endif
void RdcuIoTrSpan(ULONG Phase, RDCU_IOTICK Start, RDCU_IOTICK End);
/* RdcuIoTrSpan for a gap between requests, under RDCU_IOT_GAP_MS only. */
void RdcuIoTrGap(ULONG Phase, RDCU_IOTICK Start, RDCU_IOTICK End);
void RdcuIoTrSample(ULONG Phase, RDCU_IOTICK Ticks);
LONG RdcuIoTrDepth(void);
void RdcuIoTrIop(int Change);
void RdcuIoTrContinue(RDCU_IOTICK Start, RDCU_IOTICK End);

enum { RDCU_IOT_IOS, RDCU_IOT_URB, RDCU_IOT_WORK, RDCU_IOT_DEFER,
       RDCU_IOT_REPLENISH, RDCU_IOT_TURNS };

void RdcuIoTrTurn(ULONG Kind, RDCU_IOTICK Start, ULONG Items, ULONG Done, ULONG Budget, int DepthOne);
void RdcuIoTrUrb(void);

#if defined(RDCU_IOS_PERF) || defined(RDCU_IOTR_TEST)
enum {
    RDCU_IP_IOS, RDCU_IP_KICK, RDCU_IP_RELAY, RDCU_IP_RELAY_RUN,
    RDCU_IP_ARM, RDCU_IP_EXPIRE, RDCU_IP_ADAPTER, RDCU_IP_SLOTS,
    RDCU_IP_SLOT_MAX, RDCU_IP_WORK, RDCU_IP_DEFER, RDCU_IP_REFILL,
    RDCU_IP_BUSY, RDCU_IP_RETRY, RDCU_IP_BRIDGE, RDCU_IP_OPEN_FAIL,
    RDCU_IP_WRITE_FAIL, RDCU_IP_INLINE, RDCU_IP_EVENTS
};

typedef struct {
    RDCU_IOTICK Start, First, LastDpc, DataTicks, QueueTicks;
    ULONG Urbs, DataSamples, QueueSamples;
} RDCU_IOT_ROUTE;

typedef struct {
    RDCU_IOTICK Ticks[4];
    ULONG Mask;
} RDCU_IOT_SPLIT;

void RdcuIoPerfEvent(ULONG Event);
void RdcuIoPerfAdapter(ULONG Slots);
int RdcuIoPerfActive(void);
void RdcuIoPerfPiece(int Write, ULONG Bytes);
void RdcuIoPerfPieceDone(int Write, ULONG Urbs, const RDCU_IOT_SPLIT *Split);
void RdcuIoPerfLeg(RDCU_IOTICK Ticks);
void RdcuIoPerfAccumulate(RDCU_IOT_SPLIT *Split, const RDCU_IOT_ROUTE *Route, RDCU_IOTICK End);
void RdcuIoPerfStopRequest(void);
struct RdcuClXfer;
struct RdcuClDev;
LONG RdcuIoPerfControl(struct RdcuClDev *Dev, const UCHAR *Setup, PVOID Buffer,
                       ULONG Length, ULONG Timeout, ULONG *Bytes, RDCU_IOT_ROUTE *Route,
                       BOOLEAN *Submitted);
LONG RdcuIoPerfSubmit(struct RdcuClXfer *X, RDCU_IOT_ROUTE *Route, int Data);
#endif
#endif

#if defined(RDCU_IOTR_TEST) || defined(RDCU_IOTR_ARITHMETIC)
#define RDCU_IOT_BUCKETS 21

static void IoTrAdd(RDCU_IOT_ACC *a, RDCU_IOTICK ticks)
{
    a->Sum += ticks;
    a->Count++;
    if (ticks > a->Max) {
        a->Max = ticks;
    }
}

#if !defined(RDCU_IOS_PERF) || defined(RDCUCL_LOG_E9) || defined(RDCU_IOTR_TEST)
/* Split at whole seconds so the conversion cannot overflow on long waits. */
static ULONG IoTrUs(RDCU_IOTICK ticks, ULONG hz)
{
    RDCU_IOTICK sec = ticks / hz;
    RDCU_IOTICK us;

    if (sec > 4294UL) {
        return 0xFFFFFFFFUL;
    }
    us = sec * 1000000UL + (ticks % hz) * 1000000UL / hz;
    return us > 0xFFFFFFFFUL ? 0xFFFFFFFFUL : (ULONG)us;
}

static ULONG IoTrAverage(const RDCU_IOT_ACC *a, ULONG hz)
{
    return a->Count != 0 ? IoTrUs(a->Sum / a->Count, hz) : 0;
}
#endif

#if defined(RDCUCL_LOG_E9) || defined(RDCU_IOTR_TEST)
static ULONG IoTrBucket(ULONG us)
{
    ULONG ms = us / 1000UL;

    return ms < RDCU_IOT_BUCKETS ? ms : RDCU_IOT_BUCKETS - 1;
}
#endif
#endif
#endif
