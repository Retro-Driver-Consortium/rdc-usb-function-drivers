/*
 * rdcusrvt.c - the host test of the serial VCOMM side's part with no
 * system header, src/class/serial/rdcusrvp.c (design record 0038, section
 * 10; question 734), with the core's pure part rdcusrac.c, by
 * scripts/test-srnt.ps1. VMM, VCOMM and the serial core are the test's
 * own: the global events and time-outs run when the test runs them, the
 * interrupt lock is a count, and every core entry checks that it is not
 * called with that lock held, nor while the port's admission is shut.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "rdcusrpd.h"
#include "rdcuclut.h"

static int g_fail, g_checks;

static void Check(int ok, const char *file, int line, const char *what)
{
    g_checks++;
    if (!ok) {
        g_fail++;
        printf("FAIL: %s:%d: %s\n", file, line, what);
        exit(1);                      /* do not keep using a failed session */
    }
}

#define CHECK(c) Check((c) != 0, __FILE__, __LINE__, #c)

/* ------------------------------------------------------------------ */
/* VMM and VCOMM                                                      */
/* ------------------------------------------------------------------ */

static int g_irq;                       /* interrupts-off depth */
static int g_allocs, g_frees;
static unsigned long g_now = 5000;
static int g_adds;
static unsigned long g_addRef;
static char g_addName[10][8];
static char *g_addPointer[10];
static int g_sleeps;
static void (*g_sleepHook)(void);

#define MAXEV 64
static unsigned long g_ev[MAXEV];       /* scheduled refs, 0 when run or cancelled */
static int g_nev, g_evCancels;
static unsigned long g_to[MAXEV], g_toMs[MAXEV];
static int g_nto, g_toCancels;

unsigned long RDCUSR_VXCC RdcuVxHeapAlloc(unsigned long bytes)
{
    void *m = calloc(1, bytes);
    if (m != NULL) {
        g_allocs++;
    }
    return (unsigned long)m;
}

void RDCUSR_VXCC RdcuVxHeapFree(unsigned long block)
{
    if (block != 0) {
        g_frees++;
        free((void *)block);
    }
}

unsigned long RDCUSR_VXCC RdcuVxSystemTime(void) { return g_now; }

unsigned long RDCUSR_VXCC RdcuVxScheduleEvent(unsigned long ref)
{
    CHECK(g_nev < MAXEV);
    g_ev[g_nev] = ref;
    return (unsigned long)++g_nev;
}

void RDCUSR_VXCC RdcuVxCancelEvent(unsigned long handle)
{
    CHECK(handle >= 1 && handle <= (unsigned long)g_nev && g_ev[handle - 1] != 0);
    g_ev[handle - 1] = 0;
    g_evCancels++;
}

unsigned long RDCUSR_VXCC RdcuVxSetTimeout(unsigned long ms, unsigned long ref)
{
    CHECK(g_nto < MAXEV);
    g_to[g_nto] = ref;
    g_toMs[g_nto] = ms;
    return (unsigned long)++g_nto;
}

void RDCUSR_VXCC RdcuVxCancelTimeout(unsigned long handle)
{
    CHECK(handle >= 1 && handle <= (unsigned long)g_nto && g_to[handle - 1] != 0);
    g_to[handle - 1] = 0;
    g_toCancels++;
}


#define STUB_SHARED_BASE 0x80000000UL
#define STUB_BASE 0xc0000000UL
static AC_U8 g_stubShared[0x4000];
static AC_U8 g_stubBelowShared;
static AC_U32 g_stubAbsentPage;
static AC_U8 g_stubImage[0x4000];

static int RDCUSR_VXCC StubPage(unsigned long page);

int RDCUSR_VXCC RdcuVxPagePresent(unsigned long page)
{
    CHECK(g_irq == 0);
    if (page >= (STUB_SHARED_BASE >> 12) && page < (STUB_SHARED_BASE >> 12) + 4)
        return page != g_stubAbsentPage;
    if (page >= 0xc0000UL)
        return StubPage(page);
    return page > 1 && page != 0xFFFFFUL;
}

unsigned long RDCUSR_VXCC RdcuVxAddPort(unsigned long ref, char *name)
{
    CHECK(g_adds < 10 && g_irq == 0);
    g_addPointer[g_adds] = name;
    g_addRef = ref;
    strcpy(g_addName[g_adds++], name);
    return 1;
}

/* The Win32 DCB here: its first dword is the rate. */
void RDCUSR_VXCC RdcuVxWin32ToRing0(void *win32, void *ring0)
{
    memcpy(&((AC_DCB *)ring0)->BaudRate, win32, 4);
}

void RDCUSR_VXCC RdcuVxRing0ToWin32(void *ring0, void *win32)
{
    memset(win32, 0, RDCUSR_VX_W32DCB);
    memcpy(win32, &((AC_DCB *)ring0)->BaudRate, 4);
}

static void (*g_beforeIrqOff)(void);

unsigned long RDCUSR_VXCC RdcuVxIrqOff(void)
{
    if (g_beforeIrqOff != NULL) {
        void (*hook)(void) = g_beforeIrqOff;
        g_beforeIrqOff = NULL;
        CHECK(g_irq == 0);
        hook();
    }
    g_irq++;
    return 0x200;
}

/* Run where interrupts come back on: an interrupt that was waiting. */
static void (*g_restoreHook)(void);

void RDCUSR_VXCC RdcuVxIrqRestore(unsigned long flags)
{
    CHECK(flags == 0x200 && g_irq > 0);
    g_irq--;
    if (g_irq == 0 && g_restoreHook != NULL) {
        g_restoreHook();
    }
}

void RdcuSrVwSleep(unsigned long ms)
{
    CHECK(ms == RDCUSR_VX_STEP_MS && g_irq == 0);
    g_sleeps++;
    if (g_sleepHook != NULL) {
        g_sleepHook();
    }
}

void RdcuClUtLog(ULONG level, const char *fmt, ...)
{
    (void)level;
    (void)fmt;
}

/* Runs the events scheduled, in order, those they schedule too. */
static int RunEvents(void)
{
    int i, ran = 0;
    for (i = 0; i < g_nev; i++) {
        if (g_ev[i] != 0) {
            unsigned long r = g_ev[i];
            g_ev[i] = 0;
            RdcuVpEvent(r);
            ran++;
        }
    }
    return ran;
}

static int RunTimeouts(void)
{
    int i, ran = 0;
    for (i = 0; i < g_nto; i++) {
        if (g_to[i] != 0) {
            unsigned long r = g_to[i];
            g_to[i] = 0;
            RdcuVpTimeout(r);
            ran++;
        }
    }
    return ran;
}

static int Pending(void)
{
    int i, n = 0;
    for (i = 0; i < g_nev; i++) {
        n += g_ev[i] != 0;
    }
    return n;
}

/* ------------------------------------------------------------------ */
/* The serial core                                                    */
/* ------------------------------------------------------------------ */

struct RdcuSrPort { int Index; };

typedef struct {
    struct RdcuSrPort Handle;
    int Open, Opens, Closes, BusyLeft, FullAt, SetStates;
    unsigned long CloseRun;
    UCIF_CALLBACKS Cb;
    UCIF_RX_FILTER Filter;
    AC_DCB LastDcb;
    unsigned long LastMask, Kicks, KickCalls;
    int Ops;
    UCIF_OP Op[64];
    int Seq[64];                        /* order of operations and settings */
    int Nseq;
} FAKE;

#define NFAKE 4
static FAKE g_core[NFAKE];
static int g_shut[NFAKE];               /* the test's view: Leaving begun, Left not come */
static int g_violations;

void *RdcuSrVwControlChild(unsigned long devnode, RDCUSR_PORT **port)
{
    if (devnode == 0)
        devnode = 0x1234;
    if (devnode < 0x1234 || devnode > 0x1236)
        return NULL;
    *port = &g_core[devnode - 0x1234].Handle;
    return *port;
}

int RdcuSrVwRename(void *child, unsigned long number)
{
    CHECK(child != NULL && number != 0 && g_irq == 0);
    return 1;
}

void RdcuSrVwControlDone(void) { }

static FAKE *F(RDCUSR_PORT *p) { return &g_core[p->Index]; }

/* Run inside RdcuSrControl when the fake has taken g_hookAt operations:
   VCOMM calling the side at interrupt time during the call. */
static void (*g_controlHook)(void);
static int g_hookAt;

static void Entry(RDCUSR_PORT *p)
{
    if (g_irq != 0) {
        g_violations++;
        printf("FAIL: a core entry with interrupts off\n");
    }
    if (g_shut[p->Index]) {
        g_violations++;
        printf("FAIL: a core entry while the port leaves\n");
    }
}

long RdcuSrOpen(RDCUSR_PORT *port, const UCIF_CALLBACKS *cb)
{
    FAKE *f = F(port);
    Entry(port);
    CHECK(cb->Size == sizeof(UCIF_FILTERED_RX) && cb->RxData && cb->TxPull && cb->TxDone &&
          cb->SerialState && cb->Gone && ((const UCIF_FILTERED_RX *)cb)->Filter);
    if (f->BusyLeft > 0) {
        f->BusyLeft--;
        return RDCUSR_E_BUSY;
    }
    if (f->Open) {
        return RDCUSR_E_BUSY;
    }
    f->Open = 1;
    f->Opens++;
    f->Cb = *cb;
    f->Filter = ((const UCIF_FILTERED_RX *)cb)->Filter;
    return 0;
}

extern int RdcuVpHostUsesOwnShadow(const RDCUSR_VX_PORT *p);
static RDCUSR_VX_PORT *g_checkShadowOnClose;

long RdcuSrClose(RDCUSR_PORT *port, unsigned long run)
{
    FAKE *f = F(port);
    Entry(port);
    if (g_checkShadowOnClose != NULL) {
        CHECK(RdcuVpHostUsesOwnShadow(g_checkShadowOnClose));
        f->Cb.SerialState(f->Cb.Context, 4, AC_SS_DCD);
    }
    f->CloseRun = run;
    f->Open = 0;
    f->Closes++;
    memset(&f->Cb, 0, sizeof(f->Cb));
    return 0;
}

long RdcuSrKick(RDCUSR_PORT *port, unsigned long flags)
{
    FAKE *f = F(port);
    Entry(port);
    if (flags & (UCK_TX_HOLD | UCK_TX_RESUME))
        f->Kicks &= ~(UCK_TX_HOLD | UCK_TX_RESUME);
    f->Kicks |= flags;
    f->KickCalls++;
    return 0;
}

