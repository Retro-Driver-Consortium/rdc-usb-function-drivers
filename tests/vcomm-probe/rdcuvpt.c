/*
 * rdcuvpt.c - the test program of the VCOMM probe (design record 0013,
 * section 7.1; docs/testing/serial-vcomm-probe.md). Test code only. A
 * Win32 console program for Windows 95 to XP, built with MSVC 6.0 with no
 * C run time; every line it writes goes to its standard output, which the
 * guest scripts send to COM1.
 *
 *   rdcuvpt open NAME N        N times: the port opened by name, its state
 *                              read and set (9600 8N1), DTR raised, the
 *                              modem status and properties read, four bytes
 *                              written and read back (the probe's port is a
 *                              loopback), closed
 *   rdcuvpt held NAME DEVID    the port opened and used, then the device
 *                              DEVID removed with no query while the port
 *                              is open (cfgmgr32), the port used again,
 *                              closed, opened again; the root enumerated
 *                              again and the port opened once more
 *   rdcuvpt mode DEVID N       the probe's RdcUsbSerialProbeMode set to N in
 *                              the driver key of DEVID (Windows 9x)
 *   rdcuvpt cmr DEVID          DEVID removed with no query
 *   rdcuvpt cmenum             the root enumerated again
 *   rdcuvpt svc install|start|stop|delete NAME [PATH]   a kernel service (NT)
 *   rdcuvpt regdw SUBKEY NAME VALUE                     HKLM\SUBKEY's NAME
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

/* ---- output -------------------------------------------------------------- */

static HANDLE g_Out;

static void Put(const char *s)
{
    DWORD n = 0, w;
    while (s[n]) n++;
    WriteFile(g_Out, s, n, &w, NULL);
}

static void PutU(DWORD v)
{
    char b[12];
    int n = 11;
    b[n] = 0;
    do { b[--n] = (char)('0' + v % 10); v /= 10; } while (v);
    Put(b + n);
}

static void PutX(DWORD v)
{
    char b[9];
    int i;
    for (i = 7; i >= 0; i--) { b[i] = "0123456789abcdef"[v & 15]; v >>= 4; }
    b[8] = 0;
    Put(b);
}

static void Line(const char *what, BOOL ok)
{
    Put("  ");
    Put(what);
    if (ok) {
        Put(": ok\r\n");
    } else {
        Put(": failed, error ");
        PutU(GetLastError());
        Put("\r\n");
    }
}

/* ---- the command line --------------------------------------------------- */

static int g_Argc;
static char *g_Argv[8];

static void Split(char *p)
{
    int quoted;
    while (*p && g_Argc < 8) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        quoted = *p == '"';
        if (quoted) p++;
        g_Argv[g_Argc++] = p;
        while (*p && (quoted ? *p != '"' : (*p != ' ' && *p != '\t'))) p++;
        if (*p) *p++ = 0;
    }
}

