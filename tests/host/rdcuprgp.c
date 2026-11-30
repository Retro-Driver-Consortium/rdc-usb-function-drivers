/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Exercise the guest probe against an answering and a broken transport.
 */
#include <windows.h>
#include "rdcuprdi.h"
#include "rdcuprgw.h"
#define main PrProbeMain
#include "../guests/printer/probe.c"
#undef main
static int badStatus, noDevice, opens, closes, sleeps, written;
static BYTE echo[64];
static DWORD echoLength;
void Sleep(DWORD ms) { (void)ms; sleeps++; }
DWORD GetLastError(void) { return 0; }
HANDLE RdcuPrOpen(DWORD number, BOOL writing)
{ (void)number; (void)writing; opens++; return noDevice ? INVALID_HANDLE_VALUE : (HANDLE)1; }
void RdcuPrClose(HANDLE h) { (void)h; closes++; }
BOOL RdcuPrControl(HANDLE h, DWORD code, void *in, DWORD il, void *out, DWORD ol, DWORD *got)
{
    (void)h; (void)in; (void)il; (void)ol;
    if (got) *got = 0;
    if (code == RDCUPR_IOCTL_GET_1284_ID) {
        ((BYTE *)out)[0] = 0; ((BYTE *)out)[1] = 2; *got = 2;
    }
    if (code == RDCUPR_IOCTL_GET_LPT_STATUS) {
        ((BYTE *)out)[0] = badStatus ? 0 : 0x18; *got = 1;
    }
    return TRUE;
}
BOOL RdcuPrData(HANDLE h, BOOL write, void *data, DWORD len, DWORD *got)
{
    (void)h;
    if (write) {
        if (len > sizeof(echo)) return FALSE;
        memcpy(echo, data, len); echoLength = len; written++;
    } else {
        if (len < echoLength) return FALSE;
        memcpy(data, echo, echoLength);
    }
    *got = echoLength;
    return TRUE;
}
#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuprgpBody)
{
    char *sess[] = {"probe", "sess"};
    char *wait[] = {"probe", "wait"};
    char *note[] = {"probe", "note", "RUN-END"};
    char *gone[] = {"probe", "gone"};
    int bad = 0;
    if (PrProbeMain(2, sess) || written != 1 || opens != 1 || closes != 1) bad++;
    badStatus = 1;
    if (!PrProbeMain(2, sess)) bad++;
    badStatus = 0;
    if (PrProbeMain(2, wait) || opens != 3 || closes != 3) bad++;
    if (PrProbeMain(3, note) || PrProbeMain(2, gone)) bad++;
    noDevice = 1;
    if (!PrProbeMain(2, sess) || sleeps != 120 || closes != 3) bad++;
    printf("rdcuprgp: %d failures\n", bad);
    return bad != 0;
}
