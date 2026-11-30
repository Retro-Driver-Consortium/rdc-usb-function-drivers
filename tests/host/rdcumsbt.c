/*
 * rdcumsbt.c - the host test of RDCUMSBV.VXD's pure part (design record
 * 0049, section 8, U2 and U3): src/basic/storage/rdcumsbp.c, the lines, the
 * BIOS scan's record and its line, the INT 13h call's classification, the
 * sampling of the hook's lines, the choice of the calls the blocking test
 * holds and the watch of VMM's init state.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <string.h>
#include "rdcumsbp.h"

static int checks;
static int failures;

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL: %s\n", what);
    }
}

static void checkText(const RDCUMS_BP_LINE *L, const char *want, const char *what)
{
    int ok = strcmp(L->Text, want) == 0 && L->Len == (unsigned int)strlen(want);

    check(ok, what);
    if (!ok) {
        printf("      got  '%s'\n      want '%s'\n", L->Text, want);
    }
}

/* ------------------------------------------------------------------ */

static void testLine(void)
{
    RDCUMS_BP_LINE l;
    unsigned int i;

    RdcuMsBpBegin(&l, "x");
    checkText(&l, "rdcumsbv: x", "line: the prefix, then What");
    RdcuMsBpKey(&l, "k");
    RdcuMsBpHex(&l, 0xABCDUL, 2);
    RdcuMsBpHex(&l, 0x1234ABCDUL, 8);
    RdcuMsBpHex(&l, 7UL, 0);
    checkText(&l, "rdcumsbv: x k=cd1234abcd00000007", "line: hex digits from the low end, 0 digits as 8");
    RdcuMsBpBegin(&l, "");
    RdcuMsBpDec(&l, 0UL);
    RdcuMsBpStr(&l, " ");
    RdcuMsBpDec(&l, 4294967295UL);
    RdcuMsBpStr(&l, " ");
    RdcuMsBpDec(&l, 10UL);
    checkText(&l, "rdcumsbv: 0 4294967295 10", "line: decimal, 0 and the largest");
    RdcuMsBpBegin(&l, "");
    for (i = 0; i < 400; i++) {
        RdcuMsBpStr(&l, "ab");
    }
    check(l.Len == RDCUMS_BP_LINE_MAX && l.Text[RDCUMS_BP_LINE_MAX] == 0 &&
          l.Text[RDCUMS_BP_LINE_MAX - 1] == 'b', "line: cut at its room, NUL-terminated");
}

static void testCrc(void)
{
    static const unsigned char nine[] = "123456789";
    unsigned char zero[512];

    memset(zero, 0, sizeof(zero));
    check(RdcuMsBpCrc32(nine, 9) == 0xCBF43926UL, "crc: the check value of \"123456789\"");
    check(RdcuMsBpCrc32(zero, 512) == 0xB2AA7578UL, "crc: 512 zero bytes");
    check(RdcuMsBpCrc32(nine, 0) == 0UL, "crc: no byte");
}

static void fillInfo(unsigned char *b, unsigned int size, int key)
{
    memset(b, 0, RDCUMS_BP_INFO_BYTES);
    b[0] = (unsigned char)size;
    b[0x10] = 0x90;
    b[0x11] = 0x9C;
    b[0x12] = 0x0F;
    b[0x14] = 0x01;
    b[0x18] = 0x00;
    b[0x19] = 0x02;
    if (key) {
        b[0x1E] = 0xDD;
        b[0x1F] = 0xBE;
    }
    memcpy(b + 0x24, "PCI ", 4);
    memcpy(b + 0x28, "USB     ", 8);
    b[0x30] = 0x00;
    b[0x31] = 0x05;
    b[0x32] = 0x00;
}

