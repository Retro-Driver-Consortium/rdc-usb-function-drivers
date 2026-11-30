/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 *
 * midiinst.c - the MIDI rig's installer, apart from the guest program so
 * that midigd.exe can start on Windows 98 SE. That system's setupapi.dll
 * does not export SetupCopyOEMInfA, and a static import of a missing entry
 * point stops a program from loading; 98 SE copies the INF itself instead
 * (tests/guests/midi/README.md).
 *
 *   midiinst stage <inf>           SetupCopyOEMInf, so the INF is found at
 *                                  the first plug (Windows 2000)
 *   midiinst install <inf> <hwid>  the INF's model installed on the device
 *                                  by hand: its class-driver list built
 *                                  over that INF, the first model selected,
 *                                  DIF_INSTALLINTERFACES and
 *                                  DIF_INSTALLDEVICE (the Have Disk way)
 *
 * The x86 build is selected on 2000 and XP x86; the amd64 build
 * (midiinst64.exe) on XP x64, where SetupDiCallClassInstaller's
 * DIF_INSTALLDEVICE is refused under WOW64 (Microsoft's requirements for
 * that call) and a native program is needed. Every line starts "G " and
 * goes to COM1 through the guest batch file's redirection; midicheck.py
 * reads them. There is no thread and no pointer-sized callback parameter
 * here, so the same source builds correctly for either machine type.
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <setupapi.h>
#include <stdio.h>
#include <string.h>

#ifndef DI_ENUMSINGLEINF
#define DI_ENUMSINGLEINF 0x00010000
#endif
#ifndef DI_QUIETINSTALL
#define DI_QUIETINSTALL 0x00800000
#endif
#ifndef DI_FLAGSEX_ALLOWEXCLUDEDDRVS
#define DI_FLAGSEX_ALLOWEXCLUDEDDRVS 0x00000800
#endif

/* One string of a REG_MULTI_SZ property list. */
static int IdMatches(const char *list, DWORD size, const char *prefix)
{
    const char *p = list;
    size_t n = strlen(prefix), at;
    while ((DWORD)(p - list) < size && *p) {
        if (_strnicmp(p, prefix, n) == 0)
            return 1;
        at = strlen(p);
        p += at + 1;
        if (at == 0)
            break;                          /* the list's second terminator */
    }
    return 0;
}

static int PropertyMatches(HDEVINFO set, SP_DEVINFO_DATA *dev, DWORD prop,
                           const char *prefix)
{
    char list[1024];
    DWORD type = 0, size = 0;
    if (!SetupDiGetDeviceRegistryPropertyA(set, dev, prop, &type, (PBYTE)list,
                                           (DWORD)sizeof(list), &size))
        return 0;
    if (type != REG_MULTI_SZ || size < 2)
        return 0;
    list[sizeof(list) - 1] = 0;
    return IdMatches(list, size, prefix);
}

/* The device whose instance id, hardware ids or compatible ids begin with
   prefix (a hardware id such as USB\Class_01&SubClass_03&Prot_00). */
