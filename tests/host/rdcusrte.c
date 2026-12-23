/*
 * rdcusrte.c - the serial core's engine (rdcusrpt.c, rdcusrcl.c) on fake serial
 * devices (rdcusrfd.c), the fake lower edge and the fake host (design record
 * 0013, sections 5.1, 11 and 16). One thread: a callback acts through the
 * hooks below, inside its run; and a work entry of the fake host's executor
 * parks at a wait, as one does on a host with no thread (record 0002,
 * section 12).
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include <stdio.h>
#include <string.h>
#include "rdcusrfd.h"
#include "rdcusrpt.h"

extern const RDCUCL_CLASS RdcuSrClass;

static int g_fail, g_checks;
static int g_late;         /* what no check sees at once: a callback after a close, one under the lock, work without end */

#define CHECK(c) do { g_checks++; if (!(c)) { g_fail++; \
    printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ---- the host -------------------------------------------------------------- */

static RDCUCL_HOST g_h;
static RDCUCL_INST *g_i;
static ULONG g_wakes;

static RDCUCL_STATUS Attach(void)
{
    RDCUCL_STATUS st;
    ClFhEnter(&g_h, CLFH_ENT_ATTACH);
    st = RdcuSrClass.Attach(&g_h, FakeLeDev(), 0, &g_i);
    ClFhLeave(&g_h, CLFH_ENT_ATTACH);
    if (g_h.TimerAsks != 0)
        g_late++;               /* a Deferred asked for before there is an instance */
    if (st != RDCUCL_OK)
        ClFhAttachFailed(&g_h);
    return st;
}

static void Detach(void)
{
    ClFhDetachBegin(&g_h);
    ClFhEnter(&g_h, CLFH_ENT_DETACH);
    RdcuSrClass.Detach(g_i);
    ClFhLeave(&g_h, CLFH_ENT_DETACH);
    g_i = NULL;
}

static void Work(void)
{
    ULONG nb = 0;
    int n;
    for (n = 0; g_wakes != g_h.Wakes && n < 100; n++) {
        g_wakes = g_h.Wakes;
        ClFhEnter(&g_h, CLFH_ENT_WORK);
        if (RdcuSrClass.Work(g_i, &nb) != RDCUCL_WORK_IDLE)
            g_late++;
        ClFhLeave(&g_h, CLFH_ENT_WORK);
    }
    if (n >= 100)
        g_late++;               /* asked for without end */
}

static void Deferred(void)
{
    ULONG now;
    int was = ClFhContext();

    ClFhSetContext(CLFH_CTX_WORK);
    now = RdcuClClockMs();
    ClFhSetContext(was);
    if (!g_h.TimerPending || (LONG)(now - g_h.TimerDue) < 0)
        return;
    g_h.TimerPending = FALSE;
    ClFhEnter(&g_h, CLFH_ENT_DEFERRED);
    RdcuSrClass.Deferred(g_i);
    ClFhLeave(&g_h, CLFH_ENT_DEFERRED);
}

/* Everything asked for, until nothing is owed now. */
static void Settle(void)
{
    int n;
    for (n = 0; n < 20; n++) {
        Deferred();
        Work();
    }
}

static void Pass(ULONG ms)
{
    while (ms--) {
        ClFhAdvance(1);
        Settle();
    }
}

static int Saved;
#define WORKCTX()   (Saved = ClFhContext(), ClFhSetContext(CLFH_CTX_WORK))
#define BACK()      ClFhSetContext(Saved)

/* ---- the upper side --------------------------------------------------------- */

typedef struct UP {
    RDCUSR_PORT *Port;
    UCHAR   Rx[16384];
    ULONG   RxLen, RxRoom;
    AC_QUEUE FlowRx;
    AC_DCB FlowDcb;
    AC_FLOW Flow;
    AC_U32 FlowSize, FlowCount, FlowGet, FlowPut;
    AC_UPTR FlowAddr;
    UCHAR   Tx[16384];
    ULONG   TxLen, TxAt;
    ULONG   States, Last, Done, Sent, Idle, Gone, RxCalls, Pulls;
    ULONG   InCall, MaxCall;
    unsigned long Run;
    void  (*OnRx)(struct UP *u, unsigned long run);
    void  (*OnPull)(struct UP *u);
    ULONG PacketCount, PacketAt[3];
    AC_U16 PacketState[3];
    void  (*OnDone)(struct UP *u, unsigned long run);
    void  (*OnState)(struct UP *u, unsigned long run);
    void  (*OnGone)(struct UP *u, unsigned long run);
    BOOLEAN PurgeFlowPull;
    BOOLEAN Closed;         /* a close has returned: no callback may come */
    long    CloseRc;
} UP;

static UP g_u, g_v;

static void In(UP *u, unsigned long run)
{
    u->Run = run;
    if (u->Closed)
        g_late++;
    if (++u->InCall > u->MaxCall)
        u->MaxCall = u->InCall;
    if (ClFhLocksHeld() != 0)
        g_late++;
}

static unsigned long UpRx(void *ctx, unsigned long run, const unsigned char *d, unsigned long n)
{
    UP *u = (UP *)ctx;
    ULONG take = n < u->RxRoom ? n : u->RxRoom;
    In(u, run);
    u->RxCalls++;
    if (u->FlowSize) {
        AC_U32 events = 0, actions = 0;
        take = AcRxPutFiltered(&u->FlowRx, &u->FlowDcb, &u->Flow, d, n, &events, &actions);
        if (actions & AC_RX_KICK_TX)
            CHECK(RdcuSrKick(u->Port, UCK_TX) == 0);
        u->InCall--;
        return take;
    }
    memcpy(u->Rx + u->RxLen, d, take);
    u->RxLen += take;
    u->RxRoom -= take;
    if (u->OnRx) u->OnRx(u, run);
    u->InCall--;
    return take;
}

static int UpFlowPull(void *ctx, unsigned long run, unsigned char *byte)
{
    UP *u = (UP *)ctx;
    int have;

    In(u, run);
    have = AcTxFlow(&u->Flow, byte);
    if (have && u->PurgeFlowPull) {
        u->PurgeFlowPull = FALSE;
        CHECK(RdcuSrKick(u->Port, UCK_PURGE_TX) == 0);
    }
    u->InCall--;
    return have;
}

static void UpFlowRequeue(void *ctx, unsigned long run, unsigned char byte)
{
    UP *u = (UP *)ctx;
    In(u, run);
    AcTxFlowRequeue(&u->Flow, byte);
    u->InCall--;
}

static unsigned long UpPull(void *ctx, unsigned long run, unsigned char *b, unsigned long max)
{
    UP *u = (UP *)ctx;
    ULONG n = u->TxLen - u->TxAt;
    In(u, run);
    u->Pulls++;
    if (n > max) n = max;
    if (u->Flow.Status & (AC_fXoffHold | AC_fCtsHold)) n = 0;
    if (u->OnPull != NULL) u->OnPull(u);
    memcpy(b, u->Tx + u->TxAt, n);
    u->TxAt += n;
    u->InCall--;
    return n;
}

static void UpDone(void *ctx, unsigned long run, unsigned long sent, unsigned long idle)
{
    UP *u = (UP *)ctx;
    In(u, run);
    u->Done++;
    u->Sent += sent;
    u->Idle = idle;
    if (u->OnDone) u->OnDone(u, run);
    u->InCall--;
}

static void UpState(void *ctx, unsigned long run, unsigned short state)
{
    UP *u = (UP *)ctx;
    In(u, run);
    u->States++;
    u->Last = state;
    if (u->OnState) u->OnState(u, run);
    u->InCall--;
}

static void UpGone(void *ctx, unsigned long run)
{
    UP *u = (UP *)ctx;
    In(u, run);
    u->Gone++;
    if (u->OnGone) u->OnGone(u, run);
    u->InCall--;
}

static unsigned long UpRxFilter(void *ctx, unsigned long run, unsigned char *data, unsigned long len)
{
    UP *u = (UP *)ctx;
    AC_U32 actions = 0;
    In(u, run);
    len = AcRxFilter(&u->FlowDcb, &u->Flow, data, len, &actions);
    if (u->FlowDcb.BitMask & AC_fOutX)
        CHECK(RdcuSrKick(u->Port, (u->Flow.Status & AC_fXoffHold) ? UCK_TX_HOLD : UCK_TX_RESUME) == 0);
    if (actions & AC_RX_KICK_TX)
        CHECK(RdcuSrKick(u->Port, UCK_TX) == 0);
    u->InCall--;
    return len;
}

static long UpPacket(void *ctx, unsigned long run, unsigned short state,
                     int first, const unsigned char *data, unsigned long len)
{
    UP *u = (UP *)ctx;

    if (u->RxRoom == 0)
        return -1;
    if (first && u->PacketCount < 3) {
        u->PacketAt[u->PacketCount] = u->RxLen;
        u->PacketState[u->PacketCount++] = state;
    }
    return (long)UpRx(ctx, run, data, len);
}

static long OpenWithRx(UP *u, ULONG n, UCIF_RX_FILTER filter, int packet)
{
    RDCUSR_PORT_INFO info;
    UCIF_FLOW_REQUEUE rx;
    UCIF_CALLBACKS *cb = &rx.Tx.Rx.Rx.Base;
    long rc;

    memset(u, 0, sizeof(*u));
    u->RxRoom = sizeof(u->Rx);
    WORKCTX();
    if (RdcuSrPortInfo(g_i, n, &info) != RDCUCL_OK) { BACK(); return -1; }
    u->Port = info.Port;
    cb->Size = (info.Caps & UCIF_CAP_FLOW_TX) ? sizeof(rx) :
               packet ? sizeof(rx.Tx.Rx) : filter != NULL ? sizeof(rx.Tx.Rx.Rx) : sizeof(*cb);
    cb->Context = u;
    cb->RxData = UpRx; cb->TxPull = UpPull; cb->TxDone = UpDone; cb->SerialState = UpState; cb->Gone = UpGone;
    rx.Tx.Rx.Rx.Filter = filter;
    rx.Tx.Rx.Packet = packet ? UpPacket : NULL;
    rx.Tx.Rx.FilterPacket = NULL;
    rx.Tx.FlowPull = UpFlowPull;
    rx.FlowRequeue = UpFlowRequeue;
    rc = RdcuSrOpen(u->Port, cb);
    BACK();
    return rc;
}

static long Open(UP *u, ULONG n)
{
    return OpenWithRx(u, n, NULL, 0);
}

static long Close(UP *u, unsigned long run)
{
    long rc;
    WORKCTX();
    rc = RdcuSrClose(u->Port, run);
    BACK();
    if (rc == 0) u->Closed = TRUE;
    return rc;
}

static long Kick(UP *u, ULONG f)
{
    long rc;
    WORKCTX();
    rc = RdcuSrKick(u->Port, f);
    BACK();
    return rc;
}

static long Op(UP *u, ULONG op, ULONG value)
{
    UCIF_OP o;
    long rc;
    memset(&o, 0, sizeof(o));
    o.Op = op; o.Value = value;
    WORKCTX();
    rc = RdcuSrControl(u->Port, &o);
    BACK();
    return rc;
}

static long Set(UP *u, ULONG rate, ULONG bits, ULONG mask)
{
    AC_DCB d;
    long rc;
    AcDefaultDcb(&d, 4096);
    d.BaudRate = rate;
    d.BitMask = bits;
    WORKCTX();
    rc = RdcuSrSetState(u->Port, &d, mask);
    BACK();
    return rc;
}

static void Send(UP *u, const void *d, ULONG n)
{
    memcpy(u->Tx + u->TxLen, d, n);
    u->TxLen += n;
    Kick(u, UCK_TX);
    Settle();
}

/* ---- a test's start and end -------------------------------------------------- */

static void Begin(void)
{
    ClFhReset();
    FakeLeReset();
    ClFbBind();
    ClFhHostInit(&g_h, RdcuSrClass.Settings, RdcuSrClass.SettingCount);
    g_wakes = 0;
    g_late = 0;
    g_i = NULL;
}

static void End(void)
{
    int i, svc, why;
    if (g_i != NULL)
        Detach();
    CHECK(ClFhViolations() == 0);
    for (i = 0; i < ClFhViolations() && i < 4; i++)
        if (ClFhViolationAt(i, &svc, &why))
            printf("  violation %s: %s\n", ClFhServiceName(svc), ClFhWhyName(why));
    CHECK(FakeLe.Violations == 0);
    CHECK(ClFhMemLive == 0 && ClFhLocksHeld() == 0);
    CHECK(g_late == 0);
    for (i = 0; i < FAKE_PIPES; i++)
        CHECK(!FakeLe.Pipes[i].InUse);
}

static ULONG Queued(ULONG ep)
{
    RDCUCL_PIPE *p = FakeSrPipe(ep);
    return p != NULL ? p->Queued : 0xFFFFUL;
}

/* ---- attach --------------------------------------------------------------------- */

/* The first function's control interface given protocol FF and grouped,
   with its data interface, by an association of class c/s/p placed before
   it. */
static void RndisIad(UCHAR c, UCHAR s, UCHAR p)
{
    static const UCHAR head[8] = { 8, 0x0B, 0, 2, 0, 0, 0, 0 };
    memmove(FakeSrConfig + 17, FakeSrConfig + 9, FakeSrConfigLength - 9);
    memcpy(FakeSrConfig + 9, head, 8);
    FakeSrConfig[13] = c; FakeSrConfig[14] = s; FakeSrConfig[15] = p;
    FakeSrConfigLength += 8;
    FakeSrConfig[2] = (UCHAR)FakeSrConfigLength;
    FakeSrConfig[3] = (UCHAR)(FakeSrConfigLength >> 8);
    FakeLe.ConfigLength = FakeSrConfigLength;
    FakeSrConfig[17 + 7] = 0xFF;
}

/* The receive slots of the port open are as large as each request made of
   them: RxSize, the bulk IN pipe's limit and the spacing of the slots, which
   the port's one allocation lays out one after the other, then the OUT
   buffer. */
static void CheckRxSlots(ULONG size)
{
    RDCUSR_PORT *p = g_u.Port;
    ULONG i, slot = (size + 15) & ~15UL;

    CHECK(p->RxSize == size && p->RxTransfers >= 1);
    CHECK(FakeSrPipe(p->Func.BulkIn)->Caps.MaxLength == size);
    for (i = 0; i + 1 < p->RxTransfers; i++)
        CHECK((ULONG)(p->In[i + 1].Buffer - p->In[i].Buffer) == slot);
    CHECK((ULONG)(p->Out.Buffer - p->In[p->RxTransfers - 1].Buffer) == slot);
}

static void TestAttach(void)
{
    RDCUSR_PORT_INFO info;
    int k;

    Begin(); FakeSrCdc(1, 0, 8);
    CHECK(Attach() == RDCUCL_OK && RdcuSrPortCount(g_i) == 1 && FakeSr.Count == 0);
    CHECK(RdcuSrPortInfo(g_i, 0, &info) == RDCUCL_OK && info.Vendor == 0x2341 && info.Interface == 0);
    CHECK(info.Caps == (UCIF_CAP_BREAK | UCIF_CAP_LINE) && RdcuSrPortInfo(g_i, 1, &info) == RDCUCL_E_PARAM);
    CHECK(Queued(0x81) == 0 && Queued(0x83) == 0);          /* nothing runs before an open */
    CHECK(FakeSrPipe(0x83)->Caps.Interval == 0 && FakeSrPipe(0x83)->Interval == 10);
    End();

    Begin(); FakeSrCdc(1, 1, 16);
    CHECK(Attach() == RDCUCL_OK && FakeLe.Dev.Alt[1] == 1 && FakeSrPipe(0x81) != NULL);
    End();

    Begin(); FakeSrCdc(2, 0, 16);
    CHECK(Attach() == RDCUCL_OK && RdcuSrPortCount(g_i) == 2 && FakeSrPipe(0x85) != NULL);
    End();
    Begin(); FakeSrCdc(2, 0, 16); FakeLe.IfMask = 0x0C;     /* the second function's alone */
    CHECK(Attach() == RDCUCL_OK && RdcuSrPortCount(g_i) == 1 && FakeSrPipe(0x81) == NULL);
    End();
    Begin(); FakeSrCdc(2, 0, 16); FakeLe.IfMask = 0x01;     /* half a function */
    CHECK(Attach() == RDCUCL_E_NOT_SUPPLIED);
    End();

    /* Protocol FF on the first function's control interface. Grouped by an
       RNDIS association (E0/01/03), the attach is refused with no request
       sent and no pipe opened, and beside an ACM function that function is
       served alone; with no association it is a vendor's ACM port and
       served (design record 0101). */
    Begin(); FakeSrCdc(1, 0, 8); RndisIad(0xE0, 0x01, 0x03);
    CHECK(Attach() == RDCUCL_E_NOT_SUPPLIED && FakeSr.Count == 0 && FakeSrPipe(0x81) == NULL);
    End();
    Begin(); FakeSrCdc(2, 0, 16); RndisIad(0xEF, 0x04, 0x01);
    CHECK(Attach() == RDCUCL_OK && RdcuSrPortCount(g_i) == 1 && FakeSrPipe(0x81) == NULL &&
          FakeSrPipe(0x85) != NULL);
    CHECK(RdcuSrPortInfo(g_i, 0, &info) == RDCUCL_OK && info.Interface == 2);
    End();
    Begin(); FakeSrCdc(1, 0, 8); FakeSrConfig[9 + 7] = 0xFF;
    CHECK(Attach() == RDCUCL_OK && RdcuSrPortCount(g_i) == 1 && FakeSrPipe(0x81) != NULL);
    End();

    Begin(); FakeSrFtdi(0x0600);
    CHECK(Attach() == RDCUCL_OK && FakeSr.Count == 0);
    CHECK(RdcuSrPortInfo(g_i, 0, &info) == RDCUCL_OK && info.Family == AC_FAM_FTDI && (info.Caps & UCIF_CAP_PAIRFLOW));
    End();
    /* Channel 1 is interface A on an unrecognized dual-interface part.
       The configuration describes two interfaces even though only A is assigned. */
    for (k = 0; k < 3; k++) {
        Begin();
        if (k == 0)
            FakeSrFtdi(0x9900);
        else {
            FakeSrFtdiDual(0x9900);
            FakeLe.IfMask = 1UL << (k - 1);
        }
        CHECK(Attach() == RDCUCL_OK && RdcuSrPortCount(g_i) == 1);
        CHECK(Open(&g_u, 0) == 0);
        Settle();
        CHECK(FakeSrIs(0, 0x40, 0, 0, k, 0));
        CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
        End();
    }
    Begin(); FakeSrPl2303(0x0110, 0x0300, 0);
    CHECK(Attach() == RDCUCL_OK && FakeSr.Count == 11 && FakeSrIs(10, 0x40, 1, 2, 0x44, 0));
    End();
    Begin(); FakeSrCp210x(AC_CP_2105, 2);
    CHECK(Attach() == RDCUCL_OK && RdcuSrPortCount(g_i) == 2 && FakeSrIs(0, 0xC0, 0xFF, 0x370B, 0, 1));
    CHECK(RdcuSrPortInfo(g_i, 0, &info) == 0 && (info.Caps & UCIF_CAP_BREAK));
    CHECK(RdcuSrPortInfo(g_i, 1, &info) == 0 && !(info.Caps & UCIF_CAP_BREAK));
    End();

    /* Every failure leaves nothing. */
    for (k = 1; k <= 3; k++) {
        Begin(); FakeSrCdc(2, 0, 16); ClFhMemFailAt = k;
        CHECK(Attach() == RDCUCL_E_NOMEM);
        g_i = NULL;
        End();
    }
    Begin(); FakeSrPl2303(0x0110, 0x0300, 0); FakeLe.Dev.Gone = TRUE;
    CHECK(Attach() != RDCUCL_OK);
    g_i = NULL;
    End();

    /* The settings: the reads in flight and their size, in whole packets. */
    Begin(); FakeSrFtdi(0x0600);
    ClFhConfigStore(&g_h, 1, 3); ClFhConfigStore(&g_h, 2, 1000);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    CHECK(Queued(0x81) == 3 && FakeSrPipe(0x81)->Head->Length == 960);
    CheckRxSlots(960);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();
    /* The size does not reach a port that reads one packet a request, and an
       NT bridge rounds it as the FTDI does. */
    for (k = 0; k < 3; k++) {
        Begin();
        if (k == 0)
            FakeSrCdc(1, 0, 16);
        else
            FakeSrPl2303(0x0110, 0x0300, 0);
        RdcuSrLongBridgeRx = (BOOLEAN)(k == 2);
        ClFhConfigStore(&g_h, 1, 3); ClFhConfigStore(&g_h, 2, 1000);
        CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
        Settle();
        CHECK(Queued(g_u.Port->Func.BulkIn) == 3 && g_u.Port->Func.InMax == 64);
        CheckRxSlots(k == 2 ? 960 : 64);
        CHECK(FakeSrPipe(g_u.Port->Func.BulkIn)->Head->Length == g_u.Port->RxSize);
        CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
        End();
        RdcuSrLongBridgeRx = FALSE;
    }
}

/* ---- data ----------------------------------------------------------------------- */

