/*
 * rdcuclwm.c - the interface a class table matches (rdcuclwm.h; design
 * record 0029, sections 9.1 and 9.8; questions 630 and 1177). Pure.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include "rdcuclwm.h"

#define WM_DT_INTERFACE 4       /* USB 2.0 Table 9-5 */

/* One row against an interface descriptor and the device descriptor. */
static BOOLEAN WmRow(const RDCUCL_MATCH *m, const UCHAR *ifd, const UCHAR *dd)
{
    if ((m->Fields & RDCUCL_MATCH_CLASS) != 0 && m->Class != ifd[5]) {
        return FALSE;
    }
    if ((m->Fields & RDCUCL_MATCH_SUBCLASS) != 0 && m->SubClass != ifd[6]) {
        return FALSE;
    }
    if ((m->Fields & RDCUCL_MATCH_PROTOCOL) != 0 && m->Protocol != ifd[7]) {
        return FALSE;
    }
    if ((m->Fields & RDCUCL_MATCH_VENDOR) != 0 && m->Vendor != (USHORT)(dd[8] | (dd[9] << 8))) {
        return FALSE;
    }
    if ((m->Fields & RDCUCL_MATCH_PRODUCT) != 0 && m->Product != (USHORT)(dd[10] | (dd[11] << 8))) {
        return FALSE;
    }
    return TRUE;
}

RDCUCL_STATUS RdcuClWmMatch(const RDCUCL_CLASS *cls, const RDCUCL_DEV_INFO *info,
                            ULONG *interface_number)
{
    const UCHAR *c;
    ULONG len;
    ULONG at;
    ULONG n;
    ULONG i;
    ULONG pass;

    if (cls == NULL || info == NULL || interface_number == NULL || info->Config == NULL ||
        (cls->MatchCount != 0 && cls->Match == NULL)) {
        return RDCUCL_E_PARAM;
    }
    c = info->Config;
    len = info->ConfigLength;
    /* Preserve every alternate-0 choice before considering a fallback. */
    for (pass = 0; pass < 2; pass++) {
        at = 0;
        while (at + 2 <= len) {
            if (c[at] < 2 || c[at] > len - at) {
                break;
            }
            if (c[at + 1] == WM_DT_INTERFACE && c[at] >= 9 &&
                (pass == 0 ? c[at + 3] == 0 : c[at + 3] != 0)) {
                n = c[at + 2];
                if ((info->InterfaceMask[n / 32] & (1UL << (n % 32))) != 0) {
                    if (cls->MatchCount == 0) {
                        *interface_number = n;
                        return RDCUCL_OK;
                    }
                    for (i = 0; i < cls->MatchCount; i++) {
                        if (WmRow(&cls->Match[i], c + at, info->Device)) {
                            *interface_number = n;
                            return RDCUCL_OK;
                        }
                    }
                }
            }
            at += c[at];
        }
    }
    return RDCUCL_E_PARAM;
}
