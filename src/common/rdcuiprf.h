/*
 * rdcuiprf.h - own-IOS performance snapshots, in ticks until published.
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUIPRF_H
#define RDCUIPRF_H

#include "rdcuiotr.h"
#include "rdcuver.h"

#define IP_LINE 111
#define IP_VERSION 1UL

typedef struct {
    RDCU_IOTICK Pieces, Bytes, Urbs, Uses;
    ULONG MinUrbs, MaxUrbs;
    RDCU_IOTICK Size[6];
} IP_DIR;

typedef struct {
    IP_DIR Dir[2];
    RDCU_IOTICK Event[RDCU_IP_EVENTS];
    RDCU_IOTICK Leg[6];
    RDCU_IOT_ACC Phase[RDCU_IOT_PHASES];
} IP_COUNTS;

typedef struct {
    ULONG LastPiece, LastWrite, Outstanding;
    int Active, IdleWritten, Changed, Finished;
} IP_CADENCE;

static void IpPiece(IP_DIR *d, ULONG bytes)
{
    ULONG bucket = 0, bound = 4096UL;

    while (bucket < 5 && bytes > bound) {
        bound <<= 1;
        bucket++;
    }
    d->Pieces++;
    d->Bytes += bytes;
    d->Size[bucket]++;
}

static void IpUrbs(IP_DIR *d, ULONG urbs)
{
    if (d->Uses == 0 || urbs < d->MinUrbs) {
        d->MinUrbs = urbs;
    }
    if (urbs > d->MaxUrbs) {
        d->MaxUrbs = urbs;
    }
    d->Urbs += urbs;
    d->Uses++;
}

/* The thresholds are ceiling ticks for the strict microsecond bounds. */
static void IpLeg(IP_COUNTS *c, RDCU_IOTICK ticks, const RDCU_IOTICK *limits)
{
    ULONG i = 0;

    while (i < 5 && ticks >= limits[i]) {
        i++;
    }
    c->Leg[i]++;
}

/* Both times are modulo 32 bits, from the interrupt-time clock. */
static void IpActivity(IP_CADENCE *c, ULONG now)
{
    c->LastPiece = now;
    c->Active = 1;
    c->IdleWritten = 0;
    c->Changed = 1;
}

static int IpDue(IP_CADENCE *c, ULONG now, int final, int flush)
{
    int idle;

    if (c->Finished) {
        return 0;
    }
    idle = c->Active && c->Outstanding == 0 && now - c->LastPiece >= 2000UL;
    if (!final && !flush && (!c->Active ||
        (idle ? c->IdleWritten : !c->Changed || now - c->LastWrite < 5000UL))) {
        return 0;
    }
    c->LastWrite = now;
    c->IdleWritten = idle;
    c->Changed = 0;
    return 1;
}

/* The quotient fits whenever its result fits; scale only the remainder. */
static RDCU_IOTICK IpUs(RDCU_IOTICK ticks, ULONG hz)
{
    RDCU_IOTICK sec;

    if (hz == 0) {
        return 0;
    }
    sec = ticks / hz;
    if (sec > ((RDCU_IOTICK)-1 - 999999UL) / 1000000UL) {
        return (RDCU_IOTICK)-1;
    }
    return sec * 1000000UL + (ticks % hz) * 1000000UL / hz;
}

typedef struct {
    char *At, *End;
} IP_WRITER;

static void IpText(IP_WRITER *w, const char *s)
{
    while (*s != 0 && w->At != w->End) {
        *w->At++ = *s++;
    }
    *w->At = 0;
}

static void IpNumber(IP_WRITER *w, const char *key, RDCU_IOTICK value)
{
    char digits[20];
    ULONG n = 0;

    IpText(w, key);
    do {
        digits[n++] = (char)('0' + value % 10);
        value /= 10;
    } while (value != 0);
    while (n != 0 && w->At != w->End) {
        *w->At++ = digits[--n];
    }
    *w->At = 0;
}

static const char *const IpPhases[RDCU_IOT_PHASES] = {
    "in", "p", "x", "d", "s", "cb", "g", "reserve", "refill", "pause",
    "lateness", "h", "d-return", "submit-send", "send-irp", "irp-dpc",
    "dpc-engine", "idle", "ios-turn"
};

#define IP_LINES (16 + RDCU_IOT_PHASES)