static void TestCloseDrain(void)
{
    static const UCHAR slow[50] = { 0 };
    ULONG n, k, bound;

    for (k = 0; k < 3; k++) {
        Begin(); FakeSrCdc(1, 0, 16);
        CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
        CHECK(Set(&g_u, 300, AC_fBinary, AC_mBaudRate) == 0);
        Settle();
        if (k == 2)
            Send(&g_u, slow, sizeof(slow));
        else
            Send(&g_u, "close", 5);
        CHECK(Queued(0x02) == 1);
        n = FakeSr.Count;
        CHECK(Op(&g_u, UCOP_CONTROL | UCOP_F_CLOSING, 0) == 0);
        Settle();
        CHECK(FakeSr.Count == n);
        CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
        FakeLeCancelWork();
        Pass(10);
        CHECK(Queued(0x02) == 1 && FakeSr.Count == n);
        if (k == 0) {
            CHECK(FakeLeComplete(FakeSrPipe(0x02), RDCUCL_OK, 5));
            Settle();
        } else {
            bound = k == 1 ? 167 : 1000;
            Pass(bound - 11);
            CHECK(Queued(0x02) == 1 && FakeSr.Count == n);
            Pass(1);
            CHECK(FakeLeCancelsPending() == 1);
            FakeLeCancelWork();
            Settle();
        }
        CHECK(Queued(0x02) == 0 && FakeSrIs(n, 0x21, 0x22, 0, 0, 0));
        End();
    }
}

static void TestCdcQuirks(void)
{
    RDCUSR_PORT_INFO info;

    Begin(); FakeSrCdc(1, 0, 16);
    FakeSrDevice[8] = 0xCE; FakeSrDevice[9] = 0x0A;
    FakeSrDevice[10] = 0x11; FakeSrDevice[11] = 0x16;
    CHECK(Attach() == RDCUCL_OK);
    CHECK(Open(&g_u, 0) == 0);
    Settle();
    CHECK(FakeLe.PipeResets == 0 && Queued(0x81) == 1);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();

    Begin(); FakeSrCdc(1, 0, 16);
    FakeSrDevice[8] = 0xD8; FakeSrDevice[9] = 0x16;
    FakeSrDevice[10] = 0x12; FakeSrDevice[11] = 0x65;
    CHECK(Attach() == RDCUCL_OK);
    CHECK(Open(&g_u, 0) == 0 && Queued(0x81) == 0);
    Settle();
    CHECK(FakeLe.PipeResets == 2 && Queued(0x81) == 8);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();

    Begin(); FakeSrCdc(1, 0, 16);
    FakeSrDevice[8] = 0x70; FakeSrDevice[9] = 0x08;
    FakeSrDevice[10] = 0x01; FakeSrDevice[11] = 0;
    CHECK(Attach() == RDCUCL_OK && (g_i->Ports[0]->Func.Flags & AC_F_NEXT));
    End();

    Begin(); FakeSrCdc(1, 0, 16);
    FakeSrDevice[8] = 0xB8; FakeSrDevice[9] = 0x22;
    FakeSrDevice[10] = 0; FakeSrDevice[11] = 0x70;
    CHECK(Attach() == RDCUCL_OK && RdcuSrPortInfo(g_i, 0, &info) == 0 && !(info.Caps & UCIF_CAP_LINE));
    End();

    Begin(); FakeSrCdc(1, 0, 16);
    FakeSrDevice[8] = 0xE2; FakeSrDevice[9] = 0x04;
    FakeSrDevice[10] = 0x10; FakeSrDevice[11] = 0x14;
    FakeSrConfig[9 + 9 + 3] = 0;       /* ACM descriptor capability byte */
    CHECK(Attach() == RDCUCL_OK && RdcuSrPortInfo(g_i, 0, &info) == 0 &&
          (info.Caps & (UCIF_CAP_LINE | UCIF_CAP_BREAK)) == (UCIF_CAP_LINE | UCIF_CAP_BREAK) &&
          g_i->NumPorts == 1 &&
          g_i->Ports[0]->Chip.Family == AC_FAM_EXAR &&
          (g_i->Ports[0]->Func.Flags & AC_F_UNION) &&
          g_i->Ports[0]->Func.NotifyEp == 0);
    End();

    Begin(); FakeSrFtdi(0x0100);
    FakeSrDevice[8] = 0xE2; FakeSrDevice[9] = 0x04;
    FakeSrDevice[10] = 0x10; FakeSrDevice[11] = 0x14;
    CHECK(Attach() == RDCUCL_E_NOT_SUPPLIED);
    End();
}

static void TestHeldFlow(void)
{
    AC_U32 actions = 0;
    UCHAR byte;

    Begin(); FakeSrCdc(1, 0, 16);
    CHECK(Attach() == RDCUCL_OK && OpenWithRx(&g_u, 0, UpRxFilter, 0) == 0);
    Settle();
    g_u.FlowAddr = (AC_UPTR)g_u.Rx;
    g_u.FlowSize = 1;
    g_u.FlowRx.Addr = &g_u.FlowAddr;
    g_u.FlowRx.Size = &g_u.FlowSize;
    g_u.FlowRx.Count = &g_u.FlowCount;
    g_u.FlowRx.Get = &g_u.FlowGet;
    g_u.FlowRx.Put = &g_u.FlowPut;
    AcDefaultDcb(&g_u.FlowDcb, 1);
    g_u.FlowDcb.BitMask |= AC_fOutX;

    CHECK(FakeSrIn(0x81, "a\x13", 2) && g_u.FlowCount == 1 &&
          (g_u.Flow.Status & AC_fXoffHold));
    Send(&g_u, "w", 1);
    CHECK(Queued(0x02) == 0);
    CHECK(FakeSrIn(0x81, "b", 1) && Queued(0x81) == 7);
    CHECK(FakeSrIn(0x81, "\x11", 1));
    Settle();
    CHECK(!(g_u.Flow.Status & AC_fXoffHold) && g_u.FlowCount == 1 && Queued(0x81) == 7);
    CHECK(Queued(0x02) == 1 && FakeLeComplete(FakeSrPipe(0x02), RDCUCL_OK, 1));
    CHECK(AcRxGet(&g_u.FlowRx, &g_u.FlowDcb, &g_u.Flow, &byte, 1, &actions) == 1 && byte == 'a');
    CHECK(Kick(&g_u, UCK_RX) == 0);
    Settle();

    CHECK(FakeSrIn(0x81, "c\x13", 2) && (g_u.Flow.Status & AC_fXoffHold));
    g_u.Flow.Status &= ~AC_fXoffHold;     /* SET_XON */
    CHECK(AcRxGet(&g_u.FlowRx, &g_u.FlowDcb, &g_u.Flow, &byte, 1, &actions) == 1 && byte == 'b');
    CHECK(Kick(&g_u, UCK_RX) == 0);
    Settle();
    CHECK(!(g_u.Flow.Status & AC_fXoffHold));
    CHECK(AcRxGet(&g_u.FlowRx, &g_u.FlowDcb, &g_u.Flow, &byte, 1, &actions) == 1 && byte == 'c');
    CHECK(Queued(0x81) == 8);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();
}

static void TestData(void)
{
    UCHAR big[300];
    ULONG i;

    for (i = 0; i < sizeof(big); i++) big[i] = (UCHAR)i;
    Begin(); FakeSrCdc(1, 0, 16);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    CHECK(Queued(0x81) == 8 && Queued(0x83) == 1 && Queued(0x02) == 0 && FakeSrPipe(0x81)->Head->Length == 64);
    CHECK(FakeSrIn(0x81, "hello", 5) && g_u.RxLen == 5 && memcmp(g_u.Rx, "hello", 5) == 0);
    CHECK(Queued(0x81) == 8);

    /* A full upper side holds the read, and only a kick gives it again. */
    g_u.RxRoom = 3;
    CHECK(FakeSrIn(0x81, "abcdef", 6) && g_u.RxLen == 8 && Queued(0x81) == 7);
    i = g_u.RxCalls;
    CHECK(FakeSrIn(0x81, "gh", 2) && g_u.RxLen == 8 && Queued(0x81) == 6);
    Settle();
    CHECK(g_u.RxCalls == i);
    g_u.RxRoom = 100;
    CHECK(Kick(&g_u, UCK_RX) == 0);
    Settle();
    CHECK(g_u.RxLen == 13 && memcmp(g_u.Rx, "helloabcdefgh", 13) == 0 && Queued(0x81) == 8);

    /* Purge drops what is held, and nothing else. */
    g_u.RxRoom = 0;
    FakeSrIn(0x81, "xyz", 3);
    CHECK(Queued(0x81) == 7 && Kick(&g_u, UCK_PURGE_RX) == 0);
    Settle();
    CHECK(Queued(0x81) == 8);
    g_u.RxRoom = 100;
    FakeSrIn(0x81, "q", 1);
    CHECK(g_u.RxLen == 14 && g_u.Rx[13] == 'q');

    /* One OUT at a time. */
    Send(&g_u, big, 300);
    CHECK(Queued(0x02) == 1 && FakeSrPipe(0x02)->Head->Length == 300);
    CHECK(memcmp(FakeSrPipe(0x02)->Head->Buffer, big, 300) == 0);
    Send(&g_u, "more", 4);
    CHECK(Queued(0x02) == 1);
    FakeLeComplete(FakeSrPipe(0x02), RDCUCL_OK, 300);
    CHECK(g_u.Done == 1 && g_u.Sent == 300 && Queued(0x02) == 1 && FakeSrPipe(0x02)->Head->Length == 4);
    CHECK(Kick(&g_u, UCK_PURGE_TX) == 0);
    CHECK(FakeLeCancelsPending() == 1);
    FakeLeCancelWork();
    CHECK(g_u.Done == 2 && g_u.Sent == 300 && g_u.Idle == 1 && Queued(0x02) == 0);
    Send(&g_u, "again", 5);
    CHECK(Queued(0x02) == 1);

    /* A refused OUT: told, reset, no pull meanwhile. */
    FakeLeComplete(FakeSrPipe(0x02), RDCUCL_OK, 5);
    FakeLe.RefuseNext = RDCUCL_E_NOMEM;
    i = g_u.Done;
    Send(&g_u, "lost", 4);
    CHECK(g_u.Done == i + 1 && Queued(0x02) == 0 && FakeLe.PipeResets == 1);
    Send(&g_u, "kept", 4);
    CHECK(Queued(0x02) == 1);
    CHECK(g_u.MaxCall == 1);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();
}

/* ---- halts ------------------------------------------------------------------------ */

static void TestHaltState(ULONG endpoint)
{
    static const UCHAR dsr[10] = { 0xA1, 0x20, 0, 0, 0, 0, 2, 0, AC_SS_DSR, 0 };
    ULONG nb = 0;
    int k;

    Begin(); FakeSrCdc(1, 0, 16);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    CHECK(FakeSrIn(0x83, dsr, sizeof(dsr)) && g_u.States == 1 && g_u.Last == AC_SS_DSR);
    CHECK(FakeLeComplete(FakeSrPipe(endpoint), RDCUCL_E_STALL, 0));
    /* Run one work entry per attempt so each reset sees a one-shot failure. */
    for (k = 0; k < 3; k++) {
        CHECK(g_wakes != g_h.Wakes);
        g_wakes = g_h.Wakes;
        FakeLe.PipeResetStatus = RDCUCL_E_STALL;
        ClFhEnter(&g_h, CLFH_ENT_WORK);
        CHECK(RdcuSrClass.Work(g_i, &nb) == RDCUCL_WORK_IDLE);
        ClFhLeave(&g_h, CLFH_ENT_WORK);
        CHECK(FakeLe.PipeResetStatus == RDCUCL_OK);
    }
    Settle();
    CHECK(Queued(endpoint) == 0 && FakeLe.PipeResets == 0);
    CHECK(g_u.States == 2 && g_u.Last == (AC_SS_DSR | AC_SS_OVERRUN));
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();
}

static void TestHalts(void)
{
    static const UCHAR dsr[10] = { 0xA1, 0x20, 0, 0, 0, 0, 2, 0, AC_SS_DSR, 0 };
    int k;

    Begin(); FakeSrCdc(1, 0, 16);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    FakeLeComplete(FakeSrPipe(0x81), RDCUCL_E_STALL, 0);
    Settle();
    CHECK(FakeLe.PipeResets == 1 && Queued(0x81) == 8 && g_u.States == 0);
    FakeSrIn(0x81, "ok", 2);
    CHECK(FakeSrIn(0x83, dsr, sizeof(dsr)) && g_u.States == 1);
    for (k = 0; k < 3; k++) {
        FakeLeComplete(FakeSrPipe(0x81), RDCUCL_E_STALL, 0);
        Settle();
        CHECK(Queued(0x81) == 8 && g_u.States == 1);
    }
    for (k = 0; k < 8; k++)
        CHECK(FakeLeComplete(FakeSrPipe(0x81), RDCUCL_E_STALL, 0));
    Settle();
    CHECK(FakeLe.PipeResets == 4 && Queued(0x81) < 8);      /* three without a byte: left halted */
    CHECK(g_u.States == 2 && g_u.Last == (AC_SS_DSR | AC_SS_OVERRUN));
    Send(&g_u, "out", 3);
    CHECK(Queued(0x02) == 1);                               /* the other way still runs */
    FakeLeComplete(FakeSrPipe(0x02), RDCUCL_E_STALL, 0);
    Settle();
    CHECK(FakeLe.PipeResets == 5 && g_u.Done == 1 && g_u.Sent == 0);
    Send(&g_u, "out", 3);
    CHECK(Queued(0x02) == 1);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();
}

/* ---- the operations ----------------------------------------------------------------- */

#define ALL 0x1FFFF

static void TestOps(void)
{
    ULONG n, i;

    Begin(); FakeSrCdc(1, 0, 16);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    CHECK(Set(&g_u, 115200, AC_fBinary, ALL) == 0);
    Settle();
    CHECK(FakeSr.Count == 2 && FakeSrIs(0, 0x21, 0x20, 0, 0, 7) && FakeSrIs(1, 0x21, 0x22, 3, 0, 0));
    CHECK(FakeSr.Log[0].Data[0] == 0x00 && FakeSr.Log[0].Data[1] == 0xC2 && FakeSr.Log[0].Data[2] == 1 && FakeSr.Log[0].Data[6] == 8);
    CHECK(Set(&g_u, 115200, AC_fBinary, ALL) == 0);
    Settle();
    CHECK(FakeSr.Count == 2);                               /* nothing changed, nothing sent */
    CHECK(Set(&g_u, 0, AC_fBinary, AC_mBaudRate) == AC_IE_BAUDRATE);
    CHECK(Set(&g_u, 0, AC_fBinary | AC_fDTRDisable, ALL) == AC_IE_BAUDRATE);
    Settle();
    CHECK(FakeSr.Count == 2);

    /* In call order, none coalesced (a reset sequence of lines). */
    n = FakeSr.Count;
    for (i = 0; i < 6; i++)
        CHECK(Op(&g_u, UCOP_CONTROL, i & 3) == 0);
    CHECK(Op(&g_u, UCOP_BREAK, 0xFFFF) == 0 && Op(&g_u, UCOP_BREAK, 0) == 0);
    Settle();
    for (i = 0; i < 6; i++)
        CHECK(FakeSrIs(n + i, 0x21, 0x22, i & 3, 0, 0));
    CHECK(FakeSrIs(n + 6, 0x21, 0x23, 0xFFFF, 0, 0) && FakeSrIs(n + 7, 0x21, 0x23, 0, 0, 0) && FakeSr.Count == n + 8);

    /* The queue full: refused, and a setting held back, not lost, in order. */
    for (n = 0; Op(&g_u, UCOP_CONTROL, 1) == 0 && n < 100; n++)
        ;
    CHECK(n == UC_OPS - UC_OPS_RESERVED);
    CHECK(Op(&g_u, UCOP_CONTROL, 1) == RDCUSR_E_FULL);
    CHECK(Set(&g_u, 1200, AC_fBinary | AC_fDTRDisable, ALL) == 0);
    CHECK(Op(&g_u, UCOP_CONTROL | UCOP_F_CLOSING, 3) == RDCUSR_E_FULL);     /* behind what is owed */
    Settle();
    CHECK(FakeSrIs(FakeSr.Count - 2, 0x21, 0x20, 0, 0, 7) && FakeSrIs(FakeSr.Count - 1, 0x21, 0x22, 2, 0, 0));
    CHECK(FakeSr.Log[(FakeSr.Count - 2) % FSR_LOG].Data[0] == 0xB0);

    /* The 1200-baud touch: the line, then the drop at the close, whatever the queue. */
    for (i = 0; i < 100 && Op(&g_u, UCOP_CONTROL, 1) == 0; i++)
        ;
    CHECK(Set(&g_u, 300, AC_fBinary, ALL) == 0);
    n = FakeSr.Count;
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    CHECK(Open(&g_v, 0) == RDCUSR_E_BUSY);                  /* the close still runs */
    FakeLeCancelWork();
    Settle();
    i = FakeSr.Count;
    CHECK(i == n + (UC_OPS - UC_OPS_RESERVED) + 4);
    CHECK(FakeSrIs(i - 4, 0x21, 0x20, 0, 0, 7) && FakeSrIs(i - 3, 0x21, 0x22, 3, 0, 0) &&
          FakeSrIs(i - 2, 0x21, 0x22, 0, 0, 0) && FakeSrIs(i - 1, 0x21, 0x22, 0, 0, 0));
    CHECK(Open(&g_u, 0) == 0);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();

    /* The reserved close must end a break even when cleanup cannot queue it. */
    Begin(); FakeSrCdc(1, 0, 16);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    n = FakeSr.Count;
    CHECK(Op(&g_u, UCOP_BREAK, 0xFFFF) == 0);
    Settle();
    CHECK(FakeSrIs(n, 0x21, 0x23, 0xFFFF, 0, 0));
    for (i = 0; Op(&g_u, UCOP_CONTROL, 1) == 0 && i < 100; i++)
        ;
    CHECK(i == UC_OPS - UC_OPS_RESERVED);
    CHECK(Op(&g_u, UCOP_BREAK, 0) == RDCUSR_E_FULL);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    FakeLeCancelWork();
    Settle();
    n = FakeSr.Count;
    CHECK(FakeSrIs(n - 2, 0x21, 0x23, 0, 0, 0) && FakeSrIs(n - 1, 0x21, 0x22, 0, 0, 0));
    End();

    Begin(); FakeSrCdc(1, 0, 16);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    CHECK(Op(&g_u, UCOP_BREAK, 0xFFFF) == 0);
    Settle();
    n = FakeSr.Count;
    FakeSr.FailAt = 2;
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    FakeLeCancelWork();
    Settle();
    CHECK(FakeSr.FailAt == 0 && FakeSrIs(n + 1, 0x21, 0x23, 0, 0, 0) &&
          FakeSrIs(n + 2, 0x21, 0x22, 0, 0, 0));
    n = FakeSr.Count;
    CHECK(Open(&g_u, 0) == 0);
    Settle();
    CHECK(FakeSr.Count == n + 1 && FakeSrIs(n, 0x21, 0x23, 0, 0, 0));
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();

    /* Break only where it can be sent; a failed request does not stop the queue. */
    Begin(); FakeSrCp210x(AC_CP_2105, 2);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 1) == 0);
    Settle();
    n = FakeSr.Count;
    CHECK(Op(&g_u, UCOP_BREAK, 0xFFFF) == 0);
    Settle();
    CHECK(FakeSr.Count == n);
    FakeSr.FailAt = 1;
    CHECK(Op(&g_u, UCOP_CONTROL, 3) == 0 && Op(&g_u, UCOP_CONTROL, 1) == 0);
    Settle();
    CHECK(FakeSr.Count == n + 2);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();
}

/* ---- notifications (S3) ------------------------------------------------------------- */

/* The bytes as the device sends them, by packets, into the requests that
   wait. frame: the USB bytes of one received character. */
static void FeedBurst(UCHAR ep, ULONG maxPacket, const UCHAR *data, ULONG length, ULONG frame)
{
    RDCUCL_PIPE *pipe = FakeSrPipe(ep);
    ULONG at, pending = 0;

    CHECK(Queued(ep) == 8);
    for (at = 0; at < length;) {
        ULONG packet = length - at < maxPacket ? length - at : maxPacket;
        CHECK(pipe != NULL && pipe->Head != NULL);
        if (pipe == NULL || pipe->Head == NULL)
            break;
        CHECK(pipe->Head->Length == maxPacket);
        pending += packet;
        at += packet;
        /* The controller completes only a filled request or a short packet.
           After the last data packet the endpoint NAKs. */
        if (pending == pipe->Head->Length || packet < maxPacket) {
            CHECK(FakeSrIn(ep, data + at - pending, pending));
            CHECK(g_u.RxLen == at / frame);
            CHECK(Queued(ep) == 8);
            pending = 0;
        }
    }
}

static void TestCdcBurst(ULONG maxPacket, ULONG length)
{
    UCHAR data[1024];
    ULONG at, ep;

    for (at = 0; at < length; at++)
        data[at] = (UCHAR)(at ^ (at >> 8));
    Begin(); FakeSrCdc(1, 0, 16);
    if (maxPacket == 512)
        FakeLe.Dev.Speed = RDCUCL_SPEED_HIGH;
    /* The final two descriptors are the bulk IN and OUT endpoints. */
    for (ep = FakeSrConfigLength - 14; ep < FakeSrConfigLength; ep += 7) {
        FakeSrConfig[ep + 4] = (UCHAR)maxPacket;
        FakeSrConfig[ep + 5] = (UCHAR)(maxPacket >> 8);
    }
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    CHECK(Set(&g_u, 115200, AC_fBinary, ALL) == 0);
    Settle();
    CheckRxSlots(maxPacket);            /* every system */
    FeedBurst(0x81, maxPacket, data, length, 1);
    CHECK(g_u.RxLen == length && memcmp(g_u.Rx, data, length) == 0);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();
}

