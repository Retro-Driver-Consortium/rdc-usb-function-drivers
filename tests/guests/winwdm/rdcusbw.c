/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copy the medium's 4 MiB test file to the UAS volume, then reopen the
 * volume file and compare its bytes. Unbuffered I/O on the UAS volume
 * lets the storage stack see the full request instead of cache-sized I/O.
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MIB (1024UL * 1024UL)
#define TOTAL (4 * MIB)

/* Windows 2000 has no SC.EXE. Read the same SCM state on that guest. */
static int query_service(const char *name)
{
    SC_HANDLE manager, service;
    SERVICE_STATUS status;
    BOOL ok = FALSE;

    manager = OpenSCManagerA(NULL, NULL, SC_MANAGER_CONNECT);
    if (manager) {
        service = OpenServiceA(manager, name, SERVICE_QUERY_STATUS);
        if (service) {
            ok = QueryServiceStatus(service, &status);
            CloseServiceHandle(service);
        }
        CloseServiceHandle(manager);
    }
    if (!ok) {
        printf("cannot query service %s\n", name);
        return 1;
    }
    printf("SERVICE_NAME: %s\nSTATE : %lu %s\n", name, status.dwCurrentState,
           status.dwCurrentState == SERVICE_RUNNING ? "RUNNING" : "");
    return 0;
}

int main(int argc, char **argv)
{
    HANDLE source = INVALID_HANDLE_VALUE, target = INVALID_HANDLE_VALUE;
    char *input = NULL, *output = NULL;
    DWORD size, offset, moved, chunk = MIB, request;
    char *end;
    const char *step;
    int rc = 1;

    if (argc != 3 && argc != 4) {
        puts("usage: rdcusbw source target [request bytes]");
        return 1;
    }
    if (argc == 3 && strcmp(argv[1], "--query-service") == 0)
        return query_service(argv[2]);
    if (argc == 4) {
        chunk = strtoul(argv[3], &end, 10);
        if (*end || chunk < 65536 || chunk > 2 * MIB || chunk % 4096) {
            puts("request size must be 65536 to 2097152 in 4096-byte steps");
            return 1;
        }
    }
    step = "open source";
    source = CreateFileA(argv[1], GENERIC_READ, FILE_SHARE_READ, NULL,
                         OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (source == INVALID_HANDLE_VALUE)
        goto failed;
    size = GetFileSize(source, NULL);
    if (size != TOTAL) {
        printf("source size %lu, expected %lu\n", size, TOTAL);
        goto done;
    }
    step = "allocate sector-aligned buffers";
    input = VirtualAlloc(NULL, chunk, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    output = VirtualAlloc(NULL, chunk, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!input || !output)
        goto failed;

    step = "open target for direct write";
    target = CreateFileA(argv[2], GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                         FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH, NULL);
    if (target == INVALID_HANDLE_VALUE)
        goto failed;
    for (offset = 0; offset < TOTAL; offset += request) {
        request = min(chunk, TOTAL - offset);
        step = "read source";
        if (!ReadFile(source, input, request, &moved, NULL))
            goto failed;
        if (moved != request)
            goto short_io;
        step = "write target";
        if (!WriteFile(target, input, request, &moved, NULL))
            goto failed;
        if (moved != request)
            goto short_io;
    }
    step = "flush target";
    if (!FlushFileBuffers(target))
        goto failed;
    CloseHandle(target);
    step = "reopen target for direct read";
    target = CreateFileA(argv[2], GENERIC_READ, 0, NULL, OPEN_EXISTING,
                         FILE_FLAG_NO_BUFFERING, NULL);
    if (target == INVALID_HANDLE_VALUE)
        goto failed;
    size = GetFileSize(target, NULL);
    if (size != TOTAL) {
        printf("target size %lu, expected %lu\n", size, TOTAL);
        goto done;
    }
    step = "rewind source";
    if (SetFilePointer(source, 0, NULL, FILE_BEGIN) != 0)
        goto failed;
    for (offset = 0; offset < TOTAL; offset += request) {
        request = min(chunk, TOTAL - offset);
        step = "reread source";
        if (!ReadFile(source, input, request, &moved, NULL))
            goto failed;
        if (moved != request)
            goto short_io;
        step = "read back target";
        if (!ReadFile(target, output, request, &moved, NULL))
            goto failed;
        if (moved != request)
            goto short_io;
        if (memcmp(input, output, request) != 0) {
            printf("compare failed in chunk at byte %lu\n", offset);
            goto done;
        }
    }
    printf("copied and compared %lu bytes, unbuffered request %lu bytes\n", TOTAL, chunk);
    rc = 0;
    goto done;

short_io:
    printf("%s at byte %lu: %lu of %lu bytes moved\n", step, offset, moved, request);
    goto done;
failed:
    printf("%s failed: error %lu\n", step, GetLastError());
done:
    if (target != INVALID_HANDLE_VALUE)
        CloseHandle(target);
    if (source != INVALID_HANDLE_VALUE)
        CloseHandle(source);
    if (output)
        VirtualFree(output, 0, MEM_RELEASE);
    if (input)
        VirtualFree(input, 0, MEM_RELEASE);
    return rc;
}
