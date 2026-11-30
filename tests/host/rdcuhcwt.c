/*
 * rdcuhcwt.c - host test of the HID class stand-in's WDM file, its part
 * with no system header (src/basic/standin/hidclass/rdcuhcwm.c; design
 * record 0023, section 10). It checks:
 *
 *   - each request of the stand-in's part as the minidriver's: its control
 *     code, its lengths, its buffer, the HID_XFER_PACKET of a written and
 *     a feature report with the report's buffer, length and ID; a request
 *     it does not know refused with nothing written;
 *   - each Plug and Play request as the part's: a start, a stop and a
 *     surprise removal stopping the part once, a removal, every other one
 *     passed;
 *   - the work entry's runs: one queued at a time, never two at once, a
 *     wake during a run bringing one more after it, the earliest timer
 *     kept and an earlier one set by a cancel first, the clock's wrap, a
 *     fired timer while queued or running, nothing after a flush, idle
 *     only when nothing is armed, queued or running;
 *   - the report half's timer: not armed while its call runs, the earliest
 *     asked during a run armed when it ends, a flush during a run;
 *   - a number read from the registry, a setting held to its bounds, the
 *     NT version from CurrentVersion's text;
 *   - the NT keyboard indicators' bits the same as the HID core's lights;
 *   - a log line given its end, cut to its room with the end kept.
 *
 * A host test's code: it uses the C library and runs on one thread.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <string.h>
#include "rdcuhcwm.h"
#include "rdcuhcnp.h"

static int Checks;
static int Fails;

static void Check(long Got, long Want, const char *What, int Line)
{
    Checks++;
    if (Got != Want) {
        Fails++;
        printf("FAIL: line %d: %s (got %ld, want %ld)\n", Line, What, Got, Want);
    }
}
#define EQ(g, w, what) Check((long)(g), (long)(w), (what), __LINE__)

/* ---- the requests ---- */

static void TestForms(void)
{
    static const struct {
        ULONG Op;
        ULONG Code;
        int   Packet;
        ULONG In, Out;
    } want[7] = {
        { RDCUHC_RQ_DEVICE_DESC, 0x000B0003UL, 0, 0, 9 },
        { RDCUHC_RQ_ATTRIBUTES, 0x000B0027UL, 0, 0, 32 },
        { RDCUHC_RQ_REPORT_DESC, 0x000B0007UL, 0, 0, 77 },
        { RDCUHC_RQ_READ, 0x000B000BUL, 0, 0, 8 },
        { RDCUHC_RQ_WRITE, 0x000B000FUL, 1, sizeof(RDCUHC_XFER), 0 },
        { RDCUHC_RQ_GET_FEATURE, 0x000B0192UL, 1, 0, sizeof(RDCUHC_XFER) },
        { RDCUHC_RQ_SET_FEATURE, 0x000B0191UL, 1, sizeof(RDCUHC_XFER), 0 }
    };
    UCHAR buf[80];
    RDCUHC_REQ r;
    RDCUHC_XFER pk;
    RDCUHC_FORM f;
    int i;

    for (i = 0; i < 7; i++) {
        memset(&r, 0, sizeof(r));
        memset(&pk, 0xAA, sizeof(pk));
        memset(&f, 0xAA, sizeof(f));
        r.Op = want[i].Op;
        r.Id = (UCHAR)(i + 1);
        r.Buf = buf;
        r.Len = want[i].Packet ? 3 : want[i].Out;
        EQ(RdcuHcFormOf(&r, &pk, &f), 1, "a known request: formed");
        EQ(f.Code, want[i].Code, "the control code");
        EQ(f.InLength, want[i].In, "the input length");
        EQ(f.OutLength, want[i].Out, "the output length");
        if (want[i].Packet) {
            EQ(f.UserBuffer == (void *)&pk, 1, "a report through the packet");
            EQ(pk.reportBuffer == buf, 1, "the packet: the request's buffer");
            EQ(pk.reportBufferLen, 3, "the packet: the request's length");
            EQ(pk.reportId, i + 1, "the packet: the report ID");
        } else {
            EQ(f.UserBuffer == (void *)buf, 1, "the buffer itself");
            EQ(pk.reportBufferLen, 0xAAAAAAAAUL, "no packet written for a request that takes none");
        }
    }
    /* a feature report of ID 0: the data as given, the ID 0 in the packet */
    memset(&r, 0, sizeof(r));
    r.Op = RDCUHC_RQ_SET_FEATURE;
    r.Buf = buf;
    r.Len = 2;
    EQ(RdcuHcFormOf(&r, &pk, &f), 1, "an unnumbered feature report: formed");
    EQ(pk.reportId, 0, "an unnumbered feature report: ID 0");
    EQ(pk.reportBufferLen, 2, "an unnumbered feature report: its length");

    memset(&r, 0, sizeof(r));
    r.Op = 99;
    r.Buf = buf;
    memset(&f, 0x55, sizeof(f));
    EQ(RdcuHcFormOf(&r, &pk, &f), 0, "an unknown request: refused");
    EQ(f.Code, 0x55555555UL, "an unknown request: nothing written");
    r.Op = 0;
    EQ(RdcuHcFormOf(&r, &pk, &f), 0, "request 0: refused");
}