/* A burst of whole packets from each bridge whose receive data is a bulk
   stream of several requests, then NAKs. The FTDI is not here: it ends a
   burst with its status bytes. The MCT and OTi parts read one packet at a
   time by their own rule. */
static void TestBridgeBurst(int family, ULONG packets)
{
    static const UCHAR ids[][4] = {     /* Belkin, ARK3116, Fintek, Exar */
        { 0x0D, 0x05, 3, 1 }, { 0x47, 0x65, 0x32, 0x02 },
        { 0x34, 0x19, 0x06, 0x07 }, { 0xE2, 0x04, 0x10, 0x14 }
    };
    UCHAR data[512], ep;
    ULONG at, max, length, frame = family == AC_FAM_FINTEK ? 2 : 1;
    int id = -1;

    Begin();
    switch (family) {
    case AC_FAM_CH341:   FakeSrCh34x(0x31); break;
    case AC_FAM_PL2303:  FakeSrPl2303(0x0110, 0x0300, 0); break;
    case AC_FAM_CP210X:  FakeSrCp210x(2, 1); break;
    case AC_FAM_MCS78:   FakeSrMos(0x7820); break;
    case AC_FAM_BELKIN:  FakeSrOti(); id = 0; break;
    case AC_FAM_ARK:     FakeSrOti(); id = 1; break;
    case AC_FAM_FINTEK:  FakeSrPl2303(0x0200, 0x0100, 0); id = 2; break;
    default:             FakeSrCdc(1, 0, 16); id = 3; break;
    }
    if (id >= 0)
        memcpy(FakeSrDevice + 8, ids[id], sizeof(ids[id]));
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    CHECK(g_u.Port->Chip.Family == family);
    ep = g_u.Port->Func.BulkIn;
    max = g_u.Port->Func.InMax;
    length = packets * max;
    CHECK(max >= 32 && length <= sizeof(data));
    CheckRxSlots(max);                  /* 95, 98 and ME: one packet a slot */
    memset(data, 0, sizeof(data));
    for (at = frame - 1; at < length; at += frame)
        data[at] = (UCHAR)(at + 1);
    FeedBurst(ep, max, data, length, frame);
    CHECK(g_u.RxLen == length / frame);
    for (at = 0; at < length / frame; at++)
        CHECK(g_u.Rx[at] == data[at * frame + frame - 1]);
    Settle();
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();
}

static void CheckRxLengths(UCHAR ep, ULONG length)
{
    const RDCUCL_XFER *x;
    RDCUCL_PIPE *pipe = FakeSrPipe(ep);

    CHECK(Queued(ep) == 8);
    for (x = pipe->Head; x != NULL; x = (const RDCUCL_XFER *)x->Lower[0])
        CHECK(x->Length == length);
}

/* The length of every bulk IN request, at the opening rate and at 921600:
   on 95, 98 and ME one packet for every family but the FTDI; on NT the
   bridges keep the long request and only CDC-ACM reads one packet. The
   slots are sized the same way: RdcUsbSerialRxSize (4096) for a long
   request, one packet otherwise. */
static void TestBridgeRates(BOOLEAN nt)
{
    enum { PART_CH34X, PART_PL2303, PART_CDC, PART_FTDI };
    static const struct { int Part; ULONG Max; } parts[] = {
        { PART_CH34X, 32 }, { PART_PL2303, 64 }, { PART_CDC, 64 }, { PART_FTDI, 64 }
    };
    unsigned i;
    UCHAR ep;
    ULONG want;

    for (i = 0; i < sizeof(parts) / sizeof(*parts); i++) {
        Begin();
        RdcuSrLongBridgeRx = nt;
        switch (parts[i].Part) {
        case PART_CH34X:  FakeSrCh34x(0x31); break;
        case PART_PL2303: FakeSrPl2303(0x0110, 0x0300, 0); break;
        case PART_CDC:    FakeSrCdc(1, 0, 16); break;
        default:          FakeSrFtdi(0x0600); break;
        }
        CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
        Settle();
        ep = g_u.Port->Func.BulkIn;
        CHECK(g_u.Port->Func.InMax == parts[i].Max);
        want = parts[i].Part == PART_CDC ? parts[i].Max :
               parts[i].Part == PART_FTDI || nt ? 4096 : parts[i].Max;
        CheckRxSlots(want);
        CheckRxLengths(ep, want);
        CHECK(Set(&g_u, 921600, AC_fBinary, ALL) == 0);
        Settle();
        CheckRxLengths(ep, want);
        CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
        End();
        RdcuSrLongBridgeRx = FALSE;
    }
}

static void TestBridgeBursts(void)
{
    static const int families[] = { AC_FAM_CH341, AC_FAM_PL2303, AC_FAM_CP210X, AC_FAM_MCS78,
                                    AC_FAM_BELKIN, AC_FAM_ARK, AC_FAM_FINTEK, AC_FAM_EXAR };
    unsigned i;
    ULONG packets;

    for (i = 0; i < sizeof(families) / sizeof(*families); i++)
        for (packets = 1; packets <= 4; packets++)
            TestBridgeBurst(families[i], packets);
}

static void UnexpectedCdcSubmit(RDCUCL_XFER *xfer)
{
    (void)xfer;
    CHECK(0);
}

static void TestCdcZeroPacket(void)
{
    ULONG in;

    Begin(); FakeSrCdc(1, 0, 16);
    in = FakeSrConfigLength - 14;
    CHECK(FakeSrConfig[in + 2] == 0x81);
    FakeSrConfig[in + 4] = FakeSrConfig[in + 5] = 0;
    FakeLe.SubmitHook = UnexpectedCdcSubmit;
    CHECK(Attach() == RDCUCL_E_NOT_SUPPLIED);
    Settle();
    CHECK(FakeLe.SubmitHook == UnexpectedCdcSubmit && FakeSrPipe(0x81) == NULL);
    FakeLe.SubmitHook = NULL;
    End();
}

/* A completion on another processor while a submit of the pump has not come
   back: no second submit may be made meanwhile (the adapter holds the first
   one back until its submit returns, so a later one would overtake it). */
static int OrdIn, OrdNested;
static void OrdNest(RDCUCL_XFER *x) { (void)x; if (OrdIn) OrdNested++; }
static void OrdHook(RDCUCL_XFER *x)
{
    static const UCHAR d[1] = { 0x55 };
    (void)x;
    OrdIn = 1; FakeLe.SubmitHook = OrdNest;
    CHECK(FakeSrIn(0x81, d, 1));
    FakeLe.SubmitHook = NULL; OrdIn = 0;
}
static void TestPumpAlone(void)
{
    static const UCHAR d[1] = { 0x11 };
    ULONG room;
    Begin(); FakeSrCdc(1, 0, 16);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    CHECK(Queued(0x81) == 8);
    room = g_u.RxRoom; g_u.RxRoom = 0;
    CHECK(FakeSrIn(0x81, d, 1)); CHECK(FakeSrIn(0x81, d, 1));
    CHECK(Queued(0x81) == 6);
    g_u.RxRoom = room;
    CHECK(Kick(&g_u, UCK_PURGE_RX) == 0);
    FakeLe.SubmitHook = OrdHook;
    Deferred();
    CHECK(FakeLe.SubmitHook == NULL);
    CHECK(OrdNested == 0);
    Settle();
    CHECK(Queued(0x81) == 8);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();
}

static void TestNotify(void)
{
    static const UCHAR st[10] = { 0xA1, 0x20, 0, 0, 0, 0, 2, 0, 3, 0 };
    UCHAR other[10], two[20];
    static const USHORT maxes[4] = { 8, 10, 16, 64 };
    int k;

    for (k = 0; k < 4; k++) {
        Begin(); FakeSrCdc(1, 0, maxes[k]);
        CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
        Settle();
        CHECK(FakeSrPipe(0x83)->Head->Length == maxes[k]);  /* one packet */
        if (maxes[k] == 8) {
            CHECK(FakeSrIn(0x83, st, 8) && g_u.States == 0);
            CHECK(FakeSrIn(0x83, st + 8, 2));
        } else {
            CHECK(FakeSrIn(0x83, st, 10));
        }
        CHECK(g_u.States == 1 && g_u.Last == 3 && Queued(0x83) == 1);
        CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
        End();
    }
    Begin(); FakeSrCdc(1, 0, 8);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    /* Cut short: dropped, and the next read whole. */
    FakeSrIn(0x83, st, 4);
    FakeSrIn(0x83, st, 8); FakeSrIn(0x83, st + 8, 2);
    CHECK(g_u.States == 1);
    /* Not a notification: dropped. */
    FakeSrIn(0x83, "garbage!", 8);
    FakeSrIn(0x83, st, 8); FakeSrIn(0x83, st + 8, 2);
    CHECK(g_u.States == 2);
    /* A foreign notification passed over. */
    memcpy(other, st, 10); other[1] = 0x00;
    FakeSrIn(0x83, other, 8); FakeSrIn(0x83, other + 8, 2);
    CHECK(g_u.States == 2);
    /* A length no buffer holds: dropped, read again. */
    memcpy(other, st, 10); other[6] = 0xFF; other[7] = 0xFF;
    FakeSrIn(0x83, other, 8);
    FakeSrIn(0x83, st, 8); FakeSrIn(0x83, st + 8, 2);
    CHECK(g_u.States == 3);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();
    /* Two in one packet. */
    Begin(); FakeSrCdc(1, 0, 64);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    memcpy(two, st, 10); memcpy(two + 10, st, 10); two[18] = 1;
    CHECK(FakeSrIn(0x83, two, 20) && g_u.States == 2 && g_u.Last == 1);
    CHECK(FakeLeComplete(FakeSrPipe(0x83), RDCUCL_E_STALL, 0));
    Settle();
    CHECK(FakeLe.PipeResets == 1 && Queued(0x83) == 1 && Queued(0x81) == 8);
    CHECK(FakeSrIn(0x83, st, sizeof(st)) && g_u.States == 3 && g_u.Last == 3);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();
    Begin(); FakeSrPl2303(0x0110, 0x0300, 0);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    memset(other, 0, 10); other[8] = 0x81;
    CHECK(FakeSrPipe(0x81)->Head->Length == 10 && FakeSrIn(0x81, other, 10) && g_u.Last == 0x01);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();
}

/* ---- the bridges' opens, polls and waits ---------------------------------------------- */

static void TestNotifyHalts(void)
{
    static const UCHAR lines[] = { 0xA1, 0x20, 0, 0, 0, 0, 2, 0, AC_SS_DCD | AC_SS_RING, 0 };
    ULONG k;

    Begin(); FakeSrCdc(1, 0, 8);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    CHECK(FakeSrIn(0x83, lines, 8) && g_u.States == 0);
    CHECK(FakeLeComplete(FakeSrPipe(0x83), RDCUCL_E_STALL, 0));
    Settle();
    CHECK(FakeSrIn(0x83, lines, 8) && g_u.States == 0);
    CHECK(FakeSrIn(0x83, lines + 8, 2) && g_u.States == 1 && g_u.Last == lines[8]);
    for (k = 0; k < 4; k++) {
        CHECK(FakeLeComplete(FakeSrPipe(0x83), RDCUCL_E_STALL, 0));
        Settle();
        CHECK(FakeSrIn(0x83, lines, 8) && FakeSrIn(0x83, lines + 8, 2));
    }
    CHECK(FakeLe.PipeResets == 5 && g_u.States == 5);
    for (k = 0; k < 4; k++) {
        CHECK(FakeLeComplete(FakeSrPipe(0x83), RDCUCL_E_STALL, 0));
        Settle();
    }
    CHECK(FakeLe.PipeResets == 8 && Queued(0x83) == 0);
    CHECK(g_u.States == 6 && g_u.Last == (ULONG)(lines[8] | AC_SS_OVERRUN));

    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    FakeLeCancelWork();
    Settle();
    CHECK(Open(&g_u, 0) == 0);
    Settle();
    CHECK(FakeLeComplete(FakeSrPipe(0x83), RDCUCL_E_STALL, 0));
    FakeLe.PipeResetStatus = RDCUCL_E_KEPT;
    Settle();
    CHECK(FakeLe.PipeResets == 8 && Queued(0x83) == 0);
    CHECK(g_u.States == 1 && g_u.Last == AC_SS_OVERRUN);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();
}

static void BreakDuringPull(UP *u)
{
    ULONG n = FakeSr.Count;
    int was = ClFhContext();
    UCIF_OP op;

    u->OnPull = NULL;
    memset(&op, 0, sizeof(op));
    op.Op = UCOP_BREAK;
    op.Value = 0xFFFF;
    ClFhSetContext(CLFH_CTX_WORK);
    CHECK(RdcuSrControl(u->Port, &op) == 0);
    Work();
    ClFhSetContext(was);
    CHECK(FakeSr.Count == n);
}

static void TestRestrictedBreak(void)
{
    ULONG n, divisor;
    RDCUCL_XFER *x;

    Begin(); FakeSrCh34x(0x30);
    FakeSr.ChNoBreak = TRUE;
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    CHECK(Set(&g_u, 110, AC_fBinary, ALL) == 0);
    Settle();
    n = FakeSr.Count;
    CHECK(Op(&g_u, UCOP_BREAK, 0xFFFF) == 0);
    Settle();
    divisor = AcCh341DivisorLimited(46) | 0x80;
    CHECK(FakeSrIs(n, 0x40, 0x9A, 0x1312, divisor, 0));
    x = FakeSrPipe(0x02)->Head;
    CHECK(x != NULL && x->Length == 1 && ((UCHAR *)x->Buffer)[0] == 0);
    if (x != NULL)
        CHECK(FakeLeComplete(FakeSrPipe(0x02), RDCUCL_OK, 1));
    Pass(195);
    CHECK(FakeSr.Count == n + 2 && g_u.Done == 0);
    Pass(1);
    divisor = AcCh341DivisorLimited(110) | 0x80;
    CHECK(FakeSrIs(n + 2, 0x40, 0x9A, 0x1312, divisor, 0));
    n = FakeSr.Count;
    CHECK(Op(&g_u, UCOP_BREAK, 0xFFFF) == 0);
    Settle();
    Pass(999);
    CHECK(FakeSr.Count == n + 2 && Queued(0x02) == 1);
    Pass(1);
    CHECK(FakeLeCancelsPending() == 1 && FakeSr.Count == n + 2);
    Pass(10);
    CHECK(FakeLeCancelsPending() == 1 && FakeSr.Count == n + 2);
    FakeLeCancelWork();
    Settle();
    CHECK(FakeSrIs(n + 2, 0x40, 0x9A, 0x1312, divisor, 0));

    /* The NUL can reach the device before the cancel is serviced. */
    n = FakeSr.Count;
    CHECK(Op(&g_u, UCOP_BREAK, 0xFFFF) == 0);
    Settle();
    Pass(1000);
    CHECK(FakeLeCancelsPending() == 1 && FakeSr.Count == n + 2);
    CHECK(FakeLeComplete(FakeSrPipe(0x02), RDCUCL_OK, 1));
    FakeLeCancelWork();
    Pass(195);
    CHECK(FakeSr.Count == n + 2);
    Pass(1);
    CHECK(FakeSrIs(n + 2, 0x40, 0x9A, 0x1312, divisor, 0));
    CHECK(g_u.Done == 0);
    n = FakeSr.Count;
    g_u.OnPull = BreakDuringPull;
    Send(&g_u, "x", 1);
    x = FakeSrPipe(0x02)->Head;
    CHECK(FakeSr.Count == n && x != NULL && x->Length == 1 && ((UCHAR *)x->Buffer)[0] == 'x');
    CHECK(FakeLeComplete(FakeSrPipe(0x02), RDCUCL_OK, 1));
    Settle();
    CHECK(FakeSr.Count == n + 2);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();
}

static void TestSioTx(void)
{
    static const ULONG lengths[] = { 4, 63, 64, 200, 4, 4 };
    static const ULONG actual[] = { 5, 64, 66, 204, 1, 3 };
    static const ULONG sent[] = { 4, 63, 64, 200, 0, 2 };
    static const UCHAR status[] = { 0x31, 0x60 };
    UCHAR payload[200];
    ULONG i, j, at, wire, count, total = 0;
    RDCUCL_XFER *x;

    Begin(); FakeSrFtdi(0x0100);
    FakeSrDevice[10] = 0x72; FakeSrDevice[11] = 0x83;
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    CHECK(FakeSrIn(0x81, status, sizeof(status)));
    for (i = 0; i < sizeof(payload); i++)
        payload[i] = (UCHAR)i;
    memcpy(payload, "ATZ\r", 4);
    for (i = 0; i < sizeof(lengths) / sizeof(lengths[0]); i++) {
        Send(&g_u, payload, lengths[i]);
        x = FakeSrPipe(0x02)->Head;
        CHECK(x != NULL && x->Length == lengths[i] + (lengths[i] + 62) / 63);
        if (x == NULL)
            break;
        for (at = wire = 0; at < lengths[i]; at += count) {
            count = lengths[i] - at;
            if (count > 63)
                count = 63;
            if (wire + 1 + count > x->Length)
                break;
            CHECK(((UCHAR *)x->Buffer)[wire++] == (UCHAR)((count << 2) | 1));
            for (j = 0; j < count; j++, wire++)
                CHECK(((UCHAR *)x->Buffer)[wire] == payload[at + j]);
        }
        CHECK(at == lengths[i] && wire == x->Length);
        CHECK(FakeLeComplete(FakeSrPipe(0x02), RDCUCL_OK,
                             actual[i] < x->Length ? actual[i] : x->Length));
        total += sent[i];
        CHECK(g_u.Done == i + 1 && g_u.Sent == total);
    }
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();
}

static void TestFtdiPacketOrder(void)
{
    UCHAR bulk[67];

    Begin(); FakeSrFtdi(0x0600);
    CHECK(Attach() == RDCUCL_OK && OpenWithRx(&g_u, 0, UpRxFilter, 1) == 0);
    Settle();
    memset(bulk, 'a', sizeof(bulk));
    bulk[0] = 0x10; bulk[1] = 0x60;
    AcDefaultDcb(&g_u.FlowDcb, 1);
    g_u.FlowDcb.BitMask |= AC_fOutX;
    bulk[10] = (UCHAR)g_u.FlowDcb.XoffChar;
    bulk[11] = (UCHAR)g_u.FlowDcb.XonChar;
    bulk[64] = 0x30; bulk[65] = 0x64; bulk[66] = 'b';
    g_u.RxRoom = 1;
    CHECK(FakeSrPipe(0x81)->Head->Length == 4096);
    CHECK(FakeSrIn(0x81, bulk, sizeof(bulk)));
    CHECK(g_u.RxLen == 1 && g_u.PacketCount == 1 && g_u.PacketAt[0] == 0);
    g_u.RxRoom = sizeof(g_u.Rx) - g_u.RxLen;
    CHECK(Kick(&g_u, UCK_RX) == 0);
    Settle();
    CHECK(g_u.RxLen == 61 && g_u.Rx[59] == 'a' && g_u.Rx[60] == 'b');
    CHECK(g_u.PacketCount == 2 && g_u.PacketAt[1] == 60 &&
          g_u.PacketState[1] == (AC_SS_DSR | AC_SS_PARITY));

    bulk[0] = 0x10;
    CHECK(FakeSrIn(0x81, bulk, 2));
    CHECK(g_u.PacketCount == 3 && g_u.PacketAt[2] == 61 && g_u.RxLen == 61);
    {
        ULONG nb = 0;
        int k;

        CHECK(FakeLeComplete(FakeSrPipe(0x81), RDCUCL_E_STALL, 0));
        for (k = 0; k < 3; k++) {
            g_wakes = g_h.Wakes;
            FakeLe.PipeResetStatus = RDCUCL_E_STALL;
            ClFhEnter(&g_h, CLFH_ENT_WORK);
            CHECK(RdcuSrClass.Work(g_i, &nb) == RDCUCL_WORK_IDLE);
            ClFhLeave(&g_h, CLFH_ENT_WORK);
            CHECK(FakeLe.PipeResetStatus == RDCUCL_OK);
        }
        Settle();
        CHECK(g_u.Last == (AC_SS_OVERRUN | UCIF_SS_RX_LOST) && g_u.PacketCount == 3);
    }
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();
}

