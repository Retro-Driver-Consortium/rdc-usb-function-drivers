/*
 * Host checks of the storage boot link and shutdown ownership.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "rdcumsbr.h"
#include "rdcumsip.h"

static const RDCU_MSBV_DESCRIPTOR SysDescriptor = RDCU_MSBV_DESCRIPTOR_INIT(RDCU_MSBV_ROLE_SYS);
static const RDCU_MSBV_DESCRIPTOR PdrDescriptor = RDCU_MSBV_DESCRIPTOR_INIT(RDCU_MSBV_ROLE_PDR);

static unsigned int Checks, Fails;
static ULONG Reply, ResumeReply, FlushReply, StopReply, ActiveReply, ReverseReply;
static unsigned int Reserves, Flushes, Reverses, Criticals, Stops, LastBound;
static int ReturnService, Opens, Closes, OpenOk, CloseOk, Transaction;
static RDCU_MSBV_MATCH Match = {{0, 5, 1, 0, 0x1234, 0x5678}, 17, 31, 2048, 0, 0x80, 1, 'C'};
static char Line[100];
static unsigned int At;

static void Check(int Condition, unsigned int LineNumber, const char *Text)
{
    Checks++;
    if (!Condition) {
        printf("FAIL at %u: %s\n", LineNumber, Text);
        Fails++;
    }
}

#define CHECK(c) Check((c), __LINE__, #c)

static ULONG RDCU_MSBV_CALL Takeover(const RDCU_MSBV_ID *I, struct RdcuBiosRecord *B, ULONG N, ULONG *D)
{
    (void)I; (void)B; (void)N; (void)D;
    return RDCU_MSBV_REFUSED;
}
static ULONG RDCU_MSBV_CALL Publish(const RDCU_MSBV_DEVICE *D)
{
    (void)D;
    return RDCU_MSBV_REFUSED;
}
static void RDCU_MSBV_CALL End(struct RdcuCtl *C) { (void)C; }
static void RDCU_MSBV_CALL Withdraw(struct RdcuCtl *C, struct RdcuDev *D, ULONG S, ULONG T)
{
    (void)C; (void)D; (void)S; (void)T;
}
static ULONG RDCU_MSBV_CALL Reserve(const RDCU_MSBV_PDO *P, RDCU_MSBV_MATCH *M)
{
    (void)P;
    Reserves++;
    *M = Match;
    return Reply;
}
static ULONG RDCU_MSBV_CALL Resume(const RDCU_MSBV_MATCH *M, ULONG Bound, RDCU_MSBV_SERVICE S, void *P)
{
    (void)M; (void)S; (void)P;
    if (Transaction) {
        CHECK(M->Lun == Match.Lun);
        if (Bound) {
            CHECK(Opens == 1 && Closes == 0 && S != NULL && P == &Opens);
            return ResumeReply;
        }
        CHECK(Closes == 1 && S == NULL && P == NULL);
        return Reply;
    }
    LastBound = (unsigned int)Bound;
    return ResumeReply;
}
static ULONG RDCU_MSBV_CALL Notify(const RDCU_MSBV_MATCH *M)
{
    (void)M;
    return ActiveReply;
}
static ULONG RDCU_MSBV_CALL Shutdown(struct RdcuCtl *C, RDCU_MSBV_STOP S, void *P)
{
    (void)C; (void)S; (void)P;
    return RDCU_MSBV_ACCEPTED;
}
static ULONG RDCU_MSBV_CALL Flush(void *P, const RDCU_MSBV_REQUEST *R);

static ULONG RDCU_MSBV_CALL Reverse(const RDCU_MSBV_MATCH *M, RDCU_MSBV_SERVICE *S, void **P)
{
    CHECK(memcmp(M, &Match, sizeof(Match)) == 0);
    Reverses++;
    *S = ReturnService ? Flush : NULL;
    *P = &Reverses;
    return ReverseReply;
}
/* This publication has only the original prefix of the Ops table. */
static const ULONG LegacyOps[9] = {36, 1};

static ULONG RDCU_MSBV_CALL ReverseLegacy(const RDCU_MSBV_MATCH *M, RDCU_MSBV_SERVICE *S, void **P)
{
    if (LegacyOps[0] == RDCU_MSBV_OPS_SIZE_V1) {
        return RDCU_MSBV_REFUSED;
    }
    return Reverse(M, S, P);
}

