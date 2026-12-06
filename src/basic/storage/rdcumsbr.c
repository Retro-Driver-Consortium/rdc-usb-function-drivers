/*
 * Pure checks and state changes for record 0049, section 14.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include "rdcumsbr.h"
#include "rdcumsip.h"

const RDCU_MSBV_LINK *RdcuMsBrLink(const void *Table, ULONG Available)
{
    const RDCU_MSBV_LINK *link = (const RDCU_MSBV_LINK *)Table;

    if (link == NULL || Available < 2 * sizeof(ULONG) ||
        link->Version != RDCU_MSBV_VERSION || link->Size != RDCU_MSBV_LINK_SIZE ||
        link->Size > Available ||
        (link->Capabilities & RDCU_MSBV_BOOT_CAPS) != RDCU_MSBV_BOOT_CAPS ||
        !link->Takeover || !link->Publish || !link->EnumerationEnd || !link->Withdraw ||
        !link->Reserve || !link->Resume || !link->IosActive || !link->Shutdown ||
        !link->Reverse || !link->CriticalExit) {
        return NULL;
    }
    return link;
}

static int BrMatch(const RDCU_MSBV_MATCH *Match)
{
    return Match != NULL && Match->Session != 0 && Match->Serial != 0 &&
           Match->Id.Device < 32 && Match->Id.Function < 8 && Match->Id.Reserved == 0 &&
           Match->Bios >= 0x80UL && Match->Bios <= 0xFFUL && Match->Lun < 16 &&
           Match->Letter >= 'A' && Match->Letter <= 'Z';
}

ULONG RdcuMsBrReserve(RDCUMS_BR *Route, const RDCU_MSBV_LINK *Link, const RDCU_MSBV_PDO *Pdo)
{
    RDCU_MSBV_MATCH match = {{0, 0, 0, 0, 0, 0}, 0, 0, 0, 0, 0, 0, 0};
    ULONG result;

    if (Route->State != RDCUMS_BR_NONE) {
        return RDCU_MSBV_REFUSED;
    }
    if (Link == NULL) {
        return RDCU_MSBV_NOT_OURS;
    }
    if (Pdo == NULL || Pdo->Version != RDCU_MSBV_VERSION || Pdo->Size != sizeof(*Pdo) ||
        Pdo->Controller == NULL || Pdo->Device == NULL || Pdo->Serial == 0) {
        return RDCU_MSBV_REFUSED;
    }
    result = Link->Reserve(Pdo, &match);
    if (result != RDCU_MSBV_ACCEPTED) {
        return result == RDCU_MSBV_NOT_OURS ? result : RDCU_MSBV_REFUSED;
    }
    if (!BrMatch(&match) || match.Serial != Pdo->Serial) {
        /* An accepted reservation may have closed the previous path. */
        Route->State = RDCUMS_BR_FAULTED;
        return RDCU_MSBV_REFUSED;
    }
    Route->Match = match;
    Route->Pending = 0;
    Route->Failed = 0;
    Route->Flushed = 0;
    Route->State = RDCUMS_BR_RESERVED;
    return RDCU_MSBV_ACCEPTED;
}

int RdcuMsBrResume(RDCUMS_BR *Route, const RDCU_MSBV_LINK *Link,
                   RDCU_MSBV_SERVICE Service, void *Context)
{
    if (Route->State != RDCUMS_BR_RESERVED || Link == NULL) {
        return 0;
    }
    if (Link->Resume(&Route->Match, Service != NULL ? 1UL : 0UL, Service, Context) !=
        RDCU_MSBV_ACCEPTED) {
        /* If the route still has a usable owner, the caller can retry the
           commit or let the VxD reopen its original path. */
        return 0;
    }
    Route->State = Service != NULL ? RDCUMS_BR_BOUND : RDCUMS_BR_NONE;
    return 1;
}

ULONG RdcuMsBrBind(RDCUMS_BR *Route, const RDCU_MSBV_LINK *Link,
                  const RDCU_MSBV_PDO *Pdo, RDCUMS_BR_OPEN Open,
                  RDCUMS_BR_CLOSE Close, RDCU_MSBV_SERVICE Service, void *Context)
{
    ULONG result;

    if (Open == NULL || Close == NULL || Service == NULL) {
        return RDCU_MSBV_REFUSED;
    }
    result = RdcuMsBrReserve(Route, Link, Pdo);
    if (result != RDCU_MSBV_ACCEPTED) {
        return result;
    }
    if (Open(Context, &Route->Match) && RdcuMsBrResume(Route, Link, Service, Context)) {
        return RDCU_MSBV_ACCEPTED;
    }
    if (!Close(Context) || !RdcuMsBrResume(Route, Link, NULL, NULL)) {
        Route->State = RDCUMS_BR_FAULTED;
    }
    return RDCU_MSBV_REFUSED;
}

