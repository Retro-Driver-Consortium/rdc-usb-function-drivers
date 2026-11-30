/* rdcuautx.h - the small helpers every audio host test shares (design record
 * 0017): the check counters and the VX macro, and the captured sets read from
 * tests/host/captured. rdcuauvx.h includes this header; a test that uses no
 * vector includes it alone, so it builds no unused vector function.
 *
 * Included once by one test program; its functions are static.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUAUTX_H
#define RDCUAUTX_H

#include <stdio.h>
#include <stdlib.h>

/* Each test uses a subset of the shared fixtures. */
#ifdef __WATCOMC__
#define VX_OPTIONAL static __inline
#else
#define VX_OPTIONAL static
#endif

static unsigned int VxChecks;
static unsigned int VxFailed;
static void VxCheck(int ok, const char *what, unsigned int line)
{
    VxChecks++;
    if (!ok) { VxFailed++; printf("FAIL line %u: %s\n", line, what); }
}
#define VX(x) VxCheck((x) != 0, #x, __LINE__)

/* -- the captured sets ------------------------------------------------------ */

static const char *VxDir;
VX_OPTIONAL unsigned int VxHex(const char *name, unsigned char *out, unsigned int max)
{
    char path[600];
    FILE *f;
    unsigned int v, n = 0;
    sprintf(path, "%.500s/%.80s.hex", VxDir, name);
    f = fopen(path, "rb");
    if (!f) { printf("FAIL cannot open %s\n", path); exit(1); }
    while (n < max && fscanf(f, "%2x", &v) == 1) out[n++] = (unsigned char)v;
    fclose(f);
    return n;
}

#endif