static void testScan(void)
{
    RDCUMS_BP_DRIVE d[2];
    RDCUMS_BP_LINE l;
    unsigned char b[RDCUMS_BP_INFO_BYTES];

    RdcuMsBpDriveInit(&d[0], 0x80);
    RdcuMsBpDriveInit(&d[1], 0x81);
    RdcuMsBpGeom(&d[0], 0xF6FFU, 15U);
    check(d[0].GeomOk && d[0].Cyls == 1015 && d[0].Heads == 16 && d[0].Spt == 63,
          "geom: 08h's CX F6FFh DH 15 is 1015/16/63");
    RdcuMsBpGeom(&d[1], 0x0001U, 0U);
    check(d[1].Cyls == 1 && d[1].Heads == 1 && d[1].Spt == 1, "geom: the smallest");
    RdcuMsBpGeom(&d[1], 0xFFC1U, 0xFFU);
    check(d[1].Cyls == 1024 && d[1].Heads == 256 && d[1].Spt == 1, "geom: cylinder bits 8-9 from CL");

    fillInfo(b, 0x42, 1);
    b[0x2B] = 0x01;                 /* a byte outside the printable range */
    RdcuMsBpInfo(&d[0], b);
    check(d[0].InfoOk && d[0].InfoSize == 0x42 && d[0].SectorsLow == 0x000F9C90UL && d[0].SectorsHigh == 1UL &&
          d[0].BytesPerSector == 512, "info: size, sectors and bytes per sector");
    check(d[0].PathOk && strcmp(d[0].Bus, "PCI") == 0 && strcmp(d[0].Iface, "USB?") == 0 &&
          d[0].IfacePath[1] == 5, "info: the path's bus and interface, spaces cut, an odd byte as ?");
    fillInfo(b, 0x1E, 1);
    RdcuMsBpDriveInit(&d[1], 0x81);
    RdcuMsBpInfo(&d[1], b);
    check(d[1].InfoOk && d[1].SectorsLow == 0x000F9C90UL && !d[1].PathOk, "info: EDD 1.x's 1Eh bytes, no path");
    fillInfo(b, 0x42, 0);
    RdcuMsBpDriveInit(&d[1], 0x81);
    RdcuMsBpInfo(&d[1], b);
    check(!d[1].PathOk, "info: no key, no path");
    fillInfo(b, 0x42, 0);
    b[0x1E] = 0xDD;
    RdcuMsBpDriveInit(&d[1], 0x81);
    RdcuMsBpInfo(&d[1], b);
    check(!d[1].PathOk, "info: half the key, no path");
    fillInfo(b, 0x10, 1);
    RdcuMsBpDriveInit(&d[1], 0x81);
    RdcuMsBpInfo(&d[1], b);
    check(d[1].InfoOk && d[1].SectorsLow == 0 && d[1].BytesPerSector == 0 && !d[1].PathOk,
          "info: a size short of the sectors, nothing taken");

    RdcuMsBpDriveInit(&d[1], 0x81);
    RdcuMsBpDosDrive(d, 2, 0x80, 2);
    RdcuMsBpDosDrive(d, 2, 0x80, 26);
    RdcuMsBpDosDrive(d, 2, 0x82, 3);
    RdcuMsBpDosDrive(d, 2, 0x00, 0);
    check(d[0].Letters == (1UL << 2) && d[0].Dos == 1 && d[1].Letters == 0 && d[1].Dos == 0,
          "dos: C: on 80h; a drive past Z:, an unknown unit and a floppy left out");

    fillInfo(b, 0x42, 1);
    RdcuMsBpInfo(&d[0], b);
    d[0].SectorsHigh = 0;
    d[0].Ext = 1;
    d[0].ExtVersion = 0x30;
    d[0].ExtSupport = 7;
    d[0].Sector0Ok = 1;
    d[0].ReadFn = 0x42;
    d[0].Crc = 0xCBF43926UL;
    RdcuMsBpScanLine(&l, &d[0]);
    checkText(&l, "rdcumsbv: scan drive=80 geom=1015/16/63 ext=30/0007 info=42 sectors=00000000000f9c90 bps=512 "
              "path=PCI/USB/0005000000000000 s0=42 crc=cbf43926 dos=1 letters=C", "scan line: every field");
    RdcuMsBpDosDrive(d, 2, 0x80, 3);
    RdcuMsBpDosDrive(d, 2, 0x80, 25);
    RdcuMsBpScanLine(&l, &d[0]);
    check(strstr(l.Text, " dos=3 letters=CDZ") != 0 && l.Text[l.Len - 1] == 'Z', "scan line: the letters in order");
    RdcuMsBpScanLine(&l, &d[1]);
    checkText(&l, "rdcumsbv: scan drive=81 geom=none ext=none info=none path=none s0=none dos=0 letters=-",
              "scan line: nothing read");
    RdcuMsBpDriveInit(&d[1], 0x81);
    d[1].InfoOk = 1;
    d[1].PathOk = 1;
    RdcuMsBpScanLine(&l, &d[1]);
    check(strstr(l.Text, " path=-/-/0000000000000000 ") != 0, "scan line: an empty bus and interface as -");
}

