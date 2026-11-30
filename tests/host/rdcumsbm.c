/*
 * rdcumsbm.c - host tests of BIOS disk identity (design record 0049).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include <stdio.h>
#include <string.h>
#include "rdcumsbm.h"

static int checks, failures;
static RDCUMS_BM_DRIVE drives[8], saved[8];
static RDCUMS_BM_UNIT units[16], savedUnits[16];
static RDCUMS_BM_WORK work;
static RDCUMS_BM_RESULT result;
static unsigned char sectors[16][64][512];
static unsigned int reads[16][64], failRead[16][64];
static unsigned int nd, nu;
static const unsigned int offsets[19] = {
    0,11,13,14,16,17,19,21,22,24,26,28,32,36,40,42,44,48,50
};
static const unsigned int widths[19] = {
    0,2,1,2,1,2,2,1,2,2,2,4,4,4,2,2,4,2,2
};
static void check(int ok, const char *what)
{
    checks++;
    if (!ok) { failures++; printf("FAIL: %s\n", what); }
}
static int readSector(void *context, unsigned int u, unsigned long lba,
                       unsigned char *buffer)
{
    unsigned int disk;
    check(context == &work, "reader context");
    check(u < nu && units[u].Eligible && units[u].BlockSize == 512UL,
          "reader only eligible sectors");
    disk = (unsigned int)(units[u].Id - 100UL);
    if (disk >= 16 || lba >= 64) { check(0, "reader address"); return 0; }
    reads[disk][lba]++;
    check(reads[disk][lba] == 1, "one read per unit and address");
    if (failRead[disk][lba]) { return 0; }
    memcpy(buffer, sectors[disk][lba], 512);
    return 1;
}
static void encode(unsigned int u, unsigned int lba, const RDCUMS_BM_BPB *b)
{
    unsigned int f, j;
    for (f = 1; f < 19; f++) {
        for (j = 0; j < widths[f]; j++) {
            sectors[u][lba][offsets[f]+j] = (unsigned char)(b->Field[f] >> (8U*j));
        }
    }
    sectors[u][lba][510] = 0x55;
    sectors[u][lba][511] = 0xAA;
}
static void setup(unsigned int d, unsigned int u)
{
    unsigned int i, j;
    memset(drives, 0, sizeof(drives));
    memset(units, 0, sizeof(units));
    memset(sectors, 0, sizeof(sectors));
    memset(reads, 0, sizeof(reads));
    memset(failRead, 0, sizeof(failRead));
    nd = d; nu = u;
    for (i = 0; i < d && i < 8; i++) {
        drives[i].Number = 0x80U+i;
        drives[i].HasEdd = 1;
        drives[i].BytesPerSector = 512;
        drives[i].CountLow = 100000UL;
        drives[i].Complete = 1;
        drives[i].DosCount = 1;
        for (j = 1; j < 19; j++) { drives[i].Dos[0].Field[j] = j; }
        drives[i].Dos[0].Field[RDCUMS_BM_BYTES] = 512;
        drives[i].Dos[0].Field[RDCUMS_BM_HIDDEN] = 1;
        drives[i].Dos[0].Field[RDCUMS_BM_FAT16] = 9;
    }
    for (i = 0; i < u; i++) {
        units[i].Id = 100UL+i;
        units[i].Eligible = 1;
        units[i].BlockSize = 512;
        units[i].LastLow = 99999UL;
        encode(i, 1, &drives[0].Dos[0]);
    }
}
static void run(void)
{
    memset(reads, 0, sizeof(reads));
    RdcuMsBmMatch(drives, nd, units, nu, readSector, &work, &work, &result);
}
static void reason(unsigned int r)
{
    check(result.Reason[0] == r, "drive reason");
    check(result.Id[0] == (r == RDCUMS_BM_MATCHED ? units[0].Id : 0UL), "matched id validity");
}
static void testFields(void)
{
    unsigned int f, j;
    setup(1,1); run(); reason(RDCUMS_BM_MATCHED);
    check(result.Edge[0][0].State == RDCUMS_BM_FIT && result.Edge[0][0].Field == 0,
          "exact edge");
    for (f = 1; f < 19; f++) {
        for (j = 0; j < widths[f]; j++) {
            setup(1,1);
            drives[0].Dos[0].Fat32Present = 1;
            sectors[0][1][offsets[f]+j] ^= 1;
            run();
            if (f == RDCUMS_BM_HIDDEN) {
                reason(RDCUMS_BM_MATCHED);
                check(result.Edge[0][0].State == RDCUMS_BM_FIT &&
                      result.Edge[0][0].Field == RDCUMS_BM_NONE &&
                      reads[0][1] == 1, "hidden field is read location only");
            } else {
                reason(RDCUMS_BM_NO_FIT);
                check(result.Edge[0][0].State == RDCUMS_BM_MISMATCH &&
                      result.Edge[0][0].Field == f, "first BPB field difference");
            }
        }
    }
    setup(1,1); sectors[0][1][11] ^= 1; sectors[0][1][13] ^= 1;
    run(); check(result.Edge[0][0].Field == RDCUMS_BM_BYTES, "first of two fields");
    for (j = 510; j < 512; j++) {
        setup(1,1); sectors[0][1][j] ^= 1; run(); reason(RDCUMS_BM_NO_FIT);
        check(result.Edge[0][0].Field == RDCUMS_BM_SIGNATURE, "both signature bytes");
    }
    setup(1,1); drives[0].Dos[0].Field[RDCUMS_BM_TOTAL16] = 2880;
    drives[0].Dos[0].Field[RDCUMS_BM_FAT16] = 9;
    encode(0,1,&drives[0].Dos[0]); run(); reason(RDCUMS_BM_MATCHED);
    setup(1,1); drives[0].Dos[0].Field[RDCUMS_BM_TOTAL16] = 60000;
    drives[0].Dos[0].Field[RDCUMS_BM_FAT16] = 240;
    encode(0,1,&drives[0].Dos[0]); run(); reason(RDCUMS_BM_MATCHED);
    setup(1,1); drives[0].Dos[0].Field[RDCUMS_BM_FAT16] = 0;
    drives[0].Dos[0].Fat32Present = 1;
    encode(0,1,&drives[0].Dos[0]); run(); reason(RDCUMS_BM_MATCHED);
    drives[0].Dos[0].Fat32Present = 0; run(); reason(RDCUMS_BM_UNKNOWN_EDGE);
    check(result.Edge[0][0].State == RDCUMS_BM_UNKNOWN, "short FAT32 unknown");
    setup(1,1); sectors[0][1][36] ^= 1; run(); reason(RDCUMS_BM_MATCHED);
}
static void testSize(void)
{
    setup(1,1); units[0].LastLow++; run(); reason(RDCUMS_BM_NO_FIT);
    check(reads[0][1] == 0, "no read after size mismatch");
    setup(1,1); units[0].LastLow--; run(); reason(RDCUMS_BM_NO_FIT);
    setup(1,1); drives[0].BytesPerSector = 0; run(); reason(RDCUMS_BM_MATCHED);
    drives[0].BytesPerSector = 1024; run(); reason(RDCUMS_BM_NO_FIT);
    setup(1,1); drives[0].CountLow = 0; drives[0].CountHigh = 1;
    units[0].LastLow = 0xFFFFFFFFUL; run(); reason(RDCUMS_BM_MATCHED);
    drives[0].CountHigh = 2; units[0].LastHigh = 1; run(); reason(RDCUMS_BM_MATCHED);
    units[0].LastHigh = 0; run(); reason(RDCUMS_BM_NO_FIT);
    setup(1,1); units[0].BlockSize = 1024; units[0].LastLow = 49999;
    run(); reason(RDCUMS_BM_UNKNOWN_EDGE);
    check(reads[0][1] == 0, "non-512 unread");
    units[0].LastLow++; run(); reason(RDCUMS_BM_NO_FIT);
    setup(1,1); units[0].BlockSize = 0; run(); reason(RDCUMS_BM_NO_FIT);
    setup(1,1); units[0].LastLow = 0xFFFFFFFFUL; units[0].LastHigh = 0xFFFFFFFFUL;
    run(); reason(RDCUMS_BM_NO_FIT);
    setup(1,1); units[0].Eligible = 0; run(); reason(RDCUMS_BM_UNKNOWN_EDGE);
    check(reads[0][1] == 0, "ineligible unread");
    units[0].LastLow++; run(); reason(RDCUMS_BM_NO_FIT);
}
static void geometry(unsigned long cyl, unsigned long heads, unsigned long spt,
                       unsigned long count, unsigned int expected)
{
    setup(1,1); drives[0].HasEdd = 0; drives[0].Has08 = 1;
    drives[0].Cylinders = cyl; drives[0].Heads = heads; drives[0].Spt = spt;
    units[0].LastLow = count-1UL; run(); reason(expected);
}
static void testGeometry(void)
{
    geometry(100,16,63,100800,RDCUMS_BM_MATCHED);
    geometry(100,16,63,102816,RDCUMS_BM_NO_FIT);
    geometry(100,16,63,102815,RDCUMS_BM_MATCHED);
    geometry(100,16,63,100799,RDCUMS_BM_NO_FIT);
    geometry(1024,16,63,99999999UL,RDCUMS_BM_MATCHED);
    geometry(1024,16,63,1032191UL,RDCUMS_BM_NO_FIT);
    geometry(100,256,63,1612800UL+32130UL,RDCUMS_BM_NO_FIT);
    geometry(100,256,63,1612800UL+32129UL,RDCUMS_BM_MATCHED);
    geometry(100,255,64,1632000UL+32130UL,RDCUMS_BM_NO_FIT);
    geometry(100,255,64,1632000UL+32129UL,RDCUMS_BM_MATCHED);
    geometry(0,16,63,1,RDCUMS_BM_NO_FIT);
    setup(1,1); drives[0].HasEdd = 0; run(); reason(RDCUMS_BM_NO_FIT);
    geometry(1024,255,63,16450560UL,RDCUMS_BM_MATCHED);
    units[0].LastLow = 0; units[0].LastHigh = 1; run(); reason(RDCUMS_BM_MATCHED);
    geometry(100,16,63,100800,RDCUMS_BM_MATCHED);
    units[0].BlockSize = 1024; units[0].LastLow = 50399;
    run(); reason(RDCUMS_BM_UNKNOWN_EDGE);
}
static void testUnknown(void)
{
    unsigned int i;
    setup(1,1); failRead[0][1] = 1; run(); reason(RDCUMS_BM_UNKNOWN_EDGE);
    setup(1,1); drives[0].DosCount = 0; run(); reason(RDCUMS_BM_UNRESOLVED);
    check(result.Edge[0][0].State == RDCUMS_BM_UNKNOWN && reads[0][1] == 0, "no DOS unresolved");
    setup(2,1); drives[1].Complete = 0; run();
    reason(RDCUMS_BM_UNKNOWN_EDGE);
    check(result.Reason[1] == RDCUMS_BM_UNRESOLVED, "incomplete list");
    drives[1].CountLow++; run(); reason(RDCUMS_BM_MATCHED);
    check(result.Edge[1][0].State == RDCUMS_BM_MISMATCH &&
          result.Reason[1] == RDCUMS_BM_UNRESOLVED && result.Id[1] == 0,
          "incomplete list different size does not block match");
    setup(2,1); drives[1].DosCount = 9; run();
    reason(RDCUMS_BM_UNRESOLVED);
    check(result.Reason[1] == RDCUMS_BM_UNRESOLVED && reads[0][1] == 0, "DOS overflow global");
    setup(8,1); nd = 9; run();
    for (i = 0; i < 8; i++) { check(result.Reason[i] == RDCUMS_BM_UNRESOLVED, "BIOS overflow"); }
    setup(2,2); drives[1].Dos[0].Field[RDCUMS_BM_HIDDEN] = 2;
    encode(1,2,&drives[1].Dos[0]); failRead[1][1] = 1;
    run(); reason(RDCUMS_BM_UNKNOWN_EDGE);
    check(result.Reason[1] == RDCUMS_BM_UNKNOWN_EDGE, "unknown column blocks unique");
    setup(1,2); units[1].Eligible = 0; run(); reason(RDCUMS_BM_UNKNOWN_EDGE);
    setup(2,1); drives[1].DosCount = 0; run(); reason(RDCUMS_BM_UNKNOWN_EDGE);
    check(result.Edge[1][0].State == RDCUMS_BM_UNKNOWN &&
          result.Reason[1] == RDCUMS_BM_UNRESOLVED && result.Id[1] == 0,
          "non-DOS same size blocks match");
    drives[1].CountLow++; run(); reason(RDCUMS_BM_MATCHED);
    check(result.Edge[0][0].State == RDCUMS_BM_FIT &&
          result.Edge[1][0].State == RDCUMS_BM_MISMATCH &&
          result.Reason[1] == RDCUMS_BM_UNRESOLVED && result.Id[1] == 0,
          "non-DOS different size does not block match");
    setup(1,1); drives[0].DosCount = 2; drives[0].Dos[1] = drives[0].Dos[0];
    drives[0].Dos[1].Field[RDCUMS_BM_HIDDEN] = 2;
    failRead[0][1] = 1; run(); reason(RDCUMS_BM_NO_FIT);
    check(result.Edge[0][0].State == RDCUMS_BM_MISMATCH &&
          result.Edge[0][0].Field == RDCUMS_BM_SIGNATURE, "known difference beside failed read");
    encode(0,2,&drives[0].Dos[1]); sectors[0][2][13] ^= 1;
    run(); reason(RDCUMS_BM_NO_FIT);
    check(result.Edge[0][0].State == RDCUMS_BM_MISMATCH &&
          result.Edge[0][0].Field == RDCUMS_BM_CLUSTER &&
          reads[0][1] == 1 && reads[0][2] == 1,
          "BPB difference after failed read");
    failRead[0][1] = 0; failRead[0][2] = 1; sectors[0][1][11] ^= 1;
    run(); reason(RDCUMS_BM_NO_FIT);
    check(result.Edge[0][0].State == RDCUMS_BM_MISMATCH &&
          result.Edge[0][0].Field == RDCUMS_BM_BYTES, "failure after difference");
    setup(1,1);
    RdcuMsBmMatch(drives,nd,units,nu,0,&work,&work,&result);
    reason(RDCUMS_BM_UNKNOWN_EDGE);
    setup(1,16); nu = 17; run(); reason(RDCUMS_BM_UNRESOLVED);
}
static void testCache(void)
{
    unsigned int d,k,u;
    setup(8,16);
    for (d = 0; d < 8; d++) {
        drives[d].DosCount = 8;
        for (k = 0; k < 8; k++) {
            drives[d].Dos[k] = drives[d].Dos[0];
            drives[d].Dos[k].Field[RDCUMS_BM_HIDDEN] = d*8U+k;
            for (u = 0; u < 16; u++) { encode(u,d*8U+k,&drives[d].Dos[k]); }
        }
    }
    run();
    for (u = 0; u < 16; u++) {
        for (k = 0; k < 64; k++) { check(reads[u][k] == 1, "full cache capacity"); }
    }
    setup(2,1); drives[0].DosCount = 2; drives[0].Dos[1] = drives[0].Dos[0];
    run(); check(reads[0][1] == 1, "repeated volume cache");
    failRead[0][1] = 1; run(); check(reads[0][1] == 1, "failed read cached");
    check(result.Edge[0][0].State == RDCUMS_BM_UNKNOWN &&
          result.Edge[1][0].State == RDCUMS_BM_UNKNOWN, "cached failure applies to both");
    setup(1,1); drives[0].DosCount = 2; drives[0].Dos[1] = drives[0].Dos[0];
    drives[0].Dos[1].Field[RDCUMS_BM_HIDDEN] = 2;
    run(); reason(RDCUMS_BM_NO_FIT);
    check(result.Edge[0][0].Field == RDCUMS_BM_SIGNATURE, "every volume required");
}
static void testOrders(void)
{
    static const unsigned int perm[6][3] = {
        {0,1,2},{0,2,1},{1,0,2},{1,2,0},{2,0,1},{2,1,0}
    };
    unsigned int mode,a,b,d,u,j,identity,expected;
    /* Diagonal, disconnected ambiguity, overlapping ambiguity, and an
       unknown edge that would turn into false uniqueness if discarded. */
    for (mode = 0; mode < 4; mode++) {
        setup(3,3);
        for (d = 0; d < 3; d++) {
            drives[d].Dos[0].Field[RDCUMS_BM_HIDDEN] = d+1;
        }
        memset(sectors,0,sizeof(sectors));
        for (d = 0; d < 3; d++) {
            for (u = 0; u < 3; u++) {
                j = d == u;
                if (mode == 1 && d < 2 && u < 2) { j = 1; }
                if (mode == 2 && ((d == 0 && u == 1) || (d == 1 && u == 2))) { j = 1; }
                if (j) { encode(u,d+1,&drives[d].Dos[0]); }
            }
        }
        if (mode == 3) { failRead[1][1] = 1; }
        memcpy(saved,drives,sizeof(drives)); memcpy(savedUnits,units,sizeof(units));
        for (a = 0; a < 6; a++) {
            for (b = 0; b < 6; b++) {
                for (j = 0; j < 3; j++) {
                    drives[j] = saved[perm[a][j]]; units[j] = savedUnits[perm[b][j]];
                }
                run();
                for (d = 0; d < 3; d++) {
                    identity = drives[d].Number - 0x80U;
                    expected = RDCUMS_BM_MATCHED;
                    if ((mode == 1 && identity < 2) || mode == 2) { expected = RDCUMS_BM_AMBIGUOUS; }
                    if (mode == 3 && identity < 2) { expected = RDCUMS_BM_UNKNOWN_EDGE; }
                    check(result.Reason[d] == expected, "permutation reason");
                    check(result.Id[d] == (expected == RDCUMS_BM_MATCHED ? 100UL+identity : 0UL),
                          "permutation identity");
                    for (u = 0; u < 3; u++) {
                        j = (unsigned int)(units[u].Id-100UL);
                        expected = identity == j ? RDCUMS_BM_FIT : RDCUMS_BM_MISMATCH;
                        if (mode == 1 && identity < 2 && j < 2) { expected = RDCUMS_BM_FIT; }
                        if (mode == 2 && ((identity == 0 && j == 1) || (identity == 1 && j == 2))) { expected = RDCUMS_BM_FIT; }
                        if (mode == 3 && identity == 0 && j == 1) { expected = RDCUMS_BM_UNKNOWN; }
                        check(result.Edge[d][u].State == expected, "permutation edge");
                    }
                }
            }
        }
    }
    setup(1,2); run(); reason(RDCUMS_BM_AMBIGUOUS);
    setup(2,1); run(); reason(RDCUMS_BM_AMBIGUOUS);
    check(result.Reason[1] == RDCUMS_BM_AMBIGUOUS, "shared unit ambiguous");
}
#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcumsbmBody)
{
    testFields(); testSize(); testGeometry(); testUnknown(); testCache(); testOrders();
    printf("rdcumsbm: %d checks, %d failures\n",checks,failures);
    return failures ? 1 : 0;
}
