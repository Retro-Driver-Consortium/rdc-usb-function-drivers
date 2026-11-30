/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Copyright (C) 2026 Yeo Kheng Meng
 *
 * rdcumden.c - the MIDI 1.0 core's engine (rdcumden.h; design record
 * 0020, section 3; roadmap task 7.9). DRAFT, as the contract is.
 *
 * Written over the contract's lower edge by the rules of usb-wdm-free's
 * umusb.c, the WDM transport it stands in the place of: the ports' rings,
 * the round-robin fill of an OUT transfer, two requests kept on an IN
 * endpoint, a stalled endpoint cleared from work context, other errors
 * retried 100 ms apart, a pipe given up after ten. Record 0020, section
 * 3.3, lists what differs and why. Each function states its context in
 * the contract's words; "lock" is the instance's.
 *
 *   Completions and RdcuMdWrite (deferred or work): fill and submit.
 *   Deferred: finds an OUT transfer past its time and wakes Work.
 *   Work: clears halts, tries again, cancels what is past its time.
 *
 * Once Halted or Retry is set only Work starts the pipe again, so a
 * completion never clears a halt and a write never overtakes one.
 */

#include "rdcumden.h"
#include "rdcumdco.h"
#include "rdcumdum.h"

#ifndef NULL
#define NULL 0
#endif

#define STRING_UNITS    126

typedef struct MdPort {
    ULONG           Head;
    ULONG           Count;
    ULONG           Lost;
    BOOLEAN         Run;
    RDCUMD_NOTIFY   Notify;
    PVOID           Context;
    ULONG           Calls;          /* notifications running */
    RDCUMD_ENCODER  Encoder;        /* output ports */
    UCHAR           Ring[RDCUMD_RING];
} MD_PORT;

struct MdPipe;

typedef struct MdSlot {
    struct MdPipe  *Pipe;
    BOOLEAN         Busy;
    RDCUCL_XFER     X;
    UCHAR           Buffer[RDCUMD_PACKET_MAX];
} MD_SLOT;

typedef struct MdPipe {
    RDCUCL_INST    *Inst;
    RDCUCL_PIPE    *Handle;         /* NULL: not open */
    const UCHAR    *Endpoint;       /* its descriptor in the configuration */
    BOOLEAN         In;
    BOOLEAN         Halted;         /* waits for Work to clear its halt */
    BOOLEAN         Retry;          /* waits for Work to submit again */
    BOOLEAN         Cancelling;     /* Work or a stop ends its transfer */
    BOOLEAN         Dead;
    BOOLEAN         Kept;           /* a transfer stays the layer below's */
    ULONG           Size;           /* bytes of one transfer */
    ULONG           Cables;
    ULONG           Errors;         /* failures in a row */
    ULONG           RetryAt;
    ULONG           Starting;       /* StartIn or StartOut running: it may be about to submit */
    /* IN */
    UCHAR           Port[16];       /* cable to input port + 1, 0 none */
    /* OUT: one transfer, Slot[0] */
    ULONG           First;          /* its ports: First .. First + Ports - 1 */
    ULONG           Ports;
    ULONG           Next;
    ULONG           Packets;        /* in Slot[0].Buffer: in flight, or kept to send again */
    ULONG           Deadline;
    ULONG           Seq;            /* transfers ended */
    UCHAR           Owner[RDCUMD_OUT_MAX / 4];
    RDCUCL_EVENT    Ended;
    MD_SLOT         Slot[RDCUMD_SLOTS];
} MD_PIPE;

struct RdcuClInst {
    RDCUCL_HOST    *Host;
    ULONG          SettingsBase;
    RDCUCL_DEV     *Dev;
    BOOLEAN         Stop;
    BOOLEAN         Paused;
    BOOLEAN         Resetting;
    BOOLEAN         Gone;
    BOOLEAN         AnyKept;
    RDCUCL_STATUS   DiscoveryError;
    BOOLEAN         UmpMode;
    struct RdcuMdUmp Ump;
    RDCUMD_INFO     Info;
    RDCUMD_STATS    Stats;
    RDCUMD_PORTMAP  Map;
    MD_PIPE         InPipe[RDCUMD_MAX_PIPES];
    MD_PIPE         OutPipe[RDCUMD_MAX_PIPES];
    MD_PORT        *InPort;
    MD_PORT        *OutPort;
    unsigned short (*Name)[32];
};

static const RDCUCL_SETTING MdSettings[] = {
    { "RdcUsbMidiUmp", 0, 0, 1 }
};

static const RDCUCL_MATCH MdMatch[] = {
    { RDCUCL_MATCH_CLASS | RDCUCL_MATCH_SUBCLASS, 1, 3, 0, 0, 0, 0 }
};

/* Context: any; lock held or not. Never waits. */
static ULONG UmpWord(const UCHAR *b)
{
    return (ULONG)b[0] | ((ULONG)b[1] << 8) |
           ((ULONG)b[2] << 16) | ((ULONG)b[3] << 24);
}

/* Context: any; lock held or not. Never waits. */
static void UmpPut(UCHAR *b, ULONG w)
{
    b[0] = (UCHAR)w; b[1] = (UCHAR)(w >> 8);
    b[2] = (UCHAR)(w >> 16); b[3] = (UCHAR)(w >> 24);
}

/* Context: any; lock held or not. Never waits. */
static ULONG PipeCount(RDCUCL_INST *inst)
{
    return inst->Info.InPipes + inst->Info.OutPipes;
}

/* Pipe n, the IN pipes first.
   Context: any; lock held or not. Never waits. */
static MD_PIPE *PipeAt(RDCUCL_INST *inst, ULONG n)
{
    return n < inst->Info.InPipes ? &inst->InPipe[n]
                                  : &inst->OutPipe[n - inst->Info.InPipes];
}

/* The port, NULL when there is none.
   Context: any; lock held or not. Never waits. */
static MD_PORT *PortAt(RDCUCL_INST *inst, BOOLEAN input, ULONG port)
{
    if (port >= (input ? inst->Info.Inputs : inst->Info.Outputs))
        return NULL;
    if (inst->UmpMode && !((input ? inst->Info.InputMask : inst->Info.OutputMask) & (1UL << port)))
        return NULL;
    return input ? &inst->InPort[port] : &inst->OutPort[port];
}

/* Context: any; lock held or not. Never waits. */
static BOOLEAN Reached(ULONG now, ULONG when)
{
    return (BOOLEAN)((LONG)(now - when) >= 0);
}

/* Whether nothing is submitted on the pipe.
   Context: deferred, work; lock held. Never waits. */
static BOOLEAN Blocked(MD_PIPE *p)
{
    RDCUCL_INST *inst = p->Inst;

    return (BOOLEAN)(inst->Stop || inst->Paused || inst->Resetting ||
                     p->Dead || p->Halted || p->Retry || p->Cancelling ||
                     p->Handle == NULL);
}

/* The notifications of the ports in mask.
   Context: deferred, work; lock not held. Never waits. */
static void Notify(RDCUCL_INST *inst, BOOLEAN input, ULONG mask)
{
    ULONG i;
    RDCUCL_TOKEN tok;
    MD_PORT *q;
    RDCUMD_NOTIFY fn;
    PVOID context;

    for (i = 0; mask != 0; i++, mask >>= 1) {
        if (!(mask & 1))
            continue;
        q = PortAt(inst, input, i);
        if (q == NULL)
            continue;
        tok = RdcuClLock(inst->Host);
        fn = q->Notify;
        context = q->Context;
        if (fn != NULL)
            q->Calls++;
        RdcuClUnlock(inst->Host, tok);
        if (fn == NULL)
            continue;
        fn(context);
        tok = RdcuClLock(inst->Host);
        q->Calls--;
        RdcuClUnlock(inst->Host, tok);
    }
}

/* The OUT packets from first on are lost; their ports' bits.
   Context: deferred, work; lock held. Never waits. */
static ULONG Lose(MD_PIPE *p, ULONG first)
{
    RDCUCL_INST *inst = p->Inst;
    ULONG mask = 0;

    for (; first < p->Packets; first++) {
        inst->OutPort[p->Owner[first]].Lost++;
        inst->Stats.OutLost++;
        mask |= 1UL << p->Owner[first];
    }
    p->Packets = 0;
    return mask;
}

/* Every port of a pipe, to be told that it ended.
   Context: any; lock held or not. Never waits. */
static ULONG PipePorts(MD_PIPE *p)
{
    ULONG mask = 0, i;

    if (p->In) {
        for (i = 0; i < 16; i++)
            if (p->Port[i] != 0)
                mask |= 1UL << (p->Port[i] - 1);
    } else {
        for (i = 0; i < p->Ports; i++)
            mask |= 1UL << (p->First + i);
    }
    return mask;
}