static void testCalls(void)
{
    check(strcmp(RdcuMsBpFnName(0x02), "read") == 0 && strcmp(RdcuMsBpFnName(0x42), "ext-read") == 0 &&
          strcmp(RdcuMsBpFnName(0x43), "ext-write") == 0 && strcmp(RdcuMsBpFnName(0x08), "params") == 0 &&
          strcmp(RdcuMsBpFnName(0x48), "ext-params") == 0 && strcmp(RdcuMsBpFnName(0x15), "type") == 0 &&
          strcmp(RdcuMsBpFnName(0x99), "other") == 0 && strcmp(RdcuMsBpFnName(0x102), "read") == 0,
          "calls: the names, by AH's byte");
    check(RdcuMsBpPacket(0x42) && RdcuMsBpPacket(0x43) && RdcuMsBpPacket(0x44) && RdcuMsBpPacket(0x47) &&
          !RdcuMsBpPacket(0x48) && !RdcuMsBpPacket(0x02) && !RdcuMsBpPacket(0x41), "calls: the packet functions");
    check(RdcuMsBpTransfer(0x02) && RdcuMsBpTransfer(0x03) && RdcuMsBpTransfer(0x04) && RdcuMsBpTransfer(0x42) &&
          RdcuMsBpTransfer(0x43) && RdcuMsBpTransfer(0x44) && !RdcuMsBpTransfer(0x47) && !RdcuMsBpTransfer(0x08),
          "calls: the transfers");
    check(RdcuMsBpCount(0x02, 0x7F, 9) == 0x7F && RdcuMsBpCount(0x03, 0x101, 9) == 1 &&
          RdcuMsBpCount(0x42, 3, 64) == 64 && RdcuMsBpCount(0x47, 3, 5) == 5 && RdcuMsBpCount(0x08, 3, 5) == 0,
          "calls: the count from AL or the packet");
    check(RdcuMsBpHardDisk(0x80) && RdcuMsBpHardDisk(0x81) && RdcuMsBpHardDisk(0xE0) && !RdcuMsBpHardDisk(0x00) &&
          !RdcuMsBpHardDisk(0x7F) && !RdcuMsBpHardDisk(0x100), "calls: a hard disk's number by DL's byte");
}

static void testSample(void)
{
    RDCUMS_BP_SAMPLE s;
    unsigned long n;
    int fullFirst = 1, summaries = 0, nones = 0, fullAfter = 0;
    unsigned int r;

    memset(&s, 0, sizeof(s));
    for (n = 1; n <= RDCUMS_BP_FIRST; n++) {
        if (RdcuMsBpSample(&s, 0x02) != RDCUMS_BP_FULL) {
            fullFirst = 0;
        }
    }
    check(fullFirst && s.Calls == RDCUMS_BP_FIRST && s.Reads == RDCUMS_BP_FIRST, "sample: the first calls in full");
    for (n = 1; n <= RDCUMS_BP_EVERY * 2; n++) {
        r = RdcuMsBpSample(&s, n == 1 ? 0x43 : 0x08);
        if (r == RDCUMS_BP_SUMMARY) {
            summaries++;
            check(n == RDCUMS_BP_EVERY || n == RDCUMS_BP_EVERY * 2, "sample: a summary at each EVERY-th call");
        } else if (r == RDCUMS_BP_NONE) {
            nones++;
        }
    }
    check(summaries == 2 && nones == (int)(RDCUMS_BP_EVERY * 2 - 2), "sample: then a summary per EVERY calls");
    check(s.Writes == 1 && s.Others == RDCUMS_BP_EVERY * 2 - 1, "sample: writes and others counted");
    RdcuMsBpMark(&s);
    for (n = 1; n <= RDCUMS_BP_WINDOW + 3; n++) {
        if (RdcuMsBpSample(&s, 0x02) == RDCUMS_BP_FULL) {
            fullAfter++;
        }
    }
    check(fullAfter == (int)RDCUMS_BP_WINDOW, "sample: WINDOW calls in full after a marker");
    memset(&s, 0, sizeof(s));
    RdcuMsBpMark(&s);
    for (n = 1; n <= RDCUMS_BP_FIRST; n++) {
        (void)RdcuMsBpSample(&s, 0x02);
    }
    check(s.Window == RDCUMS_BP_WINDOW && RdcuMsBpSample(&s, 0x02) == RDCUMS_BP_FULL,
          "sample: a marker inside the first calls still owes its window after them");
}

