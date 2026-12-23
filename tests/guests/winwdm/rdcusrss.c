/*
 * rdcusrss.c - the serial session program of the class guest rig
 * (tests/guests/winwdm/README.md). Test code only. A Win32 console program
 * for Windows NT 3.51 and 4.0 and Windows 95, built with MSVC 6.0 with no C
 * run time (build-rdcusrss.cmd). Every line it writes goes to its standard
 * output, which the guest's RUN.CMD sends to COM1, or with -o NAME to the
 * port or file NAME, opened for each command (the Windows 95 case: no
 * MS-DOS box touches COM1 there); each line starts "SR ".
 *
 *   rdcusrss [-o NAME] COMMAND ...
 *
 *   rdcusrss sess NAME   the port opened by name; at 9600 8N1 and then at
 *                        115200 8N1, 4,096 bytes written in 64 blocks of 64
 *                        and each block read back (the far end echoes), the
 *                        sums of both sides printed; DTR and RTS raised and
 *                        dropped, the modem status read after each; a read
 *                        of 16 bytes with a total timeout of 2,000 ms and
 *                        nothing sent; closed; the SERIALCOMM values listed
 *   rdcusrss gone NAME   the port opened, a read with no timeout begun
 *                        ("SR GONE-WAIT": the rig then takes the adapter
 *                        away); the read's end, whether the name still has
 *                        a link, the SERIALCOMM values, the close; then the
 *                        port opened again once a second for at most 120 s
 *                        (the rig plugs the adapter again), its link and the
 *                        SERIALCOMM values once it opens; before that,
 *                        "SR GONE-REFUSED error=E" with the last failed
 *                        open's error, where one failed
 *   rdcusrss wait NAME S the port opened once a second for at most S
 *                        seconds, then closed ("SR WAIT NAME ok=1
 *                        after=N"): on Windows 95 the port is added when
 *                        the adapter starts, which may come after the
 *                        shell has started this program
 *   rdcusrss ports PHASE [FILE]   read the Ports child and its class and map;
 *                                optionally write its selected COM name
 *   rdcusrss note TEXT   "SR TEXT", the rig's mark
 *
 * A port is opened as \\.\NAME on Windows NT and as NAME on Windows 95,
 * where \\.\NAME opens a virtual device of that name.
 *
 * The exit code: 0 every step of the command ran (whether its result is a
 * pass is the rig's), 1 a step could not run, 2 a usage error.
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

static void Kv(const char *key, DWORD v)
{
    Put(" ");
    Put(key);
    Put("=");
    PutU(v);
}

static void Kx(const char *key, DWORD v)
{
    Put(" ");
    Put(key);
    Put("=");
    PutX(v);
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

static void Zero(void *p, DWORD n)
{
    BYTE *b = (BYTE *)p;
    while (n--) *b++ = 0;
}

/* ---- the port ------------------------------------------------------------- */

static char g_Path[64];

/* \\.\NAME, which Windows NT takes for COM1 to COM9 and beyond; NAME itself
   on Windows 95 (the high bit of GetVersion), where \\.\ names a virtual
   device. */
static const char *PortPath(const char *name)
{
    int i = 0, j = 0;
    const char *pre = (GetVersion() & 0x80000000UL) ? "" : "\\\\.\\";
    while (pre[j]) g_Path[i++] = pre[j++];
    j = 0;
    while (name[j] && i < (int)sizeof(g_Path) - 1) g_Path[i++] = name[j++];
    g_Path[i] = 0;
    return g_Path;
}

