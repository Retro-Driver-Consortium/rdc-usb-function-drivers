/*
 * rdcumsdk.h - the native IOS calldown wake handshake (record 0089).
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUMSDK_H
#define RDCUMSDK_H

typedef struct RdcuMsDpcGate {
    volatile int Running;
    volatile int Owed;
    volatile int RawOwed;
    volatile int Paused;
    volatile int Pending;
} RDCUMS_DPC_GATE;

#define RDCUMS_DK_IDLE  0
#define RDCUMS_DK_RELAY 1
#define RDCUMS_DK_TIMER 2

/* Native IOS serializes each transition with interrupts disabled.
   Pending reserves the next turn from publication until DPC entry,
   including when an exiting calldown hands the turn to the relay. */
static __inline int RdcuMsDkPublish(RDCUMS_DPC_GATE *gate, int raw)
{
    if (gate->Running) {
        if (raw) {
            gate->RawOwed = 1;
        } else {
            gate->Owed = 1;
        }
        return 0;
    }
    if (gate->Paused || gate->Pending) {
        return 0;
    }
    gate->Pending = 1;
    return 1;
}

/* Only the calldown acknowledges raw ingress, before scanning the
   FIFOs. A publisher after this point can still owe the relay. */
static __inline void RdcuMsDkScanRaw(RDCUMS_DPC_GATE *gate)
{
    gate->RawOwed = 0;
}

static __inline int RdcuMsDkBegin(RDCUMS_DPC_GATE *gate, int timer)
{
    if (!(timer ? gate->Paused : gate->Pending)) {
        return 0;
    }
    gate->Pending = 0;
    gate->Owed = 0;
    gate->RawOwed = 0;
    gate->Running = 1;
    gate->Paused = 0;
    return 1;
}

/* An engine completion's own turn (record 0089, section 17): only an
   idle gate, so a running, reserved or paused turn keeps its owner and
   the caller publishes as before. */
static __inline int RdcuMsDkInline(RDCUMS_DPC_GATE *gate)
{
    if (gate->Running || gate->Pending || gate->Paused) {
        return 0;
    }
    gate->Owed = 0;
    gate->RawOwed = 0;
    gate->Running = 1;
    return 1;
}

static __inline int RdcuMsDkEnd(RDCUMS_DPC_GATE *gate, int more)
{
    int owed = gate->Owed || gate->RawOwed;

    if (more) {
        gate->Paused = 1;
    }
    /* Claim the relay's turn before opening the gate to publishers. */
    gate->Pending = !more && owed;
    gate->Running = 0;
    if (more) {
        return RDCUMS_DK_TIMER;
    }
    return owed ? RDCUMS_DK_RELAY : RDCUMS_DK_IDLE;
}

#endif /* RDCUMSDK_H */