static int Eq(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

static DWORD Num(const char *s)
{
    DWORD v = 0;
    while (*s >= '0' && *s <= '9') v = v * 10 + (DWORD)(*s++ - '0');
    return v;
}

/* ---- the port ------------------------------------------------------------- */

static HANDLE OpenPort(const char *name)
{
    HANDLE h = CreateFileA(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    Put("  open ");
    Put(name);
    if (h == INVALID_HANDLE_VALUE) {
        Put(": failed, error ");
        PutU(GetLastError());
        Put("\r\n");
    } else {
        Put(": ok\r\n");
    }
    return h;
}

/* One use of an open port; returns 1 when every step succeeded and the four
   bytes came back. */
static int UsePort(HANDLE h)
{
    DCB dcb;
    COMMTIMEOUTS to;
    COMMPROP cp;
    DWORD ms = 0, n = 0, all = 1;
    char out[4] = { 'R', 'D', 'C', 'U' }, in[8];
    BOOL r;

    dcb.DCBlength = sizeof(dcb);
    r = GetCommState(h, &dcb); Line("GetCommState", r); all &= r;
    dcb.BaudRate = 9600; dcb.ByteSize = 8; dcb.Parity = NOPARITY; dcb.StopBits = ONESTOPBIT;
    r = SetCommState(h, &dcb); Line("SetCommState 9600 8N1", r); all &= r;
    to.ReadIntervalTimeout = 0; to.ReadTotalTimeoutMultiplier = 0; to.ReadTotalTimeoutConstant = 1000;
    to.WriteTotalTimeoutMultiplier = 0; to.WriteTotalTimeoutConstant = 1000;
    r = SetCommTimeouts(h, &to); Line("SetCommTimeouts", r); all &= r;
    r = EscapeCommFunction(h, SETDTR); Line("EscapeCommFunction SETDTR", r); all &= r;
    r = GetCommModemStatus(h, &ms); Line("GetCommModemStatus", r); all &= r;
    Put("    modem status "); PutX(ms); Put("\r\n");
    r = GetCommProperties(h, &cp); Line("GetCommProperties", r); all &= r;
    r = WriteFile(h, out, 4, &n, NULL); Line("WriteFile 4", r && n == 4); all &= r && n == 4;
    n = 0;
    r = ReadFile(h, in, 4, &n, NULL);
    Line("ReadFile 4", r && n == 4 && in[0] == 'R' && in[3] == 'U');
    Put("    read "); PutU(n); Put(" bytes\r\n");
    all &= r && n == 4 && in[0] == 'R' && in[3] == 'U';
    return (int)all;
}

static int CmdOpen(const char *name, DWORD times)
{
    DWORD i, good = 0;
    HANDLE h;
    for (i = 1; i <= times; i++) {
        Put("OPEN "); PutU(i); Put("\r\n");
        h = OpenPort(name);
        if (h == INVALID_HANDLE_VALUE)
            continue;
        if (UsePort(h))
            good++;
        Line("CloseHandle", CloseHandle(h));
    }
    Put("OPEN-RESULT "); PutU(good); Put(" of "); PutU(times); Put("\r\n");
    return good == times ? 0 : 1;
}

/* ---- the configuration manager (Windows 9x, cfgmgr32) ------------------- */

typedef DWORD (WINAPI *CM_LOCATE)(DWORD *, char *, ULONG);
typedef DWORD (WINAPI *CM_DN)(DWORD, ULONG);
static CM_LOCATE g_Loc;
static CM_DN g_Rm, g_En;

static int CmLoad(void)
{
    HMODULE m = LoadLibraryA("cfgmgr32.dll");
    if (m == NULL) { Put("  cfgmgr32.dll: not loaded\r\n"); return 0; }
    g_Loc = (CM_LOCATE)GetProcAddress(m, "CM_Locate_DevNodeA");
    g_Rm = (CM_DN)GetProcAddress(m, "CM_Remove_SubTree");
    g_En = (CM_DN)GetProcAddress(m, "CM_Reenumerate_DevNode");
    return g_Loc && g_Rm && g_En;
}

static DWORD CmRemove(char *dev)
{
    DWORD dn = 0, r;
    if (!CmLoad()) return 0xFFFFFFFF;
    r = g_Loc(&dn, dev, 0);
    if (r == 0)
        r = g_Rm(dn, 1 /* CM_REMOVE_UI_NOT_OK */);
    Put("  CM_Remove_SubTree "); Put(dev); Put(": "); PutU(r); Put("\r\n");
    return r;
}

static DWORD CmEnum(void)
{
    DWORD dn = 0, r;
    if (!CmLoad()) return 0xFFFFFFFF;
    r = g_Loc(&dn, NULL, 0);
    if (r == 0)
        r = g_En(dn, 0);
    Put("  CM_Reenumerate_DevNode root: "); PutU(r); Put("\r\n");
    Sleep(5000);
    return r;
}

static int CmdHeld(const char *name, char *dev)
{
    HANDLE h;
    DWORD ms = 0, n = 0;
    char b[4] = { 'g', 'o', 'n', 'e' };

    Put("HELD before the removal\r\n");
    h = OpenPort(name);
    if (h == INVALID_HANDLE_VALUE)
        return 1;
    UsePort(h);
    Put("HELD the removal\r\n");
    CmRemove(dev);
    Sleep(3000);
    Put("HELD after the removal, the handle still open\r\n");
    Line("GetCommModemStatus", GetCommModemStatus(h, &ms));
    Put("    modem status "); PutX(ms); Put("\r\n");
    Line("WriteFile 4", WriteFile(h, b, 4, &n, NULL) && n == 4);
    n = 0;
    Line("ReadFile 4", ReadFile(h, b, 4, &n, NULL) && n == 4);
    Put("    read "); PutU(n); Put(" bytes\r\n");
    Line("CloseHandle", CloseHandle(h));
    Put("HELD opened again, the device still removed\r\n");
    h = OpenPort(name);
    if (h != INVALID_HANDLE_VALUE)
        Line("CloseHandle", CloseHandle(h));
    Put("HELD the root enumerated again\r\n");
    CmEnum();
    Sleep(5000);
    return CmdOpen(name, 2);
}

/* ---- the registry and services ------------------------------------------- */

static int CmdMode(const char *dev, DWORD mode)
{
    char path[200], drv[80];
    HKEY k;
    DWORD type, len = sizeof(drv), i, j;
    LONG r;

    for (i = 0, j = 0; "Enum\\"[j]; j++) path[i++] = "Enum\\"[j];
    for (j = 0; dev[j] && i < 150; j++) path[i++] = dev[j];
    path[i] = 0;
    r = RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_READ, &k);
    if (r == 0) {
        r = RegQueryValueExA(k, "Driver", NULL, &type, (BYTE *)drv, &len);
        RegCloseKey(k);
    }
    if (r != 0) { Put("  the device's Driver value: error "); PutU((DWORD)r); Put("\r\n"); return 1; }
    for (i = 0, j = 0; "System\\CurrentControlSet\\Services\\Class\\"[j]; j++)
        path[i++] = "System\\CurrentControlSet\\Services\\Class\\"[j];
    for (j = 0; drv[j] && i < 190; j++) path[i++] = drv[j];
    path[i] = 0;
    r = RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_WRITE, &k);
    if (r == 0) {
        r = RegSetValueExA(k, "RdcUsbSerialProbeMode", 0, REG_DWORD, (BYTE *)&mode, 4);
        RegCloseKey(k);
    }
    Put("  HKLM\\"); Put(path); Put(" RdcUsbSerialProbeMode "); PutU(mode);
    Put(": "); PutU((DWORD)r); Put("\r\n");
    return r != 0;
}