/* A pipe failed with status. halted: the endpoint is cleared before it
   runs again. One count for one incident: a pipe already waiting keeps
   its deadline. Returns the ports to tell, when the pipe ended.
   Context: deferred, work; lock held. Never waits. */
static ULONG Fail(MD_PIPE *p, RDCUCL_STATUS status, BOOLEAN halted)
{
    RDCUCL_INST *inst = p->Inst;
    BOOLEAN waiting = (BOOLEAN)(p->Halted || p->Retry);

    inst->Stats.LastStatus = status;
    if (inst->Stop || p->Dead)
        return 0;
    if (status == RDCUCL_E_GONE) {
        inst->Gone = TRUE;
        p->Dead = TRUE;
    } else if (status == RDCUCL_E_KEPT) {
        p->Dead = TRUE;
    } else {
        if (halted)
            p->Halted = TRUE;
        else
            p->Retry = TRUE;
        if (waiting)
            return 0;
        if (status == RDCUCL_E_STALL)
            inst->Stats.Stalls++;
        else
            inst->Stats.Errors++;
        p->Errors++;
        /* the first stall of a row is cleared at once; what repeats is
           paced */
        p->RetryAt = RdcuClClockMs();
        if (status != RDCUCL_E_STALL || p->Errors > 1)
            p->RetryAt += RDCUMD_RETRY_MS;
        if (p->Errors >= RDCUMD_ERRORS_MAX)
            p->Dead = TRUE;
    }
    if (!p->Dead)
        return 0;
    if (!p->In && !p->Slot[0].Busy)
        (void)Lose(p, 0);
    return PipePorts(p);
}

/* ------------------------------------------------------------------ */
/* IN                                                                 */
/* ------------------------------------------------------------------ */

static void InDone(RDCUCL_XFER *x);

/* Submits every idle slot.
   Context: deferred, work; lock not held. Never waits. */
static void SubmitIn(MD_PIPE *p)
{
    RDCUCL_INST *inst = p->Inst;
    RDCUCL_TOKEN tok;
    RDCUCL_STATUS st;
    MD_SLOT *s;
    ULONG k, mask;

    for (k = 0; k < RDCUMD_SLOTS; k++) {
        s = &p->Slot[k];
        tok = RdcuClLock(inst->Host);
        if (Blocked(p)) {
            RdcuClUnlock(inst->Host, tok);
            return;
        }
        if (s->Busy) {
            RdcuClUnlock(inst->Host, tok);
            continue;
        }
        s->Busy = TRUE;
        s->X.Pipe = p->Handle;
        s->X.Buffer = s->Buffer;
        s->X.Length = p->Size;
        s->X.Flags = RDCUCL_XF_SHORT_OK;
        s->X.Complete = InDone;
        s->X.Context = s;
        RdcuClUnlock(inst->Host, tok);
        st = RdcuClXferSubmit(&s->X);
        if (st == RDCUCL_OK)
            continue;
        tok = RdcuClLock(inst->Host);
        s->Busy = FALSE;
        mask = 0;
        if (!inst->Paused && !inst->Resetting)
            mask = Fail(p, st, FALSE);
        RdcuClUnlock(inst->Host, tok);
        RdcuClWakeWork(inst->Host);
        Notify(inst, TRUE, mask);
        return;
    }
}

/* SubmitIn, counted until it has touched the pipe and the instance for the
   last time, so that Settle can wait for it.
   Context: deferred, work; lock not held. Never waits. */
static void StartIn(MD_PIPE *p)
{
    RDCUCL_HOST *host = p->Inst->Host;
    RDCUCL_TOKEN tok;

    tok = RdcuClLock(host);
    p->Starting++;
    RdcuClUnlock(host, tok);
    SubmitIn(p);
    tok = RdcuClLock(host);
    p->Starting--;
    RdcuClUnlock(host, tok);
}

/* Takes the events of a received packet into the ports' rings.
   Returns the ports to tell.
   Context: deferred, work; lock held. Never waits. */
static ULONG TakeEvents(MD_PIPE *p, const UCHAR *b, ULONG size)
{
    RDCUCL_INST *inst = p->Inst;
    ULONG i, j, n, port, mask = 0;
    UCHAR data[3];
    MD_PORT *q;

    for (i = 0; i + 4 <= size; i += 4) {
        if ((b[i] | b[i + 1] | b[i + 2] | b[i + 3]) == 0)
            continue;                       /* padding */
        n = RdcuMdDecodePacket(b + i, 4, (1U << p->Cables) - 1, data);
        if (n == 0) {
            inst->Stats.BadEvents++;
            continue;
        }
        port = p->Port[b[i] >> 4];
        if (port == 0)
            continue;                       /* a cable past the ports' limit */
        port--;
        q = &inst->InPort[port];
        if (!q->Run)
            continue;
        mask |= 1UL << port;
        if (n > RDCUMD_RING - q->Count) {
            q->Lost++;
            inst->Stats.InLost++;
            continue;
        }
        for (j = 0; j < n; j++)
            q->Ring[(q->Head + q->Count + j) % RDCUMD_RING] = data[j];
        q->Count += n;
    }
    return mask;
}

/* MidiInPacket's UMP conversion, with the engine's whole-message ring rule.
   Context: deferred; lock held. Never waits. */
static ULONG TakeUmp(MD_PIPE *p, const UCHAR *b, ULONG size)
{
    RDCUCL_INST *inst = p->Inst;
    ULONG i = 0, w[4], port, mask = 0, j;
    UCHAR mb[12], g;
    MD_PORT *q;
    int k, n, nw;

    while (i + 4 <= size) {
        nw = RdcuMdUmpWords((UCHAR)(b[i + 3] >> 4));
        if (i + 4 * nw > size) {
            inst->Stats.BadEvents++;
            break;
        }
        for (k = 0; k < nw; k++) w[k] = UmpWord(b + i + 4 * k);
        i += 4 * nw;
        n = RdcuMdUmpToMidi(&inst->Ump, w, mb, &g);
        if (!n || !p->Port[g]) continue;
        port = p->Port[g] - 1;
        q = &inst->InPort[port];
        if (!q->Run) continue;
        mask |= 1UL << port;
        if ((ULONG)n > RDCUMD_RING - q->Count) {
            q->Lost++;
            inst->Stats.InLost++;
            continue;
        }
        for (j = 0; j < (ULONG)n; j++)
            q->Ring[(q->Head + q->Count + j) % RDCUMD_RING] = mb[j];
        q->Count += n;
    }
    return mask;
}

/* An IN transfer's completion.
   Context: deferred; lock not held. Never waits. */
static void InDone(RDCUCL_XFER *x)
{
    MD_SLOT *s = (MD_SLOT *)x->Context;
    MD_PIPE *p = s->Pipe;
    RDCUCL_INST *inst = p->Inst;
    RDCUCL_TOKEN tok;
    RDCUCL_STATUS st = x->Status;
    ULONG mask = 0;
    BOOLEAN wake = FALSE;

    tok = RdcuClLock(inst->Host);
    if (st == RDCUCL_E_KEPT) {
        p->Kept = TRUE;
        inst->AnyKept = TRUE;               /* the slot stays Busy */
        mask = Fail(p, st, FALSE);
        RdcuClUnlock(inst->Host, tok);
        Notify(inst, TRUE, mask);
        return;
    }
    if (st == RDCUCL_OK) {
        ULONG size = x->Actual;

        if (size > p->Size)
            size = 0;
        inst->Stats.RxXfers++;
        inst->Stats.RxBytes += size;
        p->Errors = 0;
        mask = inst->UmpMode ? TakeUmp(p, s->Buffer, size)
                             : TakeEvents(p, s->Buffer, size);
    } else if (!inst->Stop && !inst->Paused && !inst->Resetting) {
        if (st == RDCUCL_E_CANCELLED || st == RDCUCL_E_REFUSED) {
            /* the engine's own drain (a pipe being cleared), or one it did
               not ask for */
            if (!p->Halted)
                mask = Fail(p, st, FALSE);
        } else {
            mask = Fail(p, st, TRUE);
        }
        wake = TRUE;
    }
    s->Busy = FALSE;
    RdcuClUnlock(inst->Host, tok);
    if (wake)
        RdcuClWakeWork(inst->Host);
    Notify(inst, TRUE, mask);
    if (st == RDCUCL_OK)
        StartIn(p);
}

/* ------------------------------------------------------------------ */
/* OUT                                                                */
/* ------------------------------------------------------------------ */

/* MidiKick's UMP conversion after the existing byte encoder. Reserve two
   words before consuming a byte, so conversion never loses an event.
   Context: deferred, work; lock held. Never waits. */