static HANDLE Open(const char *name)
{
    return CreateFileA(PortPath(name), GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
}

static BOOL Rate(HANDLE h, DWORD baud)
{
    DCB d;
    Zero(&d, sizeof(d));
    d.DCBlength = sizeof(d);
    if (!GetCommState(h, &d)) return FALSE;
    d.BaudRate = baud;
    d.ByteSize = 8;
    d.Parity = NOPARITY;
    d.StopBits = ONESTOPBIT;
    d.fBinary = TRUE;
    d.fParity = FALSE;
    d.fOutxCtsFlow = FALSE;
    d.fOutxDsrFlow = FALSE;
    d.fDtrControl = DTR_CONTROL_ENABLE;
    d.fDsrSensitivity = FALSE;
    d.fOutX = FALSE;
    d.fInX = FALSE;
    d.fNull = FALSE;
    d.fRtsControl = RTS_CONTROL_ENABLE;
    d.fAbortOnError = FALSE;
    return SetCommState(h, &d);
}

static BOOL Timeouts(HANDLE h, DWORD readTotal)
{
    COMMTIMEOUTS t;
    Zero(&t, sizeof(t));
    t.ReadTotalTimeoutConstant = readTotal;
    t.WriteTotalTimeoutConstant = 10000;
    return SetCommTimeouts(h, &t);
}

/* The 4,096 bytes of a rate: block b, byte i. */
static BYTE Pattern(DWORD seed, DWORD b, DWORD i)
{
    return (BYTE)((b * 67 + i * 13 + seed) & 0xFF);
}

static BYTE g_Block[64];
static BYTE g_Back[64];

static BOOL OvlRead(HANDLE h, OVERLAPPED *ov, BOOL empty)
{
    DWORD got = 0, error, i;
    BOOL ret, pending;
    ResetEvent(ov->hEvent);
    ret = ReadFile(h, g_Back, sizeof(g_Back), &got, ov);
    error = ret ? 0 : GetLastError();
    pending = error == ERROR_IO_PENDING;
    Put(empty ? "SR OVL empty" : "SR OVL read");
    Kv("ret", ret != FALSE);
    Kv("error", error);
    Kv("got", got);
    if (!empty) Kv("pending", pending != FALSE);
    Put("\r\n");
    if (pending) {
        got = 0;
        ret = GetOverlappedResult(h, ov, &got, TRUE);
        error = ret ? 0 : GetLastError();
    }
    if (pending && !empty) {
        Put("SR OVL after");
        Kv("got", got);
        Put("\r\n");
    }
    if (pending && !ret) {
        Put("SR OVL completion");
        Kv("error", error);
        Put("\r\n");
    }
    if (empty)
        return ret && got == 0;
    if (ret && got == sizeof(g_Back)) {
        for (i = 0; i < sizeof(g_Back) && g_Back[i] == g_Block[i]; i++) {
        }
        ret = i == sizeof(g_Back);
    } else {
        ret = FALSE;
    }
    Put(ret ? "SR OVL payload match=1\r\n" : "SR OVL payload match=0\r\n");
    return ret;
}

static int CmdOvl(const char *name)
{
    HANDLE h, event;
    OVERLAPPED ov;
    COMMTIMEOUTS t;
    DWORD i, wrote = 0, error;
    BOOL ok = FALSE;

    h = CreateFileA(PortPath(name), GENERIC_READ | GENERIC_WRITE, 0, NULL,
                    OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        error = GetLastError();
    } else {
        event = CreateEventA(NULL, TRUE, FALSE, NULL);
        if (event) {
            Zero(&ov, sizeof(ov));
            ov.hEvent = event;
            Zero(&t, sizeof(t));
            t.ReadIntervalTimeout = MAXDWORD;
            t.WriteTotalTimeoutConstant = 10000;
            ok = Rate(h, 115200) && SetCommTimeouts(h, &t) &&
                 PurgeComm(h, PURGE_RXCLEAR | PURGE_TXCLEAR);
            if (ok) {
                for (i = 0; i < sizeof(g_Block); i++) g_Block[i] = Pattern(0x5A, 0, i);
                ok = WriteFile(h, g_Block, sizeof(g_Block), &wrote, &ov);
                if (!ok && GetLastError() == ERROR_IO_PENDING)
                    ok = GetOverlappedResult(h, &ov, &wrote, TRUE);
            }
        }
        error = ok ? 0 : GetLastError();
        if (ok && wrote == sizeof(g_Block)) {
            Sleep(300);
            ok = OvlRead(h, &ov, FALSE);
            if (!OvlRead(h, &ov, TRUE)) ok = FALSE;
            if (!OvlRead(h, &ov, TRUE)) ok = FALSE;
        }
        if (event) CloseHandle(event);
        CloseHandle(h);
    }
    if (error || wrote != sizeof(g_Block)) {
        Put("SR OVL setup");
        Kv("error", error);
        Kv("wrote", wrote);
        Put("\r\n");
        return 1;
    }
    return ok ? 0 : 1;
}

static BYTE g_Burst[128];
static BYTE g_Reply[128];

static int AcmTransfer(HANDLE h, DWORD baud, DWORD bytes, DWORD block)
{
    DWORD start, sent = 0, got = 0, sumSent = 0, sumGot = 0, bad = 0;
    DWORD i, wrote, read, end, ms;
    BOOL ok = Rate(h, baud) && Timeouts(h, 500) &&
              PurgeComm(h, PURGE_RXCLEAR | PURGE_TXCLEAR);

    start = GetTickCount();
    while (ok && sent < bytes) {
        for (i = 0; i < block; i++) g_Burst[i] = Pattern(0xA5, sent / block, i);
        ok = WriteFile(h, g_Burst, block, &wrote, NULL);
        if (!ok) break;
        sent += wrote;
        for (i = 0; i < wrote; i++) sumSent += g_Burst[i];
        end = 0;
        while (end < wrote &&
               ReadFile(h, g_Reply + end, wrote - end, &read, NULL) && read != 0)
            end += read;
        for (i = 0; i < end; i++) {
            sumGot += g_Reply[i];
            if (g_Reply[i] != g_Burst[i]) bad++;
        }
        got += end;
        ok = wrote == block && end == block;
    }
    ms = GetTickCount() - start;
    Put(bytes == block ? "SR BURST" : "SR STREAM");
    Kv("baud", baud);
    Kv("bytes", bytes);
    Kv("block", block);
    Kv("sent", sent);
    Kv("got", got);
    Kx("sumsent", sumSent);
    Kx("sumgot", sumGot);
    Kv("bad", bad);
    Kv("ms", ms);
    if (bytes != block) Kv("bps", got * 1000 / (ms ? ms : 1));
    ok = ok && sent == bytes && got == bytes && bad == 0;
    Put(ok ? " ok\r\n" : " BAD\r\n");
    return ok ? 0 : 1;
}

/* Read the port name assigned to the single VCOMM child. */
static BOOL VcommPort(char *name, DWORD capacity)
{
    HKEY ports, child;
    char instance[128];
    DWORD type, size = capacity;
    BOOL ok = FALSE;

    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "Enum\\RDCUSER\\PORT", 0, KEY_READ, &ports) != ERROR_SUCCESS)
        return FALSE;
    if (RegEnumKeyA(ports, 0, instance, sizeof(instance)) == ERROR_SUCCESS &&
        RegOpenKeyExA(ports, instance, 0, KEY_READ, &child) == ERROR_SUCCESS) {
        ok = RegQueryValueExA(child, "PortName", NULL, &type, (BYTE *)name, &size) == ERROR_SUCCESS &&
             type == REG_SZ && size >= 5 && size <= capacity && name[size - 1] == 0 &&
             name[0] == 'C' && name[1] == 'O' && name[2] == 'M';
        RegCloseKey(child);
    }
    if (ok)
        ok = RegEnumKeyA(ports, 1, instance, sizeof(instance)) == ERROR_NO_MORE_ITEMS;
    RegCloseKey(ports);
    return ok;
}

