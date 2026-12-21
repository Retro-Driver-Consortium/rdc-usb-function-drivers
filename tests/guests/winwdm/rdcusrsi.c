/* Serial package and Ports child observations on native Windows NT 5. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <stdio.h>
#include <string.h>

#define PARENT "USB\\VID_0403&PID_6001\\"
#define CHILD "RDCUSER\\PORT\\"
#define ENUMKEY "SYSTEM\\CurrentControlSet\\Enum\\"
#define MAPKEY "HARDWARE\\DEVICEMAP\\SERIALCOMM"
#define DBKEY "SYSTEM\\CurrentControlSet\\Control\\COM Name Arbiter"

static int Error(const char *step, DWORD error)
{
    printf("SI error %s %lu\n", step, error);
    return 1;
}

static HDEVINFO Devices(void)
{
    return SetupDiGetClassDevs(NULL, NULL, NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
}

static BOOL Next(HDEVINFO set, DWORD index, SP_DEVINFO_DATA *dev, char *id)
{
    dev->cbSize = sizeof(*dev);
    if (!SetupDiEnumDeviceInfo(set, index, dev)) return FALSE;
    if (!SetupDiGetDeviceInstanceId(set, dev, id, MAX_PATH, NULL)) id[0] = 0;
    return TRUE;
}

static BOOL Prefix(const char *s, const char *prefix)
{
    return _strnicmp(s, prefix, strlen(prefix)) == 0;
}

static BOOL Find(HDEVINFO set, const char *prefix, SP_DEVINFO_DATA *dev, char *id)
{
    DWORD i;
    for (i = 0; Next(set, i, dev, id); ++i)
        if (Prefix(id, prefix)) return TRUE;
    return FALSE;
}

static void Value(HKEY key, const char *name, char *value, DWORD size)
{
    DWORD type, bytes = size - 1;
    LONG rc = key ? RegQueryValueEx(key, name, NULL, &type, (BYTE *)value, &bytes)
                  : ERROR_FILE_NOT_FOUND;
    if (rc == ERROR_SUCCESS && type == REG_SZ) {
        value[bytes] = 0;
    } else {
        strcpy(value, rc == ERROR_FILE_NOT_FOUND ? "-" : "?");
    }
}

static void Port(const char *id, char *port)
{
    char path[512];
    HKEY key = NULL;
    LONG rc;
    sprintf(path, "%s%s\\Device Parameters", ENUMKEY, id);
    rc = RegOpenKeyEx(HKEY_LOCAL_MACHINE, path, 0, KEY_QUERY_VALUE, &key);
    Value(key, "PortName", port, 64);
    if (key) RegCloseKey(key);
    if (rc != ERROR_SUCCESS && rc != ERROR_FILE_NOT_FOUND && rc != ERROR_PATH_NOT_FOUND)
        strcpy(port, "?");
}

static CONFIGRET Status(SP_DEVINFO_DATA *dev, ULONG *status, ULONG *problem)
{
    *status = *problem = 0;
    return CM_Get_DevNode_Status(status, problem, dev->DevInst, 0);
}

static BOOL CALLBACK Dialog(HWND window, LPARAM unused)
{
    char kind[64], title[256];
    UINT i;
    (void)unused;
    if (IsWindowVisible(window) && GetClassName(window, kind, sizeof(kind))
        && !strcmp(kind, "#32770")) {
        GetWindowText(window, title, sizeof(title));
        for (i = 0; title[i]; ++i)
            if ((unsigned char)title[i] < 32) title[i] = ' ';
        printf("SI dialog %s\n", title[0] ? title : "(untitled)");
    }
    return TRUE;
}

static int Snapshot(void)
{
    HDEVINFO set = Devices();
    SP_DEVINFO_DATA dev;
    char id[MAX_PATH], path[512], port[64], friendly[256], service[64], target[512], parent[MAX_PATH];
    HKEY key;
    LONG rc;
    BYTE db[512];
    DWORD i, n, size, type;
    ULONG status, problem;
    CONFIGRET cr;
    DEVINST upstream;
    if (set == INVALID_HANDLE_VALUE) return Error("enumerate", GetLastError());
    for (i = 0; Next(set, i, &dev, id); ++i) {
        if (!Prefix(id, PARENT) && !Prefix(id, CHILD)) continue;
        sprintf(path, "%s%s", ENUMKEY, id);
        rc = RegOpenKeyEx(HKEY_LOCAL_MACHINE, path, 0, KEY_QUERY_VALUE, &key);
        Value(rc == ERROR_SUCCESS ? key : NULL, "FriendlyName", friendly, sizeof(friendly));
        Value(rc == ERROR_SUCCESS ? key : NULL, "Service", service, sizeof(service));
        if (rc == ERROR_SUCCESS) RegCloseKey(key);
        Port(id, port);
        cr = Status(&dev, &status, &problem);
        strcpy(parent, "-");
        if (Prefix(id, CHILD) && (CM_Get_Parent(&upstream, dev.DevInst, 0) != CR_SUCCESS ||
            CM_Get_Device_ID(upstream, parent, sizeof(parent), 0) != CR_SUCCESS))
            strcpy(parent, "?");
        printf("SI node %s|%s|%s|%s|%lu|%lu|%lu|%ld|%s\n",
               id, port, friendly, service, (ULONG)cr, status, problem, rc, parent);
        if (Prefix(id, CHILD) && Prefix(port, "COM")) {
            n = QueryDosDevice(port, target, sizeof(target));
            if (n) printf("SI link %s|%s\n", port, target);
            else printf("SI link-error %s|%lu\n", port, GetLastError());
        }
    }
    if (GetLastError() != ERROR_NO_MORE_ITEMS) Error("device-enumeration", GetLastError());
    SetupDiDestroyDeviceInfoList(set);
    rc = RegOpenKeyEx(HKEY_LOCAL_MACHINE, MAPKEY, 0, KEY_QUERY_VALUE, &key);
    if (rc == ERROR_SUCCESS) {
        for (i = 0;; ++i) {
            n = sizeof(target);
            size = sizeof(port) - 1;
            rc = RegEnumValue(key, i, target, &n, NULL, &type, (BYTE *)port, &size);
            if (rc != ERROR_SUCCESS) break;
            port[size] = 0;
            printf("SI map %s|%s\n", target, type == REG_SZ ? port : "?");
        }
        RegCloseKey(key);
        if (rc != ERROR_NO_MORE_ITEMS) Error("serialcomm", rc);
    } else if (rc != ERROR_FILE_NOT_FOUND) {
        Error("serialcomm", rc);
    }
    rc = RegOpenKeyEx(HKEY_LOCAL_MACHINE, DBKEY, 0, KEY_QUERY_VALUE, &key);
    size = sizeof(db);
    if (rc == ERROR_SUCCESS) {
        rc = RegQueryValueEx(key, "ComDB", NULL, &type, db, &size);
        RegCloseKey(key);
        if (rc == ERROR_SUCCESS && type != REG_BINARY) rc = ERROR_INVALID_DATA;
    }
    printf("SI db %ld|", rc);
    if (rc == ERROR_SUCCESS)
        for (i = 0; i < size; ++i) printf("%02x", (unsigned int)db[i]);
    puts("");
    EnumWindows(Dialog, 0);
    puts("SI snapshot-end");
    return 0;
}

static int Stage(const char *inf)
{
    char path[MAX_PATH], source[MAX_PATH], *file;
    DWORD n = GetFullPathName(inf, sizeof(source), source, &file);
    if (!n || n >= sizeof(source) || !file) return Error("source-path", GetLastError());
    *file = 0;
    if (!SetupCopyOEMInf(inf, source, SPOST_PATH, 0, path, sizeof(path), NULL, NULL))
        return Error("stage-inf", GetLastError());
    file = strrchr(inf, '\\');
    printf("SI staged %s|%s\n", file ? file + 1 : inf, path);
    return 0;
}

static int Install(const char *inf)
{
    HDEVINFO set = INVALID_HANDLE_VALUE;
    SP_DEVINFO_DATA dev;
    SP_DEVINSTALL_PARAMS params;
    SP_DRVINFO_DATA driver;
    GUID guid;
    char klass[MAX_PATH], id[MAX_PATH];
    DWORD i, error, start = GetTickCount();
    const char *step = "find-parent";

    /* Wait for USB enumeration. The shipped manual model cannot rank against
       the FTDI hardware IDs, so use the class driver list for this INF. */
    do {
        if (set != INVALID_HANDLE_VALUE) SetupDiDestroyDeviceInfoList(set);
        set = Devices();
        if (set != INVALID_HANDLE_VALUE && Find(set, PARENT, &dev, id)) break;
        Sleep(1000);
    } while (GetTickCount() - start < 60000);
    if (set == INVALID_HANDLE_VALUE || !Find(set, PARENT, &dev, id)) goto fail;
    step = "read-inf-class";
    if (!SetupDiGetINFClass(inf, &guid, klass, sizeof(klass), NULL)) goto fail;
    step = "set-multiport-class";
    if (_stricmp(klass, "MultiPortSerial")) {
        SetLastError(ERROR_INVALID_DATA);
        goto fail;
    }
    if (!SetupDiSetDeviceRegistryProperty(set, &dev, SPDRP_CLASSGUID,
        (const BYTE *)"{50906CB8-BA12-11D1-BF5D-0000F805F530}",
        sizeof("{50906CB8-BA12-11D1-BF5D-0000F805F530}"))) goto fail;
    SetupDiDestroyDeviceInfoList(set);
    set = Devices();
    step = "reopen-parent";
    dev.cbSize = sizeof(dev);
    if (set == INVALID_HANDLE_VALUE || !SetupDiOpenDeviceInfo(set, id, NULL, 0, &dev)) goto fail;
    ZeroMemory(&params, sizeof(params));
    params.cbSize = sizeof(params);
    step = "get-install-params";
    if (!SetupDiGetDeviceInstallParams(set, &dev, &params)) goto fail;
    params.Flags |= DI_ENUMSINGLEINF;
    lstrcpyn(params.DriverPath, inf, sizeof(params.DriverPath));
    step = "build-driver-list";
    if (!SetupDiSetDeviceInstallParams(set, &dev, &params) ||
        !SetupDiBuildDriverInfoList(set, &dev, SPDIT_CLASSDRIVER)) goto fail;
    ZeroMemory(&driver, sizeof(driver));
    driver.cbSize = sizeof(driver);
    step = "select-manual-model";
    for (i = 0;; ++i) {
        if (!SetupDiEnumDriverInfo(set, &dev, SPDIT_CLASSDRIVER, i, &driver)) goto fail;
        if (!strcmp(driver.Description, "USB serial bridge (manual selection) (RDC)")) break;
    }
    if (!SetupDiSetSelectedDriver(set, &dev, &driver)) goto fail;
    step = "install-parent";
    if (!SetupDiCallClassInstaller(DIF_INSTALLDEVICE, set, &dev)) goto fail;
    printf("SI installed %s|%s\n", id, driver.Description);
    SetupDiDestroyDeviceInfoList(set);
    return 0;

