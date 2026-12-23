/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * rdcusrpt.c - the serial core's port engine: a port's transfers, its queue of
 * control operations, its sessions and their callbacks (rdcusrpt.h,
 * rdcusrif.h; design record 0013, sections 4 to 6 and 16).
 *
 * Structured after usb-wdm-free's src/serial/usbcom ucio.c (commit 8f8ad83),
 * and the settings turned into operations after usbcomv.c, function by
 * function as scripts/arrival-serial/serial-engine-map.json places them. What
 * differs is record 0013, section 16: the callbacks run outside the lock, in
 * runs; every control transfer and pipe reset runs in Work.
 *
 * Every decision is taken under the instance's lock and every effect after
 * it: no operation of the lower edge and no callback is called with it held.
 *
 * Copyright (C) 2026 Yeo Kheng Meng
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include "rdcusrpt.h"
#include "rdcusrmd.h"

/* Set by the host before the first attach: TRUE on every NT system. */
BOOLEAN RdcuSrLongBridgeRx = FALSE;

static void UcPump(RDCUSR_PORT *p);
static void UcRun(RDCUSR_PORT *p);
static void UcComplete(RDCUCL_XFER *xfer);

static BOOLEAN UcSimulatesBreak(RDCUSR_PORT *p)
{
    return (BOOLEAN)(p->Chip.Family == AC_FAM_CH341 && (p->Chip.Flags & AC_CF_CHLIMIT));
}

static void UcZero(PVOID m, ULONG n)
{
    PUCHAR b = (PUCHAR)m;
    while (n--)
        *b++ = 0;
}

static void UcCopy(PVOID to, const void *from, ULONG n)
{
    PUCHAR t = (PUCHAR)to;
    const UCHAR *f = (const UCHAR *)from;
    while (n--)
        *t++ = *f++;
}

/* Appends an operation. Lock held. FALSE: limit operations are queued. */
static BOOLEAN UcAddOp(RDCUSR_PORT *p, ULONG op, ULONG value, const UCHAR *data, ULONG limit)
{
    UCIF_OP *o;
    if (p->OpCount >= limit)
        return FALSE;
    o = &p->Ops[(p->OpHead + p->OpCount) % UC_OPS];
    UcZero(o, sizeof(*o));
    o->Op = op;
    o->Value = value;
    if (data != NULL)
        UcCopy(o->Data, data, 7);
    p->OpCount++;
    return TRUE;
}

/* ---- the CP210x status poll and the FTDI status wait ---------------------- */

/* Lock held. */
static void UcArmPoll(RDCUSR_PORT *p)
{
    if (p->PollArmed || !(AcChipPolls(&p->Chip) || p->AwaitStatus) || !p->Open || p->Closing ||
        p->Suspended || p->Gone)
        return;
    p->PollArmed = TRUE;
    p->PollAt = RdcuClClockMs() + UC_POLL_MS;
    RdcuClTimerAt(p->Host, UC_POLL_MS);
}

/* Lock held. The timer asked is not taken back: its run finds nothing due. */
static void UcCancelPoll(RDCUSR_PORT *p)
{
    p->PollDue = FALSE;
    p->PollArmed = FALSE;
    p->PollReasons = 0;
}

/* A chip's bulk OUT waits behind the configuration queued before it: any
   operation but a status poll or a close, and settings a full queue holds
   back. Lock held. */
static BOOLEAN UcConfigPending(RDCUSR_PORT *p)
{
    ULONG i;
    if (p->Chip.Family == AC_FAM_CDC)
        return FALSE;
    if (p->RestoreMask || p->CurRestore || p->AwaitStatus || p->ResendPending)
        return TRUE;
    if (p->LineDirty || p->CtlDirty || ((p->Caps & UCIF_CAP_FLOW) && p->WantFlow != p->HwFlow))
        return TRUE;
    for (i = 0; i < p->OpCount; i++) {
        ULONG op = p->Ops[(p->OpHead + i) % UC_OPS].Op;
        if (op != AC_OP_POLL && op != AC_OP_POLL_MSR && op != AC_OP_POLL_LSR && op != AC_OP_CLOSE)
            return TRUE;
    }
    return FALSE;
}

/* Lock held. A kept transfer is never ours again and does not count. */
static BOOLEAN UcXferBusy(const UC_XFER *x)
{
    return (BOOLEAN)((x->Busy || x->Going) && !x->Kept);
}

static BOOLEAN UcDataBusy(RDCUSR_PORT *p)
{
    ULONG i;
    for (i = 0; i < p->RxTransfers; i++)
        if (UcXferBusy(&p->In[i])) return TRUE;
    return (BOOLEAN)(UcXferBusy(&p->Out) || UcXferBusy(&p->Notify));
}

/* Collects what is to be cancelled once the lock is let go. Lock held. */
static void UcCollect(UC_XFER *x, UC_XFER **list, ULONG *n)
{
    if (!x->Busy || x->Kept)
        return;
    if (x->Going)
        x->CancelOwed = 1;
    else
        list[(*n)++] = x;
}

#define UC_ALL_XFERS (UC_IN_MAX + 2)

static ULONG UcCollectBusy(RDCUSR_PORT *p, UC_XFER **list, BOOLEAN out)
{
    ULONG i, n = 0;
    for (i = 0; i < p->RxTransfers; i++)
        UcCollect(&p->In[i], list, &n);
    if (out)
        UcCollect(&p->Out, list, &n);
    UcCollect(&p->Notify, list, &n);
    return n;
}

static void UcCancelList(UC_XFER **list, ULONG n)
{
    ULONG i;
    for (i = 0; i < n; i++)
        RdcuClXferCancel(&list[i]->X);
}

/* A state owed to the session; when too many are owed the last one carries the
   newest lines and every error. Lock held. */
static void UcOweState(RDCUSR_PORT *p, AC_U16 state)
{
    if (!p->Open || p->Closing)
        return;
    p->LastLines = (AC_U16)(state & (AC_SS_DCD | AC_SS_DSR | AC_SS_RING | AC_SS_NOCTS));
    if (p->StCount == UC_STATES) {
        AC_U16 *last = &p->States[(p->StHead + p->StCount - 1) % UC_STATES];
        *last = (AC_U16)(state | (*last & (AC_SS_BREAK | AC_SS_FRAMING | AC_SS_PARITY |
                                         AC_SS_OVERRUN | UCIF_SS_RX_LOST)));
        return;
    }
    p->States[(p->StHead + p->StCount) % UC_STATES] = state;
    p->StCount++;
}

static void UcOweOverrun(RDCUSR_PORT *p)
{
    AC_U16 state = (AC_U16)(p->LastLines | AC_SS_OVERRUN);

    if (p->RxPacket != NULL)
        state |= UCIF_SS_RX_LOST;
    UcOweState(p, state);
}

/* What is owed to a session, or held for it, let go. Lock held. */
static void UcForget(RDCUSR_PORT *p)
{
    ULONG i;
    p->StHead = p->StCount = 0;
    p->LastLines = 0;
    p->DoneCount = p->DoneSent = 0;
    p->TxStaged = 0;
    p->TxFlow = FALSE;
    p->IoGrant = 0;
    p->TxEpoch++;
    p->TxWant = FALSE;
    p->RxFull = FALSE;
    p->RxHead = p->RxCount = 0;
    for (i = 0; i < p->RxTransfers; i++) {
        if (&p->In[i] == p->RxInUse)
            p->In[i].Drop = 1;          /* the callback still reads its buffer */
        else
            p->In[i].Held = 0;
    }
}

/* The end of a session, once it is closing and no run is in progress. Lock
   held. Answers whether the port's block is now the caller's to free. */
static BOOLEAN UcSessionEnd(RDCUSR_PORT *p)
{
    p->Open = FALSE;
    p->Closing = FALSE;
    p->GoneOwed = FALSE;
    UcZero(&p->Cb, sizeof(p->Cb));
    return (BOOLEAN)(--p->Refs == 0);
}

/* ---- the settings turned into operations (usbcomv.c 394-465) -------------- */

/* Queues what the settings owe, line coding first, then flow, then control
   lines: a later one never goes ahead of an earlier that did not fit. Lock
   held. */
static void UcOweSettings(RDCUSR_PORT *p, ULONG limit)
{
    if (p->LineDirty) {
        AC_LINE line;
        UCHAR lc[8];
        AcDcbToLine(&p->Dcb, &line);
        if (p->RawBaud)
            line.Rate = p->Dcb.BaudRate;
        AcEncodeLineCoding(line.Rate, line.StopBits, line.Parity, line.DataBits, lc);
        if (!UcAddOp(p, UCOP_LINE_CODING, 0, lc, limit))
            return;
        p->LineDirty = FALSE;
    }
    if ((p->Caps & UCIF_CAP_FLOW) && p->WantFlow != p->HwFlow) {
        if (!UcAddOp(p, UCOP_FLOW, p->WantFlow, NULL, limit))
            return;
        p->HwFlow = p->WantFlow;
    }
    if (p->CtlDirty) {
        if (!UcAddOp(p, UCOP_CONTROL, (p->WireDtr ? 1UL : 0UL) | (p->WireRts ? 2UL : 0UL), NULL, limit))
            return;
        p->CtlDirty = FALSE;
    }
}

/* Lock held. */
static BOOLEAN UcSettingsOwed(RDCUSR_PORT *p)
{
    return (BOOLEAN)(p->LineDirty || p->CtlDirty ||
                     ((p->Caps & UCIF_CAP_FLOW) && p->WantFlow != p->HwFlow));
}

/* ---- submitting ------------------------------------------------------------ */

/* A reset can succeed without the pipe having recovered. Lock held. */
static void UcRxHalt(RDCUSR_PORT *p)
{
    if (!p->RxHalted && p->RxResets >= UC_RESET_TRIES)
        UcOweOverrun(p);
    p->RxHalted = TRUE;
    RdcuClWakeWork(p->Host);
}

/* A halted notification can leave half a packet sequence behind. Lock held. */
static void UcNotifyHalt(RDCUSR_PORT *p)
{
    p->NoteLen = 0;
    p->NotifyHalted = TRUE;
    if (p->NotifyResets >= UC_RESET_TRIES)
        UcOweOverrun(p);
    /* A refused submit has no completion to deliver an owed state. */
    RdcuClWakeWork(p->Host);
}

/* Lock held. Automatic flow bytes can pass a staged application write. */
static BOOLEAN UcTxReady(const RDCUSR_PORT *p)
{
    return (BOOLEAN)(p->TxFlow || (p->TxStaged && !p->TxHeld));
}

/* Submits x, marked Busy and Going under the lock by the caller, and sees to a
   cancel and to a completion that came before it returned. TRUE: the pump is
   to look again. */
static BOOLEAN UcSubmit(RDCUSR_PORT *p, UC_XFER *x)
{
    RDCUCL_TOKEN t;
    RDCUCL_STATUS st;
    BOOLEAN cancel = FALSE, again = FALSE;

    st = RdcuClXferSubmit(&x->X);
    t = RdcuClLock(p->Host);
    x->Going = 0;
    if (st != RDCUCL_OK) {
        /* Refused: no completion runs, the transfer is ours at once. A pipe
           being drained is tried again by what follows the drain. */
        x->Busy = 0;
        x->CancelOwed = 0;
        if (st == RDCUCL_E_GONE) {
            p->Gone = TRUE;
        } else if (x->Kind == UC_X_OUT) {
            p->TxHalted = TRUE;         /* its bytes are lost: no more are pulled until a reset */
            RdcuClWakeWork(p->Host);
        } else if (st != RDCUCL_E_REFUSED && st != RDCUCL_E_BUSY) {
            if (x->Kind == UC_X_IN)
                UcRxHalt(p);
            else
                UcNotifyHalt(p);
        }
        if (x->Kind == UC_X_OUT) {
            if (x->Internal)
                p->PulseAt = RdcuClClockMs();
            else if (!x->FlowByte || !p->TxStaged)
                p->DoneCount++;         /* nothing in flight, nothing sent */
            again = TRUE;
        }
    } else if (x->CancelOwed) {
        x->CancelOwed = 0;
        cancel = (BOOLEAN)(x->Busy != 0);
    }
    if (st == RDCUCL_OK && !x->Busy)
        again = TRUE;
    RdcuClUnlock(p->Host, t);
    if (cancel)
        RdcuClXferCancel(&x->X);
    /* Last: Detach, waiting for it, goes on after this unlock. */
    t = RdcuClLock(p->Host);
    p->Goings--;
    if ((x->Kind == UC_X_OUT && (p->DrainingOut || p->OpCount)) ||
        (p->DrivenIo && !x->Busy && ((x->Kind == UC_X_NOTIFY && UcTxReady(p) && p->IoGrant < 0) ||
                                    (x->Kind == UC_X_IN && p->OpCount))))
        RdcuClWakeWork(p->Host);
    RdcuClUnlock(p->Host, t);
    return again;
}