static int Echo(HANDLE h, DWORD baud, DWORD seed)
{
    DWORD b, i, w, r, got, sent = 0, back = 0, sumSent = 0, sumBack = 0, bad = 0, firstBad = 0xFFFFFFFF;
    DWORD t0;
    BOOL ok = Rate(h, baud) && Timeouts(h, 3000);
    DWORD e = ok ? 0 : GetLastError();      /* taken before any output, which calls WriteFile */
    Put("SR RATE");
    Kv("baud", baud);
    Put(ok ? " set=1\r\n" : " set=0");
    if (!ok) {
        Kv("error", e);
        Put("\r\n");
        return 1;
    }
    PurgeComm(h, PURGE_RXCLEAR | PURGE_TXCLEAR);
    t0 = GetTickCount();
    for (b = 0; b < 64; b++) {
        for (i = 0; i < 64; i++) g_Block[i] = Pattern(seed, b, i);
        if (!WriteFile(h, g_Block, 64, &w, NULL)) {
            e = GetLastError();
            Put("SR WRITE-ERROR");
            Kv("block", b);
            Kv("error", e);
            Put("\r\n");
            break;
        }
        sent += w;
        for (i = 0; i < w; i++) sumSent += g_Block[i];
        got = 0;
        while (got < w) {
            if (!ReadFile(h, g_Back + got, w - got, &r, NULL)) {
                e = GetLastError();
                Put("SR READ-ERROR");
                Kv("block", b);
                Kv("error", e);
                Put("\r\n");
                break;
            }
            if (r == 0) break;
            got += r;
        }
        for (i = 0; i < got; i++) {
            sumBack += g_Back[i];
            if (g_Back[i] != g_Block[i]) {
                if (firstBad == 0xFFFFFFFF) firstBad = b * 64 + i;
                bad++;
            }
        }
        back += got;
        if (got < w) break;
    }
    Put("SR ECHO");
    Kv("baud", baud);
    Kv("sent", sent);
    Kv("got", back);
    Kx("sumsent", sumSent);
    Kx("sumgot", sumBack);
    Kv("bad", bad);
    Kv("ms", GetTickCount() - t0);
    Put(sent == 4096 && back == 4096 && bad == 0 && sumSent == sumBack ? " ok\r\n" : " BAD\r\n");
    return 0;
}

