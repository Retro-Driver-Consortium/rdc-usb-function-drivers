/*
 * rdcusrth.c - the serial core's hook (src\class\serial\rdcusrmd.h, rdcusrch.c;
 * design record 0013, sections 3 and 15), read with modules of the test's own:
 * one with every member, one with only the members that may not be 0. The same
 * file built with RDCUSRTH_NONE has an empty list, the binary that serves
 * CDC-ACM alone; neither build links a bridge's module. Built with
 * RDCUSRTH_FTDI its list is the FTDI module, linked: its framing's room. Beside the hook, what
 * the arrived vectors do not read: a queue at pointer width, and a refused
 * setting among others leaving all as they were.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "rdcusrmd.h"

static int g_fail, g_checks;

#define CHECK(c) do { g_checks++; if (!(c)) { g_fail++; \
    printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

#define FAM_FULL 200
#define FAM_BARE 201

static void MakeDev(AC_U8 d[18], AC_U16 vid, AC_U16 pid)
{
    memset(d, 0, 18);
    d[0] = 18; d[1] = 1;
    d[2] = 0x10; d[3] = 0x01;
    d[4] = 0xFF; d[7] = 64;
    d[8] = (AC_U8)vid; d[9] = (AC_U8)(vid >> 8);
    d[10] = (AC_U8)pid; d[11] = (AC_U8)(pid >> 8);
    d[12] = 0x34; d[13] = 0x12;
    d[16] = 3;
}

#if !defined(RDCUSRTH_NONE) && !defined(RDCUSRTH_FTDI)
#define RDCUSRTH_OWN

/* What the modules were called with. */
static int g_setup, g_step, g_rx, g_strip, g_notify;
static const AC_U8 *g_data;
static AC_U32 g_stepIn;

static const AC_ID g_FullIds[] = { { 0x1111, 0x0001, FAM_FULL }, { 0x1111, 0x0002, FAM_FULL }, { 0, 0, 0 } };
static const AC_ID g_BareIds[] = { { 0x2222, 0x0001, FAM_BARE }, { 0, 0, 0 } };

static void FullSetup(AC_CHIP *c)
{
    g_setup++;
    c->Part = 7;
    Limits(&c->Limits, 100, 1000, DB(8), SB_1, PAR_ALL);
}

static int AnyStep(AC_CHIP *c, AC_U32 op, AC_U32 value, const AC_U8 *data, AC_U32 *step, int ok,
                   const AC_U8 *in, AC_U32 inLen, AC_SETUP *s, AC_U16 *state)
{
    g_step++;
    g_data = data;
    g_stepIn = *step;
    if (*step == 0) {
        *step = 2;                  /* a module may skip steps */
        return Send(s, T_VENDOR_IF_OUT, 0x55, (AC_U16)op, (AC_U16)value, (AC_U16)c->Iface);
    }
    if (ok && inLen >= 1) {
        *state = in[0];
        return AC_STEP_DONE | AC_STEP_STATE;
    }
    return AC_STEP_DONE;
}

static AC_U32 FullRx(AC_CHIP *c, AC_U8 *buf, AC_U32 len, AC_U16 *states, int *nstates, int max)
{
    (void)c;
    (void)buf;
    g_rx++;
    if (max > 0) {
        states[0] = AC_SS_DSR;
        *nstates = 1;
    }
    return len - 1;
}

static AC_U32 FullStrip(const AC_CHIP *c, AC_U8 *buf, AC_U32 len)
{
    (void)c;
    (void)buf;
    g_strip++;
    return len - 2;
}

static int FullNotify(AC_CHIP *c, const AC_U8 *buf, AC_U32 len, AC_U32 *off, AC_U16 *state)
{
    (void)c;
    g_notify++;
    if (*off != 0)
        return 0;
    *off = len;
    *state = buf[0];
    return 1;
}