/* ---- Plug and Play ---- */

static void TestPnp(void)
{
    static const UCHAR passed[] = { RDCUHC_MN_QUERY_REMOVE, RDCUHC_MN_CANCEL_REMOVE, RDCUHC_MN_QUERY_STOP,
                                    RDCUHC_MN_CANCEL_STOP, 0x07, 0x09, 0x0A, 0x13, 0x14, 0x16, 0x18, 0xFF };
    unsigned i;

    EQ(RdcuHcPnpAction(RDCUHC_MN_START, 0), RDCUHC_PA_START, "a start");
    EQ(RdcuHcPnpAction(RDCUHC_MN_START, 1), RDCUHC_PA_START, "a start after a stop");
    EQ(RdcuHcPnpAction(RDCUHC_MN_STOP, 0), RDCUHC_PA_STOP, "a stop");
    EQ(RdcuHcPnpAction(RDCUHC_MN_STOP, 1), RDCUHC_PA_PASS, "a stop of a stopped device: the minidriver's alone");
    EQ(RdcuHcPnpAction(RDCUHC_MN_SURPRISE_REMOVAL, 0), RDCUHC_PA_STOP, "a surprise removal stops the part");
    EQ(RdcuHcPnpAction(RDCUHC_MN_SURPRISE_REMOVAL, 1), RDCUHC_PA_PASS, "a surprise removal after a stop");
    EQ(RdcuHcPnpAction(RDCUHC_MN_REMOVE, 0), RDCUHC_PA_REMOVE, "a removal");
    EQ(RdcuHcPnpAction(RDCUHC_MN_REMOVE, 1), RDCUHC_PA_REMOVE, "a removal after a surprise removal");
    for (i = 0; i < sizeof(passed); i++) {
        EQ(RdcuHcPnpAction(passed[i], 0), RDCUHC_PA_PASS, "another request: passed");
    }
}

/* ---- the runs ---- */