static void FillUmp(MD_PIPE *p, ULONG *mask)
{
    RDCUCL_INST *inst = p->Inst;
    ULONG max = p->Size / 4, n = 0, index, k;
    MD_PORT *q;
    UCHAR e[4];
    ULONG w[2];
    int r, count, j;
    BOOLEAN progress = TRUE;

    while (n + 2 <= max && progress) {
        progress = FALSE;
        for (k = 0; k < p->Ports && n + 2 <= max; k++) {
            index = p->First + (p->Next + k) % p->Ports;
            q = &inst->OutPort[index];
            while (q->Run && q->Count) {
                r = RdcuMdEncodeByte(&q->Encoder, q->Ring[q->Head], e);
                q->Head = (q->Head + 1) % RDCUMD_RING;
                q->Count--;
                *mask |= 1UL << index;
                progress = TRUE;
                if (r < 0) inst->Stats.BadEvents++;
                if (r <= 0) continue;
                count = RdcuMdUmpFromEvent(&inst->Ump, e, w);
                for (j = 0; j < count; j++, n++) {
                    UmpPut(p->Slot[0].Buffer + 4 * n, w[j]);
                    p->Owner[n] = (UCHAR)index;
                }
                break;
            }
        }
        if (p->Ports) p->Next = (p->Next + 1) % p->Ports;
    }
    p->Packets = n;
}

/* Fills the pipe's transfer round-robin, a packet of each port in turn.
   Adds the ports whose rings gave bytes to *mask.
   Context: deferred, work; lock held. Never waits. */
static void Fill(MD_PIPE *p, ULONG *mask)
{
    RDCUCL_INST *inst = p->Inst;
    ULONG max = p->Size / 4, n = 0, k, index;
    BOOLEAN progress = TRUE;
    MD_PORT *q;
    int r;

    while (n < max && progress) {
        progress = FALSE;
        for (k = 0; k < p->Ports && n < max; k++) {
            index = p->First + (p->Next + k) % p->Ports;
            q = &inst->OutPort[index];
            while (q->Run && q->Count != 0) {
                r = RdcuMdEncodeByte(&q->Encoder, q->Ring[q->Head],
                                     p->Slot[0].Buffer + 4 * n);
                q->Head = (q->Head + 1) % RDCUMD_RING;
                q->Count--;
                *mask |= 1UL << index;
                if (r > 0) {
                    p->Owner[n] = (UCHAR)index;
                    n++;
                    progress = TRUE;
                    break;
                }
                if (r < 0)
                    inst->Stats.BadEvents++;
            }
        }
        if (p->Ports != 0)
            p->Next = (p->Next + 1) % p->Ports;
    }
    p->Packets = n;
}

static void OutDone(RDCUCL_XFER *x);

/* Submits what the pipe keeps, or what its ports have.
   Context: deferred, work; lock not held. Never waits. */
static void SubmitOut(MD_PIPE *p)
{
    RDCUCL_INST *inst = p->Inst;
    MD_SLOT *s = &p->Slot[0];
    RDCUCL_TOKEN tok;
    RDCUCL_STATUS st;
    ULONG mask = 0, ended = 0;

    tok = RdcuClLock(inst->Host);
    if (Blocked(p) || s->Busy) {
        RdcuClUnlock(inst->Host, tok);
        return;
    }
    if (p->Packets == 0) {
        if (inst->UmpMode) FillUmp(p, &mask);
        else Fill(p, &mask);
    }
    if (p->Packets == 0) {
        RdcuClUnlock(inst->Host, tok);
        Notify(inst, FALSE, mask);
        return;
    }
    s->Busy = TRUE;
    s->X.Pipe = p->Handle;
    s->X.Buffer = s->Buffer;
    s->X.Length = p->Packets * 4;
    s->X.Flags = 0;
    s->X.Complete = OutDone;
    s->X.Context = s;
    p->Deadline = RdcuClClockMs() + RDCUMD_OUT_MS;
    RdcuClTimerAt(inst->Host, RDCUMD_OUT_MS);
    RdcuClUnlock(inst->Host, tok);
    st = RdcuClXferSubmit(&s->X);
    if (st != RDCUCL_OK) {
        /* not sent: kept for the next try */
        tok = RdcuClLock(inst->Host);
        s->Busy = FALSE;
        p->Seq++;
        if (inst->Stop || inst->Resetting)
            ended = Lose(p, 0);
        else if (!inst->Paused)
            ended = Fail(p, st, FALSE);
        RdcuClEventSet(inst->Host, &p->Ended);
        RdcuClUnlock(inst->Host, tok);
        RdcuClWakeWork(inst->Host);
    }
    Notify(inst, FALSE, mask | ended);
}

/* SubmitOut, counted as StartIn counts SubmitIn.
   Context: deferred, work; lock not held. Never waits. */
static void StartOut(MD_PIPE *p)
{
    RDCUCL_HOST *host = p->Inst->Host;
    RDCUCL_TOKEN tok;

    tok = RdcuClLock(host);
    p->Starting++;
    RdcuClUnlock(host, tok);
    SubmitOut(p);
    tok = RdcuClLock(host);
    p->Starting--;
    RdcuClUnlock(host, tok);
}

/* An OUT transfer's completion.
   Context: deferred; lock not held. Never waits. */
static void OutDone(RDCUCL_XFER *x)
{
    MD_SLOT *s = (MD_SLOT *)x->Context;
    MD_PIPE *p = s->Pipe;
    RDCUCL_INST *inst = p->Inst;
    RDCUCL_TOKEN tok;
    RDCUCL_STATUS st = x->Status;
    ULONG mask = 0, sent;
    BOOLEAN wake = FALSE;

    tok = RdcuClLock(inst->Host);
    if (st == RDCUCL_E_KEPT) {
        p->Kept = TRUE;                     /* the slot stays Busy */
        inst->AnyKept = TRUE;
    } else {
        s->Busy = FALSE;
    }
    sent = x->Actual / 4;
    if (sent > p->Packets)
        sent = p->Packets;
    if (st == RDCUCL_OK) {
        inst->Stats.TxXfers++;
        inst->Stats.TxBytes += sent * 4;
        p->Errors = 0;
        if (sent < p->Packets) {
            inst->Stats.Errors++;
            inst->Stats.LastStatus = RDCUCL_E_SHORT;
        }
        mask = Lose(p, sent);
    } else if (st == RDCUCL_E_STALL && sent == 0 && !inst->Stop &&
               !inst->Resetting) {
        /* a function that answers STALL has not taken the data (USB 2.0
           8.4.6.3): the packets are kept, and sent again once the halt is
           cleared */
        mask = Fail(p, st, TRUE);
        wake = TRUE;
    } else {
        mask = Lose(p, sent);
        if (st == RDCUCL_E_KEPT)
            mask |= Fail(p, st, FALSE);
        else if (inst->Stop || inst->Paused || inst->Resetting)
            inst->Stats.LastStatus = st;
        else if (st == RDCUCL_E_CANCELLED && p->Cancelling) {
            inst->Stats.Timeouts++;
            inst->Stats.LastStatus = RDCUCL_E_TIMEOUT;
        } else {
            mask |= Fail(p, st, (BOOLEAN)(st != RDCUCL_E_CANCELLED &&
                                          st != RDCUCL_E_REFUSED));
        }
        wake = TRUE;
    }
    p->Seq++;
    RdcuClEventSet(inst->Host, &p->Ended);
    RdcuClUnlock(inst->Host, tok);
    if (wake)
        RdcuClWakeWork(inst->Host);
    Notify(inst, FALSE, mask);
    if (st == RDCUCL_OK)
        StartOut(p);
}

/* A millisecond's wait, for what ends by itself; short when the instance
   is being detached and a sleep is refused.
   Context: work; lock not held. May wait. */
static void Pause(RDCUCL_INST *inst)
{
    if (RdcuClSleep(inst->Host, 1) == RDCUCL_WAIT_CANCELLED)
        RdcuClStall(10);
}

/* Until no submission decided before the pipe was blocked (Blocked) is
   still on its way to the layer below: what follows it, a drain or a
   close, then misses none.
   Context: work; lock not held. May wait. */
static void Settle(MD_PIPE *p)
{
    RDCUCL_INST *inst = p->Inst;
    RDCUCL_TOKEN tok;
    ULONG starting;

    for (;;) {
        tok = RdcuClLock(inst->Host);
        starting = p->Starting;
        RdcuClUnlock(inst->Host, tok);
        if (starting == 0)
            return;
        Pause(inst);
    }
}

/* Ends the pipe's OUT transfer, the Cancelling mark already set so that
   no later transfer is the one ended.
   Context: work; lock not held. May wait. */