static void TestLegacyReverse(const RDCU_MSBV_LINK *Link)
{
    RDCU_MSBV_LINK link = *Link;
    RDCUMS_BR route;
    RDCU_MSBV_SERVICE service = NULL;
    void *context = NULL;
    unsigned int reverses = Reverses;

    memset(&route, 0, sizeof(route));
    route.Match = Match;
    route.State = RDCUMS_BR_DRAINING;
    route.Flushed = 1;
    link.Capabilities |= RDCU_MSBV_CAP_RESIDENT;
    link.Reverse = ReverseLegacy;
    CHECK(RdcuMsBrLink(&link, sizeof(link)) == &link);
    CHECK(!RdcuMsBrReverse(&route, &link, &service, &context));
    CHECK(route.State == RDCUMS_BR_ACTIVE && service == NULL && context == NULL);
    CHECK(Reverses == reverses);
}

static ULONG RDCU_MSBV_CALL Flush(void *P, const RDCU_MSBV_REQUEST *R)
{
    (void)P;
    Flushes++;
    CHECK(R->Operation == RDCU_MSBV_FLUSH && R->Buffer == NULL && R->Bytes == 0 && R->Blocks == 0);
    return FlushReply;
}
static ULONG RDCU_MSBV_CALL Stop(void *P)
{
    (void)P;
    Stops++;
    return StopReply;
}
static ULONG RDCU_MSBV_CALL CriticalExit(const RDCU_MSBV_MATCH *M)
{
    CHECK(memcmp(M, &Match, sizeof(Match)) == 0);
    Criticals++;
    return Stop(NULL);
}

static void RDCU_MSBV_CALL Out(char C)
{
    if (At < sizeof(Line) - 1) {
        Line[At++] = C;
        Line[At] = 0;
    }
}

static int Open(void *Context, const RDCU_MSBV_MATCH *M)
{
    CHECK(Context == &Opens && M->Lun == Match.Lun && Reserves == 1);
    Opens++;
    return OpenOk;
}

static int Close(void *Context)
{
    CHECK(Context == &Opens && Opens == 1);
    Closes++;
    return CloseOk;
}

static void TestBind(const RDCU_MSBV_LINK *Link, const RDCU_MSBV_PDO *Pdo)
{
    RDCUMS_BR route;

    memset(&route, 0, sizeof(route));
    Reply = RDCU_MSBV_ACCEPTED;
    Transaction = CloseOk = 1;
    CHECK(RdcuMsBrBind(&route, Link, Pdo, Open, NULL, Flush, &Opens) == RDCU_MSBV_REFUSED);
    CHECK(Reserves == 0 && Opens == 0 && Closes == 0);
    CHECK(RdcuMsBrBind(&route, Link, Pdo, Open, Close, Flush, &Opens) == RDCU_MSBV_REFUSED);
    CHECK(Reserves == 1 && Opens == 1 && Closes == 1 && route.State == RDCUMS_BR_NONE);
    Reserves = Opens = Closes = 0;
    OpenOk = 1;
    ResumeReply = RDCU_MSBV_REFUSED;
    CHECK(RdcuMsBrBind(&route, Link, Pdo, Open, Close, Flush, &Opens) == RDCU_MSBV_REFUSED);
    CHECK(Opens == 1 && Closes == 1 && route.State == RDCUMS_BR_NONE);
    Reserves = Opens = Closes = 0;
    ResumeReply = RDCU_MSBV_ACCEPTED;
    CHECK(RdcuMsBrBind(&route, Link, Pdo, Open, Close, Flush, &Opens) == RDCU_MSBV_ACCEPTED);
    CHECK(Opens == 1 && Closes == 0 && route.State == RDCUMS_BR_BOUND);
    memset(&route, 0, sizeof(route));
    OpenOk = Reserves = Opens = Closes = CloseOk = 0;
    CHECK(RdcuMsBrBind(&route, Link, Pdo, Open, Close, Flush, &Opens) == RDCU_MSBV_REFUSED);
    CHECK(Opens == 1 && Closes == 1 && route.State == RDCUMS_BR_FAULTED);
    Transaction = Reserves = 0;
}

static unsigned int Pieces, RefusePiece;
static RDCU_MSBV_REQUEST Transfers[4];