static unsigned long g_flowSerial, g_pauseFlow, g_flowBefore;
static unsigned char g_flowReply;

long RdcuSrKickOrdered(RDCUSR_PORT *port, unsigned long flags, unsigned long serial)
{
    FAKE *f = F(port);

    if (g_pauseFlow) {
        CHECK((flags & (UCK_TX_HOLD | UCK_TX_RESUME)) == g_pauseFlow);
        g_pauseFlow = 0;
        g_flowBefore = serial;
        CHECK(f->Filter(f->Cb.Context, 1, &g_flowReply, 1) == 0);
        CHECK(g_flowSerial == serial + 1);
        CHECK(!!(f->Kicks & UCK_TX_HOLD) == (g_flowReply == 0x13));
    } else if (g_flowBefore) {
        CHECK(serial == g_flowBefore + 1);
        CHECK((flags & (UCK_TX_HOLD | UCK_TX_RESUME)) ==
              (g_flowReply == 0x13 ? (unsigned long)UCK_TX_HOLD : (unsigned long)UCK_TX_RESUME));
    }
    if (g_flowBefore && serial <= g_flowSerial)
        return 0;
    g_flowSerial = serial;
    return RdcuSrKick(port, flags);
}

long RdcuSrControl(RDCUSR_PORT *port, const UCIF_OP *op)
{
    FAKE *f = F(port);
    Entry(port);
    if (g_controlHook != NULL && f->Ops == g_hookAt) {
        g_controlHook();
    }
    if (f->FullAt > 0 && f->Ops + 1 >= f->FullAt) {
        f->FullAt = 0;
        return RDCUSR_E_FULL;
    }
    CHECK(f->Ops < 64);
    f->Op[f->Ops++] = *op;
    f->Seq[f->Nseq++] = (int)(op->Op & 0xFF);
    return 0;
}

long RdcuSrSetState(RDCUSR_PORT *port, const struct AC_DCB *dcb, unsigned long mask)
{
    FAKE *f = F(port);
    Entry(port);
    f->LastDcb = *dcb;
    f->LastMask = mask;
    f->SetStates++;
    f->Seq[f->Nseq++] = 100;
    return 0;
}

/* ------------------------------------------------------------------ */
/* Helpers                                                            */
/* ------------------------------------------------------------------ */

static RDCUSR_PORT_INFO Info(int i, unsigned long caps)
{
    RDCUSR_PORT_INFO n;
    memset(&n, 0, sizeof(n));
    n.Port = &g_core[i].Handle;
    n.Caps = caps;
    n.Limits.MinBaud = 300;
    n.Limits.MaxBaud = 115200;
    n.Limits.DataBits = (1UL << 7) | (1UL << 8);
    n.Limits.StopBits = 1 | 4;
    n.Limits.Parity = 1 | 2 | 4;
    return n;
}

static RDCUSR_VX_PORT *Open(const char *name, unsigned long *err)
{
    char n[8];
    strcpy(n, name);
    *err = 0;
    return (RDCUSR_VX_PORT *)RdcuVpPortOpen(n, 1, err);
}

static const RDCUSR_VX_FUNCS *Fn(RDCUSR_VX_PORT *p)
{
    return ((RDCUSR_VX_PD *)p)->PDfunctions;
}

static RDCUSR_VX_PD *Pd(RDCUSR_VX_PORT *p)
{
    return (RDCUSR_VX_PD *)p;
}

static unsigned long g_lastEvent, g_notified, g_rxNotes, g_txNotes;
static void RDCUSR_VXCC Notify(AC_U32 port, AC_U32 ref, AC_U32 event, AC_U32 sub)
{
    (void)port;
    CHECK(ref == 0x77);
    if (event == RDCUSR_VX_CN_EVENT) {
        g_lastEvent |= sub;
        g_notified++;
    } else if (event == RDCUSR_VX_CN_RECEIVE) {
        g_rxNotes++;
    } else if (event == RDCUSR_VX_CN_TRANSMIT) {
        g_txNotes++;
    }
}

static unsigned long g_otherNotes;
static void RDCUSR_VXCC NotifyOther(AC_U32 port, AC_U32 ref, AC_U32 event, AC_U32 sub)
{
    (void)port;
    (void)sub;
    CHECK(ref == 0x88 && event == RDCUSR_VX_CN_RECEIVE);
    g_otherNotes++;
}

/* A read notification that reads at once, as VCOMM's may from inside it
   (question 1250). */
static RDCUSR_VX_PORT *g_readPort;
static unsigned long g_readNotes, g_readErr;
static int g_readOk, g_readIrq;
static AC_U32 g_readGot;
static void RDCUSR_VXCC NotifyRead(AC_U32 port, AC_U32 ref, AC_U32 event, AC_U32 sub)
{
    AC_U8 b[2];

    (void)sub;
    CHECK(ref == 0x99 && event == RDCUSR_VX_CN_RECEIVE && port == (AC_U32)(AC_UPTR)g_readPort);
    g_readNotes++;
    g_readIrq = g_irq;
    g_readGot = 9;
    g_readOk = Fn(g_readPort)->Read(g_readPort, b, 1, &g_readGot);
    g_readErr = Pd(g_readPort)->dwLastError;
}

static RDCUSR_VX_PORT *g_hookPort;
static int g_restoreLeft;

/* At the g_restoreLeft-th point where interrupts come back on: the read
   notification replaced, or (g_hookOff) turned off. */
static int g_hookOff;
static void ReadChanged(void)
{
    if (--g_restoreLeft == 0) {
        g_restoreHook = NULL;
        if (g_hookOff) {
            CHECK(Fn(g_hookPort)->SetReadCallBack(g_hookPort, RDCUSR_VX_NOTIFY_OFF, NULL, 0) == 1);
        } else {
            CHECK(Fn(g_hookPort)->SetReadCallBack(g_hookPort, 1, NotifyOther, 0x88) == 1);
        }
    }
}

static void RtsDuringCall(void)
{
    g_controlHook = NULL;
    CHECK(Fn(g_hookPort)->EscapeFunction(g_hookPort, RDCUSR_VX_SETRTS, 0, NULL) == 1);
}

static void RtsOnRestore(void)
{
    g_restoreHook = NULL;
    CHECK(Fn(g_hookPort)->EscapeFunction(g_hookPort, RDCUSR_VX_SETRTS, 0, NULL) == 1);
}

static unsigned long g_pulledDuring;
static void PullDuringCall(void)
{
    AC_U8 b[16];
    g_controlHook = NULL;
    g_pulledDuring = g_core[1].Cb.TxPull(g_core[1].Cb.Context, 1, b, sizeof(b));
}

static int g_leftAfter;
static void LeftOnSleep(void)
{
    if (--g_leftAfter == 0) {
        g_shut[1] = 0;
        RdcuSrVpLeft(&g_core[1].Handle);
    }
}

static int g_busyOnSleep;
static void BusyOnSleep(void)
{
    g_busyOnSleep++;
    CHECK(0);                         /* a close must never sleep */
    exit(1);                          /* also bounds an altered wait */
}

/* ------------------------------------------------------------------ */
/* The tests                                                          */
/* ------------------------------------------------------------------ */

static void TestDecide(void)
{
    CHECK(RdcuSrVxDecide(1, 0, 1, 1) == RDCUSR_VX_ON);
    CHECK(RdcuSrVxDecide(1, 0, 0, 1) == RDCUSR_VX_OFF_ABSENT);
    CHECK(RdcuSrVxDecide(1, 0, 1, 0) == RDCUSR_VX_OFF_VALUE);
    CHECK(RdcuSrVxDecide(1, 0, 1, 2) == RDCUSR_VX_OFF_VALUE);
    CHECK(RdcuSrVxDecide(0, 1, 1, 1) == RDCUSR_VX_OFF_NT);
    CHECK(RdcuSrVxDecide(0, 1, 0, 0) == RDCUSR_VX_OFF_NT);
    CHECK(RdcuSrVxDecide(1, 1, 1, 1) == RDCUSR_VX_OFF_UNSURE);
    CHECK(RdcuSrVxDecide(0, 0, 1, 1) == RDCUSR_VX_OFF_UNSURE);
}

static AC_U32 Reserve(const RDCUSR_PORT_INFO *info, AC_U32 minimum)
{
    AC_PORT_CHOICE choice;

    memset(&choice, 0, sizeof(choice));
    choice.Minimum = minimum;
    AcNotePortName(&choice, "COM12", 6, 0);
    return RdcuSrVpReserve(info, &choice);
}

static AC_U32 Arrive(const RDCUSR_PORT_INFO *info, AC_U32 minimum)
{
    AC_U32 number = Reserve(info, minimum);

    if (number)
        RdcuSrVpChildStarted(info->Port);
    return number;
}

