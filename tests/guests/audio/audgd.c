/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
 *
 * audgd.c - the audio rig's guest program. It finds the devnode the audio
 * core's PortCls front end rdcuaud.sys runs on, lists the system's wave
 * devices, records a few seconds from the wave input whose name is this
 * project's, and plays a few seconds of a quiet 1 kHz tone to the wave
 * output of the same name, reporting what each call returned, the bytes,
 * the peak and RMS of what came in, and the time each took. Every line it
 * prints starts "G " and goes to COM1 through the guest batch file's
 * redirection; audcheck.py reads them. The device state part is the webcam
 * rig's (tests/guests/video/vidgd.c); the wave part is written new after
 * usb-wdm-free's src/audio/uac2/uacplay.c (same licence and author).
 *
 *   audgd show [pnp]            every present devnode of the device
 *                               (VID_041E&PID_3278) and those run by rdcuaud
 *                               pnp also reports IDs and installed INF
 *   audgd find <name> <seconds> poll until a started devnode's NT service
 *                               is <name> or, on 98 SE and ME, its driver
 *                               key's NTMPDriver is <name>.sys
 *   audgd find98 <seconds>       wait for rdcuaud and handle the X4 setup pages
 *   audgd list [ready]          the wave outputs and inputs, by name
 *                               ready requires both RDC directions
 *   audgd stack                 active KS interfaces on XP
 *   audgd stack9x               active KS interfaces and 98 SE audio setup
 *   audgd wait9x pnp <seconds>   wait for 98 SE hardware dialogs to clear
 *   audgd wait9x x4 <seconds>    settle and handle the X4's native setup pages
 *   audgd setup98-capability     identify a probe with the 98 SE setup handling
 *   audgd wait9x wdmaud <seconds> wait for the inbox WDMAud service
 *   audgd rec <seconds>         one recording of 1 to 10 s
 *   audgd play <seconds>        one tone of 1 to 10 s
 *   audgd mixer <name> [mute|unmute|<0-65535>]  the named mixer read, or its
 *                               mute or volume controls set and read back
 * The environment variable AUDGD_ID replaces the device ids show looks for.
 *
 * The wave device used is the first whose name holds "(RDC)", else the first
 * one. A wait is bounded (four times the length plus 30 s); while a tone
 * plays a progress line is printed every 5 s, so that the host can tell a
 * guest stalled with an OUT transfer outstanding from one still playing.
 * Nothing is repeated: one recording and one tone per call.
 */

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <setupapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#ifndef DN_STARTED
#define DN_STARTED 0x00000008
#endif
#define DEVICE_ID_DEFAULT "VID_041E&PID_3278"
/* AUDGD_ID replaces it: the ids of a QEMU audio model (design record 0090). */
static const char *g_device_id = DEVICE_ID_DEFAULT;
#define WDMAUD_KEY "System\\CurrentControlSet\\Services\\wdmaud"
#define RUNONCE_KEY "Software\\Microsoft\\Windows\\CurrentVersion\\RunOnce"
#define MAX_SECONDS 10
#define TONE_HZ 1000
#define TONE_AMPLITUDE 2000     /* about -24 dBFS: quiet, in case something is connected */

typedef DWORD (WINAPI *PFN_CM_GET_DEVNODE_STATUS)(PULONG, PULONG, DWORD, ULONG);

typedef struct {
    char instance[512];
    char service[128];
    char ntmp[128];
    char desc[128];
    ULONG status, problem;
    DWORD cr;
    int started;
} DEVSTATE;

static const struct { DWORD rate; WORD channels; } formats[] = {
    {48000, 2}, {44100, 2}, {48000, 1}, {44100, 1}
};

static void Prop(HDEVINFO set, SP_DEVINFO_DATA *d, DWORD prop, char *out, DWORD size)
{
    DWORD type = 0, n = 0;
    out[0] = 0;
    if (SetupDiGetDeviceRegistryPropertyA(set, d, prop, &type, (PBYTE)out, size - 1, &n))
        out[size - 1] = 0;
    else
        out[0] = 0;
}

static void DriverKeyValue(HDEVINFO set, SP_DEVINFO_DATA *d, const char *name, char *out, DWORD size)
{
    HKEY key;
    DWORD type = 0, n = size;
    out[0] = 0;
    key = SetupDiOpenDevRegKey(set, d, DICS_FLAG_GLOBAL, 0, DIREG_DRV, KEY_QUERY_VALUE);
    if (key == INVALID_HANDLE_VALUE)
        return;
    if (RegQueryValueExA(key, name, NULL, &type, (PBYTE)out, &n) != ERROR_SUCCESS || type != REG_SZ)
        out[0] = 0;
    out[size - 1] = 0;
    RegCloseKey(key);
}

static void State(HDEVINFO set, SP_DEVINFO_DATA *d, DEVSTATE *st)
{
    HMODULE cm;
    PFN_CM_GET_DEVNODE_STATUS get;
    memset(st, 0, sizeof(*st));
    st->cr = 1;
    if (!SetupDiGetDeviceInstanceIdA(set, d, st->instance, sizeof(st->instance), NULL))
        st->instance[0] = 0;
    Prop(set, d, SPDRP_SERVICE, st->service, sizeof(st->service));
    Prop(set, d, SPDRP_DEVICEDESC, st->desc, sizeof(st->desc));
    DriverKeyValue(set, d, "NTMPDriver", st->ntmp, sizeof(st->ntmp));
    cm = LoadLibraryA("cfgmgr32.dll");
    get = cm ? (PFN_CM_GET_DEVNODE_STATUS)GetProcAddress(cm, "CM_Get_DevNode_Status") : NULL;
    if (get != NULL)
        st->cr = get(&st->status, &st->problem, d->DevInst, 0);
    if (cm != NULL)
        FreeLibrary(cm);
    st->started = (st->cr == 0 && (st->status & DN_STARTED) && st->problem == 0) ? 1 : 0;
}