/* A partial completion may end inside a header. Only its payload was sent. */
static ULONG UcTxPayload(const RDCUSR_PORT *p, ULONG wire)
{
    ULONG packet = p->Func.OutMax, header = p->TxHeaderSize;
    ULONG tail;

    if (header == 0)
        return wire;
    tail = wire % packet;
    return (wire / packet) * (packet - header) + (tail > header ? tail - header : 0);
}

/* Work backwards so adding the headers cannot overwrite unread payload.
   Lock held; the module uses only the port's chip state. */
static ULONG UcTxFrame(RDCUSR_PORT *p, ULONG bytes)
{
    const RDCUSR_MODULE *m;
    ULONG payload, frames, start, wire, count, i, length;

    if (p->TxHeaderSize == 0)
        return bytes;
    m = RdcuSrModule(p->Chip.Family);
    payload = p->Func.OutMax - p->TxHeaderSize;
    frames = (bytes + payload - 1) / payload;
    length = bytes + frames * p->TxHeaderSize;
    count = bytes - (frames - 1) * payload;
    while (frames != 0) {
        frames--;
        start = frames * payload;
        wire = frames * p->Func.OutMax;
        for (i = count; i != 0; i--)
            p->Out.Buffer[wire + p->TxHeaderSize + i - 1] = p->Out.Buffer[start + i - 1];
        m->TxFrame(&p->Chip, p->Out.Buffer + wire, count);
        count = payload;
    }
    return length;
}

/* Marks x on its way. Lock held. */
static void UcGo(RDCUSR_PORT *p, UC_XFER *x, RDCUCL_PIPE *pipe, ULONG len, ULONG flags)
{
    x->X.Pipe = pipe;
    x->X.Buffer = x->Buffer;
    x->X.Length = len;
    x->X.Flags = flags;
    x->X.StreamId = 0;
    x->X.Packets = NULL;
    x->X.PacketCount = 0;
    x->X.StartFrame = 0;
    x->X.Complete = UcComplete;
    x->X.Context = x;
    x->Busy = 1;
    x->Going = 1;
    x->CancelOwed = 0;
    x->Internal = 0;
    x->FlowByte = 0;
    p->Goings++;
}

/* Lock held. */
static BOOLEAN UcLive(RDCUSR_PORT *p)
{
    return (BOOLEAN)(p->Open && !p->Closing && !p->Suspended && !p->Gone);
}

/* Keeps the reads and the notification in flight. Lock not held. */
static void UcPump(RDCUSR_PORT *p)
{
    UC_XFER *go[UC_ALL_XFERS];
    ULONG n, i;
    RDCUCL_TOKEN t;
    BOOLEAN again = FALSE, idle;

    /* One context submits at a time. The layer below hands a transfer back
       only once its submit has returned, so one submitted meanwhile by
       another context would overtake it. */
    t = RdcuClLock(p->Host);
    if (p->Pumping) {
        p->PumpAgain = TRUE;
        RdcuClUnlock(p->Host, t);
        return;
    }
    p->Pumping = TRUE;
    p->Goings++;                        /* Detach waits for the last look below */
    for (;;) {
        n = 0;
        again = FALSE;
        p->PumpAgain = FALSE;
        if (UcLive(p)) {
            idle = (BOOLEAN)(!p->DrivenIo ||
                   (!p->TxChecking && !p->CtlBusy && !UcXferBusy(&p->Out) && !UcXferBusy(&p->In[0])));
            if (idle && (!p->DrivenIo || p->IoGrant > 0) &&
                !p->RxHalted && !p->OpenPending && p->InPipe != NULL) {
                ULONG limit = (p->Quirks & AC_Q_SINGLE_RX_URB) ? 1 : p->RxTransfers;
                for (i = 0; i < limit; i++) {
                    UC_XFER *x = &p->In[i];
                    if (x->Busy || x->Going || x->Held || x->Kept)
                        continue;
                    x->Gen = p->RxGen;
                    UcGo(p, x, p->InPipe, p->RxSize, RDCUCL_XF_SHORT_OK);   /* UcRxOnePacket */
                    go[n++] = x;
                    if (p->DrivenIo) {
                        p->IoGrant = 0;
                        idle = FALSE;
                        break;
                    }
                }
            }
            if (idle && p->IoGrant > 0)
                p->IoGrant = 0;
            if (idle && (!p->DrivenIo || ((p->IoGrant == 0 || (p->IoGrant < 0 && !UcTxReady(p))) &&
                                          !p->OpenPending)) &&
                p->NotifyPipe != NULL && !p->NotifyHalted && !p->Notify.Busy &&
                !p->Notify.Going && !p->Notify.Kept) {
                /* One packet a transfer: a longer one would wait for a short
                   packet that never comes when a notification fills its
                   packet (section 15.4, S3). The packets are joined. */
                UcGo(p, &p->Notify, p->NotifyPipe, p->NotifySize, RDCUCL_XF_SHORT_OK);
                go[n++] = &p->Notify;
            }
        }
        RdcuClUnlock(p->Host, t);
        for (i = 0; i < n; i++)
            if (UcSubmit(p, go[i]) && go[i]->Kind != UC_X_OUT)
                again = TRUE;
        t = RdcuClLock(p->Host);
        if (!again && !p->PumpAgain)
            break;
    }
    p->Pumping = FALSE;
    p->Goings--;
    RdcuClUnlock(p->Host, t);
}

/* Filter every packet of this completed transfer even if delivery is held
   behind a full ring. Packet offsets still refer to their original slots. */
static void UcFilterPackets(UC_XFER *x, const UCIF_CALLBACKS *cb, ULONG run)
{
    RDCUSR_PORT *p = x->Port;
    ULONG i;

    for (i = 0; i < x->PacketCount; i++) {
        UC_RX_PACKET *packet = &x->Packets[i];
        PUCHAR data = x->Buffer + i * p->RxPacketStride;
        ULONG n;

        if (p->RxFilterPacket != NULL && packet->HasState)
            n = p->RxFilterPacket(cb->Context, run, packet->State, data, packet->Bytes);
        else
            n = p->RxFilter(cb->Context, run, data, packet->Bytes);
        if (n < packet->Bytes)
            packet->Bytes = (AC_U16)n;
    }
}

/* ---- the runs -------------------------------------------------------------- */

/* Makes the callbacks owed to the open session, one run at a time (section
   5.1): a run in progress makes what is owed meanwhile itself. Lock not held;
   deferred or work. */
static void UcRun(RDCUSR_PORT *p)
{
    UCIF_CALLBACKS cb;
    ULONG run;
    BOOLEAN last = FALSE;
    RDCUCL_TOKEN t = RdcuClLock(p->Host);

    if (!p->Open || p->Closing || p->RunActive) {
        RdcuClUnlock(p->Host, t);
        return;
    }
    p->RunActive = TRUE;
    p->Run++;
    if (p->Run == RDCUSR_RUN_NONE || p->Run == RDCUSR_RUN_DEFERRED)
        p->Run = 1;
    run = p->Run;
    cb = p->Cb;
    for (;;) {
        if (p->Closing)
            break;                      /* what was owed is dropped */
        if (p->GoneOwed) {
            p->GoneOwed = FALSE;
            RdcuClUnlock(p->Host, t);
            cb.Gone(cb.Context, run);
            t = RdcuClLock(p->Host);
            continue;
        }
        if (p->Gone)
            break;
        if (p->StCount) {
            AC_U16 state = p->States[p->StHead];
            p->StHead = (p->StHead + 1) % UC_STATES;
            p->StCount--;
            p->TxWant = TRUE;           /* CTS may have released the upper side's hold */
            RdcuClUnlock(p->Host, t);
            cb.SerialState(cb.Context, run, state);
            t = RdcuClLock(p->Host);
            continue;
        }
        if (p->DoneCount) {
            ULONG sent = p->DoneSent;
            ULONG idle = UcXferBusy(&p->Out) ? 0UL : 1UL;
            p->DoneCount = 0;
            p->DoneSent = 0;
            p->TxWant = TRUE;
            RdcuClUnlock(p->Host, t);
            cb.TxDone(cb.Context, run, sent, idle);
            t = RdcuClLock(p->Host);
            continue;
        }
        if (p->RxCount && !p->Suspended && (!p->RxFull || p->RxFilter)) {
            ULONG pos = 0, kicks, left, take;
            UC_XFER *x;
            UC_RX_PACKET *packet = NULL;
            PUCHAR data;
            BOOLEAN filter;
            long packetResult = 0;

            /* A full head still lets flow bytes through in completion order. */
            if (p->RxFull) {
                while (pos < p->RxCount &&
                       p->In[p->RxOrder[(p->RxHead + pos) % UC_IN_MAX]].Filtered)
                    pos++;
            }
            if (pos == p->RxCount)
                goto tx;
            x = &p->In[p->RxOrder[(p->RxHead + pos) % UC_IN_MAX]];
            filter = (BOOLEAN)(p->RxFilter != NULL && !x->Filtered);
            kicks = p->RxKicks;
            data = x->Buffer + x->Offset;
            left = x->Length - x->Offset;
            if (x->PacketCount) {
                packet = &x->Packets[x->PacketAt];
                data += x->PacketAt * p->RxPacketStride;
                left = packet->Bytes - x->Offset;
            }
            p->RxInUse = x;
            RdcuClUnlock(p->Host, t);
            if (filter && packet != NULL) {
                UcFilterPackets(x, &cb, run);
                take = 0;
            } else if (filter) {
                take = p->RxFilter(cb.Context, run, data, left);
            } else if (packet != NULL && packet->HasState) {
                packetResult = p->RxPacket(cb.Context, run, packet->State, !packet->Reported, data, left);
                take = packetResult < 0 ? 0 : (ULONG)packetResult;
            } else {
                take = left != 0 ? cb.RxData(cb.Context, run, data, left) : 0;
            }
            t = RdcuClLock(p->Host);
            p->RxInUse = NULL;
            if (x->Drop) {
                /* Purged or closed meanwhile: the queue no longer has it. */
                x->Drop = 0;
                x->Held = 0;
                continue;
            }
            if (take > left)
                take = left;
            if (filter) {
                x->Length = x->Offset + take;
                x->Filtered = 1;
                if (take != 0 || packet != NULL)
                    continue;
            } else {
                if (packet != NULL && packetResult >= 0)
                    packet->Reported = TRUE;
                x->Offset += take;
                if (take < left || packetResult < 0) {
                    if (kicks == p->RxKicks && !p->RxFull) {
                        p->RxFull = TRUE;   /* the session is full: wait for UCK_RX */
                        if (p->SoftRts)
                            RdcuClWakeWork(p->Host);
                    }
                    continue;
                }
                if (packet != NULL && ++x->PacketAt < x->PacketCount) {
                    x->Offset = 0;
                    continue;
                }
            }
            x->Held = 0;
            if (pos == 0) {
                p->RxHead = (p->RxHead + 1) % UC_IN_MAX;
            } else {
                /* A span made entirely of flow bytes can free its transfer now. */
                for (; pos + 1 < p->RxCount; pos++)
                    p->RxOrder[(p->RxHead + pos) % UC_IN_MAX] =
                        p->RxOrder[(p->RxHead + pos + 1) % UC_IN_MAX];
            }
            p->RxCount--;
            RdcuClUnlock(p->Host, t);
            UcPump(p);
            t = RdcuClLock(p->Host);
            continue;
        }
tx:
        if (p->TxWant && !p->Suspended && !p->TxHalted && !p->OpenPending && p->OutPipe != NULL &&
            !UcXferBusy(&p->Out) && !p->Out.Kept && !UcConfigPending(p) &&
            !p->TxChecking && !p->TxFlow && p->FlowPull != NULL) {
            UCHAR byte;
            ULONG epoch = p->TxEpoch;
            int have;

            p->Pulling = TRUE;
            RdcuClUnlock(p->Host, t);
            have = p->FlowPull(cb.Context, run, &byte);
            t = RdcuClLock(p->Host);
            p->Pulling = FALSE;
            if (have && epoch != p->TxEpoch && p->FlowRequeue != NULL &&
                p->Open && !p->Closing && !p->Gone) {
                RdcuClUnlock(p->Host, t);
                p->FlowRequeue(cb.Context, run, byte);
                t = RdcuClLock(p->Host);
            }
            if (!UcLive(p))
                break;
            if (have && epoch == p->TxEpoch) {
                p->TxFlowByte = byte;
                p->TxFlow = TRUE;
                RdcuClWakeWork(p->Host);
                continue;
            }
        }
        if (p->TxWant && !p->Suspended && !p->TxHalted && !p->OpenPending && p->OutPipe != NULL &&
            !UcXferBusy(&p->Out) && !p->Out.Kept && !UcConfigPending(p) &&
            !p->TxChecking && !p->TxStaged && !p->TxFlow) {
            ULONG n, epoch = p->TxEpoch, capacity = UcTxPayload(p, UC_OUT_SIZE);
            if (p->Chip.OutLimit && capacity > p->Chip.OutLimit)
                capacity = p->Chip.OutLimit;
            if (p->DrivenIo && capacity > p->Func.OutMax)
                capacity = p->Func.OutMax;
            p->TxWant = FALSE;
            p->Pulling = TRUE;
            RdcuClUnlock(p->Host, t);
            n = cb.TxPull(cb.Context, run, p->Out.Buffer, capacity);
            t = RdcuClLock(p->Host);
            p->Pulling = FALSE;
            if (UcSimulatesBreak(p) && p->OpCount)
                RdcuClWakeWork(p->Host);
            if (n == 0)
                continue;
            if (n > capacity)
                n = capacity;
            if (p->Closing || p->Gone)
                break;
            if (p->Suspended || epoch != p->TxEpoch) {
                /* The pull crossed a suspend or purge; nothing reached the wire. */
                p->DoneCount++;
                continue;
            }
            if (p->DrivenIo) {
                p->TxStaged = n;
                RdcuClWakeWork(p->Host);
                continue;
            }
            UcGo(p, &p->Out, p->OutPipe, UcTxFrame(p, n),
                 (p->Quirks & AC_Q_SEND_ZERO_PACKET) ? RDCUCL_XF_ZERO_PACKET : 0);
            RdcuClUnlock(p->Host, t);
            (void)UcSubmit(p, &p->Out);
            t = RdcuClLock(p->Host);
            continue;
        }
        break;
    }
    p->RunActive = FALSE;
    if (p->Closing)
        last = UcSessionEnd(p);
    RdcuClUnlock(p->Host, t);
    if (last)
        UcPortFree(p);
}