static void TestChips(void)
{
    ULONG n, m, k;
    static const UCHAR pkt[4] = { 0x31, 0x60, 'h', 'i' };
    static const UCHAR bare[2] = { 0x11, 0x60 };

    /* FTDI: no transfer before the open, no OUT before a fresh status. */
    Begin(); FakeSrFtdi(0x0600);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    CHECK(Queued(0x81) == 0);
    Settle();
    CHECK(FakeSrIs(0, 0x40, 0, 0, 0, 0) && Queued(0x81) == 8);
    Send(&g_u, "data", 4);
    CHECK(Queued(0x02) == 0);
    CHECK(FakeSrIn(0x81, pkt, 4) && g_u.RxLen == 2 && g_u.States == 1 && g_u.Last == AC_SS_DSR);
    CHECK(Queued(0x02) == 1);
    CHECK(FakeSrIn(0x81, pkt, 4) && g_u.States == 1);       /* the lines unchanged */
    CHECK(FakeSrIn(0x81, bare, 2) && g_u.States == 2 && Queued(0x81) == 8 && g_u.RxLen == 4);
    /* Settings go before the data behind them. */
    FakeLeComplete(FakeSrPipe(0x02), RDCUCL_OK, 4);
    CHECK(Set(&g_u, 9600, AC_fBinary, ALL) == 0);
    g_u.TxLen = g_u.TxAt = 0;
    memcpy(g_u.Tx, "z", 1); g_u.TxLen = 1;
    Kick(&g_u, UCK_TX);
    Deferred();
    CHECK(Queued(0x02) == 0);
    Work();
    CHECK(Queued(0x02) == 1);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();
    /* And with no status at all, after the wait. */
    Begin(); FakeSrFtdi(0x0600);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    Send(&g_u, "data", 4);
    Pass(UC_POLL_MS * 2 + 10);
    CHECK(Queued(0x02) == 0);
    Pass(UC_POLL_MS * 2);
    CHECK(Queued(0x02) == 1);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();

    /* CP210x: polled while open, a change told once. */
    Begin(); FakeSrCp210x(AC_CP_2104, 1);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    Pass(UC_POLL_MS + 5);
    CHECK(g_u.States == 1 && g_u.Last == AC_SS_DSR);
    Pass(UC_POLL_MS * 2);
    CHECK(g_u.States == 1);
    FakeSr.ModemStatus = 0xB0;
    FakeSr.CommErrors = 0x1F;
    Pass(UC_POLL_MS + 5);
    CHECK(g_u.States == 2 && g_u.Last == (AC_SS_DSR | AC_SS_DCD | AC_SS_BREAK |
                                         AC_SS_FRAMING | AC_SS_PARITY | AC_SS_OVERRUN));
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    FakeLeCancelWork();
    Settle();
    n = FakeSr.Count;
    CHECK(FakeSrIs(n - 1, 0x41, 0x00, 0, 0, 0));
    Pass(UC_POLL_MS * 3);
    CHECK(FakeSr.Count == n);
    End();

    /* The PL2303 H: both pipes reset at each open. */
    Begin(); FakeSrPl2303(0x0110, 0x0300, 2);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    CHECK(FakeLe.PipeResets == 2 && Queued(0x83) == 8);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();

    /* The CH340: a BREAK left on when the queue is full, the cleanup's break
       off refused, is released by the reserved close (BREAK register bit 0
       set, the transmitter on), and the next open finds the line idle. */
    Begin(); FakeSrCh34x(0x30);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    CHECK(FakeSr.ChBreak == 0xFF && FakeSr.ChLcr == 0xC3);
    CHECK(Op(&g_u, UCOP_BREAK, 0xFFFF) == 0);
    Settle();
    CHECK(FakeSr.ChBreak == 0xFE && FakeSr.ChLcr == 0x83);
    for (n = 0; Op(&g_u, UCOP_CONTROL, 1) == 0 && n < 100; n++)
        ;
    CHECK(n == UC_OPS - UC_OPS_RESERVED);
    CHECK(Op(&g_u, UCOP_BREAK, 0) == RDCUSR_E_FULL);         /* as the NT cleanup asks it */
    CHECK(FakeSr.ChBreak == 0xFE);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    FakeLeCancelWork();
    Settle();
    n = FakeSr.Count;
    CHECK(FakeSr.ChBreak == 0xFF && FakeSr.ChLcr == 0xC3);
    CHECK(FakeSrIs(n - 3, 0x40, 0xA4, 0xFFFF, 0, 0) && FakeSrIs(n - 2, 0xC0, 0x95, 0x1805, 0, 2) &&
          FakeSrIs(n - 1, 0x40, 0x9A, 0x1805, 0xC3FF, 0));
    CHECK(Open(&g_u, 0) == 0);
    Settle();
    CHECK(FakeSr.ChBreak == 0xFF && FakeSr.ChLcr == 0xC3);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();

    /* A restricted CH340 sets 110 baud with no prescaler factor. */
    Begin(); FakeSrCh34x(0x31);
    FakeSr.ChNoBreak = TRUE;
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    n = FakeSr.Count;
    CHECK(Set(&g_u, 110, AC_fBinary, ALL) == 0);
    Settle();
    CHECK(FakeSr.Count > n && FakeSrIs(n, 0x40, 0x9A, 0x1312, 0x9580, 0));
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();

    /* A CH340 whose version read stalls three times is not started: the
       attach fails after three tries, nothing else sent. Two stalls and an
       answer: started. */
    Begin(); FakeSrCh34x(0x30);
    FakeSr.ChVersionFails = 3;
    CHECK(Attach() != RDCUCL_OK && FakeSr.Count == 3 && FakeSrIs(2, 0xC0, 0x5F, 0, 0, 2));
    End();
    Begin(); FakeSrCh34x(0x30);
    FakeSr.ChVersionFails = 2;
    CHECK(Attach() == RDCUCL_OK && FakeSr.Count > 3 && FakeSrIs(3, 0xC0, 0x95, 0x0005, 0, 2));
    CHECK(Open(&g_u, 0) == 0 && Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();

    /* Only a STALL of the BREAK probe marks a restricted part. A probe that
       times out three times fails the attach, nothing more sent; one that
       times out or comes back short, then answers, leaves BREAK offered. */
    Begin(); FakeSrCh34x(0x30);
    FakeSr.ChProbeTimeouts = 3;
    CHECK(Attach() != RDCUCL_OK && FakeSr.Count == 4 && FakeSrIs(3, 0xC0, 0x95, 0x0005, 0, 2));
    End();
    for (n = 0; n < 2; n++) {
        Begin(); FakeSrCh34x(0x31);
        if (n == 0)
            FakeSr.ChProbeTimeouts = 1;
        else
            FakeSr.ChProbeShort = 2;
        CHECK(Attach() == RDCUCL_OK && FakeSrIs(n + 2, 0xC0, 0x95, 0x0005, 0, 2) &&
              FakeSrIs(n + 3, 0x40, 0xA1, 0, 0, 0));
        CHECK(Open(&g_u, 0) == 0);
        Settle();
        m = FakeSr.Count;
        CHECK(Op(&g_u, UCOP_BREAK, 0xFFFF) == 0);
        Settle();
        CHECK(FakeSr.Count == m + 2 && FakeSr.ChBreak == 0xFE);
        CHECK(Set(&g_u, 110, AC_fBinary, ALL) == 0);
        Settle();
        CHECK(FakeSrIs(m + 2, 0x40, 0x9A, 0x1312, 0x2B84, 0));
        CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
        End();
    }

    /* A divisor write that fails is sent again. One that fails three times
       ends the line coding before the line control write, which would
       succeed; at the attach it leaves the part not set up. */
    Begin(); FakeSrCh34x(0x31);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    m = FakeSr.Count;
    FakeSr.ChDivisorFails = 3;
    CHECK(Set(&g_u, 110, AC_fBinary, ALL) == 0);
    Settle();
    CHECK(FakeSr.Count >= m + 3 && FakeSrIs(m, 0x40, 0x9A, 0x1312, 0x2B84, 0) &&
          FakeSrIs(m + 1, 0x40, 0x9A, 0x1312, 0x2B84, 0) && FakeSrIs(m + 2, 0x40, 0x9A, 0x1312, 0x2B84, 0));
    for (k = m + 3; k < FakeSr.Count; k++)
        CHECK(!FakeSrIs(k, 0x40, 0x9A, 0x2518, 0xC3, 0));
    m = FakeSr.Count;
    FakeSr.ChDivisorFails = 1;
    CHECK(Set(&g_u, 300, AC_fBinary, ALL) == 0);
    Settle();
    CHECK(FakeSr.Count >= m + 3 && FakeSrIs(m, 0x40, 0x9A, 0x1312, FakeSr.Log[m % FSR_LOG].Setup[4] |
          ((ULONG)FakeSr.Log[m % FSR_LOG].Setup[5] << 8), 0) &&
          memcmp(FakeSr.Log[m % FSR_LOG].Setup, FakeSr.Log[(m + 1) % FSR_LOG].Setup, 8) == 0 &&
          FakeSrIs(m + 2, 0x40, 0x9A, 0x2518, 0xC3, 0));
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();
    Begin(); FakeSrCh34x(0x31);
    FakeSr.ChDivisorFails = 3;
    CHECK(Attach() != RDCUCL_OK && FakeSr.Count == 6 && FakeSrIs(5, 0x40, 0x9A, 0x1312, 0xB282, 0));
    End();

    /* Lines held steady, no status packet: each open reads them (register
       0706h), CTS off and DSR and DCD on, and tells the upper side. */
    Begin(); FakeSrCh34x(0x30);
    FakeSr.ChStatus = 0xF5;
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    CHECK(g_u.States == 1 && g_u.Last == (AC_SS_NOCTS | AC_SS_DSR | AC_SS_DCD));
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    FakeLeCancelWork();
    Settle();
    CHECK(Open(&g_u, 0) == 0);
    Settle();
    CHECK(g_u.States == 1 && g_u.Last == (AC_SS_NOCTS | AC_SS_DSR | AC_SS_DCD));
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();
}

/* ---- sleep and reset ------------------------------------------------------------------- */

static void Suspend(void)
{
    ClFhEnter(&g_h, CLFH_ENT_SUSPEND);
    CHECK(RdcuSrClass.Suspend(g_i) == RDCUCL_SUSPEND_QUIET);
    ClFhLeave(&g_h, CLFH_ENT_SUSPEND);
}

/* Each hint in turn: the serial core resumes the same way whatever it is
   told (record 0033, question 649). */
static ULONG g_hint;

static void Resume(void)
{
    ClFhEnter(&g_h, CLFH_ENT_RESUME);
    CHECK(RdcuSrClass.Resume(g_i, g_hint) == RDCUCL_OK);
    ClFhLeave(&g_h, CLFH_ENT_RESUME);
    g_hint = (g_hint + 1) % 3;
}

static void RsBegin(PVOID c) { (void)c; ClFhEnter(&g_h, CLFH_ENT_RESET_BEGIN); RdcuSrClass.ResetBegin(g_i); ClFhLeave(&g_h, CLFH_ENT_RESET_BEGIN); }
static RDCUCL_STATUS RsRestore(PVOID c)
{
    RDCUCL_STATUS st;
    (void)c;
    ClFhEnter(&g_h, CLFH_ENT_RESET_RESTORE);
    st = RdcuSrClass.ResetRestore(g_i);
    ClFhLeave(&g_h, CLFH_ENT_RESET_RESTORE);
    return st;
}
static void RsEnd(PVOID c, RDCUCL_STATUS r) { (void)c; ClFhEnter(&g_h, CLFH_ENT_RESET_END); RdcuSrClass.ResetEnd(g_i, r); ClFhLeave(&g_h, CLFH_ENT_RESET_END); }

static RDCUCL_STATUS DevReset(void)
{
    RDCUCL_STATUS st;
    FakeLe.ResetBegin = RsBegin; FakeLe.ResetRestore = RsRestore; FakeLe.ResetEnd = RsEnd;
    ClFhEnter(&g_h, CLFH_ENT_WORK);
    CHECK(ClFhDevResetBegin(&g_h));
    st = RdcuClDevReset(FakeLeDev(), RDCUCL_RESET_PORT);
    ClFhDevResetEnd(&g_h);
    ClFhLeave(&g_h, CLFH_ENT_WORK);
    return st;
}

/* A submit prepared on another processor before a suspend or a reset begins,
   not yet returned: the suspend's or the reset's entry waits for it, before
   the pipes are cancelled. The stall stands for that processor's submit
   returning. */
static int   g_going_stalls;
static ULONG g_going_queued;
static ULONG g_going_phase;

static void GoingReturns(void)
{
    if (g_going_stalls++ == 0) {
        g_going_queued = Queued(0x81);
        g_going_phase = FakeLe.ResetPhase;
        g_u.Port->Goings--;
    }
}

static void PipeResetUnlocked(void)
{
    ClFhAfterUnlock = 0;
    /* ResetBegin must wait before it can let the lower edge close the pipes. */
    CHECK(g_u.Port->Goings != 0);
}

static void PeerResetBegins(void)
{
    PipeResetUnlocked();
    FakeLe.ResetPhase = FAKE_RESET_BEGIN;
    /* The peer has suspended the port and is waiting for the pin. */
    UcPortSuspend(g_u.Port);
}

static void ReopenDuringPipeReset(void)
{
    PipeResetUnlocked();
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    /* Settle the close while the old reset result is still pending. */
    FakeLeCancelWork();
    UcPortWork(g_u.Port);
    CHECK(Open(&g_u, 0) == 0);
}

static void TestPipeResetGeneration(void)
{
    ULONG nb;

    Begin(); FakeSrCdc(1, 0, 16);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    CHECK(FakeLeComplete(FakeSrPipe(0x83), RDCUCL_E_STALL, 0));
    ClFhEnter(&g_h, CLFH_ENT_WORK);
    ClFhAfterUnlock = ReopenDuringPipeReset;
    CHECK(RdcuSrClass.Work(g_i, &nb) == RDCUCL_WORK_IDLE);
    ClFhLeave(&g_h, CLFH_ENT_WORK);
    Settle();
    CHECK(FakeLe.PipeResets == 1 && g_u.Port->NotifyResets == 0 && Queued(0x83) == 1);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();
}

static void TestPipeResetPin(void)
{
    static const UCHAR endpoints[] = { 0x81, 0x02, 0x83 };
    ULONG k, nb;

    for (k = 0; k < sizeof(endpoints); k++) {
        Begin(); FakeSrCdc(1, 0, 16);
        CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
        Settle();
        if (endpoints[k] == 0x02)
            Send(&g_u, "out", 3);
        CHECK(FakeLeComplete(FakeSrPipe(endpoints[k]), RDCUCL_E_STALL, 0));
        ClFhEnter(&g_h, CLFH_ENT_WORK);
        ClFhAfterUnlock = PipeResetUnlocked;
        CHECK(RdcuSrClass.Work(g_i, &nb) == RDCUCL_WORK_IDLE);
        ClFhLeave(&g_h, CLFH_ENT_WORK);
        CHECK(ClFhAfterUnlock == 0 && g_u.Port->Goings == 0 && FakeLe.PipeResets == 1);
        CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
        End();
    }

    Begin(); FakeSrCdc(1, 0, 16);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    CHECK(FakeLeComplete(FakeSrPipe(0x83), RDCUCL_E_STALL, 0));
    ClFhEnter(&g_h, CLFH_ENT_WORK);
    ClFhAfterUnlock = PeerResetBegins;
    CHECK(RdcuSrClass.Work(g_i, &nb) == RDCUCL_WORK_IDLE);
    ClFhLeave(&g_h, CLFH_ENT_WORK);
    CHECK(g_u.Port->Goings == 0 && g_u.Port->NotifyResets == 0 && FakeLe.PipeResets == 0);
    FakeLe.ResetPhase = FAKE_RESET_NONE;
    CHECK(DevReset() == RDCUCL_OK);
    Settle();
    CHECK(Queued(0x83) == 1 && FakeLeComplete(FakeSrPipe(0x83), RDCUCL_E_STALL, 0));
    Settle();
    CHECK(g_u.Port->NotifyResets == 1 && FakeLe.PipeResets == 1 && Queued(0x83) == 1);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();
}

static void TestSleep(void)
{
    ULONG n;
    UCIF_OP raw;

    Begin(); FakeSrCdc(1, 0, 16);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    memset(&raw, 0, sizeof(raw));
    raw.Op = UCOP_LINE_CODING;
    AcEncodeLineCoding(300, 0, 0, 9, raw.Data);
    WORKCTX();
    CHECK(RdcuSrControl(g_u.Port, &raw) == AC_IE_BYTESIZE);
    AcEncodeLineCoding(300, 2, 1, 7, raw.Data);
    CHECK(RdcuSrControl(g_u.Port, &raw) == 0);
    BACK();
    CHECK(g_u.Port->Dcb.BaudRate == 300 && g_u.Port->Dcb.ByteSize == 7 &&
          g_u.Port->Dcb.Parity == 1 && g_u.Port->Dcb.StopBits == 2);
    AcEncodeLineCoding(0xFF10, 0, 0, 8, raw.Data);
    WORKCTX();
    CHECK(RdcuSrControl(g_u.Port, &raw) == 0);
    BACK();
    Settle();
    {
        AC_DCB d;
        memset(&d, 0, sizeof(d));
        d.ByteSize = 7;
        n = FakeSr.Count;
        WORKCTX();
        CHECK(RdcuSrSetState(g_u.Port, &d, AC_mByteSize) == 0);
        BACK();
        Settle();
        CHECK(FakeSrIs(n, 0x21, 0x20, 0, 0, 7) &&
              FakeSr.Log[n % FSR_LOG].Data[0] == 0x10 &&
              FakeSr.Log[n % FSR_LOG].Data[1] == 0xFF &&
              FakeSr.Log[n % FSR_LOG].Data[6] == 7);
    }
    CHECK(Op(&g_u, UCOP_BREAK, 40) == 0);
    Settle();
    n = FakeSr.Count;
    Suspend();
    Resume();
    Settle();
    CHECK(FakeSr.Count == n + 1 && FakeSrIs(n, 0x21, 0x20, 0, 0, 7));
    CHECK(Op(&g_u, UCOP_BREAK, 0xFFFF) == 0);
    Settle();
    n = FakeSr.Count;
    Suspend();
    Resume();
    Settle();
    CHECK(FakeSr.Count == n + 2 && FakeSrIs(n, 0x21, 0x20, 0, 0, 7) &&
          FakeSrIs(n + 1, 0x21, 0x23, 0xFFFF, 0, 0));
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();

    Begin(); FakeSrFtdi(0x0600);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    CHECK(Set(&g_u, 9600, AC_fBinary, ALL) == 0);
    Settle();
    n = FakeSr.Count;
    Suspend();
    CHECK(Queued(0x81) == 0);
    CHECK(Op(&g_u, UCOP_CONTROL, 1) == 0);                  /* queued while asleep: newer, after the restore */
    Settle();
    CHECK(FakeSr.Count == n && Queued(0x81) == 0);
    Resume();
    Resume();                                               /* coalesced */
    CHECK(Queued(0x81) == 0);
    Settle();
    CHECK(FakeSr.Count == n + 6 && FakeSrIs(n, 0x40, 0, 0, 0, 0) && FakeSrIs(n + 1, 0x40, 9, 4, 0, 0) &&
          FakeSrIs(n + 2, 0x40, 4, 8, 0, 0) && FakeSrIs(n + 4, 0x40, 1, 0x0303, 0, 0) &&
          FakeSrIs(n + 5, 0x40, 1, 0x0301, 0, 0));
    CHECK(Queued(0x81) == 8);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();

    Begin(); FakeSrCdc(1, 1, 16);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    CHECK(Set(&g_u, 9600, AC_fBinary, ALL) == 0);
    Settle();
    n = FakeSr.Count;
    CHECK(DevReset() == RDCUCL_OK);
    Settle();
    CHECK(FakeLe.Dev.Alt[1] == 1 && Queued(0x81) == 8 && Queued(0x83) == 1);
    CHECK(FakeSr.Count == n + 2 && FakeSrIs(n, 0x21, 0x20, 0, 0, 7) && FakeSrIs(n + 1, 0x21, 0x22, 3, 0, 0));
    /* A reset whose restore fails: the device is leaving. */
    FakeLe.NoBwInterface = 1; FakeLe.NoBwAlt = 1;
    CHECK(DevReset() != RDCUCL_OK);
    Settle();
    CHECK(Kick(&g_u, UCK_TX) == RDCUCL_E_GONE);
    Detach();
    CHECK(g_u.Gone == 1 && Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();

    /* A submit on its way across a suspend: waited for before the cancels. */
    Begin(); FakeSrCdc(1, 1, 16);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    CHECK(Queued(0x81) == 8);
    g_going_stalls = 0;
    g_u.Port->Goings++;
    ClFhStallHook = GoingReturns;
    Suspend();
    ClFhStallHook = 0;
    CHECK(g_going_stalls == 1 && g_going_queued == 8 && g_u.Port->Goings == 0);
    g_u.Port->Goings = 0;                                   /* not waited for: no wait without end below */
    CHECK(Queued(0x81) == 0);
    Resume();
    Settle();
    CHECK(Queued(0x81) == 8);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();

    /* And across a device reset: waited for inside the reset's first step. */
    Begin(); FakeSrCdc(1, 1, 16);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    g_going_stalls = 0;
    g_going_phase = 0;
    g_u.Port->Goings++;
    ClFhStallHook = GoingReturns;
    CHECK(DevReset() == RDCUCL_OK);
    ClFhStallHook = 0;
    CHECK(g_going_stalls == 1 && g_going_phase == FAKE_RESET_BEGIN && g_u.Port->Goings == 0);
    g_u.Port->Goings = 0;                                   /* not waited for: no wait without end below */
    Settle();
    CHECK(Queued(0x81) == 8);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();
}

/* ---- sessions (section 5.1) -------------------------------------------------------------- */

static void CloseHere(UP *u, unsigned long run)
{
    u->CloseRc = RdcuSrClose(u->Port, run);
    if (u->CloseRc == 0)
        u->Closed = TRUE;
    u->OnRx = NULL; u->OnDone = NULL; u->OnState = NULL;
}

static void Reopen(UP *u, unsigned long run)
{
    UCIF_CALLBACKS cb;
    (void)run;
    memset(&cb, 0, sizeof(cb));
    cb.Size = sizeof(cb); cb.RxData = UpRx; cb.TxPull = UpPull; cb.TxDone = UpDone;
    cb.SerialState = UpState; cb.Gone = UpGone;
    u->CloseRc = RdcuSrOpen(u->Port, &cb);
}

static void Busywork(UP *u, unsigned long run)
{
    UCIF_OP o;
    AC_DCB d;
    (void)run;
    memset(&o, 0, sizeof(o));
    o.Op = UCOP_CONTROL; o.Value = 1;
    AcDefaultDcb(&d, 0);
    u->OnRx = NULL;
    u->CloseRc = RdcuSrKick(u->Port, UCK_TX | UCK_RX) | RdcuSrControl(u->Port, &o) |
                 RdcuSrSetState(u->Port, &d, ALL);
}

/* Bytes that arrive while a delivery is being made. */
static void MoreArrives(UP *u, unsigned long run)
{
    (void)run;
    u->OnRx = NULL;
    u->CloseRc = FakeSrIn(0x81, "2", 1);
}

static void PurgeHere(UP *u, unsigned long run)
{
    (void)run;
    u->OnRx = NULL;
    u->CloseRc = RdcuSrKick(u->Port, UCK_PURGE_RX);
}

/* Detach on another processor, up to what it marks under the lock. */
static void DetachMarks(UP *u, unsigned long run)
{
    u->Port->Gone = TRUE;
    u->Port->GoneOwed = TRUE;
    CloseHere(u, run);
}

static void DetachMarksOnly(UP *u, unsigned long run)
{
    (void)run;
    u->OnRx = NULL;
    u->Port->Gone = TRUE;
    u->Port->GoneOwed = TRUE;
}

/* A run on another processor, in its callback: ends after three milliseconds. */
static ULONG g_slept;
static void RunEnds(RDCUCL_HOST *h, PVOID c)
{
    (void)h;
    if (++g_slept == 3)
        ((RDCUSR_PORT *)c)->RunActive = FALSE;
}

static void TestSessions(void)
{
    static const UCHAR st[10] = { 0xA1, 0x20, 0, 0, 0, 0, 2, 0, 3, 0 };
    UP old;
    UCHAR two[20];
    int k;

    /* A close from inside each callback, with its token: no callback after. */
    for (k = 0; k < 4; k++) {
        Begin(); FakeSrCdc(1, 0, 64);
        CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
        Settle();
        g_u.CloseRc = -1;
        memcpy(two, st, 10);
        memcpy(two + 10, st, 10);
        if (k == 0) { g_u.OnRx = CloseHere; FakeSrIn(0x81, "abc", 3); }
        if (k == 1) { g_u.OnDone = CloseHere; Send(&g_u, "x", 1); FakeLeComplete(FakeSrPipe(0x02), RDCUCL_OK, 1); }
        if (k == 2) { g_u.OnState = CloseHere; FakeSrIn(0x83, two, 20); }
        if (k == 3) { g_u.OnGone = CloseHere; Detach(); }
        CHECK(g_u.CloseRc == 0);
        if (k < 3) {
            CHECK(Close(&g_u, RDCUSR_RUN_NONE) == RDCUCL_E_PARAM);
            FakeLeCancelWork();
            Settle();
            CHECK(Open(&g_v, 0) == 0);
            CHECK(Close(&g_v, RDCUSR_RUN_NONE) == 0);
        }
        End();
    }

    /* A close from work while a run is in a callback elsewhere waits for it. */
    Begin(); FakeSrCdc(1, 0, 16);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    g_slept = 0;
    g_u.Port->RunActive = TRUE;
    g_h.WaitHook = RunEnds; g_h.WaitHookContext = g_u.Port;
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0 && g_slept == 3);
    g_h.WaitHook = NULL;
    g_u.Port->RunActive = FALSE; g_u.Port->Open = FALSE; g_u.Port->Closing = FALSE; g_u.Port->Refs--;   /* what that run's end does */
    End();

    /* A stale token is read as none. */
    Begin(); FakeSrCdc(1, 0, 16);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    FakeSrIn(0x81, "a", 1);
    g_slept = 0;
    g_u.Port->RunActive = TRUE;
    g_u.Port->Run++;
    g_h.WaitHook = RunEnds; g_h.WaitHookContext = g_u.Port;
    CHECK(Close(&g_u, g_u.Run) == 0 && g_slept == 3);
    g_h.WaitHook = NULL;
    g_u.Port->RunActive = FALSE; g_u.Port->Open = FALSE; g_u.Port->Closing = FALSE; g_u.Port->Refs--;
    End();

    /* From deferred outside a callback: refused, the session as it was. */
    Begin(); FakeSrCdc(1, 0, 16);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    ClFhSetContext(CLFH_CTX_DEFERRED);
    CHECK(RdcuSrClose(g_u.Port, RDCUSR_RUN_DEFERRED) == RDCUCL_E_PARAM);
    ClFhSetContext(CLFH_CTX_NONE);
    FakeSrIn(0x81, "abc", 3);
    CHECK(g_u.RxLen == 3);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();

    /* A delivery owed when the session closes is dropped. */
    Begin(); FakeSrCdc(1, 0, 16);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    g_u.RxRoom = 0;
    FakeSrIn(0x81, "abc", 3);
    CHECK(g_u.RxCalls == 1);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    Settle();
    CHECK(g_u.RxCalls == 1);
    /* Busy while the last session's transfers end, then its late completions
       never reach the next. */
    CHECK(Open(&g_v, 0) == RDCUSR_E_BUSY);
    FakeLeCancelWork();
    Settle();
    memcpy(&old, &g_u, sizeof(old));
    CHECK(Open(&g_v, 0) == 0);
    CHECK(Open(&g_u, 0) == RDCUSR_E_BUSY);
    Settle();
    FakeSrIn(0x81, "new", 3);
    CHECK(g_v.RxLen == 3 && old.RxLen == g_u.RxLen);
    CHECK(Close(&g_v, RDCUSR_RUN_NONE) == 0);
    End();

    /* From a callback: the entries accepted, an open of its own port refused. */
    Begin(); FakeSrCdc(1, 0, 16);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    g_u.CloseRc = -1;
    g_u.OnRx = Busywork;
    FakeSrIn(0x81, "a", 1);
    CHECK(g_u.CloseRc == 0);
    Settle();
    CHECK(FakeSr.Count == 3);       /* its line, its lines, and the control before them */
    g_u.OnRx = MoreArrives;
    FakeSrIn(0x81, "1", 1);
    CHECK(g_u.CloseRc == TRUE && g_u.RxLen == 3 && memcmp(g_u.Rx, "a12", 3) == 0 && g_u.MaxCall == 1);
    g_u.OnRx = Reopen;
    FakeSrIn(0x81, "b", 1);
    CHECK(g_u.CloseRc == RDCUSR_E_BUSY);
    g_u.OnRx = PurgeHere;
    g_u.RxRoom = 1;
    FakeSrIn(0x81, "cd", 2);        /* purged while being delivered: the rest is gone */
    Settle();
    g_u.RxRoom = 10;
    CHECK(Queued(0x81) == 8);
    FakeSrIn(0x81, "e", 1);
    CHECK(g_u.RxLen == 6 && g_u.Rx[5] == 'e' && g_u.MaxCall == 1);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();
}

static void TestDetach(void)
{
    /* With a port open: Gone once, nothing after; the block lives until the close. */
    Begin(); FakeSrCdc(1, 0, 16);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    Send(&g_u, "x", 1);
    Detach();
    CHECK(g_u.Gone == 1 && ClFhMemLive == 1);
    CHECK(g_u.Port->Dead && g_u.Port->Inst == NULL && g_u.Port->Refs == 1);  /* let go whole, under the lock */
    CHECK(Kick(&g_u, UCK_TX) == RDCUCL_E_GONE && Op(&g_u, UCOP_CONTROL, 1) == RDCUCL_E_GONE);
    CHECK(Set(&g_u, 9600, AC_fBinary, ALL) == RDCUCL_E_GONE);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0 && ClFhMemLive == 0);
    End();

    /* A Detach landing in an Rx that then closes: no Gone, one end. */
    Begin(); FakeSrCdc(1, 0, 16);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    g_u.OnRx = DetachMarks;
    FakeSrIn(0x81, "a", 1);
    CHECK(g_u.CloseRc == 0);
    Detach();
    CHECK(g_u.Gone == 0);
    End();

    /* And in one that does not: Gone made by that run, once. */
    Begin(); FakeSrCdc(1, 0, 16);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    g_u.OnRx = DetachMarksOnly;
    FakeSrIn(0x81, "a", 1);
    CHECK(g_u.Gone == 1);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    Detach();
    CHECK(g_u.Gone == 1);
    End();

    /* Draft 0.3: what a kick asked of Deferred, and an armed poll, are let go
       when the detach begins; Gone is still made, by Detach. */
    Begin(); FakeSrCp210x(AC_CP_2104, 1);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    CHECK(g_u.Port->PollArmed);
    g_u.RxRoom = 1;
    FakeSrIn(0x81, "ab", 2);
    g_u.RxRoom = 100;
    CHECK(Kick(&g_u, UCK_RX) == 0 && g_h.TimerPending);
    ClFhDetachBegin(&g_h);
    CHECK(Kick(&g_u, UCK_RX) == 0);
    Detach();
    CHECK(g_u.RxLen == 1 && g_u.Gone == 1 && !g_h.TimerPending);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();

    /* A session closing before Detach is owed none, its close's work dropped. */
    Begin(); FakeSrCdc(1, 0, 16);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    Detach();
    CHECK(g_u.Gone == 0);
    End();

    /* A kept transfer: its block is never given back. */
    Begin(); FakeSrCdc(1, 0, 16);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    CHECK(FakeLeKeep(FakeSrPipe(0x81)));
    Detach();
    CHECK(g_u.Gone == 1 && Close(&g_u, RDCUSR_RUN_NONE) == 0);
    CHECK(ClFhMemLive == 1);
    ClFhMemLive = 0;
    End();

    /* A transfer kept by the suspend's cancel: not QUIET, and not at a
       later suspend either (record 0033, section 2.3). */
    Begin(); FakeSrCdc(1, 0, 16);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    CHECK(FakeLeKeep(FakeSrPipe(0x81)));
    ClFhEnter(&g_h, CLFH_ENT_SUSPEND);
    CHECK(RdcuSrClass.Suspend(g_i) == 0);
    ClFhLeave(&g_h, CLFH_ENT_SUSPEND);
    ClFhEnter(&g_h, CLFH_ENT_SUSPEND);
    CHECK(RdcuSrClass.Suspend(g_i) == 0);
    ClFhLeave(&g_h, CLFH_ENT_SUSPEND);
    Detach();
    CHECK(g_u.Gone == 1 && Close(&g_u, RDCUSR_RUN_NONE) == 0);
    CHECK(ClFhMemLive == 1);
    ClFhMemLive = 0;
    End();
}