static AC_U32 FullCaps(const AC_CHIP *c) { return c->Part == 7 ? UCIF_CAP_FLOW : 0; }
static int FullResets(const AC_CHIP *c) { return c->Part == 7; }
static int FullBreak(const AC_CHIP *c) { return c->Iface != 1; }
static AC_U32 FullRate(const AC_CHIP *c, AC_U32 rate) { (void)c; return rate + 1; }

static void BareSetup(AC_CHIP *c)
{
    Limits(&c->Limits, 10, 20, DB(8), SB_1, PAR_ALL);
}

static const RDCUSR_MODULE g_Full = {
    FAM_FULL, 1, 1, 0, g_FullIds, FullSetup, AnyStep, FullRx, FullStrip, FullNotify,
    FullCaps, FullResets, FullBreak, FullRate, 0, 0, 0
};
static const RDCUSR_MODULE g_Bare = {
    FAM_BARE, 0, 0, 0, g_BareIds, BareSetup, AnyStep, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
};

const RDCUSR_MODULE *const RdcuSrModules[] = { &g_Full, &g_Bare, 0 };

/* A device with the interrupt endpoint in interface 0 and the bulk pair in 1. */
static const AC_U8 g_Hack[] = {
    9, 2, 9 + 9 + 7 + 9 + 7 + 7, 0, 2, 1, 0, 0x80, 50,
    9, 4, 0, 0, 1, 0xFF, 0, 0, 0,
    7, 5, 0x81, 3, 10, 0, 1,
    9, 4, 1, 0, 2, 0xFF, 0, 0, 0,
    7, 5, 0x02, 2, 64, 0, 0,
    7, 5, 0x83, 2, 64, 0, 0
};

