/* rdcuautx.h - the small helpers every audio host test shares (design record
 * 0017): the check counters and the VX macro, and the captured sets read from
 * tests/host/captured. Tests that only use the counters and captured sets
 * can include this header directly.
 *
 * Define RDCU_AUDIO_FIXTURES_DEFINE in one unit to provide the shared
 * counters and captured-set loader.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#ifndef RDCUAUTX_H
#define RDCUAUTX_H

#include <stdio.h>
#include <stdlib.h>

extern unsigned int VxChecks, VxFailed;
extern const char *VxDir;
void VxCheck(int ok, const char *what, unsigned int line);
unsigned int VxHex(const char *name, unsigned char *out, unsigned int max);
#define VX(x) VxCheck((x) != 0, #x, __LINE__)

#ifdef RDCU_AUDIO_FIXTURES_DEFINE
unsigned int VxChecks, VxFailed;
const char *VxDir;

void VxCheck(int ok, const char *what, unsigned int line)
{
    VxChecks++;
    if (!ok) { VxFailed++; printf("FAIL line %u: %s\n", line, what); }
}

/* -- the captured sets ------------------------------------------------------ */

unsigned int VxHex(const char *name, unsigned char *out, unsigned int max)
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
#endif