/* ---- completions ------------------------------------------------------------ */

/* The notifications whole in the joined packets, and the rest kept for the next
   packet. short_packet: the transfer that carried them ends here. Lock held. */
static void UcNotifyJoin(RDCUSR_PORT *p, const UCHAR *buf, ULONG len, BOOLEAN short_packet)
{
    AC_U16 state;
    ULONG off, i;

    if (p->Chip.Family != AC_FAM_CDC) {
        if (p->DrivenIo) {
            const RDCUSR_MODULE *m = RdcuSrModule(p->Chip.Family);
            if (!UcLive(p) || p->OpenPending)
                return;
            if (!p->TxChecking && !UcXferBusy(&p->Out) && !UcXferBusy(&p->In[0])) {
                p->IoGrant = m->IoReady(&p->Chip, buf, len);
                if (p->TxHeld && !p->TxFlow && p->IoGrant < 0)
                    p->IoGrant = 0;
                if (p->IoGrant < 0 && UcTxReady(p))
                    RdcuClWakeWork(p->Host);
            }
        }
        off = 0;
        for (;;) {
            int result = AcChipNotify(&p->Chip, buf, len, &off, &state);
            if (!result)
                break;
            if (result == AC_NOTIFY_POLL) {
                if (UcLive(p)) {
                    p->PollDue = TRUE;
                    RdcuClWakeWork(p->Host);
                }
            } else
                UcOweState(p, state);
        }
        return;
    }
    if (len > UC_NOTE_JOIN - p->NoteLen)
        p->NoteLen = 0;                 /* longer than any notification read here */
    UcCopy(p->Note + p->NoteLen, buf, len);
    p->NoteLen += len;
    while (p->NoteLen >= 8) {
        ULONG need = 8 + ((ULONG)p->Note[6] | ((ULONG)p->Note[7] << 8));
        if (p->Note[0] != 0xA1 || need > UC_NOTE_JOIN) {
            p->NoteLen = 0;             /* not a notification */
            return;
        }
        if (p->NoteLen < need)
            break;
        off = 0;
        if (AcChipNotify(&p->Chip, p->Note, need, &off, &state))
            UcOweState(p, state);
        p->NoteLen -= need;
        for (i = 0; i < p->NoteLen; i++)
            p->Note[i] = p->Note[need + i];
    }
    if (short_packet)
        p->NoteLen = 0;                 /* cut short by the device */
}

static void UcComplete(RDCUCL_XFER *xfer)
{
    UC_XFER *x = (UC_XFER *)xfer->Context;
    RDCUSR_PORT *p = x->Port;
    RDCUCL_STATUS st = xfer->Status;
    BOOLEAN ok = (BOOLEAN)(st == RDCUCL_OK), quiet;
    RDCUCL_TOKEN t = RdcuClLock(p->Host);

    quiet = (BOOLEAN)(st == RDCUCL_E_CANCELLED || p->Gone || p->Suspended);
    x->Busy = 0;
    if (st == RDCUCL_E_KEPT) {
        x->Kept = 1;
        p->KeepMem = TRUE;
        quiet = TRUE;
    }
    if (st == RDCUCL_E_GONE) {
        p->Gone = TRUE;
        quiet = TRUE;
    }
    switch (x->Kind) {
    case UC_X_IN:
        if (ok) {
            x->Length = xfer->Actual > p->RxSize ? p->RxSize : xfer->Actual;
            x->PacketCount = x->PacketAt = 0;
            if (x->Gen != p->RxGen) {
                /* From before a suspend or an open: its status is stale and
                   must not reach the chip's state either. */
                x->Length = AcChipStrip(&p->Chip, x->Buffer, x->Length);
            } else if (p->RxPacket != NULL) {
                ULONG off;
                for (off = 0; off < x->Length; off += p->Chip.InMax) {
                    ULONG at, n = x->Length - off;

                    if (n > p->Chip.InMax)
                        n = p->Chip.InMax;
                    /* Fintek frames each character, but a malformed USB
                       packet with an unpaired byte is dropped in full. */
                    if (p->Chip.Family == AC_FAM_FINTEK && (n & 1))
                        continue;
                    for (at = 0; at < n; at += p->RxPacketStride) {
                        int ns;
                        ULONG span = n - at;
                        PUCHAR slot = x->Buffer + x->PacketCount * p->RxPacketStride;
                        PUCHAR source = x->Buffer + off + at;
                        UC_RX_PACKET *packet = &x->Packets[x->PacketCount++];

                        if (span > p->RxPacketStride)
                            span = p->RxPacketStride;
                        if (slot != source) {
                            slot[0] = source[0];
                            slot[1] = source[1];
                        }
                        packet->Bytes = (AC_U16)AcChipRx(&p->Chip, slot, span, &packet->State, &ns, 1);
                        packet->HasState = (BOOLEAN)(ns != 0);
                        packet->Reported = FALSE;
                        if (ns) {
                            p->AwaitStatus = FALSE;
                            UcOweState(p, packet->State);
                        }
                    }
                }
                if (!x->PacketCount)
                    x->Length = 0;
            } else {
                AC_U16 states[UC_STATES];
                int ns, k;
                x->Length = AcChipRx(&p->Chip, x->Buffer, x->Length, states, &ns, UC_STATES);
                if (ns)
                    p->AwaitStatus = FALSE;
                for (k = 0; k < ns; k++)
                    UcOweState(p, states[k]);
            }
            if (p->Chip.RxPoll) {
                p->Chip.RxPoll = 0;
                if (UcLive(p)) {
                    p->PollDue = TRUE;
                    RdcuClWakeWork(p->Host);
                }
            }
            if (x->Length && p->Open && !p->Closing) {
                x->Offset = 0;
                x->Filtered = 0;
                x->Held = 1;
                p->RxOrder[(p->RxHead + p->RxCount) % UC_IN_MAX] = x->Index;
                p->RxCount++;
            }
            p->RxResets = 0;
        } else if (!quiet) {
            UcRxHalt(p);
        }
        break;
    case UC_X_OUT:
        if (ok)
            p->TxResets = 0;
        else if (!quiet) {
            p->TxHalted = TRUE;
            RdcuClWakeWork(p->Host);
        }
        if (x->Internal) {
            if (p->PulseWaiting) {
                ULONG ms = ok && xfer->Actual == 1 ? p->PulseMs : 0;
                p->PulseAt = RdcuClClockMs() + ms;
                RdcuClTimerAt(p->Host, ms);
            }
        } else if (p->Open && !p->Closing && (!x->FlowByte || !p->TxStaged)) {
            p->DoneCount++;
            p->DoneSent += ok ? UcTxPayload(p, xfer->Actual) : 0;
        }
        break;
    default:
        if (ok) {
            p->NotifyResets = 0;
            UcNotifyJoin(p, x->Buffer, xfer->Actual > p->NotifySize ? p->NotifySize : xfer->Actual,
                         (BOOLEAN)(xfer->Actual < p->NotifySize));
        } else if (!quiet) {
            UcNotifyHalt(p);
        }
        break;
    }
    if (p->ClosesLeft || (x->Kind == UC_X_OUT && p->OpCount) ||
        (p->DrivenIo && x->Kind == UC_X_IN && p->OpCount))
        RdcuClWakeWork(p->Host);
    RdcuClUnlock(p->Host, t);
    UcRun(p);
    UcPump(p);
}

/* ---- the queue of operations (Work) ----------------------------------------- */

/* Runs one step of the operation at the head, or of a restore. TRUE: look
   again. Lock not held; work. */