static void TestWork(void)
{
    RDCUHC_RUN r;
    ULONG ms;

    memset(&r, 0, sizeof(r));
    EQ(RdcuHcRunIdle(&r), 1, "idle at first");
    EQ(RdcuHcWkAsk(&r, 100, 0, &ms), RDCUHC_RN_QUEUE, "a wake: queued");
    EQ(RdcuHcRunIdle(&r), 0, "queued: not idle");
    EQ(RdcuHcWkAsk(&r, 100, 0, &ms), RDCUHC_RN_NONE, "a second wake while queued: nothing");
    EQ(RdcuHcWkBegin(&r), RDCUHC_RN_RUN, "the item runs");
    EQ(RdcuHcRunIdle(&r), 0, "running: not idle");
    EQ(RdcuHcWkEnd(&r), RDCUHC_RN_NONE, "a run with no wake in it: no more");
    EQ(RdcuHcRunIdle(&r), 1, "ended: idle");

    /* a wake during a run: one more after it, not two at once */
    EQ(RdcuHcWkAsk(&r, 100, 0, &ms), RDCUHC_RN_QUEUE, "queued again");
    EQ(RdcuHcWkBegin(&r), RDCUHC_RN_RUN, "runs");
    EQ(RdcuHcWkAsk(&r, 100, 0, &ms), RDCUHC_RN_NONE, "a wake during the run: not queued beside it");
    EQ(RdcuHcWkAsk(&r, 100, 0, &ms), RDCUHC_RN_NONE, "a second wake during the run");
    EQ(RdcuHcWkEnd(&r), RDCUHC_RN_QUEUE, "the run ends: one more queued");
    EQ(RdcuHcWkBegin(&r), RDCUHC_RN_RUN, "the one more runs");
    EQ(RdcuHcWkEnd(&r), RDCUHC_RN_NONE, "and no third");

    /* the timer: the earliest kept */
    ms = 0;
    EQ(RdcuHcWkAsk(&r, 1000, 10, &ms), RDCUHC_RN_ARM, "a wake in 10 ms: armed");
    EQ(ms, 10, "armed for 10 ms");
    EQ(RdcuHcRunIdle(&r), 0, "armed: not idle");
    ms = 0;
    EQ(RdcuHcWkAsk(&r, 1002, 20, &ms), RDCUHC_RN_NONE, "a later wake: the earlier stands");
    EQ(ms, 0, "nothing armed for the later");
    EQ(RdcuHcWkAsk(&r, 1002, 8, &ms), RDCUHC_RN_NONE, "a wake due at the same time: nothing");
    EQ(RdcuHcWkAsk(&r, 1003, 5, &ms), RDCUHC_RN_REARM, "an earlier wake: re-armed");
    EQ(ms, 5, "re-armed for 5 ms");
    EQ(r.Due, 1008, "due at the earlier time");
    EQ(RdcuHcWkFired(&r), RDCUHC_RN_QUEUE, "fired: queued");
    EQ(r.Armed, 0, "fired: not armed");
    EQ(RdcuHcWkAsk(&r, 1008, 0, &ms), RDCUHC_RN_NONE, "a wake while queued");
    EQ(RdcuHcWkBegin(&r), RDCUHC_RN_RUN, "runs");
    EQ(RdcuHcWkEnd(&r), RDCUHC_RN_NONE, "ends");

    /* fired while queued, and while running */
    EQ(RdcuHcWkAsk(&r, 2000, 7, &ms), RDCUHC_RN_ARM, "armed");
    EQ(RdcuHcWkAsk(&r, 2000, 0, &ms), RDCUHC_RN_QUEUE, "and queued");
    EQ(RdcuHcWkFired(&r), RDCUHC_RN_NONE, "fired while queued: nothing more");
    EQ(RdcuHcWkBegin(&r), RDCUHC_RN_RUN, "runs");
    EQ(RdcuHcWkAsk(&r, 2001, 3, &ms), RDCUHC_RN_ARM, "armed during the run");
    EQ(RdcuHcWkFired(&r), RDCUHC_RN_NONE, "fired during the run: not queued beside it");
    EQ(RdcuHcWkEnd(&r), RDCUHC_RN_QUEUE, "the run ends: the fired one queued");
    EQ(RdcuHcWkBegin(&r), RDCUHC_RN_RUN, "runs");
    EQ(RdcuHcWkEnd(&r), RDCUHC_RN_NONE, "ends");

    /* the wrapping clock */
    memset(&r, 0, sizeof(r));
    EQ(RdcuHcWkAsk(&r, 0xFFFFFFF0UL, 100, &ms), RDCUHC_RN_ARM, "armed across the wrap");
    EQ(RdcuHcWkAsk(&r, 0xFFFFFFF0UL, 50, &ms), RDCUHC_RN_REARM, "an earlier one across the wrap: re-armed");
    EQ(RdcuHcWkAsk(&r, 0x00000010UL, 200, &ms), RDCUHC_RN_NONE, "a later one after the wrap: the earlier stands");
    EQ(RdcuHcWkAsk(&r, 0x00000000UL, 10, &ms), RDCUHC_RN_REARM, "an earlier one after the wrap: re-armed");
    memset(&r, 0, sizeof(r));
    EQ(RdcuHcWkAsk(&r, 0xFFFFFFF0UL, 8, &ms), RDCUHC_RN_ARM, "armed for before the wrap");
    EQ(RdcuHcWkAsk(&r, 0xFFFFFFF0UL, 0x20, &ms), RDCUHC_RN_NONE, "one due after the wrap is later: the earlier stands");

    /* the flush */
    memset(&r, 0, sizeof(r));
    EQ(RdcuHcWkAsk(&r, 0, 50, &ms), RDCUHC_RN_ARM, "armed before the flush");
    EQ(RdcuHcWkAsk(&r, 0, 0, &ms), RDCUHC_RN_QUEUE, "queued before the flush");
    RdcuHcRunFlush(&r);
    EQ(RdcuHcRunIdle(&r), 0, "flushed with a timer and an item to come: not idle");
    EQ(RdcuHcWkAsk(&r, 0, 0, &ms), RDCUHC_RN_NONE, "a wake after the flush: nothing");
    EQ(RdcuHcWkAsk(&r, 0, 1, &ms), RDCUHC_RN_NONE, "a timed wake after the flush: nothing");
    EQ(RdcuHcWkBegin(&r), RDCUHC_RN_NONE, "the queued item after the flush: no run");
    EQ(RdcuHcRunIdle(&r), 0, "the timer still armed");
    RdcuHcRunCancelled(&r);
    EQ(RdcuHcRunIdle(&r), 1, "the timer cancelled: idle");

    memset(&r, 0, sizeof(r));
    EQ(RdcuHcWkAsk(&r, 0, 4, &ms), RDCUHC_RN_ARM, "armed");
    RdcuHcRunFlush(&r);
    EQ(RdcuHcWkFired(&r), RDCUHC_RN_NONE, "fired after the flush: nothing queued");
    EQ(RdcuHcRunIdle(&r), 1, "fired after the flush: idle");

    memset(&r, 0, sizeof(r));
    EQ(RdcuHcWkAsk(&r, 0, 0, &ms), RDCUHC_RN_QUEUE, "queued");
    EQ(RdcuHcWkBegin(&r), RDCUHC_RN_RUN, "runs");
    EQ(RdcuHcWkAsk(&r, 0, 0, &ms), RDCUHC_RN_NONE, "a wake during the run");
    RdcuHcRunFlush(&r);
    EQ(RdcuHcRunIdle(&r), 0, "flushed during a run: not idle");
    EQ(RdcuHcWkEnd(&r), RDCUHC_RN_NONE, "the run ends after the flush: no more");
    EQ(RdcuHcRunIdle(&r), 1, "idle");
}

