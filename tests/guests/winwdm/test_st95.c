/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Host-only API fake: no volume or serial port is opened.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <setjmp.h>
static jmp_buf done;
enum { immediate, delayed, retry, relayOk, openFailed, writeFailed, shortWrite, dataMismatch };
static int mode, scenario, sleeps, exitCode, tooFar, writes, flushes;
static int serialClosed, statusClosed, statusFlushes, badData;
static int opens, errorReads, relayOpens, relayWrites, relayClosed, relayFlushes;
static DWORD lastError;
static char logText[20000];
static char statusText[128];
static unsigned used, statusUsed;
static DWORD positions[8];
static const char *command = "RST95.EXE";
static DWORD driveMask, driveNext;
static unsigned driveDelay;
static int bitmapCalls, b3Reads, b3Files;
static LPSTR WINAPI fakeCommand(void) { return (LPSTR)command; }
static DWORD WINAPI fakeDrives(void)
{
    ++bitmapCalls;
    if (!mode) tooFar = 1;
    return (unsigned)sleeps < driveDelay ? driveMask : driveNext;
}
static HANDLE WINAPI fakeOpen(LPCSTR p, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa,
                             DWORD creation, DWORD flags, HANDLE templateFile)
{
    (void)sa; (void)flags; (void)templateFile;
    lastError = 0;
    if (!mode) tooFar = 1;
    if (!strcmp(p, "C:\\ST\\B3.LOG")) {
        ++b3Files;
        return creation == CREATE_ALWAYS ? (HANDLE)7 : INVALID_HANDLE_VALUE;
    }
    if (strstr(command, " R ")) {
        ++b3Reads;
        if (p[0] == 'E') { positions[6] = 0; return (HANDLE)6; }
        if (p[0] == 'M') { positions[4] = 0; return (HANDLE)4; }
        if (p[0] != 'C') tooFar = 1;
    }
    if (!strcmp(p, "COM1")) {
        if (access != (GENERIC_READ | GENERIC_WRITE) || share || creation != OPEN_EXISTING ||
            strncmp(statusText, "entered\r\n", 9) || statusFlushes != (opens ? 2 : 1) ||
            sleeps != opens) tooFar = 1;
        ++opens;
        if (scenario == openFailed || scenario == relayOk || (scenario == retry && opens < 3)) {
            lastError = opens == 1 ? 5 : 1234567890UL;
            return INVALID_HANDLE_VALUE;
        }
        return (HANDLE)1;
    }
    if (!strcmp(p, "C:\\ST\\PROBE.LOG")) {
        if (access != GENERIC_WRITE || share || creation != CREATE_ALWAYS ||
            opens != 6 || errorReads != 6 || statusFlushes != 3) tooFar = 1;
        ++relayOpens;
        return scenario == openFailed ? INVALID_HANDLE_VALUE : (HANDLE)8;
    }
    if (!strcmp(p, "C:\\ST\\TESTDATA.BIN")) return (HANDLE)2;
    if (!strcmp(p, "C:\\ST\\RAND.BIN")) return (HANDLE)3;
    if (p[0] == 'F' && (scenario != delayed || sleeps)) tooFar = 1;
    if (!strcmp(p, "C:\\ST\\STATUS.TXT") && creation == CREATE_ALWAYS) return (HANDLE)7;
    if (p[0] == 'E' && (sleeps || scenario != delayed)) {
        if (creation == CREATE_ALWAYS) { ++writes; return (HANDLE)5; }
        positions[4] = 0;
        if (strstr(p, "RAND1")) return (HANDLE)6;
        return (HANDLE)4;
    }
    return INVALID_HANDLE_VALUE;
}
static BOOL WINAPI fakeRead(HANDLE f, LPVOID b, DWORD n, LPDWORD got, LPOVERLAPPED o)
{
    unsigned id = (unsigned)f;
    DWORD i;
    (void)o;
    if (positions[id]) { *got = 0; return TRUE; }
    for (i = 0; i < n; ++i)
        ((BYTE *)b)[i] = (BYTE)((id == 3 || (id == 6 && scenario != dataMismatch)) ? i + 1 : i);
    positions[id] += n;
    *got = n;
    return TRUE;
}
static BOOL WINAPI fakeWrite(HANDLE f, LPCVOID b, DWORD n, LPDWORD wrote, LPOVERLAPPED o)
{
    DWORD i;
    (void)o;
    *wrote = n;
    if (f == (HANDLE)1 || f == (HANDLE)8) {
        if (f == (HANDLE)8) ++relayWrites;
        if (scenario == writeFailed) return FALSE;
        if (scenario == shortWrite) *wrote = n - 1;
        if (used + *wrote >= sizeof(logText)) return FALSE;
        memcpy(logText + used, b, *wrote);
        used += *wrote;
        logText[used] = 0;
    } else if (f == (HANDLE)7) {
        lastError = 999;
        if (statusUsed + n >= sizeof(statusText)) return FALSE;
        memcpy(statusText + statusUsed, b, n);
        statusUsed += n;
        statusText[statusUsed] = 0;
    } else if (f == (HANDLE)5) {
        if (n != 65536) badData = 1;
        for (i = 0; i < n; ++i)
            if (((const BYTE *)b)[i] != (BYTE)(i + 1)) badData = 1;
    }
    return TRUE;
}
static BOOL WINAPI fakeClose(HANDLE f)
{
    if (f == (HANDLE)1) ++serialClosed;
    if (f == (HANDLE)7) ++statusClosed;
    if (f == (HANDLE)8) {
        if (relayFlushes != 1) tooFar = 1;
        ++relayClosed;
    }
    return TRUE;
}
static BOOL WINAPI fakeFlush(HANDLE f)
{
    if (f == (HANDLE)7) ++statusFlushes;
    if (f == (HANDLE)5) ++flushes;
    if (f == (HANDLE)8) ++relayFlushes;
    return TRUE;
}
static UINT WINAPI fakeMode(UINT n) { mode = (n & SEM_FAILCRITICALERRORS) != 0; return 0; }
static VOID WINAPI fakeSleep(DWORD n) { if (n != 1000) tooFar = 1; ++sleeps; lastError = 999; }
static DWORD WINAPI fakeError(void) { ++errorReads; return lastError; }
static VOID WINAPI fakeExit(UINT n) { exitCode = n; longjmp(done, 1); }
#define CreateFileA fakeOpen
#define ReadFile fakeRead
#define WriteFile fakeWrite
#define CloseHandle fakeClose
#define FlushFileBuffers fakeFlush
#define SetErrorMode fakeMode
#define Sleep fakeSleep
#define GetLastError fakeError
#define ExitProcess fakeExit
#define GetCommandLineA fakeCommand
#define GetLogicalDrives fakeDrives
#include "st95.c"
int main(void)
{
    static const struct {
        int result;
        const char *local;
    } expected[] = {
        {0, "entered\r\nexit ok\r\n"},
        {0, "entered\r\nexit ok\r\n"},
        {0, "entered\r\ncom1-open-error=5\r\nexit ok\r\n"},
        {0, "entered\r\ncom1-open-error=5\r\ncom1-open-last-error=1234567890\r\ncom1-dos-relay\r\nexit ok\r\n"},
        {2, "entered\r\ncom1-open-error=5\r\ncom1-open-last-error=1234567890\r\ncom1-open-failed\r\nexit failed\r\n"},
        {3, "entered\r\ncom1-write-failed\r\nexit failed\r\n"},
        {3, "entered\r\ncom1-short-write\r\nexit failed\r\n"},
        {1, "entered\r\nexit failed\r\n"}
    };
    int bad = 0;
    for (scenario = immediate; scenario <= dataMismatch; ++scenario) {
        int storage = scenario <= relayOk || scenario == dataMismatch;
        int exhausted = scenario == openFailed || scenario == relayOk;
        mode = sleeps = tooFar = writes = flushes = 0;
        serialClosed = statusClosed = statusFlushes = badData = 0;
        opens = errorReads = relayOpens = relayWrites = relayClosed = relayFlushes = 0;
        used = statusUsed = 0;
        logText[0] = statusText[0] = 0;
        memset(positions, 0, sizeof(positions));
        if (!setjmp(done)) start();
        if (exitCode != expected[scenario].result || strcmp(statusText, expected[scenario].local) ||
            !mode || tooFar || badData || writes != storage || flushes != storage ||
            opens != (exhausted ? 6 : scenario == retry ? 3 : 1) ||
            errorReads != (exhausted ? 6 : scenario == retry ? 2 : 0) ||
            sleeps != (exhausted ? 5 : scenario == retry ? 2 : scenario == delayed ? 1 : 0) ||
            relayOpens != exhausted || (relayWrites != 0) != (scenario == relayOk) ||
            relayClosed != (scenario == relayOk) ||
            serialClosed != !exhausted || statusClosed != 1 ||
            (storage && (!strstr(logText, "ST DRIVE E ok") || !strstr(logText, "ST READ ok") ||
                         !strstr(logText, scenario == dataMismatch ? "ST WRITE fail" : "ST WRITE ok") ||
                         !strstr(logText, "ST END"))) || (scenario == delayed && !sleeps)) {
            printf("st95: scenario %d failed (exit %d, status %s)\n", scenario, exitCode, statusText);
            ++bad;
        }
    }
    {
        static const struct {
            const char *arg, *line;
            DWORD before, after;
            unsigned delay;
            int waits, reads;
        } cases[] = {
            {"\"C:\\A B\\RST95.EXE\" G D", "ST GONE ok\r\n", 12, 4, 2, 2, 0},
            {"RST95.EXE G D", "ST GONE fail D\r\n", 12, 12, 0, 15, 0},
            {"RST95.EXE G D", "ST GONE fail D\r\n", 0, 0, 0, 15, 0},
            {"RST95.EXE R D", "ST DRIVE2 M ok\r\n", 20, 4116, 2, 2, 5},
            {"RST95.EXE R D", "ST DRIVE2 none\r\n", 4, 4, 0, 60, 1}
        };
        unsigned i;
        scenario = immediate;
        for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
            command = cases[i].arg;
            mode = sleeps = tooFar = opens = bitmapCalls = b3Reads = b3Files = 0;
            statusUsed = 0;
            statusText[0] = 0;
            memset(positions, 0, sizeof(positions));
            driveMask = cases[i].before;
            driveNext = cases[i].after;
            driveDelay = cases[i].delay;
            if (!setjmp(done)) start();
            if (exitCode || !mode || tooFar || opens || b3Files != 1 ||
                sleeps != cases[i].waits || bitmapCalls != sleeps + 1 ||
                b3Reads != cases[i].reads || strcmp(statusText, cases[i].line)) {
                printf("st95: B3 scenario %u failed (exit %d, status %s)\n", i, exitCode, statusText);
                ++bad;
            }
        }
        printf("st95: %d scenarios, %d failed\n", dataMismatch + 1 + i, bad);
    }
    return bad != 0;
}
