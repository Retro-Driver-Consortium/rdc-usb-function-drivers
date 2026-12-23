/* Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng. */

#include <windows.h>

#define BLOCK_SIZE 64
#define BLOCKS 4

static HFILE result;

static void Report(const char *step, BOOL ok)
{
    _lwrite(result, "SR16 ", 5);
    _lwrite(result, step, lstrlen(step));
    if (ok) _lwrite(result, " ok=1\r\n", 7);
    else _lwrite(result, " ok=0\r\n", 7);
}

static void YieldMessages(void)
{
    MSG msg;
    while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    Yield();
}

static void EchoFailure(int port, int block, int written, int done, int last, DWORD elapsed)
{
    COMSTAT status = { 0 };
    char line[128], back[BLOCK_SIZE];
    DWORD start;
    int error, read;

    error = GetCommError(port, &status);
    wsprintf(line, "ECHO-FAIL block=%d written=%d read=%d last=%d error=%d in=%u out=%u ms=%lu",
             block, written, done, last, error, (unsigned)status.cbInQue,
             (unsigned)status.cbOutQue, elapsed);
    Report(line, FALSE);

    start = GetTickCount();
    while (GetTickCount() - start < 2000UL)
        YieldMessages();
    status.cbInQue = status.cbOutQue = 0;
    error = GetCommError(port, &status);
    read = ReadComm(port, back, sizeof(back));
    wsprintf(line, "ECHO-LATE block=%d read=%d error=%d in=%u out=%u ms=%lu",
             block, read, error, (unsigned)status.cbInQue, (unsigned)status.cbOutQue,
             GetTickCount() - start);
    Report(line, FALSE);
}

static BOOL Echo(int port)
{
    char data[BLOCK_SIZE], back[BLOCK_SIZE];
    int block, i, done, n, written;
    DWORD start, readStart;
    for (block = 0; block < BLOCKS; block++) {
        for (i = 0; i < BLOCK_SIZE; i++) data[i] = (char)(block * BLOCK_SIZE + i);
        done = n = 0;
        start = GetTickCount();
        written = WriteComm(port, data, BLOCK_SIZE);
        if (written != BLOCK_SIZE) break;
        readStart = GetTickCount();
        while (done < BLOCK_SIZE && GetTickCount() - readStart < 10000UL) {
            n = ReadComm(port, back + done, BLOCK_SIZE - done);
            if (n < 0) break;
            done += n;
            if (!n) YieldMessages();
        }
        if (done != BLOCK_SIZE) break;
        for (i = 0; i < BLOCK_SIZE && data[i] == back[i]; i++) {
        }
        if (i != BLOCK_SIZE) break;
    }
    if (block == BLOCKS) return TRUE;
    EchoFailure(port, block, written, done, n, GetTickCount() - start);
    return FALSE;
}

int PASCAL WinMain(HINSTANCE instance, HINSTANCE previous, LPSTR command, int show)
{
    DCB dcb;
    COMSTAT status;
    char name[16] = "COM3", label[sizeof(name) + 5], settings[sizeof(name) + 12];
    unsigned length;
    int port;
    BOOL ok;
    (void)instance;
    (void)previous;
    (void)show;
    result = _lcreat("A:\\SR16.TXT", 0);
    if (result == HFILE_ERROR) return 1;
    while (*command == ' ' || *command == '\t') command++;
    if (*command) {
        length = 0;
        while (*command && *command != ' ' && *command != '\t' && length < sizeof(name) - 1)
            name[length++] = *command++;
        if (*command && *command != ' ' && *command != '\t') {
            Report("PORT-NAME", FALSE);
            _lclose(result);
            return 1;
        }
        name[length] = '\0';
    }
    wsprintf(label, "OPEN %s", (LPSTR)name);
    wsprintf(settings, "%s:9600,n,8,1", (LPSTR)name);
    port = OpenComm(name, 1024, 1024);
    Report(label, port >= 0);
    if (port >= 0) {
        ok = BuildCommDCB(settings, &dcb) == 0;
        Report("BUILD-DCB", ok);
        if (ok) {
            dcb.Id = (BYTE)port;
            dcb.fBinary = TRUE;
            dcb.fNull = FALSE;
            ok = SetCommState(&dcb) == 0;
            Report("SET-STATE", ok);
            if (ok) Report("ECHO blocks=4 bytes=256", Echo(port));
        }
        Report("SETDTR", EscapeCommFunction(port, SETDTR) == 0);
        Report("CLRDTR", EscapeCommFunction(port, CLRDTR) == 0);
        Report("SETRTS", EscapeCommFunction(port, SETRTS) == 0);
        Report("CLRRTS", EscapeCommFunction(port, CLRRTS) == 0);
        Report("COMM-ERROR", GetCommError(port, &status) == 0);
        Report("CLOSE", CloseComm(port) == 0);
    }
    _lclose(result);
    return 0;
}
