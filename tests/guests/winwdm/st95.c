/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * StoreJet guest probe: Win32 error mode belongs to the process opening files.
 * Sleep yields to the Windows 95 first-install worker instead of DOS CHOICE.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
static HANDLE status = INVALID_HANDLE_VALUE;
static BYTE known[65536], randomData[65536], back[65536];

static DWORD length(const char *s)
{
    DWORD n = 0;
    while (s[n]) ++n;
    return n;
}

static int record(const char *s)
{
    DWORD n = length(s), wrote;
    return WriteFile(status, s, n, &wrote, 0) && wrote == n && FlushFileBuffers(status);
}

static int recordOpenError(const char *prefix, DWORD error)
{
    char line[48], digits[10];
    DWORD n = 0, i = 0;
    while (prefix[n]) {
        line[n] = prefix[n];
        ++n;
    }
    do {
        digits[i++] = (char)('0' + error % 10);
        error /= 10;
    } while (error);
    while (i) line[n++] = digits[--i];
    line[n++] = '\r';
    line[n++] = '\n';
    line[n] = 0;
    return record(line);
}

static int note(HANDLE channel, const char *s)
{
    DWORD n = length(s), wrote;
    if (!WriteFile(channel, s, n, &wrote, 0)) {
        record("com1-write-failed\r\n");
        return 0;
    }
    if (wrote != n) {
        record("com1-short-write\r\n");
        return 0;
    }
    return 1;
}
static int load(const char *path, BYTE *data)
{
    HANDLE f;
    DWORD got, extra;
    BYTE tail;
    int ok;
    f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0);
    if (f == INVALID_HANDLE_VALUE) return 0;
    ok = ReadFile(f, data, 65536, &got, 0) && got == 65536 &&
         ReadFile(f, &tail, 1, &extra, 0) && extra == 0;
    CloseHandle(f);
    return ok;
}
static int equal(BYTE *a, BYTE *b)
{
    DWORD i;
    for (i = 0; i < 65536; ++i) if (a[i] != b[i]) return 0;
    return 1;
}
/* The DOS box relays the result after START /W. Do not open the
 * old drive while waiting for Windows to withdraw its letter. */