static void TestTimer(void)
{
    RDCUHC_RUN r;
    ULONG ms;

    memset(&r, 0, sizeof(r));
    EQ(RdcuHcTmAt(&r, 500, 10, &ms), RDCUHC_RN_ARM, "a deferred run in 10 ms: armed");
    EQ(ms, 10, "for 10 ms");
    EQ(RdcuHcTmAt(&r, 501, 30, &ms), RDCUHC_RN_NONE, "a later one: the earlier stands");
    EQ(RdcuHcTmAt(&r, 502, 2, &ms), RDCUHC_RN_REARM, "an earlier one: re-armed");
    EQ(ms, 2, "for 2 ms");
    EQ(RdcuHcTmBegin(&r), RDCUHC_RN_RUN, "its call runs");
    EQ(r.Armed, 0, "running: not armed");
    EQ(RdcuHcRunIdle(&r), 0, "running: not idle");
    ms = 0;
    EQ(RdcuHcTmAt(&r, 504, 5, &ms), RDCUHC_RN_NONE, "asked from its run: not armed beside it");
    EQ(r.Armed, 0, "asked from its run: no second call to come while it runs");
    EQ(RdcuHcTmAt(&r, 505, 20, &ms), RDCUHC_RN_NONE, "a later one asked during the run");
    EQ(RdcuHcTmAt(&r, 505, 3, &ms), RDCUHC_RN_NONE, "an earlier one asked during the run");
    EQ(RdcuHcTmAt(&r, 505, 30, &ms), RDCUHC_RN_NONE, "a later one after it: the earlier kept");
    EQ(RdcuHcRunIdle(&r), 0, "running: not idle");
    ms = 77;
    EQ(RdcuHcTmEnd(&r, 506, &ms), RDCUHC_RN_ARM, "the run ends: armed for the earliest asked");
    EQ(ms, 2, "for the time left to it");
    EQ(RdcuHcRunIdle(&r), 0, "ended, armed again: not idle");
    EQ(RdcuHcTmBegin(&r), RDCUHC_RN_RUN, "its call runs");
    EQ(RdcuHcTmAt(&r, 510, 1, &ms), RDCUHC_RN_NONE, "asked during the run");
    ms = 77;
    EQ(RdcuHcTmEnd(&r, 520, &ms), RDCUHC_RN_ARM, "the run ends past the time asked: armed");
    EQ(ms, 0, "at once");
    EQ(RdcuHcTmBegin(&r), RDCUHC_RN_RUN, "its call runs");
    ms = 77;
    EQ(RdcuHcTmEnd(&r, 521, &ms), RDCUHC_RN_NONE, "a run with nothing asked in it: nothing armed");
    EQ(ms, 77, "no time given");
    EQ(RdcuHcRunIdle(&r), 1, "idle");

    /* a flush while the call runs, a run asked during it */
    EQ(RdcuHcTmAt(&r, 600, 4, &ms), RDCUHC_RN_ARM, "armed");
    EQ(RdcuHcTmBegin(&r), RDCUHC_RN_RUN, "its call runs");
    EQ(RdcuHcTmAt(&r, 604, 4, &ms), RDCUHC_RN_NONE, "asked during the run");
    RdcuHcRunFlush(&r);
    EQ(RdcuHcRunIdle(&r), 0, "flushed while it runs: not idle");
    EQ(RdcuHcTmEnd(&r, 605, &ms), RDCUHC_RN_NONE, "the run ends after the flush: nothing armed");
    EQ(RdcuHcRunIdle(&r), 1, "idle");
    EQ(RdcuHcTmAt(&r, 605, 1, &ms), RDCUHC_RN_NONE, "after the flush: nothing armed");
    EQ(RdcuHcTmBegin(&r), RDCUHC_RN_NONE, "after the flush: no run");
    EQ(RdcuHcRunIdle(&r), 1, "idle");
}