static void CancelOut(MD_PIPE *p, RDCUCL_PIPE *handle)
{
    RDCUCL_INST *inst = p->Inst;
    RDCUCL_TOKEN tok;

    Settle(p);
    (void)RdcuClPipeCancel(handle);
    tok = RdcuClLock(inst->Host);
    p->Cancelling = FALSE;
    RdcuClUnlock(inst->Host, tok);
    StartOut(p);
}

/* ------------------------------------------------------------------ */
/* Work and Deferred                                                  */
/* ------------------------------------------------------------------ */

#define ACT_NONE    0
#define ACT_START   1
#define ACT_RESET   2
#define ACT_CANCEL  3

/* The work entry.
   Context: work; lock not held. May wait. */
static ULONG MdWork(RDCUCL_INST *inst, ULONG *not_before)
{
    RDCUCL_TOKEN tok;
    RDCUCL_STATUS st;
    RDCUCL_PIPE *handle;
    MD_PIPE *p;
    ULONG n, now, next = 0, mask;
    BOOLEAN owed = FALSE;
    int act;

    for (n = 0; n < PipeCount(inst); n++) {
        p = PipeAt(inst, n);
        tok = RdcuClLock(inst->Host);
        now = RdcuClClockMs();
        act = ACT_NONE;
        handle = p->Handle;
        if (inst->Stop || inst->Paused || inst->Resetting || p->Dead ||
            handle == NULL || p->Cancelling) {
            act = ACT_NONE;
        } else if (p->Halted || p->Retry) {
            if (Reached(now, p->RetryAt)) {
                act = p->Halted ? ACT_RESET : ACT_START;
                p->Retry = FALSE;
            }
        } else if (!p->In && p->Slot[0].Busy) {
            if (Reached(now, p->Deadline)) {
                act = ACT_CANCEL;
                p->Cancelling = TRUE;
            }
        } else {
            act = ACT_START;
        }
        RdcuClUnlock(inst->Host, tok);

        if (act == ACT_CANCEL) {
            CancelOut(p, handle);
        } else if (act == ACT_RESET) {
            st = RdcuClPipeReset(handle);
            mask = 0;
            tok = RdcuClLock(inst->Host);
            /* a device reset beside this call has made the state anew */
            if (p->Handle == handle && !inst->Resetting && !inst->Stop &&
                !p->Dead) {
                p->Halted = FALSE;
                p->Retry = FALSE;
                if (st != RDCUCL_OK)
                    mask = Fail(p, st, TRUE);
            }
            RdcuClUnlock(inst->Host, tok);
            Notify(inst, p->In, mask);
            act = ACT_START;
        }
        if (act == ACT_START) {
            if (p->In)
                StartIn(p);
            else
                StartOut(p);
        }

        tok = RdcuClLock(inst->Host);
        if ((p->Halted || p->Retry) && !p->Dead && !inst->Stop &&
            !inst->Paused && !inst->Resetting) {
            if (!owed || !Reached(p->RetryAt, next))
                next = p->RetryAt;
            owed = TRUE;
        }
        RdcuClUnlock(inst->Host, tok);
    }
    if (!owed)
        return RDCUCL_WORK_IDLE;
    *not_before = next;
    return RDCUCL_WORK_PASS_DONE;
}

/* The deferred entry.
   Context: deferred; lock not held. Never waits. */
static void MdDeferred(RDCUCL_INST *inst)
{
    RDCUCL_TOKEN tok;
    MD_PIPE *p;
    ULONG n, now, left, next = 0;

    tok = RdcuClLock(inst->Host);
    now = RdcuClClockMs();
    for (n = 0; n < inst->Info.OutPipes && !inst->Stop; n++) {
        p = &inst->OutPipe[n];
        if (!p->Slot[0].Busy || p->Kept)
            continue;
        if (Reached(now, p->Deadline)) {
            RdcuClWakeWork(inst->Host);
            continue;
        }
        left = p->Deadline - now;
        if (next == 0 || left < next)
            next = left;
    }
    if (next != 0)
        RdcuClTimerAt(inst->Host, next);
    RdcuClUnlock(inst->Host, tok);
}

/* ------------------------------------------------------------------ */
/* Attach and detach                                                  */
/* ------------------------------------------------------------------ */

/* IsMidi2 and alternate 1's endpoints (USB MIDI 2.0, section 5).
   Context: work; lock not held. Never waits. */
static BOOLEAN IsMidi2(const RDCUCL_DEV_INFO *info, ULONG number,
                        RDCUMD_INTERFACE *iface)
{
    const UCHAR *b = info->Config, *d;
    ULONG off, len;
    BOOLEAN inside = FALSE, midi2 = FALSE;
    RDCUMD_ENDPOINT *e;
    UCHAR seen = 0;

    for (off = 0; off < info->ConfigLength; off += len) {
        if (info->ConfigLength - off < 2) return FALSE;
        d = b + off;
        len = d[0];
        if (len < 2 || len > info->ConfigLength - off) return FALSE;
        if (d[1] == 4) {
            if (len < 9) return FALSE;
            inside = (BOOLEAN)(d[2] == number && d[3] == 1 &&
                                d[5] == 1 && d[6] == 3);
            if (inside) {
                if (seen) return FALSE;
                seen = 1;
                iface->Number = (UCHAR)number;
                iface->Alternate = 1;
                iface->Count = 0;
            }
        } else if (inside && d[1] == 0x24 && len >= 7 && d[2] == 1) {
            midi2 = (BOOLEAN)(d[3] == 0 && d[4] == 2);
        } else if (inside && d[1] == 5) {
            if (len < 7 || (d[3] & 3) != 2 || !(d[2] & 15) ||
                (d[2] & 0x70) || iface->Count >= 2) return FALSE;
            e = &iface->Endpoint[iface->Count++];
            e->Address = d[2]; e->Type = 2; e->Interval = d[6];
            e->MaxPacket = (unsigned short)(d[4] | (d[5] << 8));
            if (e->MaxPacket < 16 || e->MaxPacket > RDCUMD_PACKET_MAX)
                return FALSE;
            e->Cables = 16;
            if (iface->Count == 2 &&
                !((iface->Endpoint[0].Address ^ e->Address) & 0x80))
                return FALSE;
        }
    }
    return (BOOLEAN)(seen && midi2 && iface->Count);
}

/* The interface's lowest alternate that is MIDI 1.0: a MIDI 2.0 function
   has its MIDI 1.0 form at alternate 0, and its bcdMSC 2.00 alternate is
   refused by the parser.
   Context: any; lock held or not. Never waits. */
static BOOLEAN FindAlternate(const RDCUCL_DEV_INFO *info, ULONG number,
                             RDCUMD_INTERFACE *iface)
{
    const UCHAR *b = info->Config;
    ULONG off, alt, want, best;

    for (want = 0; want < 256; want = best + 1) {
        best = 256;
        for (off = 0; off + 2 <= info->ConfigLength && b[off] >= 2; off += b[off]) {
            if (b[off + 1] != 4 || off + 9 > info->ConfigLength ||
                b[off + 2] != number || b[off + 5] != 1 || b[off + 6] != 3)
                continue;
            alt = b[off + 3];
            if (alt >= want && alt < best)
                best = alt;
        }
        if (best == 256)
            return FALSE;
        if (RdcuMdParseInterface(b, (unsigned int)info->ConfigLength,
                                 (unsigned int)number, (unsigned int)best, iface))
            return TRUE;
    }
    return FALSE;
}

/* The endpoint's descriptor inside the parsed interface and alternate:
   the parser has checked every boundary.
   Context: any; lock held or not. Never waits. */
static const UCHAR *FindEndpoint(const RDCUCL_DEV_INFO *info,
                                 const RDCUMD_INTERFACE *iface,
                                 const RDCUMD_ENDPOINT *e)
{
    const UCHAR *b = info->Config;
    ULONG off;
    BOOLEAN inside = FALSE;

    for (off = 0; off + 2 <= info->ConfigLength && b[off] >= 2; off += b[off]) {
        if (b[off + 1] == 4)
            inside = (BOOLEAN)(b[off + 2] == iface->Number &&
                               b[off + 3] == iface->Alternate);
        else if (inside && b[off + 1] == 5 && b[off + 2] == e->Address &&
                 (b[off + 3] & 3) == e->Type)
            return b + off;
    }
    return NULL;
}

/* Selects the alternate and opens every pipe. Alternate 0 is the one the
   configuration left selected, and a device with one alternate may refuse
   SET_INTERFACE (USB 2.0 9.4.10), so it is not asked.
   Context: work; lock not held. May wait. */
