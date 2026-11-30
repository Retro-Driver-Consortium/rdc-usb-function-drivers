/*
 * rdcumsbi.c - host tests of the pure INT 13h answers, record 0049.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include <string.h>
#include "rdcumsbi.h"

static int checks, failures, reads, writes, denied, badaccess;
static unsigned char memory[0x10FFF0UL];
static unsigned long denyread, denywrite;
static RDCUMS_BI_REGS r, saved;
static RDCUMS_BI_DRIVE d;
static RDCUMS_BI_ACTION a;
static RDCUMS_BI_MEM m;
static unsigned int status;

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failures++;
        printf("FAIL: %s\n", what);
    }
}

static int accessRange(unsigned int seg, unsigned int off, unsigned int n)
{
    unsigned long p = (unsigned long)seg * 16UL + off;
    return seg <= 0xFFFFU && off <= 0xFFFFU && p < sizeof(memory) && n <= sizeof(memory) - p;
}

static int readmem(void *context, unsigned int seg, unsigned int off,
                   unsigned char *b, unsigned int n)
{
    unsigned long p = (unsigned long)seg * 16UL + off;
    (void)context;
    reads++;
    if (!accessRange(seg, off, n)) {
        badaccess++;
        return 0;
    }
    if (p == denyread) {
        denied++;
        return 0;
    }
    memcpy(b, memory + p, n);
    return 1;
}

static int writemem(void *context, unsigned int seg, unsigned int off,
                    const unsigned char *b, unsigned int n)
{
    unsigned long p = (unsigned long)seg * 16UL + off;
    (void)context;
    writes++;
    if (!accessRange(seg, off, n)) {
        badaccess++;
        return 0;
    }
    if (p == denywrite) {
        denied++;
        return 0;
    }
    memcpy(memory + p, b, n);
    return 1;
}

static void word(unsigned long p, unsigned int v)
{
    memory[p] = (unsigned char)v;
    memory[p + 1] = (unsigned char)(v >> 8);
}

static void number(unsigned long p, unsigned long v)
{
    unsigned int i;
    for (i = 0; i < 4; i++) {
        memory[p + i] = (unsigned char)(v >> (8 * i));
    }
}

static void setup(unsigned int fn)
{
    unsigned int i;
    memset(&d, 0, sizeof(d));
    memset(&r, 0, sizeof(r));
    memset(&a, 0xA5, sizeof(a));
    memset(memory + 0x1000, 0xA5, 128);
    d.Cyls = 1024;
    d.Heads = 16;
    d.Spt = 63;
    d.SectorsLow = 1032192UL;
    d.Geom.Cx = 0xFFFF;
    d.Geom.Dx = 0x0F81;
    d.Type.Ah = 3;
    d.Type.Cx = 0x0012;
    d.Type.Dx = 0x3456;
    d.Ext.Ah = 0x30;
    d.Ext.Bx = 0xAA55;
    d.Ext.Cx = 7;
    for (i = 0; i < 66; i++) {
        d.Info[i] = (unsigned char)(i + 1);
    }
    d.Info[0] = 66;
    d.Info[1] = 0;
    r.Ax = (unsigned short)((fn << 8) | 1);
    r.Bx = 0x2000;
    r.Cx = 1;
    r.Dx = 0x80;
    r.Si = 0;
    r.Di = 0x6789;
    r.Ds = 0x100;
    r.Es = 0x200;
    r.Flags = 0xA654;
    m.Context = 0;
    m.Read = readmem;
    m.Write = writemem;
    reads = writes = denied = badaccess = 0;
    denyread = denywrite = 0xFFFFFFFFUL;
    memory[0x1000] = 16;
    memory[0x1001] = 0;
    word(0x1002, 1);
    word(0x1004, 0x2000);
    word(0x1006, 0x200);
    number(0x1008, 0);
    number(0x100C, 0);
}

static void begin(unsigned int last, int busy, int gone)
{
    saved = r;
    status = RdcuMsBiBegin(&r, &d, last, busy, gone, &m, &a);
    check(!badaccess, "no unchecked callback access");
    if (a.Kind != RDCUMS_BI_NONE) {
        check(!memcmp(&r, &saved, sizeof(r)), "pending request preserves all registers");
    }
}

static void registers(unsigned int ah, unsigned int al, int cf)
{
    check(r.Ax == (unsigned short)((ah << 8) | al), "AH and AL");
    check(r.Flags == (unsigned short)((saved.Flags & 0xFFFEU) | (cf ? 1U : 0U)),
          "CF exact and other flags preserved");
    check(r.Ds == saved.Ds && r.Es == saved.Es && r.Si == saved.Si && r.Di == saved.Di,
          "segment and index registers preserved");
}

static void answer(unsigned int ah, unsigned int al, int cf)
{
    check(status == ah, "status for the BIOS data area");
    registers(ah, al, cf);
}

static void queryAnswer(unsigned int last, unsigned int ah, unsigned int al, int cf)
{
    check(status == last, "query preserves last status for the BIOS data area");
    registers(ah, al, cf);
}

static void error(unsigned int ah)
{
    check(a.Kind == RDCUMS_BI_NONE, "rejected without transfer");
    answer(ah, 0, 1);
}

static void end(unsigned int done, unsigned int result, unsigned int ah)
{
    status = RdcuMsBiEnd(&r, &a, &m, done, result);
    answer(ah, done, ah != 0);
    check(a.Kind == RDCUMS_BI_NONE && !badaccess, "completion consumed safely");
    check(r.Bx == saved.Bx && r.Cx == saved.Cx && r.Dx == saved.Dx,
          "completion preserves address registers");
}

static void simple(void)
{
    unsigned int fn, last, cf;
    for (fn = 0; fn < 256; fn++) {
        if (fn == 0 || fn == 0x0C || fn == 0x0D || fn == 0x10 || fn == 0x11 || fn == 0x47) {
            setup(fn);
            r.Flags |= 1;
            begin(0xCC, 0, 0);
            answer(0, 1, 0);
            check(a.Kind == 0 && !reads && !writes, "no-op has no memory access");
            check(r.Bx == saved.Bx && r.Cx == saved.Cx && r.Dx == saved.Dx, "no-op preserves registers");
        } else if (fn != 1 && fn != 2 && fn != 3 && fn != 4 && fn != 8 && fn != 0x15 &&
                   fn != 0x41 && fn != 0x42 && fn != 0x43 && fn != 0x44 && fn != 0x48) {
            setup(fn);
            begin(0, 0, 0);
            answer(1, 1, 1);
            check(a.Kind == 0 && !reads && !writes, "unsupported function");
        }
    }
    for (last = 0; last < 256; last++) {
        for (cf = 0; cf < 2; cf++) {
            setup(1);
            r.Flags = (unsigned short)(r.Flags | cf);
            begin(last, 0, 0);
            answer(last, 1, last != 0);
        }
    }
    for (fn = 0; fn < 256; fn++) {
        setup(fn);
        begin(0, 1, 1);
        if (fn == 8 || fn == 0x15 || fn == 0x41 || fn == 0x48) {
            queryAnswer(0, 0xAA, 1, 1);
        } else {
            answer(0xAA, 1, 1);
        }
        check(!reads && !writes && a.Kind == 0, "busy precedes all memory and gone");
        setup(fn);
        begin(0, 0, 1);
        if (fn == 8 || fn == 0x15 || fn == 0x41 || fn == 0x48) {
            queryAnswer(0, 0x80, 1, 1);
        } else {
            answer(0x80, 1, 1);
        }
        check(!reads && !writes && a.Kind == 0, "gone precedes all memory");
    }
}

static void replay(void)
{
    unsigned int fn, failed;
    for (fn = 0; fn < 3; fn++) {
        for (failed = 0; failed < 2; failed++) {
            RDCUMS_BI_ANSWER *v;
            setup(fn == 0 ? 8 : (fn == 1 ? 0x15 : 0x41));
            v = fn == 0 ? &d.Geom : (fn == 1 ? &d.Type : &d.Ext);
            r.Flags |= 1;
            v->Failed = (int)failed;
            if (failed && fn != 2) {
                v->Ah = 0x20;
            }
            if (fn == 2) {
                r.Bx = 0x55AA;
            }
            begin(0x10, 0, 0);
            queryAnswer(0x10, v->Ah, 1, fn == 0 ? (failed || v->Ah != 0) : (int)failed);
            check(r.Cx == v->Cx, "replay CX");
            check(fn == 2 ? (r.Bx == v->Bx && r.Dx == saved.Dx) :
                  (r.Dx == v->Dx && r.Bx == saved.Bx), "replay BX or DX only");
            check(!reads && !writes && !a.Kind, "replay without transfer");
        }
    }
    setup(0x41);
    begin(0x10, 0, 0);
    queryAnswer(0x10, 1, 1, 1);
    check(r.Bx == saved.Bx && r.Cx == saved.Cx, "extension signature required");
}

static void chs(void)
{
    unsigned int fn, i;
    static const unsigned int counts[] = {0, 1, 127, 128};
    for (fn = 2; fn <= 4; fn++) {
        for (i = 0; i < 4; i++) {
            setup(fn);
            r.Ax = (unsigned short)((fn << 8) | counts[i]);
            r.Es = 0;
            r.Bx = 0;
            begin(0, 0, 0);
            if (i == 0 || i == 3) {
                error(4);
            } else {
                check(a.Kind == fn - 1 && a.Count == counts[i] && !a.LbaLow && !a.LbaHigh,
                      "CHS action and count");
                check(a.Seg == 0 && a.Off == 0 && !reads && !writes, "CHS buffer and no access");
                end(counts[i], RDCUMS_BI_OK, 0);
            }
        }
        for (i = 0; i < 4; i++) {
            setup(fn);
            if (i == 0) { r.Cx = 0; }
            if (i == 1) { d.Spt = 32; r.Cx = 33; }
            if (i == 2) { r.Dx = 0x1080; }
            if (i == 3) { d.Cyls = 1; r.Cx = 0x0101; }
            begin(0, 0, 0);
            error(4);
        }
        setup(fn);
        r.Cx = 0xFFFF;
        r.Dx = 0x0F80;
        begin(0, 0, 0);
        check(a.LbaLow == d.SectorsLow - 1 && a.Kind == fn - 1, "CHS high cylinder bits and exact end");
        end(1, RDCUMS_BI_OK, 0);
        setup(fn);
        r.Cx = 0xFFFF;
        r.Dx = 0x0F80;
        r.Ax++;
        begin(0, 0, 0);
        error(4);
        setup(fn);
        d.SectorsLow = 0;
        begin(0, 0, 0);
        error(4);
        setup(fn);
        r.Cx = 0;
        d.SectorsHigh = 1;
        begin(0, 0, 0);
        error(4);
        setup(fn);
        d.SectorsLow = 0;
        d.SectorsHigh = 1;
        begin(0, 0, 0);
        check(a.Kind == fn - 1, "CHS range on a large disk");
        end(1, RDCUMS_BI_OK, 0);
        setup(fn);
        r.Es = 1;
        r.Bx = 0xFDF0;
        begin(0, 0, 0);
        check(a.Kind == fn - 1 && a.Seg == 1 && a.Off == 0xFDF0, "physical boundary exact end");
        end(1, RDCUMS_BI_OK, 0);
        setup(fn);
        r.Es = 1;
        r.Bx = 0xFDF1;
        begin(0, 0, 0);
        if (fn == 4) {
            check(a.Kind == RDCUMS_BI_VERIFY, "verify has no buffer boundary");
            end(1, RDCUMS_BI_READ_FAILED, 0x10);
        } else {
            error(9);
        }
        setup(fn);
        r.Ax = (unsigned short)((fn << 8) | 3);
        begin(0, 0, 0);
        check(a.Kind == fn - 1 && a.Count == 3, "partial CHS request");
        end(2, fn == 3 ? RDCUMS_BI_WRITE_FAILED : RDCUMS_BI_READ_FAILED, fn == 3 ? 0xCC : 0x10);
    }
}

static void packets(void)
{
    unsigned int fn, i;
    for (fn = 0x42; fn <= 0x44; fn++) {
        for (i = 0; i < 11; i++) {
            setup(fn);
            if (i == 0) { memory[0x1000] = 15; }
            if (i == 1) { word(0x1002, 0); }
            if (i == 2) { word(0x1002, 128); }
            if (i == 3) { number(0x1004, 0xFFFFFFFFUL); }
            if (i == 4) { number(0x1008, d.SectorsLow); }
            if (i == 5) { number(0x1008, d.SectorsLow - 1); word(0x1002, 2); }
            if (i == 6) { number(0x100C, 1); }
            if (i == 7) { denyread = 0x1000; }
            if (i == 8) { r.Ds = 0xFFFF; r.Si = 0xFFF1; }
            if (i == 9) { r.Ds = 0xFFFF; r.Si = 0xFFFF; }
            if (i == 10) { word(0x1002, 256); }
            begin(0, 0, 0);
            error(i >= 4 && i <= 6 ? 4 : 1);
            check(i < 7 || i == 10 ? (writes == 1 && !memory[0x1002] && !memory[0x1003]) : !writes,
                  "rejected packet count cleared only after checked read");
            if (i == 8 || i == 9) { check(!reads, "invalid packet address never read"); }
        }
        for (i = 0; i < 2; i++) {
            setup(fn);
            word(0x1002, i ? 127 : 1);
            number(0x1008, d.SectorsLow - (i ? 127 : 1));
            begin(0, 0, 0);
            check(a.Kind == fn - 0x41 && a.Count == (i ? 127U : 1U), "packet count at limits");
            check(a.LbaLow == d.SectorsLow - a.Count && a.LbaHigh == 0 &&
                  a.Seg == 0x200 && a.Off == 0x2000, "packet fields and exact range end");
            end(i ? 126 : 1, RDCUMS_BI_OK, 0);
            check(memory[0x1002] == (i ? 126 : 1) && !memory[0x1003], "packet completion count");
        }
        setup(fn);
        d.SectorsHigh = 2;
        d.SectorsLow = 0;
        number(0x100C, 1);
        number(0x1008, 0xFFFFFFFFUL);
        begin(0, 0, 0);
        check(a.Kind == fn - 0x41 && a.LbaHigh == 1 && a.LbaLow == 0xFFFFFFFFUL,
              "64-bit subtraction with low-word borrow");
        end(1, RDCUMS_BI_OK, 0);
        setup(fn);
        d.SectorsHigh = d.SectorsLow = 0xFFFFFFFFUL;
        number(0x100C, 0xFFFFFFFFUL);
        number(0x1008, 0xFFFFFFFEUL);
        word(0x1002, 2);
        begin(0, 0, 0);
        error(4);
        setup(fn);
        word(0x1002, 3);
        begin(0, 0, 0);
        end(2, fn == 0x43 ? RDCUMS_BI_WRITE_FAILED : RDCUMS_BI_READ_FAILED, fn == 0x43 ? 0xCC : 0x10);
        check(memory[0x1002] == 2 && !memory[0x1003], "partial packet count");
        setup(fn);
        begin(0, 0, 0);
        denywrite = 0x1002;
        end(1, RDCUMS_BI_OK, 1);
        setup(fn);
        number(0x1004, 0xFFFFFE00UL);
        begin(0, 0, 0);
        check(a.Kind == fn - 0x41, "transfer last byte below V86 ceiling");
        end(1, RDCUMS_BI_OK, 0);
        setup(fn);
        number(0x1004, 0xFFFFFE01UL);
        begin(0, 0, 0);
        if (fn == 0x44) {
            check(a.Kind == RDCUMS_BI_VERIFY, "packet verify has no buffer access");
        } else {
            error(1);
        }
        setup(fn);
        begin(0, 0, 0);
        status = RdcuMsBiEnd(&r, &a, &m, 128, RDCUMS_BI_OK);
        answer(0, 1, 0);
        check(memory[0x1002] == 1 && !memory[0x1003], "completion count clamped to request");
        setup(fn);
        r.Si = 0xFFFF;
        memcpy(memory + 0x10FFF, memory + 0x1000, 16);
        begin(0, 0, 0);
        check(a.Kind == fn - 0x41, "packet offset continuation");
        end(1, RDCUMS_BI_OK, 0);
        check(memory[0x11001] == 1 && !memory[0x11002], "packet count offset continuation");
        setup(fn);
        r.Ds = 0xFFFF;
        r.Si = 0xFFF0;
        memcpy(memory + 0x10FFE0, memory + 0x1000, 16);
        begin(0, 0, 0);
        check(a.Kind == fn - 0x41, "packet exact V86 end");
        end(1, RDCUMS_BI_OK, 0);
        check(memory[0x10FFE2] == 1, "packet count above one megabyte");
    }
}

static void info(void)
{
    unsigned int i, n;
    static const unsigned int sizes[] = {0, 25, 26, 30, 66, 100, 256, 65535};
    for (i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
        setup(0x48);
        word(0x1000, sizes[i]);
        begin(0x10, 0, 0);
        if (sizes[i] < 26) {
            queryAnswer(0x10, 1, 1, 1);
            check(!writes, "short info buffer refused");
        } else {
            n = sizes[i] < 66 ? sizes[i] : 66;
            queryAnswer(0x10, 0, 1, 0);
            check(writes == 1 && memory[0x1000] == n && !memory[0x1001], "info returned size");
            check(!memcmp(memory + 0x1002, d.Info + 2, n - 2) && memory[0x1000 + n] == 0xA5,
                  "info content and exact copy bound");
        }
    }
    setup(0x48);
    d.Info[0] = 26;
    word(0x1000, 66);
    begin(0x10, 0, 0);
    queryAnswer(0x10, 0, 1, 0);
    check(memory[0x1000] == 26 && memory[0x101A] == 0xA5, "scan shorter than caller");
    setup(0x48);
    d.Info[0] = 100;
    word(0x1000, 100);
    begin(0x10, 0, 0);
    check(memory[0x1000] == 66 && memory[0x1042] == 0xA5, "scan bounded by stored bytes");
    setup(0x48);
    d.Info[0] = 25;
    word(0x1000, 66);
    begin(0x10, 0, 0);
    queryAnswer(0x10, 1, 1, 1);
    setup(0x48);
    d.InfoFailed = 1;
    d.InfoAh = 0x20;
    begin(0x10, 0, 0);
    queryAnswer(0x10, 0x20, 1, 1);
    check(!reads && !writes, "failed scan replayed without buffer access");
    setup(0x48);
    denyread = 0x1000;
    begin(0x10, 0, 0);
    queryAnswer(0x10, 1, 1, 1);
    setup(0x48);
    word(0x1000, 66);
    denywrite = 0x1000;
    begin(0x10, 0, 0);
    queryAnswer(0x10, 1, 1, 1);
    setup(0x48);
    r.Ds = 0xFFFF;
    r.Si = 0xFFFF;
    begin(0x10, 0, 0);
    queryAnswer(0x10, 1, 1, 1);
    check(!reads, "info size address checked before read");
    setup(0x48);
    r.Ds = 0xFFFF;
    r.Si = 0xFFF0;
    word(0x10FFE0, 66);
    begin(0x10, 0, 0);
    queryAnswer(0x10, 1, 1, 1);
    check(!writes, "info full copy address checked");
}

/* Pass each return to the next call as the hook does for the drive and
   40:74h. A query must not hide the failed read from the following 01h. */