/* ---- a host with no thread --------------------------------------------------- */

/* Work entries of the fake host's executor (rdcuclfh.h, "A host with no
   thread"), entered and resumed from outside every entry: the close of a
   port whose run is in progress elsewhere, and Detach. Every wait of such an
   entry parks once the call's budget is spent, and what another processor
   does between two calls is written by the test, one thread (record 0013,
   section 11; record 0002, section 12). */
static CLFH_EXEC g_x;
static long g_rc;
static int g_done;

static ULONG BodyClose(PVOID context, ULONG *not_before)
{
    (void)context;
    (void)not_before;
    g_rc = RdcuSrClose(g_u.Port, RDCUSR_RUN_NONE);
    if (g_rc == 0)
        g_u.Closed = TRUE;
    g_done = 1;
    return RDCUCL_WORK_IDLE;
}

static ULONG BodyDetach(PVOID context, ULONG *not_before)
{
    (void)context;
    (void)not_before;
    RdcuSrClass.Detach(g_i);
    g_i = NULL;
    g_done = 1;
    return RDCUCL_WORK_IDLE;
}

static void TestNoThread(void)
{
    ULONG nb;

    /* A mistake in what this test writes between two calls would leave a
       wait without end. The suite's unaltered run has no outer bound, so the
       fake host ends the program after this many services instead
       (rdcuclfh.h). */
    ClFhCallLimit = ClFhCallCount + 200000UL;

    /* A close from work with a run in progress elsewhere: its wait parks, and
       it waits again while the run goes on; the run's end between two calls
       lets it go on. */
    Begin(); FakeSrCdc(1, 0, 16);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    CHECK(Queued(0x81) == 8);
    CHECK(ClFhExecInit(&g_x, 0) == 1);
    g_u.Port->RunActive = TRUE;             /* a run in progress elsewhere, marked */
    g_u.Port->Run++;
    g_done = 0;
    g_rc = -1;
    CHECK(ClFhExecCall(&g_x, &g_h, CLFH_ENT_WORK, BodyClose, NULL, &nb) == RDCUCL_WORK_PARKED);
    CHECK(!g_done && g_x.State == CLFH_EXEC_PARKED && g_x.Parks == 1);
    CHECK(ClFhContext() == CLFH_CTX_NONE && ClFhLocksHeld() == 0 && g_h.WorkDepth == 1);
    CHECK(g_u.Port->Closing && g_u.Port->Calls == 1);
    ClFhAdvance(1);
    CHECK(ClFhExecResume(&g_x, &nb) == RDCUCL_WORK_PARKED && !g_done && g_x.Parks == 2);
    g_u.Port->RunActive = FALSE;            /* the run ends elsewhere */
    ClFhAdvance(1);
    CHECK(ClFhExecResume(&g_x, &nb) == RDCUCL_WORK_IDLE && g_done && g_rc == 0);
    CHECK(g_x.State == CLFH_EXEC_IDLE && g_u.Port->Calls == 0);
    g_u.Port->Open = FALSE; g_u.Port->Closing = FALSE; g_u.Port->Refs--;   /* what that run's end does */
    End();

    /* The instance's detach begun while the close is parked: its wait ends
       cancelled and is not parked again, and the close still ends. */
    Begin(); FakeSrCdc(1, 0, 16);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    CHECK(ClFhExecInit(&g_x, 0) == 1);
    g_u.Port->RunActive = TRUE;
    g_u.Port->Run++;
    g_done = 0;
    g_rc = -1;
    CHECK(ClFhExecCall(&g_x, &g_h, CLFH_ENT_WORK, BodyClose, NULL, &nb) == RDCUCL_WORK_PARKED);
    CHECK(g_x.Parks == 1 && !g_done);
    ClFhDetachBegin(&g_h);                  /* the host begins the detach between two calls */
    CHECK(ClFhExecReady(&g_x) == 1);
    g_u.Port->RunActive = FALSE;            /* the detach ends the run elsewhere */
    CHECK(ClFhExecResume(&g_x, &nb) == RDCUCL_WORK_IDLE && g_done && g_rc == 0);
    CHECK(g_x.Parks == 1);                  /* cancelled, never parked again */
    CHECK(ClFhStalls == 1);                 /* and the cancelled wait is the stall taken for it */
    g_u.Port->Open = FALSE; g_u.Port->Closing = FALSE; g_u.Port->Refs--;
    End();

    /* Detach: the close of each of the three pipes parks until the time that
       operation takes has passed; the port's block lives until the session's
       close. */
    Begin(); FakeSrCdc(1, 0, 16);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    CHECK(ClFhExecInit(&g_x, 0) == 1);
    FakeLe.OpWait = 20;
    g_done = 0;
    CHECK(ClFhExecCall(&g_x, &g_h, CLFH_ENT_DETACH, BodyDetach, NULL, &nb) == RDCUCL_WORK_PARKED);
    CHECK(!g_done && g_x.State == CLFH_EXEC_PARKED && g_x.Parks == 1);
    CHECK(g_h.Cancelled && g_u.Gone == 1 && ClFhLocksHeld() == 0);
    CHECK(ClFhExecReady(&g_x) == 0);        /* a drain's wait is not cut short */
    ClFhAdvance(20);
    CHECK(ClFhExecReady(&g_x) == 1);
    while (ClFhExecResume(&g_x, &nb) == RDCUCL_WORK_PARKED)
        ClFhAdvance(20);
    CHECK(g_done && g_x.State == CLFH_EXEC_IDLE && g_x.Parks == 3);
    CHECK(ClFhMemLive == 1);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0 && ClFhMemLive == 0);
    End();

    /* Detach with a submit still on its way: its wait for that submit is a
       stall, and what another processor's submit does is the stub. */
    Begin(); FakeSrCdc(1, 0, 16);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    CHECK(ClFhExecInit(&g_x, 0) == 1);
    g_going_stalls = 0;
    g_going_queued = 0;
    g_u.Port->Goings++;
    ClFhStallHook = GoingReturns;
    g_done = 0;
    CHECK(ClFhExecCall(&g_x, &g_h, CLFH_ENT_DETACH, BodyDetach, NULL, &nb) == RDCUCL_WORK_IDLE);
    ClFhStallHook = 0;
    CHECK(g_done && g_going_stalls == 1 && g_going_queued == 8 && g_u.Port->Goings == 0);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();
    ClFhCallLimit = 0;
}

/* ---- the pure part's S2 and S4 -------------------------------------------------------------- */

static void TestPure(void)
{
    static UCHAR c[4096];
    AC_FUNC f[2];
    AC_IFACE ifs[80];
    AC_UPTR addr;
    AC_U32 size = 8, count = 0, get = 0, put = 0, act = 0, ev = 0;
    AC_QUEUE q;
    AC_DCB d;
    AC_FLOW fl;
    AC_U8 mem[8], out[8];
    ULONG n = 9, i;

    addr = (AC_UPTR)mem;
    q.Addr = &addr; q.Size = &size; q.Count = &count; q.Get = &get; q.Put = &put;
    AcDefaultDcb(&d, 8);
    d.BitMask |= AC_fInX; d.XonLim = 0; d.XoffLim = 4;
    memset(&fl, 0, sizeof(fl));
    CHECK(AcRxPut(&q, &d, &fl, (const AC_U8 *)"abcdef", 6, &ev, &act) == 6 && (fl.Status & AC_fXoffSent));
    act = 0;
    CHECK(AcRxGet(&q, &d, &fl, out, 5, &act) == 5 && (fl.Status & AC_fXoffSent) && act == 0);
    CHECK(AcRxGet(&q, &d, &fl, out, 5, &act) == 1 && !(fl.Status & AC_fXoffSent) && fl.FlowChar == 0x11 && act != 0);

    /* 60 alternates of a camera, each with six isochronous endpoints, then a port
       whose data interface hides its bulk pair behind them. */
    memset(c, 0, sizeof(c));
    c[0] = 9; c[1] = 2;
    for (i = 0; i < 62; i++) {
        ULONG k, eps = i < 60 ? 6 : (i == 60 ? 1 : 3);
        c[n] = 9; c[n + 1] = 4; c[n + 2] = (UCHAR)(i < 60 ? 0 : i - 59); c[n + 3] = (UCHAR)(i < 60 ? i : 0);
        c[n + 4] = (UCHAR)eps; c[n + 5] = (UCHAR)(i < 60 ? 0x0E : (i == 60 ? 2 : 0x0A)); c[n + 6] = 2;
        n += 9;
        if (i == 61) {
            for (k = 0; k < 5; k++) {
                c[n] = 7; c[n + 1] = 5; c[n + 2] = (UCHAR)(0x85 + k); c[n + 3] = 1; c[n + 4] = 64; n += 7;
            }
            c[n] = 7; c[n + 1] = 5; c[n + 2] = 0x82; c[n + 3] = 2; c[n + 4] = 64; n += 7;
            c[n] = 7; c[n + 1] = 5; c[n + 2] = 0x02; c[n + 3] = 2; c[n + 4] = 64; n += 7;
        } else {
            for (k = 0; k < eps; k++) {
                c[n] = 7; c[n + 1] = 5; c[n + 2] = (UCHAR)(0x81 + k); c[n + 3] = (UCHAR)(i == 60 ? 3 : 1); c[n + 4] = 8; n += 7;
            }
        }
    }
    c[2] = (UCHAR)n; c[3] = (UCHAR)(n >> 8);
    CHECK(AcFindFunctions(c, n, 0, f, 2) == 1 && f[0].CommIf == 1 && f[0].DataIf == 2 &&
          f[0].BulkIn == 0x82 && f[0].BulkOut == 0x02 && f[0].NotifyEp == 0x81);
    CHECK(AcListInterfaces(c, n, ifs, 80) == 62 && ifs[61].Number == 2 && AcListInterfaces(c, n, ifs, 61) == -1);
    c[n - 7] = 9;                                           /* the last descriptor too long */
    CHECK(AcFindFunctions(c, n, 0, f, 2) == -1);
    c[n - 7] = 7;
    /* More useful alternates than the table: the first are kept. */
    n = 9;
    for (i = 0; i < 40; i++) {
        c[n] = 9; c[n + 1] = 4; c[n + 2] = (UCHAR)i; c[n + 3] = 0; c[n + 4] = 2; c[n + 5] = 0xFF; n += 9;
        c[n] = 7; c[n + 1] = 5; c[n + 2] = 0x81; c[n + 3] = 2; c[n + 4] = 64; n += 7;
        c[n] = 7; c[n + 1] = 5; c[n + 2] = 0x01; c[n + 3] = 2; c[n + 4] = 64; n += 7;
    }
    c[2] = (UCHAR)n; c[3] = (UCHAR)(n >> 8);
    CHECK(AcFindVendorPorts(c, n, 0, f, 2) == 2 && f[1].CommIf == 1);
}