static BOOLEAN UcStep(RDCUSR_PORT *p)
{
    UCIF_OP ro;
    AC_SETUP s;
    AC_U16 state = 0;
    UCHAR setup[8], breakLine[7];
    const UCHAR *data;
    ULONG bytes = 0, step;
    RDCUCL_STATUS st;
    int r;
    RDCUCL_TOKEN t;

    UcZero(&s, sizeof(s));
    t = RdcuClLock(p->Host);
    /* Control operations also run after a close (the DTR drop and the close),
       one control transfer at a time. */
    if (p->Suspended || p->Gone)
        goto none;
    /* The drain gates the next shared control sequence. A close can
       request it while the worker is between a register read and write. */
    if (p->DrainingOut && (p->OpStep == 0 || !(p->Func.Flags & AC_F_SHARED_NOTIFY))) {
        if (UcXferBusy(&p->Out)) {
            if ((LONG)(RdcuClClockMs() - p->DrainAt) < 0)
                goto none;
            if (p->Out.Going) {
                p->Out.CancelOwed = 1;
                goto none;
            }
            p->DrainingOut = FALSE;
            RdcuClUnlock(p->Host, t);
            RdcuClXferCancel(&p->Out.X);
            return TRUE;
        }
        p->DrainingOut = FALSE;
    }
    if (p->PulseWaiting && !p->ResendPending) {
        if ((LONG)(RdcuClClockMs() - p->PulseAt) < 0)
            goto none;
        if (UcXferBusy(&p->Out)) {
            /* Keep the slow coding until the NUL can no longer reach the wire. */
            if (p->PulseCancelling)
                goto none;
            p->PulseCancelling = TRUE;
            if (p->Out.Going) {
                p->Out.CancelOwed = 1;
                goto none;
            }
            RdcuClUnlock(p->Host, t);
            RdcuClXferCancel(&p->Out.X);
            return TRUE;
        }
        p->PulseWaiting = FALSE;
    }
    if (p->ResendPending) {
        /* The line state again, before the queue, so that operations queued
           while asleep are newer and win. An operation half done when the
           device slept starts again. */
        p->ResendPending = FALSE;
        p->RxFlowActive = p->RxFlowValue = p->RxFlowRetry = FALSE;
        p->PulseWaiting = FALSE;
        if (p->Open && !p->Closing) {
            p->RestoreGen = p->OpenGen;
            p->RestoreMask |= UC_RS_OPEN | (p->HaveLine ? UC_RS_LINE : 0) |
                              (p->HaveFlow ? UC_RS_FLOW : 0) | (p->HaveControl ? UC_RS_CONTROL : 0) |
                              (p->SentBreak.Value ? UC_RS_BREAK : 0);
            p->RestoreMask |= p->CurRestore;
            p->CurRestore = 0;
        }
        p->OpStep = 0;
        p->CtlOk = TRUE;
        p->Chip.Stalled = 0;
        p->CtlLen = 0;
    }
    if ((p->PollDue || p->PollReasons) && p->OpCount == 0 && UcLive(p)) {
        ULONG poll = AC_OP_POLL;
        if (!p->PollDue && p->PollReasons == AC_POLL_MSR)
            poll = AC_OP_POLL_MSR;
        else if (!p->PollDue && p->PollReasons == AC_POLL_LSR)
            poll = AC_OP_POLL_LSR;
        p->PollDue = FALSE;
        p->PollReasons = 0;
        (void)UcAddOp(p, poll, p->OpenGen, NULL, UC_OPS);
    }
    if (p->CurRestore == 0 && p->OpStep == 0 && p->RestoreMask) {
        p->CurRestore = p->RestoreMask & (~p->RestoreMask + 1);     /* the lowest */
        p->RestoreMask &= ~p->CurRestore;
    }
    if (p->RxFlowActive) {
        UcZero(&ro, sizeof(ro));
        ro.Op = AC_OP_RX_FLOW;
        ro.Value = p->RxFlowTarget;
    } else if (p->CurRestore) {
        UcZero(&ro, sizeof(ro));
        if (p->CurRestore == UC_RS_OPEN) { ro.Op = AC_OP_OPEN; ro.Value = p->RestoreGen; }
        else if (p->CurRestore == UC_RS_LINE) ro = p->SentLine;
        else if (p->CurRestore == UC_RS_FLOW) ro = p->SentFlow;
        else if (p->CurRestore == UC_RS_CONTROL) ro = p->SentControl;
        else ro = p->SentBreak;
    } else if (p->OpCount) {
        ro = p->Ops[p->OpHead];
        if ((ro.Op & UCOP_F_CLOSING) && !p->ClosesLeft)
            goto none;
        ro.Op &= ~UCOP_F_CLOSING;
    } else if (p->SoftRts && UcLive(p) &&
               (p->RxFlowRetry || p->RxFull != p->RxFlowValue)) {
        if (p->RxFlowRetry && (LONG)(RdcuClClockMs() - p->RxFlowRetryAt) < 0)
            goto none;
        p->RxFlowActive = TRUE;
        p->RxFlowTarget = p->RxFull;
        UcZero(&ro, sizeof(ro));
        ro.Op = AC_OP_RX_FLOW;
        ro.Value = p->RxFlowTarget;
    } else {
        goto none;
    }

    if (p->DrivenIo) {
        if (UcLive(p) && (UcXferBusy(&p->Out) || UcXferBusy(&p->In[0])))
            goto none;
        if (ro.Op != AC_OP_POLL && p->IoGrant < 0)
            p->IoGrant = 0;
    }
    step = p->OpStep;
    data = ro.Data;
    if (ro.Op == UCOP_BREAK && UcSimulatesBreak(p)) {
        if (ro.Value && step == 0 && UcLive(p) && (UcXferBusy(&p->Out) || p->Pulling))
            goto none;
        if (p->HaveLine)
            data = p->SentLine.Data;
        else {
            AcEncodeLineCoding(9600, 0, 0, 8, breakLine);
            data = breakLine;
        }
    }
    if (ro.Op == UCOP_BREAK && UcSimulatesBreak(p) && step == 0 && !UcLive(p))
        r = AC_STEP_DONE;
    else if (ro.Op == AC_OP_OPEN && p->CurRestore == UC_RS_OPEN && p->Chip.Family == AC_FAM_CDC)
        r = AC_STEP_DONE;               /* same session, so opening must not end its break */
    else if ((ro.Op == AC_OP_POLL || ro.Op == AC_OP_POLL_MSR || ro.Op == AC_OP_POLL_LSR) &&
        (ro.Value != p->OpenGen || (p->OpStep == 0 && (!p->Open || p->Closing))))
        r = AC_STEP_DONE;               /* a previous session's poll: no status */
    else
        r = AcChipStep(&p->Chip, ro.Op, ro.Value, data, &step, p->CtlOk, p->CtlData, p->CtlLen,
                       &s, &state);
    if (r & AC_STEP_FAIL) {
        UC_XFER *list[UC_ALL_XFERS];
        ULONG n;
        p->Gone = p->GoneOwed = TRUE;
        n = UcCollectBusy(p, list, TRUE);
        RdcuClUnlock(p->Host, t);
        UcCancelList(list, n);
        return FALSE;
    }
    if (p->DrivenIo && ro.Op == AC_OP_POLL && step == 1 && p->IoGrant < 0 &&
        p->CtlOk && RdcuSrModule(p->Chip.Family)->IoReady(&p->Chip, p->CtlData, p->CtlLen) >= 0)
        p->IoGrant = 0;
    if ((r & AC_STEP_STATE) && UcLive(p))
        UcOweState(p, state);
    if (r & AC_STEP_TX_ZERO) {
        p->OpStep = step + 1;
        if (!p->Out.Kept && p->OutPipe != NULL) {
            p->Out.Buffer[0] = 0;
            UcGo(p, &p->Out, p->OutPipe, 1, 0);
            p->Out.Internal = 1;
            p->PulseWaiting = TRUE;
            p->PulseCancelling = FALSE;
            p->PulseMs = s.Value;
            p->PulseAt = RdcuClClockMs() + UC_CONTROL_MS;
            RdcuClTimerAt(p->Host, UC_CONTROL_MS);
            RdcuClUnlock(p->Host, t);
            (void)UcSubmit(p, &p->Out);
            return TRUE;
        }
        RdcuClUnlock(p->Host, t);
        return TRUE;
    }
    if (r & AC_STEP_SEND) {
        p->OpStep = step;
        if ((s.Type & 0x80) && s.Length > sizeof(p->CtlData))
            s.Length = sizeof(p->CtlData);
        if (!(s.Type & 0x80) && s.Length > AC_SETUP_MAX)
            s.Length = AC_SETUP_MAX;
        UcCopy(p->CtlData, s.Data, AC_SETUP_MAX);
        p->CtlLen = 0;
        p->CtlBusy = TRUE;
        RdcuClUnlock(p->Host, t);
        setup[0] = s.Type;
        setup[1] = s.Request;
        setup[2] = (UCHAR)s.Value;
        setup[3] = (UCHAR)(s.Value >> 8);
        setup[4] = (UCHAR)s.Index;
        setup[5] = (UCHAR)(s.Index >> 8);
        setup[6] = (UCHAR)s.Length;
        setup[7] = (UCHAR)(s.Length >> 8);
        st = RdcuClDevControl(p->Inst->Dev, setup, s.Length ? p->CtlData : NULL, s.Length,
                              UC_CONTROL_MS, &bytes);
        t = RdcuClLock(p->Host);
        p->CtlBusy = FALSE;
        if (st == RDCUCL_E_GONE)
            p->Gone = TRUE;
        p->CtlOk = (BOOLEAN)(st == RDCUCL_OK);
        p->Chip.Stalled = (AC_U8)(st == RDCUCL_E_STALL);
        p->CtlLen = (st == RDCUCL_OK && (s.Type & 0x80)) ? bytes : 0;
        if (p->CtlLen > sizeof(p->CtlData))
            p->CtlLen = sizeof(p->CtlData);
        p->OpStep++;
        RdcuClUnlock(p->Host, t);
        return TRUE;
    }
    /* A chip's bulk transfers start once this session's opens have all run,
       its own and a resume's, not an older one's still in the queue. */
    if (ro.Op == AC_OP_OPEN && ro.Value == p->OpenGen && p->OpensLeft) {
        if (p->CurRestore == UC_RS_OPEN)
            p->RestoreOpenOwed = FALSE;
        if (--p->OpensLeft == 0)
            p->OpenPending = FALSE;
    }
    if (p->RxFlowActive) {
        p->RxFlowActive = FALSE;
        p->RxFlowRetry = (BOOLEAN)!p->CtlOk;
        if (p->RxFlowRetry) {
            p->RxFlowRetryAt = RdcuClClockMs() + UC_POLL_MS;
            RdcuClTimerAt(p->Host, UC_POLL_MS);
        } else {
            p->RxFlowValue = p->RxFlowTarget;
        }
    } else if (p->CurRestore) {
        p->CurRestore = 0;
    } else {
        /* Remembered for a resume if its last transfer worked. */
        if (p->CtlOk || p->OpStep == 0) {
            if (ro.Op == UCOP_LINE_CODING) { p->SentLine = ro; p->HaveLine = TRUE; }
            if (ro.Op == UCOP_CONTROL) { p->SentControl = ro; p->HaveControl = TRUE; }
            if (ro.Op == UCOP_FLOW) { p->SentFlow = ro; p->HaveFlow = TRUE; }
            if (ro.Op == UCOP_BREAK && !UcSimulatesBreak(p)) {
                p->SentBreak = ro;
                if (p->Chip.Family == AC_FAM_CDC && (AC_U16)ro.Value != 0xFFFF)
                    p->SentBreak.Value = 0;
            }
        }
        if (ro.Op == AC_OP_CLOSE && p->ClosesLeft)
            p->ClosesLeft--;
        p->OpHead = (p->OpHead + 1) % UC_OPS;
        p->OpCount--;
        if (p->Open && !p->Closing)
            UcOweSettings(p, UC_OPS - UC_OPS_RESERVED);
    }
    p->OpStep = 0;
    p->CtlOk = TRUE;
    p->Chip.Stalled = 0;
    p->CtlLen = 0;
    p->TxWant = TRUE;                   /* a finished operation may end a hold */
    RdcuClUnlock(p->Host, t);
    return TRUE;

none:
    RdcuClUnlock(p->Host, t);
    return FALSE;
}

/* The pipe resets owed, up to UC_RESET_TRIES each, then the pipe left halted
   and the session told. RdcuClPipeReset ends what is on the pipe first. */
