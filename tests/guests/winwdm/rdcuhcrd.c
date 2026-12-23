/*
 * rdcuhcrd.c - the HID class stand-in's status reader of the class guest
 * rig (tests/guests/winwdm/README.md; roadmap task 6.6-R, design record
 * 0023, section 13). Test code only. A Win32 console program for Windows
 * NT 3.51 and 4.0 and Windows 95, built with MSVC 6.0 with no C run time
 * (build-rdcuhcrd.cmd). Every line it writes goes to its standard output,
 * which the guest's RUN.CMD or the Windows 95 case's HSRUN.BAT sends to
 * COM1; each line starts "HS ".
 *
 *   rdcuhcrd [SECONDS]
 *
 * The stand-in's status device opened as \\.\RdcuHidClass, else through
 * rdc-winwdm's gateway (\\.\WDMKIT, WK_GATE_VERSION then WK_GATE_OPEN with
 * the name RdcuHidClass: its docs/using/vmm-gateway.md), tried once a
 * second for at most SECONDS seconds (0, the default: once). Then:
 *
 *   HS open direct|gate after=N   which way it opened, after N seconds
 *   HS absent E                   neither opened: the last error (the
 *                                 gateway's on Windows 95, the link's on
 *                                 NT), after "HS tried direct E1 gate E2"
 *   HS answer OK ERROR BYTES      RDCUHC_IOCTL_STATUS with an output of 600
 *                                 bytes, every byte written first
 *   HS Size N, HS Version N, HS Flags XXXXXXXX, HS AppliedMs N,
 *   HS StoredMs N, HS DefaultMs N, HS MinMs N, HS MaxMs N, HS PathBytes N,
 *   HS Path TEXT                  each field that the record's Size and the
 *                                 bytes answered both reach past (rdcuhcsr.h);
 *                                 the path's characters as ASCII, any other
 *                                 as '?'
 *   HS other OK ERROR             the control code plus 4, which the
 *                                 stand-in must refuse
 *   HS short OK ERROR             the status request with a 7-byte output,
 *                                 which it must refuse too
 *   HS END
 *
 * The exit code: 0 the device opened and every request was sent (whether
 * the answers pass is the rig's), 1 the device did not open.
 *
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "../../../src/basic/standin/hidclass/rdcuhcsr.h"

/* rdc-winwdm's src/include/wk_gate.h, the three codes used here */
#define GATE_VERSION    0x83372800UL
#define GATE_OPEN       0x83372804UL
#define GATE_CLOSE      0x83372808UL

#define OUT_BYTES       600

/* the record's layout as rdcuhcsr.h states it: 556 bytes, the path at 36 */
typedef char HsSizeCheck[sizeof(RDCUHC_STATUS) == 556 ? 1 : -1];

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

static void Field(const char *name, DWORD v)
{
    Put("HS ");
    Put(name);
    Put(" ");
    PutU(v);
    Put("\r\n");
}

/* ---- the command line --------------------------------------------------- */

static int g_Argc;
static char *g_Argv[4];
static char g_Line[512];                /* a copy of the command line: Split writes into it, never into the system's */

static void Split(char *p)
{
    int quoted;
    while (*p && g_Argc < 4) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        quoted = *p == '"';
        if (quoted) p++;
        g_Argv[g_Argc++] = p;
        while (*p && (quoted ? *p != '"' : (*p != ' ' && *p != '\t'))) p++;
        if (*p) *p++ = 0;
    }
}

static DWORD Number(const char *s)
{
    DWORD v = 0;
    while (*s >= '0' && *s <= '9') v = v * 10 + (DWORD)(*s++ - '0');
    return v;
}

/* ---- the requests --------------------------------------------------------- */

static BYTE g_Buf[OUT_BYTES];

/* Every byte of the output written before the request: Windows 95's gateway
   refuses an output page the program has not written (vmm-gateway.md). */
static BOOL Ioctl(HANDLE h, DWORD code, LPVOID in, DWORD inN, LPVOID out, DWORD outN, DWORD *got)
{
    volatile BYTE *p = (volatile BYTE *)out;
    DWORD i;
    for (i = 0; p != NULL && i < outN; i++) p[i] = 0xEE;
    *(volatile DWORD *)got = 0;
    return DeviceIoControl(h, code, in, inN, out, outN, got, NULL);
}

