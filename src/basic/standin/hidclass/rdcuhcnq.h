/*
 * rdcuhcnq.h - the queue of input records a port device of Windows NT 3.1
 * to 4.0 keeps for its class driver (design record 0032, section 4.3):
 * arithmetic alone, no kernel call and no kit header, so that the host
 * test tests/host/rdcuhcnt.c compiles this file as it stands.
 *
 * Carried from rdc-usb-windows, src/nt/ntinq.h (its design record 0006,
 * section 11.10), where it was written new, not from WINUSB 1.4; renamed
 * (NT_INQ to RDCUHC_INQ, NtInq to RdcuHcInq), every rule the same. A record
 * is Rec bytes, copied whole; the queue does not know its layout, but asks
 * Keep whether a record must not be lost (a key break, a button or wheel
 * change).
 *
 * The records at the head that a deliverer has copied out and offered to
 * the class driver are "in flight" until RdcuHcInqTaken says how many it
 * took; they are never dropped, so that RdcuHcInqTaken removes exactly the
 * records that were offered.
 *
 * Every function here may be called in any context; the caller holds the
 * port's input lock around each call (rdcuhcnp.c), and no other lock. The
 * functions are static, so they are given only to a file that defines
 * RDCUHC_INQ_FUNCTIONS before it includes this one; the others see the
 * type alone.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#ifndef RDCUHCNQ_H
#define RDCUHCNQ_H

typedef struct RdcuHcInqS {
    unsigned char  *Buf;            /* Size records of Rec bytes */
    unsigned long   Rec;
    unsigned long   Size;
    unsigned long   Head;           /* index of the oldest record */
    unsigned long   Count;
    unsigned long   InFlight;       /* the first InFlight records, offered and not yet answered */
    unsigned long   Dropped;        /* records lost to a full queue, counted */
    int           (*Keep)(const void *Record);
} RDCUHC_INQ;

#ifdef RDCUHC_INQ_FUNCTIONS

static void RdcuHcInqInit(RDCUHC_INQ *Q, void *Buf, unsigned long Rec, unsigned long Size, int (*Keep)(const void *))
{
    Q->Buf = (unsigned char *)Buf;
    Q->Rec = Rec;
    Q->Size = Size;
    Q->Head = 0;
    Q->Count = 0;
    Q->InFlight = 0;
    Q->Dropped = 0;
    Q->Keep = Keep;
}

/* the record at position I from the head (I < Count) */
static unsigned char *RdcuHcInqAt(RDCUHC_INQ *Q, unsigned long I)
{
    return Q->Buf + ((Q->Head + I) % Q->Size) * Q->Rec;
}

static void RdcuHcInqCopy(unsigned char *D, const unsigned char *S, unsigned long N)
{
    while (N-- != 0) {
        *D++ = *S++;
    }
}

/* removes the record at position I, I >= InFlight, keeping the order of
   the others */
static void RdcuHcInqRemoveAt(RDCUHC_INQ *Q, unsigned long I)
{
    for (; I + 1 < Q->Count; I++) {
        RdcuHcInqCopy(RdcuHcInqAt(Q, I), RdcuHcInqAt(Q, I + 1), Q->Rec);
    }
    Q->Count--;
}

/*
 * Appends one record. When the queue is full, one record is lost, in this
 * order of choice: the oldest record not in flight that Keep lets go; else
 * the new record, if Keep lets it go; else the oldest record not in flight;
 * else (every record in flight) the new one. Returns 1 when nothing was
 * lost, 0 when a record was.
 */
static int RdcuHcInqPut(RDCUHC_INQ *Q, const void *Record)
{
    unsigned long i;

    if (Q->Size == 0) {
        Q->Dropped++;
        return 0;
    }
    if (Q->Count == Q->Size) {
        for (i = Q->InFlight; i < Q->Count; i++) {
            if (!Q->Keep(RdcuHcInqAt(Q, i))) {
                break;
            }
        }
        if (i == Q->Count) {
            if (!Q->Keep(Record) || Q->InFlight == Q->Count) {
                Q->Dropped++;
                return 0;
            }
            i = Q->InFlight;
        }
        RdcuHcInqRemoveAt(Q, i);
        Q->Dropped++;
        RdcuHcInqCopy(RdcuHcInqAt(Q, Q->Count), (const unsigned char *)Record, Q->Rec);
        Q->Count++;
        return 0;
    }
    RdcuHcInqCopy(RdcuHcInqAt(Q, Q->Count), (const unsigned char *)Record, Q->Rec);
    Q->Count++;
    return 1;
}

/*
 * Copies up to Max records from the head into Out, in order, and marks
 * them in flight. Returns how many; 0 when the queue is empty or records
 * are already in flight (one deliverer at a time).
 */
static unsigned long RdcuHcInqOffer(RDCUHC_INQ *Q, void *Out, unsigned long Max)
{
    unsigned long n = Q->Count < Max ? Q->Count : Max;
    unsigned long i;

    if (Q->InFlight != 0) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        RdcuHcInqCopy((unsigned char *)Out + i * Q->Rec, RdcuHcInqAt(Q, i), Q->Rec);
    }
    Q->InFlight = n;
    return n;
}

/*
 * The class driver took Taken of the records in flight: they leave the
 * head; the others stay, in order, to be offered again. A count above
 * what was offered is taken as all of them. Returns how many left.
 */
static unsigned long RdcuHcInqTaken(RDCUHC_INQ *Q, unsigned long Taken)
{
    if (Q->Size == 0) {
        return 0;
    }
    if (Taken > Q->InFlight) {
        Taken = Q->InFlight;
    }
    Q->Head = (Q->Head + Taken) % Q->Size;
    Q->Count -= Taken;
    Q->InFlight = 0;
    return Taken;
}

#endif /* RDCUHC_INQ_FUNCTIONS */

#endif