static ULONG RDCU_MSBV_CALL Transfer(void *Context, const RDCU_MSBV_REQUEST *Request)
{
    CHECK(Context == &Pieces);
    if (Pieces < sizeof(Transfers) / sizeof(Transfers[0])) {
        Transfers[Pieces] = *Request;
    }
    Pieces++;
    return Pieces == RefusePiece ? RDCU_MSBV_REFUSED : RDCU_MSBV_ACCEPTED;
}

static void TestCalldown(void)
{
    static unsigned char a[512], b[1024];
    static RDCUMS_IP_SG sg[] = {{512, a}, {1024, b}, {0, NULL}};
    RDCUMS_IP_IOR io = {RDCUMS_IP_WRITE, RDCUMS_IP_F_SCATTER | RDCUMS_IP_F_CHAR,
                        0xFFFFFFFFUL, 0, 1536, sg};
    RDCUMS_BR route;

    memset(&route, 0, sizeof(route));
    route.State = RDCUMS_BR_ACTIVE;
    CHECK(RdcuMsBrRequest(&route, Transfer, &Pieces, &io, 512) == RDCUMS_IP_S_NO_DEVICE);
    CHECK(Pieces == 0);
    route.State = RDCUMS_BR_POLLED;
    CHECK(RdcuMsBrRequest(&route, Transfer, &Pieces, &io, 512) == RDCUMS_IP_S_SUCCESS);
    CHECK(Pieces == 3 && route.Pending == 0 && route.Failed == 0);
    CHECK(Transfers[0].Operation == RDCU_MSBV_WRITE && Transfers[0].LbaLow == 0xFFFFFFFFUL &&
          Transfers[0].LbaHigh == 0 && Transfers[0].Blocks == 1 && Transfers[0].Bytes == 512 &&
          Transfers[0].Buffer == a);
    CHECK(Transfers[1].LbaLow == 0 && Transfers[1].LbaHigh == 1 && Transfers[1].Buffer == b);
    CHECK(Transfers[2].LbaLow == 1 && Transfers[2].LbaHigh == 1 && Transfers[2].Buffer == b + 512);
    io.Func = RDCUMS_IP_FLUSH;
    CHECK(RdcuMsBrRequest(&route, Transfer, &Pieces, &io, 512) == RDCUMS_IP_S_SUCCESS);
    CHECK(Pieces == 4 && Transfers[3].Operation == RDCU_MSBV_FLUSH &&
          Transfers[3].Bytes == 0 && Transfers[3].Buffer == NULL);
    io.Func = RDCUMS_IP_READ;
    Pieces = 0;
    RefusePiece = 2;
    CHECK(RdcuMsBrRequest(&route, Transfer, &Pieces, &io, 512) == RDCUMS_IP_S_MEDIA_ERROR);
    CHECK(Pieces == 2 && route.Pending == 0 && route.Failed &&
          Transfers[0].Operation == RDCU_MSBV_READ);
    Pieces = 0;
    io.StartHigh = 0xFFFFFFFFUL;
    RefusePiece = 0;
    CHECK(RdcuMsBrRequest(&route, Transfer, &Pieces, &io, 512) == RDCUMS_IP_S_MEDIA_ERROR);
    CHECK(Pieces == 1);

    io.StartHigh = 0;
    Pieces = 0;
    CHECK(RdcuMsBrRequest(&route, Transfer, &Pieces, &io, 1536) == RDCUMS_IP_S_SUCCESS);
    CHECK(Pieces == 2 && Transfers[0].Bytes == 512 && Transfers[0].Buffer == a &&
          Transfers[1].Bytes == 1024 && Transfers[1].Buffer == b);

    Pieces = 0;
    sg[0].Address = NULL;
    CHECK(RdcuMsBrRequest(&route, Transfer, &Pieces, &io, 1536) == RDCUMS_IP_S_MEDIA_ERROR);
    CHECK(Pieces == 0 && route.Pending == 0 && route.Failed);
    sg[0].Address = a;
    sg[1].Count = 0;
    CHECK(RdcuMsBrRequest(&route, Transfer, &Pieces, &io, 1536) == RDCUMS_IP_S_MEDIA_ERROR);
    CHECK(Pieces == 1 && route.Pending == 0 && route.Failed);
    sg[1].Count = 1024;
}