static void TestModules(void)
{
    AC_CHIP c, b;
    AC_SETUP s;
    AC_FUNC f[2];
    AC_U8 d[18], buf[8];
    AC_U32 step, off;
    AC_U16 states[2], st = 0;
    int n, i;

    /* The look-up: each module's rows, each module, and neither. */
    CHECK(AcChipFamily(0x1111, 0x0001) == FAM_FULL && AcChipFamily(0x1111, 0x0002) == FAM_FULL);
    CHECK(AcChipFamily(0x2222, 0x0001) == FAM_BARE);
    CHECK(AcChipFamily(0x1111, 0x0003) == AC_FAM_CDC && AcChipFamily(0x2222, 0x0002) == AC_FAM_CDC);
    CHECK(AcChipFamily(0x0403, 0x6001) == AC_FAM_CDC);      /* no FTDI module here */
    CHECK(RdcuSrModule(FAM_FULL) == &g_Full && RdcuSrModule(FAM_BARE) == &g_Bare);
    CHECK(RdcuSrModule(AC_FAM_CDC) == 0 && RdcuSrModule(AC_FAM_FTDI) == 0);

    /* The common part is the core's, and done before the module's. */
    MakeDev(d, 0x1111, 0x0001);
    memset(&c, 0xCC, sizeof(c));
    AcChipSetup(&c, FAM_FULL, d, 5, 0);
    CHECK(g_setup == 1 && c.Family == FAM_FULL && c.Part == 7 && c.Iface == 5 && c.InMax == 64);
    CHECK(c.BcdUsb == 0x0110 && c.BcdDevice == 0x1234 && c.SerialIndex == 3 && c.MaxPacket0 == 64);
    CHECK(c.DevClass == 0xFF && c.FtData == 8 && c.Flags == (AC_CF_DTR | AC_CF_RTS));
    CHECK(c.Limits.MinBaud == 100 && c.Limits.MaxBaud == 1000 && c.Limits.Max56Baud == 0);
    CHECK(c.LastState == 0 && c.PlLine[0] == 0 && c.PlNext[6] == 0);
    AcChipSetup(&b, FAM_BARE, d, 1, 512);
    CHECK(b.Limits.MinBaud == 10 && b.Limits.MaxBaud == 20 && b.InMax == 512);

    /* The members that may be 0, given and not. */
    CHECK(AcChipPolls(&c) && !AcChipPolls(&b));
    CHECK(AcChipFlowCaps(&c) == UCIF_CAP_FLOW && AcChipFlowCaps(&b) == 0);
    CHECK(AcChipResetsPipes(&c) && !AcChipResetsPipes(&b));
    CHECK(AcChipBreak(&c) && AcChipBreak(&b));
    c.Iface = 1;
    CHECK(!AcChipBreak(&c));
    c.Iface = 5;
    /* A rate is brought within the limits first, then is the module's. */
    CHECK(AcChipRate(&c, 1) == 101 && AcChipRate(&c, 500) == 501 && AcChipRate(&c, 5000) == 1001);
    CHECK(AcChipRate(&b, 1) == 10 && AcChipRate(&b, 15) == 15 && AcChipRate(&b, 50) == 20);

    /* The ports: the interrupt endpoint of the first interface by the flag. */
    n = AcChipFindPorts(FAM_FULL, 0, g_Hack, sizeof(g_Hack), f, 2);
    CHECK(n == 1 && f[0].CommIf == 1 && f[0].NotifyEp == 0x81);
    n = AcChipFindPorts(FAM_BARE, 0, g_Hack, sizeof(g_Hack), f, 2);
    CHECK(n == 1 && f[0].CommIf == 1 && f[0].NotifyEp == 0);
    n = AcChipFindPorts(AC_FAM_CDC, 0, g_Hack, sizeof(g_Hack), f, 2);
    CHECK(n == 1 && f[0].NotifyEp == 0);

    /* A step: the module's, its data never 0, its step and state its own. */
    step = 0;
    CHECK(AcChipStep(&c, UCOP_CONTROL, 3, 0, &step, 0, 0, 0, &s, &st) == AC_STEP_SEND && step == 2);
    CHECK(g_step == 1 && g_data != 0 && s.Request == 0x55 && s.Value == UCOP_CONTROL && s.Index == 3);
    CHECK(s.Type == T_VENDOR_IF_OUT && s.Length == 5);
    for (i = 0; i < AC_SETUP_MAX; i++)
        CHECK(s.Data[i] == 0);
    for (i = 0; i < 7; i++)
        CHECK(g_data[i] == 0);
    buf[0] = 0x03;
    step = 3;
    CHECK(AcChipStep(&c, AC_OP_POLL, 0, buf, &step, 1, buf, 1, &s, &st) == (AC_STEP_DONE | AC_STEP_STATE));
    CHECK(g_stepIn == 3 && g_data == buf && st == 0x03);

    /* The framing and the notifications. */
    n = 9;
    CHECK(AcChipRx(&c, buf, 8, states, &n, 2) == 7 && n == 1 && states[0] == AC_SS_DSR && g_rx == 1);
    n = 9;
    CHECK(AcChipRx(&b, buf, 8, states, &n, 2) == 8 && n == 0 && g_rx == 1);
    CHECK(AcChipStrip(&c, buf, 8) == 6 && g_strip == 1);
    CHECK(AcChipStrip(&b, buf, 8) == 8 && g_strip == 1);
    off = 0;
    CHECK(AcChipNotify(&c, buf, 8, &off, &st) == 1 && off == 8 && g_notify == 1);
    CHECK(AcChipNotify(&c, buf, 8, &off, &st) == 0);
    {
        /* A module with none is not read as CDC-ACM. */
        static const AC_U8 note[10] = { 0xA1, 0x20, 0, 0, 1, 0, 2, 0, 3, 0 };
        off = 0;
        CHECK(AcChipNotify(&b, note, 10, &off, &st) == 0 && off == 0);
    }
}

#elif defined(RDCUSRTH_FTDI)

extern const RDCUSR_MODULE RdcuSrFtdi;
const RDCUSR_MODULE *const RdcuSrModules[] = { &RdcuSrFtdi, 0 };

#else

const RDCUSR_MODULE *const RdcuSrModules[] = { 0 };

#endif