static void Modem(HANDLE h, const char *what)
{
    DWORD m = 0;
    BOOL ok = GetCommModemStatus(h, &m);
    Put("SR MODEM after=");
    Put(what);
    Kv("read", ok ? 1 : 0);
    Kx("status", m);
    Kv("cts", (m & MS_CTS_ON) ? 1 : 0);
    Kv("dsr", (m & MS_DSR_ON) ? 1 : 0);
    Kv("ring", (m & MS_RING_ON) ? 1 : 0);
    Kv("dcd", (m & MS_RLSD_ON) ? 1 : 0);
    Put("\r\n");
}

static void Lines(HANDLE h, DWORD f, const char *what)
{
    BOOL ok = EscapeCommFunction(h, f);
    DWORD e = ok ? 0 : GetLastError();
    Put("SR ESCAPE ");
    Put(what);
    Kv("ok", ok ? 1 : 0);
    if (!ok) Kv("error", e);
    Put("\r\n");
    Sleep(300);
    Modem(h, what);
}

/* Send the actual COM name and phase through this port and drain the echo. */
static BOOL PortToken(const char *phase, const char *name)
{
    static const char prefix[] = "!RDC-SR:";
    static char token[64], back[64];
    DWORD i, n = 0, sent, received, got = 0;
    HANDLE h;
    BOOL ok;

    for (i = 0; prefix[i]; i++) token[n++] = prefix[i];
    for (i = 0; phase[i]; i++) token[n++] = phase[i];
    token[n++] = ':';
    for (i = 0; name[i] && n < sizeof(token) - 1; i++) token[n++] = name[i];
    if (name[i]) return FALSE;
    token[n++] = '!';
    h = Open(name);
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    ok = Rate(h, 9600) && Timeouts(h, 3000) &&
         PurgeComm(h, PURGE_RXCLEAR | PURGE_TXCLEAR) &&
         WriteFile(h, token, n, &sent, NULL) && sent == n;
    while (ok && got < n) {
        ok = ReadFile(h, back + got, n - got, &received, NULL) && received != 0;
        if (ok) got += received;
    }
    CloseHandle(h);
    for (i = 0; ok && i < n; i++) ok = token[i] == back[i];
    return ok;
}

static int SerialComm(const char *tag, int report)
{
    HKEY k;
    static const char prefix[] = "\\Device\\RdcuSerial";
    DWORD i, nl, dl, type;
    LONG status;
    unsigned j;
    int ports = 0;
    BOOL tokens = TRUE;
    static char name[128], data[128];
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "HARDWARE\\DEVICEMAP\\SERIALCOMM", 0, KEY_READ, &k) != ERROR_SUCCESS) {
        if (report) {
            Put("SR ");
            Put(tag);
            Put(" no key\r\n");
        }
        return -1;
    }
    for (i = 0;; i++) {
        nl = sizeof(name);
        dl = sizeof(data) - 1;
        status = RegEnumValueA(k, i, name, &nl, NULL, &type, (BYTE *)data, &dl);
        if (status != ERROR_SUCCESS) break;
        data[dl] = 0;
        for (j = 0; prefix[j] && prefix[j] == name[j]; j++) {}
        if (!prefix[j] && type == REG_SZ) {
            ports++;
            if (report == 2 && !PortToken(tag + 5, data)) tokens = FALSE;
        }
        if (report) {
            Put("SR ");
            Put(tag);
            Put(" ");
            Put(name);
            Put("=");
            Put(type == REG_SZ ? data : "(not a string)");
            Put("\r\n");
        }
    }
    if (report && status == ERROR_NO_MORE_ITEMS) {
        Put("SR ");
        Put(tag);
        Kv("values", i);
        Put("\r\n");
    }
    RegCloseKey(k);
    return status == ERROR_NO_MORE_ITEMS && tokens ? ports : -1;
}

typedef DWORD (WINAPI *QDD)(LPCSTR, LPSTR, DWORD);