static void CheckUartStops(UP *u)
{
    UCIF_OP raw;
    memset(&raw, 0, sizeof(raw));
    raw.Op = UCOP_LINE_CODING;
    WORKCTX();
    AcEncodeLineCoding(9600, 2, 0, 5, raw.Data);
    CHECK(RdcuSrControl(u->Port, &raw) == AC_IE_DEFAULT);
    AcEncodeLineCoding(9600, 1, 0, 8, raw.Data);
    CHECK(RdcuSrControl(u->Port, &raw) == AC_IE_DEFAULT);
    AcEncodeLineCoding(9600, 1, 0, 5, raw.Data);
    CHECK(RdcuSrControl(u->Port, &raw) == 0);
    AcEncodeLineCoding(9600, 2, 0, 8, raw.Data);
    CHECK(RdcuSrControl(u->Port, &raw) == 0);
    BACK();
    Settle();
}

static void TestNewBridgeIo(void)
{
    static const UCHAR mctStatus[] = { 0x90, 0 };
    static const char payload[] = "0123456789abcdefg";
    ULONG n;

    Begin(); FakeSrMct();
    if (Attach() == RDCUCL_OK && Open(&g_u, 0) == 0) {
        Settle();
        CHECK(Queued(0x81) == 1 && Queued(0x83) == 1);
        CHECK(FakeSrIn(0x83, mctStatus, sizeof(mctStatus)));
        CHECK(g_u.RxLen == 0 && g_u.Last == AC_SS_DCD);
        CHECK(FakeSrIn(0x81, "ab", 2));
        CHECK(g_u.RxLen == 2 && memcmp(g_u.Rx, "ab", 2) == 0 && g_u.Last == AC_SS_DCD);
        CHECK(FakeSrIn(0x81, "cde", 3));
        CHECK(g_u.RxLen == 5 && memcmp(g_u.Rx, "abcde", 5) == 0);
        CHECK(Op(&g_u, UCOP_FLOW, UCIF_FLOW_CTS | UCIF_FLOW_RTS) == 0);
        Settle();
        g_u.RxRoom = 0;
        FakeSr.FailAt = 1;
        n = FakeSr.Count;
        CHECK(FakeSrIn(0x81, "b", 1));
        Settle();
        Pass(100);
        CHECK(FakeSr.Count == n + 2 && FakeSrIs(n + 1, 0x40, 10, 0, 0, 1) &&
              FakeSr.Log[(n + 1) % FSR_LOG].Data[0] == 9);
        n = FakeSr.Count;
        FakeSr.FailAt = 1;
        g_u.RxRoom = sizeof(g_u.Rx);
        CHECK(Kick(&g_u, UCK_RX) == 0);
        Settle();
        Pass(100);
        CHECK(g_u.RxLen == 6 && FakeSr.Count == n + 2 && FakeSrIs(n + 1, 0x40, 10, 0, 0, 1) &&
              FakeSr.Log[(n + 1) % FSR_LOG].Data[0] == 11);
        Send(&g_u, payload, sizeof(payload) - 1);
        CHECK(Queued(0x02) == 1);
        CHECK(FakeSrPipe(0x02)->Head->Length == 16 &&
              memcmp(FakeSrPipe(0x02)->Head->Buffer, payload, 16) == 0);
        CHECK(FakeLeComplete(FakeSrPipe(0x02), RDCUCL_OK, 16));
        CHECK(g_u.Sent == 16 && Queued(0x02) == 1);
        CHECK(FakeSrPipe(0x02)->Head->Length == 1 &&
              memcmp(FakeSrPipe(0x02)->Head->Buffer, payload + 16, 1) == 0);
        CHECK(FakeLeComplete(FakeSrPipe(0x02), RDCUCL_OK, 1));
        CHECK(g_u.Sent == sizeof(payload) - 1);
        CheckUartStops(&g_u);
        CHECK(Close(&g_u, 0) == 0);
        Settle();
    } else {
        CHECK(0);
    }
    End();

    Begin(); FakeSrOti();
    if (Attach() == RDCUCL_OK && OpenWithRx(&g_u, 0, UpRxFilter, 0) == 0) {
        Settle();
        CHECK(Queued(0x81) == 0 && Queued(0x83) == 1);
        CHECK(Op(&g_u, UCOP_FLOW, UCIF_FLOW_RTS) == RDCUCL_E_NOT_SUPPLIED);
        CHECK(Op(&g_u, UCOP_FLOW, UCIF_FLOW_CTS) == 0);
        Settle();
        Send(&g_u, payload, sizeof(payload) - 1);
        CHECK(Queued(0x02) == 0);
        n = FakeSr.Count;
        FakeSr.OtiStatus[6] &= (UCHAR)~0x10;
        CHECK(FakeSrIn(0x83, FakeSr.OtiStatus, 8));
        Settle();
        CHECK(FakeSr.Count == n && Queued(0x02) == 0);
        FakeSr.OtiStatus[6] |= 0x10;
        FakeSr.OtiStatus[7] = 2;
        CHECK(FakeSrIn(0x83, FakeSr.OtiStatus, 8));
        CHECK(Queued(0x81) == 1 && Queued(0x02) == 0 && Queued(0x83) == 0);
        CHECK(FakeSrIn(0x81, "ab", 2));
        CHECK(g_u.RxLen == 2 && Queued(0x81) == 0 && Queued(0x83) == 1);
        FakeSr.OtiStatus[7] = 0;
        n = FakeSr.Count;
        FakeSr.OtiDeny = 1;
        CHECK(FakeSrIn(0x83, FakeSr.OtiStatus, 8));
        Settle();
        CHECK(FakeSr.Count == n + 1 && FakeSrIs(n, 0xC1, 0, sizeof(payload) - 1, 0, 1));
        CHECK(Queued(0x02) == 0 && Queued(0x83) == 1 && g_u.Sent == 0);
        FakeSr.OtiDeny = 0;
        /* A delayed resume cannot release a later hold or its staged bytes. */
        WORKCTX();
        CHECK(RdcuSrKickOrdered(g_u.Port, UCK_TX_HOLD, 2) == 0);
        CHECK(RdcuSrKickOrdered(g_u.Port, UCK_TX_RESUME, 1) == 0);
        BACK();
        CHECK(FakeSrIn(0x83, FakeSr.OtiStatus, 8));
        Settle();
        CHECK(Queued(0x02) == 0 && g_u.Port->TxStaged == sizeof(payload) - 1);
        /* A delayed hold likewise cannot undo a newer release. */
        WORKCTX();
        CHECK(RdcuSrKickOrdered(g_u.Port, UCK_TX_RESUME, 4) == 0);
        CHECK(RdcuSrKickOrdered(g_u.Port, UCK_TX_HOLD, 3) == 0);
        BACK();
        CHECK(!g_u.Port->TxHeld);
        g_u.FlowDcb.BitMask = AC_fOutX;
        g_u.FlowDcb.XoffChar = 0x13;
        g_u.FlowDcb.XonChar = 0x11;
        FakeSr.OtiStatus[7] = 1;
        CHECK(FakeSrIn(0x83, FakeSr.OtiStatus, 8));
        CHECK(FakeSrIn(0x81, "\x13", 1));
        CHECK(g_u.Flow.Status & AC_fXoffHold);
        FakeSr.OtiStatus[7] = 0;
        CHECK(FakeSrIn(0x83, FakeSr.OtiStatus, 8));
        Settle();
        CHECK(Queued(0x02) == 0 && g_u.Port->TxStaged == sizeof(payload) - 1);
        if (Queued(0x02) == 0) {
            FakeSr.OtiStatus[7] = 1;
            CHECK(FakeSrIn(0x83, FakeSr.OtiStatus, 8));
            CHECK(FakeSrIn(0x81, "\x11", 1));
            CHECK(!(g_u.Flow.Status & AC_fXoffHold));
            FakeSr.OtiStatus[7] = 0;
            CHECK(FakeSrIn(0x83, FakeSr.OtiStatus, 8));
            Settle();
        }
        CHECK(Queued(0x02) == 1 && Queued(0x83) == 0);
        CHECK(FakeLeComplete(FakeSrPipe(0x02), RDCUCL_OK, sizeof(payload) - 1));
        CHECK(g_u.Sent == sizeof(payload) - 1 && Queued(0x83) == 1);
        Send(&g_u, "z", 1);
        CHECK(Kick(&g_u, UCK_PURGE_TX) == 0);
        CHECK(FakeSrIn(0x83, FakeSr.OtiStatus, 8));
        Settle();
        CHECK(Queued(0x02) == 0);
        CheckUartStops(&g_u);
        CHECK(Close(&g_u, 0) == 0);
        Settle();
    } else {
        CHECK(0);
    }
    End();
}

static void TestBridgeLimits(void)
{
    unsigned i;
    static const UCHAR ids[][4] = {
        { 0x47, 0x65, 0x32, 0x02 }, { 0x34, 0x19, 0x06, 0x07 },
        { 0x10, 0x97, 0x20, 0x78 }
    };

    for (i = 0; i < sizeof(ids) / sizeof(*ids); i++) {
        Begin();
        if (ids[i][0] == 0x10) FakeSrMos(0x7820); else FakeSrOti();
        memcpy(FakeSrDevice + 8, ids[i], sizeof(ids[i]));
        CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
        Settle();
        CheckUartStops(&g_u);
        CHECK(Op(&g_u, UCOP_FLOW, UCIF_FLOW_RTS) == RDCUCL_E_NOT_SUPPLIED);
        if (i != 1)
            CHECK(Op(&g_u, UCOP_FLOW, UCIF_FLOW_CTS | UCIF_FLOW_RTS) == 0);
        CHECK(Close(&g_u, 0) == 0);
        End();
    }
    for (i = 6; i <= 7; i++) {
        Begin(); FakeSrOti();
        FakeSrDevice[8] = 0x0D; FakeSrDevice[9] = 0x05;
        FakeSrDevice[10] = 3; FakeSrDevice[11] = 1;
        FakeSrDevice[12] = (UCHAR)i; FakeSrDevice[13] = 2;
        CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
        Settle();
        CHECK(Op(&g_u, UCOP_FLOW, UCIF_FLOW_RTS) == (i == 6 ? RDCUCL_E_NOT_SUPPLIED : 0));
        Settle();
        CHECK(Close(&g_u, 0) == 0);
        End();
    }

    Begin(); FakeSrCdc(1, 0, 16);
    FakeSrDevice[8] = 0xE2; FakeSrDevice[9] = 0x04;
    FakeSrDevice[10] = 0x10; FakeSrDevice[11] = 0x14;
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    CHECK(Op(&g_u, UCOP_FLOW, UCIF_FLOW_RTS) == RDCUCL_E_NOT_SUPPLIED);
    CHECK(Op(&g_u, UCOP_FLOW, UCIF_FLOW_CTS | UCIF_FLOW_RTS) == 0);
    CHECK(Close(&g_u, 0) == 0);
    End();
}

static void TestArkLatchFailures(void)
{
    unsigned i;
    static const ULONG failAt[] = { 1, 5, 3, 5 };
    for (i = 0; i < sizeof(failAt) / sizeof(*failAt); i++) {
        UCIF_OP raw;
        ULONG n, m;
        Begin(); FakeSrOti();
        FakeSrDevice[8] = 0x47; FakeSrDevice[9] = 0x65;
        FakeSrDevice[10] = 0x32; FakeSrDevice[11] = 0x02;
        CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
        Settle();
        n = FakeSr.Count;
        FakeSr.FailAt = failAt[i];
        FakeSr.FailAgain = i >= 2 ? 1 : 0;
        memset(&raw, 0, sizeof(raw));
        raw.Op = UCOP_LINE_CODING;
        AcEncodeLineCoding(460800, 0, 0, 8, raw.Data);
        WORKCTX();
        CHECK(RdcuSrControl(g_u.Port, &raw) == 0);
        BACK();
        Settle();
        CHECK(FakeSrIs(n, 0x40, 0xFE, 0, 2, 0));
        m = n + failAt[i];
        if (i == 0) {
            CHECK(FakeSr.Count == m + 1 && FakeSrIs(m, 0x40, 0xFE, 8, 2, 0));
        } else {
            CHECK(FakeSrIs(m, 0x40, 0xFE, 3, 3, 0));
            CHECK(FakeSr.Count == m + (i == 1 ? 2 : 1));
        }
        CHECK(g_u.Gone == 1 && !g_u.Port->HaveLine);
        CHECK(FakeSr.ArkDma == (i < 2));
        CHECK(Op(&g_u, UCOP_CONTROL, 1) == RDCUCL_E_GONE);
        CHECK(Close(&g_u, 0) == 0);
        End();
    }
}

static void TestOtiPollCTS(void)
{
    Begin(); FakeSrOti();
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    CHECK(Op(&g_u, UCOP_FLOW, UCIF_FLOW_CTS) == 0);
    Settle();
    Send(&g_u, "a", 1);
    CHECK(g_u.Port->TxStaged == 1);
    CHECK(FakeSrIn(0x83, FakeSr.OtiStatus, 8));
    FakeSr.OtiStatus[6] &= (UCHAR)~0x10;
    ClFhAdvance(100);
    Settle();
    CHECK(Queued(0x02) == 0 && g_u.Port->TxStaged == 1);
    CHECK(Close(&g_u, 0) == 0);
    End();
}

static void TestOtiLineEcho(void)
{
    UCIF_OP raw;
    UCHAR echo[8];
    ULONG i, n;

    Begin(); FakeSrOti();
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    FakeSr.OtiDelayEcho = TRUE;
    memset(&raw, 0, sizeof(raw));
    raw.Op = UCOP_LINE_CODING;
    AcEncodeLineCoding(115200, 0, 0, 8, raw.Data);
    WORKCTX();
    CHECK(RdcuSrControl(g_u.Port, &raw) == 0);
    BACK();
    n = FakeSr.Count;
    Settle();
    CHECK(FakeSrIs(n + 1, 0x40, 0, 0, 0, 8));
    memcpy(echo, FakeSr.Log[(n + 1) % FSR_LOG].Data, sizeof(echo));
    Send(&g_u, "b", 1);
    n = FakeSr.Count;
    for (i = 0; i < 3; i++) {
        CHECK(FakeSrIn(0x83, FakeSr.OtiStatus, 8));
        Settle();
        CHECK(g_u.Port->TxStaged == 1 && Queued(0x02) == 0 && FakeSr.Count == n);
    }
    memcpy(FakeSr.OtiStatus, echo, sizeof(echo));
    FakeSr.OtiShortCheck = TRUE;
    CHECK(FakeSrIn(0x83, echo, sizeof(echo)));
    Settle();
    CHECK(FakeSrIs(n++, 0xC1, 0, 1, 0, 1) && Queued(0x02) == 0 && g_u.Done == 0);
    FakeSr.OtiShortCheck = FALSE;
    FakeSr.FailAt = 1;
    CHECK(FakeSrIn(0x83, echo, sizeof(echo)));
    Settle();
    CHECK(FakeSrIs(n++, 0xC1, 0, 1, 0, 1) && Queued(0x02) == 0 && g_u.Done == 0);
    CHECK(FakeSrIn(0x83, echo, sizeof(echo)));
    Settle();
    CHECK(FakeSrIs(n, 0xC1, 0, 1, 0, 1) && Queued(0x02) == 1);
    CHECK(FakeLeComplete(FakeSrPipe(0x02), RDCUCL_OK, 1));
    CHECK(g_u.Sent == 1 && g_u.Done == 1);
    CHECK(Close(&g_u, 0) == 0);
    End();
}

enum { OTI_PURGE, OTI_REOPEN, OTI_RESET, OTI_HOLD, OTI_HOLD_RESUME };

static void OtiCheckWait(RDCUCL_HOST *host, PVOID ctx)
{
    unsigned action = *(const unsigned *)ctx;
    RDCUSR_PORT *port = g_u.Port;

    host->WaitHook = NULL;
    CHECK(port->TxChecking && port->TxStaged == 1 &&
          FakeSrIs(FakeSr.Count - 1, 0xC1, 0, 1, 0, 1));
    if (action == OTI_PURGE) {
        CHECK(Kick(&g_u, UCK_PURGE_TX) == 0);
    } else if (action >= OTI_HOLD) {
        CHECK(RdcuSrKickOrdered(port, UCK_TX_HOLD, 1) == 0);
        if (action == OTI_HOLD_RESUME)
            CHECK(RdcuSrKickOrdered(port, UCK_TX_RESUME, 2) == 0);
    } else if (action == OTI_REOPEN) {
        int was = ClFhContext();
        CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
        FakeLeCancelWork();
        ClFhSetContext(CLFH_CTX_WORK);
        UcPortWork(port); /* the close drains before the new open */
        ClFhSetContext(was);
        CHECK(Open(&g_u, 0) == 0);
    } else {
        int was = ClFhContext();
        RDCUCL_STATUS st;
        FakeLe.ResetBegin = RsBegin; FakeLe.ResetRestore = RsRestore; FakeLe.ResetEnd = RsEnd;
        ClFhSetContext(CLFH_CTX_WORK);
        CHECK(ClFhDevResetBegin(&g_h));
        st = RdcuClDevReset(FakeLeDev(), RDCUCL_RESET_PORT);
        ClFhDevResetEnd(&g_h);
        ClFhSetContext(was);
        CHECK(st == RDCUCL_OK);
    }
}

static void TestOtiCheckLifetime(void)
{
    unsigned action;
    for (action = OTI_PURGE; action <= OTI_RESET; action++) {
        Begin(); FakeSrOti();
        CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
        Settle();
        Send(&g_u, "a", 1);
        CHECK(FakeSrIn(0x83, FakeSr.OtiStatus, 8));
        FakeLe.ControlDelay = 1;
        g_h.WaitHookContext = &action;
        g_h.WaitHook = OtiCheckWait;
        Settle();
        CHECK(g_h.WaitHook == NULL && Queued(0x02) == 0 && g_u.Sent == 0 &&
              g_u.Done == (action == OTI_REOPEN ? 0UL : 1UL));
        CHECK(FakeSrIn(0x83, FakeSr.OtiStatus, 8));
        Settle();
        CHECK(Queued(0x02) == 0 && g_u.Done == (action == OTI_REOPEN ? 0UL : 1UL));
        Send(&g_u, "b", 1);
        if (Queued(0x02) == 0) {
            CHECK(FakeSrIn(0x83, FakeSr.OtiStatus, 8));
            Settle();
        }
        CHECK(Queued(0x02) == 1 && FakeLeComplete(FakeSrPipe(0x02), RDCUCL_OK, 1));
        CHECK(g_u.Sent == 1 && g_u.Done == (action == OTI_REOPEN ? 1UL : 2UL));
        CHECK(Close(&g_u, 0) == 0);
        End();
    }
}

static void TestOtiCheckHold(void)
{
    unsigned action;
    for (action = OTI_HOLD; action <= OTI_HOLD_RESUME; action++) {
        Begin(); FakeSrOti();
        CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
        Settle();
        Send(&g_u, "a", 1);
        CHECK(FakeSrIn(0x83, FakeSr.OtiStatus, 8));
        FakeLe.ControlDelay = 1;
        g_h.WaitHookContext = &action;
        g_h.WaitHook = OtiCheckWait;
        Settle();
        CHECK(g_h.WaitHook == NULL && Queued(0x02) == 0 && g_u.Port->TxStaged == 1);
        if (Queued(0x02) == 0) {
            if (action == OTI_HOLD)
                CHECK(Kick(&g_u, UCK_TX_RESUME) == 0);
            Settle();
            CHECK(Queued(0x02) == 0);
            CHECK(FakeSrIn(0x83, FakeSr.OtiStatus, 8));
            Settle();
        }
        CHECK(Queued(0x02) == 1 && FakeLeComplete(FakeSrPipe(0x02), RDCUCL_OK, 1));
        CHECK(Close(&g_u, 0) == 0);
        End();
    }
}

static void FamilyDevice(USHORT vid, USHORT pid)
{
    if (vid == 0x04E2) FakeSrCdc(2, 0, 16);
    else if (vid == 0x9710) FakeSrMos(pid);
    else if (vid == 0x1934) FakeSrPl2303(0x0200, 0x0100, 0);
    else FakeSrOti();
    FakeSrDevice[8] = (UCHAR)vid; FakeSrDevice[9] = (UCHAR)(vid >> 8);
    FakeSrDevice[10] = (UCHAR)pid; FakeSrDevice[11] = (UCHAR)(pid >> 8);
}

static void UpArkCts(UP *u, unsigned long run)
{
    (void)run;
    if (u->Last & AC_SS_NOCTS)
        u->Flow.Status |= AC_fCtsHold;
    else
        u->Flow.Status &= ~(AC_U32)AC_fCtsHold;
}