/* ---- the registry ---- */

static void TestRegistry(void)
{
    static const UCHAR four[4] = { 0x34, 0x12, 0x00, 0x00 };
    static const RDCUCL_SETTING s = { "RdcUsbHidTest", 900, 5, 2000 };
    static const USHORT v31[] = { '3', '.', '1' }, v351[] = { '3', '.', '5', '1' }, v35[] = { '3', '.', '5' },
                        v40[] = { '4', '.', '0', 0 }, v310[] = { '3', '.', '1', '0' }, bad1[] = { '4' },
                        bad2[] = { '4', '.' }, bad3[] = { 'x', '.', '0' }, bad4[] = { '4', '.', '0', '0', '0' },
                        bad5[] = { '2', '5', '6', '.', '0' }, bad6[] = { '4', '.', '0', 'a' }, bad7[] = { 0, 0 };
    ULONG v = 77;

    EQ(RdcuHcRegNumber(RDCUHC_REG_DWORD, four, 4, &v), 1, "a REG_DWORD: read");
    EQ(v, 0x1234, "little-endian");
    v = 77;
    EQ(RdcuHcRegNumber(RDCUHC_REG_BINARY, four, 4, &v), 1, "four bytes of REG_BINARY: read");
    EQ(v, 0x1234, "little-endian");
    v = 77;
    EQ(RdcuHcRegNumber(RDCUHC_REG_DWORD, four, 2, &v), 0, "two bytes: not a number");
    EQ(RdcuHcRegNumber(RDCUHC_REG_BINARY, four, 3, &v), 0, "three bytes: not a number");
    EQ(RdcuHcRegNumber(1, four, 4, &v), 0, "a REG_SZ: not a number");
    EQ(RdcuHcRegNumber(RDCUHC_REG_DWORD, NULL, 4, &v), 0, "no data");
    EQ(v, 77, "nothing written");

    EQ(RdcuHcSettingOf(&s, 1, 40), 40, "a value within the bounds");
    EQ(RdcuHcSettingOf(&s, 1, 5), 5, "the least");
    EQ(RdcuHcSettingOf(&s, 1, 2000), 2000, "the most");
    EQ(RdcuHcSettingOf(&s, 1, 4), 900, "below the least: the default");
    EQ(RdcuHcSettingOf(&s, 1, 2001), 900, "above the most: the default");
    EQ(RdcuHcSettingOf(&s, 0, 40), 900, "not read: the default");

    EQ(RdcuHcNtVersion(v31, sizeof(v31)), 0x030A, "3.1 is 3.10");
    EQ(RdcuHcNtVersion(v310, sizeof(v310)), 0x030A, "3.10");
    EQ(RdcuHcNtVersion(v35, sizeof(v35)), 0x0332, "3.5 is 3.50");
    EQ(RdcuHcNtVersion(v351, sizeof(v351)), 0x0333, "3.51");
    EQ(RdcuHcNtVersion(v40, sizeof(v40)), 0x0400, "4.0 with its terminating zero counted");
    EQ(RdcuHcNtVersion(v40, 6), 0x0400, "4.0 without");
    EQ(RdcuHcNtVersion(bad1, sizeof(bad1)), 0, "no point");
    EQ(RdcuHcNtVersion(bad2, sizeof(bad2)), 0, "no minor");
    EQ(RdcuHcNtVersion(bad3, sizeof(bad3)), 0, "no major");
    EQ(RdcuHcNtVersion(bad4, sizeof(bad4)), 0, "three digits of minor");
    EQ(RdcuHcNtVersion(bad5, sizeof(bad5)), 0, "a major past a byte");
    EQ(RdcuHcNtVersion(bad6, sizeof(bad6)), 0, "a letter after");
    EQ(RdcuHcNtVersion(bad7, sizeof(bad7)), 0, "empty");
    EQ(RdcuHcNtVersion(v40, 0), 0, "no bytes");
}