static void Link(const char *name, const char *tag)
{
    static char target[256];
    /* found at run time: an import of it would stop the program loading on
       a system whose KERNEL32.DLL lacks it */
    QDD q = (QDD)GetProcAddress(GetModuleHandleA("KERNEL32.DLL"), "QueryDosDeviceA");
    DWORD n = q != NULL ? q(name, target, sizeof(target)) : 0;
    DWORD e = n ? 0 : (q != NULL ? GetLastError() : ERROR_CALL_NOT_IMPLEMENTED);
    Put("SR ");
    Put(tag);
    Put(" ");
    Put(name);
    if (n) {
        Put(" present ");
        Put(target);
    } else {
        Put(" absent");
        Kv("error", e);
    }
    Put("\r\n");
}

static int CmdSess(const char *name)
{
    HANDLE h;
    DWORD t0, r = 0, e;
    BOOL ok;
    static BYTE buf[16];
    int rc = 0;
    Link(name, "LINK");
    h = Open(name);
    e = h == INVALID_HANDLE_VALUE ? GetLastError() : 0;
    Put("SR OPEN ");
    Put(name);
    if (h == INVALID_HANDLE_VALUE) {
        Kv("ok", 0);
        Kv("error", e);
        Put("\r\n");
        SerialComm("SERIALCOMM", 1);
        return 1;
    }
    Kv("ok", 1);
    Put("\r\n");
    rc |= Echo(h, 9600, 0x11);
    rc |= Echo(h, 115200, 0x5A);
    Modem(h, "open");
    Lines(h, SETDTR, "setdtr");
    Lines(h, SETRTS, "setrts");
    Lines(h, CLRDTR, "clrdtr");
    Lines(h, CLRRTS, "clrrts");
    Lines(h, SETDTR, "setdtr2");
    Lines(h, SETRTS, "setrts2");
    PurgeComm(h, PURGE_RXCLEAR | PURGE_TXCLEAR);
    ok = Timeouts(h, 2000);
    Put("SR TIMEOUT-SET");
    Kv("ok", ok ? 1 : 0);
    Put("\r\n");
    t0 = GetTickCount();
    ok = ReadFile(h, buf, sizeof(buf), &r, NULL);
    e = ok ? 0 : GetLastError();
    Put("SR TIMEOUT");
    Kv("ok", ok ? 1 : 0);
    if (!ok) Kv("error", e);
    Kv("got", r);
    Kv("ms", GetTickCount() - t0);
    Put("\r\n");
    ok = CloseHandle(h);
    Put("SR CLOSE");
    Kv("ok", ok ? 1 : 0);
    Put("\r\n");
    SerialComm("SERIALCOMM", 1);
    Put("SR SESS-END\r\n");
    return rc;
}

static int CmdGone(const char *name)
{
    HANDLE h;
    DWORD r = 0, s, t0, e;
    BOOL ok;
    static BYTE buf[1];
    h = Open(name);
    e = h == INVALID_HANDLE_VALUE ? GetLastError() : 0;
    Put("SR GONE-OPEN ");
    Put(name);
    if (h == INVALID_HANDLE_VALUE) {
        Kv("ok", 0);
        Kv("error", e);
        Put("\r\n");
        return 1;
    }
    Kv("ok", 1);
    Put("\r\n");
    Rate(h, 9600);
    Timeouts(h, 0);         /* every field 0: a read waits for its bytes */
    PurgeComm(h, PURGE_RXCLEAR | PURGE_TXCLEAR);
    Put("SR GONE-WAIT\r\n");
    t0 = GetTickCount();
    ok = ReadFile(h, buf, 1, &r, NULL);
    e = ok ? 0 : GetLastError();
    Put("SR GONE-READ");
    Kv("ok", ok ? 1 : 0);
    Kv("error", e);
    Kv("got", r);
    Kv("ms", GetTickCount() - t0);
    Put("\r\n");
    Link(name, "GONE-LINK");
    SerialComm("GONE-SERIALCOMM", 1);
    ok = CloseHandle(h);
    Put("SR GONE-CLOSE");
    Kv("ok", ok ? 1 : 0);
    Put("\r\n");
    Put("SR GONE-REOPEN-WAIT\r\n");
    e = 0;
    for (s = 0; s < 120; s++) {
        h = Open(name);
        if (h != INVALID_HANDLE_VALUE) break;
        e = GetLastError();
        Sleep(1000);
    }
    if (s > 0) {
        Put("SR GONE-REFUSED");
        Kv("error", e);
        Put("\r\n");
    }
    Put("SR GONE-REOPEN");
    if (h == INVALID_HANDLE_VALUE) {
        Kv("ok", 0);
        Kv("error", e);
        Put("\r\n");
        return 0;
    }
    Kv("ok", 1);
    Kv("after", s);
    Put("\r\n");
    Link(name, "REOPEN-LINK");
    SerialComm("REOPEN-SERIALCOMM", 1);
    ok = CloseHandle(h);
    Put("SR REOPEN-CLOSE");
    Kv("ok", ok ? 1 : 0);
    Put("\r\n");
    Put("SR GONE-END\r\n");
    return 0;
}