static int RunsDriver(const DEVSTATE *st, const char *name)
{
    char sys[140];
    if (_stricmp(st->service, name) == 0)
        return 1;
    _snprintf(sys, sizeof(sys), "%s.sys", name);
    sys[sizeof(sys) - 1] = 0;
    return _stricmp(st->ntmp, sys) == 0;
}

static void PrintState(const char *tag, const DEVSTATE *st)
{
    printf("G %s service=%s ntmp=%s problem=%lu status=%08lx started=%d cr=%lu desc=%s id=%s\n",
           tag, st->service, st->ntmp, st->problem, st->status, st->started, st->cr,
           st->desc, st->instance);
}

static int FindDriver(const char *name, const char *instance, int print)
{
    HDEVINFO set = SetupDiGetClassDevsA(NULL, NULL, NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    SP_DEVINFO_DATA d;
    DEVSTATE st;
    DWORD i;
    int n = 0;
    size_t len = instance ? strlen(instance) : 0;
    if (set == INVALID_HANDLE_VALUE)
        return 0;
    for (i = 0;; i++) {
        d.cbSize = sizeof(d);
        if (!SetupDiEnumDeviceInfo(set, i, &d))
            break;
        State(set, &d, &st);
        if (instance != NULL) {
            if (_strnicmp(st.instance, instance, len) != 0 || st.instance[len] != '\\')
                continue;
        } else if (!RunsDriver(&st, name)) {
            continue;
        }
        if (print)
            PrintState("DRIVER", &st);
        if (st.started && RunsDriver(&st, name))
            n++;
    }
    SetupDiDestroyDeviceInfoList(set);
    return n;
}

static void PrintIds(HDEVINFO set, SP_DEVINFO_DATA *d, DWORD prop,
                     const char *kind, const char *instance)
{
    char ids[2048];
    char *id;
    DWORD type = 0;
    memset(ids, 0, sizeof(ids));
    if (!SetupDiGetDeviceRegistryPropertyA(set, d, prop, &type, (PBYTE)ids,
                                           sizeof(ids) - 2, NULL)) {
        printf("G PNP kind=%s err=%lu id=%s\n", kind, GetLastError(), instance);
        return;
    }
    if (type != REG_MULTI_SZ || !ids[0]) {
        printf("G PNP kind=%s type=%lu empty=%d id=%s\n", kind, type, !ids[0], instance);
        return;
    }
    for (id = ids; *id; id += strlen(id) + 1)
        printf("G PNP kind=%s value=%s id=%s\n", kind, id, instance);
}

static void PrintPnp(HDEVINFO set, SP_DEVINFO_DATA *d, const char *instance)
{
    char inf[MAX_PATH], section[MAX_PATH], extension[32], match[512];
    PrintIds(set, d, SPDRP_HARDWAREID, "hardware", instance);
    PrintIds(set, d, SPDRP_COMPATIBLEIDS, "compatible", instance);
    DriverKeyValue(set, d, "InfPath", inf, sizeof(inf));
    DriverKeyValue(set, d, "InfSection", section, sizeof(section));
    DriverKeyValue(set, d, "InfSectionExt", extension, sizeof(extension));
    DriverKeyValue(set, d, "MatchingDeviceId", match, sizeof(match));
    printf("G PNP inf=%s section=%s%s match=%s id=%s\n", inf, section, extension, match, instance);
}

static int CmdShow(int pnp)
{
    HDEVINFO set = SetupDiGetClassDevsA(NULL, NULL, NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    SP_DEVINFO_DATA d;
    DEVSTATE st;
    DWORD i;
    int nodes = 0;
    char up[512];
    if (set == INVALID_HANDLE_VALUE) {
        printf("G SHOW error=%lu\n", GetLastError());
        return 1;
    }
    for (i = 0;; i++) {
        d.cbSize = sizeof(d);
        if (!SetupDiEnumDeviceInfo(set, i, &d))
            break;
        State(set, &d, &st);
        lstrcpynA(up, st.instance, sizeof(up));
        CharUpperA(up);
        if (strstr(up, g_device_id) != NULL) {
            PrintState("DEVNODE", &st);
            if (pnp)
                PrintPnp(set, &d, st.instance);
            nodes++;
        }
    }
    SetupDiDestroyDeviceInfoList(set);
    printf("G SHOW device_nodes=%d rdcuaud_started=%d\n", nodes, FindDriver("rdcuaud", NULL, 1));
    return 0;
}

static HWND Setup98Dialog(const char *audio_driver, char *title);

static int CmdFind(const char *name, int seconds, const char *instance, int handle_x4)
{
    DWORD t0 = GetTickCount(), ms = 0;
    int n = 0;
    for (;;) {
        if (handle_x4) {
            char title[128];
            Setup98Dialog(name, title);
        }
        n = FindDriver(name, instance, 0);
        ms = GetTickCount() - t0;
        if (n > 0 || ms >= (DWORD)seconds * 1000)
            break;
        Sleep(3000);
    }
    n = FindDriver(name, instance, 1);
    if (instance != NULL)
        printf("G FIND id=%s started=%d seconds=%lu\n", instance, n, ms / 1000);
    else
        printf("G FIND name=%s started=%d seconds=%lu\n", name, n, ms / 1000);
    return n > 0 ? 0 : 1;
}

/* Prefer an RDC output, else use output zero. */
static UINT PickOut(char *name, int size)
{
    UINT i, n = waveOutGetNumDevs();
    WAVEOUTCAPSA c;
    for (i = 0; i < n; i++)
        if (waveOutGetDevCapsA(i, &c, sizeof(c)) == MMSYSERR_NOERROR && strstr(c.szPname, "(RDC)")) {
            lstrcpynA(name, c.szPname, size);
            return i;
        }
    if (n > 0 && waveOutGetDevCapsA(0, &c, sizeof(c)) == MMSYSERR_NOERROR)
        lstrcpynA(name, c.szPname, size);
    else
        lstrcpynA(name, "none", size);
    return 0;
}

/* With a name filter, never record from the fallback input. */
static UINT PickIn(char *name, int size, const char *match)
{
    UINT i, n = waveInGetNumDevs();
    WAVEINCAPSA c;
    for (i = 0; i < n; i++)
        if (waveInGetDevCapsA(i, &c, sizeof(c)) == MMSYSERR_NOERROR &&
            strstr(c.szPname, match ? match : "(RDC)")) {
            lstrcpynA(name, c.szPname, size);
            return i;
        }
    if (match != NULL)
        return (UINT)-1;
    if (n > 0 && waveInGetDevCapsA(0, &c, sizeof(c)) == MMSYSERR_NOERROR)
        lstrcpynA(name, c.szPname, size);
    else
        lstrcpynA(name, "none", size);
    return 0;
}

static int CmdList(int ready, const char *match)
{
    UINT i, no = waveOutGetNumDevs(), ni = waveInGetNumDevs();
    WAVEOUTCAPSA oc;
    WAVEINCAPSA ic;
    int ours_out = 0, ours_in = 0;
    for (i = 0; i < no; i++)
        if (waveOutGetDevCapsA(i, &oc, sizeof(oc)) == MMSYSERR_NOERROR) {
            printf("G OUTDEV %u name=%s formats=%08lx channels=%u\n", i, oc.szPname, oc.dwFormats, oc.wChannels);
            if (strstr(oc.szPname, match ? match : "(RDC)"))
                ours_out++;
        }
    for (i = 0; i < ni; i++)
        if (waveInGetDevCapsA(i, &ic, sizeof(ic)) == MMSYSERR_NOERROR) {
            printf("G INDEV %u name=%s formats=%08lx channels=%u\n", i, ic.szPname, ic.dwFormats, ic.wChannels);
            if (strstr(ic.szPname, match ? match : "(RDC)"))
                ours_in++;
        }
    printf("G WAVE out=%u in=%u ours_out=%d ours_in=%d\n", no, ni, ours_out, ours_in);
    return ready && (!ours_out || !ours_in) ? 1 : 0;
}

static LONG InterfaceValue(HKEY key, const char *name, char *value, DWORD size)
{
    DWORD type = 0, bytes = size;
    LONG status = RegQueryValueExA(key, name, NULL, &type, (BYTE *)value, &bytes);
    if (status == ERROR_SUCCESS && (type != REG_SZ || !bytes))
        status = ERROR_INVALID_DATA;
    if (status != ERROR_SUCCESS) {
        value[0] = '-';
        value[1] = 0;
        return status;
    }
    value[bytes < size ? bytes : size - 1] = 0;
    return ERROR_SUCCESS;
}

/* KS categories from the DDK. Resolve the extra entry points at run time. */
static int CmdStack(int legacy)
{
    static const struct { const char *name; GUID id; } categories[] = {
        {"audio", {0x6994AD04,0x93EF,0x11D0,{0xA3,0xCC,0,0xA0,0xC9,0x22,0x31,0x96}}},
        {"render", {0x65E8773E,0x8F56,0x11D0,{0xA3,0xB9,0,0xA0,0xC9,0x22,0x31,0x96}}},
        {"capture", {0x65E8773D,0x8F56,0x11D0,{0xA3,0xB9,0,0xA0,0xC9,0x22,0x31,0x96}}},
        {"topology", {0xDDA54A40,0x1E4C,0x11D1,{0xA0,0x50,0x40,0x57,5,0xC1,0,0}}},
        {"virtual", {0xFBF6F530,0x07B9,0x11D2,{0xA7,0x1E,0,0,0xF8,0,0x47,0x88}}},
        {"wdmaud", {0x3E227E76,0x690D,0x11D2,{0x81,0x61,0,0,0xF8,0x77,0x5B,0xF1}}},
        {"sysaudio", {0xA7C7A5B1,0x5AF3,0x11D1,{0x9C,0xED,0,0xA0,0x24,0xBF,4,7}}}
    };
    typedef BOOL (WINAPI *ENUMIF)(HDEVINFO, PSP_DEVINFO_DATA, const GUID *, DWORD,
                                  PSP_DEVICE_INTERFACE_DATA);
    typedef BOOL (WINAPI *DETAIL)(HDEVINFO, PSP_DEVICE_INTERFACE_DATA,
                                  PSP_DEVICE_INTERFACE_DETAIL_DATA_A, DWORD, PDWORD, PSP_DEVINFO_DATA);
    typedef HKEY (WINAPI *OPENIF)(HDEVINFO, PSP_DEVICE_INTERFACE_DATA, DWORD, REGSAM);
    HMODULE setup = GetModuleHandleA("setupapi.dll");
    ENUMIF enum_if = (ENUMIF)GetProcAddress(setup, "SetupDiEnumDeviceInterfaces");
    DETAIL detail = (DETAIL)GetProcAddress(setup, "SetupDiGetDeviceInterfaceDetailA");
    OPENIF open_if = (OPENIF)GetProcAddress(setup, "SetupDiOpenDeviceInterfaceRegKey");
    unsigned i;

    if (!enum_if || !detail) {
        printf("G KS api=unavailable\n");
        return 1;
    }
    for (i = 0; i < sizeof(categories) / sizeof(categories[0]) - (legacy ? 0 : 1); i++) {
        GUID id = categories[i].id;
        DWORD flags = DIGCF_DEVICEINTERFACE | (legacy ? 0 : DIGCF_PRESENT);
        HDEVINFO set = SetupDiGetClassDevsA(&id, NULL, NULL, flags);
        DWORD index, err;
        unsigned active = 0, ours = 0;
        if (set == INVALID_HANDLE_VALUE) {
            printf("G KS category=%s error=%lu\n", categories[i].name, GetLastError());
            continue;
        }
        for (index = 0; ; index++) {
            SP_DEVICE_INTERFACE_DATA iface;
            SP_DEVINFO_DATA dev;
            char service[128];
            DWORD size = 0;
            int enabled;
            PSP_DEVICE_INTERFACE_DETAIL_DATA_A data;
            iface.cbSize = sizeof(iface);
            if (!enum_if(set, NULL, &id, index, &iface))
                break;
            enabled = (iface.Flags & SPINT_ACTIVE) != 0;
            if (!legacy && !enabled)
                continue;
            active += enabled;
            detail(set, &iface, NULL, 0, &size, NULL);
            if (!size)
                continue;
            data = (PSP_DEVICE_INTERFACE_DETAIL_DATA_A)malloc(size);
            if (data == NULL)
                continue;
            data->cbSize = sizeof(*data);
            dev.cbSize = sizeof(dev);
            if (detail(set, &iface, data, size, NULL, &dev)) {
                Prop(set, &dev, SPDRP_SERVICE, service, sizeof(service));
                if (legacy)
                    DriverKeyValue(set, &dev, "NTMPDriver", service, sizeof(service));
                if (_stricmp(service, legacy ? "rdcuaud.sys" : "rdcuaud") == 0) {
                    ours += enabled;
                    if (open_if && (strcmp(categories[i].name, "audio") == 0 ||
                                    (legacy && strcmp(categories[i].name, "topology") == 0))) {
                        HKEY key = open_if(set, &iface, 0, KEY_QUERY_VALUE);
                        if (key == INVALID_HANDLE_VALUE) {
                            printf("G KSMETA error=%lu path=%s\n", GetLastError(), data->DevicePath);
                        } else {
                            char clsid[64], name[128];
                            InterfaceValue(key, "CLSID", clsid, sizeof(clsid));
                            InterfaceValue(key, "FriendlyName", name, sizeof(name));
                            RegCloseKey(key);
                            printf("G KSMETA clsid=%s name=%s path=%s\n", clsid, name, data->DevicePath);
                        }
                    }
                }
                if (legacy)
                    printf("G KSIF category=%s ntmp=%s active=%d path=%s\n",
                           categories[i].name, service, enabled, data->DevicePath);
                else
                    printf("G KSIF category=%s service=%s path=%s\n", categories[i].name, service, data->DevicePath);
            }
            free(data);
        }
        err = GetLastError();
        SetupDiDestroyDeviceInfoList(set);
        printf("G KS category=%s active=%u rdc=%u error=%lu\n", categories[i].name,
               active, ours, err == ERROR_NO_MORE_ITEMS ? 0UL : err);
    }
    return 0;
}

static LONG RegistryString(HKEY root, const char *path, const char *name,
                           char *value, DWORD size)
{
    HKEY key;
    LONG status = RegOpenKeyExA(root, path, 0, KEY_QUERY_VALUE, &key);
    if (status == ERROR_SUCCESS) {
        status = InterfaceValue(key, name, value, size);
        RegCloseKey(key);
    }
    return status;
}

static void Stack98Value(HKEY root, const char *path, const char *name)
{
    char value[512] = "-";
    LONG status = RegistryString(root, path, name, value, sizeof(value));
    printf("G REG98 key=%s value=%s status=%ld data=%s\n", path, name, status, value);
}

static void Stack98SoftwareNodes(void)
{
    HDEVINFO set = SetupDiGetClassDevsA(NULL, NULL, NULL, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    SP_DEVINFO_DATA d;
    DEVSTATE st;
    DWORD i;
    int nodes = 0;

    if (set == INVALID_HANDLE_VALUE) {
        printf("G SW98 error=%lu\n", GetLastError());
        return;
    }
    for (i = 0;; i++) {
        d.cbSize = sizeof(d);
        if (!SetupDiEnumDeviceInfo(set, i, &d))
            break;
        State(set, &d, &st);
        if (_strnicmp(st.instance, "SW\\", 3) != 0 && !RunsDriver(&st, "swenum"))
            continue;
        PrintState("SW98NODE", &st);
        PrintPnp(set, &d, st.instance);
        nodes++;
    }
    SetupDiDestroyDeviceInfoList(set);
    printf("G SW98 nodes=%d\n", nodes);
}

typedef struct {
    HWND cancel, finish;
    int auxiliary, no_driver, audio, installed;
} SETUP98_PAGE;

static BOOL CALLBACK Setup98Control(HWND window, LPARAM param)
{
    SETUP98_PAGE *page = (SETUP98_PAGE *)param;
    char text[320] = "", kind[32] = "";
    DWORD length;

    /* GetWindowText cannot read controls in another process. */
    if (!IsWindowVisible(window) ||
        !SendMessageTimeoutA(window, WM_GETTEXT, sizeof(text), (LPARAM)text,
                             SMTO_ABORTIFHUNG, 100, &length) || !length)
        return TRUE;
    text[sizeof(text) - 1] = 0;
    GetClassNameA(window, kind, sizeof(kind));
    if (_stricmp(kind, "Button") == 0 && IsWindowEnabled(window)) {
        const char *label = text[0] == '&' ? text + 1 : text;
        if (strcmp(label, "Cancel") == 0)
            page->cancel = window;
        if (strcmp(label, "Finish") == 0)
            page->finish = window;
    }
    if (_stricmp(kind, "Static") != 0)
        return TRUE;
    if (strcmp(text, "USB Human Interface Device") == 0 ||
        strcmp(text, "Sound Blaster X4 - Modem (Interfaces 1-2)") == 0)
        page->auxiliary = 1;
    if (strstr(text, "Windows was unable to locate a driver for this device") ||
        strstr(text, "Windows has not installed a driver for this device"))
        page->no_driver = 1;
    if (strcmp(text, "USB Audio 2.0 device (RDC)") == 0 ||
        strcmp(text, "USB Audio 3.0 device (RDC)") == 0 ||
        strcmp(text, "USB Audio 2.0 (wdm-free)") == 0 ||
        strcmp(text, "USB Audio 2.0 (wdm-free) 2") == 0 ||
        strcmp(text, "USB Audio 2.0 (wdm-free) 3") == 0 ||
        strcmp(text, "USB Audio 2.0 (wdm-free) 4") == 0)
        page->audio = 1;
    if (strstr(text, "Windows has finished installing"))
        page->installed = 1;
    return TRUE;
}

static void Setup98Click(const SETUP98_PAGE *page, int audio_started, const char *title)
{
    HWND button = NULL;
    const char *action = "cancel-unbound";

    if (!page->auxiliary && page->installed && (page->audio || audio_started)) {
        button = page->finish;
        action = "finish-audio";
    } else if (!page->audio && (page->auxiliary || (page->no_driver && audio_started))) {
        button = page->cancel;
    }
    if (button && PostMessageA(GetParent(button), WM_COMMAND,
                               MAKEWPARAM(GetDlgCtrlID(button), BN_CLICKED), (LPARAM)button))
        printf("G SETUP98 action=%s title=%s\n", action, title);
}

typedef struct {
    HWND dialog, foreground;
    char *title;
    const char *audio_driver;
    int (*find_driver)(const char *, const char *, int);
} SETUP98_SCAN;

static BOOL CALLBACK Setup98Window(HWND window, LPARAM param)
{
    SETUP98_SCAN *scan = (SETUP98_SCAN *)param;
    char title[128] = "", kind[32] = "";
    int wizard;

    if (!IsWindowVisible(window))
        return TRUE;
    GetWindowTextA(window, title, sizeof(title));
    GetClassNameA(window, kind, sizeof(kind));
    wizard = strcmp(title, "Add New Hardware Wizard") == 0;
    if (!wizard && strcmp(title, "New Hardware Found") != 0 &&
        strcmp(title, "Insert Disk") != 0 && strcmp(title, "Copying Files") != 0 &&
        (window != scan->foreground || strcmp(kind, "#32770") != 0))
        return TRUE;
    if (!scan->dialog) {
        scan->dialog = window;
        lstrcpynA(scan->title, title[0] ? title : kind, 128);
    }
    if (wizard && scan->audio_driver && IsWindowEnabled(window)) {
        SETUP98_PAGE page = {0};
        int audio_started;

        EnumChildWindows(window, Setup98Control, (LPARAM)&page);
        /* The one-X4 rig can disambiguate a page without the model once
         * the required audio function has started. */
        audio_started = !page.audio && !page.auxiliary &&
                        ((page.installed && page.finish) || (page.no_driver && page.cancel)) &&
                        scan->find_driver(scan->audio_driver, NULL, 0) > 0;
        Setup98Click(&page, audio_started, title);
    }
    return TRUE;
}

static HWND Setup98Dialog(const char *audio_driver, char *title)
{
    SETUP98_SCAN scan = {NULL, GetForegroundWindow(), title, audio_driver, FindDriver};
    title[0] = 0;
    EnumWindows(Setup98Window, (LPARAM)&scan);
    return scan.dialog;
}

static int CmdWait9x(const char *which, int seconds, const char *audio_driver)
{
    int x4 = _stricmp(which, "x4") == 0;
    int pnp = x4 || _stricmp(which, "pnp") == 0;
    DWORD t0 = GetTickCount(), quiet = t0, now;
    char image[MAX_PATH], title[128];
    int ready;

    if ((!pnp && _stricmp(which, "wdmaud") != 0) || seconds < 1 || seconds > 300)
        return 2;
    for (;;) {
        now = GetTickCount();
        if (pnp) {
            if (Setup98Dialog(x4 ? audio_driver : NULL, title))
                quiet = now;
            /* One wizard can close before the next function's wizard opens. */
            ready = now - quiet >= 10000;
        } else {
            ready = RegistryString(HKEY_LOCAL_MACHINE, WDMAUD_KEY, "ImagePath",
                                   image, sizeof(image)) == ERROR_SUCCESS && image[0];
        }
        if (ready || now - t0 >= (DWORD)seconds * 1000)
            break;
        Sleep(500);
    }
    if (pnp && !ready)
        printf("G SETUP98 blocked title=%s\n", title[0] ? title : "(no quiet interval)");
    printf("G SETUP98 wait=%s ready=%d seconds=%lu\n", which, ready, (now - t0) / 1000);
    return ready ? 0 : 1;
}

static int CmdStack9x(void)
{
    static const char *files[] = {
        "SYSTEM\\WDMAUD.DRV", "SYSTEM\\STREAMCI.DLL", "SYSTEM\\KSPROXY.AX",
        "SYSTEM32\\DRIVERS\\WDMAUD.SYS", "SYSTEM32\\DRIVERS\\SYSAUDIO.SYS",
        "SYSTEM32\\DRIVERS\\KMIXER.SYS", "SYSTEM32\\DRIVERS\\KS.SYS",
        "SYSTEM32\\DRIVERS\\STREAM.SYS", "SYSTEM32\\DRIVERS\\PORTCLS.SYS",
        "INF\\WDMAUDIO.INF"
    };
    const char *media = "System\\CurrentControlSet\\Control\\MediaResources\\wave";
    char windows[MAX_PATH], path[MAX_PATH + 48], ini[4096], *entry;
    char subkey[256];
    DWORD count = 0, i;
    HKEY key;
    LONG status;
    UINT len = GetWindowsDirectoryA(windows, sizeof(windows));

    if (len && len < sizeof(windows)) {
        for (i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
            sprintf(path, "%s\\%s", windows, files[i]);
            printf("G FILE98 file=%s present=%d\n", files[i], GetFileAttributesA(path) != (DWORD)-1);
        }
        sprintf(path, "%s\\SYSTEM.INI", windows);
        ini[0] = 0;
        GetPrivateProfileSectionA("drivers", ini, sizeof(ini), path);
        for (entry = ini; *entry; entry += strlen(entry) + 1) {
            char *value = strchr(entry, '=');
            if (value && _stricmp(value + 1, "wdmaud.drv") == 0) {
                printf("G INI98 drivers %s\n", entry);
                count++;
            }
        }
        printf("G INI98 wdmaud_entries=%lu\n", count);
    }
    status = RegOpenKeyExA(HKEY_LOCAL_MACHINE, media, 0, KEY_ENUMERATE_SUB_KEYS, &key);
    printf("G MEDIA98 wave_key_status=%ld\n", status);
    if (status == ERROR_SUCCESS) {
        for (i = 0; RegEnumKeyA(key, i, subkey, sizeof(subkey)) == ERROR_SUCCESS; i++)
            Stack98Value(key, subkey, "Driver");
        RegCloseKey(key);
    }
    Stack98Value(HKEY_LOCAL_MACHINE, "Software\\Microsoft\\Windows\\CurrentVersion\\Setup", "SourcePath");
    Stack98Value(HKEY_LOCAL_MACHINE, RUNONCE_KEY, "WDM_SYSAUDIO");
    Stack98Value(HKEY_LOCAL_MACHINE, RUNONCE_KEY, "WDM_KMIXER0");
    Stack98Value(HKEY_LOCAL_MACHINE, RUNONCE_KEY, "WDM_KMIXER1");
    Stack98Value(HKEY_LOCAL_MACHINE, WDMAUD_KEY, "ImagePath");
    Stack98Value(HKEY_CLASSES_ROOT, "CLSID\\{17CCA71B-ECD7-11D0-B908-00A0C9223196}\\InprocServer32", "");
    printf("G STACK98 sysaudio_started=%d kmixer_started=%d\n",
           FindDriver("sysaudio", NULL, 0), FindDriver("kmixer", NULL, 0));
    Stack98SoftwareNodes();
    return CmdStack(1);
}

static void Fmt(WAVEFORMATEX *w, DWORD rate, WORD ch)
{
    memset(w, 0, sizeof(*w));
    w->wFormatTag = WAVE_FORMAT_PCM;
    w->nChannels = ch;
    w->nSamplesPerSec = rate;
    w->wBitsPerSample = 16;
    w->nBlockAlign = (WORD)(ch * 2);
    w->nAvgBytesPerSec = rate * w->nBlockAlign;
}

static int CmdRec(int seconds, const char *match, int wait_seconds)
{
    char name[64];
    UINT dev = PickIn(name, sizeof(name), match);
    WAVEFORMATEX w;
    HWAVEIN h = NULL;
    WAVEHDR hdr;
    MMRESULT open = MMSYSERR_ERROR, prep = 1, add = 1, start = 1, reset = 1, unprep = 1, close = 1;
    DWORD t0, ms = 0, limit, i, n, bytes = 0;
    char *buf = NULL;
    short *s;
    int f, peak = 0, nonzero = 0, done = 0;
    double sum = 0.0;
    if (seconds < 1) seconds = 1;
    if (seconds > MAX_SECONDS) seconds = MAX_SECONDS;
    if (dev == (UINT)-1 || waveInGetNumDevs() == 0) {
        printf("G REC device=none open=%u\n", (unsigned)MMSYSERR_BADDEVICEID);
        return 1;
    }
    for (f = 0; f < (int)(sizeof(formats) / sizeof(formats[0])); f++) {
        Fmt(&w, formats[f].rate, formats[f].channels);
        open = waveInOpen(&h, dev, &w, 0, 0, CALLBACK_NULL);
        if (open == MMSYSERR_NOERROR)
            break;
    }
    printf("G REC device=%u name=%s open=%u rate=%lu channels=%u\n", dev, name, open,
           w.nSamplesPerSec, w.nChannels);
    if (open != MMSYSERR_NOERROR)
        return 1;
    n = w.nAvgBytesPerSec * (DWORD)seconds;
    buf = (char *)GlobalAlloc(GPTR, n);
    memset(&hdr, 0, sizeof(hdr));
    hdr.lpData = buf;
    hdr.dwBufferLength = n;
    t0 = GetTickCount();
    prep = waveInPrepareHeader(h, &hdr, sizeof(hdr));
    if (prep == MMSYSERR_NOERROR)
        add = waveInAddBuffer(h, &hdr, sizeof(hdr));
    if (add == MMSYSERR_NOERROR)
        start = waveInStart(h);
    limit = wait_seconds > 0 && wait_seconds <= 300 ? (DWORD)wait_seconds * 1000 :
        (DWORD)seconds * 4000 + 30000;
    if (start == MMSYSERR_NOERROR) {
        for (;;) {
            if (hdr.dwFlags & WHDR_DONE) {
                done = 1;
                break;
            }
            ms = GetTickCount() - t0;
            if (ms > limit)
                break;
            Sleep(50);
        }
    }
    ms = GetTickCount() - t0;
    reset = waveInReset(h);
    bytes = hdr.dwBytesRecorded;
    if (prep == MMSYSERR_NOERROR)
        unprep = waveInUnprepareHeader(h, &hdr, sizeof(hdr));
    close = waveInClose(h);
    s = (short *)buf;
    for (i = 0; i < bytes / 2; i++) {
        int v = s[i] < 0 ? -s[i] : s[i];
        if (v > peak) peak = v;
        if (v) nonzero++;
        sum += (double)s[i] * (double)s[i];
    }
    printf("G REC prepare=%u add=%u start=%u done=%d bytes=%lu expected=%lu ms=%lu reset=%u unprepare=%u close=%u\n",
           prep, add, start, done, bytes, n, ms, reset, unprep, close);
    printf("G REC peak=%d rms=%.1f nonzero=%d samples=%lu\n", peak,
           bytes ? sqrt(sum / (double)(bytes / 2)) : 0.0, nonzero, bytes / 2);
    if (buf)
        GlobalFree(buf);
    return (done && close == MMSYSERR_NOERROR) ? 0 : 1;
}

static int CmdPlay(int seconds)
{
    char name[64];
    UINT dev = PickOut(name, sizeof(name));
    WAVEFORMATEX w;
    HWAVEOUT h = NULL;
    WAVEHDR hdr;
    MMRESULT open = MMSYSERR_ERROR, prep = 1, write = 1, reset = 1, unprep = 1, close = 1;
    DWORD t0, ms = 0, limit, i, frames, n, next = 5000;
    char *buf = NULL;
    short *s;
    int f, c, done = 0;
    if (seconds < 1) seconds = 1;
    if (seconds > MAX_SECONDS) seconds = MAX_SECONDS;
    if (waveOutGetNumDevs() == 0) {
        printf("G PLAY open=%u device=none\n", (unsigned)MMSYSERR_BADDEVICEID);
        return 1;
    }
    for (f = 0; f < (int)(sizeof(formats) / sizeof(formats[0])); f++) {
        Fmt(&w, formats[f].rate, formats[f].channels);
        open = waveOutOpen(&h, dev, &w, 0, 0, CALLBACK_NULL);
        if (open == MMSYSERR_NOERROR)
            break;
    }
    printf("G PLAY device=%u name=%s open=%u rate=%lu channels=%u\n", dev, name, open,
           w.nSamplesPerSec, w.nChannels);
    if (open != MMSYSERR_NOERROR)
        return 1;
    frames = w.nSamplesPerSec * (DWORD)seconds;
    n = frames * w.nBlockAlign;
    buf = (char *)GlobalAlloc(GPTR, n);
    s = (short *)buf;
    for (i = 0; i < frames; i++) {
        short v = (short)(TONE_AMPLITUDE * sin(6.283185307179586 * TONE_HZ * (double)i / (double)w.nSamplesPerSec));
        for (c = 0; c < w.nChannels; c++)
            s[i * w.nChannels + c] = v;
    }
    memset(&hdr, 0, sizeof(hdr));
    hdr.lpData = buf;
    hdr.dwBufferLength = n;
    t0 = GetTickCount();
    prep = waveOutPrepareHeader(h, &hdr, sizeof(hdr));
    if (prep == MMSYSERR_NOERROR)
        write = waveOutWrite(h, &hdr, sizeof(hdr));
    printf("G PLAY begin bytes=%lu prepare=%u write=%u\n", n, prep, write);
    fflush(stdout);
    limit = (DWORD)seconds * 4000 + 30000;
    if (write == MMSYSERR_NOERROR) {
        for (;;) {
            if (hdr.dwFlags & WHDR_DONE) {
                done = 1;
                break;
            }
            ms = GetTickCount() - t0;
            if (ms > limit)
                break;
            if (ms >= next) {
                MMTIME t;
                t.wType = TIME_BYTES;
                waveOutGetPosition(h, &t, sizeof(t));
                printf("G PLAY wait ms=%lu position=%lu\n", ms, t.u.cb);
                fflush(stdout);
                next += 5000;
            }
            Sleep(50);
        }
    }
    ms = GetTickCount() - t0;
    reset = waveOutReset(h);
    if (prep == MMSYSERR_NOERROR)
        unprep = waveOutUnprepareHeader(h, &hdr, sizeof(hdr));
    close = waveOutClose(h);
    printf("G PLAY end done=%d ms=%lu reset=%u unprepare=%u close=%u\n", done, ms, reset, unprep, close);
    if (buf)
        GlobalFree(buf);
    return (done && close == MMSYSERR_NOERROR) ? 0 : 1;
}

/* The mixer of the wave device whose name holds `match`: every control read,
 * each mute and volume control then set and read back (design record 0090:
 * the mixer reading of the UAC 3.0 function). The numbers are Windows'
 * (volume 0 to 65535, mute 0 or 1); what reached the device is read from
 * the model's request log by the host. */
static int MixerFind(const char *match, MIXERCAPSA *caps)
{
    UINT i, n = mixerGetNumDevs();
    for (i = 0; i < n; i++)
        if (mixerGetDevCapsA(i, caps, sizeof(*caps)) == MMSYSERR_NOERROR && strstr(caps->szPname, match))
            return (int)i;
    return -1;
}

static UINT MixerChannels(const MIXERLINEA *line, const MIXERCONTROLA *c)
{
    UINT ch = line->cChannels > 2 ? 2 : (line->cChannels ? line->cChannels : 1);
    if (c->fdwControl & MIXERCONTROL_CONTROLF_UNIFORM)
        ch = 1;
    return ch;
}

static void MixerSet(HMIXER hm, const MIXERLINEA *line, const MIXERCONTROLA *c, long want)
{
    MIXERCONTROLDETAILS d;
    MIXERCONTROLDETAILS_UNSIGNED u[2];
    MMRESULT r, g;
    memset(&d, 0, sizeof(d));
    u[0].dwValue = u[1].dwValue = (DWORD)want;
    d.cbStruct = sizeof(d);
    d.dwControlID = c->dwControlID;
    d.cChannels = MixerChannels(line, c);
    d.cbDetails = sizeof(u[0]);
    d.paDetails = u;
    r = mixerSetControlDetails((HMIXEROBJ)hm, &d, MIXER_SETCONTROLDETAILSF_VALUE);
    u[0].dwValue = u[1].dwValue = 0xdead;
    g = mixerGetControlDetails((HMIXEROBJ)hm, &d, MIXER_GETCONTROLDETAILSF_VALUE);
    printf("G MIX set line=%s ctl=%s want=%ld set=%u get=%u now=%lu\n", line->szName, c->szName,
           want, r, g, u[0].dwValue);
}

static void MixerLine(HMIXER hm, MIXERLINEA *line, int set_mute, int set_volume)
{
    MIXERLINECONTROLSA lc;
    MIXERCONTROLA mc[16];
    unsigned k;
    printf("G MIX line=%s type=%08lx channels=%lu controls=%lu connections=%lu\n", line->szName,
           line->dwComponentType, line->cChannels, line->cControls, line->cConnections);
    if (!line->cControls || line->cControls > 16)
        return;
    memset(&lc, 0, sizeof(lc));
    memset(mc, 0, sizeof(mc));
    lc.cbStruct = sizeof(lc);
    lc.dwLineID = line->dwLineID;
    lc.cControls = line->cControls;
    lc.cbmxctrl = sizeof(MIXERCONTROLA);
    lc.pamxctrl = mc;
    if (mixerGetLineControlsA((HMIXEROBJ)hm, &lc, MIXER_GETLINECONTROLSF_ALL) != MMSYSERR_NOERROR)
        return;
    for (k = 0; k < line->cControls; k++) {
        MIXERCONTROLDETAILS d;
        MIXERCONTROLDETAILS_UNSIGNED u[2];
        const char *kind = mc[k].dwControlType == MIXERCONTROL_CONTROLTYPE_MUTE ? "mute" :
            mc[k].dwControlType == MIXERCONTROL_CONTROLTYPE_VOLUME ? "volume" : "other";
        MMRESULT g;
        memset(&d, 0, sizeof(d));
        memset(u, 0, sizeof(u));
        d.cbStruct = sizeof(d);
        d.dwControlID = mc[k].dwControlID;
        d.cChannels = MixerChannels(line, &mc[k]);
        d.cbDetails = sizeof(u[0]);
        d.paDetails = u;
        g = mixerGetControlDetails((HMIXEROBJ)hm, &d, MIXER_GETCONTROLDETAILSF_VALUE);
        printf("G MIX ctl line=%s name=%s kind=%s get=%u value=%lu min=%lu max=%lu\n", line->szName,
               mc[k].szName, kind, g, u[0].dwValue, mc[k].Bounds.dwMinimum, mc[k].Bounds.dwMaximum);
        if (g != MMSYSERR_NOERROR)
            continue;
        if (set_mute && mc[k].dwControlType == MIXERCONTROL_CONTROLTYPE_MUTE)
            MixerSet(hm, line, &mc[k], set_mute > 0 ? 1 : 0);
        if (set_volume >= 0 && mc[k].dwControlType == MIXERCONTROL_CONTROLTYPE_VOLUME)
            MixerSet(hm, line, &mc[k], set_volume);
    }
}

/* mode: empty reads only; "mute", "unmute", or a volume 0 to 65535. */
static int CmdMixer(const char *match, const char *mode)
{
    MIXERCAPSA caps;
    HMIXER hm = NULL;
    UINT i, j;
    int id = MixerFind(match, &caps), set_mute = 0, set_volume = -1;
    MMRESULT r;
    if (id < 0) {
        printf("G MIX device=none match=%s\n", match);
        return 1;
    }
    if (_stricmp(mode, "mute") == 0)
        set_mute = 1;
    else if (_stricmp(mode, "unmute") == 0)
        set_mute = -1;
    else if (mode[0])
        set_volume = atoi(mode);
    r = mixerOpen(&hm, (UINT)id, 0, 0, 0);
    printf("G MIX device=%d name=%s open=%u destinations=%lu mode=%s\n", id, caps.szPname, r,
           caps.cDestinations, mode[0] ? mode : "read");
    if (r != MMSYSERR_NOERROR)
        return 1;
    for (i = 0; i < caps.cDestinations; i++) {
        MIXERLINEA line;
        UINT conn;
        memset(&line, 0, sizeof(line));
        line.cbStruct = sizeof(line);
        line.dwDestination = i;
        if (mixerGetLineInfoA((HMIXEROBJ)hm, &line, MIXER_GETLINEINFOF_DESTINATION) != MMSYSERR_NOERROR)
            continue;
        conn = line.cConnections;
        MixerLine(hm, &line, set_mute, set_volume);
        for (j = 0; j < conn; j++) {
            memset(&line, 0, sizeof(line));
            line.cbStruct = sizeof(line);
            line.dwDestination = i;
            line.dwSource = j;
            if (mixerGetLineInfoA((HMIXEROBJ)hm, &line, MIXER_GETLINEINFOF_SOURCE) == MMSYSERR_NOERROR)
                MixerLine(hm, &line, set_mute, set_volume);
        }
    }
    mixerClose(hm);
    printf("G MIX end\n");
    return 0;
}

int main(int argc, char **argv)
{
    const char *id = getenv("AUDGD_ID");
    if (id && id[0])
        g_device_id = id;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc >= 2 && _stricmp(argv[1], "show") == 0)
        return CmdShow(argc >= 3 && _stricmp(argv[2], "pnp") == 0);
    if (argc >= 4 && _stricmp(argv[1], "find") == 0)
        return CmdFind(argv[2], atoi(argv[3]), argc >= 5 ? argv[4] : NULL, 0);
    if (argc >= 3 && _stricmp(argv[1], "find98") == 0)
        return CmdFind(argc >= 4 ? argv[3] : "rdcuaud", atoi(argv[2]), NULL, 1);
    if (argc == 2 && _stricmp(argv[1], "setup98-capability") == 0) {
        printf("G SETUP98 helper=ready\n");
        return 0;
    }
    if (argc >= 2 && _stricmp(argv[1], "list") == 0)
        return CmdList(argc >= 3 && _stricmp(argv[2], "ready") == 0,
                       argc >= 4 ? argv[3] : NULL);
    if (argc >= 2 && _stricmp(argv[1], "stack") == 0)
        return CmdStack(0);
    if (argc >= 2 && _stricmp(argv[1], "stack9x") == 0)
        return CmdStack9x();
    if (argc >= 4 && _stricmp(argv[1], "wait9x") == 0)
        return CmdWait9x(argv[2], atoi(argv[3]), argc >= 5 ? argv[4] : "rdcuaud");
    if (argc >= 3 && _stricmp(argv[1], "rec") == 0)
        return CmdRec(atoi(argv[2]), argc >= 4 ? argv[3] : NULL, argc >= 5 ? atoi(argv[4]) : 0);
    if (argc >= 3 && _stricmp(argv[1], "play") == 0)
        return CmdPlay(atoi(argv[2]));
    if (argc >= 3 && _stricmp(argv[1], "mixer") == 0)
        return CmdMixer(argv[2], argc >= 4 ? argv[3] : "");
    printf("G USAGE audgd show [pnp] | find <name> <seconds> [<device-id>] | list [ready] | stack | stack9x"
           " | find98 <s> [<driver>] | setup98-capability | wait9x pnp|x4|wdmaud <s> [<driver>]"
           " | rec <s> [<name> [<wait-s>]] | play <s> | mixer <name> [mute|unmute|<volume>]\n");
    return 2;
}