static void UcResets(RDCUSR_PORT *p)
{
    RDCUCL_PIPE *rx = NULL, *tx = NULL, *notify = NULL;
    RDCUCL_STATUS rs = RDCUCL_OK, ts = RDCUCL_OK, ns = RDCUCL_OK;
    BOOLEAN again = FALSE;
    RDCUCL_TOKEN t = RdcuClLock(p->Host);
    ULONG gen = p->OpenGen;

    if (!p->Suspended && !p->Gone && p->Open && !p->Closing) {
        if (p->RxHalted && p->RxResets < UC_RESET_TRIES) rx = p->InPipe;
        if (p->TxHalted && p->TxResets < UC_RESET_TRIES) tx = p->OutPipe;
        if (p->NotifyHalted && p->NotifyResets < UC_RESET_TRIES) notify = p->NotifyPipe;
    }
    if (rx == NULL && tx == NULL && notify == NULL) {
        RdcuClUnlock(p->Host, t);
        return;
    }
    /* ResetBegin waits for calls that still hold pipe handles. */
    p->Goings++;
    RdcuClUnlock(p->Host, t);
    if (rx != NULL) rs = RdcuClPipeReset(rx);
    if (tx != NULL) ts = RdcuClPipeReset(tx);
    if (notify != NULL) ns = RdcuClPipeReset(notify);
    t = RdcuClLock(p->Host);
    p->Goings--;
    if (p->Suspended || p->Gone || !p->Open || p->Closing || gen != p->OpenGen) {
        RdcuClUnlock(p->Host, t);
        return;
    }
    if (rx != NULL) {
        p->RxResets++;
        if (rs == RDCUCL_E_KEPT) p->RxResets = UC_RESET_TRIES;
        if (rs == RDCUCL_OK) p->RxHalted = FALSE;
        else if (p->RxResets >= UC_RESET_TRIES) UcOweOverrun(p);
        else again = TRUE;
    }
    if (tx != NULL) {
        p->TxResets++;
        if (ts == RDCUCL_E_KEPT) p->TxResets = UC_RESET_TRIES;
        if (ts == RDCUCL_OK) p->TxHalted = FALSE;
        else if (p->TxResets >= UC_RESET_TRIES) p->DoneCount++;
        else again = TRUE;
        p->TxWant = TRUE;
    }
    if (notify != NULL) {
        p->NotifyResets++;
        if (ns == RDCUCL_E_KEPT) p->NotifyResets = UC_RESET_TRIES;
        if (ns == RDCUCL_OK) p->NotifyHalted = FALSE;
        else if (p->NotifyResets >= UC_RESET_TRIES) UcOweOverrun(p);
        else again = TRUE;
    }
    if (again)
        RdcuClWakeWork(p->Host);
    RdcuClUnlock(p->Host, t);
}

/* A staged packet stays owned by the engine until the device admits it.
   Work context. A fresh interrupt, rather than a tight retry, follows a denial. */
static void UcAdmitTx(RDCUSR_PORT *p)
{
    const RDCUSR_MODULE *m;
    AC_SETUP s;
    UCHAR setup[8], reply[AC_SETUP_MAX];
    ULONG bytes = 0, epoch, count;
    BOOLEAN flow;
    RDCUCL_STATUS st;
    RDCUCL_TOKEN t = RdcuClLock(p->Host);

    if (!p->DrivenIo || !UcTxReady(p) || p->IoGrant >= 0 || !UcLive(p) ||
        p->OpenPending || p->TxHalted || p->Pulling || UcConfigPending(p) ||
        UcXferBusy(&p->Notify) || UcXferBusy(&p->In[0]) || UcXferBusy(&p->Out)) {
        RdcuClUnlock(p->Host, t);
        return;
    }
    m = RdcuSrModule(p->Chip.Family);
    flow = p->TxFlow;
    count = flow ? 1 : p->TxStaged;
    m->TxCheck(&s, count, NULL, 0);
    epoch = p->TxEpoch;
    p->IoGrant = 0;
    p->TxChecking = TRUE;
    RdcuClUnlock(p->Host, t);
    setup[0] = s.Type;
    setup[1] = s.Request;
    setup[2] = (UCHAR)s.Value;
    setup[3] = (UCHAR)(s.Value >> 8);
    setup[4] = (UCHAR)s.Index;
    setup[5] = (UCHAR)(s.Index >> 8);
    setup[6] = (UCHAR)s.Length;
    setup[7] = 0;
    st = RdcuClDevControl(p->Inst->Dev, setup, reply, s.Length, UC_CONTROL_MS, &bytes);

    t = RdcuClLock(p->Host);
    p->TxChecking = FALSE;
    if (st == RDCUCL_E_GONE)
        p->Gone = TRUE;
    if (st == RDCUCL_OK && m->TxCheck(&s, count, reply, bytes) &&
        UcLive(p) && epoch == p->TxEpoch && (flow || !p->TxHeld) && !UcConfigPending(p)) {
        if (flow) {
            UcGo(p, &p->Out, p->OutPipe, 1, 0);
            p->TxFlowWire = p->TxFlowByte;
            p->Out.X.Buffer = &p->TxFlowWire;
            p->Out.FlowByte = 1;
            p->TxFlow = FALSE;
        } else {
            UcGo(p, &p->Out, p->OutPipe, UcTxFrame(p, count), 0);
            p->TxStaged = 0;
        }
        RdcuClUnlock(p->Host, t);
        (void)UcSubmit(p, &p->Out);
        return;
    }
    RdcuClUnlock(p->Host, t);
}

void UcPortWork(RDCUSR_PORT *p)
{
    UcResets(p);
    while (UcStep(p)) {
        if ((p->Func.Flags & AC_F_SHARED_NOTIFY) && p->OpStep == 0) {
            RdcuClWakeWork(p->Host);
            break;
        }
    }
    UcAdmitTx(p);
    UcRun(p);
    UcPump(p);
}

void UcPortTick(RDCUSR_PORT *p)
{
    RDCUCL_TOKEN t = RdcuClLock(p->Host);
    BOOLEAN due = (BOOLEAN)(p->PollArmed && (LONG)(RdcuClClockMs() - p->PollAt) >= 0);

    if (p->DrainingOut) {
        LONG left = (LONG)(p->DrainAt - RdcuClClockMs());
        if (left > 0)
            RdcuClTimerAt(p->Host, (ULONG)left);
        else
            RdcuClWakeWork(p->Host);
    }
    if (p->PulseWaiting && (!p->PulseCancelling || !p->Out.Busy)) {
        LONG left = (LONG)(p->PulseAt - RdcuClClockMs());
        if (left > 0)
            RdcuClTimerAt(p->Host, (ULONG)left);
        else
            RdcuClWakeWork(p->Host);
    }
    if (p->RxFlowRetry && UcLive(p)) {
        LONG left = (LONG)(p->RxFlowRetryAt - RdcuClClockMs());
        if (left > 0)
            RdcuClTimerAt(p->Host, (ULONG)left);
        else
            RdcuClWakeWork(p->Host);
    }
    if (p->PollArmed && !due)
        RdcuClTimerAt(p->Host, p->PollAt - RdcuClClockMs());    /* another port's run: ours is later */
    if (due) {
        p->PollArmed = FALSE;
        if (UcLive(p)) {
            if (AcChipPolls(&p->Chip)) {
                p->PollDue = TRUE;
                RdcuClWakeWork(p->Host);
            } else if (p->AwaitStatus && !p->OpenPending && p->StatusTicks++ >= UC_STATUS_TICKS) {
                /* No status report since the opens ran (a chip sends one within
                   its latency timer): bulk OUT goes on the CTS last known
                   rather than never. */
                p->AwaitStatus = FALSE;
                p->TxWant = TRUE;
            }
            UcArmPoll(p);
        }
    }
    RdcuClUnlock(p->Host, t);
    UcRun(p);                           /* what a kick asked, as well */
    UcPump(p);
}

/* ---- the upper edge ----------------------------------------------------------- */

/* An entry begins: FALSE when the port has been let go. Detach waits for it.
   The host calls Detach only once every entry it let begin has returned, and
   lets none begin until Detach has returned but from inside a callback of the
   core (record 0013, section 16.2; question 375), so an entry that reaches
   the lock while Detach runs is a callback's, on a thread the core's run
   holds; Dead is read again under the lock for it. One that begins after
   Detach has returned sees Dead set before it. */
static BOOLEAN UcEnter(RDCUSR_PORT *p, RDCUCL_TOKEN *t)
{
    if (p == NULL || p->Dead)
        return FALSE;
    *t = RdcuClLock(p->Host);
    if (p->Dead) {
        RdcuClUnlock(p->Host, *t);
        return FALSE;
    }
    p->Calls++;
    return TRUE;
}

/* Lock held, let go here. */
static void UcLeave(RDCUSR_PORT *p, RDCUCL_TOKEN t)
{
    p->Calls--;
    RdcuClUnlock(p->Host, t);
}

long RdcuSrOpen(RDCUSR_PORT *p, const UCIF_CALLBACKS *cb)
{
    RDCUCL_TOKEN t;
    ULONG i;
    long rc = RDCUSR_E_BUSY;

    if (cb == NULL || cb->Size < sizeof(UCIF_CALLBACKS) || !cb->RxData || !cb->TxPull ||
        !cb->TxDone || !cb->SerialState || !cb->Gone)
        return RDCUCL_E_PARAM;
    if (!UcEnter(p, &t))
        return RDCUCL_E_GONE;
    if (p->Gone) {
        rc = RDCUCL_E_GONE;
    } else if (!p->Open && !p->RunActive && p->ClosesLeft == 0 && !UcDataBusy(p) &&
               (!(p->Func.Flags & AC_F_SHARED_NOTIFY) ||
                (!p->Inst->SharedClosing && !p->Suspended)) &&
               p->OpCount + 1 + UC_OPS_RESERVED <= UC_OPS) {
        p->Cb = *cb;
        p->FlowPull = p->DrivenIo && cb->Size >= sizeof(UCIF_FLOW_TX) ?
                      ((const UCIF_FLOW_TX *)cb)->FlowPull : NULL;
        p->FlowRequeue = p->FlowPull != NULL && cb->Size >= sizeof(UCIF_FLOW_REQUEUE) ?
                         ((const UCIF_FLOW_REQUEUE *)cb)->FlowRequeue : NULL;
        p->RxFilter = cb->Size >= sizeof(UCIF_FILTERED_RX) ?
                      ((const UCIF_FILTERED_RX *)cb)->Filter : NULL;
        p->RxPacket = p->RxPacketStride && cb->Size >= sizeof(UCIF_PACKET_RX) ?
                      ((const UCIF_PACKET_RX *)cb)->Packet : NULL;
        p->RxFilterPacket = p->RxPacket != NULL ? ((const UCIF_PACKET_RX *)cb)->FilterPacket : NULL;
        p->Open = TRUE;
        p->Closing = FALSE;
        p->Refs++;
        UcForget(p);
        p->RxHalted = p->TxHalted = p->NotifyHalted = FALSE;
        p->RxResets = p->TxResets = p->NotifyResets = 0;
        p->NoteLen = 0;
        p->HaveLine = p->HaveControl = p->HaveFlow = FALSE;
        p->SentBreak.Value = 0;
        p->DrainingOut = p->PulseWaiting = FALSE;
        p->ResendPending = FALSE;
        AcDefaultDcb(&p->Dcb, 0);
        p->RawBaud = FALSE;
        p->LineKnown = p->LineDirty = p->CtlKnown = p->CtlDirty = FALSE;
        p->WireDtr = p->WireRts = 0;
        p->RxFlowValue = p->RxFlowRetry = p->TxHeld = FALSE;
        p->TxFlowSerial = 0;
        p->WantFlow = p->HwFlow = 0;
        /* After what the previous session left, and before this one's line
           coding. A chip's bulk transfers wait for both. */
        p->OpenGen++;
        (void)UcAddOp(p, AC_OP_OPEN, p->OpenGen, NULL, UC_OPS);
        p->OpensLeft = 1;
        p->RestoreOpenOwed = FALSE;
        p->RxGen++;
        p->OpenPending = (BOOLEAN)(p->Chip.Family != AC_FAM_CDC);
        p->AwaitStatus = (BOOLEAN)(p->Chip.Family == AC_FAM_FTDI);
        p->StatusTicks = 0;
        p->RestoreMask = 0;
        p->TxWant = TRUE;
        if (AcChipResetsPipes(&p->Chip) || (p->Quirks & AC_Q_CLEAR_HALT))
            p->RxHalted = p->TxHalted = TRUE;
        for (i = 0; i < p->RxTransfers; i++)
            p->In[i].Drop = 0;
        UcArmPoll(p);
        RdcuClWakeWork(p->Host);
        rc = RDCUCL_OK;
    }
    if (rc == RDCUCL_OK) {
        RdcuClUnlock(p->Host, t);
        UcPump(p);                      /* CDC-ACM reads at once; a chip's wait for its open */
        t = RdcuClLock(p->Host);
    }
    UcLeave(p, t);
    return rc;
}