static void TestArrive(void)
{
    RDCUSR_PORT_INFO i0 = Info(0, UCIF_CAP_LINE | UCIF_CAP_BREAK);
    RDCUSR_PORT_INFO i1 = Info(1, UCIF_CAP_LINE | UCIF_CAP_FLOW | UCIF_CAP_CTSNOW);
    RDCUSR_PORT_INFO i2 = Info(2, UCIF_CAP_LINE);
    unsigned long err;
    int bound;

    char first[] = "COM3", again[] = "com3", second[] = "COM4", edited[] = "COM9";
    char third[] = "COM10", tooLong[] = "COM000012";

    RdcuVpDriverControl(RDCUSR_VX_DC_INITIALIZE, 0, 0x99, 0, 0, 1);
    CHECK(g_adds == 0);
    CHECK(Reserve(&i0, 3) == 3);
    CHECK(Reserve(&i1, 3) == 4);
    CHECK(RdcuSrVpQueryPnp(i1.Port, 0, 1));
    RdcuVpDriverControl(RDCUSR_VX_DC_INITIALIZE, 0x1235, 0x20, (unsigned long)second, 0, 0);
    Check(g_adds == 0, __FILE__, __LINE__, "INITIALIZE before START with QUERY_REMOVE pending is refused");
    CHECK(RdcuSrVpQueryPnp(i1.Port, 0, 0));
    RdcuVpDriverControl(RDCUSR_VX_DC_INITIALIZE, 0, 0x99, (unsigned long)first, 0, 0);
    CHECK(g_adds == 0);
    CHECK(strcmp(RdcuSrVpName(0, &bound), "COM3") == 0 && bound);
    CHECK(strcmp(RdcuSrVpName(1, &bound), "COM4") == 0 && bound);
    RdcuVpDriverControl(RDCUSR_VX_DC_INITIALIZE, 0x1234, 0x20, (unsigned long)first, 0x3f8, 4);
    Check(g_adds == 1 && g_addRef == 0x20 && strcmp(g_addName[0], "COM3") == 0,
          __FILE__, __LINE__, "INITIALIZE before START adds the reserved port");
    CHECK(g_addPointer[0] != first);
    RdcuVpDriverControl(RDCUSR_VX_DC_INITIALIZE, 0x1234, 0x20, (unsigned long)tooLong, 0, 0);
    CHECK(g_adds == 1);
    CHECK(strcmp(RdcuSrVpName(0, &bound), "COM3") == 0 && bound);
    RdcuVpDriverControl(RDCUSR_VX_DC_INITIALIZE, 0x1234, 0x20, (unsigned long)second, 0, 0);
    Check(g_adds == 1, __FILE__, __LINE__, "an occupied number cannot be adopted");
    CHECK(strcmp(RdcuSrVpName(0, &bound), first) == 0 && bound);
    CHECK(strcmp(RdcuSrVpName(1, &bound), second) == 0 && bound);
    RdcuVpDriverControl(RDCUSR_VX_DC_INITIALIZE, 0x1235, 0x20, (unsigned long)second, 0, 0);
    Check(g_adds == 2 && strcmp(g_addName[1], second) == 0,
          __FILE__, __LINE__, "INITIALIZE after CANCEL_REMOVE adds the reserved port");
    RdcuVpDriverControl(RDCUSR_VX_DC_INITIALIZE, 0x1234, 0x21, 0xFFFFFFFFUL, 4, (unsigned long)again);
    CHECK(g_adds == 3 && g_addRef == 0x21 && g_addPointer[2] == g_addPointer[0]);
    RdcuVpDriverControl(RDCUSR_VX_DC_INITIALIZE, 0x1234, 0x22, 0xFFFFFFF0UL, 4, (unsigned long)edited);
    CHECK(g_adds == 4 && g_addRef == 0x22 && strcmp(g_addName[3], "COM9") == 0);
    CHECK(g_addPointer[3] != edited && strcmp(g_addPointer[0], "COM3") == 0);
    CHECK(strcmp(RdcuSrVpName(0, &bound), "COM9") == 0 && bound);
    CHECK(Arrive(&i2, 9) == 10);
    RdcuSrVpLeft(i2.Port);
    CHECK(Open("COM3", &err) == NULL && err == (unsigned long)RDCUSR_VX_IE_HARDWARE);
    RdcuVpDriverControl(RDCUSR_VX_DC_INITIALIZE, 0x1235, 0x99, (unsigned long)first, 0, 0);
    CHECK(g_adds == 5 && strcmp(RdcuSrVpName(1, &bound), "COM3") == 0 && bound);
    RdcuVpDriverControl(RDCUSR_VX_DC_INITIALIZE, 0x1235, 0x99, (unsigned long)second, 0, 0);
    CHECK(g_adds == 6 && strcmp(RdcuSrVpName(1, &bound), "COM4") == 0 && bound);
    RdcuVpDriverControl(RDCUSR_VX_DC_INITIALIZE, 0x1234, 0x23, (unsigned long)first, 0x3f8, 0xFFFFFFFFUL);
    CHECK(g_adds == 7 && g_addPointer[6] == g_addPointer[0]);
    RdcuVpDriverControl(RDCUSR_VX_DC_INITIALIZE, 0x1235, 0x24, 0, 0, (unsigned long)second);
    CHECK(g_adds == 8 && strcmp(g_addName[7], "COM4") == 0);
    RdcuVpDriverControl(1, 0x1235, 0x25, (unsigned long)second, 0, 0);
    CHECK(g_adds == 8);
    CHECK(Reserve(&i2, 10) == 10);
    CHECK(RdcuSrVpQueryPnp(i2.Port, 1, 1));
    RdcuVpDriverControl(RDCUSR_VX_DC_INITIALIZE, 0x1236, 0x20, (unsigned long)third, 0, 0);
    Check(g_adds == 8, __FILE__, __LINE__, "INITIALIZE before START with QUERY_STOP pending is refused");
    CHECK(RdcuSrVpQueryPnp(i2.Port, 1, 0));
    CHECK(Open(third, &err) == NULL && err == (unsigned long)RDCUSR_VX_IE_HARDWARE);
    RdcuVpDriverControl(RDCUSR_VX_DC_INITIALIZE, 0x1236, 0x20, (unsigned long)third, 0, 0);
    Check(g_adds == 9 && strcmp(g_addName[8], third) == 0,
          __FILE__, __LINE__, "INITIALIZE after CANCEL_STOP adds the reserved port");
    RdcuSrVpLeft(i2.Port);
    CHECK(Reserve(&i2, 10) == 10);
    RdcuSrVpChildStarted(i2.Port);
    RdcuVpDriverControl(RDCUSR_VX_DC_INITIALIZE, 0x1236, 0x20, (unsigned long)third, 0, 0);
    Check(g_adds == 10 && strcmp(g_addName[9], third) == 0,
          __FILE__, __LINE__, "INITIALIZE after START adds the reserved port");
    RdcuSrVpLeft(i2.Port);
    /* a name the side did not add, and an open by number */
    CHECK(Open("COM99", &err) == NULL && err == (unsigned long)RDCUSR_VX_IE_BADID);
    err = 0;
    CHECK(RdcuVpPortOpen(NULL, 1, &err) == NULL && err == (unsigned long)RDCUSR_VX_IE_BADID);
    CHECK(g_irq == 0);
}

static void TestOpen(RDCUSR_VX_PORT **out)
{
    RDCUSR_VX_PORT *p, *q;
    unsigned long err;

    /* the last session's close still runs: waited out in steps */
    g_core[0].BusyLeft = 2;
    p = Open("com3", &err);
    CHECK(p != NULL && err == 0);
    CHECK(g_sleeps == 2 && g_core[0].Opens == 1);
    CHECK(Pd(p)->PDLength == sizeof(RDCUSR_VX_PD) && Fn(p) == &RdcuSrVxFuncs);
    CHECK(Pd(p)->PDNumFunctions == 23);
    CHECK(Pd(p)->QInSize == RDCUSR_VX_RX_DEFAULT && Pd(p)->QOutSize == RDCUSR_VX_TX_DEFAULT);
    /* the whole default settings at once, DTR and RTS on */
    CHECK(g_core[0].SetStates == 1 && g_core[0].LastMask == RDCUSR_VX_SET_ALL);
    CHECK(g_core[0].LastDcb.BaudRate == 9600 && (g_core[0].LastDcb.BitMask & AC_fDtrEnable) &&
          (g_core[0].LastDcb.BitMask & AC_fRTSEnable));
    /* exclusive */
    q = Open("COM3", &err);
    CHECK(q == NULL && err == (unsigned long)RDCUSR_VX_IE_OPEN);
    /* a close that never ends: the open fails after two seconds */
    g_core[1].BusyLeft = 1000;
    g_sleeps = 0;
    q = Open("COM4", &err);
    CHECK(q == NULL && err == (unsigned long)RDCUSR_VX_IE_OPEN && g_sleeps == (int)RDCUSR_VX_OPEN_STEPS);
    g_core[1].BusyLeft = 0;
    CHECK(g_allocs == g_frees + 3);     /* p and its two queues */
    *out = p;
}

static void TestSettings(RDCUSR_VX_PORT *p)
{
    FAKE *f = &g_core[0];
    AC_DCB d;
    int n0;

    memset(&d, 0, sizeof(d));
    d.BaudRate = 19200;
    n0 = f->SetStates;
    CHECK(Fn(p)->SetCommState(p, &d, AC_mBaudRate) == 1);
    /* nothing of the core at the call: the event hands it over */
    CHECK(f->SetStates == n0 && Pending() == 1);
    CHECK(RunEvents() == 1);
    CHECK(f->SetStates == n0 + 1 && f->LastMask == AC_mBaudRate && f->LastDcb.BaudRate == 19200);
    /* outside the port's limits: refused at once, the copy kept */
    d.BaudRate = 230400;
    CHECK(Fn(p)->SetCommState(p, &d, AC_mBaudRate) == 0);
    CHECK(Pd(p)->dwLastError == (AC_U32)RDCUSR_VX_IE_BAUDRATE && Pending() == 0);
    CHECK(Fn(p)->GetCommState(p, &d) == 1 && d.BaudRate == 19200);
    CHECK(Fn(p)->SetCommState(p, NULL, AC_mBaudRate) == 0);
    d.XonLim = Pd(p)->QInSize + 1;
    CHECK(Fn(p)->SetCommState(p, &d, AC_mXonLim) == 0);
    CHECK(Pd(p)->dwLastError == (AC_U32)RDCUSR_VX_IE_DEFAULT);
    d.XoffLim = Pd(p)->QInSize + 1;
    CHECK(Fn(p)->SetCommState(p, &d, AC_mXoffLim) == 0);
    CHECK(Pd(p)->dwLastError == (AC_U32)RDCUSR_VX_IE_DEFAULT && Pending() == 0);
    /* a Win32 DCB mapped by VCOMM, then set */
    {
        unsigned char w[RDCUSR_VX_W32DCB];
        AC_U32 size = 4;
        unsigned long r = 57600;
        CHECK(Fn(p)->GetCommConfig(p, w, &size) == 0 && size == RDCUSR_VX_W32DCB);
        CHECK(Fn(p)->GetCommConfig(p, w, &size) == 1);
        memcpy(w, &r, 4);
        CHECK(Fn(p)->SetCommConfig(p, w, RDCUSR_VX_W32DCB) == 1);
        RunEvents();
        CHECK(f->LastMask == RDCUSR_VX_SET_ALL && f->LastDcb.BaudRate == 57600);
    }
}

