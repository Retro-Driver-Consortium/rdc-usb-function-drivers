/*
 * rdcuplat.c - which kernel a WDM image runs under (rdcuplat.h).
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "rdcuplat.h"

#if defined(_WIN64) || defined(_M_AMD64) || defined(_AMD64_)
#define RDCU_PLAT_WIDE 1U
#else
#define RDCU_PLAT_WIDE 0U
#endif

static unsigned int RdcuPlatAnswer = RDCU_PLAT_UNREAD;
static unsigned long RdcuPlatFactWord = 0UL;

#if defined(RDCU_PLAT_HOST)
unsigned int RdcuPlatHostSelector = 0U;
#endif

unsigned int __stdcall RdcuPlatPathForm(const unsigned short *path,
                                        unsigned int bytes)
{
    static const char lead[] = "\\REGISTRY\\";
    unsigned int chars;
    unsigned int i;
    unsigned int c;

    chars = bytes / 2U;
    if (path == 0 || chars == 0U) {
        return RDCU_PLAT_FORM_NONE;
    }
    for (i = 0; lead[i] != '\0'; i++) {
        if (i >= chars) {
            return RDCU_PLAT_FORM_VMM;
        }
        c = path[i];
        if (c >= 'a' && c <= 'z') {
            c -= 'a' - 'A';
        }
        if (c != (unsigned int)(unsigned char)lead[i]) {
            return RDCU_PLAT_FORM_VMM;
        }
    }
    return RDCU_PLAT_FORM_NT;
}

unsigned int __stdcall RdcuPlatDecide(unsigned int form,
                                      unsigned int selector,
                                      unsigned int wide)
{
    if (wide != 0U) {
        return RDCU_PLAT_NT;
    }
    if (form == RDCU_PLAT_FORM_NT && selector == RDCU_PLAT_CS_NT) {
        return RDCU_PLAT_NT;
    }
    if (form == RDCU_PLAT_FORM_VMM && selector != RDCU_PLAT_CS_NT) {
        return RDCU_PLAT_VMM;
    }
    return RDCU_PLAT_UNSURE;
}

#if RDCU_PLAT_WIDE == 0U
/* The code selector: an instruction every processor executes in every mode,
 * with no fault and no side effect. No intrinsic of MSVC 6.0 reads it, hence
 * the assembly. Any IRQL, any lock. */
static unsigned int RdcuPlatSelector(void)
{
#if defined(RDCU_PLAT_HOST)
    return RdcuPlatHostSelector;
#else
    unsigned short s;

    __asm mov s, cs
    return s;
#endif
}
#endif

void __stdcall RdcuPlatInit(const unsigned short *path, unsigned int bytes)
{
    unsigned int form;
    unsigned int selector;
    unsigned int answer;

    form = RdcuPlatPathForm(path, bytes);
#if RDCU_PLAT_WIDE == 0U
    selector = RdcuPlatSelector();
#else
    selector = 0U;
#endif
    answer = RdcuPlatDecide(form, selector, RDCU_PLAT_WIDE);
    RdcuPlatFactWord = (unsigned long)answer | ((unsigned long)form << 8) |
                       ((unsigned long)selector << 16);
    RdcuPlatAnswer = answer;
}

int __stdcall RdcuPlatIsVmm(void)
{
    return RdcuPlatAnswer == RDCU_PLAT_VMM;
}

int __stdcall RdcuPlatIsNt(void)
{
    return RdcuPlatAnswer == RDCU_PLAT_NT;
}

unsigned long __stdcall RdcuPlatFacts(void)
{
    return RdcuPlatFactWord;
}