/* The current wire framing bounds how long the bytes already handed down
   take to transmit. Half bits account for the 1.5-stop-bit format. Lock held. */
static ULONG UcDrainMs(RDCUSR_PORT *p)
{
    AC_LC lc;
    ULONG rate, halfBits, scaled, ms;

    if (p->HaveLine) {
        Lc(p->SentLine.Data, &lc);
    } else {
        lc.Rate = 9600;
        lc.Bits = 8;
        lc.Stop = lc.Parity = 0;
    }
    rate = AcChipRate(&p->Chip, lc.Rate);
    if (rate == 0)
        return UC_DRAIN_MS;
    halfBits = 2UL * (1 + lc.Bits + (lc.Parity != 0)) + 2 + lc.Stop;
    scaled = UcTxPayload(p, p->Out.X.Length) * halfBits * 500;
    ms = scaled / rate + (scaled % rate != 0);
    return ms > UC_DRAIN_MS ? UC_DRAIN_MS : ms;
}

long RdcuSrClose(RDCUSR_PORT *p, unsigned long run)
{
    UC_XFER *list[UC_ALL_XFERS];
    RDCUCL_TOKEN t;
    ULONG n;
    BOOLEAN mine, last = FALSE;

    if (p == NULL || run == RDCUSR_RUN_DEFERRED)
        return RDCUCL_E_PARAM;
    if (!UcEnter(p, &t)) {
        /* Detach has let the port go: nothing to send or wait for. */
        if (!p->Open)
            return RDCUCL_E_PARAM;
        if (UcSessionEnd(p))
            UcPortFree(p);
        return RDCUCL_OK;
    }
    if (!p->Open || p->Closing) {
        UcLeave(p, t);
        return RDCUCL_E_PARAM;
    }
    mine = (BOOLEAN)(run != RDCUSR_RUN_NONE && p->RunActive && run == p->Run);
    p->Closing = TRUE;
    if (p->Func.Flags & AC_F_SHARED_NOTIFY) {
        RDCUCL_INST *inst = p->Inst;
        ULONG i;
        for (i = 0; i < inst->NumPorts; i++)
            if (UcLive(inst->Ports[i]))
                break;
        if (i == inst->NumPorts) {
            inst->SharedGeneration++;
            inst->SharedRetire = TRUE;
            inst->SharedClosing = TRUE;
            RdcuClWakeWork(p->Host);
        }
    }
    p->GoneOwed = FALSE;                /* a close wins over a Gone not yet begun */
    UcCancelPoll(p);
    p->RestoreMask = 0;                 /* a closed port needs no restore */
    if (!mine && !p->Gone && !p->Suspended && !p->Out.Internal && UcXferBusy(&p->Out)) {
        ULONG ms = UcDrainMs(p);
        p->DrainingOut = TRUE;
        p->DrainAt = RdcuClClockMs() + ms;
        RdcuClTimerAt(p->Host, ms);
    }
    if (!p->Gone) {
        /* What a full queue held back, the drop of both lines, then the chip's
           close, which drops them again: the places are kept for them. */
        UcOweSettings(p, UC_OPS - 3);
        p->LineDirty = p->CtlDirty = FALSE;
        p->HwFlow = p->WantFlow;
        (void)UcAddOp(p, UCOP_CONTROL, 0, NULL, UC_OPS - 2);
        if (UcAddOp(p, AC_OP_CLOSE, 0, NULL, UC_OPS - 1))
            p->ClosesLeft++;
        RdcuClWakeWork(p->Host);
    }
    UcForget(p);
    n = UcCollectBusy(p, list, (BOOLEAN)(!p->DrainingOut && !p->PulseWaiting));
    if (!p->RunActive)
        last = UcSessionEnd(p);
    RdcuClUnlock(p->Host, t);
    UcCancelList(list, n);
    t = RdcuClLock(p->Host);
    while (!mine && p->Closing && p->RunActive) {
        RdcuClUnlock(p->Host, t);
        if (RdcuClSleep(p->Host, 1) == RDCUCL_WAIT_CANCELLED)
            RdcuClStall(50);            /* the instance is being detached: its waits are over */
        t = RdcuClLock(p->Host);
    }
    UcLeave(p, t);
    if (last)
        UcPortFree(p);
    return RDCUCL_OK;
}

static long UcKick(RDCUSR_PORT *p, unsigned long flags, BOOLEAN ordered, ULONG serial)
{
    UC_XFER *list[UC_ALL_XFERS];
    ULONG n = 0, i;
    RDCUCL_TOKEN t;

    if (!UcEnter(p, &t))
        return RDCUCL_E_GONE;
    if (p->Gone || !p->Open || p->Closing) {
        long rc = p->Gone ? RDCUCL_E_GONE : RDCUCL_E_PARAM;
        UcLeave(p, t);
        return rc;
    }
    if (ordered && (flags & (UCK_TX_HOLD | UCK_TX_RESUME))) {
        if ((LONG)(serial - p->TxFlowSerial) <= 0)
            flags &= ~(UCK_TX_HOLD | UCK_TX_RESUME);
        else
            p->TxFlowSerial = serial;
    }
    if (flags & UCK_TX_HOLD) {
        p->TxHeld = TRUE;
        if (p->IoGrant < 0 && !p->TxFlow)
            p->IoGrant = 0;
    }
    /* A hold followed by a release during the control wait still
       invalidates the reply, even if the release was published first. */
    if (p->TxChecking && (flags & (UCK_TX_HOLD | UCK_TX_RESUME)))
        p->TxEpoch++;
    if (flags & UCK_TX_RESUME)
        p->TxHeld = FALSE;
    if (flags & (UCK_TX | UCK_TX_RESUME))
        p->TxWant = TRUE;
    if (flags & UCK_RX) {
        p->RxFull = FALSE;
        p->RxKicks++;
    }
    if (p->SoftRts && (flags & (UCK_RX | UCK_PURGE_RX)))
        RdcuClWakeWork(p->Host);
    if (flags & UCK_PURGE_RX) {
        for (i = 0; i < p->RxTransfers; i++) {
            if (&p->In[i] == p->RxInUse)
                p->In[i].Drop = 1;
            else
                p->In[i].Held = 0;
        }
        p->RxHead = p->RxCount = 0;
        p->RxFull = FALSE;
    }
    if (flags & UCK_PURGE_TX) {
        if (p->TxStaged)
            p->DoneCount++;
        p->TxStaged = 0;
        p->TxFlow = FALSE;
        p->TxEpoch++;
        UcCollect(&p->Out, list, &n);
    }
    RdcuClTimerAt(p->Host, 0);          /* the callbacks are the deferred entry's to make */
    RdcuClUnlock(p->Host, t);
    UcCancelList(list, n);
    t = RdcuClLock(p->Host);
    UcLeave(p, t);
    return RDCUCL_OK;
}

long RdcuSrKick(RDCUSR_PORT *p, unsigned long flags)
{
    return UcKick(p, flags, FALSE, 0);
}

long RdcuSrKickOrdered(RDCUSR_PORT *p, unsigned long flags, unsigned long serial)
{
    return UcKick(p, flags, TRUE, serial);
}

long RdcuSrControl(RDCUSR_PORT *p, const UCIF_OP *op)
{
    RDCUCL_TOKEN t;
    ULONG code, limit;
    AC_LC lc;
    long rc = RDCUSR_E_FULL;

    if (op == NULL)
        return RDCUCL_E_PARAM;
    code = op->Op & ~UCOP_F_CLOSING;
    if (code < UCOP_LINE_CODING || code > UCOP_FLOW)
        return RDCUCL_E_PARAM;
    Lc(op->Data, &lc);
    if (!UcEnter(p, &t))
        return RDCUCL_E_GONE;
    /* A close's flush may use the upper side's share of the places kept, the
       rest being the engine's own close's. */
    limit = UC_OPS - UC_OPS_RESERVED + ((op->Op & UCOP_F_CLOSING) ? UCIF_VXD_OPS : 0);
    if (p->Gone) {
        rc = RDCUCL_E_GONE;
    } else if (!p->Open || p->Closing) {
        rc = RDCUCL_E_PARAM;
    } else if (code == UCOP_BREAK && !(p->Caps & UCIF_CAP_BREAK)) {
        rc = RDCUCL_OK;                 /* not supported: accepted, not sent */
    } else if (code == UCOP_FLOW && !AcFlowSupported(p->Caps, op->Value)) {
        rc = RDCUCL_E_NOT_SUPPLIED;
    } else if (code == UCOP_LINE_CODING &&
               (rc = AcCheckLine(&p->Limits, lc.Rate, lc.Bits, lc.Parity, lc.Stop)) != 0) {
        /* Leave the stored settings intact if the bridge cannot use this framing. */
    } else if (!UcSettingsOwed(p) && UcAddOp(p, op->Op, op->Value, op->Data, limit)) {
        if (code == UCOP_LINE_CODING) {
            p->Dcb.BaudRate = lc.Rate;
            p->RawBaud = TRUE;
            p->Dcb.ByteSize = lc.Bits;
            p->Dcb.Parity = lc.Parity;
            p->Dcb.StopBits = lc.Stop;
            p->LineKnown = TRUE;
        }
        if (code == UCOP_CONTROL) {
            p->WireDtr = (AC_U8)(op->Value & 1);
            p->WireRts = (AC_U8)((op->Value >> 1) & 1);
            p->CtlKnown = TRUE;
        }
        if (code == UCOP_FLOW)
            p->WantFlow = p->HwFlow = op->Value;
        RdcuClWakeWork(p->Host);
        rc = RDCUCL_OK;
    } else {
        rc = RDCUSR_E_FULL;
    }
    UcLeave(p, t);
    return rc;
}

long RdcuSrSetState(RDCUSR_PORT *p, const struct AC_DCB *dcb, unsigned long mask)
{
    AC_DCB nd;
    AC_LINE was, now;
    RDCUCL_TOKEN t;
    long rc;

    if (dcb == NULL)
        return RDCUCL_E_PARAM;
    if (!UcEnter(p, &t))
        return RDCUCL_E_GONE;
    if (p->Gone || !p->Open || p->Closing) {
        rc = p->Gone ? RDCUCL_E_GONE : RDCUCL_E_PARAM;
        UcLeave(p, t);
        return rc;
    }
    nd = p->Dcb;
    rc = AcApplyDcb(&nd, dcb, mask);
    AcDcbToLine(&p->Dcb, &was);
    AcDcbToLine(&nd, &now);
    if (p->RawBaud) {
        was.Rate = p->Dcb.BaudRate;
        if (!(mask & AC_mBaudRate))
            now.Rate = nd.BaudRate;
    }
    if (rc == 0) {
        rc = AcCheckLine(&p->Limits, now.Rate, now.DataBits, now.Parity, now.StopBits);
    }
    if (rc == 0 && (mask & AC_mBitMask) && !AcFlowSupported(p->Caps, AcDcbFlow(&nd)))
        rc = RDCUCL_E_NOT_SUPPLIED;
    if (rc == 0) {
        p->Dcb = nd;
        if (mask & AC_mBaudRate)
            p->RawBaud = FALSE;
        if (!p->LineKnown || was.Rate != now.Rate || was.DataBits != now.DataBits ||
            was.Parity != now.Parity || was.StopBits != now.StopBits) {
            p->LineKnown = TRUE;
            p->LineDirty = TRUE;
        }
        if (mask & AC_mBitMask) {
            p->WantFlow = AcDcbFlow(&nd);
            if (!p->CtlKnown || now.Dtr != p->WireDtr || now.Rts != p->WireRts) {
                p->WireDtr = now.Dtr;
                p->WireRts = now.Rts;
                p->CtlKnown = TRUE;
                p->CtlDirty = TRUE;
            }
        }
        UcOweSettings(p, UC_OPS - UC_OPS_RESERVED);
        p->TxWant = TRUE;               /* XON, XOFF or CTS settings may release bulk OUT */
        RdcuClWakeWork(p->Host);
        RdcuClTimerAt(p->Host, 0);
    }
    UcLeave(p, t);
    return rc;
}