static void testBlocks(void)
{
    RDCUMS_BP_BLOCKS b;
    unsigned int r;

    memset(&b, 0, sizeof(b));
    r = RdcuMsBpBlockWhich(&b, 0x81, 0, 0, 0, 1);
    check(RDCUMS_BP_ACT(r) == RDCUMS_BP_ACT_NONE && !b.InitDone, "blocks: another drive than 80h is never held");
    r = RdcuMsBpBlockWhich(&b, 0x80, 0, 1, 0, 1);
    check(RDCUMS_BP_ACT(r) == RDCUMS_BP_ACT_LOG_CRIT && RDCUMS_BP_ACT_SLOT(r) == RDCUMS_BP_SLOT_INIT && b.InitDone,
          "blocks: before Init_Complete with the critical section claimed, logged only");
    r = RdcuMsBpBlockWhich(&b, 0x80, 0, 0, 0, 1);
    check(RDCUMS_BP_ACT(r) == RDCUMS_BP_ACT_NONE, "blocks: once before Init_Complete");
    memset(&b, 0, sizeof(b));
    r = RdcuMsBpBlockWhich(&b, 0x80, 0, 0, 0, 0);
    check(RDCUMS_BP_ACT(r) == RDCUMS_BP_ACT_LOG_IDLE, "blocks: before Init_Complete with no event seen, logged only");
    memset(&b, 0, sizeof(b));
    r = RdcuMsBpBlockWhich(&b, 0x80, 0, 0, 0, 1);
    check(RDCUMS_BP_ACT(r) == RDCUMS_BP_ACT_BLOCK && RDCUMS_BP_ACT_SLOT(r) == RDCUMS_BP_SLOT_INIT,
          "blocks: before Init_Complete, free and with events, held");
    b.Busy = 1;
    r = RdcuMsBpBlockWhich(&b, 0x80, 1, 0, 1, 1);
    check(RDCUMS_BP_ACT(r) == RDCUMS_BP_ACT_NONE && !b.AfterDone, "blocks: a call while one is held gets nothing");
    b.Busy = 0;
    r = RdcuMsBpBlockWhich(&b, 0x80, 1, 1, 0, 0);
    check(RDCUMS_BP_ACT(r) == RDCUMS_BP_ACT_BLOCK && RDCUMS_BP_ACT_SLOT(r) == RDCUMS_BP_SLOT_AFTER && !b.ThreadDone,
          "blocks: the first call after Init_Complete held, whatever the critical section");
    r = RdcuMsBpBlockWhich(&b, 0x80, 1, 0, 0, 1);
    check(RDCUMS_BP_ACT(r) == RDCUMS_BP_ACT_NONE, "blocks: the next call of the system VM's thread not held");
    r = RdcuMsBpBlockWhich(&b, 0x80, 1, 0, 1, 1);
    check(RDCUMS_BP_ACT(r) == RDCUMS_BP_ACT_BLOCK && RDCUMS_BP_ACT_SLOT(r) == RDCUMS_BP_SLOT_THREAD,
          "blocks: the first call of another thread held");
    r = RdcuMsBpBlockWhich(&b, 0x80, 1, 0, 1, 1);
    check(RDCUMS_BP_ACT(r) == RDCUMS_BP_ACT_NONE, "blocks: another thread held once");
    memset(&b, 0, sizeof(b));
    r = RdcuMsBpBlockWhich(&b, 0x80, 1, 0, 1, 1);
    check(RDCUMS_BP_ACT_SLOT(r) == RDCUMS_BP_SLOT_AFTER && b.ThreadDone,
          "blocks: a first call after Init_Complete from another thread counts for both");
    r = RdcuMsBpBlockWhich(&b, 0x80, 1, 0, 1, 1);
    check(RDCUMS_BP_ACT(r) == RDCUMS_BP_ACT_NONE, "blocks: and no second hold for the thread");
    check(strcmp(RdcuMsBpSlotName(RDCUMS_BP_SLOT_INIT), "init") == 0 &&
          strcmp(RdcuMsBpSlotName(RDCUMS_BP_SLOT_AFTER), "after") == 0 &&
          strcmp(RdcuMsBpSlotName(RDCUMS_BP_SLOT_THREAD), "thread") == 0 && strcmp(RdcuMsBpSlotName(9), "none") == 0,
          "blocks: the slots' names");
}

static void testState(void)
{
    RDCUMS_BP_STATE s;

    memset(&s, 0, sizeof(s));
    check(RdcuMsBpState(&s, 0x10000000UL) == RDCUMS_BP_STATE_CHANGED, "state: the first read is a change");
    check(RdcuMsBpState(&s, 0x10000000UL) == RDCUMS_BP_STATE_SAME, "state: the same again");
    check(RdcuMsBpState(&s, 0x20000000UL) == RDCUMS_BP_STATE_CHANGED, "state: PREINITCOMPLETE a change");
    check(RdcuMsBpState(&s, 0x40000000UL) == (RDCUMS_BP_STATE_CHANGED | RDCUMS_BP_STATE_REACHED),
          "state: VXDINITCOMPLETED reached");
    check(RdcuMsBpState(&s, 0x50000000UL) == RDCUMS_BP_STATE_CHANGED, "state: reached once");
    memset(&s, 0, sizeof(s));
    check(RdcuMsBpState(&s, 0x00000000UL) == RDCUMS_BP_STATE_CHANGED, "state: 0 is a first state too");
    check(RdcuMsBpState(&s, 0x50000000UL) == (RDCUMS_BP_STATE_CHANGED | RDCUMS_BP_STATE_REACHED),
          "state: a later state than VXDINITCOMPLETED is its reach");
}

