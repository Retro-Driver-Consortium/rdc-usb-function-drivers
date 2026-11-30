/* rdcuerrm.c - run a command with inherited critical-error suppression.
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * Empty removable drives must not stop the NT 3.1 volume search.
 */
#include <windows.h>

void __cdecl mainCRTStartup(void)
{
    const char *p = GetCommandLineA();
    static STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    HANDLE heap = GetProcessHeap();
    char *command;
    DWORD code = 1;
    int quoted;

    SetErrorMode(SEM_FAILCRITICALERRORS);
    while (*p == ' ' || *p == '\t') p++;
    quoted = *p == '"';
    if (quoted) p++;
    while (*p && (quoted ? *p != '"' : (*p != ' ' && *p != '\t'))) p++;
    if (quoted && *p == '"') p++;
    while (*p == ' ' || *p == '\t') p++;
    if (!*p) ExitProcess(1);

    command = HeapAlloc(heap, 0, lstrlenA(p) + sizeof("cmd.exe /c "));
    if (!command) ExitProcess(1);
    lstrcpyA(command, "cmd.exe /c ");
    lstrcpyA(command + sizeof("cmd.exe /c ") - 1, p);
    si.cb = sizeof(si);
    if (CreateProcessA(NULL, command, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) {
        CloseHandle(pi.hThread);
        if (WaitForSingleObject(pi.hProcess, INFINITE) == WAIT_OBJECT_0) {
            if (!GetExitCodeProcess(pi.hProcess, &code)) code = 1;
        }
        CloseHandle(pi.hProcess);
    }
    HeapFree(heap, 0, command);
    ExitProcess(code);
}