static void TestCdc(void)
{
    static const AC_U8 note[10] = { 0xA1, 0x20, 0, 0, 2, 0, 2, 0, 0x83, 0xFF };
    AC_CHIP c;
    AC_SETUP s;
    AC_U8 d[18], lc[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    AC_U32 step = 0, off = 0;
    AC_U16 states[2], st = 0;
    int n = 9, i;

#ifdef RDCUSRTH_FTDI
    CHECK(AcChipFamily(0x0403, 0x8372) == AC_FAM_FTDI);
    CHECK(AcChipFamily(0x067B, 0xAAA0) == AC_FAM_CDC);
    CHECK(AcChipFamily(0x0403, 0x6001) == AC_FAM_FTDI);
#else
    CHECK(AcChipFamily(0x0403, 0x6001) == AC_FAM_CDC);
#endif
    CHECK(AcChipFamily(0x067B, 0x2303) == AC_FAM_CDC && AcChipFamily(0x2341, 0x0043) == AC_FAM_CDC);
    MakeDev(d, 0x2341, 0x0043);
    AcChipSetup(&c, AC_FAM_CDC, d, 2, 64);
    CHECK(c.Family == AC_FAM_CDC && c.Limits.MinBaud == 1 && c.Limits.MaxBaud == 0xFFFFFFFFUL);
    CHECK(c.Limits.DataBits == (DB_5_TO_8 | DB(16)) && c.Limits.StopBits == (SB_1 | SB_15 | SB_2));
    CHECK(!AcChipPolls(&c) && AcChipFlowCaps(&c) == 0 && !AcChipResetsPipes(&c) && AcChipBreak(&c));
    CHECK(AcChipRate(&c, 12345) == 12345);
    CHECK(AcChipRx(&c, lc, 8, states, &n, 2) == 8 && n == 0 && AcChipStrip(&c, lc, 8) == 8);
    CHECK(AcChipNotify(&c, note, 10, &off, &st) == 1 && st == 0x0003 && off == 10);
    CHECK(AcChipStep(&c, UCOP_LINE_CODING, 0, lc, &step, 0, 0, 0, &s, &st) == AC_STEP_SEND);
    CHECK(s.Type == T_CLASS_IF_OUT && s.Request == 0x20 && s.Index == 2 && s.Length == 7);
    for (i = 0; i < 7; i++)
        CHECK(s.Data[i] == lc[i]);
    step = 1;
    CHECK(AcChipStep(&c, UCOP_LINE_CODING, 0, lc, &step, 1, 0, 0, &s, &st) == AC_STEP_DONE);
}

/* A queue whose memory is the highest the system gives: on amd64 above 4 GB. */
static void TestQueueHigh(void)
{
    AC_UPTR addr;
    AC_U32 size = 8, count = 0, get = 6, put = 6, act = 0, ev = 0;
    AC_QUEUE q;
    AC_DCB dcb;
    AC_FLOW fl;
    AC_U8 out[8], ch = 0;
    size_t pointerSize = sizeof(void *);
    unsigned char *mem = (unsigned char *)VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE | MEM_TOP_DOWN,
                                                       PAGE_READWRITE);

    CHECK(mem != NULL);
    if (mem == NULL)
        return;
#if defined(_WIN64)
    CHECK((AC_UPTR)mem > 0xFFFFFFFFUL);
#endif
    CHECK(sizeof(AC_UPTR) == pointerSize && sizeof(*q.Addr) == pointerSize);
    addr = (AC_UPTR)mem;
    q.Addr = &addr; q.Size = &size; q.Count = &count; q.Get = &get; q.Put = &put;
    AcDefaultDcb(&dcb, 8);
    memset(&fl, 0, sizeof(fl));
    CHECK(AcRxPut(&q, &dcb, &fl, (const AC_U8 *)"abcd", 4, &ev, &act) == 4);
    CHECK(mem[6] == 'a' && mem[7] == 'b' && mem[0] == 'c' && mem[1] == 'd' && put == 2);
    CHECK(AcQueuePeek(&q, &ch) && ch == 'a');
    CHECK(AcRxGet(&q, &dcb, &fl, out, 8, &act) == 4 && memcmp(out, "abcd", 4) == 0);
    CHECK(AcTxPut(&q, (const AC_U8 *)"xy", 2) == 2 && mem[2] == 'x');
    CHECK(AcTxPull(&q, &fl, out, 8) == 2 && memcmp(out, "xy", 2) == 0 && count == 0);
    VirtualFree(mem, 0, MEM_RELEASE);
}