static void TestRequiredModemPipe(void)
{
    static const USHORT ids[][2] = { { 0x6547, 0x0232 }, { 0x050D, 0x0103 } };
    unsigned i, missing;

    for (i = 0; i < sizeof(ids) / sizeof(*ids); i++) {
        for (missing = 0; missing < 2; missing++) {
            Begin();
            FamilyDevice(ids[i][0], ids[i][1]);
            if (missing) {
                FakeSrConfigLength -= 7;
                FakeLe.ConfigLength = FakeSrConfigLength;
                FakeSrConfig[2] -= 7;
                FakeSrConfig[13] = 2;
            } else {
                FakeLe.OpenSkip = 2;
                FakeLe.OpenStatus = RDCUCL_E_NOBW;
            }
            CHECK(Attach() != RDCUCL_OK);
            CHECK(FakeSrPipe(0x81) == NULL && FakeSrPipe(0x02) == NULL);
            End();
        }
    }
    Begin();
    FamilyDevice(ids[0][0], ids[0][1]);
    if (Attach() == RDCUCL_OK && Open(&g_u, 0) == 0) {
        static const UCHAR cts[] = { 0xE8, 0, 0, 0x10 };
        g_u.OnState = UpArkCts;
        CHECK(Op(&g_u, UCOP_FLOW, UCIF_FLOW_CTS) == 0);
        Settle();
        CHECK(g_u.Flow.Status & AC_fCtsHold);
        Send(&g_u, "a", 1);
        CHECK(Queued(0x02) == 0);
        CHECK(FakeSrIn(0x83, cts, sizeof(cts)));
        Settle();
        CHECK(!(g_u.Flow.Status & AC_fCtsHold) && Queued(0x02) == 1);
        CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    } else
        CHECK(0);
    End();
}

static void TestFintekShortClock(void)
{
    UCIF_OP raw;
    ULONG n;

    Begin();
    FamilyDevice(0x1934, 0x0706);
    if (Attach() == RDCUCL_OK && Open(&g_u, 0) == 0) {
        memset(&raw, 0, sizeof(raw));
        raw.Op = UCOP_LINE_CODING;
        AcEncodeLineCoding(19200, 0, 0, 8, raw.Data);
        WORKCTX();
        CHECK(RdcuSrControl(g_u.Port, &raw) == 0);
        BACK();
        Settle();
        CHECK(g_u.Port->HaveLine && memcmp(g_u.Port->SentLine.Data, raw.Data, 7) == 0);
        n = FakeSr.Count;
        FakeSr.FinShortClock = TRUE;
        AcEncodeLineCoding(38400, 0, 0, 7, raw.Data);
        WORKCTX();
        CHECK(RdcuSrControl(g_u.Port, &raw) == 0);
        BACK();
        Settle();
        CHECK(FakeSr.Count == n + 1 && FakeSrIs(n, 0xC0, 0xA0, 0x106, 0, 1));
        CHECK(g_u.Gone == 1 && memcmp(g_u.Port->SentLine.Data, raw.Data, 7) != 0);
        CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    } else
        CHECK(0);
    End();
}

static void TestOtiFlowPullPurge(void)
{
    RDCUCL_PIPE *out;
    unsigned i;
    static const UCHAR bytes[] = { 0x11, 0x13 };

    Begin();
    FakeSrOti();
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    out = FakeSrPipe(0x02);
    for (i = 0; i < sizeof(bytes); i++) {
        g_u.PurgeFlowPull = TRUE;
        g_u.Flow.FlowPending = 1;
        g_u.Flow.FlowChar = bytes[i];
        CHECK(Kick(&g_u, UCK_TX) == 0);
        Settle();
        CHECK(!g_u.PurgeFlowPull && Queued(0x02) == 0);
        CHECK(FakeSrIn(0x83, FakeSr.OtiStatus, 8));
        Settle();
        CHECK(Queued(0x02) == 1 && out->Head->Length == 1 &&
              ((const UCHAR *)out->Head->Buffer)[0] == bytes[i]);
        if (out->Head != NULL)
            CHECK(FakeLeComplete(out, RDCUCL_OK, 1));
        Settle();
        CHECK(Queued(0x02) == 0);
    }
    CHECK(Close(&g_u, 0) == 0);
    End();
}

static void TestOtiPriority(void)
{
    int staged;
    for (staged = 0; staged < 2; staged++) {
        RDCUCL_PIPE *out;
        ULONG n;
        AC_U32 actions = 0;
        UCHAR rx[8];
        Begin();
        FakeSrOti();
        if (Attach() == RDCUCL_OK && OpenWithRx(&g_u, 0, UpRxFilter, 0) == 0) {
            Settle();
            g_u.FlowAddr = (AC_UPTR)rx;
            g_u.FlowSize = sizeof(rx);
            g_u.FlowRx.Addr = &g_u.FlowAddr;
            g_u.FlowRx.Size = &g_u.FlowSize;
            g_u.FlowRx.Count = &g_u.FlowCount;
            g_u.FlowRx.Get = &g_u.FlowGet;
            g_u.FlowRx.Put = &g_u.FlowPut;
            AcDefaultDcb(&g_u.FlowDcb, sizeof(rx));
            g_u.FlowDcb.BitMask |= AC_fInX | AC_fOutX;
            g_u.FlowDcb.XonLim = 0;
            g_u.FlowDcb.XoffLim = 4;
            FakeSr.OtiStatus[7] = 6;
            CHECK(FakeSrIn(0x83, FakeSr.OtiStatus, 8));
            CHECK(FakeSrIn(0x81, "abcdef", 6));
            Settle();
            CHECK(g_u.Flow.Status & AC_fXoffSent);
            FakeSr.OtiStatus[7] = 0;
            CHECK(FakeSrIn(0x83, FakeSr.OtiStatus, 8));
            Settle();
            out = FakeSrPipe(0x02);
            CHECK(out->Head != NULL && out->Head->Length == 1 && ((UCHAR *)out->Head->Buffer)[0] == 0x13);
            if (out->Head != NULL)
                CHECK(FakeLeComplete(out, RDCUCL_OK, 1));
            if (staged) {
                Send(&g_u, "app", 3);
                FakeSr.OtiDeny = 1;
                CHECK(FakeSrIn(0x83, FakeSr.OtiStatus, 8));
                Settle();
                CHECK(g_u.Port->TxStaged == 3 && Queued(0x02) == 0);
                FakeSr.OtiDeny = 0;
            }
            FakeSr.OtiStatus[7] = 1;
            CHECK(FakeSrIn(0x83, FakeSr.OtiStatus, 8));
            CHECK(FakeSrIn(0x81, "\x13", 1) && (g_u.Flow.Status & AC_fXoffHold));
            CHECK(AcRxGet(&g_u.FlowRx, &g_u.FlowDcb, &g_u.Flow, g_u.Rx, 6, &actions) == 6 &&
                  memcmp(g_u.Rx, "abcdef", 6) == 0 && (actions & AC_RX_KICK_TX));
            CHECK(!(g_u.Flow.Status & AC_fXoffSent) && g_u.Flow.FlowChar == 0x11);
            CHECK(Kick(&g_u, UCK_TX) == 0);
            Settle();
            FakeSr.OtiStatus[7] = 0;
            n = FakeSr.Count;
            CHECK(FakeSrIn(0x83, FakeSr.OtiStatus, 8));
            Settle();
            out = FakeSrPipe(0x02);
            CHECK(FakeSr.Count == n + 1 && FakeSrIs(n, 0xC1, 0, 1, 0, 1));
            CHECK(out->Head != NULL && out->Head->Length == 1 && ((UCHAR *)out->Head->Buffer)[0] == 0x11);
            if (out->Head != NULL)
                CHECK(FakeLeComplete(out, RDCUCL_OK, 1));
            if (staged && Queued(0x83)) {
                FakeSr.OtiStatus[7] = 1;
                CHECK(FakeSrIn(0x83, FakeSr.OtiStatus, 8));
                CHECK(FakeSrIn(0x81, "\x11", 1));
                FakeSr.OtiStatus[7] = 0;
                CHECK(FakeSrIn(0x83, FakeSr.OtiStatus, 8));
                Settle();
                CHECK(out->Head != NULL && out->Head->Length == 3 &&
                      memcmp(out->Head->Buffer, "app", 3) == 0);
            }
            CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
        } else
            CHECK(0);
        End();
    }
}

static void TestFamilyFailures(void)
{
    static const struct {
        USHORT Vid, Pid;
        UCHAR Open, FailAt, Again, Flow;
    } cases[] = {
        { 0x1934, 0x0706, 0, 4, 0 },
        { 0x1934, 0x0706, 0, 5, 0 },
        { 0x1934, 0x0706, 0, 4, 1 },
        { 0x9710, 0x7840, 0, 4, 0 },
        { 0x9710, 0x7840, 0, 5, 0 },
        { 0x9710, 0x7720, 0, 2, 0 },
        { 0x9710, 0x7720, 0, 3, 0 },
        { 0x9710, 0x7840, 0, 4, 1 },
        { 0x9710, 0x7720, 0, 2, 1 },
        { 0x9710, 0x7840, 1, 12, 1 },
        { 0x9710, 0x7720, 1, 13, 1 },
        { 0x1934, 0x0706, 1, 1, 0 },
        { 0x1934, 0x0706, 1, 2, 0 },
        { 0x04E2, 0x1422, 1, 1, 0 },
        { 0x04E2, 0x1412, 1, 1, 0 },
        { 0x04E2, 0x1412, 1, 2, 0 },
        { 0x04E2, 0x1412, 1, 3, 0 },
        { 0x04E2, 0x1412, 1, 4, 0 },
        { 0x04E2, 0x1412, 1, 5, 0 },
        { 0x04E2, 0x1412, 0, 11, 0 },
        { 0x04E2, 0x1412, 0, 12, 0 },
        { 0x04E2, 0x1412, 0, 13, 0 },
        { 0x04E2, 0x1412, 0, 5, 0, 1 },
        { 0x04E2, 0x1412, 0, 6, 0, 1 },
        { 0x04E2, 0x1412, 0, 7, 0, 1 },
        { 0x04E2, 0x1422, 0, 3, 0 },
        { 0x04E2, 0x1422, 0, 4, 0, 1 },
        { 0x6547, 0x0232, 0, 3, 0 },
        { 0x6547, 0x0232, 0, 4, 0 },
        { 0x6547, 0x0232, 0, 6, 0 },
        { 0x6547, 0x0232, 0, 7, 0 },
        { 0x6547, 0x0232, 0, 3, 2 },
        { 0x6547, 0x0232, 0, 1, 1 }
    };
    unsigned i;
    for (i = 0; i < sizeof(cases) / sizeof(*cases); i++) {
        UCIF_OP raw;
        ULONG n;
        Begin();
        FamilyDevice(cases[i].Vid, cases[i].Pid);
        CHECK(Attach() == RDCUCL_OK);
        if (cases[i].Open) {
            FakeSr.FailAt = cases[i].FailAt;
            FakeSr.FailAgain = cases[i].Again;
        }
        CHECK(Open(&g_u, 0) == 0);
        Settle();
        if (!cases[i].Open) {
            FakeSr.FailAt = cases[i].FailAt;
            FakeSr.FailAgain = cases[i].Again;
            memset(&raw, 0, sizeof(raw));
            raw.Op = cases[i].Flow ? UCOP_FLOW : UCOP_LINE_CODING;
            AcEncodeLineCoding(cases[i].Pid == 0x0706 ? 9600 : 115200, 0, 0, 8, raw.Data);
            if (cases[i].Vid == 0x6547)
                AcEncodeLineCoding(460800, 0, 0, 8, raw.Data);
            WORKCTX();
            CHECK(RdcuSrControl(g_u.Port, &raw) == 0);
            BACK();
            Settle();
        }
        n = FakeSr.Count;
        if (cases[i].Vid == 0x1934 && !cases[i].Open)
            CHECK(FakeSrIs(n - 1, 0x40, 0xA0, 0x123, 0, 1) &&
                  FakeSr.Log[(n - 1) % FSR_LOG].Data[0] == 3);
        if (cases[i].Vid == 0x9710)
            CHECK(FakeSrIs(n - 1, 0x40, 0x0E, cases[i].Pid == 0x7840 ? 0x103 : 0x203, 3, 0));
        CHECK(g_u.Gone == 1 && !g_u.Port->HaveLine && !g_u.Port->HaveFlow &&
              Op(&g_u, UCOP_CONTROL, 1) == RDCUCL_E_GONE);
        if (cases[i].Vid == 0x6547 && cases[i].FailAt == 6 && !cases[i].Again)
            CHECK(FakeSr.ArkDma && FakeSrIs(n - 1, 0x40, 0xFE, 8, 2, 0));
        FakeLeCancelWork();
        CHECK(!g_u.Port->In[0].Busy && !g_u.Port->Out.Busy && !g_u.Port->Notify.Busy);
        CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
        Settle();
        CHECK(FakeSr.Count == n);
        End();
    }
}

static void FamilySuspendWait(RDCUCL_HOST *host, PVOID ctx)
{
    int was = ClFhContext();
    (void)ctx;
    host->WaitHook = NULL;
    ClFhSetContext(CLFH_CTX_WORK);
    UcPortSuspend(g_u.Port);
    UcPortQuiet(g_u.Port);
    ClFhSetContext(was);
}

static void TestFamilyBankResume(void)
{
    static const USHORT ids[][2] = { { 0x1934, 0x0706 }, { 0x9710, 0x7720 }, { 0x9710, 0x7840 } };
    unsigned i;
    for (i = 0; i < sizeof(ids) / sizeof(*ids); i++) {
        UCIF_OP raw;
        ULONG n;
        Begin();
        FamilyDevice(ids[i][0], ids[i][1]);
        CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
        Settle();
        memset(&raw, 0, sizeof(raw));
        raw.Op = UCOP_LINE_CODING;
        AcEncodeLineCoding(9600, 0, 0, 8, raw.Data);
        WORKCTX();
        CHECK(RdcuSrControl(g_u.Port, &raw) == 0);
        BACK();
        /* Park the control transfer that selected the divisor register bank. */
        FakeSr.DelayAt = i == 1 ? 1 : 3;
        g_h.WaitHook = FamilySuspendWait;
        Settle();
        CHECK(g_h.WaitHook == NULL && g_u.Port->Suspended);
        n = FakeSr.Count;
        g_hint = RDCUCL_RESUME_SAME;
        Resume();
        Settle();
        if (i == 0)
            CHECK(FakeSrIs(n, 0x40, 0xA0, 0x123, 0, 1) && FakeSr.Log[n % FSR_LOG].Data[0] == 3);
        else
            CHECK(FakeSrIs(n, 0x40, 0x0E, i == 1 ? 0x203 : 0x103, 3, 0));
        CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
        End();
    }
}

static void TestMosBulk(void)
{
    static const char payload[] = "012345678901234567890123456789012";
    RDCUCL_PIPE *pipe;
    ULONG n;
    int i;
    Begin();
    FamilyDevice(0x9710, 0x7720);
    FakeSr.MosSp = 0xA0;
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
    Settle();
    CHECK(FakeLe.PipeResets == 2 && FakeSr.MosSp == 0xA1);
    for (i = 0; i < 3; i++) {
        CHECK(FakeLeComplete(FakeSrPipe(0x81), RDCUCL_E_STALL, 0));
        Settle();
    }
    while (Queued(0x81))
        CHECK(FakeLeComplete(FakeSrPipe(0x81), RDCUCL_E_STALL, 0));
    Settle();
    CHECK(g_u.Port->RxHalted && Queued(0x81) == 0);
    n = FakeLe.PipeResets;
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    FakeLeCancelWork();
    Settle();
    CHECK(Open(&g_u, 0) == 0);
    Settle();
    CHECK(FakeLe.PipeResets == n + 2 && Queued(0x81) == 8 && FakeSr.MosSp == 0xA1);
    Send(&g_u, payload, sizeof(payload) - 1);
    pipe = FakeSrPipe(0x02);
    CHECK(Queued(0x02) == 1 && pipe->Head->Length == sizeof(payload) - 1 &&
          memcmp(pipe->Head->Buffer, payload, sizeof(payload) - 1) == 0);
    CHECK(FakeLeComplete(pipe, RDCUCL_OK, sizeof(payload) - 1));
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    End();
}

static void TestMosVariants(void)
{
    static const USHORT ids[] = { 0x7715, 0x7840, 0x7820 };
    static const char payload[] = "012345678901234567890123456789012";
    unsigned i;

    for (i = 0; i < sizeof(ids) / sizeof(*ids); i++) {
        RDCUCL_PIPE *out;
        Begin();
        FamilyDevice(0x9710, ids[i]);
        if (Attach() == RDCUCL_OK && Open(&g_u, 0) == 0) {
            Settle();
            CHECK(FakeLe.PipeResets == 2);
            if (!i)
                CHECK(g_u.Port->Func.BulkOut == 0x05);
            Send(&g_u, payload, sizeof(payload) - 1);
            out = FakeSrPipe(g_u.Port->Func.BulkOut);
            CHECK(out->Head != NULL && out->Head->Length == sizeof(payload) - 1 &&
                  memcmp(out->Head->Buffer, payload, sizeof(payload) - 1) == 0);
            CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
        } else
            CHECK(0);
        End();
    }
}

static void MosSharedNotify(void)
{
    static const USHORT ids[] = { 0x7720, 0x7715, 0x7840 };
    static const UCHAR uart1[] = { 0, 1, 0, 1 };
    static const UCHAR uart7715[] = { 0, 1, 1, 1 };
    static const AC_U16 lines[] = { 0, AC_SS_DSR, AC_SS_RING, AC_SS_DCD };
    static const AC_U16 errors[] = { AC_SS_OVERRUN, AC_SS_PARITY, AC_SS_FRAMING, AC_SS_BREAK };
    static UP other[2];
    UP *ports[4];
    ULONG n, resets;
    unsigned i, j, first, last;

    ports[0] = &g_u;
    ports[1] = &g_v;
    ports[2] = &other[0];
    ports[3] = &other[1];
    for (i = 0; i < sizeof(ids) / sizeof(ids[0]); i++) {
        RDCUCL_PIPE *note;
        Begin();
        memset(other, 0, sizeof(other));
        if (i == 2) {
            FakeSrMosAt(ids[i], 3, 2);
            FakeLe.IfMask = 1UL << 3;
        } else {
            FamilyDevice(0x9710, ids[i]);
        }
        CHECK(Attach() == RDCUCL_OK);
        first = i == 0 ? 1 : 0;
        last = i == 2 ? 4 : first + 1;
        CHECK(RdcuSrPortCount(g_i) == (i == 0 ? 2UL : last));
        for (j = first; j < last; j++) {
            RDCUSR_PORT_INFO info;
            CHECK(Open(ports[j], j) == 0);
            CHECK(RdcuSrPortInfo(g_i, j, &info) == 0 && info.Interface == (i == 2 ? 3UL : 0UL) &&
                  info.PortIndex == j && info.Port == ports[j]->Port &&
                  info.Vendor == 0x9710 && info.Product == ids[i] &&
                  info.SerialIndex == (i == 2 ? 2UL : 0UL));
        }
        Settle();
        note = FakeSrPipe(0x83);
        CHECK(note != NULL && note->Queued == 1);
        if (note != NULL && note->Head != NULL) {
            n = FakeSr.Count;
            if (i < 2) {
                CHECK(FakeLeComplete(note, RDCUCL_OK, 3));
                Settle();
                CHECK(FakeSr.Count == n && note->Queued == 1);
            }
            for (j = first; j < last; j++) {
                ULONG ch = ports[j]->Port->Chip.Channel;
                FakeSr.MosMsr[ch] = (UCHAR)((1U << (j + 4)) | 0x10);
                FakeSr.MosLsr[ch] = (UCHAR)(2U << j);
            }
            memcpy(note->Head->Buffer, i == 1 ? uart7715 : uart1, sizeof(uart1));
            CHECK(FakeLeComplete(note, RDCUCL_OK, i == 2 ? 1 : sizeof(uart1)));
            Settle();
            for (j = first; j < last; j++) {
                ULONG ch = ports[j]->Port->Chip.Channel;
                ULONG at = i == 2 ? n + 2 * j : n;
                CHECK(FakeSrIs(at, 0xC0, 0x0D, ch << 8, 6, 1));
                if (i == 2)
                    CHECK(FakeSrIs(at + 1, 0xC0, 0x0D, ch << 8, 5, 1));
                CHECK(ports[j]->Last == (ULONG)(lines[j] | (i == 2 ? errors[j] : 0)));
            }
            resets = FakeLe.PipeResets;
            CHECK(FakeLeComplete(note, RDCUCL_E_STALL, 0));
            Settle();
            CHECK(note->Queued == 1 && FakeLe.PipeResets == resets + 1);
        }
        for (j = first; j < last; j++)
            if (ports[j]->Port != NULL)
                CHECK(Close(ports[j], RDCUSR_RUN_NONE) == 0);
        End();
    }
}