static RDCUCL_STATUS OpenPipes(RDCUCL_INST *inst)
{
    RDCUCL_PIPE_CAPS caps;
    RDCUCL_STATUS st;
    RDCUCL_PIPE *handle;
    RDCUCL_TOKEN tok;
    MD_PIPE *p;
    ULONG n;

    if (inst->Info.Alternate != 0) {
        st = RdcuClIfSelect(inst->Dev, inst->Info.Interface, inst->Info.Alternate);
        if (st != RDCUCL_OK)
            return st;
    }
    for (n = 0; n < PipeCount(inst); n++) {
        p = PipeAt(inst, n);
        caps.Transfers = p->In ? RDCUMD_SLOTS : 1;
        caps.MaxLength = p->Size;
        caps.MaxPackets = 0;
        caps.Interval = 0;          /* the descriptor's */
        handle = NULL;
        st = RdcuClPipeOpen(inst->Dev, p->Endpoint, &caps, &handle);
        if (st != RDCUCL_OK)
            return st;
        tok = RdcuClLock(inst->Host);
        p->Handle = handle;
        RdcuClUnlock(inst->Host, tok);
    }
    return RDCUCL_OK;
}

/* Closes every pipe, the instance's state already refusing submissions.
   Context: work; lock not held. May wait. */
static void ClosePipes(RDCUCL_INST *inst)
{
    RDCUCL_TOKEN tok;
    RDCUCL_PIPE *handle;
    MD_PIPE *p;
    ULONG n;

    for (n = 0; n < PipeCount(inst); n++) {
        p = PipeAt(inst, n);
        tok = RdcuClLock(inst->Host);
        handle = p->Handle;
        p->Handle = NULL;
        RdcuClUnlock(inst->Host, tok);
        if (handle != NULL) {
            Settle(p);
            (void)RdcuClPipeClose(handle);
        }
    }
}

typedef struct MdText {
    unsigned short  Product[STRING_UNITS];
    unsigned short  Maker[STRING_UNITS];
    unsigned short  Jack[STRING_UNITS];
    UCHAR           Raw[256];
} MD_TEXT;

/* A string descriptor (USB 2.0 9.6.7) as 16-bit units into out, or with
   out NULL string 0's first language; 0 on a failure. A device that does
   not answer at all ends the reading of the rest: *asking.
   Context: work; lock not held. May wait. */
static ULONG GetString(RDCUCL_INST *inst, MD_TEXT *t, ULONG index,
                       ULONG language, unsigned short *out, BOOLEAN *asking)
{
    UCHAR setup[8];
    RDCUCL_STATUS st;
    ULONG got = 0, n, i;

    if (!*asking || (index == 0 && out != NULL))
        return 0;
    setup[0] = 0x80;
    setup[1] = 6;
    setup[2] = (UCHAR)index;
    setup[3] = 3;
    setup[4] = (UCHAR)language;
    setup[5] = (UCHAR)(language >> 8);
    setup[6] = 255;
    setup[7] = 0;
    st = RdcuClDevControl(inst->Dev, setup, t->Raw, 255, 1000, &got);
    if (st == RDCUCL_E_TIMEOUT || st == RDCUCL_E_GONE || st == RDCUCL_E_CANCELLED)
        *asking = FALSE;
    if ((st != RDCUCL_OK && st != RDCUCL_E_SHORT) || got < 2 || got > 255 ||
        t->Raw[0] < 2 || t->Raw[0] > got || t->Raw[1] != 3)
        return 0;
    n = (ULONG)(t->Raw[0] - 2) / 2;
    if (n > STRING_UNITS)
        n = STRING_UNITS;
    if (out == NULL)
        return n == 0 ? 0 : (ULONG)(t->Raw[2] | (t->Raw[3] << 8));
    for (i = 0; i < n; i++)
        out[i] = (unsigned short)(t->Raw[2 + 2 * i] | (t->Raw[3 + 2 * i] << 8));
    return n;
}

/* Context: work; lock not held. May wait. */
static void ReadNames(RDCUCL_INST *inst, MD_TEXT *t, const UCHAR *device)
{
    ULONG language, pn, mn, jn, f;
    UCHAR jack;
    BOOLEAN asking = TRUE;

    language = GetString(inst, t, 0, 0, NULL, &asking);
    if (language == 0)
        language = 0x0409;
    pn = GetString(inst, t, device[15], language, t->Product, &asking);
    mn = GetString(inst, t, device[14], language, t->Maker, &asking);
    for (f = 0; f < inst->Info.Names; f++) {
        jack = 0;
        if (f < inst->Info.Outputs)
            jack = inst->Map.Out[f].Name;
        if (jack == 0 && f < inst->Info.Inputs)
            jack = inst->Map.In[f].Name;
        jn = GetString(inst, t, jack, language, t->Jack, &asking);
        (void)RdcuMdPortName(t->Product, (unsigned int)pn, t->Maker,
                             (unsigned int)mn, t->Jack, (unsigned int)jn,
                             inst->Info.Names > 1, (unsigned int)f,
                             inst->Name[f]);
    }
}

/* Lays out one pipe from its endpoint.
   Context: work; lock not held. Never waits. */
static RDCUCL_STATUS SetPipe(RDCUCL_INST *inst, MD_PIPE *p, BOOLEAN in,
                             ULONG index, const RDCUCL_DEV_INFO *info,
                             const RDCUMD_INTERFACE *iface)
{
    const RDCUMD_ENDPOINT *e;
    ULONG k;

    e = &iface->Endpoint[in ? inst->Map.InPipe[index] : inst->Map.OutPipe[index]];
    p->Inst = inst;
    p->In = in;
    p->Cables = e->Cables;
    p->Endpoint = FindEndpoint(info, iface, e);
    if (p->Endpoint == NULL)
        return RDCUCL_E_PARAM;
    for (k = 0; k < RDCUMD_SLOTS; k++)
        p->Slot[k].Pipe = p;
    RdcuClEventInit(inst->Host, &p->Ended, RDCUCL_EVENT_NOTIFICATION);
    if (in) {
        /* a read takes a whole packet: a shorter buffer can fail it */
        p->Size = e->MaxPacket;
        if (p->Size > RDCUMD_PACKET_MAX)
            return RDCUCL_E_NOT_SUPPLIED;
        for (k = 0; k < inst->Info.Inputs; k++)
            if (inst->Map.In[k].Pipe == index)
                p->Port[inst->Map.In[k].Cable] = (UCHAR)(k + 1);
        return RDCUCL_OK;
    }
    p->Size = e->MaxPacket & ~3UL;
    if (p->Size > RDCUMD_OUT_MAX)
        p->Size = RDCUMD_OUT_MAX;
    p->First = inst->Info.Outputs;
    for (k = 0; k < inst->Info.Outputs; k++) {
        if (inst->Map.Out[k].Pipe != index)
            continue;
        if (k < p->First)
            p->First = k;
        p->Ports++;
    }
    return RDCUCL_OK;
}

/* Discovery owns Slot[0] until completion or the synchronous pipe drain.
   All buffers and the request live in the instance, including a kept one.
   Context: deferred; lock not held. Never waits. */
static void UmpDone(RDCUCL_XFER *x)
{
    MD_SLOT *s = (MD_SLOT *)x->Context;
    MD_PIPE *p = s->Pipe;
    if (x->Status == RDCUCL_E_KEPT) {
        p->Kept = TRUE;
        p->Inst->AnyKept = TRUE;
    } else s->Busy = FALSE;
    RdcuClEventSet(p->Inst->Host, &p->Ended);
}

/* A bounded discovery exchange before ordinary submissions begin.
   Context: work; lock not held. May wait. */
static RDCUCL_STATUS UmpExchange(MD_PIPE *p, ULONG len, ULONG ms, ULONG *got)
{
    MD_SLOT *s = &p->Slot[0];
    RDCUCL_STATUS st;
    *got = 0;
    s->X.Pipe = p->Handle; s->X.Buffer = s->Buffer;
    s->X.Length = len; s->X.Flags = RDCUCL_XF_SHORT_OK;
    s->X.Complete = UmpDone; s->X.Context = s;
    RdcuClEventReset(p->Inst->Host, &p->Ended);
    s->Busy = TRUE;
    st = RdcuClXferSubmit(&s->X);
    if (st != RDCUCL_OK) { s->Busy = FALSE; return st; }
    if (RdcuClEventWait(p->Inst->Host, &p->Ended, ms) != RDCUCL_WAIT_SIGNALLED) {
        st = RdcuClPipeCancel(p->Handle);
        if (st != RDCUCL_OK || s->Busy) {
            p->Inst->DiscoveryError = st != RDCUCL_OK ? st : RDCUCL_E_IO;
            return p->Inst->DiscoveryError;
        }
        if (p->Kept) return RDCUCL_E_KEPT;
        return RDCUCL_E_TIMEOUT;
    }
    st = s->X.Status;
    if (st == RDCUCL_E_STALL) (void)RdcuClPipeReset(p->Handle);
    if (st == RDCUCL_OK && s->X.Actual <= len) *got = s->X.Actual;
    return st;
}

