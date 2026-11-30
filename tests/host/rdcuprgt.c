/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include "rdcuprgw.h"
#include "rdcuprdi.h"
static int checks, bad, direct, opens, closes, frees, allocs, refuse, gateClose;
static int failAlloc;
static DWORD lastCode, dataLength, accessGiven, writeMs, readMs;
static void *source;
#define CHECK(x) do { checks++; if (!(x)) { bad++; printf("FAIL line %d\n", __LINE__); } } while (0)
void *LocalAlloc(unsigned int flags, size_t size)
{ (void)flags; if (failAlloc) return NULL; allocs++; return calloc(1, size); }
void *LocalFree(void *p) { frees++; free(p); return NULL; }
HANDLE CreateFileA(const char *name, DWORD access, DWORD share, void *sec,
                  DWORD how, DWORD flags, HANDLE templateFile)
{
    (void)share; (void)sec; (void)how; (void)flags; (void)templateFile;
    opens++;
    accessGiven = access;
    if (strstr(name, "USBPRN")) return direct ? (HANDLE)1 : INVALID_HANDLE_VALUE;
    CHECK(strcmp(name, "\\\\.\\WDMKIT") == 0);
    return (HANDLE)2;
}
BOOL CloseHandle(HANDLE h) { (void)h; closes++; return TRUE; }
BOOL DeviceIoControl(HANDLE h, DWORD code, void *in, DWORD il, void *out,
                      DWORD ol, DWORD *got, void *ov)
{
    (void)h; (void)ov; lastCode = code; *got = 0;
    if (code == 0x83372800UL) {
        DWORD *v = (DWORD *)out;
        v[0] = 1; v[1] = RDCUPR_DATA_MAX; v[2] = 8; v[3] = 64;
        if (refuse == 4) v[0] = 2;
        if (refuse == 5) v[1] = RDCUPR_DATA_MAX - 1;
        *got = refuse == 6 ? 4 : sizeof(DWORD) * 4;
        return refuse != 1;
    }
    if (code == 0x83372804UL) {
        CHECK(*(DWORD *)in == accessGiven);
        CHECK(il == sizeof(DWORD) + 8);
        CHECK(strcmp((char *)in + sizeof(DWORD), "USBPRN1") == 0);
        return refuse != 2;
    }
    if (code == 0x83372808UL) { gateClose++; return TRUE; }
    if (code == RDCUPR_IOCTL_SET_TIMEOUTS) {
        writeMs = ((RDCUPR_TIMEOUTS *)in)->WriteMs;
        readMs = ((RDCUPR_TIMEOUTS *)in)->ReadMs; return TRUE;
    }
    if (code == RDCUPR_IOCTL_WRITE_DATA || code == RDCUPR_IOCTL_READ_DATA) {
        CHECK(out != source && out != NULL && ol <= RDCUPR_DATA_MAX);
        dataLength = ol;
        if (code == RDCUPR_IOCTL_WRITE_DATA) {
            CHECK(in == out && il == ol && ((BYTE *)in)[0] == 42);
        } else {
            CHECK(in == NULL && il == 0 && ((BYTE *)out)[0] == 0);
            ((BYTE *)out)[0] = 71;
        }
        *got = 1;
        return refuse != 3;
    }
    return TRUE;
}
BOOL WriteFile(HANDLE h, const void *p, DWORD n, DWORD *got, void *ov)
{ (void)h; (void)p; (void)ov; *got = n; lastCode = 10; return TRUE; }
BOOL ReadFile(HANDLE h, void *p, DWORD n, DWORD *got, void *ov)
{ (void)h; (void)p; (void)ov; *got = n; lastCode = 11; return TRUE; }
#include "rdcunopt.h"
RDCU_TEST_MAIN_VOID(rdcuprgtBody)
{
    HANDLE h;
    BYTE data[8] = {42};
    DWORD got;
    BYTE *large;
    int i;
    RDCUPR_TIMEOUTS t;
    source = data;
    direct = 1;
    h = RdcuPrOpen(1, TRUE);
    CHECK(h != INVALID_HANDLE_VALUE && opens == 1);
    CHECK(RdcuPrData(h, TRUE, data, 8, &got) && got == 8 && lastCode == 10);
    RdcuPrClose(h);
    CHECK(gateClose == 0 && allocs == frees);
    direct = 0;
    refuse = 1;
    CHECK(RdcuPrOpen(1, TRUE) == INVALID_HANDLE_VALUE && allocs == frees);
    refuse = 2;
    CHECK(RdcuPrOpen(1, TRUE) == INVALID_HANDLE_VALUE && allocs == frees);
    for (i = 4; i <= 6; i++) {
        refuse = i;
        CHECK(RdcuPrOpen(1, FALSE) == INVALID_HANDLE_VALUE && allocs == frees);
        CHECK(accessGiven == GENERIC_READ);
    }
    failAlloc = 1;
    CHECK(RdcuPrOpen(1, TRUE) == INVALID_HANDLE_VALUE && allocs == frees);
    failAlloc = refuse = 0;
    h = RdcuPrOpen(1, TRUE);
    CHECK(h != INVALID_HANDLE_VALUE);
    CHECK(RdcuPrData(h, TRUE, data, 8, &got) && got == 1 && lastCode == RDCUPR_IOCTL_WRITE_DATA);
    CHECK(data[0] == 42);
    CHECK(RdcuPrData(h, FALSE, data, 8, &got) && got == 1 && data[0] == 71);
    data[0] = 42;
    refuse = 3;
    CHECK(!RdcuPrData(h, TRUE, data, 8, &got) && got == 0);
    refuse = 0;
    t.WriteMs = t.ReadMs = 0;
    CHECK(RdcuPrControl(h, RDCUPR_IOCTL_SET_TIMEOUTS, &t, sizeof(t), NULL, 0, NULL));
    CHECK(writeMs == 20000 && readMs == 0 && t.WriteMs == 0);
    CHECK(RdcuPrData(h, TRUE, data, 0, &got) && got == 0 && dataLength == 8);
    failAlloc = 1;
    CHECK(!RdcuPrData(h, FALSE, data, 8, &got) && got == 0);
    failAlloc = 0;
    large = (BYTE *)malloc(RDCUPR_DATA_MAX + 1);
    CHECK(large != NULL);
    if (large) {
        large[0] = 42;
        CHECK(RdcuPrData(h, TRUE, large, RDCUPR_DATA_MAX + 1, &got) && got == 1);
        CHECK(dataLength == RDCUPR_DATA_MAX);
        free(large);
    }
    RdcuPrClose(h);
    CHECK(gateClose == 1 && allocs == frees);
    printf("rdcuprgt: %d checks, %d failures\n", checks, bad);
    return bad != 0;
}