static DWORD Number(const char *p)
{
    DWORD v = 0;
    while (*p >= '0' && *p <= '9') v = v * 10 + (DWORD)(*p++ - '0');
    return v;
}

static int CmdSnapshot(const char *phase, int want)
{
    static char tag[32];
    unsigned i;
    for (i = 0; phase[i] && i < sizeof(tag) - 6; i++) tag[i + 5] = phase[i];
    if (phase[i]) return 1;
    tag[0] = 'S'; tag[1] = 'N'; tag[2] = 'A'; tag[3] = 'P'; tag[4] = ' ';
    tag[i + 5] = 0;
    for (i = 0; i < 90; i++) {
        if (SerialComm(tag, 0) == want) {
            if (SerialComm(tag, 2) != want) return 1;
            Put("SR ");
            Put(tag);
            Put(" ready\r\n");
            return 0;
        }
        Sleep(1000);
    }
    Put("SR ");
    Put(tag);
    Put(" timeout\r\n");
    return 1;
}

static int CmdWait(const char *name, DWORD most)
{
    HANDLE h = INVALID_HANDLE_VALUE;
    DWORD s, e = 0;
    for (s = 0; s < most; s++) {
        h = Open(name);
        if (h != INVALID_HANDLE_VALUE) break;
        e = GetLastError();
        Sleep(1000);
    }
    Put("SR WAIT ");
    Put(name);
    if (h == INVALID_HANDLE_VALUE) {
        Kv("ok", 0);
        Kv("error", e);
        Put("\r\n");
        return 1;
    }
    CloseHandle(h);
    Kv("ok", 1);
    Kv("after", s);
    Put("\r\n");
    return 0;
}

static int CmdAcm(DWORD seconds)
{
    DWORD s;
    char name[16];
    HANDLE h = INVALID_HANDLE_VALUE;
    int rc;

    for (s = 0; s < seconds; s++) {
        if (VcommPort(name, sizeof(name))) {
            h = Open(name);
            if (h != INVALID_HANDLE_VALUE) break;
        }
        Sleep(1000);
    }
    if (h == INVALID_HANDLE_VALUE) {
        Put("SR ACM no VCOMM port\r\n");
        return 1;
    }
    CloseHandle(h);
    Put("SR WAIT ");
    Put(name);
    Kv("ok", 1);
    Kv("after", s);
    Put("\r\n");
    rc = CmdSess(name);
    h = Open(name);
    if (h != INVALID_HANDLE_VALUE) {
        rc |= AcmTransfer(h, 115200, 64, 64);
        rc |= AcmTransfer(h, 115200, 128, 128);
        rc |= AcmTransfer(h, 115200, 65536, 64);
        rc |= AcmTransfer(h, MAXDWORD, 524288, 64);
        CloseHandle(h);
    } else rc = 1;
    return rc | CmdGone(name);
}

/* A registry snapshot of the installer-owned Ports child on Windows 9x. */
typedef DWORD (WINAPI *PORTLOCATE)(DWORD *, char *, DWORD);
typedef DWORD (WINAPI *PORTSTATUS)(DWORD *, DWORD *, DWORD, DWORD);

static const char PortsRoot[] = "System\\CurrentControlSet\\Services\\Class\\Ports";

static int PortValue(HKEY key, const char *name, char *data, DWORD capacity)
{
    DWORD type, size = capacity - 1, i;
    LONG rc = RegQueryValueExA(key, name, NULL, &type, (BYTE *)data, &size);

    Put("VALUE "); Put(name);
    if (rc) {
        Kv("rc", rc); Put("\r\n");
        data[0] = 0;
        return 0;
    }
    Kv("type", type); Put(" data=");
    data[size] = 0;
    if (type == REG_SZ) Put(data);
    else for (i = 0; i < size; i++) {
        unsigned byte = (BYTE)data[i];
        char hex[3];
        hex[0] = "0123456789ABCDEF"[byte >> 4];
        hex[1] = "0123456789ABCDEF"[byte & 15];
        hex[2] = 0;
        Put(hex);
    }
    Put("\r\n");
    return type == REG_SZ;
}