/* UmpSend over the contract; context work, no lock, may wait. */
static void UmpSend(RDCUCL_INST *inst, ULONG w0, ULONG w1)
{
    MD_PIPE *p = &inst->OutPipe[0];
    ULONG got;
    UmpPut(p->Slot[0].Buffer, w0); UmpPut(p->Slot[0].Buffer + 4, w1);
    UmpPut(p->Slot[0].Buffer + 8, 0); UmpPut(p->Slot[0].Buffer + 12, 0);
    (void)UmpExchange(p, 16, 200, &got);
}

/* UmpCollect; context work, no lock, may wait. */
static void UmpCollect(RDCUCL_INST *inst, ULONG tries)
{
    MD_PIPE *p = &inst->InPipe[0];
    ULONG idle = 0, act, i, w[4];
    UCHAR mb[12], g;
    int k, nw;
    while (tries-- && idle < 2 && !inst->AnyKept && !inst->DiscoveryError) {
        if (UmpExchange(p, p->Size, 50, &act) != RDCUCL_OK || !act) {
            idle++;
            continue;
        }
        idle = 0;
        for (i = 0; i + 4 <= act;) {
            nw = RdcuMdUmpWords((UCHAR)(p->Slot[0].Buffer[i + 3] >> 4));
            if (i + 4 * nw > act) break;
            for (k = 0; k < nw; k++) w[k] = UmpWord(p->Slot[0].Buffer + i + 4 * k);
            i += 4 * nw;
            if ((w[0] >> 28) == 15) RdcuMdUmpToMidi(&inst->Ump, w, mb, &g);
        }
    }
}

/* UmpDiscover: GTBs, endpoint, blocks, protocol, ports in that order.
   Context: work; lock not held. May wait. */
static RDCUCL_STATUS UmpDiscover(RDCUCL_INST *inst)
{
    UCHAR g[160], setup[8] = {0x81, 6, 1, 0x26, 0, 0, 160, 0}, proto = 0;
    struct RdcuMdUmpFb gt[RDCUMD_MAXFB];
    const char *src;
    ULONG got = 0, k, j, n, outs = 0, ins = 0;
    int ngt;
    setup[4] = (UCHAR)inst->Info.Interface;
    if (RdcuClDevControl(inst->Dev, setup, g, sizeof(g), 1000, &got) != RDCUCL_OK || got > sizeof(g))
        got = 0;
    ngt = RdcuMdUmpGtbs(g, (int)got, gt, RDCUMD_MAXFB, &proto);
    if (inst->Info.OutPipes && inst->Info.InPipes) {
        UmpSend(inst, RDCUMD_UMP_EP_DISCOVERY0, RDCUMD_UMP_EP_DISCOVERY1);
        UmpCollect(inst, 8);
        if (inst->Ump.ver >= 0x11 && inst->Ump.fbs && !inst->AnyKept && !inst->DiscoveryError) {
            UmpSend(inst, RDCUMD_UMP_FB_DISCOVERY0, 0);
            UmpCollect(inst, 8 + 2 * inst->Ump.fbs);
        }
        if (inst->Ump.ver && (inst->Ump.caps & 1) && !inst->AnyKept && !inst->DiscoveryError) {
            UmpSend(inst, RDCUMD_UMP_CONFIG_MIDI1, 0);
            UmpCollect(inst, 8);
        }
    }
    if (inst->AnyKept) return RDCUCL_E_KEPT;
    if (inst->DiscoveryError) return inst->DiscoveryError;
    if (!inst->Ump.proto)
        inst->Ump.proto = (UCHAR)(inst->Ump.ver ? ((inst->Ump.caps & 1) ? 1 : 2) : proto ? proto : 1);
    n = RdcuMdUmpPorts(&inst->Ump, gt, ngt, RDCUMD_MAXFB, &src);
    if (!n) {
        n = 1;
        inst->Ump.fb[0].dir = 3; inst->Ump.fb[0].first = 0; inst->Ump.fb[0].num = 16;
    }
    for (j = 0; j < 16; j++) inst->InPipe[0].Port[j] = 0;
    inst->Info.Ump = 1;
    for (k = 0; k < n; k++) {
        inst->Map.Out[k].Cable = inst->Map.In[k].Cable = 0xFF;
    }
    for (k = 0; k < n; k++) {
        struct RdcuMdUmpFb *f = &inst->Ump.fb[k];
        if (f->first >= 16 || !f->num || f->num > 16 - f->first) continue;
        if ((f->dir & 1) && inst->Info.OutPipes) {
            inst->Map.Out[k].Pipe = 0; inst->Map.Out[k].Cable = f->first;
            inst->Info.OutputMask |= 1UL << k;
            (void)RdcuMdEncoderInit(&inst->OutPort[k].Encoder, f->first);
            outs++;
        }
        if ((f->dir & 2) && inst->Info.InPipes) {
            inst->Map.In[k].Pipe = 0; inst->Map.In[k].Cable = f->first;
            inst->Info.InputMask |= 1UL << k;
            for (j = f->first; j < (ULONG)f->first + f->num; j++)
                if (!inst->InPipe[0].Port[j]) inst->InPipe[0].Port[j] = (UCHAR)(k + 1);
            ins++;
        }
    }
    inst->Info.Outputs = inst->Map.Outputs = outs ? n : 0;
    inst->Info.Inputs = inst->Map.Inputs = ins ? n : 0;
    inst->Info.Names = n;
    inst->OutPipe[0].First = 0; inst->OutPipe[0].Ports = outs ? n : 0;
    return inst->Info.Names ? RDCUCL_OK : RDCUCL_E_PARAM;
}

/* Context: work; lock not held. Never waits. */
static void FreeInst(RDCUCL_INST *inst)
{
    RdcuClMemFree(inst->InPort);
    RdcuClMemFree(inst->OutPort);
    RdcuClMemFree(inst->Name);
    if (!inst->AnyKept)
        RdcuClMemFree(inst);
}

/* A setting index belongs to the MIDI settings table.
   Context: work; lock not held. May wait. */
static ULONG MdSetting(RDCUCL_INST *inst, ULONG index)
{
    ULONG value = 0;

    (void)RdcuMdConfigGet(inst, index, &value);
    return value;
}

/* The attach entry.
   Context: work; lock not held. May wait. */
RDCUCL_STATUS RdcuMdAttachAt(RDCUCL_HOST *host, RDCUCL_DEV *dev,
    ULONG interface_number, ULONG settings_base, RDCUCL_INST **out)
{
    RDCUCL_DEV_INFO info;
    RDCUMD_INTERFACE *iface;
    MD_TEXT *text;
    RDCUCL_INST *inst;
    RDCUCL_STATUS st;
    ULONG i;

    if ((RdcuClVersion() >> 16) != RDCUCL_CONTRACT_MAJOR)
        return RDCUCL_E_NOT_SUPPLIED;
    st = RdcuClDevInfo(dev, &info);
    if (st != RDCUCL_OK)
        return st;
    inst = (RDCUCL_INST *)RdcuClMemAlloc(sizeof(*inst));
    iface = (RDCUMD_INTERFACE *)RdcuClMemAlloc(sizeof(*iface));
    text = (MD_TEXT *)RdcuClMemAlloc(sizeof(*text));
    if (inst == NULL || iface == NULL || text == NULL) {
        RdcuClMemFree(inst);
        RdcuClMemFree(iface);
        RdcuClMemFree(text);
        return RDCUCL_E_NOMEM;
    }
    inst->Host = host;
    inst->SettingsBase = settings_base;
    inst->Dev = dev;
    st = RDCUCL_E_PARAM;
    inst->UmpMode = (BOOLEAN)(MdSetting(inst, 0) == 1 &&
                              IsMidi2(&info, interface_number, iface));
    if (!inst->UmpMode && !FindAlternate(&info, interface_number, iface))
        goto fail;
    inst->Info.Names = RdcuMdMapPorts(iface, &inst->Map);
    if (inst->Info.Names == 0)
        goto fail;
    inst->Info.Outputs = inst->Map.Outputs;
    inst->Info.Inputs = inst->Map.Inputs;
    inst->Info.OutPipes = inst->Map.OutPipes;
    inst->Info.InPipes = inst->Map.InPipes;
    inst->Info.Interface = iface->Number;
    inst->Info.Alternate = iface->Alternate;

    st = RDCUCL_E_NOMEM;
    if (inst->Info.Outputs != 0) {
        inst->OutPort = (MD_PORT *)RdcuClMemAlloc(inst->Info.Outputs * sizeof(MD_PORT));
        if (inst->OutPort == NULL)
            goto fail;
    }
    if (inst->Info.Inputs != 0) {
        inst->InPort = (MD_PORT *)RdcuClMemAlloc(inst->Info.Inputs * sizeof(MD_PORT));
        if (inst->InPort == NULL)
            goto fail;
    }
    inst->Name = (unsigned short (*)[32])RdcuClMemAlloc(inst->Info.Names * 32 * sizeof(unsigned short));
    if (inst->Name == NULL)
        goto fail;
    for (i = 0; i < inst->Info.Outputs; i++)
        (void)RdcuMdEncoderInit(&inst->OutPort[i].Encoder, inst->Map.Out[i].Cable);
    for (i = 0; i < PipeCount(inst); i++) {
        st = SetPipe(inst, PipeAt(inst, i), (BOOLEAN)(i < inst->Info.InPipes),
                     i < inst->Info.InPipes ? i : i - inst->Info.InPipes,
                     &info, iface);
        if (st != RDCUCL_OK)
            goto fail;
    }
    st = OpenPipes(inst);
    if (st != RDCUCL_OK) {
        ClosePipes(inst);
        goto fail;
    }
    if (inst->UmpMode) {
        st = UmpDiscover(inst);
        if (st != RDCUCL_OK) { ClosePipes(inst); goto fail; }
    }
    ReadNames(inst, text, info.Device);
    RdcuClMemFree(text);
    RdcuClMemFree(iface);
    *out = inst;
    RdcuClWakeWork(host);           /* Work starts the IN pipes */
    return RDCUCL_OK;

fail:
    RdcuClMemFree(text);
    RdcuClMemFree(iface);
    FreeInst(inst);
    return st;
}