static int CmdRegDw(const char *sub, const char *name, DWORD v)
{
    HKEY k;
    DWORD disp;
    LONG r = RegCreateKeyExA(HKEY_LOCAL_MACHINE, sub, 0, NULL, 0, KEY_WRITE, NULL, &k, &disp);
    if (r == 0) {
        r = RegSetValueExA(k, name, 0, REG_DWORD, (BYTE *)&v, 4);
        RegCloseKey(k);
    }
    Put("  HKLM\\"); Put(sub); Put(" "); Put(name); Put(" "); PutU(v); Put(": "); PutU((DWORD)r); Put("\r\n");
    return r != 0;
}

static int CmdSvc(const char *op, const char *name, const char *path)
{
    SC_HANDLE m, s = NULL;
    SERVICE_STATUS st;
    BOOL r = FALSE;

    m = OpenSCManagerA(NULL, NULL, SC_MANAGER_ALL_ACCESS);
    if (m == NULL) { Line("OpenSCManager", FALSE); return 1; }
    if (Eq(op, "install")) {
        s = CreateServiceA(m, name, name, SERVICE_ALL_ACCESS, SERVICE_KERNEL_DRIVER,
                           SERVICE_DEMAND_START, SERVICE_ERROR_IGNORE, path, NULL, NULL, NULL, NULL, NULL);
        r = s != NULL;
    } else {
        s = OpenServiceA(m, name, SERVICE_ALL_ACCESS);
        if (s != NULL) {
            if (Eq(op, "start")) r = StartServiceA(s, 0, NULL);
            else if (Eq(op, "stop")) r = ControlService(s, SERVICE_CONTROL_STOP, &st);
            else if (Eq(op, "delete")) r = DeleteService(s);
        }
    }
    Put("SVC "); Put(op); Put(" "); Put(name);
    Line("", r);
    if (s) CloseServiceHandle(s);
    CloseServiceHandle(m);
    return !r;
}

/* ---- entry ---------------------------------------------------------------- */

void __cdecl mainCRTStartup(void)
{
    int rc = 2;
    g_Out = GetStdHandle(STD_OUTPUT_HANDLE);
    Split(GetCommandLineA());
    if (g_Argc >= 4 && Eq(g_Argv[1], "open")) rc = CmdOpen(g_Argv[2], Num(g_Argv[3]));
    else if (g_Argc >= 4 && Eq(g_Argv[1], "held")) rc = CmdHeld(g_Argv[2], g_Argv[3]);
    else if (g_Argc >= 4 && Eq(g_Argv[1], "mode")) rc = CmdMode(g_Argv[2], Num(g_Argv[3]));
    else if (g_Argc >= 3 && Eq(g_Argv[1], "cmr")) rc = CmRemove(g_Argv[2]) != 0;
    else if (g_Argc >= 2 && Eq(g_Argv[1], "cmenum")) rc = CmEnum() != 0;
    else if (g_Argc >= 4 && Eq(g_Argv[1], "svc")) rc = CmdSvc(g_Argv[2], g_Argv[3], g_Argc >= 5 ? g_Argv[4] : "");
    else if (g_Argc >= 5 && Eq(g_Argv[1], "regdw")) rc = CmdRegDw(g_Argv[2], g_Argv[3], Num(g_Argv[4]));
    else Put("usage: rdcuvpt open NAME N | held NAME DEVID | mode DEVID N | cmr DEVID | cmenum |"
             " svc install|start|stop|delete NAME [PATH] | regdw SUBKEY NAME VALUE\r\n");
    ExitProcess((UINT)rc);
}