static void PortValues(HKEY key)
{
    char name[256], data[512];
    DWORD i, size;
    LONG rc;

    for (i = 0; ; i++) {
        size = sizeof(name);
        rc = RegEnumValueA(key, i, name, &size, NULL, NULL, NULL, NULL);
        if (rc == ERROR_NO_MORE_ITEMS) break;
        if (rc) { Put("ENUM-VALUE"); Kv("rc", rc); Put("\r\n"); break; }
        PortValue(key, name, data, sizeof(data));
    }
}

static int PortChild(HKEY key, const char *instance, PORTLOCATE locate, PORTSTATUS status, char *port)
{
    char id[280], path[340], data[256], driver[256];
    DWORD node, flags, problem, rc;
    HKEY software;
    const char *digit;
    int bound, isPorts, haveName;

    lstrcpyA(id, "RDCUSER\\PORT\\");
    lstrcatA(id, instance);
    Put("DEV "); Put(id); Put("\r\n");
    isPorts = PortValue(key, "Class", data, sizeof(data)) && !lstrcmpiA(data, "Ports");
    haveName = PortValue(key, "PortName", port, 32);
    PortValue(key, "FriendlyName", data, sizeof(data));
    PortValue(key, "Problem", data, sizeof(data));
    PortValue(key, "StatusFlags", data, sizeof(data));
    rc = locate ? locate(&node, id, 0) : ERROR_PROC_NOT_FOUND;
    Put("LOCATE"); Kv("rc", rc); Put("\r\n");
    if (!rc) {
        rc = status ? status(&flags, &problem, node, 0) : ERROR_PROC_NOT_FOUND;
        if (!rc) { Put("STATUS "); PutU(flags); Kv("problem", problem); Put("\r\n"); }
        else { Put("CM-STATUS"); Kv("rc", rc); Put("\r\n"); }
    }
    if (!PortValue(key, "Driver", driver, sizeof(driver)) ||
        lstrlenA(driver) < 7 || driver[5] != '\\') return 0;
    driver[5] = 0;
    if (lstrcmpiA(driver, "Ports")) return 0;
    lstrcpyA(path, PortsRoot);
    lstrcatA(path, "\\");
    lstrcatA(path, driver + 6);
    rc = RegOpenKeyA(HKEY_LOCAL_MACHINE, path, &software);
    Put("CLASS-OPEN"); Kv("rc", rc); Put("\r\n");
    if (rc) return 0;
    Put("CLASS-KEY "); Put(path); Put("\r\n");
    bound = PortValue(software, "DevLoader", data, sizeof(data)) && !lstrcmpiA(data, "*vcomm");
    bound = (PortValue(software, "PortDriver", data, sizeof(data)) && !lstrcmpiA(data, "rdcusrpd.vxd")) && bound;
    PortValue(software, "InfPath", data, sizeof(data));
    PortValue(software, "ProviderName", data, sizeof(data));
    if (!haveName) {
        haveName = PortValue(software, "PortName", port, 32);
    }
    RegCloseKey(software);
    if (!isPorts || !bound || !haveName || lstrlenA(port) < 4 || lstrlenA(port) > 6)
        return 0;
    for (digit = port + 3; *digit >= '0' && *digit <= '9'; digit++) {}
    return !*digit && (port[0] == 'C' || port[0] == 'c') &&
           (port[1] == 'O' || port[1] == 'o') && (port[2] == 'M' || port[2] == 'm') &&
           Number(port + 3) >= 3;
}