/* ---- lifetime ----------------------------------------------------------------- */

/* Whether each bulk IN request of a port is one endpoint packet. A full
   packet may be followed only by NAKs, and a longer request would then keep
   it from the reader. The FTDI ends every burst with a short packet: its
   latency timer sends the two status bytes alone. On NT the other bridges
   keep the long request (record 0013, section 21). The receive slots and the
   pipe's limit are sized by this rule too, so no slot is larger than the
   request made of it. */
static BOOLEAN UcRxOnePacket(int family)
{
    return (BOOLEAN)(family == AC_FAM_CDC || (family != AC_FAM_FTDI && !RdcuSrLongBridgeRx));
}

static void UcXferInit(RDCUSR_PORT *p, UC_XFER *x, UCHAR kind, UCHAR index, PUCHAR *at, ULONG size)
{
    x->Port = p;
    x->Kind = kind;
    x->Index = index;
    x->Buffer = *at;
    *at += size;
}

RDCUCL_STATUS UcPortCreate(RDCUCL_INST *inst, ULONG index, const AC_FUNC *f,
                           ULONG rx_transfers, ULONG rx_size, RDCUSR_PORT **out)
{
    RDCUSR_PORT *p;
    PUCHAR at;
    ULONG i, room, packetSlots = 0, packetStride = 0;
    const RDCUSR_MODULE *m = RdcuSrModule(inst->Family);
    UC_RX_PACKET *packets;

    *out = NULL;
    if (m != NULL && (m->IoReady != NULL || (m->PortFlags & AC_PORT_INTERRUPT_RX))) {
        rx_transfers = 1;
        rx_size = f->InMax;
    } else if (UcRxOnePacket(inst->Family)) {
        rx_size = f->InMax;
    }
    /* A bulk IN transfer is whole packets: the FTDI's framing is by them. */
    if (f->InMax)
        rx_size -= rx_size % f->InMax;
    if (rx_size == 0)
        rx_size = f->InMax;
    if (inst->Family == AC_FAM_FTDI)
        packetStride = f->InMax;
    else if (inst->Family == AC_FAM_FINTEK)
        packetStride = 2;
    if (packetStride)
        packetSlots = rx_size / packetStride;
    room = (sizeof(RDCUSR_PORT) + 15) & ~15UL;
    p = (RDCUSR_PORT *)RdcuClMemAlloc(room + rx_transfers * ((rx_size + 15) & ~15UL) + UC_OUT_SIZE +
                                      UC_NOTIFY_SIZE + rx_transfers * packetSlots * sizeof(*packets));
    if (p == NULL)
        return RDCUCL_E_NOMEM;
    p->Host = inst->Host;
    p->Inst = inst;
    p->Index = index;
    p->Func = *f;
    p->Quirks = inst->Quirks;
    p->Refs = 1;
    p->CtlOk = TRUE;
    p->RxTransfers = rx_transfers;
    p->RxSize = rx_size;
    p->RxPacketStride = packetStride;
    p->NotifySize = (f->NotifyMax && f->NotifyMax <= UC_NOTIFY_SIZE) ? f->NotifyMax : UC_NOTIFY_SIZE;
    at = (PUCHAR)p + room;
    for (i = 0; i < rx_transfers; i++)
        UcXferInit(p, &p->In[i], UC_X_IN, (UCHAR)i, &at, (rx_size + 15) & ~15UL);
    UcXferInit(p, &p->Out, UC_X_OUT, 0, &at, UC_OUT_SIZE);
    UcXferInit(p, &p->Notify, UC_X_NOTIFY, 0, &at, UC_NOTIFY_SIZE);
    packets = (UC_RX_PACKET *)at;
    for (i = 0; i < rx_transfers && packetSlots != 0; i++)
        p->In[i].Packets = packets + i * packetSlots;
    AcChipSetup(&p->Chip, inst->Family, inst->Info.Device, f->CommIf, f->InMax);
    if (f->UartSelector != 0)
        p->Chip.Channel = f->UartSelector;
    if (m != NULL && m->TxFrame != NULL)
        p->TxHeaderSize = m->TxFrame(&p->Chip, NULL, 0);
    p->DrivenIo = (BOOLEAN)(m != NULL && m->IoReady != NULL && m->TxCheck != NULL);
    p->SoftRts = (BOOLEAN)(m != NULL && (m->PortFlags & AC_PORT_SOFT_RTS) != 0);
    if (p->TxHeaderSize != 0 && f->OutMax <= p->TxHeaderSize) {
        RdcuClMemFree(p);
        return RDCUCL_E_PARAM;
    }
    if (inst->Family == AC_FAM_CDC && (p->Quirks & AC_Q_CONTROL_LINE_STATE))
        p->Chip.Flags |= AC_CF_CDC_NO_CONTROL;
    *out = p;
    return RDCUCL_OK;
}

void UcPortFree(RDCUSR_PORT *p)
{
    if (!p->KeepMem)
        RdcuClMemFree(p);               /* a kept transfer's memory is never given back */
}

/* An endpoint's descriptor in an alternate of an interface, or NULL. */
static const UCHAR *UcFindEp(RDCUCL_INST *inst, ULONG ifn, ULONG alt, ULONG ep, BOOLEAN any)
{
    const UCHAR *c = inst->Info.Config;
    ULONG at = c[0], end = inst->Info.ConfigLength;
    BOOLEAN in = FALSE;

    while (at + 2 <= end && c[at] >= 2 && c[at] <= end - at) {
        if (c[at + 1] == 4 && c[at] >= 9)
            in = (BOOLEAN)(any ? c[at + 3] == 0 : (c[at + 2] == ifn && c[at + 3] == alt));
        else if (c[at + 1] == 5 && c[at] >= 7 && in && c[at + 2] == ep)
            return c + at;
        at += c[at];
    }
    return NULL;
}

static RDCUCL_STATUS UcOpenOne(RDCUSR_PORT *p, const UCHAR *ep, ULONG transfers, ULONG length,
                               RDCUCL_PIPE **pipe)
{
    RDCUCL_PIPE_CAPS caps;

    *pipe = NULL;
    if (ep == NULL)
        return RDCUCL_E_PARAM;
    UcZero(&caps, sizeof(caps));
    caps.Transfers = transfers;
    caps.MaxLength = length;
    caps.Interval = 0;                  /* the descriptor's own */
    return RdcuClPipeOpen(p->Inst->Dev, ep, &caps, pipe);
}

/* Deferred or work, from transfer completion. The host lock protects
   shared state and session snapshots. The worker handles status reads. */
static void UcSharedComplete(RDCUCL_XFER *xfer)
{
    RDCUCL_INST *inst = (RDCUCL_INST *)xfer->Context;
    RDCUCL_TOKEN t;
    ULONG i;

    t = RdcuClLock(inst->Host);
    if (xfer->Status == RDCUCL_E_HANDBACK || xfer->Status == RDCUCL_E_HANDBACK_GONE) {
        BOOLEAN release = FALSE;

        if (inst->SharedHandback) {
            inst->SharedHandback = FALSE;
            inst->SharedKept = FALSE;
            release = inst->SharedDetached;
        }
        RdcuClUnlock(inst->Host, t);
        if (release)
            RdcuClMemFree(inst);
        return;
    }
    inst->SharedBusy = FALSE;
    if (xfer->Status == RDCUCL_E_KEPT || xfer->Status == RDCUCL_E_KEPT_PENDING) {
        inst->SharedKept = TRUE;
        inst->SharedHandback = (BOOLEAN)(xfer->Status == RDCUCL_E_KEPT_PENDING);
        inst->SharedDisabled = TRUE;
    }
    if (inst->SharedSubmitted == inst->SharedGeneration && !inst->SharedKept) {
        if (xfer->Status == RDCUCL_OK) {
            inst->SharedResets = 0;
            for (i = 0; i < inst->NumPorts; i++) {
                RDCUSR_PORT *p = inst->Ports[i];
                AC_U32 off = 0;
                AC_U16 reason = 0;
                if ((inst->SharedReaders & (1UL << i)) && UcLive(p) &&
                    p->OpenGen == inst->SharedSessions[i] && xfer->Actual <= xfer->Length &&
                    AcChipNotify(&p->Chip, inst->SharedBuffer, xfer->Actual, &off, &reason) == AC_NOTIFY_POLL)
                    p->PollReasons |= (UCHAR)reason;
            }
        } else if (xfer->Status != RDCUCL_E_CANCELLED && xfer->Status != RDCUCL_E_GONE) {
            inst->SharedHalted = TRUE;
        }
        if (xfer->Status != RDCUCL_E_GONE)
            RdcuClWakeWork(inst->Host);
    }
    RdcuClUnlock(inst->Host, t);
}

/* Work, on attach or reset leave, serialized with the instance worker.
   The caller holds no host lock across the lower-edge pipe open. */
RDCUCL_STATUS UcSharedOpen(RDCUCL_INST *inst)
{
    RDCUSR_PORT *p = inst->Ports[0];
    const AC_FUNC *f = &p->Func;
    const UCHAR *ep;
    RDCUCL_TOKEN t;
    BOOLEAN kept;

    if (!(f->Flags & AC_F_SHARED_NOTIFY))
        return RDCUCL_OK;
    t = RdcuClLock(inst->Host);
    kept = inst->SharedKept;
    if (!kept)
        inst->SharedDisabled = FALSE;
    RdcuClUnlock(inst->Host, t);
    if (kept)
        return RDCUCL_E_KEPT;
    ep = UcFindEp(inst, f->CommIf, f->CommAlt, f->NotifyEp, FALSE);
    inst->SharedXfer.Buffer = inst->SharedBuffer;
    inst->SharedXfer.Length = p->NotifySize;
    inst->SharedXfer.Flags = RDCUCL_XF_SHORT_OK;
    inst->SharedXfer.Complete = UcSharedComplete;
    inst->SharedXfer.Context = inst;
    return UcOpenOne(p, ep, 1, p->NotifySize, &inst->SharedPipe);
}

/* Work, on the worker, suspend, reset or detach entry. These entries
   serialize against one another. Take the host lock for state changes,
   then release it before cancelling or closing the pipe. */
void UcSharedDrain(RDCUCL_INST *inst, BOOLEAN close)
{
    RDCUCL_PIPE *pipe = inst->SharedPipe;
    RDCUCL_TOKEN t;
    ULONG i;

    if (pipe == NULL)
        return;
    t = RdcuClLock(inst->Host);
    inst->SharedGeneration++;
    inst->SharedRetire = FALSE;
    inst->SharedHalted = FALSE;
    inst->SharedResets = 0;
    if (close)
        inst->SharedPipe = NULL;
    for (i = 0; i < inst->NumPorts; i++)
        inst->Ports[i]->PollReasons = 0;
    RdcuClUnlock(inst->Host, t);
    /* Completion records ownership. A handback can follow it before
       the drain returns its summary of the kept transfer. */
    if (close)
        (void)RdcuClPipeClose(pipe);
    else
        (void)RdcuClPipeCancel(pipe);
}

/* Work, with exclusive ownership of the instance worker entry. The
   host lock protects snapshots and is released for reset and submit. */