static HDEVINFO FindDevice(const char *prefix, SP_DEVINFO_DATA *dev,
                           char *instance, size_t size)
{
    HDEVINFO set = SetupDiGetClassDevsA(NULL, NULL, NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    DWORD i;
    if (set == INVALID_HANDLE_VALUE)
        return set;
    for (i = 0;; i++) {
        dev->cbSize = sizeof(*dev);
        if (!SetupDiEnumDeviceInfo(set, i, dev))
            break;
        if (SetupDiGetDeviceInstanceIdA(set, dev, instance, (DWORD)size, NULL) &&
            _strnicmp(instance, prefix, strlen(prefix)) == 0)
            return set;
        if (PropertyMatches(set, dev, SPDRP_HARDWAREID, prefix) ||
            PropertyMatches(set, dev, SPDRP_COMPATIBLEIDS, prefix)) {
            if (!SetupDiGetDeviceInstanceIdA(set, dev, instance, (DWORD)size, NULL))
                instance[0] = 0;
            instance[size - 1] = 0;
            return set;
        }
    }
    SetupDiDestroyDeviceInfoList(set);
    return INVALID_HANDLE_VALUE;
}

static int CmdStage(const char *inf)
{
    char dest[MAX_PATH];
    BOOL ok;
    DWORD err;
    dest[0] = 0;
    ok = SetupCopyOEMInfA(inf, NULL, SPOST_PATH, 0, dest, (DWORD)sizeof(dest), NULL, NULL);
    err = ok ? 0 : GetLastError();
    printf("G STAGE ok=%d err=%lu dest=%s\n", ok ? 1 : 0, (unsigned long)err, dest);
    return ok ? 0 : 1;
}

static int CmdInstall(const char *inf, const char *hwid)
{
    SP_DEVINFO_DATA dev;
    SP_DEVINSTALL_PARAMS_A ip;
    SP_DRVINFO_DATA_A drv;
    HDEVINFO set;
    char instance[512];
    char full[MAX_PATH];
    DWORD i, models = 0, err = 0, need = 0;
    int ok = 0;
    BOOL reboot = FALSE;

    if (!GetFullPathNameA(inf, (DWORD)sizeof(full), full, NULL))
        strcpy(full, inf);
    full[sizeof(full) - 1] = 0;
    /* The device as the system has it once its own installation is over:
       a function appears some seconds after the plug, and the system's
       background installation of the new device (XP's, which ranks its
       own signed audio driver first) would otherwise end after this one
       and put its driver back. */
    {
        typedef DWORD (WINAPI *PFN_WAIT_PENDING)(DWORD);
        HMODULE sa = LoadLibraryA("setupapi.dll");
        PFN_WAIT_PENDING waitp = sa ? (PFN_WAIT_PENDING)GetProcAddress(sa, "CMP_WaitNoPendingInstallEvents") : NULL;
        DWORD t0 = GetTickCount(), w = (DWORD)-1;
        for (;;) {
            set = FindDevice(hwid, &dev, instance, sizeof(instance));
            if (set != INVALID_HANDLE_VALUE || GetTickCount() - t0 >= 300000)
                break;
            Sleep(2000);
        }
        if (set != INVALID_HANDLE_VALUE && waitp != NULL) {
            SetupDiDestroyDeviceInfoList(set);
            w = waitp(180000);
            set = FindDevice(hwid, &dev, instance, sizeof(instance));
        }
        printf("G INSTALL waited=%lu pending=%ld\n", (unsigned long)((GetTickCount() - t0) / 1000),
               waitp == NULL ? -2L : (long)w);
        if (sa != NULL)
            FreeLibrary(sa);
    }
    if (set == INVALID_HANDLE_VALUE) {
        printf("G INSTALL ok=0 err=%lu models=0 reboot=0 no device %s\n",
               (unsigned long)GetLastError(), hwid);
        return 1;
    }
    memset(&ip, 0, sizeof(ip));
    ip.cbSize = sizeof(ip);
    if (!SetupDiGetDeviceInstallParamsA(set, &dev, &ip)) {
        err = GetLastError();
        goto out;
    }
    ip.Flags |= DI_ENUMSINGLEINF | DI_QUIETINSTALL;
    ip.FlagsEx |= DI_FLAGSEX_ALLOWEXCLUDEDDRVS;
    strncpy(ip.DriverPath, full, sizeof(ip.DriverPath) - 1);
    ip.DriverPath[sizeof(ip.DriverPath) - 1] = 0;
    if (!SetupDiSetDeviceInstallParamsA(set, &dev, &ip) ||
        !SetupDiBuildDriverInfoList(set, &dev, SPDIT_CLASSDRIVER)) {
        err = GetLastError();
        goto out;
    }
    for (i = 0;; i++) {
        drv.cbSize = sizeof(drv);
        if (!SetupDiEnumDriverInfoA(set, &dev, SPDIT_CLASSDRIVER, i, &drv))
            break;
        models++;
    }
    if (models == 0) {
        err = GetLastError();
        goto free;
    }
    memset(&drv, 0, sizeof(drv));
    drv.cbSize = sizeof(drv);
    if (!SetupDiEnumDriverInfoA(set, &dev, SPDIT_CLASSDRIVER, 0, &drv) ||
        !SetupDiSetSelectedDriverA(set, &dev, &drv)) {
        err = GetLastError();
        goto free;
    }
    printf("G INSTALL model=%s\n", drv.Description);
    /* Apply DDInstall.Interfaces before PortCls starts the device. */
    if (!SetupDiCallClassInstaller(DIF_INSTALLINTERFACES, set, &dev)) {
        err = GetLastError();
        printf("G INSTALL interfaces=0 err=%lu\n", (unsigned long)err);
        goto free;
    }
    printf("G INSTALL interfaces=1\n");
    if (SetupDiGetDeviceInstallParamsA(set, &dev, &ip))
        need = (ip.Flags & (DI_NEEDREBOOT | DI_NEEDRESTART)) ? 1 : 0;
    if (!SetupDiCallClassInstaller(DIF_INSTALLDEVICE, set, &dev)) {
        err = GetLastError();
        goto free;
    }
    ok = 1;
out:
free:
    if (models != 0)
        SetupDiDestroyDriverInfoList(set, &dev, SPDIT_CLASSDRIVER);
    if (ok) {
        memset(&ip, 0, sizeof(ip));
        ip.cbSize = sizeof(ip);
        if (SetupDiGetDeviceInstallParamsA(set, &dev, &ip))
            need |= (ip.Flags & (DI_NEEDREBOOT | DI_NEEDRESTART)) ? 1 : 0;
    }
    printf("G INSTALL ok=%d err=%lu models=%lu reboot=%lu need=%lu\n",
           ok, (unsigned long)err, (unsigned long)models, reboot ? 1ul : 0ul,
           (unsigned long)need);
    SetupDiDestroyDeviceInfoList(set);
    return ok ? 0 : 1;
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc < 3) {
        printf("usage: midiinst stage <inf> | install <inf> <hwid>\n");
        return 2;
    }
    if (_stricmp(argv[1], "stage") == 0)
        return CmdStage(argv[2]);
    if (argc >= 4 && _stricmp(argv[1], "install") == 0)
        return CmdInstall(argv[2], argv[3]);
    printf("G UNKNOWN %s\n", argv[1]);
    return 2;
}