/* The host has taken its notifications away (RdcuMdBind) before. It does
   not enter Detach while a reset of the device runs, nor a reset entry
   once Detach was entered (record 0002, section 11; record 0008, section
   22): MdResetEnd, the reset's drains and their completions would reach
   the instance freed here.
   Context: work; lock not held. May wait. */
static void MdDetach(RDCUCL_INST *inst)
{
    RDCUCL_TOKEN tok;

    tok = RdcuClLock(inst->Host);
    inst->Stop = TRUE;
    RdcuClUnlock(inst->Host, tok);
    ClosePipes(inst);
    FreeInst(inst);
}

/* ------------------------------------------------------------------ */
/* Device reset, suspend and resume                                   */
/* ------------------------------------------------------------------ */

/* The reset entries, inside RdcuClDevReset.
   Context: work; lock not held. May wait. */
static void MdResetBegin(RDCUCL_INST *inst)
{
    RDCUCL_TOKEN tok;
    ULONG n;

    tok = RdcuClLock(inst->Host);
    inst->Resetting = TRUE;
    for (n = 0; n < PipeCount(inst); n++)
        PipeAt(inst, n)->Handle = NULL;     /* the layer below closes them */
    RdcuClUnlock(inst->Host, tok);
    for (n = 0; n < PipeCount(inst); n++)
        Settle(PipeAt(inst, n));
}

/* Context: work; lock not held. May wait. */
static RDCUCL_STATUS MdResetRestore(RDCUCL_INST *inst)
{
    return OpenPipes(inst);
}

/* Context: work; lock not held. May wait. */
static void MdResetEnd(RDCUCL_INST *inst, RDCUCL_STATUS result)
{
    RDCUCL_TOKEN tok;
    MD_PIPE *p;
    ULONG n, in = 0, out = 0;
    UCHAR old_proto = inst->Ump.proto;

    /* ResetRestore admits control requests and pipe opens, not transfers.
       The gate is lifted here, while Resetting still blocks normal data. */
    if (result == RDCUCL_OK && inst->UmpMode && inst->Info.InPipes && inst->Info.OutPipes) {
        inst->DiscoveryError = RDCUCL_OK;
        inst->Ump.proto = 0;
        inst->Ump.ver = inst->Ump.caps = 0;
        UmpSend(inst, RDCUMD_UMP_EP_DISCOVERY0, RDCUMD_UMP_EP_DISCOVERY1);
        UmpCollect(inst, 8);
        if ((inst->Ump.caps & 1) && !inst->AnyKept && !inst->DiscoveryError) {
            UmpSend(inst, RDCUMD_UMP_CONFIG_MIDI1, 0);
            UmpCollect(inst, 8);
        }
        if (!inst->Ump.proto) inst->Ump.proto = inst->Ump.ver ? ((inst->Ump.caps & 1) ? 1 : 2) : old_proto;
        if (inst->AnyKept) result = RDCUCL_E_KEPT;
        else if (inst->DiscoveryError) result = inst->DiscoveryError;
    }
    if (result != RDCUCL_OK)
        ClosePipes(inst);
    tok = RdcuClLock(inst->Host);
    inst->Resetting = FALSE;
    if (result == RDCUCL_E_GONE)
        inst->Gone = TRUE;
    for (n = 0; n < PipeCount(inst); n++) {
        p = PipeAt(inst, n);
        p->Halted = FALSE;
        p->Retry = FALSE;
        p->Errors = 0;
        p->Dead = (BOOLEAN)(result != RDCUCL_OK || p->Kept || inst->Gone);
        if (!p->In)
            out |= Lose(p, 0);
        if (!p->Dead)
            continue;
        if (p->In)
            in |= PipePorts(p);
        else
            out |= PipePorts(p);
    }
    RdcuClUnlock(inst->Host, tok);
    RdcuClWakeWork(inst->Host);
    Notify(inst, TRUE, in);
    Notify(inst, FALSE, out);
}

/* Every transfer ended when it returns, and none submitted until Resume:
   RDCUCL_SUSPEND_QUIET, never KEEP, since nothing here checks that a device
   kept across a re-initialization is the one it had (record 0033,
   question 649); 0 while any transfer of the instance is kept, by this
   cancel or before, since the layer below may still reach it.
   Context: work; lock not held. May wait. */
static ULONG MdSuspend(RDCUCL_INST *inst)
{
    RDCUCL_TOKEN tok;
    RDCUCL_PIPE *handle;
    BOOLEAN kept;
    ULONG n;

    kept = FALSE;
    tok = RdcuClLock(inst->Host);
    inst->Paused = TRUE;
    RdcuClUnlock(inst->Host, tok);
    for (n = 0; n < PipeCount(inst); n++) {
        tok = RdcuClLock(inst->Host);
        handle = PipeAt(inst, n)->Handle;
        RdcuClUnlock(inst->Host, tok);
        Settle(PipeAt(inst, n));
        if (handle != NULL && RdcuClPipeCancel(handle) == RDCUCL_E_KEPT)
            kept = TRUE;
    }
    tok = RdcuClLock(inst->Host);
    if (inst->AnyKept)
        kept = TRUE;
    RdcuClUnlock(inst->Host, tok);
    return kept ? 0UL : RDCUCL_SUSPEND_QUIET;
}

/* As before whatever the hint: a device lost below shows by its transfers'
   ends and the host's detach (record 0033, question 649).
   Context: work; lock not held. Never waits. */
static RDCUCL_STATUS MdResume(RDCUCL_INST *inst, ULONG hint)
{
    RDCUCL_TOKEN tok;

    tok = RdcuClLock(inst->Host);
    inst->Paused = FALSE;
    RdcuClUnlock(inst->Host, tok);
    RdcuClWakeWork(inst->Host);
    (void)hint;
    return RDCUCL_OK;
}

/* ------------------------------------------------------------------ */
/* The upward interface                                               */
/* ------------------------------------------------------------------ */

/* Context: deferred, work; lock not held. Never waits (rdcumden.h). */
void RdcuMdGetInfo(RDCUCL_INST *inst, RDCUMD_INFO *info)
{
    *info = inst->Info;
}

/* Context: deferred, work; lock not held. Never waits (rdcumden.h). */
void RdcuMdGetStats(RDCUCL_INST *inst, RDCUMD_STATS *stats)
{
    RDCUCL_TOKEN tok;

    tok = RdcuClLock(inst->Host);
    *stats = inst->Stats;
    RdcuClUnlock(inst->Host, tok);
}

/* Context: deferred, work; lock not held. Never waits (rdcumden.h). */
BOOLEAN RdcuMdGetName(RDCUCL_INST *inst, ULONG n, unsigned short name[32])
{
    ULONG i;

    if (n >= inst->Info.Names)
        return FALSE;
    for (i = 0; i < 32; i++)
        name[i] = inst->Name[n][i];
    return TRUE;
}

