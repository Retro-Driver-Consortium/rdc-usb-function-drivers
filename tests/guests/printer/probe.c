/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Guest transport probe; no successful spooler job is inferred from it.
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "rdcuprdi.h"
#include "rdcuprgw.h"
int main(int argc, char **argv)
{
    HANDLE h = INVALID_HANDLE_VALUE;
    BYTE data[256], sent[] = "RDC printer transport test\r\n";
    DWORD got = 0, n;
    int fail = 0;
    RDCUPR_TIMEOUTS t;
    if (argc > 1 && !strcmp(argv[1], "note")) {
        printf("SR %s\n", argc > 2 ? argv[2] : "NOTE"); return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "gone")) return 0;
    for (n = 0; n < 120; n++) {
        h = RdcuPrOpen(1, TRUE);
        if (h != INVALID_HANDLE_VALUE) break;
        Sleep(1000);
    }
    printf("PR OPEN %d error %lu\n", h != INVALID_HANDLE_VALUE, GetLastError());
    if (h == INVALID_HANDLE_VALUE) return 1;
    if (argc > 1 && !strcmp(argv[1], "wait")) { RdcuPrClose(h); return 0; }
    t.WriteMs = 10000; t.ReadMs = 1000;
    RdcuPrControl(h, RDCUPR_IOCTL_SET_TIMEOUTS, &t, sizeof(t), NULL, 0, NULL);
    memset(data, 0, sizeof(data));
    n = RdcuPrControl(h, RDCUPR_IOCTL_GET_1284_ID, NULL, 0, data, sizeof(data), &got);
    printf("PR ID %lu bytes %lu\n", n, got);
    if (!n || got < 2) fail++;
    n = RdcuPrControl(h, RDCUPR_IOCTL_GET_LPT_STATUS, NULL, 0, data, 1, &got);
    printf("PR STATUS %lu byte %u\n", n, data[0]);
    if (!n || got != 1 || data[0] != 0x18) fail++;
    n = RdcuPrControl(h, RDCUPR_IOCTL_SOFT_RESET, NULL, 0, NULL, 0, &got);
    printf("PR RESET %lu\n", n);
    if (!n) fail++;
    n = RdcuPrData(h, TRUE, sent, sizeof(sent) - 1, &got);
    printf("PR WRITE %lu bytes %lu\n", n, got);
    if (!n || got != sizeof(sent) - 1) fail++;
    memset(data, 0, sizeof(data));
    n = RdcuPrData(h, FALSE, data, sizeof(data), &got);
    printf("PR READ %lu bytes %lu\n", n, got);
    if (!n || got != sizeof(sent) - 1 || memcmp(data, sent, sizeof(sent) - 1)) fail++;
    RdcuPrClose(h);
    printf("PR END failures %d\n", fail);
    return fail != 0;
}