void UcSharedWork(RDCUCL_INST *inst)
{
    RDCUCL_TOKEN t;
    RDCUCL_STATUS st;
    ULONG i, readers = 0;
    BOOLEAN closing = FALSE, live = FALSE;
    BOOLEAN retire;

    if (inst->SharedPipe == NULL)
        return;
    t = RdcuClLock(inst->Host);
    retire = inst->SharedRetire;
    for (i = 0; i < inst->NumPorts; i++) {
        RDCUSR_PORT *p = inst->Ports[i];
        if (UcLive(p)) {
            live = TRUE;
            if (!p->OpenPending)
                readers |= 1UL << i;
        }
        if (!p->Gone && p->ClosesLeft != 0)
            closing = TRUE;
    }
    if (retire || (!live && inst->SharedBusy)) {
        RdcuClUnlock(inst->Host, t);
        UcSharedDrain(inst, FALSE);
        return;
    }
    if (!closing)
        inst->SharedClosing = FALSE;
    if (!readers || inst->SharedDisabled || inst->SharedBusy) {
        RdcuClUnlock(inst->Host, t);
        return;
    }
    if (inst->SharedHalted) {
        if (inst->SharedResets >= UC_RESET_TRIES) {
            RdcuClUnlock(inst->Host, t);
            return;
        }
        inst->SharedResets++;
        RdcuClUnlock(inst->Host, t);
        st = RdcuClPipeReset(inst->SharedPipe);
        t = RdcuClLock(inst->Host);
        inst->SharedHalted = (BOOLEAN)(st != RDCUCL_OK);
        if (st != RDCUCL_E_GONE)
            RdcuClWakeWork(inst->Host);
        RdcuClUnlock(inst->Host, t);
        return;
    }
    inst->SharedReaders = readers;
    for (i = 0; i < inst->NumPorts; i++)
        inst->SharedSessions[i] = inst->Ports[i]->OpenGen;
    inst->SharedSubmitted = inst->SharedGeneration;
    inst->SharedBusy = TRUE;
    inst->SharedXfer.Pipe = inst->SharedPipe;
    RdcuClUnlock(inst->Host, t);
    st = RdcuClXferSubmit(&inst->SharedXfer);
    if (st != RDCUCL_OK) {
        t = RdcuClLock(inst->Host);
        inst->SharedBusy = FALSE;
        if (st != RDCUCL_E_GONE) {
            inst->SharedHalted = TRUE;
            RdcuClWakeWork(inst->Host);
        }
        RdcuClUnlock(inst->Host, t);
    }
}

RDCUCL_STATUS UcPortOpenPipes(RDCUSR_PORT *p)
{
    RDCUCL_INST *inst = p->Inst;
    const AC_FUNC *f = &p->Func;
    const RDCUSR_MODULE *m = RdcuSrModule(p->Chip.Family);
    const UCHAR *ep;
    RDCUCL_STATUS st = RDCUCL_OK, notifyStatus;

    if (f->CommAlt != 0 && f->CommIf != f->DataIf)
        st = RdcuClIfSelect(inst->Dev, f->CommIf, f->CommAlt);
    if (st == RDCUCL_OK && f->DataAlt != 0)
        st = RdcuClIfSelect(inst->Dev, f->DataIf, f->DataAlt);
    if (st == RDCUCL_OK)
        st = UcOpenOne(p, UcFindEp(inst, f->DataIf, f->DataAlt, f->BulkIn, FALSE), p->RxTransfers,
                       p->RxSize, &p->InPipe);
    if (st == RDCUCL_OK)
        st = UcOpenOne(p, UcFindEp(inst, f->DataIf, f->DataAlt, f->BulkOut, FALSE), 1, UC_OUT_SIZE,
                       &p->OutPipe);
    if (st == RDCUCL_OK && f->NotifyEp != 0 && !(f->Flags & AC_F_SHARED_NOTIFY)) {
        /* The PL2303's may be another interface's. A notification endpoint that
           does not open is done without: data still flows. */
        ep = UcFindEp(inst, f->CommIf, f->CommAlt, f->NotifyEp, FALSE);
        if (ep == NULL)
            ep = UcFindEp(inst, 0, 0, f->NotifyEp, TRUE);
        notifyStatus = UcOpenOne(p, ep, 1, p->NotifySize, &p->NotifyPipe);
        if (notifyStatus != RDCUCL_OK) {
            p->NotifyPipe = NULL;
            if (m != NULL && (m->PortFlags & (AC_PORT_REQUIRE_NOTIFY | AC_PORT_INTERRUPT_RX)))
                st = notifyStatus;
        }
    }
    if (st != RDCUCL_OK)
        (void)UcPortClosePipes(p);
    return st;
}

RDCUCL_STATUS UcPortClosePipes(RDCUSR_PORT *p)
{
    RDCUCL_PIPE *list[3];
    RDCUCL_STATUS st = RDCUCL_OK;
    ULONG i;
    RDCUCL_TOKEN t = RdcuClLock(p->Host);

    list[0] = p->InPipe;
    list[1] = p->OutPipe;
    list[2] = p->NotifyPipe;
    p->InPipe = p->OutPipe = p->NotifyPipe = NULL;
    RdcuClUnlock(p->Host, t);
    for (i = 0; i < 3; i++)
        if (list[i] != NULL && RdcuClPipeClose(list[i]) == RDCUCL_E_KEPT)
            st = RDCUCL_E_KEPT;
    if (st != RDCUCL_OK)
        p->KeepMem = TRUE;
    return st;
}

RDCUCL_STATUS UcPortInit(RDCUSR_PORT *p, ULONG op)
{
    AC_SETUP s;
    AC_U16 state;
    UCHAR setup[8], data[AC_SETUP_MAX];
    ULONG step = 0, bytes = 0;
    RDCUCL_STATUS st = RDCUCL_OK;
    int ok = 1, r;
    RDCUCL_TOKEN t;

    UcZero(data, sizeof(data));
    for (;;) {
        t = RdcuClLock(p->Host);
        if (p->Gone) {
            RdcuClUnlock(p->Host, t);
            return RDCUCL_OK;
        }
        p->Chip.Stalled = (AC_U8)(step != 0 && st == RDCUCL_E_STALL);
        r = AcChipStep(&p->Chip, op, 0, NULL, &step, ok, data, bytes, &s, &state);
        RdcuClUnlock(p->Host, t);
        if (r & AC_STEP_FAIL)
            return RDCUCL_E_FAILED;     /* the module could not set the part up */
        if (!(r & AC_STEP_SEND))
            break;
        UcCopy(data, s.Data, AC_SETUP_MAX);
        setup[0] = s.Type;
        setup[1] = s.Request;
        setup[2] = (UCHAR)s.Value;
        setup[3] = (UCHAR)(s.Value >> 8);
        setup[4] = (UCHAR)s.Index;
        setup[5] = (UCHAR)(s.Index >> 8);
        setup[6] = (UCHAR)s.Length;
        setup[7] = (UCHAR)(s.Length >> 8);
        bytes = 0;
        st = RdcuClDevControl(p->Inst->Dev, setup, s.Length ? data : NULL, s.Length, UC_CONTROL_MS, &bytes);
        if (st == RDCUCL_E_GONE || st == RDCUCL_E_CANCELLED)
            return st;
        ok = st == RDCUCL_OK;
        if (!ok || !(s.Type & 0x80))
            bytes = 0;
        step++;
    }
    t = RdcuClLock(p->Host);
    if (op == AC_OP_INIT && !p->Suspended) {
        p->Caps = ((p->Func.Caps & AC_CAP_BREAK) && AcChipBreak(&p->Chip) ? UCIF_CAP_BREAK : 0) |
                  ((p->Func.Caps & AC_CAP_LINE) ? UCIF_CAP_LINE : 0) |
                  (p->DrivenIo ? UCIF_CAP_FLOW_TX : 0) | AcChipFlowCaps(&p->Chip);
        p->Limits = p->Chip.Limits;
    }
    RdcuClUnlock(p->Host, t);
    return RDCUCL_OK;
}

/* Detach's part of one port: Gone, the end of every run and entry, the pipes
   closed. A wait here cannot sleep (its waits answer cancelled), so it stalls
   for what another processor is in the middle of. */
void UcPortStop(RDCUSR_PORT *p)
{
    UC_XFER *list[UC_ALL_XFERS];
    ULONG n;
    RDCUCL_TOKEN t = RdcuClLock(p->Host);

    p->Gone = TRUE;
    if (p->Open && !p->Closing)
        p->GoneOwed = TRUE;
    p->OpCount = 0;
    p->OpStep = 0;
    p->ClosesLeft = 0;
    p->ResendPending = FALSE;
    p->RestoreMask = 0;
    p->CurRestore = 0;
    UcCancelPoll(p);
    p->DrainingOut = p->PulseWaiting = FALSE;
    n = UcCollectBusy(p, list, TRUE);
    RdcuClUnlock(p->Host, t);
    UcCancelList(list, n);
    UcRun(p);
    for (;;) {
        BOOLEAN busy;
        t = RdcuClLock(p->Host);
        busy = (BOOLEAN)(p->RunActive || p->Goings != 0);
        RdcuClUnlock(p->Host, t);
        if (!busy)
            break;
        RdcuClStall(50);
    }
    UcRun(p);                           /* a Gone owed while a run was ending */
    (void)UcPortClosePipes(p);
}

BOOLEAN UcPortRelease(RDCUSR_PORT *p)
{
    BOOLEAN last;
    RDCUCL_HOST *host = p->Host;        /* the unlock reads nothing of the block */
    RDCUCL_TOKEN t = RdcuClLock(host);

    if (p->Calls != 0 || p->RunActive || p->Goings != 0) {
        RdcuClUnlock(host, t);
        return FALSE;
    }
    /* Everything of the port written before the lock is let go: once Dead
       is seen, a close may free the block, so nothing here touches it after
       the unlock unless this was the last reference. */
    p->Inst = NULL;
    last = (BOOLEAN)(--p->Refs == 0);
    p->Dead = TRUE;
    RdcuClUnlock(host, t);
    if (last)
        UcPortFree(p);
    return TRUE;
}

/* Asleep, or a device reset begins: nothing new is submitted, and what was in
   flight carries no status. */
void UcPortSuspend(RDCUSR_PORT *p)
{
    RDCUCL_TOKEN t = RdcuClLock(p->Host);
    p->Suspended = TRUE;
    if (p->TxStaged)
        p->DoneCount++;
    p->TxStaged = 0;
    p->TxFlow = FALSE;
    p->TxEpoch++;
    p->IoGrant = 0;
    p->RxGen++;
    p->NoteLen = 0;
    UcCancelPoll(p);
    RdcuClUnlock(p->Host, t);
}

/* After UcPortSuspend: waits for submits and pipe resets that could
   still reach pipes about to be drained or closed. The device reset
   gate refuses these calls while ResetBegin waits. */
void UcPortSettle(RDCUSR_PORT *p)
{
    for (;;) {
        BOOLEAN busy;
        RDCUCL_TOKEN t = RdcuClLock(p->Host);
        busy = (BOOLEAN)(p->Goings != 0);
        RdcuClUnlock(p->Host, t);
        if (!busy)
            break;
        RdcuClStall(50);
    }
}

void UcPortQuiet(RDCUSR_PORT *p)
{
    RDCUCL_PIPE *list[3];
    ULONG i;

    list[0] = p->InPipe;
    list[1] = p->OutPipe;
    list[2] = p->NotifyPipe;
    for (i = 0; i < 3; i++)
        if (list[i] != NULL && RdcuClPipeCancel(list[i]) == RDCUCL_E_KEPT)
            p->KeepMem = TRUE;
}

/* Back: the line state again, and the transfers. */
void UcPortResume(RDCUSR_PORT *p)
{
    RDCUCL_TOKEN t = RdcuClLock(p->Host);

    if (!p->Gone) {
        p->Suspended = FALSE;
        p->RxHalted = p->TxHalted = p->NotifyHalted = FALSE;
        p->RxResets = p->TxResets = p->NotifyResets = 0;
        if (p->Open && !p->Closing) {
            p->ResendPending = TRUE;
            /* The restore's open: counted once however many resumes come
               before it has run. */
            if (!p->RestoreOpenOwed) {
                p->RestoreOpenOwed = TRUE;
                p->OpensLeft++;
            }
            if (p->Chip.Family != AC_FAM_CDC)
                p->OpenPending = TRUE;
            if (p->Chip.Family == AC_FAM_FTDI) {
                p->AwaitStatus = TRUE;
                p->StatusTicks = 0;
            }
            p->TxWant = TRUE;
            UcArmPoll(p);
        }
        RdcuClWakeWork(p->Host);
    }
    RdcuClUnlock(p->Host, t);
    UcRun(p);
    UcPump(p);
}