static HANDLE OpenGate(DWORD *err)
{
    static const char name[] = RDCUHC_ST_NAME;
    BYTE req[4 + sizeof(name)];
    DWORD info[4];
    DWORD got, i;
    HANDLE g = CreateFileA("\\\\.\\WDMKIT", 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (g == INVALID_HANDLE_VALUE) {
        *err = GetLastError();
        return g;
    }
    if (!Ioctl(g, GATE_VERSION, NULL, 0, info, sizeof(info), &got)) {
        *err = GetLastError();
        CloseHandle(g);
        return INVALID_HANDLE_VALUE;
    }
    /* WK_GATE_OPEN_REQUEST: the access (none), then the name and its NUL */
    for (i = 0; i < 4; i++) req[i] = 0;
    for (i = 0; i < sizeof(name); i++) req[4 + i] = (BYTE)name[i];
    if (!Ioctl(g, GATE_OPEN, req, sizeof(req), NULL, 0, &got)) {
        *err = GetLastError();
        CloseHandle(g);
        return INVALID_HANDLE_VALUE;
    }
    return g;
}

static void Answer(HANDLE h)
{
    RDCUHC_STATUS r;
    BYTE *b = (BYTE *)&r;
    DWORD got, err, i, have, n;
    BOOL ok = Ioctl(h, RDCUHC_IOCTL_STATUS, NULL, 0, g_Buf, OUT_BYTES, &got);
    err = ok ? 0 : GetLastError();
    Put("HS answer ");
    PutU(ok ? 1 : 0);
    Put(" ");
    PutU(err);
    Put(" ");
    PutU(got);
    Put("\r\n");
    if (!ok || got < RDCUHC_ST_HEAD) return;
    for (i = 0; i < sizeof(r); i++) b[i] = 0;
    for (i = 0; i < got && i < sizeof(r); i++) b[i] = g_Buf[i];
    /* a field is there when the record's Size and the bytes answered both reach past it */
    have = got < r.Size ? got : r.Size;
    Field("Size", r.Size);
    Field("Version", r.Version);
    if (r.Version < 1) return;
    if (have >= 12) { Put("HS Flags "); PutX(r.Flags); Put("\r\n"); }
    if (have >= 16) Field("AppliedMs", r.AppliedMs);
    if (have >= 20) Field("StoredMs", r.StoredMs);
    if (have >= 24) Field("DefaultMs", r.DefaultMs);
    if (have >= 28) Field("MinMs", r.MinMs);
    if (have >= 32) Field("MaxMs", r.MaxMs);
    if (have >= 36) Field("PathBytes", r.PathBytes);
    if (have <= 36) return;
    n = (have - 36) / 2;
    if (n > RDCUHC_ST_PATH_CHARS) n = RDCUHC_ST_PATH_CHARS;
    Put("HS Path ");
    for (i = 0; i < n && r.Path[i] != 0; i++) {
        char c[2];
        c[0] = (char)(r.Path[i] >= 0x20 && r.Path[i] < 0x7F ? r.Path[i] : '?');
        c[1] = 0;
        Put(c);
    }
    Put("\r\n");
}

static void Refusal(HANDLE h, const char *what, DWORD code, DWORD outN)
{
    DWORD got, err;
    BOOL ok = Ioctl(h, code, NULL, 0, g_Buf, outN, &got);
    err = ok ? 0 : GetLastError();      /* before any WriteFile */
    Put("HS ");
    Put(what);
    Put(" ");
    PutU(ok ? 1 : 0);
    Put(" ");
    PutU(err);
    Put("\r\n");
}

void __cdecl mainCRTStartup(void)
{
    DWORD seconds = 0, waited = 0, direct = 0, gate = 0, got;
    HANDLE h = INVALID_HANDLE_VALUE;
    int viaGate = 0;
    g_Out = GetStdHandle(STD_OUTPUT_HANDLE);
    {
        const char *c = GetCommandLineA();
        DWORD i;
        for (i = 0; c[i] && i < sizeof(g_Line) - 1; i++) g_Line[i] = c[i];
        g_Line[i] = 0;
    }
    Split(g_Line);
    if (g_Argc >= 2) seconds = Number(g_Argv[1]);
    for (;;) {
        h = CreateFileA("\\\\.\\" RDCUHC_ST_NAME, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
                        0, NULL);
        if (h != INVALID_HANDLE_VALUE) break;
        direct = GetLastError();
        h = OpenGate(&gate);
        if (h != INVALID_HANDLE_VALUE) {
            viaGate = 1;
            break;
        }
        if (waited >= seconds) break;
        Sleep(1000);
        waited++;
    }
    if (h == INVALID_HANDLE_VALUE) {
        Put("HS tried direct ");
        PutU(direct);
        Put(" gate ");
        PutU(gate);
        Put("\r\n");
        Put("HS absent ");
        PutU((GetVersion() & 0x80000000UL) ? gate : direct);
        Put("\r\nHS END\r\n");
        ExitProcess(1);
    }
    Put(viaGate ? "HS open gate after=" : "HS open direct after=");
    PutU(waited);
    Put("\r\n");
    Answer(h);
    Refusal(h, "other", RDCUHC_IOCTL_STATUS + 4, OUT_BYTES);
    Refusal(h, "short", RDCUHC_IOCTL_STATUS, 7);
    if (viaGate) Ioctl(h, GATE_CLOSE, NULL, 0, NULL, 0, &got);
    CloseHandle(h);
    Put("HS END\r\n");
    ExitProcess(0);
}