static void TestLights(void)
{
    EQ(ULED_SCROLL, RDCUNT_SCROLL_LOCK_ON, "Scroll Lock: the same bit");
    EQ(ULED_NUM, RDCUNT_NUM_LOCK_ON, "Num Lock: the same bit");
    EQ(ULED_CAPS, RDCUNT_CAPS_LOCK_ON, "Caps Lock: the same bit");
}

/* ---- the log ---- */

static void TestLog(void)
{
    char buf[16];
    char tiny[2];

    memset(buf, 'x', sizeof(buf));
    EQ(RdcuHcLogText(buf, sizeof(buf), "hidclass: NT"), 13, "a line: its text and its end");
    EQ(strcmp(buf, "hidclass: NT\n"), 0, "the line ends with its line end");
    /* two lines one after the other, as the debugger shows them: two lines */
    {
        char two[40];
        ULONG n = RdcuHcLogText(two, sizeof(two), "a");

        n += RdcuHcLogText(two + n, (ULONG)sizeof(two) - n, "host: b");
        EQ(n, 10, "two lines: both ends");
        EQ(strcmp(two, "a\nhost: b\n"), 0, "the second line starts a line");
    }
    EQ(RdcuHcLogText(buf, sizeof(buf), ""), 1, "an empty line: its end");
    EQ(strcmp(buf, "\n"), 0, "the end alone");
    EQ(RdcuHcLogText(buf, sizeof(buf), "0123456789abcdefghij"), 15, "a line past its room: cut");
    EQ(strcmp(buf, "0123456789abcd\n"), 0, "cut with its end kept");
    EQ(RdcuHcLogText(buf, 2, "abc"), 1, "a room of two: the end alone");
    EQ(strcmp(buf, "\n"), 0, "the end alone in a room of two");
    tiny[0] = 'x';
    tiny[1] = 'x';
    EQ(RdcuHcLogText(tiny, 1, "abc"), 0, "a room of one: nothing");
    EQ(tiny[0], 0, "empty");
    EQ(tiny[1], 'x', "nothing past the room");
    tiny[0] = 'x';
    EQ(RdcuHcLogText(tiny, 0, "abc"), 0, "no room: nothing");
    EQ(tiny[0], 'x', "nothing written");
    EQ(RdcuHcLogText(buf, sizeof(buf), (const char *)NULL), 0, "no line: nothing");
    EQ(buf[0], 0, "empty");
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuhcwtBody)
{
    TestForms();
    TestPnp();
    TestWork();
    TestTimer();
    TestRegistry();
    TestLights();
    TestLog();
    printf("%d checks, %d failures\n", Checks, Fails);
    return Fails == 0 ? 0 : 1;
}
