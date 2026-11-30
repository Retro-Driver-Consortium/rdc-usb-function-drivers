/* rdcuauto.c - a code generation fault of MSVC 6.0, reproduced: the loop of
 * rdcuautk.c that fails at /O1, /O2 and /Og, cut out (docs/testing/
 * audio-vectors.md). In rdcuautk.c the expression that fails is
 * CHECK(RdcuUacCtlRange(b,len,width,sign,&range)), its first: the loop that
 * writes the triplets is entered on a compare that is always false, so the
 * response is the buffer as it was. Nothing of the core is called here.
 *
 * Exit 0 when every byte is as written; 1, saying FAULT, when it is not.
 * test-audio.ps1's codegen part expects 0 at /Od and 1 at /O2; with a
 * compiler that answers 0 at /O2 the fault is gone and the harness's pragma
 * may go too.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 Yeo Kheng Meng
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include <stdio.h>
#include <string.h>

static void Put(unsigned char *p, unsigned int value, unsigned int width)
{
    unsigned int i;
    for (i = 0; i < width; i++) p[i] = (unsigned char)(value >> (i * 8));
}

static unsigned char memory[512];
static unsigned int faults;

/* What the loop should have written, read back a byte at a time. */
static void Verify(const unsigned char *b, unsigned int n, unsigned int width)
{
    unsigned int k, j, want;
    for (k = 0; k < 3 * n; k++) {
        want = k % 3 == 0 ? k : k % 3 == 1 ? k + 1 : 1;
        for (j = 0; j < width; j++)
            if (b[2 + k * width + j] != (unsigned char)(want >> (8 * j))) {
                if (!faults++) printf("FAULT width %u, n %u, byte %u: %02x\n", width, n, 2 + k * width + j,
                                      b[2 + k * width + j]);
                return;
            }
    }
}

/* The rest of the harness's loop body, as calls: the compiler needs it. */
static unsigned int used;
static void Use(const unsigned char *b, unsigned int n, unsigned int v) { used += b[n ? n - 1 : 0] + v; }

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuautoBody)
{
    unsigned char *end = memory + sizeof(memory), *b;
    unsigned int width, sign, i, n, len;
    for (width = 1; width <= 4; width *= 2) for (sign = 0; sign <= 1; sign++) for (n = 1; n <= 12; n++) {
        len = 2 + 3 * width * n; b = end - len; memset(b, 0xff, len); Put(b, n, 2);
        for (i = 0; i < n; i++) {Put(b+2+3*width*i,3*i,width);Put(b+2+3*width*i+width,3*i+2,width);Put(b+2+3*width*i+2*width,1,width);}
        Verify(b, n, width);
        Use(b, len, sign);
        Use(b, n - 1, 3 * (n - 1) + 2);
        for (i = 0; i < len; i++) Use(b, i, sign);
        b[0] = (unsigned char)(n + 1); Use(b, len, sign); b[0] = (unsigned char)n;
        Put(b + 2 + 2 * width, 0, width); Use(b, len, sign);
    }
    if (faults) { printf("FAULT rdcuauto: %u of 72 responses not as written\n", faults); return 1; }
    printf("PASS rdcuauto: 72 responses as written\n");
    return 0;
}