static int CmdPorts(const char *phase, const char *selection)
{
    HMODULE cfg = LoadLibraryA("CFGMGR32.DLL");
    PORTLOCATE locate = cfg ? (PORTLOCATE)GetProcAddress(cfg, "CM_Locate_DevNodeA") : NULL;
    PORTSTATUS status = cfg ? (PORTSTATUS)GetProcAddress(cfg, "CM_Get_DevNode_Status") : NULL;
    char instance[256], port[32], selected[32];
    DWORD i, written, length;
    unsigned matches = 0;
    HKEY root, key;
    LONG rc;
    HANDLE file;

    if (selection) DeleteFileA(selection);
    Put("SERPORTS "); Put(phase); Put(" BEGIN\r\n");
    rc = RegOpenKeyA(HKEY_LOCAL_MACHINE, "Enum\\RDCUSER\\PORT", &root);
    if (!rc) {
        for (i = 0; ; i++) {
            rc = RegEnumKeyA(root, i, instance, sizeof(instance));
            if (rc) break;
            rc = RegOpenKeyA(root, instance, &key);
            if (rc) break;
            if (PortChild(key, instance, locate, status, port)) {
                lstrcpyA(selected, port);
                matches++;
            }
            RegCloseKey(key);
        }
        RegCloseKey(root);
    }
    /* A missing branch represents an empty enumeration on a fresh system. */
    Put("ENUM"); Kv("rc", rc == ERROR_FILE_NOT_FOUND || rc == ERROR_NO_MORE_ITEMS ? 0 : rc); Put("\r\n");
    rc = RegOpenKeyA(HKEY_LOCAL_MACHINE, PortsRoot, &root);
    Put("PORTS-CLASS"); Kv("rc", rc); Put("\r\n");
    if (!rc) {
        PortValues(root);
        for (i = 0; !RegEnumKeyA(root, i, instance, sizeof(instance)); i++) {
            if (!RegOpenKeyA(root, instance, &key)) {
                Put("PORTS-KEY "); Put(instance); Put("\r\n");
                PortValues(key);
                RegCloseKey(key);
            }
        }
        RegCloseKey(root);
    }
    rc = RegOpenKeyA(HKEY_LOCAL_MACHINE, "HARDWARE\\DEVICEMAP\\SERIALCOMM", &root);
    Put("SERIALCOMM"); Kv("rc", rc); Put("\r\n");
    if (!rc) { PortValues(root); RegCloseKey(root); }
    Put("SERPORTS "); Put(phase); Put(" END\r\n");
    if (cfg) FreeLibrary(cfg);
    if (!selection || matches != 1) return 0;
    file = CreateFileA(selection, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return 1;
    lstrcpyA(instance, "@SET RP=");
    lstrcatA(instance, selected);
    lstrcatA(instance, "\r\n");
    length = lstrlenA(instance);
    rc = WriteFile(file, instance, length, &written, NULL) && written == length;
    CloseHandle(file);
    if (!rc) DeleteFileA(selection);
    return !rc;
}

void __cdecl mainCRTStartup(void)
{
    int rc = 2, a = 1;
    HANDLE std = GetStdHandle(STD_OUTPUT_HANDLE);
    g_Out = std;
    Split(GetCommandLineA());
    if (g_Argc >= 3 && Eq(g_Argv[1], "-o")) {
        HANDLE o = CreateFileA(g_Argv[2], GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        if (o != INVALID_HANDLE_VALUE) g_Out = o;
        a = 3;
    }
    if (g_Argc >= a + 2 && Eq(g_Argv[a], "sess")) rc = CmdSess(g_Argv[a + 1]);
    else if (g_Argc >= a + 2 && Eq(g_Argv[a], "ovl")) rc = CmdOvl(g_Argv[a + 1]);
    else if (g_Argc >= a + 2 && Eq(g_Argv[a], "acm")) rc = CmdAcm(Number(g_Argv[a + 1]));
    else if (g_Argc >= a + 2 && Eq(g_Argv[a], "gone")) rc = CmdGone(g_Argv[a + 1]);
    else if (g_Argc >= a + 3 && Eq(g_Argv[a], "snapshot")) rc = CmdSnapshot(g_Argv[a + 1], (int)Number(g_Argv[a + 2]));
    else if (g_Argc >= a + 3 && Eq(g_Argv[a], "wait")) rc = CmdWait(g_Argv[a + 1], Number(g_Argv[a + 2]));
    else if (g_Argc >= a + 2 && Eq(g_Argv[a], "ports"))
        rc = CmdPorts(g_Argv[a + 1], g_Argc >= a + 3 ? g_Argv[a + 2] : NULL);
    else if (g_Argc >= a + 2 && Eq(g_Argv[a], "note")) {
        Put("SR ");
        Put(g_Argv[a + 1]);
        Put("\r\n");
        rc = 0;
    } else Put("usage: rdcusrss [-o NAME] sess NAME | ovl NAME | acm SECONDS | gone NAME | wait NAME SECONDS | snapshot PHASE COUNT | ports PHASE [FILE] | note TEXT\r\n");
    if (g_Out != std) CloseHandle(g_Out);
    ExitProcess((UINT)rc);
}
