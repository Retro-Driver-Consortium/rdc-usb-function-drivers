/*
 * rdcumsbs.c - host tests of one served INT 13h call, record 0049.
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include <stdio.h>
#include <string.h>
#include "rdcumsbs.h"

#define SECTORS 32U
static unsigned char memory[0x110000UL], disk[SECTORS * 512U], bounce[4096];
static RDCUMS_BS_STATE state;
static RDCUMS_BS_OPS ops;
static RDCUMS_BI_DRIVE drive;
static RDCUMS_BI_REGS regs;
static unsigned int preps[8], results[8], amounts[8];
static unsigned int prepares, ios, reads, writes, status, slot;
static unsigned long denyread, denywrite;
static int checks, failures;

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) { failures++; printf("FAIL: %s\n", what); }
}

static int range(unsigned int seg, unsigned int off, unsigned int n)
{
    unsigned long p = (unsigned long)seg * 16UL + off;
    return seg <= 0xFFFFU && off <= 0xFFFFU &&
           p < 0x10FFF0UL && n <= 0x10FFF0UL - p;
}

static int readmem(void *ctx, unsigned int seg, unsigned int off,
                   unsigned char *b, unsigned int n)
{
    unsigned long p = (unsigned long)seg * 16UL + off;
    check(ctx == &state, "memory read context");
    reads++;
    if (!range(seg, off, n) || p == denyread) { return 0; }
    memcpy(b, memory + p, n);
    return 1;
}

static int writemem(void *ctx, unsigned int seg, unsigned int off,
                    const unsigned char *b, unsigned int n)
{
    unsigned long p = (unsigned long)seg * 16UL + off;
    check(ctx == &state, "memory write context");
    writes++;
    if (!range(seg, off, n) || p == denywrite) { return 0; }
    memcpy(memory + p, b, n);
    return 1;
}

static unsigned int prepare(void *ctx, unsigned int d)
{
    unsigned int i = prepares++;
    check(ctx == &state && d == slot && i < 8, "prepare arguments");
    return preps[i < 8 ? i : 7];
}

static unsigned int io(void *ctx, unsigned int d, unsigned int kind,
                       unsigned long low, unsigned long high,
                       unsigned int count, unsigned int *done)
{
    unsigned int i = ios++, n;
    check(ctx == &state && d == slot && i < 8, "io context and drive");
    check(prepares != 0, "prepare precedes io");
    check(low == 2 && high == 0 && count == 2, "io address and count");
    check(kind == ((regs.Ax >> 8) >= 0x42U ? (regs.Ax >> 8) - 0x41U : (regs.Ax >> 8) - 1U), "io kind");
    n = amounts[i < 8 ? i : 7];
    *done = n;
    if (n > count) { n = count; }
    if (high != 0 || low >= SECTORS || n > SECTORS - low) { return RDCUMS_BS_IO_ERROR; }
    if (kind == RDCUMS_BI_READ) { memcpy(bounce, disk + low * 512UL, n * 512U); }
    if (kind == RDCUMS_BI_WRITE) { memcpy(disk + low * 512UL, bounce, n * 512U); }
    return results[i < 8 ? i : 7];
}

static void word(unsigned long p, unsigned int n)
{
    memory[p] = (unsigned char)n;
    memory[p + 1] = (unsigned char)(n >> 8);
}

static void callregs(unsigned int fn)
{
    memset(&regs, 0, sizeof(regs));
    regs.Ax = (unsigned short)((fn << 8) | 2);
    regs.Bx = 0x55AA;
    regs.Cx = 3;
    regs.Dx = 0x80;
    regs.Es = 0x300;
    regs.Ds = 0x100;
    regs.Flags = 0xA654;
    if (fn < 0x40) { regs.Bx = 0; }
    memset(memory + 0x1000, 0, 66);
    memory[0x1000] = 16;
    word(0x1002, 2);
    word(0x1004, 0);
    word(0x1006, 0x300);
    memory[0x1008] = 2;
    if (fn == 0x48) { word(0x1000, 66); }
}

static void setup(unsigned int fn)
{
    unsigned int i;
    memset(&drive, 0, sizeof(drive));
    memset(memory, 0xA5, sizeof(memory));
    memset(bounce, 0xCC, sizeof(bounce));
    for (i = 0; i < sizeof(disk); i++) { disk[i] = (unsigned char)(i * 13U + i / 512U); }
    RdcuMsBsInit(&state);
    for (i = 0; i < 8; i++) { preps[i] = RDCUMS_BS_READY; results[i] = RDCUMS_BS_IO_OK; amounts[i] = 2; }
    prepares = ios = reads = writes = slot = 0;
    denyread = denywrite = 0xFFFFFFFFUL;
    drive.Cyls = 2; drive.Heads = 2; drive.Spt = 8;
    drive.SectorsLow = SECTORS;
    drive.Type.Ah = 3; drive.Ext.Ah = 0x30; drive.Ext.Bx = 0xAA55;
    drive.Info[0] = 66;
    ops.Context = &state; ops.Prepare = prepare; ops.Io = io;
    ops.Bounce = bounce; ops.BounceBytes = sizeof(bounce);
    ops.Mem.Context = &state; ops.Mem.Read = readmem; ops.Mem.Write = writemem;
    callregs(fn);
}

static void serve(int nested)
{
    status = RdcuMsBsServe(&state, &ops, slot, &drive, nested, &regs);
}

static void answer(unsigned int ah, unsigned int al, int cf, unsigned int last)
{
    check(status == last && state.Last[slot] == last, "returned status and Last");
    check((unsigned int)(regs.Ax >> 8) == ah && (regs.Ax & 255U) == al, "AH and AL");
    check(regs.Flags == (unsigned short)(0xA654U | (cf ? 1U : 0U)), "carry and other flags");
}

static void transfers(void)
{
    setup(2); slot = 3; state.Last[slot] = 0xCC;
    serve(0); answer(0, 2, 0, 0);
    check(prepares == 1 && ios == 1 && reads == 0 && writes == 1, "CHS read calls");
    check(!memcmp(memory + 0x3000, disk + 1024, 1024), "CHS read data");
    check(memory[0x2FFF] == 0xA5 && memory[0x3400] == 0xA5, "read copy boundaries");
    check(!state.Gone[slot] && !state.Last[0], "drive state independent");
    setup(0x42); ops.BounceBytes = 1024; serve(0); answer(0, 2, 0, 0);
    check(prepares == 1 && ios == 1 && reads == 1 && writes == 2, "packet read calls");
    check(memory[0x1002] == 2 && memory[0x1003] == 0 && !memcmp(memory + 0x3000, disk + 1024, 1024), "packet read data and count");
    setup(3); memset(memory + 0x3000, 0x6B, 1024); serve(0); answer(0, 2, 0, 0);
    check(reads == 1 && writes == 0 && ios == 1 && !memcmp(disk + 1024, memory + 0x3000, 1024), "write through bounce");
    setup(4); serve(0); answer(0, 2, 0, 0);
    check(ios == 1 && !reads && !writes && bounce[0] == 0xCC, "verify without memory copy");
}

static void gonebusy(void)
{
    setup(2); preps[0] = RDCUMS_BS_GONE; serve(0); answer(0x80, 2, 1, 0x80);
    check(state.Gone[0] && !ios && !reads && !writes, "prepare gone without transfer");
    callregs(2); serve(0); answer(0x80, 2, 1, 0x80);
    check(prepares == 2 && !ios && !reads && !writes && state.Gone[0], "gone persists after ready");
    setup(0x42); results[0] = RDCUMS_BS_IO_GONE; amounts[0] = 1;
    serve(0); answer(0x80, 1, 1, 0x80);
    check(ios == 1 && state.Gone[0] && memory[0x1002] == 1 && memory[0x1003] == 0, "io gone packet count");
    check(memory[0x3000] == 0xA5, "gone does not copy retired bounce");
    callregs(2); serve(0); answer(0x80, 2, 1, 0x80);
    check(ios == 1, "io gone permanent");
    setup(2); preps[0] = RDCUMS_BS_BUSY; serve(0); answer(0xAA, 2, 1, 0xAA);
    check(prepares == 1 && !ios && !reads && !writes, "busy no transfer");
    callregs(2); serve(0); answer(0, 2, 0, 0);
    check(prepares == 2 && ios == 1, "parked presentation becomes ready");
    setup(2); preps[0] = RDCUMS_BS_BUSY; preps[1] = RDCUMS_BS_GONE;
    serve(0); callregs(2); serve(0); answer(0x80, 2, 1, 0x80);
    check(!ios && !reads && !writes && state.Gone[0], "parked presentation becomes gone");
    setup(0x42); serve(1); answer(0xAA, 2, 1, 0xAA);
    check(!prepares && !ios && !reads && !writes, "nested no host calls");
}

static void errors(void)
{
    unsigned int fn;
    for (fn = 2; fn <= 3; fn++) {
        setup(fn); results[0] = RDCUMS_BS_IO_ERROR; amounts[0] = 0;
        serve(0); answer(fn == 2 ? 0x10U : 0xCCU, 0, 1, fn == 2 ? 0x10U : 0xCCU);
        check(!state.Gone[0] && ios == 1, "error leaves drive present");
        callregs(fn); serve(0); answer(0, 2, 0, 0);
        check(ios == 2 && prepares == 2, "error followed by normal call");
    }
    setup(2); amounts[0] = 1; results[0] = RDCUMS_BS_IO_ERROR;
    serve(0); answer(0x10, 1, 1, 0x10);
    check(!memcmp(memory + 0x3000, disk + 1024, 512) && memory[0x3200] == 0xA5, "partial read copies Done only");
    setup(2); amounts[0] = 1;
    serve(0);
    check(status == 0x10 && state.Last[0] == 0x10 && regs.Ax == 0x1001 && (regs.Flags & 1U), "short successful io must fail read");
    check(!memcmp(memory + 0x3000, disk + 1024, 512) && memory[0x3200] == 0xA5, "short successful io copy boundary");
    setup(2); denywrite = 0x3000; serve(0); answer(0x10, 0, 1, 0x10);
    check(ios == 1 && writes == 1 && memory[0x3000] == 0xA5, "destination failure after io");
    setup(3); denyread = 0x3000; serve(0); answer(0xCC, 0, 1, 0xCC);
    check(!ios && reads == 1 && !writes, "source read fault before io");
    for (fn = 2; fn <= 4; fn++) {
        setup(fn); ops.BounceBytes = 1023; serve(0);
        answer(fn == 3 ? 0xCCU : 0x10U, 0, 1, fn == 3 ? 0xCCU : 0x10U);
        check(!ios && !reads && !writes, "bounce limit before io or copy");
    }
    setup(0x43); word(0x1004, 0xFFF0); word(0x1006, 0xFFFF);
    serve(0);
    check(status == 0x01 && state.Last[0] == 0x01 && regs.Ax == 0x0100 && (regs.Flags & 1U), "a packet buffer beyond the V86 ceiling is a bad parameter (01h, rdcumsbi)");
    check(!ios, "write source beyond V86 ceiling: no transfer");
    setup(2); amounts[0] = 3; serve(0); answer(0, 2, 0, 0);
    check(!memcmp(memory + 0x3000, disk + 1024, 1024) && memory[0x3400] == 0xA5, "excess Done clamped before copy");
}

static void queries(void)
{
    static const unsigned int fns[] = {8, 0x15, 0x41, 0x48};
    unsigned int i;
    for (i = 0; i < 4; i++) {
        setup(2); results[0] = RDCUMS_BS_IO_ERROR; amounts[0] = 0;
        serve(0); answer(0x10, 0, 1, 0x10);
        callregs(fns[i]); serve(0);
        answer(i == 1 ? 3U : (i == 2 ? 0x30U : 0U), 2, 0, 0x10);
        callregs(1); serve(0); answer(0x10, 2, 1, 0x10);
        check(ios == 1 && prepares == 3, "query and status no io");
    }
}

static void limits(void)
{
    unsigned int i;
    RDCUMS_BI_REGS saved;
    setup(2); saved = regs;
    status = RdcuMsBsServe(&state, &ops, RDCUMS_BS_DRIVES, &drive, 0, &regs);
    check(status == 1 && !prepares && !ios && !reads && !writes && !memcmp(&saved, &regs, sizeof(regs)), "drive ceiling no calls");
    status = RdcuMsBsServe(&state, &ops, RDCUMS_BS_DRIVES + 7, &drive, 0, &regs);
    check(status == 1 && !prepares && !ios && !reads && !writes, "drive above ceiling");
    for (i = 0; i < RDCUMS_BS_DRIVES; i++) { state.Last[i] = 0xCC; state.Gone[i] = 1; }
    RdcuMsBsInit(&state);
    for (i = 0; i < RDCUMS_BS_DRIVES; i++) { check(!state.Last[i] && !state.Gone[i], "init clears each drive"); }
}

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcumsbsBody)
{
    transfers(); gonebusy(); errors(); queries(); limits();
    printf("rdcumsbs: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