static void IpLine(char *line, ULONG i, const IP_COUNTS *c, ULONG hz, ULONG seq,
                   int uas)
{
    const RDCU_IOTICK *e = c->Event;
    const IP_DIR *d = &c->Dir[i & 1];
    IP_WRITER w;
    RDCU_IOTICK pieces = c->Dir[0].Pieces + c->Dir[1].Pieces;

    w.At = line;
    w.End = line + IP_LINE - 1;
    switch (i) {
    case 0:
        IpText(&w, uas ? "ioperf image=rdcuas.sys" : "ioperf image=rdcumsc.sys");
        IpText(&w, " version=" RDCU_VERSION_STRING);
        IpNumber(&w, " hz=", hz);
        IpNumber(&w, " seq=", seq);
        break;
    case 1:
    case 2:
        IpText(&w, i == 1 ? "read" : "write");
        d = &c->Dir[i - 1];
        IpNumber(&w, " pieces=", d->Pieces);
        IpNumber(&w, " bytes=", d->Bytes);
        break;
    case 3:
        IpNumber(&w, "ios turns=", e[RDCU_IP_IOS]);
        IpNumber(&w, " kicks=", e[RDCU_IP_KICK]);
        IpNumber(&w, " relay=", e[RDCU_IP_RELAY]);
        break;
    case 4:
        IpNumber(&w, "continue arms=", e[RDCU_IP_ARM]);
        IpNumber(&w, " expires=", e[RDCU_IP_EXPIRE]);
        IpNumber(&w, " inline=", e[RDCU_IP_INLINE]);
        break;
    case 5:
        IpNumber(&w, "adapter runs=", e[RDCU_IP_ADAPTER]);
        IpNumber(&w, " slots=", e[RDCU_IP_SLOTS]);
        IpNumber(&w, " max-slots=", e[RDCU_IP_SLOT_MAX]);
        break;
    case 6:
        IpNumber(&w, "worker turns=", e[RDCU_IP_WORK]);
        IpNumber(&w, " deferred=", e[RDCU_IP_DEFER]);
        IpNumber(&w, " refill=", e[RDCU_IP_REFILL]);
        break;
    case 7:
        IpNumber(&w, "retry busy10=", e[RDCU_IP_BUSY]);
        IpNumber(&w, " retry10=", e[RDCU_IP_RETRY]);
        IpNumber(&w, " bridge10=", e[RDCU_IP_BRIDGE]);
        break;
    case 8:
        IpNumber(&w, "hops-per-piece thousandths=",
                     pieces ? ((e[RDCU_IP_IOS] + e[RDCU_IP_RELAY_RUN] +
                         e[RDCU_IP_ADAPTER]) * 1000UL) / pieces : 0);
        IpNumber(&w, " relay-runs=", e[RDCU_IP_RELAY_RUN]);
        break;
    case 9:
    case 10:
        d = &c->Dir[i - 9];
        IpNumber(&w, i == 9 ? "read-data-urbs min=" : "write-data-urbs min=", d->MinUrbs);
        IpNumber(&w, " max=", d->MaxUrbs);
        IpNumber(&w, " avg1000=", d->Uses ? d->Urbs * 1000UL / d->Uses : 0);
        IpNumber(&w, " pieces=", d->Uses);
        break;
    case 11:
    case 12:
        IpNumber(&w, i == 11 ? "read-size <=4k=" : "write-size <=4k=", d->Size[0]);
        IpNumber(&w, " <=8k=", d->Size[1]);
        IpNumber(&w, " <=16k=", d->Size[2]);
        break;
    case 13:
    case 14:
        IpNumber(&w, i == 13 ? "read-size <=32k=" : "write-size <=32k=", d->Size[3]);
        IpNumber(&w, " <=64k=", d->Size[4]);
        IpNumber(&w, " >64k=", d->Size[5]);
        break;
    case 15:
        IpText(&w, "hcd-split n/a");
        break;
    default:
        i -= 16;
        IpText(&w, IpPhases[i]);
        IpNumber(&w, " n=", c->Phase[i].Count);
        IpNumber(&w, " sum-us=", IpUs(c->Phase[i].Sum, hz));
        IpNumber(&w, " max-us=", IpUs(c->Phase[i].Max, hz));
        break;
    }
}

#define IP_TOTAL_LINES (IP_LINES + 3)

static void IpSnapshotLine(char *line, ULONG i, const IP_COUNTS *c, ULONG hz,
                           ULONG seq, int uas)
{
    IP_WRITER w;

    w.At = line;
    w.End = line + IP_LINE - 1;
    if (i < IP_LINES) {
        IpLine(line, i, c, hz, seq, uas);
    } else if (i == IP_LINES) {
        IpNumber(&w, "data-leg-us lt250=", c->Leg[0]);
        IpNumber(&w, " lt500=", c->Leg[1]);
        IpNumber(&w, " lt1000=", c->Leg[2]);
    } else if (i == IP_LINES + 1) {
        IpNumber(&w, "data-leg-us lt2000=", c->Leg[3]);
        IpNumber(&w, " lt5000=", c->Leg[4]);
        IpNumber(&w, " ge5000=", c->Leg[5]);
    } else {
        IpNumber(&w, "registry open-fail=", c->Event[RDCU_IP_OPEN_FAIL]);
        IpNumber(&w, " write-fail=", c->Event[RDCU_IP_WRITE_FAIL]);
    }
}
#endif