static void TestLinesInOrder(RDCUSR_VX_PORT *p)
{
    FAKE *f = &g_core[0];
    AC_DCB d;
    int ops0 = f->Ops, seq0;
    unsigned long out = 1;

    f->Nseq = 0;
    CHECK(Fn(p)->EscapeFunction(p, RDCUSR_VX_CLRDTR, 0, NULL) == 1);
    memset(&d, 0, sizeof(d));
    d.BaudRate = 1200;
    CHECK(Fn(p)->SetCommState(p, &d, AC_mBaudRate) == 1);
    CHECK(Fn(p)->EscapeFunction(p, RDCUSR_VX_SETBREAK, 0, NULL) == 1);
    CHECK(Fn(p)->EscapeFunction(p, RDCUSR_VX_CLRRTS, 0, NULL) == 1);
    CHECK(Fn(p)->EscapeFunction(p, RDCUSR_VX_CLEARBREAK, 0, NULL) == 1);
    CHECK(f->Ops == ops0);
    RunEvents();
    /* one operation per call, in call order, never coalesced */
    seq0 = f->Nseq;
    CHECK(seq0 == 5);
    CHECK(f->Seq[0] == UCOP_CONTROL && f->Seq[1] == 100 && f->Seq[2] == UCOP_BREAK &&
          f->Seq[3] == UCOP_CONTROL && f->Seq[4] == UCOP_BREAK);
    CHECK(f->Op[ops0].Value == 2 && f->Op[ops0 + 2].Value == 0 && f->Op[ops0 + 1].Value == 0xFFFF &&
          f->Op[ops0 + 3].Value == 0);
    CHECK(Fn(p)->EscapeFunction(p, RDCUSR_VX_SETDTR, 0, NULL) == 1);
    CHECK(Fn(p)->EscapeFunction(p, RDCUSR_VX_SETRTS, 0, NULL) == 1);
    RunEvents();
    CHECK(f->Op[f->Ops - 1].Value == 3);
    /* the others */
    CHECK(Fn(p)->EscapeFunction(p, RDCUSR_VX_GETCOMBASEIRQ, 0, &out) == 1 && out == 0);
    CHECK(Fn(p)->EscapeFunction(p, 99, 0, NULL) == 0 && Pd(p)->dwLastError == (AC_U32)RDCUSR_VX_IE_EXTINVALID);
    CHECK(Fn(p)->EscapeFunction(p, RDCUSR_VX_CLRTIMERLOGIC, 0, NULL) == 1);
}

static void TestFullQueue(RDCUSR_VX_PORT *p)
{
    FAKE *f = &g_core[0];
    AC_DCB d;
    int i, ops0;

    /* the side's queue filled: a setting and a line state held back, a
       break dropped, each handed over after the queue */
    for (i = 0; i < RDCUSR_VX_OPS; i++) {
        CHECK(Fn(p)->EscapeFunction(p, (i & 1) ? RDCUSR_VX_SETDTR : RDCUSR_VX_CLRDTR, 0, NULL) == 1);
    }
    memset(&d, 0, sizeof(d));
    d.BaudRate = 2400;
    CHECK(Fn(p)->SetCommState(p, &d, AC_mBaudRate) == 1);
    CHECK(Fn(p)->EscapeFunction(p, RDCUSR_VX_CLRRTS, 0, NULL) == 1);
    CHECK(Fn(p)->EscapeFunction(p, RDCUSR_VX_SETBREAK, 0, NULL) == 1);
    /* the core's queue full at the third: the rest after a retry */
    ops0 = f->Ops;
    f->Nseq = 0;
    f->FullAt = ops0 + 3;
    RunEvents();
    CHECK(f->Ops == ops0 + 2);
    /* room again, but a setting is still held back: a break dropped, not
       sent ahead of it */
    CHECK(Fn(p)->EscapeFunction(p, RDCUSR_VX_SETBREAK, 0, NULL) == 1);
    CHECK(g_nto >= 1 && g_toMs[g_nto - 1] == RDCUSR_VX_RETRY_MS);
    CHECK(RunTimeouts() == 1);
    RunEvents();
    CHECK(f->Ops == ops0 + RDCUSR_VX_OPS + 1);
    CHECK(f->Nseq == RDCUSR_VX_OPS + 2);
    CHECK(f->Seq[RDCUSR_VX_OPS] == 100 && f->LastDcb.BaudRate == 2400);
    CHECK(f->Seq[RDCUSR_VX_OPS + 1] == UCOP_CONTROL && f->Op[f->Ops - 1].Value == 1);
    /* the break was dropped */
    for (i = 0; i < f->Nseq; i++) {
        CHECK(f->Seq[i] != UCOP_BREAK);
    }
}

/* A line state held back, and a newer one asked at interrupt time while
   the first is being handed over: both reach the core, the newer last. */
static void TestOwedDuringCall(RDCUSR_VX_PORT *p)
{
    FAKE *f = &g_core[0];
    int i, ops0;

    for (i = 0; i < RDCUSR_VX_OPS; i++) {
        CHECK(Fn(p)->EscapeFunction(p, (i & 1) ? RDCUSR_VX_SETDTR : RDCUSR_VX_CLRDTR, 0, NULL) == 1);
    }
    CHECK(Fn(p)->EscapeFunction(p, RDCUSR_VX_CLRRTS, 0, NULL) == 1);
    ops0 = f->Ops;
    g_hookPort = p;
    g_hookAt = ops0 + RDCUSR_VX_OPS;    /* the held-back state's call */
    g_controlHook = RtsDuringCall;
    RunEvents();
    CHECK(g_controlHook == NULL);
    CHECK(f->Ops == ops0 + RDCUSR_VX_OPS + 2);
    if (f->Ops == ops0 + RDCUSR_VX_OPS + 2) {
        CHECK(f->Op[ops0 + RDCUSR_VX_OPS].Value == 1 && f->Op[ops0 + RDCUSR_VX_OPS + 1].Value == 3);
    }
    g_controlHook = NULL;
    /* a line change asked at interrupt time where another one's call
       turns interrupts back on: queued after it, not ahead */
    CHECK(Fn(p)->EscapeFunction(p, RDCUSR_VX_CLRRTS, 0, NULL) == 1);
    RunEvents();
    ops0 = f->Ops;
    g_restoreLeft = 1;
    g_restoreHook = RtsOnRestore;
    CHECK(Fn(p)->EscapeFunction(p, RDCUSR_VX_CLRDTR, 0, NULL) == 1);
    CHECK(g_restoreHook == NULL);
    g_restoreHook = NULL;
    RunEvents();
    CHECK(f->Ops == ops0 + 2);
    if (f->Ops == ops0 + 2) {
        CHECK(f->Op[ops0].Value == 0 && f->Op[ops0 + 1].Value == 2);
    }
}

static void TestFlowOrder(RDCUSR_VX_PORT *p)
{
    FAKE *f = &g_core[0];
    AC_DCB d, saved;
    AC_U8 xon = 0x11, xoff = 0x13;

    CHECK(Fn(p)->GetCommState(p, &saved) == 1);
    d = saved;
    d.BitMask |= AC_fOutX;
    CHECK(Fn(p)->SetCommState(p, &d, AC_mBitMask) == 1);
    RunEvents();
    g_pauseFlow = UCK_TX_HOLD;
    g_flowReply = xon;
    CHECK(Fn(p)->EscapeFunction(p, RDCUSR_VX_SETXOFF, 0, NULL) == 1);
    CHECK(g_pauseFlow == 0 && g_flowBefore != 0 && !(f->Kicks & UCK_TX_HOLD));
    g_flowBefore = 0;
    CHECK(f->Filter(f->Cb.Context, 1, &xoff, 1) == 0);
    g_pauseFlow = UCK_TX_RESUME;
    g_flowReply = xoff;
    CHECK(Fn(p)->EscapeFunction(p, RDCUSR_VX_SETXON, 0, NULL) == 1);
    CHECK(g_pauseFlow == 0 && g_flowBefore != 0 && (f->Kicks & UCK_TX_HOLD));
    g_flowBefore = 0;
    CHECK(Fn(p)->EscapeFunction(p, RDCUSR_VX_SETXON, 0, NULL) == 1);
    CHECK(Fn(p)->SetCommState(p, &saved, AC_mBitMask) == 1);
    RunEvents();
}

static void TestData(RDCUSR_VX_PORT *p)
{
    FAKE *f = &g_core[0];
    AC_U32 got = 0, events = 0;
    AC_U8 buf[64];
    RDCUSR_VX_COMSTAT cs;
    unsigned long n;

    CHECK(Fn(p)->Setup(p, NULL, 0, NULL, 0) == 1);
    RunEvents();
    CHECK((f->Kicks & (UCK_PURGE_RX | UCK_RX)) == (UCK_PURGE_RX | UCK_RX));
    CHECK(Fn(p)->SetEventMask(p, AC_EV_RXCHAR | AC_EV_TXEMPTY | AC_EV_RLSD | AC_EV_ERR, NULL) == 1);
    CHECK(Fn(p)->EnableNotification(p, Notify, 0x77) == 1);
    CHECK(Fn(p)->SetReadCallBack(p, 3, Notify, 0x77) == 1);
    RunEvents();
    /* received bytes into VCOMM's queue, the event raised */
    n = f->Cb.RxData(f->Cb.Context, 1, (const unsigned char *)"hello", 5);
    CHECK(n == 5 && Pd(p)->QInCount == 5 && (g_lastEvent & AC_EV_RXCHAR) && g_rxNotes == 1);
    CHECK(Pd(p)->dwLastReceiveTime == g_now);
    CHECK(Fn(p)->GetQueueStatus(p, &cs) == 1 && cs.cbInque == 5);
    CHECK(Fn(p)->Read(p, buf, sizeof(buf), &got) == 1 && got == 5 && memcmp(buf, "hello", 5) == 0);
    CHECK(Fn(p)->GetEventMask(p, AC_EV_RXCHAR, &events) == 1 && events == AC_EV_RXCHAR);
    CHECK(Fn(p)->GetEventMask(p, AC_EV_RXCHAR, &events) == 1 && events == 0);
    /* a write: kicked by the event, pulled by the core, empty at its end */
    f->Kicks = 0;
    CHECK(Fn(p)->Write(p, (AC_U8 *)"abc", 3, &got) == 1 && got == 3);
    CHECK(f->Kicks == 0);
    RunEvents();
    CHECK(f->Kicks & UCK_TX);
    n = f->Cb.TxPull(f->Cb.Context, 2, buf, sizeof(buf));
    CHECK(n == 3 && memcmp(buf, "abc", 3) == 0 && Pd(p)->QOutCount == 0);
    g_lastEvent = 0;
    f->Cb.TxDone(f->Cb.Context, 2, 3, 0);
    CHECK(!(g_lastEvent & AC_EV_TXEMPTY));     /* an OUT still in flight */
    f->Cb.TxDone(f->Cb.Context, 2, 3, 1);
    CHECK(g_lastEvent & AC_EV_TXEMPTY);
    /* the immediate character */
    CHECK(Fn(p)->TransmitChar(p, 'Z') == 1);
    CHECK(Fn(p)->TransmitChar(p, 'Y') == 0 && Pd(p)->dwLastError == (AC_U32)RDCUSR_VX_IE_TRANSMITCHARFAILED);
    n = f->Cb.TxPull(f->Cb.Context, 3, buf, sizeof(buf));
    CHECK(n == 1 && buf[0] == 'Z');
    /* a peek */
    (void)f->Cb.RxData(f->Cb.Context, 4, (const unsigned char *)"q", 1);
    n = 0;
    CHECK(Fn(p)->EscapeFunction(p, RDCUSR_VX_PEEKCHAR, 0, &n) == 1 && n == 'q');
    CHECK(Fn(p)->Purge(p, 1) == 1 && Pd(p)->QInCount == 0);
    n = 0;
    CHECK(Fn(p)->EscapeFunction(p, RDCUSR_VX_PEEKCHAR, 0, &n) == 0 && Pd(p)->dwLastError == (AC_U32)RDCUSR_VX_IE_DEFAULT);
    RunEvents();
    CHECK(f->Kicks & UCK_PURGE_RX);
}