static void testGuards(void)
{
    RDCUMS_BP_DRIVE d;
    RDCUMS_BP_LINE l;
    RDCUMS_BP_PIT pit;

    RdcuMsBpDriveInit(&d, 0x80);
    check(RdcuMsBpSectorFits(&d), "sector: no 48h answer, read as 512");
    d.InfoOk = 1;
    check(RdcuMsBpSectorFits(&d), "sector: 48h with no size, read as 512");
    d.BytesPerSector = 512;
    check(RdcuMsBpSectorFits(&d), "sector: 512 bytes, read");
    d.BytesPerSector = 4096;
    check(!RdcuMsBpSectorFits(&d), "sector: 4096 bytes, not read");
    d.BytesPerSector = 2048;
    check(!RdcuMsBpSectorFits(&d), "sector: 2048 bytes, not read");
    d.Sector0Skipped = 1;
    RdcuMsBpScanLine(&l, &d);
    check(strstr(l.Text, " s0=skip-bps dos=") != 0, "sector: a skipped read named in the scan line");

    check(RdcuMsBpMayCall(1, 0), "reentry: entered once, VMM not reentered: services and holds allowed");
    check(!RdcuMsBpMayCall(2, 0), "reentry: the hook entered again: none");
    check(!RdcuMsBpMayCall(1, 1), "reentry: at interrupt time: none");
    check(!RdcuMsBpMayCall(0, 0), "reentry: a depth of 0 is no entry: none");

    RdcuMsBpPitInit(&pit);
    check(RdcuMsBpPitAdvance(&pit, 1000) == 0, "pit: the first read counts nothing");
    check(RdcuMsBpPitAdvance(&pit, 900) == 100 && RdcuMsBpPitAdvance(&pit, 900) == 100, "pit: down by 100, then none");
    check(RdcuMsBpPitAdvance(&pit, 950) == 100 + 900 + 50 + 1, "pit: a reload, the period estimated from the largest count");
    check(RdcuMsBpPitAdvance(&pit, 0x10000 + 940) == 1051 + 10, "pit: a count taken to its 16 bits");
    check(RdcuMsBpPitAdvance(&pit, 2000) == 1061 + 940 + 1, "pit: a reload to a count above the largest, the period grown");
    check(!RdcuMsBpSpinDone(&pit), "pit: far short of the spin");
    pit.Ticks = RDCUMS_BP_PIT_HZ / 1000UL * RDCUMS_BP_SPIN_MS - 1UL;
    check(!RdcuMsBpSpinDone(&pit), "pit: one clock short");
    pit.Ticks++;
    check(RdcuMsBpSpinDone(&pit), "pit: 200 ms of clocks, done");

    check(RdcuMsBpSpinSaysRun(3, 2, 0) && !RdcuMsBpSpinSaysRun(3, 0, 0) && !RdcuMsBpSpinSaysRun(0, 0, 0),
          "spin: held only when the event ran");
    check(!RdcuMsBpSpinSaysRun(3, 2, 1), "spin: an event ran but the time-out was then not set again: not held");

    {
        RDCUMS_BP_TX x;
        int wait, sig;

        /* the failure before the move: no signal, and no wait */
        memset(&x, 0, sizeof(x));
        sig = RdcuMsBpTxFailed(&x);
        wait = RdcuMsBpTxEnter(&x);
        check(!sig && !wait, "tx: a re-arm failed before the move to the hold: no wait without a live time-out");
        /* the move before the failure: the wait, ended by the failing time-out's signal */
        memset(&x, 0, sizeof(x));
        wait = RdcuMsBpTxEnter(&x);
        sig = RdcuMsBpTxFailed(&x);
        check(wait && sig, "tx: a re-arm failed after the move: the time-out signals the wait itself");
        memset(&x, 0, sizeof(x));
        check(RdcuMsBpTxEnter(&x) && x.Hold, "tx: no failure: the wait follows");
    }
    check(RdcuMsBpHoldTick(-150, 1) == RDCUMS_BP_HOLD_GOING, "hold: before its end, re-armed, going on");
    check(RdcuMsBpHoldTick(-150, 0) == RDCUMS_BP_HOLD_END_REARM, "hold: the time-out not set again, ended at once");
    check(RdcuMsBpHoldTick(RDCUMS_BP_BACKSTOP_MS - 1, 1) == RDCUMS_BP_HOLD_GOING, "hold: just short of the back-stop");
    check(RdcuMsBpHoldTick(RDCUMS_BP_BACKSTOP_MS, 1) == RDCUMS_BP_HOLD_END_BACKSTOP, "hold: the back-stop");
    check(RdcuMsBpHoldTick(RDCUMS_BP_BACKSTOP_MS + 5, 0) == RDCUMS_BP_HOLD_END_BACKSTOP,
          "hold: the back-stop before a failed re-arm");
}