static void b3(char phase, char letter)
{
    char path[] = "D:\\TESTDATA.BIN";
    char result[] = "ST DRIVE2 D ok\r\n";
    char missing[] = "ST GONE fail D\r\n";
    const char *line = phase == 'G' ? missing : "ST DRIVE2 none\r\n";
    DWORD bit = 1UL << (letter - 'A');
    unsigned i, limit = phase == 'G' ? 15 : 60;

    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
    missing[13] = letter;
    if (phase == 'R' && !load("C:\\ST\\TESTDATA.BIN", known)) limit = 0;
    for (i = 0; i <= limit; ++i) {
        DWORD drives = GetLogicalDrives();
        if (phase == 'G') {
            if (drives && !(drives & bit)) {
                line = "ST GONE ok\r\n";
                break;
            }
        } else if (limit) {
            for (path[0] = 'D'; path[0] <= 'Z'; ++path[0]) {
                if ((drives & (1UL << (path[0] - 'A'))) &&
                    load(path, back) && equal(known, back)) {
                    result[10] = path[0];
                    line = result;
                    break;
                }
            }
            if (line == result) break;
        }
        if (i < limit) Sleep(1000);
    }
    status = CreateFileA("C:\\ST\\B3.LOG", GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    if (status == INVALID_HANDLE_VALUE) {
        ExitProcess(4);
        return;
    }
    i = record(line) ? 0 : 4;
    CloseHandle(status);
    ExitProcess(i);
}

static const char *probeArgs(void)
{
    const char *p = GetCommandLineA();
    if (*p == '"') {
        ++p;
        while (*p && *p != '"') ++p;
        if (*p) ++p;
    } else {
        while (*p && *p != ' ' && *p != '\t') ++p;
    }
    while (*p == ' ' || *p == '\t') ++p;
    return p;
}

void WINAPI start(void)
{
    char path[] = "D:\\TESTDATA.BIN";
    char output[] = "D:\\RAND1.BIN";
    char probe[] = "ST PROBE D missing\r\n";
    char drive[] = "ST DRIVE D ok\r\n";
    unsigned attempt;
    HANDLE f, channel = INVALID_HANDLE_VALUE;
    DWORD wrote, error = 0;
    int ok, relay = 0, result = 1;
    const char *args = probeArgs();
    if ((args[0] == 'G' || args[0] == 'R') && args[1] == ' ' &&
        args[2] >= 'D' && args[2] <= 'Z' && !args[3]) {
        b3(args[0], args[2]);
        return;
    }
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
    status = CreateFileA("C:\\ST\\STATUS.TXT", GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    if (status == INVALID_HANDLE_VALUE) {
        ExitProcess(4);
        return;
    }
    if (!record("entered\r\n")) {
        result = 4;
        goto done;
    }
    for (attempt = 0; attempt < 6; ++attempt) {
        channel = CreateFileA("COM1", GENERIC_READ | GENERIC_WRITE, 0, 0, OPEN_EXISTING, 0, 0);
        if (channel != INVALID_HANDLE_VALUE) break;
        error = GetLastError();
        if (attempt == 0 && !recordOpenError("com1-open-error=", error)) goto status_failed;
        if (attempt < 5) Sleep(1000);
    }
    if (channel == INVALID_HANDLE_VALUE) {
        if (!recordOpenError("com1-open-last-error=", error)) goto status_failed;
        /* The OSR2 base can reach the UART from DOS without a VCOMM port. */
        channel = CreateFileA("C:\\ST\\PROBE.LOG", GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
        if (channel == INVALID_HANDLE_VALUE) {
            if (!record("com1-open-failed\r\n")) goto status_failed;
            result = 2;
            goto done;
        }
        relay = 1;
        if (!record("com1-dos-relay\r\n")) goto status_failed;
    }
    if (!note(channel, "ST BEGIN\r\n")) goto serial_failed;
    if (!load("C:\\ST\\TESTDATA.BIN", known) || !load("C:\\ST\\RAND.BIN", randomData)) goto failed;
    for (attempt = 0; attempt < 181; ++attempt) {
        for (path[0] = 'D'; path[0] <= 'P'; ++path[0]) {
            probe[9] = path[0];
            if (load(path, back) && equal(known, back)) goto found;
            if (!note(channel, probe)) goto serial_failed;
        }
        Sleep(1000);
    }
    if (!note(channel, "ST DRIVE none\r\n")) goto serial_failed;
    goto failed;
found:
    drive[9] = path[0];
    output[0] = path[0];
    if (!note(channel, drive) || !note(channel, "ST READ ok\r\n")) goto serial_failed;
    f = CreateFileA(output, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    if (f == INVALID_HANDLE_VALUE) goto failed;
    ok = WriteFile(f, randomData, 65536, &wrote, 0) && wrote == 65536;
    if (!FlushFileBuffers(f)) ok = 0;
    CloseHandle(f);
    if (!ok || !load(output, back) || !equal(randomData, back)) goto failed;
    if (!note(channel, "ST WRITE ok\r\nST END\r\n")) goto serial_failed;
    result = 0;
    goto done;
failed:
    if (!note(channel, "ST WRITE fail\r\nST END\r\n")) goto serial_failed;
    goto done;
serial_failed:
    result = 3;
    goto done;
status_failed:
    result = 4;
done:
    if (channel != INVALID_HANDLE_VALUE) {
        if (relay && !FlushFileBuffers(channel)) {
            record("com1-write-failed\r\n");
            result = 3;
        }
        CloseHandle(channel);
    }
    if (!record(result ? "exit failed\r\n" : "exit ok\r\n")) result = 4;
    CloseHandle(status);
    ExitProcess(result);
}