/* The read notification replaced or turned off at interrupt time, at
   each of the three points of a receive where interrupts come back on
   (after the bytes are put, after the event is raised, after the
   notification is taken): each call made has the function and reference
   data set together; once it is off, a call is made only with the pair
   taken before. */
static void TestNotifyChanged(RDCUSR_VX_PORT *p)
{
    FAKE *f = &g_core[0];
    AC_U8 buf[64];
    AC_U32 got = 0;
    unsigned long rx0, other0;
    int k, off;

    for (off = 0; off < 2; off++) {
        for (k = 1; k <= 3; k++) {
            CHECK(Fn(p)->SetReadCallBack(p, 1, Notify, 0x77) == 1);
            RunEvents();
            rx0 = g_rxNotes;
            other0 = g_otherNotes;
            g_hookPort = p;
            g_hookOff = off;
            g_restoreLeft = k;
            g_restoreHook = ReadChanged;
            CHECK(f->Cb.RxData(f->Cb.Context, 1, (const unsigned char *)"ab", 2) == 2);
            /* the hook ran: one call, the old pair or the new */
            CHECK(g_restoreHook == NULL);
            CHECK((g_rxNotes - rx0) + (g_otherNotes - other0) <= 1);
            CHECK(!off || g_otherNotes == other0);
            CHECK(off || (g_rxNotes - rx0) + (g_otherNotes - other0) == 1);
            g_restoreHook = NULL;
            CHECK(Fn(p)->Read(p, buf, sizeof(buf), &got) == 1 && got == 2);
            RunEvents();
        }
    }
    /* off: a receive notifies nobody */
    CHECK(Fn(p)->SetReadCallBack(p, RDCUSR_VX_NOTIFY_OFF, NULL, 0) == 1);
    RunEvents();
    rx0 = g_rxNotes;
    other0 = g_otherNotes;
    CHECK(f->Cb.RxData(f->Cb.Context, 1, (const unsigned char *)"ab", 2) == 2);
    CHECK(g_rxNotes == rx0 && g_otherNotes == other0);
    CHECK(Fn(p)->Read(p, buf, sizeof(buf), &got) == 1 && got == 2);
    /* back to the notification TestData set */
    CHECK(Fn(p)->SetReadCallBack(p, 3, Notify, 0x77) == 1);
    RunEvents();
}

static void TestStall(RDCUSR_VX_PORT *p)
{
    FAKE *f = &g_core[0];
    AC_U8 big[256], buf[256];
    AC_U32 got = 0, n;

    /* a small client queue: what does not fit stays with the core, and a
       read that makes room kicks UCK_RX */
    static AC_U8 q[8];
    static AC_U8 tq[RDCUSR_VX_TX_MIN];
    CHECK(Fn(p)->Setup(p, q, sizeof(q), tq, sizeof(tq)) == 1);
    RunEvents();
    memset(big, 'x', sizeof(big));
    n = f->Cb.RxData(f->Cb.Context, 5, big, 20);
    CHECK(n == 8);
    f->Kicks = 0;
    CHECK(Fn(p)->Read(p, buf, sizeof(buf), &got) == 1 && got == 8);
    RunEvents();
    CHECK(f->Kicks & UCK_RX);
    /* back to the side's own queues */
    CHECK(Fn(p)->Setup(p, NULL, 0, NULL, 0) == 1);
    RunEvents();
    CHECK(Pd(p)->QInSize == RDCUSR_VX_RX_DEFAULT);
}

static void TestCts(void)
{
    RDCUSR_VX_PORT *p;
    FAKE *f = &g_core[1];
    AC_DCB d;
    AC_U8 buf[16];
    AC_U32 got;
    unsigned long err;

    /* a chip with RTS/CTS flow that reports CTS soon after open: held
       until it has, with fOutXCTSFlow */
    p = Open("COM4", &err);
    CHECK(p != NULL);
    /* a chip's data waits behind the operations not yet handed over, and
       is kicked once they are */
    CHECK(Fn(p)->EscapeFunction(p, RDCUSR_VX_CLRDTR, 0, NULL) == 1);
    CHECK(Fn(p)->Write(p, (AC_U8 *)"ww", 2, &got) == 1 && got == 2);
    CHECK(f->Cb.TxPull(f->Cb.Context, 1, buf, sizeof(buf)) == 0);
    f->Kicks = 0;
    RunEvents();
    CHECK(f->Kicks & UCK_TX);
    CHECK(f->Cb.TxPull(f->Cb.Context, 1, buf, sizeof(buf)) == 2);
    /* only a held-back line state before the data, the core's queue full
       at it, and a pull refused during the retried call: kicked once it
       is handed over */
    {
        int i, ops0 = f->Ops;
        for (i = 0; i < RDCUSR_VX_OPS; i++) {
            CHECK(Fn(p)->EscapeFunction(p, (i & 1) ? RDCUSR_VX_SETDTR : RDCUSR_VX_CLRDTR, 0, NULL) == 1);
        }
        CHECK(Fn(p)->EscapeFunction(p, RDCUSR_VX_CLRRTS, 0, NULL) == 1);
        CHECK(Fn(p)->Write(p, (AC_U8 *)"qq", 2, &got) == 1 && got == 2);
        f->FullAt = ops0 + RDCUSR_VX_OPS + 1;
        RunEvents();
        CHECK(f->Ops == ops0 + RDCUSR_VX_OPS);
        CHECK(f->Cb.TxPull(f->Cb.Context, 1, buf, sizeof(buf)) == 0);
        g_hookAt = ops0 + RDCUSR_VX_OPS;
        g_controlHook = PullDuringCall;
        g_pulledDuring = 99;
        f->Kicks = 0;
        CHECK(RunTimeouts() == 1);
        RunEvents();
        CHECK(g_controlHook == NULL && g_pulledDuring == 0);
        g_controlHook = NULL;
        CHECK(f->Ops == ops0 + RDCUSR_VX_OPS + 1);
        CHECK(f->Kicks & UCK_TX);
        CHECK(f->Cb.TxPull(f->Cb.Context, 1, buf, sizeof(buf)) == 2);
    }
    memset(&d, 0, sizeof(d));
    d.BitMask = AC_fBinary | AC_fOutXCTSFlow | AC_fDtrEnable | AC_fRTSEnable;
    CHECK(Fn(p)->SetCommState(p, &d, AC_mBitMask) == 1);
    CHECK(Fn(p)->Write(p, (AC_U8 *)"zz", 2, &got) == 1 && got == 2);
    CHECK(f->Cb.TxPull(f->Cb.Context, 1, buf, sizeof(buf)) == 0);
    RunEvents();
    CHECK(f->Cb.TxPull(f->Cb.Context, 1, buf, sizeof(buf)) == 0);   /* CTS not reported */
    f->Kicks = 0;
    f->Cb.SerialState(f->Cb.Context, 2, AC_SS_DSR | AC_SS_DCD);
    RunEvents();
    CHECK(f->Kicks & UCK_TX);
    CHECK(f->Cb.TxPull(f->Cb.Context, 3, buf, sizeof(buf)) == 2);
    /* CTS off: held again */
    CHECK(Fn(p)->Write(p, (AC_U8 *)"y", 1, &got) == 1);
    f->Cb.SerialState(f->Cb.Context, 4, AC_SS_NOCTS);
    CHECK(f->Cb.TxPull(f->Cb.Context, 4, buf, sizeof(buf)) == 0);
    {
        RDCUSR_VX_COMSTAT cs;
        CHECK(Fn(p)->GetQueueStatus(p, &cs) == 1 && (cs.BitMask & AC_fCtsHold) && cs.cbOutque == 1);
    }
    CHECK(Fn(p)->Close(p) == 1);
    CHECK(f->Closes == 1 && f->CloseRun == RDCUSR_RUN_NONE);
}