int RdcuMsBrActive(RDCUMS_BR *Route, const RDCU_MSBV_LINK *Link, ULONG Letter, ULONG LbaLow, ULONG LbaHigh)
{
    if (Route->State != RDCUMS_BR_BOUND || Link == NULL || Letter != Route->Match.Letter ||
        LbaLow != Route->Match.LbaLow || LbaHigh != Route->Match.LbaHigh ||
        Link->IosActive(&Route->Match) != RDCU_MSBV_ACCEPTED) {
        return 0;
    }
    Route->State = RDCUMS_BR_ACTIVE;
    return 1;
}

int RdcuMsBrVolume(RDCUMS_BR *Route, const RDCU_MSBV_LINK *Link,
                   const void *Physical, const void *Logical, const void *Owner,
                   unsigned int Drive, unsigned int Designator, ULONG Partition)
{
    return Physical != NULL && Logical != NULL && Logical != Physical &&
           Owner == Physical && Drive == Designator && Drive < 26 &&
           RdcuMsBrActive(Route, Link, Drive + 'A', Partition, 0);
}

int RdcuMsBrBeginIo(RDCUMS_BR *Route)
{
    if ((Route->State != RDCUMS_BR_BOUND && Route->State != RDCUMS_BR_ACTIVE &&
         Route->State != RDCUMS_BR_POLLED) || Route->Pending == 0xFFFFFFFFUL) {
        return 0;
    }
    Route->Pending++;
    return 1;
}

void RdcuMsBrEndIo(RDCUMS_BR *Route, int Success)
{
    if (Route->Pending == 0) {
        Route->Failed = 1;
        return;
    }
    Route->Pending--;
    if (!Success) {
        Route->Failed = 1;
    }
}

int RdcuMsBrDrain(RDCUMS_BR *Route, int Final)
{
    if (Final && Route->State == RDCUMS_BR_POLLED) {
        Route->Flushed = 0;
        Route->State = RDCUMS_BR_FINAL;
        return 1;
    }
    if (!Final && Route->State == RDCUMS_BR_ACTIVE) {
        Route->Flushed = 0;
        Route->State = RDCUMS_BR_DRAINING;
        return 1;
    }
    return 0;
}

int RdcuMsBrReverse(RDCUMS_BR *Route, const RDCU_MSBV_LINK *Link,
                    RDCU_MSBV_SERVICE *Service, void **Context)
{
    RDCU_MSBV_SERVICE service = NULL;
    void *context = NULL;
    ULONG answer;

    if (Route->State != RDCUMS_BR_DRAINING || Route->Pending != 0 ||
        Service == NULL || Context == NULL) {
        return 0;
    }
    if (!Route->Flushed || Route->Failed || Link == NULL) {
        Route->State = RDCUMS_BR_ACTIVE;
        return 0;
    }
    answer = Link->Reverse(&Route->Match, &service, &context);
    if (answer == RDCU_MSBV_REFUSED) {
        Route->State = RDCUMS_BR_ACTIVE;
        return 0;
    }
    if (answer != RDCU_MSBV_ACCEPTED || service == NULL) {
        Route->State = RDCUMS_BR_FAULTED;
        return 0;
    }
    *Service = service;
    *Context = context;
    Route->State = RDCUMS_BR_POLLED;
    return 1;
}

int RdcuMsBrFlush(RDCUMS_BR *Route, RDCU_MSBV_SERVICE Service, void *Context)
{
    static const RDCU_MSBV_REQUEST flush = {RDCU_MSBV_FLUSH, 0, 0, 0, NULL, 0};

    if ((Route->State != RDCUMS_BR_DRAINING && Route->State != RDCUMS_BR_FINAL) ||
        Route->Pending != 0 || Route->Failed || Service == NULL) {
        return 0;
    }
    Route->Flushed = Service(Context, &flush) == RDCU_MSBV_ACCEPTED;
    return Route->Flushed != 0;
}

int RdcuMsBrDrained(const RDCUMS_BR *Route)
{
    return Route->State == RDCUMS_BR_FINAL && !Route->Failed &&
           Route->Pending == 0 && Route->Flushed;
}

int RdcuMsBrFinish(RDCUMS_BR *Route, const RDCU_MSBV_LINK *Link)
{
    if (!RdcuMsBrDrained(Route) || Link == NULL) {
        return 0;
    }
    /* The VxD can have attempted Stop even when the call fails. */
    Route->State = RDCUMS_BR_DONE;
    if (Link->CriticalExit(&Route->Match) != RDCU_MSBV_ACCEPTED) {
        Route->State = RDCUMS_BR_FAULTED;
        return 0;
    }
    return 1;
}

int RdcuMsBrExit(RDCUMS_BR *Route, const RDCU_MSBV_LINK *Link,
                 RDCU_MSBV_SERVICE Service, void *Context, RDCUMS_BR_BYTE Out)
{
    if (Route->Pending != 0 || !RdcuMsBrDrain(Route, 1)) {
        return 0;
    }
    if (!RdcuMsBrFlush(Route, Service, Context)) {
        Route->State = RDCUMS_BR_FAULTED;
        return 0;
    }
    RdcuMsBrLine(&Route->Match, RDCUMS_BR_LATE_DRAINED, Out);
    return RdcuMsBrFinish(Route, Link);
}

