/* rdcubtin.c - install the NT boot storage case from a source folder.
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 * /usbsys as the second argument disables Atdisk for a USB system disk. No C run time.
 */
#include <windows.h>

static HANDLE logf;
static int fails;
static int usbsys;

static void say(const char *s)
{
    DWORD n;
    WriteFile(logf, s, lstrlenA(s), &n, NULL);
    WriteFile(logf, "\r\n", 2, &n, NULL);
}

static void sayst(const char *what, LONG st)
{
    char b[300];
    wsprintfA(b, "%s -> %ld", what, st);
    say(b);
    if (st != 0) fails++;
}

static HKEY key(const char *path)
{
    HKEY k = NULL;
    DWORD disp;
    LONG st = RegCreateKeyExA(HKEY_LOCAL_MACHINE, path, 0, "", REG_OPTION_NON_VOLATILE, KEY_ALL_ACCESS, NULL, &k, &disp);
    sayst(path, st);
    return st == 0 ? k : NULL;
}

static void dw(HKEY k, const char *name, DWORD v)
{
    if (k) sayst(name, RegSetValueExA(k, name, 0, REG_DWORD, (const BYTE *)&v, 4));
}

static void sz(HKEY k, const char *name, const char *v, DWORD type, DWORD len)
{
    if (k) sayst(name, RegSetValueExA(k, name, 0, type, (const BYTE *)v, len));
}

/* GetCommandLineA includes the program name; no C runtime parses argv. */
static int source_folder(char *out)
{
    const char *p = GetCommandLineA();
    UINT n = 0;
    int quoted;
    while (*p == ' ' || *p == '\t') p++;
    quoted = *p == '"';
    if (quoted) p++;
    while (*p && (quoted ? *p != '"' : (*p != ' ' && *p != '\t'))) p++;
    if (quoted && *p == '"') p++;
    while (*p == ' ' || *p == '\t') p++;
    if (!*p) {
        lstrcpyA(out, "A:\\");
        return 1;
    }
    quoted = *p == '"';
    if (quoted) p++;
    while (*p && (quoted ? *p != '"' : (*p != ' ' && *p != '\t'))) {
        if (n >= MAX_PATH - 2) return 0;
        out[n++] = *p++;
    }
    if (!n || (quoted && *p != '"')) return 0;
    if (quoted) p++;
    while (*p == ' ' || *p == '\t') p++;
    if (*p) {
        if (lstrcmpiA(p, "/usbsys") != 0) return 0;
        usbsys = 1;
    }
    if (out[n - 1] != '\\' && out[n - 1] != '/') out[n++] = '\\';
    out[n] = 0;
    return 1;
}