static void TestExit(const RDCU_MSBV_LINK *Link)
{
    RDCUMS_BR route;
    unsigned int calls = Criticals, flushes = Flushes;

    memset(&route, 0, sizeof(route));
    route.Match = Match;
    route.State = RDCUMS_BR_POLLED;
    route.Flushed = 1;
    route.Pending = 1;
    At = 0;
    CHECK(!RdcuMsBrExit(&route, Link, Flush, NULL, Out));
    CHECK(route.State == RDCUMS_BR_POLLED && Criticals == calls && Flushes == flushes && At == 0);
    RdcuMsBrEndIo(&route, 1);
    CHECK(RdcuMsBrExit(&route, Link, Flush, NULL, Out));
    CHECK(route.State == RDCUMS_BR_DONE && Criticals == calls + 1 && Flushes == flushes + 1);
    CHECK(strcmp(Line, "rdcuboot 1 late-drained 00000011 00:05.1 1234:5678 80 01 C "
                       "0000000000000800 0000001f\n") == 0);
    CHECK(!RdcuMsBrExit(&route, Link, Flush, NULL, Out));
    CHECK(Criticals == calls + 1 && Flushes == flushes + 1);
    route.State = RDCUMS_BR_POLLED;
    FlushReply = RDCU_MSBV_REFUSED;
    At = 0;
    CHECK(!RdcuMsBrExit(&route, Link, Flush, NULL, Out));
    CHECK(route.State == RDCUMS_BR_FAULTED && Criticals == calls + 1 && Flushes == flushes + 2 && At == 0);
    FlushReply = RDCU_MSBV_ACCEPTED;
}