static void testReturns(void)
{
    unsigned char pk[8] = { 0x10, 0, 1, 0, 0x34, 0x12, 0x00, 0x90 };
    unsigned char used[3] = { 0, 0, 0 };
    unsigned long a = 0;

    check(RdcuMsBpReadAddr(0x02, 1, 0x9000, 0x1234, 0, &a) && a == 0x90001234UL, "ret: 02h's buffer ES:BX");
    a = 0;
    check(RdcuMsBpReadAddr(0x42, 8, 0, 0, pk, &a) && a == 0x90001234UL, "ret: 42h's buffer from its packet");
    check(!RdcuMsBpReadAddr(0x02, 0, 0x9000, 0x1234, 0, &a), "ret: a read of no sector, none");
    check(!RdcuMsBpReadAddr(0x03, 1, 0x9000, 0x1234, 0, &a) && !RdcuMsBpReadAddr(0x08, 1, 0, 0, 0, &a),
          "ret: a write or another call, none");
    pk[4] = pk[5] = pk[6] = pk[7] = 0xFF;
    check(!RdcuMsBpReadAddr(0x42, 8, 0, 0, pk, &a), "ret: a flat 64-bit buffer, none");
    check(!RdcuMsBpReadAddr(0x42, 8, 0, 0, 0, &a), "ret: no packet, none");
    check(RdcuMsBpReadAddr(0x102, 1, 0x19000, 0x11234, 0, &a) && a == 0x90001234UL, "ret: AH and the words cut");
    check(RdcuMsBpSlotTake(used, 3) == 0 && RdcuMsBpSlotTake(used, 3) == 1 && RdcuMsBpSlotTake(used, 3) == 2 &&
          RdcuMsBpSlotTake(used, 3) == -1, "ret: the entries taken in turn, none when all are used");
    used[1] = 0;
    check(RdcuMsBpSlotTake(used, 3) == 1 && used[1] == 1, "ret: a freed entry taken again");
    {
        RDCUMS_BP_RETS r;
        unsigned long n = 0, ah = 0, buf = 0;
        int k1, k2, i, full = 1;

        memset(&r, 0, sizeof(r));
        k1 = RdcuMsBpRetPut(&r, 41, 0x42, 0x1000);
        k2 = RdcuMsBpRetPut(&r, 57, 0x02, 0);
        check(k1 >= 0 && k2 >= 0 && k1 != k2, "ret: two calls awaited in two entries");
        check(RdcuMsBpRetGet(&r, (unsigned long)k1, &n, &ah, &buf) && n == 41 && ah == 0x42 && buf == 0x1000,
              "ret: the held call's answer carries the number it was logged under, not a later call's");
        check(!RdcuMsBpRetGet(&r, (unsigned long)k1, &n, &ah, &buf), "ret: an entry answered once");
        check(RdcuMsBpRetGet(&r, (unsigned long)k2, &n, &ah, &buf) && n == 57 && ah == 0x02 && buf == 0,
              "ret: the other entry's own record");
        check(!RdcuMsBpRetGet(&r, RDCUMS_BP_RET_SLOTS, &n, &ah, &buf), "ret: an index past the entries, none");
        for (i = 0; i < (int)RDCUMS_BP_RET_SLOTS; i++) {
            if (RdcuMsBpRetPut(&r, (unsigned long)i, 2, 0) < 0) {
                full = 0;
            }
        }
        check(full && RdcuMsBpRetPut(&r, 99, 2, 0) == -1 && r.Lost == 1, "ret: entries all used, the call counted lost");
    }
}

static unsigned char ddt[27][31];
static unsigned int ddtFail, ddtReads;

static int testDdtRead(void *Context, unsigned int Seg, unsigned int Off,
                        unsigned char *Buf, unsigned int Count)
{
    unsigned long a = ((unsigned long)Seg << 4) + Off;
    unsigned int k = (unsigned int)((a - 0x1000UL) / 64UL);

    (void)Context;
    ddtReads++;
    if (a < 0x1000UL || (a - 0x1000UL) % 64UL != 0 || k >= 27U ||
        k == ddtFail || Count != 31U) {
        return 0;
    }
    memcpy(Buf, ddt[k], Count);
    return 1;
}

static void testDdtSet(unsigned int N)
{
    unsigned int i, j;

    ddtReads = 0;
    ddtFail = 99;
    memset(ddt, 0, sizeof(ddt));
    for (i = 0; i < N; i++) {
        unsigned int next = 0x1000U + (i + 1U) * 64U;

        ddt[i][0] = (unsigned char)next;
        ddt[i][1] = (unsigned char)(next >> 8);
        if (i + 1U == N) {
            memset(ddt[i], 0xFF, 4);
        }
        ddt[i][4] = 0x80;
        ddt[i][5] = (unsigned char)(i % 26U);
        for (j = 6; j < 31; j++) {
            ddt[i][j] = (unsigned char)(j * 7U + 1U + i);
        }
    }
}

