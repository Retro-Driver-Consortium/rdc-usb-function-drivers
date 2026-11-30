/*
 * rdcuplt.c - the host test of rdcuplat.c, the platform answer of the WDM
 * images (design record 0021). Built with RDCU_PLAT_HOST, which gives
 * RdcuPlatInit its selector; the 64-bit leg holds the 64-bit answer.
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <stdio.h>
#include "rdcuplat.h"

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

static unsigned short wide[256];

/* The text as a counted path that is not terminated: what follows it would
 * go on matching if it were read. */
static unsigned int put(const char *s)
{
    unsigned int n;
    unsigned int i;

    for (i = 0; i < 256; i++) {
        wide[i] = (unsigned short)'\\';
    }
    for (n = 0; s[n] != '\0'; n++) {
        wide[n] = (unsigned short)(unsigned char)s[n];
    }
    return n * 2U;
}

static unsigned int form(const char *s)
{
    unsigned int n;

    n = put(s);
    return RdcuPlatPathForm(wide, n);
}

static void init(const char *s, unsigned int cs)
{
    unsigned int n;

    n = put(s);
    RdcuPlatHostSelector = cs;
    RdcuPlatInit(wide, n);
}

/* The paths NTKERN and NT were read to give, and the one WDMHOST.SYS makes. */
#define P_98   "System\\CurrentControlSet\\Services\\Class\\Ports\\0001"
#define P_2K   "\\REGISTRY\\MACHINE\\SYSTEM\\ControlSet001\\Services\\rdcuser"
#define P_HOST "\\Registry\\Machine\\System\\CurrentControlSet\\Services\\WDMHOST\\Drivers\\x"

#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcupltBody)
{
    unsigned int n;

    /* Before DriverEntry has asked. */
    check(!RdcuPlatIsVmm() && !RdcuPlatIsNt(), "unread: neither");
    check(RdcuPlatFacts() == 0UL, "unread: no facts");

    /* The form. */
    check(form(P_98) == RDCU_PLAT_FORM_VMM, "NTKERN's form");
    check(form(P_2K) == RDCU_PLAT_FORM_NT, "NT's form");
    check(form(P_HOST) == RDCU_PLAT_FORM_NT, "the NT host's form, mixed case");
    check(form("\\registry\\machine") == RDCU_PLAT_FORM_NT, "lower case");
    check(form("\\REGISTRY\\") == RDCU_PLAT_FORM_NT, "the prefix alone");
    check(form("\\REGISTRY") == RDCU_PLAT_FORM_VMM, "the prefix short of its end, the text after it not read");
    check(form("\\REGISTRYX\\MACHINE") == RDCU_PLAT_FORM_VMM, "another first key");
    check(form("REGISTRY\\MACHINE") == RDCU_PLAT_FORM_VMM, "no leading separator");
    check(form("\\") == RDCU_PLAT_FORM_VMM, "a separator alone");
    check(form("") == RDCU_PLAT_FORM_NONE, "an empty path");
    check(RdcuPlatPathForm(0, 20U) == RDCU_PLAT_FORM_NONE, "no path, a length");
    check(RdcuPlatPathForm(0, 0U) == RDCU_PLAT_FORM_NONE, "no path");
    n = put(P_2K);
    check(RdcuPlatPathForm(wide, n | 1U) == RDCU_PLAT_FORM_NT, "an odd length");
    check(RdcuPlatPathForm(wide, 1U) == RDCU_PLAT_FORM_NONE, "half a character");
    wide[1] = (unsigned short)(0x100U | 'R');
    check(RdcuPlatPathForm(wide, n) == RDCU_PLAT_FORM_VMM, "a character above 0xFF is no letter of the prefix");
    n = put(P_2K);
    wide[0] = (unsigned short)('\\' + 0x20);
    check(RdcuPlatPathForm(wide, n) == RDCU_PLAT_FORM_VMM, "a bar is not the separator");

    /* The decision. */
    check(RdcuPlatDecide(RDCU_PLAT_FORM_VMM, 0x28U, 0U) == RDCU_PLAT_VMM, "98, 98 SE, ME: VMM");
    check(RdcuPlatDecide(RDCU_PLAT_FORM_NT, 0x08U, 0U) == RDCU_PLAT_NT, "2000, XP: NT");
    check(RdcuPlatDecide(RDCU_PLAT_FORM_VMM, 0x30U, 0U) == RDCU_PLAT_VMM, "another VMM selector: VMM");
    check(RdcuPlatDecide(RDCU_PLAT_FORM_VMM, 0x08U, 0U) == RDCU_PLAT_UNSURE, "VMM's path, NT's selector");
    check(RdcuPlatDecide(RDCU_PLAT_FORM_NT, 0x28U, 0U) == RDCU_PLAT_UNSURE, "NT's path, VMM's selector");
    check(RdcuPlatDecide(RDCU_PLAT_FORM_NONE, 0x08U, 0U) == RDCU_PLAT_UNSURE, "no path, NT's selector");
    check(RdcuPlatDecide(RDCU_PLAT_FORM_NONE, 0x28U, 0U) == RDCU_PLAT_UNSURE, "no path, VMM's selector");
    check(RdcuPlatDecide(RDCU_PLAT_FORM_NT, 0x10U, 0U) == RDCU_PLAT_UNSURE, "the 64-bit kernel's selector in a 32-bit image");
    check(RdcuPlatDecide(RDCU_PLAT_FORM_NT, 0x10U, 1U) == RDCU_PLAT_NT, "64-bit, its own selector: NT");
    check(RdcuPlatDecide(RDCU_PLAT_FORM_NONE, 0U, 1U) == RDCU_PLAT_NT, "64-bit, no path: NT");

    /* Kept, and both questions. */
#if defined(_WIN64)
    init(P_2K, 0x28U);
    check(RdcuPlatIsNt() && !RdcuPlatIsVmm(), "64-bit: NT, the selector not read");
    check(RdcuPlatFacts() == 0x00000202UL, "64-bit: the facts");
    init(P_98, 0x28U);
    check(RdcuPlatIsNt() && !RdcuPlatIsVmm(), "64-bit: NT whatever the path");
    RdcuPlatInit(0, 0U);
    check(RdcuPlatIsNt() && !RdcuPlatIsVmm(), "64-bit: NT with no path");
#else
    init(P_98, 0x28U);
    check(RdcuPlatIsVmm() && !RdcuPlatIsNt(), "kept: VMM");
    check(RdcuPlatFacts() == 0x00280101UL, "kept: VMM's facts");
    init(P_2K, 0x08U);
    check(RdcuPlatIsNt() && !RdcuPlatIsVmm(), "kept: NT");
    check(RdcuPlatFacts() == 0x00080202UL, "kept: NT's facts");
    init(P_HOST, 0x08U);
    check(RdcuPlatIsNt() && !RdcuPlatIsVmm(), "kept: NT by its host");
    init(P_98, 0x08U);
    check(!RdcuPlatIsVmm() && !RdcuPlatIsNt(), "kept: unsure is neither");
    check(RdcuPlatFacts() == 0x00080103UL, "kept: what disagreed");
    init(P_2K, 0x28U);
    check(!RdcuPlatIsVmm() && !RdcuPlatIsNt(), "kept: unsure the other way");
    RdcuPlatHostSelector = 0x08U;
    RdcuPlatInit(0, 0U);
    check(!RdcuPlatIsVmm() && !RdcuPlatIsNt(), "kept: no path is neither");
#endif

    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