/* A refused setting leaves every setting as it was, whichever is refused. */
static void TestDcb(void)
{
    AC_DCB cur, was, req;
    const AC_U32 all = AC_mBaudRate | AC_mBitMask | AC_mByteSize | AC_mParity | AC_mStopBits | AC_mXonChar;

    AcDefaultDcb(&cur, 4096);
    was = cur;
    req = cur;
    req.BaudRate = 115200; req.BitMask = AC_fBinary | AC_fOutX; req.ByteSize = 7;
    req.Parity = 5; req.StopBits = 2; req.XonChar = 1;
    CHECK(AcApplyDcb(&cur, &req, all) == AC_IE_DEFAULT && memcmp(&cur, &was, sizeof(cur)) == 0);
    req.Parity = 2; req.StopBits = 3;
    CHECK(AcApplyDcb(&cur, &req, all) == AC_IE_DEFAULT && memcmp(&cur, &was, sizeof(cur)) == 0);
    req.StopBits = 2; req.ByteSize = 9;
    CHECK(AcApplyDcb(&cur, &req, all) == AC_IE_BYTESIZE && memcmp(&cur, &was, sizeof(cur)) == 0);
    req.ByteSize = 7; req.BaudRate = 0;
    CHECK(AcApplyDcb(&cur, &req, all) == AC_IE_BAUDRATE && memcmp(&cur, &was, sizeof(cur)) == 0);
    req.BaudRate = 115200;
    CHECK(AcApplyDcb(&cur, &req, all) == 0 && cur.BaudRate == 115200 && cur.Parity == 2 && cur.XonChar == 1);
}

#ifdef RDCUSRTH_FTDI
/* The FTDI framing with no room for a state, and with room for one. */
static void TestFtdiRoom(void)
{
    static const AC_U8 two[8] = { 0x11, 0x60, 'a', 'b', 0x31, 0x60, 'c', 'd' };
    AC_CHIP c;
    AC_U8 d[18], b[8];
    AC_U16 st[3];
    int n = 9;

    MakeDev(d, 0x0403, 0x6001);
    AcChipSetup(&c, AC_FAM_FTDI, d, 0, 4);
    st[0] = st[1] = st[2] = 0x5A5A;
    memcpy(b, two, 8);
    CHECK(AcChipRx(&c, b, 8, &st[1], &n, 0) == 4 && n == 0 && memcmp(b, "abcd", 4) == 0);
    CHECK(st[0] == 0x5A5A && st[1] == 0x5A5A && st[2] == 0x5A5A);
    AcChipSetup(&c, AC_FAM_FTDI, d, 0, 4);
    memcpy(b, two, 8);
    CHECK(AcChipRx(&c, b, 8, &st[1], &n, 1) == 4 && n == 1 && st[1] == AC_SS_DSR);
    CHECK(st[0] == 0x5A5A && st[2] == 0x5A5A);
}
#endif

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcusrthBody)
{
#if defined(RDCUSRTH_OWN)
    TestModules();
#elif defined(RDCUSRTH_FTDI)
    TestFtdiRoom();
#else
    CHECK(RdcuSrModule(AC_FAM_FTDI) == 0 && RdcuSrModule(AC_FAM_CDC) == 0);
#endif
    TestCdc();
    TestQueueHigh();
    TestDcb();
    printf("%s: %d checks, %d failures\n", g_fail ? "FAIL" : "PASS", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