static void TestProps(RDCUSR_VX_PORT *p)
{
    RDCUSR_VX_COMMPROP cp;
    AC_U32 e = 9, ms = 0, maxCom = 0;
    AC_U8 *shadow = &g_stubShared[0x3000];
    AC_U8 *systemShadow = g_stubImage;
    AC_U8 *shadowAddress = (AC_U8 *)(AC_UPTR)(STUB_SHARED_BASE + 0x3000);

    CHECK(Fn(p)->EscapeFunction(p, 7, 0, NULL) == 1);
    CHECK(Fn(p)->EscapeFunction(p, 9, 0, &maxCom) == 1 && maxCom == 11);
    CHECK(Fn(p)->SetEventMask(p, AC_EV_CTS, NULL) == 1);
    *shadow = 0xFF;
    CHECK(Fn(p)->SetModemStatusShadow(p, shadowAddress) == 1);
    CHECK(*shadow == Pd(p)->bMSRShadow && *shadow != 0xFF);
    CHECK(Pd(p)->dwClientEventMask == AC_EV_CTS);
    g_core[0].Cb.SerialState(g_core[0].Cb.Context, 1, AC_SS_DSR);
    CHECK(*shadow == Pd(p)->bMSRShadow && (*shadow & AC_MSR_DSR));

    CHECK(Fn(p)->SetModemStatusShadow(p, NULL) == 1);
    CHECK(Pd(p)->dwClientEventMask == AC_EV_CTS);
    *shadow = 0xFF;
    g_core[0].Cb.SerialState(g_core[0].Cb.Context, 2, AC_SS_DCD);
    CHECK(*shadow == 0xFF && (Pd(p)->bMSRShadow & AC_MSR_DCD));

    CHECK(Fn(p)->SetModemStatusShadow(p, shadowAddress) == 1);
    g_stubAbsentPage = (STUB_SHARED_BASE + 0x3000) >> 12;
    *shadow = 0xFF;
    CHECK(Fn(p)->SetModemStatusShadow(p, shadowAddress) == 1);
    CHECK(Pd(p)->dwClientEventMask == AC_EV_CTS && *shadow == 0xFF);
    g_core[0].Cb.SerialState(g_core[0].Cb.Context, 3, AC_SS_DSR);
    CHECK(*shadow == 0xFF && (Pd(p)->bMSRShadow & AC_MSR_DSR));
    g_stubAbsentPage = 0;

    *systemShadow = 0xFF;
    CHECK(Fn(p)->SetModemStatusShadow(p, (AC_U8 *)(AC_UPTR)STUB_BASE) == 1);
    g_core[0].Cb.SerialState(g_core[0].Cb.Context, 4, AC_SS_DCD);
    CHECK(*systemShadow == 0xFF && (Pd(p)->bMSRShadow & AC_MSR_DCD));

    g_stubBelowShared = 0xFF;
    CHECK(Fn(p)->SetModemStatusShadow(p, (AC_U8 *)(AC_UPTR)(STUB_SHARED_BASE - 1)) == 1);
    g_core[0].Cb.SerialState(g_core[0].Cb.Context, 5, AC_SS_DSR);
    CHECK(g_stubBelowShared == 0xFF && (Pd(p)->bMSRShadow & AC_MSR_DSR));
    CHECK(Pd(p)->dwClientEventMask == AC_EV_CTS);

    CHECK(Fn(p)->GetProperties(p, &cp) == 1);
    CHECK(cp.wPacketLength == sizeof(cp) && cp.dwServiceMask == RDCUSR_VX_SP_SERIALCOMM);
    /* 300 to 115200: BAUD_300 (bit 4) to BAUD_56K (bit 15), not 128K */
    CHECK((cp.dwSettableBaud & 0x10) && (cp.dwSettableBaud & 0x8000) && !(cp.dwSettableBaud & 0x10000) &&
          !(cp.dwSettableBaud & 0x8) && (cp.dwSettableBaud & RDCUSR_VX_BAUD_USER));
    CHECK((cp.dwSettableBaud & 0x60000UL) == 0x60000UL);
    CHECK(cp.wSettableData == (RDCUSR_VX_DATABITS_7 | RDCUSR_VX_DATABITS_8));
    CHECK(cp.wSettableStopParity == (RDCUSR_VX_STOPBITS_10 | RDCUSR_VX_STOPBITS_20 | RDCUSR_VX_PARITY_NONE |
                                     RDCUSR_VX_PARITY_ODD | RDCUSR_VX_PARITY_EVEN));
    CHECK(cp.dwCurrentRxQueue == Pd(p)->QInSize && cp.dwCurrentTxQueue == Pd(p)->QOutSize);
    CHECK(Fn(p)->GetModemStatus(p, &ms) == 1 && (ms & AC_MS_CTS_ON));
    Pd(p)->dwLastError = (AC_U32)RDCUSR_VX_IE_BAUDRATE;
    CHECK(Fn(p)->GetError(p, &e) == 1 && e == 87);
    Pd(p)->dwLastError = (AC_U32)RDCUSR_VX_IE_EXTINVALID;
    CHECK(Fn(p)->GetError(p, &e) == 1 && e == 1);
    Pd(p)->dwLastError = (AC_U32)RDCUSR_VX_IE_HARDWARE;
    CHECK(Fn(p)->GetError(p, &e) == 1 && e == 31);
    Pd(p)->dwLastError = 0;
    CHECK(Fn(p)->GetError(p, &e) == 1 && e == 0);
    CHECK(Fn(p)->DeviceIOCtl(p) == 0 && Pd(p)->dwLastError == (AC_U32)RDCUSR_VX_IE_INVALIDSERVICE);
    {
        AC_U32 errs = 9;
        Pd(p)->dwCommError = AC_CE_FRAME;
        CHECK(Fn(p)->ClearError(p, NULL, &errs) == 1 && errs == AC_CE_FRAME && Pd(p)->dwCommError == 0);
    }
}

static void TestCloseFlush(RDCUSR_VX_PORT *p)
{
    FAKE *f = &g_core[0];
    int ops0 = f->Ops, frees0 = g_frees;
    RDCUSR_VX_PORT *q;
    unsigned long err;
    AC_DCB d;

    AC_U8 shadowBeforeClose;

    CHECK(Fn(p)->SetModemStatusShadow(p, (AC_U8 *)(AC_UPTR)STUB_SHARED_BASE) == 1);
    shadowBeforeClose = g_stubShared[0];
    /* what the side's queue holds goes first, with the close's places */
    CHECK(Fn(p)->EscapeFunction(p, RDCUSR_VX_SETBREAK, 0, NULL) == 1);
    memset(&d, 0, sizeof(d));
    d.BaudRate = 1200;
    CHECK(Fn(p)->SetCommState(p, &d, AC_mBaudRate) == 1);
    CHECK(Pending() == 1);
    g_checkShadowOnClose = p;
    CHECK(Fn(p)->Close(p) == 1);
    g_checkShadowOnClose = NULL;
    CHECK(g_stubShared[0] == shadowBeforeClose);
    CHECK(g_evCancels >= 1 && Pending() == 0);
    CHECK(f->Ops == ops0 + 1 && f->Op[ops0].Op == (UCOP_BREAK | UCOP_F_CLOSING));
    CHECK(f->LastDcb.BaudRate == 1200);
    CHECK(f->Closes == 1 && f->CloseRun == RDCUSR_RUN_NONE && f->Open == 0);
    CHECK(g_frees == frees0 + 3);
    /* the name opens again */
    q = Open("COM3", &err);
    CHECK(q != NULL && f->Opens == 2);
    CHECK(Fn(q)->Close(q) == 1 && f->Closes == 2);
}

/* A deferred session is still owned by the core, but VCOMM has closed it.
   None of its callbacks may use the client's queues or notify it. */
static void CallbacksAfterClose(FAKE *f, RDCUSR_VX_PORT *p)
{
    AC_U8 b[4];
    unsigned long rx = g_rxNotes, tx = g_txNotes, ev = g_notified;
    RDCUSR_VX_PD before = *Pd(p);

    CHECK(f->Cb.RxData(f->Cb.Context, 1, (const unsigned char *)"ab", 2) == 0);
    CHECK(f->Cb.TxPull(f->Cb.Context, 1, b, sizeof(b)) == 0);
    f->Cb.TxDone(f->Cb.Context, 1, 1, 1);
    f->Cb.SerialState(f->Cb.Context, 1, 0);
    f->Cb.Gone(f->Cb.Context, 1);
    CHECK(g_rxNotes == rx && g_txNotes == tx && g_notified == ev);
    CHECK(memcmp(&before, Pd(p), sizeof(before)) == 0);
    CHECK(Pending() == 0);
}

static void GoneBeforeTransmitLock(void)
{
    FAKE *f = &g_core[1];
    f->Cb.Gone(f->Cb.Context, 7);
}

static void TestGoneBeforeTransmit(void)
{
    RDCUSR_VX_PORT *p;
    unsigned long err;
    AC_U32 written = 9;

    p = Open("COM4", &err);
    CHECK(p != NULL);
    g_beforeIrqOff = GoneBeforeTransmitLock;
    CHECK(Fn(p)->TransmitChar(p, 'c') == 0 &&
          Pd(p)->dwLastError == (AC_U32)RDCUSR_VX_IE_HARDWARE);
    CHECK(Fn(p)->Close(p) == 1);

    p = Open("COM4", &err);
    CHECK(p != NULL);
    g_beforeIrqOff = GoneBeforeTransmitLock;
    CHECK(Fn(p)->Write(p, (AC_U8 *)"b", 1, &written) == 0 && written == 0 &&
          Pd(p)->dwLastError == (AC_U32)RDCUSR_VX_IE_HARDWARE);
    CHECK(Pd(p)->QOutCount == 0);
    CHECK(Fn(p)->Close(p) == 1);
}

static void TestGoneAndLeaving(void)
{
    FAKE *f = &g_core[1];
    RDCUSR_VX_PORT *p;
    unsigned long err;
    AC_U32 got = 9;
    AC_U8 rb[4];
    int adds0, calls0, closes0 = f->Closes;
    unsigned long notes0, tx0;
    RDCUSR_PORT_INFO i2;

    p = Open("COM4", &err);
    CHECK(p != NULL);
    CHECK(Fn(p)->SetEventMask(p, AC_EV_RLSD | AC_EV_ERR, NULL) == 1);
    CHECK(Fn(p)->EnableNotification(p, Notify, 0x77) == 1);
    /* a read waiting for three bytes, two of them come (question 1250) */
    CHECK(Fn(p)->SetReadCallBack(p, 3, Notify, 0x77) == 1);
    RunEvents();
    notes0 = g_rxNotes;
    CHECK(f->Cb.RxData(f->Cb.Context, 1, (const unsigned char *)"xy", 2) == 2);
    CHECK(Pd(p)->QInCount == 2 && g_rxNotes == notes0);
    RunEvents();
    CHECK(Fn(p)->Write(p, (AC_U8 *)"a", 1, &got) == 1);
    CHECK(Pending() == 1);
    CHECK(Fn(p)->SetWriteCallBack(p, 1, Notify, 0x77) == 1);
    tx0 = g_txNotes;
    /* the port leaves: no entry admitted, the event does nothing */
    g_shut[1] = 1;
    RdcuSrVpLeaving(&f->Handle);
    calls0 = (int)f->KickCalls;
    RunEvents();
    CHECK((int)f->KickCalls == calls0);
    CHECK(Open("COM4", &err) == NULL && err == (unsigned long)RDCUSR_VX_IE_OPEN);
    /* the core's Gone during the detach */
    g_lastEvent = 0;
    f->Cb.Gone(f->Cb.Context, 7);
    CHECK(g_lastEvent == (AC_EV_RLSD | AC_EV_ERR));     /* DSR not in the mask */
    CHECK(Pd(p)->QOutCount == 0 && (Pd(p)->dwCommError & 0x0100UL));
    CHECK(g_txNotes == tx0 + 1);
    /* the waiting read woken below its trigger; what is left is read, then
       the read fails */
    CHECK(g_rxNotes == notes0 + 1);
    got = 9;
    CHECK(Fn(p)->Read(p, rb, 1, &got) == 1 && got == 1 && rb[0] == 'x');
    CHECK(Fn(p)->Read(p, rb, sizeof(rb), &got) == 1 && got == 1 && rb[0] == 'y');
    got = 9;
    CHECK(Fn(p)->Read(p, rb, sizeof(rb), &got) == 0 && got == 0 &&
          Pd(p)->dwLastError == (AC_U32)RDCUSR_VX_IE_HARDWARE);
    CHECK(Fn(p)->Write(p, (AC_U8 *)"b", 1, &got) == 0 && got == 0 &&
          Pd(p)->dwLastError == (AC_U32)RDCUSR_VX_IE_HARDWARE);
    CHECK(Fn(p)->TransmitChar(p, 'c') == 0);
    CHECK(Pending() == 0);
    /* the program's close returns without sleeping or a core entry */
    g_leftAfter = 3;
    g_sleepHook = LeftOnSleep;
    g_sleeps = 0;
    CHECK(Fn(p)->Close(p) == 1);
    g_sleepHook = NULL;
    CHECK(g_sleeps == 0 && g_leftAfter == 3 && f->Closes == closes0);
    CHECK(Open("COM4", &err) == NULL && err == (unsigned long)RDCUSR_VX_IE_OPEN);
    CallbacksAfterClose(f, p);
    calls0 = g_frees;
    g_shut[1] = 0;
    RdcuSrVpLeft(&f->Handle);
    CHECK(f->Closes == closes0 + 1 && f->CloseRun == RDCUSR_RUN_NONE && !f->Open);
    CHECK(g_frees == calls0 + 3);
    /* no use of p after Left, which owns its free */
    /* the name stays; with no port behind it an open is refused */
    CHECK(Open("COM4", &err) == NULL && err == (unsigned long)RDCUSR_VX_IE_HARDWARE);
    /* The next device can use the number again. Arrival does not add it. */
    adds0 = g_adds;
    i2 = Info(2, UCIF_CAP_LINE);
    CHECK(Arrive(&i2, 3) == 4);
    CHECK(g_adds == adds0);
    p = Open("COM4", &err);
    CHECK(p != NULL && g_core[2].Opens == 1);
    CHECK(Fn(p)->Close(p) == 1 && g_core[2].Closes == 1);
    /* a third port: a new name */
    i2 = Info(3, UCIF_CAP_LINE);
    CHECK(Arrive(&i2, 3) == 5);
    CHECK(g_adds == adds0);
}