/* Context: work; lock not held. May wait (rdcumden.h). */
RDCUCL_STATUS RdcuMdBind(RDCUCL_INST *inst, BOOLEAN input, ULONG port,
                         RDCUMD_NOTIFY notify, PVOID context)
{
    MD_PORT *q = PortAt(inst, input, port);
    RDCUCL_TOKEN tok;
    ULONG calls;

    if (q == NULL) {
        if (notify == NULL && port < inst->Info.Names) return RDCUCL_OK;
        return RDCUCL_E_PARAM;
    }
    tok = RdcuClLock(inst->Host);
    q->Notify = notify;
    q->Context = context;
    RdcuClUnlock(inst->Host, tok);
    while (notify == NULL) {
        tok = RdcuClLock(inst->Host);
        calls = q->Calls;
        RdcuClUnlock(inst->Host, tok);
        if (calls == 0)
            break;
        Pause(inst);
    }
    return RDCUCL_OK;
}

/* Takes the packets of one port out of what its pipe keeps to send
   again; returns how many. The transfer is not in flight.
   Context: work; lock held. Never waits. */
static ULONG DropKept(MD_PIPE *p, ULONG port)
{
    UCHAR *b = p->Slot[0].Buffer;
    ULONG k, n = 0, i, dropped;

    for (k = 0; k < p->Packets; k++) {
        if (p->Owner[k] == port)
            continue;
        for (i = 0; i < 4; i++)
            b[4 * n + i] = b[4 * k + i];
        p->Owner[n] = p->Owner[k];
        n++;
    }
    dropped = p->Packets - n;
    p->Packets = n;
    return dropped;
}

/* An output port has left RUN: until no transfer that can hold its bytes
   is in flight, and none is kept to be sent again. Those of a PAUSE are
   lost, those of a STOP were to be dropped.
   Context: work; lock not held. May wait. */
static void DrainOut(MD_PIPE *p, ULONG port, BOOLEAN stop)
{
    RDCUCL_INST *inst = p->Inst;
    RDCUCL_TOKEN tok;
    RDCUCL_PIPE *handle;
    ULONG seq, waited = RDCUCL_WAIT_SIGNALLED, dropped = 0;
    BOOLEAN busy;

    tok = RdcuClLock(inst->Host);
    seq = p->Seq;
    for (;;) {
        /* a kept transfer never ends: its memory stays the layer below's */
        busy = (BOOLEAN)(p->Slot[0].Busy && !p->Kept && p->Seq == seq);
        if (!busy || waited != RDCUCL_WAIT_SIGNALLED)
            break;
        RdcuClEventReset(inst->Host, &p->Ended);
        RdcuClUnlock(inst->Host, tok);
        waited = RdcuClEventWait(inst->Host, &p->Ended, RDCUMD_OUT_MS);
        tok = RdcuClLock(inst->Host);
    }
    handle = p->Handle;
    if (busy && handle != NULL) {
        p->Cancelling = TRUE;
        RdcuClUnlock(inst->Host, tok);
        CancelOut(p, handle);
        tok = RdcuClLock(inst->Host);
    }
    /* A cancel refused by a device reset beside this call (RDCUCL_E_BUSY),
       or no pipe to cancel on: the reset's own drain ends the transfer. */
    while (p->Slot[0].Busy && !p->Kept && p->Seq == seq) {
        RdcuClUnlock(inst->Host, tok);
        Pause(inst);
        tok = RdcuClLock(inst->Host);
    }
    if (!p->Slot[0].Busy && !p->Kept)
        dropped = DropKept(p, port);
    if (!stop && dropped != 0) {
        inst->OutPort[port].Lost += dropped;
        inst->Stats.OutLost += dropped;
    }
    RdcuClUnlock(inst->Host, tok);
    if (!stop && dropped != 0)
        Notify(inst, FALSE, 1UL << port);
}

/* Context: work; lock not held. May wait (rdcumden.h). */
RDCUCL_STATUS RdcuMdSetState(RDCUCL_INST *inst, BOOLEAN input, ULONG port,
                             ULONG state)
{
    MD_PORT *q = PortAt(inst, input, port);
    MD_PIPE *p;
    RDCUCL_TOKEN tok;
    RDCUCL_STATUS st = RDCUCL_OK;
    BOOLEAN drain = FALSE;

    if (q == NULL || state > RDCUMD_RUN)
        return RDCUCL_E_PARAM;
    p = input ? &inst->InPipe[inst->Map.In[port].Pipe]
              : &inst->OutPipe[inst->Map.Out[port].Pipe];
    tok = RdcuClLock(inst->Host);
    if (state == RDCUMD_RUN) {
        if (inst->Stop || inst->Gone) {
            st = RDCUCL_E_GONE;
        } else {
            q->Run = TRUE;
            if (p->Dead && !p->Kept && p->Handle != NULL && !inst->Resetting) {
                p->Dead = FALSE;
                p->Errors = 0;
                p->Retry = FALSE;
                p->Halted = TRUE;
                p->RetryAt = RdcuClClockMs();
            }
            RdcuClWakeWork(inst->Host);
        }
    } else {
        q->Run = FALSE;
        if (state == RDCUMD_STOP) {
            q->Head = 0;
            q->Count = 0;
            if (!input)
                (void)RdcuMdEncoderInit(&q->Encoder, inst->Map.Out[port].Cable);
        }
        drain = (BOOLEAN)!input;
    }
    RdcuClUnlock(inst->Host, tok);
    if (drain)
        DrainOut(p, port, (BOOLEAN)(state == RDCUMD_STOP));
    return st;
}

/* Context: deferred, work; lock not held. Never waits (rdcumden.h). */
RDCUCL_STATUS RdcuMdWrite(RDCUCL_INST *inst, ULONG port, const UCHAR *bytes,
                          ULONG size, ULONG *used)
{
    MD_PORT *q = PortAt(inst, FALSE, port);
    MD_PIPE *p;
    RDCUCL_TOKEN tok;
    ULONG i, n;

    *used = 0;
    if (q == NULL)
        return RDCUCL_E_PARAM;
    p = &inst->OutPipe[inst->Map.Out[port].Pipe];
    tok = RdcuClLock(inst->Host);
    if (inst->Stop || inst->Gone || p->Dead) {
        RdcuClUnlock(inst->Host, tok);
        return RDCUCL_E_GONE;
    }
    n = q->Run ? RDCUMD_RING - q->Count : 0;
    if (n >= size)
        n = size;
    else
        n &= ~3UL;
    for (i = 0; i < n; i++)
        q->Ring[(q->Head + q->Count + i) % RDCUMD_RING] = bytes[i];
    q->Count += n;
    *used = n;
    RdcuClUnlock(inst->Host, tok);
    if (n != 0)
        StartOut(p);
    return RDCUCL_OK;
}

/* Context: deferred, work; lock not held. Never waits (rdcumden.h). */
RDCUCL_STATUS RdcuMdRead(RDCUCL_INST *inst, ULONG port, UCHAR *bytes,
                         ULONG size, ULONG *used)
{
    MD_PORT *q = PortAt(inst, TRUE, port);
    RDCUCL_TOKEN tok;
    ULONG i, n;

    *used = 0;
    if (q == NULL)
        return RDCUCL_E_PARAM;
    tok = RdcuClLock(inst->Host);
    n = q->Run ? q->Count : 0;
    if (n > size)
        n = size;
    for (i = 0; i < n; i++)
        bytes[i] = q->Ring[(q->Head + i) % RDCUMD_RING];
    q->Head = (q->Head + n) % RDCUMD_RING;
    q->Count -= n;
    *used = n;
    RdcuClUnlock(inst->Host, tok);
    return RDCUCL_OK;
}

/* Context: deferred, work; lock not held. Never waits (rdcumden.h). */
ULONG RdcuMdLost(RDCUCL_INST *inst, BOOLEAN input, ULONG port)
{
    MD_PORT *q = PortAt(inst, input, port);
    RDCUCL_TOKEN tok;
    ULONG n;

    if (q == NULL)
        return 0;
    tok = RdcuClLock(inst->Host);
    n = q->Lost;
    RdcuClUnlock(inst->Host, tok);
    return n;
}

/* Context: work; lock not held. May wait. */
RDCUCL_STATUS RdcuMdConfigGet(RDCUCL_INST *inst, ULONG index, ULONG *value)
{
    if (index > 0xFFFFFFFFUL - inst->SettingsBase)
        return RDCUCL_E_PARAM;
    return RdcuClConfigGet(inst->Host, inst->SettingsBase + index, value);
}

/* Context: work; lock not held. May wait. Standalone settings base. */
static RDCUCL_STATUS MdAttach(RDCUCL_HOST *host, RDCUCL_DEV *dev,
    ULONG interface_number, RDCUCL_INST **out)
{
    return RdcuMdAttachAt(host, dev, interface_number, 0, out);
}

const RDCUCL_CLASS RdcuMdClass = {
    RDCUCL_CONTRACT_VERSION, "midi",
    MdMatch, 1,
    MdSettings, 1,
    MdAttach, MdDetach, MdWork, MdDeferred,
    MdResetBegin, MdResetRestore, MdResetEnd,
    MdSuspend, MdResume
};