static void testScanRecords(void)
{
    RDCUMS_BP_DRIVE d[2];
    RDCUMS_BI_DRIVE bi;
    RDCUMS_BM_DRIVE bm;
    unsigned char raw[80];
    unsigned int i, fn, fail, k;
    static const unsigned int offsets[12] = {0,2,3,5,6,8,10,11,13,15,17,21};
    static const unsigned int widths[12] = {2,1,2,1,2,2,1,2,2,2,4,4};

    RdcuMsBpDriveInit(&d[0], 0x80);
    RdcuMsBpDriveInit(&d[1], 0x81);
    RdcuMsBpCopyBi(d, &bi);
    RdcuMsBpCopyBm(d, &bm);
    check(bi.Geom.Failed && bi.Type.Failed && bi.Ext.Failed && bi.InfoFailed,
          "scan: unasked answers failed");
    check(!bm.Complete && bm.DosCount == 0, "scan: unwalked list incomplete");
    for (fail = 0; fail < 2; fail++) {
        for (fn = 0; fn < 3; fn++) {
            unsigned int f = fn == 0 ? 8U : (fn == 1 ? 0x15U : 0x41U);
            RDCUMS_BI_ANSWER *a;

            RdcuMsBpAnswer(d, f, 0xA512 + (fn << 8), 0xAA55, 0xC3FE, 0xE280, (int)fail);
            RdcuMsBpCopyBi(d, &bi);
            a = fn == 0 ? &bi.Geom : (fn == 1 ? &bi.Type : &bi.Ext);
            check(a->Ah == 0xA5 + fn && a->Bx == 0xAA55 && a->Cx == 0xC3FE &&
                  a->Dx == 0xE280 && a->Failed == (int)fail, "scan: raw register answer");
        }
    }
    RdcuMsBpCopyBi(d, &bi);
    check(bi.Geom.Ah == 0xA5 && bi.Type.Ah == 0xA6 && bi.Ext.Ah == 0xA7,
          "scan: separate answer records retained");
    RdcuMsBpAnswer(d, 8, 0, 0, 0xC3FE, 0xE280, 0);
    RdcuMsBpAnswer(d, 0x41, 0x3000, 0xAA55, 7, 0, 0);
    check(d->Ext && d->ExtVersion == 0x30 && d->ExtSupport == 7, "scan: extensions decoded");
    RdcuMsBpCopyBi(d, &bi);
    check(bi.Cyls == 964 && bi.Heads == 227 && bi.Spt == 62, "scan: geometry copied");
    RdcuMsBpAnswer(d, 8, 0x0100, 0, 0xFFFF, 0xFFFF, 0);
    check(!d->GeomOk && !d->Cyls && !d->Heads && !d->Spt, "scan: failed geometry cleared");
    RdcuMsBpAnswer(d, 8, 0, 0, 0xC3FE, 0xE280, 0);
    RdcuMsBpAnswer(d, 0x41, 0x3000, 0x55AA, 7, 0, 0);
    check(!d->Ext, "scan: extension signature required");
    for (i = 0; i < sizeof(raw); i++) {
        raw[i] = (unsigned char)(i * 3U + 1U);
    }
    raw[0] = 66; raw[1] = 0;
    for (fail = 0; fail < 2; fail++) {
        RdcuMsBpInfoAnswer(d, 0x7E00, (int)fail, raw, sizeof(raw));
        RdcuMsBpCopyBi(d, &bi);
        check(!memcmp(bi.Info, raw, 66) && bi.InfoAh == 0x7E &&
              bi.InfoFailed == (int)fail, "scan: raw EDD buffer and status copied");
        check(d->InfoSize == 66 && d->InfoOk == !fail, "scan: EDD size and failure");
        if (!fail) {
            RdcuMsBpCopyBm(d, &bm);
            check(bi.SectorsLow == 0x3A373431UL && bi.SectorsHigh == 0x4643403DUL &&
                  bm.CountLow == bi.SectorsLow && bm.CountHigh == bi.SectorsHigh &&
                  bm.BytesPerSector == 0x4C49 && bm.HasEdd == 1, "scan: EDD count copied");
        }
    }
    RdcuMsBpInfoAnswer(d, 0, 0, raw, 1);
    check(d->InfoFailed && !d->InfoOk && d->Info[1] == 0, "scan: short raw answer");
    RdcuMsBpInfoAnswer(d, 0, 0, raw, 26);
    check(!d->InfoOk && !d->SectorsLow, "scan: truncated EDD not decoded");
    raw[0] = 70;
    RdcuMsBpInfoAnswer(d, 0, 0, raw, sizeof(raw));
    check(!d->InfoOk && d->InfoSize == 70, "scan: raw EDD capped at 66 bytes");
    raw[0] = 26;
    RdcuMsBpInfoAnswer(d, 0, 0, raw, 26);
    RdcuMsBpCopyBm(d, &bm);
    check(bm.HasEdd == 1 && d->InfoOk, "scan: short EDD size count available");
    testDdtSet(1);
    RdcuMsBpDosWalk(d, 2, 0, 0x1000, testDdtRead, 0);
    RdcuMsBpCopyBm(d, &bm);
    check(bm.Number == 0x80 && bm.Has08 == 1 && bm.Cylinders == 964 &&
          bm.Heads == 227 && bm.Spt == 62 && bm.Complete && bm.DosCount == 1,
          "scan: matching record copied");
    for (i = 0; i < 12; i++) {
        unsigned long want = 0;

        for (k = 0; k < widths[i]; k++) {
            want |= (unsigned long)ddt[0][6 + offsets[i] + k] << (8U * k);
        }
        check(bm.Dos[0].Field[i + 1] == want, "scan: DDT BPB field offset");
    }
    check(!bm.Dos[0].Fat32Present, "scan: FAT16 has no extended fields");
    ddt[0][17] = ddt[0][18] = 0;
    RdcuMsBpDosWalk(d, 2, 0, 0x1000, testDdtRead, 0);
    RdcuMsBpCopyBm(d, &bm);
    check(!bm.Dos[0].Fat32Present && bm.Dos[0].Field[RDCUMS_BM_FAT16] == 0,
          "scan: unconfirmed FAT32 DDT remains unknown");
    for (i = RDCUMS_BM_FAT32; i < RDCUMS_BM_FIELDS; i++) {
        check(bm.Dos[0].Field[i] == 0, "scan: no guessed FAT32 fields");
    }
    testDdtSet(8);
    RdcuMsBpDosWalk(d, 2, 0, 0x1000, testDdtRead, 0);
    check(d[0].DosComplete && d[0].BpbCount == 8 && d[0].Dos == 8 &&
          d[0].Letters == 255 && ddtReads == 8, "scan: eight DOS drives accepted");
    RdcuMsBpCopyBm(d, &bm);
    for (i = 0; i < 8; i++) {
        check(!memcmp(&bm.Dos[i], &d[0].Bpb[i], sizeof(bm.Dos[i])), "scan: all BPBs copied");
    }
    testDdtSet(9);
    RdcuMsBpDosWalk(d, 2, 0, 0x1000, testDdtRead, 0);
    RdcuMsBpCopyBm(d, &bm);
    check(!bm.Complete && bm.DosCount == 8 && d[0].Dos == 9 && d[1].DosComplete,
          "scan: ninth drive invalidates only its BIOS list");
    testDdtSet(26);
    for (i = 0; i < 26; i++) { ddt[i][4] = 0x82; }
    RdcuMsBpDosWalk(d, 2, 0, 0x1000, testDdtRead, 0);
    check(d[0].DosComplete && d[1].DosComplete && ddtReads == 26,
          "scan: 26 tables then terminator accepted");
    testDdtSet(27);
    RdcuMsBpDosWalk(d, 2, 0, 0x1000, testDdtRead, 0);
    check(!d[0].DosComplete && !d[1].DosComplete && ddtReads == 26,
          "scan: more than 26 tables truncated");
    testDdtSet(2);
    ddt[1][0] = 0; ddt[1][1] = 0x10; ddt[1][2] = ddt[1][3] = 0;
    RdcuMsBpDosWalk(d, 2, 0, 0x1000, testDdtRead, 0);
    check(!d[0].DosComplete && !d[1].DosComplete && ddtReads == 2, "scan: loop refused before reread");
    testDdtSet(2);
    ddt[1][0] = 0xF0; ddt[1][1] = 0x0F; ddt[1][2] = 1; ddt[1][3] = 0;
    RdcuMsBpDosWalk(d, 2, 0, 0x1000, testDdtRead, 0);
    check(!d[0].DosComplete && !d[1].DosComplete && ddtReads == 2,
          "scan: segment alias cycle refused");
    testDdtSet(2); ddtFail = 1;
    RdcuMsBpDosWalk(d, 2, 0, 0x1000, testDdtRead, 0);
    check(!d[0].DosComplete && !d[1].DosComplete, "scan: unreadable invalidates every list");
    check(d[0].BpbCount + d[1].BpbCount == 1U && ddtReads == 2,
          "scan: the walk stops at the unreadable table, nothing taken from it");
    testDdtSet(1);
    RdcuMsBpDosWalk(d, 2, 0xFFFF, 0xFFFF, testDdtRead, 0);
    check(d[0].DosComplete && d[1].DosComplete && !ddtReads && !d[0].BpbCount,
          "scan: empty list terminates without reading");
    testDdtSet(1);
    RdcuMsBpDosWalk(d, 2, 0x853D, 0xFFFF, testDdtRead, 0);
    check(d[0].DosComplete && d[1].DosComplete && !ddtReads && !d[0].BpbCount,
          "scan: an FFFFh offset ends the list whatever its segment");
    testDdtSet(1); ddt[0][5] = 26;
    RdcuMsBpDosWalk(d, 2, 0, 0x1000, testDdtRead, 0);
    check(!d[0].DosComplete && !d[1].DosComplete, "scan: invalid DOS number incomplete");
    testDdtSet(1);
    RdcuMsBpDosWalk(d, 2, 0, 0x1000, 0, 0);
    check(!d[0].DosComplete && !d[1].DosComplete && !ddtReads,
          "scan: missing memory reader incomplete");
    RdcuMsBpDosWalk(d, 2, 0, 0, testDdtRead, 0);
    check(!d[0].DosComplete && !d[1].DosComplete, "scan: null chain incomplete");
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcumsbtBody)
{
    testLine();
    testCrc();
    testScan();
    testScanRecords();
    testCalls();
    testSample();
    testBlocks();
    testState();
    testGuards();
    testReturns();
    printf("rdcumsbt: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