static void TestLeftWhileOpen(void)
{
    FAKE *f = &g_core[3];
    RDCUSR_VX_PORT *p;
    unsigned long err;
    RDCUSR_PORT_INFO i3;
    int adds0 = g_adds;

    p = Open("COM5", &err);
    CHECK(p != NULL);
    /* a read waiting for one byte with the queue empty and a comm error
       standing (question 1250) */
    CHECK(Fn(p)->SetReadCallBack(p, 1, NotifyRead, 0x99) == 1);
    RunEvents();
    CHECK(Pd(p)->QInCount == 0);
    Pd(p)->dwCommError = 1;
    g_readPort = p;
    g_readNotes = 0;
    /* the port leaves and comes back while the program holds it: a new
       name, the held one not reused */
    RdcuSrVpLeaving(&f->Handle);
    /* the core's Gone: the notification comes with interrupts on, and the
       read made from inside it fails ahead of the comm error's success */
    f->Cb.Gone(f->Cb.Context, 7);
    CHECK(g_readNotes == 1 && g_readIrq == 0);
    CHECK(g_readOk == 0 && g_readGot == 0 && g_readErr == (unsigned long)RDCUSR_VX_IE_HARDWARE);
    Pd(p)->dwCommError = 0;
    RdcuSrVpLeft(&f->Handle);
    i3 = Info(3, UCIF_CAP_LINE);
    CHECK(Arrive(&i3, 3) == 6);
    CHECK(g_adds == adds0);
    /* the old session's close after Left: the core's close all the same */
    CHECK(Fn(p)->Close(p) == 1 && f->Closes == 1);
    (void)g_busyOnSleep;
    (void)BusyOnSleep;
}

static void TestCloseBeforeGone(void)
{
    FAKE *f = &g_core[2];
    RDCUSR_VX_PORT *p;
    unsigned long err;
    int closes = f->Closes, frees, evCancels = g_evCancels, toCancels = g_toCancels;

    p = Open("COM4", &err);
    CHECK(p != NULL);
    CHECK(Fn(p)->SetEventMask(p, 0xFFFFFFFFUL, NULL) == 1);
    CHECK(Fn(p)->EnableNotification(p, Notify, 0x77) == 1);
    CHECK(Fn(p)->SetReadCallBack(p, 1, Notify, 0x77) == 1);
    CHECK(Fn(p)->SetWriteCallBack(p, 1, Notify, 0x77) == 1);
    CHECK(Fn(p)->EscapeFunction(p, RDCUSR_VX_SETDTR, 0, NULL) == 1);
    f->FullAt = f->Ops + 1;
    RunEvents();
    CHECK(g_to[g_nto - 1] != 0);
    CHECK(Fn(p)->EscapeFunction(p, RDCUSR_VX_CLRDTR, 0, NULL) == 1);
    CHECK(Pending() == 1);
    g_shut[2] = 1;
    RdcuSrVpLeaving(&f->Handle);
    g_sleeps = 0;
    g_busyOnSleep = 0;
    g_sleepHook = BusyOnSleep;
    CHECK(Fn(p)->Close(p) == 1);
    g_sleepHook = NULL;
    CHECK(g_sleeps == 0 && g_busyOnSleep == 0 && f->Closes == closes);
    CHECK(g_evCancels == evCancels + 1 && g_toCancels == toCancels + 1);
    CHECK(g_to[g_nto - 1] == 0 && Pending() == 0);
    CallbacksAfterClose(f, p);
    CHECK(Open("COM4", &err) == NULL && err == (unsigned long)RDCUSR_VX_IE_OPEN);
    frees = g_frees;
    g_shut[2] = 0;
    RdcuSrVpLeft(&f->Handle);
    CHECK(f->Closes == closes + 1 && f->CloseRun == RDCUSR_RUN_NONE && !f->Open);
    CHECK(g_frees == frees + 3);
    CHECK(Open("COM4", &err) == NULL && err == (unsigned long)RDCUSR_VX_IE_HARDWARE);
}

/* An open while the port leaves: refused with nothing made. */
static void TestOpenWhileLeaving(void)
{
    unsigned long err;
    int allocs = g_allocs;

    g_shut[0] = 1;
    RdcuSrVpLeaving(&g_core[0].Handle);
    CHECK(Open("COM3", &err) == NULL && err == (unsigned long)RDCUSR_VX_IE_HARDWARE);
    CHECK(g_allocs == allocs);
    g_shut[0] = 0;
    RdcuSrVpLeft(&g_core[0].Handle);
    CHECK(Open("COM3", &err) == NULL && err == (unsigned long)RDCUSR_VX_IE_HARDWARE);
}

static RDCUSR_VX_ENTRY g_entry;
static AC_U32 g_entryBytes, g_entryKind, g_tag;
static int g_keyPresent, g_registryHandles, g_tagPresent;

AC_U32 RdcuPdRegOpen(AC_U32 root, const char *path)
{
    if (root != RDCUSR_VX_HKLM || !g_keyPresent ||
        strcmp(path, "Software\\Retro Driver Consortium\\RdcUsbSerial"))
        return 0;
    g_registryHandles++;
    return 1;
}

int RdcuPdRegQuery(AC_U32 key, const char *name, AC_U32 *kind, void *data, AC_U32 *bytes)
{
    CHECK(key == 1 && g_registryHandles > 0);
    if (g_tagPresent && !strcmp(name, RDCUSR_VX_BOOT_VALUE) && *bytes >= sizeof(g_tag)) {
        *(AC_U32 *)data = g_tag;
        *kind = RDCUSR_PD_DWORD;
        *bytes = sizeof(g_tag);
        return 1;
    }
    if (strcmp(name, RDCUSR_VX_ENTRY_VALUE) || !g_entryBytes)
        return 0;
    memcpy(data, &g_entry, g_entryBytes);
    *kind = g_entryKind;
    *bytes = g_entryBytes;
    return 1;
}

void RdcuPdRegClose(AC_U32 key)
{
    CHECK(key == 1 && g_registryHandles > 0);
    g_registryHandles--;
}

static RDCUSR_VX_WHY g_stubWhy;

void RdcuPdLogRefusal(const RDCUSR_VX_WHY *why)
{
    g_stubWhy = *why;
}

static unsigned int g_pageQueries, g_pagesAtRead;

AC_U8 *RdcuVpHostBytes(AC_U32 address)
{
    if (address >= STUB_SHARED_BASE && address - STUB_SHARED_BASE < sizeof(g_stubShared))
        return g_stubShared + (address - STUB_SHARED_BASE);
    if (address == STUB_SHARED_BASE - 1)
        return &g_stubBelowShared;
    CHECK(address >= STUB_BASE && address - STUB_BASE < sizeof(g_stubImage));
    g_pagesAtRead = g_pageQueries;
    return g_stubImage + (address - STUB_BASE);
}

static int RDCUSR_VXCC StubPage(unsigned long page)
{
    g_pageQueries++;
    return page >= (STUB_BASE >> 12) && page < (STUB_BASE >> 12) + 4 &&
           page != g_stubAbsentPage;
}

static void StubDword(AC_U32 address, AC_U32 value)
{
    unsigned int i;

    for (i = 0; i < 4; i++)
        g_stubImage[address - STUB_BASE + i] = (AC_U8)(value >> (8 * i));
}

static void RejectEntry(const RDCUSR_VX_ENTRY *entry, AC_U32 bytes, AC_U32 tag,
                        AC_U32 reason, AC_U32 a, AC_U32 b, AC_U32 c, unsigned int queries)
{
    RDCUSR_VX_WHY why;

    g_pageQueries = g_pagesAtRead = 0;
    CHECK(!RdcuVpCheckEntry(entry, bytes, tag, StubPage, &why));
    CHECK(why.Reason == reason);
    CHECK(why.A == a && why.B == b && why.C == c);
    CHECK(g_pageQueries == queries && g_pagesAtRead == 0);
}

