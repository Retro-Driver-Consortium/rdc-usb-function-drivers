/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Record 0058. Gateway ABI facts from rdc-winwdm's src/include/wk_gate.h.
 */
#include <windows.h>
#include "rdcuprdi.h"
#include "rdcuprco.h"
#include "rdcuprgw.h"

#define PR_GATE_VERSION 0x83372800UL
#define PR_GATE_OPEN    0x83372804UL
#define PR_GATE_CLOSE   0x83372808UL

typedef struct PR_DOOR {
    HANDLE File;
    BOOL Gateway;
} PR_DOOR;

HANDLE RdcuPrOpen(DWORD number, BOOL writing)
{
    char path[16];
    PR_DOOR *d;
    DWORD got, access = GENERIC_READ | (writing ? GENERIC_WRITE : 0);
    DWORD info[4];
    struct { DWORD Access; char Name[16]; } request;
    DWORD i;

    if (!RdcuPrDevicePath(number, path))
        return INVALID_HANDLE_VALUE;
    d = (PR_DOOR *)LocalAlloc(LPTR, sizeof(*d));
    if (!d)
        return INVALID_HANDLE_VALUE;
    d->File = CreateFileA(path, access, FILE_SHARE_READ | FILE_SHARE_WRITE,
                          NULL, OPEN_EXISTING, 0, NULL);
    if (d->File == INVALID_HANDLE_VALUE) {
        d->File = CreateFileA("\\\\.\\WDMKIT", access, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              NULL, OPEN_EXISTING, 0, NULL);
        if (d->File == INVALID_HANDLE_VALUE)
            goto fail;
        for (i = 0; i < 4; i++) info[i] = 0;
        if (!DeviceIoControl(d->File, PR_GATE_VERSION, NULL, 0, info, sizeof(info), &got, NULL) ||
            got != sizeof(info) || info[0] != 1 || info[1] < RDCUPR_DATA_MAX)
            goto fail;
        request.Access = access;
        for (i = 0; path[i + 4]; i++) request.Name[i] = path[i + 4];
        request.Name[i] = 0;
        if (!DeviceIoControl(d->File, PR_GATE_OPEN, &request, sizeof(DWORD) + i + 1,
                             NULL, 0, &got, NULL))
            goto fail;
        d->Gateway = TRUE;
    }
    return (HANDLE)d;
fail:
    if (d->File != INVALID_HANDLE_VALUE) CloseHandle(d->File);
    LocalFree(d);
    return INVALID_HANDLE_VALUE;
}

void RdcuPrClose(HANDLE door)
{
    PR_DOOR *d = (PR_DOOR *)door;
    DWORD got;
    if (d->Gateway)
        DeviceIoControl(d->File, PR_GATE_CLOSE, NULL, 0, NULL, 0, &got, NULL);
    CloseHandle(d->File);
    LocalFree(d);
}

BOOL RdcuPrControl(HANDLE door, DWORD code, void *in, DWORD inLen,
                   void *out, DWORD outLen, DWORD *got)
{
    PR_DOOR *d = (PR_DOOR *)door;
    RDCUPR_TIMEOUTS limits;
    DWORD dummy;
    if (d->Gateway && code == RDCUPR_IOCTL_SET_TIMEOUTS && inLen >= sizeof(limits)) {
        limits = *(RDCUPR_TIMEOUTS *)in;
        if (!limits.WriteMs || limits.WriteMs > 20000) limits.WriteMs = 20000;
        if (limits.ReadMs > 20000) limits.ReadMs = 20000;
        in = &limits;
        inLen = sizeof(limits);
    }
    return DeviceIoControl(d->File, code, in, inLen, out, outLen, got ? got : &dummy, NULL);
}

BOOL RdcuPrData(HANDLE door, BOOL writing, void *data, DWORD length, DWORD *got)
{
    PR_DOOR *d = (PR_DOOR *)door;
    BYTE *buffer;
    DWORD i, moved = 0;
    BOOL ok;
    *got = 0;
    if (!d->Gateway)
        return writing ? WriteFile(d->File, data, length, got, NULL) :
                         ReadFile(d->File, data, length, got, NULL);
    if (length > RDCUPR_DATA_MAX) length = RDCUPR_DATA_MAX;
    if (!length) return TRUE;
    /* The gateway output must be private, writable pages. A spooler's
       source may be shared or read-only, even for a successful write. */
    buffer = (BYTE *)LocalAlloc(LPTR, length);
    if (!buffer) return FALSE;
    for (i = 0; i < length; i++) buffer[i] = 0;
    if (writing)
        for (i = 0; i < length; i++) buffer[i] = ((BYTE *)data)[i];
    ok = DeviceIoControl(d->File, writing ? RDCUPR_IOCTL_WRITE_DATA : RDCUPR_IOCTL_READ_DATA,
                         writing ? buffer : NULL, writing ? length : 0,
                         buffer, length, &moved, NULL);
    if (ok && moved <= length) {
        if (!writing)
            for (i = 0; i < moved; i++) ((BYTE *)data)[i] = buffer[i];
        *got = moved;
    } else {
        ok = FALSE;
    }
    LocalFree(buffer);
    return ok;
}