unsigned int RdcuMsBrRequest(RDCUMS_BR *Route, RDCU_MSBV_SERVICE Service, void *Context,
                             const RDCUMS_IP_IOR *Ior, ULONG MaxXfer)
{
    RDCU_MSBV_REQUEST request = {RDCU_MSBV_FLUSH, 0, 0, 0, NULL, 0};
    RDCUMS_IP_CUR cur;
    RDCUMS_IP_PIECE piece;
    unsigned int state;
    unsigned int status = RDCUMS_IP_S_SUCCESS;

    if (Service == NULL || Route->State != RDCUMS_BR_POLLED || !RdcuMsBrBeginIo(Route)) {
        return RDCUMS_IP_S_NO_DEVICE;
    }
    switch (Ior->Func) {
    case RDCUMS_IP_READ:
    case RDCUMS_IP_WRITE:
        if ((Ior->Count != 0 && Ior->Buffer == NULL) ||
            RdcuMsIpBegin(Ior, 512, &cur) != RDCUMS_IP_GO) {
            status = RDCUMS_IP_S_INVALID_COMMAND;
            break;
        }
        request.Operation = Ior->Func == RDCUMS_IP_WRITE ? RDCU_MSBV_WRITE : RDCU_MSBV_READ;
        while ((state = RdcuMsIpNextDirect(Ior, 512, MaxXfer, &cur, &piece)) == RDCUMS_IP_GO) {
            request.LbaLow = Ior->StartLow + cur.Done / 512UL;
            request.LbaHigh = Ior->StartHigh + (request.LbaLow < Ior->StartLow);
            request.Blocks = piece.Bytes / 512UL;
            request.Buffer = piece.Data;
            request.Bytes = piece.Bytes;
            if (request.LbaHigh < Ior->StartHigh ||
                (request.LbaHigh == 0xFFFFFFFFUL &&
                 request.LbaLow + request.Blocks - 1UL < request.LbaLow) ||
                request.Buffer == NULL || Service(Context, &request) != RDCU_MSBV_ACCEPTED) {
                status = RDCUMS_IP_S_MEDIA_ERROR;
                break;
            }
            if (!RdcuMsIpAdvance(Ior, 512, &cur, piece.Bytes)) {
                status = RDCUMS_IP_S_MEDIA_ERROR;
                break;
            }
        }
        if (state == RDCUMS_IP_SHORT || state == RDCUMS_IP_BAD) {
            status = RDCUMS_IP_S_MEDIA_ERROR;
        }
        break;
    case RDCUMS_IP_FLUSH:
    case RDCUMS_IP_FLUSH_DISCARD:
        if (Service(Context, &request) != RDCU_MSBV_ACCEPTED) {
            status = RDCUMS_IP_S_MEDIA_ERROR;
        }
        break;
    case RDCUMS_IP_MEDIA_CHECK:
    case RDCUMS_IP_MEDIA_CHECK_RESET:
    case RDCUMS_IP_LOCK_MEDIA:
    case RDCUMS_IP_UNLOCK_MEDIA:
        break;
    default:
        status = RDCUMS_IP_S_INVALID_COMMAND;
        break;
    }
    RdcuMsBrEndIo(Route, status == RDCUMS_IP_S_SUCCESS ||
                        status == RDCUMS_IP_S_INVALID_COMMAND);
    return status;
}

static void BrText(const char *Text, RDCUMS_BR_BYTE Out)
{
    while (*Text != 0) {
        Out(*Text++);
    }
}

static void BrHex(ULONG Word, int Digits, RDCUMS_BR_BYTE Out)
{
    static const char hex[] = "0123456789abcdef";

    while (Digits != 0) {
        --Digits;
        Out(hex[(Word >> (Digits * 4)) & 15]);
    }
}

void RdcuMsBrLine(const RDCU_MSBV_MATCH *Match, enum RdcuMsBrEvent Event, RDCUMS_BR_BYTE Out)
{
    static const char * const names[] = {
        "accepted", "accepted-unproven-halt", "matched", "ios-active",
        "late-drained", "handed-back"
    };

    if (!BrMatch(Match) || Out == NULL || (unsigned int)Event >= sizeof(names) / sizeof(names[0])) {
        return;
    }
    BrText("rdcuboot 1 ", Out);
    BrText(names[Event], Out);
    Out(' ');
    BrHex(Match->Session, 8, Out);
    Out(' ');
    BrHex(Match->Id.Bus, 2, Out);
    Out(':');
    BrHex(Match->Id.Device, 2, Out);
    Out('.');
    BrHex(Match->Id.Function, 1, Out);
    Out(' ');
    BrHex(Match->Id.Vendor, 4, Out);
    Out(':');
    BrHex(Match->Id.Product, 4, Out);
    Out(' ');
    BrHex(Match->Bios, 2, Out);
    Out(' ');
    BrHex(Match->Lun, 2, Out);
    Out(' ');
    Out((char)Match->Letter);
    Out(' ');
    BrHex(Match->LbaHigh, 8, Out);
    BrHex(Match->LbaLow, 8, Out);
    Out(' ');
    BrHex(Match->Serial, 8, Out);
    Out('\n');
}