static void TestStubEntry(void)
{
    const AC_U32 control = STUB_BASE + 0xff0, identity = STUB_BASE + 0x2ffc;
    RDCUSR_VX_ENTRY entry, bad;
    RDCUSR_VX_WHY why;

    g_tag = 123;
    StubDword(control + 28, 0x11443322UL);
    StubDword(identity, RDCUSR_VX_ENTRY_MAGIC);
    StubDword(identity + 4, control);
    StubDword(identity + 8, g_tag);
    CHECK(RdcuVpFormatEntry(&entry, control, identity, g_tag, StubPage, &why));
    CHECK(entry.Version == 3 && entry.Size == 56 && entry.CodeProbe[31] == 0x11);
    g_pageQueries = g_pagesAtRead = 0;
    CHECK(RdcuVpCheckEntry(&entry, sizeof(entry), g_tag, StubPage, &why));
    CHECK(why.Reason == 0 && g_pageQueries == 4 && g_pagesAtRead == 4);
    RejectEntry(&entry, sizeof(entry) - 1, g_tag, RDCUSR_VP_ENTRY_SIZE,
                0, sizeof(entry) - 1, sizeof(entry), 0);
    bad = entry;
    bad.Size--;
    RejectEntry(&bad, sizeof(bad), g_tag, RDCUSR_VP_ENTRY_SIZE,
                bad.Size, sizeof(bad), sizeof(bad), 0);
    bad = entry;
    bad.Magic = 0;
    RejectEntry(&bad, sizeof(bad), g_tag, RDCUSR_VP_MAGIC, 0, entry.Magic, 0, 0);
    bad = entry;
    bad.Version--;
    RejectEntry(&bad, sizeof(bad), g_tag, RDCUSR_VP_VERSION, bad.Version, entry.Version, 0, 0);
    bad = entry;
    bad.DriverControl = 0;
    RejectEntry(&bad, sizeof(bad), g_tag, RDCUSR_VP_CONTROL_RANGE, 0, 32, STUB_BASE, 0);
    bad.DriverControl = STUB_BASE - 1;
    RejectEntry(&bad, sizeof(bad), g_tag, RDCUSR_VP_CONTROL_RANGE, STUB_BASE - 1, 32, STUB_BASE, 0);
    bad.DriverControl = 0xffffffe1UL;
    RejectEntry(&bad, sizeof(bad), g_tag, RDCUSR_VP_CONTROL_RANGE, bad.DriverControl, 32, STUB_BASE, 0);
    bad.DriverControl = 0xffffffe0UL;
    RejectEntry(&bad, sizeof(bad), g_tag, RDCUSR_VP_PAGE, 0xfffffUL, bad.DriverControl, 32, 1);
    bad = entry;
    bad.IdentityAddress = 0;
    RejectEntry(&bad, sizeof(bad), g_tag, RDCUSR_VP_IDENTITY_RANGE, 0, 12, STUB_BASE, 0);
    bad.IdentityAddress = STUB_BASE - 1;
    RejectEntry(&bad, sizeof(bad), g_tag, RDCUSR_VP_IDENTITY_RANGE, STUB_BASE - 1, 12, STUB_BASE, 0);
    bad.IdentityAddress = 0xfffffff5UL;
    RejectEntry(&bad, sizeof(bad), g_tag, RDCUSR_VP_IDENTITY_RANGE, bad.IdentityAddress, 12, STUB_BASE, 0);
    g_stubAbsentPage = (control + 31) >> 12;
    RejectEntry(&entry, sizeof(entry), g_tag, RDCUSR_VP_PAGE, g_stubAbsentPage, control, 32, 2);
    g_stubAbsentPage = identity >> 12;
    RejectEntry(&entry, sizeof(entry), g_tag, RDCUSR_VP_PAGE, g_stubAbsentPage, identity, 12, 3);
    g_stubAbsentPage = (identity + 7) >> 12;
    RejectEntry(&entry, sizeof(entry), g_tag, RDCUSR_VP_PAGE, g_stubAbsentPage, identity, 12, 4);
    g_stubAbsentPage = 0;

    CHECK(RdcuPdLoadEntry() == 0);
    g_keyPresent = g_tagPresent = 1;
    CHECK(RdcuPdLoadEntry() == 0);
    g_entry = entry;
    g_entryKind = RDCUSR_PD_BINARY;
    g_entryBytes = sizeof(entry);
    CHECK(RdcuPdLoadEntry() == control);
    g_tagPresent = 0;
    CHECK(RdcuPdLoadEntry() == 0);
    g_tagPresent = 1;
    g_stubAbsentPage = control >> 12;
    g_pagesAtRead = 0;
    CHECK(RdcuPdLoadEntry() == 0 && g_stubWhy.Reason == RDCUSR_VP_PAGE);
    CHECK(g_pagesAtRead == 0);
    g_stubAbsentPage = 0;
    g_entryBytes--;
    CHECK(RdcuPdLoadEntry() == 0 && g_stubWhy.Reason == RDCUSR_VP_ENTRY_SIZE);
    g_entryBytes++;
    g_entryKind = RDCUSR_PD_DWORD;
    CHECK(RdcuPdLoadEntry() == 0);
    g_entryKind = RDCUSR_PD_BINARY;

    StubDword(identity, 0);
    CHECK(!RdcuVpFormatEntry(&bad, control, identity, g_tag, StubPage, &why));
    CHECK(why.Reason == RDCUSR_VP_IDENTITY_MAGIC);
    CHECK(RdcuPdLoadEntry() == 0 && g_stubWhy.Reason == RDCUSR_VP_IDENTITY_MAGIC);
    CHECK(g_stubWhy.A == 0 && g_stubWhy.B == entry.Magic && g_stubWhy.C == identity);
    StubDword(identity, entry.Magic);
    StubDword(identity + 4, control ^ 1);
    CHECK(RdcuPdLoadEntry() == 0 && g_stubWhy.Reason == RDCUSR_VP_IDENTITY_CONTROL);
    CHECK(g_stubWhy.A == (control ^ 1) && g_stubWhy.B == control && g_stubWhy.C == identity);
    StubDword(identity + 4, control);

    g_entry.CodeProbe[31] ^= 1;
    CHECK(RdcuPdLoadEntry() == 0 && g_stubWhy.Reason == RDCUSR_VP_CODE_PROBE);
    CHECK(g_stubWhy.A == 31 && g_stubWhy.B == 0x11 && g_stubWhy.C == 0x10);
    g_entry = entry;
    /* The same virtual address has been reused by a different image. */
    StubDword(control + 28, 0x22443322UL);
    CHECK(RdcuPdLoadEntry() == 0 && g_stubWhy.Reason == RDCUSR_VP_CODE_PROBE);
    StubDword(control + 28, 0x11443322UL);

    g_tag++;
    CHECK(RdcuPdLoadEntry() == 0 && g_stubWhy.Reason == RDCUSR_VP_TAG);
    CHECK(g_stubWhy.A == entry.BootTag && g_stubWhy.B == g_tag && g_stubWhy.C == 0);
    g_tag--;
    CHECK(RdcuPdLoadEntry() == control);
    /* Both registry values agree, but the loaded image holds a newer tag. */
    StubDword(identity + 8, g_tag + 1);
    CHECK(RdcuPdLoadEntry() == 0 && g_stubWhy.Reason == RDCUSR_VP_TAG);
    CHECK(g_stubWhy.A == g_tag && g_stubWhy.B == g_tag + 1 && g_stubWhy.C == identity);
    StubDword(identity + 8, g_tag);
    CHECK(RdcuPdLoadEntry() == control);
    CHECK(g_registryHandles == 0);
}

static void TestSiblingPorts(void)
{
    RDCUSR_PORT_INFO first = Info(2, UCIF_CAP_LINE);
    RDCUSR_PORT_INFO second = Info(3, UCIF_CAP_LINE);
    AC_PORT_CHOICE choice;
    RDCUSR_VX_PORT *a, *b;
    unsigned long err;
    AC_U8 before, *shadow = &g_stubShared[0x3000];
    AC_UPTR address = STUB_SHARED_BASE + 0x3000;

    memset(&choice, 0, sizeof(choice));
    choice.Minimum = 40;
    choice.Kept = 42;
    first.Interface = second.Interface = 7;
    second.PortIndex = 1;
    CHECK(RdcuSrVpReserve(&first, &choice) == 42);
    CHECK(RdcuSrVpReserve(&second, &choice) == 40);
    RdcuSrVpChildStarted(first.Port);
    RdcuSrVpChildStarted(second.Port);
    a = Open("COM42", &err);
    b = Open("COM40", &err);
    CHECK(a != NULL && b != NULL);
    if (a && b) {
        CHECK(Fn(a)->SetModemStatusShadow(a, (AC_U8 *)address) == 1);
        CHECK(Fn(b)->SetModemStatusShadow(b, (AC_U8 *)(address + 1)) == 1);
        g_core[2].Cb.SerialState(g_core[2].Cb.Context, 1, AC_SS_DSR);
        CHECK((shadow[0] & AC_MSR_DSR) != 0 && (shadow[1] & AC_MSR_DSR) == 0);
        before = shadow[0];
        CHECK(!RdcuSrVpQueryPnp(first.Port, 0, 1));
        CHECK(Fn(a)->Close(a) == 1);
        a = NULL;
        RdcuSrVpChildStopped(first.Port, 1);
        CHECK(Open("COM42", &err) == NULL);
        g_core[3].Cb.SerialState(g_core[3].Cb.Context, 1, AC_SS_DCD);
        CHECK(shadow[0] == before && (shadow[1] & AC_MSR_DCD) != 0);
    }
    if (a)
        CHECK(Fn(a)->Close(a) == 1);
    if (b)
        CHECK(Fn(b)->Close(b) == 1);
    RdcuSrVpLeft(first.Port);
    RdcuSrVpLeft(second.Port);
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcusrvtBody)
{
    RDCUSR_VX_PORT *p = NULL;
    int i;

    for (i = 0; i < NFAKE; i++) {
        g_core[i].Handle.Index = i;
    }
    TestDecide();
    TestStubEntry();
    TestArrive();
    TestOpen(&p);
    if (p != NULL) {
        TestSettings(p);
        TestLinesInOrder(p);
        TestFullQueue(p);
        TestOwedDuringCall(p);
        TestFlowOrder(p);
        TestData(p);
        TestNotifyChanged(p);
        TestStall(p);
        TestProps(p);
        TestCloseFlush(p);
    }
    TestCts();
    TestGoneBeforeTransmit();
    TestGoneAndLeaving();
    TestLeftWhileOpen();
    TestCloseBeforeGone();
    TestOpenWhileLeaving();
    TestSiblingPorts();
    CHECK(g_violations == 0);
    CHECK(g_irq == 0);
    CHECK(g_allocs == g_frees);
    printf("rdcusrvt: %d checks, %d failures\n", g_checks, g_fail);
    return g_fail != 0;
}