fail:
    error = GetLastError();
    if (set != INVALID_HANDLE_VALUE) SetupDiDestroyDeviceInfoList(set);
    return Error(step, error);
}

static int WaitPort(void)
{
    DWORD start = GetTickCount();
    SP_DEVINFO_DATA dev;
    char id[MAX_PATH], port[64];
    HANDLE handle;
    do {
        HDEVINFO set = Devices();
        if (set != INVALID_HANDLE_VALUE) {
            if (Find(set, CHILD, &dev, id)) {
                Port(id, port);
                if (Prefix(port, "COM") && strspn(port + 3, "0123456789") == strlen(port + 3)
                    && port[3]) {
                    sprintf(id, "\\\\.\\%s", port);
                    handle = CreateFile(id, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
                    if (handle != INVALID_HANDLE_VALUE) {
                        CloseHandle(handle);
                        SetupDiDestroyDeviceInfoList(set);
                        puts(port);
                        return 0;
                    }
                }
            }
            SetupDiDestroyDeviceInfoList(set);
        }
        Sleep(1000);
    } while (GetTickCount() - start < 60000);
    return 1;
}

static DWORD Change(HDEVINFO set, SP_DEVINFO_DATA *dev, DWORD change,
                    const char *label, DWORD waitDisabledMs)
{
    SP_PROPCHANGE_PARAMS p;
    SP_DEVINSTALL_PARAMS params;
    BOOL ok;
    DWORD error, restart, start;
    ULONG status, problem;
    CONFIGRET cr;

    ZeroMemory(&params, sizeof(params));
    params.cbSize = sizeof(params);
    if (!SetupDiGetDeviceInstallParams(set, dev, &params)) {
        Error("get-property-change-params", GetLastError());
        return 2;
    }
    params.Flags &= ~(DI_NEEDREBOOT | DI_NEEDRESTART);
    ZeroMemory(&p, sizeof(p));
    p.ClassInstallHeader.cbSize = sizeof(p.ClassInstallHeader);
    p.ClassInstallHeader.InstallFunction = DIF_PROPERTYCHANGE;
    p.StateChange = change;
    p.Scope = DICS_FLAG_CONFIGSPECIFIC;
    if (!SetupDiSetDeviceInstallParams(set, dev, &params) ||
        !SetupDiSetClassInstallParams(set, dev, &p.ClassInstallHeader, sizeof(p))) {
        Error("set-property-change-params", GetLastError());
        return 2;
    }
    ok = SetupDiCallClassInstaller(DIF_PROPERTYCHANGE, set, dev);
    error = ok ? 0 : GetLastError();
    if (SetupDiGetDeviceInstallParams(set, dev, &params))
        restart = !!(params.Flags & (DI_NEEDREBOOT | DI_NEEDRESTART));
    else
        restart = 2;
    start = GetTickCount();
    cr = Status(dev, &status, &problem);
    while ((cr != CR_SUCCESS || problem != CM_PROB_DISABLED)
           && GetTickCount() - start < waitDisabledMs) {
        Sleep(100);
        cr = Status(dev, &status, &problem);
    }
    printf("SI change %s|%d|%lu|%lu|%lu|%lu|%lu\n",
           label, ok, error, restart, (ULONG)cr, status, problem);
    return restart;
}

static int Disable(void)
{
    HDEVINFO set = Devices();
    SP_DEVINFO_DATA dev;
    char id[MAX_PATH], port[64], path[80];
    HANDLE handle;
    BOOL closed;
    DWORD restart;
    ULONG status, problem;
    if (set == INVALID_HANDLE_VALUE) return Error("disable-enumerate", GetLastError());
    if (!Find(set, CHILD, &dev, id)) {
        SetupDiDestroyDeviceInfoList(set);
        return Error("disable-find-child", ERROR_NO_SUCH_DEVINST);
    }
    Port(id, port);
    sprintf(path, "\\\\.\\%s", port);
    handle = CreateFile(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (handle == INVALID_HANDLE_VALUE) {
        DWORD error = GetLastError();
        SetupDiDestroyDeviceInfoList(set);
        return Error("disable-open", error);
    }
    printf("SI disable-open %s|%s\n", id, port);
    fflush(stdout);
    restart = Change(set, &dev, DICS_DISABLE, "held", 0);
    /* A veto can leave a pending disable even while the child is started. */
    if (restart == 1)
        Change(set, &dev, DICS_ENABLE, "recover", 0);
    closed = CloseHandle(handle);
    printf("SI disable-close %d\n", closed);
    if (restart != 1 && Status(&dev, &status, &problem) == CR_SUCCESS
        && problem == CM_PROB_DISABLED)
        Change(set, &dev, DICS_ENABLE, "recover", 0);
    if (closed) {
        Change(set, &dev, DICS_DISABLE, "closed", 10000);
        Change(set, &dev, DICS_ENABLE, "restore", 0);
    }
    SetupDiDestroyDeviceInfoList(set);
    return 0;
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc == 3 && !strcmp(argv[1], "stage")) return Stage(argv[2]);
    if (argc == 3 && !strcmp(argv[1], "install")) return Install(argv[2]);
    if (argc == 2 && !strcmp(argv[1], "snapshot")) return Snapshot();
    if (argc == 2 && !strcmp(argv[1], "port")) return WaitPort();
    if (argc == 2 && !strcmp(argv[1], "disable")) return Disable();
    if (argc == 2 && !strcmp(argv[1], "dialogs")) {
        if (!EnumWindows(Dialog, 0)) return Error("dialogs", GetLastError());
        puts("SI dialogs-end");
        return 0;
    }
    return 2;
}