int main(void)
{
    RDCU_MSBV_LINK link = {1, 52, 0x7F, Takeover, Publish, End, Withdraw,
                          Reserve, Resume, Notify, Shutdown, Reverse, CriticalExit};
    RDCU_MSBV_PDO pdo = {1, 20, (struct RdcuCtl *)1, (struct RdcuDev *)2, 31};
    RDCUMS_BR route;
    RDCU_MSBV_SERVICE service = NULL;
    void *context = NULL;
    ULONG bit;

    CHECK(SysDescriptor.Bridge == 1 && SysDescriptor.Handoff == 1);
    CHECK(PdrDescriptor.Bridge == 1 && PdrDescriptor.Handoff == 1);
    CHECK(RDCU_MSBV_BRIDGE_MIN == 1 && RDCU_MSBV_HANDOFF_MIN == 1);
    CHECK(RDCU_MSBV_VERSION == 1 && RDCU_MSBV_LINK_SIZE == 52);
    CHECK(RDCU_MSBV_BOOT_CAPS == 0x7F && RDCU_MSBV_CAP_RESIDENT == 0x80);
    CHECK(RDCU_MSBV_OPS_SIZE_V1 == sizeof(LegacyOps) && RDCU_MSBV_OPS_SIZE_RESIDENT == 44);
    CHECK(sizeof(RDCU_MSBV_OPS) == 44 && offsetof(RDCU_MSBV_OPS, Acknowledge) == 32);
    CHECK(offsetof(RDCU_MSBV_OPS, Resident) == 36 && offsetof(RDCU_MSBV_OPS, Poll) == 40);
    TestLegacyReverse(&link);
    TestBind(&link, &pdo);
    TestCalldown();
    CHECK(RdcuMsBrLink(NULL, 0) == NULL);
    CHECK(RdcuMsBrLink(&link, 7) == NULL);
    CHECK(RdcuMsBrLink(&link, sizeof(link) - 1) == NULL);
    CHECK(RdcuMsBrLink(&link, sizeof(link)) == &link);
    link.Capabilities |= RDCU_MSBV_CAP_RESIDENT;
    CHECK(link.Capabilities == 0xFF && RdcuMsBrLink(&link, sizeof(link)) == &link);
    link.Capabilities |= 0x80000100UL;
    CHECK(RdcuMsBrLink(&link, sizeof(link)) == &link);
    link.Capabilities &= ~RDCU_MSBV_CAP_RESIDENT;
    CHECK(RdcuMsBrLink(&link, sizeof(link)) == &link);
    link.Version = 2;
    CHECK(RdcuMsBrLink(&link, sizeof(link)) == NULL);
    link.Version = 1;
    link.Size = sizeof(link) - 1;
    CHECK(RdcuMsBrLink(&link, sizeof(link)) == NULL);
    link.Size = sizeof(link);
    for (bit = 1; bit <= 0x40; bit <<= 1) {
        link.Capabilities = 0x7F & ~bit;
        CHECK(RdcuMsBrLink(&link, sizeof(link)) == NULL);
        link.Capabilities |= RDCU_MSBV_CAP_RESIDENT | 0x80000100UL;
        CHECK(RdcuMsBrLink(&link, sizeof(link)) == NULL);
    }
    link.Capabilities = 0x7F;
    link.CriticalExit = NULL;
    CHECK(RdcuMsBrLink(&link, sizeof(link)) == NULL);
    link.CriticalExit = CriticalExit;

    memset(&route, 0, sizeof(route));
    CHECK(RdcuMsBrReserve(&route, NULL, &pdo) == RDCU_MSBV_NOT_OURS &&
          route.State == RDCUMS_BR_NONE && Reserves == 0);
    CHECK(RdcuMsBrReserve(&route, &link, NULL) == RDCU_MSBV_REFUSED &&
          route.State == RDCUMS_BR_NONE && Reserves == 0);
    Reply = RDCU_MSBV_NOT_OURS;
    CHECK(RdcuMsBrReserve(&route, &link, &pdo) == RDCU_MSBV_NOT_OURS && route.State == 0);
    Reply = RDCU_MSBV_REFUSED;
    CHECK(RdcuMsBrReserve(&route, &link, &pdo) == RDCU_MSBV_REFUSED && route.State == 0);
    Reply = RDCU_MSBV_ACCEPTED;
    pdo.Serial++;
    CHECK(RdcuMsBrReserve(&route, &link, &pdo) == RDCU_MSBV_REFUSED && route.State == RDCUMS_BR_FAULTED);
    pdo.Serial--;
    memset(&route, 0, sizeof(route));
    CHECK(RdcuMsBrReserve(&route, &link, &pdo) == RDCU_MSBV_ACCEPTED);
    CHECK(!RdcuMsBrBeginIo(&route));
    ResumeReply = RDCU_MSBV_REFUSED;
    CHECK(!RdcuMsBrResume(&route, &link, Flush, NULL) && route.State == RDCUMS_BR_RESERVED);
    ResumeReply = RDCU_MSBV_ACCEPTED;
    CHECK(RdcuMsBrResume(&route, &link, NULL, NULL) && route.State == 0 && LastBound == 0);
    CHECK(RdcuMsBrReserve(&route, &link, &pdo) == RDCU_MSBV_ACCEPTED);
    CHECK(RdcuMsBrResume(&route, &link, Flush, NULL) && LastBound == 1);
    CHECK(!RdcuMsBrActive(&route, &link, 'D', 2048, 0));
    CHECK(!RdcuMsBrActive(&route, &link, 'C', 2049, 0));
    CHECK(!RdcuMsBrActive(&route, &link, 'C', 2048, 1));
    ActiveReply = RDCU_MSBV_REFUSED;
    CHECK(!RdcuMsBrActive(&route, &link, 'C', 2048, 0) && route.State == RDCUMS_BR_BOUND);
    ActiveReply = RDCU_MSBV_ACCEPTED;
    CHECK(!RdcuMsBrVolume(&route, &link, &route, &route, &route, 2, 2, 2048));
    CHECK(!RdcuMsBrVolume(&route, &link, &route, &pdo, &pdo, 2, 2, 2048));
    CHECK(!RdcuMsBrVolume(&route, &link, &route, &pdo, &route, 2, 3, 2048));
    CHECK(!RdcuMsBrVolume(&route, &link, &route, &pdo, &route, 3, 3, 2048));
    CHECK(!RdcuMsBrVolume(&route, &link, &route, &pdo, &route, 2, 2, 2049));
    CHECK(RdcuMsBrVolume(&route, &link, &route, &pdo, &route, 2, 2, 2048));
    CHECK(!RdcuMsBrVolume(&route, &link, &route, &pdo, &route, 2, 2, 2048));
    CHECK(!RdcuMsBrDrain(&route, 1));
    CHECK(RdcuMsBrBeginIo(&route));
    CHECK(RdcuMsBrDrain(&route, 0));
    CHECK(!RdcuMsBrBeginIo(&route));
    CHECK(!RdcuMsBrFlush(&route, Flush, NULL) && Flushes == 0);
    CHECK(!RdcuMsBrReverse(&route, &link, &service, &context) && route.State == RDCUMS_BR_DRAINING && Reverses == 0);
    RdcuMsBrEndIo(&route, 1);
    FlushReply = RDCU_MSBV_REFUSED;
    CHECK(!RdcuMsBrFlush(&route, Flush, NULL) && Flushes == 1);
    CHECK(!RdcuMsBrReverse(&route, &link, &service, &context) && route.State == RDCUMS_BR_ACTIVE && Reverses == 0);
    CHECK(RdcuMsBrDrain(&route, 0));
    FlushReply = RDCU_MSBV_ACCEPTED;
    CHECK(RdcuMsBrFlush(&route, Flush, NULL));
    ReturnService = 1;
    ReverseReply = RDCU_MSBV_REFUSED;
    CHECK(!RdcuMsBrReverse(&route, &link, &service, &context) &&
          route.State == RDCUMS_BR_ACTIVE && Reverses == 1 && service == NULL && context == NULL);
    CHECK(RdcuMsBrDrain(&route, 0));
    CHECK(RdcuMsBrFlush(&route, Flush, NULL));
    ReverseReply = RDCU_MSBV_ACCEPTED;
    CHECK(RdcuMsBrReverse(&route, &link, &service, &context) &&
          route.State == RDCUMS_BR_POLLED && Reverses == 2 && service == Flush && context == &Reverses);
    CHECK(RdcuMsBrBeginIo(&route));
    CHECK(RdcuMsBrDrain(&route, 1));
    CHECK(!RdcuMsBrBeginIo(&route));
    CHECK(!RdcuMsBrDrained(&route));
    RdcuMsBrEndIo(&route, 1);
    CHECK(!RdcuMsBrFinish(&route, &link) && Criticals == 0);
    CHECK(RdcuMsBrFlush(&route, service, context) && Flushes == 4);
    CHECK(!RdcuMsBrFinish(&route, NULL) && Criticals == 0 && Stops == 0);
    StopReply = RDCU_MSBV_ACCEPTED;
    CHECK(RdcuMsBrFinish(&route, &link) && route.State == RDCUMS_BR_DONE && Criticals == 1 && Stops == 1);
    CHECK(!RdcuMsBrFinish(&route, &link) && Criticals == 1 && Stops == 1);
    route.State = RDCUMS_BR_FINAL;
    StopReply = RDCU_MSBV_REFUSED;
    CHECK(!RdcuMsBrFinish(&route, &link) && route.State == RDCUMS_BR_FAULTED && Criticals == 2 && Stops == 2);
    CHECK(!RdcuMsBrFinish(&route, &link) && Criticals == 2 && Stops == 2);

    route.State = RDCUMS_BR_ACTIVE;
    CHECK(RdcuMsBrDrain(&route, 0));
    CHECK(RdcuMsBrFlush(&route, Flush, NULL));
    ReturnService = 0;
    CHECK(!RdcuMsBrReverse(&route, &link, &service, &context) &&
          route.State == RDCUMS_BR_FAULTED && Reverses == 3 && service == Flush && context == &Reverses);

    route.State = RDCUMS_BR_POLLED;
    CHECK(RdcuMsBrBeginIo(&route));
    RdcuMsBrEndIo(&route, 0);
    CHECK(RdcuMsBrDrain(&route, 1));
    CHECK(!RdcuMsBrFlush(&route, Flush, NULL));
    CHECK(!RdcuMsBrDrained(&route));

    RdcuMsBrLine(&Match, RDCUMS_BR_HANDED_BACK, Out);
    CHECK(strcmp(Line, "rdcuboot 1 handed-back 00000011 00:05.1 1234:5678 80 01 C 0000000000000800 0000001f\n") == 0);
    At = 0;
    Match.Letter = 'c';
    RdcuMsBrLine(&Match, RDCUMS_BR_IOS_ACTIVE, Out);
    CHECK(At == 0);
    Match.Letter = 'C';
    StopReply = RDCU_MSBV_ACCEPTED;
    TestExit(&link);
    printf("rdcumsbr: %u checks, %u failures\n", Checks, Fails);
    return Fails != 0;
}