void __cdecl mainCRTStartup(void)
{
    char sys[MAX_PATH], source[MAX_PATH], from[MAX_PATH + 40], to[MAX_PATH + 40];
    UINT count;
    HKEY k;
    static const char hwid[] = "USB\\VID_46F4&PID_0001\0";
    const char *svc = "SYSTEM\\CurrentControlSet\\Services\\";
    char path[200];

    logf = CreateFileA("A:\\BOOTINST.TXT", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (logf == INVALID_HANDLE_VALUE) ExitProcess(1);
    count = GetSystemDirectoryA(sys, sizeof(sys));
    if (!count || count >= sizeof(sys) || !source_folder(source)) {
        say("BOOTINST FAILED");
        CloseHandle(logf);
        ExitProcess(1);
    }
    wsprintfA(from, "%sWDMHOST.SYS", source);
    wsprintfA(to, "%s\\drivers\\WDMHOST.SYS", sys);
    sayst(to, CopyFileA(from, to, FALSE) ? 0 : (LONG)GetLastError());
    wsprintfA(from, "%sRDCUBOOT.SYS", source);
    wsprintfA(to, "%s\\drivers\\RDCUBOOT.SYS", sys);
    sayst(to, CopyFileA(from, to, FALSE) ? 0 : (LONG)GetLastError());

    wsprintfA(path, "%srdcuboot", svc);
    k = key(path);
    dw(k, "Type", 1); dw(k, "Start", 0); dw(k, "ErrorControl", 1);
    sz(k, "Group", "SCSI miniport", REG_SZ, 14);
    if (k) RegCloseKey(k);
    wsprintfA(path, "%srdcuboot\\Parameters", svc);
    k = key(path);
    dw(k, "RdcUsbBootKeysPending", 1);
    if (k) RegCloseKey(k);
    wsprintfA(path, "%sWDMHOST", svc);
    k = key(path);
    dw(k, "Type", 1); dw(k, "Start", 0); dw(k, "ErrorControl", 1);
    sz(k, "Group", "SCSI miniport", REG_SZ, 14);
    sz(k, "DisplayName", "WINWDM driver host", REG_SZ, 19);
    dw(k, "BootQuietMs", 4000); dw(k, "BootWaitMs", 10000);
    if (k) RegCloseKey(k);
    wsprintfA(path, "%sWDMHOST\\Drivers\\rdcumsc", svc);
    k = key(path);
    sz(k, "ImagePath", "\\SystemRoot\\System32\\drivers\\rdcumsc.sys", REG_SZ,
       sizeof("\\SystemRoot\\System32\\drivers\\rdcumsc.sys"));
    sz(k, "HardwareIds", hwid, REG_MULTI_SZ, sizeof(hwid));
    if (k) RegCloseKey(k);
    if (usbsys) {
        wsprintfA(path, "%sAtdisk", svc);
        k = key(path);
        dw(k, "Start", 4);
        if (k) RegCloseKey(k);
        wsprintfA(path, "%sWDMHOST\\Drivers\\rdcuehci\\AddReg\\PCI#CC_0C0310\\Driver", svc);
        k = key(path);
        dw(k, "RdcUsbOhciOutPackets", 32);
        if (k) RegCloseKey(k);
    }
    k = key("SYSTEM\\CurrentControlSet\\Control\\Windows");
    dw(k, "ErrorMode", 2);
    if (k) RegCloseKey(k);
    /* NT 3.1 installed on IDE (Atdisk) loads no disk class driver at boot: Scsidisk made a
       boot start service in the SCSI Class group, scsidisk.sys copied from the source folder if absent. */
    wsprintfA(from, "%sSCSIDISK.SYS", source);
    wsprintfA(to, "%s\\drivers\\SCSIDISK.SYS", sys);
    if (GetFileAttributesA(to) == 0xFFFFFFFF) {
        say("scsidisk.sys absent, copied from source folder");
        sayst(to, CopyFileA(from, to, FALSE) ? 0 : (LONG)GetLastError());
    } else {
        say("scsidisk.sys present");
    }
    wsprintfA(path, "%sScsidisk", svc);
    k = key(path);
    if (k) {
        DWORD v = 0xFFFFFFFF, t, n = 4;
        char b[120];
        RegQueryValueExA(k, "Start", NULL, &t, (BYTE *)&v, &n);
        wsprintfA(b, "Scsidisk Start before: %lx", v);
        say(b);
    }
    dw(k, "Type", 1); dw(k, "Start", 0); dw(k, "ErrorControl", 1);
    sz(k, "Group", "SCSI Class", REG_SZ, 11);
    if (k) RegCloseKey(k);
    {
        HKEY g;
        static char lst[4096];
        DWORD t, n = sizeof(lst) - 2;
        char *q;
        int found = 0;
        if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Control\\ServiceGroupOrder", 0, KEY_READ, &g) == 0) {
            if (RegQueryValueExA(g, "List", NULL, &t, (BYTE *)lst, &n) == 0) {
                lst[n] = 0; lst[n + 1] = 0;
                for (q = lst; *q; q += lstrlenA(q) + 1) {
                    say(q);
                    if (lstrcmpiA(q, "SCSI Class") == 0) found = 1;
                }
            }
            RegCloseKey(g);
        }
        say(found ? "group SCSI Class listed" : "group SCSI Class NOT listed");
        if (!found) fails++;
    }
    say(fails ? "BOOTINST FAILED" : "BOOTINST OK");
    CloseHandle(logf);
    ExitProcess(fails ? 1 : 0);
}