static void MosSharedControlAndClose(void)
{
    RDCUCL_PIPE *note;
    ULONG n;
    static const UCHAR pending[] = { 0, 0, 0, 0 };

    Begin();
    FamilyDevice(0x9710, 0x7720);
    CHECK(Attach() == RDCUCL_OK);
    n = FakeSr.Count;
    CHECK(Open(&g_u, 0) == 0 && Open(&g_v, 1) == 0);
    Settle();
    CHECK(FakeSrIs(n + 2, 0x40, 0x0E, 0x200, 1, 0));
    CHECK(Queued(0x81) == 8 && Queued(0x84) == 8 && Queued(0x83) == 1);
    n = g_i->SharedGeneration;
    if (g_u.Port != NULL) {
        CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
        Settle();
        CHECK(g_i->SharedGeneration == n);
        CHECK(Queued(0x84) == 8 && Queued(0x83) == 1);
    }
    if (g_v.Port != NULL) {
        note = FakeSrPipe(0x83);
        CHECK(FakeLeComplete(note, RDCUCL_E_STALL, 0));
        Settle();
        CHECK(g_i->SharedResets == 1);
        CHECK(Close(&g_v, RDCUSR_RUN_NONE) == 0);
        CHECK(Open(&g_u, 0) == RDCUSR_E_BUSY);
        CHECK(note != NULL && note->Head != NULL);
        if (note != NULL && note->Head != NULL) {
            memcpy(note->Head->Buffer, pending, sizeof(pending));
            CHECK(FakeLeComplete(note, RDCUCL_OK, sizeof(pending)));
            CHECK(g_i->SharedResets == 1 && g_v.Port->PollReasons == 0);
        }
        FakeLeCancelWork();
        Settle();
        CHECK(Queued(0x83) == 0);
        CHECK(Open(&g_v, 1) == 0);
        Settle();
        CHECK(Queued(0x83) == 1 && Queued(0x84) == 8);
        CHECK(Close(&g_v, RDCUSR_RUN_NONE) == 0);
        Settle();
        CHECK(Queued(0x83) == 0);
    }
    End();

    Begin();
    FamilyDevice(0x9710, 0x7720);
    if (Attach() == RDCUCL_OK && Open(&g_u, 0) == 0) {
        Settle();
        n = g_i->SharedGeneration;
        CHECK(Open(&g_v, 1) == 0);
        CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
        Settle();
        CHECK(g_i->SharedGeneration == n && Queued(0x83) == 1 && Queued(0x84) == 8);
        if (g_v.Port != NULL)
            CHECK(Close(&g_v, RDCUSR_RUN_NONE) == 0);
    } else
        CHECK(0);
    End();
}

static void MosSharedSiblingReopen(void)
{
    RDCUCL_PIPE *note;
    RDCUCL_XFER *packet;
    ULONG n, session;
    static const UCHAR pending[] = { 0, 0, 0, 0 };

    Begin();
    FamilyDevice(0x9710, 0x7720);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0 && Open(&g_v, 1) == 0);
    Settle();
    note = FakeSrPipe(0x83);
    packet = note ? note->Head : NULL;
    CHECK(packet && g_i->SharedReaders == 3);
    session = g_u.Port->OpenGen;
    CHECK(g_i->SharedSessions[0] == session);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    FakeLeCancelWork();
    Settle();
    CHECK(Open(&g_u, 0) == 0);
    Settle();
    CHECK(packet && note->Head == packet && g_i->SharedSessions[0] == session &&
          g_u.Port->OpenGen != session && !g_u.Port->OpenPending);
    if (packet && note->Head == packet) {
        n = FakeSr.Count;
        memcpy(packet->Buffer, pending, sizeof(pending));
        CHECK(FakeLeComplete(note, RDCUCL_OK, sizeof(pending)));
        Settle();
        CHECK(FakeSr.Count == n + 1 && FakeSrIs(n, 0xC0, 0x0D, 0x300, 6, 1));
    }
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    CHECK(Close(&g_v, RDCUSR_RUN_NONE) == 0);
    End();
}

static void MosSharedLiveControl(void)
{
    UCIF_OP line;
    ULONG n;
    int stall;

    for (stall = 0; stall < 2; stall++) {
        Begin();
        FamilyDevice(0x9710, 0x7720);
        CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0 && Open(&g_v, 1) == 0);
        Settle();
        memset(&line, 0, sizeof(line));
        line.Op = UCOP_LINE_CODING;
        AcEncodeLineCoding(19200, 0, 0, 8, line.Data);
        n = FakeSr.Count;
        FakeSr.MosSp = 0xA0;
        FakeSr.FailAt = stall ? 2 : 0;
        WORKCTX();
        CHECK(RdcuSrControl(g_u.Port, &line) == 0);
        BACK();
        CHECK(Op(&g_v, UCOP_FLOW, UCIF_FLOW_CTS | UCIF_FLOW_RTS) == 0);
        CHECK(FakeSr.Count == n);
        Settle();
        CHECK(FakeSrIs(n++, 0x40, 0x0E, 0x283, 3, 0));
        CHECK(FakeSrIs(n++, 0x40, 0x0E, 0x206, 0, 0));
        if (!stall)
            CHECK(FakeSrIs(n++, 0x40, 0x0E, 0x200, 1, 0));
        CHECK(FakeSrIs(n++, 0x40, 0x0E, 0x203, 3, 0));
        CHECK(!g_u.Port->Chip.UartDlab && FakeSr.FailAt == 0);
        CHECK(FakeSrIs(n++, 0x40, 0x0E, 0x32B, 4, 0));
        CHECK(FakeSrIs(n++, 0xC0, 0x0D, 0, 8, 1));
        CHECK(FakeSrIs(n, 0x40, 0x0E, 0xA1, 8, 0) && FakeSr.MosSp == 0xA1);
        CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
        CHECK(Close(&g_v, RDCUSR_RUN_NONE) == 0);
        End();
    }
}

static void MosCloseAtSpRead(const UCHAR *setup)
{
    if (setup[0] == 0xC0 && setup[1] == 0x0D && setup[4] == 8) {
        FakeSrOnControl = NULL;
        CHECK(RdcuSrClose(g_u.Port, RDCUSR_RUN_NONE) == 0);
        g_u.Closed = TRUE;
        CHECK(g_u.Port->DrainingOut);
    }
}

static void MosCloseDuringControl(void)
{
    ULONG n;
    ULONG flow = UCIF_FLOW_CTS | UCIF_FLOW_RTS;

    Begin();
    FamilyDevice(0x9710, 0x7720);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0 && Open(&g_v, 1) == 0);
    Settle();
    Send(&g_u, "a", 1);
    Send(&g_v, "b", 1);
    CHECK(Queued(g_u.Port->Func.BulkOut) == 1 && Queued(g_v.Port->Func.BulkOut) == 1);
    FakeSr.MosSp = 0xA0;
    n = FakeSr.Count;
    CHECK(Op(&g_u, UCOP_FLOW, flow) == 0 && Op(&g_v, UCOP_FLOW, flow) == 0);
    FakeSrOnControl = MosCloseAtSpRead;
    Settle();
    CHECK(FakeSrOnControl == NULL);
    FakeSrOnControl = NULL;
    CHECK(FakeSrIs(n + 1, 0xC0, 0x0D, 0, 8, 1));
    CHECK(FakeSrIs(n + 2, 0x40, 0x0E, 0xA2, 8, 0));
    CHECK(FakeSrIs(n + 4, 0xC0, 0x0D, 0, 8, 1));
    CHECK(FakeSrIs(n + 5, 0x40, 0x0E, 0xA3, 8, 0));
    CHECK(FakeSr.MosSp == 0xA3 && g_u.Port->DrainingOut);
    CHECK(FakeLeComplete(FakeSrPipe(g_u.Port->Func.BulkOut), RDCUCL_OK, 1));
    Settle();
    CHECK(FakeSr.MosSp == 0xA3 && Queued(g_v.Port->Func.BulkOut) == 1);
    CHECK(FakeLeComplete(FakeSrPipe(g_v.Port->Func.BulkOut), RDCUCL_OK, 1));
    CHECK(Close(&g_v, RDCUSR_RUN_NONE) == 0);
    End();
}

static void MosLostState(void)
{
    ULONG n, start, replay, shared = 0;
    ULONG divisors[2] = { 0, 0 };
    UCIF_OP line;

    Begin();
    FamilyDevice(0x9710, 0x7820);
    CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0 && Open(&g_v, 1) == 0);
    memset(&line, 0, sizeof(line));
    line.Op = UCOP_LINE_CODING;
    WORKCTX();
    AcEncodeLineCoding(19200, 0, 0, 8, line.Data);
    CHECK(RdcuSrControl(g_u.Port, &line) == 0);
    AcEncodeLineCoding(38400, 0, 0, 8, line.Data);
    CHECK(RdcuSrControl(g_v.Port, &line) == 0);
    BACK();
    Settle();
    ClFhEnter(&g_h, CLFH_ENT_SUSPEND);
    CHECK(RdcuSrClass.Suspend(g_i) == RDCUCL_SUSPEND_QUIET);
    ClFhLeave(&g_h, CLFH_ENT_SUSPEND);
    CHECK(!Queued(g_u.Port->Func.NotifyEp));
    start = FakeSr.Count;
    ClFhEnter(&g_h, CLFH_ENT_RESUME);
    CHECK(RdcuSrClass.Resume(g_i, RDCUCL_RESUME_LOST) == RDCUCL_OK);
    ClFhLeave(&g_h, CLFH_ENT_RESUME);
    replay = FakeSr.Count;
    CHECK(replay == start + 17);
    CHECK(FakeSrIs(start, 0x40, 0x0E, 0x0F, 0x3E, 0));
    CHECK(FakeSrIs(start + 3, 0xC0, 0x0D, 0, 1, 1));
    CHECK(FakeSrIs(start + 9, 0x40, 0x0E, 0xFF, 0x3A, 0));
    CHECK(FakeSrIs(start + 10, 0xC0, 0x0D, 0, 0x0B, 1));
    CHECK(FakeSrIs(start + 16, 0x40, 0x0E, 0xFF, 0x3C, 0));
    CHECK(!Queued(g_u.Port->Func.NotifyEp));
    Settle();
    for (n = start; n < FakeSr.Count; n++) {
        if (FakeSrIs(n, 0x40, 0x0E, 0x0F, 0x3E, 0))
            shared++;
        if (n >= replay && FakeSrIs(n, 0x40, 0x0E, 0x106, 0, 0))
            divisors[0]++;
        if (n >= replay && FakeSrIs(n, 0x40, 0x0E, 0x303, 0, 0))
            divisors[1]++;
    }
    CHECK(shared == 1 && divisors[0] == 1 && divisors[1] == 1);
    CHECK(Queued(g_u.Port->Func.NotifyEp) == 1 && Queued(g_u.Port->Func.BulkIn) == 8 &&
          Queued(g_v.Port->Func.BulkIn) == 8);
    CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0 && Close(&g_v, RDCUSR_RUN_NONE) == 0);
    End();
}

static void MosSharedSuspendAndRemove(void)
{
    RDCUCL_PIPE *pipe;
    RDCUCL_XFER *xfer;
    RDCUCL_INST *owner;
    UCHAR *buffer;
    int keep;

    for (keep = 0; keep < 4; keep++) {
        Begin();
        FamilyDevice(0x9710, 0x7720);
        CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0 && Open(&g_v, 1) == 0);
        Settle();
        pipe = FakeSrPipe(0x83);
        CHECK(pipe && pipe->Queued == 1 && pipe->Head != NULL);
        if (!pipe || !pipe->Head)
            return;
        owner = g_i;
        xfer = pipe->Head;
        buffer = xfer->Buffer;
        buffer[0] = 0x5A;
        FakeLe.LateKeep = (BOOLEAN)(keep >= 2);
        if (keep)
            CHECK(FakeLeKeep(pipe));
        ClFhEnter(&g_h, CLFH_ENT_SUSPEND);
        CHECK(RdcuSrClass.Suspend(g_i) == (keep ? 0UL : RDCUCL_SUSPEND_QUIET));
        ClFhLeave(&g_h, CLFH_ENT_SUSPEND);
        CHECK(!Queued(0x81) && !Queued(0x84) && !Queued(0x83));
        CHECK(!g_u.Gone && !g_v.Gone);
        if (!keep) {
            ClFhEnter(&g_h, CLFH_ENT_RESUME);
            CHECK(RdcuSrClass.Resume(g_i, 0) == RDCUCL_OK);
            ClFhLeave(&g_h, CLFH_ENT_RESUME);
            Settle();
            CHECK(Queued(0x81) == 8 && Queued(0x84) == 8 && Queued(0x83) == 1);
        }
        if (keep == 3) {
            FakeLeNotify(xfer, RDCUCL_E_HANDBACK);
            ClFhEnter(&g_h, CLFH_ENT_RESUME);
            CHECK(RdcuSrClass.Resume(g_i, 0) == RDCUCL_OK);
            ClFhLeave(&g_h, CLFH_ENT_RESUME);
            Settle();
            CHECK(Queued(0x81) == 8 && Queued(0x84) == 8 && Queued(0x83) == 0);
        }
        Detach();
        CHECK(g_u.Gone == 1 && g_v.Gone == 1 && !FakeSrPipe(0x83));
        CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
        CHECK(Close(&g_v, RDCUSR_RUN_NONE) == 0);
        CHECK(ClFhMemLive == (keep == 1 || keep == 2));
        if ((keep == 1 || keep == 2) && ClFhMemLive == 1) {
            CHECK(xfer == &owner->SharedXfer && xfer->Context == owner &&
                  xfer->Buffer == buffer && buffer == owner->SharedBuffer && buffer[0] == 0x5A);
            if (keep == 2) {
                FakeLeNotify(xfer, RDCUCL_E_HANDBACK_GONE);
                CHECK(ClFhMemLive == 0);
            } else {
                ClFhMemLive = 0;
            }
        }
        End();
    }
}

static void TestFamilyReset(void)
{
    static const USHORT ids[][2] = { { 0x04E2, 0x1422 }, { 0x9710, 0x7840 }, { 0x18EC, 0x3118 } };
    unsigned i;
    for (i = 0; i < sizeof(ids) / sizeof(*ids); i++) {
        ULONG n, reopen;
        UCIF_OP raw;
        Begin();
        FamilyDevice(ids[i][0], ids[i][1]);
        CHECK(Attach() == RDCUCL_OK && Open(&g_u, 0) == 0);
        memset(&raw, 0, sizeof(raw));
        raw.Op = UCOP_LINE_CODING;
        AcEncodeLineCoding(19200, 0, 0, 8, raw.Data);
        WORKCTX();
        CHECK(RdcuSrControl(g_u.Port, &raw) == 0);
        BACK();
        Settle();
        n = FakeSr.Count;
        CHECK(DevReset() == RDCUCL_OK);
        if (i == 0) CHECK(FakeSrIs(n, 0x41, 0, 1, 0x60, 0));
        if (i == 1) CHECK(FakeSrIs(n, 0x40, 0x0E, 0x0F, 0x3E, 0));
        if (i == 2) CHECK(FakeSrIs(n, 0x40, 0xFE, 0, 1, 0));
        reopen = FakeSr.Count;
        CHECK(reopen > n && Queued(g_u.Port->Func.BulkIn) == 0);
        Settle();
        if (i == 0) {
            CHECK(FakeSrIs(reopen, 0x41, 0, 1, 0x40, 0));
            CHECK(FakeSrIs(reopen + 4, 0x21, 0x20, 0, 0, 7) &&
                  memcmp(FakeSr.Log[(reopen + 4) % FSR_LOG].Data, raw.Data, 7) == 0);
        }
        if (i == 1) {
            CHECK(FakeSrIs(reopen, 0xC0, 0x0D, 0, 0, 1));
            CHECK(FakeSrIs(reopen + 22, 0x40, 0x0E, 0x106, 0, 0));
        }
        if (i == 2) {
            CHECK(FakeSrIs(reopen, 0xC0, 0xFE, 0, 0, 1));
            CHECK(FakeSrIs(reopen + 7, 0x40, 0xFE, 156, 0, 0));
        }
        CHECK(Queued(g_u.Port->Func.BulkIn) == 8);
        CHECK(g_u.Gone == 0 && Close(&g_u, RDCUSR_RUN_NONE) == 0);
        End();
    }
}

static void TestFintekNotification(void)
{
    static const UCHAR packet[] = { 0, 'a', 0x06, 'b', 0, 'c' };
    static const UCHAR more[] = { 0, 'c' };
    UCHAR note = 0;
    ULONG before;

    Begin();
    /* The same endpoint layout as the three-pipe bridge fixture. */
    FakeSrPl2303(0x0200, 0x0100, 0);
    FakeSrDevice[8] = 0x34; FakeSrDevice[9] = 0x19;
    FakeSrDevice[10] = 0x06; FakeSrDevice[11] = 0x07;
    if (Attach() == RDCUCL_OK && OpenWithRx(&g_u, 0, NULL, 1) == 0) {
        Settle();
        CHECK(Queued(0x81) == 1 && Queued(0x83) == 8);
        before = FakeSr.Count;
        CHECK(FakeSrIn(0x81, &note, 1));
        Settle();
        CHECK(FakeSr.Count == before + 1 && FakeSrIs(before, 0xC0, 0xA0, 0x126, 0, 1));
        FakeSr.FailAt = 2;
        CHECK(FakeSrIn(0x83, packet, sizeof(packet)));
        Settle();
        CHECK(g_u.RxLen == 3 && memcmp(g_u.Rx, "abc", 3) == 0);
        CHECK(g_u.PacketCount == 1 && g_u.PacketAt[0] == 1 &&
              (g_u.PacketState[0] & (AC_SS_PARITY | AC_SS_OVERRUN)) ==
              (AC_SS_PARITY | AC_SS_OVERRUN));
        CHECK(FakeSr.Count == before + 3 && FakeSrIs(before + 2, 0xC0, 0xA0, 0x125, 0, 1));
        CHECK(FakeSrIn(0x83, more, 1)); /* the unpaired LSR is not payload */
        CHECK(FakeSrIn(0x83, more, sizeof(more)));
        Settle();
        CHECK(g_u.RxLen == 4 && g_u.Rx[3] == 'c');
        before = FakeSr.Count;
        Pass(100);
        CHECK(FakeSr.Count == before + 2 && FakeSrIs(before + 1, 0xC0, 0xA0, 0x125, 0, 1));
        {
            UCHAR boundary[66];
            const AC_U16 errors = AC_SS_BREAK | AC_SS_PARITY | AC_SS_FRAMING | AC_SS_OVERRUN;
            memset(boundary, 0, sizeof(boundary));
            boundary[62] = 0x1E;
            boundary[63] = 'x';
            boundary[64] = 0x0C;
            boundary[65] = 'y';
            before = FakeSr.Count;
            /* One request for each packet: 64 bytes, then the last pair. */
            CHECK(FakeSrPipe(0x83)->Head->Length == 64);
            CHECK(FakeSrIn(0x83, boundary, 64));
            CHECK(FakeSrIn(0x83, boundary + 64, 2));
            Settle();
            CHECK(g_u.RxLen == 37 && g_u.Rx[35] == 'x' && g_u.Rx[36] == 'y');
            CHECK(g_u.PacketCount == 3 && g_u.PacketAt[1] == 35 && g_u.PacketAt[2] == 36);
            CHECK((g_u.PacketState[1] & errors) == (AC_SS_BREAK | AC_SS_OVERRUN));
            CHECK((g_u.PacketState[2] & errors) == AC_SS_PARITY);
            CHECK(FakeSr.Count == before + 2 && FakeSrIs(before + 1, 0xC0, 0xA0, 0x125, 0, 1));
        }
        CHECK(Close(&g_u, RDCUSR_RUN_NONE) == 0);
    } else
        CHECK(0);
    End();
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcusrteBody)
{
    CHECK(RdcuSrClass.Version == RDCUCL_CONTRACT_VERSION && RdcuSrClass.SettingCount == 3);
    TestPure();
    TestAttach();
    TestData();
    TestCdcBurst(8, 64);
    TestCdcBurst(16, 128);
    TestCdcBurst(64, 64);
    TestCdcBurst(64, 128);
    TestCdcBurst(512, 64);
    TestCdcBurst(512, 128);
    TestCdcBurst(512, 512);
    TestCdcBurst(512, 1024);
    TestCdcZeroPacket();
    TestBridgeBursts();
    TestBridgeRates(FALSE);
    TestBridgeRates(TRUE);
    RdcuSrLongBridgeRx = TRUE;          /* NT: CDC-ACM still reads one packet */
    TestCdcBurst(64, 128);
    TestCdcBurst(512, 1024);
    RdcuSrLongBridgeRx = FALSE;
    TestHeldFlow();
    TestCloseDrain();
    TestCdcQuirks();
    TestHalts();
    TestHaltState(0x81);
    TestHaltState(0x83);
    TestOps();
    TestPumpAlone();
    TestNotify();
    TestNotifyHalts();
    TestChips();
    TestNewBridgeIo();
    TestBridgeLimits();
    TestArkLatchFailures();
    TestOtiPollCTS();
    TestOtiLineEcho();
    TestOtiCheckLifetime();
    TestOtiCheckHold();
    TestFintekNotification();
    TestRequiredModemPipe();
    TestFintekShortClock();
    TestOtiFlowPullPurge();
    TestOtiPriority();
    TestFamilyFailures();
    TestFamilyBankResume();
    TestMosBulk();
    TestMosVariants();
    MosSharedNotify();
    MosSharedControlAndClose();
    MosSharedSiblingReopen();
    MosSharedLiveControl();
    MosCloseDuringControl();
    MosLostState();
    MosSharedSuspendAndRemove();
    TestFamilyReset();
    TestFtdiPacketOrder();
    TestSioTx();
    TestRestrictedBreak();
    TestPipeResetPin();
    TestPipeResetGeneration();
    TestSleep();
    TestSessions();
    TestDetach();
    TestNoThread();
    printf("%s: %d checks, %d failures\n", g_fail ? "FAIL" : "PASS", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