static void queryStatus(void)
{
    static const unsigned int functions[] = {0x15, 0x08, 0x41, 0x48};
    unsigned int i, mode, last, ah;
    int cf;

    for (i = 0; i < 4; i++) {
        for (mode = 0; mode < 4; mode++) {
            setup(2);
            begin(0, 0, 0);
            check(a.Kind == RDCUMS_BI_READ, "read before status query");
            end(0, RDCUMS_BI_READ_FAILED, 0x10);
            last = status;
            r.Ax = (unsigned short)((functions[i] << 8) | 1);
            r.Bx = 0x55AA;
            word(0x1000, 66);
            ah = i == 0 ? 3U : (i == 2 ? 0x30U : 0U);
            cf = 0;
            if (mode == 1) {
                d.Geom.Ah = d.Type.Ah = d.Ext.Ah = d.InfoAh = 0x20;
                d.Geom.Failed = d.Type.Failed = d.Ext.Failed = d.InfoFailed = 1;
                ah = 0x20;
                cf = 1;
            } else if (mode >= 2) {
                ah = mode == 2 ? 0xAAU : 0x80U;
                cf = 1;
            }
            begin(last, mode == 2, mode >= 2);
            queryAnswer(0x10, ah, 1, cf);
            check(a.Kind == RDCUMS_BI_NONE, "query completes immediately");
            last = status;
            r.Ax = 0x0101;
            begin(last, 0, 0);
            answer(0x10, 1, 1);
        }
    }
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcumsbiBody)
{
    check(RdcuMsBiRange(0xFFFF, 0xFFFF, 1), "last V86 byte");
    check(!RdcuMsBiRange(0xFFFF, 0xFFFF, 2), "V86 end exceeded");
    check(!RdcuMsBiRange(0xFFFF, 0x10000, 0), "V86 start at ceiling");
    check(!RdcuMsBiRange(0, 0, 0xFFFFFFFFUL), "length cannot wrap");
    check(!RdcuMsBiRange(0x10000, 0, 1) && !RdcuMsBiRange(0, 0x10000, 1), "segment and offset width");
    simple();
    replay();
    chs();
    packets();
    info();
    queryStatus();
    printf("rdcumsbi: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
